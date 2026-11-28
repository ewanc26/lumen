#pragma once

/* SDL-free thumbnail fit policy: source crop and destination rectangle for
 * CONTAIN and COVER. Keeping the maths here lets host tests check aspect
 * ratios and clipping without creating textures. */

#include <stdbool.h>

typedef enum {
    LUMEN_IMAGE_CONTAIN = 0,
    LUMEN_IMAGE_COVER,
} lumen_image_fit;

typedef struct {
    int x;
    int y;
    int w;
    int h;
} lumen_image_rect;

bool lumen_image_fit_rect(int source_w, int source_h, const lumen_image_rect *dst,
                          lumen_image_fit fit, lumen_image_rect *out,
                          lumen_image_rect *src);
