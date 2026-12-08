/* menu_garage.h: the menu's Garage over the running demo race (README.md, "The Garage"). The game's own garage scene
 * (customize.rel's fn_3_20B3C: the room's stand from init/custom.gma, the game's garage light, the machine on its
 * stand) drawn with main.rel's own functions in our layer, while the race steps on underneath; the build edited live;
 * the followed seat races the build when the Garage is left (the demo only).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_GARAGE_H
#define MENU_GARAGE_H
#include <stddef.h>
#include <stdint.h>
#include "menu_gx.h"
#ifdef __cplusplus
extern "C" {
#endif

/* A build: the launcher's CustomBuild (Launcher.Core/CustomBuild.cs) for a custom machine, or a stock machine and its
 * colour. A custom part's colour is one of the part's four stock colours (main.rel .rodata 0xD048; 0 its own) or the
 * player's own paint (paint[k] RRGGBB00, colour[k] -1); the race block's entry carries it as the game's colour word
 * (core's CustomOfSeat, files_match.cpp). The machine setting is the seat's (0 acceleration .. 100 top speed). */
typedef struct garage_build {
    int custom;               /* 0 stock, 1 custom */
    int machine;              /* stock: 0-40 */
    int stock_colour;         /* stock: 0-3, the machine's four colours, or -1 its own paint (stock_paint) */
    uint32_t stock_paint;     /* stock: the machine's own paint, RRGGBB00 (stock_colour -1): core's paint.cpp */
    int part[3];              /* custom: body 0-24, cockpit 25-49, booster 50-74 */
    int colour[3];            /* custom: each part's stock colour 0-3, or -1 its paint */
    uint32_t paint[3];        /* custom: a part's own paint, RRGGBB00 (colour -1) */
    int pilot;                /* custom: 0-40, the stock machine whose pilot drives it */
    int setting;              /* 0..100 */
    uint32_t emblem;          /* later (accounts): an emblem's reference, 0 none; kept, never drawn yet */
    uint32_t trail;           /* the boost trail's one colour (RRGGBB00; 0 the game's own): its flame, boost flame,
                               * sparks and engine light (owner 2026-11-04: one colour); the player's, kept with the racer.
                               * A hue alone, at the trails' one level (garage_trail) */
} garage_build;

/* The TRAIL is a hue and nothing else (owner 2026-11-17: "We lock their brightness and richness. And just let them set
 * the color."): every trail has one richness and brightness (sim_trail.h sim_trail_locked: 204 and 51 of 255, the
 * game's own brightness and three times its richness), so none can be turned dark. garage_trail: a colour (RRGGBB00)
 * held to it, its hue kept; 0 for none or one with no hue (a grey): the game's own flame, each machine's as the disc
 * has it. The picker's level for it, 0..1: */
#define GARAGE_TRAIL_RICHNESS 0.75f       /* 1 - SIM_TRAIL_PALE / SIM_TRAIL_BRIGHT */
#define GARAGE_TRAIL_BRIGHTNESS 0.8f      /* SIM_TRAIL_BRIGHT / 255 */
uint32_t garage_trail(uint32_t rgb);

/* ---- the engine: the pages (menu_garage_rows.c today; the Garage's own elements next) sit on these ---- */
int garage_init(void);                          /* once, at the menu's start (the race stands): 0 ok */
int garage_ready(void);

/* the build edited: begun from the followed seat's, set whole (the stand follows at once) */
void garage_begin(void);
void garage_get(garage_build *out);
void garage_set(const garage_build *b);
/* the stand shows another build (a part or colour hovered, a saved build looked at) while the edited one stays */
/* the edited stock machine's colour alone (0-3, or -1 its own paint RRGGBB00): the build edited, the stand when it
 * holds that machine, the followed seat when it races it (painted, no swap); a custom build: nothing */
void garage_edit_look(int stock_colour, uint32_t paint);
void garage_preview(const garage_build *b);
void garage_preview_end(void);
/* a custom build's three colour words as the game's garage record holds them (a part in its own colours: its stock
 * colour 0 word; the race entry's 0 is the image's) */
void garage_record_words(const garage_build *b, uint32_t out[3]);
/* a complete custom build from a stock one (CustomBuild.First's parts, the stock machine's pilot); a custom one as is */
void garage_first_custom(const garage_build *from, garage_build *out);
/* the build (NULL: the edited one) into garage-builds.json beside the program (GARAGE_BUILDS): 0 ok */
int garage_save(const garage_build *b);
/* the saved builds (garage-builds.json, read again when it changed; thousands fine), in the file's order: a build the
 * Garage cannot make (a part of another kind, a machine past the 41) is left out. Same-name builds are told apart by
 * same_name (1.., the file's order) of same_names; garage_saved_label names one so ("Blue Falcon 2/3"). */
typedef struct garage_saved {
    garage_build build;
    char name[64];                        /* the file's name (a build without one: garage_name's) */
    int index;                            /* its place in the file */
    int same_name, same_names;
} garage_saved;
int garage_saved_count(void);
const garage_saved *garage_saved_at(int i);     /* NULL past the end; valid until the next garage_saved_* or save */
const char *garage_saved_label(int i, char *out, size_t n);
/* the saved list written again with these builds (indices of garage_saved_at) in this order, the others left out (the
 * Workshop's Move and Delete): 0 ok. Written beside and renamed over, as garage_save */
int garage_saved_rewrite(const int *order, int n);
/* a build's members as the match file's seat carries them (files_match.cpp FromMatch: "machine" and "stockColor" or
 * "color", or "custom"; "setting"), garage_save's text: a race from the menu's seat 0 (M0). snprintf's count */
int garage_seat_members(const garage_build *b, char *out, size_t n);
/* a race from the menu's seat 0 (Solo RACE, Practice): the build's members as one object, and the racer's TRAIL as the
 * seat's "trail" (normal, boost and sparks the one colour, as the online racer's BoostTrail: files_match.cpp
 * TrailOfSeat puts it in the race block; none, the game's own). The TRAIL is the racer's, never a saved build's, so
 * garage_seat_members has none. snprintf's count */
int garage_race_seat(const garage_build *b, char *out, size_t n);
/* the edited build races (the demo only: the race block, through core's CustomEntry), and is kept in the player's
 * settings (settings.json "racer", the launcher's form) for the next start: 0 ok */
int garage_race(void);
/* (render1-vk135) a build's machine id as its racer has it (a stock machine's, or the custom id); NULL: the build the followed
 * seat races (-1 none yet) */
int garage_machine_id(const garage_build *b);
/* only kept in the player's settings, nothing raced (the lobby's race has already started: menu.c, the Garage closed by
 * itself while the demo hands back) */
void garage_keep_edit(void);
/* before a race from the menu starts from the boot's state: the stand's models given back (shown again after it) */
void garage_drop(void);
/* a course switch's cut behind the menu (app_races.h app_races_leaving), the old race still running: the stand's and
 * the thumbnail's models and the live swap's model given back in that race's tables; the stand loads again in the
 * new race, whose followed seat gets the raced build's look (garage_frame) */
void garage_races_leaving(void);
void garage_races_shown(void);     /* app_races.c: a course switch's new race, before its first picture: the seat's paint */
/* each menu frame: a new demo race's followed seat in the raced build's stock colour or paint */
void garage_frame(void);
int garage_demo_look_now(void);       /* ... and the raced build swapped in at once if the seat has another (menu.c wb_shown) */
void garage_demo_emblems_now(void);   /* the way back's cut: the followed seat's emblems at once (menu.c wb_shown) */

/* the game's data, for the pages: names (the game's, into `out`) and a part's four stock colours (RRGGBB00; 0 the
 * part's own) */
const char *garage_name(const garage_build *b, char *out, size_t n);
const char *garage_machine_name(int id, char *out, size_t n);
const char *garage_pilot_name(int id, char *out, size_t n);
/* a stock machine's own name for its files (car.c fn_1_80CC4's table, .data 0x1F4FC: "gfox" for vehicle/gfox_e.arc.lz,
 * vehicle/gfox/...) */
const char *garage_machine_file(int id, char *out, size_t n);
/* the stand's machine wears these four emblems (the EMBLEM station's, live; NULL none) until garage_stand_emblems_auto
 * (then each machine shown wears its own kept set: menu_emblem_store.h). README.md "Emblems: the station" */
struct emblem_set;
void garage_stand_emblems(const struct emblem_set *set);
void garage_stand_emblems_auto(void);
/* slot `slot` of the stand's machine as drawn this frame: the machine's model-view (`mv`, 3 x 4 by rows, to the
 * camera's space), the stand's lens (`lens`: 1 / tan(half fov), the shift x 2, the aspect: a camera point's picture
 * x = (lens0 x / -z - lens1 + 1) 540 lens2, y = (1 - lens0 lens2 y / -z) 540, 1080ths) and the projector's square in
 * the machine's frame (corners in order round it) where its middle ray enters the part's box `lo` `hi` (`nearq`) and
 * at the target or where the ray leaves the box (`farq`); NULL boxes: both at the target. 0 when not drawn */
int garage_stand_emblem_frame(int slot, const float lo[3], const float hi[3], float mv[12], float lens[3],
                              float nearq[4][3], float farq[4][3]);
/* "From this face" (the EMBLEM station): the stand's machine's surface under a ray, from the game's own drawing of it
 * at the stand's next draw (gfx's vertex tap and its faces). garage_stand_pick_ask: kind 1 through the picture's point
 * a = (x, y) in 1080ths (from the camera), kind 2 the ray from a along b in the machine's frame. garage_stand_pick_take:
 * -1 not answered yet; 0 nothing hit (or not asked); 1 and the point and the face's normal (towards the ray's start:
 * the faces round the point within 25 degrees, averaged by area) in the machine's frame. _drop forgets a question.
 * GARAGE_PICK_LOG=1 says each answer. */
void garage_stand_pick_ask(int kind, const float a[3], const float b[3]);
int garage_stand_pick_take(float at[3], float normal[3]);
void garage_stand_pick_drop(void);
const char *garage_part_name(int part, char *out, size_t n);
uint32_t garage_part_colour(int part, int n);
/* a stock machine's colour set n (0-3) as a swatch (RRGGBB00): the colour most of that set's paint has, as the
 * launcher shows it (core paint StockSwatches); 0 when the machine's files hold no paint */
uint32_t garage_machine_colour(int machine, int n);

/* Colours, part by part (k: 0 body, 1 cockpit, 2 booster) or the stock machine's, on a build the page then sets or
 * previews (garage_set / garage_preview): one of the part's four stock colours (n 0-3, 0 the part's own), or own
 * paint (RRGGBB00). A stock machine's: n 0-3 of its four, or own paint. */
void garage_part_stock(garage_build *b, int k, int n);
void garage_part_paint(garage_build *b, int k, uint32_t rgb);
void garage_machine_stock(garage_build *b, int n);
void garage_machine_paint(garage_build *b, uint32_t rgb);
/* the part's colour word as the race carries it (CustomBuild.cs PartColourWords.Word: 0 the part's own, else RGB and
 * paint slot 1), and the colour it shows (RRGGBB00: its stock colour's or its paint) */
uint32_t garage_colour_word(const garage_build *b, int k);
uint32_t garage_part_shown(const garage_build *b, int k);
/* the edited build's part k in stock colour n (0-3), or in paint `rgb` when n is -1: set (the stand follows) or
 * previewed (the edited build stays) */
void garage_set_part_colour(int k, int n, uint32_t rgb);
void garage_preview_part_colour(int k, int n, uint32_t rgb);

/* The stats the game's garage shows, by its own functions (README "The Garage"): the machine select's three letters
 * (body, boost, grip: 1 A .. 5 E; a parts machine's are its body's, booster's and cockpit's grades), the weight in kg
 * as the garage prints it, and for a parts machine each part's grade and weight as the parts list shows them (the
 * grade 0-9 and its text, "A".."E"). b NULL: the edited build. 0 ok, -1 not a build or the Garage not ready. */
typedef struct garage_stats {
    int letter[3];                        /* body, boost, grip */
    char letter_text[3][2];
    int weight;
    float part_weight[3];                 /* a parts machine: body, cockpit, booster */
    int part_grade[3];
    char part_grade_text[3][8];
} garage_stats;
int garage_stats_of(const garage_build *b, garage_stats *out);
int garage_part_stats(int part, float *weight, int *grade, char *text, size_t n);   /* one part, for a parts list */
/* the machine select's speed curve for a build at a setting (0..100): the game's 76 points (every tenth of 750 steps
 * and the last), each a fraction of the panel's height as the game draws it; 0, or -1 */
#define GARAGE_CURVE_N 76
int garage_curve(const garage_build *b, int setting, float out[GARAGE_CURVE_N]);
/* the curve's colours as the panel shimmers them (fn_1_139440, a player not yet decided): each point's colour a
 * triangle wave between the panel's two (.rodata 0x8B88 and 0x8B8C), its phase 1 + 0.5 i / 750 - (frame % 220) / 220,
 * mixed as fn_1_539CC does, alpha 0xA0; `frame` the game's frames (60 a second). RRGGBBAA; 0, or -1 not ready */
int garage_curve_colours(float frame, uint32_t out[GARAGE_CURVE_N]);

/* The scene into this frame's picture, from the overlay hook, before the menu's own drawing: `eye` and `look` are the
 * camera in the machine's frame (the menu's Blender units: the machine at the origin facing -Y, Z up), so the stand's
 * machine sits where the racing one does in the race's picture; `amount` 0..1 is how much of the garage shows over
 * the race (the blend), `spin` the turntable's angle in degrees, `scale` the racing machine's (its matrix's). */
/* High refresh (menu.h menu_host_at): the room's corrections for a picture between whose menu camera is at eye_t/look_t,
 * the true picture's at eye_n/look_n (Blender units, the machine's frame), the turntable `spin_by` degrees on and the
 * machine `machine_by` (the turntable's): [0] the room (its backdrop, the translucent parts), [1] the
 * stand, [2] the machine on it. 4x4, row-major. */
void garage_host(const float eye_n[3], const float look_n[3], const float eye_t[3], const float look_t[3], float scale,
                 float spin_by, float machine_by, float host[3][16]);
/* The backdrop's two scrolls (menu.h kinds 6 and 7; MENU_MARK(7) its rings, (8) its side frames and last band): each
 * band's move in the backdrop's own view at `share` of the way to the coming true picture, by the game's law for the
 * bands (fn_1_133E04) at the room's clock as drawn and as the coming picture will have it. 4x4, row-major; the
 * identity before the backdrop was drawn. Drawn with the game's own lens: no lens of a picture between goes ahead. */
void garage_backdrop_host(double share, float host[2][16]);
int garage_draw(const float eye[3], const float look[3], float tan_half_hfov, float aspect, float shift, float amount,
                float spin, float scale);   /* 1 drawn (its depth left in the picture), 0 not */
/* its projection's planes (the game's units: GARAGE_NEAR / scale in the menu's Blender units, for menu_gx_3d_scene) and
 * the stand's place, the turntable's origin on which the machine stands (Blender units over the machine's frame's
 * origin: room_point's 0.12) */
#define GARAGE_NEAR 0.1f
#define GARAGE_FAR 3000.0f
#define GARAGE_STAND_Z 0.12f

/* The machine opened (a custom one, the Garage's per-part stations): each part's offset from its place on the machine,
 * in the machine's own units (x across, y up, z back; the body's moves the whole), drawn by the game's own parts draw
 * (fn_1_14E2DC) with the body's attachment points moved for the draw and put back after it. NULL or all 0: closed, the
 * draw exactly as before. */
void garage_open(const float off[3][3]);
/* The stand's machine fires its trail (PAINT > TRAIL): its flames, boost and sparks in one colour (RRGGBB00, drawn at
 * the trails' level; 0 the
 * machine's own), a boost every few seconds, eased in and out; drawn with the stand's machine only (picture only: the
 * race's own trail is the race block's, set when the build races). Asked each frame while it shows */
void garage_stand_trail(int on, uint32_t rgb);
/* The stand's machine changes (garage_set, garage_preview): the new models are loaded at once into a set of their own and
 * the old ones freed once Aurora has drawn past them. Held (garage_stand_hold(1): menu.c garage_change, THE ONE MACHINE CHANGE), a new
 * machine waits loaded, garage_stand_pending() 1, until garage_stand_flip() shows it; not held, it shows at once (holding
 * off shows a waiting one). A colour change on the machine shown is never held. */
void garage_stand_hold(int on);
int garage_stand_pending(void);
void garage_stand_flip(void);
/* part k's place on the stand as the last frame drew it (0 body, 1 cockpit, 2 booster; the opening's offsets included), in
 * the menu's Blender units (the machine's frame, as garage_draw's eye and look): 1, or 0 with no parts machine drawn */
int garage_part_anchor(int k, float out[3]);
/* a point of the machine's own frame (x across, y up, z back) on the stand turned `turn` degrees, in the menu's units */
void garage_stand_point(const float l[3], float turn, float out[3]);
/* The stand's custom machine's three parts as boxes in the machine's own frame, closed (each part where the game puts
 * it: the cockpit and the booster at the body's attachment points), and their part numbers: 1, or 0 while one is not
 * measured yet or no parts machine stands there. garage_parts_measure measures the stand's parts not measured yet from
 * the game's own drawing of each (once a part, kept; inside the menu's drawing, where garage_grid_measure may be
 * called). */
int garage_part_boxes(int id[3], float lo[3][3], float hi[3][3]);
void garage_parts_measure(void);
/* CHOOSE's live machines (the machine select's own 41, vehicle_sel.arc): 2 when they can be drawn now, loading them
 * at the first ask (each frame CHOOSE's STOCK shelf shows: kept while asked, given back some seconds after); drawn
 * live inside the menu's drawing between garage_grid_begin and _end, each machine (0-40) in its box (EFB pixels) turned
 * `spin` degrees from the stills' view, darkened when not owned */
int garage_grid_ready(void);   /* 2 ready, 1 loading (in slices: never in one frame), 0 not now, -1 never (the stills) */
void garage_grid_prepare(void);  /* loaded ahead once (the menu's start), kept until CHOOSE has drawn them */
int garage_grid_state(void);     /* as garage_grid_ready's answer, asking nothing */
#define GARAGE_GRID_ROOM 1.35f   /* a cell's box this much larger than its machine's still: its turn stays inside */
int garage_grid_can(void);      /* 1 when garage_grid_begin would draw now */
uint32_t garage_grid_key(void);  /* the light and the models' load a cell at rest was drawn with (kept cells: same key) */
/* a grid machine's colour (the machine choice's X and Y; menu_mpick.h "the machines' looks"): machine (0-40) in its
 * stock colour n (0-3), or its own paint (n -1, RRGGBB00), on its texture copy, as the stand's machine is painted:
 * 1 it is so (now, or already), 0 not now (the machines are not loaded: asked again), -1 it cannot be (asked once a
 * load). garage_grid_look_key: the colour last asked of it (0 its own; a kept cell's key holds it) */
int garage_grid_look(int machine, int stock_colour, uint32_t paint);
uint32_t garage_grid_look_key(int machine);
/* a cell at rest kept: CHOOSE's machine drawn alone over black and over white into two copies of rectangle r (EFB
 * pixels: menu_gx_rect_of's of the box x0 y0 x1 y1), for menu_gx_lay_kept; 0 when it cannot be drawn now. `turning`
 * as garage_grid_cell's (a moving cell's pair for its outline: its pictures between turn with it) */
int garage_grid_capture(int machine, float x0, float y0, float x1, float y1, float spin, int dark, int turning,
                        const uint32_t r[4], menu_gx_key black, menu_gx_key white);
/* each machine fitted to its cell by its real drawn bounds (menu_garage.c "fitted by its real drawn bounds").
 * garage_grid_measure: the machines measured, a few a call, from the game's own drawing of each (once a machine, kept;
 * inside the menu's drawing where garage_grid_capture may be called); garage_grid_measured: 1 once all are (no cell is
 * drawn before). garage_grid_room: the room a cell gives its machine, as shares of the box's half width and height:
 * rest_x, rest_y what its bounds fill at rest (the larger it can be with both kept), turn_x, turn_y what it may reach
 * while it turns. Set before garage_grid_begin / _capture; a kept cell's key must carry it. */
void garage_grid_room(float rest_x, float rest_y, float turn_x, float turn_y);
void garage_grid_measure(void);
int garage_grid_measured(void);
int garage_grid_begin(float x0, float y0, float x1, float y1);   /* over the region holding the boxes: 1 drawing */
void garage_grid_cell(int machine, float x0, float y0, float x1, float y1, float spin, int dark, int turning);
/* high refresh: the turning cells' speeds (degrees a second on the menu's clock) as this frame draws them: `turning` 1
 * the focused one (menu.h kind 4), 2 the one turning back (kind 5); garage_grid_host: their corrections `seconds` after
 * the true picture (each the identity before any grid is drawn) */
void garage_grid_turns(float focused_dps, float back_dps);
void garage_grid_host(double seconds, float host[2][16]);
/* the scene laid back: the boxes in `fade` (n of them, EFB pixels x0 y0 x1 y1, then the machines' alpha there) show
 * their machines at that alpha (fading in, a row sliding in), the rest at full */
void garage_grid_end(const float (*fade)[5], int n);
void garage_thumb_ask(const garage_build *b);   /* a build's thumbnail made at the next garage_thumbs_make (NULL: free the last) */
void garage_thumb_ask_raced(const garage_build *b);   /* ... a stock machine as it races (its own set: a mod's look) */
/* a part's thumbnail (PARTS' grids): the part alone (0-74) in its own colours, from one view and at one scale for all
 * the parts of its kind (their sizes compare), GARAGE_PART_W x GARAGE_PART_H EFB pixels (the parts are long and flat);
 * made, taken and freed as a build's */
#define GARAGE_PART_W 96
#define GARAGE_PART_H 64
void garage_thumb_ask_part(int part);
int garage_thumb_take(void);                     /* its image: -1 not yet, 0 could not be made */
void garage_thumb_reuse(int image);              /* the next one kept into this image's memory (0: new memory) */
void garage_thumbs_make(void);                  /* each picture, in the menu's overlay: the asked one made */
/* the game's machine setting for a new player: the machine select's own (sel.rel fn_10_4D78 puts each player's setting,
 * lbl_1_bss_8B3A0 + 0x9F, at 50 with the default machine) */
#define GARAGE_SETTING_DEFAULT 50
/* 1 when two builds are the same machine (the emblem's reference and the trail, the racer's, left out) */
int garage_same(const garage_build *a, const garage_build *b);

/* the music: 0 the course's music, 1 Feather (the game's customize.adx) over it while the course's goes on unheard */
void garage_music(float to_garage);

/* ---- the placeholder page (menu_garage_rows.c): rows with a value each, stepped left and right ---- */
enum { GARAGE_MACHINE, GARAGE_COLOUR, GARAGE_SETTING, GARAGE_BODY, GARAGE_COCKPIT, GARAGE_BOOSTER, GARAGE_PILOT,
       GARAGE_NAME, GARAGE_ITEMS };
const char *garage_rows_value(int item);        /* an item's value in words */
void garage_rows_step(int item, int step);      /* one step of an item */
void garage_rows_custom(void);                  /* the edited build made custom (complete) */
int garage_rows_is_custom(void);

#ifdef __cplusplus
}
#endif
#endif
