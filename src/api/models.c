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

size_t
lumen_video_list_append(lumen_video_list *dst, const lumen_video_list *src)
{
   if (!dst || !src) {
      return 0;
   }
   size_t appended = 0;
   while (appended < src->count && dst->count < LUMEN_MAX_VIDEOS) {
      dst->items[dst->count++] = src->items[appended++];
   }
   /* A page that adds nothing ends paging, so an empty page cannot loop. */
   if (appended > 0) {
      memcpy(dst->cursor, src->cursor, sizeof(dst->cursor));
   } else {
      dst->cursor[0] = '\0';
   }
   return appended;
}
