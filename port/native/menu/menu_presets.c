/* menu_presets.c: presets (menu_presets.h; README.md "Presets"): the PRESET row at the head of a page's left panel and
 * the PRESETS sheet in the settings' place, one look on every page that has them.
 *
 * Direction D (Theme.axaml), as the pages around it: the row is a mode's row of the mode picker (menu_modepick.c: 56
 * high, the UI face at 32, the focus a Raised slab with the green tick) under a heading in the faint caps, a hairline
 * (Edge) under it; the sheet is an opaque Well panel (corners 14) with its title in the display face, two surface
 * buttons (Raised, corners 6), rows 64 high as the setting rows' (the name at 34, the value at 30 in the secondary
 * tone, a warning in the warn tone), the focus a Raised slab, the preset in use the green tick. Motion: 120 ms EaseOut
 * for the slab and the scroll, none with reduced motion. No sentences: labels and values only.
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
#include "menu_glyph.h"
#include "menu_setrow.h"
#include "menu_presets.h"
#include "menu_tree.h"

/* the store's and the pages' hooks (menu_presets.h), set by app_menu.c */
void (*menu_presets_scan)(int page);
uint32_t (*menu_presets_rev)(int page);
int (*menu_presets_count)(int page);
int (*menu_presets_get)(int page, int i, menu_preset *out);
int (*menu_presets_save)(int page, const char *name, const char *body);
void (*menu_presets_remove)(int page, int i);
int (*menu_practice_preset)(int mode, uint32_t course, char *out, int bytes);
int (*menu_practice_preset_default)(uint32_t course, char *out, int bytes);
int (*menu_practice_preset_apply)(const char *body, int *mode, uint32_t *course);
int (*menu_practice_preset_gone)(const char *mode);
int (*menu_online_preset_default)(char *out, int bytes);

#define WELL 0x171917FFu
#define RAISED 0x232623FFu
#define EDGE 0x2A2E2AFFu         /* the hairline between groups (the editor's) */
#define WARN 0xFF9F1AFFu         /* Theme WarnColor */
#define DANGER 0xFF4D4DFFu       /* a delete's hold (the Replays page's) */
#define HEAD_H 52.0f             /* PRESET's heading (as BUILT-IN's, menu_modepick.c) */
#define MODE_H 56.0f             /* the row (as a mode's) */
#define ROW_H 64.0f              /* the sheet's rows (as a setting row's) */
#define TITLE_Y 44.0f            /* the sheet's title and buttons, from its top */
#define LIST_TOP 90.0f
#define BTN_H 48.0f
#define HINT_Y 1030.0f
#define HOLD_S 0.8f              /* Y held this long deletes (the Replays page's) */
#define T_QUICK 0.12f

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
static float glide(const mps_sheet *k, float from, float to, double t0)
{
    if (opt_reduced())
        return to;
    return from + (to - from) * ease((float)((k->now - t0) / T_QUICK));
}
static uint32_t with_a(uint32_t c, float a)
{
    return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFFu) * clamp01(a) + 0.5f);
}
/* a text cut with dots to fit `room` (at a character's boundary) */
static void fit(char *t, size_t cap, int face, float size, float room)
{
    if (room <= 0 || m2_tw(face, t, size) <= room)
        return;
    char was[256];
    snprintf(was, sizeof was, "%s", t);
    size_t n = strlen(was);
    while (n > 0) {
        while (n > 0 && ((unsigned char)was[n - 1] & 0xC0) == 0x80)
            n--;
        if (n > 0)
            n--;
        snprintf(t, cap, "%.*s...", (int)n, was);
        if (m2_tw(face, t, size) <= room)
            return;
    }
}

/* ==== the PRESET row ==== */
float mps_head_draw(const mps_source *s, float x0, float y0, float x1, float fold, float a, int focus)
{
    if (!s)
        return 0;
    m2_group(x0 - 20, fold, a);
    m2_tx(x0 + 12, y0 + HEAD_H / 2 + 6, MENU_DISPLAY, "PRESET", 28, 0, TC(MENU_FAINT));
    const float r0 = y0 + HEAD_H, ym = r0 + MODE_H / 2;
    if (focus) {
        m2_rrect(x0 - 8, r0 + 3, x1 + 8, r0 + MODE_H - 3, 6, focus == 1 ? RAISED : with_a(RAISED, 0.6f));
        m2_plate(x0 - 8, ym, 10, 34, TC(MENU_ACCENT));
    }
    /* its value: Default, the preset in use, or Custom (the page's source compares) */
    const int cur = s->current ? s->current(s->user) : -1;
    mps_row r;
    char v[96];
    int named = 0;
    memset(&r, 0, sizeof r);
    if (cur > 0 && s->row && s->row(s->user, cur, &r))
        snprintf(v, sizeof v, "%s", r.name), named = 1;
    else
        snprintf(v, sizeof v, "%s", cur == 0 ? "Default" : "Custom");
    fit(v, sizeof v, MENU_UI, 32, x1 - x0 - 30);
    m2_tx(x0 + 20, ym, MENU_UI, v, 32, 0, named ? TC(MENU_WHITE) : TC(MENU_DIM));
    m2_hit(MPS_HIT_ROW, x0 - 8, r0, x1 + 8, r0 + MODE_H);
    mt_node("preset", MT_CHOICE, "PRESET", MPS_HIT_ROW, MT_IF(focus == 1, MT_FOCUSED), v);
    const float ly = r0 + MODE_H + 12;   /* the hairline the editor draws between groups */
    m2_line(x0 + 4, ly, x1 - 4, ly, 2, EDGE);
    return MPS_HEAD_H;
}

/* ==== the sheet ==== */
static int rows_n(const mps_source *s)
{
    const int n = s && s->count ? s->count(s->user) : 0;
    return n < 0 ? 0 : n > MPS_MAX ? MPS_MAX : n;
}
static int row_of(const mps_source *s, int i, mps_row *r)
{
    memset(r, 0, sizeof *r);
    return s && s->row && i >= 0 && i < rows_n(s) && s->row(s->user, i, r);
}
static float top_now(const mps_sheet *k) { return glide(k, k->top_from, k->top_to, k->t_top); }
static void scroll_to(mps_sheet *k, float top)
{
    const float most = fmaxf(0, (float)k->n * ROW_H - k->view);
    top = top > most ? most : top < 0 ? 0 : top;
    if (top == k->top_to)
        return;
    k->top_from = top_now(k), k->top_to = top, k->t_top = k->now;
}
static void focus_set(mps_sheet *k, int i)
{
    if (k->n <= 0)
        return;
    i = i < 0 ? 0 : i >= k->n ? k->n - 1 : i;
    if (i != k->focus)
        k->f_from = glide(k, k->f_from, k->f_to, k->t_f), k->f_to = (float)i * ROW_H, k->t_f = k->now, k->focus = i;
    const float y0 = (float)i * ROW_H, y1 = y0 + ROW_H;
    if (y0 < k->top_to)
        scroll_to(k, y0);
    else if (y1 > k->top_to + k->view)
        scroll_to(k, y1 - k->view);
}

void mps_open(mps_sheet *k, const mps_source *s, double now)
{
    const mui_bar keep = k->bar;
    memset(k, 0, sizeof *k);
    k->bar = keep;             /* (the menu keeps a pointer to a drawn bar: its storage lasts) */
    k->open = 1, k->now = k->opened_at = now;
    k->n = rows_n(s);
    k->view = 600;
    const int cur = s && s->current ? s->current(s->user) : -1;
    k->focus = cur >= 0 && cur < k->n ? cur : 0;
    k->f_from = k->f_to = (float)k->focus * ROW_H, k->t_f = k->t_top = now;
    focus_set(k, k->focus);
    k->top_from = k->top_to;
    char said[1024] = "";   /* (the rows as the log's proof: name, mode, state) */
    size_t at = 0;
    for (int i = 0; i < k->n && at < sizeof said - 200; i++) {
        mps_row r;
        if (row_of(s, i, &r))
            at += (size_t)snprintf(said + at, sizeof said - at, "%s\"%s\" %s%s", i ? " | " : "", r.name, r.mode,
                                   r.state == MPS_CHANGED ? " Changed" : r.state == MPS_MISSING ? " Missing" : "");
    }
    fprintf(stderr, "menu presets: the sheet opened, %d rows, on %d: %s\n", k->n, k->focus, said);
}
static void type_end(mps_sheet *k)
{
    k->typing = 0;
    mui_osk_close(&k->osk);
    if (mui_focused() == &k->field)
        mui_focus(NULL);
}
void mps_close(mps_sheet *k)
{
    if (k->typing)
        type_end(k);
    if (k->open)
        fprintf(stderr, "menu presets: the sheet closed\n");
    k->open = 0;
}
/* Save: the name field in the first row's place, the name of the preset in use in it, selected (else empty); a pad's X
 * opens the pads' keyboard at once, the keyboard types at once */
static void type_begin(mps_sheet *k, const mps_source *s, int pad)
{
    k->typing = 1;
    mui_field_init(&k->field, MUI_FIELD_PLAIN, MPS_NAME_MAX, "Name");
    mps_row r;
    const int cur = s->current ? s->current(s->user) : -1;
    if (cur > 0 && row_of(s, cur, &r)) {
        mui_field_set(&k->field, r.name);
        mui_field_key(&k->field, MUI_KEY_A, MUI_MOD_CTRL);   /* (selected: Enter saves over it, typing replaces it) */
    }
    mui_focus(&k->field);
    if (pad)
        mui_osk_open(&k->osk, k->now);
    scroll_to(k, 0);
}
static void type_save(mps_sheet *k, const mps_source *s)
{
    char t[MUI_FIELD_BYTES];
    mui_field_trimmed(&k->field, t);
    if (!t[0] || !strcmp(t, "Default") || !s->save || !s->save(s->user, t)) {   /* (no name, Default's, or the store's
                                                                                * refusal: the field stays open) */
        k->field.refused_at = k->now;
        return;
    }
    fprintf(stderr, "menu presets: saved \"%s\"\n", t);
    type_end(k);
    k->n = rows_n(s);
    mps_row r;
    for (int i = 1; i < k->n; i++)
        if (row_of(s, i, &r) && !strcmp(r.name, t))
            focus_set(k, i);
}
static int load(mps_sheet *k, const mps_source *s, int i)
{
    mps_row r;
    if (!row_of(s, i, &r) || r.state == MPS_MISSING || !s->load)
        return MPS_STAY;   /* (a preset whose mode is not here cannot load) */
    s->load(s->user, i);
    fprintf(stderr, "menu presets: loaded %d \"%s\" (%s)\n", i, r.name, r.mode);
    mps_close(k);
    return MPS_LOADED;
}
static void delete_focused(mps_sheet *k, const mps_source *s)
{
    if (k->focus < 1 || k->focus >= k->n || !s->remove)
        return;
    mps_row r;
    row_of(s, k->focus, &r);
    s->remove(s->user, k->focus);
    fprintf(stderr, "menu presets: deleted \"%s\"\n", r.name);
    k->n = rows_n(s);
    const int f = k->focus;
    k->focus = -1;
    focus_set(k, f < k->n ? f : k->n - 1);
}

static int hint_is(const mps_sheet *k, int id, uint32_t btn)
{
    return id >= MPS_HIT_HINT && id < MPS_HIT_HINT + 6 && (k->hint_btn[id - MPS_HIT_HINT] & btn);
}
int mps_update(mps_sheet *k, const mps_source *s, double now, uint32_t pr, uint32_t held, uint32_t rep)
{
    const double dt = now - k->now;
    k->now = now;
    if (!k->open || !s)
        return MPS_CLOSED;
    k->n = rows_n(s);
    if (k->focus >= k->n)
        focus_set(k, k->n - 1);
    if (k->typing) {
        const float px = mui_from_efb_x(k->px), py = mui_from_efb_y(k->py);
        const int pressed = k->pvalid && k->pheld && !k->pwas;
        int over = 0;
        if (k->pvalid) {
            over = mui_osk_pointer(&k->osk, &k->field, px, py, pressed, now);
            over |= mui_field_pointer(&k->field, px, py, pressed, k->pheld, now);
        }
        k->pwas = k->pheld;
        if (k->osk.open)
            mui_osk_input(&k->osk, &k->field, held, pr, now);
        else if (pr & MENU_BTN_OK)
            k->field.event = MUI_SENT;
        else if (pr & MENU_BTN_BACK)
            k->field.event = MUI_CANCEL;
        const int c = k->click;
        k->click = 0;
        if (c && !over && !(k->click_btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT))) {
            if (c == MPS_HIT_SAVE || hint_is(k, c, MENU_BTN_OK))
                k->field.event = MUI_SENT;
            else if (c != MPS_HIT_FIELD)
                k->field.event = MUI_CANCEL;   /* a click off the field and the keyboard: the list back */
        }
        const int e = mui_field_take(&k->field);
        if (e == MUI_SENT)
            type_save(k, s);
        else if (e == MUI_CANCEL)
            type_end(k);
        return MPS_STAY;
    }
    k->pwas = k->pheld;
    /* Y held: the delete fills; let go before it is full, it drains (or the pointer held on Y's hint) */
    if (!(held & MENU_BTN_Y))
        k->y_held = 0;
    else if (pr & MENU_BTN_Y)
        k->y_held = 1;
    const int ptr = k->pvalid && k->pheld && hint_is(k, menu_gx_hit(k->px, k->py, NULL, NULL), MENU_BTN_Y);
    if (mui_hold_update(&k->hold, (k->y_held || ptr) && k->focus >= 1, dt > 0 && dt < 0.25 ? dt : 1.0 / 60.0, HOLD_S, 0.25f)) {
        delete_focused(k, s);
        k->y_held = 0;
    }
    if (k->click) {
        const int c = k->click;
        const uint32_t b = k->click_btn;
        k->click = 0;
        if (b & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) {   /* the wheel (up: RIGHT): a row a notch */
            scroll_to(k, k->top_to + ((b & MENU_BTN_RIGHT) ? -ROW_H : ROW_H));
            return MPS_STAY;
        }
        if (c >= MPS_HIT_LIST && c < MPS_HIT_LIST + k->n) {
            focus_set(k, c - MPS_HIT_LIST);
            return load(k, s, c - MPS_HIT_LIST);
        }
        if (c == MPS_HIT_SAVE || hint_is(k, c, MENU_BTN_X))
            type_begin(k, s, 0);
        else if (c == MPS_HIT_DONE || hint_is(k, c, MENU_BTN_BACK)) {
            mps_close(k);
            return MPS_CLOSED;
        } else if (hint_is(k, c, MENU_BTN_OK))
            return load(k, s, k->focus);
        return MPS_STAY;
    }
    if ((pr | rep) & MENU_BTN_UP)
        focus_set(k, k->focus - 1);
    else if ((pr | rep) & MENU_BTN_DOWN)
        focus_set(k, k->focus + 1);
    else if (pr & MENU_BTN_OK)
        return load(k, s, k->focus);
    else if (pr & MENU_BTN_X)
        type_begin(k, s, 1);
    else if (pr & MENU_BTN_BACK) {
        mps_close(k);
        return MPS_CLOSED;
    }
    return MPS_STAY;
}

/* a row's value at its right end: the mode it names, then Changed or Missing in the warn tone */
static float draw_value(const mps_row *r, float x1, float y, int dim)
{
    float x = x1;
    if (r->state != MPS_OK) {
        const char *w = r->state == MPS_CHANGED ? "Changed" : "Missing";
        m2_tx(x, y, MENU_UI, w, 30, 1, WARN);
        x -= m2_tw(MENU_UI, w, 30) + 20;
    }
    char m[96];
    snprintf(m, sizeof m, "%s", r->mode);
    fit(m, sizeof m, MENU_UI, 30, 300);
    m2_tx(x, y, MENU_UI, m, 30, 1, dim ? MENU_OFF : TC(MENU_DIM));
    return x - m2_tw(MENU_UI, m, 30);
}
static void button(float x1, float y, const char *word, int id, float *x0_out)
{
    const float w = m2_tw(MENU_UI, word, 30) + 64, x0 = x1 - w;
    m2_rrect(x0, y - BTN_H / 2, x1, y + BTN_H / 2, 6, RAISED);
    m2_tx(x0 + w / 2, y, MENU_UI, word, 30, 2, TC(MENU_WHITE));
    m2_hit(id, x0 - 6, y - BTN_H / 2 - 4, x1 + 6, y + BTN_H / 2 + 4);
    m2_hit_look_rrect(id, x0, y - BTN_H / 2, x1, y + BTN_H / 2, 6);
    *x0_out = x0;
}
void mps_draw(mps_sheet *k, const mps_source *s, float x0, float y0, float x1, float y1, float fold, float a)
{
    if (!k->open || !s)
        return;
    k->n = rows_n(s);
    m2_group(x0, fold, a);
    m2_rrect(x0, y0, x1, y1, 14, WELL);
    m2_hit(MPS_HIT_PANEL, x0, y0, x1, y1);
    m2_tx(x0 + 36, y0 + TITLE_Y, MENU_DISPLAY, "PRESETS", 34, 0, TC(MENU_WHITE));
    /* the driver's tree: PAGE/presets (its ground the dialog's region), done, save, list/ (default, a preset by its
     * name as the store keeps it: preset_NAME), the name field while saving; its hints (mps_draw_controls) under it */
    mt_push("presets", MT_DIALOG, "PRESETS", MPS_HIT_PANEL, MT_OPEN);
    float bx;
    button(x1 - 36, y0 + TITLE_Y, "Done", MPS_HIT_DONE, &bx);
    mt_node("done", MT_BUTTON, "Done", MPS_HIT_DONE, 0, NULL);
    button(bx - 16, y0 + TITLE_Y, "Save", MPS_HIT_SAVE, &bx);
    mt_node("save", MT_BUTTON, "Save", MPS_HIT_SAVE, 0, NULL);
    /* the list */
    const float ly0 = y0 + LIST_TOP, ly1 = y1 - 20;
    k->view = ly1 - ly0;
    {   /* the scroll bar's asks (menu_ui.h): a drag there at once, a page as the list's glide, the wheel a row a notch */
        float at, turns;
        const int b = mui_bar_take(&k->bar, &at, &turns);
        const float most = fmaxf(0, (float)k->n * ROW_H - k->view);
        if (b & MUI_BAR_WHEEL)
            at = k->top_to - turns * ROW_H;
        at = at < 0 ? 0 : at > most ? most : at;
        if (b & MUI_BAR_DRAG)
            k->top_from = k->top_to = at, k->t_top = k->now;
        else if ((b & (MUI_BAR_PAGE | MUI_BAR_WHEEL)) && at != k->top_to)
            k->top_from = top_now(k), k->top_to = at, k->t_top = k->now;
    }
    const float top = top_now(k), fy = glide(k, k->f_from, k->f_to, k->t_f);
    const int cur = s->current ? s->current(s->user) : -1;
    mui_clip_push(x0, ly0, x1, ly1);
    if (MT_ON) {
        int first = 0;
        while (first < k->n && ly0 + (float)first * ROW_H - top + ROW_H < ly0)
            first++;
        mt_push("list", MT_LIST, NULL, 0, MT_IF(!k->typing, MT_FOCUSED));
        mt_list(k->n, first);
    }
    if (!k->typing && k->n > 0) {   /* the focus: a Raised slab */
        const float s0 = ly0 + fy - top + 4, s1 = s0 + ROW_H - 8;
        m2_group(x0, fold, a);
        m2_rrect(x0 + 16, s0, x1 - 16, s1, 6, RAISED);
    }
    for (int i = 0; i < k->n; i++) {
        const float ry = ly0 + (float)i * ROW_H - top, ym = ry + ROW_H / 2;
        if (ry + ROW_H < ly0 || ry > ly1)
            continue;
        m2_group(x0, fold, a);
        if (i == 0 && k->typing) {   /* Save: the name field in the first row's place */
            mui_field_draw(&k->field, x0 + 36, ym - 24, x1 - 28, ym + 24, 30, 1, k->now);
            m2_hit(MPS_HIT_FIELD, x0 + 16, ry, x1 - 16, ry + ROW_H);
            mt_node("name", MT_FIELD, NULL, MPS_HIT_FIELD, MT_FOCUSED | MT_EDITING, k->field.text);
            continue;
        }
        mps_row r;
        if (!row_of(s, i, &r))
            continue;
        const int dim = r.state == MPS_MISSING;
        if (i == cur)   /* the preset the page's settings equal: the green tick */
            m2_plate(x0 + 16, ym, 10, 34, TC(MENU_ACCENT));
        const float vx = draw_value(&r, x1 - 28, ym, dim);
        char nm[96];
        snprintf(nm, sizeof nm, "%s", r.name);
        fit(nm, sizeof nm, MENU_UI, MSR_LABEL, vx - 24 - (x0 + 36));
        m2_tx(x0 + 36, ym, MENU_UI, nm, MSR_LABEL, 0, dim ? MENU_OFF : TC(MENU_WHITE));
        m2_hit(MPS_HIT_LIST + i, x0 + 16, ry, x1 - 16, ry + ROW_H);
        mt_node(i == 0 ? "default" : mt_kid("preset_", r.name), MT_ITEM, r.name, MPS_HIT_LIST + i,
                MT_IF(i == k->focus && !k->typing, MT_FOCUSED) | MT_IF(i == cur, MT_SELECTED) | MT_IF(dim, MT_DISABLED),
                r.state == MPS_OK ? r.mode : r.state == MPS_CHANGED ? "Changed" : "Missing");
    }
    mui_clip_pop();
    m2_group(x0, fold, a);   /* the scroll bar: only with more rows than the sheet shows */
    mui_bar_draw(&k->bar, x1 - 10, ly0, ly1, (float)k->n * ROW_H, k->view, top, 1, m2_rrect);
    mt_pop();
    if (k->typing && k->osk.open) {   /* the pads' keyboard over the list, its foot at the sheet's */
        const float w = x1 - x0 - 48, h = mui_osk_height(&k->osk, &k->field, w);
        m2_group(0, 1, 1);
        mui_rrect(x0 + 12, y1 - h - 20, x1 - 12, y1 - 4, 10, WELL);
        mui_osk_draw(&k->osk, &k->field, x0 + 24, y1 - h - 8, w, k->now);
    }
    mt_pop();
}

/* a control's hint: the button's glyph, then its word (the pages' form); a hold's plate fills under it */
static void hint(mps_sheet *k, float *x, unsigned action, const char *word, uint32_t btn, int slot, float a, float fill)
{
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);
    const float h = 52, kw = menu_button_glyph_width(action, cap), ww = m2_tw(MENU_UI, word, 30);
    const float total = kw + gap + ww, x0 = *x, y = HINT_Y;
    m2_group(0, 1, a);
    if (fill > 0.004f) {
        m2_rrect(x0 - 10, y - h / 2, x0 + total + 10, y + h / 2, 8, with_a(RAISED, a));
        m2_rrect(x0 - 10, y - h / 2, x0 - 10 + (total + 20) * clamp01(fill), y + h / 2, 8, with_a(DANGER, a));
    }
    menu_button_glyph(action, x0, y, cap, a);
    m2_tx(x0 + kw + gap, y, MENU_UI, word, 30, 0, TC(MENU_WHITE));
    k->hint_btn[slot] = btn;
    if (btn)
        m2_hit(MPS_HIT_HINT + slot, x0 - 6, y - h / 2 - 6, x0 + total + 6, y + h / 2 + 6);
    mt_node(menu_hint_key(action), MT_BUTTON, word, btn ? MPS_HIT_HINT + slot : 0, MT_IF(fill > 0.004f, MT_BUSY), NULL);
    *x = x0 + total + 34;
}
static void draw_controls(mps_sheet *k, const mps_source *s, float a);
void mps_draw_controls(mps_sheet *k, const mps_source *s, float a)
{
    for (int i = 0; i < 6; i++)
        k->hint_btn[i] = 0;
    if (!k->open || !s)
        return;
    mt_push("presets", MT_DIALOG, NULL, 0, 0);   /* (the sheet's own, opened again: its hints under it) */
    mt_push("hints", MT_LIST, NULL, 0, 0);
    draw_controls(k, s, a);
    mt_pop();
    mt_pop();
}
static void draw_controls(mps_sheet *k, const mps_source *s, float a)
{
    float x = 56;
    if (k->typing) {
        hint(k, &x, MENU_BTN_OK, k->osk.open ? "Type" : "Save", k->osk.open ? 0 : MENU_BTN_OK, 0, a, 0);
        hint(k, &x, MENU_BTN_BACK, k->osk.open ? "Close" : "Cancel", 0, 1, a, 0);
        return;
    }
    mps_row r;
    if (row_of(s, k->focus, &r) && r.state != MPS_MISSING)
        hint(k, &x, MENU_BTN_OK, "Load", MENU_BTN_OK, 0, a, 0);
    hint(k, &x, MENU_BTN_X, "Save", MENU_BTN_X, 1, a, 0);
    if (k->focus >= 1)
        hint(k, &x, MENU_BTN_Y, "Delete", MENU_BTN_Y, 2, a, k->hold.amount);   /* (held: mps_update) */
    hint(k, &x, MENU_BTN_BACK, "Done", MENU_BTN_BACK, 3, a, 0);
}

int mps_owns(int id) { return id > MPS_HIT_ROW && id < MPS_HIT_END; }
int mps_hover(mps_sheet *k, int id, int apply)
{
    if (!k->open || k->typing)
        return 0;
    if (id >= MPS_HIT_LIST && id < MPS_HIT_LIST + k->n) {
        if (apply)
            focus_set(k, id - MPS_HIT_LIST);
        return 1;
    }
    return id == MPS_HIT_SAVE || id == MPS_HIT_DONE || (id >= MPS_HIT_HINT && id < MPS_HIT_HINT + 6);
}
void mps_click(mps_sheet *k, int id, uint32_t button)
{
    if (k->open && mps_owns(id))
        k->click = id, k->click_btn = button;
}
void mps_pointer(mps_sheet *k, float x, float y, int valid, int held)
{
    k->px = x, k->py = y, k->pvalid = valid, k->pheld = held & 1;
}

/* ==== a page's presets from the store ==== */
/* a JSON string from *q (at its opening quote) into out (n bytes, cut at n - 1; \uXXXX as UTF-8); *q past its end */
static void json_string(const char **q, char *out, size_t n)
{
    const char *p = *q + 1;
    size_t k = 0;
    while (*p && *p != '"') {
        unsigned c = (unsigned char)*p++;
        if (c == '\\' && *p) {
            const char e = *p++;
            c = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : (unsigned char)e;
            if (e == 'u') {
                c = 0;
                for (int i = 0; i < 4 && *p; i++, p++)
                    c = c * 16 + (unsigned)(*p >= 'a' ? *p - 'a' + 10 : *p >= 'A' ? *p - 'A' + 10 : *p - '0');
                char u[4];
                const int m = c < 0x80 ? (u[0] = (char)c, 1)
                            : c < 0x800 ? (u[0] = (char)(0xC0 | c >> 6), u[1] = (char)(0x80 | (c & 63)), 2)
                            : (u[0] = (char)(0xE0 | c >> 12), u[1] = (char)(0x80 | (c >> 6 & 63)), u[2] = (char)(0x80 | (c & 63)), 3);
                for (int i = 0; i < m; i++)
                    if (out && k + 1 < n)
                        out[k++] = u[i];
                continue;
            }
        }
        if (out && k + 1 < n)
            out[k++] = (char)c;
    }
    if (out && n)
        out[k] = 0;
    *q = *p ? p + 1 : p;
}
int mps_body_text(const char *body, const char *name, char *out, size_t n)
{
    if (n)
        out[0] = 0;
    const char *p = body ? strchr(body, '{') : NULL;
    if (!p)
        return 0;
    p++;
    int depth = 0, want = 0, key = 1;   /* (key: the next string at this depth is a member's name) */
    while (*p) {
        if (*p == '"') {
            if (depth == 0 && key) {
                char k[64];
                json_string(&p, k, sizeof k);
                want = !strcmp(k, name), key = 0;
            } else if (depth == 0 && want) {
                json_string(&p, out, n);
                return 1;
            } else
                json_string(&p, NULL, 0);
            continue;
        }
        if (*p == '{' || *p == '[')
            depth++;
        else if (*p == '}' || *p == ']') {
            if (depth-- == 0)
                break;
        } else if (*p == ',' && depth == 0)
            key = 1, want = 0;
        p++;
    }
    return 0;
}

int mps_file_state(const char *file, const char *hash, char *path, size_t n)
{
    if (path && n)
        path[0] = 0;
    const int all = menu_modes_count && menu_modes_row && file && file[0] ? menu_modes_count() : 0;
    for (int i = 0; i < all; i++) {
        menu_mode_row r;
        memset(&r, 0, sizeof r);
        if (!menu_modes_row(i, &r) || r.group != MENU_MODE_YOURS || !r.file || strcmp(r.file, file))
            continue;
        if (path && n)
            snprintf(path, n, "%s", r.path ? r.path : "");
        return hash && hash[0] && strcmp(r.hash ? r.hash : "", hash) ? MPS_CHANGED : MPS_OK;
    }
    return MPS_MISSING;
}

static int st_count(void *u) { return ((mps_store *)u)->n; }
static int st_row(void *u, int i, mps_row *out)
{
    const mps_store *s = u;
    if (i < 0 || i >= s->n)
        return 0;
    *out = s->row[i];
    return 1;
}
static int st_current(void *u) { return ((mps_store *)u)->cur; }
/* the rows and the one in use, worked out from the page's body now, its Default's and the store's list */
static void st_work(mps_store *s)
{
    const mps_page *g = &s->pg;
    s->dirty = 0;
    s->rev = menu_presets_rev ? menu_presets_rev(g->page) : 0;
    const int has_now = g->body && g->body(g->user, s->now, sizeof s->now) > 0;
    const int has_def = g->default_body && g->default_body(g->user, s->def, sizeof s->def) > 0;
    if (!has_now)
        s->now[0] = 0;
    if (!has_def)
        s->def[0] = 0;
    memset(&s->row[0], 0, sizeof s->row[0]);
    snprintf(s->row[0].name, sizeof s->row[0].name, "Default");
    if (!has_def || !mps_body_text(s->def, "mode", s->row[0].mode, sizeof s->row[0].mode) || !s->row[0].mode[0])
        snprintf(s->row[0].mode, sizeof s->row[0].mode, "%s", g->default_mode ? g->default_mode(g->user) : "");
    s->n = 1;
    s->cur = has_now && has_def && !strcmp(s->now, s->def) ? 0 : -1;
    const int m = menu_presets_count && menu_presets_get ? menu_presets_count(g->page) : 0;
    for (int i = 0; i < m && s->n < MPS_MAX; i++) {
        menu_preset p;
        memset(&p, 0, sizeof p);
        if (!menu_presets_get(g->page, i, &p))
            continue;
        mps_row *r = &s->row[s->n];
        snprintf(r->name, sizeof r->name, "%s", p.name);
        snprintf(r->mode, sizeof r->mode, "%s", p.mode);
        r->state = g->state ? g->state(g->user, &p) : MPS_OK;
        if (s->cur < 0 && has_now && p.body && !strcmp(p.body, s->now))
            s->cur = s->n;
        s->n++;
    }
    if (s->cur != s->said) {   /* (the PRESET row's value when it changes: the logs' proof of a load, a change, Default) */
        s->said = s->cur;
        fprintf(stderr, "menu presets: %s: the page's settings are %s%s%s\n", g->page == MENU_PRESETS_LOBBY ? "lobby" : "practice",
                s->cur < 0 ? "Custom" : s->cur == 0 ? "Default" : "\"", s->cur > 0 ? s->row[s->cur].name : "", s->cur > 0 ? "\"" : "");
    }
}
void mps_store_frame(mps_store *s, uint32_t key)
{
    const uint32_t rev = menu_presets_rev ? menu_presets_rev(s->pg.page) : 0;
    if (s->ready && !s->dirty && key == s->key && rev == s->rev)
        return;
    s->ready = 1, s->key = key;
    st_work(s);
}
void mps_store_dirty(mps_store *s) { s->dirty = 1; }
void mps_store_open(mps_store *s)
{
    if (menu_presets_scan)
        menu_presets_scan(s->pg.page);   /* (the store's worker reads the folder; the list moves its rev when done) */
    s->dirty = 1;
}
static void st_load(void *u, int i)
{
    mps_store *s = u;
    if (i < 0 || i >= s->n || !s->pg.load)
        return;
    if (i == 0) {
        if (s->def[0])
            s->pg.load(s->pg.user, s->def, NULL);
    } else {
        /* the preset's body as the store has it now (its row i - 1: Default is row 0) */
        menu_preset p;
        memset(&p, 0, sizeof p);
        if (menu_presets_get && menu_presets_get(s->pg.page, i - 1, &p) && p.body && !strcmp(p.name, s->row[i].name))
            s->pg.load(s->pg.user, p.body, &p);
    }
    s->dirty = 1;
}
static int st_save(void *u, const char *name)
{
    mps_store *s = u;
    st_work(s);   /* (the body as the page holds it this moment) */
    if (!menu_presets_save || !s->now[0])
        return 0;
    const int ok = menu_presets_save(s->pg.page, name, s->now);
    if (!ok)
        fprintf(stderr, "menu presets: \"%s\" not saved (not a file's name, or the folder is full)\n", name);
    st_work(s);
    return ok;
}
static void st_remove(void *u, int i)
{
    mps_store *s = u;
    if (i < 1 || i >= s->n || !menu_presets_remove)
        return;
    /* the preset the row shows, by its name as the store has it now (row i - 1: a scan since the row was drawn may have
     * moved the list under it, and the row's number alone deleted another's file) */
    menu_preset p;
    memset(&p, 0, sizeof p);
    if (menu_presets_get && menu_presets_get(s->pg.page, i - 1, &p) && !strcmp(p.name, s->row[i].name))
        menu_presets_remove(s->pg.page, i - 1);
    else
        fprintf(stderr, "menu presets: \"%s\" not deleted: the list moved under it\n", s->row[i].name);
    st_work(s);
}
const mps_source *mps_store_init(mps_store *s, const mps_page *pg)
{
    memset(s, 0, sizeof *s);
    s->pg = *pg;
    s->src = (mps_source){s, st_count, st_row, st_current, st_load, st_save, st_remove};
    s->dirty = 1;
    s->n = 1, s->cur = -1, s->said = -2;
    snprintf(s->row[0].name, sizeof s->row[0].name, "Default");
    return &s->src;
}

/* ==== MENU_PRESETS_TEST=1: a made-up list per page, in memory only ==== */
typedef struct test_list {
    int n, cur;
    mps_row row[MPS_MAX];
} test_list;
static test_list s_test[2];
static int s_test_ready[2];
static int t_count(void *u) { return ((test_list *)u)->n; }
static int t_row(void *u, int i, mps_row *out)
{
    const test_list *l = u;
    if (i < 0 || i >= l->n)
        return 0;
    *out = l->row[i];
    return 1;
}
static int t_current(void *u) { return ((test_list *)u)->cur; }
static void t_load(void *u, int i) { ((test_list *)u)->cur = i; }
static int t_save(void *u, const char *name)
{
    test_list *l = u;
    for (int i = 1; i < l->n; i++)
        if (!strcmp(l->row[i].name, name)) {
            l->cur = i;
            return 1;
        }
    if (l->n >= MPS_MAX)
        return 0;
    mps_row *r = &l->row[l->n];
    snprintf(r->name, sizeof r->name, "%s", name);
    snprintf(r->mode, sizeof r->mode, "%s", l->row[l->cur > 0 ? l->cur : 0].mode);
    r->state = MPS_OK;
    l->cur = l->n++;
    return 1;
}
static void t_remove(void *u, int i)
{
    test_list *l = u;
    if (i < 1 || i >= l->n)
        return;
    memmove(&l->row[i], &l->row[i + 1], sizeof l->row[0] * (size_t)(l->n - i - 1));
    l->n--;
    l->cur = l->cur == i ? -1 : l->cur > i ? l->cur - 1 : l->cur;
}
static mps_source s_test_src[2];
const mps_source *mps_test_source(int page, const char *default_mode)
{
    const char *e = getenv("MENU_PRESETS_TEST");
    if (!e || strcmp(e, "1") || page < 0 || page > 1)
        return NULL;
    if (!s_test_ready[page]) {
        static const mps_row made[] = {
            {"Friday Knockout", "Knockout", MPS_OK},   {"Death Race 29", "Death Race", MPS_OK},
            {"Tick Tally short", "Tick Tally", MPS_CHANGED}, {"League night", "Crown", MPS_OK},
            {"Old ladder", "Pit Duel", MPS_MISSING},
        };
        test_list *l = &s_test[page];
        memset(l, 0, sizeof *l);
        snprintf(l->row[0].name, sizeof l->row[0].name, "Default");
        snprintf(l->row[0].mode, sizeof l->row[0].mode, "%s", default_mode ? default_mode : "");
        l->n = 1;
        for (size_t i = 0; i < sizeof made / sizeof made[0]; i++)
            l->row[l->n++] = made[i];
        l->cur = 1;   /* (Friday Knockout in use) */
        s_test_src[page] = (mps_source){l, t_count, t_row, t_current, t_load, t_save, t_remove};
        s_test_ready[page] = 1;
        fprintf(stderr, "menu presets: MENU_PRESETS_TEST: the made-up list for %s\n", page ? "Practice" : "the lobby");
    }
    return &s_test_src[page];
}
