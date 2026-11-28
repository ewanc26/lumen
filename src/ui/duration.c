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

bool
lumen_format_playback_clock(uint64_t elapsed_ms, uint64_t duration_ms,
                            char *out, size_t size)
{
    char elapsed[32];
    if (!out || size == 0 || !lumen_format_duration(elapsed_ms, elapsed, sizeof(elapsed))) {
        return false;
    }

    int written;
    if (duration_ms == 0) {
        written = snprintf(out, size, "LIVE %s", elapsed);
    } else {
        char total[32];
        if (!lumen_format_duration(duration_ms, total, sizeof(total))) {
            return false;
        }
        written = snprintf(out, size, "%s / %s", elapsed, total);
    }
    return written >= 0 && (size_t) written < size;
}
