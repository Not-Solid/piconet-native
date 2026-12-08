/* app_original.h: Classic, F-Zero GX as it shipped (app_original.c; README.md "The original game")
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_ORIGINAL_H
#define APP_ORIGINAL_H

/* 1 for the whole life of the process that runs Classic (the program started with --original-game: its own process,
 * started by the menu's CLASSIC), 0 in every other start. Classic is vanilla but for one change (B at the title screen
 * back to Piconet), so anything of ours that changes the game, its flow or its data (a skip, a rule, a stat pack, an
 * intro left out) tests this and stays out when it is 1. The one way in is the player's mods: Classic lays the offline
 * set of the mods that are on (app_mods.h; owner 2026-11-20: single player is Classic). Set by main before anything
 * starts */
extern int app_original_on;
/* 1 once the main page's CLASSIC was chosen in this process: Classic starts in its place at its end (app_original_ask;
 * the updates keep a ready package for a later end then, app_update.c) */
int app_original_asked(void);

#endif
