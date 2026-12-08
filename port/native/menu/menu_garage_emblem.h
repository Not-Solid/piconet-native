/* menu_garage_emblem.h: the Garage's EMBLEM station, the one entry point behind the Showroom's EMBLEM tile (GARAGE.md
 * "The EMBLEM tile"). The Showroom calls these five and nothing else of the emblems: the tile's picture, the station's
 * opening, its input each update (until it says CLOSE), its drawing in the panel the tile grows into (the machine
 * glides left of it, the stand's camera unchanged otherwise), and its hints for the control line. Today it shows the
 * player's own emblem (menu_emblem.h emblem_own: the first emblem file in the data folder, raced on the machine as
 * before) and closes with B. The multi-emblem placement (the game's record holds four slots: README.md "Emblems")
 * replaces menu_garage_emblem.c's bodies; the colour picker for its pens is menu_cpick.h.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_GARAGE_EMBLEM_H
#define MENU_GARAGE_EMBLEM_H
#include <stdint.h>
#include "menu_cpick.h"

enum { GEMB_STAY, GEMB_CLOSE };
#define GEMB_HITS 0x200                    /* pointer ids the station takes from the hit base gemb_open is given */
/* the tile's picture in the box (1080ths) at alpha a; 0 when there is none to show (the tile says so) */
int gemb_tile(float x0, float y0, float x1, float y1, float a);
/* opened; its pointer ids are hit_base .. hit_base + GEMB_HITS - 1 (a range of the Garage's own) */
void gemb_open(double now, int hit_base);
int gemb_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat);
/* the panel (1080ths), opened by `fold` (0..1) */
void gemb_draw(double now, float x0, float y0, float x1, float y1, float fold);
/* the panel's least bottom for what is shown in gemb_draw's frame (the pens' picker is taller than the panel), 0 none */
float gemb_bottom(float x0, float y0, float x1);
/* the station's panel's left edge for the Garage's x0 (DRAW's panel is wider: its canvas and tools) */
float gemb_panel_left(float x0, float x1);
/* the control line's hints: up to `max` buttons (menu.h MENU_BTN_*) and their words; the count */
int gemb_hints(uint32_t *buttons, const char **words, int max);
/* the buttons the station takes itself in its view now (menu.h MENU_BTN_*): the Garage leaves them alone (DRAW's
 * START keeps the drawing; PLACE's and DRAW's C-stick is not the stand's turn) */
uint32_t gemb_own_buttons(void);
/* the pointer (1080ths), as the Garage's other rooms have it: the item under it takes the focus (gemb_hover with apply:
 * it moved there), a click on the focused one is A, the wheel scrolls or steps. gemb_hover: 1 when the id is one the
 * pointer may point at; gemb_click: a click (MENU_BTN_OK, or the wheel's MENU_BTN_LEFT/RIGHT) on one of its ids, the
 * buttons it presses (the Garage hands them to gemb_update as this update's); gemb_drags: the id is taken at the
 * press and dragged (the colour wheel and bars); gemb_pointer: each frame (a drag); gemb_dragging: a drag holds */
int gemb_hover(int id, int apply);
uint32_t gemb_click(int id, uint32_t button, float x, float y, double now);
int gemb_drags(int id);
void gemb_pointer(float x, float y, int valid, int held, double now);
int gemb_dragging(void);
/* PLACE shown: 1 and the projector's aim on the machine, in the machine's own frame (garage_stand_point's): `at` the
 * middle of its square where it meets the part, `way` the way it looks (a unit vector, into the machine); 2: the
 * player's own view, `at` the part's middle (seen from the station's distance, not PLACE's nearer one); 3: straight
 * down a picked face (its way about the camera's own when nearly straight down); else 0 */
int gemb_place_aim(float at[3], float way[3]);
/* PLACE shown: the machine dragged `deg` degrees turns the projector round it (GX's "Rotate Machine": the camera
 * follows the projector, so the machine turns under it on the screen): 1; else 0 (the turntable takes it) */
int gemb_place_turn(float deg);
/* PLACE: the picture's square held by the pointer (dragged): the camera holds still under it until it is let go, so
 * the square follows the pointer on the screen (station_aim) */
int gemb_place_grabbed(void);
/* the panel's title: PLACE in PLACE (mockup E3, the slot drawn after it), else EMBLEM */
const char *gemb_title(void);

/* ---- the 3D view (README.md "Emblems: snapping, faces, mouse and keys") ----
 * gemb_in_place: PLACE shown. gemb_place_steep: PLACE's camera may look from 0 to 89 degrees down (a face's view or the
 * player's own orbit), else the projector's limits. gemb_place_orbit: PLACE's camera turned round the emblem by a
 * drag (degrees round and up; `begin` its first move: from the camera as it is; `snap` onto the 15-degree marks): the
 * camera alone, the emblem stays. gemb_stand_click: a click on the machine (1080ths): in PLACE the emblem goes on the
 * face under it, square to it ("from this face"); on the home the emblem under it opens in PLACE. gemb_snap: snapping
 * now (Snap's switch, Shift turning it round for the moment). gemb_stand_look / gemb_look: the pointer's look (menu.h
 * MENU_LOOK_*, 0 the Garage's own rule) over the machine, over one of the station's ids (a drag under way: its own).
 * gemb_is_3d: the id is part of the 3D view (a right drag over it orbits) */
int gemb_in_place(void);
int gemb_place_steep(void);
void gemb_place_orbit(float d_round, float d_up, int begin, int snap);
void gemb_stand_click(float x, float y);
int gemb_snap(void);
int gemb_stand_look(void);
int gemb_look(int id);
int gemb_is_3d(int id);

#endif
