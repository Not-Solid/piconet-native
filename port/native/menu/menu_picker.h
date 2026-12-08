/* menu_picker.h: the course picker's piece over a page (menu_picker.c; README.md "The course picker"): any page opens
 * it with a cpk_spec (menu_coursepick.h) by mpk_open_with, and menu.c gives it the buttons, the pointer and its drawing
 * while it is open, over whichever page opened it. With music in it, it is Course & Music (README.md "The demo picker"
 * and "Course & Music"). Y on the main page
 * (the keyboard's Y, a click on the hint) opens it over the race: one piece at the left with three tabs (L and R):
 * COURSE, the demo's courses as the venues' picture cards; MUSIC, what the menus play (the playlists, the favourites,
 * every track, a search); COURSE MUSIC, the music each course races to. B goes back a page or closes it, Y closes it.
 * It takes the buttons while open and never the camera: the race and the main page go on under it.
 *
 * Use (menu.c): mpk_init once at menu_init (the kept choice); mpk_open on Y; each update while mpk_open_now(),
 * mpk_update with the buttons; mpk_draw flat after the main page's hints; the pointer through mpk_pointer_at,
 * mpk_pointer and mpk_click while open.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_PICKER_H
#define MENU_PICKER_H
#include <stdint.h>
struct cpk_spec;

/* the kept choice (menu_config's demo_course, demo_music; the music is the program's, app_music.h) */
void mpk_init(uint32_t course, const char *music);
void mpk_open(double now);                    /* Course & Music: the demo's courses, Shuffle, the music tabs */
void mpk_open_with(double now, const struct cpk_spec *spec);   /* the piece for a caller (menu_coursepick.h) */
int mpk_open_now(void);                       /* 1 open (it takes the buttons) */
/* the D-pad's course (menu.c): the course kept (0 Shuffle); the list's course `steps` cards from `from` (0: the kept
 * one, under Shuffle the one racing), wrapping, Shuffle left out (0: no list); one chosen as its card's A does */
uint32_t mpk_course(void);
uint32_t mpk_course_step(uint32_t from, int steps);
void mpk_course_choose(uint32_t course);
void mpk_cancel(void);                        /* closed at once (the menu hidden under it) */
/* each update while open: the buttons pressed this frame (with Up and Down's repeats) and held; 1 when it closed */
int mpk_update(double now, uint32_t pressed, uint32_t held);
int mpk_owns(int item);                       /* an item of mpk_pointer_at's */
int mpk_hover(int item, int apply);           /* the pointer over it (menu.h menu_hover): 1 when it has a focus; apply: give it */
void mpk_click(int item, uint32_t button);    /* menu_click's: taken by the next mpk_update */
/* the pointer (EFB pixels): while open, the item under it (>= 0; off the piece too: a click there closes it) and its
 * look (1 over something to click); -1 while closed */
int mpk_pointer_at(float x, float y, int valid, int *look);
void mpk_pointer(float x, float y, int valid, int held);   /* menu_pointer's: the buttons held (typing's clicks) */
/* flat, in both of the menu's passes (menu_2d.h); nothing once closed */
void mpk_draw(double now, float aspect, uint32_t picture_width);
int mpk_shown(double now);
void mpk_hidden(void);                        /* a menu frame it is not shown in (menu.c): its memory given back */
float mpk_amount(double now);                 /* its share shown: 0 .. 1 opening, 1 .. 0 closing */

/* ---- for the pages' Now playing piece (menu_nowplaying.c): the strip's names, bars and meter, and its click ---- */
/* what the menus play now: the track's name; where it comes from ("" a track picked alone; the course under the
 * course's own music; a playlist); a key that changes when what is heard does. 0: no music known */
int mpk_playing(char *key, size_t kn, char *name, size_t nn, char *from, size_t fn);
void mpk_meter(double now);                   /* the level meter's step, once a frame whoever asks */
void mpk_bars(float x, float y, float h, float step, uint32_t c);   /* the four level bars: x their left, y their middle */
int mpk_music_open(void);                     /* Course & Music is open (its own strip shows what plays) */
/* its container's key in the driver's tree (menu.c opens it): "course_music" (Course & Music), else "courses" */
const char *mpk_tree_key(void);
void mpk_open_music(double now);              /* Course & Music opened on its MUSIC tab */

#endif
