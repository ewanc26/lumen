#pragma once

#include <stdbool.h>

/* For values and helpers that exist only to feed LUMEN_LOGD. */
#define LUMEN_UNUSED __attribute__((unused))

void lumen_log_init(void);
void lumen_log_shutdown(void);
void lumen_log_info(const char *fmt, ...);
void lumen_log_warn(const char *fmt, ...);
void lumen_log_error(const char *fmt, ...);
#ifdef LUMEN_DEBUG_LOG
void lumen_log_debug(const char *fmt, ...);
#endif

#define LUMEN_LOGI(...) lumen_log_info(__VA_ARGS__)
#define LUMEN_LOGW(...) lumen_log_warn(__VA_ARGS__)
#define LUMEN_LOGE(...) lumen_log_error(__VA_ARGS__)
#ifdef LUMEN_DEBUG_LOG
#define LUMEN_LOGD(...) lumen_log_debug(__VA_ARGS__)
#else
#define LUMEN_LOGD(...) ((void) 0)
#endif
