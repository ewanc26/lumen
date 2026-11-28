#include "playback/player.h"

#include "playback/hls.h"
#include "playback/media_key.h"
#include "playback/retry.h"
#include "playback/token_refresh.h"
#include "util/log.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/mathematics.h>
#include <libavutil/pixfmt.h>

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Bounds are deliberately conservative for a 512 MB Wii U. The hardware
 * H.264 decoder alone reserves roughly 40 MB, so only one video decoder is
 * ever opened and all media passes through a single bounded AVIO buffer. */
#define PLAYER_IO_CHUNK 32768u
#define PLAYER_IO_START 262144u
#define PLAYER_IO_LIMIT (24u * 1024u * 1024u)
#define PLAYER_FETCH_MAX (2u * 1024u * 1024u)
#define PLAYER_AUDIO_RATE 48000
#define PLAYER_AUDIO_CHANNELS 2
#define PLAYER_AUDIO_SAMPLES 1024
#define PLAYER_AUDIO_RING (256u * 1024u)
#define PLAYER_AUDIO_MAX_FRAME_SAMPLES 8192
#define PLAYER_SEEN_MAX 160
/* A live identity is "seg:" plus a full URL-sized segment id. */
#define LUMEN_PLAYER_ID_MAX (LUMEN_HLS_URL_MAX + 4)

typedef struct {
    char url[LUMEN_PLAYER_ID_MAX];
} seen_url;

typedef struct {
    lumen_media_kind kind;
    char key[512];
    char track[32];
    char sid[64];
    char base[LUMEN_HLS_URL_MAX];
    lumen_hls_playlist playlist;
    size_t next_segment;
    char map_url[LUMEN_HLS_URL_MAX];
    bool init_fetched;
    bool live;
    int failures;
    unsigned int token_renewals;
    seen_url seen[PLAYER_SEEN_MAX];
    size_t seen_count;
    size_t seen_next;
} media_source;

typedef struct {
    unsigned char *data;
    size_t len;
    size_t cap;
    int64_t base;
    int64_t pos;
} io_buffer;

typedef struct {
    media_source source;
    io_buffer io;
    unsigned char *avio_memory;
    AVIOContext *avio;
    AVFormatContext *format;
    AVCodecContext *video_codec;
    AVCodecContext *audio_codec;
    AVFrame *frame;
    int video_stream;
    int audio_stream;
    bool video_open;
    bool audio_open;
    bool eof;
    bool required;
    struct lumen_player *player;
} pipeline;

typedef struct {
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    int width;
    int height;
} player_texture;

struct lumen_player {
    lumen_api *api;
    lumen_media_kind kind;
    char key[512];
    char title[192];
    int max_width;
    int volume;

    SDL_Thread *thread;
    SDL_mutex *mutex;
    SDL_cond *cond;
    bool stop;
    bool paused;
    bool failed;
    bool normal_end;
    uint32_t last_tick;
    int64_t clock_us;

    pipeline video;
    pipeline audio;
    bool video_ready;
    bool audio_ready;
    bool video_epoch_set;
    bool audio_epoch_set;
    int64_t video_epoch_us;
    int64_t audio_epoch_us;

    uint32_t *decode_pixels;
    uint32_t *display_pixels;
    size_t pixel_capacity;
    int display_width;
    int display_height;
    uint32_t image_sequence;

    Uint8 audio_ring[PLAYER_AUDIO_RING];
    size_t audio_head;
    size_t audio_count;
    int16_t audio_scratch[PLAYER_AUDIO_MAX_FRAME_SAMPLES * PLAYER_AUDIO_CHANNELS];

    SDL_AudioDeviceID audio_device;
    bool audio_device_open;

    player_texture textures[2];
    char status[2][256];
    volatile int status_active;
};

static void
player_set_status(lumen_player *player, const char *format, ...)
{
    if (!player || !format) {
        return;
    }
    SDL_LockMutex(player->mutex);
    int next = 1 - player->status_active;
    va_list args;
    va_start(args, format);
    vsnprintf(player->status[next], sizeof(player->status[next]), format, args);
    va_end(args);
    player->status_active = next;
    SDL_UnlockMutex(player->mutex);
}

static void
player_fail(lumen_player *player, const char *message)
{
    if (!player) {
        return;
    }
    player_set_status(player, "%s", message);
    SDL_LockMutex(player->mutex);
    player->failed = true;
    SDL_CondBroadcast(player->cond);
    SDL_UnlockMutex(player->mutex);
}

/* Optional audio renditions fail softly: video playback must continue even if
 * AAC cannot be opened. Video calls use required=true. */
static void
pipeline_report(lumen_player *player, bool required, const char *message)
{
    if (required) {
        player_fail(player, message);
    } else {
        LUMEN_LOGW("%s", message);
    }
}

static bool
player_stopping(lumen_player *player)
{
    bool stopping;
    SDL_LockMutex(player->mutex);
    stopping = player->stop;
    SDL_UnlockMutex(player->mutex);
    return stopping;
}

static void
player_wait(lumen_player *player, uint32_t milliseconds)
{
    if (!player) {
        return;
    }
    SDL_LockMutex(player->mutex);
    SDL_CondWaitTimeout(player->cond, player->mutex, milliseconds);
    SDL_UnlockMutex(player->mutex);
}

static void
player_wait_until_paused_is_cleared(lumen_player *player)
{
    SDL_LockMutex(player->mutex);
    while (player->paused && !player->stop) {
        SDL_CondWaitTimeout(player->cond, player->mutex, 50);
    }
    SDL_UnlockMutex(player->mutex);
}

static void
player_wait_for_clock(lumen_player *player, int64_t target_us)
{
    for (;;) {
        bool ready;
        SDL_LockMutex(player->mutex);
        ready = player->stop || player->failed || player->clock_us >= target_us;
        if (!ready) {
            SDL_CondWaitTimeout(player->cond, player->mutex, 10);
        }
        SDL_UnlockMutex(player->mutex);
        if (ready) {
            return;
        }
    }
}

static const char *
playlist_nsid(lumen_media_kind kind)
{
    return kind == LUMEN_MEDIA_LIVE ? "place.stream.playback.getLivePlaylist"
                                    : "place.stream.playback.getVideoPlaylist";
}

static wf_status
source_download(lumen_api *api, lumen_media_kind kind, const char *key,
                const char *track, const char *sid, char *base_out,
                size_t base_size, lumen_hls_playlist *out, int *out_status)
{
    char *body = NULL;
    size_t len = 0;
    wf_status st = lumen_api_get_playlist_status(api, kind == LUMEN_MEDIA_LIVE, key,
                                                 track, sid, &body, &len, out_status);
    if (st != WF_OK) {
        return st;
    }

    char api_base[LUMEN_HLS_URL_MAX];
    st = lumen_api_base_url(api, api_base, sizeof(api_base));
    if (st != WF_OK) {
        free(body);
        return st;
    }
    if (snprintf(base_out, base_size, "%s/xrpc/%s", api_base, playlist_nsid(kind)) >=
        (int) base_size) {
        free(body);
        return WF_ERR_VALIDATION;
    }

    if (!lumen_hls_parse(body, len, base_out, out)) {
        free(body);
        return WF_ERR_PARSE;
    }
    free(body);

    /* lumen_hls_parse already resolved implicit BYTERANGE offsets using the
     * immediately preceding segment. Do not recompute them here: skipping a
     * normal segment between ranges must not reuse the older ranged resource. */
    return WF_OK;
}

static bool
source_init(media_source *source, lumen_api *api, lumen_media_kind kind,
            const char *key, const char *track, const char *sid)
{
    memset(source, 0, sizeof(*source));
    source->kind = kind;
    source->live = kind == LUMEN_MEDIA_LIVE;
    snprintf(source->key, sizeof(source->key), "%s", key ? key : "");
    snprintf(source->track, sizeof(source->track), "%s", track ? track : "");
    snprintf(source->sid, sizeof(source->sid), "%s", sid ? sid : "");

    lumen_hls_playlist parsed;
    wf_status st = source_download(api, kind, source->key,
                                   source->track[0] ? source->track : NULL,
                                   source->sid[0] ? source->sid : NULL,
                                   source->base, sizeof(source->base), &parsed, NULL);
    if (st != WF_OK) {
        LUMEN_LOGE("playlist request failed (%d)", (int) st);
        return false;
    }
    const char *LUMEN_UNUSED session_note = parsed.sid[0] ? "present" : "absent";
    LUMEN_LOGD("playlist parsed: live=%d, session %s", (int) source->live, session_note);
    source->playlist = parsed;
    if (parsed.sid[0]) {
        snprintf(source->sid, sizeof(source->sid), "%s", parsed.sid);
    }
    source->init_fetched = !parsed.has_map;
    return true;
}

/* Live URLs carry a server-generated `sid`, so the full URL is not a stable
 * identity across refreshes. Prefer the documented `seg` value; VOD blob tokens
 * are query values, so their token-free resource identity is stable instead. */
static void
source_identity(const char *url, char *out, size_t out_size)
{
    char seg[LUMEN_HLS_URL_MAX];
    if (lumen_hls_segment_id(url, seg, sizeof(seg))) {
        snprintf(out, out_size, "seg:%s", seg);
        return;
    }
    char resource[LUMEN_HLS_URL_MAX];
    if (lumen_hls_resource_id(url, resource, sizeof(resource))) {
        snprintf(out, out_size, "%s", resource);
        return;
    }
    snprintf(out, out_size, "%s", url ? url : "");
}

static bool
source_seen(const media_source *source, const char *url)
{
    char identity[LUMEN_PLAYER_ID_MAX];
    source_identity(url, identity, sizeof(identity));
    for (size_t i = 0; i < source->seen_count && i < PLAYER_SEEN_MAX; i++) {
        if (strcmp(source->seen[i].url, identity) == 0) {
            return true;
        }
    }
    return false;
}

static void
source_mark(media_source *source, const char *url)
{
    char identity[LUMEN_PLAYER_ID_MAX];
    source_identity(url, identity, sizeof(identity));
    size_t slot = source->seen_next;
    snprintf(source->seen[slot].url, sizeof(source->seen[slot].url), "%s", identity);
    source->seen_next = (slot + 1) % PLAYER_SEEN_MAX;
    if (source->seen_count < PLAYER_SEEN_MAX) {
        source->seen_count++;
    }
}

static wf_status
source_fetch_bytes(lumen_player *player, const media_source *source, const char *url,
                   const lumen_hls_playlist *playlist, bool map,
                   unsigned char **body, size_t *len, int *http_status)
{
    if (http_status) {
       *http_status = 0;
    }
    uint64_t start = 0;
    uint64_t length = 0;
    bool byterange = false;
    if (map) {
        byterange = playlist->map_has_byterange;
        start = playlist->map_byte_start;
        length = playlist->map_byte_length;
    }
    if (!map && source && source->next_segment > 0) {
        size_t index = source->next_segment - 1;
        if (index < playlist->segment_count) {
            byterange = playlist->segments[index].has_byterange;
            start = playlist->segments[index].byte_start;
            length = playlist->segments[index].byte_length;
        }
    }
    if (byterange) {
        if (length == 0 || length > PLAYER_FETCH_MAX) {
            return WF_ERR_VALIDATION;
        }
        return lumen_api_fetch_range_status(player->api, url, start, length, body, len,
                                            http_status);
    }
    return lumen_api_fetch_public_status(player->api, url, PLAYER_FETCH_MAX, body, len,
                                         http_status);
}

/* Live failures use a bounded backoff. A failed segment is retried through the
 * next playlist refresh, not the stale URL: upstream's live window slides, so
 * the same `seg` may no longer exist by the time the retry runs. */
static void
source_retry_live(media_source *source, int http_status, bool segment, uint32_t *wait_ms)
{
   *wait_ms = lumen_playback_retry_delay_ms((unsigned int) source->failures + 1,
                                            http_status, true);
   if (!*wait_ms) {
      return;
   }
   if (segment) {
      source->next_segment = source->playlist.segment_count;
   } else {
      source->init_fetched = false;
   }
}

/* A signed media URL can expire part-way through a VOD. Refetch the playlist
 * and find the same blob under its fresh signature, keeping playback position
 * rather than restarting the stream. */
static wf_status
source_renew(lumen_player *player, media_source *source, bool map,
             const char *failed_url, unsigned char **body, size_t *len,
             uint32_t *wait_ms)
{
    lumen_hls_playlist fresh;
    int http_status = 0;
    wf_status st = source_download(player->api, source->kind, source->key,
                                   source->track[0] ? source->track : NULL,
                                   source->sid[0] ? source->sid : NULL,
                                   source->base, sizeof(source->base), &fresh,
                                   &http_status);
    if (st != WF_OK) {
       if (source->live) {
          source_retry_live(source, http_status, true, wait_ms);
       }
       return st;
    }
    source->token_renewals++;
    if (fresh.sid[0]) {
       snprintf(source->sid, sizeof(source->sid), "%s", fresh.sid);
    }
    source->playlist = fresh;

    if (map) {
       if (!fresh.has_map) {
          return WF_ERR_VALIDATION;
       }
       snprintf(source->map_url, sizeof(source->map_url), "%s", fresh.map_url);
       return source_fetch_bytes(player, source, fresh.map_url, &source->playlist, true,
                                 body, len, NULL);
    }

    size_t index = 0;
    if (!lumen_hls_playlist_find_resource(&source->playlist, failed_url, &index)) {
       return WF_ERR_VALIDATION;
    }
    source->next_segment = index + 1;
    const lumen_hls_segment *segment = &source->playlist.segments[index];
    st = source_fetch_bytes(player, source, segment->url, &source->playlist, false,
                            body, len, NULL);
    if (st == WF_OK) {
       source_mark(source, segment->url);
    }
    return st;
}

static wf_status
source_next_chunk(lumen_player *player, media_source *source, unsigned char **body,
                  size_t *len, bool *no_more, uint32_t *wait_ms)
{
    *body = NULL;
    *len = 0;
    *no_more = false;
    *wait_ms = 0;

    if (!source->init_fetched) {
        source->init_fetched = true;
        if (source->playlist.has_map) {
            snprintf(source->map_url, sizeof(source->map_url), "%s",
                     source->playlist.map_url);
            int http_status = 0;
            wf_status fetch = source_fetch_bytes(player, source, source->playlist.map_url,
                                                 &source->playlist, true, body, len,
                                                 &http_status);
            if (fetch != WF_OK) {
                if (lumen_token_refresh_needed(http_status,
                                               source->token_renewals) &&
                    lumen_token_refresh_url_allowed(source->playlist.map_url)) {
                    LUMEN_LOGD("init map expired; renewing playlist");
                    return source_renew(player, source, true, NULL, body, len, wait_ms);
                }
                if (source->live) {
                    source_retry_live(source, http_status, false, wait_ms);
                }
            }
            return fetch;
        }
    }

    while (source->next_segment < source->playlist.segment_count) {
        const lumen_hls_segment *segment = &source->playlist.segments[source->next_segment++];
        int http_status = 0;
        wf_status fetch = source_fetch_bytes(player, source, segment->url,
                                             &source->playlist, false, body, len,
                                             &http_status);
        if (fetch == WF_OK) {
            source_mark(source, segment->url);
            return fetch;
        }
        if (lumen_token_refresh_needed(http_status, source->token_renewals) &&
            lumen_token_refresh_url_allowed(segment->url)) {
            LUMEN_LOGD("media URL expired; renewing playlist");
            return source_renew(player, source, false, segment->url, body, len, wait_ms);
        }
        if (source->live) {
            source_retry_live(source, http_status, true, wait_ms);
        }
        return fetch;
    }

    if (!source->live) {
        *no_more = true;
        return WF_OK;
    }

    /* Live playlists slide. Refetch the same XRPC URL with the latest sid and
     * take the first segment not already consumed. */
    lumen_hls_playlist fresh;
    int playlist_status = 0;
    wf_status st = source_download(player->api, source->kind, source->key,
                                   source->track[0] ? source->track : NULL,
                                   source->sid[0] ? source->sid : NULL,
                                   source->base, sizeof(source->base), &fresh,
                                   &playlist_status);
    if (st != WF_OK) {
        source_retry_live(source, playlist_status, true, wait_ms);
        return st;
    }
    if (fresh.sid[0]) {
        snprintf(source->sid, sizeof(source->sid), "%s", fresh.sid);
    }
    source->playlist = fresh;
    source->next_segment = fresh.segment_count;
    if (fresh.has_map && !lumen_hls_same_resource(fresh.map_url, source->map_url)) {
        snprintf(source->map_url, sizeof(source->map_url), "%s", fresh.map_url);
        int http_status = 0;
        wf_status fetch = source_fetch_bytes(player, source, fresh.map_url,
                                             &source->playlist, true, body, len,
                                             &http_status);
        if (fetch != WF_OK) {
            if (lumen_token_refresh_needed(http_status, source->token_renewals) &&
                lumen_token_refresh_url_allowed(fresh.map_url)) {
                LUMEN_LOGD("live init map expired; renewing playlist");
                return source_renew(player, source, true, NULL, body, len, wait_ms);
            }
            source_retry_live(source, http_status, false, wait_ms);
        }
        return fetch;
    }
    for (size_t i = 0; i < fresh.segment_count; i++) {
        if (!source_seen(source, fresh.segments[i].url)) {
            source->next_segment = i;
            break;
        }
    }
    if (source->next_segment >= fresh.segment_count) {
        *wait_ms = 500;
        return WF_OK;
    }
    const lumen_hls_segment *segment = &source->playlist.segments[source->next_segment++];
    int http_status = 0;
    wf_status fetch = source_fetch_bytes(player, source, segment->url,
                                         &source->playlist, false, body, len,
                                         &http_status);
    if (fetch == WF_OK) {
        source_mark(source, segment->url);
        return fetch;
    }
    if (lumen_token_refresh_needed(http_status, source->token_renewals) &&
        lumen_token_refresh_url_allowed(segment->url)) {
        LUMEN_LOGD("live segment URL expired; renewing playlist");
        return source_renew(player, source, false, segment->url, body, len, wait_ms);
    }
    source_retry_live(source, http_status, true, wait_ms);
    return fetch;
}

static bool
io_append(io_buffer *io, const unsigned char *data, size_t length)
{
    if (!io->data || length > PLAYER_IO_LIMIT) {
        return false;
    }
    /* The AVIO context is intentionally non-seekable, so bytes already handed
     * to FFmpeg can be released as soon as they are consumed. */
    size_t consumed = io->pos >= io->base ? (size_t) (io->pos - io->base) : 0;
    if (consumed > io->len) {
        consumed = io->len;
    }
    size_t keep = io->len - consumed;
    if (io->len + length > io->cap) {
        size_t wanted = keep + length;
        if (wanted > PLAYER_IO_LIMIT) {
            return false;
        }
        if (wanted > io->cap) {
            size_t cap = io->cap ? io->cap : PLAYER_IO_START;
            while (cap < wanted && cap < PLAYER_IO_LIMIT) {
                cap *= 2;
            }
            if (cap > PLAYER_IO_LIMIT) {
                cap = PLAYER_IO_LIMIT;
            }
            unsigned char *grown = realloc(io->data, cap);
            if (!grown) {
                return false;
            }
            io->data = grown;
            io->cap = cap;
        }
        if (keep < io->len) {
            size_t removed = io->len - keep;
            memmove(io->data, io->data + removed, keep);
            io->base += (int64_t) removed;
            io->len = keep;
        }
    }
    memcpy(io->data + io->len, data, length);
    io->len += length;
    return true;
}

static int
io_read(void *opaque, uint8_t *buffer, int buffer_size)
{
    pipeline *pipe = (pipeline *) opaque;
    lumen_player *player = pipe ? pipe->player : NULL;
    if (!pipe || !player || buffer_size <= 0) {
        return AVERROR(EINVAL);
    }

    for (;;) {
        if (player_stopping(player)) {
            return AVERROR(EIO);
        }
        if (pipe->io.pos < pipe->io.base) {
            return AVERROR(EINVAL);
        }
        int64_t available = pipe->io.base + (int64_t) pipe->io.len - pipe->io.pos;
        if (available > 0) {
            size_t amount = (size_t) available;
            if (amount > (size_t) buffer_size) {
                amount = (size_t) buffer_size;
            }
            memcpy(buffer, pipe->io.data + (size_t) (pipe->io.pos - pipe->io.base), amount);
            pipe->io.pos += (int64_t) amount;
            return (int) amount;
        }

        unsigned char *body = NULL;
        size_t len = 0;
        bool no_more = false;
        uint32_t wait_ms = 0;
        wf_status st = source_next_chunk(player, &pipe->source, &body, &len, &no_more,
                                         &wait_ms);
        if (st != WF_OK) {
            if (wait_ms) {
                pipe->source.failures++;
                if (pipe->source.failures <= LUMEN_PLAYBACK_LIVE_RETRIES) {
                    free(body);
                    SDL_Delay(wait_ms);
                    continue;
                }
            }
            free(body);
            LUMEN_LOGE("media segment request failed (%d)", (int) st);
            pipeline_report(player, pipe->required, "Media fetch failed");
            return AVERROR(EIO);
        }
        LUMEN_LOGD("media chunk: %zu bytes, end of stream=%d, wait %u ms", len,
                   no_more ? 1 : 0, (unsigned) wait_ms);
        if (wait_ms) {
            pipe->source.failures = 0;
            SDL_Delay(wait_ms);
            continue;
        }
        pipe->source.failures = 0;
        if (no_more) {
            return AVERROR_EOF;
        }
        if (!io_append(&pipe->io, body, len)) {
            free(body);
            pipeline_report(player, pipe->required, "Playback buffer limit reached");
            return AVERROR(ENOMEM);
        }
        free(body);
    }
}

static bool
pipeline_open(pipeline *pipe, lumen_player *player, const char *track,
              const char *sid, bool allow_video, bool allow_audio, bool required)
{
    memset(pipe, 0, sizeof(*pipe));
    pipe->player = player;
    pipe->required = required;
    pipe->video_stream = -1;
    pipe->audio_stream = -1;
    if (!source_init(&pipe->source, player->api, player->kind, player->key,
                     track, sid)) {
        pipeline_report(player, required, "Playlist unavailable");
        return false;
    }

    pipe->io.data = malloc(PLAYER_IO_START);
    pipe->avio_memory = av_malloc(PLAYER_IO_CHUNK);
    pipe->avio = avio_alloc_context(pipe->avio_memory, (int) PLAYER_IO_CHUNK, 0,
                                   pipe, io_read, NULL, NULL);
    if (!pipe->io.data || !pipe->avio_memory || !pipe->avio) {
        pipeline_report(player, required, "Out of memory preparing playback");
        return false;
    }
    if (!pipe->io.cap) {
        pipe->io.cap = PLAYER_IO_START;
    }

    AVInputFormat *format = av_find_input_format("mov");
    pipe->format = avformat_alloc_context();
    if (!pipe->format || !format) {
        pipeline_report(player, required, "Media demuxer is unavailable");
        return false;
    }
    pipe->format->pb = pipe->avio;
    pipe->format->flags |= AVFMT_FLAG_CUSTOM_IO | AVFMT_FLAG_GENPTS;
    if (avformat_open_input(&pipe->format, "lumen", format, NULL) < 0) {
        pipe->format = NULL;
        pipeline_report(player, required, "Could not open the media stream");
        return false;
    }
    AVDictionary *probe_options = NULL;
    av_dict_set(&probe_options, "probesize", "262144", 0);
    av_dict_set(&probe_options, "analyzeduration", "1000000", 0);
    int probe_result = avformat_find_stream_info(pipe->format, &probe_options);
    av_dict_free(&probe_options);
    if (probe_result < 0) {
        pipeline_report(player, required, "Could not read media information");
        return false;
    }

    for (unsigned int i = 0; i < pipe->format->nb_streams; i++) {
        AVStream *stream = pipe->format->streams[i];
        if (allow_video && pipe->video_stream < 0 &&
            stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO &&
            stream->codecpar->codec_id == AV_CODEC_ID_H264) {
            pipe->video_stream = (int) i;
        }
        if (allow_audio && pipe->audio_stream < 0 &&
            stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO &&
            stream->codecpar->codec_id == AV_CODEC_ID_AAC) {
            pipe->audio_stream = (int) i;
        }
    }

    pipe->frame = av_frame_alloc();
    if (!pipe->frame) {
        pipeline_report(player, required, "Out of memory preparing decoders");
        return false;
    }

    if (pipe->video_stream >= 0) {
        const AVCodec *codec = avcodec_find_decoder_by_name("h264_wiiu");
        if (!codec) codec = avcodec_find_decoder(AV_CODEC_ID_H264);
        AVCodecContext *context = codec ? avcodec_alloc_context3(codec) : NULL;
        if (!context) {
            pipeline_report(player, required, "H.264 decoder is unavailable");
            return false;
        }
        AVStream *stream = pipe->format->streams[pipe->video_stream];
        context->pkt_timebase = stream->time_base;
        context->thread_count = 1;
        if (avcodec_parameters_to_context(context, stream->codecpar) < 0 ||
            avcodec_open2(context, codec, NULL) < 0) {
            avcodec_free_context(&context);
            pipeline_report(player, required, "Could not start the H.264 decoder");
            return false;
        }
        pipe->video_codec = context;
        pipe->video_open = true;
    }
    if (pipe->audio_stream >= 0) {
        const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_AAC);
        AVStream *stream = pipe->format->streams[pipe->audio_stream];
        if (!codec || stream->codecpar->sample_rate != PLAYER_AUDIO_RATE) {
            LUMEN_LOGW("AAC rendition is not 48 kHz; continuing without audio");
        } else {
            AVCodecContext *context = avcodec_alloc_context3(codec);
            if (!context) {
                pipeline_report(player, false, "Out of memory preparing audio");
                return false;
            }
            context->pkt_timebase = stream->time_base;
            if (avcodec_parameters_to_context(context, stream->codecpar) < 0 ||
                avcodec_open2(context, codec, NULL) < 0) {
                avcodec_free_context(&context);
                LUMEN_LOGW("AAC decoder could not start; continuing without audio");
            } else {
                pipe->audio_codec = context;
                pipe->audio_open = true;
            }
        }
    }
    return true;
}

static void
pipeline_close(pipeline *pipe)
{
    if (!pipe) {
        return;
    }
    if (pipe->video_codec) {
        avcodec_free_context(&pipe->video_codec);
    }
    if (pipe->audio_codec) {
        avcodec_free_context(&pipe->audio_codec);
    }
    if (pipe->frame) {
        av_frame_free(&pipe->frame);
    }
    if (pipe->format) {
        avformat_close_input(&pipe->format);
    }
    if (pipe->avio) {
        av_freep(&pipe->avio->buffer);
        avio_context_free(&pipe->avio);
    } else {
        av_freep(&pipe->avio_memory);
    }
    free(pipe->io.data);
    memset(pipe, 0, sizeof(*pipe));
}

static int64_t
frame_time_us(const AVFrame *frame, AVRational time_base)
{
    int64_t pts = frame->best_effort_timestamp;
    if (pts == AV_NOPTS_VALUE) {
        pts = frame->pts;
    }
    if (pts == AV_NOPTS_VALUE) {
        return AV_NOPTS_VALUE;
    }
    return av_rescale_q(pts, time_base, AV_TIME_BASE_Q);
}

static int
clamp_byte(int value)
{
    return value < 0 ? 0 : value > 255 ? 255 : value;
}

static void
nv12_to_argb(uint32_t *out, const AVFrame *frame, int width, int height)
{
    const uint8_t *y = frame->data[0];
    const uint8_t *uv = frame->data[1];
    int y_pitch = frame->linesize[0];
    int uv_pitch = frame->linesize[1];
    for (int row = 0; row < height; row++) {
        int chroma_row = row >> 1;
        for (int col = 0; col < width; col++) {
            int luma = (int) y[(size_t) row * (size_t) y_pitch + (size_t) col] - 16;
            int u = (int) uv[(size_t) chroma_row * (size_t) uv_pitch + (size_t) (col >> 1)] - 128;
            int v = (int) uv[(size_t) chroma_row * (size_t) uv_pitch + (size_t) (col >> 1) + 1] - 128;
            int red = clamp_byte((298 * luma + 410 * v + 128) >> 8);
            int green = clamp_byte((298 * luma - 100 * u - 208 * v + 128) >> 8);
            int blue = clamp_byte((298 * luma + 516 * u + 128) >> 8);
            out[(size_t) row * (size_t) width + (size_t) col] =
                ((uint32_t) 255u << 24) | ((uint32_t) red << 16) |
                ((uint32_t) green << 8) | (uint32_t) blue;
        }
    }
}

static bool
player_prepare_pixels(lumen_player *player, int width, int height)
{
    size_t needed = (size_t) width * (size_t) height * sizeof(uint32_t);
    if (!needed || needed > 16u * 1024u * 1024u) {
        return false;
    }
    if (player->pixel_capacity >= needed && player->decode_pixels &&
        player->display_pixels) {
        return true;
    }
    uint32_t *first = malloc(needed);
    uint32_t *second = malloc(needed);
    if (!first || !second) {
        free(first);
        free(second);
        return false;
    }
    free(player->decode_pixels);
    free(player->display_pixels);
    player->decode_pixels = first;
    player->display_pixels = second;
    player->pixel_capacity = needed;
    return true;
}

static void
player_emit_video(lumen_player *player, AVFrame *frame, AVRational time_base)
{
    if (frame->format != AV_PIX_FMT_NV12 || frame->width <= 0 || frame->height <= 0 ||
        !frame->data[0] || !frame->data[1] || frame->linesize[0] <= 0 ||
        frame->linesize[1] <= 0) {
        player_fail(player, "Video format is not supported on this console");
        return;
    }

    int64_t pts = frame_time_us(frame, time_base);
    SDL_LockMutex(player->mutex);
    bool prepared = player_prepare_pixels(player, frame->width, frame->height);
    uint32_t *target = prepared ? player->decode_pixels : NULL;
    SDL_UnlockMutex(player->mutex);
    if (!prepared || !target) {
        player_fail(player, "Out of memory preparing video output");
        return;
    }

    /* decode_pixels is owned by the worker until the swap below, so colour
     * conversion does not need to hold the mutex that the UI needs. */
    nv12_to_argb(target, frame, frame->width, frame->height);
    SDL_LockMutex(player->mutex);
    uint32_t *swap = player->decode_pixels;
    player->decode_pixels = player->display_pixels;
    player->display_pixels = swap;
    player->display_width = frame->width;
    player->display_height = frame->height;
    player->image_sequence++;
    if (!player->video_epoch_set && pts != AV_NOPTS_VALUE) {
        player->video_epoch_set = true;
        player->video_epoch_us = pts;
    }
    int64_t relative = pts == AV_NOPTS_VALUE || !player->video_epoch_set
                           ? player->clock_us
                           : pts - player->video_epoch_us;
    if (relative < 0) {
        relative = 0;
    }
    SDL_CondBroadcast(player->cond);
    SDL_UnlockMutex(player->mutex);
    player_wait_for_clock(player, relative);
}

static int16_t
float_to_s16(float value)
{
    long scaled = (long) (value * 32767.0f);
    if (scaled < -32768) scaled = -32768;
    if (scaled > 32767) scaled = 32767;
    return (int16_t) scaled;
}

static void
player_emit_audio(lumen_player *player, AVFrame *frame, AVRational time_base)
{
    if (frame->format != AV_SAMPLE_FMT_FLTP || frame->nb_samples <= 0 ||
        frame->nb_samples > PLAYER_AUDIO_MAX_FRAME_SAMPLES || !frame->extended_data) {
        LUMEN_LOGW("unsupported decoded audio frame");
        return;
    }

    int64_t pts = frame_time_us(frame, time_base);
    SDL_LockMutex(player->mutex);
    if (!player->audio_epoch_set && pts != AV_NOPTS_VALUE) {
        player->audio_epoch_set = true;
        player->audio_epoch_us = pts;
    }
    int64_t relative = pts == AV_NOPTS_VALUE || !player->audio_epoch_set
                           ? player->clock_us
                           : pts - player->audio_epoch_us;
    if (relative < 0) {
        relative = 0;
    }
    SDL_UnlockMutex(player->mutex);
    player_wait_for_clock(player, relative);

    int channels = frame->channels > 0 ? frame->channels : 1;
    const float *left = (const float *) frame->extended_data[0];
    const float *right = channels > 1 ? (const float *) frame->extended_data[1] : left;
    int volume;
    SDL_LockMutex(player->mutex);
    volume = player->volume;
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    SDL_UnlockMutex(player->mutex);

    size_t samples = (size_t) frame->nb_samples;
    for (size_t i = 0; i < samples; i++) {
        int16_t l = float_to_s16(left[i]);
        int16_t r = float_to_s16(right[i]);
        player->audio_scratch[i * 2] = (int16_t) ((int) l * volume / 100);
        player->audio_scratch[i * 2 + 1] = (int16_t) ((int) r * volume / 100);
    }
    size_t bytes = samples * PLAYER_AUDIO_CHANNELS * sizeof(int16_t);
    SDL_LockMutex(player->mutex);
    while (player->audio_count + bytes > PLAYER_AUDIO_RING && player->audio_count > 0) {
        size_t drop = player->audio_count + bytes - PLAYER_AUDIO_RING;
        if (drop > player->audio_count) {
            drop = player->audio_count;
        }
        player->audio_head = (player->audio_head + drop) % PLAYER_AUDIO_RING;
        player->audio_count -= drop;
    }
    if (bytes <= PLAYER_AUDIO_RING) {
        size_t tail = (player->audio_head + player->audio_count) % PLAYER_AUDIO_RING;
        size_t first = PLAYER_AUDIO_RING - tail;
        if (first > bytes) {
            first = bytes;
        }
        memcpy(player->audio_ring + tail, player->audio_scratch, first);
        if (bytes > first) {
            memcpy(player->audio_ring, player->audio_scratch + first, bytes - first);
        }
        player->audio_count += bytes;
    }
    SDL_CondBroadcast(player->cond);
    SDL_UnlockMutex(player->mutex);
}

/* Between packets, only receive already-decoded frames. Sending NULL here
 * would start the decoder's flush state and make the next packet fail. */
static void
player_receive_video(lumen_player *player, pipeline *pipe)
{
    if (!pipe->video_codec) {
        return;
    }
    for (;;) {
        av_frame_unref(pipe->frame);
        int result = avcodec_receive_frame(pipe->video_codec, pipe->frame);
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF || result < 0) {
            break;
        }
        player_emit_video(player, pipe->frame, pipe->video_codec->pkt_timebase);
    }
}

static void
player_receive_audio(lumen_player *player, pipeline *pipe)
{
    if (!pipe->audio_codec) {
        return;
    }
    for (;;) {
        av_frame_unref(pipe->frame);
        int result = avcodec_receive_frame(pipe->audio_codec, pipe->frame);
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF || result < 0) {
            break;
        }
        player_emit_audio(player, pipe->frame, pipe->audio_codec->pkt_timebase);
    }
}

static void
pipeline_flush(lumen_player *player, pipeline *pipe)
{
    if (!pipe) {
        return;
    }
    if (pipe->video_codec) {
        avcodec_send_packet(pipe->video_codec, NULL);
        player_receive_video(player, pipe);
    }
    if (pipe->audio_codec) {
        avcodec_send_packet(pipe->audio_codec, NULL);
        player_receive_audio(player, pipe);
    }
}

static bool
player_decode_packet(lumen_player *player, pipeline *pipe, AVPacket *packet)
{
    if (pipe->video_codec && packet->stream_index == pipe->video_stream) {
        int result = avcodec_send_packet(pipe->video_codec, packet);
        if (result == AVERROR(EAGAIN)) {
            player_receive_video(player, pipe);
            result = avcodec_send_packet(pipe->video_codec, packet);
        }
        if (result == 0) {
            player_receive_video(player, pipe);
        } else if (result < 0) {
            player_fail(player, "Video decode failed");
            return false;
        }
    }
    if (pipe->audio_codec && packet->stream_index == pipe->audio_stream) {
        int result = avcodec_send_packet(pipe->audio_codec, packet);
        if (result == AVERROR(EAGAIN)) {
            player_receive_audio(player, pipe);
            result = avcodec_send_packet(pipe->audio_codec, packet);
        }
        if (result == 0) {
            player_receive_audio(player, pipe);
        } else if (result < 0) {
            LUMEN_LOGW("audio decode failed");
        }
    }
    return true;
}

static bool
pipeline_step(lumen_player *player, pipeline *pipe)
{
    if (!pipe || pipe->eof || !pipe->format) {
        return false;
    }
    AVPacket packet;
    memset(&packet, 0, sizeof(packet));
    int result = av_read_frame(pipe->format, &packet);
    if (result < 0) {
        pipe->eof = true;
        pipeline_flush(player, pipe);
        return false;
    }
    bool ok = player_decode_packet(player, pipe, &packet);
    av_packet_unref(&packet);
    return ok;
}

static void
audio_callback(void *userdata, Uint8 *stream, int length)
{
    lumen_player *player = (lumen_player *) userdata;
    SDL_memset(stream, 0, (size_t) length);
    if (!player || length <= 0) {
        return;
    }
    SDL_LockMutex(player->mutex);
    if (player->paused || player->stop) {
        SDL_UnlockMutex(player->mutex);
        return;
    }
    size_t amount = (size_t) length;
    if (amount > player->audio_count) {
        amount = player->audio_count;
    }
    if (amount) {
        size_t first = PLAYER_AUDIO_RING - player->audio_head;
        if (first > amount) {
            first = amount;
        }
        memcpy(stream, player->audio_ring + player->audio_head, first);
        if (amount > first) {
            memcpy(stream + first, player->audio_ring, amount - first);
        }
        player->audio_head = (player->audio_head + amount) % PLAYER_AUDIO_RING;
        player->audio_count -= amount;
    }
    SDL_UnlockMutex(player->mutex);
}

static int
player_thread(void *userdata)
{
    lumen_player *player = (lumen_player *) userdata;
    lumen_hls_playlist master;
    char base[LUMEN_HLS_URL_MAX];

    player_set_status(player, "Loading playlist…");
    wf_status st = source_download(player->api, player->kind, player->key, NULL,
                                   NULL, base, sizeof(base), &master, NULL);
    if (st != WF_OK) {
        LUMEN_LOGE("master playlist failed (%d)", (int) st);
        player_fail(player, "Playlist unavailable");
        return 0;
    }
    const lumen_hls_variant *variant = lumen_hls_select_variant(&master, player->max_width);
    if (!variant) {
        player_fail(player, "No compatible H.264 rendition is available");
        return 0;
    }
    char video_track[32];
    int track_number = variant->track > 0 ? variant->track : 1;
    snprintf(video_track, sizeof(video_track), "%d", track_number);

    char audio_track[32] = {0};
    bool have_aac_audio =
        lumen_hls_select_audio(&master, "mp4a", audio_track, sizeof(audio_track)) &&
        strcmp(audio_track, video_track) != 0;

    player_set_status(player, "Loading video…");
    if (!pipeline_open(&player->video, player, video_track, master.sid[0] ? master.sid : NULL,
                       true, true, true)) {
        return 0;
    }
    player->video_ready = true;
    if (!player->video.video_open) {
        player_fail(player, "No compatible H.264 video was found");
        return 0;
    }

    if (!player->video.audio_open && have_aac_audio) {
        player_set_status(player, "Loading audio…");
        if (!pipeline_open(&player->audio, player, audio_track,
                           master.sid[0] ? master.sid : NULL, false, true, false) ||
            !player->audio.audio_open) {
            pipeline_close(&player->audio);
            LUMEN_LOGW("AAC rendition could not be opened; continuing without audio");
        } else {
            player->audio_ready = true;
        }
    }

    bool audio_device_wanted = player->video.audio_open || player->audio.audio_open;
    SDL_LockMutex(player->mutex);
    player->clock_us = 0;
    player->last_tick = SDL_GetTicks();
    SDL_CondBroadcast(player->cond);
    SDL_UnlockMutex(player->mutex);
    player_set_status(player, audio_device_wanted ? "Playing…" : "Playing without audio");
    if (audio_device_wanted && player->audio_device) {
        SDL_PauseAudioDevice(player->audio_device, 0);
    }

    for (;;) {
        if (player_stopping(player)) {
            break;
        }
        SDL_LockMutex(player->mutex);
        bool failed = player->failed;
        SDL_UnlockMutex(player->mutex);
        if (failed) {
            break;
        }
        player_wait_until_paused_is_cleared(player);

        bool active = false;
        if (player->video_ready && !player->video.eof) {
            active = true;
            if (!pipeline_step(player, &player->video)) {
                /* EOF is handled below. */
            }
        }
        if (player->audio_ready && !player->audio.eof) {
            active = true;
            pipeline_step(player, &player->audio);
        }
        if (!active) {
            if (player->kind == LUMEN_MEDIA_VOD) {
                SDL_LockMutex(player->mutex);
                player->normal_end = true;
                SDL_CondBroadcast(player->cond);
                SDL_UnlockMutex(player->mutex);
                player_set_status(player, "Playback finished");
            } else {
                player_set_status(player, "Live stream ended");
            }
            break;
        }

        bool queue_full;
        SDL_LockMutex(player->mutex);
        queue_full = player->audio_count > PLAYER_AUDIO_RING / 2;
        SDL_UnlockMutex(player->mutex);
        if (queue_full) {
            player_wait(player, 10);
        }
    }
    if (player->audio_device) {
        SDL_PauseAudioDevice(player->audio_device, 1);
    }
    return 0;
}

lumen_player *
lumen_player_create(lumen_api *api, lumen_media_kind kind, const char *key,
                    const char *title, int volume, int max_width)
{
    if (!api || !lumen_media_key_usable(key)) {
        return NULL;
    }
    av_log_set_level(AV_LOG_ERROR);

    lumen_player *player = calloc(1, sizeof(*player));
    if (!player) {
        return NULL;
    }
    player->api = api;
    player->kind = kind;
    snprintf(player->key, sizeof(player->key), "%s", key);
    snprintf(player->title, sizeof(player->title), "%s", title ? title : "Lumen");
    player->volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    player->max_width = max_width > 0 ? max_width : 1280;
    player->mutex = SDL_CreateMutex();
    player->cond = SDL_CreateCond();
    if (!player->mutex || !player->cond) {
        lumen_player_destroy(player);
        return NULL;
    }
    player->last_tick = SDL_GetTicks();
    player_set_status(player, "Connecting to playback…");

    SDL_AudioSpec desired;
    SDL_AudioSpec obtained;
    SDL_memset(&desired, 0, sizeof(desired));
    desired.freq = PLAYER_AUDIO_RATE;
    desired.format = AUDIO_S16SYS;
    desired.channels = PLAYER_AUDIO_CHANNELS;
    desired.samples = PLAYER_AUDIO_SAMPLES;
    desired.callback = audio_callback;
    desired.userdata = player;
    player->audio_device = SDL_OpenAudioDevice(NULL, 0, &desired, &obtained, 0);
    if (player->audio_device) {
        player->audio_device_open = true;
        SDL_PauseAudioDevice(player->audio_device, 1);
    } else {
        LUMEN_LOGW("SDL audio device unavailable: %s", SDL_GetError());
    }

    player->thread = SDL_CreateThread(player_thread, "lumen-play", player);
    if (!player->thread) {
        LUMEN_LOGE("playback thread failed: %s", SDL_GetError());
        lumen_player_destroy(player);
        return NULL;
    }
    return player;
}

void
lumen_player_destroy(lumen_player *player)
{
    if (!player) {
        return;
    }
    if (player->audio_device) {
        SDL_PauseAudioDevice(player->audio_device, 1);
        SDL_LockAudioDevice(player->audio_device);
        SDL_UnlockAudioDevice(player->audio_device);
    }
    if (player->mutex) {
        SDL_LockMutex(player->mutex);
        player->stop = true;
        SDL_CondBroadcast(player->cond);
        SDL_UnlockMutex(player->mutex);
    }
    if (player->thread) {
        SDL_WaitThread(player->thread, NULL);
        player->thread = NULL;
    }
    if (player->audio_device) {
        SDL_CloseAudioDevice(player->audio_device);
        player->audio_device = 0;
    }
    pipeline_close(&player->video);
    pipeline_close(&player->audio);
    for (int i = 0; i < 2; i++) {
        if (player->textures[i].texture) {
            SDL_DestroyTexture(player->textures[i].texture);
        }
    }
    free(player->decode_pixels);
    free(player->display_pixels);
    if (player->cond) SDL_DestroyCond(player->cond);
    if (player->mutex) SDL_DestroyMutex(player->mutex);
    free(player);
}

void
lumen_player_update(lumen_player *player, uint32_t now)
{
    if (!player || !player->mutex) {
        return;
    }
    SDL_LockMutex(player->mutex);
    if (now < player->last_tick) {
        player->last_tick = now;
    }
    if (!player->paused) {
        player->clock_us += (int64_t) (now - player->last_tick) * 1000;
    }
    player->last_tick = now;
    SDL_CondBroadcast(player->cond);
    SDL_UnlockMutex(player->mutex);
}

bool
lumen_player_draw(lumen_player *player, lumen_render *render, const SDL_Rect *dst,
                  bool for_gamepad)
{
    (void) for_gamepad;
    if (!player || !render || !render->renderer || !dst || !player->mutex) {
        return false;
    }

    player_texture *slot = NULL;
    for (int i = 0; i < 2; i++) {
        if (player->textures[i].renderer == render->renderer) {
            slot = &player->textures[i];
            break;
        }
    }
    if (!slot) {
        for (int i = 0; i < 2; i++) {
            if (!player->textures[i].renderer) {
                slot = &player->textures[i];
                slot->renderer = render->renderer;
                break;
            }
        }
    }
    if (!slot) {
        return false;
    }

    SDL_LockMutex(player->mutex);
    int width = player->display_width;
    int height = player->display_height;
    if (width <= 0 || height <= 0 || !player->display_pixels) {
        SDL_UnlockMutex(player->mutex);
        return false;
    }
    if (!slot->texture || slot->width != width || slot->height != height) {
        if (slot->texture) {
            SDL_DestroyTexture(slot->texture);
            slot->texture = NULL;
        }
        slot->texture = SDL_CreateTexture(render->renderer, SDL_PIXELFORMAT_ARGB8888,
                                          SDL_TEXTUREACCESS_STREAMING, width, height);
        slot->width = width;
        slot->height = height;
    }
    if (slot->texture) {
        SDL_UpdateTexture(slot->texture, NULL, player->display_pixels,
                          (int) ((size_t) width * sizeof(uint32_t)));
    }
    SDL_UnlockMutex(player->mutex);
    if (!slot->texture) {
        return false;
    }

    float scale_x = dst->w > 0 ? (float) dst->w / (float) width : 0.0f;
    float scale_y = dst->h > 0 ? (float) dst->h / (float) height : 0.0f;
    float scale = scale_x < scale_y ? scale_x : scale_y;
    SDL_Rect target = {dst->x, dst->y, (int) ((float) width * scale),
                       (int) ((float) height * scale)};
    target.x += (dst->w - target.w) / 2;
    target.y += (dst->h - target.h) / 2;
    SDL_RenderCopy(render->renderer, slot->texture, NULL, &target);
    return true;
}

const char *
lumen_player_status(const lumen_player *player)
{
    /* Only the UI thread calls this, so a single snapshot buffer is safe. */
    static char snapshot[256];
    if (!player || !player->mutex) {
        return "No player";
    }
    SDL_LockMutex(player->mutex);
    snprintf(snapshot, sizeof(snapshot), "%s", player->status[player->status_active]);
    SDL_UnlockMutex(player->mutex);
    return snapshot;
}

uint64_t
lumen_player_elapsed_ms(const lumen_player *player)
{
    if (!player || !player->mutex) {
        return 0;
    }
    SDL_LockMutex(player->mutex);
    uint64_t elapsed = player->clock_us > 0 ? (uint64_t) player->clock_us / 1000 : 0;
    SDL_UnlockMutex(player->mutex);
    return elapsed;
}


bool
lumen_player_finished(const lumen_player *player)
{
    if (!player || !player->mutex) {
        return true;
    }
    SDL_LockMutex(player->mutex);
    bool finished = player->normal_end;
    SDL_UnlockMutex(player->mutex);
    return finished;
}

void
lumen_player_toggle_pause(lumen_player *player)
{
    if (!player || !player->mutex) {
        return;
    }
    SDL_LockMutex(player->mutex);
    player->paused = !player->paused;
    player->last_tick = SDL_GetTicks();
    SDL_CondBroadcast(player->cond);
    SDL_UnlockMutex(player->mutex);
    player_set_status(player, player->paused ? "Paused" : "Playing…");
}

void
lumen_player_stop(lumen_player *player)
{
    if (!player || !player->mutex) {
        return;
    }
    SDL_LockMutex(player->mutex);
    player->stop = true;
    player->normal_end = true;
    SDL_CondBroadcast(player->cond);
    SDL_UnlockMutex(player->mutex);
}

void
lumen_player_set_volume(lumen_player *player, int volume)
{
    if (!player || !player->mutex) {
        return;
    }
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    SDL_LockMutex(player->mutex);
    player->volume = volume;
    SDL_UnlockMutex(player->mutex);
}
