/* nax_bench: an --ax-record file (the game's mixer inputs and outputs, list by list) through the mixer of this tree.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 *   nax_bench FILE.axr|- [--from N] [--to N] [--show N] [--first K] [--census] [--dump] [--hash] [--expect HEX]
 *
 * The file's format: fzgx-docs agent_docs/licence-clean/ax/TESTPLAN-ax.md section 2 (ARAM, ARAW, MAIL, MRIN, GAIN,
 * MOUT, OUT, LEND records). For each list: the audio memory and every main-memory range the recorded mixer read are
 * put in place, the list's mails are given to nax_mail, and then everything the recorded mixer wrote (MOUT) and its
 * output frame (OUT) are compared with what this mixer wrote. Afterwards the recorded bytes are put back, so that one
 * list's difference never moves the next list's inputs. "-" reads the file from stdin (zstd -dc FILE.axr.zst | ...).
 *
 * Reported per file: lists run; lists with any output sample different, the samples different and the largest
 * difference; lists with any written-back PB word different, by word; the aux sends, the surround buffer and the
 * output buffer in main memory; exact lists overall and in a row from the start; the mixer's time per list.
 *   --show N   the differences of list N in detail (each PB word, the first output samples)
 *   --first K  one line for each of the first K lists that differ (default 10)
 *   --hash     an FNV-1a hash of what the mixer made (output frames, written-back PBs, aux sends, surround
 *              buffer); --expect HEX: and exit 1 if it is not HEX (the synthetic check, nax_synth.c)
 *   --census   the running voices by sample format, loop and pitch ratio (what the game's voices present), their
 *              use of the surround buses, and what command 7 reads back (the list before's surround bus)
 *   --control  the control step (nax_set_control, sound-3): only the PB words it makes are compared (every word but
 *              the depop words 41-49 and the decoder's history 81-82, 86-89, which it does not make; those are
 *              counted apart as "not made"); the output, aux sends and buffers are not compared
 *   --chain    --control, and each list's PB inputs are the control step's own write-back of the list before, with
 *              only the words the game changed taken from the recording (a word whose recorded input differs from
 *              the recorded write-back before it): the control step running alone over the whole recording */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "nax/nax.h"

enum
{
  MAIN_SIZE = 32u << 20,
  ARAM_SIZE = 16u << 20,
  MAX_PBS = 512,
  PB_BYTES = NAX_PB_WORDS * 2,
};

#define TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

typedef struct range
{
  uint32_t addr, len;
  size_t at; /* offset of the bytes in the list's buffer */
} range;

typedef struct bench
{
  uint8_t* main;
  uint8_t* aram;
  nax_mixer* mixer;
  /* this list */
  uint32_t mails[64];
  int n_mails;
  range* mout;
  int n_mout, cap_mout;
  uint8_t* buf;
  size_t buf_len, buf_cap;
  int16_t out[NAX_FRAME_SAMPLES * 2];
  int have_out;
  struct { uint32_t addr; int32_t gain; } gains[MAX_PBS];
  int n_gains;
  uint32_t pb_addr[MAX_PBS];
  uint16_t pb_before[MAX_PBS][NAX_PB_WORDS];
  int n_pbs;
  /* totals */
  uint64_t lists, lists_exact, run_from_start, lists_out, samples_diff, lists_pb, lists_aux, lists_sbuf, lists_obuf,
      lists_other, unread;
  int in_run, max_diff;
  uint64_t pb_word_lists[NAX_PB_WORDS], pb_word_voices[NAX_PB_WORDS];
  double seconds;
  /* options */
  long from, to, show;
  int first, census, dump, hash_on, control, chain;
  uint8_t *rec_wb, *my_wb, *my_valid; /* --chain: the recorded write-back so far, mine, and where mine is (by byte) */
  uint64_t lists_notmade, notmade_voices, chained_words;
  uint64_t hash, expect;
  int have_expect;
  /* census */
  uint64_t c_fmt[3][2], c_ratio[8], c_voices, c_src[3], c_mixer_ramp;
  struct { uint32_t ratio; uint64_t n; } c_rt[3][4096]; /* distinct ratios by format */
  uint64_t c_sur_bits[3][2], c_sur_vol[3][2];          /* [main, aux A, aux B][ADPCM, PCM16]: S bit set; S volume */
  uint64_t c_s7_lists, c_s7_nonzero, c_s7_samples;     /* command 7's input: lists, lists not all 0, samples not 0 */
  int64_t c_s7_peak, c_out_peak;
} bench;

/* As the game's map: only the CPU's cached addresses (0x80000000 | physical), the form the recordings hold. */
static uint8_t* bus_map(void* user, uint32_t addr, uint32_t size)
{
  bench* b = (bench*)user;
  if ((addr & 0xFE000000u) != 0x80000000u)
    return NULL;
  const uint32_t a = addr & (MAIN_SIZE - 1);
  if ((uint64_t)a + size > MAIN_SIZE)
    return NULL;
  if (b->chain && size == PB_BYTES) {
    /* a PB as the control step left it, but for the words the game changed since (the recorded input differs from
     * the recorded write-back before it) */
    for (uint32_t x = a; x < a + 2u * 104u; x += 2)
      if (b->my_valid[x] && b->main[x] == b->rec_wb[x] && b->main[x + 1] == b->rec_wb[x + 1]) {
        b->main[x] = b->my_wb[x], b->main[x + 1] = b->my_wb[x + 1];
        b->chained_words++;
      }
  }
  return b->main + a;
}

/* --control: the PB words the control step does not make (the depop words, the decoder's history) */
static int not_made(int w) { return (w >= 41 && w <= 49) || w == 81 || w == 82 || (w >= 86 && w <= 89); }

static void hash_bytes(bench* b, const void* p, size_t n)
{
  const uint8_t* q = (const uint8_t*)p;
  for (size_t i = 0; i < n; i++)
    b->hash = (b->hash ^ q[i]) * 0x100000001B3ull; /* FNV-1a, 64 bits */
}

static void hook(void* user, uint32_t addr, const uint16_t pb[NAX_PB_WORDS], int after)
{
  bench* b = (bench*)user;
  if (after && b->hash_on)
    hash_bytes(b, pb, 104 * sizeof pb[0]); /* the words the mixer writes back */
  if (after || b->n_pbs == MAX_PBS)
    return;
  b->pb_addr[b->n_pbs] = addr & (MAIN_SIZE - 1);
  memcpy(b->pb_before[b->n_pbs], pb, sizeof b->pb_before[0]);
  b->n_pbs++;
}

static int32_t gain_of(void* user, uint32_t addr, const uint16_t pb[NAX_PB_WORDS])
{
  bench* b = (bench*)user;
  (void)pb;
  for (int i = 0; i < b->n_gains; i++)
    if (b->gains[i].addr == addr)
      return b->gains[i].gain;
  return 32768;
}

static uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }

/* The addresses the list names (from its words in main memory): what each written range is. */
typedef struct list_info
{
  uint32_t aux_send[2], sbuf_out, out_buf, sbuf_in, first_pb;
} list_info;

static void list_parse(bench* b, list_info* li)
{
  memset(li, 0, sizeof *li);
  uint32_t addr = 0, bytes = 0;
  for (int i = 0; i < b->n_mails; i++)
    if ((b->mails[i] >> 16) == 0xBABE && i + 1 < b->n_mails)
      bytes = b->mails[i] & 0xFFFF, addr = b->mails[i + 1] & 0x7FFFFFFF;
  if (!bytes)
    return;
  const uint8_t* w = bus_map(b, addr | 0x80000000u, bytes);
  if (!w)
    return;
  static const int args[20] = {2, 5, 2, 0, 4, 4, 2, 2, 4, 2, 0, 0, 0, 3, 4, 0, 4, 2, 4, 12};
  for (uint32_t k = 0; k + 2 <= bytes;) {
    const uint16_t c = be16(w + k);
    if (c > 19 || c == 15)
      break;
    const uint8_t* a = w + k + 2;
#define ARG32(n) (((uint32_t)be16(a + 4 * (n)) << 16 | be16(a + 4 * (n) + 2)) & (MAIN_SIZE - 1))
    if (c == 4 || c == 5)
      li->aux_send[c - 4] = ARG32(0);
    if (c == 14)
      li->sbuf_out = ARG32(0), li->out_buf = ARG32(1);
    if (c == 7)
      li->sbuf_in = ARG32(0);
    if (c == 2)
      li->first_pb = ARG32(0);
#undef ARG32
    k += 2u * (1u + (uint32_t)args[c]);
  }
}

/* which PB holds the byte at x: the last PB starting at or below it, within its 244 bytes */
static int pb_of(const bench* b, uint32_t x)
{
  int best = -1;
  for (int i = 0; i < b->n_pbs; i++)
    if (b->pb_addr[i] <= x && x < b->pb_addr[i] + PB_BYTES && (best < 0 || b->pb_addr[i] > b->pb_addr[best]))
      best = i;
  return best;
}

static void census_ratio(bench* b, int f, uint32_t ratio)
{
  for (uint32_t h = (ratio * 2654435761u) >> 20, k = 0; k < 4096; k++, h = (h + 1) & 4095) {
    if (b->c_rt[f][h].n && b->c_rt[f][h].ratio != ratio)
      continue;
    b->c_rt[f][h].ratio = ratio;
    b->c_rt[f][h].n++;
    return;
  }
}

static void census(bench* b)
{
  for (int i = 0; i < b->n_pbs; i++) {
    const uint16_t* p = b->pb_before[i];
    if (p[NAX_PB_RUNNING] != 1)
      continue;
    b->c_voices++;
    const int f = p[NAX_PB_FORMAT] == 0 ? 0 : p[NAX_PB_FORMAT] == 0x0A ? 1 : 2;
    b->c_fmt[f][p[NAX_PB_LOOPING] == 1]++;
    const uint32_t ratio = (uint32_t)p[NAX_PB_SRC] << 16 | p[NAX_PB_SRC + 1];
    /* buckets: <0.25, <0.5, <0.75, <1.0, =1.0, <=1.5, <=2.0, >2.0 */
    const int r = ratio < 0x4000 ? 0 : ratio < 0x8000 ? 1 : ratio < 0xC000 ? 2 : ratio < 0x10000 ? 3 : ratio == 0x10000 ? 4
                  : ratio <= 0x18000 ? 5 : ratio <= 0x20000 ? 6 : 7;
    b->c_ratio[r]++;
    census_ratio(b, f, ratio);
    b->c_src[p[NAX_PB_SRC_TYPE] < 3 ? p[NAX_PB_SRC_TYPE] : 2]++;
    const uint16_t mc = p[NAX_PB_MIXER_CONTROL];
    b->c_mixer_ramp += (mc & 0x0008) != 0;
    if (f < 2) {
      /* the surround: main S (bit 2, volume word 23), aux A S (bit 7, word 25), aux B S (bit 12, word 21) */
      b->c_sur_bits[0][f] += (mc & 0x0004) != 0, b->c_sur_vol[0][f] += p[23] != 0;
      b->c_sur_bits[1][f] += (mc & 0x0080) != 0, b->c_sur_vol[1][f] += p[25] != 0;
      b->c_sur_bits[2][f] += (mc & 0x1000) != 0, b->c_sur_vol[2][f] += p[21] != 0;
    }
  }
}

/* command 7's input (the surround buffer the list before wrote), before the list runs */
static void census_sbuf(bench* b, const list_info* li)
{
  if (!li->sbuf_in)
    return;
  const uint8_t* p = bus_map(b, li->sbuf_in | 0x80000000u, NAX_FRAME_SAMPLES * 4);
  if (!p)
    return;
  int nz = 0;
  for (int i = 0; i < NAX_FRAME_SAMPLES; i++) {
    const int64_t v = (int32_t)((uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3]);
    nz += v != 0;
    if ((v < 0 ? -v : v) > b->c_s7_peak)
      b->c_s7_peak = v < 0 ? -v : v;
  }
  b->c_s7_lists++;
  b->c_s7_nonzero += nz != 0;
  b->c_s7_samples += (uint64_t)nz;
}

static void list_end(bench* b)
{
  const long n = (long)b->lists;
  const int in_window = n >= b->from && (b->to < 0 || n <= b->to);
  list_info li;
  list_parse(b, &li);
  if (in_window && b->census)
    census_sbuf(b, &li);
  if (in_window) {
    b->n_pbs = 0;
    struct timespec ta = {0, 0}, tb = {0, 0};
    timespec_get(&ta, TIME_UTC); /* C11's clock, also on Windows */
    for (int i = 0; i < b->n_mails; i++)
      nax_mail(b->mixer, b->mails[i]);
    timespec_get(&tb, TIME_UTC);
    if (b->control) {
      /* (no hook in control mode, so the step's own fast path is what is timed: the PBs found by their chain) */
      b->n_pbs = 0;
      for (uint32_t a = li.first_pb; a && b->n_pbs < MAX_PBS && a + PB_BYTES <= MAIN_SIZE;) {
        b->pb_addr[b->n_pbs] = a;
        for (int w = 0; w < NAX_PB_WORDS; w++)
          b->pb_before[b->n_pbs][w] = be16(b->main + a + 2 * w);
        b->n_pbs++;
        a = ((uint32_t)be16(b->main + a) << 16 | be16(b->main + a + 2)) & (MAIN_SIZE - 1);
      }
    }
    if (b->hash_on) {
      hash_bytes(b, nax_output(b->mixer), NAX_FRAME_SAMPLES * 4);
      const uint32_t at[3] = {li.aux_send[0], li.aux_send[1], li.sbuf_out};
      for (int k = 0; k < 3; k++)
        if (at[k])
          hash_bytes(b, b->main + at[k], k < 2 ? 0x780 : 0x280);
    }
    b->seconds += (double)(tb.tv_sec - ta.tv_sec) + 1e-9 * (double)(tb.tv_nsec - ta.tv_nsec);
    if (b->census) {
      census(b);
      for (int i = 0; i < NAX_FRAME_SAMPLES * 2; i++) {
        const int64_t v = b->out[i];
        if ((v < 0 ? -v : v) > b->c_out_peak)
          b->c_out_peak = v < 0 ? -v : v;
      }
    }
  }
  int d_out = 0, d_pb = 0, d_aux = 0, d_sbuf = 0, d_obuf = 0, d_other = 0, first_out = -1, worst = 0, d_nm = 0;
  static uint8_t pb_bad[MAX_PBS][NAX_PB_WORDS];
  if (in_window) {
    memset(pb_bad, 0, sizeof pb_bad);
    const int16_t* mine = nax_output(b->mixer);
    if (b->have_out && !b->control)
      for (int i = 0; i < NAX_FRAME_SAMPLES * 2; i++) {
        const int d = abs((int)mine[i] - (int)b->out[i]);
        if (d) {
          d_out++;
          if (first_out < 0)
            first_out = i;
          if (d > worst)
            worst = d;
        }
      }
    for (int r = 0; r < b->n_mout; r++) {
      const range* g = &b->mout[r];
      const uint8_t* rec = b->buf + g->at;
      const uint32_t a = g->addr & (MAIN_SIZE - 1);
      for (uint32_t k = 0; k < g->len; k++) {
        const uint32_t x = a + k;
        if (b->main[x] == rec[k])
          continue;
        const int p = pb_of(b, x);
        if (p >= 0 && b->control && not_made((int)(x - b->pb_addr[p]) / 2)) {
          d_nm++;
          if (!pb_bad[p][(x - b->pb_addr[p]) / 2])
            b->notmade_voices++;
          pb_bad[p][(x - b->pb_addr[p]) / 2] = 2;
        } else if (b->control && p < 0) {
          /* (the output, aux sends and buffers: not the control step's) */
        } else if (p >= 0) {
          pb_bad[p][(x - b->pb_addr[p]) / 2] = 1;
          d_pb++;
        } else if ((li.aux_send[0] && x - li.aux_send[0] < 0x780) || (li.aux_send[1] && x - li.aux_send[1] < 0x780))
          d_aux++;
        else if (li.sbuf_out && x - li.sbuf_out < 0x280)
          d_sbuf++;
        else if (li.out_buf && x - li.out_buf < 0x280)
          d_obuf++;
        else
          d_other++;
      }
    }
    if (d_pb)
      for (int w = 0; w < NAX_PB_WORDS; w++) {
        int any = 0;
        for (int p = 0; p < b->n_pbs; p++)
          if (pb_bad[p][w] == 1)
            b->pb_word_voices[w]++, any = 1;
        b->pb_word_lists[w] += any;
      }
    const int exact = !d_out && !d_pb && !d_aux && !d_sbuf && !d_obuf && !d_other;
    b->lists_notmade += d_nm != 0;
    b->lists_exact += exact;
    if (n == b->from)
      b->in_run = 1;
    if (!exact)
      b->in_run = 0;
    b->run_from_start += b->in_run;
    b->lists_out += d_out != 0;
    b->samples_diff += (uint64_t)d_out;
    if (worst > b->max_diff)
      b->max_diff = worst;
    b->lists_pb += d_pb != 0, b->lists_aux += d_aux != 0, b->lists_sbuf += d_sbuf != 0;
    b->lists_obuf += d_obuf != 0, b->lists_other += d_other != 0;
    if (!exact && b->first > 0) {
      b->first--;
      printf("list %ld: out %d samples (first %d: mine %d rec %d, max %d); PB bytes %d; aux %d; sbuf %d; outbuf %d; "
             "other %d\n",
             n, d_out, first_out, first_out >= 0 ? nax_output(b->mixer)[first_out] : 0,
             first_out >= 0 ? b->out[first_out] : 0, worst, d_pb, d_aux, d_sbuf, d_obuf, d_other);
    }
    if (n == b->show) {
      printf("---- list %ld: %d PBs\n", n, b->n_pbs);
      for (int p = 0; p < b->n_pbs; p++) {
        int any = 0;
        for (int w = 0; w < NAX_PB_WORDS; w++)
          any |= pb_bad[p][w];
        const uint16_t* q = b->pb_before[p];
        printf("PB %08X state %u fmt %02X loop %u type %u src %u mc %04X ratio %08X ve %04X/%04X%s\n", b->pb_addr[p],
               q[7], q[56], q[55], q[8], q[4], q[6], (uint32_t)q[83] << 16 | q[84], q[50], q[51],
               any ? "  DIFFERS:" : "");
        if (q[7] == 1) {
          printf("    mix");
          for (int w = 9; w < 27; w++)
            printf(" %04X", q[w]);
          printf("\n");
        }
        for (int w = 0; w < NAX_PB_WORDS; w++)
          if (pb_bad[p][w]) {
            /* recorded word from MOUT, mine from the image */
            const uint32_t x = b->pb_addr[p] + 2u * (uint32_t)w;
            int rv = -1;
            for (int r = 0; r < b->n_mout; r++) {
              const range* g = &b->mout[r];
              const uint32_t a = g->addr & (MAIN_SIZE - 1);
              if (x >= a && x + 2 <= a + g->len)
                rv = be16(b->buf + g->at + (x - a));
            }
            printf("    word %3d: before %04X mine %04X rec %04X\n", w, q[w], be16(b->main + x), (unsigned)rv);
          }
      }
      for (int k = 0; k < 2; k++) {
        const uint32_t s0 = li.aux_send[k];
        int shown_aux = 0;
        for (int r = 0; s0 && r < b->n_mout; r++) {
          const range* g = &b->mout[r];
          const uint32_t a = g->addr & (MAIN_SIZE - 1);
          for (uint32_t x = s0; x < s0 + 0x780 && shown_aux < 24; x += 4)
            if (x >= a && x + 4 <= a + g->len && memcmp(b->main + x, b->buf + g->at + (x - a), 4)) {
              const uint8_t* q = b->buf + g->at + (x - a);
              const int32_t rv = (int32_t)((uint32_t)q[0] << 24 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 8 | q[3]);
              const uint8_t* p = b->main + x;
              const int32_t mv = (int32_t)((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]);
              printf("  aux %c %c[%u]: mine %d rec %d\n", 'A' + k, "LRS"[(x - s0) / 640], (x - s0) % 640 / 4, mv, rv);
              shown_aux++;
            }
        }
      }
      if (b->dump) {
        /* every sample of the output and the aux sends, mine then recorded: "D name index mine rec" */
        for (int i = 0; i < NAX_FRAME_SAMPLES * 2; i++)
          printf("D out%c %d %d %d\n", i & 1 ? 'R' : 'L', i / 2, nax_output(b->mixer)[i], b->out[i]);
        for (int k = 0; k < 2; k++)
          for (int r = 0; li.aux_send[k] && r < b->n_mout; r++) {
            const range* g = &b->mout[r];
            const uint32_t a = g->addr & (MAIN_SIZE - 1), s0 = li.aux_send[k];
            for (uint32_t x = s0; x < s0 + 0x780; x += 4)
              if (x >= a && x + 4 <= a + g->len) {
                const uint8_t* q = b->buf + g->at + (x - a);
                const uint8_t* p = b->main + x;
                printf("D aux%c%c %u %d %d\n", 'A' + k, "LRS"[(x - s0) / 640], (x - s0) % 640 / 4,
                       (int32_t)((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]),
                       (int32_t)((uint32_t)q[0] << 24 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 8 | q[3]));
              }
          }
      }
      int shown = 0;
      for (int i = 0; i < NAX_FRAME_SAMPLES * 2 && shown < 24; i++)
        if (nax_output(b->mixer)[i] != b->out[i])
          printf("  out[%d] (%s %d): mine %d rec %d\n", i, i & 1 ? "R" : "L", i / 2, nax_output(b->mixer)[i],
                 b->out[i]),
              shown++;
    }
  }
  /* --chain: this list's PBs as the control step wrote them back, and the recorded write-back, for the next list */
  if (b->chain && in_window) {
    for (int p = 0; p < b->n_pbs; p++) {
      const uint32_t a = b->pb_addr[p];
      memcpy(b->my_wb + a, b->main + a, 2u * 104u);
      memset(b->my_valid + a, 1, 2u * 104u);
    }
    for (int r = 0; r < b->n_mout; r++)
      memcpy(b->rec_wb + (b->mout[r].addr & (MAIN_SIZE - 1)), b->buf + b->mout[r].at, b->mout[r].len);
  }
  /* the recorded results replace this mixer's, so the next list starts from the recorded state */
  for (int r = 0; r < b->n_mout; r++)
    memcpy(b->main + (b->mout[r].addr & (MAIN_SIZE - 1)), b->buf + b->mout[r].at, b->mout[r].len);
  if (in_window)
    b->lists++;
  else
    b->lists++;
  b->n_mails = 0, b->n_mout = 0, b->buf_len = 0, b->have_out = 0, b->n_gains = 0;
}

static void* buf_add(bench* b, size_t n)
{
  if (b->buf_len + n > b->buf_cap) {
    b->buf_cap = (b->buf_len + n) * 2;
    b->buf = (uint8_t*)realloc(b->buf, b->buf_cap);
    if (!b->buf) {
      fprintf(stderr, "out of memory\n");
      exit(2);
    }
  }
  void* p = b->buf + b->buf_len;
  b->buf_len += n;
  return p;
}

int main(int argc, char** argv)
{
  if (argc < 2) {
    fprintf(stderr, "nax_bench FILE.axr|- [--from N] [--to N] [--show N] [--first K] [--census] [--dump] [--hash] [--expect HEX]\n");
    return 2;
  }
  static bench b;
  b.hash = 0xCBF29CE484222325ull;
  b.from = 0, b.to = -1, b.show = -1, b.first = 10;
  for (int i = 2; i < argc; i++) {
    if (!strcmp(argv[i], "--from") && i + 1 < argc)
      b.from = atol(argv[++i]);
    else if (!strcmp(argv[i], "--to") && i + 1 < argc)
      b.to = atol(argv[++i]);
    else if (!strcmp(argv[i], "--show") && i + 1 < argc)
      b.show = atol(argv[++i]);
    else if (!strcmp(argv[i], "--first") && i + 1 < argc)
      b.first = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--hash"))
      b.hash_on = 1;
    else if (!strcmp(argv[i], "--expect") && i + 1 < argc)
      b.hash_on = 1, b.have_expect = 1, b.expect = strtoull(argv[++i], NULL, 16);
    else if (!strcmp(argv[i], "--dump"))
      b.dump = 1;
    else if (!strcmp(argv[i], "--census"))
      b.census = 1;
    else if (!strcmp(argv[i], "--control"))
      b.control = 1;
    else if (!strcmp(argv[i], "--chain"))
      b.control = b.chain = 1;
    else {
      fprintf(stderr, "unknown argument %s\n", argv[i]);
      return 2;
    }
  }
  FILE* f = strcmp(argv[1], "-") ? fopen(argv[1], "rb") : stdin;
  if (!f) {
    fprintf(stderr, "cannot read %s\n", argv[1]);
    return 2;
  }
  setvbuf(f, NULL, _IOFBF, 1u << 22);
  uint8_t head[16];
  if (fread(head, 1, 16, f) != 16 || memcmp(head, "AXREC1", 6)) {
    fprintf(stderr, "%s: not an --ax-record file\n", argv[1]);
    return 2;
  }
  b.main = (uint8_t*)calloc(1, MAIN_SIZE);
  b.aram = (uint8_t*)calloc(1, ARAM_SIZE);
  if (!b.main || !b.aram)
    return 2;
  nax_config cfg;
  memset(&cfg, 0, sizeof cfg);
  cfg.bus.user = &b;
  cfg.bus.map = bus_map;
  cfg.bus.host_order = 0;
  cfg.aram = b.aram;
  cfg.aram_size = ARAM_SIZE;
  cfg.pb_hook = b.control ? NULL : hook;
  cfg.hook_user = &b;
  cfg.voice_gain = gain_of;
  cfg.gain_user = &b;
  b.mixer = nax_create(&cfg);
  if (!b.mixer) {
    fprintf(stderr, "the mixer did not start\n");
    return 2;
  }
  if (b.control)
    nax_set_control(b.mixer, 1);
  if (b.chain) {
    b.rec_wb = (uint8_t*)calloc(1, MAIN_SIZE);
    b.my_wb = (uint8_t*)calloc(1, MAIN_SIZE);
    b.my_valid = (uint8_t*)calloc(1, MAIN_SIZE);
    if (!b.rec_wb || !b.my_wb || !b.my_valid)
      return 2;
  }
  uint32_t h[4];
  while (fread(h, 4, 4, f) == 4) {
    const uint32_t tag = h[0], a = h[2], len = h[3];
    if (b.to >= 0 && (long)b.lists > b.to)
      break;
    if (tag == TAG('A', 'R', 'A', 'M') || tag == TAG('A', 'R', 'A', 'W')) {
      if ((uint64_t)a + len > ARAM_SIZE || fread(b.aram + a, 1, len, f) != len) {
        fprintf(stderr, "bad ARAM record\n");
        return 2;
      }
    } else if (tag == TAG('M', 'R', 'I', 'N')) {
      const uint32_t m = a & (MAIN_SIZE - 1);
      if ((uint64_t)m + len > MAIN_SIZE || fread(b.main + m, 1, len, f) != len) {
        fprintf(stderr, "bad MRIN record\n");
        return 2;
      }
    } else if (tag == TAG('M', 'O', 'U', 'T')) {
      if (b.n_mout == b.cap_mout) {
        b.cap_mout = b.cap_mout ? 2 * b.cap_mout : 256;
        b.mout = (range*)realloc(b.mout, (size_t)b.cap_mout * sizeof *b.mout);
      }
      const size_t at = b.buf_len;
      void* p = buf_add(&b, len);
      if (fread(p, 1, len, f) != len)
        break;
      b.mout[b.n_mout].addr = a, b.mout[b.n_mout].len = len, b.mout[b.n_mout].at = at;
      b.n_mout++;
    } else if (tag == TAG('M', 'A', 'I', 'L')) {
      if (b.n_mails < 64)
        b.mails[b.n_mails++] = a;
    } else if (tag == TAG('G', 'A', 'I', 'N')) {
      int32_t g = 32768;
      if (len != 4 || fread(&g, 4, 1, f) != 1)
        break;
      if (b.n_gains < MAX_PBS)
        b.gains[b.n_gains].addr = a, b.gains[b.n_gains].gain = g, b.n_gains++;
    } else if (tag == TAG('O', 'U', 'T', ' ')) {
      if (len != sizeof b.out || fread(b.out, 1, len, f) != len)
        break;
      b.have_out = 1;
    } else if (tag == TAG('L', 'E', 'N', 'D')) {
      list_end(&b);
    } else {
      fprintf(stderr, "unknown record %08X at list %" PRIu64 "\n", tag, b.lists);
      return 2;
    }
  }
  const uint64_t ran = b.to >= 0 ? (uint64_t)(b.to - b.from + 1) : b.lists - (uint64_t)b.from;
  const uint64_t run = ran < b.lists ? ran : b.lists;
  printf("%s: lists %" PRIu64 " (from %ld)\n", argv[1], run, b.from);
  printf("  exact %" PRIu64 ", exact in a row from the start %" PRIu64 "\n", b.lists_exact, b.run_from_start);
  printf("  output: lists different %" PRIu64 ", samples different %" PRIu64 ", largest difference %d\n", b.lists_out,
         b.samples_diff, b.max_diff);
  printf("  PB write-back: lists different %" PRIu64 "%s\n", b.lists_pb,
         b.control ? " (the control step's words: all but 41-49, 81-82, 86-89)" : "");
  if (b.control)
    printf("  not made by the control step (41-49, 81-82, 86-89): lists %" PRIu64 ", voice-words %" PRIu64 "%s\n",
           b.lists_notmade, b.notmade_voices, b.chain ? "" : "");
  if (b.chain)
    printf("  chained: %" PRIu64 " PB words taken from the control step's own write-back\n", b.chained_words);
  for (int w = 0; w < NAX_PB_WORDS; w++)
    if (b.pb_word_lists[w])
      printf("    word %3d: %" PRIu64 " lists, %" PRIu64 " voice-lists\n", w, b.pb_word_lists[w], b.pb_word_voices[w]);
  printf("  aux sends: lists different %" PRIu64 "; surround buffer %" PRIu64 "; output buffer %" PRIu64
         "; other memory %" PRIu64 "\n",
         b.lists_aux, b.lists_sbuf, b.lists_obuf, b.lists_other);
  const nax_stats* s = nax_get_stats(b.mixer);
  printf("  mixer: %.2f us per list (%" PRIu64 " PB visits, %" PRIu64 " running voice-ms, unmapped %" PRIu64
         ", unknown commands %" PRIu64 ", unsupported %" PRIu64 ", compressor frames %" PRIu64 ")\n",
         run ? 1e6 * b.seconds / (double)run : 0.0, s->voices, s->voice_ms_running, s->unmapped, s->unknown_commands,
         s->unsupported, s->compressor_frames);
  if (b.census) {
    printf("  census: running voice-lists %" PRIu64 "\n", b.c_voices);
    static const char* fn[3] = {"ADPCM", "PCM16", "other"};
    for (int i = 0; i < 3; i++)
      printf("    %-6s one-shot %" PRIu64 ", looped %" PRIu64 "\n", fn[i], b.c_fmt[i][0], b.c_fmt[i][1]);
    static const char* rn[8] = {"<0.25", "<0.5", "<0.75", "<1", "=1", "<=1.5", "<=2", ">2"};
    printf("    ratio:");
    for (int i = 0; i < 8; i++)
      printf(" %s %" PRIu64, rn[i], b.c_ratio[i]);
    printf("\n    srcSelect 0/1/2: %" PRIu64 "/%" PRIu64 "/%" PRIu64 "; mixer ramp bit %" PRIu64 "\n", b.c_src[0],
           b.c_src[1], b.c_src[2], b.c_mixer_ramp);
    for (int f = 0; f < 3; f++) {
      /* the most used ratios of each format, as input sample rates (ratio * 32 kHz) */
      uint64_t done = 0, total = 0, distinct = 0;
      for (int k = 0; k < 4096; k++)
        total += b.c_rt[f][k].n, distinct += b.c_rt[f][k].n != 0;
      if (!total)
        continue;
      printf("    %s: %" PRIu64 " distinct ratios; most used:", fn[f], distinct);
      for (int top = 0; top < 8; top++) {
        int best = -1;
        for (int k = 0; k < 4096; k++)
          if (b.c_rt[f][k].n && (best < 0 || b.c_rt[f][k].n > b.c_rt[f][best].n))
            best = k;
        if (best < 0)
          break;
        printf(" %05X=%.0fHz:%" PRIu64, b.c_rt[f][best].ratio, b.c_rt[f][best].ratio * (32000.0 / 65536.0),
               b.c_rt[f][best].n);
        done += b.c_rt[f][best].n;
        b.c_rt[f][best].n = 0;
      }
      printf(" (these %.1f%%)\n", 100.0 * (double)done / (double)total);
    }
    static const char* sn[3] = {"main S", "aux A S", "aux B S"};
    for (int k = 0; k < 3; k++)
      printf("    %-7s: mixerCtrl bit set ADPCM %" PRIu64 ", PCM16 %" PRIu64 "; volume not 0 ADPCM %" PRIu64
             ", PCM16 %" PRIu64 "\n",
             sn[k], b.c_sur_bits[k][0], b.c_sur_bits[k][1], b.c_sur_vol[k][0], b.c_sur_vol[k][1]);
    printf("    command 7 input: lists %" PRIu64 ", not all 0 %" PRIu64 ", samples not 0 %" PRIu64 ", peak %" PRId64
           "; output peak %" PRId64 "\n",
           b.c_s7_lists, b.c_s7_nonzero, b.c_s7_samples, b.c_s7_peak, b.c_out_peak);
  }
  nax_destroy(b.mixer);
  if (b.hash_on)
    printf("  hash of what the mixer made: %016" PRIX64 "%s\n", b.hash,
           !b.have_expect ? "" : b.hash == b.expect ? " (as expected)" : " (NOT as expected)");
  if (b.have_expect && b.hash != b.expect)
    return 1;
  return b.lists_exact == run ? 0 : 1;
}
