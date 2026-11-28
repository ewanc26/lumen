#include "input/input.h"
#include "ui/layout.h"

#include <stdlib.h>

#define TAP_SLOP 18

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

static uint8_t
axis_source(const SDL_Event *event)
{
   switch (event->caxis.axis) {
      case SDL_CONTROLLER_AXIS_LEFTX:
      case SDL_CONTROLLER_AXIS_LEFTY: return LUMEN_INPUT_SRC_LEFT_AXIS;
      case SDL_CONTROLLER_AXIS_RIGHTX:
      case SDL_CONTROLLER_AXIS_RIGHTY: return LUMEN_INPUT_SRC_RIGHT_AXIS;
      default: return 0;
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
            lumen_input_set_source(input, button, LUMEN_INPUT_SRC_KEY, true,
                                   SDL_GetTicks());
         }
         break;
      case SDL_KEYUP:
         button = from_key(event->key.keysym.sym);
         if (button < LUMEN_BTN_COUNT) {
            lumen_input_set_source(input, button, LUMEN_INPUT_SRC_KEY, false,
                                   SDL_GetTicks());
         }
         break;
      case SDL_CONTROLLERBUTTONDOWN:
         button = from_controller(event->cbutton);
         if (button < LUMEN_BTN_COUNT) {
            lumen_input_set_source(input, button, LUMEN_INPUT_SRC_BUTTON, true,
                                   SDL_GetTicks());
         }
         break;
      case SDL_CONTROLLERBUTTONUP:
         button = from_controller(event->cbutton);
         if (button < LUMEN_BTN_COUNT) {
            lumen_input_set_source(input, button, LUMEN_INPUT_SRC_BUTTON, false,
                                   SDL_GetTicks());
         }
         break;
      case SDL_CONTROLLERAXISMOTION: {
         /* Axis values are signed; a dead zone prevents drift from holding a
          * direction. Each stick is its own source, independent of the D-pad. */
         uint8_t source = axis_source(event);
         if (source == 0) {
            break;
         }
         uint32_t now = SDL_GetTicks();
         bool horizontal = event->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX ||
                           event->caxis.axis == SDL_CONTROLLER_AXIS_RIGHTX;
         if (horizontal) {
            if (event->caxis.value < -12000) {
               lumen_input_set_source(input, LUMEN_BTN_LEFT, source, true, now);
               lumen_input_set_source(input, LUMEN_BTN_RIGHT, source, false, now);
            } else if (event->caxis.value > 12000) {
               lumen_input_set_source(input, LUMEN_BTN_RIGHT, source, true, now);
               lumen_input_set_source(input, LUMEN_BTN_LEFT, source, false, now);
            } else {
               lumen_input_set_source(input, LUMEN_BTN_LEFT, source, false, now);
               lumen_input_set_source(input, LUMEN_BTN_RIGHT, source, false, now);
            }
         } else {
            if (event->caxis.value < -12000) {
               lumen_input_set_source(input, LUMEN_BTN_UP, source, true, now);
               lumen_input_set_source(input, LUMEN_BTN_DOWN, source, false, now);
            } else if (event->caxis.value > 12000) {
               lumen_input_set_source(input, LUMEN_BTN_DOWN, source, true, now);
               lumen_input_set_source(input, LUMEN_BTN_UP, source, false, now);
            } else {
               lumen_input_set_source(input, LUMEN_BTN_UP, source, false, now);
               lumen_input_set_source(input, LUMEN_BTN_DOWN, source, false, now);
            }
         }
         break;
      }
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

bool
lumen_input_tapped(const lumen_input *input, const SDL_Rect *rect)
{
   if (!input || !rect || !input->touch_ended || input->touch_dragged) {
      return false;
   }
   return input->touch_x >= rect->x && input->touch_x < rect->x + rect->w &&
          input->touch_y >= rect->y && input->touch_y < rect->y + rect->h;
}
