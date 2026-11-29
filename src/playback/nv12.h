#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Convert one NV12 frame to tightly packed ARGB8888. Pitches are in bytes and
 * may be larger than width; the chroma plane holds interleaved U,V pairs at
 * half the horizontal resolution. */
bool
lumen_nv12_to_argb(uint32_t *out, const uint8_t *y, int y_pitch,
                   const uint8_t *uv, int uv_pitch, int width, int height);
