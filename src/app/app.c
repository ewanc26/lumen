#include "app/app.h"
#include "app/refresh.h"
#include "app/request_match.h"
#include "playback/media_key.h"
#include "playback/player.h"
#include "ui/screens.h"
#include "util/cpu_thread.h"
#include "util/heap.h"
#include "util/log.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REFRESH_MS 60000u
#define RETRY_MS 10000u
#define SEARCH_DEBOUNCE_MS 400u
#define MESSAGE_MS 4500u

typedef enum {
   LOAD_NONE = 0,
   LOAD_HEALTH,
   LOAD_LIVE,
   LOAD_VIDEOS,
   LOAD_VIDEOS_REFRESH,
   LOAD_VIDEOS_MORE,
   LOAD_CREATORS,
   LOAD_CREATOR_VIDEOS,
   LOAD_CREATOR_VIDEOS_RELOAD, /* X: replace the list without changing tab */
   LOAD_CREATOR_VIDEOS_MORE,
} load_task;

typedef union {
   void *any;
   lumen_stream_list *live;
   lumen_video_list *videos;
   lumen_creator_list *creators;
} load_payload;

typedef struct lumen_loader {
   lumen_app *app;
   SDL_mutex *mutex;
   lumen_cpu_thread *thread;
   bool running;
   bool finished;
   load_task task;
   char query[LUMEN_URL_MAX]; /* holds a cursor or a DID */
   char cursor[LUMEN_CURSOR_MAX]; /* a later page of a creator's videos */
   wf_status status;
   load_payload payload;
} lumen_loader;

static wf_status
loader_work(lumen_loader *loader)
{
   lumen_api *api = loader->app->api;
   switch (loader->task) {
      case LOAD_HEALTH:
         return lumen_api_health(api);
      case LOAD_LIVE: {
         lumen_stream_list *list = calloc(1, sizeof(*list));
         if (!list) return WF_ERR_ALLOC;
         wf_status st = lumen_api_get_live(api, list);
         if (st == WF_OK) {
            loader->payload.live = list;
         } else {
            free(list);
         }
         return st;
      }
      case LOAD_VIDEOS:
      case LOAD_VIDEOS_REFRESH: {
         /* A paged list refreshes the first page without a cursor and merges
          * it on completion; a fresh full load still replaces the list. */
         lumen_video_list *list = calloc(1, sizeof(*list));
         if (!list) return WF_ERR_ALLOC;
         wf_status st = lumen_api_get_videos(api, NULL, NULL, list);
         if (st == WF_OK) {
            loader->payload.videos = list;
         } else {
            free(list);
         }
         return st;
      }
      case LOAD_VIDEOS_MORE: {
         /* The loader query carries the cursor from the last page. */
         lumen_video_list *list = calloc(1, sizeof(*list));
         if (!list) return WF_ERR_ALLOC;
         wf_status st = lumen_api_get_videos(api, NULL, loader->query, list);
         if (st == WF_OK) {
            loader->payload.videos = list;
         } else {
            free(list);
         }
         return st;
      }
      case LOAD_CREATORS: {
         lumen_creator_list *list = calloc(1, sizeof(*list));
         if (!list) return WF_ERR_ALLOC;
         wf_status st = lumen_api_search_creators(api, loader->query, list);
         if (st == WF_OK) {
            loader->payload.creators = list;
         } else {
            free(list);
         }
         return st;
      }
      case LOAD_CREATOR_VIDEOS:
      case LOAD_CREATOR_VIDEOS_RELOAD:
      case LOAD_CREATOR_VIDEOS_MORE: {
         lumen_video_list *list = calloc(1, sizeof(*list));
         if (!list) return WF_ERR_ALLOC;
         /* The cursor is empty except when asking for a later page. */
         wf_status st = lumen_api_get_videos(api, loader->query, loader->cursor, list);
         if (st == WF_OK) {
            loader->payload.videos = list;
         } else {
            free(list);
         }
         return st;
      }
      default:
         return WF_ERR_STATE;
   }
}

static int
loader_thread(void *userdata)
{
   lumen_loader *loader = (lumen_loader *) userdata;
   wf_status status = loader_work(loader);

   SDL_LockMutex(loader->mutex);
   loader->status = status;
   loader->finished = true;
   SDL_UnlockMutex(loader->mutex);
   return 0;
}

#ifdef LUMEN_DEBUG_LOG
static const char *LUMEN_UNUSED
task_name(load_task task)
{
   switch (task) {
      case LOAD_HEALTH: return "health";
      case LOAD_LIVE: return "live";
      case LOAD_VIDEOS: return "videos";
      case LOAD_VIDEOS_REFRESH: return "videos (refresh)";
      case LOAD_VIDEOS_MORE: return "videos (more)";
      case LOAD_CREATORS: return "creators";
      case LOAD_CREATOR_VIDEOS: return "creator videos";
      case LOAD_CREATOR_VIDEOS_RELOAD: return "creator videos (reload)";
      case LOAD_CREATOR_VIDEOS_MORE: return "creator videos (more)";
      default: return "none";
   }
}
#endif

static void
report_paging_failure(lumen_app *app)
{
   LUMEN_LOGW("videos: page cursor too long, cannot load more");
   lumen_app_message(app, "Can't load more videos: the server's reply was invalid");
}

/* What to say after "Load more", for either video list. */
static void
report_more(lumen_app *app, const lumen_video_list *list, size_t appended)
{
   if (lumen_video_list_paging_failed(list)) {
      report_paging_failure(app);
   } else if (appended == 0 && list->cursor[0] == '\0') {
      lumen_app_message(app, "No more videos");
   } else if (appended == 0) {
      lumen_app_message(app, "No videos on that page; load more again");
   }
}

static bool
loader_start_page(lumen_app *app, load_task task, const char *query,
                  const char *cursor)
{
   lumen_loader *loader = app->loader;
   if (!loader) {
      return false;
   }

   SDL_LockMutex(loader->mutex);
   if (loader->running) {
      SDL_UnlockMutex(loader->mutex);
      return false;
   }
   loader->task = task;
   snprintf(loader->query, sizeof(loader->query), "%s", query ? query : "");
   snprintf(loader->cursor, sizeof(loader->cursor), "%s", cursor ? cursor : "");
   loader->status = WF_OK;
   loader->finished = false;
   loader->payload.any = NULL;
   loader->running = true;
   SDL_UnlockMutex(loader->mutex);

   loader->thread = lumen_cpu_thread_start("lumen-load", loader_thread, loader,
                                           LUMEN_CORE_NETWORK);
   if (!loader->thread) {
      SDL_LockMutex(loader->mutex);
      loader->running = false;
      SDL_UnlockMutex(loader->mutex);
      LUMEN_LOGE("loader thread failed: %s", SDL_GetError());
      return false;
   }
   app->loading = true;
   LUMEN_LOGD("loader start: %s (query %s)", task_name(task),
              query && query[0] ? "given" : "none");
   lumen_heap_log("loader start");
   return true;
}

static bool
loader_start(lumen_app *app, load_task task, const char *query)
{
   return loader_start_page(app, task, query, NULL);
}

static void
loader_destroy(lumen_loader *loader)
{
   if (!loader) {
      return;
   }
   if (loader->thread) {
      lumen_cpu_thread_join(loader->thread);
      loader->thread = NULL;
   }
   free(loader->payload.any);
   if (loader->mutex) {
      SDL_DestroyMutex(loader->mutex);
   }
   free(loader);
}

static int
quality_max_width(lumen_quality quality)
{
   switch (quality) {
      case LUMEN_QUALITY_480P: return 854;
      case LUMEN_QUALITY_720P: return 1280;
      case LUMEN_QUALITY_SOURCE: return 1920;
      default: return 1280;
   }
}

static void
status_text(wf_status status, char *out, size_t size)
{
   switch (status) {
      case WF_OK: snprintf(out, size, "ok"); break;
      case WF_ERR_NETWORK: snprintf(out, size, "network error"); break;
      case WF_ERR_TIMEOUT: snprintf(out, size, "timed out"); break;
      case WF_ERR_TLS: snprintf(out, size, "TLS verification failed"); break;
      case WF_ERR_HTTP: snprintf(out, size, "server rejected the request"); break;
      case WF_ERR_PARSE: snprintf(out, size, "unexpected response"); break;
      case WF_ERR_ALLOC: snprintf(out, size, "out of memory"); break;
      default: snprintf(out, size, "error %d", (int) status); break;
   }
}

static void
consume_loader(lumen_app *app)
{
   lumen_loader *loader = app->loader;
   load_task task;
   wf_status status;
   load_payload payload;
   char request_query[sizeof(loader->query)];
   char request_cursor[sizeof(loader->cursor)];

   SDL_LockMutex(loader->mutex);
   if (!loader->finished) {
      SDL_UnlockMutex(loader->mutex);
      return;
   }
   task = loader->task;
   status = loader->status;
   payload = loader->payload;
   snprintf(request_query, sizeof(request_query), "%s", loader->query);
   snprintf(request_cursor, sizeof(request_cursor), "%s", loader->cursor);
   loader->payload.any = NULL;
   loader->finished = false;
   loader->running = false;
   SDL_UnlockMutex(loader->mutex);
   lumen_cpu_thread_join(loader->thread);
   loader->thread = NULL;
   app->loading = false;
   app->loading_more = false;

   char text[128];
   status_text(status, text, sizeof(text));
   LUMEN_LOGD("loader finish: %s -> %s", task_name(task), text);
   lumen_heap_log("loader finish");

   switch (task) {
      case LOAD_HEALTH:
         app->api_ok = status == WF_OK;
         snprintf(app->api_status, sizeof(app->api_status), "%s", text);
         break;
      case LOAD_LIVE:
         if (status == WF_OK && payload.live) {
            app->live = *payload.live;
            app->tab_ready[LUMEN_TAB_LIVE] = true;
            app->tab_fetched_at[LUMEN_TAB_LIVE] = SDL_GetTicks();
            app->tab_ready[LUMEN_TAB_DISCOVER] = app->videos.count > 0;
            app->tab_fetched_at[LUMEN_TAB_DISCOVER] = SDL_GetTicks();
         } else {
            uint32_t now = SDL_GetTicks();
            lumen_refresh_mark_failed(now, app->videos.count > 0,
                                      &app->tab_ready[LUMEN_TAB_LIVE],
                                      &app->tab_fetched_at[LUMEN_TAB_LIVE],
                                      &app->tab_ready[LUMEN_TAB_DISCOVER],
                                      &app->tab_fetched_at[LUMEN_TAB_DISCOVER]);
            lumen_app_message(app, "Live streams unavailable; retrying soon");
         }
         free(payload.live);
         break;
      case LOAD_VIDEOS:
         app->videos_reload = false; /* this load answers any X press */
         if (status == WF_OK && payload.videos) {
            /* Say it once, not on every timed reload. */
            bool already_failed = lumen_video_list_paging_failed(&app->videos);
            app->videos = *payload.videos;
            app->videos_paged = false;
            if (app->tab == LUMEN_TAB_VIDEOS && !app->showing_creator_videos &&
                !already_failed &&
                lumen_video_list_paging_failed(&app->videos)) {
               report_paging_failure(app);
            }
            app->tab_ready[LUMEN_TAB_VIDEOS] = true;
            app->tab_fetched_at[LUMEN_TAB_VIDEOS] = SDL_GetTicks();
            app->tab_ready[LUMEN_TAB_DISCOVER] = app->live.count > 0;
            app->tab_fetched_at[LUMEN_TAB_DISCOVER] = SDL_GetTicks();
         } else {
            uint32_t now = SDL_GetTicks();
            lumen_refresh_mark_failed(now, app->live.count > 0,
                                      &app->tab_ready[LUMEN_TAB_VIDEOS],
                                      &app->tab_fetched_at[LUMEN_TAB_VIDEOS],
                                      &app->tab_ready[LUMEN_TAB_DISCOVER],
                                      &app->tab_fetched_at[LUMEN_TAB_DISCOVER]);
            lumen_app_message(app, "Videos unavailable; retrying soon");
         }
         free(payload.videos);
         break;
      case LOAD_VIDEOS_REFRESH:
         if (status == WF_OK && payload.videos) {
            size_t added =
                lumen_video_list_merge_first_page(&app->videos, payload.videos);
            uint32_t now = SDL_GetTicks();
            app->tab_ready[LUMEN_TAB_VIDEOS] = true;
            app->tab_fetched_at[LUMEN_TAB_VIDEOS] = now;
            app->tab_ready[LUMEN_TAB_DISCOVER] = app->live.count > 0;
            app->tab_fetched_at[LUMEN_TAB_DISCOVER] = now;
            LUMEN_LOGD("videos refresh: %zu new of %zu kept", added,
                       app->videos.count);
         } else {
            uint32_t now = SDL_GetTicks();
            lumen_refresh_mark_failed(now, app->live.count > 0,
                                      &app->tab_ready[LUMEN_TAB_VIDEOS],
                                      &app->tab_fetched_at[LUMEN_TAB_VIDEOS],
                                      &app->tab_ready[LUMEN_TAB_DISCOVER],
                                      &app->tab_fetched_at[LUMEN_TAB_DISCOVER]);
            lumen_app_message(app, "Videos refresh unavailable; retrying soon");
         }
         free(payload.videos);
         break;
      case LOAD_VIDEOS_MORE:
         if (status == WF_OK && payload.videos) {
            size_t appended = lumen_video_list_append(&app->videos, payload.videos);
            /* A cursor still set after an empty page means paging moved on. */
            if (appended > 0 || app->videos.cursor[0] ||
                lumen_video_list_paging_failed(&app->videos)) {
               app->videos_paged = true;
            }
            report_more(app, &app->videos, appended);
         } else {
            lumen_app_message(app, "More videos unavailable");
         }
         free(payload.videos);
         break;
      case LOAD_CREATORS:
         /* A query can be cleared or changed while the request is in flight.
          * Only apply the result if it still belongs to the active query. */
         if (lumen_request_matches(app->query, request_query)) {
            uint32_t now = SDL_GetTicks();
            app->tab_fetched_at[LUMEN_TAB_CREATORS] = now;
            if (status == WF_OK && payload.creators) {
               app->creators = *payload.creators;
               app->tab_ready[LUMEN_TAB_CREATORS] = true;
               app->creator_search_retry_pending = false;
               app->creator_search_failed_at = 0;
            } else {
               app->tab_ready[LUMEN_TAB_CREATORS] = false;
               app->creator_search_retry_pending = true;
               app->creator_search_failed_at = now;
               lumen_app_message(app, "Creator search unavailable; retrying soon");
            }
         }
         free(payload.creators);
         break;
      case LOAD_CREATOR_VIDEOS:
         /* Ignore a reply whose creator is no longer selected. A second tap
          * during an in-flight request must not relabel the first result. */
         if (lumen_request_matches(app->selected_creator_did, request_query)) {
            if (status == WF_OK && payload.videos) {
               app->creator_videos = *payload.videos;
               /* The user may have navigated away while the request was in flight.
                * Keep the result, but do not pull them back to Videos. */
               if (app->tab == LUMEN_TAB_CREATORS) {
                  app->previous_tab = LUMEN_TAB_CREATORS;
                  app->showing_creator_videos = true;
                  app->tab = LUMEN_TAB_VIDEOS;
                  app->focus[LUMEN_TAB_VIDEOS] = 0;
                  if (lumen_video_list_paging_failed(&app->creator_videos)) {
                     report_paging_failure(app);
                  }
               }
            } else {
               lumen_app_message(app, "Creator videos unavailable");
            }
         }
         free(payload.videos);
         break;
      case LOAD_CREATOR_VIDEOS_RELOAD:
         app->creator_reload = false; /* this load answers any X press */
         if (lumen_request_matches(app->selected_creator_did, request_query)) {
            if (status == WF_OK && payload.videos) {
               app->creator_videos = *payload.videos;
               if (app->showing_creator_videos &&
                   lumen_video_list_paging_failed(&app->creator_videos)) {
                  report_paging_failure(app);
               }
            } else if (app->showing_creator_videos) {
               lumen_app_message(app, "Creator videos unavailable");
            }
         }
         free(payload.videos);
         break;
      case LOAD_CREATOR_VIDEOS_MORE:
         if (lumen_creator_page_matches(app->selected_creator_did, request_query,
                                        app->creator_videos.cursor, request_cursor)) {
            if (status == WF_OK && payload.videos) {
               size_t appended =
                   lumen_video_list_append(&app->creator_videos, payload.videos);
               if (app->showing_creator_videos) {
                  report_more(app, &app->creator_videos, appended);
               }
            } else if (app->showing_creator_videos) {
               lumen_app_message(app, "More videos unavailable");
            }
         }
         free(payload.videos);
         break;
      default:
         break;
   }
}

lumen_app *
lumen_app_create(lumen_render *tv, lumen_render *drc, lumen_api *api,
                 const char *settings_path)
{
   if (!tv || !drc || !api) {
      return NULL;
   }
   lumen_app *app = calloc(1, sizeof(*app));
   if (!app) {
      return NULL;
   }
   app->tv = tv;
   app->drc = drc;
   app->api = api;
   app->tab = LUMEN_TAB_DISCOVER;
   app->previous_tab = LUMEN_TAB_DISCOVER;
   snprintf(app->settings_path, sizeof(app->settings_path), "%s",
            settings_path ? settings_path : "lumen-settings.conf");

   if (!lumen_settings_load(app->settings_path, &app->settings)) {
      LUMEN_LOGW("settings file was damaged, unknown or unreadable; using defaults");
      app->settings_refused = true;
      app->warn_settings = true;
   }

   app->loader = calloc(1, sizeof(*app->loader));
   if (!app->loader) {
      lumen_app_destroy(app);
      return NULL;
   }
   app->loader->app = app;
   app->loader->mutex = SDL_CreateMutex();
   if (!app->loader->mutex) {
      lumen_app_destroy(app);
      return NULL;
   }

   app->tv_images = lumen_image_cache_create(tv, api, 24, 360);
   app->drc_images = lumen_image_cache_create(drc, api, 24, 240);
   if (!app->tv_images || !app->drc_images) {
      LUMEN_LOGW("thumbnail caches unavailable; cards will use placeholders");
   }

   loader_start(app, LOAD_HEALTH, NULL);
   lumen_app_message(app, "Connecting to Stream.place…");
   return app;
}

void
lumen_app_destroy(lumen_app *app)
{
   if (!app) {
      return;
   }
   if (app->player) {
      lumen_player_destroy(app->player);
      app->player = NULL;
   }
   loader_destroy(app->loader);
   app->loader = NULL;
   if (app->tv_images) lumen_image_cache_destroy(app->tv_images);
   if (app->drc_images) lumen_image_cache_destroy(app->drc_images);
   if (!lumen_settings_save_on_exit(app->settings_path, &app->settings,
                                    app->settings_unsaved,
                                    &app->settings_refused)) {
      LUMEN_LOGW("could not save settings on exit");
   }
   free(app);
}

void
lumen_app_pump_images(lumen_app *app)
{
   if (!app) return;
   if (app->tv_images) lumen_image_cache_pump(app->tv_images);
   if (app->drc_images) lumen_image_cache_pump(app->drc_images);
}

void
lumen_app_flush_textures(lumen_app *app)
{
   if (!app) return;
   lumen_render_flush_text_cache(app->tv);
   lumen_render_flush_text_cache(app->drc);
   if (app->tv_images) lumen_image_cache_flush(app->tv_images);
   if (app->drc_images) lumen_image_cache_flush(app->drc_images);
}

bool
lumen_app_should_quit(const lumen_app *app)
{
   return app && app->quit;
}

void
lumen_app_message(lumen_app *app, const char *message)
{
   if (!app || !message) {
      return;
   }
   snprintf(app->message, sizeof(app->message), "%s", message);
   app->message_until = SDL_GetTicks() + MESSAGE_MS;
}

void
lumen_app_save_settings(lumen_app *app)
{
   if (!app) return;
   app->settings_unsaved = !lumen_settings_save_keeping(
      app->settings_path, &app->settings, &app->settings_refused);
   if (app->settings_unsaved) {
      lumen_app_message(app, "Could not save settings");
   }
}

void
lumen_app_open_live(lumen_app *app, size_t index)
{
   if (!app) return;
   if (index >= app->live.count) {
      lumen_app_message(app, "That stream is no longer available");
      return;
   }
   const lumen_stream *stream = &app->live.items[index];
   if (!lumen_media_key_usable(stream->creator_did)) {
      lumen_app_message(app, "That stream is missing its playback key");
      return;
   }
   if (app->player) lumen_player_destroy(app->player);
   snprintf(app->now_playing_title, sizeof(app->now_playing_title), "%s",
            stream->title[0] ? stream->title : "Live stream");
   snprintf(app->now_playing_context, sizeof(app->now_playing_context), "%s",
            stream->creator_handle[0] ? stream->creator_handle : stream->creator_did);
   app->now_playing_duration_ms = 0;
   app->player = lumen_player_create(app->api, LUMEN_MEDIA_LIVE, stream->creator_did,
                                     stream->title, app->settings.volume,
                                     quality_max_width(app->settings.quality));
   app->previous_tab = app->tab;
   app->tab = LUMEN_TAB_PLAYER;
   app->keyboard_open = false;
   if (!app->player) {
      lumen_app_message(app, "Could not start the playback engine");
   }
}

void
lumen_app_open_video(lumen_app *app, size_t index)
{
   if (!app) return;
   size_t count = app->showing_creator_videos ? app->creator_videos.count : app->videos.count;
   if (index >= count) {
      lumen_app_message(app, "That video is no longer available");
      return;
   }
   const lumen_video *video = app->showing_creator_videos
                                  ? &app->creator_videos.items[index]
                                  : &app->videos.items[index];
   snprintf(app->now_playing_title, sizeof(app->now_playing_title), "%s",
            video->title[0] ? video->title : "Video");
   snprintf(app->now_playing_context, sizeof(app->now_playing_context), "%s",
            video->creator_handle[0] ? video->creator_handle : video->creator_did);
   if (!lumen_media_key_usable(video->uri)) {
      lumen_app_message(app, "That video is missing its playback key");
      return;
   }
   if (app->player) lumen_player_destroy(app->player);
   app->now_playing_duration_ms = video->duration_ms;
   app->player = lumen_player_create(app->api, LUMEN_MEDIA_VOD, video->uri,
                                     video->title, app->settings.volume,
                                     quality_max_width(app->settings.quality));
   app->previous_tab = app->tab;
   app->tab = LUMEN_TAB_PLAYER;
   app->keyboard_open = false;
   if (!app->player) {
      lumen_app_message(app, "Could not start the playback engine");
   }
}

void
lumen_app_open_creator(lumen_app *app, size_t index)
{
   if (!app) return;
   if (index >= app->creators.count) {
      lumen_app_message(app, "That creator is no longer available");
      return;
   }
   const lumen_creator *creator = &app->creators.items[index];
   if (!lumen_creator_did_usable(creator->did)) {
      lumen_app_message(app, "Creator details are unavailable");
      return;
   }
   if (loader_start(app, LOAD_CREATOR_VIDEOS, creator->did)) {
      /* Commit the selection only after the request is owned. If another load
       * is running, the existing selection must stay with that request. */
      snprintf(app->selected_creator_did, sizeof(app->selected_creator_did), "%s",
               creator->did);
      snprintf(app->selected_creator_handle, sizeof(app->selected_creator_handle),
               "%s", lumen_creator_title(creator));
      app->creator_reload = false; /* it was for the list being replaced */
      lumen_app_message(app, "Loading creator videos…");
   } else {
      lumen_app_message(app, "Another request is still running");
   }
}

const lumen_video_list *
lumen_app_shown_videos(const lumen_app *app)
{
   return app->showing_creator_videos ? &app->creator_videos : &app->videos;
}

bool
lumen_app_videos_more_available(const lumen_app *app)
{
   return app && lumen_video_list_more_available(lumen_app_shown_videos(app));
}

void
lumen_app_load_more_videos(lumen_app *app)
{
   if (!app || !lumen_app_videos_more_available(app)) return;
   if (app->loading) {
      /* A second press on our own request needs no new message. */
      if (!app->loading_more) {
         lumen_app_message(app, "Another request is still running");
      }
      return;
   }
   bool started =
       app->showing_creator_videos
           ? loader_start_page(app, LOAD_CREATOR_VIDEOS_MORE,
                               app->selected_creator_did, app->creator_videos.cursor)
           : loader_start(app, LOAD_VIDEOS_MORE, app->videos.cursor);
   if (started) {
      app->loading_more = true;
      lumen_app_message(app, "Loading more videos…");
   }
}

void
lumen_app_refresh_health(lumen_app *app)
{
   if (!app) return;
   if (loader_start(app, LOAD_HEALTH, NULL)) {
      lumen_app_message(app, "Checking API connectivity…");
   }
}

const char *
lumen_tab_label(lumen_tab tab)
{
   switch (tab) {
      case LUMEN_TAB_DISCOVER: return "Discover";
      case LUMEN_TAB_LIVE: return "Live";
      case LUMEN_TAB_VIDEOS: return "Videos";
      case LUMEN_TAB_CREATORS: return "Creators";
      case LUMEN_TAB_SETTINGS: return "Settings";
      case LUMEN_TAB_PLAYER: return "Watch";
      default: return "";
   }
}

void
lumen_app_update(lumen_app *app, const lumen_input *input, uint32_t now)
{
   if (!app) {
      return;
   }
   if (app->message_until && now >= app->message_until) {
      app->message[0] = '\0';
      app->message_until = 0;
   }

   consume_loader(app);

   /* Said once no other message is showing, or start-up would replace it. */
   if (app->warn_settings && !app->message[0] && app->tab != LUMEN_TAB_PLAYER) {
      app->warn_settings = false;
      if (app->settings_refused) {
         lumen_app_message(app, "Settings not read. A change keeps a .bak copy");
      }
   }

   if (app->tab == LUMEN_TAB_PLAYER && app->player) {
      lumen_player_update(app->player, now);
   }

   if (!app->loading && !app->api_ok && app->tab_fetched_at[LUMEN_TAB_SETTINGS] == 0) {
      /* The first health check has had its chance; do not block browsing if a
       * node is unreachable. The Settings screen keeps the exact status. */
      app->tab_fetched_at[LUMEN_TAB_SETTINGS] = now;
   }

   /* Creator lists are reloaded only by X, which waits out a load in flight. */
   if (!app->showing_creator_videos) {
      app->creator_reload = false;
   } else if (!app->loading && app->creator_reload &&
              app->tab == LUMEN_TAB_VIDEOS) {
      app->creator_reload = false; /* once: a failed start is not repeated */
      if (!loader_start(app, LOAD_CREATOR_VIDEOS_RELOAD,
                        app->selected_creator_did)) {
         lumen_app_message(app, "Creator videos unavailable");
      }
   }

   if (!app->loading) {
      bool live_due =
          (app->tab == LUMEN_TAB_LIVE || app->tab == LUMEN_TAB_DISCOVER) &&
          lumen_refresh_due(app->tab_ready[LUMEN_TAB_LIVE],
                            app->tab_fetched_at[LUMEN_TAB_LIVE], now, REFRESH_MS,
                            RETRY_MS);
      /* Not under a creator list: it would hold the loader "Load more" needs. */
      bool videos_due =
          !app->showing_creator_videos &&
          (app->tab == LUMEN_TAB_VIDEOS || app->tab == LUMEN_TAB_DISCOVER) &&
          lumen_refresh_due(app->tab_ready[LUMEN_TAB_VIDEOS],
                            app->tab_fetched_at[LUMEN_TAB_VIDEOS], now, REFRESH_MS,
                            RETRY_MS);
      /* Paging no longer suspends refresh. A paged list fetches the first page
       * and merges it back in, keeping the extra pages the user requested. */
      if (live_due) {
         loader_start(app, LOAD_LIVE, NULL);
      } else if (videos_due ||
                 (app->videos_reload && !app->showing_creator_videos &&
                  app->tab == LUMEN_TAB_VIDEOS)) {
         bool full = app->videos_reload || !app->videos_paged;
         if (loader_start(app, full ? LOAD_VIDEOS : LOAD_VIDEOS_REFRESH, NULL) &&
             full) {
            /* If it fails, the timed retry has to be a full load too. */
            app->videos_paged = false;
         }
      }
   }

   if (app->tab == LUMEN_TAB_CREATORS && app->query[0] && !app->loading &&
       !app->tab_ready[LUMEN_TAB_CREATORS] &&
       lumen_search_due(now, app->query_changed_at,
                        app->creator_search_retry_pending,
                        app->creator_search_failed_at, SEARCH_DEBOUNCE_MS,
                        RETRY_MS)) {
      app->tab_fetched_at[LUMEN_TAB_CREATORS] = now;
      loader_start(app, LOAD_CREATORS, app->query);
   }

   lumen_screens_update(app, input, now);
}

void
lumen_app_draw(lumen_app *app, lumen_render *render, lumen_surface_id surface)
{
   if (!app || !render) {
      return;
   }
   lumen_screens_draw(app, render, surface);
}
