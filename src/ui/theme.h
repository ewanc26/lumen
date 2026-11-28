#pragma once

#include <SDL.h>

typedef enum {
   LUMEN_SURFACE_TV = 0,
   LUMEN_SURFACE_DRC,
} lumen_surface_id;

typedef struct {
   int width;
   int height;
   int title_size;
   int heading_size;
   int body_size;
   int caption_size;
   int margin;
   int gap;
} lumen_metrics;

const lumen_metrics *lumen_metrics_for(lumen_surface_id surface);

extern const SDL_Color LUMEN_BG_TOP;
extern const SDL_Color LUMEN_BG_BOTTOM;
extern const SDL_Color LUMEN_PANEL;
extern const SDL_Color LUMEN_PANEL_ALT;
extern const SDL_Color LUMEN_TEXT;
extern const SDL_Color LUMEN_MUTED;
extern const SDL_Color LUMEN_CYAN;
extern const SDL_Color LUMEN_VIOLET;
extern const SDL_Color LUMEN_LIVE;
extern const SDL_Color LUMEN_FOCUS;
