/* menu_confirm.h: a yes/no question over the menu (menu_confirm.c; README.md "A yes/no question"). One question at a
 * time: a black leaning slab in the middle of the picture with the question and two choices, YES and NO, the chosen
 * one on the green plate (NO at first); A takes the one chosen, B is NO; the pointer hovers and clicks them, a click
 * off the slab is NO. The page that asks keeps its own state and reads the answer from mcf_update.
 *
 * Use (menu.c's EXIT): mcf_ask(MY_ID, "EXIT THE GAME?", now); then each update while mcf_asking() is MY_ID, give it
 * the buttons and act on its answer; draw it last over the pages (mcf_draw, flat), and route the pointer through
 * mcf_pointer_at / mcf_click while it asks.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_CONFIRM_H
#define MENU_CONFIRM_H
#include <stdint.h>

enum { MCF_NONE, MCF_YES, MCF_NO };

/* opens the question (display words: capitals), NO chosen; `id` is the asker's, given back with the answer */
void mcf_ask(int id, const char *question, double now);
void mcf_ask_yes(int id, const char *question, double now);   /* (YES chosen at the start) */
/* an answer the menu's own handler took for another asker (the Garage's EMBLEM): MCF_YES / MCF_NO once for `id`,
 * MCF_NONE otherwise */
int mcf_take(int id);
/* closes it at once with no answer (the menu hidden under it) */
void mcf_cancel(void);
/* the id of the question open and taking the buttons, -1 none */
int mcf_asking(void);
/* each update while it asks: the buttons pressed this frame (menu.h MENU_BTN_*) and a click taken by mcf_click;
 * MCF_YES or MCF_NO once (and *id the asker's), the question then closing; MCF_NONE meanwhile */
int mcf_update(double now, uint32_t pressed, int *id);
/* the pointer (EFB pixels, menu_pointer_at's): while it asks, what is under it (an item for mcf_click, >= 0; anywhere
 * off the slab too, as a click there is NO) and its look (1 over a choice); -1 while it does not ask */
int mcf_pointer_at(float x, float y, int valid, int *look);
int mcf_owns(int item);                       /* an item of mcf_pointer_at's */
int mcf_focusable(int item);                  /* YES or NO (the plate goes to it as the pointer moves on: menu.h menu_hover) */
void mcf_click(int item, uint32_t button);    /* menu_click's: taken by the next mcf_update */
/* flat, in both of the menu's passes (menu_2d.h), over everything of the page; nothing once closed */
void mcf_draw(double now, float aspect, uint32_t picture_width);
int mcf_shown(double now);                    /* drawn now (asking, or closing) */

#endif
