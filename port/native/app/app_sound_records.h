/* app_sound_records.h: the sound's records (app_sound_records.c): what the game's AX library changed in each voice for
 * each command list, the writes into ARAM by list, and the check that rebuilds the sound from them alone.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_SOUND_RECORDS_H
#define APP_SOUND_RECORDS_H
#include <stdint.h>
#include "nax/nax.h"

enum
{
  SND_VOICES = 64,         /* the AX library's voices (fn_80022EA4: 0x40 PBs of 0xEC bytes, 0x40 AXVPBs of 0x224) */
  SND_PB_WORDS = 104,      /* the PB words the DSP reads and writes back */
  SND_LIST_WORDS = 0x180,  /* the command list (0xBABE0180: 0x180 bytes; the buffer holds 0x300) */
};

/* One voice's change in one list: the words the CPU wrote since the DSP's write-back before (by the sync's flags,
 * fn_800224EC, or by a changed value: fn_80022BF4's direct writes), and the PB as the DSP reads it now. */
typedef struct snd_voice_change
{
  uint8_t voice;    /* 0..63: the PB at 0x80164D60 + 0xEC * voice */
  uint8_t depop;    /* the CPU added this voice's depop words (41-49) to the next buses before its writes (fn_80022450) */
  uint16_t flagged; /* words named by the sync's flags (the rest of the mask: changed values) */
  uint32_t mask[4]; /* bit w: word w (0..103) was written by the CPU */
  uint16_t pb[SND_PB_WORDS]; /* the PB's words (host order) as the DSP reads them this list */
} snd_voice_change;

/* One command list's record. */
typedef struct snd_record
{
  uint64_t number;        /* the race's list number (from 0) */
  uint64_t ai_ticks;      /* the AI tick's CPU time (app_sound_cpu_ticks): the game's sound clock, 5 ms a list */
  uint32_t list_addr;     /* where the list is in main memory */
  uint16_t list_words;    /* its length in words */
  uint16_t budget_over;   /* the AX library dropped voices over its cycle budget this frame: their depop not followed */
  uint16_t list[SND_LIST_WORDS];
  uint32_t aux_cb[2], aux_ctx[2]; /* aux A and B: the effect callbacks and their contexts (0x801A6AC0..CC) */
  uint64_t aram_log;      /* the ARAM log's write position when the list was sent: its writes before this list */
  int n;                  /* changes */
  snd_voice_change v[SND_VOICES];
} snd_record;

/* --sound-check MODE (a test word): 0 none; 1 "records": the exact mixer makes the sound as ever and a second exact
 * mixer, fed only by the records and its own ARAM view (the log), is compared with it list by list (every PB word it
 * reads, its depop triples, its write-back, its output frame, aux sends, surround and output buffers); 2 "control":
 * the game's mixer is the control step (nax_set_control) and the sound heard is the second mixer's, from the records;
 * every PB word the control step makes is compared with that mixer's write-back. */
extern int app_sound_check;

/* (app_sound.c) the AI tick starts: the voices' sync flags and depop flags as the AX frame will find them */
void snd_rec_tick(void);
/* (app_sound.c ARQPostRequest) main memory to ARAM: `len` bytes now at ARAM offset `dst` */
void snd_rec_aram(const uint8_t *aram, uint32_t dst, uint32_t len);
/* (app_sound.c DSPSendMailToDSP) the list's address mail, before the DSP runs it; then after it ran */
void snd_rec_before(uint32_t list_addr, uint32_t words);
void snd_rec_after(nax_mixer *dsp, nax_voice_gain gain);
/* the frame to hand on after a list: the check's mixer's in "control" mode, else NULL (the DSP's own) */
const int16_t *snd_rec_output(void);
/* the record of the list just sent (NULL before the first) */
const snd_record *snd_rec_last(void);
/* the race's sound freed (app_sound_race_free) */
void snd_rec_race_free(void);
#endif
