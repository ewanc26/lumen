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

/* Walk forward from a known boundary so a truncated label never ends in the
 * middle of a UTF-8 character. Input strings come from UTF-8 JSON responses. */
static size_t
trim_utf8(const char *text, size_t len)
{
    size_t i = 0;
    while (i < len) {
        unsigned char c = (unsigned char) text[i];
        int step = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (i + (size_t) step > len) {
            break;
        }
        i += (size_t) step;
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
lumen_layout_settings_adjustable(int index)
{
    return index >= 0 && index < LUMEN_UI_SETTINGS_ADJUSTABLE_ROWS &&
           index < LUMEN_UI_SETTINGS_ROWS;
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
    if (y < 8 || y >= 8 + LUMEN_UI_TAB_H) {
        return -1;
    }
    for (int i = 0; i < LUMEN_UI_TAB_COUNT; i++) {
        lumen_ui_rect rect = lumen_layout_tab_rect(i);
        if (x >= rect.x && x < rect.x + rect.w) {
            return i;
        }
    }
    return -1;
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
lumen_layout_initials(const char *label, char *out, size_t out_size)
{
    if (!out || out_size < 2) {
        return;
    }
    bool two_letters = out_size >= 3;
    out[0] = '\0';
    if (!label) {
        out[0] = '?';
        out[1] = '\0';
        return;
    }

    size_t first = 0;
    while (label[first] && !is_word_char((unsigned char) label[first])) {
        first++;
    }
    if (!label[first]) {
        out[0] = '?';
        out[1] = '\0';
        return;
    }
    out[0] = (char) upper((unsigned char) label[first]);

    size_t i = first + 1;
    while (label[i] && is_word_char((unsigned char) label[i])) i++;
    while (label[i] && !is_word_char((unsigned char) label[i])) i++;
    if (label[i] && two_letters) {
        out[1] = (char) upper((unsigned char) label[i]);
        out[2] = '\0';
        return;
    }
    out[1] = '\0';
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
    while (len > 0) {
        len = trim_utf8(text, len);
        if (len == 0) {
            break;
        }
        memcpy(out, text, len);
        memcpy(out + len, ELLIPSIS, sizeof(ELLIPSIS));
        width = 0;
        if (measure(measure_ctx, out, &width) && width <= max_width) {
            return true;
        }
        len--;
    }

    memcpy(out, ELLIPSIS, sizeof(ELLIPSIS));
    width = 0;
    if (!measure(measure_ctx, out, &width) || width > max_width) {
        out[0] = '\0';
    }
    return true;
}
