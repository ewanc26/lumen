#include "ui/screens.h"
#include "playback/player.h"
#include "util/buildinfo.h"
#include "util/log.h"

#include <SDL_ttf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIDEBAR_W 268
#define CARD_H 108
#define CARD_GAP 14
#define DRC_TAB_H 56
#define KEYBOARD_ROWS 5
#define KEYBOARD_COLS 10

static const lumen_tab NAV_TABS[] = {
   LUMEN_TAB_DISCOVER, LUMEN_TAB_LIVE, LUMEN_TAB_VIDEOS,
   LUMEN_TAB_CREATORS, LUMEN_TAB_SETTINGS,
};
#define NAV_TAB_COUNT ((int) (sizeof(NAV_TABS) / sizeof(NAV_TABS[0])))

static const char *const KEYBOARD_PAGES[3][KEYBOARD_ROWS] = {
   {"1234567890", "qwertyuiop", "asdfghjkl ", "zxcvbnm   ", "  <-  []  "},
   {"!@#$%^&*()", "QWERTYUIOP", "ASDFGHJKL ", "ZXCVBNM   ", "  <-  []  "},
   {"[]{}<>?/\\|", "+-=_:;\"'~`", "0123456789", ",.!       ", "  <-  []  "},
};

static int
main_tab_index(lumen_tab tab)
{
   for (int i = 0; i < NAV_TAB_COUNT; i++) {
      if (NAV_TABS[i] == tab) return i;
   }
   return 0;
}

static void
switch_tab(lumen_app *app, int direction)
{
   int index = main_tab_index(app->tab);
   index = (index + direction + NAV_TAB_COUNT) % NAV_TAB_COUNT;
   if (app->tab == LUMEN_TAB_PLAYER && app->player) {
      lumen_player_stop(app->player);
   }
   app->tab = NAV_TABS[index];
   app->keyboard_open = false;
   if (app->tab != LUMEN_TAB_VIDEOS) {
      app->showing_creator_videos = false;
   }
}

static int
item_count(const lumen_app *app)
{
   switch (app->tab) {
      case LUMEN_TAB_LIVE: return (int) app->live.count;
      case LUMEN_TAB_VIDEOS:
         if (app->showing_creator_videos) {
            return (int) app->creator_videos.count;
         }
         /* One extra row loads the next page while the cursor is valid. */
         return (int) app->videos.count + (lumen_app_videos_more_available(app) ? 1 : 0);
      case LUMEN_TAB_CREATORS: return (int) app->creators.count;
      case LUMEN_TAB_DISCOVER:
         return (int) (app->live.count > 8 ? 8 : app->live.count) +
                (int) (app->videos.count > 8 ? 8 : app->videos.count);
      case LUMEN_TAB_SETTINGS: return 9;
      case LUMEN_TAB_PLAYER: return 1;
      default: return 0;
   }
}

static int
list_top(const lumen_app *app, bool tv)
{
   if (tv) return 152;
   return app && app->tab == LUMEN_TAB_CREATORS ? 118 : 88;
}

static int
visible_rows(const lumen_metrics *m, bool tv, int top)
{
   int footer = tv ? 56 : 52;
   int usable = m->height - top - footer;
   return usable / (CARD_H + CARD_GAP) > 0 ? usable / (CARD_H + CARD_GAP) : 1;
}

static void
clamp_focus(lumen_app *app, int count, int rows)
{
   int *focus = &app->focus[app->tab];
   if (count <= 0) {
      *focus = 0;
      app->scroll[app->tab] = 0;
      return;
   }
   if (*focus < 0) *focus = 0;
   if (*focus >= count) *focus = count - 1;
   if (*focus < app->scroll[app->tab]) app->scroll[app->tab] = *focus;
   if (*focus >= app->scroll[app->tab] + rows) {
      app->scroll[app->tab] = *focus - rows + 1;
   }
   if (app->scroll[app->tab] < 0) app->scroll[app->tab] = 0;
}

static void
insert_key(lumen_app *app, char key)
{
   if (key == '\0') return;
   size_t len = strlen(app->query);
   if (len + 1 >= sizeof(app->query)) return;
   if (key == '<') {
      if (len > 0) app->query[len - 1] = '\0';
   } else if (key == '[') {
      app->kb_page = (app->kb_page + 1) % 3;
      return;
   } else if (key == ']') {
      app->kb_page = (app->kb_page + 2) % 3;
      return;
   } else if (key != ' ') {
      app->query[len] = key;
      app->query[len + 1] = '\0';
   } else if (len + 1 < sizeof(app->query)) {
      app->query[len] = ' ';
      app->query[len + 1] = '\0';
   }
   app->query_changed_at = SDL_GetTicks();
}

static void
update_keyboard(lumen_app *app, const lumen_input *input)
{
   if (input->pressed[LUMEN_BTN_BACK]) {
      size_t len = strlen(app->query);
      if (len > 0) app->query[len - 1] = '\0';
      app->query_changed_at = SDL_GetTicks();
   }
   if (input->pressed[LUMEN_BTN_X] || input->pressed[LUMEN_BTN_MENU]) {
      app->keyboard_open = false;
      return;
   }
   if (input->pressed[LUMEN_BTN_UP]) app->kb_row = (app->kb_row + KEYBOARD_ROWS - 1) % KEYBOARD_ROWS;
   if (input->pressed[LUMEN_BTN_DOWN]) app->kb_row = (app->kb_row + 1) % KEYBOARD_ROWS;
   if (input->pressed[LUMEN_BTN_LEFT]) app->kb_col = (app->kb_col + KEYBOARD_COLS - 1) % KEYBOARD_COLS;
   if (input->pressed[LUMEN_BTN_RIGHT]) app->kb_col = (app->kb_col + 1) % KEYBOARD_COLS;
   if (input->pressed[LUMEN_BTN_L]) app->kb_page = (app->kb_page + 2) % 3;
   if (input->pressed[LUMEN_BTN_R]) app->kb_page = (app->kb_page + 1) % 3;
   if (input->pressed[LUMEN_BTN_Y]) app->kb_page = (app->kb_page + 1) % 3;
   if (input->pressed[LUMEN_BTN_CONFIRM]) {
      const char *row = KEYBOARD_PAGES[app->kb_page][app->kb_row];
      char key = app->kb_col < (int) strlen(row) ? row[app->kb_col] : '\0';
      insert_key(app, key);
   }

   if (input->touch_ended && !input->touch_dragged) {
      int x = input->touch_x;
      int y = input->touch_y;
      int start_x = 36;
      int start_y = 214;
      int cell_w = 76;
      int cell_h = 46;
      if (x >= start_x && x < start_x + cell_w * KEYBOARD_COLS &&
          y >= start_y && y < start_y + cell_h * KEYBOARD_ROWS) {
         app->kb_col = (x - start_x) / cell_w;
         app->kb_row = (y - start_y) / cell_h;
         const char *row = KEYBOARD_PAGES[app->kb_page][app->kb_row];
         char key = app->kb_col < (int) strlen(row) ? row[app->kb_col] : '\0';
         insert_key(app, key);
      } else if (y >= 168 && y < 208) {
         if (x < 300) {
            size_t len = strlen(app->query);
            if (len > 0) app->query[len - 1] = '\0';
            app->query_changed_at = SDL_GetTicks();
         } else if (x < 560) {
            app->kb_page = (app->kb_page + 1) % 3;
         } else {
            app->keyboard_open = false;
         }
      }
   }
}

static void
change_setting(lumen_app *app, int row, int direction)
{
   lumen_settings *s = &app->settings;
   switch (row) {
      case 0:
         s->quality = (lumen_quality) ((s->quality + direction + 4) % 4);
         lumen_app_message(app, "Playback quality preference saved (applies on next video)");
         break;
      case 1:
         s->volume += direction * 10;
         if (s->volume < 0) s->volume = 0;
         if (s->volume > 100) s->volume = 100;
         lumen_player_set_volume(app->player, s->volume);
         break;
      case 2:
         s->text_scale = s->text_scale ? 0 : 1;
         lumen_app_message(app, "Text size applies after restarting Lumen");
         break;
      case 3:
         s->timeout_ms += direction * 5000;
         if (s->timeout_ms < 5000) s->timeout_ms = 5000;
         if (s->timeout_ms > 120000) s->timeout_ms = 120000;
         break;
      case 4:
         s->load_thumbnails = !s->load_thumbnails;
         break;
      case 5:
         lumen_app_message(app,
                           "Video is shown on both screens while playback is active");
         return;
      case 6:
         lumen_app_refresh_health(app);
         return;
      case 7:
         lumen_app_message(app,
                           "Lumen is an unofficial viewer. No Nintendo or "
                           "Stream.place endorsement is implied.");
         return;
      case 8:
         lumen_app_message(app, "Returning to the Wii U Menu…");
         app->quit = true;
         return;
      default:
         return;
   }
   lumen_app_save_settings(app);
}

static void
activate_item(lumen_app *app, int index)
{
   if (app->tab == LUMEN_TAB_SETTINGS) {
      change_setting(app, index, 1);
      return;
   }
   if (app->tab == LUMEN_TAB_LIVE) {
      lumen_app_open_live(app, (size_t) index);
      return;
   }
   if (app->tab == LUMEN_TAB_VIDEOS) {
      if (!app->showing_creator_videos && index >= (int) app->videos.count) {
         lumen_app_load_more_videos(app);
      } else {
         lumen_app_open_video(app, (size_t) index);
      }
      return;
   }
   if (app->tab == LUMEN_TAB_CREATORS) {
      lumen_app_open_creator(app, (size_t) index);
      return;
   }
   if (app->tab == LUMEN_TAB_DISCOVER) {
      int live_count = app->live.count > 8 ? 8 : (int) app->live.count;
      if (index < live_count) {
         lumen_app_open_live(app, (size_t) index);
      } else {
         lumen_app_open_video(app, (size_t) (index - live_count));
      }
   }
}

void
lumen_screens_update(lumen_app *app, const lumen_input *input, uint32_t now)
{
   if (!app || !input) return;
   (void) now;

   if (app->tab == LUMEN_TAB_CREATORS && app->keyboard_open) {
      update_keyboard(app, input);
      return;
   }

   if (input->pressed[LUMEN_BTN_L]) switch_tab(app, -1);
   if (input->pressed[LUMEN_BTN_R]) switch_tab(app, 1);
   if (input->pressed[LUMEN_BTN_MENU]) {
      if (app->tab == LUMEN_TAB_SETTINGS) {
         app->tab = app->previous_tab == LUMEN_TAB_SETTINGS ? LUMEN_TAB_DISCOVER
                                                            : app->previous_tab;
      } else {
         app->previous_tab = app->tab;
         app->tab = LUMEN_TAB_SETTINGS;
      }
      app->keyboard_open = false;
      return;
   }

   if (app->tab == LUMEN_TAB_PLAYER) {
      if (input->pressed[LUMEN_BTN_CONFIRM] && app->player) {
         lumen_player_toggle_pause(app->player);
      }
      if (input->pressed[LUMEN_BTN_BACK] || input->pressed[LUMEN_BTN_X] ||
          (app->player && lumen_player_finished(app->player))) {
         if (app->player) {
            lumen_player_destroy(app->player);
            app->player = NULL;
         }
         app->tab = app->previous_tab;
      }
      return;
   }

   int count = item_count(app);
   int rows = visible_rows(lumen_metrics_for(LUMEN_SURFACE_DRC), false,
                           list_top(app, false));
   clamp_focus(app, count, rows);

   if (input->pressed[LUMEN_BTN_UP]) {
      app->focus[app->tab]--;
      clamp_focus(app, count, rows);
   }
   if (input->pressed[LUMEN_BTN_DOWN]) {
      app->focus[app->tab]++;
      clamp_focus(app, count, rows);
   }
   if (input->pressed[LUMEN_BTN_BACK]) {
      if (app->tab == LUMEN_TAB_VIDEOS && app->showing_creator_videos) {
         app->showing_creator_videos = false;
         app->tab = LUMEN_TAB_CREATORS;
         return;
      }
      app->tab = LUMEN_TAB_DISCOVER;
      return;
   }
   if (input->pressed[LUMEN_BTN_Y] && app->tab == LUMEN_TAB_CREATORS) {
      app->keyboard_open = true;
      return;
   }
   if (input->pressed[LUMEN_BTN_X]) {
      if (app->tab == LUMEN_TAB_CREATORS) {
         app->query[0] = '\0';
         app->tab_ready[LUMEN_TAB_CREATORS] = false;
         app->keyboard_open = true;
      } else if (app->tab == LUMEN_TAB_SETTINGS) {
         lumen_app_refresh_health(app);
      } else {
         app->tab_ready[app->tab] = false;
         app->tab_fetched_at[app->tab] = 0;
      }
      return;
   }
   if (app->tab == LUMEN_TAB_SETTINGS && input->pressed[LUMEN_BTN_LEFT]) {
      change_setting(app, app->focus[app->tab], -1);
      return;
   }
   if (input->pressed[LUMEN_BTN_CONFIRM] && count > 0) {
      if (app->tab == LUMEN_TAB_CREATORS) {
         app->keyboard_open = true;
      } else {
         activate_item(app, app->focus[app->tab]);
      }
      return;
   }

   /* GamePad touch: tab strip first, then the visible list. */
   if (input->touch_ended && !input->touch_dragged) {
      int x = input->touch_x;
      int y = input->touch_y;
      if (y >= 8 && y < 8 + DRC_TAB_H) {
         int index = (x - 18) / 160;
         if (index >= 0 && index < NAV_TAB_COUNT) {
            app->tab = NAV_TABS[index];
            app->keyboard_open = false;
         }
         return;
      }
      if (app->tab == LUMEN_TAB_CREATORS && y >= 60 && y < 106) {
         app->keyboard_open = true;
         return;
      }
      int first = 88;
      int row = (y - first) / (CARD_H + CARD_GAP);
      if (row >= 0 && row < rows && x >= 20 && x < 834) {
         int index = app->scroll[app->tab] + row;
         if (index < count) {
            app->focus[app->tab] = index;
            activate_item(app, index);
         }
      }
   }
}

static void
draw_clipped(lumen_render *render, lumen_font_id font, const char *text, int x, int y,
             int max_w, SDL_Color colour)
{
   if (!text || max_w <= 0) return;
   int w = 0;
   int h = 0;
   if (TTF_SizeUTF8(render->fonts[font], text, &w, &h) == 0 && w <= max_w) {
      lumen_draw_text(render, font, text, x, y, colour);
      return;
   }
   char buffer[LUMEN_TEXT_MAX];
   size_t len = strlen(text);
   if (len >= sizeof(buffer)) len = sizeof(buffer) - 1;
   while (len > 0) {
      buffer[len] = '\0';
      memcpy(buffer, text, len);
      if (TTF_SizeUTF8(render->fonts[font], buffer, &w, &h) == 0 && w <= max_w - 12) {
         break;
      }
      len--;
   }
   if (len > 0) {
      strcat(buffer, "…");
      lumen_draw_text(render, font, buffer, x, y, colour);
   }
}

static void
draw_panel(lumen_render *render, const SDL_Rect *rect, SDL_Color fill)
{
   lumen_fill_rounded(render, rect, 14, fill);
}

static void
draw_status(lumen_app *app, lumen_render *render, lumen_surface_id surface)
{
   const lumen_metrics *m = render->metrics;
   if (app->message[0]) {
      SDL_Rect pill = {m->margin, m->height - 92, m->width - m->margin * 2, 34};
      if (surface == LUMEN_SURFACE_DRC) {
         pill.y = m->height - 92;
         pill.h = 30;
      }
      draw_panel(render, &pill, (SDL_Color) {14, 22, 54, 232});
      draw_clipped(render, LUMEN_FONT_CAPTION, app->message, pill.x + 12,
                   pill.y + 5, pill.w - 24, LUMEN_CYAN);
   }
   if (app->loading) {
      int w = 0;
      lumen_measure_text(render, LUMEN_FONT_CAPTION, "Loading…", &w, NULL);
      lumen_draw_text(render, LUMEN_FONT_CAPTION, "Loading…", m->width - m->margin - w,
                      m->height - 40, LUMEN_MUTED);
   }
}

static void
draw_nav(lumen_app *app, lumen_render *render, lumen_surface_id surface)
{
   const lumen_metrics *m = render->metrics;
   if (surface == LUMEN_SURFACE_TV) {
      SDL_Rect side = {0, 0, SIDEBAR_W, m->height};
      lumen_fill_rect(render, &side, (SDL_Color) {6, 10, 30, 234});
      lumen_draw_text(render, LUMEN_FONT_TITLE, "LUMEN", 30, 28, LUMEN_TEXT);
      lumen_draw_text(render, LUMEN_FONT_CAPTION, "unofficial viewer", 30, 92, LUMEN_MUTED);
      for (int i = 0; i < NAV_TAB_COUNT; i++) {
         SDL_Rect item = {18, 146 + i * 66, SIDEBAR_W - 36, 54};
         bool focused = NAV_TABS[i] == app->tab;
         if (focused) {
            draw_panel(render, &item, (SDL_Color) {45, 38, 104, 255});
            SDL_Rect edge = {item.x, item.y, 5, item.h};
            lumen_fill_rect(render, &edge, LUMEN_CYAN);
         }
         lumen_draw_text(render, LUMEN_FONT_HEADING, lumen_tab_label(NAV_TABS[i]),
                         item.x + 18, item.y + 10,
                         focused ? LUMEN_FOCUS : LUMEN_MUTED);
      }
      lumen_draw_text(render, LUMEN_FONT_CAPTION, "A select  B back", 30,
                      m->height - 70, LUMEN_MUTED);
      lumen_draw_text(render, LUMEN_FONT_CAPTION, "L/R sections  X refresh", 30,
                      m->height - 46, LUMEN_MUTED);
   } else {
      for (int i = 0; i < NAV_TAB_COUNT; i++) {
         SDL_Rect item = {18 + i * 160, 8, 150, DRC_TAB_H - 14};
         bool focused = NAV_TABS[i] == app->tab;
         draw_panel(render, &item,
                    focused ? (SDL_Color) {45, 38, 104, 255} : (SDL_Color) {16, 22, 54, 230});
         int w = 0;
         lumen_measure_text(render, LUMEN_FONT_BODY, lumen_tab_label(NAV_TABS[i]), &w, NULL);
         lumen_draw_text(render, LUMEN_FONT_BODY, lumen_tab_label(NAV_TABS[i]),
                         item.x + (item.w - w) / 2, item.y + 12,
                         focused ? LUMEN_FOCUS : LUMEN_MUTED);
      }
   }
}

static void
draw_thumb(lumen_app *app, lumen_render *render, lumen_surface_id surface,
           const char *url, const SDL_Rect *rect, const char *initials)
{
   lumen_image_cache *cache = surface == LUMEN_SURFACE_TV ? app->tv_images : app->drc_images;
   if (app->settings.load_thumbnails && url && url[0] &&
       cache && lumen_image_cache_draw(cache, url, rect, LUMEN_IMAGE_COVER)) {
      return;
   }
   draw_panel(render, rect, (SDL_Color) {35, 27, 78, 255});
   if (initials && initials[0]) {
      int w = 0;
      lumen_measure_text(render, LUMEN_FONT_HEADING, initials, &w, NULL);
      lumen_draw_text(render, LUMEN_FONT_HEADING, initials,
                      rect->x + (rect->w - w) / 2, rect->y + rect->h / 2 - 18, LUMEN_VIOLET);
   }
   if (cache && app->settings.load_thumbnails && url && url[0]) {
      lumen_image_cache_request(cache, url);
   }
}

static void
format_duration(uint64_t ms, char *out, size_t size)
{
   unsigned long total = (unsigned long) (ms / 1000u);
   snprintf(out, size, "%lu:%02lu", total / 60u, total % 60u);
}

static void
draw_card(lumen_app *app, lumen_render *render, lumen_surface_id surface,
          const SDL_Rect *base, int index, bool focused, const char *title,
          const char *subtitle, const char *meta, const char *thumb_url,
          SDL_Color meta_colour)
{
   lumen_draw_tile(render, base, focused);
   SDL_Rect thumb_rect = {base->x + 8, base->y + 8, 120, base->h - 16};
   draw_thumb(app, render, surface, thumb_url, &thumb_rect,
              subtitle && subtitle[0] ? subtitle : "L");

   int text_x = thumb_rect.x + thumb_rect.w + 16;
   int text_w = base->x + base->w - 16 - text_x;
   draw_clipped(render, LUMEN_FONT_BODY, title ? title : "Untitled", text_x,
                base->y + 12, text_w, LUMEN_TEXT);
   draw_clipped(render, LUMEN_FONT_CAPTION, subtitle ? subtitle : "unknown", text_x,
                base->y + 44, text_w, LUMEN_MUTED);
   draw_clipped(render, LUMEN_FONT_CAPTION, meta ? meta : "", text_x,
                base->y + 72, text_w, meta_colour);
   (void) index;
}

static void
draw_list_header(lumen_render *render, lumen_surface_id surface, const char *title,
                 const char *subtitle)
{
   const lumen_metrics *m = render->metrics;
   int x = surface == LUMEN_SURFACE_TV ? SIDEBAR_W + 42 : m->margin;
   int y = surface == LUMEN_SURFACE_TV ? 28 : 66;
   lumen_draw_text(render, LUMEN_FONT_TITLE, title, x, y, LUMEN_TEXT);
   if (surface == LUMEN_SURFACE_TV && subtitle) {
      lumen_draw_text(render, LUMEN_FONT_CAPTION, subtitle, x, y + 68, LUMEN_MUTED);
   }
}

static void
draw_browse(lumen_app *app, lumen_render *render, lumen_surface_id surface,
            const char *title, const char *subtitle)
{
   const lumen_metrics *m = render->metrics;
   bool tv = surface == LUMEN_SURFACE_TV;
   if (app->tab != LUMEN_TAB_CREATORS) {
      draw_list_header(render, surface, title, subtitle);
   }

   int count = item_count(app);
   int top = list_top(app, tv);
   int rows = visible_rows(m, tv, top);
   clamp_focus(app, count, rows);
   int x = tv ? SIDEBAR_W + 42 : 20;
   int w = m->width - x - (tv ? 42 : 20);
   int first_y = top;

   if (count == 0) {
      char empty[192];
      if (app->loading) {
         snprintf(empty, sizeof(empty), "Loading…");
      } else if (app->tab == LUMEN_TAB_CREATORS && app->query[0]) {
         snprintf(empty, sizeof(empty), "No creators match '%s'", app->query);
      } else {
         snprintf(empty, sizeof(empty), "Nothing available right now. Press X to retry.");
      }
      SDL_Rect box = {x, first_y, w, 180};
      draw_panel(render, &box, LUMEN_PANEL);
      lumen_draw_text(render, LUMEN_FONT_BODY, empty, x + 24, first_y + 30, LUMEN_MUTED);
      return;
   }

   for (int row = 0; row < rows; row++) {
      int index = app->scroll[app->tab] + row;
      if (index >= count) break;
      SDL_Rect base = {x, first_y + row * (CARD_H + CARD_GAP), w, CARD_H};
      char meta[192];
      const char *thumb = NULL;
      const char *sub = "";
      SDL_Color colour = LUMEN_MUTED;

      if (app->tab == LUMEN_TAB_LIVE) {
         const lumen_stream *s = &app->live.items[index];
         snprintf(meta, sizeof(meta), "%d watching  •  LIVE", s->viewer_count);
         colour = LUMEN_LIVE;
         thumb = s->thumbnail;
         sub = s->creator_handle[0] ? s->creator_handle : s->creator_did;
         draw_card(app, render, surface, &base, index,
                   index == app->focus[app->tab], s->title, sub, meta, thumb, colour);
      } else if (app->tab == LUMEN_TAB_VIDEOS &&
                 !app->showing_creator_videos && index >= (int) app->videos.count) {
         /* Pagination row: the D-pad and touch both reach it via item_count. */
         SDL_Rect pager = base;
         draw_panel(render, &pager, LUMEN_PANEL);
         const char *label = app->loading ? "Loading more videos…" : "Load more videos";
         int lw = 0;
         lumen_measure_text(render, LUMEN_FONT_BODY, label, &lw, NULL);
         lumen_draw_text(render, LUMEN_FONT_BODY, label, pager.x + (pager.w - lw) / 2,
                         pager.y + (pager.h - 24) / 2,
                         index == app->focus[app->tab] ? LUMEN_TEXT : LUMEN_MUTED);
      } else if (app->tab == LUMEN_TAB_VIDEOS) {
         const lumen_video_list *list = app->showing_creator_videos ? &app->creator_videos
                                                                   : &app->videos;
         const lumen_video *v = &list->items[index];
         char duration[32];
         format_duration(v->duration_ms, duration, sizeof(duration));
         snprintf(meta, sizeof(meta), "%s  •  %d views", duration, v->views);
         sub = v->creator_handle[0] ? v->creator_handle : v->creator_did;
         draw_card(app, render, surface, &base, index,
                   index == app->focus[app->tab], v->title, sub, meta, v->thumbnail, colour);
      } else if (app->tab == LUMEN_TAB_CREATORS) {
         const lumen_creator *c = &app->creators.items[index];
         snprintf(meta, sizeof(meta), "%s", c->did);
         sub = c->display_name;
         draw_card(app, render, surface, &base, index,
                   index == app->focus[app->tab], c->handle, sub, meta, c->avatar, colour);
      } else {
         int live_count = app->live.count > 8 ? 8 : (int) app->live.count;
         if (index < live_count) {
            const lumen_stream *s = &app->live.items[index];
            snprintf(meta, sizeof(meta), "%d watching  •  LIVE", s->viewer_count);
            colour = LUMEN_LIVE;
            sub = s->creator_handle[0] ? s->creator_handle : s->creator_did;
            draw_card(app, render, surface, &base, index,
                      index == app->focus[app->tab], s->title, sub, meta, s->thumbnail, colour);
         } else {
            const lumen_video *v = &app->videos.items[index - live_count];
            char duration[32];
            format_duration(v->duration_ms, duration, sizeof(duration));
            snprintf(meta, sizeof(meta), "%s  •  %d views", duration, v->views);
            sub = v->creator_handle[0] ? v->creator_handle : v->creator_did;
            draw_card(app, render, surface, &base, index,
                      index == app->focus[app->tab], v->title, sub, meta, v->thumbnail, colour);
         }
      }
   }
}

static void
draw_search(lumen_app *app, lumen_render *render, lumen_surface_id surface)
{
   const lumen_metrics *m = render->metrics;
   SDL_Rect field = surface == LUMEN_SURFACE_TV
                        ? (SDL_Rect) {SIDEBAR_W + 42, 122, m->width - SIDEBAR_W - 84, 56}
                        : (SDL_Rect) {20, 64, m->width - 40, 42};
   draw_panel(render, &field, (SDL_Color) {18, 24, 58, 245});
   char label[LUMEN_QUERY_MAX + 32];
   snprintf(label, sizeof(label), "Search creators: %s%s", app->query,
            app->keyboard_open ? "_" : "");
   draw_clipped(render, LUMEN_FONT_BODY, label, field.x + 14, field.y + 12,
                field.w - 28, LUMEN_TEXT);
   if (surface == LUMEN_SURFACE_TV) {
      lumen_draw_text(render, LUMEN_FONT_CAPTION,
                      "Y opens the keyboard. Prefix search only, as provided by Stream.place.",
                      SIDEBAR_W + 42, 76, LUMEN_MUTED);
   }
}

static void
draw_keyboard(lumen_app *app, lumen_render *render)
{
   const lumen_metrics *m = render->metrics;
   SDL_Rect backdrop = {0, 0, m->width, m->height};
   lumen_fill_rect(render, &backdrop, (SDL_Color) {4, 7, 20, 226});
   SDL_Rect panel = {20, 16, m->width - 40, m->height - 60};
   draw_panel(render, &panel, (SDL_Color) {16, 20, 52, 255});
   lumen_draw_text(render, LUMEN_FONT_HEADING, "Creator search", 42, 30, LUMEN_TEXT);

   for (int i = 0; i < 3; i++) {
      SDL_Rect b = {42 + i * 250, 168, 230, 38};
      bool active = i == app->kb_page;
      draw_panel(render, &b, active ? (SDL_Color) {52, 44, 118, 255}
                                    : (SDL_Color) {28, 32, 72, 255});
      lumen_draw_text(render, LUMEN_FONT_CAPTION,
                      i == 0 ? "lower" : i == 1 ? "upper" : "symbols",
                      b.x + 12, b.y + 8, active ? LUMEN_FOCUS : LUMEN_MUTED);
   }

   for (int row = 0; row < KEYBOARD_ROWS; row++) {
      const char *chars = KEYBOARD_PAGES[app->kb_page][row];
      for (int col = 0; col < KEYBOARD_COLS; col++) {
         SDL_Rect key = {36 + col * 76, 214 + row * 46, 70, 40};
         bool focused = row == app->kb_row && col == app->kb_col;
         draw_panel(render, &key, focused ? (SDL_Color) {60, 51, 132, 255}
                                         : (SDL_Color) {24, 29, 68, 255});
         char text[2] = {col < (int) strlen(chars) ? chars[col] : ' ', '\0'};
         if (text[0] == '<') snprintf(text, sizeof(text), "<");
         int w = 0;
         lumen_measure_text(render, LUMEN_FONT_BODY, text, &w, NULL);
         lumen_draw_text(render, LUMEN_FONT_BODY, text, key.x + (key.w - w) / 2,
                         key.y + 7, focused ? LUMEN_FOCUS : LUMEN_TEXT);
      }
   }
   lumen_draw_hints(render, "A insert  B delete  Y/L/R page", "X/Menu close");
}

static void
setting_row(lumen_app *app, lumen_render *render, const SDL_Rect *rect, int index,
            const char *label, const char *value)
{
   bool focused = app->focus[LUMEN_TAB_SETTINGS] == index;
   lumen_draw_tile(render, rect, focused);
   lumen_draw_text(render, LUMEN_FONT_BODY, label, rect->x + 18, rect->y + 14,
                   focused ? LUMEN_FOCUS : LUMEN_TEXT);
   int w = 0;
   lumen_measure_text(render, LUMEN_FONT_BODY, value, &w, NULL);
   draw_clipped(render, LUMEN_FONT_BODY, value, rect->x + rect->w - w - 20,
                rect->y + 14, rect->w / 2, LUMEN_CYAN);
}

static void
draw_settings(lumen_app *app, lumen_render *render, lumen_surface_id surface)
{
   const lumen_metrics *m = render->metrics;
   bool tv = surface == LUMEN_SURFACE_TV;
   draw_list_header(render, surface, "Settings", "Playback, interface and network");

   int count = item_count(app);
   int top = list_top(app, tv);
   int rows = visible_rows(m, tv, top);
   clamp_focus(app, count, rows);
   int x = tv ? SIDEBAR_W + 42 : 20;
   int w = m->width - x - (tv ? 42 : 20);
   int first_y = top;
   char buffer[128];

   const char *labels[] = {
      "Playback quality", "Volume", "Text size", "Network timeout",
      "Load thumbnails", "GamePad playback", "API connection",
      "About Lumen", "Exit to Wii U Menu",
   };
   const char *values[9] = {0};
   values[0] = lumen_quality_label(app->settings.quality);
   snprintf(buffer, sizeof(buffer), "%d%%", app->settings.volume);
   values[1] = buffer;
   values[2] = app->settings.text_scale ? "Large (restart)" : "Normal";
   snprintf(buffer + 64, sizeof(buffer) - 64, "%ld ms", app->settings.timeout_ms);
   values[3] = buffer + 64;
   values[4] = app->settings.load_thumbnails ? "On" : "Off";
   values[5] = "On";
   values[6] = app->api_ok ? "Connected" : app->api_status;
   values[7] = lumen_build_describe();
   values[8] = "A / B";

   for (int row = 0; row < rows && row < count; row++) {
      int index = app->scroll[LUMEN_TAB_SETTINGS] + row;
      SDL_Rect rect = {x, first_y + row * (CARD_H + CARD_GAP), w, CARD_H};
      setting_row(app, render, &rect, index, labels[index], values[index]);
   }
}

static void
draw_player(lumen_app *app, lumen_render *render, lumen_surface_id surface)
{
   const lumen_metrics *m = render->metrics;
   bool tv = surface == LUMEN_SURFACE_TV;
   SDL_Rect area = tv ? (SDL_Rect) {0, 0, m->width, m->height - 54}
                      : (SDL_Rect) {0, 0, m->width, m->height - 52};
   if (app->player && lumen_player_draw(app->player, render, &area, !tv)) {
      /* The player drew its own video frame. */
   } else {
      draw_panel(render, &area, (SDL_Color) {3, 6, 18, 255});
      lumen_draw_text(render, LUMEN_FONT_HEADING, "Lumen playback", 40, 40, LUMEN_TEXT);
      const char *status = app->player ? lumen_player_status(app->player)
                                       : "No active playback";
      draw_clipped(render, LUMEN_FONT_BODY, status, 40, 96, m->width - 80, LUMEN_MUTED);
   }

   SDL_Rect bar = {0, area.h, m->width, m->height - area.h};
   lumen_fill_rect(render, &bar, (SDL_Color) {5, 8, 26, 245});
   const char *hint = tv ? "A pause/resume  B stop  L/R switch sections"
                         : "A pause/resume  B stop  touch controls below";
   lumen_draw_text(render, LUMEN_FONT_CAPTION, hint, 20, area.h + 14, LUMEN_MUTED);
}

void
lumen_screens_draw(lumen_app *app, lumen_render *render, lumen_surface_id surface)
{
   if (!app || !render) return;
   if (app->tab != LUMEN_TAB_PLAYER) {
      draw_nav(app, render, surface);
   }
   switch (app->tab) {
      case LUMEN_TAB_DISCOVER:
         draw_browse(app, render, surface, "Discover", "Live now and recent videos");
         break;
      case LUMEN_TAB_LIVE:
         draw_browse(app, render, surface, "Live", "Streams on Stream.place right now");
         break;
      case LUMEN_TAB_VIDEOS:
         draw_browse(app, render, surface,
                     app->showing_creator_videos ? app->selected_creator_handle : "Videos",
                     "Recent recordings");
         break;
      case LUMEN_TAB_CREATORS:
         draw_search(app, render, surface);
         draw_browse(app, render, surface, "Creators", "Find a creator by handle prefix");
         if (app->keyboard_open && surface == LUMEN_SURFACE_DRC) {
            draw_keyboard(app, render);
         }
         break;
      case LUMEN_TAB_SETTINGS:
         draw_settings(app, render, surface);
         break;
      case LUMEN_TAB_PLAYER:
         draw_player(app, render, surface);
         break;
      default:
         break;
   }
   if (app->tab != LUMEN_TAB_PLAYER) {
      draw_status(app, render, surface);
      const char *right = surface == LUMEN_SURFACE_TV ? "Lumen • unofficial viewer" : "A select";
      lumen_draw_hints(render, "D-pad move  A open  B back", right);
   }
}
