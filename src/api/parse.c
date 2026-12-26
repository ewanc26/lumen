#include "api/parse.h"
#include "api/number_limits.h"
#include "api/urls.h"
#include "playback/media_key.h"

#include <cJSON.h>
#include <stdio.h>
#include <string.h>

/* A string too long for `out` is cut between UTF-8 characters. */
static void
copy_str(const cJSON *obj, const char *key, char *out, size_t out_size)
{
   const cJSON *v = obj ? cJSON_GetObjectItemCaseSensitive(obj, key) : NULL;
   if (out_size == 0 || v == NULL || !cJSON_IsString(v) || !v->valuestring) {
      return;
   }
   size_t n = strlen(v->valuestring);
   if (n >= out_size) {
      n = out_size - 1;
      while (n > 0 && ((unsigned char) v->valuestring[n] & 0xC0) == 0x80) {
         n--;
      }
   }
   memcpy(out, v->valuestring, n);
   out[n] = '\0';
}

/* For identifiers: a cut one would name something else, so leave it empty. */
static void
copy_id(const cJSON *obj, const char *key, char *out, size_t out_size)
{
   const cJSON *v = obj ? cJSON_GetObjectItemCaseSensitive(obj, key) : NULL;
   if (v != NULL && cJSON_IsString(v) && v->valuestring &&
       strlen(v->valuestring) < out_size) {
      copy_str(obj, key, out, out_size);
   }
}

static void
copy_author(const cJSON *obj, char *did, size_t did_size, char *handle, size_t handle_size,
            char *name, size_t name_size, char *avatar, size_t avatar_size)
{
   const cJSON *a = obj ? cJSON_GetObjectItemCaseSensitive(obj, "author") : NULL;
   if (!cJSON_IsObject(a)) {
      return;
   }
   copy_id(a, "did", did, did_size);
   copy_id(a, "handle", handle, handle_size);
   copy_str(a, "displayName", name, name_size);
   copy_id(a, "avatar", avatar, avatar_size);
}

static void
copy_thumb(const cJSON *record, const char *did, char *out, size_t out_size)
{
   const cJSON *thumb = record ? cJSON_GetObjectItemCaseSensitive(record, "thumb") : NULL;
   const cJSON *ref = thumb ? cJSON_GetObjectItemCaseSensitive(thumb, "ref") : NULL;
   const cJSON *link = ref ? cJSON_GetObjectItemCaseSensitive(ref, "$link") : NULL;
   const cJSON *cid = thumb ? cJSON_GetObjectItemCaseSensitive(thumb, "cid") : NULL;
   const cJSON *value = cJSON_IsString(link) ? link : cid;
   if (value == NULL || !cJSON_IsString(value) || !value->valuestring ||
       !lumen_video_thumbnail_url(did, value->valuestring, out, out_size)) {
      out[0] = '\0';
   }
}

static uint64_t
number_u64(const cJSON *obj, const char *key, uint64_t cap)
{
   const cJSON *v = obj ? cJSON_GetObjectItemCaseSensitive(obj, key) : NULL;
   if (v != NULL && cJSON_IsNumber(v)) {
      return lumen_json_u64_capped(v->valuedouble, cap);
   }
   return 0;
}

int
lumen_parse_live_users(const char *json, size_t len, lumen_stream_list *out)
{
   if (!json || !out) {
      return 0;
   }
   memset(out, 0, sizeof(*out));
   cJSON *root = cJSON_ParseWithLength(json, len);
   if (!root) {
      return 0;
   }
   const cJSON *streams = cJSON_GetObjectItemCaseSensitive(root, "streams");
   if (!cJSON_IsArray(streams)) {
      cJSON_Delete(root);
      return 0;
   }

   const cJSON *item = NULL;
   cJSON_ArrayForEach(item, streams) {
      if (out->count >= LUMEN_MAX_STREAMS) {
         break;
      }
      if (!cJSON_IsObject(item)) {
         continue; /* the streams after it are still good */
      }
      lumen_stream *s = &out->items[out->count++];
      const cJSON *record = cJSON_GetObjectItemCaseSensitive(item, "record");
      copy_id(item, "uri", s->uri, sizeof(s->uri));
      copy_id(item, "cid", s->cid, sizeof(s->cid));
      copy_str(item, "indexedAt", s->started_at, sizeof(s->started_at));
      copy_author(item, s->creator_did, sizeof(s->creator_did),
                  s->creator_handle, sizeof(s->creator_handle),
                  s->title, 1, /* discard display name here */
                  s->thumbnail, 0);
      copy_str(record, "title", s->title, sizeof(s->title));
      if (cJSON_IsObject(record)) {
         copy_str(record, "createdAt", s->started_at, sizeof(s->started_at));
      }
      /* Live thumbnails come from the snapshot route, not the record blob. */
      const cJSON *vc = cJSON_GetObjectItemCaseSensitive(item, "viewerCount");
      s->viewer_count = (int) number_u64(vc, "count", LUMEN_JSON_COUNT_MAX);
      s->live = true;
      /* The DID is the playback key: without one the card could never play. */
      if (!lumen_media_key_usable(s->creator_did)) {
         memset(s, 0, sizeof(*s));
         out->count--;
      }
   }
   cJSON_Delete(root);
   /* An empty streams array is a valid "nothing live" response, not a parse
    * failure. Treat it as success so the UI shows an empty state. */
   return 1;
}

int
lumen_parse_videos(const char *json, size_t len, lumen_video_list *out)
{
   if (!json || !out) {
      return 0;
   }
   memset(out, 0, sizeof(*out));
   cJSON *root = cJSON_ParseWithLength(json, len);
   if (!root) {
      return 0;
   }
   copy_id(root, "cursor", out->cursor, sizeof(out->cursor));
   const cJSON *cursor = cJSON_GetObjectItemCaseSensitive(root, "cursor");
   out->cursor_rejected = cJSON_IsString(cursor) && cursor->valuestring &&
                          strlen(cursor->valuestring) >= sizeof(out->cursor);
   const cJSON *videos = cJSON_GetObjectItemCaseSensitive(root, "videos");
   if (!cJSON_IsArray(videos)) {
      cJSON_Delete(root);
      return 0;
   }

   const cJSON *item = NULL;
   cJSON_ArrayForEach(item, videos) {
      if (out->count >= LUMEN_MAX_VIDEOS) {
         break;
      }
      if (!cJSON_IsObject(item)) {
         continue; /* the videos after it are still good */
      }
      lumen_video *v = &out->items[out->count++];
      const cJSON *record = cJSON_GetObjectItemCaseSensitive(item, "record");
      copy_id(item, "uri", v->uri, sizeof(v->uri));
      copy_id(item, "cid", v->cid, sizeof(v->cid));
      copy_author(item, v->creator_did, sizeof(v->creator_did),
                  v->creator_handle, sizeof(v->creator_handle),
                  v->title, 1, v->thumbnail, 0);
      if (cJSON_IsObject(record)) {
         copy_str(record, "title", v->title, sizeof(v->title));
         copy_str(record, "createdAt", v->created_at, sizeof(v->created_at));
         v->duration_ms =
             number_u64(record, "durationMs", LUMEN_JSON_DURATION_MS_MAX);
         copy_thumb(record, v->creator_did, v->thumbnail, sizeof(v->thumbnail));
      }
      const cJSON *counts = cJSON_GetObjectItemCaseSensitive(item, "viewCounts");
      v->views = (int) number_u64(counts, "count", LUMEN_JSON_COUNT_MAX);

      /* With neither, there is nothing to play or to match on the next
       * refresh, which would list the video again. Over-long values are empty. */
      if (v->cid[0] == '\0' && v->uri[0] == '\0') {
         memset(v, 0, sizeof(*v));
         out->count--;
      }
   }
   cJSON_Delete(root);
   /* The server can return fewer items than requested and no cursor. An empty
    * videos array is still a valid page, not a malformed response. */
   return 1;
}

int
lumen_parse_actors(const char *json, size_t len, lumen_creator_list *out)
{
   if (!json || !out) {
      return 0;
   }
   memset(out, 0, sizeof(*out));
   cJSON *root = cJSON_ParseWithLength(json, len);
   if (!root) {
      return 0;
   }
   const cJSON *actors = cJSON_GetObjectItemCaseSensitive(root, "actors");
   if (!cJSON_IsArray(actors)) {
      cJSON_Delete(root);
      return 0;
   }

   const cJSON *item = NULL;
   cJSON_ArrayForEach(item, actors) {
      if (out->count >= LUMEN_MAX_CREATORS) {
         break;
      }
      if (!cJSON_IsObject(item)) {
         continue; /* the creators after it are still good */
      }
      char handle[LUMEN_HANDLE_MAX] = {0};
      lumen_creator *c = &out->items[out->count];
      copy_id(item, "did", c->did, sizeof(c->did));
      copy_id(item, "handle", handle, sizeof(handle));
      if (c->did[0] == '\0' && handle[0] == '\0') {
         continue; /* nothing to show or open */
      }
      out->count++;
      snprintf(c->handle, sizeof(c->handle), "%s", handle);
      if (handle[0]) {
         snprintf(c->display_name, sizeof(c->display_name), "@%s", handle);
      }
   }
   cJSON_Delete(root);
   /* A prefix with no matches is a valid typeahead result. */
   return 1;
}

int
lumen_parse_video_detail(const char *json, size_t len, lumen_video_detail *out)
{
   if (!json || !out) {
      return 0;
   }
   memset(out, 0, sizeof(*out));
   cJSON *root = cJSON_ParseWithLength(json, len);
   if (!root) {
      return 0;
   }
   const cJSON *record = cJSON_GetObjectItemCaseSensitive(root, "record");
   const cJSON *author = cJSON_GetObjectItemCaseSensitive(root, "author");
   copy_id(root, "uri", out->uri, sizeof(out->uri));
   copy_id(root, "cid", out->cid, sizeof(out->cid));
   copy_id(author, "did", out->creator_did, sizeof(out->creator_did));
   copy_id(author, "handle", out->creator_handle, sizeof(out->creator_handle));
   copy_str(record, "description", out->description, sizeof(out->description));
   const cJSON *description =
       record ? cJSON_GetObjectItemCaseSensitive(record, "description") : NULL;
   out->description_truncated =
       cJSON_IsString(description) && description->valuestring &&
       strlen(description->valuestring) >= sizeof(out->description);
   const cJSON *counts = cJSON_GetObjectItemCaseSensitive(root, "viewCounts");
   out->views = (int) number_u64(counts, "count", LUMEN_JSON_COUNT_MAX);
   out->likes = (int) number_u64(root, "likeCount", LUMEN_JSON_COUNT_MAX);
   copy_str(record, "title", out->title, sizeof(out->title));
   copy_str(record, "createdAt", out->created_at, sizeof(out->created_at));
   out->duration_ms = number_u64(record, "durationMs", LUMEN_JSON_DURATION_MS_MAX);
   copy_thumb(record, out->creator_did, out->thumbnail, sizeof(out->thumbnail));
   cJSON_Delete(root);
   return out->title[0] != '\0';
}
