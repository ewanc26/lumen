#include "util/log_limits.h"

bool
lumen_log_rotation_needed(size_t current_bytes, size_t new_bytes, size_t max_bytes)
{
   if (max_bytes == 0) {
      return true;
   }
   if (new_bytes >= max_bytes) {
      return true;
   }
   return current_bytes >= max_bytes - new_bytes;
}
