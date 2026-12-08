/* gfx_stream.c: the command stream's sinks: Aurora's frame ends (gfx_aurora.c) and, for tests, a file. (nogxC2 B2p: Aurora takes the
 * stream's bytes only as the typed frame list, gfx_dev.c tl_put; the file takes the same bytes from the list's entries.)
 *
 * The file holds records: 'B' u32 n, then n bytes of the stream; 'M' u32 kind, u32 value for a mark (1 a draw-done,
 * 2 a token, 3 a copy to the display: its number). All little-endian words. tools/streamcmp.py reads it.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdint.h>
#include "gfx_internal.h"

static FILE *s_file;
static uint64_t s_total;
static int s_aurora;

int gfx_stream_open(const char *path)
{
    s_file = path ? fopen(path, "wb") : 0;
    return path && !s_file ? -1 : 0;
}

void gfx_stream_use_aurora(int on) { s_aurora = on; }
int gfx_stream_has_file(void) { return s_file != 0; }

static void put32(uint32_t v)
{
    unsigned char b[4] = {(unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24)};
    fwrite(b, 1, 4, s_file);
}

void gfx_stream_file_bytes(const uint8_t *p, unsigned n)
{
    if (s_file) {
        fputc('B', s_file);
        put32(n);
        fwrite(p, 1, n, s_file);
    }
}

void gfx_stream_mark(int kind, uint32_t value)
{
    if (s_file) {
        fputc('M', s_file);
        put32((uint32_t)kind);
        put32(value);
    }
    /* a copy to the display ends Aurora's frame once its command is whole: the command processor calls this with
     * the BP word read, and Aurora decodes whole commands, so the burst that held it is already handed over */
    if (kind == GFX_MARK_XFB_COPY && s_aurora)
        gfx_aurora_frame(value);
}

/* (nogxW, P5) the bytes the typed frame list handed over (gfx_dev.c tl_put), counted as the stream's */
void gfx_stream_count(unsigned n) { __atomic_store_n(&s_total, s_total + n, __ATOMIC_RELAXED); }

uint64_t gfx_stream_total(void) { return __atomic_load_n(&s_total, __ATOMIC_RELAXED); }

void gfx_stream_close(void)
{
    if (s_file)
        fclose(s_file);
    s_file = 0;
}
