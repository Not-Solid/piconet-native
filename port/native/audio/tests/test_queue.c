/* test_queue.c: the sound's queue (nax/queue.h) offline, on simulated clocks.
 *
 * A producer like the game's (lists of `push` frames at the input rate, pushed at each 59.94 Hz field's end, with an
 * optional jitter, a stall, a slow spell) and a consumer like SDL's (pulls of a device period on its own clock),
 * interleaved by their times in one thread, so every run is the same. The input is a known signal (two tones, or a
 * low-passed noise); each output sample's step |y[n] - y[n-1]| is checked against a bound a crossfade can never pass:
 *
 *   bound = 1.05 x (the input's own largest step) + pi x (the input's peak) / (crossfade frames) + 4
 *
 * (a crossfade's weight w rises at most pi / (2 X) a frame along its raised cosine, times the difference of the two
 * signals, at most twice the peak; 5 % for the converter's ripple, 4 LSB for rounding). A hard cut between two places
 * of these signals jumps by up to twice the peak (thousands over the bound). It also measures the latency: at each
 * pull, the time since the newest frame read was pushed, plus the converter's delay.
 *
 * Exit 0 when every check holds. Written with the queue (clean-fifo-1). SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "nax/queue.h"

/* (the cases list their leading fields only; the rest start at 0) */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const double PI = 3.14159265358979323846;
static nax_queue Q;
static int failures;

typedef struct scenario
{
  const char* name;
  double in_rate, out_rate;   /* nominal */
  int push;                   /* frames a push */
  double game_ppm;            /* the game's clock against real time */
  double dev_ppm;             /* the device's */
  int pull;                   /* frames a pull */
  double seconds;
  double jitter_ms;           /* a field's end late by up to this, at random */
  double stall_at, stall_s;   /* the game's thread stops (0: none) */
  int catch_up;               /* after the stall the game runs the missed fields at once */
  double slow_at, slow_s, slow_fps;   /* a slow spell: fields every 1/slow_fps s, each still one field of game time */
  double stop_at, stop_s;     /* not running (paused, loading) */
  double dev_gone_at, dev_gone_s;     /* the device asks for nothing */
  double pulls_from;          /* the device starts this early (an empty start) */
  int noise;                  /* 0 tones, 1 low-passed noise */
  /* checks */
  double settle_s;            /* checks of the depth after this */
  int want_gaps_max, want_cuts_max, want_repeats_max;   /* -1: not checked */
  double lat_tol_ms;          /* the mean latency after settling within the target +- this (0: not checked) */
  int target_ms;              /* 0: NAX_FIFO_BUFFER_MS */
  double pull_jitter_ms;      /* a pull late by up to this, at random (the schedule stays) */
  double hitch_every_s;       /* a hitch of the game's thread every this many seconds, 16 and 33 ms in turn, caught up */
} scenario;

typedef struct outcome
{
  int ok;
  double minutes, lat_mean, lat_min, lat_max, max_step, bound;
  nax_queue_counts c;
} outcome;
static outcome s_last;

/* the game's thread held at t: a stall, or one of the hitches */
static int held_at(const scenario* sc, double t)
{
  if (sc->stall_s > 0 && t >= sc->stall_at && t < sc->stall_at + sc->stall_s)
    return 1;
  if (sc->hitch_every_s > 0 && t >= sc->hitch_every_s)
  {
    const long k = (long)(t / sc->hitch_every_s);
    const double h = (k % 2 ? 16.0 : 33.0) * 1e-3;
    return t - k * sc->hitch_every_s < h;
  }
  return 0;
}

/* ---- the input signal, by frame index ---- */
static uint64_t s_rng;
static double rnd(void)
{
  s_rng = s_rng * 6364136223846793005ull + 1442695040888963407ull;
  return (double)(s_rng >> 11) / 9007199254740992.0;
}
static double s_nz[2][2];
static void signal_at(const scenario* sc, uint64_t i, int16_t lr[2])
{
  if (!sc->noise)
  {
    lr[0] = (int16_t)lrint(12000.0 * sin(2 * PI * 220.0 * (double)i / sc->in_rate));
    lr[1] = (int16_t)lrint(9000.0 * sin(2 * PI * 330.0 * (double)i / sc->in_rate + 1.0));
    return;
  }
  /* white noise through two one-pole low-passes (~600 Hz): RMS about 2500, peaks about 11000 (clipping at 14000 is a
   * guard only: a clipped noise would have steps of its own) */
  const double a = exp(-2 * PI * 600.0 / sc->in_rate);
  for (int c = 0; c < 2; c++)
  {
    s_nz[c][0] = a * s_nz[c][0] + (1 - a) * (rnd() * 2 - 1);
    s_nz[c][1] = a * s_nz[c][1] + (1 - a) * s_nz[c][0];
    double v = s_nz[c][1] * 25000.0;
    v = v > 14000 ? 14000 : v < -14000 ? -14000 : v;
    lr[c] = (int16_t)lrint(v);
  }
}

typedef struct result
{
  double in_step, in_peak, bound, max_step, max_step_event;
  double lat_sum, lat_min, lat_max;
  long lat_n;
  double depth_min, depth_max;
  int stop_nonzero;           /* samples not 0 while stopped, after the fade */
  int start_nonzero;          /* samples not 0 before the first push */
} result;

static double* s_push_time;   /* by push number */
static size_t s_push_cap;

static void run(const scenario* sc)
{
  const int target_ms = sc->target_ms ? sc->target_ms : NAX_FIFO_BUFFER_MS;
  nax_queue_config cfg = {sc->in_rate, sc->out_rate, target_ms, sc->push};
  s_last.ok = 0;
  if (nax_queue_init(&Q, &cfg) != 0)
  {
    printf("%s: FAIL: the queue did not start\n", sc->name);
    failures++;
    return;
  }
  const double delay_ms = nax_queue_delay_ms(&Q);
  const double xf = round(5.0 * sc->in_rate / 1000.0);
  s_rng = 12345;
  memset(s_nz, 0, sizeof s_nz);
  result r = {0};
  r.lat_min = r.depth_min = 1e9;
  const double field = 1001.0 / 60000.0;   /* one field of game time */
  const double game_rate = 1.0 + sc->game_ppm * 1e-6, dev_rate = 1.0 + sc->dev_ppm * 1e-6;
  const double pull_dt = sc->pull / (sc->out_rate * dev_rate);
  size_t pushes_max = (size_t)((sc->seconds + 10) * sc->in_rate * game_rate / sc->push) + 64;
  if (pushes_max > s_push_cap)
  {
    free(s_push_time);
    s_push_time = (double*)malloc(sizeof(double) * pushes_max);
    s_push_cap = pushes_max;
  }
  int16_t* in = (int16_t*)malloc((size_t)sc->push * 4 * 64);
  int16_t* out = (int16_t*)malloc((size_t)sc->pull * 4);
  uint64_t lists = 0, frames_in = 0;
  double game_t = 0;              /* game time made so far (seconds of fields) */
  double sched = field / game_rate, t_field = sched, t_pull = -sc->pulls_from, pull_sched = t_pull;
  long field_n = 0;
  double prev[2] = {0, 0};
  int have_prev = 0, pushed_any = 0;
  /* the input's own largest step and peak, over the whole signal as pushed */
  double last_in[2] = {0, 0};
  uint64_t last_in_at = 0;   /* (the input's step only between frames that follow each other) */
  int have_in = 0;
  nax_queue_counts before = nax_queue_counts_now(&Q);
  double next_report = 30.0, rep_dmin = 1e9, rep_dmax = 0, rep_lat = 0;
  long rep_n = 0;
  int started = 0;
  while (t_pull < sc->seconds || t_field < sc->seconds)
  {
    if (t_field <= t_pull)
    {
      /* a field's end on the game's thread */
      const double t = t_field;
      const int stalled = held_at(sc, t);
      const int hitch = !(sc->stall_s > 0 && t >= sc->stall_at && t < sc->stall_at + sc->stall_s);
      const int stopped = sc->stop_s > 0 && t >= sc->stop_at && t < sc->stop_at + sc->stop_s;
      double next = field / game_rate;
      if (sc->slow_s > 0 && t >= sc->slow_at && t < sc->slow_at + sc->slow_s)
        next = 1.0 / sc->slow_fps;
      if (stalled)
      {
        /* the thread is held: nothing runs. With catch-up the game's clock went on (its missed fields run at once at
         * the end); without, it stood */
        if (sc->catch_up || hitch)
          game_t += field;
        sched += next;
        t_field = sched;
        continue;
      }
      game_t += field;
      field_n++;
      nax_queue_set_running(&Q, !stopped);
      const uint64_t due = (uint64_t)(game_t * sc->in_rate / sc->push);
      if (!stopped)
      {
        while (lists < due)
        {
          const uint64_t at = lists * (uint64_t)sc->push;
          int n = 0;
          for (; n < 64 && lists < due; n++, lists++)
            for (int k = 0; k < sc->push; k++)
            {
              const uint64_t idx = at + (uint64_t)n * sc->push + k;
              signal_at(sc, idx, in + 2 * ((size_t)n * sc->push + k));
              for (int c = 0; c < 2; c++)
              {
                const double v = in[2 * ((size_t)n * sc->push + k) + c];
                if (have_in && idx == last_in_at + 1 && fabs(v - last_in[c]) > r.in_step)
                  r.in_step = fabs(v - last_in[c]);
                if (fabs(v) > r.in_peak)
                  r.in_peak = fabs(v);
                last_in[c] = v;
              }
              last_in_at = idx, have_in = 1;
            }
          /* the push times by the queue's own frame numbers: only frames it took */
          const uint64_t took0 = nax_queue_counts_now(&Q).pushed;
          nax_queue_push(&Q, in, (size_t)n * sc->push);
          const uint64_t took = nax_queue_counts_now(&Q).pushed - took0;
          for (uint64_t k = 0; k < took / (uint64_t)sc->push; k++)
            s_push_time[took0 / sc->push + k] = t;
          frames_in += (uint64_t)n * sc->push;
          pushed_any = 1;
        }
      }
      else
        lists = due;   /* (a stopped game's sound is not pushed: it is lost, as the caller does) */
      /* the next field's end on the schedule, late by the jitter (the schedule itself stays) */
      sched += next;
      t_field = sched + (sc->jitter_ms > 0 ? rnd() * sc->jitter_ms * 1e-3 : 0);
      continue;
    }
    /* a pull on the device's thread */
    const double t = t_pull;
    pull_sched += pull_dt;
    t_pull = pull_sched + (sc->pull_jitter_ms > 0 ? rnd() * sc->pull_jitter_ms * 1e-3 : 0);
    if (sc->dev_gone_s > 0 && t >= sc->dev_gone_at && t < sc->dev_gone_at + sc->dev_gone_s)
      continue;
    nax_queue_counts c0 = nax_queue_counts_now(&Q);
    const uint64_t rd0 = __atomic_load_n(&Q.rd, __ATOMIC_ACQUIRE);
    nax_queue_pull(&Q, out, (size_t)sc->pull);
    nax_queue_counts c1 = nax_queue_counts_now(&Q);
    const int event = c1.gaps != c0.gaps || c1.repeats != c0.repeats || c1.cuts != c0.cuts || c1.seams != c0.seams ||
                      c1.starts != c0.starts || c1.filled != c0.filled || c1.state != c0.state ||
                      c1.state != NAX_QUEUE_PLAYING;
    const int stopped_now = sc->stop_s > 0 && t >= sc->stop_at + 0.05 && t < sc->stop_at + sc->stop_s;
    for (int k = 0; k < sc->pull; k++)
      for (int c = 0; c < 2; c++)
      {
        const double v = out[2 * k + c];
        if (have_prev)
        {
          const double st = fabs(v - prev[c]);
          if (st > r.max_step)
            r.max_step = st;
          if (event && st > r.max_step_event)
            r.max_step_event = st;
        }
        prev[c] = v;
        if (stopped_now && v != 0)
          r.stop_nonzero++;
        if (!pushed_any && v != 0)
          r.start_nonzero++;
      }
    have_prev = 1;
    if (c1.state == NAX_QUEUE_PLAYING)
      started = 1;
    /* the depth and the latency: the frame in the middle of what this pull read waited from its push to this hand-off
     * (the pull's frames waited from about that less half a pull to that plus half a pull) */
    const double dm = nax_queue_depth_ms(&Q);
    const uint64_t rd = __atomic_load_n(&Q.rd, __ATOMIC_ACQUIRE);
    const uint64_t took_all = c1.pushed, mid = (rd0 + rd) / 2;
    if (started && c1.state == NAX_QUEUE_PLAYING && c0.state == NAX_QUEUE_PLAYING && rd > rd0 && rd <= took_all &&
        t >= sc->settle_s)
    {
      const double lat = (t - s_push_time[mid / sc->push]) * 1000.0 + delay_ms;
      r.lat_sum += lat, r.lat_n++;
      r.lat_min = lat < r.lat_min ? lat : r.lat_min;
      r.lat_max = lat > r.lat_max ? lat : r.lat_max;
      r.depth_min = dm < r.depth_min ? dm : r.depth_min;
      r.depth_max = dm > r.depth_max ? dm : r.depth_max;
      rep_lat += lat, rep_n++;
    }
    rep_dmin = dm < rep_dmin ? dm : rep_dmin;
    rep_dmax = dm > rep_dmax ? dm : rep_dmax;
    if (t >= next_report && sc->seconds >= 120)
    {
      printf("  %s t=%5.0f s: depth %5.1f..%5.1f ms, latency mean %5.1f ms, trim %+5d ppm, gaps %u, repeats %u, cuts %u\n",
             sc->name, t, rep_dmin, rep_dmax, rep_n ? rep_lat / rep_n : 0.0, (int)c1.trim_ppm, c1.gaps, c1.repeats,
             c1.cuts);
      next_report += sc->seconds >= 900 ? 300.0 : 30.0;
      rep_dmin = 1e9, rep_dmax = 0, rep_lat = 0, rep_n = 0;
    }
  }
  const nax_queue_counts c = nax_queue_counts_now(&Q);
  (void)before;
  r.bound = 1.05 * r.in_step + PI * r.in_peak / xf + 4.0;
  const double lat_mean = r.lat_n ? r.lat_sum / r.lat_n : 0;
  int ok = 1;
  char why[512] = "";
#define CHECK(cond, ...)                                                                \
  do                                                                                    \
  {                                                                                     \
    if (!(cond))                                                                        \
    {                                                                                   \
      ok = 0;                                                                           \
      snprintf(why + strlen(why), sizeof why - strlen(why), __VA_ARGS__);               \
    }                                                                                   \
  } while (0)
  CHECK(r.max_step <= r.bound, " [largest step %.0f over the bound %.0f]", r.max_step, r.bound);
  CHECK(sc->want_gaps_max < 0 || (int)c.gaps <= sc->want_gaps_max, " [gaps %u > %d]", c.gaps, sc->want_gaps_max);
  CHECK(sc->want_cuts_max < 0 || (int)c.cuts <= sc->want_cuts_max, " [cuts %u > %d]", c.cuts, sc->want_cuts_max);
  CHECK(sc->want_repeats_max < 0 || (int)c.repeats <= sc->want_repeats_max, " [repeats %u > %d]", c.repeats,
        sc->want_repeats_max);
  CHECK(sc->lat_tol_ms <= 0 || fabs(lat_mean - target_ms) <= sc->lat_tol_ms,
        " [mean latency %.1f ms not within %d +- %.0f]", lat_mean, target_ms, sc->lat_tol_ms);
  CHECK(r.stop_nonzero == 0, " [%d samples not silent while stopped]", r.stop_nonzero);
  CHECK(r.start_nonzero == 0, " [%d samples not silent before the first push]", r.start_nonzero);
  CHECK(c.pulled > 0 && c.pushed + c.dropped == frames_in, " [counts: pushed %llu of %llu, dropped %llu]",
        (unsigned long long)c.pushed, (unsigned long long)frames_in, (unsigned long long)c.dropped);
  printf("%s: %s%s\n", sc->name, ok ? "ok" : "FAIL", why);
  printf("  %.0f s, %.0f -> %.0f Hz (game %+.0f ppm, device %+.0f ppm), push %d, pull %d: largest step %.0f (at an "
         "event %.0f), bound %.0f (input step %.0f, peak %.0f)\n",
         sc->seconds, sc->in_rate, sc->out_rate, sc->game_ppm, sc->dev_ppm, sc->push, sc->pull, r.max_step,
         r.max_step_event, r.bound, r.in_step, r.in_peak);
  printf("  latency after %.0f s: mean %.1f ms (%.1f..%.1f), depth %.1f..%.1f ms; trim %+d ppm; gaps %u (%.1f ms "
         "filled), repeats %u, cuts %u, seams %u, starts %u, silent %.1f ms, dropped %llu\n",
         sc->settle_s, lat_mean, r.lat_n ? r.lat_min : 0.0, r.lat_n ? r.lat_max : 0.0, r.lat_n ? r.depth_min : 0.0,
         r.depth_max, (int)c.trim_ppm, c.gaps, c.filled * 1000.0 / sc->in_rate, c.repeats, c.cuts, c.seams, c.starts,
         c.silent * 1000.0 / sc->out_rate, (unsigned long long)c.dropped);
  if (!ok)
    failures++;
  s_last.ok = ok, s_last.minutes = (sc->seconds - sc->settle_s) / 60.0, s_last.lat_mean = lat_mean;
  s_last.lat_min = r.lat_n ? r.lat_min : 0, s_last.lat_max = r.lat_max, s_last.max_step = r.max_step;
  s_last.bound = r.bound, s_last.c = c;
  free(in);
  free(out);
}

/* --replay PUSH.csv [PULL_FRAMES [PULL_JITTER_MS [DEVICE_PPM]]]: the game's real pushes (APP_SOUND_DEVICE_WAV's
 * FILE.push.csv: "ms,frames,queue_ms,shown", a line a list, as the game made them on a real PC) against a device on a
 * true clock pulling PULL_FRAMES at 32000 Hz (320: WASAPI's 10 ms period) late by up to PULL_JITTER_MS, for each
 * target in turn: what the queue does and the latency from a push to the hand-off (sound-2, 2026-12-06) */
static int replay(const char* path, int pull, double pull_jitter_ms, double dev_ppm)
{
  const double AI = 108000000.0 / 3372.0;
  FILE* f = fopen(path, "r");
  if (!f)
  {
    printf("replay: %s cannot be read\n", path);
    return 1;
  }
  size_t n = 0, cap = 1 << 16;
  double* at = (double*)malloc(sizeof(double) * cap);
  char line[256];
  while (fgets(line, sizeof line, f))
  {
    double ms;
    int frames, shown;
    double qd;
    if (sscanf(line, "%lf,%d,%lf,%d", &ms, &frames, &qd, &shown) != 4 || !shown || frames != 160)
      continue;
    if (n == cap)
      at = (double*)realloc(at, sizeof(double) * (cap *= 2));
    at[n++] = ms * 1e-3;
  }
  fclose(f);
  if (n < 1000)
  {
    printf("replay: %s: only %zu pushes\n", path, n);
    free(at);
    return 1;
  }
  const double t0 = at[0], secs = at[n - 1] - t0;
  static const int targets[] = {18, 20, 22, 24, 26, 27, 28, 30, 32, 35, 40};
  printf("replay %s: %zu lists over %.1f s; device pulls %d frames at 32000 Hz (%.1f ms), late by up to %.1f ms, %+.0f ppm\n",
         path, n, secs, pull, pull / 32.0, pull_jitter_ms, dev_ppm);
  printf("| target | gaps | ms filled | repeats | cuts | latency mean (5%%..95%%) | min..max | largest step / bound |\n");
  printf("|---|---|---|---|---|---|---|---|\n");
  int16_t* in = (int16_t*)malloc(160 * 4);
  int16_t* out = (int16_t*)malloc((size_t)pull * 4);
  double* lats = (double*)malloc(sizeof(double) * (size_t)(secs * 32000.0 / pull + 64));
  scenario sc = {"replay", AI, 32000, 160};
  for (size_t ti = 0; ti < sizeof targets / sizeof targets[0]; ti++)
  {
    nax_queue_config cfg = {AI, 32000, targets[ti], 160};
    if (nax_queue_init(&Q, &cfg) != 0)
    {
      printf("| %d ms | (the queue refuses this target) |\n", targets[ti]);
      continue;
    }
    nax_queue_set_running(&Q, 1);
    const double delay_ms = nax_queue_delay_ms(&Q);
    s_rng = 777;
    const double pull_dt = pull / (32000.0 * (1.0 + dev_ppm * 1e-6));
    double sched = 0, t_pull = 0, prev[2] = {0, 0}, in_step = 0, in_peak = 0, last_in[2] = {0, 0}, max_step = 0;
    int have_prev = 0, started = 0;
    size_t li = 0, nl = 0;
    uint64_t idx = 0;
    while (li < n || t_pull < secs)
    {
      if (li < n && at[li] - t0 <= t_pull)
      {
        for (int k = 0; k < 160; k++, idx++)
        {
          signal_at(&sc, idx, in + 2 * k);
          for (int c = 0; c < 2; c++)
          {
            const double v = in[2 * k + c];
            if (idx && fabs(v - last_in[c]) > in_step)
              in_step = fabs(v - last_in[c]);
            in_peak = fabs(v) > in_peak ? fabs(v) : in_peak;
            last_in[c] = v;
          }
        }
        if (li >= s_push_cap)
        {
          free(s_push_time);
          s_push_cap = n + 64;
          s_push_time = (double*)malloc(sizeof(double) * s_push_cap);
        }
        s_push_time[li] = at[li] - t0;
        nax_queue_push(&Q, in, 160);
        li++;
        continue;
      }
      if (t_pull >= secs)
        break;
      const double t = t_pull;
      sched += pull_dt;
      t_pull = sched + (pull_jitter_ms > 0 ? rnd() * pull_jitter_ms * 1e-3 : 0);
      const nax_queue_counts c0 = nax_queue_counts_now(&Q);
      const uint64_t rd0 = __atomic_load_n(&Q.rd, __ATOMIC_ACQUIRE);
      nax_queue_pull(&Q, out, (size_t)pull);
      const nax_queue_counts c1 = nax_queue_counts_now(&Q);
      for (int k = 0; k < pull; k++)
        for (int c = 0; c < 2; c++)
        {
          const double v = out[2 * k + c];
          if (have_prev && fabs(v - prev[c]) > max_step)
            max_step = fabs(v - prev[c]);
          prev[c] = v;
        }
      have_prev = 1;
      started |= c1.state == NAX_QUEUE_PLAYING;
      const uint64_t rd = __atomic_load_n(&Q.rd, __ATOMIC_ACQUIRE), mid = (rd0 + rd) / 2;
      if (started && c0.state == NAX_QUEUE_PLAYING && c1.state == NAX_QUEUE_PLAYING && rd > rd0 && mid / 160 < li &&
          t > 5.0)
        lats[nl++] = (t - s_push_time[mid / 160]) * 1000.0 + delay_ms;
    }
    const nax_queue_counts c = nax_queue_counts_now(&Q);
    double sum = 0, mn = 1e9, mx = 0;
    for (size_t i = 0; i < nl; i++)
      sum += lats[i], mn = lats[i] < mn ? lats[i] : mn, mx = lats[i] > mx ? lats[i] : mx;
    /* (the 5 % and 95 % points by a sort of a copy) */
    double p5 = 0, p95 = 0;
    if (nl)
    {
      double* s = (double*)malloc(sizeof(double) * nl);
      memcpy(s, lats, sizeof(double) * nl);
      for (size_t i = 1; i < nl; i++)
        for (size_t j = i; j > 0 && s[j - 1] > s[j]; j--)
        {
          const double x = s[j];
          s[j] = s[j - 1], s[j - 1] = x;
        }
      p5 = s[nl / 20], p95 = s[nl - 1 - nl / 20];
      free(s);
    }
    const double bound = 1.05 * in_step + PI * in_peak / round(5.0 * AI / 1000.0) + 4.0;
    printf("| %d ms | %u | %.0f | %u | %u | %.1f (%.1f..%.1f) | %.1f..%.1f | %.0f / %.0f%s |\n", targets[ti], c.gaps,
           c.filled * 1000.0 / AI, c.repeats, c.cuts, nl ? sum / nl : 0.0, p5, p95, nl ? mn : 0.0, mx, max_step, bound,
           max_step <= bound ? "" : " OVER");
  }
  free(in);
  free(out);
  free(lats);
  free(at);
  free(s_push_time);
  return 0;
}

int main(int argc, char** argv)
{
  const double AI = 108000000.0 / 3372.0;
  if (argc > 2 && !strcmp(argv[1], "--replay"))
    return replay(argv[2], argc > 3 ? atoi(argv[3]) : 320, argc > 4 ? atof(argv[4]) : 1.0, argc > 5 ? atof(argv[5]) : 0.0);
  const int quick = argc > 1 && !strcmp(argv[1], "--quick");
  const double longrun = quick ? 120.0 : 1800.0, minutes = quick ? 60.0 : 300.0;
  /* name, in, out, push, game ppm, dev ppm, pull, seconds, jitter, stall at/s, catch-up, slow at/s/fps, stop at/s,
   * device gone at/s, pulls from, noise; settle, gaps, cuts, repeats max, latency tolerance */
  const scenario list[] = {
    {"clocks +300 ppm", AI, 32000, 160, 300, 0, 743, minutes, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30, 0, 0, 0, 5},
    {"clocks -300 ppm", AI, 32000, 160, -300, 0, 743, minutes, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30, 0, 0, 0, 5},
    {"clocks +1% (game fast)", AI, 32000, 160, 10000, 0, 743, 120, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, -1, 0,
     30},
    {"clocks -1% (game slow)", AI, 32000, 160, -10000, 0, 743, 120, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, -1,
     45},
    {"stall 300 ms, caught up", AI, 32000, 160, 0, 0, 743, 30, 0, 10, 0.3, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 15, -1, -1, -1,
     5},
    {"stall 300 ms, not caught up", AI, 32000, 160, 0, 0, 743, 30, 0, 10, 0.3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 15, -1, -1,
     -1, 5},
    {"stall 40 ms (a hitch), caught up", AI, 32000, 160, 0, 0, 743, 30, 0, 10, 0.04, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 15, 0,
     -1, -1, 5},
    {"stall 120 ms, caught up, noise", AI, 32000, 160, 0, 0, 743, 30, 0, 10, 0.12, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 15, -1,
     -1, -1, 5},
    /* the hidden test's device (SDL's dummy driver on Windows) measured 2026-12-06: its pulls 1.3-1.5 % under 32000 a
     * second while the game's pushes ran 700 ppm over 32028.47 (both captures) */
    {"device 1.4 % slow (SDL's dummy)", AI, 32000, 160, 700, -14000, 743, 120, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10,
     0, -1, 0, 15},
    {"long run, jitter 4 ms, +50 ppm", AI, 32000, 160, 50, -20, 441, longrun, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30,
     0, 0, 0, 5},
    {"start and stop (2 s stopped)", AI, 32000, 160, 0, 0, 743, 20, 0, 0, 0, 0, 0, 0, 0, 8, 2, 0, 0, 0, 0, 12, 0, 0, 0,
     5},
    {"empty start (device 1 s early)", AI, 32000, 160, 0, 0, 743, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 3, 0, 0, 0,
     5},
    {"slow game (50 fps for 10 s)", AI, 32000, 160, 0, 0, 743, 30, 0, 0, 0, 0, 5, 10, 50, 0, 0, 0, 0, 0, 0, 22, -1, -1,
     -1, 10},
    /* (at 40 ms the way back from the overflow may run dry once, for a few ms: one gap allowed) */
    {"device stops asking for 2 s", AI, 32000, 160, 0, 0, 743, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 2, 0, 0, 12, 1, -1, -1,
     5},
    {"48 kHz in and out, +200 ppm", 48000, 48000, 240, 200, 0, 480, 120, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30, 0, 0,
     0, 5},
    {"48 kHz in and out, stall 300 ms", 48000, 48000, 240, 0, 0, 480, 30, 0, 10, 0.3, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 15,
     -1, -1, -1, 5},
  };
  if (argc > 1 && !strcmp(argv[1], "--table"))
  {
    /* what lower targets cost under realistic conditions: clocks 200 ppm apart, pulls of 10 ms late by up to 4 ms,
     * a 16 ms and a 33 ms hitch of the game's thread in turn every 3 s (caught up), 10 minutes each */
    static const int targets[] = {20, 30, 40, 50, 60, 80};
    const double secs = argc > 2 ? atof(argv[2]) : 600.0;
    printf("| target | pulls | gaps/min | ms filled/min | repeats/min | cuts/min | latency mean (min..max) | largest step / bound |\n");
    printf("|---|---|---|---|---|---|---|---|\n");
    for (int pi = 0; pi < 2; pi++)
      for (size_t i = 0; i < sizeof targets / sizeof targets[0]; i++)
      {
        const int pull = pi ? 743 : 320;
        scenario sc = {"table", AI, 32000, 160, 200, 0, pull, secs, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, -1, -1,
                       -1, 0, targets[i], 4.0, 3.0};
        char name[64];
        snprintf(name, sizeof name, "target %d ms, pulls %d", targets[i], pull);
        sc.name = name;
        run(&sc);
        const double m = s_last.minutes;
        printf("TABLE | %d ms | %s | %.1f | %.0f | %.1f | %.1f | %.1f (%.1f..%.1f) | %.0f / %.0f |\n", targets[i],
               pi ? "23 ms (dummy)" : "10 ms", s_last.c.gaps / m, s_last.c.filled * 1000.0 / AI / m,
               s_last.c.repeats / m, s_last.c.cuts / m, s_last.lat_mean, s_last.lat_min, s_last.lat_max,
               s_last.max_step, s_last.bound);
      }
    free(s_push_time);
    return failures ? 1 : 0;
  }
  printf("the sound's queue: target %d ms (NAX_FIFO_BUFFER_MS), crossfades 5 ms, pieces up to 20 ms, trim at most %d ppm\n",
         NAX_FIFO_BUFFER_MS, NAX_QUEUE_TRIM_PPM);
  for (size_t i = 0; i < sizeof list / sizeof list[0]; i++)
    run(&list[i]);
  printf(failures ? "nax_test_queue: %d FAILED\n" : "nax_test_queue: all passed\n", failures);
  free(s_push_time);
  return failures ? 1 : 0;
}
