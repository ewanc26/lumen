#pragma once

/* SDL-free policy for the thumbnail decode budget. Wolfram enforces the encoded
 * source limit; these helpers keep Lumen's requested draw dimension inside it
 * and preserve decoded dimensions before Wolfram clears them on free. */

#include <stdbool.h>

/* Mirrors WF_IMAGE_MAX_SOURCE_DIM from the pinned Wolfram image API. */
#define LUMEN_IMAGE_SOURCE_MAX 2048

int lumen_image_safe_dimension(int requested);
bool lumen_image_snapshot_dimensions(int width, int height, int *out_w, int *out_h);
