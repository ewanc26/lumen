#pragma once

#include "api/models.h"
#include "util/rng.h"

#include <wolfram/xrpc.h>

#include <stdbool.h>
#include <stddef.h>

typedef struct {
   wf_xrpc_client *client; /* XRPC calls to the configured Stream.place host */
   wf_xrpc_client *media;  /* absolute HTTPS fetches: thumbnails, segments, ranges */
   char ca_path[320];
   long timeout_ms;
   bool ready;
} lumen_api;

wf_status lumen_api_init(lumen_api *api, const char *base_url, const char *ca_path,
                         long timeout_ms);
void lumen_api_shutdown(lumen_api *api);

/* Apply a new overall request deadline to the live client. Takes effect on the
 * next request; the Settings screen clamps the stored value before calling it. */
void lumen_api_set_timeout(lumen_api *api, long timeout_ms);

/* Copy of the configured HTTPS base URL, for resolving relative HLS URIs. */
wf_status lumen_api_base_url(lumen_api *api, char *out, size_t out_size);

wf_status lumen_api_health(lumen_api *api);
wf_status lumen_api_get_live(lumen_api *api, lumen_stream_list *out);
wf_status lumen_api_get_videos(lumen_api *api, const char *repo, const char *cursor,
                               lumen_video_list *out);
wf_status lumen_api_get_video(lumen_api *api, const char *uri,
                              lumen_video_detail *out);
wf_status lumen_api_search_creators(lumen_api *api, const char *query,
                                    lumen_creator_list *out);

/* Fetch a playlist body. Returns an owned NUL-terminated buffer, free with
 * free(). Full playlist URLs may carry a `sid`; never log them. */
wf_status lumen_api_get_playlist(lumen_api *api, bool live, const char *key,
                                 const char *track, const char *sid,
                                 char **out_body, size_t *out_len);

/* Playlist fetch that also reports the XRPC HTTP status (0 on transport
 * failure). Playback uses it to keep documented session/auth failures out of
 * the live retry loop. The status is a number, never an error body or URL. */
wf_status lumen_api_get_playlist_status(lumen_api *api, bool live, const char *key,
                                        const char *track, const char *sid,
                                        char **out_body, size_t *out_len,
                                        int *out_status);

/* Public HTTPS GET for CDN thumbnails. Never sends credentials. Returns an
 * owned buffer; URLs are full signed URLs and must not be logged. */
wf_status lumen_api_fetch_public(lumen_api *api, const char *url,
                                 size_t max_bytes, unsigned char **out_body,
                                 size_t *out_len);

/* Fetch variants that also report the HTTP status, or 0 when no response
 * arrived. Playback uses this to distinguish expired signed media URLs from
 * transport failures; callers must never log the signed URL itself. */
wf_status lumen_api_fetch_public_status(lumen_api *api, const char *url,
                                        size_t max_bytes, unsigned char **out_body,
                                        size_t *out_len, int *out_status);
wf_status lumen_api_fetch_range_status(lumen_api *api, const char *url, uint64_t start,
                                       uint64_t length, unsigned char **out_body,
                                       size_t *out_len, int *out_status);

/* Generic HTTPS GET used for fMP4 segments. The URL is already absolute and
 * must remain HTTPS; Lumen never configures credentials on this client. */
wf_status lumen_api_fetch_binary(lumen_api *api, const char *url,
                                 size_t max_bytes, unsigned char **out_body,
                                 size_t *out_len);

/* Fetch an explicit byte range from an fMP4 blob. Requires 206 because the
 * public response surface does not expose Content-Range; a 200 would not prove
 * that the requested slice was returned. */
wf_status lumen_api_fetch_range(lumen_api *api, const char *url, uint64_t start,
                                uint64_t length, unsigned char **out_body,
                                size_t *out_len);
