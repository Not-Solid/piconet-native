/* menu_internal.h: the menu's pieces between its files (README.md). SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_INTERNAL_H
#define MENU_INTERNAL_H
#include <stddef.h>
#include <stdint.h>
#include "menu.h"

/* ---- the fonts (menu_font.c) ----
 * Each face's glyphs: the menu's own set first (as baked before 2026-11-15), then what players type (README.md "Text
 * entry": Latin-1 and Latin Extended-A for the interface face, their capitals for the display face, a few typographic
 * marks). A codepoint outside the set draws as the face's '?'. Kerning is kept between printable ASCII pairs only. */
#define MENU_GLYPHS 400
#define MENU_KERN_FIRST 0x20
#define MENU_KERN_N 95                 /* ' ' .. '~' */
typedef struct menu_glyph {
    int cp;
    int ax, ay, aw, ah;            /* in the atlas, texels */
    float x0, y0, x1, y1;          /* the quad, em units, y up from the baseline */
    float advance;                 /* em */
} menu_glyph;
typedef struct menu_face {
    int count;
    menu_glyph g[MENU_GLYPHS];
    int16_t low[0x180];            /* glyph index + 1 of codepoints below 0x180 (0: none) */
    int high_n;                    /* the others, sorted by codepoint: (codepoint, index) */
    int high[64][2];
    float kern[MENU_KERN_N][MENU_KERN_N];   /* by codepoint - MENU_KERN_FIRST */
    float space;                   /* the space's advance, em */
    float em_per_size;             /* em per unit of Blender's text size (its size is ascender to descender) */
    float cap;                     /* the cap height, em */
    int missing;                   /* the glyph index drawn for a codepoint the face lacks ('?') */
} menu_face;
typedef struct menu_atlas {
    menu_face face[2];             /* MENU_DISPLAY, MENU_UI */
    int w, h;
    int white_x, white_y;          /* a texel inside the filled block */
    unsigned char *linear;         /* the field, row by row (freed after the tiling) */
} menu_atlas;
#define MENU_DISPLAY 0
#define MENU_UI 1
int menu_font_bake(const char *dir, menu_atlas *at);   /* (the one baked ahead when it was started for DIR: below) */
void menu_font_bake_ahead(const char *dir);           /* the bake started on a thread of its own (the program's start) */
void menu_font_tile_i8(const menu_atlas *at, unsigned char *out);
/* the glyph of a codepoint (NULL for a space or a codepoint with nothing drawn); *index its index (-1 none) */
const menu_glyph *menu_font_glyph(const menu_face *f, int cp, int *index);
/* the next codepoint of UTF-8 text, *p moved past it (0 at the end; U+FFFD for a malformed sequence, one byte taken) */
uint32_t menu_utf8_next(const char **p);
/* the kerning between two codepoints, em */
static inline float menu_font_kern(const menu_face *f, int a, int b)
{
    a -= MENU_KERN_FIRST, b -= MENU_KERN_FIRST;
    return a >= 0 && b >= 0 && a < MENU_KERN_N && b < MENU_KERN_N ? f->kern[a][b] : 0.0f;
}
float menu_font_width(const menu_face *f, const char *s, float spacing);

/* ---- 3x4 matrices, row-major, column vectors (GX's) ---- */
typedef struct { float m[3][4]; } mtx34;
void m34_identity(mtx34 *o);
void m34_mul(mtx34 *o, const mtx34 *a, const mtx34 *b);       /* o = a * b */
void m34_translate(mtx34 *o, float x, float y, float z);
void m34_scale(mtx34 *o, float x, float y, float z);
void m34_rot(mtx34 *o, char axis, float degrees);
void m34_rigid_inverse(mtx34 *o, const mtx34 *a);
void m34_apply(const mtx34 *a, const float in[3], float out[3]);
/* a plane fixed to the view (menu.c's view_plane: its origin at x -1 left .. 1 right, y 0 top .. 1 bottom of the
 * picture at depth D, turned `yaw`, its units 1080ths of the picture's height there), then `local` in it (the lobby's
 * cards: each one's place, turn and flip); loaded, the screen's pixels a unit returned */
float menu_view_plane_local(float x, float y, float yaw, float D, const mtx34 *local);

/* ---- the drawing (menu_gx.c) ---- */
typedef struct menu_vtx {
    float x, y, z;                 /* in the element's own space (the loaded position matrix) */
    uint32_t rgba;
    float s, t;
} menu_vtx;

typedef struct menu_gx_frame {
    float proj[7];                 /* the menu's perspective (GXSetProjectionv's form): the camera's, with its shift */
    float halo;                    /* the dark backing's strength under the words, 0..1 (0: none) */
} menu_gx_frame;

int menu_gx_init(const menu_atlas *at);
void menu_gx_begin(const menu_gx_frame *f);          /* the race copied (sharp, as the game drew it) */
void menu_gx_copy_ctx(int ctx);                       /* MENU_COPY_LOG (tests): what draws the picture that begins next */
void menu_gx_halo_begin(void);                       /* the words drawn as white on black: the backing's mask */
void menu_gx_halo_end(void);                         /* the mask blurred a little, the race put back, the backing */
void menu_gx_end(void);                              /* state back, the game's GX cache invalidated */
void menu_gx_scene_begin(uint32_t rgba, float race); /* the Garage: the race put aside (laid back at `race`), the EFB cleared and filled */
void menu_gx_scene_over(void);                       /* in a tile: its picture kept under the scene (depth cleared) */
void menu_gx_picture_keep(void);                      /* the whole picture put aside, before a thumbnail */
void menu_gx_picture_back(void);                      /* ... and laid back, opaque, after it */
void menu_gx_scene_end_rects(const float (*r)[5], int n);   /* (in a tile) laid back over each at 1 - r[i][4], then end */
void menu_gx_scene_end(float race);                  /* the race laid back over the scene at `race` (0..1) */
void menu_gx_fade_keep(void);                         /* a course switch: the old race's picture kept */
void menu_gx_fade_lay(float amount);                  /* ... laid over the new race's at `amount` (0..1) */
int menu_gx_layer_ready(void);                        /* the layer can be copied (the menu's GX is up) */
void menu_gx_layer_keep(int scale);
void menu_gx_view_keep(int v, int scale);              /* a view's layer copied to its key, the EFB cleared (menu_gx.c) */
int menu_gx_view_lay(int v, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float amount);
int menu_gx_view_lay_cover(int v, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float amount);
int menu_gx_view_lay_lean(int v, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t lean, float amount);   /* ... in a leaning frame */   /* ... cropped to the box's shape */   /* ... laid in a box (EFB px) */                   /* the live fade's layer copied, the EFB cleared (menu_gx.c) */
void menu_gx_layer_lay(float amount, int scale);      /* ... laid over the shown race at `amount` */
void menu_gx_load_projection(const float v[7]);     /* the menu's perspective, without the passes */
/* the elements that follow: their space to the camera's, and their frame for high refresh's pictures between (menu.h
 * MENU_MARK; told by these two calls only): _load_mtx in no frame (as the true picture has them: 2D, a thing held before
 * the camera), _load_in in the host frame `frame` (menu_host_at's kind + 1), `m` that frame's camera times the place in it */
void menu_gx_load_mtx(const mtx34 *m);
void menu_gx_load_in(int frame, const mtx34 *m);
void menu_gx_quads(const menu_vtx *v, int quads, int sdf_display);   /* 4 vertices each; sdf: 1 display, 0 ui */
uint32_t menu_gx_efb_width(void);
uint32_t menu_gx_efb_height(void);
extern int menu_gx_mask_pass;                        /* 1 while the backing's mask is drawn: words white by their brightness, shapes left out */
extern const menu_atlas *menu_gx_atlas;

/* ---- the Garage's stations (menu_garage_ui.c; README "The Garage's stations"): menu.c's PAGE_GARAGE is theirs ---- */
enum { GUI_STAY, GUI_LEAVE };
#define GUI_ANCHOR_X 64.0f                             /* GARAGE: its caps' left and middle, 1080ths of the height */
#define GUI_ANCHOR_Y 78.0f
#define GUI_ANCHOR_SIZE 78.0f                          /* its size (the text's, ascender to descender) */
void gui_tune(void);                                   /* their numbers (menu-tune.txt: garage.<station>.*) */
void gui_enter(double now);                            /* the Garage opens: CHOOSE, the drum on the edited build */
/* each update at rest: GUI_LEAVE to leave (the build kept); `repeat` a held direction's repeats this update (menu_ui.h
 * mui_repeat_update: the colour ring and bars and the setting take them) */
int gui_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat);
/* the camera (Blender units, the machine's frame): the station's, or the swing between two, at `now` (a pure function of
 * the time: the pictures between ask it too); rest: the station's own, the one the way in lands on */
void gui_camera(double now, int rest, float loc[3], float look[3], float *shift);
/* the stations' drawing (both passes: the words' mask, then the picture), `appear` 0..1 their share (the way in, out);
 * `room` the scale of the Garage's room drawn under the menu this picture (garage_draw's), or 0 */
void gui_draw(double now, float appear, const mtx34 *cam, float shift, float aspect, uint32_t picture_width, float room);
void gui_thumbs(double now);   /* each picture from the menu's start: CHOOSE's thumbnails asked for and taken, one each fourth */
float gui_turn(void);                                 /* the C-stick's turn of the machine on its stand, degrees a second */
/* the EMBLEM station is open: the turntable has no turn of its own (only the player's: gui_turn, gui_turn_take) */
int gui_turn_holds(void);
float gui_turn_take(void);                            /* the pointer's drag of the machine since the last ask, degrees */
/* the turntable while the opened machine's own view has it (asked each frame with its angle now): 1 and the angle it
 * stands at, or 0: its own turning */
int gui_stand_turn(double now, float spin, float *to);
/* the Garage closed by itself (the lobby's race, menu.c): a colour being set kept as A keeps it, a preview ended, the build
 * kept in the saved list as leaving does */
void gui_leave_now(void);
int gui_station(void);                                 /* for reports: the station shown (its ring index) */
/* the pointer: the Garage's item under it (>= 0) or -1, and its look (menu_pointer_kind) */
int gui_pointer_at(float x, float y, int *look);
void gui_click(int item, uint32_t button);
/* the pointer over an item (menu.h menu_hover): 1 when the item has a focus of its own (a machine, a part, a colour, a
 * shop line); `apply` gives it that focus as the pad would (no choice made) */
int gui_hover(int item, int apply, double now);
void gui_pointer(float x, float y, int valid, int held);
int gui_owns_right(float x, float y);
/* the EMBLEM station's view (menu_garage_ui.c): the zoom a step in (1) or out (-1), its share now; the home's views (0
 * the nose, 1 the tail, 2 right, 3 left, 4 above) and its 15-degree steps round and up; PLACE's steepest projector view */
void gui_station_zoom(int in);
float gui_station_zoomed(void);
void gui_station_view(int which);
void gui_station_step(int round_steps, int up_steps);
float gui_place_most(void);
int gui_station_way(float way[3]);  /* the station camera's way now in the machine's frame (a unit vector): 1, else 0 */

/* ---- Options (menu_options.c): menu.c's PAGE_OPTIONS is theirs, as PAGE_GARAGE is the stations' ---- */
void opt_focus_item(int item);                         /* the row of this item chosen (none: as it was) */
void opt_enter(double now);                            /* Options opens: the first row of the tab shown last */
/* each update at rest: GUI_LEAVE to leave; `repeat` a held direction's repeats this update (mui_repeat_update: the
 * sliders take them) */
int opt_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat);
int opt_leave_asked(void);                             /* the control line's Back clicked (once) */
void opt_draw(double now, float appear, int word_at_rest, float aspect, uint32_t picture_width);   /* both passes; appear 0..1;
                                                                    word_at_rest: no change on (menu.c glides the word then) */
int opt_pointer_at(float x, float y, int *look);
void opt_click(int item, uint32_t button);
int opt_hover(int item, int apply);                    /* as gui_hover: a row (its label, its value's parts) */
void opt_pointer(float x, float y, int valid, int held);
/* Practice (menu_practice.c): as Options' page */
void prk_enter(double now);
int prk_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat);   /* GUI_LEAVE to leave */
int prk_leave_asked(void);
/* a course's venue and track ("Port Town", "Aero Dive"; a name with no venue: the venue alone) (menu_coursepick.c) */
void menu_course_words(uint32_t course, char *venue, size_t vn, char *track, size_t tn);
void prk_draw(double now, float appear, int word_at_rest, float aspect, uint32_t picture_width);
int prk_pointer_at(float x, float y, int *look);
void prk_click(int item, uint32_t button);
int prk_hover(int item, int apply);
void prk_pointer(float x, float y, int valid, int held);   /* a setting row's bar dragged (menu_setrow.h) */
void prk_tune(void);
void prk_modes_changed(void);
int prk_asked(void);                                   /* START asked, not yet taken */
int prk_taken(void);                                   /* START taken: its race runs (render1-vk135) */
int prk_peek(int next_course, int *mode, uint32_t *course, uint32_t *rows);   /* the race START would ask for now */
void prk_race_back(void);                              /* a practice race handed back */
void prk_ask_again(int next_course);                   /* RETRY / NEXT COURSE after one */
uint32_t prk_course(void);
uint32_t prk_next_course(void);
int opt_reduced(void);                                 /* reduced motion (menu.h menu_set_reduced_motion) */
void opt_tune(void);                                   /* its numbers (menu-tune.txt options.*) */
int opt_hud_wanted(void);                              /* the frame rate or the inputs shown */
float opt_fps_clear(float W);                          /* the frame rate's box's left edge less a gap (W: not shown) */
int opt_inputs_shown(void);                            /* the inputs shown (bottom left, 40 to 342 across, from 889 down) */
void opt_hud_draw(float aspect, uint32_t picture_width, int menu_shown);   /* inside menu_gx_begin .. end */

/* ---- the live lobby view (menu.c; app_views.h app_hero_*; port/native/app/README-views.md "The live lobby view") ----
 * The Quick Play page's hero card, each frame it shows lobby `id`'s picture in the box x, y, w, h (EFB pixels):
 * menu_hero_frame asks for the lobby's live race (drawn at the largest divisor of the picture that still covers the box)
 * and, once it has caught up, lays its last picture cropped to the box (no fade: at once; the corners are the page's).
 * 0 when nothing was laid: the page shows the course's still. A frame without the call lets the view go (the page
 * left); menu_hero_let_go at once; menu_hero_join on JOIN (the scene load's hook: app_hero_handover). Off (APP_HERO not
 * 1, or a menu built without the program): nothing is asked or laid */
int menu_hero_frame(const char *id, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
/* the same view in a leaning frame (menu_gx_view_lay_lean; the lobby drive's strip, menu_online.c): asked while `id` is
 * given (NULL: not asked), its last kept picture laid at `amount` (the caller's: above 0 only once it has been ready).
 * 1: ready */
int menu_hero_frame_lean(const char *id, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t lean, float amount);
void menu_hero_let_go(const char *why);
void menu_hero_join(const char *id);
int mo_quick_live(char *id, size_t n);                 /* the lobby ANY LOBBY joins (the hero card's), when it races: 1 */

/* ---- the online screens (menu_online.c; README "Online: Join, the lobby and chat"): menu.c's PAGE_ONLINE, PAGE_QUICK
 * and PAGE_LOBBY are theirs for words and acts; menu.c places them (camera, planes, motion) ---- */
enum { MO_STAY, MO_LEAVE, MO_GARAGE };
void mo_frame(double now, int pages);                  /* each update: the link's view, the chat's new lines */
void mo_refresh(void);                                 /* the link's view again, at once (after an act: menu_custom.c) */
int mo_lobby_extra(int id);                            /* a custom lobby's roster button under the pointer (0x9700..) */
/* the name tags over the race (menu_tags.c; app/app_tags.h): this frame's taken (once a frame, the overlay's), and drawn */
int mtg_take(void);
void mtg_draw(float aspect, uint32_t picture_width);
int mo_server(void);                                   /* 0 no server, 1 connecting, 2 connected */
const char *mo_online_line(int row);                   /* the Online page's value lines */
int mo_online_dim(int row);
/* the Quick Play page (menu_quick.c; the view: mo_view, menu_social.h): ANY LOBBY's lobby (-1), A on a lobby (-1 queue) */
int mo_any_lobby(void);
int mo_quick_join(int lobby);
void mo_course_words(const char *name, char *venue, size_t vn, char *course, size_t cn);   /* "Port Town: Aero Dive" */
int mo_rejoin_offered(void);                           /* a race of the player's from before the program's start runs:
                                                          QUICK PLAY takes them to its lobby (menu_online_view.rejoin_offer) */
/* the lobby's machine sheet and the pointer (menu_online.c): shown now, an id of its own, hover, click */
int mo_sheet_now(void);
int mo_sheet_item(int id);
int mo_sheet_uses_z(void);   /* the MACHINE sheet shown takes Z itself (All 41): a pad's Z is not the chat's there */
int mo_sheet_hover(int id, int apply);
void mo_sheet_click(int id, uint32_t button);
void mo_lobby_enter(double now);
int mo_lobby_update(double now, uint32_t pressed, uint32_t held, double dt);   /* MO_* */
int mo_leave_hold(uint32_t held, double dt);          /* B held to leave, the page's and the watch's one hold: 1 filled */
float mo_leave_amount(void);                          /* that hold, 0..1 (its drawing) */
int mo_lobby_leave(void);                             /* out of the lobby, as the filled hold asks: MO_LEAVE */
void mo_racer_changed(void);   /* the Garage left back to the lobby: the racer kept goes to the server */
void mo_racer_kept(void);      /* the Garage kept the racer (anywhere): the link's copy of it follows */
const char *mo_left_lobby(void);
void mo_pointer(float x, float y, int valid, int held, float wheel);   /* EFB pixels (menu_ui_pointer's) */
void mo_lobby_hits(int id0);                           /* the lobby page's pointer regions' first id (menu.c's rows) */
int mo_lobby_pointer(int row);                         /* the pointer over a region (-1 none): 1 when it is one shown */
void mo_lobby_hover(int row);                          /* the pointer moved onto it (menu.h menu_hover): it takes the focus */
int mo_lobby_click(int row);                           /* a click on it: MO_STAY */
int mo_lobby_hints(const char *const **pairs);         /* the lobby page's hints now (pairs of button, word): count */
void mo_draw_cards(float appear);                      /* the machines' hand of a mode that sets them (over the page C) */
/* the lobby strip over the Garage while the player is in a lobby (README "The lobby strip in the Garage") */
int mo_strip_close(void);                              /* 1: the Garage closes by itself (the race is near, or started) */
int mo_strip_race_started(void);                       /* the lobby's race has started with the player in it */
void mo_draw_strip(double now, float appear, float aspect, uint32_t picture_width, int drive);   /* flat, fixed to the view; drive: the lobby drive's slim strip */

/* ---- colours (Direction D, Theme.axaml) ---- */
#define MENU_WHITE 0xFFFFFFFFu
#define MENU_DIM 0xBCC2BCFFu
#define MENU_FAINT 0x9BA29BFFu
#define MENU_OFF 0x5C615CFFu
#define MENU_ACCENT 0x3DFF6AFFu
#define MENU_BLACK 0x000000FFu
#endif
