#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
   LUMEN_BTN_UP = 0,
   LUMEN_BTN_DOWN,
   LUMEN_BTN_LEFT,
   LUMEN_BTN_RIGHT,
   LUMEN_BTN_CONFIRM,
   LUMEN_BTN_BACK,
   LUMEN_BTN_MENU,
   LUMEN_BTN_X,
   LUMEN_BTN_Y,
   LUMEN_BTN_L,
   LUMEN_BTN_R,
   LUMEN_BTN_COUNT,
} lumen_button;

typedef struct {
   bool held[LUMEN_BTN_COUNT];
   bool pressed[LUMEN_BTN_COUNT];
   uint32_t next_repeat[LUMEN_BTN_COUNT];
   bool touch_down;
   bool touch_ended;
   bool touch_dragged;
   int touch_x;
   int touch_y;
   int touch_start_x;
   int touch_start_y;
   bool quit_requested;
} lumen_input;

void lumen_input_init(lumen_input *input);
/* Clear held/pressed/touch state on focus loss or regain. A pending quit is
 * preserved so a background transition cannot swallow an exit request. */
void lumen_input_reset(lumen_input *input);
