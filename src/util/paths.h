#pragma once

#include <stdbool.h>
#include <stddef.h>

#define LUMEN_PATH_MAX 320
#define LUMEN_CONTENT_MARKER "content.marker"

bool lumen_paths_init(void);
void lumen_paths_shutdown(void);
void lumen_paths_log(void);
bool lumen_content_path(char *out, size_t out_size, const char *relative);
bool lumen_data_path(char *out, size_t out_size, const char *relative);
