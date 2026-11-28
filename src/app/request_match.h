#pragma once

/* Pure request/response identity check. No SDL or network dependency, so the
 * late-response guard can be exercised by the host tests. */

#include <stdbool.h>

/* Only a non-empty current value and an identical requested value match. NULL
 * and empty strings are deliberately rejected: clearing a query or DID must
 * invalidate any in-flight result for the previous value. */
bool lumen_request_matches(const char *current, const char *requested);

/* A creator DID must be present before it is sent as the video-list repo
 * filter; an empty filter would silently load the global video list. */
bool lumen_creator_did_usable(const char *did);
