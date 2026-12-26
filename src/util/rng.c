/* fsync() under -std=c11. */
#define _POSIX_C_SOURCE 200809L

#include "util/rng.h"
#include "util/log.h"
#include "util/paths.h"
#include "util/rng_stream.h"
#include "util/seed_store.h"

#include <mbedtls/sha256.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#ifdef __WIIU__
#include <coreinit/time.h>
#else
#include <time.h>
#endif

#ifdef LUMEN_HAS_WOLFRAM
#include <wolfram/wiiu.h>
#endif

#define SEED_SIZE LUMEN_SEED_SIZE

static unsigned char s_key[32];
static lumen_rng_stream s_stream;
static bool s_ready;

static void
hash_block(unsigned int counter, unsigned char out[32])
{
   mbedtls_sha256_context ctx;
   mbedtls_sha256_init(&ctx);
   mbedtls_sha256_starts_ret(&ctx, 0);
   mbedtls_sha256_update(&ctx, s_key, sizeof(s_key));
   mbedtls_sha256_update(&ctx, (const unsigned char *) &counter, sizeof(counter));
   mbedtls_sha256_finish_ret(&ctx, out);
   mbedtls_sha256_free(&ctx);
}

int
lumen_rng_random(void *userdata, unsigned char *output, size_t len)
{
   unsigned char block[32];
   (void) userdata;

   if (!s_ready || !output) {
      return -1;
   }

   while (len > 0) {
      size_t take = len < sizeof(block) ? len : sizeof(block);
      hash_block(lumen_rng_stream_next(&s_stream), block);
      memcpy(output, block, take);
      output += take;
      len -= take;
   }
   memset(block, 0, sizeof(block));
   return 0;
}

/* Key both generators from this start's seed and derive the next one. */
static bool
key_generators(void *ctx, const unsigned char seed[SEED_SIZE],
               unsigned char next[SEED_SIZE])
{
   (void) ctx;

   /* Mix the installation seed with a domain separator into the DRBG key. */
   static const char label[] = "Lumen TLS DRBG v1";
   mbedtls_sha256_context sha;
   mbedtls_sha256_init(&sha);
   mbedtls_sha256_starts_ret(&sha, 0);
   mbedtls_sha256_update(&sha, seed, SEED_SIZE);
   mbedtls_sha256_update(&sha, (const unsigned char *) label, sizeof(label) - 1);
   mbedtls_sha256_finish_ret(&sha, s_key);
   mbedtls_sha256_free(&sha);
   lumen_rng_stream_reset(&s_stream, 0);
   s_ready = true;

#ifdef LUMEN_HAS_WOLFRAM
   if (wf_wiiu_set_entropy_seed(seed, SEED_SIZE) != WF_OK) {
      LUMEN_LOGE("Wolfram rejected the Wii U entropy seed");
      return false;
   }
   /* Wolfram owns the rotation so its own DRBG fails closed if persistence
    * does not happen. */
   return wf_wiiu_rotate_entropy_seed(next, SEED_SIZE) == WF_OK;
#else
   return lumen_rng_random(NULL, next, SEED_SIZE) == 0;
#endif
}

bool
lumen_rng_init(const char *seed_path, const char *state_path)
{
#ifdef __WIIU__
   uint64_t wall_time = (uint64_t) OSGetTime();
   uint64_t tick = (uint64_t) OSGetSystemTime();
#else
   uint64_t wall_time = (uint64_t) time(NULL);
   uint64_t tick = (uint64_t) clock();
#endif

   /* A deterministic DRBG must never be seeded with the same bytes twice, so
    * a start whose next seed cannot be stored is refused. */
   static const lumen_seed_card card = {rename, fsync};
   if (!lumen_seed_boot(seed_path, state_path, wall_time, tick, &card,
                        key_generators, NULL)) {
      LUMEN_LOGE("could not load or rotate the entropy seed (%s, %s.tmp, %s)",
                 state_path ? state_path : "(null)",
                 state_path ? state_path : "(null)",
                 seed_path ? seed_path : "(null)");
      lumen_rng_shutdown();
      return false;
   }

#ifdef LUMEN_HAS_WOLFRAM
   wf_wiiu_commit_entropy_rotation();
#endif
   return true;
}

void
lumen_rng_shutdown(void)
{
   memset(s_key, 0, sizeof(s_key));
   lumen_rng_stream_reset(&s_stream, 0);
   s_ready = false;
}

bool
lumen_rng_ready(void)
{
   return s_ready;
}
