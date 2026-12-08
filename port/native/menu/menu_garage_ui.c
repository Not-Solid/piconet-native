/* menu_garage_ui.c: the Garage's two rooms (GARAGE.md; the owner's choice 2026-11-16, direction C "two rooms": the
 * scratchpad's garage-redesign/sheet-C-two-rooms.png, frames C1, C2, C3).
 *
 * SHOWROOM: the machine picker (menu_mpick.h) at the left, the chosen machine large on its stand at the right with its
 * name, BODY / BOOST / GRIP letters and weight at the top right, and the tiles PAINT, EMBLEM and SETTING (SHOP too with
 * Options' "Follow the game's progression") beside it. Right past the grid's last column reaches the tiles; A on one
 * opens it over the same view: the grid folds away, the tile grows into its panel at the right and the machine glides
 * left on its stand (the camera's lens shift alone). Foot: A Use, Y Delete (on a saved custom: held, as REPLAYS'; the
 * hint's plate fills; custom_delete), Z Workshop, B Leave, C Turn (the C-stick turns the machine on its stand).
 * WORKSHOP (Z): its own room, the camera round the stand to it. The player's customs listed at the left ("+ NEW" at the
 * top), the machine opened in the middle with callouts naming its parts and pilot, and the parts picker (menu_ppick.h:
 * BODY / COCKPIT / BOOSTER / PILOT on L and R, 5 x 5) at the right. Foot: A Fit, X Save, C Builds (the C-stick takes the
 * focus to the builds list and back), Z Showroom. In the builds list Y picks a build up to move it: Move, A Drop, Y
 * Delete, B Cancel (A6).
 *
 * Flat things are drawn in 2D (the picture's 1080ths, menu_gx_2d), fixed to the view (in no frame). The engine is
 * menu_garage.h's; nothing here touches the game's memory.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_garage.h"
#include "menu_gx.h"
#include "menu_progress.h"
#include "menu_pres.h"
#include "gfx.h"
#include "menu_2d.h"
#include "menu_tree.h"
#include "menu_glyph.h"
#include "menu_ui.h"
#include "menu_setrow.h"
#include "menu_mpick.h"
#include "menu_ppick.h"
#include "menu_cpick.h"
#include "menu_garage_emblem.h"
#include "menu_emblem_import.h"
#include "menu_emblem_store.h"

#define PI_F 3.14159265358979f
enum { RM_SHOWROOM, RM_WORKSHOP, ROOMS };
static const char *const s_room_word[ROOMS] = {"SHOWROOM", "WORKSHOP"};
static const char *const s_room_key[ROOMS] = {"showroom", "workshop"};
/* the Showroom's tiles, each opening a panel over the same view (OV_NONE: the grid) */
enum { OV_NONE, OV_PAINT, OV_EMBLEM, OV_SETTING, OV_SHOP, OVERLAYS };
static const char *const s_ov_word[OVERLAYS] = {"", "PAINT", "EMBLEM", "SETTING", "SHOP"};
/* (the shop's include speaks of a station; here it is an overlay) */
#define ST_SHOP OV_SHOP
static int shop_input(double now, uint32_t pr);
static void shop_enter(double now);
static void shop_preview_off(void);
static int shop_click(double now, int it, uint32_t btn);
static int shop_hover(double now, int it, int apply);


/* (the drawing's frame, below: the layout reads the picture's width) */
static float s_W;
static void layout(int force);
static float s_W_right(void);

/* ---- tuned (menu-tune.txt garage.<room>.*): each room's camera ----
 * stop: degrees round the stand (the machine's nose at 90), height, distance, look height (Blender units);
 * lens: millimetres, shift x, shift y. The menu has one lens (camera.lens_mm): a room's own is kept by its distance (the
 * same framing: distance x lens / the menu's), its vertical shift by its look height. */
static float s_stop[ROOMS][4] = {{60, 6.5f, 17.0f, 1.3f}, {130, 7.4f, 15.0f, 0.9f}};
static float s_lens[ROOMS][3] = {{36, -0.105f, 0.0f}, {34, 0.14f, -0.02f}};
/* a panel open over the Showroom: the machine's lens shift then (it glides left of the panel) */
static float s_panel_shift = 0.21f;
/* the EMBLEM station's camera (station_camera): the Showroom's brought nearer and higher (its distance's share, height
 * added, look height added, the lens's shift); PLACE's along the projector (its distance a share of the station's, the
 * steepest it looks down, degrees, the ease's seconds) */
static float s_station[4] = {0.8f, 2.2f, 0.2f, 0.2f};
static float s_place[3] = {0.75f, 68.0f, 0.35f};
/* the machine opened in the Workshop: the cockpit's lift, the booster's way back, the part changed coming forward, its
 * share down */
static float s_open[4] = {1.3f, 1.5f, 0.6f, 0.4f};
/* the opened machine's own view (below, "the opened machine's own view"): the view liked (degrees round from the nose,
 * degrees up), the seconds of its ease, the clear space between two parts wanted (the machine's units); its frame in the
 * picture's 1080ths: in from the builds list's side and from the parts' grid's, its top and its bottom */
static float s_view[4] = {52, 27, 0.6f, 0.15f};
static float s_view_frame[4] = {130, 110, 330, 810};
/* seconds: the swing's start and length, a row's fold, the stagger, the new room's rows' start, a panel's opening, the
 * machine's opening */
static float s_time[7] = {0.02f, 0.42f, 0.2f, 0.02f, 0.3f, 0.26f, 0.32f};
#define T_SWING_AT s_time[0]
#define T_SWING s_time[1]
#define T_FOLD s_time[2]
#define T_STAG (opt_reduced() ? 0.0f : s_time[3])   /* (reduced motion: the rows together) */
#define T_IN_AT s_time[4]
#define T_PANEL s_time[5]
#define T_OPEN s_time[6]
#define TURN_DPS 150.0f                   /* the C-stick's turn of the machine on its stand, degrees a second */

void gui_tune(void)
{
    char k[48];
    for (int i = 0; i < ROOMS; i++) {
        snprintf(k, sizeof k, "garage.%s.stop", s_room_key[i]);
        menu_tune_float(k, s_stop[i], 4, 0, 0, "the room's camera: degrees round the stand (nose 90), height, distance, look height");
        snprintf(k, sizeof k, "garage.%s.lens", s_room_key[i]);
        menu_tune_float(k, s_lens[i], 3, 0, 0, "the room's lens: millimetres, shift x, shift y");
    }
    menu_tune_float("garage.panel_shift", &s_panel_shift, 1, -1, 1, "the machine's lens shift with a Showroom panel open");
    menu_tune_float("garage.station", s_station, 4, 0, 0, "the EMBLEM station's camera: distance share, height added, look height added, lens shift");
    menu_tune_float("garage.place", s_place, 3, 0, 0, "PLACE's camera along the projector: distance share of the station's, steepest degrees down, ease seconds");
    menu_tune_float("garage.open", s_open, 4, 0, 0, "the machine opened: cockpit lift, booster back, the part changed forward, its share down");
    menu_tune_float("garage.open_view", s_view, 4, 0, 0, "the machine opened, its view: degrees round from the nose, degrees up, s of the ease, the space between parts wanted");
    menu_tune_float("garage.open_frame", s_view_frame, 4, 0, 0, "the machine opened, its frame (1080ths): in from the list, in from the parts, top, bottom");
    menu_tune_float("garage.room_time", s_time, 4, 0, 0, "s: the swing's start and length, a row's fold, the stagger");
    menu_tune_float("garage.room_time2", s_time + 4, 3, 0, 0, "s: the new rows' start, a panel's opening, the machine's opening");
}

/* ---- easing ---- */
static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float bez(float x, const float p[4])
{
    x = clamp01(x);
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 24; i++) {
        t = (lo + hi) / 2;
        const float u = 1 - t, xt = 3 * u * u * t * p[0] + 3 * u * t * t * p[2] + t * t * t;
        if (xt < x)
            lo = t;
        else
            hi = t;
    }
    const float u = 1 - t;
    return 3 * u * u * t * p[1] + 3 * u * t * t * p[3] + t * t * t;
}
/* (Options' Reduced motion: the panels, the folds and the rooms' swing are at once, as menu.c's page changes) */
static float ease(float x) { return opt_reduced() ? (x < 0 ? 0.0f : 1.0f) : bez(x, MT.ease_d); }
static float ease_cam(float x) { return opt_reduced() ? (x < 0 ? 0.0f : 1.0f) : bez(x, MT.ease_orbit); }

/* ---- state ---- */
enum { TB_PAINT, TB_EMBLEM, TB_SETTING, TB_SHOP };
enum { PT_PARTS = 3 };                    /* PAINT's tabs: the parts (0-2) or the machine (0), then TRAIL */
#define IT_BASE 0x2000
enum {
    IT_HINT = IT_BASE, IT_ROOM = IT_BASE + 0x10, IT_TILE = IT_BASE + 0x20, IT_TAB = IT_BASE + 0x30, IT_LIST = IT_BASE + 0x40,
    IT_STAND = IT_BASE + 0x60,            /* the opened machine itself: dragged, it turns */
    IT_SHOP = IT_BASE + 0x100, IT_SHOPROW = IT_BASE + 0x110, IT_SHL = IT_BASE + 0x130, IT_SHR, IT_RAIL = IT_BASE + 0x140,
    IT_GRID = IT_BASE + 0x200, IT_PARTS = IT_GRID + MPICK_HITS, IT_COLOUR = IT_PARTS + PPICK_HITS,
    IT_EMBLEM = IT_COLOUR + CPICK_HITS,   /* the EMBLEM station's (menu_garage_emblem.h gemb_hover / gemb_click) */
    IT_END = IT_EMBLEM + GEMB_HITS
};
#define LIST_ROWS 8
static struct {
    int room, from, dir;                  /* the room (arrived at or swinging to), the one left */
    double t0;                            /* the swing's start (-1e9: none) */
    int ov, ov_from;                      /* the panel open over the Showroom (OV_NONE: the grid), the one before */
    double ov_t0;
    int tiles, tile;                      /* the focus on the tiles (not the grid), the tile focused */
    double last;
    mpick grid;
    ppick parts;
    cpick col;
    int previewed;                        /* the stand shows a preview (a part, a colour, a build in the list) */
    garage_build pview;
    int ptab;                             /* PAINT's tab: a part 0-2 (the machine 0 for a stock one), or PT_PARTS: TRAIL */
    /* the Workshop's builds list */
    int list, lcell, ltop;                /* the focus in the list; its cell (0 "+ NEW", then the customs); its top row */
    int moving, move_to;                  /* a build picked up (Y): its place as moved */
    double list_t;
    int zheld;
    float turn;                           /* the C-stick's turn now, degrees a second */
    /* the machine's opening */
    float open_from, open_to;
    double open_t0;
    float fwd[3];
    garage_build hb;                      /* the headline's build and stats */
    garage_stats hst;
    int hst_ok;
    float px, py;                         /* the pointer */
    int pvalid, pheld, drag;
    float rail[2];
    float drag_x;                         /* the opened machine turned by the pointer: where it was last */
    float drag_turn;                      /* the EMBLEM station's machine dragged: degrees not yet taken (gui_turn_take) */
    garage_build last_custom;             /* the last custom chosen (the Workshop opens on it) */
    int last_custom_ok;
    garage_build ws_stock;                /* the stock machine chosen when the Workshop opened on a custom */
    int ws_stock_on;                      /* ... chosen again on the way out, nothing done there */
    /* the Showroom's delete: Y held on a saved custom (as REPLAYS' Y held Delete: the hint's plate fills) */
    mui_hold del;
    int del_held, del_of;                 /* Y pressed and held; on which custom (its index; -1 none) */
    /* the EMBLEM station's 3D view (README.md "Emblems: snapping, faces, mouse and keys"): the pointer's buttons held
     * (bit 0 left, 1 right, 2 middle), the drag on the machine (its start, moved past the click's slop), a right or
     * middle drag orbiting it, the buttons a right click hands the next update (Back), the view's zoom (its distance
     * a share of the station's) and its elevation added (degrees, the home's), the turntable's raw angle under a
     * snapping drag */
    int pbtn;
    float pdown_x, pdown_y;
    int pmoved;
    int orbit;                            /* the button orbiting (2 right, 4 middle), 0 none */
    float orbit_x, orbit_y;
    uint32_t inject;
    float st_zoom, st_el;
    float snap_raw;
} U = {.t0 = -1e9, .ov_t0 = -1e9, .st_zoom = 1.0f};

static void build_now(garage_build *b) { garage_get(b); }
/* what the stand shows: a preview (a part, a colour, a build rested on in the Workshop's list), else the chosen build;
 * the racer's TRAIL and setting stay the chosen one's (they go with the racer: use_machine) unless the preview changes
 * them (a panel's) */
static void shown_build(garage_build *b)
{
    build_now(b);
    if (!U.previewed)
        return;
    const garage_build c = *b;
    *b = U.pview;
    if (U.ov == OV_NONE && U.ov_from == OV_NONE)
        b->trail = c.trail, b->setting = c.setting;
}
static int is_custom(void)
{
    garage_build b;
    build_now(&b);
    return b.custom;
}
int gui_station(void) { return U.room * 8 + U.ov; }
float gui_turn(void) { return U.turn; }
int gui_turn_holds(void) { return U.room == RM_SHOWROOM && U.ov == OV_EMBLEM; }
float gui_turn_take(void)
{
    const float d = U.drag_turn;
    U.drag_turn = 0;
    return d;
}
/* ---- the camera: a room's stop, the swing between the two, a panel's lens shift ---- */
static void stop_camera(int s, float az_deg, float loc[3], float look[3], float *shift)
{
    const float lens_menu = 18.0f / MT.tan_half_hfov;
    const float k = lens_menu / s_lens[s][0];
    const float a = (az_deg + 180.0f) * PI_F / 180.0f, r = s_stop[s][2] * k;
    look[0] = 0, look[1] = 0;
    look[2] = s_stop[s][3] + 2.0f * s_lens[s][2] * s_stop[s][2] * k * MT.tan_half_hfov;
    loc[0] = r * cosf(a), loc[1] = r * sinf(a), loc[2] = look[2] + (s_stop[s][1] - s_stop[s][3]) * k;
    *shift = s_lens[s][1];
}
/* how far a panel is open over the Showroom (0 the grid, 1 a panel) */
static float panel_open(double now)
{
    const float t = ease((float)((now - U.ov_t0) / T_PANEL));
    const float to = U.ov != OV_NONE ? 1.0f : 0.0f, from = U.ov_from != OV_NONE ? 1.0f : 0.0f;
    return from + (to - from) * t;
}
static void view_camera(double now, float loc[3], float look[3], float *shift);
static void station_camera(double now, float loc[3], float look[3], float *shift);
static float station_share(double now);
/* a room's camera now: its stop, the Workshop's moved to the opened machine's own view as far as that is on */
static void room_camera(double now, int s, float az_deg, float loc[3], float look[3], float *shift)
{
    stop_camera(s, az_deg, loc, look, shift);
    if (s == RM_WORKSHOP)
        view_camera(now, loc, look, shift);
}
void gui_camera(double now, int rest, float loc[3], float look[3], float *shift)
{
    const float u = rest ? 1.0f : ease_cam((float)((now - U.t0 - T_SWING_AT) / T_SWING));
    float pshift = 0;
    if (U.room == RM_SHOWROOM || U.from == RM_SHOWROOM) {
        const float p = panel_open(now) * (U.room == RM_SHOWROOM ? (u >= 1 ? 1 : u) : (u >= 1 ? 0 : 1 - u));
        pshift = (s_panel_shift - s_lens[RM_SHOWROOM][1]) * p;
    }
    if (u >= 1.0f || U.from == U.room) {
        room_camera(now, U.room, s_stop[U.room][0], loc, look, shift);
        *shift += pshift;
        const float q = U.room == RM_SHOWROOM ? station_share(now) : 0.0f;
        if (q > 0) {                          /* the EMBLEM station's own, as far as its panel is open */
            float sl[3], sk[3], ss;
            station_camera(now, sl, sk, &ss);
            for (int i = 0; i < 3; i++)
                loc[i] += (sl[i] - loc[i]) * q, look[i] += (sk[i] - look[i]) * q;
            *shift += (ss - *shift) * q;
        }
        return;
    }
    float az0 = s_stop[U.from][0], az1 = s_stop[U.room][0];
    if (U.dir > 0 && az1 < az0)
        az1 += 360;
    if (U.dir < 0 && az1 > az0)
        az1 -= 360;
    float l0[3], k0[3], s0, l1[3], k1[3], s1;
    room_camera(now, U.from, az0, l0, k0, &s0);
    room_camera(now, U.room, az1, l1, k1, &s1);
    const float r0 = hypotf(l0[0], l0[1]), r1 = hypotf(l1[0], l1[1]);
    const float az = (az0 + (az1 - az0) * u + 180.0f) * PI_F / 180.0f, r = r0 + (r1 - r0) * u;
    loc[0] = r * cosf(az), loc[1] = r * sinf(az), loc[2] = l0[2] + (l1[2] - l0[2]) * u;
    for (int i = 0; i < 3; i++)
        look[i] = k0[i] + (k1[i] - k0[i]) * u;
    *shift = s0 + (s1 - s0) * u + pshift;
}

/* ---- the machine's opening (Teardown): open in the Workshop for a custom machine ---- */
static float open_now(double now)
{
    const float t = (float)((now - U.open_t0) / T_OPEN);
    return U.open_from + (U.open_to - U.open_from) * ease(t);
}
static void open_aim(double now, double delay)
{
    const float to = U.room == RM_WORKSHOP && is_custom() && !U.zheld ? 1.0f : 0.0f;
    if (to == U.open_to)
        return;
    U.open_from = open_now(now), U.open_to = to, U.open_t0 = now + delay;
}
static void open_apply(double now)
{
    const double dt = now - U.last > 0 && now - U.last < 0.25 ? now - U.last : 0;
    const float a = open_now(now);
    for (int k = 0; k < 3; k++) {
        const int focus = U.room == RM_WORKSHOP && !U.list && U.parts.kind == k;
        const float to = focus && a > 0.5f ? 1.0f : 0.0f;
        U.fwd[k] = opt_reduced() ? to : U.fwd[k] + (to - U.fwd[k]) * (float)(1.0 - exp(-dt / 0.07));   /* (reduced motion: at once) */
    }
    float off[3][3] = {{0}};
    off[1][1] = s_open[0] * a + s_open[2] * U.fwd[1] * a;
    off[2][2] = s_open[1] * a + s_open[2] * U.fwd[2] * a;
    off[0][2] = -s_open[2] * U.fwd[0] * a;
    off[0][1] = -s_open[3] * s_open[2] * U.fwd[0] * a;
    garage_open(a > 0.001f ? (const float (*)[3])off : NULL);
}

/* ---- the opened machine's own view (owner 2026-11-17: "The garage teardown in the workshop for custom machines doesn't
 * pick a rotation angle that works to visually see everything in a pleasant way. It just is locked to whatever angle
 * the other view had.") ----
 * While the machine is open the Workshop's camera and the turntable are the view's, chosen from the parts as they
 * lie: each part's box (garage_part_boxes: measured from the game's own drawing of it), put where the opening puts it.
 *  - The angle: a raised three-quarter view from the nose's side, the turntable's turn and the camera's height taken
 *    from a small table of views (view_choose) by three things: how large the whole spread can be in its frame from
 *    there, how far apart the parts stay in the picture (their boxes' outlines as seen: none over another), and how near
 *    the view liked (s_view). Of the machine's two sides, the one the turntable is nearer to.
 *  - The frame: the camera's distance, its height and the lens's shift such that the whole spread (the part changed
 *    come forward too) fills the room between the builds list and the parts' grid less the callouts' (view_fit, the
 *    picture's own projection).
 *  - It eases (s_view[2] s, the camera's curve; Reduced motion: at once) from the view shown to the chosen one when
 *    the machine opens and when another part shows, and back when it closes: the camera to the room's own, the
 *    turntable to the angle it had, turning on from there.
 *  - The player's own turn (the machine dragged with the pointer) is added to the chosen one and kept until the view
 *    is left: the view turns no further by itself, the frame follows the turn.
 * The camera is a function of the time (the pictures between two true ones take it at theirs, menu.c camera_now). */
typedef struct {
    float loc[3], look[3], shift;
} view_cam;
static struct {
    int on;                               /* the view aimed at: the opened machine's own (0: the room's) */
    int hold;                             /* the turntable is the view's */
    int side;                             /* the machine's side shown (1 or -1) */
    int turned;                           /* the player has turned it: no turn of the view's own until it is left */
    double t0;                            /* the ease's start: the camera's and the turntable's */
    view_cam from, to;
    float spin_from, spin_by;             /* the turntable: from where, how far */
    float spin_back;                      /* its angle when the machine opened */
    float spin_seen;                      /* its angle now (menu.c's, each frame) */
    float user, user_fit;                 /* the player's own turn, degrees; the turn the frame was made for */
    float phi;                            /* the camera's height, degrees up */
    uint32_t sig;                         /* what the view was chosen for */
} V;
static float s_aspect;
static float wrap180(float d)
{
    d = fmodf(d, 360.0f);
    return d > 180 ? d - 360 : d < -180 ? d + 360 : d;
}
static float view_u(double now) { return ease_cam((float)((now - V.t0) / (s_view[2] > 0.01f ? s_view[2] : 0.01f))); }
static void view_now(double now, const view_cam *stop, view_cam *c)
{
    const view_cam *to = V.on ? &V.to : stop;
    const float u = view_u(now);
    for (int i = 0; i < 3; i++)
        c->loc[i] = V.from.loc[i] + (to->loc[i] - V.from.loc[i]) * u, c->look[i] = V.from.look[i] + (to->look[i] - V.from.look[i]) * u;
    c->shift = V.from.shift + (to->shift - V.from.shift) * u;
}
/* the Workshop's camera (its stop given) as the view has it now */
static void view_camera(double now, float loc[3], float look[3], float *shift)
{
    if (!V.on && !V.hold)
        return;                           /* the room's own */
    view_cam stop, c;
    memcpy(stop.loc, loc, 12), memcpy(stop.look, look, 12), stop.shift = *shift;
    view_now(now, &stop, &c);
    memcpy(loc, c.loc, 12), memcpy(look, c.look, 12), *shift = c.shift;
}
/* the parts opened: part k's box moved as the opening moves it (open_apply), `fwd` the part changed come forward */
static void view_box(int k, int fwd, const float lo[3], const float hi[3], float c[3], float h[3])
{
    const float f = fwd ? s_open[2] : 0.0f;
    const float off[3][3] = {{0, -s_open[3] * f, -f}, {0, s_open[0] + f, 0}, {0, 0, s_open[1] + f}};
    for (int i = 0; i < 3; i++)
        c[i] = (lo[i] + hi[i]) / 2 + off[k][i], h[i] = (hi[i] - lo[i]) / 2;
}
/* the camera's frame at the Workshop's place round the stand, `phi` degrees up: right, up and toward the machine */
static void view_basis(float phi, float right[3], float up[3], float fwd[3])
{
    const float a = (s_stop[RM_WORKSHOP][0] + 180.0f) * PI_F / 180.0f, p = phi * PI_F / 180.0f;
    fwd[0] = -cosf(p) * cosf(a), fwd[1] = -cosf(p) * sinf(a), fwd[2] = -sinf(p);
    right[0] = -sinf(a), right[1] = cosf(a), right[2] = 0;
    up[0] = right[1] * fwd[2] - right[2] * fwd[1], up[1] = right[2] * fwd[0] - right[0] * fwd[2];
    up[2] = right[0] * fwd[1] - right[1] * fwd[0];
}
/* a view of the opened parts, the turntable at `turn`, the camera `phi` up, seen flat (no perspective): how large the
 * spread can be in a frame fw x fh (1080ths a unit), and the least clear space between two parts' outlines (below 0:
 * one over another by that much). The boxes share their axes, so their outlines' edges run along the three axes as
 * seen: two outlines are apart by the largest of their distances across those three */
static void view_measure(const float lo[3][3], const float hi[3][3], float turn, float phi, float fw, float fh, float *fit, float *gap)
{
    float right[3], up[3], f[3], o[3], ax[3][2];
    view_basis(phi, right, up, f);
    const float zero[3] = {0, 0, 0};
    garage_stand_point(zero, turn, o);
    for (int j = 0; j < 3; j++) {
        float e[3] = {0, 0, 0}, m[3];
        e[j] = 1;
        garage_stand_point(e, turn, m);
        for (int i = 0; i < 3; i++)
            m[i] -= o[i];
        ax[j][0] = m[0] * right[0] + m[1] * right[1] + m[2] * right[2], ax[j][1] = m[0] * up[0] + m[1] * up[1] + m[2] * up[2];
    }
    float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f, c2[3][2], h3[3][3];
    for (int k = 0; k < 3; k++) {
        float c[3], m[3];
        for (int fwd = 1; fwd >= 0; fwd--) {     /* the frame's: come forward too; the outlines': as opened (kept last) */
            view_box(k, fwd, lo[k], hi[k], c, h3[k]);
            garage_stand_point(c, turn, m);
            c2[k][0] = m[0] * right[0] + m[1] * right[1] + m[2] * right[2], c2[k][1] = m[0] * up[0] + m[1] * up[1] + m[2] * up[2];
            const float rx = h3[k][0] * fabsf(ax[0][0]) + h3[k][1] * fabsf(ax[1][0]) + h3[k][2] * fabsf(ax[2][0]);
            const float ry = h3[k][0] * fabsf(ax[0][1]) + h3[k][1] * fabsf(ax[1][1]) + h3[k][2] * fabsf(ax[2][1]);
            x0 = fminf(x0, c2[k][0] - rx), x1 = fmaxf(x1, c2[k][0] + rx), y0 = fminf(y0, c2[k][1] - ry), y1 = fmaxf(y1, c2[k][1] + ry);
        }
    }
    *fit = fminf(fw / fmaxf(x1 - x0, 0.1f), fh / fmaxf(y1 - y0, 0.1f));
    *gap = 1e30f;
    for (int k = 0; k < 3; k++)
        for (int m = k + 1; m < 3; m++) {
            float apart = -1e30f;
            for (int i = 0; i < 3; i++) {
                const float l = hypotf(ax[i][0], ax[i][1]);
                if (l < 0.05f)
                    continue;                         /* (an axis seen end on: no edge along it) */
                const float n[2] = {-ax[i][1] / l, ax[i][0] / l};
                float rk = 0, rm = 0;
                for (int j = 0; j < 3; j++) {
                    const float d = fabsf(ax[j][0] * n[0] + ax[j][1] * n[1]);
                    rk += h3[k][j] * d, rm += h3[m][j] * d;
                }
                apart = fmaxf(apart, fabsf((c2[k][0] - c2[m][0]) * n[0] + (c2[k][1] - c2[m][1]) * n[1]) - rk - rm);
            }
            *gap = fminf(*gap, apart);
        }
}
/* the view chosen: the camera's turn round from the nose (toward `side`) and its height, the best of a table of
 * raised three-quarter views by the spread's size in the frame, the parts' clear space and the nearness of the view
 * liked */
static void view_choose(const float lo[3][3], const float hi[3][3], int side, float fw, float fh, float *round, float *phi, float *gap_out)
{
    enum { NR = 25, NP = 13 };            /* 28..76 degrees round by 2, 16..40 up by 2 */
    const float az = s_stop[RM_WORKSHOP][0];
    float fit[NR][NP], gap[NR][NP], best_fit = 0, best = -1e30f;
    for (int r = 0; r < NR; r++)
        for (int p = 0; p < NP; p++) {
            /* the camera `round` degrees from the nose: the turntable at az - 90 - round (the nose at 90 round the stand) */
            view_measure(lo, hi, az - 90.0f - (float)side * (28.0f + 2.0f * (float)r), 16.0f + 2.0f * (float)p, fw, fh, &fit[r][p], &gap[r][p]);
            best_fit = fmaxf(best_fit, fit[r][p]);
        }
    const float want = s_view[3] > 0.05f ? s_view[3] : 0.05f;
    *round = s_view[0], *phi = s_view[1], *gap_out = 0;
    for (int r = 0; r < NR; r++)
        for (int p = 0; p < NP; p++) {
            const float rd = 28.0f + 2.0f * (float)r, ph = 16.0f + 2.0f * (float)p;
            const float g = gap[r][p] / want, gc = g < -1.5f ? -1.5f : g > 1.0f ? 1.0f : g;
            const float dr = (rd - s_view[0]) / 35.0f, dp = (ph - s_view[1]) / 14.0f;
            const float score = fit[r][p] / best_fit + 0.6f * gc - 0.5f * dr * dr - 0.35f * dp * dp;
            if (score > best)
                best = score, *round = rd, *phi = ph, *gap_out = gap[r][p];
        }
}
/* the frame: the camera's distance, height and the lens's shift such that the opened parts (the turntable at `turn`)
 * fill the frame x0 y0 x1 y1 (1080ths), by the picture's own projection (to_picture's); the camera `phi` up at the
 * Workshop's place round the stand, from its stop's distance */
static void view_fit(const float lo[3][3], const float hi[3][3], float turn, float phi, const float fr[4], view_cam *c)
{
    float pt[48][3], right[3], up[3], f[3];
    int n = 0;
    for (int k = 0; k < 3; k++)
        for (int fwd = 0; fwd < 2; fwd++) {
            float cc[3], h[3];
            view_box(k, fwd, lo[k], hi[k], cc, h);
            for (int q = 0; q < 8; q++, n++) {
                const float l[3] = {cc[0] + (q & 1 ? h[0] : -h[0]), cc[1] + (q & 2 ? h[1] : -h[1]), cc[2] + (q & 4 ? h[2] : -h[2])};
                garage_stand_point(l, turn, pt[n]);
            }
        }
    view_basis(phi, right, up, f);
    float sl[3], sk[3], ss;
    stop_camera(RM_WORKSHOP, s_stop[RM_WORKSHOP][0], sl, sk, &ss);
    const float d0 = sqrtf((sl[0] - sk[0]) * (sl[0] - sk[0]) + (sl[1] - sk[1]) * (sl[1] - sk[1]) + (sl[2] - sk[2]) * (sl[2] - sk[2]));
    const float aspect = s_aspect > 0.5f ? s_aspect : 16.0f / 9.0f, sx = 1.0f / MT.tan_half_hfov;
    float d = d0, z = sk[2], shift = ss;
    for (int it = 0; it < 12; it++) {
        const float eye[3] = {-f[0] * d, -f[1] * d, z - f[2] * d};
        float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
        for (int i = 0; i < n; i++) {
            const float e[3] = {pt[i][0] - eye[0], pt[i][1] - eye[1], pt[i][2] - eye[2]};
            const float D = fmaxf(e[0] * f[0] + e[1] * f[1] + e[2] * f[2], 0.5f);
            const float nx = (e[0] * right[0] + e[1] * right[1] + e[2] * right[2]) * sx / D - 2.0f * shift;
            const float ny = (e[0] * up[0] + e[1] * up[1] + e[2] * up[2]) * sx * aspect / D;
            const float x = (nx + 1.0f) * 540.0f * aspect, y = (1.0f - ny) * 540.0f;
            x0 = fminf(x0, x), x1 = fmaxf(x1, x), y0 = fminf(y0, y), y1 = fmaxf(y1, y);
        }
        if (it % 2 == 0) {                /* its size, then (the next turn) its place */
            const float k = fmaxf((x1 - x0) / (fr[2] - fr[0]), (y1 - y0) / (fr[3] - fr[1]));
            d *= k;
            d = d < 0.45f * d0 ? 0.45f * d0 : d > 2.2f * d0 ? 2.2f * d0 : d;
        } else {
            shift += ((x0 + x1) / 2 - (fr[0] + fr[2]) / 2) / (1080.0f * aspect);
            z += ((fr[1] + fr[3]) / 2 - (y0 + y1) / 2) * d / (sx * aspect * 540.0f * fmaxf(up[2], 0.3f));
        }
    }
    c->loc[0] = -f[0] * d, c->loc[1] = -f[1] * d, c->loc[2] = z - f[2] * d;
    c->look[0] = 0, c->look[1] = 0, c->look[2] = z, c->shift = shift;
}
/* ---- the EMBLEM station's camera (owner 2026-11-18, emblem-flow step 3: "the camera never comes to the emblem"):
 * the machine larger and seen more from above (emblems are projected from above), and in PLACE the camera looks along
 * the projector at the square, eased as the player turns and tilts it (GX's paste editor: the camera is the
 * projector's view). A function of the time (the pictures between take it at theirs): each new aim eases from the
 * camera as it is then (SC.from) to the aim (SC.to) over s_place[2] s, slow at the end only (aims coming each frame
 * while the stick is held follow smoothly). The turntable's angle is the one menu.c gave last (V.spin_seen). ---- */
static struct {
    int set;
    double t0;
    view_cam from, to;
} SC;
static void station_base(view_cam *c)
{
    stop_camera(RM_SHOWROOM, s_stop[RM_SHOWROOM][0], c->loc, c->look, &c->shift);
    for (int i = 0; i < 3; i++)
        c->loc[i] = c->look[i] + (c->loc[i] - c->look[i]) * s_station[0];
    c->loc[2] += s_station[1], c->look[2] += s_station[2], c->shift = s_station[3];
}
#define ST_EL_LO 2.0f                     /* the home's view: the lowest and highest it looks down (degrees) */
#define ST_EL_HI 85.0f
#define ST_ZOOM_LO 0.4f                   /* the view's zoom: its nearest and farthest (the station's distance x) */
#define ST_ZOOM_HI 1.8f
/* the station's own view's elevation (degrees down onto the machine, before the player's) */
static float station_el0(void)
{
    view_cam c;
    station_base(&c);
    const float vx = c.loc[0] - c.look[0], vy = c.loc[1] - c.look[1], vz = c.loc[2] - c.look[2];
    return atan2f(vz, hypotf(vx, vy)) * 180.0f / PI_F;
}
/* the station's view as the player has it: the elevation added round the look point (the home's orbit) and the zoom */
static void station_rest(view_cam *c)
{
    station_base(c);
    float v[3];
    for (int i = 0; i < 3; i++)
        v[i] = c->loc[i] - c->look[i];
    const float h = hypotf(v[0], v[1]), r = sqrtf(h * h + v[2] * v[2]);
    if (h < 1e-4f || r < 1e-4f)
        return;
    float el = atan2f(v[2], h) * 180.0f / PI_F + U.st_el;
    el = (el < ST_EL_LO ? ST_EL_LO : el > ST_EL_HI ? ST_EL_HI : el) * PI_F / 180.0f;
    const float d = r * U.st_zoom;
    c->loc[0] = c->look[0] + d * cosf(el) * v[0] / h, c->loc[1] = c->look[1] + d * cosf(el) * v[1] / h;
    c->loc[2] = c->look[2] + d * sinf(el);
}
/* ---- the station's view, for the station (menu_internal.h): the zoom (the wheel, + and -), the home's views and its
 * orbit (the turntable turns, the camera rises), eased as Direction D's Emphasis (320 ms, its EaseOut) ---- */
static struct {
    int on;
    double t0;
    float from, by;
} ST;
#define ST_EASE 0.32f
void gui_station_zoom(int in)
{
    const float z = U.st_zoom * (in > 0 ? 1.0f / 1.12f : in < 0 ? 1.12f : 1.0f);
    U.st_zoom = z < ST_ZOOM_LO ? ST_ZOOM_LO : z > ST_ZOOM_HI ? ST_ZOOM_HI : z;
}
float gui_station_zoomed(void) { return U.st_zoom; }
static void station_el_set(float total)
{
    const float el0 = station_el0();
    total = total < ST_EL_LO ? ST_EL_LO : total > ST_EL_HI ? ST_EL_HI : total;
    U.st_el = total - el0;
}
static float station_el_now(void) { return station_el0() + U.st_el; }
static void station_turn_to(float deg)
{
    ST.on = 1, ST.t0 = U.last, ST.from = V.spin_seen, ST.by = wrap180(deg - V.spin_seen);
}
/* the home's views: 0 the nose, 1 the tail, 2 the right side, 3 the left side (the turntable turned so it faces the
 * camera, the camera low), 4 from above, -1 the station's own height (the turntable where it is) */
void gui_station_view(int which)
{
    const float az = s_stop[RM_SHOWROOM][0];   /* (the nose faces the camera at the turntable's az - 90) */
    static const float add[4] = {-90.0f, 90.0f, 0.0f, 180.0f};
    if (which >= 0 && which < 4)
        station_turn_to(az + add[which]), station_el_set(5.0f);
    else if (which == 4)
        station_el_set(ST_EL_HI);
    else
        U.st_el = 0;                      /* (-1: the station's own height again; the turntable where it is) */
}
/* ... a step round (15 degrees a step, onto the 15-degree marks) and up or down */
void gui_station_step(int round_steps, int up_steps)
{
    if (round_steps) {
        const float to = (ST.on ? ST.from + ST.by : V.spin_seen) + 15.0f * (float)round_steps;
        station_turn_to(roundf(to / 15.0f) * 15.0f);
    }
    if (up_steps)
        station_el_set(roundf((station_el_now() + 15.0f * (float)up_steps) / 15.0f) * 15.0f);
}
/* a drag's orbit of the home's view: across the turntable (degrees), up and down the elevation; snapped: onto the
 * 15-degree marks (the turntable's raw angle kept, so the snap follows the hand) */
static void station_orbit(float d_round, float d_up, int begin, int snap)
{
    if (gemb_in_place()) {
        gemb_place_orbit(d_round, d_up, begin, snap);
        return;
    }
    ST.on = 0;
    if (begin)
        U.snap_raw = V.spin_seen;
    U.snap_raw += d_round;
    const float want = snap ? roundf(U.snap_raw / 15.0f) * 15.0f : U.snap_raw;
    U.drag_turn = wrap180(want - V.spin_seen);   /* (menu.c garage_spin takes it at the next frame) */
    static float el_raw;
    if (begin)
        el_raw = station_el_now();
    el_raw += d_up;
    el_raw = el_raw < ST_EL_LO ? ST_EL_LO : el_raw > ST_EL_HI ? ST_EL_HI : el_raw;
    station_el_set(snap ? roundf(el_raw / 15.0f) * 15.0f : el_raw);
}
float gui_place_most(void) { return s_place[1]; }
static float station_u(double now)
{
    if (opt_reduced())
        return 1.0f;
    const float t = (float)((now - SC.t0) / (s_place[2] > 0.01f ? s_place[2] : 0.01f));
    const float v = t < 0 ? 0.0f : t > 1 ? 1.0f : t;
    return 1.0f - (1.0f - v) * (1.0f - v) * (1.0f - v);
}
static void station_camera(double now, float loc[3], float look[3], float *shift)
{
    view_cam c;
    if (!SC.set)
        station_rest(&c);
    else {
        const float u = station_u(now);
        for (int i = 0; i < 3; i++)
            c.loc[i] = SC.from.loc[i] + (SC.to.loc[i] - SC.from.loc[i]) * u,
            c.look[i] = SC.from.look[i] + (SC.to.look[i] - SC.from.look[i]) * u;
        c.shift = SC.from.shift + (SC.to.shift - SC.from.shift) * u;
    }
    memcpy(loc, c.loc, 12), memcpy(look, c.look, 12), *shift = c.shift;
}
/* the camera's way now (as drawn: the ease's), into the machine's frame: garage_stand_point turned round (menu x = -x',
 * y = z', z = y; then the turntable's turn undone) */
int gui_station_way(float way[3])
{
    if (!SC.set)
        return 0;
    view_cam c;
    station_camera(U.last, c.loc, c.look, &c.shift);
    const float x = -(c.look[0] - c.loc[0]), z = c.look[1] - c.loc[1], y = c.look[2] - c.loc[2];
    const float a = V.spin_seen * PI_F / 180.0f, cs = cosf(a), sn = sinf(a);
    const float w[3] = {cs * x - sn * z, y, sn * x + cs * z}, l = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    if (l < 1e-6f)
        return 0;
    for (int i = 0; i < 3; i++)
        way[i] = w[i] / l;
    return 1;
}
/* the station's share of the Showroom's camera: its panel opening, closing, or none */
static float station_share(double now)
{
    const float t = ease((float)((now - U.ov_t0) / T_PANEL));
    return U.ov == OV_EMBLEM ? (U.ov_from == OV_EMBLEM ? 1.0f : t) : U.ov_from == OV_EMBLEM ? 1.0f - t : 0.0f;
}
/* each update: the aim now (PLACE's along the projector, else the station's rest), a new ease when it moved */
static void station_aim(double now)
{
    if (!(U.room == RM_SHOWROOM && U.ov == OV_EMBLEM)) {
        SC.set = 0;
        return;
    }
    if (SC.set && gemb_place_grabbed())
        return;                               /* (the square dragged: the camera holds, the square follows the pointer) */
    view_cam to;
    station_rest(&to);
    float at[3], way[3];
    const int aim = gemb_place_aim(at, way);
    if (aim) {
        float a[3], b[3], w[3], l2[3];
        for (int i = 0; i < 3; i++)
            l2[i] = at[i] + way[i];
        garage_stand_point(at, V.spin_seen, a);
        garage_stand_point(l2, V.spin_seen, b);
        for (int i = 0; i < 3; i++)
            w[i] = b[i] - a[i];               /* (the way in the menu's units: z up) */
        const float h = hypotf(w[0], w[1]), down = atan2f(-w[2], h) * 180.0f / PI_F;
        /* (the projector's way: 10 to s_place[1] degrees down; a face's or the player's own view: 0 to 89) */
        const int steep = gemb_place_steep();
        const float most = steep ? 89.0f : s_place[1], least = steep ? 0.0f : 10.0f;
        const float el = (down > most ? most : down < least ? least : down) * PI_F / 180.0f;
        float az = atan2f(w[1], w[0]);
        if (h < 1e-3f) {                      /* (straight down: from the Showroom's side) */
            az = atan2f(to.look[1] - to.loc[1], to.look[0] - to.loc[0]);
        }
        if (aim == 3 && SC.set && h < 0.26f * sqrtf(h * h + w[2] * w[2])) {
            /* a face looking nearly up (more than 75 degrees down onto it): the camera keeps its own way round, so a
             * flat top does not spin the picture round by its normal's slight lean */
            view_cam c;
            station_camera(now, c.loc, c.look, &c.shift);
            if (hypotf(c.look[0] - c.loc[0], c.look[1] - c.loc[1]) > 1e-3f)
                az = atan2f(c.look[1] - c.loc[1], c.look[0] - c.loc[0]);
        }
        const float d = sqrtf((to.loc[0] - to.look[0]) * (to.loc[0] - to.look[0]) + (to.loc[1] - to.look[1]) * (to.loc[1] - to.look[1]) +
                              (to.loc[2] - to.look[2]) * (to.loc[2] - to.look[2])) * (aim == 2 ? 1.0f : s_place[0]);
        memcpy(to.look, a, sizeof a);
        to.loc[0] = a[0] - cosf(el) * cosf(az) * d, to.loc[1] = a[1] - cosf(el) * sinf(az) * d, to.loc[2] = a[2] + sinf(el) * d;
    }
    if (!SC.set) {
        SC.from = SC.to = to, SC.t0 = now - 10, SC.set = 1;
        return;
    }
    float moved = fabsf(to.shift - SC.to.shift);
    for (int i = 0; i < 3; i++)
        moved += fabsf(to.loc[i] - SC.to.loc[i]) + fabsf(to.look[i] - SC.to.look[i]);
    if (moved < 1e-4f)
        return;
    view_cam c;
    station_camera(now, c.loc, c.look, &c.shift);
    SC.from = c, SC.to = to, SC.t0 = now;
}

/* the view's frame in the picture: between the builds list and the parts' grid, the callouts' room left */
static void view_frame(float fr[4])
{
    fr[0] = 270 + s_view_frame[0], fr[2] = U.parts.x - 60 - s_view_frame[1], fr[1] = s_view_frame[2], fr[3] = s_view_frame[3];
    if (fr[2] < fr[0] + 200)
        fr[2] = fr[0] + 200;
}
/* a new aim: from the view as it is now */
static void view_from(double now, double at)
{
    view_cam stop, c;
    stop_camera(RM_WORKSHOP, s_stop[RM_WORKSHOP][0], stop.loc, stop.look, &stop.shift);
    if (V.on || V.hold)
        view_now(now, &stop, &c);
    else
        c = stop;
    V.from = c, V.t0 = at;
}
static void view_leave(double now)
{
    if (!V.on)
        return;
    view_from(now, now);
    V.on = 0, V.sig = 0;
    /* the turntable back to the angle it had, its own turning from there (gui_stand_turn lets it go) */
    V.spin_from = V.spin_seen, V.spin_by = wrap180(V.spin_back - V.spin_seen), V.user = V.user_fit = 0, V.turned = 0;
}
static void view_reset(void) { memset(&V, 0, sizeof V); }
static void view_update(double now)
{
    if (U.open_to < 0.5f) {
        view_leave(now);
        return;
    }
    int id[3];
    float lo[3][3], hi[3][3], fr[4];
    if (!garage_part_boxes(id, lo, hi))
        return;                           /* (a part not measured yet: the view as it is until it is) */
    view_frame(fr);
    uint32_t sig = 2166136261u;
    const float key[] = {(float)id[0], (float)id[1], (float)id[2], fr[0], fr[1], fr[2], fr[3], s_open[0], s_open[1], s_open[2], s_open[3],
                         s_view[0], s_view[1], s_view[3], s_aspect, MT.tan_half_hfov, s_stop[RM_WORKSHOP][0], s_stop[RM_WORKSHOP][2]};
    for (size_t i = 0; i < sizeof key; i++)
        sig = (sig ^ ((const uint8_t *)key)[i]) * 16777619u;
    sig |= 1u;
    const float az = s_stop[RM_WORKSHOP][0];
    if (V.on && sig == V.sig) {
        if (V.user != V.user_fit) {       /* the player's turn: the frame follows it, at once */
            view_fit(lo, hi, V.spin_from + V.spin_by + V.user, V.phi, fr, &V.to);
            V.user_fit = V.user;
        }
        return;
    }
    const int fresh = !V.on;
    const double at = fresh && U.open_t0 > now ? U.open_t0 : now;
    view_from(now, at);
    if (fresh && !V.hold)
        V.spin_back = V.spin_seen;        /* (still on its way back: the angle it had before stays the one) */
    const float spin = fresh ? V.spin_seen : V.spin_seen - V.user;   /* (the view's own turn, the player's apart) */
    if (fresh)
        V.side = wrap180(az - 90.0f - spin) >= 0 ? 1 : -1, V.user = V.user_fit = 0, V.turned = 0;
    float round, gap;
    view_choose(lo, hi, V.side, fr[2] - fr[0], fr[3] - fr[1], &round, &V.phi, &gap);
    V.spin_from = spin;
    V.spin_by = V.turned ? 0.0f : wrap180(az - 90.0f - (float)V.side * round - spin);
    view_fit(lo, hi, V.spin_from + V.spin_by + V.user, V.phi, fr, &V.to);
    V.user_fit = V.user;
    V.on = V.hold = 1, V.sig = sig;
    if (getenv("GARAGE_VIEW_LOG"))
        fprintf(stderr, "garage: the opened machine's view: parts %d %d %d: %.0f degrees round from the nose (side %d), %.0f up, "
                "the parts %.2f apart; the turntable from %.1f by %.1f; the camera %.2f %.2f %.2f, look height %.2f, shift %.3f\n",
                id[0], id[1], id[2], round, V.side, V.phi, gap, V.spin_from, V.spin_by, V.to.loc[0], V.to.loc[1], V.to.loc[2],
                V.to.look[2], V.to.shift);
}
/* the turntable while the view has it (menu.c garage_spin: asked each frame with its angle now): 1 and the angle it is
 * to stand at, or 0: its own turning. Back at the angle it had when the machine opened, it is let go */
int gui_stand_turn(double now, float spin, float *to)
{
    V.spin_seen = spin;
    if (ST.on) {                          /* (the EMBLEM station's view turning the turntable: gui_station_view) */
        if (!gui_turn_holds()) {
            ST.on = 0;
            return 0;
        }
        const float u = ease((float)((now - ST.t0) / ST_EASE));
        *to = ST.from + ST.by * u;
        if (u >= 1.0f)
            ST.on = 0;
        return 1;
    }
    if (!V.hold)
        return 0;
    const float u = view_u(now);
    if (!V.on && u >= 1.0f) {
        V.hold = 0;
        *to = V.spin_from + V.spin_by;
        return 1;
    }
    *to = V.spin_from + V.spin_by * u + V.user;
    return 1;
}

/* ---- previews: the stand shows another build while the edited one stays ---- */
static void preview(const garage_build *b)
{
    if (!U.previewed || memcmp(&U.pview, b, sizeof *b))
        garage_preview(b), U.pview = *b, U.previewed = 1;
}
static void preview_off(void)
{
    if (U.previewed || U.zheld)
        garage_preview_end();
    U.previewed = U.zheld = 0;
    shop_preview_off();
}

/* ---- builds: a new custom, what it starts from, keeping one ---- */
/* a new custom's parts made ones the player owns, with the game's progression followed: a part not owned becomes the
 * first owned one of its kind (a new save owns one of each) */
static void first_custom(const garage_build *from, garage_build *c)
{
    garage_first_custom(from, c);
    for (int k = 0; k < 3; k++)
        if (progress_part_locked(c->part[k]))
            for (int p = 25 * k; p < 25 * k + 25; p++)
                if (!progress_part_locked(p)) {
                    c->part[k] = p, c->colour[k] = 0, c->paint[k] = 0;
                    break;
                }
}
/* what "+ NEW" starts from: the edited machine's (its pilot's) own custom parts */
static void new_start(garage_build *c)
{
    garage_build e, sb;
    build_now(&e);
    sb = e;
    sb.custom = 0, sb.machine = e.custom ? e.pilot : e.machine, sb.stock_colour = 0;
    first_custom(&sb, c);
    c->setting = e.setting, c->trail = e.trail;
}
/* a custom worth keeping in the saved list, not there yet (a painted stock machine stays on STOCK: its look is kept in
 * the player's settings with the machine) */
static void keep_build(void)
{
    garage_build b;
    build_now(&b);
    if (!b.custom)
        return;
    for (int i = 0; i < mpick_customs(); i++)
        if (garage_same(mpick_custom(i, NULL, NULL), &b))
            return;
    if (garage_save(NULL) == 0) {
        char name[64];
        fprintf(stderr, "garage: %s kept in the saved builds\n", garage_name(&b, name, sizeof name));
        mpick_lists();
    }
}

/* ---- the Workshop holds customs only (owner 2026-11-16) ----
 * A stock machine never stands in the Workshop: going in with one chosen puts the last custom used on the stand (this
 * session's, while the saved list still has it; else the list's first the player may use), or a new one ("+ NEW") when
 * there is none. The stock machine stays the racer's unless something is done in the Workshop (a part fitted, a build
 * used or made new, a save): back in the Showroom, or leaving the Garage, with nothing done it is chosen again. */
static void last_custom_seen(void)
{
    garage_build b;
    build_now(&b);
    if (b.custom)
        U.last_custom = b, U.last_custom_ok = 1;
}
static void workshop_custom(garage_build *c)
{
    garage_build e;
    build_now(&e);
    const garage_build *pick = NULL;
    for (int i = 0; i < mpick_customs() && U.last_custom_ok && !pick; i++) {
        const garage_build *s = mpick_custom(i, NULL, NULL);
        if (s && garage_same(s, &U.last_custom) && !progress_build_locked(s))
            pick = s;
    }
    for (int i = 0; i < mpick_customs() && !pick; i++) {
        const garage_build *s = mpick_custom(i, NULL, NULL);
        if (s && !progress_build_locked(s))
            pick = s;
    }
    if (pick)
        *c = *pick, c->trail = e.trail;   /* (the racer's TRAIL, as Use in the builds list) */
    else
        new_start(c);
}
static void workshop_done(void) { U.ws_stock_on = 0; }   /* something done: the custom stays the racer's */
static void workshop_back(void)
{
    if (!U.ws_stock_on)
        return;
    U.ws_stock_on = 0;
    garage_build b;
    build_now(&b);
    U.ws_stock.trail = b.trail;
    preview_off();
    garage_set(&U.ws_stock);
    fprintf(stderr, "garage: the Workshop left with nothing done: the stock machine chosen before again\n");
}

/* ---- rooms and panels ---- */
static void swing(double now, int to)
{
    if (to == U.room)
        return;
    preview_off();
    if (U.room == RM_WORKSHOP)
        workshop_back();
    U.from = U.room, U.room = to, U.dir = to == RM_WORKSHOP ? 1 : -1, U.t0 = now;
    U.ov = U.ov_from = OV_NONE, U.list = 0, U.moving = 0;
    garage_build b;
    build_now(&b);
    if (to == RM_WORKSHOP && !b.custom) {  /* (a stock machine chosen: a custom on the stand instead) */
        garage_build c;
        workshop_custom(&c);
        U.ws_stock = b, U.ws_stock_on = 1;
        garage_set(&c);
        build_now(&b);
    }
    if (to == RM_WORKSHOP)
        ppick_open(&U.parts, &b, s_W_right() - 5 * 128.0f, 380, IT_PARTS, now);
    else {
        mpick_open(&U.grid, &U.grid.cfg, &b, now);
        mpick_chosen(&U.grid, &b);
    }
    open_aim(now, T_SWING_AT + T_SWING * 0.5);
}
static void paint_load(void);
static void panel(double now, int ov)
{
    preview_off();
    U.ov_from = U.ov, U.ov = ov, U.ov_t0 = now;
    if (ov == OV_PAINT)
        U.ptab = 0, U.col.row = CPICK_SWATCH, paint_load();
    if (ov == OV_EMBLEM)
        U.st_zoom = 1.0f, U.st_el = 0, U.orbit = 0, ST.on = 0, gemb_open(now, IT_EMBLEM);
    if (ov == OV_SHOP)
        shop_enter(now);
}

/* ---- PAINT: the colour picker (menu_cpick.h) on a part's colour, the stock machine's, or the TRAIL ---- */
#define TRAIL_GAME 0x99B5CC00u            /* the TRAIL swatch for the game's own (a blue as pale as the game's flames) */
static int ptab_trail(void) { return U.ptab == (is_custom() ? PT_PARTS : 1); }
static void paint_load(void)
{
    garage_build b;
    build_now(&b);
    uint32_t sw[4] = {0};
    if (ptab_trail()) {                    /* TRAIL: the game's own, or the player's one colour: its hue alone */
        sw[0] = TRAIL_GAME;
        cpick_load(&U.col, 1, sw, b.trail ? CPICK_OWN : 0, b.trail, IT_COLOUR);
        cpick_hue_only(&U.col, GARAGE_TRAIL_RICHNESS, GARAGE_TRAIL_BRIGHTNESS);
        return;
    }
    if (b.custom) {
        for (int n = 0; n < 4; n++) {
            garage_build t = b;
            garage_part_stock(&t, U.ptab, n);
            sw[n] = garage_part_shown(&t, U.ptab);
        }
        const int c = b.colour[U.ptab];
        cpick_load(&U.col, 4, sw, c < 0 ? CPICK_OWN : c, c < 0 ? garage_part_shown(&b, U.ptab) : 0, IT_COLOUR);
    } else {
        for (int n = 0; n < 4; n++)
            sw[n] = garage_machine_colour(b.machine, n);
        cpick_load(&U.col, 4, sw, b.stock_colour < 0 ? CPICK_OWN : b.stock_colour, b.stock_paint, IT_COLOUR);
    }
}
/* the build with the picker's colour on the tab */
static void paint_apply(garage_build *b)
{
    int n;
    uint32_t rgb;
    cpick_value(&U.col, &n, &rgb);
    if (ptab_trail())
        b->trail = n < 0 ? garage_trail(rgb) : 0;
    else if (b->custom) {
        if (n < 0)
            garage_part_paint(b, U.ptab, rgb);
        else
            garage_part_stock(b, U.ptab, n);
    } else if (n < 0)
        garage_machine_paint(b, rgb);
    else
        garage_machine_stock(b, n);
}
/* what the stand shows follows the picker: a preview while the colour is not the kept one */
static void paint_sync(void)
{
    garage_build b, c;
    build_now(&b);
    c = b;
    paint_apply(&c);
    if (garage_same(&b, &c) && b.trail == c.trail) {
        if (U.previewed)
            garage_preview_end(), U.previewed = 0;
    } else
        preview(&c);
}
/* PAINT > TRAIL open: the stand's machine fires its trail in the colour shown (the one being picked, live; the stand only,
 * the race's own trail changes when the build is kept) */
static void trail_show(void)
{
    garage_build b;
    shown_build(&b);
    garage_stand_trail(U.room == RM_SHOWROOM && U.ov == OV_PAINT && ptab_trail(), b.trail);
}
static void paint_keep(void)
{
    garage_build b;
    build_now(&b);
    paint_apply(&b);
    U.previewed = 0;
    garage_set(&b);
}
static int paint_input(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    const int tabs = is_custom() ? 4 : 2;
    if (!cpick_typing(&U.col) && (pr & (MENU_BTN_L | MENU_BTN_R))) {   /* L and R: the part's tab */
        const int t = U.ptab + ((pr & MENU_BTN_R) ? 1 : -1);
        if (t >= 0 && t < tabs) {
            preview_off();
            U.ptab = t;
            paint_load();
        }
        return GUI_STAY;
    }
    const int r = cpick_input(&U.col, now, held, pr, repeat);
    if (r == CPICK_KEEP)
        paint_keep();
    else if (r == CPICK_DROP)
        preview_off(), paint_load();
    else if (r == CPICK_BACK)
        return GUI_LEAVE;
    paint_sync();
    return GUI_STAY;
}

/* ---- SETTING: the machine select's panel, the one rail from ACCELERATION to MAX SPEED ---- */
/* SETTING's slider: the setting rows' behaviour (menu_setrow.h: Left / Right a step, held it goes on; the bar
 * dragged), its look the game's own panel (draw_setting). Every whole value from 0 to 100 can be set (owner 12-05:
 * no steps of 5): a press is 1; a hold goes by 1 for its first SETTING_HOLD_SLOW repeats, then by SETTING_HOLD_FAST
 * (the whole rail in about 3 s), and a press after it lands on the exact value */
#define SETTING_HOLD_SLOW 10
#define SETTING_HOLD_FAST 3
static msr_look setting_look(const garage_build *b)
{
    msr_look lk;
    memset(&lk, 0, sizeof lk);
    lk.kind = MSR_SLIDER, lk.amount = (float)b->setting / 100.0f, lk.first = b->setting <= 0, lk.last = b->setting >= 100;
    return lk;
}
static int setting_input(uint32_t pr, uint32_t repeat)
{
    garage_build b;
    build_now(&b);
    int v = b.setting;
    const msr_look lk = setting_look(&b);
    msr_act act;
    static int held;                       /* the repeats of this hold so far */
    if (pr & (MENU_BTN_LEFT | MENU_BTN_RIGHT))
        held = 0;
    if (msr_keys(&lk, NULL, pr, repeat, &act) && act.what == MSR_DO_STEP) {
        const int fresh = (pr & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) != 0;
        v += act.step * (!fresh && ++held > SETTING_HOLD_SLOW ? SETTING_HOLD_FAST : 1);
    }
    if (pr & MENU_BTN_Y)
        v = GARAGE_SETTING_DEFAULT;
    v = v < 0 ? 0 : v > 100 ? 100 : v;
    if (v != b.setting)
        b.setting = v, garage_set(&b);
    return (pr & (MENU_BTN_BACK | MENU_BTN_OK)) ? GUI_LEAVE : GUI_STAY;
}

/* ---- the Showroom ---- */
static int tile_count(void) { return progress_follow() ? 4 : 3; }
static void use_machine(const garage_build *pick)
{
    garage_build c;
    U.previewed = 0;
    mpick_use(pick, &c);                   /* (the racer's rule: setting, look, TRAIL kept) */
    mpick_chosen(&U.grid, &c);
}
static void new_custom(double now)
{
    garage_build c;
    new_start(&c);
    U.previewed = 0;
    garage_set(&c);
    workshop_done();
    if (U.room != RM_WORKSHOP)
        swing(now, RM_WORKSHOP);
    else
        ppick_open(&U.parts, &c, U.parts.x, U.parts.y, IT_PARTS, now);
}
static uint32_t s_hint_btn[8];            /* the control line's buttons, by place (drawn) */
static void custom_delete(int ci, double now);
#define DEL_HOLD_S 0.8f                  /* Y held this long deletes (REPLAYS' HOLD_S) */
/* the focused cell's place in the saved customs (CUSTOM's cells less "+ NEW"); -1 not a saved custom */
static int focus_custom(void)
{
    int is_new = 0;
    const garage_build *f = mpick_focus(&U.grid, &is_new);
    if (U.tiles || U.grid.shelf != MPICK_CUSTOM || !f || is_new)
        return -1;
    for (int i = 0; i < mpick_customs(); i++)
        if (mpick_custom(i, NULL, NULL) == f)
            return i;
    return -1;
}
/* Y held on a saved custom deletes it, as REPLAYS deletes a replay: the hint's plate fills; let go before it is full,
 * it drains. Or the pointer held down on that hint. A move of the focus asks a new press */
static void showroom_delete(double now, uint32_t pr, uint32_t held)
{
    const int ci = focus_custom();
    if (!(held & MENU_BTN_Y) || ci != U.del_of)
        U.del_held = 0;
    else if ((pr & MENU_BTN_Y) && ci >= 0)
        U.del_held = 1;
    U.del_of = ci;
    const int ptr = U.pvalid && U.pheld && s_hint_btn[1] == MENU_BTN_Y && menu_gx_hit(U.px, U.py, NULL, NULL) == IT_HINT + 1;
    const double dt = now - U.last;
    if (mui_hold_update(&U.del, (U.del_held || ptr) && ci >= 0, dt > 0 && dt < 0.25 ? dt : 1.0 / 60.0, DEL_HOLD_S, 0.25f)) {
        custom_delete(ci, now);
        U.del_held = 0, U.del_of = focus_custom();
    }
}
static int showroom_input(double now, uint32_t pr, uint32_t held)
{
    showroom_delete(now, pr, held);
    if (U.tiles) {                         /* the tiles: up and down, Left back to the grid, A opens */
        if (pr & MENU_BTN_UP)
            U.tile = U.tile > 0 ? U.tile - 1 : 0;
        if (pr & MENU_BTN_DOWN)
            U.tile = U.tile < tile_count() - 1 ? U.tile + 1 : tile_count() - 1;
        if (pr & MENU_BTN_LEFT)
            U.tiles = 0, U.grid.focused = 1;
        if (pr & MENU_BTN_OK)
            panel(now, U.tile + OV_PAINT);
        return (pr & MENU_BTN_BACK) ? GUI_LEAVE : GUI_STAY;
    }
    const int r = mpick_input(&U.grid, now, pr);
    if (r == MPICK_OUT) {
        U.tiles = 1, U.grid.focused = 0;
        return GUI_STAY;
    }
    if (r == MPICK_NEW) {
        new_custom(now);
        return GUI_STAY;
    }
    if (r == MPICK_PICKED) {
        use_machine(mpick_focus(&U.grid, NULL));
        if (pr & MENU_BTN_START)
            return GUI_LEAVE;
    }
    /* (the stand keeps the chosen machine while the focus moves: it changes when one is picked. Owner 2026-11-16: "The
     * machine in the viewport shouldn't change until it is selected") */
    return (pr & MENU_BTN_BACK) ? GUI_LEAVE : GUI_STAY;
}

/* ---- the Workshop ---- */
static int list_count(void) { return mpick_customs() + 1; }
static void list_to(int i)
{
    const int n = list_count();
    i = i < 0 ? 0 : i >= n ? n - 1 : i;
    U.lcell = i;
    if (i < U.ltop)
        U.ltop = i;
    if (i >= U.ltop + LIST_ROWS)
        U.ltop = i - LIST_ROWS + 1;
}
/* the saved list written in a new order (a build moved), or without one (deleted): the customs' places among all the
 * saved builds (a painted stock machine of an older file keeps its place) */
static void list_rewrite(int from, int to, int drop)
{
    const int all = garage_saved_count(), nc = mpick_customs();
    int *order = malloc(sizeof(int) * (size_t)(all > 0 ? all : 1)), *cust = malloc(sizeof(int) * (size_t)(nc > 0 ? nc : 1));
    if (!order || !cust) {
        free(order), free(cust);
        return;
    }
    for (int i = 0; i < nc; i++)
        mpick_custom(i, NULL, &cust[i]);
    int moved = cust[from];
    if (!drop) {                           /* the customs' order with `from` put at `to` */
        if (to > from)
            memmove(&cust[from], &cust[from + 1], sizeof(int) * (size_t)(to - from));
        else if (to < from)
            memmove(&cust[to + 1], &cust[to], sizeof(int) * (size_t)(from - to));
        cust[to] = moved;
    }
    int kept = 0;                          /* (deleting: the customs less the one dropped) */
    for (int i = 0; i < nc; i++)
        if (!drop || cust[i] != moved)
            cust[kept++] = cust[i];
    int n = 0, ci = 0;
    for (int i = 0; i < all; i++) {
        const garage_saved *s = garage_saved_at(i);
        if (!s || !s->build.custom)
            order[n++] = i;
        else if (ci < kept)
            order[n++] = cust[ci++];
    }
    if (garage_saved_rewrite(order, n) == 0)
        fprintf(stderr, "garage: the saved builds %s (%d now)\n", drop ? "less one deleted" : "in a new order", n);
    free(order), free(cust);
    mpick_lists();
}
/* the custom ci of the saved list deleted (the Showroom's Y held, the Workshop's Y Delete), and everything it owns: its
 * record (its paint is in it) and its four emblems when no saved custom left has its three parts (the emblem store's
 * key is the parts: menu_emblem_store.h). The build in use deleted: the choice falls back as the racer's does with no
 * custom (app_core.cpp app_settings_racer_get: the stock machine of its pilot, its setting and TRAIL kept as a pick
 * keeps them); in the Workshop, where no stock machine stands, that one is chosen again on the way out (ws_stock) and the
 * stand takes the custom the Workshop opens on, as going in with a stock machine does */
static void custom_delete(int ci, double now)
{
    const char *label = NULL;
    const garage_build *g = mpick_custom(ci, &label, NULL);
    if (!g)
        return;
    const garage_build gone = *g;
    char name[80];
    snprintf(name, sizeof name, "%s", label ? label : "");
    preview_off();
    list_rewrite(ci, 0, 1);
    garage_build e;
    build_now(&e);
    int still = 0, parts = 0;
    for (int i = 0; i < mpick_customs(); i++) {
        const garage_build *s = mpick_custom(i, NULL, NULL);
        still |= garage_same(s, &e);
        parts |= s->part[0] == gone.part[0] && s->part[1] == gone.part[1] && s->part[2] == gone.part[2];
    }
    garage_build was = e;
    was.setting = gone.setting;               /* (the same machine raced with another setting is the one deleted too) */
    const int in_use = e.custom && !still && garage_same(&was, &gone);
    if (in_use && U.room == RM_WORKSHOP) {
        if (!U.ws_stock_on && mpick_stock(gone.pilot)) {
            U.ws_stock = *mpick_stock(gone.pilot), U.ws_stock.setting = e.setting, U.ws_stock.trail = e.trail;
            U.ws_stock_on = 1;
        }
        garage_build c;
        workshop_custom(&c);
        garage_set(&c);
        ppick_open(&U.parts, &c, U.parts.x, U.parts.y, IT_PARTS, now);
    } else if (in_use && mpick_stock(gone.pilot))
        use_machine(mpick_stock(gone.pilot));
    build_now(&e);
    const int kept = parts || (e.custom && e.part[0] == gone.part[0] && e.part[1] == gone.part[1] && e.part[2] == gone.part[2]);
    if (!kept) {
        char key[ESTORE_KEY];
        emblem_set none;
        memset(&none, 0, sizeof none);
        estore_key(&gone, key);
        estore_put(key, &none);               /* (an empty set forgets the key) */
    }
    mpick_relist(&U.grid, now);
    mpick_chosen(&U.grid, &e);
    if (U.lcell >= list_count())
        list_to(list_count() - 1);
    fprintf(stderr, "garage: %s deleted (%d customs left)%s%s\n", name, mpick_customs(),
            kept ? "" : ", its emblems with it", in_use ? "; it was in use: the choice falls back" : "");
}
static int list_input(double now, uint32_t pr)
{
    const int i = U.lcell;
    if (U.moving) {                        /* a build picked up: Move, A Drop, Y Delete, B Cancel */
        if (pr & MENU_BTN_UP)
            U.move_to = U.move_to > 1 ? U.move_to - 1 : 1;
        if (pr & MENU_BTN_DOWN)
            U.move_to = U.move_to < list_count() - 1 ? U.move_to + 1 : list_count() - 1;
        list_to(U.move_to);
        if (pr & MENU_BTN_OK) {
            if (U.move_to != U.moving)
                list_rewrite(U.moving - 1, U.move_to - 1, 0);
            U.moving = 0, list_to(U.move_to);
        } else if (pr & MENU_BTN_Y) {
            const int at = U.moving;
            custom_delete(at - 1, now);
            U.moving = 0, list_to(at > 1 ? at - 1 : 0);
        } else if (pr & MENU_BTN_BACK)
            list_to(U.moving), U.moving = 0;
        return GUI_STAY;
    }
    if (pr & MENU_BTN_UP)
        list_to(i - 1);
    if (pr & MENU_BTN_DOWN)
        list_to(i + 1);
    if (U.lcell != i)
        U.list_t = now;
    if (pr & (MENU_BTN_RIGHT | MENU_BTN_BACK | MENU_BTN_CRIGHT)) {
        U.list = 0;
        return GUI_STAY;
    }
    if ((pr & MENU_BTN_Y) && U.lcell > 0)
        U.moving = U.move_to = U.lcell;
    if (pr & MENU_BTN_OK) {
        if (U.lcell == 0)
            new_custom(now);
        else {
            const garage_build *b = mpick_custom(U.lcell - 1, NULL, NULL);
            if (b && !progress_build_locked(b)) {
                garage_build e, c = *b;
                build_now(&e);
                c.trail = e.trail;
                U.previewed = 0;
                garage_set(&c);
                workshop_done();
                ppick_open(&U.parts, &c, U.parts.x, U.parts.y, IT_PARTS, now);
            }
        }
        U.list = 0;
        return GUI_STAY;
    }
    /* resting on a build: the stand shows it */
    const garage_build *b = U.lcell > 0 ? mpick_custom(U.lcell - 1, NULL, NULL) : NULL;
    garage_build nb, e;
    if (U.lcell == 0)
        new_start(&nb), b = &nb;
    build_now(&e);
    if (b && now - U.list_t > 0.15) {
        if (!garage_same(b, &e))
            preview(b);
        else if (U.previewed)
            garage_preview_end(), U.previewed = 0;
    }
    return GUI_STAY;
}
static int workshop_input(double now, uint32_t pr, uint32_t held)
{
    garage_build b;
    build_now(&b);
    if (pr & MENU_BTN_X) {                 /* X: saved (a custom not in the list yet) */
        workshop_done();
        keep_build();
        return GUI_STAY;
    }
    if (U.list || (pr & MENU_BTN_CLEFT)) {
        if (!U.list) {
            U.list = 1, U.list_t = now, U.moving = 0;
            preview_off();
            int at = 0;
            for (int i = 0; i < mpick_customs(); i++)
                if (garage_same(mpick_custom(i, NULL, NULL), &b))
                    at = i + 1;
            list_to(at);
            return GUI_STAY;
        }
        const int r = list_input(now, pr);
        if (!U.list && U.previewed)
            preview_off();
        return r;
    }
    if (pr & MENU_BTN_BACK)
        return GUI_LEAVE;
    const int r = ppick_input(&U.parts, &b, now, pr);
    if (r == PPICK_PICKED) {
        garage_build c;
        ppick_with_focus(&U.parts, &b, &c);
        U.previewed = 0;
        garage_set(&c);
        workshop_done();
        U.zheld = 0;
        build_now(&b);
    }
    if (r == PPICK_KIND && U.previewed && !U.zheld)
        garage_preview_end(), U.previewed = 0;
    /* the focused part on the opened machine (a moment at rest), its callout naming it; the fitted one: the build */
    garage_build c;
    ppick_with_focus(&U.parts, &b, &c);
    int kind;
    if (ppick_focus(&U.parts, &kind) >= 0 && kind < 3 && progress_part_locked(ppick_focus(&U.parts, &kind)))
        c = b;                             /* (a locked part is never shown on the machine) */
    (void)held;
    if (garage_same(&c, &b)) {
        if (U.previewed)
            garage_preview_end(), U.previewed = 0;
    } else if (ppick_rested(&U.parts, now) > 0.15)
        preview(&c);
    return GUI_STAY;
}

void gui_enter(double now)
{
    mpick_lists();
    U.room = U.from = RM_SHOWROOM, U.dir = 1, U.t0 = -1e9, U.last = now;
    view_reset();
    U.ov = U.ov_from = OV_NONE, U.ov_t0 = -1e9, U.tiles = 0, U.tile = 0;
    U.previewed = U.zheld = 0, U.drag = 0, U.list = 0, U.moving = 0, U.turn = 0;
    U.open_from = U.open_to = 0, U.open_t0 = -1e9;
    U.ws_stock_on = 0;
    memset(U.fwd, 0, sizeof U.fwd);
    garage_open(NULL);
    garage_build b;
    build_now(&b);
    layout(1);
    mpick_open(&U.grid, &U.grid.cfg, &b, now);   /* (opens on STOCK, on the edited machine) */
    mpick_shelf(&U.grid, MPICK_STOCK, now);
    U.grid.shelf_t0 = -1e9;
    mpick_chosen(&U.grid, &b);
    U.hst_ok = 0;
    last_custom_seen();
    shop_enter(now);
}

void gui_leave_now(void)
{
    if (U.ov == OV_PAINT && U.previewed) {
        paint_keep();                      /* (the colour shown on the machine is the one raced: as A) */
        fprintf(stderr, "garage: closed by itself: the colour being set is kept\n");
    }
    preview_off();
    workshop_back();
    keep_build();
    garage_open(NULL), U.open_from = U.open_to = 0;
    garage_stand_trail(0, 0);
}

static int s_click_item = -1;
static uint32_t s_click_btn;
static uint32_t click_buttons(double now, int it, uint32_t btn);

int gui_update(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    int r = GUI_STAY;
    if (s_click_item >= 0) {
        pr |= click_buttons(now, s_click_item, s_click_btn);
        s_click_item = -1;
    }
    pr |= U.inject, U.inject = 0;         /* (a right click on the station's 3D view: Back, at its release) */
    const int swinging = now - U.t0 < T_IN_AT;
    const int typing = U.ov == OV_PAINT && cpick_typing(&U.col);
    /* the C-stick turns the machine on its stand (the Showroom; the Workshop's C-stick is the builds list's) */
    const uint32_t station = U.ov == OV_EMBLEM ? gemb_own_buttons() : 0;   /* (the EMBLEM station's own) */
    station_aim(now);
    U.turn = U.room == RM_SHOWROOM && !typing && !(station & MENU_BTN_CRIGHT) ? ((held & MENU_BTN_CRIGHT) ? TURN_DPS : (held & MENU_BTN_CLEFT) ? -TURN_DPS : 0) : 0;
    if (!swinging) {
        if ((pr & MENU_BTN_Z) && !typing && U.ov == OV_NONE && !U.moving)
            swing(now, U.room == RM_SHOWROOM ? RM_WORKSHOP : RM_SHOWROOM);
        else if ((pr & MENU_BTN_START) && !typing && !(station & MENU_BTN_START)) {
            if (U.ov == OV_PAINT && U.previewed)
                paint_keep();
            workshop_back();
            keep_build();
            preview_off();
            r = GUI_LEAVE;
        } else if (U.room == RM_SHOWROOM && U.ov == OV_NONE && !U.moving &&
                   eimp_picture_waiting()) {
            panel(now, OV_EMBLEM);                 /* a picture came in: the EMBLEM station opens on it */
        } else if (U.room == RM_WORKSHOP) {
            if (workshop_input(now, pr, held) == GUI_LEAVE)
                swing(now, RM_SHOWROOM);
        } else if (U.ov != OV_NONE) {
            int close = 0;
            switch (U.ov) {
            case OV_PAINT: close = paint_input(now, pr, held, repeat) == GUI_LEAVE; break;
            case OV_SETTING: close = setting_input(pr, repeat) == GUI_LEAVE; break;
            case OV_EMBLEM: close = gemb_update(now, pr, held, repeat) == GEMB_CLOSE; break;
            case OV_SHOP: close = shop_input(now, pr) == GUI_LEAVE; break;
            }
            if (close)
                panel(now, OV_NONE);
        } else {
            r = showroom_input(now, pr, held);
            if (r == GUI_LEAVE) {
                preview_off();
                keep_build();
            }
        }
    }
    open_aim(now, 0);
    open_apply(now);
    view_update(now);
    last_custom_seen();
    trail_show();
    if (r == GUI_LEAVE)
        garage_open(NULL), U.open_from = U.open_to = 0, U.turn = 0, garage_stand_trail(0, 0);
    U.last = now;
    return r;
}

/* ---- the pointer ---- */
static uint32_t click_buttons(double now, int it, uint32_t btn)
{
    const int wheel = btn != MENU_BTN_OK;
    garage_build b;
    build_now(&b);
    if (it >= IT_HINT && it < IT_HINT + 8)
        return wheel ? 0 : s_hint_btn[it - IT_HINT];
    if (it >= IT_ROOM && it < IT_ROOM + ROOMS && !wheel) {
        if (U.ov == OV_NONE)
            swing(now, it - IT_ROOM);
        return 0;
    }
    if (it >= IT_TILE && it < IT_TILE + 4 && !wheel) {
        U.tiles = 1, U.tile = it - IT_TILE, U.grid.focused = 0;
        if (U.ov == OV_NONE)
            panel(now, U.tile + OV_PAINT);
        return 0;
    }
    if (it >= IT_TAB && it < IT_TAB + 4 && !wheel && !cpick_typing(&U.col)) {
        preview_off();
        U.ptab = it - IT_TAB;
        paint_load();
        return 0;
    }
    if (it >= IT_LIST && it < IT_LIST + LIST_ROWS) {
        if (wheel)
            return btn == MENU_BTN_RIGHT ? MENU_BTN_UP : MENU_BTN_DOWN;
        const int i = U.ltop + it - IT_LIST;
        if (U.list && i == U.lcell)
            return MENU_BTN_OK;
        U.list = 1, U.list_t = now;
        list_to(i);
        return 0;
    }
    if (it >= IT_GRID && it < IT_GRID + MPICK_HITS) {
        U.tiles = 0;
        return mpick_click(&U.grid, it, btn, now);
    }
    if (it >= IT_PARTS && it < IT_PARTS + PPICK_HITS) {
        U.list = 0;
        return ppick_click(&U.parts, it, btn, &b, now);
    }
    if (it >= IT_COLOUR && it < IT_COLOUR + CPICK_HITS) {
        const int r = cpick_click(&U.col, it, btn, mui_from_efb_x(U.px), mui_from_efb_y(U.py), now);
        if (r == CPICK_KEEP && !U.col.drag)
            paint_keep();
        paint_sync();
        return 0;
    }
    if (it >= IT_EMBLEM && it < IT_EMBLEM + GEMB_HITS)   /* (its buttons: this update's for gemb_update) */
        return U.ov == OV_EMBLEM ? gemb_click(it, btn, mui_from_efb_x(U.px), mui_from_efb_y(U.py), now) : 0;
    if (it >= IT_SHOP && it < IT_SHOPROW + 16)
        return (uint32_t)shop_click(now, it, btn);
    if (it == IT_SHL || it == IT_SHR)
        return wheel ? 0 : it == IT_SHL ? MENU_BTN_L : MENU_BTN_R;
    if (it == IT_RAIL) {
        if (wheel)
            return btn == MENU_BTN_RIGHT ? MENU_BTN_RIGHT : MENU_BTN_LEFT;
        U.drag = it;
        return 0;
    }
    if (it == IT_STAND && wheel && U.ov == OV_EMBLEM) {   /* the wheel over the station's machine: the zoom */
        gui_station_zoom(btn == MENU_BTN_RIGHT ? 1 : -1);
        return 0;
    }
    if (it == IT_STAND && !wheel && (V.on || U.ov == OV_EMBLEM))   /* the machine taken hold of: dragged, it turns
                                                                     * (gui_pointer); in the station a click (no drag)
                                                                     * is the station's (gemb_stand_click) */
        U.drag = it, U.drag_x = mui_from_efb_x(U.px), U.pdown_x = mui_from_efb_x(U.px), U.pdown_y = mui_from_efb_y(U.py),
        U.pmoved = 0;
    return 0;
}
/* the look of the drag held (menu.h enum menu_look): the colour ring, the bars and the setting's rail slide, the
 * machine turned on its stand and the emblem's square are grabbed (the station says its own) */
static int held_look(void)
{
    if (U.col.drag || U.drag == IT_RAIL)
        return MENU_LOOK_SLIDING;
    if (U.drag)
        return MENU_LOOK_GRABBING;
    const int l = gemb_look(IT_EMBLEM);
    return l ? l : MENU_LOOK_GRABBING;
}
int gui_pointer_at(float x, float y, int *look)
{
    *look = 0;
    float u, v;
    const int id = menu_gx_hit(x, y, &u, &v);
    const int emb = U.ov == OV_EMBLEM && gemb_dragging();   /* (the EMBLEM station's picker held: its ids) */
    if (id < IT_BASE || id >= IT_END) {
        if (U.ov == OV_EMBLEM && (U.orbit || (U.drag == IT_STAND && U.pmoved)))
            return *look = MENU_LOOK_ORBIT, IT_STAND;
        if (U.ov == OV_EMBLEM && emb)
            return *look = held_look(), IT_EMBLEM;
        return U.drag || U.col.drag || emb ? (*look = held_look(), U.drag ? U.drag : emb ? IT_EMBLEM : IT_COLOUR) : -1;
    }
    const int ring = id >= IT_COLOUR && id < IT_COLOUR + 8 && id - IT_COLOUR >= CPICK_WHEEL_HIT;   /* the wheel and the bars */
    const int station = U.ov == OV_EMBLEM && id >= IT_EMBLEM && id < IT_EMBLEM + GEMB_HITS && gemb_drags(id);
    const int sl = station ? gemb_look(id) : 0;
    *look = U.drag || U.col.drag || emb ? held_look()
          : id == IT_RAIL || ring ? MENU_LOOK_SLIDE
          : id == IT_STAND ? MENU_LOOK_GRAB
          : station ? (sl ? sl : MENU_LOOK_GRAB) : 1;
    if (U.ov == OV_EMBLEM && U.room == RM_SHOWROOM) {   /* the station's own looks (the editors' cursors) */
        if (U.orbit || (U.drag == IT_STAND && U.pmoved))
            *look = MENU_LOOK_ORBIT;
        else if (id == IT_STAND && !U.drag)
            *look = gemb_stand_look();
        else if (id >= IT_EMBLEM && id < IT_EMBLEM + GEMB_HITS) {
            const int l = gemb_look(id);
            if (l)
                *look = l;
        }
    }
    return id;
}
void gui_click(int item, uint32_t button) { s_click_item = item, s_click_btn = button; }
int gui_hover(int it, int apply, double now)
{
    apply = apply && !U.drag && !U.col.drag && now - U.t0 >= T_IN_AT;
    if (it >= IT_GRID && it < IT_GRID + MPICK_HITS && U.room == RM_SHOWROOM && U.ov == OV_NONE) {
        const int r = mpick_hover(&U.grid, it, apply, now);
        if (r && apply)
            U.tiles = 0;
        return r;
    }
    if (it >= IT_PARTS && it < IT_PARTS + PPICK_HITS && U.room == RM_WORKSHOP) {
        const int r = ppick_hover(&U.parts, it, apply && !U.moving, now);
        if (r && apply && U.list && !U.moving) {   /* (the parts take the focus from the builds list, as a click does) */
            U.list = 0;
            if (U.previewed)
                preview_off();
        }
        return r;
    }
    if (it >= IT_LIST && it < IT_LIST + LIST_ROWS && U.room == RM_WORKSHOP) {
        const int i = U.ltop + it - IT_LIST;       /* a build's row: it takes the focus, as Up and Down give it */
        if (i >= list_count())
            return 0;
        if (apply && !U.moving && (!U.list || i != U.lcell)) {
            if (!U.list)
                preview_off();
            U.list = 1, U.list_t = now;
            list_to(i);
        }
        return 1;
    }
    if (it >= IT_COLOUR && it < IT_COLOUR + CPICK_HITS && U.ov == OV_PAINT) {
        const int r = cpick_hover(&U.col, it, apply);
        if (apply)
            paint_sync();
        return r;
    }
    if (it >= IT_EMBLEM && it < IT_EMBLEM + GEMB_HITS)
        return U.ov == OV_EMBLEM && gemb_hover(it, apply);
    if (it >= IT_TILE && it < IT_TILE + 4 && U.ov == OV_NONE) {
        if (apply)
            U.tiles = 1, U.tile = it - IT_TILE, U.grid.focused = 0;
        return 1;
    }
    /* the chosen room, PAINT's chosen tab: they show they are chosen (the big white word, the bar under it): no tone */
    if (it >= IT_ROOM && it < IT_ROOM + ROOMS)
        return it - IT_ROOM == U.room;
    if (it >= IT_TAB && it < IT_TAB + 4 && U.ov == OV_PAINT)
        return it - IT_TAB == U.ptab;
    return shop_hover(now, it, apply);
}
/* the EMBLEM station's 3D view under an EFB point: the machine, or the station's own 3D items (its square, handles) */
static int station_3d_at(float x, float y)
{
    if (!(U.room == RM_SHOWROOM && U.ov == OV_EMBLEM))
        return 0;
    float u, v;
    const int id = menu_gx_hit(x, y, &u, &v);
    return id == IT_STAND || (id >= IT_EMBLEM && id < IT_EMBLEM + GEMB_HITS && gemb_is_3d(id));
}
int gui_owns_right(float x, float y) { return station_3d_at(x, y); }
#define CLICK_SLOP 6.0f                   /* 1080ths a press may move and still be a click */
void gui_pointer(float x, float y, int valid, int held)
{
    U.px = x, U.py = y, U.pvalid = valid;
    U.pheld = held & 1;
    const int was = U.pbtn, down = held & 7 & ~was;
    U.pbtn = held & 7;
    const float fx = mui_from_efb_x(x), fy = mui_from_efb_y(y);
    /* the station's 3D view: a right or middle drag orbits it (Blender's middle, Forza's and most viewers' right); a
     * right click there (no drag) is Back at its release, as a right press is everywhere else */
    if (U.ov == OV_EMBLEM && !U.orbit && (down & 6) && valid && !U.drag && !gemb_dragging() && station_3d_at(x, y)) {
        U.orbit = (down & 4) ? 4 : 2, U.orbit_x = U.pdown_x = fx, U.orbit_y = U.pdown_y = fy, U.pmoved = 0;
    }
    if (U.orbit) {
        if (!(U.pbtn & U.orbit) || U.ov != OV_EMBLEM) {
            if (!U.pmoved && U.orbit == 2 && U.ov == OV_EMBLEM)
                U.inject |= MENU_BTN_BACK;
            U.orbit = 0;
        } else if (valid) {
            const int begin = !U.pmoved;
            if (!U.pmoved && hypotf(fx - U.pdown_x, fy - U.pdown_y) > CLICK_SLOP)
                U.pmoved = 1;
            if (U.pmoved) {
                const float k = 180.0f / (s_W > 100 ? s_W : 1920.0f);   /* (half a turn the picture's width, as before) */
                station_orbit((fx - U.orbit_x) * k, (fy - U.orbit_y) * k, begin, gemb_snap());
                U.orbit_x = fx, U.orbit_y = fy;
            }
        }
    }
    if (U.ov == OV_EMBLEM)
        gemb_pointer(fx, fy, valid, U.pheld, U.last);
    if (U.ov == OV_PAINT && (U.col.drag || U.col.typing)) {
        const int r = cpick_pointer(&U.col, mui_from_efb_x(x), mui_from_efb_y(y), valid, U.pheld, U.last);
        if (r == CPICK_KEEP)
            paint_keep();
        else
            paint_sync();
    }
    if (!U.drag)
        return;
    if (!U.pheld) {
        if (U.drag == IT_STAND && U.ov == OV_EMBLEM && !V.on && !U.pmoved)
            gemb_stand_click(U.pdown_x, U.pdown_y);   /* a click on the machine: the station's (from this face ...) */
        U.drag = 0;
        return;
    }
    if (valid && U.drag == IT_STAND && U.ov == OV_EMBLEM && !V.on) {   /* the station's machine dragged: its orbit */
        const int begin = !U.pmoved;
        if (!U.pmoved && hypotf(fx - U.pdown_x, fy - U.pdown_y) > CLICK_SLOP)
            U.pmoved = 1, U.drag_x = U.pdown_x, U.orbit_y = U.pdown_y;
        if (U.pmoved) {
            const float k = 180.0f / (s_W > 100 ? s_W : 1920.0f);
            station_orbit((fx - U.drag_x) * k, (fy - U.orbit_y) * k, begin, gemb_snap());
            U.drag_x = fx, U.orbit_y = fy;
        }
        return;
    }
    if (valid && U.drag == IT_STAND) {     /* the opened machine turned: with the pointer, the picture's width half a turn */
        const float at = mui_from_efb_x(x);
        const float by = (at - U.drag_x) * 180.0f / (s_W > 100 ? s_W : 1920.0f);
        if (V.on && at != U.drag_x)
            V.user += by, V.turned = 1;
        else if (U.ov == OV_EMBLEM && !gemb_place_turn(by))
            U.drag_turn += by;                     /* (menu.c garage_spin takes it; PLACE's the projector's turn) */
        U.drag_x = at;
    }
    if (valid && U.drag == IT_RAIL) {
        garage_build bb;
        build_now(&bb);
        const msr_look lk = setting_look(&bb);
        const msr_drawn d = {{U.rail[0], U.rail[1]}};
        msr_act act;
        if (!msr_drag(&lk, &d, NULL, x, &act))
            return;
        const int s = (int)(act.amount * 100.0f + 0.5f);      /* (every whole value) */
        if (s != bb.setting)
            bb.setting = s, garage_set(&bb);
    }
}

/* ==== drawing: the picture's 1080ths (x right, y down), fixed to the view ==== */
static float s_W;                          /* the picture's width in 1080ths */
static float s_ux, s_uy;                   /* EFB pixels a 1080th, across and down */
static float s_pxh;                        /* the screen's pixels a 1080th */
static float s_fx0, s_f = 1, s_a = 1;      /* the group drawn: folded toward x0 by f; its alpha */
static mtx34 s_cam;
static float s_shift, s_aspect;
static float s_room;                       /* the Garage's room under the menu this picture: its scale (0 none) */

static float FX(float x) { return (s_fx0 + (x - s_fx0) * s_f) * s_ux; }
static float FY(float y) { return y * s_uy; }
static uint32_t A(uint32_t c)
{
    const uint32_t a = (uint32_t)((float)(c & 0xFF) * clamp01(s_a) + 0.5f);
    return (c & 0xFFFFFF00u) | a;
}
static void group(float x0, float f, float a) { s_fx0 = x0, s_f = f, s_a = a; }
/* the driver's tree: a node said only where the group draws (folded away or faded out: nothing shows, no node) */
static int drawn(void) { return s_f >= 0.02f && s_a > 0.004f; }
#define GT_NODE(...) (MT_ON && drawn() ? (void)mt_node_(__VA_ARGS__) : (void)0)
/* a button's glyph (menu_glyph.h) in the group: folded toward its edge and faded with it; returns its width */
static float glyph(unsigned action, float x, float y, float size)
{
    const float w = menu_button_glyph_width(action, size) * s_f;
    menu_button_glyph(action, s_fx0 + (x - s_fx0) * s_f, y, size, s_a);
    return w;
}
static void ident(void)
{
    mtx34 id;
    m34_identity(&id);
    menu_gx_load_mtx(&id);
}

static float tw(int face, const char *s, float size)
{
    const menu_face *f = &menu_gx_atlas->face[face];
    return menu_font_width(f, s, face == MENU_DISPLAY ? 1.04f : 1.0f) * size * f->em_per_size;
}
/* a text, its caps' middle on y; align 0 left, 1 right, 2 centre; display: leaning */
static void tx(float x, float y, int face, const char *s, float size, int align, uint32_t rgba)
{
    if (s_f < 0.02f || s_a <= 0.004f || !s || !*s)
        return;
    const menu_atlas *at = menu_gx_atlas;
    const menu_face *f = &at->face[face];
    const float spacing = face == MENU_DISPLAY ? 1.04f : 1.0f, shear = face == MENU_DISPLAY ? MT.lean : 0;
    const float em = size * f->em_per_size, w = menu_font_width(f, s, spacing) * em;
    const float x0 = align == 1 ? x - w : align == 2 ? x - w / 2 : x;
    mtx34 m = {{{s_ux * s_f, 0, 0, FX(x0)}, {0, -s_uy, 0, FY(y)}, {0, 0, 0, -0.5f}}};
    menu_gx_load_mtx(&m);
    static menu_vtx q[4 * 96];
    int n = 0;
    const float W = (float)at->w, H = (float)at->h, base = -f->cap * em * 0.5f;
    float cx = 0;
    int prev = -1;
    const uint32_t c = A(rgba);
    for (const char *p = s; *p && n < 96;) {
        const int cp = (int)menu_utf8_next(&p);
        int idx = -1;
        const menu_glyph *g = cp == ' ' ? 0 : menu_font_glyph(f, cp, &idx);
        if (prev >= 0 && idx >= 0)
            cx += menu_font_kern(f, prev, g->cp) * em;
        if (g && g->aw) {
            const float a0 = cx + g->x0 * em, a1 = cx + g->x1 * em, b0 = base + g->y0 * em, b1 = base + g->y1 * em;
            const float u0 = (float)g->ax / W, u1 = (float)(g->ax + g->aw) / W, v0 = (float)g->ay / H, v1 = (float)(g->ay + g->ah) / H;
            const float px[4][2] = {{a0 + shear * b0, b0}, {a1 + shear * b0, b0}, {a1 + shear * b1, b1}, {a0 + shear * b1, b1}};
            const float st[4][2] = {{u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}};
            for (int i = 0; i < 4; i++) {
                menu_vtx *v = &q[4 * n + i];
                v->x = px[i][0], v->y = px[i][1], v->z = 0, v->rgba = c, v->s = st[i][0], v->t = st[i][1];
            }
            n++;
        }
        cx += (g ? g->advance : f->space) * spacing * em;
        prev = idx >= 0 ? g->cp : -1;
    }
    const float mag = em * s_pxh / (face == MENU_DISPLAY ? 64.0f : 40.0f), k = 12.0f * mag;
    menu_gx_quads(q, n, k < 8 ? 1 : k < 32 ? 2 : 3);
    ident();
}

/* a convex polygon (1080ths) with a soft rim (under an EFB pixel) */
static void poly(const float (*p)[2], int n, uint32_t rgba)
{
    if (menu_gx_mask_pass || s_f < 0.02f || s_a <= 0.004f || n < 3 || n > 64)
        return;
    menu_gx_vert v[64 * 4 + 2];
    float e[64][2], cx = 0, cy = 0;
    for (int i = 0; i < n; i++)
        e[i][0] = FX(p[i][0]), e[i][1] = FY(p[i][1]), cx += e[i][0] / (float)n, cy += e[i][1] / (float)n;
    const uint32_t c = A(rgba), c0 = c & 0xFFFFFF00u;
    int m = 0;
    v[m++] = (menu_gx_vert){cx, cy, -0.5f, c, 0, 0};
    for (int i = 0; i <= n; i++)
        v[m++] = (menu_gx_vert){e[i % n][0], e[i % n][1], -0.5f, c, 0, 0};
    menu_gx_draw(MENU_GX_FAN, v, m, 0);
    m = 0;
    const float rim = 0.55f;
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        float ox = e[i][0] - cx, oy = e[i][1] - cy, l = sqrtf(ox * ox + oy * oy) + 1e-6f;
        float qx = e[j][0] - cx, qy = e[j][1] - cy, k2 = sqrtf(qx * qx + qy * qy) + 1e-6f;
        v[m++] = (menu_gx_vert){e[i][0], e[i][1], -0.5f, c, 0, 0};
        v[m++] = (menu_gx_vert){e[i][0] + ox / l * rim, e[i][1] + oy / l * rim, -0.5f, c0, 0, 0};
        v[m++] = (menu_gx_vert){e[j][0] + qx / k2 * rim, e[j][1] + qy / k2 * rim, -0.5f, c0, 0, 0};
        v[m++] = (menu_gx_vert){e[j][0], e[j][1], -0.5f, c, 0, 0};
    }
    menu_gx_draw(MENU_GX_QUADS, v, m, 0);
}
/* D's leaning plate: x the left edge at mid-height, y its middle */
static void plate(float x, float y, float w, float h, uint32_t rgba)
{
    const float d = h * MT.plate_lean;
    const float p[4][2] = {{x - d / 2, y + h / 2}, {x + w - d / 2, y + h / 2}, {x + w + d / 2, y - h / 2}, {x + d / 2, y - h / 2}};
    poly(p, 4, rgba);
}
static void disc(float cx, float cy, float r, uint32_t rgba)
{
    float p[28][2];
    for (int i = 0; i < 28; i++)
        p[i][0] = cx + r * cosf((float)i * 2 * PI_F / 28), p[i][1] = cy + r * sinf((float)i * 2 * PI_F / 28);
    poly((const float (*)[2])p, 28, rgba);
}
/* a rectangle with round corners (radius r) */
static void rrect(float x0, float y0, float x1, float y1, float r, uint32_t rgba)
{
    float p[40][2];
    int n = 0;
    const float cx[4] = {x1 - r, x0 + r, x0 + r, x1 - r}, cy[4] = {y1 - r, y1 - r, y0 + r, y0 + r};
    for (int c = 0; c < 4; c++)
        for (int i = 0; i < 10; i++) {
            const float a = (float)(c * 9 + i) * (PI_F / 2) / 9.0f;
            p[n][0] = cx[c] + r * cosf(a), p[n][1] = cy[c] + r * sinf(a), n++;
        }
    poly((const float (*)[2])p, n, rgba);
}
/* a rectangle's outline with round corners (radius r, width w inside the rectangle; 1080ths) */
static void ring(float x0, float y0, float x1, float y1, float r, float w, uint32_t rgba)
{
    if (menu_gx_mask_pass || s_f < 0.02f || s_a <= 0.004f)
        return;
    menu_gx_vert v[4 * 40];
    const uint32_t c = A(rgba);
    const float cx[4] = {x1 - r, x0 + r, x0 + r, x1 - r}, cy[4] = {y1 - r, y1 - r, y0 + r, y0 + r};
    float o[40][2], in[40][2];
    int n = 0;
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < 10; i++, n++) {
            const float a = (float)(k * 9 + i) * (PI_F / 2) / 9.0f, ca = cosf(a), sa = sinf(a);
            o[n][0] = FX(cx[k] + r * ca), o[n][1] = FY(cy[k] + r * sa);
            in[n][0] = FX(cx[k] + (r - w) * ca), in[n][1] = FY(cy[k] + (r - w) * sa);
        }
    int m = 0;
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        v[m++] = (menu_gx_vert){o[i][0], o[i][1], -0.5f, c, 0, 0};
        v[m++] = (menu_gx_vert){o[j][0], o[j][1], -0.5f, c, 0, 0};
        v[m++] = (menu_gx_vert){in[j][0], in[j][1], -0.5f, c, 0, 0};
        v[m++] = (menu_gx_vert){in[i][0], in[i][1], -0.5f, c, 0, 0};
    }
    menu_gx_draw(MENU_GX_QUADS, v, m, 0);
}
static void line(float x0, float y0, float x1, float y1, float w, uint32_t rgba)
{
    if (menu_gx_mask_pass || s_f < 0.02f || s_a <= 0.004f)
        return;
    menu_gx_line(FX(x0), FY(y0), FX(x1), FY(y1), w * s_uy, A(rgba));
}
static void hit(int id, float x0, float y0, float x1, float y1)
{
    if (s_f > 0.5f && s_a > 0.5f)
        menu_gx_hit_rect(id, FX(x0), FY(y0), FX(x1), FY(y1));
}
/* a point of the machine's frame (Blender units) on the picture (1080ths); 0 behind the camera */
static int to_picture(const float p[3], float o[2])
{
    mtx34 inv;
    m34_rigid_inverse(&inv, &s_cam);
    float c[3];
    m34_apply(&inv, p, c);
    if (-c[2] < 0.01f)
        return 0;
    const float sx = 1.0f / MT.tan_half_hfov, D = -c[2];
    const float nx = c[0] * sx / D - 2.0f * s_shift, ny = c[1] * sx * s_aspect / D;
    o[0] = (nx + 1.0f) * 540.0f * s_aspect, o[1] = (1.0f - ny) * 540.0f;
    return 1;
}



#define WHITE TC(MENU_WHITE)
#define DIM TC(MENU_DIM)
#define FAINT MENU_FAINT
#define OFF MENU_OFF
#define GREEN TC(MENU_ACCENT)
#define BLACK TC(MENU_BLACK)
#define RAISED 0x232623FFu
#define DANGER 0xFF4D4DFFu                /* a delete's hold (REPLAYS') */
#define WELL 0x171917FFu
#define PANEL 0x070807E0u                 /* a tile's and a panel's ground: D's true black, the room faintly through */

static float s_appear;
/* how far the things of `room` are open: those of the room left fold shut toward their left edges while the camera
 * swings, the new room's open after it; row i a stagger later; with the Garage's own appearing */
static float room_fold(int room, double now, int i)
{
    float f = 1;
    const float t = (float)(now - U.t0) - (float)i * T_STAG;
    if (room == U.room && U.from != U.room)
        f = ease((t - (opt_reduced() ? 0.0f : T_IN_AT)) / T_FOLD);
    else if (room == U.from && U.from != U.room)
        f = 1 - ease(t / T_FOLD);
    else if (room != U.room)
        f = 0;
    const float ta = s_appear * 1.4f - (float)i * 0.04f;
    return f * clamp01(ta);
}
/* a Showroom panel's fold (ov, row i): opening while it comes, shut while it goes (the shop's include speaks so) */
static float row_fold(int ov, double now, int i)
{
    const float t = (float)(now - U.ov_t0) - (float)i * T_STAG;
    float f = 0;
    if (ov == U.ov && ov != U.ov_from)
        f = ease(t / T_PANEL);
    else if (ov == U.ov_from && ov != U.ov)
        f = 1 - ease(t / T_FOLD);
    else if (ov == U.ov)
        f = 1;
    return f * room_fold(RM_SHOWROOM, now, i);
}

/* the layout for the picture's shape: the grid's cells and the tiles (1080ths) */
static float s_tile_x, s_tile_w, s_panel_x;
static void layout(int force)
{
    const float W = s_W > 100 ? s_W : 1920.0f;
    const int wide = W >= 1700;
    mpick_cfg c = {0};
    c.cols = wide ? 6 : 4, c.rows = 7;
    c.cell_w = wide ? 137 : 124, c.cell_h = wide ? 96 : 86, c.gap = 14;
    c.x = wide ? 81 : 77, c.y = wide ? 269 : 272, c.shelf_y = wide ? 197 : 195;
    c.shelves = MPICK_ALL_SHELVES, c.out_right = 1, c.hit_base = IT_GRID;
    s_tile_w = wide ? 314 : 225, s_tile_x = W - 72 - s_tile_w, s_panel_x = W - 72 - (wide ? 792 : 700);
    if (force || memcmp(&c, &U.grid.cfg, sizeof c)) {
        const int cols_was = U.grid.cfg.cols;
        U.grid.cfg = c;
        if (!force && cols_was != c.cols) {   /* (the picture's shape changed: the focus kept, the rows again) */
            garage_build b;
            build_now(&b);
            mpick_open(&U.grid, &c, mpick_focus(&U.grid, NULL) ? mpick_focus(&U.grid, NULL) : &b, U.last);
            mpick_chosen(&U.grid, &b);
        }
    }
    U.parts.x = W - 72 - 5 * 128.0f, U.parts.y = 326;
}
static float s_W_right(void) { return (s_W > 100 ? s_W : 1920.0f) - 72; }

/* the letters' tile: A green (the machine's best), others dark */
static void letter_tile(float x, float y, const char *t, float h)
{
    const int best = t[0] == 'A';
    plate(x, y, h * 0.86f, h, best ? GREEN : 0x1B1D1BFFu);
    tx(x + h * 0.43f, y, MENU_DISPLAY, t, h * 0.62f, 2, best ? BLACK : WHITE);
}
static void upper(char *d, const char *s, size_t n)
{
    size_t i = 0;
    for (; s[i] && i + 1 < n; i++)
        d[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    d[i] = 0;
}
/* L and R as their glyphs, centred on x */
static void lr_glyph(float x, float y, int r, int id)
{
    const unsigned act = r ? MENU_BTN_R : MENU_BTN_L;
    const float cap = menu_label_cap(MENU_DISPLAY, 34), w = menu_button_glyph_width(act, cap);
    glyph(act, x - w / 2, y, cap);
    hit(id, x - 28, y - 28, x + 28, y + 28);
}

/* ---- the frame: the rooms' names (the main page's GARAGE glides here), the headline, the control line ---- */
static void draw_rooms(double now)
{
    group(0, 1, s_appear >= 0.999f ? 1 : 0);
    const float u = ease_cam((float)((now - U.t0 - T_SWING_AT) / T_SWING));
    const float w = U.room == RM_WORKSHOP ? (U.from == RM_WORKSHOP ? 1 : u) : (U.from == RM_WORKSHOP ? 1 - u : 0);
    float x = GUI_ANCHOR_X;
    static const char *const room_key[ROOMS] = {"showroom", "workshop"};
    mt_push("rooms", MT_LIST, NULL, 0, 0);   /* (the driver's tree: the rooms by their keys, the one in selected) */
    for (int r = 0; r < ROOMS; r++) {
        const float on = r == RM_WORKSHOP ? w : 1 - w;
        const float size = 48 + (GUI_ANCHOR_SIZE - 48) * on;
        const uint32_t c = on > 0.5f ? WHITE : 0xA9AFA9FFu;
        tx(x, GUI_ANCHOR_Y + (1 - on) * 12, MENU_DISPLAY, s_room_word[r], size, 0, c);
        const float ww = tw(MENU_DISPLAY, s_room_word[r], size);
        hit(IT_ROOM + r, x - 8, GUI_ANCHOR_Y - 44, x + ww + 8, GUI_ANCHOR_Y + 44);
        GT_NODE(room_key[r], MT_TAB, s_room_word[r], IT_ROOM + r, MT_IF(r == U.room, MT_SELECTED), NULL);
        x += ww + 32;
    }
    mt_pop();
    const float cap = menu_label_cap(MENU_UI, 30);
    if (U.ov == OV_NONE)   /* (Z swings the rooms only with no station open: in a station Z is the station's own) */
        glyph(MENU_BTN_Z, x, GUI_ANCHOR_Y + 14, cap);
}
static void draw_headline(void)
{
    garage_build b;
    shown_build(&b);
    if (!U.hst_ok || memcmp(&b, &U.hb, sizeof b)) {
        U.hb = b;
        U.hst_ok = garage_stats_of(&b, &U.hst) == 0 ? 1 : -1;
    }
    float k = clamp01(s_appear * 1.5f);
    if (U.ov == OV_SHOP || U.ov_from == OV_SHOP)  /* (the shop's tickets stand there) */
        k *= 1 - row_fold(OV_SHOP, U.last, 0);
    if (k <= 0.01f)
        return;
    group(0, 1, k);
    char name[64], up[64];
    garage_name(&b, name, sizeof name);
    upper(up, name, sizeof up);
    /* the name clear of the frame rate's box when it shows (the box stood over it); the letters below stay */
    const float fx = opt_fps_clear(s_W);
    tx(fx < s_W - 52 ? fx : s_W - 52, 84, MENU_DISPLAY, up, 70, 1, WHITE);
    GT_NODE("build", MT_TEXT, up, 0, 0, NULL);   /* (the driver's tree: the build shown, its name as drawn) */
    if (U.hst_ok != 1)
        return;
    char wt[24];
    snprintf(wt, sizeof wt, "%d kg", U.hst.weight);
    float x = s_W - 52 - tw(MENU_UI, wt, 32);
    tx(x, 166, MENU_UI, wt, 32, 0, WHITE);
    static const char *const lab[3] = {"BODY", "BOOST", "GRIP"};
    for (int i = 2; i >= 0; i--) {
        x -= 30 + 46;
        letter_tile(x, 166, U.hst.letter_text[i], 46);
        x -= 12 + tw(MENU_UI, lab[i], 30);
        tx(x, 166, MENU_UI, lab[i], 30, 0, 0xD7DCD7FFu);
    }
    GT_NODE("build_stats", MT_TEXT, NULL, 0, 0,
            mt_k("BODY %s BOOST %s GRIP %s %s", U.hst.letter_text[0], U.hst.letter_text[1], U.hst.letter_text[2], wt));
    /* a custom's pilot in the Workshop: written under the letters, in their words' style (owner 2026-11-16: "It should
     * just be information written somewhere instead. No lines."), folding with the room's rows */
    const float pf = b.custom ? room_fold(RM_WORKSHOP, U.last, 0) : 0;
    if (pf > 0.02f) {
        group(s_W - 52, pf, k);
        const char *pilot = mpick_pilot(b.pilot);
        const float pw = tw(MENU_UI, pilot, 32);
        tx(s_W - 52, 214, MENU_UI, pilot, 32, 1, WHITE);
        tx(s_W - 52 - pw - 12 - tw(MENU_UI, "PILOT", 30), 214, MENU_UI, "PILOT", 30, 0, 0xD7DCD7FFu);
        GT_NODE("pilot", MT_TEXT, "PILOT", 0, 0, pilot);
    }
}
/* a hint; `fill` > 0: a hold's plate fills under it (REPLAYS' Y held Delete) */
static void hint_fill(float *x, unsigned action, const char *word, uint32_t btn, int slot, float fill)
{
    const float cap = menu_label_cap(MENU_UI, 32), gap = menu_button_glyph_gap(cap);
    const float kw = menu_button_glyph_width(action, cap), ww = tw(MENU_UI, word, 32), total = kw + gap + ww;
    const float y = 1030;
    if (fill > 0.004f) {
        rrect(*x - 10, y - 26, *x + total + 10, y + 26, 8, RAISED);
        rrect(*x - 10, y - 26, *x - 10 + (total + 20) * clamp01(fill), y + 26, 8, DANGER);
    }
    glyph(action, *x, y, cap);
    tx(*x + kw + gap, y, MENU_UI, word, 32, 0, WHITE);
    s_hint_btn[slot] = btn;
    hit(IT_HINT + slot, *x - 6, y - 32, *x + total + 6, y + 32);
    GT_NODE(menu_hint_key(action), MT_BUTTON, word, IT_HINT + slot, MT_IF(fill > 0.004f, MT_BUSY), NULL);   /* (under garage/hints: by its button) */
    *x += total + 38;
}
static void hint(float *x, unsigned action, const char *word, uint32_t btn, int slot) { hint_fill(x, action, word, btn, slot, 0); }
static void draw_controls_in(void);
static void draw_controls(void)
{
    mt_push("hints", MT_LIST, NULL, 0, 0);
    draw_controls_in();
    mt_pop();
}
static void draw_controls_in(void)
{
    garage_build b;
    build_now(&b);
    group(0, 1, clamp01(s_appear * 1.5f));
    float x = 64;
    int n = 0;
    memset(s_hint_btn, 0, sizeof s_hint_btn);
    if (U.room == RM_WORKSHOP) {
        if (U.list && U.moving) {
            hint(&x, MENU_BTN_UP | MENU_BTN_DOWN, "Move", 0, n++);
            hint(&x, MENU_BTN_OK, "Drop", MENU_BTN_OK, n++);
            hint(&x, MENU_BTN_Y, "Delete", MENU_BTN_Y, n++);
            hint(&x, MENU_BTN_BACK, "Cancel", MENU_BTN_BACK, n++);
            return;
        }
        if (U.list) {
            hint(&x, MENU_BTN_OK, U.lcell == 0 ? "New" : "Use", MENU_BTN_OK, n++);
            if (U.lcell > 0)
                hint(&x, MENU_BTN_Y, "Move", MENU_BTN_Y, n++);
        } else
            hint(&x, MENU_BTN_OK, "Fit", MENU_BTN_OK, n++);
        hint(&x, MENU_BTN_X, "Save", MENU_BTN_X, n++);
        hint(&x, MENU_BTN_CLEFT | MENU_BTN_CRIGHT, U.list ? "Parts" : "Builds", U.list ? MENU_BTN_CRIGHT : MENU_BTN_CLEFT, n++);
        hint(&x, MENU_BTN_Z, "Showroom", MENU_BTN_Z, n++);
        return;
    }
    switch (U.ov) {
    case OV_PAINT:
        if (cpick_typing(&U.col)) {
            hint(&x, MENU_BTN_OK, U.col.osk.open ? "Type" : "Keyboard", MENU_BTN_OK, n++);
            hint(&x, MENU_BTN_BACK, "Close", MENU_BTN_BACK, n++);
            return;
        }
        hint(&x, MENU_BTN_LEFT | MENU_BTN_RIGHT, U.col.row == CPICK_SWATCH ? "Colour" : U.col.row == CPICK_WHEEL ? "Hue" : "Set", 0, n++);
        hint(&x, MENU_BTN_OK, "Keep", MENU_BTN_OK, n++);
        if (!U.col.hue_only)
            hint(&x, MENU_BTN_X, "Hex", MENU_BTN_X, n++);
        hint(&x, MENU_BTN_L | MENU_BTN_R, "Tabs", MENU_BTN_R, n++);   /* (MACHINE TRAIL or BODY .. TRAIL: not all parts) */
        hint(&x, MENU_BTN_BACK, "Close", MENU_BTN_BACK, n++);
        return;
    case OV_SETTING:
        hint(&x, MENU_BTN_LEFT | MENU_BTN_RIGHT, "Set", 0, n++);
        hint(&x, MENU_BTN_Y, "Default", MENU_BTN_Y, n++);
        hint(&x, MENU_BTN_BACK, "Close", MENU_BTN_BACK, n++);
        return;
    case OV_EMBLEM: {
        uint32_t bt[8];
        const char *wd[8];
        const int k = gemb_hints(bt, wd, 8);
        for (int i = 0; i < k; i++) {   /* a click: a one-button hint's button, L R's R (as PAINT's); a pair's none */
            const uint32_t click = bt[i] == (MENU_BTN_L | MENU_BTN_R) ? MENU_BTN_R : (bt[i] & (bt[i] - 1)) ? 0 : bt[i];
            hint(&x, bt[i], wd[i], click, n++);
        }
        return;
    }
    case OV_SHOP:
        hint(&x, MENU_BTN_OK, "Buy", MENU_BTN_OK, n++);
        hint(&x, MENU_BTN_L | MENU_BTN_R, "Page", MENU_BTN_R, n++);
        hint(&x, MENU_BTN_BACK, "Close", MENU_BTN_BACK, n++);
        return;
    }
    int is_new = 0;
    mpick_focus(&U.grid, &is_new);
    hint(&x, MENU_BTN_OK, U.tiles ? "Open" : is_new ? "New" : "Use", MENU_BTN_OK, n++);
    if (focus_custom() >= 0)   /* (slot 1: showroom_delete's pointer hold) */
        hint_fill(&x, MENU_BTN_Y, "Delete", MENU_BTN_Y, n++, U.del.amount);
    hint(&x, MENU_BTN_Z, "Workshop", MENU_BTN_Z, n++);
    hint(&x, MENU_BTN_BACK, "Leave", MENU_BTN_BACK, n++);
    hint(&x, MENU_BTN_CLEFT | MENU_BTN_CRIGHT, "Turn", 0, n++);
}

/* ---- the Showroom: the grid, the tiles ---- */
static void tile_box(int i, float *y0, float *y1)
{
    const int n = tile_count();
    const float h = n > 3 ? 150 : 176, gap = n > 3 ? 18 : 23;
    *y0 = 248 + (float)i * (h + gap), *y1 = *y0 + h;
}
static void draw_setting_curve(const garage_build *b, float x0, float y0, float x1, float y1, int setting, uint32_t rgba)
{
    static garage_build cb;
    static int at = -1, ok;
    static float cv[GARAGE_CURVE_N];
    if (at != setting || memcmp(&cb, b, sizeof *b))
        cb = *b, at = setting, ok = garage_curve(b, setting, cv) == 0;
    if (!ok || menu_gx_mask_pass || s_f < 0.02f || s_a < 0.004f)
        return;
    menu_gx_vert v[2 * GARAGE_CURVE_N];
    for (int n = 0; n < GARAGE_CURVE_N; n++) {
        const int i = n < GARAGE_CURVE_N - 1 ? n * 10 : 749;
        const float px = x0 + (x1 - x0) * (float)i / 750.0f, py = y1 - (y1 - y0) * clamp01(cv[n]);
        v[2 * n] = (menu_gx_vert){FX(px), FY(y1), -0.5f, A(rgba), 0, 0};
        v[2 * n + 1] = (menu_gx_vert){FX(px), FY(py), -0.5f, A(rgba), 0, 0};
    }
    menu_gx_draw(MENU_GX_STRIP, v, 2 * GARAGE_CURVE_N, 0);
}
static void draw_tiles(double now)
{
    const float pf = 1 - panel_open(now);
    garage_build b;                    /* (the machine the stand and the headline show: its own paint, emblem, setting) */
    shown_build(&b);
    const float x0 = s_tile_x, x1 = x0 + s_tile_w;
    static const char *const tile_key[4] = {"paint", "emblem", "setting", "shop"};
    mt_push("stations", MT_LIST, NULL, 0, 0);   /* (the driver's tree: the tiles by their station's key) */
    for (int i = 0; i < tile_count(); i++) {
        float y0, y1;
        tile_box(i, &y0, &y1);
        const float f = room_fold(RM_SHOWROOM, now, 1 + i);
        group(x0, f, pf);
        rrect(x0, y0, x1, y1, 9, PANEL);
        const int focus = U.tiles && U.tile == i && U.ov == OV_NONE;
        if (focus)
            ring(x0 - 6, y0 - 6, x1 + 6, y1 + 6, 13, 2.5f, WHITE);
        tx(x0 + 24, y0 + 40, MENU_DISPLAY, s_ov_word[OV_PAINT + i], 38, 0, WHITE);
        hit(IT_TILE + i, x0, y0, x1, y1);
        GT_NODE(tile_key[i], MT_BUTTON, s_ov_word[OV_PAINT + i], IT_TILE + i,
                MT_IF(focus, MT_FOCUSED) | MT_IF(U.ov == OV_PAINT + i, MT_OPEN), NULL);
        const float cy = y0 + (y1 - y0) * 0.66f, ch = (y1 - y0) * 0.36f;
        switch (i) {
        case TB_PAINT: {                   /* the colours shown: each part's (or the machine's), then the TRAIL */
            float x = x0 + 30;
            const float wide = (s_tile_w - 60) * 0.3f;
            const int n = b.custom ? 3 : 1;
            for (int k = 0; k < n; k++) {
                const uint32_t c = b.custom ? garage_part_shown(&b, k)
                                            : b.stock_colour < 0 ? b.stock_paint : garage_machine_colour(b.machine, b.stock_colour);
                const float w = b.custom ? wide : wide * 2.2f;
                plate(x, cy, w, ch, (c ? c : 0x9BA29B00u) | 0xFF);
                x += w + 14;
            }
            plate(x, cy, wide * 0.42f, ch, (b.trail ? b.trail : TRAIL_GAME) | 0xFF);
            break;
        }
        case TB_EMBLEM:
            if (!gemb_tile(x0 + 24, cy - ch * 0.75f, x0 + 24 + ch * 1.5f, cy + ch * 0.75f, pf * f))
                tx(x0 + 24, cy, MENU_UI, "None yet", 30, 0, DIM);
            break;
        case TB_SETTING:
            draw_setting_curve(&b, x0 + 24, cy - ch * 0.85f, x1 - 24, cy + ch * 0.5f, b.setting, 0x2A9DB0FFu);
            break;
        case TB_SHOP: {
            char t[24];
            snprintf(t, sizeof t, "%u tickets", progress_tickets());
            tx(x0 + 24, cy, MENU_UI, t, 30, 0, DIM);
            mt_value(t);
            break;
        }
        }
    }
    mt_pop();
}
static void draw_showroom(double now)
{
    if (U.room != RM_SHOWROOM && U.from != RM_SHOWROOM)
        return;
    const float rf = room_fold(RM_SHOWROOM, now, 0), pf = 1 - panel_open(now);
    if (rf > 0.02f && pf > 0.02f) {
        garage_build b;
        build_now(&b);
        mpick_chosen(&U.grid, &b);
        U.grid.focused = !U.tiles;
        mt_push("machines", MT_PANEL, NULL, 0, 0);   /* (the machine picker's nodes: menu_mpick.c) */
        mpick_draw(&U.grid, now, rf, pf, 1);
        mt_pop();
    }
    draw_tiles(now);
}

/* ---- the panels a tile opens: the grid's place given to the panel at the right, the machine glided left ---- */
static void panel_ground(float x0, float y0, float x1, float y1, int ov, double now)
{
    group(x0, row_fold(ov, now, 0), 1);
    rrect(x0, y0, x1, y1, 14, PANEL);
    tx(x0 + 32, y0 + 46, MENU_DISPLAY, ov == OV_EMBLEM ? gemb_title() : s_ov_word[ov], 40, 0, WHITE);
}
static void draw_paint(double now)
{
    if (U.ov != OV_PAINT && U.ov_from != OV_PAINT)
        return;
    garage_build b;
    build_now(&b);
    const float x0 = s_panel_x, x1 = s_W - 72, y0 = 226;
    {   /* the panel's height: the picker's, known before it is drawn (menu_cpick.h) */
        const float h = 180 + cpick_height(&U.col, x1 - x0 - 48) + 24;
        mt_push("paint", MT_PANEL, U.ov == OV_PAINT ? s_ov_word[OV_PAINT] : NULL, 0, MT_IF(U.ov == OV_PAINT, MT_OPEN));
        panel_ground(x0, y0, x1, y0 + h, OV_PAINT, now);
        /* the tabs: L, BODY COCKPIT BOOSTER TRAIL (MACHINE TRAIL for a stock machine), R */
        static const char *const ctab[4] = {"BODY", "COCKPIT", "BOOSTER", "TRAIL"};
        static const char *const stab[2] = {"MACHINE", "TRAIL"};
        static const char *const ctab_k[4] = {"body", "cockpit", "booster", "trail"}, *const stab_k[2] = {"machine", "trail"};
        const int ntab = b.custom ? 4 : 2;
        group(x0, row_fold(OV_PAINT, now, 1), 1);
        float x = x0 + 32 + 22;
        const float ty = y0 + 120;
        mt_push("tabs", MT_LIST, NULL, 0, 0);
        lr_glyph(x, ty, 0, IT_SHL);
        GT_NODE("prev", MT_BUTTON, NULL, IT_SHL, 0, NULL);
        x += 22 + 26;
        for (int i = 0; i < ntab; i++) {
            const char *w = b.custom ? ctab[i] : stab[i];
            const int on = i == U.ptab;
            tx(x, ty, MENU_DISPLAY, w, 36, 0, on ? WHITE : FAINT);
            const float ww = tw(MENU_DISPLAY, w, 36);
            if (on)
                plate(x, ty + 38, ww, 7, WHITE);
            hit(IT_TAB + i, x - 10, ty - 32, x + ww + 10, ty + 46);
            GT_NODE(b.custom ? ctab_k[i] : stab_k[i], MT_TAB, w, IT_TAB + i, MT_IF(on, MT_SELECTED), NULL);
            x += ww + 36;
        }
        lr_glyph(x - 36 + 26 + 22, ty, 1, IT_SHR);
        GT_NODE("next", MT_BUTTON, NULL, IT_SHR, 0, NULL);
        mt_pop();
        group(x0, row_fold(OV_PAINT, now, 2), row_fold(OV_PAINT, now, 2));
        const int hush = MT_ON && !drawn();   /* (folded away, the station closed: the picker says nothing) */
        if (hush)
            mt_hush_(1);
        cpick_draw(&U.col, x0 + 24, y0 + 180, x1 - x0 - 48, now);
        if (hush)
            mt_hush_(0);
        mt_pop();
    }
    group(0, 1, 1);
}
static void draw_setting(double now)
{
    if (U.ov != OV_SETTING && U.ov_from != OV_SETTING)
        return;
    garage_build b;
    build_now(&b);
    const float px0 = s_panel_x, px1 = s_W - 72, py0 = 226, py1 = 860;
    mt_push("setting", MT_PANEL, U.ov == OV_SETTING ? s_ov_word[OV_SETTING] : NULL, 0, MT_IF(U.ov == OV_SETTING, MT_OPEN));
    panel_ground(px0, py0, px1, py1, OV_SETTING, now);
    /* the machine select's panel at the game's own size (sel_static_disp .rodata 0x8A5C, one player: the curve 230 x 143
     * of the 640 x 480 screen, the bar under it as wide; here at 1080/480): the game's speed curve (garage_curve:
     * fn_1_139440's 76 strips, h * speed / 6) in the panel's shimmer, its bar and knob, the two words at the bar's ends */
    const float gw = 230.0f * 2.25f, gh = 143.0f * 2.25f;
    const float x0 = (px0 + px1) / 2 - gw / 2, x1 = x0 + gw, yb = py0 + 160 + gh, yt = yb - gh, y = yb + 14;
    static float from = -1, to = -1;
    static double at;
    const float was = to < 0 ? (float)b.setting : from + (to - from) * ease((float)((now - at) / 0.12));
    if (to != (float)b.setting)
        from = to < 0 ? (float)b.setting : was, to = (float)b.setting, at = now;
    const float shown = from + (to - from) * ease((float)((now - at) / 0.12));
    const float k = x0 + gw * shown / 100.0f;
    static garage_build cb;
    static int cv_at = -1, cv_ok;
    static float cv[GARAGE_CURVE_N];
    const int sv = (int)(shown + 0.5f);
    if (sv != cv_at || memcmp(&cb, &b, sizeof b))
        cb = b, cv_at = sv, cv_ok = garage_curve(&b, sv, cv) == 0;
    group(x0, row_fold(OV_SETTING, now, 1), 1);
    tx(x0, yt - 10, MENU_DISPLAY, "BALANCE", 38, 0, WHITE);
    uint32_t cc[GARAGE_CURVE_N];
    if (cv_ok && garage_curve_colours((float)(now * 60.0), cc) == 0 && !menu_gx_mask_pass && s_f > 0.02f && s_a > 0.004f) {
        menu_gx_vert v[2 * GARAGE_CURVE_N];
        for (int n = 0; n < GARAGE_CURVE_N; n++) {
            const int i = n < GARAGE_CURVE_N - 1 ? n * 10 : 749;
            const float px = x0 + gw * (float)i / 750.0f, py = yb - gh * clamp01(cv[n]);
            v[2 * n] = (menu_gx_vert){FX(px), FY(yb), -0.5f, A(cc[n]), 0, 0};
            v[2 * n + 1] = (menu_gx_vert){FX(px), FY(py), -0.5f, A(cc[n]), 0, 0};
        }
        menu_gx_draw(MENU_GX_STRIP, v, 2 * GARAGE_CURVE_N, 0);
    }
    group(x0, row_fold(OV_SETTING, now, 2), 1);
    rrect(x0, y - 6, x1, y + 6, 6, 0x1B1D1BFFu);
    rrect(x0, y - 6, k, y + 6, 6, WHITE);
    tx(x0, y + 80, MENU_DISPLAY, "ACCELERATION", 36, 0, WHITE);
    tx(x1, y + 80, MENU_DISPLAY, "MAX SPEED", 36, 1, WHITE);
    char v[8];
    snprintf(v, sizeof v, "%d", b.setting);
    plate(k - 44, y, 88, 60, GREEN);
    tx(k, y, MENU_DISPLAY, v, 44, 2, BLACK);
    hit(IT_RAIL, x0 - 30, yt, x1 + 30, y + 40);
    GT_NODE("balance", MT_SLIDER, "BALANCE", IT_RAIL, MT_FOCUSED, v);   /* (its one control: the focus is on it) */
    mt_pop();
    U.rail[0] = FX(x0), U.rail[1] = FX(x1);
    group(0, 1, 1);
}
static void draw_emblem(double now)
{
    if (U.ov != OV_EMBLEM && U.ov_from != OV_EMBLEM)
        return;
    const float x1 = s_W - 72, x0 = gemb_panel_left(s_panel_x, x1), y0 = 226;   /* (DRAW's wider) */
    const float y1 = fmaxf(860, gemb_bottom(x0, y0 + 60, x1));   /* (the picker) */
    mt_push("emblem", MT_PANEL, U.ov == OV_EMBLEM ? gemb_title() : NULL, 0, MT_IF(U.ov == OV_EMBLEM, MT_OPEN));
    if (U.ov == OV_EMBLEM) {               /* the machine left of the panel: dragged, it turns (under the station's own:
                                            * PLACE's square drags the picture) */
        group(0, 1, 1);
        hit(IT_STAND, 120, 160, x0 - 40, 920);
        GT_NODE("stand", MT_IMAGE, NULL, IT_STAND, 0, NULL);   /* (the machine on the stand: dragged, it turns) */
    }
    panel_ground(x0, y0, x1, y1, OV_EMBLEM, now);
    gemb_draw(now, x0, y0 + 60, x1, y1, row_fold(OV_EMBLEM, now, 1));
    mt_pop();
    group(0, 1, 1);
}

/* ---- the Workshop: the builds list, the parts picker, the callouts on the opened machine ---- */
static const char *const s_kind[3] = {"BODY", "COCKPIT", "BOOSTER"};   /* (the pilot: a line of the headline) */
static void tag_at(const float at[2], float x0, float py, float w, int left, int open, const char *kind, const char *name, float fold)
{
    group(x0, 1, fold * fold);
    line(at[0], at[1], left ? x0 + w + 12 : x0 - 12, py + 2, 2.4f, WHITE);
    disc(at[0], at[1], 6, WHITE);
    group(x0, fold, 1);
    if (open)
        plate(x0 - 22, py + 20, w + 52, 112, WHITE);
    tx(x0, py, MENU_DISPLAY, kind, 34, 0, open ? BLACK : WHITE);
    tx(x0, py + 40, MENU_UI, name, 28, 0, open ? BLACK : DIM);
}
/* a callout: out from the machine's middle through its part (turned by `turn` radians), kept between the builds list
 * and the parts' grid */
static void tag_place(const float at[2], const float mid[2], float turn, float w, int open, const char *kind, const char *name, float fold)
{
    float dx = at[0] - mid[0], dy = at[1] - mid[1], l = sqrtf(dx * dx + dy * dy);
    if (l < 1)
        dx = 1, dy = 0, l = 1;
    dx /= l, dy /= l;
    const float c = cosf(turn), sn = sinf(turn), rx = dx * c - dy * sn, ry = dx * sn + dy * c;
    const float reach = fmaxf(l + 170, 240);
    float px = mid[0] + rx * reach, py = mid[1] + ry * reach * 0.85f;
    const int left = rx < 0;
    float x0 = left ? px - w - 20 : px + 20;
    py += ry < -0.45f ? -60 : ry > 0.45f ? 20 : -20;
    const float lo = 270, hi = U.parts.x - 60 - w;
    x0 = x0 < lo ? lo : x0 > hi ? hi : x0;
    py = py < 250 ? 250 : py > 880 ? 880 : py;
    tag_at(at, x0, py, w, left, open, kind, name, fold);
}
static void draw_tags(double now, const garage_build *b)
{
    float at[3][2];
    int ok[3];
    for (int k = 0; k < 3; k++) {
        float p[3];
        ok[k] = garage_part_anchor(k, p) && to_picture(p, at[k]);
    }
    float mid[2];
    const float o[3] = {0, 0, 0.5f};
    if (!to_picture(o, mid))
        return;
    static const char *const tag_key[3] = {"body", "cockpit", "booster"};
    mt_push("tags", MT_PANEL, NULL, 0, 0);   /* (the callouts: each part fitted, by its kind) */
    for (int k = 0; k < 3; k++) {
        if (!ok[k])
            continue;
        const int open = !U.list && U.parts.kind == k;
        const char *name = ppick_part_name(b->part[k]);
        const float w = fmaxf(tw(MENU_DISPLAY, s_kind[k], 34), tw(MENU_UI, name, 28));
        tag_place(at[k], mid, k == 0 ? 0.1f : 0, w, open, s_kind[k], name, room_fold(RM_WORKSHOP, now, 1 + k));
        GT_NODE(tag_key[k], MT_TEXT, s_kind[k], 0, MT_IF(open, MT_OPEN), name);
    }
    mt_pop();
}
/* the builds list's marks (owner 2026-11-16, no boxes): the focus a white outline round the build's own silhouette
 * (menu_gx_edge_*), easing in over Quick 120 ms; a build being moved the same in amber; the build in use a short green
 * bar at the row's left, quieter than the focus */
static menu_gx_edge s_list_edge[LIST_ROWS];
static int s_lfocus_was = -1;
static double s_lfocus_t;
static void draw_list(double now)
{
    const float x0 = 64, cw = 176, y0 = 228, rh = 92;
    const int n = list_count();
    garage_build e;
    build_now(&e);
    const int lfocus = U.list ? U.lcell : -1;
    if (lfocus != s_lfocus_was)
        s_lfocus_was = lfocus, s_lfocus_t = now;
    const float fk = ease(clamp01((float)(now - s_lfocus_t) / 0.12f));
    int edged = 0;
    mt_push("builds", MT_LIST, NULL, 0, MT_IF(U.list, MT_FOCUSED));   /* (the driver's tree: "+ NEW", then each saved
                                                                     * custom by its place in garage-builds.json) */
    mt_list(n, U.ltop);
    for (int r = 0; r < LIST_ROWS && U.ltop + r < n; r++) {
        int i = U.ltop + r;
        /* (a build picked up shows at the place it is moved to; the others close up round it) */
        if (U.moving) {
            if (i == U.move_to)
                i = U.moving;
            else if (U.moving < U.move_to && i >= U.moving && i < U.move_to)
                i = i + 1;
            else if (U.moving > U.move_to && i > U.move_to && i <= U.moving)
                i = i - 1;
        }
        const float y = y0 + (float)r * rh;
        group(x0, room_fold(RM_WORKSHOP, now, 1 + r), 1);
        const int focus = U.list && U.ltop + r == U.lcell;
        if (i == 0) {
            const uint32_t col = focus ? GREEN : WHITE;
            tx(x0 + 34, y + rh / 2, MENU_DISPLAY, "+ NEW", 40, 0, col);
        } else {
            const char *label = NULL;
            const garage_build *b = mpick_custom(i - 1, &label, NULL);
            double t0 = 0;
            const int im = b ? mpick_thumb(b, &t0) : 0;
            const float h = rh * 0.5f, cx = x0 + cw / 2, cy = y + rh / 2;
            if (im && !menu_gx_mask_pass) {
                static const float inner[4] = {2.0f / 128, 2.0f / 128, 126.0f / 128, 126.0f / 128};
                const float in = opt_reduced() ? 1.0f : clamp01((float)(now - t0) / 0.2f);
                const float ex0 = FX(cx - h * 1.2f), ey0 = FY(cy - h * 1.2f), ex1 = FX(cx + h * 1.2f), ey1 = FY(cy + h * 1.2f);
                const int moved = U.moving && i == U.moving;
                const float k = (moved ? 1.0f : focus ? fk : 0.0f) * in;
                uint32_t er[4];
                if (k > 0.004f && menu_gx_rect_exact(ex0 - 8, ey0 - 8, ex1 + 8, ey1 + 8, er) &&
                    menu_gx_edge_image(&s_list_edge[r], er, ex0, ey0, ex1, ey1, im, inner,
                                       ((uint32_t)im * 2654435761u ^ (uint32_t)(t0 * 1000.0)) ^ (uint32_t)now * 40503u, 0)) {
                    menu_gx_edge_lay(&s_list_edge[r], A((moved ? 0xFFB00000u : WHITE & 0xFFFFFF00u) | (uint32_t)(255 * k)));
                    edged |= 1 << r;
                }
                menu_gx_image_rect(ex0, ey0, ex1, ey1, im, inner, A(0xFFFFFF00u | (uint32_t)(255 * in)));
            }
            if (b && garage_same(b, &e))       /* the build in use: D's green, a short bar at the row's left */
                rrect(x0 - 18, y + rh / 2 - 20, x0 - 12, y + rh / 2 + 20, 3, GREEN);
        }
        hit(IT_LIST + r, x0, y, x0 + cw, y + rh);
        if (MT_ON) {
            const char *label = NULL;
            int file = -1;
            const garage_build *b = i > 0 ? mpick_custom(i - 1, &label, &file) : NULL;
            GT_NODE(i == 0 ? "new" : mt_k("custom_%d", file), MT_ITEM, i == 0 ? "+ NEW" : label, IT_LIST + r,
                    MT_IF(focus, MT_FOCUSED) | MT_IF(b && garage_same(b, &e), MT_SELECTED) |
                        MT_IF(U.moving && i == U.moving, MT_BUSY), NULL);
        }
    }
    mt_pop();
    for (int r = 0; r < LIST_ROWS && !menu_gx_mask_pass; r++)   /* (an outline no row shows now: let go) */
        if (!(edged >> r & 1) && s_list_edge[r].mask)
            menu_gx_edge_free(&s_list_edge[r]);
    if (U.list && U.lcell > 0) {             /* the focused build's name under the list */
        const char *label = NULL;
        mpick_custom((U.moving ? U.moving : U.lcell) - 1, &label, NULL);
        char up[72];
        upper(up, label ? label : "", sizeof up);
        group(x0, 1, 1);
        tx(x0, y0 + LIST_ROWS * rh + 30, MENU_UI, up, 28, 0, DIM);
    }
}
static void draw_workshop(double now)
{
    if (U.room != RM_WORKSHOP && U.from != RM_WORKSHOP)
        return;
    garage_build b;
    build_now(&b);
    draw_list(now);
    const float f = room_fold(RM_WORKSHOP, now, 0);
    if (!b.custom) {                        /* (only on the way out: the stock machine chosen again, nothing done; the
                                             * Workshop holds customs only, swing puts one on the stand) */
        if (U.last_custom_ok)
            ppick_draw(&U.parts, &U.last_custom, now, f, U.list ? 0.55f : 1.0f);
        return;
    }
    if (U.room == RM_WORKSHOP && V.on) {   /* the opened machine's own room: dragged, it turns (under the callouts) */
        group(0, 1, 1);
        hit(IT_STAND, 270, 250, U.parts.x - 60, 880);
        GT_NODE("stand", MT_IMAGE, NULL, IT_STAND, 0, NULL);
    }
    draw_tags(now, U.previewed ? &U.pview : &b);
    ppick_draw(&U.parts, &b, now, f, U.list ? 0.55f : 1.0f);
}

void gui_thumbs(double now)
{
    const int kind = U.room == RM_WORKSHOP && U.parts.kind < 3 ? U.parts.kind : -1;
    mpick_thumbs(now, kind);
}

#include "menu_garage_shop.inc"

void gui_draw(double now, float appear, const mtx34 *cam, float shift, float aspect, uint32_t picture_width, float room)
{
    s_cam = *cam, s_shift = shift, s_aspect = aspect > 0.5f ? aspect : 16.0f / 9.0f, s_appear = appear, s_room = room;
    if (room > 0)
        garage_parts_measure();            /* (the stand's parts' boxes, once a part: the opened machine's view; before
                                            * the flat drawing's frame is set, as its own drawing is the game's) */
    m2_frame(s_aspect, picture_width);
    mui_frame(s_aspect, picture_width);                /* (the glyphs' frame: menu_glyph.h) */
    layout(0);
    group(0, 1, 1);
    draw_showroom(now);
    draw_workshop(now);
    draw_paint(now);
    draw_setting(now);
    draw_emblem(now);
    draw_shop(now);
    draw_headline();
    draw_controls();
    draw_rooms(now);
    group(0, 1, 1);
}

/* ==== the 2D helpers for the other flat pages (menu_2d.h: Options, the pickers) ==== */
float m2_frame(float aspect, uint32_t picture_width)
{
    s_W = 1080.0f * (aspect > 0.5f ? aspect : 16.0f / 9.0f);
    s_ux = (float)menu_gx_efb_width() / s_W, s_uy = (float)menu_gx_efb_height() / 1080.0f;
    const float across = picture_width ? (float)picture_width : (float)menu_gx_efb_width() * 2.0f;
    s_pxh = across / s_W;
    menu_gx_2d();
    group(0, 1, 1);
    return s_W;
}
void m2_group(float x0, float f, float a) { group(x0, f, a); }
float m2_width(void) { return s_W; }
float m2_tw(int face, const char *s, float size) { return tw(face, s, size); }
void m2_tx(float x, float y, int face, const char *s, float size, int align, uint32_t rgba)
{
    /* tx draws 96 glyphs at most: a longer text in pieces cut at spaces, each placed after the one before */
    if (!s || strlen(s) <= 90) {
        tx(x, y, face, s, size, align, rgba);
        return;
    }
    const float w = tw(face, s, size);
    float x0 = align == 1 ? x - w : align == 2 ? x - w / 2 : x;
    char piece[96];
    while (*s) {
        size_t n = strlen(s);
        if (n > 80) {
            n = 80;
            while (n > 1 && s[n] != ' ')
                n--;
            if (n <= 1)
                n = 80;
        }
        memcpy(piece, s, n), piece[n] = 0;
        tx(x0, y, face, piece, size, 0, rgba);
        x0 += tw(face, piece, size);
        s += n;
    }
}
void m2_poly(const float (*p)[2], int n, uint32_t rgba) { poly(p, n, rgba); }
void m2_plate(float x, float y, float w, float h, uint32_t rgba) { plate(x, y, w, h, rgba); }
void m2_disc(float cx, float cy, float r, uint32_t rgba) { disc(cx, cy, r, rgba); }
void m2_rrect(float x0, float y0, float x1, float y1, float r, uint32_t rgba) { rrect(x0, y0, x1, y1, r, rgba); }
void m2_ring(float x0, float y0, float x1, float y1, float r, float w, uint32_t rgba) { ring(x0, y0, x1, y1, r, w, rgba); }
void m2_line(float x0, float y0, float x1, float y1, float w, uint32_t rgba) { line(x0, y0, x1, y1, w, rgba); }
void m2_hit(int id, float x0, float y0, float x1, float y1) { hit(id, x0, y0, x1, y1); }
void m2_tree_rect(float x0, float y0, float x1, float y1)
{
    if (MT_ON)
        mt_rect_(FX(x0), FY(y0), FX(x1), FY(y1));
}
/* the look of hit region id, named just before (menu_gx_hit_look): D's leaning plate as m2_plate draws it, or a
 * round-cornered box (r in 1080ths) */
void m2_hit_look_plate(int id, float x, float y, float w, float h)
{
    const float d = h * MT.plate_lean;
    const float p[4][2] = {{FX(x - d / 2), FY(y + h / 2)}, {FX(x + w - d / 2), FY(y + h / 2)},
                           {FX(x + w + d / 2), FY(y - h / 2)}, {FX(x + d / 2), FY(y - h / 2)}};
    menu_gx_hit_look(id, p, 0);
}
void m2_hit_look_rrect(int id, float x0, float y0, float x1, float y1, float r)
{
    const float p[4][2] = {{FX(x0), FY(y0)}, {FX(x1), FY(y0)}, {FX(x1), FY(y1)}, {FX(x0), FY(y1)}};
    menu_gx_hit_look(id, p, r * s_uy);
}
/* (the squares as one quad of an 8 x 8 image, the odd ones opaque: before, each square was a rounded rectangle of 40
 * points and its smoothed rim, two draws; the emblem station's PICK drew 576 of them a frame, 7 ms of the menu's time) */
void m2_checker(float x0, float y0, float x1, float y1, int n, uint32_t odd, uint32_t even)
{
    if (menu_gx_mask_pass || s_f < 0.02f || s_a <= 0.004f || n < 1 || n > 8)
        return;
    if (even & 0xFFu) {
        const uint32_t c = A(even), c4[4] = {c, c, c, c};
        menu_gx_rect4(FX(x0), FY(y0), FX(x1), FY(y1), c4, 1);
    }
    static menu_gx_image board;
    if (!board && (board = menu_gx_image_new(8, 8, MENU_GX_RGBA8, MENU_GX_NEAREST))) {
        uint8_t px[8 * 8 * 4];
        for (int k = 0; k < 64; k++)
            px[4 * k] = px[4 * k + 1] = px[4 * k + 2] = 0xFF, px[4 * k + 3] = (k % 8 + k / 8) & 1 ? 0xFF : 0;
        menu_gx_image_write(board, 0, 0, 8, 8, px, 8 * 4);
    }
    const float uv[4] = {0, 0, (float)n / 8, (float)n / 8};
    if (board && (odd & 0xFFu))
        menu_gx_image_rect(FX(x0), FY(y0), FX(x1), FY(y1), board, uv, A(odd));
}
float m2_x_efb(float x) { return FX(x); }
float m2_y_efb(float y) { return FY(y); }
