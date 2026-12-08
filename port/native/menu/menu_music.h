/* menu_music.h: the music library's catalogue (menu/README.md "The music library"): every track the player can pick,
 * by its file's name on the disc, with the name players know and its group. The BGM table's jingles (the goal, the
 * retire, the results stings, the card check) are not in it. Custom music later adds entries; the choices keep names.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_MUSIC_H
#define MENU_MUSIC_H
enum { MM_COURSES, MM_PILOTS, MM_MENUS, MM_STORY, MM_GROUPS };
typedef struct menu_music_track {
    const char *file;    /* the file's name on the disc, no folder nor .adx ("mutecity"): the choice's word */
    const char *name;    /* "Mute City" */
    int group;           /* MM_* */
} menu_music_track;
/* the catalogue in its order (the groups in turn); its count */
int menu_music_catalogue(const menu_music_track **out);
/* a track's entry by its file's name, NULL when not in it */
const menu_music_track *menu_music_find(const char *file);
/* 1: a track a course can race to (COURSE MUSIC's list): a course theme (its final-lap part follows by itself), a
 * classic theme, a story chapter's own track; 0 a final-lap part, a pilot's theme, a menu's track */
int menu_music_course_theme(const char *file);
/* a group's heading ("COURSE THEMES") */
const char *menu_music_group_name(int group);
#endif
