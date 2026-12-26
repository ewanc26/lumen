#include "app/list_view.h"

#include <stdio.h>

void
lumen_video_list_title(char *out, size_t out_size, const char *creator, bool stuck)
{
   if (!stuck) {
      snprintf(out, out_size, "%s", creator ? creator : "Videos");
   } else {
      snprintf(out, out_size, "Can't load more (X retries)%s%s",
               creator ? ": " : "", creator ? creator : "");
   }
}
