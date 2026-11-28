#pragma once

/* Pure Stream.place URL helpers. These depend only on the local model types so
 * host tests can check them without a Wolfram client. */

#include "api/models.h"

#include <stdbool.h>
#include <stddef.h>

/* Validate a configured API base before it reaches the client or the log.
 * Requires HTTPS, a non-empty authority, and no userinfo, query, fragment,
 * whitespace or control characters. A path is allowed. `max_len` includes the
 * terminating NUL. */
bool lumen_api_base_url_is_safe(const char *url, size_t max_len);

/* Join a rooted path onto a validated HTTPS API base URL. The base may carry
 * a path and trailing slashes are collapsed; `path` must start with '/' and
 * contain no query, fragment, userinfo, whitespace or control characters.
 * Clears out on failure. */
bool lumen_api_join_url(const char *base_url, const char *path,
                        char *out, size_t out_size);

/* Build the documented anonymous getProfileCard URL for a handle or DID.
 * Refuses an unsafe base (using the same rule as lumen_api_init), an empty id,
 * or an output buffer that is too small. The id is percent-encoded so it is
 * safe as a query value. */
bool lumen_api_profile_card_url(const char *base_url, const char *id, char *out,
                                size_t out_size);

/* Replace empty or non-HTTP avatar fields with getProfileCard URLs. Returns
 * the number of fields filled. An existing HTTP(S) URL is left untouched. */
size_t lumen_api_use_profile_cards(lumen_creator_list *creators, const char *base_url);

/* Build the VOD thumbnail URL used by upstream's current card helpers: the
 * video's image blob is served through the Bluesky image CDN. This is
 * implementation evidence, not a Stream.place Lexicon endpoint. Returns false
 * for empty or unsafe did/cid values and for an output buffer that is too small. */
bool lumen_video_thumbnail_url(const char *did, const char *cid, char *out,
                               size_t out_size);

/* Build the live snapshot URL used by upstream's cards. `ts_bucket` is the
 * two-minute cache-busting bucket supplied by the caller; handle is encoded as
 * a path segment. */
bool lumen_live_thumbnail_url(const char *base_url, const char *handle,
                              uint64_t ts_bucket, char *out, size_t out_size);

/* Replace live stream thumbnails with the snapshot route from upstream's
 * current cards, using handle (or DID) and the configured API base. Returns the
 * number of cards filled; cards without an identifier are cleared. */
size_t lumen_api_use_live_thumbnails(lumen_stream_list *streams, const char *base_url,
                                     uint64_t ts_bucket);
