#include "input/input_state.h"

#include <string.h>

void
lumen_input_init(lumen_input *input)
{
   if (input) {
      memset(input, 0, sizeof(*input));
   }
}

void
lumen_input_reset(lumen_input *input)
{
   if (!input) {
      return;
   }
   bool quit = input->quit_requested;
   memset(input, 0, sizeof(*input));
   input->quit_requested = quit;
}
