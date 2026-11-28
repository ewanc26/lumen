#pragma once

#include <stdbool.h>

/* Maximum number of playlist renewals a single media source may make while
 * playing. The cap keeps a broken CDN or an always-expired token from turning
 * playback into an unbounded request loop. */
#define LUMEN_TOKEN_REFRESH_MAX 8

/* True on an expired-token 403 when the source has renewals left. Upstream's
 * Bunny signer treats 403 as expiry; Lumen has seen 401 for unrelated XRPC
 * auth failures, so 401 must keep its own handling. This is a bounded local
 * recovery, not a documented Stream.place renewal API. */
bool lumen_token_refresh_needed(int http_status, unsigned int renewals);
