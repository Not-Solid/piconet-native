/* menu_tune.h: the start menu's numbers, tuned live (README.md, "Live tuning"). A plain text file (menu-tune.txt beside
 * the program, or MENU_TUNE=path) holds any of them as "name value..." lines; the program reads it again whenever it
 * changes, and the panel (F1, Dear ImGui) shows the same values as sliders and colour pickers and writes them back.
 * With no file every value is today's constant, so the menu looks exactly as before.
 *
 * menu.c reads its numbers through MT (below) and registers its pages' numbers (menu_tune_float); nothing else of the
 * menu changes. All calls from the drawing's thread.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_TUNE_H
#define MENU_TUNE_H
#include <stdint.h>
#include "sim_os.h"   /* SIM_HOSTCALL: the panel's functions keep the host's convention on Windows */
#ifdef __cplusplus
extern "C" {
#endif

/* the values menu.c reads, as floats (made from the file's numbers in double, so the defaults are bit-equal to the
 * old constants) */
typedef struct menu_tune_values {
    /* shapes */
    float lean;                /* tan(text.lean_deg): the display face's lean */
    float plate_lean;          /* tan(plate.lean_deg): the plate's parallelogram */
    float plate_soft;          /* the plate's soft edge */
    float idle_scale;          /* the size order: the hovered word whole, the others this much */
    float tan_half_hfov;       /* 18 / camera.lens_mm (a 36 mm sensor) */
    float fold_deg;            /* how far a row turns when it folds shut */
    float title_slide;         /* how far the title slides in and out */
    /* motion, seconds */
    float t_hover, t_press, t_enter, t_stagger, t_shut, t_gone, t_open, t_orbit_at, t_orbit, t_open_at, t_title_in,
        t_title;
    /* easing: the cubic-bezier points (x1 y1 x2 y2) and the leaving curve's power */
    float ease_d[4], ease_orbit[4], ease_in_pow;
    /* the press spring: down to sp_low by sp_t1, up to sp_high by sp_t2, back to 1 at the end */
    float sp_t1, sp_dip, sp_t2, sp_low, sp_rise, sp_len2, sp_high, sp_fall, sp_len3;
    /* colours (Direction D's tokens, RRGGBBAA) and the words' dark backing */
    uint32_t white, dim, accent, black;
    float halo;
} menu_tune_values;
extern menu_tune_values MT;

/* A token's tuned colour: TC(MENU_DIM) is the dim grey now (any other value is given back as it is) */
uint32_t menu_tune_colour(uint32_t token);
#define TC(token) menu_tune_colour(token)

/* menu.c's own numbers (its pages): `n` floats at `v` under `name` ("main.camera"), their present values the defaults;
 * lo..hi is the panel's slider range (lo == hi: a drag with no limits). The name is copied. */
void menu_tune_float(const char *name, float *v, int n, float lo, float hi, const char *help);

/* After the registrations (menu_init): the file's place (MENU_TUNE, or menu-tune.txt beside the program), the first
 * read; font_dir is the panel's font (Saira Semi Condensed) */
void menu_tune_start(const char *font_dir);

/* Each frame (the program's loop): the file read again when it changed (looked at every quarter second), the panel's
 * frame when it is open, the panel's edits written back to the file */
void menu_tune_frame(double seconds);

/* The panel's drawing into the game's picture, from menu_overlay (inside its GX passes, before menu_gx_end) */
void menu_tune_draw(void);

/* ---- the panel's input (the program's window, app_window.c) ---- */
int menu_tune_toggle(void);                       /* F1: opens or closes the panel; 1 when it is open now */
int menu_tune_open(void);                         /* 1 while the panel shows */
int menu_tune_wants_keys(void);                   /* 1 while the panel takes the keyboard (typing a value) */
void menu_tune_display(int width, int height);    /* the window's size in pixels (the picture fills it) */
void menu_tune_mouse(float x, float y);           /* the pointer, window pixels */
void menu_tune_button(int button, int down);      /* 0 left, 1 right, 2 middle */
void menu_tune_wheel(float notches);
enum { MENU_TUNE_KEY_TAB = 1, MENU_TUNE_KEY_LEFT, MENU_TUNE_KEY_RIGHT, MENU_TUNE_KEY_UP, MENU_TUNE_KEY_DOWN,
       MENU_TUNE_KEY_HOME, MENU_TUNE_KEY_END, MENU_TUNE_KEY_DELETE, MENU_TUNE_KEY_BACKSPACE, MENU_TUNE_KEY_ENTER,
       MENU_TUNE_KEY_ESCAPE, MENU_TUNE_KEY_CTRL, MENU_TUNE_KEY_SHIFT, MENU_TUNE_KEY_A, MENU_TUNE_KEY_C, MENU_TUNE_KEY_V,
       MENU_TUNE_KEY_X, MENU_TUNE_KEY_Z, MENU_TUNE_KEYS };
void menu_tune_key(int key, int down);
void menu_tune_char(unsigned int codepoint);

/* ---- between menu_tune.c and the panel (menu_tune_panel.cpp, Dear ImGui), plain data only ---- */
enum { MENU_TUNE_NUMBER, MENU_TUNE_COLOUR };
typedef struct menu_tune_entry {
    char name[48];
    const char *help;
    int kind, n;                   /* n numbers (1..4), or a colour (n = 1, RRGGBBAA in v[0]) */
    double v[4], def[4];
    double lo, hi;
    float *f;                      /* menu.c's floats (registered), or NULL (one of MT's) */
    int from_file;                 /* set by the file's last read */
} menu_tune_entry;

typedef struct menu_tune_vtx {
    float x, y, u, v;              /* the display's pixels; the font texture's 0..1 */
    uint32_t rgba;                 /* r g b a from the top byte down */
} menu_tune_vtx;
typedef struct menu_tune_cmd {
    float clip[4];                 /* left, top, right, bottom, the display's pixels */
    uint32_t first, count;         /* into the index list */
} menu_tune_cmd;
typedef struct menu_tune_draw_list {
    int display_w, display_h;
    const menu_tune_vtx *vtx;
    const uint32_t *idx;
    const menu_tune_cmd *cmd;
    int vtx_count, idx_count, cmd_count;
} menu_tune_draw_list;

typedef struct menu_tune_input {
    int display_w, display_h;
    float mouse_x, mouse_y, wheel;
    int buttons[3], presses[3];    /* held now; pressed since the last frame */
    int keys[MENU_TUNE_KEYS], key_presses[MENU_TUNE_KEYS];
    unsigned int chars[16];
    int char_count;
    double seconds;
} menu_tune_input;

/* one call of the panel's (each a single struct pointer: the same registers in every convention) */
typedef struct menu_tune_font_call {
    const char *ttf_path;          /* in: the font file (NULL or missing: Dear ImGui's own) */
    float pixels;                  /* in: its size */
    const unsigned char *alpha;    /* out: the font texture, 8 bits a texel (NULL: none) */
    int w, h;
} menu_tune_font_call;
typedef struct menu_tune_frame_call {
    const menu_tune_input *in;
    menu_tune_entry *entries;      /* edited in place */
    int count;
    const char *status;            /* a line under the title (the file, its last read) */
    int changed;                   /* out: 1 when an entry was edited */
    int ask;                       /* out: 1 reset all to the defaults, 2 write the file now */
    int wants_keys;                /* out: 1 while a value is being typed */
    menu_tune_draw_list out;       /* out: the drawing, valid to the next frame */
} menu_tune_frame_call;
typedef struct menu_tune_panel_fns {
    void (SIM_HOSTCALL *font)(menu_tune_font_call *c);
    void (SIM_HOSTCALL *frame)(menu_tune_frame_call *c);
} menu_tune_panel_fns;

/* The panel's unit hands its functions over (the joined program, app_menu.c, at the menu's start); without it the
 * file works and F1 does nothing */
void menu_tune_set_panel(const menu_tune_panel_fns *fns);
const menu_tune_panel_fns *menu_tune_panel(void);   /* menu_tune_panel.cpp */

/* menu_gx.c's half of the panel's drawing: the font texture (once), the triangles into the EFB (scaled from the
 * display's pixels) */
int menu_gx_panel_font(const unsigned char *alpha, int w, int h);
void menu_gx_panel(const menu_tune_draw_list *l);

#ifdef __cplusplus
}
#endif
#endif
