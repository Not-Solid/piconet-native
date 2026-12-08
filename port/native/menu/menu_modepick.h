/* menu_modepick.h: the mode picker (README.md "The mode picker"): the modes the program lists (menu.h menu_modes_*:
 * the race with no mode, the built-in modes, the player's own .fzmode files) as one list under BUILT-IN and YOURS, each
 * mode's badge and about line, and the chosen mode's rows (its parameters, the machine setting's range, the CPU racers)
 * handed to the caller as setting rows (menu_setrow.h), which the caller lays in its own list beside its own rows.
 * Callers: Solo -> PRACTICE now; the custom lobby's rules, Quick Play's queues, Time Trial and Series later, each with
 * its filter (which modes it allows). The values are the program's, per mode (app/app_modes.cpp), so a mode set up on
 * one page is set up on the others.
 *
 * Several pickers may stand at once (each caller holds its own mmp_picker); they read the one list of the program.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_MODEPICK_H
#define MENU_MODEPICK_H
#include <stddef.h>
#include <stdint.h>
#include "menu.h"
#include "menu_setrow.h"
#include "menu_ui.h"

#define MMP_MAX 256
/* a caller's filter: 1 when the mode may be chosen here (NULL: every mode) */
typedef int (*mmp_allow)(const menu_mode_row *row, void *user);

typedef struct mmp_picker {
    int hit_base;                  /* the list's hit ids: hit_base + list index (MMP_MAX of them) */
    float view;                    /* the list's height, 1080ths */
    mmp_allow allow;
    void *user;
    int yours;                     /* YOURS' heading shown with None when the player has no mode (no filter) */
    double now;
    int n;                         /* the modes shown */
    int at[MMP_MAX];               /* each one's place in the program's list */
    menu_mode_row row[MMP_MAX];
    float y[MMP_MAX], list_h;      /* each one's place in the list, the list's height (headings in) */
    int cur;                       /* the mode under the cursor (a list index) */
    float f_from, f_to, t_from, t_to;   /* glides: the cursor's slab, the list's top */
    double t_f, t_t;
    mui_bar bar;                   /* the list's scroll bar (menu_ui.h; the picker kept where it lasts) */
    int off;                       /* no mode has the cursor (the caller's mode is none of the list's) */
    int note_at;                   /* the row with a note under its name (a list index, -1 none): mmp_note */
    int pending_at;                /* the row being read and compiled (a list index, -1 none): mmp_pending */
    char note[256];
    int note_lines, note_st[4];
    float note_w;                  /* the width it was wrapped to */
} mmp_picker;

/* a picker: its hit ids from hit_base, its list's height (1080ths), its filter */
void mmp_init(mmp_picker *p, int hit_base, float view, mmp_allow allow, void *user);
/* the page opens: the program reads the Modes folder again (a file just put there shows) and the list is read */
void mmp_enter(mmp_picker *p, double now);
/* the program's list changed (a scan done): read again, the cursor on the same mode while it is there, or on a file
 * just opened with the program (1 then: the caller shows the list) */
int mmp_changed(mmp_picker *p);
/* the list read again through the filter (what it allows changed: the server's official modes), the cursor on the same
 * mode while it is there; a file just opened with the program is left to mmp_changed */
void mmp_reread(mmp_picker *p);
/* no row has the cursor (the caller's mode is none of the list's: mmp_mode -1, mmp_current NULL) until a move or a
 * select; a move from there starts at the row it last stood on */
void mmp_unselect(mmp_picker *p);
/* a note under one row's name (a caller's words on that mode, e.g. a refusal): list index i (-1 none), in the warn tone,
 * wrapped to the list's width, four lines at most; the row grows to hold it. NULL or "": none. Practice passes none */
void mmp_note(mmp_picker *p, int i, const char *note);
/* one row pending (list index i, -1 none): a file of YOURS read and compiled apart (the custom lobby editor's), drawn
 * as three dots pulsing at the row's end, no words */
void mmp_pending(mmp_picker *p, int i);
/* the cursor: a step up or down (1 when it moved), or to a list index */
int mmp_move(mmp_picker *p, int step, double now);
void mmp_select(mmp_picker *p, int i, double now);
/* the mode under the cursor: its place in the program's list (-1 none: the menu_modes_* hooks take it), its row */
int mmp_mode(const mmp_picker *p);
const menu_mode_row *mmp_current(const mmp_picker *p);
/* a hit id's list index (-1 not the picker's) */
int mmp_hit(const mmp_picker *p, int id);

/* the list in its panel's box (1080ths: the caller draws the panel), folded by `fold` from x0 at alpha a; `focused`
 * the cursor's slab full (else quieter: the focus is on the mode's rows) */
void mmp_draw_list(mmp_picker *p, float x0, float y0, float x1, float y1, float fold, float a, int focused, double now);
/* the chosen mode's head from (x0, y0) to x1: its name, its badge, its about line (two lines at most); the height used */
float mmp_draw_head(const mmp_picker *p, float x0, float y0, float x1, float a);

/* The hand-off: the chosen mode's rows as setting rows (menu_setrow.h) */
int mmp_rows(const mmp_picker *p);
int mmp_row(const mmp_picker *p, int k, char *label, size_t n, msr_look *out);   /* 0 out of range */
/* row k's own name (menu.h menu_mode_param.key: the parameter's in the mode's file): its key in the driver's tree, "" none */
void mmp_row_key(const mmp_picker *p, int k, char *key, size_t n);
void mmp_step(mmp_picker *p, int k, int end, int step);
void mmp_amount(mmp_picker *p, int k, int end, float amount);
/* a source over the rows alone (a caller whose list is only the mode's rows); user is the picker */
extern const msr_source mmp_source;

#endif
