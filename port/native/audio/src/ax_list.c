/* The AX mixer above the voices: the mailbox, the command list, the buses, the aux buses to the CPU and back, the
 * compressor and the output (nax/nax.h; the parts: ax_internal.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Sources: the ucode F-Zero GX uploads, read as a description (its mail loop, command table and command routines);
 * the game's AX library in the decompilation (which commands it sends: fn_8002123C); the recordings of the program's
 * mixer before this one (fzgx-docs agent_docs/licence-clean/ax/). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ax_internal.h"

/* ---- memory ---- */

/* The DSP's addresses are physical (the ucode masks the top bit off); the caller's map takes the CPU's cached
 * addresses, 0x80000000 | physical (recordings: every range the mixer before this one mapped, and the game's own
 * list mail, 0x8015FF00). */
uint8_t* ax_map(nax_mixer* m, uint32_t addr, uint32_t size)
{
  addr = (addr & 0x7FFFFFFFu) | 0x80000000u;
  uint8_t* p = m->cfg.bus.map ? m->cfg.bus.map(m->cfg.bus.user, addr, size) : NULL;
  if (!p)
    m->stats.unmapped++;
  return p;
}

uint16_t ax_get16(const nax_mixer* m, const uint8_t* p)
{
  if (m->cfg.bus.host_order) {
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
  }
  return (uint16_t)(p[0] << 8 | p[1]);
}

void ax_put16(const nax_mixer* m, uint8_t* p, uint16_t v)
{
  if (m->cfg.bus.host_order) {
    memcpy(p, &v, 2);
    return;
  }
  p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v;
}

int32_t ax_get32(const nax_mixer* m, const uint8_t* p)
{
  if (m->cfg.bus.host_order) {
    int32_t v;
    memcpy(&v, p, 4);
    return v;
  }
  return (int32_t)((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]);
}

void ax_put32(const nax_mixer* m, uint8_t* p, int32_t v)
{
  if (m->cfg.bus.host_order) {
    memcpy(p, &v, 4);
    return;
  }
  const uint32_t u = (uint32_t)v;
  p[0] = (uint8_t)(u >> 24), p[1] = (uint8_t)(u >> 16), p[2] = (uint8_t)(u >> 8), p[3] = (uint8_t)u;
}

void ax_unsupported(nax_mixer* m, int kind)
{
  static const char* const what[AX_U_COUNT] = {
      [AX_U_POLYPHASE] = "polyphase sample-rate conversion (srcSelect 0): its table is the DSP's ROM; linear used",
      [AX_U_SRC_NONE] = "srcSelect 2 (no conversion): done as the ucode reads, never measured",
      [AX_U_PCM8] = "8-bit samples: done as the ucode reads, never measured",
      [AX_U_FORMAT] = "an unknown sample format: silence",
      [AX_U_ITD] = "the inter-aural delay (ITD): left and right take the undelayed samples",
      [AX_U_UPDATES] = "per-millisecond PB updates: done as the ucode reads, never measured",
      [AX_U_UPDATE_IDX] = "a per-millisecond update outside the PB: ignored",
      [AX_U_COMMAND] = "command 1, 8, 9, 16, 17 or 19 (modes the game never sends): skipped",
      [AX_U_COMMAND_6] = "command 6 (main buses out): done as the ucode reads, never measured",
      [AX_U_RESUME] = "a resume mail other than continue: treated as continue",
      [AX_U_CHAIN] = "a PB chain longer than 1024: cut",
  };
  m->stats.unsupported++;
  if (kind < 0 || kind >= AX_U_COUNT || (m->said >> kind & 1))
    return;
  m->said |= 1u << kind;
  if (m->cfg.say) {
    char line[160];
    snprintf(line, sizeof line, "unsupported: %s", what[kind]);
    m->cfg.say(m->cfg.say_user, line);
  }
}

/* ---- the commands ---- */

/* An address argument: two words, high then low. */
static uint32_t arg32(const uint16_t* a) { return (uint32_t)a[0] << 16 | a[1]; }

/* Command 0, bus setup (ucode): nine (s32 value, s16 delta) triples for main L R S, aux A L R S, aux B L R S. A zero
 * value clears the bus; otherwise bus[i] = value + i * delta. The game builds the triples from the depop words the
 * PBs wrote back in the list before (game library, fn_80022028). */
static void cmd_bus_setup(nax_mixer* m, uint32_t addr)
{
  const uint8_t* p = ax_map(m, addr, AX_BUSES * 6);
  if (!p)
    return;
  for (int b = 0; b < AX_BUSES; b++) {
    const int32_t value = ax_get32(m, p + 6 * b);
    const int16_t delta = (int16_t)ax_get16(m, p + 6 * b + 4);
    if (!value) {
      memset(m->bus[b], 0, sizeof m->bus[b]);
      continue;
    }
    int64_t v = value;
    for (int i = 0; i < NAX_FRAME_SAMPLES; i++, v += delta)
      m->bus[b][i] = ax_store40(v);
  }
}

/* Command 7 (ucode): main L and R both become the 160 32-bit samples at the address; main S is cleared. */
static void cmd_main_from(nax_mixer* m, uint32_t addr)
{
  const uint8_t* p = ax_map(m, addr, NAX_FRAME_SAMPLES * 4);
  if (!p)
    return;
  for (int i = 0; i < NAX_FRAME_SAMPLES; i++)
    m->bus[AX_MAIN_L][i] = m->bus[AX_MAIN_R][i] = ax_get32(m, p + 4 * i);
  memset(m->bus[AX_MAIN_S], 0, sizeof m->bus[AX_MAIN_S]);
}

/* Three buses (L, R, S) out to main memory as 32-bit samples, L then R then S (ucode: commands 4, 5, 6). */
static void buses_out(nax_mixer* m, int first, uint32_t addr)
{
  uint8_t* p = ax_map(m, addr, 3 * NAX_FRAME_SAMPLES * 4);
  if (!p)
    return;
  for (int b = 0; b < 3; b++)
    for (int i = 0; i < NAX_FRAME_SAMPLES; i++)
      ax_put32(m, p + 4 * (b * NAX_FRAME_SAMPLES + i), m->bus[first + b][i]);
}

/* Commands 4 and 5, the aux buses to the CPU's effect callbacks and back (ucode): aux A's (or B's) L, R and S out to
 * `send`; then the 480 32-bit samples at `ret` (L, R, S) added into MAIN L, R and S. */
static void cmd_aux(nax_mixer* m, int first, uint32_t send, uint32_t ret)
{
  buses_out(m, first, send);
  const uint8_t* p = ax_map(m, ret, 3 * NAX_FRAME_SAMPLES * 4);
  if (!p)
    return;
  for (int b = 0; b < 3; b++)
    for (int i = 0; i < NAX_FRAME_SAMPLES; i++) {
      int32_t* x = &m->bus[AX_MAIN_L + b][i];
      *x = ax_store40((int64_t)*x + ax_get32(m, p + 4 * (b * NAX_FRAME_SAMPLES + i)));
    }
}

/* Command 18, the compressor (ucode). If any main L or R sample reaches the threshold in magnitude, ramp number
 * `hold` (the counter as it was) is applied and the counter is set to `release`; otherwise, while the counter is not
 * 0, it counts down and ramp 11 + counter (after the count) is applied. A ramp is 160 unsigned gains (Q15) from
 * the table (160 words each); L and R sample i become (s * gain_i) >> 15. */
static void cmd_compressor(nax_mixer* m, uint16_t threshold, uint16_t release, uint32_t table)
{
  int clip = 0;
  for (int b = AX_MAIN_L; b <= AX_MAIN_R && !clip; b++)
    for (int i = 0; i < NAX_FRAME_SAMPLES; i++) {
      const int64_t v = m->bus[b][i];
      if ((v < 0 ? -v : v) >= (int64_t)threshold) {
        clip = 1;
        break;
      }
    }
  unsigned ramp;
  if (clip) {
    ramp = m->compressor_hold;
    m->compressor_hold = release;
  } else if (m->compressor_hold) {
    m->compressor_hold--;
    ramp = 11u + m->compressor_hold;
  } else
    return;
  const uint8_t* g = ax_map(m, table + ramp * NAX_FRAME_SAMPLES * 2, NAX_FRAME_SAMPLES * 2);
  if (!g)
    return;
  m->stats.compressor_frames++;
  for (int b = AX_MAIN_L; b <= AX_MAIN_R; b++)
    for (int i = 0; i < NAX_FRAME_SAMPLES; i++)
      m->bus[b][i] = ax_store40(((int64_t)m->bus[b][i] * ax_get16(m, g + 2 * i)) >> 15);
}

/* A bus sample to the output (ucode): the 32-bit value shifted up 16 in the 40-bit accumulator, its high word stored
 * with saturation; sat16 for any bus within +-2^23. */
static int16_t to_output(int32_t x)
{
  int64_t v = (int64_t)x * 65536;
  v = (int64_t)((uint64_t)v << 24) >> 24; /* the accumulator's 40 bits */
  if (v > INT32_MAX)
    return 32767;
  if (v < INT32_MIN)
    return -32768;
  return (int16_t)(v >> 16);
}

/* Command 14, the output (ucode): main S to `sbuf` (the next list's command 7 reads it), then main R and L as 160
 * 16-bit pairs, R first, to `out`. The frame nax_output gives is the same, L first, host order (recordings: the
 * program's output record). */
static void cmd_output(nax_mixer* m, uint32_t sbuf, uint32_t out)
{
  uint8_t* s = ax_map(m, sbuf, NAX_FRAME_SAMPLES * 4);
  if (s)
    for (int i = 0; i < NAX_FRAME_SAMPLES; i++)
      ax_put32(m, s + 4 * i, m->bus[AX_MAIN_S][i]);
  for (int i = 0; i < NAX_FRAME_SAMPLES; i++) {
    m->out[2 * i] = to_output(m->bus[AX_MAIN_L][i]);
    m->out[2 * i + 1] = to_output(m->bus[AX_MAIN_R][i]);
  }
  uint8_t* o = ax_map(m, out, NAX_FRAME_SAMPLES * 4);
  if (o)
    for (int i = 0; i < NAX_FRAME_SAMPLES; i++) {
      ax_put16(m, o + 4 * i, (uint16_t)m->out[2 * i + 1]);
      ax_put16(m, o + 4 * i + 2, (uint16_t)m->out[2 * i]);
    }
}

/* The control step's list (nax_set_control): what the list hands the CPU is silence. The aux sends, the surround
 * buffer and the output buffer are written with zeros (the game's effect callbacks then run on silence), the frame
 * nax_output gives is zeros; the buses, command 0, command 7, the aux returns and the compressor are not run (nothing
 * of them reaches anything the game reads). */
static void zero_out(nax_mixer* m, uint32_t addr, uint32_t bytes)
{
  uint8_t* p = ax_map(m, addr, bytes);
  if (p)
    memset(p, 0, bytes);
}

static void run_words_control(nax_mixer* m, const uint16_t* w, size_t n)
{
  static const uint8_t args[20] = {2, 5, 2, 0, 4, 4, 2, 2, 4, 2, 0, 0, 0, 3, 4, 0, 4, 2, 4, 12};
  for (size_t k = 0; k < n;) {
    const uint16_t c = w[k];
    if (c > 19) {
      m->stats.unknown_commands++;
      return;
    }
    if (k + 1 + args[c] > n)
      return;
    const uint16_t* a = w + k + 1;
    k += 1u + args[c];
    switch (c) {
    case 2:
      m->first_pb = arg32(a);
      break;
    case 3:
      ax_voices_run(m);
      break;
    case 4:
    case 5:
      zero_out(m, arg32(a), 3 * NAX_FRAME_SAMPLES * 4);
      break;
    case 14:
      zero_out(m, arg32(a), NAX_FRAME_SAMPLES * 4);
      zero_out(m, arg32(a + 2), NAX_FRAME_SAMPLES * 4);
      memset(m->out, 0, sizeof m->out);
      break;
    case 15:
      return;
    case 0:
    case 7:
    case 10:
    case 11:
    case 12:
    case 18:
      break;
    case 13: /* (another list: never sent by the game) */
      ax_unsupported(m, AX_U_COMMAND);
      return;
    default:
      ax_unsupported(m, AX_U_COMMAND);
      break;
    }
  }
}

/* The argument count of each command (ucode: what each routine reads from the list). */
static const uint8_t k_args[20] = {2, 5, 2, 0, 4, 4, 2, 2, 4, 2, 0, 0, 0, 3, 4, 0, 4, 2, 4, 12};

/* Runs a list of host-order words. Command 13 continues with another list; the depth is bounded. */
void nax_list_aux(const uint16_t* w, size_t n, uint32_t send[2], uint32_t ret[2])
{
  send[0] = send[1] = ret[0] = ret[1] = 0;
  for (size_t k = 0; k < n;)
  {
    const uint16_t c = w[k];
    if (c > 19 || k + 1 + k_args[c] > n || c == 13 || c == 15)
      return;
    const uint16_t* a = w + k + 1;
    k += 1u + k_args[c];
    if (c == 4 || c == 5)
      send[c - 4] = arg32(a), ret[c - 4] = arg32(a + 2);
  }
}

int nax_list_compressor(const uint16_t* w, size_t n, uint16_t* threshold, uint16_t* release, uint32_t* table)
{
  for (size_t k = 0; k < n;)
  {
    const uint16_t c = w[k];
    if (c > 19 || k + 1 + k_args[c] > n || c == 13 || c == 15)
      return 0;
    const uint16_t* a = w + k + 1;
    k += 1u + k_args[c];
    if (c == 18)
    {
      *threshold = a[0], *release = a[1], *table = arg32(a + 2);
      return 1;
    }
  }
  return 0;
}

static void run_words(nax_mixer* m, const uint16_t* w, size_t n, int depth)
{
  if (m->control) {
    run_words_control(m, w, n);
    return;
  }
  for (size_t k = 0; k < n;) {
    const uint16_t c = w[k];
    if (c > 19) {
      m->stats.unknown_commands++; /* the ucode mails 0xBAADxxxx and halts */
      return;
    }
    if (k + 1 + k_args[c] > n)
      return;
    const uint16_t* a = w + k + 1;
    k += 1u + k_args[c];
    switch (c) {
    case 0:
      cmd_bus_setup(m, arg32(a));
      break;
    case 2:
      m->first_pb = arg32(a);
      break;
    case 3:
      ax_voices_run(m);
      break;
    case 4:
      cmd_aux(m, AX_AUXA_L, arg32(a), arg32(a + 2));
      break;
    case 5:
      cmd_aux(m, AX_AUXB_L, arg32(a), arg32(a + 2));
      break;
    case 6:
      ax_unsupported(m, AX_U_COMMAND_6);
      buses_out(m, AX_MAIN_L, arg32(a));
      break;
    case 7:
      cmd_main_from(m, arg32(a));
      break;
    case 10:
    case 11:
    case 12:
      break;
    case 13:
      if (depth < 8) {
        const uint32_t bytes = (a[2] + 3u) & 0xFFF0u;
        const uint8_t* p = ax_map(m, arg32(a), bytes);
        if (!p)
          return;
        uint16_t* next = (uint16_t*)malloc(bytes ? bytes : 2);
        if (!next)
          return;
        for (uint32_t i = 0; i < bytes / 2; i++)
          next[i] = ax_get16(m, p + 2 * i);
        run_words(m, next, bytes / 2, depth + 1);
        free(next);
      }
      return;
    case 14:
      cmd_output(m, arg32(a), arg32(a + 2));
      break;
    case 15:
      return;
    case 18:
      cmd_compressor(m, a[0], a[1], arg32(a + 2));
      break;
    default: /* 1, 8, 9, 16, 17, 19 */
      ax_unsupported(m, AX_U_COMMAND);
      break;
    }
  }
}

/* ---- the interface ---- */

nax_mixer* nax_create(const nax_config* config)
{
  if (!config || !config->aram || !config->aram_size || (config->aram_size & (config->aram_size - 1)))
    return NULL;
  nax_mixer* m = (nax_mixer*)calloc(1, sizeof *m);
  if (!m)
    return NULL;
  m->cfg = *config;
  return m;
}

void nax_destroy(nax_mixer* m) { free(m); }

void nax_reset(nax_mixer* m)
{
  memset(m->bus, 0, sizeof m->bus);
  memset(m->out, 0, sizeof m->out);
  m->first_pb = 0, m->compressor_hold = 0, m->mail_state = 0, m->list_bytes = 0;
}

void nax_run_words(nax_mixer* m, const uint16_t* words, size_t count)
{
  m->stats.lists++;
  run_words(m, words, count, 0);
}

void nax_run_list(nax_mixer* m, uint32_t addr, uint16_t words)
{
  const uint8_t* p = ax_map(m, addr, 2u * words);
  m->stats.lists++;
  if (!p)
    return;
  uint16_t w[0x800];
  const size_t n = words < 0x800 ? words : 0x800;
  for (size_t i = 0; i < n; i++)
    w[i] = ax_get16(m, p + 2 * i);
  run_words(m, w, n, 0);
}

/* The mailbox (ucode's mail loop, game library's DSP task): 0xBABE0000 | the list's length in bytes, then its address
 * (top bit masked), then the list runs. Between lists the CPU sends 0xCDD1000x: 3 continues (the only one the game
 * sends: recordings); 0 restarts, 1 switches task, 2 resets the DSP, all of which come back to waiting here. */
int nax_mail(nax_mixer* m, uint32_t mail)
{
  if (m->mail_state == 1) {
    m->mail_state = 0;
    nax_run_list(m, mail & 0x7FFFFFFFu, (uint16_t)(m->list_bytes / 2));
    return 1;
  }
  if ((mail >> 16) == 0xBABE) {
    m->list_bytes = (uint16_t)mail;
    m->mail_state = 1;
  } else if ((mail >> 16) == 0xCDD1 && (mail & 0xFFFF) != 3)
    ax_unsupported(m, AX_U_RESUME);
  return 0;
}

void nax_set_control(nax_mixer* m, int on) { m->control = on != 0; }
int nax_control(const nax_mixer* m) { return m->control; }

const int16_t* nax_output(const nax_mixer* m) { return m->out; }

const nax_stats* nax_get_stats(const nax_mixer* m) { return &m->stats; }

const int32_t* nax_bus_samples(const nax_mixer* m, int bus)
{
  return bus >= 0 && bus < AX_BUSES ? m->bus[bus] : NULL;
}
