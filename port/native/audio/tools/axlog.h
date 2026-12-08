/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* The voice log the recomp writes (FZGX_AXLOG, debug.voiceLog; the Dolphin fork's AX.cpp): before each audio frame
 * is mixed, every PB the list visits, as the DSP reads it:
 *   [u32 frame][u64 ticks][u32 pb address][u32 size = 244][the PB: 122 host-order (little-endian) words]
 * The frame number counts the list's first PB. Read whole frames at a time. */
#ifndef NAX_AXLOG_H
#define NAX_AXLOG_H

#include <stdint.h>
#include <stdio.h>

#include "nax/nax.h"

enum { AXLOG_MAX_VOICES = 128 };

typedef struct axlog_voice
{
  uint32_t addr;
  uint16_t pb[NAX_PB_WORDS];
} axlog_voice;

typedef struct axlog_frame
{
  uint32_t frame;
  uint64_t ticks;
  int count;
  axlog_voice v[AXLOG_MAX_VOICES];
} axlog_frame;

typedef struct axlog
{
  FILE* f;
  int have_pending;
  uint32_t pend_frame;
  uint64_t pend_ticks;
  axlog_voice pend;
} axlog;

int axlog_open(axlog* l, const char* path);
/* The next frame; 0 at the end. */
int axlog_next(axlog* l, axlog_frame* out);
void axlog_close(axlog* l);
/* A voice of the frame by its PB address, or NULL. */
const axlog_voice* axlog_find(const axlog_frame* f, uint32_t addr);

#endif
