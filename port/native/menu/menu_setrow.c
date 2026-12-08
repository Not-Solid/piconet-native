/* menu_setrow.c: the setting rows (menu_setrow.h; README.md "Setting rows"): a switch, a choice, a stepper, a slider
 * and a range, drawn in the picture's 1080ths (menu_2d.h) and driven by the menu's buttons and pointer the same way on
 * every page. The look is the one Options had (Direction D: Theme.axaml's ToggleSwitch, ListBox.seg, Stepper, Slider).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_2d.h"
#include "menu_setrow.h"
#include "menu_tree.h"

#define RAISED 0x232623FFu
#define HOVER 0x2E322EFFu
#define TRACK 0x3A3F3AFFu
#define VALUE 30.0f            /* the values' size */
#define PART_H 48.0f           /* a segment's, the arrows' box */
#define SEG_PAD 20.0f
#define LEAST 200.0f           /* the values' column at its narrowest (a long label is cut with dots instead) */

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
/* a hit region of the row's (none for a row drawn without them: msr_draw's hit_base < 0) */
static int s_no_hits;
static const char *s_tree_key;   /* the row's key in the driver's tree while it is drawn (msr_place key) */
static void hit(int id, float x0, float y0, float x1, float y1)
{
    if (!s_no_hits)
        m2_hit(id, x0, y0, x1, y1);
}

/* a text cut with dots at its end to fit `room` */
static void cut(char *v, float size, float room)
{
    while (strlen(v) > 4 && m2_tw(MENU_UI, v, size) > room)
        strcpy(v + strlen(v) - 4, "...");
}
static float segments_width(const msr_look *lk)
{
    float w = 8;
    for (int s = 0; s < lk->count && s < 6; s++)
        w += m2_tw(MENU_UI, lk->names[s] ? lk->names[s] : "", VALUE) + 2 * SEG_PAD;
    return w;
}
static int segmented(const msr_look *lk, float room)
{
    return lk->kind == MSR_CHOICE && lk->count >= 2 && lk->count <= 6 && segments_width(lk) <= room;
}
float msr_value_width(const msr_look *lk)
{
    switch (lk->kind) {
    case MSR_SWITCH: return 76;
    case MSR_CHOICE: return lk->count >= 2 && lk->count <= 6 ? segments_width(lk) : 300;
    case MSR_STEPPER: return 300;
    default: return 360;
    }
}

static void draw_switch(float x1, float y, int on)
{
    const float w = 76, h = 40, x0 = x1 - w;
    m2_rrect(x0, y - h / 2, x1, y + h / 2, h / 2, on ? TC(MENU_ACCENT) : TRACK);
    m2_disc(on ? x1 - h / 2 : x0 + h / 2, y, h / 2 - 5, on ? TC(MENU_BLACK) : TC(MENU_WHITE));
}
/* a choice's segments: all its values in a row of the Raised tone, the chosen one filled green */
static void draw_segments(float x, float y, const msr_look *lk, int focused, int hit_base)
{
    const float h = PART_H;
    float w = 0, sw[6];
    for (int s = 0; s < lk->count; s++)
        sw[s] = m2_tw(MENU_UI, lk->names[s] ? lk->names[s] : "", VALUE) + 2 * SEG_PAD, w += sw[s];
    m2_rrect(x - 4, y - h / 2 - 4, x + w + 4, y + h / 2 + 4, 10, focused ? HOVER : RAISED);
    for (int s = 0; s < lk->count; s++) {
        const int on = s == lk->chosen, shut = (lk->shut >> s) & 1u;
        if (on)   /* (a chosen value that is shut, a saved choice the device no longer plays: its plate greyed) */
            m2_rrect(x, y - h / 2, x + sw[s], y + h / 2, 6, shut ? MENU_OFF : TC(MENU_ACCENT));
        m2_tx(x + sw[s] / 2, y, MENU_UI, lk->names[s] ? lk->names[s] : "", VALUE, 2,
              on ? TC(MENU_BLACK) : shut ? MENU_OFF : focused ? TC(MENU_WHITE) : TC(MENU_DIM));
        hit(hit_base + MSR_HIT_SEG + s, x, y - h / 2, x + sw[s], y + h / 2);
        if (MT_ON && lk->shut && s_tree_key) {   /* (a row with shut values: each value a node of its own, its state) */
            mt_node(mt_k("%s.%d", s_tree_key, s), MT_ITEM, lk->names[s] ? lk->names[s] : "", 0,
                    MT_IF(shut, MT_DISABLED) | MT_IF(on, MT_SELECTED), NULL);
            m2_tree_rect(x, y - h / 2, x + sw[s], y + h / 2);
        }
        x += sw[s];
    }
}
/* the value between two arrows (a stepper; a choice of many values) */
static void draw_arrows(float x0, float x1, float y, const msr_look *lk, int focused, int hit_base)
{
    const float h = PART_H;
    m2_rrect(x0, y - h / 2, x1, y + h / 2, 6, focused ? HOVER : RAISED);
    /* (a stepper goes round at its ends: its arrows dimmed only when it has one value, nothing to go round to) */
    const int round = lk->kind == MSR_STEPPER && !(lk->first && lk->last);
    const uint32_t lc = lk->first && !round ? MENU_OFF : TC(MENU_WHITE), rc = lk->last && !round ? MENU_OFF : TC(MENU_WHITE);
    const float l[3][2] = {{x0 + 34, y - 12}, {x0 + 34, y + 12}, {x0 + 20, y}};
    const float r[3][2] = {{x1 - 34, y - 12}, {x1 - 20, y}, {x1 - 34, y + 12}};
    m2_poly(l, 3, lc);
    m2_poly(r, 3, rc);
    char v[64];
    snprintf(v, sizeof v, "%s", lk->value);
    cut(v, VALUE, x1 - x0 - 120);
    m2_tx((x0 + x1) / 2, y, MENU_UI, v, VALUE, 2, TC(MENU_WHITE));
    hit(hit_base + MSR_HIT_DEC, x0, y - h / 2, x0 + 60, y + h / 2);
    hit(hit_base + MSR_HIT_INC, x1 - 60, y - h / 2, x1, y + h / 2);
}
static void draw_slider(float x0, float x1, float y, const msr_look *lk, int focused, int hit_base, msr_drawn *d)
{
    const float b0 = x0 + 8, b1 = x1 - 110, k = b0 + (b1 - b0) * clamp01(lk->amount);
    m2_rrect(b0, y - 5, b1, y + 5, 5, TRACK);
    m2_rrect(b0, y - 5, k, y + 5, 5, focused ? TC(MENU_ACCENT) : TC(MENU_WHITE));
    m2_disc(k, y, focused ? 17 : 14, TC(MENU_WHITE));
    m2_tx(x1, y, MENU_UI, lk->value, 32, 1, TC(MENU_WHITE));
    hit(hit_base + MSR_HIT_RAIL, b0 - 20, y - 28, b1 + 20, y + 28);
    d->rail[0] = m2_x_efb(b0), d->rail[1] = m2_x_efb(b1);
}
/* a range: the bar, the span between its ends filled (green with the focus), a knob at each end (the end being set
 * the larger), "50 - 100" at the right */
static void draw_range(float x0, float x1, float y, const msr_look *lk, int focused, int end, int hit_base, msr_drawn *d)
{
    const float vw = m2_tw(MENU_UI, "100 \xE2\x80\x93 100", 32) + 28;
    const float b0 = x0 + 8, b1 = x1 - (vw > 150 ? vw : 150);
    const float lo = clamp01(lk->lo), hi = clamp01(lk->hi < lk->lo ? lk->lo : lk->hi);
    const float kl = b0 + (b1 - b0) * lo, kh = b0 + (b1 - b0) * hi;
    m2_rrect(b0, y - 5, b1, y + 5, 5, TRACK);
    m2_rrect(kl, y - 5, kh > kl + 1 ? kh : kl + 1, y + 5, 5, focused ? TC(MENU_ACCENT) : TC(MENU_WHITE));
    m2_disc(kl, y, focused && end == 0 ? 17 : 13, TC(MENU_WHITE));
    m2_disc(kh, y, focused && end == 1 ? 17 : 13, TC(MENU_WHITE));
    m2_tx(x1, y, MENU_UI, lk->value, 32, 1, TC(MENU_WHITE));
    hit(hit_base + MSR_HIT_RAIL, b0 - 20, y - 28, b1 + 20, y + 28);
    /* the knobs over the bar (the last region wins): where they meet, the one that can move (the low end at the top of
     * the range, the high end at its foot), else the end being set */
    const int top = kh - kl < 44 && hi >= 0.999f ? 0 : kh - kl < 44 && lo <= 0.001f ? 1 : focused ? end : 1;
    for (int k = 0; k < 2; k++) {
        const int e = k == 0 ? !top : top;
        const float c = e ? kh : kl;
        hit(hit_base + (e ? MSR_HIT_HI : MSR_HIT_LO), c - 22, y - 28, c + 22, y + 28);
    }
    d->rail[0] = m2_x_efb(b0), d->rail[1] = m2_x_efb(b1);
}

/* the row in the driver's tree (menu_tree.h): its role by its kind, the label as drawn, the value in words (a switch's
 * On or Off), checked when a switch is on; it stands for every hit region it drew (the row, the arrows, the bar, the
 * knobs, the segments). A page adds its own states (mt_is: disabled) and a value it draws itself (mt_value) after */
static void tree_row(const msr_place *p, const char *label, const msr_look *lk, int focused, int hit_base)
{
    static const int role[] = {MT_ROW, MT_SWITCH, MT_CHOICE, MT_STEPPER, MT_SLIDER, MT_RANGE};
    const int r = lk->kind >= 0 && lk->kind <= MSR_RANGE ? role[lk->kind] : MT_ROW;
    const char *v = lk->value[0] ? lk->value : lk->kind == MSR_SWITCH ? (lk->on ? "On" : "Off") : NULL;
    mt_node_(p->key, r, label, hit_base >= 0 ? hit_base + MSR_HIT_ROW : 0,
             MT_IF(focused, MT_FOCUSED) | MT_IF(lk->kind == MSR_SWITCH && lk->on, MT_CHECKED), v);
    m2_tree_rect(p->x0, p->y - MSR_ROW_H / 2, p->x1, p->y + MSR_ROW_H / 2);
    if (hit_base >= 0)
        for (int k = 1; k < MSR_HITS; k++)
            mt_claim_(hit_base + k);
}
float msr_column(float label_x, float col_x, float value_x1, const char *label)
{
    const float lab_end = label_x + m2_tw(MENU_UI, label ? label : "", MSR_LABEL) + 28;
    float col = col_x > lab_end ? col_x : lab_end;
    return value_x1 - col < LEAST ? value_x1 - LEAST : col;
}
void msr_draw(const msr_place *p, const char *label, const msr_look *lk, int focused, int end, int hit_base, float a,
              msr_drawn *out)
{
    msr_drawn d = {{0, 0}};
    s_no_hits = hit_base < 0;
    s_tree_key = p->key;
    m2_group(0, 1, a);
    const float y = p->y;
    /* the values from the labels' column, or after a long label; a switch at the right whatever the label */
    const float lab_end = p->label_x + m2_tw(MENU_UI, label ? label : "", MSR_LABEL) + 28;
    const float col = lk->kind == MSR_SWITCH ? p->col_x : msr_column(p->label_x, p->col_x, p->value_x1, label);
    char l[96];
    snprintf(l, sizeof l, "%s", label ? label : "");
    cut(l, MSR_LABEL, (lk->kind == MSR_SWITCH ? p->value_x1 - 76 : col) - p->label_x - 16);
    if (label)   /* (NULL: the host list draws its own label: only the value's parts here) */
        m2_tx(p->label_x, y, MENU_UI, l, MSR_LABEL, 0, TC(MENU_WHITE));
    /* the row's box for the pointer: the page's slab whole, label and value, its height the row's (no gaps); the
     * value's parts over it */
    hit(hit_base + MSR_HIT_ROW, p->x0, y - MSR_ROW_H / 2, p->x1, y + MSR_ROW_H / 2);
    switch (lk->kind) {
    case MSR_SWITCH: draw_switch(p->value_x1, y, lk->on); break;
    case MSR_CHOICE:
        /* the segments from the values' column; when they need more room they reach back toward the label (their end
         * at the values' end); else the value between arrows */
        if (segmented(lk, p->value_x1 - col))
            draw_segments(col, y, lk, focused, hit_base);
        else if (segmented(lk, p->value_x1 - lab_end))
            draw_segments(p->value_x1 - segments_width(lk) + 8, y, lk, focused, hit_base);
        else
            draw_arrows(col, p->value_x1, y, lk, focused, hit_base);
        break;
    case MSR_STEPPER: draw_arrows(col, p->value_x1, y, lk, focused, hit_base); break;
    case MSR_SLIDER: draw_slider(col, p->value_x1, y, lk, focused, hit_base, &d); break;
    case MSR_RANGE: draw_range(col, p->value_x1, y, lk, focused, end, hit_base, &d); break;
    default: break;
    }
    if (out)
        *out = d;
    if (MT_ON && p->key)
        tree_row(p, label ? l : NULL, lk, focused, hit_base);
}

/* ---- the behaviour ---- */
static int repeats(const msr_look *lk) { return lk->kind == MSR_STEPPER || lk->kind == MSR_SLIDER || lk->kind == MSR_RANGE; }
/* A stepper goes round at its ends on a fresh press or a click (never a held repeat: holding stops at the end): Right
 * (or its arrow) at the last value is A's act, the next, round to the first; Left at the first is its mirror, the one
 * before, round to the last. 1 when `out` was set so; a stepper of one value (first and last) has nothing to go round to */
static int round_at_end(const msr_look *lk, int step, msr_act *out)
{
    if (lk->kind != MSR_STEPPER || (lk->first && lk->last))
        return 0;
    if (step > 0 && lk->last)
        out->what = MSR_DO_NEXT;
    else if (step < 0 && lk->first)
        out->what = MSR_DO_PREV;
    else
        return 0;
    return 1;
}

int msr_keys(const msr_look *lk, int *end, uint32_t pressed, uint32_t repeat, msr_act *out)
{
    memset(out, 0, sizeof *out);
    const int e = end && lk->kind == MSR_RANGE ? (*end > 0 ? 1 : 0) : 0;
    uint32_t lr = pressed & (MENU_BTN_LEFT | MENU_BTN_RIGHT);
    const int fresh = lr != 0;
    if (!lr && repeats(lk))
        lr = repeat & (MENU_BTN_LEFT | MENU_BTN_RIGHT);   /* held: steppers, sliders and ranges go on */
    if (lr && lr != (MENU_BTN_LEFT | MENU_BTN_RIGHT) && lk->kind != MSR_NONE) {
        out->what = MSR_DO_STEP, out->step = (lr & MENU_BTN_RIGHT) ? 1 : -1, out->end = e;
        if (fresh)   /* (a stepper at its end goes round; held, the step stops there) */
            round_at_end(lk, out->step, out);
        return 1;
    }
    if (pressed & MENU_BTN_OK) {
        switch (lk->kind) {
        case MSR_SWITCH: case MSR_CHOICE: case MSR_STEPPER: out->what = MSR_DO_NEXT; return 1;
        case MSR_RANGE:
            if (end)
                *end = !e;
            out->what = MSR_DO_END, out->end = !e;
            return 1;
        default: return 0;
        }
    }
    return 0;
}

int msr_click(const msr_look *lk, int part, int was_focused, int *end, int *drag, msr_act *out)
{
    memset(out, 0, sizeof *out);
    if (drag)
        *drag = 0;
    if (part >= MSR_HIT_SEG && part < MSR_HIT_SEG + 6) {
        if ((lk->shut >> (part - MSR_HIT_SEG)) & 1u)
            return 0;   /* (a value that cannot be chosen now: nothing) */
        out->what = MSR_DO_SET, out->value = part - MSR_HIT_SEG;
        return 1;
    }
    switch (part) {
    case MSR_HIT_DEC: case MSR_HIT_INC:
        out->what = MSR_DO_STEP, out->step = part == MSR_HIT_INC ? 1 : -1;
        round_at_end(lk, out->step, out);   /* (a click is a fresh press: a stepper at its end goes round) */
        return 1;
    case MSR_HIT_RAIL: case MSR_HIT_LO: case MSR_HIT_HI:
        if (lk->kind == MSR_RANGE && end)   /* a knob: its end; the bar: the nearer end, at the drag's first place */
            *end = part == MSR_HIT_HI ? 1 : part == MSR_HIT_LO ? 0 : -1;
        if (drag)
            *drag = 1;   /* (a bar clicked: the amount follows the pointer from this press, msr_drag) */
        return 0;
    case MSR_HIT_ROW:
        /* a switch flips at a click; a choice or a stepper already chosen takes the next value (A); others the focus only */
        if (lk->kind == MSR_SWITCH || (was_focused && (lk->kind == MSR_CHOICE || lk->kind == MSR_STEPPER))) {
            out->what = MSR_DO_NEXT;
            return 1;
        }
        return 0;
    default: return 0;
    }
}

int msr_drag(const msr_look *lk, const msr_drawn *d, int *end, float x, msr_act *out)
{
    memset(out, 0, sizeof *out);
    if (!(d->rail[1] > d->rail[0]) || (lk->kind != MSR_SLIDER && lk->kind != MSR_RANGE))
        return 0;
    out->what = MSR_DO_AMOUNT, out->amount = clamp01((x - d->rail[0]) / (d->rail[1] - d->rail[0]));
    if (lk->kind == MSR_RANGE && end) {
        if (*end < 0)   /* (the bar clicked: the end nearer the pointer, the low one below their middle) */
            *end = out->amount > 0.5f * (lk->lo + lk->hi) || (lk->hi - lk->lo < 0.001f && out->amount > lk->hi) ? 1 : 0;
        out->end = *end;
    }
    return 1;
}

const char *msr_ok_word(const msr_look *lk)
{
    switch (lk->kind) {
    case MSR_SWITCH: return lk->on ? "Turn off" : "Turn on";
    case MSR_CHOICE: case MSR_STEPPER: return "Next";
    case MSR_RANGE: return "Other end";
    default: return NULL;
    }
}
int msr_changes(const msr_look *lk) { return lk->kind != MSR_NONE && lk->kind != MSR_SWITCH; }

void msr_do(const msr_source *s, int row, const msr_act *a)
{
    if (!s || !s->step || !s->look)
        return;
    msr_look lk;
    memset(&lk, 0, sizeof lk);
    if (!s->look(s->user, row, &lk))
        return;
    switch (a->what) {
    case MSR_DO_STEP: s->step(s->user, row, lk.kind == MSR_RANGE ? a->end : 0, a->step); break;
    case MSR_DO_NEXT:
        if (lk.kind == MSR_SWITCH)
            s->step(s->user, row, 0, 0);
        else if (!lk.last)
            s->step(s->user, row, 0, 1);
        else   /* at the last value: round to the first */
            for (int g = 0; g < 400 && !lk.first; g++) {
                s->step(s->user, row, 0, -1);
                if (!s->look(s->user, row, &lk))
                    break;
            }
        break;
    case MSR_DO_PREV:   /* (A's mirror) */
        if (!lk.first)
            s->step(s->user, row, 0, -1);
        else   /* at the first value: round to the last */
            for (int g = 0; g < 400 && !lk.last; g++) {
                s->step(s->user, row, 0, 1);
                if (!s->look(s->user, row, &lk))
                    break;
            }
        break;
    case MSR_DO_SET: {   /* (steps toward the value until it is chosen, never back: a step may pass over a shut value) */
        const int dir = a->value < lk.chosen ? -1 : 1;
        for (int g = 0; g < 400 && lk.chosen != a->value && (a->value - lk.chosen) * dir > 0; g++) {
            const int was = lk.chosen;
            s->step(s->user, row, 0, dir);
            if (!s->look(s->user, row, &lk) || lk.chosen == was)
                break;
        }
        break;
    }
    case MSR_DO_AMOUNT:
        if (s->amount)
            s->amount(s->user, row, a->end, a->amount);
        break;
    default: break;
    }
}
