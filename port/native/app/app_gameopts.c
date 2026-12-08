/* app_gameopts.c: the game's own controller options from our Options (CONTROLLER, SET UP IN THE GAME): the screen
 * where a player calibrates the stick, sets the buttons and the rumble, which the game keeps in its save
 * (README.md, "The game's own controller options").
 *
 * The recomp's design (port/core options_screen.cpp), at the place the native program has its title: there the title
 * stands, the boot's memory card sequence has loaded the save, and the watch asks for Options (MODE_REQUEST), then for
 * its controller menu once Options' first menu stands, and ends when the player backs out of it (B: the first menu
 * asked for again). Natively the title is app_direct.c's: a title request between two races, where the next race is
 * set up. A visit:
 *   1. asked (app_gameopts_ask, the menu's row): the demo's race hands back (sim_demo_end), as for a race from the menu;
 *   2. at the title request: Options asked for in its place (.bss 0x968 = 3); the game's mode machine starts it
 *      (fn_1_A96FC: the mode heap, fze.option.rel read from the disc and linked, app_module.c, its _prolog);
 *   3. Options' first menu stands: the save loaded as the title's memory card sequence loads it (fze.title.rel fn_8_2660
 *      states 15 and 16: the card task fn_1_AA6D8(2, 0, {1, 0x104, .., &lbl_1_bss_718E0}), its end fn_1_B7C00, its
 *      result fn_1_B7C5C, then fn_1_C34F0, the save's options put in their places), from the card of app_card.c:
 *      the player's record. The card task also notes the card it read, which the game's save then requires;
 *   4. the controller menu asked for (.bss 0x96A = 0x4D), as the first menu's Controller does (fn_4_D7C);
 *   5. the player in it, with the pad (app_padowner.c): each screen saves through the game's save screen
 *      (SUBMODE_OPTION_SAVE) when the player changed something and confirmed: the game's save, whole, written to the
 *      card, so to the record (menu_progress.c progress_card_write);
 *   6. B asks for the first menu again: once it stands, Options is left as its own first menu leaves it (fn_4_D7C on
 *      B: .bss 0x970 = 1; fn_4_800 then fades out and asks for the mode select, 1), and the game exits Options
 *      (fze.option.rel unlinked);
 *   7. at that request the demo comes back: the title asked for in its place, which app_direct.c answers with the next
 *      demo race; our menu opens on Options' CONTROLLER page at the demo's gate.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdlib.h>
#include <string.h>

#include "app_rt.h"
#include "sim_demo.h"
#include "sim_facts.h"

#define BSS(x) (SIM_MAIN_REL + SIM_REL_BSS + (uint32_t)(x))
#define TEXT(x) (SIM_MAIN_REL + SIM_REL_TEXT + (uint32_t)(x))
#define MODE BSS(0x960)               /* the mode the game is in, its sub-mode at +2 */
#define SUBMODE BSS(0x962)
#define MODE_ASKED BSS(0x968)         /* the mode and the sub-mode asked for (-1: none) */
#define SUBMODE_ASKED BSS(0x96A)
#define LEAVE BSS(0x970)              /* a mode's fade out and leave (fn_4_D7C, fn_4_800) */
#define GAME_DATA BSS(0x718E0)        /* lbl_1_bss_718E0: the save's game data */
#define MD_TITLE 10
#define MD_OPTION 3
#define SUB_OPTION_MENU 0x4B          /* port/core game facts SUBMODE_OPTION_MENU, _SAVE, _CONTROLLER */
#define SUB_OPTION_SAVE 0x4C
#define SUB_OPTION_CONTROLLER 0x4D
#define LOAD_ARGS (SIM_ARENA_STACK + 0x1100u)   /* the card task's 0x24 bytes of arguments, read in the call */

typedef void (*fn_v)(void);
typedef void (*fn_load)(uint32_t, uint32_t, void *);
typedef uint32_t (*fn_r)(void);

enum { IDLE, ASKED, OPTIONS, LOADING, OPENING, OPEN, LEAVING };
static int s_state, s_saving, s_saves, s_back;
static const char *const s_names[] = {"idle", "asked", "options", "loading", "opening", "open", "leaving"};

extern __thread int app_demo_on;
int app_step_demo_running(void);
void app_step_demo_set(int on);
void app_menu_gameopts_shown(int in);
int app_menu_racing(void);
void app_title_sound_start(void);

static int16_t w16(uint32_t at) { return (int16_t)app_r16(at); }
static void to(int state)
{
    uint64_t app_frame_number(void);
    app_say("game options: %s -> %s at frame %llu (mode %d sub-mode %d)", s_names[s_state], s_names[state],
            (unsigned long long)app_frame_number(), w16(MODE), w16(SUBMODE));
    s_state = state;
}

int app_gameopts_ask(void)
{
    if (s_state != IDLE || !app_demo_on || app_menu_racing() || !app_step_demo_running() || sim_demo_ending())
        return -1;
    s_saves = 0, s_back = 0;
    to(ASKED);
    void app_direct_hand_back(const char *why);   /* app_direct.c: the one exception, said */
    app_direct_hand_back("the game's own controller options in the title's place");   /* (as for a race from the menu) */
    return 0;
}

int app_gameopts_active(void) { return s_state != IDLE; }
/* (the driver's state "game_options", app_driver.c) the visit's state by its log name and the game's sub-mode now; NULL idle */
const char *app_gameopts_said(int *sub)
{
    *sub = w16(SUBMODE);
    return s_state == IDLE ? NULL : s_names[s_state];
}
/* the pad is the game's in the controller options only (a fact of the pad's owner, app_padowner.c) */
int app_gameopts_pad(void) { return s_state == IDLE || s_state == OPEN; }
/* 1 once, after a visit ended: our menu opens on its CONTROLLER page (app_menu.c) */
int app_gameopts_back(void)
{
    const int b = s_back;
    s_back = 0;
    return b;
}

/* once a frame, first in the mode machine's frame (app_direct.c app_mode_hook): 1 when the visit has the frame (the
 * hook sets up no race) */
int app_gameopts_frame(void)
{
    const int16_t mode = w16(MODE), sub = w16(SUBMODE), asked_mode = w16(MODE_ASKED), asked_sub = w16(SUBMODE_ASKED);
    switch (s_state) {
    case IDLE:
        return 0;
    case ASKED:
        /* the demo's race has handed back and exited: Options in the title's place */
        if (asked_mode != MD_TITLE || mode != -1)
            return 0;
        app_demo_on = 0;
        app_step_demo_set(0);
        app_menu_gameopts_shown(1);
        /* the title's sound start, as at every title request (app_direct.c): the race's sounds were stopped by
         * MD_GAME's exit (fn_1_A0AA4: its stop commands, then the race's pack unloaded), and the recomp's visit
         * leaves a title that has run its set-up's sound start: the common pack and the effects' volumes, so
         * Options' cursor sounds (fn_1_A2D84) play over its music (its _prolog's fn_1_A176C, track 55 yobi2.adx) */
        app_title_sound_start();
        app_w16(MODE_ASKED, MD_OPTION);
        to(OPTIONS);
        return 1;
    case OPTIONS:
        /* its first menu stands (its _prolog asked for it): the save, as the title's card sequence loads it */
        if (mode != MD_OPTION || sub != SUB_OPTION_MENU || asked_mode != -1 || asked_sub != -1)
            return 1;
        if (((fn_r)sim_fn_host(TEXT(0xB7C00)))() != 0)
            return 1;   /* (a card task of the game's running: its end first) */
        memset(app_g(LOAD_ARGS), 0, 0x24);
        *app_g(LOAD_ARGS) = 1;                  /* unk0 1: the game data */
        app_w32(LOAD_ARGS + 0x4, 0x104);
        app_w32(LOAD_ARGS + 0xC, GAME_DATA);
        ((fn_load)sim_fn_host(TEXT(0xAA6D8)))(2, 0, app_g(LOAD_ARGS));
        to(LOADING);
        return 1;
    case LOADING: {
        if (((fn_r)sim_fn_host(TEXT(0xB7C00)))() != 0) {
            if (getenv("APP_CARD_LOG")) {   /* (tests) the driver's slot 0 entry: kind, next state, state, its work's timer and result */
                const uint32_t e = BSS(0x716C8), w = app_r32(e + 0x24);
                app_say("game options: card task: kind %u next %u state %u timer %d result %d", *app_g(e + 2), *app_g(e + 3),
                        *app_g(e + 4), w ? (int16_t)app_r16(w + 2) : 0, w ? (int32_t)app_r32(w + 4) : 0);
            }
            return 1;
        }
        const int32_t result = (int32_t)((fn_r)sim_fn_host(TEXT(0xB7C5C)))();
        if (result == 0)
            ((fn_v)sim_fn_host(TEXT(0xC34F0)))();
        else
            app_say("game options: the save did not load (the card task's result %d): the game's options are its defaults, "
                    "and its save screen may refuse", result);
        app_w16(SUBMODE_ASKED, SUB_OPTION_CONTROLLER);   /* as the first menu's Controller asks (fn_4_D7C) */
        to(OPENING);
        return 1;
    }
    case OPENING:
        if (mode == MD_OPTION && sub == SUB_OPTION_CONTROLLER)
            to(OPEN);
        return 1;
    case OPEN: {
        static int16_t seen = -1;
        if (sub != seen && sub >= 0)   /* (-1 between two of its screens) */
            app_say("game options: the game's sub-mode %d (0x%X)", sub, (unsigned)(uint16_t)sub), seen = sub;
        if (sub == SUB_OPTION_SAVE && !s_saving)
            s_saves++;
        s_saving = sub == SUB_OPTION_SAVE;
        /* B in the controller menu asks for the first menu; once it stands, Options is left as its B leaves it */
        if (mode == MD_OPTION && sub == SUB_OPTION_MENU && asked_sub == -1 && asked_mode == -1) {
            if ((int32_t)app_r32(LEAVE) <= 0)
                app_w32(LEAVE, 1);
            app_say("game options: the player left the controller options; the game saved %d time%s", s_saves,
                    s_saves == 1 ? "" : "s");
            to(LEAVING);
        } else if (mode != MD_OPTION && mode != -1)
            app_fail("game options: the game left its Options for mode %d", mode);
        return 1;
    }
    case LEAVING:
        /* Options has exited (fze.option.rel unlinked) and asks for its next mode: the title's request in its place, the
         * demo's race next (app_direct.c) */
        if (mode != -1 || asked_mode == -1)
            return 1;
        app_w16(MODE_ASKED, MD_TITLE);
        app_demo_on = 1;
        app_step_demo_set(1);
        app_menu_gameopts_shown(0);
        s_back = 1;
        to(IDLE);
        return 0;
    }
    return 0;
}
