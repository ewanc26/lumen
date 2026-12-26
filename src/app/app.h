#pragma once

#include "api/models.h"
#include "api/client.h"
#include "app/tab.h"
#include "input/input.h"
#include "net/image_cache.h"
#include "storage/settings.h"
#include "ui/render.h"

#include <stdbool.h>
#include <stdint.h>

#define LUMEN_QUERY_MAX 64
#define LUMEN_MESSAGE_MAX 256
#define LUMEN_MEDIA_LABEL_MAX 256

typedef struct lumen_app lumen_app;

struct lumen_app {
   bool quit;
   lumen_tab tab;
   lumen_tab previous_tab;
   int focus[LUMEN_TAB_COUNT];
   int scroll[LUMEN_TAB_COUNT];
   char query[LUMEN_QUERY_MAX];
   uint32_t query_changed_at;
   /* Timestamp of the last failed creator query. The pending flag distinguishes
    * "never failed" from a timestamp that legitimately wrapped to zero. */
   uint32_t creator_search_failed_at;
   bool creator_search_retry_pending;
   bool keyboard_open;
   int kb_page;
   int kb_row;
   int kb_col;

   char message[LUMEN_MESSAGE_MAX];
   uint32_t message_until;
   bool loading;

   bool tab_ready[LUMEN_TAB_COUNT];
   uint32_t tab_fetched_at[LUMEN_TAB_COUNT];
   bool api_ok;
   char api_status[160];

   lumen_settings settings;
   lumen_stream_list live;
   lumen_video_list videos;
   lumen_video_list creator_videos;
   lumen_creator_list creators;
   char selected_creator_did[LUMEN_DID_MAX];
   char selected_creator_handle[LUMEN_DID_MAX]; /* or else the DID */
   bool showing_creator_videos;
   char now_playing_title[LUMEN_MEDIA_LABEL_MAX];
   char now_playing_context[LUMEN_DID_MAX]; /* a handle, or else a DID */
    uint64_t now_playing_duration_ms;   /* VOD only; live leaves it at zero. */
   /* True once "Load more" has extended app->videos. Periodic refresh then
    * merges a fresh first page instead of replacing the extra pages. */
   bool videos_paged;
   bool videos_reload; /* X asked for a full reload; survives a load in flight */
   bool creator_reload; /* the same for the creator list on screen */
   bool loading_more;   /* the request in flight is for a later page */

   /* Private: owned by app.c and the loader thread. */
   lumen_render *tv;
   lumen_render *drc;
   lumen_api *api;
   char settings_path[320];
   bool settings_unsaved; /* the last save failed */
   bool settings_refused; /* the file was not read and has not been kept */
   bool warn_settings;    /* still to say so on screen */
   lumen_image_cache *tv_images;
   lumen_image_cache *drc_images;
   struct lumen_loader *loader;
   struct lumen_player *player;
};

lumen_app *lumen_app_create(lumen_render *tv, lumen_render *drc, lumen_api *api,
                            const char *settings_path);
void lumen_app_destroy(lumen_app *app);
void lumen_app_pump_images(lumen_app *app);
void lumen_app_flush_textures(lumen_app *app);

void lumen_app_update(lumen_app *app, const lumen_input *input, uint32_t now);
void lumen_app_draw(lumen_app *app, lumen_render *render, lumen_surface_id surface);

bool lumen_app_should_quit(const lumen_app *app);
void lumen_app_message(lumen_app *app, const char *message);
void lumen_app_save_settings(lumen_app *app);
void lumen_app_open_live(lumen_app *app, size_t index);
void lumen_app_open_video(lumen_app *app, size_t index);
void lumen_app_open_creator(lumen_app *app, size_t index);
/* The video list on screen: the selected creator's, or the main one. */
const lumen_video_list *lumen_app_shown_videos(const lumen_app *app);
bool lumen_app_videos_more_available(const lumen_app *app);
void lumen_app_load_more_videos(lumen_app *app);
void lumen_app_refresh_health(lumen_app *app);
const char *lumen_tab_label(lumen_tab tab);
