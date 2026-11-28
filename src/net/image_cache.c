#include "net/image_cache.h"
#include "util/log.h"

#include <SDL_image.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IMAGE_URL_MAX 512
#define IMAGE_MAX_BYTES (256u * 1024u)
#define IMAGE_QUEUE_MAX 64

typedef enum {
   SLOT_EMPTY = 0,
   SLOT_PENDING,
   SLOT_DECODING,
   SLOT_READY,
   SLOT_FAILED,
} slot_state;

typedef struct {
   char url[IMAGE_URL_MAX];
   unsigned char *raw;
   size_t raw_len;
   SDL_Texture *texture;
   int texture_w;
   int texture_h;
   slot_state state;
   bool dirty;
} image_slot;

struct lumen_image_cache {
   lumen_render *render;
   lumen_api *api;
   int entry_count;
   int max_dimension;
   image_slot *slots;

   SDL_mutex *mutex;
   SDL_cond *wake;
   SDL_Thread *worker;
   int queue[IMAGE_QUEUE_MAX];
   int queue_head;
   int queue_count;
   bool stop;
};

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

      status = lumen_api_fetch_public(cache->api, url, IMAGE_MAX_BYTES, &raw, &len);

      SDL_LockMutex(cache->mutex);
      if (cache->slots[index].state == SLOT_PENDING &&
          strncmp(cache->slots[index].url, url, IMAGE_URL_MAX - 1) == 0) {
         if (status == WF_OK) {
            free(cache->slots[index].raw);
            cache->slots[index].raw = raw;
            cache->slots[index].raw_len = len;
            cache->slots[index].state = SLOT_READY;
            raw = NULL;
         } else {
            cache->slots[index].state = SLOT_FAILED;
         }
      }
      SDL_UnlockMutex(cache->mutex);
      free(raw);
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
   cache->max_dimension = max_decode_dimension > 0 ? max_decode_dimension : 320;
   cache->slots = calloc((size_t) cache->entry_count, sizeof(*cache->slots));
   cache->mutex = SDL_CreateMutex();
   cache->wake = SDL_CreateCond();
   if (!cache->slots || !cache->mutex || !cache->wake) {
      lumen_image_cache_destroy(cache);
      return NULL;
   }
   cache->worker = SDL_CreateThread(fetch_thread, "lumen-images", cache);
   if (!cache->worker) {
      LUMEN_LOGE("image loader thread failed: %s", SDL_GetError());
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
      SDL_WaitThread(cache->worker, NULL);
      cache->worker = NULL;
   }
   if (cache->slots) {
      for (int i = 0; i < cache->entry_count; i++) {
         image_slot *slot = &cache->slots[i];
         free(slot->raw);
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

   SDL_LockMutex(cache->mutex);
   for (int i = 0; i < cache->entry_count; i++) {
      image_slot *slot = &cache->slots[i];
      if (strncmp(slot->url, url, IMAGE_URL_MAX - 1) == 0) {
         SDL_UnlockMutex(cache->mutex);
         return;
      }
   }

   int index = -1;
   for (int i = 0; i < cache->entry_count; i++) {
      if (cache->slots[i].state == SLOT_EMPTY || cache->slots[i].state == SLOT_FAILED ||
          cache->slots[i].dirty) {
         index = i;
         break;
      }
   }
   if (index < 0 || cache->queue_count >= IMAGE_QUEUE_MAX) {
      SDL_UnlockMutex(cache->mutex);
      return;
   }

   image_slot *slot = &cache->slots[index];
   if (slot->raw) {
      free(slot->raw);
      slot->raw = NULL;
   }
   if (slot->texture) {
      SDL_DestroyTexture(slot->texture);
      slot->texture = NULL;
   }
   slot->raw_len = 0;
   slot->texture_w = slot->texture_h = 0;
   slot->dirty = false;
   slot->state = SLOT_PENDING;
   snprintf(slot->url, sizeof(slot->url), "%s", url);

   cache->queue[(cache->queue_head + cache->queue_count) % IMAGE_QUEUE_MAX] = index;
   cache->queue_count++;
   SDL_CondSignal(cache->wake);
   SDL_UnlockMutex(cache->mutex);
}

static SDL_Texture *
decode_bounded(lumen_image_cache *cache, const unsigned char *raw, size_t len,
               int *out_w, int *out_h)
{
   SDL_RWops *rw = SDL_RWFromMem((void *) raw, (int) len);
   if (!rw) {
      return NULL;
   }
   SDL_Surface *surface = IMG_Load_RW(rw, 1);
   if (!surface) {
      return NULL;
   }

   SDL_Surface *converted = SDL_ConvertSurfaceFormat(surface, SDL_PIXELFORMAT_ABGR8888, 0);
   SDL_FreeSurface(surface);
   if (!converted) {
      return NULL;
   }

   float scale = 1.0f;
   if (converted->w > cache->max_dimension || converted->h > cache->max_dimension) {
      scale = (float) cache->max_dimension /
              (float) (converted->w > converted->h ? converted->w : converted->h);
   }
   int target_w = converted->w;
   int target_h = converted->h;
   SDL_Surface *scaled = NULL;
   if (scale < 1.0f) {
      target_w = converted->w > 0 ? (int) (converted->w * scale) : 1;
      target_h = converted->h > 0 ? (int) (converted->h * scale) : 1;
      if (target_w < 1) target_w = 1;
      if (target_h < 1) target_h = 1;
      scaled = SDL_CreateRGBSurfaceWithFormat(0, target_w, target_h, 32,
                                              SDL_PIXELFORMAT_ABGR8888);
      if (!scaled) {
         SDL_FreeSurface(converted);
         return NULL;
      }
      SDL_SoftStretch(converted, NULL, scaled, NULL);
   }

   SDL_Texture *texture = SDL_CreateTextureFromSurface(cache->render->renderer,
                                                       scaled ? scaled : converted);
   SDL_FreeSurface(scaled);
   SDL_FreeSurface(converted);
   if (texture) {
      *out_w = target_w;
      *out_h = target_h;
   }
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
      unsigned char *raw = NULL;
      size_t len = 0;

      SDL_LockMutex(cache->mutex);
      if (slot->state == SLOT_READY && slot->raw && !slot->texture) {
         raw = slot->raw;
         len = slot->raw_len;
         slot->raw = NULL;
         slot->raw_len = 0;
         slot->state = SLOT_DECODING;
      }
      SDL_UnlockMutex(cache->mutex);
      if (!raw) {
         continue;
      }

      int w = 0;
      int h = 0;
      SDL_Texture *texture = decode_bounded(cache, raw, len, &w, &h);
      free(raw);

      SDL_LockMutex(cache->mutex);
      if (slot->state == SLOT_DECODING) {
         if (slot->texture) {
            SDL_DestroyTexture(slot->texture);
         }
         slot->texture = texture;
         slot->texture_w = w;
         slot->texture_h = h;
         slot->dirty = false;
         slot->state = texture ? SLOT_READY : SLOT_FAILED;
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
         break;
      }
   }
   SDL_UnlockMutex(cache->mutex);
   if (!texture || tw <= 0 || th <= 0) {
      return false;
   }

   SDL_Rect out = *dst;
   if (fit == LUMEN_IMAGE_CONTAIN) {
      float s = (float) dst->w / (float) tw;
      float sh = (float) dst->h / (float) th;
      if (sh < s) s = sh;
      out.w = (int) (tw * s);
      out.h = (int) (th * s);
      out.x += (dst->w - out.w) / 2;
      out.y += (dst->h - out.h) / 2;
   } else {
      float s = (float) dst->w / (float) tw;
      float sh = (float) dst->h / (float) th;
      if (sh > s) s = sh;
      out.w = (int) (tw * s);
      out.h = (int) (th * s);
      SDL_Rect clip = *dst;
      SDL_Rect src = {0, 0, tw, th};
      if (out.w > dst->w) {
         src.x = (tw - (int) (dst->w / s)) / 2;
         src.w = (int) (dst->w / s);
      }
      if (out.h > dst->h) {
         src.y = (th - (int) (dst->h / s)) / 2;
         src.h = (int) (dst->h / s);
      }
      SDL_RenderSetClipRect(cache->render->renderer, &clip);
      SDL_RenderCopy(cache->render->renderer, texture, &src, &out);
      SDL_RenderSetClipRect(cache->render->renderer, NULL);
      return true;
   }
   SDL_RenderCopy(cache->render->renderer, texture, NULL, &out);
   return true;
}
