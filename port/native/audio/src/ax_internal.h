/* The AX mixer's parts (nax/nax.h), shared between its files.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * The stages, one file each:
 *   ax_list.c   the mailbox, the command list, the buses, the aux buses to the CPU and back, the compressor, the
 *               output (everything above the voices)
 *   ax_voice.c  one voice's control: the PB read and written back, the per-ms updates, running or not, the order of
 *               the stages below for each millisecond. It knows nothing of sample formats or the output rate.
 *   ax_accel.c  the sample source: ARAM addresses, the end and the loop, and decoding (ADPCM, PCM16, PCM8) to 16-bit
 *               input samples
 *   ax_src.c    the pitch conversion: input samples at the voice's ratio to 32 output samples per millisecond
 *   ax_mix.c    the volume envelope, and the mix into the buses with the volume ramps and the depop values
 *
 * Where each rule comes from is said at each function: "ucode" (the DSP program F-Zero GX uploads, read as a
 * description), "game library" (the game's AX library in the decompilation), "recordings" (the program's mixer
 * before this one, measured over the recorded corpus), "manual" (the public GameCube DSP manual, GFDL). */
#ifndef NAX_AX_INTERNAL_H
#define NAX_AX_INTERNAL_H

#include "nax/nax.h"

enum
{
  AX_MS = 5,             /* milliseconds per list */
  AX_MS_SAMPLES = 32,    /* output samples per millisecond */
  AX_BUSES = 9,
  AX_PB_DSP_WORDS = 104, /* the part of the PB the ucode reads and writes back (0xD0 bytes) */
};

/* The buses in the ucode's memory order. */
enum
{
  AX_MAIN_L,
  AX_MAIN_R,
  AX_MAIN_S,
  AX_AUXA_L,
  AX_AUXA_R,
  AX_AUXA_S,
  AX_AUXB_L,
  AX_AUXB_R,
  AX_AUXB_S,
};

/* Features the game never uses (none in the corpus, not chosen by its list builder): each is said once and counted
 * (nax_stats.unsupported). */
enum
{
  AX_U_POLYPHASE,  /* srcSelect 0: the coefficients are the DSP's ROM; linear is used */
  AX_U_SRC_NONE,   /* srcSelect 2: done as the ucode reads, not measured */
  AX_U_PCM8,       /* format 0x19: done as the ucode reads, not measured */
  AX_U_FORMAT,     /* any other format: silence, the address advancing as PCM16 */
  AX_U_ITD,        /* the inter-aural delay: L and R take the undelayed samples */
  AX_U_UPDATES,    /* per-ms updates: done as the ucode reads, not measured */
  AX_U_UPDATE_IDX, /* an update outside the PB's DSP part: ignored */
  AX_U_COMMAND,    /* commands 1, 8, 9, 16, 17, 19: skipped */
  AX_U_COMMAND_6,  /* command 6: done as the ucode reads, not measured */
  AX_U_RESUME,     /* a resume mail other than "continue" (task switch, reset): treated as continue */
  AX_U_CHAIN,      /* a PB chain longer than AX_MAX_PBS: cut */
  AX_U_COUNT
};

enum
{
  AX_MAX_PBS = 1024,
};

struct nax_mixer
{
  nax_config cfg;
  nax_stats stats;
  int32_t bus[AX_BUSES][NAX_FRAME_SAMPLES];
  int16_t out[NAX_FRAME_SAMPLES * 2]; /* L, R host order */
  uint32_t first_pb;                  /* command 2's address */
  uint16_t compressor_hold;           /* the compressor's hold counter, kept from list to list (ucode) */
  int mail_state;                     /* 0 waiting for 0xBABExxxx, 1 waiting for the list's address */
  uint16_t list_bytes;
  uint32_t said; /* the AX_U_ kinds said */
  int control;   /* nax_set_control: the voices' control step only (no decoding, no mixing) */
};

/* ---- memory (ax_list.c) ---- */
/* Main memory through the caller's map; NULL (counted) when it is not memory. */
uint8_t* ax_map(nax_mixer* m, uint32_t addr, uint32_t size);
/* 16- and 32-bit words in main memory, in the bus's byte order. */
uint16_t ax_get16(const nax_mixer* m, const uint8_t* p);
void ax_put16(const nax_mixer* m, uint8_t* p, uint16_t v);
int32_t ax_get32(const nax_mixer* m, const uint8_t* p);
void ax_put32(const nax_mixer* m, uint8_t* p, int32_t v);
/* A feature this mixer does not do as the console does: counted, said once. */
void ax_unsupported(nax_mixer* m, int kind);

/* The 40-bit accumulator's store as two words (ucode, in its 40-bit mode): a value beyond 32 bits keeps its low
 * word and saturates its high word. */
static inline int32_t ax_store40(int64_t v)
{
  if (v > INT32_MAX)
    return (int32_t)(0x7FFF0000u | ((uint32_t)v & 0xFFFFu));
  if (v < INT32_MIN)
    return (int32_t)(0x80000000u | ((uint32_t)v & 0xFFFFu));
  return (int32_t)v;
}

static inline int16_t ax_sat16(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

/* ---- the voices (ax_voice.c): command 3, the chain from command 2's PB ---- */
void ax_voices_run(nax_mixer* m);

/* ---- the sample source (ax_accel.c) ---- */
typedef struct ax_accel
{
  uint16_t format;
  uint32_t start, end, cur; /* in samples: nibbles for ADPCM, bytes for PCM8, 16-bit words for PCM16 */
  int16_t coef[16];
  uint16_t gain, pred_scale;
  int16_t yn1, yn2;
} ax_accel;
/* The accelerator's registers from the PB (words 56-82) and back (61-62, 80-82: what the ucode writes back). */
void ax_accel_load(ax_accel* a, const uint16_t pb[NAX_PB_WORDS]);
void ax_accel_store(const ax_accel* a, uint16_t pb[NAX_PB_WORDS]);
/* The next input sample. At the end of the data the voice's PB is changed as the ucode's handler changes it
 * (stopped, or its loop's decoder state). */
int16_t ax_accel_read(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS]);
/* The control step's sample: the address, end and loop as ax_accel_read moves them, nothing decoded. */
void ax_accel_skip(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS]);
void ax_accel_skip_n(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS], uint32_t n);

/* ---- the pitch conversion (ax_src.c) ---- */
/* 32 output samples for one millisecond, by the PB's srcSelect; reads the input through `a`, updates words 85-89. */
void ax_src_ms(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS], int16_t out[AX_MS_SAMPLES]);
/* The control step's millisecond: word 85 and the address as ax_src_ms moves them; no sample made (86-89 kept). */
void ax_src_ms_skip(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS]);

/* ---- envelope and mix (ax_mix.c) ---- */
/* The volume envelope over one millisecond's samples (words 50-51; word 50 moves on). */
void ax_envelope_ms(uint16_t pb[NAX_PB_WORDS], int16_t s[AX_MS_SAMPLES]);
/* The samples into the buses mixerCtrl chooses, at sample offset `at` of the frame; volumes and depop words in the
 * PB. `gain` (Q15) scales only what reaches the buses. */
void ax_mix_ms(nax_mixer* m, uint16_t pb[NAX_PB_WORDS], const int16_t s[AX_MS_SAMPLES], int at, int32_t gain);
/* The control step's millisecond: word 50 and the mixed buses' volume words as above; their depop words 0. */
void ax_envelope_ms_skip(uint16_t pb[NAX_PB_WORDS]);
void ax_mix_ms_skip(uint16_t pb[NAX_PB_WORDS]);

#endif
