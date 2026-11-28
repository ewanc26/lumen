#pragma once

/* Bounded controller bookkeeping independent of SDL so the add/remove rules can
 * be checked by host tests. The SDL layer owns the actual device handles. */

#include <stdbool.h>
#include <stdint.h>

#define LUMEN_CONTROLLER_MAX 4

typedef struct {
   int32_t instance_id;
   bool active;
} lumen_controller_slot;

typedef struct {
   lumen_controller_slot slots[LUMEN_CONTROLLER_MAX];
} lumen_controller_state;

/* Returns the slot index, or -1 for an invalid, duplicate or overflowing ID. */
int lumen_controller_add(lumen_controller_state *state, int32_t instance_id);
bool lumen_controller_remove(lumen_controller_state *state, int32_t instance_id);
int lumen_controller_find(const lumen_controller_state *state, int32_t instance_id);
int lumen_controller_count(const lumen_controller_state *state);
void lumen_controller_clear(lumen_controller_state *state);
