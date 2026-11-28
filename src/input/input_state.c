#include "input/input_state.h"

#include <string.h>

#define LUMEN_INPUT_ALL_SOURCES                                                 \
   (LUMEN_INPUT_SRC_KEY | LUMEN_INPUT_SRC_BUTTON | LUMEN_INPUT_SRC_LEFT_AXIS |  \
    LUMEN_INPUT_SRC_RIGHT_AXIS)

static bool
is_direction(lumen_button button)
{
   return button == LUMEN_BTN_UP || button == LUMEN_BTN_DOWN ||
          button == LUMEN_BTN_LEFT || button == LUMEN_BTN_RIGHT;
}

void
lumen_input_init(lumen_input *input)
{
   if (input) {
      memset(input, 0, sizeof(*input));
   }
}

void
lumen_input_reset(lumen_input *input)
{
   if (!input) {
      return;
   }
   bool quit = input->quit_requested;
   memset(input, 0, sizeof(*input));
   input->quit_requested = quit;
}

void
lumen_input_begin_frame(lumen_input *input, uint32_t now_ms)
{
   if (!input) {
      return;
   }
   memset(input->pressed, 0, sizeof(input->pressed));
   input->touch_ended = false;
   (void) now_ms;
}

void
lumen_input_set_source(lumen_input *input, lumen_button button, uint8_t source,
                       bool down, uint32_t now_ms)
{
   if (!input || button >= LUMEN_BTN_COUNT || source == 0 ||
       (source & ~LUMEN_INPUT_ALL_SOURCES) != 0) {
      return;
   }

   uint8_t before = input->sources[button];
   if (down) {
      input->sources[button] = (uint8_t) (before | source);
      if (before == 0) {
         input->held[button] = true;
         input->pressed[button] = true;
         input->next_repeat[button] = now_ms + LUMEN_INPUT_REPEAT_DELAY_MS;
      }
      return;
   }

   uint8_t after = (uint8_t) (before & ~source);
   input->sources[button] = after;
   if (after == 0) {
      input->held[button] = false;
      input->next_repeat[button] = 0;
   }
}

void
lumen_input_end_frame(lumen_input *input, uint32_t now_ms)
{
   if (!input) {
      return;
   }
   for (int i = 0; i < LUMEN_BTN_COUNT; i++) {
      if (input->held[i] && is_direction((lumen_button) i) &&
          now_ms >= input->next_repeat[i]) {
         input->pressed[i] = true;
         input->next_repeat[i] = now_ms + LUMEN_INPUT_REPEAT_RATE_MS;
      }
   }
}
