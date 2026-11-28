#pragma once

/* Pure Stream.place URL helpers. These depend only on the local model types so
 * host tests can check them without a Wolfram client. */

#include "api/models.h"

#include <stdbool.h>
#include <stddef.h>

/* Build the documented anonymous getProfileCard URL for a handle or DID.
 * Refuses a non-HTTPS base, an empty id, or an output buffer that is too small.
 * The id is percent-encoded so it is safe as a query value. */
bool lumen_api_profile_card_url(const char *base_url, const char *id, char *out,
                                size_t out_size);

/* Replace empty or non-HTTP avatar fields with getProfileCard URLs. Returns
 * the number of fields filled. An existing HTTP(S) URL is left untouched. */
size_t lumen_api_use_profile_cards(lumen_creator_list *creators, const char *base_url);
