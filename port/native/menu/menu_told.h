/* menu_told.h: what the player is told (menu_told.c; README.md "Told", "Notices"): the server's notice banner, its message of the
 * day on the Online page, and the online link's reason line (menu_online.h
 * `told`: a desync, a requeue and its cause, the servers at capacity, a retired server's words, the link lost), drawn
 * flat at the top's middle under the program's own small plates, on the online pages and over the online race it came
 * in. It stays until the link takes it down (the player acts, or their next race starts): never the next lobby state.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_TOLD_H
#define MENU_TOLD_H
#include <stdint.h>

/* where the told line shows: no place for it, an online page, the Online page (its message of the day too), over a
 * race */
enum { MTD_NONE, MTD_PAGE, MTD_ONLINE, MTD_RACE };

/* 1 when something would be drawn over a race now (the race overlay's frame is begun for it) */
int mtd_wanted(double now, int where);
/* flat (m2_*), after the pages: `top` the foot of what stands above it at the top's middle (1080ths; 0 none);
 * banner_on: the server's notice banner may show (every menu page but the title view and the drive; over a race) */
void mtd_draw(double now, float aspect, uint32_t picture_width, float top, int where, int banner_on);

#endif
