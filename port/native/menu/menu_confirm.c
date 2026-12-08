/* menu_confirm.c: a yes/no question over the menu (menu_confirm.h; README.md "A yes/no question").
 *
 * Direction D (Theme.axaml): the question is a floating piece, so the race and the page under it step back under a
 * true black veil; on it a black leaning slab (Controls/Plate's lean, the main page's plate made large) carries the
 * question in the display face, pure white, and under it the two choices as the main page's rows are drawn: the chosen
 * word whole and black on the green plate, the other white and smaller; the plate slides between them as the main
 * page's does (120 ms, EaseOut). The slab opens from its left edge as Options' panel does (200 ms) and shuts the same
 * way (150 ms); none of it moves with reduced motion. The control line (A Choose, B Back) stands where the main page's
 * X Drive stands, in the same style, and its glyphs are the device's (menu_glyph.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_2d.h"
#include "menu_ui.h"
#include "menu_glyph.h"
#include "menu_tree.h"
#include "menu_confirm.h"

/* the pointer's items: hit regions drawn by mcf_draw (0x4000.., clear of the pages' 0x100.., the Garage's 0x2000..
 * and Options' 0x3000..), and OFF for anywhere else while it asks */
enum { IT_YES = 0x4000, IT_NO, IT_SLAB, IT_HINT_A, IT_HINT_B, IT_OFF = 0x40FF };

#define T_OPEN 0.200f       /* Standard */
#define T_SHUT 0.150f
#define T_SLIDE 0.120f      /* Quick: the plate's slide */
#define IDLE 0.84f          /* the choice not chosen, its size against the chosen one's */

static struct {
    int open;               /* 1 asking (takes the buttons), 0 closed (or closing) */
    int id;
    char question[64];
    double opened_at, closed_at;
    int chosen;             /* 0 YES, 1 NO */
    int from;               /* the plate's slide: from this choice ... */
    float from_x;           /* ... and from this place (a slide caught midway goes on from where it was) */
    double slid_at;
    int click;              /* a click taken by the next update (an item), -1 none */
    uint32_t click_btn;
    float px, py;           /* the pointer at the last mcf_pointer_at (hover follows it only when it moves) */
    int pvalid;
    float slot_x[2];        /* the last drawing's choices: their left ends (1080ths) */
    double now;             /* the menu's clock at the last update or drawing (the pointer's hover) */
} C = {.id = -1, .click = -1, .from = 1, .chosen = 1,
       .closed_at = -1e9};   /* (never asked: no closing fade at the menu's start, its clock ~0; as menu_picker.c's) */

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float ease(float x)  /* EaseOut, cubic-bezier(.2, .8, .2, 1) (MT.ease_d) */
{
    x = clamp01(x);
    const float *p = MT.ease_d;
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 24; i++) {
        t = 0.5f * (lo + hi);
        const float u = 1 - t, bx = 3 * u * u * t * p[0] + 3 * u * t * t * p[2] + t * t * t;
        if (bx < x)
            lo = t;
        else
            hi = t;
    }
    const float u = 1 - t;
    return 3 * u * u * t * p[1] + 3 * u * t * t * p[3] + t * t * t;
}
static uint32_t mix(uint32_t a, uint32_t b, float t)
{
    uint32_t o = 0;
    for (int s = 0; s < 32; s += 8) {
        const float x = (float)((a >> s) & 0xFF), y = (float)((b >> s) & 0xFF);
        o |= (uint32_t)(x + (y - x) * t + 0.5f) << s;
    }
    return o;
}

/* the plate's slide now: 0 .. 1 from `from` to `chosen` */
static float slide_now(double now) { return opt_reduced() ? 1.0f : ease((float)((now - C.slid_at) / T_SLIDE)); }
static float plate_x(double now)
{
    return C.from_x + (C.slot_x[C.chosen] - C.from_x) * slide_now(now);
}
static void choose(int k, double now)
{
    if (k == C.chosen)
        return;
    C.from_x = plate_x(now);
    C.from = C.chosen, C.chosen = k, C.slid_at = now;
}

void mcf_ask(int id, const char *question, double now)
{
    C.open = 1, C.id = id;
    snprintf(C.question, sizeof C.question, "%s", question ? question : "");
    C.opened_at = C.now = now, C.closed_at = -1e9;
    C.chosen = C.from = 1, C.slid_at = -1e9;   /* NO chosen */
    C.from_x = C.slot_x[1];
    C.click = -1, C.pvalid = 0;
    fprintf(stderr, "menu: asks \"%s\" (NO chosen)\n", C.question);
}
/* ... with YES chosen at the start (a question whose usual answer is yes: "Put it on ...?") */
void mcf_ask_yes(int id, const char *question, double now)
{
    mcf_ask(id, question, now);
    C.chosen = C.from = 0, C.from_x = C.slot_x[0];
}
void mcf_cancel(void)
{
    C.open = 0, C.closed_at = -1e9, C.click = -1;
}
int mcf_asking(void) { return C.open ? C.id : -1; }

static int s_kept_id = -1, s_kept;
int mcf_take(int id)
{
    if (id != s_kept_id)
        return MCF_NONE;
    s_kept_id = -1;
    return s_kept;
}
static int answer(int yes, double now, int *id)
{
    C.open = 0, C.closed_at = now, C.click = -1;
    s_kept_id = C.id, s_kept = yes ? MCF_YES : MCF_NO;
    if (id)
        *id = C.id;
    fprintf(stderr, "menu: \"%s\" answered %s\n", C.question, yes ? "YES" : "NO");
    return yes ? MCF_YES : MCF_NO;
}
int mcf_update(double now, uint32_t pr, int *id)
{
    C.now = now;
    if (!C.open)
        return MCF_NONE;
    const int click = C.click;
    const uint32_t btn = C.click_btn;
    C.click = -1;
    if (click >= 0 && btn == MENU_BTN_OK) {
        if (click == IT_YES || click == IT_NO) {
            choose(click == IT_NO, now);
            return answer(click == IT_YES, now, id);
        }
        if (click == IT_HINT_A)
            return answer(C.chosen == 0, now, id);
        if (click == IT_HINT_B || click == IT_OFF)   /* B, or a click off the slab: NO */
            return answer(0, now, id);
    }
    if (pr & MENU_BTN_BACK)
        return answer(0, now, id);
    if (pr & MENU_BTN_OK)
        return answer(C.chosen == 0, now, id);
    if (pr & (MENU_BTN_LEFT | MENU_BTN_UP))
        choose(0, now);
    else if (pr & (MENU_BTN_RIGHT | MENU_BTN_DOWN))
        choose(1, now);
    return MCF_NONE;
}

int mcf_owns(int item) { return item >= IT_YES && item <= IT_OFF; }
int mcf_focusable(int item) { return item == IT_YES || item == IT_NO; }
void mcf_click(int item, uint32_t button)
{
    if (C.open && mcf_owns(item))
        C.click = item, C.click_btn = button;
}
int mcf_pointer_at(float x, float y, int valid, int *look)
{
    *look = 0;
    if (!C.open)
        return -1;
    const int moved = valid && C.pvalid && (fabsf(x - C.px) > 0.5f || fabsf(y - C.py) > 0.5f);   /* (not the first sample) */
    C.px = x, C.py = y, C.pvalid = valid;
    if (!valid)
        return -1;
    const int id = menu_gx_hit(x, y, NULL, NULL);
    if (id == IT_YES || id == IT_NO || id == IT_HINT_A || id == IT_HINT_B) {
        *look = 1;
        if (moved && (id == IT_YES || id == IT_NO))   /* the pointer moved onto a choice: the plate goes to it */
            choose(id == IT_NO, C.now);
        return id;
    }
    return id == IT_SLAB ? IT_SLAB : IT_OFF;
}

/* the share shown now: 0 .. 1 opening, 1 .. 0 shutting */
static float appear(double now)
{
    if (C.open)
        return opt_reduced() ? 1.0f : ease((float)((now - C.opened_at) / T_OPEN));
    if (opt_reduced())
        return 0;
    const float t = (float)((now - C.closed_at) / T_SHUT);
    return t >= 1 ? 0 : 1 - ease(t);
}
int mcf_shown(double now) { return appear(now) > 0.002f; }

/* the control line: a glyph and its word, laid right to left from *x (the main page's X Drive's style and place) */
static void hint(float *x, unsigned action, const char *word, int item, float a)
{
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);   /* (menu_glyph.h's rule) */
    const float h = 52, y = 1030, kw = menu_button_glyph_width(action, cap), ww = m2_tw(MENU_UI, word, 30);
    const float x0 = *x - (kw + gap + ww);
    menu_button_glyph(action, x0, y, cap, a);
    m2_tx(x0 + kw + gap, y, MENU_UI, word, 30, 0, TC(MENU_WHITE));
    m2_hit(item, x0 - 6, y - h / 2 - 6, x0 + kw + gap + ww + 6, y + h / 2 + 6);
    mt_node(menu_hint_key(action), MT_BUTTON, word, item, 0, menu_glyph_said(action));   /* (its value: the key drawn) */
    m2_tree_rect(x0 - 6, y - h / 2 - 6, x0 + kw + gap + ww + 6, y + h / 2 + 6);
    *x = x0 - 34;
}

void mcf_draw(double now, float aspect, uint32_t picture_width)
{
    C.now = now;
    const float k = appear(now);
    if (!(k > 0.002f))
        return;
    const float W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);                  /* (the glyphs' frame: menu_glyph.h) */
    const float a = clamp01(k * 1.5f);
    /* the veil: the race and the page step back */
    m2_group(0, 1, k);
    const float veil[4][2] = {{-8, -8}, {W + 8, -8}, {W + 8, 1088}, {-8, 1088}};
    m2_poly(veil, 4, 0x00000080u);
    /* the slab: as wide as its words need, in the middle; it opens from its left edge */
    const float qs = 66, cs = 54, cy = 540, sh = 300, pad = 44, gap = 28;
    const float qw = m2_tw(MENU_DISPLAY, C.question, qs);
    const float yw = m2_tw(MENU_DISPLAY, "YES", cs), nw = m2_tw(MENU_DISPLAY, "NO", cs);
    const float sw = (yw > nw ? yw : nw) + 2 * pad, cw = 2 * sw + gap;
    const float inner = qw > cw ? qw : cw, slab_w = inner + 2 * 120, x0 = 0.5f * (W - slab_w);
    m2_group(x0, k, a);
    m2_plate(x0, cy, slab_w, sh, 0x000000EEu);
    m2_hit(IT_SLAB, x0, cy - sh / 2, x0 + slab_w, cy + sh / 2);
    m2_tx(W / 2, cy - 62, MENU_DISPLAY, C.question, qs, 2, TC(MENU_WHITE));
    /* the driver's tree: the question a dialog (its words the label), its two choices, its control line */
    mt_push("confirm", MT_DIALOG, C.question, IT_SLAB, MT_IF(C.open, MT_OPEN));
    m2_tree_rect(x0, cy - sh / 2, x0 + slab_w, cy + sh / 2);
    /* the choices: YES on the left, NO on the right; the green plate under the chosen one, sliding */
    const float chy = cy + 58, ph = 76;
    C.slot_x[0] = W / 2 - gap / 2 - sw, C.slot_x[1] = W / 2 + gap / 2;
    const float s = slide_now(now);
    m2_plate(C.from_x + (C.slot_x[C.chosen] - C.from_x) * s, chy, sw, ph, TC(MENU_ACCENT));
    static const char *const words[2] = {"YES", "NO"};
    for (int i = 0; i < 2; i++) {
        /* each word's share of the plate (0 .. 1), as the main page's rows: whole and black on it, white and smaller off */
        const float amt = i == C.chosen ? s : i == C.from && C.from != C.chosen ? 1 - s : 0;
        const uint32_t ink = mix(TC(MENU_WHITE), TC(MENU_BLACK), amt);
        m2_tx(C.slot_x[i] + sw / 2, chy, MENU_DISPLAY, words[i], cs * (IDLE + (1 - IDLE) * amt), 2, ink);
        m2_hit(i ? IT_NO : IT_YES, C.slot_x[i] - 8, chy - ph / 2 - 6, C.slot_x[i] + sw + 8, chy + ph / 2 + 6);
        mt_node(i ? "no" : "yes", MT_BUTTON, words[i], i ? IT_NO : IT_YES, MT_IF(i == C.chosen, MT_FOCUSED), NULL);
        m2_tree_rect(C.slot_x[i] - 8, chy - ph / 2 - 6, C.slot_x[i] + sw + 8, chy + ph / 2 + 6);
    }
    /* the control line */
    m2_group(0, 1, a);
    float hx = W - 52;
    mt_push("hints", MT_LIST, NULL, 0, 0);
    hint(&hx, MENU_BTN_BACK, "Back", IT_HINT_B, a);
    hint(&hx, MENU_BTN_OK, "Choose", IT_HINT_A, a);
    mt_pop();
    mt_pop();
}
