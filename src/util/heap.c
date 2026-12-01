#include "util/heap.h"
#include "util/log.h"

#ifdef __WIIU__
#include <malloc.h>
#endif

void
lumen_heap_log(const char *where)
{
#ifdef __WIIU__
   struct mallinfo mi = mallinfo();
   LUMEN_LOGD("heap %s: arena=%d in_use=%d free=%d free_chunks=%d mmap=%d", where,
              mi.arena, mi.uordblks, mi.fordblks, mi.ordblks, mi.hblkhd);
#else
   (void) where;
#endif
}
