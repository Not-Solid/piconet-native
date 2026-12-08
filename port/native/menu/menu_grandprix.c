/* menu_grandprix.c: Solo -> GRAND PRIX (menu_grandprix.h). The page's rows are menu.c's 3D rows (PAGE_GRANDPRIX);
 * this file holds what they say and do: CUP (the game's cups, 1 Ruby .. 5 AX: the select screen's ids, the rows of
 * the game's cup table), CLASS (Novice, Standard, Expert, Master), MACHINE the Garage's build (Left and Right step its
 * machine, A opens the machine picker: menu.c, the RACE page's piece), START asks the program for the game's own Grand
 * Prix (menu_grandprix_start), its value the cup's five courses in order, by the game's own table (archive.c
 * fn_1_12EF24). With the progression followed (menu_progress.h) a cup or class the save has not opened says Locked and
 * START waits; the game's own tests decide it (progress_cup_locked, progress_class_locked).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <string.h>

#include "menu.h"
#include "menu_garage.h"
#include "menu_grandprix.h"
#include "menu_progress.h"
#include "menu_setrow.h"

int (*menu_grandprix_start)(uint32_t cup, uint32_t cls, const struct garage_build *b);
char mgp_value[MGP_ROWS][96];

extern int16_t fn_1_12EF24(int16_t cup, int16_t race);   /* a course of a cup (the game's table, .rodata 0x8230) */

enum { CUPS = 5, CLASSES = 4, RACES = 5 };
static const char *const s_cups[CUPS] = {"Ruby", "Sapphire", "Emerald", "Diamond", "AX"};
static const char *const s_classes[CLASSES] = {"Novice", "Standard", "Expert", "Master"};
static int s_cup, s_class;   /* 0-based: the cup id is s_cup + 1 */
static int s_asked;          /* START taken, the cup not yet begun */

void mgp_enter(void)
{
    s_asked = 0;
    /* (the page's locks as the save's progression gives them, for the log: menu_progress.c) */
    fprintf(stderr, "menu: GRAND PRIX: the page: Diamond cup %s, AX cup %s, Master class %s\n",
            progress_cup_locked(4) ? "locked" : "open", progress_cup_locked(5) ? "locked" : "open",
            progress_class_locked(3) ? "locked" : "open");
}
int mgp_asked(void) { return s_asked; }
void mgp_back_from_race(void) { s_asked = 0; }

static int locked(void) { return progress_cup_locked(s_cup + 1) || progress_class_locked(s_class); }

int mgp_row_dim(int row) { return row == MGP_ROW_START && !s_asked && locked(); }

void mgp_values_now(void)
{
    snprintf(mgp_value[MGP_ROW_CUP], sizeof mgp_value[0], "%s%s", s_cups[s_cup],
             progress_cup_locked(s_cup + 1) ? "  Locked" : "");
    snprintf(mgp_value[MGP_ROW_CLASS], sizeof mgp_value[0], "%s%s", s_classes[s_class],
             progress_class_locked(s_class) ? "  Locked" : "");
    garage_build b;
    if (garage_ready()) {
        garage_get(&b);
        garage_name(&b, mgp_value[MGP_ROW_MACHINE], sizeof mgp_value[0]);
    } else
        mgp_value[MGP_ROW_MACHINE][0] = 0;
    char *v = mgp_value[MGP_ROW_START];
    if (s_asked) {
        snprintf(v, sizeof mgp_value[0], "%s", "Starting");
        return;
    }
    if (locked()) {
        snprintf(v, sizeof mgp_value[0], "%s", "Locked");
        return;
    }
    size_t k = 0;
    v[0] = 0;
    for (int i = 0; i < RACES && k + 1 < sizeof mgp_value[0]; i++) {
        char name[40];
        menu_course_name((uint32_t)fn_1_12EF24((int16_t)(s_cup + 1), (int16_t)i), name, sizeof name);
        k += (size_t)snprintf(v + k, sizeof mgp_value[0] - k, "%s%s", i ? ", " : "", name);
    }
}

/* CUP, CLASS and MACHINE as setting rows (menu_setrow.h): the cups and the machines choices of many, round; the class a
 * choice of four */
static int row_look(void *u, int h, msr_look *out)
{
    (void)u;
    memset(out, 0, sizeof *out);
    if (h == MGP_ROW_CUP || h == MGP_ROW_MACHINE) {
        out->kind = MSR_CHOICE;
        return 1;
    }
    if (h == MGP_ROW_CLASS) {
        out->kind = MSR_CHOICE, out->count = CLASSES, out->chosen = s_class;
        out->first = s_class <= 0, out->last = s_class >= CLASSES - 1;
        for (int k = 0; k < CLASSES; k++)
            out->names[k] = s_classes[k];
        return 1;
    }
    return 0;
}
static void row_step(void *u, int h, int end, int step)
{
    (void)u, (void)end;
    if (step == 0)
        step = 1;
    if (h == MGP_ROW_CUP)
        s_cup = (s_cup + step + CUPS) % CUPS;
    else if (h == MGP_ROW_CLASS)
        s_class = s_class + step < 0 ? 0 : s_class + step > CLASSES - 1 ? CLASSES - 1 : s_class + step;
    else if (h == MGP_ROW_MACHINE && garage_ready()) {   /* (past the machines the player does not own, when followed) */
        garage_build gb;
        int k = 0;
        do
            garage_rows_step(GARAGE_MACHINE, step), garage_get(&gb);
        while (progress_build_locked(&gb) && ++k < 41);
    }
}
static const msr_source s_rows = {NULL, row_look, row_step, NULL};

int mgp_keys(int row, uint32_t pressed, uint32_t repeat)
{
    msr_look lk;
    msr_act act;
    int end = 0;
    if (s_asked || !row_look(NULL, row, &lk) || !msr_keys(&lk, &end, pressed, repeat, &act))
        return 0;
    msr_do(&s_rows, row, &act);
    return 1;
}

int mgp_ok(int row)
{
    if (s_asked)
        return 0;
    if (row == MGP_ROW_CUP || row == MGP_ROW_CLASS) {
        mgp_keys(row, MENU_BTN_OK, 0);   /* (a setting row's A: the next value, menu_setrow.h) */
        return 0;
    }
    if (row == MGP_ROW_MACHINE)
        return garage_ready() ? 2 : 0;
    if (row == MGP_ROW_START && menu_grandprix_start && garage_ready() && !locked()) {
        garage_build b;
        garage_get(&b);
        if (menu_grandprix_start((uint32_t)s_cup + 1, (uint32_t)s_class, &b) == 0) {
            s_asked = 1;
            fprintf(stderr, "menu: GRAND PRIX: START: the %s cup, %s class (the page said \"%s\")\n", s_cups[s_cup],
                    s_classes[s_class], mgp_value[MGP_ROW_START]);
        }
    }
    return 0;
}
