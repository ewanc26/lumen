#pragma once

/* What the video list screen says, kept free of SDL so the host can test it. */

#include <stdbool.h>
#include <stddef.h>

/* The title of a video list. creator is the name for a creator's list, or NULL
 * for the main one; stuck means no more videos can be loaded. */
void lumen_video_list_title(char *out, size_t out_size, const char *creator,
                            bool stuck);
