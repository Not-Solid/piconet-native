/* menu_emblem_canvas.c: the EMBLEM station's drawing canvas (menu_emblem_canvas.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "menu_emblem_canvas.h"

#define N ECANVAS_SIZE

/* RGB5A3 in 4 x 4 tiles, big-endian (GX's own layout: 16 tiles a row of 64) */
static uint32_t tiled_at(int x, int y) { return (uint32_t)(((x >> 2) + (y >> 2) * (N / 4)) * 32 + ((x & 3) + (y & 3) * 4) * 2); }

/* the outer ring of texels stays clear, as the game's drawing editor keeps it (fn_3_16FD0; menu_emblem.h
 * emblem_pic_ring_clear says why): no tool writes it, and a picture opened here loses what it had there */
static int ring(int x, int y) { return x < 1 || y < 1 || x >= N - 1 || y >= N - 1; }

void ecanvas_clear(ecanvas *c)
{
    memset(c->px, 0, sizeof c->px);
    c->undo_n = c->undo_top = c->redo_n = 0;
    c->changes++;
}

void ecanvas_from_pic(ecanvas *c, const uint8_t pic[EMBLEM_BYTES])
{
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            const uint32_t o = tiled_at(x, y);
            c->px[y * N + x] = ring(x, y) ? ECANVAS_CLEAR : (uint16_t)(pic[o] << 8 | pic[o + 1]);
        }
    c->undo_n = c->undo_top = c->redo_n = 0;
    c->changes++;
}

void ecanvas_to_pic(const ecanvas *c, uint8_t pic[EMBLEM_BYTES])
{
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            const uint32_t o = tiled_at(x, y);
            const uint16_t v = c->px[y * N + x];
            pic[o] = (uint8_t)(v >> 8), pic[o + 1] = (uint8_t)v;
        }
}

uint16_t ecanvas_colour(uint32_t rgba)
{
    const uint32_t r = rgba >> 24, g = (rgba >> 16) & 0xFF, b = (rgba >> 8) & 0xFF, a = rgba & 0xFF;
    if (a >= 0xE0)                                          /* fn_3_14794: opaque, 5:5:5 */
        return (uint16_t)(0x8000u | (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3));
    return (uint16_t)((a >> 5) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | (b >> 4));
}

uint32_t ecanvas_rgba(uint16_t v)
{
    uint32_t r, g, b, a;
    if (v & 0x8000u) {
        r = (v >> 10) & 31, g = (v >> 5) & 31, b = v & 31;
        r = r << 3 | r >> 2, g = g << 3 | g >> 2, b = b << 3 | b >> 2, a = 255;
    } else {
        a = (v >> 12) & 7, r = (v >> 8) & 15, g = (v >> 4) & 15, b = v & 15;
        a = a << 5 | a << 2 | a >> 1, r *= 17, g *= 17, b *= 17;
    }
    return r << 24 | g << 16 | b << 8 | a;
}

void ecanvas_mark(ecanvas *c)
{
    c->redo_n = 0;
    memcpy(c->undo[c->undo_top], c->px, sizeof c->px);
    c->undo_top = (c->undo_top + 1) % ECANVAS_UNDO;
    if (c->undo_n < ECANVAS_UNDO)
        c->undo_n++;
}

int ecanvas_undo(ecanvas *c)
{
    if (c->undo_n <= 0)
        return 0;
    if (c->redo_n < ECANVAS_UNDO)
        memcpy(c->redo[c->redo_n++], c->px, sizeof c->px);
    c->undo_top = (c->undo_top + ECANVAS_UNDO - 1) % ECANVAS_UNDO;
    c->undo_n--;
    memcpy(c->px, c->undo[c->undo_top], sizeof c->px);
    c->changes++;
    return 1;
}

int ecanvas_redo(ecanvas *c)
{
    if (c->redo_n <= 0)
        return 0;
    memcpy(c->undo[c->undo_top], c->px, sizeof c->px);   /* (as ecanvas_mark, the redo kept) */
    c->undo_top = (c->undo_top + 1) % ECANVAS_UNDO;
    if (c->undo_n < ECANVAS_UNDO)
        c->undo_n++;
    memcpy(c->px, c->redo[--c->redo_n], sizeof c->px);
    c->changes++;
    return 1;
}

void ecanvas_rotate(ecanvas *c)
{
    ecanvas_mark(c);
    const uint16_t *was = c->undo[(c->undo_top + ECANVAS_UNDO - 1) % ECANVAS_UNDO];
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
            c->px[y * N + x] = was[(N - 1 - x) * N + y];   /* (the clear ring turns onto itself) */
    c->changes++;
}

void ecanvas_flip(ecanvas *c)
{
    ecanvas_mark(c);
    const uint16_t *was = c->undo[(c->undo_top + ECANVAS_UNDO - 1) % ECANVAS_UNDO];
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
            c->px[y * N + x] = was[y * N + (N - 1 - x)];
    c->changes++;
}

void ecanvas_move(ecanvas *c, int dx, int dy)
{
    if (c->undo_n <= 0)
        return;
    const uint16_t *was = c->undo[(c->undo_top + ECANVAS_UNDO - 1) % ECANVAS_UNDO];
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            const int sx = x - dx, sy = y - dy;
            c->px[y * N + x] = ring(x, y) || sx < 0 || sy < 0 || sx >= N || sy >= N ? ECANVAS_CLEAR : was[sy * N + sx];
        }
    c->changes++;
}

static void put1(ecanvas *c, int x, int y, uint16_t v)
{
    if (ring(x, y))
        return;
    c->px[y * N + x] = v;
    if (c->mirror)
        c->px[y * N + (N - 1 - x)] = v;
}
/* the pen's square at (x, y) */
static void put(ecanvas *c, int x, int y, uint16_t v)
{
    const int s = c->pen > 1 ? c->pen : 1, lo = -(s - 1) / 2;
    for (int j = lo; j < lo + s; j++)
        for (int i = lo; i < lo + s; i++)
            put1(c, x + i, y + j, v);
}

void ecanvas_plot(ecanvas *c, int x, int y, uint16_t v)
{
    put(c, x, y, v);
    c->changes++;
}

void ecanvas_line(ecanvas *c, int x0, int y0, int x1, int y1, uint16_t v)
{
    const int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int e = dx + dy;
    for (;;) {                                              /* Bresenham's */
        put(c, x0, y0, v);
        if (x0 == x1 && y0 == y1)
            break;
        const int e2 = 2 * e;
        if (e2 >= dy)
            e += dy, x0 += sx;
        if (e2 <= dx)
            e += dx, y0 += sy;
    }
    c->changes++;
}

void ecanvas_box(ecanvas *c, int x0, int y0, int x1, int y1, uint16_t v)
{
    ecanvas_line(c, x0, y0, x1, y0, v);
    ecanvas_line(c, x1, y0, x1, y1, v);
    ecanvas_line(c, x1, y1, x0, y1, v);
    ecanvas_line(c, x0, y1, x0, y0, v);
}

void ecanvas_box_fill(ecanvas *c, int x0, int y0, int x1, int y1, uint16_t v)
{
    const int ax = x0 < x1 ? x0 : x1, bx = x0 < x1 ? x1 : x0, ay = y0 < y1 ? y0 : y1, by = y0 < y1 ? y1 : y0;
    for (int y = ay; y <= by; y++)
        for (int x = ax; x <= bx; x++)
            put1(c, x, y, v);
    c->changes++;
}

void ecanvas_circle(ecanvas *c, int cx, int cy, int x1, int y1, uint16_t v, int filled)
{
    const int r = (int)(sqrtf((float)((x1 - cx) * (x1 - cx) + (y1 - cy) * (y1 - cy))) + 0.5f);
    if (filled) {                                           /* each row's span inside the circle */
        for (int y = -r; y <= r; y++) {
            const int w = (int)(sqrtf((float)(r * r - y * y)) + 0.5f);
            for (int x = -w; x <= w; x++)
                put1(c, cx + x, cy + y, v);
        }
    } else {                                                /* the midpoint circle, eight points a step */
        int x = r, y = 0, e = 1 - r;
        while (x >= y) {
            const int p[8][2] = {{x, y}, {y, x}, {-y, x}, {-x, y}, {-x, -y}, {-y, -x}, {y, -x}, {x, -y}};
            for (int k = 0; k < 8; k++)
                put(c, cx + p[k][0], cy + p[k][1], v);
            y++;
            if (e < 0)
                e += 2 * y + 1;
            else
                x--, e += 2 * (y - x) + 1;
        }
    }
    c->changes++;
}

static void fill_one(ecanvas *c, int x, int y, uint16_t v)
{
    if (ring(x, y))
        return;
    const uint16_t old = c->px[y * N + x];
    if (old == v)
        return;
    uint16_t stack[N * N];                                  /* each texel goes on once: set before it is pushed */
    int n = 0;
    c->px[y * N + x] = v;
    stack[n++] = (uint16_t)(y * N + x);
    while (n > 0) {
        const int i = stack[--n], px = i % N, py = i / N;
        const int nb[4][2] = {{px - 1, py}, {px + 1, py}, {px, py - 1}, {px, py + 1}};
        for (int k = 0; k < 4; k++) {
            const int qx = nb[k][0], qy = nb[k][1];
            if (ring(qx, qy) || c->px[qy * N + qx] != old)
                continue;
            c->px[qy * N + qx] = v;
            stack[n++] = (uint16_t)(qy * N + qx);
        }
    }
}

void ecanvas_fill(ecanvas *c, int x, int y, uint16_t v)
{
    fill_one(c, x, y, v);
    if (c->mirror)
        fill_one(c, N - 1 - x, y, v);
    c->changes++;
}
