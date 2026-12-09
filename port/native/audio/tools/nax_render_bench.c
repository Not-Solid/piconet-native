/* nax_render_bench: the sound renderer (nax/render.h) offline (sound-4).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 *   nax_render_bench corpus FILE.axr|- [--rate R] [--wav OUT.wav] [--rec-wav REC.wav] [--from-s S]
 *       An --ax-record file's lists turned into records (each PB as the recorded mixer read it; the words the game
 *       wrote: those whose input differs from the recorded write-back before; the voice gains) and rendered list by
 *       list. Compared with the recorded output (the exact mixer's, 32 kHz) by level per second in four bands (below
 *       250 Hz, 250-2000, 2000-8000, 8000-15000): the mean and largest difference in dB. Not sample for sample: the
 *       renderer is not the console's mixer. (The aux effects are not in the recordings: the renderer's aux buses
 *       return nothing here; the recorded output has the effects' returns.)
 *       (--headroom on: the output's headroom as the program has it, fidelity-1; off by default here)
 *   nax_render_bench synth [--rate R]
 *       Made-up samples: every way a voice's level or source changes (starts, the game's volume jumps, stops, moves,
 *       a stream re-anchored, the output not heard and back), each output step against the bound (below); and the
 *       pitch conversion's purity: a sine at several input rates and frequencies, the power outside the sine's own
 *       frequency (aliases, images, noise) in dB below it.
 *   nax_render_bench timeline [--period MS] [--seconds S] [--jitter MS]
 *       The device's pulls (every PERIOD ms) against the game's fields (3-4 lists every 16.68 ms, pushed with up to
 *       JITTER ms of lateness): each field's first list from its push to its hand-off (mean, percentiles, largest),
 *       the lists applied at once (a later field already there), the spacing kept.
 * The click bound (synth): an output sample differs from the one before by at most what the sound itself does (its
 * own largest step, measured with every level fixed) plus the slew of the levels: a level moves by at most full scale
 * in 2 ms (1/96 of full scale a sample at 48 kHz), so its part of a step is at most that times the sample's size. */
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "nax/nax.h"
#include "nax/render.h"

/* (fidelity-1) the output's headroom (nax_rnd_set_headroom): off in the bench unless --headroom on, so its numbers
 * against the recordings and the exact mixer stay those of the sound itself, not of the output's level */
static int s_headroom;
static nax_rnd* bench_create(double rate, nax_rnd_link* link)
{
  nax_rnd* r = nax_rnd_create(rate, link);
  if (r)
    nax_rnd_set_headroom(r, s_headroom);
  return r;
}
#define nax_rnd_create bench_create

#define TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
#define PI 3.14159265358979323846
enum
{
  MAIN_SIZE = 32u << 20,
  PB_BASE = 0x80164D60u,
  PB_STRIDE = 0xEC,
};

static double now_s(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

/* ---- a WAV (float in, 16-bit out) ---- */
static FILE* wav_open(const char* path, int rate)
{
  FILE* f = fopen(path, "wb");
  if (!f)
    return NULL;
  uint8_t h[44] = {0};
  fwrite(h, 1, 44, f);
  (void)rate;
  return f;
}
static void wav_close(FILE* f, int rate, uint32_t frames)
{
  uint8_t h[44];
  const uint32_t data = frames * 4;
  memcpy(h, "RIFF", 4);
#define P32(o, x) (h[o] = (uint8_t)(x), h[o + 1] = (uint8_t)((x) >> 8), h[o + 2] = (uint8_t)((x) >> 16), h[o + 3] = (uint8_t)((x) >> 24))
#define P16(o, x) (h[o] = (uint8_t)(x), h[o + 1] = (uint8_t)((x) >> 8))
  P32(4, 36 + data);
  memcpy(h + 8, "WAVEfmt ", 8);
  P32(16, 16u), P16(20, 1u), P16(22, 2u), P32(24, (uint32_t)rate), P32(28, (uint32_t)rate * 4u), P16(32, 4u), P16(34, 16u);
  memcpy(h + 36, "data", 4);
  P32(40, data);
  fseek(f, 0, SEEK_SET);
  fwrite(h, 1, 44, f);
  fclose(f);
}
static void wav_put(FILE* f, const float* lr, int frames)
{
  for (int i = 0; i < 2 * frames; i++)
  {
    float v = lr[i] * 32767.0f;
    v = v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v;
    const int16_t s = (int16_t)lrintf(v);
    fwrite(&s, 2, 1, f);
  }
}

/* ---- the crackle detector (an output rate over 60 kHz): what is above 26 kHz, where nothing of the game's sound
 * is (its sources end at 16-22 kHz and the conversion's low-pass stops under them), per 10 ms block of the left
 * channel; a discontinuity or a hard bend shows there as a broadband burst ---- */
typedef struct bq bq;
static void bq_make(bq* q, int high, double f, double rate);
static double bq_run(bq* q, double x);
typedef struct hfdet
{
  int on, blk_len, blk_n;
  struct bqs { double b0, b1, b2, a1, a2, z1, z2; } hp[3];
  double e, peak_e;
  uint64_t blocks, over60, over80, lim_before;
  struct { double t, db; uint64_t lim; } worst[8];
} hfdet;
static void hf_init(hfdet* d, double rate)
{
  memset(d, 0, sizeof *d);
  d->on = rate > 60000;
  if (!d->on)
    return;
  for (int k = 0; k < 3; k++)
    bq_make((bq*)&d->hp[k], 1, 26000.0, rate);
  d->blk_len = (int)(0.01 * rate);
}
static void hf_put(hfdet* d, const float* lr, int n, double t, uint64_t lim)
{
  for (int i = 0; i < n; i++)
  {
    double y = lr[2 * i];
    for (int k = 0; k < 3; k++)
      y = bq_run((bq*)&d->hp[k], y);
    d->e += y * y;
    if (++d->blk_n == d->blk_len)
    {
      const double db = 10 * log10(d->e / d->blk_len + 1e-30);
      d->blocks++;
      d->over60 += db > -60, d->over80 += db > -80;
      int at = -1;
      for (int w = 0; w < 8; w++)
        if (d->worst[w].db == 0 || db > d->worst[w].db)
        {
          at = w;
          break;
        }
      if (at >= 0 && db > -120)
      {
        memmove(&d->worst[at + 1], &d->worst[at], sizeof d->worst[0] * (size_t)(7 - at));
        d->worst[at].t = t, d->worst[at].db = db, d->worst[at].lim = lim - d->lim_before;
      }
      d->lim_before = lim;
      d->e = 0, d->blk_n = 0;
    }
  }
}
static void hf_say(const hfdet* d)
{
  printf("  above 26 kHz, per 10 ms block: %" PRIu64 " blocks, %" PRIu64 " over -80 dBFS, %" PRIu64 " over -60 dBFS; "
         "the loudest:\n", d->blocks, d->over80, d->over60);
  for (int w = 0; w < 8 && d->worst[w].db != 0; w++)
    printf("    at %.2f s: %.1f dBFS (limiter samples since the block before: %" PRIu64 ")\n", d->worst[w].t,
           d->worst[w].db, d->worst[w].lim);
}

/* ---- band levels per second (RBJ biquads: two 2nd-order sections each side) ---- */
typedef struct bq
{
  double b0, b1, b2, a1, a2, z1, z2;
} bq;
static void bq_make(bq* q, int high, double f, double rate)
{
  const double w = 2 * PI * f / rate, c = cos(w), al = sin(w) / (2 * 0.7071);
  const double a0 = 1 + al;
  memset(q, 0, sizeof *q);
  if (high)
    q->b0 = (1 + c) / 2 / a0, q->b1 = -(1 + c) / a0, q->b2 = (1 + c) / 2 / a0;
  else
    q->b0 = (1 - c) / 2 / a0, q->b1 = (1 - c) / a0, q->b2 = (1 - c) / 2 / a0;
  q->a1 = -2 * c / a0, q->a2 = (1 - al) / a0;
}
static double bq_run(bq* q, double x)
{
  const double y = q->b0 * x + q->z1;
  q->z1 = q->b1 * x - q->a1 * y + q->z2;
  q->z2 = q->b2 * x - q->a2 * y;
  return y;
}
enum
{
  BANDS = 4
};
static const double k_edges[BANDS + 1] = {0, 250, 2000, 8000, 15000};
/* (12-06) the same bands also by spectrum, which does not depend on the rate: the biquads above are made per rate by the
 * bilinear transform, so a 32 kHz signal's 8-15 kHz band (15 kHz is 0.94 of its Nyquist) and a 48 kHz signal's are
 * not weighed alike. Blocks of a tenth of a second (zero-padded to FFT_N), a Hann window, |X|^2 summed over the bins of
 * each band (Parseval, the window's power divided out); FINE bins of 500 Hz up to 16 kHz summed over the whole run for
 * the shape. (sound-5, 12-06: the blocks were 4096 samples whatever the rate, 85 ms at 48 kHz and 128 ms at 32 kHz,
 * each counted in the second it ended in: where sound starts and stops (the menus) the two sides' seconds held
 * different stretches, and the mean over the seconds where the exact side is loud leaned 0.3-0.5 dB toward it: the
 * "menus' level fault" was that. Now the blocks are the same time at both rates and end on the seconds.) */
enum
{
  FFT_N = 8192, /* (a block of a tenth of a second at the signal's rate, zero-padded to this) */
  FINE = 32,
};
typedef struct levels
{
  double rate;
  bq lo[BANDS][2], hi[BANDS][2];
  double sq[BANDS];
  long n, per_s;
  int secs;
  double db[4096][BANDS];
  double blk[FFT_N];
  int bn, fblocks;
  double fsq[BANDS], fine[FINE];
  long fine_blocks;
  double tot[BANDS]; /* (the whole run's power per band, by spectrum: no per-second alignment) */
  double fdb[4096][BANDS];
} levels;
static void levels_init(levels* L, double rate)
{
  memset(L, 0, sizeof *L);
  L->rate = rate;
  L->per_s = (long)rate;
  for (int b = 0; b < BANDS; b++)
    for (int k = 0; k < 2; k++)
    {
      bq_make(&L->lo[b][k], 0, k_edges[b + 1], rate);
      bq_make(&L->hi[b][k], 1, k_edges[b] > 0 ? k_edges[b] : 1.0, rate);
    }
}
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
      t = im[i], im[i] = im[j], im[j] = t;
    }
  }
  for (int len = 2; len <= n; len <<= 1)
  {
    const double a = -2 * PI / len;
    for (int i = 0; i < n; i += len)
      for (int k = 0; k < len / 2; k++)
      {
        const double c = cos(a * k), s = sin(a * k);
        const double xr = re[i + k + len / 2] * c - im[i + k + len / 2] * s;
        const double xi = re[i + k + len / 2] * s + im[i + k + len / 2] * c;
        re[i + k + len / 2] = re[i + k] - xr, im[i + k + len / 2] = im[i + k] - xi;
        re[i + k] += xr, im[i + k] += xi;
      }
  }
}
static void levels_block(levels* L)
{
  /* (the block: the last tenth of a second, or what of it the second holds; a Hann window of its own length; the
   * window's power over that length divided out: the block's mean power by band, Parseval) */
  static double re[FFT_N], im[FFT_N];
  const int m = L->bn;
  if (m < 64)
    return;
  double wp = 0;
  for (int i = 0; i < FFT_N; i++)
  {
    const double w = i < m ? 0.5 - 0.5 * cos(2 * PI * (i + 0.5) / m) : 0.0;
    re[i] = i < m ? L->blk[i] * w : 0.0, im[i] = 0, wp += w * w;
  }
  fft(re, im, FFT_N);
  for (int k = 0; k <= FFT_N / 2; k++)
  {
    const double f = (double)k * L->rate / FFT_N;
    const double p = (k == 0 || k == FFT_N / 2 ? 1.0 : 2.0) * (re[k] * re[k] + im[k] * im[k]) / (FFT_N * wp);
    for (int b = 0; b < BANDS; b++)
      if (f >= k_edges[b] && f < k_edges[b + 1])
        L->fsq[b] += p, L->tot[b] += p;
    if (f < FINE * 500.0)
      L->fine[(int)(f / 500.0)] += p;
  }
  L->fblocks++, L->fine_blocks++;
}
static void levels_put(levels* L, double mono)
{
  L->blk[L->bn++] = mono;
  if (L->bn == L->per_s / 10 || L->n + 1 == L->per_s)
    levels_block(L), L->bn = 0;
  for (int b = 0; b < BANDS; b++)
  {
    double y = mono;
    for (int k = 0; k < 2; k++)
    {
      y = bq_run(&L->lo[b][k], y);
      if (b > 0)
        y = bq_run(&L->hi[b][k], y);
    }
    L->sq[b] += y * y;
  }
  if (++L->n == L->per_s)
  {
    if (L->secs < 4096)
      for (int b = 0; b < BANDS; b++)
      {
        L->db[L->secs][b] = 10 * log10(L->sq[b] / (double)L->n + 1e-12);
        L->fdb[L->secs][b] = L->fblocks ? 10 * log10(L->fsq[b] / L->fblocks + 1e-12) : -120;
      }
    memset(L->fsq, 0, sizeof L->fsq), L->fblocks = 0;
    L->secs++;
    L->n = 0;
    memset(L->sq, 0, sizeof L->sq);
  }
}

/* ================================================================================================ corpus */
static uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }

static int mask_bit(const uint32_t m[4], int w) { return (int)(m[w >> 5] >> (w & 31) & 1u); }
static int s_conv;           /* --conv console: the renderer's voices in the console's character (else the clean sinc) */
static const char* s_class;  /* --class all|stream|nostream|adpcm|adpcm:RATE|pcm: only those voices, against the exact mixer */

/* the voices by kind: a stream (a looped PCM16 voice: the music), ADPCM by the rate it starts at (the ratio at the AI's
 * rate; a sample played at its own pitch starts at its own rate), other PCM */
static const int k_rates[] = {8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000};
enum { N_RATES = (int)(sizeof k_rates / sizeof k_rates[0]) };
typedef struct vclass
{
  int kind;  /* 0 none, 1 stream, 2 ADPCM, 3 other PCM */
  int rate;  /* (ADPCM) the bucket's rate, 0 another (pitched) */
} vclass;
static vclass class_of(const uint16_t* pb)
{
  vclass c = {0, 0};
  if (pb[NAX_PB_FORMAT] == 0x0A && pb[NAX_PB_LOOPING] == 1)
    c.kind = 1;
  else if (pb[NAX_PB_FORMAT] == 0x00)
  {
    c.kind = 2;
    const double hz = (double)((uint32_t)pb[NAX_PB_SRC] << 16 | pb[NAX_PB_SRC + 1]) / 65536.0 * NAX_AI_RATE;
    for (int i = 0; i < N_RATES; i++)
      if (fabs(hz - k_rates[i]) < 0.015 * k_rates[i])
        c.rate = k_rates[i];
  }
  else
    c.kind = 3;
  return c;
}
static int s_voice = -1; /* --voice N: only that voice (0-63), against the exact mixer with only it */
/* (surround-1) --surround off|speakers|headphones and --channels N: the renderer under test made so, with a second
 * renderer beside it as today's (2 channels, surround off) on the same lists; --place none|behind|side|around: every
 * voice of the recording given a direction (the recordings have none: a synthetic placement, the worst case), "around"
 * each voice its own direction turning once in 5 s */
static int s_sur = -1, s_ch = 2, s_place;
static int class_wanted(vclass c)
{
  if (!s_class || !strcmp(s_class, "all"))
    return 1;
  if (!strcmp(s_class, "stream"))
    return c.kind == 1;
  if (!strcmp(s_class, "nostream")) /* (crackle-1: the game's music off: every voice but the streams) */
    return c.kind != 1;
  if (!strcmp(s_class, "pcm"))
    return c.kind == 3;
  if (!strncmp(s_class, "adpcm", 5))
    return c.kind == 2 && (s_class[5] != ':' || atoi(s_class + 6) == c.rate);
  return 0;
}
typedef struct xstate
{
  vclass cls[NAX_RND_VOICES];
  int running[NAX_RND_VOICES];
  struct { uint32_t addr; int32_t g; } *gains;
  int n_gain;
} xstate;
static int32_t x_gain(void* user, uint32_t pb_addr, const uint16_t pb[NAX_PB_WORDS])
{
  (void)pb;
  const xstate* x = (const xstate*)user;
  const uint32_t v = (pb_addr - PB_BASE) / PB_STRIDE;
  if (v >= NAX_RND_VOICES || !class_wanted(x->cls[v]) || (s_voice >= 0 && (int)v != s_voice))
    return 0;
  for (int g = 0; g < x->n_gain; g++)
    if ((x->gains[g].addr & (MAIN_SIZE - 1)) == (pb_addr & (MAIN_SIZE - 1)))
      return x->gains[g].g;
  return 32768;
}
static uint8_t* x_map(void* user, uint32_t addr, uint32_t size)
{
  const uint32_t a = addr & (MAIN_SIZE - 1);
  return a + (uint64_t)size <= MAIN_SIZE ? (uint8_t*)user + a : NULL;
}

/* A - B by spectrum: per band, the mean over the seconds where B's band is above -70 dBFS; then (NAX_RB_FINE) the
 * whole run's 500 Hz bins, A - B */
static void spectrum_cmp(const char* what, const levels* A, const levels* B)
{
  const int secs = A->secs < B->secs ? A->secs : B->secs;
  printf("  %s, by spectrum (rate-independent), dB:\n", what);
  for (int b = 0; b < BANDS; b++)
  {
    double sum = 0;
    int n = 0;
    for (int s = 0; s < secs && s < 4096; s++)
      if (B->fdb[s][b] > -70)
        sum += A->fdb[s][b] - B->fdb[s][b], n++;
    printf("    %5.0f-%5.0f Hz: mean %+6.2f dB over %d s\n", k_edges[b], k_edges[b + 1], n ? sum / n : 0.0, n);
  }
  /* (the whole run's power per band: the per-second means above weigh the seconds alike and attribute each FFT block
   * to the second it ends in, which differs between rates where the sound starts and stops; this does not) */
  printf("    whole run:");
  for (int b = 0; b < BANDS; b++)
    printf(" %+6.2f", 10 * log10((A->tot[b] / (A->fine_blocks ? A->fine_blocks : 1) + 1e-30) /
                                 (B->tot[b] / (B->fine_blocks ? B->fine_blocks : 1) + 1e-30)));
  printf(" dB (<250 / 250-2k / 2-8k / 8-15k)\n");
  if (getenv("NAX_RB_FINE"))
    for (int k = 0; k < FINE; k++)
    {
      const double a = A->fine[k] / (A->fine_blocks ? A->fine_blocks : 1), b = B->fine[k] / (B->fine_blocks ? B->fine_blocks : 1);
      printf("    fine %5d-%5d Hz: A %7.1f B %7.1f dBFS, A - B %+6.2f\n", k * 500, k * 500 + 500,
             10 * log10(a + 1e-15), 10 * log10(b + 1e-15), 10 * log10((a + 1e-15) / (b + 1e-15)));
    }
}

/* what the levels weigh: the two channels' mean (the default), or NAX_RB_CHAN=L or R one channel alone (a difference
 * between the channels' timing, an ITD's, shows in the mean as a comb, not in one channel) */
static double chan_mix(double a, double b)
{
  static int c = -1;
  if (c < 0)
  {
    const char* e = getenv("NAX_RB_CHAN");
    c = e && *e == 'L' ? 1 : e && *e == 'R' ? 2 : 0;
  }
  return c == 1 ? a : c == 2 ? b : 0.5 * (a + b);
}

/* (surround-1) a speaker output folded down to stereo as ITU-R BS.775 has it: L = FL + 0.7071 FC + 0.7071 (BL + SL) (the
 * centre and the LFE are silent here); in SDL's channel order (4 FL FR BL BR; 6 FL FR FC LFE BL BR; 8 ... SL SR) */
static void fold_down(const float* in, int nch, float* lr, int n)
{
  const float k = 0.70710678f;
  for (int i = 0; i < n; i++)
  {
    const float* x = in + (size_t)nch * i;
    float l = x[0], r = x[1];
    if (nch == 4)
      l += k * x[2], r += k * x[3];
    else if (nch >= 6)
    {
      l += k * (x[2] + x[4]), r += k * (x[2] + x[5]);
      if (nch == 8)
        l += k * x[6], r += k * x[7];
    }
    lr[2 * i] = l, lr[2 * i + 1] = r;
  }
}
static int16_t place_az(int v, uint64_t list)
{
  switch (s_place)
  {
  case 1: return (int16_t)0x8000;                            /* behind */
  case 2: return (int16_t)((v & 1) ? 0x6000 : -0x6000);     /* 135 degrees, right or left by the voice */
  case 3: return (int16_t)(uint16_t)(v * 0x0400u + (uint32_t)list * 64u); /* around: a turn in 1024 lists */
  case 4: return (int16_t)((v & 1) ? 0x3000 : -0x3000);     /* in front, 67.5 degrees right or left */
  }
  return 0;
}

static int corpus(const char* path, double rate, const char* wav_path, double from_s, const char* rec_wav_path)
{
  FILE* f = strcmp(path, "-") ? fopen(path, "rb") : stdin;
  if (!f)
    return fprintf(stderr, "cannot read %s\n", path), 2;
  setvbuf(f, NULL, _IOFBF, 1u << 22);
  uint8_t head[16];
  if (fread(head, 1, 16, f) != 16 || memcmp(head, "AXREC1", 6))
    return fprintf(stderr, "%s: not an --ax-record file\n", path), 2;
  uint8_t* mainm = (uint8_t*)calloc(1, MAIN_SIZE);
  uint8_t* aram = (uint8_t*)calloc(1, NAX_RND_ARAM);
  uint8_t* wb = (uint8_t*)calloc(1, NAX_RND_VOICES * PB_STRIDE); /* the recorded write-back before, by voice */
  uint8_t* have_wb = (uint8_t*)calloc(1, NAX_RND_VOICES);
  nax_rnd_list* l = (nax_rnd_list*)calloc(1, sizeof *l);
  nax_rnd* r = nax_rnd_create(rate, NULL);
  nax_rnd* ref = NULL;     /* (surround-1) today's renderer beside it */
  uint8_t* aram_ref = NULL; /* (its own ARAM: the renderer may hold a stream's write back) */
  static levels refl;
  if (s_sur >= 0)
  {
    nax_rnd_set_channels(r, s_ch);
    nax_rnd_set_surround(r, s_sur);
    ref = nax_rnd_create(rate, NULL);
    aram_ref = (uint8_t*)calloc(1, NAX_RND_ARAM);
    levels_init(&refl, rate);
  }
  const int nch = nax_rnd_channels(r);
  uint64_t diff_n = 0, diff_all = 0;
  double diff_most = 0, pow_all = 0, pow_ref = 0, pow_front = 0;
  FILE* raw = getenv("NAX_RB_RAW") ? fopen(getenv("NAX_RB_RAW"), "wb") : NULL; /* (the float output, every channel) */
  static levels mine, rec;
  levels_init(&mine, rate);
  levels_init(&rec, NAX_AI_RATE);
  FILE* wav = wav_path ? wav_open(wav_path, (int)rate) : NULL;
  FILE* rec_wav = rec_wav_path ? wav_open(rec_wav_path, 32000) : NULL; /* (the recorded output, the console's 32 kHz) */
  uint64_t rec_written = 0;
  uint32_t mails[64];
  int n_mails = 0, n_gain = 0;
  struct { uint32_t addr; int32_t g; } gains[256];
  int16_t out[NAX_FRAME_SAMPLES * 2];
  int have_out = 0;
  struct { uint32_t addr, len; uint8_t* bytes; } mout[512];
  int n_mout = 0;
  uint64_t lists = 0, written = 0;
  double acc = 0, t_render = 0, frames_total = 0;
  int rec_peak = 0;
  uint64_t comp_lists = 0;
  uint16_t comp_th = 0, comp_rel = 0;
  uint32_t comp_tab = 0;
  uint64_t rec_full = 0;
  static hfdet hf;
  hf_init(&hf, rate);
  nax_rnd_set_conversion(r, s_conv, 1);
  if (ref)
    nax_rnd_set_conversion(ref, s_conv, 1);
  /* --class: the exact mixer (the console's own mix, the old path) on the same lists with only the chosen voices, its
   * aux returns emptied (the recordings have the game's effects' returns from the whole mix): against the renderer
   * with the same voices */
  static xstate xs;
  uint8_t* aram_x = NULL;
  nax_mixer* mx = NULL;
  static levels xact;
  bq hf16[2];
  double e16 = 0, e_all = 0;
  uint64_t starts_by[4][N_RATES + 1];
  memset(starts_by, 0, sizeof starts_by);
  if (s_class)
  {
    aram_x = (uint8_t*)calloc(1, NAX_RND_ARAM);
    nax_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.bus.user = mainm, cfg.bus.map = x_map, cfg.bus.host_order = 0;
    cfg.aram = aram_x, cfg.aram_size = NAX_RND_ARAM;
    cfg.voice_gain = x_gain, cfg.gain_user = &xs;
    mx = nax_create(&cfg);
    levels_init(&xact, NAX_AI_RATE);
  }
  bq_make(&hf16[0], 1, 16000.0, rate), bq_make(&hf16[1], 1, 16000.0, rate);
  float* buf = (float*)malloc(sizeof(float) * 8 * 4096);
  float* lr = (float*)malloc(sizeof(float) * 2 * 4096);  /* (the output as stereo: folded down from speakers) */
  float* rbuf = (float*)malloc(sizeof(float) * 2 * 4096); /* (today's) */
  uint32_t h[4];
  while (fread(h, 4, 4, f) == 4)
  {
    const uint32_t tag = h[0], a = h[2], len = h[3];
    if (tag == TAG('A', 'R', 'A', 'M') || tag == TAG('A', 'R', 'A', 'W'))
    {
      if ((uint64_t)a + len > NAX_RND_ARAM)
        return fprintf(stderr, "bad ARAM record\n"), 2;
      if (tag == TAG('A', 'R', 'A', 'M'))
      {
        if (fread(aram + a, 1, len, f) != len)
          return fprintf(stderr, "bad ARAM record\n"), 2;
        if (aram_x)
          memcpy(aram_x + a, aram + a, len);
        if (aram_ref)
          memcpy(aram_ref + a, aram + a, len);
      }
      else
      { /* (the game's writes since the list before: through the renderer, which may hold a stream's back) */
        static uint8_t* wbuf;
        static uint32_t wcap;
        if (len > wcap)
          wbuf = (uint8_t*)realloc(wbuf, len), wcap = len;
        if (fread(wbuf, 1, len, f) != len)
          return fprintf(stderr, "bad ARAW record\n"), 2;
        nax_rnd_aram_write(r, aram, a, wbuf, len);
        if (ref)
          nax_rnd_aram_write(ref, aram_ref, a, wbuf, len);
        if (aram_x)
          memcpy(aram_x + a, wbuf, len);
      }
    }
    else if (tag == TAG('M', 'R', 'I', 'N'))
    {
      const uint32_t m = a & (MAIN_SIZE - 1);
      if ((uint64_t)m + len > MAIN_SIZE || fread(mainm + m, 1, len, f) != len)
        return fprintf(stderr, "bad MRIN record\n"), 2;
    }
    else if (tag == TAG('M', 'O', 'U', 'T'))
    {
      uint8_t* p = (uint8_t*)malloc(len);
      if (fread(p, 1, len, f) != len)
        break;
      if (n_mout < 512)
        mout[n_mout].addr = a, mout[n_mout].len = len, mout[n_mout].bytes = p, n_mout++;
      else
        free(p);
    }
    else if (tag == TAG('M', 'A', 'I', 'L'))
    {
      if (n_mails < 64)
        mails[n_mails++] = a;
    }
    else if (tag == TAG('G', 'A', 'I', 'N'))
    {
      int32_t g = 32768;
      if (len != 4 || fread(&g, 4, 1, f) != 1)
        break;
      if (n_gain < 256)
        gains[n_gain].addr = a, gains[n_gain].g = g, n_gain++;
    }
    else if (tag == TAG('O', 'U', 'T', ' '))
    {
      if (len != sizeof out || fread(out, 1, len, f) != len)
        break;
      have_out = 1;
    }
    else if (tag == TAG('L', 'E', 'N', 'D'))
    {
      /* the record: every PB of the chain (the game's 64 voices at PB_BASE) */
      memset(l, 0, offsetof(nax_rnd_list, v));
      l->number = lists, l->burst = lists / 3, l->heard = 1;
      int has_list = 0;
      uint16_t xw[0x300];
      size_t xn = 0;
      for (int i = 0; i + 1 < n_mails; i++)
        if ((mails[i] >> 16) == 0xBABE)
        {
          has_list = 1;
          const uint32_t la = mails[i + 1] & (MAIN_SIZE - 1), lb = mails[i] & 0xFFFFu;
          uint16_t lw[0x300];
          size_t nw = lb / 2 < 0x300 ? lb / 2 : 0x300;
          for (size_t k = 0; k < nw; k++)
            lw[k] = be16(mainm + ((la + 2 * k) & (MAIN_SIZE - 1)));
          if (mx && nw <= sizeof xw / sizeof xw[0])
            memcpy(xw, lw, nw * 2), xn = nw;
          uint16_t th, rel;
          uint32_t tab;
          if (nax_list_compressor(lw, nw, &th, &rel, &tab))
            comp_lists++, comp_th = th, comp_rel = rel, comp_tab = tab;
        }
      for (int v = 0; has_list && v < NAX_RND_VOICES; v++)
      {
        const uint8_t* p = mainm + ((PB_BASE + (uint32_t)v * PB_STRIDE) & (MAIN_SIZE - 1));
        nax_rnd_voice_in* e = &l->v[l->n];
        memset(e->mask, 0, sizeof e->mask);
        int any = 0;
        for (int w = 0; w < NAX_RND_PB_WORDS; w++)
        {
          e->pb[w] = be16(p + 2 * w);
          if (!have_wb[v] || e->pb[w] != be16(wb + v * PB_STRIDE + 2 * w))
            e->mask[w >> 5] |= 1u << (w & 31), any = 1;
        }
        { /* (the voice's kind, taken at its start) */
          const int run = e->pb[7] == 1;
          const int moved = mask_bit(e->mask, NAX_PB_CUR_HI) || mask_bit(e->mask, NAX_PB_CUR_HI + 1);
          if (run && (!xs.running[v] || moved))
          {
            xs.cls[v] = class_of(e->pb);
            int b = N_RATES;
            for (int i = 0; i < N_RATES; i++)
              if (xs.cls[v].rate == k_rates[i])
                b = i;
            starts_by[xs.cls[v].kind][xs.cls[v].kind == 2 ? b : 0]++;
          }
          xs.running[v] = run;
        }
        if (getenv("NAX_RB_MC") && e->pb[7] == 1 && e->pb[NAX_PB_VE])
        { /* (the routing census: each running voice's mixerCtrl and its surround volumes, per list) */
          static struct { uint16_t mc; uint64_t lists, vmask; double s_main, s_a, s_b, l, r; } mcs[64];
          static int n_mcs;
          static uint64_t said_at;
          int k = 0;
          while (k < n_mcs && mcs[k].mc != e->pb[NAX_PB_MIXER_CONTROL])
            k++;
          if (k == n_mcs && n_mcs < 64)
            mcs[n_mcs++].mc = e->pb[NAX_PB_MIXER_CONTROL];
          if (k < 64)
            mcs[k].lists++, mcs[k].l += e->pb[9], mcs[k].r += e->pb[11], mcs[k].s_main += e->pb[23],
                mcs[k].s_a += e->pb[25], mcs[k].s_b += e->pb[21], mcs[k].vmask |= 1ull << v;
          if (lists >= said_at + 4000)
          {
            said_at = lists;
            printf("mc census at list %" PRIu64 ":\n", lists);
            for (int q = 0; q < n_mcs; q++)
              printf("  mc %04X: %" PRIu64 " voice-lists, mean vol L %.0f R %.0f main S %.0f aux A S %.0f aux B S %.0f; "
                     "voices %016" PRIx64 "\n", mcs[q].mc, mcs[q].lists, mcs[q].l / mcs[q].lists, mcs[q].r / mcs[q].lists,
                     mcs[q].s_main / mcs[q].lists, mcs[q].s_a / mcs[q].lists, mcs[q].s_b / mcs[q].lists, mcs[q].vmask);
          }
        }
        if (e->pb[7] != 1 && !any)
          continue;
        static int dbg_n;
        if (getenv("NAX_RB_DEBUG") && lists > 50 && e->pb[7] == 1 && dbg_n++ < 6)
        {
          printf("list %" PRIu64 " voice %d written:", lists, v);
          for (int w = 0; w < NAX_RND_PB_WORDS; w++)
            if (e->mask[w >> 5] >> (w & 31) & 1)
              printf(" %d(%04X<-%04X)", w, e->pb[w], have_wb[v] ? be16(wb + v * PB_STRIDE + 2 * w) : 0);
          fflush(stdout);
          printf("\n");
        }
        e->voice = (uint8_t)v;
        e->placed = 0, e->az = e->el = 0, e->src = 0, e->dist = 0;
        if (s_place) /* (six sources: voice v belongs to source v mod 6) */
          e->placed = 1, e->az = place_az(v % 6, lists), e->src = (uint16_t)(1 + v % 6), e->dist = 100.0f;
        e->gain = 32768;
        for (int g = 0; g < n_gain; g++)
          if ((gains[g].addr & (MAIN_SIZE - 1)) == ((PB_BASE + (uint32_t)v * PB_STRIDE) & (MAIN_SIZE - 1)))
            e->gain = gains[g].g;
        if ((s_class && !class_wanted(xs.cls[v])) || (s_voice >= 0 && (int)v != s_voice))
          e->gain = 0;
        l->n++;
      }
      if (has_list)
      {
        const double t0 = now_s();
        nax_rnd_apply(r, l, aram);
        acc += nax_rnd_list_frames(r);
        const int n = (int)acc;
        acc -= n;
        nax_rnd_render(r, buf, n);
        t_render += now_s() - t0;
        frames_total += n;
        if (raw)
          fwrite(buf, sizeof(float) * (size_t)nch, (size_t)n, raw);
        if (nch > 2)
          fold_down(buf, nch, lr, n);
        else
          memcpy(lr, buf, sizeof(float) * 2 * (size_t)n);
        if (ref)
        { /* today's on the same list: the stereo (or the front pair) against it sample for sample, and the power */
          nax_rnd_apply(ref, l, aram_ref);
          nax_rnd_render(ref, rbuf, n);
          for (int i = 0; i < n; i++)
            for (int c = 0; c < 2; c++)
            {
              const double d = fabs((double)buf[(size_t)nch * i + c] - rbuf[2 * i + c]);
              diff_n += d != 0, diff_all++;
              diff_most = d > diff_most ? d : diff_most;
              pow_ref += (double)rbuf[2 * i + c] * rbuf[2 * i + c];
              pow_front += (double)buf[(size_t)nch * i + c] * buf[(size_t)nch * i + c];
            }
          for (int i = 0; i < n * nch; i++)
            pow_all += (double)buf[i] * buf[i];
          for (int i = 0; i < n; i++)
            levels_put(&refl, chan_mix(rbuf[2 * i], rbuf[2 * i + 1]));
        }
        if (wav && (double)lists * 0.005 >= from_s)
          wav_put(wav, lr, n), written += (uint64_t)n;
        if (hf.on)
          hf_put(&hf, lr, n, (double)lists * 0.005, nax_rnd_counts_now(r).limiter_samples);
        for (int i = 0; i < n; i++)
        {
          const double mono = 0.5 * (lr[2 * i] + lr[2 * i + 1]);
          const double y = bq_run(&hf16[1], bq_run(&hf16[0], mono));
          e16 += y * y, e_all += mono * mono;
        }
        if (mx && xn)
        { /* the exact mixer, its aux returns emptied first */
          uint32_t send[2], ret[2];
          nax_list_aux(xw, xn, send, ret);
          for (int a2 = 0; a2 < 2; a2++)
            if (ret[a2])
            {
              uint8_t* q = x_map(mainm, ret[a2], 3 * 640);
              if (q)
                memset(q, 0, 3 * 640);
            }
          xs.gains = (void*)gains, xs.n_gain = n_gain;
          nax_run_words(mx, xw, xn);
          const int16_t* xo = nax_output(mx);
          for (int i = 0; i < NAX_FRAME_SAMPLES; i++)
            levels_put(&xact, chan_mix(xo[2 * i], xo[2 * i + 1]) / 32768.0);
        }
        if (have_out)
          for (int i = 0; i < 2 * NAX_FRAME_SAMPLES; i++)
          {
            const int a = out[i] < 0 ? -out[i] : out[i];
            rec_peak = a > rec_peak ? a : rec_peak;
            rec_full += a >= 32767;
          }
        for (int i = 0; i < n; i++)
          levels_put(&mine, chan_mix(lr[2 * i], lr[2 * i + 1]));
        if (have_out)
          for (int i = 0; i < NAX_FRAME_SAMPLES; i++)
            levels_put(&rec, chan_mix(out[2 * i], out[2 * i + 1]) / 32768.0);
        if (have_out && rec_wav && (double)lists * 0.005 >= from_s)
        {
          float fo[2 * NAX_FRAME_SAMPLES];
          for (int i = 0; i < 2 * NAX_FRAME_SAMPLES; i++)
            fo[i] = (float)out[i] / 32768.0f;
          wav_put(rec_wav, fo, NAX_FRAME_SAMPLES), rec_written += NAX_FRAME_SAMPLES;
        }
        lists++;
      }
      /* the recorded write-back: the next list's "written by the CPU" is what differs from it */
      for (int i = 0; i < n_mout; i++)
      {
        memcpy(mainm + (mout[i].addr & (MAIN_SIZE - 1)), mout[i].bytes, mout[i].len);
        free(mout[i].bytes);
      }
      if (has_list)
        for (int v = 0; v < NAX_RND_VOICES; v++)
        { /* (every PB as written back: the mixer writes back each PB of its chain; the others stay as they were) */
          memcpy(wb + v * PB_STRIDE, mainm + ((PB_BASE + (uint32_t)v * PB_STRIDE) & (MAIN_SIZE - 1)), 208);
          have_wb[v] = 1;
        }
      n_mout = 0, n_mails = 0, n_gain = 0, have_out = 0;
    }
    else
      return fprintf(stderr, "unknown record %08X\n", tag), 2;
  }
  if (wav)
    wav_close(wav, (int)rate, (uint32_t)written);
  if (rec_wav)
    wav_close(rec_wav, 32000, (uint32_t)rec_written);
  const nax_rnd_counts c = nax_rnd_counts_now(r);
  printf("%s: lists %" PRIu64 " (%.1f s), rendered at %.0f Hz: %.2f us a list, %.3f ms a second of sound (one thread)\n",
         path, lists, (double)lists * 0.005, rate, 1e6 * t_render / (double)(lists ? lists : 1),
         1e3 * t_render / (frames_total / rate + 1e-9));
  printf("  starts %" PRIu64 ", stops %" PRIu64 ", joined running %" PRIu64 ", streams re-anchored %" PRIu64
         ", ghosts stolen %" PRIu64 ", limiter samples %" PRIu64 "\n",
         c.starts, c.stops, c.joins, c.reanchored, c.ghosts_stolen, c.limiter_samples);
  printf("  the output's discontinuities (crackle-1's count): %" PRIu64 ", the largest %.4f at %.3f s\n", c.crackles,
         (double)c.crackle_most, (double)c.crackle_most_frame / NAX_RND_MIX_RATE);
  printf("  the console's compressor as the renderer applies it: %" PRIu64 " falls (-4 dB over a list, +0.4 dB a list "
         "back), the mix under it %.2f s of %.1f s (%.2f%%)\n", c.compressor_hits, (double)c.compressor_frames / NAX_RND_MIX_RATE,
         (double)lists * 0.005, 100.0 * (double)c.compressor_frames / NAX_RND_MIX_RATE / ((double)lists * 0.005 + 1e-9));
  printf("  the streams' refills: %" PRIu64 " writes, at %.1f .. %.1f ms from the game's place (the longest %.1f ms); landing "
         "where we had read already %" PRIu64 " (%.2f ms at most); held back %" PRIu64 " (no room %" PRIu64 ")\n",
         c.stream_writes, c.stream_write_rel_lo_ms, c.stream_write_rel_hi_ms, c.stream_write_len_ms, c.stream_stale,
         c.stream_stale_most_ms, c.stream_held, c.stream_held_full);
  printf("  peaks: the renderer's mix before its limiter %.3f (%.1f dBFS); the recorded output %d (%.1f dBFS), %" PRIu64
         " samples at full scale\n", c.peak, 20 * log10(c.peak + 1e-12), rec_peak, 20 * log10(rec_peak / 32768.0 + 1e-12),
         rec_full);
  printf("  the headroom by stage (fidelity-1; the largest sample, frames over full scale in moments, over 0.9):");
  for (int st = 0; st < NAX_RND_HEAD_STAGES; st++)
    printf(" %s %.3f %" PRIu64 "/%" PRIu64 "/%" PRIu64, (const char*[]){"game", "acou", "comp", "placed", "conv"}[st],
           (double)c.head[st].peak, c.head[st].over, c.head[st].moments, c.head[st].over09);
  printf("\n");
  if (hf.on)
    hf_say(&hf);
  printf("  the console's compressor (command 18) in %" PRIu64 " lists: threshold %u, release %u, table at %08X\n",
         comp_lists, comp_th, comp_rel, comp_tab);
  if (comp_lists && getenv("NAX_RB_COMP"))
    for (unsigned rmp = 0; rmp < (unsigned)comp_rel + 12u && rmp < 64; rmp++)
    {
      const uint8_t* g = mainm + ((comp_tab + rmp * 320u) & (MAIN_SIZE - 1));
      int any = 0;
      for (int i = 0; i < 160; i++)
        any |= be16(g + 2 * i) != 0;
      if (any)
        printf("    ramp %2u: gains at 0, 40, 80, 120, 159: %5u %5u %5u %5u %5u\n", rmp, be16(g), be16(g + 80),
               be16(g + 160), be16(g + 240), be16(g + 318));
    }
  const int secs = mine.secs < rec.secs ? mine.secs : rec.secs;
  double sum[BANDS] = {0}, most[BANDS] = {0};
  int n_s[BANDS] = {0};
  printf("  level per band, renderer - recorded, dB (seconds where the recorded band is above -70 dBFS):\n");
  for (int s = 0; s < secs && s < 4096; s++)
    for (int b = 0; b < BANDS; b++)
      if (rec.db[s][b] > -70)
      {
        const double d = mine.db[s][b] - rec.db[s][b];
        sum[b] += d, n_s[b]++;
        if (fabs(d) > fabs(most[b]))
          most[b] = d;
      }
  for (int b = 0; b < BANDS; b++)
    printf("    %5.0f-%5.0f Hz: mean %+6.2f dB, largest %+6.2f dB over %d s\n", k_edges[b], k_edges[b + 1],
           n_s[b] ? sum[b] / n_s[b] : 0.0, most[b], n_s[b]);
  printf("  the renderer's output above 16 kHz (what the console's 32 kHz output cannot hold): %.1f dB below its whole "
         "level (the voices' character: %s)\n", 10 * log10(e_all / (e16 + 1e-30)), s_conv ? "the console's" : "the clean sinc");
  spectrum_cmp("renderer - recorded", &mine, &rec);
  if (mx)
  {
    const char* kn[4] = {"none", "streams (looped PCM16)", "ADPCM", "other PCM"};
    printf("  voices started, by kind: streams %" PRIu64 ", other PCM %" PRIu64 "; ADPCM by its rate at its start:",
           starts_by[1][0], starts_by[3][0]);
    for (int i = 0; i <= N_RATES; i++)
      if (starts_by[2][i])
      {
        if (i < N_RATES)
          printf(" %d Hz %" PRIu64 ";", k_rates[i], starts_by[2][i]);
        else
          printf(" another (pitched) %" PRIu64 ";", starts_by[2][i]);
      }
    printf("\n");
    (void)kn;
    double xs_sum[BANDS] = {0}, xs_most[BANDS] = {0};
    int xs_n[BANDS] = {0};
    for (int s = 0; s < secs && s < xact.secs && s < 4096; s++)
      for (int b = 0; b < BANDS; b++)
        if (xact.db[s][b] > -70)
        {
          const double d = mine.db[s][b] - xact.db[s][b];
          xs_sum[b] += d, xs_n[b]++;
          if (fabs(d) > fabs(xs_most[b]))
            xs_most[b] = d;
        }
    printf("  class %s: renderer (%s) - the exact mixer (the console's own mix, these voices, no aux returns), dB "
           "(seconds where the exact band is above -70 dBFS):\n", s_class, s_conv ? "console character" : "clean sinc");
    for (int b = 0; b < BANDS; b++)
      printf("    %5.0f-%5.0f Hz: mean %+6.2f dB, largest %+6.2f dB over %d s\n", k_edges[b], k_edges[b + 1],
             xs_n[b] ? xs_sum[b] / xs_n[b] : 0.0, xs_most[b], xs_n[b]);
    spectrum_cmp("renderer - the exact mixer", &mine, &xact);
    if (getenv("NAX_RB_XSECONDS"))
      for (int s = 0; s < secs && s < xact.secs && s < 4096; s++)
        printf("    s %4d: mine %6.1f %6.1f %6.1f %6.1f  exact %6.1f %6.1f %6.1f %6.1f\n", s, mine.db[s][0], mine.db[s][1],
               mine.db[s][2], mine.db[s][3], xact.db[s][0], xact.db[s][1], xact.db[s][2], xact.db[s][3]);
    spectrum_cmp("the exact mixer - recorded", &xact, &rec);
    nax_destroy(mx);
    free(aram_x);
  }
  if (ref)
  {
    const char* sn[3] = {"off", "speakers", "headphones"};
    const char* pn[5] = {"none", "every voice behind", "every voice at 135 degrees", "every voice turning around",
                         "every voice in front (67.5 degrees)"};
    const int sw = s_sur < 0 ? 0 : s_sur & NAX_SUR_WAY;
    printf("  surround %s%s on %d channels, placement: %s; placed starts %" PRIu64 ", mix frames with something off the "
           "front pair %" PRIu64 "\n", sn[sw <= 2 ? sw : 0], s_sur > 0 && (s_sur & NAX_SUR_NO_AIR) ? " (no air)" : "", nch,
           pn[s_place], c.placed_starts, c.behind_frames);
    printf("  against today's (2 channels, surround off, the same lists): %s pair differs in %" PRIu64 " of %" PRIu64
           " samples, the largest by %.3g (%.1f dBFS)\n", nch > 2 ? "the front" : "the", diff_n, diff_all, diff_most,
           20 * log10(diff_most + 1e-30));
    printf("  power: every channel %+.2f dB, the %s pair %+.2f dB, against today's stereo\n",
           10 * log10((pow_all + 1e-30) / (pow_ref + 1e-30)), nch > 2 ? "front" : "", 10 * log10((pow_front + 1e-30) /
           (pow_ref + 1e-30)));
    spectrum_cmp(nch > 2 ? "the fold-down (ITU) - today's stereo" : "the output - today's stereo", &mine, &refl);
    nax_rnd_destroy(ref);
    free(aram_ref);
  }
  if (raw)
    fclose(raw);
  if (getenv("NAX_RB_SECONDS"))
    for (int s = 0; s < secs && s < 4096; s++)
      printf("    s %4d: mine %6.1f %6.1f %6.1f %6.1f  rec %6.1f %6.1f %6.1f %6.1f\n", s, mine.db[s][0], mine.db[s][1],
             mine.db[s][2], mine.db[s][3], rec.db[s][0], rec.db[s][1], rec.db[s][2], rec.db[s][3]);
  nax_rnd_destroy(r);
  return 0;
}

/* ================================================================================================= synth */
static uint8_t* s_aram;
static void put_be16(uint8_t* p, int16_t v) { p[0] = (uint8_t)((uint16_t)v >> 8), p[1] = (uint8_t)v; }

/* a PCM16 voice's PB: samples at word address `start`..`end`, looped or not, ratio for `in_rate` */
static void pb_pcm16(uint16_t* pb, uint32_t start, uint32_t end, uint32_t cur, int loop, double in_rate, uint16_t vol)
{
  memset(pb, 0, NAX_RND_PB_WORDS * 2);
  pb[NAX_PB_RUNNING] = 1;
  pb[NAX_PB_SRC_TYPE] = 1;
  pb[NAX_PB_MIXER_CONTROL] = 0x0003;
  pb[NAX_PB_MIXER] = vol, pb[NAX_PB_MIXER + 2] = vol;
  pb[NAX_PB_VE] = 0x7FFF;
  pb[NAX_PB_LOOPING] = (uint16_t)loop;
  pb[NAX_PB_FORMAT] = 0x0A;
  pb[NAX_PB_LOOP_HI] = (uint16_t)(start >> 16), pb[NAX_PB_LOOP_HI + 1] = (uint16_t)start;
  pb[NAX_PB_END_HI] = (uint16_t)(end >> 16), pb[NAX_PB_END_HI + 1] = (uint16_t)end;
  pb[NAX_PB_CUR_HI] = (uint16_t)(cur >> 16), pb[NAX_PB_CUR_HI + 1] = (uint16_t)cur;
  pb[NAX_PB_ADPCM + 16] = 0x0800;
  const uint32_t ratio = (uint32_t)lround(in_rate / NAX_AI_RATE * 65536.0);
  pb[NAX_PB_SRC] = (uint16_t)(ratio >> 16), pb[NAX_PB_SRC + 1] = (uint16_t)ratio;
}

/* the 44.1 kHz test loop's place at list k as the control step has it (the game's place in each record: a stream's
 * lead is measured against it) */
static void pb_at_list(uint16_t* pb, long k)
{
  const uint32_t cur = 0x1000u + (uint32_t)((k * 160L * 44100L / 32028L) % 4400L);
  pb[NAX_PB_CUR_HI] = (uint16_t)(cur >> 16), pb[NAX_PB_CUR_HI + 1] = (uint16_t)cur;
}

static void entry(nax_rnd_list* l, int voice, const uint16_t* pb, int all_written)
{
  nax_rnd_voice_in* e = &l->v[l->n++];
  memset(e, 0, sizeof *e);
  e->voice = (uint8_t)voice;
  e->gain = 32768;
  memcpy(e->pb, pb, NAX_RND_PB_WORDS * 2);
  if (all_written)
    memset(e->mask, 0xFF, sizeof e->mask);
}

/* the largest output step over one list's render, left channel */
static double run_list(nax_rnd* r, nax_rnd_list* l, float* buf, float* prev, double* peak)
{
  if (l)
    nax_rnd_apply(r, l, s_aram);
  const int n = (int)lround(nax_rnd_list_frames(r));
  nax_rnd_render(r, buf, n);
  double most = 0;
  for (int i = 0; i < n; i++)
  {
    const double d = fabs((double)buf[2 * i] - *prev);
    most = d > most ? d : most;
    *prev = buf[2 * i];
    *peak = fabs(buf[2 * i]) > *peak ? fabs(buf[2 * i]) : *peak;
  }
  return most;
}

static int synth(double rate)
{
  s_aram = (uint8_t*)calloc(1, NAX_RND_ARAM);
  /* a 441 Hz sine at 44.1 kHz, amplitude 0.5, 4400 samples (44 whole periods: loops clean) at word 0x1000;
   * a 3 kHz sine one-shot of 2000 samples at 22,050 Hz at word 0x8000 */
  const double amp = 0.5;
  for (int i = 0; i < 4400; i++)
    put_be16(s_aram + 2 * (0x1000 + i), (int16_t)lrint(amp * 32767 * sin(2 * PI * 441.0 * i / 44100.0)));
  for (int i = 0; i < 2000; i++)
    put_be16(s_aram + 2 * (0x8000 + i), (int16_t)lrint(amp * 32767 * sin(2 * PI * 3000.0 * i / 22050.0)));
  nax_rnd* r = nax_rnd_create(rate, NULL);
  nax_rnd_set_conversion(r, s_conv, 1);
  nax_rnd_list* l = (nax_rnd_list*)calloc(1, sizeof *l);
  float buf[2 * 4096], prev = 0;
  double peak = 0;
  uint16_t pb[NAX_RND_PB_WORDS];
  /* the sound's own largest step: the sine alone at fixed level (441 Hz at 0.5 x 1.0 x 1.0) */
  const double own441 = 2 * PI * 441.0 / rate * amp, own3k = 2 * PI * 3000.0 / rate * amp;
  const double slew = 1.0 / (0.002 * rate);
  struct { const char* what; double step, bound; } rows[16];
  int nr = 0;
#define ROW(w, s, b) (rows[nr].what = (w), rows[nr].step = (s), rows[nr].bound = (b), nr++)
  /* 1. a start (its own attack: the sine starts at 0) */
  memset(l, 0, sizeof *l), l->heard = 1;
  pb_pcm16(pb, 0x1000, 0x1000 + 4399, 0x1000, 1, 44100, 0x8000);
  entry(l, 0, pb, 1);
  double s = run_list(r, l, buf, &prev, &peak);
  long at = 0;
  for (int k = 0; k < 20; k++)
  {
    memset(l, 0, sizeof *l), l->heard = 1;
    pb_at_list(pb, ++at);
    entry(l, 0, pb, 0);
    const double t = run_list(r, l, buf, &prev, &peak);
    s = t > s ? t : s;
  }
  ROW("a looped voice started, 20 lists", s, own441 * 1.05 + 1e-4);
  /* 2. the game's volume jumps 1.0 -> 0.1 -> 2.0 with no delta (a jump the console would click on) */
  double jump = 0;
  const uint16_t vols[3] = {0x0CCC, 0xFFFF, 0x8000};
  for (int j = 0; j < 3; j++)
    for (int k = 0; k < 10; k++)
    {
      memset(l, 0, sizeof *l), l->heard = 1;
      pb_at_list(pb, ++at);
      pb[NAX_PB_MIXER] = pb[NAX_PB_MIXER + 2] = vols[j];
      entry(l, 0, pb, 0);
      if (k == 0)
        l->v[0].mask[0] |= 1u << NAX_PB_MIXER;
      const double t = run_list(r, l, buf, &prev, &peak);
      jump = t > jump ? t : jump;
    }
  ROW("the game's volume jumps 1.0 -> 0.1 -> 2.0 -> 1.0", jump, own441 * 2.0 * 1.05 + amp * slew * 1.05);
  /* 3. stopped by the game mid-wave */
  memset(l, 0, sizeof *l), l->heard = 1;
  pb[NAX_PB_RUNNING] = 0;
  entry(l, 0, pb, 0);
  l->v[0].mask[0] |= 1u << NAX_PB_RUNNING;
  double st = run_list(r, l, buf, &prev, &peak);
  for (int k = 0; k < 4; k++)
  {
    const double t = run_list(r, NULL, buf, &prev, &peak);
    st = t > st ? t : st;
  }
  ROW("stopped by the game mid-wave (3 ms fade)", st, own441 * 1.05 + amp / (0.003 * rate) * 1.05);
  /* 4. a one-shot that ends on its own (3 kHz at 22,050 Hz: its last sample is not 0) */
  memset(l, 0, sizeof *l), l->heard = 1;
  pb_pcm16(pb, 0x8000, 0x8000 + 1999 - 7, 0x8000, 0, 22050, 0x8000);
  entry(l, 1, pb, 1);
  double os = run_list(r, l, buf, &prev, &peak);
  for (int k = 0; k < 30; k++)
  {
    const double t = run_list(r, NULL, buf, &prev, &peak);
    os = t > os ? t : os;
  }
  ROW("a one-shot played to its end (its own 2 ms depop ramp)", os, own3k * 1.10 + 1e-3);
  /* 5. moved by the game mid-sound (a restart at another place: a crossfade) */
  memset(l, 0, sizeof *l), l->heard = 1;
  pb_pcm16(pb, 0x1000, 0x1000 + 4399, 0x1000, 1, 44100, 0x8000);
  entry(l, 0, pb, 1);
  run_list(r, l, buf, &prev, &peak);
  at = 0;
  for (int k = 0; k < 5; k++)
  {
    memset(l, 0, sizeof *l), l->heard = 1;
    pb_at_list(pb, ++at);
    entry(l, 0, pb, 0);
    run_list(r, l, buf, &prev, &peak);
  }
  memset(l, 0, sizeof *l), l->heard = 1;
  pb[NAX_PB_CUR_HI + 1] = 0x1000 + 1234;
  entry(l, 0, pb, 0);
  l->v[0].mask[1] |= 1u << (NAX_PB_CUR_HI - 32) | 1u << (NAX_PB_CUR_HI + 1 - 32);
  double mv = run_list(r, l, buf, &prev, &peak);
  for (int k = 0; k < 4; k++)
  {
    const double t = run_list(r, NULL, buf, &prev, &peak);
    mv = t > mv ? t : mv;
  }
  ROW("moved by the game (old faded out 3 ms, new at its place)", mv, 2 * own441 * 1.05 + amp + 1e-3);
  /* 6. not heard, then heard again (a fade out, the voices re-anchored and faded in) */
  double nh = 0;
  for (int k = 0; k < 12; k++)
  {
    memset(l, 0, sizeof *l), l->heard = k < 4 || k >= 8;
    pb_at_list(pb, k);
    entry(l, 0, pb, 0);
    const double t = run_list(r, l, buf, &prev, &peak);
    nh = t > nh ? t : nh;
  }
  ROW("not heard for 4 lists, then heard (5 ms fades)", nh, own441 * 1.05 + amp / (0.005 * rate) * 2.1);
  printf("synth: rate %.0f Hz; output steps against the bound (the sound's own step + the levels' slew)\n", rate);
  int bad = 0;
  for (int i = 0; i < nr; i++)
  {
    printf("  %-58s step %.5f, bound %.5f %s\n", rows[i].what, rows[i].step, rows[i].bound,
           rows[i].step <= rows[i].bound ? "ok" : "OVER");
    bad += rows[i].step > rows[i].bound;
  }
  /* the pitch conversion's purity: a full-scale-ish sine of `f` at input rate `in`, 1 s at the output rate; the
   * power at f (a 3-term Blackman-Harris window's DFT bin) against all the rest */
  printf("  the pitch conversion: a sine at an input rate, the power not at its frequency, dB below it\n");
  static const struct { double in, f; } cases[] = {{44100, 1000}, {44100, 10000}, {44100, 18000}, {44100, 20000},
                                                    {22050, 3000}, {22050, 9000}, {9828, 4000}, {32000, 15000},
                                                    {96000, 5000}, {96000, 30000}, {120000, 14000}};
  const int N = (int)rate; /* 1 s */
  float* y = (float*)malloc(sizeof(float) * 2 * (size_t)N);
  for (size_t ci = 0; ci < sizeof cases / sizeof cases[0]; ci++)
  {
    const double in = cases[ci].in, fr = cases[ci].f;
    const int len = (int)(in * 1.5);
    for (int i = 0; i < len; i++)
      put_be16(s_aram + 2 * (0x20000 + i), (int16_t)lrint(0.5 * 32767 * sin(2 * PI * fr * i / in)));
    nax_rnd* q = nax_rnd_create(rate, NULL);
    nax_rnd_set_conversion(q, s_conv, 1);
    memset(l, 0, sizeof *l), l->heard = 1;
    pb_pcm16(pb, 0x20000, 0x20000 + (uint32_t)len - 1, 0x20000, 0, in > NAX_AI_RATE * 3.99 ? NAX_AI_RATE * 3.99 : in, 0x8000);
    entry(l, 0, pb, 1);
    nax_rnd_apply(q, l, s_aram);
    nax_rnd_render(q, y, (int)(0.1 * rate)); /* (past the start) */
    nax_rnd_render(q, y, N);
    /* the expected frequency at the output: the console's pitch (ratio x AI rate) */
    const uint32_t ratio = ((uint32_t)pb[NAX_PB_SRC] << 16) | pb[NAX_PB_SRC + 1];
    const double played = (double)ratio / 65536.0 * NAX_AI_RATE, fo = fr * played / in;
    double total = 0, at = 0;
    /* window, then the power within +-4 bins of fo (the window's main lobe) against all */
    double* re = (double*)calloc((size_t)N, sizeof(double));
    for (int i = 0; i < N; i++)
    {
      const double w = 0.42323 - 0.49755 * cos(2 * PI * i / N) + 0.07922 * cos(4 * PI * i / N);
      re[i] = y[2 * i] * w;
      total += re[i] * re[i];
    }
    /* power near fo by direct DFT of the bins fo-4..fo+4 (Parseval: total = sum of all bins / N) */
    const int b0 = (int)lround(fo);
    for (int bin = b0 - 4; bin <= b0 + 4; bin++)
    {
      double cr = 0, cs = 0;
      for (int i = 0; i < N; i++)
        cr += re[i] * cos(2 * PI * bin * i / N), cs += re[i] * sin(2 * PI * bin * i / N);
      at += 2.0 * (cr * cr + cs * cs) / N; /* (the bin and its mirror) */
    }
    const double rest = total - at > 1e-20 ? total - at : 1e-20;
    const int above = fo > rate / 2;
    printf("    input %6.0f Hz, sine %5.0f Hz (heard at %7.1f Hz): %s %6.1f dB\n", in, fr, fo,
           above ? "above the output's Nyquist; what is left:" : "the rest", above ? 10 * log10(total / (0.125 * N) + 1e-20)
                                                                               : 10 * log10(rest / at));
    free(re);
    nax_rnd_destroy(q);
  }
  free(y);
  nax_rnd_destroy(r);
  return bad ? 1 : 0;
}

/* ============================================================================================== timeline */
static int timeline(double period, double seconds, double jitter, double rate, double ppm)
{
  /* a music stream as the game plays one (a looped PCM16 voice over a 0x1000-sample ring at 32 kHz, its place the
   * control step's: 160 x ratio a list); the device's clock off the PC's by `ppm` (+: the device fast) */
  s_aram = (uint8_t*)calloc(1, NAX_RND_ARAM);
  for (int i = 0; i < 0x1000; i++)
    put_be16(s_aram + 2 * (0x10000 + i), (int16_t)lrint(0.5 * 32767 * sin(2 * PI * 250.0 * i / 32000.0)));
  uint16_t spb[NAX_RND_PB_WORDS];
  pb_pcm16(spb, 0x10000, 0x10000 + 0xFFF, 0x10000, 1, 32000, 0x8000);
  const double sstep = 160.0 * 32000.0 / NAX_AI_RATE; /* (the ring's samples a list) */
  double splace = 0;
  int first_list = 1;
  uint64_t moves_seen = 0;
  double move_at[64];
  int n_move = 0;
  double lead_min = 1e9, lead_max = -1e9;
  nax_rnd_link* k = nax_rnd_link_create();
  nax_rnd* r = nax_rnd_create(rate, k);
  nax_rnd_list* l = (nax_rnd_list*)calloc(1, sizeof *l);
  const double field = 1001.0 / 60.0, ai = 1000.0 * NAX_FRAME_SAMPLES / NAX_AI_RATE;
  double next_field = 3.0, next_pull = 0.0, ai_due = 0.0, ai_field_end = 0.0;
  uint64_t number = 0, fields = 0;
  int frames = (int)lround(period * rate / 1000.0);
  float* buf = (float*)malloc(sizeof(float) * 2 * (size_t)frames);
  uint64_t seed = 12345;
  double* lat = (double*)malloc(sizeof(double) * 200000);
  int n_lat = 0;
  uint64_t seen_bursts = 0;
  for (double t = 0; t < seconds * 1000.0;)
  {
    if (next_field <= next_pull)
    {
      t = next_field;
      seed = seed * 6364136223846793005ull + 1442695040888963407ull;
      const double late = jitter * (double)(seed >> 11) / 9007199254740992.0;
      ai_field_end += field;
      while (ai_due <= ai_field_end)
      { /* this field's lists */
        memset(l, 0, offsetof(nax_rnd_list, v));
        l->number = number++, l->burst = fields, l->heard = 1, l->pushed_ms = t + late;
        const uint32_t cur = 0x10000u + (uint32_t)fmod(splace, 4096.0);
        spb[NAX_PB_CUR_HI] = (uint16_t)(cur >> 16), spb[NAX_PB_CUR_HI + 1] = (uint16_t)cur;
        spb[NAX_PB_SRC + 2] = (uint16_t)((splace - floor(splace)) * 65536.0);
        entry(l, 0, spb, first_list);
        first_list = 0;
        splace += sstep;
        nax_rnd_link_push(k, l, s_aram);
        ai_due += ai;
      }
      fields++;
      next_field += field;
    }
    else
    {
      t = next_pull;
      nax_rnd_pull(r, buf, frames, t);
      const nax_rnd_counts c = nax_rnd_counts_now(r);
      if (c.bursts != seen_bursts && n_lat < 200000)
        lat[n_lat++] = c.last_lateness_ms, seen_bursts = c.bursts;
      if (c.reanchored != moves_seen)
      {
        if (n_move < 64)
          move_at[n_move] = t / 1000.0;
        n_move++;
        moves_seen = c.reanchored;
      }
      const double ld = nax_rnd_stream_lead_ms(r);
      if (t > 2000.0 && ld == ld)
        lead_min = ld < lead_min ? ld : lead_min, lead_max = ld > lead_max ? ld : lead_max;
      next_pull += period / (1.0 + ppm * 1e-6);
    }
  }
  /* sort */
  for (int i = 1; i < n_lat; i++)
    for (int j = i; j > 0 && lat[j - 1] > lat[j]; j--)
    {
      const double x = lat[j];
      lat[j] = lat[j - 1], lat[j - 1] = x;
    }
  double sum = 0;
  for (int i = 0; i < n_lat; i++)
    sum += lat[i];
  const nax_rnd_counts c = nax_rnd_counts_now(r);
  printf("timeline: pulls every %.2f ms, fields every %.2f ms (3-4 lists), pushed up to %.1f ms late, %.0f s\n", period,
         field, jitter, seconds);
  printf("  a field's first list, push -> hand-off: mean %.2f ms, p5 %.2f, p50 %.2f, p95 %.2f, largest %.2f (%d fields)\n",
         n_lat ? sum / n_lat : 0, n_lat ? lat[n_lat / 20] : 0, n_lat ? lat[n_lat / 2] : 0, n_lat ? lat[n_lat * 19 / 20] : 0,
         n_lat ? lat[n_lat - 1] : 0, n_lat);
  printf("  lists %" PRIu64 ", applied at once (a later field already there) %" PRIu64 " (%.1f%%), stalls %" PRIu64 "\n",
         c.lists, c.late_flushed, 100.0 * (double)c.late_flushed / (double)(c.lists ? c.lists : 1), c.hitches);
  printf("  the device's clock %+.0f ppm: the stream moved to the game's place %" PRIu64 " times (%" PRIu64
         " of them behind it); its lead after 2 s between %.2f and %.2f ms\n", ppm, c.reanchored, c.reanchored_behind,
         lead_min, lead_max);
  for (int i = 0; i < n_move && i < 8; i++)
    printf("    move %d at %.1f s\n", i + 1, move_at[i]);
  nax_rnd_destroy(r);
  nax_rnd_link_destroy(k);
  return 0;
}


/* ================================================================================================= sweep */
/* (12-06) a sine through each character, its level at its own frequency (a Blackman-Harris window's correlation at that
 * frequency): the console character's gain against the linear interpolation's own (sinc^2 of f over the input rate, the
 * triangle's response), the rest being the carry to the mix; the clean sinc beside it */
static double tone_gain(nax_rnd* q, const uint16_t* pb, double fo, double rate, float* y, int N)
{
  nax_rnd_list* l = (nax_rnd_list*)calloc(1, sizeof *l);
  l->heard = 1;
  entry(l, 0, pb, 1);
  nax_rnd_apply(q, l, s_aram);
  nax_rnd_render(q, y, (int)(0.05 * rate));
  nax_rnd_render(q, y, N);
  double cr = 0, cs = 0, ws = 0;
  for (int i = 0; i < N; i++)
  {
    const double w = 0.42323 - 0.49755 * cos(2 * PI * i / N) + 0.07922 * cos(4 * PI * i / N);
    cr += w * y[2 * i] * cos(2 * PI * fo * i / rate), cs += w * y[2 * i] * sin(2 * PI * fo * i / rate);
    ws += w;
  }
  free(l);
  return 2 * sqrt(cr * cr + cs * cs) / ws;
}
static int sweep(double rate)
{
  s_aram = (uint8_t*)calloc(1, NAX_RND_ARAM);
  static const double ins[] = {NAX_AI_RATE, 32000, 44100, 22050};
  static const double fs[] = {1000, 4000, 8000, 10000, 12000, 13000, 14000, 14500, 15000, 15500};
  const int N = (int)(0.5 * rate);
  float* y = (float*)malloc(sizeof(float) * 2 * (size_t)N + 64);
  uint16_t pb[NAX_RND_PB_WORDS];
  printf("sweep at %.0f Hz: dB at the sine's own frequency (amplitude 0.5 in)\n", rate);
  printf("  input rate   sine   clean  console  linear(theory)  console-linear (the carry)\n");
  for (size_t a = 0; a < sizeof ins / sizeof ins[0]; a++)
    for (size_t b = 0; b < sizeof fs / sizeof fs[0]; b++)
    {
      const double in = ins[a], fr = fs[b];
      if (fr >= in / 2)
        continue;
      const int len = (int)(in * 0.8);
      for (int i = 0; i < len; i++)
        put_be16(s_aram + 2 * (0x20000 + i), (int16_t)lrint(0.5 * 32767 * sin(2 * PI * fr * i / in)));
      pb_pcm16(pb, 0x20000, 0x20000 + (uint32_t)len - 1, 0x20000, 0, in, 0x8000);
      const uint32_t ratio = ((uint32_t)pb[NAX_PB_SRC] << 16) | pb[NAX_PB_SRC + 1];
      const double played = (double)ratio / 65536.0 * NAX_AI_RATE, fo = fr * played / in;
      double g[2];
      for (int c = 0; c < 2; c++)
      {
        nax_rnd* q = nax_rnd_create(rate, NULL);
        nax_rnd_set_conversion(q, c, 1);
        g[c] = 20 * log10(tone_gain(q, pb, fo, rate, y, N) / 0.5);
        nax_rnd_destroy(q);
      }
      const double x = fr / in * ((double)ratio / 65536.0 * NAX_AI_RATE / in) * in / played; /* (f over the input rate) */
      const double sc = sin(PI * x) / (PI * x), lin = 20 * log10(sc * sc);
      printf("  %9.2f  %6.0f  %+6.2f  %+7.2f  %+14.2f  %+8.2f\n", in, fr, g[0], g[1], lin, g[1] - lin);
    }
  free(y);
  return 0;
}

/* fxsync: an aux effect's return in the two characters (sound-5). Noise bursts (0.1 s at the AI's rate, every second)
 * sent only to aux A; the effect the delay (2 frames, no feedback, output 128/128) and, when NAX_RB_REVERB gives the
 * game's high-quality reverb's settings (C0,C1,C2,A0,A1,A2L,A2R,TIME,LEVEL,LP,APC: read from the game, never stored
 * here), that reverb. Each return against the dry voice (main only): its lag, and the clean character's (the effect at
 * the mix's rate) against the console's (the effect on the 32 kHz timeline): level and waveform difference. */
static void fx_render(int conv, uint16_t mc, const nax_rnd_fx* fx, double rate, float* out, int frames)
{
  nax_rnd* q = nax_rnd_create(rate, NULL);
  nax_rnd_set_conversion(q, conv, 1);
  nax_rnd_list* l = (nax_rnd_list*)calloc(1, sizeof *l);
  uint16_t pb[NAX_RND_PB_WORDS];
  double acc = 0;
  int done = 0;
  for (long k = 0; done < frames; k++)
  {
    memset(l, 0, offsetof(nax_rnd_list, v)), l->heard = 1, l->n = 0;
    l->fx[0] = *fx;
    if (k % 200 == 0)
    {
      pb_pcm16(pb, 0x30000, 0x30000 + 3199, 0x30000, 0, NAX_AI_RATE, 0);
      pb[NAX_PB_MIXER_CONTROL] = mc;
      pb[9] = pb[11] = pb[13] = pb[15] = 0x8000;
      entry(l, 0, pb, 1);
    }
    nax_rnd_apply(q, l, s_aram);
    acc += nax_rnd_list_frames(q);
    int n = (int)acc;
    acc -= n;
    n = n > frames - done ? frames - done : n;
    nax_rnd_render(q, out + 2 * done, n);
    done += n;
  }
  free(l);
  nax_rnd_destroy(q);
}
static int fxsync(double rate)
{
  s_aram = (uint8_t*)calloc(1, NAX_RND_ARAM);
  srand(5);
  float lp = 0;
  for (int i = 0; i < 3200; i++)
  {
    lp += 0.6f * (((float)rand() / RAND_MAX - 0.5f) - lp);
    put_be16(s_aram + 2 * (0x30000 + i), (int16_t)lrintf(0.6f * 32767 * lp));
  }
  const int N = (int)(10 * rate);
  float* dry = (float*)calloc(2 * (size_t)N, sizeof(float));
  float* a = (float*)calloc(2 * (size_t)N, sizeof(float));
  float* b = (float*)calloc(2 * (size_t)N, sizeof(float));
  nax_rnd_fx none;
  memset(&none, 0, sizeof none);
  fx_render(1, 0x0003, &none, rate, dry, N);
  nax_rnd_fx fx[2];
  memset(fx, 0, sizeof fx);
  fx[0].kind = NAX_FX_DELAY, fx[0].ctx = 1, fx[0].serial = 1;
  for (int c = 0; c < 3; c++)
    fx[0].frames[c] = 2, fx[0].feedback[c] = 0, fx[0].output[c] = 128;
  int n_fx = 1;
  const char* rv = getenv("NAX_RB_REVERB");
  double v[11];
  if (rv && sscanf(rv, "%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7],
                   &v[8], &v[9], &v[10]) == 11)
  {
    nax_rnd_fx* h = &fx[1];
    h->kind = NAX_FX_REVERB_HI, h->ctx = 2, h->serial = 2;
    for (int c = 0; c < 3; c++)
      for (int j = 0; j < 3; j++)
      {
        const int i = c * 3 + j;
        h->comb_len[i] = (uint32_t)v[j];
        h->ap_len[i] = j < 2 ? (uint32_t)v[3 + j] : (uint32_t)v[5 + (c == 1)];
        h->comb_coef[i] = (float)pow(10.0, -3.0 * v[j] / (32000.0 * v[7]));
      }
    h->level = (float)v[8], h->lp_coef = (float)v[9], h->ap_coef = (float)v[10], h->predelay = 1;
    n_fx = 2;
  }
  printf("fxsync at %.0f Hz: noise bursts sent to aux A alone; the return against the dry voice, and the two characters\n", rate);
  for (int e = 0; e < n_fx; e++)
  {
    fx_render(0, 0x0030, &fx[e], rate, a, N);
    fx_render(1, 0x0030, &fx[e], rate, b, N);
    /* the lag of each return behind the dry (the largest cross-correlation, 0 .. 0.25 s) */
    int lag[2] = {0, 0};
    for (int w = 0; w < 2; w++)
    {
      const float* y = w ? b : a;
      double best = -1;
      for (int d = 0; d < (int)(0.25 * rate); d++)
      {
        double c = 0;
        for (int i = (int)rate; i < (int)(3 * rate); i += 2)
          c += (double)dry[2 * i] * y[2 * (i + d)];
        if (c > best)
          best = c, lag[w] = d;
      }
    }
    double sa = 0, sb = 0, er = 0;
    for (int i = (int)rate; i < N; i++)
      for (int c = 0; c < 2; c++)
      {
        const double x = a[2 * i + c], y = b[2 * i + c];
        sa += x * x, sb += y * y, er += (x - y) * (x - y);
      }
    printf("  %s: the return's lag behind the dry: clean %.2f ms, console %.2f ms; console against clean: level %+.2f dB, "
           "difference %.1f dB of the clean's\n", e ? "high-quality reverb" : "delay (2 frames)", 1000.0 * lag[0] / rate,
           1000.0 * lag[1] / rate, 10 * log10(sb / (sa + 1e-30)), 10 * log10(er / (sa + 1e-30)));
  }
  free(dry), free(a), free(b);
  return 0;
}

/* ================================================================================================ surround (surround-2)
 * The positional sound offline: one source of white noise (0.25 at the AI's rate, looped, the voice's levels centred:
 * its power to the source) or a 200 Hz sine, placed by the record's direction as the game's link places it. */
static const char* s_sweep_out; /* --sweep-out FILE: the headphones' sweep, a line a direction */
static double band_rms(const float* x, int stride, int n, double f1, double f2, double rate)
{
  bq h[2], lo[2];
  for (int k = 0; k < 2; k++)
    bq_make(&h[k], 1, f1, rate), bq_make(&lo[k], 0, f2, rate);
  double e = 0;
  for (int i = 0; i < n; i++)
  {
    double y = x[(size_t)stride * i];
    for (int k = 0; k < 2; k++)
      y = bq_run(&lo[k], bq_run(&h[k], y));
    if (i >= n / 10)
      e += y * y;
  }
  return sqrt(e / (n - n / 10));
}
/* the list's one voice: placed at (az, el) degrees (+ right, + up), `dist` metres, source key 1 */
static void sur_voice(nax_rnd_list* l, uint16_t* pb, double az, double el, double dist, int first)
{
  memset(l, 0, sizeof *l), l->heard = 1;
  pb[NAX_PB_MIXER] = 0x5A82, pb[NAX_PB_MIXER + 2] = 0x5A82; /* (centred: -3 dB each, the power 1) */
  entry(l, 0, pb, first);
  nax_rnd_voice_in* e = &l->v[0];
  e->placed = 1, e->src = 1, e->dist = (float)dist;
  e->az = (int16_t)(uint16_t)(int64_t)lround(az / 360.0 * 65536.0);
  e->el = (int16_t)lround(el / 360.0 * 65536.0);
  e->mask[NAX_PB_MIXER >> 5] |= 1u << (NAX_PB_MIXER & 31);
  e->mask[(NAX_PB_MIXER + 2) >> 5] |= 1u << ((NAX_PB_MIXER + 2) & 31);
}
/* one place: settle `settle` lists, then `lists` lists into y (the renderer's channels) */
static int sur_run(nax_rnd* r, nax_rnd_list* l, uint16_t* pb, double az, double el, double dist, int* first, float* y,
                   int settle, int lists)
{
  static float tmp[8 * 4096];
  int got = 0;
  for (int k = 0; k < settle + lists; k++)
  {
    sur_voice(l, pb, az, el, dist, *first);
    *first = 0;
    nax_rnd_apply(r, l, s_aram);
    const int n = (int)lround(nax_rnd_list_frames(r));
    nax_rnd_render(r, k < settle ? tmp : y + (size_t)got * nax_rnd_channels(r), n);
    if (k >= settle)
      got += n;
  }
  return got;
}
/* the arrival-time difference of two channels (the right's lag behind the left, frames, fractional by the parabola
 * through the peak): their cross-correlation below 1.5 kHz within +-1.2 ms */
static double xcorr_lag(const float* y, int m, double rate)
{
  float* a = (float*)malloc(sizeof(float) * 2 * (size_t)m);
  bq q[2][2];
  for (int c = 0; c < 2; c++)
    for (int k = 0; k < 2; k++)
      bq_make(&q[c][k], 0, 1500.0, rate);
  for (int i = 0; i < m; i++)
    for (int c = 0; c < 2; c++)
      a[2 * i + c] = (float)bq_run(&q[c][1], bq_run(&q[c][0], y[2 * i + c]));
  const int W = (int)(rate * 0.0012);
  double xs[512];
  int best = 0;
  for (int d = -W; d <= W; d++)
  {
    double x = 0;
    for (int i = W + m / 10; i < m - W; i++)
      x += (double)a[2 * i] * a[2 * (i + d) + 1];
    xs[d + W] = x;
    if (x > xs[best])
      best = d + W;
  }
  double frac = 0;
  if (best > 0 && best < 2 * W)
  {
    const double y0 = xs[best - 1], y1 = xs[best], y2 = xs[best + 1], den = y0 - 2 * y1 + y2;
    frac = den != 0 ? 0.5 * (y0 - y2) / den : 0;
  }
  free(a);
  return best - W + frac;
}
static void sur_noise(void)
{
  const int LEN = 32000;
  uint32_t seed = 12345;
  for (int i = 0; i < LEN; i++)
  {
    seed = seed * 1664525u + 1013904223u;
    put_be16(s_aram + 2 * (0x40000 + i), (int16_t)lrint(0.25 * 32767 * ((double)(seed >> 8) / (1 << 24) * 2 - 1)));
  }
  for (int i = 0; i < LEN; i++)
    put_be16(s_aram + 2 * (0x60000 + i), (int16_t)lrint(0.25 * 32767 * sin(2 * PI * 200.0 * i / 32000.0)));
}
static const double k_fb_bands[][2] = {{500, 1000}, {1000, 2000}, {2000, 3000}, {3000, 4500}, {4500, 6500},
                                       {6500, 9000}, {9000, 12000}, {12000, 16000}};
#define FB_BANDS 8
static int surround_sweep(double rate)
{
  s_aram = (uint8_t*)calloc(1, NAX_RND_ARAM);
  sur_noise();
  const int LEN = 32000;
  uint16_t pbn[NAX_RND_PB_WORDS], pbs[NAX_RND_PB_WORDS];
  pb_pcm16(pbn, 0x40000, 0x40000 + LEN - 1, 0x40000, 1, NAX_AI_RATE, 0x7FFF);
  pb_pcm16(pbs, 0x60000, 0x60000 + LEN - 1, 0x60000, 1, NAX_AI_RATE, 0x7FFF);
  nax_rnd_list* l = (nax_rnd_list*)calloc(1, sizeof *l);
  const int LISTS = 100, CAP = (int)(rate / 150.0 * (LISTS + 400));
  float* y = (float*)malloc(sizeof(float) * 8 * (size_t)CAP);
  printf("surround (surround-2) at %.0f Hz: one source of white noise 0.25 (its power 1 at the source); az + right, "
         "el + up\n", rate);
  /* 1. headphones, the sweep: per direction the level difference by band, the time difference, and each ear's
   * level by third-octave-ish band (FB_BANDS) for the front/back measure; written to --sweep-out for the head's
   * own numbers beside them (a tool in the out folder computes those from SADIE II's measured responses) */
  {
    FILE* so = s_sweep_out ? fopen(s_sweep_out, "w") : NULL;
    static const double els[] = {-30, 0, 30, 60};
    typedef struct { double az, el, ild[3], itd, band[2][FB_BANDS]; } pt;
    pt* P = (pt*)calloc(4 * 72, sizeof *P);
    int np = 0;
    double t_r = 0;
    int t_f = 0;
    for (int ie = 0; ie < 4; ie++)
      for (int a = 0; a < 360; a += 10)
      {
        nax_rnd* r = nax_rnd_create(rate, NULL);
        nax_rnd_set_channels(r, 2), nax_rnd_set_surround(r, NAX_SUR_HEADPHONES | NAX_SUR_NO_AIR);
        uint16_t pb[NAX_RND_PB_WORDS];
        memcpy(pb, pbn, sizeof pb);
        int first = 1;
        const double t0 = now_s();
        const int m = sur_run(r, l, pb, a, els[ie], 1.2, &first, y, 10, LISTS);
        t_r += now_s() - t0, t_f += m;
        pt* q = &P[np++];
        q->az = a, q->el = els[ie];
        static const double ib[3][2] = {{500, 2000}, {2000, 5000}, {5000, 10000}};
        for (int b = 0; b < 3; b++)
          q->ild[b] = 20 * log10((band_rms(y + 1, 2, m, ib[b][0], ib[b][1], rate) + 1e-30) /
                                 (band_rms(y, 2, m, ib[b][0], ib[b][1], rate) + 1e-30));
        q->itd = xcorr_lag(y, m, rate) * 1e6 / rate;
        for (int c = 0; c < 2; c++)
          for (int b = 0; b < FB_BANDS; b++)
            q->band[c][b] = 20 * log10(band_rms(y + c, 2, m, k_fb_bands[b][0], k_fb_bands[b][1], rate) + 1e-30);
        if (so)
        {
          fprintf(so, "%g %g %.3f %.3f %.3f %.2f", q->az, q->el, q->ild[0], q->ild[1], q->ild[2], q->itd);
          for (int c = 0; c < 2; c++)
            for (int b = 0; b < FB_BANDS; b++)
              fprintf(so, " %.3f", q->band[c][b]);
          fprintf(so, "\n");
        }
        nax_rnd_destroy(r);
      }
    if (so)
      fclose(so);
    printf(" headphones, the ear-level ring (el 0), every 30 degrees: ILD (R - L) 0.5-2 / 2-5 / 5-10 kHz, the right ear's "
           "lag (us; + the right ear later)\n");
    for (int i = 0; i < np; i++)
      if (P[i].el == 0 && (int)P[i].az % 30 == 0)
        printf("   az %4.0f: ILD %+6.1f %+6.1f %+6.1f dB, lag %+6.0f us\n", P[i].az, P[i].ild[0], P[i].ild[1], P[i].ild[2],
               P[i].itd);
    /* front/back: the spectral distance between a direction and its mirror across the ears' axis (180 - az: the same
     * time and level difference on a sphere head; the plain stereo makes them the same sound), both ears, rms over
     * FB_BANDS bands after each ear's mean is taken out, dB */
    double fbsum = 0;
    int fbn = 0;
    printf(" front/back (the ear-level ring): the two ears' spectral distance between az and 180 - az, dB rms over %d "
           "bands 0.5-16 kHz (0: they sound the same)\n  ", FB_BANDS);
    for (int i = 0; i < np; i++)
    {
      if (P[i].el != 0 || P[i].az > 90 || P[i].az < 0 || (P[i].az > 90 && P[i].az < 270))
        continue;
      const double mir = fmod(540.0 - P[i].az, 360.0);
      for (int k = 0; k < np; k++)
        if (P[k].el == 0 && fabs(P[k].az - mir) < 0.5 && P[i].az != P[k].az)
        {
          double d2 = 0;
          for (int c = 0; c < 2; c++)
          {
            double ma = 0, mb = 0;
            for (int b = 0; b < FB_BANDS; b++)
              ma += P[i].band[c][b] / FB_BANDS, mb += P[k].band[c][b] / FB_BANDS;
            for (int b = 0; b < FB_BANDS; b++)
            {
              const double d = (P[i].band[c][b] - ma) - (P[k].band[c][b] - mb);
              d2 += d * d;
            }
          }
          const double dist = sqrt(d2 / (2 * FB_BANDS));
          printf(" %g/%g %.1f", P[i].az, P[k].az, dist);
          fbsum += dist, fbn++;
        }
    }
    printf("\n   mean %.2f dB\n", fbn ? fbsum / fbn : 0.0);
    printf("   render time: %.1f us a list for one source (quiet: see the run's notes)\n",
           1e6 * t_r / ((double)t_f / (rate * NAX_FRAME_SAMPLES / NAX_AI_RATE)));
    free(P);
  }
  /* 2. moving: a 200 Hz sine turned around the head at 90, 360, 1440 degrees a second, its direction given each 3
   * lists (the game's frame, 15 ms), against the same sine standing still: the largest step between samples and the
   * output's power above 2 kHz (a click or a zipper is broadband), both ears */
  {
    static const double speeds[] = {0, 90, 360, 1440};
    printf(" moving (headphones): a 200 Hz sine 0.25 turned around at el 0, the direction given every 3 lists\n");
    for (int k = 0; k < 4; k++)
    {
      nax_rnd* r = nax_rnd_create(rate, NULL);
      nax_rnd_set_channels(r, 2), nax_rnd_set_surround(r, NAX_SUR_HEADPHONES | NAX_SUR_NO_AIR);
      uint16_t pb[NAX_RND_PB_WORDS];
      memcpy(pb, pbs, sizeof pb);
      int first = 1, got = 0;
      double az = 0;
      const int TOT = 400;
      for (int i = 0; i < TOT; i++)
      {
        if (i % 3 == 0)
          az = fmod(speeds[k] * i * (1.0 / 200.18), 360.0);
        sur_voice(l, pb, az, 0, 10, first);
        first = 0;
        nax_rnd_apply(r, l, s_aram);
        const int n = (int)lround(nax_rnd_list_frames(r));
        nax_rnd_render(r, y + 2 * (size_t)got, n);
        got += n;
      }
      double step = 0, all = 0;
      const int from = got / 10;
      for (int i = from + 1; i < got; i++)
        for (int c = 0; c < 2; c++)
        {
          const double d = fabs((double)y[2 * i + c] - y[2 * (i - 1) + c]);
          step = d > step ? d : step;
        }
      double hi = 0;
      for (int c = 0; c < 2; c++)
      {
        bq h[4];
        for (int q = 0; q < 4; q++)
          bq_make(&h[q], 1, 2000.0, rate);
        for (int i = 0; i < got; i++)
        {
          double v = y[2 * i + c];
          all += i >= from ? v * v : 0;
          for (int q = 0; q < 4; q++)
            v = bq_run(&h[q], v);
          if (i >= from)
            hi += v * v;
        }
      }
      const nax_rnd_counts cn = nax_rnd_counts_now(r);
      printf("   %5.0f deg/s: the largest step between samples %.5f; power above 2 kHz %.1f dB under the whole; filter "
             "moves %" PRIu64 "\n", speeds[k], step, 10 * log10((all + 1e-30) / (hi + 1e-30)), cn.filter_moves);
      nax_rnd_destroy(r);
    }
  }
  /* 3. distance: the noise ahead at 1 .. 300 m, the level by band against 1 m (the air's loss; the game's own level
   * fade by distance is in the game's levels, not here) */
  {
    static const double ds[] = {1, 25, 50, 100, 200, 300};
    static const double db[4][2] = {{500, 1000}, {1500, 2500}, {3500, 4500}, {7000, 9000}};
    double ref[4] = {0};
    printf(" distance (headphones, ahead): level against 1 m at 0.5-1 / 1.5-2.5 / 3.5-4.5 / 7-9 kHz, both ears' power, "
           "dB\n");
    for (int k = 0; k < 6; k++)
    {
      nax_rnd* r = nax_rnd_create(rate, NULL);
      nax_rnd_set_channels(r, 2), nax_rnd_set_surround(r, NAX_SUR_HEADPHONES);
      uint16_t pb[NAX_RND_PB_WORDS];
      memcpy(pb, pbn, sizeof pb);
      int first = 1;
      const int m = sur_run(r, l, pb, 0, 0, ds[k], &first, y, 10, LISTS);
      printf("   %4.0f m:", ds[k]);
      for (int b = 0; b < 4; b++)
      {
        const double a = band_rms(y, 2, m, db[b][0], db[b][1], rate), c = band_rms(y + 1, 2, m, db[b][0], db[b][1], rate);
        const double v = 10 * log10(a * a + c * c + 1e-30);
        if (k == 0)
          ref[b] = v;
        printf(" %+6.1f", v - ref[b]);
      }
      printf("\n");
      nax_rnd_destroy(r);
    }
  }
  /* 4. speakers: per direction each channel's level, the power, and the energy vector's direction and length (Gerzon's
   * rE: where the loudness points; 1 a single speaker) against the source's */
  {
    static const int chs[] = {4, 6, 8};
    for (int c = 0; c < 3; c++)
    {
      const int nc = chs[c];
      printf(" speakers, %d channels: az, each channel's level (dB, - silent), power, rE direction and length\n", nc);
      static const float a4[] = {-45, 45, -135, 135}, a6[] = {-30, 30, 0, 0, -110, 110}, a8[] = {-30, 30, 0, 0, -145, 145, -100, 100};
      const float* sa = nc == 4 ? a4 : nc == 6 ? a6 : a8;
      double worst = 0, tot0 = 0;
      for (int a = 0; a < 360; a += 15)
      {
        nax_rnd* r = nax_rnd_create(rate, NULL);
        nax_rnd_set_channels(r, nc), nax_rnd_set_surround(r, NAX_SUR_SPEAKERS | NAX_SUR_NO_AIR);
        uint16_t pb[NAX_RND_PB_WORDS];
        memcpy(pb, pbn, sizeof pb);
        int first = 1;
        const int m = sur_run(r, l, pb, a, 0, 10, &first, y, 10, 40);
        double e[8] = {0}, tot = 0, ex = 0, ez = 0;
        for (int i = m / 10; i < m; i++)
          for (int k = 0; k < nc; k++)
            e[k] += (double)y[(size_t)nc * i + k] * y[(size_t)nc * i + k];
        for (int k = 0; k < nc; k++)
          if (!(nc >= 6 && k == 3))
            tot += e[k], ex += e[k] * sin(sa[k] * PI / 180), ez += e[k] * cos(sa[k] * PI / 180);
        const double dir = atan2(ex, ez) * 180 / PI, len = sqrt(ex * ex + ez * ez) / (tot + 1e-30);
        double err = fmod(dir - a + 540.0, 360.0) - 180.0;
        worst = fabs(err) > worst ? fabs(err) : worst;
        printf("   %4d:", a > 180 ? a - 360 : a);
        for (int k = 0; k < nc; k++)
          if (e[k] < 1e-9 * tot)
            printf("     - ");
          else
            printf(" %6.1f", 10 * log10(e[k] / tot));
        if (a == 0)
          tot0 = tot;
        printf("   power %+6.2f dB   rE %+6.1f deg (%+5.1f off), length %.2f\n", 10 * log10(tot / tot0), dir, err, len);
        nax_rnd_destroy(r);
      }
      printf("   the largest rE direction error: %.1f degrees\n", worst);
    }
  }
  /* 5. the way changed while a sound plays behind: headphones -> off, speakers (8) -> off, on the 200 Hz sine. The
   * largest step between samples around the change against the sound's own, and from when the output is the plain
   * stereo's again */
  {
    static const struct { int ch, mode; const char* what; } lv[] = {
      {2, NAX_SUR_HEADPHONES, "headphones -> off"}, {8, NAX_SUR_SPEAKERS, "speakers (8) -> off"}};
    for (size_t c = 0; c < sizeof lv / sizeof lv[0]; c++)
    {
      nax_rnd* r = nax_rnd_create(rate, NULL);
      nax_rnd* o = nax_rnd_create(rate, NULL);
      nax_rnd_set_channels(r, lv[c].ch), nax_rnd_set_surround(r, lv[c].mode);
      nax_rnd_set_channels(o, lv[c].ch);
      uint16_t pb[NAX_RND_PB_WORDS], pbo[NAX_RND_PB_WORDS];
      memcpy(pb, pbs, sizeof pb), memcpy(pbo, pbs, sizeof pbo);
      int first = 1, first_o = 1;
      sur_run(r, l, pb, 157.5, 0, 10, &first, y, 0, 20);
      sur_run(o, l, pbo, 157.5, 0, 10, &first_o, y + 8 * 8192, 0, 20);
      double own = 0, at_change = 0, own_o = 0;
      int same_from = -1, frames = 0;
      float prev[8] = {0}, prev_o[8] = {0};
      const int nc = lv[c].ch;
      for (int k = 0; k < 40; k++)
      {
        if (k == 20)
          nax_rnd_set_surround(r, NAX_SUR_OFF);
        sur_voice(l, pb, 157.5, 0, 10, 0);
        nax_rnd_apply(r, l, s_aram);
        sur_voice(l, pbo, 157.5, 0, 10, 0);
        nax_rnd_apply(o, l, s_aram);
        const int n = (int)lround(nax_rnd_list_frames(r));
        float a8[8 * 512], b8[8 * 512];
        nax_rnd_render(r, a8, n), nax_rnd_render(o, b8, n);
        for (int i = 0; i < n; i++, frames++)
        {
          int same = 1;
          for (int q = 0; q < nc; q++)
          {
            const double d = fabs((double)a8[nc * i + q] - prev[q]), d_o = fabs((double)b8[nc * i + q] - prev_o[q]);
            prev[q] = a8[nc * i + q], prev_o[q] = b8[nc * i + q];
            if (k == 0 && i == 0)
              continue;
            own_o = d_o > own_o ? d_o : own_o;
            if (k < 20)
              own = d > own ? d : own;
            else
              at_change = d > at_change ? d : at_change;
            same &= a8[nc * i + q] == b8[nc * i + q];
          }
          if (k >= 20 && same && same_from < 0)
            same_from = frames - 20 * n;
          if (!same)
            same_from = -1;
        }
      }
      printf(" live change %s at 157.5 degrees: the largest step between samples %.4f from the change on, %.4f before "
             "it, %.4f the plain stereo's (off from the start); the plain stereo's samples again from %d frames after it "
             "(%.2f ms)\n", lv[c].what, at_change, own, own_o, same_from, same_from < 0 ? -1.0 : 1000.0 * same_from / rate);
      nax_rnd_destroy(r), nax_rnd_destroy(o);
    }
  }
  free(y), free(l);
  return 0;
}


/* ---- acoustics (combo-1; bake-1: both levels): the place's reflections placed by the renderer's own placement, and
 * the dry sound untouched ----
 * A 30 ms noise burst on one placed voice (ahead, 10 m; again every 0.25 s, the acoustics settled first), rendered with the acoustics off and on (one early reflection
 * at 30 ms from the left, no tail) at both levels (nax_rnd_acou.level 0 as built, 1 the record's), and blocked; the
 * tail alone (no reflection) at both levels; on plain stereo, headphones and 8 speakers, both characters. Reported: the
 * dry sound's onset (the first sample above -80 dB) in each run, and the largest difference from the plain run before
 * the reflection can arrive (0: the same samples); the reflection alone (the run with it less the run without) by
 * channel, its onset after the dry's, each ear's onset (headphones: the between-ears time) against the same burst
 * played as a voice placed at the reflection's direction (the code that places a machine): the same channels' shares
 * and the same ears' times say the same placement; its power against that voice's beside what the record asks; the
 * tail's power against the dry voice's at each level; the blocked voice's level and its sound above 4 kHz against the
 * clear one's. */
static double onset_ms(const float* y, int nch, int ch0, int ch1, long n, double rate, double thr)
{
  for (long i = 0; i < n; i++)
    for (int c = ch0; c < ch1; c++)
      if (fabs(y[(size_t)i * nch + c]) > thr)
        return 1000.0 * (double)i / rate;
  return -1.0;
}
/* the lag (ms, + the right later) at which the right channel best matches the left, within +-1.5 ms */
static double ear_lag_ms(const float* y, int nch, long n, double rate)
{
  const int most = (int)(0.0015 * rate);
  double best = -1e300;
  int at = 0;
  for (int lag = -most; lag <= most; lag++)
  {
    double c = 0;
    for (long i = 0; i < n; i++)
    {
      const long j = i + lag;
      if (j >= 0 && j < n)
        c += (double)y[(size_t)i * nch] * y[(size_t)j * nch + 1];
    }
    if (c > best)
      best = c, at = lag;
  }
  return 1000.0 * at / rate;
}
static int acoustics_check(double rate)
{
  s_aram = (uint8_t*)calloc(1, NAX_RND_ARAM);
  enum { LEN = 32000 / 4, BURST = 960 };
  uint32_t seed = 12345;
  for (int i = 0; i < LEN; i++)
  {
    seed = seed * 1664525u + 1013904223u;
    const double x = i < BURST ? ((double)(seed >> 8) / 16777216.0 * 2.0 - 1.0) * 0.4 : 0.0;
    put_be16(s_aram + 2 * (0x1000 + i), (int16_t)lrint(x * 32767));
  }
  static const struct { int ch, mode; const char* what; } cfg[] = {
    {2, NAX_SUR_OFF, "stereo"}, {2, NAX_SUR_HEADPHONES, "headphones"}, {8, NAX_SUR_SPEAKERS, "8 speakers"}};
  /* (bake-1) the voice comes in at list SETTLE, the acoustics on from the first: their levels glide in over about 50 ms
   * at a list that first has them (render_acou.c), so a burst at once met them half way (combo-1's numbers, -9.1 / -7.0
   * dB, were partly that glide); the voice's 0.25 s of sound plays again every 0.25 s, each time at the levels reached */
  enum { PLAIN, ER_BUILT, ER_RECORD, LEFT, BLOCKED, TAIL_BUILT, TAIL_RECORD, RUNS, LISTS = 300, SETTLE = 60 };
  static const char* run_name[RUNS] = {"plain", "acoustics as built", "acoustics at the record's level",
                                       "a voice from the left", "blocked", "tail as built", "tail at the record's level"};
  nax_rnd_list* l = (nax_rnd_list*)calloc(1, sizeof *l);
  const long cap = (long)(LISTS * 400);
  const double want_db = 20 * log10(0.5 * 10.0 / 6.0);
  printf("acoustics at %.0f Hz: a 30 ms noise burst on one voice ahead (10 m); one reflection at 30 ms from the left "
         "(amplitude 0.5, the send 10 m / 6 m: the record asks %+.2f dB against the voice placed there); the tail alone "
         "(amplitude 0.5, T60 0.5 s)\n", rate, want_db);
  int bad = 0;
  double worst[2] = {0, 0}; /* (each level's reflection: the largest miss of the record's level, dB) */
  for (size_t k = 0; k < sizeof cfg / sizeof cfg[0]; k++)
    for (int conv = 0; conv < 2; conv++)
    {
      const int nch = cfg[k].ch;
      float* y[RUNS];
      long got[RUNS];
      for (int run = 0; run < RUNS; run++)
      {
        y[run] = (float*)calloc((size_t)cap * (size_t)nch, sizeof(float));
        nax_rnd* r = nax_rnd_create(rate, NULL);
        nax_rnd_set_conversion(r, conv, 1);
        nax_rnd_set_channels(r, nch);
        nax_rnd_set_surround(r, cfg[k].mode);
        uint16_t pb[NAX_RND_PB_WORDS];
        pb_pcm16(pb, 0x1000, 0x1000 + LEN - 1, 0x1000, 0, 32000.0, 0x5A82);
        double acc = 0;
        got[run] = 0;
        for (long li = 0; li < LISTS; li++)
        {
          memset(l, 0, sizeof *l), l->heard = 1;
          nax_rnd_voice_in* e = NULL;
          if (li >= SETTLE)
          {
            entry(l, 0, pb, li == SETTLE);
            e = &l->v[0];
            e->placed = 1, e->src = 1, e->dist = 10.0f;
            e->az = run == LEFT ? (int16_t)-0x4000 : 0;
            if (run == BLOCKED)
              e->block = 255;
          }
          if (run != PLAIN && run != LEFT)
          {
            nax_rnd_acou* a = &l->acou;
            a->on = 1, a->ref_m = 6.0f, a->block_gain = 0.5f, a->block_lp = 0.7f;
            a->level = run == ER_RECORD || run == TAIL_RECORD;
            a->t60[0] = a->t60[1] = a->t60[2] = 0.5f;
            if (run == ER_BUILT || run == ER_RECORD)
              a->er_ms[0] = 30.0f, a->er_amp[0] = 0.5f, a->er_tilt[0] = 1.0f, a->er_az[0] = (float)(-PI / 2), a->er_el[0] = 0.0f;
            if (run == TAIL_BUILT || run == TAIL_RECORD)
              a->tail_amp = 0.5f, a->tail_tilt = 1.0f;
          }
          nax_rnd_apply(r, l, s_aram);
          acc += nax_rnd_list_frames(r);
          const int n = (int)acc;
          acc -= n;
          if (got[run] + n > cap)
            break;
          nax_rnd_render(r, y[run] + (size_t)got[run] * nch, n);
          got[run] += n;
        }
        nax_rnd_destroy(r);
      }
      const long n = got[0];
      const double thr = 1e-4; /* (-80 dB) */
      const double on0 = onset_ms(y[PLAIN], nch, 0, nch, n, rate, thr);
      printf("  %-10s %-7s dry onset: ", cfg[k].what, conv ? "console" : "clean");
      for (int run = 0; run < RUNS; run++)
        if (run != LEFT)
          printf("%s %.3f ms; ", run_name[run], onset_ms(y[run], nch, 0, nch, got[run], rate, thr));
      printf("\n");
      /* the same samples as the plain run before the reflection can arrive (20 ms after the dry onset) */
      const long upto = (long)((on0 + 20.0) * 0.001 * rate);
      for (int run = ER_BUILT; run <= ER_RECORD; run++)
      {
        double most = 0;
        for (long i = 0; i < upto && i < got[run]; i++)
          for (int c = 0; c < nch; c++)
            most = fmax(most, fabs((double)y[run][(size_t)i * nch + c] - y[PLAIN][(size_t)i * nch + c]));
        printf("    %s: largest difference from plain over the first 20 ms of the dry sound %.3g%s\n", run_name[run], most,
               most == 0.0 ? " (the same samples)" : "");
        bad |= most != 0.0;
      }
      double e_dry = 0;
      for (long i = 0; i < n * nch; i++)
        e_dry += (double)y[PLAIN][i] * y[PLAIN][i];
      for (int lv = 0; lv < 2; lv++)
      { /* the reflection alone: the run with it less the plain run; against the voice from the left */
        const int run = lv ? ER_RECORD : ER_BUILT;
        double e_refl[8] = {0}, e_left[8] = {0}, t_refl = 0, t_left = 0;
        for (int c = 0; c < nch; c++)
          for (long i = 0; i < n; i++)
          {
            const double d = (double)y[run][(size_t)i * nch + c] - y[PLAIN][(size_t)i * nch + c];
            const double v = y[LEFT][(size_t)i * nch + c];
            e_refl[c] += d * d, e_left[c] += v * v;
          }
        for (int c = 0; c < nch; c++)
          t_refl += e_refl[c], t_left += e_left[c];
        float* dif = (float*)calloc((size_t)n * (size_t)nch, sizeof(float));
        double dpk = 0;
        for (long i = 0; i < n * nch; i++)
          dif[i] = y[run][i] - y[PLAIN][i], dpk = fmax(dpk, fabs(dif[i]));
        const double ro = onset_ms(dif, nch, 0, nch, n, rate, dpk * 0.01);
        const double got_db = 10 * log10(t_refl / (t_left + 1e-30) + 1e-30);
        worst[lv] = fmax(worst[lv], fabs(got_db - want_db));
        printf("    the reflection alone (%s): onset %.2f ms after the dry's; by channel (share of its power) ", run_name[run],
               ro - on0);
        for (int c = 0; c < nch; c++)
          printf("%s%.3f", c ? " " : "", t_refl > 0 ? e_refl[c] / t_refl : 0.0);
        printf("; a voice placed from the left: ");
        for (int c = 0; c < nch; c++)
          printf("%s%.3f", c ? " " : "", t_left > 0 ? e_left[c] / t_left : 0.0);
        printf("; its power against that voice's %+.2f dB (the record asks %+.2f)\n", got_db, want_db);
        if (cfg[k].mode == NAX_SUR_HEADPHONES)
        {
          double lpk = 0;
          for (long i = 0; i < n * nch; i++)
            lpk = fmax(lpk, fabs(y[LEFT][i]));
          const double rl = onset_ms(dif, nch, 0, 1, n, rate, dpk * 0.01), rr = onset_ms(dif, nch, 1, 2, n, rate, dpk * 0.01);
          const double vl = onset_ms(y[LEFT], nch, 0, 1, n, rate, lpk * 0.01), vr = onset_ms(y[LEFT], nch, 1, 2, n, rate, lpk * 0.01);
          printf("      each ear's onset (left, right): the reflection %.3f / %.3f ms (right later by %.3f); the voice from the "
                 "left %.3f / %.3f ms (right later by %.3f); the between-ears time by correlation: the reflection %.3f ms, "
                 "the voice %.3f ms\n", rl, rr, rr - rl, vl, vr, vr - vl, ear_lag_ms(dif, nch, n, rate),
                 ear_lag_ms(y[LEFT], nch, n, rate));
        }
        free(dif);
        /* the tail alone at this level: its power (the run less the plain one) against the dry voice's */
        const int tr = lv ? TAIL_RECORD : TAIL_BUILT;
        double e_tail = 0;
        for (long i = 0; i < got[tr] * nch && i < n * nch; i++)
        {
          const double d = (double)y[tr][i] - y[PLAIN][i];
          e_tail += d * d;
        }
        printf("    %s: its power against the dry voice's %+.2f dB\n", run_name[tr], 10 * log10(e_tail / (e_dry + 1e-30) + 1e-30));
      }
      { /* (for the direction's high cues) the plain run's power above 4, 8 and 12 kHz against its whole, every channel */
        double pw = 0, ph[3] = {0};
        static const double fc[3] = {4000.0, 8000.0, 12000.0};
        for (int c = 0; c < nch; c++)
        {
          bq h[3][2];
          for (int b = 0; b < 3; b++)
            bq_make(&h[b][0], 1, fc[b], rate), bq_make(&h[b][1], 1, fc[b], rate);
          for (long i = 0; i < n; i++)
          {
            const double x = y[PLAIN][(size_t)i * nch + c];
            pw += x * x;
            for (int b = 0; b < 3; b++)
            {
              const double z = bq_run(&h[b][1], bq_run(&h[b][0], x));
              ph[b] += z * z;
            }
          }
        }
        printf("    the plain voice's power above 4 / 8 / 12 kHz against its whole: %.1f / %.1f / %.1f dB (white noise in: "
               "the band's share of 16 kHz)\n", 10 * log10(ph[0] / pw + 1e-30), 10 * log10(ph[1] / pw + 1e-30),
               10 * log10(ph[2] / pw + 1e-30));
      }
      /* blocked: the dry voice's power and its power above 4 kHz against the plain run's */
      {
        bq h0[2], h5[2];
        bq_make(&h0[0], 1, 4000.0, rate), bq_make(&h0[1], 1, 4000.0, rate);
        bq_make(&h5[0], 1, 4000.0, rate), bq_make(&h5[1], 1, 4000.0, rate);
        double p0 = 0, p5 = 0, q0 = 0, q5 = 0;
        for (long i = 0; i < n; i++)
        {
          double a0 = 0, a5 = 0;
          for (int c = 0; c < nch; c++)
            a0 += y[PLAIN][(size_t)i * nch + c], a5 += y[BLOCKED][(size_t)i * nch + c];
          p0 += a0 * a0, p5 += a5 * a5;
          double b0 = a0, b5 = a5;
          for (int j = 0; j < 2; j++)
            b0 = bq_run(&h0[j], b0), b5 = bq_run(&h5[j], b5);
          q0 += b0 * b0, q5 += b5 * b5;
        }
        printf("    blocked: its power %+.1f dB, above 4 kHz %+.1f dB, against the clear voice's\n",
               10 * log10(p5 / (p0 + 1e-30) + 1e-30), 10 * log10(q5 / (q0 + 1e-30) + 1e-30));
      }
      for (int run = 0; run < RUNS; run++)
        free(y[run]);
    }
  free(l);
  printf("acoustics: the reflection's largest miss of the record's level: as built %.2f dB, at the record's level %.2f dB\n",
         worst[0], worst[1]);
  printf("acoustics: %s\n", bad ? "the dry sound DIFFERS before the reflection" : "the dry sound the same samples in every way");
  return bad;
}


/* ---- (bake-1) the acoustics' speed of sound factor (nax_rnd_acou.speed): every time the acoustics add divided by it,
 * no level changed. The 30 ms noise burst on a placed voice ahead (10 m) at list SETTLE, the acoustics on from the
 * first list: one reflection at 30 ms from the left alone, then the tail alone (T60 0.5 s, then 2 s, every band), at
 * speed 1 and 4; plain stereo, both characters. Reported: the reflection's onset after the dry's and its power against the dry
 * voice's; the tail's decay time (Schroeder's backward integral of the tail alone, the fit from -5 to -25 dB taken to
 * -60) and its power against the dry voice's. NAX_RB_RAW: the speed-1 runs' floats (with NAX_RB_NO_SPEED built
 * against a renderer without the factor: the same file, sample for sample, says speed 1 is the sound without it) */
static double edc_t60(const float* y, int nch, long n0, long n, double rate)
{
  double* e = (double*)calloc((size_t)n + 1, sizeof(double));
  for (long i = n - 1; i >= n0; i--)
  {
    double v = 0;
    for (int c = 0; c < nch; c++)
      v += (double)y[(size_t)i * nch + c] * y[(size_t)i * nch + c];
    e[i] = e[i + 1] + v;
  }
  const double top = e[n0];
  long a = -1, b = -1;
  for (long i = n0; i < n; i++)
  {
    const double db = 10 * log10(e[i] / (top + 1e-300) + 1e-300);
    if (a < 0 && db <= -5)
      a = i;
    if (db <= -25)
    {
      b = i;
      break;
    }
  }
  free(e);
  return a >= 0 && b > a ? 3.0 * (double)(b - a) / rate : -1.0;
}
static int acoustics_speed(double rate)
{
  s_aram = (uint8_t*)calloc(1, NAX_RND_ARAM);
  enum { LEN = 32000 / 4, BURST = 960 };
  uint32_t seed = 12345;
  for (int i = 0; i < LEN; i++)
  {
    seed = seed * 1664525u + 1013904223u;
    const double x = i < BURST ? ((double)(seed >> 8) / 16777216.0 * 2.0 - 1.0) * 0.4 : 0.0;
    put_be16(s_aram + 2 * (0x1000 + i), (int16_t)lrint(x * 32767));
  }
  /* (the voice in the lists from SETTLE for 45 lists, 0.22 s: its 0.25 s of sound once, not again) */
  enum { PLAIN, ER1, ER4, TAIL1, TAIL4, TAIL1L, TAIL4L, RUNS, LISTS = 460, SETTLE = 60, VOICE = 45 };
  static const char* name[RUNS] = {"plain", "reflection, speed 1", "reflection, speed 4", "tail 0.5 s, speed 1",
                                   "tail 0.5 s, speed 4", "tail 2 s, speed 1", "tail 2 s, speed 4"};
  FILE* raw = getenv("NAX_RB_RAW") ? fopen(getenv("NAX_RB_RAW"), "wb") : NULL;
  nax_rnd_list* l = (nax_rnd_list*)calloc(1, sizeof *l);
  const long cap = (long)(LISTS * 400);
  const int nch = 2;
  printf("acoustics' speed factor at %.0f Hz: a 30 ms noise burst on one voice ahead (10 m), once (the voice's 0.25 s "
         "of sound); a reflection at 30 ms, a tail of T60 0.5 s and of 2 s, each alone\n", rate);
  int bad = 0;
  for (int conv = 0; conv < 2; conv++)
  {
    float* y[RUNS];
    long got[RUNS];
    for (int run = 0; run < RUNS; run++)
    {
      y[run] = (float*)calloc((size_t)cap * nch, sizeof(float));
      nax_rnd* r = nax_rnd_create(rate, NULL);
      nax_rnd_set_conversion(r, conv, 1);
      nax_rnd_set_channels(r, nch);
      nax_rnd_set_surround(r, NAX_SUR_OFF);
      uint16_t pb[NAX_RND_PB_WORDS];
      pb_pcm16(pb, 0x1000, 0x1000 + LEN - 1, 0x1000, 0, 32000.0, 0x5A82);
      double acc = 0;
      got[run] = 0;
      for (long li = 0; li < LISTS; li++)
      {
        memset(l, 0, sizeof *l), l->heard = 1;
        if (li >= SETTLE && li < SETTLE + VOICE)
        {
          entry(l, 0, pb, li == SETTLE);
          nax_rnd_voice_in* e = &l->v[0];
          e->placed = 1, e->src = 1, e->dist = 10.0f;
        }
        if (run != PLAIN)
        {
          nax_rnd_acou* a = &l->acou;
          a->on = 1, a->ref_m = 6.0f, a->block_gain = 0.5f, a->block_lp = 0.7f;
          a->t60[0] = a->t60[1] = a->t60[2] = run == TAIL1L || run == TAIL4L ? 2.0f : 0.5f;
#ifndef NAX_RB_NO_SPEED
          a->speed = run == ER4 || run == TAIL4 || run == TAIL4L ? 4.0f : 1.0f;
#endif
          if (run == ER1 || run == ER4)
            a->er_ms[0] = 30.0f, a->er_amp[0] = 0.5f, a->er_tilt[0] = 1.0f, a->er_az[0] = (float)(-PI / 2);
          else
            a->tail_amp = 0.5f, a->tail_tilt = 1.0f;
        }
        nax_rnd_apply(r, l, s_aram);
        acc += nax_rnd_list_frames(r);
        const int n = (int)acc;
        acc -= n;
        if (got[run] + n > cap)
          break;
        nax_rnd_render(r, y[run] + (size_t)got[run] * nch, n);
        got[run] += n;
      }
      nax_rnd_destroy(r);
      if (raw && (run == ER1 || run == TAIL1 || run == TAIL1L))
        fwrite(y[run], sizeof(float), (size_t)got[run] * nch, raw);
    }
    const long n = got[PLAIN];
    const double on0 = onset_ms(y[PLAIN], nch, 0, nch, n, rate, 1e-4);
    double e_dry = 0;
    for (long i = 0; i < n * nch; i++)
      e_dry += (double)y[PLAIN][i] * y[PLAIN][i];
    printf("  %-7s the dry onset %.3f ms\n", conv ? "console" : "clean", on0);
    double t60s[4] = {0, 0, 0, 0}, onsets[2] = {0, 0}, pw[4] = {0, 0, 0, 0};
    for (int run = ER1; run < RUNS; run++)
    {
      float* d = (float*)calloc((size_t)n * nch, sizeof(float));
      double pk = 0, e = 0;
      for (long i = 0; i < n * nch; i++)
        d[i] = y[run][i] - y[PLAIN][i], pk = fmax(pk, fabs(d[i])), e += (double)d[i] * d[i];
      const double on = onset_ms(d, nch, 0, nch, n, rate, pk * 0.01);
      const long n0 = (long)(on * 0.001 * rate);
      const double t60 = run >= TAIL1 ? edc_t60(d, nch, n0 > 0 ? n0 : 0, n, rate) : 0.0;
      printf("    %-20s onset %.2f ms after the dry's; its power against the dry voice's %+.2f dB", name[run], on - on0,
             10 * log10(e / (e_dry + 1e-30) + 1e-30));
      if (run >= TAIL1)
        printf("; its decay time %.3f s", t60);
      printf("\n");
      if (run == ER1 || run == ER4)
        onsets[run == ER4] = on - on0;
      else
        t60s[run - TAIL1] = t60, pw[run - TAIL1] = 10 * log10(e / (e_dry + 1e-30) + 1e-30);
      free(d);
    }
    printf("    speed 4 against 1: the reflection's delay x%.3f; the tail's decay time x%.3f (0.5 s) and x%.3f (2 s) (a "
           "quarter: 0.250); the tail's power %+.2f dB (0.5 s) and %+.2f dB (2 s)\n", onsets[1] / (onsets[0] + 1e-30),
           t60s[1] / (t60s[0] + 1e-30), t60s[3] / (t60s[2] + 1e-30), pw[1] - pw[0], pw[3] - pw[2]);
    for (int run = 0; run < RUNS; run++)
      free(y[run]);
  }
  if (raw)
    fclose(raw);
  free(l);
  return bad;
}

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    fprintf(stderr, "nax_render_bench corpus FILE|- [--rate R] [--wav OUT] [--from-s S] | synth [--rate R] | timeline "
                    "[--period MS] [--seconds S] [--jitter MS] [--ppm P] | surround [--rate R]\n"
                    "  corpus: --surround off|speakers|headphones|headphones-noair --channels N --place none|front|behind|side|around\n"
                    "          | acoustics [--rate R] | acoustics-speed [--rate R]\n"
                    "  surround: [--sweep-out FILE] (the headphones' per-direction measures, for tools beside the bench)\n");
    return 2;
  }
  double rate = 48000, period = 10, seconds = 60, jitter = 1.5, from_s = 0, ppm = 0;
  const char* wav = NULL, *rec_wav = NULL;
  for (int i = 2; i < argc; i++)
  {
    if (!strcmp(argv[i], "--rate") && i + 1 < argc)
      rate = atof(argv[++i]);
    else if (!strcmp(argv[i], "--wav") && i + 1 < argc)
      wav = argv[++i];
    else if (!strcmp(argv[i], "--rec-wav") && i + 1 < argc)
      rec_wav = argv[++i];
    else if (!strcmp(argv[i], "--headroom") && i + 1 < argc)
      s_headroom = !strcmp(argv[++i], "on");
    else if (!strcmp(argv[i], "--conv") && i + 1 < argc)
      s_conv = !strcmp(argv[++i], "console");
    else if (!strcmp(argv[i], "--class") && i + 1 < argc)
      s_class = argv[++i];
    else if (!strcmp(argv[i], "--voice") && i + 1 < argc)
      s_voice = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--from-s") && i + 1 < argc)
      from_s = atof(argv[++i]);
    else if (!strcmp(argv[i], "--period") && i + 1 < argc)
      period = atof(argv[++i]);
    else if (!strcmp(argv[i], "--seconds") && i + 1 < argc)
      seconds = atof(argv[++i]);
    else if (!strcmp(argv[i], "--jitter") && i + 1 < argc)
      jitter = atof(argv[++i]);
    else if (!strcmp(argv[i], "--ppm") && i + 1 < argc)
      ppm = atof(argv[++i]);
    else if (!strcmp(argv[i], "--surround") && i + 1 < argc)
    {
      const char* w = argv[++i];
      s_sur = !strcmp(w, "speakers") ? NAX_SUR_SPEAKERS : !strcmp(w, "headphones") ? NAX_SUR_HEADPHONES
            : !strcmp(w, "headphones-noair") ? NAX_SUR_HEADPHONES | NAX_SUR_NO_AIR : NAX_SUR_OFF;
    }
    else if (!strcmp(argv[i], "--sweep-out") && i + 1 < argc)
      s_sweep_out = argv[++i];
    else if (!strcmp(argv[i], "--channels") && i + 1 < argc)
      s_ch = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--place") && i + 1 < argc)
    {
      const char* w = argv[++i];
      s_place = !strcmp(w, "behind") ? 1 : !strcmp(w, "side") ? 2 : !strcmp(w, "around") ? 3 : !strcmp(w, "front") ? 4 : 0;
    }
  }
  if (!strcmp(argv[1], "corpus") && argc > 2)
    return corpus(argv[2], rate, wav, from_s, rec_wav);
  if (!strcmp(argv[1], "synth"))
    return synth(rate);
  if (!strcmp(argv[1], "sweep"))
    return sweep(rate);
  if (!strcmp(argv[1], "surround"))
    return surround_sweep(rate);
  if (!strcmp(argv[1], "acoustics"))
    return acoustics_check(rate);
  if (!strcmp(argv[1], "acoustics-speed"))
    return acoustics_speed(rate);
  if (!strcmp(argv[1], "fxsync"))
    return fxsync(rate);
  if (!strcmp(argv[1], "timeline"))
    return timeline(period, seconds, jitter, rate, ppm);
  fprintf(stderr, "unknown mode %s\n", argv[1]);
  return 2;
}
