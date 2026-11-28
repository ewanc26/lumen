#pragma once

/* Pure check for the stable key that selects a live playlist or VOD. A blank
 * key would send an empty `streamer`/`uri` to XRPC and only fail later with a
 * generic playlist error, so callers reject it before opening the player. */

#include <stdbool.h>

bool lumen_media_key_usable(const char *key);
