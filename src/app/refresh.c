#include "app/refresh.h"

bool
lumen_refresh_due(bool ready, uint32_t fetched_at, uint32_t now,
                  uint32_t refresh_ms, uint32_t retry_ms)
{
    uint32_t elapsed = now - fetched_at;
    if (!ready) {
        return fetched_at == 0 || elapsed >= retry_ms;
    }
    return elapsed >= refresh_ms;
}

bool
lumen_search_due(uint32_t now, uint32_t query_changed_at, bool retry_pending,
                  uint32_t failed_at, uint32_t debounce_ms, uint32_t retry_ms)
{
    if (now - query_changed_at < debounce_ms) {
        return false;
    }
    if (!retry_pending) {
        return true;
    }
    return now - failed_at >= retry_ms;
}
