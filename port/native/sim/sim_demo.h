/* sim_demo.h: the demo race behind the start menu (scratchpad menu-demo SPEC.md, "The demo race"): one course, 30
 * machines, unlimited laps, seat 0 the player's own machine driven by its CPU driver (the camera's), never out, a race
 * that never ends. It is the game's own Practice free run, not a rule of ours (README.md, "The demo race"):
 *
 *   laps 0 and race type 3 in the race block (as port/core's files_match.cpp writes `laps 0`, the mode word `laps`
 *   at 0: "unlimited"): the set-up (fn_1_36330) then puts rule 0x04008050 in the race: 0x40 no finish (the finish
 *   test at 0x852B0 skips every machine), 0x8000 Restore (a crashed, fallen or broken-down machine is put back and is
 *   never out, fn_1_32600), 0x04000000 no time limit (the race-over test's 99-minute end, R+0xCC, is not taken),
 *   0x10 boosting on lap 1;
 *   seat 0's control record {0, 0x80, 0, 0, 0, 0} every step: "the AI drives" (sim_seat.c player_inputs), so the
 *   seat keeps the controls of the CPU driver the stand-in handed it to (fn_1_8D894) and the camera, which follows
 *   the stand-in seat, follows it.
 *
 * The functions only write those words and check the race keeps to them; the race itself is the game's.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_DEMO_H
#define SIM_DEMO_H
#include <stddef.h>
#include <stdint.h>
#include "sim_step.h"
#ifdef __cplusplus
extern "C" {
#endif

#define SIM_DEMO_SEAT 0u
#define SIM_DEMO_RULES 0x04008050u   /* what fn_1_36330 adds to the rule word for race type 3 (the free run) */

/* The race block's demo words, before the race is set up from it (the joined program: before app_direct's set-up
 * reads the block): +16 laps 0, +20 race type 3, +264 Restore 1, +304 flow 1 (the game's own out verdict, 1 in
 * every race of a build since the word came, raceend.py; with 0, the rule of the recordings made before it, f2 among
 * them, a machine that explodes or falls is retired even under Restore: f2 met it at step 78762, seat 0 destroyed in
 * contact), +308 mines that come back after SIM_DEMO_MINE_REGEN_MS (the host's rule, sim_rules_mines.c; the demo's
 * block of countdowns is taken at its race start, sim_rule_mines_preload_demo). Every other word (course, machines,
 * CPU level, seeds, grid) is the caller's. */
#define SIM_DEMO_MINE_REGEN_MS 200u   /* the lobby's default (fzmode `mine_regen on`): 12 steps */
void sim_demo_race_block(void);

/* ---- GX's own attract demo (the title module, fze.title.rel, which the native program does not have) ----
 * [code] decomp 5ccb4540, src/rel/title: the title's "logo" sub-mode (fn_8_BE4, title.c 357) draws the next demo's course
 * from the executable's generator and a table; its frame (fn_8_EC4, title.c 623) sets the race up and asks for the
 * "demo" sub-mode 0x9C, whose frame (fn_8_1394) runs MD_GAME's handlers inside MD_TITLE (fn_1_3F038). The rules
 * installer it passes (fn_8_784, _prolog.c 569) ORs 0x08200000 | 0x8109 into the rule word; of those the demo takes
 * the start: 0x1, no countdown and no course view (fn_1_36330: phase 0x28 at once, fn_1_395CC: no Starter tasks,
 * fn_1_39C60: 0x29 the next frame) and 0x100, nothing held before GO. Its frame rule (fn_8_4D8) hands the race back
 * after 11040 frames (title .data 0x3D8: {11040, 0}, {300, 6}; cmd 6 returns 2), and the title then draws the next
 * course. The pick, in the title's words: ((x >> 16 & 0x7FFF) >> 8) % 14 into its table (sim_demo_courses_game: its
 * case 14, Ordeal, cannot come up), x the generator after one step (x * 0x676A4B6B + 0x33CB). */
#define SIM_DEMO_ATTRACT_RULES 0x00000101u   /* fn_8_784's 0x1 and 0x100 */
#define SIM_DEMO_ATTRACT_FRAMES 11040u       /* fn_8_4D8's script: the frames of one demo race */
#define SIM_DEMO_ATTRACT_CASES 14u           /* fn_8_BE4's modulus */

/* ---- The demo's courses (the owner, 2026-11-15: "every legitimate course ... every single course we choose to
 * include in Quick Play") ----
 * A list of course entries the demo draws from and Solo's COURSE picker steps through. Two lists:
 *   sim_demo_courses_quickplay  the default: Quick Play's courses, the protocol's CoursePool.Default (the vote's pool,
 *                               the server's and the launcher's one list), with the protocol's names, generated into
 *                               the build (gen/sim_courses.h by sim/gen_courses.py): never a copy typed here
 *   sim_demo_courses_game       the title's own 14 (fn_8_BE4's table), names left to the game's table
 * An entry is a course, not a bare id: a game stage today (stage, the race block's course number); a custom course
 * (its own file) may become an entry later. sim_demo_courses_use picks the list (the program's --demo-courses), a
 * process-wide choice (every race of the process draws from it). */
typedef struct sim_demo_course {
    uint32_t stage;      /* the game's course number, as the race block's course word takes it */
    const char *name;    /* the name players know (the protocol's), or 0: the game's own table names it */
} sim_demo_course;
typedef struct sim_demo_courses {
    const char *what;    /* the list's name: "quickplay" or "game" */
    const sim_demo_course *at;
    uint32_t n;
} sim_demo_courses;
extern const sim_demo_courses sim_demo_courses_quickplay, sim_demo_courses_game;
void sim_demo_courses_use(const sim_demo_courses *list);
const sim_demo_courses *sim_demo_courses_now(void);
/* the list by its name ("quickplay", "game"), 0 for another */
const sim_demo_courses *sim_demo_courses_named(const char *what);

/* The title's draw of the next demo course from a generator word (advanced as the executable's 0x801A63C0 is): the
 * title's formula, ((x >> 16 & 0x7FFF) >> 8) % n, into the list in use (n its length; 14 for the game's, the title's
 * own modulus). The demo keeps its own word: the game's is race state, and the title draws from it only between
 * races. */
uint32_t sim_demo_attract_draw(uint32_t *generator);
/* Ours, not the game's: 0 for a course of the draw the native program cannot run yet; the app then draws again
 * (a switch: --demo-every-course keeps it). None now: 26 (bg_lig's course) stopped at fn_80078538, an asm-only
 * paired-single routine, until gfx_asm.c gave it and its strip routines in C (2026-11-14). */
int sim_demo_attract_course_ready(uint32_t course);

/* The course switch, by the game's own hand-back: sim_demo_end() asks for it; from then the race's frame rule
 * R+0xA8, sim_demo_rule (bound as the image address SIM_DEMO_RULE_GUEST), returns 2, and fn_1_36B10 hands the race
 * back as it does for the title's demo (the fade, .bss 0x25BA0, then MD_GAME's next mode, the setup block's +7).
 * sim_demo_check accepts the hand-back once it was asked. sim_demo_begin(): a new demo race, nothing asked. */
#define SIM_DEMO_RULE_GUEST 0x8180FFF0u      /* the native program's own key in the image's range (no image routine) */
#define SIM_DEMO_RULES_GUEST 0x8180FFE0u     /* the same, for sim_demo_rules */
/* The demo's rules installer, as the title's fn_8_784 is one: the race's set-up calls the installer in .bss 0x25E74
 * (fn_1_30054, from fn_1_36330, just before it asks for the first phase) with the race record R. It ORs the title's
 * start bits (SIM_DEMO_ATTRACT_RULES) into R+0, so the first phase is 0x28 (rule & 0x201) and no course view runs,
 * puts the demo's frame rule in R+0xA8 (fn_8_784 puts fn_8_4D8 there) and starts the camera on racer 0 as fn_8_784
 * does (fn_1_5370): the title's TV camera (1) while the start menu's title shows (sim_demo_camera(1)), else the chase
 * camera (0), which the menu's own camera overrides (it follows the machine).
 * Bound as the image address SIM_DEMO_RULES_GUEST; the caller writes that address in .bss 0x25E74 (fn_1_3EFF0's
 * word; fn_1_3EFF0 itself would also set .bss 0x3C10, the title's "race inside MD_TITLE", which MD_GAME is not). */
void sim_demo_rules(void *race_record);
/* The demo's camera (the start menu's title, menu/README.md "The title screen"): sim_demo_camera(1) asks for the title's
 * TV camera (fn_1_5370(1, 0), as fn_8_784), 0 the chase camera (fn_1_5370(0, 0)). A race set up later starts with the
 * one asked (sim_demo_rules); sim_demo_camera_switch() changes a running demo race's camera to it by the same call, at a
 * frame's start, only while the race runs (MD_GAME, phase 0x28/0x29, no hand-back asked, not the free camera): 1 when it
 * switched. sim_demo_camera_now(): the camera running, 1 the TV's (mode 9), 0 another, -1 none. */
void sim_demo_camera(int tv);
int sim_demo_camera_wanted(void);
int sim_demo_camera_now(void);
int sim_demo_camera_switch(void);
/* ---- The demo's music (menu/README.md "The title screen") ----
 * [code] decomp 15729eaa: GX's title runs its demo race inside MD_TITLE (.bss 0x960 = 10). The race's set-up does not
 * start the course's music there (fn_1_395CC -> fn_1_A1DCC returns at once for mode 10), and the title's rules
 * installer starts the title's own: fn_8_784 (title _prolog.c 578) calls fn_1_A1588(handles[0], 1), track 1 of the
 * BGM table (main.rel .data 0x2D7B8: /snd/adx_bgm/adv_gc.adx; .data 0x2D93C: -80, -8.0 dB), from its start
 * (fn_1_A1588 starts a track whatever plays; adv_gc.adx is 172.4 s, not looped, so it plays once over the 184 s of a
 * demo race). The race's end stops it (the title's _epilog -> fn_1_37E98 -> fn_1_A0AA4) and the next demo race starts
 * it again. The title's PRESS START sub-mode (fn_8_1C18, fn_8_1C90) starts no music of its own.
 * sim_demo_music(1) asks for the title's music (the start menu's title view), 0 the course's (the race's own, as a
 * race under the menus has it). sim_demo_rules starts the one asked as the set-up does: the title's by fn_8_784's call
 * (sim_demo_music_setup_title() is then 1, once: the app-sites row on fn_1_A1DCC leaves the course's out, as MD_TITLE
 * does), else nothing (the set-up's fn_1_A1DCC starts the course's). sim_demo_music_switch(), at a frame's start
 * while the demo race runs, hands over when the ask changes: the game's own fade out of the one playing (the music
 * word's bit 4 and fn_1_A2A70, as the movie and the select screens fade theirs; fn_1_A266C stops the player at its
 * end), then the other from its start with the game's fade in (bit 1 and fn_1_A2A70, as the movie starts its tracks):
 * the title's by fn_1_A1588(handles[0], 1), the course's by the set-up's own fn_1_A1DCC(course). At a course switch
 * (the hand-back) the title's music, if it still plays, fades out with the picture. It returns a line for the log
 * when it or the set-up did something, else 0. The sim never reads the music's words. */
#define SIM_DEMO_MUSIC_COURSE 0
#define SIM_DEMO_MUSIC_TITLE 1
#define SIM_DEMO_MUSIC_PICKED 2      /* (sim_demo.c's word for a picked track: this plus the track) */
#define SIM_DEMO_MUSIC_TRACK 1u      /* fn_8_784's track: adv_gc.adx */
#define SIM_DEMO_MUSIC_TRACKS 97u    /* the BGM table's tracks (main.rel .data 0x2D7B8, 0x184 bytes) */
#define SIM_DEMO_MUSIC_OUT 60        /* frames: a fade out at a hand-over (the select screens' fn_1_A2A70(44, 60)) */
#define SIM_DEMO_MUSIC_IN 60         /* frames: the fade in after it */
#define SIM_DEMO_MUSIC_HANDBACK 30   /* frames: the hand-back's fade (fn_1_36B10's 30 fields) */
void sim_demo_music(int title);
int sim_demo_music_wanted(void);
/* The player's own track for the demo (the start menu's picker, menu/README.md "The demo picker"): a track of the BGM
 * table played where the course's music would be (under the pages, after START); -1 the course's own again. The host
 * plays it (app_music.c's engine on app_sound.c's decks: read into host memory off the frame, faded in and out), not a race:
 * the demo races' set-ups leave their music out while it plays, so a course switch goes on under it, neither restarted
 * nor faded. The process's choice. The title view keeps the title's music. */
void sim_demo_music_pick(int track);
int sim_demo_music_picked(void);
int sim_demo_music_host(void);   /* the track the host plays now (the picked one, but not under the title), -1 none */
/* a track's path on the disc as the BGM table names it ("/snd/adx_bgm/mutecity.adx"), "" for none */
const char *sim_demo_music_path(uint32_t track, char *out, size_t n);
/* 1 once after a set-up whose installer started a track of its own (the title's), or the picked track the host plays: fn_1_A1DCC's course
 * music start is then left out (the app-sites row's app_demo_title_music) */
int sim_demo_music_setup_own(void);
const char *sim_demo_music_switch(void);
/* the course's music asked for again (the player gave the demo's course other music, or skipped its playlist's track):
 * the next sim_demo_music_switch fades it out with the game's fade and starts it again through fn_1_A1DCC, so the
 * game's music request (app_music.c's substitution) takes the new choice */
void sim_demo_music_again(void);
/* what this race's music player was given last (SIM_DEMO_MUSIC_COURSE, _TITLE, _PICKED + the track; -1 nothing, or a
 * fade out of it under way) */
int sim_demo_music_on(void);
/* the music player's place: the samples of its track heard so far (the loops counted, as the game's ADXT_GetTime
 * gives them) and their rate; -1 when it is not playing. It only reads: the game's words are as they were */
int64_t sim_demo_music_time(uint32_t *rate);
void sim_demo_end(void);
void sim_demo_begin(void);
int sim_demo_ending(void);
int32_t sim_demo_rule(void);

/* Seat 0's control record for every step of the demo: its CPU driver drives it. */
void sim_demo_record(uint8_t record[SIM_RECORD]);

/* After a step: 0 while the demo race is what it should be, else a reason (a constant string): the phase is not the
 * countdown or the race, a phase change is asked for, the rule word lost a free-run bit or got the time-over bit,
 * the image's race end said over, the race started to hand back, a machine finished, or seat 0 is out by the game's
 * verdict (fn_1_32600 with Restore, sim_img_out). For a watchdog: the menu may start the race again on one. Once
 * sim_demo_end() was asked, the hand-back (.bss 0x25BA0) is the asked one, not a fault. */
const char *sim_demo_check(void);

#ifdef __cplusplus
}
#endif
#endif
