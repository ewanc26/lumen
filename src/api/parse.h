#pragma once

#include "api/models.h"

#include <stddef.h>

/* Pure JSON parsers: no network, no platform calls. Safe for host tests. */
int lumen_parse_live_users(const char *json, size_t len, lumen_stream_list *out);
int lumen_parse_videos(const char *json, size_t len, lumen_video_list *out);
int lumen_parse_actors(const char *json, size_t len, lumen_creator_list *out);
int lumen_parse_video_detail(const char *json, size_t len, lumen_video_detail *out);
