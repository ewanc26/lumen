/* Host-only unit tests. Every JSON/HLS blob below is a synthetic fixture and
 * is explicitly not live Stream.place content or a captured signed URL. */

/* mkdtemp() and mkstemp() under -std=c11 on Linux. */
#define _DEFAULT_SOURCE

#include "api/models.h"
#include "api/number_limits.h"
#include "api/parse.h"
#include "api/range_limits.h"
#include "app/list_view.h"
#include "app/refresh.h"
#include "app/request_match.h"
#include "api/urls.h"
#include "input/controller_state.h"
#include "input/input_state.h"
#include "net/image_fit.h"
#include "net/image_limits.h"
#include "net/image_retry.h"
#include "net/body_share.h"
#include "net/image_slots.h"
#include "playback/hls.h"
#include "playback/media_key.h"
#include "playback/nv12.h"
#include "playback/retry.h"
#include "playback/token_refresh.h"
#include "storage/settings.h"
#include "util/log_limits.h"
#include "util/rng_stream.h"
#include "util/seed_store.h"
#include "util/redact.h"
#include "ui/duration.h"
#include "ui/layout.h"
#include "ui/text_cache_policy.h"

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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

/* A whole start with a stand-in for the DRBG: record the seed it was keyed
 * with, and derive a different next one. */
typedef struct {
   unsigned char boot[LUMEN_SEED_SIZE];
   unsigned char next[LUMEN_SEED_SIZE];
} seed_run;

static bool
fake_next_seed(void *ctx, const unsigned char boot[LUMEN_SEED_SIZE],
               unsigned char next[LUMEN_SEED_SIZE])
{
   seed_run *run = ctx;
   for (size_t i = 0; i < LUMEN_SEED_SIZE; i++) {
      run->boot[i] = boot[i];
      next[i] = run->next[i] = (unsigned char) (boot[i] * 5 + i + 1);
   }
   return true;
}

/* The Wii U's SD card will not rename over a file that is already there. */
static int
sd_rename(const char *from, const char *to)
{
   return access(to, F_OK) == 0 ? -1 : rename(from, to);
}

static int
failing_rename(const char *from, const char *to)
{
   (void) from;
   (void) to;
   return -1;
}

static int
failing_sync(int fd)
{
   (void) fd;
   errno = EIO;
   return -1;
}

static int
unsupported_sync(int fd)
{
   (void) fd;
   errno = ENOSYS;
   return -1;
}

static const lumen_seed_card sd_card = {sd_rename, fsync};
static const lumen_seed_card stuck_card = {failing_rename, fsync};
static const lumen_seed_card bad_card = {sd_rename, failing_sync};
static const lumen_seed_card no_sync_card = {sd_rename, unsupported_sync};

static void
put_seed(const char *path, int byte, size_t len)
{
   FILE *f = fopen(path, "wb");
   for (size_t i = 0; f && i < len; i++) {
      fputc(byte, f);
   }
   if (f) {
      fclose(f);
   }
}

static bool
file_is(const char *path, const unsigned char *want)
{
   unsigned char got[LUMEN_SEED_SIZE + 1];
   FILE *f = fopen(path, "rb");
   size_t n = f ? fread(got, 1, sizeof(got), f) : 0;
   if (f) {
      fclose(f);
   }
   return n == LUMEN_SEED_SIZE && memcmp(got, want, n) == 0;
}

static void
test_seed_store(void)
{
   char dir[] = "/tmp/lumen-seed-XXXXXX";
   char bin[64], state[64], tmp[80];
   unsigned char shipped[LUMEN_SEED_SIZE];
   seed_run first, run;

   if (!mkdtemp(dir)) {
      CHECK(false);
      return;
   }
   snprintf(bin, sizeof(bin), "%s/entropy.bin", dir);
   snprintf(state, sizeof(state), "%s/entropy.state", dir);
   snprintf(tmp, sizeof(tmp), "%s.tmp", state);
   memset(shipped, 'a', sizeof(shipped));

#define BOOT(time, tick, card, out)                                      \
   lumen_seed_boot(bin, state, (time), (tick), &(card), fake_next_seed, out)

   /* An install with only the shipped seed starts from it and leaves it. */
   put_seed(bin, 'a', LUMEN_SEED_SIZE);
   CHECK(BOOT(1000, 7, sd_card, &first));
   CHECK(file_is(bin, shipped));
   CHECK(file_is(state, first.next));

   /* The card's rename refuses an existing file; the state still moves on. */
   CHECK(BOOT(2000, 7, sd_card, &run));
   CHECK(file_is(state, run.next));
   CHECK(memcmp(run.next, first.next, sizeof(run.next)) != 0);
   CHECK(access(tmp, F_OK) != 0);

   /* Copying the shipped seed back does not take the state back. */
   seed_run before = run;
   put_seed(bin, 'a', LUMEN_SEED_SIZE);
   CHECK(BOOT(0, 0, sd_card, &run));
   CHECK(memcmp(run.boot, before.next, sizeof(run.boot)) == 0);
   CHECK(file_is(state, run.next));
   CHECK(memcmp(run.next, before.next, sizeof(run.next)) != 0);

   /* A wiped card with the same seed copied back still differs, by either
    * clock alone. */
   remove(state);
   CHECK(BOOT(1001, 7, sd_card, &run));
   CHECK(memcmp(run.boot, first.boot, sizeof(run.boot)) != 0);
   remove(state);
   CHECK(BOOT(1000, 8, sd_card, &run));
   CHECK(memcmp(run.boot, first.boot, sizeof(run.boot)) != 0);

   /* A damaged state is refused, not replaced by the shipped seed. */
   put_seed(state, 'x', LUMEN_SEED_SIZE - 1);
   memset(&run, 0, sizeof(run));
   CHECK(!BOOT(4000, 7, sd_card, &run));
   CHECK(run.boot[0] == 0 && run.boot[63] == 0);
   CHECK(chmod(state, 0) == 0);
   if (access(state, R_OK) != 0) { /* root can read it anyway */
      CHECK(!BOOT(4000, 7, sd_card, &run));
   }
   chmod(state, 0600);

   /* A seed that cannot be stored means no start. */
   remove(state);
   CHECK(!BOOT(5000, 7, stuck_card, &run));
   /* The unstored next seed is left behind, and the following start uses it. */
   seed_run stranded = run;
   put_seed(bin, 'a', LUMEN_SEED_SIZE);
   CHECK(BOOT(0, 0, sd_card, &run));
   CHECK(memcmp(run.boot, stranded.next, sizeof(run.boot)) == 0);
   CHECK(file_is(state, run.next));

   /* The same when a state was there: the next seed is all that is left, and
    * the shipped one is not returned to. */
   CHECK(!BOOT(0, 0, stuck_card, &run));
   stranded = run;
   CHECK(access(state, F_OK) != 0 && file_is(tmp, stranded.next));
   CHECK(BOOT(0, 0, sd_card, &run));
   CHECK(memcmp(run.boot, stranded.next, sizeof(run.boot)) == 0);

   /* A seed the card failed to flush is not saved, and the state stays. A
    * platform with no flush at all is not a failure. */
   before = run;
   CHECK(!BOOT(0, 0, bad_card, &run));
   CHECK(file_is(state, before.next));
   CHECK(access(tmp, F_OK) != 0);
   CHECK(BOOT(0, 0, no_sync_card, &run));
   CHECK(file_is(state, run.next));

   /* A short temporary file and no state may be all that is left of a later
    * save, so the shipped seed is not returned to. */
   remove(state);
   put_seed(tmp, 'x', 3);
   CHECK(!BOOT(0, 0, sd_card, &run));
   CHECK(access(state, F_OK) != 0);
   remove(tmp);

   /* No seed at all. */
   remove(state);
   remove(bin);
   CHECK(!BOOT(1, 1, sd_card, &run));
#undef BOOT

   remove(tmp);
   remove(state);
   rmdir(dir);
}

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
   CHECK_STR(list.items[0].thumbnail, ""); /* filled by the live snapshot route */
   CHECK(list.items[0].viewer_count == 17);
   CHECK(list.items[0].live);
}

/* Synthetic bounded-page fixture, not live data. Upstream's documented live
 * default and official web hook both use 50; there is no response cursor. */
static void
test_live_page_cap(void)
{
   char json[16384];
   size_t used = 0;
   used += (size_t) snprintf(json + used, sizeof(json) - used, "{\"streams\":[");
   for (size_t i = 0; i < LUMEN_MAX_STREAMS + 1; i++) {
      if (i) {
         used += (size_t) snprintf(json + used, sizeof(json) - used, ",");
      }
      used += (size_t) snprintf(json + used, sizeof(json) - used,
                               "{\"uri\":\"at://did:plc:u%zu/place.stream.live/x\","
                               "\"author\":{\"did\":\"did:plc:u%zu\"},"
                               "\"record\":{\"title\":\"t\"},"
                               "\"viewerCount\":{\"count\":1}}", i, i);
   }
   used += (size_t) snprintf(json + used, sizeof(json) - used, "]}");
   CHECK(used < sizeof(json));

   lumen_stream_list list;
   CHECK(lumen_parse_live_users(json, used, &list));
   CHECK(LUMEN_MAX_STREAMS == 50);
   CHECK(list.count == LUMEN_MAX_STREAMS);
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
   CHECK_STR(list.items[0].thumbnail,
             "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:bob/"
             "bafy-cid-thumb@jpeg");
}

/* Pure media-key validation; no player or network is involved. */
static void
test_media_key(void)
{
    CHECK(!lumen_media_key_usable(NULL));
    CHECK(!lumen_media_key_usable(""));
    CHECK(!lumen_media_key_usable("   \t\r\n"));
    CHECK(lumen_media_key_usable("did:plc:alice"));
    CHECK(lumen_media_key_usable(" at://did:plc:bob/place.stream.video/xyz "));
}

/* Pure byte-range validation; no HTTP request is involved. */
static void
test_range_limits(void)
{
    const size_t cap = 2u * 1024u * 1024u;
    CHECK(lumen_range_request_ok(0, 1, cap));
    CHECK(lumen_range_request_ok(1024, 4096, cap));
    CHECK(!lumen_range_request_ok(0, 0, cap));
    CHECK(!lumen_range_request_ok(0, (uint64_t) cap + 1, cap));
    CHECK(!lumen_range_request_ok(0, 1, 0));
    CHECK(lumen_range_request_ok(UINT64_MAX - 1, 1, cap));
    CHECK(!lumen_range_request_ok(UINT64_MAX, 2, cap));

    CHECK(lumen_range_body_ok(1024, 1024));
    CHECK(!lumen_range_body_ok(1024, 0));
    CHECK(!lumen_range_body_ok(1024, 1023));
    CHECK(!lumen_range_body_ok(1024, 1025));
    CHECK(!lumen_range_body_ok(UINT64_MAX, 0));
}

/* Synthetic numeric fixtures; no live response is involved. */
static void
test_number_limits(void)
{
    CHECK(lumen_json_u64_capped(0.0, LUMEN_JSON_COUNT_MAX) == 0);
    CHECK(lumen_json_u64_capped(-1.0, LUMEN_JSON_COUNT_MAX) == 0);
    CHECK(lumen_json_u64_capped(1.5, LUMEN_JSON_COUNT_MAX) == 0);
    CHECK(lumen_json_u64_capped(1e30, LUMEN_JSON_COUNT_MAX) == 0);
    CHECK(lumen_json_u64_capped(INFINITY, LUMEN_JSON_COUNT_MAX) == 0);
    CHECK(lumen_json_u64_capped(NAN, LUMEN_JSON_COUNT_MAX) == 0);
    CHECK(lumen_json_u64_capped(2147483648.0, LUMEN_JSON_COUNT_MAX) == 0);
    CHECK(lumen_json_u64_capped(INT_MAX, LUMEN_JSON_COUNT_MAX) == INT_MAX);
    CHECK(lumen_json_u64_capped(372000.0, LUMEN_JSON_DURATION_MS_MAX) == 372000);
    CHECK(lumen_json_u64_capped(1e30, LUMEN_JSON_DURATION_MS_MAX) == 0);
    CHECK(lumen_json_u64_capped(1.0, 0) == 0);

    const char *live =
        "{\"streams\":[{\"author\":{\"did\":\"did:plc:a\"},\"viewerCount\":{\"count\":1e30}},"
        "{\"author\":{\"did\":\"did:plc:a\"},\"viewerCount\":{\"count\":2147483647}}]}";
    lumen_stream_list streams;
    CHECK(lumen_parse_live_users(live, strlen(live), &streams));
    CHECK(streams.count == 2);
    CHECK(streams.items[0].viewer_count == 0);
    CHECK(streams.items[1].viewer_count == INT_MAX);

    const char *videos =
        "{\"videos\":[{\"cid\":\"c\",\"record\":{\"durationMs\":1e30},"
        "\"viewCounts\":{\"count\":-4}}]}";
    lumen_video_list list;
    CHECK(lumen_parse_videos(videos, strlen(videos), &list));
    CHECK(list.count == 1);
    CHECK(list.items[0].duration_ms == 0);
    CHECK(list.items[0].views == 0);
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

/* Synthetic empty-result fixtures; these mirror documented response shapes but
 * are not live captures. */
static void
test_empty_results(void)
{
    lumen_stream_list streams;
    lumen_video_list videos;
    lumen_creator_list creators;

    CHECK(lumen_parse_live_users("{\"streams\":[]}", 14, &streams));
    CHECK(streams.count == 0);

    CHECK(lumen_parse_videos("{\"videos\":[]}", 13, &videos));
    CHECK(videos.count == 0);
    CHECK(videos.cursor[0] == '\0');

    CHECK(lumen_parse_actors("{\"actors\":[]}", 13, &creators));
    CHECK(creators.count == 0);

    /* Missing or wrongly typed arrays remain parse errors. */
    CHECK(!lumen_parse_live_users("{}", 2, &streams));
    CHECK(!lumen_parse_videos("{\"videos\":{}}", 13, &videos));
    CHECK(!lumen_parse_actors("{\"actors\":null}", 15, &creators));
}

/* Fixture, not live data. A title longer than its buffer is cut between
 * characters: after one ASCII byte, 127 two-byte "é" are the most that fit. */
static void
test_long_title_keeps_whole_characters(void)
{
    char title[1 + 2 * 200 + 1] = "a";
    for (size_t i = 0; i < 200; i++) {
        memcpy(title + 1 + 2 * i, "\xc3\xa9", 2);
    }
    title[sizeof(title) - 1] = '\0';
    char json[600];
    snprintf(json, sizeof(json), "{\"videos\":[{\"cid\":\"c\",\"record\":{\"title\":\"%s\"}}]}",
             title);
    static lumen_video_list videos;
    CHECK(lumen_parse_videos(json, strlen(json), &videos));
    CHECK(strlen(videos.items[0].title) == 255);
    CHECK(memcmp(videos.items[0].title, title, 255) == 0);

    /* One byte earlier, the limit falls inside a character. */
    snprintf(json, sizeof(json), "{\"videos\":[{\"cid\":\"c\",\"record\":{\"title\":\"%s\"}}]}",
             title + 1);
    CHECK(lumen_parse_videos(json, strlen(json), &videos));
    CHECK(strlen(videos.items[0].title) == 254);
}

static void
test_video_detail_parser(void)
{
   /* Fixture, not live data. */
   const char *json =
       "{\"author\":{\"did\":\"did:plc:alice\"},"
       "\"record\":{\"title\":\"Detail view\",\"createdAt\":\"2026-11-26T00:00:00Z\","
       "\"durationMs\":90000,\"thumb\":{\"ref\":{\"$link\":\"bafy-detail\"}}}}";
   lumen_video_detail detail;
   CHECK(lumen_parse_video_detail(json, strlen(json), &detail));
   CHECK_STR(detail.title, "Detail view");
   CHECK(detail.duration_ms == 90000);
   CHECK_STR(detail.thumbnail,
             "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:alice/"
             "bafy-detail@jpeg");
}

/* Fixtures shaped like place.stream.media.getVideo#videoView; not live data. */
static void
test_video_detail_view_fields(void)
{
    lumen_video_detail detail;
    const char *full =
        "{\"uri\":\"at://did:plc:alice/place.stream.video/3abc\","
        "\"cid\":\"bafy-record\","
        "\"author\":{\"did\":\"did:plc:alice\",\"handle\":\"alice.example\"},"
        "\"record\":{\"title\":\"Detail\",\"description\":\"About it\"},"
        "\"likeCount\":7,"
        "\"viewCounts\":{\"count\":42,\"bytes\":1,\"durationMs\":2,\"reporters\":3},"
        "\"tracks\":[{\"trackId\":\"1\"}]}";
    CHECK(lumen_parse_video_detail(full, strlen(full), &detail));
    CHECK_STR(detail.uri, "at://did:plc:alice/place.stream.video/3abc");
    CHECK_STR(detail.cid, "bafy-record");
    CHECK_STR(detail.creator_handle, "alice.example");
    CHECK_STR(detail.description, "About it");
    CHECK(detail.views == 42);
    CHECK(detail.likes == 7);

    /* Missing fields stay empty, and a reused struct keeps nothing. */
    const char *bare = "{\"record\":{\"title\":\"Detail\"}}";
    CHECK(lumen_parse_video_detail(bare, strlen(bare), &detail));
    CHECK_STR(detail.uri, "");
    CHECK_STR(detail.cid, "");
    CHECK_STR(detail.creator_handle, "");
    CHECK_STR(detail.description, "");
    CHECK(detail.views == 0);
    CHECK(detail.likes == 0);

    const char *wrong_types =
        "{\"uri\":1,\"cid\":[],\"author\":\"alice\","
        "\"record\":{\"title\":\"Detail\",\"description\":{}},"
        "\"likeCount\":\"7\",\"viewCounts\":42}";
    CHECK(lumen_parse_video_detail(wrong_types, strlen(wrong_types), &detail));
    CHECK_STR(detail.uri, "");
    CHECK_STR(detail.cid, "");
    CHECK_STR(detail.creator_handle, "");
    CHECK_STR(detail.description, "");
    CHECK(detail.views == 0);
    CHECK(detail.likes == 0);

    const char *bad_counts[] = {"-1", "1.5", "2147483648", "1e999"};
    for (size_t i = 0; i < sizeof(bad_counts) / sizeof(bad_counts[0]); i++) {
        char json[160];
        snprintf(json, sizeof(json),
                 "{\"record\":{\"title\":\"D\"},\"likeCount\":%s,"
                 "\"viewCounts\":{\"count\":%s}}",
                 bad_counts[i], bad_counts[i]);
        CHECK(lumen_parse_video_detail(json, strlen(json), &detail));
        CHECK(detail.views == 0);
        CHECK(detail.likes == 0);
    }

    /* A cut identifier would name something else, so it is left empty. A long
     * description is cut between characters: "é" is two bytes, and 255 of them
     * are the most that fit in 511. */
    char long_id[LUMEN_URL_MAX + 1];
    memset(long_id, 'a', LUMEN_URL_MAX);
    long_id[LUMEN_URL_MAX] = '\0';
    char accents[2 * 300 + 1];
    for (size_t i = 0; i < 300; i++) {
        memcpy(accents + 2 * i, "\xc3\xa9", 2);
    }
    accents[2 * 300] = '\0';
    static char oversized[4096];
    snprintf(oversized, sizeof(oversized),
             "{\"uri\":\"%s\",\"cid\":\"%s\",\"author\":{\"handle\":\"%s\"},"
             "\"record\":{\"title\":\"D\",\"description\":\"%s\"}}",
             long_id, long_id, long_id, accents);
    CHECK(lumen_parse_video_detail(oversized, strlen(oversized), &detail));
    CHECK_STR(detail.uri, "");
    CHECK_STR(detail.cid, "");
    CHECK_STR(detail.creator_handle, "");
    CHECK(strlen(detail.description) == 510);
    CHECK(memcmp(detail.description, accents, 510) == 0);
}

/* Fixtures, not live data. A handle can be 253 characters long. */
static void
test_longest_handle_is_kept(void)
{
    char handle[254];
    memset(handle, 'a', 253);
    handle[63] = handle[127] = handle[191] = '.';
    handle[253] = '\0';
    char json[900];

    static lumen_video_detail detail;
    snprintf(json, sizeof(json),
             "{\"author\":{\"handle\":\"%s\"},\"record\":{\"title\":\"D\"}}", handle);
    CHECK(lumen_parse_video_detail(json, strlen(json), &detail));
    CHECK_STR(detail.creator_handle, handle);

    static lumen_video_list videos;
    snprintf(json, sizeof(json), "{\"videos\":[{\"cid\":\"c\",\"author\":{\"handle\":\"%s\"}}]}",
             handle);
    CHECK(lumen_parse_videos(json, strlen(json), &videos));
    CHECK_STR(videos.items[0].creator_handle, handle);

    static lumen_stream_list streams;
    snprintf(json, sizeof(json), "{\"streams\":[{\"author\":{\"did\":\"did:plc:a\",\"handle\":\"%s\"}}]}",
             handle);
    CHECK(lumen_parse_live_users(json, strlen(json), &streams));
    CHECK_STR(streams.items[0].creator_handle, handle);

    static lumen_creator_list creators;
    snprintf(json, sizeof(json), "{\"actors\":[{\"handle\":\"%s\"}]}", handle);
    CHECK(lumen_parse_actors(json, strlen(json), &creators));
    CHECK_STR(creators.items[0].handle, handle);
    CHECK(strlen(creators.items[0].display_name) == 254);
}

/* Fixtures, not live data. A cut identifier would name something else, so one
 * too long for its buffer is left empty in every parser. */
static void
test_overlong_identifiers_are_left_empty(void)
{
    char longer[LUMEN_URL_MAX + 1];
    memset(longer, 'a', LUMEN_URL_MAX);
    longer[LUMEN_URL_MAX] = '\0';
    static char json[4096];

    static lumen_video_list videos;
    snprintf(json, sizeof(json),
             "{\"cursor\":\"%s\",\"videos\":[{\"uri\":\"%s\",\"cid\":\"c\","
             "\"author\":{\"did\":\"%s\",\"handle\":\"%s\"},"
             "\"record\":{\"title\":\"T\",\"thumb\":{\"cid\":\"bafy\"}}},"
             "{\"uri\":\"at://u\",\"cid\":\"%s\"}]}",
             longer, longer, longer, longer, longer);
    CHECK(lumen_parse_videos(json, strlen(json), &videos));
    CHECK(videos.count == 2);
    CHECK_STR(videos.cursor, "");
    CHECK_STR(videos.items[0].uri, "");
    CHECK_STR(videos.items[1].cid, "");
    CHECK_STR(videos.items[0].creator_did, "");
    CHECK_STR(videos.items[0].creator_handle, "");
    CHECK_STR(videos.items[0].thumbnail, "");
    CHECK_STR(videos.items[0].title, "T");

    static lumen_stream_list streams;
    snprintf(json, sizeof(json),
             "{\"streams\":[{\"uri\":\"%s\",\"cid\":\"%s\","
             "\"author\":{\"did\":\"did:plc:a\",\"handle\":\"%s\"}}]}",
             longer, longer, longer);
    CHECK(lumen_parse_live_users(json, strlen(json), &streams));
    CHECK(streams.count == 1);
    CHECK_STR(streams.items[0].uri, "");
    CHECK_STR(streams.items[0].cid, "");
    CHECK_STR(streams.items[0].creator_handle, "");

    snprintf(json, sizeof(json), "{\"streams\":[{\"author\":{\"did\":\"%s\"}}]}",
             longer);
    CHECK(lumen_parse_live_users(json, strlen(json), &streams));
    CHECK(streams.count == 0);

    static lumen_creator_list creators;
    snprintf(json, sizeof(json), "{\"actors\":[{\"did\":\"%s\",\"handle\":\"%s\"}]}",
             longer, longer);
    CHECK(lumen_parse_actors(json, strlen(json), &creators));
    CHECK(creators.count == 0);

    /* The author's DID goes into the thumbnail URL. */
    static lumen_video_detail detail;
    snprintf(json, sizeof(json),
             "{\"author\":{\"did\":\"%s\"},"
             "\"record\":{\"title\":\"T\",\"thumb\":{\"cid\":\"bafy\"}}}",
             longer);
    CHECK(lumen_parse_video_detail(json, strlen(json), &detail));
    CHECK_STR(detail.creator_did, "");
    CHECK_STR(detail.thumbnail, "");
}

/* Fixtures, not live data. The buffer holds 511 bytes of description. */
static void
test_cut_description_is_marked(void)
{
    static lumen_video_detail detail;
    char description[LUMEN_URL_MAX + 1];
    char json[700];
    const size_t lengths[] = {LUMEN_URL_MAX - 1, LUMEN_URL_MAX, 3};
    const bool cut[] = {false, true, false};
    /* The same struct each time, so a mark left behind would show. */
    for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
        memset(description, 'a', lengths[i]);
        description[lengths[i]] = '\0';
        snprintf(json, sizeof(json),
                 "{\"record\":{\"title\":\"D\",\"description\":\"%s\"}}", description);
        CHECK(lumen_parse_video_detail(json, strlen(json), &detail));
        CHECK(detail.description_truncated == cut[i]);
        CHECK(strlen(detail.description) ==
              (cut[i] ? LUMEN_URL_MAX - 1 : lengths[i]));
    }

    const char *wrong_type = "{\"record\":{\"title\":\"D\",\"description\":5}}";
    CHECK(lumen_parse_video_detail(wrong_type, strlen(wrong_type), &detail));
    CHECK(!detail.description_truncated);
}

/* Fixtures, not live data. The longest identifier that fits is kept, and one
 * byte more is not. */
static void
test_identifier_size_limits(void)
{
    const size_t lengths[] = {LUMEN_ID_MAX - 1, LUMEN_ID_MAX,
                              LUMEN_HANDLE_MAX - 1, LUMEN_HANDLE_MAX};
    for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
        char value[LUMEN_HANDLE_MAX + 1];
        memset(value, 'a', lengths[i]);
        value[lengths[i]] = '\0';
        char json[900];
        snprintf(json, sizeof(json), "{\"actors\":[{\"did\":\"%s\",\"handle\":\"%s\"}]}",
                 value, value);
        static lumen_creator_list creators;
        CHECK(lumen_parse_actors(json, strlen(json), &creators));
        CHECK(strlen(creators.items[0].did) ==
              (lengths[i] < LUMEN_DID_MAX ? lengths[i] : 0));
        CHECK(strlen(creators.items[0].handle) ==
              (lengths[i] < LUMEN_HANDLE_MAX ? lengths[i] : 0));
    }
}

/* Fixtures, not live data. 261 bytes is the longest DID atproto supports, and
 * getVideoList's cursor is a record URI. */
static void
test_longest_did_and_cursor_are_kept(void)
{
    static char json[4096];
    for (size_t extra = 0; extra < 2; extra++) {
        char did[LUMEN_DID_MAX + 1] = "did:web:";
        const size_t did_len = LUMEN_DID_MAX - 1 + extra;
        memset(did + 8, 'a', did_len - 8);
        did[did_len] = '\0';
        const size_t kept = extra ? 0 : did_len;

        static lumen_video_list videos;
        static lumen_stream_list streams;
        static lumen_creator_list creators;
        static lumen_video_detail detail;
        snprintf(json, sizeof(json), "{\"videos\":[{\"cid\":\"c\",\"author\":{\"did\":\"%s\"}}]}",
                 did);
        CHECK(lumen_parse_videos(json, strlen(json), &videos));
        CHECK(strlen(videos.items[0].creator_did) == kept);
        snprintf(json, sizeof(json), "{\"streams\":[{\"author\":{\"did\":\"%s\"}}]}",
                 did);
        CHECK(lumen_parse_live_users(json, strlen(json), &streams));
        /* Without a DID there is no stream, so check the count too. */
        CHECK(streams.count == (kept ? 1u : 0u));
        CHECK(strlen(streams.items[0].creator_did) == kept);
        snprintf(json, sizeof(json), "{\"actors\":[{\"did\":\"%s\"}]}", did);
        CHECK(lumen_parse_actors(json, strlen(json), &creators));
        CHECK(strlen(creators.items[0].did) == kept);
        snprintf(json, sizeof(json),
                 "{\"author\":{\"did\":\"%s\"},\"record\":{\"title\":\"D\"}}", did);
        CHECK(lumen_parse_video_detail(json, strlen(json), &detail));
        CHECK(strlen(detail.creator_did) == kept);

        /* A list URI or cursor of 511 bytes is kept, and 512 is not. */
        char uri[LUMEN_URL_MAX + 1];
        const size_t uri_len = LUMEN_URL_MAX - 1 + extra;
        memset(uri, 'a', uri_len);
        uri[uri_len] = '\0';
        snprintf(json, sizeof(json),
                 "{\"cursor\":\"%s\",\"videos\":[{\"cid\":\"c\",\"uri\":\"%s\"}]}",
                 uri, uri);
        CHECK(lumen_parse_videos(json, strlen(json), &videos));
        CHECK(strlen(videos.cursor) == (extra ? 0 : uri_len));
        CHECK(strlen(videos.items[0].uri) == (extra ? 0 : uri_len));
    }

    /* The thumbnail and profile card addresses have room for that DID. */
    char did[LUMEN_DID_MAX] = "did:web:";
    memset(did + 8, 'a', LUMEN_DID_MAX - 9);
    did[LUMEN_DID_MAX - 1] = '\0';
    char url[LUMEN_URL_MAX];
    CHECK(lumen_video_thumbnail_url(did, "bafyreiabcdefghijklmnopqrstuvwxyz234567abcdefghijklmnopqrs",
                                    url, sizeof(url)));
    CHECK(lumen_live_thumbnail_url("https://example.invalid", did, 1, url,
                                   sizeof(url)));
    CHECK(lumen_api_profile_card_url("https://example.invalid", did, url,
                                     sizeof(url)));
}

/* Fixtures, not live data. */
static void
test_over_long_cursor_is_reported(void)
{
    char cursor[LUMEN_CURSOR_MAX + 1];
    memset(cursor, 'a', LUMEN_CURSOR_MAX);
    cursor[LUMEN_CURSOR_MAX] = '\0';
    static char json[1200];
    snprintf(json, sizeof(json),
             "{\"cursor\":\"%s\",\"videos\":[{\"cid\":\"c\"}]}", cursor);

    static lumen_video_list page;
    static lumen_video_list list;
    CHECK(lumen_parse_videos(json, strlen(json), &page));
    CHECK(page.cursor_rejected);
    CHECK(lumen_video_list_paging_failed(&page));

    /* It travels with the cursor when a further page is appended. */
    lumen_video_list_clear(&list);
    snprintf(list.cursor, sizeof(list.cursor), "%s", "synthetic-page-2");
    CHECK(lumen_video_list_append(&list, &page) == 1);
    CHECK(lumen_video_list_paging_failed(&list));

    /* A refresh of the first page leaves the list's own paging alone. */
    lumen_video_list_clear(&list);
    lumen_video_list_merge_first_page(&list, &page);
    CHECK(!lumen_video_list_paging_failed(&list));

    /* A full list could not load more anyway. */
    page.count = LUMEN_MAX_VIDEOS;
    CHECK(!lumen_video_list_paging_failed(&page));

    /* An absent or usable cursor is not an error, in a reused struct. */
    const char *end = "{\"videos\":[]}";
    CHECK(lumen_parse_videos(end, strlen(end), &page));
    CHECK(!lumen_video_list_paging_failed(&page));
    CHECK(!lumen_video_list_paging_failed(NULL));
}

/* Fixtures, not live data: things a conforming server does not send. */
static void
test_invalid_list_items(void)
{
    char longer[LUMEN_URL_MAX + 1];
    memset(longer, 'a', LUMEN_URL_MAX);
    longer[LUMEN_URL_MAX] = '\0';
    static char json[2400];

    /* A video whose URI is too long and which has no CID cannot be played or
     * matched against the next refresh, so it is dropped. Its neighbour stays. */
    static lumen_video_list videos;
    snprintf(json, sizeof(json),
             "{\"videos\":[{\"uri\":\"%s\"},{\"cid\":\"kept\"}]}", longer);
    CHECK(lumen_parse_videos(json, strlen(json), &videos));
    CHECK(videos.count == 1);
    CHECK_STR(videos.items[0].cid, "kept");
    CHECK_STR(videos.items[1].cid, "");

    /* An actor with an over-long handle is shown by DID. */
    static lumen_creator_list creators;
    snprintf(json, sizeof(json),
             "{\"actors\":[{\"did\":\"did:plc:alice\",\"handle\":\"%s\"}]}", longer);
    CHECK(lumen_parse_actors(json, strlen(json), &creators));
    CHECK(creators.count == 1);
    CHECK_STR(creators.items[0].handle, "");
    CHECK_STR(creators.items[0].display_name, "");
    CHECK_STR(lumen_creator_title(&creators.items[0]), "did:plc:alice");

    /* With neither a handle nor a DID there is nothing to show or open. */
    snprintf(json, sizeof(json),
             "{\"actors\":[{\"handle\":\"%s\"},{\"handle\":\"bob.example\"}]}",
             longer);
    CHECK(lumen_parse_actors(json, strlen(json), &creators));
    CHECK(creators.count == 1);
    CHECK_STR(creators.items[0].handle, "bob.example");
    CHECK_STR(creators.items[0].display_name, "@bob.example");
    CHECK_STR(lumen_creator_title(&creators.items[0]), "bob.example");
}

/* Fixtures, not live data. A page whose items were all dropped is not the end
 * of the list. */
static void
test_dropped_page_keeps_paging(void)
{
    char longer[LUMEN_URL_MAX + 1];
    memset(longer, 'a', LUMEN_URL_MAX);
    longer[LUMEN_URL_MAX] = '\0';
    static char json[1200];
    snprintf(json, sizeof(json),
             "{\"cursor\":\"synthetic-page-3\",\"videos\":[{\"uri\":\"%s\"}]}", longer);

    static lumen_video_list page;
    static lumen_video_list list;
    CHECK(lumen_parse_videos(json, strlen(json), &page));
    CHECK(page.count == 0);
    lumen_video_list_clear(&list);
    snprintf(list.cursor, sizeof(list.cursor), "%s", "synthetic-page-2");
    CHECK(lumen_video_list_append(&list, &page) == 0);
    CHECK_STR(list.cursor, "synthetic-page-3");

    /* The same cursor again would never advance, so paging ends. */
    CHECK(lumen_video_list_append(&list, &page) == 0);
    CHECK_STR(list.cursor, "");
}

/* Fixtures, not live data. With neither a URI nor a CID there is nothing to
 * play, or to match on the next refresh. */
static void
test_video_without_identity_is_dropped(void)
{
    static const char *json =
        "{\"videos\":[{\"author\":{\"handle\":\"a.test\"}},{\"uri\":\"\"},"
        "{\"uri\":7},{\"uri\":\"at://u\"},{\"cid\":\"c\"}]}";
    static lumen_video_list videos;
    CHECK(lumen_parse_videos(json, strlen(json), &videos));
    CHECK(videos.count == 2);
}

/* Fixtures, not live data. One bad entry must not hide the videos after it. */
static void
test_bad_video_entry_is_skipped(void)
{
    static lumen_video_list page;
    static lumen_video_list list;

    const char *start = "{\"videos\":[null,{\"cid\":\"a\"},{\"cid\":\"b\"}]}";
    CHECK(lumen_parse_videos(start, strlen(start), &page));
    CHECK(page.count == 2);
    CHECK_STR(page.items[0].cid, "a");

    const char *middle = "{\"videos\":[{\"cid\":\"a\"},7,\"x\",[],{\"cid\":\"b\"}]}";
    CHECK(lumen_parse_videos(middle, strlen(middle), &page));
    CHECK(page.count == 2);
    CHECK_STR(page.items[1].cid, "b");

    /* A bad first entry leaves a page that is appended, not one taken for empty. */
    const char *next = "{\"cursor\":\"synthetic-page-3\",\"videos\":[null,{\"cid\":\"c\"}]}";
    CHECK(lumen_parse_videos(next, strlen(next), &page));
    lumen_video_list_clear(&list);
    snprintf(list.cursor, sizeof(list.cursor), "%s", "synthetic-page-2");
    CHECK(lumen_video_list_append(&list, &page) == 1);
    CHECK_STR(list.cursor, "synthetic-page-3");

    /* Only bad entries is an empty page: a new cursor keeps paging. */
    const char *bad = "{\"cursor\":\"synthetic-page-4\",\"videos\":[null,7]}";
    CHECK(lumen_parse_videos(bad, strlen(bad), &page));
    CHECK(page.count == 0);
    CHECK(lumen_video_list_append(&list, &page) == 0);
    CHECK_STR(list.cursor, "synthetic-page-4");
    CHECK(lumen_video_list_append(&list, &page) == 0);
    CHECK_STR(list.cursor, "");
}

/* Fixtures, not live data. One bad entry must not hide the streams after it. */
static void
test_bad_stream_entry_is_skipped(void)
{
    static lumen_stream_list streams;

    const char *start = "{\"streams\":[null,{\"cid\":\"a\",\"author\":{\"did\":\"did:plc:a\"}},{\"cid\":\"b\",\"author\":{\"did\":\"did:plc:a\"}}]}";
    CHECK(lumen_parse_live_users(start, strlen(start), &streams));
    CHECK(streams.count == 2);
    CHECK_STR(streams.items[0].cid, "a");

    const char *middle = "{\"streams\":[{\"cid\":\"a\",\"author\":{\"did\":\"did:plc:a\"}},7,\"x\",[],{\"cid\":\"b\",\"author\":{\"did\":\"did:plc:a\"}}]}";
    CHECK(lumen_parse_live_users(middle, strlen(middle), &streams));
    CHECK(streams.count == 2);
    CHECK_STR(streams.items[1].cid, "b");
}

/* Fixtures, not live data. One bad entry must not hide the creators after it. */
static void
test_bad_actor_entry_is_skipped(void)
{
    static lumen_creator_list creators;

    const char *start =
        "{\"actors\":[null,{\"did\":\"did:plc:a\"},{\"did\":\"did:plc:b\"}]}";
    CHECK(lumen_parse_actors(start, strlen(start), &creators));
    CHECK(creators.count == 2);
    CHECK_STR(creators.items[0].did, "did:plc:a");

    const char *middle =
        "{\"actors\":[{\"did\":\"did:plc:a\"},7,\"x\",[],{\"did\":\"did:plc:b\"}]}";
    CHECK(lumen_parse_actors(middle, strlen(middle), &creators));
    CHECK(creators.count == 2);
    CHECK_STR(creators.items[1].did, "did:plc:b");
}

/* Skipped entries do not count towards a list's cap. */
static void
test_bad_entries_leave_list_caps(void)
{
    static char json[4096];
    static lumen_stream_list streams;
    static lumen_creator_list creators;

    size_t n = (size_t) snprintf(json, sizeof(json), "{\"streams\":[null");
    for (int i = 0; i <= LUMEN_MAX_STREAMS; i++) {
        n += (size_t) snprintf(json + n, sizeof(json) - n,
                              ",{\"author\":{\"did\":\"did:plc:a\"}}");
    }
    snprintf(json + n, sizeof(json) - n, "]}");
    CHECK(lumen_parse_live_users(json, strlen(json), &streams));
    CHECK(streams.count == LUMEN_MAX_STREAMS);

    n = (size_t) snprintf(json, sizeof(json), "{\"actors\":[null");
    for (int i = 0; i <= LUMEN_MAX_CREATORS; i++) {
        n += (size_t) snprintf(json + n, sizeof(json) - n, ",{\"did\":\"did:plc:a\"}");
    }
    snprintf(json + n, sizeof(json) - n, "]}");
    CHECK(lumen_parse_actors(json, strlen(json), &creators));
    CHECK(creators.count == LUMEN_MAX_CREATORS);

    const char *no_streams = "{\"streams\":[null,7]}";
    CHECK(lumen_parse_live_users(no_streams, strlen(no_streams), &streams));
    CHECK(streams.count == 0);
    const char *no_actors = "{\"actors\":[null,7]}";
    CHECK(lumen_parse_actors(no_actors, strlen(no_actors), &creators));
    CHECK(creators.count == 0);
}

/* Fixtures, not live data. A live stream is played by its creator's DID. */
static void
test_stream_without_creator_is_dropped(void)
{
    static const char *json =
        "{\"streams\":[{},{\"cid\":\"a\",\"author\":{\"handle\":\"a.test\"}},"
        "{\"author\":{\"did\":\"\"}},{\"author\":{\"did\":7}},"
        "{\"author\":{\"did\":\" \"}},{\"author\":{\"did\":\"did:plc:a\"}}]}";
    static lumen_stream_list streams;
    CHECK(lumen_parse_live_users(json, strlen(json), &streams));
    CHECK(streams.count == 1);
    CHECK_STR(streams.items[0].creator_did, "did:plc:a");
    CHECK_STR(streams.items[0].cid, "");
}

/* Synthetic cursors and DIDs. The state a creator list pages with. */
static void
test_creator_list_paging_state(void)
{
    static lumen_video_list list;
    static lumen_video_list page;
    lumen_video_list_clear(&list);
    lumen_video_list_clear(&page);
    CHECK(!lumen_video_list_more_available(NULL));
    CHECK(!lumen_video_list_more_available(&list));

    /* An empty first page with a cursor still offers Load more. */
    snprintf(list.cursor, sizeof(list.cursor), "%s", "synthetic-page-2");
    CHECK(lumen_video_list_more_available(&list));
    snprintf(page.cursor, sizeof(page.cursor), "%s", "synthetic-page-3");
    CHECK(lumen_video_list_append(&list, &page) == 0);
    CHECK(lumen_video_list_more_available(&list));
    CHECK(lumen_video_list_append(&list, &page) == 0);
    CHECK(!lumen_video_list_more_available(&list));

    snprintf(list.cursor, sizeof(list.cursor), "%s", "synthetic-page-4");
    list.count = LUMEN_MAX_VIDEOS - 1;
    CHECK(lumen_video_list_more_available(&list));
    list.count = LUMEN_MAX_VIDEOS;
    CHECK(!lumen_video_list_more_available(&list));

    CHECK(lumen_creator_page_matches("did:plc:a", "did:plc:a", "c2", "c2"));
    CHECK(!lumen_creator_page_matches("did:plc:b", "did:plc:a", "c2", "c2"));
    CHECK(!lumen_creator_page_matches("did:plc:a", "did:plc:a", "c3", "c2"));
    CHECK(!lumen_creator_page_matches("did:plc:a", "did:plc:a", "", "c2"));
    CHECK(!lumen_creator_page_matches("", "", "c2", "c2"));
}

/* Synthetic optional-field fixtures; none of these values are live data. */
static void
test_optional_fields(void)
{
    lumen_stream_list streams;
    const char *live =
        "{\"streams\":[{"
        "\"uri\":null,\"cid\":17,\"indexedAt\":false,"
        "\"author\":{\"did\":\"did:plc:a\",\"handle\":null},\"record\":null,"
        "\"viewerCount\":null}]}";
    CHECK(lumen_parse_live_users(live, strlen(live), &streams));
    CHECK(streams.count == 1);
    CHECK_STR(streams.items[0].uri, "");
    CHECK_STR(streams.items[0].cid, "");
    CHECK_STR(streams.items[0].started_at, "");
    CHECK_STR(streams.items[0].creator_handle, "");
    CHECK_STR(streams.items[0].title, "");
    CHECK_STR(streams.items[0].thumbnail, "");
    CHECK(streams.items[0].viewer_count == 0);

    lumen_video_list videos;
    const char *page =
        "{\"cursor\":null,\"videos\":[{"
        "\"uri\":\"at://u\",\"cid\":false,"
        "\"author\":{\"did\":null,\"handle\":7,"
        "\"displayName\":null,\"avatar\":null},"
        "\"record\":{\"title\":null,\"createdAt\":9,"
        "\"durationMs\":null,"
        "\"thumb\":{\"ref\":{\"$link\":null},\"cid\":false}},"
        "\"viewCounts\":null}]}";
    CHECK(lumen_parse_videos(page, strlen(page), &videos));
    CHECK(videos.count == 1);
    CHECK_STR(videos.cursor, "");
    CHECK_STR(videos.items[0].cid, "");
    CHECK_STR(videos.items[0].creator_handle, "");
    CHECK_STR(videos.items[0].title, "");
    CHECK_STR(videos.items[0].created_at, "");
    CHECK_STR(videos.items[0].thumbnail, "");
    CHECK(videos.items[0].duration_ms == 0);
    CHECK(videos.items[0].views == 0);

    lumen_creator_list creators;
    const char *actors = "{\"actors\":[{\"did\":null,\"handle\":123}]}";
    CHECK(lumen_parse_actors(actors, strlen(actors), &creators));
    CHECK(creators.count == 0);

    lumen_video_detail detail;
    const char *empty_detail = "{\"record\":null}";
    CHECK(!lumen_parse_video_detail(empty_detail, strlen(empty_detail), &detail));
    CHECK_STR(detail.title, "");
    CHECK_STR(detail.created_at, "");
    CHECK_STR(detail.thumbnail, "");
    CHECK(detail.duration_ms == 0);

    const char *typed_detail =
        "{\"record\":{\"title\":false,\"createdAt\":123,"
        "\"durationMs\":\"90000\","
        "\"thumb\":{\"ref\":null,\"cid\":false}}}";
    CHECK(!lumen_parse_video_detail(typed_detail, strlen(typed_detail), &detail));
    CHECK_STR(detail.title, "");
    CHECK_STR(detail.created_at, "");
    CHECK_STR(detail.thumbnail, "");
    CHECK(detail.duration_ms == 0);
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

   /* Fixture, not live data: an implicit range after a normal segment must not
    * inherit the end of an earlier ranged resource. */
   const char *mixed =
       "#EXTM3U\n"
       "#EXT-X-VERSION:6\n"
       "#EXT-X-TARGETDURATION:4\n"
       "#EXTINF:1.0,\n"
       "plain1.m4s?sid=s2\n"
       "#EXT-X-BYTERANGE:100@100\n"
       "#EXTINF:1.0,\n"
       "ranged.m4s?sid=s2\n"
       "#EXTINF:1.0,\n"
       "plain2.m4s?sid=s2\n"
       "#EXT-X-BYTERANGE:50\n"
       "#EXTINF:1.0,\n"
       "implicit.m4s?sid=s2\n";
   CHECK(lumen_hls_parse(mixed, strlen(mixed), base, &playlist));
   CHECK(playlist.segment_count == 4);
   CHECK(!playlist.segments[0].has_byterange);
   CHECK(playlist.segments[1].has_byterange);
   CHECK(playlist.segments[1].has_byte_offset);
   CHECK(playlist.segments[1].byte_start == 100);
   CHECK(!playlist.segments[2].has_byterange);
   CHECK(playlist.segments[3].has_byterange);
   CHECK(!playlist.segments[3].has_byte_offset);
   CHECK(playlist.segments[3].byte_start == 0);
   CHECK(playlist.segments[3].byte_length == 50);
}

static void
put_text(const char *path, const char *text)
{
   FILE *f = fopen(path, "w");
   if (f) {
      fputs(text, f);
      fclose(f);
   }
}

/* Saving on a card whose rename will not replace a file. */
static void
test_settings_replace(void)
{
   char dir[] = "/tmp/lumen-replace-XXXXXX";
   char path[64], tmp[80];
   lumen_settings s, loaded;

   if (!mkdtemp(dir)) {
      CHECK(false);
      return;
   }
   snprintf(path, sizeof(path), "%s/settings.conf", dir);
   snprintf(tmp, sizeof(tmp), "%s.tmp", path);
   lumen_settings_defaults(&s);

   /* A second save replaces the first. */
   s.volume = 10;
   CHECK(lumen_settings_save_with(path, &s, NULL, sd_rename, fsync));
   s.volume = 20;
   CHECK(lumen_settings_save_with(path, &s, NULL, sd_rename, fsync));
   CHECK(lumen_settings_load(path, &loaded) && loaded.volume == 20);
   CHECK(access(tmp, F_OK) != 0);

   /* A failed flush is a failed save, and the old file stays. */
   s.volume = 30;
   CHECK(!lumen_settings_save_with(path, &s, NULL, sd_rename, failing_sync));
   CHECK(lumen_settings_load(path, &loaded) && loaded.volume == 20);
   CHECK(access(tmp, F_OK) != 0);
   CHECK(lumen_settings_save_with(path, &s, NULL, sd_rename, unsupported_sync));
   CHECK(lumen_settings_load(path, &loaded) && loaded.volume == 30);

   /* If the new file cannot be moved into place after the old one has gone,
    * the next load recovers it. */
   s.volume = 40;
   CHECK(!lumen_settings_save_with(path, &s, NULL, failing_rename, fsync));
   CHECK(access(path, F_OK) != 0);
   CHECK(lumen_settings_load(path, &loaded) && loaded.volume == 40);
   CHECK(access(path, F_OK) == 0 && access(tmp, F_OK) != 0);

   /* A later save must not destroy that only copy, whether or not it can be
    * moved back into place. */
   CHECK(!lumen_settings_save_with(path, &s, NULL, failing_rename, fsync));
   s.volume = 45;
   CHECK(!lumen_settings_save_with(path, &s, NULL, failing_rename, failing_sync));
   CHECK(lumen_settings_load(path, &loaded) && loaded.volume == 40);
   s.volume = 40;
   CHECK(!lumen_settings_save_with(path, &s, NULL, failing_rename, fsync));
   s.volume = 45;
   CHECK(!lumen_settings_save_with(path, &s, NULL, sd_rename, failing_sync));
   CHECK(lumen_settings_load(path, &loaded) && loaded.volume == 40);

   /* A file that is there wins over a left-over temporary one. */
   put_text(tmp, "version=1\nvolume=50\napi_base=https://stream.place\n");
   CHECK(lumen_settings_load(path, &loaded) && loaded.volume == 40);

   /* A cut temporary file is not recovered, even where what is left of it
    * would parse. */
   const char *cut[] = {
      "version=1\nvolume=8",
      "version=1\nvolume=50\n",
      "version=1\nvolume=50\napi_base=https://stream.pl",
      "",
   };
   remove(path);
   for (size_t i = 0; i < sizeof(cut) / sizeof(cut[0]); i++) {
      put_text(tmp, cut[i]);
      CHECK(!lumen_settings_load(path, &loaded));
      CHECK(loaded.volume == 80);
      CHECK_STR(loaded.api_base, "https://stream.place");
      CHECK(access(path, F_OK) != 0);
   }

   remove(tmp);
   rmdir(dir);
}

/* Whether the file still holds exactly `text`. */
static bool
text_is(const char *path, const char *text)
{
   char got[256];
   FILE *f = fopen(path, "r");
   size_t n = f ? fread(got, 1, sizeof(got), f) : 0;
   if (f) {
      fclose(f);
   }
   return n == strlen(text) && memcmp(got, text, n) == 0;
}

/* Closing the app must not replace a settings file it could not read. */
static void
test_settings_exit(void)
{
   char dir[] = "/tmp/lumen-exit-XXXXXX";
   char path[64], tmp[80];
   lumen_settings s;

   if (!mkdtemp(dir)) {
      CHECK(false);
      return;
   }
   snprintf(path, sizeof(path), "%s/settings.conf", dir);
   snprintf(tmp, sizeof(tmp), "%s.tmp", path);

   const char *refused[] = {
      "not a settings file\n",
      "version=99\nvolume=30\napi_base=https://stream.place\n",
   };
   for (size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
      put_text(path, refused[i]);
      CHECK(!lumen_settings_load(path, &s));
      CHECK(lumen_settings_save_on_exit(path, &s, false, NULL));
      CHECK(text_is(path, refused[i]));
   }

   const char *kept = "version=1\nvolume=30\napi_base=https://stream.place\n";
   put_text(path, kept);
   CHECK(chmod(path, 0) == 0);
   if (access(path, R_OK) != 0) { /* root can read it anyway */
      CHECK(!lumen_settings_load(path, &s));
      CHECK(s.volume == 80);
      CHECK(lumen_settings_save_on_exit(path, &s, false, NULL));
      chmod(path, 0600);
      CHECK(text_is(path, kept));
   }
   chmod(path, 0600);

   /* A temporary file that cannot be used is left alone too. */
   remove(path);
   put_text(tmp, refused[1]);
   lumen_settings_load(path, &s);
   CHECK(lumen_settings_save_on_exit(path, &s, false, NULL));
   CHECK(text_is(tmp, refused[1]) && access(path, F_OK) != 0);
   remove(tmp);

   /* A first start is not a failure, and closing creates nothing. */
   CHECK(lumen_settings_load(path, &s));
   CHECK(lumen_settings_save_on_exit(path, &s, false, NULL));
   CHECK(access(path, F_OK) != 0);

   /* A change that could not be saved is retried. */
   s.volume = 60;
   CHECK(lumen_settings_save_on_exit(path, &s, true, NULL));
   CHECK(lumen_settings_load(path, &s) && s.volume == 60);

   remove(path);
   rmdir(dir);
}

/* Lets a file be set aside, but not the new one be moved into place. */
static int
only_aside_rename(const char *from, const char *to)
{
   return strstr(to, ".bak") ? rename(from, to) : -1;
}

/* A refused file is kept when a setting change replaces it. */
static void
test_settings_keep(void)
{
   char dir[] = "/tmp/lumen-keep-XXXXXX";
   char path[64], tmp[80], bak[80], bak2[80], name[80];
   lumen_settings s, loaded;
   lumen_settings_old old;

   if (!mkdtemp(dir)) {
      CHECK(false);
      return;
   }
   snprintf(path, sizeof(path), "%s/settings.conf", dir);
   snprintf(tmp, sizeof(tmp), "%s.tmp", path);
   snprintf(bak, sizeof(bak), "%s.bak", path);
   snprintf(bak2, sizeof(bak2), "%s.bak2", path);

   const char *bad[] = {
      "not a settings file\n",
      "version=99\nvolume=30\napi_base=https://stream.place\n",
      /* Cut off partway, including where what is left would parse. */
      "version=1\nvolume=30\n",
      "version=1\nvolume=30\napi_base=https://stream.pl",
   };
   for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
      put_text(path, bad[i]);
      CHECK(!lumen_settings_load(path, &s));
      CHECK(s.volume == 80);
      CHECK_STR(s.api_base, "https://stream.place");
      old = LUMEN_SETTINGS_OLD_REFUSED;
      s.volume = 60;
      CHECK(lumen_settings_save_keeping(path, &s, &old));
      CHECK(old == LUMEN_SETTINGS_OLD_NONE);
      CHECK(text_is(bak, bad[i]));
      CHECK(lumen_settings_load(path, &loaded) && loaded.volume == 60);
      CHECK(lumen_settings_save_keeping(path, &s, &old));
      CHECK(access(bak2, F_OK) != 0);
      remove(bak);
   }

   const char *junk = bad[0];
   put_text(path, junk);
   CHECK(chmod(path, 0) == 0);
   if (access(path, R_OK) != 0) { /* root can read it anyway */
      old = LUMEN_SETTINGS_OLD_REFUSED;
      CHECK(lumen_settings_save_keeping(path, &s, &old));
      chmod(bak, 0600);
      CHECK(text_is(bak, junk));
      remove(bak);
   }
   chmod(path, 0600);

   /* An earlier copy is never written over. */
   put_text(path, junk);
   put_text(bak, "earlier\n");
   old = LUMEN_SETTINGS_OLD_REFUSED;
   CHECK(lumen_settings_save_keeping(path, &s, &old));
   CHECK(text_is(bak, "earlier\n"));
   CHECK(text_is(bak2, junk));

   /* With every name taken, the save fails and the file stays. */
   for (int i = 3; i <= 9; i++) {
      snprintf(name, sizeof(name), "%s.bak%d", path, i);
      put_text(name, "earlier\n");
   }
   put_text(path, junk);
   old = LUMEN_SETTINGS_OLD_REFUSED;
   CHECK(!lumen_settings_save_keeping(path, &s, &old));
   CHECK(old == LUMEN_SETTINGS_OLD_KEEP_FAILED);
   CHECK(text_is(path, junk) && access(tmp, F_OK) != 0);
   for (int i = 2; i <= 9; i++) {
      snprintf(name, sizeof(name), "%s.bak%d", path, i);
      remove(name);
   }
   remove(bak);

   /* The same if the card will not set it aside. */
   CHECK(!lumen_settings_save_with(path, &s, &old, failing_rename, fsync));
   CHECK(old == LUMEN_SETTINGS_OLD_KEEP_FAILED && text_is(path, junk));

   /* A later failure that never reaches the copy is not blamed on it. */
   CHECK(!lumen_settings_save_with(path, &s, &old, sd_rename, failing_sync));
   CHECK(old == LUMEN_SETTINGS_OLD_REFUSED && text_is(path, junk));

   /* Set aside, but the new file not moved into place: both survive. */
   s.volume = 70;
   CHECK(!lumen_settings_save_with(path, &s, &old, only_aside_rename,
                                   fsync));
   CHECK(text_is(bak, junk));
   CHECK(lumen_settings_load(path, &loaded) && loaded.volume == 70);
   remove(bak);

   /* A temporary file that cannot be used, on its own, is kept too. */
   remove(path);
   put_text(tmp, bad[1]);
   CHECK(!lumen_settings_load(path, &s));
   old = LUMEN_SETTINGS_OLD_REFUSED;
   CHECK(lumen_settings_save_keeping(path, &s, &old));
   CHECK(text_is(bak, bad[1]) && old == LUMEN_SETTINGS_OLD_NONE);
   remove(bak);

   /* So does the retry made on exit. */
   put_text(path, junk);
   old = LUMEN_SETTINGS_OLD_REFUSED;
   CHECK(lumen_settings_save_on_exit(path, &s, true, &old));
   CHECK(text_is(bak, junk));
   remove(bak);

   /* Nothing to keep: a first start. */
   remove(path);
   old = LUMEN_SETTINGS_OLD_REFUSED;
   CHECK(lumen_settings_save_keeping(path, &s, &old));
   CHECK(old == LUMEN_SETTINGS_OLD_NONE && access(bak, F_OK) != 0);

   remove(path);
   rmdir(dir);
}

/* The warning for a refused file, and what a save says about it. */
static void
test_settings_status(void)
{
   const lumen_settings_old none = LUMEN_SETTINGS_OLD_NONE;
   const lumen_settings_old refused = LUMEN_SETTINGS_OLD_REFUSED;
   const lumen_settings_old failed = LUMEN_SETTINGS_OLD_KEEP_FAILED;

   /* Another message shows for its time, then the warning is back. */
   const char *other = "Live streams unavailable";
   CHECK(lumen_settings_status(other, refused) == other);
   CHECK(lumen_settings_status("", refused) != NULL);
   CHECK(lumen_settings_status("", failed) != NULL);
   CHECK(lumen_settings_status("", none) == NULL);
   if (lumen_settings_status("", refused) && lumen_settings_status("", failed)) {
      CHECK(strcmp(lumen_settings_status("", refused),
                   lumen_settings_status("", failed)) != 0);
   }

   /* A change made before the warning was read still says what happened. */
   const char *kept = lumen_settings_save_note(refused, none, true);
   CHECK(kept && strstr(kept, ".bak"));
   const char *kept_only = lumen_settings_save_note(refused, none, false);
   CHECK(kept_only && strstr(kept_only, ".bak") && strstr(kept_only, "ot saved"));
   const char *not_kept = lumen_settings_save_note(refused, failed, false);
   CHECK(not_kept && strstr(not_kept, "not kept"));
   CHECK(lumen_settings_save_note(none, none, true) == NULL);
   CHECK(lumen_settings_save_note(none, none, false) != NULL);
}

static void
test_settings(void)
{
   bool value = true;
   CHECK(lumen_settings_parse_bool("0", &value) && !value);
   CHECK(lumen_settings_parse_bool("1", &value) && value);
   value = true;
   CHECK(!lumen_settings_parse_bool("2", &value) && value);
   CHECK(!lumen_settings_parse_bool("true", &value) && value);
   CHECK(!lumen_settings_parse_bool("false", &value) && value);
   CHECK(!lumen_settings_parse_bool("01", &value) && value);
   CHECK(!lumen_settings_parse_bool("", &value) && value);
   CHECK(!lumen_settings_parse_bool(" 1", &value) && value);
   CHECK(!lumen_settings_parse_bool("1 ", &value) && value);
   CHECK(!lumen_settings_parse_bool(NULL, &value) && value);
   CHECK(!lumen_settings_parse_bool("1", NULL));

    CHECK(lumen_quality_step(LUMEN_QUALITY_AUTO, -1) == LUMEN_QUALITY_SOURCE);
    CHECK(lumen_quality_step(LUMEN_QUALITY_SOURCE, 1) == LUMEN_QUALITY_AUTO);
    CHECK(lumen_quality_step(LUMEN_QUALITY_720P, 1) == LUMEN_QUALITY_SOURCE);
    CHECK(lumen_quality_step(LUMEN_QUALITY_480P, -1) == LUMEN_QUALITY_AUTO);
    CHECK(lumen_quality_step(LUMEN_QUALITY_720P, 0) == LUMEN_QUALITY_720P);
    CHECK(lumen_quality_step((lumen_quality) -1, 1) == LUMEN_QUALITY_AUTO);
    CHECK(lumen_quality_step((lumen_quality) 4, -1) == LUMEN_QUALITY_AUTO);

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
   saved.off_tv_playback = true;
   CHECK(lumen_settings_save(path, &saved));

   lumen_settings loaded;
   CHECK(lumen_settings_load(path, &loaded));
   CHECK(loaded.quality == LUMEN_QUALITY_720P);
   CHECK(loaded.volume == 42);
   CHECK(loaded.timeout_ms == 45000);
   CHECK(!loaded.load_thumbnails);
   CHECK(loaded.off_tv_playback);
   CHECK_STR(loaded.api_base, "https://stream.place");

    saved.off_tv_playback = false;
    CHECK(lumen_settings_save(path, &saved));
    CHECK(lumen_settings_load(path, &loaded));
    CHECK(!loaded.off_tv_playback);

    CHECK(lumen_settings_valid(&saved));
    CHECK(!lumen_settings_valid(NULL));

    lumen_quality original_quality = saved.quality;
    saved.quality = (lumen_quality) 4;
    CHECK(!lumen_settings_valid(&saved));
    CHECK(!lumen_settings_save(path, &saved));
    CHECK(lumen_settings_load(path, &loaded));
    CHECK(!loaded.off_tv_playback);
    saved.quality = original_quality;

    int original_volume = saved.volume;
    saved.volume = 101;
    CHECK(!lumen_settings_valid(&saved));
    CHECK(!lumen_settings_save(path, &saved));
    saved.volume = original_volume;

    int original_text_scale = saved.text_scale;
    saved.text_scale = 2;
    CHECK(!lumen_settings_valid(&saved));
    CHECK(!lumen_settings_save(path, &saved));
    saved.text_scale = original_text_scale;

    long original_timeout = saved.timeout_ms;
    saved.timeout_ms = 4999;
    CHECK(!lumen_settings_valid(&saved));
    CHECK(!lumen_settings_save(path, &saved));
    saved.timeout_ms = original_timeout;

    char original_base[192];
    snprintf(original_base, sizeof(original_base), "%s", saved.api_base);
    snprintf(saved.api_base, sizeof(saved.api_base), "%s", "https://user@stream.place");
    CHECK(!lumen_settings_valid(&saved));
    CHECK(!lumen_settings_save(path, &saved));
    snprintf(saved.api_base, sizeof(saved.api_base), "%s", original_base);
    CHECK(lumen_settings_save(path, &saved));

   FILE *f = fopen(path, "w");
   CHECK(f != NULL);
   if (f) {
      fputs("version=99\nvolume=7\n", f);
      fclose(f);
   }
   CHECK(!lumen_settings_load(path, &loaded));
   CHECK(loaded.volume == 80);

   /* Damaged numeric fields are rejected whole, not coerced to zero. */
   const char *bad[] = {
      "version=1x\nvolume=7\n",
      "version=1\nquality=abc\n",
      "version=1\nquality=-1\n",
      "version=1\nquality=4\n",
      "version=1\nvolume=7x\n",
      "version=1\nvolume=-1\n",
      "version=1\nvolume=101\n",
      "version=1\ntext_scale=1x\n",
      "version=1\ntext_scale=2\n",
      "version=1\ntimeout_ms=4999\n",
      "version=1\ntimeout_ms=120001\n",
      "version=1\ntimeout_ms=30000junk\n",
      "version=1\nvolume=\n",
      "version=1\nload_thumbnails=2\n",
      "version=1\nload_thumbnails=true\n",
      "version=1\noff_tv_playback=\n",
      "version=1\noff_tv_playback=01\n",
      "version=1\napi_base=https://user:pass@stream.place\n",
      "version=1\napi_base=https://stream.place?token=abc\n",
   };
   for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
      f = fopen(path, "w");
      CHECK(f != NULL);
      if (!f) break;
      fputs(bad[i], f);
      fclose(f);
      CHECK(!lumen_settings_load(path, &loaded));
      CHECK(loaded.quality == LUMEN_QUALITY_AUTO);
      CHECK(loaded.volume == 80);
      CHECK(loaded.text_scale == 0);
      CHECK(loaded.timeout_ms == 30000);
   }
   CHECK(remove(path) == 0);
}

/* Synthetic long signed URI; this is not a captured Stream.place response. */
static void
test_long_hls_uri(void)
{
   char token[800];
   memset(token, 't', sizeof(token) - 1);
   token[sizeof(token) - 1] = '\0';

   char body[2048];
   int written = snprintf(body, sizeof(body),
                          "#EXTM3U\n#EXT-X-MAP:URI=\"https://cdn.invalid/long?token=%s\"\n"
                          "#EXTINF:4,\nseg.m4s\n", token);
   CHECK(written > 0 && (size_t) written < sizeof(body));

   char expected[LUMEN_HLS_URL_MAX];
   snprintf(expected, sizeof(expected), "https://cdn.invalid/long?token=%s", token);

   lumen_hls_playlist playlist;
   CHECK(lumen_hls_parse(body, strlen(body), "https://example.invalid/base", &playlist));
   CHECK(playlist.has_map);
   CHECK_STR(playlist.map_url, expected);
   CHECK(playlist.segment_count == 1);

   char oversized[LUMEN_HLS_URL_MAX + 32];
   snprintf(oversized, sizeof(oversized), "https://cdn.invalid/%0*d",
            LUMEN_HLS_URL_MAX, 0);
   char too_long_body[2048];
   int too_long_written =
       snprintf(too_long_body, sizeof(too_long_body),
                "#EXTM3U\n#EXT-X-MAP:URI=\"%s\"\n", oversized);
   CHECK(too_long_written > 0 && (size_t) too_long_written < sizeof(too_long_body));
   CHECK(!lumen_hls_parse(too_long_body, strlen(too_long_body),
                          "https://example.invalid/base", &playlist));
   CHECK(!playlist.has_map);
}

/* Synthetic URL fixtures only; no live Stream.place response is used. */
static void
test_hls_url_resolution(void)
{
   char out[LUMEN_HLS_URL_MAX];
   const char *origin = "https://stream.place";
   const char *doc =
       "https://stream.place/xrpc/place.stream.playback.getLivePlaylist?streamer=test";

   CHECK(lumen_hls_resolve_url(origin, "https://cdn.invalid/a/7.m4s?token=x",
                               out, sizeof(out)));
   CHECK_STR(out, "https://cdn.invalid/a/7.m4s?token=x");
   CHECK(lumen_hls_resolve_url(
       origin, "/xrpc/place.stream.playback.getLiveSegment?seg=7.m4s&sid=s2",
       out, sizeof(out)));
   CHECK_STR(out,
             "https://stream.place/xrpc/place.stream.playback.getLiveSegment?"
             "seg=7.m4s&sid=s2");
   CHECK(lumen_hls_resolve_url(origin, "seg/7.m4s?sid=s2", out, sizeof(out)));
   CHECK_STR(out, "https://stream.place/seg/7.m4s?sid=s2");
   CHECK(lumen_hls_resolve_url(origin, "?sid=s2", out, sizeof(out)));
   CHECK_STR(out, "https://stream.place/?sid=s2");
   CHECK(lumen_hls_resolve_url(origin, "//cdn.invalid/a.m4s", out, sizeof(out)));
   CHECK_STR(out, "https://cdn.invalid/a.m4s");

   CHECK(lumen_hls_resolve_url(doc, "https://cdn.invalid/a/7.m4s?token=x",
                               out, sizeof(out)));
   CHECK_STR(out, "https://cdn.invalid/a/7.m4s?token=x");
   CHECK(lumen_hls_resolve_url(
       doc, "/xrpc/place.stream.playback.getLiveSegment?seg=7.m4s&sid=s2",
       out, sizeof(out)));
   CHECK_STR(out,
             "https://stream.place/xrpc/place.stream.playback.getLiveSegment?"
             "seg=7.m4s&sid=s2");
   CHECK(lumen_hls_resolve_url(doc, "seg/7.m4s?sid=s2", out, sizeof(out)));
   CHECK_STR(out, "https://stream.place/xrpc/seg/7.m4s?sid=s2");
   CHECK(lumen_hls_resolve_url(doc, "?sid=s2", out, sizeof(out)));
   CHECK_STR(out,
             "https://stream.place/xrpc/place.stream.playback.getLivePlaylist?"
             "sid=s2");
   CHECK(lumen_hls_resolve_url(doc, "//cdn.invalid/a.m4s", out, sizeof(out)));
   CHECK_STR(out, "https://cdn.invalid/a.m4s");

   CHECK(!lumen_hls_resolve_url(doc, "http://cdn.invalid/a.m4s", out, sizeof(out)));
   CHECK(!lumen_hls_resolve_url("http://stream.place", "seg.m4s", out, sizeof(out)));
   CHECK(!lumen_hls_resolve_url("https://", "seg.m4s", out, sizeof(out)));
   CHECK(!lumen_hls_resolve_url(doc, "", out, sizeof(out)));
   CHECK(!lumen_hls_resolve_url(doc, "seg.m4s", out, 8));
   CHECK(!lumen_hls_resolve_url(NULL, "seg.m4s", out, sizeof(out)));
   CHECK(!lumen_hls_resolve_url(doc, NULL, out, sizeof(out)));
   CHECK(!lumen_hls_resolve_url(doc, "seg.m4s", NULL, sizeof(out)));

   char too_long[LUMEN_HLS_URL_MAX + 32];
   snprintf(too_long, sizeof(too_long), "https://cdn.invalid/%0*d",
            LUMEN_HLS_URL_MAX, 0);
   CHECK(strlen(too_long) >= LUMEN_HLS_URL_MAX);
   CHECK(!lumen_hls_resolve_url(doc, too_long, out, sizeof(out)));
}

/* Synthetic live fixtures: sid changes while seg stays the same. */
static void
test_segment_identity(void)
{
   char id[64];
   const char *s1 =
       "https://example.invalid/xrpc/getLiveSegment?seg=7.m4s&sid=s1";
   const char *s2 =
       "https://example.invalid/xrpc/getLiveSegment?seg=7.m4s&sid=s2";

   CHECK(lumen_hls_segment_id(s1, id, sizeof(id)));
   CHECK_STR(id, "7.m4s");
   CHECK(lumen_hls_segment_id(s2, id, sizeof(id)));
   CHECK_STR(id, "7.m4s");

   const char *init = "https://example.invalid/xrpc/getLiveSegment?seg=init.m4s&sid=s1";
   CHECK(lumen_hls_segment_id(init, id, sizeof(id)));
   CHECK_STR(id, "init.m4s");
   CHECK(lumen_hls_segment_id(
       "https://example.invalid/xrpc/getLiveSegment?seg=8.m4s&sid=s1",
       id, sizeof(id)));
   CHECK_STR(id, "8.m4s");

   CHECK(!lumen_hls_segment_id("https://cdn.invalid/blobs/a.mp4?token=x",
                               id, sizeof(id)));
   CHECK(!lumen_hls_segment_id(s1, NULL, sizeof(id)));
   CHECK(!lumen_hls_segment_id(s1, id, 0));
   CHECK(!lumen_hls_segment_id(s1, id, 4));

   const char *first =
       "#EXTM3U\n"
       "#EXT-X-MAP:URI=\"https://example.invalid/xrpc/getLiveSegment?"
       "seg=init.m4s&sid=s1\"\n"
       "#EXTINF:1,\n"
       "https://example.invalid/xrpc/getLiveSegment?seg=7.m4s&sid=s1\n";
   const char *second =
       "#EXTM3U\n"
       "#EXT-X-MAP:URI=\"https://example.invalid/xrpc/getLiveSegment?"
       "seg=init.m4s&sid=s2\"\n"
       "#EXTINF:1,\n"
       "https://example.invalid/xrpc/getLiveSegment?seg=7.m4s&sid=s2\n";
   const char *base = "https://example.invalid/xrpc/getLivePlaylist?streamer=test";
   lumen_hls_playlist playlist;

   CHECK(lumen_hls_parse(first, strlen(first), base, &playlist));
   CHECK(playlist.segment_count == 1);
   CHECK(lumen_hls_segment_id(playlist.segments[0].url, id, sizeof(id)));
   CHECK_STR(id, "7.m4s");
   CHECK_STR(playlist.sid, "s1");

   CHECK(lumen_hls_parse(second, strlen(second), base, &playlist));
   CHECK(playlist.segment_count == 1);
   CHECK(lumen_hls_segment_id(playlist.segments[0].url, id, sizeof(id)));
   CHECK_STR(id, "7.m4s");
   CHECK_STR(playlist.sid, "s2");
}

/* Synthetic signed-looking URLs only; these are not captured tokens. */
static void
test_signed_url_renewal(void)
{
    const char *old_a = "https://cdn.invalid/blobs/a.mp4?token=OLD&expires=1";
    const char *fresh_a = "https://cdn.invalid/blobs/a.mp4?token=NEW&expires=2";
    const char *fresh_b = "https://cdn.invalid/blobs/b.mp4?token=NEW&expires=2";
    const char *expected = "https://cdn.invalid/blobs/a.mp4";
    char id[LUMEN_HLS_URL_MAX];

    CHECK(lumen_hls_resource_id(old_a, id, sizeof(id)));
    CHECK_STR(id, expected);
    CHECK(lumen_hls_resource_id(fresh_a, id, sizeof(id)));
    CHECK_STR(id, expected);
    CHECK(lumen_hls_resource_id(
        "https://cdn.invalid/blobs/a.mp4?token=NEW#fragment", id, sizeof(id)));
    CHECK_STR(id, expected);

    CHECK(lumen_hls_same_resource(old_a, fresh_a));
    CHECK(!lumen_hls_same_resource(old_a, fresh_b));
    CHECK(!lumen_hls_same_resource("http://cdn.invalid/blobs/a.mp4?token=NEW", fresh_a));
    CHECK(!lumen_hls_same_resource("https://cdn.invalid/blobs/a.mp4", NULL));
    CHECK(!lumen_hls_resource_id(old_a, NULL, sizeof(id)));
    CHECK(!lumen_hls_resource_id(old_a, id, 8));

    const char *self_hosted_old =
        "https://example.invalid/xrpc/getVideoBlob?cid=one.m4s&token=OLD";
    const char *self_hosted_new =
        "https://example.invalid/xrpc/getVideoBlob?token=NEW&cid=one.m4s";
    const char *self_hosted_other =
        "https://example.invalid/xrpc/getVideoBlob?cid=two.m4s&token=NEW";
    CHECK(lumen_hls_same_resource(self_hosted_old, self_hosted_new));
    CHECK(!lumen_hls_same_resource(self_hosted_old, self_hosted_other));
    CHECK(lumen_hls_resource_id(self_hosted_new, id, sizeof(id)));
    CHECK_STR(id, "https://example.invalid/xrpc/getVideoBlob?cid=one.m4s");

    const char *body =
        "#EXTM3U\n"
        "#EXT-X-MAP:URI=\"https://cdn.invalid/blobs/init.mp4?token=NEW&expires=2\"\n"
        "#EXTINF:1,\n"
        "https://cdn.invalid/blobs/b.mp4?token=NEW&expires=2\n"
        "#EXTINF:1,\n"
        "https://cdn.invalid/blobs/a.mp4?token=NEW&expires=2\n";
    const char *base = "https://example.invalid/xrpc/getVideoPlaylist?uri=test";
    lumen_hls_playlist playlist;
    size_t index = 99;

    CHECK(lumen_hls_parse(body, strlen(body), base, &playlist));
    CHECK(lumen_hls_playlist_find_resource(&playlist, old_a, &index));
    CHECK(index == 1);
    CHECK(!lumen_hls_playlist_find_resource(
        &playlist, "https://cdn.invalid/blobs/missing.mp4?token=NEW", &index));
    CHECK(!lumen_hls_playlist_find_resource(&playlist, old_a, NULL));
    CHECK(!lumen_hls_playlist_find_resource(NULL, old_a, &index));

    CHECK(lumen_token_refresh_needed(403, 0));
    CHECK(lumen_token_refresh_needed(403, LUMEN_TOKEN_REFRESH_MAX - 1));
    CHECK(!lumen_token_refresh_needed(403, LUMEN_TOKEN_REFRESH_MAX));
    CHECK(!lumen_token_refresh_needed(401, 0));
    CHECK(!lumen_token_refresh_needed(404, 0));
    CHECK(!lumen_token_refresh_needed(500, 0));
    CHECK(!lumen_token_refresh_needed(0, 0));

    CHECK(lumen_token_refresh_url_allowed(old_a));
    CHECK(lumen_token_refresh_url_allowed(fresh_b));
    CHECK(!lumen_token_refresh_url_allowed(NULL));
    CHECK(!lumen_token_refresh_url_allowed("http://cdn.invalid/b.mp4?token=A&expires=1"));
    CHECK(!lumen_token_refresh_url_allowed(
        "https://example.invalid/xrpc/getLiveSegment?streamer=a&seg=1.m4s&sid=s"));
    CHECK(!lumen_token_refresh_url_allowed("https://cdn.invalid/b.mp4?token=A"));
    CHECK(!lumen_token_refresh_url_allowed("https://cdn.invalid/b.mp4?expires=1"));
    CHECK(!lumen_token_refresh_url_allowed("https://cdn.invalid/b.mp4?token=&expires=1"));
    CHECK(!lumen_token_refresh_url_allowed(
        "https://cdn.invalid/b.mp4?notoken=A&expires=1"));
}

/* Pure retry-policy checks; no player, socket or decoder is involved. */
static void
test_live_retry_policy(void)
{
    CHECK(lumen_playback_retry_delay_ms(1, 0, true) == 1000);
    CHECK(lumen_playback_retry_delay_ms(2, 404, true) == 2000);
    CHECK(lumen_playback_retry_delay_ms(3, 500, true) == 4000);
    CHECK(lumen_playback_retry_delay_ms(4, 503, true) == 8000);
    CHECK(lumen_playback_retry_delay_ms(5, 0, true) == LUMEN_PLAYBACK_WAIT_MAX_MS);

    CHECK(lumen_playback_retry_delay_ms(1, 0, false) == 0);
    CHECK(lumen_playback_retry_delay_ms(0, 0, true) == 0);
    CHECK(lumen_playback_retry_delay_ms(1, 200, true) == 0);
    CHECK(lumen_playback_retry_delay_ms(1, 400, true) == 0);
    CHECK(lumen_playback_retry_delay_ms(1, 401, true) == 0);
    CHECK(lumen_playback_retry_delay_ms(1, 403, true) == 0);
    CHECK(lumen_playback_retry_delay_ms(1, 409, true) == 0);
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
   char overlong[5000];
   int prefix = snprintf(overlong, sizeof(overlong), "#EXTM3U\n");
   memset(overlong + prefix, 'x', 4500);
   overlong[prefix + 4500] = '\0';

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

/* Synthetic URLs only. The signed-looking values are obviously fake. */
static void
test_url_redaction(void)
{
   char out[256];
   lumen_redact_url("https://cdn.example.invalid/blobs/a.mp4?token=SYNTHETIC&x=1", out, sizeof(out));
   CHECK_STR(out, "https://cdn.example.invalid/blobs/a.mp4[query]");
   lumen_redact_url("https://user:SYNTHETIC@example.invalid/xrpc/x?sid=SYNTHETIC#frag", out, sizeof(out));
   CHECK_STR(out, "https://example.invalid/xrpc/x[query]");
   lumen_redact_url("https://example.invalid", out, sizeof(out));
   CHECK_STR(out, "https://example.invalid");
   lumen_redact_url(NULL, out, sizeof(out));
   CHECK_STR(out, "(null)");
   lumen_redact_url("https://example.invalid/a/very/long/path", out, 12);
   CHECK(strlen(out) < 12);
   CHECK(lumen_redact_url("x", NULL, 0) == 0);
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

   /* An empty page with a new cursor keeps paging from there. */
   lumen_video_list_clear(&dst);
   snprintf(dst.cursor, sizeof(dst.cursor), "%s", "synthetic-cursor-0");
   lumen_video_list_clear(&page);
   snprintf(page.cursor, sizeof(page.cursor), "%s", "synthetic-cursor-2");
   CHECK(lumen_video_list_append(&dst, &page) == 0);
   CHECK_STR(dst.cursor, "synthetic-cursor-2");

   /* The same cursor again would never advance, so paging ends. */
   CHECK(lumen_video_list_append(&dst, &page) == 0);
   CHECK_STR(dst.cursor, "");
   CHECK(lumen_video_list_append(NULL, &page) == 0);
   CHECK(lumen_video_list_append(&dst, NULL) == 0);
}

static void
set_synthetic_video(lumen_video *video, const char *cid, const char *uri)
{
   memset(video, 0, sizeof(*video));
   snprintf(video->cid, sizeof(video->cid), "%s", cid ? cid : "");
   snprintf(video->uri, sizeof(video->uri), "%s", uri ? uri : "");
}

/* Synthetic fixtures only: a paged list refreshed with a new first page. */
static void
test_video_refresh_merge(void)
{
   static lumen_video_list list;
   static lumen_video_list page;

   lumen_video_list_clear(&list);
   set_synthetic_video(&list.items[0], "keep", "");
   set_synthetic_video(&list.items[1], "old", "");
   list.count = 2;
   snprintf(list.cursor, sizeof(list.cursor), "%s", "synthetic-page-2");

   lumen_video_list_clear(&page);
   set_synthetic_video(&page.items[0], "new1", "");
   set_synthetic_video(&page.items[1], "keep", "");
   set_synthetic_video(&page.items[2], "new2", "");
   page.count = 3;
   snprintf(page.cursor, sizeof(page.cursor), "%s", "synthetic-fresh-cursor");

   CHECK(lumen_video_list_merge_first_page(&list, &page) == 2);
   CHECK(list.count == 4);
   CHECK_STR(list.items[0].cid, "new1");
   CHECK_STR(list.items[1].cid, "new2");
   CHECK_STR(list.items[2].cid, "keep");
   CHECK_STR(list.items[3].cid, "old");
   /* The extra pages and their cursor survive the refresh. */
   CHECK_STR(list.cursor, "synthetic-page-2");

   /* A repeated refresh of the same page inserts nothing and keeps order. */
   CHECK(lumen_video_list_merge_first_page(&list, &page) == 0);
   CHECK(list.count == 4);
   CHECK_STR(list.items[0].cid, "new1");
   CHECK_STR(list.items[1].cid, "new2");

   /* A video without a cid is matched by uri when the uri is known. */
   lumen_video_list_clear(&list);
   set_synthetic_video(&list.items[0], "", "synthetic:uri:keep");
   list.count = 1;
   snprintf(list.cursor, sizeof(list.cursor), "%s", "synthetic-page-3");
   lumen_video_list_clear(&page);
   set_synthetic_video(&page.items[0], "", "synthetic:uri:keep");
   page.count = 1;
   CHECK(lumen_video_list_merge_first_page(&list, &page) == 0);
   CHECK(list.count == 1);
   CHECK_STR(list.cursor, "synthetic-page-3");

   /* With no identity at all, do not hide a possibly distinct video. */
   lumen_video_list_clear(&list);
   lumen_video_list_clear(&page);
   set_synthetic_video(&page.items[0], "", "");
   page.count = 1;
   CHECK(lumen_video_list_merge_first_page(&list, &page) == 1);
   CHECK(list.count == 1);

   /* A full list stays bounded; the extra pages are evicted from the tail. */
   lumen_video_list_clear(&list);
   for (size_t i = 0; i < LUMEN_MAX_VIDEOS; i++) {
      char cid[16];
      snprintf(cid, sizeof(cid), "old%zu", i);
      set_synthetic_video(&list.items[i], cid, "");
   }
   list.count = LUMEN_MAX_VIDEOS;
   snprintf(list.cursor, sizeof(list.cursor), "%s", "synthetic-page-4");
   lumen_video_list_clear(&page);
   for (size_t i = 0; i < LUMEN_VIDEO_PAGE_SIZE; i++) {
      char cid[16];
      snprintf(cid, sizeof(cid), "fresh%zu", i);
      set_synthetic_video(&page.items[i], cid, "");
   }
   page.count = LUMEN_VIDEO_PAGE_SIZE;
   CHECK(lumen_video_list_merge_first_page(&list, &page) ==
         LUMEN_VIDEO_PAGE_SIZE);
   CHECK(list.count == LUMEN_MAX_VIDEOS);
   CHECK_STR(list.items[0].cid, "fresh0");
   char last_fresh[16];
   snprintf(last_fresh, sizeof(last_fresh), "fresh%zu",
            (size_t) (LUMEN_VIDEO_PAGE_SIZE - 1));
   CHECK_STR(list.items[LUMEN_VIDEO_PAGE_SIZE - 1].cid, last_fresh);
   CHECK_STR(list.items[LUMEN_VIDEO_PAGE_SIZE].cid, "old0");
   CHECK_STR(list.cursor, "synthetic-page-4");

   CHECK(lumen_video_list_merge_first_page(NULL, &page) == 0);
   CHECK(lumen_video_list_merge_first_page(&list, NULL) == 0);
   CHECK(list.count == LUMEN_MAX_VIDEOS);
   lumen_video_list_clear(&page);
   snprintf(page.cursor, sizeof(page.cursor), "%s", "synthetic-fresh-cursor");
   CHECK(lumen_video_list_merge_first_page(&list, &page) == 0);
   CHECK_STR(list.cursor, "synthetic-page-4");
}

/* Synthetic URL fixtures only; no live endpoint is contacted. */
static void
test_api_base_url_safety(void)
{
    char buf[192];

    CHECK(lumen_api_base_url_is_safe("https://stream.place", sizeof(buf)));
    CHECK(lumen_api_base_url_is_safe("https://example.invalid/base/path", sizeof(buf)));
    CHECK(lumen_api_base_url_is_safe("https://stream.place:8443", sizeof(buf)));
    CHECK(!lumen_api_base_url_is_safe("http://stream.place", sizeof(buf)));
    CHECK(!lumen_api_base_url_is_safe("https://", sizeof(buf)));
    CHECK(!lumen_api_base_url_is_safe("https://user:pass@stream.place", sizeof(buf)));
    CHECK(!lumen_api_base_url_is_safe("https://stream.place?token=abc", sizeof(buf)));
    CHECK(!lumen_api_base_url_is_safe("https://stream.place/#token", sizeof(buf)));
    CHECK(!lumen_api_base_url_is_safe("https://stream.place/a b", sizeof(buf)));
    CHECK(!lumen_api_base_url_is_safe("https://stream.place/a\tb", sizeof(buf)));
    CHECK(!lumen_api_base_url_is_safe("https://stream.place\\evil", sizeof(buf)));
    CHECK(!lumen_api_base_url_is_safe("https://stream.place", 8));
    CHECK(!lumen_api_base_url_is_safe(NULL, sizeof(buf)));
    CHECK(!lumen_api_base_url_is_safe("https://stream.place", 0));
}

/* Synthetic URL fixtures only; no endpoint is contacted. */
static void
test_api_url_join(void)
{
    char url[192];

    CHECK(lumen_api_join_url("https://stream.place", "/api/healthz",
                             url, sizeof(url)));
    CHECK_STR(url, "https://stream.place/api/healthz");
    CHECK(lumen_api_join_url("https://stream.place/", "/api/healthz",
                             url, sizeof(url)));
    CHECK_STR(url, "https://stream.place/api/healthz");
    CHECK(lumen_api_join_url("https://example.invalid/prefix", "/api/healthz",
                             url, sizeof(url)));
    CHECK_STR(url, "https://example.invalid/prefix/api/healthz");
    CHECK(lumen_api_join_url("https://example.invalid/prefix///", "/api/healthz",
                             url, sizeof(url)));
    CHECK_STR(url, "https://example.invalid/prefix/api/healthz");

    CHECK(!lumen_api_join_url("http://stream.place", "/api/healthz",
                              url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://user:pass@stream.place", "/api/healthz",
                              url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place?token=abc", "/api/healthz",
                              url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place/#token", "/api/healthz",
                              url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place/a b", "/api/healthz",
                              url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place\\evil", "/api/healthz",
                              url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place", "api/healthz",
                              url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place", "/api?healthz",
                              url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place", "/api#healthz",
                              url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place", "/api healthz",
                              url, sizeof(url)));
    CHECK(!lumen_api_join_url(NULL, "/api/healthz", url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place", NULL, url, sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place", "/api/healthz", NULL,
                              sizeof(url)));
    CHECK(!lumen_api_join_url("https://stream.place", "/api/healthz", url, 0));

    char tiny[8];
    CHECK(!lumen_api_join_url("https://stream.place", "/api/healthz",
                              tiny, sizeof(tiny)));
}

/* Synthetic creator fixtures only; these URLs use example.invalid or the
 * documented Stream.place XRPC path, not live responses. */
static void
test_profile_card_urls(void)
{
   char url[LUMEN_URL_MAX];

   CHECK(lumen_api_profile_card_url("https://stream.place", "alice.test", url,
                                    sizeof(url)));
   CHECK_STR(url, "https://stream.place/xrpc/place.stream.live.getProfileCard"
                  "?id=alice.test");

   CHECK(lumen_api_profile_card_url("https://stream.place/", "did:plc:alice", url,
                                    sizeof(url)));
   CHECK_STR(url, "https://stream.place/xrpc/place.stream.live.getProfileCard"
                  "?id=did%3Aplc%3Aalice");

   CHECK(lumen_api_profile_card_url("https://example.invalid/base/", "a b&c", url,
                                    sizeof(url)));
   CHECK_STR(url, "https://example.invalid/base/xrpc/place.stream.live.getProfileCard"
                  "?id=a%20b%26c");

   CHECK(!lumen_api_profile_card_url("http://stream.place", "alice.test", url,
                                     sizeof(url)));
   CHECK(!lumen_api_profile_card_url("https://user:pass@stream.place", "alice.test",
                                     url, sizeof(url)));
   CHECK(!lumen_api_profile_card_url("https://stream.place?token=abc", "alice.test",
                                     url, sizeof(url)));
   CHECK(!lumen_api_profile_card_url("https://stream.place/#token", "alice.test",
                                     url, sizeof(url)));
   CHECK(!lumen_api_profile_card_url("https://stream.place/a b", "alice.test",
                                     url, sizeof(url)));
   CHECK(!lumen_api_profile_card_url("https://stream.place\\evil", "alice.test",
                                     url, sizeof(url)));
   CHECK(!lumen_api_profile_card_url("https://stream.place", "", url, sizeof(url)));
   CHECK(!lumen_api_profile_card_url("https://stream.place", "alice.test", url, 32));
   CHECK(!lumen_api_profile_card_url(NULL, "alice.test", url, sizeof(url)));
   CHECK(!lumen_api_profile_card_url("https://stream.place", "alice.test", NULL,
                                     sizeof(url)));

   lumen_creator_list list;
   lumen_creator_list_clear(&list);
   list.count = 4;
   snprintf(list.items[0].handle, sizeof(list.items[0].handle), "%s", "alice.test");
   snprintf(list.items[0].avatar, sizeof(list.items[0].avatar), "%s", "bafy-blob");
   snprintf(list.items[1].handle, sizeof(list.items[1].handle), "%s", "bob.test");
   snprintf(list.items[1].avatar, sizeof(list.items[1].avatar), "%s",
            "https://example.invalid/existing.png");
   snprintf(list.items[2].handle, sizeof(list.items[2].handle), "%s", "carol.test");
   snprintf(list.items[3].did, sizeof(list.items[3].did), "%s", "did:plc:dave");

   CHECK(lumen_api_use_profile_cards(&list, "https://stream.place") == 3);
   CHECK_STR(list.items[0].avatar,
             "https://stream.place/xrpc/place.stream.live.getProfileCard?id=alice.test");
   CHECK_STR(list.items[1].avatar, "https://example.invalid/existing.png");
   CHECK_STR(list.items[2].avatar,
             "https://stream.place/xrpc/place.stream.live.getProfileCard?id=carol.test");
   CHECK_STR(list.items[3].avatar,
             "https://stream.place/xrpc/place.stream.live.getProfileCard?id=did%3Aplc%3Adave");

   /* A second pass does not overwrite the generated URLs. */
   CHECK(lumen_api_use_profile_cards(&list, "https://stream.place") == 0);
   CHECK(lumen_api_use_profile_cards(NULL, "https://stream.place") == 0);
   CHECK(lumen_api_use_profile_cards(&list, NULL) == 0);
}

/* Synthetic identifiers only. These check the source-derived URL shapes; no
 * image was fetched, so no claim is made about a live host or target device. */
static void
test_thumbnail_sources(void)
{
   char url[LUMEN_URL_MAX];

   CHECK(lumen_video_thumbnail_url("did:plc:alice", "bafy-thumb", url, sizeof(url)));
   CHECK_STR(url, "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:alice/"
                  "bafy-thumb@jpeg");

   CHECK(lumen_video_thumbnail_url("did:plc:alice", "a b/c", url, sizeof(url)));
   CHECK_STR(url, "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:alice/"
                  "a%20b%2Fc@jpeg");

   CHECK(!lumen_video_thumbnail_url("", "bafy-thumb", url, sizeof(url)));
   CHECK(!lumen_video_thumbnail_url("did:plc:alice", "", url, sizeof(url)));
   CHECK(!lumen_video_thumbnail_url("did:plc:alice", "bafy-thumb", NULL, sizeof(url)));
   char tiny[16];
   CHECK(!lumen_video_thumbnail_url("did:plc:alice", "bafy-thumb", tiny, sizeof(tiny)));

   CHECK(lumen_live_thumbnail_url("https://stream.place/base/", "alice.test",
                                  123456, url, sizeof(url)));
   CHECK_STR(url, "https://stream.place/base/api/playback/alice.test/"
                  "stream.jpg?ts=123456");
   CHECK(lumen_live_thumbnail_url("https://stream.place", "did:plc:dave", 7,
                                  url, sizeof(url)));
   CHECK_STR(url, "https://stream.place/api/playback/did:plc:dave/stream.jpg?ts=7");
   CHECK(!lumen_live_thumbnail_url("http://stream.place", "alice.test", 1,
                                   url, sizeof(url)));
   CHECK(!lumen_live_thumbnail_url("https://stream.place?x=1", "alice.test", 1,
                                   url, sizeof(url)));
   CHECK(!lumen_live_thumbnail_url("https://stream.place", "", 1,
                                   url, sizeof(url)));
   CHECK(!lumen_live_thumbnail_url("https://stream.place", "alice.test", 1,
                                   url, 32));

   lumen_stream_list streams;
   lumen_stream_list_clear(&streams);
   streams.count = 3;
   snprintf(streams.items[0].creator_handle, sizeof(streams.items[0].creator_handle),
            "%s", "alice.test");
   snprintf(streams.items[0].thumbnail, sizeof(streams.items[0].thumbnail), "%s",
            "https://cdn.stream.place/thumb/stale");
   snprintf(streams.items[1].creator_did, sizeof(streams.items[1].creator_did), "%s",
            "did:plc:dave");
   snprintf(streams.items[2].creator_handle, sizeof(streams.items[2].creator_handle),
            "%s", "carol.test");

   CHECK(lumen_api_use_live_thumbnails(&streams, "https://stream.place", 99) == 3);
   CHECK_STR(streams.items[0].thumbnail,
             "https://stream.place/api/playback/alice.test/stream.jpg?ts=99");
   CHECK_STR(streams.items[1].thumbnail,
             "https://stream.place/api/playback/did:plc:dave/stream.jpg?ts=99");
   CHECK_STR(streams.items[2].thumbnail,
             "https://stream.place/api/playback/carol.test/stream.jpg?ts=99");
   CHECK(lumen_api_use_live_thumbnails(NULL, "https://stream.place", 99) == 0);
   CHECK(lumen_api_use_live_thumbnails(&streams, NULL, 99) == 0);
}

/* UI helpers are synthetic geometry checks, not claims about a rendered frame. */
static bool
measure_chars(void *ctx, const char *text, int *width)
{
    int unit = *(int *) ctx;
    if (!text || !width) return false;
    int count = 0;
    for (const unsigned char *p = (const unsigned char *) text; *p; p++) {
        if ((*p & 0xC0) != 0x80) count++;
    }
    *width = count * unit;
    return true;
}

typedef struct {
    int unit;
    int calls;
} counting_measure;

static bool
measure_counted(void *ctx, const char *text, int *width)
{
    counting_measure *state = ctx;
    if (!state || !text || !width) return false;
    state->calls++;
    return measure_chars(&state->unit, text, width);
}

/* Deliberately non-monotonic: only a four-codepoint prefix + ellipsis fits. */
static bool
measure_spiky(void *ctx, const char *text, int *width)
{
    counting_measure *state = ctx;
    if (!measure_counted(ctx, text, width)) return false;
    int count = *width / state->unit;
    *width = count == 4 ? state->unit : state->unit * 100;
    return true;
}

static void
test_ellipsize_measure_calls(void)
{
    char text[161];
    char out[160];
    char expected[160];
    memset(text, 'a', sizeof(text) - 1);
    text[sizeof(text) - 1] = '\0';
    memset(expected, 'a', 79);
    memcpy(expected + 79, "\xE2\x80\xA6", 3);
    expected[82] = '\0';

    counting_measure counted = {10, 0};
    CHECK(lumen_layout_ellipsize(text, 805, measure_counted, &counted,
                                 out, sizeof(out)));
    CHECK_STR(out, expected);
    CHECK(counted.calls <= 10);

    counting_measure spiky = {10, 0};
    CHECK(lumen_layout_ellipsize(text, 40, measure_spiky, &spiky,
                                 out, sizeof(out)));
    CHECK(out[0] == '\0');
    CHECK(spiky.calls <= 10);
}

static void
test_nav_direction(void)
{
   CHECK(lumen_layout_nav_direction(false, false) == 0);
   CHECK(lumen_layout_nav_direction(true, true) == 0);
   CHECK(lumen_layout_nav_direction(true, false) == -1);
   CHECK(lumen_layout_nav_direction(false, true) == 1);
}

static void
test_ui_layout(void)
{
    CHECK(lumen_layout_visible_rows(720, 152, 56) == 4);
    CHECK(lumen_layout_visible_rows(480, 88, 52) == 2);
    CHECK(lumen_layout_visible_rows(480, 118, 52) == 2);
    CHECK(lumen_layout_visible_rows(200, 118, 52) == 1);

    CHECK(lumen_layout_row_at(87, 88, 2) == -1);
    CHECK(lumen_layout_row_at(88, 88, 2) == 0);
    CHECK(lumen_layout_row_at(195, 88, 2) == 0);
    CHECK(lumen_layout_row_at(196, 88, 2) == -1);
    CHECK(lumen_layout_row_at(210, 88, 2) == 1);
    CHECK(lumen_layout_row_at(317, 88, 2) == 1);
    CHECK(lumen_layout_row_at(318, 88, 2) == -1);

    /* L/R continues from the section being watched, even inside the player. */
    CHECK(lumen_layout_next_nav(LUMEN_NAV_VIDEOS, LUMEN_NAV_VIDEOS, 1) ==
          LUMEN_NAV_CREATORS);
    CHECK(lumen_layout_next_nav(LUMEN_NAV_PLAYER, LUMEN_NAV_VIDEOS, 1) ==
          LUMEN_NAV_CREATORS);
    CHECK(lumen_layout_next_nav(LUMEN_NAV_PLAYER, LUMEN_NAV_VIDEOS, -1) ==
          LUMEN_NAV_LIVE);
    CHECK(lumen_layout_next_nav(LUMEN_NAV_PLAYER, LUMEN_NAV_PLAYER, 1) ==
          LUMEN_NAV_LIVE);
    CHECK(lumen_layout_next_nav(LUMEN_NAV_SETTINGS, LUMEN_NAV_SETTINGS, 1) ==
          LUMEN_NAV_DISCOVER);
    CHECK(lumen_layout_next_nav(LUMEN_NAV_DISCOVER, LUMEN_NAV_DISCOVER, -1) ==
          LUMEN_NAV_SETTINGS);

    /* The keyboard is drawn on both screens and owns their hint bars while
     * open, so a TV-opened keyboard is never an invisible input grab. */
    CHECK(!lumen_layout_keyboard_hints_active(true, false));
    CHECK(lumen_layout_keyboard_hints_active(true, true));
    CHECK(!lumen_layout_keyboard_hints_active(false, false));
    CHECK(lumen_layout_keyboard_hints_active(false, true));

    /* Reopened keyboards start at the first character, not stale Close focus. */
    int kb_page = 2;
    int kb_row = LUMEN_UI_KB_ACTION_ROW;
    int kb_col = 2;
    lumen_layout_kb_reset(&kb_page, &kb_row, &kb_col);
    CHECK(kb_page == 0 && kb_row == 0 && kb_col == 0);
    kb_row = LUMEN_UI_KB_ACTION_ROW;
    lumen_layout_kb_reset(NULL, &kb_row, NULL);
    CHECK(kb_row == 0);

    /* Dynamic titles fit the header area instead of running over the cards. */
    CHECK(lumen_layout_header_width(true, LUMEN_UI_TV_WIDTH) ==
          LUMEN_UI_TV_WIDTH - (LUMEN_UI_SIDEBAR_W + 42) - 42);
    CHECK(lumen_layout_header_width(false, LUMEN_UI_DRC_WIDTH) ==
          LUMEN_UI_DRC_WIDTH - LUMEN_UI_DRC_MARGIN * 2);
    CHECK(lumen_layout_header_width(true, 1) == 1);

    /* Content cards use the same x/width on browse and settings screens. */
    CHECK(lumen_layout_content_x(true) == LUMEN_UI_SIDEBAR_W + 42);
    CHECK(lumen_layout_content_x(false) == 20);
    CHECK(lumen_layout_content_width(true, LUMEN_UI_TV_WIDTH) ==
          LUMEN_UI_TV_WIDTH - (LUMEN_UI_SIDEBAR_W + 42) - 42);
    CHECK(lumen_layout_content_width(false, LUMEN_UI_DRC_WIDTH) ==
          LUMEN_UI_DRC_WIDTH - 40);
    CHECK(lumen_layout_content_width(true, 1) == 1);

    /* TV sidebar hints must finish above the global hint bar, in order. */
    lumen_ui_rect hint_bar = lumen_layout_hint_bar(LUMEN_UI_TV_WIDTH, LUMEN_UI_TV_HEIGHT);
    CHECK(hint_bar.y == LUMEN_UI_TV_HEIGHT - LUMEN_UI_HINT_BAR_H);
    CHECK(hint_bar.h == LUMEN_UI_HINT_BAR_H);
    CHECK(hint_bar.y + hint_bar.h == LUMEN_UI_TV_HEIGHT);
    CHECK(LUMEN_UI_HINT_TEXT_OFFSET < LUMEN_UI_HINT_BAR_H);
    lumen_ui_rect hint_top = lumen_layout_tv_sidebar_hint(LUMEN_UI_TV_HEIGHT, 0);
    lumen_ui_rect hint_bottom = lumen_layout_tv_sidebar_hint(LUMEN_UI_TV_HEIGHT, 1);
    CHECK(hint_top.h > 0 && hint_bottom.h > 0);
    CHECK(hint_top.y + hint_top.h <= hint_bottom.y);
    CHECK(hint_bottom.y + hint_bottom.h <=
          hint_bar.y - LUMEN_UI_TV_SIDEBAR_HINT_BOTTOM_GAP);
    CHECK(hint_top.x == LUMEN_UI_TV_SIDEBAR_HINT_X);
    CHECK(hint_top.x + hint_top.w <= LUMEN_UI_SIDEBAR_W);
    CHECK(lumen_layout_tv_sidebar_hint(LUMEN_UI_TV_HEIGHT, -1).h == 0);
    CHECK(lumen_layout_tv_sidebar_hint(LUMEN_UI_TV_HEIGHT,
                                       LUMEN_UI_TV_SIDEBAR_HINT_ROWS).h == 0);
    CHECK(lumen_layout_hint_bar(0, LUMEN_UI_TV_HEIGHT).h == 0);

    /* The status pill must not cover TV sidebar hints; DRC keeps its existing
     * placement and dedicated keyboard row. */
    lumen_ui_rect tv_pill = lumen_layout_status_pill(true, LUMEN_UI_TV_WIDTH,
                                                     LUMEN_UI_TV_HEIGHT, false);
    CHECK(tv_pill.w > 0 && tv_pill.h > 0);
    CHECK(tv_pill.x >= LUMEN_UI_SIDEBAR_W);
    CHECK(tv_pill.x + tv_pill.w <=
          LUMEN_UI_TV_WIDTH - LUMEN_UI_TV_STATUS_RIGHT);
    CHECK(tv_pill.x >= hint_top.x + hint_top.w);
    CHECK(tv_pill.x >= hint_bottom.x + hint_bottom.w);
    CHECK(tv_pill.y == LUMEN_UI_TV_HEIGHT - LUMEN_UI_STATUS_Y_OFFSET);
    CHECK(tv_pill.h == LUMEN_UI_STATUS_H);
    CHECK(lumen_layout_status_pill(true, LUMEN_UI_TV_WIDTH, LUMEN_UI_TV_HEIGHT,
                                   true)
              .y == tv_pill.y);

    lumen_ui_rect drc_pill = lumen_layout_status_pill(false, LUMEN_UI_DRC_WIDTH,
                                                      LUMEN_UI_DRC_HEIGHT, false);
    CHECK(drc_pill.x == LUMEN_UI_DRC_MARGIN);
    CHECK(drc_pill.w == LUMEN_UI_DRC_WIDTH - LUMEN_UI_DRC_MARGIN * 2);
    CHECK(drc_pill.y == LUMEN_UI_DRC_HEIGHT - LUMEN_UI_STATUS_Y_OFFSET);
    CHECK(drc_pill.h == LUMEN_UI_STATUS_DRC_H);
    lumen_ui_rect kb_pill = lumen_layout_status_pill(false, LUMEN_UI_DRC_WIDTH,
                                                     LUMEN_UI_DRC_HEIGHT, true);
    CHECK(kb_pill.y == LUMEN_UI_KB_MESSAGE_Y && kb_pill.h == LUMEN_UI_KB_MESSAGE_H);
    CHECK(lumen_layout_status_pill(false, 0, LUMEN_UI_DRC_HEIGHT, false).w == 0);

    /* Shared search/header geometry must stay clear of the first result row. */
    lumen_ui_rect tv_search = lumen_layout_search_rect(true);
    CHECK(tv_search.x == LUMEN_UI_SIDEBAR_W + 42 && tv_search.y == 122);
    CHECK(tv_search.y + tv_search.h <= lumen_layout_list_top(true, true));
    CHECK(lumen_layout_list_top(true, false) == LUMEN_UI_TV_LIST_TOP);
    CHECK(lumen_layout_list_top(true, true) == LUMEN_UI_TV_CREATOR_LIST_TOP);
    CHECK(lumen_layout_visible_rows(LUMEN_UI_TV_HEIGHT,
                                    lumen_layout_list_top(true, true),
                                    LUMEN_UI_TV_FOOTER) >= 2);

    lumen_ui_rect drc_search = lumen_layout_search_rect(false);
    CHECK(drc_search.x == LUMEN_UI_DRC_SEARCH_X && drc_search.w == 814);
    CHECK(drc_search.y + drc_search.h <= lumen_layout_list_top(false, true));
    CHECK(LUMEN_UI_DRC_HEADER_Y + LUMEN_UI_DRC_HEADER_TITLE_H <=
          lumen_layout_list_top(false, false));
    CHECK(lumen_layout_list_top(false, true) == LUMEN_UI_DRC_LIST_TOP);
    CHECK(lumen_layout_visible_rows(LUMEN_UI_DRC_HEIGHT,
                                    lumen_layout_list_top(false, false),
                                    LUMEN_UI_DRC_FOOTER) >= 2);

    int tx = -1;
    int ty = -1;
    /* input.c converts normalised SDL coordinates to pixels before calling. */
    CHECK(lumen_layout_clamp_touch(427.0f, 240.0f, LUMEN_UI_DRC_WIDTH,
                                   LUMEN_UI_DRC_HEIGHT, &tx, &ty));
    CHECK(tx == 427 && ty == 240);
    CHECK(lumen_layout_clamp_touch(-1.0f, 481.0f, LUMEN_UI_DRC_WIDTH,
                                   LUMEN_UI_DRC_HEIGHT, &tx, &ty));
    CHECK(tx == 0 && ty == 479);
    CHECK(lumen_layout_clamp_touch(1.0e9f, -1.0e9f, LUMEN_UI_DRC_WIDTH,
                                   LUMEN_UI_DRC_HEIGHT, &tx, &ty));
    CHECK(tx == 853 && ty == 0);
    CHECK(!lumen_layout_clamp_touch(0.0f, 0.0f, 0, LUMEN_UI_DRC_HEIGHT, &tx, &ty));
    CHECK(!lumen_layout_clamp_touch(0.0f, 0.0f, LUMEN_UI_DRC_WIDTH,
                                    LUMEN_UI_DRC_HEIGHT, NULL, &ty));

    CHECK(lumen_layout_video_visible(false, false));
    CHECK(lumen_layout_video_visible(false, true));
    CHECK(lumen_layout_video_visible(true, false));
    CHECK(!lumen_layout_video_visible(true, true));

    for (int i = 0; i < LUMEN_UI_SETTINGS_ADJUSTABLE_ROWS; i++) {
        CHECK(lumen_layout_settings_adjustable(i));
    }
    for (int i = LUMEN_UI_SETTINGS_ADJUSTABLE_ROWS; i < LUMEN_UI_SETTINGS_ROWS; i++) {
        CHECK(!lumen_layout_settings_adjustable(i));
    }
    CHECK(!lumen_layout_settings_adjustable(-1));
    CHECK(!lumen_layout_settings_adjustable(LUMEN_UI_SETTINGS_ROWS));

    lumen_ui_rect setting_row = {100, 200, 600, LUMEN_UI_CARD_H};
    CHECK(lumen_layout_settings_touch_direction(100, setting_row, 0) == -1);
    CHECK(lumen_layout_settings_touch_direction(399, setting_row, 0) == -1);
    CHECK(lumen_layout_settings_touch_direction(400, setting_row, 0) == 1);
    CHECK(lumen_layout_settings_touch_direction(699, setting_row, 0) == 1);
    CHECK(lumen_layout_settings_touch_direction(700, setting_row, 0) == 0);
    CHECK(lumen_layout_settings_touch_direction(150, setting_row, 5) == -1);
    CHECK(lumen_layout_settings_touch_direction(650, setting_row, 5) == 1);
    CHECK(lumen_layout_settings_touch_direction(99, setting_row, 0) == 0);

    lumen_ui_rect tab = lumen_layout_tab_rect(2);
    CHECK(tab.x == 338 && tab.y == 8 && tab.w == 150);
    CHECK(lumen_layout_tab_at(tab.x + tab.w / 2, tab.y + tab.h / 2) == 2);
    CHECK(lumen_layout_tab_at(tab.x - 5, tab.y + 4) == -1);
    CHECK(lumen_layout_tab_at(tab.x + 4, 4) == -1);
    CHECK(lumen_layout_tab_at(tab.x + 4, 8 + LUMEN_UI_TAB_H) == -1);
    CHECK(lumen_layout_tab_at(tab.x + 4, tab.y + tab.h) == -1);
    CHECK(lumen_layout_tab_at(807, 20) == 4);
    CHECK(lumen_layout_tab_at(808, 20) == -1);

    lumen_ui_rect page = lumen_layout_kb_page_rect(1);
    CHECK(lumen_layout_kb_page_at(page.x + 2, page.y + 2) == 1);
    CHECK(lumen_layout_kb_page_at(page.x + page.w, page.y + 2) == -1);

    int row = -1;
    int col = -1;
    lumen_ui_rect key = lumen_layout_kb_key_rect(4, 9);
    CHECK(lumen_layout_kb_key_at(key.x + 4, key.y + 4, &row, &col));
    CHECK(row == 4 && col == 9);
    CHECK(!lumen_layout_kb_key_at(key.x + key.w, key.y + 4, &row, &col));
    CHECK(!lumen_layout_kb_key_at(36, 370, &row, &col));

    lumen_ui_rect action = lumen_layout_kb_action_rect(2);
    CHECK(lumen_layout_kb_action_at(action.x + 4, action.y + 4) == 2);
    CHECK(lumen_layout_kb_action_at(action.x + action.w, action.y + 4) == -1);
    CHECK(action.y + action.h <= LUMEN_UI_KB_MESSAGE_Y);
    CHECK(LUMEN_UI_KB_MESSAGE_Y + LUMEN_UI_KB_MESSAGE_H < 436); /* hint bar */

    char initials[3] = {0};
    lumen_layout_initials("@alice.test", initials, sizeof(initials));
    CHECK_STR(initials, "AT");
    lumen_layout_initials("bob", initials, sizeof(initials));
    CHECK_STR(initials, "B");
    lumen_layout_initials("  carol_2", initials, sizeof(initials));
    CHECK_STR(initials, "C2");
    lumen_layout_initials("", initials, sizeof(initials));
    CHECK_STR(initials, "?");
    lumen_layout_initials(NULL, initials, sizeof(initials));
    CHECK_STR(initials, "?");
    char short_initials[2] = {'x', 'x'};
    lumen_layout_initials("@alice.test", short_initials, sizeof(short_initials));
    CHECK_STR(short_initials, "A");
    char unicode_initials[9] = {0};
    lumen_layout_initials("éclair", unicode_initials, sizeof(unicode_initials));
    CHECK_STR(unicode_initials, "é");
    lumen_layout_initials("Émile", unicode_initials, sizeof(unicode_initials));
    CHECK_STR(unicode_initials, "É");
    lumen_layout_initials("日本 語", unicode_initials, sizeof(unicode_initials));
    CHECK_STR(unicode_initials, "日語");
    lumen_layout_initials("éclair", short_initials, sizeof(short_initials));
    CHECK_STR(short_initials, "?");
    lumen_layout_initials("\xC3", unicode_initials, sizeof(unicode_initials));
    CHECK_STR(unicode_initials, "?");

    int unit = 10;
    char out[160];
    CHECK(lumen_layout_ellipsize("abcd", 40, measure_chars, &unit, out, sizeof(out)));
    CHECK_STR(out, "abcd");
    CHECK(lumen_layout_ellipsize("abcdefghij", 65, measure_chars, &unit, out, sizeof(out)));
    CHECK_STR(out, "abcde…");
    CHECK(lumen_layout_ellipsize("abcdefgh", 200, measure_chars, &unit, out, 8));
    CHECK_STR(out, "abcd…");
    CHECK(lumen_layout_ellipsize("abcdef", 5, measure_chars, &unit, out, 5));
    CHECK(out[0] == '\0');
    CHECK(lumen_layout_ellipsize("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 35,
                                 measure_chars, &unit, out, sizeof(out)));
    CHECK_STR(out, "\xC3\xA9\xC3\xA9…");
    CHECK(!lumen_layout_ellipsize(NULL, 40, measure_chars, &unit, out, sizeof(out)));
    CHECK(!lumen_layout_ellipsize("abcd", 40, NULL, &unit, out, sizeof(out)));
    CHECK(!lumen_layout_ellipsize("abcd", 40, measure_chars, &unit, NULL, 0));
}

/* Screen rectangles are synthetic geometry locks, not rendered-frame claims. */
static void
test_screen_geometry(void)
{
    lumen_ui_rect nav0 = lumen_layout_tv_nav_rect(0);
    lumen_ui_rect nav4 = lumen_layout_tv_nav_rect(4);
    CHECK(nav0.x == 18 && nav0.y == 146 && nav0.w == 232 && nav0.h == 54);
    CHECK(nav4.x == 18 && nav4.y == 410 && nav4.w == 232 && nav4.h == 54);
    CHECK(lumen_layout_tv_nav_rect(-1).h == 0);
    CHECK(lumen_layout_tv_nav_rect(LUMEN_NAV_COUNT).h == 0);

    lumen_ui_rect row0 = lumen_layout_list_row_rect(310, 152, 928, 0);
    lumen_ui_rect row1 = lumen_layout_list_row_rect(310, 152, 928, 1);
    CHECK(row0.x == 310 && row0.y == 152 && row0.w == 928 && row0.h == 108);
    CHECK(row1.x == 310 && row1.y == 274 && row1.w == 928 && row1.h == 108);
    CHECK(lumen_layout_list_row_rect(310, 152, 928, -1).h == 0);

    lumen_ui_rect thumb = lumen_layout_card_thumb_rect(row0);
    CHECK(thumb.x == 318 && thumb.y == 160 && thumb.w == 120 && thumb.h == 92);
    CHECK(lumen_layout_card_text_x(row0) == 454);
    CHECK(lumen_layout_card_text_width(row0) == 768);
    CHECK(lumen_layout_card_text_y(row0, 0) == 164);
    CHECK(lumen_layout_card_text_y(row0, 1) == 196);
    CHECK(lumen_layout_card_text_y(row0, 2) == 224);
    CHECK(lumen_layout_card_text_y(row0, -1) == -1);
    CHECK(lumen_layout_card_text_y(row0, LUMEN_UI_CARD_TEXT_ROWS) == -1);

    lumen_ui_rect panel = lumen_layout_kb_panel_rect(LUMEN_UI_DRC_WIDTH,
                                                      LUMEN_UI_DRC_HEIGHT);
    CHECK(panel.x == 20 && panel.y == 16 && panel.w == 814 && panel.h == 420);
    lumen_ui_rect query = lumen_layout_kb_query_rect(LUMEN_UI_DRC_WIDTH);
    CHECK(query.x == 42 && query.y == 62 && query.w == 770 && query.h == 40);
    CHECK(query.y + query.h <= LUMEN_UI_KB_PAGE_Y);
    lumen_ui_rect tv_panel = lumen_layout_kb_panel_rect(LUMEN_UI_TV_WIDTH,
                                                         LUMEN_UI_TV_HEIGHT);
    CHECK(tv_panel.w == 1240 && tv_panel.h == 660);
    CHECK(lumen_layout_kb_query_rect(LUMEN_UI_TV_WIDTH).w == 1196);

    lumen_ui_rect tv_area = lumen_layout_player_area_rect(
        true, LUMEN_UI_TV_WIDTH, LUMEN_UI_TV_HEIGHT);
    CHECK(tv_area.x == 0 && tv_area.y == 0 && tv_area.w == 1280 &&
          tv_area.h == 666);
    lumen_ui_rect tv_footer = lumen_layout_player_footer_rect(tv_area,
                                                              LUMEN_UI_TV_HEIGHT);
    CHECK(tv_footer.y == 666 && tv_footer.w == 1280 && tv_footer.h == 54);

    lumen_ui_rect drc_area = lumen_layout_player_area_rect(
        false, LUMEN_UI_DRC_WIDTH, LUMEN_UI_DRC_HEIGHT);
    CHECK(drc_area.x == 0 && drc_area.y == 0 && drc_area.w == 854 &&
          drc_area.h == 428);
    lumen_ui_rect drc_footer = lumen_layout_player_footer_rect(drc_area,
                                                               LUMEN_UI_DRC_HEIGHT);
    CHECK(drc_footer.y == 428 && drc_footer.w == 854 && drc_footer.h == 52);
}

/* Pure log rotation policy; no files are opened. */
static void
test_log_limits(void)
{
    const size_t cap = LUMEN_LOG_MAX_BYTES;
    CHECK(!lumen_log_rotation_needed(0, 0, cap));
    CHECK(!lumen_log_rotation_needed(cap - 1, 0, cap));
    CHECK(lumen_log_rotation_needed(cap, 0, cap));
    CHECK(lumen_log_rotation_needed(cap - 1, 1, cap));
    CHECK(!lumen_log_rotation_needed(cap - 2, 1, cap));
    CHECK(lumen_log_rotation_needed(0, cap, cap));
    CHECK(lumen_log_rotation_needed(SIZE_MAX, 1, cap));
    CHECK(lumen_log_rotation_needed(0, 0, 0));
}

/* Counter sequencing used by the shared TLS RNG callback. */
static void
test_rng_stream(void)
{
    CHECK(lumen_rng_stream_blocks(0) == 0);
    CHECK(lumen_rng_stream_blocks(1) == 1);
    CHECK(lumen_rng_stream_blocks(LUMEN_RNG_BLOCK_SIZE) == 1);
    CHECK(lumen_rng_stream_blocks(LUMEN_RNG_BLOCK_SIZE + 1) == 2);
    CHECK(lumen_rng_stream_blocks(SIZE_MAX) == SIZE_MAX / LUMEN_RNG_BLOCK_SIZE + 1);

    lumen_rng_stream_reset(NULL, 3);
    CHECK(lumen_rng_stream_next(NULL) == 0);

    lumen_rng_stream stream;
    lumen_rng_stream_reset(&stream, 0);
    for (unsigned int i = 0; i < 64; i++) {
        CHECK(lumen_rng_stream_next(&stream) == i);
    }

    lumen_rng_stream_reset(&stream, UINT32_MAX - 1);
    CHECK(lumen_rng_stream_next(&stream) == UINT32_MAX - 1);
    CHECK(lumen_rng_stream_next(&stream) == UINT32_MAX);
    CHECK(lumen_rng_stream_next(&stream) == 0);

    /* Independent streams must not claim each other's counters. */
    lumen_rng_stream other;
    lumen_rng_stream_reset(&stream, 10);
    lumen_rng_stream_reset(&other, 20);
    CHECK(lumen_rng_stream_next(&stream) == 10);
    CHECK(lumen_rng_stream_next(&other) == 20);
    CHECK(lumen_rng_stream_next(&stream) == 11);
}

/* Pure fit geometry; no textures or renderer are involved. */
static void
test_image_fit(void)
{
    lumen_image_rect dst = {10, 20, 200, 100};
    lumen_image_rect out = {0};
    lumen_image_rect src = {0};

    CHECK(!lumen_image_fit_rect(0, 10, &dst, LUMEN_IMAGE_CONTAIN, &out, &src));
    CHECK(!lumen_image_fit_rect(10, 0, &dst, LUMEN_IMAGE_COVER, &out, &src));
    CHECK(!lumen_image_fit_rect(10, 10, NULL, LUMEN_IMAGE_CONTAIN, &out, &src));
    CHECK(!lumen_image_fit_rect(10, 10, &dst, LUMEN_IMAGE_CONTAIN, NULL, &src));
    CHECK(!lumen_image_fit_rect(10, 10, &dst, LUMEN_IMAGE_CONTAIN, &out, NULL));

    lumen_image_rect empty = {0, 0, 0, 100};
    CHECK(!lumen_image_fit_rect(10, 10, &empty, LUMEN_IMAGE_CONTAIN, &out, &src));

    CHECK(lumen_image_fit_rect(400, 100, &dst, LUMEN_IMAGE_CONTAIN, &out, &src));
    CHECK(out.x == 10);
    CHECK(out.y == 45);
    CHECK(out.w == 200);
    CHECK(out.h == 50);
    CHECK(src.x == 0 && src.y == 0 && src.w == 400 && src.h == 100);

    CHECK(lumen_image_fit_rect(100, 400, &dst, LUMEN_IMAGE_CONTAIN, &out, &src));
    CHECK(out.x == 97);
    CHECK(out.y == 20);
    CHECK(out.w == 25);
    CHECK(out.h == 100);

    CHECK(lumen_image_fit_rect(400, 100, &dst, LUMEN_IMAGE_COVER, &out, &src));
    CHECK(out.x == 10 && out.y == 20);
    CHECK(out.w == 400 && out.h == 100);
    CHECK(src.x == 100 && src.y == 0 && src.w == 200 && src.h == 100);

    CHECK(lumen_image_fit_rect(100, 400, &dst, LUMEN_IMAGE_COVER, &out, &src));
    CHECK(out.w == 200 && out.h == 800);
    CHECK(src.x == 0 && src.y == 175 && src.w == 100 && src.h == 50);
}

/* Pure focus/scroll rules shared by every navigation path. */
static void
test_focus_clamp(void)
{
    int focus = 0;
    int scroll = 0;
    lumen_layout_clamp_focus(NULL, &scroll, 5, 2);
    lumen_layout_clamp_focus(&focus, NULL, 5, 2);

    focus = 7;
    scroll = 4;
    lumen_layout_clamp_focus(&focus, &scroll, 0, 2);
    CHECK(focus == 0);
    CHECK(scroll == 0);

    focus = -3;
    scroll = -2;
    lumen_layout_clamp_focus(&focus, &scroll, 5, 2);
    CHECK(focus == 0);
    CHECK(scroll == 0);

    focus = 9;
    scroll = 2;
    lumen_layout_clamp_focus(&focus, &scroll, 5, 2);
    CHECK(focus == 4);
    CHECK(scroll == 3);

    focus = 1;
    scroll = 4;
    lumen_layout_clamp_focus(&focus, &scroll, 10, 3);
    CHECK(focus == 1);
    CHECK(scroll == 1);

    focus = 8;
    scroll = 1;
    lumen_layout_clamp_focus(&focus, &scroll, 10, 3);
    CHECK(focus == 8);
    CHECK(scroll == 6);

    focus = 9;
    scroll = 9;
    lumen_layout_clamp_focus(&focus, &scroll, 10, 3);
    CHECK(focus == 9);
    CHECK(scroll == 7);

    /* A non-positive viewport still keeps the focused row reachable. */
    focus = 4;
    scroll = 0;
    lumen_layout_clamp_focus(&focus, &scroll, 10, 0);
    CHECK(focus == 4);
    CHECK(scroll == 4);
}

/* Pure cache-victim selection; no SDL textures are created. */
static void
test_text_cache_policy(void)
{
    lumen_text_slot_view slots[4] = {{0}};
    CHECK(lumen_text_cache_victim(NULL, 4, 0) == -1);
    CHECK(lumen_text_cache_victim(slots, 0, 0) == -1);

    /* A free slot wins even when occupied slots are much older. */
    slots[2].occupied = true;
    slots[2].used_at = 1;
    CHECK(lumen_text_cache_victim(slots, 4, 5) == 0);

    slots[0].occupied = true;
    slots[1].occupied = true;
    slots[3].occupied = true;
    slots[0].used_at = 4;
    slots[1].used_at = 1;
    slots[3].used_at = 3;
    CHECK(lumen_text_cache_victim(slots, 4, 5) == 1);

    /* All entries used in this frame: a victim is still available. */
    for (int i = 0; i < 4; i++) {
        slots[i].used_at = 5;
    }
    CHECK(lumen_text_cache_victim(slots, 4, 5) == 0);

    /* Unsigned ages keep a slot from just before wraparound oldest. */
    slots[0].used_at = UINT32_MAX - 1;
    slots[1].used_at = UINT32_MAX;
    slots[2].used_at = 1;
    slots[3].used_at = 2;
    CHECK(lumen_text_cache_victim(slots, 4, 2) == 0);
}

/* Pure thumbnail budget checks; no image bytes or network are involved. */
static void
test_image_limits(void)
{
    CHECK(lumen_image_safe_dimension(360) == 360);
    CHECK(lumen_image_safe_dimension(1) == 1);
    CHECK(lumen_image_safe_dimension(0) == 1);
    CHECK(lumen_image_safe_dimension(-20) == 1);
    CHECK(lumen_image_safe_dimension(100000) == LUMEN_IMAGE_SOURCE_MAX);

    int w = 0;
    int h = 0;
    CHECK(lumen_image_snapshot_dimensions(320, 180, &w, &h));
    CHECK(w == 320);
    CHECK(h == 180);
    /* Rejected snapshots leave the caller's values alone. */
    CHECK(!lumen_image_snapshot_dimensions(0, 180, &w, &h));
    CHECK(!lumen_image_snapshot_dimensions(320, -1, &w, &h));
    CHECK(!lumen_image_snapshot_dimensions(320, 180, NULL, &h));
    CHECK(!lumen_image_snapshot_dimensions(320, 180, &w, NULL));
    CHECK(w == 320);
    CHECK(h == 180);
}

static void
test_video_list_title(void)
{
    char title[320];
    lumen_video_list_title(title, sizeof(title), NULL, false);
    CHECK_STR(title, "Videos");
    lumen_video_list_title(title, sizeof(title), "alice.test", false);
    CHECK_STR(title, "alice.test");
    lumen_video_list_title(title, sizeof(title), NULL, true);
    CHECK_STR(title, "Can't load more (X retries)");
    /* The hint comes first: a long name is what gets clipped. */
    lumen_video_list_title(title, sizeof(title), "alice.test", true);
    CHECK_STR(title, "Can't load more (X retries): alice.test");
}

/* The scheduler reads only the Live and Videos entries, so X on Discover has to
 * mark those. */
static void
test_refresh_request(void)
{
    const uint32_t now = 5000;
    bool ready[LUMEN_TAB_COUNT];
    uint32_t at[LUMEN_TAB_COUNT];
    static const lumen_tab tabs[] = {LUMEN_TAB_DISCOVER, LUMEN_TAB_LIVE,
                                     LUMEN_TAB_VIDEOS};
    for (size_t t = 0; t < 3; t++) {
        for (int i = 0; i < LUMEN_TAB_COUNT; i++) {
            ready[i] = true;
            at[i] = now;
        }
        lumen_refresh_request(tabs[t], ready, at);
        bool live = lumen_refresh_due(ready[LUMEN_TAB_LIVE], at[LUMEN_TAB_LIVE],
                                      now, 60000, 10000);
        bool videos = lumen_refresh_due(ready[LUMEN_TAB_VIDEOS],
                                        at[LUMEN_TAB_VIDEOS], now, 60000, 10000);
        CHECK(live == (tabs[t] != LUMEN_TAB_VIDEOS));
        CHECK(videos == (tabs[t] != LUMEN_TAB_LIVE));
        CHECK(ready[LUMEN_TAB_CREATORS] && ready[LUMEN_TAB_SETTINGS]);
    }
}

/* Synthetic clock values only; no network or wall-clock dependency. */
static void
test_refresh_backoff(void)
{
    const uint32_t refresh = 60000;
    const uint32_t retry = 10000;

    CHECK(lumen_refresh_due(false, 0, 0, refresh, retry));
    CHECK(lumen_refresh_due(false, 1000, 1000, refresh, retry) == false);
    CHECK(lumen_refresh_due(false, 1000, 1001 + retry, refresh, retry));
    CHECK(lumen_refresh_due(true, 1000, 1000 + refresh - 1, refresh, retry) == false);
    CHECK(lumen_refresh_due(true, 1000, 1000 + refresh, refresh, retry));

    /* Wraparound must not make a fresh failure look old. */
    CHECK(lumen_refresh_due(false, UINT32_MAX - 100, 50, refresh, retry) == false);
    CHECK(lumen_refresh_due(false, UINT32_MAX - 100, 50 + retry, refresh, retry));

    /* A failed load switches to the retry path and mirrors Discover readiness
     * from the other list, instead of waiting a full refresh interval. */
    bool ready = true;
    uint32_t fetched_at = 0;
    bool discover_ready = true;
    uint32_t discover_fetched_at = 0;
    lumen_refresh_mark_failed(1000, true, &ready, &fetched_at, &discover_ready,
                              &discover_fetched_at);
    CHECK(!ready);
    CHECK(fetched_at == 1000);
    CHECK(discover_ready);
    CHECK(discover_fetched_at == 1000);
    CHECK(!lumen_refresh_due(ready, fetched_at, 1000 + retry - 1, refresh, retry));
    CHECK(lumen_refresh_due(ready, fetched_at, 1000 + retry, refresh, retry));

    lumen_refresh_mark_failed(2000, false, NULL, NULL, &discover_ready,
                              &discover_fetched_at);
    CHECK(!discover_ready);
    CHECK(discover_fetched_at == 2000);
}

/* Synthetic clock values only; no network, SDL or wall-clock dependency. */
static void
test_search_backoff(void)
{
   const uint32_t debounce = 400;
   const uint32_t retry = 10000;

   CHECK(!lumen_search_due(1000, 1000, false, 0, debounce, retry));
   CHECK(lumen_search_due(1000, 600, false, 0, debounce, retry));
   /* No pending failure means an old failed_at is irrelevant. */
   CHECK(lumen_search_due(1000, 600, false, 999, debounce, retry));
   CHECK(!lumen_search_due(1000, 600, true, 1000, debounce, retry));
   CHECK(lumen_search_due(10000, 600, true, 0, debounce, retry));

   /* Both the debounce and the retry interval survive tick wraparound. */
   CHECK(!lumen_search_due(50, UINT32_MAX - 100, false, 0, debounce, retry));
   CHECK(lumen_search_due(300, UINT32_MAX - 100, false, 0, debounce, retry));
   CHECK(!lumen_search_due(50, 0, true, UINT32_MAX - 100, debounce, retry));
   CHECK(lumen_search_due(50 + retry, 0, true, UINT32_MAX - 100, debounce,
                          retry));
}

/* Synthetic millisecond values only; no wall-clock or media dependency. */
static void
test_duration_format(void)
{
   char out[32];

   CHECK(lumen_format_duration(0, out, sizeof(out)));
   CHECK_STR(out, "0:00");
   CHECK(lumen_format_duration(999, out, sizeof(out)));
   CHECK_STR(out, "0:00");
   CHECK(lumen_format_duration(1000, out, sizeof(out)));
   CHECK_STR(out, "0:01");
   CHECK(lumen_format_duration(3599999, out, sizeof(out)));
   CHECK_STR(out, "59:59");

   CHECK(lumen_format_duration(3600000, out, sizeof(out)));
   CHECK_STR(out, "1:00:00");
   CHECK(lumen_format_duration(3600001, out, sizeof(out)));
   CHECK_STR(out, "1:00:00");
   CHECK(lumen_format_duration(3661000, out, sizeof(out)));
   CHECK_STR(out, "1:01:01");
   CHECK(lumen_format_duration(36000000, out, sizeof(out)));
   CHECK_STR(out, "10:00:00");

   /* The full uint64_t range still fits Lumen's 32-character card buffer. */
   CHECK(lumen_format_duration(UINT64_MAX, out, sizeof(out)));
   CHECK(out[0] != '\0');

   char small[4];
   CHECK(!lumen_format_duration(60000, small, sizeof(small)));
   CHECK(!lumen_format_duration(0, NULL, 0));
   CHECK(!lumen_format_duration(0, out, 0));

    CHECK(lumen_format_playback_clock(83000, 0, out, sizeof(out)));
    CHECK_STR(out, "LIVE 1:23");
    CHECK(lumen_format_playback_clock(83000, 242000, out, sizeof(out)));
    CHECK_STR(out, "1:23 / 4:02");
    CHECK(lumen_format_playback_clock(0, 0, out, sizeof(out)));
    CHECK_STR(out, "LIVE 0:00");
    CHECK(!lumen_format_playback_clock(0, 0, out, 8));
    CHECK(!lumen_format_playback_clock(0, 0, NULL, sizeof(out)));
}

/* Synthetic clock values only; no network, SDL or wall-clock dependency. */
static void
test_image_retry(void)
{
   const uint8_t max_failures = 5;
   const uint32_t base_ms = 10000;
   const uint32_t max_ms = 60000;

   CHECK(lumen_image_retry_delay(0, max_failures, base_ms, max_ms) == 0);
   CHECK(lumen_image_retry_delay(1, max_failures, base_ms, max_ms) == 10000);
   CHECK(lumen_image_retry_delay(2, max_failures, base_ms, max_ms) == 20000);
   CHECK(lumen_image_retry_delay(3, max_failures, base_ms, max_ms) == 40000);
   CHECK(lumen_image_retry_delay(4, max_failures, base_ms, max_ms) == 60000);
   CHECK(lumen_image_retry_delay(5, max_failures, base_ms, max_ms) == 0);
   CHECK(lumen_image_retry_delay(6, max_failures, base_ms, max_ms) == 0);
   CHECK(lumen_image_retry_delay(1, 0, base_ms, max_ms) == 0);
   CHECK(lumen_image_retry_delay(1, max_failures, 0, max_ms) == 0);
   CHECK(lumen_image_retry_delay(1, max_failures, base_ms, 0) == 0);
   CHECK(lumen_image_retry_delay(1, max_failures, 70000, 60000) == 60000);
   CHECK(lumen_image_retry_delay(3, max_failures, 70000, 60000) == 60000);

   CHECK(lumen_image_retry_due(0, 1000, 100000, max_failures, base_ms,
                               max_ms) == false);
   CHECK(lumen_image_retry_due(1, 1000, 10999, max_failures, base_ms,
                               max_ms) == false);
   CHECK(lumen_image_retry_due(1, 1000, 11000, max_failures, base_ms,
                               max_ms));
   CHECK(lumen_image_retry_due(2, 1000, 20999, max_failures, base_ms,
                               max_ms) == false);
   CHECK(lumen_image_retry_due(2, 1000, 21000, max_failures, base_ms,
                               max_ms));
   CHECK(lumen_image_retry_due(4, 1000, 60999, max_failures, base_ms,
                               max_ms) == false);
   CHECK(lumen_image_retry_due(4, 1000, 61000, max_failures, base_ms,
                               max_ms));
   CHECK(lumen_image_retry_due(5, 1000, 1000000, max_failures, base_ms,
                               max_ms) == false);

   /* Wraparound must not make a fresh failure look old. */
   uint32_t failed_at = UINT32_MAX - 100;
   uint32_t first_due = failed_at + 10000;
   CHECK(lumen_image_retry_due(1, failed_at, failed_at + 9999, max_failures,
                               base_ms, max_ms) == false);
   CHECK(lumen_image_retry_due(1, failed_at, first_due, max_failures, base_ms,
                               max_ms));
   uint32_t capped_due = failed_at + 60000;
   CHECK(lumen_image_retry_due(4, failed_at, capped_due - 1, max_failures,
                               base_ms, max_ms) == false);
   CHECK(lumen_image_retry_due(4, failed_at, capped_due, max_failures, base_ms,
                               max_ms));

   /* Decode failures must accumulate across successful fetches. Only an actual
    * successful decode may clear the counter and timestamp. */
   uint8_t failures = 0;
   uint32_t attempt_at = 0;
   lumen_image_retry_fail(&failures, &attempt_at, 1000, max_failures);
   CHECK(failures == 1);
   CHECK(attempt_at == 1000);
   lumen_image_retry_fail(&failures, &attempt_at, 2000, max_failures);
   CHECK(failures == 2);
   CHECK(attempt_at == 2000);
   CHECK(!lumen_image_retry_due(failures, attempt_at, 21999, max_failures, base_ms,
                                max_ms));
   CHECK(lumen_image_retry_due(failures, attempt_at, 22000, max_failures, base_ms,
                               max_ms));
   for (uint8_t i = 2; i < max_failures; i++) {
      lumen_image_retry_fail(&failures, &attempt_at, 3000 + i, max_failures);
   }
   CHECK(failures == max_failures);
   lumen_image_retry_fail(&failures, &attempt_at, 9999, max_failures);
   CHECK(failures == max_failures);
   CHECK(attempt_at == 9999);
   CHECK(!lumen_image_retry_due(failures, attempt_at, 100000, max_failures, base_ms,
                                max_ms));
   lumen_image_retry_clear(&failures, &attempt_at);
   CHECK(failures == 0 && attempt_at == 0);
   lumen_image_retry_fail(NULL, NULL, 1000, max_failures);
   lumen_image_retry_clear(NULL, NULL);
}

/* Synthetic clock values only; no cache, SDL, texture or network dependency. */
static void
test_body_share(void)
{
   lumen_body_share share;
   unsigned char *out = NULL;
   size_t len = 0;
   const unsigned char body[4] = {1, 2, 3, 4};

   lumen_body_share_init(&share, 2);
   /* First consumer claims, second waits, then takes the shared copy once. */
   CHECK(lumen_body_share_begin(&share, "https://a/1", 10, &out, &len) == LUMEN_BODY_FETCH);
   CHECK(lumen_body_share_begin(&share, "https://a/1", 11, &out, &len) == LUMEN_BODY_WAIT);
   lumen_body_share_finish(&share, "https://a/1", body, sizeof(body), 12);
   CHECK(share.bytes == sizeof(body));
   CHECK(lumen_body_share_begin(&share, "https://a/1", 13, &out, &len) == LUMEN_BODY_HIT);
   CHECK(out && len == sizeof(body) && memcmp(out, body, len) == 0);
   free(out);
   /* Both consumers served: the body is released, a third ask refetches. */
   CHECK(share.bytes == 0);
   CHECK(lumen_body_share_begin(&share, "https://a/1", 14, &out, &len) == LUMEN_BODY_FETCH);

   /* A failed fetch releases the claim so the waiter fetches itself. */
   lumen_body_share_finish(&share, "https://a/1", NULL, 0, 15);
   CHECK(lumen_body_share_begin(&share, "https://a/1", 16, &out, &len) == LUMEN_BODY_FETCH);
   lumen_body_share_clear(&share);

   /* Full of in-flight claims: bypass rather than block. */
   char url[32];
   for (int i = 0; i < LUMEN_BODY_SHARE_SLOTS; i++) {
      snprintf(url, sizeof(url), "https://b/%d", i);
      CHECK(lumen_body_share_begin(&share, url, 20, &out, &len) == LUMEN_BODY_FETCH);
   }
   CHECK(lumen_body_share_begin(&share, "https://b/x", 21, &out, &len) == LUMEN_BODY_BYPASS);
   /* Ready bodies are evicted oldest first to make room for a new claim. */
   lumen_body_share_finish(&share, "https://b/0", body, sizeof(body), 30);
   lumen_body_share_finish(&share, "https://b/1", body, sizeof(body), 25);
   CHECK(lumen_body_share_begin(&share, "https://b/x", 40, &out, &len) == LUMEN_BODY_FETCH);
   /* b/1 (older) went; b/0 is still shared, and is released once taken. */
   CHECK(lumen_body_share_begin(&share, "https://b/0", 41, &out, &len) == LUMEN_BODY_HIT);
   free(out);
   CHECK(lumen_body_share_begin(&share, "https://b/1", 42, &out, &len) == LUMEN_BODY_FETCH);
   lumen_body_share_clear(&share);
   CHECK(share.bytes == 0);

   /* A body over the byte ceiling is not kept. */
   unsigned char *big = calloc(1, LUMEN_BODY_SHARE_MAX_BYTES + 1);
   CHECK(big != NULL);
   CHECK(lumen_body_share_begin(&share, "https://c/big", 50, &out, &len) == LUMEN_BODY_FETCH);
   lumen_body_share_finish(&share, "https://c/big", big, LUMEN_BODY_SHARE_MAX_BYTES + 1, 51);
   CHECK(share.bytes == 0);
   free(big);

   /* A single consumer never keeps bodies; empty and NULL URLs bypass. */
   lumen_body_share_init(&share, 1);
   CHECK(lumen_body_share_begin(&share, "https://d/1", 60, &out, &len) == LUMEN_BODY_FETCH);
   lumen_body_share_finish(&share, "https://d/1", body, sizeof(body), 61);
   CHECK(share.bytes == 0);
   CHECK(lumen_body_share_begin(&share, "", 62, &out, &len) == LUMEN_BODY_BYPASS);
   CHECK(lumen_body_share_begin(&share, NULL, 62, &out, &len) == LUMEN_BODY_BYPASS);
   lumen_body_share_clear(&share);
}

static void
test_image_slots(void)
{
   CHECK(lumen_image_slot_for_request(NULL, 3, 1000) == -1);

   lumen_image_slot_view slots[4] = {
       {LUMEN_IMAGE_SLOT_READY, false, true, 100},
       {LUMEN_IMAGE_SLOT_READY, false, true, 500},
       {LUMEN_IMAGE_SLOT_PENDING, false, false, 0},
       {LUMEN_IMAGE_SLOT_DECODING, false, false, 0},
   };
   CHECK(lumen_image_slot_for_request(slots, 0, 1000) == -1);
   CHECK(lumen_image_slot_for_request(slots, 4, 1000) == 0);

   /* Empty and failed slots are cheaper to reuse than a successful texture. */
   slots[2].state = LUMEN_IMAGE_SLOT_EMPTY;
   CHECK(lumen_image_slot_for_request(slots, 4, 1000) == 2);
   slots[2].state = LUMEN_IMAGE_SLOT_PENDING;
   slots[3].state = LUMEN_IMAGE_SLOT_FAILED;
   CHECK(lumen_image_slot_for_request(slots, 4, 1000) == 3);

   /* A flushed texture is stale but still preferable to a live thumbnail, even
    * after the renderer texture itself has been released. */
   slots[3].state = LUMEN_IMAGE_SLOT_DECODING;
   slots[1].dirty = true;
   slots[1].has_texture = false;
   CHECK(lumen_image_slot_for_request(slots, 4, 1000) == 1);
   slots[1].dirty = false;

   /* Ready without a texture is still decoding and must not be evicted. */
   slots[1].has_texture = false;
   CHECK(lumen_image_slot_for_request(slots, 4, 1000) == 0);
   slots[0].state = LUMEN_IMAGE_SLOT_PENDING;
   CHECK(lumen_image_slot_for_request(slots, 4, 1000) == -1);

   /* Unsigned ages keep a pre-wraparound thumbnail oldest after the clock
    * wraps, instead of treating it as just requested. */
   slots[0].state = LUMEN_IMAGE_SLOT_READY;
   slots[0].used_at = UINT32_MAX - 100;
   slots[1].state = LUMEN_IMAGE_SLOT_READY;
   slots[1].has_texture = true;
   slots[1].used_at = 0;
   CHECK(lumen_image_slot_for_request(slots, 4, 50) == 0);
}

/* Controller bookkeeping is represented without SDL so the bounds are testable. */
static void
test_controller_state(void)
{
   lumen_controller_state state;
   lumen_controller_clear(&state);

   CHECK(lumen_controller_count(&state) == 0);
   CHECK(lumen_controller_find(&state, 7) == -1);
   CHECK(lumen_controller_add(&state, 7) == 0);
   CHECK(lumen_controller_find(&state, 7) == 0);
   CHECK(lumen_controller_count(&state) == 1);
   CHECK(lumen_controller_add(&state, 7) == -1);
   CHECK(lumen_controller_add(&state, 8) == 1);
   CHECK(lumen_controller_add(&state, 9) == 2);
   CHECK(lumen_controller_add(&state, 10) == 3);
   CHECK(lumen_controller_count(&state) == LUMEN_CONTROLLER_MAX);
   CHECK(lumen_controller_add(&state, 11) == -1);
   CHECK(lumen_controller_add(&state, -1) == -1);

   CHECK(lumen_controller_remove(&state, 11) == false);
   CHECK(lumen_controller_remove(&state, 8) == true);
   CHECK(lumen_controller_find(&state, 8) == -1);
   CHECK(lumen_controller_count(&state) == 3);
   CHECK(lumen_controller_add(&state, 12) == 1);
   CHECK(lumen_controller_find(&state, 12) == 1);

   lumen_controller_clear(&state);
   CHECK(lumen_controller_count(&state) == 0);
   CHECK(lumen_controller_find(&state, 7) == -1);
   CHECK(lumen_controller_add(&state, 0) == 0);
   /* SDL instance IDs may start at zero; zero is a valid tracked ID. */
   CHECK(lumen_controller_find(&state, 0) == 0);
   CHECK(lumen_controller_add(&state, 0) == -1);
   CHECK(lumen_controller_count(&state) == 1);
   CHECK(lumen_controller_remove(&state, 0) == true);
   CHECK(lumen_controller_find(&state, 0) == -1);
   CHECK(lumen_controller_count(&state) == 0);

   CHECK(lumen_controller_add(NULL, 7) == -1);
   CHECK(lumen_controller_remove(NULL, 7) == false);
   CHECK(lumen_controller_find(NULL, 7) == -1);
   CHECK(lumen_controller_count(NULL) == 0);
   lumen_controller_clear(NULL);
}

/* Focus transitions are represented without SDL so the reset is host-testable. */
static void
test_input_reset(void)
{
   lumen_input input;

   lumen_input_init(&input);
   memset(&input, 0xA5, sizeof(input));
   input.quit_requested = true;
   lumen_input_reset(&input);

   for (int i = 0; i < LUMEN_BTN_COUNT; i++) {
      CHECK(input.sources[i] == 0);
      CHECK(!input.held[i]);
      CHECK(!input.pressed[i]);
      CHECK(input.next_repeat[i] == 0);
   }
   CHECK(!input.touch_down);
   CHECK(!input.touch_ended);
   CHECK(!input.touch_dragged);
   CHECK(input.touch_x == 0);
   CHECK(input.touch_y == 0);
   CHECK(input.touch_start_x == 0);
   CHECK(input.touch_start_y == 0);
   CHECK(input.quit_requested);

   lumen_input_init(&input);
   CHECK(!input.quit_requested);

   lumen_input_reset(NULL);
}

/* Synthetic input events only; no SDL device or window is involved. */
static void
test_input_sources(void)
{
   lumen_input input;
   lumen_input_init(&input);
   uint32_t now = 1000;

   /* A controller button and a stick can hold the same direction at once. */
   lumen_input_set_source(&input, LUMEN_BTN_LEFT, LUMEN_INPUT_SRC_BUTTON, true,
                          now);
   CHECK(input.sources[LUMEN_BTN_LEFT] == LUMEN_INPUT_SRC_BUTTON);
   CHECK(input.held[LUMEN_BTN_LEFT]);
   CHECK(input.pressed[LUMEN_BTN_LEFT]);
   uint32_t first_repeat = now + LUMEN_INPUT_REPEAT_DELAY_MS;
   CHECK(input.next_repeat[LUMEN_BTN_LEFT] == first_repeat);

   lumen_input_begin_frame(&input, now + 1);
   CHECK(!input.pressed[LUMEN_BTN_LEFT]);
   lumen_input_set_source(&input, LUMEN_BTN_LEFT, LUMEN_INPUT_SRC_LEFT_AXIS,
                          true, now + 2);
   CHECK(input.sources[LUMEN_BTN_LEFT] ==
         (LUMEN_INPUT_SRC_BUTTON | LUMEN_INPUT_SRC_LEFT_AXIS));
   CHECK(input.held[LUMEN_BTN_LEFT]);
   CHECK(!input.pressed[LUMEN_BTN_LEFT]);
   CHECK(input.next_repeat[LUMEN_BTN_LEFT] == first_repeat);

   /* Releasing one source must not cancel the other or restart the repeat. */
   lumen_input_set_source(&input, LUMEN_BTN_LEFT, LUMEN_INPUT_SRC_BUTTON, false,
                          now + 3);
   CHECK(input.sources[LUMEN_BTN_LEFT] == LUMEN_INPUT_SRC_LEFT_AXIS);
   CHECK(input.held[LUMEN_BTN_LEFT]);
   CHECK(!input.pressed[LUMEN_BTN_LEFT]);
   lumen_input_end_frame(&input, first_repeat);
   CHECK(input.pressed[LUMEN_BTN_LEFT]);
   CHECK(input.next_repeat[LUMEN_BTN_LEFT] ==
         first_repeat + LUMEN_INPUT_REPEAT_RATE_MS);

   lumen_input_begin_frame(&input, first_repeat + 1);
   lumen_input_set_source(&input, LUMEN_BTN_LEFT, LUMEN_INPUT_SRC_LEFT_AXIS,
                          false, first_repeat + 2);
   CHECK(input.sources[LUMEN_BTN_LEFT] == 0);
   CHECK(!input.held[LUMEN_BTN_LEFT]);
   CHECK(input.next_repeat[LUMEN_BTN_LEFT] == 0);

   /* Keyboard and controller buttons are separate sources too. */
   lumen_input_set_source(&input, LUMEN_BTN_UP, LUMEN_INPUT_SRC_KEY, true, 2000);
   lumen_input_set_source(&input, LUMEN_BTN_UP, LUMEN_INPUT_SRC_BUTTON, true,
                          2001);
   CHECK(input.sources[LUMEN_BTN_UP] ==
         (LUMEN_INPUT_SRC_KEY | LUMEN_INPUT_SRC_BUTTON));
   CHECK(input.pressed[LUMEN_BTN_UP]);
   lumen_input_begin_frame(&input, 2002);
   lumen_input_set_source(&input, LUMEN_BTN_UP, LUMEN_INPUT_SRC_KEY, false,
                          2003);
   CHECK(input.held[LUMEN_BTN_UP]);
   CHECK(input.sources[LUMEN_BTN_UP] == LUMEN_INPUT_SRC_BUTTON);
   CHECK(!input.pressed[LUMEN_BTN_UP]);
   lumen_input_set_source(&input, LUMEN_BTN_UP, LUMEN_INPUT_SRC_BUTTON, false,
                          2004);
   CHECK(!input.held[LUMEN_BTN_UP]);

   /* Reversing one stick clears only that stick's opposite direction. */
   lumen_input_set_source(&input, LUMEN_BTN_RIGHT, LUMEN_INPUT_SRC_BUTTON, true,
                          3000);
   lumen_input_set_source(&input, LUMEN_BTN_RIGHT, LUMEN_INPUT_SRC_LEFT_AXIS,
                          true, 3001);
   lumen_input_set_source(&input, LUMEN_BTN_LEFT, LUMEN_INPUT_SRC_LEFT_AXIS,
                          true, 3002);
   lumen_input_set_source(&input, LUMEN_BTN_RIGHT, LUMEN_INPUT_SRC_LEFT_AXIS,
                          false, 3003);
   CHECK(input.sources[LUMEN_BTN_RIGHT] == LUMEN_INPUT_SRC_BUTTON);
   CHECK(input.held[LUMEN_BTN_RIGHT]);
   CHECK(input.sources[LUMEN_BTN_LEFT] == LUMEN_INPUT_SRC_LEFT_AXIS);
   CHECK(input.held[LUMEN_BTN_LEFT]);

   /* The two sticks also stay independent from each other. */
   lumen_input_set_source(&input, LUMEN_BTN_DOWN, LUMEN_INPUT_SRC_LEFT_AXIS,
                          true, 4000);
   lumen_input_set_source(&input, LUMEN_BTN_DOWN, LUMEN_INPUT_SRC_RIGHT_AXIS,
                          true, 4001);
   lumen_input_set_source(&input, LUMEN_BTN_DOWN, LUMEN_INPUT_SRC_LEFT_AXIS,
                          false, 4002);
   CHECK(input.held[LUMEN_BTN_DOWN]);
   CHECK(input.sources[LUMEN_BTN_DOWN] == LUMEN_INPUT_SRC_RIGHT_AXIS);
   lumen_input_set_source(&input, LUMEN_BTN_DOWN, LUMEN_INPUT_SRC_RIGHT_AXIS,
                          false, 4003);
   CHECK(!input.held[LUMEN_BTN_DOWN]);

   /* Invalid sources and buttons are ignored without changing state. */
   lumen_input_set_source(NULL, LUMEN_BTN_LEFT, LUMEN_INPUT_SRC_KEY, true, 5000);
   lumen_input_set_source(&input, LUMEN_BTN_COUNT, LUMEN_INPUT_SRC_KEY, true,
                          5000);
   lumen_input_set_source(&input, LUMEN_BTN_LEFT, 0, true, 5000);
   lumen_input_set_source(&input, LUMEN_BTN_LEFT, 0x80, true, 5000);
   CHECK(input.sources[LUMEN_BTN_LEFT] == LUMEN_INPUT_SRC_LEFT_AXIS);
}

/* Late responses are only applied when their request still owns the current
 * query. This is the pure part of the loader guard; SDL state is not involved.
 * Creator DIDs must also be present before they can filter a video request. */
static void
test_request_match(void)
{
   CHECK(lumen_request_matches("alice", "alice"));
   CHECK(!lumen_request_matches("alice", "bob"));
   CHECK(!lumen_request_matches("alice", "alic"));
   CHECK(!lumen_request_matches("", ""));
   CHECK(!lumen_request_matches("", "alice"));
   CHECK(!lumen_request_matches("alice", ""));
   CHECK(!lumen_request_matches(NULL, "alice"));
   CHECK(!lumen_request_matches("alice", NULL));
   CHECK(lumen_request_matches("did:plc:alice", "did:plc:alice"));
   CHECK(!lumen_request_matches("did:plc:bob", "did:plc:alice"));
   CHECK(!lumen_creator_did_usable(NULL));
   CHECK(!lumen_creator_did_usable(""));
   CHECK(lumen_creator_did_usable("did:plc:alice"));
}

/* Clearing a query must remove the previous result set and every timing flag
 * that can revive it, including the failure state from an earlier search. */
static void
test_creator_query_clear(void)
{
   char query[32] = "alice";
   lumen_creator_list creators;
   memset(&creators, 0, sizeof(creators));
   creators.count = 1;
   snprintf(creators.items[0].did, sizeof(creators.items[0].did), "did:plc:alice");
   int focus = 4;
   int scroll = 3;
   bool ready = true;
   uint32_t fetched_at = 123;
   uint32_t changed_at = 456;
   bool retry_pending = true;
   uint32_t failed_at = 789;

   lumen_creator_query_clear(query, sizeof(query), &creators, &focus, &scroll,
                             &ready, &fetched_at, &changed_at, &retry_pending,
                             &failed_at);

   CHECK(query[0] == '\0');
   CHECK(creators.count == 0);
   CHECK(creators.items[0].did[0] == '\0');
   CHECK(focus == 0);
   CHECK(scroll == 0);
   CHECK(!ready);
   CHECK(fetched_at == 0);
   CHECK(changed_at == 0);
   CHECK(!retry_pending);
   CHECK(failed_at == 0);

   snprintf(query, sizeof(query), "bob");
   lumen_creator_query_clear(query, 0, &creators, NULL, NULL, NULL, NULL, NULL,
                             NULL, NULL);
   CHECK(strcmp(query, "bob") == 0);
   CHECK(creators.count == 0);
}

/* Synthetic NV12 fixture only; no decoded stream is used. */
static uint32_t
expected_argb(int luma_byte, int u_byte, int v_byte)
{
    int luma = luma_byte - 16;
    int u = u_byte - 128;
    int v = v_byte - 128;
    int red = (luma * 298 + v * 410 + 128) >> 8;
    int green = (luma * 298 - u * 100 - v * 208 + 128) >> 8;
    int blue = (luma * 298 + u * 516 + 128) >> 8;
    red = red < 0 ? 0 : red > 255 ? 255 : red;
    green = green < 0 ? 0 : green > 255 ? 255 : green;
    blue = blue < 0 ? 0 : blue > 255 ? 255 : blue;
    return ((uint32_t) 255u << 24) | ((uint32_t) red << 16) |
           ((uint32_t) green << 8) | (uint32_t) blue;
}

static void
test_nv12_conversion(void)
{
    /* Four luma rows share two chroma rows; columns 0/1 and 2/3 must each
     * share one two-byte U,V pair. */
    const uint8_t y[16] = {235, 235, 235, 235, 235, 235, 235, 235,
                           81,  81,  81,  81,  81,  81,  81,  81};
    const uint8_t uv[8] = {255, 128, 128, 255, 0, 128, 128, 0};
    uint32_t out[16] = {0};

    CHECK(lumen_nv12_to_argb(out, y, 4, uv, 4, 4, 4));
    CHECK(out[0] == expected_argb(235, 255, 128));
    CHECK(out[1] == out[0]);
    CHECK(out[2] == expected_argb(235, 128, 255));
    CHECK(out[3] == out[2]);
    CHECK(out[0] != out[2]);
    CHECK(out[4] == out[0]);
    CHECK(out[5] == out[1]);
    CHECK(out[6] == out[2]);
    CHECK(out[7] == out[3]);
    CHECK(out[8] == expected_argb(81, 0, 128));
    CHECK(out[9] == out[8]);
    CHECK(out[10] == expected_argb(81, 128, 0));
    CHECK(out[11] == out[10]);
    CHECK(out[8] != out[10]);
    CHECK(out[12] == out[8]);
    CHECK(out[13] == out[9]);
    CHECK(out[14] == out[10]);
    CHECK(out[15] == out[11]);
    CHECK(!lumen_nv12_to_argb(NULL, y, 4, uv, 4, 4, 4));
    CHECK(!lumen_nv12_to_argb(out, y, 0, uv, 4, 4, 4));
    CHECK(!lumen_nv12_to_argb(out, y, 4, uv, 4, 0, 4));
}

int
main(void)
{
   test_live_parser();
   test_live_page_cap();
   test_video_parser();
   test_number_limits();
   test_range_limits();
   test_media_key();
   test_actor_parser();
   test_empty_results();
   test_long_title_keeps_whole_characters();
   test_video_detail_parser();
   test_video_detail_view_fields();
   test_longest_handle_is_kept();
   test_overlong_identifiers_are_left_empty();
   test_cut_description_is_marked();
   test_identifier_size_limits();
   test_longest_did_and_cursor_are_kept();
   test_over_long_cursor_is_reported();
   test_invalid_list_items();
   test_dropped_page_keeps_paging();
   test_video_without_identity_is_dropped();
   test_bad_video_entry_is_skipped();
   test_bad_stream_entry_is_skipped();
   test_bad_actor_entry_is_skipped();
   test_bad_entries_leave_list_caps();
   test_stream_without_creator_is_dropped();
   test_creator_list_paging_state();
   test_optional_fields();
   test_master_playlist();
   test_media_playlist();
   test_bad_playlists();
   test_long_hls_uri();
   test_hls_url_resolution();
   test_segment_identity();
   test_signed_url_renewal();
   test_live_retry_policy();
   test_nv12_conversion();
   test_settings();
   test_settings_replace();
   test_settings_exit();
   test_settings_keep();
   test_settings_status();
   test_video_paging();
   test_video_refresh_merge();
   test_image_limits();
   test_refresh_backoff();
   test_refresh_request();
   test_video_list_title();
   test_request_match();
   test_creator_query_clear();
   test_search_backoff();
   test_duration_format();
   test_image_retry();
   test_body_share();
   test_image_slots();
   test_controller_state();
   test_input_reset();
   test_input_sources();
   test_api_base_url_safety();
   test_api_url_join();
   test_profile_card_urls();
   test_thumbnail_sources();
   test_ellipsize_measure_calls();
   test_nav_direction();
   test_ui_layout();
   test_screen_geometry();
   test_text_cache_policy();
   test_focus_clamp();
   test_image_fit();
   test_rng_stream();
   test_seed_store();
   test_log_limits();
   test_url_redaction();

   printf("lumen tests: %d checks, %d failures\n", checks, failures);
   return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
