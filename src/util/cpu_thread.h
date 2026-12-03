#pragma once

/* Worker threads with an explicit core. On the Wii U the workers run on
 * coreinit threads pinned to one CPU each, so decode and network work do
 * not share the core that draws the UI (CPU0, the main thread). Elsewhere
 * these fall back to SDL threads so the host build keeps working. */

#include <stdint.h>

typedef struct lumen_cpu_thread lumen_cpu_thread;

/* core_mask uses the coreinit affinity bits: 1 << n selects CPU n. Returns
 * NULL on failure. The thread runs fn(arg) and its return value is kept
 * until lumen_cpu_thread_join. */
lumen_cpu_thread *lumen_cpu_thread_start(const char *name, int (*fn)(void *), void *arg,
                                         uint32_t core_mask);

/* Waits for the thread, returns fn's result (or -1 if it never ran), and
 * frees the handle. Safe with NULL. */
int lumen_cpu_thread_join(lumen_cpu_thread *thread);

/* Core mask for each worker. CPU0 stays free for the main thread. */
#define LUMEN_CORE_DECODE (1u << 1)  /* CPU1: thumbnail fetch and decode */
#define LUMEN_CORE_NETWORK (1u << 2) /* CPU2: API loads */
/* Playback decode may run on either worker core. Provisional: the core
 * layout above assumes the main thread is on CPU0, which is not yet
 * measured (docs/BACKEND_PLAN.md, step 1). */
#define LUMEN_CORE_PLAYBACK (LUMEN_CORE_DECODE | LUMEN_CORE_NETWORK)

/* Log the calling thread's core and priority at info level, so a run shows
 * where the main thread and each worker actually landed. No-op off Wii U. */
void lumen_cpu_thread_log_placement(const char *name);
