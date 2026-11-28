#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Live-only retry bounds. Upstream refreshes live media playlists every few
 * seconds and deliberately tolerates briefly empty live windows; these values
 * are Lumen's local bounded equivalent, not an upstream API contract. */
#define LUMEN_PLAYBACK_LIVE_RETRIES 12
#define LUMEN_PLAYBACK_WAIT_BASE_MS 1000
#define LUMEN_PLAYBACK_WAIT_MAX_MS 8000

/* Return the wait before retry attempt `attempt` (1-based), or 0 when the
 * failure is not a transient live condition. Transport errors, 404 and 5xx are
 * retried; 400, 401, 403 and 409 are terminal because Lumen has no owner-session
 * mint path. Signed-CDN 403 expiry is handled separately before this policy. */
uint32_t lumen_playback_retry_delay_ms(unsigned int attempt, int http_status,
                                       bool live);
