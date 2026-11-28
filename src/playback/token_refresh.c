#include "playback/token_refresh.h"

#include <string.h>

bool
lumen_token_refresh_needed(int http_status, unsigned int renewals)
{
   if (renewals >= LUMEN_TOKEN_REFRESH_MAX) {
      return false;
   }
   return http_status == 403;
}

static bool
query_value(const char *query, const char *name, const char **out_value)
{
   size_t name_len = strlen(name);
   for (const char *cursor = query; cursor && *cursor;) {
      if (*cursor == '?' || *cursor == '&') {
         cursor++;
         continue;
      }
      const char *equals = strchr(cursor, '=');
      const char *ampersand = strchr(cursor, '&');
      size_t key_len = equals ? (size_t) (equals - cursor)
                              : (ampersand ? (size_t) (ampersand - cursor)
                                           : strlen(cursor));
      if (equals && key_len == name_len && strncmp(cursor, name, name_len) == 0) {
         *out_value = equals + 1;
         return true;
      }
      cursor = ampersand;
   }
   return false;
}

bool
lumen_token_refresh_url_allowed(const char *url)
{
   if (!url || strncmp(url, "https://", 8) != 0) {
      return false;
   }
   if (strstr(url, "/xrpc/")) {
      return false;
   }
   const char *query = strchr(url, '?');
   if (!query) {
      return false;
   }
   const char *token = NULL;
   const char *expires = NULL;
   if (!query_value(query, "token", &token) || !query_value(query, "expires", &expires)) {
      return false;
   }
   return *token != '\0' && *token != '&' && *expires != '\0' && *expires != '&';
}
