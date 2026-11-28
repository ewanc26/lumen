#pragma once

/* Bounded JSON number policy. cJSON reports every number as double, so a
 * direct cast to a small integer is undefined for huge or non-finite values.
 * This helper is SDL/cJSON-free so host tests can exercise the boundaries. */

#include <limits.h>
#include <stdint.h>

#define LUMEN_JSON_COUNT_MAX INT_MAX
#define LUMEN_JSON_DURATION_MS_MAX (7ULL * 24 * 60 * 60 * 1000)

/* Zero for missing, negative, fractional, non-finite or over-cap values. */
uint64_t lumen_json_u64_capped(double value, uint64_t cap);
