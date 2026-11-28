#include "playback/retry.h"

uint32_t
lumen_playback_retry_delay_ms(unsigned int attempt, int http_status, bool live)
{
   if (!live || attempt == 0) {
      return 0;
   }
   if (http_status != 0 && http_status != 404 && http_status < 500) {
      return 0;
   }

   uint32_t delay = LUMEN_PLAYBACK_WAIT_BASE_MS;
   for (unsigned int i = 1; i < attempt && delay < LUMEN_PLAYBACK_WAIT_MAX_MS; i++) {
      if (delay > LUMEN_PLAYBACK_WAIT_MAX_MS / 2) {
         delay = LUMEN_PLAYBACK_WAIT_MAX_MS;
      } else {
         delay *= 2;
      }
   }
   return delay < LUMEN_PLAYBACK_WAIT_MAX_MS ? delay : LUMEN_PLAYBACK_WAIT_MAX_MS;
}
