/* app_hud.h: THE GAME's HUD, ONE ANSWER A FRAME (render1-vk144, 2026-11-29; fzgx-docs agent_docs/render1/hud-owner.md).
 *
 * What of the game's race HUD is drawn, at what opacity, and why, is answered by ONE function from the program's state, once
 * EVERY shown frame (gfx.h gfx_set_hud_owner: at the shown race's drawing's start, or at the first 2D span of a frame no race
 * draws; gfx keeps the answer as its word; there is no other way to set that word). Nothing saves or restores it: every former writer is a state the answer reads.
 *
 *   the state (in this order)                        the game's HUD   our course map   why
 *   the menu's pages or its title view over the race  off              off              APP_HUD_MENU
 *   Piconet TV (app_tv.h): between its races (the       off              off; over a      APP_HUD_TV
 *     demo's race: a racer nobody follows) and over a                     watched race on
 *     race it watches (the overlay carries the race:                      with --tv-map
 *     tv_show.cpp's clean picture)                                        game
 *   the lobby's column over a watched race, and a      off              on               APP_HUD_COLUMN
 *     way back begun under it, to its cut
 *   a scene load holds it (its word 0: from the cut    off              (under the hold) APP_HUD_BUILD
 *     until the build is whole; a way out's end)
 *   a scene load fades it (its word between 0 and 1)   on, opacity      on               APP_HUD_FADE
 *   the drive (the menu's race driven, at rest)        the speed alone  on               APP_HUD_DRIVE
 *   a frame no race draws (the game's own Options     on (its 2D)      off              APP_HUD_SCREEN
 *     in the title's place: app_gameopts.c)
 *   anything else (a race, Practice, a replay, Full    on               on               APP_HUD_RACE
 *     view, a pause)
 *
 * THE HOLD IS THE GAME's HUD's ONLY (main's call, 2026-11-29): the scene load keeps the picture at the world's place (the post)
 * and lays it back at THE HUD's END (gfx.h gfx_hud_end, Aurora's GX_AURORA_HUD_END), which gfx sends at the host overlay's start;
 * everything the host draws (the sheets, the replay bar and its hints, the lobby's column and strip, the pause menu, toasts, the
 * frame rate) comes after it and shows by its own screen's state. A host piece that belongs with the HUD takes the answer's
 * opacity itself: our course map (app_minimap.inc), the drive's and Practice's C-stick hint, and what goes with the old world on
 * a way out (the pause menu kept up through it, menu_pause.c P.keep; the replay bar after B, menu_replaybar.c leaving).
 *
 * The parts (the race's part mask, .data 0x3D544, and the faces' window word) are the answer's too: put after the frame's steps,
 * where the race's own HUD pass writes the mask (app_hud_parts, app_step.c), from the same state (the drive).
 * THE CHECK (always on, its line at the end): the part mask found changed between the answer's put and the next frame's
 * drawing, a host row drawn inside the HUD's pass outside its own parts (gfx.h gfx_hud_check), a HUD pass never ended: each a
 * FAILURE. Presentation only: no word a race step reads is written (the mask and the faces' word are drawing's alone).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#pragma once
#include <stdint.h>

typedef enum { APP_HUD_RACE, APP_HUD_DRIVE, APP_HUD_FADE, APP_HUD_BUILD, APP_HUD_COLUMN, APP_HUD_MENU, APP_HUD_TV, APP_HUD_SCREEN, APP_HUD_WHYS } app_hud_why;
typedef struct {
    int shown;          /* the game's HUD drawn (gfx's word: hidden = !shown) */
    int speed_alone;    /* its parts: the speedometer alone, the faces board off (the drive) */
    int map;            /* our course map drawn with it (the column keeps it while the game's HUD is off) */
    float opacity;      /* the scene load's word: 1 none; below 1 the hold's share (Aurora's lay at the HUD's end) */
    app_hud_why why;
} app_hud;

void app_hud_start(void);                  /* app_menu.c, with the other gfx hooks: the owner given to gfx */
const app_hud *app_hud_now(void);          /* this frame's answer */
int app_hud_shown(void);                   /* (the menu's readers: weak there) */
int app_hud_map(void);
float app_hud_opacity(void);
/* app_step.c, after the frame's steps of the shown demo race (where the race's own HUD pass writes the mask): the answer's parts
 * put into the race (`running`: its steps ran) */
void app_hud_parts(int running);
