/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* nax_test_resample: the host's music players' converter (resample.c, nax/resample.h), 44,100 Hz to the device's
 * 32,000 Hz and to the game's lists' 32,028.47 Hz, as app_sound.c's decks use it (a pull per input frame, stereo):
 *   - the passband: tones from 100 Hz to 14 kHz come out at their level, within 0.05 dB, and a sweep over it too;
 *   - the aliases: tones and a sweep from 16 kHz up to 22.05 kHz (what folds back under the output's Nyquist) come out
 *     at least 75 dB down at 16 kHz and 80 dB from 16.5 kHz;
 *   - no other component: every tone's largest other line at least 90 dB down;
 *   - the place: a history primed for a seek puts the first output at the asked frame (a sine's phase there).
 * The linear step the decks had before (decksrc-1) gave an 18 kHz tone's alias at -5 dB and a 10 kHz tone an image at
 * -23 dB at 2.1 kHz; its numbers are in the branch's hand-back, not asserted here. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nax/resample.h"

static int failures;
#define CHECK(c, ...)                                         \
  do                                                          \
  {                                                           \
    if (!(c))                                                 \
    {                                                         \
      printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c);     \
      printf(__VA_ARGS__);                                    \
      printf("\n");                                           \
      failures++;                                             \
    }                                                         \
  } while (0)

static const double PI = 3.14159265358979323846;
enum { N = 32768, SKIP = 1024 };

static void fft(double* re, double* im, int n)
{
  for (int i = 1, j = 0; i < n; i++)
  {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1)
      j ^= bit;
    j ^= bit;
    if (i < j)
    {
      double t = re[i];
      re[i] = re[j], re[j] = t;
      t = im[i];
      im[i] = im[j], im[j] = t;
    }
  }
  for (int len = 2; len <= n; len <<= 1)
  {
    const double a = -2 * PI / len, wr = cos(a), wi = sin(a);
    for (int i = 0; i < n; i += len)
    {
      double cr = 1, ci = 0;
      for (int k = 0; k < len / 2; k++)
      {
        const double ur = re[i + k], ui = im[i + k];
        const double vr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci;
        const double vi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
        re[i + k] = ur + vr, im[i + k] = ui + vi;
        re[i + k + len / 2] = ur - vr, im[i + k + len / 2] = ui - vi;
        const double t = cr * wr - ci * wi;
        ci = cr * wi + ci * wr, cr = t;
      }
    }
  }
}

/* the source: a signal of its own function, as 16-bit frames (left and right the same) */
typedef struct
{
  double rate, amp, f0, f1, len_s; /* a tone (f1 0) or a linear sweep f0 -> f1 over len_s */
  long at;
} source;
static double value(const source* s, long i)
{
  const double t = i / s->rate;
  if (s->f1 <= 0)
    return s->amp * sin(2 * PI * s->f0 * t);
  return s->amp * sin(2 * PI * (s->f0 * t + (s->f1 - s->f0) * t * t / (2 * s->len_s)));
}
static void pull(void* user, int16_t lr[2])
{
  source* s = (source*)user;
  const double v = s->at >= 0 ? value(s, s->at) : 0;
  lr[0] = lr[1] = (int16_t)lrint(v);
  s->at++;
}

/* the converter's output for a source, SKIP frames dropped (the start), N frames kept (left) */
static void run(const nax_resample_table* t, source* s, double* out)
{
  nax_resampler r;
  nax_resampler_reset(&r, t);
  for (int i = 0; i < SKIP + N; i++)
  {
    float y[2];
    nax_resampler_step(&r, pull, s, y);
    if (i >= SKIP)
      out[i - SKIP] = y[0];
    CHECK(y[0] == y[1], "the channels differ at %d", i);
    if (y[0] != y[1])
      return;
  }
}

/* Blackman-Harris (4 terms, -92 dB sidelobes) power spectrum of N frames; the window's own peak for a unit sine */
static double s_re[N], s_im[N];
static void spectrum(const double* x, double* p)
{
  for (int i = 0; i < N; i++)
  {
    const double w = 0.35875 - 0.48829 * cos(2 * PI * i / N) + 0.14128 * cos(4 * PI * i / N) - 0.01168 * cos(6 * PI * i / N);
    s_re[i] = x[i] * w, s_im[i] = 0;
  }
  fft(s_re, s_im, N);
  for (int k = 0; k <= N / 2; k++)
    p[k] = s_re[k] * s_re[k] + s_im[k] * s_im[k];
}
static double window_peak(double amp)
{
  double sum = 0;
  for (int i = 0; i < N; i++)
    sum += 0.35875 - 0.48829 * cos(2 * PI * i / N) + 0.14128 * cos(4 * PI * i / N) - 0.01168 * cos(6 * PI * i / N);
  return (amp * sum / 2) * (amp * sum / 2);   /* a bin-centred sine's peak bin */
}

static double s_x[N], s_p[N / 2 + 1];

/* a tone through the converter: its level out (dB, the tone or its alias, the lobe's power summed) and the largest other
 * line (dB of the input) */
static void tone(const nax_resample_table* t, double f, double* level_db, double* other_db)
{
  const double amp = 16000;
  source s = {t->in_rate, amp, f, 0, 0, 0};
  run(t, &s, s_x);
  spectrum(s_x, s_p);
  const double fo = f <= t->out_rate / 2 ? f : t->out_rate - f;
  const int kt = (int)lrint(fo * N / t->out_rate);
  double lobe = 0, other = 0;
  for (int k = 0; k <= N / 2; k++)
  {
    if (k >= kt - 6 && k <= kt + 6)
      lobe += s_p[k];
    else if (k > 6 && s_p[k] > other)
      other = s_p[k];
  }
  /* the lobe's sum for a unit-level tone: the window's energy over its peak's (computed once) */
  static double lobe_ref = 0, peak_ref = 0;
  if (lobe_ref == 0)
  {
    peak_ref = window_peak(amp);
    for (int i = 0; i < N; i++)
      s_x[i] = amp * sin(2 * PI * 1000.0 * i / N);
    spectrum(s_x, s_p);
    for (int k = 1000 - 6; k <= 1000 + 6; k++)
      lobe_ref += s_p[k];
  }
  *level_db = 10 * log10(lobe / lobe_ref + 1e-30);
  *other_db = 10 * log10(other / peak_ref + 1e-30);
}

/* a sweep's power out against in (dB): f0 -> f1 over the kept frames' time */
static double sweep(const nax_resample_table* t, double f0, double f1)
{
  const double amp = 16000, len_s = (SKIP + N) / t->out_rate;
  source s = {t->in_rate, amp, f0, f1, len_s, 0};
  run(t, &s, s_x);
  double e = 0;
  for (int i = 0; i < N; i++)
    e += s_x[i] * s_x[i];
  return 10 * log10(e / N / (amp * amp / 2) + 1e-30);
}

static void rate_pair(double out_rate)
{
  const nax_resample_table* t = nax_resample_table_get(44100, out_rate);
  CHECK(t != NULL, "no table for 44100 -> %.2f", out_rate);
  if (!t)
    return;
  printf("44100 -> %.2f Hz: %d taps, -6 dB at %.0f Hz, flat to %.0f Hz, stopband from %.0f Hz\n", out_rate, t->taps,
         t->cutoff_hz, t->pass_hz, t->stop_hz);
  CHECK(t->stop_hz < out_rate / 2, "the stopband's edge %.0f Hz is over the output's Nyquist", t->stop_hz);
  static const double pass[] = {100, 440, 1000, 3000, 5000, 8000, 10000, 12000, 13000, 14000};
  double worst_pass = 0, worst_other = -200;
  for (size_t i = 0; i < sizeof pass / sizeof pass[0]; i++)
  {
    double lv, ot;
    tone(t, pass[i], &lv, &ot);
    worst_pass = fabs(lv) > fabs(worst_pass) ? lv : worst_pass;
    worst_other = ot > worst_other ? ot : worst_other;
    CHECK(fabs(lv) < 0.05, "%.0f Hz comes out at %.3f dB", pass[i], lv);
    CHECK(ot < -90, "%.0f Hz has another line at %.1f dB", pass[i], ot);
  }
  static const double stop[] = {16000, 16500, 17000, 18000, 19000, 20000, 21000, 22000};
  double worst_alias = -200;
  for (size_t i = 0; i < sizeof stop / sizeof stop[0]; i++)
  {
    double lv, ot;
    tone(t, stop[i], &lv, &ot);
    worst_alias = lv > worst_alias && stop[i] > 16000 ? lv : worst_alias;
    CHECK(lv < (stop[i] <= 16000 ? -75 : -80), "%.0f Hz folds back at %.1f dB", stop[i], lv);
    CHECK(ot < -90, "%.0f Hz has another line at %.1f dB", stop[i], ot);
  }
  const double sp = sweep(t, 20, 14000), sa = sweep(t, 16500, 22050);
  CHECK(fabs(sp) < 0.05, "a sweep 20 Hz - 14 kHz comes out at %.3f dB", sp);
  CHECK(sa < -80, "a sweep 16.5 - 22.05 kHz folds back at %.1f dB", sa);
  printf("  passband 100 Hz - 14 kHz: worst %.4f dB (sweep %.4f dB); other lines at most %.1f dB; aliases from 16.5 kHz at "
         "most %.1f dB (sweep 16.5 - 22.05 kHz %.1f dB)\n", worst_pass, sp, worst_other, worst_alias, sa);
}

/* a seek: the history primed from `lead` frames before frame P (taps / 2 - 1), the first output is frame P */
static void seek_place(void)
{
  const nax_resample_table* t = nax_resample_table_get(44100, 32000);
  if (!t)
    return;
  const long P = 100000;
  source s = {44100, 16000, 1234.5, 0, 0, 0};
  s.at = P - (t->taps / 2 - 1);
  nax_resampler r;
  nax_resampler_reset(&r, t);
  nax_resampler_prime(&r, pull, &s);
  float y[2];
  nax_resampler_step(&r, pull, &s, y);
  const double want = value(&s, P), err = fabs(y[0] - want);
  CHECK(err < 16000 * 1e-4, "a seek's first output %.3f, the frame there %.3f", y[0], want);
  printf("seek: the first output after a primed history %.3f, the asked frame's %.3f (%.1f dB apart)\n", y[0], want,
         20 * log10(err / 16000 + 1e-12));
}

int main(void)
{
  rate_pair(32000.0);
  rate_pair(108000000.0 / 3372.0);
  seek_place();
  if (failures)
    printf("%d failures\n", failures);
  else
    printf("all passed\n");
  return failures ? 1 : 0;
}
