#pragma once

/* Pure refresh scheduling for list loads. No SDL dependency so the backoff can
 * be checked on the host without starting the app. */

#include "app/tab.h"

#include <stdbool.h>
#include <stdint.h>

/* A tab that has never loaded starts immediately. After a failed load it is
 * retried only once retry_ms has elapsed, and a ready tab is refreshed after
 * refresh_ms. Unsigned subtraction handles SDL tick wraparound. */
bool lumen_refresh_due(bool ready, uint32_t fetched_at, uint32_t now,
                       uint32_t refresh_ms, uint32_t retry_ms);

/* X on a list: make what that screen shows due now. Both arrays are indexed by
 * tab and hold LUMEN_TAB_COUNT entries. */
void lumen_refresh_request(lumen_tab tab, bool *ready, uint32_t *fetched_at);

/* Record a failed live/video load. The failed tab switches to the retry path;
 * Discover stays ready only when the other list still has usable content. All
 * pointers are optional so the transition can be checked without app state. */
void lumen_refresh_mark_failed(uint32_t now, bool other_has_content, bool *ready,
                               uint32_t *fetched_at, bool *discover_ready,
                               uint32_t *discover_fetched_at);

/* Creator search is driven by query changes rather than periodic refresh. The
 * query must be debounced; a failed query waits retry_ms from failed_at. Unsigned
 * subtraction keeps both intervals wrap-safe. */
bool lumen_search_due(uint32_t now, uint32_t query_changed_at, bool retry_pending,
                      uint32_t failed_at, uint32_t debounce_ms, uint32_t retry_ms);
