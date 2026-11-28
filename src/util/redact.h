#pragma once

#include <stddef.h>

/* Room for a redacted URL in a log line. Longer URLs are cut to fit. */
#define LUMEN_URL_LOG_MAX 200

/* Copy a URL into out without anything that can carry a credential or a
 * session: userinfo is dropped, and the query and fragment are replaced with
 * "[query]". Scheme, host and path are kept, so logs still show which endpoint
 * was used. Returns the length written. out is always NUL-terminated. */
size_t lumen_redact_url(const char *url, char *out, size_t out_size);
