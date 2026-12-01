/* menu_social.h: the chat box (menu_social.c; README.md "The chat box"), the one flat piece over the menu's pages for
 * the chat (the owner, 2026-11-19: "like how WOW or FF14 have a single chat box that you can change channels. The
 * global shout channel and then the local channel, which would in this case be the lobby"; the look picked of three:
 * C, the tower). One log of both channels in the order the lines came, each line its own black tile with its
 * channel's colour as a bar down its left edge and on the name (Lobby green, Global blue). At rest in the bottom right
 * corner the newest tiles show and fade; under the pointer or focused (Tab, a pad's Z) a solid column, older lines by
 * the wheel; typing (Enter) a leaning plate names the channel before the line (Tab, a click on the plate, /g /l /s).
 * A click or right-click on a name: Reply, Mute, View, Hide emblems, Report. Folded: a small mark with a dot for new
 * lines. The tiles are drawn by one function in two sizes (the box's, and a compact one-line size for a feed in a
 * slot: the race's feed later).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MENU_SOCIAL_H
#define MENU_SOCIAL_H
#include <stdint.h>
#include "menu_gx.h"
#include "menu_online.h"
#include "menu_ui.h"

/* ---- the chat box (menu_social.c) ---- */
int ms_typing(void);             /* the chat line has the keys */
void ms_rest_most(int most);     /* each update before ms_update: the page lets at most `most` lines show at rest until the
                                    next update (the Quick Play page: 3); a lower cap holds at once (a page change runs
                                    no ms_update), the lines past it gone at once */
int ms_covers(float x, float y);  /* the box over an EFB point (the page under it takes no pointer there) */
float ms_amount(void);           /* the box focused now, 0..1 (eased): the page's hints step back */
/* each update on the pages the box shows on (`allowed`): 1 when it took this frame's buttons */
int ms_update(double now, uint32_t pressed, uint32_t held, double dt, int allowed);
/* the pointer (EFB pixels) on something of the box's that a click takes (a name, the plate, the fold, the mark) */
int ms_pointer_over(float x, float y);
/* flat, after the pages: the hints (the page's own pairs, NULL none, with the box's added while it is not focused), and
 * the box's share this frame (`mark_a`: 0 where it does not show) */
void ms_draw(double now, float aspect, uint32_t picture_width, const char *const *page_hints, int nhints, float hints_a,
             float mark_a);
/* the box itself, at the very end of the menu's frame, over everything drawn before it (chat-072) */
void ms_draw_top(double now, float aspect, uint32_t picture_width);

/* ---- the race's chat (README.md "The chat box", "In races"): the newest lines over an online race, above the course
 * map, one line each and fading; the keyboard's Enter types there (the keyboard's pad held released meanwhile; every
 * other controller drives on) ---- */
#define MS_RACE_W 470.0f         /* the race's chat zone (1080ths): right edge 81 in from the picture's, over the map */
#define MS_RACE_RIGHT 81.0f
#define MS_RACE_TOP 455.0f
#define MS_RACE_FOOT 627.0f
void ms_race_zone(float W, float out[4]);   /* the zone for a picture W 1080ths wide (x0 y0 x1 y1) */
/* each update while the menu is off: `race` 1 over a race the player sees; 1 while it takes the keys (typing) */
int ms_race_update(double now, int race, uint32_t pressed);
int ms_race_wanted(double now);             /* something to draw over the race now */
void ms_race_draw(double now, float aspect, uint32_t picture_width);
int ms_race_typing(void);                   /* the race's typing line has the keyboard */
extern int ms_race_key_enter;               /* the chat's key is Enter (app_menu.c's CHAT_KEY): the menu's Enter opens
                                               the line too (a script's; the window holds a player's back for the chat) */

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
