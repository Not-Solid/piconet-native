/* menu_lobby.h: the lobby page C (menu_lobby.c) and its course vote D2 (menu_vote.c), flat on menu_ui in 1080ths
 * (README.md "The lobby page C and the course vote D2"). menu_online.c keeps the lobby's data, its acts and the machine
 * choice; these two draw the page and take its input.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_LOBBY_H
#define MENU_LOBBY_H
#include <stdint.h>
#include "menu_ui.h"

/* ---- the page (menu_lobby.c) ---- */
void ml_enter(void);                               /* the lobby page entered (mo_lobby_enter) */
int ml_update(double now, uint32_t pressed, uint32_t held, double dt);   /* MO_STAY, MO_GARAGE (B and Y: menu_online.c) */
void ml_draw(float appear, float aspect, uint32_t picture_width);
int ml_hints(const char *const **pairs);   /* the page's hints now (pairs of button, word): count */
int menu_lobby_drive_may(void);   /* menu.c: X on the column drives the menu's race now ("Driving in the lobby") */
int ml_owns(int id);                               /* a pointer region of the page's, shown now (menu.c hit ids) */
void ml_hover(int id);                             /* the pointer moved onto it: it takes the focus */
void ml_click(int id);                             /* a click on it: its A */

/* the page's reserved places, 1080ths (W the picture's width): Now playing and the chat box's corner. Nothing of the
 * page's is drawn in them, at any aspect from 16:9 up */
#define ML_NP_X0 354.0f
#define ML_NP_X1 754.0f
#define ML_NP_Y1 112.0f
#define ML_CHAT_X0(W) ((W) - 28.0f - 560.0f)
#define ML_CHAT_Y0 470.0f
#define ML_CHAT_Y1 976.0f
/* the column on the left (the mockup's PX0..PX1, PY0..PY1 at 1440 lines, here in 1080ths) */
#define ML_COL_X0 36.0f
#define ML_COL_X1 570.0f
#define ML_COL_Y0 174.0f
#define ML_COL_Y1 1044.0f

/* ---- over a watched race (the menu off, the game's spectator on the lobby's race) ---- */
int ml_watching(void);                             /* the column's watch is on (shown, or its Full view) */
int ml_watch_shown(void);                          /* the column shows over the watched race */
void ml_watch_update(double now, uint32_t pressed, uint32_t held, double dt);   /* menu.c, while the menu is off */
int ml_watch_leaving(void);                        /* 1: B held filled over the watch: the race hands back (app_step.c) */
float ml_watch_hold(void);                         /* B held's hold over the watch, 0..1 (app_pause.c: Esc's tap) */
int ml_watch_leave_take(void);                     /* the page back from it (menu.c menu_show_lobby): 1 leave the lobby */
void ml_watch_draw(float aspect, uint32_t picture_width);   /* menu.c's race overlay */
void mo_watch_frame(double dt);                    /* menu_online.c: its clock and the vote's while the menu stands */

/* ---- the vote (menu_vote.c) ---- */
/* the cards over the race's side (two rows of six: each a course's tile, the course pick's, its name and venue under
 * it) and the focused card's line under them */
void mv_draw(float appear, float aspect, uint32_t picture_width);
/* the vote's pad (left, right in reading order, up, down to the other row, A votes): the buttons it took */
uint32_t mv_update(uint32_t pressed);
int mv_owns(int id);
void mv_hover(int id);
void mv_click(int id);

/* ---- menu_online.c's state the page reads (its own block at its end) ---- */
int mo_panel_now(void);                            /* 0 the roster, 1 the course vote, 2 the machine choice */
int mo_vote_focus(void);
void mo_vote_focus_set(int option);
int mo_vote_drawn_shown(void);                     /* the draw's result shown (the drawn card ringed) */
int mo_vote_draw_lit(void);                        /* the option the draw's run stands on now (-1: none, or landed) */
float mo_vote_draw_landed(void);                   /* 0..1 over 320 ms once the draw's run has landed */
double mo_now(void);
void mo_pointer_peek(float *x, float *y, int *valid, int *held, float *wheel);   /* 1080ths; the wheel's turns since
                                                                                   * the last peek (its own count) */

/* ---- shared drawing pieces (menu_lobby.c) ---- */
uint32_t ml_alpha(uint32_t rgba, float a);
float ml_fit(int face, const char *s, float size, float w);
void ml_caps(const char *s, char *o, int n);
/* the fit rule: s made smaller from size down to least to fit w, then cut with "..." at least (the menu's font has no
 * U+2026): never over its neighbour, never smaller than the still. Its size; the words in out */
float ml_fit_cut(int face, const char *s, float size, float least, float w, char *out, int n);
void ml_chip(float x, float y, float h, const char *word, float size, uint32_t body, uint32_t ink, float a);   /* y: top */
void ml_emblem(uint32_t key, float x, float y, float s, float a);
/* a player's row in every menu list of players (the lobby's column, Quick Play's card): the avatar's column (emb wide,
 * at x; pic: the player's face, ml_face's; 0: left empty, the names stay aligned), then the name fitted to end before x1 (the fit rule: down to 0.8
 * of em, then cut; the words drawn in drawn, n bytes), the player's own over the gold line. No seat number and no box for a free seat: a list holds its players only (the owner, 2026-11-29).
 * Returns the name's width; *nx its left */
/* the face of a player, the one rule (every list of players): their avatar where the server shows avatars, else their
 * machine's emblem; 0 none. Needs menu_online.h's view */
struct menu_online_view;
uint32_t ml_face(const struct menu_online_view *v, uint32_t avatar, int avatar_state, uint32_t emblem);
float ml_name_row(float x, float cy, float x1, float emb, uint32_t pic, const char *name, float em, int me, uint32_t ink,
                  float a, float *nx, char *drawn, int n);
/* the lists' scroll bar, its one place: the shared bar (mui_scroll_draw_bar, native/scrollbars) drawn at the box's
 * right edge (input 0), or the pointer's share the bar leaves (input 1: the wheel over the list, a drag of the list) */
void ml_scroll_bar(mui_scroll *s, int input, float x0, float y0, float x1, float y1, float px, float py, int press,
                   int held, float wheel, double now, float a);

/* ---- the drawn states (the owner, 2026-11-20: "Let the UI speak instead of words"): a seat filled or empty, a pip
 * for ready or chosen, a ring that drains for a timer and fills for a hold. One drawing each, on every lobby page ---- */
/* an arc of a circle, clockwise from the top: the circle's shares from..to (0..1), w wide */
void ml_ring(float cx, float cy, float r, float w, float from, float to, uint32_t rgba);
/* a timer: its track, and the share left (1 full .. 0 run out) draining clockwise away from the top; parts > 0: an
 * estimate, the ring in that many dashes */
void ml_timer(float cx, float cy, float r, float w, float left, int parts, uint32_t track, uint32_t ink);
/* one seat or pip, s across: taken (a disc) or free (a ring); k its ring's strength (a free seat that breathes) */
void ml_pip(float x, float cy, float s, int on, uint32_t ink, uint32_t empty, float k);
/* seats in a row from x: `filled` of `total`, the first free one breathing (now: the menu's clock; < 0 still); its width */
float ml_seats(float x, float cy, float s, float gap, int filled, int total, double now, uint32_t ink, uint32_t empty, float a);
/* a results page's clock over the race (menu.c's race overlay): A's glyph in a ring that drains to the A pressed for
 * the player (app_core_results_clock) */
void ml_results_clock(int left_ms, int total_ms, float aspect, uint32_t picture_width);

#define ML_WELL 0x171917FFu
#define ML_RAISED 0x232623FFu
#define ML_HOVER 0x2F332FFFu
#define ML_OUTLINE 0x3C413CFFu
#define ML_GOLD 0xFFD500FFu
#define ML_WARN 0xFF9F1AFFu
#define ML_LEAN 0.2679f                            /* the plate's lean, tan 15 degrees */
#define ML_K (3.0f / 4.0f)                         /* the mockup's px at 1440 lines to 1080ths */
/* a text size from the stills: the stills (qp-mockups lf.py) size words by their em in pixels; the menu's text size is
 * the face's ascender to descender, em = size x em_per_size (menu_font.c), 1000 / 1574 for every Saira face shipped.
 * ML_EM(e): the menu's size for an em of e 1080ths (the still's px x ML_K). Positions and boxes stay px x ML_K */
#define ML_EM_PER_SIZE 0.6353f
/* the lobby pages' one text scale (the owner, 2026-11-20: "the text is scaled so high that it doesn't leave room. You
 * can make it smaller and give yourself more room for more information"): every word of the Quick Play page, the lobby
 * page and the course vote is the still's size times this (0.8: an em of 33 is 35 px at 1440 lines, 22 px at 896).
 * The pages' titles keep the menu's title size (ML_EM_TITLE): they are the same on every page */
#define ML_TEXT 0.8f
#define ML_EM(e) ((e) * ML_TEXT / ML_EM_PER_SIZE)
#define ML_EM_TITLE(e) ((e) / ML_EM_PER_SIZE)

#endif
