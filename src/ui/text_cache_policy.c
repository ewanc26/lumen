#include "ui/text_cache_policy.h"

int
lumen_text_cache_victim(const lumen_text_slot_view *slots, int count, uint32_t now)
{
   if (!slots || count <= 0) {
      return -1;
   }

   for (int i = 0; i < count; i++) {
      if (!slots[i].occupied) {
         return i;
      }
   }

   int oldest = 0;
   uint32_t oldest_age = now - slots[0].used_at;
   for (int i = 1; i < count; i++) {
      uint32_t age = now - slots[i].used_at;
      if (age > oldest_age) {
         oldest = i;
         oldest_age = age;
      }
   }
   return oldest;
}
