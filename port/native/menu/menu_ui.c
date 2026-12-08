/* menu_ui.c: flat drawing in the picture's 1080ths, text fields, the on-screen keyboard (menu_ui.h; README.md "Text
 * entry, the on-screen keyboard and scrolling lists"). Lists and the chat history are menu_ui_list.c.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_ui.h"
#include "menu_tree.h"
#include "menu_social.h"
#include "menu_glyph.h"

char *(SIM_PROGCALL *mui_clipboard_get)(void);
void (SIM_PROGCALL *mui_clipboard_set)(const char *utf8);

/* ==== the frame ==== */
static float s_W = 1920, s_ux = 1, s_uy = 1, s_pxh = 1;

float mui_frame(float aspect, uint32_t picture_width)
{
    s_W = 1080.0f * (aspect > 0.5f ? aspect : 16.0f / 9.0f);
    s_ux = (float)menu_gx_efb_width() / s_W, s_uy = (float)menu_gx_efb_height() / 1080.0f;
    const float across = picture_width ? (float)picture_width : (float)menu_gx_efb_width() * 2.0f;
    s_pxh = across / s_W;
    menu_gx_2d();
    return s_W;
}
float mui_width(void) { return s_W; }
float mui_screen_px(void) { return s_pxh; }
float mui_efb_x(float x) { return x * s_ux; }
float mui_efb_y(float y) { return y * s_uy; }
float mui_from_efb_x(float x) { return x / s_ux; }
float mui_from_efb_y(float y) { return y / s_uy; }

static void ident(void)
{
    mtx34 id;
    m34_identity(&id);
    menu_gx_load_mtx(&id);
}

/* ==== words ==== */
static float spacing_of(int face) { return face == MENU_DISPLAY ? 1.04f : 1.0f; }

float mui_text_width_n(int face, const char *s, int bytes, float size)
{
    const menu_face *f = &menu_gx_atlas->face[face];
    const float sp = spacing_of(face), em = size * f->em_per_size;
    float w = 0;
    int prev = -1;
    for (const char *p = s, *end = s + bytes; p < end && *p;) {
        const int cp = (int)menu_utf8_next(&p);
        int idx = -1;
        const menu_glyph *g = cp == ' ' ? 0 : menu_font_glyph(f, cp, &idx);
        if (prev >= 0 && idx >= 0)
            w += menu_font_kern(f, prev, g->cp);
        w += (g ? g->advance : f->space) * sp;
        prev = idx >= 0 ? g->cp : -1;
    }
    return w * em;
}
float mui_text_width(int face, const char *s, float size) { return mui_text_width_n(face, s, (int)strlen(s), size); }

#define QMAX 128
float mui_text_n(float x, float y, int face, const char *s, int bytes, float size, uint32_t rgba)
{
    if (!s || bytes <= 0 || !*s)
        return 0;
    const menu_atlas *at = menu_gx_atlas;
    const menu_face *f = &at->face[face];
    const float sp = spacing_of(face), shear = face == MENU_DISPLAY ? MT.lean : 0;
    const float em = size * f->em_per_size;
    mtx34 m = {{{s_ux, 0, 0, x * s_ux}, {0, -s_uy, 0, y * s_uy}, {0, 0, 0, -0.5f}}};
    menu_gx_load_mtx(&m);
    const float mag = em * s_pxh / (face == MENU_DISPLAY ? 64.0f : 40.0f), k = 12.0f * mag;
    const int stages = k < 8 ? 1 : k < 32 ? 2 : 3;
    static menu_vtx q[4 * QMAX];
    int n = 0;
    const float W = (float)at->w, H = (float)at->h, base = -f->cap * em * 0.5f;
    float cx = 0;
    int prev = -1;
    for (const char *p = s, *end = s + bytes; p < end && *p;) {
        const int cp = (int)menu_utf8_next(&p);
        int idx = -1;
        const menu_glyph *g = cp == ' ' ? 0 : menu_font_glyph(f, cp, &idx);
        if (prev >= 0 && idx >= 0)
            cx += menu_font_kern(f, prev, g->cp) * em;
        if (g && g->aw) {
            const float a0 = cx + g->x0 * em, a1 = cx + g->x1 * em, b0 = base + g->y0 * em, b1 = base + g->y1 * em;
            const float u0 = (float)g->ax / W, u1 = (float)(g->ax + g->aw) / W, v0 = (float)g->ay / H, v1 = (float)(g->ay + g->ah) / H;
            const float px[4][2] = {{a0 + shear * b0, b0}, {a1 + shear * b0, b0}, {a1 + shear * b1, b1}, {a0 + shear * b1, b1}};
            const float st[4][2] = {{u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}};
            for (int i = 0; i < 4; i++) {
                menu_vtx *v = &q[4 * n + i];
                v->x = px[i][0], v->y = px[i][1], v->z = 0, v->rgba = rgba, v->s = st[i][0], v->t = st[i][1];
            }
            if (++n == QMAX)
                menu_gx_quads(q, n, stages), n = 0;
        }
        cx += (g ? g->advance : f->space) * sp * em;
        prev = idx >= 0 ? g->cp : -1;
    }
    if (n)
        menu_gx_quads(q, n, stages);
    ident();
    return cx;
}
float mui_text(float x, float y, int face, const char *s, float size, uint32_t rgba)
{
    return s ? mui_text_n(x, y, face, s, (int)strlen(s), size, rgba) : 0;
}
void mui_text_align(float x, float y, int face, const char *s, float size, int align, uint32_t rgba)
{
    const float w = align ? mui_text_width(face, s, size) : 0;
    mui_text(align == 1 ? x - w : align == 2 ? x - w / 2 : x, y, face, s, size, rgba);
}

int mui_text_hit(int face, const char *s, int bytes, float size, float x)
{
    int best = 0;
    float bestd = fabsf(x);
    for (const char *p = s, *end = s + bytes; p < end && *p;) {
        menu_utf8_next(&p);
        const int at = (int)(p - s);
        const float d = fabsf(mui_text_width_n(face, s, at, size) - x);
        if (d < bestd)
            bestd = d, best = at;
    }
    return best;
}

int mui_wrap(int face, const char *s, float size, float width, int *starts, int max)
{
    const menu_face *f = &menu_gx_atlas->face[face];
    const float sp = spacing_of(face), em = size * f->em_per_size;
    const int len = (int)strlen(s);
    int lines = 0, start = 0;
    while (start < len && lines < max) {
        starts[lines++] = start;
        float w = 0;
        int prev = -1, brk = -1, fit = start, all = 1;
        for (const char *p = s + start; *p;) {
            const char *q = p;
            const int cp = (int)menu_utf8_next(&q);
            int idx = -1;
            const menu_glyph *g = cp == ' ' ? 0 : menu_font_glyph(f, cp, &idx);
            const float add = ((prev >= 0 && idx >= 0 ? menu_font_kern(f, prev, g->cp) : 0) + (g ? g->advance : f->space) * sp) * em;
            if (w + add > width && cp != ' ' && p > s + start) {
                all = 0;
                break;
            }
            w += add, prev = idx >= 0 ? g->cp : -1;
            if (cp == ' ')
                brk = (int)(p - s);
            p = q, fit = (int)(p - s);
        }
        if (all)
            break;
        int next = brk > start ? brk + 1 : fit;
        while (s[next] == ' ')
            next++;
        start = next;
    }
    if (!lines && max > 0)
        starts[lines++] = 0;
    return lines;
}

/* ==== shapes ==== */
static void poly(const float (*p)[2], int n, uint32_t rgba)
{
    if (menu_gx_mask_pass || n < 3 || n > 64 || !(rgba & 0xFF))
        return;
    menu_gx_vert v[64 * 4 + 2];
    float e[64][2], cx = 0, cy = 0;
    for (int i = 0; i < n; i++)
        e[i][0] = p[i][0] * s_ux, e[i][1] = p[i][1] * s_uy, cx += e[i][0] / (float)n, cy += e[i][1] / (float)n;
    const uint32_t c0 = rgba & 0xFFFFFF00u;
    int m = 0;
    v[m++] = (menu_gx_vert){cx, cy, -0.5f, rgba, 0, 0};
    for (int i = 0; i <= n; i++)
        v[m++] = (menu_gx_vert){e[i % n][0], e[i % n][1], -0.5f, rgba, 0, 0};
    menu_gx_draw(MENU_GX_FAN, v, m, 0);
    m = 0;
    const float rim = 0.55f;   /* (a soft rim under an EFB pixel, as the Garage's shapes) */
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        const float ox = e[i][0] - cx, oy = e[i][1] - cy, l = sqrtf(ox * ox + oy * oy) + 1e-6f;
        const float qx = e[j][0] - cx, qy = e[j][1] - cy, k = sqrtf(qx * qx + qy * qy) + 1e-6f;
        v[m++] = (menu_gx_vert){e[i][0], e[i][1], -0.5f, rgba, 0, 0};
        v[m++] = (menu_gx_vert){e[i][0] + ox / l * rim, e[i][1] + oy / l * rim, -0.5f, c0, 0, 0};
        v[m++] = (menu_gx_vert){e[j][0] + qx / k * rim, e[j][1] + qy / k * rim, -0.5f, c0, 0, 0};
        v[m++] = (menu_gx_vert){e[j][0], e[j][1], -0.5f, rgba, 0, 0};
    }
    menu_gx_draw(MENU_GX_QUADS, v, m, 0);
}

void mui_rect(float x0, float y0, float x1, float y1, uint32_t rgba)
{
    if (menu_gx_mask_pass || x1 <= x0 || y1 <= y0)
        return;
    menu_gx_rect(x0 * s_ux, y0 * s_uy, x1 * s_ux, y1 * s_uy, rgba);
}
void mui_rrect(float x0, float y0, float x1, float y1, float r, uint32_t rgba)
{
    if (menu_gx_mask_pass || !(rgba & 0xFF))
        return;
    menu_gx_rrect(x0 * s_ux, y0 * s_uy, x1 * s_ux, y1 * s_uy, r * s_uy, rgba);
}
void mui_plate(float x0, float y0, float x1, float y1, uint32_t rgba)
{
    const float d = (y1 - y0) * MT.plate_lean;
    const float p[4][2] = {{x0 - d / 2, y1}, {x1 - d / 2, y1}, {x1 + d / 2, y0}, {x0 + d / 2, y0}};
    poly(p, 4, rgba);
}
void mui_line(float x0, float y0, float x1, float y1, float width, uint32_t rgba)
{
    if (menu_gx_mask_pass)
        return;
    menu_gx_line(x0 * s_ux, y0 * s_uy, x1 * s_ux, y1 * s_uy, width * s_uy, rgba);
}
void mui_outline(float x0, float y0, float x1, float y1, float width, uint32_t rgba)
{
    if (menu_gx_mask_pass)
        return;
    menu_gx_outline(x0 * s_ux, y0 * s_uy, x1 * s_ux, y1 * s_uy, width * s_uy, rgba);
}
void mui_clip_push(float x0, float y0, float x1, float y1) { menu_gx_clip_push(x0 * s_ux, y0 * s_uy, x1 * s_ux, y1 * s_uy); }
void mui_clip_pop(void) { menu_gx_clip_pop(); }
void mui_hit(int id, float x0, float y0, float x1, float y1) { menu_gx_hit_rect(id, x0 * s_ux, y0 * s_uy, x1 * s_ux, y1 * s_uy); }
void mui_tree_rect(float x0, float y0, float x1, float y1)
{
    if (MT_ON)
        mt_rect_(x0 * s_ux, y0 * s_uy, x1 * s_ux, y1 * s_uy);
}

/* ==== text fields ==== */
static int put_utf8(char *o, uint32_t cp)
{
    if (cp < 0x80)
        return o[0] = (char)cp, 1;
    if (cp < 0x800)
        return o[0] = (char)(0xC0 | cp >> 6), o[1] = (char)(0x80 | (cp & 0x3F)), 2;
    if (cp < 0x10000)
        return o[0] = (char)(0xE0 | cp >> 12), o[1] = (char)(0x80 | (cp >> 6 & 0x3F)), o[2] = (char)(0x80 | (cp & 0x3F)), 3;
    o[0] = (char)(0xF0 | cp >> 18), o[1] = (char)(0x80 | (cp >> 12 & 0x3F)), o[2] = (char)(0x80 | (cp >> 6 & 0x3F));
    o[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}
static int units_of(uint32_t cp) { return cp >= 0x10000 ? 2 : 1; }

static int units_n(const char *s, int bytes)
{
    int u = 0;
    for (const char *p = s, *end = s + bytes; p < end && *p;)
        u += units_of(menu_utf8_next(&p));
    return u;
}
int mui_field_units(const mui_field *f) { return f->kind == MUI_FIELD_CHAT ? f->len : units_n(f->text, f->len); }

/* C#'s char.IsControl (Cc) and the server's direction-turning characters (LauncherMessages.ChatText) */
static int is_control(uint32_t c) { return c < 0x20 || (c >= 0x7F && c < 0xA0); }
static int turns_direction(uint32_t c) { return (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069); }
static int name_allowed(uint32_t c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '.' || c == '-' || c == '&';
}

/* the character as the field takes it (0: refused) */
static uint32_t field_filter(const mui_field *f, uint32_t c)
{
    if (c == '\t' || c == '\n' || c == '\r')
        c = ' ';                                   /* (a paste's line breaks: one line) */
    if (is_control(c) || c == 0xFFFD || (c >= 0xD800 && c < 0xE000))
        return 0;
    switch (f->kind) {
    case MUI_FIELD_CHAT: return turns_direction(c) ? 0 : c;
    case MUI_FIELD_NAME:
        if (!name_allowed(c))
            return 0;
        return c >= 'a' && c <= 'z' ? c - 32 : c;   /* PlayerNames.Shown: capitals */
    default: return turns_direction(c) ? 0 : c;
    }
}

void mui_field_init(mui_field *f, int kind, int max_units, const char *placeholder)
{
    memset(f, 0, sizeof *f);
    f->kind = kind, f->max_units = max_units > 0 ? max_units : 256, f->placeholder = placeholder;
}
const char *mui_field_text(const mui_field *f) { return f->text; }

static void delete_range(mui_field *f, int a, int b)
{
    if (a > b) {
        const int t = a;
        a = b, b = t;
    }
    if (a == b)
        return;
    memmove(f->text + a, f->text + b, (size_t)(f->len - b + 1));
    f->len -= b - a;
    f->caret = f->anchor = a;
}

int mui_field_insert(mui_field *f, const char *utf8)
{
    if (f->caret != f->anchor)
        delete_range(f, f->anchor, f->caret);
    int taken = 0, refused = 0, units = mui_field_units(f);
    for (const char *p = utf8; p && *p;) {
        uint32_t c = field_filter(f, menu_utf8_next(&p));
        if (!c) {
            refused++;
            continue;
        }
        if (f->kind == MUI_FIELD_NAME && c == ' ' && (f->caret == 0 || f->text[f->caret - 1] == ' ' || f->text[f->caret] == ' ')) {
            refused++;                             /* (no leading or double spaces: the name as shown) */
            continue;
        }
        char b[4];
        const int n = put_utf8(b, c);
        /* (a chat line counts bytes, WoW's: a character that would pass the limit is refused whole, never split) */
        const int over = f->kind == MUI_FIELD_CHAT ? f->len + n > f->max_units : units + units_of(c) > f->max_units;
        if (over || f->len + n >= MUI_FIELD_BYTES) {
            refused++;
            break;
        }
        memmove(f->text + f->caret + n, f->text + f->caret, (size_t)(f->len - f->caret + 1));
        memcpy(f->text + f->caret, b, (size_t)n);
        f->len += n, f->caret += n, units += units_of(c), taken++;
    }
    f->anchor = f->caret;
    f->text[f->len] = 0;
    if (refused)
        f->refused_at = 1;                         /* (stamped with the time at the next draw) */
    f->edited_at = -1;
    return taken;
}

void mui_field_set(mui_field *f, const char *utf8)
{
    f->len = f->caret = f->anchor = 0, f->text[0] = 0, f->compose[0] = 0;
    mui_field_insert(f, utf8);
    f->refused_at = 0;
}

static int prev_char(const mui_field *f, int at)
{
    while (at > 0 && ((unsigned char)f->text[--at] & 0xC0) == 0x80)
        ;
    return at;
}
static int next_char(const mui_field *f, int at)
{
    if (at >= f->len)
        return f->len;
    const char *p = f->text + at;
    menu_utf8_next(&p);
    return (int)(p - f->text);
}
static int word_left(const mui_field *f, int at)
{
    while (at > 0 && f->text[prev_char(f, at)] == ' ')
        at = prev_char(f, at);
    while (at > 0 && f->text[prev_char(f, at)] != ' ')
        at = prev_char(f, at);
    return at;
}
static int word_right(const mui_field *f, int at)
{
    while (at < f->len && f->text[at] != ' ')
        at = next_char(f, at);
    while (at < f->len && f->text[at] == ' ')
        at = next_char(f, at);
    return at;
}

void mui_field_key(mui_field *f, int key, int mods)
{
    const int shift = mods & MUI_MOD_SHIFT, ctrl = mods & MUI_MOD_CTRL;
    const int sel = f->caret != f->anchor;
    int to = -1;
    switch (key) {
    case MUI_KEY_LEFT:
        to = !shift && sel ? (f->caret < f->anchor ? f->caret : f->anchor) : ctrl ? word_left(f, f->caret) : prev_char(f, f->caret);
        break;
    case MUI_KEY_RIGHT:
        to = !shift && sel ? (f->caret > f->anchor ? f->caret : f->anchor) : ctrl ? word_right(f, f->caret) : next_char(f, f->caret);
        break;
    case MUI_KEY_HOME: to = 0; break;
    case MUI_KEY_END: to = f->len; break;
    case MUI_KEY_BACKSPACE:
        if (sel)
            delete_range(f, f->anchor, f->caret);
        else if (f->caret > 0)
            delete_range(f, ctrl ? word_left(f, f->caret) : prev_char(f, f->caret), f->caret);
        else
            f->refused_at = 1;
        f->edited_at = -1;
        return;
    case MUI_KEY_DELETE:
        if (sel)
            delete_range(f, f->anchor, f->caret);
        else if (f->caret < f->len)
            delete_range(f, f->caret, ctrl ? word_right(f, f->caret) : next_char(f, f->caret));
        f->edited_at = -1;
        return;
    case MUI_KEY_ENTER: f->event = MUI_SENT; return;
    case MUI_KEY_ESCAPE: f->event = MUI_CANCEL; return;
    case MUI_KEY_TAB: f->event = shift ? MUI_TAB_BACK : MUI_TAB; return;   /* (the screen's: the next tab) */
    case MUI_KEY_PAGE_UP: f->event = MUI_PAGE_UP; return;                   /* (the screen's list) */
    case MUI_KEY_PAGE_DOWN:                                                 /* (a chat line's Shift: WoW's Chat Bottom) */
        f->event = shift && f->kind == MUI_FIELD_CHAT ? MUI_PAGE_BOTTOM : MUI_PAGE_DOWN;
        return;
    case MUI_KEY_A:
        if (ctrl)
            f->anchor = 0, f->caret = f->len;
        return;
    case MUI_KEY_C:
    case MUI_KEY_X:
        if (!ctrl || !sel || f->kind == MUI_FIELD_PASSWORD)
            return;
        if (mui_clipboard_set) {
            const int a = f->anchor < f->caret ? f->anchor : f->caret, b = f->anchor < f->caret ? f->caret : f->anchor;
            char tmp[MUI_FIELD_BYTES];
            memcpy(tmp, f->text + a, (size_t)(b - a));
            tmp[b - a] = 0;
            mui_clipboard_set(tmp);
        }
        if (key == MUI_KEY_X)
            delete_range(f, f->anchor, f->caret), f->edited_at = -1;
        return;
    case MUI_KEY_V:
        if (ctrl && mui_clipboard_get) {
            char *t = mui_clipboard_get();
            if (t)
                mui_field_insert(f, t), free(t);
        }
        return;
    default: return;
    }
    f->caret = to;
    if (!shift)
        f->anchor = to;
    f->edited_at = -1;
}

void mui_field_compose(mui_field *f, const char *utf8, int caret_bytes)
{
    snprintf(f->compose, sizeof f->compose, "%s", utf8 ? utf8 : "");
    const int n = (int)strlen(f->compose);
    f->compose_caret = caret_bytes < 0 || caret_bytes > n ? n : caret_bytes;
    if (n && f->caret != f->anchor)                /* (a composition replaces the selection when it lands) */
        delete_range(f, f->anchor, f->caret);
    f->edited_at = -1;
}

int mui_field_take(mui_field *f)
{
    const int e = f->event;
    f->event = MUI_NONE;
    return e;
}

void mui_field_trimmed(const mui_field *f, char *out)
{
    const char *a = f->text, *b = f->text + f->len;
    while (a < b && *a == ' ')
        a++;
    while (b > a && b[-1] == ' ')
        b--;
    memcpy(out, a, (size_t)(b - a));
    out[b - a] = 0;
}

/* the text as shown (a password's dots) and a byte offset of the text in it */
#define DOT "\xE2\x80\xA2"
static int shown_of(const mui_field *f, char *out, int cap)
{
    if (f->kind != MUI_FIELD_PASSWORD || f->reveal) {
        memcpy(out, f->text, (size_t)f->len + 1);
        return f->len;
    }
    int n = 0;
    for (const char *p = f->text; *p && n + 4 < cap;)
        menu_utf8_next(&p), memcpy(out + n, DOT, 3), n += 3;
    out[n] = 0;
    return n;
}
static int shown_at(const mui_field *f, int at)
{
    if (f->kind != MUI_FIELD_PASSWORD || f->reveal)
        return at;
    int k = 0;
    for (const char *p = f->text; *p && p < f->text + at;)
        menu_utf8_next(&p), k++;
    return 3 * k;
}
static int text_at(const mui_field *f, int shown)
{
    if (f->kind != MUI_FIELD_PASSWORD || f->reveal)
        return shown;
    const char *p = f->text;
    for (int k = 0; k < shown / 3 && *p; k++)
        menu_utf8_next(&p);
    return (int)(p - f->text);
}

void mui_field_draw(mui_field *f, float x0, float y0, float x1, float y1, float size, int focused, double now)
{
    if (f->edited_at < 0)
        f->edited_at = now;
    if (f->refused_at == 1)
        f->refused_at = now;
    f->box[0] = x0, f->box[1] = y0, f->box[2] = x1, f->box[3] = y1, f->size = size, f->row_h = 0;
    const float pad = size * 0.45f, ym = (y0 + y1) / 2, ix0 = x0 + pad, ix1 = x1 - pad;
    /* the box: black under the words, a thin line round it (the accent while it takes the keys; white a moment on a
     * refused key) */
    mui_rrect(x0, y0, x1, y1, 6, 0x000000C8u);
    const int flash = f->refused_at > 0 && now - f->refused_at < 0.25;
    mui_outline(x0, y0, x1, y1, focused ? 2.0f : 1.0f, flash ? TC(MENU_WHITE) : focused ? TC(MENU_ACCENT) : TC(MENU_OFF));
    /* the words, with an IME's composition at the caret */
    char shown[MUI_FIELD_BYTES * 3 + 260];
    int n = shown_of(f, shown, (int)sizeof shown - 260);
    int caret = shown_at(f, f->caret), anchor = shown_at(f, f->anchor);
    const int cl = (int)strlen(f->compose);
    if (cl) {
        memmove(shown + caret + cl, shown + caret, (size_t)(n - caret + 1));
        memcpy(shown + caret, f->compose, (size_t)cl);
        n += cl;
    }
    const float cx_text = mui_text_width_n(MENU_UI, shown, caret + (cl ? f->compose_caret : 0), size);
    /* the text moves so the caret stays in the box (a quarter of the box's width kept ahead of it) */
    const float room = ix1 - ix0, total = mui_text_width_n(MENU_UI, shown, n, size);
    if (cx_text - f->scroll > room - 2)
        f->scroll = cx_text - room + fminf(room * 0.25f, total - cx_text) + 2;
    if (cx_text - f->scroll < 0)
        f->scroll = fmaxf(0, cx_text - room * 0.25f);
    if (total - f->scroll < room - 2)
        f->scroll = fmaxf(0, total - room + 2);
    const float tx = ix0 - f->scroll;
    mui_clip_push(x0 + 1, y0 + 1, x1 - 1, y1 - 1);
    if (!n && f->placeholder && !focused)
        mui_text(ix0, ym, MENU_UI, f->placeholder, size, TC(MENU_FAINT));
    else if (!n && f->placeholder)
        mui_text(ix0, ym, MENU_UI, f->placeholder, size, TC(MENU_OFF));
    if (caret != anchor) {                        /* the selection behind its words */
        const int a = caret < anchor ? caret : anchor, b = caret < anchor ? anchor : caret;
        const float sx0 = mui_text_width_n(MENU_UI, shown, a, size), sx1 = mui_text_width_n(MENU_UI, shown, b, size);
        mui_rect(tx + sx0, ym - size * 0.5f, tx + sx1, ym + size * 0.5f, (TC(MENU_ACCENT) & 0xFFFFFF00u) | 0x70u);
    }
    if (n)
        mui_text_n(tx, ym, MENU_UI, shown, n, size, TC(MENU_WHITE));
    if (cl) {                                     /* the composition underlined */
        const float u0 = mui_text_width_n(MENU_UI, shown, caret, size), u1 = mui_text_width_n(MENU_UI, shown, caret + cl, size);
        mui_line(tx + u0, ym + size * 0.42f, tx + u1, ym + size * 0.42f, 2, TC(MENU_WHITE));
    }
    if (focused) {                                /* the caret: steady for half a second after an edit, then blinking */
        const double t = now - f->edited_at;
        if (t < 0.5 || fmod(t - 0.5, 1.06) < 0.53)
            mui_rect(tx + cx_text - 1, ym - size * 0.48f, tx + cx_text + 1.5f, ym + size * 0.48f, TC(MENU_WHITE));
    }
    mui_clip_pop();
    /* how much is left, as the limit nears (a chat line: from three quarters) */
    const int units = mui_field_units(f);
    if (focused && f->kind != MUI_FIELD_PASSWORD && units * 4 >= f->max_units * 3) {
        char c[24];
        snprintf(c, sizeof c, "%d/%d", units, f->max_units);
        mui_text_align(x1, y1 + size * 0.55f, MENU_UI, c, size * 0.6f, 1, units >= f->max_units ? TC(MENU_WHITE) : TC(MENU_FAINT));
    }
}

/* ==== a field's words wrapped (a chat line, chatscroll-1; the owner, 2026-12-05: "it should just word wrap"): the rows
 * at the box's width, the box grown upward to hold them, never moved sideways ==== */
#define FIELD_ROWS 32
/* the words as shown, an IME's composition at the caret; the caret's and the selection's places in them */
static int field_shown(const mui_field *f, char *shown, int cap, int *caret, int *anchor, int *cl)
{
    int n = shown_of(f, shown, cap - 260);
    *caret = shown_at(f, f->caret), *anchor = shown_at(f, f->anchor);
    *cl = (int)strlen(f->compose);
    if (*cl) {
        memmove(shown + *caret + *cl, shown + *caret, (size_t)(n - *caret + 1));
        memcpy(shown + *caret, f->compose, (size_t)*cl);
        n += *cl;
    }
    return n;
}
/* the rows' first bytes (mui_wrap: at spaces, a word longer than a row broken inside it) */
static int field_rows(const char *shown, float x0, float x1, float size, int most, int *starts)
{
    most = most < 1 ? 1 : most > FIELD_ROWS ? FIELD_ROWS : most;
    const float pad = size * 0.45f;
    const int n = mui_wrap(MENU_UI, shown, size, x1 - x0 - 2 * pad, starts, most);
    if (n < 1)
        starts[0] = 0;
    return n < 1 ? 1 : n;
}
float mui_field_wrapped_height(const mui_field *f, float x0, float x1, float size, float one_h, float row_h, int most)
{
    static char shown[MUI_FIELD_BYTES * 3 + 260];
    int caret, anchor, cl, st[FIELD_ROWS];
    field_shown(f, shown, (int)sizeof shown, &caret, &anchor, &cl);
    return one_h + (float)(field_rows(shown, x0, x1, size, most, st) - 1) * row_h;
}
void mui_field_draw_wrapped(mui_field *f, float x0, float x1, float y1, float size, float one_h, float row_h, int most,
                            int focused, double now)
{
    if (f->edited_at < 0)
        f->edited_at = now;
    if (f->refused_at == 1)
        f->refused_at = now;
    static char shown[MUI_FIELD_BYTES * 3 + 260];
    int caret, anchor, cl, st[FIELD_ROWS];
    const int n = field_shown(f, shown, (int)sizeof shown, &caret, &anchor, &cl);
    const int rows = field_rows(shown, x0, x1, size, most, st);
    const float y0 = y1 - one_h - (float)(rows - 1) * row_h, pad = size * 0.45f, ix0 = x0 + pad;
    f->box[0] = x0, f->box[1] = y0, f->box[2] = x1, f->box[3] = y1, f->size = size, f->row_h = row_h, f->scroll = 0;
    mui_rrect(x0, y0, x1, y1, 6, 0x000000C8u);
    const int flash = f->refused_at > 0 && now - f->refused_at < 0.25;
    mui_outline(x0, y0, x1, y1, focused ? 2.0f : 1.0f, flash ? TC(MENU_WHITE) : focused ? TC(MENU_ACCENT) : TC(MENU_OFF));
    mui_clip_push(x0 + 1, y0 + 1, x1 - 1, y1 - 1);
    if (!n && f->placeholder)
        mui_text(ix0, y0 + one_h / 2, MENU_UI, f->placeholder, size, focused ? TC(MENU_OFF) : TC(MENU_FAINT));
    const int sa = caret < anchor ? caret : anchor, sb = caret < anchor ? anchor : caret;
    const int at = caret + (cl ? f->compose_caret : 0);
    int caret_row = 0;
    for (int k = 0; k < rows; k++) {
        const int s = st[k], e = k + 1 < rows ? st[k + 1] : n;
        const float ym = y0 + one_h / 2 + (float)k * row_h;
        if (sa != sb && sa < e && sb > s) {           /* the selection behind its words, this row's part */
            const int a = sa > s ? sa : s, b = sb < e ? sb : e;
            mui_rect(ix0 + mui_text_width_n(MENU_UI, shown + s, a - s, size), ym - size * 0.5f,
                     ix0 + mui_text_width_n(MENU_UI, shown + s, b - s, size), ym + size * 0.5f,
                     (TC(MENU_ACCENT) & 0xFFFFFF00u) | 0x70u);
        }
        if (e > s)
            mui_text_n(ix0, ym, MENU_UI, shown + s, e - s, size, TC(MENU_WHITE));
        if (cl && caret < e && caret + cl > s) {      /* the composition underlined, this row's part */
            const int a = caret > s ? caret : s, b = caret + cl < e ? caret + cl : e;
            mui_line(ix0 + mui_text_width_n(MENU_UI, shown + s, a - s, size), ym + size * 0.42f,
                     ix0 + mui_text_width_n(MENU_UI, shown + s, b - s, size), ym + size * 0.42f, 2, TC(MENU_WHITE));
        }
        if (s <= at)
            caret_row = k;
    }
    if (focused) {                                    /* the caret: steady for half a second after an edit, then blinking */
        const double t = now - f->edited_at;
        const float ym = y0 + one_h / 2 + (float)caret_row * row_h;
        const float cx = ix0 + mui_text_width_n(MENU_UI, shown + st[caret_row], at - st[caret_row], size);
        if (t < 0.5 || fmod(t - 0.5, 1.06) < 0.53)
            mui_rect(cx - 1, ym - size * 0.48f, cx + 1.5f, ym + size * 0.48f, TC(MENU_WHITE));
    }
    mui_clip_pop();
    const int used = mui_field_units(f);
    if (focused && used * 4 >= f->max_units * 3) {
        char c[24];
        snprintf(c, sizeof c, "%d/%d", used, f->max_units);
        mui_text_align(x1, y1 + size * 0.55f, MENU_UI, c, size * 0.6f, 1, used >= f->max_units ? TC(MENU_WHITE) : TC(MENU_FAINT));
    }
}
/* the byte of the wrapped words under a point (the rows as last drawn) */
static int wrapped_hit(const mui_field *f, float x, float y)
{
    static char shown[MUI_FIELD_BYTES * 3 + 4];
    const int n = shown_of(f, shown, (int)sizeof shown);
    int st[FIELD_ROWS];
    const int rows = field_rows(shown, f->box[0], f->box[2], f->size, FIELD_ROWS, st);
    const float one_h = f->box[3] - f->box[1] - (float)(rows - 1) * f->row_h;
    int k = (int)floorf((y - (f->box[1] + one_h / 2 - f->row_h / 2)) / f->row_h);
    k = k < 0 ? 0 : k >= rows ? rows - 1 : k;
    const int s = st[k], e = k + 1 < rows ? st[k + 1] : n;
    return text_at(f, s + mui_text_hit(MENU_UI, shown + s, e - s, f->size, x - (f->box[0] + f->size * 0.45f)));
}

int mui_field_pointer(mui_field *f, float x, float y, int pressed, int held, double now)
{
    const int over = x >= f->box[0] && x < f->box[2] && y >= f->box[1] && y < f->box[3];
    if (!held)
        f->dragging = 0;
    if (((pressed && over) || (held && f->dragging)) && f->row_h > 0) {
        const int at = wrapped_hit(f, x, y);
        f->caret = at;
        if (pressed)
            f->anchor = at, f->dragging = 1, mui_focus(f);
        f->edited_at = now;
    } else if ((pressed && over) || (held && f->dragging)) {
        char shown[MUI_FIELD_BYTES * 3 + 4];
        const int n = shown_of(f, shown, (int)sizeof shown);
        const float ix0 = f->box[0] + f->size * 0.45f - f->scroll;
        const int at = text_at(f, mui_text_hit(MENU_UI, shown, n, f->size, x - ix0));
        f->caret = at;
        if (pressed)
            f->anchor = at, f->dragging = 1, mui_focus(f);
        f->edited_at = now;
    }
    return over;
}

/* ==== a page's own plane (3D), clipped on the CPU ==== */
static mui_plane s_plane = {{0, 0, 0, 0}, 0, 0};
void mui_plane_set(const mui_plane *p) { s_plane = *p; }
float mui_plane_screen_px(void) { return s_plane.px_per_unit; }

/* one vertex's attributes for the clipper */
typedef struct {
    float x, y, z, s, t, c[4];
} cv;
static cv lerp_cv(const cv *a, const cv *b, float t)
{
    cv o;
    o.x = a->x + (b->x - a->x) * t, o.y = a->y + (b->y - a->y) * t, o.z = a->z + (b->z - a->z) * t;
    o.s = a->s + (b->s - a->s) * t, o.t = a->t + (b->t - a->t) * t;
    for (int i = 0; i < 4; i++)
        o.c[i] = a->c[i] + (b->c[i] - a->c[i]) * t;
    return o;
}
/* Sutherland-Hodgman against one edge: keep where sign * (axis value - at) >= 0 */
static int clip_edge(const cv *in, int n, cv *out, int axis, float at, float sign)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        const cv *a = &in[i], *b = &in[(i + 1) % n];
        const float da = sign * ((axis ? a->y : a->x) - at), db = sign * ((axis ? b->y : b->x) - at);
        if (da >= 0)
            out[m++] = *a;
        if ((da >= 0) != (db >= 0))
            out[m++] = lerp_cv(a, b, da / (da - db));
    }
    return m;
}
static uint32_t pack(const float c[4])
{
    uint32_t o = 0;
    for (int i = 0; i < 4; i++) {
        const float v = c[i] < 0 ? 0 : c[i] > 255 ? 255 : c[i];
        o |= (uint32_t)(v + 0.5f) << (24 - 8 * i);
    }
    return o;
}
/* a quad of the plane clipped to the plane's rectangle and faded near its top and bottom: its pieces as polygons
 * (out: up to 8 vertices); returns the count (0: all outside) */
static int plane_clip(const cv q[4], cv out[8])
{
    const float *c = s_plane.clip;
    if (c[2] <= c[0]) {
        memcpy(out, q, 4 * sizeof *q);
        return 4;
    }
    cv a[8], b[8];
    int n = clip_edge(q, 4, a, 0, c[0], 1);
    n = clip_edge(a, n, b, 0, c[2], -1);
    n = clip_edge(b, n, a, 1, c[1], 1);
    n = clip_edge(a, n, out, 1, c[3], -1);
    if (s_plane.fade > 0)
        for (int i = 0; i < n; i++) {
            const float d = fminf(out[i].y - c[1], c[3] - out[i].y) / s_plane.fade;
            out[i].c[3] *= d < 0 ? 0 : d > 1 ? 1 : d;
        }
    return n;
}
static cv to_cv(float x, float y, float z, uint32_t rgba, float s, float t)
{
    cv o = {x, y, z, s, t, {(float)(rgba >> 24), (float)(rgba >> 16 & 0xFF), (float)(rgba >> 8 & 0xFF), (float)(rgba & 0xFF)}};
    return o;
}

float mui_plane_text(float x, float y, int face, const char *s, float size, uint32_t rgba)
{
    if (!s || !*s)
        return 0;
    const menu_atlas *at = menu_gx_atlas;
    const menu_face *f = &at->face[face];
    const float sp = spacing_of(face), shear = face == MENU_DISPLAY ? MT.lean : 0;
    const float em = size * f->em_per_size;
    const float ppu = s_plane.px_per_unit > 0 ? s_plane.px_per_unit : 1.0f;
    const float mag = em * ppu / (face == MENU_DISPLAY ? 64.0f : 40.0f), k = 12.0f * mag;
    const int stages = k < 8 ? 1 : k < 32 ? 2 : 3;
    static menu_vtx q[4 * QMAX];
    int n = 0;
    const float W = (float)at->w, H = (float)at->h, base = y - f->cap * em * 0.5f;
    float cx = x;
    int prev = -1;
    const float *c = s_plane.clip;
    const int clipped = c[2] > c[0];
    for (const char *p = s; *p;) {
        const int cp = (int)menu_utf8_next(&p);
        int idx = -1;
        const menu_glyph *g = cp == ' ' ? 0 : menu_font_glyph(f, cp, &idx);
        if (prev >= 0 && idx >= 0)
            cx += menu_font_kern(f, prev, g->cp) * em;
        if (g && g->aw) {
            const float a0 = cx + g->x0 * em, a1 = cx + g->x1 * em, b0 = base + g->y0 * em, b1 = base + g->y1 * em;
            const float u0 = (float)g->ax / W, u1 = (float)(g->ax + g->aw) / W, v0 = (float)g->ay / H, v1 = (float)(g->ay + g->ah) / H;
            const cv quad[4] = {to_cv(a0 + shear * (b0 - y), b0, 0, rgba, u0, v1), to_cv(a1 + shear * (b0 - y), b0, 0, rgba, u1, v1),
                                to_cv(a1 + shear * (b1 - y), b1, 0, rgba, u1, v0), to_cv(a0 + shear * (b1 - y), b1, 0, rgba, u0, v0)};
            cv poly[8];
            const int m = clipped ? plane_clip(quad, poly) : (memcpy(poly, quad, sizeof quad), 4);
            /* the piece as quads (a fan: each triangle a quad with its last corner twice) */
            for (int i = 1; i + 1 < m; i++) {
                const cv *t3[4] = {&poly[0], &poly[i], &poly[i + 1], &poly[i + 1]};
                if (m == 4 && i == 1)
                    t3[3] = &poly[3];
                for (int j = 0; j < 4; j++) {
                    menu_vtx *v = &q[4 * n + j];
                    v->x = t3[j]->x, v->y = t3[j]->y, v->z = t3[j]->z, v->rgba = pack(t3[j]->c), v->s = t3[j]->s, v->t = t3[j]->t;
                }
                if (++n == QMAX)
                    menu_gx_quads(q, n, stages), n = 0;
                if (m == 4)
                    break;
            }
        }
        cx += (g ? g->advance : f->space) * sp * em;
        prev = idx >= 0 ? g->cp : -1;
    }
    if (n)
        menu_gx_quads(q, n, stages);
    return cx - x;
}

void mui_plane_quad(const menu_gx_vert v[4], menu_gx_image im)
{
    if (menu_gx_mask_pass)
        return;
    const cv quad[4] = {to_cv(v[0].x, v[0].y, v[0].z, v[0].rgba, v[0].s, v[0].t), to_cv(v[1].x, v[1].y, v[1].z, v[1].rgba, v[1].s, v[1].t),
                        to_cv(v[2].x, v[2].y, v[2].z, v[2].rgba, v[2].s, v[2].t), to_cv(v[3].x, v[3].y, v[3].z, v[3].rgba, v[3].s, v[3].t)};
    cv poly[8];
    const int m = plane_clip(quad, poly);
    if (m < 3)
        return;
    menu_gx_vert o[8];
    for (int i = 0; i < m; i++)
        o[i] = (menu_gx_vert){poly[i].x, poly[i].y, poly[i].z, pack(poly[i].c), poly[i].s, poly[i].t};
    menu_gx_draw(MENU_GX_FAN, o, m, im);
}
void mui_plane_rect(float x0, float y0, float x1, float y1, uint32_t rgba)
{
    const menu_gx_vert v[4] = {{x0, y0, 0, rgba, 0, 0}, {x1, y0, 0, rgba, 1, 0}, {x1, y1, 0, rgba, 1, 1}, {x0, y1, 0, rgba, 0, 1}};
    mui_plane_quad(v, 0);
}

/* ==== hold to act ==== */
int mui_hold_update(mui_hold *h, int held, double dt, float fill_s, float drain_s)
{
    if (!held) {
        h->done = 0;
        h->amount -= (float)dt / (drain_s > 0 ? drain_s : 0.12f);
        if (h->amount < 0)
            h->amount = 0;
        return 0;
    }
    if (h->done)
        return 0;                                  /* (once a hold: let go to act again) */
    h->amount += (float)dt / (fill_s > 0 ? fill_s : 0.6f);
    if (h->amount < 1)
        return 0;
    h->amount = 1, h->done = 1;
    return 1;
}

/* ==== a held direction repeats ==== */
uint32_t mui_repeat_update(mui_repeat *r, uint32_t held, uint32_t pressed, double now)
{
    static const uint32_t dir[4] = {MENU_BTN_UP, MENU_BTN_DOWN, MENU_BTN_LEFT, MENU_BTN_RIGHT};
    uint32_t steps = 0;
    for (int i = 0; i < 4; i++) {
        const uint32_t b = dir[i];
        if (!(held & b)) {
            r->armed &= ~b;                        /* let go: a new press starts again */
            continue;
        }
        if (pressed & b) {
            r->armed |= b, r->since[i] = now, r->next[i] = now + MUI_REPEAT_DELAY;
            continue;
        }
        if (!(r->armed & b) || now + 1e-6 < r->next[i])
            continue;
        const double gap = 1.0 / (now - r->since[i] + 1e-6 >= MUI_REPEAT_FAST_AT ? MUI_REPEAT_FAST : MUI_REPEAT_RATE);
        r->next[i] += gap;
        if (r->next[i] <= now)                     /* (a long update: one step, no burst after it) */
            r->next[i] = now + gap;
        steps |= b;
    }
    return steps;
}

/* ==== the keyboard's field and the program's entry points (menu_ui.h, the bottom) ==== */
static mui_field *s_focus;
void mui_focus(mui_field *f)
{
    if (s_focus && s_focus != f)
        s_focus->compose[0] = 0;
    s_focus = f;
}
mui_field *mui_focused(void) { return s_focus; }

int menu_text_active(void) { return s_focus != NULL && (menu_active() || ms_race_typing()); }   /* (the race's chat too) */
void menu_text_input(const char *utf8)
{
    if (s_focus)
        mui_field_insert(s_focus, utf8);
}
void menu_text_key(int key, int mods)
{
    if (s_focus)
        mui_field_key(s_focus, key, mods);
}
void menu_text_compose(const char *utf8, int caret_bytes)
{
    if (s_focus)
        mui_field_compose(s_focus, utf8, caret_bytes);
}
int menu_text_caret(float rect[4])
{
    if (!s_focus || s_focus->box[2] <= s_focus->box[0])
        return 0;
    const mui_field *f = s_focus;
    char shown[MUI_FIELD_BYTES * 3 + 4];
    shown_of(f, shown, (int)sizeof shown);
    const float x = f->box[0] + f->size * 0.45f - f->scroll + mui_text_width_n(MENU_UI, shown, shown_at(f, f->caret), f->size);
    rect[0] = mui_efb_x(x), rect[1] = mui_efb_y(f->box[1]), rect[2] = mui_efb_x(x + 2), rect[3] = mui_efb_y(f->box[3]);
    return 1;
}

/* ==== the on-screen keyboard (the lobby design's A4: quick lines, four rows of ten, shift / space / del) ==== */
enum { K_CHAR, K_QUICK, K_SHIFT, K_DEL, K_SPACE, K_SYM, K_ACC, K_ABC };
typedef struct {
    int kind;
    const char *t;                     /* the character typed (lower case), the quick line, or the key's word */
    float x, w;                        /* units from the row's left (a row of ten keys is 10) */
} okey;
#define KROWS 6                        /* the quick lines, four of keys, the bottom */
#define KCOLS 10
typedef struct {
    int n;
    okey k[KCOLS];
} krow;
static const char *const s_keys[3][4][KCOLS] = {
    {   /* letters */
        {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"},
        {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p"},
        {"a", "s", "d", "f", "g", "h", "j", "k", "l", "'"},
        {"z", "x", "c", "v", "b", "n", "m", ",", ".", "?"},
    },
    {   /* symbols */
        {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"},
        {"!", "@", "#", "$", "%", "&", "*", "(", ")", "-"},
        {"_", "+", "=", "/", "\\", ":", ";", "\"", "~", "\xE2\x82\xAC"},
        {"[", "]", "<", ">", "^", "|", "\xC2\xB0", "\xE2\x80\xA6", "\xC2\xA3", "\xC2\xBF"},
    },
    {   /* accents: Latin-1's and Latin Extended-A's most used */
        {"\xC3\xA0", "\xC3\xA1", "\xC3\xA2", "\xC3\xA4", "\xC3\xA3", "\xC3\xA5", "\xC3\xA6", "\xC3\xA7", "\xC3\xA8", "\xC3\xA9"},
        {"\xC3\xAA", "\xC3\xAB", "\xC3\xAC", "\xC3\xAD", "\xC3\xAE", "\xC3\xAF", "\xC3\xB1", "\xC3\xB2", "\xC3\xB3", "\xC3\xB4"},
        {"\xC3\xB6", "\xC3\xB5", "\xC3\xB8", "\xC5\x93", "\xC3\xB9", "\xC3\xBA", "\xC3\xBB", "\xC3\xBC", "\xC3\xBD", "\xC3\x9F"},
        {"\xC4\x85", "\xC4\x87", "\xC4\x99", "\xC5\x82", "\xC5\x84", "\xC5\x9B", "\xC5\xBA", "\xC5\xBC", "\xC5\xA1", "\xC4\x8D"},
    },
};
static const char *const s_quick_chat[] = {"gg", "gl", "nice", "one more", NULL};

/* the capital of a key's letter (Latin-1: -0x20; y diaeresis: U+0178; Latin Extended-A: the codepoint before) */
static uint32_t upper_of(uint32_t c)
{
    if (c >= 'a' && c <= 'z')
        return c - 32;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7)
        return c - 0x20;
    if (c == 0xFF)
        return 0x178;
    if (c >= 0x100 && c < 0x180 && c != 0x131 && c != 0x138 && c != 0x149 && c != 0x17F) {
        const int odd_pairs = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
        if (odd_pairs ? !(c & 1) : (c & 1))
            return c - 1;
    }
    return c;
}
static void key_text(const okey *k, int caps, char *out, int cap)
{
    const char *p = k->t;
    const uint32_t c = menu_utf8_next(&p);
    if (k->kind != K_CHAR || *p || !caps) {
        snprintf(out, (size_t)cap, "%s", k->t);
        return;
    }
    out[put_utf8(out, upper_of(c))] = 0;
}

static int osk_name(const mui_field *f) { return f && f->kind == MUI_FIELD_NAME; }
static const char *const *quick_of(const mui_osk *k, const mui_field *f)
{
    if (osk_name(f) || f->kind == MUI_FIELD_PASSWORD)
        return NULL;
    return k->quick ? k->quick : f->kind == MUI_FIELD_CHAT ? s_quick_chat : NULL;
}
/* a key the field cannot take: dim and passed over (a name: other pages, marks other than . - &) */
static int key_off(const okey *k, const mui_field *f)
{
    if (!osk_name(f))
        return 0;
    if (k->kind == K_SYM || k->kind == K_ACC)
        return 1;
    if (k->kind != K_CHAR)
        return 0;
    const char *p = k->t;
    return !name_allowed(menu_utf8_next(&p));
}

/* the rows now (row 0 the quick lines, empty without them) */
static void osk_rows(const mui_osk *k, const mui_field *f, krow r[KROWS])
{
    memset(r, 0, sizeof(krow) * KROWS);
    const char *const *q = quick_of(k, f);
    float x = 0;
    for (int i = 0; q && q[i] && r[0].n < KCOLS; i++) {
        const float w = fmaxf(1.0f, floorf(mui_text_width(MENU_UI, q[i], 1.0f) * 2.2f + 0.9f) * 0.5f);
        if (x + w > 10.01f)
            break;
        r[0].k[r[0].n++] = (okey){K_QUICK, q[i], x, w};
        x += w;
    }
    for (int i = 0; i < 4; i++) {
        r[1 + i].n = KCOLS;
        for (int c = 0; c < KCOLS; c++)
            r[1 + i].k[c] = (okey){K_CHAR, s_keys[k->page][i][c], (float)c, 1};
    }
    krow *b = &r[5];
    b->k[b->n++] = (okey){K_SHIFT, "shift", 0, 1.5f};
    b->k[b->n++] = k->page == 1 ? (okey){K_ABC, "abc", 1.5f, 1.5f} : (okey){K_SYM, "&123", 1.5f, 1.5f};
    b->k[b->n++] = (okey){K_SPACE, "space", 3, 4};
    b->k[b->n++] = k->page == 2 ? (okey){K_ABC, "abc", 7, 1.5f} : (okey){K_ACC, "\xC3\xA0\xC3\xA9", 7, 1.5f};
    b->k[b->n++] = (okey){K_DEL, "del", 8.5f, 1.5f};
}
static int first_row(const krow r[KROWS]) { return r[0].n ? 0 : 1; }

void mui_osk_open(mui_osk *k, double now)
{
    if (!k->open)   /* (each opening on the letters, shift off, at the key it was on) */
        k->open = 1, k->opened_at = now, k->page = 0, k->shift = 0;
}
void mui_osk_close(mui_osk *k) { k->open = 0; }
void mui_osk_set_quick(mui_osk *k, const char *const *lines) { k->quick = lines; }

static void shift_press(mui_osk *k, double now)
{
    k->shift = k->shift ? (k->shift == 1 && now - k->shift_at < 0.4 ? 2 : 0) : 1;   /* twice quickly: locked */
    k->shift_at = now;
}

static void osk_press(mui_osk *k, mui_field *f, const krow r[KROWS], int row, int col, double now)
{
    const okey *key = &r[row].k[col];
    k->pressed_key = row * 16 + col, k->pressed_at = now;
    if (key_off(key, f)) {
        f->refused_at = 1;
        return;
    }
    switch (key->kind) {
    case K_CHAR: {
        char t[16];
        key_text(key, k->shift || osk_name(f), t, sizeof t);
        mui_field_insert(f, t);
        if (k->shift == 1)
            k->shift = 0;
        break;
    }
    case K_QUICK:   /* said at once when nothing is typed; otherwise added at the caret */
        if (f->len == 0)
            mui_field_set(f, key->t), f->event = MUI_SENT;
        else
            mui_field_insert(f, key->t);
        break;
    case K_SHIFT: shift_press(k, now); break;
    case K_DEL: mui_field_key(f, MUI_KEY_BACKSPACE, 0); break;
    case K_SPACE: mui_field_insert(f, " "); break;
    case K_SYM: k->page = 1; break;
    case K_ACC: k->page = 2; break;
    case K_ABC: k->page = 0; break;
    }
}

/* a move to the next key in a direction (rows by the nearest middle; a key the field cannot take passed over) */
static void osk_move(mui_osk *k, const mui_field *f, const krow r[KROWS], int dx, int dy)
{
    if (dy) {
        const float mid = r[k->row].k[k->col].x + r[k->row].k[k->col].w / 2;
        do
            k->row = (k->row + dy + KROWS) % KROWS;
        while (!r[k->row].n);
        int best = 0;
        float bd = 1e9f;
        for (int c = 0; c < r[k->row].n; c++) {
            const float d = fabsf(r[k->row].k[c].x + r[k->row].k[c].w / 2 - mid);
            if (d < bd)
                bd = d, best = c;
        }
        k->col = best;
    }
    const int n = r[k->row].n, step = dx < 0 ? -1 : 1;
    if (dx)
        k->col = (k->col + step + n) % n;
    for (int i = 0; i < n && key_off(&r[k->row].k[k->col], f); i++)
        k->col = (k->col + step + n) % n;
}
static void osk_clamp(mui_osk *k, const krow r[KROWS])
{
    if (k->row < 0 || k->row >= KROWS || !r[k->row].n)
        k->row = 2, k->col = 0;   /* (q: the letters' first row) */
    if (k->col >= r[k->row].n)
        k->col = r[k->row].n - 1;
}

int mui_osk_input(mui_osk *k, mui_field *f, uint32_t held, uint32_t pressed, double now)
{
    if (!k->open || !f)
        return 0;
    krow r[KROWS];
    osk_rows(k, f, r);
    osk_clamp(k, r);
    /* the direction: a press moves at once, a hold repeats (mui_repeat_update, the menu's one repeat) */
    const uint32_t dirs = ((pressed & held) | mui_repeat_update(&k->rep, held, pressed, now))
                          & (MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_LEFT | MENU_BTN_RIGHT);
    if (dirs) {
        if (dirs & MENU_BTN_UP)
            osk_move(k, f, r, 0, -1);
        else if (dirs & MENU_BTN_DOWN)
            osk_move(k, f, r, 0, 1);
        else if (dirs & MENU_BTN_LEFT)
            osk_move(k, f, r, -1, 0);
        else if (dirs & MENU_BTN_RIGHT)
            osk_move(k, f, r, 1, 0);
    }
    if (pressed & MENU_BTN_START)
        f->event = MUI_SENT;
    else if (pressed & MENU_BTN_OK)
        osk_press(k, f, r, k->row, k->col, now);
    if (pressed & MENU_BTN_X)
        mui_field_key(f, MUI_KEY_BACKSPACE, 0);
    if (pressed & MENU_BTN_Y)
        mui_field_insert(f, " ");
    if (pressed & MENU_BTN_BACK)
        mui_osk_close(k);
    if (pressed & MENU_BTN_L)
        mui_field_key(f, MUI_KEY_LEFT, 0);
    if (pressed & MENU_BTN_R)
        mui_field_key(f, MUI_KEY_RIGHT, 0);
    if ((pressed & MENU_BTN_Z) && !osk_name(f))
        k->page = (k->page + 1) % 3;
    return 1;
}

/* a button's glyph (menu_glyph.h) and its word (the hints) */
static float hint(float x, float y, float h, unsigned btn, const char *word)
{
    const float cap = menu_label_cap(MENU_UI, h * 0.7f);   /* (menu_glyph.h's rule, by the word's size) */
    x += menu_button_glyph(btn, x, y, cap, 1) + menu_button_glyph_gap(cap);
    x += mui_text(x, y, MENU_UI, word, h * 0.7f, TC(MENU_DIM));
    return x + h * 0.9f;
}

/* the geometry: a key's unit, height and gap from the width */
#define K_U(w) ((w) / 10.0f)
#define K_H(u) ((u) * 0.86f)
#define K_GAP(u) ((u) * 0.1f)

float mui_osk_height(mui_osk *k, const mui_field *f, float w)
{
    krow r[KROWS];
    osk_rows(k, f, r);
    const float u = K_U(w), kh = K_H(u), gap = K_GAP(u);
    return (float)(KROWS - first_row(r)) * (kh + gap) + (k->no_hints ? 0 : kh * 0.9f);
}

float mui_osk_draw(mui_osk *k, const mui_field *f, float x, float y, float w, double now)
{
    if (!k->open)
        return 0;
    krow r[KROWS];
    osk_rows(k, f, r);
    osk_clamp(k, r);
    const float u = K_U(w), kh = K_H(u), gap = K_GAP(u);
    const int r0 = first_row(r), rows = KROWS - r0;
    const float hints = k->no_hints ? 0 : kh * 0.9f;
    const float h = (float)rows * (kh + gap) + hints;
    k->box[0] = x, k->box[1] = y, k->box[2] = x + w, k->box[3] = y + h;
    /* it opens rising a little (D's ease out, 0.18 s) */
    const float t = fminf(1.0f, (float)(now - k->opened_at) / 0.18f), e = 1 - (1 - t) * (1 - t) * (1 - t);
    const float yo = (1 - e) * u * 0.6f;
    const int caps = k->shift || osk_name(f);
    mt_push("keyboard", MT_PANEL, NULL, 0, MT_OPEN);   /* (the driver's tree: its keys by their place, row and column) */
    mui_tree_rect(x, y, x + w, y + h);
    for (int ri = r0; ri < KROWS; ri++)
        for (int c = 0; c < r[ri].n; c++) {
            const okey *key = &r[ri].k[c];
            const float kx0 = x + key->x * u + gap / 2, kx1 = x + (key->x + key->w) * u - gap / 2;
            const float ky0 = y + yo + (float)(ri - r0) * (kh + gap), ky1 = ky0 + kh;
            const int focus = ri == k->row && c == k->col, off = key_off(key, f);
            const int lit = k->pressed_key == ri * 16 + c && now - k->pressed_at < 0.12;
            const int on = key->kind == K_SHIFT && k->shift;
            /* the chosen key: the frame's one green; the others rounded dark tiles */
            mui_rrect(kx0, ky0, kx1, ky1, 6, focus ? (lit ? TC(MENU_WHITE) : TC(MENU_ACCENT)) : key->kind == K_QUICK ? 0x262A26E6u : 0x1A1D1AE6u);
            const uint32_t ink = focus ? TC(MENU_BLACK) : off ? TC(MENU_OFF) : on ? TC(MENU_ACCENT) : key->kind == K_CHAR ? TC(MENU_WHITE) : TC(MENU_DIM);
            char tx[32];
            key_text(key, caps, tx, sizeof tx);
            const float size = key->kind == K_CHAR ? kh * 0.62f : kh * 0.5f;
            mui_text_align((kx0 + kx1) / 2, (ky0 + ky1) / 2, MENU_UI, tx, size, 2, ink);
            mt_node(mt_k("k%d_%d", ri, c), MT_BUTTON, tx, 0, MT_IF(focus, MT_FOCUSED) | MT_IF(off, MT_DISABLED) | MT_IF(on, MT_CHECKED), NULL);
            mui_tree_rect(kx0, ky0 + yo * 0, kx1, ky1);
            if (key->kind == K_SHIFT && k->shift == 2)   /* caps lock: a bar under the word */
                mui_rect(kx0 + u * 0.3f, ky1 - kh * 0.16f, kx1 - u * 0.3f, ky1 - kh * 0.1f, focus ? TC(MENU_BLACK) : TC(MENU_ACCENT));
        }
    if (hints > 0) {   /* the pad's buttons for it (the lobby design: X Delete, Y Space, START Send (Done outside chat), B Close) */
        float hx = x, hy = y + yo + h - hints * 0.45f;
        const float hh = kh * 0.5f;
        hx = hint(hx, hy, hh, MENU_BTN_X, "Delete");
        hx = hint(hx, hy, hh, MENU_BTN_Y, "Space");
        hx = hint(hx, hy, hh, MENU_BTN_START, f && f->kind == MUI_FIELD_CHAT ? "Send" : "Done");
        hint(hx, hy, hh, MENU_BTN_BACK, "Close");
    }
    mt_pop();
    return h;
}

int mui_osk_pointer(mui_osk *k, mui_field *f, float x, float y, int pressed, double now)
{
    if (!k->open)
        return 0;
    const int over = x >= k->box[0] && x < k->box[2] && y >= k->box[1] && y < k->box[3];
    if (!over || !pressed)
        return over;
    krow r[KROWS];
    osk_rows(k, f, r);
    const float u = K_U(k->box[2] - k->box[0]), kh = K_H(u), gap = K_GAP(u);
    const int r0 = first_row(r), ri = r0 + (int)floorf((y - k->box[1]) / (kh + gap));
    if (ri < r0 || ri >= KROWS)
        return over;
    const float kxu = (x - k->box[0]) / u;
    for (int c = 0; c < r[ri].n; c++)
        if (kxu >= r[ri].k[c].x && kxu < r[ri].k[c].x + r[ri].k[c].w) {
            k->row = ri, k->col = c;
            osk_press(k, f, r, ri, c, now);
            break;
        }
    return over;
}
