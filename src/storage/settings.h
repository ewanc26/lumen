#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef enum {
   LUMEN_QUALITY_AUTO = 0,
   LUMEN_QUALITY_480P,
   LUMEN_QUALITY_720P,
   LUMEN_QUALITY_SOURCE,
} lumen_quality;

typedef struct {
   lumen_quality quality;
   int volume;          /* 0..100 */
   int text_scale;      /* 0=normal, 1=large */
   long timeout_ms;     /* total request deadline */
   bool load_thumbnails;
   bool off_tv_playback;
   char api_base[192];
} lumen_settings;

void lumen_settings_defaults(lumen_settings *settings);
/* Settings files use the canonical 0/1 values written by lumen_settings_save.
 * Anything else is rejected rather than silently coerced to false. */
bool lumen_settings_parse_bool(const char *text, bool *out);
bool lumen_settings_load(const char *path, lumen_settings *settings);
bool lumen_settings_save(const char *path, const lumen_settings *settings);
const char *lumen_quality_label(lumen_quality quality);
