/* app_timeattack.c: Solo's TIME ATTACK, the game's own Time Attack (race type 2) as a plain game: three laps, the
 * game's own records, ghost, results, name entry, save and menus (README.md, "Time Attack").
 *
 * The visit is app_solo.c's (the demo hands back; at the title request the boot's state, a plain game, the player's
 * save loaded; the way back to our page): this file gives its set-up, sel.rel's for Time Attack (fn_10_D2C, fn_10_4568,
 * fn_10_1F9C): the menu state (entry 2, one human, the course; port 0's machine as the machine select leaves it, a Garage build as itself: its record in the port's profile, app_solo_machine.c), the ghost
 * slots reset (fn_1_EB29C), the lineup and the machine preload (fn_1_34E08), the picture groups 0x8B and 0xA1, no rule
 * flags, the race type 2, the setup block (3 laps, the course, back to the title as every native race, 1 racer) and
 * port 0's entry. The race is the game's from there: its fly-over and countdown, its pause (Continue, Retry, Settings,
 * Select Course, Quit), its results, name entry and autosave, its menu after the race (Retry races the ghost of the run,
 * Settings, Select Course, Replay, Save Replay, Save Ghost, Quit); Quit asks for the title, Select Course for the
 * select screen (taken as the title's): the demo again and our menu on the TIME ATTACK page.
 * Race type 2's frame check (fn_1_2C768, fn_1_35178: the race clock against a count of the steps) holds with the
 * game's own pause and one step a frame, which is what a plain game has: no stood steps (our pause is a practice's),
 * no extra steps, no rollback, and app-sites.tsv's row that skips the race clock for a stood step never fires (the
 * image's STOOD word is 0 in every step). The log says the race type at every change and at the end.
 * Ghosts (the page's GHOST row: Best, Staff, Off) are chosen as the game's course select chooses them (sel.rel
 * fn_10_1F9C, fn_10_21EC, fn_10_3268 and main.rel's ghost panel fn_1_EB8F4): after the save is loaded, the card's ghost
 * list asked for (fn_1_EB330: the card driver's list of the ghost files, app_card.c's Ghosts folder) and waited for
 * (fn_1_EB4BC, 1 while it runs, 0 when the list is in: the set-up polled by app_solo.c meanwhile, the mode machine
 * held); the ghost's selection bit set
 * by the game's toggle (fn_1_F1ED0: bit 0 the staff ghost, bit i + 1 the list's entry i: for Best the list's fastest
 * of the course); then fn_1_EC910, which copies each chosen card ghost into ARAM and takes the staff ghost's id. The
 * race's set-up (fn_1_E9770) reads them back from there and the game's own GhostDisp decodes and draws them. The staff
 * ghost is the game's when the save has it bought (fn_1_F21B8); with Options' "Follow the game's progression" off it
 * is always offered: its bought bit is set in the game's data around fn_1_EC910 alone and put back at once, so the
 * save never holds it.
  * Tests: APP_TA_LOG=1, a line each second of the race (phase, race type, clock, the check's count, seat 0's speed),
 * the game's menus and its results screen's states. APP_TA_AI_DRIVES=1 (tests only, never set for a player): at GO the
 * game's CPU driver takes seat 0 (app_solo.c app_solo_cpu_drives, shared with Grand Prix's test switch), so a headless
 * run finishes its three laps with no steering script. The run stays race type 2 as long as the game's checks hold
 * (the stats, the time against the frames: the log says the type at every change); its time is the CPU's.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_card.h"
#include "app_rt.h"
#include "app_solo.h"
#include "app_solo_machine.h"
#include "menu_progress.h"
#include "menu_timeattack.h"
#include "sim_arena.h"
#include "sim_facts.h"
#include "sim_image.h"

#define BSS(x) (SIM_MAIN_REL + SIM_REL_BSS + (uint32_t)(x))
#define TEXT(x) (SIM_MAIN_REL + SIM_REL_TEXT + (uint32_t)(x))
#define MENU BSS(0x8B3A0)             /* the select screens' state */
#define R BSS(0x3C30)                 /* the race block */
#define PHASE BSS(0x3C2A)             /* the race's phase (G+0x2A) */
#define MD_TITLE 10
#define TYPE_TIME_ATTACK 2
#define GHOST_LIST BSS(0x7B1AC)       /* the card's ghosts, 127 headers of 0x28 (+1 course, +0x24 min, +0x25 s, +0x26 ms) */
#define GHOST_DATA BSS(0x7C584)       /* their samples' blocks (0: none) */
#define GHOST_STATE SIM_DATA(0x3E52C) /* the ghost task's state (14/16: decoding the ghosts raced against) */
#define GAME_BLOCK BSS(0x7F0C0)       /* the game data (records, progression) */
#define RESULTS BSS(0x8E518)          /* the results screen's control: +0xC its state (GameResultCtrl, .data 0x42B94) */
#define GAME_MENU BSS(0x25BA0)        /* the game's menu: +0x46 items, +0x4C chosen, +0x54 open (stcoli.c) */

typedef void (*fn_v)(void);
typedef void (*fn_u)(uint32_t);
typedef uint32_t (*fn_r)(void);
typedef void (*fn_setup)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);

static uint32_t s_course;
static int s_ghost;                      /* MTA_GHOST_*: the ghost raced against */
static char s_ghost_file[260];           /* MTA_GHOST_FILE: the store's file raced against (app_card.h) */
static int s_type_seen = -1, s_phase_seen = -1, s_paused_seen, s_results_seen = -1, s_ghost_seen = -1;
static uint32_t s_menu_seen = ~0u;
static int s_step;                       /* the set-up's step: 0 first, 1 the card's ghost list read */
enum { AUTO_WAIT, AUTO_ASKED, AUTO_WRITING, AUTO_DONE };
static int s_auto;                       /* the run's auto-saved best (auto_save) */
static uint32_t s_loading;               /* the fields the ghost list has taken */
enum { LOAD_FIELDS = 600 };

uint64_t app_frame_number(void);
void menu_show_timeattack(void);   /* menu_timeattack.h: our menu on the TIME ATTACK page */
static int ta_set_up(void);
static void ta_racing(int end);
static const app_solo_mode s_ta = {"time attack", "Time Attack", 0, ta_set_up, ta_racing, NULL, menu_show_timeattack,
                                   NULL, NULL};

static int16_t w16(uint32_t at) { return (int16_t)app_r16(at); }
/* the TIME ATTACK page's START (menu_timeattack.h): course, the player's machine (a stock one or a parts machine with
 * its colours and emblems, its setting: app_solo_machine.h, kept in host memory until the set-up lays it as the
 * machine select does), the ghost raced against (MTA_GHOST_*) */
int app_timeattack_ask(uint32_t course, const app_solo_build *build, int ghost, const char *file)
{
    if (app_solo_machine_take(build) != 0 || app_solo_ask(&s_ta, course, app_solo_machine_race_id()) != 0)
        return -1;
    s_course = course;
    s_ghost = ghost == MTA_GHOST_BEST || ghost == MTA_GHOST_STAFF || (ghost == MTA_GHOST_FILE && file && *file)
                  ? ghost
                  : MTA_GHOST_OFF;
    snprintf(s_ghost_file, sizeof s_ghost_file, "%s", s_ghost == MTA_GHOST_FILE ? file : "");
    char words[160];
    app_solo_machine_words(words, sizeof words);
    app_say("time attack: asked for: course %u, machine %s, setting %u, ghost %s; the demo hands back", course, words,
            app_solo_machine_now()->setting,
            s_ghost == MTA_GHOST_BEST ? "best" : s_ghost == MTA_GHOST_STAFF ? "staff" : s_ghost == MTA_GHOST_FILE ? s_ghost_file : "off");
    return 0;
}

/* the select screens' state for Time Attack and the course select's init (sel.rel fn_10_1F9C); port 0's machine as the
 * machine select leaves it (app_solo_machine_lay: a garage machine's record in the port's profile) */
static void set_up_menu(void)
{
    app_w16(MENU + 0x0, 2);                     /* Time Attack's entry */
    app_w16(MENU + 0x4, 1);                     /* one human */
    app_w16(MENU + 0x6, 1);                     /* one racer */
    app_solo_machine_lay(0);
    app_w16(MENU + 0x8C, (uint16_t)s_course);
    app_w16(MENU + 0x90, (uint16_t)s_course);
    ((fn_v)sim_fn_host(TEXT(0xEB29C)))();       /* the ghost slots reset (course select's init, fn_10_1F9C) */
}

/* the ghost chosen as the course select's ghost panel chooses one (fn_1_EB8F4's toggle), then the select screen's exit
 * (fn_10_3268): fn_1_EC910, the chosen card ghosts into ARAM and the staff ghost's id */
typedef int32_t (*fn_ri)(int32_t);
typedef void (*fn_i)(int32_t);
static void ghost_choose(void)
{
    ((fn_v)sim_fn_host(TEXT(0xF1D70)))();       /* no ghost on */
    int bit = -1;
    if (s_ghost == MTA_GHOST_BEST || s_ghost == MTA_GHOST_FILE) {
        /* Best: the list's fastest of the course; a file of the store: its entry (the list holds the ghosts' headers, the
         * card the store's view: app_card.h), by its header */
        const uint8_t *wanted = s_ghost == MTA_GHOST_FILE ? app_card_ghost_view_wanted() : NULL;
        uint32_t best = ~0u;
        for (int i = 0; i < 127; i++) {
            const uint32_t h = GHOST_LIST + 0x28u * (uint32_t)i;
            if (!app_r32(GHOST_DATA + 4u * (uint32_t)i) || app_g(h)[1] != (uint8_t)s_course)
                continue;
            const uint32_t ms = app_g(h)[0x24] * 60000u + app_g(h)[0x25] * 1000u + (app_r16(h + 0x26) & 0xFFFu);
            if (wanted ? !memcmp(app_g(h), wanted, 0x28) && bit < 0 : ms < best)
                best = ms, bit = i + 1;
        }
        if (bit < 0)
            app_say("time attack: %s of course %u on the card: the race has none",
                    s_ghost == MTA_GHOST_FILE ? "the ghost asked for is not" : "no ghost", s_course);
        else
            app_say("time attack: the card's ghost %d of course %u, %u'%02u\"%03u (machine %u%s), raced against", bit - 1,
                    s_course, best / 60000u, best / 1000u % 60u, best % 1000u, app_g(GHOST_LIST + 0x28u * (uint32_t)(bit - 1))[0],
                    s_ghost == MTA_GHOST_FILE ? ", the file asked for" : "");
    } else if (s_ghost == MTA_GHOST_STAFF)
        bit = 0;
    if (bit > 0) {
        const uint8_t *g = app_g(GHOST_LIST + 0x28u * (uint32_t)(bit - 1));
        app_say("time attack: the ghost's header: machine %u, course %u, a parts machine %u (parts %u %u %u), %u samples",
                g[0], g[1], g[4], g[5], g[6], g[7], (unsigned)(g[0x18] << 8 | g[0x19]));
    }
    if (bit >= 0)
        ((fn_i)sim_fn_host(TEXT(0xF1ED0)))(bit);
    /* the staff ghost: the game's when bought (fn_1_F21B8); everything unlocked, its bought bit for fn_1_EC910 only */
    uint32_t bought_at = 0;
    uint8_t bought_was = 0;
    if (bit == 0 && !((fn_ri)sim_fn_host(TEXT(0xF21B8)))((int32_t)s_course)) {
        int16_t ab[2];
        ((void (*)(int16_t, int16_t *, int16_t *))sim_fn_host(TEXT(0x12EF80)))((int16_t)s_course, &ab[0], &ab[1]);
        const int16_t a = (int16_t)sim_ld16((uint8_t *)&ab[0]), b = (int16_t)sim_ld16((uint8_t *)&ab[1]);
        if (progress_follow() || a < 1 || b < 0)
            app_say("time attack: the staff ghost of course %u is not the player's (the game's progression): none", s_course);
        else {
            bought_at = GAME_BLOCK + 0x4938u + (uint32_t)((a - 1) * 6 + b);
            bought_was = app_g(bought_at)[0];
            app_g(bought_at)[0] = (uint8_t)(bought_was | 4u);
        }
    }
    ((fn_v)sim_fn_host(TEXT(0xEC910)))();
    if (bought_at)
        app_g(bought_at)[0] = bought_was;       /* (never in the save: everything unlocked is the program's, not the game's) */
    app_say("time attack: ghosts chosen: %u card ghost(s) to ARAM, the staff ghost %s", app_g(BSS(0x7C8D4))[0],
            app_g(BSS(0x7C84C))[0] != 0xFF ? "on" : "off");
}

/* sel.rel's set-up for Time Attack (fn_10_D2C, fn_10_4568), as app_direct.c's set_up for a race from the race block */
static void set_up(void)
{
    ((fn_v)sim_fn_host(TEXT(0x34E08)))();       /* the lineup and the machine preload */
    ((fn_u)sim_fn_host(TEXT(0x47F74)))(0x8B);   /* the picture groups sel's exit loads (fn_10_4568) */
    ((fn_u)sim_fn_host(TEXT(0x47F74)))(0xA1);
    ((fn_u)sim_fn_host(TEXT(0x3FCB0)))(0);      /* no rule flags (sel's Time Attack calls neither) */
    ((fn_u)sim_fn_host(TEXT(0x3FCD4)))(0);
    ((fn_u)sim_fn_host(TEXT(0x3EF8C)))(TYPE_TIME_ATTACK);
    /* (+7, the mode the race hands back to: the title's, as every native race passes it, app_direct.c set_up; sel passes
     * its own, 1, which is taken as the title's here too) */
    ((fn_setup)sim_fn_host(TEXT(0x3ED8C)))(0, 3, 1, s_course, MD_TITLE, 1, 0);
    app_solo_ports(1);                          /* port 0's entry (app_solo.c, as sel lays the four) */
}

static void race_log(const char *when)
{
    app_say("time attack: %s: race type %u (2 Time Attack, 6 a run the game's check took away), phase 0x%X, race clock %u, "
            "the check's count %u, rule word %08X", when, app_g(R + 5)[0], (unsigned)(uint16_t)w16(PHASE), app_r32(R + 0x1474),
            app_r32(R + 0x14A8), app_r32(R));
}

/* the course's records (.bss 0x25CD0's table: ten of 0x20, +0 the time, +0x1A machine, +0x1B pilot, +0x1C setting,
 * +0x1D.. parts: fn_1_31C3C); seat 0's machine: app_solo_machine_log */
static int s_machine_seen;
static void records_log(void)
{
    const uint32_t t = app_r32(BSS(0x25CD0));
    if (!t)
        return;
    for (uint32_t i = 0; i < 10; i++) {
        const uint32_t e = t + 0x20u * i, time = app_r32(e);
        if (time == 0 || time == 0xFFFFFFFFu || (time >> 20) > 99)
            continue;
        char name[40];
        for (uint32_t k = 0; k < 16; k++)
            snprintf(name + 2 * k, 3, "%02X", app_g(e + 8 + k)[0]);
        app_say("time attack: the course's record %u: %u'%02u\"%03u, machine %u, pilot %u, setting %u, parts %u %u %u, name %s",
                i + 1, time >> 20 & 0xFFu, time >> 12 & 0xFFu, time & 0xFFFu, app_g(e + 0x1A)[0], app_g(e + 0x1B)[0],
                app_g(e + 0x1C)[0], app_g(e + 0x1D)[0], app_g(e + 0x1E)[0], app_g(e + 0x1F)[0], name);
    }
}

/* app_solo.c's set-up, polled once a frame until it returns 1 (the mode machine held): the menu state, then with a
 * ghost the card's ghost list asked for (fn_1_EB330, the course select's Y) and waited for (fn_1_EB4BC: 1 while the
 * list is read and the call that takes it in, then 0; bounded), the ghost chosen, then sel's set-up */
static int ta_set_up(void)
{
    if (s_step == 0) {
        set_up_menu();
        /* the store's view for the game's card (app_card.h): the course's ghosts for Best or a file; none for the staff
         * ghost (the disc's) or none; its fastest kept for the auto-save after the run */
        (void)app_card_ghost_view((int)s_course, s_ghost == MTA_GHOST_FILE ? s_ghost_file : NULL);
        if (s_ghost == MTA_GHOST_STAFF || s_ghost == MTA_GHOST_OFF)
            app_card_ghost_view_end();
        if (s_ghost != MTA_GHOST_OFF) {
            ((fn_v)sim_fn_host(TEXT(0xEB330)))();
            s_loading = 0, s_step = 1;
            return 0;
        }
    } else {
        if (((fn_r)sim_fn_host(TEXT(0xEB4BC)))() != 0 && ++s_loading < LOAD_FIELDS)
            return 0;
        app_say("time attack: the card's ghost list %s after %u fields", s_loading < LOAD_FIELDS ? "is in" : "did not come",
                s_loading);
        ghost_choose();
        app_card_ghost_view_end();   /* (the list is in: from here the card shows no stored ghost, so a save has room) */
        s_step = 0;
    }
    set_up();
    s_type_seen = s_phase_seen = s_results_seen = s_ghost_seen = -1, s_paused_seen = 0, s_menu_seen = ~0u;
    s_machine_seen = 0;
    s_auto = AUTO_WAIT;
    return 1;
}

/* ---- the run's ghost saved by itself: the course's auto-saved best (app_card.h) ----
 * When the menu after a finished run opens (the results screen's state 10: the record and its save are done), the run is
 * still a Time Attack (race type 2), its ghost was recorded to the finish (.bss 0x7B18C, set by the ghost task's finish
 * fn_1_EEB44) and is not too long to save (.bss 0x7B190), and its time is faster than every ghost of the course in the
 * store (or the store has none), the game's own Save Ghost runs, as the menu's Save Ghost asks for it (fn_1_EB080(11)):
 * the compaction (state 11, fn_1_EF0A8) and the card menu's set-up (12, fn_1_EF488) are the game's; its card screens
 * (13, fn_1_EF4F8 over fn_1_BA144) are passed over: the card menu's state is laid as the menu leaves it when the player
 * saves to the new file of slot A on a card with no ghost file (the store's view shows the game none), and state 5 asked,
 * as fn_1_EF4F8 asks it on that choice. The header (5, fn_1_EF5E0), the write request fn_1_C0510 (6), its wait (7) and the
 * close (8) are the game's, back to the ghost task's state before. The write's card task (fn_1_AA6D8, made by fn_1_C062C
 * with no flags: its messages drawn and its last one waiting for A) is given the flags the game's own automatic save of
 * the records asks for (fn_1_C24A4: 0x2004, no message drawn, the last one ends by itself), so no card screen shows.
 * The game's menu takes no input while its ghost save runs (fn_1_EB248), so the after-race menu (Retry with the run's ghost, Save Ghost, Quit) is the game's afterwards,
 * as after a player's Save Ghost. The card puts the file in the Best folder and removes the course's earlier one there. */
#define GHOST_BLOCK BSS(0x7B180)         /* the ghost task's block: +8 on, +0xC the run recorded to its finish, +0x10 too long */
#define GHOST_PENDING SIM_DATA(0x3E530)  /* the ghost task's next state (fn_1_EB080; -1 none) */
#define CARD_MENU BSS(0x7ECB4)           /* the card menu's state (fn_1_BA144's) */
#define RUN_RECORD BSS(0x26314)          /* player 0's result record (fn_1_3F0D8): +0x1E0 min, +0x1E1 sec, +0x1E2 ms */
#define CARD_SLOT_A BSS(0x716C8)         /* the card driver's slot A (0xA0): +0x24 its task (fn_1_AA6D8), the task's +8 flags */
#define CARD_QUIET 0x2004u               /* the flags of the game's automatic save (fn_1_C24A4's request) */
static int s_auto_quiet;
static int ghost_saving(void)
{
    return (int32_t)app_r32(GHOST_PENDING) >= 0 || ((fn_r)sim_fn_host(TEXT(0xEB248)))() != 0;
}
/* the card menu as fn_1_BA144 leaves it on "save to the new file of slot A" with no ghost file on the card */
static void card_menu_new_file(void)
{
    const uint32_t c = CARD_MENU;
    app_g(c + 0x5)[0] |= 1;                       /* slot A's card mounted */
    app_g(c + 0x14)[0] = 1;                       /* the action: save (bit 0 of +4's 9, its rank 0) */
    app_w16(c + 0x16, 0), app_w16(c + 0x18, 0);   /* slot A, its row 0: the new file (no file before it) */
    app_w16(c + 0x1A, 0), app_w16(c + 0x1C, 0);   /* the slot and row chosen */
    app_g(c + 0x1E)[0] = 1, app_g(c + 0x20)[0] = 1;   /* slot A's card there, and seen there */
    app_g(c + 0x22)[0] = 6;                       /* the menu's step: the action */
    app_w16(c + 0x30, 1), app_w16(c + 0x32, 1);   /* each slot's rows: no file, the new file */
    app_w32(c + 0x34, 0);                         /* the action's rank */
    app_w32(c + 0x40, 0), app_w32(c + 0x44, 0);   /* each slot's card result */
}
static void auto_save(int results, int phase)
{
    const int32_t ghost = (int32_t)app_r32(GHOST_STATE);
    switch (s_auto) {
    case AUTO_WAIT: {
        if (results != 10 || phase < 0x2A)
            return;
        s_auto = AUTO_DONE;
        const uint32_t t = app_g(RUN_RECORD + 0x1E0)[0] * 60000u + app_g(RUN_RECORD + 0x1E1)[0] * 1000u +
                           app_r16(RUN_RECORD + 0x1E2);
        const uint32_t best = app_card_store_best((int)s_course);
        const char *why = NULL;
        if (app_g(R + 5)[0] != TYPE_TIME_ATTACK)
            why = "the run is no Time Attack's any more (race type 6)";
        else if (!app_r32(GHOST_BLOCK + 8) || !app_r32(GHOST_BLOCK + 0xC))
            why = "its ghost was not recorded to the finish";
        else if (app_r32(GHOST_BLOCK + 0x10))
            why = "its ghost is too long to save";
        else if (best && t >= best)
            why = "it is not faster than the course's fastest stored ghost";
        else if (ghost_saving())
            why = "the game's ghost task is saving already";
        if (why) {
            app_say("time attack: the run's ghost (%u'%02u\"%03u) is not saved by itself: %s (the store's fastest %u ms)",
                    t / 60000u, t / 1000u % 60u, t % 1000u, why, best);
            return;
        }
        app_card_ghost_auto((int)s_course);
        ((fn_i)sim_fn_host(TEXT(0xEB080)))(11);
        s_auto = AUTO_ASKED;
        app_say("time attack: the run's ghost (%u'%02u\"%03u) is the course's best (the store's fastest %u ms): the game's "
                "Save Ghost asked (the ghost task's state %d)", t / 60000u, t / 1000u % 60u, t % 1000u, best, ghost);
        return;
    }
    case AUTO_ASKED:
        if (ghost == 9) {   /* (the game's "cannot be saved": its own message, its own way out) */
            app_say("time attack: the game says the run's ghost cannot be saved");
            app_card_ghost_auto(-1);
            s_auto = AUTO_DONE;
        } else if (ghost == 13) {
            card_menu_new_file();
            app_w32(GHOST_STATE, 5);
            s_auto = AUTO_WRITING, s_auto_quiet = 0;
            app_say("time attack: frame %llu: the card's screens passed over: the run's ghost to a new file",
                    (unsigned long long)app_frame_number());
        }
        return;
    case AUTO_WRITING:
        if (!s_auto_quiet && ghost == 7) {   /* (the write request made, fn_1_EF768: its card task runs) */
            s_auto_quiet = 1;
            const uint32_t task = app_r32(CARD_SLOT_A + 0x24);
            if (task) {
                app_w32(task + 8, app_r32(task + 8) | CARD_QUIET);
                app_say("time attack: frame %llu: the card's write runs as the game's automatic save (flags %08X)",
                        (unsigned long long)app_frame_number(), app_r32(task + 8));
            } else
                app_say("time attack: the card's write has no task (its messages are the game's)");
        }
        if (ghost_saving())
            return;
        app_say("time attack: frame %llu: the run's ghost is saved by itself: %s (the ghost task's state %d again)",
                (unsigned long long)app_frame_number(), app_card_ghost_last(), ghost);
        app_card_ghost_auto(-1);
        s_auto = AUTO_DONE;
        return;
    }
}

/* the game's results screen and menus as they change (APP_TA_LOG) */
static void screens_log(void)
{
    const int results = app_g(RESULTS + 0xC)[0], ghost = (int32_t)app_r32(GHOST_STATE);
    const uint32_t menu = (uint32_t)app_r16(GAME_MENU + 0x46) << 16 ^ (app_r32(GAME_MENU + 0x4C) & 0xFFu) << 8 ^
                          (app_r32(GAME_MENU + 0x54) & 0xFFu);
    if (results != s_results_seen) {
        app_say("time attack: frame %llu: the results screen's state %d", (unsigned long long)app_frame_number(), results);
        s_results_seen = results;
        if (results == 10)
            records_log();   /* (the record and the save are done: state 8, to_menu) */
    }
    if (ghost != s_ghost_seen)
        app_say("time attack: frame %llu: the ghost task's state %d", (unsigned long long)app_frame_number(), ghost),
            s_ghost_seen = ghost;
    if (menu != s_menu_seen)
        app_say("time attack: frame %llu: the game's menu: item %d of %04X, chosen %d, open %d",
                (unsigned long long)app_frame_number(), (int32_t)app_r32(BSS(0x5104)), app_r16(GAME_MENU + 0x46),
                (int32_t)app_r32(GAME_MENU + 0x4C), (int32_t)app_r32(GAME_MENU + 0x54)),
            s_menu_seen = menu;
}

/* app_solo.c, once a frame while MD_GAME runs, and once at the end: the race type, the phase and the game's pause */
static void ta_racing(int end)
{
    if (end) {
        race_log("the end");
        records_log();
        return;
    }
    const int type = app_g(R + 5)[0], phase = (uint16_t)w16(PHASE);
    const int paused = ((fn_r)sim_fn_host(TEXT(0x3EFA8)))() != 0;
    if (type != s_type_seen)
        race_log(s_type_seen < 0 ? "the race type" : "the race type changed"), s_type_seen = type;
    if (phase != s_phase_seen)
        race_log("the phase"), s_phase_seen = phase;
    if (!s_machine_seen && phase >= 0x28 && sim_img_machine_n())
        s_machine_seen = 1, app_solo_machine_log("time attack");
    if (paused != s_paused_seen)
        race_log(paused ? "the game's pause" : "the game's pause is over"), s_paused_seen = paused;
    static int log = -1;
    if (log < 0)
        log = getenv("APP_TA_LOG") != NULL;
    if (log)
        screens_log();
    static int ai = -1;   /* APP_TA_AI_DRIVES=1 (tests only): the game's CPU driver on seat 0 (app_solo.h) */
    if (ai < 0)
        ai = getenv("APP_TA_AI_DRIVES") && *getenv("APP_TA_AI_DRIVES") == '1';
    if (ai)
        app_solo_cpu_drives(phase);
    if (phase < 0x2A && s_auto == AUTO_DONE)
        s_auto = AUTO_WAIT;   /* (a Retry: the next run) */
    auto_save(app_g(RESULTS + 0xC)[0], phase);
    if (log && app_frame_number() % 60 == 0 && sim_img_machine_n()) {
        const uint32_t m = sim_img_machine(0), p = app_r32(m + SIM_MACHINE_PROGRESS);
        app_say("time attack: frame %llu: phase 0x%X type %u clock %u count %u seat 0 speed %.1f laps %d flags %08X",
                (unsigned long long)app_frame_number(), (unsigned)phase, (unsigned)type, app_r32(R + 0x1474),
                app_r32(R + 0x14A8), sim_gf(m + 0x17C), p ? (int32_t)app_r32(p + SIM_PROGRESS_LAPS) : -1, app_r32(m));
    }
}
