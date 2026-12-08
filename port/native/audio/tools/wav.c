/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "wav.h"

#include <string.h>

static void le32(unsigned char* p, uint32_t v)
{
  p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static void header(wav_writer* w)
{
  unsigned char h[44];
  memcpy(h, "RIFF", 4); le32(h + 4, 36 + w->frames * 4); memcpy(h + 8, "WAVEfmt ", 8); le32(h + 16, 16);
  h[20] = 1; h[21] = 0; h[22] = 2; h[23] = 0; le32(h + 24, w->rate); le32(h + 28, w->rate * 4); h[32] = 4; h[33] = 0; h[34] = 16; h[35] = 0;
  memcpy(h + 36, "data", 4); le32(h + 40, w->frames * 4);
  fseek(w->f, 0, SEEK_SET);
  fwrite(h, 1, 44, w->f);
}

int wav_open(wav_writer* w, const char* path, uint32_t rate)
{
  w->f = fopen(path, "wb");
  w->frames = 0;
  w->rate = rate;
  if (!w->f)
    return 0;
  header(w);
  return 1;
}

void wav_write(wav_writer* w, const int16_t* lr, uint32_t frames)
{
  unsigned char b[4];
  for (uint32_t i = 0; i < 2 * frames; ++i)
  {
    b[0] = (unsigned char)lr[i]; b[1] = (unsigned char)((uint16_t)lr[i] >> 8);
    fwrite(b, 1, 2, w->f);
  }
  w->frames += frames;
}

void wav_close(wav_writer* w)
{
  if (!w->f)
    return;
  header(w);
  fclose(w->f);
  w->f = NULL;
}
