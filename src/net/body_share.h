#pragma once

/* Single-flight sharing of downloaded image bodies between the TV and
 * GamePad image caches, so a thumbnail both screens ask for is downloaded
 * once. Pure bookkeeping with no SDL or network dependency: the caller holds
 * its own lock around every call, which keeps this host-testable.
 *
 * Bounded: a fixed slot count and a byte ceiling. URLs are keys only and are
 * never logged here. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LUMEN_BODY_SHARE_SLOTS 4
#define LUMEN_BODY_SHARE_URL_MAX 512
#define LUMEN_BODY_SHARE_MAX_BYTES (1024u * 1024u)

typedef enum {
   LUMEN_BODY_SLOT_FREE = 0,
   LUMEN_BODY_SLOT_FETCHING,
   LUMEN_BODY_SLOT_READY,
} lumen_body_slot_state;

typedef struct {
   char url[LUMEN_BODY_SHARE_URL_MAX];
   lumen_body_slot_state state;
   unsigned char *data;
   size_t len;
   int readers_left; /* other consumers that may still take this body */
   uint32_t used_at;
} lumen_body_slot;

typedef struct {
   lumen_body_slot slots[LUMEN_BODY_SHARE_SLOTS];
   size_t bytes;
   int consumers; /* how many caches share bodies; 2 for TV + GamePad */
} lumen_body_share;

typedef enum {
   LUMEN_BODY_FETCH,  /* caller claimed the URL: fetch it, then call finish */
   LUMEN_BODY_WAIT,   /* another consumer is fetching it: wait and ask again */
   LUMEN_BODY_HIT,    /* *out holds a copy of the body; caller frees it */
   LUMEN_BODY_BYPASS, /* no slot free or URL too long: fetch without sharing */
} lumen_body_action;

void lumen_body_share_init(lumen_body_share *share, int consumers);

lumen_body_action lumen_body_share_begin(lumen_body_share *share, const char *url,
                                         uint32_t now, unsigned char **out,
                                         size_t *out_len);

/* Report the result of a FETCH. data may be NULL on failure, which releases
 * the claim so a waiting consumer fetches it itself. The body is copied;
 * the caller keeps ownership of data. Bodies that would push the share over
 * its byte ceiling, after evicting older ready bodies, are not kept. */
void lumen_body_share_finish(lumen_body_share *share, const char *url,
                             const unsigned char *data, size_t len, uint32_t now);

void lumen_body_share_clear(lumen_body_share *share);
