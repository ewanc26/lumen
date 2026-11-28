#pragma once

#include "input/input_state.h"

#include <SDL.h>

void lumen_input_begin_frame(lumen_input *input, uint32_t now_ms);
void lumen_input_handle_event(lumen_input *input, const SDL_Event *event);
void lumen_input_end_frame(lumen_input *input, uint32_t now_ms);
bool lumen_input_tapped(const lumen_input *input, const SDL_Rect *rect);
