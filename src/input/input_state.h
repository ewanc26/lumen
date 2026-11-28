#pragma once

#include <stdbool.h>
#include <stdint.h>

#define LUMEN_INPUT_REPEAT_DELAY_MS 280
#define LUMEN_INPUT_REPEAT_RATE_MS 90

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

/* A logical button can be held by several independent physical sources.
 * Releasing one must not cancel a direction still held by another. */
typedef enum {
   LUMEN_INPUT_SRC_KEY = 1u << 0,
   LUMEN_INPUT_SRC_BUTTON = 1u << 1,
   LUMEN_INPUT_SRC_LEFT_AXIS = 1u << 2,
   LUMEN_INPUT_SRC_RIGHT_AXIS = 1u << 3,
} lumen_input_source;

typedef struct {
   uint8_t sources[LUMEN_BTN_COUNT];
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
void lumen_input_begin_frame(lumen_input *input, uint32_t now_ms);
/* Set or clear one physical source for a logical button. Press edges and
 * key-repeat follow the logical button, not the individual source. */
void lumen_input_set_source(lumen_input *input, lumen_button button,
                            uint8_t source, bool down, uint32_t now_ms);
void lumen_input_end_frame(lumen_input *input, uint32_t now_ms);
