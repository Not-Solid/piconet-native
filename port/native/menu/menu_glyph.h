/* menu_glyph.h: the button glyphs (menu_glyph.c, README.md "Button glyphs and the input display"): a menu action
 * drawn as the button the player presses for it on the device they last touched, through their own mapping.
 *
 *   GameCube (the adapter, an SDL GameCube pad)   m-overlay's button art (A, B, X, Y, Z, Start, the sticks, the D-pad;
 *                                                 L and R Kenney's GameCube triggers: the skin has bars, not buttons)
 *   Xbox, PlayStation, Switch                      Kenney's Input Prompts, by SDL's gamepad type and button labels
 *   keyboard and mouse                             Kenney's keys: the window's own menu keys (Enter, Esc, Q, E ...)
 *
 * The program says which pictures an action is (menu_glyph_look_of, app_input.c: the one input module). The pages call
 * menu_glyph; the vote cards and anything new the same.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_GLYPH_H
#define MENU_GLYPH_H
#include <stdint.h>

/* One glyph: up to three pictures (menu_art.h names) over each other, in the first one's box, each tinted; with none,
 * `text` in a white key (a key or input with no picture of its own). */
typedef struct menu_glyph_look {
    int n;
    const char *art[3];
    uint32_t rgb[3];           /* 0xRRGGBB, times the picture */
    char text[24];
} menu_glyph_look;
/* the program's answer for an action: MENU_BTN_* alone, or MENU_BTN_LEFT|MENU_BTN_RIGHT (the D-pad's sides, one
 * glyph), MENU_BTN_UP|MENU_BTN_DOWN, MENU_BTN_CLEFT|MENU_BTN_CRIGHT (the C-stick across), MENU_GLYPH_STICK (the main
 * stick across). NULL (a tool without the program): every glyph its letter. */
extern void (*menu_glyph_look_of)(unsigned action, menu_glyph_look *out);
/* a count that changes whenever the glyphs would (the device touched, its mapping): for a page that keeps sizes */
extern unsigned (*menu_glyph_generation)(void);

/* Sizes: a glyph is sized from its label's cap height (`cap`: menu_label_cap of the label's face and text size): the
 * button's visible shape (its picture's covered box, the pictures' own transparent margins trimmed at the build) about
 * 2.2 times the cap height, so the letter on a prompt is as tall as the label's capitals (Xbox accessibility guidelines:
 * text inside glyphs meets the text's own size), each set's shapes by their optical weight (menu_glyph.c optical: a
 * round button a touch taller than a square key, a wide shoulder lower; the GameCube's A 2.2 and B 1.87, the pad's own
 * big A and smaller B), its middle on the words' middle (y), and the label menu_button_glyph_gap after it. */
float menu_label_cap(int face, float text_size);   /* MENU_UI or MENU_DISPLAY at that text size: its cap height */
float menu_button_glyph_gap(float cap);            /* the space between a glyph and its label */

/* The glyph of an action in the flat 1080ths (mui_frame's, menu_ui.h): its left at x, its middle on y, for a label of
 * cap height `cap`, at alpha a (0..1); returns its width. MENU_BTN_L|MENU_BTN_R is the two side by side. In the
 * picture's pass only (as shapes: not in the words' backing mask). */
float menu_button_glyph(unsigned action, float x, float y, float cap, float a);
float menu_button_glyph_width(unsigned action, float cap);
/* the action a GameCube button's name stands for ("A", "B", "X", "Y", "Z", "START", "L", "R", "L R", "D-Pad", "C"),
 * for pages that name their hints by the GameCube's letters; 0 none */
unsigned menu_button_action_of(const char *gc_name);
/* a hint's key in the driver's tree (menu_tree.h), by its action, never its words: "a" "b" "x" "y" "z" "start" "l" "r"
 * "lr" "updown" "leftright" "dpad" ... (an action of several buttons not named here: "btn" and its bits in hex) */
const char *menu_hint_key(unsigned action);
/* the glyph an action draws now, in words for the driver's tree (a hint's value): its first picture's name without its
 * folder ("keyboard_space", "xbox_button_color_a") or the text in its key ("A"); "" none (chat-0731) */
const char *menu_glyph_said(unsigned action);
/* 1 while the glyphs are the keyboard's keys (the device last touched): pages whose keys differ by device */
int menu_glyphs_keyboard(void);
/* a look given whole (not an action's: Options > CONTROLLERS' mapped inputs), drawn and measured as above */
float menu_glyph_look_draw(const menu_glyph_look *g, float x, float y, float cap, float a);
float menu_glyph_look_width(const menu_glyph_look *g, float cap);
/* the same in a page's own 3D plane (mui_plane_set's: y up, the glyph's middle on y) */
float menu_button_glyph_plane(unsigned action, float x, float y, float cap, float a);

#endif
