/* menu_coursepick.c: the course picker's cards (menu_coursepick.h; README.md "The course picker").
 *
 * Direction D (Theme.axaml): a line a venue, the venue's word in the display face at the left (two lines when it is
 * wider than its place), its courses after it in leaning frames (the plate's lean), cols a line, more lines under it.
 * Each card is its course's track in 3D from its own course file (menu_trackmap.c: read once on a thread of its own,
 * the card looked at turning slowly), the disc's venue picture for a course with no track to draw; its name under it,
 * on the green plate when it is the one chosen. The card looked at has the white ring (the pad's mark) and its track
 * pure white. A Shuffle card shows what races now under its word.
 *
 * Only the lines in view are drawn (mui_rows_visible over the lines' tops), and everything is cut to the band on the
 * CPU as well as by the scissor (band_in): the owner once saw a venue's word and a card over Course & Music's tabs.
 * The card's frame is cut at the band's edges, its track laid out on the whole card and shown inside the cut frame.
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
#include "menu_titleart.h"
#include "menu_trackmap.h"
#include "menu_coursepick.h"
#include "menu_tree.h"
#include "sim_demo.h"
#include "sim_image.h"

#define CARD_W 190.0f
#define CARD_H 106.0f
#define CARD_PITCH 206.0f
#define CARDS_DX 300.0f      /* the cards' left from the band's: the venues' words before them */
#define LINE_H 176.0f
#define SCROLL_LINE 58.0f    /* the wheel's and the pad's step (Course & Music's row) */
#define WELL 0x171917FFu

static uint32_t alpha(uint32_t c, float a)
{
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFF) * a + 0.5f);
}
static void caps(const char *s, char *o, size_t n)
{
    size_t i = 0;
    for (; s && s[i] && i + 1 < n; i++)
        o[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    o[i] = 0;
}
static uint32_t racing(void) { return sim_img_race(SIM_IMG_RACE_COURSE); }

/* "Port Town: Aero Dive" (Quick Play's names, the demo's list's, "Story: Chapter N", the game's table) as venue and
 * course */
void menu_course_words(uint32_t course, char *venue, size_t vn, char *track, size_t tn)
{
    const sim_demo_courses *ls[2] = {&sim_demo_courses_quickplay, sim_demo_courses_now()};
    const char *name = 0;
    for (int k = 0; k < 2 && !name; k++)
        for (uint32_t i = 0; i < ls[k]->n && !name; i++)
            if (ls[k]->at[i].stage == course)
                name = ls[k]->at[i].name;
    char own[64];
    if (!name && course >= 37 && course <= 45)
        snprintf(own, sizeof own, "Story: Chapter %u", course - 36), name = own;
    if (!name)
        name = menu_course_name(course, own, sizeof own);
    const char *c = strstr(name, ": ");
    if (c) {
        snprintf(venue, vn, "%.*s", (int)(c - name), name);
        snprintf(track, tn, "%s", c + 2);
    } else
        snprintf(venue, vn, "%s", name), snprintf(track, tn, "%s", "");
}

int cpk_all_courses(uint32_t *out, int max)
{
    int n = 0;
    const sim_demo_courses *q = &sim_demo_courses_quickplay;
    for (uint32_t i = 0; i < q->n && n < max; i++)
        out[n++] = q->at[i].stage;
    for (uint32_t c = 37; c <= 45 && n < max; c++) {
        int had = 0;
        for (int k = 0; k < n; k++)
            had |= out[k] == c;
        if (!had)
            out[n++] = c;
    }
    return n;
}

/* ---- the cards: a line a venue (cols a line, more go on under), Shuffle first ---- */
static void line_new(cpk_grid *g, const char *word)
{
    if (g->lines >= CPK_COURSES_MAX + 1)
        return;
    snprintf(g->line_word[g->lines], sizeof g->line_word[0], "%s", word);
    g->lines++;
}
static void cell_new(cpk_grid *g, uint32_t course, int col)
{
    if (g->cells >= CPK_COURSES_MAX + 1 || !g->lines)
        return;
    g->cell_course[g->cells] = course, g->cell_line[g->cells] = g->lines - 1, g->cell_col[g->cells] = col, g->cells++;
}

void cpk_grid_init(cpk_grid *g, int hit0, float width)
{
    memset(g, 0, sizeof *g);
    g->hit0 = hit0;
    const int cols = (int)((width - CARDS_DX + (CARD_PITCH - CARD_W)) / CARD_PITCH);
    g->cols = cols < 1 ? 1 : cols;
    mui_scroll_init(&g->sc, SCROLL_LINE, 0);
}

float cpk_grid_content_h(const cpk_grid *g) { return g->line_top[g->lines]; }

/* the scroll brought to show y0..y1 (12 over and under) */
static void into_view(cpk_grid *g, float y0, float y1)
{
    mui_scroll_set_content(&g->sc, cpk_grid_content_h(g), g->view);
    float t = g->sc.target;
    if (y0 - 12 < t)
        t = y0 - 12;
    if (y1 + 12 > t + g->view)
        t = y1 + 12 - g->view;
    const float mx = fmaxf(0, cpk_grid_content_h(g) - g->view);
    g->sc.target = t < 0 ? 0 : t > mx ? mx : t;
    if (opt_reduced())
        g->sc.offset = g->sc.target;
}

void cpk_grid_set(cpk_grid *g, const uint32_t *courses, int n, int shuffle, uint32_t chosen, float view, double now)
{
    uint32_t all[CPK_COURSES_MAX];
    if (!courses)
        n = cpk_all_courses(all, CPK_COURSES_MAX), courses = all;
    if (n > CPK_COURSES_MAX)
        n = CPK_COURSES_MAX;
    g->cells = g->lines = 0;
    g->chosen = chosen, g->view = view;
    if (shuffle) {
        line_new(g, "SHUFFLE");
        cell_new(g, CPK_SHUFFLE, 0);
    }
    int done[CPK_COURSES_MAX] = {0};
    for (int i = 0; i < n; i++) {
        if (done[i])
            continue;
        char v[48], t[48], vc[32];
        menu_course_words(courses[i], v, sizeof v, t, sizeof t);
        caps(v, vc, sizeof vc);
        line_new(g, vc);
        int col = 0;
        for (int k = i; k < n; k++) {
            char v2[48], t2[48];
            menu_course_words(courses[k], v2, sizeof v2, t2, sizeof t2);
            if (done[k] || strcmp(v, v2))
                continue;
            done[k] = 1;
            if (col == g->cols)
                line_new(g, ""), col = 0;
            cell_new(g, courses[k], col++);
        }
    }
    for (int l = 0; l <= g->lines; l++)
        g->line_top[l] = (float)l * LINE_H;
    /* the focus on the chosen card, the scroll at once where it shows */
    g->cell = 0, g->focus_t = now;
    for (int c = 0; c < g->cells; c++)
        if (g->cell_course[c] == chosen)
            g->cell = c;
    mui_scroll_init(&g->sc, SCROLL_LINE, 0);
    if (g->cells) {
        const int l = g->cell_line[g->cell];
        into_view(g, g->line_top[l], g->line_top[l + 1]);
    }
    g->sc.offset = g->sc.target;
}

void cpk_grid_choose(cpk_grid *g, uint32_t chosen) { g->chosen = chosen; }
uint32_t cpk_grid_focused(const cpk_grid *g) { return g->cells ? g->cell_course[g->cell] : CPK_SHUFFLE; }

/* Left and Right along the cards, Up and Down to the nearest of the line above or under */
static void cell_set(cpk_grid *g, int c, double now)
{
    if (c < 0 || c >= g->cells || c == g->cell)
        return;
    g->cell = c, g->focus_t = now;
    const int l = g->cell_line[c];
    into_view(g, g->line_top[l], g->line_top[l + 1]);
}
static void cell_line_step(cpk_grid *g, int dir, double now)
{
    const int l = g->cell_line[g->cell] + dir, col = g->cell_col[g->cell];
    int best = -1;
    for (int c = 0; c < g->cells; c++)
        if (g->cell_line[c] == l && (best < 0 || abs(g->cell_col[c] - col) < abs(g->cell_col[best] - col)))
            best = c;
    if (best >= 0)
        cell_set(g, best, now);
}

int cpk_grid_input(cpk_grid *g, uint32_t pr, double now, uint32_t *course)
{
    if (!g->cells)
        return 0;
    if (pr & MENU_BTN_UP)
        cell_line_step(g, -1, now);
    else if (pr & MENU_BTN_DOWN)
        cell_line_step(g, 1, now);
    else if (pr & MENU_BTN_LEFT)
        cell_set(g, g->cell - 1, now);
    else if (pr & MENU_BTN_RIGHT)
        cell_set(g, g->cell + 1, now);
    else if (pr & MENU_BTN_OK) {
        *course = g->cell_course[g->cell];
        return 1;
    }
    return 0;
}

int cpk_grid_owns(const cpk_grid *g, int item) { return item >= g->hit0 && item < g->hit0 + g->cells; }
int cpk_grid_hover(cpk_grid *g, int item, int apply, double now)
{
    if (!cpk_grid_owns(g, item))
        return 0;
    if (apply && item - g->hit0 != g->cell)
        g->cell = item - g->hit0, g->focus_t = now;
    return 1;
}
int cpk_grid_click(cpk_grid *g, int item, double now, uint32_t *course)
{
    if (!cpk_grid_owns(g, item))
        return 0;
    cell_set(g, item - g->hit0, now);
    *course = g->cell_course[g->cell];
    return 1;
}
void cpk_grid_wheel(cpk_grid *g, float turns)
{
    mui_scroll_set_content(&g->sc, cpk_grid_content_h(g), g->view);
    mui_scroll_wheel(&g->sc, turns);
}
void cpk_grid_update(cpk_grid *g, double dt)
{
    mui_scroll_set_content(&g->sc, cpk_grid_content_h(g), g->view);
    mui_scroll_update(&g->sc, 0, dt);
    if (opt_reduced())
        g->sc.offset = g->sc.target;
}

/* ---- drawing, in the flat 1080ths ---- */
static const cpk_band *s_b;
static int band_in(float y0, float y1) { return y0 >= s_b->y0 && y1 <= s_b->y1; }
static void vert(menu_gx_vert *v, float x, float y, uint32_t c, float s, float t)
{
    v->x = m2_x_efb(x), v->y = m2_y_efb(y), v->z = -0.5f, v->rgba = c, v->s = s, v->t = t;
}
void cpk_lean_quad(float x, float y0, float y1, float w, uint32_t c)
{
    const float d = (y1 - y0) * MT.plate_lean;
    const float p[4][2] = {{x + d, y0}, {x + d + w, y0}, {x + w, y1}, {x, y1}};
    m2_poly(p, 4, c);
}
static void lean_ring(float x, float y0, float y1, float w, float g, uint32_t c)
{
    const float d = (y1 - y0) * MT.plate_lean, dg = g * MT.plate_lean;
    const float a[2] = {x + d - g + dg, y0 - g}, b[2] = {x + d + w + g + dg, y0 - g}, e[2] = {x + w + g - dg, y1 + g},
                f[2] = {x - g - dg, y1 + g};
    m2_line(a[0], a[1], b[0], b[1], 2, c);
    m2_line(b[0], b[1], e[0], e[1], 2, c);
    m2_line(e[0], e[1], f[0], f[1], 2, c);
    m2_line(f[0], f[1], a[0], a[1], 2, c);
}
/* a course's picture (the disc's, without its black bars) in the leaning frame, cut to its shape and the band */
static void art(uint32_t course, float x, float y0, float y1, float w, float a)
{
    float uv[4];
    const menu_gx_image im = title_art_venue(course ? (int)course : -1, uv);
    const float d = (y1 - y0) * MT.plate_lean, bw = w + d, bh = y1 - y0;
    if (!im) {
        if (band_in(y0, y1))
            cpk_lean_quad(x, y0, y1, w, alpha(WELL, a));
        return;
    }
    const float A = 640.0f / (480.0f * (uv[3] - uv[1])), B = bw / bh;
    float s0 = uv[0], s1 = uv[2], t0 = uv[1], t1 = uv[3];
    if (B < A) {
        const float c = (1 - B / A) / 2 * (s1 - s0);
        s0 += c, s1 -= c;
    } else {
        const float c = (1 - A / B) / 2 * (t1 - t0);
        t0 += c, t1 -= c;
    }
    /* cut at the band's edges: the leaning sides' x at the cut, the picture's t with it */
    const float c0 = fmaxf(y0, s_b->y0), c1 = fminf(y1, s_b->y1);
    if (!(c1 > c0))
        return;
    const float k0 = (c0 - y0) / bh, k1 = (c1 - y0) / bh;
    const float X[4] = {x + d * (1 - k0), x + d * (1 - k0) + w, x + d * (1 - k1) + w, x + d * (1 - k1)}, Y[4] = {c0, c0, c1, c1};
    menu_gx_vert v[4];
    const uint32_t tint = alpha(0xFFFFFFFFu, a * s_b->fold_a);
    for (int k = 0; k < 4; k++) {
        const float px = s_b->fold_x0 + (X[k] - s_b->fold_x0) * s_b->fold;
        vert(&v[k], px, Y[k], tint, s0 + (s1 - s0) * (X[k] - x) / bw, t0 + (t1 - t0) * (Y[k] - y0) / bh);
    }
    menu_gx_draw(MENU_GX_QUADS, v, 4, im);
}
/* a course's track in 3D on its card (menu_trackmap.c: from the course's own file, turning while looked at), in the
 * leaning frame; the disc's picture of its venue where the course has no track to draw. lit 0..1: the card looked at
 * (its track white, turning past half) */
static void track(uint32_t card, float x, float y0, float y1, float w, float a, float lit, double now)
{
    const uint32_t course = card ? card : racing();
    const float d = (y1 - y0) * MT.plate_lean;
    /* the frame cut at the band (the track stays laid out on the whole card; menu_trackmap.c hides it outside the
     * frame) */
    const float c0 = fmaxf(y0, s_b->y0), c1 = fminf(y1, s_b->y1), k0 = (c0 - y0) / (y1 - y0), k1 = (c1 - y0) / (y1 - y0);
    if (!(c1 > c0))
        return;
    const float X[4] = {x + d * (1 - k0), x + d * (1 - k0) + w, x + d * (1 - k1) + w, x + d * (1 - k1)}, Y[4] = {c0, c0, c1, c1};
    trackmap_card c;
    for (int k = 0; k < 4; k++)
        c.corner[k][0] = m2_x_efb(X[k]), c.corner[k][1] = m2_y_efb(Y[k]);
    c.cx = m2_x_efb(x + (d + w) / 2), c.cy = m2_y_efb((y0 + y1) / 2);
    c.ax = m2_x_efb(x + 1) - m2_x_efb(x), c.ay = m2_y_efb(1) - m2_y_efb(0);
    c.half_w = w / 2 - 8, c.half_h = (y1 - y0) / 2 - 7;
    const float l = lit < 0 ? 0 : lit > 1 ? 1 : lit;
    /* (the colour itself made darker with the fade too: the track's list draws its tint's alpha only where it blends) */
    const float k = a < 0 ? 0 : a > 1 ? 1 : a;
    const uint32_t g = (uint32_t)((0xC4 + (0xFF - 0xC4) * l) * k + 0.5f), gg = (uint32_t)((0xC8 + (0xFF - 0xC8) * l) * k + 0.5f);
    c.ground = alpha(WELL, a), c.tint = alpha(g << 24 | gg << 16 | g << 8 | 0xFFu, a);
    c.turning = l > 0.5f && !opt_reduced(), c.now = now;
    if (trackmap_draw(course, &c) < 0)
        art(card, x, y0, y1, w, a * (0.78f + 0.22f * l));
}

/* ---- a course's tile (menu_coursepick.h cpk_tile_draw): the one drawing of a course wherever one is chosen ---- */
void cpk_tile_draw(const cpk_tile *t, const cpk_band *b, double now)
{
    s_b = b;
    const float d = (t->y1 - t->y0) * MT.plate_lean;
    if (t->course == CPK_TILE_NONE) {
        if (band_in(t->y0, t->y1))
            cpk_lean_quad(t->x, t->y0, t->y1, t->w, alpha(WELL, t->a));
    } else
        track(t->course, t->x, t->y0, t->y1, t->w, t->a, t->lit, now);
    if (t->word && t->word[0] && band_in(t->y0, t->y1)) {   /* a word over it: over a track, a veil under the word */
        if (t->course != CPK_TILE_NONE)
            cpk_lean_quad(t->x, t->y0, t->y1, t->w, alpha(0x000000A0u, t->a));
        m2_tx(t->x + (t->w + d) / 2, (t->y0 + t->y1) / 2, MENU_DISPLAY, t->word, t->word_size, 2, alpha(TC(MENU_WHITE), t->a));
    }
    const float ring = t->rim + (1 - t->rim) * (t->lit < 0 ? 0 : t->lit > 1 ? 1 : t->lit);
    if (ring > 0.004f && band_in(t->y0 - 8, t->y1 + 8))
        lean_ring(t->x, t->y0, t->y1, t->w, 6, alpha(TC(MENU_WHITE), t->a * ring));
}

void cpk_grid_draw(cpk_grid *g, const cpk_band *b, double now)
{
    s_b = b;
    const float off = g->sc.offset;
    mui_scroll s = g->sc;
    s.view = b->y1 - b->y0;
    int first, end;
    mui_rows_visible(&s, g->line_top, g->lines, &first, &end);
    menu_gx_clip_push(m2_x_efb(b->x0), m2_y_efb(b->y0 - 8), m2_x_efb(b->x1), m2_y_efb(b->y1));
    const uint32_t white = TC(MENU_WHITE), green = TC(MENU_ACCENT), black = TC(MENU_BLACK);
    const float a = b->a, cards_x0 = b->x0 + CARDS_DX;
    /* the driver's tree: the cards by course number (cards/course_N; Shuffle cards/shuffle), the one looked at focused,
     * the chosen one selected; count all the cards, first the first of the lines drawn */
    if (MT_ON) {
        int first_card = g->cells;
        for (int c = 0; c < g->cells; c++)
            if (g->cell_line[c] >= first && c < first_card)
                first_card = c;
        mt_push("cards", MT_LIST, NULL, 0, MT_FOCUSED);
        mt_list(g->cells, first_card);
    }
    for (int l = first; l < end; l++) {
        const float y0 = b->y0 + g->line_top[l] - off + 14, y1 = y0 + CARD_H;
        if (g->line_word[l][0] && band_in(y0 + CARD_H / 2 - 40, y0 + CARD_H / 2 + 40)) {   /* the venue's word: two lines when it is wider than its place */
            const float size = 34, room = CARDS_DX - 70;
            char w1[32], *sp;
            snprintf(w1, sizeof w1, "%s", g->line_word[l]);
            if (m2_tw(MENU_DISPLAY, w1, size) > room && (sp = strchr(w1, ' '))) {
                *sp = 0;
                m2_tx(b->x0 + 40, y0 + CARD_H / 2 - 20, MENU_DISPLAY, w1, size, 0, white);
                m2_tx(b->x0 + 40, y0 + CARD_H / 2 + 18, MENU_DISPLAY, sp + 1, size, 0, white);
            } else
                m2_tx(b->x0 + 40, y0 + CARD_H / 2, MENU_DISPLAY, w1, size, 0, white);
        }
        for (int c = 0; c < g->cells; c++) {
            if (g->cell_line[c] != l)
                continue;
            const uint32_t course = g->cell_course[c];
            const int at = c == g->cell, chosen = course == g->chosen;
            const float x = cards_x0 + (float)g->cell_col[c] * CARD_PITCH;
            const cpk_tile tile = {course, x, y0, y1, CARD_W - CARD_H * MT.plate_lean, a, at ? 1.0f : 0.0f, 0,
                                   course == CPK_SHUFFLE ? "SHUFFLE" : NULL, 34};   /* (Shuffle: its word over what races now) */
            cpk_tile_draw(&tile, b, now);
            char v[48], t[48];
            if (course != CPK_SHUFFLE)
                menu_course_words(course, v, sizeof v, t, sizeof t);
            else {
                char rv[48], rt[48];
                menu_course_words(racing(), rv, sizeof rv, rt, sizeof rt);
                snprintf(t, sizeof t, "Now %s", rt[0] ? rt : rv);
            }
            const float ty = y1 + 30, tw = fminf(m2_tw(MENU_UI, t, 26), CARD_W - 4);
            if (chosen && band_in(ty - 19, ty + 19))
                m2_plate(x - 8, ty, tw + 26, 38, green);
            if (band_in(ty - 16, ty + 16))
                m2_tx(x + 4, ty, MENU_UI, t, 26, 0, chosen ? black : at ? white : TC(MENU_DIM));
            const float h0 = fmaxf(y0 - 10, b->y0), h1 = fminf(ty + 22, b->y1);
            if (h1 > h0) {
                m2_hit(g->hit0 + c, x - 8, h0, x + CARD_PITCH - 8, h1);
                mt_node(course == CPK_SHUFFLE ? "shuffle" : mt_k("course_%u", course), MT_CARD, t, g->hit0 + c,
                        MT_IF(at, MT_FOCUSED) | MT_IF(chosen, MT_SELECTED), course != CPK_SHUFFLE ? v : NULL);
            }
        }
    }
    mt_pop();
    menu_gx_clip_pop();
}
