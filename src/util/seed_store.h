#pragma once

/* Where the TLS DRBG's seed comes from and where the next one goes. It knows
 * nothing of mbedTLS or Wolfram, so host tests can run a whole boot. */

#include <stdbool.h>
#include <stdint.h>

#define LUMEN_SEED_SIZE 64

/* Key the RNG from `boot` and write the seed for the following start to
 * `next`. Returns false if it cannot do both. */
typedef bool (*lumen_seed_next_fn)(void *ctx,
                                   const unsigned char boot[LUMEN_SEED_SIZE],
                                   unsigned char next[LUMEN_SEED_SIZE]);

/* The two things the SD card does, passed in so tests can stand in for it.
 * Both return 0 on success; `sync` sets errno as fsync() does. */
typedef struct {
   int (*rename)(const char *from, const char *to);
   int (*sync)(int fd);
} lumen_seed_card;

/* One start of the app. `provisioned_path` is the seed `make bundle` ships and
 * is only read. `state_path` is the app's own, and holds the seed for the next
 * start; once it exists the provisioned seed is not used again. `wall_time` and
 * `tick` are mixed in so that two starts from the same stored seed differ. They
 * can be guessed, so they add no secrecy. Returns false unless the next seed
 * was stored. */
bool lumen_seed_boot(const char *provisioned_path, const char *state_path,
                     uint64_t wall_time, uint64_t tick,
                     const lumen_seed_card *card,
                     lumen_seed_next_fn next_seed, void *ctx);
