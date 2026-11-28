/* Host-only unit tests. Every JSON/HLS blob below is a synthetic fixture and
 * is explicitly not live Stream.place content or a captured signed URL. */

#include "api/models.h"
#include "api/parse.h"
#include "playback/hls.h"
#include "storage/settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;
static int checks;

#define CHECK(condition)                                                       \
   do {                                                                        \
      checks++;                                                                \
      if (!(condition)) {                                                      \
         fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);  \
         failures++;                                                           \
      }                                                                        \
   } while (0)

#define CHECK_STR(actual, expected)                                            \
   do {                                                                        \
      checks++;                                                                \
      if (strcmp((actual), (expected)) != 0) {                                 \
         fprintf(stderr, "FAIL %s:%d: '%s' != '%s'\n", __FILE__, __LINE__,     \
                 (actual), (expected));                                       \
         failures++;                                                           \
      }                                                                        \
   } while (0)

static void
test_live_parser(void)
{
   /* Fixture, not live data. */
   const char *json =
       "{\"streams\":[{"
       "\"uri\":\"at://did:plc:alice/place.stream.live/abc\","
       "\"cid\":\"bafy-live\",\"indexedAt\":\"2026-11-28T10:00:00Z\","
       "\"author\":{\"did\":\"did:plc:alice\",\"handle\":\"alice.test\","
       "\"displayName\":\"Alice\",\"avatar\":\"https://cdn.invalid/a.png\"},"
       "\"record\":{\"title\":\"Morning stream\",\"createdAt\":\"2026-11-28T09:59:00Z\","
       "\"thumb\":{\"ref\":{\"$link\":\"bafy-thumb\"}}},"
       "\"viewerCount\":{\"count\":17}}]}";

   lumen_stream_list list;
   CHECK(lumen_parse_live_users(json, strlen(json), &list));
   CHECK(list.count == 1);
   CHECK_STR(list.items[0].creator_handle, "alice.test");
   CHECK_STR(list.items[0].title, "Morning stream");
   CHECK_STR(list.items[0].thumbnail, "https://cdn.stream.place/thumb/bafy-thumb");
   CHECK(list.items[0].viewer_count == 17);
   CHECK(list.items[0].live);
}

static void
test_video_parser(void)
{
   /* Fixture, not live data. */
   const char *json =
       "{\"cursor\":\"next-page\",\"videos\":[{"
       "\"uri\":\"at://did:plc:bob/place.stream.video/xyz\",\"cid\":\"bafy-video\","
       "\"author\":{\"did\":\"did:plc:bob\",\"handle\":\"bob.test\"},"
       "\"record\":{\"title\":\"A recording\",\"createdAt\":\"2026-11-27T20:00:00Z\","
       "\"durationMs\":372000,\"thumb\":{\"cid\":\"bafy-cid-thumb\"}},"
       "\"viewCounts\":{\"count\":42}}]}";

   lumen_video_list list;
   CHECK(lumen_parse_videos(json, strlen(json), &list));
   CHECK(list.count == 1);
   CHECK_STR(list.cursor, "next-page");
   CHECK_STR(list.items[0].creator_handle, "bob.test");
   CHECK_STR(list.items[0].title, "A recording");
   CHECK(list.items[0].duration_ms == 372000);
   CHECK(list.items[0].views == 42);
   CHECK_STR(list.items[0].thumbnail, "https://cdn.stream.place/thumb/bafy-cid-thumb");
}

static void
test_actor_parser(void)
{
   /* Fixture, not live data. */
   const char *json = "{\"actors\":[{\"did\":\"did:plc:carol\",\"handle\":\"carol.test\"}]}";
   lumen_creator_list list;
   CHECK(lumen_parse_actors(json, strlen(json), &list));
   CHECK(list.count == 1);
   CHECK_STR(list.items[0].handle, "carol.test");
   CHECK_STR(list.items[0].display_name, "@carol.test");

   CHECK(!lumen_parse_actors("{not json", 9, &list));
   CHECK(list.count == 0);
}

static void
test_video_detail_parser(void)
{
   /* Fixture, not live data. */
   const char *json =
       "{\"record\":{\"title\":\"Detail view\",\"createdAt\":\"2026-11-26T00:00:00Z\","
       "\"durationMs\":90000,\"thumb\":{\"ref\":{\"$link\":\"bafy-detail\"}}}}";
   lumen_video_detail detail;
   CHECK(lumen_parse_video_detail(json, strlen(json), &detail));
   CHECK_STR(detail.title, "Detail view");
   CHECK(detail.duration_ms == 90000);
   CHECK_STR(detail.thumbnail, "https://cdn.stream.place/thumb/bafy-detail");
}

static void
test_master_playlist(void)
{
   /* Fixture, not live data. All hosts are example.invalid. */
   const char *body =
       "#EXTM3U\n"
       "#EXT-X-VERSION:7\n"
       "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"aud\",NAME=\"Opus\",DEFAULT=NO,"
       "AUTOSELECT=YES,CODECS=\"opus\",URI=\"audio/2.m3u8?sid=s1&track=2\"\n"
       "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"aud\",NAME=\"AAC\",DEFAULT=YES,"
       "AUTOSELECT=YES,CODECS=\"mp4a.40.2\",URI=\"audio/3.m3u8?sid=s1&track=3\"\n"
       "#EXT-X-STREAM-INF:BANDWIDTH=6000000,RESOLUTION=1920x1080,"
       "CODECS=\"avc1.640028,mp4a.40.2\",AUDIO=\"aud\"\n"
       "video/high.m3u8?sid=s1&track=1\n"
       "#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,"
       "CODECS=\"avc1.64001f,mp4a.40.2\",AUDIO=\"aud\"\n"
       "video/medium.m3u8?sid=s1&track=1\n"
       "#EXT-X-STREAM-INF:BANDWIDTH=900000,RESOLUTION=640x360,"
       "CODECS=\"hvc1.1.6.L93.B0\",AUDIO=\"aud\"\n"
       "video/hevc.m3u8?sid=s1&track=4\n";
   const char *base = "https://example.invalid/xrpc/getLivePlaylist?streamer=test";
   lumen_hls_playlist playlist;

   CHECK(lumen_hls_parse(body, strlen(body), base, &playlist));
   CHECK(playlist.is_master);
   CHECK(playlist.version == 7);
   CHECK_STR(playlist.sid, "s1");
   CHECK(playlist.audio_count == 2);
   CHECK(playlist.variant_count == 3);
   CHECK_STR(playlist.audio[0].codecs, "opus");
   CHECK(playlist.audio[0].track == 2);
   CHECK(!playlist.audio[0].is_default);
   CHECK(playlist.audio[1].is_default);
   CHECK_STR(playlist.audio[1].url,
             "https://example.invalid/xrpc/audio/3.m3u8?sid=s1&track=3");

   char track[16];
   CHECK(lumen_hls_select_audio(&playlist, "mp4a", track, sizeof(track)));
   CHECK_STR(track, "3");
   CHECK(lumen_hls_select_audio(&playlist, "opus", track, sizeof(track)));
   CHECK_STR(track, "2");
   CHECK(!lumen_hls_select_audio(&playlist, "ec-3", track, sizeof(track)));

   const lumen_hls_variant *variant = lumen_hls_select_variant(&playlist, 1280);
   CHECK(variant != NULL);
   CHECK(variant && variant->width == 1280);
   CHECK(variant && variant->track == 1);
   CHECK(variant && strstr(variant->url, "medium.m3u8") != NULL);
   variant = lumen_hls_select_variant(&playlist, 480);
   CHECK(variant != NULL);
   CHECK(variant && variant->width == 1280);
   CHECK(variant && variant->track == 1);
   CHECK(variant && strstr(variant->url, "hevc") == NULL);
}

static void
test_media_playlist(void)
{
   /* Fixture, not live data. */
   const char *body =
       "#EXTM3U\n"
       "#EXT-X-VERSION:6\n"
       "#EXT-X-TARGETDURATION:4\n"
       "#EXT-X-MEDIA-SEQUENCE:10\n"
       "#EXT-X-MAP:URI=\"init.m4s?sid=s2\",BYTERANGE=\"900@0\"\n"
       "#EXTINF:3.5,\n"
       "seg10.m4s?sid=s2\n"
       "#EXT-X-BYTERANGE:1234@900\n"
       "#EXTINF:4.0,title\n"
       "blob?did=test&cid=test&sid=s2\n"
       "#EXT-X-BYTERANGE:512\n"
       "#EXTINF:1.0,part2\n"
       "blob?did=test&cid=test&sid=s2&part=2\n";
   const char *base = "https://example.invalid/xrpc/getVideoPlaylist?uri=test";
   lumen_hls_playlist playlist;

   CHECK(lumen_hls_parse(body, strlen(body), base, &playlist));
   CHECK(!playlist.is_master);
   CHECK(playlist.version == 6);
   CHECK(playlist.target_duration == 4.0);
   CHECK(playlist.media_sequence == 10);
   CHECK_STR(playlist.sid, "s2");
   CHECK(playlist.has_map);
   CHECK(playlist.map_has_byterange);
   CHECK(playlist.map_byte_start == 0);
   CHECK(playlist.map_byte_length == 900);
   CHECK_STR(playlist.map_url, "https://example.invalid/xrpc/init.m4s?sid=s2");
   CHECK(playlist.segment_count == 3);
   CHECK(playlist.segments[0].duration == 3.5);
   CHECK(!playlist.segments[0].has_byterange);
   CHECK(playlist.segments[1].has_byterange);
   CHECK(playlist.segments[1].has_byte_offset);
   CHECK(playlist.segments[1].byte_start == 900);
   CHECK(playlist.segments[1].byte_length == 1234);
   CHECK(strstr(playlist.segments[1].url, "blob?did=test") != NULL);
   CHECK(playlist.segments[2].has_byterange);
   CHECK(!playlist.segments[2].has_byte_offset);
   CHECK(playlist.segments[2].byte_start == 2134);
   CHECK(playlist.segments[2].byte_length == 512);
}

static void
test_settings(void)
{
   char path[] = "/tmp/lumen-settings-test-XXXXXX";
   int fd = mkstemp(path);
   CHECK(fd >= 0);
   if (fd < 0) {
      return;
   }
   close(fd);

   lumen_settings saved;
   lumen_settings_defaults(&saved);
   saved.quality = LUMEN_QUALITY_720P;
   saved.volume = 42;
   saved.timeout_ms = 45000;
   saved.load_thumbnails = false;
   CHECK(lumen_settings_save(path, &saved));

   lumen_settings loaded;
   CHECK(lumen_settings_load(path, &loaded));
   CHECK(loaded.quality == LUMEN_QUALITY_720P);
   CHECK(loaded.volume == 42);
   CHECK(loaded.timeout_ms == 45000);
   CHECK(!loaded.load_thumbnails);
   CHECK_STR(loaded.api_base, "https://stream.place");

   FILE *f = fopen(path, "w");
   CHECK(f != NULL);
   if (f) {
      fputs("version=99\nvolume=7\n", f);
      fclose(f);
   }
   CHECK(!lumen_settings_load(path, &loaded));
   CHECK(loaded.volume == 80);
   CHECK(remove(path) == 0);
}

static void
test_bad_playlists(void)
{
   lumen_hls_playlist playlist;
   const char *no_header = "#EXT-X-VERSION:7\nsegment.m4s\n";
   const char *header = "#EXTM3U\n#EXT-X-MAP:URI=\"init.m4s\"\n";
   const char *relative = "#EXTM3U\n#EXT-X-MAP:URI=\"init.m4s\"\n";
   const char *bad_range =
       "#EXTM3U\n#EXT-X-MAP:URI=\"init.m4s\",BYTERANGE=\"900abc@0\"\n";
   char overlong[1200];
   int prefix = snprintf(overlong, sizeof(overlong), "#EXTM3U\n");
   memset(overlong + prefix, 'x', 1100);
   overlong[prefix + 1100] = '\0';

   CHECK(!lumen_hls_parse(no_header, strlen(no_header), "https://example.invalid/a",
                          &playlist));
   CHECK(!lumen_hls_parse(header, strlen(header), "http://example.invalid/a", &playlist));
   CHECK(!lumen_hls_parse(relative, strlen(relative), "relative-base", &playlist));
   CHECK(!lumen_hls_parse(header, strlen(header), "https://example.invalid/a", NULL));
   CHECK(!lumen_hls_parse(bad_range, strlen(bad_range), "https://example.invalid/a",
                          &playlist));
   CHECK(!lumen_hls_parse(overlong, strlen(overlong), "https://example.invalid/a",
                          &playlist));
}

/* Synthetic paging fixtures only: no live Stream.place data is used here. */
static void
test_video_paging(void)
{
   static lumen_video_list dst;
   static lumen_video_list page;

   /* The first page must leave room for at least one more page. */
   CHECK(LUMEN_VIDEO_PAGE_SIZE < LUMEN_MAX_VIDEOS);

   lumen_video_list_clear(&dst);
   snprintf(dst.cursor, sizeof(dst.cursor), "%s", "synthetic-cursor-0");
   dst.count = LUMEN_MAX_VIDEOS - 2;

   lumen_video_list_clear(&page);
   page.count = 3;
   snprintf(page.cursor, sizeof(page.cursor), "%s", "synthetic-cursor-1");

   /* A page larger than the remaining room is cut at LUMEN_MAX_VIDEOS. */
   CHECK(lumen_video_list_append(&dst, &page) == 2);
   CHECK(dst.count == LUMEN_MAX_VIDEOS);
   CHECK_STR(dst.cursor, "synthetic-cursor-1");

   /* With the list full, nothing is appended and paging stops. */
   CHECK(lumen_video_list_append(&dst, &page) == 0);
   CHECK(dst.count == LUMEN_MAX_VIDEOS);
   CHECK(dst.cursor[0] == '\0');

   /* An empty page ends paging instead of re-requesting the same cursor. */
   lumen_video_list_clear(&dst);
   snprintf(dst.cursor, sizeof(dst.cursor), "%s", "synthetic-cursor-0");
   lumen_video_list_clear(&page);
   snprintf(page.cursor, sizeof(page.cursor), "%s", "synthetic-cursor-2");
   CHECK(lumen_video_list_append(&dst, &page) == 0);
   CHECK(dst.cursor[0] == '\0');
   CHECK(lumen_video_list_append(NULL, &page) == 0);
   CHECK(lumen_video_list_append(&dst, NULL) == 0);
}

int
main(void)
{
   test_live_parser();
   test_video_parser();
   test_actor_parser();
   test_video_detail_parser();
   test_master_playlist();
   test_media_playlist();
   test_bad_playlists();
   test_settings();
   test_video_paging();

   printf("lumen tests: %d checks, %d failures\n", checks, failures);
   return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
