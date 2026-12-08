/* menu_timeattack.h: Solo -> TIME ATTACK, the page of the game's own Time Attack (three laps, its records, ghost,
 * results and menus: port/native/app/app_timeattack.c). A 3D page of menu.c's (PAGE_TIMEATTACK), like Solo's RACE:
 * COURSE (the course picker), MACHINE (the machine picker; the Garage's build), GHOST (the fastest stored ghost of the
 * course, each other one, the staff ghost, none), EXPORT GHOST (the chosen ghost as a .gci for Dolphin or a console),
 * START with the course's record.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_TIMEATTACK_H
#define MENU_TIMEATTACK_H
#include <stdint.h>

struct garage_build;

/* the ghost raced against: none, the course's fastest stored one, the staff ghost, one stored file */
enum { MTA_GHOST_OFF, MTA_GHOST_BEST, MTA_GHOST_STAFF, MTA_GHOST_FILE };
/* the program's start (app_menu.c fills it): the course, the build, the ghost (MTA_GHOST_FILE: file, its place in the
 * store as menu_timeattack_ghosts names it); 0 asked, else not now. NULL: no Time Attack */
extern int (*menu_timeattack_start)(uint32_t course, const struct garage_build *b, int ghost, const char *file);
/* one stored ghost of a course */
typedef struct mta_ghost {
    uint32_t time;       /* min << 20 | sec << 12 | ms */
    int automatic;       /* the course's auto-saved best */
    char file[260];      /* its place in the store */
} mta_ghost;
#define MTA_GHOSTS_MAX 40
/* the program's ghosts of a course (app_menu.c fills it; the Ghosts folder read off the game thread): the course's
 * stored ghosts, fastest first, at most max into out (the count; -1 while the folder is read the first time);
 * *staff_disc 1 when the disc has the course's staff ghost; again: the folder read again (the page opened). NULL: none */
extern int (*menu_timeattack_ghosts)(uint32_t course, mta_ghost *out, int max, int *staff_disc, int again);
/* the program's export (app_menu.c fills it): the stored ghost FILE written as a .gci where the player chooses (the
 * system's save dialog), NAME the file's name offered; 0 asked (the row's line comes by mta_export_said), -1 not now */
extern int (*menu_timeattack_export)(const char *file, const char *name);
void mta_export_said(const char *text);   /* the EXPORT GHOST row's line after an export (app_menu.c) */

enum { MTA_ROW_COURSE, MTA_ROW_MACHINE, MTA_ROW_GHOST, MTA_ROW_EXPORT, MTA_ROW_START, MTA_ROWS };
extern char mta_value[MTA_ROWS][64];   /* the rows' values, under their words (menu.c's s_pages) */

void mta_enter(void);                  /* the page opens from Solo: the build is the Garage's */
void mta_values_now(void);             /* each update: the values from the course and the build */
int mta_asked(void);                   /* START taken: the page takes nothing until the race */
/* A on a row: 1 when it opened the course picker (menu_picker.c, over the page), 2 on MACHINE (menu.c opens the
 * machine picker, as RACE's), 0 else */
int mta_ok(int row, double now);
int mta_keys(int row, uint32_t pressed, uint32_t repeat);   /* Left and Right on COURSE, MACHINE, GHOST: 1 when taken */
int mta_row_dim(int row);              /* 1: the row has nothing to do (GHOST with no ghost; EXPORT GHOST with no stored one) */
void mta_back_from_race(void);         /* the page again after its race (menu.c menu_show_timeattack) */
void menu_show_timeattack(void);       /* menu.c: the menu on again, on this page (app_menu.c, after the race) */

#endif
