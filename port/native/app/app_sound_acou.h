/* app_sound_acou.h: the course's baked acoustics for the renderer's list (acoustics-1, combo-1, bake-1; Options'
 * "Acoustics", off by default; handbook/app.md "Acoustics"). Options' row or --sound-acoustics
 * on|full|no-blocking|no-game-reverb|no-open-tail|off (driver/SWITCHES.md): on a race of any course (the course the game loads), each list carries the place's early
 * reflections and tail at the listener (app_acou.h) and each rival's engine heard through the course (one ray a list
 * from the listener to it) is marked blocked. The bake starts at the course file's first read; an offline race's start
 * waits for it, a lobby's never (snd_acou_opened, snd_acou_hold). Off: nothing here runs.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_SOUND_ACOU_H
#define APP_SOUND_ACOU_H
#include "nax/render.h"

extern int app_sound_acoustics;   /* 0 off (the default), 1 on, 2 on without the blocked rivals, 3 on with the game's own
                                   * aux returns (its reverb) muted, 4 on with no tail where the place is open, 5 `full`:
                                   * on at the level the bake's record asks (bake-1; render_acou.h "Two levels") */
/* the speed of sound's factor on the playback when --sound-acoustics-speed does not say: the one place its default is set
 * (the owner, 2026-12-08, by ear: "I listened to it at 4x and it sounds excellent"): the acoustics' times a quarter of
 * the real ones, as the machines travel at about the speed of sound and real echoes lag behind them */
#define APP_SOUND_ACOUSTICS_SPEED_DEFAULT 4.0f
/* Options' "Acoustics" (settings.json "acoustics", APP_ACOUSTICS_DEFAULT in app_core.h): on (1, `on`'s level) or off,
 * live: on, the course now's bake starts at the race's next list (the sound plain until it is ready, then the place
 * glides in over about 50 ms); off, the reflections and the tail glide out over about 50 ms (the tail rings on as its
 * input stops) and nothing runs after; a bake under way goes on and is kept. --sound-acoustics over it for the run
 * (the setting then does not move it) */
void app_sound_set_acoustics(int on);
extern int app_sound_acoustics_forced;   /* --sound-acoustics given: 1 (the setting does not move it) */
extern float app_sound_acoustics_speed;   /* (bake-1) --sound-acoustics-speed N: the speed of sound's factor on the
                                          * playback (APP_SOUND_ACOUSTICS_SPEED_DEFAULT; 1: the times as baked); render_acou.c divides
                                          * every time the acoustics add by it, no level */
/* the list's acoustics (after snd_dir_fill: the voices' places); its log lines say the table and the totals */
void snd_acou_fill(nax_rnd_list *l);
/* (app_dvd.c) a disc file the game reads: a course's /stage/COLI_COURSEnn.lz starts that course's bake (or its read
 * from the cache) at the course's load, on the load's threads */
void snd_acou_opened(int32_t entry);
/* (app_direct.c) 1 while a race start should wait: the word on and the loaded course's bake not done, for at most 20 s
 * (then the race starts and plays without acoustics); the world change's void holds; app_direct.c holds no race of
 * the lobby's */
int snd_acou_hold(void);
/* (the end's lines, and every 4000 lists while on) the totals: lists with the place, the rays, the camera frame's check */
void snd_acou_say(void);
/* 1 when the acoustics were on at some time of the run (Options' row may turn them off before the end) */
int snd_acou_ever(void);
#endif
