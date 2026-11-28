#include "net/image_slots.h"

int
lumen_image_slot_for_request(const lumen_image_slot_view *slots, int count,
                             uint32_t now)
{
   if (!slots || count <= 0) {
      return -1;
   }

   for (int i = 0; i < count; i++) {
      if (slots[i].state == LUMEN_IMAGE_SLOT_EMPTY) {
         return i;
      }
   }
   for (int i = 0; i < count; i++) {
      if (slots[i].state == LUMEN_IMAGE_SLOT_FAILED ||
          (slots[i].dirty && slots[i].state == LUMEN_IMAGE_SLOT_READY)) {
         return i;
      }
   }

   int oldest = -1;
   uint32_t oldest_age = 0;
   for (int i = 0; i < count; i++) {
      if (slots[i].state != LUMEN_IMAGE_SLOT_READY || !slots[i].has_texture) {
         continue;
      }
      uint32_t age = now - slots[i].used_at;
      if (oldest < 0 || age > oldest_age) {
         oldest = i;
         oldest_age = age;
      }
   }
   return oldest;
}
