/* menu_cpick.h: the colour picker, one element for every colour the player sets (GARAGE.md "The colour picker"): the
 * Garage's PAINT (each part, a stock machine's set, the TRAIL) and the emblem editor's pen colours. Nothing in it knows
 * the Garage: its caller gives the four stock swatches (or fewer, or none), which one is kept, and the player's own
 * colour, and takes the answers (a colour to preview, to keep, or the way back).
 *
 * The rows, top to bottom: the swatches (the caller's stock ones numbered 1-4, then YOURS, the player's own colour), the
 * hue wheel with RICHNESS and BRIGHTNESS beside it, and the HEX box. Up and Down between rows, Left and Right on a row
 * (the wheel and the bars go on while held: the caller's repeat; the wheel twice as fast after CPICK_WHEEL_FAST_AT s
 * held), A keeps, B goes back, X opens HEX: typed on the
 * keyboard, or on a pad the menu's on-screen keyboard (menu_ui.h mui_field + mui_osk, the Replays rename's path); six
 * hex digits (or three) with or without '#', Enter or the keyboard's SEND takes it. Drawn in the picture's 1080ths
 * (menu_2d.h) at a place and width the caller gives.
 *
 * A colour that is a hue and nothing else (the TRAIL: cpick_hue_only): the swatches and the wheel alone. Its richness
 * and brightness are the caller's one level, whatever colour is loaded; no bars, no HEX box.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_CPICK_H
#define MENU_CPICK_H
#include <stdint.h>
#include "menu_ui.h"

enum { CPICK_SWATCH, CPICK_WHEEL, CPICK_RICH, CPICK_BRIGHT, CPICK_HEX, CPICK_ROWS };
#define CPICK_OWN 4                        /* the swatch index of the player's own colour (YOURS) */
#define CPICK_HITS 0x20
#define CPICK_WHEEL_HIT 5                  /* the wheel's id from the hit base, the two bars' the next two (dragged) */

typedef struct cpick {
    int nswatch;                           /* the caller's stock swatches, 0-4 */
    uint32_t swatch[4];                    /* RRGGBB00; 0 unknown (drawn as an empty tone) */
    int kept;                              /* the swatch kept (white frame): 0-3, CPICK_OWN, or -1 none */
    int row, focus;                        /* the row; the swatch focused (0-3, CPICK_OWN) */
    float hsv[3];                          /* the colour the controls show: what the caller shows (kept or previewed) */
    int known;                             /* 0: no one colour to show (a stock set without a swatch) */
    uint32_t own;                          /* YOURS (RRGGBB00); own_on 0: none yet */
    int own_on;
    int changed;                           /* previewing: the shown colour is not the kept one */
    int hue_only;                          /* the wheel alone sets it: hsv[1] and hsv[2] stay `level` (cpick_hue_only) */
    float level[2];
    int hit_base, drag;
    float bar[2][2], wheel[3];             /* the last drawn places (1080ths) the drags read */
    mui_field hex;
    mui_osk osk;
    int typing;                            /* the HEX box takes the keys */
    uint32_t before;                       /* the colour shown when typing began (Esc goes back to it) */
    double lr_t;                           /* when Left or Right was last pressed (the wheel's held steps speed up) */
} cpick;
#define CPICK_WHEEL_FAST_AT 1.0            /* s held: the wheel's repeats step twice as far */

/* set up for a colour: the stock swatches, the one kept (0-3, CPICK_OWN with `own`, or -1) */
void cpick_load(cpick *c, int nswatch, const uint32_t swatch[4], int kept, uint32_t own, int hit_base);
/* after cpick_load (which makes it a full colour again): the colour is its hue alone, at this richness and brightness
 * (0..1); the rows are the swatches and the wheel */
void cpick_hue_only(cpick *c, float richness, float brightness);
/* the buttons this update (held, pressed, the repeat's): CPICK_NONE, _PREVIEW (show cpick_value now), _KEEP (A: keep
 * it), _BACK (B with nothing previewed: the caller closes), _DROP (B while previewing: the caller shows the kept colour
 * again, cpick_load'ed back) */
enum { CPICK_NONE, CPICK_PREVIEW, CPICK_KEEP, CPICK_BACK, CPICK_DROP };
int cpick_input(cpick *c, double now, uint32_t held, uint32_t pressed, uint32_t repeat);
/* the colour shown: a stock swatch (*n 0-3) or an own colour (*n -1, *rgb RRGGBB00) */
void cpick_value(const cpick *c, int *n, uint32_t *rgb);
uint32_t cpick_rgb(const cpick *c);        /* RRGGBB00 of what the controls show */
int cpick_typing(const cpick *c);          /* the HEX box has the keys (the caller's own buttons wait) */
/* drawn at x, y (the swatches' top-left), `w` wide; its height (about 0.68 w) */
float cpick_draw(cpick *c, float x, float y, float w, double now);
/* the height cpick_draw returns at width w, known before drawing */
float cpick_height(cpick *c, float w);
/* the pointer (1080ths): a click (button MENU_BTN_OK, or the wheel's MENU_BTN_LEFT/RIGHT) on one of its ids; the drag
 * each frame; returns cpick_input's answers */
int cpick_click(cpick *c, int id, uint32_t button, float x, float y, double now);
int cpick_pointer(cpick *c, float x, float y, int valid, int held, double now);
int cpick_hover(cpick *c, int id, int apply);

#endif
