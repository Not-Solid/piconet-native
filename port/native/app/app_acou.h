/* app_acou.h: the course's baked acoustics in the program (acoustics-1, combo-1, bake-1; Options' "Acoustics", off by default).
 *
 * app_acou.cpp: the bake on a thread of its own (the course's scene from its files by rule, audio/acoustics), then each
 * sound list's lookup at the listener's place and the race's rays (a rival's sound blocked or not). No game memory is
 * read there; app_sound_acou.c reads the race and calls these.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_ACOU_H
#define APP_ACOU_H
#include <stdint.h>

#include "../audio/include/nax/render.h"   /* (the app C++ units are built without audio/include) */

#ifdef __cplusplus
extern "C" {
#endif

/* (the program's C units against the C++ one on Windows: app_acou.cpp defines APP_PROGRAM_ABI before it includes this,
 * handbook/app.md "ABI rules": a host unit calls the program's functions with SysV's convention) */
#ifdef APP_PROGRAM_ABI
#define APP_ACOU_ABI APP_PROGRAM_ABI
#else
#define APP_ACOU_ABI
#endif
/* (app_sound_acou.c) a file of the disc whole, a ".lz" file still packed; malloc'ed, NULL: none. The bake's thread. */
APP_ACOU_ABI uint8_t *app_acou_file(const char *path, uint32_t *size);
/* (app_sound_acou.c) the names of the files in disc folder `dir` ("bg"), each up to 63 characters; their count */
APP_ACOU_ABI int app_acou_folder(const char *dir, char (*names)[64], int max);

enum { APP_ACOU_NONE, APP_ACOU_BAKING, APP_ACOU_READY, APP_ACOU_FAILED };
/* the bake of `course` started (any course: once per course; another course stops the one running, and only the last
 * course's bake is ever used) on `threads` (0: the load's, half the processor's threads, 2 to 8), or read from the
 * player's cache folder when the kept one (acoustics-courseNN.bin, one a course) is this course's; its state. A course
 * not baked (no course file, a tracer over its memory budget) is APP_ACOU_FAILED and its log line says why */
int app_acou_bake(uint32_t course, int threads);
int app_acou_state(void);
/* (combo-1) the course of the last app_acou_bake (0xFFFFFFFF: none yet) */
uint32_t app_acou_course(void);
/* (combo-1) what the ready bake holds for the race (MB: its tracer and its points' records), its build's most, and the
 * widest lap distance between neighbouring points (m) */
void app_acou_bake_memory(double *held_mb, double *peak_mb, float *lap_gap);
/* seconds the bake took (ready) or has taken (baking); its points, triangles */
void app_acou_bake_facts(double *seconds, int *points, int *tris);

/* where the listener is, and what the renderer is given there */
typedef struct app_acou_where {
    int point;            /* the nearest point (-1 none) */
    float lap;            /* its lap distance */
    float gap;            /* metres from the listener to it */
    int enclosed;         /* its track class: 0 road, 1 closed pipe, 2 cylinder, 3 open tube */
    int place;            /* its enclosure by the probe rays (acou_bake.h Classify): 0 open, 1 close scenery, 2 roofed, 3 tube */
    float early_db, late_db, t60_mid; /* (mid band, the blend) the early and late level, dB against the direct at 1 m */
} app_acou_where;
enum { APP_ACOU_NO_OPEN_TAIL = 1 };   /* app_acou_look's flags: no tail from points whose place is open */
/* the listener at `pos` (its up `up`, NULL: the track's), lap distance `lap` (-1: unknown): the list's acoustics in
 * `out` (`on` 1) at the reference distance `ref_m`; 0 when the bake is not ready */
int app_acou_look(const float pos[3], const float up[3], float lap, float ref_m, int flags, nax_rnd_acou *out,
                  app_acou_where *w);
/* the listener's frame of the last look: a world direction into (right, up, forward) */
void app_acou_to_listener(const float world[3], float out[3]);
/* (combo-1) the last look's reflection `s` (0..5) as a direction in the world (unit, or 0 when it has none) */
void app_acou_slot_world(int s, float out[3]);
/* 1 when the course's scene lies between a and b (the bake's tracer; 0 when not ready) */
int app_acou_blocked(const float a[3], const float b[3]);

#ifdef __cplusplus
}
#endif
#endif
