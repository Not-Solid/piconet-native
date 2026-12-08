/* menu_modepick.c: the mode picker (menu_modepick.h; README.md "The mode picker"): the list of modes under BUILT-IN
 * and YOURS, the chosen mode's head (name, badge, about line), its rows handed to the caller as setting rows. Moved out
 * of Practice's page (menu_practice.c) as it was, the look unchanged: the cursor a Raised slab with a green tick
 * (quieter while the focus is on the mode's rows), the rows fading at the list's ends, a scroll bar only when the list
 * is longer than its box; motion 120 ms EaseOut, none with reduced motion.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_2d.h"
#include "menu_modepick.h"
#include "menu_tree.h"

int (*menu_modes_count)(void);
int (*menu_modes_row)(int i, menu_mode_row *out);
int (*menu_modes_param)(int i, int k, menu_mode_param *out);
void (*menu_modes_param_step)(int i, int k, int end, int step);
void (*menu_modes_param_amount)(int i, int k, int end, float amount);
int (*menu_modes_courses)(int i, uint32_t *out, int max);
void (*menu_modes_scan)(void);
int (*menu_modes_take_added)(void);

#define MODE_H 56.0f           /* a mode's row */
#define HEAD_H 52.0f           /* BUILT-IN, YOURS */
#define T_QUICK 0.12f
#define RAISED 0x232623FFu
#define SPICY 0xFF9F1AFFu      /* Theme SpicyBrush (WarnColor): a spicy mode's badge, as on the lobby's cards */
#define WARN 0xFF9F1AFFu       /* Theme WarnColor: a row's note */
#define NOTE_SIZE 24.0f        /* a row's note: the about line's size on the editor, 28 apart */
#define NOTE_LH 28.0f

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float ease(float x)   /* EaseOut, cubic-bezier(.2, .8, .2, 1) (MT.ease_d) */
{
    x = clamp01(x);
    const float *q = MT.ease_d;
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 24; i++) {
        t = 0.5f * (lo + hi);
        const float u = 1 - t, bx = 3 * u * u * t * q[0] + 3 * u * t * t * q[2] + t * t * t;
        if (bx < x)
            lo = t;
        else
            hi = t;
    }
    const float u = 1 - t;
    return 3 * u * u * t * q[1] + 3 * u * t * t * q[3] + t * t * t;
}
static float glide(const mmp_picker *p, float from, float to, double t0)
{
    if (opt_reduced())
        return to;
    return from + (to - from) * ease((float)((p->now - t0) / T_QUICK));
}
static void fit(char *v, float size, float room)   /* a text cut with dots to fit */
{
    while (strlen(v) > 4 && m2_tw(MENU_UI, v, size) > room)
        strcpy(v + strlen(v) - 4, "...");
}

/* ---- the program's list, filtered ---- */
static float row_h(const mmp_picker *p, int i)   /* a row's height: the name, the note's lines under it */
{
    return MODE_H + (i == p->note_at && p->note_lines > 0 ? (float)p->note_lines * NOTE_LH + 6 : 0);
}
/* the list's places: BUILT-IN's heading, the race with none and the built-ins; YOURS', the player's (or None) */
static void place(mmp_picker *p)
{
    float y = HEAD_H;
    int yours = 0;
    for (int i = 0; i < p->n; i++) {
        if (p->row[i].group == MENU_MODE_YOURS && !yours)
            y += 12 + HEAD_H, yours = 1;
        p->y[i] = y, y += row_h(p, i);
    }
    if (!yours && p->yours)
        y += 12 + HEAD_H + MODE_H;   /* (YOURS' heading and its None) */
    p->list_h = y;
}
static void note_wrap(mmp_picker *p)
{
    p->note_lines = 0;
    if (p->note_at < 0 || !p->note[0])
        return;
    int st[12];
    const int n = mui_wrap(MENU_UI, p->note, NOTE_SIZE, p->note_w > 0 ? p->note_w : 280, st, 12);
    p->note_lines = n < 4 ? n : 4;
    for (int k = 0; k < p->note_lines; k++)
        p->note_st[k] = st[k];
}
static void read_list(mmp_picker *p)
{
    int all = menu_modes_count ? menu_modes_count() : 0;
    p->n = 0;
    for (int i = 0; i < all && p->n < MMP_MAX; i++) {
        menu_mode_row r;
        memset(&r, 0, sizeof r);
        if (!menu_modes_row(i, &r))
            r.name = "", r.about = "", r.badge = "";
        if (!r.badge)
            r.badge = "";
        if (p->allow && !p->allow(&r, p->user))
            continue;
        p->at[p->n] = i, p->row[p->n++] = r;
    }
    if (p->cur >= p->n)
        p->cur = p->n ? p->n - 1 : 0;
    if (p->note_at >= p->n)
        p->note_at = -1;
    if (p->pending_at >= p->n)
        p->pending_at = -1;
    place(p);
}
static void scroll(mmp_picker *p)
{
    if (p->n <= 0)
        return;
    const float y = p->y[p->cur], h = row_h(p, p->cur);
    float top = p->t_to;
    if (y - top < HEAD_H)
        top = y - HEAD_H;
    if (y + h - top > p->view)
        top = y + h - p->view + (p->cur == p->n - 1 && p->list_h > y + h ? p->list_h - y - h : 0);
    if (p->cur == 0 || top < 0)
        top = 0;
    if (top != p->t_to)
        p->t_from = glide(p, p->t_from, p->t_to, p->t_t), p->t_to = top, p->t_t = p->now;
}

void mmp_init(mmp_picker *p, int hit_base, float view, mmp_allow allow, void *user)
{
    memset(p, 0, sizeof *p);
    p->hit_base = hit_base, p->view = view, p->allow = allow, p->user = user, p->yours = allow == NULL;
    p->note_at = -1, p->pending_at = -1;
}
void mmp_pending(mmp_picker *p, int i) { p->pending_at = i >= 0 && i < p->n ? i : -1; }
void mmp_unselect(mmp_picker *p) { p->off = 1; }
void mmp_note(mmp_picker *p, int i, const char *note)
{
    if (!note || !note[0] || i < 0 || i >= p->n)
        i = -1, note = "";
    if (i == p->note_at && !strcmp(note, p->note))
        return;
    p->note_at = i;
    snprintf(p->note, sizeof p->note, "%s", note);
    note_wrap(p);
    place(p);
    p->f_from = p->f_to = p->n ? p->y[p->cur] : 0;
    scroll(p);
}
void mmp_enter(mmp_picker *p, double now)
{
    p->now = now;
    if (menu_modes_scan)
        menu_modes_scan();   /* (the Modes folder read again on the program's worker: a file just put there shows) */
    read_list(p);
    p->f_from = p->f_to = p->n ? p->y[p->cur] : 0, p->t_f = now;
    p->t_from = p->t_to = 0, p->t_t = now;
    scroll(p);
    p->t_from = p->t_to;
}
static int reread(mmp_picker *p, int take_added)
{
    char name[128] = "";
    const int had = p->cur < p->n, group = had ? p->row[p->cur].group : 0;
    if (had)
        snprintf(name, sizeof name, "%s", p->row[p->cur].name);
    read_list(p);
    int found = -1, added_here = 0;
    for (int i = 0; i < p->n && found < 0 && had; i++)
        if (p->row[i].group == group && !strcmp(p->row[i].name, name))
            found = i;
    const int added = take_added && menu_modes_take_added ? menu_modes_take_added() : -1;
    for (int i = 0; i < p->n && added >= 0; i++)
        if (p->at[i] == added)
            found = i, added_here = 1;
    if (found >= 0)
        p->cur = found;
    p->f_from = p->f_to = p->n ? p->y[p->cur] : 0;
    scroll(p);
    return added_here;
}
int mmp_changed(mmp_picker *p) { return reread(p, 1); }
void mmp_reread(mmp_picker *p) { reread(p, 0); }
void mmp_select(mmp_picker *p, int i, double now)
{
    p->now = now;
    if (p->n <= 0)
        return;
    i = i < 0 ? 0 : i >= p->n ? p->n - 1 : i;
    if (p->off) {   /* (from no row: the slab appears where it lands) */
        p->off = 0;
        p->cur = i, p->f_from = p->f_to = p->y[i], p->t_f = now;
        scroll(p);
        return;
    }
    if (i == p->cur)
        return;
    p->f_from = glide(p, p->f_from, p->f_to, p->t_f), p->f_to = p->y[i], p->t_f = now;
    p->cur = i;
    scroll(p);
}
int mmp_move(mmp_picker *p, int step, double now)
{
    if (p->off && p->n) {   /* (from no row: the row it last stood on first) */
        mmp_select(p, p->cur, now);
        return 1;
    }
    const int was = p->cur;
    mmp_select(p, p->cur + step, now);
    return p->cur != was;
}
int mmp_mode(const mmp_picker *p) { return !p->off && p->cur < p->n ? p->at[p->cur] : -1; }
const menu_mode_row *mmp_current(const mmp_picker *p) { return !p->off && p->cur < p->n ? &p->row[p->cur] : NULL; }
int mmp_hit(const mmp_picker *p, int id) { return id >= p->hit_base && id < p->hit_base + p->n ? id - p->hit_base : -1; }

/* ---- the rows: the program's parameters as setting rows ---- */
int mmp_rows(const mmp_picker *p) { return p->cur < p->n ? p->row[p->cur].params : 0; }
int mmp_row(const mmp_picker *p, int k, char *label, size_t n, msr_look *out)
{
    const int m = mmp_mode(p);
    menu_mode_param v;
    memset(&v, 0, sizeof v);
    if (m < 0 || k < 0 || k >= mmp_rows(p) || !menu_modes_param || !menu_modes_param(m, k, &v))
        return 0;
    memset(out, 0, sizeof *out);
    out->kind = v.kind == MENU_PARAM_SWITCH ? MSR_SWITCH : v.kind == MENU_PARAM_CHOICE ? MSR_CHOICE
              : v.kind == MENU_PARAM_RANGE ? MSR_RANGE : MSR_STEPPER;
    snprintf(out->value, sizeof out->value, "%s", v.value);
    out->on = v.on, out->first = v.first, out->last = v.last, out->count = v.count, out->chosen = v.chosen;
    for (int c = 0; c < 6; c++)
        out->names[c] = v.names[c];
    out->lo = v.lo, out->hi = v.hi;
    if (label)
        snprintf(label, n, "%s", v.label);
    return 1;
}
void mmp_row_key(const mmp_picker *p, int k, char *key, size_t n)
{
    const int m = mmp_mode(p);
    menu_mode_param v;
    memset(&v, 0, sizeof v);
    key[0] = 0;
    if (m >= 0 && k >= 0 && k < mmp_rows(p) && menu_modes_param && menu_modes_param(m, k, &v))
        snprintf(key, n, "%s", v.key);
}
void mmp_step(mmp_picker *p, int k, int end, int step)
{
    const int m = mmp_mode(p);
    if (m >= 0 && menu_modes_param_step)
        menu_modes_param_step(m, k, end, step);
}
void mmp_amount(mmp_picker *p, int k, int end, float amount)
{
    const int m = mmp_mode(p);
    if (m >= 0 && menu_modes_param_amount)
        menu_modes_param_amount(m, k, end, amount);
}
static int src_look(void *u, int k, msr_look *out) { return mmp_row((const mmp_picker *)u, k, NULL, 0, out); }
static void src_step(void *u, int k, int end, int step) { mmp_step((mmp_picker *)u, k, end, step); }
static void src_amount(void *u, int k, int end, float amount) { mmp_amount((mmp_picker *)u, k, end, amount); }
const msr_source mmp_source = {NULL, src_look, src_step, src_amount};

/* ---- drawing ---- */
void mmp_draw_list(mmp_picker *p, float x0, float y0, float x1, float y1, float fold, float a, int focused, double now)
{
    p->now = now;
    p->view = y1 - y0;
    if (p->note_at >= 0 && fabsf(p->note_w - (x1 - x0 - 30)) > 0.5f) {   /* (the note wrapped to this list's width) */
        p->note_w = x1 - x0 - 30;
        note_wrap(p);
        place(p);
        p->f_to = p->n ? p->y[p->cur] : 0;
    }
    {   /* the scroll bar's asks (menu_ui.h mui_bar, in 1080ths): a drag there at once, a page as the list's glide, the
         * wheel's turns a mode a notch */
        float at, turns;
        const int k = mui_bar_take(&p->bar, &at, &turns);
        const float most = p->list_h > p->view ? p->list_h - p->view : 0, now_top = glide(p, p->t_from, p->t_to, p->t_t);
        if (k & MUI_BAR_WHEEL)
            at = p->t_to - turns * MODE_H;
        at = at < 0 ? 0 : at > most ? most : at;
        if (k & MUI_BAR_DRAG)
            p->t_from = p->t_to = at, p->t_t = now;
        else if ((k & (MUI_BAR_PAGE | MUI_BAR_WHEEL)) && at != p->t_to)
            p->t_from = now_top, p->t_to = at, p->t_t = now;
    }
    const float top = glide(p, p->t_from, p->t_to, p->t_t), fy = glide(p, p->f_from, p->f_to, p->t_f);
    m2_group(x0 - 20, fold, a);
    {   /* the cursor's slab (the focus here) or the chosen mode's quieter one (the focus on its rows) */
        const float s0 = y0 + fy - top + 3, s1 = s0 + row_h(p, p->cur) - 6;
        if (p->n && !p->off && s1 > y0 && s0 < y1) {
            m2_rrect(x0 - 8, s0 < y0 ? y0 : s0, x1 + 8, s1 > y1 ? y1 : s1, 6,
                     focused ? RAISED : (RAISED & 0xFFFFFF00u) | (uint32_t)(255 * 0.6f + 0.5f));
            m2_plate(x0 - 8, s0 + MODE_H / 2 - 3, 10, 34, TC(MENU_ACCENT));
        }
    }
    int yours = 0;
    mt_push("modes", MT_LIST, NULL, 0, MT_IF(focused, MT_FOCUSED));
    mt_list(p->n, 0);
    for (int i = 0; i <= p->n; i++) {
        /* the headings, then each mode; YOURS' None when the folder holds no mode */
        const int head_built = i == 0;
        const int head_yours = (i < p->n && p->row[i].group == MENU_MODE_YOURS && !yours) || (i == p->n && !yours && p->yours);
        if (head_built || head_yours) {
            const float hy = head_built ? 0 : (i < p->n ? p->y[i] : p->list_h - MODE_H) - HEAD_H;
            const float y = y0 + hy - top + HEAD_H / 2 + 6;
            if (y > y0 && y < y1) {
                m2_group(x0 - 20, fold, a);
                m2_tx(x0 + 12, y, MENU_DISPLAY, head_built ? "BUILT-IN" : "YOURS", 28, 0, TC(MENU_FAINT));
            }
            if (head_yours)
                yours = 1;
            if (i == p->n) {
                const float ny = y0 + p->list_h - MODE_H - top + MODE_H / 2;
                if (ny > y0 && ny < y1)
                    m2_tx(x0 + 20, ny, MENU_UI, "None", 30, 0, MENU_OFF);
            }
        }
        if (i == p->n)
            break;
        const float y = y0 + p->y[i] - top + MODE_H / 2, h = row_h(p, i);
        if (y + h - MODE_H / 2 < y0 || y > y1 + MODE_H / 2)
            continue;
        const float r0 = (y - y0) / 24.0f, r1 = (y1 - y) / 24.0f;   /* the rows fade at the list's ends */
        m2_group(x0 - 20, fold, a * clamp01(r0 < r1 ? r0 : r1));
        const int spicy = p->row[i].badge && p->row[i].badge[0];
        char name[96];
        snprintf(name, sizeof name, "%s", p->row[i].name);
        fit(name, 32, x1 - x0 - 30 - (spicy ? 24 : 0));
        const uint32_t c = p->row[i].bad ? MENU_OFF : i == p->cur && !p->off ? TC(MENU_WHITE) : TC(MENU_DIM);
        m2_tx(x0 + 20, y, MENU_UI, name, 32, 0, c);
        if (i == p->pending_at)   /* being read and compiled (mmp_pending): three dots at the row's end, each in turn */
            for (int k = 0; k < 3; k++) {
                const double t = fmod(now * 1.5 - k / 3.0 + 3, 1.0);   /* (each dot brightest in its third of the beat) */
                const float lit = 0.3f + 0.7f * (float)(t < 1 / 3.0 ? 1 - t * 3 : 0);
                m2_disc(x1 - 14 - (float)(2 - k) * 18 - (spicy ? 24 : 0), y, 5,
                        (TC(MENU_WHITE) & 0xFFFFFF00u) | (uint32_t)(255 * lit + 0.5f));
            }
        if (spicy)   /* a spicy mode's mark: its badge's amber, as a dot at the row's end */
            m2_disc(x1 - 14, y, 6, SPICY);
        for (int k = 0; i == p->note_at && k < p->note_lines; k++) {   /* its note under the name, in the warn tone */
            const int b = k + 1 < p->note_lines ? p->note_st[k + 1] : (int)strlen(p->note);   /* (the last shown line takes
                                                                                                * the rest, cut with dots) */
            char line[256];
            snprintf(line, sizeof line, "%.*s", b - p->note_st[k], p->note + p->note_st[k]);
            if (k == p->note_lines - 1)
                fit(line, NOTE_SIZE, p->note_w);
            const float ly = y + MODE_H / 2 + NOTE_LH * (float)k + NOTE_LH / 2 - 4;
            const float r0 = (ly - y0) / 24.0f, r1 = (y1 - ly) / 24.0f;
            m2_group(x0 - 20, fold, a * clamp01(r0 < r1 ? r0 : r1));
            m2_tx(x0 + 20, ly, MENU_UI, line, NOTE_SIZE, 0, WARN);
        }
        m2_hit(p->hit_base + i, x0 - 8, y - MODE_H / 2, x1 + 8, y - MODE_H / 2 + h);
        /* the driver's tree: a mode by its file (YOURS) or the server's name for it (BUILT-IN, its only name) */
        mt_node(p->row[i].file && p->row[i].file[0] ? mt_kid("file_", p->row[i].file) : mt_kid("", p->row[i].name), MT_ITEM,
                p->row[i].name, p->hit_base + i,
                MT_IF(i == p->cur && !p->off && focused, MT_FOCUSED) | MT_IF(i == p->cur && !p->off, MT_SELECTED)
                    | MT_IF(p->row[i].bad, MT_DISABLED) | MT_IF(i == p->pending_at, MT_BUSY),
                p->row[i].pack);
    }
    mt_pop();
    m2_group(x0 - 20, fold, a);   /* the scroll bar: only with more modes than the box shows (menu_ui.h) */
    mui_bar_draw(&p->bar, x1 + 13, y0, y1, p->list_h, p->view, top, 1, m2_rrect);
}

/* up to two lines of the mode's about line, broken at a space */
static void draw_about(const char *s, float x, float y, float room)
{
    char l1[260], l2[260] = "";
    snprintf(l1, sizeof l1, "%s", s ? s : "");
    if (m2_tw(MENU_UI, l1, 28) > room) {
        char *cut = NULL;
        for (char *q = strchr(l1, ' '); q; q = strchr(q + 1, ' ')) {
            *q = 0;
            const int fits = m2_tw(MENU_UI, l1, 28) <= room;
            *q = ' ';
            if (!fits)
                break;
            cut = q;
        }
        if (cut)
            *cut = 0, snprintf(l2, sizeof l2, "%s", cut + 1);
        fit(l2, 28, room);
    }
    m2_tx(x, y, MENU_UI, l1, 28, 0, TC(MENU_DIM));
    if (l2[0])
        m2_tx(x, y + 32, MENU_UI, l2, 28, 0, TC(MENU_DIM));
}
float mmp_draw_head(const mmp_picker *p, float x0, float y0, float x1, float a)
{
    const menu_mode_row *m = mmp_current(p);
    if (!m)
        return 0;
    char name[96];
    snprintf(name, sizeof name, "%s", m->name);
    for (char *c = name; *c; c++)   /* (the display face is capitals only, as every page's title) */
        if (*c >= 'a' && *c <= 'z')
            *c = (char)(*c - 32);
    /* a spicy mode (one with a badge) has its title in the badge's amber, as the lobby's cards; a badge that says more
     * than the name stands after it as a chip of that amber with black words, when there is room */
    const int spicy = m->badge && m->badge[0] && !m->bad;
    /* a long name: smaller down to 36, then cut with dots (the head's room is x0..x1) */
    float size = 54;
    const float tw = m2_tw(MENU_DISPLAY, name, size);
    if (tw > x1 - x0)
        size = fmaxf(36, size * (x1 - x0) / tw);
    while (strlen(name) > 4 && m2_tw(MENU_DISPLAY, name, size) > x1 - x0)
        strcpy(name + strlen(name) - 4, "...");
    m2_group(0, 1, a);
    m2_tx(x0, y0 + 58, MENU_DISPLAY, name, size, 0, m->bad ? MENU_OFF : spicy ? SPICY : TC(MENU_WHITE));
    if (spicy && strcmp(m->badge, name)) {
        const float bx = x0 + m2_tw(MENU_DISPLAY, name, size) + 24, bw = m2_tw(MENU_DISPLAY, m->badge, 26) + 28;
        if (bx + bw <= x1) {
            m2_rrect(bx, y0 + 58 - 20, bx + bw, y0 + 58 + 20, 6, SPICY);
            m2_tx(bx + bw / 2, y0 + 58, MENU_DISPLAY, m->badge, 26, 2, TC(MENU_BLACK));
        }
    }
    /* (two lines of 28 at 32 apart end above the head's foot, the line under it at 154: until 2026-11-18 at 112 and 36
     * apart the second line ran under that line, Crown's "Most points wins." cut) */
    draw_about(m->about, x0, y0 + 102, x1 - x0);
    if (MT_ON) {
        mt_node_("mode", MT_TEXT, m->name, 0, MT_IF(m->bad, MT_DISABLED), m->about && m->about[0] ? m->about : NULL);
        m2_tree_rect(x0, y0 + 20, x1, y0 + 154);
    }
    return 168;
}
