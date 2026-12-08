/* app_pad_words.c: the controller's two status words and the SDK's first step over them (app_pad_words.h).
 * The words: the inverse of the SDK's own SPEC2_MakeStatus (the decomp, src/dol/SPEC2_MakeStatus.c, CC0), which says per
 * analog mode which fields travel whole and which only as their top 4 bits; the unpacking below is that function, the
 * origin UpdateOrigin's (src/dol/UpdateOrigin.c) and the clamps ClampS8/ClampU8's (moved here from app_pad.c).
 * Checked by vectors/input/padstatus.tsv (3,008 rows).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <string.h>

#include "app_pad_words.h"

#define PAD_BUTTON_MASK 0x3FFFu   /* SPEC2_MakeStatus: the buttons, PAD_USE_ORIGIN and PAD_GET_ORIGIN */

uint32_t app_pad_analog_mode(uint32_t word) { return (word & ~0x700u) ? 0x300u : word & 0x700u; }

void app_pad_default_origin(app_pad_sdk *s)
{
    memset(&s->si_origin, 0, sizeof s->si_origin);
    s->si_origin.stick_x = s->si_origin.stick_y = s->si_origin.substick_x = s->si_origin.substick_y = 0x80;
    s->si_origin.connected = 1;
    s->origin_set = 1;
}

void app_pad_update_origin(app_pad_sdk *s, uint32_t mode)
{
    const app_gcpad o = s->si_origin;
    uint8_t sx = o.substick_x, sy = o.substick_y, tl = o.trigger_l, tr = o.trigger_r;
    switch (mode) {
    case 0x000: case 0x500: case 0x600: case 0x700: tl &= ~15, tr &= ~15; break;
    case 0x100: sx &= ~15, sy &= ~15; break;
    case 0x200: sx &= ~15, sy &= ~15, tl &= ~15, tr &= ~15; break;
    default: break;
    }
    s->stick[0] = (int8_t)(o.stick_x - 128), s->stick[1] = (int8_t)(o.stick_y - 128);
    s->stick[2] = (int8_t)(sx - 128), s->stick[3] = (int8_t)(sy - 128);
    s->trig[0] = tl, s->trig[1] = tr;
}

void app_pad_words(const app_gcpad *g, uint32_t mode, uint32_t *hi, uint32_t *low)
{
    /* the buttons (a controller always sends PAD_USE_ORIGIN; APP_PAD_ERR_STATUS is the word's top bit), the main stick */
    *hi = (uint32_t)(uint16_t)(g->button | APP_PAD_USE_ORIGIN) << 16 | (uint32_t)g->stick_x << 8 | g->stick_y;
    const uint32_t cx = g->substick_x, cy = g->substick_y, tl = g->trigger_l, tr = g->trigger_r;
    const uint32_t aa = g->analog_a, ab = g->analog_b;
    switch (mode) {
    case 0x100:   /* C-stick 4 bits each, triggers whole, A/B 4 bits */
        *low = (cx >> 4) << 28 | (cy >> 4) << 24 | tl << 16 | tr << 8 | (aa >> 4) << 4 | ab >> 4;
        break;
    case 0x200:   /* C-stick and triggers 4 bits each, A/B whole */
        *low = (cx >> 4) << 28 | (cy >> 4) << 24 | (tl >> 4) << 20 | (tr >> 4) << 16 | aa << 8 | ab;
        break;
    case 0x300:   /* C-stick and triggers whole, no A/B */
        *low = cx << 24 | cy << 16 | tl << 8 | tr;
        break;
    case 0x400:   /* C-stick and A/B whole, no triggers */
        *low = cx << 24 | cy << 16 | aa << 8 | ab;
        break;
    default:      /* 0x000, 0x500..0x700: C-stick whole, triggers and A/B 4 bits each */
        *low = cx << 24 | cy << 16 | (tl >> 4) << 12 | (tr >> 4) << 8 | (aa >> 4) << 4 | ab >> 4;
        break;
    }
}

static int8_t clamp_s8(int8_t var, int8_t org)
{
    if (0 < org) {
        const int8_t min = (int8_t)(-128 + org);
        if (var < min)
            var = min;
    } else if (org < 0) {
        const int8_t max = (int8_t)(127 + org);
        if (max < var)
            var = max;
    }
    return (int8_t)(var - org);
}

static uint8_t clamp_u8(uint8_t var, uint8_t org) { return (uint8_t)((var < org ? org : var) - org); }

int app_pad_sdk_read(app_pad_sdk *s, const app_gcpad *g, uint32_t mode, app_pad_read *r)
{
    memset(r, 0, sizeof *r);
    if (!s->origin_set)
        app_pad_default_origin(s);
    if (!g->connected) {
        s->was_connected = 0;
        return APP_PAD_ERR_NO_CONTROLLER;
    }
    if (!s->was_connected) {   /* PADReset on a new controller: its origin read */
        s->was_connected = 1;
        app_pad_update_origin(s, mode);
    }
    if (g->button & APP_PAD_GET_ORIGIN)   /* a status asking for the origin is the origin */
        s->si_origin = *g;
    uint32_t hi, low;
    app_pad_words(g, mode, &hi, &low);
    if (hi & 0x80000000u)   /* PAD_ERR_STATUS: no controller in that adapter channel */
        return APP_PAD_ERR_TRANSFER;
    /* SPEC2_MakeStatus */
    r->button = (uint16_t)((hi >> 16) & PAD_BUTTON_MASK);
    int8_t sx = (int8_t)(hi >> 8), sy = (int8_t)hi, cx, cy;
    uint8_t tl, tr, aa, ab;
    switch (mode) {
    case 0x100:
        cx = (int8_t)(((low >> 28) & 15) << 4), cy = (int8_t)(((low >> 24) & 15) << 4);
        tl = (uint8_t)(low >> 16), tr = (uint8_t)(low >> 8);
        aa = (uint8_t)(((low >> 4) & 15) << 4), ab = (uint8_t)((low & 15) << 4);
        break;
    case 0x200:
        cx = (int8_t)(((low >> 28) & 15) << 4), cy = (int8_t)(((low >> 24) & 15) << 4);
        tl = (uint8_t)(((low >> 20) & 15) << 4), tr = (uint8_t)(((low >> 16) & 15) << 4);
        aa = (uint8_t)(low >> 8), ab = (uint8_t)low;
        break;
    case 0x300:
        cx = (int8_t)(low >> 24), cy = (int8_t)(low >> 16), tl = (uint8_t)(low >> 8), tr = (uint8_t)low, aa = ab = 0;
        break;
    case 0x400:
        cx = (int8_t)(low >> 24), cy = (int8_t)(low >> 16), tl = tr = 0, aa = (uint8_t)(low >> 8), ab = (uint8_t)low;
        break;
    default:
        cx = (int8_t)(low >> 24), cy = (int8_t)(low >> 16);
        tl = (uint8_t)(((low >> 12) & 15) << 4), tr = (uint8_t)(((low >> 8) & 15) << 4);
        aa = (uint8_t)(((low >> 4) & 15) << 4), ab = (uint8_t)((low & 15) << 4);
        break;
    }
    sx = (int8_t)(sx - 128), sy = (int8_t)(sy - 128), cx = (int8_t)(cx - 128), cy = (int8_t)(cy - 128);
    r->sx = clamp_s8(sx, s->stick[0]), r->sy = clamp_s8(sy, s->stick[1]);
    r->cx = clamp_s8(cx, s->stick[2]), r->cy = clamp_s8(cy, s->stick[3]);
    r->tl = clamp_u8(tl, s->trig[0]), r->tr = clamp_u8(tr, s->trig[1]);
    r->aa = aa, r->ab = ab;
    return 0;
}
