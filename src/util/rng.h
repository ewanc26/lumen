#pragma once

#include <stdbool.h>
#include <stddef.h>

/* Wolfram's TLS RNG callback signature (mbedTLS f_rng convention). */
int lumen_rng_random(void *userdata, unsigned char *output, size_t len);

/* Load the per-installation seed, rotate it durably, and install a DRBG.
 * Returns false when the seed is missing or invalid; callers must fail loudly
 * rather than falling back to the Wii U's timer-seeded libc rand(). */
bool lumen_rng_init(const char *seed_path);
void lumen_rng_shutdown(void);
bool lumen_rng_ready(void);
