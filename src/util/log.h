#pragma once

#include <stdbool.h>

void lumen_log_init(void);
void lumen_log_shutdown(void);
void lumen_log_info(const char *fmt, ...);
void lumen_log_warn(const char *fmt, ...);
void lumen_log_error(const char *fmt, ...);

#define LUMEN_LOGI(...) lumen_log_info(__VA_ARGS__)
#define LUMEN_LOGW(...) lumen_log_warn(__VA_ARGS__)
#define LUMEN_LOGE(...) lumen_log_error(__VA_ARGS__)
