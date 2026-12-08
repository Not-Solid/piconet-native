/* The AX mixer's volumes (ax_internal.h): the voice's envelope, and the mix into the buses with the per-bus volume
 * ramps and the depop values.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Sources: the ucode (the envelope's table, which buses each mixerCtrl value mixes, which volume and depop words each
 * bus uses); the recordings (the products' rounding, the ramps, the depop value: the mixing routines themselves live
 * in the DSP's ROM, which is not available, so their behaviour is what the recordings show). */
#include "ax_internal.h"

/* The envelope (ucode): sample i of the millisecond is scaled by e_i = cur + i * delta (16 bits, unsigned, Q15:
 * words 50 and 51), sat16 ((s * e_i) >> 15, floor: recordings); word 50 ends at cur + 32 * delta. */
void ax_envelope_ms(uint16_t pb[NAX_PB_WORDS], int16_t s[AX_MS_SAMPLES])
{
  const uint16_t cur = pb[NAX_PB_VE];
  const int16_t delta = (int16_t)pb[NAX_PB_VE + 1];
  for (int i = 0; i < AX_MS_SAMPLES; i++) {
    const uint16_t e = (uint16_t)(cur + i * delta);
    s[i] = ax_sat16((s[i] * (int32_t)e) >> 15);
  }
  pb[NAX_PB_VE] = (uint16_t)(cur + AX_MS_SAMPLES * delta);
}

/* One bus: 32 samples times the bus's volume (unsigned Q15, words `vd`: volume, delta), added into the bus. With the
 * ramp the volume of sample i is vol + i * delta. The volume word ends at vol + 32 * delta. Returns the depop value:
 * the last sample's contribution. (Recordings.) */
static uint16_t mix_bus(int32_t* bus, const int16_t s[AX_MS_SAMPLES], uint16_t vd[2], int ramp, int32_t gain)
{
  const uint16_t vol = vd[0];
  const int16_t delta = (int16_t)vd[1];
  int32_t c = 0;
  for (int i = 0; i < AX_MS_SAMPLES; i++) {
    const uint16_t v = ramp ? (uint16_t)(vol + i * delta) : vol;
    c = (s[i] * (int32_t)v) >> 15;
    const int32_t heard = gain == 32768 ? c : (int32_t)(((int64_t)c * gain) >> 15);
    bus[i] = ax_store40((int64_t)bus[i] + heard);
  }
  vd[0] = (uint16_t)(vol + AX_MS_SAMPLES * delta);
  return (uint16_t)c;
}

/* The buses of one mixerCtrl field (main, aux A, aux B) and the PB words of each: volume pair, depop (ucode). */
typedef struct field
{
  int bus_l;     /* the field's L bus; R and S follow */
  int vol_l, vol_r, vol_s; /* volume pair word indices */
  int pop_l, pop_r, pop_s; /* depop word indices */
} field;

static const field k_main = {AX_MAIN_L, 9, 11, 23, 41, 44, 47};
static const field k_aux_a = {AX_AUXA_L, 13, 15, 25, 42, 45, 48};
static const field k_aux_b = {AX_AUXB_L, 17, 19, 21, 43, 46, 49};

static void mix_field(nax_mixer* m, uint16_t pb[NAX_PB_WORDS], const int16_t s[AX_MS_SAMPLES], int at, int32_t gain,
                      const field* f, int l, int r, int ramp_lr, int sur, int ramp_s)
{
  if (l)
    pb[f->pop_l] = mix_bus(m->bus[f->bus_l] + at, s, pb + f->vol_l, ramp_lr, gain);
  if (r)
    pb[f->pop_r] = mix_bus(m->bus[f->bus_l + 1] + at, s, pb + f->vol_r, ramp_lr, gain);
  if (sur)
    pb[f->pop_s] = mix_bus(m->bus[f->bus_l + 2] + at, s, pb + f->vol_s, ramp_s, gain);
}

/* mixerCtrl (word 6), as the ucode's tables read it: main = bits 0-3 (L, R, S, ramp for all three); aux A = bits
 * 4-8 (L, R, ramp for L and R, S, ramp for S); aux B = bits 9-14 (the same, and bit 14: L and R from the undelayed
 * samples, which only matters with the ITD). */
void ax_mix_ms(nax_mixer* m, uint16_t pb[NAX_PB_WORDS], const int16_t s[AX_MS_SAMPLES], int at, int32_t gain)
{
  const uint16_t mc = pb[NAX_PB_MIXER_CONTROL];
  const unsigned a = (mc >> 4) & 31, b = (mc >> 9) & 31;
  mix_field(m, pb, s, at, gain, &k_main, mc & 1, mc >> 1 & 1, mc >> 3 & 1, mc >> 2 & 1, mc >> 3 & 1);
  mix_field(m, pb, s, at, gain, &k_aux_a, a & 1, a >> 1 & 1, a >> 2 & 1, a >> 3 & 1, a >> 4 & 1);
  mix_field(m, pb, s, at, gain, &k_aux_b, b & 1, b >> 1 & 1, b >> 2 & 1, b >> 3 & 1, b >> 4 & 1);
}

/* The control step's millisecond (nax_set_control): the envelope's word 50 and each mixed bus's volume word move as
 * above (+ 32 * delta), and each mixed bus's depop word is 0: the step mixes nothing, so its last contribution is 0. */
void ax_envelope_ms_skip(uint16_t pb[NAX_PB_WORDS])
{
  pb[NAX_PB_VE] = (uint16_t)(pb[NAX_PB_VE] + AX_MS_SAMPLES * (int16_t)pb[NAX_PB_VE + 1]);
}

static void skip_bus(uint16_t pb[NAX_PB_WORDS], int vol, int pop)
{
  pb[vol] = (uint16_t)(pb[vol] + AX_MS_SAMPLES * (int16_t)pb[vol + 1]);
  pb[pop] = 0;
}

static void skip_field(uint16_t pb[NAX_PB_WORDS], const field* f, int l, int r, int sur)
{
  if (l)
    skip_bus(pb, f->vol_l, f->pop_l);
  if (r)
    skip_bus(pb, f->vol_r, f->pop_r);
  if (sur)
    skip_bus(pb, f->vol_s, f->pop_s);
}

void ax_mix_ms_skip(uint16_t pb[NAX_PB_WORDS])
{
  const uint16_t mc = pb[NAX_PB_MIXER_CONTROL];
  const unsigned a = (mc >> 4) & 31, b = (mc >> 9) & 31;
  skip_field(pb, &k_main, mc & 1, mc >> 1 & 1, mc >> 2 & 1);
  skip_field(pb, &k_aux_a, a & 1, a >> 1 & 1, a >> 3 & 1);
  skip_field(pb, &k_aux_b, b & 1, b >> 1 & 1, b >> 3 & 1);
}
