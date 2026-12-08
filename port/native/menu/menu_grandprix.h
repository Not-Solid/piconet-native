/* menu_grandprix.h: Solo -> GRAND PRIX, the page of the game's own Grand Prix (five races of a cup against 29 CPUs,
 * its results, standings, spare machines and save: port/native/app/app_grandprix.c). A 3D page of menu.c's
 * (PAGE_GRANDPRIX), like Solo's RACE and TIME ATTACK: CUP, CLASS, MACHINE (the machine picker; the Garage's build),
 * START with the cup's five courses. With "Follow the game's progression" on, a cup or class the player's save has
 * not opened is locked (menu_progress.h) and START does not start.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_GRANDPRIX_H
#define MENU_GRANDPRIX_H
#include <stdint.h>

struct garage_build;

/* the program's start (app_menu.c fills it): the cup (1 Ruby .. 5 AX), the class (0 Novice .. 3 Master), the build;
 * 0 asked, else not now. NULL: no Grand Prix */
extern int (*menu_grandprix_start)(uint32_t cup, uint32_t cls, const struct garage_build *b);

enum { MGP_ROW_CUP, MGP_ROW_CLASS, MGP_ROW_MACHINE, MGP_ROW_START, MGP_ROWS };
extern char mgp_value[MGP_ROWS][96];   /* the rows' values, under their words (menu.c's s_pages) */

void mgp_enter(void);                  /* the page opens from Solo: the build is the Garage's */
void mgp_values_now(void);             /* each update: the values from the cup, the class and the build */
int mgp_asked(void);                   /* START taken: the page takes nothing until the race */
int mgp_row_dim(int row);              /* START dimmed while the cup or the class is locked (its value says Locked) */
int mgp_ok(int row);                   /* A on a row: 2 on MACHINE (menu.c opens the machine picker, as RACE's), 0 else */
int mgp_keys(int row, uint32_t pressed, uint32_t repeat);   /* Left and Right on CUP, CLASS and MACHINE: 1 when taken */
void mgp_back_from_race(void);         /* the page again after its cup (menu.c menu_show_grandprix) */
void menu_show_grandprix(void);        /* menu.c: the menu on again, on this page (app_menu.c, after the cup) */

#endif
