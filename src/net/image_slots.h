#pragma once

/* Pure thumbnail slot selection. No SDL or network dependency, so reuse of a
 * full cache can be checked by the host tests. */

#include <stdbool.h>
#include <stdint.h>

typedef enum {
   LUMEN_IMAGE_SLOT_EMPTY = 0,
   LUMEN_IMAGE_SLOT_PENDING,
   LUMEN_IMAGE_SLOT_DECODING,
   LUMEN_IMAGE_SLOT_READY,
   LUMEN_IMAGE_SLOT_FAILED,
} lumen_image_slot_state;

typedef struct {
   lumen_image_slot_state state;
   bool dirty;
   bool has_texture;
   uint32_t used_at;
} lumen_image_slot_view;

/* Pick a slot for a new URL, or -1 when every slot is busy. Empty and failed
 * slots are reused first; then stale textures, then the least recently used
 * successful texture. Unsigned ages stay correct across tick wraparound. */
int lumen_image_slot_for_request(const lumen_image_slot_view *slots, int count,
                                 uint32_t now);
