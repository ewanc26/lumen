#pragma once

/* Pure request/response identity check. No SDL or network dependency, so the
 * late-response guard can be exercised by the host tests. */

#include "api/models.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Only a non-empty current value and an identical requested value match. NULL
 * and empty strings are deliberately rejected: clearing a query or DID must
 * invalidate any in-flight result for the previous value. */
bool lumen_request_matches(const char *current, const char *requested);

/* A creator DID must be present before it is sent as the video-list repo
 * filter; an empty filter would silently load the global video list. */
bool lumen_creator_did_usable(const char *did);

/* A later page of a creator's videos applies only if that creator is still
 * selected and the list still ends at the cursor that was asked for. */
bool lumen_creator_page_matches(const char *selected_did, const char *requested_did,
                                const char *list_cursor, const char *requested_cursor);

/* Clear a creator query and every piece of state tied to the previous result
 * set. All pointers are optional; query is bounded by query_size. */
void lumen_creator_query_clear(char *query, size_t query_size,
                               lumen_creator_list *creators, int *focus,
                               int *scroll, bool *ready, uint32_t *fetched_at,
                               uint32_t *query_changed_at, bool *retry_pending,
                               uint32_t *failed_at);
