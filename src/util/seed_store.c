/* fileno() and fsync() under -std=c11. */
#define _POSIX_C_SOURCE 200809L

#include "util/seed_store.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef enum { SEED_READ, SEED_ABSENT, SEED_SHORT, SEED_UNREADABLE } seed_status;

static seed_status
read_seed(const char *path, unsigned char seed[LUMEN_SEED_SIZE])
{
   errno = 0;
   FILE *f = fopen(path, "rb");
   if (!f) {
      return errno == ENOENT ? SEED_ABSENT : SEED_UNREADABLE;
   }
   size_t n = fread(seed, 1, LUMEN_SEED_SIZE, f);
   bool error = ferror(f) != 0;
   fclose(f);
   if (error) {
      return SEED_UNREADABLE;
   }
   return n == LUMEN_SEED_SIZE ? SEED_READ : SEED_SHORT;
}

static bool
write_state(const char *tmp, const char *state_path,
            const unsigned char seed[LUMEN_SEED_SIZE],
            const lumen_seed_card *card)
{
   FILE *f = fopen(tmp, "wb");
   if (!f) {
      return false;
   }
   bool ok = fwrite(seed, 1, LUMEN_SEED_SIZE, f) == LUMEN_SEED_SIZE &&
             fflush(f) == 0;
   if (ok && card->sync(fileno(f)) != 0) {
      /* A card that cannot flush at all is tolerated. A failed flush is a
       * failed save. */
      ok = errno == ENOSYS || errno == EINVAL || errno == ENOTSUP;
   }
   if (fclose(f) != 0) {
      ok = false;
   }
   if (!ok) {
      remove(tmp);
      return false;
   }
   if (card->rename(tmp, state_path) == 0) {
      return true;
   }
   /* The SD card will not rename over an existing file. From here `tmp` may be
    * the only copy of the next seed, so it stays if this fails too. */
   remove(state_path);
   return card->rename(tmp, state_path) == 0;
}

/* The secret to start from. A state that is there but cannot be used is an
 * error: falling back would return to an older seed. */
static bool
load_secret(const char *provisioned_path, const char *state_path,
            const char *tmp, const lumen_seed_card *card,
            unsigned char seed[LUMEN_SEED_SIZE])
{
   seed_status status = read_seed(state_path, seed);
   if (status != SEED_ABSENT) {
      return status == SEED_READ;
   }

   /* An interrupted save can leave only the temporary file. A complete one is
    * moved into place before the next save would overwrite it. */
   status = read_seed(tmp, seed);
   if (status == SEED_READ) {
      return card->rename(tmp, state_path) == 0;
   }

   /* A short temporary file is refused too: it may be what is left of a save
    * that had already removed the state. */
   return status == SEED_ABSENT &&
          read_seed(provisioned_path, seed) == SEED_READ;
}

static void
mix(unsigned char seed[LUMEN_SEED_SIZE], size_t offset, uint64_t value)
{
   for (size_t i = 0; i < sizeof(value); i++) {
      seed[offset + i] ^= (unsigned char) (value >> (8 * i));
   }
}

bool
lumen_seed_boot(const char *provisioned_path, const char *state_path,
                uint64_t wall_time, uint64_t tick,
                const lumen_seed_card *card,
                lumen_seed_next_fn next_seed, void *ctx)
{
   unsigned char seed[LUMEN_SEED_SIZE], next[LUMEN_SEED_SIZE];
   char tmp[512];

   if (!provisioned_path || !state_path || !card || !next_seed) {
      return false;
   }
   int len = snprintf(tmp, sizeof(tmp), "%s.tmp", state_path);
   if (len < 0 || (size_t) len >= sizeof(tmp)) {
      return false;
   }

   bool ok = load_secret(provisioned_path, state_path, tmp, card, seed);
   if (ok) {
      /* XOR keeps the secret's entropy; the RNG hashes the result. */
      mix(seed, 0, wall_time);
      mix(seed, sizeof(wall_time), tick);
      ok = next_seed(ctx, seed, next) &&
           write_state(tmp, state_path, next, card);
   }
   memset(seed, 0, sizeof(seed));
   memset(next, 0, sizeof(next));
   return ok;
}
