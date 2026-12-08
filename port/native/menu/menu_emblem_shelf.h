/* menu_emblem_shelf.h: the pictures the EMBLEM station picks from (README.md "Emblems: the station"), the paste
 * editor's three shelves (fn_3_F984 / fn_3_106FC) as the station shows them:
 *   MINE     the emblem files in the player's emblem folder (menu_emblem_store.h estore_emblem_dir), newest first;
 *   SAMPLES  the disc's 41 (files/emblem/sample.bin, 8 KiB each);
 *   PILOTS   the disc's 44 pilot emblems (files/emblem/chara.bin). All open, as the machines are; with Options' "Follow
 *            the game's progression" on, a pilot's emblem is open when the save owns that pilot's machine, the last
 *            three by machines 22 (21) and 34 (33), as fn_3_F984 reads them (fn_1_F7BE4).
 * Pictures are copied into host memory; their images (menu_gx) are made at their first draw and kept.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_EMBLEM_SHELF_H
#define MENU_EMBLEM_SHELF_H
#include <stddef.h>
#include <stdint.h>
#include "menu_gx.h"

enum { ESHELF_MINE, ESHELF_SAMPLES, ESHELF_PILOTS, ESHELVES };
void eshelf_refresh(void);                         /* MINE read again (the station's opening, after a save) */
int eshelf_count(int shelf);
const uint8_t *eshelf_pic(int shelf, int i);       /* the 64 x 64 RGB5A3 picture, NULL past the end */
int eshelf_locked(int shelf, int i);               /* 1: not open under the game's progression */
const char *eshelf_name(int shelf, int i, char *out, size_t n);
menu_gx_image eshelf_image(int shelf, int i);
/* any picture's image, kept by its bytes' sum (the slots' pictures) */
menu_gx_image eshelf_image_of(const uint8_t pic[8192]);
int eshelf_find(const uint8_t pic[8192], int *shelf, int *i);   /* where a picture lies on the shelves; 0 found */
/* the picture's name: the SHA-256 of its 8192 bytes, 64 lowercase hex (an emblem slot's online name, README.md "Emblems
 * online, four slots"); 0, or -1 when the system's hash failed */
int eshelf_pic_name(const uint8_t pic[8192], char hex[65]);
/* where the picture of that name lies on the shelves (MY EMBLEMS read at the first ask; each picture's name worked out
 * once and kept with it); 0 found, -1 none */
int eshelf_find_name(const char *hex, int *shelf, int *i);
/* a picture in a box (1080ths, menu_2d.h), its checkerboard under it (m2_checker): the one way a page draws an emblem
 * picture (the station's slots and shelf, Options' Avatar); `dark` dims it (a pilot's not unlocked yet) */
void eshelf_picture(menu_gx_image im, float x0, float y0, float x1, float y1, float a, int dark);

/* ---- the shelf as a page shows it: the EMBLEM station's home and Options' Avatar picker, one widget, one look ----
 * The shelves' words and counts (MY EMBLEMS / SAMPLES / PILOTS; the one shown white and underlined; L and R step them),
 * the pictures 6 a row and 2 rows shown (the focus a white ring, a chosen value a green one), scrolled by the focus or
 * the wheel; a tag on the picture that is the avatar. `lead` cells come before MY EMBLEMS' pictures (Options' Avatar:
 * Machine emblem and None), their insides drawn by the page (eshelf_draw lead_draw). Positions in the page's 1080ths;
 * the pointer's ids from hit_base: the shelves' words + ESHELF_HIT_SHELF + k, the cells shown + ESHELF_HIT_CELL + n
 * (row by row). */
enum { ESHELF_COLS = 6, ESHELF_ROWS = 2 };
enum { ESHELF_HIT_SHELF = 0, ESHELF_HIT_CELL = 8, ESHELF_HITS = ESHELF_HIT_CELL + ESHELF_COLS * ESHELF_ROWS };
#define ESHELF_GRID_DY 32.0f                /* the grid's top under the shelves' words' middle */
typedef struct eshelf_view {
    int shelf, pick, top;                   /* the shelf shown, the focused cell (lead cells first), the first row shown */
    int free_scroll;                        /* the wheel moved the rows: the focus is not brought into view */
    int lead;                               /* cells before MY EMBLEMS' pictures (0: none) */
    int hit_base;
} eshelf_view;
typedef struct eshelf_draw {
    int focused;                            /* the focus's ring shown (the grid has the page's focus) */
    int chosen;                             /* the cell with the green ring (the value chosen), -1 none */
    const uint8_t *tag_pic;                 /* the picture that wears `tag` (by its bytes), NULL none */
    const char *tag;
    void (*lead_draw)(int i, float x0, float y0, float x1, float y1, float a);   /* a lead cell's inside */
} eshelf_draw;
void eshelf_view_to(eshelf_view *v, int shelf);              /* a shelf shown from its start */
int eshelf_view_count(const eshelf_view *v);                 /* the cells of the shelf shown, lead cells too */
int eshelf_view_index(const eshelf_view *v, int cell);       /* a cell's picture on its shelf, -1 a lead cell */
int eshelf_view_cell(const eshelf_view *v, int shelf, int i);   /* picture i of `shelf` as a cell of that shelf */
void eshelf_view_follow(eshelf_view *v);                     /* the focused row brought into view (unless the wheel) */
void eshelf_view_step(eshelf_view *v, int dir);              /* L (-1) or R (+1): the shelf before or after, from its start */
/* the arrows (pr | repeat) on the grid: 1, or ESHELF_UP for an Up on the first row (the page's row above it) */
enum { ESHELF_UP = 2 };
int eshelf_view_move(eshelf_view *v, uint32_t mv);
/* a pointer id (less hit_base): a shelf's word, its shelf's number; -1 otherwise */
int eshelf_view_shelf_at(const eshelf_view *v, int k);
/* ... a cell shown, its cell; -1 otherwise (an empty place too) */
int eshelf_view_cell_at(const eshelf_view *v, int k);
int eshelf_view_is_cell(int k);                              /* k is a cell's place (shown or empty) */
void eshelf_view_wheel(eshelf_view *v, int up);              /* the rows a row up or down (a shelf longer than shown) */
/* drawn in x0..x1: the shelves' words with their middle at y, the grid under them; returns the middle of the line under
 * the grid (the page's name line) */
float eshelf_view_draw(const eshelf_view *v, float x0, float y, float x1, float a, const eshelf_draw *d);

#endif
