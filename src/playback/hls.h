#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Lumen's deliberately small HLS/fMP4 playlist model. This is not a generic
 * HLS implementation: Stream.place's verified playlists use EXT-X-MAP plus
 * fMP4 segments/blobs, occasionally with EXT-X-BYTERANGE. */

#define LUMEN_HLS_URL_MAX 1024
#define LUMEN_HLS_CODECS_MAX 160
#define LUMEN_HLS_NAME_MAX 96
#define LUMEN_HLS_MAX_VARIANTS 8
#define LUMEN_HLS_MAX_AUDIO_TRACKS 8
#define LUMEN_HLS_MAX_SEGMENTS 96

typedef struct {
   char url[LUMEN_HLS_URL_MAX];
   char codecs[LUMEN_HLS_CODECS_MAX];
   char audio_group[LUMEN_HLS_NAME_MAX];
   int bandwidth;
   int width;
   int height;
   int track;
} lumen_hls_variant;

typedef struct {
   char url[LUMEN_HLS_URL_MAX];
   char codecs[LUMEN_HLS_CODECS_MAX];
   char group_id[LUMEN_HLS_NAME_MAX];
   char name[LUMEN_HLS_NAME_MAX];
   int track;
   bool is_default;
} lumen_hls_audio_track;

typedef struct {
   char url[LUMEN_HLS_URL_MAX];
   double duration;
   uint64_t byte_start;
   uint64_t byte_length;
   bool has_byterange;
   bool has_byte_offset;
} lumen_hls_segment;

typedef struct {
   bool is_master;
   int version;
   char sid[64];
   double target_duration;
   uint64_t media_sequence;

   lumen_hls_variant variants[LUMEN_HLS_MAX_VARIANTS];
   size_t variant_count;
   lumen_hls_audio_track audio[LUMEN_HLS_MAX_AUDIO_TRACKS];
   size_t audio_count;

   char map_url[LUMEN_HLS_URL_MAX];
   uint64_t map_byte_start;
   uint64_t map_byte_length;
   bool has_map;
   bool map_has_byterange;
   bool map_has_byte_offset;

   lumen_hls_segment segments[LUMEN_HLS_MAX_SEGMENTS];
   size_t segment_count;
} lumen_hls_playlist;

void lumen_hls_playlist_init(lumen_hls_playlist *playlist);

/* Resolve an HLS reference against the absolute HTTPS URL the playlist came
 * from. Root references use the base origin, path references replace the
 * document's last path segment, and query-only references replace its query.
 * Absolute HTTPS references are kept only when they fit; HTTP references,
 * unsafe bases and truncation fail. */
bool lumen_hls_resolve_url(const char *base_url, const char *ref,
                           char *out, size_t out_size);

/* Copy the documented `seg` value (for example "init.m4s" or "7.m4s") from a
 * live segment URL. Returns false for VOD blobs and for absent/empty values;
 * callers then fall back to the resource identity. */
bool lumen_hls_segment_id(const char *url, char *out, size_t out_size);

/* Copy the token-free HTTPS resource identity: the scheme, host and path plus
 * any `cid` or `did` query values that distinguish resources. Signing values
 * (`token`, `expires`) and fragments are dropped, so the identity stays stable
 * when a refreshed playlist signs the same blob again. Never truncates. */
bool lumen_hls_resource_id(const char *url, char *out, size_t out_size);

/* Compare two media URLs by `seg` first and then by token-free resource
 * identity. Used to recognise the same blob or init map after playlist renewal. */
bool lumen_hls_same_resource(const char *a, const char *b);

/* Find the same media resource in a refreshed playlist, matching `seg` first
 * and then the token-free resource identity. Returns false for absent or
 * malformed URLs and when the resource is not in the playlist. */
bool lumen_hls_playlist_find_resource(const lumen_hls_playlist *playlist,
                                      const char *url, size_t *out_index);

/* Parse a bounded playlist body. `base_url` is the absolute HTTPS URL the
 * playlist came from and is used to resolve relative URIs. Returns true only
 * for a well-formed #EXTM3U document with at least one usable entry. */
bool lumen_hls_parse(const char *body, size_t len, const char *base_url,
                     lumen_hls_playlist *out);

/* Select the first audio track advertising `codec_prefix` (for example
 * "mp4a"), preferring DEFAULT=YES. Returns false when no track qualifies. */
bool lumen_hls_select_audio(const lumen_hls_playlist *playlist,
                            const char *codec_prefix, char *track_out,
                            size_t track_size);

/* Returns the smallest H.264 variant no wider than `max_width`, or the smallest
 * H.264 variant when every variant is wider. Returns NULL when no advertised
 * variant is H.264. */
const lumen_hls_variant *lumen_hls_select_variant(const lumen_hls_playlist *playlist,
                                                   int max_width);
