#include "api/models.h"

#include <string.h>

void
lumen_stream_list_clear(lumen_stream_list *list)
{
   if (list) {
      memset(list, 0, sizeof(*list));
   }
}

void
lumen_video_list_clear(lumen_video_list *list)
{
   if (list) {
      memset(list, 0, sizeof(*list));
   }
}

void
lumen_creator_list_clear(lumen_creator_list *list)
{
   if (list) {
      memset(list, 0, sizeof(*list));
   }
}
