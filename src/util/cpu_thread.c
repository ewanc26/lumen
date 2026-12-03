#include "util/cpu_thread.h"
#include "util/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __WIIU__

#include <coreinit/core.h>
#include <coreinit/thread.h>
#include <malloc.h>

/* Matches the stack the SDL workers already got. TLS handshakes need the room. */
#define WORKER_STACK_BYTES (128u * 1024u)
#define WORKER_PRIORITY_DROP 4
#define CORE_ALL 0x7u

struct lumen_cpu_thread {
   OSThread os_thread;
   uint8_t *stack;
   int (*fn)(void *);
   void *arg;
   int result;
   char name[24];
};

void
lumen_cpu_thread_log_placement(const char *name)
{
   OSThread *self = OSGetCurrentThread();
   LUMEN_LOGI("thread %s on core %d, priority %d", name ? name : "?", (int) OSGetCoreId(),
              (int) OSGetThreadPriority(self));
}

static int
trampoline(int argc, const char **argv)
{
   (void) argc;
   lumen_cpu_thread *t = (lumen_cpu_thread *) argv;
   lumen_cpu_thread_log_placement(t->name);
   t->result = t->fn(t->arg);
   return t->result;
}

lumen_cpu_thread *
lumen_cpu_thread_start(const char *name, int (*fn)(void *), void *arg, uint32_t core_mask)
{
   if (!fn || core_mask == 0) {
      return NULL;
   }
   /* Never share the creator's core: that is the render core when the main
    * thread starts a worker. */
   uint32_t own = 1u << OSGetCoreId();
   core_mask &= CORE_ALL & ~own;
   if (core_mask == 0) {
      core_mask = CORE_ALL & ~own;
   }
   int32_t priority = OSGetThreadPriority(OSGetCurrentThread()) + WORKER_PRIORITY_DROP;
   if (priority > 31) {
      priority = 31;
   }
   lumen_cpu_thread *t = calloc(1, sizeof(*t));
   if (!t) {
      return NULL;
   }
   /* Stacks must be 8-byte aligned, and the thread object must stay valid
    * until it is joined. */
   t->stack = memalign(16, WORKER_STACK_BYTES);
   if (!t->stack) {
      free(t);
      return NULL;
   }
   t->fn = fn;
   t->arg = arg;
   t->result = -1;
   snprintf(t->name, sizeof(t->name), "%s", name ? name : "worker");

   if (!OSCreateThread(&t->os_thread, (OSThreadEntryPointFn) trampoline, 1, (char *) t, t->stack + WORKER_STACK_BYTES,
                       WORKER_STACK_BYTES, priority, (OSThreadAttributes) core_mask)) {
      LUMEN_LOGE("could not create worker %s", t->name);
      free(t->stack);
      free(t);
      return NULL;
   }
   OSSetThreadName(&t->os_thread, t->name);
   OSResumeThread(&t->os_thread);
   return t;
}

int
lumen_cpu_thread_join(lumen_cpu_thread *t)
{
   if (!t) {
      return -1;
   }
   int result = -1;
   OSJoinThread(&t->os_thread, &result);
   free(t->stack);
   free(t);
   return result;
}

#else /* host and non-Wii U builds */

#include <SDL.h>

void
lumen_cpu_thread_log_placement(const char *name)
{
   (void) name;
}

struct lumen_cpu_thread {
   SDL_Thread *thread;
};

lumen_cpu_thread *
lumen_cpu_thread_start(const char *name, int (*fn)(void *), void *arg, uint32_t core_mask)
{
   (void) core_mask;
   if (!fn) {
      return NULL;
   }
   lumen_cpu_thread *t = calloc(1, sizeof(*t));
   if (!t) {
      return NULL;
   }
   t->thread = SDL_CreateThread(fn, name ? name : "worker", arg);
   if (!t->thread) {
      free(t);
      return NULL;
   }
   return t;
}

int
lumen_cpu_thread_join(lumen_cpu_thread *t)
{
   if (!t) {
      return -1;
   }
   int result = -1;
   SDL_WaitThread(t->thread, &result);
   free(t);
   return result;
}

#endif
