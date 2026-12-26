#include "app/request_match.h"

#include <string.h>

bool
lumen_request_matches(const char *current, const char *requested)
{
   if (!current || !requested || current[0] == '\0' || requested[0] == '\0') {
      return false;
   }
   return strcmp(current, requested) == 0;
}

bool
lumen_creator_page_matches(const char *selected_did, const char *requested_did,
                           const char *list_cursor, const char *requested_cursor)
{
   return lumen_request_matches(selected_did, requested_did) &&
          lumen_request_matches(list_cursor, requested_cursor);
}

bool
lumen_creator_did_usable(const char *did)
{
   return did && did[0] != '\0';
}

void
lumen_creator_query_clear(char *query, size_t query_size,
                          lumen_creator_list *creators, int *focus, int *scroll,
                          bool *ready, uint32_t *fetched_at,
                          uint32_t *query_changed_at, bool *retry_pending,
                          uint32_t *failed_at)
{
   if (query && query_size > 0) {
      query[0] = '\0';
   }
   lumen_creator_list_clear(creators);
   if (focus) {
      *focus = 0;
   }
   if (scroll) {
      *scroll = 0;
   }
   if (ready) {
      *ready = false;
   }
   if (fetched_at) {
      *fetched_at = 0;
   }
   if (query_changed_at) {
      *query_changed_at = 0;
   }
   if (retry_pending) {
      *retry_pending = false;
   }
   if (failed_at) {
      *failed_at = 0;
   }
}
