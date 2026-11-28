#pragma once

/* Pure refresh scheduling for list loads. No SDL dependency so the backoff can
 * be checked on the host without starting the app. */

#include <stdbool.h>
#include <stdint.h>

/* A tab that has never loaded starts immediately. After a failed load it is
 * retried only once retry_ms has elapsed, and a ready tab is refreshed after
 * refresh_ms. Unsigned subtraction handles SDL tick wraparound. */
bool lumen_refresh_due(bool ready, uint32_t fetched_at, uint32_t now,
                       uint32_t refresh_ms, uint32_t retry_ms);
