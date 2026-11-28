#include "playback/hls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Signed CDN URLs can be long; keep a bounded line buffer that fits a full
 * 1 KB URL plus its attribute name and BYTERANGE fields. */
#define HLS_LINE_MAX 4096
#define HLS_ATTR_MAX 512

static void
set_string(char *out, size_t out_size, const char *value)
{
   if (!out || !out_size) {
      return;
   }
   snprintf(out, out_size, "%s", value ? value : "");
}

static char
ascii_lower(char c)
{
   return c >= 'A' && c <= 'Z' ? (char) (c - 'A' + 'a') : c;
}

static bool
equals_ci(const char *a, const char *b)
{
   if (!a || !b) {
      return false;
   }
   while (*a && *b) {
      if (ascii_lower(*a) != ascii_lower(*b)) {
         return false;
      }
      a++;
      b++;
   }
   return *a == '\0' && *b == '\0';
}

static bool
contains_ci(const char *haystack, const char *needle)
{
   if (!haystack || !needle || !needle[0]) {
      return false;
   }
   for (const char *p = haystack; *p; p++) {
      const char *h = p;
      const char *n = needle;
      while (*h && *n && ascii_lower(*h) == ascii_lower(*n)) {
         h++;
         n++;
      }
      if (!*n) {
         return true;
      }
   }
   return false;
}

static bool
next_line(const char *body, size_t len, size_t *offset, char *line, size_t line_size,
          bool *too_long)
{
   if (!body || !offset || !line || line_size == 0 || *offset >= len) {
      return false;
   }
   const char *start = body + *offset;
   const char *newline = memchr(start, '\n', len - *offset);
   size_t span = newline ? (size_t) (newline - start) : len - *offset;
   if (span >= line_size) {
      if (too_long) {
         *too_long = true;
      }
      return false;
   }
   memcpy(line, start, span);
   line[span] = '\0';
   *offset += newline ? span + 1 : span;

   size_t end = strlen(line);
   while (end > 0 && (line[end - 1] == '\r' || line[end - 1] == ' ' ||
                      line[end - 1] == '\t')) {
      line[--end] = '\0';
   }
   size_t begin = 0;
   while (line[begin] == ' ' || line[begin] == '\t') {
      begin++;
   }
   if (begin) {
      memmove(line, line + begin, strlen(line + begin) + 1);
   }
   return true;
}

static bool
is_directive(const char *line, const char *name)
{
   size_t n = strlen(name);
   return strncmp(line, name, n) == 0 && (line[n] == ':' || line[n] == '\0');
}

static const char *
after_colon(const char *line)
{
   const char *colon = strchr(line, ':');
   return colon ? colon + 1 : line;
}

static bool
attr_value(const char *attrs, const char *key, char *out, size_t out_size)
{
   if (!attrs || !key || !out || out_size == 0) {
      return false;
   }
   size_t key_len = strlen(key);
   const char *p = attrs;
   while (*p) {
      while (*p == ',' || *p == ' ' || *p == '\t') {
         p++;
      }
      if (!*p) {
         break;
      }
      const char *value = p + key_len;
      if (strncmp(p, key, key_len) != 0 ||
          (*value && *value != '=' && *value != ' ' && *value != '\t')) {
         while (*p && *p != ',') {
            p++;
         }
         continue;
      }
      while (*value == ' ' || *value == '\t') {
         value++;
      }
      if (*value == '=') {
         value++;
         while (*value == ' ' || *value == '\t') {
            value++;
         }
         size_t n = 0;
         bool truncated = false;
         if (*value == '"') {
            value++;
            while (*value && *value != '"') {
               if (n + 1 >= out_size) {
                  truncated = true;
                  break;
               }
               out[n++] = *value++;
            }
         } else {
            while (*value && *value != ',') {
               if (n + 1 >= out_size) {
                  truncated = true;
                  break;
               }
               out[n++] = *value++;
            }
         }
         out[n] = '\0';
         return !truncated;
      }
      while (*p && *p != ',') {
         p++;
      }
   }
   out[0] = '\0';
   return false;
}

static int
attr_int(const char *attrs, const char *key, int fallback)
{
   char value[HLS_ATTR_MAX];
   if (!attr_value(attrs, key, value, sizeof(value)) || !value[0]) {
      return fallback;
   }
   char *end = NULL;
   long parsed = strtol(value, &end, 10);
   return end && *end == '\0' ? (int) parsed : fallback;
}

static bool
parse_byterange(const char *value, uint64_t *start, uint64_t *length, bool *has_offset)
{
   if (!value || !value[0] || !start || !length || !has_offset) {
      return false;
   }
   const char *at = strchr(value, '@');
   char *end = NULL;
   unsigned long long len = strtoull(value, &end, 10);
   if (end == value || !len || (*end && *end != '@')) {
      return false;
   }
   if (at) {
      char *offset_end = NULL;
      unsigned long long offset = strtoull(at + 1, &offset_end, 10);
      if (offset_end == at + 1 || *offset_end) {
         return false;
      }
      *start = (uint64_t) offset;
      *has_offset = true;
   } else {
      *start = 0;
      *has_offset = false;
   }
   *length = (uint64_t) len;
   return true;
}

static bool
query_value(const char *url, const char *key, char *out, size_t out_size)
{
   if (!url || !key || !out || out_size == 0) {
      return false;
   }
   char needle[64];
   snprintf(needle, sizeof(needle), "?%s=", key);
   const char *p = strstr(url, needle);
   if (!p) {
      snprintf(needle, sizeof(needle), "&%s=", key);
      p = strstr(url, needle);
   }
   if (!p) {
      return false;
   }
   p = strchr(p, '=') + 1;
   size_t n = 0;
   while (*p && *p != '&' && *p != '#' && n + 1 < out_size) {
      out[n++] = *p++;
   }
   out[n] = '\0';
   return n > 0;
}

bool
lumen_hls_segment_id(const char *url, char *out, size_t out_size)
{
   if (!out || out_size == 0) {
      return false;
   }
   char value[LUMEN_HLS_URL_MAX];
   if (!query_value(url, "seg", value, sizeof(value))) {
      return false;
   }
   size_t len = strlen(value);
   if (len == 0 || len >= out_size) {
      return false;   /* Never return a truncated segment identity. */
   }
   memcpy(out, value, len + 1);
   return true;
}

bool
lumen_hls_resource_id(const char *url, char *out, size_t out_size)
{
   if (!url || strncmp(url, "https://", 8) != 0 || !out || out_size == 0) {
      return false;
   }
   const char *end = strpbrk(url, "?#");
   size_t len = end ? (size_t) (end - url) : strlen(url);
   if (len <= 8 || len >= out_size) {
      return false;   /* Empty host/path or truncation must never become an identity. */
   }
   memcpy(out, url, len);
   out[len] = '\0';

   /* Self-hosted getVideoBlob URLs carry the blob cid in the query, while
    * signed CDN URLs carry it in the path. Keep the identifying values but
    * drop token=, expires= and sid=, which change between playlists. */
   const char *keys[] = {"cid", "did"};
   bool first = true;
   for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
      char value[LUMEN_HLS_URL_MAX];
      if (!query_value(url, keys[i], value, sizeof(value))) {
         continue;
      }
      if (strlen(value) == sizeof(value) - 1) {
         return false;
      }
      int written = snprintf(out + len, out_size - len, "%c%s=%s",
                             first ? '?' : '&', keys[i], value);
      if (written < 0 || (size_t) written >= out_size - len) {
         return false;
      }
      len += (size_t) written;
      first = false;
   }
   return true;
}

bool
lumen_hls_same_resource(const char *a, const char *b)
{
   char a_seg[LUMEN_HLS_URL_MAX];
   char b_seg[LUMEN_HLS_URL_MAX];
   if (lumen_hls_segment_id(a, a_seg, sizeof(a_seg)) &&
       lumen_hls_segment_id(b, b_seg, sizeof(b_seg)) &&
       strcmp(a_seg, b_seg) == 0) {
      return true;
   }
   char a_resource[LUMEN_HLS_URL_MAX];
   char b_resource[LUMEN_HLS_URL_MAX];
   return lumen_hls_resource_id(a, a_resource, sizeof(a_resource)) &&
          lumen_hls_resource_id(b, b_resource, sizeof(b_resource)) &&
          strcmp(a_resource, b_resource) == 0;
}

bool
lumen_hls_playlist_find_resource(const lumen_hls_playlist *playlist,
                                 const char *url, size_t *out_index)
{
   if (!playlist || !url || !out_index) {
      return false;
   }
   for (size_t i = 0; i < playlist->segment_count && i < LUMEN_HLS_MAX_SEGMENTS; i++) {
      if (lumen_hls_same_resource(playlist->segments[i].url, url)) {
         *out_index = i;
         return true;
      }
   }
   return false;
}

static int
query_int(const char *url, const char *key)
{
   char value[64];
   if (!query_value(url, key, value, sizeof(value))) {
      return 0;
   }
   char *end = NULL;
   long parsed = strtol(value, &end, 10);
   return end && *end == '\0' ? (int) parsed : 0;
}

bool
lumen_hls_resolve_url(const char *base, const char *ref, char *out, size_t out_size)
{
   if (!base || !ref || !out || out_size == 0 || !ref[0]) {
      return false;
   }
   if (strncmp(ref, "https://", 8) == 0) {
      size_t len = strlen(ref);
      if (len >= out_size) {
         return false;   /* Never silently truncate a signed URL. */
      }
      memcpy(out, ref, len + 1);
      return true;
   }
   if (strncmp(ref, "http://", 7) == 0 || strncmp(base, "https://", 8) != 0) {
      return false;
   }
   if (ref[0] == '/' && ref[1] == '/') {
      int n = snprintf(out, out_size, "https:%s", ref);
      return n >= 0 && (size_t) n < out_size;
   }

   const char *path = strchr(base + 8, '/');
   const char *authority_end = path ? path : base + strlen(base);
   if (authority_end == base + 8) {
      return false;   /* Empty authority. */
   }
   size_t prefix = (size_t) (authority_end - base);

   if (ref[0] == '/') {
      int n = snprintf(out, out_size, "%.*s%s", (int) prefix, base, ref);
      return n >= 0 && (size_t) n < out_size;
   }

   /* A query-only reference replaces the playlist URL's query, not its last
    * path segment. Fragments are treated the same way. */
   const char *query = strpbrk(base, "?#");
   const char *doc_end = query ? query : base + strlen(base);
   if (doc_end < authority_end) {
      doc_end = authority_end;
   }
   if (ref[0] == '?') {
      int n;
      if (doc_end == authority_end) {
         n = snprintf(out, out_size, "%.*s/%s", (int) prefix, base, ref);
      } else {
         n = snprintf(out, out_size, "%.*s%s", (int) (doc_end - base), base, ref);
      }
      return n >= 0 && (size_t) n < out_size;
   }

   /* Path-relative references replace the document's last path segment. A
    * base with no path needs an explicit separator before the reference. */
   const char *last_slash = NULL;
   for (const char *p = authority_end; p < doc_end; p++) {
      if (*p == '/') {
         last_slash = p;
      }
   }
   int n;
   if (last_slash) {
      n = snprintf(out, out_size, "%.*s%s",
                   (int) (last_slash - base) + 1, base, ref);
   } else {
      n = snprintf(out, out_size, "%.*s/%s", (int) prefix, base, ref);
   }
   return n >= 0 && (size_t) n < out_size;
}

void
lumen_hls_playlist_init(lumen_hls_playlist *playlist)
{
   if (playlist) {
      memset(playlist, 0, sizeof(*playlist));
   }
}

static void
capture_sid(lumen_hls_playlist *playlist, const char *url)
{
   if (!playlist->sid[0]) {
      query_value(url, "sid", playlist->sid, sizeof(playlist->sid));
   }
}

static void
add_variant(lumen_hls_playlist *playlist, const char *attrs, const char *uri,
            const char *base_url)
{
   if (playlist->variant_count >= LUMEN_HLS_MAX_VARIANTS) {
      return;
   }
   lumen_hls_variant *v = &playlist->variants[playlist->variant_count];
   if (!lumen_hls_resolve_url(base_url, uri, v->url, sizeof(v->url))) {
      return;
   }
   attr_value(attrs, "CODECS", v->codecs, sizeof(v->codecs));
   attr_value(attrs, "AUDIO", v->audio_group, sizeof(v->audio_group));
   v->bandwidth = attr_int(attrs, "BANDWIDTH", 0);

   char resolution[HLS_ATTR_MAX];
   if (attr_value(attrs, "RESOLUTION", resolution, sizeof(resolution))) {
      char *x = strchr(resolution, 'x');
      if (!x) x = strchr(resolution, 'X');
      if (x) {
         *x = '\0';
         v->width = atoi(resolution);
         v->height = atoi(x + 1);
      }
   }
   v->track = query_int(v->url, "track");
   playlist->variant_count++;
   capture_sid(playlist, v->url);
}

static void
add_audio(lumen_hls_playlist *playlist, const char *attrs, const char *base_url)
{
   char type[LUMEN_HLS_NAME_MAX];
   char uri[LUMEN_HLS_URL_MAX];
   if (!attr_value(attrs, "TYPE", type, sizeof(type)) || !equals_ci(type, "AUDIO")) {
      return;
   }
   if (!attr_value(attrs, "URI", uri, sizeof(uri)) ||
       playlist->audio_count >= LUMEN_HLS_MAX_AUDIO_TRACKS) {
      return;
   }
   lumen_hls_audio_track *track = &playlist->audio[playlist->audio_count];
   if (!lumen_hls_resolve_url(base_url, uri, track->url, sizeof(track->url))) {
      return;
   }
   attr_value(attrs, "CODECS", track->codecs, sizeof(track->codecs));
   attr_value(attrs, "GROUP-ID", track->group_id, sizeof(track->group_id));
   attr_value(attrs, "NAME", track->name, sizeof(track->name));
   char default_value[LUMEN_HLS_NAME_MAX];
   track->is_default = attr_value(attrs, "DEFAULT", default_value, sizeof(default_value)) &&
                       equals_ci(default_value, "YES");
   track->track = query_int(track->url, "track");
   playlist->audio_count++;
   capture_sid(playlist, track->url);
}

static void
add_segment(lumen_hls_playlist *playlist, const char *uri, const char *base_url,
            double duration, bool has_byterange, uint64_t byte_start, uint64_t byte_length,
            bool has_byte_offset)
{
   if (playlist->segment_count >= LUMEN_HLS_MAX_SEGMENTS) {
      return;
   }
   lumen_hls_segment *segment = &playlist->segments[playlist->segment_count];
   if (!lumen_hls_resolve_url(base_url, uri, segment->url, sizeof(segment->url))) {
      return;
   }
   segment->duration = duration;
   segment->has_byterange = has_byterange;
   segment->has_byte_offset = has_byte_offset;
   segment->byte_start = byte_start;
   segment->byte_length = byte_length;
   if (has_byterange && !has_byte_offset && playlist->segment_count > 0) {
      /* RFC 8216: a range without @offset continues immediately after the
       * preceding sub-range in the same media resource. */
      const lumen_hls_segment *previous =
          &playlist->segments[playlist->segment_count - 1];
      if (previous->has_byterange && previous->byte_start <= UINT64_MAX - previous->byte_length) {
         segment->byte_start = previous->byte_start + previous->byte_length;
      }
   }
   playlist->segment_count++;
   capture_sid(playlist, segment->url);
}

bool
lumen_hls_parse(const char *body, size_t len, const char *base_url,
                lumen_hls_playlist *out)
{
   if (!body || len == 0 || !base_url || !out) {
      return false;
   }
   lumen_hls_playlist_init(out);
   if (strncmp(base_url, "https://", 8) != 0) {
      return false;
   }

   size_t offset = 0;
   size_t line_index = 0;
   char line[HLS_LINE_MAX];
   bool pending_variant = false;
   char variant_attrs[HLS_ATTR_MAX] = {0};
   double pending_duration = 0;
   bool has_duration = false;
   bool pending_byterange = false;
   bool byte_has_offset = false;
   uint64_t byte_start = 0;
   uint64_t byte_length = 0;
   bool too_long = false;

   while (!too_long && next_line(body, len, &offset, line, sizeof(line), &too_long)) {
      if (!line[0]) {
         continue;
      }
      if (line_index++ == 0 && !is_directive(line, "#EXTM3U")) {
         return false;
      }
      if (line[0] != '#') {
         if (pending_variant) {
            add_variant(out, variant_attrs, line, base_url);
            pending_variant = false;
            variant_attrs[0] = '\0';
         } else {
            add_segment(out, line, base_url, pending_duration, pending_byterange,
                        byte_start, byte_length, byte_has_offset);
         }
         has_duration = false;
         pending_duration = 0;
         pending_byterange = false;
         byte_has_offset = false;
         byte_start = byte_length = 0;
         continue;
      }

      if (is_directive(line, "#EXT-X-VERSION")) {
         out->version = atoi(after_colon(line));
      } else if (is_directive(line, "#EXT-X-TARGETDURATION")) {
         out->target_duration = strtod(after_colon(line), NULL);
      } else if (is_directive(line, "#EXT-X-MEDIA-SEQUENCE")) {
         out->media_sequence = strtoull(after_colon(line), NULL, 10);
      } else if (is_directive(line, "#EXT-X-STREAM-INF")) {
         set_string(variant_attrs, sizeof(variant_attrs), after_colon(line));
         pending_variant = true;
      } else if (is_directive(line, "#EXT-X-MEDIA")) {
         add_audio(out, after_colon(line), base_url);
      } else if (is_directive(line, "#EXTINF")) {
         const char *value = after_colon(line);
         char *comma = strchr(value, ',');
         char duration[HLS_ATTR_MAX];
         size_t n = comma ? (size_t) (comma - value) : strlen(value);
         if (n >= sizeof(duration)) n = sizeof(duration) - 1;
         memcpy(duration, value, n);
         duration[n] = '\0';
         pending_duration = strtod(duration, NULL);
         has_duration = pending_duration > 0;
      } else if (is_directive(line, "#EXT-X-BYTERANGE")) {
         pending_byterange = parse_byterange(after_colon(line), &byte_start, &byte_length,
                                             &byte_has_offset);
         if (!pending_byterange) {
            return false;
         }
      } else if (is_directive(line, "#EXT-X-MAP")) {
         const char *attrs = after_colon(line);
         char uri[LUMEN_HLS_URL_MAX];
         if (attr_value(attrs, "URI", uri, sizeof(uri)) &&
             lumen_hls_resolve_url(base_url, uri, out->map_url, sizeof(out->map_url))) {
            out->has_map = true;
            capture_sid(out, out->map_url);
            char range[HLS_ATTR_MAX];
            if (attr_value(attrs, "BYTERANGE", range, sizeof(range))) {
               if (!parse_byterange(range, &out->map_byte_start, &out->map_byte_length,
                                    &out->map_has_byte_offset)) {
                  return false;
               }
               out->map_has_byterange = true;
            }
         }
      }
      (void) has_duration;
   }
   if (too_long) {
      return false;
   }

   out->is_master = out->variant_count > 0;
   return out->is_master ? out->variant_count > 0
                         : out->has_map || out->segment_count > 0;
}

bool
lumen_hls_select_audio(const lumen_hls_playlist *playlist, const char *codec_prefix,
                       char *track_out, size_t track_size)
{
   if (!playlist || !codec_prefix || !track_out || track_size == 0) {
      return false;
   }
   for (size_t pass = 0; pass < 2; pass++) {
      for (size_t i = 0; i < playlist->audio_count; i++) {
         const lumen_hls_audio_track *track = &playlist->audio[i];
         if (!contains_ci(track->codecs, codec_prefix) || track->track <= 0) {
            continue;
         }
         if (pass == 0 && !track->is_default) {
            continue;
         }
         snprintf(track_out, track_size, "%d", track->track);
         return true;
      }
   }
   return false;
}

static bool
variant_is_h264(const lumen_hls_variant *variant)
{
   return variant && (contains_ci(variant->codecs, "avc1") ||
                      contains_ci(variant->codecs, "h264"));
}

const lumen_hls_variant *
lumen_hls_select_variant(const lumen_hls_playlist *playlist, int max_width)
{
   if (!playlist || playlist->variant_count == 0) {
      return NULL;
   }
   int limit = max_width > 0 ? max_width : 0x7fffffff;
   const lumen_hls_variant *best = NULL;
   int best_width = 0x7fffffff;

   for (size_t i = 0; i < playlist->variant_count; i++) {
      const lumen_hls_variant *v = &playlist->variants[i];
      if (!variant_is_h264(v)) {
         continue;
      }
      int width = v->width > 0 ? v->width : 0x7fffffff;
      if (width <= limit && width < best_width) {
         best = v;
         best_width = width;
      }
   }
   if (best) {
      return best;
   }
   for (size_t i = 0; i < playlist->variant_count; i++) {
      const lumen_hls_variant *v = &playlist->variants[i];
      if (!variant_is_h264(v)) {
         continue;
      }
      int width = v->width > 0 ? v->width : 0x7fffffff;
      if (width < best_width) {
         best = v;
         best_width = width;
      }
   }
   return best;
}
