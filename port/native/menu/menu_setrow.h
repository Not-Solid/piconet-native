/* menu_setrow.h: the setting rows (README.md "Setting rows"): one look and one behaviour for every page's settings
 * (Options, Practice's mode parameters and its own rows, the custom lobby rules, Quick Play queues, Time Trial and
 * Series later), by pad, keyboard and mouse alike. A page lays its list out (where each row stands, which one has the
 * focus, the slab under it, the scroll) and keeps its values with its program; a row's look and what the buttons and
 * the pointer do to it are this element's.
 *
 * The kinds:
 *   MSR_SWITCH   Off / On, a switch drawn green when on. Left Off, Right On, A flips; no repeat.
 *   MSR_CHOICE   named values (Aspect ratio's 16:9 / 16:9 (whole picture) / 4:3, a mode's choice): 2 to 6 that fit as segments, the
 *                chosen one filled green, one that cannot be chosen now greyed (`shut`); else the value between
 *                two arrows. Left / Right a value back or on, held at
 *                the ends; A the next, round to the first; a press a step (no repeat: each value passed applies).
 *   MSR_STEPPER  numbers (Laps 1..99, a delay, CPU racers): the value between two arrows. Left / Right a step, and
 *                held they go on (the menu's one repeat, menu_ui.h mui_repeat_update) and stop at the ends; A the
 *                next, round to the first. A fresh press at an end goes round (pad, keyboard, an arrow clicked):
 *                Right at the last is A's act (MSR_DO_NEXT), Left at the first its mirror (MSR_DO_PREV, the one
 *                before, round to the last); a held repeat never goes round. Its arrows are not dimmed at the ends
 *                (only both, when it has one value). A page that runs its own acts handles MSR_DO_PREV as A's mirror.
 *   MSR_SLIDER   an amount (a volume, a dead zone): a bar and a knob, the value at the right. Left / Right a step,
 *                held they go on; the bar dragged with the pointer; A nothing.
 *   MSR_RANGE    a min..max pair (Machine setting 50 - 100): one bar, two knobs, the span between them filled. Left /
 *                Right move the end being set (held they go on), A the other end; either knob dragged, a click on the
 *                bar moves the nearer one. The program keeps low <= high.
 *
 * Sizes (1080ths, Direction D as Options set it, the 8 px grid): a row 64 high, its label at 34, values at 30 (a
 * slider's number 32), the value parts 48 high with corners 6, a switch 76 x 40. Colours from the theme: the chosen
 * segment, a switch on, a focused slider's or range's fill the green accent with black on it; a choice's arrows dimmed at
 * its ends (a stepper's not: it goes round).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_SETROW_H
#define MENU_SETROW_H
#include <stdint.h>

enum { MSR_NONE, MSR_SWITCH, MSR_CHOICE, MSR_STEPPER, MSR_SLIDER, MSR_RANGE };
#define MSR_ROW_H 64.0f        /* a row's height */
#define MSR_LABEL 34.0f        /* its label's size */

/* A row's look now, from its program (the page fills it from its own values) */
typedef struct msr_look {
    int kind;                  /* MSR_* */
    char value[64];            /* the value in words (a range's "50 – 100"; a slider's "80%") */
    int on;                    /* SWITCH */
    int count, chosen;         /* CHOICE: its values' words when 2 to 6 (count; 0: the value between arrows), the chosen */
    const char *names[6];
    unsigned shut;             /* CHOICE: values that cannot be chosen now (bit k: names[k]): drawn greyed, a click on one
                                * does nothing (the page's steps pass over them; first and last count only the others) */
    int first, last;           /* CHOICE, STEPPER, SLIDER: at the range's ends (a choice's arrow dimmed; A goes round; a
                                * stepper's fresh Left / Right go round) */
    float amount;              /* SLIDER: 0..1 */
    float lo, hi;              /* RANGE: its ends' places, 0..1 */
} msr_look;

/* Where a row stands (1080ths, menu_2d.h's frame) */
typedef struct msr_place {
    float x0, x1;              /* the row's box for the pointer (the page's slab) */
    float y;                   /* the row's middle */
    float label_x;             /* the label's left */
    float col_x;               /* the values' column: a longer label pushes the values on, a switch stands at the right */
    float value_x1;            /* the values' right end */
    const char *key;           /* the row's key in the driver's tree (menu_tree.h: the setting's own, lower case; its
                                * id the open container's / this): NULL none said (the page says its own node) */
} msr_place;

/* The pointer's parts of a row: a row's hit id is its base + one of these (a page gives each row a base MSR_HITS apart) */
enum { MSR_HIT_ROW, MSR_HIT_DEC, MSR_HIT_INC, MSR_HIT_RAIL, MSR_HIT_LO, MSR_HIT_HI, MSR_HIT_SEG = 8, MSR_HITS = 16 };

/* What a row was drawn with (for the pointer: a bar's ends in EFB pixels) */
typedef struct msr_drawn {
    float rail[2];
} msr_drawn;

/* A row drawn: its label and its value's parts at `p`, `focused` its focus (`end` a range's end being set: 0 low, 1 high),
 * alpha `a`, hit regions base + MSR_HIT_* (hit_base < 0: none, the host's own row takes the pointer); out may be NULL.
 * label NULL: the value's parts only (a host list whose rows have their own labels, as the music picker's). */
void msr_draw(const msr_place *p, const char *label, const msr_look *lk, int focused, int end, int hit_base, float a,
              msr_drawn *out);
/* the values' column a row with this label gets (msr_draw's rule: the place's column, or after a longer label, never
 * leaving the values less than their least): a list whose rows should stand in one column passes the widest of its
 * rows' as every row's col_x */
float msr_column(float label_x, float col_x, float value_x1, const char *label);
/* the width the value's parts take (a switch, the segments, the arrows' least): for a row whose values stand at the right */
float msr_value_width(const msr_look *lk);

/* What a row does: the page passes it to msr_do with its source */
/* NEXT: A's, the next, round to the first (and a stepper's fresh Right at its last); PREV: its mirror, the one before,
 * round to the last (a stepper's fresh Left at its first) */
enum { MSR_DO_NONE, MSR_DO_STEP, MSR_DO_NEXT, MSR_DO_SET, MSR_DO_AMOUNT, MSR_DO_END, MSR_DO_PREV };
typedef struct msr_act {
    int what;                  /* MSR_DO_* */
    int step;                  /* STEP: -1, +1 */
    int end;                   /* STEP, AMOUNT on a range: 0 low, 1 high */
    int value;                 /* SET: a segment's index */
    float amount;              /* AMOUNT: 0..1 */
} msr_act;

/* The buttons on the focused row (pressed and the held direction's repeats this update, menu.h MENU_BTN_*): 1 when the
 * row took them (out says what), 0 when they are the page's (Up, Down, B, ...). *end: a range's end, A switches it. */
int msr_keys(const msr_look *lk, int *end, uint32_t pressed, uint32_t repeat, msr_act *out);
/* A click on a row's part (MSR_HIT_*); `was_focused` the row had the focus before the click. 1 when it does something;
 * *drag 1 when the pointer now drags the row's bar (a slider's bar, a range's knob or bar: msr_drag while held) */
int msr_click(const msr_look *lk, int part, int was_focused, int *end, int *drag, msr_act *out);
/* The pointer at x (EFB pixels) while dragging a row drawn with `d`: the amount for *end (a range: the end held; -1
 * after a click on its bar: the nearer end, written back) */
int msr_drag(const msr_look *lk, const msr_drawn *d, int *end, float x, msr_act *out);
/* The control line's words for the focused row: A's ("Turn on", "Next", "Other end"; NULL none) and whether Left/Right
 * change it ("Change") */
const char *msr_ok_word(const msr_look *lk);
int msr_changes(const msr_look *lk);

/* A page's rows as the element asks for them: a row's look again (after a step: one value may change another's), a
 * step (-1, +1; a switch: -1 Off, +1 On, 0 flips), an amount (a slider's, a range end's). `end` 0 but for a range. */
typedef struct msr_source {
    void *user;
    int (*look)(void *user, int row, msr_look *out);          /* 0 no such row */
    void (*step)(void *user, int row, int end, int step);
    void (*amount)(void *user, int row, int end, float amount);   /* NULL: none */
} msr_source;
/* An act done on a row through its source (A's "next, round to the first" and its mirror walked as steps, a segment as
 * steps to it) */
void msr_do(const msr_source *s, int row, const msr_act *a);

#endif
