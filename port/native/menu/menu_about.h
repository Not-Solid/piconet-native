/* menu_about.h: Options' ABOUT page (menu_about.c; owner 2026-11-18: "Settings should have a new About tab, containing
 * credits, used libraries, etc.").
 *
 * Its rows are Options' own rows (menu_options.c draws and moves them): the version and build, the credits (Piconet,
 * the F-Zero GX decompilation, GX Unleashed, F-Zero GX itself, Dolphin's texture packs), then one row for each part of
 * THIRD-PARTY-NOTICES.md (each library or piece of art, its licence as the row's value). A on a row with a text (the
 * notices' parts, and Source code: the program's own licence, LICENSE) opens the text viewer over the panel: the text
 * scrolls with Up and Down (held, it speeds up), the stick, the wheel or a drag; B goes back to the rows.
 * The texts are the repository's own files, carried in the program (#embed): THIRD-PARTY-NOTICES.md and LICENSE.
 * Nothing is read from disk; the text is cut into lines once, when it is opened.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_ABOUT_H
#define MENU_ABOUT_H
#include <stdint.h>
#include "menu.h"

#define MENU_ABOUT_ITEM0 0x7000              /* the page's items: MENU_ABOUT_ITEM0 + k (clear of menu.h's MENU_OPT_*) */
#define MENU_ABOUT_ITEMS 64
/* a row's key in the driver's tree (menu_tree.h; never its words) */
const char *mab_key(int item);

/* the program's build, by its words ("1a2b3c4d5e6f"; app_version.h app_build_short): filled by app_menu.c; NULL none */
extern const char *(*menu_about_build)(void);

/* the page's rows, as Options' row table has them: n at most `max`; item -3 a heading (menu_options.c ROW_HEAD) */
typedef struct {
    int item;
    const char *label, *line;
} mab_row;
int mab_rows(mab_row *out, int max);
int mab_is_item(int item);
int mab_look(int item, menu_opt_look *out);  /* 0: as out says */
const char *mab_ok_word(int item);           /* A's word on the control line ("Read"), NULL none */
void mab_open(int item);                     /* A: its text opens (a row with none: nothing) */

/* the viewer, while open: it takes the buttons and the pointer (menu_options.c) */
int mab_viewing(void);
void mab_close(void);
void mab_update(double now, uint32_t pressed, uint32_t held);   /* B closes it */
void mab_wheel(float turns);                 /* + up */
void mab_pointer(float y, int valid, int held, double now);      /* 1080ths */
/* drawn in the box (1080ths) at alpha a: the title, the text, its scroll bar */
void mab_draw(float x0, float y0, float x1, float y1, float a, double now);

#endif
