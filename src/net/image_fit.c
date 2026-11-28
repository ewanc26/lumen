#include "net/image_fit.h"

#include <limits.h>

static bool
scaled_dimension(int source, double scale, int limit, int *out)
{
    double value = (double) source * scale;
    if (!(value > 0.0) || value > (double) INT_MAX) {
        return false;
    }
    int result = (int) value;
    if (result > limit) {
        result = limit;   /* CONTAIN never spills outside the destination. */
    }
    if (result < 1) {
        result = 1;       /* One pixel is still drawable when the scale rounds down. */
    }
    *out = result;
    return true;
}

bool
lumen_image_fit_rect(int source_w, int source_h, const lumen_image_rect *dst,
                     lumen_image_fit fit, lumen_image_rect *out,
                     lumen_image_rect *src)
{
    if (!dst || !out || !src || source_w <= 0 || source_h <= 0 || dst->w <= 0 ||
        dst->h <= 0) {
        return false;
    }

    double sx = (double) dst->w / (double) source_w;
    double sy = (double) dst->h / (double) source_h;
    double scale = fit == LUMEN_IMAGE_CONTAIN ? (sx < sy ? sx : sy)
                                             : (sx > sy ? sx : sy);

    if (!scaled_dimension(source_w, scale, fit == LUMEN_IMAGE_CONTAIN ? dst->w : INT_MAX,
                          &out->w) ||
        !scaled_dimension(source_h, scale, fit == LUMEN_IMAGE_CONTAIN ? dst->h : INT_MAX,
                          &out->h)) {
        return false;
    }
    out->x = dst->x;
    out->y = dst->y;

    if (fit == LUMEN_IMAGE_CONTAIN) {
        out->x += (dst->w - out->w) / 2;
        out->y += (dst->h - out->h) / 2;
        src->x = 0;
        src->y = 0;
        src->w = source_w;
        src->h = source_h;
        return true;
    }

    /* COVER draws an oversized image inside a clip rect set to dst. Pick a
     * centred source crop so the visible pixels match the destination. */
    int crop_w = (int) ((double) dst->w / scale);
    int crop_h = (int) ((double) dst->h / scale);
    if (crop_w < 1) crop_w = 1;
    if (crop_h < 1) crop_h = 1;
    if (crop_w > source_w) crop_w = source_w;
    if (crop_h > source_h) crop_h = source_h;
    src->x = (source_w - crop_w) / 2;
    src->y = (source_h - crop_h) / 2;
    src->w = crop_w;
    src->h = crop_h;
    return true;
}
