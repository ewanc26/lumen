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
lumen_creator_did_usable(const char *did)
{
   return did && did[0] != '\0';
}
