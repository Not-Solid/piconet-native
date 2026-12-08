/* app_solo.c: a Solo mode that is the game's own (app_solo.h), as a plain game in the title's place: Solo's TIME
 * ATTACK (app_timeattack.c) and GRAND PRIX (app_grandprix.c). README.md, "Time Attack" and "Grand Prix".
 *
 * A visit, as the game's controller options are one (app_gameopts.c):
 *   1. asked (app_solo_ask, the page's START): the demo's race hands back (sim_demo_end), as for a race from the menu
 *      set up the old way (no background race beside it);
 *   2. at the title request: the race from the boot's state (app_fresh_put_game), the data window as main() left it
 *      with the image's MODE and the session's words at 0 (a plain game: no seat routines in the game's hooks, no
 *      endtest, no rule site of the image, no step ahead; the pad is the game's), then app_direct.c's title request
 *      as for every race (the mode heap, the title's sound start, the save's defaults), and there, before the set-up
 *      (app_solo_title):
 *   3. the player's save loaded as the title's memory card sequence loads it (fze.title.rel fn_8_2660 states 15 and 16:
 *      the card task fn_1_AA6D8(2, 0, {1, 0x104, .., &lbl_1_bss_718E0}), its end fn_1_B7C00, its result fn_1_B7C5C, then
 *      fn_1_C34F0: the save's options and its game data, records included, put in their places), from the card of
 *      app_card.c: the player's record (menu_progress.c). The title request is held (app_mode_hold) while the card
 *      task runs;
 *   4. the mode's own set-up (the select module's for it, sel.rel fn_10_D2C and the screens before: the mode's file),
 *      then MD_GAME asked. The race is the game's from here: its pause, results, menus and saves (to the card, so to
 *      the record: progress_card_write);
 *   5. the game asks for the title (+7: every native race passes the title's mode there) or for the select screen
 *      (mode 1), which this program does not have: taken as the title's. Another mode asked is the mode's own
 *      (`ending`): it holds the frame, or lets the game's mode machine run that mode (APP_SOLO_RUN: Grand Prix's
 *      ceremony, fze.winning.rel, mode 14, loaded and linked by the game as Options is), and at that mode's exit it is
 *      asked again with the next request (the interview's mode 16, the title). At the title request the demo comes back as after a race from the menu
 *      (app_direct.c next_race: the window as main() left it, the boot's state, the demo's next race), and our menu
 *      opens on the mode's page (app_menu.c, `page`).
 * One step a frame, no stood step (our pause is a practice's), no extra steps, no rollback: a plain game.
 *
 * Each race its own instance (the owner, 2026-11-17: a Grand Prix race starts as every race from the menu does, in a
 * fresh race instance prepared behind the current screen and cut to; README.md "Grand Prix", "Landing 4"). A mode that
 * asks so (app_solo_ask_behind) gets its race in a background race (app_races.h, app_direct.c app_direct_solo_behind):
 * a fresh boot in its own arena, whose title request is this visit's steps 2 to 4 (app_solo_enter: nothing to put back,
 * its state is a boot's own), behind the demo. MD_GAME's start runs there too (fn_1_36330: the heaps, the machines),
 * and the race waits at the phase machine's site, just before its first phase's init (app_phase_site,
 * app_races_hold_first), having drawn nothing. The cut is a plain one; app_direct.c's race_shown makes it the shown
 * race, alone (app_alone.h).
 * A mode of several races (Grand Prix's cup) asks for its next race from the race before it (app_solo_next, at the
 * results, once that race's own save is written): a fresh instance again, set up behind the results' screens as the
 * first was (the save loaded from the card by the game's card task, so the card's driver is in the state every later
 * save of that instance needs), waiting at the same site. When the shown race's phase machine comes to the phase
 * change that starts the next race in the game's own flow (the mode's next_phase: its results' exit has run, the next
 * phase's init has not), the cut is made right there, in that frame: the mode's carry(1) copies what the game keeps
 * from race to race out of the old instance, the new instance is the shown one, carry(0) lays it in, and the init the
 * old instance was about to run runs in the new one. No frame is added or lost against the game's own flow. (The next
 * instance not ready then: the old one stands, its mode machine held, and the cut comes at a frame's end.) The
 * console's clock runs on across every cut (app_time: the new instance takes the shown one's), as on one console.
 * No second instance possible (APP_SEAMLESS=0, no memory): the demo hands back as before and the next race is the
 * game's own, in the one instance.
 * The visit's state is each instance's own (SIM_INST): the shown race and the one behind it are each at their own
 * step. What is asked, and the visit as a whole, is the process's.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <string.h>

#include "app_races.h"
#include "app_rt.h"
#include "app_seam.h"
#include "app_sceneload.h"
#include "app_solo.h"
#include "app_solo_machine.h"
#include "sim_arena.h"
#include "sim_demo.h"
#include "sim_facts.h"
#include "sim_image.h"
#include "sim_inst.h"

#define BSS(x) (SIM_MAIN_REL + SIM_REL_BSS + (uint32_t)(x))
#define TEXT(x) (SIM_MAIN_REL + SIM_REL_TEXT + (uint32_t)(x))
#define MODE BSS(0x960)               /* the mode the game is in */
#define MODE_ASKED BSS(0x968)         /* the mode asked for (-1: none) */
#define GAME_DATA BSS(0x718E0)        /* lbl_1_bss_718E0: the save's card image */
#define CTL(off) (SIM_IMG_CONTROL + (uint32_t)(off))
#define MD_GAME 2
#define MD_TITLE 10
#define MD_SELECT 1
#define LOAD_ARGS (SIM_ARENA_STACK + 0x1100u)   /* the card task's 0x24 bytes of arguments, read in the call */
#define ENTRIES (SIM_ARENA_STACK + 0x1000u)     /* the ports' entries, as app_direct.c's set_up lays them */
#define MENU BSS(0x8B3A0)             /* the select screens' state */
#define PHASE_RACE 0x29

typedef void (*fn_v)(void);
typedef void (*fn_load)(uint32_t, uint32_t, void *);
typedef uint32_t (*fn_r)(void);
typedef void (*fn_ports)(uint32_t, void *);

enum { IDLE, ASKED, TITLE, LOADING, SETUP, RACING, ENDING, OWN, SAVING, HANDOVER };
static const char *const s_names[] = {"idle", "asked", "title", "loading", "set-up", "racing", "ending", "the game's mode",
                                      "saving", "handing over"};
/* each race instance's own (sim_inst.h) */
static SIM_INST int s_state;
static SIM_INST const app_solo_mode *s_mode;
static SIM_INST uint32_t s_course, s_machine;
static SIM_INST uint32_t s_loading;      /* the fields the card task has run (the load; the hand-back's wait) */
enum { LOAD_FIELDS = 600 };
static SIM_INST int s_cpu;               /* app_solo_cpu_drives: 0 before GO, 1 the CPU drives, 2 seat 0 has finished */
static SIM_INST int16_t s_own;           /* OWN: the mode of the game's that runs (its mode machine's) */
static SIM_INST int s_own_seen;          /* OWN: that mode has started */
static SIM_INST int s_begun;             /* this instance's race has begun: its first phase's init was let run */
static SIM_INST int s_is_next;           /* this instance is a mode's next race (the cup's state is carried into it) */
static SIM_INST int s_behind;            /* this next race's instance runs on behind to a later site (app_solo_mode.behind) */
static SIM_INST int s_next_asked;        /* this instance's race has asked for the mode's next race */
/* the process's: the visit under way (from its ask until the demo is back), and the race asked behind the shown one */
static const app_solo_mode *s_back, *s_visit;
static struct {
    const app_solo_mode *mode;
    uint32_t course, machine;
    int next;      /* a mode's next race (0: its first, behind the demo) */
    int out;       /* asked and not yet cut to */
    int handed;    /* the shown race has come to the phase change that starts it */
    int carried;   /* the mode's carry was taken at the cut: laid in by the new instance */
    uint64_t clock;   /* the console's clock at the cut */
    int clocked;
} s_ask;

extern int app_demo_on;
extern int app_direct_done;
int app_step_demo_running(void);
void app_step_demo_set(int on);
int app_menu_racing(void);
void app_menu_race_fresh(void);
void app_menu_race_shown(int racing);
void app_fresh_put_game(void);
const uint8_t *app_direct_demo_window(void);
void app_direct_menu_race(void);
uint64_t app_frame_number(void);
int app_direct_solo_behind(void);
int app_direct_solo_drop(void);
void app_time_set(uint64_t ticks);          /* app_os.c */
uint64_t app_races_shown_time(void);        /* app_races.c: the shown race's clock when it last ran */

static int16_t w16(uint32_t at) { return (int16_t)app_r16(at); }
static void to(int state)
{
    app_say("%s: %s -> %s at frame %llu (mode %d, asked %d)", s_mode ? s_mode->name : "solo", s_names[s_state],
            s_names[state], (unsigned long long)app_frame_number(), w16(MODE), w16(MODE_ASKED));
    s_state = state;
}

int app_solo_ask(const app_solo_mode *m, uint32_t course, uint32_t machine)
{
    if (s_visit || s_state != IDLE || !m || !app_demo_on || app_menu_racing() || !app_step_demo_running() || sim_demo_ending() ||
        !app_direct_demo_window())
        return -1;
    s_mode = m, s_course = course, s_machine = machine;
    s_begun = 0, s_is_next = 0, s_next_asked = 0, s_behind = 0;
    s_back = NULL, s_visit = m;
    app_seam_ask(m->seam);   /* (the start's line: app_seam.h) */
    app_races_drop();   /* (no background race beside a race set up in the shown one's place: app_races.h) */
    void app_direct_hand_back(const char *why);   /* app_direct.c: the one exception, said */
    app_direct_hand_back("a Solo mode set up in the title's place (app_solo_ask: a plain game)");   /* (as for a race from the menu the old way) */
    to(ASKED);
    return 0;
}

int app_solo_ask_behind(const app_solo_mode *m, uint32_t course, uint32_t machine)
{
    if (s_visit || s_state != IDLE || !m || !app_demo_on || app_menu_racing() || !app_step_demo_running() || sim_demo_ending() ||
        !app_direct_demo_window())
        return -1;
    if (!app_direct_solo_behind())
        return app_solo_ask(m, course, machine);   /* (no second race now: the demo hands back, as before) */
    memset(&s_ask, 0, sizeof s_ask);
    s_ask.mode = m, s_ask.course = course, s_ask.machine = machine, s_ask.out = 1;
    s_back = NULL, s_visit = m;
    app_seam_ask(m->seam);   /* (the start's line: app_seam.h) */
    app_say("%s: asked at frame %llu: its race in an instance of its own, set up behind the demo", m->name,
            (unsigned long long)app_frame_number());
    return 0;
}

int app_solo_next(uint32_t course)
{
    if (!s_visit || s_state != RACING || s_next_asked || app_race_background || s_ask.out)
        return -1;
    if (!app_direct_solo_behind())
        return -1;
    s_next_asked = 1;
    memset(&s_ask, 0, sizeof s_ask);
    s_ask.mode = s_mode, s_ask.course = course, s_ask.machine = s_machine, s_ask.next = 1, s_ask.out = 1;
    app_say("%s: frame %llu: the next race (course %u) in an instance of its own, set up behind this one", s_mode->name,
            (unsigned long long)app_frame_number(), course);
    return 0;
}
int app_solo_next_out(void) { return s_ask.out && s_ask.next; }
int app_solo_is_next(void) { return s_is_next; }

/* app_direct.c, the race behind the shown one at its title request (its own call, in its arena): the visit's step 2,
 * with nothing to put back (a boot's own state; the window is main()'s for the demo: app_races.c background_main). The
 * console's clock is the shown race's from here (and again at the cut) */
int app_solo_enter(void)
{
    if (!s_ask.out || !s_ask.mode)
        return 0;
    s_mode = s_ask.mode, s_course = s_ask.course, s_machine = s_ask.machine, s_is_next = s_ask.next;
    s_begun = 0, s_next_asked = 0, s_cpu = 0, s_behind = 0;
    app_say("%s: this instance's clock %llu is the shown race's from here: %llu", s_mode->name, (unsigned long long)app_time(),
            (unsigned long long)app_races_shown_time());
    app_time_set(app_races_shown_time());
    app_w32(SIM_IMG_MODE, 0);
    app_w32(CTL(0x74), 0);
    app_w32(CTL(0x78), 0);
    app_w32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE, s_course);
    app_w32(SIM_IMG_RACE + SIM_IMG_RACE_MACHINE0, s_machine);
    app_w32(SIM_IMG_RACE + SIM_IMG_RACE_OPPONENTS, s_mode->opponents);
    app_w32(SIM_IMG_RACE + SIM_IMG_RACE_LAPS, 3);
    to(TITLE);
    return 1;
}
/* ... its set-up was refused (it could not be entered): 1 the shown race is the visit's and goes on (a cup's next race:
 * the game's own way, in this instance); 0 the visit is over before it began (the demo goes on) */
int app_solo_refused(void)
{
    const int next = s_ask.next;
    app_say("%s: the race in an instance of its own was refused%s", s_ask.mode ? s_ask.mode->name : "solo",
            next ? ": the next race in this instance, the game's own way" : "");
    memset(&s_ask, 0, sizeof s_ask);
    if (!next)
        s_visit = NULL;
    return next;
}
/* ... the shown race's word, each frame: the race behind may be cut to */
int app_solo_cut_ok(void)
{
    if (!s_ask.out)
        return 0;
    if (!s_ask.next)
        return 1;   /* (the mode's first race: as soon as it waits) */
    /* (a save of the shown race's still being written ends first: its game data is the next race's) */
    return s_ask.handed && (((fn_r)sim_fn_host(TEXT(0xB7C00)))() & 0xFFu) == 0;
}
/* ... the cut, the old race (the demo, or the mode's race before) still the running one: what the mode keeps from race
 * to race is taken here, and the console's clock */
const char *app_solo_cut(void)
{
    static char what[48];
    const app_solo_mode *m = s_ask.mode;
    if (s_ask.next && s_ask.handed && m->carry) {
        m->carry(1);
        s_ask.carried = 1;
    }
    s_ask.clock = app_time(), s_ask.clocked = 1;
    s_ask.out = 0, s_ask.handed = 0;
    snprintf(what, sizeof what, "the %s race", m->seam);
    return what;
}

/* The game's phase machine (fn_1_36B10, app-sites.tsv): a phase's exit has run, the next one's init has not. 1: the init
 * and this frame's update are not run (the race is handed over and this instance stands). */
int app_phase_site(int from, int next)
{
    if (s_state != RACING || !s_mode)
        return 0;
    if (!s_begun || s_behind) {
        /* this instance's race begins. Behind the shown race: it waits here until it is shown (the cut), or where the
         * mode says (behind: a later site, the phases before it run behind, seen and heard by nobody) */
        const int first = !s_begun;
        s_begun = 1;
        s_behind = 0;
        if (app_race_background && s_mode->behind && !s_mode->behind(from, next)) {
            s_behind = 1;
            if (first)
                app_say("%s: MD_GAME has started behind the shown race (phase 0x%X next): it runs on behind to the site "
                        "the mode waits at", s_mode->name, (unsigned)next);
            return 0;
        }
        if (app_race_background) {
            app_say("%s: MD_GAME has started behind the shown race (phase 0x%X%s next): it waits before that phase's "
                    "init", s_mode->name, (unsigned)next, first ? "" : ", after the phases the mode ran behind");
            app_races_hold_first();
            if (s_ask.clocked)
                app_time_set(s_ask.clock), s_ask.clocked = 0;
            if (s_ask.carried) {
                s_ask.carried = 0;
                s_mode->carry(0);
            }
            app_say("%s: frame %llu: this race is the shown one from its phase 0x%X's init", s_mode->name,
                    (unsigned long long)app_frame_number(), (unsigned)next);
        }
        return 0;
    }
    if (!s_mode->next_phase || !s_mode->next_phase(from, next))
        return 0;
    if (!s_ask.out || !s_ask.next) {
        app_say("%s: frame %llu: no instance of its own for the next race: it starts in this one, the game's own way",
                s_mode->name, (unsigned long long)app_frame_number());
        s_next_asked = 0;
        return 0;
    }
    s_ask.handed = 1;
    to(HANDOVER);
    /* (the next race's start is its row's, app_direct.c THE ONE START: the world change from this hand-over, the cut at a
     * frame's end while this race stands; only where no world change can be drawn, Classic or a headless run, the cut
     * right here, in this frame, as before: no frame added or lost against the game's own flow) */
    if (!app_sceneload_wanted() && app_solo_cut_ok() && app_races_ready()) {
        app_races_want_cut(2);
        app_races_cut();   /* (the next race runs on from its site; this one never again) */
    }
    if (app_sceneload_wanted())
        app_say("%s: frame %llu: the next race's start is a world change from this hand-over: this one stands until its cut",
                s_mode->name, (unsigned long long)app_frame_number());
    else
        app_say("%s: frame %llu: the next race's instance is not ready (%s): this one stands until it is", s_mode->name,
                (unsigned long long)app_frame_number(), app_races_ready() ? "a save is being written" : "still setting up");
    return 1;
}

const app_solo_mode *app_solo_now(void) { return s_visit; }
int app_solo_active(void) { return s_visit != NULL; }
int app_solo_hold(void)
{
    return s_state == LOADING || s_state == TITLE || s_state == SETUP || s_state == ENDING || s_state == SAVING ||
           s_state == HANDOVER;
}
const app_solo_mode *app_solo_back(void)
{
    const app_solo_mode *b = s_back;
    s_back = NULL;
    return b;
}

void app_solo_ports(uint32_t humans)
{
    const uint32_t profile = ((fn_r)sim_fn_host(TEXT(0x36AD0)))();
    uint8_t *e = app_g(ENTRIES);
    /* the ports without a player have no machine, -1, as sel's machine select leaves them (fn_10_B2C8): the setting
     * screen loads a pilot for every port with one (archive.c fn_1_12D404), and the demo's leave three in the race heap */
    for (uint32_t p = humans; p < 4; p++)
        app_w16(MENU + 32 * p + 0xE, 0xFFFF);
    /* the humans' count in the select state's flags, as sel's machine select sets it from M+0x4 (fn_10_BD64): 0x20000000
     * one human, 0x40000 two, neither three or four. The machine setting screen (Grand Prix's before each race, a
     * retire's or a pause's Settings) picks its layout by them (archive.c fn_1_12B120, custom_memcard.c fn_1_132774):
     * without them a lone player got the four-player split, a quarter-size panel in the top-left corner (2026-11-18) */
    uint32_t flags = app_r32(MENU + 0x94);
    if (humans <= 1)
        flags |= 0x20000000u;
    else {
        flags &= ~0x20000000u;
        flags = humans == 2 ? flags | 0x40000u : flags & ~0x40000u;
    }
    app_w32(MENU + 0x94, flags);
    for (uint32_t p = 0; p < 4; p++) {
        uint8_t *x = e + 12 * p;
        const uint32_t m = MENU + 32 * p;
        x[0] = 0;
        x[5] = 0;
        x[1] = app_solo_machine_entry(p);   /* (fn_10_D2C's: a garage machine's by its profile, 50 + port) */
        x[2] = app_g(m + 0x14)[0];
        x[3] = app_g(profile + 0x81C0 * p + 7)[0];
        x[4] = app_g(profile + 0x81C0 * p + 8)[0];
        memcpy(x + 6, "AV  ", 4);
        x[10] = 0x20;
        x[11] = app_g(MENU + p + 0x9F)[0];
    }
    ((fn_ports)sim_fn_host(TEXT(0x3EC88)))(humans, e);
}

/* app_direct.c's title request, in place of its set-up (after the heap, the title's sound start and the save's
 * defaults): 1 when the title request is this visit's (the card task started; the request held until it ends) */
int app_solo_title(void)
{
    if (s_state != TITLE)
        return 0;
    /* the main page's Stats, as every offline race's (owner 2026-11-17: Time Attack and Grand Prix too): laid over the
     * disc's car data as the demo's is (app_direct.c app_demo_pack), before the mode's own set-up loads the machines */
    void app_demo_pack(int at_set_up);
    app_demo_pack(1);
    if (((fn_r)sim_fn_host(TEXT(0xB7C00)))() != 0)
        app_say("%s: a card task of the game's runs at the title request: its end first", s_mode->name);
    else {
        memset(app_g(LOAD_ARGS), 0, 0x24);
        *app_g(LOAD_ARGS) = 1;                  /* unk0 1: the game data */
        app_w32(LOAD_ARGS + 0x4, 0x104);
        app_w32(LOAD_ARGS + 0xC, GAME_DATA);
        ((fn_load)sim_fn_host(TEXT(0xAA6D8)))(2, 0, app_g(LOAD_ARGS));
    }
    s_loading = 0;
    to(LOADING);
    return 1;
}

/* once a frame, first in the mode machine's frame (app_direct.c app_mode_hook): 1 when the visit has the frame */
int app_solo_frame(void)
{
    int16_t mode = w16(MODE), asked = w16(MODE_ASKED);
    switch (s_state) {
    case IDLE:
        return 0;
    case ASKED: {
        /* the demo's race has handed back and exited: the mode in the title's place */
        if (asked != MD_TITLE || mode != -1)
            return 0;
        app_menu_race_fresh();   /* the Garage's models given back first (the boot's state forgets them) */
        app_fresh_put_game();    /* the race from the boot's state (app_fresh.c) */
        /* the data window as main() left it, the image off: a plain game (no MODE word, no session, not running); the
         * race block says the course, so the title request names it and compiles its pipelines first */
        memcpy(app_g(SIM_ARENA_WINDOW), app_direct_demo_window(), SIM_ARENA_WINDOW_SIZE);
        app_w32(SIM_IMG_MODE, 0);
        app_w32(CTL(0x74), 0);
        app_w32(CTL(0x78), 0);
        app_w32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE, s_course);
        app_w32(SIM_IMG_RACE + SIM_IMG_RACE_MACHINE0, s_machine);
        app_w32(SIM_IMG_RACE + SIM_IMG_RACE_OPPONENTS, s_mode->opponents);
        app_w32(SIM_IMG_RACE + SIM_IMG_RACE_LAPS, 3);
        sim_demo_begin();        /* the demo's hand-back is answered */
        app_demo_on = 0;
        {
            extern SIM_INST int app_intro_skipped;   /* app_direct.c: Options' Skip course intro, this race's own */
            int app_intro_setting(void);
            app_intro_skipped = app_intro_setting();
        }
        app_step_demo_set(0);
        app_menu_race_shown(1);
        app_seam_new_race();
        app_direct_done = 0;     /* app_direct.c's title request next, its set-up this visit's (app_solo_title) */
        to(TITLE);
        return 0;
    }
    case TITLE:
        return 0;                /* (app_direct.c's title request comes in this frame) */
    case LOADING: {
        /* (bounded: a card task that never ends leaves the game's new save's data, said) */
        const int busy = ((fn_r)sim_fn_host(TEXT(0xB7C00)))() != 0;
        if (busy && ++s_loading < LOAD_FIELDS)
            return 1;
        const int32_t result = busy ? -1 : (int32_t)((fn_r)sim_fn_host(TEXT(0xB7C5C)))();
        app_say("%s: the card task %s after %u fields", s_mode->name, busy ? "has not ended" : "ended", s_loading);
        if (result == 0) {
            ((fn_v)sim_fn_host(TEXT(0xC34F0)))();
            app_say("%s: the player's save is the game's data (its records, options and progression)", s_mode->name);
        } else
            app_say("%s: the save did not load (the card task's result %d): the game's new save's data, and its "
                    "save after the race may refuse", s_mode->name, result);
        to(SETUP);
    }
        /* fall through */
    case SETUP:
        if (!s_mode->set_up())
            return 1;
        /* this race's game data is the player's save, loaded above by the game's card code: the game's own save after
         * the results runs (app_card.c "The game's save after a race's results") */
        app_card_race_saves(1);
        app_w16(MODE_ASKED, MD_GAME);
        if (!app_race_background)
            app_direct_menu_race();   /* the way back is a race of the menu's (app_direct.c next_race; behind the
                                       * shown race: at its cut, race_shown) */
        to(RACING);
        return 1;
    case RACING:
        if (mode == MD_GAME) {
            if (s_mode->racing)
                s_mode->racing(0);
            return 0;
        }
        if (mode != -1 || asked == -1)
            return 0;
        if (asked != MD_TITLE && asked != MD_SELECT && s_mode->ending) {
            to(ENDING);
            return app_solo_frame();
        }
        break;
    case ENDING: {
        const int r = s_mode->ending(asked);
        if (r == APP_SOLO_RUN) {
            /* the game's mode machine starts the mode asked (its heap, its module from the disc, its _prolog) in this
             * frame's mode machine and runs it; the visit watches for its exit */
            s_own = w16(MODE_ASKED), s_own_seen = 0;   /* (the mode asked now: `ending` may have asked another) */
            to(OWN);
            return 0;
        }
        if (r)
            return 1;
        mode = w16(MODE), asked = w16(MODE_ASKED);
        break;
    }
    case OWN:
        if (mode == s_own) {
            if (!s_own_seen)
                app_say("%s: the game's mode %d runs (frame %llu)", s_mode->name, s_own,
                        (unsigned long long)app_frame_number());
            s_own_seen = 1;
            if (s_mode->racing)
                s_mode->racing(0);   /* (the mode's log lines: it tells MD_GAME's frames from this mode's by the mode word) */
            return 0;
        }
        if (!s_own_seen || mode != -1 || asked == -1)
            return 0;
        /* that mode has exited and asks for the next: the mode's again (the title's request too: its log) */
        app_say("%s: the game's mode %d has exited asking for mode %d (frame %llu)", s_mode->name, s_own, asked,
                (unsigned long long)app_frame_number());
        to(ENDING);
        return app_solo_frame();
    case SAVING:
        break;
    case HANDOVER:
        /* (the next race's instance was not ready at the phase change: the cut comes at a frame's end, app_direct.c) */
        if (!s_ask.out)
            app_fail("%s: this race handed over to a next race that is gone", s_mode->name);
        return 1;
    }
    /* MD_GAME has exited: the title asked for (Quit, the mode's end), or the select screen (taken as the title's) */
    if (mode != -1 || (asked != MD_TITLE && asked != MD_SELECT))
        return 0;
    /* a card task of the game's still running (a save) ends before the race's arena goes (app_card.c), bounded */
    if (((fn_r)sim_fn_host(TEXT(0xB7C00)))() & 0xFFu) {
        if (s_state != SAVING)
            s_loading = 0, to(SAVING);
        if (++s_loading < LOAD_FIELDS)
            return 1;
        app_say("%s: the game's card task has not ended after %u fields: the hand-back goes on", s_mode->name, s_loading);
    } else if (s_state == SAVING)
        app_say("%s: the game's card task ended after %u fields", s_mode->name, s_loading);
    if (app_direct_solo_drop())
        return 1;   /* (the mode's next race, asked and never started: let go before the demo is back) */
    memset(&s_ask, 0, sizeof s_ask);
    if (s_mode->racing)
        s_mode->racing(1);
    if (asked == MD_SELECT)
        app_w16(MODE_ASKED, MD_TITLE);
    app_say("%s: the game asks for %s: the demo again, our menu on the mode's page", s_mode->name,
            asked == MD_SELECT ? "its select screen (taken as the title)" : "the title");
    s_back = s_mode, s_visit = NULL;
    to(IDLE);
    return 0;   /* (app_direct.c's title request: the demo again, next_race) */
}

void app_solo_hold_back_others(void)
{
    if (!sim_img_machine_n())
        return;
    const float cap = 0.5f * sim_gf(sim_img_machine(0) + 0x17C);
    for (uint32_t i = 1; i < sim_img_machine_n(); i++) {
        const uint32_t o = sim_img_machine(i);
        const float v = sim_gf(o + 0x17C);
        if (v > cap && v > 0.0f) {
            const float f = cap > 0.0f ? cap / v : 0.0f;
            for (int k = 0; k < 3; k++)
                sim_sf(o + 0x94 + 4 * (uint32_t)k, sim_gf(o + 0x94 + 4 * (uint32_t)k) * f);
            sim_sf(o + 0x17C, v * f);
        }
    }
}

void app_solo_cpu_drives(int phase)
{
    if (phase != PHASE_RACE || !sim_img_machine_n()) {
        if (s_cpu == 1 && phase == 0x2B && sim_img_machine_n()) {
            /* seat 0 retired while the CPU drove it: the machine given back on the retire's screen, the finish's
             * hand-over's way (below) and the game's own give-back (fn_1_8DAB4: the flag, the record, the driver's
             * task, with the simulation's manager current as the game kills it), so the race again (Retry, or
             * Settings in an instance of its own with the cars carried) starts with seat 0 a player's in either flow */
            const uint32_t m = sim_img_machine(0);
            app_g(m + 0x474)[0] = 0xFF;
            app_g(BSS(0x6D868))[0] = (uint8_t)app_r16(m + 4);
            uint32_t (*const set_manager)(uint32_t) = (uint32_t (*)(uint32_t))sim_fn_host(TEXT(0x435C));
            const uint32_t manager = set_manager(app_r32(BSS(0x25B88)));
            ((void (*)(void))sim_fn_host(TEXT(0x8DAB4)))();
            set_manager(manager);
            app_say("%s: seat 0 has retired; the CPU driver's machine given back (fn_1_8DAB4): flags %08X", s_mode ? s_mode->name : "solo",
                    app_r32(m));
        }
        s_cpu = 0;   /* (each race of a Grand Prix, a retire's race again: given again at its GO) */
        return;
    }
    const uint32_t m = sim_img_machine(0);
    if (s_cpu == 0) {
        s_cpu = 1;
        /* (seat 0 is port 0's player in a Solo mode: app_solo_ports(1). A Grand Prix's next race keeps the machine
         * of the race before, its byte -1 from that finish) */
        const uint8_t port = app_g(m + 0x474)[0] == 0xFF ? 0 : app_g(m + 0x474)[0], kept = app_g(BSS(0x6D868))[0];
        /* fn_1_8D894 allocates the CPU's 0x88-byte record from the CURRENT heap and keeps it until the cars' teardown
         * (fn_1_854D4, at the game's end). The game's CPUs get theirs at the cars' set-up with the cars' heap current
         * (.bss 0x262F8, fn_1_3F8C0: game.c's fn_80008E84 around fn_1_83070); a player's machine never gets one (the
         * only other caller, fn_1_83858, is a debug hand-over behind .bss 0x6D820 and pad bit 0x400). So the test's
         * record is made in the cars' heap, as the CPUs' are, and the main heap holds what a player's run holds */
        if (!(app_r32(m) & 0x04000000u)) {
            /* ... and its driver's task (fn_1_3F8C) in the simulation's task manager, made current for the call as the
             * game makes it for its own hand-over and give-back (game.c: fn_1_435C(.bss 0x25B88) before fn_1_8D988 and
             * fn_1_8DAB4). From the mode hook the current manager is whichever the frame before left: the task was made
             * there, ran out of the CPUs' order, and the give-back's kill (fn_1_426C, by its number in the simulation's
             * manager) never found it, so in a cup it drove on through the next race's screens and a second one was made
             * at the next GO */
            uint32_t (*const set_heap)(uint32_t) = (uint32_t (*)(uint32_t))sim_fn_host(0x80008E84u);
            uint32_t (*const set_manager)(uint32_t) = (uint32_t (*)(uint32_t))sim_fn_host(TEXT(0x435C));
            const uint32_t was = set_heap(app_r32(BSS(0x262F8)));
            const uint32_t manager = set_manager(app_r32(BSS(0x25B88)));
            ((void (*)(void *))sim_fn_host(TEXT(0x8D894)))(app_g(m));
            set_manager(manager);
            set_heap(was);
        }
        app_g(m + 0x474)[0] = port, app_g(BSS(0x6D868))[0] = kept;
        app_say("%s: the game's CPU driver drives seat 0 from race clock %u (a test): its record %08X in heap %u (the cars'), "
                "the debug hand-over's switch .bss 0x6D820 = %u", s_mode ? s_mode->name : "solo", app_r32(BSS(0x3C30) + 0x1474),
                app_r32(m + 0x484), app_r32(BSS(0x262F8)), app_g(BSS(0x6D820))[0]);
    } else if (s_cpu == 1 && (app_r32(m) & SIM_IMG_MACHINE_FLAG_FINISHED)) {
        s_cpu = 2;
        /* ... and port 0's machine in the hand-overs' list (.bss 0x6D868), as the finish's own hand-over records it
         * (fn_1_8D988; it passes over a machine the CPU drives already): the game then gives the machine back as it
         * does a player's (fn_1_8DAB4, at the results' exit and at each race start: the flag, the record, the driver's
         * task), and the next race of a cup starts with seat 0 a player's again, in this instance or a new one */
        app_g(m + 0x474)[0] = 0xFF;
        app_g(BSS(0x6D868))[0] = (uint8_t)app_r16(m + 4);
        app_say("%s: seat 0 has finished; its port byte and the hand-overs' list as the finish's hand-over leaves them",
                s_mode ? s_mode->name : "solo");
    }
}
