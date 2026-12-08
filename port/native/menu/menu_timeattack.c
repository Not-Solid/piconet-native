/* menu_timeattack.c: Solo -> TIME ATTACK (menu_timeattack.h). The page's rows are menu.c's 3D rows (PAGE_TIMEATTACK);
 * this file holds what they say and do: COURSE from the demo's course list (as RACE's: the courses the program runs),
 * A opens the course picker; MACHINE the Garage's build (Left and Right step its machine, A opens the machine picker:
 * menu.c, the RACE page's piece); GHOST, stepped with Left and Right: "Best" (the fastest ghost of the course in the
 * store, the Ghosts folder, its time: the program's list, menu_timeattack_ghosts, read off the game thread), each other
 * stored ghost of the course (its time, and the name of the course's record with that time when the save has one),
 * "Staff" (the course's staff ghost, when the player has it: bought in the game's shop with "Follow the game's
 * progression" on, always with it off; its time the game's), "Off"; with none, "None" and the row dim; EXPORT GHOST
 * writes the chosen stored ghost as a .gci (the program's save dialog, menu_timeattack_export), dim for Staff and Off;
 * START asks the program for the game's own Time Attack (menu_timeattack_start), its value the course's record from the
 * player's save (menu_progress.c), written as the project writes times: 1'45"300.
 * No laps, no CPUs, no rules: the game's Time Attack is three laps alone against the ghost.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <string.h>

#include "menu.h"
#include "menu_coursepick.h"
#include "menu_garage.h"
#include "menu_picker.h"
#include "menu_progress.h"
#include "menu_setrow.h"
#include "menu_timeattack.h"
#include "sim_demo.h"

int (*menu_timeattack_start)(uint32_t course, const struct garage_build *b, int ghost, const char *file);
int (*menu_timeattack_ghosts)(uint32_t course, mta_ghost *out, int max, int *staff_disc, int again);
int (*menu_timeattack_export)(const char *file, const char *name);
char mta_value[MTA_ROWS][64];

static int s_course;   /* an index into the demo's course list (sim_demo_courses_now) */
static int s_asked;    /* START taken, the race not yet begun */
static int s_ghost = MTA_GHOST_BEST;   /* the ghost asked for (shown as the course allows: ghost_now) */
static char s_file[260];               /* MTA_GHOST_FILE: the stored ghost asked for */
static int s_look_again = 1;           /* the Ghosts folder read again at the next update (the page opened) */
static mta_ghost s_list[MTA_GHOSTS_MAX];   /* the course's stored ghosts, fastest first */
static int s_n;
static int s_unread;                    /* the store not read yet (the program's first look, on its own thread): GHOST and
                                         * EXPORT GHOST say nothing until it is, never a "None" that turns into a time */
static uint32_t s_best, s_staff;       /* the course's fastest stored ghost's and the staff ghost's times (0: none) */
static char s_said[64];                /* EXPORT GHOST's line after an export ("" none) */

static int courses_n(void) { return (int)sim_demo_courses_now()->n; }
static uint32_t course_at(int i) { return courses_n() > 0 ? sim_demo_courses_now()->at[i % courses_n()].stage : 1; }

void mta_enter(void) { s_asked = 0, s_look_again = 1, s_said[0] = 0; }
int mta_asked(void) { return s_asked; }
void mta_back_from_race(void) { s_asked = 0, s_look_again = 1, s_said[0] = 0; }
void mta_export_said(const char *text) { snprintf(s_said, sizeof s_said, "%s", text ? text : ""); }

/* the course's ghosts now: the stored ones (the fastest's time), the staff ghost's when the player has it */
static void ghosts_now(uint32_t course)
{
    int disc = 0;
    s_n = 0;
    if (menu_timeattack_ghosts)
        s_n = menu_timeattack_ghosts(course, s_list, MTA_GHOSTS_MAX, &disc, s_look_again);
    if (s_unread && s_n >= 0)
        fprintf(stderr, "menu: TIME ATTACK: the ghost store is read: %d of course %u\n", s_n, course);
    else if (!s_unread && s_n < 0)
        fprintf(stderr, "menu: TIME ATTACK: the ghost store is being read: GHOST waits for it\n");
    s_unread = s_n < 0;
    if (s_n < 0)
        s_n = 0;
    s_look_again = 0;
    s_best = s_n ? s_list[0].time : 0;
    s_staff = disc && (!progress_follow() || progress_staff_bought(course)) ? progress_staff_time(course) : 0;
}
/* the stored ghost asked for (MTA_GHOST_FILE): its place in the list (0 is Best's), -1 when the course has it not */
static int file_at(void)
{
    for (int i = 1; i < s_n; i++)
        if (!strcmp(s_list[i].file, s_file))
            return i;
    return -1;
}
/* the ghost raced against: the one asked for when the course has it, else Best, else the staff ghost, else none */
static int ghost_now(void)
{
    if (s_ghost == MTA_GHOST_OFF)
        return MTA_GHOST_OFF;
    if (s_ghost == MTA_GHOST_STAFF && s_staff)
        return MTA_GHOST_STAFF;
    if (s_ghost == MTA_GHOST_FILE && file_at() > 0)
        return MTA_GHOST_FILE;
    if (s_best)
        return MTA_GHOST_BEST;
    return s_staff ? MTA_GHOST_STAFF : MTA_GHOST_OFF;
}
/* the stored ghost chosen now (NULL: Staff, Off or none) */
static const mta_ghost *stored_now(void)
{
    const int g = ghost_now();
    return g == MTA_GHOST_BEST ? &s_list[0] : g == MTA_GHOST_FILE ? &s_list[file_at()] : NULL;
}
static void time_text(char *out, size_t n, const char *word, uint32_t t)
{
    snprintf(out, n, "%s %u'%02u\"%03u", word, t >> 20 & 0xFFu, t >> 12 & 0xFFu, t & 0xFFFu);
}
int mta_row_dim(int row)
{
    if (s_unread && (row == MTA_ROW_GHOST || row == MTA_ROW_EXPORT))
        return 0;   /* (nothing to say yet: neither dim nor a value) */
    return (row == MTA_ROW_GHOST && !s_best && !s_staff) || (row == MTA_ROW_EXPORT && (!stored_now() || !menu_timeattack_export));
}
/* a stored ghost's words: its time, and the course's record's name when the save has a record of that time */
static void ghost_words(char *out, size_t n, uint32_t course, const mta_ghost *g)
{
    char name[20], t[32];
    time_text(t, sizeof t, "", g->time);
    snprintf(out, n, "%s", t + 1);
    if (progress_record_name(course, g->time, name, sizeof name) == 0 && name[0])
        snprintf(out + strlen(out), n - strlen(out), " %s", name);
}

void mta_values_now(void)
{
    menu_course_name(course_at(s_course), mta_value[MTA_ROW_COURSE], sizeof mta_value[0]);
    garage_build b;
    if (garage_ready()) {
        garage_get(&b);
        garage_name(&b, mta_value[MTA_ROW_MACHINE], sizeof mta_value[0]);
    } else
        mta_value[MTA_ROW_MACHINE][0] = 0;
    const uint32_t course = course_at(s_course);
    ghosts_now(course);
    char *g = mta_value[MTA_ROW_GHOST];
    if (s_unread) {
        g[0] = 0;
        mta_value[MTA_ROW_EXPORT][0] = 0;
    } else if (!s_best && !s_staff)
        snprintf(g, sizeof mta_value[0], "%s", "None");
    else if (ghost_now() == MTA_GHOST_BEST)
        time_text(g, sizeof mta_value[0], "Best", s_best);
    else if (ghost_now() == MTA_GHOST_FILE)
        ghost_words(g, sizeof mta_value[0], course, &s_list[file_at()]);
    else if (ghost_now() == MTA_GHOST_STAFF)
        time_text(g, sizeof mta_value[0], "Staff", s_staff);
    else
        snprintf(g, sizeof mta_value[0], "%s", "Off");
    /* dimmed, the row says why: no saved ghost here, or GHOST is on Staff or Off */
    if (s_unread)
        ;
    else if (!s_said[0] && menu_timeattack_export && !stored_now())
        snprintf(mta_value[MTA_ROW_EXPORT], sizeof mta_value[0], "%s",
                 s_n > 0 ? "Choose a saved ghost in GHOST" : "No saved ghost for this course");
    else
        snprintf(mta_value[MTA_ROW_EXPORT], sizeof mta_value[0], "%s", s_said);
    const uint32_t t = progress_course_time(course_at(s_course));
    if (s_asked)
        snprintf(mta_value[MTA_ROW_START], sizeof mta_value[0], "%s", "Starting");
    else if (t)
        snprintf(mta_value[MTA_ROW_START], sizeof mta_value[0], "Record %u'%02u\"%03u", t >> 20 & 0xFFu, t >> 12 & 0xFFu,
                 t & 0xFFFu);
    else
        mta_value[MTA_ROW_START][0] = 0;
}

/* COURSE, MACHINE and GHOST as setting rows (menu_setrow.h): choices of many, round */
static int row_look(void *u, int h, msr_look *out)
{
    (void)u;
    memset(out, 0, sizeof *out);
    if (h != MTA_ROW_COURSE && h != MTA_ROW_MACHINE && !(h == MTA_ROW_GHOST && !s_unread && !mta_row_dim(h)))
        return 0;
    out->kind = MSR_CHOICE;
    return 1;
}
static void row_step(void *u, int h, int end, int step)
{
    (void)u, (void)end;
    if (step == 0)
        step = 1;
    if (h == MTA_ROW_COURSE && courses_n() > 0)
        s_course = (s_course + step + courses_n()) % courses_n();
    else if (h == MTA_ROW_MACHINE && garage_ready()) {   /* (past the machines the player does not own, when followed) */
        garage_build gb;
        int k = 0;
        do
            garage_rows_step(GARAGE_MACHINE, step), garage_get(&gb);
        while (progress_build_locked(&gb) && ++k < 41);
    } else if (h == MTA_ROW_GHOST) {   /* Best, each other stored ghost, Staff, Off: the ones the course has */
        const int n = s_n + 2;             /* (0 Best, 1 .. s_n - 1 the others, s_n Staff, s_n + 1 Off) */
        const int now = ghost_now();
        int at = now == MTA_GHOST_BEST ? 0 : now == MTA_GHOST_FILE ? file_at() : now == MTA_GHOST_STAFF ? s_n : s_n + 1;
        for (int k = 0; k < n; k++) {
            at = (at + (step > 0 ? 1 : n - 1)) % n;
            if (at < s_n || (at == s_n && s_staff) || at == s_n + 1)
                break;
        }
        if (at == 0)
            s_ghost = MTA_GHOST_BEST;
        else if (at < s_n)
            s_ghost = MTA_GHOST_FILE, snprintf(s_file, sizeof s_file, "%s", s_list[at].file);
        else
            s_ghost = at == s_n ? MTA_GHOST_STAFF : MTA_GHOST_OFF;
        s_said[0] = 0;
    }
}
static const msr_source s_rows = {NULL, row_look, row_step, NULL};

int mta_keys(int row, uint32_t pressed, uint32_t repeat)
{
    msr_look lk;
    msr_act act;
    int end = 0;
    if (s_asked || !row_look(NULL, row, &lk) || !msr_keys(&lk, &end, pressed, repeat, &act))
        return 0;
    msr_do(&s_rows, row, &act);
    return 1;
}

static int course_picked(void *user, uint32_t course)
{
    (void)user;
    for (int i = 0; i < courses_n(); i++)
        if (course_at(i) == course)
            s_course = i;
    fprintf(stderr, "menu: TIME ATTACK: course %u chosen in the course picker\n", course);
    return 1;
}

int mta_ok(int row, double now)
{
    if (s_asked)
        return 0;
    if (row == MTA_ROW_COURSE) {
        uint32_t l[CPK_COURSES_MAX];
        int n = 0;
        for (int i = 0; i < courses_n() && n < CPK_COURSES_MAX; i++)
            l[n++] = course_at(i);
        const cpk_spec sp = {.courses = l, .n = n, .chosen = course_at(s_course), .backdrop = CPK_LIVE, .title = "COURSE",
                             .confirm_word = "Choose", .back_word = "Back", .confirm = course_picked, .who = "TIME ATTACK"};
        mpk_open_with(now, &sp);
        return 1;
    }
    if (row == MTA_ROW_MACHINE)
        return garage_ready() ? 2 : 0;
    if (row == MTA_ROW_GHOST) {   /* A (and a click) steps the choice, as on RACE's and GRAND PRIX's choice rows */
        mta_keys(row, MENU_BTN_OK, 0);
        return 0;
    }
    if (row == MTA_ROW_EXPORT && stored_now() && menu_timeattack_export) {
        /* the file's name offered: the course, the time, the record's name (as the GHOST row says them) */
        const uint32_t course = course_at(s_course);
        const mta_ghost *st = stored_now();
        char cname[64], words[64], name[160];
        menu_course_name(course, cname, sizeof cname);
        ghost_words(words, sizeof words, course, st);
        snprintf(name, sizeof name, "%s %s", cname, words);
        if (menu_timeattack_export(st->file, name) == 0)
            fprintf(stderr, "menu: TIME ATTACK: EXPORT GHOST of %s (the page said \"%s\")\n", st->file, mta_value[MTA_ROW_GHOST]);
        return 0;
    }
    if (row == MTA_ROW_START && menu_timeattack_start && garage_ready() && !s_unread) {
        garage_build b;
        garage_get(&b);
        const uint32_t course = course_at(s_course);
        const mta_ghost *st = stored_now();
        if (menu_timeattack_start(course, &b, ghost_now(), ghost_now() == MTA_GHOST_FILE ? st->file : NULL) == 0) {
            s_asked = 1;
            fprintf(stderr, "menu: TIME ATTACK: START on course %u, ghost \"%s\" (the page said \"%s\")\n", course,
                    mta_value[MTA_ROW_GHOST], mta_value[MTA_ROW_START]);
        }
    }
    return 0;
}
