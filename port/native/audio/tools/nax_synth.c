/* nax_synth OUT.axr: a small synthetic --ax-record file (made-up samples, no disc data) for the mixer's own check.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * It holds only inputs (ARAM, ARAW, MAIL, MRIN, GAIN, LEND: the format of fzgx-docs agent_docs/licence-clean/ax/
 * TESTPLAN-ax.md), so nax_bench runs it through the mixer and hashes what the mixer makes (--hash): the output
 * frames, every written-back PB, the aux sends and the surround buffer. The test compares that hash with the one
 * this mixer gave when the whole recorded corpus was exact (CMakeLists.txt): any change of behaviour shows.
 *
 * What it exercises, in 48 lists of the game's own list shape (0 7 2 3 4 5 18 14 15):
 *   - a looped PCM16 voice at an even ratio, main L; another at an odd ratio with volume and envelope ramps, main R
 *   - an ADPCM one-shot that overshoots (the symmetric limit) and ends inside a millisecond, on main, aux A and B
 *   - a looped ADPCM voice (the loop's decoder state) on the ramped aux B; a stream-type ADPCM loop (the loop
 *     counter) on the ramped aux A; a stopped voice
 *   - depop triples for the bus setup, aux returns (one list large enough to engage the compressor, then its
 *     release), a voice gain below 1.0, and a change of the audio memory between lists */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum
{
  LISTS = 48,
  ARAM_BYTES = 0x40000,
  A_PCM = 0x10000,  /* PCM16 data: byte address; sample address = /2 */
  A_ADPCM = 0x20000, /* ADPCM frames: byte address; nibble address = *2 */
  PCM_SAMPLES = 2048,
  ADPCM_FRAMES = 256,
  M_LIST = 0x00100000,
  M_PB = 0x00101000, /* 6 PBs, 0x100 apart */
  M_SETUP = 0x00102000,
  M_AUXA_SEND = 0x00103000,
  M_AUXA_RET = 0x00104000,
  M_AUXB_SEND = 0x00105000,
  M_AUXB_RET = 0x00106000,
  M_SBUF = 0x00107000,
  M_OUT = 0x00108000,
  M_TABLE = 0x00109000,
};

#define TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

static FILE* f;
static uint32_t rng = 12345;
static uint32_t next(void) { return rng = rng * 1103515245u + 12345u; }

static void rec(uint32_t tag, uint32_t list, uint32_t a, uint32_t len, const void* bytes)
{
  const uint32_t h[4] = {tag, list, a, len};
  fwrite(h, 4, 4, f);
  if (len)
    fwrite(bytes, 1, len, f);
}

static void put16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v; }
static void put32(uint8_t* p, uint32_t v) { put16(p, (uint16_t)(v >> 16)), put16(p + 2, (uint16_t)v); }

/* one PB (122 words, big-endian) */
typedef struct pb
{
  uint16_t w[122];
} pb;

static void pb_addr(pb* p, int k, uint32_t a) { p->w[k] = (uint16_t)(a >> 16), p->w[k + 1] = (uint16_t)a; }

static void pb_bytes(const pb* p, uint8_t* out)
{
  for (int i = 0; i < 122; i++)
    put16(out + 2 * i, p->w[i]);
}

int main(int argc, char** argv)
{
  if (argc != 2) {
    fprintf(stderr, "nax_synth OUT.axr\n");
    return 2;
  }
  f = fopen(argv[1], "wb");
  if (!f)
    return 2;
  fwrite("AXREC1\0\0", 1, 8, f);
  const uint32_t head[2] = {1, 16u << 20};
  fwrite(head, 4, 2, f);

  /* the audio memory: a PCM16 wave (a sum of two made-up periods) and ADPCM frames of random nibbles */
  static uint8_t aram[ARAM_BYTES];
  for (int i = 0; i < PCM_SAMPLES; i++) {
    const int v = ((i * 97) % 400 - 200) * 90 + ((i * 13) % 50 - 25) * 200;
    put16(aram + A_PCM + 2 * i, (uint16_t)(int16_t)v);
  }
  for (int fr = 0; fr < ADPCM_FRAMES; fr++) {
    uint8_t* p = aram + A_ADPCM + 8 * fr;
    p[0] = (uint8_t)(((next() >> 8) % 8) << 4 | (9 + (next() >> 8) % 4)); /* predictor 0-7, scale 2^9..2^12 */
    for (int k = 1; k < 8; k++)
      p[k] = (uint8_t)(next() >> 16);
  }
  rec(TAG('A', 'R', 'A', 'M'), 0, 0, ARAM_BYTES, aram);

  /* the list, the game's mode-0 shape */
  uint8_t list[0x180] = {0};
  {
    uint16_t w[64];
    int n = 0;
    w[n++] = 0, w[n++] = M_SETUP >> 16, w[n++] = M_SETUP & 0xFFFF;
    w[n++] = 7, w[n++] = M_SBUF >> 16, w[n++] = M_SBUF & 0xFFFF;
    w[n++] = 2, w[n++] = M_PB >> 16, w[n++] = M_PB & 0xFFFF;
    w[n++] = 3;
    w[n++] = 4, w[n++] = M_AUXA_SEND >> 16, w[n++] = M_AUXA_SEND & 0xFFFF, w[n++] = M_AUXA_RET >> 16,
    w[n++] = M_AUXA_RET & 0xFFFF;
    w[n++] = 5, w[n++] = M_AUXB_SEND >> 16, w[n++] = M_AUXB_SEND & 0xFFFF, w[n++] = M_AUXB_RET >> 16,
    w[n++] = M_AUXB_RET & 0xFFFF;
    w[n++] = 18, w[n++] = 0x8000, w[n++] = 0x000A, w[n++] = M_TABLE >> 16, w[n++] = M_TABLE & 0xFFFF;
    w[n++] = 14, w[n++] = M_SBUF >> 16, w[n++] = M_SBUF & 0xFFFF, w[n++] = M_OUT >> 16, w[n++] = M_OUT & 0xFFFF;
    w[n++] = 15;
    for (int i = 0; i < n; i++)
      put16(list + 2 * i, w[i]);
  }

  /* the voices */
  pb v[6];
  memset(v, 0, sizeof v);
  for (int k = 0; k < 6; k++) {
    pb_addr(&v[k], 0, k < 5 ? M_PB + 0x100u * (uint32_t)(k + 1) : 0);
    pb_addr(&v[k], 2, M_PB + 0x100u * (uint32_t)k);
    v[k].w[4] = 1;       /* linear */
    v[k].w[7] = 1;       /* running */
    v[k].w[50] = 0x7FFF; /* envelope */
    v[k].w[79] = 0x0800; /* gain */
  }
  const uint32_t pcm0 = A_PCM / 2, adpcm0 = A_ADPCM * 2;
  /* 0: PCM16 loop, even ratio, main L */
  v[0].w[6] = 0x0001, v[0].w[9] = 0x7FFF, v[0].w[55] = 1, v[0].w[56] = 0x0A;
  pb_addr(&v[0], 57, pcm0), pb_addr(&v[0], 59, pcm0 + PCM_SAMPLES - 1), pb_addr(&v[0], 61, pcm0);
  v[0].w[83] = 0x0001, v[0].w[84] = 0x60CC;
  /* 1: PCM16 loop, odd ratio, main R with the ramp variant, volume and envelope deltas */
  v[1].w[6] = 0x000A, v[1].w[11] = 0x2000, v[1].w[12] = 0x0010, v[1].w[50] = 0x4000, v[1].w[51] = 0x0004;
  v[1].w[55] = 1, v[1].w[56] = 0x0A;
  pb_addr(&v[1], 57, pcm0 + 100), pb_addr(&v[1], 59, pcm0 + 1500), pb_addr(&v[1], 61, pcm0 + 700);
  v[1].w[83] = 0x0000, v[1].w[84] = 0xB05F;
  /* 2: ADPCM one-shot with strong made-up predictors (overshoots), main + aux A + aux B, ends after ~30 lists */
  v[2].w[6] = 0x0633, v[2].w[9] = v[2].w[11] = 0x2026, v[2].w[13] = v[2].w[15] = 0x0E5C, v[2].w[17] = v[2].w[19] = 0x157D;
  v[2].w[56] = 0x00;
  pb_addr(&v[2], 57, adpcm0 + 2), pb_addr(&v[2], 59, adpcm0 + 16 * 180 + 9), pb_addr(&v[2], 61, adpcm0 + 2);
  for (int k = 0; k < 8; k++)
    v[2].w[63 + 2 * k] = (uint16_t)(0x0800 + 0x0100 * k), v[2].w[64 + 2 * k] = (uint16_t)(int16_t)(-0x0200 - 0x0080 * k);
  v[2].w[80] = 0x0000, v[2].w[83] = 0x0001, v[2].w[84] = 0x608B;
  /* 3: ADPCM loop (type 0: the loop's decoder state), aux B L+R with ramp, main L+R with ramp */
  v[3].w[6] = 0x0E0B, v[3].w[9] = v[3].w[11] = 0x1800, v[3].w[10] = 0xFFF8, v[3].w[17] = v[3].w[19] = 0x3000;
  v[3].w[18] = 0x0020, v[3].w[55] = 1, v[3].w[56] = 0x00;
  pb_addr(&v[3], 57, adpcm0 + 16 * 10 + 2), pb_addr(&v[3], 59, adpcm0 + 16 * 30 + 15), pb_addr(&v[3], 61, adpcm0 + 16 * 10 + 2);
  for (int k = 0; k < 16; k++)
    v[3].w[63 + k] = (uint16_t)(int16_t)((k & 1) ? -0x0300 + 40 * k : 0x0600 - 30 * k);
  v[3].w[90] = 0x0012, v[3].w[91] = 0x0100, v[3].w[92] = 0xFF00;
  v[3].w[83] = 0x0000, v[3].w[84] = 0xC000;
  /* 4: ADPCM stream-type loop (the loop counter), aux A L+R ramp, main L+R ramp */
  v[4].w[6] = 0x003B, v[4].w[9] = v[4].w[11] = 0x1000, v[4].w[13] = v[4].w[15] = 0x2400, v[4].w[14] = 0x0008;
  v[4].w[8] = 1, v[4].w[55] = 1, v[4].w[56] = 0x00;
  pb_addr(&v[4], 57, adpcm0 + 16 * 40 + 2), pb_addr(&v[4], 59, adpcm0 + 16 * 46 + 15), pb_addr(&v[4], 61, adpcm0 + 16 * 40 + 2);
  for (int k = 0; k < 16; k++)
    v[4].w[63 + k] = (uint16_t)(int16_t)((k & 1) ? -0x0200 : 0x0500);
  v[4].w[90] = 0x0021, v[4].w[83] = 0x0001, v[4].w[84] = 0x8000;
  /* 5: stopped */
  v[5].w[7] = 0, v[5].w[6] = 0x0003, v[5].w[56] = 0x0A;

  /* the compressor's table: 21 ramps of 160 made-up gains */
  static uint8_t table[21 * 320];
  for (int r = 0; r < 21; r++)
    for (int i = 0; i < 160; i++)
      put16(table + 320 * r + 2 * i, (uint16_t)(0x8000 - 600 * (r < 11 ? r : 21 - r) - i * (r % 3)));

  for (uint32_t L = 0; L < LISTS; L++) {
    if (L == 20) { /* the CPU changes the audio memory: a part of the PCM data */
      uint8_t change[64];
      for (int i = 0; i < 64; i++)
        change[i] = (uint8_t)(next() >> 16);
      rec(TAG('A', 'R', 'A', 'W'), L, A_PCM + 1200, sizeof change, change);
    }
    rec(TAG('M', 'A', 'I', 'L'), L, 0xCDD10003u, 0, NULL);
    rec(TAG('M', 'A', 'I', 'L'), L, 0xBABE0180u, 0, NULL);
    rec(TAG('M', 'A', 'I', 'L'), L, M_LIST, 0, NULL);
    if (L == 0) {
      rec(TAG('M', 'R', 'I', 'N'), L, M_LIST, sizeof list, list);
      for (int k = 0; k < 6; k++) {
        uint8_t b[244];
        pb_bytes(&v[k], b);
        rec(TAG('M', 'R', 'I', 'N'), L, M_PB + 0x100u * (uint32_t)k, sizeof b, b);
      }
      rec(TAG('M', 'R', 'I', 'N'), L, M_TABLE, sizeof table, table);
      static uint8_t zero[640];
      rec(TAG('M', 'R', 'I', 'N'), L, M_SBUF, sizeof zero, zero);
    }
    /* the bus setup: made-up depop triples, some buses cleared */
    uint8_t setup[54];
    for (int b = 0; b < 9; b++) {
      const int32_t value = (L + (uint32_t)b) % 3 ? (int32_t)(next() >> 20) - 2048 : 0;
      put32(setup + 6 * b, (uint32_t)value);
      put16(setup + 6 * b + 4, (uint16_t)(int16_t)(value ? -value / 160 : 0));
    }
    rec(TAG('M', 'R', 'I', 'N'), L, M_SETUP, sizeof setup, setup);
    /* the aux returns: made-up; list 12 large enough for the compressor */
    static uint8_t ret[0x780];
    for (int k = 0; k < 2; k++) {
      for (int i = 0; i < 480; i++)
        put32(ret + 4 * i, (uint32_t)(L == 12 && k == 0 && i < 320 ? 40000 - i : (int32_t)(next() >> 22) - 512));
      rec(TAG('M', 'R', 'I', 'N'), L, k ? M_AUXB_RET : M_AUXA_RET, sizeof ret, ret);
    }
    if (L >= 30 && L < 34) { /* a voice heard at half */
      const int32_t g = 16384;
      rec(TAG('G', 'A', 'I', 'N'), L, M_PB + 0x100, 4, &g);
    }
    rec(TAG('L', 'E', 'N', 'D'), L, 0, 0, NULL);
  }
  return fclose(f) ? 2 : 0;
}
