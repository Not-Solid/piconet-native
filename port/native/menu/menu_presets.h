/* menu_presets.h: presets (README.md "Presets"): a named set of a page's settings (the mode it names, the mode's values,
 * the page's own settings) saved, loaded and deleted. One shared element for every page that has them (the custom
 * lobby's create face and Edit rules, Practice):
 *   - the PRESET row at the head of the page's left panel, above the modes (mps_head_draw): its value "Default" (the
 *     page's settings equal its defaults), a preset's name (they equal that preset) or "Custom" (they equal none), as
 *     the page's source works it out; the pointer's (a click opens the sheet), never the stick's;
 *   - pad Y (or its key) opens the sheet from anywhere on the page ("Presets" on the controls line);
 *   - the PRESETS sheet in the settings' place (mps_draw, mps_update, the pointer's calls): "Default" first, then the
 *     saved presets by name, each with the mode it names (and "Changed" or "Missing"); A loads, X saves (a name typed
 *     in a field: the keyboard or the pads' on-screen keyboard), Y held deletes (menu_ui.h mui_hold), B closes.
 * The page fills an mps_source: the rows, which one its settings equal now, and the acts (load, save, delete).
 * MENU_PRESETS_TEST=1: a made-up list per page (mps_test_source), nothing stored.
 *
 * Space: the picture's 1080ths (menu_2d.h), between the page's m2_frame and the end of its drawing.
 * Pointer ids: 0xB000-0xB1FF (README.md "Pointer item ranges").
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_PRESETS_H
#define MENU_PRESETS_H
#include <stddef.h>
#include <stdint.h>
#include "menu_ui.h"

#define MPS_MAX 256
#define MPS_NAME_MAX 32               /* a preset's name, characters (UTF-16 units, as the fields count) */
#define MPS_HEAD_H 132.0f             /* the head's height: PRESET, its row, the hairline under it (1080ths) */

/* the pointer's ids */
enum {
    MPS_HIT_ROW = 0xB000,             /* the PRESET row at the head of a left panel */
    MPS_HIT_SAVE = 0xB001,
    MPS_HIT_DONE = 0xB002,
    MPS_HIT_FIELD = 0xB003,
    MPS_HIT_PANEL = 0xB004,           /* the sheet's ground (the wheel) */
    MPS_HIT_HINT = 0xB010,            /* + slot (the controls line while the sheet shows) */
    MPS_HIT_LIST = 0xB100,            /* + a row of the sheet's list (MPS_MAX) */
    MPS_HIT_END = 0xB200
};

/* a row of the list: row 0 is Default (name "Default", mode the page's default mode) */
enum { MPS_OK, MPS_CHANGED, MPS_MISSING };
typedef struct mps_row {
    char name[96];                    /* "Friday Knockout" */
    char mode[96];                    /* the mode it names, as shown ("Knockout", "Tick Tally") */
    int state;                        /* MPS_OK; MPS_CHANGED: one of YOURS whose file is no longer the one saved;
                                         MPS_MISSING: its mode is not here (the file gone, or a lobby's official mode
                                         this server does not offer): it cannot load */
} mps_row;

/* the page's side */
typedef struct mps_source {
    void *user;
    int (*count)(void *user);                         /* the rows, Default in */
    int (*row)(void *user, int i, mps_row *out);      /* 1, 0 none */
    int (*current)(void *user);                       /* the row the page's settings equal now (0 Default), -1 none */
    void (*load)(void *user, int i);                  /* lay row i's mode, values and settings on the page */
    int (*save)(void *user, const char *name);        /* the page's settings now under `name` (the same name: replaced);
                                                         1 saved, 0 not (the name field stays open) */
    void (*remove)(void *user, int i);                /* row i (1..) deleted */
} mps_source;

/* the PRESET row at the head of a left panel, in the list box x0..x1 from y0 (as menu_modepick.h's mmp_draw_list:
 * the panel is x0 - 20 .. x1 + 20), folded by `fold` at alpha a. focus: 0 none, 1 the focus (the Raised slab and the
 * green tick, as a mode's row), 2 quieter (the sheet it opened shows). Returns its height (MPS_HEAD_H). */
float mps_head_draw(const mps_source *s, float x0, float y0, float x1, float fold, float a, int focus);

/* the sheet */
enum { MPS_STAY, MPS_CLOSED, MPS_LOADED };
typedef struct mps_sheet {
    int open;
    double now, opened_at;
    int n;                            /* the rows at the last read */
    int focus;
    float f_from, f_to, top_from, top_to;
    double t_f, t_top;
    float view;                       /* the list's height (the last drawing's) */
    mui_bar bar;
    int typing;                       /* Save: the name field in the first row's place */
    mui_field field;
    mui_osk osk;
    mui_hold hold;                    /* Y held deletes */
    int y_held;
    float px, py;                     /* the pointer (EFB pixels) */
    int pvalid, pheld, pwas;
    int click;
    uint32_t click_btn;
    uint32_t hint_btn[6];
} mps_sheet;

void mps_open(mps_sheet *k, const mps_source *s, double now);   /* the focus on the row in use (else Default) */
void mps_close(mps_sheet *k);
/* each update while open: the buttons; MPS_CLOSED (B, Done), MPS_LOADED (a row loaded: closed too), else MPS_STAY */
int mps_update(mps_sheet *k, const mps_source *s, double now, uint32_t pressed, uint32_t held, uint32_t repeat);
/* the sheet in the box (1080ths: its own panel), folded toward x0 by `fold` at alpha a */
void mps_draw(mps_sheet *k, const mps_source *s, float x0, float y0, float x1, float y1, float fold, float a);
/* the controls line in the page's place (the bottom, from the left) while the sheet shows */
void mps_draw_controls(mps_sheet *k, const mps_source *s, float a);
/* the pointer: the sheet's ids (MPS_HIT_ROW is the page's), a hover's focus, a click (taken at the next update), the
 * pointer each frame (EFB pixels: the field, the keyboard, a hold on Y's hint) */
int mps_owns(int id);
int mps_hover(mps_sheet *k, int id, int apply);
void mps_click(mps_sheet *k, int id, uint32_t button);
void mps_pointer(mps_sheet *k, float x, float y, int valid, int held);

/* ---- the presets' store and the pages' bodies: the program's (app/app_presets.cpp, app_modes.cpp, net_lobby.cpp),
 * hooks set by app_menu.c; NULL: no store (the pages then show Default alone and Save does nothing) ----
 * A preset is a small file in the user files' Presets folder (app_paths.h APP_PATH_PRESETS: Documents\Piconet\Presets),
 * a folder per page (Lobby, Practice), NAME.fzpreset: one JSON object {"piconetPreset":1,"page":"lobby"|"practice",
 * "name":"Friday Knockout","body":{...}}. The body is the page's own (the link's for a lobby: menu_online.h
 * menu_online_preset; Practice's: menu_practice_preset below): one JSON object on one line whose first members are
 * "mode" (the mode's name), "modeFile" (one of YOURS: the file's name in the Modes folder; left out otherwise) and
 * "modeHash" (the compiled mode's hash), written in a fixed order so that two equal sets of settings are equal
 * strings. The folder is read on the store's worker (never in a frame); the list the menu sees changes only between
 * frames, and menu_presets_rev says when. */
enum { MENU_PRESETS_LOBBY, MENU_PRESETS_PRACTICE, MENU_PRESETS_PAGES };
#define MENU_PRESET_BODY_MAX 8192     /* a body with its 0 */
typedef struct menu_preset {
    char name[96];                    /* as saved (MPS_NAME_MAX characters at most) */
    char mode[96];                    /* the body's "mode" */
    char mode_file[104];              /* ... "modeFile" ("" none) */
    char mode_hash[72];               /* ... "modeHash" ("" none) */
    const char *body;                 /* the body, the store's own until the next frame */
} menu_preset;
extern void (*menu_presets_scan)(int page);                       /* read the page's folder again (the page opened) */
extern uint32_t (*menu_presets_rev)(int page);                    /* moved on with every change of the page's list */
extern int (*menu_presets_count)(int page);                       /* the saved presets, by name (Default is not one) */
extern int (*menu_presets_get)(int page, int i, menu_preset *out);   /* 1, 0 none */
/* `body` under `name` (the same name, whatever its case: that preset replaced); the list has it at once, its file is
 * written on the worker. 0: not a name a file can have, or the store is full (MPS_MAX - 1 a page) */
extern int (*menu_presets_save)(int page, const char *name, const char *body);
extern void (*menu_presets_remove)(int page, int i);              /* preset i's file deleted, the list without it at once */
/* Practice's body: the mode i of the program's list (menu_modes_*) with its values by parameter name, its CPU racers
 * and `course`, as above; the bytes written without the 0, 0 none */
extern int (*menu_practice_preset)(int mode, uint32_t course, char *out, int bytes);
/* ... Practice's Default: the race with no mode on its defaults, on `course` (the course is not a difference) */
extern int (*menu_practice_preset_default)(uint32_t course, char *out, int bytes);
/* ... a body laid on Practice: the mode it names found (one of YOURS by its file's name, else by name), its values set
 * by parameter name (a name the mode no longer has is dropped, a value out of range brought into range); 1 and the
 * mode's place and the course for the page to take (*course left alone when the body's is not one the mode races);
 * 0: the mode is not here, nothing changed */
extern int (*menu_practice_preset_apply)(const char *body, int *mode, uint32_t *course);
/* 1: a mode name no longer in the list that a preset still loads as another (app_modes.h: the track shuffle's, removed in
 * 0.7.2, as the race with no mode) */
extern int (*menu_practice_preset_gone)(const char *mode);
/* a lobby's Default (the link's): the body of a new lobby's editor on this server (its first official mode on its
 * defaults, Quick Play's rules); loaded as any body, by MO_ACT_PRESET_LOAD. 0 none (no list from the server yet) */
extern int (*menu_online_preset_default)(char *out, int bytes);

/* ---- a page's presets from the store (the hooks above): the source a page hands the row and the sheet ----
 * The page gives its side (mps_page) and, each frame, a key that moves whenever its settings may have changed; the
 * rows (Default, then the store's by name, each with its state) and the one the settings equal are worked out again
 * only when that key or the store's rev moved (or mps_store_dirty), never every frame. Without the store's hooks the
 * list is Default alone and Save does nothing. */
typedef struct mps_page {
    int page;                                                  /* MENU_PRESETS_LOBBY, MENU_PRESETS_PRACTICE */
    void *user;
    int (*body)(void *user, char *out, int bytes);             /* the page's settings now as a body (0 none) */
    int (*default_body)(void *user, char *out, int bytes);     /* the page's Default (0 none) */
    const char *(*default_mode)(void *user);                   /* Default's mode when its body names none */
    int (*state)(void *user, const menu_preset *p);            /* MPS_OK, MPS_CHANGED, MPS_MISSING */
    void (*load)(void *user, const char *body, const menu_preset *p);   /* a body laid on the page (p NULL: Default) */
} mps_page;
typedef struct mps_store {
    mps_page pg;
    mps_source src;
    int ready, dirty;
    uint32_t key, rev;
    int n, cur, said;                 /* said: the cur the log last said (-2 none) */
    mps_row row[MPS_MAX];
    char now[MENU_PRESET_BODY_MAX], def[MENU_PRESET_BODY_MAX];   /* the page's body now, its Default's */
} mps_store;
const mps_source *mps_store_init(mps_store *s, const mps_page *pg);
void mps_store_open(mps_store *s);                 /* the page opened: its folder read again, everything worked out again */
void mps_store_frame(mps_store *s, uint32_t key);  /* each frame (and before the sheet or the row is read) */
void mps_store_dirty(mps_store *s);                /* worked out again at the next mps_store_frame (a list it reads changed) */
/* a preset that names one of YOURS (its "modeFile"): MPS_OK the file is in the program's list (menu_modes_row .file)
 * with the hash saved, MPS_CHANGED with another, MPS_MISSING not there; path (n bytes, may be NULL) the file's path */
int mps_file_state(const char *file, const char *hash, char *path, size_t n);
/* a body's string member ("mode", "modeHash", ...) at its top level: 1 and its text, 0 none */
int mps_body_text(const char *body, const char *name, char *out, size_t n);

/* MENU_PRESETS_TEST=1: a made-up list for a page (its Default's mode named), in memory only; NULL without the switch */
enum { MPS_TEST_LOBBY, MPS_TEST_PRACTICE };
const mps_source *mps_test_source(int page, const char *default_mode);

#endif
