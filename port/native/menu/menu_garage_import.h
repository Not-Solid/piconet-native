/* menu_garage_import.h: the EMBLEM station's two import screens (README.md "Emblems: imports"), drawn in the station's
 * panel and driven by it (menu_garage_emblem.c):
 *   FILES   the in-game file list: the Import folder, Pictures, Downloads and Desktop (L / R), thumbnails, A opens,
 *           Y Browse (the system's open dialog), B back. A picture opened comes back as the picture waiting
 *           (menu_emblem_import.h eimp_picture_waiting), which the station opens in PICTURE.
 *   PICTURE a picture made into an emblem: the square (pan with the C-stick or MOVE, zoom with L / R), shrink smooth or
 *           pixel art, dithering, brightness, contrast, the background by its edge colour (a picture without alpha)
 *           and an eraser, the result as the game draws it; START opens it in DRAW.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_GARAGE_IMPORT_H
#define MENU_GARAGE_IMPORT_H
#include <stdint.h>

enum { GIMP_STAY, GIMP_BACK, GIMP_DRAW, GIMP_SAVE };

void gimp_files_open(double now);
int gimp_files_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat);   /* GIMP_STAY or GIMP_BACK */
void gimp_files_draw(double now, float x0, float y0, float x1, float y1, float a);
int gimp_files_hints(uint32_t *buttons, const char **words, int max);

/* the waiting picture taken (eimp_picture_take) and its first settings: 0, or -1 none */
int gimp_open(double now);
/* GIMP_DRAW (Y, "Draw on it"): `pic` the result for DRAW; GIMP_SAVE (START, SAVE EMBLEM): `pic` the result to keep,
 * gimp_name its name as typed (emblem-flow step 12) */
int gimp_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat, uint8_t pic[8192]);
void gimp_draw(double now, float x0, float y0, float x1, float y1, float a);
float gimp_bottom(float x0, float y0, float x1);   /* the screen's bottom (its panel's) */
int gimp_hints(uint32_t *buttons, const char **words, int max);
uint32_t gimp_own_buttons(void);
/* the result now (the stand wears it) and a count that moves when it changes */
const uint8_t *gimp_result(uint32_t *changes);
void gimp_close(void);
const char *gimp_name(void);               /* the NAME row's text, as typed (trimmed) */                     /* the picture and its images given back */

/* The pointer (the station's, menu_garage_emblem.c): the screens' hit ids are `base` + 0..GIMP_HITS-1. `k` below is an
 * id less the base; x, y in 1080ths. Hover is focus, a click on the focused file or row is A, the wheel scrolls the
 * files and steps a row; on PICTURE the square's view drags (the square goes with the pointer) and its wheel zooms,
 * a slider's bar drags, and while erasing the result takes presses and drags as A held. */
enum { GIMP_HITS = 0x100 };
void gimp_hits(int base);
int gimp_files_hover(int k, int apply);
uint32_t gimp_files_click(int k, uint32_t button);   /* the buttons it stands for (OR'd into the frame's) */
int gimp_hover(int k, int apply);
uint32_t gimp_click(int k, uint32_t button, float x, float y);
int gimp_drags(int k);                     /* 1: a press there starts a drag */
void gimp_pointer(float x, float y, int valid, int held);
int gimp_dragging(void);
int gimp_look(int k);                      /* the look over k, or of the drag held (menu.h enum menu_look; 0 none) */

#endif
