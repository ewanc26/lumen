#include "input/input.h"
#include "ui/layout.h"

#include <stdlib.h>
#include <string.h>

#define REPEAT_DELAY_MS 280
#define REPEAT_RATE_MS 90
#define TAP_SLOP 18

void
lumen_input_init(lumen_input *input)
{
   if (input) {
      memset(input, 0, sizeof(*input));
   }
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

static void
press(lumen_input *input, lumen_button button, uint32_t now_ms)
{
   if (!input->held[button]) {
      input->pressed[button] = true;
      input->next_repeat[button] = now_ms + REPEAT_DELAY_MS;
   }
   input->held[button] = true;
}

static void
release(lumen_input *input, lumen_button button)
{
   input->held[button] = false;
   input->next_repeat[button] = 0;
}

static lumen_button
from_key(SDL_Keycode key)
{
   switch (key) {
      case SDLK_UP: return LUMEN_BTN_UP;
      case SDLK_DOWN: return LUMEN_BTN_DOWN;
      case SDLK_LEFT: return LUMEN_BTN_LEFT;
      case SDLK_RIGHT: return LUMEN_BTN_RIGHT;
      case SDLK_RETURN:
      case SDLK_SPACE: return LUMEN_BTN_CONFIRM;
      case SDLK_ESCAPE:
      case SDLK_BACKSPACE: return LUMEN_BTN_BACK;
      case SDLK_m: return LUMEN_BTN_MENU;
      case SDLK_x: return LUMEN_BTN_X;
      case SDLK_y: return LUMEN_BTN_Y;
      default: return LUMEN_BTN_COUNT;
   }
}

static bool
finger_point(const SDL_Event *event, int *x, int *y)
{
   /* SDL reports finger coordinates normalised to 0..1; keep taps inside the
    * GamePad's pixel space even if the backend reports an out-of-range value. */
   return lumen_layout_clamp_touch(event->tfinger.x * (float) LUMEN_UI_DRC_WIDTH,
                                   event->tfinger.y * (float) LUMEN_UI_DRC_HEIGHT,
                                   LUMEN_UI_DRC_WIDTH, LUMEN_UI_DRC_HEIGHT, x, y);
}

static lumen_button
from_controller(SDL_ControllerButtonEvent e)
{
   switch (e.button) {
      case SDL_CONTROLLER_BUTTON_DPAD_UP: return LUMEN_BTN_UP;
      case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return LUMEN_BTN_DOWN;
      case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return LUMEN_BTN_LEFT;
      case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return LUMEN_BTN_RIGHT;
      case SDL_CONTROLLER_BUTTON_A: return LUMEN_BTN_CONFIRM;
      case SDL_CONTROLLER_BUTTON_B: return LUMEN_BTN_BACK;
      case SDL_CONTROLLER_BUTTON_START: return LUMEN_BTN_MENU;
      case SDL_CONTROLLER_BUTTON_X: return LUMEN_BTN_X;
      case SDL_CONTROLLER_BUTTON_Y: return LUMEN_BTN_Y;
      case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return LUMEN_BTN_L;
      case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return LUMEN_BTN_R;
      default: return LUMEN_BTN_COUNT;
   }
}

void
lumen_input_handle_event(lumen_input *input, const SDL_Event *event)
{
   lumen_button button;
   if (!input || !event) {
      return;
   }

   switch (event->type) {
      case SDL_QUIT:
         input->quit_requested = true;
         break;
      case SDL_KEYDOWN:
         button = from_key(event->key.keysym.sym);
         if (button < LUMEN_BTN_COUNT && !event->key.repeat) {
            press(input, button, SDL_GetTicks());
         }
         break;
      case SDL_KEYUP:
         button = from_key(event->key.keysym.sym);
         if (button < LUMEN_BTN_COUNT) {
            release(input, button);
         }
         break;
      case SDL_CONTROLLERBUTTONDOWN:
         button = from_controller(event->cbutton);
         if (button < LUMEN_BTN_COUNT) {
            press(input, button, SDL_GetTicks());
         }
         break;
      case SDL_CONTROLLERBUTTONUP:
         button = from_controller(event->cbutton);
         if (button < LUMEN_BTN_COUNT) {
            release(input, button);
         }
         break;
      case SDL_CONTROLLERAXISMOTION:
         /* Analog sticks feed the same directions as the D-pad with a dead
          * zone; Wii U controller axes are 0..32767 in either direction. */
         if (event->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX ||
             event->caxis.axis == SDL_CONTROLLER_AXIS_RIGHTX) {
            if (event->caxis.value < -12000) {
               press(input, LUMEN_BTN_LEFT, SDL_GetTicks());
               release(input, LUMEN_BTN_RIGHT);
            } else if (event->caxis.value > 12000) {
               press(input, LUMEN_BTN_RIGHT, SDL_GetTicks());
               release(input, LUMEN_BTN_LEFT);
            } else {
               release(input, LUMEN_BTN_LEFT);
               release(input, LUMEN_BTN_RIGHT);
            }
         } else if (event->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY ||
                    event->caxis.axis == SDL_CONTROLLER_AXIS_RIGHTY) {
            if (event->caxis.value < -12000) {
               press(input, LUMEN_BTN_UP, SDL_GetTicks());
               release(input, LUMEN_BTN_DOWN);
            } else if (event->caxis.value > 12000) {
               press(input, LUMEN_BTN_DOWN, SDL_GetTicks());
               release(input, LUMEN_BTN_UP);
            } else {
               release(input, LUMEN_BTN_UP);
               release(input, LUMEN_BTN_DOWN);
            }
         }
         break;
      case SDL_FINGERDOWN:
         if (!finger_point(event, &input->touch_x, &input->touch_y)) {
            break;
         }
         input->touch_down = true;
         input->touch_dragged = false;
         input->touch_start_x = input->touch_x;
         input->touch_start_y = input->touch_y;
         break;
      case SDL_FINGERMOTION:
         if (!finger_point(event, &input->touch_x, &input->touch_y)) {
            break;
         }
         if (abs(input->touch_x - input->touch_start_x) > TAP_SLOP ||
             abs(input->touch_y - input->touch_start_y) > TAP_SLOP) {
            input->touch_dragged = true;
         }
         break;
      case SDL_FINGERUP:
         if (!finger_point(event, &input->touch_x, &input->touch_y)) {
            break;
         }
         input->touch_down = false;
         input->touch_ended = true;
         break;
      default:
         break;
   }
}

void
lumen_input_end_frame(lumen_input *input, uint32_t now_ms)
{
   int i;
   if (!input) {
      return;
   }
   for (i = 0; i < LUMEN_BTN_COUNT; i++) {
      if (input->held[i] && now_ms >= input->next_repeat[i] &&
          (i == LUMEN_BTN_UP || i == LUMEN_BTN_DOWN || i == LUMEN_BTN_LEFT ||
           i == LUMEN_BTN_RIGHT)) {
         input->pressed[i] = true;
         input->next_repeat[i] = now_ms + REPEAT_RATE_MS;
      }
   }
}

bool
lumen_input_tapped(const lumen_input *input, const SDL_Rect *rect)
{
   if (!input || !rect || !input->touch_ended || input->touch_dragged) {
      return false;
   }
   return input->touch_x >= rect->x && input->touch_x < rect->x + rect->w &&
          input->touch_y >= rect->y && input->touch_y < rect->y + rect->h;
}
