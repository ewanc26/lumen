#pragma once

#include <SDL.h>
#include <stdbool.h>

/* SDL owns the controller handles; Lumen keeps only a bounded set of them.
 * Devices present at startup are opened explicitly, then add/remove events
 * keep that set in sync. */

void lumen_controllers_open_connected(void);
/* Returns true when a tracked controller was removed, so the caller can clear
 * any direction it may have been holding. */
bool lumen_controllers_handle_event(const SDL_Event *event);
void lumen_controllers_close_all(void);
