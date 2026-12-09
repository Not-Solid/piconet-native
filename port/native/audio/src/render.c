/* render.c: the sound renderer (nax/render.h; sound-4). The game's voices made on the sound device's clock from the
 * game thread's records, at each pull of the device.
 *
 * Sources: the game's AX library in the decompilation (CC0: what the PB words mean, the sync's flags), SPEC-ax.md
 * (the DSP's stages as F-Zero GX uses them), the exact mixer's accelerator in this folder (ax_accel_read: decoding,
 * addresses, the end and the loop), textbooks for the pitch conversion (band-limited interpolation with a
 * Kaiser-windowed sinc: J. O. Smith, "Digital Audio Resampling"; J. F. Kaiser's window) and the limiter (a tanh knee).
 * Surround (surround-2, the positional sound): head-related filters from the SADIE II database (University of York,
 * Apache 2.0: render_hrtf.h, audio/tools/hrtf_grid.py), applied as minimum-phase filters after a fractional delay of
 * each ear (Kulkarni, Isabelle and Colburn, JASA 105(5) 1999; Plogsties et al., AES 108 2000: minimum phase plus the
 * right delay is heard as the measured response), interpolated between the nearest measured directions, a filter change
 * crossfaded (Hoffmann and Moller, Acta Acustica 94(6) 2008: crossfading outputs equals interpolating filters; ITD
 * jumps of 5-9 us are heard, so delays glide per sample); the fractional delay a Kaiser-windowed sinc (textbook);
 * speakers by V. Pulkki's vector base amplitude panning (JAES 45(6) 1997) in two dimensions with his multiple-direction
 * spread (MDAP, IEEE WASPAA 1999); the air's absorption from ISO 9613-1's coefficient at 4 kHz. No emulator source,
 * no library's source.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "nax/render.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ax_internal.h"
#include "nax/resample.h"
#include "render_fx.h"
#include "render_hrtf.h"
#include "render_acou.h" /* (acoustics: Options' "Acoustics", off by default) */

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

double nax_rnd_clock_ms(void)
{
#ifdef _WIN32
  static LARGE_INTEGER f;
  LARGE_INTEGER c;
  if (!f.QuadPart)
    QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&c);
  return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec * 1e-6;
#endif
}

#define LD(p) __atomic_load_n(p, __ATOMIC_ACQUIRE)
#define ST(p, v) __atomic_store_n(p, v, __ATOMIC_RELEASE)

/* ======================================================================================================== the link
 * Records: a ring of LINK_SLOTS whole records (the producer writes slot wr % LINK_SLOTS, the consumer reads rd).
 * ARAM writes: a byte ring of entries (u32 offset, u32 length, then the bytes, 8-aligned). A write that does not fit
 * (longer than a quarter of the ring, or no room) is not logged: the next record carries a whole copy of ARAM in one
 * of two buffers (the consumer holds one, gives the other back when it takes a new one). */
enum
{
  LINK_SLOTS = 512,        /* 2.5 s of lists */
  LOG_BYTES = 8u << 20,
};

struct nax_rnd_link
{
  nax_rnd_list* slot;
  uint64_t wr, rd;
  uint8_t* log;
  uint64_t log_wr, log_rd;
  int need_copy;           /* (producer) a whole copy is due: the log lost a write, or none was made yet */
  uint8_t* copy[2];
  int copy_busy[2];        /* 1: handed to the consumer (or held by it); the consumer clears the one it lets go */
  nax_rnd_link_counts c;
};

nax_rnd_link* nax_rnd_link_create(void)
{
  nax_rnd_link* k = (nax_rnd_link*)calloc(1, sizeof *k);
  if (!k)
    return NULL;
  k->slot = (nax_rnd_list*)calloc(LINK_SLOTS, sizeof(nax_rnd_list));
  k->log = (uint8_t*)malloc(LOG_BYTES);
  k->copy[0] = (uint8_t*)calloc(1, NAX_RND_ARAM);
  k->copy[1] = (uint8_t*)calloc(1, NAX_RND_ARAM);
  if (!k->slot || !k->log || !k->copy[0] || !k->copy[1])
  {
    nax_rnd_link_destroy(k);
    return NULL;
  }
  k->need_copy = 1;
  return k;
}

void nax_rnd_link_destroy(nax_rnd_link* k)
{
  if (!k)
    return;
  free(k->slot);
  free(k->log);
  free(k->copy[0]);
  free(k->copy[1]);
  free(k);
}

void nax_rnd_link_aram(nax_rnd_link* k, const uint8_t* aram, uint32_t dst, uint32_t len)
{
  if (!len || k->need_copy)
    return; /* (a whole copy comes with the next record: it holds this write too) */
  dst &= NAX_RND_ARAM - 1;
  if (dst + len > NAX_RND_ARAM)
    len = NAX_RND_ARAM - dst;
  const uint64_t need = 8u + (((uint64_t)len + 7u) & ~7ull);
  const uint64_t room = LOG_BYTES - (k->log_wr - LD(&k->log_rd));
  if (len > LOG_BYTES / 4 || need > room)
  {
    k->need_copy = 1;
    k->c.aram_overflows++;
    return;
  }
  const uint32_t head[2] = {dst, len};
  const uint64_t at = k->log_wr % LOG_BYTES; /* (8-aligned, the ring a multiple of 8: a head never wraps) */
  memcpy(k->log + at, head, 8);
  const uint64_t b = (at + 8) % LOG_BYTES, first = LOG_BYTES - b < len ? LOG_BYTES - b : len;
  memcpy(k->log + b, aram + dst, first);
  if (first < len)
    memcpy(k->log, aram + dst + first, len - first);
  k->c.aram_bytes += len, k->c.aram_entries++;
  ST(&k->log_wr, k->log_wr + need);
}

int nax_rnd_link_push(nax_rnd_link* k, nax_rnd_list* l, const uint8_t* aram)
{
  if (k->wr - LD(&k->rd) >= LINK_SLOTS)
  {
    k->c.dropped++;
    return 0;
  }
  l->aram_swap = -1;
  if (l->resync)
    k->need_copy = 1;
  if (k->need_copy && aram)
  {
    for (int i = 0; i < 2; i++)
      if (!LD(&k->copy_busy[i]))
      {
        memcpy(k->copy[i], aram, NAX_RND_ARAM);
        ST(&k->copy_busy[i], 1);
        l->aram_swap = i;
        k->need_copy = 0;
        k->c.aram_copies++;
        break;
      }
  }
  l->aram_log = k->log_wr;
  nax_rnd_list* s = &k->slot[k->wr % LINK_SLOTS];
  memcpy(s, l, offsetof(nax_rnd_list, v) + (size_t)l->n * sizeof(nax_rnd_voice_in));
  k->c.pushed++;
  ST(&k->wr, k->wr + 1);
  return 1;
}

nax_rnd_link_counts nax_rnd_link_counts_now(const nax_rnd_link* k) { return k->c; }

/* (consumer) the log's entries up to `to`, each handed to `put` (its bytes in one or two pieces: the log wraps) */
typedef void (*log_put_fn)(void* u, uint32_t dst, const uint8_t* p1, uint32_t n1, const uint8_t* p2, uint32_t n2);
static void log_apply(nax_rnd_link* k, uint64_t to, log_put_fn put, void* u)
{
  uint64_t rd = k->log_rd;
  while (rd < to)
  {
    uint32_t head[2];
    const uint64_t at = rd % LOG_BYTES;
    memcpy(head, k->log + at, 8);
    const uint32_t dst = head[0], len = head[1];
    const uint64_t b = (at + 8) % LOG_BYTES, first = LOG_BYTES - b < len ? LOG_BYTES - b : len;
    put(u, dst, k->log + b, (uint32_t)first, k->log, (uint32_t)(len - first));
    rd += 8u + (((uint64_t)len + 7u) & ~7ull);
  }
  ST(&k->log_rd, rd);
}

/* ===================================================================================== the pitch conversion
 * Band-limited interpolation (Smith, "Digital Audio Resampling"): y(t) = sum_n x[n] * fc * h(fc * (t - n)), with
 * h(x) = sinc(x) * w(x / ZC), w a Kaiser window (beta 8: side lobes about 80 dB down), ZC = 20 zero crossings a side.
 * fc, the cutoff (1 = the input's Nyquist frequency): ROLLOFF when the voice's rate is raised (step <= 1), ROLLOFF /
 * step when it is lowered (then below the output's Nyquist frequency: no alias folds back). The window's transition
 * is about +-0.06 x fc of the input rate around the cutoff; with ROLLOFF 0.94 a sine is clean (images and aliases
 * 70-90 dB down) up to about 0.41 x its input rate (18 kHz for the music's 44.1 kHz, 9 kHz for 22 kHz effects), and
 * content between that and the input's Nyquist leaves images attenuated by the transition (nax_render_bench synth).
 * The kernel is a table of LP phases a zero crossing, read with linear interpolation between phases. For step <= 1
 * the taps of one output share their phase, so the kernel is also held as a bank (phase, tap) with fc in it, and an
 * output is two dot products of TAPS. Why this design: the effects come at thousands of distinct ratios (3,764 in the
 * demo10 recording's census), so the conversion must take any ratio, smoothly varying; lowering a rate (up to 4x:
 * the most the game asks) needs the kernel stretched by the step; and a sinc this long is flat to near the cutoff,
 * which a short polynomial interpolator is not. */
enum
{
  ZC = 20,
  LP = 256,
  TAPS = 44,  /* 2 x ceil(ZC / ROLLOFF) */
  HIST = 512, /* decoded input kept per voice (a power of two): 2 x ZC / ROLLOFF x MAX_STEP and margin */
};
#define ROLLOFF 0.94
#define KAISER_BETA 8.0
/* (the console's character) the carry from the 32 kHz timeline to the 48 kHz mix: its own bank, wider than the voices'
 * (the timeline holds what the console's output held, up to its 16 kHz Nyquist, the fold-back near it included): its
 * cutoff CROLLOFF x 16 kHz, CZC zero crossings a side, CTAPS = 2 x ceil(CZC / CROLLOFF) taps (the macros for the
 * bench's trials). Measured (nax_render_bench sweep, a sine at 32028.47 Hz carried alone), dB at 14 / 14.5 / 15 /
 * 15.5 kHz: the voices' bank (0.94, 20) -0.50 / -2.03 / -5.50 / -11.80; 0.97, 32: 0 / -0.04 / -1.00 / -5.51; 1.0, 20:
 * 0 / -0.11 / -0.69 / -2.38; this one (0.985, 40) 0 / 0 / -0.08 / -2.18, at about 1.6 times the console path's time
 * (bench m283: 182 -> 293 us a list) */
#ifndef NAX_CARRY_ROLLOFF
#define NAX_CARRY_ROLLOFF 0.985
#define NAX_CARRY_ZC 40
#define NAX_CARRY_TAPS 82
#endif
/* (fidelity-1) the output's headroom: the same sound as before, this much lower before the limiter, wherever the output
 * is not the console's own mix (Console sound off, Spatial audio Headphones or speakers, or Acoustics on: the stages
 * the console has not). The game's own mix goes over full scale a few moments an ordinary race (1-20 frames each), and
 * in a dense 30-racer online race all the time (the gate's sx2: up to +4.3 dB, the console's compressor falling 485
 * times in 100 s); the console's compressor catches the peaks with one list of look-ahead (it sees the list before it
 * sends it), ours starts at the peak (no delay) and the limiter took the first peak. Headphones' placement adds up to
 * +1.0 dB at the peaks (a placed sound's power through the near ear's filter). At the owner's settings the limiter's
 * input reached 1.18 in ordinary races and 1.37-1.48 in sx2: HEAD_DB keeps sx2 under full scale. HEAD_ACOU_DB more while
 * the acoustics run on Stereo (their reflections panned on the main pair and the tail: +0.6..+0.8 dB at the peaks).
 * With Console sound on, Stereo and Acoustics off the mix is untouched, bit for bit. Measured: fzgx-docs
 * agent_docs/fidelity-1/STATE.md. A change glides over HEAD_GLIDE_S. */
#define HEAD_DB 3.5f
#define HEAD_ACOU_DB 0.8f
#define HEAD_GLIDE_S 0.05
#define AUX_LATE 480 /* (2 lists at 48 kHz: 2 x 160 x 48000 / 32028.47 = 479.6) */
#define AUX_RING 512 /* (a power of two above it) */
/* (the console's character) the aux buses on the 32 kHz timeline: each voice's 32 kHz samples sent into them as they
 * are made (the console's DSP mixes its aux buses at its own rate), the effects run there at the game's own line lengths
 * (sound-5, 12-06: the high-quality reverb run at 48 kHz with its lines scaled differs from the same reverb at 32 kHz
 * by -12.5 dB in waveform, the same level: out-folder tools/fxrate.c), their return two lists late (320 samples:
 * exactly the console's), carried to the mix by the carry's bank. Both effects run always (the 48 kHz ones on the 48 kHz
 * aux buses too: a few multiply-adds a sample), so a change of character crossfades the two returns, the tails kept */
#define AUX_LATE32 320
#define RING32 2048 /* (a power of two: the 32 kHz sends' and returns' rings) */
#define CROLLOFF NAX_CARRY_ROLLOFF
#define CZC NAX_CARRY_ZC
#define CTAPS NAX_CARRY_TAPS
#define MAX_STEP 4.0
/* a stream voice's place against the game's (the control step's). The game refills the half of the stream's ring its
 * place has left (axrna_update_play; measured in the recordings: the music's 4096-sample ring at 44.1 kHz, 2048-sample
 * writes 7-25 ms after the game's place entered the other half, so the data ahead of the game's place is written only
 * 21 ms ahead at the least). Ours plays behind the game's place: what it reads has always been written, and a write
 * landing between ours and the game's (the next lap's, over the lap ours still plays) is held back until ours has
 * passed it (stream_hold). The lead seen at each record jitters by a pull period and a field's lists applied at once,
 * so the target is well inside the safe part, the nudge follows the lead filtered over about a second, and a stream is
 * moved (crossfaded) only when the lead leaves the safe part (a jump of the game's: a rewind, a load, a seek). A stream
 * starts at the game's place and is trimmed back to the target (0.2%: 2 ms a second). (Before 12-06 the target was 32
 * ms AHEAD of the game's place, from a wrong reading of the refill rule: half the refills landed where ours had read
 * already, a break in the music each time: the owner's crackle under the menus.) */
#define STREAM_LEAD_MS (-8.0)
#define STREAM_BEHIND_MS (-40.0)
#define STREAM_AHEAD_MS 16.0
#define STREAM_EMA 0.012
#define PEND_N 32
#define PEND_BYTES 65536 /* (a list's weight: about 80 lists, 0.4 s) */

static float s_kz[ZC * LP + 2];               /* h(i / LP), i = 0 .. ZC*LP (+ guard) */
static float s_bank[LP + 1][TAPS];             /* ROLLOFF * h(ROLLOFF * (k - p/LP)) for tap k = j - TAPS/2 + 1 */
static float s_bank_d[LP][TAPS];               /* bank[p+1] - bank[p] */
static float s_cbank[LP + 1][CTAPS];           /* (the carry's, the same way: CROLLOFF, CZC) */
static float s_cbank_d[LP][CTAPS];
static int s_kernel_ready;

static double bessel_i0(double x)
{
  double s = 1.0, t = 1.0;
  for (int k = 1; k < 60; k++)
  {
    t *= (x / (2.0 * k)) * (x / (2.0 * k));
    s += t;
    if (t < 1e-14 * s)
      break;
  }
  return s;
}

static double kernel_zc(double x, double zc)
{
  x = fabs(x);
  if (x >= zc)
    return 0.0;
  const double r = x / zc;
  const double w = bessel_i0(KAISER_BETA * sqrt(1.0 - r * r)) / bessel_i0(KAISER_BETA);
  const double pi = 3.14159265358979323846;
  const double s = x < 1e-9 ? 1.0 : sin(pi * x) / (pi * x);
  return s * w;
}
static double kernel(double x) { return kernel_zc(x, ZC); }

static void kernel_init(void)
{
  if (s_kernel_ready)
    return;
  for (int i = 0; i <= ZC * LP; i++)
    s_kz[i] = (float)kernel((double)i / LP);
  s_kz[ZC * LP + 1] = 0.0f;
  for (int p = 0; p <= LP; p++)
  {
    double sum = 0.0, h[TAPS];
    for (int j = 0; j < TAPS; j++)
      sum += h[j] = ROLLOFF * kernel(ROLLOFF * ((double)(j - TAPS / 2 + 1) - (double)p / LP));
    for (int j = 0; j < TAPS; j++) /* (each phase normalised: DC gain exactly 1) */
      s_bank[p][j] = (float)(h[j] / sum);
  }
  for (int p = 0; p < LP; p++)
    for (int j = 0; j < TAPS; j++)
      s_bank_d[p][j] = s_bank[p + 1][j] - s_bank[p][j];
  for (int p = 0; p <= LP; p++)
  {
    double sum = 0.0, h[CTAPS];
    for (int j = 0; j < CTAPS; j++)
      sum += h[j] = CROLLOFF * kernel_zc(CROLLOFF * ((double)(j - CTAPS / 2 + 1) - (double)p / LP), CZC);
    for (int j = 0; j < CTAPS; j++)
      s_cbank[p][j] = (float)(h[j] / sum);
  }
  for (int p = 0; p < LP; p++)
    for (int j = 0; j < CTAPS; j++)
      s_cbank_d[p][j] = s_cbank[p + 1][j] - s_cbank[p][j];
  s_kernel_ready = 1;
}

/* =============================================================================== surround: the sources' helpers
 * (surround-2) A sound source: the voices with one source key (a machine; one place of the game's one-shot pass),
 * rendered for its own direction and distance. The helpers here: the fractional delay that gives each ear its time,
 * the head-related filters for a direction (render_hrtf.h), the speakers' panning. */
enum
{
  SRC_N = NAX_RND_SOURCES,
  SUB = 32,                         /* a source's direction, filters and gains move once a sub-block (0.67 ms) */
  FD_H = NAX_RND_HRTF_DELAY,        /* the fractional delay: 2 FD_H taps; its half length is the added delay */
  FD_PH = 64,                       /* its kernel's phases (linear between) */
  SRC_RING = 128,                   /* a source's mono input kept (a power of two: FD_H + the largest ITD + FD_H) */
  SRC_TAIL = SRC_RING + NAX_HRTF_TAPS, /* frames of silence in, after which a source's rings are silence */
  SPK_MAX = 8,
};
#define SRC_GLIDE_S 0.008           /* the time constant a source's direction and distance glide with to the game's */
#define SRC_MOVE_COS 0.9999985f     /* (cos 0.1 degrees) a source moved this far gets new gains (speakers) */
#define HRTF_MOVE_COS 0.9998477f    /* (cos 1 degree) ... new head-related filters, crossfaded over a sub-block (the
                                     * between-ears delay glides every sub-block apart; switching between filters 4.1
                                     * degrees apart was the least heard: Hoffmann and Moller 2008) */
#define FD_CUT 0.90                 /* the fractional delay's cutoff, of the Nyquist frequency */
#define FD_BETA 5.0                 /* (its Kaiser window's) */
#define MDAP_SPREAD 15.0f           /* degrees: on speakers a source is panned as three directions, it and +-this */
#define AIR_DB_M_4K 0.0229f         /* ISO 9613-1, 20 C, 70% humidity: the air takes 22.9 dB a km at 4 kHz */

static float s_fd[FD_PH + 1][2 * FD_H]; /* the delay's kernel by phase f: tap m weighs x[i - FD_H + 1 + m], t = i + f */

static void fd_init(void)
{
  const double pi = 3.14159265358979323846;
  for (int p = 0; p <= FD_PH; p++)
  {
    const double f = (double)p / FD_PH;
    double h[2 * FD_H], sum = 0.0;
    for (int m = 0; m < 2 * FD_H; m++)
    {
      const double x = f + FD_H - 1 - m; /* (the tap's distance from the place read) */
      const double r = x / FD_H;
      const double w = fabs(r) >= 1.0 ? 0.0 : bessel_i0(FD_BETA * sqrt(1.0 - r * r)) / bessel_i0(FD_BETA);
      const double a = FD_CUT * x;
      sum += h[m] = FD_CUT * (fabs(a) < 1e-9 ? 1.0 : sin(pi * a) / (pi * a)) * w;
    }
    for (int m = 0; m < 2 * FD_H; m++) /* (each phase's DC gain exactly 1) */
      s_fd[p][m] = (float)(h[m] / sum);
  }
}

/* x delayed by `d` frames (d >= FD_H), read from a ring of SRC_RING whose newest frame is index `n` */
static inline float fd_read(const float* ring, int64_t n, float d)
{
  const double t = (double)n - (double)d;
  const int64_t ti = (int64_t)floor(t);
  const float ph = (float)(t - (double)ti) * FD_PH;
  const int p = (int)ph;
  const float pf = ph - (float)p;
  const float* k0 = s_fd[p];
  const float* k1 = s_fd[p < FD_PH ? p + 1 : FD_PH];
  float y = 0.0f;
  for (int m = 0; m < 2 * FD_H; m++)
    y += ring[(ti - FD_H + 1 + m) & (SRC_RING - 1)] * (k0[m] + pf * (k1[m] - k0[m]));
  return y;
}

/* the head-related filters' table directions around (az, el) (degrees: az + right, el + up) and their weights:
 * bilinear between the two rings around el (the poles single directions) and the two azimuths around az on each */
static int hrtf_weights(float az, float el, int idx[4], float w[4])
{
  const int R = NAX_HRTF_RINGS;
  el = el < -90.0f ? -90.0f : el > 90.0f ? 90.0f : el;
  az = fmodf(az, 360.0f);
  if (az < 0.0f)
    az += 360.0f;
  int k = -1; /* the ring at or below el (-1: the bottom pole) */
  while (k < R - 1 && el > k_hrtf_el[k + 1])
    k++;
  const float e0 = k < 0 ? -90.0f : k_hrtf_el[k], e1 = k + 1 < R ? k_hrtf_el[k + 1] : 90.0f;
  const float t = e1 > e0 ? (el - e0) / (e1 - e0) : 0.0f;
  int n = 0;
  for (int q = 0; q < 2; q++)
  {
    const int ring = k + q;
    const float wr = q ? t : 1.0f - t;
    if (wr <= 0.0f)
      continue;
    if (ring < 0)
      idx[n] = 0, w[n++] = wr;
    else if (ring >= R)
      idx[n] = NAX_HRTF_DIRS - 1, w[n++] = wr;
    else
    {
      const float a = az / (float)NAX_HRTF_AZ_STEP;
      const int i0 = (int)floorf(a) % NAX_HRTF_AZ;
      const float f = a - floorf(a);
      const int base = 1 + ring * NAX_HRTF_AZ;
      idx[n] = base + i0, w[n++] = wr * (1.0f - f);
      idx[n] = base + (i0 + 1) % NAX_HRTF_AZ, w[n++] = wr * f;
    }
  }
  return n;
}

/* the speakers' layout for `nch` channels (SDL's order; the LFE left out): their channels and azimuths (+ right) */
static int spk_layout(int nch, int ch[SPK_MAX], float az[SPK_MAX])
{
  static const int c4[] = {0, 1, 2, 3}, c6[] = {0, 1, 2, 4, 5}, c8[] = {0, 1, 2, 4, 5, 6, 7};
  static const float a4[] = {-45, 45, -135, 135}, a6[] = {-30, 30, 0, -110, 110}, a8[] = {-30, 30, 0, -145, 145, -100, 100};
  const int* c = nch == 4 ? c4 : nch == 6 ? c6 : c8;
  const float* a = nch == 4 ? a4 : nch == 6 ? a6 : a8;
  const int n = nch == 4 ? 4 : nch == 6 ? 5 : 7;
  for (int i = 0; i < n; i++)
    ch[i] = c[i], az[i] = a[i];
  return n;
}

/* vector base amplitude panning in two dimensions: the power-normalised gains (by channel) of the pair of speakers
 * around azimuth `a` (degrees, + right), added into g */
static void vbap_add(int n, const int ch[], const float az[], float a, float* g)
{
  const float rad = 3.14159265f / 180.0f;
  int i1 = -1, i2 = -1;
  float best = 1e9f;
  for (int i = 0; i < n; i++) /* (the pair: the nearest speaker clockwise from a and the nearest counter-clockwise) */
    for (int j = 0; j < n; j++)
    {
      if (i == j)
        continue;
      float lo = fmodf(a - az[i] + 720.0f, 360.0f), span = fmodf(az[j] - az[i] + 720.0f, 360.0f);
      if (span <= 0.0f || span >= 180.0f || lo > span)
        continue;
      if (span < best)
        best = span, i1 = i, i2 = j;
    }
  if (i1 < 0)
  { /* (no pair holds it: the nearest speaker alone) */
    float most = -2.0f;
    for (int i = 0; i < n; i++)
    {
      const float c = cosf((a - az[i]) * rad);
      if (c > most)
        most = c, i1 = i;
    }
    g[ch[i1]] += 1.0f;
    return;
  }
  const float sp = sinf(best * rad), lo = fmodf(a - az[i1] + 720.0f, 360.0f);
  float g1 = sinf((best - lo) * rad) / sp, g2 = sinf(lo * rad) / sp;
  const float norm = 1.0f / sqrtf(g1 * g1 + g2 * g2 + 1e-12f);
  g[ch[i1]] += g1 * norm, g[ch[i2]] += g2 * norm;
}

/* ============================================================================================== the renderer */
enum
{
  BUSES = 6, /* main L, R, aux A L, R, aux B L, R */
  GHOSTS = 32,
  SLOTS_V = NAX_RND_VOICES + GHOSTS,
  SPAN = 256, /* frames rendered at a time */
};
/* the bus's (volume, delta) pair in the PB (words 9..), and its mixerCtrl bit */
static const int k_pair_word[BUSES] = {9, 11, 13, 15, 17, 19};
static const uint16_t k_bus_bit[BUSES] = {0x0001, 0x0002, 0x0010, 0x0020, 0x0200, 0x0400};

typedef struct rvoice
{
  int on;
  int ghost;               /* a voice let go: it fades out and ends */
  uint16_t pb[NAX_PB_WORDS];
  ax_accel acc;
  float hist[HIST];
  int64_t n_dec;           /* the next input index to decode */
  int64_t end_at;          /* the input index its data ended at (-1 none) */
  float end_last;          /* the last decoded value: its own depop ramp from there */
  int64_t ramp_len;
  double t;                /* the input position of the next output sample */
  double step;             /* input samples per output sample (the console's pitch) */
  double nudge;            /* a stream's pull toward the game's place (x step) */
  float ve, ve_d;          /* the envelope (Q15 words as floats; delta per 32 kHz sample) */
  float vol[BUSES], vol_d[BUSES];
  float g[BUSES];          /* the gains now (slew-limited) */
  float vgain;             /* the record's voice gain, 0..1 */
  float fade, fade_d;      /* the crossfade's level and its step a sample (in or out) */
  double ramp_left;        /* output samples the deltas still run (the list's length; then they hold) */
  int stream;              /* a looped PCM16 voice: the game refills its buffer from the control's place */
  double lead_ms;          /* (a stream) our place ahead of the game's at the last record */
  double lead_avg;         /* ... filtered (STREAM_EMA) */
  double game_at;          /* (a stream) the game's place at the last record, input samples into its loop */
  /* the console's character (nax_rnd_set_conversion): the voice as the console makes it, its input linearly
   * interpolated onto the AI's 32 kHz timeline, then carried to the mix by the same sinc; kept going always (cheap),
   * so a change of character is a crossfade with nothing to catch up */
  int64_t n32;             /* the next 32 kHz sample to make */
  double p32;              /* the input position of that sample */
  double t32;              /* the 32 kHz position of the next output sample */
  int64_t g32off;          /* the renderer's 32 kHz timeline's index of this voice's 32 kHz sample 0 (its samples lie
                            * on that timeline: its aux sends go there) */
  /* surround: its source (-1 none) and how much of it goes there now (0..1, slew-limited as the levels: the rest is
   * its plain stereo); how far behind the listener it is (0 in front .. 1 straight behind; 0 placeless) */
  int placed;
  int src;
  float w;
  float behind;
  acou_voice av;           /* (acoustics) its send to the place's reflections, its blocking */
} rvoice;

/* a sound source (surround-2): its direction (unit vector: x right, y up, z ahead) and distance, the game's newest
 * and where it is now (gliding), its input this span and on the console's timeline, its filters or gains */
typedef struct rsrc
{
  uint16_t key;              /* 0: free */
  int fresh;                 /* its place taken at once (new, or back from silence): filters made, no crossfade */
  float tx, ty, tz, tdist;   /* the game's newest */
  float ux, uy, uz, dist;    /* now */
  float fx, fy, fz;          /* where its filters (gains) were made for */
  int quiet;                 /* frames since its input last had sound */
  float air, air_c;          /* the air's low-pass: its state, its coefficient now */
  int cur;                   /* the filters now: [cur]; before: [!cur] */
  float h[2][2][NAX_HRTF_TAPS]; /* [which][ear][tap] (headphones) */
  float d[2];                /* each ear's delay at the last sub-block's end, frames (headphones; it glides) */
  float g[2][SPK_MAX];       /* [which][channel] (speakers) */
  float mono[SRC_RING];      /* its input after the air (headphones: the delays read it) */
  int64_t mono_n;
  float ear[2][2 * NAX_HRTF_TAPS]; /* each ear's delayed input, twice over (p[j]: j frames ago) */
  int ear_at;
  float xb[SPAN];            /* its input this span (the mix's rate) */
  float x32[RING32];         /* ... on the console's 32 kHz timeline, carried once */
  int64_t x32_last;
} rsrc;

/* (crackle-1) what the renderer did lately (a ring), read when a discontinuity is traced; and the traced lines */
enum { CK_HAPS = 128, CK_LINES = 64, CK_LINE = 640 };
typedef struct ck_happening
{
  int64_t at;    /* the mix's frame */
  char kind;     /* S J G X A L H C (nax/render.h nax_rnd_set_trace) */
  uint8_t voice;
  float g;       /* (S J G A) the record's voice gain */
  uint32_t extra;
} ck_happening;
typedef struct ck_state
{
  float x1[2], x2[2], ms[2]; /* the last two samples a channel, the running mean square of d2 */
  int64_t cand_at[2];        /* a sample over the bound waiting for the 10 ms after it (-1 none) */
  float cand_d[2], cand_msb[2], cand_x[2];
  double acc[2];             /* ... the 10 ms after it: the sum of d2's square, and how many */
  int cnt[2];
  int64_t last;              /* the last frame over the bound */
  int trace;
  ck_happening hap[CK_HAPS];
  uint32_t hap_w;
  char lines[CK_LINES][CK_LINE];
  uint32_t tr_w, tr_r;       /* (the device's thread writes, the game's reads) */
  uint64_t tr_lost;
} ck_state;

enum { CONV_FIFO = 32, CONV_RING = 4 * CONV_FIFO }; /* mix-rate frames rendered at a time for the output's conversion
                                                     * (its ring: the converters of a channel pair each read it) */
struct nax_rnd
{
  double rate;             /* the mix's rate: NAX_RND_MIX_RATE always */
  double out_rate;         /* the output's (the device's): one conversion from the mix's when it differs */
  const nax_resample_table* conv_tab;
  nax_resampler conv[4];   /* one a channel pair (they take the same frames: one table, in step) */
  float conv_fifo[8 * CONV_RING];
  int64_t conv_w, conv_rd[4];
  int conv_k;
  double conv_now_ms;
  float comp_db, comp_slope; /* the console's compressor (command 18): its gain in dB and its motion a sample */
  float conv_m, conv_to;   /* the voices' character: 0 the clean sinc, 1 the console's (crossfaded over 10 ms) */
  float conv_d;            /* (its step a mix sample) */
  int conv_want;           /* (any thread: nax_rnd_set_conversion) 1 the console's character */
  int comp_attack;
  double list_frames;      /* one AI list at the output rate */
  double k_ai;             /* 32 kHz samples (the AI's) per output sample */
  float slew;              /* the largest change of a gain in one output sample */
  nax_rnd_link* link;
  nax_mixer ctx;           /* the exact mixer's accelerator reads through ctx.cfg.aram */
  uint8_t* aram;           /* the view (the link's copy, or the caller's offline) */
  int aram_held;           /* the link's copy index held, -1 */
  struct { uint32_t a, n; } wr[64]; /* ARAM writes before the record being applied (stream_writes_check) */
  int wr_n;
  struct { uint32_t dst, len, off; } pend[PEND_N]; /* writes into a stream's ring held back (stream_hold) */
  int pend_n;
  uint32_t pend_used;
  uint8_t pend_bytes[PEND_BYTES];
  rvoice v[SLOTS_V];       /* 0..63 the game's voices, then ghosts */
  rfx fx[2];
  acou_state* acou;        /* (acoustics) the baked acoustics (render_acou.c) */
  /* the aux returns two lists late, as on the console: the game's callback works on a list's send while the DSP runs
   * the next, and its return is mixed in the list after that (the fx check's alignment: the game's delay effect
   * against ours -18 dB at two lists, +3 dB at none or one; stage11's drive). 2 x 160 samples at 32028.47 Hz = 9.99
   * ms, AUX_LATE frames at the mix's 48 kHz */
  float aux_late[2][2][AUX_RING];
  int aux_at;
  /* (the console's character) the 32 kHz timeline: its position at the next output sample, the aux sends (A L, R, B L,
   * R) by its index, the effects there and their summed return (L, R) by the index it is heard at */
  double t32g;
  int64_t fx32_done;       /* the next 32 kHz index the effects take */
  float aux32[4][RING32];
  float main32[2][RING32]; /* the main bus L, R on the 32 kHz timeline: the voices' sends, the effects' returns */
  int64_t main32_clear;    /* (its slots below this are cleared, free for the next lap) */
  rfx fx32[2];
  float bus[BUSES][SPAN];
  /* surround: what the main pair gives up to the sources (L, R), at the mix's rate and (the console's character) on the
   * 32 kHz timeline */
  int nch;                 /* the output's channels (2, 4, 6, 8) */
  int sur_want;            /* (any thread) NAX_SUR_* */
  int sur;                 /* the device thread's: the way in use (checked against the channels) */
  float xb[2][SPAN];
  float x32[2][RING32];
  int64_t x32_last;        /* (the last 32 kHz index a placed part went to: the carry runs up to its reach) */
  int64_t x32_clear;
  int x_used;              /* this span: a placed part went off the main pair */
  int sur_flags;           /* (the device thread's) NAX_SUR_NO_AIR */
  rsrc src[SRC_N];         /* the sound sources */
  rsrc refl[ACOU_SLOTS];   /* (acoustics) the place's early reflections, each a source of its own */
  float gs[SPAN];          /* (this span) the compressor's and the level's gain by frame: the sources take it too */
  float head_g;            /* (fidelity-1) the output's headroom gain now (1: none; HEAD_DB) */
  int head_off;            /* ... (tests: --sound-headroom-off) none: the levels before fidelity-1 */
  int head_set;            /* ... set at the first span (no glide from silence) */
  /* (fidelity-1) the headroom: this span's largest sample by frame at the mix's stages (nax/render.h NAX_RND_HEAD_*),
   * the conversion's frames counted, and the moment open (--sound-headroom-trace) */
  float hr_a[NAX_RND_HEAD_CONV][SPAN];
  int64_t hr_conv_at;
  struct
  {
    int trace, open, voices, sources;
    int64_t at, last;
    float peak[NAX_RND_HEAD_CONV], comp_db;
    uint64_t over[NAX_RND_HEAD_CONV];
  } hr;
  int sur_place;           /* the way the voices are placed for (NAX_SUR_*); `sur` (the output's) follows it, but
                            * stays on after a change to off until the placed parts have come back (2 ms) and the
                            * sources have run out: no step in the sound */
  float level, level_to;   /* the output's level (heard / not heard / the caller's) */
  float caller_level;
  int unheard;             /* the last record applied was not heard: back to heard re-anchors every voice */
  int stalled;             /* no record for long: faded out, re-anchored when they come again */
  /* the timeline */
  int64_t pos;             /* output frames rendered so far */
  uint64_t burst;          /* the burst (field) the last applied record belongs to */
  double burst_anchor;     /* where its first list was applied (frames) */
  int burst_index;
  double last_apply;       /* where the last record was applied */
  double last_apply_ms;
  int have_burst;
  int click_left;          /* frames of the click still to add */
  int click_frames;
  nax_rnd_counts c;
  ck_state ck;             /* (crackle-1) the output's discontinuities */
  char said[160];
  int said_new;
  int fx_said[8];
};

void nax_rnd_set_conversion(nax_rnd* r, int console, int at_once)
{
  ST(&r->conv_want, console ? 1 : 0);
  if (at_once) /* (before the first pull only: the device's thread owns the crossfade) */
    r->conv_m = r->conv_to = console ? 1.0f : 0.0f;
}
int nax_rnd_conversion(const nax_rnd* r) { return LD(&r->conv_want); }
double nax_rnd_list_frames(const nax_rnd* r) { return r->out_rate * (double)NAX_FRAME_SAMPLES / NAX_AI_RATE; }

static float acou_carry(const float* ring, int size, int64_t i, double f); /* (the acoustics' record level: below) */
nax_rnd* nax_rnd_create(double out_rate, nax_rnd_link* link)
{
  kernel_init();
  fd_init();
  nax_rnd* r = (nax_rnd*)calloc(1, sizeof *r);
  if (!r)
    return NULL;
  const double rate = NAX_RND_MIX_RATE;
  r->rate = rate;
  r->out_rate = out_rate;
  if (fabs(out_rate - rate) > 0.5)
  {
    r->conv_tab = nax_resample_table_get(rate, out_rate);
    if (!r->conv_tab)
    {
      free(r);
      return NULL;
    }
    for (int k = 0; k < 4; k++)
      nax_resampler_reset(&r->conv[k], r->conv_tab);
  }
  r->list_frames = rate * (double)NAX_FRAME_SAMPLES / NAX_AI_RATE;
  r->k_ai = NAX_AI_RATE / rate;
  r->conv_d = (float)(1.0 / (0.010 * rate)); /* (a change of character crossfaded over 10 ms) */
  r->slew = (float)(1.0 / (0.002 * rate)); /* full scale in 2 ms at most */
  r->link = link;
  r->aram_held = -1;
  r->ctx.cfg.aram_size = NAX_RND_ARAM;
  r->level = 0.0f, r->level_to = 1.0f, r->caller_level = 1.0f;
  r->click_frames = (int)(rate / 1000.0);
  r->nch = 2;
  r->ck.last = INT64_MIN / 4;
  r->ck.cand_at[0] = r->ck.cand_at[1] = -1;
  for (int st = 0; st < NAX_RND_HEAD_STAGES; st++)
    r->c.head[st].last = INT64_MIN / 4;
  { /* (bake-1) the acoustics' record level reads through the renderer's own carry bank and fractional delay */
    const acou_kit kit = {acou_carry, CTAPS / 2, &s_fd[0][0], 2 * FD_H, FD_PH};
    r->acou = acou_create(rate, &kit);
  }
  for (int q = 0; q < ACOU_SLOTS; q++) /* (acoustics: silent, placed at once when they sound) */
    r->refl[q].fresh = 1, r->refl[q].quiet = SRC_TAIL + 1;
  return r;
}

void nax_rnd_set_channels(nax_rnd* r, int channels)
{
  r->nch = channels == 4 || channels == 6 || channels == 8 ? channels : 2;
  for (int i = 0; i < SRC_N; i++)
    r->src[i].fresh = 1; /* (their gains made again for the layout) */
}
int nax_rnd_channels(const nax_rnd* r) { return r->nch; }
void nax_rnd_set_surround(nax_rnd* r, int mode) { ST(&r->sur_want, mode); }
int nax_rnd_surround(const nax_rnd* r) { return LD(&r->sur_want); }
void nax_rnd_placed_now(const nax_rnd* r, int* placed, float* most_behind)
{
  int n = 0;
  float most = 0.0f;
  for (int i = 0; i < SLOTS_V; i++)
    if (r->v[i].on && r->v[i].placed)
      n++, most = r->v[i].behind > most ? r->v[i].behind : most;
  *placed = n, *most_behind = most;
}
int nax_rnd_sources_now(const nax_rnd* r)
{
  int n = 0;
  for (int i = 0; i < SRC_N; i++)
    n += r->src[i].key != 0;
  return n;
}

void nax_rnd_destroy(nax_rnd* r)
{
  if (!r)
    return;
  rfx_free(&r->fx[0]);
  rfx_free(&r->fx[1]);
  rfx_free(&r->fx32[0]);
  rfx_free(&r->fx32[1]);
  acou_destroy(r->acou);
  free(r);
}

nax_rnd_counts nax_rnd_counts_now(const nax_rnd* r) { return r->c; }
double nax_rnd_stream_lead_ms(const nax_rnd* r)
{
  for (int i = 0; i < SLOTS_V; i++)
    if (r->v[i].on && r->v[i].stream)
      return r->v[i].lead_ms;
  return NAN;
}
void nax_rnd_set_level(nax_rnd* r, float level) { r->caller_level = level < 0 ? 0 : level > 1 ? 1 : level; }
const char* nax_rnd_said(nax_rnd* r)
{
  if (!LD(&r->said_new))
    return NULL;
  ST(&r->said_new, 0);
  return r->said;
}
static void say(nax_rnd* r, const char* line)
{
  if (LD(&r->said_new))
    return;
  snprintf(r->said, sizeof r->said, "%s", line);
  ST(&r->said_new, 1);
}

static inline int mask_has(const uint32_t m[4], int w) { return (int)(m[w >> 5] >> (w & 31) & 1u); }

/* ---- one voice ---- */
static void voice_levels_from(rvoice* v, const uint16_t* pb, float vgain)
{
  v->ve = (float)pb[NAX_PB_VE];
  v->ve_d = (float)(int16_t)pb[NAX_PB_VE + 1];
  for (int b = 0; b < BUSES; b++)
  {
    v->vol[b] = (float)pb[k_pair_word[b]];
    v->vol_d[b] = (float)(int16_t)pb[k_pair_word[b] + 1];
  }
  v->vgain = vgain;
}

static float bus_target(const rvoice* v, int b)
{
  if (!(v->pb[NAX_PB_MIXER_CONTROL] & k_bus_bit[b]))
    return 0.0f;
  const float ve = v->ve < 0 ? 0 : v->ve > 65535.0f ? 65535.0f : v->ve;
  const float vol = v->vol[b] < 0 ? 0 : v->vol[b] > 65535.0f ? 65535.0f : v->vol[b];
  return ve * (1.0f / 32768.0f) * vol * (1.0f / 32768.0f) * v->vgain;
}

static double voice_step(const nax_rnd* r, const uint16_t* pb);
/* (re)start voice `v` at the PB's place: `fade_in` 0 (the game started it: its own attack) or the crossfade's frames */
static void voice_start(nax_rnd* r, rvoice* v, const uint16_t* pb, float vgain, int fade_in)
{
  memset(v, 0, sizeof *v);
  v->src = -1;
  memcpy(v->pb, pb, NAX_RND_PB_WORDS * 2);
  ax_accel_load(&v->acc, v->pb);
  v->on = 1;
  v->end_at = -1;
  v->t = (double)pb[NAX_PB_SRC + 2] / 65536.0; /* (the fraction) */
  voice_levels_from(v, pb, vgain);
  v->stream = pb[NAX_PB_FORMAT] == 0x0A && pb[NAX_PB_LOOPING] == 1;
  for (int b = 0; b < BUSES; b++)
    v->g[b] = bus_target(v, b);
  v->fade = fade_in ? 0.0f : 1.0f;
  v->fade_d = fade_in ? 1.0f / (float)fade_in : 0.0f;
  v->ramp_left = r->list_frames;
  v->nudge = 1.0;
  v->lead_avg = 0; /* (a stream starts at the game's place: trimmed to the target from there) */
  v->p32 = v->t;   /* (the 32 kHz samples start at the same input place, on the voice's own grid as the console's
                    * DSP starts a voice at its PB's fraction: the same delay either way) */
  v->g32off = llround(r->t32g); /* (its sample j is the renderer's 32 kHz timeline's t32g + j: its aux sends go to the
                                 * nearest index, at most half a 32 kHz sample, 16 us, off; the voice's own sound is not) */
  v->game_at = (double)(((uint32_t)pb[NAX_PB_CUR_HI] << 16 | pb[NAX_PB_CUR_HI + 1]) - v->acc.start) +
               (double)pb[NAX_PB_SRC + 2] / 65536.0;
}

/* the source with `key`, or a free one taken for it (-1: none free) */
static int src_take(nax_rnd* r, uint16_t key)
{
  int free_i = -1;
  for (int i = 0; i < SRC_N; i++)
  {
    if (r->src[i].key == key)
      return i;
    if (!r->src[i].key && free_i < 0)
      free_i = i;
  }
  if (free_i < 0)
    return -1;
  rsrc* q = &r->src[free_i];
  memset(q, 0, sizeof *q);
  q->key = key;
  q->fresh = 1;
  q->quiet = SRC_TAIL + 1;
  q->x32_last = INT64_MIN / 4;
  r->c.sources_opened++;
  return free_i;
}

/* the record's direction for voice `v`: its source, and the source's newest direction and distance; `at_once` (a
 * start or a join) */
static void voice_place(nax_rnd* r, rvoice* v, const nax_rnd_voice_in* in, int at_once)
{
  v->placed = in->placed != 0;
  float b = 0.0f;
  if (in->placed)
  {
    const int a = in->az < 0 ? -(int)in->az : (int)in->az;
    b = (float)(a - 16384) / 16384.0f;
    b = b < 0.0f ? 0.0f : b > 1.0f ? 1.0f : b;
  }
  v->behind = b;
  if (r->acou)
    acou_voice_place(r->acou, &v->av, in); /* (acoustics) */
  if (at_once && in->placed)
    r->c.placed_starts++;
  /* (a placed voice without a key is a source of its own) */
  const uint16_t key = !in->placed ? 0 : in->src ? in->src : (uint16_t)(0xFF00u + (unsigned)(v - r->v) % 0xFFu);
  if (!key)
  {
    v->src = -1;
    return;
  }
  if (v->src < 0 || r->src[v->src].key != key)
  {
    const int was = v->src;
    v->src = src_take(r, key);
    if (v->src < 0 && (at_once || was >= 0))
      r->c.sources_full++;
  }
  if (v->src < 0)
    return;
  const int way = LD(&r->sur_want) & NAX_SUR_WAY; /* (the way wanted now: before the first span too) */
  if (at_once && ((way == NAX_SUR_HEADPHONES && r->nch == 2) || (way == NAX_SUR_SPEAKERS && r->nch > 2)))
    v->w = 1.0f; /* (a start or a join is its own onset: at its place at once, as the levels; only a change of way slews) */
  rsrc* q = &r->src[v->src];
  const float k = 6.28318531f / 65536.0f, az = (float)in->az * k, el = (float)in->el * k;
  q->tx = sinf(az) * cosf(el), q->ty = sinf(el), q->tz = cosf(az) * cosf(el);
  q->tdist = in->dist;
  if (q->fresh)
    q->ux = q->tx, q->uy = q->ty, q->uz = q->tz, q->dist = q->tdist;
}

/* a voice let go: its sound goes on in a ghost slot and fades out over `frames` */
static void voice_release(nax_rnd* r, rvoice* v, int frames)
{
  if (!v->on)
    return;
  rvoice* g = NULL;
  for (int i = NAX_RND_VOICES; i < SLOTS_V; i++)
    if (!r->v[i].on)
    {
      g = &r->v[i];
      break;
    }
  if (!g)
  { /* (none free: the quietest ghost gives way) */
    float least = 2.0f;
    for (int i = NAX_RND_VOICES; i < SLOTS_V; i++)
      if (r->v[i].fade < least)
        least = r->v[i].fade, g = &r->v[i];
    r->c.ghosts_stolen++;
  }
  *g = *v;
  g->ghost = 1;
  const float d = 1.0f / (float)(frames > 0 ? frames : 1);
  g->fade_d = -(g->fade > 0 ? g->fade * d : d);
  v->on = 0;
}

/* the next decoded input sample of a voice (the accelerator's; after a one-shot's end its last value ramps to 0) */
static float voice_decode(nax_rnd* r, rvoice* v)
{
  float s;
  if (v->end_at >= 0)
  {
    const int64_t k = v->n_dec - v->end_at;
    s = k < v->ramp_len ? v->end_last * (1.0f - (float)k / (float)v->ramp_len) : 0.0f;
  }
  else
  {
    s = (float)ax_accel_read(&r->ctx, &v->acc, v->pb) * (1.0f / 32768.0f);
    if (v->pb[NAX_PB_RUNNING] != 1)
    { /* the data ended (a one-shot): from the next sample its depop ramp, 2 ms of its input */
      v->end_at = v->n_dec + 1;
      v->end_last = s;
      const double in_rate = v->step * r->rate;
      v->ramp_len = (int64_t)(0.002 * in_rate) + 1;
    }
  }
  v->hist[v->n_dec & (HIST - 1)] = s;
  v->n_dec++;
  return s;
}

/* the polyphase bank's sinc (a step <= 1) over a ring of `size` (a power of two) at index i plus fraction f: two dot
 * products of TAPS, linear between phases */
static inline __attribute__((always_inline)) float dot_bank(const float* ring, int size, int64_t i, double f,
                                                            const float* bank, const float* bank_d, const int taps)
{
  const double ph = f * LP;
  const int p = (int)ph;
  const float pf = (float)(ph - p);
  const float* b0 = bank + (size_t)p * taps;
  const float* bd = bank_d + (size_t)(p < LP ? p : LP - 1) * taps;
  /* (eight partial sums, so the compiler can use the vector unit without reordering a single sum; the taps' input
   * copied out of the ring first) */
  const int64_t base = i - taps / 2 + 1;
  float xs[TAPS > CTAPS ? TAPS : CTAPS];
  const int64_t b = base & (size - 1);
  if (b + taps <= size)
    memcpy(xs, &ring[b], sizeof(float) * (size_t)taps);
  else
    for (int j = 0; j < taps; j++)
      xs[j] = ring[(base + j) & (size - 1)];
  float s0[8] = {0}, s1[8] = {0};
  for (int j = 0; j < taps - taps % 8; j += 8)
    for (int q = 0; q < 8; q++)
      s0[q] += xs[j + q] * b0[j + q], s1[q] += xs[j + q] * bd[j + q];
  for (int j = taps - taps % 8; j < taps; j++)
    s0[j % 8] += xs[j] * b0[j], s1[j % 8] += xs[j] * bd[j];
  const float a0 = ((s0[0] + s0[4]) + (s0[1] + s0[5])) + ((s0[2] + s0[6]) + (s0[3] + s0[7]));
  const float a1 = ((s1[0] + s1[4]) + (s1[1] + s1[5])) + ((s1[2] + s1[6]) + (s1[3] + s1[7]));
  return a0 + pf * a1;
}
static float bank_dot(const float* ring, int size, int64_t i, double f)
{
  return dot_bank(ring, size, i, f, &s_bank[0][0], &s_bank_d[0][0], TAPS);
}
/* (bake-1) the carry's bank over a 32 kHz ring: the acoustics' send at the record's level (render_acou.h acou_kit) */
static float acou_carry(const float* ring, int size, int64_t i, double f)
{
  return dot_bank(ring, size, i, f, &s_cbank[0][0], &s_cbank_d[0][0], CTAPS);
}

/* (the console's character) the voice's 32 kHz samples made up to index `need`: each the linear interpolation of its
 * input at its place, x[i] + f (x[i+1] - x[i]), the place moving on by the voice's ratio (input samples per 32 kHz
 * sample, the PB's, with a stream's nudge) */
static void c32_make(nax_rnd* r, rvoice* v, int64_t need, double ratio)
{
  while (v->n32 <= need)
  {
    const int64_t i = (int64_t)floor(v->p32);
    const float f = (float)(v->p32 - (double)i);
    while (v->n_dec <= i + 1)
      voice_decode(r, v);
    const float x0 = v->hist[i & (HIST - 1)], x1 = v->hist[(i + 1) & (HIST - 1)];
    const float y = x0 + f * (x1 - x0);
    /* (into the buses on the 32 kHz timeline, at the voice's levels now: the sample is made at most CTAPS / 2 + 1
     * samples, 1.3 ms, before its time) */
    const int64_t g = v->g32off + v->n32;
    const float x = acou_occlude(&v->av, y) * v->fade;
    if (v->av.w != 0.0f && r->acou) /* (acoustics: the placed voice's send, at its main-bus level: as built the mean of
                                     * its two main gains, at the record's level their power, as its source takes it) */
      acou_send32(r->acou, g, x * v->av.w * (acou_level(r->acou) ? sqrtf(v->g[0] * v->g[0] + v->g[1] * v->g[1])
                                                                  : 0.5f * (v->g[0] + v->g[1])));
    if (x != 0.0f && g >= r->main32_clear && g < r->fx32_done + RING32 - AUX_LATE32)
    {
      const int at = (int)(g & (RING32 - 1));
      r->main32[0][at] += x * v->g[0], r->main32[1][at] += x * v->g[1];
      if (v->w != 0.0f && v->src >= 0)
      { /* (surround: the voice's stereo off the main pair, its power to its source, on their own rings) */
        rsrc* q = &r->src[v->src];
        r->x32[0][at] += x * v->g[0] * v->w, r->x32[1][at] += x * v->g[1] * v->w;
        q->x32[at] += x * sqrtf(v->g[0] * v->g[0] + v->g[1] * v->g[1]) * v->w;
        if (g > q->x32_last)
          q->x32_last = g;
        if (g > r->x32_last)
          r->x32_last = g;
      }
      if (g >= r->fx32_done) /* (the effects have not taken that index yet) */
        for (int b = 0; b < 4; b++)
          if (v->g[2 + b] != 0.0f)
            r->aux32[b][at] += x * v->g[2 + b];
    }
    v->n32++;
    v->p32 += ratio;
  }
}
/* the voice's 32 kHz samples made as far as the carry of the next output sample reaches, then its place moves on
 * (step32: 32 kHz samples per output sample) */
static void c32_skip(nax_rnd* r, rvoice* v, double ratio, double step32)
{
  c32_make(r, v, (int64_t)floor(v->t32) + CTAPS / 2, ratio);
  v->t32 += step32;
}

/* one output sample of the pitch conversion at the voice's place, then the place moves on */
static float voice_sample(nax_rnd* r, rvoice* v, double step)
{
  const double t = v->t;
  const int64_t i = (int64_t)floor(t);
  const double f = t - (double)i;
  float y = 0.0f;
  if (step <= 1.0)
  {
    while (v->n_dec <= i + TAPS / 2)
      voice_decode(r, v);
    y = bank_dot(v->hist, HIST, i, f);
  }
  else
  {
    const double fc = ROLLOFF / step;
    const int half = (int)ceil(ZC / fc);
    while (v->n_dec <= i + half)
      voice_decode(r, v);
    double acc = 0.0;
    for (int64_t n = i - half + 1; n <= i + half; n++)
    {
      const double x = fabs(t - (double)n) * fc * LP;
      const int xi = (int)x;
      if (xi >= ZC * LP)
        continue;
      const float xf = (float)(x - xi);
      const float h = s_kz[xi] + xf * (s_kz[xi + 1] - s_kz[xi]);
      acc += (double)(v->hist[n & (HIST - 1)] * h);
    }
    y = (float)(acc * fc);
  }
  v->t = t + step;
  return y;
}

/* a running voice's input samples per output sample: the PB's ratio (16.16) at the AI's rate over the output's */
static double voice_step(const nax_rnd* r, const uint16_t* pb)
{
  const double ratio = (double)((uint32_t)pb[NAX_PB_SRC] << 16 | pb[NAX_PB_SRC + 1]) / 65536.0;
  const double s = ratio * r->k_ai;
  return s > MAX_STEP ? MAX_STEP : s;
}

/* a looped PCM16 voice's place (its address and fraction) at its play position, as a sample count in its loop */
static double stream_place(const rvoice* v)
{
  const double start = (double)v->acc.start, end = (double)v->acc.end, len = end - start + 1.0;
  if (len <= 0)
    return 0;
  const double ahead = (double)v->n_dec - v->t; /* decoded beyond the play position */
  double a = (double)v->acc.cur - ahead - start;
  a = fmod(a, len);
  return a < 0 ? a + len : a;
}

/* a voice nothing of which is heard over this span: every bus's level and target 0 and no ramp under way that would
 * open one; its place moves on and its input is decoded (the ADPCM state, its end), the conversion is not done */
static int voice_silent(const rvoice* v)
{
  for (int b = 0; b < BUSES; b++)
    if (v->g[b] != 0.0f || bus_target(v, b) != 0.0f)
      return 0;
  if (v->ramp_left > 0)
  {
    if (v->ve_d != 0.0f)
      return 0;
    for (int b = 0; b < BUSES; b++)
      if (v->vol_d[b] != 0.0f)
        return 0;
  }
  return 1;
}

static void voice_render(nax_rnd* r, rvoice* v, int n, float* bus[BUSES])
{
  const double step = voice_step(r, v->pb) * v->nudge;
  /* (the 32 kHz timeline's: a stream's nudge moves its input place, the timeline keeps the renderer's) */
  const double ratio = voice_step(r, v->pb) / r->k_ai * v->nudge, step32 = r->k_ai;
  const float k = (float)r->k_ai;
  const float m0 = r->conv_m, md = r->conv_to > r->conv_m ? r->conv_d : r->conv_to < r->conv_m ? -r->conv_d : 0.0f;
  if (voice_silent(v))
  {
    r->c.silent_spans++;
    for (int s = 0; s < n; s++)
    {
      const double t = v->t;
      const int64_t i = (int64_t)floor(t);
      const int64_t need = step <= 1.0 ? i + TAPS / 2 : i + (int64_t)ceil(ZC / (ROLLOFF / step));
      while (v->n_dec <= need)
        voice_decode(r, v);
      v->t = t + step;
      c32_skip(r, v, ratio, step32);
    }
    if (v->ramp_left > 0)
      v->ramp_left = v->ramp_left > n ? v->ramp_left - n : 0;
    if (v->fade_d != 0.0f)
    {
      v->fade += v->fade_d * (float)n;
      if (v->fade >= 1.0f)
        v->fade = 1.0f, v->fade_d = 0.0f;
      else if (v->fade <= 0.0f)
        v->fade = 0.0f, v->on = 0;
    }
    if (v->end_at >= 0 && (double)(v->end_at + v->ramp_len + (int64_t)(ZC * MAX_STEP / ROLLOFF) + 2) < v->t)
      v->on = 0;
    return;
  }
  float to[BUSES];
  /* (surround: the share that goes to its source moves to 1 while a source way is chosen and it has a source, else to
   * 0) */
  rsrc* q = v->src >= 0 ? &r->src[v->src] : NULL;
  const float wt = q && (r->sur_place == NAX_SUR_HEADPHONES || r->sur_place == NAX_SUR_SPEAKERS) ? 1.0f : 0.0f;
  const int sw = wt != 0.0f || v->w != 0.0f;
  int moving = v->ve_d != 0.0f; /* (the game's ramps: with none, or none left, the targets hold over the span) */
  for (int b = 0; b < BUSES; b++)
    moving |= v->vol_d[b] != 0.0f;
  int fixed = v->ramp_left <= 0 || !moving;
  if (fixed)
    for (int b = 0; b < BUSES; b++)
      to[b] = bus_target(v, b);
  for (int s = 0; s < n; s++)
  {
    /* the character: the clean sinc (m 0), the console's (m 1), both through a change's crossfade */
    float m = m0 + md * (float)(s + 1);
    m = m < 0.0f ? 0.0f : m > 1.0f ? 1.0f : m;
    /* (the console's: the voice's 32 kHz samples into the 32 kHz buses as they are made, the mix carried once
     * (render_span); the clean: the sinc at the mix's rate into its buses; a change crossfades the two mixes) */
    float y = 0.0f;
    const int clean = m < 1.0f;
    if (clean)
      y = voice_sample(r, v, step);
    else
    {
      const double t = v->t;
      const int64_t i = (int64_t)floor(t);
      const int64_t need = step <= 1.0 ? i + TAPS / 2 : i + (int64_t)ceil(ZC / (ROLLOFF / step));
      while (v->n_dec <= need)
        voice_decode(r, v);
      v->t = t + step;
    }
    c32_skip(r, v, ratio, step32);
    const float x = acou_occlude48(&v->av, y) * v->fade; /* (acoustics: blocked; clear: y as it is) */
    if (v->fade_d != 0.0f)
    {
      v->fade += v->fade_d;
      if (v->fade >= 1.0f)
        v->fade = 1.0f, v->fade_d = 0.0f;
      else if (v->fade <= 0.0f)
      {
        v->fade = 0.0f, v->on = 0;
        break;
      }
    }
    for (int b = 0; b < BUSES; b++)
    {
      const float tb = fixed ? to[b] : bus_target(v, b);
      float g = v->g[b];
      if (tb != g)
        g = tb > g ? (tb - g > r->slew ? g + r->slew : tb) : (g - tb > r->slew ? g - r->slew : tb);
      v->g[b] = g;
      if (g != 0.0f && clean)
        bus[b][s] += x * g;
    }
    if (sw)
    {
      v->w = wt > v->w ? (wt - v->w > r->slew ? v->w + r->slew : wt) : (v->w - wt > r->slew ? v->w - r->slew : wt);
      if (v->w != 0.0f && q)
      {
        r->x_used = 1;
        if (clean)
        {
          r->xb[0][s] += x * v->g[0] * v->w, r->xb[1][s] += x * v->g[1] * v->w;
          q->xb[s] += x * sqrtf(v->g[0] * v->g[0] + v->g[1] * v->g[1]) * v->w;
        }
      }
    }
    if (v->ramp_left > 0)
    { /* the game's ramps per 32 kHz sample, while the list lasts (then they hold: a hitch keeps the last levels) */
      v->ramp_left -= 1.0;
      v->ve += v->ve_d * k;
      for (int b = 0; b < BUSES; b++)
        v->vol[b] += v->vol_d[b] * k;
      if (v->ramp_left <= 0 && !fixed)
        for (int b = 0; b < BUSES; b++)
          to[b] = bus_target(v, b);
      fixed = v->ramp_left <= 0 || !moving;
    }
  }
  if (v->end_at >= 0 && (double)(v->end_at + v->ramp_len + (int64_t)(ZC * MAX_STEP / ROLLOFF) + 2) < v->t)
    v->on = 0; /* (played out: its depop ramp and the kernel's tail are through) */
}

/* ---- crackle-1: discontinuities at the renderer's output, counted (always) and traced (nax_rnd_set_trace) ----
 * Per output channel of the pair heard (the front pair, the ears) the second difference d2[n] = x[n] - 2x[n-1] + x[n-2]
 * of the mix (48 kHz, after the limiter): a sample whose |d2| passes NAX_RND_NAX_RND_CK_RATIO times the RMS of d2 over the 10 ms before
 * it (a running mean of its square) and NAX_RND_CK_FLOOR of full scale is a discontinuity; those closer than 5 ms are one. A
 * sound's own sharp attack out of silence counts too: the number is what the output did, not only the renderer's
 * faults. Cheap: a few operations a sample. */
static void ck_hap(nax_rnd* r, char kind, int voice, float g, uint32_t extra)
{
  ck_happening* h = &r->ck.hap[r->ck.hap_w++ & (CK_HAPS - 1)];
  h->at = r->pos, h->kind = kind, h->voice = (uint8_t)voice, h->g = g, h->extra = extra;
}
static void ck_trace(nax_rnd* r, int64_t at, int c, float d, float rms, float x)
{
  const uint32_t w = r->ck.tr_w, rd = LD(&r->ck.tr_r);
  if (w - rd >= CK_LINES)
  {
    r->ck.tr_lost++;
    return;
  }
  char* b = r->ck.lines[w & (CK_LINES - 1)];
  int n = snprintf(b, CK_LINE, "mix frame %lld (%.4f s) ch %d: |d2| %.4f (%.1f x the 10 ms before), the sample %+.4f; "
                   "level %.2f, compressor %.1f dB, limiter %llu; the 10 ms before:", (long long)at, (double)at / r->rate,
                   c, (double)d, rms > 0 ? (double)(d / rms) : 999.0, (double)x, (double)r->level, (double)r->comp_db,
                   (unsigned long long)r->c.limiter_samples);
  const int64_t from = at - (int64_t)(0.010 * r->rate);
  for (uint32_t k = 0; k < CK_HAPS && n < CK_LINE - 40; k++)
  {
    const ck_happening* h = &r->ck.hap[(r->ck.hap_w - CK_HAPS + k) & (CK_HAPS - 1)];
    if (!h->kind || h->at < from || h->at > at)
      continue;
    n += snprintf(b + n, (size_t)(CK_LINE - n), " %c%d@%.1f", h->kind, h->voice, (double)(h->at - at) * 1000.0 / r->rate);
    if (h->kind == 'S' || h->kind == 'J' || h->kind == 'G' || h->kind == 'A')
      n += snprintf(b + n, (size_t)(CK_LINE - n), "(g%.2f%s)", (double)h->g, h->extra ? " stream" : "");
  }
  ST(&r->ck.tr_w, w + 1);
}
static void ck_run(nax_rnd* r, const float* lr, int n)
{
  const float a = (float)(1.0 / (0.010 * r->rate)), gap = (float)(0.005 * r->rate);
  const int64_t win = (int64_t)(0.010 * r->rate), hole = (int64_t)(0.0005 * r->rate) + 1;
  const float rr = NAX_RND_CK_RATIO * NAX_RND_CK_RATIO;
  for (int s = 0; s < n; s++)
  {
    const float* o = lr + (size_t)s * (size_t)r->nch;
    const int64_t at = r->pos + s;
    for (int c = 0; c < 2; c++)
    {
      const float x = o[c], d = x - 2.0f * r->ck.x1[c] + r->ck.x2[c];
      r->ck.x2[c] = r->ck.x1[c], r->ck.x1[c] = x;
      const float ms = r->ck.ms[c], dd = d * d;
      if (r->ck.cand_at[c] >= 0)
      { /* a sample over the bound waits for the 10 ms after it: a click stands out of both sides (a sharp sound that
         * goes on, a drum's hit, does not) */
        const int64_t k = at - r->ck.cand_at[c];
        if (k > hole)
          r->ck.acc[c] += dd, r->ck.cnt[c]++;
        if (k >= win)
        {
          const float cd = r->ck.cand_d[c], ref = 0.5f * (r->ck.cand_msb[c] + (float)(r->ck.acc[c] / (r->ck.cnt[c] ? r->ck.cnt[c] : 1)));
          const int64_t ca = r->ck.cand_at[c];
          r->ck.cand_at[c] = -1;
          if (cd * cd > rr * ref)
          {
            if ((float)(ca - r->ck.last) > gap)
            {
              r->c.crackles++;
              if (r->ck.trace)
                ck_trace(r, ca, c, cd, sqrtf(ref), r->ck.cand_x[c]);
            }
            if (cd > r->c.crackle_most)
              r->c.crackle_most = cd, r->c.crackle_most_frame = (uint64_t)ca;
            r->ck.last = ca;
          }
        }
      }
      else if (dd > NAX_RND_CK_FLOOR * NAX_RND_CK_FLOOR && dd > rr * ms)
        r->ck.cand_at[c] = at, r->ck.cand_d[c] = fabsf(d), r->ck.cand_msb[c] = ms, r->ck.cand_x[c] = x,
        r->ck.acc[c] = 0.0, r->ck.cnt[c] = 0;
      const float m = ms + (dd - ms) * a;
      r->ck.ms[c] = m < 1e-20f ? 0.0f : m; /* (no denormal numbers in silence) */
    }
  }
}

/* ---- fidelity-1: the mix's headroom by stage (nax/render.h NAX_RND_HEAD_*), counted always, each moment over full
 * scale traced on a test word (nax_rnd_set_headroom_trace). Counts only: the sound is not touched. ---- */
static inline void hr_see(nax_rnd_head* h, float a, int64_t at, int64_t gap)
{
  if (a > h->peak)
    h->peak = a;
  if (a > 0.9f)
    h->over09++;
  if (a > 1.0f)
  {
    h->over++;
    if (at - h->last >= gap)
      h->moments++;
    h->last = at;
  }
}
static void hr_say(nax_rnd* r)
{
  const uint32_t w = r->ck.tr_w, rd = LD(&r->ck.tr_r);
  if (w - rd >= CK_LINES)
  {
    r->ck.tr_lost++;
    return;
  }
  static const char* const way[3] = {"stereo", "speakers", "headphones"};
  snprintf(r->ck.lines[w & (CK_LINES - 1)], CK_LINE,
           "headroom: mix frame %lld (%.3f s), %.0f ms long: the game's mix %.3f (%llu frames over full scale), with the "
           "acoustics %.3f (%llu), after the compressor %.3f (%llu), with spatial audio's placed %.3f (%llu); the "
           "compressor %.1f dB at its start; voices on %d, sources placed %d; the character %s, %s",
           (long long)r->hr.at, (double)r->hr.at / r->rate, (double)(r->hr.last - r->hr.at + 1) * 1000.0 / r->rate,
           (double)r->hr.peak[0], (unsigned long long)r->hr.over[0], (double)r->hr.peak[1],
           (unsigned long long)r->hr.over[1], (double)r->hr.peak[2], (unsigned long long)r->hr.over[2],
           (double)r->hr.peak[3], (unsigned long long)r->hr.over[3], (double)r->hr.comp_db, r->hr.voices,
           r->hr.sources, r->conv_m >= 1.0f ? "console" : r->conv_m <= 0.0f ? "clean" : "changing",
           way[r->sur >= 0 && r->sur <= 2 ? r->sur : 0]);
  ST(&r->ck.tr_w, w + 1);
}
static void hr_span(nax_rnd* r, int n)
{
  const int64_t gap = (int64_t)(0.1 * r->rate);
  for (int s = 0; s < n; s++)
  {
    const int64_t at = r->pos + s;
    int any = 0;
    for (int st = 0; st < NAX_RND_HEAD_CONV; st++)
    {
      const float a = r->hr_a[st][s];
      hr_see(&r->c.head[st], a, at, gap);
      any |= a > 1.0f;
    }
    if (!r->hr.trace)
      continue;
    if (any && !r->hr.open)
    {
      r->hr.open = 1, r->hr.at = at, r->hr.comp_db = r->comp_db;
      r->hr.voices = r->hr.sources = 0;
      for (int i = 0; i < SLOTS_V; i++)
        r->hr.voices += r->v[i].on != 0;
      for (int i = 0; i < SRC_N; i++)
        r->hr.sources += r->src[i].key && r->src[i].quiet <= SRC_TAIL;
      for (int st = 0; st < NAX_RND_HEAD_CONV; st++)
        r->hr.peak[st] = 0.0f, r->hr.over[st] = 0;
    }
    if (!r->hr.open)
      continue;
    if (any)
      r->hr.last = at;
    for (int st = 0; st < NAX_RND_HEAD_CONV; st++)
    {
      const float a = r->hr_a[st][s];
      r->hr.peak[st] = a > r->hr.peak[st] ? a : r->hr.peak[st];
      r->hr.over[st] += a > 1.0f;
    }
    if (at - r->hr.last >= gap)
      hr_say(r), r->hr.open = 0;
  }
}
void nax_rnd_set_headroom_trace(nax_rnd* r, int on) { r->hr.trace = on != 0; }
void nax_rnd_set_headroom(nax_rnd* r, int on) { r->head_off = !on; }

void nax_rnd_set_trace(nax_rnd* r, int on) { r->ck.trace = on != 0; }
uint64_t nax_rnd_trace_lost(const nax_rnd* r) { return r->ck.tr_lost; }
int nax_rnd_trace_take(nax_rnd* r, char* out, int n)
{
  const uint32_t rd = r->ck.tr_r;
  if (rd == LD(&r->ck.tr_w) || n <= 0)
    return 0;
  snprintf(out, (size_t)n, "%s", r->ck.lines[rd & (CK_LINES - 1)]);
  ST(&r->ck.tr_r, rd + 1);
  return 1;
}

/* ---- a record applied ---- */
/* an ARAM write before the record (checked against the streams once the record's places are known) */
static void aram_note(nax_rnd* r, uint32_t dst, uint32_t len)
{
  if (r->wr_n < (int)(sizeof r->wr / sizeof r->wr[0]))
    r->wr[r->wr_n].a = dst, r->wr[r->wr_n].n = len, r->wr_n++;
}

/* A write the stream's reader must not see yet. The game refills a stream's ring a half at a time, the half its place
 * has left (measured in the recordings: each write 2048 samples, landing 21-40 ms ahead of the game's place, i.e. the
 * half behind it is rewritten 7-25 ms after the game left it). Ours plays a little behind the game's place
 * (STREAM_LEAD_MS) so that what it reads has always been written; the part between our place and the game's is then
 * the lap the game has just played, and a write landing there is the next lap's: it is held back until ours has
 * passed it (stream_release), so the old meets the new nowhere. 1: hold it. */
static int stream_hold(const nax_rnd* r, uint32_t dst, uint32_t len)
{
  for (int i = 0; i < SLOTS_V; i++) /* (a moved stream's ghost too: it plays the old place out over its fade) */
  {
    const rvoice* v = &r->v[i];
    if (!v->on || !v->stream || v->end_at >= 0 || v->acc.end <= v->acc.start)
      continue;
    const uint64_t s = (uint64_t)v->acc.start * 2u, e = ((uint64_t)v->acc.end + 1u) * 2u;
    const uint64_t a = dst, b = a + len;
    if (b <= s || a >= e)
      continue;
    const double ring = (double)(v->acc.end - v->acc.start + 1u);
    const double cur = (double)v->acc.cur - (double)v->acc.start; /* our decoded place (what is read next) */
    const double g = fmod(v->game_at - cur + 2 * ring, ring);    /* the game's place, forward from ours */
    if (g > ring / 2)
      continue; /* (ours ahead of the game's: nothing of the lap before is still to be read) */
    const double w0 = fmod((double)((a > s ? a : s) - s) / 2.0 - cur + 2 * ring, ring); /* the write, forward from ours */
    const double n = (double)((b < e ? b : e) - (a > s ? a : s)) / 2.0;
    if (w0 < g + 2.0 || w0 + n > ring - 2.0)
      return 1;
  }
  return 0;
}
static void pend_put(nax_rnd* r, uint32_t dst, const uint8_t* p1, uint32_t n1, const uint8_t* p2, uint32_t n2)
{
  memcpy(r->aram + dst, p1, n1);
  if (n2)
    memcpy(r->aram + dst + n1, p2, n2);
}
/* a write from the log (or the caller's, offline): into the view, or held back */
static void aram_take(void* u, uint32_t dst, const uint8_t* p1, uint32_t n1, const uint8_t* p2, uint32_t n2)
{
  nax_rnd* r = (nax_rnd*)u;
  const uint32_t len = n1 + n2;
  if ((uint64_t)dst + len > NAX_RND_ARAM)
    return;
  aram_note(r, dst, len);
  if (stream_hold(r, dst, len))
  {
    if (r->pend_n < PEND_N && r->pend_used + len <= PEND_BYTES)
    {
      memcpy(r->pend_bytes + r->pend_used, p1, n1);
      if (n2)
        memcpy(r->pend_bytes + r->pend_used + n1, p2, n2);
      r->pend[r->pend_n].dst = dst, r->pend[r->pend_n].len = len, r->pend[r->pend_n].off = r->pend_used;
      r->pend_n++, r->pend_used += len;
      r->c.stream_held++;
      return;
    }
    r->c.stream_held_full++;
  }
  pend_put(r, dst, p1, n1, p2, n2);
}
/* the held writes whose place ours has passed (all: every one, at once) into the view, in their order */
static void stream_release(nax_rnd* r, int all)
{
  int keep = 0;
  for (int i = 0; i < r->pend_n; i++)
  {
    if (!all && stream_hold(r, r->pend[i].dst, r->pend[i].len))
    {
      /* (a later write over the same bytes waits behind it: kept in order) */
      r->pend[keep++] = r->pend[i];
      continue;
    }
    pend_put(r, r->pend[i].dst, r->pend_bytes + r->pend[i].off, r->pend[i].len, NULL, 0);
  }
  r->pend_n = keep;
  if (!keep)
    r->pend_used = 0;
}
void nax_rnd_aram_write(nax_rnd* r, uint8_t* aram, uint32_t dst, const uint8_t* bytes, uint32_t len)
{
  r->aram = aram, r->ctx.cfg.aram = aram;
  aram_take(r, dst, bytes, len, NULL, 0);
}

/* the game's refills of each stream's ring against the game's place G (this record's) and our decoded place C: a
 * write into (G, C] came after we read there, so what we played there was the ring's lap before (a break where the old
 * meets the new). Counted, with the write's place against G (the game's refill rule, measured) */
static void stream_writes_check(nax_rnd* r)
{
  for (int w = 0; w < r->wr_n; w++)
    for (int i = 0; i < NAX_RND_VOICES; i++)
    {
      rvoice* v = &r->v[i];
      if (!v->on || !v->stream || v->end_at >= 0 || v->acc.end <= v->acc.start)
        continue;
      const uint64_t s = (uint64_t)v->acc.start * 2u, e = ((uint64_t)v->acc.end + 1u) * 2u;
      const uint64_t a = r->wr[w].a, b = a + r->wr[w].n;
      if (b <= s || a >= e)
        continue;
      const double ring = (double)(v->acc.end - v->acc.start + 1u);
      const double w0 = (double)((a > s ? a : s) - s) / 2.0, n = (double)((b < e ? b : e) - (a > s ? a : s)) / 2.0;
      const double in_rate = v->step * r->rate, ms = 1000.0 / (in_rate > 0 ? in_rate : 1);
      const double rel = fmod(w0 - v->game_at + 2 * ring, ring); /* the write's start, samples after G (0 .. ring) */
      double cur = fmod((double)v->acc.cur - (double)v->acc.start - v->game_at + 2 * ring, ring); /* C after G */
      if (cur > ring / 2)
        cur -= ring; /* (ours behind the game's) */
      r->c.stream_writes++;
      const double rel_ms = (rel > ring / 2 ? rel - ring : rel) * ms;
      if (r->c.stream_writes == 1 || rel_ms < r->c.stream_write_rel_lo_ms)
        r->c.stream_write_rel_lo_ms = rel_ms;
      if (r->c.stream_writes == 1 || rel_ms > r->c.stream_write_rel_hi_ms)
        r->c.stream_write_rel_hi_ms = rel_ms;
      if (r->c.stream_writes == 1 || n * ms > r->c.stream_write_len_ms)
        r->c.stream_write_len_ms = n * ms;
      /* overlap of [rel, rel + n) with (0, cur] on the ring */
      if (cur > 0 && (rel < cur || rel + n > ring))
      {
        r->c.stream_stale++;
        const double over = (rel < cur ? (cur - rel < n ? cur - rel : n) : rel + n - ring) * ms;
        if (over > r->c.stream_stale_most_ms)
          r->c.stream_stale_most_ms = over;
      }
    }
  r->wr_n = 0;
}

static void take_aram(nax_rnd* r, const nax_rnd_list* l)
{
  if (!r->link)
    return;
  if (l->aram_swap >= 0)
  {
    const int old = r->aram_held;
    r->aram_held = l->aram_swap;
    r->aram = r->link->copy[l->aram_swap];
    r->ctx.cfg.aram = r->aram;
    ST(&r->link->log_rd, l->aram_log); /* (the copy holds every write before it) */
    r->pend_n = 0, r->pend_used = 0;   /* (the held ones too) */
    if (old >= 0 && old != l->aram_swap)
      ST(&r->link->copy_busy[old], 0);
    return;
  }
  log_apply(r->link, l->aram_log, aram_take, r);
}

static void apply(nax_rnd* r, const nax_rnd_list* l)
{
  const int fade = (int)(0.005 * r->rate), stop = (int)(0.003 * r->rate);
  const int from_quiet = l->heard && (r->unheard || r->stalled);
  r->c.lists++;
  if (!l->heard)
    r->c.unheard_lists++;
  if (l->resync)
    r->c.resyncs++;
  if (l->resync)
    r->pend_n = 0, r->pend_used = 0; /* (the held writes were the old race's, or are in the view's whole copy) */
  if (from_quiet)
  { /* back from a stretch not heard: every voice from this record (the old ones were not heard: dropped) */
    for (int i = 0; i < SLOTS_V; i++)
      r->v[i].on = 0;
  }
  else if (l->resync)
  { /* another race's sound (or a new start): the old voices fade out, the running ones come in at its places */
    for (int i = 0; i < NAX_RND_VOICES; i++)
      voice_release(r, &r->v[i], fade);
  }
  if (r->acou)
    acou_list(r->acou, &l->acou); /* (acoustics) */
  const int rejoin = from_quiet || l->resync;
  ck_hap(r, 'L', 0, 0.0f, (uint32_t)l->number);
  int seen[NAX_RND_VOICES] = {0};
  for (int e = 0; e < l->n; e++)
  {
    const nax_rnd_voice_in* in = &l->v[e];
    if (in->voice >= NAX_RND_VOICES)
      continue;
    rvoice* v = &r->v[in->voice];
    seen[in->voice] = 1;
    const float vg = (float)in->gain / 32768.0f;
    const int running = in->pb[NAX_PB_RUNNING] == 1;
    const int cpu_state = mask_has(in->mask, NAX_PB_RUNNING);
    const int cpu_addr = mask_has(in->mask, NAX_PB_CUR_HI) || mask_has(in->mask, NAX_PB_CUR_HI + 1);
    if (!running)
    {
      /* stopped by the game: let go, ramped. Ended at the game's place (no write of the CPU's): a one-shot plays its
       * own data out (our place may be a little behind the game's); anything else is let go */
      if (v->on && (cpu_state || v->pb[NAX_PB_LOOPING] == 1))
      {
        voice_release(r, v, cpu_state ? stop : fade);
        r->c.stops++;
        ck_hap(r, 'X', in->voice, 0.0f, 0);
      }
      continue;
    }
    if (!v->on || cpu_addr)
    { /* started (or moved) by the game: its own attack, no fade; one we join running: faded in */
      if (v->on)
        voice_release(r, v, stop);
      voice_start(r, v, in->pb, vg, cpu_addr ? 0 : fade);
      voice_place(r, v, in, 1);
      v->step = voice_step(r, in->pb);
      if (cpu_addr || cpu_state)
        r->c.starts++;
      else
        r->c.joins++;
      ck_hap(r, cpu_addr || cpu_state ? 'S' : 'J', in->voice, vg, (uint32_t)v->stream);
      (void)rejoin;
      continue;
    }
    /* a running voice goes on: the game's parameters (every word but the accelerator's place and history) */
    for (int w = 0; w < NAX_RND_PB_WORDS; w++)
    {
      if (w == NAX_PB_CUR_HI || w == NAX_PB_CUR_HI + 1 || (w >= NAX_PB_PRED_SCALE && w <= NAX_PB_YN2) ||
          (w >= NAX_PB_SRC + 2 && w <= NAX_PB_SRC + 6) || w == NAX_PB_RUNNING || w == NAX_PB_LOOP_COUNTER)
        continue;
      v->pb[w] = in->pb[w];
    }
    v->acc.start = (uint32_t)v->pb[NAX_PB_LOOP_HI] << 16 | v->pb[NAX_PB_LOOP_HI + 1];
    v->acc.end = (uint32_t)v->pb[NAX_PB_END_HI] << 16 | v->pb[NAX_PB_END_HI + 1];
    for (int i = 0; i < 16; i++)
      v->acc.coef[i] = (int16_t)v->pb[NAX_PB_ADPCM + i];
    v->acc.gain = v->pb[NAX_PB_ADPCM + 16];
    if (fabsf(vg - v->vgain) > 0.25f)
      ck_hap(r, 'G', in->voice, vg, (uint32_t)v->stream);
    voice_levels_from(v, in->pb, vg);
    voice_place(r, v, in, 0);
    v->ramp_left = r->list_frames;
    v->step = voice_step(r, in->pb);
    if (v->stream && v->end_at < 0)
    { /* the game refills a stream's buffer a half at a time, the half its place has left: ours stays a
       * little behind (STREAM_LEAD_MS), pulled there gently, or moved there (crossfaded) when far off */
      const double len = (double)v->acc.end - (double)v->acc.start + 1.0;
      const double game = (double)(((uint32_t)in->pb[NAX_PB_CUR_HI] << 16 | in->pb[NAX_PB_CUR_HI + 1]) - v->acc.start) +
                          (double)in->pb[NAX_PB_SRC + 2] / 65536.0;
      v->game_at = game;
      double lead = stream_place(v) - game;
      if (len > 0)
      {
        lead = fmod(lead, len);
        if (lead > len / 2)
          lead -= len;
        if (lead < -len / 2)
          lead += len;
      }
      const double in_rate = v->step * r->rate;
      v->lead_ms = lead * 1000.0 / (in_rate > 0 ? in_rate : 1);
      v->lead_avg += (v->lead_ms - v->lead_avg) * STREAM_EMA;
      if (v->lead_ms < STREAM_BEHIND_MS || v->lead_ms > STREAM_AHEAD_MS)
      {
        r->c.reanchored_behind += v->lead_ms < STREAM_BEHIND_MS;
        ck_hap(r, 'A', in->voice, vg, 1);
        voice_release(r, v, fade);
        voice_start(r, v, in->pb, vg, fade);
        voice_place(r, v, in, 1);
        v->step = voice_step(r, in->pb);
        r->c.reanchored++;
      }
      else
      {
        const double e = (v->lead_avg - STREAM_LEAD_MS) / 500.0; /* (half a second to close the gap) */
        v->nudge = 1.0 - (e > 0.002 ? 0.002 : e < -0.002 ? -0.002 : e);
      }
    }
  }
  for (int i = 0; i < NAX_RND_VOICES; i++)
    if (!seen[i] && r->v[i].on && (r->v[i].end_at < 0 && r->v[i].pb[NAX_PB_LOOPING] == 1))
    { /* not in the record: the game's voice no longer runs */
      voice_release(r, &r->v[i], fade);
      r->c.stops++;
      ck_hap(r, 'X', i, 0.0f, 1);
    }
  for (int a = 0; a < 2; a++)
  {
    const nax_rnd_fx* fx = &l->fx[a];
    if (fx->kind == NAX_FX_NONE)
    {
      if (r->fx[a].set.kind != NAX_FX_NONE)
        rfx_free(&r->fx[a]);
      if (r->fx32[a].set.kind != NAX_FX_NONE)
        rfx_free(&r->fx32[a]);
      continue;
    }
    rfx_setup(&r->fx32[a], fx, 32000.0); /* (the game's own line lengths: its samples are the 32 kHz timeline's) */
    if (!rfx_setup(&r->fx[a], fx, r->rate))
    {
      r->c.fx_unsupported++;
      if (fx->kind < 8 && !r->fx_said[fx->kind]++)
      {
        char line[120];
        snprintf(line, sizeof line, "the renderer: aux %c's effect kind %u is not rendered yet (its bus returns nothing)",
                 'A' + a, fx->kind);
        say(r, line);
      }
    }
  }
  if (l->click)
    r->click_left = r->click_frames;
  r->unheard = !l->heard;
  r->stalled = 0;
  r->level_to = l->heard ? 1.0f : 0.0f;
  stream_release(r, 0);
  stream_writes_check(r);
}

void nax_rnd_apply(nax_rnd* r, const nax_rnd_list* l, const uint8_t* aram)
{
  if (aram)
    r->aram = (uint8_t*)aram, r->ctx.cfg.aram = r->aram;
  apply(r, l);
}

/* ---- rendering ---- */
static float limit(float x, uint64_t* hits)
{
  const float t = 0.9f, a = fabsf(x);
  if (a <= t)
    return x;
  ++*hits;
  const float y = t + (1.0f - t) * tanhf((a - t) / (1.0f - t));
  return x < 0 ? -y : y;
}

static inline float dot_taps(const float* p, const float* h)
{
  float a[8] = {0};
  for (int j = 0; j < NAX_HRTF_TAPS; j += 8)
    for (int k = 0; k < 8; k++)
      a[k] += p[j + k] * h[j + k];
  return ((a[0] + a[4]) + (a[1] + a[5])) + ((a[2] + a[6]) + (a[3] + a[7]));
}

/* a source's direction now in degrees (az + right, el + up) */
static void src_dir(const rsrc* q, float* az, float* el)
{
  const float deg = 57.2957795f;
  const float y = q->uy < -1.0f ? -1.0f : q->uy > 1.0f ? 1.0f : q->uy;
  *az = atan2f(q->ux, q->uz) * deg;
  *el = asinf(y) * deg;
}

/* each ear's delay (frames) for a source's direction now: FD_H and the between-ears delay on the far ear */
static void src_delays(const rsrc* q, float d[2])
{
  float az, el, w[4], itd = 0.0f;
  int idx[4];
  src_dir(q, &az, &el);
  const int n = hrtf_weights(az, el, idx, w);
  for (int i = 0; i < n; i++)
    itd += w[i] * k_hrtf_itd[idx[i]];
  /* (+: the left ear later) */
  d[0] = (float)FD_H + (itd > 0.0f ? itd : 0.0f);
  d[1] = (float)FD_H + (itd < 0.0f ? -itd : 0.0f);
}

/* a source's filters (headphones: each ear's response) or gains (speakers) for where it is now, into [which] */
static void src_make(const nax_rnd* r, rsrc* q, int which)
{
  float az, el;
  src_dir(q, &az, &el);
  const float y = q->uy < -1.0f ? -1.0f : q->uy > 1.0f ? 1.0f : q->uy;
  q->fx = q->ux, q->fy = q->uy, q->fz = q->uz;
  if (r->sur == NAX_SUR_HEADPHONES)
  {
    int idx[4];
    float w[4];
    const int n = hrtf_weights(az, el, idx, w);
    for (int e = 0; e < 2; e++)
      for (int j = 0; j < NAX_HRTF_TAPS; j++)
        q->h[which][e][j] = 0.0f;
    for (int i = 0; i < n; i++)
    {
      const float k = w[i] * NAX_HRTF_SCALE;
      for (int e = 0; e < 2; e++)
        for (int j = 0; j < NAX_HRTF_TAPS; j++)
          q->h[which][e][j] += k * (float)k_hrtf[idx[i]][e][j];
    }
    return;
  }
  /* speakers: three directions, it and MDAP_SPREAD to either side, each by VBAP; the sum's power 1; toward overhead
   * or below (no speakers there) the power spread evenly over every speaker by the elevation's sine squared */
  int ch[SPK_MAX];
  float saz[SPK_MAX], g[SPK_MAX] = {0};
  const int n = spk_layout(r->nch, ch, saz);
  for (int k = -1; k <= 1; k++)
    vbap_add(n, ch, saz, az + (float)k * MDAP_SPREAD, g);
  float pw = 0.0f;
  for (int c = 0; c < SPK_MAX; c++)
    pw += g[c] * g[c];
  const float norm = pw > 0.0f ? 1.0f / sqrtf(pw) : 0.0f, up = y * y;
  for (int c = 0; c < SPK_MAX; c++)
    q->g[which][c] = 0.0f;
  for (int i = 0; i < n; i++)
  {
    const float gi = g[ch[i]] * norm;
    q->g[which][ch[i]] = sqrtf((1.0f - up) * gi * gi + up / (float)n);
  }
}

/* one span of a source added into the output (`lr`, the output's channels), its input times the span's gain */
static int src_render(nax_rnd* r, rsrc* q, float* lr, int n)
{
  int any = 0;
  for (int i = 0; i < n; i++)
    if (q->xb[i] != 0.0f)
    {
      any = 1;
      break;
    }
  if (!any && q->quiet > SRC_TAIL)
  { /* (silent in and out: it keeps its place; back with sound, its filters are made at once) */
    q->ux = q->tx, q->uy = q->ty, q->uz = q->tz, q->dist = q->tdist;
    q->fresh = 1, q->air = 0.0f;
    return 0;
  }
  const int hp = r->sur == NAX_SUR_HEADPHONES, nch = r->nch;
  const int air_on = NAX_RND_AIR && !(r->sur_flags & NAX_SUR_NO_AIR);
  for (int s0 = 0; s0 < n; s0 += SUB)
  {
    const int m = n - s0 < SUB ? n - s0 : SUB;
    if (!q->fresh)
    { /* (the direction and the distance glide toward the game's newest) */
      const float a = 1.0f - expf(-(float)m / (float)(SRC_GLIDE_S * r->rate));
      q->ux += (q->tx - q->ux) * a, q->uy += (q->ty - q->uy) * a, q->uz += (q->tz - q->uz) * a;
      q->dist += (q->tdist - q->dist) * a;
    }
    const float len = sqrtf(q->ux * q->ux + q->uy * q->uy + q->uz * q->uz);
    if (len > 1e-6f)
      q->ux /= len, q->uy /= len, q->uz /= len;
    else
      q->ux = 0.0f, q->uy = 0.0f, q->uz = 1.0f;
    /* the air: a one-pole low-pass losing at 4 kHz what ISO 9613-1 says the distance takes there */
    float c = 1.0f;
    if (air_on && q->dist > 1.0f)
    {
      const float e = powf(10.0f, AIR_DB_M_4K * q->dist / 10.0f) - 1.0f;
      if (e > 1e-6f)
        c = 1.0f - expf(-6.28318531f * (4000.0f / sqrtf(e)) / (float)r->rate);
    }
    const float c0 = q->fresh ? c : q->air_c;
    q->air_c = c;
    int xf = 0;
    if (q->fresh)
    {
      src_make(r, q, q->cur);
      memcpy(q->h[!q->cur], q->h[q->cur], sizeof q->h[0]);
      memcpy(q->g[!q->cur], q->g[q->cur], sizeof q->g[0]);
      if (hp)
        src_delays(q, q->d);
      q->fresh = 0;
    }
    else if (q->ux * q->fx + q->uy * q->fy + q->uz * q->fz < (hp ? HRTF_MOVE_COS : SRC_MOVE_COS))
    {
      q->cur = !q->cur;
      src_make(r, q, q->cur);
      xf = 1;
      r->c.filter_moves++;
    }
    const int cu = q->cur, pr = !cu;
    float d0[2] = {0.0f, 0.0f}, dn[2] = {0.0f, 0.0f};
    if (hp)
    { /* (the delays glide over the sub-block to the direction's now) */
      d0[0] = q->d[0], d0[1] = q->d[1];
      src_delays(q, dn);
      q->d[0] = dn[0], q->d[1] = dn[1];
    }
    for (int i = 0; i < m; i++)
    {
      const int f = s0 + i;
      const float tt = (float)(i + 1) / (float)m;
      float x = q->xb[f] * r->gs[f];
      q->quiet = q->xb[f] != 0.0f ? 0 : q->quiet < (1 << 30) ? q->quiet + 1 : q->quiet;
      q->air += (c0 + (c - c0) * tt) * (x - q->air);
      x = q->air;
      float* o = lr + (size_t)f * (size_t)nch;
      if (hp)
      {
        q->mono[q->mono_n & (SRC_RING - 1)] = x;
        const int64_t nn = q->mono_n++;
        q->ear_at = (q->ear_at + NAX_HRTF_TAPS - 1) % NAX_HRTF_TAPS;
        const int at = q->ear_at;
        for (int e = 0; e < 2; e++)
        {
          const float d = d0[e] + (dn[e] - d0[e]) * tt;
          const float ye = fd_read(q->mono, nn, d);
          q->ear[e][at] = q->ear[e][at + NAX_HRTF_TAPS] = ye;
          float y = dot_taps(q->ear[e] + at, q->h[cu][e]);
          if (xf)
          {
            const float yp = dot_taps(q->ear[e] + at, q->h[pr][e]);
            y = yp + (y - yp) * tt;
          }
          o[e] += y;
        }
      }
      else
        for (int ch = 0; ch < nch && ch < SPK_MAX; ch++)
        {
          const float g = xf ? q->g[pr][ch] + (q->g[cu][ch] - q->g[pr][ch]) * tt : q->g[cu][ch];
          if (g != 0.0f)
            o[ch] += x * g;
        }
    }
  }
  r->c.source_frames += (uint64_t)n;
  return 1;
}

static void render_span(nax_rnd* r, float* lr, int n)
{
  { /* (the surround way for this span: speakers need more than two channels, headphones two; off once nothing is
     * left off the main pair: the last span had no placed part there and the sources ran out) */
    const int want_all = LD(&r->sur_want), want = want_all & NAX_SUR_WAY;
    r->sur_flags = want_all & ~NAX_SUR_WAY;
    r->sur_place = want == NAX_SUR_SPEAKERS && r->nch > 2 ? NAX_SUR_SPEAKERS
                 : want == NAX_SUR_HEADPHONES && r->nch == 2 ? NAX_SUR_HEADPHONES : NAX_SUR_OFF;
    int src_busy = 0;
    for (int i = 0; i < SRC_N; i++)
      src_busy |= r->src[i].key && r->src[i].quiet <= SRC_TAIL;
    for (int q = 0; q < ACOU_SLOTS; q++)
      src_busy |= r->refl[q].key && r->refl[q].quiet <= SRC_TAIL;
    if (r->sur_place != NAX_SUR_OFF)
      r->sur = r->sur_place;
    else if (r->sur != NAX_SUR_OFF && !r->x_used && !src_busy)
      r->sur = NAX_SUR_OFF;
  }
  r->x_used = 0;
  for (int k = 0; k < 2; k++)
    memset(r->xb[k], 0, sizeof(float) * (size_t)n);
  for (int i = 0; i < SRC_N; i++)
    if (r->src[i].key)
      memset(r->src[i].xb, 0, sizeof(float) * (size_t)n);
  for (int b = 0; b < BUSES; b++)
    memset(r->bus[b], 0, sizeof(float) * (size_t)n);
  float* bus[BUSES];
  for (int b = 0; b < BUSES; b++)
    bus[b] = r->bus[b];
  const int quiet = r->level <= 0.0f && r->level_to <= 0.0f;
  r->conv_to = LD(&r->conv_want) ? 1.0f : 0.0f;
  /* (the character's weight over the span, as the voices take it: m0 + md (s + 1)) */
  const float m0 = r->conv_m, md = r->conv_to > r->conv_m ? r->conv_d : r->conv_to < r->conv_m ? -r->conv_d : 0.0f;
  if (!quiet && r->aram)
    for (int i = 0; i < SLOTS_V; i++)
      if (r->v[i].on)
        voice_render(r, &r->v[i], n, bus);
  if (r->conv_m != r->conv_to)
  {
    const float d = r->conv_d * (float)n;
    r->conv_m = r->conv_to > r->conv_m ? fminf(r->conv_m + d, r->conv_to) : fmaxf(r->conv_m - d, r->conv_to);
  }
  const int any32 = m0 > 0.0f || md > 0.0f, all32 = m0 >= 1.0f && md >= 0.0f;
  if (any32 && !all32) /* (a change of character: the clean mix's weight) */
    for (int s = 0; s < n; s++)
    {
      float m = m0 + md * (float)(s + 1);
      m = m < 0.0f ? 0.0f : m > 1.0f ? 1.0f : m;
      r->bus[0][s] *= 1.0f - m, r->bus[1][s] *= 1.0f - m;
      for (int k = 0; k < 2; k++)
        r->xb[k][s] *= 1.0f - m;
      for (int i = 0; i < SRC_N; i++)
        if (r->src[i].key)
          r->src[i].xb[s] *= 1.0f - m;
    }
  /* (acoustics: the game's aux returns' gain, 1 exactly unless the acoustics mute them) */
  const float acou_ag = r->acou ? acou_aux_gain(r->acou, n) : 1.0f;
  /* the clean character's effects: at the mix's rate on its aux buses, their return two lists late */
  for (int a = 0; a < 2; a++)
  {
    float* qL = r->aux_late[a][0];
    float* qR = r->aux_late[a][1];
    if (r->fx[a].set.kind != NAX_FX_NONE)
      rfx_process(&r->fx[a], r->bus[2 + 2 * a], r->bus[3 + 2 * a], n);
    for (int s = 0; s < n; s++)
    { /* (an effect turned off: its last two lists' return still comes out, as the console's would) */
      const int w = (r->aux_at + s) & (AUX_RING - 1), rd = (r->aux_at + s - AUX_LATE) & (AUX_RING - 1);
      const int on = r->fx[a].set.kind != NAX_FX_NONE;
      if (!all32)
      {
        float m = any32 ? m0 + md * (float)(s + 1) : 0.0f;
        m = m < 0.0f ? 0.0f : m > 1.0f ? 1.0f : m;
        r->bus[0][s] += (1.0f - m) * qL[rd] * acou_ag, r->bus[1][s] += (1.0f - m) * qR[rd] * acou_ag;
      }
      qL[w] = on ? r->bus[2 + 2 * a][s] : 0.0f, qR[w] = on ? r->bus[3 + 2 * a][s] : 0.0f;
    }
  }
  r->aux_at = (r->aux_at + n) & (AUX_RING - 1);
  /* the console's character: its mix on the 32 kHz timeline (the voices' sends, the effects' returns made two lists
   * back) carried to the mix's rate */
  /* (surround: the placed parts' rings are carried while a part reaches them) */
  const int carry_x = any32 && r->sur != NAX_SUR_OFF && r->x32_last + CTAPS >= (int64_t)floor(r->t32g);
  int carry_src[SRC_N], any_src = 0;
  for (int i = 0; i < SRC_N; i++)
    any_src |= carry_src[i] = any32 && r->src[i].key && r->src[i].x32_last + CTAPS >= (int64_t)floor(r->t32g);
  if (any32)
    for (int s = 0; s < n; s++)
    {
      float m = m0 + md * (float)(s + 1);
      m = m < 0.0f ? 0.0f : m > 1.0f ? 1.0f : m;
      if (m <= 0.0f)
        continue;
      const double t = r->t32g + (double)s * r->k_ai;
      const int64_t i = (int64_t)floor(t);
      const double f = t - (double)i;
      r->bus[0][s] += m * dot_bank(r->main32[0], RING32, i, f, &s_cbank[0][0], &s_cbank_d[0][0], CTAPS);
      r->bus[1][s] += m * dot_bank(r->main32[1], RING32, i, f, &s_cbank[0][0], &s_cbank_d[0][0], CTAPS);
      if (carry_x)
      {
        for (int k = 0; k < 2; k++)
          r->xb[k][s] += m * dot_bank(r->x32[k], RING32, i, f, &s_cbank[0][0], &s_cbank_d[0][0], CTAPS);
        r->x_used = 1;
      }
      if (any_src)
        for (int k = 0; k < SRC_N; k++)
          if (carry_src[k])
            r->src[k].xb[s] += m * dot_bank(r->src[k].x32, RING32, i, f, &s_cbank[0][0], &s_cbank_d[0][0], CTAPS);
    }
  for (int s = 0; s < n; s++) /* (fidelity-1: the game's own mix, before the acoustics) */
  {
    const float a = fabsf(r->bus[0][s]), b = fabsf(r->bus[1][s]);
    r->hr_a[NAX_RND_HEAD_GAME][s] = a > b ? a : b;
  }
  if (r->acou && acou_active(r->acou))
  { /* (acoustics) the place's early reflections: on headphones and speakers each a source placed by
     * its direction (src_render below, as a machine is), on plain stereo panned on the main pair; the tail on the
     * main pair */
    const int placed = r->sur == NAX_SUR_HEADPHONES || r->sur == NAX_SUR_SPEAKERS;
    float* refl[ACOU_SLOTS];
    for (int q = 0; q < ACOU_SLOTS; q++)
    {
      rsrc* e = &r->refl[q];
      memset(e->xb, 0, sizeof(float) * (size_t)n);
      refl[q] = e->xb;
      float az, el;
      acou_refl_dir(r->acou, q, &az, &el);
      e->key = (uint16_t)(0xFFF0u + (unsigned)q); /* (not in the voices' table: never taken by a voice) */
      e->tx = sinf(az) * cosf(el), e->ty = sinf(el), e->tz = cosf(az) * cosf(el);
      e->tdist = 0.0f; /* (the bake's bands hold the air of its path already: none added) */
      if (e->fresh)
        e->ux = e->tx, e->uy = e->ty, e->uz = e->tz, e->dist = 0.0f;
    }
    acou_render(r->acou, r->t32g, r->k_ai, n, r->bus[0], r->bus[1], placed ? refl : NULL);
  }
  r->t32g += (double)n * r->k_ai;
  { /* the sends made up to now (every voice's 32 kHz samples are made ahead of its place) through the 32 kHz effects */
    const int64_t to = (int64_t)floor(r->t32g);
    while (r->fx32_done < to)
    {
      const int at = (int)(r->fx32_done & (RING32 - 1));
      int c = (int)(to - r->fx32_done);
      c = c > RING32 - at ? RING32 - at : c;
      c = c > 256 ? 256 : c;
      float o[2][256];
      memset(o, 0, sizeof o);
      for (int a = 0; a < 2; a++)
      {
        float* sl = &r->aux32[2 * a][at];
        float* sr = &r->aux32[2 * a + 1][at];
        if (r->fx32[a].set.kind != NAX_FX_NONE)
        {
          rfx_process(&r->fx32[a], sl, sr, c);
          for (int k = 0; k < c; k++)
            o[0][k] += sl[k], o[1][k] += sr[k];
        }
        memset(sl, 0, sizeof(float) * (size_t)c), memset(sr, 0, sizeof(float) * (size_t)c);
      }
      for (int k = 0; k < c; k++)
      {
        const int w = (int)((r->fx32_done + k + AUX_LATE32) & (RING32 - 1));
        r->main32[0][w] += o[0][k] * acou_ag, r->main32[1][w] += o[1][k] * acou_ag;
      }
      r->fx32_done += c;
    }
    /* (the main bus's slots the carry has passed, cleared for the next lap) */
    const int64_t done = (int64_t)floor(r->t32g) - CTAPS;
    while (r->main32_clear < done)
    {
      const int at = (int)(r->main32_clear & (RING32 - 1));
      int c = (int)(done - r->main32_clear);
      c = c > RING32 - at ? RING32 - at : c;
      memset(&r->main32[0][at], 0, sizeof(float) * (size_t)c), memset(&r->main32[1][at], 0, sizeof(float) * (size_t)c);
      if (r->x32_last >= r->main32_clear)
        for (int k = 0; k < 2; k++)
          memset(&r->x32[k][at], 0, sizeof(float) * (size_t)c);
      for (int k = 0; k < SRC_N; k++)
        if (r->src[k].key && r->src[k].x32_last >= r->main32_clear)
          memset(&r->src[k].x32[at], 0, sizeof(float) * (size_t)c);
      r->main32_clear += c;
    }
  }
  const float to = r->level_to * r->caller_level, step = 1.0f / (float)(0.005 * r->rate);
  /* (fidelity-1) the output's headroom: none where the output is the console's own mix (the console's character
   * whole, Stereo, no acoustics running), HEAD_DB elsewhere, HEAD_ACOU_DB more while the acoustics run on Stereo */
  float head_to = 1.0f;
  {
    const int acou_on = r->acou && acou_active(r->acou);
    const int console_own = r->conv_to >= 1.0f && r->conv_m >= 1.0f && r->sur == NAX_SUR_OFF &&
                            r->sur_place == NAX_SUR_OFF && !acou_on;
    if (!console_own && !r->head_off)
      head_to = powf(10.0f, -(HEAD_DB + (acou_on && r->sur == NAX_SUR_OFF ? HEAD_ACOU_DB : 0.0f)) / 20.0f);
    if (!r->head_set)
      r->head_g = head_to, r->head_set = 1;
  }
  const float head_step = (float)(1.0 / (HEAD_GLIDE_S * r->rate));
  for (int s = 0; s < n; s++)
  {
    if (r->level != to)
      r->level = to > r->level ? fminf(r->level + step, to) : fmaxf(r->level - step, to);
    float L = r->bus[0][s], R = r->bus[1][s];
    { /* (fidelity-1) the headroom: the game's mix and with the acoustics, at the output's level */
      const float a = fabsf(L), b = fabsf(R);
      r->hr_a[NAX_RND_HEAD_GAME][s] *= r->level;
      r->hr_a[NAX_RND_HEAD_ACOU][s] = (a > b ? a : b) * r->level;
    }
    /* the console's compressor (command 18 as F-Zero GX sets it: threshold full scale, release 10 lists): a sample
     * at full scale takes the gain down 4 dB over one list (5 ms), then it comes back 0.4 dB a list (50 ms). The
     * console starts the fall at the list's start, before the peak (it sees the whole list); here it starts at the
     * peak (no look-ahead: no delay), and the limiter below takes that first peak */
    if ((fabsf(L) >= 1.0f || fabsf(R) >= 1.0f) && !r->comp_attack)
    {
      r->comp_attack = 1;
      r->comp_slope = (-4.0f - r->comp_db) / (float)r->list_frames;
      r->c.compressor_hits++;
      ck_hap(r, 'C', 0, 0.0f, 0);
    }
    if (r->comp_attack)
    {
      r->comp_db += r->comp_slope;
      if (r->comp_db <= -4.0f)
        r->comp_db = -4.0f, r->comp_attack = 0;
    }
    else if (r->comp_db < 0.0f)
    {
      r->comp_db += 0.4f / (float)r->list_frames;
      if (r->comp_db > 0.0f)
        r->comp_db = 0.0f;
    }
    r->c.compressor_frames += r->comp_db < 0.0f;
    float g = (r->comp_db < 0.0f ? powf(10.0f, r->comp_db / 20.0f) : 1.0f) * r->level;
    if (r->head_g != head_to)
      r->head_g = head_to > r->head_g ? fminf(r->head_g + head_step, head_to) : fmaxf(r->head_g - head_step, head_to);
    if (r->head_g != 1.0f) /* (the headroom after the compressor's measure: its falls are the console's, as before) */
      g *= r->head_g;
    L *= g, R *= g;
    r->hr_a[NAX_RND_HEAD_COMP][s] = fabsf(L) > fabsf(R) ? fabsf(L) : fabsf(R);
    if (r->sur != NAX_SUR_OFF) /* surround: what the main pair gives up to the sources (the same gain) */
      L -= r->xb[0][s] * g, R -= r->xb[1][s] * g;
    if (r->click_left > 0)
    { /* --sound-click-test: half up, half down */
      const float c = r->click_left > r->click_frames / 2 ? 0.5f : -0.5f;
      L += c, R += c;
      r->click_left--;
    }
    if (r->sur == NAX_SUR_HEADPHONES || r->sur == NAX_SUR_SPEAKERS)
    { /* the main pair now; the sources are added below, then the limiter */
      r->gs[s] = g;
      float* o = lr + (size_t)s * (size_t)r->nch;
      for (int c = 0; c < r->nch; c++)
        o[c] = 0.0f;
      o[0] = L, o[1] = R;
      continue;
    }
    const float aL = fabsf(L), aR = fabsf(R);
    if (aL > r->c.peak)
      r->c.peak = aL;
    if (aR > r->c.peak)
      r->c.peak = aR;
    r->hr_a[NAX_RND_HEAD_PLACED][s] = aL > aR ? aL : aR;
    float* o = lr + (size_t)s * (size_t)r->nch;
    o[0] = limit(L, &r->c.limiter_samples);
    o[1] = limit(R, &r->c.limiter_samples);
    for (int c = 2; c < r->nch; c++)
      o[c] = 0.0f;
  }
  if (r->sur == NAX_SUR_HEADPHONES || r->sur == NAX_SUR_SPEAKERS)
  { /* the sources, then the limiter: on speakers one gain for every channel, on headphones per ear as the plain pair */
    uint32_t heard = 0;
    for (int i = 0; i < SRC_N; i++)
      if (r->src[i].key)
        heard += (uint32_t)src_render(r, &r->src[i], lr, n);
    if (heard > r->c.sources_most)
      r->c.sources_most = heard;
    if (r->acou && acou_active(r->acou))
    { /* (acoustics) the reflections, by the same code (counted apart) */
      const uint64_t f0 = r->c.source_frames, m0 = r->c.filter_moves;
      for (int q = 0; q < ACOU_SLOTS; q++)
        if (r->refl[q].key)
          src_render(r, &r->refl[q], lr, n);
      r->c.acou_refl_frames += r->c.source_frames - f0, r->c.acou_refl_moves += r->c.filter_moves - m0;
      r->c.source_frames = f0, r->c.filter_moves = m0;
    }
    for (int s = 0; s < n; s++)
    {
      float* o = lr + (size_t)s * (size_t)r->nch;
      if (r->sur == NAX_SUR_HEADPHONES)
      {
        r->hr_a[NAX_RND_HEAD_PLACED][s] = fabsf(o[0]) > fabsf(o[1]) ? fabsf(o[0]) : fabsf(o[1]);
        for (int c = 0; c < 2; c++)
        {
          if (fabsf(o[c]) > r->c.peak)
            r->c.peak = fabsf(o[c]);
          o[c] = limit(o[c], &r->c.limiter_samples);
        }
        continue;
      }
      float most = 0.0f;
      for (int c = 0; c < r->nch; c++)
        most = fabsf(o[c]) > most ? fabsf(o[c]) : most;
      r->hr_a[NAX_RND_HEAD_PLACED][s] = most;
      if (most > r->c.peak)
        r->c.peak = most;
      if (most > 0.9f)
      {
        uint64_t hits = 0;
        const float k = limit(most, &hits) / most;
        r->c.limiter_samples++;
        for (int c = 0; c < r->nch; c++)
          o[c] *= k;
      }
    }
  }
  else
  {
    for (int i = 0; i < SRC_N; i++) /* (not heard: they keep their places, taken at once when heard again) */
      if (r->src[i].key)
        r->src[i].fresh = 1, r->src[i].quiet = SRC_TAIL + 1, r->src[i].air = 0.0f;
    for (int q = 0; q < ACOU_SLOTS; q++)
      if (r->refl[q].key)
        r->refl[q].fresh = 1, r->refl[q].quiet = SRC_TAIL + 1, r->refl[q].air = 0.0f;
  }
  hr_span(r, n);    /* (fidelity-1: the headroom by stage counted) */
  ck_run(r, lr, n); /* (crackle-1: the output's discontinuities counted) */
  { /* a source no voice holds any more and whose sound has run out (its console ring carried too) is free */
    int held[SRC_N] = {0};
    for (int i = 0; i < SLOTS_V; i++)
      if (r->v[i].on && r->v[i].src >= 0)
        held[r->v[i].src] = 1;
    for (int i = 0; i < SRC_N; i++)
      if (r->src[i].key && !held[i] && r->src[i].quiet > SRC_TAIL &&
          r->src[i].x32_last + CTAPS < (int64_t)floor(r->t32g))
        r->src[i].key = 0;
  }
  if (r->x_used)
    r->c.behind_frames += (uint64_t)n;
}

static void render_mix(nax_rnd* r, float* lr, int frames)
{
  while (frames > 0)
  {
    const int n = frames < SPAN ? frames : SPAN;
    render_span(r, lr, n);
    lr += (size_t)r->nch * (size_t)n, frames -= n;
    r->pos += n;
    r->c.frames += (uint64_t)n;
  }
}

/* ---- the timeline at the device's pull ----
 * The records of one field come at once at the field's end. The first record of a field is applied at the first
 * pull that has it (the start of that pull's buffer: as soon as the device lets it be heard), the rest one list
 * apart from it (the game's 5 ms between its lists kept). A field's records not yet applied when the next field's
 * come are applied at once before it (a late field: no backlog). With no new record for STALL_MS the output fades
 * out, and the voices come back at the game's places, faded in, with the next record. */
#define STALL_MS 250.0
static void pull_mix(nax_rnd* r, float* lr, int frames, double now_ms)
{
  r->c.pulls++;
  const int64_t start = r->pos, end = start + frames;
  nax_rnd_link* k = r->link;
  while (k)
  {
    const uint64_t rd = k->rd, wr = LD(&k->wr);
    if (rd >= wr)
      break;
    const nax_rnd_list* l = &k->slot[rd % LINK_SLOTS];
    const nax_rnd_list* newest = &k->slot[(wr - 1) % LINK_SLOTS];
    const int first = !r->have_burst || l->burst != r->burst;
    double due = (double)r->pos;
    if (!first)
    {
      if (newest->burst != l->burst)
        r->c.late_flushed++; /* (a newer field waits: this one at once) */
      else
        due = r->burst_anchor + r->burst_index * r->list_frames;
    }
    int64_t at = (int64_t)ceil(due);
    if (at < r->pos)
      at = r->pos;
    if (at >= end)
      break;
    if (at > r->pos)
      render_mix(r, lr + (size_t)r->nch * (size_t)(r->pos - start), (int)(at - r->pos));
    if (first)
    {
      r->burst = l->burst, r->have_burst = 1, r->burst_anchor = (double)r->pos, r->burst_index = 0;
      r->c.bursts++;
      const double late = now_ms - l->pushed_ms; /* (its push to this hand-off) */
      r->c.last_lateness_ms = late;
      r->c.handoff_sum_ms += late, r->c.handoff_n++;
      if (late > r->c.handoff_max_ms)
        r->c.handoff_max_ms = late;
      const double b = late / NAX_RND_HANDOFF_BIN_MS;
      r->c.handoff_bins[b <= 0 ? 0 : b >= NAX_RND_HANDOFF_BINS - 1 ? NAX_RND_HANDOFF_BINS - 1 : (int)b]++;
    }
    take_aram(r, l);
    apply(r, l);
    if (l->click)
    {
      r->c.click_handoff_ms = now_ms - l->pushed_ms;
      r->c.click_offset_ms = (double)(r->pos - start) * 1000.0 / r->rate;
      r->c.clicks++;
    }
    r->burst_index++;
    r->last_apply_ms = now_ms;
    ST(&k->rd, rd + 1);
  }
  if (r->pos < end)
    render_mix(r, lr + (size_t)r->nch * (size_t)(r->pos - start), (int)(end - r->pos));
  if (r->last_apply_ms > 0 && now_ms - r->last_apply_ms > STALL_MS && !r->stalled)
  { /* a stall: out, and back at the game's places with the next record */
    r->stalled = 1;
    r->level_to = 0.0f;
    r->c.hitches++;
    ck_hap(r, 'H', 0, 0.0f, 0);
  }
}

/* ---- the output: the mix's 48 kHz as it is, or through one conversion to the device's rate (nax/resample.h: a
 * Kaiser-windowed sinc, 80 dB; its delay half its taps: 1.2 ms to 192 kHz, 1.45 ms to 44.1 kHz) ---- */
static void conv_take(void* user, int16_t lr2[2])
{
  nax_rnd* r = (nax_rnd*)user;
  const int k = r->conv_k;
  if (r->conv_rd[k] == r->conv_w)
  { /* (the first pair's converter asks first: the mix's next frames; the others then take the same) */
    float* at = r->conv_fifo + (size_t)(r->conv_w % CONV_RING) * (size_t)r->nch;
    if (r->link)
      pull_mix(r, at, CONV_FIFO, r->conv_now_ms);
    else
      render_mix(r, at, CONV_FIFO);
    r->conv_w += CONV_FIFO;
  }
  const float* f = r->conv_fifo + (size_t)(r->conv_rd[k] % CONV_RING) * (size_t)r->nch + 2 * k;
  for (int c = 0; c < 2; c++)
  {
    const float v = f[c] * 32767.0f;
    lr2[c] = (int16_t)(v >= 32767.0f ? 32767 : v <= -32768.0f ? -32768 : (int)lrintf(v));
  }
  r->conv_rd[k]++;
}

static void conv_out(nax_rnd* r, float* lr, int frames)
{
  const int pairs = r->nch / 2;
  const int64_t gap = (int64_t)(0.1 * r->out_rate);
  for (int i = 0; i < frames; i++)
  {
    float most = 0.0f;
    for (int k = 0; k < pairs; k++)
    {
      float o[2];
      r->conv_k = k;
      nax_resampler_step(&r->conv[k], conv_take, r, o);
      for (int c = 0; c < 2; c++)
      {
        const float v = o[c] * (1.0f / 32768.0f);
        most = fabsf(v) > most ? fabsf(v) : most;
        lr[(size_t)i * (size_t)r->nch + 2 * k + c] = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
      }
    }
    hr_see(&r->c.head[NAX_RND_HEAD_CONV], most, r->hr_conv_at++, gap); /* (fidelity-1: before the clip) */
  }
}

void nax_rnd_render(nax_rnd* r, float* lr, int frames)
{
  if (!r->conv_tab)
    render_mix(r, lr, frames);
  else
    conv_out(r, lr, frames);
}

void nax_rnd_pull(nax_rnd* r, float* lr, int frames, double now_ms)
{
  if (!r->conv_tab)
  {
    pull_mix(r, lr, frames, now_ms);
    return;
  }
  r->conv_now_ms = now_ms;
  conv_out(r, lr, frames);
}
