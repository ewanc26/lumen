#include "ui/duration.h"

#include <stdio.h>

bool
lumen_format_duration(uint64_t ms, char *out, size_t size)
{
    if (!out || size == 0) {
        return false;
    }

    uint64_t seconds = ms / UINT64_C(1000);
    int written;
    if (seconds < UINT64_C(3600)) {
        written = snprintf(out, size, "%llu:%02llu",
                           (unsigned long long) (seconds / UINT64_C(60)),
                           (unsigned long long) (seconds % UINT64_C(60)));
    } else {
        written = snprintf(out, size, "%llu:%02llu:%02llu",
                           (unsigned long long) (seconds / UINT64_C(3600)),
                           (unsigned long long) ((seconds / UINT64_C(60)) % UINT64_C(60)),
                           (unsigned long long) (seconds % UINT64_C(60)));
    }
    return written >= 0 && (size_t) written < size;
}
