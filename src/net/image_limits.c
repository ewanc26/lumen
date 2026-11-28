#include "net/image_limits.h"

int
lumen_image_safe_dimension(int requested)
{
    if (requested < 1) {
        return 1;
    }
    return requested > LUMEN_IMAGE_SOURCE_MAX ? LUMEN_IMAGE_SOURCE_MAX : requested;
}
