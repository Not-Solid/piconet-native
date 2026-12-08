/* menu_glyph.c: the button glyphs (menu_glyph.h): the pictures the program names for an action (app_input.c), drawn
 * at the size they are shown (menu_art_image: made at that size), in the flat 1080ths or in a page's plane; a key
 * with no picture its name in a white key, as every hint was drawn before.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "menu.h"
#include "menu_art.h"
#include "menu_glyph.h"
#include "menu_gx.h"
#include "menu_internal.h"
#include "menu_ui.h"

void (*menu_glyph_look_of)(unsigned action, menu_glyph_look *out);
unsigned (*menu_glyph_generation)(void);

static void look(unsigned action, menu_glyph_look *g)
{
    memset(g, 0, sizeof *g);
    if (menu_glyph_look_of)
        menu_glyph_look_of(action, g);
    if (g->n || g->text[0])
        return;
    /* no program: the GameCube's letters */
    const char *t = action == MENU_BTN_OK ? "A" : action == MENU_BTN_BACK ? "B" : action == MENU_BTN_X ? "X"
                    : action == MENU_BTN_Y ? "Y" : (action == MENU_BTN_Z || action == MENU_BTN_SOCIAL) ? "Z" : action == MENU_BTN_ENTER ? "A" : action == MENU_BTN_START ? "START"
                    : action == MENU_GLYPH_RACE_A ? "A" : (action == MENU_BTN_L || action == MENU_GLYPH_RACE_L) ? "L"
                    : (action == MENU_BTN_R || action == MENU_GLYPH_RACE_R) ? "R" : (action & (MENU_BTN_CLEFT | MENU_BTN_CRIGHT | MENU_GLYPH_RACE_CLEFT | MENU_GLYPH_RACE_CUP | MENU_GLYPH_RACE_CDOWN)) ? "C"
                    : "+";
    snprintf(g->text, sizeof g->text, "%s", t);
}

/* the first picture's box: the glyph's shape (its width for its height) */
static const menu_art *first(const menu_glyph_look *g)
{
    return g->n ? menu_art_find(g->art[0]) : NULL;
}
static float one_width(const menu_glyph_look *g, float size)
{
    const menu_art *a = first(g);
    if (a)
        return size * (float)a->bw / (float)a->bh;
    const float tw = mui_text_width(MENU_UI, g->text, size * 0.54f);
    return tw + size * 0.62f > size ? tw + size * 0.62f : size;
}
/* two buttons drawn side by side for one action: L R, and X Y (the emblem station's size: X bigger, Y smaller) */
static int pair(unsigned action) { return action == (MENU_BTN_L | MENU_BTN_R) || action == (MENU_BTN_X | MENU_BTN_Y); }
static unsigned pair_a(unsigned action) { return action == (MENU_BTN_X | MENU_BTN_Y) ? MENU_BTN_X : MENU_BTN_L; }
static unsigned pair_b(unsigned action) { return action == (MENU_BTN_X | MENU_BTN_Y) ? MENU_BTN_Y : MENU_BTN_R; }

/* ---- the size rule (menu_glyph.h "Sizes") ---- */
float menu_label_cap(int face, float text_size)
{
    const menu_atlas *at = menu_gx_atlas;
    if (!at)
        return text_size * 0.51f;   /* (Saira's cap height for its ascender-to-descender size, before the fonts load) */
    const menu_face *f = &at->face[face];
    return text_size * f->em_per_size * f->cap;
}
float menu_button_glyph_gap(float cap) { return cap * 0.7f; }   /* a third of a round glyph's width */
/* a picture's height for the cap height. The base is 2.2 times the cap height, a little over the label's whole
 * ascender-to-descender size: the letter inside a prompt (about half its height) is then as tall as the label's
 * capitals, as the Xbox
 * accessibility guidelines ask of text inside glyphs (XAG 101). By each shape's optical weight: a circle reads smaller
 * than a square of its height, a wide or slanted shape larger. (The pictures' boxes are their covered pixels: their
 * transparent margins are trimmed at the build, nothing to allow for.) */
static float optical(const menu_glyph_look *g)
{
    if (!g->n)
        return 2.04f;   /* a key's name in a white key */
    static const struct { const char *prefix; float k; } t[] = {
        /* GameCube (m-overlay): A big and B smaller as on the pad; the beans upright and narrow; Z and Start the
         * pad's small pills, kept large enough to read */
        {"m-overlay/a-", 2.20f}, {"m-overlay/b-", 1.87f}, {"m-overlay/x-", 2.09f}, {"m-overlay/y-", 2.09f},
        {"m-overlay/z-", 1.76f}, {"m-overlay/start-", 1.76f}, {"m-overlay/", 2.20f},
        /* Kenney: round face buttons 2.2, square keys 2.04, wide keys (arrows across) and shoulders 1.81, triggers 2.09 */
        {"kenney/keyboard_arrows_", 1.81f}, {"kenney/keyboard_", 2.04f}, {"kenney/mouse", 2.20f},
        {"kenney/xbox_lb", 1.81f}, {"kenney/xbox_rb", 1.81f}, {"kenney/switch_button_l", 1.81f},
        {"kenney/switch_button_r", 1.81f}, {"kenney/playstation_trigger_l1", 1.81f},
        {"kenney/playstation_trigger_r1", 1.81f}, {"kenney/xbox_button_menu", 2.04f}, {"kenney/xbox_button_view", 2.04f},
        {"kenney/playstation5_", 2.04f}, {"kenney/gamecube_trigger_", 2.09f}, {"kenney/xbox_lt", 2.09f},
        {"kenney/xbox_rt", 2.09f}, {"kenney/", 2.20f}};
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (!strncmp(g->art[0], t[i].prefix, strlen(t[i].prefix)))
            return t[i].k;
    return 2.04f;
}
static float height_of(const menu_glyph_look *g, float cap) { return cap * optical(g); }

float menu_button_glyph_width(unsigned action, float cap)
{
    if (pair(action))
        return menu_button_glyph_width(pair_a(action), cap) + cap * 0.3f + menu_button_glyph_width(pair_b(action), cap);
    menu_glyph_look g;
    look(action, &g);
    return one_width(&g, height_of(&g, cap));
}

static uint32_t rgba(uint32_t rgb, float a)
{
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    return rgb << 8 | (uint32_t)(a * 255.0f + 0.5f);
}

/* each picture of the glyph into the box (x0 y0 x1 y1, the first picture's box), through `quad` */
typedef void (*quad_fn)(float x0, float y0, float x1, float y1, menu_gx_image im, uint32_t colour);
static void pictures(const menu_glyph_look *g, float x0, float y0, float x1, float y1, float px, float a, quad_fn quad)
{
    const menu_art *f = first(g);
    const float k = (x1 - x0) / (float)f->bw;          /* units a pixel of the pictures */
    const float up = y1 > y0 ? 1 : -1, size = x1 - x0 > (y1 - y0) * up ? x1 - x0 : (y1 - y0) * up;
    /* first their shade under all of them, as the words' own (a white glyph reads on a white course): a soft
     * ring of dark about each picture and a drop below it, the picture itself stretched and darkened */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < g->n && i < 3; i++) {
            const menu_art *p = menu_art_find(g->art[i]);
            if (!p)
                continue;
            const float grow = pass ? 0 : size * 0.07f, dx = pass ? size * 0.03f : 0, dy = pass ? size * 0.05f * up : 0;
            const float bx0 = x0 + (float)(p->x - f->x) * k - grow + dx, by0 = y0 + (float)(p->y - f->y) * k * up - grow * up + dy;
            const float bx1 = bx0 + (float)p->bw * k + 2 * grow, by1 = by0 + ((float)p->bh * k + 2 * grow) * up;
            int w = (int)((bx1 - bx0) * px * 0.5f + 0.5f), h = (int)((by1 - by0) * up * px * 0.5f + 0.5f);
            w = w < 1 ? 1 : w > 256 ? 256 : w, h = h < 1 ? 1 : h > 256 ? 256 : h;   /* (half size: softer) */
            const menu_gx_image im = menu_art_image(p, p->x, p->y, p->x + p->bw, p->y + p->bh, w, h);
            if (im)
                quad(bx0, by0, bx1, by1, im, menu_art_tint(p, rgba(0x000000, a * (pass ? 0.45f : 0.3f))));
        }
    for (int i = 0; i < g->n && i < 3; i++) {
        const menu_art *p = menu_art_find(g->art[i]);
        if (!p)
            continue;
        /* (the pictures of a glyph share their whole picture's frame: the D-pad's gate and its pressed sides) */
        const float bx0 = x0 + (float)(p->x - f->x) * k, by0 = y0 + (float)(p->y - f->y) * k * (y1 > y0 ? 1 : -1);
        const float bx1 = bx0 + (float)p->bw * k, by1 = by0 + (float)p->bh * k * (y1 > y0 ? 1 : -1);
        int w = (int)((bx1 - bx0) * px + 0.5f), h = (int)(((by1 > by0 ? by1 - by0 : by0 - by1)) * px + 0.5f);
        w = w < 1 ? 1 : w > 512 ? 512 : w, h = h < 1 ? 1 : h > 512 ? 512 : h;
        const menu_gx_image im = menu_art_image(p, p->x, p->y, p->x + p->bw, p->y + p->bh, w, h);
        if (im)
            quad(bx0, by0, bx1, by1, im, menu_art_tint(p, rgba(g->rgb[i] ? g->rgb[i] : 0xFFFFFF, a)));
    }
}

unsigned menu_button_action_of(const char *n)
{
    static const struct { const char *name; unsigned action; } t[] = {
        {"A", MENU_BTN_OK}, {"B", MENU_BTN_BACK}, {"X", MENU_BTN_X}, {"Y", MENU_BTN_Y}, {"Z", MENU_BTN_Z},
        {"START", MENU_BTN_START}, {"Start", MENU_BTN_START}, {"L", MENU_BTN_L}, {"R", MENU_BTN_R},
        {"L R", MENU_BTN_L | MENU_BTN_R}, {"D-Pad", MENU_BTN_LEFT | MENU_BTN_RIGHT}, {"C", MENU_BTN_CLEFT | MENU_BTN_CRIGHT},
        {"SOCIAL", MENU_BTN_SOCIAL}, {"ENTER", MENU_BTN_ENTER}};
    for (size_t i = 0; n && i < sizeof t / sizeof t[0]; i++)
        if (!strcmp(n, t[i].name))
            return t[i].action;
    return 0;
}

/* 1 while the glyphs are the keyboard's keys (OK shows Enter): pages whose keys differ by device (Social) */
int menu_glyphs_keyboard(void)
{
    menu_glyph_look g;
    look(MENU_BTN_OK, &g);
    return g.n > 0 && g.art[0] && !strncmp(g.art[0], "kenney/keyboard", 15);
}

/* ---- flat ---- */
static void flat_quad(float x0, float y0, float x1, float y1, menu_gx_image im, uint32_t colour)
{
    menu_gx_image_rect(mui_efb_x(x0), mui_efb_y(y0), mui_efb_x(x1), mui_efb_y(y1), im, NULL, colour);
}
static float one(const menu_glyph_look *g, float x, float y, float size, float a)
{
    const float w = one_width(g, size);
    if (first(g)) {
        if (!menu_gx_mask_pass)
            pictures(g, x, y - size / 2, x + w, y + size / 2, mui_screen_px(), a, flat_quad);
        return w;
    }
    mui_rrect(x, y - size / 2, x + w, y + size / 2, size / 2, rgba(0xFFFFFF, a));
    mui_text_align(x + w / 2, y, MENU_UI, g->text, size * 0.54f, 2, rgba(0x000000, a));
    return w;
}
float menu_button_glyph(unsigned action, float x, float y, float cap, float a)
{
    if (pair(action)) {
        const float l = menu_button_glyph(pair_a(action), x, y, cap, a);
        return l + cap * 0.3f + menu_button_glyph(pair_b(action), x + l + cap * 0.3f, y, cap, a);
    }
    menu_glyph_look g;
    look(action, &g);
    return one(&g, x, y, height_of(&g, cap), a);
}

/* a look of the program's own (Options > CONTROLLERS: a mapped input's glyph), as menu_button_glyph draws an action's */
float menu_glyph_look_draw(const menu_glyph_look *g, float x, float y, float cap, float a)
{
    return one(g, x, y, height_of(g, cap), a);
}
float menu_glyph_look_width(const menu_glyph_look *g, float cap)
{
    return one_width(g, height_of(g, cap));
}

/* ---- in a plane (y up) ---- */
static void plane_quad(float x0, float y0, float x1, float y1, menu_gx_image im, uint32_t colour)
{
    /* y0 is the top (the larger y), y1 the bottom */
    const menu_gx_vert v[4] = {{x0, y0, 0, colour, 0, 0}, {x1, y0, 0, colour, 1, 0}, {x1, y1, 0, colour, 1, 1},
                               {x0, y1, 0, colour, 0, 1}};
    mui_plane_quad(v, im);
}
float menu_button_glyph_plane(unsigned action, float x, float y, float cap, float a)
{
    if (pair(action)) {
        const float l = menu_button_glyph_plane(pair_a(action), x, y, cap, a);
        return l + cap * 0.3f + menu_button_glyph_plane(pair_b(action), x + l + cap * 0.3f, y, cap, a);
    }
    menu_glyph_look g;
    look(action, &g);
    const float size = height_of(&g, cap), w = one_width(&g, size);
    if (first(&g)) {
        if (!menu_gx_mask_pass)
            pictures(&g, x, y + size / 2, x + w, y - size / 2, mui_plane_screen_px(), a, plane_quad);
        return w;
    }
    const float r = size / 2;
    const uint32_t c = rgba(0xFFFFFF, a);
    if (w > size + 0.5f)   /* a wide key (a key's name): a plate (the plane has no round rectangle) */
        mui_plane_rect(x, y - r, x + w, y + r, c);
    else
        for (int k = 0; k < 8; k++) {   /* a round one: an octagon as eight wedges about its middle */
            const float a0 = (float)k * 0.785398f, a1 = a0 + 0.785398f, cx = x + r;
            const menu_gx_vert v[4] = {{cx, y, 0, c, 0, 0}, {cx + r * cosf(a0), y + r * sinf(a0), 0, c, 0, 0},
                                       {cx + r * cosf(a1), y + r * sinf(a1), 0, c, 0, 0}, {cx, y, 0, c, 0, 0}};
            mui_plane_quad(v, 0);
        }
    const float tw = mui_text_width(MENU_UI, g.text, size * 0.54f);
    mui_plane_text(x + (w - tw) / 2, y, MENU_UI, g.text, size * 0.54f, rgba(0x000000, a));
    return w;
}

const char *menu_glyph_said(unsigned action)
{
    static char said[64];
    menu_glyph_look g;
    look(action, &g);
    const char *a = g.n && g.art[0] ? g.art[0] : g.text, *slash = strrchr(a, '/');
    snprintf(said, sizeof said, "%s", slash ? slash + 1 : a);
    return said;
}

const char *menu_hint_key(unsigned action)
{
    static const struct { unsigned a; const char *k; } keys[] = {
        {MENU_BTN_OK, "a"}, {MENU_BTN_BACK, "b"}, {MENU_BTN_X, "x"}, {MENU_BTN_Y, "y"}, {MENU_BTN_Z, "z"},
        {MENU_BTN_START, "start"}, {MENU_BTN_L, "l"}, {MENU_BTN_R, "r"}, {MENU_BTN_L | MENU_BTN_R, "lr"},
        {MENU_BTN_UP | MENU_BTN_DOWN, "updown"}, {MENU_BTN_LEFT | MENU_BTN_RIGHT, "leftright"}, {MENU_BTN_UP, "up"},
        {MENU_BTN_DOWN, "down"}, {MENU_BTN_LEFT, "left"}, {MENU_BTN_RIGHT, "right"}, {MENU_BTN_ENTER, "enter"},
        {MENU_BTN_SOCIAL, "social"}, {MENU_BTN_CLEFT | MENU_BTN_CRIGHT, "cstick"}, {MENU_BTN_DLEFT | MENU_BTN_DRIGHT, "dpad"},
        {MENU_GLYPH_STICK, "stick"}, {MENU_BTN_X | MENU_BTN_Y, "xy"}};
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (keys[i].a == action)
            return keys[i].k;
    static char other[16][16];
    static int n;
    char *o = other[n++ & 15];
    snprintf(o, 16, "btn%x", action);
    return o;
}
