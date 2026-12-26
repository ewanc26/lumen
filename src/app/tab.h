#pragma once

/* The app's screens. On its own so pure code can name them without SDL. */

typedef enum {
   LUMEN_TAB_DISCOVER = 0,
   LUMEN_TAB_LIVE,
   LUMEN_TAB_VIDEOS,
   LUMEN_TAB_CREATORS,
   LUMEN_TAB_SETTINGS,
   LUMEN_TAB_PLAYER,
   LUMEN_TAB_COUNT,
} lumen_tab;
