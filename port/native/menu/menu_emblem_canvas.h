/* menu_emblem_canvas.h: the EMBLEM station's drawing canvas (README.md "Emblems: the station", E4). An emblem's 64 x 64
 * picture held as its RGB5A3 values a texel (row by row, not tiled) in host memory, the tools that change it and an
 * undo. Nothing here draws or reads buttons: the station does (menu_garage_emblem.c).
 *
 * Colours go in as the game's own drawing editor puts a pixel (customize.rel fn_3_14794): alpha 0xE0 or more opaque
 * 5:5:5, else 3:4:4:4. What the canvas shows is what the file keeps. The outer ring of texels (rows and columns 0 and
 * 63) is always clear, as the game's editor keeps it (fn_3_16FD0): the tools draw on 1..62.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_EMBLEM_CANVAS_H
#define MENU_EMBLEM_CANVAS_H
#include <stdint.h>
#include "menu_emblem.h"

#define ECANVAS_SIZE 64
#define ECANVAS_UNDO 24                   /* the strokes undo goes back over */

enum { ETOOL_PEN, ETOOL_LINE, ETOOL_BOX, ETOOL_CIRCLE, ETOOL_FILL, ETOOL_DROPPER, ETOOL_ERASE, ETOOL_MOVE, ETOOLS };

typedef struct ecanvas {
    uint16_t px[ECANVAS_SIZE * ECANVAS_SIZE];
    uint16_t undo[ECANVAS_UNDO][ECANVAS_SIZE * ECANVAS_SIZE];
    int undo_n, undo_top;                 /* kept snapshots; the next one's place (a ring) */
    uint16_t redo[ECANVAS_UNDO][ECANVAS_SIZE * ECANVAS_SIZE];
    int redo_n;                           /* strokes undone that redo brings back (a new stroke forgets them) */
    int mirror;                           /* each change also at its mirror image left to right */
    int pen;                              /* the pen's size in texels (1, 2, 3 or 5): a square, the cursor its middle */
    uint32_t changes;                     /* counts every change (the caller's preview follows it) */
} ecanvas;

void ecanvas_clear(ecanvas *c);           /* all clear (alpha 0); no undo kept */
void ecanvas_from_pic(ecanvas *c, const uint8_t pic[EMBLEM_BYTES]);   /* no undo kept */
void ecanvas_to_pic(const ecanvas *c, uint8_t pic[EMBLEM_BYTES]);
uint16_t ecanvas_colour(uint32_t rgba);   /* RRGGBBAA to the texel the game's put-pixel writes */
uint32_t ecanvas_rgba(uint16_t texel);    /* a texel as RRGGBBAA (the 5- and 4-bit values widened as GX does) */
#define ECANVAS_CLEAR 0x0000u

/* before a stroke: the canvas as it is kept for undo */
void ecanvas_mark(ecanvas *c);
int ecanvas_undo(ecanvas *c);             /* 1 when a stroke was undone */
int ecanvas_redo(ecanvas *c);             /* 1 when a stroke undone was made again */
/* the whole picture (each an undo step of its own): turned a quarter clockwise; mirrored left to right */
void ecanvas_rotate(ecanvas *c);
void ecanvas_flip(ecanvas *c);
/* MOVE: the picture as it was at the last ecanvas_mark, shifted by (dx, dy) texels; what comes in is clear */
void ecanvas_move(ecanvas *c, int dx, int dy);
/* the tools (each with the mirror when on); `v` a texel (ecanvas_colour, ECANVAS_CLEAR to erase) */
void ecanvas_plot(ecanvas *c, int x, int y, uint16_t v);
void ecanvas_line(ecanvas *c, int x0, int y0, int x1, int y1, uint16_t v);
void ecanvas_box(ecanvas *c, int x0, int y0, int x1, int y1, uint16_t v);   /* the outline */
void ecanvas_box_fill(ecanvas *c, int x0, int y0, int x1, int y1, uint16_t v);
/* a circle round (cx, cy) through (x1, y1): its outline, or filled */
void ecanvas_circle(ecanvas *c, int cx, int cy, int x1, int y1, uint16_t v, int filled);
void ecanvas_fill(ecanvas *c, int x, int y, uint16_t v);                      /* the touching area of one texel value */

#endif
