#include "util/rng_stream.h"

void
lumen_rng_stream_reset(lumen_rng_stream *stream, unsigned int start)
{
    if (stream) {
       atomic_store_explicit(&stream->counter, start, memory_order_relaxed);
    }
}

unsigned int
lumen_rng_stream_next(lumen_rng_stream *stream)
{
    if (!stream) {
       return 0;
    }
    /* A relaxed fetch is enough: uniqueness matters, ordering does not. */
    return atomic_fetch_add_explicit(&stream->counter, 1u, memory_order_relaxed);
}

size_t
lumen_rng_stream_blocks(size_t len)
{
    return len / LUMEN_RNG_BLOCK_SIZE + (len % LUMEN_RNG_BLOCK_SIZE ? 1 : 0);
}
