/* app_alone.c: a real race runs alone (app_alone.h): the one place a race start ends everything else, and the census
 * that says so in every log.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app_alone.h"
#include "app_races.h"
#include "app_rt.h"
#include "sim_image.h"

enum { NONE, ASKED, ALONE, WAY_BACK };
enum { SETTLE_FRAMES = 90 };   /* the cut's own tail: the old race freed the frame after, its memory once Aurora has
                                * decoded past it, the menu's music silent after a quarter of a second */
enum { BROKEN_LINES = 8 };     /* a race's lines of faults at most */
static int s_state;
static char s_what[48] = "a race";
static uint32_t s_frames;      /* the race's frames as the shown one */
static int s_said;             /* its line at GO is said */
static int s_broken;           /* its lines of faults so far */
static char s_last[320];       /* the last fault said */

void app_music_race_alone(void);                        /* app_music.c */
int app_music_reads_out(void);
void app_sound_host_music_end(void);                    /* app_sound.c */
int app_sound_host_music_heard(char *out, unsigned n);
void app_sound_host_music_close(void);
extern const char *app_menu_fonts;                      /* app_menu.c: the menu (and its music engine) is on */

int app_alone(void) { return s_state; }

void app_alone_asked(void)
{
    if (s_state == NONE)
        s_state = ASKED;
    app_races_alone(1);
}

void app_alone_begin(const char *what)
{
    snprintf(s_what, sizeof s_what, "%s", what && what[0] ? what : "a race");
    s_state = ALONE, s_frames = 0, s_said = 0, s_broken = 0, s_last[0] = 0;
    app_races_alone(2);
    if (app_menu_fonts)
        app_music_race_alone();
    app_sound_host_music_end();
    app_say("alone: %s is the shown race: everything else ends here", s_what);
}

void app_alone_way_back(void)
{
    if (s_state == ALONE)
        s_state = WAY_BACK;
}

void app_alone_end(void)
{
    if (s_state == NONE)
        return;
    s_state = NONE;
    app_races_alone(0);
}

/* what lives beside the race that may not: the count, and the words (all that lives when the count is 0) */
static int census(char *out, unsigned n)
{
    char races[200], music[160];
    const int way_back = s_state == WAY_BACK;
    int bad = app_races_alone_census(way_back, races, sizeof races);
    /* (on the way back the menu's music is the demo's again, started under the race's fade: app_music.c) */
    const int heard = way_back ? 0 : app_sound_host_music_heard(music, sizeof music);
    const int reads = way_back || !app_menu_fonts ? 0 : app_music_reads_out();
    char r[48] = "";
    if (reads)
        snprintf(r, sizeof r, "; %d of the music engine's reads out", reads);
    snprintf(out, n, "%s; %s%s", races, heard ? music : way_back ? "the menu's music is the way back's" : "no music of the menu's", r);
    return bad + heard + reads;
}

void app_alone_frame(void)
{
    if (s_state < ALONE)
        return;
    if (++s_frames < SETTLE_FRAMES)
        return;
    if (s_frames == SETTLE_FRAMES)
        app_sound_host_music_close();
    char now[320];
    const int bad = census(now, sizeof now);
    const int go = app_r16(SIM_PHASE) == 0x29 || s_state == WAY_BACK;
    if (!bad) {
        if (!s_said && go) {
            s_said = 1;
            app_say("alone: %s: %s nothing else runs (%s)", s_what, s_state == WAY_BACK ? "at its hand-back, before a GO," : "at its GO", now);
        }
        return;
    }
    if (strcmp(now, s_last) && s_broken < BROKEN_LINES) {
        s_broken++;
        snprintf(s_last, sizeof s_last, "%s", now);
        app_say("alone: BROKEN: %s, frame %u of it%s: %s", s_what, s_frames, s_state == WAY_BACK ? " (on its way back)" : "", now);
    }
}
