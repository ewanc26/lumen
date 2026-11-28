#include "net/image_retry.h"

uint32_t
lumen_image_retry_delay(uint8_t failures, uint8_t max_failures,
                        uint32_t base_ms, uint32_t max_ms)
{
   if (failures == 0 || failures >= max_failures || base_ms == 0 || max_ms == 0) {
      return 0;
   }
   if (base_ms >= max_ms) {
      return max_ms;
   }

   uint64_t delay = base_ms;
   for (uint8_t i = 1; i < failures; i++) {
      delay *= 2;
      if (delay >= max_ms) {
         return max_ms;
      }
   }
   return (uint32_t) delay;
}

bool
lumen_image_retry_due(uint8_t failures, uint32_t failed_at, uint32_t now,
                      uint8_t max_failures, uint32_t base_ms, uint32_t max_ms)
{
   uint32_t delay = lumen_image_retry_delay(failures, max_failures, base_ms, max_ms);
   return delay != 0 && (uint32_t) (now - failed_at) >= delay;
}

void
lumen_image_retry_fail(uint8_t *failures, uint32_t *failed_at, uint32_t now,
                       uint8_t max_failures)
{
   if (failures && *failures < max_failures) {
      (*failures)++;
   }
   if (failed_at) {
      *failed_at = now;
   }
}

void
lumen_image_retry_clear(uint8_t *failures, uint32_t *failed_at)
{
   if (failures) {
      *failures = 0;
   }
   if (failed_at) {
      *failed_at = 0;
   }
}
