#pragma once

#include "app/app.h"
#include "ui/render.h"

void lumen_screens_update(lumen_app *app, const lumen_input *input, uint32_t now);
void lumen_screens_draw(lumen_app *app, lumen_render *render, lumen_surface_id surface);
