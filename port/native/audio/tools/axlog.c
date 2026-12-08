/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "axlog.h"

#include <string.h>

static int read_record(axlog* l, uint32_t* frame, uint64_t* ticks, axlog_voice* v)
{
  unsigned char h[20];
  if (fread(h, 1, 20, l->f) != 20)
    return 0;
  uint32_t size;
  memcpy(frame, h, 4);
  memcpy(ticks, h + 4, 8);
  memcpy(&v->addr, h + 12, 4);
  memcpy(&size, h + 16, 4);
  if (size != NAX_PB_WORDS * 2)
    return 0;
  return fread(v->pb, 1, size, l->f) == size;
}

int axlog_open(axlog* l, const char* path)
{
  memset(l, 0, sizeof(*l));
  l->f = fopen(path, "rb");
  return l->f != NULL;
}

int axlog_next(axlog* l, axlog_frame* out)
{
  out->count = 0;
  if (!l->have_pending && !read_record(l, &l->pend_frame, &l->pend_ticks, &l->pend))
    return 0;
  l->have_pending = 0;
  out->frame = l->pend_frame;
  out->ticks = l->pend_ticks;
  out->v[out->count++] = l->pend;
  for (;;)
  {
    uint32_t fr;
    uint64_t t;
    if (!read_record(l, &fr, &t, &l->pend))
      return 1;
    if (fr != out->frame)
    {
      l->pend_frame = fr;
      l->pend_ticks = t;
      l->have_pending = 1;
      return 1;
    }
    if (out->count < AXLOG_MAX_VOICES)
      out->v[out->count++] = l->pend;
  }
}

void axlog_close(axlog* l)
{
  if (l->f)
    fclose(l->f);
  l->f = NULL;
}

const axlog_voice* axlog_find(const axlog_frame* f, uint32_t addr)
{
  for (int i = 0; i < f->count; ++i)
    if (f->v[i].addr == addr)
      return &f->v[i];
  return NULL;
}
