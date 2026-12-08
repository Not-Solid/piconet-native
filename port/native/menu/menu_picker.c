/* menu_picker.c: the course picker's piece over a page (menu_picker.h mpk_open_with; README.md "The course picker"), and
 * with music in it Course & Music (README.md "The demo picker", "Course & Music").
 *
 * Without music (a caller's cpk_spec: Practice's Course row, RACE's): the piece with its title on the green plate where
 * the tabs stand, the caller's courses as cards (menu_coursepick.c) down to the piece's foot, A confirms the one looked
 * at as the caller says (it closes the piece when the caller says so), B closes it. Course & Music:
 *
 * Direction D (Theme.axaml): one floating piece (true black, 14 corners) over the race at the left, no veil: the race
 * and the camera go on. Three tabs, L and R between them (the Options page's tabs: the green plate glides to the tab):
 *   COURSE        the demo's courses as cards in leaning frames, a line a venue, Shuffle first: each card the course's
 *                 track in 3D from its own course file (menu_trackmap.c: read once on a thread of its own, the one
 *                 looked at turning slowly); the disc's venue picture for a course with no track to draw. A races the
 *                 one looked at (it stands on the green plate).
 *   MUSIC         the music the menu plays: a search field, Shuffle and Repeat, the playlists (each course's own, All
 *                 tracks, Favourites, the player's, a new one), then every track by its group (menu_music.c). A plays
 *                 the row, X marks a track a favourite (a playlist: X edits it), Z adds a track to a playlist. A track
 *                 looked at for half a second is heard alone (app_music_preview); looking away brings back what played.
 *   COURSE MUSIC  every course by its venue with the music it races to ("Game's own", a track, a playlist): A chooses
 *                 it from the same list, X gives the course its own back.
 * A playlist's page: its name (typed), Play, Delete (A twice), its tracks (X removes one, L and R move it).
 * Under every tab the Now playing strip: four green level bars that move with the music (its four bands, app_sound.c:
 * a 30 ms rise, a 300 ms fall), the track and where it comes from.
 *
 * Only the rows in view are drawn (mui_rows_visible over the rows' tops), so the list costs its screenful however many
 * tracks there are. Pad, keyboard and pointer: hover is focus (menu.h menu_hover), a click is A on the row, the wheel
 * scrolls; the search and a playlist's name type with the keyboard, or the on-screen keyboard from a pad.
 * It opens from its left edge (200 ms) and shuts the same way (150 ms); with reduced motion nothing moves.
 * The store and the engine are the program's (app_music.h); a menu built without it has the courses only.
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
#include "menu_setrow.h"
#include "menu_glyph.h"
#include "menu_titleart.h"
#include "menu_coursepick.h"
#include "menu_picker.h"
#include "menu_tree.h"
#include "menu_pres.h"
#include "menu_music.h"
#include "app_music.h"
#include "sim_demo.h"
#include "sim_image.h"

/* the pointer's items (0x7000.., clear of the others' ranges) */
enum { IT_PANEL = 0x7000, IT_TAB0 = 0x7001, IT_LR_L = 0x7008, IT_LR_R, IT_NEXT, IT_HINT0 = 0x7010, IT_ROW0 = 0x7100,
       IT_CELL0 = 0x7600, IT_OFF = 0x77FF };
#define HINTS 8
#define ROWS_MAX (IT_CELL0 - IT_ROW0)

#define T_OPEN 0.200f       /* Standard */
#define T_SHUT 0.150f
#define T_SLIDE 0.120f      /* Quick */
#define T_TAB 0.200f
#define PREVIEW_AFTER 0.5   /* a track looked at this long is heard */
#define TOAST_S 2.5

#define COURSE_TRACKS SIM_RODATA(0x437C)   /* fn_1_A1DCC's course-to-track bytes (lbl_1_rodata_437C, 46 courses) */

/* the piece (1080ths) */
#define PX0 56.0f
#define PX1 1200.0f
#define PY0 150.0f
#define PY1 990.0f
#define TAB_Y 200.0f
#define BODY_Y0 248.0f
#define BODY_Y1 s_body_y1      /* 852 over the Now playing strip; the piece's foot without music */
static float s_body_y1 = 852.0f;
#define ROW_X0 (PX0 + 24.0f)
#define ROW_X1 (PX1 - 40.0f)
#define ROW_H 58.0f
#define HEAD_H 62.0f
#define WELL 0x171917FFu
#define RAISED 0x232623FFu
#define HOVER 0x2E322EFFu
#define TRACK 0x3A3F3AFFu

enum { TAB_COURSE, TAB_MUSIC, TAB_CM, TABS };
static const char *const s_tab_word[TABS] = {"COURSE", "MUSIC", "COURSE MUSIC"};
enum { V_LIST, V_EDIT, V_ADD, V_ASSIGN };
enum { R_HEAD, R_SEARCH, R_SHUFFLE, R_REPEAT, R_CHOICE, R_NEW, R_COURSE, R_RENAME, R_PLAY, R_DELETE, R_ETRACK, R_NOTE };
static void setting_keys(int i, uint32_t pr);   /* (Shuffle, Repeat: below, with their drawing) */
typedef struct prow {
    int kind;
    int a;                        /* a course (R_COURSE), a playlist's index (R_ETRACK), a catalogue entry (-1 none) */
    char word[APP_MUSIC_ID];      /* a choice's word (app_music.h); a track's file */
    char label[48];
} prow;

static struct {
    int ready;
    uint32_t course;              /* the demo's: 0 Shuffle, else the game's course number */
    uint32_t chosen;              /* the course on the green plate (Course & Music: the demo's) */
    /* the caller's spec (menu_coursepick.h cpk_spec), copied at the opening */
    int music, backdrop, shuffle, nlist;
    uint32_t list[CPK_COURSES_MAX];
    char title[24], confirm_word[24], back_word[24], who[24];
    int (*confirm)(void *user, uint32_t course);
    void *user;
    int cm_tab;                   /* Course & Music's tab, kept between its openings */
    /* open */
    int open;
    int held;                 /* drawn since it was last gone: its cards may hold venue pictures (mpk_hidden) */
    double opened_at, closed_at, now, last;
    int tab, tab_from, view;
    double tab_t;
    /* the rows of a list view */
    int n;
    prow row[ROWS_MAX];
    float top[ROWS_MAX + 1];
    int focus;
    double focus_t;
    float fy_from, fy_to;         /* the focus slab's glide (content y) */
    double fy_t;
    mui_scroll sc;
    int free_scroll;              /* the wheel moved the list: the focus is not brought into view */
    int dirty;
    /* the COURSE tab's cards (menu_coursepick.c) */
    cpk_grid grid;
    /* the sub-views' subjects */
    int edit_id;                  /* the playlist on its page */
    char add_track[APP_MUSIC_ID]; /* the track being added */
    uint32_t assign_course;
    prow back_row;                /* the list's row to come back to, and its scroll */
    float back_scroll;
    int del_armed;
    /* typing */
    mui_field search, name;
    mui_field *typing;
    mui_osk osk;
    char filter[64];
    /* the preview */
    char pv[APP_MUSIC_ID];
    int no_pv;                    /* the row just taken: not previewed */
    /* a word in the strip for a moment */
    char toast[80];
    double toast_t;
    /* the pointer */
    int click;
    uint32_t click_btn;
    float px, py;
    int pvalid, pheld, pwas;
    uint32_t hint_btn[HINTS];
} P = {.click = -1};

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float ease(float x)  /* EaseOut, cubic-bezier(.2, .8, .2, 1) (MT.ease_d) */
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
static float since(double t0, float span) { return opt_reduced() ? 1.0f : ease((float)((P.now - t0) / span)); }
static uint32_t alpha(uint32_t c, float a)
{
    return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFF) * clamp01(a) + 0.5f);
}
static void caps(const char *s, char *o, size_t n)
{
    size_t i = 0;
    for (; s && s[i] && i + 1 < n; i++)
        o[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    o[i] = 0;
}
static int has_word(const char *s, const char *f)   /* f in s, ASCII letters' case aside */
{
    if (!f[0])
        return 1;
    for (; *s; s++) {
        size_t k = 0;
        for (; f[k] && s[k]; k++) {
            char a = s[k], b = f[k];
            a = (char)(a >= 'A' && a <= 'Z' ? a + 32 : a), b = (char)(b >= 'A' && b <= 'Z' ? b + 32 : b);
            if (a != b)
                break;
        }
        if (!f[k])
            return 1;
    }
    return 0;
}

/* ---- the program's music (app_music.h), weak: a menu built without the program has the courses only ---- */
__attribute__((weak)) const struct app_music_store *app_music_get(void);
__attribute__((weak)) void app_music_set_demo(const char *choice);
__attribute__((weak)) const char *app_music_demo(void);
__attribute__((weak)) void app_music_set_course(uint32_t course, const char *choice);
__attribute__((weak)) const char *app_music_course(uint32_t course);
__attribute__((weak)) int app_music_list_new(const char *name);
__attribute__((weak)) int app_music_list_rename(int id, const char *name);
__attribute__((weak)) int app_music_list_delete(int id);
__attribute__((weak)) int app_music_list_add(int id, const char *track);
__attribute__((weak)) int app_music_list_remove(int id, int index);
__attribute__((weak)) int app_music_list_move(int id, int from, int to);
__attribute__((weak)) const app_music_list *app_music_list_of(int id);
__attribute__((weak)) int app_music_fav(const char *track);
__attribute__((weak)) int app_music_set_fav(const char *track, int on);
__attribute__((weak)) void app_music_set_shuffle(int on);
__attribute__((weak)) void app_music_set_repeat_one(int on);
__attribute__((weak)) const char *app_music_now(void);
__attribute__((weak)) const char *app_music_source(void);
__attribute__((weak)) const char *app_music_stream(void);
__attribute__((weak)) void app_music_skip(int dir);
__attribute__((weak)) void app_music_preview(const char *track);
__attribute__((weak)) int app_music_track_index(const char *name);
__attribute__((weak)) int app_music_part2(const char *name);
__attribute__((weak)) const char *app_music_track_name(int track);
static int have_music(void) { return app_music_get != NULL; }
static const app_music_store *store(void) { return have_music() ? app_music_get() : NULL; }
static const char *demo_word(void) { return app_music_demo ? app_music_demo() : ""; }
static void preview(const char *t)
{
    if (app_music_preview)
        app_music_preview(t);
    snprintf(P.pv, sizeof P.pv, "%s", t ? t : "");
}
static void toast(const char *s)
{
    snprintf(P.toast, sizeof P.toast, "%s", s);
    P.toast_t = P.now;
}

/* ---- the courses ---- */
/* the demo's list (Quick Play's): Course & Music's courses */
static int demo_list(uint32_t *out, int max)
{
    const sim_demo_courses *l = sim_demo_courses_now();
    int n = 0;
    for (uint32_t i = 0; i < l->n && n < max; i++)
        out[n++] = l->at[i].stage;
    return n;
}
static int in_demo_list(uint32_t course)
{
    uint32_t l[CPK_COURSES_MAX];
    const int n = demo_list(l, CPK_COURSES_MAX);
    for (int i = 0; i < n; i++)
        if (l[i] == course)
            return 1;
    return 0;
}
static uint32_t racing(void) { return sim_img_race(SIM_IMG_RACE_COURSE); }

/* the BGM table's track a course plays as its own (fn_1_A1DCC's table), by its catalogue name ("" none) */
static const char *track_name(const char *file)
{
    const menu_music_track *t = menu_music_find(file);
    return t ? t->name : file;
}
static const char *course_own_name(uint32_t course)
{
    if (course > 45)
        return "";
    const int t = (int)sim_g8(COURSE_TRACKS + course);
    const menu_music_track *cat;
    const int n = menu_music_catalogue(&cat);
    char path[64];
    if (t >= (int)SIM_DEMO_MUSIC_TRACKS)
        return "";
    const char *base = strrchr(sim_demo_music_path((uint32_t)t, path, sizeof path), '/');
    base = base ? base + 1 : path;
    for (int k = 0; k < n; k++) {
        const size_t len = strlen(cat[k].file);
        if (!strncmp(base, cat[k].file, len) && !strcmp(base + len, ".adx"))
            return cat[k].name;
    }
    return "";
}
/* a choice's name: "" (own_word), "@all", "@fav", "@N", a track */
static const char *choice_name(const char *w, const char *own_word, char *out, size_t n)
{
    if (!w[0])
        snprintf(out, n, "%s", own_word);
    else if (!strcmp(w, "@all"))
        snprintf(out, n, "All tracks");
    else if (!strcmp(w, "@fav"))
        snprintf(out, n, "Favourites");
    else if (w[0] == '@') {
        const app_music_list *l = app_music_list_of ? app_music_list_of(atoi(w + 1)) : NULL;
        snprintf(out, n, "%s", l ? l->name : "Playlist");
    } else
        snprintf(out, n, "%s", track_name(w));
    return out;
}
static int track_there(const char *file) { return !app_music_track_index || app_music_track_index(file) >= 0; }

/* ---- the rows ---- */
static prow *add_row(int kind, const char *word, const char *label, int a)
{
    if (P.n >= ROWS_MAX)
        return &P.row[ROWS_MAX - 1];
    prow *r = &P.row[P.n++];
    r->kind = kind, r->a = a;
    snprintf(r->word, sizeof r->word, "%s", word ? word : "");
    snprintf(r->label, sizeof r->label, "%s", label ? label : "");
    return r;
}
static int focusable(int i) { return i >= 0 && i < P.n && P.row[i].kind != R_HEAD && P.row[i].kind != R_NOTE; }
/* the playlists and the tracks, filtered by the search: own_word names "" (the course's own); themes: only what a
 * course races to (COURSE MUSIC's chooser: one row a theme, its final-lap part following by itself) */
static void music_rows(const char *own_word, int with_lists_page, int themes)
{
    const app_music_store *st = store();
    const char *f = P.filter;
    const int start = P.n;
    add_row(R_SEARCH, "", "Search", -1);
    if (with_lists_page && !f[0]) {
        add_row(R_SHUFFLE, "", "Shuffle", -1);
        add_row(R_REPEAT, "", "Repeat", -1);
    }
    int head = P.n;
    add_row(R_HEAD, "", "PLAYLISTS", -1);
    if (has_word(own_word, f))
        add_row(R_CHOICE, "", own_word, -1);
    if (has_word("All tracks", f))
        add_row(R_CHOICE, "@all", "All tracks", -1);
    if (has_word("Favourites", f))
        add_row(R_CHOICE, "@fav", "Favourites", -1);
    for (int i = 0; st && i < APP_MUSIC_LISTS; i++)
        if (st->list[i].id && has_word(st->list[i].name, f)) {
            char w[16];
            snprintf(w, sizeof w, "@%d", st->list[i].id);
            add_row(R_CHOICE, w, st->list[i].name, -1);
        }
    if (with_lists_page && !f[0] && have_music())
        add_row(R_NEW, "", "New playlist", -1);
    if (P.n == head + 1)
        P.n = head;   /* (no playlist matches: no heading) */
    const menu_music_track *cat;
    const int n = menu_music_catalogue(&cat);
    for (int g = 0; g < MM_GROUPS; g++) {
        head = P.n;
        add_row(R_HEAD, "", menu_music_group_name(g), -1);
        for (int k = 0; k < n; k++)
            if (cat[k].group == g && has_word(cat[k].name, f) && track_there(cat[k].file) &&
                (!themes || menu_music_course_theme(cat[k].file)))
                add_row(R_CHOICE, cat[k].file, cat[k].name, k);
        if (P.n == head + 1)
            P.n = head;
    }
    if (P.n == start + 1 + (with_lists_page && !f[0] ? 2 : 0)) {
        char t[96];
        snprintf(t, sizeof t, "No music matches \xE2\x80\x9C%s\xE2\x80\x9D", f);
        add_row(R_NOTE, "", t, -1);
    }
}
/* COURSE MUSIC's rows: every course (menu_coursepick.c cpk_all_courses), a heading a venue */
static void course_rows(void)
{
    uint32_t cs[64];
    const int n = cpk_all_courses(cs, 64);
    int done[64] = {0};
    for (int i = 0; i < n; i++) {
        if (done[i])
            continue;
        char v[48], t[48];
        menu_course_words(cs[i], v, sizeof v, t, sizeof t);
        char vc[48];
        caps(v, vc, sizeof vc);
        add_row(R_HEAD, "", vc, -1);
        for (int k = i; k < n; k++) {
            char v2[48], t2[48];
            menu_course_words(cs[k], v2, sizeof v2, t2, sizeof t2);
            if (done[k] || strcmp(v, v2))
                continue;
            done[k] = 1;
            add_row(R_COURSE, "", t2[0] ? t2 : v2, (int)cs[k]);
        }
    }
}
static void edit_rows(void)
{
    const app_music_list *l = app_music_list_of ? app_music_list_of(P.edit_id) : NULL;
    if (!l)
        return;
    char t[64];
    caps(l->name, t, sizeof t);
    add_row(R_HEAD, "", t, -1);
    add_row(R_RENAME, "", "Name", -1);
    char w[16];
    snprintf(w, sizeof w, "@%d", P.edit_id);
    add_row(R_PLAY, w, "Play this playlist", -1);
    add_row(R_DELETE, "", "Delete this playlist", -1);
    snprintf(t, sizeof t, "TRACKS \xC2\xB7 %d", l->n);
    add_row(R_HEAD, "", t, -1);
    for (int i = 0; i < l->n; i++)
        add_row(R_ETRACK, l->track[i], track_name(l->track[i]), i);
    if (!l->n)
        add_row(R_NOTE, "", "No tracks yet. Z on a track in MUSIC adds it here.", -1);
}
static void add_rows(void)
{
    const app_music_store *st = store();
    char t[64], c[64];
    snprintf(t, sizeof t, "ADD %s TO", track_name(P.add_track));
    caps(t, c, sizeof c);
    add_row(R_HEAD, "", c, -1);
    for (int i = 0; st && i < APP_MUSIC_LISTS; i++)
        if (st->list[i].id) {
            char w[16];
            snprintf(w, sizeof w, "@%d", st->list[i].id);
            add_row(R_CHOICE, w, st->list[i].name, -1);
        }
    add_row(R_NEW, "", "New playlist", -1);
}
static void tops(void)
{
    float y = 0;
    for (int i = 0; i < P.n; i++)
        P.top[i] = y, y += P.row[i].kind == R_HEAD ? HEAD_H : ROW_H;
    P.top[P.n] = y;
}
static float view_h(void) { return BODY_Y1 - BODY_Y0; }
static int course_grid(void) { return P.tab == TAB_COURSE && P.view == V_LIST; }
static float content_h(void) { return course_grid() ? cpk_grid_content_h(&P.grid) : P.top[P.n]; }
static mui_scroll *scroll(void) { return course_grid() ? &P.grid.sc : &P.sc; }

/* the focus brought into view (its heading with it when it is the first under one) */
static void into_view(float y0, float y1)
{
    mui_scroll_set_content(&P.sc, content_h(), view_h());
    float t = P.sc.target;
    if (y0 - 12 < t)
        t = y0 - 12;
    if (y1 + 12 > t + view_h())
        t = y1 + 12 - view_h();
    const float mx = fmaxf(0, content_h() - view_h());
    P.sc.target = t < 0 ? 0 : t > mx ? mx : t;
    if (opt_reduced())
        P.sc.offset = P.sc.target;
    P.free_scroll = 0;
}
static void row_into_view(void)
{
    if (!focusable(P.focus))
        return;
    float y0 = P.top[P.focus];
    if (P.focus > 0 && P.row[P.focus - 1].kind == R_HEAD)
        y0 = P.top[P.focus - 1];
    into_view(y0, P.top[P.focus + 1]);
}
static void set_focus(int i, int glide)
{
    if (i == P.focus)
        return;
    const float was = P.n && P.focus >= 0 && P.focus < P.n ? P.top[P.focus] : 0;
    P.focus = i, P.focus_t = P.now, P.no_pv = 0, P.del_armed = 0;
    P.fy_from = glide ? was : P.top[i], P.fy_to = P.top[i], P.fy_t = P.now;
}
static void focus_step(int dir)
{
    for (int i = P.focus + dir; i >= 0 && i < P.n; i += dir)
        if (focusable(i)) {
            set_focus(i, 1);
            row_into_view();
            return;
        }
}
static int find_row(int kind, const char *word, int a)
{
    for (int i = 0; i < P.n; i++)
        if (P.row[i].kind == kind && (!word || !strcmp(P.row[i].word, word)) && (a < 0 || P.row[i].a == a))
            return i;
    return -1;
}
/* the rows built again (the view, the filter, the store changed): the focus kept on the same row where it still is */
static void rebuild(int keep)
{
    prow was = {.kind = -1};
    if (keep && P.focus >= 0 && P.focus < P.n)
        was = P.row[P.focus];
    const int at = P.focus;
    P.n = 0;
    if (course_grid())
        ;   /* (no rows: the cards are the grid's, built by focus_chosen) */
    else if (P.view == V_EDIT)
        edit_rows();
    else if (P.view == V_ADD)
        add_rows();
    else if (P.view == V_ASSIGN) {
        char v[48], t[48], h[96], hc[96];
        menu_course_words(P.assign_course, v, sizeof v, t, sizeof t);
        snprintf(h, sizeof h, "MUSIC FOR %s", t[0] ? t : v);
        caps(h, hc, sizeof hc);
        add_row(R_HEAD, "", hc, -1);
        music_rows("Game's own", 0, 1);
    } else if (P.tab == TAB_MUSIC)
        music_rows("Each course's own", 1, 0);
    else
        course_rows();
    tops();
    P.dirty = 0;
    int f = -1;
    if (was.kind >= 0)
        f = find_row(was.kind, was.kind == R_ETRACK ? NULL : was.word, was.kind == R_COURSE || was.kind == R_ETRACK ? was.a : -1);
    if (f < 0 && keep)
        f = at < P.n ? at : P.n - 1;
    if (f < 0)
        f = 0;
    while (f < P.n && !focusable(f))
        f++;
    if (f >= P.n)
        for (f = P.n - 1; f > 0 && !focusable(f); f--)
            ;
    P.focus = f < 0 ? 0 : f;
    P.fy_from = P.fy_to = P.n ? P.top[P.focus] : 0;
    mui_scroll_set_content(&P.sc, content_h(), view_h());
}
/* a view's first focus: the row of what is chosen */
static void focus_chosen(void)
{
    int f = -1;
    if (course_grid()) {   /* the cards built again (the caller's courses), the chosen one in view and focused */
        cpk_grid_set(&P.grid, P.list, P.nlist, P.shuffle, P.chosen, view_h(), P.now);
        return;
    }
    if (P.view == V_LIST && P.tab == TAB_MUSIC)
        f = find_row(R_CHOICE, demo_word(), -1);
    else if (P.view == V_ASSIGN)
        f = find_row(R_CHOICE, app_music_course ? app_music_course(P.assign_course) : "", -1);
    if (f < 0)
        for (f = 0; f < P.n && (!focusable(f) || P.row[f].kind == R_SEARCH); f++)
            ;
    if (f >= P.n)
        f = 0;
    P.focus = -1;
    set_focus(f, 0);
    row_into_view();
    P.sc.offset = P.sc.target;
}
static void view_set(int v)
{
    P.view = v;
    mui_scroll_init(&P.sc, ROW_H, 0);
    rebuild(0);
    focus_chosen();
}
static void tab_set(int t)
{
    t = (t % TABS + TABS) % TABS;
    if (!P.music || (t == P.tab && P.view == V_LIST))
        return;   /* (the courses alone: no tabs) */
    P.tab_from = P.tab, P.tab = P.cm_tab = t, P.tab_t = P.now;
    view_set(V_LIST);
    fprintf(stderr, "menu: the demo picker: tab %s\n", s_tab_word[t]);
}

void mpk_init(uint32_t course, const char *music)
{
    P.course = course;
    if (P.course && !in_demo_list(P.course))
        P.course = 0;
    P.ready = 1;
    P.closed_at = -1e9;   /* (never shown yet: no closing to draw at the menu's start) */
    P.tab = P.cm_tab = TAB_COURSE;
    cpk_grid_init(&P.grid, IT_CELL0, PX1 - PX0);
    mui_field_init(&P.search, MUI_FIELD_PLAIN, 40, "Search music");
    mui_field_init(&P.name, MUI_FIELD_PLAIN, 32, "Playlist name");
    const menu_music_track *cat;
    fprintf(stderr, "menu: the demo picker: %d tracks in the catalogue; course %u%s, music %s\n", menu_music_catalogue(&cat),
            P.course, P.course ? "" : " (Shuffle)", music && music[0] ? music : "each course's own");
}

/* the level bars' meter (app_sound.c app_sound_music_levels: the music's four bands, host-side): a quick rise and a
 * slower fall, as a real meter's, stepped once an update by the time gone */
__attribute__((weak)) void app_sound_music_levels(float out[4]);
enum { METER_RISE_MS = 30, METER_FALL_MS = 300 };
static struct { float v[4]; double at; int on; } s_meter;
static void meter_step(double now)
{
    if (!app_sound_music_levels || (s_meter.on && now == s_meter.at))   /* (one read a frame: a read empties the levels) */
        return;
    float in[4];
    app_sound_music_levels(in);
    const double dt = s_meter.on && now > s_meter.at ? now - s_meter.at : 0;   /* (a clock behind: no time gone) */
    s_meter.at = now, s_meter.on = 1;
    for (int k = 0; k < 4; k++) {
        const double tau = (in[k] > s_meter.v[k] ? METER_RISE_MS : METER_FALL_MS) / 1000.0;
        s_meter.v[k] += (in[k] - s_meter.v[k]) * (float)(1.0 - exp(-(dt > 0.1 ? 0.1 : dt) / tau));
        if (!isfinite(s_meter.v[k]))   /* (never kept: a value gone off stood the bars at nothing for the session) */
            s_meter.v[k] = in[k];
    }
}

void mpk_open_with(double now, const cpk_spec *sp)
{
    if (!P.ready || !sp)
        return;
    P.music = sp->music, P.backdrop = sp->backdrop, P.shuffle = sp->shuffle, P.chosen = sp->chosen;
    P.nlist = sp->courses ? (sp->n < CPK_COURSES_MAX ? sp->n : CPK_COURSES_MAX) : cpk_all_courses(P.list, CPK_COURSES_MAX);
    if (sp->courses)
        memcpy(P.list, sp->courses, (size_t)P.nlist * sizeof P.list[0]);
    snprintf(P.title, sizeof P.title, "%s", sp->title ? sp->title : "COURSE");
    snprintf(P.confirm_word, sizeof P.confirm_word, "%s", sp->confirm_word ? sp->confirm_word : "Choose");
    snprintf(P.back_word, sizeof P.back_word, "%s", sp->back_word ? sp->back_word : "Back");
    snprintf(P.who, sizeof P.who, "%s", sp->who ? sp->who : "");
    P.confirm = sp->confirm, P.user = sp->user;
    s_body_y1 = P.music ? 852.0f : PY1 - 40.0f;   /* (no Now playing strip without music) */
    P.tab = P.music ? P.cm_tab : TAB_COURSE;
    P.open = 1, P.now = P.last = P.opened_at = now, P.closed_at = -1e9;
    P.click = -1, P.pvalid = 0, P.pv[0] = 0, P.toast[0] = 0;
    P.tab_from = P.tab, P.tab_t = -1e9;
    view_set(V_LIST);
    s_meter.on = 0;
    if (app_sound_music_levels) {   /* (what the sound held before it opened is not shown) */
        float drop[4];
        app_sound_music_levels(drop);
    }
    if (P.music)
        fprintf(stderr, "menu: the demo picker opens (%s); presentation blocks %u KiB free\n", s_tab_word[P.tab], pres_take_left() >> 10);
    else
        fprintf(stderr, "menu: the course picker opens for %s: %d courses, %u chosen; presentation blocks %u KiB free\n",
                P.who[0] ? P.who : "a page", P.nlist, P.chosen, pres_take_left() >> 10);
}
/* Course & Music: the demo's courses with Shuffle, music in it; A races the card (the seamless switch) */
static int cm_confirm(void *user, uint32_t course);
void mpk_open(double now)
{
    uint32_t l[CPK_COURSES_MAX];
    const cpk_spec sp = {.courses = l, .n = demo_list(l, CPK_COURSES_MAX), .shuffle = 1, .chosen = P.course, .music = 1,
                         .backdrop = CPK_LIVE, .confirm_word = "Race here", .back_word = "Close", .confirm = cm_confirm,
                         .who = "Course & Music"};
    mpk_open_with(now, &sp);
}
int mpk_open_now(void) { return P.open; }
static void typing_end(int keep);
static void to_list(void);
static void shut(void)
{
    if (P.typing)
        typing_end(1);
    if (P.pv[0])
        preview(NULL);
    P.open = 0, P.click = -1;
}
void mpk_cancel(void)
{
    if (P.open)
        shut();
    P.closed_at = -1e9;
}
static int close_it(double now)
{
    shut();
    P.closed_at = now;
    if (P.music)
        fprintf(stderr, "menu: the demo picker closes; presentation blocks %u KiB free\n", pres_take_left() >> 10);
    else
        fprintf(stderr, "menu: the course picker closes (%s)\n", P.who);
    return 1;
}

/* ---- typing: the search and a playlist's name (menu_ui.h); the keyboard types at once, a pad's A opens the
 * on-screen keyboard. Enter (START) done; Esc: the search emptied, the name as it was ---- */
static void typing_start(mui_field *f, int pad)
{
    P.typing = f;
    if (f == &P.name) {
        const app_music_list *l = app_music_list_of ? app_music_list_of(P.edit_id) : NULL;
        mui_field_set(&P.name, l ? l->name : "");
    }
    mui_focus(f);
    if (pad)
        mui_osk_open(&P.osk, P.now);
}
static void typing_end(int keep)
{
    mui_field *f = P.typing;
    P.typing = NULL;
    mui_osk_close(&P.osk);
    if (mui_focused() == f)
        mui_focus(NULL);
    if (f == &P.search && !keep && P.filter[0]) {
        mui_field_set(&P.search, ""), P.filter[0] = 0;
        rebuild(1);
    } else if (f == &P.name && keep && app_music_list_rename) {
        char t[MUI_FIELD_BYTES];
        mui_field_trimmed(&P.name, t);
        if (t[0])
            app_music_list_rename(P.edit_id, t), rebuild(1);
    }
}
static void typing_update(uint32_t pr, uint32_t held)
{
    mui_field *f = P.typing;
    const float px = mui_from_efb_x(P.px), py = mui_from_efb_y(P.py);
    const int pressed = P.pvalid && (P.pheld & 1) && !(P.pwas & 1);
    int over = 0;
    if (P.pvalid) {
        over = mui_osk_pointer(&P.osk, f, px, py, pressed, P.now);
        over |= mui_field_pointer(f, px, py, pressed, P.pheld & 1, P.now);
    }
    if (P.osk.open)
        mui_osk_input(&P.osk, f, held, pr, P.now);
    else if (pr & MENU_BTN_OK)
        mui_osk_open(&P.osk, P.now);
    else if (pr & MENU_BTN_BACK)
        f->event = MUI_CANCEL;
    if (f == &P.search) {   /* the filter as it is typed */
        char t[MUI_FIELD_BYTES];
        mui_field_trimmed(&P.search, t);
        if (strcmp(t, P.filter)) {
            snprintf(P.filter, sizeof P.filter, "%s", t);
            rebuild(1);
        }
    }
    const int e = mui_field_take(f);
    if (e == MUI_SENT)
        typing_end(1);
    else if (e == MUI_CANCEL)
        typing_end(0);
    else if (pressed && !over)
        typing_end(1);   /* a click off the field and the keyboard: done */
}

/* ---- what the rows do ---- */
static int cm_confirm(void *user, uint32_t c)
{
    (void)user;
    const int moved = c ? c != racing() : P.course != 0;   /* (Shuffle from a kept course: the draw's next now) */
    if (c == P.course && !(c && moved))
        return 0;
    P.course = P.chosen = c;
    cpk_grid_choose(&P.grid, c);
    char v[48], t[48];
    menu_course_words(c, v, sizeof v, t, sizeof t);
    fprintf(stderr, "menu: the demo picker: course %s%s%s\n", c ? v : "Shuffle", c ? ": " : "", c ? t : "");
    if (menu_demo_chosen)
        menu_demo_chosen(P.course, demo_word(), moved);
    return 0;
}
/* ---- the D-pad's course (menu.c "The D-pad's course"): Course & Music's choice, a card at a time ----
 * Its list in its order (demo_list, Shuffle left out: a step goes to a course), wrapping at the ends; from a course
 * the list lacks, the first (or the last, stepping back) */
uint32_t mpk_course(void) { return P.course; }
uint32_t mpk_course_step(uint32_t from, int steps)
{
    uint32_t l[CPK_COURSES_MAX];
    const int n = demo_list(l, CPK_COURSES_MAX);
    if (n <= 0)
        return 0;
    if (!from)
        from = P.course ? P.course : racing();   /* (Shuffle: from the course racing now) */
    int at = -1;
    for (int i = 0; i < n && at < 0; i++)
        if (l[i] == from)
            at = i;
    if (at < 0)
        return steps >= 0 ? l[0] : l[n - 1];
    return l[((at + steps) % n + n) % n];
}
/* chosen as its card's A chooses it (cm_confirm: kept in settings.json "demoCourse", the switch now) */
void mpk_course_choose(uint32_t course)
{
    if (P.ready && course)
        cm_confirm(NULL, course);
}
/* a card confirmed: the caller's act; 1 when it closed the piece */
static int take_course(uint32_t c, double now)
{
    if (!P.confirm || !P.confirm(P.user, c))
        return 0;
    P.chosen = c;
    return close_it(now);
}
static void take_music(const char *w)
{
    if (P.pv[0])
        preview(NULL);
    P.no_pv = 1;
    if (P.view == V_ASSIGN) {
        if (app_music_set_course)
            app_music_set_course(P.assign_course, w);
        char n[48];
        fprintf(stderr, "menu: the demo picker: course %u races to %s\n", P.assign_course, choice_name(w, "the game's own", n, sizeof n));
        to_list();
        return;
    }
    if (!strcmp(w, demo_word()))
        return;
    if (app_music_set_demo)
        app_music_set_demo(w);
    char n[48];
    fprintf(stderr, "menu: the demo picker: music %s\n", choice_name(w, "each course's own", n, sizeof n));
    if (menu_demo_chosen)
        menu_demo_chosen(P.course, w, 0);
}
static void new_list(const char *add)
{
    const app_music_store *st = store();
    int n = 0;
    for (int i = 0; st && i < APP_MUSIC_LISTS; i++)
        n += st->list[i].id != 0;
    char name[40];
    snprintf(name, sizeof name, "Playlist %d", n + 1);
    const int id = app_music_list_new ? app_music_list_new(name) : 0;
    if (!id) {
        toast("No room for another playlist");
        return;
    }
    if (add && add[0] && app_music_list_add)
        app_music_list_add(id, add);
    fprintf(stderr, "menu: the demo picker: playlist %d made%s%s\n", id, add && add[0] ? " with " : "", add ? add : "");
    P.edit_id = id;
    view_set(V_EDIT);
    const int r = find_row(R_RENAME, NULL, -1);
    if (r >= 0)
        set_focus(r, 0);
    typing_start(&P.name, !menu_glyphs_keyboard());
}
static void back_mark(void)
{
    P.back_row = focusable(P.focus) ? P.row[P.focus] : (prow){.kind = -1};
    P.back_scroll = P.sc.offset;
}
/* back to the tab's list, on the row it was left from */
static void to_list(void)
{
    const prow b = P.back_row;
    const float s = P.back_scroll;
    view_set(V_LIST);
    const int f = b.kind >= 0 ? find_row(b.kind, b.word, b.kind == R_COURSE ? b.a : -1) : -1;
    if (f >= 0) {
        P.focus = -1, set_focus(f, 0);
        P.sc.target = P.sc.offset = s;
        mui_scroll_set_content(&P.sc, content_h(), view_h());
        row_into_view();
        P.sc.offset = P.sc.target;
    }
}
static void act(int i, int pointer)
{
    if (!focusable(i))
        return;
    prow *r = &P.row[i];
    switch (r->kind) {
    case R_SEARCH: typing_start(&P.search, !pointer && !menu_glyphs_keyboard()); break;
    case R_RENAME: typing_start(&P.name, !pointer && !menu_glyphs_keyboard()); break;
    case R_SHUFFLE:
        if (app_music_set_shuffle)
            app_music_set_shuffle(!store()->shuffle);
        break;
    case R_REPEAT:
        if (app_music_set_repeat_one)
            app_music_set_repeat_one(!store()->repeat_one);
        break;
    case R_CHOICE:
        if (P.view == V_ADD) {
            const int id = atoi(r->word + 1);
            const app_music_list *l = app_music_list_of ? app_music_list_of(id) : NULL;
            char t[80];
            if (app_music_list_add && app_music_list_add(id, P.add_track) == 0)
                snprintf(t, sizeof t, "Added to %s", l ? l->name : "the playlist");
            else
                snprintf(t, sizeof t, "%s is full", l ? l->name : "The playlist");
            toast(t);
            to_list();
        } else
            take_music(r->word);
        break;
    case R_NEW:
        if (P.view == V_LIST)
            back_mark();
        new_list(P.view == V_ADD ? P.add_track : NULL);
        break;
    case R_PLAY: take_music(r->word); toast("Playing"); break;
    case R_DELETE:
        if (!P.del_armed) {
            P.del_armed = 1;
            break;
        }
        if (app_music_list_delete)
            app_music_list_delete(P.edit_id);
        toast("Playlist deleted");
        P.back_row.kind = -1;
        to_list();
        break;
    case R_COURSE:
        P.assign_course = (uint32_t)r->a, back_mark();
        view_set(V_ASSIGN);
        break;
    default: break;
    }
}
static void act_x(int i)
{
    if (!focusable(i))
        return;
    prow *r = &P.row[i];
    if (r->kind == R_CHOICE && r->word[0] && r->word[0] != '@' && P.view != V_ADD && app_music_set_fav) {
        const int on = !app_music_fav(r->word);
        app_music_set_fav(r->word, on);
        toast(on ? "Added to Favourites" : "Taken out of Favourites");
        P.dirty = 1;
    } else if (r->kind == R_CHOICE && r->word[0] == '@' && r->word[1] >= '0' && r->word[1] <= '9' && P.view == V_LIST) {
        P.edit_id = atoi(r->word + 1), back_mark();
        view_set(V_EDIT);
    } else if (r->kind == R_COURSE && app_music_set_course) {
        app_music_set_course((uint32_t)r->a, "");
        toast("Game's own music");
    } else if (r->kind == R_ETRACK && app_music_list_remove) {
        app_music_list_remove(P.edit_id, r->a);
        P.dirty = 1;
    }
}
static void act_z(int i)
{
    if (!focusable(i) || P.view != V_LIST || P.tab != TAB_MUSIC)
        return;
    prow *r = &P.row[i];
    if (r->kind != R_CHOICE || !r->word[0] || r->word[0] == '@' || !have_music())
        return;
    snprintf(P.add_track, sizeof P.add_track, "%s", r->word);
    back_mark();
    view_set(V_ADD);
}
static void move_track(int dir)
{
    if (!focusable(P.focus) || P.row[P.focus].kind != R_ETRACK || !app_music_list_move)
        return;
    const int a = P.row[P.focus].a;
    if (app_music_list_move(P.edit_id, a, a + dir) == 0) {
        rebuild(0);
        const int f = find_row(R_ETRACK, NULL, a + dir);
        P.focus = -1;
        set_focus(f < 0 ? 0 : f, 0);
        row_into_view();
    }
}
static int back(double now)
{
    if (P.view == V_LIST)
        return close_it(now);
    to_list();
    return 0;
}

static void preview_step(void)
{
    if (!app_music_preview || course_grid())
        return;
    const prow *r = focusable(P.focus) ? &P.row[P.focus] : NULL;
    const char *w = r && (r->kind == R_CHOICE || r->kind == R_ETRACK) && r->word[0] && r->word[0] != '@' ? r->word : NULL;
    if (w && !strcmp(w, P.pv))
        return;
    if (P.pv[0])
        preview(NULL);
    const char *now = app_music_now ? app_music_now() : "";
    if (w && !P.no_pv && !P.typing && P.now - P.focus_t >= PREVIEW_AFTER && strcmp(w, now))
        preview(w);
}

int mpk_update(double now, uint32_t pr, uint32_t held)
{
    const double dt = now - P.last;
    P.now = P.last = now;
    if (!P.open)
        return 0;
    meter_step(now);
    if (P.dirty)
        rebuild(1);
    const int click = P.click;
    const uint32_t btn = P.click_btn;
    P.click = -1;
    if (P.typing) {
        typing_update(pr, held);
        P.pwas = P.pheld;
        mui_scroll_update(&P.sc, 0, dt);
        return 0;
    }
    P.pwas = P.pheld;
    const int grid = course_grid();
    uint32_t picked;
    if (click >= 0) {
        const int wheel = btn == MENU_BTN_RIGHT ? 1 : btn == MENU_BTN_LEFT ? -1 : 0;
        if (wheel) {   /* the wheel over the piece: the list scrolls (+ up) */
            if (grid)
                cpk_grid_wheel(&P.grid, (float)wheel);
            else {
                mui_scroll_set_content(&P.sc, content_h(), view_h());
                mui_scroll_wheel(&P.sc, (float)wheel);
            }
            P.free_scroll = 1;
        } else if (btn == MENU_BTN_OK) {
            if (click == IT_OFF)
                return close_it(now);
            if (click >= IT_HINT0 && click < IT_HINT0 + HINTS)
                pr |= P.hint_btn[click - IT_HINT0];
            else if (click >= IT_TAB0 && click < IT_TAB0 + TABS)
                tab_set(click - IT_TAB0);
            else if (click == IT_LR_L || click == IT_LR_R)
                pr |= click == IT_LR_L ? MENU_BTN_L : MENU_BTN_R;
            else if (click == IT_NEXT && app_music_skip)
                app_music_skip(1);
            else if (grid && cpk_grid_click(&P.grid, click, now, &picked)) {
                if (take_course(picked, now))
                    return 1;
            } else if (!grid && click >= IT_ROW0 && click < IT_ROW0 + P.n) {
                set_focus(click - IT_ROW0, 1);
                act(P.focus, 1);
            }
        }
    }
    if ((pr & MENU_BTN_Y) && P.music)   /* (Y opened Course & Music: Y closes it) */
        return close_it(now);
    if (pr & MENU_BTN_BACK) {
        if (back(now))
            return 1;
    } else if (pr & (MENU_BTN_L | MENU_BTN_R)) {
        const int d = (pr & MENU_BTN_R) ? 1 : -1;
        if (P.view == V_EDIT)
            move_track(d);
        else if (P.view == V_LIST)
            tab_set(P.tab + d);
    } else if (grid) {
        if (cpk_grid_input(&P.grid, pr, now, &picked) && take_course(picked, now))
            return 1;
    } else {
        if (pr & MENU_BTN_UP)
            focus_step(-1);
        else if (pr & MENU_BTN_DOWN)
            focus_step(1);
        else if ((pr & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) && focusable(P.focus)
                 && (P.row[P.focus].kind == R_SHUFFLE || P.row[P.focus].kind == R_REPEAT))
            setting_keys(P.focus, pr);   /* (the setting rows' behaviour, menu_setrow.h: Left Off / All, Right On / One) */
        else if (pr & MENU_BTN_OK)
            act(P.focus, 0);
        else if (pr & MENU_BTN_X)
            act_x(P.focus);
        else if (pr & MENU_BTN_Z)
            act_z(P.focus);
    }
    if (P.dirty)
        rebuild(1);
    preview_step();
    if (course_grid())
        cpk_grid_update(&P.grid, dt);
    else {
        mui_scroll_set_content(&P.sc, content_h(), view_h());
        mui_scroll_update(&P.sc, 0, dt);
        if (opt_reduced())
            P.sc.offset = P.sc.target;
    }
    return 0;
}

int mpk_owns(int item) { return item >= IT_PANEL && item <= IT_OFF; }
/* the pointer over an item (menu.h menu_hover): a row or a card takes the focus (as Up and Down would give it); the
 * chosen tab shows its plate (1: no tone); the other tabs, the hints and the strip's Next have none (menu.c tones
 * them) */
int mpk_hover(int item, int apply)
{
    if (!P.open || P.typing)
        return 0;
    if (P.music && item == IT_TAB0 + P.tab)
        return 1;
    const int grid = course_grid();
    if (grid && cpk_grid_hover(&P.grid, item, apply, P.now))
        return 1;
    if (!grid && item >= IT_ROW0 && item < IT_ROW0 + P.n && focusable(item - IT_ROW0)) {
        if (apply)
            set_focus(item - IT_ROW0, 1);
        return 1;
    }
    return 0;
}
void mpk_click(int item, uint32_t button)
{
    if (P.open && mpk_owns(item))
        P.click = item, P.click_btn = button;
}
void mpk_pointer(float x, float y, int valid, int held)
{
    P.px = x, P.py = y, P.pvalid = valid, P.pheld = held;
}
int mpk_pointer_at(float x, float y, int valid, int *look)
{
    *look = 0;
    if (!P.open)
        return -1;
    P.px = x, P.py = y, P.pvalid = valid;
    if (!valid)
        return -1;
    const int id = menu_gx_hit(x, y, NULL, NULL);
    if (!mpk_owns(id))
        return IT_OFF;
    *look = id != IT_PANEL;
    return id;
}

static float appear(double now)
{
    if (P.open)
        return opt_reduced() ? 1.0f : ease((float)((now - P.opened_at) / T_OPEN));
    if (opt_reduced())
        return 0;
    const float t = (float)((now - P.closed_at) / T_SHUT);
    return t >= 1 ? 0 : 1 - ease(t);
}
int mpk_shown(double now) { return P.ready && appear(now) > 0.002f; }
/* a menu frame it does not show in: what its drawing held given back (the venue pictures), once after each showing; the
 * next opening reads them again from the disc (the cards' track lists stay: the shapes' own, kept for the program's life) */
void mpk_hidden(void)
{
    if (!P.held)
        return;
    P.held = 0;
    title_art_venues_release();
    pres_take_stat t;
    pres_take_stats(&t);
    host_take_stat h;
    host_take_stats(&h);
    fprintf(stderr, "menu: the demo picker is gone: presentation blocks %u KiB free of %u (the largest %u KiB), %u blocks "
            "in use, %u KiB waiting for the renderer; the menu's drawing in program memory %llu KiB in %u blocks (at most "
            "%llu KiB), %llu KiB waiting\n", t.free >> 10, t.room >> 10, t.largest >> 10, t.blocks, t.waiting >> 10,
            (unsigned long long)(h.used >> 10), h.blocks, (unsigned long long)(h.most_used >> 10), (unsigned long long)(h.waiting >> 10));
}
float mpk_amount(double now) { return P.ready ? appear(now) : 0; }

/* ---- drawing, in the flat 1080ths ---- */
static float s_fx0, s_f = 1, s_a = 1;   /* the piece's fold (toward its left edge) and alpha, for what m2_group does not reach */
#define lean_quad cpk_lean_quad
/* The list's own band, under the tabs and over the Now playing strip. The scissor (menu_gx_clip_push) cuts the list
 * there, and every piece is kept inside it here too, on the CPU, so nothing of the list ever draws over the tabs or
 * the strip whatever the renderer does with the scissor (the owner saw a venue's word and a card over the tabs,
 * 2026-11-16): a card's picture is cut at the band's edges, a word or a mark that would cross an edge is left out */
static int band_in(float y0, float y1) { return y0 >= BODY_Y0 && y1 <= BODY_Y1; }
/* the level bars of what plays: four leaning bars, low to high, the music's bands (the meter; still with reduced
 * motion; a program without the sound's levels: a made-up motion) */
static void bars(float x, float y, float h, float step, uint32_t c, int moving)
{
    static const float rate[4] = {7.1f, 9.7f, 5.3f, 8.3f}, phase[4] = {0.3f, 1.9f, 4.1f, 2.6f};
    for (int k = 0; k < 4; k++) {
        const float u = !moving || opt_reduced() ? 0.55f + 0.1f * (float)(k & 1)
                        : app_sound_music_levels ? s_meter.v[k]
                                                 : 0.5f + 0.5f * sinf((float)P.now * rate[k] + phase[k]);
        const float bh = h * (0.15f + 0.85f * u);
        lean_quad(x + (float)k * step, y + h / 2 - bh, y + h / 2, step * 0.55f, c);
    }
}
/* ---- for the pages' Now playing piece (menu_nowplaying.c): the strip's own names, bars and meter ---- */
/* (the open picker steps the meter itself, once a frame on its clock, the menu's: mpk_update. Now playing's clock runs
 * in races too (menu.c s_rs_now), so after a race the two differ: both stepping it read the levels twice a frame, the
 * second read empty, between two clocks apart, and the bars stood at nothing or flew off: no visualizer under Course &
 * Music, 2026-11-19) */
void mpk_meter(double now)
{
    if (P.open)
        return;
    P.now = now, meter_step(now);
}
void mpk_bars(float x, float y, float h, float step, uint32_t c) { bars(x, y, h, step, c, 1); }
int mpk_music_open(void) { return P.open && P.music; }
const char *mpk_tree_key(void) { return P.music ? "course_music" : "courses"; }
void mpk_open_music(double now)
{
    P.cm_tab = TAB_MUSIC;
    mpk_open(now);
}
/* a favourite's mark: a small green diamond */
static void fav_mark(float cx, float cy, float r, uint32_t c)
{
    const float p[4][2] = {{cx, cy - r}, {cx + r, cy}, {cx, cy + r}, {cx - r, cy}};
    m2_poly(p, 4, c);
}
/* Shuffle and Repeat as setting rows (menu_setrow.h): Shuffle a switch, Repeat a choice of All / One; their value parts
 * drawn by the element at the row's end (the label is the list's own) */
static const char *const s_repeat_words[2] = {"All", "One"};
static msr_look setting_look(int kind)
{
    msr_look lk;
    memset(&lk, 0, sizeof lk);
    if (kind == R_SHUFFLE)
        lk.kind = MSR_SWITCH, lk.on = store() && store()->shuffle;
    else {
        lk.kind = MSR_CHOICE, lk.count = 2, lk.chosen = store() && store()->repeat_one;
        lk.names[0] = s_repeat_words[0], lk.names[1] = s_repeat_words[1];
        lk.first = !lk.chosen, lk.last = lk.chosen;
    }
    return lk;
}
static void setting_keys(int i, uint32_t pr)
{
    const msr_look lk = setting_look(P.row[i].kind);
    msr_act a;
    if (!msr_keys(&lk, NULL, pr, 0, &a))
        return;
    const int on = a.what == MSR_DO_STEP ? a.step > 0 : P.row[i].kind == R_SHUFFLE ? !lk.on : !lk.chosen;
    if (P.row[i].kind == R_SHUFFLE && app_music_set_shuffle)
        app_music_set_shuffle(on);
    else if (P.row[i].kind == R_REPEAT && app_music_set_repeat_one)
        app_music_set_repeat_one(on);
}
static void draw_setting(int kind, float x1, float y, int focused)
{
    const msr_look lk = setting_look(kind);
    const float w = msr_value_width(&lk);   /* (the values stand at the row's end: their column w before it) */
    const msr_place p = {x1 - w, x1, y, x1 - w - 40, x1 - w + 8, x1, kind == R_SHUFFLE ? "shuffle" : "repeat"};
    msr_draw(&p, NULL, &lk, focused, 0, -1, 1, NULL);
}

/* the control line: a glyph and its word, laid right to left from *x (the main page's hints' style and place) */
static int s_hints;
static void hint(float *x, unsigned action, const char *word)
{
    if (s_hints >= HINTS)
        return;
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);   /* (menu_glyph.h's rule) */
    const float h = 52, y = 1030, kw = menu_button_glyph_width(action, cap), ww = m2_tw(MENU_UI, word, 30);
    const float x0 = *x - (kw + gap + ww);
    menu_button_glyph(action, x0, y, cap, 1);
    m2_tx(x0 + kw + gap, y, MENU_UI, word, 30, 0, TC(MENU_WHITE));
    P.hint_btn[s_hints] = action & (MENU_BTN_L | MENU_BTN_R) ? 0 : action;
    m2_hit(IT_HINT0 + s_hints, x0 - 6, y - h / 2 - 6, x0 + kw + gap + ww + 6, y + h / 2 + 6);
    mt_node(menu_hint_key(action), MT_BUTTON, word, IT_HINT0 + s_hints, 0, NULL);
    s_hints++;
    *x = x0 - 34;
}
static void draw_hints_in(float W);
static void draw_hints(float W)
{
    mt_push("hints", MT_LIST, NULL, 0, 0);
    draw_hints_in(W);
    mt_pop();
}
static void draw_hints_in(float W)
{
    s_hints = 0;
    for (int k = 0; k < HINTS; k++)
        P.hint_btn[k] = 0;
    float x = W - 52;
    if (P.typing) {
        if (P.osk.open)
            hint(&x, MENU_BTN_START, "Done");
        else
            hint(&x, MENU_BTN_BACK, P.typing == &P.search ? "Clear" : "Cancel"), hint(&x, MENU_BTN_OK, "Done");
        return;
    }
    hint(&x, MENU_BTN_BACK, P.view == V_LIST ? P.back_word : "Back");
    if (course_grid()) {   /* (the caller's words) */
        hint(&x, MENU_BTN_OK, P.confirm_word);
        if (P.music)
            hint(&x, MENU_BTN_L | MENU_BTN_R, "Tabs");
        return;
    }
    const prow *r = focusable(P.focus) ? &P.row[P.focus] : NULL;
    const char *aw = NULL, *xw = NULL, *zw = NULL;
    if (r)
        switch (r->kind) {
        case R_SEARCH: aw = "Search"; break;
        case R_RENAME: aw = "Rename"; break;
        case R_SHUFFLE: case R_REPEAT: aw = "Change"; break;
        case R_CHOICE:
            aw = P.view == V_ADD ? "Add here" : P.view == V_ASSIGN ? "Choose" : "Play";
            if (r->word[0] && r->word[0] != '@' && P.view != V_ADD)
                xw = app_music_fav && app_music_fav(r->word) ? "Unfavourite" : "Favourite";
            else if (r->word[0] == '@' && r->word[1] >= '0' && r->word[1] <= '9' && P.view == V_LIST)
                xw = "Edit";
            if (r->word[0] && r->word[0] != '@' && P.view == V_LIST && have_music())
                zw = "Add to playlist";
            break;
        case R_NEW: aw = "Make"; break;
        case R_PLAY: aw = "Play"; break;
        case R_DELETE: aw = P.del_armed ? "Delete" : "Choose"; break;
        case R_COURSE: aw = "Change music"; xw = "Game's own"; break;
        case R_ETRACK: xw = "Remove"; break;
        default: break;
        }
    if (aw)
        hint(&x, MENU_BTN_OK, aw);
    if (xw)
        hint(&x, MENU_BTN_X, xw);
    if (zw)
        hint(&x, MENU_BTN_Z, zw);
    if (P.view == V_EDIT && r && r->kind == R_ETRACK)
        hint(&x, MENU_BTN_L | MENU_BTN_R, "Move");
    else if (P.view == V_LIST)
        hint(&x, MENU_BTN_L | MENU_BTN_R, "Tabs");
}

/* without music: the caller's title on the green plate where the tabs stand, how many courses it offers after it */
static void draw_title(void)
{
    const float size = 34, pad = 16, x = PX0 + 32, w = m2_tw(MENU_DISPLAY, P.title, size) + 2 * pad;
    m2_plate(x, TAB_Y, w, 54, TC(MENU_ACCENT));
    m2_tx(x + w / 2, TAB_Y, MENU_DISPLAY, P.title, size, 2, TC(MENU_BLACK));
    char n[32];
    snprintf(n, sizeof n, P.nlist == 1 ? "%d course" : "%d courses", P.nlist);
    m2_tx(x + w + 28, TAB_Y, MENU_UI, n, 28, 0, TC(MENU_DIM));
    mt_node("title", MT_TEXT, P.title, 0, 0, n);
}
static void draw_tabs(void)
{
    if (!P.music) {
        draw_title();
        return;
    }
    const float size = 34, pad = 16, gap = 6;
    const int sub = P.view != V_LIST;
    float px[TABS], pw[TABS], x = PX0 + 70;
    for (int t = 0; t < TABS; t++)
        pw[t] = m2_tw(MENU_DISPLAY, s_tab_word[t], size) + 2 * pad, px[t] = x, x += pw[t] + gap;
    const float cap = menu_label_cap(MENU_DISPLAY, size);
    static const char *const tab_key[TABS] = {"course", "music", "course_music"};
    mt_push("tabs", MT_LIST, NULL, 0, 0);
    if (!sub) {
        menu_button_glyph(MENU_BTN_L, PX0 + 32 - menu_button_glyph_width(MENU_BTN_L, cap) / 2, TAB_Y, cap, 1);
        m2_hit(IT_LR_L, PX0 + 4, TAB_Y - 30, PX0 + 60, TAB_Y + 30);
        menu_button_glyph(MENU_BTN_R, x + 26 - menu_button_glyph_width(MENU_BTN_R, cap) / 2, TAB_Y, cap, 1);
        m2_hit(IT_LR_R, x, TAB_Y - 30, x + 56, TAB_Y + 30);
        mt_node("prev", MT_BUTTON, NULL, IT_LR_L, 0, NULL);
        mt_node("next", MT_BUTTON, NULL, IT_LR_R, 0, NULL);
    }
    const float k = since(P.tab_t, T_TAB);
    const float plx = px[P.tab_from] + (px[P.tab] - px[P.tab_from]) * k, plw = pw[P.tab_from] + (pw[P.tab] - pw[P.tab_from]) * k;
    m2_plate(plx, TAB_Y, plw, 54, sub ? TRACK : TC(MENU_ACCENT));
    for (int t = 0; t < TABS; t++) {
        const int on = t == P.tab;
        m2_tx(px[t] + pw[t] / 2, TAB_Y, MENU_DISPLAY, s_tab_word[t], size, 2,
              on ? (sub ? TC(MENU_WHITE) : TC(MENU_BLACK)) : sub ? TC(MENU_DIM) : TC(MENU_WHITE));
        m2_hit(IT_TAB0 + t, px[t] - gap / 2, TAB_Y - 30, px[t] + pw[t] + gap / 2, TAB_Y + 30);
        m2_hit_look_plate(IT_TAB0 + t, px[t], TAB_Y, pw[t], 54);   /* (the tone: the plate's shape where it would stand) */
        mt_node(tab_key[t], MT_TAB, s_tab_word[t], IT_TAB0 + t, MT_IF(on, MT_SELECTED), NULL);
    }
    mt_pop();
}

/* the COURSE tab: the caller's courses as cards (menu_coursepick.c) in the list's band */
static void draw_cards(float a)
{
    const cpk_band b = {PX0, BODY_Y0, PX1, BODY_Y1, a, s_fx0, s_f, s_a};
    cpk_grid_draw(&P.grid, &b, P.now);
}

static void draw_row(int i, float y0, int focused)
{
    const prow *r = &P.row[i];
    const float y1 = y0 + (r->kind == R_HEAD ? HEAD_H : ROW_H), ym = (y0 + y1) / 2;
    const uint32_t white = TC(MENU_WHITE), dim = TC(MENU_DIM), green = TC(MENU_ACCENT), black = TC(MENU_BLACK);
    const float lx = ROW_X0 + 36;
    char t[64];
    switch (r->kind) {
    case R_HEAD:
        m2_tx(ROW_X0 + 16, y1 - 22, MENU_DISPLAY, r->label, 28, 0, dim);
        return;
    case R_NOTE:
        m2_tx(lx, ym, MENU_UI, r->label, 28, 0, dim);
        return;
    case R_SEARCH: {
        const float fx0 = ROW_X0 + 24, fx1 = ROW_X1 - 12;
        mui_field_draw(&P.search, fx0, y0 + 8, fx1, y1 - 8, 28, P.typing == &P.search, P.now);
        break;
    }
    case R_RENAME:
        m2_tx(lx, ym, MENU_UI, "Name", 30, 0, white);
        if (P.typing == &P.name)
            mui_field_draw(&P.name, lx + 120, y0 + 8, ROW_X1 - 12, y1 - 8, 28, 1, P.now);
        else {
            const app_music_list *l = app_music_list_of ? app_music_list_of(P.edit_id) : NULL;
            m2_tx(ROW_X1 - 20, ym, MENU_UI, l ? l->name : "", 30, 1, white);
        }
        break;
    case R_SHUFFLE:
        m2_tx(lx, ym, MENU_UI, "Shuffle", 30, 0, white);
        draw_setting(R_SHUFFLE, ROW_X1 - 16, ym, focused);
        break;
    case R_REPEAT: {
        m2_tx(lx, ym, MENU_UI, "Repeat", 30, 0, white);
        draw_setting(R_REPEAT, ROW_X1 - 16, ym, focused);
        break;
    }
    case R_NEW:
        m2_line(lx + 2, ym, lx + 22, ym, 3, green), m2_line(lx + 12, ym - 10, lx + 12, ym + 10, 3, green);
        m2_tx(lx + 38, ym, MENU_UI, r->label, 30, 0, white);
        break;
    case R_DELETE:
        m2_tx(lx, ym, MENU_UI, P.del_armed ? "Again to delete this playlist" : r->label, 30, 0, white);
        break;
    case R_COURSE: {
        m2_tx(lx, ym, MENU_UI, r->label, 30, 0, white);
        const char *w = app_music_course ? app_music_course((uint32_t)r->a) : "";
        char n[48];
        choice_name(w, "Game's own", n, sizeof n);
        if (!w[0]) {
            const char *own = course_own_name((uint32_t)r->a);
            if (own[0])
                snprintf(n, sizeof n, "Game's own \xC2\xB7 %s", own);
        }
        m2_tx(ROW_X1 - 20, ym, MENU_UI, n, 28, 1, w[0] ? green : dim);
        break;
    }
    case R_CHOICE: case R_PLAY: case R_ETRACK: {
        const char *chosen_word = P.view == V_ASSIGN ? (app_music_course ? app_music_course(P.assign_course) : "") : demo_word();
        const int chosen = r->kind != R_ETRACK && P.view != V_ADD && !strcmp(r->word, chosen_word);
        const char *now = app_music_now ? app_music_now() : "";
        const int playing = r->word[0] && r->word[0] != '@' && !strcmp(r->word, now);
        if (r->kind == R_ETRACK) {
            snprintf(t, sizeof t, "%d", r->a + 1);
            m2_tx(lx + 30, ym, MENU_UI, t, 26, 1, dim);
        }
        const float tx = r->kind == R_ETRACK ? lx + 50 : lx;
        if (chosen) {
            const float tw = m2_tw(MENU_UI, r->label, 30);
            m2_plate(tx - 14, ym, tw + 32, 44, green);
        }
        m2_tx(tx, ym, MENU_UI, r->label, 30, 0, chosen ? black : white);
        float vx = ROW_X1 - 20;
        const int noted = r->kind == R_CHOICE && P.view == V_ASSIGN && r->word[0] && r->word[0] != '@';
        if (playing && !noted)   /* the level bars at the row's right, before its count or its mark */
            bars(vx - 150, ym - 14, 28, 7, green, 1);
        if (r->kind == R_CHOICE && r->word[0] == '@') {   /* a playlist's count */
            const app_music_store *st = store();
            int n = 0;
            if (!strcmp(r->word, "@fav"))
                n = st ? st->fav_n : 0;
            else if (!strcmp(r->word, "@all"))
                n = -1;
            else {
                const app_music_list *l = app_music_list_of ? app_music_list_of(atoi(r->word + 1)) : NULL;
                n = l ? l->n : 0;
            }
            if (n >= 0) {
                snprintf(t, sizeof t, n == 1 ? "%d track" : "%d tracks", n);
                m2_tx(vx, ym, MENU_UI, t, 26, 1, dim);
            }
        } else if (r->kind == R_CHOICE && !r->word[0] && P.view == V_ASSIGN) {
            const char *own = course_own_name(P.assign_course);
            if (own[0])
                m2_tx(vx, ym, MENU_UI, own, 26, 1, dim);
        } else if (noted) {
            /* a theme's final-lap part, which the game switches to on the final lap (the bars before it) */
            const int p2 = app_music_part2 ? app_music_part2(r->word) : -1;
            if (p2 >= 0 && app_music_track_name) {
                const char *n2 = track_name(app_music_track_name(p2)), *paren = strstr(n2, " (final lap)");
                snprintf(t, sizeof t, "Final lap: %.*s", paren ? (int)(paren - n2) : (int)strlen(n2), n2);
            } else
                snprintf(t, sizeof t, "One part");
            m2_tx(vx, ym, MENU_UI, t, 26, 1, dim);
            if (playing)
                bars(vx - m2_tw(MENU_UI, t, 26) - 70, ym - 14, 28, 7, green, 1);
        } else if (r->word[0] && r->word[0] != '@' && app_music_fav && app_music_fav(r->word))
            fav_mark(vx - 8, ym, 9, green);
        break;
    }
    default: break;
    }
}

/* a row's node in the driver's tree (the shuffle and repeat rows say theirs: menu_setrow.c): its key by what it is (a
 * choice by its word: own, all, fav, list_ID, a track track_FILE; a course's row course_N; a playlist's track entry_N by
 * its place), never by its words */
static void row_node(int i, int hit, float y0, int drawn)
{
    const prow *r = &P.row[i];
    const int focused = i == P.focus;
    const unsigned is = MT_IF(focused && focusable(i), MT_FOCUSED);
    const char *chosen_word = P.view == V_ASSIGN ? (app_music_course ? app_music_course(P.assign_course) : "") : demo_word();
    const char *key = NULL;
    int role = MT_ROW;
    const char *value = NULL;
    switch (r->kind) {
    case R_HEAD: return;   /* (a heading: words, no node) */
    case R_SHUFFLE: case R_REPEAT:   /* (its setting row said itself, the last node: it stands for the row's region too) */
        if (drawn) {
            if (hit)
                mt_claim_(hit);
            return;
        }
        key = r->kind == R_SHUFFLE ? "shuffle" : "repeat", role = r->kind == R_SHUFFLE ? MT_SWITCH : MT_CHOICE;
        break;
    case R_NOTE: key = "note", role = MT_TEXT; break;
    case R_SEARCH: key = "search", role = MT_FIELD, value = P.search.text; break;
    case R_RENAME: key = "name", role = MT_FIELD, value = P.typing == &P.name ? P.name.text : NULL; break;
    case R_NEW: key = "new", role = MT_BUTTON; break;
    case R_PLAY: key = "play", role = MT_BUTTON; break;
    case R_DELETE: key = "delete", role = MT_BUTTON; break;
    case R_COURSE: key = mt_k("course_%d", r->a); value = app_music_course ? app_music_course((uint32_t)r->a) : NULL; break;
    case R_ETRACK: key = mt_k("entry_%d", r->a), role = MT_ITEM; break;
    case R_CHOICE:
        role = MT_ITEM;
        key = !r->word[0] ? "own" : !strcmp(r->word, "@all") ? "all" : !strcmp(r->word, "@fav") ? "fav"
              : r->word[0] == '@' ? mt_k("list_%s", r->word + 1) : mt_kid("track_", r->word);
        break;
    default: return;
    }
    const int chosen = (r->kind == R_CHOICE || r->kind == R_PLAY) && P.view != V_ADD && !strcmp(r->word, chosen_word);
    const int editing = (r->kind == R_SEARCH && P.typing == &P.search) || (r->kind == R_RENAME && P.typing == &P.name);
    mt_node_(key, role, r->kind == R_DELETE && P.del_armed ? "Again to delete this playlist" : r->label, hit,
             is | MT_IF(chosen, MT_SELECTED) | MT_IF(editing, MT_EDITING) | MT_IF(r->kind == R_DELETE && P.del_armed, MT_BUSY),
             value && value[0] ? value : NULL);
    m2_tree_rect(ROW_X0, y0, ROW_X1, y0 + (P.top[i + 1] - P.top[i]));
}
static void draw_rows(float a)
{
    (void)a;
    const float off = P.sc.offset;
    mui_scroll s = P.sc;
    s.view = view_h();
    int first, end;
    mui_rows_visible(&s, P.top, P.n, &first, &end);
    menu_gx_clip_push(m2_x_efb(PX0), m2_y_efb(BODY_Y0 - 4), m2_x_efb(PX1), m2_y_efb(BODY_Y1));
    /* the driver's tree: the view's rows by key (count all the rows, the headings in, first the first drawn) */
    mt_push(P.view == V_EDIT ? "playlist" : P.view == V_ADD ? "add" : P.view == V_ASSIGN ? "assign" : "rows", MT_LIST, NULL, 0,
            MT_FOCUSED);
    mt_list(P.n, first);
    /* the focus slab (Options' rows' tone, a green mark at its left), gliding between rows */
    if (focusable(P.focus)) {
        const float g = since(P.fy_t, T_SLIDE), fy = P.fy_from + (P.fy_to - P.fy_from) * g;
        const float y0 = BODY_Y0 + fy - off + 3, y1 = y0 + ROW_H - 6;
        const float c0 = fmaxf(y0, BODY_Y0), c1 = fminf(y1, BODY_Y1);
        if (c1 - c0 > 12)
            m2_rrect(ROW_X0, c0, ROW_X1, c1, 6, RAISED);
        if (band_in((y0 + y1) / 2 - 18, (y0 + y1) / 2 + 18))
            m2_plate(ROW_X0, (y0 + y1) / 2, 10, 36, TC(MENU_ACCENT));
    }
    for (int i = first; i < end; i++) {
        const float y0 = BODY_Y0 + P.top[i] - off, ym = y0 + (P.top[i + 1] - P.top[i]) / 2;
        if (band_in(ym - 22, ym + 22))   /* (a row whose words would cross the band's edge is left out) */
            draw_row(i, y0, i == P.focus);
        const float h0 = fmaxf(y0, BODY_Y0), h1 = fminf(y0 + (P.top[i + 1] - P.top[i]), BODY_Y1);
        if (focusable(i) && h1 > h0)
            m2_hit(IT_ROW0 + i, ROW_X0, h0, ROW_X1, h1);
        if (MT_ON && (band_in(ym - 22, ym + 22) || (focusable(i) && h1 > h0)))   /* (drawn, or its region's sliver) */
            row_node(i, focusable(i) && h1 > h0 ? IT_ROW0 + i : 0, y0, band_in(ym - 22, ym + 22));
    }
    mt_pop();
    menu_gx_clip_pop();
}

/* what plays now by the name players know: the host's track or the game's own (app_music_now), else the course's theme */
static void playing_name(char *name, size_t n)
{
    const char *now = app_music_now ? app_music_now() : "";
    if (now[0])
        snprintf(name, n, "%s", track_name(now));
    else {
        const char *own = course_own_name(racing());
        snprintf(name, n, "%s", own[0] ? own : "The game's music");
    }
}
/* the same for the pages' piece (menu_nowplaying.c): the track's name; where it comes from when that is a course (its
 * own music: the course's name, the venue left out when the theme has its name) or a playlist ("" a track picked alone);
 * a key that changes when what is heard starts anew (the engine's word, app_music_stream: a track that goes on through
 * a change of source keeps it; under the course's own music the course is in it, each course starts its music anew).
 * 0: no music known */
int mpk_playing(char *key, size_t kn, char *name, size_t nn, char *from, size_t fn)
{
    const char *now = app_music_now ? app_music_now() : "";
    const char *src = app_music_source ? app_music_source() : "";
    key[0] = name[0] = from[0] = 0;
    if (!P.ready || !app_music_now)
        return 0;
    playing_name(name, nn);
    const menu_music_track *mt = now[0] ? menu_music_find(now) : NULL;
    if (!src[0] && now[0] && !mt)   /* a stream of the game's the catalogue does not name (the course intro's course_view):
                                     * nothing said rather than its file's name */
        return 0;
    if (!src[0] && mt && mt->group == MM_MENUS) {
        /* a menu's own track under the game's music (the title's on the title view): the course is not where it comes
         * from */
        snprintf(key, kn, "menu:%s", now);
    } else if (!src[0]) {
        char venue[48], track[48], a[48], b[48];
        const uint32_t course = racing();
        menu_course_words(course, venue, sizeof venue, track, sizeof track);
        caps(venue, a, sizeof a), caps(name, b, sizeof b);
        if (track[0] && !strcmp(a, b))
            snprintf(from, fn, "%s", track);
        else
            snprintf(from, fn, "%s%s%s", venue, track[0] ? " \xC2\xB7 " : "", track);
        snprintf(key, kn, "own:%u:%s", course, now);
    } else {
        if (src[0] == '@')
            choice_name(src, "", from, fn);
        snprintf(key, kn, "%s", now[0] ? now : src);
    }
    const char *stream = app_music_stream ? app_music_stream() : "";
    if (stream[0])
        snprintf(key, kn, "%s", stream);
    return 1;
}

/* the Now playing strip: the bars, the track, where it comes from */
static void draw_strip(void)
{
    const uint32_t white = TC(MENU_WHITE), dim = TC(MENU_DIM), green = TC(MENU_ACCENT);
    const float y = 924;
    m2_line(PX0 + 24, BODY_Y1 + 12, PX1 - 24, BODY_Y1 + 12, 2, 0x2A2E2AFFu);
    bars(PX0 + 40, y - 4, 56, 14, green, 1);
    const char *now = app_music_now ? app_music_now() : "";
    const char *src = app_music_source ? app_music_source() : "";
    /* no music of the menu's own: the game plays the course's, the player's course music if it has one */
    const char *cw = !src[0] && app_music_course ? app_music_course(racing()) : "";
    const int previewing = P.pv[0] && !strcmp(now, P.pv);
    char name[64], line[128], c[64];
    playing_name(name, sizeof name);
    caps(name, c, sizeof c);
    if (P.toast[0] && P.now - P.toast_t < TOAST_S)
        snprintf(line, sizeof line, "%s", P.toast);
    else if (previewing)
        snprintf(line, sizeof line, "PREVIEW \xC2\xB7 looking away brings back what played");
    else {
        char n[48];
        const app_music_store *st = store();
        const int list = src[0] == '@';
        if (cw[0]) {
            choice_name(cw, "", n, sizeof n);
            snprintf(line, sizeof line, "NOW PLAYING \xC2\xB7 Course music%s%s%s", cw[0] == '@' ? " \xC2\xB7 " : "",
                     cw[0] == '@' ? n : "", cw[0] == '@' && st && st->shuffle ? " \xC2\xB7 Shuffle" : "");
        } else {
            choice_name(src, "The course's own music", n, sizeof n);
            snprintf(line, sizeof line, "NOW PLAYING \xC2\xB7 %s%s%s", n,
                     list && st && st->shuffle ? " \xC2\xB7 Shuffle" : "", list && st && st->repeat_one ? " \xC2\xB7 Repeat one" : "");
        }
    }
    const float tx = PX0 + 120;
    m2_tx(tx, y - 22, MENU_UI, line, 24, 0, previewing ? green : dim);
    m2_tx(tx, y + 20, MENU_DISPLAY, c, 46, 0, white);
    mt_node("playing", MT_TEXT, c, 0, MT_IF(previewing, MT_BUSY), line);
    if ((src[0] == '@' || cw[0] == '@') && !previewing && app_music_skip) {   /* the next of a playlist (the pointer's) */
        const float nx = PX1 - 64, ny = y + 4;
        const float p[3][2] = {{nx - 12, ny - 16}, {nx + 8, ny}, {nx - 12, ny + 16}};
        m2_poly(p, 3, white);
        m2_line(nx + 14, ny - 16, nx + 14, ny + 16, 4, white);
        m2_hit(IT_NEXT, nx - 30, ny - 30, nx + 30, ny + 30);
        mt_node("skip", MT_BUTTON, NULL, IT_NEXT, 0, NULL);
    }
}

void mpk_draw(double now, float aspect, uint32_t picture_width)
{
    P.now = now;
    const float k = appear(now);
    if (!P.ready || !(k > 0.002f))
        return;
    P.held = 1;
    const float W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);
    const float a = clamp01(k * 1.5f);
    s_fx0 = PX0, s_f = k, s_a = a;
    if (P.backdrop == CPK_NONE) {   /* nothing behind it to show: a black ground over the whole picture */
        m2_group(0, 1, a);
        m2_rrect(0, 0, W, 1080, 0, TC(MENU_BLACK));
    }
    m2_group(PX0, k, a);
    m2_rrect(PX0, PY0, PX1, PY1, 14, 0x000000FFu);
    m2_hit(IT_PANEL, PX0, PY0, PX1, PY1);
    mt_claim(IT_PANEL);   /* (the piece's own ground: the dialog menu.c opened, the last node said, stands for it) */
    draw_tabs();
    m2_group(PX0, k, a * since(P.tab_t, T_TAB));
    if (course_grid())
        draw_cards(a);
    else
        draw_rows(a);
    m2_group(PX0, k, a);
    if (content_h() > view_h())
        mui_scroll_draw_bar(scroll(), PX1 - 14, BODY_Y0, BODY_Y1, a);
    if (P.music)
        draw_strip();
    if (P.typing && P.osk.open) {   /* the pads' keyboard at the rows' foot (menu_ui.h) */
        const float w = PX1 - PX0 - 48, h = mui_osk_height(&P.osk, P.typing, w);
        mui_rrect(PX0 + 12, BODY_Y1 - h - 20, PX1 - 12, BODY_Y1 + 4, 10, alpha(WELL, 0.97f));
        mui_osk_draw(&P.osk, P.typing, PX0 + 24, BODY_Y1 - h - 8, w, now);
    }
    m2_group(0, 1, a);
    draw_hints(W);
    s_fx0 = 0, s_f = 1, s_a = 1;
    m2_group(0, 1, 1);
}
