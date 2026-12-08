/* menu_coursepick.h: the course picker, the one way a course is chosen in the menu (menu_coursepick.c; README.md "The
 * course picker"). The courses as cards, a line a venue (its word at the left, its courses' tracks in 3D in leaning
 * frames after it: menu_trackmap.c), an optional Shuffle card first; the pad moves along the cards and up and down to
 * the nearest card of the next line, A confirms the one looked at, the chosen one stands on the green plate.
 *
 * Two ways to use it:
 *   - As the piece over a page (menu_picker.c, mpk_open_with): a caller gives a cpk_spec (the courses, music or not,
 *     what confirming does, the background, the hints) and menu.c gives the piece the buttons, the pointer and its
 *     drawing while it is open. Course & Music (Y on the main page) is this piece with music in it; Practice's and
 *     RACE's Course rows open it without music.
 *   - As a part inside a page of its own (cpk_grid below): the page owns a cpk_grid, gives it the buttons and the
 *     pointer, and draws it into a band of its own.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_COURSEPICK_H
#define MENU_COURSEPICK_H
#include <stdint.h>
#include "menu_ui.h"

#define CPK_SHUFFLE 0u        /* the Shuffle card's course */
#define CPK_COURSES_MAX 128

enum { CPK_LIVE, CPK_NONE };  /* the background: the live race goes on under it, or a black ground (nothing to show) */

/* What a caller gives the piece (mpk_open_with). The strings and the list are copied at the opening. */
typedef struct cpk_spec {
    const uint32_t *courses;  /* the courses offered, in this order (a mode's, a lobby's; custom courses later), by the
                               * game's stage number; NULL: every course (Quick Play's, then the story's) */
    int n;
    int shuffle;              /* a Shuffle card first (CPK_SHUFFLE) */
    uint32_t chosen;          /* the course on the green plate, where the focus starts */
    int music;                /* 1: Course & Music's MUSIC and COURSE MUSIC tabs beside COURSE (L and R) and its Now
                               * playing strip; 0: the courses alone under the title */
    int backdrop;             /* CPK_LIVE or CPK_NONE */
    const char *title;        /* the word on the title plate when music is 0 ("COURSE") */
    const char *confirm_word; /* A's hint on a card ("Race here", "Choose") */
    const char *back_word;    /* B's hint ("Close", "Back") */
    /* A (or a click) on a card: what confirming does (switch the demo race, set a page's row, vote); 1 closes the piece */
    int (*confirm)(void *user, uint32_t course);
    void *user;
    const char *who;          /* the log's name of the caller ("Practice") */
} cpk_spec;

/* ---- the part itself: the cards in a band ---- */
typedef struct cpk_grid {
    int hit0;                 /* its hit regions: hit0 + a card (CPK_COURSES_MAX + 1 ids) */
    int cols;                 /* cards a line */
    uint32_t chosen;
    int cells, lines;
    uint32_t cell_course[CPK_COURSES_MAX + 1];
    int cell_line[CPK_COURSES_MAX + 1], cell_col[CPK_COURSES_MAX + 1];
    char line_word[CPK_COURSES_MAX + 1][32];
    float line_top[CPK_COURSES_MAX + 2];
    int cell;                 /* the card looked at */
    double focus_t;
    mui_scroll sc;
    float view;               /* the band's height (1080ths) */
} cpk_grid;

/* the band it draws in (1080ths) and the piece's fold: what m2_group does to the flat draws, for the pictures it draws
 * itself (fold_x0, fold, fold_a: as m2_group's x0, f, a) */
typedef struct cpk_band {
    float x0, y0, x1, y1;
    float a;                  /* the cards' strength */
    float fold_x0, fold, fold_a;
} cpk_band;

/* hit0: the first of its hit ids; width: the band's width (the cards a line follow from it) */
void cpk_grid_init(cpk_grid *g, int hit0, float width);
/* the cards of these courses (NULL: every course), Shuffle first when asked, `chosen` on the green plate and in view,
 * the focus on it; view: the band's height */
void cpk_grid_set(cpk_grid *g, const uint32_t *courses, int n, int shuffle, uint32_t chosen, float view, double now);
void cpk_grid_choose(cpk_grid *g, uint32_t chosen);   /* the green plate on another course */
/* the buttons pressed this update: Up, Down, Left and Right move the focus; 1 when A was pressed on a card (*course) */
int cpk_grid_input(cpk_grid *g, uint32_t pressed, double now, uint32_t *course);
int cpk_grid_owns(const cpk_grid *g, int item);
/* the pointer over a card: 1 (it takes the focus with apply); a click on one: its focus and 1 with *course */
int cpk_grid_hover(cpk_grid *g, int item, int apply, double now);
int cpk_grid_click(cpk_grid *g, int item, double now, uint32_t *course);
void cpk_grid_wheel(cpk_grid *g, float turns);
void cpk_grid_update(cpk_grid *g, double dt);          /* the scroll's glide */
float cpk_grid_content_h(const cpk_grid *g);
uint32_t cpk_grid_focused(const cpk_grid *g);
/* drawn flat in the menu's drawing (menu_2d.h), only the lines in view, everything cut to the band */
void cpk_grid_draw(cpk_grid *g, const cpk_band *b, double now);

/* ---- a course's tile: THE one drawing of "a course" wherever one is chosen (the picker's cards above; the lobby's
 * course vote, menu_vote.c). The leaning frame (the plate's lean) holding the course's track in 3D from its own course
 * file (menu_trackmap.c), the disc's picture of its venue where it has none, or the ground alone; a word over it in
 * the display face (Shuffle's, Random's "?"); the white ring as the card is looked at (its track white, turning).
 * Drawn flat in the menu's drawing (menu_2d.h's frame: m2_frame or the picker's group), cut to the band b (its fold
 * as cpk_band says) ---- */
#define CPK_TILE_NONE 0xFFFFFFFFu   /* no course to show (Random before its draw): the ground alone, its word over it */
typedef struct cpk_tile {
    uint32_t course;      /* the game's stage number; CPK_SHUFFLE: what races now; CPK_TILE_NONE */
    float x, y0, y1, w;   /* the frame: its foot's left end, its top and foot, its width along the foot (1080ths; the
                           * lean puts its top (y1 - y0) x MT.plate_lean to the right) */
    float a;              /* its strength */
    float lit;            /* 0..1: looked at (the ring, the track white and turning past 0.5); eased by the caller */
    float rim;            /* the ring's strength when not looked at (0: none) */
    const char *word;     /* a word over it (NULL: none) */
    float word_size;
} cpk_tile;
void cpk_tile_draw(const cpk_tile *t, const cpk_band *b, double now);

/* every course: Quick Play's (the demo's list in its order) and the story's */
int cpk_all_courses(uint32_t *out, int max);
/* a leaning parallelogram (the plate's lean): its lower left at (x, y1), w across */
void cpk_lean_quad(float x, float y0, float y1, float w, uint32_t c);

#endif
