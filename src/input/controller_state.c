#include "input/controller_state.h"

#include <string.h>

int
lumen_controller_add(lumen_controller_state *state, int32_t instance_id)
{
   if (!state || instance_id < 0 || lumen_controller_find(state, instance_id) >= 0) {
      return -1;
   }
   for (int i = 0; i < LUMEN_CONTROLLER_MAX; i++) {
      if (!state->slots[i].active) {
         state->slots[i].instance_id = instance_id;
         state->slots[i].active = true;
         return i;
      }
   }
   return -1;
}

bool
lumen_controller_remove(lumen_controller_state *state, int32_t instance_id)
{
   int slot = lumen_controller_find(state, instance_id);
   if (slot < 0) {
      return false;
   }
   memset(&state->slots[slot], 0, sizeof(state->slots[slot]));
   return true;
}

int
lumen_controller_find(const lumen_controller_state *state, int32_t instance_id)
{
   if (!state || instance_id <= 0) {
      return -1;
   }
   for (int i = 0; i < LUMEN_CONTROLLER_MAX; i++) {
      if (state->slots[i].active && state->slots[i].instance_id == instance_id) {
         return i;
      }
   }
   return -1;
}

int
lumen_controller_count(const lumen_controller_state *state)
{
   if (!state) {
      return 0;
   }
   int count = 0;
   for (int i = 0; i < LUMEN_CONTROLLER_MAX; i++) {
      if (state->slots[i].active) {
         count++;
      }
   }
   return count;
}

void
lumen_controller_clear(lumen_controller_state *state)
{
   if (state) {
      memset(state, 0, sizeof(*state));
   }
}
