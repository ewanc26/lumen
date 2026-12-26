#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* getLiveUsers has no response cursor. Request and retain the documented
 * default/official-web page size so the bounded list matches upstream without
 * claiming a paged live feed. */
#define LUMEN_MAX_STREAMS 50
#define LUMEN_MAX_VIDEOS 40
/* Page size for getVideoList. Must stay below LUMEN_MAX_VIDEOS, otherwise the
 * first page fills the buffer and "Load more" can never appear. */
#define LUMEN_VIDEO_PAGE_SIZE 20
#define LUMEN_MAX_CREATORS 40
#define LUMEN_TITLE_MAX 256
#define LUMEN_ID_MAX 160
/* atproto supports did:plc and hostname-only did:web. The longer is "did:web:"
 * and a 253-character hostname. */
#define LUMEN_DID_MAX 262
/* A handle is at most 253 characters. */
#define LUMEN_HANDLE_MAX 254
#define LUMEN_URL_MAX 512
#define LUMEN_TIME_MAX 64
/* A cursor is the URI of a record, so it gets a URI's room. */
#define LUMEN_CURSOR_MAX LUMEN_URL_MAX

typedef struct {
   char did[LUMEN_DID_MAX];
   char handle[LUMEN_HANDLE_MAX];
   char display_name[LUMEN_TITLE_MAX];
   char avatar[LUMEN_URL_MAX];
   char description[LUMEN_URL_MAX];
} lumen_creator;

typedef struct {
   char uri[LUMEN_URL_MAX];
   char cid[LUMEN_ID_MAX];
   char title[LUMEN_TITLE_MAX];
   char creator_did[LUMEN_DID_MAX];
   char creator_handle[LUMEN_HANDLE_MAX];
   char thumbnail[LUMEN_URL_MAX];
   char started_at[LUMEN_TIME_MAX];
   int viewer_count;
   bool live;
} lumen_stream;

typedef struct {
   char uri[LUMEN_URL_MAX];
   char cid[LUMEN_ID_MAX];
   char title[LUMEN_TITLE_MAX];
   char creator_did[LUMEN_DID_MAX];
   char creator_handle[LUMEN_HANDLE_MAX];
   char thumbnail[LUMEN_URL_MAX];
   char created_at[LUMEN_TIME_MAX];
   uint64_t duration_ms;
   int views;
} lumen_video;

typedef struct {
   lumen_stream items[LUMEN_MAX_STREAMS];
   size_t count;
   char cursor[LUMEN_CURSOR_MAX];
} lumen_stream_list;

typedef struct {
   lumen_video items[LUMEN_MAX_VIDEOS];
   size_t count;
   char cursor[LUMEN_CURSOR_MAX];
   bool cursor_rejected; /* the server sent one too long to use */
} lumen_video_list;

typedef struct {
   lumen_creator items[LUMEN_MAX_CREATORS];
   size_t count;
} lumen_creator_list;

typedef struct {
   char title[LUMEN_TITLE_MAX];
   char description[LUMEN_URL_MAX];
   bool description_truncated; /* description is only the start of it */
   char creator_did[LUMEN_DID_MAX];
   char thumbnail[LUMEN_URL_MAX];
   uint64_t duration_ms;
   char created_at[LUMEN_TIME_MAX];
   char uri[LUMEN_URL_MAX];
   char cid[LUMEN_ID_MAX];
   char creator_handle[LUMEN_HANDLE_MAX];
   int views;
   int likes;
} lumen_video_detail;

/* What to call a creator on screen: the handle, or the DID without one. */
const char *lumen_creator_title(const lumen_creator *creator);

void lumen_stream_list_clear(lumen_stream_list *list);
void lumen_video_list_clear(lumen_video_list *list);
void lumen_creator_list_clear(lumen_creator_list *list);

/* Append one page of videos to dst, bounded by LUMEN_MAX_VIDEOS. Returns the
 * number appended. dst takes src's cursor when something was appended, or when
 * src is empty and its cursor moved; otherwise paging ends. */
size_t lumen_video_list_append(lumen_video_list *dst, const lumen_video_list *src);

/* True if the list has a cursor to load from and room for more videos. */
bool lumen_video_list_more_available(const lumen_video_list *list);

/* True if more videos cannot be loaded because the cursor was unusable, so the
 * user should be told rather than shown the end of the list. */
bool lumen_video_list_paging_failed(const lumen_video_list *list);

/* Merge a freshly fetched first page into a list that may already contain
 * further pages. New videos are inserted at the front in page order; videos
 * already present (same cid, or same uri when cid is absent) stay where they
 * are. The paging cursor is kept, so "Load more" continues from the last page
 * the user requested, and the list never grows past LUMEN_MAX_VIDEOS. Returns
 * the number of videos inserted. */
size_t lumen_video_list_merge_first_page(lumen_video_list *dst,
                                         const lumen_video_list *fresh);
