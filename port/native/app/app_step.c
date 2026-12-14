/* app_step.c: the race step in the game's own frame, and the drawing's start (the joined program).
 *
 *   app_step_site   fn_1_37AA8's call of the simulation manager (0x37C14, app-sites.tsv), where the recomp's image
 *                   runs its frame routine: the host's session words as the core writes them for a playback
 *                   (port/core playback.cpp StartPlayback, session.cpp TakeTheGo, frame.cpp LockstepFrame), the
 *                   step's inputs into the input ring, then stage 2's step proper (sim_frame_site). The rest of the
 *                   frame (the race clock, the phase machine, the presentation, the frame counters) is the game's own
 *                   code around it, compiled natively.
 *   app_gx_ready    after GXInit (fn_80070774, app-sites.tsv): stage 3b's devices and Aurora (gfx_init)
 *
 * The step's presentation tasks (the cameras, the effects, the burners, the sound's, Check and Face) run in their
 * places in the walk (sim_presentation_task): the program is the whole game, so every one of them runs.
 *
 * The trace (--trace FILE) has the core's debug.trace form, a line a step: step,L,checksum,race clock, taken where
 * the core takes it, at the hook before the next step (the state after step s and its frame).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_core.h"
#include "app_sceneload.h"
#include "app_hud.h"
#include "app_races.h"
#include "app_rt.h"
#include "menu_online.h"
#include "menu.h"
#include "gfx.h"
#include "sim_facts.h"
#include "sim_image.h"
#include "sim_state.h"
#include "sim_step.h"
#include "sim_demo.h"
#include "app_disc.h"
#include "app_core.h"
#include "../net/net_lobby.h"
#include "app_launch.h"
#include "app_start.h"
#include "app_version.h"
#include "ppc_mtx_check.h"
#include "app_mirror.h"

/* the control block's words the host writes (port/facts/game.tsv; the core's names) */
#define CTL(off) (SIM_IMG_CONTROL + (uint32_t)(off))
#define CTL_GO CTL(0x28)
#define CTL_READY CTL(0x2C)
#define CTL_GATE_ON CTL(0x30)
#define CTL_SESSION CTL(0x74)
#define CTL_RUNNING CTL(0x78)
#define CTL_STEP CTL(0x7C)
#define CTL_FINAL_STEPS CTL(0xE8)
#define CTL_NO_PAUSE_OFF CTL(260)          /* racetasks: the no-pause rule flag unless set */
#define CTL_A38 CTL(0xA38)                 /* TakeTheGo's word */
#define INTRO_COUNTDOWN SIM_BSS(0x26C28)   /* the course intro's countdown; the gate is its last frame (== 1) */
#define CTL_EXTRA CTL(0x8)                 /* K: the frame's extra steps (a rollback's re-simulation, a catch-up) */
#define CTL_RESIMULATING CTL(12)           /* 1 while they run */
#define GAME_MODE SIM_BSS(0x960)           /* frame_entry.py `gate_mode`: 2 a race */

/* ---- the replay's rows (replay_rows.py: "FZRW", first step, steps, seat mask, 6-byte records per step) ---- */
static uint32_t s_first, s_steps, s_mask, s_width;
static uint8_t *s_rows;
static FILE *s_trace;
static SIM_INST int s_endtest;        /* frame_entry.py's 32(r1): `endtest`'s answer before the step just run */
static SIM_INST int s_clock_counted;  /* the step just run counted the race clock (a step before its frame's last) */
static SIM_INST unsigned s_frame_steps;   /* steps run in this displayed frame so far */
static SIM_INST int s_stepping;      /* a step ran since the last trace line */
static int s_race_stands;            /* the race stood in the last frame (below, after the frame's steps) */
int app_race_stands(void) { return s_race_stands; }
/* A pause never changes the race (the owner, 2026-11-16): a practice's frames whose step stood (its pause and the
 * resume's countdown: STOOD 2) still draw, and the drawing and the frame's code between two steps draw from the
 * effects' random generator (main.rel .data 0x1D628), which the next running step reads (the machines' sparks at a
 * contact, fn_1_694A4; the course's effects). So after a pause the effects, and through them the effects' pools, serial
 * count and trail points, went another way than in the same race never paused (README-rollback.md "Pause frames'
 * writes"). Its value after a frame's stood step is put back before the next frame's steps, before the core's hook, so
 * the undo log's entries and keys hold it too: the drawing's pulls of the generator saved and put back around it
 * (rollback-state.tsv `rng-guard`), around frames whose step stood only. A frame that shows an earlier moment (a rewind,
 * a load: the core runs the step before it again) keeps its drawing's pulls: they are the pulls that step's own frame
 * drew straight, which the next step reads. A race that never stands is unchanged. */
/* (the thread's: the game thread's races as ever, a view's runner its own, DESIGN.md piece B) */
static __thread sim_arena *s_fx_arena;        /* the arena whose generator is held (0: none) */
static __thread uint32_t s_fx_value;
static void effects_rng_put_back(int running)
{
    if (s_fx_arena == app_arena && running)
        app_w32(SIM_DATA(SIM_IMG_EFFECTS_GENERATOR_DATA), s_fx_value);
    s_fx_arena = NULL;
}
static void effects_rng_hold(int running)
{
    if (running && !app_race_background && app_r32(SIM_IMG_STOOD) == 2)
        s_fx_arena = app_arena, s_fx_value = app_r32(SIM_DATA(SIM_IMG_EFFECTS_GENERATOR_DATA));
}
static SIM_INST uint32_t s_last_step;
static uint64_t s_steps_run;
/* --demo: the menu's demo race (sim_demo.h; port/native/sim README "The demo race"): a session with no rows that never
 * ends, seat 0 driven by its CPU driver */
static SIM_INST int s_demo;
void app_gfx_end(void);
static SIM_INST const char *s_demo_why;
static SIM_INST int s_demo_armed;
void app_step_demo(void) { s_demo = 1; }
int app_step_demo_on(void) { return s_demo; }   /* the running race is the demo's (menu_emblem.c: its followed seat's emblems) */
/* Driving the demo (menu/README.md "Driving the demo"): from X on the main page to START, seat 0's record is the
 * game's record of the pad (.bss 0xA88), as the recomp's practice takes it each step (port/core practice_session.cpp
 * PadRow, input delay 0), instead of "the AI drives"; the seat routine then gives the machine the player's controls
 * (sim_seat.c player_inputs), and with "the AI drives" again the CPU driver's own, which never stopped running for it
 * (the recomp's hand-back: rejoin.cpp PadFor). The race stays the demo's: Restore, no finish, no time limit, no pause */
#define PAD_RECORD SIM_BSS(0xA88)
#define DRIVE_GRACE 600u   /* the demo's own course switch (its frames run) held while driving comes no sooner than this
                            * many steps after it; a switch the player asked for is never held by the grace */
int app_menu_driving(void);   /* app_menu.c: X .. START */
int app_menu_racing(void);    /* app_direct.c: a race of the menu's asked or racing */
int app_menu_drive_seated(void);   /* app_menu.c: the flight from X has landed, until START */
int app_menu_drive_ai(void);       /* app_menu.c: a scene load under the drive: the AI drives, to its hand-back at the whole */
int app_pad_game_read(void);  /* app_pad.c: the last PADRead was the game's */
int app_pad_drive_c_stick(void);   /* app_pad.c: port 0's C-stick across, kept from the game while the drive rewinds */
int app_pad_drive_c_stick_y(void); /* ... and its up and down (the drive's save and load) */
static SIM_INST uint32_t s_drove_at;   /* the last step of this demo race driven (+1; 0 none) */
static SIM_INST int s_next_asked;      /* the next course was wanted from a background race (app_races.h) */
static SIM_INST int s_switch_asked;    /* the course switch under way is one the player asked for (the picker's) */
int app_demo_driving(void) { return s_demo && app_r32(CTL_RUNNING) != 0 && app_menu_driving() && !sim_demo_ending(); }
/* The driver's state (app_driver.c `race.record`): seat SEAT's control record of the last step run, as the race took it
 * from the input ring (the pad's record while it is the player's, "the AI drives" or a stood row else); 0 when the
 * race runs no steps of the ring (before its go, a plain game's race) */
int app_step_seat_row(int seat, uint8_t out[SIM_RECORD])
{
    if (seat < 0 || seat >= 30 || app_r32(CTL_RUNNING) == 0 || app_r32(CTL_STEP) == 0)
        return 0;
    memcpy(out, app_g(SIM_INPUTS + (((app_r32(CTL_STEP) - 1u) & 1023u) * 30u + (uint32_t)seat) * SIM_INPUT_SLOT),
           SIM_RECORD);
    return 1;
}
/* The game's own job for the D-pad's Left or Right on port 0 (menu/README.md "The D-pad's course": then the drive's
 * D-pad is the game's and changes no course). Read as the game reads its controller setup each frame (fn_1_21E4,
 * main.rel _prolog.c), from its own data: the setup's kind per port (fn_1_3BB0: .data 0x2B78, a byte), which picks the
 * port's setup (.bss 0xAA0, 4 ports x 3 setups of 28 bytes: kinds 2 and 3 the second and third, 4 the fixed one at
 * .rodata 0x80, any other the first), and the setup's words through the game's own tables: the view change's (+6,
 * button_direction: a row of .rodata 0xCC per bit, 3 bytes, the first 1 for the buttons' word), the three axes' (+0,
 * +2, +4, fn_1_1FE8: the low four bits, a row of .rodata 0xC4 each, 2 bytes) and the five buttons' (+8 .. +0x18,
 * fn_1_1DF0 / button_held: the word's bits under 0xF7F). A row's entry e names the buttons' bit (32 - (e + 1)) & 31
 * (the game's rlwnm test); the D-pad's Left and Right are bits 0 and 1 (PAD_BUTTON_LEFT / RIGHT). Bit 15 of a half
 * word, bit 31 of a word: unused. */
#define PAD_KIND SIM_DATA(0x2B78)
#define PAD_SETUPS SIM_BSS(0xAA0)
#define PAD_SETUP_FIXED SIM_RODATA(0x80)
#define PAD_ROWS_VIEW SIM_RODATA(0xCC)
#define PAD_ROWS_AXIS SIM_RODATA(0xC4)
#define PAD_DPAD_ACROSS 0x3u
static uint32_t pad_row_bits(const uint8_t *e, int n)   /* the buttons' bits a row's entries name */
{
    uint32_t b = 0;
    for (int i = 0; i < n; i++)
        b |= 1u << ((32 - ((e[i] + 1) & 31)) & 31);
    return b;
}
static int dpad_game(uint32_t cfg)
{
    const uint32_t view = app_r16(cfg + 6);
    for (int b = 0; b < 10 && !(view >> 15); b++) {
        const uint8_t *e = app_g(PAD_ROWS_VIEW + 3u * (uint32_t)b);
        if ((view >> b & 1) && e[0] == 1 && (pad_row_bits(e + 1, 2) & PAD_DPAD_ACROSS))
            return 1;
    }
    for (uint32_t w = 0; w < 6; w += 2) {
        const uint32_t axis = app_r16(cfg + w);
        for (int b = 0; b < 4 && !(axis >> 15); b++)
            if ((axis >> b & 1) && (pad_row_bits(app_g(PAD_ROWS_AXIS + 2u * (uint32_t)b), 2) & PAD_DPAD_ACROSS))
                return 1;
    }
    for (uint32_t w = 8; w <= 0x18; w += 4) {
        const uint32_t f = app_r32(cfg + w);
        if (!(f >> 31) && (f & 0xF7Fu & PAD_DPAD_ACROSS))
            return 1;
    }
    return 0;
}
int app_drive_dpad_game(void)
{
    static int was = -1;
    const uint8_t kind = app_g(PAD_KIND)[0];
    const uint32_t cfg = kind == 4 ? PAD_SETUP_FIXED : PAD_SETUPS + 28u * (kind == 2 ? 1u : kind == 3 ? 2u : 0u);
    const int r = dpad_game(cfg);
    if (r != was) {   /* (each change: the setup's kind and words, as read) */
        fprintf(stderr, "drive: the game's controller setup (kind %u: %04x %04x %04x %04x, %08x %08x %08x %08x %08x): "
                        "the D-pad's Left/Right %s\n", kind, app_r16(cfg), app_r16(cfg + 2), app_r16(cfg + 4),
                app_r16(cfg + 6), app_r32(cfg + 8), app_r32(cfg + 12), app_r32(cfg + 16), app_r32(cfg + 20),
                app_r32(cfg + 24), r ? "have a job (the game's)" : "are free (the menu's course)");
        was = r;
    }
    return r;
}
/* APP_DRIVE_LOG=1 (tests), in any race: the camera's on every change, after the frame's steps: the stand-in seat
 * (slot +4), viewport 0's record ([.bss 0xF6C]: +0x2 the machine it follows, +0xA4 its view, the game's own up/down:
 * fn_1_ABAC) and the camera mode ([.bss 0xF68]+0x48) */
static void camera_log(void)
{
    static int log = -1;
    static uint32_t was = 0xFFFFFFFFu;
    if (log < 0)
        log = getenv("APP_DRIVE_LOG") != NULL;
    if (!log || !sim_img_machine_n())
        return;
    const uint32_t cr = app_r32(SIM_BSS(0xF6C)), cb = app_r32(SIM_BSS(0xF68));
    const uint32_t follow = cr ? app_r16(cr + 2) : 0xFFFFu, view = cr ? app_r16(cr + 0xA4) : 0xFFFFu;
    const uint32_t mode = cb ? app_g(cb + 0x48)[0] : 0xFFu;
    const uint32_t cam = sim_img_slot(4) << 24 ^ follow << 16 ^ view << 8 ^ mode;
    if (cam != was)
        app_say("drive: step %u: stand-in seat %u, camera follows %d, view %d, camera mode %d", s_last_step, sim_img_slot(4),
                (int)(int16_t)follow, (int)(int16_t)view, (int)(int8_t)mode);
    was = cam;
}

/* The picture a race was set up for, said once a race from the shown race's frames (seam-check.sh reads it): the game's
 * screen option, true widescreen's word, and the chase camera's aspect as its set-up took it (fn_1_90E0's record +0xC,
 * fn_1_A6FE8's value then). A race set up without the screen option has Normal's cameras (1.33) under the Wide Screen
 * picture: a course switch's race on 2026-11-15, the demo loaded behind a race's fade on 2026-11-17 (app_core.cpp
 * app_core_screen_field). Reads only. */
static void picture_said(int running)
{
    static SIM_INST int said;
    if (!running || app_race_background)
        return;
    if (s_last_step < 30) {   /* (a race set up again in this arena says its own) */
        said = 0;
        return;
    }
    if (said)
        return;
    said = 1;
    const uint32_t chase = app_r32(SIM_BSS(0xF6C)), option = app_r32(SIM_MAIN_REL + SIM_SCREEN_OPTION);
    union { uint32_t u; float f; } a = {chase >= 0x80000000u && chase < 0x81800000u ? app_r32(chase + 0xCu) : 0};
    app_say("picture: %s at step %u: the game's screen option %u (%s), true widescreen's word %08X, the chase camera's aspect %.3f",
            s_demo ? "the demo's race" : "a race of the menu's", s_last_step, option, option == 1 ? "Wide Screen" : option == 0 ? "Normal" : "?",
            app_r32(SIM_IMG_TRUE_ASPECT), (double)a.f);
}

/* a race of the menu's asked behind this demo race was refused (app_direct.c): the demo's own course switch may be
 * asked again (the background race it had asked for went to that race) */
void app_step_demo_switch_again(void) { s_next_asked = 0; }
/* a race from the menu (app_direct.c): the demo's words off for it, on again after it */
void app_step_demo_set(int on)
{
    s_demo = on;
    s_next_asked = 0;
    s_switch_asked = 0;
    if (on)
        app_races_demo_back();
    s_demo_armed = 0;
    s_demo_why = 0;
}
extern int app_demo_attract;       /* app_direct.c: the attract start */
int app_seat_routines_on(void);    /* app_direct.c */
extern uint32_t app_demo_frames;   /* app_direct.c: the frames of a demo race before the course switch, 0 none */
extern uint32_t app_demo_course_pick;   /* app_direct.c: the player's course (the picker's), 0 Shuffle */
int app_demo_switch_now;           /* the picker asked for the course switch now (app_menu.c), taken by the next step */
/* the lobby's course (app_menu.c lobby_course; -1 none): the demo switches to it now, not at its frames' end (its race
 * set up through app_demo_course_next, asked here each time), and a demo race set up meanwhile is on it (app_direct.c).
 * The process's, as app_demo_course_next is (the background race that loads it reads that one) */
int app_demo_switch_course = -1;
extern int app_demo_course_next;   /* app_direct.c: the next demo race's course (its title request), -1 drawn */

/* app_direct.c, before the next demo race's set-up: the session's words for a new gate, as before the first race */
void app_step_demo_next(void)
{
    app_w32(CTL_RUNNING, 0);
    app_w32(CTL_GO, 0);
    app_w32(CTL_READY, 0);
    app_w32(CTL_A38, 0);
    app_w32(CTL_STEP, 0);
    app_w32(CTL_FINAL_STEPS, 0);
    app_w32(SIM_IMG_END_OFFICIAL, 0);
    app_w32(SIM_IMG_END_ASKED, 0);
    app_w32(SIM_IMG_END_OVER, 0);
    s_demo_armed = 0;
    s_demo_why = 0;
    s_drove_at = 0;
    s_next_asked = 0;
    s_switch_asked = 0;
}

/* A course switch the player asked for (the picker's course, the lobby's) and not made yet: the shown demo race's. Such
 * a switch is never held: it runs to its cut first, and X's drive waits for it (app_menu.c drive_later, menu/README.md
 * "Driving the demo"), so a drive starts on the race that stays and no cut ever comes under a drive's flights; under the
 * drive at rest it is cut to (the D-pad's course, menu.c), the new race's seat the pad's from its first step */
int app_demo_switch_asked(void)
{
    if (!s_demo || app_race_background)
        return 0;
    return app_demo_switch_now || s_switch_asked ||
           (app_demo_switch_course >= 0 && (uint32_t)app_demo_switch_course != sim_img_race(SIM_IMG_RACE_COURSE));
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

int app_step_rows(const char *path)
{
    FILE *f = fopen(path, "rb");
    uint8_t h[16];
    if (!f || fread(h, 1, 16, f) != 16 || memcmp(h, "FZRW", 4) != 0) {
        fprintf(stderr, "piconet-native: %s is not a rows file (replay_rows.py)\n", path);
        return -1;
    }
    s_first = be32(h + 4), s_steps = be32(h + 8), s_mask = be32(h + 12);
    s_width = (uint32_t)__builtin_popcount(s_mask) * SIM_RECORD;
    s_rows = malloc((size_t)s_steps * s_width);
    if (!s_rows || fread(s_rows, s_width, s_steps, f) != s_steps) {
        fprintf(stderr, "piconet-native: %s is cut short\n", path);
        return -1;
    }
    fclose(f);
    return 0;
}

/* beside the trace, FILE.states: the machines' blocks and progress records after each step, the core's
 * debug.traceStates form ("FZST", step, kind, size, the bytes; simcompare.py reads both) */
static FILE *s_states;
/* APP_TRACE_RACES=1 (a test: the live fade's two races at once): each race's lines into a file of its own, PATH.race<N>
 * and PATH.race<N>.states, N its id (app_races.h), so each can be compared with the same race alone */
static char s_trace_path[1000];
static struct { uint16_t id; FILE *t, *s; } s_race_trace[16];
static void trace_files(FILE **t, FILE **st)
{
    static int per = -1;
    if (per < 0)
        per = getenv("APP_TRACE_RACES") != NULL;
    *t = s_trace, *st = s_states;
    if (!per || !s_trace)
        return;
    const uint16_t id = (uint16_t)(app_inst_now() >> 16);
    int k = 0;
    while (k < 16 && s_race_trace[k].id && s_race_trace[k].id != id)
        k++;
    if (k == 16)
        return;
    if (!s_race_trace[k].id) {
        char p[1100];
        snprintf(p, sizeof p, "%s.race%u", s_trace_path, id);
        s_race_trace[k].t = fopen(p, "w");
        snprintf(p, sizeof p, "%s.race%u.states", s_trace_path, id);
        s_race_trace[k].s = fopen(p, "wb");
        s_race_trace[k].id = id;
    }
    if (s_race_trace[k].t && s_race_trace[k].s)
        *t = s_race_trace[k].t, *st = s_race_trace[k].s;
}
int app_step_trace(const char *path)
{
    char st[1024];
    snprintf(s_trace_path, sizeof s_trace_path, "%s", path);
    s_trace = fopen(path, "w");
    snprintf(st, sizeof st, "%s.states", path);
    s_states = fopen(st, "wb");
    return s_trace && s_states ? 0 : -1;
}

static void put_be32(uint8_t *p, uint32_t v) { p[0] = v >> 24, p[1] = v >> 16, p[2] = v >> 8, p[3] = v; }

/* the line of the step just run: L a frame's last, F the first of a frame of several, M one between (the core's
 * debug.trace kinds, instruments.cpp Trace) */
static void trace_kind(char kind)
{
    if (!s_stepping)
        return;
    s_stepping = 0;
    FILE *tf, *sf;
    trace_files(&tf, &sf);
    if (tf) {
        fprintf(tf, "%u,%c,%08x,%u\n", s_last_step, kind, sim_checksum(app_arena), app_r32(SIM_CLOCK));
        fflush(tf);
        static uint8_t buf[30 * 0x1000];
        uint8_t h[16];
        const uint32_t n = sim_machine_state(app_arena, buf);
        memcpy(h, "FZST", 4), put_be32(h + 4, s_last_step), put_be32(h + 8, (uint32_t)kind), put_be32(h + 12, n);
        fwrite(h, 1, 16, sf), fwrite(buf, 1, n, sf), fflush(sf);
    }
}
static void trace_line(void) { trace_kind('L'); }

/* The original game's trace (--original-game --trace FILE; a test instrument, nothing without --trace): Piconet's
 * step never runs there, so the line and the .states row above are written once a GAME FRAME instead, at the frame's
 * end (app_frame, the game's VIWaitForRetrace), kind 'G', keyed by the program's frame number: frame,G,checksum,race
 * clock and "FZST", frame, 'G', size, the machines' blocks and progress records (none outside a race). It only reads
 * the game's memory. Two runs of the same pad script in lockstep give the same two files byte for byte whatever draws
 * them: the proof that the renderer leaves Classic's race as it was (sha256 of both files, GONE vs RUN) */
void app_step_trace_original_frame(uint64_t frame)
{
    extern int app_original_on;
    if (!app_original_on || !s_trace || !s_states)
        return;
    fprintf(s_trace, "%llu,G,%08x,%u\n", (unsigned long long)frame, sim_checksum(app_arena), app_r32(SIM_CLOCK));
    fflush(s_trace);
    static uint8_t buf[30 * 0x1000];
    uint8_t h[16];
    const uint32_t n = sim_machine_state(app_arena, buf);
    memcpy(h, "FZST", 4), put_be32(h + 4, (uint32_t)frame), put_be32(h + 8, (uint32_t)'G'), put_be32(h + 12, n);
    fwrite(h, 1, 16, s_states), fwrite(buf, 1, n, s_states), fflush(s_states);
}

/* One step at the simulation manager's call: the step word checked after it (one more than before), the trace's
 * bookkeeping, whether it counted the race clock (a step not its frame's last: sim_frame_site's `extra_on` count) */
static SIM_INST int s_running_now;

/* APP_STEP_TIME=1: each running step's time in sim_frame_site (the game's step alone, no drawing), told at exit as
 * the count, mean, median and 90th percentile (a measure of the generated code's speed, e.g. a memory rule's cost) */
#define STEP_TIMES_MAX 400000
static double *s_step_ns;
static uint32_t s_step_timed;
/* a heap sort of our own: never qsort with our comparator (handbook/app.md "ABI rules": on Windows the call faulted at
 * every APP_STEP_TIME run's stop, exit 70) */
static void step_time_sift(double *v, uint32_t root, uint32_t n)
{
    for (uint32_t c; (c = 2 * root + 1) < n; root = c) {
        if (c + 1 < n && v[c + 1] > v[c])
            c++;
        if (!(v[c] > v[root]))
            return;
        const double t = v[c];
        v[c] = v[root], v[root] = t;
    }
}
static void step_time_sort(double *v, uint32_t n)
{
    for (uint32_t i = n / 2; i-- > 0;)
        step_time_sift(v, i, n);
    for (uint32_t end = n; end-- > 1;) {
        const double t = v[0];
        v[0] = v[end], v[end] = t;
        step_time_sift(v, 0, end);
    }
}
static void step_time_report(void)
{
    if (!s_step_timed)
        return;
    double sum = 0;
    for (uint32_t i = 0; i < s_step_timed; i++)
        sum += s_step_ns[i];
    step_time_sort(s_step_ns, s_step_timed);
    fprintf(stderr, "app: step time: %u steps, mean %.1f us, median %.1f us, p90 %.1f us, total %.1f ms\n",
            s_step_timed, sum / s_step_timed / 1e3, s_step_ns[s_step_timed / 2] / 1e3,
            s_step_ns[(uint64_t)s_step_timed * 9 / 10] / 1e3, sum / 1e6);
}
static double step_now_ns(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}

static double step_now_ns_split(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
/* APP_FRAME_TIMES's split (app_main.c): this frame's time in the core's network hook (NetSync: the session, the undo
 * log, a restore), in its first step, in its further steps (each with its endtest, the delayed-free pass and the
 * machine table's sync), and the drawing's FIFO bytes and display-list calls made inside the further steps */
static double s_split_net, s_split_first, s_split_extra;
static uint64_t s_split_bytes, s_split_draws;
static int s_split_on = -1;
static int split_on(void)
{
    if (s_split_on < 0)
        s_split_on = getenv("APP_FRAME_TIMES") != NULL;
    return s_split_on;
}
/* ... and the game thread's own CPU time (app_main.c app_thread_cycles: its cycles) in the steps and in the hook */
double app_thread_cycles(void);
static double s_cpu_steps, s_cpu_net;
void app_step_cpu_split(double out[2])
{
    out[0] = s_cpu_steps, out[1] = s_cpu_net;
    s_cpu_steps = s_cpu_net = 0;
}
void app_step_split(double out[3], uint64_t gfx[2])
{
    out[0] = s_split_net, out[1] = s_split_first, out[2] = s_split_extra;
    gfx[0] = s_split_bytes, gfx[1] = s_split_draws;
    s_split_net = s_split_first = s_split_extra = 0;
    s_split_bytes = s_split_draws = 0;
}
/* where the game's thread is, for APP_SAMPLE's samples (app_main.c): 1 inside a step, 2 inside the network hook */
volatile int app_step_where;
static SIM_INST int s_rewinding;   /* the demo driven is rewound as a practice (drive_rewind below; 2: its last frame) */
static void net_timed(void)
{
    const int here = !app_races_on_runner() && !app_races_beside(), was = here ? app_step_where : 0;   /* (the game thread's place only) */
    if (here)
        app_step_where = 2;
    sim_untracked_write();    /* (the list the undo log reads as rollback starts: the sound heap and the rest) */
    if (s_rewinding && s_demo && !app_race_background) {   /* (the drive's practice: its step run again, its row) */
        app_core_drive_hook(1, NULL, 0, 0);
        if (here)
            app_step_where = was;
        return;
    }
    if (!split_on()) {
        app_core_net();
        if (here)
            app_step_where = was;
        return;
    }
    const double t0 = step_now_ns_split(), c0 = app_thread_cycles();
    app_core_net();
    if (here)
        app_step_where = was;
    s_split_net += step_now_ns_split() - t0;
    s_cpu_net += app_thread_cycles() - c0;
}

/* APP_MTX=check: the matrix library's check (ppc/ppc_mtx.c "the fast paths", ppc_mtx_check.h): every call of an entry
 * with a fast path runs both ways from the same memory and all they wrote is compared. Told at exit, a group a line:
 * "app: mtx check|GROUP|N calls|N fast path stored|N sent to the old code|N DIFFERING" and a last line with the sum.
 * A measuring build (-DAPP_MTX_AB, never the players') also takes APP_MTX=old (the old code only) and APP_MTX=ab:
 * each step runs on the old code or on the fast paths by a coin (xorshift), and the time of every running step past
 * step 500 is kept by kind (a frame's last step: a first run; a step before it: a run again) and by side, so the two
 * sides ran in the same process under the same load ("app: mtx ab" lines).
 * The same coin serves a build with second copies (tools/fastbuild.py FASTBUILD_LC_AB, which defines APP_MTX_AB here):
 * APP_COPIES=ab runs each step on the tracked units' first copies (the build's own flags) or on their second ones
 * (FASTBUILD_LC_AB's flags) and says "app: copies ab" lines; APP_COPIES=second runs every step on the second copies.
 * With per-machine rollback off only.
 * A build with -DPPC_MODE_CHECK (FASTBUILD_SIM_DEFS; ppc_ops.h) says at its end how many of ppc_ops.h's plain forms'
 * calls ran outside the sim's float mode: "app: float mode check|N calls|N OUTSIDE the sim's mode". */
static int s_mtx = -1;   /* 0 nothing, 1 a fixed mode, 2 ab */
extern uint64_t ppc_mode_check_n[2];   /* ppc_fp.c */
extern void *ppc_mode_check_first[8];
static void mode_check_report(void)
{
    fprintf(stderr, "app: float mode check|%llu calls|%llu OUTSIDE the sim's mode\n", (unsigned long long)ppc_mode_check_n[0],
            (unsigned long long)ppc_mode_check_n[1]);
    for (int i = 0; i < 8 && ppc_mode_check_first[i]; i++)
        fprintf(stderr, "app: float mode check: outside the mode at code address %p\n", ppc_mode_check_first[i]);
}
#ifdef APP_MTX_AB
static int s_ab_copies;   /* the coin picks the copies (sim_ab_side), not the matrix library's mode */
#define MTX_AB_MAX 300000
static double *s_mtx_t[2][2];
static uint32_t s_mtx_n[2][2];
static uint32_t s_mtx_rng = 0x9E3779B9u;
/* (a sort of its own: on Windows the C library's qsort would call a comparator of the program's own convention) */
static void mtx_ab_sort(double *t, uint32_t n)
{
    for (uint32_t gap = n / 2; gap > 0; gap = gap == 2 ? 1 : (uint32_t)(gap / 2.2))
        for (uint32_t i = gap; i < n; i++) {
            const double v = t[i];
            uint32_t j = i;
            for (; j >= gap && t[j - gap] > v; j -= gap)
                t[j] = t[j - gap];
            t[j] = v;
        }
}
#endif
static void mtx_report(void)
{
    static const char *const groups[PPC_MTX_GROUPS] = {PPC_MTX_GROUP_NAMES};
#ifdef APP_MTX_AB
    static const char *const kinds[2] = {"first run", "run again"};
    for (int k = 0; k < 2 && s_mtx == 2; k++) {
        double med[2] = {0, 0}, mean[2] = {0, 0}, p10[2] = {0, 0}, trim[2] = {0, 0};
        for (int m = 0; m < 2; m++) {
            const uint32_t n = s_mtx_n[k][m];
            if (!n)
                continue;
            mtx_ab_sort(s_mtx_t[k][m], n);
            double sum = 0, ts = 0;
            for (uint32_t i = 0; i < n; i++)
                sum += s_mtx_t[k][m][i];
            for (uint32_t i = n / 10; i < n - n / 10; i++)
                ts += s_mtx_t[k][m][i];
            med[m] = s_mtx_t[k][m][n / 2], mean[m] = sum / n, p10[m] = s_mtx_t[k][m][n / 10];
            trim[m] = ts / (n - 2 * (n / 10));
        }
        const char *const old = s_ab_copies ? "second" : "old", *const fast = s_ab_copies ? "first" : "fast";
        fprintf(stderr, "app: %s ab|%s|%s n %u median %.1f us mean %.1f trimmed %.1f p10 %.1f|%s n %u median %.1f us mean %.1f "
                        "trimmed %.1f p10 %.1f|%s against %s: median %+.2f%% mean %+.2f%% trimmed %+.2f%% p10 %+.2f%%\n",
                s_ab_copies ? "copies" : "mtx", kinds[k], old, s_mtx_n[k][0], med[0] / 1e3, mean[0] / 1e3, trim[0] / 1e3, p10[0] / 1e3,
                fast, s_mtx_n[k][1], med[1] / 1e3, mean[1] / 1e3, trim[1] / 1e3, p10[1] / 1e3, fast, old, med[0] ? 100 * (med[1] / med[0] - 1) : 0, mean[0] ? 100 * (mean[1] / mean[0] - 1) : 0,
                trim[0] ? 100 * (trim[1] / trim[0] - 1) : 0, p10[0] ? 100 * (p10[1] / p10[0] - 1) : 0);
    }
#endif
    if (ppc_mtx_mode != 1)
        return;
    unsigned long long sum[4] = {0, 0, 0, 0};
    for (int g = 0; g < PPC_MTX_GROUPS; g++) {
        const uint64_t *n = ppc_mtx_check_n[g];
        fprintf(stderr, "app: mtx check|%s|%llu calls|%llu fast path stored|%llu sent to the old code|%llu DIFFERING\n", groups[g],
                (unsigned long long)n[0], (unsigned long long)n[1], (unsigned long long)n[2], (unsigned long long)n[3]);
        for (int i = 0; i < 4; i++)
            sum[i] += n[i];
    }
    fprintf(stderr, "app: mtx check: %llu calls, %llu fast path stored, %llu sent to the old code, %llu DIFFERING%s\n", sum[0], sum[1],
            sum[2], sum[3], ppc_mtx_fast ? "" : " (this build has no fast paths)");
}
static void mtx_start(void)
{
    const char *e = getenv("APP_MTX");
    s_mtx = 0;
    if (ppc_mode_check_n[0])
        app_at_end(mode_check_report);
#ifdef APP_MTX_AB
    const char *const copies = getenv("APP_COPIES");
    if (copies && !e) {
        e = copies;
        if (!strcmp(e, "second"))
            sim_ab_side = (uint8_t *)1;
        else if (!strcmp(e, "ab"))
            s_ab_copies = 1;
        fprintf(stderr, "app: copies: APP_COPIES=%s\n", e);
    }
#endif
    if (!e)
        return;
    if (!strcmp(e, "check"))
        s_mtx = 1, ppc_mtx_mode = 1;
#ifdef APP_MTX_AB
    else if (!strcmp(e, "old"))
        s_mtx = 1, ppc_mtx_mode = 2;
    else if (!strcmp(e, "ab")) {
        s_mtx = 2;
        for (int k = 0; k < 2; k++)
            for (int m = 0; m < 2; m++)
                s_mtx_t[k][m] = malloc(MTX_AB_MAX * sizeof(double));
    }
#endif
    if (s_mtx) {
        fprintf(stderr, "app: mtx: APP_MTX=%s\n", e);
        app_at_end(mtx_report);
    }
}

/* THE ONE WRITER OF THE CHASE RECORD's SEAT (render1-vk142, from render1-vk132's chase_on_own_seat; the owner on try copy
 * 9: "The camera is sitting behind another machine, then jumps to mine"). The game sets its chase camera up behind machine 0
 * at the race's set-up (on a console the player's own: port 0's) and turns it to the race's seat only as its countdown starts
 * (step 184 online): a player whose seat is not 0 saw seat 0's machine from the scene load's cut until then. Here, after each
 * step of a race of ours until it runs (its phase before the race's: the set-up, the intro, the countdown), the chase record
 * follows the view's seat (sim_image.h sim_seat_view, the one answer: the player's seat, a replay's racer watched, a watch's
 * racer); every kind alike. Picture only (the camera record, which no step of the race reads); not while the image's own
 * cameras have the view (+56: they write their racer themselves), nor before the race's machines are there */
static void chase_follows_view(uint32_t step)
{
    if (!sim_img_race_on() || !sim_img_machine_n() || sim_g32(SIM_SEAT_SPECTATING) != 0 || sim_g16(SIM_PHASE) == 0x29)
        return;
    const uint32_t cb = app_r32(SIM_BSS(0xF68)), cr = app_r32(SIM_BSS(0xF6C));
    const int seat = sim_seat_view();
    if (!cb || !cr || app_g(cb + 0x48)[0] != 0 || seat < 0 || (uint32_t)seat >= sim_img_machine_n() || app_r16(cr + 2) == (uint32_t)seat)
        return;
    if (!sim_on_worker)
        app_say("step %u: the chase camera followed seat %d before the race runs: the view's seat %d from here", step,
                (int)(int16_t)app_r16(cr + 2), seat);
    app_w16(cr + 2, (uint16_t)seat);
}
/* THE SEAT CHECK (render1-vk142): once a shown frame of a race, the machine the view is on is the one answer's
 * (sim_seat_view), or a FAILURE line says which part went round it: the core's own twin (net::ViewedRacer with the
 * spectator's controls, app_core_seat_twin) or the camera's own record while the race runs on it: the chase camera's
 * racer (+2) behind the game's chase camera (mode 0, the image's cameras not spectating) and, while they spectate
 * (render1-vk154: the game's own spectate moves its camera off a racer that went out, sim_rules_spectate.c `watched`,
 * and the one answer must have moved with it), the chase record's racer in their chase mode or the TV cameras' racer
 * wanted (+8) in mode 9. A disagreement standing over CHECK_FRAMES shown frames is a failure (a follow's change is
 * written by its one writer within the frame; the game's own camera turns at its next step); said once a disagreement,
 * counted at the end. */
#define SEAT_CHECK_FRAMES 4
int app_core_seat_twin(void);   /* app_core.cpp: -2 not the core's race shown */
static uint32_t s_seat_fail, s_seat_frames;
static void seat_check_report(void)
{
    fprintf(stderr, "app: THE SEAT CHECK: %u shown race frames checked, %s%u\n", s_seat_frames, s_seat_fail ? "FAILURE " : "failures ",
            s_seat_fail);
}
void app_seat_check_frame(void)
{
    static int said, at_end;
    static uint32_t apart;
    if (!sim_img_race_on() || app_race_background || !sim_img_machine_n())
        return;
    if (!at_end)
        at_end = 1, app_at_end(seat_check_report);
    s_seat_frames++;
    const int view = sim_seat_view(), twin = app_core_seat_twin();
    const uint32_t cb = app_r32(SIM_BSS(0xF68)), cr = app_r32(SIM_BSS(0xF6C)), tv = app_r32(SIM_BSS(0xF70));
    const uint32_t mode = cb ? app_g(cb + 0x48)[0] : ~0u;
    const int spectating = sim_g32(SIM_SEAT_SPECTATING) != 0;
    int chase = -2;   /* (the camera record's racer, -2: none to hold it to) */
    if (sim_g16(SIM_PHASE) == 0x29 && mode == 0 && cr && (!spectating || sim_g32(SIM_IMG_SPEC_MODE) == SIM_IMG_SPEC_CHASE))
        chase = (int)(int16_t)app_r16(cr + 2);
    else if (sim_g16(SIM_PHASE) == 0x29 && mode == 9 && tv && spectating)
        chase = (int)(int16_t)app_r16(tv + 8);
    const int off = (twin != -2 && twin != view) || (chase != -2 && chase != view);
    apart = off ? apart + 1 : 0;
    if (!off)
        said = 0;
    else if (apart > SEAT_CHECK_FRAMES && !said) {
        said = 1, s_seat_fail++;
        app_say("THE SEAT CHECK: FAILURE: the view's seat %d (the one answer), the core's twin %d, the camera record's %d (%s), "
                "%u shown frames apart (step %u)", view, twin, chase, mode == 9 ? "the TV cameras'" : spectating ?
                "the spectate's chase" : "the chase", apart, app_r32(CTL_STEP));
    }
}
static int step_once(int extra)
{
    const uint32_t step = app_r32(CTL_STEP), clock = app_r32(SIM_CLOCK);
    if (s_mtx < 0)
        mtx_start();
#ifdef APP_MTX_AB
    double mtx_t0 = 0;
    int mtx_side = 0;
    if (s_mtx == 2 && s_running_now && step >= 500 && !sim_on_worker) {
        s_mtx_rng ^= s_mtx_rng << 13, s_mtx_rng ^= s_mtx_rng >> 17, s_mtx_rng ^= s_mtx_rng << 5;
        mtx_side = (int)(s_mtx_rng >> 16 & 1u);
        if (s_ab_copies)
            sim_ab_side = mtx_side ? NULL : (uint8_t *)1;
        else
            ppc_mtx_mode = mtx_side ? 0 : 2;
        mtx_t0 = step_now_ns();
    }
#endif
    static int timing = -1;
    if (timing < 0) {
        timing = getenv("APP_STEP_TIME") != NULL && (s_step_ns = malloc(STEP_TIMES_MAX * sizeof *s_step_ns)) != NULL;
        if (timing)
            app_at_end(step_time_report);
    }
    const double t0 = timing && s_running_now ? step_now_ns() : 0;
    const int here = !app_races_on_runner() && !app_races_beside();   /* (app_step_where: the game thread's place, APP_SAMPLE) */
    if (here)
        app_step_where = 1;
    /* (render1-vk41) APP_FRAME_TIMES's game split: the walk's tasks timed by group in the shown race's steps on this thread */
    sim_split_live = here && !app_race_background && split_on() && !sim_on_worker;
    const int stood = sim_frame_site(extra);
    sim_split_live = 0;
#ifdef APP_MTX_AB
    if (mtx_t0 != 0) {
        const double dt = step_now_ns() - mtx_t0;
        const int k = extra != 0;
        if (s_mtx_n[k][mtx_side] < MTX_AB_MAX)
            s_mtx_t[k][mtx_side][s_mtx_n[k][mtx_side]++] = dt;
    }
#endif
    if (here)
        app_step_where = 0;
    if (t0 != 0 && s_step_timed < STEP_TIMES_MAX)
        s_step_ns[s_step_timed++] = step_now_ns() - t0;
    s_clock_counted = app_r32(SIM_CLOCK) != clock;
    s_frame_steps++;
    chase_follows_view(step);
    if (s_running_now && !sim_frame_stands) {
        if (app_r32(CTL_STEP) != step + 1)
            app_fail("step %u: the step word is %u after the step", step, app_r32(CTL_STEP));
        s_last_step = step;
        s_stepping = 1;
        s_steps_run++;
    }
    return stood;
}

/* at exit and at a stop: the last step's line (its frame has run) */
void app_step_finish(void) { trace_line(); }
uint64_t app_step_count(void) { return s_steps_run; }
uint32_t app_step_last(void) { return s_last_step; }
/* 1 while the demo's race runs (past its gate): a race of the lobby is asked for only then (app_direct.c) */
int app_step_demo_running(void) { return s_demo && app_r32(CTL_RUNNING) != 0; }

/* the presentation's tasks in the step's walk: all of them (sim_frame.c's SKIP and EFFECTS rows) */
/* The game's own camera tasks (fn_1_90E0 the chase camera, fn_1_EE44 the TV cameras) advance the camera from its own
 * state: the menu's camera shown is put back out of the record before them and in again after them (menu.h
 * menu_game_camera_restore/apply; menu/README.md "The camera shown is the game's camera") */
static int presentation_task(uint32_t fn, uint32_t arg)
{
    if (sim_on_worker) {   /* (the rollback worker's steps: no menu camera is shown in a job's race, app_worker.cpp) */
        ((sim_fn_v1)sim_fn_host(fn))(sim_host(arg));
        return 1;
    }
    const uint32_t text = fn - SIM_TEXT(0);
    /* (not in a background race that has not raced yet: one booting or waiting at its gate, app_races.h, its control
     * block's running word 0 there. The menu's put-back there compared and wrote that race's record, so the shown race's
     * kept the menu's camera with its mode word 2, and a drive then landed on the game's cycling camera, not the chase
     * camera. A race that has run, the shown one or one going out under a cut's fade, keeps the hooks) */
    /* (nor in a race of the menu's still behind the demo, running to its GO there: the menu's camera is the demo's) */
    const int camera = (!app_race_background || (app_r32(CTL_RUNNING) != 0 && !app_races_bg_race() && !app_races_bg_view())) &&
                       (text == 0x90E0u || text == 0xEE44u);
    if (camera)
        menu_game_camera_restore();
    ((sim_fn_v1)sim_fn_host(fn))(sim_host(arg));
    if (camera)
        menu_game_camera_apply();
    return 1;
}

/* The rivals' smoothing (sim_step.h sim_rivals_draw; port/core/src/rivals.h): the shown race's displayed frame's last
 * step only (never the rollback worker's steps) */
static void rivals_draw(void)
{
    if (!sim_on_worker)
        app_core_rivals_draw();
}

/* A replay from the launch file: the core's session plays it, at the frame routine's network hook (netframe.py
 * `netsync`, fzgx::NetSync: StartPlayback's session words, TakeTheGo, LockstepFrame's official rows into the input
 * ring and the official end), where frame_entry.py calls it: the race-start gate's wait (`g_wait`) and before the
 * frame's step (`call1`). --rows and --demo keep their own words (below). */
void sim_rule_finwatch(void), sim_rule_hudstate(void), sim_rule_results_watch(void);   /* sim_rules_follow.c */
static int core_session(void)
{
    if (s_rows || s_demo || !app_core_session())
        return 0;
    if (app_core_stop_asked()) {   /* the core's stop (Host::RequestStop): a playback's end */
        app_say("the core asked the program to stop (exit code %d)", app_core_exit_code());
        app_step_finish();
        app_gfx_end();
        app_exit(app_core_exit_code());
    }
    /* the gate (frame_entry.py `gate_mode`, `g_wait`): on the course intro's last frame the game says ready and holds,
     * calling the network hook, until go */
    const int16_t phase = (int16_t)app_r16(SIM_PHASE);
    if (app_r32(CTL_GATE_ON) != 0 && (int16_t)app_r16(GAME_MODE) == 2 && phase == 0x27 &&
        app_r32(INTRO_COUNTDOWN) == 1 && app_r32(CTL_GO) == 0) {
        /* (a race of the menu's whose course intro is skipped waits here, behind the demo, until it is shown: its go
         * and first step, the countdown, in its first frame shown; app_races.h app_races_bg_countdown) */
        if (app_races_bg_countdown() && !app_races_bg_scene_load())
            app_races_hold_gate();   /* (with a scene load it takes its go here, behind, and waits further on: below) */
        /* (a race of the lobby behind the demo says ready once it is warm, below: the relay's go is then its cut) */
        int ready = !app_races_bg_gate();
        app_w32(CTL_READY, (uint32_t)ready);
        /* a race over the relay waits here for the others' games (the server's ready time-out is 120 s); meanwhile
         * the lobby's link is served, as the launcher's runs beside the game (its pings answered, its frames read) */
        const double since = step_now_ns();
        uint32_t n = 0;
        while (app_r32(CTL_GO) == 0) {
            sim_untracked_write();
            if (!ready && app_races_gate_warm((step_now_ns() - since) / 1e9))
                app_w32(CTL_READY, 1), ready = 1;
            app_core_net();
            if (app_core_stop_asked())
                return core_session();
            /* a race of the lobby still behind the demo (app_races.h): the thread back to the shown demo until the
             * next frame's slice; its frames serve the lobby's link and the window meanwhile */
            if (app_races_bg_gate()) {
                if (app_r32(CTL_GO) != 0)
                    break;   /* (the go came in this call: no frame given away first) */
                if (step_now_ns() - since > 150e9)
                    app_fail("the race-start gate: the core's session never said go in 150 s (behind the demo)");
                app_races_gate_wait();
                continue;
            }
            /* a view's live lobby race (README-views.md "The live lobby view"): its runner's turn back until its next
             * field, one relay call a field (no lobby link here: that is the shown race's thread's) */
            if (app_races_bg_view()) {
                if (app_r32(CTL_GO) != 0)
                    break;
                app_races_view_wait("its gate, for the relay's go");
                continue;
            }
            if ((++n & 63u) == 0) {
                app_lobby_frame();
                if (step_now_ns() - since > 150e9)
                    app_fail("the race-start gate: the core's session never said go in 150 s");
            }
        }
        if (app_races_bg_gate())
            app_races_gate_went();   /* (the go came behind the demo: the cut, in this frame; then its first step) */
        if (app_races_bg_view())
            app_races_view_went();   /* (a view's live lobby race: its catch-up from here) */
        app_say("the gate: the core's go (race clock %u)", app_r32(SIM_CLOCK));
        {
            void app_dvd_mark(const char *what);
            app_dvd_mark("the race's go");
        }
    }
    /* `call1`: the network hook before the frame's step, `finwatch` (frame_hud.py: the local racer's finish, at every
     * step boundary), then `endtest` (its answer kept for `extra_cut`) */
    /* (render1-vk127) a race of the lobby run on behind the demo, unseen (app_races_behind_unseen: the go came before the
     * world change may cut): its frame waits for the relay's official frame here, its thread given back to the shown
     * race meanwhile, not inside the hook (whose wait held the demo's frames 53-61 ms a slice: the 240 walk lt3). The
     * hook then runs as ever, its wait found met. */
    /* (render1-vk160) and so does a view's live lobby race (on its runner: its runner given back until its next field),
     * and neither for 0.1 s only: a frame beside the shown one cannot stand (sim_frame_stands is the shown race's alone:
     * a stand there ran its step on no row of its own, THE STAND CHECK), so it waits here until its frame is here, or
     * until the core says the hook is to end the race (a relay lost for good, a hand-back: fzgx::RelayFrameHere) */
    if (app_races_behind_unseen() || app_races_bg_view()) {
        while (!app_core_relay_frame_here()) {
            if (app_races_behind_unseen())
                app_races_wait_behind();
            else if (app_races_bg_view())
                app_races_view_wait("its relay's official frame");
            else
                break;
        }
    }
    net_timed();
    sim_rule_finwatch();
    s_endtest = sim_img_endtest(0);
    return 1;
}

/* frame_entry.py's `extra` .. `extra_end`: the K further steps of a frame (control +8, a rollback's re-simulation or a
 * catch-up), after its first. Before each: `endtest_extra` and `extra_cut` (a step that made the race look over ends the
 * frame there), the game's delayed-free pass fn_1_4928, the race clock (sim_frame_site(1) counted it already for the
 * step just run: endtest_extra's "one behind" is that count), on the last one `filters` (sim_frame_site(0): the whole
 * filter, +460), the network hook, the step; +16 counts them, +12 is 1 throughout. */
static void trace_kind(char kind);
static void extra_steps_run(void);
void app_audit_begin(void), app_audit_end(void);   /* app_audit.c (tests: APP_RERUN_AUDIT) */
int app_partial_task(uint32_t mgr, uint32_t node, uint32_t arg, uint32_t filter);   /* app_partial.cpp (SysV) */
static void extra_steps(void)
{
    if (app_r32(CTL_EXTRA) == 0)
        return;
    if (!split_on())
        return extra_steps_run();
    gfx_counts a, b;
    gfx_get_counts(&a);
    const double net0 = s_split_net, t0 = step_now_ns_split(), cnet0 = s_cpu_net, c0 = app_thread_cycles();
    extra_steps_run();
    s_split_extra += step_now_ns_split() - t0 - (s_split_net - net0);
    s_cpu_steps += app_thread_cycles() - c0 - (s_cpu_net - cnet0);
    gfx_get_counts(&b);
    s_split_bytes += b.stream_bytes - a.stream_bytes;
    s_split_draws += b.draws - a.draws;
}
static void extra_steps_run(void)
{
    app_w32(CTL_RESIMULATING, 1);
    for (;;) {
        app_races_catch_up_step();   /* (a race catching up behind the demo: the thread back once its slice is used) */
        const int counted = s_clock_counted;
        const int was = s_endtest;
        s_endtest = sim_img_endtest(counted ? 0u : 1u);
        if (s_endtest && !was) {   /* extra_cut: no step after this one; they count as never simulated (+492) */
            app_audit_end();
            app_w32(CTL_EXTRA, 0);
            app_w32(CTL(492), app_r32(CTL_STEP));
            if (counted)   /* the frame function counts the step just run itself, as after a frame's last step */
                app_w32(SIM_CLOCK, app_r32(SIM_CLOCK) - 1u);
            break;
        }
        ((void (*)(void))sim_fn_host(SIM_TEXT(0x4928)))();   /* extra_on: the delayed-free pass */
        const int last = app_r32(CTL_EXTRA) == 1;
        trace_kind(s_frame_steps == 1 ? 'F' : 'M');
        app_os_mapping_sync();   /* (the machine table's view: any store the step before made under it) */
        app_audit_end();         /* (tests, app_audit.c: from a step run again to the next hook, as the worker runs it) */
        net_timed();             /* extra_sync: the network hook (ExtraStep: the step's row, its undo entry) */
        if (!last)
            app_audit_begin();
        sim_rule_finwatch();     /* finwatch: the boundary after the hook (a rollback put the memory back inside it) */
        step_once(!last);
        app_w32(CTL(16), app_r32(CTL(16)) + 1u);
        app_w32(CTL_EXTRA, app_r32(CTL_EXTRA) - 1u);
        if (app_r32(CTL_EXTRA) == 0)
            break;
    }
    app_audit_end();
    app_w32(CTL_RESIMULATING, 0);
    app_core_extra_end();   /* `extra_end`'s store, the core's call (the scrubber's StepsDone after a race-over cut) */
}

/* The rollback worker's steps (app_worker.cpp; the recomp's W runs the image's own frame routine from its job's network
 * hook, port/moderngekko rollback_worker.cpp Run): as the frame runs them from `call1`'s network hook on, with every
 * step a step before its frame's last (the core keeps control +8 high on W, rollback_worker.cpp W_EXTRA): `call1`'s
 * finwatch and endtest, the frame's first step, then extra_steps_run's loop (endtest_extra and its cut, the delayed-free
 * pass, the machine table's view, the network hook, finwatch, the step, +16 and +8), the hook W's own
 * (app_worker_hook: 0, the job's steps are run). No trace and nothing of the frame's own: the program's state outside the
 * worker's arena is the game's thread's (app_audit.c found what a step run again reaches). */
int app_worker_hook(void);                   /* app_worker.cpp (SysV) */
void app_worker_give_up(const char *why);    /* app_worker.cpp: the job ends here, never returns */
int app_worker_front(void);                  /* app_worker.cpp: these steps are the replay's front edge's */
void app_worker_front_over(void);            /* ... whose race ended: its last step is taken; never returns */
static int worker_step(void)
{
    const uint32_t step = app_r32(CTL_STEP), clock = app_r32(SIM_CLOCK);
    sim_frame_site(1);
    if (app_r32(CTL_STEP) != step + 1)
        app_worker_give_up("the step word did not move by one");
    return app_r32(SIM_CLOCK) != clock;
}
void app_step_worker(void)
{
    app_audit_begin();   /* (tests, app_audit.c: a job on the game's thread; app_worker.cpp opens it around its calls) */
    sim_rule_finwatch();
    int endtest = sim_img_endtest(0);
    int counted = worker_step();
    app_w32(CTL_RESIMULATING, 1);
    for (;;) {
        const int was = endtest;
        endtest = sim_img_endtest(counted ? 0u : 1u);
        if (endtest && !was) {   /* extra_cut: the race's end cut the frame's steps (the recomp's W gives up there too) */
            if (app_worker_front()) {
                /* the replay's front edge (port/core/src/scrub_front.cpp): the race's end is the replay's. As
                 * extra_steps_run's cut leaves the memory: the frame function counts the step just run itself */
                if (counted)
                    app_w32(SIM_CLOCK, app_r32(SIM_CLOCK) - 1u);
                app_worker_front_over();
            }
            app_worker_give_up("the race's end cut W's steps");
        }
        ((void (*)(void))sim_fn_host(SIM_TEXT(0x4928)))();   /* extra_on: the delayed-free pass */
        app_os_mapping_sync();
        if (!app_worker_hook())
            return;
        sim_rule_finwatch();
        counted = worker_step();
        app_w32(CTL(16), app_r32(CTL(16)) + 1u);
        app_w32(CTL_EXTRA, app_r32(CTL_EXTRA) - 1u);
    }
}

/* Rewinding the drive (menu/README.md "Rewinding the drive"; the owner, 2026-11-19: "the main menu should have the
 * ability to rewind as well. Maybe the C-Stick to do this? Only when driving of course. It should pass as an easy to enter
 * practice mode"): while the player drives, the demo race is a practice of the core's own (practice_session.cpp Drive*:
 * Practice's undo log, keys, line and Rewind over this race; no second rewind), the C-stick its controls. It begins at
 * the step the seat becomes the pad's and its hook runs before every step after the demo's row is in the ring (the row
 * it runs live, `rec`: the pad's record), and in every step it runs again (net_timed). When the seat goes back (START)
 * with the picture at an earlier moment, one more frame runs the race on from that moment at once, on the CPU's row ("the
 * AI drives": the hand-back as ever), then it is dropped, every entry and key with it; at the front it is dropped at
 * once. The demo's own course switch never comes under it (held while driving and DRIVE_GRACE steps after); the D-pad's
 * drops it as it is asked (below), and the new course's race begins its own. */
static void drive_rewind(int drive, const uint8_t *rec)
{
    if (app_race_background)
        return;
    void app_garage_memory(double *commit_mib, double *working_mib);   /* app_races.c: the process's (the log's) */
    double commit, working;
    /* steps the pad has driven: the buffer begins at the second. Begun at the first, its moments had the chase camera's
     * record (.bss 0xF6C, +0xA8) still in the demo's own mode 2, where fn_1_90E0 steps +0xA4 through the TV camera's
     * transitions (camera_update_transition): every moment shown after a rewind had the CPU demo's cycling camera, not
     * the drive's (mode 0 from the seat's first step's frame on; a run 2026-11-19, the view 0 to 4 over one scrub). */
    static SIM_INST int s_seated;
    /* (a course switch the player asked for under the drive, the D-pad's: the rewind is the old course's, dropped as it is
     * asked and never begun again in this race; the new race's begins afresh, menu.c "The D-pad's course") */
    if (drive && app_demo_switch_asked())
        drive = 0;
    s_seated = drive ? s_seated + 1 : 0;
    if (drive && !s_rewinding && s_seated >= 2) {
        app_garage_memory(&commit, &working);
        sim_untracked_write();   /* (what the undo log never rolls back, read as it starts: the sound system's memory, the
                                  * face board's, the file loader's, as for every practice and replay. Without it the
                                  * drive's log took them all and a rewind put the music's players back: owner 11-19,
                                  * "Rewinding broke the music") */
        app_core_drive_start();
        s_rewinding = 1;
        app_say("step %u: the drive's rewind begins (the process's commit %.0f MiB)", app_r32(CTL_STEP), commit);
    }
    if (!s_rewinding)
        return;
    sim_untracked_write();   /* (each frame's hook as net_timed's: the ranges a restore leaves, as they are now) */
    if (drive) {
        app_core_drive_hook(0, rec, app_pad_drive_c_stick(), app_pad_drive_c_stick_y());
        return;
    }
    if (s_rewinding == 1 && app_core_drive_give_back()) {
        s_rewinding = 2;
        app_core_drive_hook(0, rec, app_pad_drive_c_stick(), app_pad_drive_c_stick_y());   /* (rec: "the AI drives" now) */
        return;
    }
    double app_seam_now(void);
    const double t0 = app_seam_now();
    app_core_drive_stop();   /* (its log's memory is freed on the core's freer thread: rollback.cpp Freer) */
    const double took_ms = (app_seam_now() - t0) * 1e3;
    s_rewinding = 0;
    app_garage_memory(&commit, &working);
    app_say("step %u: the drive's rewind is dropped in %.1f ms (the process's commit %.0f MiB)", app_r32(CTL_STEP), took_ms,
            commit);
}
/* (the C-stick is the drive's rewind, save and load in the drive and a practice: the pad's owner's, app_padowner.c) */
uint32_t app_step_race_clock(void) { return app_r32(SIM_CLOCK); }   /* (menu.c: the drive's timeline, as the pause menu's) */
/* the drive's picture stands (paused, scrubbing, counting down): the race's sounds let down as a practice's pause */
int app_drive_rewound(void)
{
    uint32_t first, front, shown, figure, save;
    int mode;
    return s_rewinding && app_core_drive_view(&first, &front, &shown, &mode, &figure, &save) && mode != 0;
}

/* (render1-vk41) APP_FRAME_TIMES's game split (app_main.c): the shown race's step site, its entry and its end */
static int step_site_body(void);
void app_split_site(int end);
/* Tests: the game's one-shot sounds in the log (sim_rules_mute.c; only while the image logs are on) */
extern void (*sim_sound_say)(uint32_t value, uint32_t step, int again, int dropped);
static void sound_say(uint32_t value, uint32_t step, int again, int dropped)
{
    app_say("sim: sound %08X at step %u%s%s", value, step, again ? " (run again)" : "", dropped ? ", dropped" : "");
}
int app_step_site(void)
{
    if (!sim_sound_say)
        sim_sound_say = sound_say;   /* (once, before the first step: sim/step-host-data.tsv frozen) */
    const int timed = split_on() && !app_race_background;
    if (timed)
        app_split_site(0);
    const int stood = step_site_body();
    if (timed)
        app_split_site(1);
    return stood;
}
static int step_site_body(void)
{
    /* the race's own drawn places back where the rivals' smoothing drew others in the frame before (rivals.h, the image's
     * smooth_restore): before anything of this frame's steps reads them, the core's hook first */
    app_core_rivals_restore();
    /* (render1-vk145) a demo race behind the menu, past its gate: once its machine rests it waits here until shown, and the
     * menu starts over it then, as at its gate before (app_races.h app_races_bg_settled) */
    if (!app_race_background && s_demo && app_r32(CTL_RUNNING) != 0)
        app_races_boot_step();
    if (app_race_background && s_demo && app_r32(CTL_RUNNING) != 0 && app_races_bg_settled()) {
        app_races_hold_settled();
        extern void app_menu_start(void);
        app_menu_start();
    }
    trace_line();
    app_os_mapping_sync();   /* the machine table's mapping takes any store the game made under it (app_os.c) */
    /* sites.py `frame` before the frame routine, in its order: the countdowns' and the game mode's blocks, the story's
     * pictures, the results screen's packed pictures and the monitors' frames, on the black frame before the start gate
     * (each tests its own frame; sim_rules_mines.c, sim_rules_preload.c) */
    {
        void sim_rule_mines_preload(void), sim_rule_mode_preload(void), sim_rule_mode_story(void);
        void sim_rule_results_preload(void), sim_rule_monitors_preload(void);
        sim_rule_mines_preload();
        if (s_demo && app_demo_attract && app_r32(CTL_RUNNING) == 0) {
            void sim_rule_mines_preload_demo(void);   /* (the demo's attract start has no phase 0x27: its race start's) */
            sim_rule_mines_preload_demo();
        }
        sim_rule_mode_preload();
        sim_rule_mode_story();
        sim_rule_results_preload();
        sim_rule_monitors_preload();
    }
    /* (stored only when they change: the rollback worker's steps read them at the same time) */
    if (sim_presentation_task != presentation_task)
        sim_presentation_task = presentation_task;
    if (sim_machines_task != app_partial_task)
        sim_machines_task = app_partial_task;   /* per-machine rollback (app_partial.cpp): a race of the core's session */
    if (sim_rivals_draw != rivals_draw)
        sim_rivals_draw = rivals_draw;   /* the rivals' smoothing (rivals.h) */
    /* frame_entry.py's press of A, on entry (before `speccontrols` and the gate): control +0xA34 1 (the core's PRESS_A:
     * session.cpp passes a racer's results pages in time) presses A on port 0 for this frame, held and newly pressed
     * (.bss 0x9F8 and 0xA00, bit 0x100), and goes back to 0 */
    if (app_r32(CTL(0xA34)) != 0) {
        app_w32(CTL(0xA34), 0);
        app_w16(SIM_BSS(0x9F8), (uint16_t)(app_r16(SIM_BSS(0x9F8)) | 0x100u));
        app_w16(SIM_BSS(0xA00), (uint16_t)(app_r16(SIM_BSS(0xA00)) | 0x100u));
    }
    const int core = core_session();
    /* a playback session from the first hook (StartPlayback): the session and the gate */
    if ((s_rows || s_demo) && app_r32(CTL_SESSION) == 0) {
        app_w32(CTL_SESSION, 1);
        app_w32(CTL_GATE_ON, 1);
        if (s_demo)
            app_say("the session starts (the demo race: seat 0 driven by its CPU, no end)");
        else
            app_say("the session starts (a playback of %u steps, seats %08X)", s_steps, s_mask);
    }
    /* racetasks (frame_tasks.py), the frame routine's entry in a session: the no-pause rule flag */
    if (app_r32(CTL_SESSION) != 0 && app_r32(CTL_NO_PAUSE_OFF) == 0)
        app_w32(SIM_RULE, app_r32(SIM_RULE) | 0x08000000u);
    /* the gate (frame_entry.py): the course intro's last frame; the playback's go is already there (TakeTheGo) */
    /* the demo's attract start (app_demo_attract: the set-up as the title's, no course view, sim_demo_rules) has no
     * course intro: its gate is the race start's phase (0x28, then 0x29 the next frame), once the image's seat
     * routines are in their hooks (app_direct.c's install, the frame after the set-up made the machines) */
    const int16_t phase = (int16_t)app_r16(SIM_PHASE);
    static SIM_INST int16_t s_phase_said = -2;
    if (s_demo && phase != s_phase_said) {
        extern uint64_t app_frame_number(void);
        gfx_counts c;
        gfx_get_counts(&c);   /* the copy to the display: --shots counts copies, which stop while the game loads */
        app_say("the race's phase 0x%X at frame %llu, copy %llu (race clock %u, seat routines %s, seat 0's speed %08X)", phase,
                (unsigned long long)app_frame_number(), (unsigned long long)c.xfb_copies, app_r32(SIM_CLOCK),
                app_seat_routines_on() ? "on" : "off", sim_img_machine_n() ? app_r32(sim_img_machine(0) + 0x17C) : 0);
        s_phase_said = phase;
    }
    const int gate = s_demo && app_demo_attract ? (phase == 0x28 || phase == 0x29) && app_seat_routines_on()
                                                : phase == 0x27 && app_r32(INTRO_COUNTDOWN) == 1;
    if ((s_rows || s_demo) && app_r32(CTL_RUNNING) == 0 && gate) {
        /* (a demo race behind the menu takes its go here and waits further on, once its machine rests: above) */
        const int settles = app_race_background && s_demo && app_races_bg_settles();
        if (app_race_background && !settles)
            app_races_hold_gate();   /* a background race waits here, loaded, until it is shown (app_races.h) */
        app_w32(CTL_READY, 1);
        /* TakeTheGo's word (session.cpp): 1 for a replay played as the race (the rows), 0 for the demo, a race of ours
         * as a Solo race is (sim_rules_spectate.c reads it; the D-pad's right and left switch no machine in either:
         * sim_seat.c leaves the image's switch out) */
        app_w32(CTL_A38, s_rows ? 1 : 0);
        app_w32(CTL_STEP, 0);
        app_w32(CTL_RUNNING, 1);
        app_w32(CTL_GO, 1);
        extern uint64_t app_frame_number(void);
        app_say("the gate: the go, step 0 (race clock %u, frame %llu)", app_r32(SIM_CLOCK), (unsigned long long)app_frame_number());
        if (s_demo && !app_race_background)
            app_races_boot_go();   /* (render1-vk145: the boot's demo unseen until its machine rests; app_races.h) */
        if (s_demo && !settles) {
            extern void app_menu_start(void);
            app_menu_start();   /* --menu: the start menu over the demo race from its first step */
        }
    }
    const int running = app_r32(CTL_RUNNING) != 0;
    /* A game mode's first person view (app_mirror.h app_mirror_mode_fpv: the fork's party.fzmode, the viewed racer's
     * TEXT reads FPV): the shown race's camera held in view 0 by the game's own setter (fn_1_715C, as the demo's drive
     * below; the view is the record's +0xA4), and the view it had given back when the word goes. The race does not
     * read the view (raceview.py: a replay in another view gives the same checksums). */
    if (running && !app_race_background) {
        static int16_t s_fp_was = -1;   /* the view before the mode took it; -1: not taken */
        const uint32_t cr = app_r32(SIM_BSS(0xF6C));
        if (cr) {
            typedef void (*fn_view)(int32_t, int32_t);
            const int16_t v = (int16_t)app_r16(cr + 0xA4);
            if (app_mirror_mode_fpv()) {
                if (v != 0) {
                    if (s_fp_was < 0) {
                        s_fp_was = v;
                        app_say("step %u: the game mode's first person view: from view %d", app_r32(CTL_STEP), v);
                    }
                    ((fn_view)sim_fn_host(SIM_MAIN_REL + SIM_REL_TEXT + 0x715Cu))(0, 0);
                }
            } else if (s_fp_was >= 0) {
                /* given back, and again through FP_BACK frames should the view read as the first person's once more
                 * (the owner, 2026-12-13: an effect must be undone "even while the machine is being restored": a
                 * wreck's and a restore's cameras are the game's own, and the view word may be written under them) */
                enum { FP_BACK = 240 };
                static int s_fp_left;
                if (s_fp_left == 0) {
                    s_fp_left = FP_BACK;
                    app_say("step %u: the game mode's first person view is over: back to view %d", app_r32(CTL_STEP), s_fp_was);
                }
                if (v != s_fp_was && (v == 0 || s_fp_left == FP_BACK))
                    ((fn_view)sim_fn_host(SIM_MAIN_REL + SIM_REL_TEXT + 0x715Cu))(0, s_fp_was);
                if (--s_fp_left == 0)
                    s_fp_was = -1;
            }
        }
    }
    /* A game mode's speed bomb begins to burn for the viewed racer (app_mirror.h app_mirror_mode_bomb: the fork's
     * party.fzmode): Blood Falcon laughs (the owner, 2026-12-13), the laugh of the film before story chapter 6
     * (app_sound.c app_sound_laugh: read from the disc while such a mode's race runs, so it is there when wanted).
     * Not again within LAUGH_GAP steps. Sound alone: nothing of the race is read from it. */
    if (running && !app_race_background) {
        enum { LAUGH_GAP = 420 };
        void app_sound_laugh(int play);
        static uint32_t s_step_was, s_laugh_next;
        static int s_bomb_was;
        const uint32_t step = app_r32(CTL_STEP);
        if (step < s_step_was)   /* (another race) */
            s_laugh_next = 0, s_bomb_was = 0;
        s_step_was = step;
        if (app_mirror_mode_left() >= 0 || app_mirror_mode_boost() >= 0)   /* (a timed mode of the fork's: have the laugh read) */
            app_sound_laugh(0);
        /* A wreck in a mode that says so (app_mirror.h app_mirror_mode_dead; the owner, 2026-12-13: "the black death
         * screen, going black and mute abruptly, with a funny text"): every sound out while the sign stands, never
         * longer than DEAD_MOST steps in a row (a sign left standing must not leave the program silent) */
        {
            enum { DEAD_MOST = 20 * 60 };
            void app_sound_mode_mute(int on);
            static uint32_t s_dead_steps;
            s_dead_steps = app_mirror_mode_dead() ? s_dead_steps + 1 : 0;
            app_sound_mode_mute(s_dead_steps > 0 && s_dead_steps < DEAD_MOST);
        }
        /* The own machine's alarm at its last energy in such a mode (the owner, 2026-12-13: "in critical state I do
         * not hear my own machine beep, only the others"; then, of a tick of ours, "the wrong sound"). The game's
         * alarm (fn_1_A3C78, called from each car's effects under 25 energy, every 15 frames under 15) plays its
         * sound 0xA9090F00 only for a car one of its sound channels holds as a player's (main.rel .bss 0x6EA98:
         * +0x82C the channels, +0x74C each 0x14: +1 the car, +2 in use). Where no channel holds the own machine
         * the program plays that same sound through the game's own player (fn_1_A2D84), at the game's pace, while
         * the own machine drives at 1.5 energy or less in a race whose TIME LEFT or BOOST IN label reads. */
        {
            static uint32_t s_low_steps;
            static int s_low_said;
            const int own = sim_seat_own();
            int low = 0, games = 0;
            if ((app_mirror_mode_left() >= 0 || app_mirror_mode_boost() >= 0) && own >= 0 && !app_mirror_mode_dead()) {
                const uint32_t M = sim_img_machine((uint32_t)own), sound = SIM_BSS(0x6EA98);
                const uint32_t car = app_r16(M + 4);
                low = sim_gf(M + SIM_IMG_MACHINE_ENERGY) <= 1.5f && !(app_r32(M) & (0x80u | 0x800u | 0x10000u));
                const int n = (int8_t)(uint32_t)sim_g8(sound + 0x82C);
                for (int i = 0; i < n && i < 4; i++)
                    games |= (uint32_t)sim_g8(sound + 0x74C + 0x14u * (uint32_t)i + 1) == car && (uint32_t)sim_g8(sound + 0x74C + 0x14u * (uint32_t)i + 2) != 0;
                if (low && !s_low_said) {
                    s_low_said = 1;
                    app_say("step %u: the own machine's alarm: seat %d, car %u, the game's %d sound channels hold cars %u %u %u %u "
                            "(in use %u %u %u %u): the alarm is %s",
                            step, own, car, n, (uint32_t)sim_g8(sound + 0x74D), (uint32_t)sim_g8(sound + 0x761), (uint32_t)sim_g8(sound + 0x775), (uint32_t)sim_g8(sound + 0x789),
                            (uint32_t)sim_g8(sound + 0x74E), (uint32_t)sim_g8(sound + 0x762), (uint32_t)sim_g8(sound + 0x776), (uint32_t)sim_g8(sound + 0x78A),
                            games ? "the game's own" : "played by the program");
                    fflush(stderr);
                }
            }
            if (!low)
                s_low_said = 0;
            s_low_steps = low ? s_low_steps + 1 : 0;
            if (low && !games && s_low_steps % 15 == 1)
                ((void (*)(uint32_t))sim_fn_host(SIM_TEXT(0xA2D84)))(0xA9090F00u);
        }
        /* The boost held off while a mode's label reads BOOST IN (app_mirror.h app_mirror_mode_boost; the owner,
         * 2026-12-13: "unlock the boost only after 45 seconds"): the mode language can take a seat's boost for the
         * rest of a race (`boost s off`) and has no word that gives it back, so the program sets that word's bits for
         * every seat each step while the label reads and clears them the step it is gone. A function of the race's
         * own memory, step by step: a rewind and a replay see the same. Only a race whose label read so is touched.
         * The game's own first-lap rule (the rule word's bit 0x10: app_core.h app_core_boost_from_start) is cleared
         * each step the label reads and set the step it goes, so the game's YOU GOT BOOST POWER and its coloured
         * bar come then and not at the start (the owner, 2026-12-13); the mode shows the label from the countdown
         * on, so the bit is gone before GO. */
        {
            /* (s_held: 0 a race without the label, 1 held, 2 given. Given, the rule's bit is set again every step
             * of that race, while the mode's TIME LEFT reads: whatever clears it must not take the boost back) */
            static int s_held;
            const int hold = app_mirror_mode_boost() >= 0;
            const int given = !hold && s_held && app_mirror_mode_left() >= 0;
            if (hold || given) {
                const uint32_t word = app_core_mode_boost_word();
                if (word)
                    /* (bits 30 and 31 are no seat's, for hud_move.cpp: 30 the held bar's look, 31 this mode's own
                     * places, the DISTANCE part's nudge) */
                    app_w32(word, hold ? 0xFFFFFFFFu : 0x80000000u);
                const uint32_t rules = app_core_boost_from_start(!hold);
                if ((hold ? 1 : 2) != s_held) {
                    app_say("step %u: the game mode's boost is %s (the rule word was %08x)", step,
                            hold ? "held off (BOOST IN)" : "given", rules);
                    fflush(stderr);
                }
            }
            s_held = hold ? 1 : given ? 2 : 0;
        }
        const int bomb = app_mirror_mode_bomb() > 0;
        if (bomb && !s_bomb_was && step >= s_laugh_next) {
            app_sound_laugh(1);
            s_laugh_next = step + LAUGH_GAP;
            app_say("step %u: the game mode's speed bomb burns: the laugh", step);
        }
        s_bomb_was = bomb;
    } else {
        void app_sound_mode_mute(int on);
        app_sound_mode_mute(0);   /* (no race shown: nothing of a mode's mutes) */
    }
    if (s_rewinding && !app_race_background && (!running || !s_demo || core)) {   /* (the drive's race gone under it) */
        app_core_drive_stop();
        s_rewinding = 0;
        app_say("the drive's rewind is dropped: its race is no longer the demo's running race");
    }
    /* (running with the core: the core's session wrote the step's rows and the official end, LockstepFrame) */
    if (running && !core) {
        const uint32_t step = app_r32(CTL_STEP);
        if (s_demo) {
            /* the demo: seat 0's record "the AI drives" into the ring at the step's slot; the pad's while the player
             * drives it */
            uint8_t *rec = app_g(SIM_INPUTS + ((step & 1023u) * 30u + SIM_DEMO_SEAT) * SIM_INPUT_SLOT);
            static SIM_INST int s_drove;   /* (each race its own: under a switch's live fade both step) */
            /* the camera view (the game's own up/down: fn_1_ABAC, rule-sites-picture.tsv vo_port, vo_bits): the
             * demo's at X, given back at START by the game's own setter (fn_1_715C, which also switches the engine's
             * sound class on leaving view 0), so the demo's camera after the drive is the one it had */
            {
                static int s_was;
                static int16_t s_view = -1;
                const int now = app_menu_driving();
                const uint32_t cr = app_r32(SIM_BSS(0xF6C));
                /* (render1-vk153) given back at START's first step again: START's flight no longer reads the game's camera
                 * (its source is the camera shown at the press, carried on: menu.c title_flight), so the setter's cut of
                 * the game's camera is under the flight, unseen (render1-vk145 had held it to the landing for a live source) */
                if (now && !s_was && cr && s_view < 0)
                    s_view = (int16_t)app_r16(cr + 0xA4);
                else if (!now && cr && s_view >= 0) {
                    const int16_t v = (int16_t)app_r16(cr + 0xA4);
                    if (v != s_view) {
                        typedef void (*fn_view)(int32_t, int32_t);
                        ((fn_view)sim_fn_host(SIM_MAIN_REL + SIM_REL_TEXT + 0x715Cu))(0, s_view);
                        app_say("step %u: the drive is over: the camera view back from %d to the demo's %d", step, v, s_view);
                    } else
                        app_say("step %u: the drive is over: the camera view is the demo's %d already", step, v);
                    s_view = -1;
                }
                s_was = now;
            }
            /* the player's own controller options of the game (its button settings, stick calibration and dead zones:
             * core.h DriveControllerOptions) from X on, the save read again at each X: the game's input layer makes the
             * pad's record by them, as in every race of the menu's, where the core writes them (boot.cpp
             * WriteControllerOptions). The demo is no race of the core's, so before 0.7.34 the drive had the game's
             * defaults (a player's report: "it does not use your calibrated control stick and customized button
             * layout"). Written from X, through the flight, so the seat's first record has them. A course change is a
             * new race (app_races.h: a fresh boot, the game's defaults in it): written there from its first step shown,
             * through every load under the drive (padfix-2: test_drive_controls_course_change.py). The edge is the
             * shown race's alone: a race loading behind (on a thread of its own) steps here too, and its steps once
             * cleared it, so the save was read again at every shown step of a switch (a file read and a line each). */
            if (!app_race_background) {
                static int s_opts_was;
                const int now = app_demo_driving();
                if (now)
                    app_core_drive_controls(!s_opts_was);
                s_opts_was = now;
            }
            /* (the CPU drives on through the flight from X: the pad's record only once it has landed, the owner 11-15) */
            /* (and not through a scene load under the drive: the AI drives from its way out to the moment after its
             * hand-back's "1", the new race's seat too: menu.c "Driving through a load") */
            const int drive = app_demo_driving() && app_menu_drive_seated() && !app_menu_drive_ai() && app_pad_game_read();
            if (drive) {
                memcpy(rec, app_g(PAD_RECORD), SIM_RECORD);
                s_drove_at = step + 1;
            } else
                sim_demo_record(rec);
            if (drive != s_drove) {
                extern uint64_t app_frame_number(void);
                app_say("step %u (frame %llu): seat 0 is %s", step, (unsigned long long)app_frame_number(),
                        drive ? "the player's (the pad's record)" : "its CPU's again (the AI drives)");
            }
            s_drove = drive;
            drive_rewind(drive, rec);
            /* APP_DRIVE_LOG=1 (tests): seat 0 every 30 steps from a drive's start to 600 steps after it (its record,
             * speed, steering, accelerator, energy, flags, place), and at once on a jump of its place (a restore) */
            static int log = -1;
            if (log < 0)
                log = getenv("APP_DRIVE_LOG") != NULL;
            if (log && s_drove_at && step < s_drove_at + 600 && sim_img_machine_n()) {
                const uint32_t M = sim_img_machine(0);
                static float last[3];
                float pos[3], d = 0;
                for (int k = 0; k < 3; k++)
                    pos[k] = sim_gf(M + 0x7C + 4u * (uint32_t)k), d += (pos[k] - last[k]) * (pos[k] - last[k]);
                if (step % 30 == 0 || d > 60.0f * 60.0f)
                    app_say("drive: step %u%s rec %02X %02X %02X %02X %02X %02X speed %.1f steer %.2f accel %.2f energy %.1f "
                            "flags %08X flags2 %08X at %.0f %.0f %.0f", step, d > 60.0f * 60.0f ? " JUMP" : "", rec[0], rec[1],
                            rec[2], rec[3], rec[4], rec[5], sim_gf(M + 0x17C), sim_gf(M + 0x1FC), sim_gf(M + 0x200),
                            sim_gf(M + SIM_IMG_MACHINE_ENERGY), app_r32(M), app_r32(M + SIM_IMG_MACHINE_FLAGS2), pos[0], pos[1], pos[2]);
                memcpy(last, pos, sizeof last);
            }
        } else {
            if (step < s_first || step - s_first >= s_steps) {
                app_say("step %u: past the rows' last step (%u); the program ends", step, s_first + s_steps - 1);
                app_step_finish();
                app_gfx_end();
                app_exit(0);
            }
            /* LockstepFrame: the official row into the ring at the step's slot (player seats), the official end */
            const uint8_t *row = s_rows + (size_t)(step - s_first) * s_width;
            for (uint32_t seat = 0, k = 0; seat < 30; seat++)
                if (s_mask >> seat & 1)
                    memcpy(app_g(SIM_INPUTS + ((step & 1023u) * 30u + seat) * SIM_INPUT_SLOT), row + SIM_RECORD * k++,
                           SIM_RECORD);
        }
        app_w32(SIM_IMG_END_OFFICIAL, step + 1);
        app_w32(CTL_FINAL_STEPS, step);
    }
    /* tests: APP_GATE_DUMP=PREFIX, the arena before each race's step 0 (app_dump_arena: PREFIX-N.ram/.l1/.win, N from 1),
     * every race's (the demo's, a playback's, the core's), once a race */
    {
        static __thread int s_dumped;   /* (the thread's: a view's runner has its own) */
        if (!running)
            s_dumped = 0;
        else if (!s_dumped && app_r32(CTL_STEP) == 0 && getenv("APP_GATE_DUMP")) {
            static int gates;
            char prefix[1024];
            snprintf(prefix, sizeof prefix, "%s-%d", getenv("APP_GATE_DUMP"), ++gates);
            app_dump_arena(prefix);
            s_dumped = 1;
        }
    }
    /* tests: APP_MOMENT_DUMP_DRAWN=STEP:PREFIX[,..], as APP_MOMENT_DUMP's but before a frame's steps, the frame before
     * having shown the moment before STEP and drawn it: PREFIX-drawn-live-STEP, PREFIX-drawn-stand-STEP-N (N 1, 30) */
    if (running) {
        static const char *spec = (const char *)1;
        static int stands_n;
        static uint32_t stand_at = ~0u;
        if (spec == (const char *)1)
            spec = getenv("APP_MOMENT_DUMP_DRAWN");
        const uint32_t now = app_r32(CTL_STEP);
        for (const char *p = spec; p && *p;) {
            char *end;
            const unsigned long at = strtoul(p, &end, 0);
            const char *colon = *end == ':' ? end + 1 : NULL;
            const char *next = colon ? strchr(colon, ',') : NULL;
            if (colon && at == now) {
                char prefix[1024];
                const int n = next ? (int)(next - colon) : (int)strlen(colon);
                if (s_race_stands)
                    stands_n = stand_at == now ? stands_n + 1 : 1, stand_at = now;
                else
                    stand_at = ~0u;
                if (s_race_stands)
                    snprintf(prefix, sizeof prefix, "%.*s-drawn-stand-%u-%d", n, colon, now, stands_n);
                else
                    snprintf(prefix, sizeof prefix, "%.*s-drawn-live-%u", n, colon, now);
                if (!s_race_stands || stands_n == 1 || stands_n == 30) {
                    app_dump_arena(prefix);
                    app_say("step %u: the arena dumped to %s (APP_MOMENT_DUMP_DRAWN)", now, prefix);
                }
            }
            p = next ? next + 1 : NULL;
        }
    }
    /* a race of the menu's behind the demo whose start a scene load covers: on past its gate, its first steps unseen, it
     * waits at its first frame with the race's chase camera, the first that draws the machine (app_races.c
     * app_races_bg_scene_load); shown, it runs on from there (its next step the shown frame's). "With the race's chase camera": the
     * camera's mode is the chase's (state +0x48 == 0, set by the countdown's first frame) AND one countdown step has run
     * in it (the countdown word below 420), so the chase camera task fn_1_90E0 has made the chase record of the player's
     * view (the race start's camera set-up took the view) and the starter (Starter fn_1_1049E0, at the count 420) has
     * placed itself in front of the machine from that record. Measured (runs base1, before1): at the countdown's first
     * frame the chase record is not yet the race's (the menu's camera framing it read nothing), and a starter set up in
     * a shown step whose record held a camera of ours (its kind +0xA8 = 2, fn_1_6514 not 1) never placed itself: the
     * three monitors never came. One step more unseen: the race stands at step 3, countdown 419 (step + countdown 422).
     * Since 2026-11-19 (the owner: the race is never held) the scene load's swing ends at OUT's end exactly on this step's
     * chase camera, read from the race waiting here (menu.c sl_chase_behind), and from the cut the race runs, its camera
     * the game's own: steps 1 and 2 (the intro's TV camera, no machine drawn) and 3 (the camera the swing ends on) unseen */
    if (running && core && app_race_background && (int16_t)app_r16(SIM_PHASE) == 0x28 && app_races_bg_scene_load()) {
        const uint32_t cams = app_r32(SIM_BSS(0xF68));   /* (the cameras' objects: +0 the state, its +0x48 the mode) */
        if (cams && !(app_r32(cams) & 0x80000000u) && (int8_t)(app_r32(cams + 0x48) >> 24) == 0 &&
            app_r16(SIM_MAIN_REL + SIM_START_COUNTDOWN) < 420u)
            app_races_hold_scene_load();
    }
    /* the frame's steps: its first (with K further steps, as one of them: the image's `replay`, filter 1), then those */
    s_running_now = running;
    s_frame_steps = 0;
    effects_rng_put_back(running);   /* (a standing frame before: its drawing's pulls taken back, above) */
    /* a frame that stands for its relay (the core's net::FrameStands: an online race's frame with no undo log whose
     * official frame is not here): no step runs, nothing of the race, the frame drawn (sim_frame.c) */
    sim_frame_stands = running && core && !app_race_background && app_core_frame_stands();
    const double first0 = split_on() ? step_now_ns_split() : 0, cfirst0 = first0 != 0 ? app_thread_cycles() : 0;
    const double cnet_first0 = s_cpu_net;
    int stood = step_once(app_r32(CTL_EXTRA) != 0);
    if (first0 != 0) {
        s_split_first += step_now_ns_split() - first0;
        s_cpu_steps += app_thread_cycles() - cfirst0 - (s_cpu_net - cnet_first0);
    }
    if (running && (core || (s_rewinding && s_demo)))
        extra_steps();
    if (s_frame_steps > 1)
        stood = app_r32(SIM_IMG_STOOD) != 0;
    /* The race stands: a practice (Solo's race) paused, scrubbed or counting down to its resume (the core's bar not
     * heard: app_core_race_stands), or a mode's pause (the step stood). Its sounds are let down for it and the music plays
     * on, as the game's own pause stops its race sounds (app_sound.c, "the race's sounds under the menus"), and the
     * motors are held still, as the game's paused frame stops them all (fn_1_37AA8: fn_1_F7578, PADControlAllMotors;
     * app_input.c rumble_allowed). The race itself is the core's and the image's as before: nothing here writes the
     * game's memory. */
    if (!app_race_background) {
        void app_sound_race_stands(int stands);
        int app_pause_quit(void);   /* (QUIT on the pause menu: the race runs on under the hand-back's fade, unheard) */
        s_race_stands = running && (stood || app_core_race_stands() || app_pause_quit() || app_drive_rewound());
        app_sound_race_stands(s_race_stands);
    }
    effects_rng_hold(running);
    /* tests: APP_MOMENT_DUMP=STEP:PREFIX[,STEP:PREFIX], the arena after a frame's steps once they leave the moment before
     * STEP on screen (the step word STEP): PREFIX-live-STEP or PREFIX-stand-STEP-N (a standing frame: a practice's
     * pause; N counts them), app_dump_arena's .ram/.l1/.win. A straight run's moment against the same moment shown
     * after a rewind: what the picture is drawn from (pausemenu README) */
    if (running) {
        static const char *spec = (const char *)1;
        static int stands_n;
        if (spec == (const char *)1)
            spec = getenv("APP_MOMENT_DUMP");
        const uint32_t now = app_r32(CTL_STEP);
        for (const char *p = spec; p && *p;) {
            char *end;
            const unsigned long at = strtoul(p, &end, 0);
            const char *colon = *end == ':' ? end + 1 : NULL;
            const char *next = colon ? strchr(colon, ',') : NULL;
            if (colon && at == now) {
                char prefix[1024];
                const int n = next ? (int)(next - colon) : (int)strlen(colon);
                static uint32_t stand_at = ~0u;
                if (s_race_stands)
                    stands_n = stand_at == now ? stands_n + 1 : 1, stand_at = now;
                else
                    stand_at = ~0u;
                if (s_race_stands)
                    snprintf(prefix, sizeof prefix, "%.*s-stand-%u-%d", n, colon, now, stands_n);
                else
                    snprintf(prefix, sizeof prefix, "%.*s-live-%u", n, colon, now);
                if (!s_race_stands || stands_n == 1 || stands_n == 30) {   /* (a standing moment: its first frame, its 30th) */
                    app_dump_arena(prefix);
                    app_say("step %u: the arena dumped to %s (APP_MOMENT_DUMP)", now, prefix);
                }
            }
            p = next ? next + 1 : NULL;
        }
    }
    /* tests: APP_SHOW_LOG=1, the moment each displayed frame of a race leaves on screen (the step word after its steps),
     * so that a picture of a straight run and one of a rewound run can be paired by the moment they show */
    static int show_log = -1;   /* (a test's switch, read once) */
    if (show_log < 0)
        show_log = getenv("APP_SHOW_LOG") != NULL;
    if (running && show_log) {
        extern uint64_t app_frame_number(void);
        gfx_counts c;
        gfx_get_counts(&c);   /* (--shots counts the copies to the display: this frame's is the next) */
        app_say("show: frame %llu copy %llu step %u %s", (unsigned long long)app_frame_number(), (unsigned long long)c.xfb_copies + 1,
                app_r32(CTL_STEP), s_race_stands ? "stands" : "live");
    }
    /* frame_entry.py `done`, after the frame's steps: `finwatch` (the boundary after the frame's last step), `hudstate`
     * (port 0's HUD from the local racer) and `results_watch` (the results' cameras), sim_rules_follow.c */
    {
        void sim_rule_spectate(void);   /* sim_rules_spectate.c: `spectate`, before finwatch as in `done` */
        /* tests: APP_NO_SPECTATE=1, the local racer never watches (its own camera to the results, as before the
         * port): a race's trace with it against the same race watched */
        static int off = -1;
        if (off < 0)
            off = getenv("APP_NO_SPECTATE") != NULL;
        /* (a race of the core's session only: the demo race behind the menu is a session too, and its seat 0 out
         * would hand the menu's race to the spectator's cameras) */
        if (!off && core)
            sim_rule_spectate();
        /* (for the log, the shown race's: the local racer's finish or going out, and how many still race) */
        static uint32_t s_kind;
        const uint32_t kind = running ? app_r32(SIM_IMG_FINISH_KIND) : 0;
        if (!app_race_background && kind != s_kind) {
            if (kind != 0 && sim_img_machine_n() != 0) {
                uint32_t racing = 0;
                for (uint32_t i = 0; i < sim_img_machine_n(); i++)
                    racing += !(app_r32(sim_img_machine(i)) & SIM_IMG_MACHINE_FLAG_FINISHED) && !sim_img_out(sim_img_machine(i), 1);
                const uint32_t progress = app_r32(sim_img_machine(sim_img_slot(4)) + SIM_IMG_MACHINE_PROGRESS);
                app_say("step %u: the local racer %s, place %u of %u; %u still race", app_r32(CTL_STEP),
                        kind == 1 ? "has finished" : "is out", progress ? app_g(progress + SIM_IMG_PROGRESS_RANK)[0] + 1u : 0u,
                        sim_img_machine_n(), racing);
            }
            s_kind = kind;
        }
        static int s_watching;
        const int watching = running && app_r32(CTL(248)) >= 180u;
        if (!app_race_background && watching != s_watching) {
            if (watching)
                app_say("step %u: the local racer %s: it watches the race from here, racer %u first", app_r32(CTL_STEP),
                        app_r32(SIM_IMG_FINISH_KIND) == 1 ? "has finished" : "is out", app_r32(CTL(252)));
            else
                app_say("step %u: no longer watching (the local racer races again, or the race is over)", app_r32(CTL_STEP));
            s_watching = watching;
        }
    }
    sim_rule_finwatch();
    sim_rule_hudstate();
    sim_rule_results_watch();
    /* frame_entry.py `done`'s `leave` (frame_tasks.py), after the frame's steps: in a session, once the results screens'
     * state (main.rel .bss 0x8E51D, fn_1_14A028's block) is 8, leaving (the A on every racer's page), the player is
     * done: +0xA30 = 1, which the core's network hook takes (session.cpp LeaveTheResults: its stop). Without it the
     * game went on to its practice menu (Retry, Settings, Select Course, Quit) and Retry raced again in the session */
    if (app_r32(CTL_SESSION) != 0 && app_g(SIM_BSS(0x8E51D))[0] == 8)
        app_w32(CTL(0xA30), 1);
    {
        void sim_rule_spechud(void);   /* `done`'s last: the spectator's HUD (sim_rules_spectate.c) */
        if (core)
            sim_rule_spechud();
    }
    static int seat_debug = -1;   /* (a test's switch, read once) */
    if (seat_debug < 0)
        seat_debug = getenv("APP_SEAT_DEBUG") != NULL;
    if (running && seat_debug && s_last_step % 120 == 0) {
        const uint32_t M = sim_img_machine(0);
        app_say("step %u: seat 0 M 0x%08X flags %08X pad %d ctl %08X %08X %08X %08X speed? %08X slot4 %u slot40 %08X rec %02X%02X",
                s_last_step, M, app_r32(M), (int8_t)app_g(M + SIM_IMG_MACHINE_PAD)[0], app_r32(M + 0x1F4), app_r32(M + 0x1F8),
                app_r32(M + 0x200), app_r32(M + 0x204), app_r32(M + 0x17C), sim_img_slot(4), sim_img_slot(40),
                app_g(SIM_INPUTS + ((s_last_step & 1023u) * 30u) * SIM_INPUT_SLOT)[0],
                app_g(SIM_INPUTS + ((s_last_step & 1023u) * 30u) * SIM_INPUT_SLOT)[1]);
        for (uint32_t q = 0; q < 3; q++) {
            const uint32_t N = sim_img_machine(q);
            app_say("  seat %u: flags %08X km/h %08X base %08X max %08X steer %08X flags2 %08X pos %08X %08X", q, app_r32(N), app_r32(N + 0x17C),
                    app_r32(N + 0x224), app_r32(N + 0x22C), app_r32(N + 0x1FC), app_r32(N + 0x58C), app_r32(N + 0x7C), app_r32(N + 0x84));
        }
    }
    if (s_demo && !app_race_background)   /* (the shown race's: its kept mask is the process's) */
        app_hud_parts(running);   /* (the HUD's one answer's parts: the drive's speed alone, app_hud.c) */
    if (running)
        camera_log();
    picture_said(running);
    /* the demo's course switch: after its frames the race hands back (sim_demo_end; app_direct.c sets the next up) */
    /* (held while the player drives, and DRIVE_GRACE steps after for the demo's own switch: the switch's fade never cuts
     * in on driving; a switch the player asked for is not held by the grace, and X's drive waits for it) */
    /* With two races (app_races.h) the next course loads beside this one from its frames' end on, and the cut to it
     * comes under the same hold */
    /* (held too while the player is in an online lobby, its page or the Garage from it: the owner, 2026-11-15, the
     * background is not to move under the vote and the chat. The lobby's own course still moves it (app_menu.c
     * lobby_course), and so does the player's own ask (the D-pad's course or the picker's while no course is drawn:
     * render1-vk137; the owner, 2026-11-29: "before the course is drawn it could be anything"): only the demo's own switch
     * at its frames' end is held there) */
    /* (the lobby's course, app_menu.c lobby_course: the switch to it at once, the seamless one when it can, and its cut
     * not held by the lobby; once the course shown is it, the switch is done) */
    const int in_lobby = menu_online_in_lobby();
    /* The picker's course (app_demo_switch_now, app_menu.c): the switch at once, to the course asked (app_direct.c
     * app_demo_course_next); a background race that took another course already is let go first. With a course kept
     * (app_demo_course_pick) the demo's frames switch nothing: it races on there */
    int switch_now = 0;
    if (running && s_demo && app_demo_switch_now && !app_race_background && !sim_demo_ending()) {
        app_demo_switch_now = 0, switch_now = 1, s_switch_asked = 1;
        if (s_next_asked && app_races_next_taken()) {
            app_races_drop();
            app_races_demo_back();
            app_say("step %u: the picker's course: the background race loaded for another course is let go", s_last_step);
        }
        s_next_asked = 0;
        app_say("step %u: the picker's course: the course switch now", s_last_step);
    }
    const int lobby_switch = app_demo_switch_course >= 0 && (uint32_t)app_demo_switch_course != sim_img_race(SIM_IMG_RACE_COURSE);
    /* (a race not shown never asks: the outgoing race of a live fade races on behind the new one until it has faded) */
    /* (nor while a race of the menu's is asked: it loads behind this demo race, which races on to its cut: app_direct.c) */
    if (running && s_demo && !app_race_background && !app_menu_racing() &&
        (switch_now || lobby_switch || s_next_asked || (app_demo_frames && s_last_step + 1 >= app_demo_frames && !app_demo_course_pick)) &&
        !sim_demo_ending()) {
        char why[64];
        if (lobby_switch) {
            app_demo_course_next = app_demo_switch_course;   /* (asked each step: the race set up next is on it) */
            snprintf(why, sizeof why, "the lobby's course %d", app_demo_switch_course);
        } else
            snprintf(why, sizeof why, switch_now ? "the picker asked" : "the demo race's %u frames are run", app_demo_frames);
        if (!s_next_asked && (!in_lobby || lobby_switch || s_switch_asked) && app_races_want_next()) {
            s_next_asked = 1;
            app_say("step %u: %s: the next course loads beside it", s_last_step, why);
        }
        /* (never under a drive's flights; under the drive at rest only the player's ask, the D-pad's course: the new race's
         * seat is the pad's from its first step, menu.c "The D-pad's course"; the grace after a drive holds only the
         * demo's own switch, not the player's ask) */
        const int asked = s_switch_asked || lobby_switch;
        const int held = (app_menu_driving() && !(asked && app_menu_drive_seated())) ||
                         (!asked && s_drove_at != 0 && s_last_step + 1 < s_drove_at + DRIVE_GRACE) || (in_lobby && !asked);
        if (!s_next_asked && !held) {
            void app_direct_hand_back(const char *why);   /* app_direct.c: the one exception, said */
            app_direct_hand_back("no second race can be had for the demo's next course");
            app_say("step %u: %s: the course switch (the game's hand-back)", s_last_step, why);
        }
        if (s_next_asked)
            app_races_want_cut(!held);   /* (the cut at a frame's end, its picture handed over: app_main.c) */
    }
    /* A race from the menu ends where the recomp's process ends (M0.md, "Deviations"): once the core asked to stop (the
     * results left: session.cpp LeaveTheResults), it hands back to the title by the hand-back the title's own demo
     * takes (its frame rule R+0xA8 returns 2: sim_demo.h, fn_1_36B10), before the game's practice menu (Retry,
     * Settings, Select Course, Quit) comes up. Tests: APP_RACE_HANDBACK_AT=N hands it back after step N the same way */
    {
        int app_menu_racing(void);
        static const char *at = (const char *)1;
        if (at == (const char *)1)
            at = getenv("APP_RACE_HANDBACK_AT");
        const int test = at && running && s_last_step + 1 >= (uint32_t)strtoul(at, NULL, 0);
        /* the coordinator said the lobby's race desynced (1), or the lobby moved on from the race this game watches (2):
         * stopped */
        const int desynced = app_lobby_race_stop();
        int app_pause_quit(void);                     /* app_pause.c: QUIT on our pause menu */
        int app_replays_quit(void);                   /* app_replays_play.c: B in a replay of the Replays page */
        const int quit = !app_race_background && (app_pause_quit() || app_replays_quit());   /* (the shown race's menus) */
        int app_direct_leave_asked(void);             /* app_direct.c: the player leaves a race of the lobby (it goes on) */
        const int leave = !app_race_background && !quit && app_direct_leave_asked();
        int app_direct_way_back(void);                /* app_direct.c: the way back as a world change has the race */
        if (!s_demo && app_menu_racing() && (app_core_menu_race_done() || test || desynced || quit || leave) && !sim_demo_ending() &&
            !(app_direct_way_back() && !app_race_background)) {
            app_core_race_handed_back();   /* (a race standing for its relay leaves rather than stand) */
            /* the race over (its results left, the relay or the lobby stopped it): the way back is the world change, the race
             * drawn on until the demo's next race is ready behind it (app_direct.c "The way back as a world change"). The
             * player leaving a race of the lobby (LEAVE RACE, B held over a watch, START off the own race done) is the same
             * way back (APP_WB_LEAVE). QUIT and B asked theirs at the press: here only when none could be had */
            if (!app_race_background && !quit && app_direct_way_back_ask(leave ? APP_WB_LEAVE : APP_WB_OVER)) {
                extern uint64_t app_frame_number(void);
                app_say("step %u: the race from the menu is over (%s, frame %llu): the way back is a world change", s_last_step,
                        leave ? "the player leaves it" : app_core_menu_race_done() ? "the player is done" : desynced == 1 ? "the race desynced"
                        : desynced ? "the race watched is over in the lobby" : "APP_RACE_HANDBACK_AT, a test",
                        (unsigned long long)app_frame_number());
                return stood;
            }
            app_w32(SIM_R + 0xA8u, SIM_DEMO_RULE_GUEST);
            void app_direct_hand_back(const char *why);   /* app_direct.c: the one exception, said */
            app_direct_hand_back("no way back as a world change could be had for the race's end");
            if (!app_race_background) {
                void app_direct_handing_back(void);   /* app_direct.c: the demo's next race loads behind the fade */
                app_direct_handing_back();
            }
            extern uint64_t app_frame_number(void);
            app_say("step %u: the race from the menu hands back to the title (%s, frame %llu)", s_last_step,
                    leave ? "the player leaves it" : app_core_menu_race_done() ? "the player is done" : desynced == 1 ? "the race desynced" : desynced ? "the race watched is over in the lobby" : quit ? "QUIT on the pause menu, or B in a replay"
                                              : "APP_RACE_HANDBACK_AT, a test",
                    (unsigned long long)app_frame_number());
        }
    }
    /* the demo's watchdog: said once; APP_DEMO_STRICT=1 (tests) stops on it */
    if (running && s_demo && !s_demo_armed) {
        const int16_t ph = (int16_t)app_r16(SIM_PHASE);
        s_demo_armed = ph == 0x28 || ph == 0x29;   /* the gate's own step is still the intro's phase 0x27 */
    }
    if (running && s_demo && s_demo_armed && !s_demo_why) {
        const char *why = sim_demo_check();
        if (why) {
            s_demo_why = why;
            app_say("step %u: the demo race is not what it should be: %s", s_last_step, why);
            if (getenv("APP_DEMO_STRICT"))
                app_fail("the demo's watchdog (APP_DEMO_STRICT)");
        }
    }
    return stood;
}

/* ---- the drawing ---- */
gfx_config app_gfx_config;
static int s_gfx_on;

void app_gx_ready(void)
{
    if (app_race_background) {   /* a background race's GXInit: its own devices only (app_races.h) */
        if (gfx_init_background() != 0)
            app_fail("a background race's drawing devices do not start");
        return;
    }
    if (s_gfx_on)
        return;
    if (app_settings_on()) {   /* Motion Blur as the settings have it before Aurora starts: off, no motion target is made */
        app_settings st;
        app_settings_get(&st);
        gfx_set_motion_blur(st.motion_blur);
        gfx_set_motion_blur_shutter_ms(st.motion_blur_shutter);
        gfx_set_per_pixel_lighting(st.per_pixel_lighting);
    }
    if (gfx_init(app_arena, &app_gfx_config) != 0) {
        const char *unmet = gfx_aurora_unmet();   /* (render1-vk96: a requirement the GPU lacks, named for the player) */
        if (unmet) {
            static char words[600];
            snprintf(words, sizeof words, APP_NAME " can't start: the graphics card or its driver lacks %s. A newer graphics "
                     "driver may have it.", unmet);
            app_start_why(words);
        }
        app_fail("the drawing does not start (gfx_init)%s%s", unmet ? ": the GPU lacks " : "", unmet ? unmet : "");
    }
    s_gfx_on = 1;
    void app_window_picture_up(void);
    app_window_picture_up();   /* Aurora has drawn its first picture (gfx_aurora.c's copy 0): the window's own black ends */
    app_say("GXInit done: the drawing's devices%s", app_gfx_config.aurora_library ? " and Aurora" : " (no Aurora)");
}

void app_gfx_end(void)
{
    app_os_mapping_report();
    if (!s_gfx_on)
        return;
    s_gfx_on = 0;   /* once: the frame limit calls it before exit, the atexit handler after */
    /* the sound first (render1-vega2): its SDL3 stream lives in Aurora's SDL, whose SDL_Quit in Aurora's stop frees it;
     * app_sound_end after that (the quick_exit handler on a replay's end) paused and destroyed the freed stream: exit 134
     * on Linux. Once only (the frame limit and app_original call it before this already) */
    void app_sound_end(void);
    app_sound_end();
    app_core_report();   /* the run ahead's lines (high refresh) */
    {
        void app_views_report(void);   /* app_views.c: each view's end line */
        app_views_report();
    }
    {
        void app_objects_say(void);   /* app_objects.c: the pictures between's object slots */
        app_objects_say();
        void app_sceneload_say(void);   /* app_sceneload.c: the scene load's numbers sent */
        app_sceneload_say();
        void app_flat_say(void);      /* app_flat.c: the pictures between's flat parts */
        app_flat_say();
        void app_tags_say(void);      /* app_tags.c: the name tags drawn, their slots told */
        app_tags_say();
        void app_menu_between_say(void);   /* app_menu.c: the one between's far end, against the next true picture's field */
        app_menu_between_say();
    }
    gfx_counts c;
    app_races_runners_idle();   /* (no view's field reads the drawing as it ends: app_races.c) */
    if (app_gfx_config.aurora_library)   /* test pictures: every queued frame drawn (a software renderer is slow) */
        gfx_wait_pictures(app_gfx_config.shot_count ? 170000 : 5000);
    gfx_get_counts(&c);
    app_say("drawing: %llu copies to the display, %llu draws, %llu draw-dones, %llu stream bytes",
            (unsigned long long)c.xfb_copies, (unsigned long long)c.draws, (unsigned long long)c.draw_done,
            (unsigned long long)c.stream_bytes);
    gfx_shutdown();
}

/* sites_hfr.py's plan reads the main loop's capture path word (.data 0x3D648): not 0, no pictures between (app-sites.tsv) */
uint32_t app_capture_word(void)
{
    return sim_g32(SIM_DATA(0x3D648));
}
