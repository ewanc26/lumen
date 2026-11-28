#include "storage/settings.h"
#include "api/urls.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FORMAT_VERSION 1
#define LUMEN_SETTINGS_LINE_MAX 320

static bool
parse_number(const char *text, long min, long max, long *out)
{
   if (!text || !*text || !out) {
      return false;
   }
   errno = 0;
   char *end = NULL;
   long value = strtol(text, &end, 10);
   if (errno == ERANGE || end == text || *end != '\0' || value < min || value > max) {
      return false;
   }
   *out = value;
   return true;
}

bool
lumen_settings_parse_bool(const char *text, bool *out)
{
   if (!text || !out) {
      return false;
   }
   if (strcmp(text, "0") == 0) {
      *out = false;
      return true;
   }
   if (strcmp(text, "1") == 0) {
      *out = true;
      return true;
   }
   return false;
}

void
lumen_settings_defaults(lumen_settings *s)
{
   if (!s) {
      return;
   }
   memset(s, 0, sizeof(*s));
   s->quality = LUMEN_QUALITY_AUTO;
   s->volume = 80;
   s->text_scale = 0;
   s->timeout_ms = 30000;
   s->load_thumbnails = true;
   s->off_tv_playback = false;
   snprintf(s->api_base, sizeof(s->api_base), "https://stream.place");
}

bool
lumen_settings_valid(const lumen_settings *s)
{
    if (!s || (int) s->quality < LUMEN_QUALITY_AUTO ||
        (int) s->quality >= LUMEN_QUALITY_COUNT || s->volume < 0 ||
        s->volume > 100 || s->text_scale < 0 || s->text_scale > 1 ||
        s->timeout_ms < 5000 || s->timeout_ms > 120000 ||
        !lumen_api_base_url_is_safe(s->api_base, sizeof(s->api_base))) {
        return false;
    }
    return true;
}

lumen_quality
lumen_quality_step(lumen_quality quality, int direction)
{
   if ((int) quality < LUMEN_QUALITY_AUTO || (int) quality >= LUMEN_QUALITY_COUNT) {
      return LUMEN_QUALITY_AUTO;
   }
   int step = direction < 0 ? -1 : direction > 0 ? 1 : 0;
   int next = ((int) quality + step + LUMEN_QUALITY_COUNT) % LUMEN_QUALITY_COUNT;
   return (lumen_quality) next;
}

const char *
lumen_quality_label(lumen_quality quality)
{
   switch (quality) {
      case LUMEN_QUALITY_AUTO: return "Automatic";
      case LUMEN_QUALITY_480P: return "480p";
      case LUMEN_QUALITY_720P: return "720p";
      case LUMEN_QUALITY_SOURCE: return "Source (if compatible)";
      default: return "Unknown";
   }
}

/* A damaged file is refused whole. New keys may be absent; older files remain
 * loadable and take the default for the missing key. */
bool
lumen_settings_load(const char *path, lumen_settings *s)
{
   char line[LUMEN_SETTINGS_LINE_MAX];
   int seen_version = -1;
   bool ok = true;

   if (!path || !s) {
      return false;
   }
   lumen_settings_defaults(s);

   FILE *f = fopen(path, "r");
   if (!f) {
      return true; /* first boot */
   }

   while (fgets(line, sizeof(line), f)) {
      char *nl = strchr(line, '\n');
      if (nl) {
         *nl = '\0';
      }
      if (line[0] == '\0' || line[0] == '#') {
         continue;
      }

      char *eq = strchr(line, '=');
      if (!eq) {
         ok = false;
         break;
      }
      *eq = '\0';
      const char *key = line;
      const char *val = eq + 1;

      long number = 0;
      if (strcmp(key, "version") == 0) {
         if (!parse_number(val, INT_MIN, INT_MAX, &number)) {
            ok = false;
            break;
         }
         seen_version = (int) number;
      } else if (strcmp(key, "quality") == 0) {
         if (!parse_number(val, LUMEN_QUALITY_AUTO, LUMEN_QUALITY_SOURCE, &number)) {
            ok = false;
            break;
         }
         s->quality = (lumen_quality) number;
      } else if (strcmp(key, "volume") == 0) {
         if (!parse_number(val, 0, 100, &number)) {
            ok = false;
            break;
         }
         s->volume = (int) number;
      } else if (strcmp(key, "text_scale") == 0) {
         if (!parse_number(val, 0, 1, &number)) {
            ok = false;
            break;
         }
         s->text_scale = (int) number;
      } else if (strcmp(key, "timeout_ms") == 0) {
         if (!parse_number(val, 5000, 120000, &number)) {
            ok = false;
            break;
         }
         s->timeout_ms = number;
      } else if (strcmp(key, "load_thumbnails") == 0) {
         bool value = false;
         if (!lumen_settings_parse_bool(val, &value)) {
            ok = false;
            break;
         }
         s->load_thumbnails = value;
      } else if (strcmp(key, "off_tv_playback") == 0) {
         bool value = false;
         if (!lumen_settings_parse_bool(val, &value)) {
            ok = false;
            break;
         }
         s->off_tv_playback = value;
      } else if (strcmp(key, "api_base") == 0) {
         if (!lumen_api_base_url_is_safe(val, sizeof(s->api_base))) {
            ok = false;
            break;
         }
         snprintf(s->api_base, sizeof(s->api_base), "%s", val);
      }
      /* Unknown keys are ignored so future settings load in older builds. */
   }

   fclose(f);
   if (!ok || seen_version != FORMAT_VERSION) {
      lumen_settings_defaults(s);
      return false;
   }
   return true;
}

bool
lumen_settings_save(const char *path, const lumen_settings *s)
{
   char tmp[LUMEN_SETTINGS_LINE_MAX];
   if (!path || !lumen_settings_valid(s)) {
      return false;
   }
   if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) < 0 || strlen(tmp) >= sizeof(tmp)) {
      return false;
   }

   FILE *f = fopen(tmp, "w");
   if (!f) {
      return false;
   }
   int n = fprintf(f,
                   "version=%d\n"
                   "quality=%d\n"
                   "volume=%d\n"
                   "text_scale=%d\n"
                   "timeout_ms=%ld\n"
                   "load_thumbnails=%d\n"
                   "off_tv_playback=%d\n"
                   "api_base=%s\n",
                   FORMAT_VERSION, (int) s->quality, s->volume, s->text_scale,
                   s->timeout_ms, s->load_thumbnails ? 1 : 0,
                   s->off_tv_playback ? 1 : 0, s->api_base);
   bool ok = n > 0;
   if (fclose(f) != 0) {
      ok = false;
   }
   if (!ok) {
      remove(tmp);
      return false;
   }
   if (rename(tmp, path) != 0) {
      remove(tmp);
      return false;
   }
   return true;
}
