#include "api/client.h"
#include "api/parse.h"
#include "api/range_limits.h"
#include "api/urls.h"
#include "util/log.h"
#include "util/redact.h"
#include "util/rng.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define API_MAX_RESPONSE (2u * 1024u * 1024u)
#define PLAYLIST_MAX_BYTES (256u * 1024u)

static wf_status
fetch_json(lumen_api *api, const char *nsid, const wf_xrpc_param *params,
           size_t param_count, char **out_body, size_t *out_len, int *out_status)
{
   *out_body = NULL;
   *out_len = 0;
   if (out_status) {
      *out_status = 0;
   }
   if (!api || !api->ready || !nsid) {
      return WF_ERR_STATE;
   }

   LUMEN_LOGD("XRPC %s: %zu parameter(s)", nsid, param_count);
   wf_response response = {0};
   wf_status st = wf_xrpc_query_params(api->client, nsid, params, param_count, &response);
   if (out_status) {
      *out_status = (int) response.status;
   }
   if (st != WF_OK) {
      LUMEN_LOGE("XRPC %s failed (%d)", nsid, (int) st);
      wf_response_free(&response);
      return st;
   }
   LUMEN_LOGD("XRPC %s: HTTP %d, %zu bytes", nsid, (int) response.status,
              response.body_len);

   if (!response.body || response.body_len == 0) {
      LUMEN_LOGE("XRPC %s returned an empty body", nsid);
      wf_response_free(&response);
      return WF_ERR_PARSE;
   }

   char *copy = malloc(response.body_len + 1);
   if (!copy) {
      wf_response_free(&response);
      return WF_ERR_ALLOC;
   }
   memcpy(copy, response.body, response.body_len);
   copy[response.body_len] = '\0';
   *out_body = copy;
   *out_len = response.body_len;
   wf_response_free(&response);
   return WF_OK;
}

/* HTTPS is refused without the per-installation TLS RNG: a handshake seeded
 * from the platform fallback is not acceptable (main.c refuses to start
 * without the seed; this keeps the client from coming up without it too). */
static wf_status
make_client(const char *base_url, const char *ca_path, long timeout_ms,
            wf_xrpc_client **out)
{
   *out = NULL;
   if (!lumen_rng_ready()) {
      LUMEN_LOGE("TLS RNG is not provisioned; refusing to create an HTTPS client");
      return WF_ERR_STATE;
   }
   wf_xrpc_client *client = wf_xrpc_client_new(base_url);
   if (!client) {
      return WF_ERR_ALLOC;
   }
   wf_xrpc_client_set_max_response_bytes(client, API_MAX_RESPONSE);
   wf_xrpc_client_set_https_only(client, 1);
   wf_xrpc_client_set_max_redirects(client, 3);
   wf_xrpc_client_set_total_timeout_ms(client, timeout_ms);
   wf_xrpc_client_set_user_agent(client, "lumen (Wii U)");
   wf_xrpc_client_set_ca_bundle(client, ca_path);
   wf_status rng = wf_xrpc_client_set_tls_rng(client, lumen_rng_random, NULL);
   if (rng != WF_OK) {
      LUMEN_LOGE("could not install TLS RNG (%d); refusing the client", (int) rng);
      wf_xrpc_client_free(client);
      return rng;
   }
   *out = client;
   return WF_OK;
}

wf_status
lumen_api_init(lumen_api *api, const char *base_url, const char *ca_path, long timeout_ms)
{
   if (!api || !base_url || !ca_path ||
       !lumen_api_base_url_is_safe(base_url, 512)) {
      return WF_ERR_INVALID_ARG;
   }
   memset(api, 0, sizeof(*api));
   snprintf(api->ca_path, sizeof(api->ca_path), "%s", ca_path);
   api->timeout_ms = timeout_ms;

   /* Two clients, so media fetches never share request state or settings with
    * XRPC calls. Neither carries credentials. The media client is created with
    * the same base URL only because Wolfram needs one; it only issues absolute
    * GETs. */
   wf_status st = make_client(base_url, ca_path, timeout_ms, &api->client);
   if (st == WF_OK) {
      st = make_client(base_url, ca_path, timeout_ms, &api->media);
   }
   if (st != WF_OK) {
      lumen_api_shutdown(api);
      return st;
   }

   api->ready = true;
   /* Never write the configured URL to the log: a user could place
    * credentials or a token in it, and logs are appended on-device. */
   LUMEN_LOGI("Stream.place API client ready");
   return WF_OK;
}

void
lumen_api_shutdown(lumen_api *api)
{
   if (!api) {
      return;
   }
   if (api->client) {
      wf_xrpc_client_free(api->client);
      api->client = NULL;
   }
   if (api->media) {
      wf_xrpc_client_free(api->media);
      api->media = NULL;
   }
   api->ready = false;
}

void
lumen_api_set_timeout(lumen_api *api, long timeout_ms)
{
   if (!api || timeout_ms <= 0) {
      return;
   }
   api->timeout_ms = timeout_ms;
   if (api->client) {
      /* Wolfram snapshots this value at the start of each request, so the
       * change takes effect on the next XRPC call without reinitialising. */
      wf_xrpc_client_set_total_timeout_ms(api->client, timeout_ms);
   }
   if (api->media) {
      wf_xrpc_client_set_total_timeout_ms(api->media, timeout_ms);
   }
}

wf_status
lumen_api_base_url(lumen_api *api, char *out, size_t out_size)
{
   if (!api || !api->ready || !out || out_size == 0) {
      return WF_ERR_INVALID_ARG;
   }
   char *base = wf_xrpc_get_base_url(api->client);
   if (!base) {
      return WF_ERR_ALLOC;
   }
   int n = snprintf(out, out_size, "%s", base);
   free(base);
   return n >= 0 && (size_t) n < out_size ? WF_OK : WF_ERR_VALIDATION;
}

wf_status
lumen_api_health(lumen_api *api)
{
   char url[512];
   if (!api || !api->ready) {
      return WF_ERR_STATE;
   }
   char *base = wf_xrpc_get_base_url(api->client);
   if (!base) {
      return WF_ERR_ALLOC;
   }
   bool joined = lumen_api_join_url(base, "/api/healthz", url, sizeof(url));
   free(base);
   if (!joined) {
      return WF_ERR_INVALID_ARG;
   }

   wf_response response = {0};
   wf_status st = wf_http_get_limited(api->client, url, 1024, &response);
   if (st == WF_OK && response.status != 200) {
      st = WF_ERR_HTTP;
   }
   wf_response_free(&response);
   return st;
}

wf_status
lumen_api_get_live(lumen_api *api, lumen_stream_list *out)
{
   char *body = NULL;
   size_t len = 0;
   char limit[8];
   snprintf(limit, sizeof(limit), "%d", LUMEN_MAX_STREAMS);
   wf_xrpc_param params[] = {{"limit", limit}};
   wf_status st = fetch_json(api, "place.stream.live.getLiveUsers", params, 1, &body, &len,
                              NULL);
   if (st != WF_OK) {
      return st;
   }
   int ok = lumen_parse_live_users(body, len, out);
   free(body);
   if (!ok) {
      return WF_ERR_PARSE;
   }

   /* Upstream cards request the live snapshot through the API base and add a
    * two-minute cache-busting bucket. The route is source-verified; whether the
    * Wii U can fetch it is not asserted here. */
   time_t now = time(NULL);
   uint64_t bucket = now > 0 ? (uint64_t) now / 120 : 0;
   char base[512];
   if (lumen_api_base_url(api, base, sizeof(base)) == WF_OK) {
      (void) lumen_api_use_live_thumbnails(out, base, bucket);
   }
   return WF_OK;
}

wf_status
lumen_api_get_videos(lumen_api *api, const char *repo, const char *cursor,
                     lumen_video_list *out)
{
   char *body = NULL;
   size_t len = 0;
   wf_xrpc_param params[3];
   size_t count = 0;
   char limit[8];
   snprintf(limit, sizeof(limit), "%d", LUMEN_VIDEO_PAGE_SIZE);
   params[count++] = (wf_xrpc_param) {"limit", limit};
   if (repo && repo[0]) {
      params[count++] = (wf_xrpc_param) {"repo", repo};
   }
   if (cursor && cursor[0]) {
      params[count++] = (wf_xrpc_param) {"cursor", cursor};
   }

   wf_status st = fetch_json(api, "place.stream.media.getVideoList", params, count,
                             &body, &len, NULL);
   if (st != WF_OK) {
      return st;
   }
   int ok = lumen_parse_videos(body, len, out);
   free(body);
   return ok ? WF_OK : WF_ERR_PARSE;
}

wf_status
lumen_api_get_video(lumen_api *api, const char *uri, lumen_video_detail *out)
{
   char *body = NULL;
   size_t len = 0;
   wf_xrpc_param params[] = {{"uri", uri}};
   wf_status st = fetch_json(api, "place.stream.media.getVideo", params, 1, &body, &len,
                              NULL);
   if (st != WF_OK) {
      return st;
   }
   int ok = lumen_parse_video_detail(body, len, out);
   free(body);
   return ok ? WF_OK : WF_ERR_PARSE;
}

wf_status
lumen_api_search_creators(lumen_api *api, const char *query, lumen_creator_list *out)
{
   char *body = NULL;
   size_t len = 0;
   wf_xrpc_param params[] = {{"q", query}, {"limit", "40"}};
   wf_status st = fetch_json(api, "place.stream.live.searchActorsTypeahead", params, 2,
                             &body, &len, NULL);
   if (st != WF_OK) {
      return st;
   }
   int ok = lumen_parse_actors(body, len, out);
   free(body);
   if (!ok) {
      return WF_ERR_PARSE;
   }

   /* Typeahead actors rarely carry a fetchable avatar URL. Use the documented
    * profile-card endpoint for creator cards; VOD and live cards use the image
    * sources applied by the parsers and get_live(). */
   char base[512];
   if (lumen_api_base_url(api, base, sizeof(base)) == WF_OK) {
      (void) lumen_api_use_profile_cards(out, base);
   }
   return WF_OK;
}

static void
set_http_status(int *out_status, long status)
{
   if (!out_status) {
      return;
   }
   *out_status = status > 0 && status <= INT_MAX ? (int) status : 0;
}

static wf_status
fetch_absolute(lumen_api *api, const char *url, size_t max_bytes, bool public_only,
               unsigned char **out_body, size_t *out_len, int *out_status)
{
   *out_body = NULL;
   *out_len = 0;
   set_http_status(out_status, 0);
   if (!api || !api->ready || !url || url[0] == '\0') {
      return WF_ERR_INVALID_ARG;
   }

   char shown[LUMEN_URL_LOG_MAX];
   lumen_redact_url(url, shown, sizeof(shown));
   LUMEN_LOGD("GET %s (%s, max %zu bytes)", shown, public_only ? "public" : "limited",
              max_bytes);
   wf_response response = {0};
   wf_status st = public_only
                      ? wf_http_get_public(api->media, url, max_bytes, &response)
                      : wf_http_get_limited(api->media, url, max_bytes, &response);
   set_http_status(out_status, response.status);
   LUMEN_LOGD("GET %s: transport %d, HTTP %d, %zu bytes", shown, (int) st,
              (int) response.status, response.body_len);
   if (st != WF_OK && st != WF_ERR_HTTP) {
      wf_response_free(&response);
      return st;
   }
   if (st == WF_ERR_HTTP || response.status < 200 || response.status >= 300) {
      wf_response_free(&response);
      return WF_ERR_HTTP;
   }
   if (!response.body || response.body_len == 0 || response.body_len > max_bytes) {
      wf_response_free(&response);
      return WF_ERR_VALIDATION;
   }

   unsigned char *copy = malloc(response.body_len);
   if (!copy) {
      wf_response_free(&response);
      return WF_ERR_ALLOC;
   }
   memcpy(copy, response.body, response.body_len);
   *out_body = copy;
   *out_len = response.body_len;
   wf_response_free(&response);
   return WF_OK;
}

wf_status
lumen_api_fetch_public(lumen_api *api, const char *url, size_t max_bytes,
                       unsigned char **out_body, size_t *out_len)
{
   return fetch_absolute(api, url, max_bytes, true, out_body, out_len, NULL);
}

wf_status
lumen_api_fetch_public_status(lumen_api *api, const char *url, size_t max_bytes,
                              unsigned char **out_body, size_t *out_len,
                              int *out_status)
{
   return fetch_absolute(api, url, max_bytes, true, out_body, out_len, out_status);
}

wf_status
lumen_api_fetch_binary(lumen_api *api, const char *url, size_t max_bytes,
                       unsigned char **out_body, size_t *out_len)
{
   return fetch_absolute(api, url, max_bytes, false, out_body, out_len, NULL);
}

static wf_status
fetch_range(lumen_api *api, const char *url, uint64_t start, uint64_t length,
            unsigned char **out_body, size_t *out_len, int *out_status)
{
   *out_body = NULL;
   *out_len = 0;
   set_http_status(out_status, 0);
   if (!api || !api->ready || !url || !url[0] ||
       !lumen_range_request_ok(start, length, API_MAX_RESPONSE)) {
      return WF_ERR_INVALID_ARG;
   }

   char range[96];
   snprintf(range, sizeof(range), "bytes=%llu-%llu", (unsigned long long) start,
            (unsigned long long) (start + length - 1));
   wf_http_header headers[] = {{"Range", range}};
   char shown[LUMEN_URL_LOG_MAX];
   lumen_redact_url(url, shown, sizeof(shown));
   LUMEN_LOGD("GET %s (range %s)", shown, range);
   wf_response response = {0};
   wf_status st = wf_http_get_with_headers(api->media, url, headers, 1, &response);
   set_http_status(out_status, response.status);
   LUMEN_LOGD("GET %s: transport %d, HTTP %d, %zu bytes", shown, (int) st,
              (int) response.status, response.body_len);
   if (st != WF_OK && st != WF_ERR_HTTP) {
      wf_response_free(&response);
      return st;
   }
   if (st == WF_ERR_HTTP || response.status != 206) {
      wf_response_free(&response);
      return WF_ERR_HTTP;
   }
   if (!response.body || !lumen_range_body_ok(length, response.body_len)) {
      wf_response_free(&response);
      return WF_ERR_VALIDATION;
   }
   unsigned char *copy = malloc(response.body_len);
   if (!copy) {
      wf_response_free(&response);
      return WF_ERR_ALLOC;
   }
   memcpy(copy, response.body, response.body_len);
   *out_body = copy;
   *out_len = response.body_len;
   wf_response_free(&response);
   return WF_OK;
}

wf_status
lumen_api_fetch_range(lumen_api *api, const char *url, uint64_t start, uint64_t length,
                      unsigned char **out_body, size_t *out_len)
{
   return fetch_range(api, url, start, length, out_body, out_len, NULL);
}

wf_status
lumen_api_fetch_range_status(lumen_api *api, const char *url, uint64_t start,
                             uint64_t length, unsigned char **out_body,
                             size_t *out_len, int *out_status)
{
   return fetch_range(api, url, start, length, out_body, out_len, out_status);
}

wf_status
lumen_api_get_playlist_status(lumen_api *api, bool live, const char *key, const char *track,
                              const char *sid, char **out_body, size_t *out_len,
                              int *out_status)
{
   char *body = NULL;
   size_t len = 0;
   wf_xrpc_param params[3];
   size_t count = 0;
   params[count++] = (wf_xrpc_param) {live ? "streamer" : "uri", key};
   if (track && track[0]) {
      params[count++] = (wf_xrpc_param) {"track", track};
   }
   if (sid && sid[0]) {
      params[count++] = (wf_xrpc_param) {"sid", sid};
   }

   const char *LUMEN_UNUSED session_note = sid && sid[0] ? "present" : "absent";
   LUMEN_LOGD("playlist request: live=%d track=%s session %s", live ? 1 : 0,
              track && track[0] ? track : "(none)", session_note);
   wf_status st = fetch_json(api,
                             live ? "place.stream.playback.getLivePlaylist"
                                  : "place.stream.playback.getVideoPlaylist",
                             params, count, &body, &len, out_status);
   if (st != WF_OK) {
      return st;
   }
   if (len > PLAYLIST_MAX_BYTES) {
      LUMEN_LOGW("playlist of %zu bytes exceeds the %u byte limit", len,
                 (unsigned) PLAYLIST_MAX_BYTES);
      free(body);
      return WF_ERR_VALIDATION;
   }
   LUMEN_LOGD("playlist body: %zu bytes", len);
   *out_body = body;
   *out_len = len;
   return WF_OK;
}

wf_status
lumen_api_get_playlist(lumen_api *api, bool live, const char *key, const char *track,
                       const char *sid, char **out_body, size_t *out_len)
{
   return lumen_api_get_playlist_status(api, live, key, track, sid, out_body, out_len,
                                        NULL);
}
