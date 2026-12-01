#pragma once

#include <stddef.h>

/* Debug-level heap snapshot for the console. Logs bytes in use and free
 * from the C allocator, tagged with where it was taken. A no-op off Wii U. */
void lumen_heap_log(const char *where);
