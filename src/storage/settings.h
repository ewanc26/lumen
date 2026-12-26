#pragma once

#include <stdbool.h>
#include <stddef.h>

#define LUMEN_QUALITY_COUNT 4

typedef enum {
   LUMEN_QUALITY_AUTO = 0,
   LUMEN_QUALITY_480P,
   LUMEN_QUALITY_720P,
   LUMEN_QUALITY_SOURCE,
} lumen_quality;

_Static_assert(LUMEN_QUALITY_SOURCE == LUMEN_QUALITY_COUNT - 1,
               "quality wrap assumes a contiguous enum");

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
/* Same bounds as settings loading, applied before writing a settings file. */
bool lumen_settings_valid(const lumen_settings *settings);
/* Wrap one step through the contiguous quality enum. Invalid current values
 * return AUTO; zero direction keeps the value. */
lumen_quality lumen_quality_step(lumen_quality quality, int direction);
/* Settings files use the canonical 0/1 values written by lumen_settings_save.
 * Anything else is rejected rather than silently coerced to false. */
bool lumen_settings_parse_bool(const char *text, bool *out);
bool lumen_settings_load(const char *path, lumen_settings *settings);
bool lumen_settings_save(const char *path, const lumen_settings *settings);
/* lumen_settings_save() after a load that refused what was there. While
 * `*refused` is set, that file is first renamed to `path`.bak (.bak2 and so on
 * if taken) rather than written over, and `*refused` is then cleared. Fails,
 * leaving the file alone, if it cannot be set aside. */
bool lumen_settings_save_keeping(const char *path,
                                 const lumen_settings *settings, bool *refused);
/* The above with the card's rename() and fsync() passed in, so tests can stand
 * in for them. `refused` may be NULL. */
bool lumen_settings_save_with(const char *path, const lumen_settings *settings,
                              bool *refused,
                              int (*rename_file)(const char *, const char *),
                              int (*sync_file)(int));
/* The save made as the app closes. Every change is saved as it is made, so
 * this only retries one that failed: with nothing unsaved the file is left as
 * it is, including one that lumen_settings_load() refused. */
bool lumen_settings_save_on_exit(const char *path, const lumen_settings *settings,
                                 bool unsaved, bool *refused);
const char *lumen_quality_label(lumen_quality quality);
