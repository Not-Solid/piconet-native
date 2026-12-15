/* app_mirror.h: MIRROR MODE (Options > GAME "Mirror mode", settings.json "mirrorMode", off by default): every course raced left
 * and right swapped, as the player sees and steers it, while the race itself is the game's own, untouched.
 *
 * What changes, and where (each is the setting's only reader; nothing a race step reads is written):
 *   the picture     the world of the shown race's views drawn left and right swapped, after the motion blur and before the HUD
 *                   (gfx.h gfx_set_mirror; Aurora's lib/gx/mirror_vk.hpp): the HUD, its text and the menus read as ever
 *   the steering    a racing port's stick across and its L and R (buttons and triggers) swapped as the pad is read (app_pad.c
 *                   app_pad_status, a driven race only): what the race, its replays and the online inputs carry is the
 *                   steering the unmirrored course needs, so a mirrored racer races with and against anyone, mirrored or not
 *   the name tags   placed on the mirrored picture (app_tags.c to_screen); walls still hide them: the post mirrors the
 *                   depth buffer with the picture (mirror_vk.cpp), so the tags' depth test meets the world where it is shown
 *   the course map  its road and dots swapped across (app_minimap.inc)
 *   the sound       a placed sound's direction (spatial audio) and its left and right on the main pair swapped (app_sound_dir.c); in split screen
 *                   (no spatial placing) the main pair's left and right alone
 *   the course cards the menu's course pictures (menu_trackmap.c, through menu.h menu_mirrored) drawn swapped too
 *
 * A GAME MODE can mirror too (the fork's party.fzmode, port/native/app/modes): while the viewed racer's TEXT part reads MIRROR
 * (`show_text seat, "MIRROR"`), the picture and the steering above are turned over from what the setting gives, read once a
 * shown frame at the post point (app_mirror.c mode_says_mirror). The text is the mode's block's, the same in every game of the
 * race and in its replay, and the race is untouched as ever: a game without this hook shows the word and races unmirrored.
 * The menu's course cards follow the setting alone.
 *
 * It applies at once and only with an Aurora that draws it (AURORA_FEATURE_MIRROR: no row otherwise, and nothing above is
 * mirrored). A replay plays as recorded; with the setting on it is watched mirrored. Left as drawn: text in the world itself
 * (the course's signs, the machines' liveries) reads backwards, as in any mirror mode; the acoustics' reflections (directions from the course's geometry); the
 * course-switch fades' held pictures; any marker the game draws at a world point itself, not through the tags.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#pragma once
#include <stdint.h>

void app_mirror_start(void);      /* app_menu.c, with the other gfx hooks: the views seen and the columns given to gfx */
void app_mirror_set(int on);      /* the setting (app_menu.c apply_now): at once */
int app_mirror_available(void);   /* this Aurora draws it (Options shows the row only then) */
int app_mirror_on(void);          /* the setting (turned over by a mode's MIRROR), with an Aurora that draws it: the steering,
                                   * tags, map and sound read this */
int app_mirror_steer(void);       /* the steering swapped as the pad is read: app_mirror_on, turned over while the viewed
                                   * racer's TEXT reads INVERT (party.fzmode's inverted controls) */
int app_mirror_mode_look(void);   /* a game mode's look over the race's picture, by the viewed racer's TEXT (party.fzmode):
                                   * 1 BLINK (the eyelids), 2 TUNNEL (the middle alone seen); 0 none (menu.h menu_mode_look) */
int app_mirror_mode_rush(void);   /* a game mode's speed lines: 0 to 99 by the viewed racer's hidden OBJECTS words; -1 none
                                   * (menu.h menu_mode_rush) */
/* (the hidden words in a lower range, of 68 to 83, say the racer draws energy from the seat n - 1: party.fzmode's energy
 * drain, whose beam app_tags.h draws for every seat from the mode's block; n is not the speed lines' or a fuse's then) */
int app_mirror_mode_next(void);   /* a game mode's `say` line names what is still to come, by the same hidden words (menu.h
                                   * menu_mode_next) */
int app_mirror_mode_bomb(void);   /* the viewed racer's speed bomb, by the same hidden words: its fuse's seconds left, 0 the
                                   * blast, -1 none (menu.h menu_mode_bomb; app_step.c: the laugh) */
int app_mirror_mode_dead(void);   /* the viewed racer is a wreck until it drives again (the sign 8 of the hidden words, a sum
                                   * over 84): the overlay cuts to black with a notice (menu.h menu_mode_dead) and every
                                   * sound is muted (app_sound.c app_sound_mode_mute, from app_step.c) */
int app_mirror_mode_boost(void);  /* the seconds until a mode gives the boost: its SCORE label reads BOOST IN (the fork's
                                   * party.fzmode); -1 none. While it reads, app_step.c holds every seat's boost off
                                   * (the core's `boost s off` bits) and gives it back when it is gone */
int app_mirror_mode_raw(void);    /* the viewed racer's TEXT reads RAW: the program's map, frame rate and Now playing are
                                   * off (menu.h menu_mode_raw) */
int app_mirror_mode_left(void);   /* a timed mode's seconds left, by its SCORE part labelled TIME LEFT; -1 none (menu.h
                                   * menu_mode_left) */
int app_mirror_mode_fpv(void);    /* the viewed racer's TEXT reads FPV: the step holds the first person view (app_step.c) */
int app_mirror_setting_on(void);  /* the setting alone, with an Aurora that draws it: the menu's course cards */
