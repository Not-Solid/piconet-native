/* menu_nowplaying.h: Now playing (menu_nowplaying.c; README.md "Now playing"): the one small piece in a fixed box at the
 * top left of every screen that says what music plays: the level bars and the track's name, by the names Course & Music
 * uses. In the menus a new track opens it for a few seconds (the name large, and the course under the course's own
 * music or the playlist); then it shrinks to its rest: the bars and the name, small. In races, Practice and replays the
 * rest alone.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_NOWPLAYING_H
#define MENU_NOWPLAYING_H
#include <stdint.h>

#define MNP_HIT 0x4A00        /* its hit region (menu_gx_hit), clear of the others' ranges */

/* the box (1080ths, W the picture's width in them: m2_frame): the same on every screen; a mode's HUD keeps out of it
 * (hud_move.cpp RESERVED, MODE-REFERENCE.md "Reserved zones") */
void mnp_box(float W, float *x0, float *y0, float *x1, float *y1);
/* each picture, flat (menu.c: after the pages; over a race view in overlay_frame). want: 1 shown, opening on a new
 * track; 2 shown at rest only, a new track's name changed in place (under Course & Music, whose strip says the rest);
 * 3 a race's (a race, Practice, a replay): at rest only, the name without its source; 0 not shown; garage: the
 * Garage's share (its own music past half); hit: it takes a click (its hit region laid); over: the pointer is on it.
 * now: one clock for every call (menu.c s_rs_now, which runs in races too) */
void mnp_draw(double now, float aspect, uint32_t picture_width, int want, float garage, int hit, int over);
/* its foot as last drawn (1080ths from the top, eased with it; 0: not drawn): the top's middle's next piece stands under */
float mnp_bottom(void);
/* a scene load (menu.c np_frame): 1 from its start to the new world's HUD or page (the piece out, its track followed by
 * mnp_track each frame it is not drawn), then 0: back once the track is the new world's */
void mnp_hold(double now, int on);
void mnp_track(double now);

#endif
