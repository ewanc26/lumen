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

/* What is on disk that the last load refused. */
typedef enum {
   LUMEN_SETTINGS_OLD_NONE = 0,    /* nothing left to keep */
   LUMEN_SETTINGS_OLD_REFUSED,     /* to be kept before the next save */
   LUMEN_SETTINGS_OLD_KEEP_FAILED, /* the last save could not keep it */
} lumen_settings_old;

/* The status line: `message` if there is one, or else the warning that stands
 * while a refused file is still in place. NULL for neither. */
const char *lumen_settings_status(const char *message, lumen_settings_old old);
/* What to say after a save, given `old` before and after it. NULL for nothing. */
const char *lumen_settings_save_note(lumen_settings_old before,
                                     lumen_settings_old after, bool saved);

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
 * `*old` is not NONE, that file is first renamed to `path`.bak (.bak2 and so on
 * if taken) rather than written over, and `*old` is then NONE. Fails,
 * leaving the file alone and setting KEEP_FAILED, if it cannot be set aside. */
bool lumen_settings_save_keeping(const char *path,
                                 const lumen_settings *settings, lumen_settings_old *old);
/* The above with the card's rename() and fsync() passed in, so tests can stand
 * in for them. `old` may be NULL. */
bool lumen_settings_save_with(const char *path, const lumen_settings *settings,
                              lumen_settings_old *old,
                              int (*rename_file)(const char *, const char *),
                              int (*sync_file)(int));
/* The save made as the app closes. Every change is saved as it is made, so
 * this only retries one that failed: with nothing unsaved the file is left as
 * it is, including one that lumen_settings_load() refused. */
bool lumen_settings_save_on_exit(const char *path, const lumen_settings *settings,
                                 bool unsaved, lumen_settings_old *old);
const char *lumen_quality_label(lumen_quality quality);
