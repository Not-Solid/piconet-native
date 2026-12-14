/* menu_titleart.h: the game's own title screen art (menu_titleart.c; README.md "The title screen").
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_TITLEART_H
#define MENU_TITLEART_H
#include "menu_gx.h"

/* Once, after the presentation memory exists: the logo, PRESS START and the copyright lines read from the disc
 * (menu_game_file) into images of ours (program memory). 0 when the logo is there; -1 (logged) when the disc lacks it: the title
 * view then shows no art. Asked again, it answers the first call's result. */
int title_art_load(void);
/* 1 when the game's PRESS START was read (else the menu writes the words itself) */
int title_art_prompt(void);
/* The art at `show` (0..1, its opacity), PRESS START blinking on the frame count `frame` as the game's (24 frames of
 * 32 on), `scale` times the game's size, each piece at its true shape on a picture of shape `aspect` (width over
 * height: the game's Wide Screen squeeze); in the menu's drawing (menu_gx_begin), nothing in the backing's mask pass.
 * Leaves the menu's 3D space loaded. */
void title_art_draw(float show, long frame, float scale, float aspect);
/* 1 when the game's logo was read (the main page's title then is the logo, else the PICONET wordmark) */
int title_art_logo(void);
/* The logo alone (its surround under it at the game's 0.75, then the logo), `show` its opacity, filling the rectangle
 * x0 y0 (its top left) .. x1 y1 (its bottom right) of whatever space is loaded (menu_gx_2d's pixels, or a 3D space at
 * z 0 with y up: y0 the top). Nothing in the backing's mask pass. */
void title_art_logo_rect(float x0, float y0, float x1, float y1, float show);
/* The menu's clock (seconds: the host's when the frames are on it, a field a frame in lockstep tests), each frame: the
 * time base the logo's fire reads (menu_time_base) */
void title_art_clock(double seconds);
/* PRESS START's lower edge as a share of the picture's height (0 top .. 1 bottom) */
float title_art_prompt_bottom(float scale);
/* a course's picture on the course select (the online vote's cards): our own small copy (CMPR 320 x 196, in a
 * menu_gx image), made from the disc's file at the first ask and kept until title_art_venues_release; 0 when the disc
 * has none for it or eight venues are kept; uv the part to draw (u0 v0 u1 v1). -1: Random course's (no venue's) */
menu_gx_image title_art_venue(int course, float uv[4]);
/* picture `index` of a game picture file (a path under the disc's root with no leading slash, e.g.
 * "bmp_e/bmp_cha_blood.tpl.lz": read as the game's bitmap loader reads it) as an image of ours; 0 when the disc has no
 * such file or picture. The caller keeps the image. */
menu_gx_image title_art_picture(const char *name, uint32_t index, int *w, int *h);
void title_art_venues_release(void);   /* every copy given back (a vote's end) */

#endif
