/* sim_demo.c: the demo race's words and its check (sim_demo.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_demo.h"
#include "sim_image.h"
#include "sim_facts.h"
#include "sim_courses.h"
#include <stdio.h>
#include <string.h>

#define NEXT_PHASE (SIM_R + 0x14B8u)   /* .bss 0x50E8, a halfword: the phase fn_1_36B10 changes to, -1 none */
#define KEPT_RULES 0x04008040u         /* no time limit, Restore, no finish (0x10, boosting on lap 1, is not a must) */

void sim_demo_race_block(void)
{
    sim_s32(SIM_IMG_RACE + SIM_IMG_RACE_LAPS, 0);
    sim_s32(SIM_IMG_RACE + SIM_IMG_RACE_TYPE, 3);
    sim_s32(SIM_IMG_RACE + SIM_IMG_RACE_RESTORE, 1);
    /* the flow word as every race since it has (port/core files_match.cpp, FLOW_GAME_OUT): a machine is retired by the
     * game's own verdict, which keeps Restore's machines in. A block from a recording made before it (0: f2, 0.1.0)
     * retires every machine that falls or explodes (flags2 0x90) whatever Restore says (sim_seat.c, the uniform rules) */
    sim_s32(SIM_IMG_RACE + SIM_IMG_RACE_FLOW, 1);
    /* mines that come back (the owner, 2026-12-01: "In the menu race mines should respawn": the free run never ends, so a
     * mine set off was gone for good): the lobby's default, `mine_regen on`'s 200 ms, in the race's steps (60 a second,
     * port/core files_match.cpp ModeIntoRace) */
    sim_s32(SIM_IMG_RACE + SIM_IMG_RACE_MINE_REGEN, SIM_DEMO_MINE_REGEN_MS * 60u / 1000u);
}

/* the demo's courses (sim_demo.h): Quick Play's from the protocol (gen/sim_courses.h); the title's own, fn_8_BE4's
 * table case by case (its case 14, Ordeal, cannot come up: the list's length is the title's modulus, 14) */
static const sim_demo_course s_quickplay[SIM_QUICKPLAY_COURSES_N] = SIM_QUICKPLAY_COURSES_INIT;
static const sim_demo_course s_game[SIM_DEMO_ATTRACT_CASES + 1] = {{1, 0}, {16, 0}, {8, 0}, {26, 0}, {5, 0}, {14, 0}, {7, 0},
    {11, 0}, {13, 0}, {3, 0}, {15, 0}, {10, 0}, {29, 0}, {9, 0}, {27, 0}};
const sim_demo_courses sim_demo_courses_quickplay = {"quickplay", s_quickplay, SIM_QUICKPLAY_COURSES_N};
const sim_demo_courses sim_demo_courses_game = {"game", s_game, SIM_DEMO_ATTRACT_CASES};
static const sim_demo_courses *s_courses = &sim_demo_courses_quickplay;   /* the process's choice, not a race's */
void sim_demo_courses_use(const sim_demo_courses *list)
{
    if (list && list->n)
        s_courses = list;
}
const sim_demo_courses *sim_demo_courses_now(void) { return s_courses; }
const sim_demo_courses *sim_demo_courses_named(const char *what)
{
    if (what && !strcmp(what, sim_demo_courses_quickplay.what))
        return &sim_demo_courses_quickplay;
    if (what && !strcmp(what, sim_demo_courses_game.what))
        return &sim_demo_courses_game;
    return 0;
}

uint32_t sim_demo_attract_draw(uint32_t *generator)
{
    const uint32_t x = *generator * 0x676A4B6Bu + 0x33CBu;
    *generator = x;
    return s_courses->at[((x >> 16 & 0x7FFFu) >> 8) % s_courses->n].stage;
}

int sim_demo_attract_course_ready(uint32_t course)
{
    (void)course;
    return 1; /* every course of the draw runs (26 since fn_80078538 is in C, gfx_asm.c: 2026-11-14) */
}

static SIM_INST int s_ending;
void sim_demo_end(void) { s_ending = 1; }
void sim_demo_begin(void)
{
    s_ending = 0;
    /* its mines' countdowns' block not taken yet (sim_rules_mines.c sim_rule_mines_preload_demo, at its race start): a
     * demo race set up in the last one's arena would keep that one's address, whose heap the title request made again */
    sim_s32(SIM_IMG_MINES, 0);
    sim_s32(SIM_IMG_MINES + 4u, 0);
}
int sim_demo_ending(void) { return s_ending; }
/* fn_1_36B10 (game.c 10955): a frame rule's result 2 hands the race back (1 would skip the frame, 4 stand the step) */
int32_t sim_demo_rule(void) { return s_ending ? 2 : 0; }

/* the camera a demo race starts with and the one asked now: 0 the chase camera, 1 the title's TV camera. The ask is
 * the menu's, the process's (not SIM_INST): a background race (app_races.c) sets its race up with the ask of the
 * moment, not with the one its host state was copied from at the first boot (the title view's) */
static int s_camera_tv;
void sim_demo_camera(int tv) { __atomic_store_n(&s_camera_tv, tv != 0, __ATOMIC_RELAXED); }
int sim_demo_camera_wanted(void) { return __atomic_load_n(&s_camera_tv, __ATOMIC_RELAXED); }

typedef int32_t (*fn_camera)(int32_t, int32_t);
#define GAME_MODE SIM_BSS(0x960)       /* the mode running: 2 MD_GAME */
#define CAMERA_BLOCK SIM_BSS(0xF68)    /* the camera block: +0 bit 31 the free camera, +0x48 its mode (9 the TV's) */
int sim_demo_camera_now(void)
{
    const uint32_t g = sim_g32(CAMERA_BLOCK);
    if (g < 0x80000000u || g >= 0x81800000u)
        return -1;
    const int8_t mode = (int8_t)sim_g8(g + 0x48u);
    return mode == 9 ? 1 : mode == 11 ? -1 : 0;
}

int sim_demo_camera_switch(void)
{
    const int now = sim_demo_camera_now();
    if (now < 0 || now == s_camera_tv)
        return 0;
    const int16_t phase = (int16_t)sim_g16(SIM_PHASE);
    if ((int16_t)sim_g16(GAME_MODE) != 2 || (phase != 0x28 && phase != 0x29) || s_ending || (sim_g32(sim_g32(CAMERA_BLOCK)) & 0x80000000u))
        return 0;
    ((fn_camera)sim_fn_host(SIM_MAIN_REL + SIM_REL_TEXT + 0x5370u))(s_camera_tv, 0);
    return 1;
}

/* ---- the demo's music (sim_demo.h) ---- */
#define MUSIC_FLAGS SIM_BSS(0x6EAB4)    /* sound.c's music word: 1 fade stream 0 in, 4 fade it out (fn_1_A266C each frame) */
#define MUSIC_TRACK (MUSIC_FLAGS + 0x10u) /* the track it started last (a byte) */
#define MUSIC_HANDLES SIM_BSS(0x6EAD0)  /* -> the two ADX players' handles (+0 stream 0, the music's) */
#define MUSIC_PATHS SIM_DATA(0x2D7B8)   /* the tracks' paths */
#define MUSIC_VOLUMES SIM_DATA(0x2D93C) /* their volumes (s16, 0.1 dB) */
#define TEXT(x) (SIM_MAIN_REL + SIM_REL_TEXT + (x))
typedef void (*fn_play)(void *, uint8_t);
typedef void (*fn_course_music)(uint8_t);
typedef void (*fn_fade)(uint32_t, int32_t);
/* asked: the title's or the course's. The menu's ask, the process's (not SIM_INST), as the camera's: a background race's
 * set-up (sim_demo_rules) starts the music asked now. Kept per race, the next course's race took the ask its host state
 * was copied from at the first boot (app_races_template: the title view's) and started the title's music under the
 * main page; at the cut it was heard until the hand-over faded it out (2026-11-15) */
static int s_music_want = SIM_DEMO_MUSIC_COURSE;
/* the player's track for the demo (the start menu's picker: sim_demo_music_pick), -1 the course's own; the process's,
 * as the ask: it stands in for the course's music wherever the course's would play, and holds over every course switch.
 * The host plays it (the music engine, app_music.c, on app_sound.c's decks), not the race: the races play no music
 * while it plays, so a course switch never restarts it */
static int s_music_pick = -1;
static SIM_INST int s_music_on = -1;     /* what this program started on the player last (music_want's word), -1 nothing */
static SIM_INST int s_music_setup;       /* the installer started a track of its own: the set-up's course music start is left out */
static SIM_INST int s_music_fading;      /* our fade-out runs (fn_1_A266C stops the player at its end) */
static SIM_INST int s_music_ending_faded;
static int s_music_again;          /* sim_demo_music_again: the course's music faded out and started again, once */
static SIM_INST const char *s_music_said;   /* (each race's: its set-up's line, said in its own frame shown) */
static SIM_INST char s_music_line[192];
/* (the menu's words, read by a race set up on a thread of its own beside: relaxed atomics) */
void sim_demo_music(int title) { __atomic_store_n(&s_music_want, title ? SIM_DEMO_MUSIC_TITLE : SIM_DEMO_MUSIC_COURSE, __ATOMIC_RELAXED); }
int sim_demo_music_wanted(void) { return __atomic_load_n(&s_music_want, __ATOMIC_RELAXED); }
void sim_demo_music_pick(int track) { __atomic_store_n(&s_music_pick, track >= 0 && track < (int)SIM_DEMO_MUSIC_TRACKS ? track : -1, __ATOMIC_RELAXED); }
int sim_demo_music_picked(void) { return __atomic_load_n(&s_music_pick, __ATOMIC_RELAXED); }
int sim_demo_music_host(void)
{
    const int want = sim_demo_music_wanted(), pick = sim_demo_music_picked();
    return want == SIM_DEMO_MUSIC_COURSE && pick >= 0 ? pick : -1;
}
/* what plays now, as one word: SIM_DEMO_MUSIC_COURSE, SIM_DEMO_MUSIC_TITLE, or SIM_DEMO_MUSIC_PICKED + the track picked */
static int music_want(void)
{
    const int want = sim_demo_music_wanted(), pick = sim_demo_music_picked();
    return want == SIM_DEMO_MUSIC_COURSE && pick >= 0 ? SIM_DEMO_MUSIC_PICKED + pick : want;
}
/* the track a word of music_want's starts on the player (fn_1_A1588's), none for the course's (fn_1_A1DCC picks it) */
static uint32_t music_track(int want)
{
    return want == SIM_DEMO_MUSIC_TITLE ? SIM_DEMO_MUSIC_TRACK : (uint32_t)(want - SIM_DEMO_MUSIC_PICKED);
}

static uint32_t music_player(void)
{
    const uint32_t hs = sim_g32(MUSIC_HANDLES);
    return hs >= 0x80000000u && hs < 0x81800000u ? sim_g32(hs) : 0;
}
/* the player's ADXT state (+1): 1 its header, 2 ready, 3 playing, 4 the last block decoded; 0 stopped, 5 played out,
 * 6 an error */
static int music_playing(uint32_t h)
{
    if (h < 0x80000000u || h >= 0x81800000u)
        return 0;
    const uint8_t st = sim_g8(h + 1u);
    return st >= 1 && st <= 4;
}
static const char *music_say(const char *what, uint32_t track)
{
    char path[64];
    const uint32_t at = track < SIM_DEMO_MUSIC_TRACKS ? sim_g32(MUSIC_PATHS + 4u * track) : 0;
    size_t i = 0;
    for (; at >= 0x80000000u && at < 0x81800000u && i + 1 < sizeof path; i++)
        if (!(path[i] = (char)sim_g8(at + (uint32_t)i)))
            break;
    path[i] = 0;
    const int v = track < SIM_DEMO_MUSIC_TRACKS ? (int16_t)sim_g16(MUSIC_VOLUMES + 2u * track) : 0;
    snprintf(s_music_line, sizeof s_music_line, "%s: track %u, %s at %s%d.%d dB", what, track, path[0] ? path : "-",
             v < 0 ? "-" : "", (v < 0 ? -v : v) / 10, (v < 0 ? -v : v) % 10);
    return s_music_line;
}
/* the game's own fades, as the movie's and the select screens' calls make them: the music word's bit (1 in, 4 out),
 * then fn_1_A2A70 with it and the frames; fn_1_A266C steps the volume each frame (out: down to -40 dB, then ADXT_Stop) */
static void music_fade(uint32_t flag, int32_t frames)
{
    sim_s32(MUSIC_FLAGS, sim_g32(MUSIC_FLAGS) | flag);
    ((fn_fade)sim_fn_host(TEXT(0xA2A70)))(flag, frames);
}

const char *sim_demo_music_path(uint32_t track, char *out, size_t n)
{
    size_t i = 0;
    const uint32_t at = track < SIM_DEMO_MUSIC_TRACKS ? sim_g32(MUSIC_PATHS + 4u * track) : 0;
    for (; n && at >= 0x80000000u && at < 0x81800000u && i + 1 < n; i++)
        if (!(out[i] = (char)sim_g8(at + (uint32_t)i)))
            break;
    if (n)
        out[i < n ? i : n - 1] = 0;
    return out;
}

void sim_demo_music_again(void) { s_music_again = 1; }

int sim_demo_music_on(void) { return s_music_fading ? -1 : s_music_on; }

/* ADXT_GetTime (fn_8004C164) on the music player: the samples heard (its decoded ones less what its voice and its
 * output buffer still hold, the loops counted) and the rate. Its time mode (adx_tlk.c's first word, lbl_8017E568) is
 * held at 0 for the call as ADXT_Pause does: that mode's way writes the handle's playback time, this one only reads */
#define ADXT_TIME_MODE 0x8017E568u
int64_t sim_demo_music_time(uint32_t *rate)
{
    const uint32_t h = music_player();
    if (rate)
        *rate = 0;
    if (!h || (sim_g8(h + 1u) != 3 && sim_g8(h + 1u) != 4))   /* (playing, or its last block decoded: the sub's way) */
        return -1;
    typedef void (*fn_time)(void *, int32_t *, int32_t *);
    const uint32_t mode = sim_g32(ADXT_TIME_MODE);
    if (mode)
        sim_s32(ADXT_TIME_MODE, 0);
    int32_t count = 0, scale = 0;
    ((fn_time)sim_fn_host(0x8004C164u))(sim_host(h), &count, &scale);
    if (mode)
        sim_s32(ADXT_TIME_MODE, mode);
    const int32_t c = (int32_t)sim_ld32((uint8_t *)&count), r = (int32_t)sim_ld32((uint8_t *)&scale);
    if (r <= 0 || c < 0)
        return -1;
    if (rate)
        *rate = (uint32_t)r;
    return c;
}

int sim_demo_music_setup_own(void)
{
    const int t = s_music_setup;
    s_music_setup = 0;
    return t;
}

const char *sim_demo_music_switch(void)
{
    const char *said = s_music_said;
    s_music_said = 0;
    const int16_t phase = (int16_t)sim_g16(SIM_PHASE);
    const uint32_t h = music_player();
    /* the demo race only (its frame rule is the demo's: a race of the menus is never touched), while it runs */
    if ((int16_t)sim_g16(GAME_MODE) != 2 || (phase != 0x28 && phase != 0x29) || !h || sim_g32(SIM_R + 0xA8u) != SIM_DEMO_RULE_GUEST)
        return said;
    if (s_music_fading) {
        if (sim_g32(MUSIC_FLAGS) & 4u)
            return said;
        s_music_fading = 0, s_music_on = -1;
        return "the music has faded out (fn_1_A266C stopped the player)";
    }
    if (s_ending) {   /* the hand-back: the title's music fades with the picture (a picked track, the host's, goes on) */
        if (s_music_on == SIM_DEMO_MUSIC_TITLE && music_playing(h) && !s_music_ending_faded) {
            s_music_ending_faded = 1, s_music_fading = 1;
            music_fade(4, SIM_DEMO_MUSIC_HANDBACK);
            return "the course switch: the title's music fades out with the picture (fn_1_A2A70)";
        }
        return said;
    }
    const int want = music_want();
    const int again = s_music_again && want == SIM_DEMO_MUSIC_COURSE && s_music_on == SIM_DEMO_MUSIC_COURSE;
    s_music_again = 0;
    if (want == s_music_on && !again)
        return said;
    if (s_music_on >= 0 && music_playing(h)) {
        s_music_fading = 1;
        music_fade(4, SIM_DEMO_MUSIC_OUT);
        return s_music_on == SIM_DEMO_MUSIC_TITLE ? "the title's music fades out (fn_1_A2A70)"
               : s_music_on == SIM_DEMO_MUSIC_COURSE ? "the course's music fades out (fn_1_A2A70)"
                                                    : "the picked track fades out (fn_1_A2A70)";
    }
    s_music_on = want;
    if (want >= SIM_DEMO_MUSIC_PICKED)   /* (the host's player: the race's player stays silent) */
        return music_say("the picked track fades in on the host's player", music_track(want));
    music_fade(1, SIM_DEMO_MUSIC_IN);
    if (want == SIM_DEMO_MUSIC_TITLE) {
        ((fn_play)sim_fn_host(TEXT(0xA1588)))(sim_host(h), (uint8_t)music_track(want));
        return music_say("the title's music fades in (fn_1_A1588)", music_track(want));
    }
    ((fn_course_music)sim_fn_host(TEXT(0xA1DCC)))(sim_g8(SIM_R + 6u));
    return music_say("the course's music fades in (fn_1_A1DCC)", sim_g8(MUSIC_TRACK));
}

void sim_demo_rules(void *race_record)
{
    (void)race_record;   /* &.bss 0x3C30, SIM_R */
    sim_s32(SIM_RULE, sim_g32(SIM_RULE) | SIM_DEMO_ATTRACT_RULES);
    sim_s32(SIM_R + 0xA8u, SIM_DEMO_RULE_GUEST);
    ((fn_camera)sim_fn_host(SIM_MAIN_REL + SIM_REL_TEXT + 0x5370u))(sim_demo_camera_wanted(), 0);
    /* fn_8_784's music: the title's own track on the music player, from its start, at its own volume; the set-up's
     * course music start after it (fn_1_395CC -> fn_1_A1DCC) is then left out, as MD_TITLE leaves it out. Else the
     * course's starts there, as before. */
    s_music_fading = 0, s_music_ending_faded = 0;
    const int want = music_want();
    s_music_on = want;
    s_music_setup = want != SIM_DEMO_MUSIC_COURSE;
    if (want >= SIM_DEMO_MUSIC_PICKED) {   /* the picked track: the host's player has it; the course's is left out */
        s_music_said = music_say("the race's set-up plays no music: the picked track is the host's", music_track(want));
    } else if (s_music_setup) {
        const uint32_t h = music_player();
        if (h)
            ((fn_play)sim_fn_host(TEXT(0xA1588)))(sim_host(h), (uint8_t)music_track(want));
        s_music_said = music_say(!h ? "the race's set-up has no music player for its track"
                                    : "the race's set-up starts the title's music (fn_8_784's fn_1_A1588)",
                                 music_track(want));
    } else {
        s_music_said = "the race's set-up starts the course's music (fn_1_A1DCC)";
    }
}

void sim_demo_record(uint8_t record[SIM_RECORD])
{
    for (unsigned i = 0; i < SIM_RECORD; i++)
        record[i] = 0;
    record[1] = 0x80;
}

const char *sim_demo_check(void)
{
    const int16_t phase = (int16_t)sim_g16(SIM_PHASE), next = (int16_t)sim_g16(NEXT_PHASE);
    if (phase != 0x28 && phase != 0x29)
        return "the phase is not the countdown (0x28) or the race (0x29)";
    if (next != -1 && !(phase == 0x28 && next == 0x29))
        return "the phase machine is asked for a phase other than the race";
    const uint32_t rule = sim_g32(SIM_RULE);
    if ((rule & KEPT_RULES) != KEPT_RULES)
        return "the rule word lost a free-run bit (0x40 no finish, 0x8000 Restore, 0x04000000 no time limit)";
    if (rule & 0x80000u)
        return "the rule word has time over (0x80000)";
    if (sim_g32(SIM_IMG_END_OVER) != 0)
        return "the image's race end says over (END_OVER)";
    if (sim_race_handed_back() && !s_ending)
        return "the race started to hand back to the menus (.bss 0x25BA0)";
    const uint32_t n = sim_img_machine_n();
    uint32_t m0 = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t m = sim_img_machine(i);
        if (sim_g32(m) & SIM_IMG_MACHINE_FLAG_FINISHED)
            return "a machine finished (flag 0x10000)";
        if (sim_img_seat_of(m) == (int32_t)SIM_DEMO_SEAT)
            m0 = m;
    }
    if (m0 == 0)
        return "no machine has seat 0";
    if (sim_g32(m0) & (SIM_IMG_MACHINE_FLAG_RETIRED | SIM_IMG_MACHINE_FLAG_TIME_OVER))
        return "seat 0 is retired or timed out (0x08000000, 0x10000000)";
    if (sim_img_out(m0, 1))
        return "seat 0 is out by the game's verdict (fn_1_32600 with Restore)";
    return 0;
}
