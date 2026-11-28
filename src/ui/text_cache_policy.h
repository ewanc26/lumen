#pragma once

/* SDL-free victim policy for the renderer's text-texture cache. Keeping this
 * separate lets the host tests cover the all-used-in-one-frame case that used
 * to leave the cache with no usable slot. */

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool occupied;
    uint32_t used_at;
} lumen_text_slot_view;

/* Pick a free slot, or the least recently used occupied slot. Equal ages pick
 * the lowest index, so a burst of new strings in one tick still draws every
 * string. Unsigned ages stay correct across tick wraparound. */
int lumen_text_cache_victim(const lumen_text_slot_view *slots, int count,
                            uint32_t now);
