/* menu_ppick.c: the parts picker (menu_ppick.h; GARAGE.md "The parts picker"). The grid that was PARTS'
 * (garagebuild2: README.md "The Garage's stations"), made one element with the pilots as its fourth kind.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_ppick.h"
#include "menu_tree.h"
#include "menu_2d.h"
#include "menu_glyph.h"
#include "menu_gx.h"
#include "menu_progress.h"

#define WHITE TC(MENU_WHITE)
#define DIM TC(MENU_DIM)
#define GREEN TC(MENU_ACCENT)
#define COLS 5
#define ROWS 5
#define PIMG 34.0f                           /* half a part's picture's height at rest */

static const char *const s_kind[PPICK_KINDS] = {"BODY", "COCKPIT", "BOOSTER", "PILOT"};
static char s_name[75][40];
static float s_weight[75];
static char s_grade[75][8];
static int s_ok;

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float ease(float x)
{
    if (opt_reduced())                              /* Options' Reduced motion: a slide or a fade is at once */
        return x < 0 ? 0.0f : 1.0f;
    x = clamp01(x);
    return 1 - (1 - x) * (1 - x) * (1 - x);
}
static void parts_read(void)
{
    if (s_ok)
        return;
    for (int p = 0; p < 75; p++) {
        int g = 0;
        garage_part_name(p, s_name[p], sizeof s_name[p]);
        if (garage_part_stats(p, &s_weight[p], &g, s_grade[p], sizeof s_grade[p]) != 0)
            s_weight[p] = 0, s_grade[p][0] = 0;
    }
    s_ok = 1;
}
const char *ppick_part_name(int p)
{
    parts_read();
    return p >= 0 && p < 75 ? s_name[p] : "";
}

const char *ppick_part_grade(int p)
{
    parts_read();
    return p >= 0 && p < 75 ? s_grade[p] : "";
}
float ppick_part_weight(int p)
{
    parts_read();
    return p >= 0 && p < 75 ? s_weight[p] : 0;
}

static mpick_cfg pilots_cfg(const ppick *p)
{
    mpick_cfg c = {0};
    c.x = p->x, c.y = p->y, c.cols = COLS, c.rows = ROWS, c.cell_w = p->cell_w, c.cell_h = p->cell_h, c.gap = 14;
    c.shelves = MPICK_SHELF_BIT(MPICK_STOCK), c.hit_base = p->hit_base + 0x40;
    return c;
}
void ppick_open(ppick *p, const garage_build *b, float x, float y, int hit_base, double now)
{
    parts_read();
    const int kind = p->kind;
    p->x = x, p->y = y, p->hit_base = hit_base, p->cell_w = 128, p->cell_h = 112;
    p->kind = kind >= 0 && kind < PPICK_KINDS ? kind : 0, p->kind_dir = 0, p->cell_from = -1;
    p->rest_t = now, p->kind_t0 = -1e9;
    for (int k = 0; k < 3; k++)
        p->focus[k] = b && b->custom ? b->part[k] - 25 * k : 0;
    garage_build pb = {0};
    pb.machine = b ? b->pilot : 0;
    const mpick_cfg c = pilots_cfg(p);
    mpick_open(&p->pilots, &c, &pb, now);
    mpick_chosen(&p->pilots, &pb);
}
void ppick_kind(ppick *p, int k, const garage_build *b, double now)
{
    k = k < 0 ? 0 : k >= PPICK_KINDS ? PPICK_KINDS - 1 : k;
    if (k == p->kind)
        return;
    p->kind_dir = k > p->kind ? 1 : -1, p->kind = k, p->kind_t0 = now, p->rest_t = now, p->cell_from = -1;
    if (k < 3 && b)
        p->focus[k] = b->part[k] - 25 * k;
    if (k == PPICK_PILOT && b) {
        garage_build pb = {0};
        pb.machine = b->pilot;
        const mpick_cfg c = pilots_cfg(p);
        mpick_open(&p->pilots, &c, &pb, now);
        mpick_chosen(&p->pilots, &pb);
    }
}
int ppick_focus(const ppick *p, int *kind)
{
    *kind = p->kind;
    if (p->kind == PPICK_PILOT) {
        const garage_build *b = mpick_focus(&p->pilots, NULL);
        return b ? b->machine : 0;
    }
    return 25 * p->kind + p->focus[p->kind];
}
double ppick_rested(const ppick *p, double now)
{
    return p->kind == PPICK_PILOT ? mpick_rested(&p->pilots, now) : now - p->rest_t;
}
void ppick_with_focus(const ppick *p, const garage_build *b, garage_build *c)
{
    *c = *b;
    int k;
    const int f = ppick_focus(p, &k);
    if (k == PPICK_PILOT)
        c->pilot = f;
    else if (c->part[k] != f)               /* (the fitted one keeps its colours) */
        c->part[k] = f, c->colour[k] = 0, c->paint[k] = 0;
}
static void focus_to(ppick *p, double now, int i)
{
    i = i < 0 ? 0 : i > 24 ? 24 : i;
    if (i != p->focus[p->kind])
        p->cell_from = p->focus[p->kind], p->focus[p->kind] = i, p->rest_t = now;
}
int ppick_input(ppick *p, const garage_build *b, double now, uint32_t pr)
{
    if (pr & (MENU_BTN_L | MENU_BTN_R)) {
        const int k = p->kind + ((pr & MENU_BTN_R) ? 1 : -1);
        if (k >= 0 && k < PPICK_KINDS) {
            ppick_kind(p, k, b, now);
            return PPICK_KIND;
        }
        return PPICK_NONE;
    }
    if (p->kind == PPICK_PILOT) {
        const int r = mpick_input(&p->pilots, now, pr & ~(MENU_BTN_L | MENU_BTN_R));
        return r == MPICK_PICKED ? PPICK_PICKED : r == MPICK_REFUSED ? PPICK_REFUSED : r == MPICK_MOVED ? PPICK_MOVED : PPICK_NONE;
    }
    const int i = p->focus[p->kind];
    if ((pr & MENU_BTN_UP) && i >= COLS)
        focus_to(p, now, i - COLS);
    if ((pr & MENU_BTN_DOWN) && i + COLS < 25)
        focus_to(p, now, i + COLS);
    if ((pr & MENU_BTN_LEFT) && i % COLS > 0)
        focus_to(p, now, i - 1);
    if ((pr & MENU_BTN_RIGHT) && i % COLS < COLS - 1)
        focus_to(p, now, i + 1);
    if (pr & MENU_BTN_OK)
        return progress_part_locked(25 * p->kind + p->focus[p->kind]) ? PPICK_REFUSED : PPICK_PICKED;
    return p->focus[p->kind] != i ? PPICK_MOVED : PPICK_NONE;
}

/* ---- drawing ---- */
enum { H_CELL = 0, H_KIND = 0x30, H_L = 0x38, H_R = 0x39 };
/* the marks (owner 2026-11-16, no boxes, as the machine picker's): the fitted part has D's green round its own
 * silhouette, the focus the pad's mark in white (the fitted one focused keeps its green), menu_gx_edge_* from the part
 * picture's alpha, laid before the picture */
#define EDGE_ROOM 8.0f                       /* EFB pixels round a picture for its ring */
/* a kept outline's id: what it is made from, and a second's count (made again once a second, as the machine picker's) */
static uint32_t edge_id(double now, uint32_t from) { return from * 2654435761u ^ (uint32_t)now * 40503u ^ 1u; }
/* the one per-cell draw path: part pt in its cell, grown by f when focused, its letter and its weight against the
 * fitted; `mark` the outline's colour (alpha its strength, 0 none); 1 when the cell's outline was laid */
static int part_cell(ppick *p, double now, int pt, int fitted, float x0, float y0, float f, uint32_t mark)
{
    int edged = 0;
    const float cx = x0 + p->cell_w / 2, cy = y0 + PIMG + 4, h = PIMG * (1 + 0.12f * f);
    const int locked = progress_part_locked(pt);
    double t0 = 0;
    const int im = mpick_part_thumb(pt, &t0);
    if (im && !menu_gx_mask_pass) {
        const float in = clamp01((float)(now - t0) / 0.2f);
        static const float inner[4] = {2.0f / GARAGE_PART_W, 2.0f / GARAGE_PART_H, (GARAGE_PART_W - 2.0f) / GARAGE_PART_W,
                                       (GARAGE_PART_H - 2.0f) / GARAGE_PART_H};
        const float hw = h * (float)GARAGE_PART_W / (float)GARAGE_PART_H;
        if (in > 0) {
            const float ex0 = m2_x_efb(cx - hw), ey0 = m2_y_efb(cy - h), ex1 = m2_x_efb(cx + hw), ey1 = m2_y_efb(cy + h);
            const float k = (float)(mark & 0xFFu) / 255.0f * ease(in);
            uint32_t er[4];
            menu_gx_edge *e = &p->edge[pt % 25];
            if (k > 0.004f && menu_gx_rect_exact(ex0 - EDGE_ROOM, ey0 - EDGE_ROOM, ex1 + EDGE_ROOM, ey1 + EDGE_ROOM, er) &&
                menu_gx_edge_image(e, er, ex0, ey0, ex1, ey1, im, inner,
                                   edge_id(now, (uint32_t)im * 2654435761u ^ (uint32_t)(t0 * 1000.0)), 0))
                menu_gx_edge_lay(e, (mark & 0xFFFFFF00u) | (uint32_t)(255 * (k > 1 ? 1 : k) + 0.5f)), edged = 1;
            menu_gx_image_rect(ex0, ey0, ex1, ey1, im, inner,
                               (locked ? 0x24282400u : 0xFFFFFF00u) | (uint32_t)(255 * ease(in)));
        }
    }
    m2_hit(p->hit_base + H_CELL + pt % 25, x0, y0, x0 + p->cell_w, y0 + p->cell_h);
    if (locked)
        return edged;
    char wt[16];
    if (pt == fitted)
        snprintf(wt, sizeof wt, "Fitted");
    else
        snprintf(wt, sizeof wt, "%+d", (int)lrintf(s_weight[pt] - s_weight[fitted]));
    const char *g = s_grade[pt];
    const float wl = m2_tw(MENU_DISPLAY, g, 32), ww = m2_tw(MENU_UI, wt, 30), x = cx - (wl + 10 + ww) / 2;
    const float y = y0 + 2 * PIMG + 22;   /* (inside the focus ring) */
    m2_tx(x, y, MENU_DISPLAY, g, 32, 0, g[0] == 'A' ? GREEN : WHITE);
    m2_tx(x + wl + 10, y, MENU_UI, wt, 30, 0, pt == fitted ? WHITE : DIM);
    return edged;
}
static void draw(ppick *p, const garage_build *b, double now, float fold, float a);
void ppick_draw(ppick *p, const garage_build *b, double now, float fold, float a)
{
    if (fold < 0.02f || a < 0.004f)
        return;
    /* the driver's tree: PAGE/parts, its kinds by key (kinds/body ...), the grid's parts by their part id (part_0 ..
     * part_74), PILOT's grid the machine picker's (parts/pilots/grid/machine_N: a pilot is their own machine's number) */
    mt_push("parts", MT_PANEL, NULL, 0, 0);
    draw(p, b, now, fold, a);
    mt_pop();
}
static void draw(ppick *p, const garage_build *b, double now, float fold, float a)
{
    /* the kinds: L, BODY COCKPIT BOOSTER PILOT, R; the open one white with D's bar */
    const float y = p->y - 72;
    m2_group(p->x, fold, a);
    float x = p->x + 22;
    const float cap = menu_label_cap(MENU_DISPLAY, 34);
    float gw = menu_button_glyph_width(MENU_BTN_L, cap);
    menu_button_glyph(MENU_BTN_L, p->x + (x - gw / 2 - p->x) * fold, y, cap, a);
    m2_hit(p->hit_base + H_L, x - 28, y - 28, x + 28, y + 28);
    static const char *const kind_key[PPICK_KINDS] = {"body", "cockpit", "booster", "pilot"};
    mt_push("kinds", MT_LIST, NULL, 0, 0);
    mt_node("prev", MT_BUTTON, NULL, p->hit_base + H_L, 0, NULL);
    x += 22 + 26;
    for (int q = 0; q < PPICK_KINDS; q++) {
        const int on = q == p->kind;
        const float w = m2_tw(MENU_DISPLAY, s_kind[q], 38);
        m2_tx(x, y, MENU_DISPLAY, s_kind[q], 38, 0, on ? WHITE : MENU_FAINT);
        if (on)
            m2_plate(x, y + 42, w, 8, WHITE);
        m2_hit(p->hit_base + H_KIND + q, x - 8, y - 34, x + w + 8, y + 52);
        mt_node(kind_key[q], MT_TAB, s_kind[q], p->hit_base + H_KIND + q, MT_IF(on, MT_SELECTED), NULL);
        x += w + 36;
    }
    x += -36 + 26 + 22;
    gw = menu_button_glyph_width(MENU_BTN_R, cap);
    menu_button_glyph(MENU_BTN_R, p->x + (x - gw / 2 - p->x) * fold, y, cap, a);
    m2_hit(p->hit_base + H_R, x - 28, y - 28, x + 28, y + 28);
    mt_node("next", MT_BUTTON, NULL, p->hit_base + H_R, 0, NULL);
    mt_pop();
    const float sk = ease((float)((now - p->kind_t0) / 0.2));
    if (p->kind == PPICK_PILOT) {
        garage_build pb = {0};
        pb.machine = b->pilot;
        mpick_chosen(&p->pilots, &pb);
        p->pilots.cfg.x = p->x + (1 - sk) * 90.0f * (float)p->kind_dir;
        mt_push("pilots", MT_PANEL, NULL, 0, 0);
        mpick_draw(&p->pilots, now, fold, a * sk, 1);
        mt_pop();
        const garage_build *f = mpick_focus(&p->pilots, NULL);
        if (f) {                              /* the pilot's name under the grid */
            char up[48];
            snprintf(up, sizeof up, "%s", mpick_pilot(f->machine));
            for (char *c = up; *c; c++)
                *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
            m2_group(p->x, fold, a);
            m2_tx(p->x + 10, p->y + ROWS * p->cell_h + 30, MENU_DISPLAY, up, 40, 0, f->machine == b->pilot ? GREEN : WHITE);
            mt_node("pilot_name", MT_TEXT, up, 0, MT_IF(f->machine == b->pilot, MT_SELECTED), NULL);
        }
        m2_group(0, 1, 1);
        return;
    }
    const int k = p->kind, fitted = b->part[k], cur = p->focus[k];
    const float fk = ease((float)((now - p->rest_t) / 0.12));
    unsigned edged = 0;
    mt_push("grid", MT_LIST, NULL, 0, MT_FOCUSED);
    mt_list(ROWS * COLS, 0);
    for (int r = 0; r < ROWS; r++) {
        const float rk = ease((float)((now - p->kind_t0 - r * 0.02) / 0.2));
        m2_group(p->x, fold, a * rk);
        for (int c = 0; c < COLS; c++) {
            const int i = r * COLS + c, pt = 25 * k + i;
            const float f = i == cur ? fk : i == p->cell_from ? 1 - fk : 0;
            const uint32_t mark = pt == fitted ? (GREEN & 0xFFFFFF00u) | 0xFFu
                                  : i == cur && fk > 0.004f ? (WHITE & 0xFFFFFF00u) | (uint32_t)(255 * fk) : 0;
            if (part_cell(p, now, pt, fitted, p->x + c * p->cell_w + (1 - rk) * 90.0f * (float)p->kind_dir,
                          p->y + r * p->cell_h, f, mark))
                edged |= 1u << i;
            mt_node(mt_k("part_%d", pt), MT_ITEM, s_name[pt], p->hit_base + H_CELL + i,
                    MT_IF(i == cur, MT_FOCUSED) | MT_IF(pt == fitted, MT_SELECTED) | MT_IF(progress_part_locked(pt), MT_DISABLED),
                    progress_part_locked(pt) ? NULL
                    : pt == fitted ? mt_k("%s Fitted", s_grade[pt])
                                   : mt_k("%s %+d", s_grade[pt], (int)lrintf(s_weight[pt] - s_weight[fitted])));
        }
    }
    mt_pop();
    for (int i = 0; i < 25 && !menu_gx_mask_pass; i++)   /* (an outline no cell shows now: let go) */
        if (!(edged >> i & 1) && p->edge[i].mask)
            menu_gx_edge_free(&p->edge[i]);
    /* under the grid: a locked part's LOCKED and why, else what the machine BECOMES with the focused part */
    m2_group(p->x, fold, a);
    const int pt = 25 * k + cur;
    const float ly = p->y + ROWS * p->cell_h + 30;
    if (progress_part_locked(pt)) {
        const progress_entry *m = progress_part(pt);
        char why[64];
        if (m && m->offered)
            snprintf(why, sizeof why, "In the Shop for %d tickets", m->price);
        else
            snprintf(why, sizeof why, "Not in the Shop yet");
        m2_tx(p->x + 10, ly, MENU_DISPLAY, "LOCKED", 38, 0, DIM);
        m2_tx(p->x + 10 + m2_tw(MENU_DISPLAY, "LOCKED", 38) + 28, ly + 2, MENU_UI, why, 30, 0, DIM);
        mt_node("detail", MT_TEXT, "LOCKED", 0, MT_DISABLED, why);
    } else {
        m2_tx(p->x + 10, ly, MENU_UI, s_name[pt], 32, 0, pt == fitted ? WHITE : DIM);
        mt_node("detail", MT_TEXT, s_name[pt], 0, 0, NULL);
    }
    m2_group(0, 1, 1);
}
int ppick_hover(ppick *p, int id, int apply, double now)
{
    const int k = id - p->hit_base;
    if (p->kind == PPICK_PILOT && k >= 0x40)
        return mpick_hover(&p->pilots, id, apply, now);
    if (k < H_CELL || k >= H_CELL + 25 || p->kind == PPICK_PILOT)
        return 0;
    if (apply)
        focus_to(p, now, k - H_CELL);
    return 1;
}
uint32_t ppick_click(ppick *p, int id, uint32_t btn, const garage_build *b, double now)
{
    const int k = id - p->hit_base, wheel = btn != MENU_BTN_OK;
    if (k >= 0x40 && p->kind == PPICK_PILOT)
        return mpick_click(&p->pilots, id, btn, now);
    if (wheel)
        return 0;
    if (k >= H_CELL && k < H_CELL + 25 && p->kind < 3) {
        if (k - H_CELL == p->focus[p->kind])
            return MENU_BTN_OK;
        focus_to(p, now, k - H_CELL);
        return 0;
    }
    if (k >= H_KIND && k < H_KIND + PPICK_KINDS) {
        ppick_kind(p, k - H_KIND, b, now);
        return 0;
    }
    return k == H_L ? MENU_BTN_L : k == H_R ? MENU_BTN_R : 0;
}
