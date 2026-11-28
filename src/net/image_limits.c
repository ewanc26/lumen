#include "net/image_limits.h"

int
lumen_image_safe_dimension(int requested)
{
    if (requested < 1) {
        return 1;
    }
    return requested > LUMEN_IMAGE_SOURCE_MAX ? LUMEN_IMAGE_SOURCE_MAX : requested;
}

bool
lumen_image_snapshot_dimensions(int width, int height, int *out_w, int *out_h)
{
    if (!out_w || !out_h || width <= 0 || height <= 0) {
        return false;
    }
    *out_w = width;
    *out_h = height;
    return true;
}
