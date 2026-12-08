/* menu_art.c: the menu's own pictures (menu_art.h): found by name, resampled to the size they are drawn at (the
 * recomp's way for m-overlay's skin, inputs_overlay.cpp Sized: made at about the size drawn, not shrunk far by the
 * sampler: the ladder below),
 * and kept as menu_gx images for the frames after.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu_art.h"

const menu_art *menu_art_find(const char *name)
{
    int lo = 0, hi = menu_art_count - 1;
    while (name && lo <= hi) {
        const int mid = (lo + hi) / 2, c = strcmp(name, menu_art_list[mid].name);
        if (c == 0)
            return &menu_art_list[mid];
        if (c < 0)
            hi = mid - 1;
        else
            lo = mid + 1;
    }
    return NULL;
}

/* one pixel of the whole picture, premultiplied (0..255 a channel); clear outside its box */
static void texel(const menu_art *a, int x, int y, float out[4])
{
    x -= a->x, y -= a->y;
    if (x < 0 || y < 0 || x >= a->bw || y >= a->bh) {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }
    const uint8_t *p = a->px + ((size_t)y * a->bw + (size_t)x) * a->bpp;
    float r, g, b, al;
    if (a->bpp == 1)
        r = (float)(a->rgb >> 16 & 0xFF), g = (float)(a->rgb >> 8 & 0xFF), b = (float)(a->rgb & 0xFF), al = (float)p[0];
    else
        r = p[0], g = p[1], b = p[2], al = p[3];
    const float k = al / 255.0f;
    out[0] = r * k, out[1] = g * k, out[2] = b * k, out[3] = al;
}

void menu_art_resample(const menu_art *a, float sx0, float sy0, float sx1, float sy1, int w, int h, uint8_t *out)
{
    const float sx = (sx1 - sx0) / (float)w, sy = (sy1 - sy0) / (float)h;
    /* each pixel's footprint in the picture: its own area, at least one pixel wide (one pixel's width is the linear
     * blend of its two neighbours: going up in size it is bilinear) */
    const float hx = 0.5f * (sx > 1 ? sx : 1), hy = 0.5f * (sy > 1 ? sy : 1);
    for (int j = 0; j < h; j++) {
        const float cy = sy0 + ((float)j + 0.5f) * sy, y0 = cy - hy, y1 = cy + hy;
        for (int i = 0; i < w; i++) {
            const float cx = sx0 + ((float)i + 0.5f) * sx, x0 = cx - hx, x1 = cx + hx;
            float acc[4] = {0, 0, 0, 0}, wsum = 0;
            for (int y = (int)floorf(y0); (float)y < y1; y++) {
                const float wy = fminf(y1, (float)y + 1) - fmaxf(y0, (float)y);
                if (wy <= 0)
                    continue;
                for (int x = (int)floorf(x0); (float)x < x1; x++) {
                    const float wx = fminf(x1, (float)x + 1) - fmaxf(x0, (float)x);
                    if (wx <= 0)
                        continue;
                    float t[4];
                    texel(a, x, y, t);
                    const float wgt = wx * wy;
                    for (int c = 0; c < 4; c++)
                        acc[c] += t[c] * wgt;
                    wsum += wgt;
                }
            }
            uint8_t *o = out + ((size_t)j * (size_t)w + (size_t)i) * 4;
            const float al = wsum > 0 ? acc[3] / wsum : 0;
            if (al < 0.5f) {
                o[0] = o[1] = o[2] = 255, o[3] = 0;
                continue;
            }
            for (int c = 0; c < 3; c++) {
                const float v = acc[c] / acc[3] * 255.0f;   /* back to straight */
                o[c] = (uint8_t)(v > 255 ? 255 : v + 0.5f);
            }
            o[3] = (uint8_t)(al > 255 ? 255 : al + 0.5f);
        }
    }
}

/* ---- the images kept ----
 * A picture is made (resampled on the main thread, then uploaded) at a size of a ladder of eight steps an octave, the
 * first at or above the size it is drawn at (the sampler shrinks it by 9 % at most), and kept by that size: a size
 * that moves (an animation, the window resized) finds the same few images, not a new one each frame. Up to KEPT images,
 * and BUDGET bytes of them, the least recently drawn given back first; the image service's ART owner, its budget KEPT
 * slots, and its cache: a full pool asks it for one back, never one drawn in this drawing (menu_gx.h: a pool too small
 * for the page fails a few, not remakes them all each frame). A picture that could not be made is remembered and
 * asked again only once a slot has been given back since (2026-11-16: it was resampled and failed every frame). (Until
 * 2026-11-16 keyed by the exact size and 48 kept: Options > CONTROLLERS' GameCube page drew more than 48 and made them
 * all again every frame, the game at 12 frames a second.) The service's counts are the frame's health line (app_menu.c). */
enum { KEPT = 256, BUDGET = 64 << 20 };
static struct {
    const menu_art *a;
    float r[4];
    int w, h;
    size_t bytes;
    menu_gx_image im;
    unsigned failed;         /* im 0: menu_gx_image_frees when it failed */
    unsigned used;           /* the draw count when last asked for */
    unsigned drawing;        /* menu_gx_drawing's when last asked for */
} K[KEPT];
static unsigned s_clock;
static size_t s_bytes;

/* the ladder's size for one drawn at w x h: its larger side the first step 2^(k/8) at or above it, the other in
 * proportion; 1024 at most */
static void ladder(int w, int h, int *qw, int *qh)
{
    const int m = w > h ? w : h;
    int q = (int)ceil(pow(2.0, ceil(log2((double)m) * 8.0 - 1e-9) / 8.0) - 1e-9);
    q = q < m ? m : q > 1024 ? 1024 : q;
    *qw = w == m ? q : (int)lround((double)w * q / m);
    *qh = h == m ? q : (int)lround((double)h * q / m);
    *qw = *qw < 1 ? 1 : *qw, *qh = *qh < 1 ? 1 : *qh;
}

static void give_back(int i)
{
    if (K[i].im)
        menu_gx_image_free(K[i].im);
    s_bytes -= K[i].bytes;
    K[i].im = 0, K[i].bytes = 0, K[i].a = NULL, K[i].failed = 0;
}

/* the least recently drawn image kept (an entry that failed counts too), -1 none */
static int oldest(int images_only)
{
    int old = -1;
    for (int i = 0; i < KEPT; i++)
        if ((K[i].im || (!images_only && K[i].a)) && (old < 0 || K[i].used < K[old].used))
            old = i;
    return old;
}

/* the image service's ask (menu_gx_image_budget): one image back, never one drawn in this drawing */
static int evict(void)
{
    const int i = oldest(1);
    if (i < 0 || K[i].drawing == menu_gx_drawing())
        return 0;
    give_back(i);
    return 1;
}

menu_gx_image menu_art_image(const menu_art *a, float sx0, float sy0, float sx1, float sy1, int w, int h)
{
    if (!a || w <= 0 || h <= 0 || w > 1024 || h > 1024)
        return 0;
    static int asked;
    if (!asked)
        asked = 1, menu_gx_image_budget(MENU_GX_OWN_ART, KEPT, evict);
    ladder(w, h, &w, &h);
    s_clock++;
    int e = -1;
    for (int i = 0; i < KEPT; i++) {
        if (K[i].a == a && K[i].w == w && K[i].h == h && K[i].r[0] == sx0 && K[i].r[1] == sy0 && K[i].r[2] == sx1 &&
            K[i].r[3] == sy1) {
            K[i].used = s_clock, K[i].drawing = menu_gx_drawing();
            if (K[i].im || K[i].failed == menu_gx_image_frees())
                return K[i].im;      /* (a failure remembered: no slot has come back since) */
            e = i;                   /* asked again: one has */
            break;
        }
        if (e < 0 && !K[i].a)
            e = i;
    }
    if (e < 0)
        give_back(e = oldest(0));
    else if (K[e].a)
        give_back(e);
    const size_t bytes = (size_t)w * (size_t)h * (a->bpp == 1 ? 1 : 4);
    while (s_bytes + bytes > BUDGET && evict()) {   /* the least recently drawn given back until it fits */
    }
    /* the slot first, then the pixels (the slot's ask may give back one of ours: never entry e, which holds none) */
    const int was = menu_gx_image_owner(MENU_GX_OWN_ART);
    const menu_gx_image im = menu_gx_image_new(w, h, a->bpp == 1 ? MENU_GX_ALPHA8 : MENU_GX_RGBA8, 0);
    menu_gx_image_owner(was);
    K[e].a = a, K[e].w = w, K[e].h = h, K[e].used = s_clock, K[e].drawing = menu_gx_drawing();
    K[e].r[0] = sx0, K[e].r[1] = sy0, K[e].r[2] = sx1, K[e].r[3] = sy1;
    uint8_t *px = im ? (uint8_t *)malloc((size_t)w * (size_t)h * 4) : NULL;
    if (!px) {
        if (im)
            menu_gx_image_free(im);
        K[e].im = 0, K[e].bytes = 0, K[e].failed = menu_gx_image_frees();
        return 0;
    }
    menu_art_resample(a, sx0, sy0, sx1, sy1, w, h, px);
    if (a->bpp == 1) {   /* one colour: its coverage alone (white with that alpha; the colour goes with the tint) */
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
            px[i] = px[i * 4 + 3];
        menu_gx_image_write(im, 0, 0, w, h, px, w);
    } else
        menu_gx_image_write(im, 0, 0, w, h, px, w * 4);
    free(px);
    K[e].im = im, K[e].bytes = bytes, K[e].failed = 0;
    s_bytes += bytes;
    return im;
}
