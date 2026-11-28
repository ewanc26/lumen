#include "util/log.h"
#include "util/log_limits.h"
#include "util/paths.h"

#include <stdarg.h>
#include <stdio.h>

#ifdef __WIIU__
#include <coreinit/debug.h>
#endif

static FILE *s_log = NULL;
static char s_log_path[LUMEN_PATH_MAX];
static size_t s_log_bytes;

static void
rotate_log(void)
{
   if (!s_log || !s_log_path[0]) {
      return;
   }
   fclose(s_log);
   s_log = NULL;

   char old[LUMEN_PATH_MAX];
   int n = snprintf(old, sizeof(old), "%s.old", s_log_path);
   if (n > 0 && (size_t) n < sizeof(old)) {
      remove(old);
      rename(s_log_path, old);
   }
   /* If the rename fails, truncating still keeps the log bounded. */
   s_log = fopen(s_log_path, "w");
   s_log_bytes = 0;
}

void
lumen_log_init(void)
{
   if (lumen_data_path(s_log_path, sizeof(s_log_path), "lumen.log")) {
      s_log = fopen(s_log_path, "a");
      if (s_log) {
         if (fseek(s_log, 0, SEEK_END) == 0) {
            long size = ftell(s_log);
            s_log_bytes = size > 0 ? (size_t) size : 0;
         }
         if (lumen_log_rotation_needed(s_log_bytes, 0, LUMEN_LOG_MAX_BYTES)) {
            rotate_log();
         }
      }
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
   size_t avail = sizeof(buffer) - (size_t) n;
   int written = vsnprintf(buffer + n, avail, fmt, ap);
   size_t content = written > 0 ? (size_t) written : 0;
   if (content >= avail) {
      content = avail - 1;   /* vsnprintf truncated; keep its actual length. */
   }
   size_t added = (size_t) n + content + 1;   /* + newline */

   if (s_log && lumen_log_rotation_needed(s_log_bytes, added,
                                          LUMEN_LOG_MAX_BYTES)) {
      rotate_log();
   }
   if (s_log) {
      fprintf(s_log, "%s\n", buffer);
      fflush(s_log);
      s_log_bytes += added;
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

#ifdef LUMEN_DEBUG_LOG
void
lumen_log_debug(const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);
   write_line("DEBUG", fmt, ap);
   va_end(ap);
}
#endif
