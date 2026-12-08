/* menu_quick.h: Online -> QUICK PLAY (menu_quick.c; README.md "Quick Play"), the owner's layout B2-a: a flat page as
 * Custom lobbies' is: the hero card (the lobby ANY LOBBY names, its live race in the picture) and OTHER LOBBIES, a
 * table that scrolls. Every fact is the link's (menu_online.h); a place with nothing from the server stays blank.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_QUICK_H
#define MENU_QUICK_H
#include <stdint.h>

enum { MQP_STAY = 0, MQP_LEAVE = 1, MQP_LOBBY = 2 };   /* (as menu_custom.h's MCL_*) */

/* each update (menu.c), whatever the page: shown while the page shows (the chat's lines at rest held to three) */
void mqp_frame(double now, int shown);
void mqp_enter(double now, const char *lobby_id);      /* the focus on that lobby (NULL or "": the hero card) */
/* the page's update at rest: MQP_STAY, MQP_LEAVE (back to Online), MQP_LOBBY (a lobby asked for: its page) */
int mqp_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat);
int mqp_can_join(void);                                /* A joins the focused lobby now (not full, of this version, no join on its way);
                                                        * 2: no lobby is named and A opens a new one */
const char *mqp_joined(void);                          /* the lobby the last MQP_LOBBY asked for ("" Any lobby's queue) */
/* at_rest: no page change under way; title_own: no anchor glides into QUICK PLAY (at rest, or a change from a page
 * not its parent: the lobby's page after leaving it), so the page draws its title, with its count line's alpha */
void mqp_draw(double now, float appear, int at_rest, int title_own, float aspect, uint32_t picture_width);
/* the title's place at rest (1080ths: its caps' left and middle, its size), for the anchor's glide into it */
void mqp_title_place(float *x, float *y, float *size);
int mqp_pointer_at(float x, float y, int *look);
int mqp_hover(int item, int apply);
void mqp_click(int item, uint32_t button);
void mqp_pointer(float x, float y, int valid, int held);

#endif
