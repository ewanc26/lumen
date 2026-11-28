#include "ui/layout.h"

#include <string.h>

static const char ELLIPSIS[] = "\xE2\x80\xA6"; /* UTF-8 … */
#define ELLIPSIS_LEN (sizeof(ELLIPSIS) - 1)

static bool
is_word_char(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9');
}

static unsigned char
upper(unsigned char c)
{
    return c >= 'a' && c <= 'z' ? (unsigned char) (c - 'a' + 'A') : c;
}

static bool
is_continuation(unsigned char c)
{
    return (c & 0xC0) == 0x80;
}

/* Length of one well-formed UTF-8 codepoint at text, or 0 if it is malformed or
 * incomplete. Keeps labels from emitting a bare lead byte as an "initial". */
static size_t
codepoint_at(const char *text, size_t available)
{
    if (available == 0) {
        return 0;
    }
    unsigned char c = (unsigned char) text[0];
    if (c < 0x80) {
        return 1;
    }
    size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC2 ? 2 : 0;
    if (len == 0 || len > available) {
        return 0;
    }
    for (size_t i = 1; i < len; i++) {
        if (!is_continuation((unsigned char) text[i])) {
            return 0;
        }
    }
    unsigned char second = (unsigned char) text[1];
    if ((c == 0xE0 && second < 0xA0) || (c == 0xED && second > 0x9F) ||
        (c == 0xF0 && second < 0x90) || (c == 0xF4 && second > 0x8F) ||
        c > 0xF4) {
        return 0;
    }
    return len;
}

static bool
is_initial_cp(const char *text, size_t available, size_t *len)
{
    *len = codepoint_at(text, available);
    if (*len == 0) {
        return false;
    }
    unsigned char c = (unsigned char) text[0];
    return is_word_char(c) || c >= 0x80;
}

/* Walk forward from a known boundary so a truncated label never ends in the
 * middle of a UTF-8 character. Input strings come from UTF-8 JSON responses. */
static size_t
trim_utf8(const char *text, size_t len)
{
    size_t i = 0;
    while (i < len) {
        size_t step = codepoint_at(text + i, len - i);
        if (step == 0) {
            break;
        }
        i += step;
    }
    return i;
}

int
lumen_layout_visible_rows(int height, int top, int footer)
{
    int usable = height - top - footer;
    int pitch = LUMEN_UI_CARD_H + LUMEN_UI_CARD_GAP;
    if (usable < pitch) {
        return 1;
    }
    return usable / pitch;
}

int
lumen_layout_row_at(int y, int top, int rows)
{
    int pitch = LUMEN_UI_CARD_H + LUMEN_UI_CARD_GAP;
    if (rows <= 0 || y < top) {
        return -1;
    }
    int offset = y - top;
    int row = offset / pitch;
    if (row >= rows || offset - row * pitch >= LUMEN_UI_CARD_H) {
        return -1;
    }
    return row;
}

int
lumen_layout_nav_direction(bool negative, bool positive)
{
   if (negative == positive) {
      return 0;
   }
   return negative ? -1 : 1;
}

void
lumen_layout_clamp_focus(int *focus, int *scroll, int count, int rows)
{
    if (!focus || !scroll) {
        return;
    }
    if (rows < 1) {
        rows = 1;
    }
    if (count <= 0) {
        *focus = 0;
        *scroll = 0;
        return;
    }
    if (*focus < 0) {
        *focus = 0;
    }
    if (*focus >= count) {
        *focus = count - 1;
    }
    if (*scroll < 0) {
        *scroll = 0;
    }
    if (*focus < *scroll) {
        *scroll = *focus;
    }
    if (*focus >= *scroll + rows) {
        *scroll = *focus - rows + 1;
    }
    int max_scroll = count > rows ? count - rows : 0;
    if (*scroll > max_scroll) {
        *scroll = max_scroll;
    }
}

int
lumen_layout_next_nav(int current, int previous, int direction)
{
    /* The player has no sidebar entry, so L/R there must continue from the
     * section the user was watching rather than from Discover. */
    int base = current;
    if (base == LUMEN_NAV_PLAYER || base < 0 || base >= LUMEN_NAV_COUNT) {
        base = previous;
    }
    if (base == LUMEN_NAV_PLAYER || base < 0 || base >= LUMEN_NAV_COUNT) {
        base = LUMEN_NAV_DISCOVER;
    }
    int step = direction % LUMEN_NAV_COUNT;
    return (base + step + LUMEN_NAV_COUNT) % LUMEN_NAV_COUNT;
}

lumen_ui_rect
lumen_layout_search_rect(bool tv)
{
    if (tv) {
        lumen_ui_rect rect = {LUMEN_UI_TV_SEARCH_X, LUMEN_UI_TV_SEARCH_Y,
                              LUMEN_UI_TV_SEARCH_W, LUMEN_UI_TV_SEARCH_H};
        return rect;
    }
    lumen_ui_rect rect = {LUMEN_UI_DRC_SEARCH_X, LUMEN_UI_DRC_SEARCH_Y,
                          LUMEN_UI_DRC_WIDTH - LUMEN_UI_DRC_SEARCH_X * 2,
                          LUMEN_UI_DRC_SEARCH_H};
    return rect;
}

int
lumen_layout_list_top(bool tv, bool creators)
{
    if (tv) {
        return creators ? LUMEN_UI_TV_CREATOR_LIST_TOP : LUMEN_UI_TV_LIST_TOP;
    }
    return LUMEN_UI_DRC_LIST_TOP;
}

int
lumen_layout_header_width(bool tv, int width)
{
    int left = tv ? LUMEN_UI_SIDEBAR_W + 42 : LUMEN_UI_DRC_MARGIN;
    int right = tv ? 42 : LUMEN_UI_DRC_MARGIN;
    return width > left + right ? width - left - right : 1;
}

int
lumen_layout_content_x(bool tv)
{
    return tv ? LUMEN_UI_SIDEBAR_W + 42 : 20;
}

int
lumen_layout_content_width(bool tv, int width)
{
    int x = lumen_layout_content_x(tv);
    int right = tv ? 42 : 20;
    return width > x + right ? width - x - right : 1;
}

lumen_ui_rect
lumen_layout_tv_nav_rect(int index)
{
    lumen_ui_rect rect = {0, 0, 0, 0};
    if (index < 0 || index >= LUMEN_NAV_COUNT) {
        return rect;
    }
    rect.x = LUMEN_UI_TV_NAV_X;
    rect.y = LUMEN_UI_TV_NAV_Y + index * LUMEN_UI_TV_NAV_STEP;
    rect.w = LUMEN_UI_TV_NAV_W;
    rect.h = LUMEN_UI_TV_NAV_H;
    return rect;
}

lumen_ui_rect
lumen_layout_list_row_rect(int x, int top, int width, int row)
{
    lumen_ui_rect rect = {0, 0, 0, 0};
    if (row < 0) {
        return rect;
    }
    rect.x = x;
    rect.y = top + row * (LUMEN_UI_CARD_H + LUMEN_UI_CARD_GAP);
    rect.w = width;
    rect.h = LUMEN_UI_CARD_H;
    return rect;
}

lumen_ui_rect
lumen_layout_card_thumb_rect(lumen_ui_rect card)
{
    lumen_ui_rect rect = {card.x + LUMEN_UI_CARD_THUMB_PAD,
                          card.y + LUMEN_UI_CARD_THUMB_PAD,
                          LUMEN_UI_CARD_THUMB_W,
                          card.h - LUMEN_UI_CARD_THUMB_PAD * 2};
    return rect;
}

int
lumen_layout_card_text_x(lumen_ui_rect card)
{
    return card.x + LUMEN_UI_CARD_THUMB_PAD + LUMEN_UI_CARD_THUMB_W +
           LUMEN_UI_CARD_TEXT_GAP;
}

int
lumen_layout_card_text_width(lumen_ui_rect card)
{
    int x = lumen_layout_card_text_x(card);
    return card.x + card.w - LUMEN_UI_CARD_TEXT_INSET - x;
}

int
lumen_layout_card_text_y(lumen_ui_rect card, int row)
{
    static const int offsets[LUMEN_UI_CARD_TEXT_ROWS] = {12, 44, 72};
    if (row < 0 || row >= LUMEN_UI_CARD_TEXT_ROWS) {
        return -1;
    }
    return card.y + offsets[row];
}

lumen_ui_rect
lumen_layout_hint_bar(int width, int height)
{
    lumen_ui_rect rect = {0, 0, 0, 0};
    if (width <= 0 || height <= 0) {
        return rect;
    }
    rect.w = width;
    rect.h = height > LUMEN_UI_HINT_BAR_H ? LUMEN_UI_HINT_BAR_H : height;
    rect.y = height - rect.h;
    return rect;
}

lumen_ui_rect
lumen_layout_tv_sidebar_hint(int height, int row)
{
    lumen_ui_rect rect = {0, 0, 0, 0};
    if (row < 0 || row >= LUMEN_UI_TV_SIDEBAR_HINT_ROWS) {
        return rect;
    }

    lumen_ui_rect bar = lumen_layout_hint_bar(LUMEN_UI_TV_WIDTH, height);
    int bottom = bar.y - LUMEN_UI_TV_SIDEBAR_HINT_BOTTOM_GAP;
    if (bottom < LUMEN_UI_TV_SIDEBAR_HINT_ROWS * LUMEN_UI_TV_SIDEBAR_HINT_ROW_H) {
        return rect;
    }

    rect.x = LUMEN_UI_TV_SIDEBAR_HINT_X;
    rect.w = LUMEN_UI_TV_SIDEBAR_HINT_W;
    rect.h = LUMEN_UI_TV_SIDEBAR_HINT_ROW_H;
    rect.y = bottom - (LUMEN_UI_TV_SIDEBAR_HINT_ROWS - row) *
                          LUMEN_UI_TV_SIDEBAR_HINT_ROW_H;
    return rect;
}

lumen_ui_rect
lumen_layout_status_pill(bool tv, int width, int height, bool keyboard_open)
{
    lumen_ui_rect rect = {0, 0, 0, 0};
    int left = tv ? LUMEN_UI_TV_STATUS_X : LUMEN_UI_DRC_MARGIN;
    int right = tv ? LUMEN_UI_TV_STATUS_RIGHT : LUMEN_UI_DRC_MARGIN;
    if (width <= left + right || height <= LUMEN_UI_STATUS_Y_OFFSET) {
        return rect;
    }

    rect.x = left;
    rect.w = width - left - right;
    rect.h = tv || keyboard_open ? LUMEN_UI_STATUS_H : LUMEN_UI_STATUS_DRC_H;
    rect.y = !tv && keyboard_open ? LUMEN_UI_KB_MESSAGE_Y
                                  : height - LUMEN_UI_STATUS_Y_OFFSET;
    return rect;
}

bool
lumen_layout_clamp_touch(float x, float y, int width, int height,
                         int *out_x, int *out_y)
{
    if (!out_x || !out_y || width <= 0 || height <= 0 || x != x || y != y) {
        return false;
    }
    float cx = x;
    float cy = y;
    if (cx < 0.0f) cx = 0.0f;
    if (cy < 0.0f) cy = 0.0f;
    if (cx > (float) (width - 1)) cx = (float) (width - 1);
    if (cy > (float) (height - 1)) cy = (float) (height - 1);
    *out_x = (int) cx;
    *out_y = (int) cy;
    return true;
}

bool
lumen_layout_keyboard_hints_active(bool tv, bool keyboard_open)
{
    (void) tv;
    return keyboard_open;
}

bool
lumen_layout_video_visible(bool tv, bool off_tv_playback)
{
    return !tv || !off_tv_playback;
}

lumen_ui_rect
lumen_layout_player_area_rect(bool tv, int width, int height)
{
    int footer = tv ? LUMEN_UI_TV_PLAYER_FOOTER : LUMEN_UI_DRC_PLAYER_FOOTER;
    lumen_ui_rect rect = {0, 0, width, height - footer};
    return rect;
}

lumen_ui_rect
lumen_layout_player_footer_rect(lumen_ui_rect area, int height)
{
    lumen_ui_rect rect = {0, area.h, area.w, height - area.h};
    return rect;
}

bool
lumen_layout_settings_adjustable(int index)
{
    return index >= 0 && index < LUMEN_UI_SETTINGS_ADJUSTABLE_ROWS &&
           index < LUMEN_UI_SETTINGS_ROWS;
}

int
lumen_layout_settings_touch_direction(int x, lumen_ui_rect row, int index)
{
    if (!lumen_layout_settings_adjustable(index) || x < row.x || x >= row.x + row.w) {
        return 0;
    }
    return x < row.x + row.w / 2 ? -1 : 1;
}

lumen_ui_rect
lumen_layout_tab_rect(int index)
{
    lumen_ui_rect rect = {0, 8, LUMEN_UI_TAB_W, LUMEN_UI_TAB_H - 14};
    if (index < 0 || index >= LUMEN_UI_TAB_COUNT) {
        return rect;
    }
    rect.x = LUMEN_UI_TAB_X + index * LUMEN_UI_TAB_STEP;
    return rect;
}

int
lumen_layout_tab_at(int x, int y)
{
    for (int i = 0; i < LUMEN_UI_TAB_COUNT; i++) {
        lumen_ui_rect rect = lumen_layout_tab_rect(i);
        if (x >= rect.x && x < rect.x + rect.w && y >= rect.y &&
            y < rect.y + rect.h) {
            return i;
        }
    }
    return -1;
}

lumen_ui_rect
lumen_layout_kb_panel_rect(int width, int height)
{
    lumen_ui_rect rect = {LUMEN_UI_KB_PANEL_X, LUMEN_UI_KB_PANEL_Y,
                          width - LUMEN_UI_KB_PANEL_MARGIN_X,
                          height - LUMEN_UI_KB_PANEL_BOTTOM_GAP};
    return rect;
}

lumen_ui_rect
lumen_layout_kb_query_rect(int width)
{
    lumen_ui_rect rect = {LUMEN_UI_KB_PAGE_X, LUMEN_UI_KB_QUERY_Y,
                          width - LUMEN_UI_KB_QUERY_MARGIN_X,
                          LUMEN_UI_KB_QUERY_H};
    return rect;
}

lumen_ui_rect
lumen_layout_kb_page_rect(int index)
{
    lumen_ui_rect rect = {LUMEN_UI_KB_PAGE_X, LUMEN_UI_KB_PAGE_Y, LUMEN_UI_KB_BUTTON_W,
                          LUMEN_UI_KB_PAGE_H};
    if (index < 0 || index >= LUMEN_UI_KB_PAGES) {
        return rect;
    }
    rect.x += index * LUMEN_UI_KB_PAGE_STEP;
    return rect;
}

int
lumen_layout_kb_page_at(int x, int y)
{
    for (int i = 0; i < LUMEN_UI_KB_PAGES; i++) {
        lumen_ui_rect rect = lumen_layout_kb_page_rect(i);
        if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) {
            return i;
        }
    }
    return -1;
}

lumen_ui_rect
lumen_layout_kb_key_rect(int row, int col)
{
    lumen_ui_rect rect = {LUMEN_UI_KB_CELL_X, LUMEN_UI_KB_CELL_Y, LUMEN_UI_KB_KEY_W,
                          LUMEN_UI_KB_KEY_H};
    if (row < 0 || row >= LUMEN_UI_KB_ROWS || col < 0 || col >= LUMEN_UI_KB_COLS) {
        return rect;
    }
    rect.x += col * LUMEN_UI_KB_CELL_STEP_X;
    rect.y += row * LUMEN_UI_KB_CELL_STEP_Y;
    return rect;
}

int
lumen_layout_kb_key_at(int x, int y, int *row, int *col)
{
    for (int r = 0; r < LUMEN_UI_KB_ROWS; r++) {
        for (int c = 0; c < LUMEN_UI_KB_COLS; c++) {
            lumen_ui_rect rect = lumen_layout_kb_key_rect(r, c);
            if (x >= rect.x && x < rect.x + rect.w && y >= rect.y &&
                y < rect.y + rect.h) {
                if (row) *row = r;
                if (col) *col = c;
                return 1;
            }
        }
    }
    return 0;
}

lumen_ui_rect
lumen_layout_kb_action_rect(int index)
{
    lumen_ui_rect rect = {LUMEN_UI_KB_PAGE_X, LUMEN_UI_KB_ACTION_Y, LUMEN_UI_KB_BUTTON_W,
                          LUMEN_UI_KB_ACTION_H};
    if (index < 0 || index >= LUMEN_UI_KB_ACTION_COLS) {
        return rect;
    }
    rect.x += index * LUMEN_UI_KB_PAGE_STEP;
    return rect;
}

int
lumen_layout_kb_action_at(int x, int y)
{
    for (int i = 0; i < LUMEN_UI_KB_ACTION_COLS; i++) {
        lumen_ui_rect rect = lumen_layout_kb_action_rect(i);
        if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) {
            return i;
        }
    }
    return -1;
}

void
lumen_layout_kb_reset(int *page, int *row, int *col)
{
    if (page) *page = 0;
    if (row) *row = 0;
    if (col) *col = 0;
}

static size_t
next_initial(const char *label, size_t from, size_t len)
{
    for (size_t i = from; i < len;) {
        size_t step = 0;
        if (is_initial_cp(label + i, len - i, &step)) {
            return i;
        }
        size_t cp = codepoint_at(label + i, len - i);
        i += cp ? cp : 1;
    }
    return len;
}

static size_t
skip_word(const char *label, size_t from, size_t len)
{
    size_t i = from;
    while (i < len) {
        size_t step = 0;
        if (!is_initial_cp(label + i, len - i, &step)) {
            break;
        }
        i += step;
    }
    return i;
}

static bool
append_initial(const char *label, size_t at, size_t len, char *out, size_t out_size,
               size_t *used)
{
    size_t step = 0;
    if (!is_initial_cp(label + at, len - at, &step) || *used + step + 1 > out_size) {
        return false;
    }
    unsigned char c = (unsigned char) label[at];
    if (step == 1) {
        out[(*used)++] = (char) upper(c);
    } else {
        memcpy(out + *used, label + at, step);
        *used += step;
    }
    out[*used] = '\0';
    return true;
}

void
lumen_layout_initials(const char *label, char *out, size_t out_size)
{
    if (!out) {
        return;
    }
    out[0] = '\0';
    if (out_size < 2) {
        return;
    }

    const char *text = label && label[0] ? label : "?";
    size_t len = strlen(text);
    size_t first = next_initial(text, 0, len);
    if (first == len) {
        out[0] = '?';
        out[1] = '\0';
        return;
    }

    size_t used = 0;
    if (!append_initial(text, first, len, out, out_size, &used)) {
        out[0] = '?';
        out[1] = '\0';
        return;
    }
    size_t second = next_initial(text, skip_word(text, first, len), len);
    if (second < len) {
        /* A two-byte-per-character label may fit only the first initial. */
        (void) append_initial(text, second, len, out, out_size, &used);
    }
}

/* Labels are capped at 160 bytes by the renderer; 256 keeps the boundary list
 * on the stack with headroom. Longer callers use the original bounded scan. */
#define ELLIPSIZE_BOUNDARY_MAX 256

static bool
ellipsize_at(const char *text, size_t prefix_len, int max_width,
             lumen_ui_measure_fn measure, void *ctx, char *out)
{
    memcpy(out, text, prefix_len);
    memcpy(out + prefix_len, ELLIPSIS, sizeof(ELLIPSIS));
    int width = 0;
    return measure(ctx, out, &width) && width <= max_width;
}

static bool
ellipsize_only(int max_width, lumen_ui_measure_fn measure, void *ctx, char *out)
{
    memcpy(out, ELLIPSIS, sizeof(ELLIPSIS));
    int width = 0;
    if (!measure(ctx, out, &width) || width > max_width) {
        out[0] = '\0';
    }
    return true;
}

bool
lumen_layout_ellipsize(const char *text, int max_width, lumen_ui_measure_fn measure,
                       void *measure_ctx, char *out, size_t out_size)
{
    if (!text || !out || out_size == 0 || !measure || max_width < 0) {
        return false;
    }

    int width = 0;
    if (!measure(measure_ctx, text, &width)) {
        return false;
    }
    size_t len = strlen(text);
    if (width <= max_width && len < out_size) {
        memcpy(out, text, len);
        out[len] = '\0';
        return true;
    }
    if (out_size <= ELLIPSIS_LEN) {
        out[0] = '\0';
        return true;
    }

    size_t room = out_size - ELLIPSIS_LEN - 1;
    if (len > room) {
        len = room;
    }

    /* Collect every valid UTF-8 boundary once. Prefix widths are assumed
     * monotonic; the final probe plus one backoff step contains the cost of a
     * small measurement anomaly. */
    size_t boundaries[ELLIPSIZE_BOUNDARY_MAX];
    size_t count = 1;
    size_t offset = 0;
    boundaries[0] = 0;
    bool too_many = false;
    while (offset < len) {
        if (count == ELLIPSIZE_BOUNDARY_MAX) {
            too_many = true;
            break;
        }
        size_t step = codepoint_at(text + offset, len - offset);
        if (step == 0) {
            break;
        }
        offset += step;
        boundaries[count++] = offset;
    }

    if (!too_many) {
        size_t lo = 0;
        size_t hi = count - 1;
        while (lo < hi) {
            size_t mid = lo + (hi - lo + 1) / 2;
            if (ellipsize_at(text, boundaries[mid], max_width, measure,
                             measure_ctx, out)) {
                lo = mid;
            } else {
                hi = mid - 1;
            }
        }
        if (!ellipsize_at(text, boundaries[lo], max_width, measure,
                          measure_ctx, out)) {
            if (lo > 0 &&
                ellipsize_at(text, boundaries[lo - 1], max_width, measure,
                             measure_ctx, out)) {
                lo--;
            } else {
                return ellipsize_only(max_width, measure, measure_ctx, out);
            }
        }
        memcpy(out, text, boundaries[lo]);
        memcpy(out + boundaries[lo], ELLIPSIS, sizeof(ELLIPSIS));
        return true;
    }

    while (len > 0) {
        len = trim_utf8(text, len);
        if (len == 0) {
            break;
        }
        if (ellipsize_at(text, len, max_width, measure, measure_ctx, out)) {
            return true;
        }
        len--;
    }
    return ellipsize_only(max_width, measure, measure_ctx, out);
}
