/* app_music.h: the player's music (menu/README.md "The music library"): playlists, each course's music, the demo's
 * music, the favourites, and the engine that plays them on the host's player (app_sound.c's two decks), outside every race.
 *
 * A choice of music is a word: "" the course's own (the game's), a track by its file's name on the disc ("mutecity",
 * the BGM table's /snd/adx_bgm/ and /snd/char_bgm/ files), or "@N" the playlist whose id is N. Custom music later adds
 * tracks under names of its own; nothing else changes. "@all" is All tracks: the catalogue (menu_music.h) as one playlist; "@fav" the favourites as one.
 *
 * Kept in settings.json's "music" member (app_core.cpp): the playlists, the favourites, the courses' music, Shuffle and
 * Repeat; the
 * demo's in "demoMusic" (the picker's key, a track's name before playlists). Host memory only, never the game's.
 *
 * Presentation only. A course's music is the game's own request substituted (app_music_race_*: the game plays the
 * chosen theme, its final-lap part included; menu/README.md "Course music"); the race's memory is written as without
 * it. The host's engine plays only the menu's own music (the MUSIC tab's choice), asking the demo races to leave theirs
 * out (sim_demo_music_pick).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_MUSIC_H
#define APP_MUSIC_H
#include <stdint.h>

#define APP_MUSIC_LISTS 32
#define APP_MUSIC_LIST_TRACKS 128
#define APP_MUSIC_ID 32          /* a track's name or a choice word, with its end */
#define APP_MUSIC_NAME 40        /* a playlist's name, UTF-8, with its end */
#define APP_MUSIC_COURSES 64     /* the game's course numbers 0..63 */

typedef struct app_music_list {
    int id;                      /* stable (1..): kept in choices as "@id"; 0 a free slot */
    char name[APP_MUSIC_NAME];
    int n;
    char track[APP_MUSIC_LIST_TRACKS][APP_MUSIC_ID];
} app_music_list;
typedef struct app_music_store {
    int shuffle;                 /* Shuffle: a playlist plays in a shuffled order (a new one each time round) */
    int repeat_one;              /* Repeat: 0 All (the playlist goes round), 1 One (the track plays on) */
    int next_id;
    app_music_list list[APP_MUSIC_LISTS];
    char course[APP_MUSIC_COURSES][APP_MUSIC_ID];   /* each course's choice ("" the game's own) */
    char demo[APP_MUSIC_ID];     /* the demo's choice ("" each course's music) */
    int fav_n;                   /* the favourites: tracks, in the order marked */
    char fav[APP_MUSIC_LIST_TRACKS][APP_MUSIC_ID];
} app_music_store;

/* the store (read from settings.json at its first use, written by each change below) */
const app_music_store *app_music_get(void);
void app_music_open(void);
/* playlists: a new one (its id, 0 when full), renamed, deleted (every choice of it back to the course's own), a track
 * added at the end, one removed, one moved (from, to: indices). 0 done, -1 not */
int app_music_list_new(const char *name);
int app_music_list_rename(int id, const char *name);
int app_music_list_delete(int id);
int app_music_list_add(int id, const char *track);
int app_music_list_remove(int id, int index);
int app_music_list_move(int id, int from, int to);
const app_music_list *app_music_list_of(int id);
/* the favourites: a track marked (1) or not; marked or unmarked (0 done, -1 not: full, or not a track) */
int app_music_fav(const char *track);
int app_music_set_fav(const char *track, int on);
/* choices */
void app_music_set_course(uint32_t course, const char *choice);
const char *app_music_course(uint32_t course);
void app_music_set_demo(const char *choice);
const char *app_music_demo(void);
void app_music_set_shuffle(int on);
void app_music_set_repeat_one(int on);

/* the engine, once a frame (menu.c's music step): title 1 while the title view plays the title's music */
void app_music_frame(int title);
/* the demo's race about to be set up (app_direct.c's title request): the engine's turn before the set-up, so the
 * set-up leaves the course's music out under a picked source from the program's first race on */
void app_music_demo_setup(void);
/* APP_MUSIC_LOG=1 (a test's): once a game frame, each player's start and stop said (the game's two, the host's) */
void app_music_log_frame(void);
/* what plays now: the track's name, "" none (the game's own music); the source ("@N", a track's name, "") */
const char *app_music_now(void);
const char *app_music_source(void);
/* what is heard as a word that changes only when it starts anew: the host's track (kept through a change of source
 * that plays the same track on), "own:COURSE:TRACK" the game's course music; "" none known */
const char *app_music_stream(void);
/* the track a host deck plays and is heard now ("" none: the game's own music, or nothing) */
const char *app_music_host_track(void);
/* Piconet TV (app_tv.h; app_music.c "Piconet TV's music"): while no race is shown the engine plays the TV's shuffle bag
 * (the course themes without their final-lap parts, the pilots' themes, the story's tracks; never a menu's). The bag's
 * track heard now, by its catalogue name ("Mute City"), and its kind in *kind ("course", "pilot", "story"); "" none (a
 * race shown, or no TV): the state file's `music` (net/tv_state.h) */
const char *app_music_tv_track(const char **kind);
/* the next (+1) or the previous (-1) track of the playlist playing */
void app_music_skip(int dir);
/* a track heard alone for a moment (the picker's preview): NULL ends it and what played comes back */
void app_music_preview(const char *track);
/* the BGM table's track of a name, -1 none */
int app_music_track_index(const char *name);
const char *app_music_track_name(int track);   /* its name ("mutecity"), "" none */
/* a theme's final-lap part (the game's tables: "meteor" -> meteor_b's track), -1 none; a track that is one (1) */
int app_music_part2(const char *name);
int app_music_is_part2(const char *name);

/* Course music in the game (app-sites rows; app_music.c "course music"): the race's music request, fn_1_A1DCC, begins
 * with app_music_race_begin(course), which picks the course's music for this race (a playlist's next track); its player
 * starts app_music_race_part1(own) where the game's own track `own` would start; fn_1_A2210 loads
 * app_music_race_part2(course, own) for the final lap (255: the theme has none, nothing loaded) and sends
 * app_music_race_seq(course, own)'s sequence; fn_1_A24CC switches only when app_music_race_switch(course). With no
 * choice each gives the game's own back. */
void app_music_race_begin(uint32_t course);
int app_music_race_part1(int own);
int app_music_race_part2(uint32_t course, int own);
int app_music_race_seq(uint32_t course, int own);
int app_music_race_switch(uint32_t course);
/* ---- Music On / Off (settings.json "musicOn"; app_menu.c app_music_set, the one place the setting changes; app_sound.c
 * the gain): off silences every music (the game's music voices, the host's decks, Feather, the preview) with a 50 ms
 * ramp, never the sound effects or the announcer; every player runs on unheard. Presentation only: nothing a step reads.
 * ---- */
void app_sound_set_music(int on);       /* app_sound.c: the mixer's word (Music Volume kept) */
int app_sound_music_on(void);
/* the setting, changed where the player asked (`from`: the log's word, "the M key"); told 1: the "Music off" / "Music
 * on" notice (menu.h menu_music_told). Kept in settings.json when there are settings; the mixer at once either way. */
void app_music_set(int on, int told, const char *from);
int app_music_on(void);
/* The sound path's own numbers (app_sound.c, from the heard output; the driver's state "sound"): */
typedef struct app_sound_said {
    int music_on;          /* the mixer's word */
    float music;           /* the game's music voices' gain now, 0..1 (Music Volume, On / Off, the course music's hand-over) */
    float host_music;      /* the host's players' Music gain now, 0..1 (the decks, Feather, the preview) */
    float effects;         /* every other voice's gain now, 0..1 (Sound Effects Volume, the menus' gate) */
    float level;           /* what goes to the device: RMS of full scale over the last quarter second (before Master) */
    int music_voices;      /* the game's music voices in the last command list */
    int music_track;       /* the track word the game's music player started last */
    uint64_t music_played; /* the first music voice's advance since the start (its jumps left out) */
    uint64_t music_lists;  /* the command lists measured */
    uint32_t music_stalls, music_jumps;   /* lists where it stood, where it jumped elsewhere */
    int deck_heard;        /* a host deck plays */
    float deck_s;          /* ... the seconds of its track played */
    float game_level;      /* the game's own part heard (the shown race's sound after the output level, before the host's
                            * decks): RMS of full scale over the last quarter second */
    float game_out;        /* the output level the game's sound is heard at (app_sound_fade), 0..1, at that quarter */
    uint64_t frames_out;   /* the frames heard since the start (the --wav file's), at that quarter */
    int game_held;         /* Piconet TV's hold on the game's sound (app_sound_fade_hold) */
} app_sound_said;
void app_sound_said_get(app_sound_said *out);
#endif
