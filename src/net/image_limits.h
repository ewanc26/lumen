#pragma once

/* SDL-free policy for the thumbnail decode budget. Wolfram enforces the encoded
 * source limit; this helper keeps Lumen's requested draw dimension inside it. */

/* Mirrors WF_IMAGE_MAX_SOURCE_DIM from the pinned Wolfram image API. */
#define LUMEN_IMAGE_SOURCE_MAX 2048

int lumen_image_safe_dimension(int requested);
