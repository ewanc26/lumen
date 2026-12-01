#include "ui/render.h"
#include "ui/layout.h"
#include "ui/text_cache_policy.h"
#include "util/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int
font_size(const lumen_render *r, lumen_font_id font)
{
   const lumen_metrics *m = r->metrics;
   int scale = r->text_scale; /* reserved for the settings text scale */
   switch (font) {
      case LUMEN_FONT_TITLE: return m->title_size + scale * 4;
      case LUMEN_FONT_HEADING: return m->heading_size + scale * 3;
      case LUMEN_FONT_BODY: return m->body_size + scale * 2;
      case LUMEN_FONT_CAPTION: return m->caption_size + scale;
      default: return m->body_size;
   }
}

static SDL_Texture *
make_background(SDL_Renderer *renderer, int height)
{
   SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 1, height, 32,
                                                   SDL_PIXELFORMAT_ABGR8888);
   if (!s) {
      return NULL;
   }
   for (int y = 0; y < height; y++) {
      float t = height > 1 ? (float) y / (float) (height - 1) : 0.0f;
      Uint32 c = SDL_MapRGBA(s->format,
                             (Uint8) (LUMEN_BG_TOP.r + (LUMEN_BG_BOTTOM.r - LUMEN_BG_TOP.r) * t),
                             (Uint8) (LUMEN_BG_TOP.g + (LUMEN_BG_BOTTOM.g - LUMEN_BG_TOP.g) * t),
                             (Uint8) (LUMEN_BG_TOP.b + (LUMEN_BG_BOTTOM.b - LUMEN_BG_TOP.b) * t),
                             255);
      ((Uint32 *) s->pixels)[y] = c;
   }
   SDL_Texture *tex = SDL_CreateTextureFromSurface(renderer, s);
   SDL_FreeSurface(s);
   return tex;
}

static void
open_fonts(lumen_render *r)
{
   static const lumen_font_id ids[] = {
      LUMEN_FONT_TITLE, LUMEN_FONT_HEADING, LUMEN_FONT_BODY, LUMEN_FONT_CAPTION,
   };
   for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
      if (r->fonts[ids[i]]) {
         TTF_CloseFont(r->fonts[ids[i]]);
         r->fonts[ids[i]] = NULL;
      }
      r->fonts[ids[i]] = TTF_OpenFont(r->font_path, font_size(r, ids[i]));
      if (!r->fonts[ids[i]]) {
         LUMEN_LOGW("could not open font %s at %d: %s", r->font_path,
                    font_size(r, ids[i]), TTF_GetError());
      }
   }
}

lumen_render *
lumen_render_create(lumen_surface_id surface, const char *font_path, bool prevent_swap,
                    int text_scale)
{
   lumen_render *r = calloc(1, sizeof(*r));
   if (!r) {
      return NULL;
   }
   r->surface = surface;
   r->metrics = lumen_metrics_for(surface);
   r->text_scale = text_scale > 0 ? 1 : 0;
   snprintf(r->font_path, sizeof(r->font_path), "%s", font_path ? font_path : "");

   uint32_t flags = surface == LUMEN_SURFACE_DRC ? SDL_WINDOW_WIIU_GAMEPAD_ONLY
                                                 : SDL_WINDOW_WIIU_TV_ONLY;
   if (prevent_swap) {
      flags |= SDL_WINDOW_WIIU_PREVENT_SWAP;
   }
   const char *title = surface == LUMEN_SURFACE_DRC ? "Lumen (GamePad)" : "Lumen (TV)";
   r->window = SDL_CreateWindow(title, SDL_WINDOWPOS_UNDEFINED,
                                SDL_WINDOWPOS_UNDEFINED, r->metrics->width,
                                r->metrics->height, flags);
   if (!r->window) {
      LUMEN_LOGE("window creation failed: %s", SDL_GetError());
      free(r);
      return NULL;
   }
   r->renderer = SDL_CreateRenderer(r->window, -1, SDL_RENDERER_ACCELERATED);
   if (!r->renderer) {
      LUMEN_LOGE("renderer creation failed: %s", SDL_GetError());
      SDL_DestroyWindow(r->window);
      free(r);
      return NULL;
   }
   SDL_SetRenderDrawBlendMode(r->renderer, SDL_BLENDMODE_BLEND);
   r->background = make_background(r->renderer, r->metrics->height);

   open_fonts(r);
   return r;
}

void
lumen_render_destroy(lumen_render *r)
{
   if (!r) {
      return;
   }
   for (int i = 0; i < LUMEN_TEXT_CACHE_ENTRIES; i++) {
      if (r->text_cache[i].texture) {
         SDL_DestroyTexture(r->text_cache[i].texture);
      }
   }
   for (int i = 0; i < LUMEN_FONT_COUNT; i++) {
      if (r->fonts[i]) {
         TTF_CloseFont(r->fonts[i]);
      }
   }
   if (r->background) {
      SDL_DestroyTexture(r->background);
   }
   if (r->renderer) {
      SDL_DestroyRenderer(r->renderer);
   }
   if (r->window) {
      SDL_DestroyWindow(r->window);
   }
   free(r);
}

void
lumen_render_begin(lumen_render *r)
{
   if (!r) {
      return;
   }
   r->tick++;
   SDL_SetRenderDrawColor(r->renderer, LUMEN_BG_TOP.r, LUMEN_BG_TOP.g,
                          LUMEN_BG_TOP.b, 255);
   SDL_RenderClear(r->renderer);
   if (r->background) {
      SDL_RenderCopy(r->renderer, r->background, NULL, NULL);
   }
}

void
lumen_render_end(lumen_render *r)
{
   if (r) {
      SDL_RenderPresent(r->renderer);
   }
}

void
lumen_render_flush_text_cache(lumen_render *r)
{
   if (!r) {
      return;
   }
   for (int i = 0; i < LUMEN_TEXT_CACHE_ENTRIES; i++) {
      if (r->text_cache[i].texture) {
         SDL_DestroyTexture(r->text_cache[i].texture);
         memset(&r->text_cache[i], 0, sizeof(r->text_cache[i]));
      }
   }
   if (r->background) {
      SDL_DestroyTexture(r->background);
      r->background = NULL;
   }
   r->background = make_background(r->renderer, r->metrics->height);
}

void
lumen_render_set_text_scale(lumen_render *r, int scale)
{
   if (!r) {
      return;
   }
   scale = scale > 0 ? 1 : 0;
   if (scale == r->text_scale) {
      return;
   }
   r->text_scale = scale;
   open_fonts(r);
   lumen_render_flush_text_cache(r);
}

void
lumen_fill_rect(lumen_render *r, const SDL_Rect *rect, SDL_Color colour)
{
   if (!r || !rect) {
      return;
   }
   SDL_SetRenderDrawColor(r->renderer, colour.r, colour.g, colour.b, colour.a);
   SDL_RenderFillRect(r->renderer, rect);
}

void
lumen_fill_rounded(lumen_render *r, const SDL_Rect *rect, int radius, SDL_Color colour)
{
   if (!r || !rect) {
      return;
   }
   if (radius <= 0 || radius * 2 > rect->w || radius * 2 > rect->h) {
      lumen_fill_rect(r, rect, colour);
      return;
   }
   SDL_Rect body = *rect;
   body.x += radius;
   body.w -= radius * 2;
   lumen_fill_rect(r, &body, colour);
   body = *rect;
   body.y += radius;
   body.h -= radius * 2;
   lumen_fill_rect(r, &body, colour);

   /* One horizontal span per row and corner. The pixels match the old
    * per-point loop, which drew every (x, y) with x*x + y*y <= radius*radius,
    * but cost about 4*radius^2 SDL calls per card per frame. Each SDL call
    * allocates, so this was a main source of heap churn. */
   SDL_SetRenderDrawColor(r->renderer, colour.r, colour.g, colour.b, colour.a);
   for (int y = -radius; y <= 0; y++) {
      int dy = -y;
      int xm = radius;
      while (xm > 0 && xm * xm + dy * dy > radius * radius) {
         xm--;
      }
      int span = xm + 1;
      int top = rect->y + radius + y;
      int bottom = rect->y + rect->h - radius - 1 - y;
      int left = rect->x + radius - xm;
      int right = rect->x + rect->w - radius - 1;
      SDL_Rect a = {left, top, span, 1};
      SDL_Rect b = {right, top, span, 1};
      SDL_Rect c = {left, bottom, span, 1};
      SDL_Rect d = {right, bottom, span, 1};
      SDL_RenderFillRect(r->renderer, &a);
      SDL_RenderFillRect(r->renderer, &b);
      SDL_RenderFillRect(r->renderer, &c);
      SDL_RenderFillRect(r->renderer, &d);
   }
}

static lumen_text_entry *
find_cached(lumen_render *r, lumen_font_id font, const char *text, SDL_Color colour)
{
   for (int i = 0; i < LUMEN_TEXT_CACHE_ENTRIES; i++) {
      lumen_text_entry *e = &r->text_cache[i];
      if (e->texture && e->font == (int) font && e->colour.r == colour.r &&
          e->colour.g == colour.g && e->colour.b == colour.b &&
          strncmp(e->text, text, LUMEN_TEXT_MAX - 1) == 0) {
         e->used = r->tick;
         return e;
      }
   }
   return NULL;
}

static lumen_text_entry *
cache_text(lumen_render *r, lumen_font_id font, const char *text, SDL_Color colour)
{
   lumen_text_slot_view views[LUMEN_TEXT_CACHE_ENTRIES];
   for (int i = 0; i < LUMEN_TEXT_CACHE_ENTRIES; i++) {
      views[i].occupied = r->text_cache[i].texture != NULL;
      views[i].used_at = r->text_cache[i].used;
   }
   int index = lumen_text_cache_victim(views, LUMEN_TEXT_CACHE_ENTRIES, r->tick);
   if (index < 0) {
      return NULL;
   }
   lumen_text_entry *slot = &r->text_cache[index];

   if (font < 0 || font >= LUMEN_FONT_COUNT || !r->fonts[font]) {
      return NULL;
   }
   SDL_Surface *s = TTF_RenderUTF8_Blended(r->fonts[font], text, colour);
   if (!s) {
      return NULL;
   }
   SDL_Texture *t = SDL_CreateTextureFromSurface(r->renderer, s);
   int w = s->w;
   int h = s->h;
   SDL_FreeSurface(s);
   if (!t) {
      return NULL;
   }

   if (slot->texture) {
      SDL_DestroyTexture(slot->texture);
   }
   slot->texture = t;
   slot->width = w;
   slot->height = h;
   slot->font = (int) font;
   slot->colour = colour;
   snprintf(slot->text, sizeof(slot->text), "%s", text);
   slot->used = r->tick;
   return slot;
}

bool
lumen_render_measure_text(lumen_render *r, lumen_font_id font, const char *text,
                          int *w, int *h)
{
   if (!r || !text || font < 0 || font >= LUMEN_FONT_COUNT || !r->fonts[font]) {
      return false;
   }
   int width = 0;
   int height = 0;
   if (TTF_SizeUTF8(r->fonts[font], text, &width, &height) != 0) {
      return false;
   }
   if (w) {
      *w = width;
   }
   if (h) {
      *h = height;
   }
   return true;
}

int
lumen_measure_text(lumen_render *r, lumen_font_id font, const char *text, int *w, int *h)
{
   return lumen_render_measure_text(r, font, text, w, h) ? 1 : 0;
}

void
lumen_draw_text(lumen_render *r, lumen_font_id font, const char *text, int x, int y,
                SDL_Color colour)
{
   if (!r || !text || r->layout_only) {
      return;
   }
   lumen_text_entry *e = find_cached(r, font, text, colour);
   if (!e) {
      e = cache_text(r, font, text, colour);
   }
   if (!e) {
      return;
   }
   SDL_Rect dst = {x, y, e->width, e->height};
   SDL_RenderCopy(r->renderer, e->texture, NULL, &dst);
}

void
lumen_draw_tile(lumen_render *r, const SDL_Rect *rect, bool focused)
{
   if (!r) {
      return;
   }
   SDL_Rect shadow = *rect;
   shadow.x += 4;
   shadow.y += 6;
   lumen_fill_rounded(r, &shadow, 18, (SDL_Color) {2, 4, 16, 130});
   lumen_fill_rounded(r, rect, 18,
                      focused ? (SDL_Color) {68, 70, 138, 255} : LUMEN_PANEL);
   if (focused) {
      SDL_Rect edge = *rect;
      edge.h = 4;
      lumen_fill_rect(r, &edge, LUMEN_CYAN);
   }
}

void
lumen_draw_hints(lumen_render *r, const char *left, const char *right)
{
   if (!r) {
      return;
   }
   const lumen_metrics *m = r->metrics;
   lumen_ui_rect hint_bar = lumen_layout_hint_bar(m->width, m->height);
   SDL_Rect bar = {hint_bar.x, hint_bar.y, hint_bar.w, hint_bar.h};
   lumen_fill_rect(r, &bar, (SDL_Color) {5, 8, 26, 220});
   int text_y = hint_bar.y + LUMEN_UI_HINT_TEXT_OFFSET;
   if (left) {
      lumen_draw_text(r, LUMEN_FONT_CAPTION, left, m->margin, text_y, LUMEN_MUTED);
   }
   if (right) {
      int w = 0;
      lumen_measure_text(r, LUMEN_FONT_CAPTION, right, &w, NULL);
      lumen_draw_text(r, LUMEN_FONT_CAPTION, right, m->width - m->margin - w,
                      text_y, LUMEN_MUTED);
   }
}

