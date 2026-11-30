/* The replay's CPU side of the aux buses: the effects the game registers as AX aux callbacks, run on the buffers the
 * mixer uploaded (see nax/fx.h for the effects themselves). */
#ifndef NAX_TOOLS_FX_H
#define NAX_TOOLS_FX_H
#include <stdint.h>
typedef struct fx_state
{
  int aux_a, aux_b;
  void* a;
  void* b;
} fx_state;
int fx_init(fx_state* s, const char* path); /* NULL: no aux callbacks (the aux commands are left out) */
void fx_run(fx_state* s, uint8_t* aux_a, uint8_t* aux_b); /* three big-endian 32-bit buses of 160 each */
#endif
