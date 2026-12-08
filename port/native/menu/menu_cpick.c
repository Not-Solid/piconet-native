/* menu_cpick.c: the colour picker (menu_cpick.h; GARAGE.md "The colour picker").
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_cpick.h"
#include "menu_tree.h"
#include "menu_2d.h"
#include "menu_gx.h"
#include "menu_ui.h"

#define PI_F 3.14159265358979f
#define WHITE TC(MENU_WHITE)
#define DIM TC(MENU_DIM)
#define BLACK TC(MENU_BLACK)
#define GREEN TC(MENU_ACCENT)
#define WELL 0x171917FFu
#define RAISED 0x232623FFu

enum { H_SWATCH = 0, H_WHEEL = CPICK_WHEEL_HIT, H_RICH, H_BRIGHT, H_HEX, H_OSK };

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static void rgb_hsv(uint32_t rgb, float o[3])
{
    const float r = (float)((rgb >> 24) & 0xFF) / 255.0f, g = (float)((rgb >> 16) & 0xFF) / 255.0f, b = (float)((rgb >> 8) & 0xFF) / 255.0f;
    const float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), d = mx - mn;
    float h = 0;
    if (d > 1e-6f)
        h = mx == r ? fmodf((g - b) / d + 6.0f, 6.0f) : mx == g ? (b - r) / d + 2.0f : (r - g) / d + 4.0f;
    o[0] = h / 6.0f, o[1] = mx > 0 ? d / mx : 0, o[2] = mx;
}
static uint32_t hsv_rgb(const float h[3]) { return menu_gx_hsv(h[0], h[1], h[2], 0) & 0xFFFFFF00u; }
uint32_t cpick_rgb(const cpick *c) { return hsv_rgb(c->hsv); }

/* a hue-only colour stays at its one level, whatever was loaded or shown */
static void level(cpick *c)
{
    if (c->hue_only)
        c->hsv[1] = c->level[0], c->hsv[2] = c->level[1];
}
static int rows(const cpick *c) { return c->hue_only ? CPICK_WHEEL + 1 : CPICK_ROWS; }
static void show_swatch(cpick *c, int i)
{
    if (i == CPICK_OWN) {
        if (c->own_on)
            rgb_hsv(c->own, c->hsv), c->known = 1;
    } else if (i >= 0 && i < c->nswatch) {
        c->known = c->swatch[i] != 0;
        if (c->known)
            rgb_hsv(c->swatch[i], c->hsv);
    }
    level(c);
}
void cpick_load(cpick *c, int nswatch, const uint32_t swatch[4], int kept, uint32_t own, int hit_base)
{
    const int row = c->row, typing = c->typing;
    c->nswatch = nswatch < 0 ? 0 : nswatch > 4 ? 4 : nswatch;
    for (int i = 0; i < 4; i++)
        c->swatch[i] = i < c->nswatch && swatch ? swatch[i] & 0xFFFFFF00u : 0;
    c->kept = kept, c->hit_base = hit_base, c->changed = 0, c->drag = 0;
    c->own_on = kept == CPICK_OWN, c->own = own & 0xFFFFFF00u;
    c->focus = kept >= 0 ? kept : 0;
    c->known = 0, c->hue_only = 0;
    show_swatch(c, c->focus);
    c->row = row >= 0 && row < CPICK_ROWS ? row : CPICK_SWATCH;
    if (typing)
        c->typing = 0, mui_osk_close(&c->osk), mui_focused() == &c->hex ? mui_focus(NULL) : (void)0;
}
void cpick_hue_only(cpick *c, float richness, float brightness)
{
    c->hue_only = 1, c->level[0] = clamp01(richness), c->level[1] = clamp01(brightness);
    level(c);
    if (c->own_on)                          /* (YOURS as it is shown: an older one at another level, at this one) */
        c->own = hsv_rgb(c->hsv);
    if (c->row >= rows(c))
        c->row = rows(c) - 1;
}
void cpick_value(const cpick *c, int *n, uint32_t *rgb)
{
    *n = c->focus != CPICK_OWN && c->focus < c->nswatch ? c->focus : -1;
    *rgb = hsv_rgb(c->hsv);
}
int cpick_typing(const cpick *c) { return c->typing; }

/* the own colour moved: YOURS takes it */
static int own_moved(cpick *c)
{
    level(c);
    c->own = hsv_rgb(c->hsv), c->own_on = 1, c->known = 1, c->focus = CPICK_OWN, c->changed = 1;
    return CPICK_PREVIEW;
}
static int parse_hex(const char *s, uint32_t *rgb)
{
    char d[8];
    int n = 0;
    for (; *s; s++) {
        if (*s == '#' || *s == ' ')
            continue;
        if (!isxdigit((unsigned char)*s) || n >= 6)
            return 0;
        d[n++] = *s;
    }
    d[n] = 0;
    unsigned v = 0;
    if (n == 3) {
        for (int i = 0; i < 3; i++) {
            const unsigned h = (unsigned)(isdigit((unsigned char)d[i]) ? d[i] - '0' : (tolower((unsigned char)d[i]) - 'a' + 10));
            v = v << 8 | (h * 17u);
        }
    } else if (n == 6)
        sscanf(d, "%x", &v);
    else
        return 0;
    *rgb = (uint32_t)v << 8;
    return 1;
}
static void hex_open(cpick *c, double now, int pad)
{
    char t[12];
    snprintf(t, sizeof t, "%06X", hsv_rgb(c->hsv) >> 8);
    mui_field_init(&c->hex, MUI_FIELD_PLAIN, 7, "RRGGBB");
    mui_field_set(&c->hex, c->known ? t : "");
    mui_focus(&c->hex);
    c->typing = 1, c->row = CPICK_HEX, c->before = hsv_rgb(c->hsv);
    c->osk.no_hints = 1;
    if (pad)
        mui_osk_open(&c->osk, now);
}
static int hex_end(cpick *c, int keep)
{
    c->typing = 0;
    mui_osk_close(&c->osk);
    if (mui_focused() == &c->hex)
        mui_focus(NULL);
    uint32_t rgb;
    if (keep && parse_hex(mui_field_text(&c->hex), &rgb)) {
        rgb_hsv(rgb, c->hsv);
        own_moved(c);
        return CPICK_KEEP;
    }
    if (!keep && c->changed) {             /* Esc: the colour shown before typing again */
        rgb_hsv(c->before, c->hsv);
        return CPICK_PREVIEW;
    }
    return CPICK_NONE;
}

int cpick_input(cpick *c, double now, uint32_t held, uint32_t pr, uint32_t repeat)
{
    if (c->typing) {
        const uint32_t was = hsv_rgb(c->hsv);
        if (c->osk.open)
            mui_osk_input(&c->osk, &c->hex, held, pr, now);
        else if (pr & MENU_BTN_OK)
            mui_osk_open(&c->osk, now);
        else if (pr & MENU_BTN_BACK)
            c->hex.event = MUI_CANCEL;
        const int e = mui_field_take(&c->hex);
        if (e == MUI_SENT)
            return hex_end(c, 1);
        if (e == MUI_CANCEL)
            return hex_end(c, 0);
        uint32_t rgb;                       /* a whole value typed: shown at once */
        if (parse_hex(mui_field_text(&c->hex), &rgb) && rgb != was) {
            rgb_hsv(rgb, c->hsv);
            return own_moved(c);
        }
        return CPICK_NONE;
    }
    if ((pr & MENU_BTN_X) && !c->hue_only) {
        hex_open(c, now, 1);
        return CPICK_NONE;
    }
    if (pr & MENU_BTN_UP)
        c->row = c->row > 0 ? c->row - 1 : 0;
    if (pr & MENU_BTN_DOWN)
        c->row = c->row < rows(c) - 1 ? c->row + 1 : rows(c) - 1;
    if ((pr & MENU_BTN_OK) && c->row == CPICK_HEX) {
        hex_open(c, now, 1);
        return CPICK_NONE;
    }
    const uint32_t lr = pr | (c->row == CPICK_WHEEL || c->row == CPICK_RICH || c->row == CPICK_BRIGHT ? repeat : 0);
    const int step = (lr & MENU_BTN_RIGHT) ? 1 : (lr & MENU_BTN_LEFT) ? -1 : 0;
    if (pr & (MENU_BTN_LEFT | MENU_BTN_RIGHT))
        c->lr_t = now;                      /* (a direction pressed: held from now) */
    int r = CPICK_NONE;
    if (step) {
        switch (c->row) {
        case CPICK_SWATCH: {
            int f = c->focus == CPICK_OWN ? c->nswatch : c->focus;
            f += step;
            f = f < 0 ? 0 : f > c->nswatch ? c->nswatch : f;
            c->focus = f == c->nswatch ? CPICK_OWN : f;
            if (c->focus == CPICK_OWN && !c->own_on)   /* (YOURS before any own colour: from the one shown) */
                level(c), c->own = hsv_rgb(c->hsv), c->own_on = c->known;
            show_swatch(c, c->focus);
            c->changed = c->focus != c->kept;
            r = CPICK_PREVIEW;
            break;
        }
        case CPICK_WHEEL: {
            /* a press a 48th of the way round; held, the caller's repeats (10 then 20 a second) a 48th each, and two
             * 48ths once held CPICK_WHEEL_FAST_AT s: a half turn in about 1.7 s, the whole in about 2.3 (3.3 before) */
            const int fast = !(pr & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) && now - c->lr_t >= CPICK_WHEEL_FAST_AT;
            /* (Right and the wheel up turn the knob clockwise, as a dial's: the hues run the other way round) */
            c->hsv[0] = fmodf(c->hsv[0] - (float)(step * (fast ? 2 : 1)) / 48.0f + 2.0f, 1.0f);
            r = own_moved(c);
            break;
        }
        case CPICK_RICH:
        case CPICK_BRIGHT: {
            float *v = &c->hsv[c->row == CPICK_RICH ? 1 : 2];
            *v = clamp01(*v + (float)step * 0.05f);
            r = own_moved(c);
            break;
        }
        default: break;
        }
    }
    if (pr & MENU_BTN_OK) {
        c->kept = c->focus, c->changed = 0;
        return CPICK_KEEP;
    }
    if (pr & MENU_BTN_BACK)
        return c->changed ? CPICK_DROP : CPICK_BACK;
    return r;
}

/* ---- drawing ---- */
static float s_x, s_y, s_w;               /* the last drawing's place */
static void sw_box(const cpick *c, int i, float *x0, float *w)
{
    const float pitch = s_w * 0.14f, ww = s_w * 0.115f;
    const int slot = i == CPICK_OWN ? c->nswatch : i;
    *x0 = s_x + 10 + (float)slot * pitch + (i == CPICK_OWN && c->nswatch ? s_w * 0.025f : 0);
    *w = ww;
}
/* the height cpick_draw takes at width w, from the state alone (a panel sizes itself before it draws the picker: a
 * height measured from the drawing came a frame late, and the panel's lower edge jumped at each open and tab) */
float cpick_height(cpick *c, float w)
{
    const float top = w * 0.26f, R = w * 0.19f;
    if (c->typing && c->osk.open)           /* the pads' keyboard, the box under it */
        return top + mui_osk_height(&c->osk, &c->hex, w - 20) + 90;
    if (c->hue_only)                        /* the wheel's lower edge */
        return top + R + 10 + R + 20;
    return top + w * 0.34f + 74 + 10;       /* the HEX box's */
}
static float draw(cpick *c, float x, float y, float w, double now);
float cpick_draw(cpick *c, float x, float y, float w, double now)
{
    /* the driver's tree: PAGE/.../colour, its swatches by number (swatches/1 .. 4, swatches/yours), hue, richness,
     * brightness (sliders, 0..360 and 0..100), hex (a field) */
    mt_push("colour", MT_PANEL, NULL, 0, 0);
    const float h = draw(c, x, y, w, now);
    mt_pop();
    return h;
}
static float draw(cpick *c, float x, float y, float w, double now)
{
    s_x = x, s_y = y, s_w = w;
    const int H = c->hit_base;
    /* the swatches: the stock ones 1-4, then YOURS; the kept one framed white, the focus the pad's ring */
    const float sy = y + w * 0.05f, sh = w * 0.085f;
    mt_push("swatches", MT_LIST, NULL, 0, MT_IF(c->row == CPICK_SWATCH && !c->typing, MT_FOCUSED));
    for (int i = 0; i <= c->nswatch; i++) {
        const int id = i == c->nswatch ? CPICK_OWN : i;
        float x0, ww;
        sw_box(c, id, &x0, &ww);
        uint32_t fill = id == CPICK_OWN ? (c->own_on ? c->own | 0xFF : WELL) : (c->swatch[id] ? c->swatch[id] | 0xFF : RAISED);
        if (id == c->kept)
            m2_plate(x0 - 7, sy, ww + 14, sh + 16, WHITE), m2_plate(x0 - 3, sy, ww + 6, sh + 8, BLACK);
        m2_plate(x0, sy, ww, sh, fill);
        if (id == CPICK_OWN && !c->own_on)
            m2_tx(x0 + ww / 2, sy, MENU_UI, "+", 34, 2, DIM);
        const int focus = c->row == CPICK_SWATCH && id == c->focus && !c->typing;
        char num[8];
        snprintf(num, sizeof num, "%d", i + 1);
        const char *lab = id == CPICK_OWN ? "YOURS" : num;
        const float lw = m2_tw(MENU_UI, lab, 30);
        if (focus)
            m2_plate(x0 + ww / 2 - lw / 2 - 12, sy + sh * 0.5f + 46, lw + 24, 40, GREEN);
        m2_tx(x0 + ww / 2, sy + sh * 0.5f + 46, MENU_UI, lab, 30, 2, focus ? BLACK : WHITE);
        m2_hit(H + H_SWATCH + (id == CPICK_OWN ? 4 : id), x0 - 8, sy - sh / 2 - 8, x0 + ww + 8, sy + sh * 0.5f + 70);
        mt_node(id == CPICK_OWN ? "yours" : num, MT_ITEM, lab, H + H_SWATCH + (id == CPICK_OWN ? 4 : id),
                MT_IF(focus, MT_FOCUSED) | MT_IF(id == c->kept, MT_SELECTED),
                id == CPICK_OWN && !c->own_on ? NULL : mt_k("#%06X", fill >> 8));
    }
    mt_pop();
    const float top = y + w * 0.26f;
    if (c->typing && c->osk.open) {         /* the pads' keyboard where the wheel and bars stand */
        const float kw = w - 20, kh = mui_osk_height(&c->osk, &c->hex, kw);
        mui_osk_draw(&c->osk, &c->hex, x + 10, top - 20, kw, now);
        mui_field_draw(&c->hex, x + 10, top + kh, x + w * 0.5f, top + kh + 70, 36, 1, now);
        mt_node("hex", MT_FIELD, "HEX", 0, MT_FOCUSED | MT_EDITING, c->hex.text);
        mui_tree_rect(x + 10, top + kh, x + w * 0.5f, top + kh + 70);
        return cpick_height(c, w);
    }
    /* the wheel: the hues round a ring, the knob on the hue shown (a white rim, the colour inside) */
    const float R = w * 0.19f, r0 = R * 0.84f, cx = x + 10 + R, cy = top + R + 10;
    c->wheel[0] = cx, c->wheel[1] = cy, c->wheel[2] = R;
    if (!menu_gx_mask_pass) {
        const float ux = m2_x_efb(cx + 1) - m2_x_efb(cx), uy = m2_y_efb(cy + 1) - m2_y_efb(cy);
        /* (menu_gx_hue_ring's y is upward: the hues run counter-clockwise from red at the right, the usual wheel's way:
         * red, yellow above it, green, cyan at the left, blue, magenta. Until 2026-11-19 a flip ran them clockwise) */
        mtx34 m = {{{ux, 0, 0, m2_x_efb(cx)}, {0, uy, 0, m2_y_efb(cy)}, {0, 0, 0, -0.5f}}};
        menu_gx_load_mtx(&m);
        menu_gx_hue_ring(0, 0, r0, R, 96, 255);
        if (c->known) {
            const float a = c->hsv[0] * 2 * PI_F, kx = cosf(a) * (r0 + R) / 2, ky = -sinf(a) * (r0 + R) / 2;
            const int f = c->row == CPICK_WHEEL;
            for (int pass = 0; pass < 2; pass++) {
                const float kr = (pass ? 0.13f : 0.19f) * R * (f ? 1.15f : 1.0f);
                menu_gx_vert v[26];
                const uint32_t col = pass ? (hsv_rgb(c->hsv) | 0xFF) : 0xFFFFFFFFu;
                v[0] = (menu_gx_vert){kx, ky, 0, col, 0, 0};
                for (int i = 0; i <= 24; i++)
                    v[1 + i] = (menu_gx_vert){kx + kr * cosf((float)i * 2 * PI_F / 24), ky + kr * sinf((float)i * 2 * PI_F / 24), 0, col, 0, 0};
                menu_gx_draw(MENU_GX_FAN, v, 26, 0);
            }
        }
        const float q[4][3] = {{-R, -R, 0}, {R, -R, 0}, {R, R, 0}, {-R, R, 0}};
        menu_gx_hit_quad(H + H_WHEEL, q);
        mtx34 id = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
        menu_gx_load_mtx(&id);
    }
    if (c->row == CPICK_WHEEL)
        m2_ring(cx - R - 10, cy - R - 10, cx + R + 10, cy + R + 10, 14, 2.5f, WHITE);
    mt_node("hue", MT_SLIDER, NULL, H + H_WHEEL, MT_IF(c->row == CPICK_WHEEL, MT_FOCUSED),
            c->known ? mt_k("%d", (int)lroundf(c->hsv[0] * 360.0f) % 360) : NULL);
    m2_tree_rect(cx - R, cy - R, cx + R, cy + R);
    if (c->hue_only)                        /* a hue alone: the wheel is all of it */
        return cpick_height(c, w);
    /* SATURATION (the code's "richness") and BRIGHTNESS: from grey or black to the colour; the word shown is the usual one
     * (the owner, 2026-12-05: "Why do you call it Richness") */
    const float bx0 = x + w * 0.46f, bx1 = x + w - 24;
    for (int j = 0; j < 2; j++) {
        const float by = top + w * (j ? 0.24f : 0.10f);
        const int focus = c->row == (j ? CPICK_BRIGHT : CPICK_RICH);
        m2_tx(bx0, by - 46, MENU_UI, j ? "BRIGHTNESS" : "SATURATION", 30, 0, focus ? WHITE : DIM);
        float h0[3] = {c->hsv[0], j ? c->hsv[1] : 0, j ? 0 : c->hsv[2]}, h1[3] = {c->hsv[0], j ? c->hsv[1] : 1, j ? 1 : c->hsv[2]};
        const uint32_t a = hsv_rgb(h0) | 0xFF, z = hsv_rgb(h1) | 0xFF;
        if (!menu_gx_mask_pass) {
            const uint32_t cc[4] = {a, z, z, a};
            menu_gx_rect4(m2_x_efb(bx0 + 7), m2_y_efb(by - 7), m2_x_efb(bx1 - 7), m2_y_efb(by + 7), cc, 1);
        }
        m2_disc(bx0 + 7, by, 7, a), m2_disc(bx1 - 7, by, 7, z);
        if (c->known) {
            const float kx = bx0 + 7 + (bx1 - bx0 - 14) * c->hsv[j ? 2 : 1];
            m2_disc(kx, by, focus ? 22 : 18, WHITE);
            if (focus)
                m2_disc(kx, by, 13, hsv_rgb(c->hsv) | 0xFF);
        }
        m2_hit(H + (j ? H_BRIGHT : H_RICH), bx0, by - 28, bx1, by + 28);
        mt_node(j ? "brightness" : "richness", MT_SLIDER, j ? "BRIGHTNESS" : "SATURATION", H + (j ? H_BRIGHT : H_RICH),
                MT_IF(focus, MT_FOCUSED), c->known ? mt_k("%d", (int)lroundf(c->hsv[j ? 2 : 1] * 100.0f)) : NULL);
        c->bar[j][0] = bx0 + 7, c->bar[j][1] = bx1 - 7;
    }
    /* HEX: the value, or the box typed into */
    const float hy0 = top + w * 0.34f, hy1 = hy0 + 74, hx1 = bx0 + w * 0.34f;
    if (c->typing)
        mui_field_draw(&c->hex, bx0, hy0, hx1, hy1, 38, 1, now);
    else {
        m2_rrect(bx0, hy0, hx1, hy1, 6, BLACK);
        /* (2 at the least: a thinner line falls between the picture's rows at some sizes, its bottom edge gone at 16:9) */
        mui_outline(bx0, hy0, hx1, hy1, c->row == CPICK_HEX ? 2.5f : 2.0f, c->row == CPICK_HEX ? WHITE : 0x5C615CFFu);
        char hex[12];
        if (c->known)
            snprintf(hex, sizeof hex, "#%06X", hsv_rgb(c->hsv) >> 8);
        else
            snprintf(hex, sizeof hex, "#");
        m2_tx(bx0 + 22, (hy0 + hy1) / 2, MENU_UI, hex, 40, 0, WHITE);
    }
    m2_hit(H + H_HEX, bx0, hy0, hx1, hy1);
    mt_node("hex", MT_FIELD, "HEX", H + H_HEX, MT_IF(c->row == CPICK_HEX, MT_FOCUSED) | MT_IF(c->typing, MT_EDITING),
            c->typing ? c->hex.text : c->known ? mt_k("#%06X", hsv_rgb(c->hsv) >> 8) : "#");
    return cpick_height(c, w);
}

/* ---- the pointer ---- */
static int wheel_at(cpick *c, float x, float y)
{
    const float dx = x - c->wheel[0], dy = y - c->wheel[1];
    if (dx * dx + dy * dy < 1)
        return CPICK_NONE;
    /* the hue under the pointer, as the ring and its knob are drawn: menu_gx_hue_ring's upward y, so on the picture
     * the hues run counter-clockwise (the picture's y is down: the angle is atan2 of -dy). (Until 2026-11-17 the press
     * chose the hue mirrored top to bottom; until 2026-11-19 the ring ran clockwise, the mirror of the usual wheel.) */
    c->hsv[0] = fmodf(atan2f(-dy, dx) / (2 * PI_F) + 1.0f, 1.0f);
    return own_moved(c);
}
int cpick_click(cpick *c, int id, uint32_t btn, float x, float y, double now)
{
    const int k = id - c->hit_base, wheel = btn != MENU_BTN_OK, up = btn == MENU_BTN_RIGHT;
    if (k < 0 || k >= CPICK_HITS)
        return CPICK_NONE;
    if (k >= H_SWATCH && k < H_SWATCH + 5) {
        c->row = CPICK_SWATCH;
        if (wheel)
            return cpick_input(c, now, 0, up ? MENU_BTN_RIGHT : MENU_BTN_LEFT, 0);
        const int i = k == 4 ? CPICK_OWN : k;
        if (i != CPICK_OWN && i >= c->nswatch)
            return CPICK_NONE;
        c->focus = i;
        show_swatch(c, i);
        c->kept = i, c->changed = 0;
        return CPICK_KEEP;
    }
    if (k == H_WHEEL) {
        c->row = CPICK_WHEEL;
        if (wheel)
            return cpick_input(c, now, 0, up ? MENU_BTN_RIGHT : MENU_BTN_LEFT, 0);
        c->drag = k;
        return wheel_at(c, x, y);
    }
    if (c->hue_only)                        /* (no bars and no HEX box drawn: none of their ids come) */
        return CPICK_NONE;
    if (k == H_RICH || k == H_BRIGHT) {
        c->row = k == H_RICH ? CPICK_RICH : CPICK_BRIGHT;
        if (wheel)
            return cpick_input(c, now, 0, up ? MENU_BTN_RIGHT : MENU_BTN_LEFT, 0);
        c->drag = k;
        const float *b = c->bar[k == H_RICH ? 0 : 1];
        if (b[1] > b[0])
            c->hsv[k == H_RICH ? 1 : 2] = clamp01((x - b[0]) / (b[1] - b[0]));
        return own_moved(c);
    }
    if (k == H_HEX && !wheel) {
        if (!c->typing)
            hex_open(c, now, 0);
        return CPICK_NONE;
    }
    return CPICK_NONE;
}
int cpick_pointer(cpick *c, float x, float y, int valid, int held, double now)
{
    if (c->typing && valid)
        mui_osk_pointer(&c->osk, &c->hex, x, y, 0, now);
    if (!c->drag)
        return CPICK_NONE;
    if (!held) {                           /* let go: kept (a click acts on what is under it) */
        c->drag = 0, c->kept = CPICK_OWN, c->changed = 0;
        return CPICK_KEEP;
    }
    if (!valid)
        return CPICK_NONE;
    if (c->drag == H_WHEEL)
        return wheel_at(c, x, y);
    const int j = c->drag == H_RICH ? 0 : 1;
    if (c->bar[j][1] > c->bar[j][0]) {
        c->hsv[j ? 2 : 1] = clamp01((x - c->bar[j][0]) / (c->bar[j][1] - c->bar[j][0]));
        return own_moved(c);
    }
    return CPICK_NONE;
}
int cpick_hover(cpick *c, int id, int apply)
{
    const int k = id - c->hit_base;
    if (k < 0 || k >= CPICK_HITS)
        return 0;
    if (k >= H_SWATCH && k < H_SWATCH + 5 && apply && !c->drag) {
        const int i = k == 4 ? CPICK_OWN : k;
        if ((i == CPICK_OWN || i < c->nswatch) && (c->row != CPICK_SWATCH || c->focus != i))
            c->row = CPICK_SWATCH, c->focus = i, show_swatch(c, i), c->changed = i != c->kept;
    }
    return k < H_WHEEL || k == H_HEX;
}
