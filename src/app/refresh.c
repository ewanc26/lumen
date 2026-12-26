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

void
lumen_refresh_request(lumen_tab tab, bool *ready, uint32_t *fetched_at)
{
    ready[tab] = false;
    fetched_at[tab] = 0;
    /* Discover has no load of its own: it shows the other two lists. */
    if (tab == LUMEN_TAB_DISCOVER) {
        ready[LUMEN_TAB_LIVE] = false;
        fetched_at[LUMEN_TAB_LIVE] = 0;
        ready[LUMEN_TAB_VIDEOS] = false;
        fetched_at[LUMEN_TAB_VIDEOS] = 0;
    }
}

void
lumen_refresh_mark_failed(uint32_t now, bool other_has_content, bool *ready,
                          uint32_t *fetched_at, bool *discover_ready,
                          uint32_t *discover_fetched_at)
{
    if (ready) {
        *ready = false;
    }
    if (fetched_at) {
        *fetched_at = now;
    }
    if (discover_ready) {
        *discover_ready = other_has_content;
    }
    if (discover_fetched_at) {
        *discover_fetched_at = now;
    }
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
