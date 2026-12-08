/* menu_ctl.h: Options > CONTROLLERS (menu_ctl.c; README.md "Options > CONTROLLERS"): the ports page (a card a port,
 * hold A to set one up), a controller's page (Kenney's whole-controller shape, Forza's callout lines from each
 * part to its glyph and action, the ACTIONS list with Layout Default / Alternative / Custom, Reset, the live test) and
 * the GameCube controller's page (the game's own controls). The pictures are made by app/tools/mkpads.py
 * (menu/art/pads, menu_pads.inc); the program answers for the ports (app/app_input_ctl.inc over app_input.c).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_CTL_H
#define MENU_CTL_H
#include <stdint.h>
#include "menu_glyph.h"

/* the device kinds: the program decides from one function (app_input_ctl.inc ctl_kind_of) */
enum { MCTL_NONE, MCTL_XBOX, MCTL_PLAYSTATION, MCTL_SWITCH, MCTL_GAMECUBE, MCTL_KEYBOARD, MCTL_GENERIC, MCTL_STEAM,
       MCTL_STEAM2026, MCTL_KINDS };
/* a pad's parts, SDL's gamepad places (a GameCube controller's A south, B west, X east, Y north, Z the right bumper's,
 * L and R the triggers', the C-stick the right stick's) */
enum { MP_SOUTH, MP_EAST, MP_WEST, MP_NORTH, MP_LB, MP_RB, MP_LT, MP_RT, MP_LS, MP_RS, MP_DPAD, MP_START, MP_BACK,
       MP_PARTS };
/* the game's actions as the page lists them (the game's Customize screen's, Side attack one row as the game has it) */
enum { MA_ACCEL, MA_BRAKE, MA_BOOST, MA_SIDE, MA_SPIN, MA_SLIDE_L, MA_SLIDE_R, MA_STEER, MA_CAMERA, MA_PAUSE,
       MA_ACTIONS };
/* the GameCube adapter's state on an adapter port's card */
enum { MCTL_AD_NOT_FOUND, MCTL_AD_NO_DRIVER, MCTL_AD_IN_USE, MCTL_AD_OPEN };
/* the layouts */
enum { MCTL_LAYOUT_DEFAULT, MCTL_LAYOUT_ALTERNATIVE, MCTL_LAYOUT_CUSTOM };

typedef struct menu_ctl_action {
    char gc[24];               /* the GameCube control the player's save gives the action ("A", "Stick", "D-Pad ↑↓") */
    int part;                  /* the pad's part it is on (MP_*), -1 none ("Not used" on the picture) */
    menu_glyph_look glyph;     /* that input's glyph (n 0: none) */
} menu_ctl_action;

typedef struct menu_ctl_port {
    int kind;                  /* MCTL_*: what the port has (MCTL_NONE: off, or a controller port naming no device) */
    int setting;               /* 0 off, 1 a controller (ours), 2 the GameCube adapter, 3 another kind */
    int connected;             /* its device is there */
    char device[96];           /* the device's own name (the system's), "" none */
    int layout;                /* MCTL_LAYOUT_*, -1 none (the adapter, the keyboard, no standard layout) */
    int throttle;              /* the analog accelerator now (0..100), -1 none mapped */
    int chan;                  /* setting 2: the GameCube adapter's port (0..3) it reads; -1 otherwise */
    int adapter_state;         /* setting 2: MCTL_AD_* (app_input.h app_input_adapter_line's states) */
    unsigned adapter_pips;     /* ... open: the adapter's ports with a controller in them (1 << 0..3) */
    uint32_t lit;              /* parts held now: 1 << MP_* */
    menu_ctl_action act[MA_ACTIONS];
    menu_glyph_look part_glyph[MP_PARTS];   /* each part's own glyph (the picture's callouts) */
} menu_ctl_port;

/* the program's side (app_menu.c sets them; NULL: a tool without the program, the page shows the ports off) */
extern int (*menu_ctl_port_of)(int port, menu_ctl_port *out);               /* 0 */
extern int (*menu_ctl_set_layout)(int port, int layout);                    /* Default or Alternative: 0, or -1 */
extern int (*menu_ctl_reset)(int port);                                     /* Default again: 0, or -1 */
extern int (*menu_ctl_free)(int port);                                      /* the port off: 0, or -1 */
/* the capture of an action's input ("Press a button for Boost"): started (0, -1 not possible); its poll each frame: 1
 * set (*swapped the action that gave its input up for it, -1 none), -1 over with nothing set (the time out, the device
 * gone, Esc), 0 waiting (*left the seconds left) */
extern int (*menu_ctl_capture)(int port, int action);
extern int (*menu_ctl_capture_poll)(float *left, int *swapped);
extern void (*menu_ctl_capture_stop)(void);
/* while the ports page shows, each frame, the focused card `port`: an empty card takes a device only on a held A (Enter
 * or Space), its old port off; a card with a device never takes one. Port 1 is never left empty while a higher port has
 * something (that port moves up). *hold: how far the longest press held now has come (0..1, 0 none), *kind its device's
 * kind (MCTL_*). The port a device landed on this frame (the focus goes there), or -1 */
extern int (*menu_ctl_claim)(int port, float *hold, int *kind);
/* the ports page's GameCube adapter choice (Y): the port the adapter's on its next adapter port no other port reads
 * (a port not the adapter's: its own number first); 0, or -1 (none free) */
extern int (*menu_ctl_adapter)(int port);

/* the Advanced page's live look of a port (app_input_int.h app_input_live; its values the Options items of
 * menu.h MENU_OPT_STICK_DEAD_ZONE ..): the main stick read (of its whole, before the dead zones) and as the game gets it,
 * the triggers (0..1) and past Slide at, the analog accelerator (-1 none), the settings the pictures draw */
typedef struct menu_ctl_live {
    float stick_raw[2], stick[2], stick_raw_dist, stick_dist;
    float trigger[2], threshold;
    int trigger_on[2];
    float accel_raw, accel;
    int inner, outer, curve, accel_curve;   /* percent, percent (100 none), 0 Linear 1 Smooth 2 Sharp (-1 none) */
    int rumble, strength;                   /* on, its strength percent (-1: no motor here, or none to set) */
} menu_ctl_live;
extern int (*menu_ctl_live_of)(int port, menu_ctl_live *out);              /* 0, or -1 (no controller of ours) */

/* the keyboard page: each action's keys (a primary and a second key for one GameCube control), the picture's lit keys */
#define MCTL_KEY_ROWS 16
typedef struct menu_ctl_key_row {
    char action[24];           /* "Steer left" */
    char gc[24];               /* the GameCube control ("A", "Stick \xE2\x86\x90") */
    char key[2][24];           /* DInput's key names, "" none; key[0] the whole expression when it is not plain keys */
    menu_glyph_look glyph[2];
    int held;                  /* one of its keys held now */
} menu_ctl_key_row;
typedef struct menu_ctl_keys {
    int n;
    menu_ctl_key_row row[MCTL_KEY_ROWS];
} menu_ctl_keys;
extern int (*menu_ctl_keys_of)(int port, menu_ctl_keys *out);              /* 0, or -1 (not the keyboard) */
/* a key's capture for a row's primary (slot 0) or second key (1); polled by menu_ctl_capture_poll (*swapped: the row
 * that gave its key up for it) */
extern int (*menu_ctl_key_capture)(int port, int row, int slot);
extern int (*menu_ctl_key_clear)(int port, int row, int slot);             /* 0, or -1 */
extern int (*menu_ctl_key_held)(const char *name);                         /* the keyboard's key (DInput's name) held */

/* menu_options.c's CONTROLLER tab: this module's pages */
void mctl_enter(void);
/* back from the game's own controller options: the port's page again */
void mctl_return(void);
/* 1 while one of its pages is open past the ports (the tabs then do not move); 0 the ports page */
int mctl_deep(void);
/* the buttons (pressed, held, the held direction's repeats: MENU_BTN_*): 1 taken; 2 leave Options (B on the ports page) */
int mctl_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat);
/* drawn in the 1080ths frame (menu_options.c's opt_draw, under its tabs) at alpha a, the frame's width `w` */
void mctl_draw(double now, float a, float w);
/* the control line's words (menu_options.c draws it): up to `n` of (MENU_BTN_*, word) */
int mctl_hints(unsigned *btn, const char **word, int n);
/* 1 while a capture takes the controllers */
int mctl_capturing(void);
/* the pointer: the hit ids this module names start at `base` (menu_options.c's range); a click on one (id - base) */
void mctl_set_hit_base(int base);
void mctl_click(int id);
/* the pointer over one of them (id - base): it takes the focus when apply; 1 an item with a focus of its own */
int mctl_hover(int id, int apply);

/* The notes drawn over any page or race (one small plate at the top's middle; over a race under the HUD's top parts:
 * menu.h menu_hud_clear): port 1 taken by another pad in Solo or Practice (app_input.h app_input_take_port1): the
 * PORT 1 chip and that pad's silhouette lighting, for a moment */
void mctl_note_took(int port, int kind);
/* online, over the player's own race: the port whose pad is missing now (-1 none) and that pad's kind (its last): a chip
 * with the port's number and the pad's silhouette struck through, while it is missing */
void mctl_note_missing(int port, int kind);
int mctl_note_wanted(void);
void mctl_note_draw(double now, float aspect, uint32_t picture_width, int race);

/* a device's silhouette (MCTL_* kind; the keyboard's for MCTL_KEYBOARD) fitted into w x h round (cx, cy), in the flat
 * 1080ths (after mui_frame) */
void mctl_silhouette(int kind, float cx, float cy, float w, float h, uint32_t rgba);
/* the state glyphs, drawn (no picture), `s` 1080ths across round (cx, cy): a plug pulled out of its socket, a padlock,
 * a driver's chip crossed out */
void mctl_glyph_unplugged(float cx, float cy, float s, uint32_t rgba);
void mctl_glyph_lock(float cx, float cy, float s, uint32_t rgba);
void mctl_glyph_driver_missing(float cx, float cy, float s, uint32_t rgba);

#endif
