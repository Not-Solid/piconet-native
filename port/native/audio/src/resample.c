/* resample.c: the host's music players' band-limited converter (nax/resample.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "nax/resample.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const double RS_PI = 3.14159265358979323846;
#define RS_BETA 7.857      /* Kaiser's beta for 80 dB: 0.1102 * (80 - 8.7) */
#define RS_ATTEN 80.0
#define RS_TAPS_PER_RATIO 58   /* half the taps at a ratio of 1 (116): ~4.3% of the lower rate's width in transition */
#define RS_MARGIN 0.002     /* of the lower rate: the stopband's edge under its Nyquist */

static double bessel_i0(double x)
{
  double sum = 1.0, term = 1.0;
  const double q = x * x / 4.0;
  for (int k = 1; k < 300; ++k)
  {
    term *= q / ((double)k * k);
    sum += term;
    if (term < sum * 1e-17)
      break;
  }
  return sum;
}

int nax_resample_taps(double in_rate, double out_rate)
{
  if (!(in_rate > 0) || !(out_rate > 0))
    return 0;
  const double lo = in_rate < out_rate ? in_rate : out_rate;
  int taps = 2 * (int)ceil(RS_TAPS_PER_RATIO * in_rate / lo - 1e-9);
  return taps > NAX_RS_MAX_TAPS ? NAX_RS_MAX_TAPS : taps;
}

static int build(nax_resample_table* t, double in_rate, double out_rate)
{
  const int taps = nax_resample_taps(in_rate, out_rate);
  if (taps <= 0)
    return 0;
  const double lo = in_rate < out_rate ? in_rate : out_rate;
  /* Kaiser's estimate: taps = (A - 7.95) / (14.36 * width / rate) */
  const double width = (RS_ATTEN - 7.95) * in_rate / (14.36 * taps);
  t->in_rate = in_rate, t->out_rate = out_rate, t->taps = taps, t->delay = taps / 2;
  t->stop_hz = lo / 2 - RS_MARGIN * lo;
  t->cutoff_hz = t->stop_hz - width / 2;
  t->pass_hz = t->cutoff_hz - width / 2;
  t->coef = (float*)malloc(sizeof(float) * (size_t)(NAX_RS_PHASES + 1) * (size_t)taps);
  if (!t->coef)
    return 0;
  const double g = 2.0 * t->cutoff_hz / in_rate, half = taps / 2.0, i0b = bessel_i0(RS_BETA);
  double dc = 0;
  for (int p = 0; p <= NAX_RS_PHASES; ++p)
  {
    double sum = 0;
    for (int r = 0; r < taps; ++r)
    {
      /* oldest first: the sample r of the window stands at tau = taps/2 - 1 - r + p/PHASES before the output */
      const double tau = half - 1.0 - r + (double)p / NAX_RS_PHASES, u = tau / half;
      double h = 0;
      if (fabs(u) < 1.0)
      {
        const double x = RS_PI * g * tau, sinc = tau == 0 ? 1.0 : sin(x) / x;
        h = g * sinc * bessel_i0(RS_BETA * sqrt(1.0 - u * u)) / i0b;
      }
      t->coef[(size_t)p * taps + r] = (float)h;
      sum += h;
    }
    if (p < NAX_RS_PHASES)
      dc += sum;
  }
  /* unity at DC on average over the phases (each phase's own sum is within ~1e-4 of it) */
  const float s = (float)(NAX_RS_PHASES / dc);
  for (size_t i = 0; i < (size_t)(NAX_RS_PHASES + 1) * taps; ++i)
    t->coef[i] *= s;
  return 1;
}

const nax_resample_table* nax_resample_table_get(double in_rate, double out_rate)
{
  enum { KEPT = 8 };
  static nax_resample_table kept[KEPT];
  static int n;
  for (int i = 0; i < n; ++i)
    if (kept[i].in_rate == in_rate && kept[i].out_rate == out_rate)
      return &kept[i];
  if (n == KEPT || !build(&kept[n], in_rate, out_rate))
    return NULL;
  return &kept[n++];
}

void nax_resampler_reset(nax_resampler* r, const nax_resample_table* t)
{
  memset(r, 0, sizeof(*r));
  r->t = t;
  r->taps = t ? t->taps : 0;
  r->step = t ? t->in_rate / t->out_rate : 1.0;
}

static void push(nax_resampler* r, const int16_t lr[2])
{
  r->w = r->w + 1 >= r->taps ? 0 : r->w + 1;
  for (int c = 0; c < 2; ++c)
    r->hist[c][r->w] = r->hist[c][r->w + r->taps] = (float)lr[c];
}

void nax_resampler_prime(nax_resampler* r, nax_resample_pull pull, void* user)
{
  for (int i = 0; i < r->taps; ++i)
  {
    int16_t lr[2];
    pull(user, lr);
    push(r, lr);
  }
  r->frac = 0;
}

void nax_resampler_step(nax_resampler* r, nax_resample_pull pull, void* user, float out[2])
{
  const nax_resample_table* t = r->t;
  if (!t)
  {
    out[0] = out[1] = 0;
    return;
  }
  const int taps = r->taps;
  const double ph = r->frac * NAX_RS_PHASES;
  int p = (int)ph;
  p = p < 0 ? 0 : p >= NAX_RS_PHASES ? NAX_RS_PHASES - 1 : p;
  const float f = (float)(ph - p);
  const float* c0 = t->coef + (size_t)p * taps;
  const float* c1 = c0 + taps;
  const float* x0 = r->hist[0] + r->w + 1;   /* oldest first: x[N - taps + 1] .. x[N] */
  const float* x1 = r->hist[1] + r->w + 1;
  /* eight partial sums a channel (the taps are a multiple of 2; the rest of 8 summed alone), so the compiler can keep
   * them in one vector register each without reordering a single sum (no fast-math in this tree) */
  float s0[8] = {0}, s1[8] = {0};
  int i = 0;
  for (; i + 8 <= taps; i += 8)
    for (int k = 0; k < 8; ++k)
    {
      const float c = c0[i + k] + f * (c1[i + k] - c0[i + k]);
      s0[k] += x0[i + k] * c;
      s1[k] += x1[i + k] * c;
    }
  for (; i < taps; ++i)
  {
    const float c = c0[i] + f * (c1[i] - c0[i]);
    s0[0] += x0[i] * c;
    s1[0] += x1[i] * c;
  }
  out[0] = ((s0[0] + s0[4]) + (s0[1] + s0[5])) + ((s0[2] + s0[6]) + (s0[3] + s0[7]));
  out[1] = ((s1[0] + s1[4]) + (s1[1] + s1[5])) + ((s1[2] + s1[6]) + (s1[3] + s1[7]));
  r->frac += r->step;
  while (r->frac >= 1.0)
  {
    int16_t lr[2];
    pull(user, lr);
    push(r, lr);
    r->frac -= 1.0;
  }
}
