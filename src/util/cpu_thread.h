#pragma once

/* Worker threads with an explicit core. On the Wii U the workers run on
 * coreinit threads pinned away from the core that draws the UI, below the
 * creating thread's priority. Equal-priority threads sharing a core are not
 * time-sliced, so a worker on the render core stalls frames. Elsewhere these
 * fall back to SDL threads so the host build keeps working.
 *
 * Measured in Cemu 2.6.0 (2026-12-03): the main thread runs on core 1 at
 * priority 16. Not yet measured on hardware. */

#include <stdint.h>

typedef struct lumen_cpu_thread lumen_cpu_thread;

/* core_mask uses the coreinit affinity bits: 1 << n selects CPU n. The
 * calling thread's own core is removed from the mask (falling back to the
 * other two cores if nothing is left), so a worker never shares the creator's
 * core. The worker runs 4 priority steps below the creator. Returns
 * NULL on failure. The thread runs fn(arg) and its return value is kept
 * until lumen_cpu_thread_join. */
lumen_cpu_thread *lumen_cpu_thread_start(const char *name, int (*fn)(void *), void *arg,
                                         uint32_t core_mask);

/* Waits for the thread, returns fn's result (or -1 if it never ran), and
 * frees the handle. Safe with NULL. */
int lumen_cpu_thread_join(lumen_cpu_thread *thread);

/* Core mask for each worker. Core 1 is left to the main thread. */
#define LUMEN_CORE_DECODE (1u << 0)  /* CPU0: thumbnail fetch and decode */
#define LUMEN_CORE_NETWORK (1u << 2) /* CPU2: API loads */
#define LUMEN_CORE_PLAYBACK (LUMEN_CORE_DECODE | LUMEN_CORE_NETWORK)

/* Log the calling thread's core and priority at info level, so a run shows
 * where the main thread and each worker actually landed. No-op off Wii U. */
void lumen_cpu_thread_log_placement(const char *name);
