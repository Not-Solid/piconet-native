/* menu_music.c: the music library's catalogue (menu_music.h).
 *
 * The tracks' names (the order shown), by their file's name on the disc. Course themes: the venue whose courses play
 * the track (fn_1_A1DCC's table: mutecity Mute City, casino Casino Palace, sand Sand Ocean, lightning Lightning, tower
 * Aeropolis, ocean Big Blue, ptown Port Town, forest Green Plant, fire Fire Field, elev Cosmo Terminal, rainbow Phantom
 * Road, meteor Outer Space); each venue's second track on the disc (NAME_b), the theme's final-lap part
 * (fn_1_A2210's table), is "2 (final lap)". The classic themes (secret_mc,
 * secret_bb) are the table's two tracks the course table never names but its two special cases (fn_1_A1DCC's 43, 44).
 * The story's tracks by the chapter whose course plays them (the same table, courses 37 on). Pilots' themes: the pilot
 * profiles' (char_bgm), each by the pilot the game plays it for: fn_1_A1964(pilot) plays track .rodata 0x42FC[pilot]
 * (main.rel's 41 bytes, a pilot by machine id), the pilot named by .data 0x212A8[pilot] (the 41 pilots' names). So
 * arrows_t (59) is SUPER ARROW's (19), arrowm_t (58) Mrs. ARROW's (20), arbingordon_t THE SKULL's (15), sharock_t
 * PHOENIX's (40). A saved choice names the file, so a name here changes no playlist's sound.
 * The groups: the course themes (with the classic themes), the pilots' themes, the menus' and modes' tracks, the story's.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <string.h>
#include "menu_music.h"

static const menu_music_track TRACKS[] = {
    {"mutecity", "Mute City", MM_COURSES}, {"mutecity_b", "Mute City 2 (final lap)", MM_COURSES}, {"casino", "Casino Palace", MM_COURSES}, {"casino_b", "Casino Palace 2 (final lap)", MM_COURSES},
    {"sand", "Sand Ocean", MM_COURSES}, {"sand_b", "Sand Ocean 2 (final lap)", MM_COURSES}, {"lightning", "Lightning", MM_COURSES}, {"lightning_b", "Lightning 2 (final lap)", MM_COURSES},
    {"tower", "Aeropolis", MM_COURSES}, {"tower_b", "Aeropolis 2 (final lap)", MM_COURSES}, {"ocean", "Big Blue", MM_COURSES}, {"ocean_b", "Big Blue 2 (final lap)", MM_COURSES},
    {"ptown", "Port Town", MM_COURSES}, {"ptown_b", "Port Town 2 (final lap)", MM_COURSES}, {"forest", "Green Plant", MM_COURSES}, {"forest_b", "Green Plant 2 (final lap)", MM_COURSES},
    {"fire", "Fire Field", MM_COURSES}, {"fire_b", "Fire Field 2 (final lap)", MM_COURSES}, {"elev", "Cosmo Terminal", MM_COURSES}, {"elev_b", "Cosmo Terminal 2 (final lap)", MM_COURSES},
    {"rainbow", "Phantom Road", MM_COURSES}, {"rainbow_b", "Phantom Road 2 (final lap)", MM_COURSES}, {"meteor", "Outer Space", MM_COURSES}, {"meteor_b", "Outer Space 2 (final lap)", MM_COURSES},
    {"secret_mc", "Mute City Classic", MM_COURSES}, {"secret_bb", "Big Blue Classic", MM_COURSES},
    {"adv_gc", "Title", MM_MENUS}, {"selector", "Select", MM_MENUS}, {"customize", "Feather", MM_MENUS}, {"garage", "Garage", MM_MENUS}, {"yobi2", "Options", MM_MENUS},
    {"profile", "Pilot Profiles", MM_MENUS}, {"replay", "Replay", MM_MENUS}, {"winingrun", "Winning Run", MM_MENUS}, {"interview", "Interview", MM_MENUS},
    {"roll", "Staff Roll", MM_MENUS}, {"redcanyon", "Story Chapter 2", MM_STORY}, {"bblue", "Story Chapter 4", MM_STORY}, {"story7", "Story Chapter 6", MM_STORY},
    {"story9", "Emperor's Trial", MM_STORY}, {"storyend", "Story Ending", MM_STORY},
    {"antonio_t", "Antonio Guster", MM_PILOTS}, {"baba_t", "Baba", MM_PILOTS}, {"beastman_t", "Beastman", MM_PILOTS}, {"billy_t", "Billy", MM_PILOTS},
    {"biorex_t", "Bio Rex", MM_PILOTS}, {"blackshadow_t", "Black Shadow", MM_PILOTS}, {"bloodfalcon_t", "Blood Falcon", MM_PILOTS},
    {"captainfalcon_t", "Captain Falcon", MM_PILOTS}, {"daigoroh_t", "Daigoroh", MM_PILOTS}, {"daisangen_t", "Dai San Gen", MM_PILOTS},
    {"deathbone_t", "Deathborn", MM_PILOTS}, {"digiboy_t", "Digi-Boy", MM_PILOTS}, {"don_t", "Don Genie", MM_PILOTS}, {"clash_t", "Dr. Clash", MM_PILOTS},
    {"stewart_t", "Dr. Stewart", MM_PILOTS}, {"draq_t", "Draq", MM_PILOTS}, {"gommer_t", "Gomar & Shioh", MM_PILOTS}, {"jacklevin_t", "Jack Levin", MM_PILOTS},
    {"jamesmcloud_t", "James McCloud", MM_PILOTS}, {"jodysummer_t", "Jody Summer", MM_PILOTS}, {"tanaka_t", "John Tanaka", MM_PILOTS},
    {"kate_t", "Kate Alen", MM_PILOTS}, {"leon_t", "Leon", MM_PILOTS}, {"lily_t", "Lily Flyer", MM_PILOTS}, {"michaelchain_t", "Michael Chain", MM_PILOTS},
    {"gazelle_t", "Mighty Gazelle", MM_PILOTS}, {"ead_t", "Mr. EAD", MM_PILOTS}, {"arrowm_t", "Mrs. Arrow", MM_PILOTS}, {"octman_t", "Octoman", MM_PILOTS},
    {"sharock_t", "Phoenix", MM_PILOTS}, {"pico_t", "Pico", MM_PILOTS}, {"pj_t", "PJ", MM_PILOTS}, {"prisia_t", "Princia Ramode", MM_PILOTS}, {"qqq_t", "QQQ", MM_PILOTS}, {"rogerbuster_t", "Roger Buster", MM_PILOTS},
    {"samuraigoroh_t", "Samurai Goroh", MM_PILOTS}, {"silverneelsen_t", "Silver Neelsen", MM_PILOTS}, {"spade_t", "Spade", MM_PILOTS},
    {"arrows_t", "Super Arrow", MM_PILOTS}, {"arbingordon_t", "The Skull", MM_PILOTS}, {"zoda_t", "Zoda", MM_PILOTS},
};
#define TRACKS_N ((int)(sizeof TRACKS / sizeof TRACKS[0]))
int menu_music_catalogue(const menu_music_track **out)
{
    /* the groups in turn: the table above is in that order but for the pilots' themes, which come last on the disc's
     * list and second here */
    static menu_music_track sorted[TRACKS_N];
    static int n;
    if (!n)
        for (int g = 0; g < MM_GROUPS; g++)
            for (int k = 0; k < TRACKS_N; k++)
                if (TRACKS[k].group == g)
                    sorted[n++] = TRACKS[k];
    *out = sorted;
    return n;
}
const menu_music_track *menu_music_find(const char *file)
{
    for (int k = 0; file && k < TRACKS_N; k++)
        if (!strcmp(TRACKS[k].file, file))
            return &TRACKS[k];
    return NULL;
}
int menu_music_course_theme(const char *file)
{
    /* what a course races to: the course themes but their final-lap parts (they come with their theme), the classic
     * themes and the story's chapters' own tracks (fn_1_A1DCC's table: courses 38, 40, 42, 44) */
    static const char *const story[] = {"redcanyon", "bblue", "story7", "story9"};
    const menu_music_track *t = menu_music_find(file);
    if (!t)
        return 0;
    if (t->group == MM_COURSES) {
        const size_t n = strlen(file);
        return !(n > 2 && !strcmp(file + n - 2, "_b"));
    }
    for (unsigned k = 0; k < sizeof story / sizeof story[0]; k++)
        if (!strcmp(file, story[k]))
            return 1;
    return 0;
}
const char *menu_music_group_name(int group)
{
    static const char *const n[MM_GROUPS] = {"COURSE THEMES", "PILOT THEMES", "MENUS AND MODES", "STORY"};
    return group >= 0 && group < MM_GROUPS ? n[group] : "";
}
