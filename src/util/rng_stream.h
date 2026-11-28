#pragma once

/* Counter sequencing for the TLS DRBG. Wolfram shares one client (and one RNG
 * callback) across the loader, thumbnail and playback threads, so claiming a
 * counter must be atomic: two handshakes must never hash the same block. */

#include <stdatomic.h>
#include <stddef.h>

#define LUMEN_RNG_BLOCK_SIZE 32

typedef struct {
    atomic_uint counter;
} lumen_rng_stream;

void lumen_rng_stream_reset(lumen_rng_stream *stream, unsigned int start);
unsigned int lumen_rng_stream_next(lumen_rng_stream *stream);
size_t lumen_rng_stream_blocks(size_t len);
