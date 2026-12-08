/* menu_custom.h: Online -> CUSTOM LOBBIES (menu_custom.c; README.md "Custom lobbies"): the browser and its create face,
 * a flat page as Replays' is, and the host's Edit rules, the same editor flat over the lobby's page. Every word of a lobby,
 * a rule or a refusal is the link's (menu_online.h); the page draws them and passes the player's acts on.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_CUSTOM_H
#define MENU_CUSTOM_H
#include <stdint.h>

enum { MCL_STAY = 0, MCL_LEAVE = 1, MCL_LOBBY = 2 };   /* (GUI_STAY, GUI_LEAVE; and the lobby's page) */

/* each update (menu.c), whatever the page: the list asked for while the page shows (MO_ACT_BROWSE), off when it goes */
void mcl_frame(double now, int shown);
void mcl_enter(double now);                            /* the browser face, the focus on its first lobby */
/* the page's update at rest: MCL_STAY, MCL_LEAVE (back to Online), MCL_LOBBY (the lobby taken: the lobby's page) */
int mcl_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat);
int mcl_leave_asked(void);                             /* a click on B's hint: leave */
void mcl_draw(double now, float appear, int word_at_rest, float aspect, uint32_t picture_width);
int mcl_pointer_at(float x, float y, int *look);
int mcl_hover(int item, int apply);
void mcl_click(int item, uint32_t button);
void mcl_pointer(float x, float y, int valid, int held, float wheel);
void mcl_tune(void);
/* the lobby the player was last in was a custom lobby (its leave, or its end, goes back to the browser) */
int mcl_lobby_custom(void);
/* the program's list of modes changed (a scan done): the editor's modes read again */
void mcl_modes_changed(void);

/* the host's Edit rules over the lobby's page (menu.c gives it the buttons, the pointer and its drawing while shown) */
int mcl_edit_shown(void);
void mcl_edit_open(double now);
void mcl_edit_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat);
void mcl_edit_draw(double now, float appear, float aspect, uint32_t picture_width);

#endif
