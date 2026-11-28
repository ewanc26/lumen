#pragma once

/* SDL-free duration formatting so the M:SS / H:MM:SS boundary can be checked
 * by host tests without constructing a renderer or a video card. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Returns false when out is NULL, size is zero, or the formatted value would
 * not fit. A failed call leaves out in an unspecified state. */
bool lumen_format_duration(uint64_t ms, char *out, size_t size);
/* Footer clock: "LIVE m:ss" when duration_ms is zero, otherwise
 * "elapsed / total". Fails rather than truncating. */
bool lumen_format_playback_clock(uint64_t elapsed_ms, uint64_t duration_ms,
                                 char *out, size_t size);
