#include "ui/screens.h"

#include "app/list_view.h"
#include "app/refresh.h"
#include "app/request_match.h"
#include "playback/player.h"
#include "ui/duration.h"
#include "ui/layout.h"
#include "util/buildinfo.h"
#include "util/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIDEBAR_W LUMEN_UI_SIDEBAR_W
#define KEYBOARD_ROWS LUMEN_UI_KB_ROWS
#define KEYBOARD_COLS LUMEN_UI_KB_COLS
#define KEYBOARD_TOTAL_ROWS LUMEN_UI_KB_TOTAL_ROWS
#define KEYBOARD_ACTION_ROW LUMEN_UI_KB_ACTION_ROW
#define KEYBOARD_ACTION_COLS LUMEN_UI_KB_ACTION_COLS

static SDL_Rect to_sdl_rect(lumen_ui_rect rect);
static lumen_ui_rect to_ui_rect(SDL_Rect rect);

static const lumen_tab NAV_TABS[] = {
   LUMEN_TAB_DISCOVER, LUMEN_TAB_LIVE, LUMEN_TAB_VIDEOS,
   LUMEN_TAB_CREATORS, LUMEN_TAB_SETTINGS,
};
#define NAV_TAB_COUNT ((int) (sizeof(NAV_TABS) / sizeof(NAV_TABS[0])))

_Static_assert(NAV_TAB_COUNT == LUMEN_NAV_COUNT, "nav count mismatch");
_Static_assert(LUMEN_TAB_DISCOVER == LUMEN_NAV_DISCOVER, "nav id mismatch");
_Static_assert(LUMEN_TAB_LIVE == LUMEN_NAV_LIVE, "nav id mismatch");
_Static_assert(LUMEN_TAB_VIDEOS == LUMEN_NAV_VIDEOS, "nav id mismatch");
_Static_assert(LUMEN_TAB_CREATORS == LUMEN_NAV_CREATORS, "nav id mismatch");
_Static_assert(LUMEN_TAB_SETTINGS == LUMEN_NAV_SETTINGS, "nav id mismatch");
_Static_assert(LUMEN_TAB_PLAYER == LUMEN_NAV_PLAYER, "nav id mismatch");

static const char *const KEYBOARD_PAGES[LUMEN_UI_KB_PAGES][KEYBOARD_ROWS] = {
   {"1234567890", "qwertyuiop", "asdfghjkl ", "zxcvbnm   ", "  <-  []  "},
   {"!@#$%^&*()", "QWERTYUIOP", "ASDFGHJKL ", "ZXCVBNM   ", "  <-  []  "},
   {"[]{}<>?/\\|", "+-=_:;\"'~`", "0123456789", ",.!       ", "  <-  []  "},
};

_Static_assert(sizeof(KEYBOARD_PAGES) / sizeof(KEYBOARD_PAGES[0]) ==
                   LUMEN_UI_KB_PAGES,
               "keyboard page count mismatch");

static void
leave_player(lumen_app *app)
{
   if (app->tab != LUMEN_TAB_PLAYER) {
      return;
   }
   if (app->player) {
      lumen_player_destroy(app->player);
      app->player = NULL;
   }
   app->tab = app->previous_tab == LUMEN_TAB_PLAYER ? LUMEN_TAB_DISCOVER
                                                    : app->previous_tab;
}

static void
select_tab(lumen_app *app, lumen_tab tab)
{
   if (app->tab == tab) {
      return;
   }
   leave_player(app);
   lumen_tab back = app->tab;
   if (back != LUMEN_TAB_SETTINGS && back != LUMEN_TAB_PLAYER) {
      app->previous_tab = back;
   }
   app->tab = tab;
   app->keyboard_open = false;
   if (tab != LUMEN_TAB_VIDEOS) {
      app->showing_creator_videos = false;
   }
}

static void
switch_tab(lumen_app *app, int direction)
{
   int index = lumen_layout_next_nav((int) app->tab, (int) app->previous_tab, direction);
   select_tab(app, NAV_TABS[index]);
}

static int
item_count(const lumen_app *app)
{
   switch (app->tab) {
      case LUMEN_TAB_LIVE: return (int) app->live.count;
      case LUMEN_TAB_VIDEOS:
         /* One extra row loads the next page while the cursor is valid. */
         return (int) lumen_app_shown_videos(app)->count +
                (lumen_app_videos_more_available(app) ? 1 : 0);
      case LUMEN_TAB_CREATORS: return (int) app->creators.count;
      case LUMEN_TAB_DISCOVER:
         return (int) (app->live.count > LUMEN_UI_DISCOVER_MAX_PER_KIND
                           ? LUMEN_UI_DISCOVER_MAX_PER_KIND
                           : app->live.count) +
                (int) (app->videos.count > LUMEN_UI_DISCOVER_MAX_PER_KIND
                           ? LUMEN_UI_DISCOVER_MAX_PER_KIND
                           : app->videos.count);
      case LUMEN_TAB_SETTINGS: return LUMEN_UI_SETTINGS_ROWS;
      case LUMEN_TAB_PLAYER: return 1;
      default: return 0;
   }
}

static int
list_top(const lumen_app *app, bool tv)
{
   return lumen_layout_list_top(tv, app && app->tab == LUMEN_TAB_CREATORS);
}

static int
visible_rows(const lumen_metrics *m, bool tv, int top)
{
   int footer = tv ? LUMEN_UI_TV_FOOTER : LUMEN_UI_DRC_FOOTER;
   return lumen_layout_visible_rows(m->height, top, footer);
}

static void
clamp_focus(lumen_app *app, int count, int rows)
{
   lumen_layout_clamp_focus(&app->focus[app->tab], &app->scroll[app->tab],
                            count, rows);
}

static void
clear_creator_search(lumen_app *app)
{
   lumen_creator_query_clear(app->query, sizeof(app->query), &app->creators,
                             &app->focus[LUMEN_TAB_CREATORS],
                             &app->scroll[LUMEN_TAB_CREATORS],
                             &app->tab_ready[LUMEN_TAB_CREATORS],
                             &app->tab_fetched_at[LUMEN_TAB_CREATORS],
                             &app->query_changed_at,
                             &app->creator_search_retry_pending,
                             &app->creator_search_failed_at);
}

static void
mark_creator_query_changed(lumen_app *app)
{
   app->query_changed_at = SDL_GetTicks();
   app->tab_ready[LUMEN_TAB_CREATORS] = false;
   app->creator_search_retry_pending = false;
   app->creator_search_failed_at = 0;
}

static void
insert_key(lumen_app *app, char key)
{
   if (key == '\0') return;
   size_t len = strlen(app->query);
   if (len + 1 >= sizeof(app->query)) return;
   app->query[len] = key;
   app->query[len + 1] = '\0';
   mark_creator_query_changed(app);
}

static void
delete_last_key(lumen_app *app)
{
   size_t len = strlen(app->query);
   if (len > 0) {
      app->query[len - 1] = '\0';
      if (app->query[0] == '\0') {
         clear_creator_search(app);
      } else {
         mark_creator_query_changed(app);
      }
   }
}

static void
keyboard_action(lumen_app *app, int action)
{
   if (action == 0) {
      delete_last_key(app);
   } else if (action == 1) {
      app->kb_page = (app->kb_page + 1) % LUMEN_UI_KB_PAGES;
   } else if (action == 2) {
      app->keyboard_open = false;
   }
}

static void
insert_focused_key(lumen_app *app)
{
   if (app->kb_row < 0 || app->kb_row >= KEYBOARD_ROWS) {
      return;
   }
   const char *row = KEYBOARD_PAGES[app->kb_page][app->kb_row];
   char key = app->kb_col < (int) strlen(row) ? row[app->kb_col] : '\0';
   insert_key(app, key);
}

static void
open_keyboard(lumen_app *app)
{
   /* Reopening must start on a character: the previous session may have ended
    * on Close, which would otherwise be activated by the next A press. */
   app->keyboard_open = true;
   lumen_layout_kb_reset(&app->kb_page, &app->kb_row, &app->kb_col);
}

static void
update_keyboard(lumen_app *app, const lumen_input *input)
{
   if (input->pressed[LUMEN_BTN_X] || input->pressed[LUMEN_BTN_MENU]) {
      app->keyboard_open = false;
      return;
   }
   if (input->pressed[LUMEN_BTN_BACK]) {
      delete_last_key(app);
   }
   /* R and Y are two labels for the same forward page turn; with L they form
    * one conflict rather than two turns in opposite directions. */
   int page_dir = lumen_layout_nav_direction(
       input->pressed[LUMEN_BTN_L],
       input->pressed[LUMEN_BTN_R] || input->pressed[LUMEN_BTN_Y]);
   if (page_dir != 0) {
      app->kb_page = (app->kb_page + page_dir + LUMEN_UI_KB_PAGES) %
                     LUMEN_UI_KB_PAGES;
   }

   int cols = app->kb_row == KEYBOARD_ACTION_ROW ? KEYBOARD_ACTION_COLS : KEYBOARD_COLS;
   int row_dir = lumen_layout_nav_direction(input->pressed[LUMEN_BTN_UP],
                                            input->pressed[LUMEN_BTN_DOWN]);
   if (row_dir != 0) {
      app->kb_row = (app->kb_row + row_dir + KEYBOARD_TOTAL_ROWS) %
                    KEYBOARD_TOTAL_ROWS;
      cols = app->kb_row == KEYBOARD_ACTION_ROW ? KEYBOARD_ACTION_COLS : KEYBOARD_COLS;
      if (app->kb_col >= cols) app->kb_col = cols - 1;
   }
   int col_dir = lumen_layout_nav_direction(input->pressed[LUMEN_BTN_LEFT],
                                            input->pressed[LUMEN_BTN_RIGHT]);
   if (col_dir != 0) {
      app->kb_col = (app->kb_col + col_dir + cols) % cols;
   }
   if (input->pressed[LUMEN_BTN_CONFIRM]) {
      if (app->kb_row == KEYBOARD_ACTION_ROW) {
         keyboard_action(app, app->kb_col);
      } else {
         insert_focused_key(app);
      }
      return;
   }

   if (input->touch_ended && !input->touch_dragged) {
      int x = input->touch_x;
      int y = input->touch_y;
      int page = lumen_layout_kb_page_at(x, y);
      if (page >= 0) {
         app->kb_page = page;
         return;
      }
      int row = 0;
      int col = 0;
      if (lumen_layout_kb_key_at(x, y, &row, &col)) {
         app->kb_row = row;
         app->kb_col = col;
         insert_focused_key(app);
         return;
      }
      int action = lumen_layout_kb_action_at(x, y);
      if (action >= 0) {
         app->kb_row = KEYBOARD_ACTION_ROW;
         app->kb_col = action;
         keyboard_action(app, action);
      }
   }
}

static void
change_setting(lumen_app *app, int row, int direction)
{
   lumen_settings *s = &app->settings;
   switch (row) {
      case 0:
         s->quality = lumen_quality_step(s->quality, direction);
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
         lumen_render_set_text_scale(app->tv, s->text_scale);
         lumen_render_set_text_scale(app->drc, s->text_scale);
         lumen_app_message(app, "Text size updated on both screens");
         break;
      case 3:
         s->timeout_ms += direction * 5000;
         if (s->timeout_ms < 5000) s->timeout_ms = 5000;
         if (s->timeout_ms > 120000) s->timeout_ms = 120000;
         lumen_api_set_timeout(app->api, s->timeout_ms);
         lumen_app_message(app, "Network timeout updated for future requests");
         break;
      case 4:
         s->load_thumbnails = !s->load_thumbnails;
         break;
      case 5:
         s->off_tv_playback = !s->off_tv_playback;
         lumen_app_message(app, s->off_tv_playback
                                    ? "TV video off; playback continues on the GamePad"
                                    : "TV video on");
         break;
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
      if (index >= (int) lumen_app_shown_videos(app)->count) {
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

   int tab_dir = lumen_layout_nav_direction(input->pressed[LUMEN_BTN_L],
                                            input->pressed[LUMEN_BTN_R]);
   if (tab_dir != 0) {
      switch_tab(app, tab_dir);
   }
   if (input->pressed[LUMEN_BTN_MENU]) {
      leave_player(app);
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
      if (input->pressed[LUMEN_BTN_BACK] || input->pressed[LUMEN_BTN_X]) {
         leave_player(app);
      } else if (app->player && lumen_player_finished(app->player)) {
         lumen_app_message(app, "Playback finished");
         leave_player(app);
      }
      return;
   }

   int count = item_count(app);
   int rows = visible_rows(lumen_metrics_for(LUMEN_SURFACE_DRC), false,
                           list_top(app, false));
   clamp_focus(app, count, rows);

   int focus_dir = lumen_layout_nav_direction(input->pressed[LUMEN_BTN_UP],
                                              input->pressed[LUMEN_BTN_DOWN]);
   if (focus_dir != 0) {
      app->focus[app->tab] += focus_dir;
      clamp_focus(app, count, rows);
   }
   if (input->pressed[LUMEN_BTN_BACK]) {
      if (app->tab == LUMEN_TAB_VIDEOS && app->showing_creator_videos) {
         select_tab(app, LUMEN_TAB_CREATORS);
      } else {
         select_tab(app, LUMEN_TAB_DISCOVER);
      }
      return;
   }
   if (input->pressed[LUMEN_BTN_Y] && app->tab == LUMEN_TAB_CREATORS) {
      open_keyboard(app);
      return;
   }
   if (input->pressed[LUMEN_BTN_X]) {
      if (app->tab == LUMEN_TAB_CREATORS) {
         clear_creator_search(app);
         open_keyboard(app);
      } else if (app->tab == LUMEN_TAB_SETTINGS) {
         lumen_app_refresh_health(app);
      } else if (app->tab == LUMEN_TAB_VIDEOS && app->showing_creator_videos) {
         app->creator_reload = true;
      } else {
         /* Merging keeps a rejected cursor, so only a full reload clears it. */
         if (app->tab == LUMEN_TAB_VIDEOS &&
             lumen_video_list_paging_failed(&app->videos)) {
            app->videos_reload = true;
         }
         lumen_refresh_request(app->tab, app->tab_ready, app->tab_fetched_at);
      }
      return;
   }
   int setting_dir = lumen_layout_nav_direction(input->pressed[LUMEN_BTN_LEFT],
                                                input->pressed[LUMEN_BTN_RIGHT]);
   if (app->tab == LUMEN_TAB_SETTINGS && setting_dir != 0 &&
       lumen_layout_settings_adjustable(app->focus[app->tab])) {
      change_setting(app, app->focus[app->tab], setting_dir);
      return;
   }
   if (input->pressed[LUMEN_BTN_CONFIRM] && count > 0) {
      activate_item(app, app->focus[app->tab]);
      return;
   }
   /* With no results, A is a convenient way to open the creator keyboard. */
   if (input->pressed[LUMEN_BTN_CONFIRM] && app->tab == LUMEN_TAB_CREATORS) {
      open_keyboard(app);
      return;
   }

   /* GamePad touch: tab strip first, then the visible list. */
   if (input->touch_ended && !input->touch_dragged) {
      int x = input->touch_x;
      int y = input->touch_y;
      int tab = lumen_layout_tab_at(x, y);
      if (tab >= 0) {
         select_tab(app, NAV_TABS[tab]);
         return;
      }
      const lumen_metrics *m = lumen_metrics_for(LUMEN_SURFACE_DRC);
      if (app->tab == LUMEN_TAB_CREATORS && y >= LUMEN_UI_DRC_SEARCH_Y &&
          y < LUMEN_UI_DRC_SEARCH_Y + LUMEN_UI_DRC_SEARCH_H &&
          x >= LUMEN_UI_DRC_SEARCH_X && x < m->width - LUMEN_UI_DRC_SEARCH_X) {
         open_keyboard(app);
         return;
      }
      int row = lumen_layout_row_at(y, list_top(app, false), rows);
      if (row >= 0 && x >= LUMEN_UI_DRC_SEARCH_X && x < m->width - LUMEN_UI_DRC_SEARCH_X) {
         int index = app->scroll[app->tab] + row;
         if (index < count) {
            app->focus[app->tab] = index;
            if (app->tab == LUMEN_TAB_SETTINGS) {
               lumen_ui_rect row_rect = lumen_layout_list_row_rect(
                   LUMEN_UI_DRC_SEARCH_X, list_top(app, false),
                   m->width - LUMEN_UI_DRC_SEARCH_X * 2, row);
               int direction = lumen_layout_settings_touch_direction(x, row_rect, index);
               if (direction != 0) {
                  change_setting(app, index, direction);
               } else {
                  activate_item(app, index);
               }
            } else {
               activate_item(app, index);
            }
         }
      }
   }
}

typedef struct {
   lumen_render *render;
   lumen_font_id font;
} ui_measure_ctx;

static bool
measure_ui_text(void *ctx, const char *text, int *width)
{
   ui_measure_ctx *measure = ctx;
   return lumen_render_measure_text(measure->render, measure->font, text, width, NULL);
}

static void
draw_clipped(lumen_render *render, lumen_font_id font, const char *text, int x, int y,
             int max_w, SDL_Color colour)
{
   if (!render || !text || max_w <= 0) {
      return;
   }
   ui_measure_ctx ctx = {render, font};
   char buffer[LUMEN_TEXT_MAX];
   if (!lumen_layout_ellipsize(text, max_w, measure_ui_text, &ctx, buffer,
                               sizeof(buffer))) {
      return;
   }
   lumen_draw_text(render, font, buffer, x, y, colour);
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
   const char *text = lumen_settings_status(app->message, app->settings_old);
   if (text) {
      lumen_ui_rect rect = lumen_layout_status_pill(
          surface == LUMEN_SURFACE_TV, m->width, m->height, app->keyboard_open);
      if (rect.w <= 0 || rect.h <= 0) return;
      SDL_Rect pill = to_sdl_rect(rect);
      draw_panel(render, &pill, (SDL_Color) {14, 22, 54, 232});
      draw_clipped(render, LUMEN_FONT_CAPTION, text, rect.x + 12,
                   rect.y + 5, rect.w - 24, LUMEN_CYAN);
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
         SDL_Rect item = to_sdl_rect(lumen_layout_tv_nav_rect(i));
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
      for (int i = 0; i < LUMEN_UI_TV_SIDEBAR_HINT_ROWS; i++) {
         lumen_ui_rect hint = lumen_layout_tv_sidebar_hint(m->height, i);
         if (hint.h <= 0) continue;
         const char *text = i == 0 ? "A select  B back" : "L/R sections  X refresh";
         draw_clipped(render, LUMEN_FONT_CAPTION, text, hint.x, hint.y, hint.w,
                      LUMEN_MUTED);
      }
   } else {
      for (int i = 0; i < NAV_TAB_COUNT; i++) {
         SDL_Rect item = to_sdl_rect(lumen_layout_tab_rect(i));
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
           const char *url, const SDL_Rect *rect, const char *label)
{
   lumen_image_cache *cache = surface == LUMEN_SURFACE_TV ? app->tv_images : app->drc_images;
   if (app->settings.load_thumbnails && url && url[0] &&
       cache && lumen_image_cache_draw(cache, url, rect, LUMEN_IMAGE_COVER)) {
      return;
   }
   draw_panel(render, rect, (SDL_Color) {35, 27, 78, 255});
   char initials[9] = {0};
   lumen_layout_initials(label && label[0] ? label : "L", initials, sizeof(initials));
   if (initials[0]) {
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
draw_card(lumen_app *app, lumen_render *render, lumen_surface_id surface,
          const SDL_Rect *base, int index, bool focused, const char *title,
          const char *subtitle, const char *meta, const char *thumb_url,
          SDL_Color meta_colour)
{
   lumen_draw_tile(render, base, focused);
   lumen_ui_rect card = to_ui_rect(*base);
   SDL_Rect thumb_rect = to_sdl_rect(lumen_layout_card_thumb_rect(card));
   draw_thumb(app, render, surface, thumb_url, &thumb_rect,
              subtitle && subtitle[0] ? subtitle : "L");

   int text_x = lumen_layout_card_text_x(card);
   int text_w = lumen_layout_card_text_width(card);
   draw_clipped(render, LUMEN_FONT_BODY, title ? title : "Untitled", text_x,
                lumen_layout_card_text_y(card, 0), text_w, LUMEN_TEXT);
   draw_clipped(render, LUMEN_FONT_CAPTION, subtitle ? subtitle : "unknown", text_x,
                lumen_layout_card_text_y(card, 1), text_w, LUMEN_MUTED);
   draw_clipped(render, LUMEN_FONT_CAPTION, meta ? meta : "", text_x,
                lumen_layout_card_text_y(card, 2), text_w, meta_colour);
   (void) index;
}

static void
draw_list_header(lumen_render *render, lumen_surface_id surface, const char *title,
                 const char *subtitle)
{
   const lumen_metrics *m = render->metrics;
   int x = surface == LUMEN_SURFACE_TV ? SIDEBAR_W + 42 : m->margin;
   int y = surface == LUMEN_SURFACE_TV ? 28 : LUMEN_UI_DRC_HEADER_Y;
   draw_clipped(render, LUMEN_FONT_TITLE, title, x, y,
                lumen_layout_header_width(surface == LUMEN_SURFACE_TV, m->width),
                LUMEN_TEXT);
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
   int x = lumen_layout_content_x(tv);
   int w = lumen_layout_content_width(tv, m->width);
   int first_y = top;

   if (count == 0) {
      char empty[192];
      if (app->loading) {
         snprintf(empty, sizeof(empty), "Loading…");
      } else if (app->tab == LUMEN_TAB_CREATORS && app->query[0]) {
         snprintf(empty, sizeof(empty), "No creators match '%s'", app->query);
      } else if (app->tab == LUMEN_TAB_CREATORS) {
         snprintf(empty, sizeof(empty), "Press Y to search for a creator by handle");
      } else if (app->tab == LUMEN_TAB_LIVE) {
         snprintf(empty, sizeof(empty), "No live streams right now. Press X to retry.");
      } else if (app->tab == LUMEN_TAB_VIDEOS) {
         snprintf(empty, sizeof(empty), "No videos available. Press X to retry.");
      } else {
         snprintf(empty, sizeof(empty), "Nothing available right now. Press X to retry.");
      }
      SDL_Rect box = {x, first_y, w, 180};
      draw_panel(render, &box, LUMEN_PANEL);
      draw_clipped(render, LUMEN_FONT_BODY, empty, x + 24, first_y + 30, w - 48,
                   LUMEN_MUTED);
      return;
   }

   for (int row = 0; row < rows; row++) {
      int index = app->scroll[app->tab] + row;
      if (index >= count) break;
      SDL_Rect base = to_sdl_rect(lumen_layout_list_row_rect(x, first_y, w, row));
      char meta[LUMEN_DID_MAX]; /* a creator card shows the DID here */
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
                 index >= (int) lumen_app_shown_videos(app)->count) {
         /* Pagination row: the D-pad and touch both reach it via item_count. */
         SDL_Rect pager = base;
         draw_panel(render, &pager, LUMEN_PANEL);
         const char *label =
             app->loading_more ? "Loading more videos…" : "Load more videos";
         int lw = 0;
         lumen_measure_text(render, LUMEN_FONT_BODY, label, &lw, NULL);
         lumen_draw_text(render, LUMEN_FONT_BODY, label, pager.x + (pager.w - lw) / 2,
                         pager.y + (pager.h - 24) / 2,
                         index == app->focus[app->tab] ? LUMEN_TEXT : LUMEN_MUTED);
      } else if (app->tab == LUMEN_TAB_VIDEOS) {
         const lumen_video_list *list = lumen_app_shown_videos(app);
         const lumen_video *v = &list->items[index];
         char duration[32];
         lumen_format_duration(v->duration_ms, duration, sizeof(duration));
         snprintf(meta, sizeof(meta), "%s  •  %d views", duration, v->views);
         sub = v->creator_handle[0] ? v->creator_handle : v->creator_did;
         draw_card(app, render, surface, &base, index,
                   index == app->focus[app->tab], v->title, sub, meta, v->thumbnail, colour);
      } else if (app->tab == LUMEN_TAB_CREATORS) {
         const lumen_creator *c = &app->creators.items[index];
         /* Not again if the DID is already the title. */
         snprintf(meta, sizeof(meta), "%s", c->handle[0] ? c->did : "");
         sub = c->display_name;
         draw_card(app, render, surface, &base, index,
                   index == app->focus[app->tab], lumen_creator_title(c), sub, meta,
                   c->avatar, colour);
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
            lumen_format_duration(v->duration_ms, duration, sizeof(duration));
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
   SDL_Rect field = to_sdl_rect(lumen_layout_search_rect(surface == LUMEN_SURFACE_TV));
   draw_panel(render, &field, (SDL_Color) {18, 24, 58, 245});
   char label[LUMEN_QUERY_MAX + 32];
   snprintf(label, sizeof(label), "Search creators: %s%s", app->query,
            app->keyboard_open ? "_" : "");
   draw_clipped(render, LUMEN_FONT_BODY, label, field.x + 14, field.y + 12,
                field.w - 28, LUMEN_TEXT);
   if (surface == LUMEN_SURFACE_TV && !app->keyboard_open) {
      lumen_draw_text(render, LUMEN_FONT_CAPTION,
                      "Y opens the keyboard. Prefix search only, as provided by Stream.place.",
                      SIDEBAR_W + 42, 76, LUMEN_MUTED);
   }
}

static SDL_Rect
to_sdl_rect(lumen_ui_rect rect)
{
   SDL_Rect out = {rect.x, rect.y, rect.w, rect.h};
   return out;
}

static lumen_ui_rect
to_ui_rect(SDL_Rect rect)
{
   lumen_ui_rect out = {rect.x, rect.y, rect.w, rect.h};
   return out;
}

static void
draw_keyboard(lumen_app *app, lumen_render *render)
{
   const lumen_metrics *m = render->metrics;
   SDL_Rect backdrop = {0, 0, m->width, m->height};
   lumen_fill_rect(render, &backdrop, (SDL_Color) {4, 7, 20, 226});
   SDL_Rect panel = to_sdl_rect(lumen_layout_kb_panel_rect(m->width, m->height));
   draw_panel(render, &panel, (SDL_Color) {16, 20, 52, 255});
   lumen_draw_text(render, LUMEN_FONT_HEADING, "Creator search", 42, 30, LUMEN_TEXT);

   SDL_Rect query = to_sdl_rect(lumen_layout_kb_query_rect(m->width));
   draw_panel(render, &query, (SDL_Color) {18, 24, 58, 255});
   char label[LUMEN_QUERY_MAX + 32];
   snprintf(label, sizeof(label), "Search: %s_", app->query);
   draw_clipped(render, LUMEN_FONT_BODY, label, query.x + 12, query.y + 7,
                query.w - 24, LUMEN_TEXT);

   for (int i = 0; i < LUMEN_UI_KB_PAGES; i++) {
      SDL_Rect b = to_sdl_rect(lumen_layout_kb_page_rect(i));
      bool active = i == app->kb_page;
      draw_panel(render, &b, active ? (SDL_Color) {52, 44, 118, 255}
                                    : (SDL_Color) {28, 32, 72, 255});
      lumen_draw_text(render, LUMEN_FONT_CAPTION,
                      i == 0 ? "lower" : i == 1 ? "upper" : "symbols",
                      b.x + 12, b.y + 7, active ? LUMEN_FOCUS : LUMEN_MUTED);
   }

   for (int row = 0; row < KEYBOARD_ROWS; row++) {
      const char *chars = KEYBOARD_PAGES[app->kb_page][row];
      for (int col = 0; col < KEYBOARD_COLS; col++) {
         SDL_Rect key = to_sdl_rect(lumen_layout_kb_key_rect(row, col));
         bool focused = row == app->kb_row && col == app->kb_col;
         draw_panel(render, &key, focused ? (SDL_Color) {60, 51, 132, 255}
                                         : (SDL_Color) {24, 29, 68, 255});
         char text[2] = {col < (int) strlen(chars) ? chars[col] : ' ', '\0'};
         int w = 0;
         lumen_measure_text(render, LUMEN_FONT_BODY, text, &w, NULL);
         lumen_draw_text(render, LUMEN_FONT_BODY, text, key.x + (key.w - w) / 2,
                         key.y + 6, focused ? LUMEN_FOCUS : LUMEN_TEXT);
      }
   }

   const char *const actions[] = {"Delete", "Next page", "Close"};
   for (int i = 0; i < KEYBOARD_ACTION_COLS; i++) {
      SDL_Rect b = to_sdl_rect(lumen_layout_kb_action_rect(i));
      bool focused = app->kb_row == KEYBOARD_ACTION_ROW && app->kb_col == i;
      draw_panel(render, &b, focused ? (SDL_Color) {82, 52, 130, 255}
                                     : (SDL_Color) {28, 32, 72, 255});
      int w = 0;
      lumen_measure_text(render, LUMEN_FONT_CAPTION, actions[i], &w, NULL);
      lumen_draw_text(render, LUMEN_FONT_CAPTION, actions[i], b.x + (b.w - w) / 2,
                      b.y + 7, focused ? LUMEN_FOCUS : LUMEN_MUTED);
   }
   lumen_draw_hints(render, "D-pad move  A insert  Y/L/R page", "B delete  X close");
}

static void
setting_row(lumen_app *app, lumen_render *render, const SDL_Rect *rect, int index,
            const char *label, const char *value)
{
   bool focused = app->focus[LUMEN_TAB_SETTINGS] == index;
   lumen_draw_tile(render, rect, focused);
   lumen_draw_text(render, LUMEN_FONT_BODY, label, rect->x + 18, rect->y + 14,
                   focused ? LUMEN_FOCUS : LUMEN_TEXT);
   ui_measure_ctx ctx = {render, LUMEN_FONT_BODY};
   char shown[128];
   int max_w = rect->w / 2 - 20;
   if (max_w < 20 || !lumen_layout_ellipsize(value, max_w, measure_ui_text, &ctx,
                                             shown, sizeof(shown))) {
      return;
   }
   int w = 0;
   lumen_measure_text(render, LUMEN_FONT_BODY, shown, &w, NULL);
   int x = rect->x + rect->w - w - 20;
   if (x < rect->x + rect->w / 2) x = rect->x + rect->w / 2;
   draw_clipped(render, LUMEN_FONT_BODY, shown, x, rect->y + 14, max_w, LUMEN_CYAN);
}

static void
draw_settings(lumen_app *app, lumen_render *render, lumen_surface_id surface)
{
   const lumen_metrics *m = render->metrics;
   bool tv = surface == LUMEN_SURFACE_TV;
   /* In the title, because the GamePad draws no subtitle. */
   const char *title = "Settings";
   const char *subtitle = "Playback, interface and network";
   if (app->settings_old == LUMEN_SETTINGS_OLD_REFUSED) {
      title = "Settings (file not read)";
      subtitle = "Using defaults. A change keeps the old file as .bak";
   } else if (app->settings_old == LUMEN_SETTINGS_OLD_KEEP_FAILED) {
      title = "Settings (not saved)";
      subtitle = "The old file could not be kept";
   }
   draw_list_header(render, surface, title, subtitle);

   int count = item_count(app);
   int top = list_top(app, tv);
   int rows = visible_rows(m, tv, top);
   clamp_focus(app, count, rows);
   int x = lumen_layout_content_x(tv);
   int w = lumen_layout_content_width(tv, m->width);
   int first_y = top;
   char buffer[128];

   const char *labels[] = {
      "Playback quality", "Volume", "Text size", "Network timeout",
      "Load thumbnails", "Video on TV", "API connection",
      "About Lumen", "Exit to Wii U Menu",
   };
   const char *values[9] = {0};
   values[0] = lumen_quality_label(app->settings.quality);
   snprintf(buffer, sizeof(buffer), "%d%%", app->settings.volume);
   values[1] = buffer;
   values[2] = app->settings.text_scale ? "Large" : "Normal";
   snprintf(buffer + 64, sizeof(buffer) - 64, "%ld ms", app->settings.timeout_ms);
   values[3] = buffer + 64;
   values[4] = app->settings.load_thumbnails ? "On" : "Off";
   values[5] = app->settings.off_tv_playback ? "Off" : "On";
   values[6] = app->api_ok ? "Connected" : app->api_status;
   values[7] = lumen_build_describe();
   values[8] = "Press A";

   for (int row = 0; row < rows && row < count; row++) {
      int index = app->scroll[LUMEN_TAB_SETTINGS] + row;
      SDL_Rect rect = to_sdl_rect(lumen_layout_list_row_rect(x, first_y, w, row));
      setting_row(app, render, &rect, index, labels[index], values[index]);
   }
}

static void
draw_player(lumen_app *app, lumen_render *render, lumen_surface_id surface)
{
   const lumen_metrics *m = render->metrics;
   bool tv = surface == LUMEN_SURFACE_TV;
   lumen_ui_rect area_ui = lumen_layout_player_area_rect(tv, m->width, m->height);
   SDL_Rect area = to_sdl_rect(area_ui);
   bool show_video = lumen_layout_video_visible(tv, app->settings.off_tv_playback);
   if (show_video && app->player && lumen_player_draw(app->player, render, &area, !tv)) {
      /* The player drew its own video frame. */
   } else {
      draw_panel(render, &area, (SDL_Color) {3, 6, 18, 255});
      const char *title = app->now_playing_title[0] ? app->now_playing_title
                                                    : "Lumen playback";
      draw_clipped(render, LUMEN_FONT_HEADING, title, 40, 40, m->width - 80, LUMEN_TEXT);
      if (app->now_playing_context[0]) {
         draw_clipped(render, LUMEN_FONT_CAPTION, app->now_playing_context, 40, 76,
                      m->width - 80, LUMEN_VIOLET);
      }
   }

   SDL_Rect bar = to_sdl_rect(lumen_layout_player_footer_rect(area_ui, m->height));
   lumen_fill_rect(render, &bar, (SDL_Color) {5, 8, 26, 245});

   char clock[80] = {0};
   if (app->player) {
      (void) lumen_format_playback_clock(lumen_player_elapsed_ms(app->player),
                                         app->now_playing_duration_ms,
                                         clock, sizeof(clock));
   }
   int clock_w = 0;
   lumen_measure_text(render, LUMEN_FONT_CAPTION, clock, &clock_w, NULL);
   const char *status = app->player ? lumen_player_status(app->player)
                                    : "No active playback";
   draw_clipped(render, LUMEN_FONT_CAPTION, status, 20, bar.y + 8,
                m->width - clock_w - 40, LUMEN_MUTED);
   if (clock_w > 0) {
      lumen_draw_text(render, LUMEN_FONT_CAPTION, clock,
                      m->width - clock_w - 20, bar.y + 8, LUMEN_CYAN);
   }
   const char *hint = tv ? "A pause/resume  B stop  L/R switch sections"
                         : "A pause/resume  B stop";
   lumen_draw_text(render, LUMEN_FONT_CAPTION, hint, 20, bar.y + 30, LUMEN_MUTED);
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
      case LUMEN_TAB_VIDEOS: {
         /* In the title, because the GamePad draws no subtitle. */
         bool stuck =
             lumen_video_list_paging_failed(lumen_app_shown_videos(app));
         char title[LUMEN_DID_MAX + 40];
         lumen_video_list_title(
             title, sizeof(title),
             app->showing_creator_videos ? app->selected_creator_handle : NULL,
             stuck);
         draw_browse(app, render, surface, title,
                     stuck ? "The server's reply was invalid. Press X to retry."
                           : "Recent recordings");
         break;
      }
      case LUMEN_TAB_CREATORS:
         draw_search(app, render, surface);
         draw_browse(app, render, surface, "Creators", "Find a creator by handle prefix");
         if (app->keyboard_open) {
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
      if (!lumen_layout_keyboard_hints_active(surface == LUMEN_SURFACE_TV,
                                               app->keyboard_open)) {
         const char *base_right = surface == LUMEN_SURFACE_TV ? "Lumen • unofficial viewer"
                                                              : "A select";
         char right[160];
         if (app->loading) {
            snprintf(right, sizeof(right), "Loading…  %s", base_right);
         } else {
            snprintf(right, sizeof(right), "%s", base_right);
         }
         const char *left = app->tab == LUMEN_TAB_SETTINGS
                               ? "D-pad/tap sides adjust  A action  B back"
                               : "D-pad move  A open  B back";
         lumen_draw_hints(render, left, right);
      }
   }
}
