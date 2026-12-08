/* menu_replays.c: Replays, the player's recorded races on a flat page over the demo race (menu_replays.h; README.md
 * "Replays"). menu.c's PAGE_REPLAYS is this module's, as PAGE_OPTIONS is Options': menu.c opens and leaves it, this
 * draws it in the picture's 1080ths (menu_2d.h) and takes its buttons, its pointer and its typing; the list is the
 * program's (menu_replays_get: read off the game's thread, so the page opens at once and fills in).
 *
 * The launcher's page (0.6.5 ReplaysView, ReplaysViewModel) in Direction D (Theme.axaml): the tabs All, Races and
 * Practice with their counts along the top (the active one on the green leaning plate); under them the list in one
 * panel of the Well tone, newest first in groups by date (Today, Yesterday ... a month), a row a replay: the course
 * (the track, its venue, the laps, the mode and the stat pack under it), the racer it is seen from and their machine,
 * their place and time, when; the chosen row a Raised slab with a green tick. Beside it a second panel: the chosen
 * replay's race, its results a line a racer (the recorder's on a Raised slab), and its file. The control line along
 * the foot (A PLAY, X RENAME, Y held DELETE, Z SHOW FILE, B BACK, L R the tabs).
 *
 * Pad: Up Down a row (held, they go on), Left Right a page, L R the tabs, A plays the replay (over the menu's world,
 * as a race), X renames its file (the field over the row; the keyboard types at once, the pads' keyboard opens), Y held
 * deletes it (the hint's plate fills; let go before, nothing), Z shows it in the system's file browser, B back.
 * Motion: 120 ms for the slab and the scroll, 200 ms for a tab, the EaseOut curve; none with reduced motion.
 * A replay asked (A) readies itself behind the demo for a second or two (menu_replays.h MR_START_READYING): the page
 * waits with it and says so on the chosen row (its time gives way to "Starting", a green length runs along the slab's
 * foot; the other rows step back), and the control line is Back's alone, which lets the replay go: the page as it was.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_2d.h"
#include "menu_ui.h"
#include "menu_glyph.h"
#include "menu_replays.h"
#include "menu_tree.h"
#include "gfx.h"

void (*menu_replays_get)(menu_replays_view *out);
int (*menu_replays_results)(const char *path, mr_result *out, int most);
void (*menu_replays_act)(int act, const char *path, const char *text);
int (*menu_replay_start)(void);
void (*menu_replay_start_seen)(void);
void (*menu_replay_start_covered)(void);
int (*menu_replay_start_unseen)(void);

#define TABS 3
static const char *const s_tab_word[TABS] = {"ALL", "RACES", "PRACTICE"};

#define PX0 64.0f
#define PY0 214.0f
#define PY1 994.0f
#define LIST_Y0 (PY0 + 12.0f)
#define LIST_Y1 (PY1 - 12.0f)
#define ROW_H 84.0f            /* a replay: two lines */
#define HEAD_H 52.0f           /* a group's heading */
#define TAB_Y 160.0f
#define HINT_Y 1030.0f
#define T_QUICK 0.12f
#define T_STANDARD 0.20f
#define HOLD_S 0.8f            /* Y held this long deletes */
#define WELL 0x171917FFu
#define RAISED 0x232623FFu
#define LINE 0x2A2E2AFFu
#define DANGER 0xFF4D4DFFu
#define WARN 0xFF9F1AFFu
/* tuned (menu-tune.txt replays.panel): the list's width at most, the share of the picture's width it ends before at
 * most; the results' panel from the list's end to the picture's right edge less a margin */
static float s_panel[3] = {1010.0f, 0.56f, 64.0f};
static float s_px1 = PX0 + 1010.0f, s_dx0, s_dx1, s_W;

enum {
    HT_TAB = 0x3C00,      /* + tab */
    HT_LR = 0x3C10,       /* + 0 L, 1 R */
    HT_HINT = 0x3C20,     /* + slot */
    HT_PANEL = 0x3C30,
    /* + line: a replay's row. A range of its own far above every page's (README "Pointer item ranges"): the list has no
     * cap, and rows at 0x4000.. ran into the question's ids and, from line 2048, the pause menu's (no pointer there) */
    HT_ROW = 0x100000,
    HT_END = HT_ROW + 0x100000
};
static int owns(int id) { return (id >= HT_TAB && id <= HT_PANEL) || (id >= HT_ROW && id < HT_END); }
#define HINTS 6

typedef struct {
    int row;              /* the view's row (-1: a group's heading) */
    int count;            /* a heading: its rows */
    float y;              /* its top in the list (from 0) */
    float h;
} line_t;

static struct {
    menu_replays_view v;
    int tab, tab_from;
    double now, t_tab, t_focus, t_scroll;
    line_t *line;
    int lines, cap;
    int tab_count[TABS];
    int focus;            /* the line chosen (a replay's), -1 none */
    float focus_from, focus_to;   /* its top, gliding */
    float top_from, top_to;       /* the list's scroll, gliding */
    float content;        /* the list's height */
    char focus_path[520]; /* the chosen replay, kept over a new list */
    char played[520];
    uint32_t built;       /* the view's version the lines are of */
    int built_tab;
    char gone[520];       /* deleted: left out until the next list */
    /* the chosen replay's results */
    char res_path[520];
    mr_result res[MR_RESULTS];
    int res_n;
    /* rename: a field of menu_ui.h (the keyboard's, and the pads' on-screen keyboard) */
    int editing;
    mui_field name;
    mui_osk osk;
    /* delete: Y held */
    mui_hold hold;
    int y_held;
    double hold_t;
    int asked_play;       /* A taken: the replay is on its way (the menu hides when it starts) */
    double asked_at;
    int start_on;         /* the page shows the replay asked as starting (starting()), since t_start */
    double t_start;
    /* the pointer */
    int click;
    uint32_t click_btn;
    float px, py, wheel;
    int pvalid, pheld, pwas;
    uint32_t hint_btn[HINTS];
    float appear;
    mui_bar bar;                      /* the list's scroll bar (menu_ui.h) */
} R = {.focus = -1};

int opt_reduced(void);
static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float ease(float x)   /* EaseOut, cubic-bezier(.2, .8, .2, 1) (MT.ease_d) */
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
    return from + (to - from) * ease((float)((R.now - t0) / len));
}
static uint32_t with_a(uint32_t c, float a)
{
    return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFFu) * clamp01(a) + 0.5f);
}
static const mr_row *row_of(int line)
{
    return line >= 0 && line < R.lines && R.line[line].row >= 0 && R.line[line].row < R.v.count ? &R.v.rows[R.line[line].row] : NULL;
}
static int shows(int tab, const mr_row *r) { return tab == 0 || (tab == 1 ? !r->practice : r->practice); }

/* ---- the lines: the tab's replays in their groups by date (ReplaysViewModel.Show) ---- */
static void lines_build(void)
{
    R.lines = 0;
    for (int t = 0; t < TABS; t++)
        R.tab_count[t] = 0;
    int last_order = -1, head = -1;
    float y = 0;
    for (int i = 0; i < R.v.count; i++) {
        const mr_row *r = &R.v.rows[i];
        if (R.gone[0] && !strcmp(r->path, R.gone))
            continue;
        for (int t = 0; t < TABS; t++)
            R.tab_count[t] += shows(t, r);
        if (!shows(R.tab, r))
            continue;
        if (R.lines + 2 > R.cap) {
            const int cap = R.cap ? R.cap * 2 : 256;
            line_t *n = realloc(R.line, sizeof *n * (size_t)cap);
            if (!n)
                break;
            R.line = n, R.cap = cap;
        }
        if (r->group_order != last_order) {
            last_order = r->group_order, head = R.lines;
            R.line[R.lines++] = (line_t){-1, 0, y, HEAD_H};
            y += HEAD_H;
        }
        R.line[head].count++;
        R.line[R.lines++] = (line_t){i, 0, y, ROW_H};
        y += ROW_H;
    }
    R.content = y;
    R.built = R.v.version, R.built_tab = R.tab;
}
static int line_of_path(const char *path)
{
    for (int i = 0; i < R.lines; i++)
        if (R.line[i].row >= 0 && !strcmp(R.v.rows[R.line[i].row].path, path))
            return i;
    return -1;
}
static int first_row(void)
{
    for (int i = 0; i < R.lines; i++)
        if (R.line[i].row >= 0)
            return i;
    return -1;
}
static float top_now(void) { return glide(R.top_from, R.top_to, R.t_scroll, T_QUICK); }
static void scroll_to(float top)
{
    const float room = LIST_Y1 - LIST_Y0, most = R.content > room ? R.content - room : 0;
    top = top < 0 ? 0 : top > most ? most : top;
    if (top == R.top_to)
        return;
    R.top_from = top_now(), R.top_to = top, R.t_scroll = R.now;
}
/* the scroll bar's asks (menu_ui.h mui_bar, in 1080ths): a drag there at once, a page as the list's glide, the wheel's
 * turns a row a notch (as the wheel's) */
static void bar_take(void)
{
    float at, turns;
    const int a = mui_bar_take(&R.bar, &at, &turns);
    const float room = LIST_Y1 - LIST_Y0, most = R.content > room ? R.content - room : 0;
    if (a & MUI_BAR_DRAG)
        R.top_from = R.top_to = at < 0 ? 0 : at > most ? most : at, R.t_scroll = R.now;
    else if (a & MUI_BAR_PAGE)
        scroll_to(at);
    if (a & MUI_BAR_WHEEL)
        scroll_to(R.top_to - turns * ROW_H);
}
static void results_take(void)
{
    const mr_row *r = row_of(R.focus);
    if (!r) {
        R.res_n = 0, R.res_path[0] = 0;
        return;
    }
    if (!strcmp(r->path, R.res_path))
        return;
    snprintf(R.res_path, sizeof R.res_path, "%s", r->path);
    R.res_n = menu_replays_results ? menu_replays_results(r->path, R.res, MR_RESULTS) : 0;
}
static void focus_set(int line, int glide_it)
{
    if (line < 0 || line >= R.lines || R.line[line].row < 0)
        return;
    const float y = R.line[line].y;
    if (line != R.focus || R.focus_to != y) {
        R.focus_from = glide_it && R.focus >= 0 ? glide(R.focus_from, R.focus_to, R.t_focus, T_QUICK) : y;
        R.focus = line, R.focus_to = y, R.t_focus = R.now;
    }
    snprintf(R.focus_path, sizeof R.focus_path, "%s", R.v.rows[R.line[line].row].path);
    /* in view: the row whole, and its group's heading above the first row of a group */
    const float room = LIST_Y1 - LIST_Y0;
    const float above = line > 0 && R.line[line - 1].row < 0 ? HEAD_H : 0;
    if (y - above < R.top_to)
        scroll_to(y - above);
    else if (y + ROW_H > R.top_to + room)
        scroll_to(y + ROW_H - room);
    R.y_held = 0, R.hold.amount = 0;
    results_take();
}
/* the next replay's line from `line` by `step` rows (headings passed over), held at the ends */
static int step_rows(int line, int step)
{
    int at = line, left = step < 0 ? -step : step;
    const int d = step < 0 ? -1 : 1;
    for (int i = line + d; i >= 0 && i < R.lines && left > 0; i += d)
        if (R.line[i].row >= 0)
            at = i, left--;
    return at;
}
static int rows_a_page(void) { return (int)((LIST_Y1 - LIST_Y0) / ROW_H) - 1; }
static void refresh(void)
{
    if (!menu_replays_get)
        return;
    menu_replays_get(&R.v);
    if (R.v.version == R.built && R.tab == R.built_tab)
        return;
    if (R.v.version != R.built)
        R.gone[0] = 0, R.res_path[0] = 0;
    lines_build();
    int at = R.focus_path[0] ? line_of_path(R.focus_path) : -1;
    const char *test = getenv("MENU_REPLAYS_FOCUS");   /* a test's: the row of this file's name chosen (without .fzrp) */
    for (int i = 0; at < 0 && test && *test && i < R.lines; i++)
        if (R.line[i].row >= 0 && !strcmp(R.v.rows[R.line[i].row].file, test))
            at = i;
    if (at < 0)
        at = first_row();
    R.focus = -1;
    focus_set(at, 0);
    if (at < 0)
        R.res_n = 0, R.res_path[0] = 0;
}
static void tab_set(int t)
{
    t = (t + TABS) % TABS;
    if (t == R.tab)
        return;
    R.tab_from = R.tab, R.tab = t, R.t_tab = R.now;
    R.focus_path[0] = 0;
    R.top_from = R.top_to = 0, R.t_scroll = R.now;
    refresh();
}

/* ---- rename (menu_ui.h): the keyboard types into the field at once; the pads' keyboard opens with it ---- */
static void edit_begin(int pad)
{
    const mr_row *r = row_of(R.focus);
    if (!r)
        return;
    R.editing = 1;
    mui_field_init(&R.name, MUI_FIELD_PLAIN, 100, NULL);
    mui_field_set(&R.name, r->file);
    mui_focus(&R.name);
    if (pad)
        mui_osk_open(&R.osk, R.now);
}
static void edit_end(int keep)
{
    R.editing = 0;
    mui_osk_close(&R.osk);
    if (mui_focused() == &R.name)
        mui_focus(NULL);
    const mr_row *r = row_of(R.focus);
    char t[MUI_FIELD_BYTES];
    mui_field_trimmed(&R.name, t);
    if (keep && r && t[0] && strcmp(t, r->file) && menu_replays_act) {
        menu_replays_act(MR_RENAME, r->path, t);
        /* the row is found again by its new name once the list comes back */
        char dir[520];
        snprintf(dir, sizeof dir, "%s", r->path);
        char *slash = strrchr(dir, '/'), *back = strrchr(dir, '\\');
        char *cut = back > slash ? back : slash;
        if (cut) {
            cut[1] = 0;
            snprintf(R.focus_path, sizeof R.focus_path, "%s%s.fzrp", dir, t);
        }
    }
}

void mr_enter(double now, const char *focus_path)
{
    R.now = now;
    if (R.editing)
        edit_end(0);
    R.click = 0, R.asked_play = 0, R.y_held = 0, R.hold.amount = 0, R.hold.done = 0;
    R.start_on = 0, R.t_start = now - 1;
    R.t_tab = now - 1, R.tab_from = R.tab;
    R.top_from = R.top_to = 0, R.t_scroll = now;
    snprintf(R.focus_path, sizeof R.focus_path, "%s", focus_path ? focus_path : "");
    R.built = (uint32_t)-1, R.focus = -1;
    if (menu_replays_act)
        menu_replays_act(MR_READ, "", "");   /* (the list shown meanwhile is the last one read) */
    refresh();
    if (focus_path && focus_path[0] && R.focus >= 0) {   /* back from a replay: its row in view at once */
        const float room = LIST_Y1 - LIST_Y0, y = R.line[R.focus].y;
        R.top_to = R.top_from = y + ROW_H > room ? y + ROW_H - room : 0;
        scroll_to(R.top_to);
    }
}
const char *mr_played(void) { return R.played; }
int mr_typing(void) { return R.editing; }
void mr_tune(void)
{
    menu_tune_float("replays.panel", s_panel, 3, 0, 0,
                    "Replays' list: width at most (1080ths), the share of the picture's width it ends before, the results' panel's right margin");
}

/* the replay asked is on its way (menu_replays.h): 1 it readies itself behind the demo, which is still shown under the
 * page (Back lets it go); 2 the picture is kept for its fade (two or three frames: nothing is taken) */
static int starting(void)
{
    const int st = menu_replay_start ? menu_replay_start() : MR_START_NONE;
    return st == MR_START_READYING ? 1 : st == MR_START_HELD ? 2 : 0;
}
static void play(void)
{
    const mr_row *r = row_of(R.focus);
    if (!r || R.asked_play || !menu_replays_act)
        return;
    char course[64];
    snprintf(course, sizeof course, "%s%s%s", r->venue, r->venue[0] ? ": " : "", r->track);
    snprintf(R.played, sizeof R.played, "%s", r->path);
    R.asked_play = 1, R.asked_at = R.now;
    menu_replays_act(MR_PLAY, r->path, course);
    if (menu_replay_start && !starting())
        R.asked_play = 0;   /* (not taken: another race is on its way; the program's line says so) */
}

static void click(int it, uint32_t btn);
int mr_update(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    const double dt = now - R.now;
    R.now = now;
    refresh();
    if (R.asked_play && now - R.asked_at > 3.0 && !starting())
        R.asked_play = 0;   /* (the race path said no: its line is the page's notice) */
    if (starting()) {
        /* the replay asked readies itself behind the demo: the page waits with it. Back (B, the right button, the
         * hint) lets it go and the page stays; nothing else is taken, and nothing at all once its picture is kept */
        const int hint_back = R.click >= HT_HINT && R.click < HT_HINT + HINTS && (R.hint_btn[R.click - HT_HINT] & MENU_BTN_BACK);
        R.click = 0, R.wheel = 0, R.y_held = 0, R.pwas = R.pheld;
        if (starting() == 1 && ((pr & MENU_BTN_BACK) || hint_back) && menu_replays_act) {
            menu_replays_act(MR_CANCEL, R.played, "");
            if (!starting())
                R.asked_play = 0;
        }
        return GUI_STAY;
    }
    if (R.editing) {
        const float px = mui_from_efb_x(R.px), py = mui_from_efb_y(R.py);
        const int pressed = R.pvalid && R.pheld && !R.pwas;
        int over = 0;
        if (R.pvalid) {
            over = mui_osk_pointer(&R.osk, &R.name, px, py, pressed, now);
            over |= mui_field_pointer(&R.name, px, py, pressed, R.pheld, now);
        }
        R.pwas = R.pheld;
        if (R.osk.open)
            mui_osk_input(&R.osk, &R.name, held, pr, now);
        else if (pr & MENU_BTN_OK)
            mui_osk_open(&R.osk, now);
        else if (pr & MENU_BTN_BACK)
            R.name.event = MUI_CANCEL;
        const int e = mui_field_take(&R.name);
        if (e == MUI_SENT)
            edit_end(1);
        else if (e == MUI_CANCEL)
            edit_end(0);
        else if (R.click >= HT_HINT && R.click < HT_HINT + HINTS && !(R.click_btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT))) {
            /* a hint clicked acts as its button: Cancel lets the name go, Keyboard opens the keyboard, Done keeps it */
            const uint32_t b = R.hint_btn[R.click - HT_HINT];
            if (b & MENU_BTN_BACK)
                edit_end(0);
            else if (b & MENU_BTN_OK)
                mui_osk_open(&R.osk, now);
            else
                edit_end(1);
        } else if (R.click && !over && R.click != HT_ROW + R.focus && !(R.click_btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT)))
            edit_end(1);   /* a click off the field and the keyboard: done (a wheel notch is no click) */
        R.click = 0;
        return GUI_STAY;
    }
    R.pwas = R.pheld;
    /* Y held: the delete fills; let go before it is full, it drains */
    if (!(held & MENU_BTN_Y))
        R.y_held = 0;
    else if (pr & MENU_BTN_Y)
        R.y_held = 1;
    /* ... or the pointer held down on its hint (as Create's Remove: hold_remove there) */
    const int ptr = R.pvalid && R.pheld && R.hint_btn[2] == MENU_BTN_Y && menu_gx_hit(R.px, R.py, NULL, NULL) == HT_HINT + 2;
    if (mui_hold_update(&R.hold, (R.y_held || ptr) && R.focus >= 0, dt > 0 && dt < 0.25 ? dt : 1.0 / 60.0, HOLD_S, 0.25f)) {
        const mr_row *r = row_of(R.focus);
        if (r && menu_replays_act) {
            snprintf(R.gone, sizeof R.gone, "%s", r->path);
            const int next = step_rows(R.focus, 1) != R.focus ? step_rows(R.focus, 1) : step_rows(R.focus, -1);
            const mr_row *n = next != R.focus ? row_of(next) : NULL;
            char keep[520];
            snprintf(keep, sizeof keep, "%s", n ? n->path : "");
            menu_replays_act(MR_DELETE, r->path, "");
            /* the row goes at once (and its group's heading with its last row); the list read after the delete follows */
            lines_build();
            snprintf(R.focus_path, sizeof R.focus_path, "%s", keep);
            const int at = keep[0] ? line_of_path(keep) : first_row();
            R.focus = -1, R.res_path[0] = 0;
            focus_set(at, 0);
            if (at < 0)
                R.res_n = 0;
            scroll_to(R.top_to);
        }
        R.y_held = 0;
    }
    if (R.click) {
        const int it = R.click;
        const uint32_t b = R.click_btn;
        R.click = 0;
        click(it, b);
        return GUI_STAY;
    }
    if (R.wheel != 0) {
        scroll_to(R.top_to - R.wheel * ROW_H);
        R.wheel = 0;
    }
    if (pr & MENU_BTN_BACK)
        return GUI_LEAVE;
    const uint32_t step = pr | (repeat & (MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_LEFT | MENU_BTN_RIGHT));
    if (pr & MENU_BTN_L)
        tab_set(R.tab - 1);
    else if (pr & MENU_BTN_R)
        tab_set(R.tab + 1);
    else if (R.focus >= 0 && (step & MENU_BTN_UP))
        focus_set(step_rows(R.focus, -1), 1);
    else if (R.focus >= 0 && (step & MENU_BTN_DOWN))
        focus_set(step_rows(R.focus, 1), 1);
    else if (R.focus >= 0 && (step & MENU_BTN_LEFT))
        focus_set(step_rows(R.focus, -rows_a_page()), 1);
    else if (R.focus >= 0 && (step & MENU_BTN_RIGHT))
        focus_set(step_rows(R.focus, rows_a_page()), 1);
    else if (R.focus >= 0 && (pr & MENU_BTN_OK))
        play();
    else if (R.focus >= 0 && (pr & MENU_BTN_X))
        edit_begin(1);
    else if (R.focus >= 0 && (pr & MENU_BTN_Z) && menu_replays_act)
        menu_replays_act(MR_SHOW, row_of(R.focus)->path, "");
    return GUI_STAY;
}

/* ---- the pointer ---- */
static void click(int it, uint32_t btn)
{
    if (btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) {   /* the wheel: the list scrolls (up: RIGHT) */
        scroll_to(R.top_to + ((btn & MENU_BTN_RIGHT) ? -ROW_H : ROW_H));
        return;
    }
    if (it >= HT_TAB && it < HT_TAB + TABS)
        tab_set(it - HT_TAB);
    else if (it == HT_LR || it == HT_LR + 1)
        tab_set(R.tab + (it == HT_LR ? -1 : 1));
    else if (it >= HT_HINT && it < HT_HINT + HINTS) {
        const uint32_t b = R.hint_btn[it - HT_HINT];
        if (b & MENU_BTN_BACK)
            R.click = -1;   /* (menu.c reads mr_leave_asked) */
        else if (b & MENU_BTN_OK)
            play();
        else if (b & MENU_BTN_X)
            edit_begin(0);
        else if ((b & MENU_BTN_Z) && R.focus >= 0 && menu_replays_act)
            menu_replays_act(MR_SHOW, row_of(R.focus)->path, "");
        else if (b & MENU_BTN_R)
            tab_set(R.tab + 1);
    } else if (it >= HT_ROW && it < HT_END) {
        const int line = it - HT_ROW;
        if (line == R.focus)
            play();          /* a click on the chosen row plays it */
        else
            focus_set(line, 1);
    }
}
int mr_leave_asked(void)
{
    if (R.click != -1)
        return 0;
    R.click = 0;
    return 1;
}
int mr_pointer_at(float x, float y, int *look)
{
    *look = 0;
    float u, v;
    const int id = menu_gx_hit(x, y, &u, &v);
    if (!owns(id))
        return -1;
    if (id == HT_PANEL)
        return id;   /* (the plain pointer: the wheel only) */
    *look = 1;
    return id;
}
int mr_hover(int it, int apply)
{
    if (it == HT_TAB + R.tab)
        return 1;                                          /* (the chosen tab shows its plate: no tone) */
    if (it < HT_ROW || it >= HT_END || it - HT_ROW >= R.lines || R.line[it - HT_ROW].row < 0)
        return 0;
    if (apply && it - HT_ROW != R.focus && !R.editing && !starting())   /* (a replay starting: its row stays the chosen one) */
        focus_set(it - HT_ROW, 1);
    return 1;
}
void mr_click(int item, uint32_t button)
{
    if (owns(item))
        R.click = item, R.click_btn = button;
}
void mr_pointer(float x, float y, int valid, int held, float wheel)
{
    R.px = x, R.py = y, R.pvalid = valid;
    R.pheld = held & 1;
    R.wheel += wheel;
}

/* ---- drawing ---- */
static void lr_disc(float x, float y, int r, int id, float a)
{
    const unsigned act = r ? MENU_BTN_R : MENU_BTN_L;
    const float cap = menu_label_cap(MENU_DISPLAY, 34);
    menu_button_glyph(act, x - menu_button_glyph_width(act, cap) / 2, y, cap, a);
    m2_hit(id, x - 30, y - 30, x + 30, y + 30);
    mt_node(r ? "next" : "prev", MT_BUTTON, r ? "R" : "L", id, 0, NULL);   /* (as Options' tabs' L and R) */
}
static void draw_tabs(float a)
{
    const float size = 34, pad = 16, gap = 6, nsize = 28;
    float x = PX0 + 56, px[TABS], pw[TABS], ww[TABS];
    char n[TABS][16];
    static const char *const keys[TABS] = {"all", "races", "practice"};
    mt_push("tabs", MT_LIST, NULL, 0, 0);
    lr_disc(PX0 + 22, TAB_Y, 0, HT_LR, a);
    for (int t = 0; t < TABS; t++) {
        snprintf(n[t], sizeof n[t], "%d", R.tab_count[t]);
        ww[t] = m2_tw(MENU_DISPLAY, s_tab_word[t], size);
        pw[t] = ww[t] + 12 + m2_tw(MENU_UI, n[t], nsize) + 2 * pad;
        px[t] = x, x += pw[t] + gap;
    }
    const float k = glide(0, 1, R.t_tab, T_STANDARD);
    const float plx = px[R.tab_from] + (px[R.tab] - px[R.tab_from]) * k;
    const float plw = pw[R.tab_from] + (pw[R.tab] - pw[R.tab_from]) * k;
    m2_group(0, 1, a);
    m2_plate(plx, TAB_Y, plw, 54, TC(MENU_ACCENT));
    for (int t = 0; t < TABS; t++) {
        const int on = t == R.tab;
        m2_tx(px[t] + pad, TAB_Y, MENU_DISPLAY, s_tab_word[t], size, 0, on ? TC(MENU_BLACK) : TC(MENU_WHITE));
        m2_tx(px[t] + pad + ww[t] + 12, TAB_Y + 1, MENU_UI, n[t], nsize, 0, on ? TC(MENU_BLACK) : TC(MENU_DIM));
        m2_hit(HT_TAB + t, px[t] - gap / 2, TAB_Y - 30, px[t] + pw[t] + gap / 2, TAB_Y + 30);
        m2_hit_look_plate(HT_TAB + t, px[t], TAB_Y, pw[t], 54);   /* (the tone: the plate's shape where it would stand) */
        mt_node(keys[t], MT_TAB, s_tab_word[t], HT_TAB + t, MT_IF(on, MT_SELECTED), n[t]);   /* (its value its count) */
    }
    lr_disc(x + 22, TAB_Y, 1, HT_LR + 1, a);
    mt_pop();
}
/* a text cut to `room` with dots at its end */
static void fit(char *s, float room, int face, float size)
{
    if (m2_tw(face, s, size) <= room)
        return;
    size_t n = strlen(s);
    while (n > 0) {
        while (n > 0 && ((unsigned char)s[n - 1] & 0xC0) == 0x80)   /* (whole UTF-8 characters) */
            n--;
        if (n > 0)
            n--;
        char t[300];
        snprintf(t, sizeof t, "%.*s...", (int)n, s);
        if (m2_tw(face, t, size) <= room || n == 0) {
            snprintf(s, 300, "%s", t);
            return;
        }
    }
}
/* the fitted texts kept (a text, its room, its size and face): a page's texts change only with a new list or a new
 * picture width, while measuring them each picture cost as much as drawing them */
#define FIT_KEPT 256
typedef struct fit_kept { char src[160], out[164]; float room, size; int face; } fit_kept;
static fit_kept s_fit[FIT_KEPT];
static void text_fit(float x, float y, int face, const char *s, float size, int align, uint32_t c, float room)
{
    char t[300];
    const size_t n = strlen(s);
    if (n >= sizeof s_fit[0].src) {
        snprintf(t, sizeof t, "%s", s);
        fit(t, room, face, size);
        m2_tx(x, y, face, t, size, align, c);
        return;
    }
    uint32_t h = 2166136261u ^ (uint32_t)face;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 16777619u;
    h = (h ^ (uint32_t)(room * 4) ^ (uint32_t)(size * 64) << 16) * 16777619u;
    fit_kept *k = &s_fit[h % FIT_KEPT];
    if (k->room != room || k->size != size || k->face != face || strcmp(k->src, s) != 0) {
        snprintf(t, sizeof t, "%s", s);
        fit(t, room, face, size);
        memcpy(k->src, s, n + 1);
        snprintf(k->out, sizeof k->out, "%s", t);
        k->room = room, k->size = size, k->face = face;
    }
    m2_tx(x, y, face, k->out, size, align, c);
}
static uint32_t paint(uint32_t rgb) { return rgb << 8 | 0xFFu; }

/* a replay's row: the course | the racer | the result | when */
static void draw_row(int line, float y, float a)
{
    const mr_row *r = row_of(line);
    const int focused = line == R.focus;
    const float x0 = PX0 + 40, x1 = s_px1 - 40, w = x1 - x0;
    const float cx = x0, rx = x0 + w * 0.44f, px = x0 + w * 0.70f;
    const float y1 = y + ROW_H * 0.36f, y2 = y + ROW_H * 0.70f;
    m2_group(0, 1, a);
    if (R.editing && focused) {   /* the file's name being typed over the course */
        mui_field_draw(&R.name, cx - 8, y + 12, x1, y + ROW_H - 12, 32, 1, R.now);
        m2_hit(HT_ROW + line, PX0 + 16, y, s_px1 - 30, y + ROW_H);
        if (MT_ON) {   /* (the row by its file's name, its field being typed: replays/list/NAME/name) */
            mt_push_(mt_kid("", r->file), MT_ROW, r->track, HT_ROW + line, MT_FOCUSED | MT_SELECTED | MT_EDITING);
            mt_node_("name", MT_FIELD, NULL, 0, MT_FOCUSED | MT_EDITING, mui_field_text(&R.name));
            m2_tree_rect(cx - 8, y + 12, x1, y + ROW_H - 12);
            mt_pop_();
        }
        return;
    }
    text_fit(cx, y1, MENU_UI, r->track, 34, 0, TC(MENU_WHITE), rx - cx - 20);
    text_fit(cx, y2, MENU_UI, r->under, 26, 0, TC(MENU_DIM), rx - cx - 20);
    if (r->colour_set)
        m2_disc(rx + 7, y1, 7, with_a(paint(r->colour), a));
    text_fit(rx + (r->colour_set ? 24 : 0), y1, MENU_UI, r->racer, 30, 0, TC(MENU_WHITE), px - rx - 40);
    text_fit(rx, y2, MENU_UI, r->machine, 26, 0, TC(MENU_DIM), px - rx - 20);
    if (r->practice) {
        m2_tx(px, y1, MENU_UI, "Practice", 30, 0, TC(MENU_WHITE));
        m2_tx(px, y2, MENU_UI, r->time, 26, 0, TC(MENU_DIM));
    } else if (r->unfinished)   /* (no results: the recording ends before the race did) */
        m2_tx(px, y1, MENU_UI, "Unfinished", 30, 0, TC(MENU_WHITE));
    else if (r->place[0]) {
        const uint32_t pc = r->out ? DANGER : TC(MENU_WHITE);
        m2_tx(px, y1 + 2, MENU_DISPLAY, r->place, 40, 0, pc);
        if (!r->out)
            m2_tx(px + m2_tw(MENU_DISPLAY, r->place, 40) + 10, y1 + 4, MENU_UI, r->of, 24, 0, TC(MENU_DIM));
        m2_tx(px, y2, MENU_UI, r->time, 26, 0, r->dq ? WARN : TC(MENU_DIM));
    }
    if (focused && R.start_on)   /* (the replay asked is starting: said where the row's time was) */
        m2_tx(x1, y1, MENU_UI, "Starting", 26, 1, TC(MENU_ACCENT));
    else
        m2_tx(x1, y1, MENU_UI, r->when, 26, 1, focused ? TC(MENU_WHITE) : TC(MENU_DIM));
    m2_hit(HT_ROW + line, PX0 + 16, y, s_px1 - 30, y + ROW_H);
    /* the driver's tree: a replay by its file's name (the key rule's "a replay by its file's key"), its course as its
     * label, its result as drawn (a place, Practice or Unfinished) its value; busy while it starts */
    mt_node(mt_kid("", r->file), MT_ROW, r->track, HT_ROW + line,
            MT_IF(focused, MT_FOCUSED | MT_SELECTED) | MT_IF(focused && R.start_on, MT_BUSY),
            r->practice ? "Practice" : r->unfinished ? "Unfinished" : r->place[0] ? r->place : NULL);
}
static void draw_head(int line, float y, float a)
{
    const mr_row *first = row_of(line + 1);
    if (!first)
        return;
    char t[48], n[16];
    snprintf(t, sizeof t, "%s", first->group);
    for (char *p = t; *p; p++)
        if (*p >= 'a' && *p <= 'z')
            *p = (char)(*p - 32);
    snprintf(n, sizeof n, "%d", R.line[line].count);
    m2_group(0, 1, a);
    const float yy = y + HEAD_H - 18;
    m2_tx(PX0 + 40, yy, MENU_DISPLAY, t, 28, 0, TC(MENU_DIM));
    m2_tx(PX0 + 40 + m2_tw(MENU_DISPLAY, t, 28) + 14, yy + 1, MENU_UI, n, 24, 0, TC(MENU_FAINT));
    if (MT_ON) {   /* (a date group's heading by its order, its words, its count) */
        mt_node_(mt_k("group%d", first->group_order), MT_TEXT, t, 0, 0, n);
        m2_tree_rect(PX0 + 40, y, s_px1 - 30, y + HEAD_H);
    }
}

/* the chosen replay's race: its track, its words, its results, its file */
static void draw_details(float a)
{
    const mr_row *r = row_of(R.focus);
    if (!r || s_dx1 - s_dx0 < 320)
        return;
    const float x0 = s_dx0 + 32, x1 = s_dx1 - 32;
    m2_group(0, 1, a);
    char title[64];   /* (the display face has capitals only, as the tabs' words) */
    size_t k = 0;
    for (; r->track[k] && k + 1 < sizeof title; k++)
        title[k] = r->track[k] >= 'a' && r->track[k] <= 'z' ? (char)(r->track[k] - 32) : r->track[k];
    title[k] = 0;
    text_fit(x0, PY0 + 50, MENU_DISPLAY, title, 50, 0, TC(MENU_WHITE), x1 - x0);
    if (MT_ON) {   /* (the driver's tree: the chosen replay's race, its results by place) */
        mt_push_("details", MT_PANEL, title, 0, 0);
        m2_tree_rect(s_dx0, PY0, s_dx1, PY1);
        mt_node_("under", MT_TEXT, NULL, 0, 0, r->under);
        mt_push_("results", MT_LIST, NULL, 0, 0);
    }
    text_fit(x0, PY0 + 96, MENU_UI, r->under, 28, 0, TC(MENU_DIM), x1 - x0);
    float y = PY0 + 140;
    m2_line(x0 - 8, y, x1 + 8, y, 2, LINE);
    y += 12;
    const float lh = 38, place_w = 64, time_x = x1, best_x = x1 - 150;
    /* the columns a narrow panel (a 4:3 picture) gives up so the racer's name keeps NAME_MIN: the machine's first
     * (narrower, down to 100, then none), then the best lap's */
    const float NAME_MIN = 180, nx = x0 + place_w + 24, best_w = m2_tw(MENU_UI, "0'00\"000", 22);
    float mach_w = fminf(190, best_x - best_w - 24 - 16 - nx - NAME_MIN);
    if (mach_w < 100)
        mach_w = 0;
    const int best_on = mach_w > 0 || best_x - best_w - 24 - nx >= NAME_MIN;
    const float mx = best_on ? best_x - best_w - 24 - mach_w : time_x - m2_tw(MENU_UI, "00'00\"000", 26) - 24;
    const int room = (int)((PY1 - 130 - y) / lh);
    /* the lines that fit; the recorder's own in the last place when it is further down */
    int own = -1;
    for (int i = 0; i < R.res_n; i++)
        if (R.res[i].focused)
            own = i;
    const int shown = R.res_n < room ? R.res_n : room;
    for (int k = 0; k < shown; k++) {
        const int i = (own >= shown && k == shown - 1) ? own : k;
        const mr_result *x = &R.res[i];
        const float ly = y + lh * (k + 0.5f);
        if (x->focused)
            m2_rrect(x0 - 12, ly - lh / 2 + 2, x1 + 12, ly + lh / 2 - 2, 6, RAISED);
        m2_tx(x0, ly, MENU_UI, x->place, 26, 0, x->focused ? TC(MENU_WHITE) : TC(MENU_DIM));
        if (!(x->colour >> 24))
            m2_disc(x0 + place_w + 6, ly, 6, paint(x->colour & 0xFFFFFFu));
        text_fit(nx, ly, MENU_UI, x->name, 26, 0, TC(MENU_WHITE), mx - nx - 16);
        if (mach_w > 0)
            text_fit(mx, ly, MENU_UI, x->machine, 22, 0, TC(MENU_FAINT), mach_w);
        if (best_on && !x->dq)   /* (a racer with no finish: the word alone, no lap time beside it) */
            m2_tx(best_x, ly, MENU_UI, x->best, 22, 1, TC(MENU_FAINT));
        m2_tx(time_x, ly, MENU_UI, x->time, 26, 1, x->out ? DANGER : x->dq ? WARN : TC(MENU_WHITE));
        if (MT_ON) {   /* (a result by its place in the race, from 1: its racer, its time) */
            mt_node_(mt_k("%d", i + 1), MT_ITEM, x->name, 0, MT_IF(x->focused, MT_SELECTED) | MT_IF(x->out, MT_DISABLED), x->time);
            m2_tree_rect(x0 - 12, ly - lh / 2 + 2, x1 + 12, ly + lh / 2 - 2);
        }
    }
    mt_list(R.res_n, 0);
    mt_pop();
    if (R.res_n == 0 && r->unfinished) {
        text_fit(x0, y + 30, MENU_UI, "Unfinished: the recording stops before the race's end, so it has no results", 26, 0,
                 TC(MENU_DIM), x1 - x0);
        text_fit(x0, y + 74, MENU_UI, r->players, 28, 0, TC(MENU_WHITE), x1 - x0);
    } else if (R.res_n == 0)
        text_fit(x0, y + 30, MENU_UI, r->players, 28, 0, TC(MENU_WHITE), x1 - x0);
    /* the file: its name, its length */
    char len[48];
    snprintf(len, sizeof len, "%u'%02u\"", r->length_s / 60, r->length_s % 60);
    m2_line(x0 - 8, PY1 - 100, x1 + 8, PY1 - 100, 2, LINE);
    text_fit(x0, PY1 - 62, MENU_UI, r->file, 26, 0, TC(MENU_DIM), x1 - x0 - m2_tw(MENU_UI, len, 26) - 24);
    m2_tx(x1, PY1 - 62, MENU_UI, len, 26, 1, TC(MENU_DIM));
    m2_tx(x0, PY1 - 28, MENU_UI, r->when, 22, 0, TC(MENU_FAINT));
    mt_node("file", MT_TEXT, r->file, 0, 0, len);
    mt_pop();
}

/* a control's hint: the button's glyph, then its word (Options' hint) */
static void hint(float *x, int right, unsigned action, const char *word, uint32_t btn, int slot, float a, float fill)
{
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);
    const float h = 52, kw = menu_button_glyph_width(action, cap), ww = m2_tw(MENU_UI, word, 30);
    const float total = kw + gap + ww, x0 = right ? *x - total : *x, y = HINT_Y;
    m2_group(0, 1, a);
    if (fill > 0.004f) {   /* a hold's plate fills under its word (B LEAVE's in the lobby) */
        m2_rrect(x0 - 10, y - h / 2, x0 + total + 10, y + h / 2, 8, with_a(RAISED, a));
        m2_rrect(x0 - 10, y - h / 2, x0 - 10 + (total + 20) * clamp01(fill), y + h / 2, 8, with_a(DANGER, a));
    }
    menu_button_glyph(action, x0, y, cap, a);
    m2_tx(x0 + kw + gap, y, MENU_UI, word, 30, 0, TC(MENU_WHITE));
    R.hint_btn[slot] = btn;
    if (btn)   /* (a hint with no action takes no click: the pointer passes through it) */
        m2_hit(HT_HINT + slot, x0 - 6, y - h / 2 - 6, x0 + total + 6, y + h / 2 + 6);
    if (MT_ON) {   /* (a hold's fill: busy) */
        mt_node_(menu_hint_key(action), MT_BUTTON, word, btn ? HT_HINT + slot : 0, MT_IF(fill > 0.004f, MT_BUSY), NULL);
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
    for (int i = 0; i < HINTS; i++)
        R.hint_btn[i] = 0;
    if (R.editing) {
        hint(&x, 0, MENU_BTN_OK, R.osk.open ? "Type" : "Keyboard", MENU_BTN_OK, 0, a, 0);
        if (!R.osk.open)
            hint(&x, 0, MENU_BTN_BACK, "Cancel", MENU_BTN_BACK, 1, a, 0);
        float xr = s_W - 52;
        if (R.osk.open)
            hint(&xr, 1, MENU_BTN_START, "Done", 0, 2, a, 0);
        return;
    }
    if (R.start_on) {   /* a replay asked is starting: Back alone, which lets it go */
        hint(&x, 0, MENU_BTN_BACK, "Cancel", MENU_BTN_BACK, 4, a, 0);
        return;
    }
    if (R.focus >= 0) {
        hint(&x, 0, MENU_BTN_OK, "Play", MENU_BTN_OK, 0, a, 0);
        hint(&x, 0, MENU_BTN_X, "Rename", MENU_BTN_X, 1, a, 0);
        hint(&x, 0, MENU_BTN_Y, "Delete", MENU_BTN_Y, 2, a, R.hold.amount);   /* (pressed and held: as Y, mr_update) */
        hint(&x, 0, MENU_BTN_Z, "Show file", MENU_BTN_Z, 3, a, 0);
    }
    hint(&x, 0, MENU_BTN_BACK, "Back", MENU_BTN_BACK, 4, a, 0);
    float xr = s_W - 52;
    hint(&xr, 1, MENU_BTN_L | MENU_BTN_R, "Tabs", MENU_BTN_R, 5, a, 0);
}

static double s_part[4];   /* MENU_REPLAYS_TIME: the list's rows, the details, the controls (seconds, summed) */
static double host_s(void);
static void draw_page(double now, float appear, int word_at_rest, float aspect, uint32_t picture_width)
{
    R.now = now;
    R.appear = appear;
    if (appear <= 0.002f)
        return;
    s_W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);
    {   /* the list's right edge: its width, a share of the picture's width at most, 720 at least */
        float r = PX0 + s_panel[0];
        if (r > s_panel[1] * s_W)
            r = s_panel[1] * s_W;
        s_px1 = r < PX0 + 720 ? PX0 + 720 : r;
        s_dx0 = s_px1 + 28, s_dx1 = s_W - s_panel[2];
    }
    const float a = clamp01(appear * 1.5f);
    m2_group(0, 1, word_at_rest && appear >= 0.999f ? 1 : 0);
    m2_tx(GUI_ANCHOR_X, GUI_ANCHOR_Y, MENU_DISPLAY, "REPLAYS", GUI_ANCHOR_SIZE, 0, TC(MENU_WHITE));
    if (word_at_rest && appear >= 0.999f)
        mt_node("heading", MT_TEXT, "REPLAYS", 0, 0, NULL);
    const float f = opt_reduced() ? 1 : ease(appear);
    m2_group(PX0, f, a);
    m2_rrect(PX0, PY0, s_px1, PY1, 14, WELL);
    m2_hit(HT_PANEL, PX0, PY0, s_px1, PY1);
    if (R.focus >= 0 && s_dx1 - s_dx0 >= 320)
        m2_rrect(s_dx0, PY0, s_dx1, PY1, 14, WELL);
    draw_tabs(a);
    m2_group(PX0, f, a);
    bar_take();
    const float top = top_now(), tab_in = glide(0, 1, R.t_tab, T_STANDARD);
    /* the replay asked is starting (starting()): how much of that look is in, 0 to 1 (120 ms each way) */
    {
        const int on = starting() == 1 || (R.start_on && starting() == 2);
        if (on != R.start_on)
            R.start_on = on, R.t_start = now;
    }
    const float st_in = opt_reduced() ? 1 : ease((float)((now - R.t_start) / T_QUICK));
    const float starting_a = R.start_on ? st_in : 1 - st_in;
    if (R.focus >= 0) {   /* the slab under the chosen row, gliding */
        const float fy = LIST_Y0 + glide(R.focus_from, R.focus_to, R.t_focus, T_QUICK) - top;
        float y0 = fy + 4, y1 = fy + ROW_H - 4;
        y0 = y0 < LIST_Y0 ? LIST_Y0 : y0, y1 = y1 > LIST_Y1 ? LIST_Y1 : y1;
        if (y1 > y0) {
            m2_rrect(PX0 + 16, y0, s_px1 - 30, y1, 6, with_a(RAISED, tab_in));
            m2_plate(PX0 + 16, (y0 + y1) / 2, 10, 36, with_a(TC(MENU_ACCENT), tab_in));
            if (R.start_on && y1 - y0 > ROW_H - 12) {
                /* starting: a 4 px track along the slab's foot and a green length that runs it, easing in and out, once
                 * every 1.1 s (how long the replay takes is not known: its load, then its steps to GO); reduced motion:
                 * the track whole in the green, still */
                const float tx0 = PX0 + 40, tx1 = s_px1 - 70, ty = y1 - 7, L = tx1 - tx0, w = L * 0.28f;
                m2_rrect(tx0, ty - 2, tx1, ty + 2, 2, with_a(TC(MENU_OFF), 0.8f * st_in));
                if (opt_reduced())
                    m2_rrect(tx0, ty - 2, tx1, ty + 2, 2, TC(MENU_ACCENT));
                else {
                    float u = (float)fmod(now - R.t_start, 1.1) / 1.1f;
                    u = u * u * (3 - 2 * u);
                    float a0 = tx0 - w + (L + w) * u, a1 = a0 + w;
                    a0 = a0 < tx0 ? tx0 : a0, a1 = a1 > tx1 ? tx1 : a1;
                    if (a1 - a0 > 4)
                        m2_rrect(a0, ty - 2, a1, ty + 2, 2, with_a(TC(MENU_ACCENT), st_in));
                }
            }
        }
    }
    const double tr = host_s();
    /* the driver's tree: the list (the panel's region), its replays in this tab (count) and the first drawn (first) */
    mt_push("list", MT_LIST, NULL, HT_PANEL, MT_IF(!R.v.read, MT_BUSY));
    if (MT_ON) {
        int first = -1, rows = 0;
        for (int i = 0; i < R.lines; i++) {
            const float y = LIST_Y0 + R.line[i].y - top, h = R.line[i].h;
            if (first < 0 && R.line[i].row >= 0 && !(y + h < LIST_Y0 - 1 || y > LIST_Y1 + 1))
                first = rows;
            rows += R.line[i].row >= 0;
        }
        mt_list(rows, first < 0 ? 0 : first);
    }
    for (int i = 0; i < R.lines; i++) {
        const float y = LIST_Y0 + R.line[i].y - top, h = R.line[i].h;
        if (y + h < LIST_Y0 - 1 || y > LIST_Y1 + 1)
            continue;
        /* the lines' fade at the list's ends, and their stagger as a tab comes (20 ms a line) */
        const float edge = y < LIST_Y0 ? 1 - (LIST_Y0 - y) / h : y + h > LIST_Y1 ? 1 - (y + h - LIST_Y1) / h : 1;
        const float k = (y - LIST_Y0) / ROW_H;
        const float st = opt_reduced() ? 1 : ease((float)((now - R.t_tab - 0.02 * (k < 0 ? 0 : k)) / T_STANDARD));
        /* (a replay starting: the other rows step back to 45%) */
        const float la = a * clamp01(edge) * st * (i == R.focus ? 1 : 1 - 0.55f * starting_a);
        if (R.line[i].row < 0)
            draw_head(i, y, la);
        else
            draw_row(i, y, la);
    }
    m2_group(PX0, f, a);
    /* the scroll bar: only with more than the panel shows (menu_ui.h) */
    mui_bar_draw(&R.bar, s_px1 - 14, LIST_Y0, LIST_Y1, R.content, LIST_Y1 - LIST_Y0, top, 1, m2_rrect);
    if (R.v.read && R.lines == 0) {
        m2_tx(PX0 + 40, LIST_Y0 + 50, MENU_UI, R.v.count ? "No replays here" : "No replays", 32, 0, TC(MENU_DIM));
        mt_node("empty", MT_TEXT, R.v.count ? "No replays here" : "No replays", 0, 0, NULL);
    }
    mt_pop();
    if (R.v.notice[0]) {
        text_fit(PX0 + 40, PY1 + 2, MENU_UI, R.v.notice, 26, 0, WARN, s_px1 - PX0 - 80);
        mt_node("notice", MT_TEXT, R.v.notice, 0, 0, NULL);
    }
    const double td = host_s();
    s_part[0] += td - tr;
    draw_details(a * f);
    const double tc = host_s();
    s_part[1] += tc - td;
    draw_controls(a);
    s_part[2] += host_s() - tc;
    m2_group(0, 1, 1);
    if (R.editing && R.osk.open) {   /* the pads' keyboard in the list, at its foot (menu_ui.h) */
        const float w = s_px1 - PX0 - 48, h = mui_osk_height(&R.osk, &R.name, w);
        mui_rrect(PX0 + 12, LIST_Y1 - h - 20, s_px1 - 12, LIST_Y1 + 4, 10, with_a(WELL, 0.97f));
        mui_osk_draw(&R.osk, &R.name, PX0 + 24, LIST_Y1 - h - 8, w, now);
    }
}
/* MENU_REPLAYS_TIME=1 (a measure): the page's drawing's host time, said every 600 drawings */
static double host_s(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
void mr_draw(double now, float appear, int word_at_rest, float aspect, uint32_t picture_width)
{
    static int on = -1, n;
    static double sum, most;
    if (on < 0)
        on = getenv("MENU_REPLAYS_TIME") != NULL;
    const double t0 = on ? host_s() : 0;
    draw_page(now, appear, word_at_rest, aspect, picture_width);
    if (!on || appear <= 0.002f)
        return;
    const double d = host_s() - t0;
    sum += d, most = d > most ? d : most;
    if (++n == 600) {
        fprintf(stderr, "menu: replays: drawing the page took %.3f ms on average, %.3f ms at most (600 drawings); "
                "the rows %.3f, the details %.3f, the controls %.3f\n", sum / n * 1000, most * 1000,
                s_part[0] / n * 1000, s_part[1] / n * 1000, s_part[2] / n * 1000);
        n = 0, sum = most = 0, s_part[0] = s_part[1] = s_part[2] = 0;
    }
}
