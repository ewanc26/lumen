#include "playback/token_refresh.h"

bool
lumen_token_refresh_needed(int http_status, unsigned int renewals)
{
   if (renewals >= LUMEN_TOKEN_REFRESH_MAX) {
      return false;
   }
   return http_status == 403;
}
