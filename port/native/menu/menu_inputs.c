/* menu_inputs.c: the input display, m-overlay's default skin (bkacjios/m-overlay, MIT: menu/art/m-overlay/LICENSE.txt)
 * drawn live, layer by layer and in its order, from a pad as the game reads it (README.md "Button glyphs and the input
 * display"). A port of the launcher's PadOverlay.cs and PadSkin.cs (release-065 piconet-launcher, the Controller
 * page's test and its Inputs window) and of the recomp's own drawing of it before it left the picture (piconet-runner
 * 4531294a^: port/core/include/fzgx/inputs.h, the numbers and the projective map; port/moderngekko/src/
 * inputs_overlay.cpp, the drawing without a stencil): the same numbers in the skin's 512 x 256 units, the same layers.
 *
 * One list of layers (skin_layers), drawn two ways:
 *   - into the picture (menu_inputs_draw): each picture an image of menu_gx's made at the size it is drawn
 *     (menu_art_image), a leaning stick a grid of quads on its projective map (one map for the whole picture, as
 *     m-overlay's perspective shader; GX's triangles alone would bend it along their seam), a trigger's bar a round
 *     rectangle cut by a scissor (the skin's stencil is the bar's round inside);
 *   - into a picture of the program's own for the Inputs window (menu_inputs_raster, app_inputs_window.c): the same
 *     layers rasterised on the CPU, over the launcher's ground (its Inputs window's: black).
 * The skin's stencil, which cuts the stick's shape out of its gate, is the recomp's: each gate an image of its own whose
 * alpha is cut where the stick's mask lies under the stick's map, made again only when that stick moved.
 *
 * The pad: the GameCube's status as the serial device has it (app_input_pad, 0..255 with 128 the centre), through the
 * SDK's PADClamp, which the skin's numbers are made for (PadSkin.ClampedStick, ClampedCStick, ClampedTrigger).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu.h"
#include "menu_art.h"
#include "menu_gx.h"
#include "menu_internal.h"
#include "menu_tree.h"

/* ---- the skin's numbers (PadSkin.cs; fzgx/inputs.h) ---- */
#define SKIN_W 512.0f
#define CELL 128.0f
typedef struct { float gate_x, gate_y, centre_x, centre_y, travel; } stick_place;
static const stick_place STICK = {22, 52, 64 + 22, 64 + 8, 44};
static const stick_place CSTICK = {48 + 128, 52, 64 + 48 + 128, 64 + 18, 32};
#define CSTICK_COLOUR 0xFFEB00u
static const struct { uint16_t bit; const char *art; float x, y; uint32_t rgb; } BUTTONS[6] = {
    {0x0100, "a", 12 + 64 + 256, 48, 0x00E196}, {0x0200, "b", 16 + 256, 92, 0xE60000}, {0x0400, "x", 138 + 256, 32, 0xFFFFFF},
    {0x0800, "y", 60 + 256, -16, 0xFFFFFF},     {0x0010, "z", 128 + 256, -32, 0xA54BA5}, {0x1000, "start", 256, 26, 0xFFFFFF}};
#define DPAD_X 108.0f
#define DPAD_Y 144.0f
static const struct { uint16_t bit; const char *art; } DPAD[4] = {
    {0x0001, "m-overlay/d-pad-pressed-left"}, {0x0002, "m-overlay/d-pad-pressed-right"},
    {0x0008, "m-overlay/d-pad-pressed-up"}, {0x0004, "m-overlay/d-pad-pressed-down"}};
#define PAD_L 0x0040u
#define PAD_R 0x0020u

/* PADClamp (the game's table at 0x8008FF40: stick 72, C-stick 59; triggers cut to 30..180, less 30): PadSkin.Clamp */
static void pad_clamp(int rx, int ry, int max, int xy, int min, int *ox, int *oy)
{
    const int sx = rx > 0 ? 1 : rx < 0 ? -1 : 0, sy = ry > 0 ? 1 : ry < 0 ? -1 : 0;
    int x = abs(rx) - min, y = abs(ry) - min;
    x = x < 0 ? 0 : x, y = y < 0 ? 0 : y;
    const int d = y <= x ? xy * x + (max - xy) * y : xy * y + (max - xy) * x;
    if (xy * max < d)
        x = xy * max * x / d, y = xy * max * y / d;
    *ox = sx * x, *oy = sy * y;
}
static int clamp_trigger(int t) { return t <= 30 ? 0 : t >= 180 ? 150 : t - 30; }

/* a clamped stick into -1..1, amplified towards a diagonal (core.translateJoyStick, translateCStick) */
static void translate(int cx, int cy, float range, float *ox, float *oy)
{
    const float x = (float)cx / range, y = (float)cy / range;
    const float near = 1 - fabsf(fabsf(x) - fabsf(y)), angle = atan2f(x, y), mag = sqrtf(x * x + y * y);
    *ox = x + sinf(angle) * mag * near * 0.25f, *oy = y + cosf(angle) * mag * near * 0.25f;
}
/* the stick's cell leaning away the further it is pushed: top left, top right, bottom right, bottom left (units) */
static void lean_quad(const stick_place *p, float sx, float sy, float q[4][2])
{
    const float angle = atan2f(sx, sy), mag = sqrtf(sx * sx + sy * sy), far = mag * 12, near = mag * 20;
    const float corners[4][2] = {{far, near}, {CELL - far, near}, {CELL, CELL}, {0, CELL}};
    const float cx = p->centre_x + p->travel * sx, cy = p->centre_y + p->travel * (1 - sy), c = cosf(angle), s = sinf(angle);
    for (int i = 0; i < 4; i++) {
        const float dx = corners[i][0] - 64, dy = corners[i][1] - 64;
        q[i][0] = cx + dx * c - dy * s, q[i][1] = cy + dx * s + dy * c;
    }
}
/* the one projective map of the unit square onto a quad, and back (fzgx/inputs.h Projective) */
typedef struct { float a, b, c, d, e, f, g, h; } proj;
static proj proj_of(const float q[4][2])
{
    proj m;
    const float sx = q[0][0] - q[1][0] + q[2][0] - q[3][0], sy = q[0][1] - q[1][1] + q[2][1] - q[3][1];
    const float dx1 = q[1][0] - q[2][0], dx2 = q[3][0] - q[2][0], dy1 = q[1][1] - q[2][1], dy2 = q[3][1] - q[2][1];
    const float den = dx1 * dy2 - dx2 * dy1;
    m.g = den == 0 ? 0 : (sx * dy2 - dx2 * sy) / den;
    m.h = den == 0 ? 0 : (dx1 * sy - sx * dy1) / den;
    m.a = q[1][0] - q[0][0] + m.g * q[1][0];
    m.b = q[3][0] - q[0][0] + m.h * q[3][0];
    m.c = q[0][0];
    m.d = q[1][1] - q[0][1] + m.g * q[1][1];
    m.e = q[3][1] - q[0][1] + m.h * q[3][1];
    m.f = q[0][1];
    return m;
}
static void proj_at(const proj *m, float u, float v, float *x, float *y)
{
    const float w = m->g * u + m->h * v + 1;
    *x = (m->a * u + m->b * v + m->c) / w, *y = (m->d * u + m->e * v + m->f) / w;
}
static void proj_back(const proj *m, float x, float y, float *u, float *v)
{
    const float uu = (m->e - m->f * m->h) * x + (m->c * m->h - m->b) * y + (m->b * m->f - m->c * m->e);
    const float vv = (m->f * m->g - m->d) * x + (m->a - m->c * m->g) * y + (m->c * m->d - m->a * m->f);
    const float ww = (m->d * m->h - m->e * m->g) * x + (m->b * m->g - m->a * m->h) * y + (m->a * m->e - m->b * m->d);
    *u = uu / ww, *v = vv / ww;
}

/* ---- the layers ---- */
enum { L_PICTURE, L_GATE, L_LEAN, L_BAR };
typedef struct {
    int kind;
    const menu_art *a;
    float x, y, w, h;          /* L_PICTURE: the whole picture's cell (units); L_BAR: the round bar (units) */
    uint32_t rgb;
    int gate;                  /* L_GATE, L_LEAN: 0 the stick, 1 the C-stick */
    float q[4][2];             /* L_LEAN: the leaning cell (units) */
    float clip0, clip1;        /* L_BAR: the part of the bar across (units) */
} layer;
typedef struct {
    layer l[32];
    int n;
    float quad[2][4][2];       /* each stick's leaning cell (the gates' cut) */
    int8_t at[2][2];           /* each stick's clamped place (a gate is cut again only when it changes) */
} skin;

static const menu_art *art(const char *name)
{
    const menu_art *a = menu_art_find(name);
    return a;
}
static void picture(skin *s, const char *name, float x, float y, float w, float h, uint32_t rgb)
{
    const menu_art *a = art(name);
    if (a && s->n < 32)
        s->l[s->n++] = (layer){.kind = L_PICTURE, .a = a, .x = x, .y = y, .w = w, .h = h, .rgb = rgb};
}
static void bar(skin *s, float x0, float clip0, float clip1)
{
    if (s->n < 32 && clip1 > clip0)
        s->l[s->n++] = (layer){.kind = L_BAR, .x = x0, .y = 20, .w = 100, .h = 12, .rgb = 0xFFFFFF, .clip0 = clip0, .clip1 = clip1};
}
static void stick(skin *s, int which, const stick_place *p, float sx, float sy, const char *gate, const char *pic, uint32_t rgb)
{
    lean_quad(p, sx, sy, s->quad[which]);
    if (s->n + 2 > 32)
        return;
    s->l[s->n++] = (layer){.kind = L_GATE, .a = art(gate), .x = p->gate_x, .y = p->gate_y, .w = CELL, .h = CELL, .rgb = rgb, .gate = which};
    layer *l = &s->l[s->n++];
    *l = (layer){.kind = L_LEAN, .a = art(pic), .rgb = rgb, .gate = which};
    memcpy(l->q, s->quad[which], sizeof l->q);
}
/* PadOverlay.Skin, in its order: the stick, the C-stick, the triggers, the D-pad, the round buttons */
static void skin_layers(const struct menu_pad_view *p, skin *s)
{
    memset(s, 0, sizeof *s);
    struct menu_pad_view rest = {0, 128, 128, 128, 128, 0, 0};
    if (!p)
        p = &rest;
    int cx, cy;
    float sx, sy;
    pad_clamp((int)p->stick_x - 128, (int)p->stick_y - 128, 72, 40, 15, &cx, &cy);
    s->at[0][0] = (int8_t)cx, s->at[0][1] = (int8_t)cy;
    translate(cx, cy, 72, &sx, &sy);
    stick(s, 0, &STICK, sx, sy, "m-overlay/joystick-gate", "m-overlay/joystick", 0xFFFFFF);
    pad_clamp((int)p->substick_x - 128, (int)p->substick_y - 128, 59, 31, 15, &cx, &cy);
    s->at[1][0] = (int8_t)cx, s->at[1][1] = (int8_t)cy;
    translate(cx, cy, 59, &sx, &sy);
    stick(s, 1, &CSTICK, sx, sy, "m-overlay/c-stick-gate", "m-overlay/c-stick", CSTICK_COLOUR);
    /* L and R: the outline, the mark of the press, the bar filling from the outside in, the press's end */
    const int held_l = (p->button & PAD_L) != 0, held_r = (p->button & PAD_R) != 0;
    const float l = held_l ? 1 : fminf(1, (float)clamp_trigger(p->trigger_l) / 150.0f);
    const float r = held_r ? 1 : fminf(1, (float)clamp_trigger(p->trigger_r) / 150.0f);
    picture(s, "m-overlay/analog-outline", 24 + 6, 14, 116, 24, 0xFFFFFF);
    bar(s, -1, 24 + 14 + 88 - 2, 24 + 14 + 88 + 2);            /* the press's line, 4 wide (x < 0: a plain rectangle) */
    if (held_l)
        bar(s, 24 + 14, 24 + 14 + 88, 24 + 14 + 100);
    bar(s, 24 + 14, 24 + 14, 24 + 14 + 88 * l);
    picture(s, "m-overlay/analog-outline", 48 + 128 + 6, 14, 116, 24, 0xFFFFFF);
    bar(s, -1, 48 + 128 + 14 + 12 - 2, 48 + 128 + 14 + 12 + 2);
    if (held_r)
        bar(s, 48 + 128 + 14, 48 + 128 + 14, 48 + 128 + 14 + 12);
    bar(s, 48 + 128 + 14, 48 + 128 + 14 + 12 + 88 * (1 - r), 48 + 128 + 14 + 100);
    picture(s, "m-overlay/d-pad-gate", DPAD_X, DPAD_Y, CELL, CELL, 0xFFFFFF);
    for (int i = 0; i < 4; i++)
        if (p->button & DPAD[i].bit)
            picture(s, DPAD[i].art, DPAD_X, DPAD_Y, CELL, CELL, 0xFFFFFF);
    for (int i = 0; i < 6; i++) {
        char name[48];
        snprintf(name, sizeof name, "m-overlay/%s-%s", BUTTONS[i].art, (p->button & BUTTONS[i].bit) ? "pressed" : "outline");
        picture(s, name, BUTTONS[i].x, BUTTONS[i].y, CELL, CELL, BUTTONS[i].rgb);
    }
}

/* ---- a size's own pictures: the gates cut, the pictures at that size for the CPU ---- */
typedef struct {
    int side;                  /* a cell's pixels (the skin's 128) */
    uint8_t *gate[2];          /* side x side R G B A: the gate with the stick's shape cut out */
    uint8_t *base[2], *mask[2];
    int8_t cut_at[2][2];
    int cut[2];
    menu_gx_image gate_im[2];  /* (the picture's) */
    struct { const menu_art *a; int w, h; uint8_t *px; } sized[40];   /* (the window's) */
    int nsized;
} target;
static target s_pic, s_win;

static void target_size(target *t, int side)
{
    if (t->side == side)
        return;
    for (int k = 0; k < 2; k++) {
        free(t->gate[k]), free(t->base[k]), free(t->mask[k]);
        t->gate[k] = t->base[k] = t->mask[k] = NULL;
        t->cut[k] = 0;
    }
    for (int i = 0; i < t->nsized; i++)
        free(t->sized[i].px);
    t->nsized = 0;
    t->side = side;
    static const char *const gates[2] = {"m-overlay/joystick-gate", "m-overlay/c-stick-gate"};
    static const char *const masks[2] = {"m-overlay/joystick-mask", "m-overlay/c-stick-mask"};
    const size_t bytes = (size_t)side * (size_t)side * 4;
    for (int k = 0; k < 2; k++) {
        const menu_art *g = art(gates[k]), *m = art(masks[k]);
        t->gate[k] = malloc(bytes), t->base[k] = malloc(bytes), t->mask[k] = malloc(bytes);
        if (!g || !m || !t->gate[k] || !t->base[k] || !t->mask[k])
            continue;
        menu_art_resample(g, 0, 0, g->w, g->h, side, side, t->base[k]);
        menu_art_resample(m, 0, 0, m->w, m->h, side, side, t->mask[k]);
    }
}
/* the gate with the stick's shape cut out (the skin's stencil: any of the mask under the map takes the gate's pixel) */
static int gate_cut(target *t, const skin *s, int k)
{
    if (!t->gate[k] || !t->base[k] || !t->mask[k])
        return 0;
    if (t->cut[k] && t->cut_at[k][0] == s->at[k][0] && t->cut_at[k][1] == s->at[k][1])
        return 0;
    t->cut[k] = 1, t->cut_at[k][0] = s->at[k][0], t->cut_at[k][1] = s->at[k][1];
    const stick_place *p = k ? &CSTICK : &STICK;
    const int side = t->side;
    const float per = CELL / (float)side;
    const proj m = proj_of(s->quad[k]);
    memcpy(t->gate[k], t->base[k], (size_t)side * (size_t)side * 4);
    for (int j = 0; j < side; j++)
        for (int i = 0; i < side; i++) {
            uint8_t *o = t->gate[k] + ((size_t)j * (size_t)side + (size_t)i) * 4;
            if (!o[3])
                continue;
            float u, v;
            proj_back(&m, p->gate_x + ((float)i + 0.5f) * per, p->gate_y + ((float)j + 0.5f) * per, &u, &v);
            if (u >= 0 && u < 1 && v >= 0 && v < 1 && t->mask[k][((size_t)(v * (float)side) * (size_t)side + (size_t)(u * (float)side)) * 4 + 3])
                o[3] = 0;
        }
    return 1;
}
static uint32_t rgba_of(uint32_t rgb, float alpha)
{
    const float a = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
    return rgb << 8 | (uint32_t)(a * 255.0f + 0.5f);
}

/* ---- into the picture ---- */
#define GRID 6   /* a leaning stick's quads, each way */
/* the driver's tree: the input display a hud node, its value what it shows: the buttons held by their names, then the
 * stick, the C-stick and the triggers as the serial device has them ("A B stick 128,200 c 128,128 l 0 r 0") */
static void tree_node(const struct menu_pad_view *p, float x0, float y0, float x1, float y1)
{
    static const struct { uint16_t bit; const char *name; } b[] = {
        {0x0100, "A"}, {0x0200, "B"}, {0x0400, "X"}, {0x0800, "Y"}, {0x0010, "Z"}, {0x1000, "START"}, {0x0040, "L"},
        {0x0020, "R"}, {0x0008, "UP"}, {0x0004, "DOWN"}, {0x0001, "LEFT"}, {0x0002, "RIGHT"}};
    char v[160];
    size_t n = 0;
    v[0] = 0;
    for (size_t i = 0; p && i < sizeof b / sizeof b[0]; i++)
        if (p->button & b[i].bit)
            n += (size_t)snprintf(v + n, sizeof v - n, "%s ", b[i].name);
    if (p && n < sizeof v)
        snprintf(v + n, sizeof v - n, "stick %u,%u c %u,%u l %u r %u", p->stick_x, p->stick_y, p->substick_x, p->substick_y,
                 p->trigger_l, p->trigger_r);
    mt_node_("inputs", MT_HUD, NULL, 0, 0, p ? v : NULL);
    const float box[4] = {x0, y0, x1, y1};
    mt_rect_efb_(box);
}
void menu_inputs_draw(const struct menu_pad_view *p, float x0, float y0, float x1, float y1, float screen_width, float alpha)
{
    if (menu_gx_mask_pass || screen_width < 16 || x1 <= x0 || y1 <= y0)
        return;
    if (MT_ON)
        tree_node(p, x0, y0, x1, y1);
    skin s;
    skin_layers(p, &s);
    /* the EFB's pixels need not be square (its 640 across under any shape): across and down each their own scale;
     * the pictures made at the screen's size */
    const float kx = (x1 - x0) / SKIN_W, ky = (y1 - y0) / (SKIN_W * 0.5f), k = screen_width / SKIN_W;
    const int side = (int)lroundf(CELL * k);
    target *t = &s_pic;
    target_size(t, side < 8 ? 8 : side);
#define PX(u) (x0 + (u) * kx)
#define PY(u) (y0 + (u) * ky)
    for (int i = 0; i < s.n; i++) {
        const layer *l = &s.l[i];
        const uint32_t tint = rgba_of(l->rgb, alpha);
        switch (l->kind) {
        case L_PICTURE: {
            const menu_art *a = l->a;
            const float su = l->w / (float)a->w, sv = l->h / (float)a->h;
            const float bx0 = l->x + (float)a->x * su, by0 = l->y + (float)a->y * sv;
            const float bx1 = bx0 + (float)a->bw * su, by1 = by0 + (float)a->bh * sv;
            const int w = (int)lroundf((bx1 - bx0) * k), h = (int)lroundf((by1 - by0) * k);
            const menu_gx_image im = menu_art_image(a, a->x, a->y, a->x + a->bw, a->y + a->bh, w < 1 ? 1 : w, h < 1 ? 1 : h);
            if (im)
                menu_gx_image_rect(PX(bx0), PY(by0), PX(bx1), PY(by1), im, NULL, menu_art_tint(a, tint));
            break;
        }
        case L_GATE: {
            const int g = l->gate;
            const int changed = gate_cut(t, &s, g);
            if (!t->gate_im[g])
                t->gate_im[g] = menu_gx_image_new(t->side, t->side, MENU_GX_RGBA8, 0);
            if (!t->gate_im[g] || !t->gate[g])
                break;
            int w = 0, h = 0;
            menu_gx_image_size(t->gate_im[g], &w, &h);
            if (w != t->side) {   /* (a new size: a new image) */
                menu_gx_image_free(t->gate_im[g]);
                t->gate_im[g] = menu_gx_image_new(t->side, t->side, MENU_GX_RGBA8, 0);
                if (!t->gate_im[g])
                    break;
                menu_gx_image_write(t->gate_im[g], 0, 0, t->side, t->side, t->gate[g], t->side * 4);
            } else if (changed)
                menu_gx_image_write(t->gate_im[g], 0, 0, t->side, t->side, t->gate[g], t->side * 4);
            menu_gx_image_rect(PX(l->x), PY(l->y), PX(l->x + CELL), PY(l->y + CELL), t->gate_im[g], NULL, tint);
            break;
        }
        case L_LEAN: {
            const menu_art *a = l->a;
            if (!a)
                break;
            const menu_gx_image im = menu_art_image(a, 0, 0, a->w, a->h, t->side, t->side);
            if (!im)
                break;
            const proj m = proj_of(l->q);
            const uint32_t c = menu_art_tint(a, tint);
            menu_gx_vert v[GRID * GRID * 4];
            int n = 0;
            for (int j = 0; j < GRID; j++)
                for (int ii = 0; ii < GRID; ii++) {
                    static const int corner[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
                    for (int q = 0; q < 4; q++) {
                        const float u = (float)(ii + corner[q][0]) / GRID, vv = (float)(j + corner[q][1]) / GRID;
                        float x, y;
                        proj_at(&m, u, vv, &x, &y);
                        v[n++] = (menu_gx_vert){PX(x), PY(y), -0.5f, c, u, vv};
                    }
                }
            menu_gx_draw(MENU_GX_QUADS, v, n, im);
            break;
        }
        case L_BAR:
            if (l->x < 0)   /* the press's line: a plain rectangle */
                menu_gx_rect(PX(l->clip0), PY(20), PX(l->clip1), PY(32), tint);
            else {
                menu_gx_clip_push(PX(l->clip0), PY(l->y) - 1, PX(l->clip1), PY(l->y + l->h) + 1);
                menu_gx_rrect(PX(l->x), PY(l->y), PX(l->x + l->w), PY(l->y + l->h), 6 * ky, tint);
                menu_gx_clip_pop();
            }
            break;
        }
    }
#undef PX
#undef PY
}

/* ---- into a picture of our own (the Inputs window): the same layers on the CPU ---- */
static const uint8_t *sized(target *t, const menu_art *a, int w, int h, int whole)
{
    for (int i = 0; i < t->nsized; i++)
        if (t->sized[i].a == a && t->sized[i].w == w && t->sized[i].h == h)
            return t->sized[i].px;
    if (t->nsized >= 40)
        return NULL;
    uint8_t *px = malloc((size_t)w * (size_t)h * 4);
    if (!px)
        return NULL;
    if (whole)
        menu_art_resample(a, 0, 0, a->w, a->h, w, h, px);
    else
        menu_art_resample(a, a->x, a->y, a->x + a->bw, a->y + a->bh, w, h, px);
    t->sized[t->nsized].a = a, t->sized[t->nsized].w = w, t->sized[t->nsized].h = h, t->sized[t->nsized].px = px;
    t->nsized++;
    return px;
}
/* premultiplied over, f: W x H x 4 floats (0..1) */
static void over(float *f, int W, int x, int y, float r, float g, float b, float a)
{
    float *d = f + ((size_t)y * (size_t)W + (size_t)x) * 4;
    const float k = 1 - a;
    d[0] = r + d[0] * k, d[1] = g + d[1] * k, d[2] = b + d[2] * k, d[3] = a + d[3] * k;
}
static void blit(float *f, int W, int H, const uint8_t *px, int w, int h, int x0, int y0, uint32_t rgb)
{
    const float tr = (float)(rgb >> 16 & 0xFF) / 255.0f, tg = (float)(rgb >> 8 & 0xFF) / 255.0f, tb = (float)(rgb & 0xFF) / 255.0f;
    for (int j = 0; j < h; j++) {
        const int y = y0 + j;
        if (y < 0 || y >= H)
            continue;
        for (int i = 0; i < w; i++) {
            const int x = x0 + i;
            const uint8_t *s = px + ((size_t)j * (size_t)w + (size_t)i) * 4;
            if (x < 0 || x >= W || !s[3])
                continue;
            const float a = (float)s[3] / 255.0f;
            over(f, W, x, y, (float)s[0] / 255.0f * tr * a, (float)s[1] / 255.0f * tg * a, (float)s[2] / 255.0f * tb * a, a);
        }
    }
}
static float coverage_rrect(float px, float py, float x0, float y0, float x1, float y1, float r)
{
    /* the signed distance to a round rectangle, its edge smoothed over a pixel */
    const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f, hx = (x1 - x0) * 0.5f - r, hy = (y1 - y0) * 0.5f - r;
    const float qx = fabsf(px - cx) - hx, qy = fabsf(py - cy) - hy;
    const float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    const float d = sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - r;
    return d <= -0.5f ? 1 : d >= 0.5f ? 0 : 0.5f - d;
}

void menu_inputs_raster(const struct menu_pad_view *p, int W, int H, int margin, uint32_t ground, uint8_t *bgra)
{
    if (W <= 0 || H <= 0 || !bgra)
        return;
    static float *f;
    static size_t fcap;
    const size_t need = (size_t)W * (size_t)H * 4;
    if (need > fcap) {
        free(f);
        f = malloc(need * sizeof *f);
        fcap = f ? need : 0;
    }
    if (!f)
        return;
    memset(f, 0, need * sizeof *f);
    /* the skin's shape, 2 to 1, as large as fits inside the margin, centred (the launcher's Viewbox, Uniform) */
    float aw = (float)(W - 2 * margin), ah = (float)(H - 2 * margin);
    if (aw < 16 || ah < 8)
        aw = (float)W, ah = (float)H;
    const float width = aw / ah > 2 ? ah * 2 : aw;
    const float k = width / SKIN_W, x0 = ((float)W - width) * 0.5f, y0 = ((float)H - width * 0.5f) * 0.5f;
    skin s;
    skin_layers(p, &s);
    target *t = &s_win;
    const int side = (int)lroundf(CELL * k);
    target_size(t, side < 8 ? 8 : side);
    for (int i = 0; i < s.n; i++) {
        const layer *l = &s.l[i];
        switch (l->kind) {
        case L_PICTURE: {
            const menu_art *a = l->a;
            const float su = l->w / (float)a->w, sv = l->h / (float)a->h;
            const float bx0 = l->x + (float)a->x * su, by0 = l->y + (float)a->y * sv;
            const int w = (int)lroundf((float)a->bw * su * k), h = (int)lroundf((float)a->bh * sv * k);
            const uint8_t *px = w > 0 && h > 0 ? sized(t, a, w, h, 0) : NULL;
            if (px)
                blit(f, W, H, px, w, h, (int)lroundf(x0 + bx0 * k), (int)lroundf(y0 + by0 * k), l->rgb);
            break;
        }
        case L_GATE:
            gate_cut(t, &s, l->gate);
            if (t->gate[l->gate])
                blit(f, W, H, t->gate[l->gate], t->side, t->side, (int)lroundf(x0 + l->x * k), (int)lroundf(y0 + l->y * k), l->rgb);
            break;
        case L_LEAN: {
            const menu_art *a = l->a;
            const uint8_t *px = a ? sized(t, a, t->side, t->side, 1) : NULL;
            if (!px)
                break;
            const proj m = proj_of(l->q);
            float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
            for (int q = 0; q < 4; q++)
                bx0 = fminf(bx0, l->q[q][0]), by0 = fminf(by0, l->q[q][1]), bx1 = fmaxf(bx1, l->q[q][0]), by1 = fmaxf(by1, l->q[q][1]);
            const int ix0 = (int)floorf(x0 + bx0 * k), iy0 = (int)floorf(y0 + by0 * k);
            const int ix1 = (int)ceilf(x0 + bx1 * k), iy1 = (int)ceilf(y0 + by1 * k);
            const float tr = (float)(l->rgb >> 16 & 0xFF) / 255.0f, tg = (float)(l->rgb >> 8 & 0xFF) / 255.0f, tb = (float)(l->rgb & 0xFF) / 255.0f;
            const int sd = t->side;
            for (int y = iy0 < 0 ? 0 : iy0; y < iy1 && y < H; y++)
                for (int x = ix0 < 0 ? 0 : ix0; x < ix1 && x < W; x++) {
                    float u, v;
                    proj_back(&m, ((float)x + 0.5f - x0) / k, ((float)y + 0.5f - y0) / k, &u, &v);
                    if (!(u >= 0 && u < 1 && v >= 0 && v < 1))
                        continue;
                    /* bilinear, premultiplied */
                    const float fx = u * (float)sd - 0.5f, fy = v * (float)sd - 0.5f;
                    const int xa = (int)floorf(fx), ya = (int)floorf(fy);
                    const float wx = fx - (float)xa, wy = fy - (float)ya;
                    float c[4] = {0, 0, 0, 0};
                    for (int n = 0; n < 4; n++) {
                        const int xx = xa + (n & 1), yy = ya + (n >> 1);
                        if (xx < 0 || yy < 0 || xx >= sd || yy >= sd)
                            continue;
                        const uint8_t *sp = px + ((size_t)yy * (size_t)sd + (size_t)xx) * 4;
                        const float wgt = ((n & 1) ? wx : 1 - wx) * ((n >> 1) ? wy : 1 - wy), al = (float)sp[3] / 255.0f;
                        c[0] += (float)sp[0] / 255.0f * al * wgt, c[1] += (float)sp[1] / 255.0f * al * wgt;
                        c[2] += (float)sp[2] / 255.0f * al * wgt, c[3] += al * wgt;
                    }
                    if (c[3] > 0)
                        over(f, W, x, y, c[0] * tr, c[1] * tg, c[2] * tb, c[3]);
                }
            break;
        }
        case L_BAR: {
            const float cx0 = x0 + l->clip0 * k, cx1 = x0 + l->clip1 * k, ry0 = y0 + 20 * k, ry1 = y0 + 32 * k;
            const float rx0 = x0 + l->x * k, rx1 = x0 + (l->x + l->w) * k;
            for (int y = (int)floorf(ry0); y < (int)ceilf(ry1) && y < H; y++)
                for (int x = (int)floorf(cx0); x < (int)ceilf(cx1) && x < W; x++) {
                    if (x < 0 || y < 0)
                        continue;
                    /* across: the share of the pixel inside the cut; the bar's own round edge (a line: square) */
                    const float across = fminf((float)x + 1, cx1) - fmaxf((float)x, cx0);
                    const float down = fminf((float)y + 1, ry1) - fmaxf((float)y, ry0);
                    float cov = across * down;
                    if (l->x >= 0)
                        cov = across * coverage_rrect((float)x + 0.5f, (float)y + 0.5f, rx0, ry0, rx1, ry1, 6 * k);
                    if (cov > 0)
                        over(f, W, x, y, cov, cov, cov, cov);
                }
            break;
        }
        }
    }
    /* over the ground */
    const float gr = (float)(ground >> 16 & 0xFF), gg = (float)(ground >> 8 & 0xFF), gb = (float)(ground & 0xFF);
    for (size_t i = 0; i < (size_t)W * (size_t)H; i++) {
        const float *c = f + i * 4, k1 = 1 - c[3];
        const float r = c[0] * 255.0f + gr * k1, g = c[1] * 255.0f + gg * k1, b = c[2] * 255.0f + gb * k1;
        bgra[i * 4 + 0] = (uint8_t)(b > 255 ? 255 : b + 0.5f);
        bgra[i * 4 + 1] = (uint8_t)(g > 255 ? 255 : g + 0.5f);
        bgra[i * 4 + 2] = (uint8_t)(r > 255 ? 255 : r + 0.5f);
        bgra[i * 4 + 3] = 255;
    }
}
