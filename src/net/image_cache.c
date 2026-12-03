#include "net/image_cache.h"
#include "net/body_share.h"
#include "net/image_fit.h"
#include "net/image_limits.h"
#include "net/image_retry.h"
#include "net/image_slots.h"
#include "util/cpu_thread.h"
#include "util/heap.h"
#include "util/log.h"
#include "util/redact.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wolfram/image.h>

#define IMAGE_URL_MAX 512
#define IMAGE_MAX_BYTES (256u * 1024u)
#define IMAGE_QUEUE_MAX 64
#define IMAGE_RETRY_BASE_MS 10000
#define IMAGE_RETRY_MAX_MS 60000
#define IMAGE_RETRY_MAX_FAILURES 5

typedef lumen_image_slot_state slot_state;

#define SLOT_EMPTY LUMEN_IMAGE_SLOT_EMPTY
#define SLOT_PENDING LUMEN_IMAGE_SLOT_PENDING
#define SLOT_DECODING LUMEN_IMAGE_SLOT_DECODING
#define SLOT_READY LUMEN_IMAGE_SLOT_READY
#define SLOT_FAILED LUMEN_IMAGE_SLOT_FAILED

typedef struct {
   char url[IMAGE_URL_MAX];
   wf_image_rgba decoded; /* decoded on the worker, uploaded on the main thread */
   SDL_Texture *texture;
   int texture_w;
   int texture_h;
   slot_state state;
   bool dirty;
   uint32_t failed_at;
   uint32_t used_at;
   uint8_t failures;
} image_slot;

struct lumen_image_cache {
   lumen_render *render;
   lumen_api *api;
   int entry_count;
   int max_dimension;
   image_slot *slots;

   SDL_mutex *mutex;
   SDL_cond *wake;
   lumen_cpu_thread *worker;
   int queue[IMAGE_QUEUE_MAX];
   int queue_head;
   int queue_count;
   bool stop;
   bool shares_bodies;
};

/* Downloaded bodies shared by every image cache (TV and GamePad), so a
 * thumbnail both screens show is fetched once. Created with the first cache
 * and freed with the last; both happen on the main thread. */
static struct {
   SDL_mutex *lock;
   SDL_cond *done;
   lumen_body_share share;
   int caches;
} s_bodies;

#define BODY_WAIT_SLICE_MS 200

static bool
bodies_acquire(void)
{
   if (s_bodies.caches == 0) {
      s_bodies.lock = SDL_CreateMutex();
      s_bodies.done = SDL_CreateCond();
      if (!s_bodies.lock || !s_bodies.done) {
         if (s_bodies.lock) SDL_DestroyMutex(s_bodies.lock);
         if (s_bodies.done) SDL_DestroyCond(s_bodies.done);
         s_bodies.lock = NULL;
         s_bodies.done = NULL;
         return false;
      }
      lumen_body_share_init(&s_bodies.share, 1);
   }
   SDL_LockMutex(s_bodies.lock);
   s_bodies.caches++;
   s_bodies.share.consumers = s_bodies.caches;
   SDL_UnlockMutex(s_bodies.lock);
   return true;
}

/* Call only after the cache's worker has been joined. */
static void
bodies_release(void)
{
   if (s_bodies.caches == 0) {
      return;
   }
   SDL_LockMutex(s_bodies.lock);
   s_bodies.caches--;
   s_bodies.share.consumers = s_bodies.caches > 0 ? s_bodies.caches : 1;
   SDL_UnlockMutex(s_bodies.lock);
   if (s_bodies.caches == 0) {
      lumen_body_share_clear(&s_bodies.share);
      SDL_DestroyCond(s_bodies.done);
      SDL_DestroyMutex(s_bodies.lock);
      s_bodies.lock = NULL;
      s_bodies.done = NULL;
   }
}

static bool
cache_stopping(lumen_image_cache *cache)
{
   SDL_LockMutex(cache->mutex);
   bool stop = cache->stop;
   SDL_UnlockMutex(cache->mutex);
   return stop;
}

/* Fetch a thumbnail body, sharing it with the other screen's cache. A cache
 * that finds the URL in flight waits for that download instead of starting
 * its own; if it fails, the waiter fetches it itself. */
static wf_status
fetch_shared(lumen_image_cache *cache, const char *url, unsigned char **raw, size_t *len)
{
   for (;;) {
      SDL_LockMutex(s_bodies.lock);
      lumen_body_action action =
          lumen_body_share_begin(&s_bodies.share, url, SDL_GetTicks(), raw, len);
      if (action == LUMEN_BODY_WAIT) {
         SDL_CondWaitTimeout(s_bodies.done, s_bodies.lock, BODY_WAIT_SLICE_MS);
         SDL_UnlockMutex(s_bodies.lock);
         if (cache_stopping(cache)) {
            return WF_ERR_STATE;
         }
         continue;
      }
      SDL_UnlockMutex(s_bodies.lock);
      if (action == LUMEN_BODY_HIT) {
         LUMEN_LOGD("thumbnail body shared: %zu bytes", *len);
         return WF_OK;
      }

      wf_status status = lumen_api_fetch_public(cache->api, url, IMAGE_MAX_BYTES, raw, len);
      if (action == LUMEN_BODY_FETCH) {
         SDL_LockMutex(s_bodies.lock);
         lumen_body_share_finish(&s_bodies.share, url, status == WF_OK ? *raw : NULL,
                                 status == WF_OK ? *len : 0, SDL_GetTicks());
         SDL_CondBroadcast(s_bodies.done);
         SDL_UnlockMutex(s_bodies.lock);
      }
      return status;
   }
}

static void
mark_failed(image_slot *slot)
{
   lumen_image_retry_fail(&slot->failures, &slot->failed_at, SDL_GetTicks(),
                          IMAGE_RETRY_MAX_FAILURES);
   slot->dirty = false;
   slot->state = SLOT_FAILED;
}

static int
fetch_thread(void *userdata)
{
   lumen_image_cache *cache = (lumen_image_cache *) userdata;

   for (;;) {
      int index;
      char url[IMAGE_URL_MAX];
      unsigned char *raw = NULL;
      size_t len = 0;
      wf_status status;
      wf_image_rgba image = {0};

      SDL_LockMutex(cache->mutex);
      while (!cache->stop && cache->queue_count == 0) {
         SDL_CondWait(cache->wake, cache->mutex);
      }
      if (cache->stop) {
         SDL_UnlockMutex(cache->mutex);
         break;
      }
      index = cache->queue[cache->queue_head];
      cache->queue_head = (cache->queue_head + 1) % IMAGE_QUEUE_MAX;
      cache->queue_count--;
      snprintf(url, sizeof(url), "%s", cache->slots[index].url);
      SDL_UnlockMutex(cache->mutex);

      char shown[LUMEN_URL_LOG_MAX];
      lumen_redact_url(url, shown, sizeof(shown));
      LUMEN_LOGD("thumbnail fetch: %s", shown);
      status = fetch_shared(cache, url, &raw, &len);
      /* Decode on the worker core, so the main thread only uploads. */
      wf_status decode_status = WF_ERR_STATE;
      if (status == WF_OK && raw) {
         decode_status = wf_image_decode_rgba(raw, len, cache->max_dimension, &image);
      }
      free(raw);
      raw = NULL;
      LUMEN_LOGD("thumbnail fetch: %s -> status %d, %zu bytes", shown, (int) status, len);

      SDL_LockMutex(cache->mutex);
      if (cache->slots[index].state == SLOT_PENDING &&
          strncmp(cache->slots[index].url, url, IMAGE_URL_MAX - 1) == 0) {
         if (status == WF_OK && decode_status == WF_OK && image.pixels) {
            wf_image_rgba_free(&cache->slots[index].decoded);
            cache->slots[index].decoded = image;
            cache->slots[index].state = SLOT_READY;
            /* Keep any retry count until the upload succeeds. A decode that
             * fails must still grow the backoff. */
            image.pixels = NULL;
         } else {
            mark_failed(&cache->slots[index]);
         }
      }
      SDL_UnlockMutex(cache->mutex);
      wf_image_rgba_free(&image);
   }
   return 0;
}

lumen_image_cache *
lumen_image_cache_create(lumen_render *render, lumen_api *api, int entries,
                         int max_decode_dimension)
{
   if (!render || !api || entries < 1) {
      return NULL;
   }

   lumen_image_cache *cache = calloc(1, sizeof(*cache));
   if (!cache) {
      return NULL;
   }
   cache->render = render;
   cache->api = api;
   cache->entry_count = entries > IMAGE_QUEUE_MAX ? IMAGE_QUEUE_MAX : entries;
   cache->max_dimension = lumen_image_safe_dimension(max_decode_dimension);
   cache->slots = calloc((size_t) cache->entry_count, sizeof(*cache->slots));
   cache->mutex = SDL_CreateMutex();
   cache->wake = SDL_CreateCond();
   if (!cache->slots || !cache->mutex || !cache->wake) {
      lumen_image_cache_destroy(cache);
      return NULL;
   }
   if (!bodies_acquire()) {
      lumen_image_cache_destroy(cache);
      return NULL;
   }
   cache->shares_bodies = true;
   cache->worker = lumen_cpu_thread_start("lumen-images", fetch_thread, cache,
                                          LUMEN_CORE_DECODE);
   if (!cache->worker) {
      LUMEN_LOGE("image loader thread could not start");
      lumen_image_cache_destroy(cache);
      return NULL;
   }
   return cache;
}

void
lumen_image_cache_destroy(lumen_image_cache *cache)
{
   if (!cache) {
      return;
   }
   if (cache->worker) {
      SDL_LockMutex(cache->mutex);
      cache->stop = true;
      SDL_CondBroadcast(cache->wake);
      SDL_UnlockMutex(cache->mutex);
      lumen_cpu_thread_join(cache->worker);
      cache->worker = NULL;
   }
   if (cache->shares_bodies) {
      bodies_release();
      cache->shares_bodies = false;
   }
   if (cache->slots) {
      for (int i = 0; i < cache->entry_count; i++) {
         image_slot *slot = &cache->slots[i];
         wf_image_rgba_free(&slot->decoded);
         if (slot->texture) {
            SDL_DestroyTexture(slot->texture);
         }
      }
   }
   if (cache->wake) {
      SDL_DestroyCond(cache->wake);
   }
   if (cache->mutex) {
      SDL_DestroyMutex(cache->mutex);
   }
   free(cache->slots);
   free(cache);
}

void
lumen_image_cache_request(lumen_image_cache *cache, const char *url)
{
   if (!cache || !url || url[0] == '\0') {
      return;
   }

   uint32_t now = SDL_GetTicks();
   SDL_LockMutex(cache->mutex);
   int index = -1;
   bool retry_existing = false;
   lumen_image_slot_view views[IMAGE_QUEUE_MAX];

   for (int i = 0; i < cache->entry_count; i++) {
      image_slot *slot = &cache->slots[i];
      if (strncmp(slot->url, url, IMAGE_URL_MAX - 1) != 0) {
         continue;
      }
      if (slot->state == SLOT_READY && !slot->dirty) {
         slot->used_at = now;
         SDL_UnlockMutex(cache->mutex);
         return;
      }
      if (slot->state == SLOT_PENDING || slot->state == SLOT_DECODING) {
         SDL_UnlockMutex(cache->mutex);
         return;
      }
      if (slot->state == SLOT_FAILED &&
          !lumen_image_retry_due(slot->failures, slot->failed_at, now,
                                 IMAGE_RETRY_MAX_FAILURES, IMAGE_RETRY_BASE_MS,
                                 IMAGE_RETRY_MAX_MS)) {
         SDL_UnlockMutex(cache->mutex);
         return;
      }
      index = i;
      retry_existing = true;
      break;
   }

   if (index < 0) {
      for (int i = 0; i < cache->entry_count; i++) {
         const image_slot *slot = &cache->slots[i];
         views[i].state = slot->state;
         views[i].dirty = slot->dirty;
         views[i].has_texture = slot->texture != NULL;
         views[i].used_at = slot->used_at;
      }
      index = lumen_image_slot_for_request(views, cache->entry_count, now);
   }
   if (index < 0 || cache->queue_count >= IMAGE_QUEUE_MAX) {
      SDL_UnlockMutex(cache->mutex);
      return;
   }

   image_slot *slot = &cache->slots[index];
   wf_image_rgba_free(&slot->decoded);
   if (slot->texture) {
      SDL_DestroyTexture(slot->texture);
      slot->texture = NULL;
   }
   slot->texture_w = slot->texture_h = 0;
   slot->dirty = false;
   slot->used_at = now;
   slot->state = SLOT_PENDING;
   if (!retry_existing) {
      slot->failures = 0;
      slot->failed_at = 0;
   }
   snprintf(slot->url, sizeof(slot->url), "%s", url);

   cache->queue[(cache->queue_head + cache->queue_count) % IMAGE_QUEUE_MAX] = index;
   cache->queue_count++;
   SDL_CondSignal(cache->wake);
   SDL_UnlockMutex(cache->mutex);
}

static SDL_Texture *
upload_texture(lumen_image_cache *cache, wf_image_rgba *source, int *out_w, int *out_h)
{
   if (!out_w || !out_h || !source) {
      return NULL;
   }
   /* Take ownership of the decoded pixels; the caller's copy is cleared. */
   wf_image_rgba image = *source;
   source->pixels = NULL;
   source->width = 0;
   source->height = 0;
   if (!image.pixels || image.width <= 0 || image.height <= 0) {
      wf_image_rgba_free(&image);
      return NULL;
   }
   SDL_Texture *texture =
       SDL_CreateTexture(cache->render->renderer, SDL_PIXELFORMAT_RGBA8888,
                         SDL_TEXTUREACCESS_STATIC, image.width, image.height);
   lumen_heap_log("after SDL_CreateTexture");
   if (texture && SDL_UpdateTexture(texture, NULL, image.pixels,
                                    (int) image.width * 4) != 0) {
      SDL_DestroyTexture(texture);
      texture = NULL;
   }
   /* wf_image_rgba_free clears the dimensions along with the pixels, so keep
    * them before releasing the decoded buffer. */
   int width = 0;
   int height = 0;
   bool have_dimensions =
       lumen_image_snapshot_dimensions(image.width, image.height, &width, &height);
   wf_image_rgba_free(&image);
   if (!texture || !have_dimensions) {
      if (texture) {
         SDL_DestroyTexture(texture);
      }
      return NULL;
   }
   *out_w = width;
   *out_h = height;
   return texture;
}

void
lumen_image_cache_pump(lumen_image_cache *cache)
{
   if (!cache) {
      return;
   }

   for (int i = 0; i < cache->entry_count; i++) {
      image_slot *slot = &cache->slots[i];
      wf_image_rgba pixels = {0};

      SDL_LockMutex(cache->mutex);
      if (slot->state == SLOT_READY && slot->decoded.pixels && !slot->texture) {
         pixels = slot->decoded;
         slot->decoded.pixels = NULL;
         slot->decoded.width = 0;
         slot->decoded.height = 0;
         slot->state = SLOT_DECODING;
      }
      SDL_UnlockMutex(cache->mutex);
      if (!pixels.pixels) {
         continue;
      }

      int w = 0;
      int h = 0;
      SDL_Texture *texture = upload_texture(cache, &pixels, &w, &h);
      wf_image_rgba_free(&pixels);
      lumen_heap_log("image after upload");

      SDL_LockMutex(cache->mutex);
      if (slot->state == SLOT_DECODING) {
         if (slot->texture) {
            SDL_DestroyTexture(slot->texture);
         }
         slot->texture = texture;
         slot->texture_w = w;
         slot->texture_h = h;
         slot->dirty = false;
         if (texture) {
            lumen_image_retry_clear(&slot->failures, &slot->failed_at);
            slot->state = SLOT_READY;
         } else {
            mark_failed(slot);
         }
      } else if (texture) {
         SDL_DestroyTexture(texture);
      }
      SDL_UnlockMutex(cache->mutex);
   }
}

void
lumen_image_cache_flush(lumen_image_cache *cache)
{
   if (!cache) {
      return;
   }
   SDL_LockMutex(cache->mutex);
   for (int i = 0; i < cache->entry_count; i++) {
      image_slot *slot = &cache->slots[i];
      if (slot->texture) {
         SDL_DestroyTexture(slot->texture);
         slot->texture = NULL;
         slot->texture_w = slot->texture_h = 0;
      }
      if (slot->state == SLOT_READY) {
         slot->dirty = true;
      }
   }
   SDL_UnlockMutex(cache->mutex);
}

bool
lumen_image_cache_draw(lumen_image_cache *cache, const char *url, const SDL_Rect *dst,
                       lumen_image_fit fit)
{
   if (!cache || !url || !dst) {
      return false;
   }

   SDL_Texture *texture = NULL;
   int tw = 0;
   int th = 0;
   SDL_LockMutex(cache->mutex);
   for (int i = 0; i < cache->entry_count; i++) {
      image_slot *slot = &cache->slots[i];
      if (slot->texture && strncmp(slot->url, url, IMAGE_URL_MAX - 1) == 0) {
         texture = slot->texture;
         tw = slot->texture_w;
         th = slot->texture_h;
         slot->used_at = SDL_GetTicks();
         break;
      }
   }
   SDL_UnlockMutex(cache->mutex);
   if (!texture || tw <= 0 || th <= 0) {
      return false;
   }

   lumen_image_rect target = {dst->x, dst->y, dst->w, dst->h};
   lumen_image_rect fitted = {0};
   lumen_image_rect src = {0};
   if (!lumen_image_fit_rect(tw, th, &target, fit, &fitted, &src)) {
      return false;
   }
   SDL_Rect out = {fitted.x, fitted.y, fitted.w, fitted.h};
   if (fit == LUMEN_IMAGE_COVER) {
      SDL_Rect clip = *dst;
      SDL_Rect crop = {src.x, src.y, src.w, src.h};
      SDL_RenderSetClipRect(cache->render->renderer, &clip);
      SDL_RenderCopy(cache->render->renderer, texture, &crop, &out);
      SDL_RenderSetClipRect(cache->render->renderer, NULL);
      return true;
   }
   SDL_RenderCopy(cache->render->renderer, texture, NULL, &out);
   return true;
}
