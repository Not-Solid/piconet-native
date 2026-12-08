/* menu_pause.h: our pause menu over a Solo race or a practice (menu_pause.c; README.md "The pause menu"). The race
 * stands the core's way (a practice paused: the picture of one moment, every presentation of it running) and this
 * draws over it: CONTINUE, RETRY, REWIND, MUSIC (On / Off), QUIT (the game's own pause offers Continue, Retry, Settings and Quit in a
 * race: flags 0x2029 of fn_1_2EBB8; Settings is left out, see the README) and the rewind's timeline along the bottom.
 * Pad, keyboard and mouse: the pointer goes through the menu's shared hit test (menu.c menu_pointer_at, menu_hover,
 * menu_click), as every page's does.
 *
 * The program side (app/app_pause.c) owns the race: it opens and closes this, hands it the practice's moments each
 * frame and acts on what it answers (the core's seek and resume). This unit draws and reads the buttons only.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_PAUSE_H
#define MENU_PAUSE_H
#include <stdint.h>

/* the practice as the program reads it (app_core.h app_core_practice), once a frame */
typedef struct mpz_view {
    uint32_t first, front;  /* the rewind's reach: the earliest moment and the newest (the race's present) */
    uint32_t shown;         /* the moment on screen */
    float shown_s;          /* the race clock at that moment, seconds (the HUD's time; 0 before GO) */
    uint32_t figure;        /* the resume's countdown: 3, 2, 1 (0: none) */
    int can_save;           /* the C-stick's up saves and down loads here (the drive, a practice whose words save) */
    int save_on;            /* a save is set ... */
    float save_along;       /* ... this far along the bar (0..1) */
    uint32_t save_at;       /* ... at this place on it (as first, front: a new save is a new place) */
    const char *stats;      /* the race's stat pack by its name ("GX Unleashed", "Stock"): one plain line; NULL or "" none */
    const char *retry_off;  /* RETRY cannot be taken, and why (one plain line under the rows; A on it keeps the menu up);
                               NULL or "" it can */
    int pad_shown;          /* the menu opened because the player's pad dropped (app_pause.c): its port's pad drawn */
    int pad_kind;           /* ... that pad's kind (menu_ctl.h MCTL_*) */
    int pad_out;            /* ... missing now: dimmed, an unplugged-cable glyph; 0: back, lit */
    int pad_port;           /* ... its port (0..3) */
    int live;               /* a race of the lobby (app_pause.c): it never stands, so the menu is CONTINUE, MUSIC and LEAVE
                               RACE only (MPZ_CONTINUE, MPZ_MUSIC_*, MPZ_QUIT), no timeline; the race goes on beneath it */
    int music;              /* Music On / Off now (app/app_music.h app_music_on): MUSIC's value */
} mpz_view;

/* the answers: the menu closes on CONTINUE, RETRY and QUIT; MUSIC's (Off or On asked) leave it up */
enum { MPZ_NONE, MPZ_CONTINUE, MPZ_RETRY, MPZ_QUIT, MPZ_MUSIC_OFF, MPZ_MUSIC_ON };
/* the rows by their ids (mpz_choose_row; a race of the lobby shows CONTINUE, MUSIC and QUIT as LEAVE RACE) */
enum { MPZ_ROW_CONTINUE, MPZ_ROW_RETRY, MPZ_ROW_REWIND, MPZ_ROW_MUSIC, MPZ_ROW_QUIT };

void mpz_open(double now, const mpz_view *v, uint32_t held);   /* `held`: the buttons held now (not taken as presses) */
void mpz_close(double now);
void mpz_keep(double now);        /* QUIT taken, the way back a scene load: kept up as it is, taking nothing, until mpz_close */
int mpz_open_now(void);
int mpz_shown(double now);       /* drawn now: open, closing, or the resume's countdown */
double mpz_now(void);            /* its clock (the program's, mpz_update's: the menu's own stands while it is off) */
/* each frame while a practice runs: its moments (for the drawing too) and, while open, the buttons held (MENU_BTN_*)
 * and the clicks taken; the answer (MPZ_*, the menu closing on any) and *seek, the moment the timeline asks for (-1:
 * none this frame). */
int mpz_update(double now, uint32_t held, const mpz_view *v, double *seek);
/* the pointer (EFB pixels), menu.c's: the item under it (>= 0, or -1) and its look (1 an item, 2 the bar: a drag) */
int mpz_pointer_at(float x, float y, int valid, int *look);
int mpz_owns(int item);
int mpz_focusable(int item);
void mpz_hover(int item);                       /* the pointer moved onto it: a row takes the focus */
void mpz_click(int item, uint32_t button);      /* taken by the next mpz_update */
void mpz_pointer(float x, float y, int valid, int held);   /* the bar's drag while held */
/* tests (app_pause.c's script): the timeline's moment, asked at the next update; a row chosen by its id (MPZ_ROW_*; a
 * row the menu does not show: none) */
void mpz_set_pos(double step);
void mpz_choose_row(int row);
/* flat, fixed to the view, over the race (menu.c menu_overlay while the menu itself is off) */
void mpz_draw(double now, float aspect, uint32_t picture_width);
/* The C-stick's rewind (the demo driven, every Practice: README.md "Rewinding with the C-stick"), flat over the race:
 * Practice's timeline while the picture stands (`standing`), its resume's figure, and at rest the hint "C-Stick ◀ Rewind" at alpha
 * hint_a, with "C-Stick ▲ Save" and "C-Stick ▼ Load" when v->can_save (README.md "Save states in the drive"), then
 * "◀ ▶ Course" when `course` (the menu drive's D-pad: menu.c "The D-pad's course"). v: the rewind as the
 * program reads it (NULL: none yet: the hint alone). Drawn twice as the pause menu is (the words' backing's mask first). */
/* (render1-vk173) `back`: START's word, the drive's way back (NULL none), at alpha `back_a`: every drive's (menu.c) */
void mpz_draw_drive(double now, float aspect, uint32_t picture_width, const mpz_view *v, int standing, float hint_a, int course,
                    const char *back, float back_a);
/* its pointer while it stands, as a replay's bar's (menu.c's pointer layer routes it while mpz_drive_hits): the
 * timeline grabbed and dragged (a place on it asked), "A Resume" clicked, the L and R glyphs (a frame back or on), the
 * wheel over them; mpz_drive_asked hands what was asked over once (menu.c: to the core's practice seek and resume) */
int mpz_drive_hits(void);
int mpz_drive_owns(int item);
int mpz_drive_pointer_at(float x, float y, int valid, int *look);
void mpz_drive_hover(int item, int shown);
void mpz_drive_click(int item, uint32_t button);
void mpz_drive_pointer(float x, float y, int valid, int held);
int mpz_drive_asked(double *seek, int *resume, int *step);

#endif
