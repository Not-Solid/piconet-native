/* menu_mpick.h: the machine picker, one element for every place a machine is chosen (GARAGE.md "The machine picker").
 * The owner (2026-11-16): "a reusable 'course picker' element so they are not simply scroll through boxes on every
 * window that needs it. Same thing for the machine picker."
 *
 * A grid of the machines themselves (3D, no box, tile or frame: the machine select's own models drawn live, each fitted
 * to its cell by its own bounds; the cells at rest kept and laid as pictures, menu_garage.h garage_grid_*), on shelves
 * CUSTOM / STOCK / MODS switched with L and R, opening on STOCK in machine-number order. The focus is the pad's mark (a
 * white ring round the machine's own silhouette, the machine turning as the game's select turns it); the machine chosen
 * (what races) has Direction D's green round its silhouette (menu_gx_edge_*: no box). A caller gives its own place and size, its shelves, its filter (a lobby's offered
 * machines: the others hidden, or shown greyed with "All 41"), and draws its own background, words and buttons; the
 * picker answers what happened (moved, picked, "+ NEW", left at its right edge).
 *
 * Callers: the Garage's Showroom (menu_garage_ui.c), the Workshop's PILOT grid (menu_ppick.c), the lobby's machine
 * choice (menu_online.c) and Practice's MACHINE row (menu_practice.c). Drawing is in the picture's 1080ths (menu_2d.h),
 * fixed to the view, between menu_gx_begin and _end, after m2_frame. One picker draws live 3D a frame (the machines'
 * one scene: garage_grid_begin); the others in the same frame show their kept pictures and stills.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_MPICK_H
#define MENU_MPICK_H
#include <stdint.h>
#include "menu_garage.h"
#include "menu_gx.h"

enum { MPICK_CUSTOM, MPICK_STOCK, MPICK_MODS, MPICK_SHELVES };
#define MPICK_SHELF_BIT(s) (1 << (s))
#define MPICK_ALL_SHELVES 7
#define MPICK_CELLS 96                     /* cells a shelf shows at most at once (cols x rows) */
#define MPICK_HITS 0x80                    /* pointer ids a picker takes from its hit_base */

typedef struct mpick_cfg {
    float x, y;                            /* the grid's top-left (1080ths) */
    int cols, rows;                        /* cells across, rows in view (a longer shelf scrolls) */
    float cell_w, cell_h;                  /* the pitch (1080ths); the machine fills the cell's width less `gap` */
    float gap;                             /* between two cells' frames */
    int shelves;                           /* MPICK_SHELF_BIT mask; one shelf alone: no shelf row */
    float shelf_y;                         /* the shelves' row (caps' middle) */
    int (*offered)(int machine);           /* NULL: all; else 0 hides a stock machine (or greys it with show_all) */
    int show_all;                          /* the machines not offered greyed in place (the lobby's "All 41") */
    int no_new;                            /* CUSTOM without "+ NEW" (a lobby, Practice) */
    int out_right;                         /* Right on the last column leaves the grid (MPICK_OUT: the caller's tiles) */
    int hit_base;                          /* pointer ids hit_base .. hit_base + MPICK_HITS - 1 */
    float fill;                            /* the share of the cell (width or height, whichever comes first) a
                                            * machine's drawn bounds fill at rest; 0: the one for all (0.90) */
} mpick_cfg;

typedef struct mpick_kept {               /* a cell at rest kept: its machine over black and over white */
    menu_gx_key black, white;
    uint32_t bytes, key, rect[4];
    int ok;
    uint32_t made;                         /* captures made (its outline made again after each) */
    menu_gx_edge edge;                     /* its outline, while it has one (the focus, the chosen machine) */
} mpick_kept;

typedef struct mpick {
    mpick_cfg cfg;
    int shelf, cell[MPICK_SHELVES], top[MPICK_SHELVES];
    int shelf_from, shelf_dir, cell_from;
    double shelf_t0, rest_t;
    garage_build chosen;                   /* the green outline (what races); chosen_on 0: none */
    int chosen_on;
    int turn_cell, turn_from;
    double turn_t0;
    float turn_was;
    int sel_was;
    double sel_t;
    int grid_was;
    double grid_seen, grid_t;
    unsigned keep_frame;
    mpick_kept kept[MPICK_CELLS];
    int focused;                           /* the focus is in the grid (0: the caller's, e.g. its tiles) */
    int look_of, look_was;                 /* the dots: the machine whose colour was last seen and which, and when it
                                            * changed (the chosen dot grows from then) */
    double look_t;
    garage_stats st;                       /* the focused build's stats (mpick_stats) */
    garage_build st_of;
    int st_ok;
} mpick;

/* the shared lists: the 41 stock machines by number, the saved customs in the file's order (read again when the file
 * changed); a painted stock machine is not a custom (it stays on STOCK) */
void mpick_lists(void);
int mpick_customs(void);                   /* how many */
const garage_build *mpick_custom(int i, const char **label, int *file_index);
const char *mpick_pilot(int id);           /* a pilot's name (machine id's) */
const garage_build *mpick_stock(int machine);   /* STOCK's entry of a machine (in its colour); NULL none */

/* opened with the focus on build `on` (its machine on STOCK, else its saved custom; NULL: the first) */
void mpick_open(mpick *p, const mpick_cfg *cfg, const garage_build *on, double now);
void mpick_shelf(mpick *p, int shelf, double now);
/* the lists read again (a saved custom deleted): each shelf's focus kept in range, the shelf kept */
void mpick_relist(mpick *p, double now);
/* the green outline on this build (NULL: none) */
void mpick_chosen(mpick *p, const garage_build *b);
/* the buttons pressed this update: MPICK_NONE, _MOVED (the focus or the shelf changed), _PICKED (A or START on a
 * machine that may be picked), _NEW ("+ NEW"), _REFUSED (A on a greyed or locked one), _OUT (Right past the last
 * column, cfg.out_right). L and R the shelves; a held direction is the caller's repeat. */
enum { MPICK_NONE, MPICK_MOVED, MPICK_PICKED, MPICK_NEW, MPICK_REFUSED, MPICK_OUT };
int mpick_input(mpick *p, double now, uint32_t pressed);
/* the focused cell's build (NULL: "+ NEW", or an empty shelf; *is_new 1 on "+ NEW"), and how long it has rested */
const garage_build *mpick_focus(const mpick *p, int *is_new);
double mpick_rested(const mpick *p, double now);
int mpick_may_pick(const mpick *p, const garage_build *b);   /* not locked (the progression), offered */
/* the focused build's letters and weight (the game's, cached): 1, or 0 none */
int mpick_stats(mpick *p, garage_stats *out);
/* drawn (the shelves' row, the grid), folded toward its left edge by `fold` (1 open) at alpha `a`; `live` 0: no live
 * 3D this frame (another picker has it), kept pictures and stills only */
void mpick_draw(mpick *p, double now, float fold, float a, int live);
/* ---- the machines' looks (owner 2026-11-17: "Selecting your own color for your machine in the 'quick' menu should be
 * like selecting a color/skin in Smash. You press X/Y to cycle through the colors to get to it.") ----
 * Each stock machine has the colour it races in: one of its four stock colours, or its own paint when it has one (the
 * Garage's PAINT). They are the racer's "looks" in the player's settings (app_core.h app_settings_look_get / _put), one
 * a machine, kept from session to session; a STOCK cell's build (mpick_focus) carries its machine's, and the grid shows
 * every machine in its own (menu_garage.h garage_grid_look). A sheet steps the focused machine's with X (next) and Y
 * (previous), and a click on a dot picks that one (below). */
int mpick_look_count(int machine);         /* 4, or 5 with an own paint */
int mpick_look_index(int machine);         /* the one it has: 0-3 a stock colour, 4 its own paint */
uint32_t mpick_look_colour(int machine, int i);   /* colour i as a swatch, RRGGBB00 */
/* machine's colour set to i (0-3, 4 its own paint): kept in the settings at once, shown in the grid at once, and on
 * the Garage's build when that is this machine (the lobby link's racer told: mo_racer_kept); 1 changed */
int mpick_look_set(int machine, int i);
/* the focused machine's block (L1's foot, Practice's): its name, BODY BOOST GRIP letters and weight on one line at
 * (x, y) (caps' middle), its colours under it as a row of dots (a stock machine's four and its own paint when it has
 * one, the one it races in larger and ringed, Y and X beside them when it may be picked: `hit0` their pointer ids, Y,
 * X, then a dot each; 0 none; a custom's three parts' as they are). Returns the block's height */
float mpick_info_draw(mpick *p, float x, float y, int hit0, double now, float a);
/* the pointer: hover (apply 1: the focus follows it) and click (returns menu buttons for the caller's input) */
int mpick_hover(mpick *p, int id, int apply, double now);
uint32_t mpick_click(mpick *p, int id, uint32_t button, double now);
/* the thumbnails (a saved custom's still, a part's picture): asked for one each fourth picture from the menu's start
 * (gui_thumbs); `parts_kind` >= 0 makes that kind's parts first. Image 0 none; *t when it came (it fades in) */
void mpick_thumbs(double now, int parts_kind);
int mpick_thumb(const garage_build *b, double *t);
int mpick_part_thumb(int part, double *t);

/* ---- the picker as a sheet over a page (Practice's MACHINE row, the lobby's machine choice: L1) ----
 * The page's title word at the top left, the shelves and the grid under it, the focused machine's block at the foot
 * (mpick_info_draw), the buttons: A Choose, B Back, L R Shelf, X and Y the focused machine's colour (next, previous:
 * "the machines' looks" above), plus the caller's: `extra` (GARAGE in a lobby: the C-stick, either way; Y was its
 * button until Y stepped the colours) and `all` ("All 41": Z shows the machines a lobby does not offer, greyed). A
 * choice is the racer's rule: mpick_use. */
enum { MPICK_SHEET_STAY, MPICK_SHEET_PICKED, MPICK_SHEET_CLOSED, MPICK_SHEET_EXTRA,
       MPICK_SHEET_LOOK /* the focused machine's colour changed (mpick_focus has it) */ };
#define MPICK_SHEET_EXTRA_BTN (MENU_BTN_CLEFT | MENU_BTN_CRIGHT)
#define MPICK_SHEET_HITS (MPICK_HITS + 16)
typedef struct mpick_sheet {
    mpick p;
    int open;
    double t0;
    const char *title;
    const char *extra;                     /* NULL none; else the C-stick's word ("GARAGE") */
    int all;                               /* the "All 41" switch offered (cfg.offered set) */
    int hit_base;
    int own_hints;                         /* the caller shows A Choose, Z All 41, L R Shelf in its own hint row */
    uint32_t hint_btn[8];
    int click;                             /* a click's buttons for the next update */
    int dot_click;                         /* a click on a colour's dot: its number + 1, for the next update */
} mpick_sheet;
void mpick_sheet_open(mpick_sheet *s, const char *title, const garage_build *on, int (*offered)(int), int hit_base,
                      double now);
/* this update's buttons (pressed: new presses; repeat: held, repeating): MPICK_SHEET_STAY; _PICKED (the focused build
 * picked: mpick_focus); _CLOSED (B); _EXTRA (the C-stick); _LOOK (X, Y or a dot: the focused machine's colour) */
int mpick_sheet_update(mpick_sheet *s, double now, uint32_t pressed);
/* drawn over the page: `scrim` the black laid over it first (0 none: the caller's background shows) */
void mpick_sheet_draw(mpick_sheet *s, double now, float appear, float scrim);
/* the pointer: ids of hit_base .. + MPICK_SHEET_HITS; 1 taken */
int mpick_sheet_hover(mpick_sheet *s, int id, int apply, double now);
int mpick_sheet_click(mpick_sheet *s, int id, uint32_t button, double now);
/* the racer's rule for a machine picked: a stock machine keeps the edited setting (and its own look when it is the same
 * machine; another machine comes in its own: "the machines' looks"), every build keeps the racer's TRAIL; garage_set.
 * The build set is returned in *out (NULL: not wanted) */
void mpick_use(const garage_build *pick, garage_build *out);

#endif
