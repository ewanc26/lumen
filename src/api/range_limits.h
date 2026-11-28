#pragma once

/* Pure validation for explicit fMP4 byte ranges. Wolfram's response surface
 * does not expose Content-Range here, so an exact body length is the only
 * proof that the requested slice arrived intact. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool lumen_range_request_ok(uint64_t start, uint64_t length, size_t max_response);
bool lumen_range_body_ok(uint64_t length, size_t body_len);
