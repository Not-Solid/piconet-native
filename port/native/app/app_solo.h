/* app_solo.h: a Solo mode that is the game's own, as a plain game in the title's place (app_solo.c): Time Attack
 * (app_timeattack.c), Grand Prix (app_grandprix.c). The visit is one; each mode gives its set-up and its words.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_SOLO_H
#define APP_SOLO_H
#include <stdint.h>

typedef struct app_solo_mode {
    const char *name;             /* the log's words ("time attack") */
    const char *seam;             /* the start's line (app_seam.h: "Time Attack") */
    uint32_t opponents;           /* the race block's opponents word, for the title request's line only */
    /* the select module's set-up for the mode, once the player's save is the game's data (the title request still
     * held): 1 done (MD_GAME is asked next), 0 not yet (called again next frame: a mode's own step before its race,
     * such as Time Attack's card ghost list, polls here) */
    int (*set_up)(void);
    void (*racing)(int end);      /* once a frame while MD_GAME or a mode of the game's the visit let run (APP_SOLO_RUN)
                                   * runs (0), once at the end (1): the mode's log lines; may be NULL */
    /* MD_GAME has exited and asks for a mode other than the title's or the select screen's, or a mode of the game's
     * that the visit let run (APP_SOLO_RUN) has exited and asks for the next (any, the title's too): 1 while the mode
     * holds the frame for it (the mode machine starts nothing), APP_SOLO_RUN to let the game's own mode machine start
     * and run the mode asked (Grand Prix's ceremony, mode 14: the visit watches for its exit's request and asks again),
     * 0 when it is done (it asked for the title, or leaves it). NULL: none */
    int (*ending)(int16_t asked);
    void (*page)(void);           /* our menu's page after the visit (menu.c, app_menu.c calls it) */
    /* A mode of several races (a cup), each in a race instance of its own (app_solo.c "Each race its own instance");
     * NULL both: one race, one instance.
     * next_phase(from, to): the game's phase machine changes phase (its exit has run, its init has not): 1 when the
     *   race this instance ran is over and the mode's next race starts here (Grand Prix: 0x2A -> 0x25).
     * carry(take): the state the game keeps from one race into the next, as data in the game's own layout: take 1,
     *   the running instance is the race that is over, in the frame of that phase change (or the frame's end after):
     *   copied out to host memory; take 0, the running instance is the next race's, MD_GAME started and its first
     *   phase's init next: laid in. */
    int (*next_phase)(int from, int to);
    void (*carry)(int take);
    /* behind(from, next): a next race's instance behind the shown one, at each phase site until it waits there: 1 it
     *   waits here for the cut (its carry(0) then, and the init of `next` runs in it as the shown race); 0 it runs on
     *   behind, drawn and heard by nobody. NULL: it waits at its first site, before its first phase's init */
    int (*behind)(int from, int next);
} app_solo_mode;
enum { APP_SOLO_RUN = 2 };   /* app_solo_mode.ending: the game's mode machine runs the mode asked */

/* the page's START: the demo hands back and the visit begins (course and machine: the race block's words for the
 * title request's line and pipelines). 0 asked, -1 not now */
int app_solo_ask(const app_solo_mode *m, uint32_t course, uint32_t machine);
/* the same with the race in an instance of its own, prepared behind the demo and cut to (a mode of several races);
 * the demo's hand-back, as app_solo_ask, when no second race is possible now */
int app_solo_ask_behind(const app_solo_mode *m, uint32_t course, uint32_t machine);
/* the running race of the visit asks for the mode's next race: an instance of its own, booted and set up behind this
 * one now (the results' screens), cut to at next_phase. 0 asked; -1 not now (asked again; none: the game's own way,
 * the next race in this instance) */
int app_solo_next(uint32_t course);
int app_solo_next_out(void);               /* the mode's next race is behind the shown one (asked, not yet cut to) */
int app_solo_is_next(void);                /* the running instance is a next race's (its set-up: the cup's, not a new one's) */
const app_solo_mode *app_solo_now(void);   /* the visit's mode (NULL: none) */
int app_solo_active(void);                 /* a visit asked or racing */
int app_solo_hold(void);                   /* app_direct.c app_mode_hold: the mode machine starts nothing this frame */
int app_solo_title(void);                  /* app_direct.c's title request, in place of its set-up */
int app_solo_frame(void);                  /* app_direct.c app_mode_hook, first: 1 when the visit has the frame */
const app_solo_mode *app_solo_back(void);   /* once, after a visit: its mode (the menu opens on its page); NULL else */
/* the set-up's last call, as sel.rel's fn_10_D2C makes it: the ports without a player no machine (-1), the four ports'
 * 12-byte entries from the menu state (0, machine +0xE, colour +0x14, the profile's +7 and +8, 0, "AV  ", ' ', the
 * setting +0x9F) and fn_1_3EC88(humans) */
void app_solo_ports(uint32_t humans);
/* tests only (APP_TA_AI_DRIVES=1, APP_GP_TEST=drive): a mode's racing hook calls it each MD_GAME frame with the race's
 * phase. At each GO (phase 0x29) the game's CPU driver takes seat 0 (fn_1_8D894, the hand-over the game's finish makes
 * for a human's machine) with its port byte (+0x474) put back, so the game still counts the machine as port 0's
 * player (its finish, results, record, rewards key on it); the frame after its finish the byte is -1, as the finish's
 * own hand-over leaves it */
void app_solo_cpu_drives(int phase);
/* tests only (APP_ORIG_WIN=1): seat 0 comes first. Called each frame of a race's phase 0x29: every
 * other machine faster than half seat 0's speed (M+0x17C) has its speed and velocity (M+0x94..0x9C) scaled down to half
 * seat 0's, so seat 0 passes them and the game's own standings and rewards see place 0 */
void app_solo_hold_back_others(void);

#endif
