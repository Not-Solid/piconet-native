/* menu_trackmap.h: a course's track drawn in 3D on a card (menu_trackmap.c; README.md "The track on a course card").
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_TRACKMAP_H
#define MENU_TRACKMAP_H
#include <stdint.h>

/* Where and how a card shows its track. Points are EFB pixels; the room is in the page's units (1080ths), turned into
 * pixels by ax and ay (the EFB's pixels a unit across, folded with the page, and down). */
typedef struct trackmap_card {
    float corner[4][2];   /* the card's frame: top left, top right, bottom right, bottom left (EFB pixels; it may be cut
                           * shorter than the room below: the track shows inside it only) */
    float cx, cy;         /* the point the track turns about on the screen (EFB pixels) */
    float ax, ay;         /* EFB pixels a page unit, across and down */
    float half_w, half_h; /* the room the track may take each way from cx cy (page units) */
    uint32_t ground;      /* the frame's colour under the track (r g b a) */
    uint32_t tint;        /* the track's colours times this: its strength (the card looked at: white) */
    int turning;          /* it turns slowly (the card looked at), else it stands where it last stood */
    double now;           /* the menu's clock (seconds): the turn's time */
} trackmap_card;

/* The course's track (the game's stage number: its course file stage/COLI_COURSENN.lz) on a card, in the menu's
 * drawing (menu_gx_begin), nothing in the backing's mask pass. The first ask reads the file and builds the shape on a
 * thread of its own (host memory, kept for the program's life; one read at a time); until then the frame alone is
 * drawn. Returns 1 drawn, 0 the frame alone (being read), -1 nothing drawn: the course has no track data (the caller
 * draws something else). Leaves menu_gx_2d's space loaded. */
int trackmap_draw(uint32_t course, const trackmap_card *c);

/* (render1-vk125) The courses' tracks read ahead: each one not asked yet is wanted now, the reader taking one at a time
 * on its own thread (as a first draw asks it); called each frame of the menu with every course (menu.c), so a course's
 * card (menu_coursepick.h cpk_tile_draw: the course pick, the lobby's vote) has its track from its first frame. */
void trackmap_prepare(const uint32_t *courses, int n);

#endif
