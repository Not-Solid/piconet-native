/* menu_tags.c: the name tags drawn (app/app_tags.h decides which, where, how big and how strong; every number of the look is
 * there, TAGS_LOOK_*). Our type and shapes, flat, in the HUD's own piece at the post point (menu.c menu_hud_piece: under the
 * game's HUD and all of ours): a soft dark backing with round corners and a small point toward the machine, the player's name in
 * MENU_UI, a mode's word above it in its colour. An ordinary tag is drawn at its anchor's depth in the scene, every pixel of it
 * tested (menu_gx_2d_at: a wall in front hides it, backing and words alike); a tag holding a mode's word is tested at the nearest
 * depth a tag can be (the old routine's: so no wall hides it). The
 * names farthest first, the mode tags last (over them), as the old routine's sort by depth. Each tag's draws carry its flat slot's
 * mark (menu_gx_flat_slot), so a picture between at high refresh shows it where that picture has its machine, at its depth there.
 * Nothing restyles the machine; no colour by racer.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <string.h>

#include "menu.h"
#include "menu_2d.h"
#include "menu_glyph.h"
#include "menu_gx.h"
#include "menu_internal.h"
#include "app_tags.h"

__attribute__((weak)) int app_tags_frame(app_tag *out, int most);   /* (weak: a menu built without the program) */
__attribute__((weak)) int app_beams_frame(app_beam *out, int most);

static app_tag s_tags[APP_TAGS_MOST];
static int s_n;
static app_beam s_beams[APP_BEAMS_MOST];   /* a game mode's beams (app_tags.h: who, where and every number of the look) */
static int s_nb;

int mtg_take(void)
{
    s_n = app_tags_frame ? app_tags_frame(s_tags, APP_TAGS_MOST) : 0;
    s_nb = app_beams_frame ? app_beams_frame(s_beams, APP_BEAMS_MOST) : 0;
    return s_n + s_nb;
}

static uint32_t rgba(uint32_t rgb, float a)
{
    const float c = a < 0 ? 0 : a > 1 ? 1 : a;
    return rgb << 8 | (uint32_t)lrintf(c * 255.0f);
}

/* one tag at (x, y), 1080ths: the point's tip there, the backing above it */
static void one(const app_tag *t, float x, float y)
{
    const int both = t->name[0] && t->mode[0];
    const char *main_words = t->name[0] ? t->name : t->mode;
    const float T = TAGS_LOOK_TEXT * t->size, Tm = T * TAGS_LOOK_MODE_TEXT;
    const float main_size = t->name[0] ? T : Tm;
    const float cap = menu_label_cap(MENU_UI, main_size), cap_m = both ? menu_label_cap(MENU_UI, Tm) : 0;
    const float w_main = m2_tw(MENU_UI, main_words, main_size), w_mode = both ? m2_tw(MENU_UI, t->mode, Tm) : 0;
    const float pad_x = TAGS_LOOK_PAD_X * T, pad_y = TAGS_LOOK_PAD_Y * T, gap = both ? TAGS_LOOK_LINE_GAP * T : 0;
    const float w = (w_main > w_mode ? w_main : w_mode) + 2 * pad_x, h = cap + cap_m + gap + 2 * pad_y;
    const float point = TAGS_LOOK_POINTER * T, tip = y - TAGS_LOOK_LIFT * T;
    const float y1 = tip - point, y0 = y1 - h, x0 = x - w / 2, x1 = x + w / 2;
    m2_group(0, 1, t->alpha);
    const uint32_t back = rgba(TAGS_LOOK_BACKING, TAGS_LOOK_BACKING_A);
    m2_rrect(x0, y0, x1, y1, TAGS_LOOK_RADIUS * h, back);
    if (point > 0.5f) {
        const float p[3][2] = {{x - point, y1 - 0.5f}, {x + point, y1 - 0.5f}, {x, tip}};
        m2_poly(p, 3, back);
    }
    float line = y0 + pad_y;
    if (both) {   /* the mode's word above the name, in the mode's colour */
        m2_tx(x, line + cap_m / 2, MENU_UI, t->mode, Tm, 2, rgba(TAGS_MODE_COLOUR, 1));
        line += cap_m + gap;
    }
    m2_tx(x, line + cap / 2, MENU_UI, main_words, main_size, 2, rgba(t->name[0] ? TAGS_LOOK_NAME : TAGS_MODE_COLOUR, 1));
}

/* (APP_TEST_TAGS=probe / cover, a test's: app_tags.h) the walls' probes and the HUD order's cover, in colours no picture of the
 * race has in a square: a square at the anchor tested at its depth (blue), and at the point under the machine one tested at that
 * point's depth, a name's rule (green: the road in front of it hides it), beside one tested at the nearest depth, a mode tag's rule
 * (magenta: the road never hides it); the cover magenta over everything, no depth test */
#define PROBE_ANCHOR 0x0000FFu
#define PROBE_UNDER 0x00FF00u
#define PROBE_THROUGH 0xFF00FFu
static void square(float x, float y, float side, float W, float ew, float eh, uint32_t rgb)
{
    const float sx = side * W / ew, sy = side * 1080.0f / eh, cx = x * W / ew, cy = y * 1080.0f / eh;
    const float p[4][2] = {{cx - sx / 2, cy - sy / 2}, {cx + sx / 2, cy - sy / 2}, {cx + sx / 2, cy + sy / 2}, {cx - sx / 2, cy + sy / 2}};
    m2_poly(p, 4, rgba(rgb, 1));
}
static void probe(const app_tag *t, float W, float ew, float eh)
{
    const float s = APP_TAGS_PROBE_PX;
    m2_group(0, 1, 1);
    menu_gx_2d_at(t->zdepth);
    square(t->x, t->y, s, W, ew, eh, PROBE_ANCHOR);
    if (t->bx > -1e3f) {
        menu_gx_2d_at(t->bz);
        square(t->bx - s * 0.75f, t->by, s, W, ew, eh, PROBE_UNDER);
        menu_gx_2d_at(t->bn);
        square(t->bx + s * 0.75f, t->by, s, W, ew, eh, PROBE_THROUGH);
    }
}

/* A GAME MODE'S BEAMS (app_tags.h BEAM_*): each piece a soft wide line under a thin bright one, tested against the scene at the
 * piece's own depth; then the points of light, each at the depth of the piece it is on, running from the machine drawn from
 * (t 0) to the drawer (t 1). Under the tags: a name or a mode's word over a beam stays readable. No flat slot: the pictures
 * between show a beam where the true picture had it. */
static void beams(float W, float ew, float eh)
{
    const float kx = W / ew, ky = 1080.0f / eh;
    menu_gx_flat_slot(0);
    for (int i = 0; i < s_nb; i++) {
        const app_beam *b = &s_beams[i];
        m2_group(0, 1, b->alpha);
        for (int k = 0; k < b->n; k++) {
            const float x0 = b->piece[k].x0 * kx, y0 = b->piece[k].y0 * ky, x1 = b->piece[k].x1 * kx, y1 = b->piece[k].y1 * ky;
            menu_gx_2d_at(b->piece[k].zdepth);
            m2_line(x0, y0, x1, y1, b->piece[k].width * BEAM_GLOW, rgba(BEAM_COLOUR, BEAM_GLOW_A));
            m2_line(x0, y0, x1, y1, b->piece[k].width, rgba(BEAM_CORE, 0.95f));
        }
        for (int j = 0; j < BEAM_PULSES; j++) {
            float t = b->phase + (float)j / BEAM_PULSES;
            t -= floorf(t);
            for (int k = 0; k < b->n; k++) {
                const float t0 = b->piece[k].t0, t1 = b->piece[k].t1;
                if (!(t >= t0 && t < t1) || !(t1 > t0))
                    continue;
                const float a = (t - t0) / (t1 - t0);
                const float x = (b->piece[k].x0 + (b->piece[k].x1 - b->piece[k].x0) * a) * kx;
                const float y = (b->piece[k].y0 + (b->piece[k].y1 - b->piece[k].y0) * a) * ky;
                /* (a point comes in at the machine drawn from and goes out at the drawer: no pop at either end) */
                const float ends = fminf(1.0f, fminf(t, 1.0f - t) * 8.0f), r = b->piece[k].width * BEAM_PULSE;
                menu_gx_2d_at(b->piece[k].zdepth);
                m2_disc(x, y, r * 1.6f, rgba(BEAM_COLOUR, 0.35f * ends));
                m2_disc(x, y, r * 0.8f, rgba(BEAM_CORE, 0.95f * ends));
                break;
            }
        }
    }
    menu_gx_2d();
    m2_group(0, 1, 1);
}

void mtg_draw(float aspect, uint32_t picture_width)
{
    if (s_n <= 0 && s_nb <= 0)
        return;
    const float W = m2_frame(aspect, picture_width);
    const float ew = (float)menu_gx_efb_width(), eh = (float)menu_gx_efb_height();
    if (!(ew > 0) || !(eh > 0))
        return;
    if (s_nb > 0 && !(s_n > 0 && s_tags[0].test == 4))
        beams(W, ew, eh);
    if (s_n <= 0)
        return;
    if (s_tags[0].test == 4) {   /* (APP_TEST_TAGS=cover: one square over the whole picture) */
        m2_group(0, 1, 1);
        menu_gx_2d();
        square(ew / 2, eh / 2, ew > eh ? ew * 1.2f : eh * 1.2f, W, ew, eh, PROBE_THROUGH);
        s_n = 0;
        return;
    }
    /* the drawing's order: the names farthest first (each over the ones behind it), then the mode tags (at the nearest depth) */
    int order[APP_TAGS_MOST], n = 0;
    for (int i = 0; i < s_n; i++)
        order[n++] = i;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0; j--) {
            const app_tag *a = &s_tags[order[j - 1]], *b = &s_tags[order[j]];
            const int a_through = a->through != 0, b_through = b->through != 0;
            if (a_through > b_through || (a_through == b_through && a->depth < b->depth)) {
                const int k = order[j - 1];
                order[j - 1] = order[j], order[j] = k;
            } else
                break;
        }
    for (int i = 0; i < n; i++) {
        const app_tag *t = &s_tags[order[i]];
        menu_gx_flat_slot(t->slot);
        if (t->test == 3)
            probe(t, W, ew, eh);
        else {
            menu_gx_2d_at(t->zdepth);
            one(t, t->x * W / ew, t->y * 1080.0f / eh);
        }
    }
    menu_gx_flat_slot(0);
    menu_gx_2d();
    m2_group(0, 1, 1);
}
