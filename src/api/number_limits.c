#include "api/number_limits.h"

#include <math.h>

uint64_t
lumen_json_u64_capped(double value, uint64_t cap)
{
   if (!isfinite(value) || value <= 0.0 || cap == 0 || value > (double) cap) {
      return 0;
   }
   uint64_t result = (uint64_t) value;
   if ((double) result != value) {
      return 0;
   }
   return result;
}
