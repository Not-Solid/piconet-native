/* render_fx.c: the game's aux effects at the renderer's output rate, in floating point (sound-4).
 *
 * F-Zero GX's sound driver chooses, per course and scene, one of the SDK's four AXFX effects for aux A and one for
 * aux B (fn_8006331C: 0 the standard reverb fn_80024E3C, 1 the high-quality reverb fn_800243C4, 2 the chorus
 * fn_80025504, 3 the delay fn_80025854) and sets each up from its parameters (fn_80023684, fn_80025A24). On the console
 * the callback runs on the CPU over each 5 ms aux buffer at 32 kHz and returns the effect's output to the main bus.
 * Here the same structures run at the output rate on the renderer's own aux buses, written from the decompilation's
 * functions (CC0): the high-quality reverb as fn_80023D00 / fn_80023B70 run it (three combs in parallel, two all-pass,
 * a one-pole low-pass, a third all-pass, wet and dry mixed 0.6 x level / 0.6 x (1 - level); the optional crosstalk;
 * the pre-delay as retail runs it: one sample), the delay as fn_80025854 (one line per channel in whole 5 ms frames,
 * feedback and output in 1/128). The game's line lengths are 32 kHz samples: each is scaled to the output rate, so a
 * line's time is the console's; the combs' and all-pass coefficients are per pass and stay; the low-pass pole is
 * moved to the same time constant at the new rate (p' = p^(32000/rate)) with its DC gain kept. Parameters come from
 * the game's own structs (app_sound_render.c reads them). No emulator source.
 * The standard reverb as fn_800248D4 runs it (fn_80024E3C's work; set up by fn_800244C8): per channel two combs in
 * parallel, an all-pass, a one-pole low-pass, a second all-pass, wet and dry mixed by the level and the game's own
 * output constant; its pre-delay a real line (pre-delay time - 1 samples, as its pointer wraps). The chorus as
 * fn_80025504 with fn_80024E6C / fn_80025004 (set up by fn_800251F0, fn_80025440): the input written into a 15 ms
 * ring, read back behind the write by (base delay - 5 ms) plus two samples, the read's speed 1 + v/65536 with v the
 * game's (variation << 16) / (period frames x 5), its sign turned every period (the first turn after half of one);
 * the wet signal alone returned. The game's 4-tap interpolation table is not taken: the read is a 4-point cubic
 * (Catmull-Rom, textbook) at the output rate. Each effect, temporarily off (its own byte), returns its input as the
 * game's callback leaves the buffer untouched. Written from the decompilation (CC0) and textbooks; no emulator source.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "render_fx.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static void line_free(rfx_line* l)
{
  free(l->buf);
  memset(l, 0, sizeof *l);
}

static int line_make(rfx_line* l, uint32_t delay)
{
  line_free(l);
  if (delay < 1)
    delay = 1;
  l->size = delay + 1;
  l->delay = delay;
  l->buf = (float*)calloc(l->size, sizeof(float));
  return l->buf != NULL;
}

/* the value written `delay` samples ago, then `v` written */
static inline float line_step(rfx_line* l, float v)
{
  uint32_t rd = l->at + l->size - l->delay;
  if (rd >= l->size)
    rd -= l->size;
  const float o = l->buf[rd];
  l->buf[l->at] = v;
  if (++l->at == l->size)
    l->at = 0;
  return o;
}

void rfx_free(rfx* f)
{
  for (int i = 0; i < 9; i++)
    line_free(&f->comb[i]), line_free(&f->ap[i]);
  for (int c = 0; c < 3; c++)
    line_free(&f->dl[c]);
  for (int c = 0; c < 2; c++)
    line_free(&f->pre_line[c]), free(f->ch_buf[c]);
  memset(f, 0, sizeof *f);
}

static uint32_t scaled(uint32_t len32, double rate)
{
  const double v = (double)len32 * rate / 32000.0;
  return v < 1.0 ? 1u : (uint32_t)lround(v);
}

int rfx_setup(rfx* f, const nax_rnd_fx* set, double rate)
{
  if (f->set.kind == set->kind && f->set.ctx == set->ctx && f->set.serial == set->serial && f->rate == rate)
  {
    f->set.off = set->off;
    return f->ok;
  }
  rfx_free(f);
  f->set = *set;
  f->rate = rate;
  if (set->kind == NAX_FX_REVERB_HI)
  {
    int ok = 1;
    for (int i = 0; i < 9; i++)
    {
      /* the game's line holds len + 2 words, its read 2 ahead of its write: a delay of len (fn_80023684) */
      ok &= line_make(&f->comb[i], scaled(set->comb_len[i], rate));
      ok &= line_make(&f->ap[i], scaled(set->ap_len[i], rate));
    }
    const double p = set->lp_coef > 0.0f && set->lp_coef < 1.0f ? set->lp_coef : 0.0;
    const double pr = p > 0.0 ? pow(p, 32000.0 / rate) : 0.0;
    f->lp_pole = (float)pr;
    f->lp_in = (float)(0.3 * (1.0 - pr) / (1.0 - p));
    f->ok = ok;
  }
  else if (set->kind == NAX_FX_DELAY)
  {
    int ok = 1;
    for (int c = 0; c < 3; c++)
      ok &= line_make(&f->dl[c], scaled(set->frames[c] * 160u, rate));
    f->ok = ok;
  }
  else if (set->kind == NAX_FX_REVERB_STD)
  {
    int ok = 1;
    for (int i = 0; i < 6; i++)
    {
      ok &= line_make(&f->comb[i], scaled(set->comb_len[i], rate));
      ok &= line_make(&f->ap[i], scaled(set->ap_len[i], rate));
    }
    if (set->predelay > 1)
      for (int c = 0; c < 2; c++)
        ok &= line_make(&f->pre_line[c], scaled(set->predelay - 1, rate));
    const double p = set->lp_coef > 0.0f && set->lp_coef < 1.0f ? set->lp_coef : 0.0;
    const double pr = p > 0.0 ? pow(p, 32000.0 / rate) : 0.0;
    f->lp_pole = (float)pr;
    f->lp_in = (float)((double)set->k_in * (1.0 - pr) / (1.0 - p));
    f->ok = ok;
  }
  else if (set->kind == NAX_FX_CHORUS)
  {
    /* fn_80025440: the period in whole 5 ms frames (even), the first turn after half of it, v in 1/65536 */
    const uint32_t base = set->raw[0], var = set->raw[1], period = set->raw[2];
    f->ch_frames = ((period / 5u) + 1u) & ~1u;
    if (f->ch_frames == 0)
      f->ch_frames = 2;
    f->ch_turn = f->ch_frames / 2u;
    f->ch_v = (int32_t)((var << 16) / (f->ch_frames * 5u));
    f->ch_size = (uint32_t)lround(960.0 * rate / 32000.0) + 8u;
    int ok = 1;
    for (int c = 0; c < 2; c++)
      ok &= (f->ch_buf[c] = (float*)calloc(f->ch_size, sizeof(float))) != NULL;
    f->ch_at = 0;
    f->ch_lag = ((double)((int32_t)base - 5) * 32.0 + 2.0) * rate / 32000.0;
    f->ch_lag_min = 2.0;                                 /* (the cubic's two samples after its point) */
    f->ch_lag_max = (double)f->ch_size - 4.0;
    f->ch_list_left = rate / 200.0;
    f->ok = ok;
  }
  else
    f->ok = 0;
  return f->ok;
}

/* one channel of the high-quality reverb (fn_80023D00's order), in place */
static void reverb_channel(rfx* f, float* io, int n, int ch)
{
  const nax_rnd_fx* p = &f->set;
  const float wet = p->level * 0.6f, dry = 0.6f - wet, apc = p->ap_coef;
  const int c0 = ch * 3, c1 = c0 + 1, c2 = c0 + 2;
  const float cc0 = p->comb_coef[c0], cc1 = p->comb_coef[c1], cc2 = p->comb_coef[c2];
  float cl0 = f->comb_last[c0], cl1 = f->comb_last[c1], cl2 = f->comb_last[c2];
  float al0 = f->ap_last[c0], al1 = f->ap_last[c1], al2 = f->ap_last[c2];
  float lp = f->lp_last[ch];
  for (int i = 0; i < n; i++)
  {
    const float x = io[i];
    float d = x;
    if (p->predelay)
      d = f->pre[ch], f->pre[ch] = x;
    cl0 = line_step(&f->comb[c0], cc0 * cl0 + d);
    cl1 = line_step(&f->comb[c1], cc1 * cl1 + d);
    cl2 = line_step(&f->comb[c2], cc2 * cl2 + d);
    float s = cl0 + cl1 + cl2;
    float w = s + apc * al0;
    const float a0 = line_step(&f->ap[c0], w);
    s = al0 - apc * w;
    al0 = a0;
    w = s + apc * al1;
    const float a1 = line_step(&f->ap[c1], w);
    s = al1 - apc * w;
    al1 = a1;
    s = f->lp_in * s + f->lp_pole * lp;
    lp = s;
    w = s + apc * al2;
    const float a2 = line_step(&f->ap[c2], w);
    s = al2 - apc * w;
    al2 = a2;
    io[i] = wet * s + dry * x;
  }
  f->comb_last[c0] = cl0, f->comb_last[c1] = cl1, f->comb_last[c2] = cl2;
  f->ap_last[c0] = al0, f->ap_last[c1] = al1, f->ap_last[c2] = al2;
  f->lp_last[ch] = lp;
}

/* one channel of the standard reverb (fn_800248D4's order), in place */
static void reverb_std_channel(rfx* f, float* io, int n, int ch)
{
  const nax_rnd_fx* p = &f->set;
  const float wet = p->level * p->k_mix, dry = p->k_mix - wet, apc = p->ap_coef;
  const int c0 = ch * 2, c1 = c0 + 1;
  const float cc0 = p->comb_coef[c0], cc1 = p->comb_coef[c1];
  float cl0 = f->comb_last[c0], cl1 = f->comb_last[c1];
  float al0 = f->ap_last[c0], al1 = f->ap_last[c1];
  float lp = f->lp_last[ch];
  rfx_line* pre = f->pre_line[ch].buf ? &f->pre_line[ch] : NULL;
  for (int i = 0; i < n; i++)
  {
    const float x = io[i];
    const float d = pre ? line_step(pre, x) : x;
    cl0 = line_step(&f->comb[c0], cc0 * cl0 + d);
    cl1 = line_step(&f->comb[c1], cc1 * cl1 + d);
    float s = cl0 + cl1;
    float w = s + apc * al0;
    const float a0 = line_step(&f->ap[c0], w);
    s = al0 - apc * w;
    al0 = a0;
    s = f->lp_in * s + f->lp_pole * lp;
    lp = s;
    w = s + apc * al1;
    const float a1 = line_step(&f->ap[c1], w);
    s = al1 - apc * w;
    al1 = a1;
    io[i] = wet * s + dry * x;
  }
  f->comb_last[c0] = cl0, f->comb_last[c1] = cl1;
  f->ap_last[c0] = al0, f->ap_last[c1] = al1;
  f->lp_last[ch] = lp;
}

/* 4-point cubic (Catmull-Rom) between b and c at t in [0, 1) */
static inline float cubic(float a, float b, float c, float d, float t)
{
  return b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
}

static void chorus(rfx* f, float* l, float* r, int n)
{
  float* io[2] = {l, r};
  for (int i = 0; i < n; i++)
  {
    for (int c = 0; c < 2; c++)
      f->ch_buf[c][f->ch_at] = io[c][i];
    double lag = f->ch_lag;
    if (lag < f->ch_lag_min)
      lag = f->ch_lag_min;
    if (lag > f->ch_lag_max)
      lag = f->ch_lag_max;
    const double pos = (double)f->ch_at - lag;
    const double fl = floor(pos);
    const float t = (float)(pos - fl);
    int64_t k = (int64_t)fl - 1;
    const int64_t sz = (int64_t)f->ch_size;
    k %= sz;
    if (k < 0)
      k += sz;
    for (int c = 0; c < 2; c++)
    {
      const float* b = f->ch_buf[c];
      const uint32_t k0 = (uint32_t)k, k1 = (k0 + 1u) % f->ch_size, k2 = (k0 + 2u) % f->ch_size,
                     k3 = (k0 + 3u) % f->ch_size;
      io[c][i] = cubic(b[k0], b[k1], b[k2], b[k3], t);
    }
    if (++f->ch_at == f->ch_size)
      f->ch_at = 0;
    f->ch_lag -= (double)f->ch_v / 65536.0; /* (the read 1 + v/65536 a sample, the write 1) */
    if ((f->ch_list_left -= 1.0) <= 0.0)
    { /* a 5 ms list's end: fn_80025504's count to the turn */
      f->ch_list_left += f->rate / 200.0;
      if (--f->ch_turn == 0)
        f->ch_turn = f->ch_frames, f->ch_v = -f->ch_v;
    }
  }
}

void rfx_process(rfx* f, float* l, float* r, int n)
{
  if (f->ok && f->set.off && (f->set.kind == NAX_FX_REVERB_STD || f->set.kind == NAX_FX_REVERB_HI))
    return; /* (off: the game's callback leaves the buffer as it came: the send returned) */
  if (!f->ok)
  {
    memset(l, 0, sizeof(float) * (size_t)n);
    memset(r, 0, sizeof(float) * (size_t)n);
    return;
  }
  if (f->set.kind == NAX_FX_REVERB_STD)
  {
    reverb_std_channel(f, l, n, 0);
    reverb_std_channel(f, r, n, 1);
    return;
  }
  if (f->set.kind == NAX_FX_CHORUS)
  {
    chorus(f, l, r, n);
    return;
  }
  if (f->set.kind == NAX_FX_REVERB_HI)
  {
    if (f->set.crosstalk != 0.0f)
    {
      const float a = 0.5f * f->set.crosstalk, b = 1.0f - a;
      for (int i = 0; i < n; i++)
      {
        const float L = l[i], R = r[i];
        l[i] = L * b + R * a;
        r[i] = L * a + R * b;
      }
    }
    reverb_channel(f, l, n, 0);
    reverb_channel(f, r, n, 1);
  }
  else if (f->set.kind == NAX_FX_DELAY)
  {
    float* io[2] = {l, r};
    for (int c = 0; c < 2; c++)
    {
      const float fb = (float)f->set.feedback[c] / 128.0f, out = (float)f->set.output[c] / 128.0f;
      rfx_line* d = &f->dl[c];
      for (int i = 0; i < n; i++)
      {
        uint32_t rd = d->at + d->size - d->delay;
        if (rd >= d->size)
          rd -= d->size;
        const float x = d->buf[rd];
        d->buf[d->at] = io[c][i] + x * fb;
        if (++d->at == d->size)
          d->at = 0;
        io[c][i] = x * out;
      }
    }
  }
}
