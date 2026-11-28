#pragma once

#include "api/client.h"
#include "ui/render.h"

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>

typedef enum {
   LUMEN_MEDIA_LIVE = 0,
   LUMEN_MEDIA_VOD,
} lumen_media_kind;

typedef struct lumen_player lumen_player;

lumen_player *lumen_player_create(lumen_api *api, lumen_media_kind kind,
                                  const char *key, const char *title, int volume,
                                  int max_width);
void lumen_player_destroy(lumen_player *player);
void lumen_player_update(lumen_player *player, uint32_t now);
bool lumen_player_draw(lumen_player *player, lumen_render *render,
                       const SDL_Rect *dst, bool for_gamepad);
const char *lumen_player_status(const lumen_player *player);
/* Elapsed playback time from the existing A/V clock, in milliseconds. */
uint64_t lumen_player_elapsed_ms(const lumen_player *player);
bool lumen_player_has_video(const lumen_player *player);
bool lumen_player_finished(const lumen_player *player);
void lumen_player_toggle_pause(lumen_player *player);
void lumen_player_stop(lumen_player *player);
void lumen_player_set_volume(lumen_player *player, int volume);
