/* menu_practice.c: Solo -> PRACTICE (README.md "Practice"), a flat page over the demo race as Options' are: the modes on
 * the left (BUILT-IN: the race with no mode and Quick Play's set; YOURS: the .fzmode files of the data folder's Modes
 * folder), the chosen mode on the right (its name, its line, its parameters, the course and the machine) and START.
 * The modes, their parameters and their values are the program's (menu.h menu_modes_*: app/app_modes.cpp); START is
 * taken by the program (menu_practice_take), which races the mode on the course with the CPUs the mode wants, the
 * practice's rewind and save over it.
 *
 * The modes' list, the chosen mode's head and its rows are the mode picker's (menu_modepick.h); every row on the right
 * is a setting row (menu_setrow.h: the look and what the buttons and the pointer do, as on Options).
 *
 * Direction D (Theme.axaml), as Options: panels of the Well tone (corners 14), rows 64 px, the focused row a Raised
 * slab with a green tick, the one primary (START) a green leaning plate with black words; the chosen mode keeps its
 * green tick while the focus is on its rows. Motion: 120 ms for the slab and the scroll (EaseOut), none with reduced
 * motion.
 *
 * Controls: Up/Down choose; on a mode, A or Right goes to its settings (the mode on the right is always the one under
 * the cursor); in the settings a row's own (menu_setrow.h: Left/Right change it, held a number goes on, A the next
 * value or a range's other end), A on START (or START anywhere) starts; B goes back to the modes, B again leaves. A on
 * the Course row (or a click on it) opens the course picker (menu_coursepick.h) over the page with the mode's courses;
 * Left/Right still step through them. Y (anywhere) opens the PRESETS sheet (menu_presets.h) in the right panel's place.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_2d.h"
#include "menu_ui.h"
#include "menu_glyph.h"
#include "menu_garage.h"
#include "menu_mpick.h"
#include "menu_progress.h"
#include "menu_setrow.h"
#include "menu_modepick.h"
#include "menu_coursepick.h"
#include "menu_picker.h"
#include "menu_presets.h"
#include "menu_tree.h"
#include "gfx.h"
#include "sim_demo.h"

/* (the menu_modes_* hooks are the mode picker's: menu_modepick.c) */


/* ---- the layout, 1080ths ---- */
#define LX0 64.0f              /* the modes' panel */
#define LX1 404.0f
#define RX0 420.0f             /* the chosen mode's */
#define RX1 s_rx1
static float s_rx1 = 1140.0f;
static float s_panel[2] = {720.0f, 0.60f};   /* the right panel's width at most, the share of the picture it ends before */
#define PY0 160.0f
#define PY1 980.0f
#define ROW_H MSR_ROW_H        /* a setting's (menu_setrow.h) */
#define LIST_Y0 (PY0 + 20.0f)
#define LIST_Y1 (PY1 - 20.0f)
#define SET_Y0 (PY0 + 168.0f)  /* the settings under the mode's name and line */
#define START_H 76.0f
#define SET_Y1 (PY1 - START_H - 36.0f)
#define T_QUICK 0.12f
#define WELL 0x171917FFu
#define RAISED 0x232623FFu

/* the pointer's items: 0x6000.. (README.md "Pointer item ranges"; until 2026-11-16 0x4000.., over the Replays page's
 * rows, the question's and the pause's), then the machine sheet's from HT_END */
enum {
    HT_MODE = 0x6000,      /* + list index (the mode picker's) */
    HT_ROW = 0x6100,       /* + setting * MSR_HITS + its part (menu_setrow.h MSR_HIT_*) */
    HT_START = 0x6800,
    HT_HINT = 0x6810,      /* + slot */
    HT_END = 0x6820
};

#define SETS_MAX 72            /* a mode's rows (64 at most), then the course, the machine, START */
enum { COL_MODES, COL_SETS };
enum { SET_PARAM, SET_COURSE, SET_MACHINE, SET_START };

static struct {
    double now;
    int col;
    mmp_picker pk;             /* the modes (menu_modepick.h): the one under the cursor is the one shown and raced */
    int set;                   /* the setting focused */
    int nsets, params;
    int set_kind[SETS_MAX];
    msr_look look[SETS_MAX];   /* each row's look (read again after every change: one value may change another's) */
    char label[SETS_MAX][64];
    char key[SETS_MAX][32];    /* each row's key in the driver's tree (a parameter's own name: mmp_row_key) */
    msr_drawn drawn[SETS_MAX];
    int end;                   /* a range's end being set (0 low, 1 high) */
    int drag;                  /* the row whose bar the pointer drags, + 1 (0 none) */
    float px;
    int pvalid, pheld;
    /* glides: the settings' slab and list */
    float sf_from, sf_to, st_from, st_to;
    double t_sf, t_st;
    /* the course: an index into the mode's courses, or the demo's list when the mode names none */
    int course_i;
    uint32_t course_list[128];
    int ncourses;
    int asked;                 /* START: 1 asked, 2 taken by the program */
    int click;
    uint32_t click_btn;
    uint32_t hint_btn[5];
    float appear;
    int ready;
    double bad_at;             /* START or A taken on a mode whose file does not compile: its line lit since */
} P;

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static mpick_sheet s_pick;     /* the MACHINE row's picker (menu_mpick.h), over the page while open */
static mps_sheet s_sheet;      /* the PRESETS sheet (menu_presets.h), in the right panel's place while open */
static const mps_source *s_ps; /* the page's presets (the store's, menu_presets.h; MENU_PRESETS_TEST=1: the made-up list) */
static mps_store s_store;
static uint32_t s_rows_rev;   /* moved on with every change of a row's value (menu_practice_peek) */
static uint32_t s_modes_gen;   /* moved on when the program's list of modes changes (a preset's state may change) */
static float ease(float x)   /* EaseOut, cubic-bezier(.2, .8, .2, 1) (MT.ease_d), as Options' */
{
    x = clamp01(x);
    const float *p = MT.ease_d;
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 24; i++) {
        t = 0.5f * (lo + hi);
        const float u = 1 - t, bx = 3 * u * u * t * p[0] + 3 * u * t * t * p[2] + t * t * t;
        if (bx < x)
            lo = t;
        else
            hi = t;
    }
    const float u = 1 - t;
    return 3 * u * u * t * p[1] + 3 * u * t * t * p[3] + t * t * t;
}
static float glide(float from, float to, double t0, float len)
{
    if (opt_reduced())
        return to;
    return from + (to - from) * ease((float)((P.now - t0) / len));
}
static uint32_t with_a(uint32_t c, float a)
{
    return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFFu) * clamp01(a) + 0.5f);
}
static float now_of(float from, float to, double t0) { return glide(from, to, t0, T_QUICK); }
static const mps_page s_pspage;
static void picker_ready(void)
{
    if (P.ready)
        return;
    s_ps = mps_test_source(MPS_TEST_PRACTICE, "Race");
    if (!s_ps)
        s_ps = mps_store_init(&s_store, &s_pspage);
    mmp_init(&P.pk, HT_MODE, LIST_Y1 - LIST_Y0 - MPS_HEAD_H, NULL, NULL);   /* (every mode: no filter) */
    P.ready = 1;
}
static int mode_now(void) { return mmp_mode(&P.pk); }
static const menu_mode_row *row_now(void) { return mmp_current(&P.pk); }

/* ---- the rows: the mode's (the picker's), the course, the machine, START ---- */
static int courses_n(void) { return P.ncourses ? P.ncourses : (int)sim_demo_courses_now()->n; }
static uint32_t course_at(int i)
{
    const int n = courses_n();
    if (n <= 0)
        return 1;
    i = ((i % n) + n) % n;
    return P.ncourses ? P.course_list[i] : sim_demo_courses_now()->at[i].stage;
}
/* one row's look as the program holds it now */
static void look_read(int k)
{
    msr_look *lk = &P.look[k];
    memset(lk, 0, sizeof *lk);
    switch (P.set_kind[k]) {
    case SET_PARAM:
        mmp_row(&P.pk, k, P.label[k], sizeof P.label[k], lk);
        mmp_row_key(&P.pk, k, P.key[k], sizeof P.key[k]);
        break;
    case SET_COURSE: {   /* "Mute City · Twist Road": names repeat across venues (the Replays page's form) */
        char venue[48], track[64];
        snprintf(P.label[k], sizeof P.label[k], "Course");
        snprintf(P.key[k], sizeof P.key[k], "course");
        menu_course_words(course_at(P.course_i), venue, sizeof venue, track, sizeof track);
        snprintf(lk->value, sizeof lk->value, "%s%s%s", venue, track[0] ? " \xC2\xB7 " : "", track);
        lk->kind = MSR_CHOICE, lk->first = lk->last = courses_n() <= 1;
        break;
    }
    case SET_MACHINE: {
        snprintf(P.label[k], sizeof P.label[k], "Machine");
        snprintf(P.key[k], sizeof P.key[k], "machine");
        lk->kind = MSR_CHOICE;
        garage_build gb;
        if (garage_ready()) {
            garage_get(&gb);
            garage_name(&gb, lk->value, sizeof lk->value);
        }
        break;
    }
    default: P.label[k][0] = 0; break;
    }
}
static void looks_read(void)
{
    for (int k = 0; k < P.nsets; k++)
        look_read(k);
}
static void sets_read(void)
{
    P.params = mmp_rows(&P.pk);
    if (P.params > SETS_MAX - 3)
        P.params = SETS_MAX - 3;
    P.nsets = 0;
    for (int k = 0; k < P.params; k++)
        P.set_kind[P.nsets++] = SET_PARAM;
    P.set_kind[P.nsets++] = SET_COURSE;
    P.set_kind[P.nsets++] = SET_MACHINE;
    P.set_kind[P.nsets++] = SET_START;
    /* the courses the mode names (Death Race's eleven), else the demo's list (Quick Play's pool) */
    const uint32_t was = course_at(P.course_i);
    const int m = mode_now();
    P.ncourses = menu_modes_courses && m >= 0 ? menu_modes_courses(m, P.course_list, 128) : 0;
    int found = -1;
    for (int i = 0; i < courses_n() && found < 0; i++)
        if (course_at(i) == was)
            found = i;
    P.course_i = found >= 0 ? found : 0;
    if (P.set >= P.nsets)
        P.set = P.nsets - 1;
    looks_read();
}

/* ---- focus and scroll ---- */
static void mode_set(int i)
{
    const int was = P.pk.cur;
    mmp_select(&P.pk, i, P.now);
    if (P.pk.cur == was)
        return;
    P.set = 0, P.sf_from = P.sf_to = 0, P.st_from = P.st_to = 0, P.end = 0, P.drag = 0;
    sets_read();
}
static int sets_shown(void) { return (int)((SET_Y1 - SET_Y0) / ROW_H); }
static void set_focus(int k)
{
    k = k < 0 ? 0 : k >= P.nsets ? P.nsets - 1 : k;
    if (k == P.set && P.col == COL_SETS)
        return;
    if (k != P.set)
        P.end = 0;
    P.sf_from = now_of(P.sf_from, P.sf_to, P.t_sf), P.sf_to = (float)k, P.t_sf = P.now;
    P.set = k;
    /* the list shows the focused row (START stands apart under it) */
    const int shown = sets_shown(), rows = P.nsets - 1;
    float top = P.st_to;
    const int kk = k >= rows ? rows - 1 : k;
    if (kk < top)
        top = (float)kk;
    if (kk > top + shown - 1)
        top = (float)(kk - shown + 1);
    if (top != P.st_to)
        P.st_from = now_of(P.st_from, P.st_to, P.t_st), P.st_to = top, P.t_st = P.now;
}

/* the machine a step on, past the machines the player does not own (with the progression followed), as RACE's row */
static void machine_step(int step)
{
    garage_build gb;
    int k = 0;
    do
        garage_rows_step(GARAGE_MACHINE, step), garage_get(&gb);
    while (progress_build_locked(&gb) && ++k < 41);
}

/* the Course row's course picker (menu_coursepick.h): the mode's courses (else the demo's list) as cards over the page,
 * the race going on under it; A on a card sets the row and closes it */
static int course_picked(void *user, uint32_t course)
{
    (void)user;
    for (int i = 0; i < courses_n(); i++)
        if (course_at(i) == course)
            P.course_i = i;
    fprintf(stderr, "menu: Practice: course %u chosen in the course picker\n", course);
    return 1;
}
static void course_pick(void)
{
    uint32_t l[CPK_COURSES_MAX];
    const int n = courses_n() < CPK_COURSES_MAX ? courses_n() : CPK_COURSES_MAX;
    for (int i = 0; i < n; i++)
        l[i] = course_at(i);
    const cpk_spec sp = {.courses = l, .n = n, .chosen = course_at(P.course_i), .backdrop = CPK_LIVE, .title = "COURSE",
                         .confirm_word = "Choose", .back_word = "Back", .confirm = course_picked, .who = "Practice"};
    mpk_open_with(P.now, &sp);
}

/* the Machine row's machine picker (menu_mpick.h): the machines as a sheet over the page; A on one takes it */
static void machine_pick(void)
{
    garage_build gb;
    garage_get(&gb);
    mpick_sheet_open(&s_pick, "MACHINE", &gb, NULL, HT_END, P.now);
}
/* ---- the presets (menu_presets.h): the page's body (the program's: the mode, its values, the CPUs, the course), its
 * Default (the race with no mode on this course), a preset's state, a load ---- */
static int mode_bad(void);
static int ps_body(void *u, char *out, int bytes)
{
    (void)u;
    const int m = mode_now();
    return menu_practice_preset && m >= 0 ? menu_practice_preset(m, course_at(P.course_i), out, bytes) : 0;
}
static int ps_default(void *u, char *out, int bytes)
{
    (void)u;
    return menu_practice_preset_default ? menu_practice_preset_default(course_at(P.course_i), out, bytes) : 0;
}
static const char *ps_default_mode(void *u) { (void)u; return "Race"; }
/* one of YOURS by its file (Changed: another hash), else a mode of the program's list by its name; else Missing */
static int ps_state(void *u, const menu_preset *p)
{
    (void)u;
    if (p->mode_file[0])
        return mps_file_state(p->mode_file, p->mode_hash, NULL, 0);
    const int n = menu_modes_count && menu_modes_row ? menu_modes_count() : 0;
    for (int i = 0; i < n; i++) {
        menu_mode_row r;
        memset(&r, 0, sizeof r);
        if (menu_modes_row(i, &r) && r.group != MENU_MODE_YOURS && r.name && !strcmp(r.name, p->mode))
            return MPS_OK;
    }
    return menu_practice_preset_gone && menu_practice_preset_gone(p->mode) ? MPS_OK : MPS_MISSING;
}
static void mode_set(int i);
/* a body laid on the page by the program (the mode found, its values set), then the list's cursor on its mode and the
 * course it names */
static void ps_load(void *u, const char *body, const menu_preset *p)
{
    (void)u;
    int mode = -1;
    uint32_t course = course_at(P.course_i);
    if (!menu_practice_preset_apply || !menu_practice_preset_apply(body, &mode, &course)) {
        fprintf(stderr, "menu: Practice: preset \"%s\" not laid: its mode is not here\n", p ? p->name : "Default");
        return;
    }
    for (int i = 0; i < P.pk.n; i++)
        if (P.pk.at[i] == mode) {
            mode_set(i);
            break;
        }
    sets_read();   /* (the values as the program holds them now, the mode's courses) */
    for (int i = 0; i < courses_n(); i++)
        if (course_at(i) == course)
            P.course_i = i;
    looks_read();
    s_rows_rev++;
    P.col = COL_MODES;
    const menu_mode_row *m = row_now();
    fprintf(stderr, "menu: Practice: preset \"%s\" laid: %s on course %u\n", p ? p->name : "Default", m ? m->name : "-",
            course_at(P.course_i));
}
static const mps_page s_pspage = {MENU_PRESETS_PRACTICE, NULL, ps_body, ps_default, ps_default_mode, ps_state, ps_load};
/* the presets' list worked out again when what the body says may have changed (never every frame: mps_store_frame) */
static void ps_frame(void)
{
    if (s_ps != &s_store.src)
        return;
    uint32_t h = 2166136261u;
    const uint32_t k[4] = {(uint32_t)mode_now(), course_at(P.course_i), s_rows_rev, s_modes_gen};
    for (int i = 0; i < 4; i++)
        h = (h ^ k[i]) * 16777619u;
    mps_store_frame(&s_store, h);
}
static void sheet_open(void)
{
    ps_frame();
    mps_open(&s_sheet, s_ps, P.now);
}

/* the rows whose A opens a picker (their arrows still step): 1 when `kind` is one, and pick opens it */
static int row_picks(int kind) { return kind == SET_COURSE || kind == SET_MACHINE; }
static void row_pick(int kind)
{
    if (kind == SET_COURSE)
        course_pick();
    else if (kind == SET_MACHINE)
        machine_pick();
}

/* the rows as the setting rows' source (menu_setrow.h) */
static int src_look(void *u, int k, msr_look *out)
{
    (void)u;
    if (k < 0 || k >= P.nsets)
        return 0;
    look_read(k);
    *out = P.look[k];
    return 1;
}
static void src_step(void *u, int k, int end, int step)
{
    (void)u;
    s_rows_rev++;
    switch (P.set_kind[k]) {
    case SET_PARAM: mmp_step(&P.pk, k, end, step); break;
    case SET_COURSE: P.course_i += step ? step : 1; P.course_i = ((P.course_i % courses_n()) + courses_n()) % courses_n(); break;
    case SET_MACHINE: machine_step(step ? step : 1); break;
    default: break;
    }
}
static void src_amount(void *u, int k, int end, float amount)
{
    (void)u;
    s_rows_rev++;
    if (P.set_kind[k] == SET_PARAM)
        mmp_amount(&P.pk, k, end, amount);
}
static const msr_source s_src = {NULL, src_look, src_step, src_amount};
static void row_do(int k, const msr_act *a)
{
    if (k < 0 || k >= P.nsets || P.set_kind[k] == SET_START)
        return;
    msr_do(&s_src, k, a);
    if (P.set_kind[k] == SET_PARAM && (P.ncourses || (menu_modes_courses && menu_modes_courses(mode_now(), P.course_list, 128))))
        sets_read();   /* (a parameter may name the courses) */
    else
        looks_read();  /* (every row again: one value may change another's) */
}

static int mode_bad(void) { const menu_mode_row *m = row_now(); return m && m->bad; }
static void start_ask(void)
{
    const menu_mode_row *m = row_now();
    if (m && m->bad && !P.asked) {   /* (it cannot start: the page says why, under the file's error) */
        P.bad_at = P.now;
        fprintf(stderr, "menu: Practice: START refused: %s does not compile\n", m->name);
    }
    if (P.asked || !m || m->bad)
        return;
    P.asked = 1;
    static char body[MENU_PRESET_BODY_MAX];   /* (the settings raced, as a preset would hold them: the log's proof) */
    if (!menu_practice_preset || menu_practice_preset(mode_now(), course_at(P.course_i), body, sizeof body - 1) <= 0)
        body[0] = 0;
    fprintf(stderr, "menu: Practice: START: %s on course %u%s%s\n", m->name, course_at(P.course_i), body[0] ? ": " : "", body);
}

void prk_enter(double now)
{
    picker_ready();
    P.now = now;
    P.col = COL_MODES, P.asked = 0, P.click = 0, P.drag = 0, P.end = 0;
    mps_close(&s_sheet);
    if (s_ps == &s_store.src)
        mps_store_open(&s_store);   /* (the Presets folder read again) */
    mmp_enter(&P.pk, now);
    P.set = 0, P.sf_from = P.sf_to = 0, P.st_from = P.st_to = 0, P.t_sf = P.t_st = now;
    sets_read();
}
/* the program's list changed (a scan done): read again, the cursor on the same file when it is still there */
void prk_modes_changed(void)
{
    picker_ready();
    if (mmp_changed(&P.pk))
        P.col = COL_MODES;
    sets_read();
    s_rows_rev++;
    s_modes_gen++;   /* (a preset's state: its file there, changed or gone) */
}
int prk_asked(void) { return P.asked == 1; }
int prk_taken(void) { return P.asked == 2; }   /* (render1-vk135) START taken: its race runs */
int menu_practice_take(int *mode, uint32_t *course)
{
    if (P.asked != 1 || mode_now() < 0)
        return 0;
    P.asked = 2;
    *mode = mode_now(), *course = course_at(P.course_i);
    return 1;
}
/* (menu.h) the race START would ask for now (next_course: the choices after a race, NEXT COURSE's): the mode, the
 * course, and a count that moves on with every change of a row's value; 0 while START is asked, a bar is dragged or the
 * mode cannot start */
int prk_peek(int next_course, int *mode, uint32_t *course, uint32_t *rows)
{
    const menu_mode_row *m = row_now();
    if (P.asked || P.drag || !m || m->bad || mode_now() < 0)
        return 0;
    *mode = mode_now(), *course = course_at(P.course_i + (next_course ? 1 : 0)), *rows = s_rows_rev;
    return 1;
}
/* the race over: the page's START may be asked again (RETRY, NEXT COURSE from the choices after it) */
void prk_race_back(void) { P.asked = 0; }
void prk_ask_again(int next_course)
{
    if (next_course)
        P.course_i = (P.course_i + 1) % courses_n();
    P.asked = 1;
}
uint32_t prk_course(void) { return course_at(P.course_i); }
uint32_t prk_next_course(void) { return course_at(P.course_i + 1); }

/* A (or Right, or a click on the chosen mode) in the modes' list: the focus to the mode's rows; a mode whose file does
 * not compile has none, so the focus stays on it and its line says why */
static void modes_ok(void)
{
    if (mode_bad()) {
        P.bad_at = P.now;
        return;
    }
    P.col = COL_SETS;
    P.sf_from = P.sf_to = (float)P.set, P.t_sf = P.now;
    set_focus(P.set);
}

static void click(int it, uint32_t btn);
int prk_update(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    (void)held;
    P.now = now;
    if (P.asked)
        return GUI_STAY;              /* (the race is being started: the page stands as it is) */
    ps_frame();
    if (s_sheet.open) {        /* the PRESETS sheet takes the buttons while it is open (a load closes it) */
        P.click = 0;
        if (mps_update(&s_sheet, s_ps, now, pr, held, repeat) == MPS_LOADED)
            s_rows_rev++;
        return GUI_STAY;
    }
    if (s_pick.open) {         /* the machine picker takes the buttons while it is open */
        P.click = 0;
        const int r = mpick_sheet_update(&s_pick, now, pr);
        if (r == MPICK_SHEET_PICKED && mpick_focus(&s_pick.p, NULL))
            mpick_use(mpick_focus(&s_pick.p, NULL), NULL);
        if (r == MPICK_SHEET_PICKED || r == MPICK_SHEET_CLOSED)
            s_pick.open = 0;
        return GUI_STAY;
    }
    if (P.click) {
        const int it = P.click;
        const uint32_t b = P.click_btn;
        P.click = 0;
        if (it == -1)
            return GUI_LEAVE;
        click(it, b);
        return GUI_STAY;
    }
    if (P.col == COL_SETS && P.set < P.nsets)
        look_read(P.set);             /* (the values as the program holds them) */
    if (pr & MENU_BTN_START) {
        start_ask();
        return GUI_STAY;
    }
    if ((pr & MENU_BTN_Y) && s_ps) {   /* Y: the PRESETS sheet, from anywhere on the page */
        sheet_open();
        return GUI_STAY;
    }
    if (P.col == COL_MODES) {
        if (pr & MENU_BTN_BACK)
            return GUI_LEAVE;
        if ((pr | repeat) & MENU_BTN_UP)   /* (held: the list goes on, as every list's) */
            mode_set(P.pk.cur - 1);
        else if ((pr | repeat) & MENU_BTN_DOWN)
            mode_set(P.pk.cur + 1);
        else if ((pr & (MENU_BTN_OK | MENU_BTN_RIGHT)) && P.pk.n)
            modes_ok();
        return GUI_STAY;
    }
    if (pr & MENU_BTN_BACK) {
        P.col = COL_MODES;
        return GUI_STAY;
    }
    const int kind = P.set_kind[P.set];
    msr_act act;
    if ((pr | repeat) & MENU_BTN_UP)
        set_focus(P.set - 1);
    else if ((pr | repeat) & MENU_BTN_DOWN)
        set_focus(P.set + 1);
    else if (kind == SET_START) {
        if (pr & MENU_BTN_LEFT)
            P.col = COL_MODES;
        else if (pr & MENU_BTN_OK)
            start_ask();
    } else if (row_picks(kind) && (pr & MENU_BTN_OK))
        row_pick(kind);               /* A on the Course or Machine row: its picker (Left/Right still step) */
    else if (msr_keys(&P.look[P.set], &P.end, pr, repeat, &act))   /* a setting row's buttons (menu_setrow.h) */
        row_do(P.set, &act);
    return GUI_STAY;
}

static void click(int it, uint32_t btn)
{
    if (btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) {   /* the wheel (up: RIGHT): over the modes, the mode before or after;
                                                    * over the rows, the row before or after */
        const int up = (btn & MENU_BTN_RIGHT) != 0;
        if (mmp_hit(&P.pk, it) >= 0 && P.col == COL_MODES)
            mode_set(P.pk.cur + (up ? -1 : 1));
        else if (it >= HT_ROW && it < HT_ROW + SETS_MAX * MSR_HITS && P.col == COL_SETS)
            set_focus(P.set + (up ? -1 : 1));
        return;
    }
    if (it == MPS_HIT_ROW && s_ps) {   /* the PRESET row: its sheet */
        sheet_open();
        return;
    }
    const int m = mmp_hit(&P.pk, it);
    if (m >= 0) {
        const int again = m == P.pk.cur && P.col == COL_MODES;
        mode_set(m);
        P.col = COL_MODES;
        if (again)   /* a click on the chosen mode is A */
            modes_ok();
    } else if (it == HT_START) {
        start_ask();
    } else if (it >= HT_HINT && it < HT_HINT + 5) {
        const uint32_t b = P.hint_btn[it - HT_HINT];
        if (b & MENU_BTN_BACK) {
            if (P.col == COL_SETS)
                P.col = COL_MODES;
            else
                P.click = -1;
        } else if (b & MENU_BTN_START)
            start_ask();
        else if (b & MENU_BTN_Y)
            sheet_open();
        else if (b & MENU_BTN_OK) {
            msr_act act;
            if (P.col == COL_MODES)
                modes_ok();
            else if (P.set_kind[P.set] == SET_START)
                start_ask();
            else if (row_picks(P.set_kind[P.set]))
                row_pick(P.set_kind[P.set]);
            else if (msr_keys(&P.look[P.set], &P.end, MENU_BTN_OK, 0, &act))
                row_do(P.set, &act);
        } else if ((b & MENU_BTN_RIGHT) && P.col == COL_SETS && P.set < P.nsets) {
            msr_act act;   /* Change: the row's next value, as Right */
            if (msr_keys(&P.look[P.set], &P.end, MENU_BTN_RIGHT, 0, &act))
                row_do(P.set, &act);
        }
    } else if (it >= HT_ROW && it < HT_ROW + SETS_MAX * MSR_HITS) {
        const int k = (it - HT_ROW) / MSR_HITS, part = (it - HT_ROW) % MSR_HITS;
        if (k >= P.nsets)
            return;
        const int was = P.col == COL_SETS && P.set == k;
        P.col = COL_SETS, set_focus(k);
        if (row_picks(P.set_kind[k]) && part == MSR_HIT_ROW) {
            row_pick(P.set_kind[k]);  /* (the Course and Machine rows: their pickers; their arrows still step) */
            return;
        }
        msr_act act;
        int drag = 0;
        if (msr_click(&P.look[k], part, was, &P.end, &drag, &act))
            row_do(k, &act);
        if (drag)
            P.drag = k + 1;           /* the bar follows the pointer while held (prk_pointer) */
    }
}
int prk_leave_asked(void)
{
    if (P.click != -1)
        return 0;
    P.click = 0;
    return 1;
}
int prk_pointer_at(float x, float y, int *look)
{
    *look = 0;
    if (P.drag)
        return *look = MENU_LOOK_SLIDING, HT_ROW + (P.drag - 1) * MSR_HITS + MSR_HIT_RAIL;
    const int id = menu_gx_hit(x, y, NULL, NULL);
    if (s_pick.open) {
        *look = id >= HT_END && id < HT_END + MPICK_SHEET_HITS;
        return *look ? id : -1;
    }
    if (s_sheet.open) {        /* (the sheet's alone while it shows) */
        *look = mps_owns(id) && id != MPS_HIT_PANEL;
        return mps_owns(id) ? id : -1;
    }
    if (id == MPS_HIT_ROW && s_ps)
        return *look = 1, id;
    if (id < HT_MODE || id >= HT_END)
        return -1;
    const int part = (id - HT_ROW) % MSR_HITS;
    *look = id >= HT_ROW && id < HT_START && (part == MSR_HIT_RAIL || part == MSR_HIT_LO || part == MSR_HIT_HI) ? MENU_LOOK_SLIDE : 1;
    return id;
}
int prk_hover(int it, int apply)
{
    if (s_pick.open)
        return mpick_sheet_hover(&s_pick, it, apply, P.now);
    if (s_sheet.open)
        return mps_hover(&s_sheet, it, apply);
    if (it == MPS_HIT_ROW)     /* the PRESET row: the pointer's look, a click opens its sheet (the focus stays) */
        return s_ps != NULL;
    const int m = mmp_hit(&P.pk, it);
    if (m >= 0) {
        if (apply && P.col != COL_SETS)
            P.col = COL_MODES, mode_set(m);
        return P.col != COL_SETS;
    }
    const int k = it >= HT_ROW && it < HT_ROW + SETS_MAX * MSR_HITS ? (it - HT_ROW) / MSR_HITS
                : it == HT_START ? P.nsets - 1 : -1;
    if (k < 0 || k >= P.nsets)
        return 0;
    if (apply && !P.drag)
        P.col = COL_SETS, set_focus(k);
    return 1;
}
void prk_click(int item, uint32_t button)
{
    if (s_pick.open) {
        mpick_sheet_click(&s_pick, item, button, P.now);
        return;
    }
    if (s_sheet.open) {
        mps_click(&s_sheet, item, button);
        return;
    }
    if ((item >= HT_MODE && item < HT_END) || item == MPS_HIT_ROW)
        P.click = item, P.click_btn = button;
}
/* the pointer (a range's or a slider's bar dragged) */
void prk_pointer(float x, float y, int valid, int held)
{
    (void)y;
    P.px = x, P.pvalid = valid, P.pheld = held & 1;
    mps_pointer(&s_sheet, x, y, valid, held);
    if (!P.drag)
        return;
    if (!P.pheld) {
        P.drag = 0;
        return;
    }
    const int k = P.drag - 1;
    msr_act act;
    if (valid && k < P.nsets && msr_drag(&P.look[k], &P.drawn[k], &P.end, x, &act))
        row_do(k, &act);
}
void prk_tune(void)
{
    menu_tune_float("practice.panel", s_panel, 2, 0, 0,
                    "Practice's settings panel: width at most (1080ths), the share of the picture's width it ends before");
}

/* ---- drawing ---- */
static float s_W;
static void hint(float *x, int right, unsigned action, const char *word, uint32_t btn, int slot, float a)
{
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);
    const float h = 52, kw = menu_button_glyph_width(action, cap), ww = m2_tw(MENU_UI, word, 30);
    const float total = kw + gap + ww, x0 = right ? *x - total : *x, y = 1030;
    m2_group(0, 1, a);
    menu_button_glyph(action, x0, y, cap, a);
    m2_tx(x0 + kw + gap, y, MENU_UI, word, 30, 0, TC(MENU_WHITE));
    P.hint_btn[slot] = btn;
    if (btn)   /* (a hint with no action takes no click) */
        m2_hit(HT_HINT + slot, x0 - 6, y - h / 2 - 6, x0 + total + 6, y + h / 2 + 6);
    if (MT_ON) {
        mt_node_(menu_hint_key(action), MT_BUTTON, word, btn ? HT_HINT + slot : 0, 0, NULL);
        m2_tree_rect(x0 - 6, y - h / 2 - 6, x0 + total + 6, y + h / 2 + 6);
    }
    *x = right ? x0 - 34 : x0 + total + 34;
}
static void draw_controls_now(float a);
static void draw_controls(float a)
{
    mt_push("hints", MT_LIST, NULL, 0, 0);
    draw_controls_now(a);
    mt_pop();
}
static void draw_controls_now(float a)
{
    float x = 56;
    for (int i = 0; i < 5; i++)
        P.hint_btn[i] = 0;
    const int on_row = P.col == COL_SETS && P.set < P.nsets && P.set_kind[P.set] != SET_START;
    const char *aw = P.col == COL_MODES ? "Choose" : !on_row ? "Start"
                   : row_picks(P.set_kind[P.set]) ? "Choose" : msr_ok_word(&P.look[P.set]);
    if (aw)
        hint(&x, 0, MENU_BTN_OK, aw, MENU_BTN_OK, 0, a);
    hint(&x, 0, MENU_BTN_BACK, "Back", MENU_BTN_BACK, 1, a);
    if (s_ps)
        hint(&x, 0, MENU_BTN_Y, "Presets", MENU_BTN_Y, 4, a);
    float xr = s_W - 52;
    hint(&xr, 1, MENU_BTN_START, "Start", MENU_BTN_START, 2, a);
    if (on_row && msr_changes(&P.look[P.set]))
        hint(&xr, 1, MENU_BTN_LEFT | MENU_BTN_RIGHT, "Change", MENU_BTN_RIGHT, 3, a);   /* (a click: the next value) */
}

void prk_draw(double now, float appear, int word_at_rest, float aspect, uint32_t picture_width)
{
    P.now = now;
    P.appear = appear;
    if (appear <= 0.002f)
        return;
    picker_ready();
    ps_frame();
    s_W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);   /* (the sheet's name field and keyboard: menu_ui.h) */
    {   /* the right panel's edge: its width, clear of the machine (a share of the picture's width), 560 at least */
        float r = RX0 + s_panel[0];
        if (r > s_panel[1] * s_W)
            r = s_panel[1] * s_W;
        s_rx1 = r < RX0 + 560 ? RX0 + 560 : r;
    }
    if (s_pick.open) {         /* the MACHINE row's picker in the page's place, the race behind it darkened */
        mpick_sheet_draw(&s_pick, now, clamp01(appear * 1.5f), 0.72f);   /* (practice/machines: the sheet's own push) */
        return;
    }
    m2_group(0, 1, word_at_rest && appear >= 0.999f ? 1 : 0);
    m2_tx(GUI_ANCHOR_X, GUI_ANCHOR_Y, MENU_DISPLAY, "PRACTICE", GUI_ANCHOR_SIZE, 0, TC(MENU_WHITE));
    if (word_at_rest && appear >= 0.999f)
        mt_node("heading", MT_TEXT, "PRACTICE", 0, 0, NULL);
    /* the course picker over the page (the Course row's): the panels fold toward the left as it opens, and are not drawn
     * while it covers them */
    const float panels = appear * (1 - mpk_amount(now));
    if (panels <= 0.002f) {
        m2_group(0, 1, 1);
        return;
    }
    const float a = clamp01(panels * 1.5f), f = opt_reduced() ? 1 : ease(panels);
    /* ---- the modes (the mode picker) ---- */
    m2_group(LX0, f, a);
    m2_rrect(LX0, PY0, LX1, PY1, 14, WELL);
    /* the PRESET row at its head (menu_presets.h), the modes under it */
    const float head = mps_head_draw(s_ps, LX0 + 20, LIST_Y0, LX1 - 20, f, a, s_sheet.open ? 2 : 0);
    mmp_draw_list(&P.pk, LX0 + 20, LIST_Y0 + head, LX1 - 20, LIST_Y1, f, a, P.col == COL_MODES, now);
    /* ---- the PRESETS sheet in the right panel's place (menu_presets.h) ---- */
    if (s_sheet.open) {
        mps_draw(&s_sheet, s_ps, RX0, PY0, RX1, PY1, f, a);
        mps_draw_controls(&s_sheet, s_ps, a);
        m2_group(0, 1, 1);
        return;
    }
    /* ---- the chosen mode ---- */
    m2_group(RX0, f, a);
    m2_rrect(RX0, PY0, RX1, PY1, 14, WELL);
    const menu_mode_row *m = row_now();
    /* the driver's tree: the chosen mode's panel, its name; its rows by their own names, START, the stat pack */
    mt_push("settings", MT_PANEL, m ? m->name : NULL, 0, MT_IF(P.col == COL_SETS, MT_FOCUSED));
    if (m) {
        mmp_draw_head(&P.pk, RX0 + 36, PY0, RX1 - 36, a);
        m2_group(RX0, f, a);
        m2_line(RX0 + 24, SET_Y0 - 14, RX1 - 24, SET_Y0 - 14, 2, 0x2A2E2AFFu);
        if (!m->bad) {
            const float stop = now_of(P.st_from, P.st_to, P.t_st), sf = now_of(P.sf_from, P.sf_to, P.t_sf);
            const int rows = P.nsets - 1, shown = sets_shown();
            /* the focused setting's slab and tick */
            if (P.col == COL_SETS && P.set < rows) {
                const float sy = SET_Y0 + ROW_H * (sf - stop), y0 = sy + 4, y1 = sy + ROW_H - 4;
                if (y1 > SET_Y0 && y0 < SET_Y1) {
                    m2_group(RX0, f, a);
                    m2_rrect(RX0 + 16, y0 < SET_Y0 ? SET_Y0 : y0, RX1 - 16, y1 > SET_Y1 ? SET_Y1 : y1, 6, RAISED);
                    m2_plate(RX0 + 16, (y0 + y1) / 2, 10, 34, TC(MENU_ACCENT));
                }
            }
            /* the values in one column, the widest label's (menu_setrow.h msr_column): a long label moves every row's
             * values, never its own alone */
            float col = RX0 + 300;
            for (int k = 0; k < rows; k++)
                if (P.look[k].kind != MSR_SWITCH)
                    col = fmaxf(col, msr_column(RX0 + 36, RX0 + 300, RX1 - 28, P.label[k]));
            if (MT_ON) {   /* (the rows in view: the first drawn and all of them) */
                int first = 0;
                while (first < rows && (float)first - stop < -0.5f)
                    first++;
                mt_list(rows, first);
            }
            for (int k = 0; k < rows; k++) {
                const float r = (float)k - stop;
                if (r < -0.5f || r > shown - 0.5f)
                    continue;
                const float edge = r < 0 ? 1 + 2 * r : r > shown - 1 ? 1 - 2 * (r - (shown - 1)) : 1;
                const msr_place place = {RX0 + 16, RX1 - 16, SET_Y0 + ROW_H * (r + 0.5f), RX0 + 36, col, RX1 - 28,
                                         MT_ON ? (P.key[k][0] ? mt_kid("", P.key[k]) : mt_k("row%d", k)) : NULL};
                msr_draw(&place, P.label[k], &P.look[k], P.col == COL_SETS && k == P.set, P.end, HT_ROW + k * MSR_HITS,
                         a * clamp01(edge), &P.drawn[k]);
            }
            if (rows > shown) {
                const float h = SET_Y1 - SET_Y0, tl = h * shown / (float)rows, ty = SET_Y0 + (h - tl) * stop / (float)(rows - shown);
                m2_group(RX0, f, a);
                m2_rrect(RX1 - 12, SET_Y0, RX1 - 6, SET_Y1, 3, RAISED);
                m2_rrect(RX1 - 12, ty, RX1 - 6, ty + tl, 3, TC(MENU_DIM));
            }
            /* START: the one primary, a green leaning plate (the focus on it: a white plate under it) */
            const float sw = m2_tw(MENU_DISPLAY, "START", 40) + 96, sy = PY1 - 24 - START_H / 2, sx = RX1 - 36 - sw;
            const int on = P.col == COL_SETS && P.set_kind[P.set] == SET_START;
            m2_group(RX0, f, a);
            if (on)
                m2_plate(sx - 6, sy, sw + 12, START_H - 8 + 12, TC(MENU_WHITE));
            m2_plate(sx, sy, sw, START_H - 8, P.asked ? with_a(TC(MENU_ACCENT), 0.6f) : TC(MENU_ACCENT));
            m2_tx(sx + sw / 2, sy, MENU_DISPLAY, "START", 40, 2, TC(MENU_BLACK));
            m2_hit(HT_START, sx - 10, sy - START_H / 2, sx + sw + 10, sy + START_H / 2);
            mt_node("start", MT_BUTTON, "START", HT_START, MT_IF(on, MT_FOCUSED) | MT_IF(P.asked, MT_BUSY), NULL);
            /* the stat pack the race runs on, a plain value on START's line: the mode's own, else the main page's Stats */
            const char *pack = m->pack ? m->pack : menu_stats_value ? menu_stats_value() : 0;
            if (pack && pack[0]) {
                m2_tx(RX0 + 36, sy, MENU_UI, "Stats", MSR_LABEL, 0, TC(MENU_WHITE));
                /* fitted between its column and START: smaller down to 22, then cut with dots */
                char v[96];
                snprintf(v, sizeof v, "%s", pack);
                const float room = sx - 24 - (RX0 + 300), w = m2_tw(MENU_UI, v, 32);
                const float size = w > room ? fmaxf(22, 32 * room / w) : 32;
                while (strlen(v) > 4 && m2_tw(MENU_UI, v, size) > room)
                    strcpy(v + strlen(v) - 4, "...");
                m2_tx(RX0 + 300, sy, MENU_UI, v, size, 0, TC(MENU_WHITE));
                if (MT_ON) {
                    mt_node_("stats", MT_TEXT, "Stats", 0, 0, v);
                    m2_tree_rect(RX0 + 36, sy - 20, RX0 + 300 + m2_tw(MENU_UI, v, size), sy + 20);
                }
            }
        } else {
            /* a file that does not compile: START dimmed, and why on its line (lit a moment after START or A) */
            const float sw = m2_tw(MENU_DISPLAY, "START", 40) + 96, sy = PY1 - 24 - START_H / 2, sx = RX1 - 36 - sw;
            m2_group(RX0, f, a);
            m2_plate(sx, sy, sw, START_H - 8, RAISED);
            m2_tx(sx + sw / 2, sy, MENU_DISPLAY, "START", 40, 2, TC(MENU_DIM));
            const int lit = now - P.bad_at < 1.0;
            m2_tx(RX0 + 36, sy, MENU_UI, "Its file has an error: it cannot start", 30, 0, lit ? TC(MENU_WHITE) : TC(MENU_DIM));
            mt_node("start", MT_BUTTON, "START", 0, MT_DISABLED, NULL);
            mt_node("error", MT_TEXT, "Its file has an error: it cannot start", 0, 0, NULL);
        }
    }
    mt_pop();
    draw_controls(a);
    m2_group(0, 1, 1);
}
