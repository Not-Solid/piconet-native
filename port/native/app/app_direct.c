/* app_direct.c: a race from the race block instead of the menus: the image's direct.py (--params), in C, called
 * from the mode machine's entry fn_1_ECC each frame (app-sites.tsv).
 *
 * direct.py waits for the title's first frame and does there, on the main thread, what the select module does
 * between the mode screen and the race. Natively the title is a module (fze.title.rel) the native program does not
 * have, so the hook takes the title's request itself (.bss 0x968 == MD_TITLE before fn_1_ECC starts it) and puts
 * MD_GAME in its place with the same set-up:
 *   the menu state (.bss 0x8B3A0): entry 3 (Practice), 1 human, port 0's machine, the course, the opponents, laps,
 *       the CPU level;
 *   START YOUR ENGINE's set-up: fn_1_34E08 (the 30-seat lineup and the machine preload), the resource group 0x8B
 *       (fn_1_47F74, the null renderer's);
 *   the select module's race set-up for Practice: the race type (fn_1_3EF8C), rule flag 0x04000000 set and 0x20000
 *       cleared for laps (fn_1_3FCB0, fn_1_3FCD4), restore into rule flag 0x8000, the setup block
 *       (fn_1_3ED8C(0, laps, 1, course, 1, racers, 0)) and the four ports' entries (fn_1_3EC88(1, entries)).
 * The race block (facts RACE, the launch file's race) is the native program's to write (app_race_block).
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_flow.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_sceneload.h"
#include "app_rt.h"
#include "gfx.h"
#include "sim_demo.h"
#include "sim_facts.h"
#include "sim_image.h"
#include "app_alone.h"
#include "app_core.h"
#include "app_races.h"
#include "app_views.h"
#include "app_seam.h"
#include "app_modes.h"
#include "app_music.h"
#include "../net/net_lobby.h"
#include "../menu/menu_lobby.h"
#include "app_sound_acou.h"

#define BSS(x) (SIM_MAIN_REL + SIM_REL_BSS + (uint32_t)(x))
#define TEXT(x) (SIM_MAIN_REL + SIM_REL_TEXT + (uint32_t)(x))
#define MD_GAME 2
#define MD_TITLE 10
#define SIM_IMG_WINDOW_SAVE SIM_ARENA_WINDOW_SIZE   /* the core's data window, layout::WINDOW .. WINDOW_END (0x81800000..0x81860000) */

int app_direct_on;      /* app_main.c: a race block was given */
SIM_INST int app_direct_done;

/* ---- the demo race as GX's own attract demo (sim_demo.h; app_main.c's switches) ----
 *   app_demo_on      --demo
 *   app_demo_pool    the course of each demo race drawn as the title draws it (fn_8_BE4), from the demo's course
 *                    list (sim_demo_courses_now: Quick Play's, or --demo-courses game); 0: the race block's
 *                    (--demo-course N writes it and turns the draw off)
 *   app_demo_frames  the frames of a demo race before the course switch (the title's 11040); 0: one race, no end
 *   app_demo_seed    the draw's generator word, from the host clock at the start as main.rel's _prolog seeds the
 *                    executable's from OSGetTick (the native OSGetTick is the virtual clock); --demo-seed N for tests
 * The start (no course view, no countdown) is app_step.c's (app_demo_attract). */
/* (app_demo_on is each race's own, sim_inst.h: a race of the menu's is set up in a background race while the demo is
 * still the one shown, "A race of the menu's behind the demo" below) */
SIM_INST int app_demo_on;
int app_demo_pool = 1;

/* ---- The course intro skipped (owner 2026-11-19: "let's skip the course intro as well. Course intro gets in the way of
 * seamless course loading") ----
 * Each race's own word (SIM_INST), set where its race is entered (race_enter, view_enter, app_solo.c's visit): 1 and the
 * game's own skip of the course intro is taken as soon as the game would take player 1's A or START (app-sites.tsv,
 * fn_1_391F0: the intro's countdown put at 30, its closing fade started there), so the race comes to its countdown about
 * as soon as its course is in. A race of the menu's, a Solo mode's race (Time Attack, Grand Prix) and a replay of the
 * Replays page follow Options' Skip course intro (settings.json "skipCourseIntro", on by default: the deviation's switch);
 * a race of the lobby always skips it (owner 2026-11-17: "Skip it for all online races"; the core cuts it too,
 * core.cpp CutTheIntro). The demo has no course intro (its attract start); Classic (the main page's CLASSIC, its own
 * process: app_original_on, app_original.h on native/classic) keeps it whole whatever is set: never 1 there. The
 * intro is before the race's first step (the gate is its last frame), so the race,
 * its recording and every replay are the same with it skipped or whole. APP_COURSE_INTRO=show|skip overrides the
 * setting (tests). */
SIM_INST int app_intro_skipped;
extern int app_original_on;   /* app_original.c: this process is Classic */
int app_intro_skip(void) { return app_intro_skipped && !app_original_on; }
int app_intro_setting(void)
{
    static int forced = -2;
    if (forced == -2) {
        const char *e = getenv("APP_COURSE_INTRO");
        forced = !e ? -1 : !strcmp(e, "skip") ? 1 : !strcmp(e, "show") ? 0 : -1;
    }
    if (forced >= 0)
        return forced;
    app_settings st;
    if (!app_settings_on())
        return 1;   /* (no settings: the default, skipped) */
    app_settings_get(&st);
    return st.skip_course_intro != 0;
}

/* 1 (--demo-every-course): the draw keeps a course the native program cannot run yet (sim_demo_attract_course_ready) */
int app_demo_every_course;
/* the start as the title's demo starts its race: the set-up makes the machines (app-sites.tsv, fn_1_3522C) and the
 * rules installer (sim_demo_rules) skips the course view and the countdown; 0 (--demo-grid): the course intro and the
 * countdown on the grid, as a race of ours */
int app_demo_attract = 1;
/* fn_1_3522C's test, by an app-sites row: the machines and their tasks made at the set-up, as for MD_TITLE's race */
int app_demo_attract_setup(void) { return app_demo_on && app_demo_attract; }
/* fn_1_12999C's test, by an app-sites row: the place icons (1ST, 2ND, 3RD over the leaders' machines) left out of the
 * demo race, while its CPU drives and while the player drives (the owner, 2026-11-15); a race from the menu or the lobby
 * (app_demo_on 0) keeps them. Drawing only: the icons are CheckDisp's (a draw task), which writes nothing of the race */
int app_demo_place_icons_off(void) { return app_demo_on; }
/* fn_1_A1DCC's test, by an app-sites row: the demo race's set-up leaves the course's music out while the title's plays,
 * as MD_TITLE's race does, and while the player's picked track plays (sim_demo.h, the demo's music; the installer's
 * word is taken once, at the set-up) */
int app_demo_title_music(void)
{
    const int title = sim_demo_music_setup_own();
    return title && app_demo_on;
}
uint32_t app_demo_frames = SIM_DEMO_ATTRACT_FRAMES, app_demo_seed;
/* the player's course for the demo (the start menu's picker, app_menu.c app_demo_pick_course; settings.json
 * "demoCourse"), 0 Shuffle: the title's draw. Kept, every demo race is on it and the demo's frames switch nothing */
uint32_t app_demo_course_pick;
static uint32_t s_demo_races;
void app_step_demo_next(void);

static uint32_t race(uint32_t off) { return app_r32(SIM_IMG_RACE + off); }

/* The course the first demo race will have, before the game draws it (the same draw on a copy of the word): its
 * pipelines are named to Aurora at its start (app_main.c) */
uint32_t app_demo_first_course(void)
{
    if (!app_demo_pool)
        return race(SIM_IMG_RACE_COURSE);
    if (app_demo_course_pick)
        return app_demo_course_pick;
    uint32_t seed = app_demo_seed;
    uint32_t course = sim_demo_attract_draw(&seed);
    while (!app_demo_every_course && !sim_demo_attract_course_ready(course))
        course = sim_demo_attract_draw(&seed);
    return course;
}

typedef void (*fn_v)(void);
typedef void (*fn_u)(uint32_t);
typedef uint32_t (*fn_r)(void);
typedef void (*fn_setup)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
typedef void (*fn_ports)(uint32_t, void *);

static void set_up(void)
{
    const uint32_t menu = BSS(0x8B3A0);
    const uint32_t course = race(SIM_IMG_RACE_COURSE), machine = race(SIM_IMG_RACE_MACHINE0),
                   opponents = race(SIM_IMG_RACE_OPPONENTS), laps = race(SIM_IMG_RACE_LAPS),
                   type = race(SIM_IMG_RACE_TYPE), level = race(SIM_IMG_RACE_CPULEVEL),
                   restore = race(SIM_IMG_RACE_RESTORE);
    app_w16(menu + 0x0, 3);
    app_w16(menu + 0x4, 1);
    app_w16(menu + 0xE, (uint16_t)machine);
    app_w16(menu + 0x8C, (uint16_t)course);
    app_w16(menu + 0x90, (uint16_t)course);
    app_w16(menu + 0x12C, (uint16_t)opponents);
    app_w16(menu + 0x13A, (uint16_t)laps);
    app_w16(menu + 0x8, (uint16_t)level);
    ((fn_v)sim_fn_host(TEXT(0x34E08)))();
    ((fn_u)sim_fn_host(TEXT(0x47F74)))(0x8B);
    ((fn_u)sim_fn_host(TEXT(0x3EF8C)))(type);
    if (laps) {
        ((fn_u)sim_fn_host(TEXT(0x3FCB0)))(0x04000000u);
        ((fn_u)sim_fn_host(TEXT(0x3FCD4)))(0x20000u);
    }
    ((fn_u)sim_fn_host(TEXT(restore ? 0x3FCB0 : 0x3FCD4)))(0x8000u);
    /* +7, the mode the race hands back to (fn_1_36B10 at the race's end: the results left, a demo's frame rule). The
     * recomp's direct.py passes the select screen's (1), as the select module does for Practice; the recomp never
     * reaches it, since the core stops the process once the results are left (session.cpp LeaveTheResults). The native
     * program has no select module and stays: every race here hands back to the title (10), as the title's own demo
     * passes it (fn_8_EC4: fn_1_3ED8C(0, 3, 1, course, 10, 30, 0)), and the title request is where app_mode_hook sets up
     * the next race, the demo's or the menu's (M0.md, "Deviations"). The race's steps never read it (the traces in
     * M0.md, launch files before and after) */
    ((fn_setup)sim_fn_host(TEXT(0x3ED8C)))(0, laps, 1, course, MD_TITLE, opponents + 1, 0);
    /* the four ports' 12-byte entries: 0, machine, menu +0x14, the profile's +7 and +8, 0, "AV  ", ' ', menu +0x9F */
    const uint32_t profile = ((fn_r)sim_fn_host(TEXT(0x36AD0)))();
    uint8_t *e = app_g(SIM_ARENA_STACK + 0x1000); /* a block on the sim's stack area, below anything in use */
    for (uint32_t p = 0; p < 4; p++) {
        uint8_t *x = e + 12 * p;
        const uint32_t m = menu + 32 * p;
        x[0] = 0;
        x[5] = 0;
        x[1] = (uint8_t)app_r16(m + 0xE);
        x[2] = app_g(m + 0x14)[0];
        x[3] = app_g(profile + 0x81C0 * p + 7)[0];
        x[4] = app_g(profile + 0x81C0 * p + 8)[0];
        memcpy(x + 6, "AV  ", 4);
        x[10] = 0x20;
        x[11] = app_g(menu + p + 0x9F)[0];
    }
    ((fn_ports)sim_fn_host(TEXT(0x3EC88)))(1, e);
    /* the demo's rules installer, called by the set-up (fn_1_30054) as the title's fn_8_784 is (sim_demo.h) */
    if (app_demo_attract_setup())
        app_w32(BSS(0x25E74), SIM_DEMO_RULES_GUEST);
}

/* ---- the image's seat code (port/image/routines/standin.py), natively ----
 * The recomp's image installs three routines as the game's hooks each frame of a race (the C0 code mode_machine runs,
 * sites.py) and keeps their state in its slot 'FZSI'. Stage 2's C has the routines (sim_seat.c, sim_image.h); the
 * joined program, booted from the disc, has no image in the window: it writes the slot as the image's build leaves it
 * and installs the routines at the image's own addresses (every bundle's symbols.json: seat_routine 0x81800058,
 * rank_refs 0x81800910, race_over 0x81800A40), bound to their C. Without them the game ran its own hooks: seat 0 was
 * a plain human on the game's pad (at rest), so it never moved, whatever the input ring said. */
#define IMG_SEAT_ROUTINE 0x81800058u
#define IMG_RANK_REFS 0x81800910u
#define IMG_RACE_OVER 0x81800A40u

static void image_slot(void)
{
    const uint32_t s = SIM_IMG_SLOT;
    /* a launch file's race: the image is the bundle's own (boot::Prepare wrote it, 'FZMD' at its start), slot and all */
    if (app_r32(SIM_IMG_IMAGE) == 0x465A4D44u)
        goto bind;
    /* the slot as the image's build leaves it (the program's own image, app_core.h app_core_own_image: the stand-in seat
     * 0, enabled, side attack's |steer| 0.8, spin's 0.2, side attack's strength factor 0.4, uniform rules, 100.0, the int
     * -> double biases), then the demo's own words */
    {
        uint8_t own[0x10 + 72];
        app_core_own_image(own, sizeof own);
        memcpy(app_g(s), own + 0x10, 72);
    }
    if (getenv("APP_IMG_ENABLED"))
        app_w32(s + 8, (uint32_t)atoi(getenv("APP_IMG_ENABLED")));   /* enabled */
    if (getenv("APP_IMG_UNIFORM"))   /* uniform: every seat on the human rules (as every current race; f2's) */
        app_w32(s + 36, (uint32_t)atoi(getenv("APP_IMG_UNIFORM")));
    app_w32(s + 40, 1u << 0);             /* the player seats: seat 0 */
    /* the local pad's input delay outside a session (standin.py's capture: port 0's record to frame f + delay): 0, as
     * every native race (app_core.cpp NO_ADDED_DELAY: no Input delay, rollback covers it); a session's is the bundle's */
    app_w32(s + 44, 0);
bind:
    sim_image_bind("seat_routine", IMG_SEAT_ROUTINE);
    sim_image_bind("rank_refs", IMG_RANK_REFS);
    sim_image_bind("race_over", IMG_RACE_OVER);
    sim_image_bind("demo_rule", SIM_DEMO_RULE_GUEST);   /* the demo's frame rule and rules installer (sim_demo.h), */
    sim_image_bind("demo_rules", SIM_DEMO_RULES_GUEST); /* not image routines */
    sim_image_bind("ghost_disp", SIM_GHOST_DISP_GUEST); /* a Ghost race's draw task (sim_rules_ghost.c) */
}

/* mode_machine's mm_seats, each frame with the image's mode word set: the hooks where the game has its own */
static void image_install(void)
{
    if (app_r32(BSS(0x6D850)) == TEXT(0x331EC))
        app_w32(BSS(0x6D850), IMG_SEAT_ROUTINE);
    if (app_r32(BSS(0x6D970)) == TEXT(0x32A40))
        app_w32(BSS(0x6D970), IMG_RANK_REFS);
    if (app_r32(BSS(0x3CFC)) == TEXT(0x33890))
        app_w32(BSS(0x3CFC), IMG_RACE_OVER);
}

int app_seat_routines_on(void) { return app_r32(BSS(0x6D850)) == IMG_SEAT_ROUTINE; }

/* mode_machine's mm_shuffle (sites.py), each frame with the mode word set: up to the race (main.rel's mode, .bss
 * 0x960, not MD_GAME) the executable's generator 0x801A63C0 holds the race block's SHUFFLE, so the set-up's draws
 * are the race's and not the boot's history (setup.py) */
static void image_shuffle(void)
{
    if ((int16_t)app_r16(BSS(0x960)) != MD_GAME)
        app_w32(0x801A63C0u, race(SIM_IMG_RACE_SHUFFLE));
}

/* sites.py's "seats" insert at fn_1_3181C's first instruction (seats.py --params): with the mode word set, the race
 * block's 30 machines (RACE_MACHINES, a byte a seat) over the game's list at .bss 0x2625C before the seats' entries
 * are built from it. The game's list is the humans' picks and the CPUs shuffled; the race's are the match file's. */
void app_seats_list(void)
{
    if (!app_direct_on || app_r32(SIM_IMG_MODE) == 0)
        return;
    memcpy(app_g(BSS(0x2625C)), app_g(SIM_IMG_RACE + SIM_IMG_RACE_MACHINES), 30);
    /* ... and each seat's stock colour (the match's "stockColor", app_core_seat_stock) as the game's own colour bit,
     * a byte a seat at .bss 0x523C, as the machine select gives it: a human's (the seats below the race's humans,
     * .bss 0x3C30 +8: fn_1_3EB78) 1 << N, the main model's set; a CPU's (fn_1_3EA90) 0x10 << N, the opponents' set.
     * fn_1_3181C copies it into the seat's entry (with several humans it moves theirs to the 0x10 group itself),
     * fn_1_818BC loads the colour's machine texture of that set with it and keeps the colour in the car (+0x3B8), and
     * the pilot's files follow from there as on the console: the model's <pilot>_100_cvN.tpl (fn_1_A744C), the race's
     * face boxes' <pilot>_face_cvN.tpl (fn_1_D123C), a mod's files of those names among them. The group is the
     * seat's set's, never the byte found there (it was 00 for the human seat 0): a bit of the other group copies the
     * other set's file over the model's texture, scrambled (menu_garage.c's swap note). Before, the bit stayed colour
     * 0 and only the machine's texture was swapped after the load (the core's paint, which now finds the colour's
     * file loaded already), so every pilot kept its base face (a player's report on 0.7.34). Drawing only: no step
     * reads the bit or the car's colour (the exact gate; races with colours compared, face-1 NOTES.md). */
    const uint32_t humans = *app_g(BSS(0x3C30 + 8));
    char said[512];
    int n = 0;
    for (int seat = 0; seat < 30; seat++) {
        const int k = app_core_seat_stock(seat);
        if (k <= 0)
            continue;
        uint8_t *bit = app_g(BSS(0x523C) + (uint32_t)seat);
        const uint8_t was = *bit;
        *bit = (uint8_t)((uint32_t)seat < humans ? 1u << k : 0x10u << k);
        if (n < (int)sizeof said - 24)
            n += snprintf(said + n, sizeof said - (size_t)n, "%s%d: %02X to %02X", n ? ", " : "", seat, was, *bit);
    }
    if (n)
        app_say("seats: the stock colours as the game's own colour bits (.bss 0x523C; %u human%s): %s", humans,
                humans == 1 ? "" : "s", said);
}

/* ---- a race from the menu (M0.md): Solo -> RACE asks for it (app_menu.c); the demo hands back, and at the title
 * request the core is entered again with the race's launch text, the race set up as a launch file's is. The race hands
 * back to the title too (+7 above): there the core goes back to the start's own settings, the demo's window is put
 * back as main() left it (app_direct_demo_saved) and the next demo race is set up ---- */
/* THE KIND (render1-vk142, app_core.h app_race_kind; one value, these two its only holders here): s_asked the race of ours
 * asked, from its ask (behind the demo, or in its place the old way) to its cut; s_shown the race of ours shown, from its
 * cut to its end (APP_KIND_NONE: the menu's own race, the demo). A Solo mode's (APP_KIND_SOLO_MODE, app_solo.c: Grand
 * Prix) is asked behind the shown race (the demo for its first, the cup's race before it for each next:
 * app_direct_solo_behind below), a plain game: the core is never entered for it */
static app_race_kind s_asked, s_shown;
static int asked_menu(void) { return s_asked == APP_KIND_PRACTICE || s_asked == APP_KIND_SOLO; }   /* Practice, RACE */
int app_solo_enter(void);          /* app_solo.c: the race behind, at its title request: its visit begins there */
int app_solo_cut_ok(void);         /* ... the shown race's word: the race behind may be cut to now */
const char *app_solo_cut(void);    /* ... the cut, the old race still the running one: its name ("the Grand Prix race") */
int app_solo_refused(void);        /* ... its set-up was refused: 1 the shown race goes on as a Solo mode's (a cup in place) */
/* A race of the menu's behind the demo (app_races.h app_races_want_race): the race asked is set up and loaded in a
 * background race while the demo races on, shown. 1 asked (the background race boots, or waits at its title request), 2
 * its core is entered and it loads, -1 its set-up was refused; 0 none, or the old way (no second race possible: the demo
 * hands back and the race is set up in its place, next_race). At its title request the background race itself enters
 * the core (race_enter: the race from a fresh boot's own state, no state to put back), the shown demo asks for the cut
 * each frame (race_behind_frame), and at the cut the menu's race is the shown one (app_direct_race_cut). */
static int s_behind;
static app_core_race s_race;
static char s_race_seat[512], s_race_id[64];
static uint8_t *s_demo_window;    /* the window as main() left it for the demo, before the boot */
const uint8_t *app_direct_demo_window(void) { return s_demo_window; }   /* a background race's boot (app_races.c) */
const char *app_race_bundle;      /* --bundle DIR */
void app_step_demo_set(int on);
void app_menu_race_shown(int racing);
void app_menu_race_fresh(void);

void app_direct_demo_saved(void)
{
    s_demo_window = malloc(SIM_IMG_WINDOW_SAVE);
    if (!s_demo_window)
        app_fail("no memory for the demo's window");
    memcpy(s_demo_window, app_g(SIM_ARENA_WINDOW), SIM_IMG_WINDOW_SAVE);
}

/* THE one place a real race starts (app_alone.h; the owner, 2026-11-17: when a real race has started, everything else
 * running in the background is cleaned up, as a rule): the race asked is the shown race from here, by the cut to it
 * (it loaded behind the demo: app_direct_race_cut) or in the demo's place (the old way: next_race). The menu goes off
 * and everything else ends: nothing is ended page by page */
static void race_shown(app_race_kind kind, const char *what)
{
    s_shown = kind;
    app_menu_race_shown(1);
    app_seam_new_race();
    app_alone_begin(what);
}
/* ... and the one place it is over: the demo is the shown race again from this frame's end (the way back's cut) or
 * is set up in the race's place */
static void race_over(void)
{
    s_shown = APP_KIND_NONE;
    app_core_race_end();
    app_alone_end();
}
/* ... or, for a watched race START sets aside (way_back_cut, APP_WB_ASIDE), it is over AS SHOWN only: the core's race goes
 * on as a view's (app_core_watch_aside), the lobby holds it as its picture again, the live lobby view has it */
static void watch_aside(void)
{
    s_shown = APP_KIND_NONE;
    app_core_watch_aside();
    app_alone_end();
    app_lobby_picture_back();
    app_views_watch_back(app_lobby_picture_lobby());
}

/* THE GAME's OWN HAND-BACK, the one named exception to the world change (render1-vk147; world-changes.md 18): the shown
 * race hands back to the title by the game's own way (sim_demo_end: its frame rule R+0xA8 returns 2), and the next race
 * is set up in its place there (next_race, through enter(kind)), when no second race can be had (APP_SEAMLESS=0, no
 * memory for another arena, the course intro shown or nothing drawn where a world change would need them), or for the
 * game's own screens set up in the title's place (its controller options, a Solo mode asked the plain way). Every such
 * hand-back comes through here and says so, with its reason: nothing else calls sim_demo_end */
void app_direct_hand_back(const char *why)
{
    app_flow_hand_back();
    app_say("the game's own hand-back (the one exception to the world change: sim_demo_end): %s", why);
    sim_demo_end();
}

/* a race was asked (its s_*_asked set): behind the demo when a second race is possible (1), else the old way: no
 * background race, and the demo's race hands back now, as at its course switch (0) */
static int race_asked(void)
{
    app_alone_asked();   /* (the Garage's job, if one is out, is held from here: app_alone.h) */
    if (app_races_want_race()) {
        s_behind = 1;
        return 1;
    }
    app_races_drop();   /* (no background race beside a race set up in the shown one's place: app_races.h) */
    if (!sim_demo_ending())
        app_direct_hand_back("no second race can be had for the race asked: it is set up in the demo's place");
    return 0;
}

/* ---- A race prepared before START (the RACE page's race, app_menu.c): asked with `wait`, it is set up and loaded
 * behind the demo as any race of the menu's and waits at its first picture, warmed; its cut is not asked until START
 * (app_race_go), which then comes at that frame's end. s_wait: 1 it stands (booting, loading or waiting), 2 it is being
 * let go. Let go (app_race_unprepare: a row changed, the page left, the lobby's race came): a race not yet set up is
 * freed at once; one set up ends its core itself, in its own arena, at its next field's end (app_races_race_drop,
 * app_direct_race_left: the core's end reads the race's memory, as every race's end does at its title request), and is
 * freed the frame after (app_direct_race_gone). Nothing of it stays: a recording of the steps it ran behind the demo
 * is removed (app_core_race_drop), its emblem table and map are cleared, the core is the start's own again. Not when no second
 * race is possible. ---- */
static int s_wait;
static app_mode_race s_race_mode;   /* Practice's mode for the race asked (app_modes.h), its match start */
/* (stats_json: the race's stat pack as a match start carries one, its text kept for the program's life by its list,
 * app_balance.h: a mode's own, else the main page's Stats', as app_menu.c says; NULL the disc's own stats) */
static int race_ask(uint32_t course, const char *seat_json, const uint32_t cpu_machine[29], uint32_t laps, uint32_t cpu_level,
                    uint32_t seed, const struct app_mode_race *mode, const char *stats_json, int wait)
{
    /* (s_behind: another race of the menu's, a replay or the lobby's, is still behind the demo) */
    if (!app_demo_on || !app_race_bundle || asked_menu() || (s_shown != APP_KIND_NONE) || !s_demo_window || s_behind || app_views_busy())
        return -1;
    memset(&s_race, 0, sizeof s_race);
    snprintf(s_race_seat, sizeof s_race_seat, "%s", seat_json);
    /* (a mode's practice is named so; the race with none keeps the RACE page's name, its launch text unchanged) */
    snprintf(s_race_id, sizeof s_race_id, "%s-%08x", mode && mode->mode_json[0] ? "practice" : "solo", seed);
    s_race.course = course, s_race.laps = laps, s_race.seat = s_race_seat, s_race.name = APP_RACER_NAME_DEFAULT;
    /* the player's name (settings.json racer.name, Options' NAME), as the launcher's practice names the seat */
    static app_settings st;
    if (app_settings_on()) {
        app_settings_get(&st);
        s_race.name = st.name;
    }
    s_race.cpus = 29, s_race.cpu_level = cpu_level;
    if (mode) {   /* Practice: the mode's CPUs and the rules it states (app_modes_race) */
        s_race_mode = *mode;
        s_race.cpus = mode->cpus > 29 ? 29 : mode->cpus;
        s_race.mode_json = s_race_mode.mode_json;
        s_race.boost_start = mode->boost_start, s_race.mine_regen_ms = mode->mine_regen_ms;
        s_race.finish_limit_s = mode->finish_limit_s;
        s_race.setting_ranged = mode->mode_json[0] != 0;
        s_race.setting_low = mode->setting_low, s_race.setting_high = mode->setting_high;
    }
    s_race.stats_json = stats_json;   /* (the list's own text: it stays) */
    memcpy(s_race.cpu_machine, cpu_machine, sizeof s_race.cpu_machine);
    /* the seeds as a lobby's: drawn for the race (the shuffle's and the CPUs' generator words) */
    s_race.shuffle_seed = seed * 0x676A4B6Bu + 0x33CBu;
    s_race.cpu_seed = s_race.shuffle_seed * 0x676A4B6Bu + 0x33CBu;
    s_race.match_id = s_race_id;
    s_race.bundle = app_race_bundle;
    s_asked = mode && mode->mode_json[0] ? APP_KIND_PRACTICE : APP_KIND_SOLO;
    if (wait) {
        if (!app_races_want_race()) {   /* (no second race now: START asks the race the usual way) */
            s_asked = APP_KIND_NONE;
            return -1;
        }
        s_behind = 1, s_wait = 1;
        app_say("a race from the menu is prepared before its START: course %u, %u laps, %u CPUs at level %u, seat 0 %s%s%s; "
                "it loads behind the demo and waits", course, laps, s_race.cpus, cpu_level, seat_json,
                mode && mode->mode_json[0] ? "; Practice's mode " : "", mode && mode->mode_json[0] ? mode->name : "");
        return 0;
    }
    app_seam_ask(mode && mode->mode_json[0] ? "Practice race" : "Solo race");   /* (the start's line: app_seam.h) */
    const int behind = race_asked();
    app_say("a race from the menu is asked for: course %u, %u laps, %u CPUs at level %u, seat 0 %s%s%s; %s", course,
            laps, s_race.cpus, cpu_level, seat_json, mode && mode->mode_json[0] ? "; Practice's mode " : "",
            mode && mode->mode_json[0] ? mode->name : "", behind ? "it loads behind the demo" : "the demo hands back");
    return 0;
}

int app_race_ask(uint32_t course, const char *seat_json, const uint32_t cpu_machine[29], uint32_t laps, uint32_t cpu_level,
                 uint32_t seed, const struct app_mode_race *mode, const char *stats_json)
{
    return race_ask(course, seat_json, cpu_machine, laps, cpu_level, seed, mode, stats_json, 0);
}
int app_race_prepare(uint32_t course, const char *seat_json, const uint32_t cpu_machine[29], uint32_t laps, uint32_t cpu_level,
                     uint32_t seed, const struct app_mode_race *mode, const char *stats_json)
{
    return race_ask(course, seat_json, cpu_machine, laps, cpu_level, seed, mode, stats_json, 1);
}

/* ---- the demo's stat pack (owner 2026-11-17: the main page's Stats is every offline race's, the demo you can drive
 * too). The demo race is no match's: the core lays the pack as a plain game's
 * (app_core_plain_pack, fzgx/core.h LayPlainPack) over this instance's car data, put back to the disc's first
 * (app_fresh_put_cars), so the race is the disc's stats and the setting's pack over them whatever raced here before.
 * At each such race's set-up (the title request, any instance), and in the shown demo's frames when the setting
 * changed since this instance's lay (a plain game has no rollback: the racers' blocks are filled from the table every
 * step, so the change acts from the next step). Each instance remembers its own lay. ---- */
const char *app_stats_json(void);   /* app_menu.c: the setting's pack, NULL the disc's */
static SIM_INST const char *s_pack_laid;
static SIM_INST int s_pack_was_laid;
void app_demo_pack(int at_set_up)   /* (at a set-up: always, a race of the menu's may have raced in this arena since) */
{
    const char *want = app_stats_json();
    if (!at_set_up && s_pack_was_laid && s_pack_laid == want)
        return;
    app_fresh_put_cars();
    app_core_plain_pack(want);   /* (refused: the log says why, and the disc's stats stand; not asked again for this pack) */
    s_pack_was_laid = 1, s_pack_laid = want;
}
/* 0 none, 1 a race prepared before START stands, 2 it is being let go (no race can be asked until it is gone) */
int app_race_prepared(void) { return asked_menu() ? s_wait : 0; }
/* START: the race prepared is the one asked (0; -1 none stands) */
int app_race_go(void)
{
    if (!asked_menu() || s_wait != 1 || s_behind <= 0)
        return -1;
    s_wait = 0;
    app_alone_asked();
    app_seam_ask(s_race.mode_json && s_race.mode_json[0] ? "Practice race" : "Solo race");
    app_say("a race from the menu is asked for: the race prepared before its START (%s)",
            app_races_race_state() == 2 ? "it waits at its first picture" : "still loading behind the demo");
    return 0;
}
void app_step_demo_switch_again(void);   /* app_step.c */
/* (app_alone.h, native/raceclean, landing beside this: a race asked to race that is let go is no real race any more.
 * Weak until both are in native/dev, whichever lands first; then a plain call) */
__attribute__((weak)) void app_alone_end(void);
static void race_unprepared(const char *how)
{
    if ((s_asked == APP_KIND_SOLO_MODE)) {   /* (a Solo mode's next race, its visit over: app_direct_solo_drop; nothing of the demo's) */
        s_behind = 0, s_asked = APP_KIND_NONE, s_wait = 0;
        app_say("the Solo mode's next race is let go (%s)", how);
        return;
    }
    app_world_change_drop();   /* (a world change under way: let go with the race) */
    const int replay = (s_asked == APP_KIND_REPLAY);   /* (a replay let go before its cut: app_replay_cancel) */
    const int online = app_kind_lobby(s_asked);   /* (a race of the lobby the lobby let go before its cut: race_behind_frame) */
    s_behind = 0, s_asked = APP_KIND_NONE, s_wait = 0;
    app_races_demo_back();
    app_step_demo_switch_again();
    if ((replay || online) && app_alone_end)   /* (its PLAY was an ask to race: the Garage's job held for it goes on) */
        app_alone_end();
    app_say("the %s is let go (%s): the demo goes on", replay ? "replay from the menu, asked back before its cut," : online ? "race of the lobby"
            : "race prepared before its START", how);
}
void app_race_unprepare(void)
{
    if (!asked_menu() || s_wait != 1 || s_behind <= 0 || app_race_background)
        return;
    if (app_races_race_drop())
        race_unprepared("it was not set up yet");
    else
        s_wait = 2;
}
/* app_races.c, the prepared race's own call at its next field's end once it is let go: the core's race ends here, in
 * its own arena */
void app_direct_race_left(void)
{
    if (!(s_asked == APP_KIND_SOLO_MODE))   /* (a Solo mode's race is a plain game: no core's race to end) */
        app_core_race_drop();
}
/* app_races.c, the shown race's frame after: it is freed */
void app_direct_race_gone(void) { race_unprepared("its core ended in its own arena, its memory freed"); }

/* ---- a race of the lobby (netrace, NETRACE.md): the coordinator's match start (net_lobby.h) is taken as the menu's
 * race is, M0's handover: the demo hands back, and at the title request the core is entered again with the launch
 * text the launcher writes for the match (app_core_online_begin); the race hands back to the title as the menu's
 * does, and there the core goes back to the start's own settings (app_core_race_end: RaceOver to the lobby) ---- */
int app_step_demo_running(void);
int app_demo_course_next = -1;   /* the demo's next course, asked (app_menu.c: the lobby's), or -1: drawn as before */

static uint64_t s_online_t0;      /* the frame its match start was taken (the log's: the way out's start) */
extern uint64_t app_frame_number(void);
/* once a frame (app_mode_hook): a match start waiting, the demo's race running, no race asked or racing */
static void online_ask(void)
{
    /* (a race prepared before START gives way to the lobby's: let go first, taken once it is gone) */
    if (s_wait == 1 && !(s_shown != APP_KIND_NONE) && app_demo_on && app_lobby_race_match() && app_step_demo_running())
        app_race_unprepare();
    if (app_kind_lobby(s_asked) || asked_menu() || (s_shown != APP_KIND_NONE) || s_behind || !app_demo_on || !s_demo_window || !app_lobby_race_match() ||
        !app_step_demo_running() || app_views_busy())
        return;
    if (!app_race_bundle) {
        app_say("a race of the lobby: the program has no --bundle to race with: not raced");
        app_lobby_race_taken(0);
        return;
    }
    s_asked = app_lobby_race_spectate() ? APP_KIND_LOBBY_WATCH : APP_KIND_LOBBY;   /* (read now: the match start is taken at its entry) */
    s_online_t0 = app_frame_number();
    app_seam_ask("online race");
    app_say("a race of the lobby is asked for (match %s%s, frame %llu): %s", app_lobby_race_id(), (s_asked == APP_KIND_LOBBY_WATCH) ? ", to watch" : "",
            (unsigned long long)s_online_t0, race_asked() ? "it loads behind the demo" : "the demo hands back");
}

/* ---- SPECTATE over the lobby's picture: ONE JOIN of a race the player does not drive (render1-vk150; race-shown.md
 * "Session 3") ----
 * The lobby's race runs already in the program's live lobby view (the strip's picture, kept unseen on the column: its
 * member's spectator seat held for it, net_lobby.h app_lobby_picture_held). SPECTATE takes THAT race as it runs
 * (app_views_watch_take -> app_races_view_take): it is the race behind the demo from here, entered long ago (s_behind 2),
 * caught up, and its start is the LOBBY_WATCH row's (THE ONE START): the world change begins at once (it said ready long
 * ago), the race runs on unseen in real time until the change may cut, the cut at its next whole frame. Nothing joins
 * the relay again, nothing catches up again. No view to take: the held start goes to the game, whose one launch is
 * online_ask's (app_lobby_picture_taken(0)) ---- */
static void watch_take(void)
{
    if (!app_lobby_picture_spectate() || app_kind_lobby(s_asked) || asked_menu() || (s_shown != APP_KIND_NONE) || s_behind ||
        !app_demo_on || !s_demo_window || app_race_background)
        return;
    const int r = app_views_watch_take();
    if (r == 0)
        return;   /* (its view still catches up: asked again next frame) */
    if (r < 0) {
        app_lobby_picture_taken(0);
        return;
    }
    app_core_watch_take();
    s_asked = APP_KIND_LOBBY_WATCH;
    s_behind = 2, s_wait = 0;
    s_online_t0 = app_frame_number();
    app_seam_ask("online race");
    app_lobby_picture_taken(1);
    app_say("a race of the lobby is asked for (to watch, frame %llu): SPECTATE takes the race the lobby's picture runs, as it "
            "runs (no new join, no catch-up)", (unsigned long long)s_online_t0);
}
/* ... and START off it (render1-vk152; race-shown.md "Session 4"): the way back as every way back is (the world change to
 * the menu's race, its camera landing by the camera's rule), and the watched race goes on as the lobby's picture again
 * (view 1, app_races_want_back_keep: no end, no new join, no catch-up), drawn in the strip's rectangle when the player
 * drives, run on unseen on the column; SPECTATE takes it again. Not possible (the race not on a thread of its own): the
 * watch ends as a race over, said as THE ONE JOIN CHECK's failure (the strip's next ask launches the race again) */
enum { APP_WB_ASIDE = APP_WB_LEAVE + 1 };
static int s_wb;   /* ("The way back as a world change" below) */
static void aside_frame(void)
{
    if (!app_lobby_watch_aside() || s_shown != APP_KIND_LOBBY_WATCH || s_wb || s_behind || app_race_background)
        return;
    if (!app_direct_way_back_ask(APP_WB_ASIDE)) {
        app_say("THE ONE JOIN CHECK FAILURE: START off the watch could not keep its race as the lobby's picture: the watch "
                "ends (frame %llu)", (unsigned long long)app_frame_number());
        app_lobby_watch_aside_refused();
    }
}

/* ---- a replay of the Replays page (menu/README.md "Replays"): asked as the menu's race is, the demo hands back, and
 * at the title request the core is entered again with the launch text the launcher writes for a playback
 * (app_core_replay_begin); the replay hands back to the title as a race from the menu does ---- */
static char s_replay_path[1040];
/* 0 asked; else why not: -1 no race files (no --bundle), -2 another race asked or on, -3 the demo behind the menu not
 * ready to hand back yet, -4 no path or one too long (app_replays.c says each to the player) */
int app_replay_ask(const char *path)
{
    if (!app_race_bundle)
        return -1;
    if (asked_menu() || app_kind_lobby(s_asked) || (s_asked == APP_KIND_REPLAY) || (s_asked == APP_KIND_SOLO_MODE) || (s_shown != APP_KIND_NONE))
        return -2;
    if (!app_demo_on || !s_demo_window || app_views_busy())
        return -3;
    if (!path || !path[0] || strlen(path) >= sizeof s_replay_path)
        return -4;
    snprintf(s_replay_path, sizeof s_replay_path, "%s", path);
    s_asked = APP_KIND_REPLAY;
    app_seam_ask("replay");
    app_say("a replay from the menu is asked for: %s; %s", path, race_asked() ? "it loads behind the demo" : "the demo hands back");
    return 0;
}
/* Back on the Replays page while the replay readies itself behind the demo (app_replays.c MR_CANCEL): it is let go as a
 * race prepared before its START is (above): one not yet set up is freed at once; one set up ends its core itself, in its
 * own arena, at its next field's end (s_wait 2: no cut is asked meanwhile, no other race taken), and is freed the frame
 * after (app_direct_race_gone). The demo was never off the screen. 0 let go; -1 none behind the demo to let go */
int app_replay_cancel(void)
{
    if (!(s_asked == APP_KIND_REPLAY) || s_behind <= 0 || s_wait || app_race_background)
        return -1;
    if (app_races_race_drop())
        race_unprepared("it was not set up yet");
    else
        s_wait = 2;
    return 0;
}

int app_solo_active(void);   /* app_solo.c: a Solo mode of the game's own (Time Attack, Grand Prix) asked or racing */
int app_menu_racing(void) { return (s_shown != APP_KIND_NONE) || asked_menu() || app_kind_lobby(s_asked) || (s_asked == APP_KIND_REPLAY) || app_solo_active(); }
/* a Solo mode of the game's set up (app_solo.c): it hands back to the title as a race from the menu does (next_race) */
void app_direct_menu_race(void) { s_shown = APP_KIND_SOLO_MODE; }
/* the kind of the race shown (APP_KIND_NONE: the menu's own race): app_flow.c's world */
app_race_kind app_direct_shown(void) { return s_shown; }

/* Whose the player's pad is: the pad's owner's to decide (app_padowner.c, render1-vk139). This file's fact for it: the
 * race hands back, so nothing of the pad is the game's (a race from the menu's fade to the title, the retry past the
 * reach's old race at rest under its way out, a race over or a replay under the way back as a world change) */
int app_direct_retry_far(void);   /* ("The retry past the reach as one load" below: the old race at rest under its way out) */
static int way_back_no_pad(void);   /* ("The way back as a world change": a race over or a replay's takes no pad) */
int app_direct_race_leaving(void) { return ((s_shown != APP_KIND_NONE) && sim_demo_ending()) || app_direct_retry_far() || way_back_no_pad(); }

/* ---- THE ONE ENTRY (render1-vk142, one-way-inventory.md 1; agent_docs/render1/race-shown.md) ----
 * Every race of ours is entered here, at its title request, whatever its kind: a race of the menu's behind the demo (the
 * background race's own call, app_mode_hook, once app_races_hold_title let it go on: its words laid before its set-up as
 * a fresh boot's frames lay them, app_core_race_entered: the stat pack over the car data, the seats' rows; this boot has
 * raced nothing: its state is a fresh boot's own, kept just before, app_fresh_take_game, for the demo that follows the
 * race in this arena), a view's (README-views.md: its live lobby race or its replay, beside the shown game), or a race set
 * up in the demo's place when no second race can be had (next_race). The core through its one entry (app_core_begin; a
 * Solo mode's a plain game, its visit's set-up here: app_solo.c); the lobby told whether its race was taken; the demo's
 * words of this race its own (SIM_INST: the shown demo keeps its 1); the course intro skipped for a race through a relay
 * and a view's (nobody sees its intro), else as Options say. 1 entered; 0 refused (the core as it was) */
int app_solo_enter(void);
void app_races_view_entered(void);
static int intro_of(app_race_kind k);   /* ("THE ONE START" below: the course intro by the kind's row) */
static int enter(app_race_kind kind)
{
    int ok;
    if (kind == APP_KIND_SOLO_MODE)
        ok = app_solo_enter();
    else {
        /* (a view's race: where it is drawn is the race's fact, not its kind: its watched race's start, or its replay) */
        const int v = app_races_bg_view() - 1;
        const char *relay = NULL;
        const app_core_ask a = {
            .kind = kind,
            .race = &s_race,
            .text = kind == APP_KIND_REPLAY ? s_replay_path : v >= 0 && kind == APP_KIND_LOBBY_WATCH ? app_views_watch(v, &relay)
                    : kind == APP_KIND_VIEW_REPLAY ? app_views_replay(v) : NULL,
            .relay_host = relay,
            .bundle = app_race_bundle,
        };
        ok = app_race_bundle && app_core_begin(&a) == 0;
        if (!ok)
            app_say("%s was not taken%s", app_kind_name(kind), app_race_bundle ? "" : " (the program has no --bundle)");
    }
    const int view = app_races_bg_view() != 0;
    if (app_kind_lobby(kind) && !view)
        app_lobby_race_taken(ok);
    if (!ok)
        return 0;
    if (view)
        app_races_view_entered();
    if (kind != APP_KIND_SOLO_MODE)
        app_core_race_entered();
    sim_demo_begin();
    app_demo_on = 0;
    app_intro_skipped = intro_of(kind);
    app_say("the course intro: %s", app_intro_skipped ? (app_kind_online(kind) || view ? "skipped (a race through a relay, or a view's)"
                                                         : "skipped (Options' Skip course intro)")
                                                      : "whole (Options' Skip course intro off)");
    app_step_demo_set(0);
    return 1;
}
/* a race of the menu's behind the demo (s_behind above), at its title request: refused, it waits to be dropped */
static int race_enter(void)
{
    if (!enter(s_asked)) {
        s_behind = -1;
        return 0;
    }
    s_behind = 2;
    return 1;
}
/* a view's, at its title request (app_races.h "Views"): its live lobby race (app_views_watch), else its replay */
static int view_enter(void)
{
    const char *relay = NULL;
    return enter(app_views_watch(app_races_bg_view() - 1, &relay) ? APP_KIND_LOBBY_WATCH : APP_KIND_VIEW_REPLAY);
}

/* ---- THE ONE START (render1-vk147, one-way-inventory.md 3; agent_docs/render1/race-shown.md "Session 2") ----
 * How a race asked behind the shown one starts being shown: ONE ROW A KIND, read by race_behind_frame and nowhere else.
 * Each row says whether the race is warmed where it waits, when its world change begins, what "ready" means for it (the
 * void holds until then), by when its world is whole (app_whole_by), and what the cut waits for once the world change says
 * it may come: `go` is given the world change's answer (1 the cut may come; -1 none can be drawn, Classic and a headless
 * run: every row then cuts as it did before its world change, so a race's bytes never depend on it). Every row goes
 * through app_world_change (app_sceneload.h: the ONLY way the world on screen changes); a Solo mode's too, which before
 * was a plain cut with no world change. The course intro's rule is the row's too (intro_of, read by enter).
 *   a race of the lobby, raced: the world change begins as its match start comes and it loads; ready at once (the void
 *     holds for the relay's GO: go = the GO has come); whole by the countdown's "3"; the intro skipped.
 *   a race of the lobby, watched: begins once it said ready to the relay (its catch-up behind: a void held over the whole
 *     catch-up would be long); ready at once; go = the GO; whole by the "3"; the intro skipped.
 *   Practice, a Solo race (the RACE page): begins as asked; ready = warmed (the retry past the reach: its own cover);
 *     whole by the "3"; the intro as Options say.
 *   a Solo mode's (Time Attack, Grand Prix): begins as asked; ready = the shown race's word (app_solo_cut_ok); not
 *     warmed (it waits before its first phase having drawn nothing: a plain cut, 2); whole by the "3"; Options' intro.
 *   a replay (PLAY on the Replays page): begins as asked; ready = warmed at its GO; whole as soon as built; go = the
 *     Replays page's own moment (app_replays_cut_ok: where nothing is drawn, the menu's kept picture first); Options'.
 * (The views' races and the menu's own are no race behind the demo: no row.) */
typedef struct start_row {
    app_race_kind kind;
    int warm;                  /* warmed where it waits (app_races_race_warm); 0 it has drawn nothing (a plain cut) */
    int (*begins)(void);       /* the world change may begin (NULL: as soon as it is asked) */
    const char *begins_words;  /* ... in words, said once a race at the change's start */
    int (*ready)(void);        /* the new world may be shown: the void holds until it is */
    app_world world;
    app_whole_by by;
    int intro_skipped;         /* the course intro skipped whatever Options say (a race through a relay) */
    int (*go)(int change, int ready);   /* the cut's own moment, given the world change's answer (1 or -1) */
} start_row;
static int start_ready_now(void) { return 1; }
static int start_ready_warmed(void) { return app_races_race_warmed(); }
static int start_ready_behind(void) { return app_races_ready(); }
int app_solo_cut_ok(void);
static int start_begins_said(void) { return app_races_gate_said(); }
/* (the cut: the world change says it may come (1), or none can be drawn (-1); a race of the lobby's at the relay's GO; a
 * Solo mode's, where none is drawn, once the shown race said so) */
static int start_go_gate(int change, int ready) { (void)ready; return change != 0 && app_races_gate_gone(); }
static int start_go_now(int change, int ready) { (void)ready; return change != 0; }
static int start_go_solo(int change, int ready) { (void)ready; return change != 0 && app_solo_cut_ok(); }
int app_replays_cut_ok(int change, int ready);   /* app_replays.c "The replay's start": the page's own moment */
static int start_go_replay(int change, int ready) { return app_replays_cut_ok(change, ready); }
/* the retry past the reach ("The retry past the reach as one load" below): the same race anew behind the race standing,
 * its world change begun at the hand-over (retry_far_frame), ready once warm and the camera has landed on it */
static int retry_far_begun(void);
static int retry_far_ready(void);
static int retry_far_go(int change, int ready);
static const start_row START_ROWS[] = {
    {APP_KIND_LOBBY, 1, NULL, "a racer's: as it loads", start_ready_now, APP_WORLD_RACE, APP_WHOLE_BY_THREE, 1, start_go_gate},
    {APP_KIND_LOBBY_WATCH, 1, start_begins_said, "a watch: once it said ready", start_ready_now, APP_WORLD_RACE,
     APP_WHOLE_BY_THREE, 1, start_go_gate},
    {APP_KIND_PRACTICE, 1, NULL, "as asked", start_ready_warmed, APP_WORLD_RACE, APP_WHOLE_BY_THREE, 0, start_go_now},
    {APP_KIND_SOLO, 1, NULL, "as asked", start_ready_warmed, APP_WORLD_RACE, APP_WHOLE_BY_THREE, 0, start_go_now},
    {APP_KIND_SOLO_MODE, 0, app_solo_cut_ok, "once the shown race hands over (a mode's first race: as it waits)",
     start_ready_behind, APP_WORLD_RACE, APP_WHOLE_BY_THREE, 0, start_go_solo},
    {APP_KIND_REPLAY, 1, NULL, "as asked", start_ready_warmed, APP_WORLD_REPLAY, APP_WHOLE_BY_READY, 0, start_go_replay},
};
/* RETRY past the reach (app_pause.c's decision, its AGAIN row): a Practice's or a Solo race's start of its own kind */
static const start_row START_AGAIN = {APP_KIND_PRACTICE, 1, retry_far_begun, "the retry past the reach: at the hand-over",
                                      retry_far_ready, APP_WORLD_AGAIN, APP_WHOLE_BY_THREE, 0, retry_far_go};
static const start_row *start_of(app_race_kind k)
{
    if ((k == APP_KIND_PRACTICE || k == APP_KIND_SOLO) && app_direct_retry_far())
        return &START_AGAIN;
    for (unsigned i = 0; i < sizeof START_ROWS / sizeof START_ROWS[0]; i++)
        if (START_ROWS[i].kind == k)
            return &START_ROWS[i];
    return NULL;
}
/* the course intro of a race of this kind: skipped by its row, else as Options say (enter's one rule; a view's race is
 * skipped too: nobody sees its intro) */
static int intro_of(app_race_kind k)
{
    const start_row *r = start_of(k);
    return (r && r->intro_skipped) || app_races_bg_view() || app_intro_setting();
}
/* each frame of a race behind the demo, not shown yet: its row's start (warmed, the world change, the cut) */
static void start_frame(const start_row *r)
{
    if (!r) {
        app_say("the race behind the demo (%s) has no start row: FAULT: let go", app_kind_name(s_asked));
        if (app_races_race_drop())
            race_unprepared("it has no start row");
        else
            s_wait = 2;
        return;
    }
    if (r->warm)
        app_races_race_warm();
    if (r->begins && !r->begins())
        return;
    static uint16_t said;
    if (said != app_races_id(1)) {   /* (once a race: the race behind's id, never reused) */
        said = app_races_id(1);
        app_say("the start of %s: the world change begins at frame %llu (%s; whole by %s)", app_kind_name(r->kind),
                (unsigned long long)app_frame_number(), r->begins_words,
                r->by == APP_WHOLE_BY_THREE ? "the countdown's \"3\"" : r->by == APP_WHOLE_BY_READY ? "as soon as built" : "the quick load");
    }
    /* (acoustics, a test word: the course's bake, begun at its load, done before the race is shown; a race of the
     * lobby's never waits for it) */
    const int ready = r->ready() && (app_kind_lobby(r->kind) || !snd_acou_hold());
    const int change = app_world_change(r->world, -1, r->by, ready);
    if (!r->go(change, ready))
        return;
    app_races_want_cut(r->warm ? 1 : 2);
}

static void retry_far_refused(void), retry_far_cut(void), retry_far_frame(void);
/* the shown demo's frame while a race loads behind it: the cut asked for once it waits at its first picture (app_frame
 * makes it at the frame's end, after the warm-up); a refused race let go, the demo goes on */
static void race_behind_frame(void)
{
    if (!s_behind || app_race_background)
        return;
    if (s_behind > 0 && s_wait) {
        if (s_wait == 1)
            app_races_race_warm();   /* (prepared before START: warmed while it waits; no cut until app_race_go) */
        return;
    }
    /* a race of the lobby the lobby lets go before its cut (the race it watches is over there, or it desynced:
     * net_lobby.h app_lobby_race_stop): let go as a prepared race is; its core's race ends in its own arena, and the
     * lobby is told (app_core_race_drop) */
    /* (and one whose core asked to stop while it is still behind the demo: a rejoin into a race the relay says is
     * over, the core's EXIT_RACE_OVER; it would never be cut to: app_core_online_stopped) */
    if (s_behind > 0 && app_kind_lobby(s_asked) && (app_lobby_race_stop() || app_core_online_stopped())) {
        if (app_races_race_drop())
            race_unprepared("the lobby let it go before it was set up");
        else
            s_wait = 2;
        return;
    }
    if (s_behind > 0) {
        start_frame(start_of(s_asked));
        return;
    }
    retry_far_refused();   /* (the retry past the reach's race refused: the old race hands back, as before) */
    s_behind = 0, s_wait = 0;
    app_races_race_drop();
    if ((s_asked == APP_KIND_SOLO_MODE)) {
        s_asked = APP_KIND_NONE;
        if (app_solo_refused())
            return;   /* (a cup's next race: the cup goes on in the shown race, the game's own way) */
        app_races_demo_back();
        app_step_demo_switch_again();
        app_alone_end();
        app_say("the Solo mode's race was refused: the demo goes on");
        return;
    }
    app_races_demo_back();
    app_step_demo_switch_again();
    app_alone_end();
    if ((s_asked == APP_KIND_REPLAY)) {
        void app_menu_replay_refused(const char *path);   /* app_menu.c: back on the Replays page, its line says so */
        app_world_change_drop();   /* (a replay's start under way: let go, the demo's world back) */
        app_menu_replay_refused(s_replay_path);
    }
    app_say("the %s was refused: the demo goes on", app_kind_lobby(s_asked) ? "race of the lobby" : (s_asked == APP_KIND_REPLAY) ? "replay from the menu"
                                                                                                            : "race from the menu");
    s_asked = APP_KIND_NONE;
}

/* a race of the menu's is behind the demo, not shown yet (asked, loading, or waiting for its cut) */
int app_direct_race_behind(void) { return s_behind != 0; }
/* (acoustics, app_sound_acou.c) the course of a Practice or Solo race of the menu's behind the demo (asked, or prepared
 * before its START), 0 none: while it stands, the demo's own course reads start no bake over its */
uint32_t app_direct_race_course(void)
{
    return s_behind > 0 && (s_asked == APP_KIND_PRACTICE || s_asked == APP_KIND_SOLO) ? s_race.course : 0;
}
/* ... and it is a Solo mode's of the game's (app_races.c: its gate is its own, app_races_hold_first) */
int app_direct_race_solo(void) { return s_behind > 0 && (s_asked == APP_KIND_SOLO_MODE); }
/* a Solo mode's race asked behind the shown race (app_solo.c): 1 a background race takes it; 0 none possible now */
int app_direct_solo_behind(void)
{
    if (asked_menu() || app_kind_lobby(s_asked) || (s_asked == APP_KIND_REPLAY) || (s_asked == APP_KIND_SOLO_MODE) || s_behind || !s_demo_window || app_views_busy())
        return 0;
    if (!app_races_want_race())
        return 0;
    app_alone_asked();   /* (the Garage's job, if one is out, is held from here: app_alone.h) */
    s_behind = 1, s_asked = APP_KIND_SOLO_MODE;
    return 1;
}
/* the visit is over with its next race still behind (the cup left from a replay's pause): let go as a prepared race is.
 * 1 while it is on its way out (the visit's end waits) */
int app_direct_solo_drop(void)
{
    if (!(s_asked == APP_KIND_SOLO_MODE) || !s_behind)
        return 0;
    if (s_wait == 2)
        return 1;
    if (s_behind < 0 || app_races_race_drop()) {
        s_behind = 0, s_asked = APP_KIND_NONE, s_wait = 0;
        app_say("the Solo mode's next race is let go (it was not set up yet)");
        return 0;
    }
    s_wait = 2;
    return 1;
}
/* the race from the menu (app_direct_race's last) is a Practice's: its mode's own race; else a Solo race (the Discord
 * card's words: app_presence.c) */
int app_direct_race_is_practice(void) { return s_race.mode_json && s_race.mode_json[0]; }
/* the race behind the demo waits at its GO, not at its first picture (app_races.c race_field_end): a replay of the
 * Replays page. (A race of the lobby started straight at its GO would be one more: the hold is the same.) */
int app_direct_race_to_go(void) { return s_behind > 0 && (s_asked == APP_KIND_REPLAY); }
/* the race behind the demo waits at its gate for the relay's go (app_races.c app_races_gate_wait): a race of the lobby.
 * The demo stays shown and moving, the lobby's page over it, until every game of the match is ready; the cut comes in
 * the frame of the go, and the race's first frame shown is its countdown's */
int app_direct_race_to_gate(void) { return s_behind > 0 && app_kind_lobby(s_asked); }
/* ... and its GO has come (its own call, the core's race the running one): the replay's board has left LOADING, at the
 * race's first step (app_core_replay_held). Asked each field until it has, never after (app_races.c race_field_end), so
 * the one call that finds the GO is where the replay is told to open paused (app_replays.c app_replays_at_go: the
 * scrubber stands on the race's first step from its next frame, the first one drawn again, which the warm-up keeps) */
int app_direct_race_at_go(void)
{
    void app_replays_at_go(void);
    if (!app_core_menu_replay() || app_core_replay_held())
        return 0;
    app_replays_at_go();
    return 1;
}

/* the cut (app_races.c app_races_cut, the demo still the running race): the menu's race is the shown one from here */
void app_direct_race_cut(void)
{
    const int solo = (s_asked == APP_KIND_SOLO_MODE);
    /* (a Solo mode's: the cup's state taken here from the race it follows, still the running one: app_solo.c) */
    const char *what = solo ? app_solo_cut() : app_kind_name(s_asked);
    if (app_direct_retry_far())
        retry_far_cut();
    else
        app_world_change_cut();   /* (the void: the camera goes on in the race's machine's frame; every kind's: THE ONE START) */
    const app_race_kind kind = s_asked;
    s_asked = APP_KIND_NONE;
    s_behind = 0, s_wait = 0;
    if (!solo)
        app_core_race_shown();
    race_shown(kind, what);
}

/* ---- The way back when no second race can be had (the demo's next race refused or gone): the game's own hand-back, the
 * demo set up in the race's place at its title request (next_race). Every other way back is the world change below
 * ("The way back as a world change"): the fade and the black fields held at the title request it had are gone
 * (render1-vk127). s_back: 1 from the way out on (app_music.c: the menu's music source is the demo's) ---- */
static int s_back, s_back_said;
/* app_step.c: the shown race of the menu's hands back now (no way back as a world change could be had) */
void app_direct_handing_back(void)
{
    app_seam_ask("back to the menu"), s_back_said = 1;   /* (the way back's line, from the hand-back: its fade counts) */
    app_alone_way_back();   /* (the one exception to a race alone: the demo's next race and its music from here) */
    app_say("the race from the menu hands back: no second race for the demo's next one: it is set up in the race's place");
}
/* the demo is coming back behind a race (app_music.c: the menu's music source is the demo's from here) */
int app_direct_back_coming(void) { return s_back != 0; }
static void way_back_cut(void), way_back_frame(void);   /* ("The way back as a scene load" below) */
/* the cut (app_races.c app_races_cut, the race still the running one): the demo is the shown race from here */
void app_direct_back_cut(void)
{
    way_back_cut();
    s_back = 0, s_back_said = 0;
    app_seam_new_race();
    app_races_demo_back();
}
/* ---- The way back as a world change (WORLDS.md Path B, entries 8, 9, 11, 12; HOST.md O; world-changes.md) ----
 * Every way back from a race of the menu's to the menu's race: QUIT on the pause menu, B in a replay, and a race over (its
 * results left, a race of the lobby's end, LEAVE RACE, a desync, the lobby moving on from a race watched): the race does not
 * hand back. It goes on being drawn (QUIT: stood as the pause left it, its core paused; a replay: playing or standing; a race
 * over: running on, the core told it was handed back so it never stands for its relay) while the demo's next race boots,
 * loads and warms behind it (app_races_want_back, FOR_BACK). Ready: QUIT's race is resumed as QUIT resumed it before (at
 * once, the pad at rest, its sound falling over the way out) and the world change runs on it (APP_WORLD_BACK; the camera,
 * menu.c cc_back_begin). At OUT's end the races' plain cut (app_races_back_cut); in it the race's core ends (race_over:
 * a race of the lobby's RaceOver goes to the lobby here) and the menu is told (app_menu_race_shown(0): the page after the
 * race, the lobby's page, the Replays page): the demo is shown from the next frame, the menu on over it, the build from its
 * followed machine. The game's own hand-back (sim_demo_end, its 30-field fade, the title request) never runs for this race:
 * its arena is freed after the cut, as a course switch's old demo race's. No time cap: the race is drawn on until the demo's
 * race is ready (the void's rule: the new world is waited for, never cut to unready). s_wb: 0 none; 1 the demo's next race
 * loading behind the race; 2 the way out; 3 the cut asked. Not where nothing is drawn (Classic, headless), nor with no second race to be had (app_races_want_back refused, or the
 * demo's race gone): the game's own hand-back in place, said (WORLDS.md 18). */
static int s_wb;
static int s_wb_replay;   /* the way back is a replay's (its scrubber takes no pad from here) */
static int s_wb_why;      /* APP_WB_* below */
static uint64_t s_wb_f[4];   /* (the frames: the ask, the way out, the cut asked; for the log) */
static const char *const WB_WHY[] = {"QUIT", "B in a replay", "the race over", "the player leaves the race (it goes on in the lobby)",
                                     "START off the watch, its race kept"};
void app_sound_fade(float to, double seconds);   /* app_sound.c: the shown race's sound as heard */
extern uint64_t app_frame_number(void);
/* app_step.c's hand-back: 0 while the way back as a world change has the race */
int app_direct_way_back(void) { return s_wb != 0 || app_direct_retry_far(); }
/* THE ONE WAY OUT OF A RACE OF THE LOBBY the player leaves while it goes on there (render1-vk166, flow-map.md): LEAVE RACE
 * on the live pause (app_pause_leave), B held over a watch and START off the player's own race done (menu_lobby.c
 * ml_watch_leaving). Read by app_step.c's one block, which asks the way back (APP_WB_LEAVE) for it as for every end of a
 * shown race: the world change, never the game's own hand-back while a second race can be had */
int app_pause_leave(void);   /* app_pause.c */
int ml_watch_leaving(void);  /* menu_lobby.c */
int app_direct_leave_asked(void) { return app_pause_leave() || ml_watch_leaving(); }
/* the way back asked: why APP_WB_QUIT (app_pause.c), APP_WB_REPLAY (app_replays.c, B), APP_WB_OVER (app_step.c: the race
 * is over). 1 the way back is a world change (the race goes on being drawn: nothing else hands it back); 0 none possible */
int app_direct_way_back_ask(int why)
{
    if (s_wb || app_direct_retry_far() || !(s_shown != APP_KIND_NONE) || s_behind || app_race_background ||
        !app_sceneload_wanted() || (why == APP_WB_QUIT && app_core_menu_replay()) ||
        (why == APP_WB_REPLAY && !app_core_menu_replay()) || (why == APP_WB_LEAVE && !app_core_online_shown()))
        return 0;
    if (why == APP_WB_ASIDE && (s_shown != APP_KIND_LOBBY_WATCH || !app_races_want_back_keep(app_hero_view())))
        return 0;   /* (the race cannot be kept: nothing asked; aside_frame says so) */
    app_alone_way_back();   /* (the one exception to a race alone: the demo's next race and its music from here) */
    if (why != APP_WB_ASIDE && !app_races_want_back()) {
        app_say("the way back (%s): no second race for the demo's next one: the game's own hand-back in place", WB_WHY[why]);
        return 0;
    }
    app_seam_ask("back to the menu"), s_back_said = 1;
    s_wb = 1, s_wb_replay = app_core_menu_replay() != 0, s_wb_why = why;
    memset(s_wb_f, 0, sizeof s_wb_f);
    s_wb_f[0] = app_frame_number();
    app_core_race_left();   /* (its recording ends here: what runs under the way out is no part of the race) */
    app_say("the way back (%s%s): a world change: the race goes on being drawn while the demo's next race loads behind it "
            "(frame %llu)", WB_WHY[why], app_core_online_shown() ? ", a race of the lobby" : "", (unsigned long long)s_wb_f[0]);
    return 1;
}
static void way_back_frame(void)
{
    if (!s_wb || app_race_background)
        return;
    if (s_wb == 1) {
        const int ready = app_races_back_ready();
        if (ready > 0) {
            s_wb = 2, s_wb_f[1] = app_frame_number();
            s_back = 1;               /* (the menu's music source the demo's from here: app_music.c app_direct_back_coming) */
            if (s_wb_why == APP_WB_QUIT)
                app_core_practice_resume(1);   /* (as QUIT resumed it: at once, the pad at rest; a replay plays or stands on) */
            app_world_change(APP_WORLD_BACK, -1, APP_WHOLE_BY_READY, 1);   /* (begins: its camera too) */
            app_sound_fade(0, 0.25);   /* (the race unheard as QUIT left it before: it stood silent; its HUD's time) */
            app_say("the way back: the demo's next race is ready behind after %llu frames: the way out begins (frame %llu)",
                    (unsigned long long)(s_wb_f[1] - s_wb_f[0]), (unsigned long long)s_wb_f[1]);
            return;
        }
        if (ready == 0)
            return;
        /* (the demo's race gone before it was ready: no world to go to; the game's own hand-back in place) */
        app_say("the way back: FAULT: the demo's next race is gone before it was ready (frame %llu): the race hands back in place",
                (unsigned long long)app_frame_number());
        app_races_back_drop();
        s_wb = 0, s_back_said = 0, s_wb_replay = 0;
        if (s_wb_why == APP_WB_QUIT)
            app_core_practice_resume(1);   /* (QUIT's own resume: the hand-back runs at the race's next step, app_step.c) */
        return;
    }
    if (s_wb == 2 && app_world_change(APP_WORLD_BACK, -1, APP_WHOLE_BY_READY, 1) != 0) {
        const int cut = app_races_back_cut();   /* (1: the cut at this frame's end; 0 not yet: the void holds) */
        if (cut > 0)
            s_wb = 3, s_wb_f[2] = app_frame_number();
        else if (cut < 0)
            app_fail("the way back: the demo's next race is gone before its cut");
    }
}
/* in the cut (app_direct_back_cut, the race still the running one): its end, as at a title request */
static void way_back_cut(void)
{
    if (s_wb != 3)
        return;
    s_wb = 0, s_wb_replay = 0;
    if (s_wb_why == APP_WB_ASIDE)
        watch_aside();   /* (START off the watch: its race goes on as the lobby's picture: app_races.c keep_as_view) */
    else
        race_over();
    app_menu_race_shown(0);
    app_world_change_cut();
    app_flow_way_back();
    app_sound_fade(1, 0.5);   /* (the demo's own sound back over the build: the menu's music is the host's, untouched) */
    app_say("the way back (%s): the cut at frame %llu (asked at %llu, the way out from %llu): the demo is shown, the menu on "
            "over it", WB_WHY[s_wb_why], (unsigned long long)app_frame_number(), (unsigned long long)s_wb_f[0],
            (unsigned long long)s_wb_f[1]);
}
/* the way back running is a replay's (menu.c: its page and camera; app_direct_race_leaving) */
int app_direct_way_back_replay(void) { return s_wb != 0 && s_wb_replay; }
/* ... or any (app_direct_race_leaving: a race over or a replay gets no pad under its way out) */
static int way_back_no_pad(void) { return s_wb != 0 && s_wb_why != APP_WB_QUIT; }

/* ---- The retry past the reach as one load (WORLDS.md entries 10 and 2; HOST.md P; app_sceneload.c "The retry past the
 * reach"; menu.c "The retry past the reach's camera") ----
 * Main's order: "past the reach it must be one load, not two". RETRY on the pause menu of a race of the menu's once the
 * rewind no longer reaches the race's start, with the scene load on (app_sceneload_wanted, the course intro skipped) and a
 * second race possible: the race does not hand back to the menu (QUIT's way back, then the page after the race's RETRY: the
 * menu's world built and pulled back in again between). The SAME race (s_race as it was asked: course, seat, CPUs, laps,
 * mode, stats, seeds, match id) is asked behind the race shown (app_races_want_race, FOR_RACE, as a race start's behind the
 * demo) while the race stands as the pause left it (the core paused; the pause menu kept up as RETRY left it: mpz_keep).
 * The core holds one race of the menu's (app_core_race_begin refuses a second), so the new race is held at its title
 * request (app_races_hold_title: app_direct_race_title_held) until the old race's core has ended: THE HAND-OVER, in the
 * old race's own frame (its recording written, the core the plain game's again: app_core_race_end), the seat's emblems put
 * back on for the frames the old race still draws (the core's end clears the table: host only). From there the old race is
 * presentation only: it runs on as a plain game under the way out (as QUIT's race runs on under its way out), unheard
 * (app_sound_fade), the pad at rest (app_direct_race_leaving), nothing of the menu's shown; the new race enters the core at its
 * title request, loads, runs its three steps unseen and waits at step 3 (a race start's race behind, HOST.md E). OUT
 * (reveal 1.4 s, the pause menu and the HUD out over its first `pages`) runs from the hand-over, the camera swung in the
 * player's machine's frame to the new race's own step-3 camera with the lead (menu.c); the cut at OUT's end at the earliest
 * through race_behind_frame's own path (app_races_want_cut(1) -> app_direct_race_cut -> race_shown), once the new race is
 * warm and the camera has landed on it; the void holds (black, the machine drawn) until then. From the cut a race start
 * exactly: IN from the cut, the build measured, the countdown running under it, the HUD held until whole (here) and faded
 * in by the hud word; the old arena freed after the cut as a race start's demo is.
 * s_ra: 0 none; 1 the stand (the same race booting behind, held at its title request); 2 OUT (the old core ended, the new
 * race loading behind); 3 the cut asked. Not for a race of the lobby, a replay, a Solo mode, a practice
 * from a launch file, nothing drawn (Classic, headless), the course intro
 * shown, no second race (APP_SEAMLESS=0, memory): RETRY as before (QUIT's way, then the page's RETRY). Not at its title
 * request in RA_WAIT_FIELDS: thrown away, the old race hands back as before. Refused at its title request, or not ready in
 * RA_LOAD_FIELDS after the hand-over (the old core gone): a FAULT said, the old race hands back by the game's own hand-back
 * (app_pause_quit: app_direct_retry_far_lost) and the page after the race takes RETRY at once, as before. */
enum { RA_WAIT_FIELDS = 300, RA_LOAD_FIELDS = 600 };
static int s_ra;
static int s_ra_lost;   /* the new race lost after the hand-over: the old race hands back (until its hand-back runs) */
static uint32_t s_ra_waited;
static uint64_t s_ra_f[4];   /* (the frames: RETRY, the hand-over, the cut asked; for the log) */
int app_races_race_at_title(void);   /* app_races.c: the race of the menu's behind waits at its title request */
void app_pause_retry_set(int on);     /* app_pause.c: the page after the race's RETRY taken at the next way back */
int emblem_race_player(int seat);     /* menu_emblem_store.h */
int app_direct_retry_far(void) { return __atomic_load_n(&s_ra, __ATOMIC_RELAXED) != 0; }
/* app_races.c app_races_hold_title, the background race's own call: 1 while it must wait there (the old race's core on) */
int app_direct_race_title_held(void) { return __atomic_load_n(&s_ra, __ATOMIC_RELAXED) == 1; }
/* app_pause.c app_pause_quit: the old race hands back as a QUIT does (the new race lost after the hand-over) */
int app_direct_retry_far_lost(void) { return s_ra_lost; }
/* app_pause.c, RETRY past the reach on the pause menu of a race of the menu's: 1 it is one scene load (the race stands) */
int app_direct_retry_far_ask(void)
{
    int app_solo_active(void);
    if (s_ra || s_wb || !(s_shown != APP_KIND_NONE) || s_behind || asked_menu() || s_wait || app_race_background || !s_race.seat ||
        !app_core_menu_race() || app_core_online_shown() || app_core_menu_replay() || app_solo_active() ||
        !app_sceneload_wanted() || !app_intro_setting())
        return 0;
    if (!app_races_want_race()) {
        app_say("the retry past the reach: no second race for the same race behind it: RETRY as before (QUIT's way back, then "
                "the page after the race's RETRY)");
        return 0;
    }
    app_alone_way_back();   /* (the one exception to a race alone: the same race readied behind it; as the way back's) */
    app_seam_ask(s_race.mode_json && s_race.mode_json[0] ? "Practice race" : "Solo race");
    s_asked = s_race.mode_json && s_race.mode_json[0] ? APP_KIND_PRACTICE : APP_KIND_SOLO, s_behind = 1;
    s_ra = 1, s_ra_waited = 0, s_ra_lost = 0;
    memset(s_ra_f, 0, sizeof s_ra_f);
    s_ra_f[0] = app_frame_number();
    app_say("the retry past the reach: one scene load: the race stands while the same race (course %u, %u laps, %u CPUs, "
            "match %s) boots behind it, held at its title request until this race's core has ended (frame %llu)",
            s_race.course, s_race.laps, s_race.cpus, s_race.match_id, (unsigned long long)s_ra_f[0]);
    return 1;
}
/* the old race lets the new race go after the hand-over: the old race hands back as before, its RETRY then the page's */
static void retry_far_lose(const char *why)
{
    app_say("the retry past the reach: FAULT: the same race %s after this race's core ended (frame %llu): this race hands back "
            "to the menu, the page after the race takes RETRY", why, (unsigned long long)app_frame_number());
    app_world_change_drop();
    app_pause_retry_set(1);
    s_ra = 0, s_ra_lost = 1;
}
/* race_behind_frame's refused path (its set-up refused at its title request): said, and the old race hands back */
static void retry_far_refused(void)
{
    if (app_direct_retry_far())
        retry_far_lose("was refused at its title request");
}
/* its start row's (START_AGAIN): begun at the hand-over (2; the stand before it, the old race's core still on: 1), ready
 * once warm and the menu's camera has landed on it, the cut asked once (3) */
static int retry_far_begun(void) { return s_ra >= 2; }
static int retry_far_ready(void) { return app_races_race_warmed(); }   /* (the camera's landing: the world change's own, menu_change_landed) */
static int retry_far_go(int change, int ready)
{
    (void)ready;
    if (s_ra == 3)
        return 1;
    if (change == 0)
        return 0;
    s_ra = 3, s_ra_f[2] = app_frame_number();
    return 1;
}
/* in the cut (app_direct_race_cut, the old race still the running one, at its last frame's end) */
static void retry_far_cut(void)
{
    s_ra = 0;
    app_world_change_cut();
    /* (the new race's HUD held from its first frame until the build is whole: the scene load's HUD word, app_hud.c) */
    app_sound_fade(1, 0.5);  /* (the new race heard over the build: the old one went unheard over the way out) */
    app_say("the retry past the reach: the cut at frame %llu (RETRY at %llu, the hand-over and the way out from %llu, the cut "
            "asked at %llu): the same race is the shown one from here, its world built around the machine",
            (unsigned long long)app_frame_number(), (unsigned long long)s_ra_f[0], (unsigned long long)s_ra_f[1],
            (unsigned long long)s_ra_f[2]);
}
/* each frame of the shown race (app_mode_hook): the hand-over, the waits' caps */
static void retry_far_frame(void)
{
    if (app_race_background)
        return;
    if (s_ra_lost && sim_demo_ending())
        s_ra_lost = 0;   /* (the old race's hand-back is under way) */
    if (s_ra == 1) {
        if (app_races_race_at_title()) {   /* THE HAND-OVER */
            app_pause_retry_set(0);   /* (this RETRY is taken here: none at the next way back) */
            app_core_race_end();      /* (the old race's core ends here, in its own arena: its recording written) */
            emblem_race_player(sim_seat_own() < 0 ? 0 : sim_seat_own());   /* (its seat's emblems on for the frames it
                                                                      * still draws: the core's end cleared the table) */
            s_ra = 2, s_ra_waited = 0, s_ra_f[1] = app_frame_number();
            app_world_change(APP_WORLD_AGAIN, -1, APP_WHOLE_BY_THREE, 0);   /* (begins: the way out on the old race, its camera too) */
            app_sound_fade(0, 0.25);  /* (the old race unheard as its world goes: as QUIT's way out) */
            app_say("the retry past the reach: the same race waits at its title request after %llu frames: this race's core "
                    "ended, the new race enters it behind; the way out begins (frame %llu)",
                    (unsigned long long)(s_ra_f[1] - s_ra_f[0]), (unsigned long long)s_ra_f[1]);
            return;
        }
        if (++s_ra_waited <= RA_WAIT_FIELDS && app_races_race_state() == 1)
            return;
        app_say("the retry past the reach: the same race %s: thrown away, the race hands back as before",
                app_races_race_state() ? "did not reach its title request in time" : "is gone");
        app_races_race_drop();   /* (not past its title request: freed at once) */
        s_behind = 0, s_asked = APP_KIND_NONE, s_ra = 0;
        app_core_practice_resume(1);   /* (QUIT's own resume: the hand-back runs at the race's next step, app_step.c) */
        return;
    }
    if (s_ra == 2 && ++s_ra_waited > RA_LOAD_FIELDS) {
        if (app_races_race_drop())
            race_unprepared("not ready in time after the hand-over");
        else
            s_wait = 2;   /* (it ends its core in its own arena, and is freed after: app_direct_race_gone) */
        retry_far_lose("was not ready in time");
    }
}

/* the mode machine's entry, after app_mode_hook (app-sites.tsv): 1 when this frame starts no mode (the entry returns) */
int app_mode_hold(void)
{
    int app_solo_hold(void);   /* (a Solo mode of the game's: its title request, held while the save loads) */
    return app_solo_hold();
}

/* at the title request between two races: the next is the menu's race, or the demo again after one */
static void next_race(void)
{
    if (s_asked != APP_KIND_NONE && s_asked != APP_KIND_SOLO_MODE) {
        const app_race_kind kind = s_asked;
        s_asked = APP_KIND_NONE;
        app_menu_race_fresh();  /* the Garage's models given back first (the boot's state forgets them) */
        app_fresh_put_game();   /* the race from the boot's state (app_fresh.c), before the core is entered for it */
        if (enter(kind)) {
            race_shown(kind, app_kind_name(kind));
            return;
        }
        app_alone_end();
        if (kind == APP_KIND_REPLAY) {
            void app_menu_replay_refused(const char *path);   /* app_menu.c: back on the Replays page, its line says so */
            app_menu_replay_refused(s_replay_path);
        }
        app_say("%s was refused: the demo goes on", app_kind_name(kind));
        return;
    }
    if ((s_shown != APP_KIND_NONE)) {
        if (!s_back_said)
            app_seam_ask("back to the menu");   /* (the way back's line: from its hand-back, app_direct_handing_back) */
        s_back_said = 0;
        app_seam_new_race();
        race_over();
        memcpy(app_g(SIM_ARENA_WINDOW), s_demo_window, SIM_IMG_WINDOW_SAVE);   /* (past main memory: no texture's) */
        /* the demo again from the boot's state, as its first race (app_fresh.c): in the recomp the race's process ends
         * where the core stops (the player left the results), so nothing the game starts after that belongs to it.
         * Natively the game runs on to this request, and leaving the results starts the game's own save of its data
         * (archive.c fn_1_131154 -> memcard.c fn_1_C24A4: the card task fn_1_AA6D8(0, 0, ..), its work in heap 1).
         * fn_1_451C below makes heap 1 again under the running task, and the card driver's entry (.bss 0x716C8) kept
         * its work: fn_1_B6B28, the card's messages drawn each frame, read a pointer from the new heap's bytes
         * (0xF2816601 + 0x3F) and faulted, the next time the demo handed back (crash-m4: the owner's second race of
         * the lobby, and the same address on Linux after two local races). The race's other state the demo kept
         * goes with it */
        app_fresh_put_game();
        app_demo_on = 1;
        app_intro_skipped = 0;
        app_step_demo_set(1);
        app_menu_race_shown(0);
        app_say("the race from the menu handed back: the demo again");
    }
}

/* The title's set-up (fze.title.rel fn_8_BE4) ends with the mode's sound start fn_1_A1340 -> fn_1_A0680, with the
 * mode word .bss 0x960 already MD_TITLE: fn_1_A0D7C then loads the common sound pack /snd/normal_se/PACK0.bin into
 * the sound driver's slot 0 (its file buffer from heap 1, freed at once) and sends 0xA4000000. No mode's exit
 * unloads it (fn_1_A116C has no case for the title), so in the recomp it stays loaded into every race: the race's
 * PACK1 goes to slot 1 after it, and the effect set-up (fn_8006331C, group 0) finds its record and takes the AX
 * reverb's and delay's 24 blocks in heap 0. Natively, without the title, slot 0 stayed empty and heap 0 unused.
 * The word is put back after: the mode machine (fn_1_ECC) starts the mode asked for as before. A second title request
 * finds the pack loaded (fn_80066C14 skips a slot in use), as on the console. Run at every title request: the race's
 * (below) and the game's Options in the title's place (app_gameopts.c), where the recomp's title has run it too */
void app_title_sound_start(void)
{
    const uint16_t mode = app_r16(BSS(0x960));
    app_w16(BSS(0x960), MD_TITLE);
    ((fn_v)sim_fn_host(TEXT(0xA1340)))();
    app_w16(BSS(0x960), mode);
}

void app_mode_hook(void)
{
    extern void app_menu_frame(void);
    if (!app_race_background) {   /* (a background race has no menu, no lobby and no core: app_races.h) */
        /* (a race whose cars were made while it was behind the shown one: its emblems, in its first frame shown) */
        extern void menu_emblems_shown(void) __attribute__((weak));
        if (menu_emblems_shown)
            menu_emblems_shown();
        app_menu_frame();
        if (app_demo_on && app_direct_done)
            app_demo_pack(0);   /* the main page's Stats changed: the shown demo's race takes it now */
        online_ask();   /* the start menu's buttons and clock, once a frame (app_menu.c; nothing before it starts) */
        watch_take();
        aside_frame();   /* (START off a watch SPECTATE took: its race kept as the picture) */
        race_behind_frame();
        way_back_frame();   /* (QUIT's way back as a scene load: "The way back as a scene load") */
        retry_far_frame();  /* (RETRY past the rewind's reach as one load: "The retry past the reach as one load") */
        app_alone_frame();   /* (a real race runs alone: the census, app_alone.h) */
        void app_seat_check_frame(void);   /* app_step.c: THE SEAT CHECK, once a shown frame */
        app_seat_check_frame();
        /* mode_machine's host_tick (sites.py), first in a race's frame: the core's FrameTick (boot::OnFrame's words) */
        app_core_tick();
    } else if (app_core_race_mine()) {
        app_core_tick();   /* (a race of the menu's behind the demo: the core's race is this one's, its frame tick alone) */
    }
    app_music_log_frame();   /* APP_MUSIC_LOG=1 (a test's): each music player's start and stop said */
    static int no_image = -1;   /* (a test's switch, read once) */
    if (no_image < 0)
        no_image = getenv("APP_NO_IMAGE") != NULL;
    if (app_direct_on && app_r32(SIM_IMG_MODE) != 0 && !no_image) {
        image_install();
        image_shuffle();
    }
    /* the game's own controller options (app_gameopts.c): Options in the title's place, the demo again after it */
    extern int app_gameopts_frame(void);
    extern int app_solo_frame(void);   /* (Solo's TIME ATTACK and GRAND PRIX, the game's own: app_solo.c) */
    /* (a Solo mode's visit is each race's own: its race behind the shown one runs its set-up there, app_solo.c) */
    if (app_direct_on && app_direct_done && ((!app_race_background && app_gameopts_frame()) || app_solo_frame()))
        return;
    /* the demo's course switch: the race was handed back (sim_demo_rule), MD_GAME's exit has run (.bss 0x960 -1) and
     * the title is asked for, as after the title's own demo: the next race is set up here as the first was */
    if (app_direct_on && app_direct_done && !app_race_background && ((app_demo_on && sim_demo_ending()) || (s_shown != APP_KIND_NONE)) &&
        (int16_t)app_r16(BSS(0x968)) == MD_TITLE && (int16_t)app_r16(BSS(0x960)) == -1) {
        next_race();
        app_direct_done = 0;
    }
    if (!app_direct_on || app_direct_done)
        return;
    /* (a boot's first title request is a demo's by its own word, app_demo_on: a race of the menu's set up behind the demo
     * takes it off below, after the boot's state is kept) */
    const int boot_title = app_demo_on;
    if (boot_title && (int16_t)app_r16(BSS(0x968)) == MD_TITLE &&
        app_inst_kind((uint16_t)(app_inst_now() >> 16)) != APP_INST_GARAGE)
        app_fresh_take_game();   /* the boot's state, at its first title request (app_fresh.c; the Garage's races none) */
    /* a background race (app_races.h), booted for the next course: it waits here until that course is wanted */
    if (app_race_background && (int16_t)app_r16(BSS(0x968)) == MD_TITLE) {
        app_races_hold_title();
        /* ... or until a race of the menu's is: the core entered for it here, in its arena (race_enter) */
        if (app_races_bg_view() && !view_enter())
            app_races_park();
        else if (app_races_bg_race() && !race_enter())
            app_races_park();
    }
    image_slot();
    const int16_t want = (int16_t)app_r16(BSS(0x968));
    if (want != MD_TITLE)
        return;
    if (app_demo_on) {
        extern int app_demo_switch_course;   /* app_step.c: the lobby's course */
        if (app_demo_course_next >= 0 || app_demo_switch_course >= 0) {   /* the lobby's course behind the lobby's page
                                                                            * (app_menu.c lobby_course) */
            app_w32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE,
                    (uint32_t)(app_demo_course_next >= 0 ? app_demo_course_next : app_demo_switch_course));
            app_demo_course_next = -1;
        } else if (app_demo_pool && app_demo_course_pick) {   /* the player's course (the picker's) */
            app_w32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE, app_demo_course_pick);
        } else if (app_demo_pool) {
            uint32_t course = sim_demo_attract_draw(&app_demo_seed);
            while (!app_demo_every_course && !sim_demo_attract_course_ready(course)) {
                app_say("the demo's draw gave course %u, which the native program cannot run yet: drawn again", course);
                course = sim_demo_attract_draw(&app_demo_seed);
            }
            app_w32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE, course);
        }
        if (s_demo_races++)
            app_step_demo_next();
        sim_demo_begin();
        /* the music engine's turn before the set-up (app_music.c): a picked track or playlist is the host's from the
         * first race on, so the set-up's rules installer leaves the course's music out */
        app_music_demo_setup();
        app_say("the demo's race %u: course %u (%s%s)", s_demo_races, race(SIM_IMG_RACE_COURSE),
                !app_demo_pool ? "the race block's" : app_demo_course_pick ? "the player's pick" : "the title's draw from the list ",
                app_demo_pool && !app_demo_course_pick ? sim_demo_courses_now()->what : "");
    }
    if (app_demo_on)
        app_demo_pack(1);   /* the main page's Stats on a race that is no match's (above) */
    if (app_r32(SIM_IMG_RACE) != 0x465A5243u) /* 'FZRC' */
        app_fail("the race block at 0x%08X does not begin with FZRC", SIM_IMG_RACE);
    /* this race's game data is the save's defaults (fn_1_C3378 below), not the player's save: the game's save after
     * its results is not taken until a mode loads the save into the race and asks (app_card.c) */
    app_card_race_saves(0);
    app_say("the title is asked for: a race from the race block instead (course %u, machine %u, %u opponents, %u laps)",
            race(SIM_IMG_RACE_COURSE), race(SIM_IMG_RACE_MACHINE0), race(SIM_IMG_RACE_OPPONENTS), race(SIM_IMG_RACE_LAPS));
    /* the title's start (fn_1_A96FC) before its first frame, where direct.py runs: the mode heap (fn_1_451C: heaps
     * above the fixed ones destroyed, heap 1 made from the arena and made current), which the set-up's loads use
     * (resource group 0x8B: two 32 KiB read buffers and its pictures, more than heap 0 has free). The title's module
     * (fze.title.rel, fn_1_A5AA0) is not loaded: in the recomp it sits below the group in heap 1, so the group's
     * blocks are lower here; MD_GAME's start makes heap 1 again from the same base (fn_1_36330 -> fn_1_451C) */
    app_w32(BSS(0x71670), ((fn_r)sim_fn_host(TEXT(0x451C)))());
    /* a race in this process (the menu's, the lobby's) on the boot's heap 1 (app_fresh.c) */
    if (boot_title)
        app_fresh_take_heap();
    app_fresh_put_heap();
    /* tests: APP_TITLE_DUMP=PREFIX, the arena at each title request with heap 1 just made (and put back),
     * before the race's set-up (app_dump_arena: PREFIX-N.*) */
    if (getenv("APP_TITLE_DUMP")) {
        static int titles;
        char prefix[1024];
        snprintf(prefix, sizeof prefix, "%s-%d", getenv("APP_TITLE_DUMP"), ++titles);
        app_dump_arena(prefix);
    }
    app_title_sound_start();
    /* the boot's save restore (memcard.c fn_1_C34F0, before the title) ends with fn_1_F79C8: the course path's
     * data from the save's settings and its active region (.bss 0x84420), which the countdown's cameras read
     * (fn_1_FA4C0); the native boot does not run the card's path */
    ((fn_v)sim_fn_host(TEXT(0xF79C8)))();
    /* the title module's exit (fze.title.rel _epilog), which the recomp's boot runs when it leaves the title for the
     * race and the native boot never loads: the first time (.sbss 0x801A66B9 still 0), the save's defaults --
     * fn_1_4FEC, fn_1_C3378 (the save block, the stock button settings) and fn_1_F7A20 (the course path's data and the
     * options record .bss 0x84420 points at: its byte 0 0x7C, the chase camera's saved view 1). Without them the
     * options record held what F79C8 packed from a workspace nothing had set: a saved view of 3 (the far chase camera,
     * at the countdown and all race) and the other options as garbage (nativepicture, 2026-11-14: RAM at frame 1000
     * against the recomp's at the same moment) */
    if (sim_g8(0x801A66B9u) == 0 || app_fresh_put_done()) {   /* (again for a race on the boot's state: app_fresh.c) */
        ((fn_v)sim_fn_host(TEXT(0x4FEC)))();
        ((fn_v)sim_fn_host(TEXT(0xC3378)))();
        ((fn_v)sim_fn_host(TEXT(0xF7A20)))();
        sim_s8(0x801A66B9u, 1);
        gfx_mem_written(0x801A66B9u, 1);
    }
    extern int app_solo_title(void);   /* (a Solo mode of the game's: its own set-up, after the save is loaded) */
    if (app_solo_title()) {
        app_direct_done = 1;
        return;
    }
    set_up();
    app_w16(BSS(0x968), MD_GAME);
    app_direct_done = 1;
}
