/* menu_gx_test.c: the draw layer's test page (MENU_GX_TEST=1): every primitive of menu_gx.h in a cell of its own over
 * the menu, so one picture shows them all (README.md "The draw layer", the checks). Drawn by menu.c's overlay inside
 * menu_gx_begin/_end; nothing of it runs without the switch. Its motion runs on its own frame count (one a call), so
 * a lockstep run's pictures repeat.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim_image.h"
#include "menu_internal.h"
#include "menu_gx.h"
#include "menu_gx_imgui.h"
#include "menu_garage.h"

#define CAR_COMMON SIM_BSS(0x6D82C)   /* lbl_1_bss_6D82C: the race's common machine textures (carcmntex.tpl), a set */

/* the ImGui part (menu_gx_imgui.cpp), absent where no C++ is linked (gfx/build.sh's gfxrun) */
__attribute__((weak)) const menu_gx_imgui_fns *menu_gx_imgui(void);

static struct {
    int on;                        /* -1 not asked yet */
    int n;                         /* frames drawn */
    menu_gx_image game[6], host, host_near, canvas;
    int games;
    int tpl_tried;
} T = {.on = -1};

enum { COLS = 4, ROWS = 3 };
static float s_W, s_H;

/* a cell's rectangle (EFB pixels): col, row, spanning `span` columns */
static void cell(int c, int r, int span, float o[4])
{
    const float g = 8, top = 8, cw = (s_W - g * (COLS + 1)) / COLS, ch = (s_H - top - g * ROWS) / ROWS;
    o[0] = g + (cw + g) * (float)c, o[1] = top + (ch + g) * (float)r;
    o[2] = o[0] + cw * (float)span + g * (float)(span - 1), o[3] = o[1] + ch;
}

static void checker(const float r[4], float sq)
{
    menu_gx_rect(r[0], r[1], r[2], r[3], 0x3A3F3AFFu);
    for (float y = r[1]; y < r[3]; y += sq)
        for (float x = r[0] + (fmodf((y - r[1]) / sq, 2.0f) >= 1.0f ? sq : 0); x < r[2]; x += 2 * sq)
            menu_gx_rect(x, y, fminf(x + sq, r[2]), fminf(y + sq, r[3]), 0x6A706AFFu);
}

static void make_images(void)
{
    /* a host-made RGBA picture: a radial gradient in alpha over hue bands, a white frame */
    static uint8_t px[32 * 32 * 4];
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            uint8_t *p = px + 4 * (y * 32 + x);
            const float dx = (float)x - 15.5f, dy = (float)y - 15.5f, r = sqrtf(dx * dx + dy * dy) / 16.0f;
            const uint32_t c = menu_gx_hsv((float)(x / 4) / 8.0f, 1, 1, 255);
            const int edge = x == 0 || y == 0 || x == 31 || y == 31;
            p[0] = edge ? 255 : (uint8_t)(c >> 24), p[1] = edge ? 255 : (uint8_t)(c >> 16), p[2] = edge ? 255 : (uint8_t)(c >> 8);
            p[3] = edge ? 255 : (uint8_t)(255.0f * fmaxf(0.0f, 1.0f - r));
        }
    T.host = menu_gx_image_new(32, 32, MENU_GX_RGBA8, 0);
    T.host_near = menu_gx_image_new(32, 32, MENU_GX_RGBA8, MENU_GX_NEAREST);
    menu_gx_image_write(T.host, 0, 0, 32, 32, px, 32 * 4);
    menu_gx_image_write(T.host_near, 0, 0, 32, 32, px, 32 * 4);
    T.canvas = menu_gx_image_new(64, 64, MENU_GX_RGB5A3, MENU_GX_NEAREST);
}

/* the emblem canvas's kind: written whole each frame by the host (a moving dot, a frame counter's bits) */
static void paint_canvas(void)
{
    static uint8_t px[64 * 64 * 4];
    const float t = (float)T.n / 60.0f, cx = 32 + 20 * cosf(t * 2.0f), cy = 32 + 20 * sinf(t * 2.0f);
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            uint8_t *p = px + 4 * (y * 64 + x);
            const float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
            const int dot = dx * dx + dy * dy < 36, bits = y >= 58 && ((T.n >> (x / 4)) & 1) && x % 4 != 3;
            const int clear = ((x / 8 + y / 8) & 1) == 0;
            p[0] = dot ? 255 : bits ? 61 : clear ? 0 : 40, p[1] = dot ? 213 : bits ? 255 : clear ? 0 : 60;
            p[2] = dot ? 0 : bits ? 106 : clear ? 0 : 160, p[3] = dot || bits ? 255 : clear ? 0 : 200;
        }
    menu_gx_image_write(T.canvas, 0, 0, 64, 64, px, 64 * 4);
}

/* the homography the hit test inverts, forwards: the unit square onto the quad (for the test's checker) */
static void quad_point(const float q[4][2], float u, float v, float o[2])
{
    /* bilinear is not the hit test's mapping; the projective one is: through the quad's two vanishing points */
    const double x0 = q[0][0], y0 = q[0][1], x1 = q[1][0], y1 = q[1][1], x2 = q[2][0], y2 = q[2][1], x3 = q[3][0], y3 = q[3][1];
    const double sx = x0 - x1 + x2 - x3, sy = y0 - y1 + y2 - y3;
    const double dx1 = x1 - x2, dx2 = x3 - x2, dy1 = y1 - y2, dy2 = y3 - y2, det = dx1 * dy2 - dx2 * dy1;
    const double g = (sx * dy2 - dx2 * sy) / det, h = (dx1 * sy - sx * dy1) / det;
    const double a = x1 - x0 + g * x1, b = x3 - x0 + h * x3, d = y1 - y0 + g * y1, e = y3 - y0 + h * y3;
    const double w = g * u + h * v + 1;
    o[0] = (float)((a * u + b * v + x0) / w), o[1] = (float)((d * u + e * v + y0) / w);
}

void menu_gx_test_draw(void)
{
    if (T.on < 0) {
        const char *e = getenv("MENU_GX_TEST");
        T.on = e && *e && *e != '0';
        if (T.on)
            fprintf(stderr, "menu_gx: the test page is on (MENU_GX_TEST)\n");
    }
    if (!T.on)
        return;
    s_W = (float)menu_gx_efb_width(), s_H = (float)menu_gx_efb_height();
    if (!T.host)
        make_images();
    if (!T.tpl_tried && sim_g32(CAR_COMMON)) {
        const uint32_t set = sim_g32(CAR_COMMON);
        for (int i = 0; i < 6; i++)
            if ((T.game[T.games] = menu_gx_image_tpl(set, i, 0)))
                T.games++;
        T.tpl_tried = 1;
        fprintf(stderr, "menu_gx: the test page's game textures: %d of carcmntex.tpl (%u in the set at %08X)\n", T.games,
                sim_g32(set), set);
    }
    paint_canvas();
    menu_gx_2d();
    menu_gx_rect(0, 0, s_W, s_H, 0x000000D0u);
    float r[4];
    const char *names[COLS * ROWS] = {"game textures: carcmntex.tpl", "host RGBA8: linear | nearest",
                                      "canvas 64x64 RGB5A3, each frame", "gradients: 1 cell | 16 cells, a bar",
                                      "hue disc + hue ring", "lines 0.5-6 px, outlines 1, 2 px",
                                      "clip: 40 rows in a box", "hit regions (pointer: the cross)",
                                      "3D tile: the stand (game draw)", "3D tile at 0.6 over the page", "ImGui lists (an overlay)", ""};
    menu_gx_imgui_call ic;
    memset(&ic, 0, sizeof ic);
    for (int k = 0; k < COLS * ROWS; k++) {
        cell(k % COLS, k / COLS, 1, r);
        if (k < 10)
            menu_gx_rect(r[0], r[1], r[2], r[3], 0x171917FFu);
        if (names[k][0] && ic.labels < MENU_GX_IMGUI_LABELS)
            ic.label[ic.labels] = names[k], ic.label_at[ic.labels][0] = r[0] + 6, ic.label_at[ic.labels][1] = r[1] + 4,
            ic.labels++;
    }
    const float pad = 24;   /* under the label */

    /* 0: the game's own textures, through its texture set */
    cell(0, 0, 1, r);
    {
        const float in[4] = {r[0] + 6, r[1] + pad, r[2] - 6, r[3] - 6};
        checker(in, 8);
        const float w = (in[2] - in[0]) / 3, h = (in[3] - in[1]) / 2;
        for (int i = 0; i < T.games; i++) {
            const float x = in[0] + w * (float)(i % 3), y = in[1] + h * (float)(i / 3);
            int tw, th;
            menu_gx_image_size(T.game[i], &tw, &th);
            const float s = fminf((w - 6) / (float)tw, (h - 6) / (float)th);
            menu_gx_image_rect(x + 3, y + 3, x + 3 + s * (float)tw, y + 3 + s * (float)th, T.game[i], 0, 0xFFFFFFFFu);
        }
    }
    /* 1: a host-made picture, linear and nearest */
    cell(1, 0, 1, r);
    {
        const float in[4] = {r[0] + 6, r[1] + pad, r[2] - 6, r[3] - 6};
        checker(in, 8);
        const float s = fminf((in[2] - in[0]) / 2 - 6, (in[3] - in[1]) / 2 - 6);
        menu_gx_image_rect(in[0] + 3, in[1] + 3, in[0] + 3 + s, in[1] + 3 + s, T.host, 0, 0xFFFFFFFFu);
        const float x = (in[0] + in[2]) / 2 + 3, y = in[1] + s + 9;
        menu_gx_image_rect(x, in[1] + 3, x + s, in[1] + 3 + s, T.host_near, 0, 0xFFFFFFFFu);
        /* the middle eighth of each, close: smooth and in blocks */
        static const float mid[4] = {0.375f, 0.375f, 0.625f, 0.625f};
        menu_gx_image_rect(in[0] + 3, y, in[0] + 3 + s, y + s, T.host, mid, 0xFFFFFFFFu);
        menu_gx_image_rect(x, y, x + s, y + s, T.host_near, mid, 0xFFFFFFFFu);
    }
    /* 2: the canvas, nearest, three times its size, and tinted at half alpha */
    cell(2, 0, 1, r);
    {
        const float in[4] = {r[0] + 6, r[1] + pad, r[2] - 6, r[3] - 6};
        checker(in, 8);
        const float s = fminf(in[2] - in[0] - 76, in[3] - in[1]);
        menu_gx_image_rect(in[0], in[1], in[0] + s, in[1] + s, T.canvas, 0, 0xFFFFFFFFu);
        menu_gx_image_rect(in[2] - 64, in[1], in[2], in[1] + 64, T.canvas, 0, 0xFF8080A0u);
    }
    /* 3: gradients: a saturation-value square in one cell (Gouraud's two triangles) and in 16 x 16 (the exact mix),
     * and a brightness bar */
    cell(3, 0, 1, r);
    {
        const uint32_t sv[4] = {0xFFFFFFFFu, menu_gx_hsv(0.6f, 1, 1, 255), 0x000000FFu, 0x000000FFu};
        const float s = fminf((r[2] - r[0] - 18) / 2, r[3] - r[1] - pad - 30);
        menu_gx_rect4(r[0] + 6, r[1] + pad, r[0] + 6 + s, r[1] + pad + s, sv, 1);
        menu_gx_rect4(r[0] + 12 + s, r[1] + pad, r[0] + 12 + 2 * s, r[1] + pad + s, sv, 16);
        const uint32_t bar[4] = {0x000000FFu, menu_gx_hsv(0.08f, 1, 1, 255), menu_gx_hsv(0.08f, 1, 1, 255), 0x000000FFu};
        menu_gx_rect4(r[0] + 6, r[3] - 22, r[2] - 6, r[3] - 6, bar, 1);
        menu_gx_outline(r[0] + 6, r[3] - 22, r[2] - 6, r[3] - 6, 1, 0xFFFFFFFFu);
    }
    /* 4: the colour wheel */
    cell(0, 1, 1, r);
    {
        const float cx = (r[0] + r[2]) / 2, cy = (r[1] + pad + r[3]) / 2, R = fminf(r[2] - r[0], r[3] - r[1] - pad) / 2 - 6;
        menu_gx_hue_ring(cx, cy, R * 0.8f, R, 96, 255);
        menu_gx_hue_disc(cx, cy, R * 0.72f, 1.0f, 96, 255);
    }
    /* 5: lines (a fan, widths 0.5 to 6) and outlines */
    cell(1, 1, 1, r);
    {
        static const float wid[6] = {0.5f, 1, 1.5f, 2, 4, 6};
        const float ox = r[0] + 12, oy = r[3] - 12, L = fminf(r[2] - r[0] - 90, r[3] - r[1] - pad - 16);
        for (int i = 0; i < 6; i++) {
            const float a = 0.12f + 1.3f * (float)i / 5.0f;
            menu_gx_line(ox, oy, ox + L * cosf(a), oy - L * sinf(a), wid[i], 0xFFFFFFFFu);
        }
        menu_gx_outline(r[2] - 70, r[1] + pad + 4, r[2] - 10, r[1] + pad + 44, 1, 0x3DFF6AFFu);
        menu_gx_outline(r[2] - 70, r[1] + pad + 54, r[2] - 10, r[1] + pad + 94, 2, 0xFFD500FFu);
    }
    /* 6: clipping: 40 rows scrolling in a box */
    cell(2, 1, 1, r);
    {
        const float b[4] = {r[0] + 16, r[1] + pad + 8, r[2] - 16, r[3] - 16};
        menu_gx_outline(b[0] - 2, b[1] - 2, b[2] + 2, b[3] + 2, 1, 0xFFFFFFFFu);
        menu_gx_clip_push(b[0], b[1], b[2], b[3]);
        /* the rows wrap round over 560 pixels, most of them outside the box (and 30 past its sides): only the box shows */
        const float scroll = fmodf((float)T.n * 0.8f, 40 * 14.0f);
        for (int i = 0; i < 40; i++) {
            const float y = b[1] - 200 + fmodf(14.0f * (float)i - scroll + 5600.0f, 560.0f);
            menu_gx_rect(b[0] - 30, y, b[2] + 30, y + 12, i % 5 == 0 ? 0x3DFF6AFFu : menu_gx_hsv((float)i / 40.0f, 0.5f, 0.8f, 255));
        }
        menu_gx_clip_pop();
    }
    /* 7: hit regions: a rectangle and a trapezoid (a plane seen at an angle); the pointer (a cross on its own path)
     * is looked up in last frame's regions; the cell of an 8 x 8 checker that u v name is lit */
    cell(3, 1, 1, r);
    {
        const float t = (float)T.n / 60.0f, cx = (r[0] + r[2]) / 2, cy = (r[1] + pad + r[3]) / 2;
        const float px = cx + (r[2] - r[0]) * 0.42f * cosf(t * 0.9f), py = cy + (r[3] - r[1] - pad) * 0.4f * sinf(t * 1.7f);
        float u = 0, v = 0;
        const int id = menu_gx_hit(px, py, &u, &v);
        if (T.n % 50 == 0)                                  /* the check's line (README "The draw layer") */
            fprintf(stderr, "menu_gx: hit at test frame %d: pointer %.3f %.3f -> region %d u %.4f v %.4f\n", T.n, px, py, id, u, v);
        const float rr[4] = {r[0] + 8, r[1] + pad + 4, r[0] + 50, r[3] - 8};
        menu_gx_rect(rr[0], rr[1], rr[2], rr[3], id == 1 ? 0x3DFF6AFFu : 0x5C615CFFu);
        menu_gx_hit_rect(1, rr[0], rr[1], rr[2], rr[3]);
        const float q[4][2] = {{r[0] + 80, r[1] + pad + 20}, {r[2] - 10, r[1] + pad + 4}, {r[2] - 20, r[3] - 6}, {r[0] + 62, r[3] - 30}};
        for (int j = 0; j < 8; j++)
            for (int i = 0; i < 8; i++) {
                float a[2], bq[2], c[2], d[2];
                quad_point(q, (float)i / 8, (float)j / 8, a), quad_point(q, (float)(i + 1) / 8, (float)j / 8, bq);
                quad_point(q, (float)(i + 1) / 8, (float)(j + 1) / 8, c), quad_point(q, (float)i / 8, (float)(j + 1) / 8, d);
                const int lit = id == 2 && (int)(u * 8) == i && (int)(v * 8) == j;
                const uint32_t col = lit ? 0x3DFF6AFFu : (i + j) & 1 ? 0x2F332FFFu : 0x9BA29BFFu;
                const menu_gx_vert qv[4] = {{a[0], a[1], -0.5f, col, 0, 0}, {bq[0], bq[1], -0.5f, col, 0, 0},
                                            {c[0], c[1], -0.5f, col, 0, 0}, {d[0], d[1], -0.5f, col, 0, 0}};
                menu_gx_draw(MENU_GX_QUADS, qv, 4, 0);
            }
        const float q3[4][3] = {{q[0][0], q[0][1], -0.5f}, {q[1][0], q[1][1], -0.5f}, {q[2][0], q[2][1], -0.5f}, {q[3][0], q[3][1], -0.5f}};
        menu_gx_hit_quad(2, q3);
        if (T.n % 50 == 49)
            fprintf(stderr, "menu_gx: hit regions at test frame %d: rect %.3f %.3f %.3f %.3f quad %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f\n",
                    T.n, rr[0], rr[1], rr[2], rr[3], q[0][0], q[0][1], q[1][0], q[1][1], q[2][0], q[2][1], q[3][0], q[3][1]);
        menu_gx_line(px - 9, py, px + 9, py, 2, 0xFF4D4DFFu);
        menu_gx_line(px, py - 9, px, py + 9, 2, 0xFF4D4DFFu);
    }
    /* 8, 9: 3D in a tile: the Garage's stand through the game's own model draw (garage_draw), the tile's own
     * viewport, scissor, depth and aspect; the second at 0.6 over what was under it */
    for (int k = 0; k < 2 && garage_ready(); k++) {
        cell(k, 2, 1, r);
        const float tr[4] = {r[0] + 4, r[1] + pad, r[2] - 4, r[3] - 4};
        menu_gx_tile_begin(tr[0], tr[1], tr[2], tr[3]);
        const float a = (float)T.n * 0.02f + (float)k * 2.0f;
        const float eye[3] = {5.2f * sinf(a), -5.2f * cosf(a), k ? 0.8f : 1.8f}, look[3] = {0, 0, 0.1f};
        garage_draw(eye, look, 0.42f, (tr[2] - tr[0]) / (tr[3] - tr[1]), 0, k ? 0.6f : 1.0f, (float)T.n * 1.5f, 1.0f);
        menu_gx_tile_end();
        menu_gx_2d();
        menu_gx_outline(tr[0], tr[1], tr[2], tr[3], 1, 0xFFFFFF80u);
    }
    /* 10, 11: Dear ImGui's lists (the overlays' way), and every cell's name */
    cell(2, 2, 2, r);
    if (menu_gx_imgui && menu_gx_imgui()) {
        ic.efb_w = (int)s_W, ic.efb_h = (int)s_H, ic.frame = T.n;
        ic.font_dir = getenv("MENU_GX_FONTS") ? getenv("MENU_GX_FONTS") : "fonts";
        ic.panel[0] = r[0], ic.panel[1] = r[1] + pad, ic.panel[2] = r[2], ic.panel[3] = r[3];
        menu_gx_imgui()->test(&ic);
        menu_gx_ui(&ic.out);
    }
    menu_gx_3d();
    T.n++;
}
