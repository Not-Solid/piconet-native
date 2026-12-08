/* menu_art.h: the menu's own pictures, carried by the program (app/tools/mkart.py makes menu_art_data.c from
 * menu/art at the build): m-overlay's default skin (the input display, menu_inputs.c; bkacjios/m-overlay, MIT:
 * menu/art/m-overlay/LICENSE.txt) and Kenney's Input Prompts (the button glyphs, menu_glyph.c; CC0:
 * menu/art/kenney/License.txt). README.md "Button glyphs and the input display".
 *
 * A picture is kept as its box (the part with any coverage) of its whole w x h: one byte a pixel (its coverage, the
 * picture in its one colour `rgb`) or four (straight R G B A). Drawn, a picture is its pixels times a tint.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_ART_H
#define MENU_ART_H
#include <stdint.h>
#include "menu_gx.h"

typedef struct menu_art {
    const char *name;            /* "m-overlay/a-pressed", "kenney/xbox_lb" */
    uint16_t w, h;               /* the whole picture */
    uint16_t x, y, bw, bh;       /* its box */
    uint8_t bpp;                 /* 1: coverage of `rgb`; 4: R G B A */
    uint32_t rgb;                /* 0xRRGGBB: its colour (1 byte a pixel), its main colour (4) */
    const uint8_t *px;           /* bw x bh, rows top first */
} menu_art;
extern const menu_art menu_art_list[];   /* sorted by name */
extern const int menu_art_count;

/* by name; NULL when the program has no such picture */
const menu_art *menu_art_find(const char *name);
/* a part of the picture (sx0 sy0 sx1 sy1 in its whole picture's pixels; outside its box is clear) at w x h pixels,
 * straight R G B A into out (w x h x 4): averaged over each pixel's area going down in size (the recomp's Sized, its
 * colour weighted by its coverage), bilinear going up */
void menu_art_resample(const menu_art *a, float sx0, float sy0, float sx1, float sy1, int w, int h, uint8_t *out);
/* the same as an image of menu_gx's, kept for the next frames: made at the first size of a ladder (eight steps an
 * octave) at or above w x h, drawn at w x h by the caller (menu_art.c "the images kept"); 0 when none can be made
 * (remembered: asked again once a slot is given back). Counted as the image service's ART (menu_gx_image_counts) */
menu_gx_image menu_art_image(const menu_art *a, float sx0, float sy0, float sx1, float sy1, int w, int h);
/* the vertex colour that draws a picture's image tinted by rgba (RRGGBBAA): an image of one colour is white, so its
 * colour goes in here */
static inline uint32_t menu_art_tint(const menu_art *a, uint32_t rgba)
{
    if (!a || a->bpp != 1)
        return rgba;
    uint32_t o = rgba & 0xFFu;
    for (int s = 8; s < 32; s += 8)
        o |= ((rgba >> s & 0xFFu) * (a->rgb >> (s - 8) & 0xFFu) / 255u) << s;
    return o;
}

#endif
