#include "net/body_share.h"

#include <stdlib.h>
#include <string.h>

static void
release(lumen_body_share *share, lumen_body_slot *slot)
{
   if (slot->data) {
      share->bytes -= slot->len;
      free(slot->data);
   }
   memset(slot, 0, sizeof(*slot));
}

static lumen_body_slot *
find(lumen_body_share *share, const char *url)
{
   for (int i = 0; i < LUMEN_BODY_SHARE_SLOTS; i++) {
      lumen_body_slot *slot = &share->slots[i];
      if (slot->state != LUMEN_BODY_SLOT_FREE && strcmp(slot->url, url) == 0) {
         return slot;
      }
   }
   return NULL;
}

/* Oldest ready slot other than `keep`; unsigned ages survive tick wrap. */
static lumen_body_slot *
oldest_ready(lumen_body_share *share, uint32_t now, const lumen_body_slot *keep)
{
   lumen_body_slot *oldest = NULL;
   for (int i = 0; i < LUMEN_BODY_SHARE_SLOTS; i++) {
      lumen_body_slot *slot = &share->slots[i];
      if (slot == keep || slot->state != LUMEN_BODY_SLOT_READY) {
         continue;
      }
      if (!oldest || (uint32_t) (now - slot->used_at) > (uint32_t) (now - oldest->used_at)) {
         oldest = slot;
      }
   }
   return oldest;
}

void
lumen_body_share_init(lumen_body_share *share, int consumers)
{
   memset(share, 0, sizeof(*share));
   share->consumers = consumers < 1 ? 1 : consumers;
}

lumen_body_action
lumen_body_share_begin(lumen_body_share *share, const char *url, uint32_t now,
                       unsigned char **out, size_t *out_len)
{
   *out = NULL;
   *out_len = 0;
   if (!url || !url[0] || strlen(url) >= LUMEN_BODY_SHARE_URL_MAX) {
      return LUMEN_BODY_BYPASS;
   }

   lumen_body_slot *slot = find(share, url);
   if (slot && slot->state == LUMEN_BODY_SLOT_FETCHING) {
      return LUMEN_BODY_WAIT;
   }
   if (slot) {
      unsigned char *copy = malloc(slot->len);
      if (!copy) {
         return LUMEN_BODY_BYPASS;
      }
      memcpy(copy, slot->data, slot->len);
      *out = copy;
      *out_len = slot->len;
      slot->used_at = now;
      if (--slot->readers_left <= 0) {
         release(share, slot);
      }
      return LUMEN_BODY_HIT;
   }

   for (int i = 0; i < LUMEN_BODY_SHARE_SLOTS && !slot; i++) {
      if (share->slots[i].state == LUMEN_BODY_SLOT_FREE) {
         slot = &share->slots[i];
      }
   }
   if (!slot) {
      slot = oldest_ready(share, now, NULL);
      if (!slot) {
         return LUMEN_BODY_BYPASS;
      }
      release(share, slot);
   }
   strcpy(slot->url, url);
   slot->state = LUMEN_BODY_SLOT_FETCHING;
   slot->used_at = now;
   return LUMEN_BODY_FETCH;
}

void
lumen_body_share_finish(lumen_body_share *share, const char *url,
                        const unsigned char *data, size_t len, uint32_t now)
{
   if (!url) {
      return;
   }
   lumen_body_slot *slot = find(share, url);
   if (!slot || slot->state != LUMEN_BODY_SLOT_FETCHING) {
      return;
   }
   if (!data || len == 0 || len > LUMEN_BODY_SHARE_MAX_BYTES || share->consumers < 2) {
      release(share, slot);
      return;
   }
   while (share->bytes + len > LUMEN_BODY_SHARE_MAX_BYTES) {
      lumen_body_slot *victim = oldest_ready(share, now, slot);
      if (!victim) {
         release(share, slot);
         return;
      }
      release(share, victim);
   }
   unsigned char *copy = malloc(len);
   if (!copy) {
      release(share, slot);
      return;
   }
   memcpy(copy, data, len);
   slot->data = copy;
   slot->len = len;
   share->bytes += len;
   slot->state = LUMEN_BODY_SLOT_READY;
   slot->readers_left = share->consumers - 1;
   slot->used_at = now;
}

void
lumen_body_share_clear(lumen_body_share *share)
{
   for (int i = 0; i < LUMEN_BODY_SHARE_SLOTS; i++) {
      release(share, &share->slots[i]);
   }
}
