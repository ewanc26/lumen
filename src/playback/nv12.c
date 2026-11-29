#include "playback/nv12.h"

#include <stddef.h>

static int
clamp_byte(int value)
{
   return value < 0 ? 0 : value > 255 ? 255 : value;
}

bool
lumen_nv12_to_argb(uint32_t *out, const uint8_t *y, int y_pitch,
                   const uint8_t *uv, int uv_pitch, int width, int height)
{
   if (!out || !y || !uv || y_pitch <= 0 || uv_pitch <= 0 || width <= 0 ||
       height <= 0) {
      return false;
   }

   for (int row = 0; row < height; row++) {
      size_t luma_row = (size_t) row * (size_t) y_pitch;
      size_t chroma_row = (size_t) (row >> 1) * (size_t) uv_pitch;
      for (int col = 0; col < width; col++) {
         /* NV12 stores U,V as byte pairs, not as adjacent single bytes per
          * output pixel: two neighbouring columns share one pair. */
         size_t chroma_col = (size_t) (col >> 1) * 2u;
         int luma = (int) y[luma_row + (size_t) col] - 16;
         int u = (int) uv[chroma_row + chroma_col] - 128;
         int v = (int) uv[chroma_row + chroma_col + 1u] - 128;
         int red = clamp_byte((298 * luma + 410 * v + 128) >> 8);
         int green = clamp_byte((298 * luma - 100 * u - 208 * v + 128) >> 8);
         int blue = clamp_byte((298 * luma + 516 * u + 128) >> 8);
         out[(size_t) row * (size_t) width + (size_t) col] =
             ((uint32_t) 255u << 24) | ((uint32_t) red << 16) |
             ((uint32_t) green << 8) | (uint32_t) blue;
      }
   }
   return true;
}
