#include "ui/theme.h"
#include "ui/layout.h"

const SDL_Color LUMEN_BG_TOP = {8, 13, 36, 255};
const SDL_Color LUMEN_BG_BOTTOM = {32, 20, 82, 255};
const SDL_Color LUMEN_PANEL = {24, 29, 66, 232};
const SDL_Color LUMEN_PANEL_ALT = {39, 34, 91, 232};
const SDL_Color LUMEN_TEXT = {235, 250, 255, 255};
const SDL_Color LUMEN_MUTED = {150, 169, 196, 255};
const SDL_Color LUMEN_CYAN = {79, 221, 238, 255};
const SDL_Color LUMEN_VIOLET = {151, 111, 255, 255};
const SDL_Color LUMEN_LIVE = {255, 91, 125, 255};
const SDL_Color LUMEN_FOCUS = {158, 245, 255, 255};

static const lumen_metrics TV_METRICS = {
   LUMEN_UI_TV_WIDTH, LUMEN_UI_TV_HEIGHT, 64, 42, 28, 20, LUMEN_UI_TV_MARGIN, 22,
};

static const lumen_metrics DRC_METRICS = {
   LUMEN_UI_DRC_WIDTH, LUMEN_UI_DRC_HEIGHT, 40, 28, 22, 16, LUMEN_UI_DRC_MARGIN, 14,
};

const lumen_metrics *
lumen_metrics_for(lumen_surface_id surface)
{
   return surface == LUMEN_SURFACE_DRC ? &DRC_METRICS : &TV_METRICS;
}
