/* render_acou.c: baked acoustics in the sound renderer (acoustics-1; render_acou.h says what and how; combo-1: the
 * reflections handed to the renderer's placement; bake-1: the record's level, nax_rnd_acou.level).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "render_acou.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SLOTS ACOU_SLOTS
#define R32 8192            /* the send's ring on the 32 kHz timeline (256 ms) */
#define LINE 16384          /* the early reflections' line at the mix's rate (341 ms at 48 kHz) */
#define FDN 8
#define FDN_MAX 4096        /* a tail line's most samples (85 ms at 48 kHz) */
#define TAIL_TAP_MS 40.0f   /* the tail's input: the send 40 ms late (its lines add 30 to 75 ms more) */

struct acou_state
{
  float rate;
  acou_kit kit;             /* (bake-1) the renderer's interpolators for the record's level; kit.carry NULL: none */
  int on;                   /* the last list's */
  nax_rnd_acou want;
  /* now (moving to `want`) */
  float er_amp[SLOTS], er_tilt[SLOTS], er_d[SLOTS], er_px[SLOTS];
  float tail_amp, tail_tilt, t60[3];
  /* the send */
  float s32[R32];
  int64_t read32;           /* the next 32 kHz index not consumed */
  int64_t first32;          /* (the first index written after a start) */
  int started;
  /* the early reflections */
  float line[LINE];
  uint32_t at;              /* the line's newest sample's index (it runs on past 2^32: only its place in LINE is used) */
  float tone_z[SLOTS];
  /* the tail */
  float fl[FDN][FDN_MAX];
  int fl_len[FDN], fl_at[FDN];
  float fz[FDN], fk[FDN], fb[FDN];
  float tail_tone_z[2];
  float quiet_for;          /* seconds the tail has had no input and no list: then it stops */
  float aux_g;              /* the game's aux returns' gain (acou_aux_gain) */
};

static const float k_ms[FDN] = {29.7f, 37.1f, 41.1f, 43.7f, 53.0f, 59.9f, 67.7f, 73.1f};

acou_state* acou_create(double rate, const acou_kit* kit)
{
  acou_state* a = (acou_state*)calloc(1, sizeof(acou_state));
  if (!a)
    return NULL;
  a->rate = (float)rate;
  if (kit && kit->carry && kit->fd && kit->fd_taps > 0 && kit->fd_phases > 0)
    a->kit = *kit;
  for (int i = 0; i < FDN; i++)
  {
    int n = (int)(k_ms[i] * 0.001f * a->rate);
    a->fl_len[i] = n < 8 ? 8 : n > FDN_MAX ? FDN_MAX : n;
    a->fk[i] = 0.0f, a->fb[i] = 0.0f;
  }
  for (int k = 0; k < SLOTS; k++)
    a->er_tilt[k] = 1.0f;
  a->tail_tilt = 1.0f;
  a->quiet_for = 1e9f;
  a->aux_g = 1.0f;
  return a;
}

void acou_destroy(acou_state* a) { free(a); }

void acou_list(acou_state* a, const nax_rnd_acou* p)
{
  a->on = p->on != 0;
  if (a->on)
  {
    a->want = *p;
    a->quiet_for = 0.0f;
  }
}

int acou_active(const acou_state* a) { return a->on || a->quiet_for < 3.0f; }

int acou_level(const acou_state* a) { return a->want.level != 0; }

float acou_aux_gain(acou_state* a, int n)
{
  const float to = a->on && a->want.aux_mute ? 0.0f : 1.0f;
  if (a->aux_g == to)
    return a->aux_g;
  const float step = (float)n / (0.1f * a->rate);
  a->aux_g = to > a->aux_g ? (a->aux_g + step >= to ? to : a->aux_g + step) : (a->aux_g - step <= to ? to : a->aux_g - step);
  return a->aux_g;
}

void acou_voice_place(const acou_state* a, acou_voice* v, const nax_rnd_voice_in* in)
{
  if (!a->on || !in->placed)
  {
    v->w = 0.0f, v->b_to = 0.0f;
    return;
  }
  /* the send rises with the distance (the place's sound does not fall as fast as the direct sound): against the
   * reference distance the bake's levels are scaled to (the game's side), 1 to 4 times */
  const float d = in->dist / (a->want.ref_m > 0.1f ? a->want.ref_m : 0.1f);
  v->w = d < 1.0f ? 1.0f : d > 4.0f ? 4.0f : d;
  /* blocked (the game's side: a ray from the listener to the source hit the course): the pad's low byte, 0..255 */
  v->b_to = (float)in->block / 255.0f;
  v->gmin = a->want.block_gain, v->lpmax = a->want.block_lp;
  v->lp48 = powf(v->lpmax, (float)(NAX_AI_RATE / (double)a->rate)); /* (the same corner at the mix's rate) */
}

int acou_refl_dir(const acou_state* a, int q, float* az, float* el)
{
  *az = a->want.er_az[q], *el = a->want.er_el[q];
  return a->er_amp[q] >= 1e-6f;
}

void acou_send32(acou_state* a, int64_t g, float x)
{
  if (!a->started)
  {
    a->started = 1;
    a->read32 = g;
  }
  if (g < a->read32 || g >= a->read32 + R32 - 1)
    return;
  a->s32[g & (R32 - 1)] += x;
}

static float slew(float now, float to, float step)
{
  return to > now ? (to - now > step ? now + step : to) : (now - to > step ? now - step : to);
}

/* a fractional read of the early line, `d` samples back from the newest: linear between the two samples around it.
 * (bake-1: the whole samples apart from the fraction; acoustics-1 took the place as the float at - d, which keeps no
 * fraction once the line has run 2^24 samples, 5.8 minutes, and lands a sample off past 2^25) */
static inline float line_at(const acou_state* a, float d)
{
  const float df = floorf(d);
  const uint32_t i = a->at - (uint32_t)(int32_t)df - (d > df ? 1u : 0u); /* (the sample at or before the place) */
  const float f = d > df ? 1.0f - (d - df) : 0.0f;
  const float x0 = a->line[i & (LINE - 1)], x1 = a->line[(i + 1) & (LINE - 1)];
  return x0 + f * (x1 - x0);
}
/* (bake-1, the record's level) the same read through the renderer's fractional delay (band-limited, flat to 16 kHz at
 * 48 kHz within 0.2 dB): its taps reach fd_taps / 2 samples past the place, so the place is at least that far back */
static inline float line_at_bl(const acou_state* a, float d)
{
  const acou_kit* k = &a->kit;
  const int h = k->fd_taps / 2;
  d = d < (float)h ? (float)h : d;
  const float df = floorf(d);
  const uint32_t i = a->at - (uint32_t)(int32_t)df - (d > df ? 1u : 0u);
  const float ph = (d > df ? 1.0f - (d - df) : 0.0f) * (float)k->fd_phases;
  int p = (int)ph;
  p = p >= k->fd_phases ? k->fd_phases - 1 : p;
  const float pf = ph - (float)p;
  const float* k0 = k->fd + (size_t)p * (size_t)k->fd_taps;
  const float* k1 = k0 + k->fd_taps;
  float y = 0.0f;
  for (int m = 0; m < k->fd_taps; m++)
    y += a->line[(i - (uint32_t)h + 1u + (uint32_t)m) & (LINE - 1)] * (k0[m] + pf * (k1[m] - k0[m]));
  return y;
}

void acou_render(acou_state* a, double t32, double k, int n, float* L, float* R, float* const refl[ACOU_SLOTS])
{
  if (!acou_active(a))
  {
    /* (nothing running: the send keeps its timeline, nothing is added) */
    if (a->started)
    {
      const int64_t to = (int64_t)floor(t32 + k * n) - 2;
      while (a->read32 < to)
        a->s32[a->read32++ & (R32 - 1)] = 0.0f;
    }
    return;
  }
  const float fs = a->rate;
  const nax_rnd_acou* w = &a->want;
  /* (bake-1) the record's level: the send carried by the renderer's bank, the line read by its fractional delay */
  const int bl = w->level && a->kit.carry;
  const int64_t back = bl ? a->kit.carry_back : 1;
  /* (per span: the moving settings; amplitudes over ~50 ms, delays at most 2 % pitch, the tail's decay at once
   * through its filters' own smoothing) */
  const float amp_step = (float)n / (0.05f * fs);
  /* (bake-1) the speed of sound's factor: every time below divided by it (1: the times as baked, the same samples) */
  const float sp = w->speed > 0.0f ? w->speed : 1.0f;
  for (int s = 0; s < SLOTS; s++)
  {
    const float amp_to = a->on ? w->er_amp[s] : 0.0f;
    a->er_amp[s] += (amp_to - a->er_amp[s]) * (amp_step > 1.0f ? 1.0f : amp_step);
    a->er_tilt[s] += (w->er_tilt[s] - a->er_tilt[s]) * (amp_step > 1.0f ? 1.0f : amp_step);
    const float d_to = w->er_ms[s] / sp * 0.001f * fs;
    a->er_d[s] = a->er_d[s] == 0.0f ? d_to : slew(a->er_d[s], d_to, 0.02f * (float)n);
    /* lateral: + right (plain stereo's pan) */
    const float px = sinf(w->er_az[s]) * cosf(w->er_el[s]);
    a->er_px[s] = px;
  }
  const float tail_to = a->on ? w->tail_amp : 0.0f;
  a->tail_amp += (tail_to - a->tail_amp) * (amp_step > 1.0f ? 1.0f : amp_step);
  a->tail_tilt += (w->tail_tilt - a->tail_tilt) * (amp_step > 1.0f ? 1.0f : amp_step);
  for (int b = 0; b < 3; b++)
  {
    const float to = w->t60[b] / sp;
    a->t60[b] = a->t60[b] == 0.0f ? to : a->t60[b] + (to - a->t60[b]) * (amp_step > 1.0f ? 1.0f : amp_step);
  }
  /* the tail's lines: DC gain from the low band's decay, the top from the high band's (Jot's one-pole filter) */
  float mean_len = 0.0f;
  for (int i = 0; i < FDN; i++)
  {
    const float t_min = 0.05f / sp; /* (the shortest decay taken: as baked 50 ms, a quarter of it at 4) */
    const float tl = a->t60[0] > t_min ? a->t60[0] : t_min, th = a->t60[2] > t_min ? a->t60[2] : t_min;
    const float klo = powf(10.0f, -3.0f * (float)a->fl_len[i] / (tl * fs));
    const float khi = powf(10.0f, -3.0f * (float)a->fl_len[i] / ((th < tl ? th : tl) * fs));
    a->fk[i] = klo;
    a->fb[i] = (klo - khi) / (klo + khi);
    mean_len += (float)a->fl_len[i];
  }
  mean_len /= FDN;
  {
    const float tm = a->t60[1] > 0.05f / sp ? a->t60[1] : 0.05f / sp;
    const float g2 = powf(10.0f, -6.0f * mean_len / (tm * fs));
    /* (the network's output energy for a unit input: 1 / (N (1 - g^2)) with input and output weights 1/sqrt(N): scaled
     * so the tail's energy is the bake's) */
    a->quiet_for += a->on ? 0.0f : (float)n / fs;
    const float scale = a->tail_amp * sqrtf((float)FDN * (1.0f - g2));
    const float inw = 1.0f / sqrtf((float)FDN), outw = 1.0f / sqrtf((float)FDN);
    const float tap = TAIL_TAP_MS / sp * 0.001f * fs;
    for (int s = 0; s < n; s++)
    {
      const double t = t32 + (double)s * k;
      const int64_t i = (int64_t)floor(t);
      const float f = (float)(t - (double)i);
      float in = 0.0f;
      if (bl && a->started)
        in = a->kit.carry(a->s32, R32, i, t - (double)i);
      else if (a->started && i >= a->read32 - 1)
      {
        const float x0 = a->s32[i & (R32 - 1)], x1 = a->s32[(i + 1) & (R32 - 1)];
        in = x0 + f * (x1 - x0);
      }
      while (a->started && a->read32 < i - back) /* (what the next read cannot reach: cleared for the ring's next lap) */
        a->s32[a->read32++ & (R32 - 1)] = 0.0f;
      a->line[a->at & (LINE - 1)] = in;
      float l = 0.0f, r = 0.0f;
      for (int q = 0; q < SLOTS; q++)
      {
        if (a->er_amp[q] < 1e-6f)
          continue;
        float y = bl ? line_at_bl(a, a->er_d[q]) : line_at(a, a->er_d[q]);
        /* the tone: the high band against the mid by a one-pole split at about 4 kHz */
        a->tone_z[q] += 0.42f * (y - a->tone_z[q]);
        y = a->er_amp[q] * (a->tone_z[q] + a->er_tilt[q] * (y - a->tone_z[q]));
        if (refl) /* (a placed way: the reflection is a source of the renderer's, placed by its direction) */
          refl[q][s] += y;
        else
        { /* (plain stereo: a constant-power pan on the main pair) */
          const float ang = (1.0f + a->er_px[q]) * 0.785398163f;
          l += y * cosf(ang), r += y * sinf(ang);
        }
      }
      /* the tail */
      if (a->tail_amp > 1e-6f)
      {
        const float tin = (bl ? line_at_bl(a, tap) : line_at(a, tap)) * inw;
        float o[FDN], sum = 0.0f;
        for (int q = 0; q < FDN; q++)
        {
          const float x = a->fl[q][a->fl_at[q]];
          a->fz[q] = a->fk[q] * (1.0f - a->fb[q]) * x + a->fb[q] * a->fz[q];
          o[q] = a->fz[q];
          sum += o[q];
        }
        const float hh = 2.0f / FDN * sum;
        float tl = 0.0f, tr = 0.0f;
        for (int q = 0; q < FDN; q++)
        {
          a->fl[q][a->fl_at[q]] = o[q] - hh + ((q & 1) ? -tin : tin);
          if (++a->fl_at[q] >= a->fl_len[q])
            a->fl_at[q] = 0;
          tl += ((q & 1) ? o[q] : -o[q]) * outw; /* (two sign patterns: decorrelated left and right) */
          tr += ((q & 2) ? o[q] : -o[q]) * outw;
        }
        a->tail_tone_z[0] += 0.42f * (tl - a->tail_tone_z[0]);
        a->tail_tone_z[1] += 0.42f * (tr - a->tail_tone_z[1]);
        l += scale * (a->tail_tone_z[0] + a->tail_tilt * (tl - a->tail_tone_z[0]));
        r += scale * (a->tail_tone_z[1] + a->tail_tilt * (tr - a->tail_tone_z[1]));
      }
      a->at++;
      L[s] += l, R[s] += r;
    }
  }
}
