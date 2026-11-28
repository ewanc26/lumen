#pragma once

/* Pure rotation policy for the on-device log. SDL/filesystem-free so host
 * tests can check the boundary without touching an SD card. */

#include <stdbool.h>
#include <stddef.h>

#define LUMEN_LOG_MAX_BYTES (256u * 1024u)

bool lumen_log_rotation_needed(size_t current_bytes, size_t new_bytes,
                               size_t max_bytes);
