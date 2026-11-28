#include "util/redact.h"

#include <string.h>

static size_t
append(char *out, size_t out_size, size_t used, const char *text, size_t len)
{
   if (used + 1 >= out_size) {
      return used;
   }
   size_t room = out_size - used - 1;
   if (len > room) {
      len = room;
   }
   memcpy(out + used, text, len);
   used += len;
   out[used] = '\0';
   return used;
}

size_t
lumen_redact_url(const char *url, char *out, size_t out_size)
{
   if (!out || out_size == 0) {
      return 0;
   }
   out[0] = '\0';
   if (!url) {
      return append(out, out_size, 0, "(null)", 6);
   }

   size_t used = 0;
   const char *authority = url;
   const char *scheme_end = strstr(url, "://");
   if (scheme_end) {
      authority = scheme_end + 3;
      used = append(out, out_size, used, url, (size_t) (authority - url));
   }

   /* Authority ends at the first '/', '?' or '#'. */
   const char *end = authority + strcspn(authority, "/?#");
   const char *at = memchr(authority, '@', (size_t) (end - authority));
   if (at) {
      authority = at + 1;
   }
   used = append(out, out_size, used, authority, (size_t) (end - authority));

   /* Path is kept. Anything from the first '?' or '#' is dropped. */
   const char *path_end = end + strcspn(end, "?#");
   used = append(out, out_size, used, end, (size_t) (path_end - end));
   if (*path_end) {
      used = append(out, out_size, used, "[query]", 7);
   }
   return used;
}
