#include "input/controllers.h"
#include "input/controller_state.h"
#include "util/log.h"

#include <SDL.h>

static SDL_GameController *handles[LUMEN_CONTROLLER_MAX];
static lumen_controller_state tracked;

static void
close_slot(int slot)
{
   if (handles[slot]) {
      SDL_GameControllerClose(handles[slot]);
      handles[slot] = NULL;
   }
}

static bool
open_device(int device_index)
{
   if (device_index < 0 || device_index >= SDL_NumJoysticks()) {
      return false;
   }

   /* ADDED events and startup enumeration both use a device index, while all
    * later events use the stable instance ID. Check that ID first so a device
    * already opened at startup is not opened a second time. */
   SDL_JoystickID device_id = SDL_JoystickGetDeviceInstanceID(device_index);
   if (device_id < 0) {
      LUMEN_LOGW("controller %d has no instance id: %s", device_index, SDL_GetError());
      return false;
   }
   if (lumen_controller_find(&tracked, (int32_t) device_id) >= 0) {
      return false;
   }

   SDL_GameController *controller = SDL_GameControllerOpen(device_index);
   if (!controller) {
      LUMEN_LOGW("controller %d open failed: %s", device_index, SDL_GetError());
      return false;
   }
   SDL_Joystick *joystick = SDL_GameControllerGetJoystick(controller);
   SDL_JoystickID instance_id = joystick ? SDL_JoystickInstanceID(joystick) : -1;
   if (instance_id < 0 || instance_id != device_id ||
       lumen_controller_find(&tracked, (int32_t) instance_id) >= 0) {
      SDL_GameControllerClose(controller);
      return false;
   }

   int slot = lumen_controller_add(&tracked, (int32_t) instance_id);
   if (slot < 0) {
      SDL_GameControllerClose(controller);
      LUMEN_LOGW("controller limit reached; ignoring instance %d", (int) instance_id);
      return false;
   }
   handles[slot] = controller;
   return true;
}

void
lumen_controllers_open_connected(void)
{
   SDL_GameControllerEventState(SDL_ENABLE);
   lumen_controllers_close_all();
   int count = SDL_NumJoysticks();
   for (int i = 0; i < count; i++) {
      open_device(i);
   }
}

bool
lumen_controllers_handle_event(const SDL_Event *event)
{
   if (!event) {
      return false;
   }
   if (event->type == SDL_CONTROLLERDEVICEADDED) {
      open_device((int) event->cdevice.which);
      return false;
   }
   if (event->type == SDL_CONTROLLERDEVICEREMOVED) {
      int32_t instance_id = (int32_t) event->cdevice.which;
      int slot = lumen_controller_find(&tracked, instance_id);
      if (slot < 0) {
         return false;
      }
      close_slot(slot);
      lumen_controller_remove(&tracked, instance_id);
      return true;
   }
   return false;
}

void
lumen_controllers_close_all(void)
{
   for (int i = 0; i < LUMEN_CONTROLLER_MAX; i++) {
      close_slot(i);
   }
   lumen_controller_clear(&tracked);
}
