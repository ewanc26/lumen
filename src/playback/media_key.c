#include "playback/media_key.h"

bool
lumen_media_key_usable(const char *key)
{
   if (!key) {
      return false;
   }
   for (const unsigned char *p = (const unsigned char *) key; *p != '\0'; p++) {
      if (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
         return true;
      }
   }
   return false;
}
