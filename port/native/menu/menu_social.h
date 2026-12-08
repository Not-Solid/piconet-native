/* menu_social.h: the chat box (menu_social.c; README.md "The chat box"): ONE box, the race's, everywhere it shows (the
 * owner, 2026-12-03: "It's simple, it's a text box with chat. That's all. The one used in races looks good ... the chat
 * box should never disappear/fade away even during transitions. It operates 'on its own clock'"). A fixed zone above
 * the course map's place; the newest lines as one-line tiles, each fading on the box's own clock; Enter opens the line,
 * Enter sends, Esc closes (WoW's, Counter-Strike's); a click on a name: Reply, Mute, View, Hide emblems, Report.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_SOCIAL_H
#define MENU_SOCIAL_H
#include <stdint.h>
#include "menu_gx.h"
#include "menu_online.h"
#include "menu_ui.h"

/* ---- the chat box (menu_social.c) ---- */
#define MS_RACE_W 470.0f         /* the box's zone (1080ths): right edge 81 in from the picture's, over the course map */
#define MS_RACE_RIGHT 81.0f
#define MS_RACE_TOP 455.0f
#define MS_RACE_FOOT 627.0f
void ms_race_zone(float W, float out[4]);   /* the zone for a picture W 1080ths wide (x0 y0 x1 y1) */
/* each frame at the menu's update's start (menu.c menu_update): `menu_on` over the menu's pages (else over a race),
 * `placed` the box belongs there (menu.c chat_page, or a race); `race_pressed` the menu side's buttons over a race. The
 * box's lines, the window's Enter (menu.h menu_chat_key), over a race its line's keys; 1 while it takes the keys */
int ms_frame(int menu_on, int placed, uint32_t race_pressed);
int ms_typing(void);             /* the chat line has the keys */
int ms_race_typing(void);        /* ... over a race (the keyboard's pad reads released; every other controller drives on) */
int ms_covers(float x, float y); /* the box over an EFB point (the page under it takes no pointer there) */
/* each menu update on the box's pages: 1 when it took this frame's buttons (Enter, a pad's Z, the line's keys, a name's
 * menu, the pointer on the box) */
int ms_update(double now, uint32_t pressed, uint32_t held, double dt, int allowed);
/* the pointer (EFB pixels) on something of the box's that a click takes (a name, a row of a name's menu, the jump to
 * the latest) */
int ms_pointer_over(float x, float y);
/* the wheel's turns (+ up) at an EFB point: 1 when the box took them (the pointer over it, lines to scroll: WoW's chat
 * frame); the page then has none of them */
int ms_wheel(float x, float y, float turns);
/* the scroll for the driver's state "chat": the lines kept to scroll (128 at most), the view's foot lines back from the
 * newest, the lines drawn, the jump to the latest shown, the scroll bar shown */
void ms_scroll_said(int *kept, int *back, int *drawn, int *latest, int *bar);
/* flat, after the pages: the page's hints (its own pairs, NULL none), the box's key added ("Chat") */
void ms_draw(double now, float aspect, uint32_t picture_width, const char *const *page_hints, int nhints, float hints_a);
/* the box itself, last of the frame over the pages and over a race (one drawing for both) */
int ms_box_wanted(void);
void ms_box_draw(float aspect, uint32_t picture_width);
/* each frame (app_driver.c, the frame just drawn): the frames the box belonged on the screen, was drawn in and was
 * missing from (the driver's state "chat") */
void ms_frame_said(void);
void ms_frames_counted(unsigned long long *wanted, unsigned long long *drawn, unsigned long long *missed);

/* ---- the tiles, for a feed in a slot (the race's feed later: README.md "The chat box", "A feed in a slot") ---- */
enum { MS_TILES_BOX, MS_TILES_COMPACT };   /* the box's tiles (the name over the words); one line each, shorter */
/* the newest lines' tiles fading by their age, stacked up from the slot's foot against its right edge (`slot`:
 * x0 y0 x1 y1, 1080ths), at most `most`; never a muted player's, never the player's own in COMPACT. The slot is the
 * caller's (a free place, as Now playing finds its own). Returns the height used. */
float ms_feed_draw(const float slot[4], int size, int most, float a, double now);

/* ---- a made-up lobby for tests (menu_social_test.c) ---- */
/* MENU_SOCIAL_TEST=DIR: the view, chat, emblem and act hooks are its own (once): six players clearly made up, the
 * stock emblems DIR/s*.gci */
void ms_test_install(void);

/* ---- menu_online.c's, for the chat box ---- */
/* a line of the one log: both channels, in the order they came */
typedef struct mo_log_line {
    char name[48], id[48];        /* the sender's name and player id ("" not known) */
    char text[1024];
    int ch;                       /* 0 the lobby's, 1 global */
    int own, notice;              /* the player's own line; the server's notice */
    uint32_t order;               /* the link's arrival number */
    uint32_t seq;                 /* this log's own number for it (the box names lines by it: the ring moves) */
} mo_log_line;
int mo_log_count(void);                         /* the lines kept (400 at most) */
const mo_log_line *mo_log_line_at(int i);       /* 0 the oldest kept; NULL past the end */
uint32_t mo_log_added(void);                    /* lines added as new so far (the last ones are the newest) */
void mo_chat_frame(void);                       /* while the menu is off (a race): the view and the new lines taken */
const menu_online_view *mo_view(void);          /* NULL: no link */
menu_gx_image mo_emblem_image(uint32_t key);    /* 0 none (a menu_gx image: host memory) */
void mo_act(int what, const char *arg);         /* MO_ACT_* */
void ml_follow_racer(int seat);                 /* menu_lobby.c: the watched lobby race's view on that racer */
int ml_followed_seat(void);                     /* ... the racer it follows (-1 none: the lobby's race not shown) */
int mo_pointer_take(float *x, float *y, int *valid, float *wheel, int *released, int *right);   /* 1080ths; 1 on a
                                                 fresh left press, *released 1 at its release, *right a right press */
/* a hint row by actions (MENU_BTN_*): its right end at `right`, the glyph and the word each; returns its left */
float mo_hint_row(const unsigned *acts, const char *const *words, int n, float right, float y, float a);
int mo_hint_owns(int id);                       /* a one-button hint's pointer id (the row last drawn) */
uint32_t mo_hint_click(int id);                 /* its button, for a click (0: a hold's, Leave) */
uint32_t mo_hint_held(void);                    /* the hold's button while the pointer is held down on it */
void mo_hint_hover(int id);                     /* the hint hovered while the menu is off (its tone) */

#endif
