/* menu_ppick.h: the parts picker, the Workshop's grids as one element (GARAGE.md "The parts picker"): BODY, COCKPIT,
 * BOOSTER and PILOT on L and R, each a 5 x 5 grid. A part's cell is the part alone as a 3D picture (one view and scale
 * per kind, so sizes compare) over its grade letter and its weight against the fitted part's ("Fitted" on that one);
 * PILOT is the 41 pilots, each shown by their own machine (the machine picker, STOCK alone, five across, scrolling),
 * the pilot's name under the grid. Parts the player's save does not own (Options' "Follow the game's progression") are
 * dark and refused. The caller fits what A picks and previews what rests.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_PPICK_H
#define MENU_PPICK_H
#include <stdint.h>
#include "menu_garage.h"
#include "menu_mpick.h"

enum { PPICK_BODY, PPICK_COCKPIT, PPICK_BOOSTER, PPICK_PILOT, PPICK_KINDS };
#define PPICK_HITS (0x40 + MPICK_HITS)

typedef struct ppick {
    float x, y;                            /* the kinds' row's left and the grid's top (1080ths) */
    float cell_w, cell_h;
    int hit_base;
    int kind, kind_dir;
    int focus[3];                          /* each kind's focused part, 0-24 */
    int cell_from;
    double rest_t, kind_t0;
    mpick pilots;
    menu_gx_edge edge[25];                 /* each cell's outline (the fitted part green, the focus white) */
} ppick;

void ppick_open(ppick *p, const garage_build *fitted, float x, float y, int hit_base, double now);
/* the buttons pressed this update: PPICK_NONE, _MOVED (the focus moved), _KIND (L or R: another kind), _PICKED (A on a
 * part or pilot that may be fitted), _REFUSED (a locked one) */
enum { PPICK_NONE, PPICK_MOVED, PPICK_KIND, PPICK_PICKED, PPICK_REFUSED };
int ppick_input(ppick *p, const garage_build *fitted, double now, uint32_t pressed);
void ppick_kind(ppick *p, int kind, const garage_build *fitted, double now);
/* the focus: a part id (0-74) with *kind 0-2, or a pilot (0-40) with *kind PPICK_PILOT */
int ppick_focus(const ppick *p, int *kind);
double ppick_rested(const ppick *p, double now);
/* the fitted build's part or pilot of this kind, with the focused one put in (what a preview shows) */
void ppick_with_focus(const ppick *p, const garage_build *fitted, garage_build *out);
const char *ppick_part_name(int part);     /* the game's name of a part (0-74) */
const char *ppick_part_grade(int part);    /* its grade's text ("A".."E") */
float ppick_part_weight(int part);
void ppick_draw(ppick *p, const garage_build *fitted, double now, float fold, float a);
int ppick_hover(ppick *p, int id, int apply, double now);
uint32_t ppick_click(ppick *p, int id, uint32_t button, const garage_build *fitted, double now);

#endif
