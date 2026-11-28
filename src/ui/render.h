#pragma once

#include "input/input.h"
#include "ui/theme.h"

#include <SDL.h>
#include <SDL_ttf.h>
#include <stdbool.h>

typedef enum {
   LUMEN_FONT_TITLE = 0,
   LUMEN_FONT_HEADING,
   LUMEN_FONT_BODY,
   LUMEN_FONT_CAPTION,
   LUMEN_FONT_COUNT,
} lumen_font_id;

#define LUMEN_TEXT_CACHE_ENTRIES 160
#define LUMEN_TEXT_MAX 160
#define LUMEN_FONT_PATH_MAX 320

typedef struct {
   SDL_Texture *texture;
   char text[LUMEN_TEXT_MAX];
   SDL_Color colour;
   int font;
   int width;
   int height;
   uint32_t used;
} lumen_text_entry;

typedef struct {
   lumen_surface_id surface;
   const lumen_metrics *metrics;
   SDL_Window *window;
   SDL_Renderer *renderer;
   SDL_Texture *background;
   int text_scale;
   char font_path[LUMEN_FONT_PATH_MAX];
   TTF_Font *fonts[LUMEN_FONT_COUNT];
   lumen_text_entry text_cache[LUMEN_TEXT_CACHE_ENTRIES];
   uint32_t tick;
   bool layout_only;
} lumen_render;

lumen_render *lumen_render_create(lumen_surface_id surface, const char *font_path,
                                  bool prevent_swap, int text_scale);
void lumen_render_destroy(lumen_render *render);
void lumen_render_begin(lumen_render *render);
void lumen_render_end(lumen_render *render);
void lumen_render_flush_text_cache(lumen_render *render);
void lumen_render_set_text_scale(lumen_render *render, int scale);

void lumen_fill_rect(lumen_render *render, const SDL_Rect *rect, SDL_Color colour);
void lumen_fill_rounded(lumen_render *render, const SDL_Rect *rect, int radius,
                        SDL_Color colour);
void lumen_draw_text(lumen_render *render, lumen_font_id font, const char *text,
                     int x, int y, SDL_Color colour);
int lumen_measure_text(lumen_render *render, lumen_font_id font, const char *text,
                       int *w, int *h);
bool lumen_render_measure_text(lumen_render *render, lumen_font_id font,
                               const char *text, int *w, int *h);
void lumen_draw_tile(lumen_render *render, const SDL_Rect *rect, bool focused);
void lumen_draw_hints(lumen_render *render, const char *left, const char *right);
SDL_Rect lumen_tap_rect(const lumen_metrics *metrics, int row);
