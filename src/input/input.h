#pragma once

#include "input/input_state.h"

#include <SDL.h>

void lumen_input_handle_event(lumen_input *input, const SDL_Event *event);
bool lumen_input_tapped(const lumen_input *input, const SDL_Rect *rect);
