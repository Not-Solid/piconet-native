/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* A 16-bit stereo WAV writer (the length fields are written at close). */
#ifndef NAX_WAV_H
#define NAX_WAV_H
#include <stdint.h>
#include <stdio.h>
typedef struct wav_writer
{
  FILE* f;
  uint32_t frames;
  uint32_t rate;
} wav_writer;
int wav_open(wav_writer* w, const char* path, uint32_t rate);
void wav_write(wav_writer* w, const int16_t* lr, uint32_t frames); /* interleaved left, right, host order */
void wav_close(wav_writer* w);
#endif
