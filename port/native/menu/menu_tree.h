/* menu_tree.h: the interface's tree for the driver (port/native/driver/PROTOCOL.md "The tree", handbook/driver.md "The
 * tree"): what the frame just drawn shows, as nodes a test finds by id or by role and label, and the tree's conditions
 * of `wait`. menu_tree.c.
 *
 * The collection: the code that draws says what it drew, beside the draw (a read-only observer: it never changes what
 * is drawn, what the pointer finds or what a page decides). Every call below is a macro that tests menu_tree_on first,
 * so with no driver a call site is one predictable branch and none of its arguments is evaluated (a key formatted with
 * mt_k, a label built for the tree: build it inside the call's arguments or under `if (MT_ON)`).
 *
 *   mt_page(ID, CHANGING)        the tree's page (menu.c, once a drawing: M.page's id; CHANGING a change under way)
 *   mt_push(KEY, ROLE, LABEL, HIT, IS) ... mt_pop()
 *                                a container (a page, dialog, panel, list, tab, card); the nodes said until mt_pop are
 *                                its children
 *   mt_node(KEY, ROLE, LABEL, HIT, IS, VALUE)
 *                                a leaf
 *   mt_rect(X0, Y0, X1, Y1)      the last node's rect, in the space loaded now (as menu_gx_hit_rect: EFB pixels in 2D,
 *                                the loaded plane in 3D), through the scissor; mt_rect_efb(BOX) in EFB pixels
 *   mt_claim(HIT)                the last node also stands for that hit region (a row's arrows, its segments): it is
 *                                no longer unnamed
 *   mt_list(COUNT, FIRST)        the open container (a list): all its rows and the first drawn
 *   mt_value(V), mt_is(IS)       the last node's value, more states
 *   mt_k(FMT, ...)               a key formatted into the frame's strings (only inside a call's arguments)
 *   mt_away() ... mt_home()      the nodes between go to the root (a piece over every page drawn from inside one:
 *                                the chat box), then the containers open before are open again
 *   mt_hush(1) ... mt_hush(0)    the calls between say nothing: a part drawn folded away (nothing of it shows, no hit
 *                                region of it is made); the pair holds whole containers
 *
 * Ids. A node's id is its container's id, '/', its KEY: `options/display/vrr`. A KEY is lower case [a-z0-9_.-], never
 * a label a player reads: a setting's key, a row's enum name, a list item's own stable key (a seat's number, a chat
 * line's sequence number, a lobby's id). Unique in a frame: a second node with an id already said becomes a node of
 * role "error" (said once in the log). A node's rect is its mt_rect, else the union of its HIT's regions (and of the
 * hits it claims), else (a container) the union of its children's; a node with none of these has no rect.
 * Hit regions no node names are nodes of role "unnamed" (a page not yet covered). Only the drawing's real pass counts
 * (the backing's mask pass says nothing).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_TREE_H
#define MENU_TREE_H
#include <stdint.h>

#include "app_driver_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 1 while a driver is attached (app_driver.c sets it after the handshake), else 0 */
extern int menu_tree_on;
#define MT_ON __builtin_expect(menu_tree_on != 0, 0)

/* roles (PROTOCOL.md "The tree") */
enum {
    MT_PAGE, MT_DIALOG, MT_PANEL, MT_TAB, MT_LIST, MT_ITEM, MT_ROW, MT_BUTTON, MT_SWITCH, MT_CHOICE, MT_STEPPER,
    MT_SLIDER, MT_RANGE, MT_FIELD, MT_SLOT, MT_PIP, MT_CARD, MT_TEXT, MT_IMAGE, MT_METER, MT_HUD, MT_ROLES
};
/* states (`is`) */
enum { MT_FOCUSED = 1, MT_SELECTED = 2, MT_CHECKED = 4, MT_DISABLED = 8, MT_OPEN = 16, MT_EDITING = 32, MT_BUSY = 64 };
/* a state bit when C is true (IS arguments: MT_IF(focused, MT_FOCUSED) | MT_IF(on, MT_CHECKED)) */
#define MT_IF(c, bit) ((c) ? (unsigned)(bit) : 0u)

/* ---- the collection (the drawing's calls; the game's thread) ---- */
void mt_page_(const char *page, int changing);
int mt_push_(const char *key, int role, const char *label, int hit, unsigned is);
void mt_pop_(void);
int mt_node_(const char *key, int role, const char *label, int hit, unsigned is, const char *value);
void mt_rect_(float x0, float y0, float x1, float y1);
void mt_rect_efb_(const float box[4]);
void mt_claim_(int hit);
void mt_list_(int count, int first);
void mt_value_(const char *v);
void mt_is_(unsigned is);
void mt_away_(void);
void mt_home_(void);
void mt_hush_(int on);
const char *mt_k(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* a key made of an outside word (a lobby's id from the server): PREFIX, then RAW lower case with every other byte '_' */
const char *mt_kid(const char *prefix, const char *raw);
#define mt_page(...) (MT_ON ? mt_page_(__VA_ARGS__) : (void)0)
#define mt_push(...) (MT_ON ? (void)mt_push_(__VA_ARGS__) : (void)0)
#define mt_pop() (MT_ON ? mt_pop_() : (void)0)
#define mt_node(...) (MT_ON ? (void)mt_node_(__VA_ARGS__) : (void)0)
#define mt_rect(...) (MT_ON ? mt_rect_(__VA_ARGS__) : (void)0)
#define mt_rect_efb(b) (MT_ON ? mt_rect_efb_(b) : (void)0)
#define mt_claim(h) (MT_ON ? mt_claim_(h) : (void)0)
#define mt_list(c, f) (MT_ON ? mt_list_(c, f) : (void)0)
#define mt_value(v) (MT_ON ? mt_value_(v) : (void)0)
#define mt_is(s) (MT_ON ? mt_is_(s) : (void)0)
#define mt_away() (MT_ON ? mt_away_() : (void)0)
#define mt_home() (MT_ON ? mt_home_() : (void)0)
#define mt_hush(on) (MT_ON ? mt_hush_(on) : (void)0)

/* menu_gx.c's menu_gx_begin: a drawing starts (what the drawing before said is let go: the last drawing of a frame is
 * its tree, as its hit regions are the pointer's) */
void menu_tree_drawing(void);

/* ---- the reader (app_driver.c) ---- */
/* once a frame while a driver is attached, at its place in the frame: the frame just drawn (FRAME, the shown-frame
 * count) becomes the tree that requests read until the next */
void menu_tree_frame(uint64_t frame);
/* the tree as PROTOCOL.md has it: {"frame":F,"page":..,"changing":..,"nodes":[..]}; UNDER (an id, NULL all) the nodes
 * under that one only */
void menu_tree_json(adp_out *o, const char *under);
/* a tree leaf of `wait` (ADC_PAGE, ADC_NODE, ADC_GONE, ADC_COUNT, ADC_STILL) against the tree: 1 true, 0 false (INSTEAD
 * gets what was there, as JSON), -1 an error: a locator that matched several nodes where one is asked for (E's code
 * "ambiguous", INSTEAD the matches) */
int menu_tree_test(const adp_cond *c, adp_out *instead, adp_err *e);
/* 1 when this frame's tree has a node with that id (`tree`'s `under`) */
int menu_tree_has(const char *id);
/* the tree's size now: nodes, and how many of them are unnamed */
int menu_tree_nodes(int *unnamed);

#ifdef __cplusplus
}
#endif
#endif
