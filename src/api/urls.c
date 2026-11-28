#include "api/urls.h"

#include <stdio.h>
#include <string.h>

#define PROFILE_CARD_PATH "/xrpc/place.stream.live.getProfileCard?id="
#define LIVE_THUMB_PATH "/api/playback/"
#define LIVE_THUMB_TAIL "/stream.jpg?ts="
#define VIDEO_THUMB_PREFIX "https://cdn.bsky.app/img/feed_thumbnail/plain/"

static bool
is_unreserved(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
}

static const char HEX[] = "0123456789ABCDEF";

bool
lumen_api_base_url_is_safe(const char *url, size_t max_len)
{
    if (!url || max_len == 0) {
        return false;
    }
    size_t len = strlen(url);
    if (len < 9 || len >= max_len || strncmp(url, "https://", 8) != 0) {
        return false;
    }

    const char *authority = url + 8;
    const char *end = authority;
    while (*end && *end != '/' && *end != '?' && *end != '#') {
        end++;
    }
    if (end == authority || *end == '?' || *end == '#') {
        return false;
    }

    for (const unsigned char *p = (const unsigned char *) url; *p; p++) {
        unsigned char c = *p;
        if (c <= 0x20 || c == 0x7f || c == '?' || c == '#' || c == '@' || c == '\\') {
            return false;
        }
    }
    return true;
}

bool
lumen_api_join_url(const char *base_url, const char *path, char *out, size_t out_size)
{
   if (!path || path[0] != '/' || !out || out_size == 0 ||
       !lumen_api_base_url_is_safe(base_url, out_size)) {
      return false;
   }
   for (const unsigned char *p = (const unsigned char *) path; *p; p++) {
      unsigned char c = *p;
      if (c <= 0x20 || c == 0x7f || c == '?' || c == '#' || c == '@' || c == '\\') {
         out[0] = '\0';
         return false;
      }
   }

   size_t base_len = strlen(base_url);
   while (base_len > 8 && base_url[base_len - 1] == '/') {
      base_len--;
   }
   size_t path_len = strlen(path);
   if (base_len + path_len >= out_size) {
      out[0] = '\0';
      return false;
   }
   memcpy(out, base_url, base_len);
   memcpy(out + base_len, path, path_len);
   out[base_len + path_len] = '\0';
   return true;
}

bool
lumen_api_profile_card_url(const char *base_url, const char *id, char *out,
                           size_t out_size)
{
    if (!id || !out || id[0] == '\0' ||
        !lumen_api_base_url_is_safe(base_url, out_size)) {
        return false;
    }

    size_t base_len = strlen(base_url);
    while (base_len > 8 && base_url[base_len - 1] == '/') {
        base_len--;
    }
    size_t path_len = strlen(PROFILE_CARD_PATH);
    if (base_len + path_len >= out_size) {
        return false;
    }

    memcpy(out, base_url, base_len);
    memcpy(out + base_len, PROFILE_CARD_PATH, path_len);
    size_t used = base_len + path_len;

    for (const unsigned char *p = (const unsigned char *) id; *p; p++) {
        size_t step = is_unreserved(*p) ? 1 : 3;
        if (step + used + 1 > out_size) {
            out[0] = '\0';
            return false;
        }
        if (step == 1) {
            out[used++] = (char) *p;
        } else {
            out[used++] = '%';
            out[used++] = HEX[*p >> 4];
            out[used++] = HEX[*p & 0x0F];
        }
    }
    out[used] = '\0';
    return true;
}

size_t
lumen_api_use_profile_cards(lumen_creator_list *creators, const char *base_url)
{
    if (!creators || !base_url) {
        return 0;
    }

    size_t filled = 0;
    for (size_t i = 0; i < creators->count && i < LUMEN_MAX_CREATORS; i++) {
        lumen_creator *creator = &creators->items[i];
        if (strncmp(creator->avatar, "http://", 7) == 0 ||
            strncmp(creator->avatar, "https://", 8) == 0) {
            continue;
        }
        const char *id = creator->handle[0] ? creator->handle : creator->did;
        if (lumen_api_profile_card_url(base_url, id, creator->avatar,
                                       sizeof(creator->avatar))) {
            filled++;
        } else {
            /* A bare blob CID is not a fetchable URL; do not offer it to the
             * image cache, which would request a meaningless path. */
            creator->avatar[0] = '\0';
        }
    }
    return filled;
}

static bool
append_bytes(char *out, size_t out_size, size_t *used, const char *value, size_t len)
{
   if (*used + len >= out_size) {
      return false;
   }
   memcpy(out + *used, value, len);
   *used += len;
   return true;
}

/* A user or blob identifier is one path segment. Keep the characters upstream
 * emits verbatim; encode anything that could change the path or query. */
static bool
append_path_segment(char *out, size_t out_size, size_t *used, const char *value)
{
   if (!value || value[0] == '\0') {
      return false;
   }
   for (const unsigned char *p = (const unsigned char *) value; *p; p++) {
      unsigned char c = *p;
      bool plain = is_unreserved(c) || c == ':' || c == '.';
      char encoded[4];
      const char *part;
      size_t len;
      if (plain) {
         part = (const char *) p;
         len = 1;
      } else {
         encoded[0] = '%';
         encoded[1] = HEX[c >> 4];
         encoded[2] = HEX[c & 0x0F];
         encoded[3] = '\0';
         part = encoded;
         len = 3;
      }
      if (!append_bytes(out, out_size, used, part, len)) {
         return false;
      }
   }
   return true;
}

bool
lumen_video_thumbnail_url(const char *did, const char *cid, char *out, size_t out_size)
{
   if (!did || !cid || !out || out_size == 0 || did[0] == '\0' || cid[0] == '\0') {
      return false;
   }
   size_t used = 0;
   if (!append_bytes(out, out_size, &used, VIDEO_THUMB_PREFIX,
                     strlen(VIDEO_THUMB_PREFIX)) ||
       !append_path_segment(out, out_size, &used, did) ||
       !append_bytes(out, out_size, &used, "/", 1) ||
       !append_path_segment(out, out_size, &used, cid) ||
       !append_bytes(out, out_size, &used, "@jpeg", 5)) {
      out[0] = '\0';
      return false;
   }
   out[used] = '\0';
   return true;
}

bool
lumen_live_thumbnail_url(const char *base_url, const char *handle,
                         uint64_t ts_bucket, char *out, size_t out_size)
{
   if (!handle || handle[0] == '\0' || !out || out_size == 0 ||
       !lumen_api_base_url_is_safe(base_url, out_size)) {
      return false;
   }
   size_t base_len = strlen(base_url);
   while (base_len > 8 && base_url[base_len - 1] == '/') {
      base_len--;
   }

   size_t used = 0;
   char bucket[24];
   int bucket_len = snprintf(bucket, sizeof(bucket), "%llu",
                             (unsigned long long) ts_bucket);
   if (bucket_len <= 0 || (size_t) bucket_len >= sizeof(bucket) ||
       !append_bytes(out, out_size, &used, base_url, base_len) ||
       !append_bytes(out, out_size, &used, LIVE_THUMB_PATH,
                     strlen(LIVE_THUMB_PATH)) ||
       !append_path_segment(out, out_size, &used, handle) ||
       !append_bytes(out, out_size, &used, LIVE_THUMB_TAIL,
                     strlen(LIVE_THUMB_TAIL)) ||
       !append_bytes(out, out_size, &used, bucket, (size_t) bucket_len)) {
      out[0] = '\0';
      return false;
   }
   out[used] = '\0';
   return true;
}

size_t
lumen_api_use_live_thumbnails(lumen_stream_list *streams, const char *base_url,
                              uint64_t ts_bucket)
{
   if (!streams || !base_url) {
      return 0;
   }

   size_t filled = 0;
   for (size_t i = 0; i < streams->count && i < LUMEN_MAX_STREAMS; i++) {
      lumen_stream *stream = &streams->items[i];
      /* Upstream cards always use the live snapshot route, so this replaces
       * any blob URL a record might have carried. */
      const char *user = stream->creator_handle[0] ? stream->creator_handle
                                                   : stream->creator_did;
      if (!lumen_live_thumbnail_url(base_url, user, ts_bucket, stream->thumbnail,
                                    sizeof(stream->thumbnail))) {
         stream->thumbnail[0] = '\0';
      } else {
         filled++;
      }
   }
   return filled;
}
