/* app_padowner.h: ONE OWNER OF THE PAD, decided in one place (render1-vk139, the owner 2026-11-29: "One singular way ...";
 * fzgx-docs agent_docs/render1/pad-owner.md). Every control of the pad (each button, the stick, the C-stick, the triggers)
 * and the window's keys and pointer have ONE owner a frame, from the program's state: app_padowner.c po_decide, its
 * ARRANGEMENTS table. Every reader asks it: the menu's buttons (app_menu.c), the game's PADRead (app_pad.c: what it writes
 * into the game's pad is the game's or the spectator's share only, so the core's spectator, practice and course map read
 * no more than that), the pause menus' claims (app_pause.c), the replay bar (app_replays.c), the drive, the sheet over it
 * and the spectate column (menu.c, menu_lobby.c through the weak hooks in menu.h), the hints they draw.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_PADOWNER_H
#define APP_PADOWNER_H

#include <stdint.h>

#include "menu.h"   /* PO_* owners, MENU_BTN_* */

/* the controls: the GameCube pad's, and the window's keyboard and pointer (the menus') */
enum {
    PO_A, PO_B, PO_X, PO_Y, PO_Z, PO_L, PO_R, PO_START, PO_DUP, PO_DDOWN, PO_DLEFT, PO_DRIGHT,
    PO_STICK, PO_CSTICK, PO_TRIG, PO_KEYS, PO_ENTER, PO_POINTER, PO_CONTROLS
};

/* each frame, at its start (app_menu.c app_menu_frame, before the menu takes its buttons): the menu's buttons (MENU_BTN_*)
 * from the pads, the window's keys and the pointer, the share of the menu's owners only; `script`: a test's (they are
 * the pads' buttons, routed alike) */
uint32_t app_pad_owner_menu_frame(int scripted, uint32_t script);
/* the editors' keys (MENU_KEY_*) this frame: the window's, when its keys are a menu owner's and not a field's letters */
uint32_t app_pad_owner_menu_keys(uint32_t window_keys);
/* the window's keys (MENU_BTN_*) an owner takes now (app_pause.c: the window's Esc as Start; menu_lobby's Esc) */
uint32_t app_pad_owner_keys_of(int owner);
/* what the game's PADRead takes of port `port` now: GameCube button bits (0x1F7F), and the sticks' */
typedef struct {
    uint16_t buttons;   /* the buttons the game (or the spectator) takes */
    uint8_t reads;      /* any of it: else the pad at rest, connected */
    uint8_t stick, cstick, trig;
    uint8_t rewind;     /* the C-stick is the drive's or the practice's rewind (app_pad.c keeps it from the game) */
    uint8_t owner;      /* PO_GAME or PO_SPECTATOR (the log) */
    uint8_t paused;     /* the pad is away from the race for its pause only (the pause menu over a practice or a race of
                         * the lobby, R_PAUSE): app_pad.c hands the race the controls still held when it comes back */
} app_pad_route;
void app_pad_owner_game(int port, app_pad_route *r);
/* a press of the game's (app_pad.c, its edge): for the check */
void app_pad_owner_game_pressed(int port, uint16_t buttons);
/* the C-stick moves the analog cursor (app_input.c) */
int app_pad_owner_cursor(void);
/* the disc setup screen's pads (app_setup.c): its owner's buttons this frame */
uint32_t app_pad_owner_setup_frame(uint32_t *pads);
/* 1 inside the owner's menu frame (app_input.c app_input_menu_sources' guard) */
int app_pad_owner_inside(void);
/* a read of the menus' sources outside the owner: the check's FAILURE */
void app_pad_owner_around(const char *what);
/* the arrangement's name now (logs, the driver's state) */
const char *app_pad_owner_now(void);

#endif
