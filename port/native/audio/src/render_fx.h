/* render_fx.h: the game's aux effects for the renderer (nax/render.h), at the output rate in floating point.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef NAX_RENDER_FX_H
#define NAX_RENDER_FX_H

#include "nax/render.h"

typedef struct rfx_line
{
  float* buf;
  uint32_t size, at; /* a ring of `size`; `at` the next write */
  uint32_t delay;    /* the read is `delay` samples behind the write */
} rfx_line;

typedef struct rfx
{
  nax_rnd_fx set;   /* the settings it was made from (kind 0: none) */
  double rate;
  int ok;
  /* reverb */
  rfx_line comb[9], ap[9];
  float comb_last[9], ap_last[9], lp_last[3], pre[3];
  float lp_pole, lp_in;
  /* delay */
  rfx_line dl[3];
  /* the standard reverb's pre-delay */
  rfx_line pre_line[2];
  /* chorus: a ring per channel at the output rate, the read's lag behind the write (output samples), the lag's slope
   * per sample (the game's pitch offset, +-), the lists to its next turn, the list clock */
  float* ch_buf[2];
  uint32_t ch_size, ch_at;
  double ch_lag, ch_lag_min, ch_lag_max, ch_list_left;
  int32_t ch_v;
  uint32_t ch_turn, ch_frames;
} rfx;

/* (re)made for `set` when it differs from what it has (a new set-up of the game's); 0 when the kind is not rendered */
int rfx_setup(rfx* f, const nax_rnd_fx* set, double rate);
void rfx_free(rfx* f);
/* one span of the aux bus in place (L, R; the surround the game never feeds is left out): the effect's return, which
 * the caller adds into the main bus, as the game's callback returns it */
void rfx_process(rfx* f, float* l, float* r, int n);

#endif
