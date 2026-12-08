/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* nax_wavcmp REF.wav OTHER.wav [BLOCK_MS]: two 16-bit stereo streams of the same sound (Dolphin's DSP dump and the
 * native mixer's output). Aligns them (the dump starts at the first audio DMA, a replay at the log's first frame):
 * coarse by the correlation of 5 ms energies, then to the sample by the most equal samples. Then reports, over the
 * part both have: equal samples, the difference's level against the reference's (dB), the largest difference, the
 * level of each over time (per BLOCK_MS, default 5000) and where they differ. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct wav
{
  int16_t* s; /* interleaved L R */
  size_t frames;
  uint32_t rate;
} wav;

static int load(const char* path, wav* w)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return 0;
  uint8_t h[12];
  if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
  {
    fclose(f);
    return 0;
  }
  uint8_t ch[8];
  uint16_t channels = 0, bits = 0;
  while (fread(ch, 1, 8, f) == 8)
  {
    const uint32_t len = ch[4] | (ch[5] << 8) | (ch[6] << 16) | ((uint32_t)ch[7] << 24);
    if (!memcmp(ch, "fmt ", 4))
    {
      uint8_t fm[16];
      if (fread(fm, 1, 16, f) != 16)
        break;
      channels = (uint16_t)(fm[2] | (fm[3] << 8));
      w->rate = fm[4] | (fm[5] << 8) | (fm[6] << 16) | ((uint32_t)fm[7] << 24);
      bits = (uint16_t)(fm[14] | (fm[15] << 8));
      fseek(f, (long)len - 16, SEEK_CUR);
    }
    else if (!memcmp(ch, "data", 4))
    {
      if (channels != 2 || bits != 16)
        break;
      w->frames = len / 4;
      w->s = (int16_t*)malloc(w->frames * 4);
      w->frames = fread(w->s, 4, w->frames, f);
      fclose(f);
      return 1;
    }
    else
      fseek(f, (long)len, SEEK_CUR);
  }
  fclose(f);
  return 0;
}

static double db(double ratio)
{
  return ratio <= 0 ? -200.0 : 20.0 * log10(ratio);
}

int main(int argc, char** argv)
{
  if (argc < 3)
  {
    fprintf(stderr, "nax_wavcmp REF.wav OTHER.wav [BLOCK_MS]\n");
    return 2;
  }
  wav a = {0}, b = {0};
  if (!load(argv[1], &a) || !load(argv[2], &b))
  {
    fprintf(stderr, "cannot read the WAV files (16-bit stereo)\n");
    return 2;
  }
  const int block_ms = argc > 3 ? atoi(argv[3]) : 5000;
  printf("ref %s: %zu frames (%.2f s, %u Hz); other %s: %zu frames (%.2f s, %u Hz)\n", argv[1], a.frames, a.frames / 32000.0, a.rate,
         argv[2], b.frames, b.frames / 32000.0, b.rate);
  /* coarse: energies of 160-sample blocks */
  const size_t na = a.frames / 160, nb = b.frames / 160;
  double* ea = (double*)calloc(na, sizeof(double));
  double* eb = (double*)calloc(nb, sizeof(double));
  for (size_t i = 0; i < na; ++i)
    for (int j = 0; j < 320; ++j)
      ea[i] += fabs((double)a.s[i * 320 + j]);
  for (size_t i = 0; i < nb; ++i)
    for (int j = 0; j < 320; ++j)
      eb[i] += fabs((double)b.s[i * 320 + j]);
  long best_lag = 0;
  double best = -1e300;
  const long max_lag = (long)(na > nb ? na : nb) / 2;
  for (long lag = -max_lag; lag <= max_lag; ++lag) /* b[i] ~ a[i + lag] */
  {
    double s = 0;
    long n = 0;
    for (long i = 0; i < (long)nb; i += 4)
    {
      const long k = i + lag;
      if (k < 0 || k >= (long)na)
        continue;
      s += ea[k] * eb[i];
      ++n;
    }
    if (n > (long)nb / 8 && s > best)
    {
      best = s;
      best_lag = lag;
    }
  }
  /* fine: the sample offset with the most equal samples near the coarse one */
  long off = best_lag * 160, best_off = off;
  size_t best_eq = 0;
  for (long d = -480; d <= 480; ++d)
  {
    const long o = off + d;
    size_t eq = 0;
    for (size_t i = 0; i < b.frames; i += 7)
    {
      const long k = (long)i + o;
      if (k < 0 || k >= (long)a.frames)
        continue;
      eq += a.s[2 * k] == b.s[2 * i] && a.s[2 * k + 1] == b.s[2 * i + 1] && (a.s[2 * k] | b.s[2 * i]);
    }
    if (eq > best_eq)
    {
      best_eq = eq;
      best_off = o;
    }
  }
  printf("alignment: other's sample 0 is ref's sample %ld (%.3f s; coarse %ld blocks)\n", best_off, best_off / 32000.0, best_lag);
  /* the comparison */
  size_t n = 0, equal = 0, equal_sound = 0, sound = 0;
  double sa = 0, sb = 0, sd = 0;
  int maxd = 0;
  long first_diff = -1;
  const size_t blk = (size_t)block_ms * 32;
  printf("%9s %9s %9s %9s %9s %8s\n", "time s", "ref dBFS", "other", "diff dB", "diff/ref", "equal %");
  double ba = 0, bb = 0, bd = 0;
  size_t bn = 0, beq = 0;
  for (size_t i = 0; i < b.frames; ++i)
  {
    const long k = (long)i + best_off;
    if (k < 0 || k >= (long)a.frames)
      continue;
    for (int c = 0; c < 2; ++c)
    {
      const int x = a.s[2 * k + c], y = b.s[2 * i + c];
      const int d = x - y;
      ++n;
      equal += d == 0;
      if (x != 0 || y != 0)
      {
        ++sound;
        equal_sound += d == 0;
      }
      if (d && first_diff < 0)
        first_diff = (long)i;
      if (abs(d) > maxd)
        maxd = abs(d);
      sa += (double)x * x;
      sb += (double)y * y;
      sd += (double)d * d;
      ba += (double)x * x;
      bb += (double)y * y;
      bd += (double)d * d;
      ++bn;
      beq += d == 0;
    }
    if ((i + 1) % blk == 0)
    {
      printf("%9.1f %9.1f %9.1f %9.1f %9.1f %8.2f\n", (double)(i + 1 - blk) / 32000.0, db(sqrt(ba / bn) / 32768.0), db(sqrt(bb / bn) / 32768.0),
             db(sqrt(bd / bn) / 32768.0), ba > 0 ? db(sqrt(bd / ba)) : 0.0, 100.0 * beq / bn);
      ba = bb = bd = 0;
      bn = beq = 0;
    }
  }
  printf("over %.2f s: equal samples %.4f%% (%.4f%% of those where either has sound); level ref %.2f dBFS, other %.2f dBFS (%+.3f dB); "
         "difference %.2f dBFS = %.2f dB under the reference; largest difference %d; first differing frame %ld (%.3f s)\n",
         n / 64000.0, 100.0 * equal / n, sound ? 100.0 * equal_sound / sound : 0.0, db(sqrt(sa / n) / 32768.0), db(sqrt(sb / n) / 32768.0),
         db(sqrt(sb / sa)), db(sqrt(sd / n) / 32768.0), -db(sqrt(sd / sa)), maxd, first_diff, first_diff / 32000.0);
  return 0;
}
