#include "util/rng.h"
#include "util/log.h"
#include "util/paths.h"
#include "util/rng_stream.h"

#include <mbedtls/sha256.h>
#include <stdio.h>
#include <string.h>

#ifdef LUMEN_HAS_WOLFRAM
#include <wolfram/wiiu.h>
#endif

#define SEED_SIZE 64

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

static bool
read_seed(const char *path, unsigned char seed[SEED_SIZE])
{
   FILE *f = fopen(path, "rb");
   if (!f) {
      return false;
   }
   size_t n = fread(seed, 1, SEED_SIZE, f);
   fclose(f);
   return n == SEED_SIZE;
}

static bool
write_seed(const char *path, const unsigned char seed[SEED_SIZE])
{
   char tmp[LUMEN_PATH_MAX];
   if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) < 0 ||
       strlen(tmp) >= sizeof(tmp)) {
      return false;
   }

   FILE *f = fopen(tmp, "wb");
   if (!f) {
      return false;
   }
   bool ok = fwrite(seed, 1, SEED_SIZE, f) == SEED_SIZE;
   if (fclose(f) != 0) {
      ok = false;
   }
   if (!ok) {
      remove(tmp);
      return false;
   }
   if (rename(tmp, path) != 0) {
      remove(tmp);
      return false;
   }
   return true;
}

bool
lumen_rng_init(const char *seed_path)
{
   unsigned char seed[SEED_SIZE];
   unsigned char next[SEED_SIZE];

   if (!seed_path || !read_seed(seed_path, seed)) {
      LUMEN_LOGE("no per-installation entropy seed at %s", seed_path ? seed_path : "(null)");
      return false;
   }

   /* Mix the installation seed with a domain separator into the DRBG key. */
   static const char label[] = "Lumen TLS DRBG v1";
   mbedtls_sha256_context ctx;
   mbedtls_sha256_init(&ctx);
   mbedtls_sha256_starts_ret(&ctx, 0);
   mbedtls_sha256_update(&ctx, seed, sizeof(seed));
   mbedtls_sha256_update(&ctx, (const unsigned char *) label, sizeof(label) - 1);
   mbedtls_sha256_finish_ret(&ctx, s_key);
   mbedtls_sha256_free(&ctx);
   lumen_rng_stream_reset(&s_stream, 0);
   s_ready = true;

#ifdef LUMEN_HAS_WOLFRAM
   if (wf_wiiu_set_entropy_seed(seed, sizeof(seed)) != WF_OK) {
      LUMEN_LOGE("Wolfram rejected the Wii U entropy seed");
      memset(s_key, 0, sizeof(s_key));
      s_ready = false;
      memset(seed, 0, sizeof(seed));
      return false;
   }
#endif

   /* A deterministic DRBG must never be seeded with the same bytes twice.
    * Wolfram owns the rotation so its own DRBG fails closed if persistence
    * does not happen. */
#ifdef LUMEN_HAS_WOLFRAM
   if (wf_wiiu_rotate_entropy_seed(next, sizeof(next)) == WF_OK &&
       write_seed(seed_path, next)) {
      wf_wiiu_commit_entropy_rotation();
   } else {
      LUMEN_LOGW("could not rotate entropy seed; TLS RNG continues with this boot's seed");
   }
#else
   if (lumen_rng_random(NULL, next, sizeof(next)) != 0 || !write_seed(seed_path, next)) {
      LUMEN_LOGW("could not rotate entropy seed; TLS RNG continues with this boot's seed");
   }
#endif

   memset(seed, 0, sizeof(seed));
   memset(next, 0, sizeof(next));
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
