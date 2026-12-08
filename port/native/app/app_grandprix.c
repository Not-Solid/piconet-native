/* app_grandprix.c: Solo's GRAND PRIX, the game's own Grand Prix (race type 1) as a plain game: five races of the cup
 * against 29 CPUs, the course intro and the machine setting before each, the game's results and standings, its spare
 * machines, retry and quit, GAME OVER (README.md, "Grand Prix").
 *
 * The visit is app_solo.c's (the demo hands back; at the title request the boot's state, a plain game, the player's
 * save loaded; the way back to our page). This file gives:
 *   - the set-up, sel.rel's for Grand Prix (fn_10_D2C's type 1, fn_10_4568): the menu state (entry 1, one human, 30
 *     racers as fn_10_A25C leaves them for one human, the class +8 and its copy +0xA, the cup +0x8C, the machine, its
 *     colour, the setting slider), the lineup and the machine preload (fn_1_34E08: the CPUs are the game's own draw),
 *     the picture group 0x8B (sel's _epilog frees 0xA1), no rule flags, the race type 1, the setup block (3 laps,
 *     the cup, back to the title as every native race, 30 racers) and port 0's entry. MD_GAME's start (fn_1_36330)
 *     does the rest: race 1 of the cup, the spare machines by class, phase 0x25 (the course intro). Each race of the
 *     cup, and the race again after a retire's Settings, runs in a race instance of its own with the cup's state
 *     carried (gp_carry, gp_behind; app_solo.c "Each race its own instance"), so no course is loaded in place; the
 *     race-over test, the rule hook and the race callback are the game's own (no image routine in a plain game);
 *   - the end of the cup: "finish" on the last race's results asks for mode 14, the winner's ceremony (fze.winning.rel,
 *     module 15), which the game's own mode machine runs (gp_ending: APP_SOLO_RUN): its heap, the module read from the
 *     disc and linked (app_module.c), its _prolog (two heaps, fn_1_479F0(14), resource groups 0x8C and 0xBB, the podium
 *     scene, the autosave request fn_1_C2454), its frames (the podium, its camera and lights, the reward messages
 *     fn_1_3FDA8 -> fn_1_2D524: the tickets added to the save's total, the item or unlock won; the autosave polled by
 *     fn_15_DD8 through fn_1_C24A4) and its exit chooser fn_15_B90: the human first (and its bss +0x3E == 0) asks for
 *     mode 16, the interview, else the mode in S+0x190 (R+7: the title's, which the visit takes: the demo again, our
 *     menu on the GRAND PRIX page);
 *   - the winner's interview, mode 16 (fze.interview.rel, module 17), run by the game's mode machine as the ceremony
 *     (gp_ending: APP_SOLO_RUN): its scene, the questions (A picks one), the reward messages (fn_1_3FDA8: the tickets
 *     into the save, the part or item won, the Diamond cup's and the Master class's banners, fn_1_FA088 / fn_1_FA004),
 *     its autosave (fn_1_C2454) and its exit fn_17_6C8: the title's, or for the Master class the pilot's ending movie
 *     (mode 8). The movie is not in the program: ONE marked stand-in (gp_ending, "THE ENDING MOVIE'S STAND-IN") writes
 *     the state the movie leaves at its end and the interview runs again, the game's own, to the title's.
 *   The reward block (.bss 0x5138) and the save's fields are logged before the ceremony, before and after the
 *   interview (save_log), and once the next visit has loaded the save.
 * Tests: APP_GP_LOG=1 a line each second; APP_GP_TEST (test runs only, off by default), words joined with commas:
 * "drive" (or APP_TA_AI_DRIVES=1, Time Attack's name) hands seat 0 to the game's own CPU driver at each race's GO
 * (app_solo.c app_solo_cpu_drives: fn_1_8D894 with the port kept, the finish's count and rewards go by the port), so a
 * race finishes with nothing at the pad; "out=N" holds seat 0's energy at 0 from 10 s into race N of the cup until a hit retires it (the race's own
 * retire follows: fail_result, a spare machine; with "over" as well, every try of race N again, so the spare machines run
 * out and the game's GAME OVER follows); "race=N" makes race N of the cup the one after race 1 (a short run to
 * the cup's end); "laps=N" gives the cup's races N laps (the set-up's fn_1_3ED8C; 3 without it), so five races, the
 * ceremony and the interview fit one test run; "win" (implies "drive") holds the 29 other machines back: from each
 * GO, every frame, a machine faster than half seat 0's speed has its velocity (M+0x94..0x9C) and speed (M+0x17C)
 * scaled down to half seat 0's, so seat 0 passes them and comes first in every race, and the game's own standings
 * and rewards (fn_1_2CBAC) see place 0; "cleared=C:CUPS[/C:CUPS]" (C the class 0-3, CUPS digits 1 Ruby .. 5 AX, e.g.
 * cleared=2:12 for Expert's Ruby and Sapphire) marks those cups cleared at the set-up through the game's own setter
 * fn_1_FA154 (as fn_1_2CBAC does for a won cup), so that ONE more won cup meets an unlock's condition (Master: Expert's
 * first three, fn_1_40224; the Diamond cup: fn_1_4017C); it writes the test's throwaway save only. Apart from
 * cleared=, nothing of the reward block or the save is touched by a test. "inplace": no instance of its own for a
 * next race (the game's own way: every race of the cup in the first race's instance; the reference a cup's carried
 * state is compared against); "late": the next race's instance asked only at the phase change that starts it, so the
 * race before stands until it is ready (the cut at a frame's end).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_paths.h"
#include "app_races.h"
#include "app_rt.h"
#include "app_solo.h"
#include "app_solo_machine.h"
#include "gfx.h"
#include "sim_arena.h"
#include "sim_facts.h"
#include "sim_image.h"
#include "sim_inst.h"

#define BSS(x) (SIM_MAIN_REL + SIM_REL_BSS + (uint32_t)(x))
#define TEXT(x) (SIM_MAIN_REL + SIM_REL_TEXT + (uint32_t)(x))
#define MODE_ASKED BSS(0x968)         /* the mode asked for (-1: none) */
#define MENU BSS(0x8B3A0)             /* the select screens' state */
#define R BSS(0x3C30)                 /* the race block */
#define PHASE BSS(0x3C2A)             /* the race's phase (G+0x2A) */
#define REWARDS BSS(0x5138)           /* the reward block: +0 the tickets the reward message adds */
#define GAME BSS(0x7F0C0)             /* the save's game data (spline.c's functions) */
#define COURSE_PATH BSS(0x84420)      /* the options record's address (the cups cleared at +3 + class) */
#define R_SIZE 0x14BCu                /* the race block's bytes (.bss 0x3C30 .. 0x50EC) */
#define R_RACE 0xA7u                  /* the race of the cup, 0-4 (fn_1_36330: 0; race_result's exit counts on) */
#define R_SPARES 0x13F6u              /* the spare machines (fn_1_36330: by class; retry, settings, the 5-KO bonus) */
#define R_ORDER 0xEu                  /* 30 bytes: the race's grid order (rewritten at each race start, fn_1_85934) */
#define R_STANDINGS 0x1394u           /* 30 bytes: the standings' order (fn_1_3F2A0) */
#define R_SEATS 0xD4u                 /* 30 seats' cup records of 0xA0: +0 the car (a pointer, the instance's own) */
#define R_SEAT_SIZE 0xA0u
#define GAME_SIZE 0x5360u             /* the game data's bytes (what the card task writes) */
#define CARD_IMAGE BSS(0x718E0)       /* the save's card image: the game data encoded at +0x1C0, the ports' records */
#define CARD_IMAGE_SIZE 0x59E8u
#define LINEUP BSS(0x26B5C)           /* 30 bytes: the cup's machines by seat, drawn once a cup (fn_1_34E08 -> fn_1_34AC0) */
#define COLOURS BSS(0x523C)           /* the humans' colour bits (fn_1_3EC88; the setting screen's exit, fn_1_38CF4) */
#define GENERATOR 0x801A63C0u         /* the executable's generator (the lineup's draw; each race's seed, fn_1_30054) */
#define FRAME_COUNT 0x801A66A0u       /* the executable's frame count, read by the race (stcoli.c fn_1_29A0C, phys.c) */
#define EFFECT_GENERATOR SIM_DATA(0x1D628)   /* avline.c fn_1_584AC's generator: runs on from race to race */
#define CAR_GENERATOR SIM_DATA(0x277F0)      /* car.c fn_1_92554's generator: runs on from race to race */
#define CAR_STATES BSS(0x6D83C)       /* the car states: +0 their address (0x440 each), +0xE how many (car.c fn_1_868C0) */
#define CAR_STATE_SIZE 0x440u
#define CARS BSS(0x6D838)             /* the cars' block's address (30 x 0x620; car.c fn_1_864E8) */
#define OS_HEAP_TABLE 0x801A6744u     /* OSAlloc's heap table: 12 bytes a heap (size, free cells, allocated cells) */
#define STAGE_HEAP 2                  /* the course's heap (current during a course's load) */
#define RESULTS BSS(0x8E518)          /* the results screen's control: +0xC its state (GameResultCtrl; 9 its save, 10 its menu) */
#define MD_TITLE 10
#define MD_WINNING 14                 /* fze.winning.rel, the ceremony */
#define MD_INTERVIEW 16               /* fze.interview.rel, the winner's interview */
#define MD_MOVIE 8                    /* fze.movie.rel, the Master class's ending movie (not in the program) */
#define TYPE_GRAND_PRIX 1
#define PHASE_INTRO 0x25             /* the course intro (fn_1_382C4, fn_1_384E8) */
#define PHASE_SETTING 0x26           /* the machine setting (fn_1_3867C, fn_1_38BBC, its exit fn_1_38CF4) */
#define PHASE_RACE 0x29
#define PHASE_RESULT 0x2A
#define PHASE_RETIRE 0x2B            /* a retire's screen: Retry, Settings, Quit (fn_1_33A20) */
#define SETTINGS_ASKED (BSS(0x25CD0) + 0x1A0)   /* the retire's Settings chosen (fn_1_33A20 0x20; fn_1_30054 clears it) */
#define PHASE_FROM SIM_DATA(0x5B86)  /* the phase machine's last phase, s16 (fn_1_36B10: the phase the next is entered from) */
#define INTRO_STATE BSS(0x26C28)     /* the course intro's state (fn_1_384E8: 0 waits for A, 2 A pressed, 1 its fade) */

typedef void (*fn_v)(void);
typedef void (*fn_u)(uint32_t);
typedef uint32_t (*fn_r)(void);
typedef int32_t (*fn_rr)(int32_t, int32_t);
typedef void (*fn_setup)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);

static uint32_t s_cup, s_class;
static uint32_t s_cup_seed;           /* the generator's word at the cup's set-up: the lineup's draw (gp_set_up) */
static int s_settings;                /* the next instance asked is the race again after a retire's Settings (gp_behind) */
/* each race instance's own (sim_inst.h: the shown race and the next one behind it each log their own) */
static SIM_INST int s_phase_seen = -1, s_race_seen = -1, s_spares_seen = -1, s_paused_seen;
static int s_test_out_done;           /* (out=N: the cup's, across its instances: one retire, or each try with "over") */
static int s_test = -1, s_test_drive, s_test_out, s_test_race, s_test_laps, s_test_win, s_test_over, s_test_inplace, s_test_late;
static uint8_t s_test_cleared[4];     /* cleared=: the cups (bit 0 Ruby .. bit 4 AX) to mark cleared, by class */
static SIM_INST int s_ceremony;       /* the ceremony has been let run (gp_ending) */
static SIM_INST int s_machine_seen;   /* this race of the cup has logged seat 0's machine */
static SIM_INST int s_interview;      /* 1 the interview let run, 2 it has exited, 3 again after the movie's stand-in */
/* The cup's state, carried from one race's instance into the next (gp_carry): bytes in the game's own layout */
static struct {
    uint8_t r[R_SIZE];                /* the race block as the race that is over left it (what of it is laid: gp_carry) */
    uint8_t game[GAME_SIZE];          /* the game data */
    uint8_t card[CARD_IMAGE_SIZE];    /* the save's card image */
    uint8_t lineup[30];
    uint32_t generator, frame_count, effect_generator, car_generator;
    uint16_t phase_from;
} s_carry;
/* the cars' objects as the race before left them (gp_carry, cars_cells): the game heap's cells from the cars' block
 * through the car states' block, their addresses and sizes, and their bytes past each cell's 0x20-byte header (in host
 * memory) */
#define CARS_CELLS 512u
static struct {
    uint32_t cell[CARS_CELLS], size[CARS_CELLS], n;
    uint8_t *bytes;
    size_t len;
} s_cars;

uint64_t app_frame_number(void);
void menu_show_grandprix(void);    /* menu_grandprix.h: our menu on the GRAND PRIX page */
static int gp_set_up(void);
static void gp_racing(int end);
static void test_words(void);
static void save_log(const char *when);
static void heap_log(const char *when);
static void standings_log(const char *when);
static int gp_ending(int16_t asked);
static int gp_next_phase(int from, int to);
static void gp_carry(int take);
static int gp_behind(int from, int next);
static const app_solo_mode s_gp = {"grand prix", "Grand Prix", 29, gp_set_up, gp_racing, gp_ending, menu_show_grandprix,
                                   gp_next_phase, gp_carry, gp_behind};

static int16_t w16(uint32_t at) { return (int16_t)app_r16(at); }
/* a course of a cup, from the game's own table (archive.c fn_1_12EF24: .rodata 0x8230, the row the cup, 1-5) */
static uint32_t cup_course(uint32_t cup, uint32_t race)
{
    return (uint32_t)(int16_t)((fn_rr)sim_fn_host(TEXT(0x12EF24)))((int32_t)cup, (int32_t)race);
}

/* the GRAND PRIX page's START (menu_grandprix.h): the cup (1 Ruby .. 5 AX), the class (0 Novice .. 3 Master), the
 * player's machine (a stock one or a parts machine with its colours and emblems, its setting: app_solo_machine.h, kept
 * in host memory until the set-up lays it as the machine select does) */
int app_grandprix_ask(uint32_t cup, uint32_t cls, const app_solo_build *build)
{
    if (cup < 1 || cup > 5 || cls > 3 || app_solo_machine_take(build) != 0 ||
        app_solo_ask_behind(&s_gp, cup_course(cup, 0), app_solo_machine_race_id()) != 0)
        return -1;
    s_cup = cup, s_class = cls, s_settings = 0;
    char words[160];
    app_solo_machine_words(words, sizeof words);
    app_say("grand prix: asked for: cup %u, class %u, machine %s, setting %u", cup, cls, words,
            app_solo_machine_now()->setting);
    return 0;
}

/* sel.rel's set-up for Grand Prix (fn_10_D2C type 1, fn_10_4568), as Time Attack's (app_timeattack.c) */
static int gp_set_up(void)
{
    app_w16(MENU + 0x0, 1);                     /* Grand Prix's entry */
    app_w16(MENU + 0x4, 1);                     /* one human */
    app_w16(MENU + 0x6, 30);                    /* the racers: 30 with one human (fn_10_A25C) */
    app_w16(MENU + 0x8, (uint16_t)s_class);     /* the class (fn_10_6518; fn_1_3FC9C reads it) and its copy */
    app_w16(MENU + 0xA, (uint16_t)s_class);
    app_solo_machine_lay(0);                    /* port 0's machine as the machine select leaves it (app_solo_machine.h) */
    /* a next race of the cup (its own instance, set up behind the results of the race before: app_solo.h): the setting
     * sliders as that race's setting screen left them (sel_static_disp.c: the screen starts from M+0x9F and edits it),
     * and the lineup's draw from the generator's word the cup's first set-up drew it from, so fn_1_34E08 draws and
     * preloads the cup's own 30 machines again (fn_1_34AC0 reads only the save's unlocks beside it) */
    const uint8_t *before = app_solo_is_next() ? app_races_shown_bias() : NULL;
    if (before) {
        memcpy(app_g(MENU + 0x9F), before + MENU + 0x9F, 4);
        app_w32(GENERATOR, s_cup_seed);
    } else
        s_cup_seed = app_r32(GENERATOR);
    app_w16(MENU + 0x8C, (uint16_t)s_cup);
    ((fn_v)sim_fn_host(TEXT(0x34E08)))();       /* the lineup and the machine preload */
    /* the picture group the machine select's init loads (fn_10_4568: 0x8B and 0xA1) and sel's _epilog keeps: it frees
     * 0xA1 (with 0x95, 0x9A-0x9D, 0xA2) before fn_10_D2C */
    ((fn_u)sim_fn_host(TEXT(0x47F74)))(0x8B);
    ((fn_u)sim_fn_host(TEXT(0x3FCB0)))(0);      /* no rule flags (sel's Grand Prix calls neither) */
    ((fn_u)sim_fn_host(TEXT(0x3FCD4)))(0);
    ((fn_u)sim_fn_host(TEXT(0x3EF8C)))(TYPE_GRAND_PRIX);
    /* (+7: the title's, as every native race passes it; sel passes its own, 1. Every way out of the cup asks it: Quit,
     * GAME OVER, and the ceremony's and the interview's ends through the standings' copy S+0x190) */
    if (s_test < 0)
        test_words();
    const uint32_t laps = s_test_laps > 0 && s_test_laps <= 9 ? (uint32_t)s_test_laps : 3;   /* (laps=N: a test's) */
    ((fn_setup)sim_fn_host(TEXT(0x3ED8C)))(0, laps, 1, s_cup, MD_TITLE, 30, 0);
    app_solo_ports(1);
    if (before) {
        /* the humans' colour bits as the race before left them (fn_1_38CF4 at its setting screen's exit; fn_1_3181C
         * builds the cars from them), and the draw checked against that race's lineup */
        memcpy(app_g(COLOURS), before + COLOURS, 4);
        const int same = !memcmp(app_g(LINEUP), before + LINEUP, 30);
        app_say("grand prix: a next race's set-up: the cup's lineup drawn again from the cup's word %08X: %s", s_cup_seed,
                same ? "the cup's own 30 machines" : "NOT the cup's machines (the race before's are laid; their preload is the draw's)");
        if (!same)
            memcpy(app_g(LINEUP), before + LINEUP, 30);
    }
    for (uint32_t cls = 0; cls < 4; cls++)      /* (cleared=: a test's word; the game's own setter, on a test's save) */
        for (uint32_t cup = 0; !before && cup < 5; cup++)
            if (s_test_cleared[cls] & (1u << cup)) {
                ((void (*)(uint32_t, uint32_t))sim_fn_host(TEXT(0xFA154)))(cls, cup);
                app_say("grand prix: APP_GP_TEST: cup %u of class %u marked cleared (fn_1_FA154)", cup + 1, cls);
            }
    s_phase_seen = s_race_seen = s_spares_seen = -1, s_paused_seen = 0, s_ceremony = 0, s_interview = 0;
    if (!before)
        s_test_out_done = 0;
    save_log("the player's save as loaded");
    return 1;
}

static void race_log(const char *when)
{
    app_say("grand prix: %s: race %u of the cup (course %u), phase 0x%X, spare machines %u, race type %u, race clock %u, "
            "rule word %08X", when, app_g(R + 0xA7)[0] + 1u, app_g(R + 6)[0], (unsigned)(uint16_t)w16(PHASE),
            app_g(R + 0x13F6)[0], app_g(R + 5)[0], app_r32(R + 0x1474), app_r32(R));
    static int words = -1;   /* APP_GP_LOG=words (a test's): the generators, the frame count and the clock at each line */
    if (words < 0)
        words = getenv("APP_GP_LOG") && strstr(getenv("APP_GP_LOG"), "words");
    if (words)
        app_say("grand prix: %s: frame %llu: the generator %08X, the frame count %u, the effects' generator %08X, the cars' "
                "%08X, the CPUs' %08X, the race's seed %08X, the clock %llu", when, (unsigned long long)app_frame_number(),
                app_r32(GENERATOR), app_r32(FRAME_COUNT), app_r32(EFFECT_GENERATOR), app_r32(CAR_GENERATOR),
                app_r32(SIM_DATA(0x3D230)), app_r32(BSS(0x25CD0) + 0x198), (unsigned long long)app_time());
}

/* APP_GP_TEST (tests only): "drive", "out=N", "over", "race=N", "laps=N", "win" and "cleared=..." (the header) */
static void test_words(void)
{
    s_test = 0;
    const char *t = getenv("APP_GP_TEST"), *ai = getenv("APP_TA_AI_DRIVES");
    s_test_drive = ai && *ai == '1';   /* (Time Attack's name for the same switch: app_solo.h) */
    if ((!t || !*t) && !s_test_drive)
        return;
    s_test = 1;
    if (!t)
        t = "";
    s_test_drive |= strstr(t, "drive") != NULL;
    const char *o = strstr(t, "out=");
    s_test_out = o ? atoi(o + 4) : 0;
    const char *r = strstr(t, "race=");
    s_test_race = r ? atoi(r + 5) : 0;
    const char *l = strstr(t, "laps=");
    s_test_laps = l ? atoi(l + 5) : 0;
    s_test_win = strstr(t, "win") != NULL;
    s_test_drive |= s_test_win;
    s_test_over = strstr(t, "over") != NULL;
    s_test_inplace = strstr(t, "inplace") != NULL;
    s_test_late = strstr(t, "late") != NULL;
    memset(s_test_cleared, 0, sizeof s_test_cleared);
    const char *c = strstr(t, "cleared=");
    for (c = c ? c + 8 : NULL; c && *c >= '0' && *c <= '3' && c[1] == ':'; c = *c == '/' ? c + 1 : NULL) {
        const int cls = *c - '0';
        for (c += 2; *c >= '1' && *c <= '5'; c++)
            s_test_cleared[cls] |= (uint8_t)(1u << (*c - '1'));
    }
    app_say("grand prix: APP_GP_TEST: %s (a test's switch: the game's CPU driver on seat 0, its energy at 0, a later "
            "race, the laps, the others held back)", t);
}

static void test_frame(int phase)
{
    if (s_test < 0)
        test_words();
    if (s_test_out_done < 0 && phase != PHASE_RACE)
        s_test_out_done = s_test_over ? 0 : 1;   /* (out=N: one retire; with "over" each try of race N) */
    if (s_test_drive)
        app_solo_cpu_drives(phase);   /* (app_solo.h: the game's CPU driver on seat 0 at each GO, its port kept) */
    if (!s_test || (phase != PHASE_RACE && phase != PHASE_RESULT) || !sim_img_machine_n())
        return;
    const uint32_t m = sim_img_machine(0);
    /* win: the others held back to half seat 0's speed (M+0x17C), their velocity (M+0x94..0x9C) scaled with it */
    if (s_test_win && phase == PHASE_RACE) {
        const float cap = 0.5f * sim_gf(m + 0x17C);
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
    if (s_test_race > 2 && s_test_race <= 5 && phase == PHASE_RESULT && app_g(R + 0xA7)[0] == 0) {
        app_g(R + 0xA7)[0] = (uint8_t)(s_test_race - 2);   /* (race_result's exit counts on: race N next) */
        app_say("grand prix: APP_GP_TEST: race %d of the cup after this one", s_test_race);
    }
    /* out=N: seat 0's energy held at 0 from 10 s into race N until a hit retires it (the race's own: fail_result, a
     * spare machine), at most 60 s */
    if (s_test_out && s_test_out_done <= 0 && phase == PHASE_RACE && app_g(R + 0xA7)[0] + 1 == s_test_out &&
        app_r32(R + 0x1474) >= 600) {
        if (s_test_out_done == 0)
            app_say("grand prix: APP_GP_TEST: seat 0's energy held at 0 from race clock %u of race %u",
                    app_r32(R + 0x1474), s_test_out);
        s_test_out_done = app_r32(R + 0x1474) >= 600 + 3600 ? 1 : -1;
        sim_sf(m + 0x184, 0.0f);   /* (the machine's energy) */
    }
}

/* The stage heap's free space (tests and the log: "visibly flat" from race to race): OSAlloc's own lists read from the
 * game's memory (the heap table's entry: size, free cells, allocated cells; a cell: prev, next, size). Reads only:
 * nothing is called, nothing is written, no host address reaches the game's memory. */
static void heap_log(const char *when)
{
    const uint32_t table = app_r32(OS_HEAP_TABLE);
    if (table < 0x80000000u || table >= 0x81800000u - 12u * (STAGE_HEAP + 1))
        return;
    const uint32_t d = table + 12u * STAGE_HEAP;
    const int32_t size = (int32_t)app_r32(d);
    uint32_t free_bytes = 0, largest = 0, blocks = 0, used = 0, allocs = 0;
    for (int list = 0; list < 2; list++) {
        uint32_t c = app_r32(d + 4u + 4u * (uint32_t)list);
        for (uint32_t n = 0; c >= 0x80000000u && c < 0x81800000u - 12u && n < 100000u; n++, c = app_r32(c + 4)) {
            const uint32_t bytes = app_r32(c + 8);
            if (list == 0) {
                free_bytes += bytes, blocks++;
                if (bytes > largest)
                    largest = bytes;
            } else
                used += bytes, allocs++;
        }
    }
    app_say("grand prix: the stage heap at %s of race %u (course %u): %d bytes, free %u in %u block%s (the largest %u), "
            "%u allocations of %u bytes; this race's instance is race #%u", when, app_g(R + R_RACE)[0] + 1u, app_g(R + 6)[0],
            size, free_bytes, blocks, blocks == 1 ? "" : "s", largest, allocs, used, app_inst_now() >> 16);
}

/* the cup's standings as the race block holds them (tests and the log): by standing, the seat, its machine, its points
 * and its place in each race run, a hex digit each (R: retired); then a sum of every seat's cup record (its
 * bytes past the car's pointer) and of the standings' and grid's orders, to compare runs by */
static void standings_log(const char *when)
{
    char line[1200];
    unsigned k = 0;
    uint32_t sum = 2166136261u;
    for (uint32_t i = 0; i < 30; i++) {
        const uint32_t seat = app_g(R + R_STANDINGS + i)[0] < 30 ? app_g(R + R_STANDINGS + i)[0] : i;
        const uint8_t *p = app_g(R + R_SEATS + seat * R_SEAT_SIZE);
        if (k + 40 < sizeof line) {
            k += (unsigned)snprintf(line + k, sizeof line - k, "%s%u:m%u:%u:", i ? " " : "", seat, p[0x80], p[4] << 8 | p[5]);
            for (uint32_t r = 0; r < 5 && r < app_g(R + R_RACE)[0]; r++)   /* (the races run: a later one's byte is not set yet) */
                k += (unsigned)snprintf(line + k, sizeof line - k, p[0xE + r] == 0xFE ? "R" : "%X", (p[0xE + r] + 1u) & 0xFFu);
        }
    }
    for (uint32_t i = 0; i < 30; i++)
        for (uint32_t b = 4; b < R_SEAT_SIZE; b++)
            sum = (sum ^ app_g(R + R_SEATS + i * R_SEAT_SIZE + b)[0]) * 16777619u;
    for (uint32_t b = 0; b < 30; b++)
        sum = (sum ^ app_g(R + R_STANDINGS + b)[0]) * 16777619u;
    app_say("grand prix: the standings %s (race %u of the cup next, spare machines %u; seat:machine:points:places): %s", when,
            app_g(R + R_RACE)[0] + 1u, app_g(R + R_SPARES)[0], line);
    app_say("grand prix: the standings %s: the 30 cup records' sum %08X; the generator %08X, the frame count %u, the effects' "
            "generator %08X, the cars' %08X, the clock %llu", when, sum, app_r32(GENERATOR), app_r32(FRAME_COUNT),
            app_r32(EFFECT_GENERATOR), app_r32(CAR_GENERATOR), (unsigned long long)app_time());
}

/* app_solo.h next_phase: the game's phase machine goes from the results (0x2A, its exit run: the standings counted,
 * the course given back, the race of the cup counted on) to the course intro (0x25): the cup's next race starts here */
static int gp_next_phase(int from, int to)
{
    if (from != PHASE_INTRO && to == PHASE_SETTING) {
        /* a retire's Settings: the setting screen's init in the instance behind (gp_behind) */
        standings_log("at a retire's Settings");
        return !s_test_inplace && s_settings;
    }
    if (from != PHASE_RESULT || to != PHASE_INTRO)
        return 0;
    standings_log("after the results' exit");
    if (s_test_late)   /* (a test's: asked only now, so this instance stands until the next is ready: the cut at a frame's end) */
        (void)app_solo_next(cup_course(s_cup, app_g(R + R_RACE)[0]));
    return !s_test_inplace;
}

/* app_solo.h behind: where a next race's instance waits for its cut. A next race: at its first site, before the course
 * intro's init. The race again after a retire's Settings: the console goes from the retire's screen straight to the
 * setting screen, so that instance runs its own first path behind the shown race (the course intro's init with the
 * race of the cup laid, its update as an A press leaves it: the loads, the fade, the setting screen asked; its exit)
 * and waits before the setting screen's init; cut there, it shows the setting screen as the race before would */
static int gp_behind(int from, int next)
{
    if (!s_settings)
        return 1;
    if (next == PHASE_INTRO && from != PHASE_INTRO) {
        const uint8_t *shown = app_races_shown_bias();
        if (shown)
            app_g(R + R_RACE)[0] = shown[R + R_RACE];
        app_say("grand prix: a retire's Settings: this instance's course intro behind the shown race, race %u of the cup",
                app_g(R + R_RACE)[0] + 1u);
        return 0;
    }
    return from == PHASE_INTRO && next == PHASE_SETTING;
}

/* The cars' objects (gp_carry): the used cells of the OSAlloc heap that holds the cars' block, from the cars' block's
 * cell through the car states' block's, in address order (a cell: +0 prev, +4 next, +8 its size with the 0x20-byte
 * header). Reads only. 0 when the blocks are not where a race has them. */
static uint32_t cars_cells(uint32_t *cell, uint32_t *size, uint32_t max)
{
    const uint32_t table = app_r32(OS_HEAP_TABLE), lo = app_r32(CARS) - 0x20u, hi = app_r32(CAR_STATES) - 0x20u;
    if (table < 0x80000000u || table >= 0x81800000u - 12u * 16u || lo < 0x80000000u || hi < lo || hi >= 0x81800000u)
        return 0;
    for (uint32_t h = 0; h < 16; h++) {
        uint32_t n = 0, found = 0;
        for (uint32_t c = app_r32(table + 12u * h + 8u), k = 0; c >= 0x80000000u && c < 0x81800000u - 0x20u && k < 100000u;
             c = app_r32(c + 4), k++)
            if (c >= lo && c <= hi) {
                found |= (c == lo) | (c == hi) << 1;
                if (n < max)
                    cell[n] = c, size[n] = app_r32(c + 8);
                n++;
            }
        if (found != 3)
            continue;
        if (n > max)
            return 0;
        for (uint32_t i = 1; i < n; i++)   /* (the list in address order) */
            for (uint32_t j = i; j > 0 && cell[j - 1] > cell[j]; j--) {
                uint32_t t = cell[j];
                cell[j] = cell[j - 1], cell[j - 1] = t, t = size[j], size[j] = size[j - 1], size[j - 1] = t;
            }
        for (uint32_t i = 0; i < n; i++)
            if (size[i] < 0x20u || cell[i] + size[i] > 0x81800000u)
                return 0;
        return n;
    }
    return 0;
}

/* app_solo.h carry: what the game's own Grand Prix keeps from one race into the next, as it stands when the results'
 * exit has run (fn_1_3C880) and the course intro's init (fn_1_382C4) has not. Read off the game's code (game.c
 * fn_1_36330, fn_1_3522C, fn_1_3181C, fn_1_3C880, fn_1_30D84, fn_1_359B8, fn_1_30054; stcoli.c fn_1_2E268, fn_1_2E928,
 * fn_1_2CBAC, fn_1_2DE00; car.c fn_1_85934; README "Landing 4" has the table):
 *   the race block R (.bss 0x3C30): the race of the cup +0xA7, the spare machines +0x13F6, the grid's and the standings'
 *     orders +0xE and +0x1394, and each seat's cup record (+0xD4 + seat * 0xA0: points, KOs, rank, and per race the
 *     points, place, KOs, top speed, time, best lap, score, the pilot-point bonuses; machine, setting, pilot) past its
 *     first word, the car's address, which is the instance's own. The rest of R is the set-up's (the same every race),
 *     this instance's own (addresses, the game's hooks, the clocks, the phase asked) or made again at every race start;
 *   the save: the game data (.bss 0x7F0C0: each race's bit, fn_1_F9F2C) and its card image (.bss 0x718E0: each
 *     results' save; the ports' records the setting screen reads);
 *   the executable's generator (0x801A63C0: each race's seed is drawn from it at the setting screen's exit) and frame
 *     count (0x801A66A0), and main.rel's two generators that run on (the effects', .data 0x1D628; the cars', .data
 *     0x277F0);
 *   the phase machine's last phase (.data 0x5B86, fn_1_36B10: the setting screen's exit, fn_1_38CF4, starts the race
 *     without the course view when it comes from a retire's Settings, 0x2B);
 *   the cars' objects (cars_cells): the 30 cars (.bss 0x6D838, 0x620 each), their parts, the burners' pool (.bss
 *     0x6EA04), the car states (.bss 0x6D83C, 0x440 each) and the blocks between, the game heap's cells MD_GAME's
 *     start makes once (car.c fn_1_82724) and every race of the cup goes on with in place: what a race start does not
 *     make again stays as the race before left it (the states' model slot +0x3BA, which the cars' effects read in the
 *     first frame of the course view before fn_1_8DD54 picks it again, effect_car.c fn_1_68284; the burners; the
 *     cars' flags and positions through the course intro and the setting screen). Every address in them is equal in
 *     both instances (the same boot path makes the same cells), so they are laid byte for byte, and only over the same
 *     cells.
 * Laid at the next set-up instead (gp_set_up, before MD_GAME's start reads them): the lineup, the setting sliders, the
 * humans' colour bits. Made in the last race's instance from R: the standings' copy for the ceremony (.bss 0x525C,
 * fn_1_2DE00) and the reward block (.bss 0x5138, fn_1_2CBAC). */
static void gp_carry(int take)
{
    if (take) {
        memcpy(s_carry.r, app_g(R), R_SIZE);
        memcpy(s_carry.game, app_g(GAME), GAME_SIZE);
        memcpy(s_carry.card, app_g(CARD_IMAGE), CARD_IMAGE_SIZE);
        memcpy(s_carry.lineup, app_g(LINEUP), 30);
        s_carry.generator = app_r32(GENERATOR), s_carry.frame_count = app_r32(FRAME_COUNT);
        s_carry.effect_generator = app_r32(EFFECT_GENERATOR), s_carry.car_generator = app_r32(CAR_GENERATOR);
        s_carry.phase_from = app_r16(PHASE_FROM);
        s_cars.n = cars_cells(s_cars.cell, s_cars.size, CARS_CELLS);
        size_t len = 0;
        for (uint32_t i = 0; i < s_cars.n; i++)
            len += s_cars.size[i] - 0x20u;
        if (len > s_cars.len) {
            free(s_cars.bytes);
            s_cars.bytes = malloc(len);
            s_cars.len = s_cars.bytes ? len : 0;
        }
        if (len > s_cars.len)
            s_cars.n = 0;
        for (uint32_t i = 0, at = 0; i < s_cars.n; at += s_cars.size[i] - 0x20u, i++)
            memcpy(s_cars.bytes + at, app_g(s_cars.cell[i] + 0x20u), s_cars.size[i] - 0x20u);
        app_say("grand prix: frame %llu: the cup's state is taken from this race's instance (race #%u): race %u of the cup "
                "next, %u spare machines", (unsigned long long)app_frame_number(), app_inst_now() >> 16,
                s_carry.r[R_RACE] + 1u, s_carry.r[R_SPARES]);
        return;
    }
    /* (the cars this instance's MD_GAME start made are the cup's: the same machine, parts, setting and pilot a seat) */
    unsigned differ = 0;
    for (uint32_t i = 0; i < 30; i++)
        differ += memcmp(app_g(R + R_SEATS + i * R_SEAT_SIZE + 0x7C), s_carry.r + R_SEATS + i * R_SEAT_SIZE + 0x7C, 3) != 0 ||
                  app_g(R + R_SEATS + i * R_SEAT_SIZE + 0x80)[0] != s_carry.r[R_SEATS + i * R_SEAT_SIZE + 0x80] ||
                  app_g(R + R_SEATS + i * R_SEAT_SIZE + 0x82)[0] != s_carry.r[R_SEATS + i * R_SEAT_SIZE + 0x82];
    differ += memcmp(app_g(LINEUP), s_carry.lineup, 30) != 0;
    app_g(R + R_RACE)[0] = s_carry.r[R_RACE];
    app_g(R + R_SPARES)[0] = s_carry.r[R_SPARES];
    memcpy(app_g(R + R_ORDER), s_carry.r + R_ORDER, 30);
    memcpy(app_g(R + R_STANDINGS), s_carry.r + R_STANDINGS, 30);
    for (uint32_t i = 0; i < 30; i++)
        memcpy(app_g(R + R_SEATS + i * R_SEAT_SIZE + 4), s_carry.r + R_SEATS + i * R_SEAT_SIZE + 4, R_SEAT_SIZE - 4);
    memcpy(app_g(GAME), s_carry.game, GAME_SIZE);
    memcpy(app_g(CARD_IMAGE), s_carry.card, CARD_IMAGE_SIZE);
    app_w32(GENERATOR, s_carry.generator), app_w32(FRAME_COUNT, s_carry.frame_count);
    app_w32(EFFECT_GENERATOR, s_carry.effect_generator), app_w32(CAR_GENERATOR, s_carry.car_generator);
    app_w16(PHASE_FROM, s_carry.phase_from);
    /* the cars' objects: laid only over the same cells (the same addresses and sizes: the same boot path made them) */
    static uint32_t cell[CARS_CELLS], size[CARS_CELLS];
    const uint32_t n = cars_cells(cell, size, CARS_CELLS);
    int same = n > 0 && n == s_cars.n;
    for (uint32_t i = 0; same && i < n; i++)
        same = cell[i] == s_cars.cell[i] && size[i] == s_cars.size[i];
    size_t changed = 0, bytes = 0;
    for (uint32_t i = 0; same && i < n; bytes += size[i] - 0x20u, i++) {
        uint8_t *g = app_g(cell[i] + 0x20u);
        const uint8_t *from = s_cars.bytes + bytes;
        for (uint32_t b = 0; b < size[i] - 0x20u; b++)
            changed += g[b] != from[b];
        memcpy(g, from, size[i] - 0x20u);
    }
    if (same)
        app_say("grand prix: the cars' objects laid as the race before left them: %u cells from %08X, %zu bytes, %zu of "
                "them changed", n, cell[0], bytes, changed);
    else
        app_say("grand prix: THE CARS' OBJECTS ARE NOT LAID: this instance's cells (%u from %08X) are not the race "
                "before's (%u from %08X)", n, n ? cell[0] : 0u, s_cars.n, s_cars.n ? s_cars.cell[0] : 0u);
    app_say("grand prix: frame %llu: the cup's state is laid in this race's instance (race #%u): race %u of the cup, %u spare "
            "machines; %s", (unsigned long long)app_frame_number(), app_inst_now() >> 16, app_g(R + R_RACE)[0] + 1u,
            app_g(R + R_SPARES)[0], differ ? "ITS MACHINES DIFFER FROM THE CUP'S" : "its 30 machines are the cup's");
    if (differ)
        app_say("grand prix: %u of this instance's seats or its lineup differ from the race before's", differ);
    standings_log("laid in the next race's instance");
}

/* app_solo.c, once a frame while MD_GAME runs, and once at the end */
static void gp_racing(int end)
{
    if (end) {
        race_log("the end");
        return;
    }
    static int log = -1;
    if (log < 0)
        log = getenv("APP_GP_LOG") != NULL;
    if (w16(BSS(0x960)) != 2) {
        /* the ceremony (mode 14): the reward block's message state (+0xE1 which, +0xE2 shown) and the save's tickets */
        if (log && app_frame_number() % 60 == 0)
            app_say("grand prix: frame %llu: mode %d sub-mode %d, the reward block: tickets %u, message %u shown %u; the "
                    "save's tickets %u", (unsigned long long)app_frame_number(), w16(BSS(0x960)), w16(BSS(0x962)),
                    app_r16(REWARDS), app_g(REWARDS + 0xE1)[0], app_g(REWARDS + 0xE2)[0], app_r32(GAME + 0x48F8));
        /* the interview's own state (its .bss: +0x58 the flags, +0x5C its step, +0x1C its frames, +0xF8 the class,
         * +0xF9 / +0xFA the unlocks' messages, +0xFB), at each change */
        const uint32_t ivb = sim_module_section[17][6];
        if (log && w16(BSS(0x960)) == MD_INTERVIEW && ivb) {
            static uint32_t seen_flags = 1, seen_step = 0xFFFF;
            const uint32_t flags = app_r32(ivb + 0x58), step = app_r16(ivb + 0x5C);
            if (flags != seen_flags || step != seen_step)
                app_say("grand prix: frame %llu: the interview: flags %08X, step %u, its frames %u, class %u, unlocks' "
                        "messages %u %u %u; reward message %u shown %u", (unsigned long long)app_frame_number(), flags,
                        step, app_r32(ivb + 0x1C), app_g(ivb + 0xF8)[0], app_g(ivb + 0xF9)[0], app_g(ivb + 0xFA)[0],
                        app_g(ivb + 0xFB)[0], app_g(REWARDS + 0xE1)[0], app_g(REWARDS + 0xE2)[0]);
            seen_flags = flags, seen_step = step;
        }
        return;
    }
    const int phase = (uint16_t)w16(PHASE), race = app_g(R + 0xA7)[0], spares = app_g(R + 0x13F6)[0];
    const int paused = ((fn_r)sim_fn_host(TEXT(0x3EFA8)))() != 0;
    if (phase != s_phase_seen) {
        race_log("the phase"), s_phase_seen = phase;
        if (phase == 0x25 || phase == PHASE_RACE || phase == PHASE_RESULT)
            heap_log(phase == 0x25 ? "the course intro" : phase == PHASE_RACE ? "GO" : "the results");
    }
    if (race != s_race_seen)
        race_log("the race of the cup"), s_race_seen = race, s_machine_seen = 0;
    if (!s_machine_seen && phase >= 0x28 && phase <= 0x29)
        s_machine_seen = 1, app_solo_machine_log("grand prix");   /* (each race's countdown: the player's machine) */
    if (spares != s_spares_seen)
        race_log("the spare machines"), s_spares_seen = spares;
    if (paused != s_paused_seen)
        race_log(paused ? "the game's pause" : "the game's pause is over"), s_paused_seen = paused;
    test_frame(phase);
    /* the cup's next race in an instance of its own, set up behind this race's results (app_solo.h): asked once the
     * results' own save is written (the results screen's state 10, its menu: the save was state 9, fn_1_1310FC; the
     * next instance loads the card), each frame until a background race takes it; the last race has none (the
     * ceremony runs in its instance) */
    if (phase == PHASE_RESULT && app_g(R + R_RACE)[0] < 4 && !s_test_inplace && !s_test_late &&
        app_g(RESULTS + 0xC)[0] >= 10 && (((fn_r)sim_fn_host(TEXT(0xB7C00)))() & 0xFFu) == 0 && !app_solo_next_out()) {
        s_settings = 0;
        (void)app_solo_next(cup_course(s_cup, app_g(R + R_RACE)[0] + 1u));
    }
    /* a retire's Settings (fn_1_33A20: the spare machine taken by fn_1_30824, the setting screen next, the course loaded
     * again at its exit): the same race again in an instance of its own, set up behind the retire's fade, cut to at
     * that screen's init (gp_behind) */
    if (phase == PHASE_RETIRE && app_r32(SETTINGS_ASKED) != 0 && !s_test_inplace && !app_race_background &&
        !app_solo_next_out()) {
        s_settings = 1;
        if (app_solo_next(cup_course(s_cup, app_g(R + R_RACE)[0])) != 0)
            s_settings = 0;
    }
    /* (a Settings' instance behind: its course intro as an A press leaves it, so the game's own intro loads, fades and
     * asks for the setting screen: fn_1_384E8) */
    if (s_settings && app_race_background && app_solo_is_next() && phase == PHASE_INTRO && app_r32(INTRO_STATE) == 0)
        app_w32(INTRO_STATE, 2);
    if (log && app_frame_number() % 60 == 0 && sim_img_machine_n())
        app_say("grand prix: frame %llu: phase 0x%X race %d clock %u seat 0 speed %.1f energy %.1f flags %08X, finished "
                "humans %u of %u",
                (unsigned long long)app_frame_number(), (unsigned)phase, race + 1, app_r32(R + 0x1474),
                sim_gf(sim_img_machine(0) + 0x17C), sim_gf(sim_img_machine(0) + 0x184), app_r32(sim_img_machine(0)),
                app_g(R + 0xC)[0], app_g(R + 0xD)[0]);
}

/* the reward block and the save's fields the cup and its ceremony change (spline.c's functions over the game data
 * G = .bss 0x7F0C0): the tickets G+0x48F8 (fn_1_F8D10), the machines owned G+0 | G+0x18 and new G+0x48 (fn_1_F7EDC,
 * fn_1_F7F48), the parts owned G+0x20, G+0x28 (fn_1_F8334, fn_1_F83F0), the cups cleared at [.bss 0x84420] + 3 + class, bit cup - 1 (fn_1_FA154, fn_1_FA180), the pilot's race
 * bits at G+0x4956 (fn_1_F9F2C: bit class * 20 + pilot * 100 + (cup - 1) * 4 + race); the reward block .bss 0x5138:
 * +0 the tickets to add, +2 / +3 the counts of the parts (+8, u16) and the machines (+4), +0xE1 the message, +0xE3 the
 * course's staff ghost, +0xE4 the cups opened (+0xE6), +0xE5 the machine, +0xEB the class opened (fn_1_2CBAC,
 * fn_1_3FDA8) */
static void save_log(const char *when)
{
    const uint32_t pilot = app_solo_machine_now()->machine, path = app_r32(COURSE_PATH);   /* (a custom's: its pilot) */
    unsigned bits = 0, set = 0;
    for (uint32_t race = 0; race < 5; race++) {
        const uint32_t i = s_class * 20 + pilot * 100 + (s_cup - 1) * 4 + race;
        if (s_cup >= 1 && s_cup <= 5 && pilot < 41 && (app_g(GAME + 0x4956 + i / 8)[0] >> (i % 8) & 1))
            bits |= 1u << race;
    }
    for (uint32_t k = 0; k < 41 * 100 / 8 + 1; k++)
        set += (unsigned)__builtin_popcount(app_g(GAME + 0x4956 + k)[0]);
    const uint8_t cleared = path ? app_g(path + 3 + s_class)[0] : 0;
    const uint8_t *rw = app_g(REWARDS);
    const int differs = ((fn_r)sim_fn_host(TEXT(0xF7904)))() != 0;   /* (the autosave's own test, fn_1_F7954's) */
    app_say("grand prix: %s: the game data %s the card's; tickets %u; machines owned %08X%08X | %08X%08X, new %08X%08X; "
            "parts owned %08X%08X %08X%08X; cups cleared for class %u: "
            "%02X (cup %u %s); pilot %u's race bits for this class and cup %02X (%u race bits in all)", when,
            differs ? "differs from" : "is", app_r32(GAME + 0x48F8), app_r32(GAME + 0), app_r32(GAME + 4), app_r32(GAME + 0x18), app_r32(GAME + 0x1C),
            app_r32(GAME + 0x48), app_r32(GAME + 0x4C), app_r32(GAME + 0x20), app_r32(GAME + 0x24), app_r32(GAME + 0x28),
            app_r32(GAME + 0x2C), s_class, cleared, s_cup,
            cleared >> (s_cup - 1) & 1 ? "cleared" : "not cleared", pilot, bits, set);
    /* APP_GP_LOG=dump (a test's): the game data's 0x5360 bytes (the save's part the card task writes, fn_1_C34F0's
     * restore) into the logs folder, one file per line of this log, numbered, for a diff */
    static int dumps;
    const char *lg = getenv("APP_GP_LOG");
    if (lg && strstr(lg, "dump")) {
        char name[64], path[600];
        snprintf(name, sizeof name, "gp-gamedata-%02d.bin", ++dumps);
        FILE *f = app_path_file(APP_PATH_LOGS, name, 1, path, sizeof path) == 0 ? fopen(path, "wb") : NULL;
        if (f) {
            fwrite(app_g(GAME), 1, 0x5360, f);
            fclose(f);
            app_say("grand prix: %s: the game data's 0x5360 bytes in %s (a test's dump)", when, path);
        }
    }
    app_say("grand prix: %s: the reward block: tickets %u, parts %u (%04X %04X %04X), machines %u (%02X %02X %02X %02X), "
            "message %u, staff ghost %02X, cups opened %u, machine %02X, class opened %02X", when, app_r16(REWARDS),
            rw[2], app_r16(REWARDS + 8), app_r16(REWARDS + 10), app_r16(REWARDS + 12), rw[3], rw[4], rw[5], rw[6],
            rw[7], rw[0xE1], rw[0xE3], rw[0xE4], rw[0xE5], rw[0xEB]);
}

/* MD_GAME has exited asking for mode 14 (the cup's end), or a mode of the game's that the visit let run has exited
 * asking for the next (app_solo.h) */
static int gp_ending(int16_t asked)
{
    if (asked == MD_WINNING && !s_ceremony) {
        s_ceremony = 1;
        /* the standings' place (R+0xDC: fn_1_2CBAC's rank) and the tickets it gives (.rodata 0xDBE4[class][cup][i]) */
        const uint32_t place = app_g(R + 0xDC)[0];
        const uint32_t i = place == 0 ? 0 : place == 1 ? 1 : place == 2 ? 2 : place < 9 ? 3 : place < 19 ? 4 : 5;
        app_say("grand prix: the cup is over: place %u of the cup (the ticket table's .rodata 0xDBE4[%u][%u][%u] = %u); "
                "the winner's ceremony (fze.winning.rel, mode 14) runs, the game's own", place + 1, s_class, s_cup - 1, i,
                app_r16(SIM_RODATA(0xDBE4) + 2 * (s_class * 30 + (s_cup - 1) * 6 + i)));
        standings_log("at the cup's end");
        save_log("before the ceremony");
        return APP_SOLO_RUN;
    }
    if (s_ceremony == 1) {
        s_ceremony = 2;
        save_log("after the ceremony");
    }
    if (asked == MD_INTERVIEW && !s_interview) {
        /* the winner's interview (fze.interview.rel, module 17), the game's own: its _prolog (S, resource groups 0x8C
         * and 0xA1, sub-mode 0xC5), fn_17_C9C (the class, the unlocks' flags fn_1_FA088 / fn_1_FA004), the scene and
         * its autosave request (fn_17_2D5C: fn_1_C2454), the questions, the reward messages (fn_17_9F8: fn_1_3FDA8),
         * the autosave polled (fn_1_C24A4, fn_1_B7C00), its exit fn_17_6C8: the title's (S+0x190), or for the Master
         * class the pilot's ending movie (mode 8) */
        s_interview = 1;
        app_say("grand prix: the ceremony asks for the winner's interview (fze.interview.rel, mode 16): the game's own; "
                "the reward block's %u tickets", app_r16(REWARDS));
        save_log("before the interview");
        return APP_SOLO_RUN;
    }
    if (s_interview == 1) {
        s_interview = 2;
        save_log("after the interview");
    }
    if (asked == MD_MOVIE && s_interview == 2) {
        /* ---- THE ENDING MOVIE'S STAND-IN (replaced by the movie itself, fze.movie.rel + movie_module.rel, with
         * Story's movie player) ----
         * the Master class's interview asks for the pilot's ending movie (fn_17_6C8 -> fn_17_3F0: "movie/ending/%s",
         * the movie's set-up in .bss 0x58, mode 8). The movie is not in the program. In its place the state the movie
         * leaves when it has played to its end with no button pressed (fze.movie.rel: _prolog zeroes .bss 0x970 +0
         * and +4, fn_5_37C .bss 0x58 +0x1C (the skip flags; none pressed: 0), fn_1_157940 at its _prolog and _epilog
         * .bss 0x8F578; the end (fn_5_4C8) asks for its previous mode, .bss 0x964 = 16, and the mode machine's exit
         * (fn_1_ECC) puts the movie's 8 in .bss 0x964). Its own heap, module, resource groups (0x9A, 0x9B, 0x93, 1
         * when asked), sound mode (fn_1_479F0 / fn_1_47A60(8)) and fades are made and undone inside it. The mode
         * machine then starts the interview again (fn_17_C9C: .bss 0x964 == 8, flag 0x200000: the reward messages
         * fn_1_3FDA8, the autosave polled, then fn_17_6C8: the title), all the game's own */
        s_interview = 3;
        app_say("grand prix: the interview asks for the pilot's ending movie (mode 8, not in the program): skipped to "
                "the state it leaves; the interview again, the game's own");
        app_w32(BSS(0x970), 0);
        app_g(BSS(0x974))[0] = 0;
        app_w32(BSS(0x58) + 0x1C, 0);
        app_w32(BSS(0x8F578), 0);
        app_w16(BSS(0x964), MD_MOVIE);
        app_w16(MODE_ASKED, MD_INTERVIEW);
        return APP_SOLO_RUN;
    }
    if (s_interview == 3) {
        s_interview = 4;
        save_log("after the interview after the movie");
    }
    if (asked != MD_TITLE) {
        app_say("grand prix: the game asks for mode %d after the cup: taken as the title's", asked);
        app_w16(MODE_ASKED, MD_TITLE);
    }
    return 0;
}
