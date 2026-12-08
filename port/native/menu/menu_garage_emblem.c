/* menu_garage_emblem.c: the Garage's EMBLEM station behind the Showroom's tile (menu_garage_emblem.h; README.md
 * "Emblems: the station"; the approved sheet's frames E1-E4).
 *
 *   HOME (E1)   V_SLOTS: + NEW EMBLEM (a blank canvas) and IMPORT (FILES) on top; ON THIS MACHINE, the stand's machine's
 *               four slots (A on a used one: PLACE; on an empty one ADD: to the shelf; Y draws from it, X removes it,
 *               asked); the shelves MY EMBLEMS / SAMPLES / PILOTS (menu_emblem_shelf.h) on L and R, 6 a row (A puts the
 *               picture on target_slot, then PLACE; X draws from it). B closes. Each machine and each custom build keeps
 *               its own four (menu_emblem_store.h), written at each change.
 *   PLACE (E3)  the paste editor's controls (customize.rel fn_3_11A38, fn_3_10CB8) on the player's pad, its rates and
 *               limits: the main stick (or the arrows) turns and tilts, the C-stick moves (kept in the part's box), X
 *               held bigger, Y held smaller; L and R the part (a machine of more than one); Z FLIP (ours); A pastes, B
 *               gives the slot back as it was. The machine on the stand wears the slots live (garage_stand_emblems:
 *               fn_1_FD844 again at each change).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu_internal.h"
#include "menu.h"
#include "menu_tune.h"
#include "menu_garage.h"
#include "menu_garage_emblem.h"
#include "menu_emblem.h"
#include "menu_emblem_store.h"
#include "menu_emblem_shelf.h"
#include "menu_confirm.h"
#include "menu_2d.h"
#include "menu_gx.h"
#include "menu_glyph.h"
#include "menu_cpick.h"
#include "menu_setrow.h"
#include "menu_emblem_canvas.h"
#include "menu_emblem_import.h"
#include "menu_garage_import.h"
#include "menu_tree.h"

#define PI_F 3.14159265358979f
#define WHITE TC(MENU_WHITE)
#define DIM TC(MENU_DIM)
#define GREEN TC(MENU_ACCENT)
#define BLACK TC(MENU_BLACK)
#define CELL 0x141614F0u                  /* a slot's and a picture's ground */
#define CONFIRM_REMOVE 0x4501
#define CONFIRM_LEAVE 0x4502
#define CONFIRM_PUT 0x4503
#define CONFIRM_DELETE 0x4504
#define PREVIEW_EVERY 0.3                 /* DRAW: the stand wears the drawing again at most this often (each a depth
                                           * pass, fn_1_FD844) */

enum { V_SLOTS, V_PLACE, V_DRAW, V_FILES, V_IMPORT };   /* (V_SLOTS: the home, E1) */
enum { PICK_COLS = ESHELF_COLS, PICK_ROWS = ESHELF_ROWS };
enum { Z_TOP, Z_SLOTS, Z_SHELF };          /* the home's rows of focus */   /* the home's shelf: 6 a row, 2 rows shown */
/* the pointer's ids, from the hit base (gemb_open): the pens' colour picker's first (CPICK_HITS of them) */
enum { K_SLOT = 0x20, K_TOP = 0x24, K_SHELF = 0x28, K_CELL = 0x30, K_LIB = 0x3C, K_LIBBTN = 0x40, K_SIZEROW = 0x48, K_PART, K_FLIP, K_TURN, K_MOVE, K_VIEWROW, K_DONE,
       K_CANVAS = 0x50, K_COLOUR, K_TOOL = 0x60, K_PENSZ = K_TOOL + 8, K_SHAPE = K_PENSZ + 4, K_MIRROR = K_SHAPE + 2, K_SAVE,
       K_UNDO, K_REDO, K_ZOOM, K_GRID, K_PICT, K_MORE = K_PICT + 4, K_SAMPLE = K_MORE + 16, K_RECENT = K_SAMPLE + 48,
       K_SEE = K_RECENT + 8, K_DRAW_END = K_SEE + 4,
       K_VIEW = K_DRAW_END, K_HANDLE = 0xD0, K_ROT = K_HANDLE + 4, K_SNAP, K_FACE, K_KEYS, K_IMPORT = 0x100,
       K_END = K_IMPORT + GIMP_HITS };   /* (K_IMPORT on: FILES' and PICTURE's, menu_garage_import.h) */
_Static_assert(K_CELL == K_SHELF + ESHELF_HIT_CELL && K_LIB >= K_SHELF + ESHELF_HITS, "the shelf widget's ids (menu_emblem_shelf.h)");
static const char *const s_shelf_word[ESHELVES] = {"MINE", "SAMPLES", "PILOTS"};
/* PLACE's views (emblem-flow step 4): the projector set to look from above or from a side, the camera with it (menu_garage_ui.c
 * station_camera); the D-pad steps them (Up TOP), the chips over the scene click them. Sides at 30 degrees above (turn
 * 0x4000 shows the machine's left side, 0x8000 its nose: seen in emblemfix-15) */
enum { VIEWS = 5 };
static const struct { const char *word; uint16_t turn; int16_t tilt; } s_views[VIEWS] = {
    {"TOP", 0x0000, EMBLEM_TILT_MAX}, {"LEFT", 0x4000, 0x1555}, {"RIGHT", 0xC000, 0x1555},
    {"NOSE", 0x8000, 0x1555}, {"TAIL", 0x0000, 0x1555}};

static struct {
    int view, slot;
    garage_build b;
    char key[ESTORE_KEY];
    emblem_set set;                       /* the stand's machine's, as kept */
    int zone, top_i;                      /* the home's focus: its row (Z_*), the top's button (0 NEW, 1 IMPORT) */
    eshelf_view sv;                       /* the home's shelf (menu_emblem_shelf.h: the shelf shown, the focused picture,
                                           * the first row shown, the wheel's scroll) */
    int lib, lib_i;                       /* MY EMBLEMS' MORE open over the shelf (emblem-flow step 10); its row */
    int renaming;                         /* RENAME: the name field takes the keys (the pads' keyboard with it) */
    char lib_name[64];                    /* the picture MORE is for */
    mui_field name_f;
    mui_osk osk;
    char msg[96];                         /* a line for a few seconds under the shelf (a rename refused ...) */
    double msg_t;
    emblem_slot before;                   /* PLACE: the slot as it was (B gives it back) */
    int held_turn, held_tilt, held_move, held_size;   /* PLACE: frames each control has been held (the game's rates) */
    int view_at;                          /* PLACE: the view chosen (s_views), -1 the player's own turn and tilt */
    uint16_t dpad_was;                    /* PLACE and DRAW: the pad's D-pad bits last frame (PLACE: the views; DRAW: size,
                                           * redo, filled) */
    /* DRAW (E4) */
    ecanvas cv;
    int tool, cx, cy;                     /* the tool; the cursor's texel */
    int anchor, ax, ay;                   /* LINE / BOX / CIRCLE: the first end (a circle's middle) set */
    int filled;                           /* BOX and CIRCLE filled, not outlined */
    int zoom, vx, vy;                     /* the canvas shown at 1, 2 or 4 times; the texel at its top left */
    int grid, grid_set;                   /* the texels' grid shown (on at the first opening) */
    int sheet, sheet_i, held_sheet;       /* SHEET_MORE or SHEET_SAMPLES over the canvas (0 none); its focus; frames held */
    int c_was;                            /* the C-stick up or down last frame (-1, 0, 1): its flicks zoom */
    int pen, lx, ly;                      /* PEN / ERASE: A held since a press, the last texel drawn */
    int held_x, held_y;                   /* frames the cursor's direction has been held (it speeds up) */
    int draw_from, drawn;                 /* the view B goes back to; the canvas changed since it opened */
    int draw_slot;                        /* DRAW: opened on a used slot's picture (Y): saved, the slot keeps it */
    char draw_file[64];                   /* DRAW: MY EMBLEMS' picture being edited (saved over), "" a new one */
    uint8_t saved[EMBLEM_BYTES];          /* DRAW's picture saved, while "Put it on ...?" is asked */
    emblem_slot draw_before;              /* the slot as it was (the stand wears the drawing while it is made) */
    uint32_t rgb;                         /* the pen's colour, RRGGBB00 */
    int see;                              /* its see-through step (s_see_alpha) */
    uint32_t recent[8];                   /* the colours used last, newest first (settings.json "emblemColours") */
    int recent_n, recent_read;
    uint32_t rgb_open;                    /* the pen's colour as the picker opened */
    int picking;                          /* the colour picker is open */
    cpick cp;
    int hit_base;                         /* the station's pointer ids (gemb_open: the Garage's range for it) */
    menu_gx_image cim;                    /* the canvas as shown (nearest), written when it changes */
    uint32_t cim_changes, shown_changes;
    int cim_anchor;
    double shown_t;
    /* imports (menu_garage_import.h): FILES and PICTURE */
    int import_from;                      /* the view B goes back to from PICTURE */
    emblem_slot import_before;            /* the slot as it was (the stand wears the picture while it is made) */
    uint32_t import_shown;
    double import_t;
    uint32_t mine_seen;                   /* eimp_mine_changes when MINE was read */
    /* the pointer: the item dragged (K_*, 0 none) and the place it was at last (1080ths); PLACE's frame on the stand as
     * drawn (its near square's corners, 1080ths) and that square's sides (the machine's units) */
    int drag;
    float drag_x, drag_y;
    float pq[4][2], pside[2];
    int pq_ok;
    float cv_x0, cv_y0, cv_t;             /* DRAW's canvas as drawn: its top left and a texel's side (1080ths) */
    float ptr_x, ptr_y;                   /* the pointer's last place (DRAW: the cursor follows it when it moves) */
    int ptr_ok;
    double t;
    /* README.md "Emblems: snapping, faces, mouse and keys". PLACE's camera: CAM_FOLLOW along the projector (the game's
     * editor: the camera is the projector's view), CAM_FACE straight down the face picked (face_n, the machine's frame,
     * while the projector stays as the face set it: face_turn, face_tilt), CAM_FREE the player's own (cam_turn round,
     * cam_tilt down, degrees: the projector's own measures; cam_raw_* under a snapping drag) */
    int cam;
    float face_n[3];
    int16_t face_turn, face_tilt;
    float cam_turn, cam_tilt, cam_raw_turn, cam_raw_tilt;
    int cam_whole;                        /* CAM_FREE from the keys' views: the part's middle from the station's distance */
    int card;                             /* the shortcuts' card open (? or its chip open and shut it) */
    int snap;                             /* Snap's switch: turns and tilts in 15-degree steps, sizes in 5 %, the centre line */
    uint32_t keys_was, kp;                /* menu.h MENU_KEY_* held last update; pressed this update */
    int asking;                           /* a pick asked (garage_stand_pick_ask): PICK_FACE or PICK_CHOOSE, 0 none */
    /* a handle's drag: the square's middle (1080ths), the press's distance and angle from it, the size and turn then,
     * the screen's turn of the square a degree of the projector's, the point it turns about (the machine's frame) */
    float h_c[2], h_r0, h_a0, h_size0, h_turn0, h_k, h_at[3];
    float mv_x0, mv_y0, mv_a, mv_b;       /* the square's drag: the slot's x, y at the press, the pointer's move in its sides */
    float t_raw[2];                       /* the Turn row's drag: its turn and tilt as the hand has them (snapped: marks) */
    int ukind;                            /* the last undo step's kind (repeats of one gesture are one step) */
    double ut;
    char note[96];                        /* PLACE's line a few seconds (a face that looks down, nothing there ...) */
    double note_t;
    float panel_x0;                       /* the panel's left edge as drawn (1080ths): the 3D view is left of it */
    double ptr_moved_t;                   /* the pointer's last move (the mouse and keys card shows a while after) */
} E;
enum { CAM_FOLLOW, CAM_FACE, CAM_FREE };
enum { PICK_FACE = 1, PICK_CHOOSE };
enum { UK_NONE, UK_STICK, UK_DRAG, UK_NUDGE, UK_SIZE, UK_TURN, UK_ONE };   /* undo steps' kinds (undo_push) */
static void undo_push(int kind);
/* undo and redo of the machine's four slots (Ctrl+Z, Ctrl+Y; host memory): each a whole set */
#define UNDO_MOST 32
static struct {
    emblem_set *u, *r;                    /* UNDO_MOST each */
    int un, rn;
    emblem_set *open;                     /* PLACE: the set as it was when PLACE opened (one step when it is done) */
    int mark;                             /* PLACE: the undo steps there were when it opened */
} UH;

static void draw_open(const uint8_t *pic, int from);
static void trace(const char *why);
static void import_open(int from);
static void shelf_to(int shelf);

/* ---- the pad's sticks (menu.h menu_pad_raw: port 1's, as the serial device has them) ---- */
static float axis(uint8_t v)
{
    const float a = ((float)v - 128.0f) / 100.0f;   /* fn_1_1C00's scale: the game's sticks reach about +-100 */
    return a < -1 ? -1 : a > 1 ? 1 : a;
}

static void stand(void) { garage_stand_emblems(&E.set); }
static void keep(void)
{
    if (estore_put(E.key, &E.set) == 0)
        fprintf(stderr, "emblem: %s's emblems kept (%d)\n", E.key, emblem_set_used(&E.set));
}

static int parts_of(void) { return emblem_part_count(E.b.custom ? 0x32 : E.b.machine, E.b.custom); }
static const char *part_word(int part)
{
    if (E.b.custom)
        return part == 0 ? "BODY" : part == 1 ? "COCKPIT" : "BOOSTER";
    return part == 0 ? "BODY" : part == 1 ? "PARTS 1" : "PARTS 2";
}
static int box(int part, float lo[3], float hi[3])
{
    uint8_t ids[3] = {(uint8_t)E.b.part[0], (uint8_t)E.b.part[1], (uint8_t)E.b.part[2]};
    return emblem_part_box(E.b.custom ? 0x32 : E.b.machine, E.b.custom, part, E.b.custom ? ids : NULL, lo, hi);
}

/* a picture drawn in a box (1080ths), its own checkerboard under it: `im` the picture's image (0: nothing drawn) */
static void picture_image(menu_gx_image im, float x0, float y0, float x1, float y1, float a, int dark)
{
    eshelf_picture(im, x0, y0, x1, y1, a, dark);   /* (menu_emblem_shelf.h: the one way a page draws one) */
}
/* ... a slot's picture by its bytes (eshelf_image_of keeps the few a slot shows; a shelf's own pictures go through
 * eshelf_image, one image each for as long as the shelf holds it: PICK shows 18 at once, more than that cache keeps) */
static void picture(const uint8_t *pic, float x0, float y0, float x1, float y1, float a, int dark)
{
    if (menu_gx_mask_pass || !pic)
        return;
    picture_image(eshelf_image_of(pic), x0, y0, x1, y1, a, dark);
}

static const uint8_t *first_pic(void)
{
    for (int i = 0; i < EMBLEM_SLOTS; i++)
        if (E.set.slot[i].used)
            return E.set.slot[i].pic;
    return NULL;
}

/* ---- the tile and the opening ---- */
static void load_for_stand(void)
{
    garage_get(&E.b);
    estore_key(&E.b, E.key);
    if (!estore_get(E.key, &E.set) && emblem_own() && !E.b.custom) {
        /* (none kept yet: the player's emblem file from before the station, on slot 1) */
        emblem_slot_default(&E.set.slot[0], emblem_own(), 0);
    }
}

int gemb_tile(float x0, float y0, float x1, float y1, float a)
{
    garage_build b;
    garage_get(&b);
    char key[ESTORE_KEY];
    estore_key(&b, key);
    static emblem_set shown;
    static char shown_key[ESTORE_KEY];
    static uint32_t changes = 0xFFFFFFFFu;
    if (strcmp(key, shown_key) || changes != estore_changes()) {
        snprintf(shown_key, sizeof shown_key, "%s", key);
        changes = estore_changes();
        if (!estore_get(key, &shown) && emblem_own() && !b.custom)
            emblem_slot_default(&shown.slot[0], emblem_own(), 0);
    }
    const uint8_t *pic = NULL;
    for (int i = 0; i < EMBLEM_SLOTS && !pic; i++)
        if (shown.slot[i].used)
            pic = shown.slot[i].pic;
    if (!pic)
        return 0;
    picture(pic, x0, y0, x1, y1, a, 0);
    return 1;
}

void gemb_open(double now, int hit_base)
{
    E.t = now, E.hit_base = hit_base, E.drag = 0;
    gimp_hits(hit_base + K_IMPORT);
    E.view = V_SLOTS, E.slot = 0, E.zone = Z_TOP, E.top_i = 0, E.lib = E.renaming = 0, E.msg[0] = 0;
    shelf_to(ESHELF_MINE);
    eshelf_refresh();
    E.mine_seen = eimp_mine_changes();
    load_for_stand();
    stand();
    if (eimp_picture_waiting())
        import_open(V_SLOTS);                  /* (the Garage opened the station for it) */
}

/* ---- HOME (E1, emblem-flow step 5): + NEW EMBLEM and IMPORT on top, the machine's four slots (ON THIS MACHINE),
 * the shelves below (MY EMBLEMS / SAMPLES / PILOTS on L and R). Three rows of focus: the top's two buttons, the slots,
 * the shelf's grid. A new picture goes on target_slot. ---- */
static int cells(int shelf) { return eshelf_count(shelf); }   /* (the station has no lead cells: a cell is a picture) */
static void files_open(void)
{
    gimp_files_open(E.t);
    E.view = V_FILES;
}
/* a shelf shown from its start */
static void shelf_to(int shelf)
{
    E.sv.lead = 0;
    eshelf_view_to(&E.sv, shelf);
}
/* the slot a new picture goes on: the one focused last when it is empty, else the first empty one, else the one
 * focused last (replaced: B in PLACE or DRAW gives it back) */
static int target_slot(void)
{
    if (!E.set.slot[E.slot].used)
        return E.slot;
    for (int i = 0; i < EMBLEM_SLOTS; i++)
        if (!E.set.slot[i].used)
            return i;
    return E.slot;
}
static int s_place_named;
static void undo_place_open(void);
static void place_open(void)
{
    s_place_named = 0;                    /* (the picture's name found again: a rename may have come) */
    E.view = V_PLACE;
    E.held_turn = E.held_tilt = E.held_move = E.held_size = 0, E.view_at = -1, E.dpad_was = 0xF;
    E.cam = 0, E.asking = 0, E.note[0] = 0;  /* (CAM_FOLLOW: along the projector, as the game's editor) */
    undo_place_open();
}
/* the shelf's focused picture put on the machine (a new slot at the paste editor's first placement, a used one keeping
 * its placement), then PLACE */
static void shelf_put(void)
{
    const int pi = E.sv.pick;
    if (pi >= cells(E.sv.shelf) || eshelf_locked(E.sv.shelf, pi))
        return;
    E.slot = target_slot();
    emblem_slot *s = &E.set.slot[E.slot];
    E.before = *s;                        /* (an empty slot before: B empties it again) */
    if (!s->used)
        emblem_slot_default(s, eshelf_pic(E.sv.shelf, pi), 0);
    else
        memcpy(s->pic, eshelf_pic(E.sv.shelf, pi), EMBLEM_BYTES);
    place_open();
    stand();
}
/* the shelf's focused row brought into view (unless the wheel moved the rows) */
static void shelf_follow(void) { eshelf_view_follow(&E.sv); }
/* ---- MY EMBLEMS' actions (emblem-flow step 10): MORE over the shelf (RENAME, DUPLICATE, DELETE, SHOW IN FOLDER);
 * Y edits (a sample or a pilot: a copy, saved as a new one) ---- */
enum { LIB_RENAME, LIB_COPY, LIB_DELETE, LIB_SHOW, LIBS };
static const char *const s_lib_word[LIBS] = {"RENAME", "DUPLICATE", "DELETE", "SHOW IN FOLDER"};
__attribute__((weak)) void app_menu_show_file(const char *path);   /* app_replays.c: Explorer on it (not in a hidden run) */
static void say(const char *m)
{
    snprintf(E.msg, sizeof E.msg, "%s", m);
    E.msg_t = E.t;
}
/* MY EMBLEMS read again, the focus on the picture named `name` (or kept in range) */
static void mine_focus(const char *name)
{
    eshelf_refresh();
    const int n = cells(ESHELF_MINE);
    for (int i = 0; name && i < n; i++) {
        char nm[64];
        if (strcmp(eshelf_name(ESHELF_MINE, i, nm, sizeof nm), name) == 0) {
            E.sv.pick = i;
            break;
        }
    }
    if (E.sv.pick >= n)
        E.sv.pick = n > 0 ? n - 1 : 0;
    if (n == 0)
        E.zone = Z_SLOTS;
    E.sv.free_scroll = 0;
    shelf_follow();
}
static void shelf_edit(void)
{
    if (eshelf_locked(E.sv.shelf, E.sv.pick))
        return;
    E.slot = target_slot();
    draw_open(eshelf_pic(E.sv.shelf, E.sv.pick), V_SLOTS);
    if (E.sv.shelf == ESHELF_MINE)               /* (my own: saved over; a sample's or a pilot's: a copy, a new one) */
        eshelf_name(ESHELF_MINE, E.sv.pick, E.draw_file, sizeof E.draw_file);
}
static void lib_open(void)
{
    if (E.sv.shelf != ESHELF_MINE || cells(ESHELF_MINE) == 0)
        return;
    eshelf_name(ESHELF_MINE, E.sv.pick, E.lib_name, sizeof E.lib_name);
    E.lib = 1, E.lib_i = 0, E.renaming = 0;
}
static void lib_close(void)
{
    if (E.renaming) {
        mui_osk_close(&E.osk);
        if (mui_focused() == &E.name_f)
            mui_focus(NULL);
    }
    E.lib = E.renaming = 0;
}
static void lib_do(int i, int pad)
{
    char made[64], path[1300];
    switch (i) {
    case LIB_RENAME:
        mui_field_init(&E.name_f, MUI_FIELD_PLAIN, 40, "Name");
        mui_field_set(&E.name_f, E.lib_name);
        mui_focus(&E.name_f);
        E.renaming = 1, E.osk.no_hints = 1;
        if (pad)
            mui_osk_open(&E.osk, E.t);
        break;
    case LIB_COPY:
        lib_close();
        if (estore_emblem_copy(E.lib_name, made, sizeof made) == 0)
            mine_focus(made);
        else
            say("The copy could not be written in the emblem folder");
        break;
    case LIB_DELETE: {
        char q[96];
        snprintf(q, sizeof q, "DELETE %.60s?", E.lib_name);
        for (char *c = q; *c; c++)
            *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
        mcf_ask(CONFIRM_DELETE, q, E.t);          /* (default NO) */
        E.lib = 0;
        break;
    }
    default:
        lib_close();
        if (estore_emblem_path(E.lib_name, path, sizeof path) == 0 && app_menu_show_file)
            app_menu_show_file(path);
        break;
    }
}
/* the name typed: the file renamed (its card comment too), MY EMBLEMS on it */
static void lib_rename_end(int keep)
{
    char typed[MUI_FIELD_BYTES], to[64];
    mui_field_trimmed(&E.name_f, typed);
    lib_close();
    if (!keep)
        return;
    if (estore_emblem_name(typed, to, sizeof to) != 0) {
        say("A name needs a letter or a number");
        return;
    }
    const int r = estore_emblem_rename(E.lib_name, to);
    if (r == -2)
        say("There is a picture of that name already");
    else if (r != 0)
        say("The picture could not be renamed");
    else
        mine_focus(to);
}
static int lib_input(uint32_t pr, uint32_t held, uint32_t repeat)
{
    if (E.renaming) {
        if (E.osk.open)
            mui_osk_input(&E.osk, &E.name_f, held, pr, E.t);
        else if (pr & MENU_BTN_OK)
            mui_osk_open(&E.osk, E.t);
        else if (pr & MENU_BTN_BACK)
            E.name_f.event = MUI_CANCEL;
        const int e = mui_field_take(&E.name_f);
        if (e == MUI_SENT || e == MUI_CANCEL)
            lib_rename_end(e == MUI_SENT);
        return GEMB_STAY;
    }
    const uint32_t mv = pr | repeat;
    if (pr & (MENU_BTN_BACK | MENU_BTN_X))
        E.lib = 0;
    else if ((mv & MENU_BTN_UP) && E.lib_i > 0)
        E.lib_i--;
    else if ((mv & MENU_BTN_DOWN) && E.lib_i < LIBS - 1)
        E.lib_i++;
    else if (pr & MENU_BTN_OK)
        lib_do(E.lib_i, 1);
    return GEMB_STAY;
}

/* Z on a used slot (emblem-flow step 11): its mirrored twin in the first free slot, the other side of the machine.
 * The machine's left-right mirror carries the projector's turn to its negative and the target's x (the projector's
 * frame's across) to -x; the picture flipped too, so the twin is the true mirror image (a flame towards the nose stays
 * towards the nose on both sides). The same part; kept in its box. */
static void slot_twin(void)
{
    const emblem_slot *s = &E.set.slot[E.slot];
    int i = 0;
    while (i < EMBLEM_SLOTS && E.set.slot[i].used)
        i++;
    if (i == EMBLEM_SLOTS) {
        say("The four slots are full: remove one first");
        return;
    }
    undo_push(UK_ONE);
    emblem_slot *t = &E.set.slot[i];
    *t = *s;
    t->turn = (int16_t)-s->turn, t->x = -s->x, t->flip = !s->flip;
    float lo[3], hi[3];
    if (box(t->part, lo, hi) == 0)
        emblem_slot_clamp(t, lo, hi);
    keep();
    stand();
    char m[64];
    snprintf(m, sizeof m, "Slot %d copied to slot %d, mirrored", E.slot + 1, i + 1);
    say(m);
    E.slot = i;
}

/* the avatar (menu_emblem_store.h emblem_avatar; Options' ONLINE "Avatar"): Z on the shelf, or SET AS AVATAR's chip, makes
 * the focused picture the avatar; not for a pilot's not yet unlocked, nor for the picture that is the avatar already */
static int avatar_can_set(void)
{
    const uint8_t *p = eshelf_pic(E.sv.shelf, E.sv.pick);
    if (E.zone != Z_SHELF || !p || eshelf_locked(E.sv.shelf, E.sv.pick))
        return 0;
    char hex[65];
    static uint8_t pic[EMBLEM_BYTES];
    emblem_avatar(hex, pic, NULL, 0);
    return !hex[0] || memcmp(pic, p, EMBLEM_BYTES) != 0;
}
static void avatar_set_focused(void)
{
    char hex[65];
    if (!avatar_can_set() || eshelf_pic_name(eshelf_pic(E.sv.shelf, E.sv.pick), hex) != 0)
        return;
    emblem_avatar_choose(hex);
}
static uint32_t home_keys(uint32_t pr);
static int home_input(uint32_t pr, uint32_t repeat)
{
    pr = home_keys(pr);
    if (E.view != V_SLOTS)
        return GEMB_STAY;                     /* (Ctrl+D opened PLACE on the copy) */
    if (menu_keys() & MENU_KEY_CTRL)
        repeat = 0;
    const uint32_t mv = pr | repeat;
    if (pr & (MENU_BTN_L | MENU_BTN_R)) {
        eshelf_view_step(&E.sv, (pr & MENU_BTN_R) ? 1 : -1);
        return GEMB_STAY;
    }
    if (pr & MENU_BTN_BACK) {
        garage_stand_emblems_auto();
        return GEMB_CLOSE;
    }
    switch (E.zone) {
    case Z_TOP:
        if (mv & (MENU_BTN_LEFT | MENU_BTN_RIGHT))
            E.top_i ^= 1;
        else if (mv & MENU_BTN_DOWN)
            E.zone = Z_SLOTS;
        else if (pr & MENU_BTN_OK) {
            if (E.top_i == 0) {
                E.slot = target_slot();
                draw_open(NULL, V_SLOTS);
            } else
                files_open();
        }
        break;
    case Z_SLOTS: {
        if ((mv & MENU_BTN_LEFT) && E.slot > 0)
            E.slot--;
        else if ((mv & MENU_BTN_RIGHT) && E.slot < EMBLEM_SLOTS - 1)
            E.slot++;
        else if (mv & MENU_BTN_UP)
            E.zone = Z_TOP;
        else if ((mv & MENU_BTN_DOWN) && cells(E.sv.shelf) > 0)
            E.zone = Z_SHELF, E.sv.free_scroll = 0, shelf_follow();
        emblem_slot *s = &E.set.slot[E.slot];
        if (pr & MENU_BTN_OK) {
            if (s->used)
                E.before = *s, place_open();
            else if (cells(E.sv.shelf) > 0)
                E.zone = Z_SHELF, E.sv.free_scroll = 0, shelf_follow();   /* ADD: a picture from the shelf for it */
            else
                draw_open(NULL, V_SLOTS);                             /* (an empty shelf: draw one) */
        } else if ((pr & MENU_BTN_X) && s->used)
            mcf_ask(CONFIRM_REMOVE, "REMOVE THIS EMBLEM?", E.t);
        else if ((pr & MENU_BTN_Z) && s->used)
            slot_twin();
        else if (pr & MENU_BTN_Y) {
            draw_open(s->used ? s->pic : NULL, V_SLOTS);
            E.draw_slot = s->used;            /* (its own picture edited: saved, the slot keeps it) */
        }
        break;
    }
    default: {
        if (cells(E.sv.shelf) == 0) {
            E.zone = Z_SLOTS;
            break;
        }
        if (eshelf_view_move(&E.sv, mv) == ESHELF_UP)
            E.zone = Z_SLOTS;
        if (E.zone != Z_SHELF)
            break;
        if (pr & MENU_BTN_OK)
            shelf_put();
        else if (pr & MENU_BTN_Y)
            shelf_edit();
        else if (pr & MENU_BTN_X)
            lib_open();
        else if (pr & MENU_BTN_Z)
            avatar_set_focused();
        break;
    }
    }
    return GEMB_STAY;
}

static const char *const s_shelf_title[ESHELVES] = {"MY EMBLEMS", "SAMPLES", "PILOTS"};
/* the home's layout (1080ths from the view's top y0): the top buttons, the slots, the shelf (drawn and hit alike) */
#define HOME_TOP_Y 54.0f
#define HOME_TOP_H 76.0f
#define HOME_SLOTS_Y 182.0f
#define HOME_SLOT_H 110.0f
#define HOME_TABS_Y 370.0f
#define HOME_GRID_Y 402.0f
#define HOME_BOTTOM 706.0f
/* MORE over the shelf: the picture's name, its four actions; RENAME's field (with the pads' keyboard) */
static void draw_lib(float x0, float y0, float x1, float a)
{
    (void)a;
    const float h = E.renaming ? (E.osk.open ? 120 + mui_osk_height(&E.osk, &E.name_f, x1 - x0 - 32) : 150) : 70 + LIBS * 58;
    m2_rrect(x0 - 8, y0, x1 + 8, y0 + h, 10, 0x0B0C0BF6u);
    m2_ring(x0 - 8, y0, x1 + 8, y0 + h, 10, 2, 0x3A3C3AFFu);
    m2_tx(x0 + 12, y0 + 32, MENU_DISPLAY, E.renaming ? "RENAME" : "MORE", 30, 0, WHITE);
    m2_tx(x0 + 24 + m2_tw(MENU_DISPLAY, E.renaming ? "RENAME" : "MORE", 30), y0 + 32, MENU_UI, E.lib_name, 28, 0, DIM);
    mt_node("library_name", MT_TEXT, E.renaming ? "RENAME" : "MORE", 0, 0, E.lib_name);
    if (E.renaming) {
        mui_field_draw(&E.name_f, x0 + 12, y0 + 62, x1 - 12, y0 + 122, 34, 1, E.t);
        mt_node("name", MT_FIELD, NULL, 0, MT_FOCUSED | MT_EDITING, E.name_f.text);
        mui_tree_rect(x0 + 12, y0 + 62, x1 - 12, y0 + 122);
        if (E.osk.open)
            mui_osk_draw(&E.osk, &E.name_f, x0 + 16, y0 + 136, x1 - x0 - 32, E.t);
        return;
    }
    for (int i = 0; i < LIBS; i++) {
        const float y = y0 + 90 + i * 58;
        m2_rrect(x0 + 4, y - 25, x1 - 4, y + 25, 6, CELL);
        m2_tx(x0 + 24, y, MENU_DISPLAY, s_lib_word[i], 30, 0, i == LIB_DELETE ? 0xFF6A5AFFu : WHITE);
        if (i == E.lib_i)
            m2_ring(x0 + 1, y - 28, x1 - 1, y + 28, 8, 3, WHITE);
        m2_hit(E.hit_base + K_LIB + i, x0 + 4, y - 25, x1 - 4, y + 25);
        static const char *const lib_key[LIBS] = {"rename", "duplicate", "delete", "show"};
        mt_node(lib_key[i], MT_ROW, s_lib_word[i], E.hit_base + K_LIB + i, MT_IF(i == E.lib_i, MT_FOCUSED), NULL);
    }
}

static void draw_home(float x0, float y0, float x1, float y1, float a)
{
    (void)y1;
    const float W = x1 - x0, in = 24;
    /* + NEW EMBLEM (Direction D's one green plate) and IMPORT */
    const float nw = (W - 2 * in) * 0.58f, ty = y0 + HOME_TOP_Y, iw = W - 2 * in - nw - 20;
    const float nx = x0 + in + HOME_TOP_H * MT.plate_lean / 2, ix = x0 + in + nw + 20;
    const int fn = E.zone == Z_TOP && E.top_i == 0, fi = E.zone == Z_TOP && E.top_i == 1;
    if (fn)
        m2_plate(nx - 5, ty, nw + 10, HOME_TOP_H + 10, WHITE);
    m2_plate(nx, ty, nw - HOME_TOP_H * MT.plate_lean, HOME_TOP_H, GREEN);
    m2_tx(nx + (nw - HOME_TOP_H * MT.plate_lean) / 2, ty, MENU_DISPLAY, "+ NEW EMBLEM", 40, 2, BLACK);
    m2_hit(E.hit_base + K_TOP, x0 + in, ty - HOME_TOP_H / 2, x0 + in + nw, ty + HOME_TOP_H / 2);
    /* the driver's tree: under garage/emblem: new, import, the slots by number (slots/1 .. 4), the shelf widget's
     * shelves and shelf (menu_emblem_shelf.c), the focused picture's actions, MORE's rows (library/...) */
    mt_node("new", MT_BUTTON, "+ NEW EMBLEM", E.hit_base + K_TOP, MT_IF(fn, MT_FOCUSED), NULL);
    m2_rrect(ix, ty - HOME_TOP_H / 2, ix + iw, ty + HOME_TOP_H / 2, 8, CELL);
    if (fi)
        m2_ring(ix - 4, ty - HOME_TOP_H / 2 - 4, ix + iw + 4, ty + HOME_TOP_H / 2 + 4, 10, 4, WHITE);
    m2_tx(ix + iw / 2, ty - 14, MENU_DISPLAY, "IMPORT", 32, 2, WHITE);
    m2_tx(ix + iw / 2, ty + 20, MENU_UI, "A picture or file", 28, 2, DIM);
    m2_hit(E.hit_base + K_TOP + 1, ix, ty - HOME_TOP_H / 2, ix + iw, ty + HOME_TOP_H / 2);
    mt_node("import", MT_BUTTON, "IMPORT", E.hit_base + K_TOP + 1, MT_IF(fi, MT_FOCUSED), NULL);
    m2_tx(x0 + in, ty + HOME_TOP_H / 2 + 24, MENU_UI, "Draw your own, or drop a picture on the window", 28, 0, DIM);
    m2_rrect(x0 + in, y0 + HOME_SLOTS_Y - 44, x1 - in, y0 + HOME_SLOTS_Y - 42, 1, 0x3A3C3AFFu);   /* (under the line) */
    /* ON THIS MACHINE */
    char head[32];
    snprintf(head, sizeof head, "%d of 4", emblem_set_used(&E.set));
    m2_tx(x0 + in, y0 + HOME_SLOTS_Y - 22, MENU_DISPLAY, "ON THIS MACHINE", 32, 0, WHITE);
    m2_tx(x0 + in + m2_tw(MENU_DISPLAY, "ON THIS MACHINE", 32) + 14, y0 + HOME_SLOTS_Y - 22, MENU_UI, head, 28, 0, DIM);
    const float gap = 14, sw = (W - 2 * in - 3 * gap) / 4, sy0 = y0 + HOME_SLOTS_Y, sh = HOME_SLOT_H;
    mt_push("slots", MT_LIST, "ON THIS MACHINE", 0, MT_IF(E.zone == Z_SLOTS, MT_FOCUSED));
    mt_value(head);
    for (int i = 0; i < EMBLEM_SLOTS; i++) {
        const emblem_slot *sl = &E.set.slot[i];
        const float cx0 = x0 + in + i * (sw + gap);
        const int f = E.zone == Z_SLOTS && E.slot == i;
        m2_rrect(cx0, sy0, cx0 + sw, sy0 + sh, 8, CELL);
        m2_hit(E.hit_base + K_SLOT + i, cx0, sy0, cx0 + sw, sy0 + sh);
        char n[4];
        snprintf(n, sizeof n, "%d", i + 1);
        m2_tx(cx0 + 14, sy0 + 24, MENU_DISPLAY, n, 30, 0, WHITE);
        if (sl->used) {
            picture(sl->pic, cx0 + 30, sy0 + 12, cx0 + sw - 12, sy0 + sh - 12, a, 0);
            m2_tx(cx0 + sw / 2, sy0 + sh + 26, MENU_DISPLAY, part_word(sl->part), 28, 2, DIM);
        } else {
            m2_tx(cx0 + sw / 2, sy0 + sh / 2 - 12, MENU_DISPLAY, "+", 36, 2, f ? WHITE : DIM);
            m2_tx(cx0 + sw / 2, sy0 + sh / 2 + 24, MENU_DISPLAY, "ADD", 30, 2, f ? WHITE : DIM);
        }
        if (f)
            m2_ring(cx0 - 4, sy0 - 4, cx0 + sw + 4, sy0 + sh + 4, 10, 4, WHITE);
        mt_node(n, MT_SLOT, n, E.hit_base + K_SLOT + i, MT_IF(f, MT_FOCUSED) | MT_IF(sl->used, MT_CHECKED),
                sl->used ? part_word(sl->part) : "ADD");
    }
    mt_pop();
    m2_rrect(x0 + in, y0 + HOME_TABS_Y - 38, x1 - in, y0 + HOME_TABS_Y - 36, 1, 0x3A3C3AFFu);
    /* the shelves (menu_emblem_shelf.h's widget: Options' Avatar picker draws the same); the avatar's picture tagged */
    const int n = cells(E.sv.shelf);
    char av_hex[65];
    static uint8_t av_pic[EMBLEM_BYTES];
    emblem_avatar(av_hex, av_pic, NULL, 0);
    const eshelf_draw look = {E.zone == Z_SHELF, -1, av_hex[0] ? av_pic : NULL, "AVATAR", NULL};
    E.sv.hit_base = E.hit_base + K_SHELF;
    const float ny = eshelf_view_draw(&E.sv, x0, y0 + HOME_TABS_Y, x1, a, &look);
    if (E.zone == Z_SHELF && n > 0) {
        char name[64], line[96];
        eshelf_name(E.sv.shelf, E.sv.pick, name, sizeof name);
        snprintf(line, sizeof line, "%d of %d%s", E.sv.pick + 1, n,
                 eshelf_locked(E.sv.shelf, E.sv.pick) ? "  (its pilot is not unlocked yet)" : "");
        m2_tx(x0 + in, ny, MENU_UI, name, 30, 0, WHITE);
        m2_tx(x0 + in + 16 + m2_tw(MENU_UI, name, 30), ny, MENU_UI, line, 28, 0, DIM);
        mt_node("picked", MT_TEXT, name, 0, 0, line);
        /* the picture's actions for the pointer (the pad's Y, X and Z): EDIT (a copy), on MY EMBLEMS MORE, and SET AS
         * AVATAR while it is not the avatar */
        const char *bw[3] = {E.sv.shelf == ESHELF_MINE ? "EDIT" : "EDIT A COPY", "MORE", "SET AS AVATAR"};
        float bx = x1 - in;
        for (int i = E.sv.shelf == ESHELF_MINE ? 1 : 0; i >= 0; i--) {
            const float w = m2_tw(MENU_DISPLAY, bw[i], 28) + 32;
            bx -= w;
            m2_rrect(bx, ny - 20, bx + w, ny + 20, 6, CELL);
            m2_tx(bx + w / 2, ny, MENU_DISPLAY, bw[i], 28, 2, WHITE);
            m2_hit(E.hit_base + K_LIBBTN + i, bx, ny - 20, bx + w, ny + 20);
            mt_node(i ? "more" : "edit", MT_BUTTON, bw[i], E.hit_base + K_LIBBTN + i, 0, NULL);
            bx -= 10;
        }
        if (avatar_can_set()) {
            const float w = m2_tw(MENU_DISPLAY, bw[2], 28) + 32;
            bx -= w;
            m2_rrect(bx, ny - 20, bx + w, ny + 20, 6, CELL);
            m2_tx(bx + w / 2, ny, MENU_DISPLAY, bw[2], 28, 2, WHITE);
            m2_hit(E.hit_base + K_LIBBTN + 2, bx, ny - 20, bx + w, ny + 20);
            mt_node("set_avatar", MT_BUTTON, bw[2], E.hit_base + K_LIBBTN + 2, 0, NULL);
        }
    }
    const float gy = y0 + HOME_GRID_Y;
    if (E.lib) {                              /* (RENAME higher, over the slots: its keyboard needs the room) */
        mt_push("library", MT_DIALOG, E.renaming ? "RENAME" : "MORE", 0, MT_OPEN);
        draw_lib(x0 + in, E.renaming ? y0 + HOME_SLOTS_Y - 40 : gy - 8, x1 - in, a);
        mt_pop();
    }
    if (E.msg[0] && E.t - E.msg_t < 4.0) {
        m2_tx(x0 + in, y0 + HOME_BOTTOM - 14, MENU_UI, E.msg, 28, 0, WHITE);
        mt_node("message", MT_TEXT, E.msg, 0, 0, NULL);
    }
}

/* ==== snapping, faces, the 3D view, mouse and keys (README.md "Emblems: snapping, faces, mouse and keys") ====
 * The conventions followed: Figma's and Photoshop's Shift (a turn in 15-degree steps; a drag kept to one axis),
 * Blender's views on the digits (1 front, 3 right, 7 top, Ctrl the other side; 4 6 8 2 a 15-degree orbit; Home the
 * view back), the desktop's Ctrl+Z / Ctrl+Y (Ctrl+Shift+Z), Delete, Ctrl+D, the arrows a nudge (Shift more); the
 * wheel zooms, a right or middle drag orbits (Forza's livery editor and Blender), a left drag on the machine orbits too
 * and a click on it puts the emblem on the face there, square to it. The emblem's square has corner handles (its size)
 * and a knob (its turn). The pad keeps its controls; D-pad Down squares the emblem to the face under its middle. */
#define SNAP_DEG 15.0f
#define SNAP_SIZE 0.05f                       /* the size's step (of EMBLEM_SIZE_MAX: the panel's per cent in 5s) */
#define CENTRE_SNAP 0.08f                     /* the square's middle this near the machine's centre line goes onto it */
#define NUDGE 0.01f                           /* an arrow's step (the C-stick's first speed); Shift: five */
static void place_moved(const emblem_slot *was);
static void view_set(int i);
static float deg_of(int a) { return (float)a * (360.0f / 65536.0f); }
static int16_t ang_of(float d) { return (int16_t)(uint16_t)(int32_t)lroundf(d * (65536.0f / 360.0f)); }
static float wrap180f(float d) { return d - 360.0f * floorf((d + 180.0f) / 360.0f); }
static float snap15(float d) { return roundf(d / SNAP_DEG) * SNAP_DEG; }
int gemb_snap(void) { return E.snap ^ ((menu_keys() & MENU_KEY_SHIFT) != 0); }
static void note(const char *m)
{
    snprintf(E.note, sizeof E.note, "%s", m);
    E.note_t = E.t;
}
/* the projector's frame in the machine's (fn_1_FD844: the view lookAt x Rx(tilt) x Ry(turn)): its across and up (the
 * view's rows 0 and 1) and the way it looks (minus row 2) */
static void proj_axes(float turn_deg, float tilt_deg, float r0[3], float r1[3], float way[3])
{
    const float a = turn_deg * PI_F / 180.0f, b = tilt_deg * PI_F / 180.0f;
    const float cy = cosf(a), sy = sinf(a), cx = cosf(b), sx = sinf(b);
    if (r0)
        r0[0] = cy, r0[1] = 0, r0[2] = sy;
    if (r1)
        r1[0] = sx * sy, r1[1] = cx, r1[2] = -sx * cy;
    if (way)
        way[0] = cx * sy, way[1] = -sx, way[2] = -cx * cy;
}
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* ---- undo and redo: the set before each change; repeats of one gesture (a held stick, a drag, a nudge's repeats)
 * within 0.6 s are one step ---- */
static int undo_ready(void)
{
    if (!UH.u) {
        UH.u = (emblem_set *)calloc(UNDO_MOST * 2 + 1, sizeof(emblem_set));
        if (!UH.u)
            return 0;
        UH.r = UH.u + UNDO_MOST, UH.open = UH.u + 2 * UNDO_MOST;
    }
    return 1;
}
static void undo_push_set(const emblem_set *was)
{
    if (!undo_ready())
        return;
    if (UH.un == UNDO_MOST) {
        memmove(UH.u, UH.u + 1, (UNDO_MOST - 1) * sizeof(emblem_set));
        UH.un--;
        if (UH.mark > 0)
            UH.mark--;
    }
    UH.u[UH.un++] = *was;
    UH.rn = 0;
}
/* before a change: a step, unless the same gesture's step was made within 0.6 s (kind UK_ONE: always a step) */
static void undo_push(int kind)
{
    if (kind != UK_ONE && kind == E.ukind && E.t - E.ut < 0.6) {
        E.ut = E.t;
        return;
    }
    E.ukind = kind, E.ut = E.t;
    undo_push_set(&E.set);
}
/* a drag let go: its step dropped when nothing changed (a press with no move leaves no step) */
static void undo_drop_same(void)
{
    if (UH.u && UH.un > UH.mark && E.ukind == UK_ONE && !memcmp(&UH.u[UH.un - 1], &E.set, sizeof E.set))
        UH.un--, E.ukind = UK_NONE;
}
/* PLACE opened: the set as it was (E.before on the slot) is the step a finished PLACE makes; the steps inside it are
 * PLACE's own (undone there one by one), gone when it ends */
static void undo_place_open(void)
{
    if (!undo_ready())
        return;
    *UH.open = E.set;
    UH.open->slot[E.slot] = E.before;
    UH.mark = UH.un, E.ukind = UK_NONE;
}
static void undo_place_end(int done)
{
    if (!UH.u)
        return;
    if (UH.un > UH.mark)
        UH.un = UH.mark;
    UH.rn = 0;
    if (done && memcmp(UH.open, &E.set, sizeof E.set))
        undo_push_set(UH.open);
    E.ukind = UK_NONE;
}
/* Ctrl+Z (dir -1) or Ctrl+Y (1): the set back or on; in PLACE never past where it opened. The slot shown stays the
 * one edited; a slot that is empty after it leaves PLACE */
static void undo_step(int dir)
{
    if (!UH.u)
        return;
    const int place = E.view == V_PLACE;
    if (dir < 0 && (UH.un == 0 || (place && UH.un <= UH.mark))) {
        note("Nothing to undo");
        return;
    }
    if (dir > 0 && UH.rn == 0) {
        note("Nothing to redo");
        return;
    }
    emblem_set *from = dir < 0 ? UH.u : UH.r, *to = dir < 0 ? UH.r : UH.u;
    int *fn = dir < 0 ? &UH.un : &UH.rn, *tn = dir < 0 ? &UH.rn : &UH.un;
    if (*tn == UNDO_MOST)
        memmove(to, to + 1, (UNDO_MOST - 1) * sizeof(emblem_set)), (*tn)--;
    to[(*tn)++] = E.set;
    E.set = from[--(*fn)];
    E.ukind = UK_NONE;
    stand();
    if (place && !E.set.slot[E.slot].used) {
        undo_place_end(0);
        E.view = V_SLOTS;
    }
    if (!place)
        keep();
    note(dir < 0 ? "Undone" : "Redone");
}

/* ---- the face under the pointer or under the emblem's middle (menu_garage.h garage_stand_pick_ask) ---- */
static int part_holds(int part, const float p[3], float margin)
{
    float lo[3], hi[3];
    if (box(part, lo, hi) != 0)
        return 0;
    for (int i = 0; i < 3; i++)
        if (p[i] < lo[i] - margin || p[i] > hi[i] + margin)
            return 0;
    return 1;
}
/* the slot aimed straight down the face at `at` (outward normal n): the projector's way into the face, as near as the
 * game lets it look (11.25 to 90 degrees down); its turn kept when the face looks straight up (the emblem's own turn on
 * a flat top); the middle ray through the point; the part whose box holds it */
static void face_put(const float at[3], const float n[3])
{
    emblem_slot *s = &E.set.slot[E.slot];
    const emblem_slot was = *s;
    undo_push(UK_ONE);
    if (parts_of() > 1 && !part_holds(s->part, at, 0.05f))
        for (int p = 0; p < parts_of(); p++)
            if (part_holds(p, at, 0.05f)) {
                s->part = (uint8_t)p;
                break;
            }
    const float w[3] = {-n[0], -n[1], -n[2]};
    float down = asinf(fminf(fmaxf(-w[1], -1.0f), 1.0f)) * 180.0f / PI_F;
    const float least = deg_of(EMBLEM_TILT_MIN), most = deg_of(EMBLEM_TILT_MAX);
    const int low = down < least - 0.5f;
    down = down < least ? least : down > most ? most : down;
    const float h = hypotf(w[0], w[2]);
    const float turn = h > 0.05f ? atan2f(w[0], -w[2]) * 180.0f / PI_F : deg_of(s->turn);
    s->tilt = (int16_t)fminf(fmaxf((float)ang_of(down), EMBLEM_TILT_MIN), EMBLEM_TILT_MAX);
    s->turn = ang_of(turn);
    float r0[3], r1[3];
    proj_axes(deg_of(s->turn), deg_of(s->tilt), r0, r1, NULL);
    s->x = dot3(r0, at), s->y = dot3(r1, at);
    place_moved(&was);
    E.cam = CAM_FACE, E.face_turn = s->turn, E.face_tilt = s->tilt, E.view_at = -1;
    memcpy(E.face_n, n, sizeof E.face_n);
    note(low ? "This face looks down: the emblem goes on from as low as the game lets it"
             : "On the face, square to it");
}
/* the emblem's middle ray in the machine's frame (the projector's way through the square's middle): 1 and its start
 * and way */
static int middle_ray(float o[3], float way[3])
{
    float mv[12], lens[3], nq[4][3], fq[4][3], lo[3], hi[3];
    const int has_box = box(E.set.slot[E.slot].part, lo, hi) == 0;
    if (!garage_stand_emblem_frame(E.slot, has_box ? lo : NULL, has_box ? hi : NULL, mv, lens, nq, fq))
        return 0;
    const emblem_slot *s = &E.set.slot[E.slot];
    proj_axes(deg_of(s->turn), deg_of(s->tilt), NULL, NULL, way);
    for (int i = 0; i < 3; i++)
        o[i] = (nq[0][i] + nq[1][i] + nq[2][i] + nq[3][i]) / 4 - way[i] * 1.0f;
    return 1;
}
static void pick_ask_pointer(int what, float x, float y)
{
    const float a[3] = {x, y, 0};
    garage_stand_pick_ask(1, a, NULL);
    E.asking = what;
}
/* F, D-pad Down, FACE: the face under the pointer when it is over the machine, else under the emblem's middle */
static void face_ask(int pointer_too)
{
    if (pointer_too && E.ptr_ok && E.ptr_x < E.panel_x0 - 40 && E.ptr_x > 100) {
        pick_ask_pointer(PICK_FACE, E.ptr_x, E.ptr_y);
        return;
    }
    float o[3], w[3];
    if (!middle_ray(o, w))
        return;
    garage_stand_pick_ask(2, o, w);
    E.asking = PICK_FACE;
}
/* the home: the emblem under a point of the machine (its projector's square holds it), the smallest if more */
static int slot_under(const float p[3])
{
    int best = -1;
    float least = 1e30f;
    for (int i = 0; i < EMBLEM_SLOTS; i++) {
        const emblem_slot *s = &E.set.slot[i];
        if (!s->used)
            continue;
        float r0[3], r1[3], w[3];
        proj_axes(deg_of(s->turn), deg_of(s->tilt), r0, r1, w);
        const float r2[3] = {-w[0], -w[1], -w[2]};
        const float d = 5.0f - dot3(r2, p), half = s->size / 2 * d;   /* (fn_1_FC760's frustum: half W a unit away) */
        if (d <= 0 || fabsf(dot3(r0, p) - s->x) > half || fabsf(dot3(r1, p) - s->y) > half)
            continue;
        if (half < least)
            least = half, best = i;
    }
    return best;
}
static void pick_take(void)
{
    if (!E.asking)
        return;
    float at[3], n[3];
    const int r = garage_stand_pick_take(at, n);
    if (r < 0)
        return;
    const int what = E.asking;
    E.asking = 0;
    if (what == PICK_FACE && E.view == V_PLACE) {
        if (r)
            face_put(at, n);
        else
            note("No face of the machine there");
    } else if (what == PICK_CHOOSE && E.view == V_SLOTS && r) {
        const int i = slot_under(at);
        if (i >= 0) {
            E.slot = i, E.zone = Z_SLOTS;
            E.before = E.set.slot[i];
            place_open();
        }
    }
}
void gemb_stand_click(float x, float y)
{
    if (mcf_asking() >= 0)
        return;
    if (E.view == V_PLACE)
        pick_ask_pointer(PICK_FACE, x, y);
    else if (E.view == V_SLOTS && !E.lib)
        pick_ask_pointer(PICK_CHOOSE, x, y);
}

/* ---- PLACE's camera ---- */
int gemb_in_place(void) { return E.view == V_PLACE && mcf_asking() < 0; }
int gemb_place_steep(void) { return E.view == V_PLACE && E.cam != CAM_FOLLOW; }
/* the camera's way now, as station_aim gives it (the follow camera's limits: 10 degrees to garage.place's steepest) */
static void cam_way_now(float *turn_deg, float *tilt_deg)
{
    const emblem_slot *s = &E.set.slot[E.slot];
    if (E.cam == CAM_FREE) {
        *turn_deg = E.cam_turn, *tilt_deg = E.cam_tilt;
        return;
    }
    float w[3];
    if (gui_station_way(w)) {                 /* (the way as drawn: a projector straight down is seen from the side) */
        *tilt_deg = asinf(fminf(fmaxf(-w[1], -1.0f), 1.0f)) * 180.0f / PI_F;
        *turn_deg = hypotf(w[0], w[2]) > 1e-3f ? atan2f(w[0], -w[2]) * 180.0f / PI_F : deg_of(s->turn);
        return;
    }
    if (E.cam == CAM_FACE)
        w[0] = -E.face_n[0], w[1] = -E.face_n[1], w[2] = -E.face_n[2];
    else
        proj_axes(deg_of(s->turn), deg_of(s->tilt), NULL, NULL, w);
    const float h = hypotf(w[0], w[2]);
    float down = atan2f(-w[1], h) * 180.0f / PI_F;
    const float most = E.cam == CAM_FACE ? 89.0f : gui_place_most(), least = E.cam == CAM_FACE ? 0.0f : 10.0f;
    *tilt_deg = down < least ? least : down > most ? most : down;
    *turn_deg = h > 1e-3f ? atan2f(w[0], -w[2]) * 180.0f / PI_F : deg_of(s->turn);
}
static void cam_free(void)
{
    if (E.cam == CAM_FREE)
        return;
    cam_way_now(&E.cam_turn, &E.cam_tilt);
    E.cam = CAM_FREE, E.cam_whole = 0;        /* (from the view along the emblem: round the emblem, as near) */
}
static void cam_set(float turn_deg, float tilt_deg)
{
    cam_free();
    E.cam_turn = wrap180f(turn_deg), E.cam_tilt = tilt_deg < 2 ? 2 : tilt_deg > 89 ? 89 : tilt_deg;
}
void gemb_place_orbit(float d_round, float d_up, int begin, int snap)
{
    if (E.view != V_PLACE)
        return;
    cam_free();
    if (begin)
        E.cam_raw_turn = E.cam_turn, E.cam_raw_tilt = E.cam_tilt;
    E.cam_raw_turn -= d_round;                /* (the machine turns with the hand, as on the stand) */
    E.cam_raw_tilt += d_up;                   /* (pulled down: seen more from above) */
    E.cam_raw_tilt = E.cam_raw_tilt < 2 ? 2 : E.cam_raw_tilt > 89 ? 89 : E.cam_raw_tilt;
    E.cam_turn = snap ? snap15(E.cam_raw_turn) : E.cam_raw_turn;
    E.cam_tilt = snap ? fminf(snap15(E.cam_raw_tilt), 89.0f) : E.cam_raw_tilt;
    if (E.cam_tilt < 2)
        E.cam_tilt = 2;
}
/* PLACE's views on the keys (Blender's): 0 the nose, 1 the tail, 2 the right side, 3 the left side, 4 above. The camera
 * alone: the emblem stays (a click on the machine then puts it on the face seen) */
static void place_cam_view(int which)
{
    static const float round_deg[4] = {180.0f, 0.0f, -90.0f, 90.0f};
    if (which < 4)
        cam_set(round_deg[which], 8.0f);
    else
        cam_set(E.cam == CAM_FREE ? E.cam_turn : deg_of(E.set.slot[E.slot].turn), 89.0f);
    E.cam_whole = 1;                          /* (the whole part in sight: gemb_place_aim) */
}

/* ---- the keyboard's shortcuts (menu.h menu_keys), each update in PLACE and on the home. Ctrl held: the letters are
 * the shortcut's (Ctrl+Z is not FLIP), so the menu's buttons from letters and arrows are dropped then ---- */
static uint32_t key_presses(void)
{
    const uint32_t k = menu_keys(), p = k & ~E.keys_was;
    E.keys_was = k;
    return p;
}
static void views_keys(uint32_t kp, uint32_t keys)
{
    if (kp & MENU_KEY_HELP)
        E.card ^= 1;
    const int other = (keys & MENU_KEY_CTRL) != 0;
    const int place = E.view == V_PLACE;
    int view = -1;
    if (kp & MENU_KEY_1)
        view = other ? 1 : 0;
    else if (kp & MENU_KEY_3)
        view = other ? 3 : 2;
    else if (kp & MENU_KEY_7) {
        if (other)
            note("No view from below: emblems go on from above");
        else
            view = 4;
    }
    if (view >= 0) {
        if (place)
            place_cam_view(view);
        else
            gui_station_view(view);
    }
    const int round = (kp & MENU_KEY_6) ? 1 : (kp & MENU_KEY_4) ? -1 : 0, up = (kp & MENU_KEY_8) ? 1 : (kp & MENU_KEY_2) ? -1 : 0;
    if (round || up) {
        if (place) {
            cam_free();
            cam_set(snap15(E.cam_turn - SNAP_DEG * (float)round), snap15(E.cam_tilt + SNAP_DEG * (float)up));
        } else
            gui_station_step(round, up);
    }
    if (kp & MENU_KEY_PLUS)
        gui_station_zoom(1);
    if (kp & MENU_KEY_MINUS)
        gui_station_zoom(-1);
    if (kp & MENU_KEY_HOME) {                 /* the view back: along the emblem (PLACE), the station's own, zoom 1 */
        if (place)
            E.cam = CAM_FOLLOW;
        else
            gui_station_view(-1);
        while (gui_station_zoomed() < 0.999f)
            gui_station_zoom(-1);
        while (gui_station_zoomed() > 1.001f)
            gui_station_zoom(1);
    }
}
static void duplicate_slot(void);
/* the home's: views, Ctrl+Z / Ctrl+Y, Delete (the focused slot, no question: Ctrl+Z brings it back), Ctrl+D; returns
 * the buttons left for the home's own input */
static uint32_t home_keys(uint32_t pr)
{
    const uint32_t keys = menu_keys(), kp = E.kp;
    views_keys(kp, keys);
    if (keys & MENU_KEY_CTRL) {
        if ((pr & MENU_BTN_Z) && (keys & MENU_KEY_SHIFT))
            undo_step(1);
        else if (pr & MENU_BTN_Z)
            undo_step(-1);
        else if (pr & MENU_BTN_Y)
            undo_step(1);
        else if ((pr & MENU_BTN_RIGHT) && !(keys & MENU_KEY_RIGHT) && E.zone == Z_SLOTS && E.set.slot[E.slot].used)
            duplicate_slot();
        return pr & (MENU_BTN_OK | MENU_BTN_BACK);
    }
    if ((kp & MENU_KEY_DELETE) && E.zone == Z_SLOTS && E.set.slot[E.slot].used && !E.lib) {
        undo_push(UK_ONE);
        memset(&E.set.slot[E.slot], 0, sizeof E.set.slot[E.slot]);
        keep();
        stand();
        say("Removed: Ctrl+Z brings it back");
    }
    return pr;
}
/* Ctrl+D: the slot copied to the first free slot, a little to the side, then PLACE on the copy */
static void duplicate_slot(void)
{
    int i = 0;
    while (i < EMBLEM_SLOTS && E.set.slot[i].used)
        i++;
    if (i == EMBLEM_SLOTS) {
        say("The four slots are full: remove one first");
        note("The four slots are full: remove one first");
        return;
    }
    const int from = E.slot;
    if (E.view == V_PLACE) {                  /* (PLACE's edit kept first, then the copy is PLACE's) */
        keep();
        undo_place_end(1);
    }
    undo_push(UK_ONE);
    E.set.slot[i] = E.set.slot[from];
    E.set.slot[i].x += 0.08f;
    float lo[3], hi[3];
    if (box(E.set.slot[i].part, lo, hi) == 0)
        emblem_slot_clamp(&E.set.slot[i], lo, hi);
    keep();
    stand();
    E.slot = i, E.zone = Z_SLOTS;
    E.before = E.set.slot[i];
    place_open();
    char m[64];
    snprintf(m, sizeof m, "Slot %d copied to slot %d", from + 1, i + 1);
    note(m);
}
/* an arrow's nudge in PLACE: along the picture's own across and up as the screen shows them (the square's sides) */
static void nudge(float dx, float dy)
{
    emblem_slot *s = &E.set.slot[E.slot];
    if (!E.pq_ok)
        return;
    const float e1[2] = {E.pq[1][0] - E.pq[0][0], E.pq[1][1] - E.pq[0][1]};
    const float e2[2] = {E.pq[0][0] - E.pq[3][0], E.pq[0][1] - E.pq[3][1]};
    const float det = e1[0] * e2[1] - e1[1] * e2[0];
    if (fabsf(det) < 1.0f)
        return;
    float a = (dx * e2[1] - dy * e2[0]) / det * E.pside[0], b = (e1[0] * dy - e1[1] * dx) / det * E.pside[1];
    const float l = hypotf(a, b);
    if (l < 1e-6f)
        return;
    const float step = NUDGE * ((menu_keys() & MENU_KEY_SHIFT) ? 5.0f : 1.0f);
    const emblem_slot was = *s;
    undo_push(UK_NUDGE);
    s->x += a / l * step, s->y += b / l * step;
    place_moved(&was);
}
static void place_remove(void)
{
    undo_push(UK_ONE);
    memset(&E.set.slot[E.slot], 0, sizeof E.set.slot[E.slot]);
    keep();
    stand();
    undo_place_end(0);
    undo_push_set(UH.open);                   /* (the removal is one step: Ctrl+Z on the home brings it back) */
    E.view = V_SLOTS;
    say("Removed: Ctrl+Z brings it back");
}
/* PLACE's keys: returns the buttons left for the pad's controls (the arrows taken for the nudge, letters under Ctrl) */
static uint32_t place_keys(uint32_t *pr, uint32_t held, uint32_t repeat)
{
    const uint32_t keys = menu_keys(), kp = E.kp;
    views_keys(kp, keys);
    if (kp & MENU_KEY_F)
        face_ask(1);
    if (keys & MENU_KEY_CTRL) {
        if ((*pr & MENU_BTN_Z) && (keys & MENU_KEY_SHIFT))
            undo_step(1);
        else if (*pr & MENU_BTN_Z)
            undo_step(-1);
        else if (*pr & MENU_BTN_Y)
            undo_step(1);
        else if ((*pr & MENU_BTN_RIGHT) && !(keys & MENU_KEY_RIGHT))   /* (Ctrl+D; not Ctrl and the arrow) */
            duplicate_slot();
        *pr &= MENU_BTN_OK | MENU_BTN_BACK;
        return held & (MENU_BTN_OK | MENU_BTN_BACK);
    }
    if (kp & MENU_KEY_DELETE) {
        place_remove();
        *pr = 0;
        return 0;
    }
    /* the arrow keys themselves: a nudge a press and at the menu's repeats (WASD and the pad's stick still turn) */
    const uint32_t arrows = ((keys & MENU_KEY_LEFT) ? MENU_BTN_LEFT : 0) | ((keys & MENU_KEY_RIGHT) ? MENU_BTN_RIGHT : 0) |
                            ((keys & MENU_KEY_UP) ? MENU_BTN_UP : 0) | ((keys & MENU_KEY_DOWN) ? MENU_BTN_DOWN : 0);
    const uint32_t go = (*pr | repeat) & arrows;
    if (go)
        nudge((go & MENU_BTN_RIGHT) ? 1.0f : (go & MENU_BTN_LEFT) ? -1.0f : 0.0f,
              (go & MENU_BTN_DOWN) ? 1.0f : (go & MENU_BTN_UP) ? -1.0f : 0.0f);
    *pr &= ~arrows;
    return held & ~arrows;
}

/* PLACE: view i (s_views): the projector's turn and tilt, the place on the part kept */
static void view_set(int i)
{
    emblem_slot *s = &E.set.slot[E.slot];
    const emblem_slot was = *s;
    i = (i % VIEWS + VIEWS) % VIEWS;
    undo_push(UK_ONE);
    s->turn = (int16_t)s_views[i].turn, s->tilt = s_views[i].tilt, E.view_at = i;
    E.cam = CAM_FOLLOW;                       /* (the pad's views: the projector and the camera with it, as the game's) */
    place_moved(&was);
}
/* ---- PLACE: fn_3_11A38's and fn_3_10CB8's rates ---- */
static int place_input(uint32_t pr, uint32_t held, uint32_t repeat)
{
    emblem_slot *s = &E.set.slot[E.slot];
    held = place_keys(&pr, held, repeat);     /* (the keyboard's shortcuts first: README "... mouse and keys") */
    if (E.view != V_PLACE)
        return GEMB_STAY;                     /* (Delete, an undo past the slot's start, Ctrl+D's own PLACE) */
    s = &E.set.slot[E.slot];
    struct menu_pad_view p;
    const int pad = menu_pad_raw(&p);
    /* the pad's D-pad (told apart from the keyboard's arrows by the pad's own bits): the views, not the stick */
    const uint16_t dpad = pad ? (uint16_t)(p.button & 0xFu) : 0, dpress = (uint16_t)(dpad & ~E.dpad_was);
    E.dpad_was = dpad;
    if (dpad) {
        const uint32_t arrows = ((dpad & 1u) ? MENU_BTN_LEFT : 0) | ((dpad & 2u) ? MENU_BTN_RIGHT : 0) |
                                ((dpad & 4u) ? MENU_BTN_DOWN : 0) | ((dpad & 8u) ? MENU_BTN_UP : 0);
        held &= ~arrows, pr &= ~arrows;
    }
    if (dpress & 8u)
        view_set(0);
    else if (dpress & 2u)
        view_set(E.view_at < 0 ? 1 : E.view_at + 1);
    else if (dpress & 1u)
        view_set(E.view_at < 0 ? VIEWS - 1 : E.view_at - 1);
    else if (dpress & 4u)
        face_ask(0);                          /* D-pad Down: square to the face under the emblem's middle */
    emblem_slot was = *s;
    const int snap = gemb_snap();
    float sx = pad ? axis(p.stick_x) : 0, sy = pad ? axis(p.stick_y) : 0;
    float cx = pad ? axis(p.substick_x) : 0, cy = pad ? axis(p.substick_y) : 0;
    /* the keys (and a pad's d-pad) as a stick pressed full */
    if (held & MENU_BTN_LEFT)
        sx = -1;
    if (held & MENU_BTN_RIGHT)
        sx = 1;
    if (held & MENU_BTN_UP)
        sy = 1;
    if (held & MENU_BTN_DOWN)
        sy = -1;
    if (fabsf(cx) < 0.1f && (held & (MENU_BTN_CLEFT | MENU_BTN_CRIGHT)))   /* (the keyboard's C keys: across) */
        cx = (held & MENU_BTN_CLEFT) ? -1.0f : 1.0f;
    if (fabsf(sy) >= 0.75f || fabsf(sx) >= 0.75f)
        undo_push(UK_STICK);
    /* Snap on: a step of 15 degrees at the push, again every 12 frames held (onto the 15-degree marks) */
    if (fabsf(sy) >= 0.75f) {                     /* tilt: 128 a frame, 256 after 40 */
        if (!snap)
            s->tilt = (int16_t)fminf(fmaxf(s->tilt + (E.held_tilt > 40 ? 256.0f : 128.0f) * sy, EMBLEM_TILT_MIN),
                                     EMBLEM_TILT_MAX);
        else if (E.held_tilt % 12 == 0)
            s->tilt = (int16_t)fminf(fmaxf((float)ang_of(snap15(deg_of(s->tilt)) + (sy > 0 ? SNAP_DEG : -SNAP_DEG)),
                                           EMBLEM_TILT_MIN), EMBLEM_TILT_MAX);
        E.held_tilt++;
    } else
        E.held_tilt = 0;
    if (fabsf(sx) >= 0.75f) {                     /* turn: 256 a frame, 512 after 40 */
        if (!snap)
            s->turn = (int16_t)(s->turn + (int)((E.held_turn > 40 ? 512.0f : 256.0f) * sx));
        else if (E.held_turn % 12 == 0)
            s->turn = ang_of(snap15(deg_of(s->turn)) + (sx > 0 ? SNAP_DEG : -SNAP_DEG));
        E.held_turn++;
    } else
        E.held_turn = 0;
    if (fabsf(cx) > 0.1f || fabsf(cy) > 0.1f)    /* move: 0.01 a frame, 0.025 after 20, 0.05 after 40 */
        E.held_move++;
    else
        E.held_move = 0;
    if (E.held_move) {
        const float speed = E.held_move > 40 ? 0.05f : E.held_move > 20 ? 0.025f : 0.01f;
        s->x += (fabsf(cx) >= 0.5f ? cx : 0) * speed;
        s->y += (fabsf(cy) >= 0.5f ? cy : 0) * speed;
    }
    if (E.held_move == 1)
        undo_push(UK_STICK);
    if (held & (MENU_BTN_X | MENU_BTN_Y)) {       /* size: 0.0005 a frame, + 0.002 after 15, + 0.005 after 30 */
        if (!E.held_size)
            undo_push(UK_SIZE);
        const float step = 0.0005f + (E.held_size > 15 ? 0.002f : 0) + (E.held_size > 30 ? 0.005f : 0);
        s->size = fminf(fmaxf(s->size + ((held & MENU_BTN_X) ? step : -step), EMBLEM_SIZE_MIN), EMBLEM_SIZE_MAX);
        E.held_size++;
    } else
        E.held_size = 0;
    if ((pr & (MENU_BTN_L | MENU_BTN_R)) && parts_of() > 1)
        undo_push(UK_ONE), s->part = (uint8_t)((s->part + ((pr & MENU_BTN_R) ? 1 : parts_of() - 1)) % parts_of());
    if (pr & MENU_BTN_Z)
        undo_push(UK_ONE), s->flip = !s->flip;
    float lo[3], hi[3];
    if (box(s->part, lo, hi) == 0)
        emblem_slot_clamp(s, lo, hi);
    if (s->turn != was.turn || s->tilt != was.tilt)
        E.view_at = -1, E.cam = CAM_FOLLOW;       /* (the player's own turn and tilt: the camera along it, the game's way) */
    if (memcmp(&was, s, offsetof(emblem_slot, pic)))
        stand();
    if (pr & MENU_BTN_OK) {
        keep();
        undo_place_end(1);
        E.view = V_SLOTS;
    } else if (pr & MENU_BTN_BACK) {
        *s = E.before;
        stand();
        undo_place_end(0);
        E.view = V_SLOTS;
    }
    return GEMB_STAY;
}

/* PLACE (mockup E3): the panel's rows, each a glyph, its word after it and a value at the right (`display`: the value
 * in the display face, a word as BODY or RIGHT; else the UI's, a number); `action` 0: no glyph (the word where it
 * would follow one) */
#define PLACE_PANEL 440.0f                /* PLACE's panel width (1080ths): narrower, the machine and its square larger */
#define PLACE_ROW0 150.0f                 /* the first row's middle under the station's top (gemb_draw's y0) */
#define PLACE_ROW 58.0f
/* the mouse's and keyboard's controls, shown over the scene's lower left (place_card): pairs of what and how */
static const char *const s_place_card[][2] = {
    {"Drag", "move it (Shift: one way)"}, {"Corners", "size"}, {"Knob", "turn"}, {"Click the machine", "put it on that face"},
    {"F", "the face under the pointer"}, {"Drag the machine", "look round (right or middle drag too)"},
    {"Wheel  + -", "zoom"}, {"1 3 7", "front, right, top (Ctrl: the other side)"}, {"4 6 8 2", "look round 15 degrees"},
    {"Home", "the view along the emblem"}, {"Arrows", "nudge (Shift: more)"}, {"Shift", "snap 15 degrees"},
    {"Ctrl+Z  Ctrl+Y", "undo, redo"}, {"Delete  Ctrl+D", "remove, copy"}};
static const char *const s_home_card[][2] = {
    {"Click an emblem", "edit it"}, {"Drag the machine", "turn it (right or middle drag too)"}, {"Wheel  + -", "zoom"},
    {"1 3 7", "front, right, top (Ctrl: the other side)"}, {"4 6 8 2", "turn 15 degrees"}, {"Shift", "snap 15 degrees"},
    {"Delete  Ctrl+D", "remove, copy the slot"}, {"Ctrl+Z  Ctrl+Y", "undo, redo"}};
static void row(float x0, float x1, float y, unsigned action, const char *word, const char *value, int display)
{
    const float cap = menu_label_cap(MENU_UI, 30);
    float x = x0 + 24;
    if (action)
        x += menu_button_glyph(action, x, y, cap, 1.0f) + menu_button_glyph_gap(cap);
    m2_tx(x, y, MENU_UI, word, 30, 0, WHITE);
    if (value)
        m2_tx(x1 - 24, y, display ? MENU_DISPLAY : MENU_UI, value, display ? 28 : 30, 1, WHITE);
}
/* the slot's picture's name and shelf (MY EMBLEMS' file, a sample, a pilot's), found by its bytes when they change
 * or PLACE opens (a rename meanwhile: place_open forgets it) */
static void place_name(const uint8_t *pic, char *name, size_t n, const char **from)
{
    static uint8_t seen[EMBLEM_BYTES];
    static char nm[64];
    static const char *fr;
    int have = s_place_named;
    s_place_named = 1;
    if (!have || memcmp(seen, pic, EMBLEM_BYTES)) {
        int shelf, i;
        memcpy(seen, pic, EMBLEM_BYTES);
        if (eshelf_find(pic, &shelf, &i) == 0) {
            eshelf_name(shelf, i, nm, sizeof nm);
            fr = s_shelf_title[shelf];
        } else
            snprintf(nm, sizeof nm, "Emblem"), fr = NULL;
    }
    snprintf(name, n, "%s", nm);
    *from = fr;
}

const char *gemb_title(void) { return E.view == V_PLACE ? "PLACE" : "EMBLEM"; }
static void draw_place(float x0, float y0, float x1, float y1, float a)
{
    (void)y1;
    const emblem_slot *s = &E.set.slot[E.slot];
    char head[24], v[48], name[64], from[48];
    /* the title: PLACE (the panel's own, gemb_title) and the slot after it, smaller */
    snprintf(head, sizeof head, "SLOT %d", E.slot + 1);
    m2_tx(x0 + 32 + m2_tw(MENU_DISPLAY, gemb_title(), 40) + 16, y0 - 14, MENU_DISPLAY, head, 28, 0, DIM);
    /* the picture, its name and where it is from */
    const float ps = 76, py = y0 + 18;
    picture(s->pic, x0 + 24, py, x0 + 24 + ps, py + ps, a, 0);
    const char *fr;
    place_name(s->pic, name, sizeof name, &fr);
    if (fr)
        snprintf(from, sizeof from, "from %s", fr);
    else
        snprintf(from, sizeof from, "on this machine");
    const float nx = x0 + 24 + ps + 20, nw = x1 - 24 - nx;
    if (m2_tw(MENU_UI, name, 30) > nw) {      /* (a long name: cut, "..." after it; at a character's start) */
        size_t k = strlen(name);
        char t[72];
        snprintf(t, sizeof t, "%s", name);
        while (k > 1) {
            do
                k--;
            while (k > 1 && ((unsigned char)name[k] & 0xC0u) == 0x80u);
            snprintf(t, sizeof t, "%.*s...", (int)k, name);
            if (m2_tw(MENU_UI, t, 30) <= nw)
                break;
        }
        snprintf(name, sizeof name, "%s", t);
    }
    m2_tx(nx, py + 22, MENU_UI, name, 30, 0, WHITE);
    m2_tx(nx, py + 58, MENU_UI, from, 28, 0, DIM);
    /* the driver's tree: under garage/emblem: the slot, the picture's name, a row a control by key, DONE */
    mt_node("slot", MT_TEXT, head, 0, 0, NULL);
    mt_node("picture", MT_TEXT, name, 0, 0, from);
    /* the rows: the pad's controls (the keys' on a keyboard), each clickable where the pointer has a use */
    E.panel_x0 = x0;
    float y = y0 + PLACE_ROW0;
    char tv[32];
    snprintf(tv, sizeof tv, "%d\xC2\xB0  %d\xC2\xB0", (int)lroundf(wrap180f(deg_of(s->turn))), (int)lroundf(deg_of(s->tilt)));
    row(x0, x1, y, MENU_GLYPH_STICK, "Turn, tilt", tv, 0);
    m2_hit(E.hit_base + K_TURN, x0 + 12, y - 26, x1 - 12, y + 26);   /* (dragged: across turns, up and down tilts) */
    mt_node("turn", MT_ROW, "Turn, tilt", E.hit_base + K_TURN, 0, tv);
    y += PLACE_ROW;
    row(x0, x1, y, MENU_BTN_CLEFT | MENU_BTN_CRIGHT, "Move", NULL, 0);
    mt_node("move", MT_TEXT, "Move", 0, 0, NULL);
    y += PLACE_ROW;
    snprintf(v, sizeof v, "%d%%", (int)(s->size / EMBLEM_SIZE_MAX * 100 + 0.5f));
    row(x0, x1, y, MENU_BTN_X | MENU_BTN_Y, "Size", v, 0);
    m2_hit(E.hit_base + K_SIZEROW, x0 + 12, y - 26, x1 - 12, y + 26);   /* (the wheel steps it, dragged across it sizes) */
    mt_node("size", MT_SLIDER, "Size", E.hit_base + K_SIZEROW, 0, v);
    if (parts_of() > 1) {
        y += PLACE_ROW;
        row(x0, x1, y, MENU_BTN_L | MENU_BTN_R, "Part", part_word(s->part), 1);
        m2_hit(E.hit_base + K_PART, x0 + 12, y - 26, x1 - 12, y + 26);
        mt_node("part", MT_CHOICE, "Part", E.hit_base + K_PART, 0, part_word(s->part));
    }
    y += PLACE_ROW;
    row(x0, x1, y, MENU_BTN_Z, "Flip", s->flip ? "On" : "Off", 0);
    m2_hit(E.hit_base + K_FLIP, x0 + 12, y - 26, x1 - 12, y + 26);
    mt_node("flip", MT_SWITCH, "Flip", E.hit_base + K_FLIP, MT_IF(s->flip, MT_CHECKED), s->flip ? "On" : "Off");
    y += PLACE_ROW;
    /* the D-pad's views (a keyboard's arrows turn and tilt: no glyph then, the chips over the scene click) */
    row(x0, x1, y, menu_glyphs_keyboard() ? 0 : MENU_BTN_LEFT | MENU_BTN_RIGHT, "View",
        E.cam == CAM_FREE ? "YOURS" : E.cam == CAM_FACE ? "FACE" : E.view_at >= 0 ? s_views[E.view_at].word : "FREE", 1);
    m2_hit(E.hit_base + K_VIEWROW, x0 + 12, y - 26, x1 - 12, y + 26);
    mt_node("view", MT_CHOICE, "View", E.hit_base + K_VIEWROW, 0,
            E.cam == CAM_FREE ? "YOURS" : E.cam == CAM_FACE ? "FACE" : E.view_at >= 0 ? s_views[E.view_at].word : "FREE");
    y += PLACE_ROW;                           /* the face: D-pad Down (F on a keyboard, a click on the machine) */
    row(x0, x1, y, menu_glyphs_keyboard() ? 0 : MENU_BTN_DOWN, "Square to the face", menu_glyphs_keyboard() ? "F" : NULL, 0);
    m2_hit(E.hit_base + K_FACE, x0 + 12, y - 26, x1 - 12, y + 26);
    mt_node("face", MT_BUTTON, "Square to the face", E.hit_base + K_FACE, 0, NULL);
    y += PLACE_ROW;                           /* Snap's switch (Shift turns it round for the moment) */
    row(x0, x1, y, 0, "Snap", gemb_snap() ? "15\xC2\xB0" : "Off", 0);
    m2_hit(E.hit_base + K_SNAP, x0 + 12, y - 26, x1 - 12, y + 26);
    mt_node("snap", MT_SWITCH, "Snap", E.hit_base + K_SNAP, MT_IF(gemb_snap(), MT_CHECKED), gemb_snap() ? "15\xC2\xB0" : "Off");
    if (gemb_snap())
        m2_ring(x1 - 24 - m2_tw(MENU_UI, "15\xC2\xB0", 30) - 14, y - 22, x1 - 12, y + 22, 6, 2, GREEN);
    /* a line a few seconds (a face that looks down, nothing there, undone ...), then DONE: the screen's one green plate */
    y += 64;
    if (E.note[0] && E.t - E.note_t < 4.0) {
        int st[4];
        const int lines = mui_wrap(MENU_UI, E.note, 28, x1 - x0 - 48, st, 3);
        for (int i = 0; i < lines; i++) {
            char ln[100];
            const int e = i + 1 < lines ? st[i + 1] : (int)strlen(E.note);
            snprintf(ln, sizeof ln, "%.*s", e - st[i], E.note + st[i]);
            m2_tx(x0 + 24, y + i * 34, MENU_UI, ln, 28, 0, WHITE);
        }
        mt_node("note", MT_TEXT, E.note, 0, 0, NULL);
    }
    y += 2 * 34;
    const float pw = 180, ph = 52, pyd = y + 36;
    const float pl = x1 - 24 - pw - ph * MT.plate_lean / 2;
    m2_plate(pl, pyd, pw, ph, GREEN);
    m2_tx(pl + pw / 2, pyd, MENU_DISPLAY, "DONE", 34, 2, BLACK);
    m2_hit(E.hit_base + K_DONE, pl - ph * MT.plate_lean / 2, pyd - ph / 2, pl + pw + ph * MT.plate_lean / 2, pyd + ph / 2);
    mt_node("done", MT_BUTTON, "DONE", E.hit_base + K_DONE, 0, NULL);
}
/* PLACE's panel's bottom (gemb_bottom): the rows, the note's room and DONE as draw_place lays them */
static float place_bottom(float x0, float y0, float x1)
{
    (void)x0, (void)x1;
    const float rows = parts_of() > 1 ? 8.0f : 7.0f;
    return y0 + PLACE_ROW0 + (rows - 1) * PLACE_ROW + 64 + 2 * 34 + 36 + 26 + 28;
}
/* the mouse's and the keyboard's controls over the scene's lower left (a card on Direction D's well), while the keys or
 * the pointer were used last (a pad player sees none) */
static void card(const char *const (*pairs)[2], int n, float a)
{
    if (menu_gx_mask_pass || a < 0.02f)   /* (the station folded away, closed: none, as its view says nothing then) */
        return;
    /* the chip, over the scene's lower left above the hints: "? Shortcuts" (Figma's and Photoshop's way: a list a key
     * away, not over the work); shown with a keyboard or a pointer in use; a click or ? opens the card above it */
    if (!E.card && !menu_glyphs_keyboard() && !(E.ptr_ok && E.t - E.ptr_moved_t < 20.0))
        return;
    const float x0 = 72, cy = 966, ch = 44, kq = m2_tw(MENU_UI, "?", 28) + 20;
    const char *word = E.card ? "Hide shortcuts" : "Shortcuts";
    const float cw = kq + 12 + m2_tw(MENU_UI, word, 28) + 20;
    const uint32_t back = 0x0B0C0B00u | (uint32_t)(0xD8 * a);
    m2_rrect(x0, cy - ch / 2, x0 + cw, cy + ch / 2, 8, back);
    m2_rrect(x0 + 6, cy - ch / 2 + 6, x0 + 6 + kq, cy + ch / 2 - 6, 5, CELL);
    m2_tx(x0 + 6 + kq / 2, cy, MENU_UI, "?", 28, 2, WHITE);
    m2_tx(x0 + 6 + kq + 12, cy, MENU_UI, word, 28, 0, E.card ? WHITE : DIM);
    m2_hit(E.hit_base + K_KEYS, x0, cy - ch / 2, x0 + cw, cy + ch / 2);
    mt_node("shortcuts", MT_BUTTON, word, E.hit_base + K_KEYS, MT_IF(E.card, MT_OPEN), NULL);
    if (!E.card)
        return;
    /* the card: two columns, each as wide as its own keys and words */
    const int cols = n > 7 ? 2 : 1, per = (n + cols - 1) / cols;
    const float lh = 34, pad = 18, gap = 40;
    float kw[2] = {0, 0}, dw[2] = {0, 0};
    for (int i = 0; i < n; i++) {
        const int c = i / per;
        kw[c] = fmaxf(kw[c], m2_tw(MENU_UI, pairs[i][0], 28));
        dw[c] = fmaxf(dw[c], m2_tw(MENU_UI, pairs[i][1], 28));
    }
    float w = pad * 2 + kw[0] + 16 + dw[0] + (cols == 2 ? gap + kw[1] + 16 + dw[1] : 0);
    const float y1 = cy - ch / 2 - 10, y0 = y1 - pad * 2 - per * lh;
    m2_rrect(x0, y0, x0 + w, y1, 9, back);
    for (int i = 0; i < n; i++) {
        const int c = i / per;
        const float x = x0 + pad + (c ? kw[0] + 16 + dw[0] + gap : 0), y = y0 + pad + lh / 2 + (float)(i % per) * lh;
        m2_tx(x, y, MENU_UI, pairs[i][0], 28, 0, WHITE);
        m2_tx(x + kw[c] + 16, y, MENU_UI, pairs[i][1], 28, 0, DIM);
    }
}
/* PLACE's view chips over the scene, top left (1080ths of the picture; the mockup E3's VIEW row) */
static void draw_views(float a)
{
    (void)a;
    float x = 72;
    const float y = 150;
    m2_tx(x, y, MENU_UI, "VIEW", 28, 0, DIM);
    x += m2_tw(MENU_UI, "VIEW", 28) + 24;
    static const char *const view_key[VIEWS] = {"top", "left", "right", "nose", "tail"};
    mt_push("views", MT_LIST, "VIEW", 0, 0);
    for (int i = 0; i < VIEWS; i++) {
        const float w = m2_tw(MENU_DISPLAY, s_views[i].word, 28) + 36;
        m2_rrect(x, y - 24, x + w, y + 24, 6, CELL);
        if (i == E.view_at)
            m2_ring(x - 3, y - 27, x + w + 3, y + 27, 8, 3, GREEN);
        m2_tx(x + w / 2, y, MENU_DISPLAY, s_views[i].word, 28, 2, i == E.view_at ? WHITE : DIM);
        m2_hit(E.hit_base + K_VIEW + i, x, y - 24, x + w, y + 24);
        mt_node(view_key[i], MT_TAB, s_views[i].word, E.hit_base + K_VIEW + i, MT_IF(i == E.view_at, MT_SELECTED), NULL);
        x += w + 10;
    }
    mt_pop();
}

/* PLACE: where the picture lands, drawn as its projector (the approved sheet's E3: a small emblem is found at a
 * glance): the square where the projector's middle ray enters the part's box, corner handles in the accent, and its
 * four edges on toward the target, fading. (Not tested against the machine's depth: the scene's depth is gone by the
 * time the menu draws, after the frame's copies; so the edges fade out instead of stopping at the machine.) */
static void cam_point(const float mv[12], const float p[3], float c[3])
{
    for (int i = 0; i < 3; i++)
        c[i] = mv[4 * i] * p[0] + mv[4 * i + 1] * p[1] + mv[4 * i + 2] * p[2] + mv[4 * i + 3];
}
static int cam_screen(const float lens[3], const float c[3], float o[2])
{
    const float d = -c[2];
    if (d < 0.01f)
        return 0;
    o[0] = (lens[0] * c[0] / d - lens[1] + 1.0f) * 540.0f * lens[2], o[1] = (1.0f - lens[0] * lens[2] * c[1] / d) * 540.0f;
    return 1;
}
#define BEAM_STEPS 8
static void draw_place_frame(float a)
{
    E.pq_ok = 0;
    float mv[12], lens[3], nq[4][3], fq[4][3], lo[3], hi[3];
    const int has_box = box(E.set.slot[E.slot].part, lo, hi) == 0;
    if (!garage_stand_emblem_frame(E.slot, has_box ? lo : NULL, has_box ? hi : NULL, mv, lens, nq, fq))
        return;
    float q[4][2], beam[4][BEAM_STEPS + 1][2];
    for (int c = 0; c < 4; c++)
        for (int k = 0; k <= BEAM_STEPS; k++) {
            const float t = (float)k / BEAM_STEPS, p[3] = {nq[c][0] + (fq[c][0] - nq[c][0]) * t,
                                                           nq[c][1] + (fq[c][1] - nq[c][1]) * t,
                                                           nq[c][2] + (fq[c][2] - nq[c][2]) * t};
            float cp[3];
            cam_point(mv, p, cp);
            if (!cam_screen(lens, cp, beam[c][k]))
                return;
        }
    for (int c = 0; c < 4; c++)
        q[c][0] = beam[c][0][0], q[c][1] = beam[c][0][1];
    /* (kept for the pointer: the square dragged moves the picture along its own sides, gemb_pointer) */
    memcpy(E.pq, q, sizeof q);
    float d0[3], d1[3];
    for (int i = 0; i < 3; i++)
        d0[i] = nq[1][i] - nq[0][i], d1[i] = nq[0][i] - nq[3][i];
    E.pside[0] = sqrtf(d0[0] * d0[0] + d0[1] * d0[1] + d0[2] * d0[2]);
    E.pside[1] = sqrtf(d1[0] * d1[0] + d1[1] * d1[1] + d1[2] * d1[2]);
    E.pq_ok = 1;
    {
        float lo2[2] = {q[0][0], q[0][1]}, hi2[2] = {q[0][0], q[0][1]};
        for (int c = 1; c < 4; c++)
            for (int i = 0; i < 2; i++)
                lo2[i] = fminf(lo2[i], q[c][i]), hi2[i] = fmaxf(hi2[i], q[c][i]);
        m2_hit(E.hit_base + K_MOVE, lo2[0] - 24, lo2[1] - 24, hi2[0] + 24, hi2[1] + 24);
        /* (the driver's tree: the square on the machine, its corners' handles and its knob, from their regions) */
        mt_node("square", MT_IMAGE, NULL, E.hit_base + K_MOVE, MT_IF(E.drag == K_MOVE, MT_BUSY), NULL);
    }
    const uint32_t mark = (GREEN & 0xFFFFFF00u) | (uint32_t)(0xFF * a);
    const uint32_t line = (WHITE & 0xFFFFFF00u) | (uint32_t)(0x90 * a);
    for (int c = 0; c < 4; c++)
        for (int k = 0; k < BEAM_STEPS; k++) {
            const float f = 1.0f - ((float)k + 0.5f) / BEAM_STEPS;
            m2_line(beam[c][k][0], beam[c][k][1], beam[c][k + 1][0], beam[c][k + 1][1], 2.0f,
                    (GREEN & 0xFFFFFF00u) | (uint32_t)(0xB0 * a * f * f));
        }
    for (int c = 0; c < 4; c++) {
        const float *p = q[c], *n = q[(c + 1) & 3];
        m2_line(p[0], p[1], n[0], n[1], 2.0f, line);
    }
    for (int c = 0; c < 4; c++) {
        const float *p = q[c], *n = q[(c + 1) & 3], *b = q[(c + 3) & 3];
        const float ln = hypotf(n[0] - p[0], n[1] - p[1]), lb = hypotf(b[0] - p[0], b[1] - p[1]);
        if (ln < 1 || lb < 1)
            continue;
        const float hn = fminf(fmaxf(ln * 0.22f, 10.0f), 28.0f), hb = fminf(fmaxf(lb * 0.22f, 10.0f), 28.0f);
        m2_line(p[0], p[1], p[0] + (n[0] - p[0]) * hn / ln, p[1] + (n[1] - p[1]) * hn / ln, 5.0f, mark);
        m2_line(p[0], p[1], p[0] + (b[0] - p[0]) * hb / lb, p[1] + (b[1] - p[1]) * hb / lb, 5.0f, mark);
    }
    /* the handles (the pointer's): a corner each, dragged it sizes the picture; the knob over the top edge's middle,
     * dragged it turns it (Figma's and PowerPoint's: square corners, a round knob on a stem). White rim, the accent
     * inside; the one held larger. Hit regions over the square's own (they come after: on top) */
    const int held = E.drag;
    for (int c = 0; c < 4; c++) {
        const float r = held == K_HANDLE + c ? 10.0f : 8.0f, ri = r - 3.0f;
        m2_rrect(q[c][0] - r, q[c][1] - r, q[c][0] + r, q[c][1] + r, 2.5f, (WHITE & 0xFFFFFF00u) | (uint32_t)(0xFF * a));
        m2_rrect(q[c][0] - ri, q[c][1] - ri, q[c][0] + ri, q[c][1] + ri, 1.5f, mark);
        m2_hit(E.hit_base + K_HANDLE + c, q[c][0] - 20, q[c][1] - 20, q[c][0] + 20, q[c][1] + 20);
        mt_node(mt_k("handle_%d", c), MT_BUTTON, NULL, E.hit_base + K_HANDLE + c, MT_IF(held == K_HANDLE + c, MT_BUSY), NULL);
    }
    const float cx = (q[0][0] + q[1][0] + q[2][0] + q[3][0]) / 4, cy = (q[0][1] + q[1][1] + q[2][1] + q[3][1]) / 4;
    const float mx = (q[0][0] + q[1][0]) / 2, my = (q[0][1] + q[1][1]) / 2;
    const float ox = mx - cx, oy = my - cy, ol = hypotf(ox, oy);
    if (ol > 1) {
        const float kx = mx + ox / ol * 44, ky = my + oy / ol * 44;
        m2_line(mx, my, kx, ky, 2.0f, line);
        m2_disc(kx, ky, held == K_ROT ? 12.0f : 10.0f, (WHITE & 0xFFFFFF00u) | (uint32_t)(0xFF * a));
        m2_disc(kx, ky, held == K_ROT ? 9.0f : 7.0f, mark);
        m2_hit(E.hit_base + K_ROT, kx - 22, ky - 22, kx + 22, ky + 22);
        mt_node("knob", MT_BUTTON, NULL, E.hit_base + K_ROT, MT_IF(held == K_ROT, MT_BUSY), NULL);
    }
}

/* ---- DRAW (E4): a 64 x 64 canvas, the tools of menu_emblem_canvas.h ---- */
static const char *const s_tool_word[ETOOLS] = {"PEN", "LINE", "BOX", "CIRCLE", "FILL", "DROPPER", "ERASE", "MOVE"};
/* the picture's actions (chips under the canvas, and the pad's MORE sheet): emblem-flow step 8 */
enum { PICT_ROTATE, PICT_FLIP, PICT_CLEAR, PICT_SAMPLE, PICTS };
static const char *const s_pict_word[PICTS] = {"ROTATE", "FLIP", "CLEAR", "SAMPLE"};
enum { SHEET_MORE = 1, SHEET_SAMPLES };
enum { MORE_GRID = PICTS, MORE_SHAPES, MORE_SEE, MORES };   /* MORE's rows: the picture's actions, GRID, SHAPES,
                                                             * SEE-THROUGH; then the recent colours, a row of 8 */
/* see-through in the game's four steps (0, 15, 40, 70 per cent), as the alpha the pen lays (menu_emblem_canvas.h
 * ecanvas_colour keeps 3 bits of it under 0xE0) */
static const uint8_t s_see_alpha[4] = {0xFF, 0xD9, 0x99, 0x4D};
static const char *const s_see_word[4] = {"0", "15", "40", "70"};
__attribute__((weak)) int app_settings_emblem_colours_get(uint32_t out[8]);   /* app_core.h */
__attribute__((weak)) int app_settings_emblem_colours_put(const uint32_t in[8], int n);
/* the recent colours: read once; a colour used goes first (kept in settings.json) */
static void recent_read(void)
{
    if (E.recent_read)
        return;
    E.recent_read = 1;
    E.recent_n = app_settings_emblem_colours_get ? app_settings_emblem_colours_get(E.recent) : 0;
}
static void recent_push(uint32_t rgb)
{
    recent_read();
    rgb &= 0xFFFFFF00u;
    int i = 0;
    while (i < E.recent_n && ecanvas_colour(E.recent[i] | 0xFFu) != ecanvas_colour(rgb | 0xFFu))
        i++;                              /* (one the canvas lays the same counts as that one) */
    if (i == 0 && E.recent_n > 0)
        return;                           /* (already the newest) */
    if (i == E.recent_n && E.recent_n < 8)
        E.recent_n++;
    for (int j = i < 8 ? i : 7; j > 0; j--)
        E.recent[j] = E.recent[j - 1];
    E.recent[0] = rgb;
    if (app_settings_emblem_colours_put)
        app_settings_emblem_colours_put(E.recent, E.recent_n);
}
enum { SAMPLE_COLS = 8 };
static const int s_pen_sizes[4] = {1, 2, 3, 5};          /* the pen's sizes in texels (emblem-flow step 7) */
static int shaping(void) { return E.tool == ETOOL_LINE || E.tool == ETOOL_BOX || E.tool == ETOOL_CIRCLE; }
/* a LINE, BOX or CIRCLE from the first end (a circle's middle) to the cursor, as the tool is set (filled or not) */
static void shape_lay(uint16_t v)
{
    if (E.tool == ETOOL_LINE)
        ecanvas_line(&E.cv, E.ax, E.ay, E.cx, E.cy, v);
    else if (E.tool == ETOOL_CIRCLE)
        ecanvas_circle(&E.cv, E.ax, E.ay, E.cx, E.cy, v, E.filled);
    else if (E.filled)
        ecanvas_box_fill(&E.cv, E.ax, E.ay, E.cx, E.cy, v);
    else
        ecanvas_box(&E.cv, E.ax, E.ay, E.cx, E.cy, v);
}
/* DROPPER: the pen takes the texel's colour (a clear texel: nothing), then the PEN again */
static void dropper_take(void)
{
    const uint16_t v = E.cv.px[E.cy * ECANVAS_SIZE + E.cx];
    if (v != ECANVAS_CLEAR) {
        const uint32_t c = ecanvas_rgba(v);
        const int al = (int)(c & 0xFFu);
        int best = 0;
        for (int i = 1; i < 4; i++)           /* (the nearest step to the texel's alpha) */
            if (abs(al - s_see_alpha[i]) < abs(al - s_see_alpha[best]))
                best = i;
        E.rgb = c & 0xFFFFFF00u, E.see = best;
        recent_push(E.rgb);
    }
    E.tool = ETOOL_PEN;
}
static void pen_size_step(int d)
{
    int i = 0;
    while (i < 3 && s_pen_sizes[i] < E.cv.pen)
        i++;
    i += d;
    E.cv.pen = s_pen_sizes[i < 0 ? 0 : i > 3 ? 3 : i];
}
/* the zoomed view: its span in texels; kept on the cursor (a texel's margin) and inside the canvas */
static int view_span(void) { return ECANVAS_SIZE / (E.zoom > 1 ? E.zoom : 1); }
static void view_keep(void)
{
    const int sp = view_span();
    if (E.cx < E.vx + 1)
        E.vx = E.cx - 1;
    if (E.cx > E.vx + sp - 2)
        E.vx = E.cx - sp + 2;
    if (E.cy < E.vy + 1)
        E.vy = E.cy - 1;
    if (E.cy > E.vy + sp - 2)
        E.vy = E.cy - sp + 2;
    E.vx = E.vx < 0 ? 0 : E.vx > ECANVAS_SIZE - sp ? ECANVAS_SIZE - sp : E.vx;
    E.vy = E.vy < 0 ? 0 : E.vy > ECANVAS_SIZE - sp ? ECANVAS_SIZE - sp : E.vy;
}
/* the zoom stepped (1, 2, 4), the texel (fx, fy) kept where it is on the screen */
static void zoom_step(int d, int fx, int fy)
{
    const int z = d > 0 ? (E.zoom >= 2 ? 4 : 2) : (E.zoom <= 2 ? 1 : 2);
    if (z == E.zoom)
        return;
    const float fr_x = (float)(fx - E.vx) / view_span(), fr_y = (float)(fy - E.vy) / view_span();
    E.zoom = z;
    E.vx = fx - (int)(fr_x * view_span() + 0.5f), E.vy = fy - (int)(fr_y * view_span() + 0.5f);
    view_keep();
}
/* a picture's action (each one undo step); SAMPLE opens the samples over the canvas */
static void pict_do(int i)
{
    E.anchor = E.pen = 0;
    if (i == PICT_ROTATE)
        ecanvas_rotate(&E.cv);
    else if (i == PICT_FLIP)
        ecanvas_flip(&E.cv);
    else if (i == PICT_CLEAR) {
        ecanvas_mark(&E.cv);
        memset(E.cv.px, 0, sizeof E.cv.px);
        E.cv.changes++;
    } else if (i == PICT_SAMPLE)
        E.sheet = SHEET_SAMPLES, E.sheet_i = 0;
}
/* the samples' picture `i` laid on the canvas (one undo step) */
static void sample_load(int i)
{
    const uint8_t *pic = eshelf_pic(ESHELF_SAMPLES, i);
    if (!pic)
        return;
    ecanvas_mark(&E.cv);
    const int undo_n = E.cv.undo_n, undo_top = E.cv.undo_top;
    ecanvas_from_pic(&E.cv, pic);                  /* (it forgets the undo steps: given back, the mark's kept) */
    E.cv.undo_n = undo_n, E.cv.undo_top = undo_top;
    E.sheet = 0;
}
static const uint32_t s_pens[4] = {0xFFFFFF00u, 0x10101000u, 0xE0242C00u, 0x2458E000u};   /* the picker's swatches */

/* DRAW opened on `pic` (NULL: a clear canvas) for the slot, from the view B goes back to */
static void draw_open(const uint8_t *pic, int from)
{
    if (pic)
        ecanvas_from_pic(&E.cv, pic);
    else
        ecanvas_clear(&E.cv);
    E.cv.mirror = 0;
    E.view = V_DRAW, E.draw_from = from, E.drawn = 0, E.draw_slot = 0, E.draw_file[0] = 0;
    E.tool = ETOOL_PEN, E.cx = E.cy = ECANVAS_SIZE / 2, E.anchor = E.pen = 0, E.picking = 0, E.dpad_was = 0xF;
    E.zoom = 1, E.vx = E.vy = 0, E.sheet = 0, E.c_was = 0;
    recent_read();
    if (!E.grid_set)
        E.grid = E.grid_set = 1;
    if (E.cv.pen < 1)
        E.cv.pen = 1;                     /* (the size and the shapes' fill kept from the last drawing) */
    if (!E.rgb)
        E.rgb = s_pens[0];
    E.draw_before = E.set.slot[E.slot];
    E.shown_changes = E.cv.changes, E.shown_t = E.t;
}

/* the stand wears the canvas on the slot (its placement kept; a new slot at the paste editor's first) */
static void draw_show(const uint8_t pic[EMBLEM_BYTES])
{
    emblem_slot *s = &E.set.slot[E.slot];
    if (E.draw_before.used)
        *s = E.draw_before, memcpy(s->pic, pic, EMBLEM_BYTES);
    else
        emblem_slot_default(s, pic, 0);
    stand();
}

static void draw_leave(void)
{
    E.set.slot[E.slot] = E.draw_before;
    stand();
    E.view = E.draw_from;
    if (E.view == V_IMPORT)
        E.import_shown = 0, E.import_t = 0;   /* (the stand wears the picture's result again) */
}

/* START (Save, emblem-flow step 6): the drawing saved in MY EMBLEMS (over the file it was opened from, else as a new
 * one). A slot's own picture edited (Y on it) stays on that slot; otherwise "Put it on MACHINE?": yes, on the slot and
 * PLACE; no, the slot as it was and the home on the picture in MY EMBLEMS (gemb_update takes the answer) */
static void ask_put(void);
static void draw_keep(void)
{
    char path[1200];
    ecanvas_to_pic(&E.cv, E.saved);
    const int over = E.draw_file[0] != 0;
    if (over ? estore_emblem_save_over(E.saved, E.draw_file) == 0 : estore_emblem_save(E.saved, path, sizeof path) == 0)
        fprintf(stderr, "emblem: the drawing saved %s %s\n", over ? "over" : "as", over ? E.draw_file : path);
    else
        fprintf(stderr, "emblem: the drawing could not be saved in the emblem folder\n");
    eshelf_refresh();
    if (E.draw_from == V_IMPORT)
        gimp_close();                     /* (the picture made: its screen is done) */
    if (E.draw_slot) {
        draw_show(E.saved);
        keep();
        E.view = V_SLOTS, E.zone = Z_SLOTS;
        return;
    }
    ask_put();
}
/* "Put it on MACHINE?" (default YES) for the picture just saved (E.saved), E.draw_before the slot as it was */
static void ask_put(void)
{
    char q[96], name[48];
    if (E.draw_before.used)
        snprintf(q, sizeof q, "PUT IT ON SLOT %d INSTEAD?", E.slot + 1);
    else {
        garage_name(&E.b, name, sizeof name);
        for (char *c = name; *c; c++)
            *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
        snprintf(q, sizeof q, "PUT IT ON %s?", name);
    }
    mcf_ask_yes(CONFIRM_PUT, q, E.t);
}
/* the answer to "Put it on ...?" */
static void draw_put(int yes)
{
    if (yes) {
        draw_show(E.saved);
        keep();
        E.before = E.draw_before;
        place_open();
        return;
    }
    E.set.slot[E.slot] = E.draw_before;
    stand();
    E.view = V_SLOTS;
    int shelf, i;
    if (eshelf_find(E.saved, &shelf, &i) == 0 && shelf == ESHELF_MINE) {
        shelf_to(ESHELF_MINE);
        E.zone = Z_SHELF, E.sv.pick = i;
        shelf_follow();
    }
}

/* texels the cursor moves this frame, held `n` frames: one at the press, then (after 14 frames) one every other frame,
 * one a frame after 40, two after 90 */
static int cursor_step(int n)
{
    return n == 1 ? 1 : n < 14 ? 0 : n < 40 ? (n & 1) : n < 90 ? 1 : 2;
}

/* the value the tool lays: the pen's colour, or clear for ERASE */
static uint16_t pen_colour(void) { return ecanvas_colour(E.rgb | s_see_alpha[E.see & 3]); }
static uint16_t pen_value(void) { return E.tool == ETOOL_ERASE ? ECANVAS_CLEAR : pen_colour(); }

/* the stand wears the drawing a moment after a change (not every frame of a stroke: each is a depth pass) */
static void draw_preview(double now)
{
    if (E.cv.changes != E.shown_changes && now - E.shown_t >= PREVIEW_EVERY) {
        uint8_t pic[EMBLEM_BYTES];
        ecanvas_to_pic(&E.cv, pic);
        draw_show(pic);
        E.shown_changes = E.cv.changes, E.shown_t = now;
    }
}
/* MORE or SAMPLES over the canvas, from the pad: the stick moves the focus, A does it, B (or the D-pad's Down) closes */
static int sheet_input(uint32_t pr, uint32_t held)
{
    if (pr & MENU_BTN_BACK) {
        E.sheet = 0;
        return GEMB_STAY;
    }
    const int cols = E.sheet == SHEET_SAMPLES ? SAMPLE_COLS : 1;
    const int n = E.sheet == SHEET_SAMPLES ? eshelf_count(ESHELF_SAMPLES) : MORES + E.recent_n;
    const int dx = (held & MENU_BTN_LEFT) ? -1 : (held & MENU_BTN_RIGHT) ? 1 : 0;
    const int dy = (held & MENU_BTN_UP) ? -1 : (held & MENU_BTN_DOWN) ? 1 : 0;
    E.held_sheet = dx || dy ? E.held_sheet + 1 : 0;   /* (opened by the D-pad's Down: below 0 until it is let go) */
    if ((dx || dy) && (E.held_sheet == 1 || (E.held_sheet > 14 && (E.held_sheet & 3) == 0))) {
        int i = E.sheet_i;
        if (E.sheet == SHEET_SAMPLES) {
            if (dx && (i + dx) / cols == i / cols)
                i += dx;
            else if (dy)
                i += dy * cols;
        } else if (i >= MORES) {              /* MORE's recent colours: a row; Up to the rows */
            i = dy < 0 ? MORES - 1 : i + dx;
            if (dy == 0 && (i < MORES || i >= n))
                i = E.sheet_i;
        } else if (dy)
            i += dy;
        else if (i == MORE_SEE)               /* SEE-THROUGH: Left and Right step it */
            E.see = (E.see + 4 + dx) % 4;
        if (i >= 0 && i < n)
            E.sheet_i = i;
    }
    if (pr & MENU_BTN_OK) {
        const uint32_t before = E.cv.changes;
        if (E.sheet == SHEET_SAMPLES)
            sample_load(E.sheet_i);
        else if (E.sheet_i < PICTS) {
            E.sheet = 0;
            pict_do(E.sheet_i);
        } else if (E.sheet_i == MORE_GRID)
            E.grid ^= 1;
        else if (E.sheet_i == MORE_SHAPES)
            E.filled ^= 1;
        else if (E.sheet_i == MORE_SEE)
            E.see = (E.see + 1) % 4;
        else if (E.sheet_i - MORES < E.recent_n) {
            E.rgb = E.recent[E.sheet_i - MORES];
            E.sheet = 0;
        }
        if (E.cv.changes != before)
            E.drawn = 1;
    }
    return GEMB_STAY;
}

static int draw_input(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    if (E.picking) {
        const int r = cpick_input(&E.cp, now, held, pr, repeat);
        if (r == CPICK_KEEP)
            E.rgb = cpick_rgb(&E.cp) & 0xFFFFFF00u, E.picking = 0;
        else if (r == CPICK_BACK || r == CPICK_DROP)
            E.picking = 0;
        if (!E.picking && E.rgb != E.rgb_open)
            recent_push(E.rgb);           /* (a colour kept, by A or by the pointer) */
        return GEMB_STAY;
    }
    if (pr & MENU_BTN_START) {                              /* START: the drawing kept */
        if (!E.sheet)
            draw_keep();
        return GEMB_STAY;
    }
    if ((menu_keys() & MENU_KEY_CTRL) && !E.sheet) {        /* Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z: the canvas's undo and redo */
        if ((pr & MENU_BTN_Z) && !(menu_keys() & MENU_KEY_SHIFT))
            ecanvas_undo(&E.cv);
        else if (pr & (MENU_BTN_Y | MENU_BTN_Z)) {
            if (ecanvas_redo(&E.cv))
                E.drawn = 1;
        }
        if (pr & (MENU_BTN_Y | MENU_BTN_Z))
            E.anchor = E.pen = 0;
        pr &= MENU_BTN_OK | MENU_BTN_BACK, held &= MENU_BTN_OK;
    }
    /* the pad's D-pad (told apart from the keyboard's arrows, which move the cursor): Left / Right the pen's size,
     * Up redo, Down the MORE sheet (the picture's actions, GRID, SHAPES); the C-stick's flick up or down zooms (its
     * left and right turn the machine) */
    struct menu_pad_view pv;
    const int pad = menu_pad_raw(&pv);
    const uint16_t dpad = pad ? (uint16_t)(pv.button & 0xFu) : 0, dpress = (uint16_t)(dpad & ~E.dpad_was);
    E.dpad_was = dpad;
    if (dpad && !E.sheet) {                  /* (in MORE the D-pad moves, as the stick: a list) */
        const uint32_t arrows = ((dpad & 1u) ? MENU_BTN_LEFT : 0) | ((dpad & 2u) ? MENU_BTN_RIGHT : 0) |
                                ((dpad & 4u) ? MENU_BTN_DOWN : 0) | ((dpad & 8u) ? MENU_BTN_UP : 0);
        held &= ~arrows, pr &= ~arrows;
    }
    const float cy_axis = pad ? axis(pv.substick_y) : 0;
    const int c_now = cy_axis > 0.6f ? 1 : cy_axis < -0.6f ? -1 : 0;
    if (c_now && c_now != E.c_was && !E.sheet)
        zoom_step(c_now, E.cx, E.cy);
    E.c_was = c_now;
    if (E.sheet) {
        sheet_input(pr, held);
        draw_preview(now);
        return GEMB_STAY;
    }
    if (dpress & 1u)
        pen_size_step(-1);
    else if (dpress & 2u)
        pen_size_step(1);
    else if (dpress & 4u) {
        E.sheet = SHEET_MORE, E.sheet_i = 0, E.anchor = E.pen = 0;
        E.held_sheet = -100000;               /* (the Down that opened it moves nothing until it is let go) */
        return GEMB_STAY;
    } else if (dpress & 8u) {
        if (ecanvas_redo(&E.cv))
            E.drawn = 1;
        E.anchor = E.pen = 0;
    }
    const int dx = (held & MENU_BTN_LEFT) ? -1 : (held & MENU_BTN_RIGHT) ? 1 : 0;
    const int dy = (held & MENU_BTN_UP) ? -1 : (held & MENU_BTN_DOWN) ? 1 : 0;
    E.held_x = dx ? E.held_x + 1 : 0, E.held_y = dy ? E.held_y + 1 : 0;
    const int nx = E.cx + dx * cursor_step(E.held_x), ny = E.cy + dy * cursor_step(E.held_y);
    E.cx = nx < 1 ? 1 : nx > ECANVAS_SIZE - 2 ? ECANVAS_SIZE - 2 : nx;   /* (the outer ring stays clear: menu_emblem_canvas.h) */
    E.cy = ny < 1 ? 1 : ny > ECANVAS_SIZE - 2 ? ECANVAS_SIZE - 2 : ny;
    if (dx || dy)
        view_keep();
    const uint16_t v = pen_value();
    const uint32_t before = E.cv.changes;
    if (pr & (MENU_BTN_L | MENU_BTN_R)) {
        E.tool = (E.tool + ((pr & MENU_BTN_R) ? 1 : ETOOLS - 1)) % ETOOLS;
        E.anchor = E.pen = 0;
    } else if (pr & MENU_BTN_X) {
        cpick_load(&E.cp, 4, s_pens, CPICK_OWN, E.rgb, E.hit_base);
        E.rgb_open = E.rgb;
        E.picking = 1, E.pen = 0;
    } else if (pr & MENU_BTN_Y) {
        ecanvas_undo(&E.cv);
        E.anchor = E.pen = 0;
    } else if (pr & MENU_BTN_Z)
        E.cv.mirror ^= 1;
    else if (pr & MENU_BTN_BACK) {
        if (E.anchor)
            E.anchor = 0;
        else if (E.drawn)
            mcf_ask(CONFIRM_LEAVE, "LEAVE WITHOUT SAVING THE DRAWING?", E.t);
        else
            draw_leave();
        return GEMB_STAY;
    }
    switch (E.tool) {
    case ETOOL_PEN:
    case ETOOL_ERASE:
        if (pr & MENU_BTN_OK) {
            ecanvas_mark(&E.cv);
            ecanvas_plot(&E.cv, E.cx, E.cy, v);
            E.pen = 1, E.lx = E.cx, E.ly = E.cy;
        } else if (E.pen && (held & MENU_BTN_OK)) {
            if (E.cx != E.lx || E.cy != E.ly)
                ecanvas_line(&E.cv, E.lx, E.ly, E.cx, E.cy, v), E.lx = E.cx, E.ly = E.cy;
        } else if (E.drag != K_CANVAS)                     /* (a pointer's stroke ends at its release: gemb_pointer) */
            E.pen = 0;
        break;
    case ETOOL_LINE:
    case ETOOL_BOX:
    case ETOOL_CIRCLE:
        if (pr & MENU_BTN_OK) {
            if (!E.anchor)
                E.anchor = 1, E.ax = E.cx, E.ay = E.cy;
            else {
                ecanvas_mark(&E.cv);
                shape_lay(v);
                E.anchor = 0;
            }
        }
        break;
    case ETOOL_DROPPER:
        if (pr & MENU_BTN_OK)
            dropper_take();
        break;
    case ETOOL_MOVE:                                        /* A held: the picture follows the cursor */
        if (pr & MENU_BTN_OK) {
            ecanvas_mark(&E.cv);
            E.pen = 1, E.ax = E.cx, E.ay = E.cy;
        } else if (E.pen && (held & MENU_BTN_OK)) {
            if (E.cx != E.lx || E.cy != E.ly)
                ecanvas_move(&E.cv, E.cx - E.ax, E.cy - E.ay);
        } else if (E.drag != K_CANVAS)
            E.pen = 0;
        E.lx = E.cx, E.ly = E.cy;
        break;
    default:
        if (pr & MENU_BTN_OK) {
            ecanvas_mark(&E.cv);
            ecanvas_fill(&E.cv, E.cx, E.cy, v);
        }
        break;
    }
    if (E.cv.changes != before)
        E.drawn = 1;
    draw_preview(now);
    return GEMB_STAY;
}

/* the canvas's image: the texels as RGBA, a LINE's or BOX's shape shown from its first end to the cursor */
static void canvas_image(void)
{
    const int anchor = E.anchor ? 1 + E.ax + 64 * E.ay + 4096 * (E.cx + 64 * E.cy) + (E.filled << 24) + (E.tool << 25) +
                                      (E.cv.pen << 28) : 0;
    if (E.cim && E.cim_changes == E.cv.changes && E.cim_anchor == anchor)
        return;
    if (!E.cim)
        E.cim = menu_gx_image_new(ECANVAS_SIZE, ECANVAS_SIZE, MENU_GX_RGBA8, MENU_GX_NEAREST);
    if (!E.cim)
        return;
    static uint16_t keep[ECANVAS_SIZE * ECANVAS_SIZE];
    const uint32_t changes = E.cv.changes;
    if (anchor) {
        memcpy(keep, E.cv.px, sizeof keep);
        shape_lay(pen_colour());
    }
    static uint8_t rgba[ECANVAS_SIZE * ECANVAS_SIZE * 4];
    for (int i = 0; i < ECANVAS_SIZE * ECANVAS_SIZE; i++) {
        const uint32_t c = ecanvas_rgba(E.cv.px[i]);
        rgba[4 * i] = (uint8_t)(c >> 24), rgba[4 * i + 1] = (uint8_t)(c >> 16), rgba[4 * i + 2] = (uint8_t)(c >> 8),
        rgba[4 * i + 3] = (uint8_t)c;
    }
    if (anchor)
        memcpy(E.cv.px, keep, sizeof keep), E.cv.changes = changes;
    menu_gx_image_write(E.cim, 0, 0, ECANVAS_SIZE, ECANVAS_SIZE, rgba, ECANVAS_SIZE * 4);
    E.cim_changes = changes, E.cim_anchor = anchor;
}

/* DRAW's layout (1080ths; the mockup E2): the canvas left, up to CANVAS_MOST, the tools' column right of it; the panel
 * made wider for it (gemb_panel_left) */
enum { CANVAS_MOST = 512, DRAW_COL = 300, DRAW_PANEL = 900 };
/* a chip: its word, the chosen one ringed green, the focused (hovered) one white; dim when it does nothing now */
static void chip(const char *key, float x0, float y0, float x1, float y1, const char *word, int chosen, int live, int hit,
                 float a)
{
    (void)a;
    mt_node(key, MT_BUTTON, word, E.hit_base + hit, MT_IF(chosen, MT_SELECTED) | MT_IF(!live, MT_DISABLED), NULL);
    m2_rrect(x0, y0, x1, y1, 6, CELL);
    if (chosen)
        m2_ring(x0 - 2, y0 - 2, x1 + 2, y1 + 2, 8, 3, GREEN);
    m2_tx((x0 + x1) / 2, (y0 + y1) / 2, MENU_DISPLAY, word, 28, 2, chosen ? WHITE : live ? 0xC8CAC8FFu : 0x6A6C6AFFu);
    m2_hit(E.hit_base + hit, x0, y0, x1, y1);
}

/* MORE or SAMPLES, over the canvas (side x side at cx0, cy0) */
static void draw_sheet(float cx0, float cy0, float side, float a)
{
    m2_rrect(cx0 - 8, cy0 - 8, cx0 + side + 8, cy0 + side + 8, 10, 0x0B0C0BF4u);
    if (E.sheet == SHEET_SAMPLES) {
        const int n = eshelf_count(ESHELF_SAMPLES);
        const float c = side / SAMPLE_COLS;
        m2_tx(cx0 + 8, cy0 + 22, MENU_DISPLAY, "LOAD A SAMPLE", 30, 0, WHITE);
        m2_tx(cx0 + side - 8, cy0 + 22, MENU_UI, "it replaces the drawing (Y undoes)", 28, 1, DIM);
        for (int i = 0; i < n && i < 48; i++) {
            const float x = cx0 + (i % SAMPLE_COLS) * c, y = cy0 + 48 + (i / SAMPLE_COLS) * c;
            if (y + c > cy0 + side + 8)
                break;
            m2_rrect(x + 3, y + 3, x + c - 3, y + c - 3, 6, CELL);
            picture_image(eshelf_image(ESHELF_SAMPLES, i), x + 7, y + 7, x + c - 7, y + c - 7, a, 0);
            m2_hit(E.hit_base + K_SAMPLE + i, x, y, x + c, y + c);
            mt_node(mt_k("sample_%d", i), MT_ITEM, NULL, E.hit_base + K_SAMPLE + i, MT_IF(i == E.sheet_i, MT_FOCUSED), NULL);
            if (i == E.sheet_i)
                m2_ring(x, y, x + c, y + c, 8, 3, WHITE);
        }
        return;
    }
    m2_tx(cx0 + 16, cy0 + 26, MENU_DISPLAY, "MORE", 30, 0, WHITE);
    static const char *const s_word[MORES] = {"ROTATE A QUARTER", "FLIP LEFT TO RIGHT", "CLEAR", "LOAD A SAMPLE", "GRID",
                                              "SHAPES", "SEE-THROUGH"};
    char see[8];
    snprintf(see, sizeof see, "%s%%", s_see_word[E.see & 3]);
    for (int i = 0; i < MORES; i++) {
        const float y = cy0 + 70 + i * 56;
        m2_rrect(cx0 + 8, y - 24, cx0 + side - 8, y + 24, 6, CELL);
        m2_tx(cx0 + 28, y, MENU_DISPLAY, s_word[i], 30, 0, WHITE);
        const char *v = i == MORE_GRID ? (E.grid ? "On" : "Off") : i == MORE_SHAPES ? (E.filled ? "Filled" : "Outline")
                      : i == MORE_SEE ? see : NULL;
        if (v)
            m2_tx(cx0 + side - 28, y, MENU_UI, v, 30, 1, WHITE);
        if (i == E.sheet_i)
            m2_ring(cx0 + 5, y - 27, cx0 + side - 5, y + 27, 8, 3, WHITE);
        m2_hit(E.hit_base + K_MORE + i, cx0 + 8, y - 24, cx0 + side - 8, y + 24);
        static const char *const more_key[MORES] = {"rotate", "flip", "clear", "sample", "grid", "shapes", "see"};
        mt_node(more_key[i], MT_ROW, s_word[i], E.hit_base + K_MORE + i, MT_IF(i == E.sheet_i, MT_FOCUSED), v);
    }
    /* the recent colours, a row under them */
    const float ry = cy0 + 70 + MORES * 56 + 4, rw = (side - 16 - 7 * 8) / 8;
    m2_tx(cx0 + 16, ry, MENU_UI, E.recent_n ? "RECENT COLOURS" : "RECENT COLOURS: none yet", 28, 0, DIM);
    for (int i = 0; i < E.recent_n; i++) {
        const float x = cx0 + 8 + i * (rw + 8), y = ry + 24;
        m2_rrect(x, y, x + rw, y + 40, 6, E.recent[i] | (uint32_t)(255 * a));
        if (MORES + i == E.sheet_i)
            m2_ring(x - 3, y - 3, x + rw + 3, y + 43, 8, 3, WHITE);
        m2_hit(E.hit_base + K_MORE + MORES + i, x, y, x + rw, y + 40);
        mt_node(mt_k("recent_%d", i), MT_ITEM, NULL, E.hit_base + K_MORE + MORES + i, MT_IF(MORES + i == E.sheet_i, MT_FOCUSED),
                mt_k("#%06X", E.recent[i] >> 8));
    }
}

static void draw_draw(float x0, float y0, float x1, float y1, float a)
{
    (void)y1;
    char head[80];
    const char *title = E.draw_file[0] || E.draw_slot ? "EDIT EMBLEM" : "NEW EMBLEM";
    if (E.draw_file[0])
        snprintf(head, sizeof head, "%s", E.draw_file);
    else
        snprintf(head, sizeof head, "live on slot %d", E.slot + 1);
    m2_tx(x0 + 24, y0 + 40, MENU_DISPLAY, title, 36, 0, WHITE);
    m2_tx(x0 + 40 + m2_tw(MENU_DISPLAY, title, 36), y0 + 40, MENU_UI, head, 30, 0, DIM);
    /* the driver's tree: under garage/emblem: the canvas, its switches, the picture's actions, tools/, sizes/, the
     * colour and recent colours, see/, UNDO, REDO, SAVE; MORE or SAMPLES over it (sheet/); the pens' colour picker */
    mt_node("title", MT_TEXT, title, 0, 0, head);
    if (E.picking) {
        cpick_draw(&E.cp, x0 + 24, y0 + 90, x1 - x0 - 48, E.t);
        return;
    }
    /* the canvas, as large as the panel lets it be beside the tools' column; zoomed, the part the view holds */
    const float side = fminf((float)CANVAS_MOST, x1 - x0 - 48 - 32 - DRAW_COL), cx0 = x0 + 24, cy0 = y0 + 76;
    const int sp = view_span();
    const float t = side / sp;
    E.cv_x0 = cx0, E.cv_y0 = cy0, E.cv_t = t;
    if (!E.sheet)
        m2_hit(E.hit_base + K_CANVAS, cx0, cy0, cx0 + side, cy0 + side);
    mt_node("canvas", MT_IMAGE, NULL, E.sheet ? 0 : E.hit_base + K_CANVAS, MT_IF(!E.sheet, MT_FOCUSED),
            mt_k("x %d y %d", E.cx, E.cy));
    m2_tree_rect(cx0, cy0, cx0 + side, cy0 + side);
    m2_checker(cx0, cy0, cx0 + side, cy0 + side, 8, 0x2A2C2A00u | (uint32_t)(255 * a),   /* (clear texels over it) */
               0x1A1C1A00u | (uint32_t)(255 * a));
    canvas_image();
    if (E.cim && !menu_gx_mask_pass) {
        const float uv[4] = {(float)E.vx / ECANVAS_SIZE, (float)E.vy / ECANVAS_SIZE, (float)(E.vx + sp) / ECANVAS_SIZE,
                             (float)(E.vy + sp) / ECANVAS_SIZE};
        menu_gx_image_rect(m2_x_efb(cx0), m2_y_efb(cy0), m2_x_efb(cx0 + side), m2_y_efb(cy0 + side), E.cim, uv,
                           0xFFFFFF00u | (uint32_t)(255 * a));
    }
    /* the grid: each texel's edge faint, every eighth stronger */
    if (E.grid)
        for (int i = 1; i < sp; i++) {
            const int eighth = ((E.vx + i) & 7) == 0, eighth_y = ((E.vy + i) & 7) == 0;
            m2_line(cx0 + i * t, cy0, cx0 + i * t, cy0 + side, 1, 0xFFFFFF00u | (uint32_t)((eighth ? 0x38 : 0x14) * a));
            m2_line(cx0, cy0 + i * t, cx0 + side, cy0 + i * t, 1, 0xFFFFFF00u | (uint32_t)((eighth_y ? 0x38 : 0x14) * a));
        }
    const float mid = cx0 + (ECANVAS_SIZE / 2 - E.vx) * t;
    if (E.cv.mirror && mid > cx0 && mid < cx0 + side)
        m2_line(mid, cy0, mid, cy0 + side, 2, (GREEN & 0xFFFFFF00u) | (uint32_t)(0x80 * a));
#define IN_VIEW(X, Y) ((X) >= E.vx && (X) < E.vx + sp && (Y) >= E.vy && (Y) < E.vy + sp)
    if (E.anchor && IN_VIEW(E.ax, E.ay))
        m2_ring(cx0 + (E.ax - E.vx) * t - 2, cy0 + (E.ay - E.vy) * t - 2, cx0 + (E.ax - E.vx + 1) * t + 2,
                cy0 + (E.ay - E.vy + 1) * t + 2, 0, 2, GREEN);
    /* the cursor: the pen's square (one texel for the tools that take one) framed black then white, to show on any
     * colour; with the mirror, its twin thinner */
    const int ps = E.tool == ETOOL_FILL || E.tool == ETOOL_DROPPER || E.tool == ETOOL_MOVE ? 1 : E.cv.pen > 1 ? E.cv.pen : 1;
    const int lo = -(ps - 1) / 2;
    for (int m = 0; m < 1 + (E.cv.mirror && E.tool != ETOOL_MOVE); m++) {
        const int tx = m ? ECANVAS_SIZE - 1 - E.cx - (ps - 1) - 2 * lo : E.cx;
        if (!IN_VIEW(tx + lo, E.cy + lo) && !IN_VIEW(tx + lo + ps - 1, E.cy + lo + ps - 1))
            continue;
        const float qx = cx0 + (tx + lo - E.vx) * t, qy = cy0 + (E.cy + lo - E.vy) * t, qs = ps * t;
        m2_ring(qx - 4, qy - 4, qx + qs + 4, qy + qs + 4, 0, m ? 1.5f : 2, 0x000000FFu);
        m2_ring(qx - 2, qy - 2, qx + qs + 2, qy + qs + 2, 0, m ? 1.5f : 2, WHITE);
    }
#undef IN_VIEW
    /* under the canvas: where the cursor is, ZOOM, GRID, MIRROR (the mockup's line); the picture's actions under it */
    const float ly = cy0 + side + 30, ly2 = ly + 48;
    char at[24];
    snprintf(at, sizeof at, "x %d  y %d", E.cx, E.cy);
    m2_tx(cx0, ly, MENU_UI, at, 28, 0, WHITE);
    {
        char zv[8];
        snprintf(zv, sizeof zv, "%dx", E.zoom);
        const char *words[4][2] = {{"FILLED", E.filled ? "On" : "Off"}, {"ZOOM", zv}, {"GRID", E.grid ? "On" : "Off"},
                                   {"MIRROR", E.cv.mirror ? "On" : "Off"}};
        const int hits[4] = {K_SHAPE, K_ZOOM, K_GRID, K_MIRROR};
        static const char *const keys[4] = {"filled", "zoom", "grid", "mirror"};
        float rx = cx0 + side;
        for (int i = 3; i >= 0; i--) {
            const float vw = m2_tw(MENU_UI, words[i][1], 28), kw = m2_tw(MENU_DISPLAY, words[i][0], 28);
            m2_tx(rx, ly, MENU_UI, words[i][1], 28, 1, WHITE);
            m2_tx(rx - vw - 10, ly, MENU_DISPLAY, words[i][0], 28, 1, DIM);
            m2_hit(E.hit_base + hits[i], rx - vw - 10 - kw - 6, ly - 20, rx + 4, ly + 20);
            mt_node(keys[i], i == 1 ? MT_STEPPER : MT_SWITCH, words[i][0], E.hit_base + hits[i],
                    MT_IF(i != 1 && !strcmp(words[i][1], "On"), MT_CHECKED), words[i][1]);
            rx -= vw + kw + 10 + 30;
        }
    }
    float px = cx0;
    static const char *const pict_key[PICTS] = {"rotate", "flip", "clear", "sample"};
    for (int i = 0; i < PICTS; i++) {
        const float w = m2_tw(MENU_DISPLAY, s_pict_word[i], 28) + 32;
        chip(pict_key[i], px, ly2 - 20, px + w, ly2 + 20, s_pict_word[i], 0, 1, K_PICT + i, a);
        px += w + 10;
    }
    /* the tools' column: TOOL (two a row), SIZE, SHAPES, COLOUR, UNDO / REDO, the SAVE plate */
    const float rx0 = cx0 + side + 32, rx1 = x1 - 24, cw = (rx1 - rx0 - 10) / 2;
    m2_tx(rx0, cy0 + 12, MENU_UI, "TOOL", 28, 0, DIM);
    m2_tx(rx1, cy0 + 12, MENU_UI, "D-pad Down: more", 28, 1, DIM);
    static const char *const tool_key[ETOOLS] = {"pen", "line", "box", "circle", "fill", "dropper", "erase", "move"};
    mt_push("tools", MT_LIST, "TOOL", 0, 0);
    for (int i = 0; i < ETOOLS; i++) {
        const float bx = rx0 + (i & 1) * (cw + 10), by = cy0 + 34 + (i / 2) * 46;
        chip(tool_key[i], bx, by, bx + cw, by + 40, s_tool_word[i], i == E.tool, 1, K_TOOL + i, a);
    }
    mt_pop();
    float y = cy0 + 34 + ((ETOOLS + 1) / 2) * 46 + 22;
    m2_tx(rx0, y, MENU_UI, "SIZE", 28, 0, DIM);
    m2_tx(rx1, y, MENU_UI, "D-pad Left / Right", 28, 1, DIM);
    const int sized = E.tool != ETOOL_FILL && E.tool != ETOOL_DROPPER && E.tool != ETOOL_MOVE &&
                      !(shaping() && E.filled && E.tool != ETOOL_LINE);
    const float sw = (rx1 - rx0 - 30) / 4;
    mt_push("sizes", MT_LIST, "SIZE", 0, 0);
    for (int i = 0; i < 4; i++) {
        char w[4];
        snprintf(w, sizeof w, "%d", s_pen_sizes[i]);
        const float bx = rx0 + i * (sw + 10);
        chip(w, bx, y + 22, bx + sw, y + 62, w, s_pen_sizes[i] == E.cv.pen, sized, K_PENSZ + i, a);
    }
    mt_pop();
    /* COLOUR (the mockup's): the pen's swatch (X, or a click: the picker), the 8 recent colours beside it in two rows;
     * SEE-THROUGH in the game's four steps */
    y += 88;
    m2_tx(rx0, y, MENU_UI, "COLOUR", 28, 0, DIM);
    menu_button_glyph(MENU_BTN_X, rx1 - m2_tw(MENU_UI, "Change", 28) - 30, y, menu_label_cap(MENU_UI, 26), 1.0f);
    m2_tx(rx1, y, MENU_UI, "Change", 28, 1, DIM);
    const float sy = y + 22, ss = 72;
    m2_hit(E.hit_base + K_COLOUR, rx0, sy, rx0 + ss, sy + ss);
    mt_node("colour", MT_BUTTON, "COLOUR", E.hit_base + K_COLOUR, 0, mt_k("#%06X", E.rgb >> 8));
    mt_push("recent", MT_LIST, NULL, 0, 0);
    mt_list(E.recent_n, 0);
    m2_checker(rx0, sy, rx0 + ss, sy + ss, 4, 0x6A6C6A00u | (uint32_t)(255 * a), 0x3A3C3A00u | (uint32_t)(255 * a));
    m2_rrect(rx0, sy, rx0 + ss, sy + ss, 8, E.rgb | (uint32_t)(s_see_alpha[E.see & 3] * a));
    m2_ring(rx0 - 2, sy - 2, rx0 + ss + 2, sy + ss + 2, 9, 3, WHITE);
    const float qx0 = rx0 + ss + 14, qw = (rx1 - qx0 - 3 * 8) / 4, qh = (ss - 8) / 2;
    for (int i = 0; i < 8; i++) {
        const float qx = qx0 + (i & 3) * (qw + 8), qy = sy + (i >> 2) * (qh + 8);
        if (i < E.recent_n) {
            m2_rrect(qx, qy, qx + qw, qy + qh, 6, E.recent[i] | (uint32_t)(255 * a));
            if (E.recent[i] == E.rgb)
                m2_ring(qx - 2, qy - 2, qx + qw + 2, qy + qh + 2, 8, 3, GREEN);
            m2_hit(E.hit_base + K_RECENT + i, qx, qy, qx + qw, qy + qh);
            mt_node(mt_k("%d", i), MT_ITEM, NULL, E.hit_base + K_RECENT + i, MT_IF(E.recent[i] == E.rgb, MT_SELECTED),
                    mt_k("#%06X", E.recent[i] >> 8));
        } else
            m2_ring(qx, qy, qx + qw, qy + qh, 6, 1.5f, 0x3A3C3AFFu);
    }
    mt_pop();
    y = sy + ss + 26;
    m2_tx(rx0, y, MENU_UI, "SEE-THROUGH", 28, 0, DIM);
    mt_push("see", MT_LIST, "SEE-THROUGH", 0, 0);
    for (int i = 0; i < 4; i++) {
        const float bx = rx0 + i * (sw + 10);
        chip(s_see_word[i], bx, y + 22, bx + sw, y + 62, s_see_word[i], E.see == i,
             E.tool != ETOOL_ERASE && E.tool != ETOOL_MOVE, K_SEE + i, a);
    }
    mt_pop();
    static const char *const s_ur[2] = {"UNDO", "REDO"};
    for (int i = 0; i < 2; i++) {
        const float bx = rx0 + i * (cw + 10);
        chip(i ? "redo" : "undo", bx, ly - 20, bx + cw, ly + 20, s_ur[i], 0, i ? E.cv.redo_n > 0 : E.cv.undo_n > 0,
             i ? K_REDO : K_UNDO, a);
    }
    /* SAVE: the screen's one green plate (START) */
    const float pw = 200, ph = 52, py = ly2;
    const float pl = rx1 - pw - ph * MT.plate_lean / 2;
    m2_plate(pl, py, pw, ph, GREEN);
    m2_tx(pl + pw / 2, py, MENU_DISPLAY, "SAVE", 34, 2, BLACK);
    m2_hit(E.hit_base + K_SAVE, pl - ph * MT.plate_lean / 2, py - ph / 2, pl + pw + ph * MT.plate_lean / 2, py + ph / 2);
    mt_node("save", MT_BUTTON, "SAVE", E.hit_base + K_SAVE, 0, NULL);
    if (E.sheet) {
        mt_push("sheet", MT_DIALOG, E.sheet == SHEET_SAMPLES ? "LOAD A SAMPLE" : "MORE", 0, MT_OPEN);
        draw_sheet(cx0, cy0, side, a);
        mt_pop();
    }
}

/* the panel's left edge: DRAW's wider (its canvas and tools' column), the others' as the Garage gives it */
float gemb_panel_left(float x0, float x1)
{
    if (E.view == V_IMPORT)
        return fminf(x0, x1 - DRAW_PANEL);   /* (IMPORT as wide: its view, previews and rows) */
    if (E.view == V_PLACE)
        return fmaxf(x0, x1 - PLACE_PANEL);  /* (PLACE's narrower: mockup E3, the machine and its square larger) */
    if (E.view != V_DRAW || E.picking)
        return x0;
    return fminf(x0, x1 - DRAW_PANEL);
}

/* ---- imports: FILES and PICTURE (menu_garage_import.h) ---- */
/* PICTURE opened on the picture waiting (menu_emblem_import.h), from the view B goes back to; one that came from
 * outside the station (a drop, a paste, a file opened) goes on the first empty slot */
static void import_open(int from)
{
    if (gimp_open(E.t) != 0)
        return;
    if (from == V_SLOTS && E.set.slot[E.slot].used)
        for (int i = 0; i < EMBLEM_SLOTS; i++)
            if (!E.set.slot[i].used) {
                E.slot = i;
                break;
            }
    E.import_from = from;
    E.import_before = E.set.slot[E.slot];
    E.import_shown = 0, E.import_t = 0;
    E.view = V_IMPORT;
}
static void import_leave(void)
{
    E.set.slot[E.slot] = E.import_before;
    stand();
    gimp_close();
    E.view = E.import_from;
}
/* the stand wears the result on the slot (its placement kept; a new slot at the paste editor's first), at most every
 * PREVIEW_EVERY (each a depth pass) */
static void import_show(double now)
{
    uint32_t changes;
    const uint8_t *pic = gimp_result(&changes);
    if (!pic || changes == E.import_shown || now - E.import_t < PREVIEW_EVERY)
        return;
    emblem_slot *s = &E.set.slot[E.slot];
    if (E.import_before.used)
        *s = E.import_before, memcpy(s->pic, pic, EMBLEM_BYTES);
    else
        emblem_slot_default(s, pic, 0);
    stand();
    E.import_shown = changes, E.import_t = now;
}
static int import_input(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    uint8_t pic[EMBLEM_BYTES];
    const int r = gimp_update(now, pr, held, repeat, pic);
    if (r == GIMP_BACK)
        import_leave();
    else if (r == GIMP_DRAW) {
        E.set.slot[E.slot] = E.import_before;
        draw_open(pic, V_IMPORT);
        draw_show(pic);
    } else if (r == GIMP_SAVE) {               /* SAVE EMBLEM (step 12): kept in MY EMBLEMS by its NAME, then "Put it on?" */
        char nm[64], made[64];
        memcpy(E.saved, pic, EMBLEM_BYTES);
        if (estore_emblem_name(gimp_name(), nm, sizeof nm) != 0)
            snprintf(nm, sizeof nm, "Emblem");
        if (estore_emblem_save_as(pic, nm, made, sizeof made) == 0)
            fprintf(stderr, "emblem: the import saved as %s\n", made);
        else
            fprintf(stderr, "emblem: the import could not be saved in the emblem folder\n");
        eshelf_refresh();
        gimp_close();
        E.draw_before = E.import_before, E.draw_slot = 0, E.draw_from = V_SLOTS;
        E.view = V_SLOTS;                      /* (the home behind the question; the stand wears it still) */
        ask_put();
    } else
        import_show(now);
    return GEMB_STAY;
}

/* ---- the station ---- */
/* ---- the pointer (menu_garage_emblem.h gemb_hover): each view's items as the Garage's other rooms have them (hover =
 * focus, a click on the focused one = A, the wheel scrolls), DRAW's colour picker as PAINT's (a colour the pointer sets
 * is the pen's at once, the picker stays open: A or B closes it, or the control line) ---- */
static int picking(void) { return E.view == V_DRAW && E.picking; }
/* a PICK cell's id: the shelf's cell index shown there, -1 none */
static int cell_at(int k) { return eshelf_view_cell_at(&E.sv, k - K_SHELF); }
int gemb_hover(int id, int apply)
{
    const int k = id - E.hit_base;
    if (mcf_asking() >= 0 || k < 0 || k >= K_END)
        return 0;
    if (picking())
        return cpick_hover(&E.cp, id, apply);
    if (k >= K_IMPORT)
        return E.view == V_FILES ? gimp_files_hover(k - K_IMPORT, apply) : E.view == V_IMPORT && gimp_hover(k - K_IMPORT, apply);
    if (E.view == V_SLOTS && E.lib) {
        if (!E.renaming && k >= K_LIB && k < K_LIB + LIBS) {
            if (apply)
                E.lib_i = k - K_LIB;
            return 1;
        }
        return 0;
    }
    if (E.view == V_SLOTS && k >= K_LIBBTN && k < K_LIBBTN + 3)
        return 1;
    if (E.view == V_SLOTS && k >= K_TOP && k < K_TOP + 2) {
        if (apply)
            E.zone = Z_TOP, E.top_i = k - K_TOP;
        return 1;
    }
    if (E.view == V_SLOTS && k >= K_SLOT && k < K_SLOT + EMBLEM_SLOTS) {
        if (apply)
            E.zone = Z_SLOTS, E.slot = k - K_SLOT;
        return 1;
    }
    if (E.view == V_SLOTS && k >= K_SHELF && k < K_SHELF + ESHELVES)
        return 1;
    if (E.view == V_SLOTS && cell_at(k) >= 0) {
        if (apply)
            E.zone = Z_SHELF, E.sv.pick = cell_at(k);
        return 1;
    }
    if (E.view == V_PLACE && k >= K_SIZEROW && k <= K_DONE)
        return k != K_PART || parts_of() > 1;
    if (E.view == V_PLACE && ((k >= K_VIEW && k < K_VIEW + VIEWS) || (k >= K_HANDLE && k <= K_FACE)))
        return 1;
    if (E.view == V_DRAW && E.sheet) {
        const int i = E.sheet == SHEET_MORE ? (k >= K_MORE && k < K_MORE + MORES + E.recent_n ? k - K_MORE : -1)
                                            : (k >= K_SAMPLE && k < K_SAMPLE + 48 ? k - K_SAMPLE : -1);
        if (i >= 0 && apply)
            E.sheet_i = i;
        return i >= 0;
    }
    if (E.view == V_DRAW && (k == K_CANVAS || k == K_COLOUR || (k >= K_TOOL && k < K_DRAW_END)))
        return 1;
    return 0;
}
/* PLACE: the slot changed by the pointer kept in its part's box and worn by the stand, as place_input does */
static void place_moved(const emblem_slot *was)
{
    emblem_slot *s = &E.set.slot[E.slot];
    float lo[3], hi[3];
    if (box(s->part, lo, hi) == 0)
        emblem_slot_clamp(s, lo, hi);
    if (memcmp(was, s, offsetof(emblem_slot, pic)))
        stand();
}
static void place_size(float size)
{
    emblem_slot *s = &E.set.slot[E.slot];
    const emblem_slot was = *s;
    s->size = fminf(fmaxf(size, EMBLEM_SIZE_MIN), EMBLEM_SIZE_MAX);
    place_moved(&was);
}
static void handle_grab(int k, float x, float y);
static uint32_t place_click(int k, int wheel, int up, float x, float y)
{
    emblem_slot *s = &E.set.slot[E.slot];
    const float step = (EMBLEM_SIZE_MAX - EMBLEM_SIZE_MIN) / 20.0f;   /* (the wheel: a 20th of the range a notch) */
    if ((k >= K_HANDLE && k <= K_ROT) || k == K_MOVE) {
        if (wheel)                                            /* the wheel over the square: the view's zoom, as anywhere */
            gui_station_zoom(up ? 1 : -1);
        else
            handle_grab(k, x, y);
        return 0;
    }
    if (k == K_SNAP) {
        if (!wheel)
            E.snap ^= 1, note(E.snap ? "Snap on: 15-degree turns, sizes in 5s, the centre line" : "Snap off (Shift snaps for the moment)");
        return 0;
    }
    if (k == K_FACE) {
        if (!wheel)
            face_ask(0);
        return 0;
    }
    switch (k) {
    case K_SIZEROW:
        if (wheel)
            undo_push(UK_SIZE), place_size(s->size + (up ? step : -step));
        else
            undo_push(UK_ONE), E.drag = K_SIZEROW, E.drag_x = x, E.drag_y = y;
        return 0;
    case K_VIEWROW:
        if (!wheel || up)
            view_set(E.view_at < 0 ? 0 : E.view_at + 1);
        else
            view_set(E.view_at < 0 ? VIEWS - 1 : E.view_at - 1);
        return 0;
    case K_DONE: return wheel ? 0 : MENU_BTN_OK;
    case K_PART: return parts_of() > 1 ? (wheel && up ? MENU_BTN_L : MENU_BTN_R) : 0;
    case K_FLIP: return wheel ? 0 : MENU_BTN_Z;
    case K_TURN:
        if (wheel) {                                          /* a notch a 48th of a turn; snapping, 15 degrees */
            const emblem_slot was = *s;
            undo_push(UK_TURN);
            if (gemb_snap())
                s->turn = ang_of(snap15(deg_of(s->turn)) + (up ? SNAP_DEG : -SNAP_DEG));
            else
                s->turn = (int16_t)(s->turn + (up ? 1 : -1) * (65536 / 48));
            E.cam = CAM_FOLLOW, E.view_at = -1;
            place_moved(&was);
        } else
            undo_push(UK_ONE), E.drag = K_TURN, E.drag_x = x, E.drag_y = y,
            E.t_raw[0] = deg_of(s->turn), E.t_raw[1] = deg_of(s->tilt);
        return 0;
    default: return 0;
    }
}
/* PLACE's drags, each frame the button is held */
static void place_drag(float x, float y)
{
    emblem_slot *s = &E.set.slot[E.slot];
    const emblem_slot was = *s;
    const float dx = x - E.drag_x, dy = y - E.drag_y;
    E.drag_x = x, E.drag_y = y;
    if (E.drag == K_SIZEROW) {                                /* across: the whole range in 400 */
        place_size(s->size + dx * (EMBLEM_SIZE_MAX - EMBLEM_SIZE_MIN) / 400.0f);
        return;
    }
    if (E.drag == K_TURN) {                                   /* across: a turn in 720; down: seen more from above (the
                                                               * orbit's way); snapping, onto the 15-degree marks */
        E.t_raw[0] += dx * 360.0f / 720.0f, E.t_raw[1] += dy * 360.0f / 720.0f;
        E.t_raw[1] = fminf(fmaxf(E.t_raw[1], deg_of(EMBLEM_TILT_MIN)), deg_of(EMBLEM_TILT_MAX));
        const int snap = gemb_snap();
        s->turn = ang_of(snap ? snap15(E.t_raw[0]) : E.t_raw[0]);
        s->tilt = (int16_t)fminf(fmaxf((float)ang_of(snap ? snap15(E.t_raw[1]) : E.t_raw[1]), EMBLEM_TILT_MIN), EMBLEM_TILT_MAX);
        E.cam = CAM_FOLLOW, E.view_at = -1;
    } else if (E.drag == K_MOVE && E.pq_ok) {
        /* the pointer's move in the square's own sides (its top edge +x, its left edge up +y): the picture goes with it.
         * Shift: along the one of its two sides it has gone further on (Figma's and Photoshop's constrain); Snap on:
         * its middle onto the machine's centre line when near it */
        const float e1[2] = {E.pq[1][0] - E.pq[0][0], E.pq[1][1] - E.pq[0][1]};
        const float e2[2] = {E.pq[0][0] - E.pq[3][0], E.pq[0][1] - E.pq[3][1]};
        const float det = e1[0] * e2[1] - e1[1] * e2[0];
        if (fabsf(det) < 1.0f)
            return;
        E.mv_a += (dx * e2[1] - dy * e2[0]) / det * E.pside[0], E.mv_b += (e1[0] * dy - e1[1] * dx) / det * E.pside[1];
        float a = E.mv_a, b = E.mv_b;
        if (menu_keys() & MENU_KEY_SHIFT) {
            if (fabsf(a) >= fabsf(b))
                b = 0;
            else
                a = 0;
        }
        s->x = E.mv_x0 + a, s->y = E.mv_y0 + b;
        if (E.snap) {
            /* the middle's x across the machine is x r0.x + y r1.x (+ its depth, none on the target's plane): onto 0 */
            float r0[3], r1[3];
            proj_axes(deg_of(s->turn), deg_of(s->tilt), r0, r1, NULL);
            const float across = s->x * r0[0] + s->y * r1[0];
            if (fabsf(across) < CENTRE_SNAP && fabsf(r0[0]) > 0.3f)
                s->x -= across / r0[0];
        }
    } else if (E.drag >= K_HANDLE && E.drag < K_HANDLE + 4) {
        /* a corner: the size as the pointer's distance from the middle to the press's; snapping, in 5s of the most */
        const float r = hypotf(x - E.h_c[0], y - E.h_c[1]);
        float size = E.h_size0 * (E.h_r0 > 1 ? r / E.h_r0 : 1.0f);
        if (gemb_snap())
            size = roundf(size / EMBLEM_SIZE_MAX / SNAP_SIZE) * SNAP_SIZE * EMBLEM_SIZE_MAX;
        place_size(size);
        return;
    } else if (E.drag == K_ROT) {
        /* the knob: the projector's turn by the pointer's turn round the middle (the screen's turn a degree of it,
         * measured at the press), about the point under the middle; snapping, onto the 15-degree marks */
        const float a = atan2f(y - E.h_c[1], x - E.h_c[0]) * 180.0f / PI_F;
        float t = E.h_turn0 + wrap180f(a - E.h_a0) / E.h_k;
        if (gemb_snap())
            t = snap15(t);
        s->turn = ang_of(t);
        float r0[3], r1[3];
        proj_axes(deg_of(s->turn), deg_of(s->tilt), r0, r1, NULL);
        s->x = dot3(r0, E.h_at), s->y = dot3(r1, E.h_at);
        E.view_at = -1;
    }
    place_moved(&was);
}
/* a camera point on the picture (1080ths), as draw_place_frame's */
static void cam_point(const float mv[12], const float p[3], float c[3]);
static int cam_screen(const float lens[3], const float c[3], float o[2]);
static int screen_at(const float mv[12], const float lens[3], const float p[3], float o[2])
{
    float c[3];
    cam_point(mv, p, c);
    return cam_screen(lens, c, o);
}
/* a press on the square (move), a corner (size) or the knob (turn): the drag's start, one undo step; the camera holds
 * still under it (gemb_place_grabbed), a turn's camera the player's own from here (so it does not swing after) */
static void handle_grab(int k, float x, float y)
{
    emblem_slot *s = &E.set.slot[E.slot];
    undo_push(UK_ONE);
    E.drag = k, E.drag_x = x, E.drag_y = y;
    E.mv_x0 = s->x, E.mv_y0 = s->y, E.mv_a = E.mv_b = 0;
    if (!E.pq_ok)
        return;
    E.h_c[0] = (E.pq[0][0] + E.pq[1][0] + E.pq[2][0] + E.pq[3][0]) / 4;
    E.h_c[1] = (E.pq[0][1] + E.pq[1][1] + E.pq[2][1] + E.pq[3][1]) / 4;
    E.h_r0 = hypotf(x - E.h_c[0], y - E.h_c[1]), E.h_size0 = s->size;
    if (k != K_ROT)
        return;
    cam_free();
    E.h_a0 = atan2f(y - E.h_c[1], x - E.h_c[0]) * 180.0f / PI_F, E.h_turn0 = deg_of(s->turn), E.h_k = 1.0f;
    float mv[12], lens[3], nq[4][3], fq[4][3], lo[3], hi[3];
    const int has_box = box(s->part, lo, hi) == 0;
    if (!garage_stand_emblem_frame(E.slot, has_box ? lo : NULL, has_box ? hi : NULL, mv, lens, nq, fq))
        return;
    for (int i = 0; i < 3; i++)
        E.h_at[i] = (nq[0][i] + nq[1][i] + nq[2][i] + nq[3][i]) / 4;
    /* the screen's turn of the picture's across for 5 degrees of the projector's (its sign: the way the picture turns) */
    float o0[2], o1[2], o2[2], o3[2], r0[3], r1[3], p[3];
    proj_axes(E.h_turn0, deg_of(s->tilt), r0, NULL, NULL);
    proj_axes(E.h_turn0 + 5.0f, deg_of(s->tilt), r1, NULL, NULL);
    for (int i = 0; i < 3; i++)
        p[i] = E.h_at[i] + r0[i] * 0.1f;
    if (!screen_at(mv, lens, E.h_at, o0) || !screen_at(mv, lens, p, o1))
        return;
    for (int i = 0; i < 3; i++)
        p[i] = E.h_at[i] + r1[i] * 0.1f;
    o2[0] = o0[0], o2[1] = o0[1];
    if (!screen_at(mv, lens, p, o3))
        return;
    const float k5 = wrap180f((atan2f(o3[1] - o2[1], o3[0] - o2[0]) - atan2f(o1[1] - o0[1], o1[0] - o0[0])) * 180.0f / PI_F) / 5.0f;
    E.h_k = fabsf(k5) < 0.2f ? (k5 < 0 ? -0.2f : 0.2f) : k5;
}
/* DRAW: the canvas's texel under a place (1080ths), kept off the outer ring as the cursor is */
static void canvas_texel(float x, float y, int *tx, int *ty)
{
    const int u = E.vx + (int)floorf((x - E.cv_x0) / E.cv_t), v = E.vy + (int)floorf((y - E.cv_y0) / E.cv_t);
    *tx = u < 1 ? 1 : u > ECANVAS_SIZE - 2 ? ECANVAS_SIZE - 2 : u;
    *ty = v < 1 ? 1 : v > ECANVAS_SIZE - 2 ? ECANVAS_SIZE - 2 : v;
}
/* DRAW: a press on the canvas, as A at the texel under it. PEN and ERASE: a stroke while held (one undo step);
 * LINE and BOX: the first end, the other where it is let go (let go where it was pressed: the next press is the other
 * end, as the pad's second A); FILL: a fill */
static uint32_t draw_click(int k, int wheel, int up, float x, float y)
{
    const uint32_t before = E.cv.changes;
    if (E.sheet) {                                          /* MORE or SAMPLES: a row or a picture; elsewhere, closed */
        if (wheel)
            return 0;
        if (E.sheet == SHEET_MORE && k >= K_MORE && k < K_MORE + MORES + E.recent_n)
            E.sheet_i = k - K_MORE;
        else if (E.sheet == SHEET_SAMPLES && k >= K_SAMPLE && k < K_SAMPLE + 48)
            E.sheet_i = k - K_SAMPLE;
        else {
            E.sheet = 0;
            return 0;
        }
        return MENU_BTN_OK;
    }
    if (k == K_COLOUR)
        return wheel ? 0 : MENU_BTN_X;
    if (k == K_ZOOM) {
        if (wheel)
            zoom_step(up ? 1 : -1, E.cx, E.cy);
        else if (E.zoom == 4)
            zoom_step(-1, E.cx, E.cy), zoom_step(-1, E.cx, E.cy);
        else
            zoom_step(1, E.cx, E.cy);
        return 0;
    }
    if (k == K_GRID) {
        if (!wheel)
            E.grid ^= 1;
        return 0;
    }
    if (k >= K_PICT && k < K_PICT + PICTS) {
        if (!wheel)
            pict_do(k - K_PICT);
        if (E.cv.changes != before)
            E.drawn = 1;
        return 0;
    }
    if (k == K_CANVAS && wheel) {                           /* the wheel over the canvas zooms at the pointer */
        int fx, fy;
        canvas_texel(x, y, &fx, &fy);
        zoom_step(up ? 1 : -1, fx, fy);
        return 0;
    }
    if (k >= K_TOOL && k < K_PENSZ) {                       /* the wheel over the tools: the next or the last */
        if (wheel)
            return up ? MENU_BTN_L : MENU_BTN_R;
        if (k - K_TOOL < ETOOLS)
            E.tool = k - K_TOOL, E.anchor = E.pen = 0;
        return 0;
    }
    if (k >= K_PENSZ && k < K_SHAPE) {
        if (wheel)
            pen_size_step(up ? 1 : -1);
        else
            E.cv.pen = s_pen_sizes[k - K_PENSZ];
        return 0;
    }
    if (k == K_SHAPE) {                                     /* FILLED under the canvas: BOX and CIRCLE */
        if (!wheel)
            E.filled ^= 1;
        return 0;
    }
    if (k >= K_RECENT && k < K_RECENT + 8) {                /* a recent colour (the order kept: it does not jump) */
        if (!wheel && k - K_RECENT < E.recent_n)
            E.rgb = E.recent[k - K_RECENT];
        return 0;
    }
    if (k >= K_SEE && k < K_SEE + 4) {
        if (wheel)
            E.see = (E.see + (up ? 1 : 3)) % 4;
        else
            E.see = k - K_SEE;
        return 0;
    }
    if (wheel && k != K_CANVAS)
        return 0;
    if (k == K_MIRROR)
        return MENU_BTN_Z;
    if (k == K_SAVE)
        return MENU_BTN_START;
    if (k == K_UNDO)
        return MENU_BTN_Y;
    if (k == K_REDO) {
        if (ecanvas_redo(&E.cv))
            E.drawn = 1;
        E.anchor = E.pen = 0;
        return 0;
    }
    if (k != K_CANVAS || wheel)
        return 0;
    canvas_texel(x, y, &E.cx, &E.cy);
    const uint16_t v = pen_value();
    switch (E.tool) {
    case ETOOL_PEN:
    case ETOOL_ERASE:
        ecanvas_mark(&E.cv);
        ecanvas_plot(&E.cv, E.cx, E.cy, v);
        E.pen = 1, E.lx = E.cx, E.ly = E.cy, E.drag = K_CANVAS;
        break;
    case ETOOL_LINE:
    case ETOOL_BOX:
    case ETOOL_CIRCLE:
        if (!E.anchor)
            E.anchor = 1, E.ax = E.cx, E.ay = E.cy, E.drag = K_CANVAS;
        else {
            ecanvas_mark(&E.cv);
            shape_lay(v);
            E.anchor = 0;
        }
        break;
    case ETOOL_DROPPER:
        dropper_take();
        break;
    case ETOOL_MOVE:
        ecanvas_mark(&E.cv);
        E.pen = 1, E.ax = E.lx = E.cx, E.ay = E.ly = E.cy, E.drag = K_CANVAS;
        break;
    default:
        ecanvas_mark(&E.cv);
        ecanvas_fill(&E.cv, E.cx, E.cy, v);
        break;
    }
    if (E.cv.changes != before)
        E.drawn = 1;
    return 0;
}
/* DRAW: the pointer each frame. Held from a press on the canvas: the stroke follows it (a LINE's or BOX's other end
 * shown); let go: the stroke ends, a LINE or BOX made. Else a move over the canvas takes the cursor there. */
static void draw_pointer(float x, float y, int moved, int held)
{
    const uint32_t before = E.cv.changes;
    if (E.drag == K_CANVAS) {
        if (moved)
            canvas_texel(x, y, &E.cx, &E.cy);
        if (held) {
            if (E.pen && E.tool == ETOOL_MOVE) {
                if (E.cx != E.lx || E.cy != E.ly)
                    ecanvas_move(&E.cv, E.cx - E.ax, E.cy - E.ay), E.lx = E.cx, E.ly = E.cy;
            }
            else if (E.pen && (E.cx != E.lx || E.cy != E.ly))
                ecanvas_line(&E.cv, E.lx, E.ly, E.cx, E.cy, pen_value()), E.lx = E.cx, E.ly = E.cy;
        } else {
            if (E.anchor && shaping() && (E.cx != E.ax || E.cy != E.ay)) {
                ecanvas_mark(&E.cv);
                shape_lay(pen_value());
                E.anchor = 0;
            }
            E.pen = 0, E.drag = 0;
        }
    } else if (moved && !held && !E.sheet && E.cv_t > 0 && x >= E.cv_x0 && y >= E.cv_y0 &&
               x < E.cv_x0 + E.cv_t * view_span() && y < E.cv_y0 + E.cv_t * view_span())
        canvas_texel(x, y, &E.cx, &E.cy);
    if (E.cv.changes != before)
        E.drawn = 1;
}
uint32_t gemb_click(int id, uint32_t button, float x, float y, double now)
{
    const int k = id - E.hit_base, wheel = button != MENU_BTN_OK, up = button == MENU_BTN_RIGHT;
    if (mcf_asking() >= 0 || k < 0 || k >= K_END)
        return 0;
    if (picking()) {
        if (cpick_click(&E.cp, id, button, x, y, now) == CPICK_KEEP && !E.cp.drag)
            E.rgb = cpick_rgb(&E.cp) & 0xFFFFFF00u;
        return 0;
    }
    if (k >= K_IMPORT)
        return E.view == V_FILES ? gimp_files_click(k - K_IMPORT, button)
               : E.view == V_IMPORT ? gimp_click(k - K_IMPORT, button, x, y) : 0;
    if (E.view == V_SLOTS && E.lib) {                      /* MORE: a row does it; elsewhere, closed */
        if (wheel)
            return 0;
        if (!E.renaming && k >= K_LIB && k < K_LIB + LIBS)
            E.lib_i = k - K_LIB, lib_do(E.lib_i, 0);
        else if (E.renaming)
            lib_rename_end(0);
        else
            E.lib = 0;
        return 0;
    }
    if (k == K_KEYS) {                                     /* the shortcuts' chip: the card open or shut */
        if (!wheel)
            E.card ^= 1;
        return 0;
    }
    if (E.view == V_SLOTS && k >= K_LIBBTN && k < K_LIBBTN + 3 && !wheel) {
        if (k == K_LIBBTN)
            shelf_edit();
        else if (k == K_LIBBTN + 1)
            lib_open();
        else
            avatar_set_focused();
        return 0;
    }
    if (E.view == V_SLOTS && k >= K_TOP && k < K_TOP + 2 && !wheel) {
        if (E.zone == Z_TOP && E.top_i == k - K_TOP)
            return MENU_BTN_OK;
        E.zone = Z_TOP, E.top_i = k - K_TOP;
        return 0;
    }
    if (E.view == V_SLOTS && k >= K_SLOT && k < K_SLOT + EMBLEM_SLOTS && !wheel) {
        if (E.zone == Z_SLOTS && E.slot == k - K_SLOT)
            return MENU_BTN_OK;
        E.zone = Z_SLOTS, E.slot = k - K_SLOT;
        return 0;
    }
    if (E.view == V_SLOTS && k >= K_SHELF && k < K_SHELF + ESHELVES) {
        if (wheel)
            return up ? MENU_BTN_L : MENU_BTN_R;
        if (E.sv.shelf != k - K_SHELF)
            shelf_to(k - K_SHELF);
        return 0;
    }
    if (E.view == V_SLOTS && k >= K_CELL && k < K_CELL + PICK_COLS * PICK_ROWS) {
        if (wheel) {                          /* a row up or down, when the shelf has more than it shows */
            eshelf_view_wheel(&E.sv, up);
            return 0;
        }
        const int i = cell_at(k);
        if (i < 0)
            return 0;
        if (E.zone == Z_SHELF && i == E.sv.pick)
            return MENU_BTN_OK;
        E.zone = Z_SHELF, E.sv.pick = i;
        return 0;
    }
    if (E.view == V_PLACE && k >= K_SIZEROW && k <= K_DONE)
        return place_click(k, wheel, up, x, y);
    if (E.view == V_PLACE && k >= K_VIEW && k < K_VIEW + VIEWS) {
        if (!wheel)
            view_set(k - K_VIEW);
        return 0;
    }
    if (E.view == V_PLACE && k >= K_HANDLE && k <= K_FACE)
        return place_click(k, wheel, up, x, y);
    if (E.view == V_DRAW && k >= K_CANVAS && k < K_DRAW_END)
        return draw_click(k, wheel, up, x, y);
    return 0;
}
int gemb_drags(int id)
{
    const int k = id - E.hit_base;
    if (picking())
        return k >= CPICK_WHEEL_HIT && k < CPICK_WHEEL_HIT + 3;
    if (k >= K_IMPORT)
        return E.view == V_IMPORT && gimp_drags(k - K_IMPORT);
    return (E.view == V_PLACE && (k == K_SIZEROW || k == K_TURN || k == K_MOVE || (k >= K_HANDLE && k <= K_ROT))) ||
           (E.view == V_DRAW && k == K_CANVAS);
}
int gemb_is_3d(int id)
{
    const int k = id - E.hit_base;
    return E.view == V_PLACE && (k == K_MOVE || (k >= K_HANDLE && k <= K_ROT));
}
/* the looks: the editors' cursors (app/README.md "The pointer's look") where the pointer does something of its own */
static int corner_look(int c)
{
    if (!E.pq_ok)
        return MENU_LOOK_SCALE_NWSE;
    const float dx = E.pq[c][0] - (E.pq[0][0] + E.pq[2][0]) / 2, dy = E.pq[c][1] - (E.pq[0][1] + E.pq[2][1]) / 2;
    return (dx > 0) == (dy > 0) ? MENU_LOOK_SCALE_NWSE : MENU_LOOK_SCALE_NESW;   /* (y down: lower right is NW-SE) */
}
static int canvas_look(void)
{
    return E.tool == ETOOL_DROPPER ? MENU_LOOK_EYEDROPPER : E.tool == ETOOL_MOVE ? menu_look_drag(MENU_LOOK_GRAB, E.drag == K_CANVAS) : MENU_LOOK_CROSS;
}
int gemb_look(int id)
{
    const int k = E.drag ? E.drag : id - E.hit_base;
    if (mcf_asking() >= 0)
        return 0;
    if (picking())   /* the colour picker's wheel and bars slide (menu.h enum menu_look) */
        return E.cp.drag || (k >= CPICK_WHEEL_HIT && k < CPICK_WHEEL_HIT + 3) ? menu_look_drag(MENU_LOOK_SLIDE, E.cp.drag != 0)
                                                                              : 0;
    if (E.view == V_IMPORT && (gimp_dragging() || k >= K_IMPORT))
        return gimp_look(k - K_IMPORT);
    if (E.view == V_PLACE) {
        if (k >= K_HANDLE && k < K_HANDLE + 4)
            return corner_look(k - K_HANDLE);
        if (k == K_ROT || k == K_TURN)
            return MENU_LOOK_ROTATE;
        if (k == K_SIZEROW)
            return MENU_LOOK_SCALE_EW;
        if (k == K_MOVE)
            return menu_look_drag(MENU_LOOK_GRAB, E.drag != 0);
    }
    if (E.view == V_DRAW && k == K_CANVAS && !E.sheet)
        return canvas_look();
    return 0;
}
/* the machine under the pointer: in PLACE a click puts the emblem there (the cross); on the home a drag turns it */
int gemb_stand_look(void) { return E.view == V_PLACE ? MENU_LOOK_CROSS : MENU_LOOK_GRAB; }
static void pointer(float x, float y, int valid, int held, double now);
void gemb_pointer(float x, float y, int valid, int held, double now)
{
    pointer(x, y, valid, held, now);
    trace("pointer");
}
static void pointer(float x, float y, int valid, int held, double now)
{
    const int moved = valid && E.ptr_ok && (x != E.ptr_x || y != E.ptr_y);
    if (valid)
        E.ptr_x = x, E.ptr_y = y, E.ptr_ok = 1;
    if (moved)
        E.ptr_moved_t = now;
    if (E.view == V_IMPORT && !E.drag) {
        gimp_pointer(x, y, valid, held && mcf_asking() < 0);   /* (a question: its drag let go) */
        return;
    }
    if (E.view == V_DRAW && !E.picking && mcf_asking() < 0 && (E.drag == K_CANVAS || !E.drag)) {
        draw_pointer(x, y, moved, held);
        return;
    }
    if (E.drag && (!held || mcf_asking() >= 0 || E.view != (E.drag == K_CANVAS ? V_DRAW : V_PLACE))) {
        if (E.drag == K_CANVAS)
            E.pen = 0;                        /* (a question or the picker came: the stroke ends where it is) */
        if (E.drag != K_CANVAS)
            undo_drop_same();
        E.drag = 0;                           /* let go (or the view went): the slot as it is, kept by A as the pad's */
        return;
    }
    if (E.drag) {
        if (valid)
            place_drag(x, y);
        return;
    }
    if (mcf_asking() >= 0 || !picking() || !(E.cp.drag || cpick_typing(&E.cp)))
        return;
    if (cpick_pointer(&E.cp, x, y, valid, held, now) == CPICK_KEEP)
        E.rgb = cpick_rgb(&E.cp) & 0xFFFFFF00u;
}
static int place_aim_projector(float at[3], float way[3]);
int gemb_place_aim(float at[3], float way[3])
{
    if (!place_aim_projector(at, way))
        return 0;
    /* the camera's way: the projector's (as the game's editor), straight down the face picked while the projector is
     * as the face set it, or the player's own (gemb_place_orbit, the keys' views) */
    const emblem_slot *s = &E.set.slot[E.slot];
    if (E.cam == CAM_FACE && (s->turn != E.face_turn || s->tilt != E.face_tilt))
        E.cam = CAM_FOLLOW;
    if (E.cam == CAM_FACE) {
        way[0] = -E.face_n[0], way[1] = -E.face_n[1], way[2] = -E.face_n[2];
        return 3;
    } else if (E.cam == CAM_FREE) {
        /* the keys' views look at the part's middle from the station's distance (the whole part in sight from the side
         * as from above; the square's point would be its top, the part below the picture); an orbit from the view
         * along the emblem, or the knob, keeps the square's point and PLACE's nearness (cam_free) */
        proj_axes(E.cam_turn, E.cam_tilt, NULL, NULL, way);
        float lo[3], hi[3];
        if (E.cam_whole && box(s->part, lo, hi) == 0) {
            for (int i = 0; i < 3; i++)
                at[i] = (lo[i] + hi[i]) / 2;
            return 2;
        }
    }
    return 1;
}
static int place_aim_projector(float at[3], float way[3])
{
    if (E.view != V_PLACE)
        return 0;
    float mv[12], lens[3], nq[4][3], fq[4][3], lo[3], hi[3];
    const int has_box = box(E.set.slot[E.slot].part, lo, hi) == 0;
    if (!garage_stand_emblem_frame(E.slot, has_box ? lo : NULL, has_box ? hi : NULL, mv, lens, nq, fq))
        return 0;
    /* the square's corners go round as the projector's (-1 1) (1 1) (1 -1) (-1 -1): its sides' cross is the way it
     * looks, up to a flip's mirror; the projector is always above (tilt 11.25 to 90 degrees): down in the frame (y up) */
    float a[3], b[3], n[3];
    for (int i = 0; i < 3; i++)
        at[i] = (nq[0][i] + nq[1][i] + nq[2][i] + nq[3][i]) / 4, a[i] = nq[1][i] - nq[0][i], b[i] = nq[3][i] - nq[0][i];
    n[0] = a[1] * b[2] - a[2] * b[1], n[1] = a[2] * b[0] - a[0] * b[2], n[2] = a[0] * b[1] - a[1] * b[0];
    const float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l < 1e-9f)
        return 0;
    const float s = n[1] > 0 ? -1.0f / l : 1.0f / l;
    for (int i = 0; i < 3; i++)
        way[i] = n[i] * s;
    return 1;
}
int gemb_place_turn(float deg)
{
    if (E.view != V_PLACE)
        return 0;
    emblem_slot *s = &E.set.slot[E.slot];
    const emblem_slot was = *s;
    s->turn = (int16_t)(s->turn - (int)(deg * 65536.0f / 360.0f));
    place_moved(&was);
    return 1;
}
int gemb_place_grabbed(void)
{
    return E.view == V_PLACE && (E.drag == K_MOVE || (E.drag >= K_HANDLE && E.drag <= K_ROT)) && mcf_asking() < 0;
}
int gemb_dragging(void)
{
    return mcf_asking() < 0 && ((picking() && E.cp.drag) || E.drag || (E.view == V_IMPORT && gimp_dragging()));
}

/* EMBLEM_TRACE=1 (tests): the station's state in one line whenever it changes (the view and its focus, PLACE's slot,
 * DRAW's tool, size, zoom, sheet, colour and canvas), so a script's run shows what each press did */
static void trace(const char *why)
{
    static int on = -1;
    if (on < 0)
        on = getenv("EMBLEM_TRACE") != NULL;
    if (!on)
        return;
    static char was[600];
    char t[600];
    const emblem_slot *s = &E.set.slot[E.slot];
    static const char *const vw[] = {"HOME", "PLACE", "DRAW", "FILES", "IMPORT"};
    int n = snprintf(t, sizeof t, "%s", vw[E.view < 5 ? E.view : 0]);
    if (E.view == V_SLOTS)
        n += snprintf(t + n, sizeof t - n, " used %d%d%d%d undo %d redo %d zoom %.2f", E.set.slot[0].used, E.set.slot[1].used,
                      E.set.slot[2].used, E.set.slot[3].used, UH.un, UH.rn, gui_station_zoomed());
    if (E.view == V_SLOTS)
        n += snprintf(t + n, sizeof t - n, " zone %d top %d slot %d shelf %d pick %d of %d lib %d/%d renaming %d '%s' typing %d", E.zone,
                      E.top_i, E.slot, E.sv.shelf, E.sv.pick, cells(E.sv.shelf), E.lib, E.lib_i, E.renaming,
                      E.renaming ? mui_field_text(&E.name_f) : "", mui_focused() != NULL);
    else if (E.view == V_IMPORT)
        n += snprintf(t + n, sizeof t - n, " name '%s' typing %d", gimp_name(), mui_focused() != NULL);
    else if (E.view == V_PLACE) {
        /* (the projector's way as the work area has it beside proj_axes's: the two agree when the frame is right) */
        float at[3], wm[3] = {0, 0, 0}, wf[3];
        place_aim_projector(at, wm);
        proj_axes(deg_of(s->turn), deg_of(s->tilt), NULL, NULL, wf);
        n += snprintf(t + n, sizeof t - n, " slot %d used %d turn %d tilt %d x %.3f y %.3f size %.3f part %d flip %d view %s drag %d square %.0f,%.0f"
                      " cam %d %.0f %.0f snap %d zoom %.2f undo %d/%d redo %d way %.2f,%.2f,%.2f/%.2f,%.2f,%.2f",
                      E.slot, s->used, s->turn, s->tilt, s->x, s->y, s->size, s->part, s->flip,
                      E.view_at >= 0 ? s_views[E.view_at].word : "FREE", E.drag,
                      E.pq_ok ? (E.pq[0][0] + E.pq[1][0] + E.pq[2][0] + E.pq[3][0]) / 4 : -1.0f,
                      E.pq_ok ? (E.pq[0][1] + E.pq[1][1] + E.pq[2][1] + E.pq[3][1]) / 4 : -1.0f,
                      E.cam, E.cam_turn, E.cam_tilt, gemb_snap(), gui_station_zoomed(), UH.un, UH.mark, UH.rn,
                      wm[0], wm[1], wm[2], wf[0], wf[1], wf[2]);
    }
    else if (E.view == V_DRAW)
        n += snprintf(t + n, sizeof t - n, " tool %s pen %d zoom %d view %d,%d cursor %d,%d sheet %d/%d rgb %06X see %d recent %d "
                      "changes %u undo %d redo %d picking %d drawn %d file '%s'", s_tool_word[E.tool], E.cv.pen, E.zoom, E.vx, E.vy,
                      E.cx, E.cy, E.sheet, E.sheet_i, E.rgb >> 8, E.see, E.recent_n, E.cv.changes, E.cv.undo_n, E.cv.redo_n,
                      E.picking, E.drawn, E.draw_file);
    if (strcmp(t, was)) {
        fprintf(stderr, "emblem: trace (%s): %s\n", why, t);
        snprintf(was, sizeof was, "%s", t);
    }
}
static int update(double now, uint32_t pr, uint32_t held, uint32_t repeat);
int gemb_update(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    const int r = update(now, pr, held, repeat);
    trace("update");
    return r;
}
static uint32_t key_presses(void);
static int update(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    E.t = now;
    E.kp = key_presses();                       /* (the keyboard's presses this update, whatever the view) */
    if (E.mine_seen != eimp_mine_changes()) {    /* an emblem file came in: MINE read again */
        E.mine_seen = eimp_mine_changes();
        eshelf_refresh();
    }
    const int answer = mcf_take(CONFIRM_REMOVE);
    if (answer == MCF_YES) {
        undo_push(UK_ONE);
        memset(&E.set.slot[E.slot], 0, sizeof E.set.slot[E.slot]);
        keep();
        stand();
    }
    if (mcf_take(CONFIRM_LEAVE) == MCF_YES)
        draw_leave();
    if (mcf_take(CONFIRM_DELETE) == MCF_YES) {
        if (estore_emblem_delete(E.lib_name) == 0)
            mine_focus(NULL);
        else
            say("The picture could not be deleted");
    }
    const int put = mcf_take(CONFIRM_PUT);
    if (put != MCF_NONE)
        draw_put(put == MCF_YES);
    if (mcf_asking() >= 0)
        return GEMB_STAY;
    pick_take();                                /* (a face asked for at the last draw: README "... mouse and keys") */
    if (eimp_picture_waiting() && (E.view == V_SLOTS || E.view == V_FILES)) {
        import_open(E.view);                   /* a picture came in (the list, Browse, a drop, a paste, a file opened) */
        return GEMB_STAY;
    }
    switch (E.view) {
    case V_SLOTS: return E.lib ? lib_input(pr, held, repeat) : home_input(pr, repeat);
    case V_DRAW: return draw_input(now, pr, held, repeat);
    case V_FILES:
        if (gimp_files_update(now, pr, held, repeat) == GIMP_BACK)
            E.view = V_SLOTS;
        return GEMB_STAY;
    case V_IMPORT: return import_input(now, pr, held, repeat);
    default: return place_input(pr, held, repeat);
    }
}

float gemb_bottom(float x0, float y0, float x1)
{
    if (E.view == V_IMPORT)
        return gimp_bottom(x0, y0, x1);
    if (E.view == V_SLOTS && E.renaming && E.osk.open)   /* (RENAME's keyboard under the field) */
        return fmaxf(y0 + HOME_BOTTOM, y0 + HOME_SLOTS_Y - 40 + 140 + mui_osk_height(&E.osk, &E.name_f, x1 - x0 - 80) + 20);
    if (E.view == V_SLOTS)
        return y0 + HOME_BOTTOM;              /* (the home: its shelf under the slots) */
    if (E.view == V_PLACE)
        return place_bottom(x0, y0, x1);
    if (E.view == V_DRAW && !E.picking)        /* (draw_draw: the canvas, the line under it) */
        return y0 + 76 + fminf((float)CANVAS_MOST, x1 - x0 - 48 - 32 - DRAW_COL) + 30 + 48 + 44;
    return E.view == V_DRAW && E.picking ? y0 + 90 + cpick_height(&E.cp, x1 - x0 - 48) + 24 : 0;   /* (draw_draw's picker, its gap under) */
}
void gemb_draw(double now, float x0, float y0, float x1, float y1, float fold)
{
    m2_group(x0, fold, 1);
    const int hush = MT_ON && fold < 0.02f;   /* (folded away, the station closed: its view says nothing; its cards
                                               * below are drawn in the open group) */
    if (hush)
        mt_hush_(1);
    switch (E.view) {
    case V_SLOTS: draw_home(x0, y0, x1, y1, fold); break;
    case V_DRAW: draw_draw(x0, y0, x1, y1, fold); break;
    case V_FILES: gimp_files_draw(now, x0, y0, x1, y1, fold); break;
    case V_IMPORT: gimp_draw(now, x0, y0, x1, y1, fold); break;
    default: draw_place(x0, y0, x1, y1, fold); break;
    }
    /* the last thing brought in, a few seconds (a garage file's machines, an emblem file, a picture refused) */
    const char *note = E.view == V_SLOTS || E.view == V_FILES ? eimp_notice(now, 6.0) : NULL;
    if (note) {
        char line[200];
        snprintf(line, sizeof line, "%s", note);
        m2_rrect(x0 + 16, y1 - 52, x1 - 16, y1 - 10, 8, 0x0B2A14F0u);
        m2_tx(x0 + 28, y1 - 31, MENU_UI, line, 28, 0, WHITE);
        mt_node("notice", MT_TEXT, line, 0, 0, NULL);
    }
    if (hush)
        mt_hush_(0);
    m2_group(0, 1, 1);
    if (E.view == V_PLACE)
        draw_place_frame(fold), draw_views(fold), card(s_place_card, (int)(sizeof s_place_card / sizeof s_place_card[0]), fold);
    else if (E.view == V_SLOTS && !E.lib)
        E.panel_x0 = x0, card(s_home_card, (int)(sizeof s_home_card / sizeof s_home_card[0]), fold);
}

uint32_t gemb_own_buttons(void)
{
    switch (E.view) {
    case V_DRAW: return MENU_BTN_START;   /* (its C-stick turns the machine, as on SLOTS) */
    case V_SLOTS: return E.renaming ? MENU_BTN_START | MENU_BTN_CLEFT | MENU_BTN_CRIGHT : 0;   /* (the name typed) */
    case V_PLACE: return MENU_BTN_CLEFT | MENU_BTN_CRIGHT;
    case V_IMPORT: return gimp_own_buttons();
    default: return 0;
    }
}

int gemb_hints(uint32_t *buttons, const char **words, int max)
{
    int n = 0;
#define H(b, w) do { if (n < max) buttons[n] = (b), words[n] = (w), n++; } while (0)
    switch (E.view) {
    case V_SLOTS:
        if (E.zone == Z_TOP)
            H(MENU_BTN_OK, E.top_i == 0 ? "Create" : "Import");
        else if (E.zone == Z_SLOTS) {
            const int used = E.set.slot[E.slot].used;
            H(MENU_BTN_OK, used ? "Place" : "Add");
            H(MENU_BTN_Y, used ? "Edit" : "Draw");
            if (used) {
                H(MENU_BTN_X, "Remove");
                H(MENU_BTN_Z, "Copy to other side");
            }
        } else if (E.lib) {
            if (E.renaming) {
                H(MENU_BTN_OK, E.osk.open ? "Type" : "Keyboard");
                H(MENU_BTN_BACK, "Cancel");
                break;
            }
            H(MENU_BTN_OK, "Choose");
            H(MENU_BTN_BACK, "Close");
            break;
        } else {
            H(MENU_BTN_OK, "Put on");
            H(MENU_BTN_Y, E.sv.shelf == ESHELF_MINE ? "Edit" : "Edit a copy");
            if (E.sv.shelf == ESHELF_MINE)
                H(MENU_BTN_X, "More");
            if (avatar_can_set())
                H(MENU_BTN_Z, "Set as avatar");
        }
        H(MENU_BTN_L | MENU_BTN_R, "Shelf");
        H(MENU_BTN_CLEFT | MENU_BTN_CRIGHT, "Turn machine");
        H(MENU_BTN_BACK, "Close");
        break;
    case V_FILES: return gimp_files_hints(buttons, words, max);
    case V_IMPORT: return gimp_hints(buttons, words, max);
    case V_DRAW:
        if (E.picking) {                     /* (PAINT's picker's words: menu_garage_ui.c draw_hints) */
            if (cpick_typing(&E.cp)) {
                H(MENU_BTN_OK, E.cp.osk.open ? "Type" : "Keyboard");
                H(MENU_BTN_BACK, "Close");
                break;
            }
            H(MENU_BTN_LEFT | MENU_BTN_RIGHT, E.cp.row == CPICK_SWATCH ? "Colour" : E.cp.row == CPICK_WHEEL ? "Hue" : "Set");
            H(MENU_BTN_OK, "Keep");
            if (!E.cp.hue_only)
                H(MENU_BTN_X, "Hex");
            H(MENU_BTN_BACK, "Close");
            break;
        }
        if (E.sheet) {
            H(MENU_BTN_OK, E.sheet == SHEET_SAMPLES ? "Load" : E.sheet_i >= PICTS ? "Change" : "Do");
            H(MENU_BTN_BACK, "Close");
            break;
        }
        H(MENU_BTN_OK, E.tool == ETOOL_MOVE ? "Move (hold)" : E.tool == ETOOL_CIRCLE ? (E.anchor ? "Edge" : "Middle")
                       : shaping() ? (E.anchor ? "Other end" : "First end")
                       : E.tool == ETOOL_FILL ? "Fill" : E.tool == ETOOL_ERASE ? "Erase"
                       : E.tool == ETOOL_DROPPER ? "Take colour" : "Draw");
        H(MENU_BTN_L | MENU_BTN_R, "Tool");
        H(MENU_BTN_X, "Colour");
        H(MENU_BTN_Y, "Undo");
        H(MENU_BTN_Z, "Mirror");
        H(MENU_BTN_START, "Save");
        H(MENU_BTN_BACK, "Back");
        break;
    default:                                 /* PLACE (mockup E3) */
        H(MENU_BTN_OK, "Done");
        H(MENU_BTN_BACK, "Cancel");
        H(MENU_GLYPH_STICK, "Turn");
        H(MENU_BTN_CLEFT | MENU_BTN_CRIGHT, "Move");
        H(MENU_BTN_X | MENU_BTN_Y, "Size");
        if (!menu_glyphs_keyboard()) {
            H(MENU_BTN_LEFT | MENU_BTN_RIGHT, "View");
            H(MENU_BTN_DOWN, "Square up");
        }
        break;
    }
#undef H
    return n;
}
