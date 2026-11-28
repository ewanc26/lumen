#pragma once

#include "api/client.h"
#include "ui/render.h"

#include <SDL.h>
#include <stdbool.h>
#include <stddef.h>

typedef enum {
   LUMEN_IMAGE_CONTAIN = 0,
   LUMEN_IMAGE_COVER,
} lumen_image_fit;

typedef struct lumen_image_cache lumen_image_cache;

/* One cache per SDL renderer: textures are owned by the renderer that made
 * them. The worker only fetches bounded bytes; decode and texture upload stay
 * on the main thread. */
lumen_image_cache *lumen_image_cache_create(lumen_render *render, lumen_api *api,
                                            int entries, int max_decode_dimension);
void lumen_image_cache_destroy(lumen_image_cache *cache);
void lumen_image_cache_request(lumen_image_cache *cache, const char *url);
void lumen_image_cache_pump(lumen_image_cache *cache);
void lumen_image_cache_flush(lumen_image_cache *cache);
bool lumen_image_cache_draw(lumen_image_cache *cache, const char *url,
                            const SDL_Rect *dst, lumen_image_fit fit);
