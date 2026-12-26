#include "api/models.h"

#include <string.h>

const char *
lumen_creator_title(const lumen_creator *creator)
{
   return creator->handle[0] ? creator->handle : creator->did;
}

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
   /* The server can send an empty page with a cursor to resume from, so keep
    * a new one. An unchanged cursor ends paging, so it cannot loop. */
   if (appended > 0 ||
       (src->count == 0 && strcmp(dst->cursor, src->cursor) != 0)) {
      memcpy(dst->cursor, src->cursor, sizeof(dst->cursor));
   } else {
      dst->cursor[0] = '\0';
   }
   dst->cursor_rejected = src->cursor_rejected;
   return appended;
}

bool
lumen_video_list_more_available(const lumen_video_list *list)
{
   return list && list->cursor[0] != '\0' && list->count < LUMEN_MAX_VIDEOS;
}

bool
lumen_video_list_paging_failed(const lumen_video_list *list)
{
   return list && list->cursor_rejected && list->count < LUMEN_MAX_VIDEOS;
}

static bool
same_video(const lumen_video *a, const lumen_video *b)
{
   if (a->cid[0] && b->cid[0]) {
      return strcmp(a->cid, b->cid) == 0;
   }
   if (a->uri[0] && b->uri[0]) {
      return strcmp(a->uri, b->uri) == 0;
   }
   /* Without an identity, do not guess: a repeated fetch may still be a
    * different video and must not hide the one already in the list. */
   return false;
}

size_t
lumen_video_list_merge_first_page(lumen_video_list *dst,
                                  const lumen_video_list *fresh)
{
   if (!dst || !fresh) {
      return 0;
   }

   /* Walk the page backwards so each insert at index 0 leaves the fresh page
    * in its original order at the front of the list. */
   size_t added = 0;
   for (size_t i = fresh->count; i > 0; i--) {
      const lumen_video *video = &fresh->items[i - 1];
      bool present = false;
      for (size_t j = 0; j < dst->count; j++) {
         if (same_video(video, &dst->items[j])) {
            present = true;
            break;
         }
      }
      if (present) {
         continue;
      }

      /* The list is already bounded by LUMEN_MAX_VIDEOS; when full, the last
       * (oldest, least recently loaded) item makes room for the new upload. */
      size_t moving = dst->count < LUMEN_MAX_VIDEOS ? dst->count
                                                    : LUMEN_MAX_VIDEOS - 1;
      if (moving > 0) {
         memmove(&dst->items[1], &dst->items[0], moving * sizeof(*dst->items));
      }
      dst->items[0] = *video;
      if (dst->count < LUMEN_MAX_VIDEOS) {
         dst->count++;
      }
      added++;
   }
   /* Keep dst->cursor: the extra pages and the next page offset survive the
    * background refresh. */
   return added;
}
