#pragma once

#include <stdbool.h>
#include <stddef.h>

/* Wolfram's TLS RNG callback signature (mbedTLS f_rng convention). */
int lumen_rng_random(void *userdata, unsigned char *output, size_t len);

/* Load the seed, rotate it durably into `state_path` and install a DRBG.
 * `seed_path` is the provisioned seed, read only until a state exists (see
 * seed_store.h). Returns false when there is no usable seed or the next one
 * cannot be stored; callers must fail loudly rather than falling back to the
 * Wii U's timer-seeded libc rand(). */
bool lumen_rng_init(const char *seed_path, const char *state_path);
void lumen_rng_shutdown(void);
bool lumen_rng_ready(void);
