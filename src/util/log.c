#include "util/log.h"
#include "util/paths.h"

#include <stdarg.h>
#include <stdio.h>

#ifdef __WIIU__
#include <coreinit/debug.h>
#endif

static FILE *s_log = NULL;

void
lumen_log_init(void)
{
   char path[LUMEN_PATH_MAX];
   if (lumen_data_path(path, sizeof(path), "lumen.log")) {
      s_log = fopen(path, "a");
   }
   LUMEN_LOGI("lumen starting");
}

void
lumen_log_shutdown(void)
{
   LUMEN_LOGI("lumen shutting down");
   if (s_log) {
      fclose(s_log);
      s_log = NULL;
   }
}

static void
write_line(const char *level, const char *fmt, va_list ap)
{
   char buffer[1024];
   int n = snprintf(buffer, sizeof(buffer), "[%s] ", level);
   if (n < 0 || (size_t) n >= sizeof(buffer)) {
      return;
   }
   vsnprintf(buffer + n, sizeof(buffer) - (size_t) n, fmt, ap);

   if (s_log) {
      fprintf(s_log, "%s\n", buffer);
      fflush(s_log);
   }
#ifdef __WIIU__
   OSReport("%s\n", buffer);
#else
   fprintf(stderr, "%s\n", buffer);
#endif
}

void
lumen_log_info(const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);
   write_line("INFO", fmt, ap);
   va_end(ap);
}

void
lumen_log_warn(const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);
   write_line("WARN", fmt, ap);
   va_end(ap);
}

void
lumen_log_error(const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);
   write_line("ERROR", fmt, ap);
   va_end(ap);
}
