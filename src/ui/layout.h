#pragma once

/* Pure UI geometry and text helpers. This module deliberately has no SDL
 * dependency so the host tests can check the same numbers the renderer uses. */

#include <stdbool.h>
#include <stddef.h>

#define LUMEN_UI_TV_WIDTH 1280
#define LUMEN_UI_TV_HEIGHT 720
#define LUMEN_UI_DRC_WIDTH 854
#define LUMEN_UI_DRC_HEIGHT 480
#define LUMEN_UI_TV_MARGIN 64
#define LUMEN_UI_DRC_MARGIN 36
#define LUMEN_UI_CARD_H 108
#define LUMEN_UI_CARD_GAP 14
#define LUMEN_UI_CARD_THUMB_PAD 8
#define LUMEN_UI_CARD_THUMB_W 120
#define LUMEN_UI_CARD_TEXT_GAP 16
#define LUMEN_UI_CARD_TEXT_INSET 16
#define LUMEN_UI_CARD_TEXT_ROWS 3
_Static_assert(LUMEN_UI_CARD_TEXT_ROWS == 3, "card text row count changed");
#define LUMEN_UI_SIDEBAR_W 268
#define LUMEN_UI_TV_LIST_TOP 152
/* TV creator search occupies y=122..178, so results start below it. */
#define LUMEN_UI_TV_SEARCH_X (LUMEN_UI_SIDEBAR_W + 42)
#define LUMEN_UI_TV_SEARCH_Y 122
#define LUMEN_UI_TV_SEARCH_W (LUMEN_UI_TV_WIDTH - LUMEN_UI_SIDEBAR_W - 84)
#define LUMEN_UI_TV_SEARCH_H 56
#define LUMEN_UI_TV_CREATOR_LIST_TOP 190
/* The DRC title is drawn at y=66 with a 40px face; start cards after it. */
#define LUMEN_UI_DRC_HEADER_Y 66
#define LUMEN_UI_DRC_HEADER_TITLE_H 40
#define LUMEN_UI_DRC_LIST_TOP 118
#define LUMEN_UI_DRC_CREATOR_LIST_TOP LUMEN_UI_DRC_LIST_TOP
#define LUMEN_UI_TV_FOOTER 56
#define LUMEN_UI_DRC_FOOTER 52
/* The player keeps a shorter TV footer than the browse lists. */
#define LUMEN_UI_TV_PLAYER_FOOTER 54
#define LUMEN_UI_DRC_PLAYER_FOOTER 52
#define LUMEN_UI_TAB_H 56
#define LUMEN_UI_TAB_COUNT 5
/* The global hint bar is drawn last on both screens. TV sidebar hints must end
 * above it, with a caption-height gap so text is not overdrawn. */
#define LUMEN_UI_HINT_BAR_H 44
#define LUMEN_UI_HINT_TEXT_OFFSET 8
#define LUMEN_UI_TV_SIDEBAR_HINT_ROWS 2
#define LUMEN_UI_TV_SIDEBAR_HINT_ROW_H 24
#define LUMEN_UI_TV_SIDEBAR_HINT_BOTTOM_GAP 8
#define LUMEN_UI_TV_SIDEBAR_HINT_X 30
#define LUMEN_UI_TV_SIDEBAR_HINT_W (LUMEN_UI_SIDEBAR_W - 60)
#define LUMEN_UI_TV_NAV_X 18
#define LUMEN_UI_TV_NAV_Y 146
#define LUMEN_UI_TV_NAV_STEP 66
#define LUMEN_UI_TV_NAV_W (LUMEN_UI_SIDEBAR_W - 36)
#define LUMEN_UI_TV_NAV_H 54
/* Status pills sit above the footer. On TV they start after the sidebar so they
 * cannot cover its hint lines; on DRC the keyboard keeps its dedicated row. */
#define LUMEN_UI_STATUS_Y_OFFSET 92
#define LUMEN_UI_STATUS_H 34
#define LUMEN_UI_STATUS_DRC_H 30
#define LUMEN_UI_TV_STATUS_X (LUMEN_UI_SIDEBAR_W + 42)
#define LUMEN_UI_TV_STATUS_RIGHT 42
/* Main-tab ids mirror lumen_tab in app.h. They live here so navigation can be
 * checked on the host without SDL. */
#define LUMEN_NAV_DISCOVER 0
#define LUMEN_NAV_LIVE 1
#define LUMEN_NAV_VIDEOS 2
#define LUMEN_NAV_CREATORS 3
#define LUMEN_NAV_SETTINGS 4
#define LUMEN_NAV_PLAYER 5
#define LUMEN_NAV_COUNT 5
#define LUMEN_UI_TAB_X 18
#define LUMEN_UI_TAB_STEP 160
#define LUMEN_UI_TAB_W 150
#define LUMEN_UI_DRC_SEARCH_X 20
#define LUMEN_UI_DRC_SEARCH_Y 64
#define LUMEN_UI_DRC_SEARCH_H 42
#define LUMEN_UI_SETTINGS_ROWS 9
_Static_assert(LUMEN_UI_SETTINGS_ROWS == 9, "settings row count changed");
#define LUMEN_UI_SETTINGS_ADJUSTABLE_ROWS 6
#define LUMEN_UI_DISCOVER_MAX_PER_KIND 8

#define LUMEN_UI_KB_PAGES 3
#define LUMEN_UI_KB_ROWS 5
#define LUMEN_UI_KB_COLS 10
#define LUMEN_UI_KB_ACTION_ROW 5
#define LUMEN_UI_KB_TOTAL_ROWS 6
#define LUMEN_UI_KB_ACTION_COLS 3
#define LUMEN_UI_KB_CELL_X 36
#define LUMEN_UI_KB_CELL_Y 150
#define LUMEN_UI_KB_CELL_STEP_X 76
#define LUMEN_UI_KB_CELL_STEP_Y 40
#define LUMEN_UI_KB_KEY_W 70
#define LUMEN_UI_KB_KEY_H 36
#define LUMEN_UI_KB_PAGE_X 42
#define LUMEN_UI_KB_PAGE_Y 112
#define LUMEN_UI_KB_PAGE_STEP 250
#define LUMEN_UI_KB_BUTTON_W 230
#define LUMEN_UI_KB_PAGE_H 34
#define LUMEN_UI_KB_ACTION_Y 354
#define LUMEN_UI_KB_ACTION_H 34
#define LUMEN_UI_KB_MESSAGE_Y 392
#define LUMEN_UI_KB_MESSAGE_H 34
#define LUMEN_UI_KB_PANEL_X 20
#define LUMEN_UI_KB_PANEL_Y 16
#define LUMEN_UI_KB_PANEL_MARGIN_X 40
#define LUMEN_UI_KB_PANEL_BOTTOM_GAP 60
#define LUMEN_UI_KB_QUERY_Y 62
#define LUMEN_UI_KB_QUERY_MARGIN_X (LUMEN_UI_KB_PAGE_X * 2)
#define LUMEN_UI_KB_QUERY_H 40

typedef struct {
    int x;
    int y;
    int w;
    int h;
} lumen_ui_rect;

typedef bool (*lumen_ui_measure_fn)(void *ctx, const char *text, int *width);

int lumen_layout_visible_rows(int height, int top, int footer);
int lumen_layout_row_at(int y, int top, int rows);
/* Resolve opposite navigation buttons into one direction. Conflicting or
 * absent presses produce 0 so no navigation action is taken. */
int lumen_layout_nav_direction(bool negative, bool positive);
void lumen_layout_clamp_focus(int *focus, int *scroll, int count, int rows);
int lumen_layout_next_nav(int current, int previous, int direction);
lumen_ui_rect lumen_layout_search_rect(bool tv);
int lumen_layout_list_top(bool tv, bool creators);
int lumen_layout_header_width(bool tv, int width);
int lumen_layout_content_x(bool tv);
int lumen_layout_content_width(bool tv, int width);
/* Repeated screen rectangles. All are pure pixel calculations so host tests
 * can lock the values the Wii U renderer will use. */
lumen_ui_rect lumen_layout_tv_nav_rect(int index);
lumen_ui_rect lumen_layout_list_row_rect(int x, int top, int width, int row);
lumen_ui_rect lumen_layout_card_thumb_rect(lumen_ui_rect card);
int lumen_layout_card_text_x(lumen_ui_rect card);
int lumen_layout_card_text_width(lumen_ui_rect card);
/* Row 0 is the title, row 1 the subtitle and row 2 the metadata line. */
int lumen_layout_card_text_y(lumen_ui_rect card, int row);
lumen_ui_rect lumen_layout_hint_bar(int width, int height);
lumen_ui_rect lumen_layout_tv_sidebar_hint(int height, int row);
lumen_ui_rect lumen_layout_status_pill(bool tv, int width, int height,
                                       bool keyboard_open);
bool lumen_layout_clamp_touch(float x, float y, int width, int height,
                              int *out_x, int *out_y);
/* Video is drawn on the TV unless the user opted out; the GamePad always
 * shows it while playback is active. */
bool lumen_layout_video_visible(bool tv, bool off_tv_playback);
lumen_ui_rect lumen_layout_player_area_rect(bool tv, int width, int height);
lumen_ui_rect lumen_layout_player_footer_rect(lumen_ui_rect area, int height);
bool lumen_layout_settings_adjustable(int index);
int lumen_layout_settings_touch_direction(int x, lumen_ui_rect row, int index);
/* The on-screen keyboard is drawn on both screens and supplies its own hint
 * bar while open. */
bool lumen_layout_keyboard_hints_active(bool tv, bool keyboard_open);

lumen_ui_rect lumen_layout_tab_rect(int index);
int lumen_layout_tab_at(int x, int y);

lumen_ui_rect lumen_layout_kb_panel_rect(int width, int height);
lumen_ui_rect lumen_layout_kb_query_rect(int width);
lumen_ui_rect lumen_layout_kb_page_rect(int index);
int lumen_layout_kb_page_at(int x, int y);
lumen_ui_rect lumen_layout_kb_key_rect(int row, int col);
int lumen_layout_kb_key_at(int x, int y, int *row, int *col);
lumen_ui_rect lumen_layout_kb_action_rect(int index);
int lumen_layout_kb_action_at(int x, int y);
void lumen_layout_kb_reset(int *page, int *row, int *col);

void lumen_layout_initials(const char *label, char *out, size_t out_size);
bool lumen_layout_ellipsize(const char *text, int max_width,
                            lumen_ui_measure_fn measure, void *measure_ctx,
                            char *out, size_t out_size);
