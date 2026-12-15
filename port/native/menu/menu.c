/* menu.c: the start menu's pages, its motion and its camera (README.md). The geometry and the timeline are the
 * approved prototype's (scratchpad blender/startmenu.py and menu_anim.py, Blender units, Z up): each page stands in
 * the frame of the camera that shows it (its anchor), the camera is placed in the followed machine's frame, and the
 * only thing that moves between pages is the camera (an orbit round the machine).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "sim_image.h"
#include "sim_inst.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_follow.h"
#include "menu_camplan.h"
#include "gfx.h"
#include "menu_garage.h"
#include "menu_emblem_import.h"
#include "menu_mpick.h"
#include "menu_progress.h"
#include "menu_timeattack.h"
#include "menu_grandprix.h"
#include "menu_gx.h"
#include "menu_trackmap.h"
#include "menu_lobby.h"
#include "sim_demo.h"
#include "menu_titleart.h"
#include "menu_ui.h"
#include "menu_setrow.h"
#include "menu_glyph.h"
#include "menu_online.h"
#include "menu_social.h"
#include "menu_2d.h"
#include "menu_confirm.h"
#include "menu_pause.h"
#include "menu_ctl.h"
#include "menu_replays.h"
#include "menu_create.h"
#include "menu_custom.h"
#include "menu_quick.h"
#include "menu_picker.h"
#include "menu_nowplaying.h"
#include "menu_told.h"
#include "menu_coursepick.h"
#include "menu_tree.h"

/* the developers' and tests' switches on per-frame paths, read once (getenv is the C runtime's lock and a scan of the
 * environment: waste-audit AUDIT.md #11) */
static const char *env_once(const char *name, int *looked, const char **value)
{
    if (!*looked)
        *value = getenv(name), *looked = 1;
    return *value;
}
static const char *menu_debug_env(void)
{
    static int l;
    static const char *v;
    return env_once("MENU_DEBUG", &l, &v);
}

#define DEG (3.14159265358979f / 180.0f)
/* the numbers below are menu_tune.c's (menu-tune.txt, the F1 panel); their defaults are the constants they were */
#define LEAN MT.lean              /* tan 12: the display face's lean */
#define PLATE_LEAN MT.plate_lean  /* tan 15: Controls/Plate's */
#define IDLE_SCALE MT.idle_scale  /* the size order: the hovered word whole, the others this much (0.8) */
#define TAN_HALF_HFOV MT.tan_half_hfov   /* the prototype's 35 mm lens on a 36 mm sensor (18 / 35) */

/* Direction D's motion (Theme.axaml MOTION; menu_anim.py's timeline), seconds */
#define T_HOVER MT.t_hover        /* 0.120 */
#define T_PRESS MT.t_press        /* 0.200 */
#define T_ENTER MT.t_enter        /* 0.100: the press to the page's change */
#define T_STAGGER MT.t_stagger    /* 0.020 */
#define T_SHUT MT.t_shut          /* 0.150: a row folds shut */
#define T_GONE MT.t_gone          /* 0.0667: ... and is gone this far into its fold */
#define T_OPEN MT.t_open          /* 0.200: a row swings open */
#define T_ORBIT_AT MT.t_orbit_at  /* 0.100 */
#define T_ORBIT MT.t_orbit        /* 0.500 */
#define T_OPEN_AT MT.t_open_at    /* 0.200 */
#define T_TITLE_IN MT.t_title_in  /* 0.4333 */
#define T_TITLE MT.t_title        /* 0.320 */

/* ---- 3x4 matrices ---- */
void m34_identity(mtx34 *o)
{
    memset(o, 0, sizeof *o);
    o->m[0][0] = o->m[1][1] = o->m[2][2] = 1;
}
void m34_mul(mtx34 *o, const mtx34 *a, const mtx34 *b)
{
    mtx34 r;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++) {
            float v = j == 3 ? a->m[i][3] : 0;
            for (int k = 0; k < 3; k++)
                v += a->m[i][k] * b->m[k][j];
            r.m[i][j] = v;
        }
    *o = r;
}
void m34_translate(mtx34 *o, float x, float y, float z)
{
    m34_identity(o);
    o->m[0][3] = x, o->m[1][3] = y, o->m[2][3] = z;
}
void m34_scale(mtx34 *o, float x, float y, float z)
{
    m34_identity(o);
    o->m[0][0] = x, o->m[1][1] = y, o->m[2][2] = z;
}
void m34_rot(mtx34 *o, char axis, float degrees)
{
    const float c = cosf(degrees * DEG), s = sinf(degrees * DEG);
    m34_identity(o);
    if (axis == 'x')
        o->m[1][1] = c, o->m[1][2] = -s, o->m[2][1] = s, o->m[2][2] = c;
    else if (axis == 'y')
        o->m[0][0] = c, o->m[0][2] = s, o->m[2][0] = -s, o->m[2][2] = c;
    else
        o->m[0][0] = c, o->m[0][1] = -s, o->m[1][0] = s, o->m[1][1] = c;
}
void m34_rigid_inverse(mtx34 *o, const mtx34 *a)
{
    mtx34 r;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r.m[i][j] = a->m[j][i];
    for (int i = 0; i < 3; i++)
        r.m[i][3] = -(r.m[i][0] * a->m[0][3] + r.m[i][1] * a->m[1][3] + r.m[i][2] * a->m[2][3]);
    *o = r;
}
void m34_apply(const mtx34 *a, const float in[3], float out[3])
{
    float r[3];
    for (int i = 0; i < 3; i++)
        r[i] = a->m[i][0] * in[0] + a->m[i][1] * in[1] + a->m[i][2] * in[2] + a->m[i][3];
    memcpy(out, r, sizeof r);
}
static void mul_into(mtx34 *o, const mtx34 *b)
{
    m34_mul(o, o, b);
}
static void then_translate(mtx34 *o, float x, float y, float z)
{
    mtx34 t;
    m34_translate(&t, x, y, z);
    mul_into(o, &t);
}
static void then_rot(mtx34 *o, char axis, float deg)
{
    mtx34 t;
    m34_rot(&t, axis, deg);
    mul_into(o, &t);
}
static void then_scale(mtx34 *o, float s)
{
    mtx34 t;
    m34_scale(&t, s, s, s);
    mul_into(o, &t);
}

static void v3_sub(const float a[3], const float b[3], float o[3]) { o[0] = a[0] - b[0], o[1] = a[1] - b[1], o[2] = a[2] - b[2]; }
static void v3_cross(const float a[3], const float b[3], float o[3])
{
    const float r[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    memcpy(o, r, sizeof r);
}
static float v3_dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void v3_norm(float a[3])
{
    const float l = sqrtf(v3_dot(a, a));
    if (l > 1e-12f)
        a[0] /= l, a[1] /= l, a[2] /= l;
}

/* a camera at `loc` looking at `look`, the world's up Z (Blender's track: -Z to the target, Y up): its frame as a
 * 3x4 (columns right, up, back, position), the same rows the game's lookAt fn_8006F1F0 builds */
static void camera_frame(const float loc[3], const float look[3], const float up_world[3], mtx34 *o)
{
    float z[3], x[3], y[3];
    v3_sub(loc, look, z);
    v3_norm(z);
    v3_cross(up_world, z, x);
    v3_norm(x);
    v3_cross(z, x, y);
    for (int i = 0; i < 3; i++)
        o->m[i][0] = x[i], o->m[i][1] = y[i], o->m[i][2] = z[i], o->m[i][3] = loc[i];
}

/* ---- easing ---- */
static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float bezier(float x, float p1x, float p1y, float p2x, float p2y)
{
    if (x <= 0)
        return 0;
    if (x >= 1)
        return 1;
    float t = x;
    for (int i = 0; i < 14; i++) {
        const float bx = 3 * (1 - t) * (1 - t) * t * p1x + 3 * (1 - t) * t * t * p2x + t * t * t;
        const float dx = 3 * (1 - t) * (1 - t) * p1x + 6 * (1 - t) * t * (p2x - p1x) + 3 * t * t * (1 - p2x);
        if (fabsf(dx) < 1e-7f)
            break;
        t = t - (bx - x) / dx;
        t = clamp01(t);
    }
    return 3 * (1 - t) * (1 - t) * t * p1y + 3 * (1 - t) * t * t * p2y + t * t * t;
}
static float ease_d(float x) { return bezier(x, MT.ease_d[0], MT.ease_d[1], MT.ease_d[2], MT.ease_d[3]); }   /* D's EaseOut (.2,.8,.2,1) */
static float ease_orbit(float x) { return bezier(x, MT.ease_orbit[0], MT.ease_orbit[1], MT.ease_orbit[2], MT.ease_orbit[3]); }   /* in and out (.5,0,.2,1) */
static float ease_in(float x) { return powf(clamp01(x), MT.ease_in_pow); }   /* what leaves (2.4) */
static float spring(float x)                                                       /* a press and its release */
{
    if (x <= 0 || x >= 1)
        return 1;
    if (x < MT.sp_t1)                                                              /* 0.25 */
        return 1 - MT.sp_dip * ease_d(x / MT.sp_t1);                               /* 0.06 */
    if (x < MT.sp_t2)                                                              /* 0.6 */
        return MT.sp_low + MT.sp_rise * ease_d((x - MT.sp_t1) / MT.sp_len2);       /* 0.94 0.09 0.35 */
    return MT.sp_high - MT.sp_fall * ease_d((x - MT.sp_t2) / MT.sp_len3);         /* 1.03 0.03 0.4 */
}
static uint32_t mix_rgba(uint32_t a, uint32_t b, float t)
{
    uint32_t o = 0;
    for (int s = 0; s < 32; s += 8) {
        const float x = (float)((a >> s) & 0xFF), y = (float)((b >> s) & 0xFF);
        o |= (uint32_t)(x + (y - x) * t + 0.5f) << s;
    }
    return o;
}

/* ---- the pages (startmenu.py, menu_anim.py) ---- */
typedef struct {
    const char *word, *desc;
} row_t;
#define ROWS_MAX 8                    /* the most rows a page has (the main page's seven: PRACTICE .. OPTIONS, EXIT) */
typedef struct {
    const char *title;
    float title_size, title_at[3], title_yaw, title_scale;
    float cam[3], look[3], shift;
    float menu_at[3], menu_yaw, menu_scale;
    int rows;
    row_t row[ROWS_MAX];
    float gap;
    float word_size, word_u, word_dz;
    float desc_size, desc_u, desc_dz;
    uint32_t word_idle;
    float plate_h, plate_extra;
    float follow;                     /* the camera's follow: 1 smoothed (the menus over the race), 0 rigid to the
                                       * machine's drawn frame (a Garage page: the background is the machine's own) */
    int parent;                       /* the page this one opens from (-1: none); its chosen word stays as the anchor */
    float anchor_at[3], anchor_yaw, anchor_scale;   /* the anchor's place in this page's camera frame */
    int rows_low;                     /* rows hung under the list's middle: the main page's EXIT, below the five that
                                       * stood there before it (SOLO's place, the Solo anchor's, unchanged) */
} page_t;

/* PAGE_DRIVE (section "Driving the demo"): no page of words; the player drives the followed seat under the game's own
 * race camera, the HUD shown; the flights to and from it are the title's (title_way) */
enum { PAGE_MAIN, PAGE_SOLO, PAGE_GARAGE, PAGE_PARTS, PAGE_RACE, PAGE_AFTER, PAGE_OPTIONS, PAGE_TITLE, PAGE_DRIVE,
       PAGE_ONLINE, PAGE_QUICK, PAGE_LOBBY, PAGE_PRACTICE, PAGE_REPLAYS, PAGE_CUSTOM, PAGE_CREATE, PAGE_MODS, PAGE_BALANCE,
       PAGE_TIMEATTACK, PAGE_GRANDPRIX, PAGES };
/* the pages' ids in the driver's tree (menu_tree.h; PROTOCOL.md "The tree"): the tree's `page` and each page's
 * container. Stable words, never a label: a test waits on {"page":"options"} */
static const char *const s_page_key[PAGES] = {
    [PAGE_MAIN] = "main", [PAGE_SOLO] = "solo", [PAGE_GARAGE] = "garage", [PAGE_PARTS] = "parts", [PAGE_RACE] = "race",
    [PAGE_AFTER] = "after", [PAGE_OPTIONS] = "options", [PAGE_TITLE] = "title", [PAGE_DRIVE] = "drive",
    [PAGE_ONLINE] = "online", [PAGE_QUICK] = "quick", [PAGE_LOBBY] = "lobby", [PAGE_PRACTICE] = "practice",
    [PAGE_REPLAYS] = "replays", [PAGE_CUSTOM] = "custom", [PAGE_CREATE] = "create", [PAGE_MODS] = "mods",
    [PAGE_BALANCE] = "balance", [PAGE_TIMEATTACK] = "timeattack", [PAGE_GRANDPRIX] = "grandprix"};
int menu_tv;
const char *menu_page_key(int pg) { return pg >= 0 && pg < PAGES ? s_page_key[pg] : "none"; }
/* the main page's X Drive hint: its hit region is the title view's row 7 (HIT_ROW: the title takes no row hits; the
 * main page's own 0..6 are its seven rows) */
#define HINT_DRIVE (PAGE_TITLE * 8 + 7)
#define HINT_PICKER (PAGE_TITLE * 8 + 6)  /* ... and its Y hint, the demo picker's (menu_picker.c): the title's row 6 */
#define HINT_COURSE (PAGE_TITLE * 8 + 5)  /* ... and its D-pad Course hint (section "The D-pad's course"): row 5 */
#define ITEM_PLAYING (MNP_HIT - 0x100)   /* Now playing's item on the main page (its hit id less HIT_ROW0) */
static int s_np_over;  /* the pointer is on it (menu_pointer_at) */
/* CREATE's flat pages (menu_create.c): MODS and BALANCE, as Practice's under SOLO */
static int create_flat(int pg) { return pg == PAGE_MODS ? MC_PAGE_MODS : pg == PAGE_BALANCE ? MC_PAGE_BALANCE : -1; }
static char s_create_desc[2][32];   /* CREATE's rows' values (mc_row_value) */
/* the main page's Stats control (menu.h menu_stats_value; draw_main_hints): its pointer item (past the page's eight row
 * ids) and its hit region (README.md "Pointer item ranges": 0x5800) */
#define ITEM_STATS 8
#define HIT_STATS 0x5800
/* Classic (below, "Classic"): its pointer item and hit region (README.md "Pointer item ranges": 0x5801) */
#define ITEM_CLASSIC 9
#define HIT_CLASSIC 0x5801
const char *(*menu_stats_value)(void);
void (*menu_stats_step)(int dir);
void (*menu_stats_scan)(void);
static float s_stats_margin;       /* the hints' right-hand margin (the picture's width less 52): the line's limit */
static const char *stats_now(void)
{
    const char *v = menu_stats_value ? menu_stats_value() : 0;
    return v && v[0] ? v : 0;
}
/* the online pages (menu_online.c; README.md "Online: Join, the lobby and chat"): ONLINE and Quick Play are rows as
 * Solo's (their words and values menu_online.c's, each update), the lobby's page draws its own (the roster and the
 * title group in planes of the camera's frame) */
static const char *s_online_desc[2];
static int online_page(int pg) { return pg == PAGE_ONLINE || pg == PAGE_QUICK || pg == PAGE_LOBBY; }
/* Quick Play's flat page (menu_quick.c) */
static int quick_flat(int pg) { return pg == PAGE_QUICK; }
/* Solo's 3D pages: their control line at the bottom right as the Online pages' (A Choose, B Back) */
static int solo_page(int pg) { return pg == PAGE_SOLO || pg == PAGE_RACE || pg == PAGE_TIMEATTACK || pg == PAGE_GRANDPRIX; }
static int s_lobby_custom;   /* the lobby's page is a custom lobby's (menu_custom.c): its leave goes back to the browser */
/* the pages Social opens over (and its corner mark shows on): the main page and the pages under it over the race;
 * never the title view (the original game's look) or driving the demo, nor the Garage's and Options' own flat pages */
static int chat_page(int pg)
{
    return pg != PAGE_TITLE && pg != PAGE_DRIVE && pg != PAGE_GARAGE && pg != PAGE_PARTS && pg != PAGE_OPTIONS &&
           pg != PAGE_PRACTICE && pg != PAGE_REPLAYS && pg != PAGE_CUSTOM && create_flat(pg) < 0;
}
/* Options: flat pages of their own (menu_options.c), as the Garage's stations; the page here is their camera and the
 * anchor's way in and out */
/* the Garage's rows' values (menu_garage.c's words, refreshed each update) */
static char s_gv[2][5][64];
/* Solo -> RACE (M0, a placeholder page as the Garage's rows): the course, the machine (the Garage's build), the laps
 * and the CPUs' level (M1: the launcher's rules, Online.Protocol HostRules Laps and CpuLevel), START */
static char s_rv[5][64];
/* after a race from the menu (M1): the game's own practice menu after the results offers Retry, Select Course and
 * Quit; here RETRY (the course again), NEXT COURSE (the next of the RACE page's), MAIN MENU, each a new race set up as
 * the first (the hand-back of M0) */
static char s_av[2][64];
/* The main page's first row (owner 2026-11-18: "I think for now we get rid of SOLO, and just replace it with PRACTICE.
 * RACE goes away too because PRACTICE can simply use it"): PRACTICE, opening the Practice page itself; back from it,
 * and from a practice race's page, is the main page. MAIN_SOLO 1 brings SOLO back as the first row (the Solo page, its
 * rows and RACE are all kept, unreachable while it is 0) */
#define MAIN_SOLO 0
#define PRACTICE_FROM (MAIN_SOLO ? PAGE_SOLO : PAGE_MAIN)   /* the page Practice and a race's page after open from */
/* Solo's rows. Every row the page has is in s_solo_all; the page shows the ones in s_solo_rows, in that order (owner
 * 2026-11-18: "most of these single player modes, for now lets just hide them"). A hidden mode keeps all its code and
 * pages: put its id back in s_solo_rows and it is on the page again. Code names a Solo row by its id (solo_id,
 * solo_row), never by its place */
enum { SOLO_RACE, SOLO_GRANDPRIX, SOLO_STORY, SOLO_TIMEATTACK, SOLO_PRACTICE, SOLO_IDS };
static const row_t s_solo_all[SOLO_IDS] = {
    [SOLO_RACE] = {"RACE", "One race against 29 CPUs, any course"},
    [SOLO_GRANDPRIX] = {"GRAND PRIX", "Five cups of five races against 29 CPUs"},
    [SOLO_STORY] = {"STORY", "Not built yet"},   /* (dimmed; its line once built: "Nine chapters, three difficulties") */
    [SOLO_TIMEATTACK] = {"TIME ATTACK", "Three laps against your best ghost"},
    [SOLO_PRACTICE] = {"PRACTICE", "Any course, any machine, rewind at will"},
};
static const int s_solo_rows[] = {SOLO_RACE, SOLO_PRACTICE};
enum { SOLO_SHOWN = (int)(sizeof s_solo_rows / sizeof s_solo_rows[0]) };
/* the id of the Solo page's row at place i (-1: none) */
static int solo_id(int i) { return i >= 0 && i < SOLO_SHOWN ? s_solo_rows[i] : -1; }
/* the place of a Solo row (-1: hidden) */
static int solo_row(int id)
{
    for (int i = 0; i < SOLO_SHOWN; i++)
        if (s_solo_rows[i] == id)
            return i;
    return -1;
}
/* a 3D page's row in the driver's tree: its key (the row's enum name, never its word), e.g. main/online */
static const char *row_key(int pg, int i)
{
    static const char *const solo[SOLO_IDS] = {"race", "grandprix", "story", "timeattack", "practice"};
    static const char *const keys[PAGES][ROWS_MAX] = {
        [PAGE_MAIN] = {MAIN_SOLO ? "solo" : "practice", "online", "garage", "create", "replays", "options", "exit"},
        [PAGE_GARAGE] = {"machine", "colour", "parts", "setting", "save"},
        [PAGE_PARTS] = {"body", "cockpit", "booster", "pilot"},
        [PAGE_RACE] = {"course", "machine", "laps", "cpu_level", "start"},
        [PAGE_AFTER] = {"retry", "next_course", "main_menu"},
        [PAGE_ONLINE] = {"quick_play", "custom_lobbies"},
        [PAGE_CREATE] = {"mods", "balance"},
        [PAGE_TIMEATTACK] = {"course", "machine", "ghost", "export_ghost", "start"},
        [PAGE_GRANDPRIX] = {"cup", "class", "machine", "start"}};
    if (pg == PAGE_SOLO)
        return solo_id(i) >= 0 ? solo[solo_id(i)] : "none";
    const char *k = pg >= 0 && pg < PAGES && i >= 0 && i < ROWS_MAX ? keys[pg][i] : 0;
    return k ? k : "none";
}
/* the place the page's cursor rests on: RACE's (the most played; the start check's script opens it with A) */
static int solo_rest(void) { return solo_row(SOLO_RACE) >= 0 ? solo_row(SOLO_RACE) : 0; }
static page_t s_pages[PAGES] = {   /* (tuned: menu_tune_pages) */
    {"PICONET", 0.66f, {0.71f, 0.69f, -3.0f}, -32, 0.54f,   /* the title in the top right, off the machine */
     {6.55f, -5.78f, 1.4f}, {0, 0, 0.7f}, -0.24f,
     {-1.82f, 0.03f, -2.5f}, 50, 0.225f,
     7, {{MAIN_SOLO ? "SOLO" : "PRACTICE", 0}, {"ONLINE", 0}, {"GARAGE", 0}, {"CREATE", 0}, {"REPLAYS", 0},
         {"OPTIONS", 0}, {"EXIT", 0}}, 0.76f,
     0.46f, 0.34f, -0.012f, 0, 0, 0, MENU_DIM, 0.66f, 0.84f,
     1, -1, {0, 0, 0}, 0, 0, 2},   /* (seven rows 0.76 apart, rows_low 2, as before F-ZERO GX was a row: the game as it
                                    * shipped is CLASSIC, the item to the side, below "Classic") */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,   /* no title: the anchor (SOLO, kept on the left) says where */
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,   /* the rows to the anchor's right, the first just under its line: far
                                               * enough that the plate, swinging in with the orbit from the lower
                                               * left, never passes under SOLO (it did at -1.564 -0.06, 3 frames) */
     0, {{0, 0}},   /* (the rows: s_solo_rows below, laid in at menu_init) */
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_MAIN, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* the Garage (menu_garage.c): its camera the garage pose, high and three-quarter from the front, the stand's
     * machine to the right; the rows the build's, each with its value under it; no follow: the background is the
     * machine's own */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {7.9f, -8.5f, 6.4f}, {0, 0, 0.25f}, -0.25f,
     {-1.564f, -0.06f, -2.698f}, 48, 0.22f,
     5,
     {{"MACHINE", s_gv[0][0]}, {"COLOUR", s_gv[0][1]}, {"PARTS", s_gv[0][2]}, {"SETTING", s_gv[0][3]}, {"SAVE", s_gv[0][4]}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     0, PAGE_MAIN, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* the parts of a custom machine, from the Garage's PARTS: the same camera */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {7.9f, -8.5f, 6.4f}, {0, 0, 0.25f}, -0.25f,
     {-1.564f, -0.06f, -2.698f}, 48, 0.22f,
     4,
     {{"BODY", s_gv[1][0]}, {"COCKPIT", s_gv[1][1]}, {"BOOSTER", s_gv[1][2]}, {"PILOT", s_gv[1][3]}, {0, 0}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     0, PAGE_GARAGE, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* Solo -> RACE: Solo's camera, the rows with their values (the course and the machine step left and right) */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     5,
     {{"COURSE", s_rv[0]}, {"MACHINE", s_rv[1]}, {"LAPS", s_rv[2]}, {"CPU LEVEL", s_rv[3]}, {"START", s_rv[4]}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_SOLO, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* after a race from the menu: the RACE page's camera and look, the choices of the game's results flow */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     3,
     {{"RETRY", s_av[0]}, {"NEXT COURSE", s_av[1]}, {"MAIN MENU", 0}, {0, 0}, {0, 0}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PRACTICE_FROM, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* OPTIONS (menu_options.c draws it): Solo's camera and look; no rows of this kind */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     0,
     {{"", 0}},   /* (a word for hover_now's width, as the title view's) */
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_MAIN, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* the title view (section "The title screen"): no rows, no camera of its own (the game's TV camera shows the race;
     * the flights to and from the main page land on and leave from the main page's camera); its logo and prompt are
     * drawn by draw_title */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {6.55f, -5.78f, 1.4f}, {0, 0, 0.7f}, -0.24f,
     {-1.82f, 0.03f, -2.5f}, 50, 0.225f,
     0, {{"", 0}}, 0.76f,
     0.46f, 0.34f, -0.012f, 0, 0, 0, MENU_DIM, 0.66f, 0.84f,
     1, -1, {0, 0, 0}, 0, 0},
    /* driving the demo (section "Driving the demo"): as the title view, no rows and no camera of its own (the game's
     * race camera on the followed seat; the flights land on and leave from the main page's camera) */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {6.55f, -5.78f, 1.4f}, {0, 0, 0.7f}, -0.24f,
     {-1.82f, 0.03f, -2.5f}, 50, 0.225f,
     0, {{"", 0}}, 0.76f,
     0.46f, 0.34f, -0.012f, 0, 0, 0, MENU_DIM, 0.66f, 0.84f,
     1, -1, {0, 0, 0}, 0, 0},
    /* ONLINE (the design's 01): Solo's camera, look and rows; the anchor ONLINE kept on the left */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     2,
     {{"QUICK PLAY", ""}, {"CUSTOM LOBBIES", ""}, {0, 0}, {0, 0}, {0, 0}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_MAIN, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* QUICK PLAY (the design's 02, the still B2-a): the camera behind the machine, far and over it, looking above it,
     * so the machine stands in the free space under the table, right of the hero card, about the still's size. From in
     * front of it (until 2026-11-20) the machine stood behind the table and showed through it (the owner's red build) */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {0, 15.5f, 2.6f}, {0, 0, 3.5f}, 0,
     {-1.40f, -0.04f, -2.698f}, 48, 0.22f,
     0,
     {{"", 0}},   /* (a word for hover_now's width: the flat page draws its own) */
     1.22f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_ONLINE, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* the lobby's page (A1): the main page's camera (the race beside the machine followed); no rows of this kind: the
     * roster, the title group and the actions are menu_online.c's, in planes of this camera's frame */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {6.55f, -5.78f, 1.4f}, {0, 0, 0.7f}, -0.24f,
     {-1.82f, 0.03f, -2.5f}, 50, 0.225f,
     0, {{"", 0}}, 0.76f,
     0.46f, 0.34f, -0.012f, 0, 0, 0, MENU_DIM, 0.66f, 0.84f,
     1, -1, {0, 0, 0}, 0, 0},
    /* PRACTICE (menu_practice.c draws it, as Options'): Solo's camera and look; Solo's PRACTICE its anchor, gliding to
     * the stations' place (practice_rest_anchor) */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     0,
     {{"", 0}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PRACTICE_FROM, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* REPLAYS (menu_replays.c draws it): Options' camera and look; no rows of this kind */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     0,
     {{"", 0}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_MAIN, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* CUSTOM LOBBIES (menu_custom.c draws it): Replays' camera and look; Online's CUSTOM LOBBIES its anchor, gliding to
     * the stations' place (custom_rest_anchor) */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     0,
     {{"", 0}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_ONLINE, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* CREATE (README.md "Create"): Solo's camera, look and rows; the anchor CREATE kept on the left; a row's second
     * line its value (MODS: how many are on) */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     2,
     {{"MODS", s_create_desc[0]}, {"BALANCE", s_create_desc[1]}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_MAIN, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* MODS and BALANCE (menu_create.c draws them, as Practice's): CREATE's camera and look; CREATE's row their anchor,
     * gliding to the flat pages' place (create_rest_anchor) */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     0,
     {{"", 0}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_CREATE, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     0,
     {{"", 0}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_CREATE, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* Solo -> TIME ATTACK (menu_timeattack.c): RACE's camera and look, its rows' values that file's */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     5,
     {{"COURSE", mta_value[0]}, {"MACHINE", mta_value[1]}, {"GHOST", mta_value[2]}, {"EXPORT GHOST", mta_value[3]},
      {"START", mta_value[4]}, {0, 0}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_SOLO, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
    /* Solo -> GRAND PRIX (menu_grandprix.c): RACE's camera and look, its rows' values that file's */
    {0, 0.9f, {0.62f, 0.58f, -3.0f}, -30, 0.5f,
     {-0.8f, -7.4f, 0.72f}, {0, 0, 0.75f}, -0.25f,
     {-1.40f, -0.12f, -2.698f}, 48, 0.22f,
     4,
     {{"CUP", mgp_value[0]}, {"CLASS", mgp_value[1]}, {"MACHINE", mgp_value[2]}, {"START", mgp_value[3]}, {0, 0}},
     1.0f, 0.42f, 0.36f, 0.12f, 0.21f, 0.38f, -0.2f, MENU_WHITE, 0.9f, 0.86f,
     1, PAGE_SOLO, {-1.7242f, 0.3693f, -2.5195f}, 50, 0.225f},
};

/* ---- the title screen (README.md "The title screen"): the demo race under the game's own attract TV camera
 * (fn_1_5370(1, 0), the title's fn_8_784), the game's own logo and PRESS START (menu_titleart.c) and our keys line;
 * START flies the camera from the TV camera's
 * place into the player's machine and lands on the main page's camera, and the main page opens as the camera lands;
 * Back on the main page flies the other way and the TV camera takes over. Numbers tuned: title.* ---- */
static float s_title[15] = {
    1.0f,                          /* 0 the game's art: its size (1: the game's own, by the picture's height) */
    0.035f, 17, 0.72f,             /* 1 the keys line under PRESS START: its gap below it (a share of the picture's
                                      height), its capitals' height (pixels of a 1080-line picture), its strength */
    1.1f, 1.7f, 12, 550,           /* 4 the flight: seconds when the TV camera is near, when far; near and far (Blender
                                      units, from the camera to the machine: the trackside shots stand up to ~550 away) */
    0.62f, 0, 0.12f, 1,            /* 8 the flight's easing (cubic bezier x1 y1 x2 y2): a slow start, a long landing */
    0.30f, 0.32f,                  /* 12 the logo and prompt leaving (s) on START, coming back (s) */
    3,                             /* 14 the turn: the camera swings round the machine only within this many times the
                                      main page camera's distance; further out it closes in along the TV camera's own
                                      line of sight, which is clear (the TV camera sees the machine along it) */
};
#define TI_ART s_title[0]
#define TI_KEYS_GAP s_title[1]
#define TI_KEYS_CAP s_title[2]
#define TI_KEYS_A s_title[3]
#define TI_FLY_NEAR_S s_title[4]
#define TI_FLY_FAR_S s_title[5]
#define TI_NEAR s_title[6]
#define TI_FAR s_title[7]
#define TI_EASE (s_title + 8)
#define TI_LEAVE s_title[12]
#define TI_BACK s_title[13]
#define TI_TURN s_title[14]
#define TI_OUT_AT 0.12f        /* Back: the camera leaves once the main page's rows have begun to fold */

/* ---- Solo -> RACE (M0): the course from the demo's course list (sim_demo.h: Quick Play's by default, the title's
 * with --demo-courses game), the machine the Garage's build; START asks the program for the race (menu_race_take) ---- */
static int s_race_course;              /* an index into the demo's course list (sim_demo_courses_now) */
static int s_race_asked;
static int race_build_ready;
static garage_build s_race_build;
/* the laps and the CPUs' level as the launcher's rules have them (Online.Protocol HostRules.Laps: 1 to 99 on its
 * stepper, default 3; its Unlimited, the game's free run, is left out here: a race against CPUs with no lap count has
 * no end to hand back from yet; HostRules.CpuLevel: 0 Novice, 1 Standard, 2 Expert, 3 Master, default Master, the
 * names LanViewModel.CpuLevels) */
#define RACE_ROW_START 4
static mpick_sheet s_race_pick;    /* RACE's MACHINE row's machine picker (A on the row), over the page while open */
#define RACE_PICK_HITS 0x5400      /* its pointer items (.. + MPICK_SHEET_HITS; README.md "Pointer item ranges") */
static int s_race_laps = 3, s_race_level = 3;
static const char *const s_cpu_levels[4] = {"Novice", "Standard", "Expert", "Master"};
static int s_race_back;               /* a race from the menu was raced: its build stays the followed seat's */
static int s_after_row = -1;          /* the row of the choices after a race that asked for the next one */
static int s_practice_race;           /* the race from the menu is Practice's (menu_practice.c): its choices after it ask it again */
const char *menu_course_name(uint32_t course, char *out, size_t n)
{
    /* the game's course name table (facts COURSE_NAMES, main.rel .data 0x2BD54; lbl_1_data_2BD54, as fn_1_D0428 draws
     * a course's name): 0x18 bytes a course by its number, a pointer a language, English first */
    size_t k = 0;
    if (course < 111u) {
        const uint32_t p = sim_g32(SIM_DATA(0x2BD54) + course * 0x18u);
        if (p >= 0x80000000u && p < 0x81800000u - n)
            for (uint8_t ch; k + 1 < n && (ch = sim_g8(p + (uint32_t)k)) >= 0x20 && ch < 0x7F; k++)
                out[k] = (char)ch;
    }
    out[k] = 0;
    if (!out[0] || !strcmp(out, "---")) {   /* (a story stage: the name the course list gives it, as the launcher's) */
        const sim_demo_courses *l = sim_demo_courses_now();
        const char *named = 0;
        for (uint32_t i = 0; i < l->n && !named; i++)
            if (l->at[i].stage == course)
                named = l->at[i].name;
        if (named)
            snprintf(out, n, "%s", named);
        else
            snprintf(out, n, "Course %u", course);
    }
    return out;
}
static int race_courses_n(void) { return (int)sim_demo_courses_now()->n; }
static int s_pick_page = PAGE_MAIN;   /* the page the course picker's piece was opened over (menu_picker.c) */
static uint32_t race_course_at(int i) { return sim_demo_courses_now()->at[i % race_courses_n()].stage; }
static uint32_t race_course(void) { return race_course_at(s_race_course); }
/* the RACE page's rows as setting rows (menu_setrow.h: their behaviour; the words are this 3D page's): the course and the
 * machine choices of many (round), the laps the launcher's stepper (1 to 99; held it goes on and stops at its ends, a
 * fresh press there goes round: menu_setrow.h), the CPU level a choice of four */
static int race_row_look(void *u, int h, msr_look *out)
{
    (void)u;
    memset(out, 0, sizeof *out);
    switch (h) {
    case 0: case 1: out->kind = MSR_CHOICE; return 1;
    case 2: out->kind = MSR_STEPPER, out->first = s_race_laps <= 1, out->last = s_race_laps >= 99; return 1;
    case 3:
        out->kind = MSR_CHOICE, out->count = 4, out->chosen = s_race_level;
        out->first = s_race_level <= 0, out->last = s_race_level >= 3;
        for (int k = 0; k < 4; k++)
            out->names[k] = s_cpu_levels[k];
        return 1;
    default: return 0;
    }
}
static void race_row_step(void *u, int h, int end, int step)
{
    (void)u, (void)end;
    if (step == 0)
        step = 1;
    if (h == 0)
        s_race_course = (s_race_course + step + race_courses_n()) % race_courses_n();
    else if (h == 1) {                                 /* (past the machines the player does not own, when followed) */
        garage_build gb;
        int k = 0;
        do
            garage_rows_step(GARAGE_MACHINE, step), garage_get(&gb);
        while (progress_build_locked(&gb) && ++k < 41);
    } else if (h == 2)
        s_race_laps = s_race_laps + step < 1 ? 1 : s_race_laps + step > 99 ? 99 : s_race_laps + step;
    else if (h == 3)
        s_race_level = s_race_level + step < 0 ? 0 : s_race_level + step > 3 ? 3 : s_race_level + step;
}
static const msr_source s_race_rows = {NULL, race_row_look, race_row_step, NULL};
/* a RACE row's buttons: 1 when it took them */
static int race_row_keys(int h, uint32_t pressed, uint32_t repeat)
{
    msr_look lk;
    msr_act act;
    int end = 0;
    if (!race_row_look(NULL, h, &lk) || !msr_keys(&lk, &end, pressed, repeat, &act))
        return 0;
    msr_do(&s_race_rows, h, &act);
    return 1;
}
static void race_values(void)
{
    menu_course_name(race_course(), s_rv[0], sizeof s_rv[0]);
    if (race_build_ready)
        garage_get(&s_race_build);
    if (race_build_ready)
        garage_name(&s_race_build, s_rv[1], sizeof s_rv[1]);
    else
        snprintf(s_rv[1], sizeof s_rv[1], "%s", "");
    snprintf(s_rv[2], sizeof s_rv[2], "%d", s_race_laps);
    snprintf(s_rv[3], sizeof s_rv[3], "%s", s_cpu_levels[s_race_level & 3]);
    snprintf(s_rv[4], sizeof s_rv[4], "%s", s_race_asked ? "Starting" : "");
    menu_course_name(s_practice_race ? prk_course() : race_course(), s_av[0], sizeof s_av[0]);
    menu_course_name(s_practice_race ? prk_next_course() : race_course_at(s_race_course + 1), s_av[1], sizeof s_av[1]);
    if ((s_race_asked || prk_asked()) && s_after_row >= 0)
        snprintf(s_av[s_after_row], sizeof s_av[0], "%s", "Starting");
}
void menu_race_rules(uint32_t *laps, uint32_t *cpu_level)
{
    *laps = (uint32_t)s_race_laps, *cpu_level = (uint32_t)s_race_level;
}
/* back from a race at the demo's gate: the build raced stays chosen (the demo's window came back as the start left it,
 * so the followed seat races its first machine again): when the seat's build is not the raced one, it races it, as
 * leaving the Garage does; with no change made before the race nothing is written */
static void race_back(void)
{
    s_race_back = 0;
    if (!race_build_ready || !garage_ready())
        return;
    garage_build now;
    garage_begin();
    garage_get(&now);
    if (!memcmp(&now, &s_race_build, sizeof now))
        return;
    garage_set(&s_race_build);
    garage_race();
}
/* EXIT (the main page's last row): a press asks "EXIT THE GAME?" with YES and NO (menu_confirm.c, NO chosen; Back and
 * a click off it are NO); YES closes the program, as the window's close button does (menu_exit_take: the program's
 * app_window_closed). The row's word stays EXIT. */
enum { ROW_PRACTICE, ROW_ONLINE, ROW_GARAGE, ROW_CREATE, ROW_REPLAYS, ROW_OPTIONS, ROW_EXIT };   /* the main page's rows */
enum { EXIT_NO, EXIT_ASKING, EXIT_CHOSEN, EXIT_TAKEN };
enum { CONFIRM_EXIT = 1 };   /* menu_confirm.h's ids: the questions this file asks */
static int s_exit;

int menu_race_take(uint32_t *course, garage_build *b)
{
    if (s_race_asked != 1)
        return 0;
    s_race_asked = 2;
    *course = race_course();
    *b = s_race_build;
    return 1;
}

/* ---- the Garage's way in and out (README.md, "The Garage"): the camera sweeps once around the machine and lands
 * on the garage pose; the race gives way to the garage's room while the camera moves fastest (no fade over a still
 * camera); leaving runs it backwards to the main menu. Keyframes as data (menu_tune: garage.*) ---- */
static float s_sweep[9] = {1.1f, 1, 0.6f, 0, 0.3f, 1, 0.38f, 0.62f, 24};
#define SW_S s_sweep[0]          /* the sweep's seconds */
#define SW_TURNS s_sweep[1]      /* whole turns on top of the way from the page's camera to the pose */
#define SW_EASE (s_sweep + 2)    /* its easing (cubic bezier x1 y1 x2 y2): slow at both ends */
#define SW_B0 s_sweep[6]         /* the blend's start, a share of the sweep's time */
#define SW_B1 s_sweep[7]         /* ... and its end */
#define SW_SPIN s_sweep[8]       /* the turntable once arrived, degrees a second */
static float s_spin, s_spin_v, s_spin0;   /* the turntable: its angle, its speed, its angle when leaving began */

/* ---- state ---- */
/* the camera's state over the views (menu_follow.c, on the menu's clock): what a true view advances; menu_view_at
 * steps a copy */
typedef struct cam_state {
    menu_follow follow;               /* the machine's frame smoothed (follow.*, road.on 0) */
    menu_road road;                   /* the camera that rides the road (road.*) */
    double now;                       /* the menu's time at the last view */
    float lift;                       /* the camera's floor lift (follow.*), world units */
    menu_road_words words;            /* the last true view's road words */
    float pos[3];                     /* ... and the machine's drawn place */
    int have_words;
    float fly_tan;                    /* the title flight at this camera's moment (title_flight): its vertical half field's
                                       * tangent (-1: none, the menu's own) */
    int fly_way_on;                   /* ... its way round the machine (the planner's, kept from view to view) */
    double fly_way;
    int carry_due;                    /* (render1-vk145) carried into a new race's machine (cam_rebase): the road's target eased
                                       * over from the old frame's at the next true view (menu_road_carry) */
} cam_state;

/* the game's own camera as a step left it in its record: its eye (of the view drawn), view (world to camera), field */
typedef struct game_cam {
    float eye[3], view[12], fovy;
    int ok;
} game_cam;
/* "THE ONE CAMERA PLANNER's readers" (below; menu_camplan.h the planner) */
static int cc_menu_camera(const float pose[12], float view[12], float eye[3], float *tanv, float *shift);
static void cc_carry_begin(void);
static void cc_history(const float pose[12], const float view[12], double tanv, double now);
static int cc_step_camera(float view[12], float eye[3], float *fovy);
static void cc_view_shift(void);
static void cc_race_tick(void);
static int cc_keeps_kind(void);
static void wb_shown(void);
static int wb_page_held(void);
uint64_t app_frame_number(void);   /* app_main.c */
/* "Driving through a load" (below, in the readers) */
static int dl_on(void);
static int dl_busy(void);
static void dl_frame(void);
static void dl_view(uint32_t rec, const float pose[12]);
static int dl_step(float view[12], float eye[3], float *fovy);
static void dl_not_drawn(void);

static struct {
    int on;
    sim_arena *arena;
    menu_atlas atlas;
    double now;
    uint32_t held, pressed;
    mui_repeat rep;                   /* the directions held (menu_ui.h mui_repeat_update: sliders and steppers repeat) */
    int page;                         /* the page shown (the one arrived at) */
    int hover[PAGES];
    /* the plate's slide (per page): from, to and when */
    float hv_from_y[PAGES], hv_from_w[PAGES], hv_amt_from[PAGES][ROWS_MAX];
    double hv_t0[PAGES];
    double press_t0;
    int press_page, press_row;
    /* a page change */
    int tr_on, tr_from, tr_to;
    double tr_t0;
    int pending_to;
    double pending_at;
    /* the followed machine's drawn matrix as the view was made from it (MENU_DEBUG: compared at the overlay) */
    float drawn[12];
    /* the camera record put aside for the frame */
    uint32_t rec, rec_size;
    uint8_t rec_saved[0x200];
    uint8_t no2d_saved;
    int overridden;
    int viewed;                       /* 1 once a frame had the menu's view (cam_now, aspect, shift hold it) */
    float shift_now, scale_now;
    mtx34 cam_now;                    /* the camera's frame (Blender units, the machine's frame) */
    float aspect;
    uint32_t picture_width;           /* menu_config's */
    /* the camera's follow (menu_follow.c), on the menu's clock */
    cam_state cs;                     /* the camera's follow: what each true view advances (menu_view_at: a copy) */
    int cam_ok;                       /* the last true view's camera was the menu's (menu_view_at may make pictures) */
    /* the true picture's Garage room as drawn (menu_host_at): the camera's place and look point, the turntable, scale */
    float room_loc[3], room_look[3], room_spin, room_scale;
    int room_drawn;
    float room_depth;                 /* the room drew its depth into this picture: its scale (gui_draw's ring), or 0 */
    /* the title screen (README.md "The title screen") */
    int title_on;                     /* menu_config's title: the program starts on the title view */
    int game_cam;                     /* the last true view was the game's own camera (the title view) */
    float fly_s;                      /* this flight's seconds (title_start, title_back) */
    int fly_planned;                  /* this flight's length is known (Back's: planned at the TV camera's first view) */
    float game_dist;                  /* the game camera's distance to the machine at the last view, Blender units */
    game_cam game, game_held;         /* the game's camera at the last true view; game_held: before a cut of its own during
                                       * a flight */
    game_cam game_next;               /* ... and at the next true view's step (menu_game_camera_next: the pictures between) */
    int game_next_kind;
    double at_share;                  /* menu_view_at: the picture's share of the way to the next true view (game_camera_between) */
    int at_between;
    int game_kind;                    /* the game's camera at the last view: its mode * 16 + the TV camera's shot kind */
    float game_pos[3];                /* ... the machine's place then */
    int hold;                         /* a flight met a cut of the TV camera's own: its camera before the cut rides along
                                       * with the machine (held) for the rest of the flight */
    float hold_pos[3];
    float fly_tan;                    /* the true view's title flight's vertical half field's tangent (-1: none) */
    int atlas_ok;                     /* menu_init's fonts are in (the race's own overlay: opt_hud_draw) */
    int drive;                        /* the player drives the followed seat (X on the main page .. START) */
    int drive_wait;                   /* X taken while a course switch the player asked for is under way: the drive
                                       * starts once it is done (drive_later); any other press lets it go */
    double drive_wait_t0;             /* (the menu's clock at that X) */
    int drive_back;                   /* START during the flight out: the flight back starts as it lands */
    int drive_home;                   /* the page the drive was taken from and goes back to: the main page, or the lobby's
                                       * (section "Driving in the lobby": the lobby's wait is the menu's race, X drives) */
    /* the camera the last true view drew (menu_drawn_camera, a test's per-picture log): its view, field, lens shift, the
     * menu's clock then, and whose (1 the menu's, 2 the game's own) */
    float dv_view[12], dv_fovy, dv_shift;
    double dv_now;
    int dv_kind;
} M;
/* (the machine picker of RACE's MACHINE row is TIME ATTACK's too: menu_timeattack.h) */
#define PICK_PAGE(pg) ((pg) == PAGE_RACE || (pg) == PAGE_TIMEATTACK || (pg) == PAGE_GRANDPRIX)
static int race_pick_open(void) { return PICK_PAGE(M.page) && s_race_pick.open; }
/* (menu.h: the race START would ask for now, the RACE page at rest) */
/* (and the choices after a race, RETRY or NEXT COURSE under the cursor: the race that row would ask for) */
static int after_peek_row(int practice)
{
    const int h = M.hover[PAGE_AFTER];
    return M.on && M.page == PAGE_AFTER && !M.tr_on && M.pending_to < 0 && !s_race_asked && !prk_asked() && race_build_ready &&
           !s_race_back && (s_practice_race != 0) == practice && (h == 0 || h == 1) ? h : -1;
}
int menu_race_peek(uint32_t *course, garage_build *b)
{
    const int after = after_peek_row(0);
    if (after >= 0) {
        *course = after == 1 ? race_course_at((s_race_course + 1) % race_courses_n()) : race_course();
        *b = s_race_build;
        return 1;
    }
    if (!M.on || M.page != PAGE_RACE || M.tr_on || M.pending_to >= 0 || s_race_asked || !race_build_ready || s_race_pick.open ||
        mpk_open_now())
        return 0;
    *course = race_course();
    *b = s_race_build;
    return 1;
}
int menu_practice_peek(int *mode, uint32_t *course, uint32_t *rows)
{
    const int after = after_peek_row(1);
    if (after >= 0)
        return prk_peek(after == 1, mode, course, rows);
    if (!M.on || M.page != PAGE_PRACTICE || M.tr_on || M.pending_to >= 0 || s_race_asked || mpk_open_now())
        return 0;
    return prk_peek(0, mode, course, rows);
}

int menu_active(void) { return M.on; }
int (*menu_drive_ok)(void);   /* menu.h */
int (*menu_drive_later)(void);   /* menu.h */
void (*menu_demo_chosen)(uint32_t course, const char *music, int switch_now);   /* menu.h */
double (*menu_screenshot_age)(int *on_way);       /* menu.h */
double (*menu_music_told)(int *on);                /* menu.h */
int (*menu_race_overlay)(int draw);   /* menu.h */
int (*menu_mirrored)(void);   /* menu.h */
int (*menu_chat_key)(int ready);      /* menu.h */
int (*menu_race_go)(void);            /* menu.h */
float (*menu_hud_clear)(float half_across, float height, float from);   /* menu.h */
int (*menu_mode_say)(char *buf, int cap);   /* menu.h */
int (*menu_mode_look)(void);                /* menu.h */
int (*menu_mode_rush)(void);                /* menu.h */
void (*menu_mode_cue)(int cue);             /* menu.h */
int (*menu_mode_next)(void);                /* menu.h */
int (*menu_mode_left)(void);                /* menu.h */
int (*menu_mode_board)(menu_board_row *rows, int cap);   /* menu.h */
int (*menu_mode_bomb)(void);                /* menu.h */
int (*menu_mode_drain)(void);               /* menu.h */
int (*menu_mode_boost)(void);               /* menu.h */
int (*menu_mode_dead)(void);                /* menu.h */
uint8_t *(*menu_app_icon)(int size);        /* menu.h */
int (*menu_mode_raw)(void);                 /* menu.h */
int menu_driving(void) { return M.on && M.drive; }
/* the menu's pages or its title view over the race (menu.h; app_hud.c's one answer: no race HUD, none of ours): the menu on,
 * anything but the drive's page at rest (a game page whose view is the game's own: menu_view) */
int menu_hud_over(void) { return M.on && !(M.page == PAGE_DRIVE && !M.tr_on); }
/* the lobby's column over a watched race (the menu off: menu_lobby.c ml_watch_shown, updated only while it is): the game's HUD
 * off under it, our course map kept */
int menu_hud_column(void) { return !M.on && ml_watch_shown(); }
int menu_game_camera(void) { return M.on && M.game_cam; }
int menu_on_controller(void) { return M.on && !M.tr_on && M.page == PAGE_OPTIONS; }

/* RACE's COURSE row: A opens the course picker over the page (the demo's list, the race going on under it); A on a card
 * sets the row and closes it. Left and Right still step */
static int race_course_picked(void *user, uint32_t course)
{
    (void)user;
    for (int i = 0; i < race_courses_n(); i++)
        if (race_course_at(i) == course)
            s_race_course = i;
    fprintf(stderr, "menu: RACE: course %u chosen in the course picker\n", course);
    return 1;
}
static void race_course_pick(void)
{
    uint32_t l[CPK_COURSES_MAX];
    int n = 0;
    for (int i = 0; i < race_courses_n() && n < CPK_COURSES_MAX; i++)
        l[n++] = race_course_at(i);
    const cpk_spec sp = {.courses = l, .n = n, .chosen = race_course(), .backdrop = CPK_LIVE, .title = "COURSE",
                         .confirm_word = "Choose", .back_word = "Back", .confirm = race_course_picked, .who = "RACE"};
    mpk_open_with(M.now, &sp);
    s_pick_page = PAGE_RACE;
}

static void exit_set(int state);
/* A race from the menu (M0): the menu off for it (its hooks draw nothing, the camera and the HUD are the game's), and
 * back on the main page at the demo's next gate */
static int in_garage(int pg);
static int s_garage_back;
void menu_hide(void)
{
    /* the Garage open (or on its way in or out) when a race or the game's options take the program: its music is
     * wanted no more (menu_overlay set its level each frame the menu drew, and draws none from here), and the build
     * being edited is kept as the lobby's race keeps it (menu_update: "the Garage closes by itself") */
    if (M.on && garage_ready() && (in_garage(M.page) || (M.tr_on && (in_garage(M.tr_from) || in_garage(M.tr_to))) ||
                                   in_garage(M.pending_to))) {
        garage_keep_edit();
        s_garage_back = PAGE_MAIN;
        fprintf(stderr, "menu: the menu goes off with the Garage open: its music ends, the build edited is kept\n");
    }
    garage_music(0);
    M.on = 0;
    mpk_cancel();
    M.drive = 0;   /* (a race or the game's options take the program: the seat is the CPU's again) */
    M.drive_wait = 0, M.drive_back = 0;
    M.drive_home = PAGE_MAIN;   /* (a lobby's race lands back on its column, never at the wheel: menu_show_lobby) */
}
void menu_show(void)
{
    if (M.on || !M.arena)
        return;
    M.on = 1;
    if (s_exit == EXIT_ASKING)
        exit_set(EXIT_NO);                                 /* (a question left open when the menu hid: asked no more) */
    M.page = PAGE_MAIN, M.tr_on = 0, M.pending_to = -1, M.press_page = -1;
    M.viewed = 0, M.cam_ok = 0, M.overridden = 0, M.held = ~0u, M.pressed = 0;
    s_race_asked = 0;
    prk_race_back();
    s_race_back = 1;
    M.page = PAGE_AFTER;                  /* back from a race: its choices first (RETRY, NEXT COURSE, MAIN MENU) */
    s_after_row = -1;
    M.hover[PAGE_AFTER] = 0, M.hv_t0[PAGE_AFTER] = -1e9;
    wb_shown();                           /* (after the way back's cut: its camera fresh, its page held, "The way back's camera") */
}

/* RETRY on the pause menu past the rewind's reach (app_pause.c): the page after the race, its RETRY taken at once */
void menu_after_retry(void)
{
    if (M.on && M.page == PAGE_AFTER && !s_race_asked && !prk_asked() && race_build_ready) {
        if (s_practice_race)
            prk_ask_again(0);
        else
            s_race_asked = 1;
        s_after_row = 0, M.hover[PAGE_AFTER] = 0;
    }
}

/* back from the game's own controller options (app_gameopts.c): Options on its CONTROLLER tab, on the Set up in the
 * game row */
static void options_rest_anchor(void);
void menu_show_controller(void)
{
    if (M.on || !M.arena)
        return;
    menu_show();
    s_race_back = 0;
    M.page = PAGE_OPTIONS;
    opt_enter(M.now);
    opt_focus_item(MENU_OPT_GAME_CONTROLLER);
    options_rest_anchor();
}

/* back from a Time Attack (app_timeattack.c): its page, START chosen */
void menu_show_timeattack(void)
{
    if (M.on || !M.arena)
        return;
    menu_show();                                           /* (the build raced the followed seat's again: race_back) */
    mta_back_from_race();
    M.page = PAGE_TIMEATTACK;
    M.hover[PAGE_SOLO] = solo_row(SOLO_TIMEATTACK) >= 0 ? solo_row(SOLO_TIMEATTACK) : solo_rest(),
    M.hover[PAGE_TIMEATTACK] = MTA_ROW_START, M.hv_t0[PAGE_TIMEATTACK] = -1e9;
}
/* back from a Grand Prix (app_grandprix.c): its page, START chosen */
void menu_show_grandprix(void)
{
    if (M.on || !M.arena)
        return;
    menu_show();
    s_race_back = 0;
    mgp_back_from_race();
    M.page = PAGE_GRANDPRIX;
    M.hover[PAGE_SOLO] = solo_row(SOLO_GRANDPRIX) >= 0 ? solo_row(SOLO_GRANDPRIX) : solo_rest(),
    M.hover[PAGE_GRANDPRIX] = MGP_ROW_START, M.hv_t0[PAGE_GRANDPRIX] = -1e9;
}

static void replays_rest_anchor(void);
/* back from a replay of the Replays page: the page, the replay's row chosen (menu_replays.c) */
void menu_show_replays(void)
{
    if (M.on || !M.arena)
        return;
    menu_show();
    s_race_back = 0;
    M.page = PAGE_REPLAYS;
    M.hover[PAGE_MAIN] = ROW_REPLAYS;
    mr_enter(M.now, mr_played());
    replays_rest_anchor();
}

void menu_set_picture_width(uint32_t picture_width) { M.picture_width = picture_width; }
/* back from a race of the lobby: the lobby's page (menu_online.h) */
static int s_watch_leave;   /* the watch's B held: leave the lobby at the page's first update (ml_watch_leave_take) */
void menu_show_lobby(void)
{
    if (M.on || !M.arena)
        return;
    menu_show();
    s_race_back = 0;
    M.page = PAGE_LOBBY;
    s_watch_leave = ml_watch_leave_take();                 /* (B held over the watch: out of the lobby at once) */
    mo_lobby_enter(M.now);
    s_lobby_custom = mcl_lobby_custom();
}
static int lobby_drive(void);   /* (section "Driving in the lobby": the drive taken from the lobby's column, its flights) */
static int lobby_drive_may(void);
static void drive_update(uint32_t pr, uint32_t rep, double seconds);
static int drive_wheel_ai(void);
static void lobby_drive_draw(float a, int rest);
int menu_online_in_lobby(void)
{
    return M.on && (lobby_drive() || (M.tr_on ? (M.tr_to == PAGE_LOBBY || M.tr_from == PAGE_LOBBY) : M.page == PAGE_LOBBY));
}

int menu_on_online(void)
{
    const int pg = M.tr_on ? M.tr_to : M.page;
    return M.on && (online_page(pg) || pg == PAGE_CUSTOM);
}
int menu_on_solo(void)
{
    const int pg = M.tr_on ? M.tr_to : M.page;
    return M.on && (pg == PAGE_SOLO || pg == PAGE_RACE || pg == PAGE_AFTER || pg == PAGE_PRACTICE || pg == PAGE_TIMEATTACK);
}
void menu_get_state(menu_state *o)
{
    o->page = M.tr_on ? M.tr_to : M.page;
    o->hover = M.hover[o->page];
    o->moving = M.tr_on || M.pending_to >= 0 || M.now - M.hv_t0[M.page] < T_HOVER;
}

static float text_em(int face, float size) { return size * M.atlas.face[face].em_per_size; }

static float word_width(const page_t *p, int i)
{
    const float w = menu_font_width(&M.atlas.face[MENU_DISPLAY], p->row[i].word, 1.04f) * text_em(MENU_DISPLAY, p->word_size);
    if (!p->row[i].desc)
        return w;
    const float d = menu_font_width(&M.atlas.face[MENU_UI], p->row[i].desc, 1.0f) * text_em(MENU_UI, p->desc_size);
    return w > d ? w : d;
}
static float row_z(const page_t *p, int i) { return (float)(p->rows - 1 - p->rows_low) * p->gap / 2 - (float)i * p->gap; }

/* The rows fit the picture (README.md "The rows fit the picture"). The menu's lens fixes the width seen, so how much of
 * a list the picture's height holds depends on its shape, and a list that stands where its page lays it may hang out
 * of it (the main page's EXIT plate at 16:9: 21 pixels of 1440 under the picture's foot, 2026-12-06). Every page's rows,
 * each with its plate as the focused row has it, lie in the room between Now playing's box (the top left's, reserved
 * on every screen: menu_nowplaying.h mnp_box) and the hint row (y 1030, 52 high: every page's), keeping from each the
 * gap pieces keep from the hint row (PIP_BOTTOM's 24; 1080ths of the picture's height). A list the room holds stays
 * where its page lays it; one it does not is moved in just enough along its own up axis; one taller than the room is
 * also made smaller, about the list's place, until it just fits. Applied in the list's frame after its scale
 * (rows_fit_apply): its rows, plate, words, pointer boxes and the anchor's start follow. */
#define ROWS_ROOM_GAP 24.0f
#define ROWS_ROOM_FOOT (1030.0f - 26.0f - ROWS_ROOM_GAP)   /* the room's foot: above the hint row */
typedef struct {
    float u[ROWS_MAX * 4][3];      /* the rows' plate corners turned into the camera's frame, in the list's units */
    int n;
    float at[3], s, lo, hi;        /* the list's place and scale; the room as y / -z in the camera's frame */
} rows_room;
/* for the size k, the shifts along the list's up axis that keep every corner in the room: [*a, *b] (*a > *b: none).
 * A corner stands at at + s * (dz up + k * u): its y / -z is in [lo, hi] for dz in a range of its own */
static void rows_span(const rows_room *m, float k, float *a, float *b)
{
    *a = -1e30f, *b = 1e30f;
    for (int q = 0; q < m->n; q++) {
        const float D = -(m->at[2] + m->s * k * m->u[q][2]), base = k * m->u[q][1] + m->at[1] / m->s;
        *a = fmaxf(*a, m->lo * D / m->s - base), *b = fminf(*b, m->hi * D / m->s - base);
    }
}
static void rows_fit(int pg, float *k_out, float *dz_out)
{
    const page_t *p = &s_pages[pg];
    *k_out = 1, *dz_out = 0;
    if (p->rows <= 0 || !(p->menu_scale > 0))
        return;
    rows_room m;
    const float aspect = M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f, tv = TAN_HALF_HFOV / aspect;
    float bx0, by0, bx1, by1;
    mnp_box(1080.0f * aspect, &bx0, &by0, &bx1, &by1);
    const float top = (by1 + ROWS_ROOM_GAP) / 1080.0f, foot = ROWS_ROOM_FOOT / 1080.0f;
    m.hi = (1 - 2 * top) * tv, m.lo = (1 - 2 * foot) * tv;
    memcpy(m.at, p->menu_at, sizeof m.at), m.s = p->menu_scale;
    /* each row's plate as draw_page's pointer box lays it (the plate's shape on that row, leaning, -0.22 - 0.04 out) */
    mtx34 r, t;
    m34_rot(&r, 'y', p->menu_yaw);
    m34_rot(&t, 'x', -90);
    mul_into(&r, &t);
    m.n = 0;
    for (int i = 0; i < p->rows && i < ROWS_MAX; i++) {
        const float h = p->plate_h, d = h * PLATE_LEAN, bw = word_width(p, i) + p->plate_extra, z = row_z(p, i);
        const float c[4][3] = {{-d / 2, -0.26f, z - h / 2}, {bw - d / 2, -0.26f, z - h / 2},
                               {bw + d / 2, -0.26f, z + h / 2}, {d / 2, -0.26f, z + h / 2}};
        for (int j = 0; j < 4; j++)
            m34_apply(&r, c[j], m.u[m.n++]);
    }
    float a, b;
    rows_span(&m, 1.0f, &a, &b);
    if (a <= b) {   /* the room holds it whole: where its page lays it, or moved in just enough */
        *dz_out = a > 0 ? a : b < 0 ? b : 0;
        return;
    }
    float k0 = 0.2f, k1 = 1.0f;   /* taller than the room: the largest size that fits (k0 fits, k1 does not) */
    for (int it = 0; it < 24; it++) {
        const float k = (k0 + k1) / 2;
        rows_span(&m, k, &a, &b);
        if (a <= b)
            k0 = k;
        else
            k1 = k;
    }
    rows_span(&m, k0, &a, &b);
    *k_out = k0, *dz_out = (a + b) / 2;
}
/* the fit, into a frame that stands at the list's place and scale (object_frame's, or the same held in the camera's) */
static void rows_fit_apply(int pg, mtx34 *o)
{
    float k, dz;
    rows_fit(pg, &k, &dz);
    if (dz != 0)
        then_translate(o, 0, 0, dz);
    if (k != 1)
        then_scale(o, k);
}

/* the plate's place now (its centre's z, its width) and each row's share of it (0..1) */
static void hover_now(int pg, float *y, float *w, float amt[ROWS_MAX])
{
    const page_t *p = &s_pages[pg];
    const float t = ease_d((float)((M.now - M.hv_t0[pg]) / T_HOVER));
    const int h = M.hover[pg];
    *y = M.hv_from_y[pg] + (row_z(p, h) - M.hv_from_y[pg]) * t;
    *w = M.hv_from_w[pg] + (word_width(p, h) + p->plate_extra - M.hv_from_w[pg]) * t;
    for (int i = 0; i < p->rows; i++)
        amt[i] = M.hv_amt_from[pg][i] + ((i == h ? 1.0f : 0.0f) - M.hv_amt_from[pg][i]) * t;
}

static void hover_take(void);
static void draw_tone(void);
/* a row clicked (menu_click), taken by the next update as a press of `s_click_btn` on that row */
static int s_click_row = -1;
static uint32_t s_click_btn;
static uint32_t s_hint_press;   /* a hint of the hint row clicked (menu_online.c mo_hint_row): its button, the next update's */
static void set_hover(int pg, int row, int animate)
{
    float y, w, amt[ROWS_MAX];
    hover_now(pg, &y, &w, amt);
    if (!animate) {
        M.hover[pg] = row;
        M.hv_t0[pg] = -1e9;
        return;
    }
    M.hv_from_y[pg] = y, M.hv_from_w[pg] = w;
    memcpy(M.hv_amt_from[pg], amt, sizeof amt);
    M.hover[pg] = row;
    M.hv_t0[pg] = opt_reduced() ? -1e9 : M.now;   /* (reduced motion: the plate jumps) */
}
/* ---- Classic (owner 2026-11-19: "an off to the side menu item you have to go to and click or navigate to"; the
 * name CLASSIC agreed): F-Zero GX as it shipped, a start of its own (app/app_original.c: this program ends, the game
 * starts; the one change there is B at the game's title screen, back to Piconet). Not a main row: a smaller word to
 * the side, under the main page's logo at the top right (draw_classic), in the rows' own look (the display face,
 * leaning; focused: black on the green leaning plate, its line "The game as it shipped." under it). One focus on the
 * page: Right from any row (the stick's or a key's; the D-pad's steps the course: "The D-pad's course") moves it to
 * Classic (the rows' plate and chosen word fade out as Classic's plate comes, D's Quick 120 ms EaseOut); on Classic, A
 * (or a click) starts it, Left (the D-pad's too), Down or B take the focus back to the row it came from. The pointer: onto Classic takes the focus, as onto a row (README.md "The pointer's hover"). Hit item
 * ITEM_CLASSIC, region HIT_CLASSIC (0x5801) */
static struct {
    int on;        /* Classic has the main page's focus */
    double t0;     /* the menu's clock at the last change */
} s_classic;
static uint32_t with_alpha(uint32_t rgba, float a);
/* Classic's share of the focus now, 0 (the rows') .. 1 */
static float classic_amt(void)
{
    const float t = opt_reduced() ? 1.0f : clamp01((float)((M.now - s_classic.t0) / 0.12));
    const float k = ease_d(t);
    return s_classic.on ? k : 1 - k;
}
static void classic_focus(int on)
{
    if (s_classic.on == on)
        return;
    s_classic.on = on;
    s_classic.t0 = M.now;
    fprintf(stderr, "menu: %s\n", on ? "Classic has the focus" : "the rows have the focus again (from Classic)");
}
/* the main page's keys while Classic may take them: 1 taken */
static int classic_keys(uint32_t pr)
{
    if (!s_classic.on) {
        if (!(pr & MENU_BTN_RIGHT) || (pr & MENU_BTN_DRIGHT))
            return 0;                                      /* (the stick's or a key's Right: the D-pad's is the course) */
        classic_focus(1);
        return 1;
    }
    if (pr & MENU_BTN_OK) {
        fprintf(stderr, "menu: CLASSIC chosen: F-Zero GX as it shipped\n");
        void app_original_ask(void);   /* app/app_original.c: this program ends, the game as it shipped starts */
        app_original_ask();
    } else if (pr & (MENU_BTN_LEFT | MENU_BTN_DOWN | MENU_BTN_BACK))
        classic_focus(0);
    return 1;
}
static void exit_set(int state)
{
    s_exit = state;
    if (state == EXIT_ASKING)
        mcf_ask(CONFIRM_EXIT, "EXIT THE GAME?", M.now);
    else if (mcf_asking() == CONFIRM_EXIT)
        mcf_cancel();
}
int menu_exit_take(void)
{
    if (s_exit != EXIT_CHOSEN)
        return 0;
    s_exit = EXIT_TAKEN;
    return 1;
}

/* ---- input and motion ---- */
int menu_cstick_buttons(void) { return M.page == PAGE_GARAGE; }

void menu_input(uint32_t held)
{
    if (mui_test_on()) {                                   /* the online pieces' test page (menu_ui_test.c) takes them */
        mui_test_buttons(held);
        held = 0;
    }
    M.pressed = held & ~M.held;
    M.held = held;
}

static void start_change(int to)
{
    M.tr_on = 1, M.tr_from = M.page, M.tr_to = to, M.tr_t0 = M.now;
    if (to == PAGE_MAIN && M.page != PAGE_MAIN && menu_stats_scan)
        menu_stats_scan();   /* (the Balance folder read again: a pack put there shows in Stats) */
    if (M.tr_from == PAGE_GARAGE && (to == PAGE_MAIN || to == PAGE_LOBBY))
        s_spin0 = s_spin > 180 ? s_spin - 360 : s_spin;   /* the turntable goes home the short way */
}

static int in_garage(int pg) { return pg == PAGE_GARAGE || pg == PAGE_PARTS; }
/* the drive's start and end (section "Driving the demo"), and whether X waits for a course switch first */
static void drive_begin(const char *why);
static void drive_end(const char *why);
static int drive_later(void);
#define DRIVE_WAIT_MAX 4.0   /* seconds X waits for a course switch at most (a switch that never comes: drive anyway) */
/* the change under way is the Garage's way in (1) or out (-1); 0 none */
static int garage_way(void)
{
    if (!M.tr_on)
        return 0;
    if ((M.tr_from == PAGE_MAIN || M.tr_from == PAGE_LOBBY) && M.tr_to == PAGE_GARAGE)
        return 1;
    if (M.tr_from == PAGE_GARAGE && (M.tr_to == PAGE_MAIN || M.tr_to == PAGE_LOBBY))
        return -1;
    return 0;
}
static int s_garage_back = PAGE_MAIN;   /* the page the Garage was opened from (the main page, or the lobby's: Y) */
/* ---- the title's flights (README.md "The title screen") ---- */
/* the change under way is the title's way in (1: the title view to the main page), its way out (-1), or neither (0) */
/* (driving the demo has the same flights: from the main page to the game's race camera and back) */
static int game_page(int pg) { return pg == PAGE_TITLE || pg == PAGE_DRIVE; }
/* (the drive's flights land on, and leave from, the page it was taken from: the main page or the lobby's) */
static int fly_home(int pg) { return pg == PAGE_MAIN || (pg == PAGE_LOBBY && M.drive_home == PAGE_LOBBY); }
static int title_way(void)
{
    if (!M.tr_on)
        return 0;
    if (game_page(M.tr_from) && fly_home(M.tr_to) && (M.tr_from == PAGE_DRIVE || M.tr_to == PAGE_MAIN))
        return 1;
    if (fly_home(M.tr_from) && game_page(M.tr_to) && (M.tr_to == PAGE_DRIVE || M.tr_from == PAGE_MAIN))
        return -1;
    return 0;
}
/* the title view, driving, or one of their flights: the game runs its own camera */
/* the driver's tree: the page it says (the one arrived at, or the one a change goes to) and whether a change is under
 * way (PROTOCOL.md "The tree": a {"page":ID} wait holds once the page shows and no change is under way) */
static int tree_page(void) { return M.tr_on ? M.tr_to : M.pending_to >= 0 ? M.pending_to : M.page; }
static int tree_changing(void) { return M.tr_on || M.pending_to >= 0; }
static int title_shown(void) { return (!M.tr_on && game_page(M.page)) || title_way() != 0; }
/* driving, or a flight to or from it: the game's camera is its race camera (the chase camera), not the TV's */
static int drive_side(void) { return M.tr_on ? M.tr_from == PAGE_DRIVE || M.tr_to == PAGE_DRIVE : M.page == PAGE_DRIVE; }
/* driving at rest: nothing of the menu's drawn, the race's camera and HUD the game's */
static int drive_rest(void) { return M.on && !M.tr_on && M.pending_to < 0 && M.page == PAGE_DRIVE; }
int menu_drive_seated(void) { return menu_driving() && drive_rest(); }
/* the flow's "where" (app/app_flow.c): the page on top (or the one it flies to) and the sheet on it; "" the menu off */
int mo_panel_now(void);
const char *menu_flow_top(void)
{
    static char t[64];
    if (!M.on)
        return "";
    const int lobby = (M.tr_on ? M.tr_to : M.page) == PAGE_LOBBY || (M.page == PAGE_DRIVE && M.drive_home == PAGE_LOBBY);
    const int panel = lobby ? mo_panel_now() : 0;   /* (menu_online.c: 0 the roster, 1 the course vote, 2 the machines) */
    snprintf(t, sizeof t, "%s%s%s", menu_page_key(M.tr_on ? M.tr_to : M.page), panel == 1 ? " + the course vote" : panel == 2 ? " + the machines" : "",
             M.tr_on ? " (moving)" : "");
    return t;
}
/* ---- The D-pad's course (owner 2026-11-19: "On the main menu, dpad left and right changes courses", then "and also
 * while racing": the drive too) ----
 * The D-pad's Left and Right (menu.h MENU_BTN_DLEFT / DRIGHT: a pad's D-pad alone; the stick, the arrows and the pointer
 * go to Classic) step Course & Music's course a card at a time, in its list's order, wrapping, Shuffle left out
 * (menu_picker.c mpk_course_step), and choose it as its card's A does (mpk_course_choose: the same setting,
 * settings.json "demoCourse", and the same switch, its prepared race and its fade). On the main page while the rows have
 * the focus (on Classic the D-pad's Left goes back, its Right does nothing), and in the drive at rest (not while its
 * rewind stands, nor in its flights). Switches never overlap: a press while one is under way (asked, loading, its
 * fade, the last cut's old race let go: dc_busy) moves the pick alone, and the latest pick is switched to once the one
 * under way is done (dc_frame). The D-pad browses (owner 2026-11-20: "Spamming the dpad when loading a course kinda
 * breaks things"): a pick is only the pending course; it becomes the chosen course, and its switch starts, once the
 * D-pad has rested DC_SETTLE_S (no pick and neither Left nor Right held), so a burst of presses or a hold's repeats
 * gives one switch, to the last; a pick back to the course loading (or shown, none loading) drops the pending one.
 * START in the drive while a pick waits or its switch is under way is kept and taken once it is done, so the flight
 * back never comes under a cut. The course picked shows by name at the bottom's middle (draw_course_picked) from the
 * press until a moment after its switch. */
__attribute__((weak)) int app_races_letting_go(void);   /* app_races.c */
__attribute__((weak)) int app_drive_dpad_game(void);    /* app_step.c: the game's setup gives the D-pad's Left/Right a job */
/* the drive's D-pad changes the course: not when the player's controller setup in the game gives its Left or Right a
 * job (the view change on one of the game's other setups, or moved there in its options): then it keeps the game's
 * meaning, and the drive's hint has no Course (owner 2026-11-19). The main page is the menu's alone */
static int s_dc_game;   /* the game's setup has the D-pad's Left/Right (read each update while driving: dc_frame) */
/* (the lobby's drive: the same, but for the one rule, menu_online.h menu_online_lobby_course: from the lobby's draw through
 * its race the course is the lobby's; render1-vk137, the owner 2026-11-29: "Yes, once the course is drawn, but before the
 * course is drawn it could be anything") */
static int dc_lobby_holds(void) { return menu_online_lobby_course() >= 0; }
static int dc_drive_ok(void) { return !s_dc_game && !dc_lobby_holds(); }
static int drive_rewind_standing(void);   /* the drive's rewind stands (below, by drive_rewind_view) */
static struct {
    uint32_t want;     /* the course picked, not asked yet (0 none) */
    uint32_t asked;    /* the course asked, its switch under way (0 none) */
    uint32_t named;    /* the course whose name shows */
    double in_t;       /* the clock at the burst's first pick */
    double done_t;     /* ... at the last switch's end */
    int start_kept;    /* START in the drive during its switch: taken once it is done */
    uint64_t press_f;  /* the frame of the press whose pick is waiting or under way (the drive's hand-back says the time) */
    double pick_t;     /* the clock at the last pick (the settle counts from it) */
    unsigned picks;    /* the picks since the last switch started (the log says how many one switch took) */
} s_dc = {.done_t = -1e9};
#define DC_SETTLE_S 0.4   /* seconds the D-pad rests before its pick is switched to (the browse's end) */
static int dc_busy(void)
{
    return drive_later() || (app_races_letting_go && app_races_letting_go()) || dl_busy();   /* (dl_busy: "Driving through a load") */
}
static void dc_say(const char *what, uint32_t c)
{
    char v[48], t[48];
    menu_course_words(c, v, sizeof v, t, sizeof t);
    fprintf(stderr, "menu: D-pad course: %s course %u (%s%s%s)%s\n", what, c, v, t[0] ? ": " : "", t,
            drive_rest() ? ", driving" : "");
}
/* each update before the input: the switch asked ends; the latest pick asked once none is under way */
static void dc_frame(void)
{
    if (menu_driving())
        s_dc_game = app_drive_dpad_game && app_drive_dpad_game();
    if (s_dc.asked && !dc_busy()) {
        dc_say("the switch is done: the demo races", sim_img_race(SIM_IMG_RACE_COURSE));
        s_dc.asked = 0, s_dc.done_t = M.now;
    }
    if (s_dc.want && dc_lobby_holds()) {   /* (the lobby's course drawn while a pick waited: the drawn course wins) */
        dc_say("a pick left (the lobby's course is drawn): not switched to", s_dc.want);
        s_dc.want = 0, s_dc.picks = 0;
    }
    if (!s_dc.want || dc_busy())
        return;
    if ((M.held & (MENU_BTN_DLEFT | MENU_BTN_DRIGHT)) || M.now - s_dc.pick_t < DC_SETTLE_S)
        return;   /* (still browsing: held, or a pick within the settle) */
    const uint32_t c = s_dc.want;
    s_dc.want = 0;
    char what[96];
    snprintf(what, sizeof what, "the switch starts (the D-pad rested %.2f s, %u pick%s) to", M.now - s_dc.pick_t, s_dc.picks,
             s_dc.picks == 1 ? "" : "s");
    s_dc.picks = 0;
    dc_say(what, c);
    mpk_course_choose(c);
    if (dc_busy())
        s_dc.asked = c;   /* (not under way: the course already shown, or a race of the menu's asked: kept only) */
    else
        s_dc.done_t = M.now;
}
/* the course a pick lands on with none waiting: the one loading, else the one shown */
static uint32_t dc_landing(void) { return s_dc.asked ? s_dc.asked : sim_img_race(SIM_IMG_RACE_COURSE); }
/* a D-pad press, or its hold's repeat (browsing: a pick waits for the settle, dc_frame): 1 taken */
static int dc_keys(uint32_t pr, uint32_t rep)
{
    int d = (pr & MENU_BTN_DRIGHT) ? 1 : (pr & MENU_BTN_DLEFT) ? -1 : 0;
    if (!d)
        d = (rep & MENU_BTN_RIGHT) && (M.held & MENU_BTN_DRIGHT) ? 1 : (rep & MENU_BTN_LEFT) && (M.held & MENU_BTN_DLEFT) ? -1 : 0;
    if (!d || !menu_demo_chosen)
        return 0;
    const uint32_t c = mpk_course_step(s_dc.want, d);   /* (from the pick waiting, else the course kept or racing) */
    if (!c)
        return 0;
    if (!s_dc.want && !s_dc.asked && M.now - s_dc.done_t > 2.15)
        s_dc.in_t = M.now;                                 /* (a new burst: the name comes in) */
    s_dc.named = c, s_dc.pick_t = M.now;
    if (c == dc_landing()) {                               /* (back to the course loading or shown: nothing waits) */
        const int dropped = s_dc.want != 0;
        s_dc.want = 0, s_dc.picks = 0;
        if (!s_dc.asked)
            s_dc.done_t = M.now, s_dc.press_f = 0;        /* (the name stays its moment, then goes) */
        dc_say(dropped ? (s_dc.asked ? "the pick waiting is dropped: picked back to the loading"
                                     : "the pick waiting is dropped: picked back to the shown")
                       : "picked, already there:", c);
        return 1;
    }
    s_dc.want = c, s_dc.picks++, s_dc.press_f = app_frame_number();
    dc_say(dc_busy() ? "picked (a switch is under way: it comes after, once the D-pad rests)" : "picked (once the D-pad rests)", c);
    return 1;
}
/* the name's share shown: in over 0.2 s (D's EaseOut) from the burst's first pick, there until 1.6 s after its switch,
 * out over 0.35 s; at once with reduced motion */
static float dc_amount(void)
{
    if (!s_dc.named)
        return 0;
    const int on = s_dc.want || s_dc.asked;
    const double age = M.now - s_dc.done_t;
    if (!on && age >= 1.6 + 0.35)
        return 0;
    const float in = opt_reduced() ? 1.0f : ease_d(clamp01((float)((M.now - s_dc.in_t) / 0.2)));
    if (on || age < 1.6)
        return in;
    return opt_reduced() ? 0.0f : in * (1 - ease_in((float)((age - 1.6) / 0.35)));
}
/* The music each view asks for, the one place it is chosen (README.md "The title screen", its music): the title's own
 * (GX's title track) on the title view and from Back on the main page (its flight back), the course's (the demo race's
 * own, as before) from START and under every page. GX's menus play their own (the select screens' selector.adx): a
 * menu music of the game's would be chosen here. */
static int menu_music(void)
{
    if (!M.title_on)
        return SIM_DEMO_MUSIC_COURSE;
    /* (driving and its flights: the course's) */
    return (!M.tr_on && M.page == PAGE_TITLE) || (title_way() < 0 && !drive_side()) ? SIM_DEMO_MUSIC_TITLE : SIM_DEMO_MUSIC_COURSE;
}
static float title_ease(float x) { return bezier(clamp01(x), TI_EASE[0], TI_EASE[1], TI_EASE[2], TI_EASE[3]); }
static float smooth01(float x);
static void cw_update(void);   /* the course switch behind the menu (below) */
/* the flight's own clock: 0 at its start (the way out's starts once the main page's rows have begun to fold) */
static float fly_time(void) { return (float)(M.now - M.tr_t0) - (title_way() < 0 ? TI_OUT_AT : 0); }
/* a flight's seconds over a distance (Blender units, from the game's camera to the machine): longer the further, on a
 * log scale between title.near and title.far */
static float fly_seconds(float dist)
{
    const float k = clamp01(logf(fmaxf(dist, 1e-3f) / TI_NEAR) / logf(TI_FAR / TI_NEAR));
    return TI_FLY_NEAR_S + (TI_FLY_FAR_S - TI_FLY_NEAR_S) * k;
}
/* the main page's camera's distance from its look point (Blender units) */
static float main_reach(void)
{
    const page_t *m = &s_pages[PAGE_MAIN];
    float d[3];
    v3_sub(m->cam, m->look, d);
    return sqrtf(v3_dot(d, d));
}
/* the flight for a game camera this far from the machine (Blender units): one continuous move, longer the further */
static void fly_plan(float dist)
{
    M.fly_planned = 1;
    M.fly_s = fly_seconds(dist);
    fprintf(stderr, "menu: the title's flight %s: the game's camera %.0f units from the machine, %.2f s\n",
            title_way() < 0 ? "out" : "in", dist, M.fly_s);
}
/* the flight at its time t: the camera's share of the way from the game's camera (0) to the main page's (1) */
static float fly_now(float t)
{
    const int way = title_way();
    return way > 0 ? title_ease(t / M.fly_s) : way < 0 ? 1 - title_ease(t / M.fly_s) : 1;
}
/* the change's length when it is one of the title's flights (0 otherwise) */
static float title_end(void)
{
    const int way = title_way();
    return way > 0 ? M.fly_s : way < 0 ? TI_OUT_AT + M.fly_s + 0.5f * TI_BACK : 0;
}

/* the rows of the page arriving wait for the sweep: they open as the camera lands */
static float tr_delay(void)
{
    const float d = 0.92f * (title_way() > 0 ? M.fly_s : SW_S) - T_OPEN_AT;   /* the rows (placed for the pose) start once the camera is all but there */
    return (garage_way() || title_way() > 0) && d > 0 ? d : 0;
}
static float smooth01(float x)
{
    x = clamp01(x);
    return x * x * (3 - 2 * x);
}
/* how much of the garage shows (0 the race .. 1 the room) */
static float garage_amount(void)
{
    const int w = garage_way();
    if (w) {
        const float a = smooth01(((float)(M.now - M.tr_t0) / SW_S - SW_B0) / (SW_B1 - SW_B0));
        return w > 0 ? a : 1 - a;
    }
    if (M.tr_on)
        return in_garage(M.tr_from) && in_garage(M.tr_to) ? 1.0f : 0.0f;
    return in_garage(M.page) ? 1.0f : 0.0f;
}
/* the Garage page's camera is its station's at rest (the way in lands on it, the way out starts from it), and its anchor
 * place the stations' GARAGE (gui_draw draws it in 2D at GUI_ANCHOR_*): the main page's word glides there in the
 * camera's frame, at the station's lens shift, facing the camera */
static void garage_rest_camera(void)
{
    page_t *g = &s_pages[PAGE_GARAGE];
    gui_camera(M.now, 1, g->cam, g->look, &g->shift);
    const float a = M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f, D = 2.5f, tn = TAN_HALF_HFOV;
    const float nx = GUI_ANCHOR_X / (540.0f * a) - 1.0f, ny = 1.0f - GUI_ANCHOR_Y / 540.0f;
    g->anchor_at[0] = (nx + 2.0f * g->shift) * D * tn, g->anchor_at[1] = ny * D * tn / a, g->anchor_at[2] = -D;
    g->anchor_yaw = 0;
    g->anchor_scale = GUI_ANCHOR_SIZE * tn * D / (540.0f * a * s_pages[PAGE_MAIN].word_size);
}
/* Options' anchor place: OPTIONS where the stations' GARAGE stands (opt_draw draws it there at rest) */
static void options_rest_anchor(void)
{
    page_t *g = &s_pages[PAGE_OPTIONS];
    const float a = M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f, D = 2.5f, tn = TAN_HALF_HFOV;
    const float nx = GUI_ANCHOR_X / (540.0f * a) - 1.0f, ny = 1.0f - GUI_ANCHOR_Y / 540.0f;
    g->anchor_at[0] = (nx + 2.0f * g->shift) * D * tn, g->anchor_at[1] = ny * D * tn / a, g->anchor_at[2] = -D;
    g->anchor_yaw = 0;
    g->anchor_scale = GUI_ANCHOR_SIZE * tn * D / (540.0f * a * s_pages[PAGE_MAIN].word_size);
}
/* Practice's anchor place: PRACTICE where Options' OPTIONS stands (prk_draw draws it there at rest); Solo's word
 * glides there (its size Solo's rows') */
static void practice_rest_anchor(void)
{
    page_t *g = &s_pages[PAGE_PRACTICE];
    const float a = M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f, D = 2.5f, tn = TAN_HALF_HFOV;
    const float nx = GUI_ANCHOR_X / (540.0f * a) - 1.0f, ny = 1.0f - GUI_ANCHOR_Y / 540.0f;
    g->anchor_at[0] = (nx + 2.0f * g->shift) * D * tn, g->anchor_at[1] = ny * D * tn / a, g->anchor_at[2] = -D;
    g->anchor_yaw = 0;
    g->anchor_scale = GUI_ANCHOR_SIZE * tn * D / (540.0f * a * s_pages[PRACTICE_FROM].word_size);
}
/* into Practice (the main page's PRACTICE, or Solo's with MAIN_SOLO): the machine the Garage's build, as RACE's */
static void practice_open(void)
{
    garage_begin();
    progress_keep_build();
    race_build_ready = 1;
    prk_enter(M.now);
    practice_rest_anchor();
    M.pending_to = PAGE_PRACTICE, M.pending_at = M.now + T_ENTER;
}
/* Replays' anchor place: REPLAYS where Options' OPTIONS stands (mr_draw draws it there at rest) */
static void replays_rest_anchor(void)
{
    page_t *g = &s_pages[PAGE_REPLAYS];
    const float a = M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f, D = 2.5f, tn = TAN_HALF_HFOV;
    const float nx = GUI_ANCHOR_X / (540.0f * a) - 1.0f, ny = 1.0f - GUI_ANCHOR_Y / 540.0f;
    g->anchor_at[0] = (nx + 2.0f * g->shift) * D * tn, g->anchor_at[1] = ny * D * tn / a, g->anchor_at[2] = -D;
    g->anchor_yaw = 0;
    g->anchor_scale = GUI_ANCHOR_SIZE * tn * D / (540.0f * a * s_pages[PAGE_MAIN].word_size);
}
/* MODS' and BALANCE's anchor place, as Practice's: the word where Options' OPTIONS stands (mc_draw draws it there at
 * rest); CREATE's row glides there (its size CREATE's rows') */
static void create_rest_anchor(int pg)
{
    page_t *g = &s_pages[pg];
    const float a = M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f, D = 2.5f, tn = TAN_HALF_HFOV;
    const float nx = GUI_ANCHOR_X / (540.0f * a) - 1.0f, ny = 1.0f - GUI_ANCHOR_Y / 540.0f;
    g->anchor_at[0] = (nx + 2.0f * g->shift) * D * tn, g->anchor_at[1] = ny * D * tn / a, g->anchor_at[2] = -D;
    g->anchor_yaw = 0;
    g->anchor_scale = GUI_ANCHOR_SIZE * tn * D / (540.0f * a * s_pages[PAGE_CREATE].word_size);
}
/* Custom lobbies' anchor place: CUSTOM LOBBIES where Options' OPTIONS stands (mcl_draw draws it there at rest); Online's
 * word glides there (its size Online's rows') */
static void custom_rest_anchor(void)
{
    page_t *g = &s_pages[PAGE_CUSTOM];
    const float a = M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f, D = 2.5f, tn = TAN_HALF_HFOV;
    const float nx = GUI_ANCHOR_X / (540.0f * a) - 1.0f, ny = 1.0f - GUI_ANCHOR_Y / 540.0f;
    g->anchor_at[0] = (nx + 2.0f * g->shift) * D * tn, g->anchor_at[1] = ny * D * tn / a, g->anchor_at[2] = -D;
    g->anchor_yaw = 0;
    g->anchor_scale = GUI_ANCHOR_SIZE * tn * D / (540.0f * a * s_pages[PAGE_ONLINE].word_size);
}
/* Quick Play's flat page: its QUICK PLAY's place at rest (mqp_title_place), Online's word gliding there, as Custom's */
static void quick_rest_anchor(void)
{
    page_t *g = &s_pages[PAGE_QUICK];
    float x, y, size;
    mqp_title_place(&x, &y, &size);
    const float a = M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f, D = 2.5f, tn = TAN_HALF_HFOV;
    const float nx = x / (540.0f * a) - 1.0f, ny = 1.0f - y / 540.0f;
    g->anchor_at[0] = (nx + 2.0f * g->shift) * D * tn, g->anchor_at[1] = ny * D * tn / a, g->anchor_at[2] = -D;
    g->anchor_yaw = 0;
    g->anchor_scale = size * tn * D / (540.0f * a * s_pages[PAGE_ONLINE].word_size);
}
/* the item a Garage row edits (-1: none) */
static int garage_item(int pg, int row)
{
    static const int g[5] = {GARAGE_MACHINE, GARAGE_COLOUR, -1, GARAGE_SETTING, -1};
    static const int p[4] = {GARAGE_BODY, GARAGE_COCKPIT, GARAGE_BOOSTER, GARAGE_PILOT};
    return pg == PAGE_GARAGE && row < 5 ? g[row] : pg == PAGE_PARTS && row < 4 ? p[row] : -1;
}
static double s_saved_at = -1e9;
static void garage_values(void)
{
    snprintf(s_gv[0][0], 64, "%s", garage_rows_value(GARAGE_MACHINE));
    snprintf(s_gv[0][1], 64, "%s", garage_rows_value(GARAGE_COLOUR));
    snprintf(s_gv[0][2], 64, "%s", garage_rows_is_custom() ? garage_rows_value(GARAGE_PILOT) : "");
    snprintf(s_gv[0][3], 64, "%s", garage_rows_value(GARAGE_SETTING));
    snprintf(s_gv[0][4], 64, "%s", M.now - s_saved_at < 2.0 ? "Saved" : "");
    for (int i = 0; i < 4; i++)
        snprintf(s_gv[1][i], 64, "%s", garage_rows_value(garage_item(PAGE_PARTS, i)));
}
/* the turntable: still through the sweep (the stand's machine is the racing one's double while they blend), turning
 * once arrived, home again as the way out begins */
static void garage_spin(double dt)
{
    if (garage_way() < 0) {
        const float t = (float)(M.now - M.tr_t0) / (SW_S * SW_B0);
        s_spin = s_spin0 * (1 - ease_d(t)), s_spin_v = 0;
        return;
    }
    if (!in_garage(M.page) || garage_way() > 0) {
        s_spin = 0, s_spin_v = 0;
        return;
    }
    /* the Workshop's opened machine has a view of its own (owner 2026-11-17; menu_garage_ui.c "the opened machine's own
     * view"): the turntable eases to the angle that view chose and stands there, so the callouts stay put (owner
     * 2026-11-16), then back to the angle it had; its own turning from rest again, as its ease up */
    float stand;
    if (gui_stand_turn(M.now, s_spin, &stand)) {
        s_spin = fmodf(fmodf(stand, 360.0f) + 360.0f, 360.0f), s_spin_v = 0;
        return;
    }
    const float turn = gui_turn();                         /* (the Showroom's C-stick turns it: quicker to follow) */
    /* the EMBLEM station (owner 2026-11-18: "the machine also constantly turning doesn't help"): no turn of its own, it
     * eases to rest; only the player turns it, the C-stick and a pointer drag (taken as it comes, no speed after) */
    const int holds = gui_turn_holds();
    const float dragged = gui_turn_take();
    if (dragged != 0)
        s_spin = fmodf(fmodf(s_spin + dragged, 360.0f) + 360.0f, 360.0f), s_spin_v = 0;
    if (opt_reduced()) {   /* Options' Reduced motion: the turntable stands; only the player's own turn, at once */
        s_spin_v = turn;
        s_spin = fmodf(s_spin + s_spin_v * (float)dt, 360.0f);
        return;
    }
    const float want = (holds ? 0.0f : SW_SPIN) + turn;
    s_spin_v += (want - s_spin_v) * (float)(1.0 - exp(-dt / (turn != 0 ? 0.12 : holds ? 0.25 : 0.8)));
    if (holds && turn == 0 && fabsf(s_spin_v) < 0.05f)
        s_spin_v = 0;                                      /* (at rest: the angle stays exactly where it is) */
    s_spin = fmodf(fmodf(s_spin + s_spin_v * (float)dt, 360.0f) + 360.0f, 360.0f);
}

/* THE GARAGE's MACHINE CHANGE (render1-vk135; the owner 2026-11-23: "the Garage should be the same thing. The vehicle should
 * deconstruct/reconstruct when changing"; 2026-11-29: it replaces the Garage's spin, the whip of 2026-11-15). Every change of the
 * stand's models (CHOOSE's pick, a machine looked at, a part changed: the engine loads them into the next set at once and holds
 * it, garage_stand_pending) goes through THE ONE MACHINE CHANGE (app_sceneload.h app_machine_change): the old machine un-builds
 * into the room, the new set is shown once it is gone (garage_stand_flip), and the new one builds out of it. Colours and paint on
 * the same models change at once (no new set). The room not shown, or on its way out: nothing held, a set waiting shown at once
 * (and a change running builds in on it). Nothing drawn (Classic, a headless run): shown at once. */
__attribute__((weak)) int app_machine_change(uint32_t mark, int waiting);
__attribute__((weak)) void app_machine_change_swapped(void);
static float garage_amount(void);
static void garage_change(void)
{
    const int shown = garage_way() >= 0 && garage_amount() > 0 && M.on && app_machine_change;
    if (!shown) {
        const int waiting = garage_stand_pending();
        garage_stand_hold(0);                              /* (a set waiting: shown at once) */
        if (waiting && app_machine_change_swapped)
            app_machine_change_swapped();
        return;
    }
    garage_stand_hold(1);
    if (!garage_stand_pending())
        return;
    const int r = app_machine_change(MENU_MARK(4), 1);
    if (r != 0) {                                          /* gone (or nothing drawn): the new machine, then its build */
        garage_stand_flip();
        if (r > 0)
            app_machine_change_swapped();
    }
}

/* the online pages' words each update (menu_online.c) */
static void online_rows(double seconds)
{
    (void)seconds;
    const int shown = online_page(M.page) || (M.tr_on && (online_page(M.tr_to) || online_page(M.tr_from)));
    mo_frame(M.now, shown);
    mcl_frame(M.now, M.page == PAGE_CUSTOM || (M.tr_on && (M.tr_to == PAGE_CUSTOM || M.tr_from == PAGE_CUSTOM)));
    for (int i = 0; i < 2; i++)
        s_online_desc[i] = mo_online_line(i), s_pages[PAGE_ONLINE].row[i].desc = s_online_desc[i];
    mqp_frame(M.now, (M.page == PAGE_QUICK || (M.tr_on && (M.tr_to == PAGE_QUICK || M.tr_from == PAGE_QUICK))));   /* (drawn at all: arriving, standing, leaving) */
}

/* The race's sounds (app_sound.c, the race's sounds under the menus): while the menu shows, its demo race plays its
 * music alone; its race sounds come back while the player drives it (menu_race_sounds, the one switch) and in every
 * race the menu hides for. Tests: DEMO_RACE_SOUNDS=A[,B] drives from A s of the menu's time to B s. */
__attribute__((weak)) void app_sound_race_sounds(int heard);
static int s_driving;
void menu_race_sounds(int on) { s_driving = on != 0; }
static void race_sounds_frame(void)
{
    static double on_at = -1, off_at = -1;
    static int test = -1, was = -1;
    if (test < 0) {
        const char *t = getenv("DEMO_RACE_SOUNDS");
        test = t && *t && sscanf(t, "%lf,%lf", &on_at, &off_at) >= 1;
    }
    if (test && M.on)
        s_driving = M.now >= on_at && (off_at < 0 || M.now < off_at);
    const int heard = !M.on || s_driving;
    if (heard != was)
        fprintf(stderr, "menu: sounds: the race's sounds %s\n", heard ? (M.on ? "on: the player drives the demo" : "on: a race")
                                                                    : "off: the menu's demo plays its music alone"),
            was = heard;
    if (app_sound_race_sounds)
        app_sound_race_sounds(heard);
}

/* app_music.c: the music engine (the demo's music, the playlists, the courses' music on the host's player; weak: a
 * menu built without the app has none) */
__attribute__((weak)) void app_music_frame(int title);
/* the chat box belongs on the screen now (menu_social.c ms_frame): over the menu's pages one of its pages, or a change
 * from or to one (never faded with the change: it keeps its own clock); over a race always (the box's own rule: a
 * lobby's race, Chat in races) */
static int chat_placed(void)
{
    if (!M.on)
        return 1;
    return chat_page(M.page) || (M.tr_on && (chat_page(M.tr_to) || chat_page(M.tr_from)));
}
static double s_rs_now;   /* "A replay's start" (menu_overlay) and Now playing: a clock that runs in races too (the menu's stands there) */
void menu_update(double seconds)
{
    race_sounds_frame();
    s_rs_now += seconds;
    const uint32_t hint_pr = s_hint_press;
    s_hint_press = 0;
    if (!M.on && M.arena && M.atlas_ok)
        mo_chat_frame();                                   /* (the menu's own update stands: the chat's lines go on) */
    ms_frame(M.on, chat_placed(), M.pressed & menu_pad_takes(PO_CHAT));   /* the chat box, every frame (menu_social.c) */
    if (!M.on)   /* the lobby page C over a watched race (menu_lobby.c): the spectate column's share (app_padowner.c R_WATCH) */
        ml_watch_update(s_rs_now, (M.pressed | hint_pr) & menu_pad_takes(PO_WATCH), (M.held | mo_hint_held()) & menu_pad_takes(PO_WATCH), seconds);
    if (!M.on) {
        if (app_music_frame)   /* a race of the menu's (Solo, Practice, online): the course's music as the player set it */
            app_music_frame(0);
        if (menu_tv) {   /* (Piconet TV: no page ever, so the demo's music hand-over runs here: its own music faded out
                          * by the game's fade once the TV's music is given it, as under the pages; a demo race only) */
            const char *said = sim_demo_music_switch();
            if (said)
                fprintf(stderr, "menu: music: %s\n", said);
        }
        return;
    }
    M.now += seconds;
    {   /* one log line at each page change, always (a log's rows by page name: fzr2/LEFT.md) */
        static int s_logged_page = -1;
        if (M.page != s_logged_page)
            fprintf(stderr, "menu: page %s\n", menu_page_key(M.page)), s_logged_page = M.page;
    }
    title_art_clock(M.now);                                /* the logo fire's time base (menu_titleart.c) */
    {   /* (render1-vk125) every course's track read ahead (menu_trackmap.c, its own thread, one at a time): a course's
         * card has its track from its first frame wherever one shows (the course pick, the lobby's vote) */
        static uint32_t all[CPK_COURSES_MAX];
        static int n = -1;
        if (n < 0)
            n = cpk_all_courses(all, CPK_COURSES_MAX);
        trackmap_prepare(all, n);
    }
    cw_update();
    mui_test_update(seconds);
    if (opt_reduced()) {                                   /* reduced motion: a change is at once */
        if (M.pending_to >= 0)
            M.pending_at = M.now;
        if (M.tr_on)
            M.tr_t0 = M.now - 100.0;
    }
    if (M.pending_to >= 0 && M.now >= M.pending_at) {
        start_change(M.pending_to);
        M.pending_to = -1;
    }
    if (M.tr_on && M.now - M.tr_t0 >= tr_delay() + T_TITLE_IN + T_TITLE + 0.02 && M.now - M.tr_t0 >= (garage_way() ? SW_S : 0)
        && M.now - M.tr_t0 >= title_end()) {
        if (title_way())
            fprintf(stderr, "menu: the title's flight %s ended\n", title_way() < 0 ? "out" : "in");
        M.page = M.tr_to;
        M.tr_on = 0;
        if (M.page == PAGE_DRIVE && M.drive_back)          /* START came during the flight out: back at once, so the */
            drive_end("START during the flight out: the flight back starts as it lands, the seat stays the CPU's");
    }                                                      /* seat is never the pad's (menu_drive_seated never 1) */
    if (M.title_on) {   /* the game's camera: the TV camera under the title and its flights, the chase camera under the pages */
        sim_demo_camera(title_shown() && !drive_side());
        if (sim_demo_camera_switch())
            fprintf(stderr, "menu: the game's camera is now the %s (fn_1_5370)\n", title_shown() && !drive_side() ? "title's TV camera" : "chase camera");
    }
    {   /* the music (sim_demo.h, the demo's music): the one the view asks for, handed over by the game's own calls */
        sim_demo_music(menu_music() == SIM_DEMO_MUSIC_TITLE);
        if (app_music_frame)   /* (first: it gives the demo's races the host's track, sim_demo_music_pick) */
            app_music_frame(menu_music() == SIM_DEMO_MUSIC_TITLE);
        const char *said = sim_demo_music_switch();
        if (said)
            fprintf(stderr, "menu: music: %s\n", said);
    }
    if (s_race_back)
        race_back();
    online_rows(seconds);
    if (garage_ready())
        garage_frame();
    garage_spin(seconds);
    garage_change();
    garage_values();
    race_values();
    mta_values_now();                                      /* TIME ATTACK's rows (menu_timeattack.c) */
    mgp_values_now();                                      /* GRAND PRIX's rows (menu_grandprix.c) */
    if (M.page == PAGE_CREATE || M.pending_to == PAGE_CREATE || (M.tr_on && (M.tr_to == PAGE_CREATE || M.tr_from == PAGE_CREATE)))
        for (int i = 0; i < 2; i++)                        /* CREATE's rows' values (menu_create.c) */
            snprintf(s_create_desc[i], sizeof s_create_desc[i], "%s", mc_row_value(i));
    eimp_frame(M.now);                                     /* emblem imports: files, pastes, drops (menu_emblem_import.h) */
    uint32_t pr = M.pressed | hint_pr;
    M.pressed = 0;
    if (wb_page_held())                                    /* (the way back's page after the race not in yet: no input) */
        pr = 0, s_click_row = -1;
    /* a held direction's repeats (menu_ui.h, the menu's one repeat): the sliders and steppers take them, beside the
     * press; tracked under a change too (a press there and held on repeats after it) */
    const uint32_t rep = mui_repeat_update(&M.rep, M.held, pr, M.now);
    static int s_repeat_log = -1;                          /* MENU_REPEAT_LOG=1 (a test): each repeat said */
    if (s_repeat_log < 0)
        s_repeat_log = getenv("MENU_REPEAT_LOG") != NULL;
    if (rep && s_repeat_log)
        fprintf(stderr, "menu: repeat at %.3f s: %s%s%s%s (page %d)\n", M.now, rep & MENU_BTN_UP ? "up " : "",
                rep & MENU_BTN_DOWN ? "down " : "", rep & MENU_BTN_LEFT ? "left " : "", rep & MENU_BTN_RIGHT ? "right " : "",
                M.page);
    dc_frame();                                            /* the D-pad's course: a switch done, the next pick asked */
    dl_frame();                                            /* driving through a load: its whole, the ease, the hand-back */
    hover_take();                                          /* (the pointer's hover first: a click's row is hovered anyway) */
    /* a modal takes its ids' clicks only while it is open: closed, its range is a page's again (Replays' rows are
     * 0x4000 + line, the question's 0x4000-0x40FF; a click on one of the first 256 replays was lost) */
    if (mcf_asking() >= 0 && mcf_owns(s_click_row))        /* the question's (menu_confirm.c) */
        mcf_click(s_click_row, s_click_btn), s_click_row = -1;
    if (mpk_open_now() && mpk_owns(s_click_row))           /* the demo picker's (menu_picker.c) */
        mpk_click(s_click_row, s_click_btn), s_click_row = -1;
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && M.page == PAGE_GARAGE)
        gui_click(s_click_row, s_click_btn), s_click_row = -1;
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && M.page == PAGE_OPTIONS)
        opt_click(s_click_row, s_click_btn), s_click_row = -1;
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && M.page == PAGE_PRACTICE)
        prk_click(s_click_row, s_click_btn), s_click_row = -1;
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && race_pick_open())   /* RACE's machine picker */
        mpick_sheet_click(&s_race_pick, s_click_row, s_click_btn, M.now), s_click_row = -1;
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && M.page == PAGE_REPLAYS)
        mr_click(s_click_row, s_click_btn), s_click_row = -1;
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && create_flat(M.page) >= 0)
        mc_click(create_flat(M.page), s_click_row, s_click_btn), s_click_row = -1;
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && M.page == PAGE_TITLE)
        pr |= s_click_btn, s_click_row = -1;               /* a click anywhere on the title */
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && M.page == PAGE_CUSTOM)
        mcl_click(s_click_row, s_click_btn), s_click_row = -1;
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && quick_flat(M.page))
        mqp_click(s_click_row, s_click_btn), s_click_row = -1;
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && M.page == PAGE_LOBBY) {
        if (mcl_edit_shown())
            mcl_click(s_click_row, s_click_btn);           /* the host's Edit rules over the page (menu_custom.c) */
        else if (mo_sheet_now())
            mo_sheet_click(s_click_row, s_click_btn);      /* the machine choice's sheet: a machine, a shelf, a hint */
        else if (s_click_btn == MENU_BTN_OK)
            mo_lobby_click(s_click_row);                   /* a vote, a machine, READY, CPU RACERS */
        s_click_row = -1;
    }
    if (s_click_row == ITEM_STATS && M.page == PAGE_MAIN) {   /* a click on Stats: the next pack (right: the one before) */
        if (!M.tr_on && M.pending_to < 0 && stats_now() && menu_stats_step)
            menu_stats_step(s_click_btn == MENU_BTN_BACK ? -1 : 1);
        s_click_row = -1;
    }
    if (s_click_row == ITEM_CLASSIC && M.page == PAGE_MAIN) {   /* a click on Classic: focused, and A on it */
        if (!M.tr_on && M.pending_to < 0 && s_click_btn == MENU_BTN_OK)
            classic_focus(1), pr |= MENU_BTN_OK;
        s_click_row = -1;
    }
    if (s_click_row == HINT_DRIVE && !M.tr_on && M.pending_to < 0 && M.page == PAGE_MAIN && s_click_btn == MENU_BTN_OK)
        pr |= MENU_BTN_X, s_click_row = -1;                /* a click on the main page's X Drive */
    if (s_click_row == HINT_PICKER && !M.tr_on && M.pending_to < 0 && M.page == PAGE_MAIN && s_click_btn == MENU_BTN_OK)
        pr |= MENU_BTN_Y, s_click_row = -1;                /* ... and on its Y hint */
    if (s_click_row == HINT_COURSE && !M.tr_on && M.pending_to < 0 && M.page == PAGE_MAIN) {
        classic_focus(0);                                  /* ... and on its D-pad Course: the next (right: the one before) */
        pr |= s_click_btn == MENU_BTN_BACK ? MENU_BTN_DLEFT : MENU_BTN_DRIGHT, s_click_row = -1;
    }
    int np_click = 0;                                     /* ... and on Now playing: Course & Music on its MUSIC tab */
    if (s_click_row == ITEM_PLAYING && !M.tr_on && M.pending_to < 0 && M.page == PAGE_MAIN && s_click_btn == MENU_BTN_OK)
        pr |= MENU_BTN_Y, np_click = 1, s_click_row = -1;
    if (s_click_row >= 0 && !M.tr_on && M.pending_to < 0 && s_click_row < s_pages[M.page].rows) {
        if (M.page == PAGE_MAIN)
            classic_focus(0);                              /* (a row clicked: the rows' focus again) */
        if (s_click_row != M.hover[M.page])
            set_hover(M.page, s_click_row, 1);
        pr |= s_click_btn;
    }
    s_click_row = -1, s_click_btn = 0;
    if (M.tr_on && M.tr_to == PAGE_DRIVE && M.drive && (pr & MENU_BTN_START) && !M.drive_back) {
        M.drive_back = 1;                                  /* (kept: taken as the flight lands, menu_update) */
        fprintf(stderr, "menu: START during the drive's flight out: kept for its landing\n");
    }
    /* a change of page under way takes no input; a press made during it (A B X Y START: the landing page's hints are drawn
     * from its start) is KEPT for the landing page's first frame, the last one made (render1-vk166, flow-map.md: a press
     * on a hint shown was lost in the 1.6 s flight back from the drive) */
    static uint32_t s_flight_pr;
    enum { FLIGHT_KEPT = MENU_BTN_OK | MENU_BTN_BACK | MENU_BTN_X | MENU_BTN_Y | MENU_BTN_START };
    if (M.tr_on || M.pending_to >= 0) {
        if ((pr & FLIGHT_KEPT) && !M.drive_back)
            s_flight_pr = pr & FLIGHT_KEPT;
        return;
    }
    if (s_flight_pr) {
        fprintf(stderr, "menu: a press made during the page's change (%x) taken at its landing\n", (unsigned)s_flight_pr);
        pr |= s_flight_pr, s_flight_pr = 0;
    }
    if (M.page == PAGE_MAIN && eimp_picture_waiting() && garage_ready() && !M.drive_wait && mcf_asking() < 0 &&
        !mpk_open_now()) {
        /* a picture came in (a drop, a paste, a file opened): the Garage as its row opens it, then its EMBLEM station
         * on the picture (menu_garage_ui.c) */
        garage_begin();
        progress_keep_build();
        gui_enter(M.now);
        garage_rest_camera();
        M.pending_to = PAGE_GARAGE, M.pending_at = M.now + T_ENTER;
        fprintf(stderr, "menu: a picture came in: the Garage opens on its EMBLEM station\n");
        return;
    }
    if (M.drive_wait) {                                    /* X taken, a course switch first (drive_later) */
        if (M.page != PAGE_MAIN || (pr & ~MENU_BTN_X) || mpk_open_now() || mcf_asking() >= 0) {
            M.drive_wait = 0;
            fprintf(stderr, "menu: the drive asked by X is let go (another press or page)\n");
            if (pr & (MENU_BTN_START | MENU_BTN_BACK))
                return;                                    /* (START or B: the drive's own way back, taken by it) */
        } else if (!drive_later() || M.now - M.drive_wait_t0 > DRIVE_WAIT_MAX) {
            M.drive_wait = 0;
            if (menu_drive_ok && menu_drive_ok())
                drive_begin(drive_later() ? "X: the course switch still not done: the player drives the race shown"
                                          : "X: the course switch is done: the player drives the followed seat");
            else
                fprintf(stderr, "menu: the drive asked by X cannot start now: let go\n");
            return;
        }
    }
    if (mcf_asking() >= 0) {                               /* a question open (menu_confirm.c) takes the buttons */
        int id = -1;
        const int r = mcf_update(M.now, pr, &id);
        if (r != MCF_NONE && id == CONFIRM_EXIT) {
            exit_set(r == MCF_YES ? EXIT_CHOSEN : EXIT_NO);
            if (s_exit == EXIT_CHOSEN)
                fprintf(stderr, "menu: EXIT chosen: the program closes\n");
        }
        return;
    }
    /* the course picker's piece (menu_picker.c): Course & Music by Y on the main page (not while Social is open), or a
     * page's course choice (Practice's and RACE's Course rows); open, it takes the buttons (the race and the camera go on
     * under it), on the page it was opened over only */
    if (mpk_open_now()) {
        if (M.page != s_pick_page)
            mpk_cancel();
        else {
            mpk_update(M.now, pr | (rep & (MENU_BTN_UP | MENU_BTN_DOWN)), M.held);
            return;
        }
    }
    if (M.page == PAGE_MAIN && (pr & MENU_BTN_Y) && !ms_typing()) {
        if (np_click)
            mpk_open_music(M.now);
        else
            mpk_open(M.now);
        s_pick_page = PAGE_MAIN;
        return;
    }
    /* Social (menu_social.c): Tab or a pad's Z opens it, Enter types in chat, on the pages over the race; open, it takes
     * the buttons */
    /* (a pad's Z is the chat's key and Z too: where the page shown uses Z itself, the lobby's MACHINE sheet's "All 41",
     * it is the page's. pick-1: on 0.7.33 and chatkey-1 the sheet's own hint "Z All 41" opened the chat and the pad's
     * presses went there, so the player's machine was never chosen) */
    const uint32_t chat_pr = (pr & MENU_BTN_Z) && M.page == PAGE_LOBBY && mo_sheet_uses_z() ? pr & ~MENU_BTN_SOCIAL : pr;
    if (ms_update(M.now, chat_pr, M.held, seconds, chat_page(M.page)))
        return;
    pr &= ~MENU_BTN_ENTER;
    if (M.page == PAGE_LOBBY && s_lobby_custom && mo_view() && !mo_view()->in_lobby && !mo_view()->awaiting) {
        s_lobby_custom = 0;                                /* a custom lobby left by the host's Kick, or closed: the
                                                            * browser, its notice saying why */
        mcl_enter(M.now);
        custom_rest_anchor();
        start_change(PAGE_CUSTOM);
        return;
    }
    if (M.page == PAGE_LOBBY && mcl_edit_shown()) {        /* the host's Edit rules over the page (menu_custom.c) */
        mcl_edit_update(M.now, pr, M.held, rep);
        return;
    }
    if (M.page == PAGE_LOBBY && (pr & MENU_BTN_X) && lobby_drive_may()) {
        /* X on the column: the player drives the menu's race, the lobby's wait (section "Driving in the lobby") */
        drive_begin("X on the lobby's column: the player drives the menu's race");
        return;
    }
    if (M.page == PAGE_LOBBY) {                            /* the lobby's page (menu_online.c) */
        /* (its race has started and waits for its go behind the demo, app_races.h app_races_gate_wait: no way out
         * of the lobby from here, the cut is a moment away) */
        /* (B held over the watched race: the race has handed back, the page leaves as its own hold would) */
        const int r = s_watch_leave ? (s_watch_leave = 0, mo_lobby_leave())
                    : mo_lobby_update(M.now, pr, (M.held | mo_hint_held()) & (mo_strip_race_started() ? ~(uint32_t)MENU_BTN_BACK : ~0u), seconds);
        if (r == MO_LEAVE && s_lobby_custom) {             /* B held in a custom lobby: back to the browser */
            s_lobby_custom = 0;
            mcl_enter(M.now);
            custom_rest_anchor();
            start_change(PAGE_CUSTOM);
        } else if (r == MO_LEAVE) {                        /* B held: out of the lobby, back to Quick Play on its row */
            mqp_enter(M.now, mo_left_lobby()), quick_rest_anchor();
            start_change(PAGE_QUICK);
        } else if (r == MO_GARAGE && garage_ready() && !mo_strip_close()) {   /* Y: the Garage, and back to the lobby
                                                                              * after it (not with the race this near) */
            garage_begin();
            progress_keep_build();
            gui_enter(M.now);
            garage_rest_camera();
            s_garage_back = PAGE_LOBBY;
            M.pending_to = PAGE_GARAGE, M.pending_at = M.now + T_ENTER;
        }
        return;
    }
    if (M.page == PAGE_GARAGE && s_garage_back == PAGE_LOBBY && mo_strip_close()) {
        /* the lobby's race is near (or has started): the Garage closes by itself, as START leaves it, and the build edited
         * is the machine raced (mo_racer_changed: the machine choice, at once); a colour being set is kept as A keeps
         * it. A race already started has its machines: the build is only kept for the next (the demo hands back now) */
        const int started = mo_strip_race_started();
        gui_leave_now();
        if (started)
            garage_keep_edit();
        else
            garage_race();
        garage_rest_camera();
        start_change(PAGE_LOBBY);
        mo_racer_changed(), mo_lobby_enter(M.now);
        s_garage_back = PAGE_MAIN;
        fprintf(stderr, "menu: the lobby's race %s: the Garage closes by itself, back to the lobby%s\n",
                started ? "has started" : "is near", started ? " (the build kept for the next race)" : "");
        return;
    }
    if (M.page == PAGE_GARAGE) {                           /* the Garage's stations (menu_garage_ui.c) */
        if (gui_update(M.now, pr, M.held, rep) == GUI_LEAVE) {
            garage_race();                                 /* the followed seat races the build (the demo only) */
            garage_rest_camera();                          /* the way out starts from the station shown */
            start_change(s_garage_back);
            if (s_garage_back == PAGE_LOBBY)
                mo_racer_changed(), mo_lobby_enter(M.now);   /* (garage_race kept the build: the server's next) */
            s_garage_back = PAGE_MAIN;
        } else
            garage_rest_camera();
        M.hover[PAGE_GARAGE] = gui_station();
        return;
    }
    if (M.page == PAGE_OPTIONS) {                          /* Options' pages (menu_options.c) */
        options_rest_anchor();
        if (opt_update(M.now, pr, M.held, rep) == GUI_LEAVE || opt_leave_asked())
            start_change(PAGE_MAIN);
        return;
    }
    if (race_pick_open()) {                                /* RACE's MACHINE row: the machine picker (menu_mpick.h) */
        const int r = mpick_sheet_update(&s_race_pick, M.now, pr);
        if (r == MPICK_SHEET_PICKED && mpick_focus(&s_race_pick.p, NULL))
            mpick_use(mpick_focus(&s_race_pick.p, NULL), NULL);
        if (r == MPICK_SHEET_PICKED || r == MPICK_SHEET_CLOSED)
            s_race_pick.open = 0;
        return;
    }
    if (M.page == PAGE_PRACTICE) {                         /* Practice (menu_practice.c) */
        practice_rest_anchor();
        if (prk_update(M.now, pr, M.held, rep) == GUI_LEAVE || prk_leave_asked())
            start_change(PRACTICE_FROM);
        else if (prk_asked())
            s_practice_race = 1, s_after_row = -1;
        if (mpk_open_now())
            s_pick_page = PAGE_PRACTICE;                   /* (its Course row opened the course picker) */
        return;
    }
    if (M.page == PAGE_CUSTOM) {                           /* Custom lobbies (menu_custom.c) */
        custom_rest_anchor();
        const int r = mcl_update(M.now, pr, M.held, rep);
        if (r == MCL_LEAVE || mcl_leave_asked())
            start_change(PAGE_ONLINE);
        else if (r == MCL_LOBBY) {                         /* the lobby made or joined: its page */
            s_lobby_custom = 1;
            mo_lobby_enter(M.now);
            start_change(PAGE_LOBBY);
        }
        return;
    }
    if (quick_flat(M.page)) {                              /* Quick Play (menu_quick.c) */
        quick_rest_anchor();
        const int r = mqp_update(M.now, pr, M.held, rep);
        if (r == MQP_LEAVE)
            start_change(PAGE_ONLINE);
        else if (r == MQP_LOBBY) {                         /* a lobby asked for: its page (the menu's change, as before) */
            menu_hero_join(mqp_joined());   /* (the live lobby view hands over: app_hero_handover, the scene load's hook) */
            s_lobby_custom = 0;
            mo_lobby_enter(M.now);
            M.pending_to = PAGE_LOBBY, M.pending_at = M.now + T_ENTER;
        }
        return;
    }
    if (M.page == PAGE_REPLAYS) {                          /* Replays (menu_replays.c) */
        replays_rest_anchor();
        if (mr_update(M.now, pr, M.held, rep) == GUI_LEAVE || mr_leave_asked())
            start_change(PAGE_MAIN);
        return;
    }
    if (create_flat(M.page) >= 0) {                        /* MODS, BALANCE (menu_create.c) */
        create_rest_anchor(M.page);
        const int r = mc_update(create_flat(M.page), M.now, pr, M.held, rep);
        if (r == GUI_LEAVE)
            start_change(PAGE_CREATE);
        else if (r == MC_TO_BALANCE && M.page == PAGE_MODS) {   /* a card's Show pack: the Balance page at its pack */
            mc_enter(MC_PAGE_BALANCE, M.now);
            create_rest_anchor(PAGE_BALANCE);
            start_change(PAGE_BALANCE);
        }
        return;
    }
    if (M.page == PAGE_DRIVE) {                            /* the drive, from the main page or the lobby's column */
        drive_update(pr, rep, seconds);
        return;
    }
    /* X on the main page: the player drives the followed seat where it is (before OK: the keyboard's X key is also
     * the keyboard pad's A); the program says whether it can now (the demo's race running, no hand-back asked). A course
     * switch the player asked for comes first (drive_later): X is taken at once (the hint says so) and the drive starts
     * once the switch is done, on the new course's machine; the flights never overlap a cut */
    if (M.page == PAGE_MAIN && (pr & (MENU_BTN_L | MENU_BTN_R)) && stats_now() && menu_stats_step) {
        menu_stats_step((pr & MENU_BTN_R) ? 1 : -1);   /* L and R: Stats, the pack before or the next */
        return;
    }
    if (M.page == PAGE_MAIN && (pr & MENU_BTN_X)) {
        if (drive_later()) {
            if (!M.drive_wait)
                fprintf(stderr, "menu: X: the drive waits for the course switch the player asked for\n");
            M.drive_wait = 1, M.drive_wait_t0 = M.now;
        } else if (menu_drive_ok && menu_drive_ok())
            drive_begin("X: the player drives the followed seat");
        return;
    }
    if (M.page == PAGE_TITLE) {                            /* START (the pad's Start or A, Space, a click; never Enter:
                                                            * the chat's key) */
        if (pr & (MENU_BTN_OK | MENU_BTN_START)) {
            M.press_t0 = M.now, M.press_page = PAGE_TITLE, M.press_row = 0;
            fly_plan(M.game.ok ? M.game_dist : 0);
            start_change(PAGE_MAIN);
        }
        return;
    }
    if (M.page == PAGE_MAIN && !s_classic.on && dc_keys(pr, rep))
        return;                                            /* (the D-pad's Left and Right: the course) */
    if (M.page == PAGE_MAIN && classic_keys(pr))
        return;                                            /* (Right to Classic; on it, A starts it, Left, Down or B back) */
    const page_t *p = &s_pages[M.page];
    const int h = M.hover[M.page];
    if (((pr | rep) & MENU_BTN_UP) && h > 0)               /* (held: the rows go on, as every list's: menu_ui.h's repeat) */
        set_hover(M.page, h - 1, 1);
    else if (((pr | rep) & MENU_BTN_DOWN) && h < p->rows - 1)
        set_hover(M.page, h + 1, 1);
    else if (pr & MENU_BTN_OK) {
        M.press_t0 = M.now, M.press_page = M.page, M.press_row = h;
        if (M.page == PAGE_MAIN && h == ROW_PRACTICE && MAIN_SOLO)
            M.pending_to = PAGE_SOLO, M.pending_at = M.now + T_ENTER;
        else if (M.page == PAGE_MAIN && h == ROW_PRACTICE && garage_ready())
            practice_open();                               /* PRACTICE: the Practice page itself */
        else if (M.page == PAGE_SOLO && solo_id(h) == SOLO_RACE && garage_ready()) {
            garage_begin();                                /* the build: the Garage's (begun from the followed seat's) */
            progress_keep_build();                         /* (one the player owns, with the progression followed) */
            race_build_ready = 1;
            M.pending_to = PAGE_RACE, M.pending_at = M.now + T_ENTER;
        } else if (M.page == PAGE_SOLO && solo_id(h) == SOLO_TIMEATTACK && garage_ready()) {
            garage_begin();                                /* TIME ATTACK: the machine the Garage's build, as RACE's */
            progress_keep_build();
            race_build_ready = 1;                          /* (the build raced the followed seat's after it: race_back) */
            mta_enter();
            M.pending_to = PAGE_TIMEATTACK, M.pending_at = M.now + T_ENTER;
        } else if (M.page == PAGE_TIMEATTACK && !mta_asked()) {
            const int r = mta_ok(h, M.now);                /* (menu_timeattack.c: the course picker, or START) */
            if (r == 1)
                s_pick_page = PAGE_TIMEATTACK;
            else if (r == 2) {
                garage_build gb;                           /* MACHINE: A opens RACE's machine picker */
                garage_get(&gb);
                mpick_sheet_open(&s_race_pick, "MACHINE", &gb, NULL, RACE_PICK_HITS, M.now);
            }
        } else if (M.page == PAGE_SOLO && solo_id(h) == SOLO_GRANDPRIX && garage_ready()) {
            garage_begin();                                /* GRAND PRIX: the machine the Garage's build, as RACE's */
            progress_keep_build();
            mgp_enter();
            M.pending_to = PAGE_GRANDPRIX, M.pending_at = M.now + T_ENTER;
        } else if (M.page == PAGE_GRANDPRIX && !mgp_asked()) {
            if (mgp_ok(h) == 2) {                          /* MACHINE: A opens RACE's machine picker */
                garage_build gb;
                garage_get(&gb);
                mpick_sheet_open(&s_race_pick, "MACHINE", &gb, NULL, RACE_PICK_HITS, M.now);
            }
        } else if (M.page == PAGE_SOLO && solo_id(h) == SOLO_PRACTICE && garage_ready()) {
            practice_open();
        } else if (M.page == PAGE_RACE && h == 1 && !s_race_asked && garage_ready()) {
            garage_build gb;                               /* MACHINE: A opens the machine picker */
            garage_get(&gb);
            mpick_sheet_open(&s_race_pick, "MACHINE", &gb, NULL, RACE_PICK_HITS, M.now);
        } else if (M.page == PAGE_RACE && h == RACE_ROW_START && !s_race_asked)
            s_race_asked = 1, s_practice_race = 0;         /* the program takes it (menu_race_take) */
        else if (M.page == PAGE_RACE && h == 0 && !s_race_asked)
            race_course_pick();                            /* the course picker (menu_coursepick.h) */
        else if (M.page == PAGE_RACE && h < RACE_ROW_START && !s_race_asked)
            race_row_keys(h, MENU_BTN_OK, 0);              /* (a setting row's A: the next value, menu_setrow.h) */
        else if (M.page == PAGE_AFTER && h < 2 && !s_race_asked && !prk_asked() && race_build_ready) {
            if (s_practice_race)                           /* Practice's: the same mode again (NEXT COURSE: its next) */
                prk_ask_again(h == 1);
            else {
                if (h == 1)                                /* NEXT COURSE: the RACE page's course steps on with it */
                    s_race_course = (s_race_course + 1) % race_courses_n();
                s_race_asked = 1;
            }
            s_after_row = h;
        } else if (M.page == PAGE_AFTER && h == 2 && !s_race_asked && !prk_asked())
            start_change(PAGE_MAIN);
        else if (M.page == PAGE_MAIN && h == ROW_EXIT && s_exit == EXIT_NO)
            exit_set(EXIT_ASKING);                         /* the question (menu_confirm.c) */
        else if (M.page == PAGE_MAIN && h == ROW_ONLINE)
            M.pending_to = PAGE_ONLINE, M.pending_at = M.now + T_ENTER;
        else if (M.page == PAGE_ONLINE && h == 0 && mo_server() >= 2 && mo_rejoin_offered() && mo_quick_join(-1)) {
            s_lobby_custom = 0;                            /* a race of theirs runs: straight to its lobby (REJOIN there) */
            mo_lobby_enter(M.now);
            M.pending_to = PAGE_LOBBY, M.pending_at = M.now + T_ENTER;
        }
        else if (M.page == PAGE_ONLINE && h == 0 && mo_server() >= 2) {
            mqp_enter(M.now, NULL), quick_rest_anchor();
            M.pending_to = PAGE_QUICK, M.pending_at = M.now + T_ENTER;
        }
        else if (M.page == PAGE_ONLINE && h == 1 && mo_server() >= 1) {   /* CUSTOM LOBBIES (menu_custom.c) */
            mcl_enter(M.now);
            custom_rest_anchor();
            M.pending_to = PAGE_CUSTOM, M.pending_at = M.now + T_ENTER;
        }
        else if (M.page == PAGE_MAIN && h == ROW_CREATE)
            M.pending_to = PAGE_CREATE, M.pending_at = M.now + T_ENTER;
        else if (M.page == PAGE_CREATE && create_flat(PAGE_MODS + h) >= 0) {   /* MODS, BALANCE: a flat page each */
            mc_enter(create_flat(PAGE_MODS + h), M.now);
            create_rest_anchor(PAGE_MODS + h);
            M.pending_to = PAGE_MODS + h, M.pending_at = M.now + T_ENTER;
        }
        else if (M.page == PAGE_MAIN && h == ROW_REPLAYS) {
            mr_enter(M.now, NULL);
            replays_rest_anchor();
            M.pending_to = PAGE_REPLAYS, M.pending_at = M.now + T_ENTER;
        }
        else if (M.page == PAGE_MAIN && h == ROW_OPTIONS) {
            opt_enter(M.now);
            options_rest_anchor();
            M.pending_to = PAGE_OPTIONS, M.pending_at = M.now + T_ENTER;
        }
        else if (M.page == PAGE_MAIN && h == ROW_GARAGE && garage_ready()) {
            garage_begin();
            progress_keep_build();
            gui_enter(M.now);                              /* the stations: CHOOSE first */
            garage_rest_camera();
            M.pending_to = PAGE_GARAGE, M.pending_at = M.now + T_ENTER;
        }
        /* the other top-level options and the Solo rows: the press only, tonight (README) */
    } else if (M.page == PAGE_RACE && h < RACE_ROW_START && !s_race_asked
               && race_row_keys(h, pr & (MENU_BTN_LEFT | MENU_BTN_RIGHT), rep)) {   /* (the setting rows' behaviour) */
        M.press_t0 = M.now, M.press_page = M.page, M.press_row = h;
    } else if (M.page == PAGE_TIMEATTACK && mta_keys(h, pr & (MENU_BTN_LEFT | MENU_BTN_RIGHT), rep)) {
        M.press_t0 = M.now, M.press_page = M.page, M.press_row = h;
    } else if ((pr & MENU_BTN_BACK) && M.page == PAGE_TIMEATTACK && !mta_asked()) {
        start_change(PAGE_SOLO);
    } else if (M.page == PAGE_GRANDPRIX && mgp_keys(h, pr & (MENU_BTN_LEFT | MENU_BTN_RIGHT), rep)) {
        M.press_t0 = M.now, M.press_page = M.page, M.press_row = h;
    } else if ((pr & MENU_BTN_BACK) && M.page == PAGE_GRANDPRIX && !mgp_asked()) {
        start_change(PAGE_SOLO);
    } else if ((pr & MENU_BTN_BACK) && M.page == PAGE_MAIN && M.title_on) {
        M.fly_planned = 0, M.fly_s = TI_FLY_NEAR_S;        /* planned at the TV camera's first view (menu_view) */
        start_change(PAGE_TITLE);
    } else if ((pr & MENU_BTN_BACK) && (M.page == PAGE_SOLO || M.page == PAGE_ONLINE || M.page == PAGE_CREATE))
        start_change(PAGE_MAIN);
    else if ((pr & MENU_BTN_BACK) && M.page == PAGE_QUICK)
        start_change(PAGE_ONLINE);
    else if ((pr & MENU_BTN_BACK) && M.page == PAGE_RACE && !s_race_asked)
        start_change(PAGE_SOLO);
    else if ((pr & MENU_BTN_BACK) && M.page == PAGE_AFTER && !s_race_asked && !prk_asked()) {
        if (s_practice_race) {                             /* Practice's page, to change the mode or a value */
            prk_enter(M.now);
            practice_rest_anchor();
        }
        start_change(s_practice_race ? PAGE_PRACTICE : PAGE_RACE);   /* the race's options, to change one */
    }
}

/* ---- the course switch behind the menu (app_races.h) ----
 * The next race is loaded beside the shown one. The menu's camera circles the followed machine once, as the Garage's
 * sweep goes (its seconds, its easing); at the sweep's blend the old race's picture is kept (menu_gx_fade_keep, in
 * that frame's overlay, before the menu's drawing) and the cut comes at that frame's end; the new race's pictures come
 * up from under the kept one over the blend's span, as the Garage's room comes up from under the race, the circle
 * going on around the new race's machine. The sound: the old race's fades out over the circle to the cut, the new
 * race's in over the blend (app_sound_fade). Where the menu's camera is not the one shown (the title's TV camera, the
 * game's own, the Garage's room) the circle is left out: the pictures blend alone. Under the Garage's whole room nothing
 * is blended: the room stays as it is, the cut unseen behind it (cw_overlay). */
enum { CW_NONE, CW_CIRCLE, CW_KEEPING, CW_KEPT, CW_AFTER, CW_LEFT, CW_LIVE_KEEP, CW_LIVE_KEEPING, CW_LIVE_KEPT, CW_LIVE };
static struct {
    int phase;
    double t0;     /* the menu's clock at its start */
    int circle;    /* 1: the camera circles */
    int kept;      /* 1: a picture was kept (laid over the new race's) */
} s_cw;
__attribute__((weak)) void app_sound_fade(float to, double seconds);
/* the live fade (app_races.h; README.md "The live fade"): the program's word, weak for the menu's own tests */
__attribute__((weak)) int app_races_live(void);
__attribute__((weak)) float app_races_fade_amount(int *scale);
/* the live fade's camera (below, "the outgoing race's camera through a live fade") */
static struct {
    int ok;
    float view[12], fovy, shift;   /* the shown race's view at its last true view (world to camera, 3x4), field, lens shift */
    float pose[12];                /* its followed machine's drawn pose then */
} s_shown_cam;
static struct {
    int on;                   /* a live switch from its start: the outgoing race's camera follows the shown one's */
    int seat;
    float shift;              /* the lens shift its last step's camera was made with */
    int rebase;               /* the menu's follow carried into the new race's machine frame at its first view */
    float from[12];           /* ... from the outgoing machine's pose at the shown race's last view before the cut */
} s_lv;
static void cam_rebase(cam_state *cs, const float from[12], const float to[12]);
static void layer_take(void);
static float cw_t(void) { return (float)((M.now - s_cw.t0) / SW_S); }
/* the circle's turn now (radians, about the machine's up) */
static float cw_turn(void)
{
    if (s_cw.phase == CW_NONE || !s_cw.circle)
        return 0;
    return 6.2831853f * bezier(clamp01(cw_t()), SW_EASE[0], SW_EASE[1], SW_EASE[2], SW_EASE[3]);
}
static int cw_camera_ours(void)
{
    return M.on && M.viewed && !M.game_cam && !title_shown() && !drive_side() && garage_amount() <= 0;
}
int menu_course_switch_start(void)
{
    if (!M.on || (drive_rest() && !(app_races_live && app_races_live())))
        return 0;                                          /* (the drive without the live fade: a plain cut) */
    if (app_races_live && app_races_live()) {
        /* (the drive at rest too, the D-pad's course: the outgoing race's camera the game's chase camera as drawn, which
         * menu_view keeps in s_shown_cam on a game page; the new race's seat the pad's from its first step) */
        /* live: no circle, no still held; the outgoing race's last shown picture kept once (laid until its own frames
         * come), its camera taken for its frames behind (layer_take), the sound the program's (app_sound_live_fade) */
        s_cw.phase = CW_LIVE_KEEP, s_cw.t0 = M.now, s_cw.circle = 0, s_cw.kept = 0;
        layer_take();
        fprintf(stderr, "menu: a course switch: live, both races drawn through the fade\n");
        return 1;
    }
    s_cw.phase = CW_CIRCLE, s_cw.t0 = M.now, s_cw.circle = cw_camera_ours(), s_cw.kept = 0;
    if (app_sound_fade)
        app_sound_fade(0, SW_S * SW_B0);
    fprintf(stderr, "menu: a course switch: %s, the pictures blended over %.2f s\n",
            s_cw.circle ? "the camera circles the machine" : "the camera stays (not the menu's)", SW_S * (SW_B1 - SW_B0));
    return 1;
}
int menu_course_switch_kept(void) { return s_cw.phase == CW_KEPT || s_cw.phase == CW_LIVE_KEPT; }
void menu_course_switch_cut(void)
{
    if (s_cw.phase == CW_LIVE_KEPT) {
        s_cw.phase = CW_LIVE;
        /* the menu's camera into the new race's machine frame at its first view (menu_view, cam_rebase): from the outgoing
         * machine's pose at the shown race's last view */
        s_lv.rebase = s_shown_cam.ok && M.on;
        memcpy(s_lv.from, s_shown_cam.pose, sizeof s_lv.from);
        return;
    }
    s_cw.phase = CW_AFTER;
    if (app_sound_fade)
        app_sound_fade(1, SW_S * (1 - SW_B0));
}
void menu_course_switch_cancel(void)
{
    if (s_cw.phase == CW_LIVE_KEEP || s_cw.phase == CW_LIVE_KEEPING || s_cw.phase == CW_LIVE_KEPT) {
        s_cw.phase = CW_NONE, s_cw.kept = 0;
        return;
    }
    if (s_cw.phase == CW_CIRCLE || s_cw.phase == CW_KEEPING || s_cw.phase == CW_KEPT) {
        s_cw.phase = CW_LEFT, s_cw.kept = 0;   /* (the circle ends as it goes; no cut) */
        if (app_sound_fade)
            app_sound_fade(1, 0.3);
    }
}
/* a live course switch from its keep to its fade's end (the cut inside): as CW_AFTER, no drive starts under it */
static int live_switch(void) { return s_cw.phase >= CW_LIVE_KEEP && s_cw.phase <= CW_LIVE; }
/* X waits (section "Driving the demo"): a course switch the player asked for is not made yet (the program's word), or
 * the switch's show is under way (the circle, the pictures' blend after the cut): the drive starts on the race that
 * stays, once its pictures are its own */
static int drive_later(void)
{
    return (menu_drive_later && menu_drive_later()) || s_cw.phase == CW_AFTER || live_switch() ||
           (M.drive_wait && s_cw.phase != CW_NONE);
}
static void drive_begin(const char *why)
{
    M.drive = 1, M.drive_back = 0, M.drive_wait = 0;
    M.drive_home = M.page == PAGE_LOBBY ? PAGE_LOBBY : PAGE_MAIN;
    M.fly_planned = 0, M.fly_s = TI_FLY_NEAR_S;            /* planned at the race camera's first view (menu_view) */
    start_change(PAGE_DRIVE);
    fprintf(stderr, "menu: %s%s\n", why, M.drive_home == PAGE_LOBBY ? " (from the lobby's column)" : "");
}
static void drive_end(const char *why)
{
    M.drive = 0, M.drive_back = 0;
    fly_plan(M.game.ok ? M.game_dist : 0);
    start_change(M.drive_home);
    fprintf(stderr, "menu: %s%s\n", why, M.drive_home == PAGE_LOBBY ? " (back to the lobby's column)" : "");
}
/* ---- Driving in the lobby (the owner, 2026-11-28: "waiting in a lobby should allow one to practice racing, like how they
 * are practicing in the main menu"; "It's the same race as the menu."; fzgx-docs agent_docs/online-flow/lobby-over-menu-race.md)
 * X on the lobby's column drives the menu's race by the main page's drive (drive_begin: PAGE_DRIVE, the same seat, the
 * same flights, here from and back to the lobby's page; START hands back as there). The lobby goes on under it: its update
 * runs each frame (the vote, the machine choice, its clocks, being sent home); the slim strip says where it is
 * (mo_draw_strip's drive form: the stage and its clock, the players, START Lobby, what will be played once drawn). When
 * the course vote or the machine choice opens, its sheet opens over the drive at once and the AI drives while it is up
 * (menu_drive_ai: "the AI drives" in the seat's record, the drive's rewind given back at the moment shown, as at START):
 * the pad is the sheet's, START still the way to the column, and control returns when it closes. From the lobby's race
 * asked (its match start: app_menu_racing) the AI drives, through its scene load (driving through a load); the menu goes
 * off at its cut, and after the race the lobby's column comes back (menu_show_lobby), never the wheel. The lobby's
 * course drawn while driving is the drive's load (app_world_change MENU, QUICK: menu_drive_load_begin). The D-pad's
 * course is the main page's drive's until the lobby's course is drawn, and off from the draw through the lobby's race
 * (dc_drive_ok: menu_online_lobby_course, the one rule; render1-vk137). The strip carries a small live picture of the
 * lobby's race while it runs without the player (menu_online.c strip_live). ---- */
__attribute__((weak)) int app_menu_racing(void);   /* app_direct.c: a race of the menu's or the lobby's asked or racing */
static int lobby_drive(void) { return M.on && M.drive && M.drive_home == PAGE_LOBBY; }
/* the lobby's sheet over the drive: the course vote (its draw too) or the machine choice's picker */
static int lobby_sheet_up(void)
{
    const menu_online_view *v = mo_view();
    if (!v || !v->in_lobby)
        return 0;
    const int pn = mo_panel_now();
    /* (the machine choice's picker until its pick is sent: it stays up on the column, where it can be changed, but over the
     * drive its work is done and the wheel is the player's again) */
    return pn == 1 || (pn == 2 && mo_sheet_now() && v->choice_sent < 0);
}
static int lobby_race_asked(void) { return (app_menu_racing && app_menu_racing()) || mo_strip_race_started(); }
/* the drive's facts, their one source (menu.h menu_drive_facts): who has the wheel and the pad is the pad's owner's to
 * decide from them (app/app_padowner.c: the drive, the sheet over it, the lobby's race asked, a load under it) */
void menu_drive_facts(menu_drive_fact *f)
{
    memset(f, 0, sizeof *f);
    f->driving = menu_driving();
    if (!f->driving)
        return;
    f->lobby = lobby_drive();
    f->sheet = f->lobby && lobby_sheet_up();
    f->sheet_seen = f->sheet && !dc_busy();   /* (the drawn course's load holds the HUD and the sheet out until whole) */
    f->race_asked = f->lobby && lobby_race_asked();
    f->load = dl_on();
    f->course = dc_drive_ok();
}
/* the AI has the drive's wheel: a load under it, a sheet over it, the lobby's race asked (from the facts) */
static int drive_wheel_ai(void)
{
    menu_drive_fact f;
    menu_drive_facts(&f);
    return f.load || f.sheet || f.race_asked;
}
/* X on the lobby's column: the column at rest, no sheet, the lobby's race not asked, the program's word */
static int lobby_drive_may(void)
{
    const menu_online_view *v = mo_view();
    return v && v->in_lobby && !lobby_sheet_up() && !mcl_edit_shown() && !lobby_race_asked() &&
           menu_drive_ok && menu_drive_ok();
}
int menu_lobby_drive_may(void) { return M.on && !M.tr_on && M.pending_to < 0 && M.page == PAGE_LOBBY && lobby_drive_may(); }
/* THE DRIVE's update (menu_update's input, PAGE_DRIVE at rest; one drive, from the main page or the lobby's column): its
 * share of the pad is the pad's owner's to give (app/app_padowner.c: START, the window's Esc as START and the D-pad's
 * course while they are the drive's; none of START once the lobby's race is asked; a sheet over the drive its own share,
 * once seen). ONE START RULE: START hands the seat back and the page it was taken from returns, kept through a course's
 * load (the D-pad's switch, the lobby's drawn course) until it is done */
static void drive_update(uint32_t pr, uint32_t rep, double seconds)
{
    const uint32_t drive = menu_pad_takes(PO_DRIVE), sheet = menu_pad_takes(PO_SHEET);
    const int lobby = M.drive_home == PAGE_LOBBY;
    const menu_online_view *v = lobby ? mo_view() : NULL;
    if (lobby) {
        static int was_up = -1, was_held = -1;
        menu_drive_fact df;
        menu_drive_facts(&df);
        const int up = df.sheet, held = df.sheet || df.race_asked;
        if (up != was_up || held != was_held) {
            if (was_up >= 0)
                fprintf(stderr, "menu: the lobby's drive: %s; the seat is %s\n",
                        up ? (mo_panel_now() == 1 ? "the course vote's sheet opens over the drive" : "the machine choice's sheet opens over the drive")
                           : lobby_race_asked() ? "the lobby's race is asked" : "no sheet over the drive",
                        held ? "the AI's" : "the player's again");
            was_up = up, was_held = held;
        }
        if (!v || !v->in_lobby) {                          /* (out of the lobby: back to its page, which leaves it) */
            drive_end("the lobby's drive: out of the lobby: back to its page, which goes on from there");
            return;
        }
    }
    const char *home = lobby ? "the lobby's column comes back" : "the main page comes back";
    if (s_dc.start_kept && !s_dc.want && !dc_busy()) {   /* (START kept through the course's switch: taken now) */
        s_dc.start_kept = 0;
        fprintf(stderr, "menu: START (kept through the course's switch): %s, the seat the CPU's again\n", home);
        drive_end("START (kept)");
        return;
    }
    if ((pr & drive & MENU_BTN_START) && (s_dc.want || dc_busy())) {
        if (!s_dc.start_kept)
            fprintf(stderr, "menu: START during the course's switch: kept until it is done\n");
        s_dc.start_kept = 1;
    } else if (pr & drive & MENU_BTN_START) {
        fprintf(stderr, "menu: START: %s, the seat the CPU's again\n", home);
        drive_end("START");
        return;
    } else if (!s_dc.start_kept && !drive_rewind_standing() && (drive & (MENU_BTN_DLEFT | MENU_BTN_DRIGHT)))
        dc_keys(pr & drive, rep & drive);   /* the D-pad: the course (section "The D-pad's course"), while it is the drive's */
    if (!lobby)
        return;
    /* the lobby's update: the sheet's share while it is up and seen (app_padowner.c); B held over the drive is no Leave */
    const int r = mo_lobby_update(M.now, pr & sheet, M.held & sheet & ~(uint32_t)MENU_BTN_BACK, seconds);
    if (r == MO_LEAVE)                                     /* (sent home, or no lobby: the column takes it, as it would) */
        drive_end("the lobby's drive: the lobby is left: back to its page");
}
/* drawn over the drive (at rest: overlay_frame; in its flights: draw_online, `a` the strip's share): the strip, and the
 * sheet while one is up with its hints */
static void lobby_drive_draw(float a, int rest)
{
    if (!(a > 0.002f))
        return;
    const int up = rest && lobby_sheet_up();
    mo_draw_strip(M.now, a, M.aspect, M.picture_width, !up ? 1 : mo_panel_now() == 1 ? 2 : 3);   /* (beside a sheet) */
    if (!up)
        return;
    mui_frame(M.aspect, M.picture_width);
    if (mo_panel_now() == 1) {
        mv_draw(1, M.aspect, M.picture_width);
        /* (A the sheet's; START the drive's, offered by the drive's own row: menu_pause.c mpz_draw_drive. One
         * arrangement, app_padowner.c R_SHEET; each offered while taken) */
        unsigned acts[1];
        const char *words[1];
        int n = 0;
        if (menu_pad_hint(PO_SHEET, MENU_BTN_OK))
            acts[n] = MENU_BTN_OK, words[n++] = "Vote";
        const menu_online_view *v = mo_view();
        if (v && v->drawn < 0 && v->vote_ms > 0 && n)
            mo_hint_row(acts, words, n, mui_width() - 40, 1080 - 56, 1);
    } else
        mo_draw_sheet(1, M.aspect, M.picture_width);       /* (its own hints: the sheet's; START the drive's own row's) */
}
static void cw_update(void)
{
    if (s_cw.phase == CW_NONE)
        return;
    const float t = cw_t();
    if ((s_cw.phase == CW_CIRCLE || s_cw.phase == CW_KEEPING) && t >= SW_B0 + 0.25f)
        s_cw.phase = CW_KEPT;   /* (no overlay drew the keep: the cut comes, the pictures not blended) */
    if ((s_cw.phase == CW_AFTER || s_cw.phase == CW_LEFT) && t >= 1)
        s_cw.phase = CW_NONE;
}
/* menu_overlay's part, before the menu's drawing: the keep at the blend's start, then the old picture over the new */
static void cw_overlay(void)
{
    if (s_cw.phase == CW_LIVE_KEEP) {
        if (garage_amount() < 1)
            menu_gx_fade_keep(), s_cw.kept = 1;   /* (the race alone, before the menu's drawing: its last shown picture) */
        s_cw.phase = CW_LIVE_KEEPING;
        return;
    }
    if (s_cw.phase == CW_LIVE_KEEPING) {
        /* the cut at this frame's end: the copy made a frame before it is read before the cut (one made in the cut's
         * own frame was not there over the new race's first pictures, before the outgoing race's own frames came) */
        s_cw.phase = CW_LIVE_KEPT;
        return;
    }
    if (s_cw.phase == CW_LIVE) {
        int scale = 1;
        const float a = app_races_fade_amount ? app_races_fade_amount(&scale) : -1;
        if (a < 0)
            s_cw.phase = CW_NONE;
        else if (s_cw.kept)
            menu_gx_layer_lay(a, scale);
        return;
    }
    if (s_cw.phase == CW_CIRCLE && cw_t() >= SW_B0 && garage_amount() >= 1) {
        /* the Garage's room covers the race whole: no race shows to blend, and a kept picture would be the room's own,
         * laid over the room as it moves on (a second stand and machine fading: the owner's flicker, 2026-11-15). The
         * cut comes at this frame's end, unseen */
        s_cw.phase = CW_KEPT, s_cw.kept = 0;
    } else if (s_cw.phase == CW_CIRCLE && cw_t() >= SW_B0) {
        menu_gx_fade_keep();
        s_cw.phase = CW_KEEPING, s_cw.kept = 1;
    } else if (s_cw.phase == CW_KEEPING) {
        /* the kept picture laid whole over the old race's next one, and the cut at this frame's end: a copy read
         * before the cut is the one that comes over it (a copy made in the cut's own frame came over black) */
        menu_gx_fade_lay(1.0f);
        s_cw.phase = CW_KEPT;
    } else if (s_cw.phase == CW_AFTER && s_cw.kept)
        menu_gx_fade_lay(1 - smooth01((cw_t() - SW_B0) / (SW_B1 - SW_B0)));
}

/* ---- the picture in picture (app_views.c; README-views.md) ----
 * View 0's tile on the main page: another instance's race (a saved replay, on a loop) drawn into this frame as its own
 * layer and laid in the bottom-right corner, about a fifth of the picture's width, under the menu's words. The menu says
 * when it would show it (menu_pip_wanted: the main page at rest) and lays the view's last picture there (menu_gx_view_lay),
 * faded in and out over PIP_FADE_S. Its view is drawn at 1 / PIP_SCALE of the picture (the tile's size or a little more) */
#define PIP_WIDTH 0.22f
#define PIP_RIGHT 52.0f     /* (draw_main_hints' x = W - 52) */
#define PIP_BOTTOM 980.0f   /* (draw_main_hints' row: y 1030 +- 26, a gap of 24 above it) */
#define PIP_FADE_S 0.25
enum { PIP_SCALE = 4 };
static struct { int racing; float amount; double at; } s_pip;
int menu_pip_wanted(int *scale)
{
    *scale = PIP_SCALE;
    return M.on && M.page == PAGE_MAIN && !M.tr_on;
}
void menu_pip_racing(int on) { s_pip.racing = on; }
static void pip_overlay(void)
{
    int scale;
    const float target = s_pip.racing && menu_pip_wanted(&scale) ? 1.0f : 0.0f;
    const double dt = s_pip.at > 0 && M.now > s_pip.at ? M.now - s_pip.at : 0;
    s_pip.at = M.now;
    const float step = (float)(dt / PIP_FADE_S);
    s_pip.amount = target > s_pip.amount ? fminf(target, s_pip.amount + step) : fmaxf(target, s_pip.amount - step);
    if (!(s_pip.amount > 0.0f))
        return;
    const uint32_t W = menu_gx_efb_width(), H = menu_gx_efb_height();
    const uint32_t w = (uint32_t)(W * PIP_WIDTH) & ~1u, h = (uint32_t)((float)w * (float)H / (float)W) & ~1u;
    /* its right edge on the hint row's (W - 52 of the 1080-high 2D frame), its bottom above that row (y 1030, 52 high) */
    const uint32_t m = (uint32_t)(H * PIP_RIGHT / 1080.0f) & ~1u, bottom = (uint32_t)(H * PIP_BOTTOM / 1080.0f) & ~1u;
    menu_gx_view_lay(0, W - w - m, bottom - h, w, h, smooth01(s_pip.amount));
}

/* ---- the live lobby view (menu_internal.h menu_hero_*; app_views.h app_hero_*) ----
 * The page's side: the ask each frame with the divisor that covers its box, and the lay once it is ready (the Quick Play
 * page's hero card, menu_quick.c) */
__attribute__((weak)) int app_hero_ask(const char *lobby_id, int scale);
__attribute__((weak)) int app_hero_ready(const char *lobby_id);
__attribute__((weak)) int app_hero_view(void);
__attribute__((weak)) void app_hero_let_go(const char *why);
__attribute__((weak)) void app_hero_handover(const char *lobby_id);
uint32_t gfx_layer_side(uint32_t side, int scale);   /* gfx.h: a layer's picture's side (render1-vk172) */
/* the ask: drawn at the largest divisor of the picture that still covers a box w x h; 1 once it is ready */
static int hero_ask_box(const char *id, uint32_t w, uint32_t h)
{
    const uint32_t W = menu_gx_efb_width(), Hh = menu_gx_efb_height();
    int scale = 1;
    while (scale < 15 && gfx_layer_side(W, scale + 1) >= w && gfx_layer_side(Hh, scale + 1) >= h)
        scale++;
    return app_hero_ask(id, scale) == 0 && app_hero_ready(id);
}
int menu_hero_frame(const char *id, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    if (!app_hero_ask || !id || !id[0] || !w || !h || !hero_ask_box(id, w, h))
        return 0;
    return menu_gx_view_lay_cover(app_hero_view(), x, y, w, h, 1.0f);
}
int menu_hero_frame_lean(const char *id, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t lean, float amount)
{
    if (!app_hero_ask || !w || !h)
        return 0;
    const int ready = id && id[0] && hero_ask_box(id, w + lean, h);
    if (amount > 0.0f)   /* (the caller's: above 0 once ready; after it, its last kept picture on its way out) */
        menu_gx_view_lay_lean(app_hero_view(), x, y, w, h, lean, amount);
    return ready;
}
void menu_hero_let_go(const char *why)
{
    if (app_hero_let_go)
        app_hero_let_go(why);
}
void menu_hero_join(const char *id)
{
    if (app_hero_handover)
        app_hero_handover(id);
}

/* ---- the camera ---- */
static void lerp3(const float a[3], const float b[3], float t, float o[3])
{
    for (int i = 0; i < 3; i++)
        o[i] = a[i] + (b[i] - a[i]) * t;
}

/* the camera now, in Blender units (the machine at the origin facing -Y, Z up): the page's, or the orbit between two.
 * Social (menu_social.c) lays over the page and the race: nothing under it moves when it opens or closes */
static void camera_now(float loc[3], float look[3], float *shift)
{
    const page_t *a = &s_pages[M.tr_on ? M.tr_from : M.page];
    if (title_shown()) {                                   /* the title's flights land on (leave from) the main page's camera */
        const page_t *m = &s_pages[drive_side() && M.drive_home == PAGE_LOBBY ? PAGE_LOBBY : PAGE_MAIN];   /* (the lobby's drive: its page's) */
        memcpy(loc, m->cam, 12), memcpy(look, m->look, 12), *shift = m->shift;
        return;
    }
    if (!M.tr_on && M.page == PAGE_GARAGE) {
        gui_camera(M.now, 0, loc, look, shift);           /* the station's, or the swing between two */
        return;
    }
    if (!M.tr_on) {
        memcpy(loc, a->cam, 12), memcpy(look, a->look, 12), *shift = a->shift;
        return;
    }
    const page_t *b = &s_pages[M.tr_to];
    const int way = garage_way();
    const float u = way ? bezier((float)(M.now - M.tr_t0) / SW_S, SW_EASE[0], SW_EASE[1], SW_EASE[2], SW_EASE[3])
                        : ease_orbit((float)((M.now - M.tr_t0 - T_ORBIT_AT) / T_ORBIT));
    const float az0 = atan2f(a->cam[1], a->cam[0]), az1 = atan2f(b->cam[1], b->cam[0]);
    float daz = az1 - az0;
    if (daz > 3.14159265f)
        daz -= 6.2831853f;
    if (daz < -3.14159265f)
        daz += 6.2831853f;
    daz += (float)way * 6.2831853f * SW_TURNS;          /* the Garage's sweep: whole turns, back the same way out */
    const float r0 = hypotf(a->cam[0], a->cam[1]), r1 = hypotf(b->cam[0], b->cam[1]);
    const float az = az0 + daz * u, r = r0 + (r1 - r0) * u;
    loc[0] = r * cosf(az), loc[1] = r * sinf(az), loc[2] = a->cam[2] + (b->cam[2] - a->cam[2]) * u;
    lerp3(a->look, b->look, u, look);
    *shift = a->shift + (b->shift - a->shift) * u;
}

/* the course switch's circle on a point of the camera (Blender units), about the machine's up (Z through the
 * machine): the race's view turns, the menu's pages (placed by the unturned camera) stay where they are */
static void cw_turned(const float p[3], float o[3])
{
    const float a = cw_turn();
    if (a == 0 || title_shown() || (!M.tr_on && M.page == PAGE_GARAGE)) {
        memcpy(o, p, 12);
        return;
    }
    const float c = cosf(a), sn = sinf(a);
    o[0] = c * p[0] - sn * p[1], o[1] = sn * p[0] + c * p[1], o[2] = p[2];
}

static void anchor(int pg, mtx34 *o)
{
    static const float z_up[3] = {0, 0, 1};
    camera_frame(s_pages[pg].cam, s_pages[pg].look, z_up, o);
}

/* the menu's projection (GXSetProjectionv's 7 values): the prototype's lens over the game's aspect, its shift */
static void menu_projection(float v[7])
{
    const float n = 0.05f, f = 200.0f, sx = 1.0f / TAN_HALF_HFOV;
    v[0] = 0, v[1] = sx, v[2] = 2.0f * M.shift_now, v[3] = sx * M.aspect, v[4] = 0;
    v[5] = -n / (f - n), v[6] = -(f * n) / (f - n);
}

/* ---- the followed machine ---- */
#define REC_POINTERS SIM_BSS(0xF68)       /* the cameras' objects: +0 the state (+0x48 mode), +4 chase, +8 TV */
#define G_NO_2D 0x801A66BBu
#define GAME_PROJ 0x8019F008u              /* the game's projection, GXSetProjectionv's form (fn_800721FC) */
extern void GXSetProjectionv(float *v);

/* the machine the menu's camera follows: the view's seat in the race shown, the one answer (sim_image.h sim_seat_view;
 * render1-vk142: the menu kept its own seat, which the lobby's page set to a seat of the LOBBY's race while the menu's own
 * race was the one drawn: its camera went to an unrelated machine; "-1 none" reads as machine 0's) */
static uint32_t menu_seat(void)
{
    const int s = sim_seat_view();
    return s < 0 ? 0u : (uint32_t)s;
}
/* ... and the machine it will show there: the build raced (back from a race: the build the race had, race_back's), its id as
 * the racer has it; -1 not known. Before the way back's cut the menu is off and s_race_back not yet set (menu_show sets it):
 * a race START took from the menu (RACE, Practice, Time Attack: their show leaves race_back on) is one coming back to it */
int menu_machine_after(void)
{
    if (!garage_ready())
        return -1;
    const int back = s_race_back || (!M.on && (s_race_asked == 2 || prk_taken() || mta_asked()));
    if (back && race_build_ready)
        return garage_machine_id(&s_race_build);
    return garage_machine_id(NULL);
}

/* the matrix the game draws the machine's body with (fn_1_84860 loads body+0x14C: its place, its turn, the tilt, the
 * hit's wobble), 3x4 row-major; follow_frame smooths it for the camera (rigid on a page with follow 0) */
static int machine_pose(float pose[12])
{
    const uint32_t m = sim_img_machine(menu_seat());
    if (m < 0x80000000u || m >= 0x81800000u)
        return 0;
    for (int i = 0; i < 12; i++)
        pose[i] = sim_gf(m + 0x14C + 4u * (uint32_t)i);
    return 1;
}

/* a pose's place, its unit axes and its scale */
static int pose_frame(const float pose[12], float pos[3], float right[3], float up[3], float back[3], float *scale)
{
    float c[3][4];
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 4; k++)
            c[r][k] = pose[r * 4 + k];
    const float col0[3] = {c[0][0], c[1][0], c[2][0]}, col1[3] = {c[0][1], c[1][1], c[2][1]},
                col2[3] = {c[0][2], c[1][2], c[2][2]};
    const float s = sqrtf(v3_dot(col1, col1));
    if (!(s > 1e-6f) || !(s < 1e6f))
        return 0;
    memcpy(right, col0, 12), memcpy(up, col1, 12), memcpy(back, col2, 12);
    v3_norm(right), v3_norm(up), v3_norm(back);
    pos[0] = c[0][3], pos[1] = c[1][3], pos[2] = c[2][3];
    *scale = s;
    return 1;
}

/* MENU_DEBUG=2: the road record at the followed machine (its progress record P = [M+0x49C], whose first 0x80 bytes
 * fn_1_8A1B4 copies from the track query's result, fn_1_18784's layout), the ground's up M+0x1BC, the place M+0x7C */
static void road_log(void)
{
    const uint32_t m = sim_img_machine(menu_seat());
    if (m < 0x80000000u || m >= 0x81800000u)
        return;
    const uint32_t p = sim_g32(m + 0x49C);
    if (p < 0x80000000u || p >= 0x81800000u)
        return;
    fprintf(stderr, "menu: road");
    for (uint32_t i = 0; i < 0x80; i += 4)
        i == 0x7C ? fprintf(stderr, " %08x", sim_g32(p + i)) : fprintf(stderr, " %.6g", sim_gf(p + i));
    fprintf(stderr, " | %.6g %d %d | %.6g %.6g %.6g | %.6g %.6g %.6g | %.6g %.6g %.6g %.6g | %08x %08x\n", sim_gf(p + 0xC8),
            (int)sim_g32(p + 0x88), (int)sim_g32(p + 0x8C), sim_gf(m + 0x1BC), sim_gf(m + 0x1C0), sim_gf(m + 0x1C4),
            sim_gf(m + 0x7C), sim_gf(m + 0x80), sim_gf(m + 0x84), sim_gf(m + 0x1C8), sim_gf(m + 0x1D4), sim_gf(m + 0x1D8),
            sim_gf(m + 0x1DC), sim_g32(m + 0x0), sim_g32(m + 0x58C));
}

/* ---- the camera's follow (menu_follow.c) ----
 * The camera is placed in the machine's drawn frame smoothed: on average the same angle and composition as the rigid
 * frame, without the hits' wobble and the scrapes' shake (the owner, 2026-11-14: the rigid camera "makes the menu look
 * too shaky"). Each page says how much (page_t.follow); the trackers run on every view so a page that turns it on
 * finds them warm. Times on the menu's clock (the host's, or a field a frame under a test's lockstep). */
static float s_follow[6] = {0.025f, 0.25f, 0.1f, 0.4f, 60.0f, 0.15f};   /* tuned: follow.pos_s, turn_s, yaw_s, max_off, max_turn, max_drop */
#define FOLLOW_SNAP 60.0f                                  /* Blender units: a jump this far starts the follow afresh */
#define LIFT_UP 0.04                                       /* s: the camera's floor lift (menu_view) rises this fast */
#define LIFT_DOWN 0.3                                      /* s: ... and goes back this slowly */
/* the camera that rides the road (menucam): road.on, turn_s, yaw_s, height_s, air_s, max_off, max_turn, h_lo, h_hi,
 * heading, floor (README.md "The camera rides the road") */
#define ROAD_CARRY_S 0.5   /* (render1-vk145) s: a live switch's cut, the road's target eased from the old race's frame */
static float s_road[11] = {1, 0.2f, 0.6f, 0.25f, 0.3f, 0.4f, 60.0f, 2.0f, 12.0f, 0.5f, 0.5f};

/* the road at the followed machine, read only: the ground query's point under it (M+0x1D4) and normal (M+0x1BC), its
 * reach found (M+0x1C8 > 0: fn_1_27E34 writes 20 less the height there, 0 with no road in reach, the point and the
 * normal then left as they were), and the course's forward at its place (its progress record P = [M+0x49C], whose
 * first 0x80 bytes fn_1_8A1B4 copies from the track query's result at the machine's place: +0x50 the forward,
 * fn_1_18784's -z of the course's frame there) */
static int road_words(menu_road_words *w)
{
    const uint32_t m = sim_img_machine(menu_seat());
    if (m < 0x80000000u || m >= 0x81800000u)
        return 0;
    const uint32_t p = sim_g32(m + 0x49C);
    if (p < 0x80000000u || p >= 0x81800000u)
        return 0;
    for (int i = 0; i < 3; i++) {
        w->ground_at[i] = sim_gf(m + 0x1D4 + 4u * (uint32_t)i);
        w->ground_up[i] = sim_gf(m + 0x1BC + 4u * (uint32_t)i);
        w->course_fwd[i] = sim_gf(p + 0x50 + 4u * (uint32_t)i);
    }
    w->reach = sim_gf(m + 0x1C8);
    return 1;
}

static int road_input(menu_road_in *in, const menu_road_words *w, const float pos[3], const float up[3], const float back[3],
                      float s)
{
    float sum = w->reach;
    for (int i = 0; i < 3; i++) {
        in->pos[i] = pos[i], in->up[i] = up[i], in->back[i] = back[i];
        in->g_at[i] = w->ground_at[i], in->g_up[i] = w->ground_up[i], in->fwd[i] = w->course_fwd[i];
        sum += in->g_at[i] + in->g_up[i] + in->fwd[i];
    }
    in->ground = w->reach > 0;
    in->s = s;
    return isfinite(sum) && fabsf(sum) < 1e7f;
}

static float follow_weight(void)
{
    if (title_shown())
        return s_pages[PAGE_MAIN].follow;
    const page_t *a = &s_pages[M.tr_on ? M.tr_from : M.page];
    if (!M.tr_on)
        return a->follow;
    const float u = ease_orbit((float)((M.now - M.tr_t0 - T_ORBIT_AT) / T_ORBIT));
    return a->follow + (s_pages[M.tr_to].follow - a->follow) * u;
}

void (*menu_pose_blend)(const float a[12], const float b[12], double t, float out[12]);   /* menu.h */

/* the frame the camera is placed in: the machine's drawn frame (pos, axes), smoothed by the page's follow; s is the
 * drawn frame's scale (Blender units to the world's). cs advanced to `now`; w: the road words (NULL: cs's held ones);
 * *road_in: the road camera's inputs when it made the frame (else ground 0), *dt_out the step; returns 1 when a
 * follow started afresh */
static int follow_frame(cam_state *cs, const menu_road_words *w, double now, int log, float pos[3], float right[3],
                        float up[3], float back[3], float s, menu_road_in *road_in, double *dt_out)
{
    float r[3], u[3], b[3];
    memcpy(b, back, 12);
    v3_cross(up, b, r);
    v3_norm(r);
    v3_cross(b, r, u);
    double q[4], qs[4];
    menu_quat_from_axes(r, u, b, q);
    const double dt = now - cs->now;
    cs->now = now;
    *dt_out = dt > 0 && dt < 0.5 ? dt : 0;
    const menu_follow_params k = {s_follow[0], s_follow[1], s_follow[2], s_follow[3] * s, s_follow[4], FOLLOW_SNAP * s};
    double jump = 0;
    for (int i = 0; i < 3; i++)
        jump += ((double)pos[i] - cs->follow.raw_p[i]) * ((double)pos[i] - cs->follow.raw_p[i]);
    int fresh = cs->follow.primed < 2 || !(dt <= 0.5) || sqrt(jump) > k.snap;
    float ps[3];
    menu_follow_step(&cs->follow, pos, q, dt, &k, ps, qs);
    /* the camera that rides the road: in place of the smoothed body frame while road.on (its trackers run on every
     * view, as the follow's, so turning it on finds them warm). Without the road words of this moment, the last true
     * view's, the ground point moved with the machine */
    menu_road_words held;
    if (!w && cs->have_words) {
        held = cs->words;
        for (int i = 0; i < 3; i++)
            held.ground_at[i] += pos[i] - cs->pos[i];
        w = &held;
    }
    road_in->ground = 0;
    int road = 0;
    if (w && road_input(road_in, w, pos, u, b, s)) {
        const menu_road_params kr = {s_road[1], s_road[2], s_road[3], s_road[4], s_road[5], s_road[6], s_road[7], s_road[8], s_road[9]};
        if (cs->carry_due)
            cs->carry_due = 0, menu_road_carry(&cs->road, road_in, &kr, ROAD_CARRY_S);
        const int road_fresh = menu_road_step(&cs->road, road_in, dt, FOLLOW_SNAP * s, &kr);
        if (s_road[0] > 0.5f) {
            menu_road_pose(&cs->road, road_in, 0, &kr, ps, qs);
            road = 1, fresh = road_fresh;
        }
    } else
        menu_road_reset(&cs->road);
    if (!road)
        road_in->ground = 0, road_in->s = -1;              /* (no road camera: its floor is not used) */
    const float wt = follow_weight();
    if (log) {
        road_log();
        fprintf(stderr, "menu: follow %.4f dt %.4f raw %.3f %.3f %.3f %.6f %.6f %.6f %.6f smooth %.3f %.3f %.3f %.6f %.6f %.6f %.6f w %.2f s %.4f\n",
                now, dt, pos[0], pos[1], pos[2], q[0], q[1], q[2], q[3], ps[0], ps[1], ps[2], qs[0], qs[1], qs[2], qs[3], wt, s);
    }
    if (!(wt > 0))
        return fresh && wt > 0;                            /* rigid: the drawn frame as it is (it never snaps) */
    const float w_ = wt;
    if (w_ < 1 && menu_pose_blend) {                       /* the core's pose blend (menu.h) */
        float a[12], c[12], o[12], sr[3], su[3], sb[3];
        menu_quat_to_axes(qs, sr, su, sb);
        for (int i = 0; i < 3; i++) {
            a[4 * i + 0] = r[i], a[4 * i + 1] = u[i], a[4 * i + 2] = b[i], a[4 * i + 3] = pos[i];
            c[4 * i + 0] = sr[i], c[4 * i + 1] = su[i], c[4 * i + 2] = sb[i], c[4 * i + 3] = ps[i];
        }
        menu_pose_blend(a, c, w_, o);
        for (int i = 0; i < 3; i++)
            right[i] = o[4 * i + 0], up[i] = o[4 * i + 1], back[i] = o[4 * i + 2], pos[i] = o[4 * i + 3];
        return fresh;
    }
    if (w_ < 1) {
        double qb[4];
        menu_quat_slerp(q, qs, w_, qb);
        memcpy(qs, qb, sizeof qs);
        for (int i = 0; i < 3; i++)
            ps[i] = pos[i] + (ps[i] - pos[i]) * w_;
    }
    menu_quat_to_axes(qs, right, up, back);
    memcpy(pos, ps, 12);
    return fresh;
}

/* a point of the prototype (Blender: the machine at the origin facing -Y, its left +X, Z up, 0.12 under it) in the
 * world: the machine's model space is x right, y up, z back (its nose at -z) */
static void world_point(const float b[3], const float pos[3], const float right[3], const float up[3], const float back[3],
                        float s, float o[3])
{
    const float mx = -b[0], my = b[2] - 0.12f, mz = b[1];
    for (int i = 0; i < 3; i++)
        o[i] = pos[i] + s * (right[i] * mx + up[i] * my + back[i] * mz);
}

static void put3(uint32_t a, const float v[3])
{
    for (int i = 0; i < 3; i++)
        sim_sf(a + 4u * (uint32_t)i, v[i]);
}

/* the camera shown in the game's record (section "The camera shown is the game's camera", below): the record as the
 * game's camera task left it (game) and as it was put in (ours). Each race's own (SIM_INST): a race behind the shown one
 * (the coming race at its gate, a live fade's outgoing race) puts its camera into its own record, never the shown one's */
static SIM_INST struct {
    uint32_t rec, size;
    int on;
    float eye[3];          /* the camera's place */
    uint8_t game[0x200], ours[0x200];
    float view[12], fovy, shift;   /* (render1-vk164) the camera put in: its view, field and lens shift (menu_step_view) */
} s_gcam;
/* the game's own camera record: while the camera shown is in it, the copy the game's camera task left (the flights to
 * and from the game's camera, and the pictures between, follow the game's camera, not the one put in its place) */
static const uint8_t *game_record(uint32_t rec)
{
    if (s_gcam.on && rec == s_gcam.rec && memcmp(sim_host(rec), s_gcam.ours, s_gcam.size) == 0)
        return s_gcam.game;
    return (const uint8_t *)sim_host(rec);
}
/* the game's camera in its record: the view at o_a (world to camera), its eye (-R^T t: the eye of the view drawn; the
 * record's own eye is the step's newer place, a frame ahead of the view at speed), the field at o_fov. The view is the
 * one the core's pictures blend (runahead.cpp Take's b): the chase record's +0xDC, the step's own view (its
 * +0xAC is the step before's: fn_1_90E0 copies +0xDC there before it makes the new one), the TV record's +0x12C. With
 * the chase's +0xAC the flights aimed a step behind the camera the pictures show, and each hand-over to the game's camera
 * at high refresh jumped by a step (owner 2026-11-15: "a small jump to the correct camera position, and vice versa").
 * The TV record's the same: its +0x12C is drawn (fn_1_5948 loads it where it loads the chase's +0xDC), its +0xFC the
 * step before's; with +0xFC the title's pictures between ran a step behind (owner: "flickering left and right") */
static void game_camera_read(uint32_t rec, uint32_t o_a, uint32_t o_fov, game_cam *o)
{
    const uint8_t *r = game_record(rec);
    float sum = 0;
    for (int i = 0; i < 12; i++)
        o->view[i] = sim_ldf(r + o_a + 4u * (uint32_t)i), sum += o->view[i];
    for (int i = 0; i < 3; i++) {
        const float *v = o->view;
        o->eye[i] = -(v[i] * v[3] + v[4 + i] * v[7] + v[8 + i] * v[11]), sum += o->eye[i];
    }
    o->fovy = sim_ldf(r + o_fov);
    o->ok = isfinite(sum) && o->fovy > 1.0f && o->fovy < 170.0f;
}

void menu_game_camera_next(void)
{
    M.game_next.ok = 0;
    const uint32_t g = sim_g32(REC_POINTERS);
    if (!M.on || !g || (sim_g32(g) & 0x80000000u))
        return;
    const int mode = (int8_t)sim_g8(g + 0x48);
    const int tv = mode == 9 || mode == 10;
    const uint32_t rec = sim_g32(REC_POINTERS + (tv ? 8u : 4u));
    if (mode == 11 || !rec)
        return;
    game_camera_read(rec, tv ? 0x12C : 0xDC, tv ? 0x58 : 8, &M.game_next);   /* (the view the core blends: game_view_at) */
    M.game_next_kind = mode * 16 + (tv ? (int)(int16_t)sim_g16(rec + 2) & 15 : 0);
}

void (*menu_view_blend)(const float a[12], const float b[12], double t, float out[12]);   /* menu.h */

/* the game's camera at a picture between (menu_view_at: M.at_share of the way to the next true view), the machine at
 * `machine` there: the last true view's and the next one's blended by the core's view blend (menu_view_blend), as the
 * core blends the game's own camera in a race; at a cut of the game's camera ahead (its shot kind changes), or held after
 * one in mid-flight, the last true view's carried along with the machine, as the next true view will carry it */
/* Two of the game's views a step apart are one camera's move (blended between) only within the core's test of a camera
 * (runahead.cpp Judge): the eye within CAMERA_STEP_SHARE (3) steps of the followed machine and CAMERA_MARGIN (10) units, a
 * step here taken at the game's top speed (about 10 units), and turned at most MOST_CAMERA_TURN (30 degrees). A cut of
 * the game's camera within one kind (a trackside camera to the next) was blended across before (native/viewcut) */
#define GAME_VIEW_STEP_MOST 40.0f
#define GAME_VIEW_TURN_MOST 0.5236f
static int game_views_go_on(const float a[12], const float b[12])
{
    float ea[3], eb[3], d = 0, turn = 0;
    for (int i = 0; i < 3; i++) {
        ea[i] = -(a[i] * a[3] + a[4 + i] * a[7] + a[8 + i] * a[11]);
        eb[i] = -(b[i] * b[3] + b[4 + i] * b[7] + b[8 + i] * b[11]);
        d += (eb[i] - ea[i]) * (eb[i] - ea[i]);
    }
    for (int r = 0; r < 3; r++) {   /* the largest turn of the view's axes (rows) */
        const float c = a[4 * r] * b[4 * r] + a[4 * r + 1] * b[4 * r + 1] + a[4 * r + 2] * b[4 * r + 2];
        const float t = acosf(c > 1 ? 1 : c < -1 ? -1 : c);
        turn = t > turn ? t : turn;
    }
    return sqrtf(d) <= GAME_VIEW_STEP_MOST && turn <= GAME_VIEW_TURN_MOST;
}
static void game_camera_between(const float machine[3], game_cam *o)
{
    *o = M.game;
    if (!M.game.ok)
        return;
    if (!M.hold && M.game_next.ok && M.game_next_kind == M.game_kind && menu_view_blend &&
        game_views_go_on(M.game.view, M.game_next.view)) {
        menu_view_blend(M.game.view, M.game_next.view, M.at_share, o->view);
        const float *v = o->view;
        for (int i = 0; i < 3; i++)
            o->eye[i] = -(v[i] * v[3] + v[4 + i] * v[7] + v[8 + i] * v[11]);
        o->fovy = M.game.fovy + (M.game_next.fovy - M.game.fovy) * (float)M.at_share;
        return;
    }
    for (int i = 0; i < 3; i++)
        o->eye[i] += machine[i] - M.game_pos[i];
    const float *R = o->view;
    for (int r = 0; r < 3; r++)
        o->view[4 * r + 3] = -(R[4 * r] * o->eye[0] + R[4 * r + 1] * o->eye[1] + R[4 * r + 2] * o->eye[2]);
}

/* THE TITLE's FLIGHTS through THE ONE CAMERA PLANNER (render1-vk149; README.md "The title screen"; menu_camplan.h cp_between).
 * X (the way out: the main page to the drive, or to the title view) and START (the way in: the game's camera to the main page)
 * are one curve of the planner between two cameras that are both LIVE, each read as it is at this moment: the menu's own
 * camera (camera_make: its follow runs all through) and the game's own (its record as this frame's step left it, M.game; in a
 * picture between, blended toward the next step's: game_camera_between), held in the followed machine's drawn frame (the
 * machine never turns on the screen: a roll of the picture is the cameras' own, eased with them), at the flight's eased share
 * u (title.ease; 0 the game's camera, 1 the menu's). Both ends are exact and moving at their own rates: START's first frame is
 * the game's camera as the game made it, X's last the game's own as it takes over, its field too. The shape as numbers: the
 * distance on a log scale and the way round only within title.turn times the main page camera's distance (a far trackside
 * shot closes in along its own clear line of sight first); the lens shift eased to the menu's. A TV shot's cut in mid-flight:
 * M.hold (menu_view). Before: title_blend, a world-space blend with a roll keyframing of its own (deleted with it).
 * (render1-vk153) START's flight is a PLAN of the planner (cp_begin): its source is the camera SHOWN at the press (the drawn
 * views' history, s_hist), carried on by its own motion and faded (cp_rate_at), not read live: the game's camera goes on
 * under the flight on its own, and in part b it did the game's own Restore move (the demo's rule 0x8000: a machine fallen
 * off the course lifted back and set down, its chase camera easing in to the set-down machine THROUGH it, steps 398-406),
 * which the live source put into our picture (the eye through the machine, then both sides swapped in a frame: 15.5 units,
 * 115 degrees). The destination, the menu's own camera, is read live each true view (cp_read), the share's curve title.ease
 * (the shape's bezier), t the flight's own seconds */
static struct { int on; cp_plan p; } s_tf;   /* START's flight's plan (title_way() > 0) */
static cp_history s_hist;   /* (the drawn views' history: "THE ONE CAMERA PLANNER's readers" below) */
static double dl_now(void);
/* ---- (render1-vk157) THE CHECK's design of our plans (app_sceneload.c ho_frame, the hand-over check) ----
 * A move of ours is judged by its continuity against its own plan, not by its second difference: a designed curve (START's
 * swing round the machine from far out, part b 1405) bends by design. Each true view a plan draws notes the plan, its clock
 * and the machine's pose there (pd_note). menu_view_design gives the check the plan's camera at its last three true frames
 * as the plan stands NOW (its shape, span, read state, lead, way round) with each frame's own ends (the source and the
 * destination as read at that frame, the lead's motion): drawn less that is constant for a plan that only carries its ends,
 * and steps where the plan itself changed (a span moved, a late read's switch, a way flipped, a source replaced). The ends'
 * own motion is their cameras' own. A plan from a live source also gives the source's own camera at that frame (its first
 * frame's hand-over is measured against it: equal by construction, checked) */
enum { PD_START = 1, PD_MENU, PD_CARRY, PD_STEP, PD_DRIVE, PD_X };
typedef struct {
    uint64_t f;
    int who;
    double t;
    float pose[12];
    cp_plan p;
    int src_on;
    float src[12];
    double src_tan;
    int btw;                /* X's flight: cp_between of two live ends (ba, bb) at fly_now(t), the shape bsh, the way round */
    cp_local ba, bb;
    cp_shape bsh;
    double bway;
    int dst_on;             /* the destination's own camera this frame (a landing is measured against it, at our last frame) */
    float dst[12];
    double dst_tan;
    double our_tan;         /* the field our camera was drawn with there, the planner's (the check's drawn field is the page's) */
} pd_frame;
static pd_frame s_pd[3];   /* (the newest at [2]) */
static void pd_note(int who, const cp_plan *q, double t, const float pose[12], const float *src, double src_tan)
{
    const uint64_t f = app_frame_number();
    if (s_pd[2].f != f)
        s_pd[0] = s_pd[1], s_pd[1] = s_pd[2];
    pd_frame *k = &s_pd[2];
    k->f = f, k->who = who, k->t = t, k->src_on = src != NULL, k->src_tan = src_tan, k->btw = 0, k->dst_on = 0, k->our_tan = 0;
    if (q)
        k->p = *q;
    memcpy(k->pose, pose, sizeof k->pose);
    if (src)
        memcpy(k->src, src, sizeof k->src);
}
static void pd_dest(const float dst[12], double tan)   /* (the newest note's destination, its own camera this frame) */
{
    pd_frame *k = &s_pd[2];
    k->dst_on = 1, k->dst_tan = tan;
    memcpy(k->dst, dst, sizeof k->dst);
}
/* app_sceneload.c: the last note's destination's own camera (a hand-over out of a plan of ours: our last frame against it) */
int menu_view_last_dest(uint64_t *f, float dst[12], double *tan, double *our_tan)
{
    const pd_frame *k = &s_pd[2];
    if (!k->who || !k->dst_on || !(k->our_tan > 0))
        return 0;
    *f = k->f, *tan = k->dst_tan, *our_tan = k->our_tan;
    memcpy(dst, k->dst, sizeof k->dst);
    return 1;
}
/* app_sceneload.c: the plan drawn this frame, its design at its last true frames (oldest first: view world to eye, the half
 * field's tangent, the frame); n of them (0: no plan of ours drawn this frame); its source's own camera this frame (src_on) */
int menu_view_design(float view[3][12], double tan[3], double our[3], uint64_t f[3], float src[12], double *src_tan, int *src_on)
{
    const pd_frame *c = &s_pd[2];
    *src_on = 0;
    if (c->who == 0 || c->f != app_frame_number())
        return 0;
    if (c->src_on)
        memcpy(src, c->src, sizeof c->src), *src_tan = c->src_tan, *src_on = 1;
    int i0 = 2;
    while (i0 > 0 && s_pd[i0 - 1].who == c->who && s_pd[i0 - 1].btw == c->btw && s_pd[i0 - 1].f + 1 == s_pd[i0].f &&
           s_pd[i0 - 1].t <= s_pd[i0].t + 1e-9)
        i0--;
    int n = 0;
    for (int i = i0; i < 3; i++, n++) {
        const pd_frame *k = &s_pd[i];
        if (c->btw) {   /* (X's flight: its share's curve and the way round as they stand now, that frame's ends) */
            const float u = fly_now((float)k->t);
            double way = c->bway;
            cp_shape sh = c->bsh;
            cp_local o;
            float eye[3];
            if (!cp_between(&k->ba, &k->bb, u > 0 ? u : 0, &sh, &way, &o) || !cp_view_of(k->pose, &o, view[n], eye))
                return 0;
            tan[n] = o.tan, f[n] = k->f, our[n] = k->our_tan;
            continue;
        }
        cp_plan q = c->p;   /* (the plan as it stands now, with that frame's ends) */
        q.from = k->p.from, q.rate = k->p.rate;
        if (k->p.real_on)
            q.real = k->p.real;
        else
            q.real_on = 0;
        if (k->p.lead_on)
            memcpy(q.lv, k->p.lv, sizeof q.lv), memcpy(q.lw, k->p.lw, sizeof q.lw), q.ltan = k->p.ltan;
        cp_local o;
        float eye[3];
        if (!cp_at(&q, k->t, &o, NULL) || !cp_view_of(k->pose, &o, view[n], eye))
            return 0;
        tan[n] = o.tan, f[n] = k->f, our[n] = k->our_tan;
    }
    return n;
}
static void title_flight(cam_state *cs, const float pose[12], const float machine[3], float view[12], float *shift, int flog)
{
    cs->fly_tan = -1;
    const float u = fly_now(fly_time());
    const double tan_m = TAN_HALF_HFOV / (M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f);
    cp_local m, g, o;
    if (!(u < 1) || !cp_local_of(pose, view, tan_m, &m))
        return;
    cp_shape sh;
    memset(&sh, 0, sizeof sh);
    sh.span = M.fly_s > 0 ? M.fly_s : 1, sh.log_r = 1, sh.turn_within = TI_TURN;
    float eye[3], v[12];
    if (title_way() > 0) {
        const double t = fly_time();
        if (!s_tf.on && cs == &M.cs) {
            /* the source: the camera shown at the press (the history's newest at the flight's zero), moving as it moved; with
             * no history (the title view's TV camera before its first drawn view) the game's camera as it is, at rest */
            cp_rate rate;
            cp_local from;
            if (!cp_rate_at(&s_hist, dl_now() - (t > 0 ? t : 0), &rate, &from)) {
                memset(&rate, 0, sizeof rate);
                if (!M.game.ok || !cp_local_of(pose, M.game.view, tan(0.5 * M.game.fovy * DEG), &from))
                    return;
            }
            sh.ease_on = 1;
            for (int i = 0; i < 4; i++)
                sh.ease[i] = TI_EASE[i];
            cp_begin(&s_tf.p, &sh, &from, &rate, &m);
            s_tf.on = 1;
            double r, y, phi, fov;
            cp_orbit_words(&from, &r, &y, &phi, &fov);
            fprintf(stderr, "menu: START's flight: from the camera shown at the press (%s; %.1f units from the machine, height %.1f, "
                    "azimuth %.0f deg, field %.1f deg), %.2f s\n", rate.on ? "moving on by its own motion" : "at rest", r, y, phi, fov,
                    sh.span);
        }
        if (!s_tf.on)
            return;
        cp_plan q = s_tf.p;                                /* (a picture between: the plan's copy, its destination as it is then) */
        cp_read(cs == &M.cs ? &s_tf.p : &q, t, &m, NULL);
        if (cs == &M.cs)
            q = s_tf.p;
        if (!cp_at(&q, t, &o, NULL) || !cp_view_of(pose, &o, v, eye))
            return;
        if (cs == &M.cs && !M.at_between)
            pd_note(PD_START, &q, t, pose, NULL, 0), pd_dest(view, tan_m), s_pd[2].our_tan = o.tan;   /* (view: the menu's own, its end) */
        if (flog && cs == &M.cs) {   /* (MENU_FLIGHT_LOG=1, tests: the destination as read, each true view) */
            double r, y, phi, fov;
            cp_orbit_words(&m, &r, &y, &phi, &fov);
            fprintf(stderr, "menu: START's flight t %.4f: the menu's camera %.3f %.3f %.3f (r %.2f, y %.2f, azimuth %.1f, field %.2f), "
                    "the machine at %.2f %.2f %.2f up %.3f %.3f %.3f\n", t, m.p[0], m.p[1], m.p[2], r, y, phi, fov, pose[3], pose[7],
                    pose[11], pose[1], pose[5], pose[9]);
        }
    } else {
        game_cam gc = M.game;                              /* the game's camera at this moment (a picture between: blended) */
        if (cs != &M.cs && M.at_between)
            game_camera_between(machine, &gc);
        if (!gc.ok || !cp_local_of(pose, gc.view, tan(0.5 * gc.fovy * DEG), &g))
            return;
        sh.eased = 1;
        double way = cs->fly_way_on ? cs->fly_way : NAN;   /* (the way round as the last true view had it: never flips) */
        if (!cp_between(&g, &m, u > 0 ? u : 0, &sh, &way, &o) || !cp_view_of(pose, &o, v, eye))
            return;
        cs->fly_way = way, cs->fly_way_on = 1;             /* (a picture between's copy of cs: dropped with it) */
        if (cs == &M.cs && !M.at_between) {   /* (render1-vk157: the check's design of X's flight, its end the game's camera) */
            pd_note(PD_X, NULL, fly_time(), pose, view, tan_m);   /* (its source the menu's own camera: `view`) */
            pd_frame *k = &s_pd[2];
            k->btw = 1, k->ba = g, k->bb = m, k->bsh = sh, k->bway = way, k->our_tan = o.tan;
            pd_dest(gc.view, tan(0.5 * gc.fovy * DEG));
        }
    }
    memcpy(view, v, sizeof v);
    cs->fly_tan = (float)o.tan;
    *shift *= u > 0 ? u : 0;
}

/* the camera for the view at `now` from the machine's pose and road words (NULL: cs's held ones), cs advanced:
 * the eye, the look point, the frame's up, the page camera's place and look point (Blender units), the view (world to
 * camera, 3x4 row-major) and the lens shift. Returns -1 without a pose, 1 when a follow started afresh, else 0. The
 * true view (menu_view) and the pictures between (menu_view_at, on a copy of cs) both make the camera here. */
static int camera_make(cam_state *cs, const float pose[12], const menu_road_words *w, double now, int log, float eye[3],
                       float target[3], float up_out[3], float loc[3], float look[3], float view[12], float *shift)
{
    float pos[3], right[3], up[3], back[3], s;
    if (!pose_frame(pose, pos, right, up, back, &s))
        return -1;
    float raw[4][3];                                   /* the drawn frame, for the camera's floor below */
    memcpy(raw[0], pos, 12), memcpy(raw[1], right, 12), memcpy(raw[2], up, 12), memcpy(raw[3], back, 12);
    menu_road_in ri;
    double dt;
    const int fresh = follow_frame(cs, w, now, log, pos, right, up, back, s, &ri, &dt);
    camera_now(loc, look, shift);
    float tl[3], tk[3];
    cw_turned(loc, tl), cw_turned(look, tk);
    world_point(tl, pos, right, up, back, s, eye);
    world_point(tk, pos, right, up, back, s, target);
    if (ri.s > 0) {
        /* the camera's floor on the road: the eye kept road.floor over the plane of the road under the machine
         * (riding the road it is there already but where the road bends up beside the machine) */
        float n[3] = {ri.g_up[0], ri.g_up[1], ri.g_up[2]};
        v3_norm(n);
        const float d = (eye[0] - ri.g_at[0]) * n[0] + (eye[1] - ri.g_at[1]) * n[1] + (eye[2] - ri.g_at[2]) * n[2];
        const float need = ri.ground && d < s_road[10] * s ? (s_road[10] * s - d) * follow_weight() : 0;
        for (int i = 0; i < 3; i++)
            eye[i] += need * n[i];
        cs->lift = 0;
        if (log)
            fprintf(stderr, "menu: floor road %.3f lift %.3f\n", d, need);
    } else {
        /* the camera's floor: the smoothed camera sits low beside the machine (1.28 units over its floor), and a
         * lagging pitch or roll took it into the road or a wall on the way up a bank (seed-1 demo, copies
         * 1148-1172: dark for half a second). What it sits more than follow.max_drop below where the fixed
         * camera would (along the machine's up) is lifted back, the lift itself smoothed: up fast (0.04 s), back
         * slowly (0.3 s), a lift that followed every frame brought back half the shake; the look point stays */
        float rigid[3];
        world_point(loc, raw[0], raw[1], raw[2], raw[3], s, rigid);
        const float drop = (eye[0] - rigid[0]) * raw[2][0] + (eye[1] - rigid[1]) * raw[2][1] + (eye[2] - rigid[2]) * raw[2][2];
        const float need = drop < -s_follow[5] * s ? -s_follow[5] * s - drop : 0;
        cs->lift += (need - cs->lift) * (float)(1.0 - exp(-dt / (need > cs->lift ? LIFT_UP : LIFT_DOWN)));
        const float lift = cs->lift * follow_weight();   /* 0 on a page with no follow: the fixed camera exactly */
        for (int i = 0; i < 3; i++)
            eye[i] += lift * raw[2][i];
        if (log)
            fprintf(stderr, "menu: floor drop %.3f need %.3f lift %.3f\n", drop, need, lift);
    }
    /* the view (world to camera): rows right, up, back, as fn_8006F1F0 and its rigid inverse make it */
    float z[3], x[3], y[3];
    v3_sub(eye, target, z);
    v3_norm(z);
    v3_cross(up, z, x);
    v3_norm(x);
    v3_cross(z, x, y);
    const float *rows[3] = {x, y, z};
    for (int r = 0; r < 3; r++) {
        view[r * 4 + 0] = rows[r][0], view[r * 4 + 1] = rows[r][1], view[r * 4 + 2] = rows[r][2];
        view[r * 4 + 3] = -v3_dot(rows[r], eye);
    }
    if (cs == &M.cs && title_way() <= 0)
        s_tf.on = 0;                                       /* (START's next flight planned afresh) */
    /* MENU_FLIGHT_LOG=1 (tests): each true view of a flight, its share and field,
     * and the drawn machine's up in the picture (degrees from the picture's up: about 180 upside down) */
    static int flight_log = -1;
    if (flight_log < 0)
        flight_log = getenv("MENU_FLIGHT_LOG") != NULL;
    if (title_way()) {
        title_flight(cs, pose, raw[0], view, shift, flight_log);   /* (a title flight: the planner's camera, its eye, aim and up) */
        for (int i = 0; i < 3; i++) {
            eye[i] = -(view[i] * view[3] + view[4 + i] * view[7] + view[8 + i] * view[11]);
            target[i] = eye[i] - view[8 + i], up[i] = view[4 + i];
        }
    } else
        cs->fly_tan = -1, cs->fly_way_on = 0;              /* (the next flight's way round chosen afresh) */
    if (cs == &M.cs)
        M.fly_tan = cs->fly_tan;
    if (flight_log && cs == &M.cs && title_way())
        fprintf(stderr, "menu: flight %s u %.4f field tangent %.4f, the machine's up in the picture %.2f deg\n",
                title_way() < 0 ? "out" : "in", fly_now(fly_time()), cs->fly_tan, atan2f(v3_dot(raw[2], view), v3_dot(raw[2], view + 4)) / DEG);
    memcpy(up_out, up, 12);
    return fresh;
}

int menu_drawn_camera(float view[12], float *fovy, float *shift, double *at)
{
    if (!M.on || !M.dv_kind)
        return 0;
    memcpy(view, M.dv_view, sizeof M.dv_view);
    *fovy = M.dv_fovy, *shift = M.dv_shift, *at = M.dv_now;
    return M.dv_kind;
}

void menu_move_name(char *out, int n)
{
    static const char *const names[PAGES] = {"main", "solo", "garage", "parts", "race", "after", "options", "title", "drive", "online",
                                              "quick", "lobby", "practice", "replays", "custom", "create", "mods",
                                              "balance", "lan", "timeattack", "grandprix"};
    if (!M.tr_on) {
        snprintf(out, (size_t)n, "%s%s", names[M.page], M.page == PAGE_GARAGE ? "(swing)" : "");
        return;
    }
    const int tw = title_way();
    if (tw) {
        snprintf(out, (size_t)n, "%s", tw > 0 ? "START" : "BACK");
        return;
    }
    snprintf(out, (size_t)n, "%s>%s", names[M.tr_from], names[M.tr_to]);
}

int menu_view_at(const float machine_pose[12], const menu_road_words *road, double seconds, float view[12], float *lens_shift,
                 float proj[12])
{
    if (!M.on || !M.cam_ok || !M.viewed || !(seconds >= 0))
        return 0;
    const double now = M.now, step = M.now - M.cs.now;
    cam_state copy = M.cs;
    M.now = M.cs.now + seconds;                        /* (camera_now and follow_weight read the menu's clock) */
    M.at_share = step > 1e-6 ? seconds / step : 0, M.at_between = 1;
    float eye[3], target[3], up[3], loc[3], look[3], shift;
    float tanv = TAN_HALF_HFOV / M.aspect;
    if (!M.tr_on && game_page(M.page)) {
        /* Back (or X) has landed: the next true view is the game's own camera (the title view), where the flight ended; the
         * pictures before it are the game's camera there, as the flight's last share (0) was */
        const float at[3] = {machine_pose[3], machine_pose[7], machine_pose[11]};
        game_cam gc;
        game_camera_between(at, &gc);
        M.now = now, M.at_between = 0;
        if (!gc.ok)
            return 0;
        memcpy(view, gc.view, sizeof gc.view);
        shift = 0, tanv = tanf(0.5f * gc.fovy * DEG);
        copy.fly_tan = -1;
    } else {
        const int r = camera_make(&copy, machine_pose, road, M.now, 0, eye, target, up, loc, look, view, &shift);
        float sl_tan = 0;   /* (a scene load's camera at the moment asked: "A scene load's camera") */
        if (r == 0 && cc_menu_camera(machine_pose, view, eye, &sl_tan, &shift))
            copy.fly_tan = -1, tanv = sl_tan;
        M.now = now, M.at_between = 0;
        if (r != 0)
            return 0;
    }
    *lens_shift = shift;
    /* the picture's own lens against the true picture's (its field, menu_view's, and lens shift): the true projection
     * x = sx x + 2 shift z, y = sy y (sx = 1 / (tan(fovy/2) aspect), sy = 1 / tan(fovy/2): fn_1_5948 from the record's
     * field and aspect) times x' = a x + b z, y' = a y gives the picture's: a = tan_true / tan_picture,
     * b = 2 (shift - shift_true) tan_true aspect */
    if (copy.fly_tan > 0)
        tanv = copy.fly_tan;
    const float tan_true = tanf(0.5f * M.dv_fovy * DEG);
    const float a = M.dv_kind == 1 && tanv > 0 && tan_true > 0 ? tan_true / tanv : 1.0f;
    const float b = M.dv_kind == 1 ? 2.0f * (shift - M.dv_shift) * tan_true * M.aspect : 0.0f;
    for (int i = 0; i < 12; i++)
        proj[i] = 0;
    proj[0] = a, proj[2] = b, proj[5] = a, proj[10] = 1;
    return 1;
}

/* a 3x4 frame as a 4x4 (doubles) */
static void four_of(const mtx34 *a, double o[16])
{
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 4; k++)
            o[4 * i + k] = a->m[i][k];
    o[12] = o[13] = o[14] = 0, o[15] = 1;
}

int menu_host_at(double seconds, float host[MENU_HOST_KINDS][16])
{
    if (!M.on || !M.cam_ok || !M.viewed || !(seconds >= 0))
        return 0;
    /* the orbit's camera at the picture's moment (the true view's time + seconds, as menu_view_at's) */
    const double now = M.now, step = M.now - M.cs.now;
    float loc[3], look[3], shift;
    M.now = M.cs.now + seconds;
    camera_now(loc, look, &shift);
    M.now = now;
    /* kind 0, the pages: drawn with inv(cam) * world (load), so the picture's is inv(cam_t) * cam_N times the true one's */
    static const float z_up[3] = {0, 0, 1};
    mtx34 ft, inv;
    camera_frame(loc, look, z_up, &ft);
    m34_rigid_inverse(&inv, &ft);
    double a[16], b[16];
    four_of(&inv, a);
    four_of(&M.cam_now, b);
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++)
            host[0][4 * i + k] = (float)(a[4 * i] * b[k] + a[4 * i + 1] * b[4 + k] + a[4 * i + 2] * b[8 + k] + a[4 * i + 3] * b[12 + k]);
    /* kinds 1-3, the Garage's room: from the camera as the true picture drew it; the turntable on as far as the
     * picture is toward the next true one (the menu's step since the true view: the turntable's angle there now) */
    if (M.room_drawn) {
        float by = s_spin - M.room_spin;
        by = by > 180 ? by - 360 : by < -180 ? by + 360 : by;   /* (the stand and the machine on it: the turntable's) */
        const double share = step > 1e-6 ? seconds / step : 0, k = share < 1.5 ? share : 1.5;
        garage_host(M.room_loc, M.room_look, loc, look, M.room_scale, (float)(by * k), (float)(by * k),
                    (float (*)[16])host[1]);
    } else
        for (int j = 1; j < 4; j++)
            for (int k = 0; k < 16; k++)
                host[j][k] = k % 5 == 0 ? 1.0f : 0.0f;
    /* kinds 4 and 5, CHOOSE's turning machines: on by their turn's speed as drawn */
    garage_grid_host(seconds < 1.5 * step ? seconds : 1.5 * step, (float (*)[16])host[4]);
    /* kinds 6 and 7, the Garage backdrop's two scrolls: on by the room's clock's coming step */
    {
        const double share = step > 1e-6 ? seconds / step : 0;
        garage_backdrop_host(share < 1.5 ? share : 1.5, (float (*)[16])host[6]);
    }
    return 1;
}

void menu_view(void *user, uint32_t viewport, int after)
{
    (void)user;
    if (!M.on && viewport == 0 && after == 0)
        cc_view_shift();                                   /* (a menu-off change's camera: its lens shift, the way back's) */
    if (!M.on || viewport != 0)
        return;
    if (after == GFX_VIEW_BEFORE) {
        if (M.overridden)
            return;
        s_shown_cam.ok = 0;                                /* (until this view is known: the live fade's camera) */
        const int was_ok = M.cam_ok;
        M.cam_ok = 0;                                      /* (until this view is the menu's) */
        const uint32_t g = sim_g32(REC_POINTERS);
        if (!g)
            return;
        if (sim_g32(g) & 0x80000000u)
            return;                                        /* the game's free camera: left alone */
        const int mode = (int8_t)sim_g8(g + 0x48);
        if (mode == 11)
            return;
        uint32_t o_fov = 8, o_aspect = 0xC, o_eye = 0x10, o_a = 0xAC, o_b = 0xDC, rec;
        int chase = 1;
        if (mode == 9 || mode == 10) {
            rec = sim_g32(REC_POINTERS + 8);
            o_fov = 0x58, o_aspect = 0x60, o_eye = 0x1C, o_a = 0xFC, o_b = 0x12C, chase = 0;
        } else
            rec = sim_g32(REC_POINTERS + 4);
        if (!rec)
            return;
        float pose[12], pos[3], ax[3][3], up[3], eye[3], target[3], loc[3], look[3], view[12], s;
        menu_road_words words;
        if (!machine_pose(pose) || !pose_frame(pose, pos, ax[0], ax[1], ax[2], &s))
            return;
        if (s_lv.rebase) {                                 /* a live switch's new race, its first view: the menu's camera
                                                            * goes on from its place relative to the machine */
            s_lv.rebase = 0;
            cam_rebase(&M.cs, s_lv.from, pose);
            cc_carry_begin();   /* (the camera's motion against the machine carried too: "THE ONE CAMERA PLANNER's readers") */
        }
        /* A game page at rest (the title, driving) draws the record as it is in memory. A camera of ours still in it
         * (a landing in a frame without a step of its own; before native/btwdrive every landing) goes out first, as
         * before the game's camera task, so the read below, the picture log's T rows (M.dv_view) and the pictures
         * between all have the view this frame draws. game_record() alone hid that fault: it returned the kept copy
         * of the game's camera while the record, and so the picture, held the menu's a step old. Counted and said:
         * the step should have left the record the game's (menu_step_camera) */
        if (game_page(M.page) && !M.tr_on && menu_game_camera_restore() && !dl_on()) {   /* (a drive's load: ours, from dl_step) */
            static unsigned said;
            if (said++ < 8)
                fprintf(stderr, "menu: view: the game's own camera is drawn, and this frame's step had left a camera of ours in "
                        "its record (taken out before the draw; %u so far): the step's culling and sound were that camera's\n", said);
        }
        /* the game's own camera as the step left it in its record (the title's flights start on it or end on it) */
        {
            game_camera_read(rec, o_b, o_fov, &M.game);
            /* the TV camera cuts between its shots on its own (every ~210 steps, fn_1_FCB0): one in mid-flight would
             * jump the picture (the share of the game's camera left). From such a cut on, the flight leaves from the
             * game's camera as it was before it, carried along with the machine (translated by its move) */
            const int kind = mode * 16 + (chase ? 0 : (int)(int16_t)sim_g16(rec + 2) & 15);
            const float u_now = fly_now(fly_time());
            if (!title_way())
                M.hold = 0;
            else if (!M.hold && M.game_kind != kind && fly_time() > 0 && u_now > 0 && u_now < 1 && M.game_held.ok) {
                M.hold = 1;
                memcpy(M.hold_pos, M.game_pos, sizeof M.hold_pos);
                fprintf(stderr, "menu: the game's camera cut in mid-flight (%d to %d): the flight leaves from its last shot\n",
                        M.game_kind, kind);
            }
            M.game_kind = kind;
            memcpy(M.game_pos, pos, sizeof M.game_pos);
            if (M.hold) {
                const float *R = M.game_held.view;
                M.game = M.game_held;
                for (int i = 0; i < 3; i++)
                    M.game.eye[i] += pos[i] - M.hold_pos[i];
                for (int r = 0; r < 3; r++)
                    M.game.view[4 * r + 3] = -(R[4 * r] * M.game.eye[0] + R[4 * r + 1] * M.game.eye[1] + R[4 * r + 2] * M.game.eye[2]);
            } else
                M.game_held = M.game;
            float d[3];
            v3_sub(pos, M.game.eye, d);
            M.game_dist = sqrtf(v3_dot(d, d)) / s;
            if (title_way() < 0 && !M.fly_planned && fly_time() >= 0 && M.game.ok)
                fly_plan(M.game_dist);                     /* the way out: planned as it leaves (the TV camera's first
                                                            * shot, fn_1_EBE4's kind 2, starts far behind and closes in
                                                            * within a second; a later cut of its own is held) */
            const char *dbg = menu_debug_env();
            if (dbg && atoi(dbg) == 3) {                   /* the game's camera, each view */
                float e2[3];
                for (int i = 0; i < 3; i++)                /* the record's own eye, against the view's */
                    e2[i] = sim_gf(rec + o_eye + 4u * (uint32_t)i);
                /* the eye of the view in the record's memory now (what the step left there: the game's own, or the
                 * camera of ours it put in, which this draw overwrites unless the page is the game's) */
                float mv[12], e3[3];
                for (int i = 0; i < 12; i++)
                    mv[i] = sim_gf(rec + o_b + 4u * (uint32_t)i);
                for (int i = 0; i < 3; i++)
                    e3[i] = -(mv[i] * mv[3] + mv[4 + i] * mv[7] + mv[8 + i] * mv[11]);
                fprintf(stderr, "menu: game camera mode %d racer %d kind %d/%d eye %.2f %.2f %.2f (record's %.2f %.2f %.2f, its view's "
                        "in memory %.2f %.2f %.2f%s) "
                        "fovy %.2f machine %.2f %.2f %.2f dist %.1f flight field %.3f page %d tr %d way %d\n", mode, chase ? (int)(int16_t)sim_g16(rec + 2) :
                        (int)(int16_t)sim_g16(rec + 6), chase ? -1 : (int)(int16_t)sim_g16(rec + 2),
                        chase ? -1 : (int)(int16_t)sim_g16(rec + 0x12), M.game.eye[0], M.game.eye[1], M.game.eye[2],
                        e2[0], e2[1], e2[2], e3[0], e3[1], e3[2], chase ? sim_g16(rec + 0xA8) == 2 ? ", kind 2" : ", kind 0" : "",
                        M.game.fovy, pos[0], pos[1], pos[2], M.game_dist, M.fly_tan, M.page,
                        M.tr_on, title_way());
            }
        }
        if (game_page(M.page) && !M.tr_on) {
            /* the title view: the game's own camera, untouched; the menu's camera made all the same, so its follow is
             * warm when START flies to it. The race's HUD hidden as under the pages */
            camera_make(&M.cs, pose, road_words(&words) ? &words : NULL, M.now, 0, eye, target, up, loc, look, view, &M.shift_now);
            if (road_words(&words))
                M.cs.words = words, memcpy(M.cs.pos, pos, sizeof M.cs.pos), M.cs.have_words = 1;
            else
                M.cs.have_words = 0;
            M.rec = rec, M.rec_size = 0;                   /* (nothing of the record is written) */
            M.no2d_saved = sim_g8(G_NO_2D);
            M.overridden = 1, M.viewed = 1, M.cam_ok = 0, M.game_cam = 1, M.scale_now = s, M.shift_now = 0;
            m34_identity(&M.cam_now);
            M.aspect = sim_gf(rec + o_aspect);
            if (!(M.aspect > 0.5f && M.aspect < 4.0f))
                M.aspect = 16.0f / 9.0f;
            if (M.page == PAGE_TITLE)                      /* (driving: the race's 2D as in a race; the HUD: menu_hud_over) */
                *(uint8_t *)sim_host(G_NO_2D) = 1;
            memcpy(M.dv_view, M.game.view, sizeof M.dv_view);
            M.dv_fovy = M.game.fovy, M.dv_shift = 0, M.dv_now = M.now, M.dv_kind = M.game.ok ? 2 : 0;
            if (M.game.ok && !M.hold) {                    /* (the live fade's camera: the game's own, as drawn) */
                memcpy(s_shown_cam.view, M.game.view, sizeof s_shown_cam.view);
                memcpy(s_shown_cam.pose, pose, sizeof s_shown_cam.pose);
                s_shown_cam.fovy = M.game.fovy, s_shown_cam.shift = 0, s_shown_cam.ok = 1;
            }
            if (chase)
                dl_view(rec, pose);                        /* driving through a load: ours in the record ("Driving through a load") */
            else if (M.game.ok)                            /* (the TV camera shown: START's flight's source, moving as it moved) */
                cc_history(pose, M.game.view, tan(0.5 * M.game.fovy * DEG), dl_now());
            return;
        }
        M.game_cam = 0;
        dl_not_drawn();   /* (render1-vk162: the drive's camera is not this view's: the menu's path draws it) */
        memcpy(M.drawn, pose, sizeof M.drawn);
        const int have = road_words(&words);
        const char *dbg = menu_debug_env();
        /* MENU_VIEW_AT_CHECK=1 (tests): menu_view_at with this step's pose and road words at the real time since the
         * last view must give this view (its continuity with the pictures between) */
        static int at_check = -1;
        if (at_check < 0)
            at_check = getenv("MENU_VIEW_AT_CHECK") != NULL;
        float at_view[12], at_shift = 0;
        int at_made = 0;
        if (at_check) {
            M.cam_ok = was_ok;
            float at_proj[12];
            at_made = menu_view_at(pose, have ? &words : NULL, M.now - M.cs.now, at_view, &at_shift, at_proj);
            M.cam_ok = 0;
        }
        camera_make(&M.cs, pose, have ? &words : NULL, M.now, dbg && atoi(dbg) == 2, eye, target, up, loc, look, view, &M.shift_now);
        float sl_tan = 0;   /* (a scene load's camera, held in the machine's frame: "A scene load's camera") */
        if (cc_menu_camera(pose, view, eye, &sl_tan, &M.shift_now))
            for (int i = 0; i < 3; i++)
                target[i] = eye[i] - view[8 + i], up[i] = view[4 + i], loc[i] = eye[i], look[i] = target[i];
        if (at_check) {
            static unsigned n, made, equal;
            static float most;
            float d = fabsf(at_shift - M.shift_now);
            for (int i = 0; i < 12; i++)
                d = fmaxf(d, fabsf(at_view[i] - view[i]));
            n++, made += at_made != 0;
            if (at_made)
                equal += d == 0, most = fmaxf(most, d);
            if (n % 300 == 0)
                fprintf(stderr, "menu: view_at check %u views, %u made, %u equal, largest difference %g\n", n, made, equal, most);
        }
        if (have)
            M.cs.words = words, memcpy(M.cs.pos, pos, sizeof M.cs.pos);
        M.cs.have_words = have;
        if (dbg)
            fprintf(stderr, "menu: machine at %.2f %.2f %.2f scale %.3f, camera mode %d, aspect %.3f\n", pos[0], pos[1], pos[2], s,
                    mode, sim_gf(rec + o_aspect));
        M.rec = rec, M.rec_size = chase ? 0x1FC : 0x1E0;   /* (fn_1_5124's blocks: 0x1FC a chase record, 0x1E0 the TV's) */
        memcpy(M.rec_saved, sim_host(rec), M.rec_size);
        M.no2d_saved = sim_g8(G_NO_2D);
        M.overridden = 1, M.viewed = 1, M.cam_ok = 1, M.scale_now = s;
        static const float z_up[3] = {0, 0, 1};
        camera_frame(loc, look, z_up, &M.cam_now);
        M.aspect = sim_gf(rec + o_aspect);
        if (!(M.aspect > 0.5f && M.aspect < 4.0f))
            M.aspect = 16.0f / 9.0f;
        const float *x = view, *y = view + 4, *z = view + 8;
        {
            const char *e = menu_debug_env();
            if (e && atoi(e) == 2)
                fprintf(stderr, "menu: view %.4f eye %.4f %.4f %.4f x %.6f %.6f %.6f y %.6f %.6f %.6f z %.6f %.6f %.6f loc %.4f %.4f %.4f look %.4f %.4f %.4f shift %.4f aspect %.4f\n",
                        M.now, eye[0], eye[1], eye[2], x[0], x[1], x[2], y[0], y[1], y[2], z[0], z[1], z[2], loc[0], loc[1], loc[2],
                        look[0], look[1], look[2], M.shift_now, M.aspect);
        }
        for (int i = 0; i < 12; i++) {
            sim_stf(sim_host(rec + o_a + 4u * (uint32_t)i), view[i]);
            sim_stf(sim_host(rec + o_b + 4u * (uint32_t)i), view[i]);
        }
        put3(rec + o_eye, eye);
        if (chase) {
            put3(rec + 0x28, target), put3(rec + 0x64, up);
            /* the chase camera's kind (+0xA8, fn_1_AA54): 2, the game's own after the goal (machine flag 0x10000),
             * a camera looking at the machine from outside. At 0 (behind the machine) the draws take the seat's own
             * forms: the burner (fn_1_98F28) draws its flames with the depth test off (fn_80074918(1, 7, 0)), seen
             * through the body from the menu's front and side views. put_back restores it before the next step. */
            sim_s16(rec + 0xA8, 2);
        }
        float tanv = TAN_HALF_HFOV / M.aspect;
        if (M.fly_tan > 0)                                 /* a title flight: the planner's field */
            tanv = M.fly_tan;
        if (sl_tan > 0)
            tanv = sl_tan;
        const float fovy = 2.0f * atanf(tanv) / DEG;
        sim_stf(sim_host(rec + o_fov), fovy);
        memcpy(M.dv_view, view, sizeof M.dv_view);
        M.dv_fovy = fovy, M.dv_shift = M.shift_now, M.dv_now = M.now, M.dv_kind = 1;
        cc_history(pose, view, tanv, M.now);               /* (the menu camera's own motion, for a change's start) */
        memcpy(s_shown_cam.view, view, sizeof s_shown_cam.view);   /* (the live fade's camera: the menu's, as drawn) */
        memcpy(s_shown_cam.pose, pose, sizeof s_shown_cam.pose);
        s_shown_cam.fovy = fovy, s_shown_cam.shift = M.shift_now, s_shown_cam.ok = 1;
        *(uint8_t *)sim_host(G_NO_2D) = 1;                 /* no 2D layers behind the menu (no race HUD: menu_hud_over) */
    } else if (after == 0 && M.overridden && !M.game_cam) {
        float *v = (float *)sim_host(GAME_PROJ);
        if (sim_ldf(&v[0]) == 0.0f) {                      /* perspective: the lens shift (the machine to the right) */
            sim_stf(&v[2], 2.0f * M.shift_now);
            GXSetProjectionv(v);
        }
    }
}

/* ---- the outgoing race's camera through a live fade (app_races.c; README.md "The live fade", "The fade's camera") ----
 * The owner (2026-11-16): "The crossfade does not take into account the camera of the machine that is driving. It needs to
 * match it." Through the fade both races are seen from the same place relative to their followed machine, so that machine
 * stands still on the screen and only the world around it crossfades. The shown race's camera leads (the owner's design at
 * the live fade: "the camera view gets locked exactly to whatever the view for the next track is"): whatever it is drawn
 * from (the menu's camera, the game's own on the title, the lobby's held TV camera), its view and the followed machine's
 * pose at its last true view are kept (menu_view: s_shown_cam), and the outgoing race's camera is that view carried from
 * the shown machine's frame into the outgoing machine's (layer_step_camera): the same rotation and place relative to the
 * machine, its field and lens shift, put into the outgoing race's game camera in its own step before it culls (the
 * one-camera rule: menu_game_camera_apply, s_gcam is each race's own). A machine's frame is its drawn pose's (body +0x14C:
 * place, turn, tilt, the hits' wobble), made rigid; a machine of another size keeps the same share of the picture.
 * The menu's own camera goes on without a jump at the cut: its follow state (s_cw cut, menu_view: cam_rebase) is carried
 * from the outgoing machine's frame into the new one's, so the new race starts from the camera's last place relative to its
 * machine. The outgoing race's step runs a frame of the shown race's before the shown race's (app_races.c live_frame), so it
 * takes the shown race's view of the frame before: its machine stands where the shown one stood a frame earlier (the
 * camera's change relative to the machine in a frame: its smoothing's, small). Its pictures between are its own (app_races.c,
 * runahead.h TakeLayer and LayerFor: its camera and machines between its own steps). */
/* a drawn pose's frame, rigid: its place, its axes (columns right, up, back: up x back, back, then back x right) and scale */
typedef struct { float o[3], r[3][3], s; } rframe;
static int rframe_of(const float pose[12], rframe *f)
{
    float pos[3], right[3], up[3], back[3], s;
    if (!pose_frame(pose, pos, right, up, back, &s))
        return 0;
    float x[3], y[3];
    v3_cross(up, back, x);
    v3_norm(x);
    v3_cross(back, x, y);
    for (int i = 0; i < 3; i++)
        f->o[i] = pos[i], f->r[i][0] = x[i], f->r[i][1] = y[i], f->r[i][2] = back[i];
    f->s = s;
    return 1;
}
/* the turn from frame a's axes to frame b's: m = Rb Ra^T */
static void rframe_turn(const rframe *a, const rframe *b, double m[3][3])
{
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            m[i][j] = (double)b->r[i][0] * a->r[j][0] + (double)b->r[i][1] * a->r[j][1] + (double)b->r[i][2] * a->r[j][2];
}
/* ---- THE ONE CAMERA PLANNER's readers (menu_camplan.h is the planner; render1-vk145, fzgx-docs agent_docs/render1/
 * camera-handover.md "Session 2: one planner") ----
 * The owner, 2026-11-29: "Should the camera not always be perfectly keyframed to whatever camera it is going into?", and "One
 * singular way". Every change of world's camera is ONE plan of the one planner (s_cc): the readers below hand it its SOURCE
 * (the camera shown as the change begins, moving as it moved), its DESTINATION (the camera that takes over, read as it is at
 * each frame it can be read; a stand-in until then), its ANCHOR (the followed machine: the camera is held in its drawn frame,
 * so that machine never turns on the screen), its clock and its SHAPE (the change's numbers); the planner gives the camera at
 * each moment, its lens shift, and whether it has landed (the cut waits for that: menu_change_landed). By change:
 *   a race's or a replay's start from the menu (RACE, REPLAY): from the menu's camera as drawn (its motion from the drawn
 *     views' history), to the race's own chase camera read from the race behind (at its gate, or running on unseen: its next
 *     step the lead; a replay stands: none); the demo's own chase camera the stand-in. Drawn by the menu's camera path
 *     (menu_view, menu_view_at), or, under the drive at rest, in the drive's record (the drive's page draws the game's own);
 *   the drive's load (MENU under the drive): from the game's chase camera as this step made it, to the new race's chase
 *     camera's settled framing at its start (read behind), there by the build's start; then a second plan from there into the
 *     game's own chase camera, read each frame, over `drive_settle`: at its end the game's own;
 *   the way back (BACK): from the race's camera (a replay's TV camera kind too), to the menu's framing of the page it comes
 *     back to on the demo's next race waiting behind (as the menu's first view will make it); the lens shift to the page's;
 *   the retry (SAME): from the race's chase camera, to the camera of the race's first moment (taken as it was first drawn:
 *     menu_retry_first; its next step the lead); first person at both ends: none (the game's own);
 *   the retry past the reach (AGAIN): from the race's chase camera, to the new race's at its wait behind (its next step the
 *     lead); first person at both ends: a straight slide, the record's kind left the game's.
 * With the menu off (BACK, SAME, AGAIN) ours goes into the race's record in its step (menu_game_camera_apply), in the frames
 * that run no camera task too (menu_change_apply); the pictures between are THE ONE BETWEEN's (app_menu.c). */
#define SL_REPLAY_STAND_FOVY 55.0   /* the chase camera's field at a standstill (its record's +8; rq-13: cfov 55 at the replay's first step) */
enum { CC_RACE, CC_REPLAY, CC_MENU, CC_BACK, CC_SAME, CC_AGAIN,   /* (app_sceneload.h app_world) */
       CC_CARRY };   /* (ours: a live course switch's cut under the menu, cc_carry_begin) */
static const char *const CC_NAMES[] = {"a race's start", "a replay's start", "the drive's load", "the way back", "the retry",
                                       "the retry past the reach", "a course switch's cut"};
__attribute__((weak)) double app_sceneload_camera_span(void);        /* (a race start's: 0 at START, 1 a true frame before OUT's end) */
__attribute__((weak)) double app_sceneload_cut_due(void);
__attribute__((weak)) int app_sceneload_camera_numbers(double *late, double *settle);
__attribute__((weak)) int app_sceneload_over(double t);
__attribute__((weak)) void app_sceneload_end(void);
__attribute__((weak)) const uint8_t *app_races_ready_bias(void);
__attribute__((weak)) const uint8_t *app_races_behind_bias(void);   /* (render1-vk136: a race of the lobby's running on unseen) */
__attribute__((weak)) int app_world_change_clock(int to, double *t);
static struct {
    int on;               /* 1 the way to the cut (ours drawn: a race start's clock the menu's), 2 after a race start's cut (the
                           * race's own camera, untouched: its HUD held to its beat, its clock by true frames) */
    int to;               /* CC_* */
    int seat;             /* the anchor: the followed racer */
    int menu;             /* drawn by the menu's camera path; else ours in the game's record */
    int keep_kind;        /* first person at both ends (the retry past the reach): the record's kind left the game's */
    int fresh;            /* the source taken again from the camera the plan's first step would have drawn */
    int clk;              /* (render1-vk157) a race start begun under the drive: its clock true frames (dl_now), not the menu's */
    int live;             /* (render1-vk157) a race start: its source the camera it leaves, read live each view (cc_live) */
    cp_plan p;
    double t0;            /* the clock's zero: M.now (a race start's), dl_now() (a drive's load's leg) */
    double t_cut, tau, t_view;
    uint64_t f_cut, f_view;
    double t_step, tan_step;   /* the last step's camera's time and field (the pictures between go on from it) */
    float shift_step;
} s_cc;
static cp_history s_hist;     /* the drawn views (the menu's camera path, the drive's record): the source's own motion */
/* the change's shape: its span, the late read's window (one pair for every change: app_sceneload.c N cam_late, cam_settle) */
static cp_shape cc_shape(double span)
{
    cp_shape sh;
    memset(&sh, 0, sizeof sh);
    sh.span = span, sh.late_u = 0.75, sh.settle = 0.5;
    if (app_sceneload_camera_numbers)
        app_sceneload_camera_numbers(&sh.late_u, &sh.settle);
    return sh;
}
/* the anchor's drawn pose in the race shown */
static int cc_pose(int seat, float pose[12])
{
    const uint32_t m = sim_img_machine((uint32_t)seat);
    if (m < 0x80000000u || m >= 0x81800000u)
        return 0;
    for (int i = 0; i < 12; i++)
        pose[i] = sim_gf(m + 0x14C + 4u * (uint32_t)i);
    return 1;
}
/* a drawn view of the source kept (menu_view: the menu's camera path; the drive's record): its motion at a change's start */
static void cc_history(const float pose[12], const float view[12], double tanv, double now)
{
    cp_local l;
    if (s_cc.on || M.at_between || !cp_local_of(pose, view, tanv, &l)) {
        cp_history_add(&s_hist, (int)menu_seat(), NULL, now);
        return;
    }
    cp_history_add(&s_hist, (int)menu_seat(), &l, now);
}
static double dl_now(void) { return (double)app_frame_number() * CP_FIELD_S; }
/* ---- The race's chase camera at its gate, read (the coordinator's task 1, 2026-11-19 night: at the cut the game's camera
 * slid at once toward its settled place while ours had come to rest) ----
 * The game's chase camera (fn_1_90E0, its kind +0xA8 0) eases each step toward a goal it makes from its view's row of the
 * table (fn_1_8B10: lbl_1_data_36EC by the view +0xA4, or the machine's own first-person place for view 0) and the
 * machine's speed: at a standstill (the machine's speed +0x17C 0, so its field's term 0) the goal is x = x0 + lerp (x2 -
 * x0), y = y0 + lerp (y2 - y0), angle = a0 + (f32)(lerp (a2 - a0)) / 2 (lerp the record's +0x70), and each step +0x8C.y +=
 * (x - +0x8C.y) k, +0x8C.z += (y - +0x8C.z) k, +0x6 += k (angle - +0x6) (k the rodata's 0.15, .rodata 0x2D8; the angle an
 * s16, truncated); the eye = R (+0x34) +0x8C + the machine's place, the aim turned by +0x6 about R's x; the field (+8)
 * is not eased at a standstill. This is the step after the one the race waits at, from those data: the eye moved by R (0,
 * k (x - +0x8C.y), k (y - +0x8C.z)), the aim by the angle's first update. Read only: fn_1_8B10 writes only its output (a
 * buffer of ours). `share` > 0: that share of the way to the goal in place of the step's k (1: the settled framing itself,
 * the goal a drive's load's camera moves to; there the machine may be moving: the goal then takes the speed's share of the
 * row as fn_1_90E0 does) */
extern void fn_1_8B10(void *camera, void *output);   /* camera.c (the decomp, the native tree's): the view's table row */
static int cc_first_step(const uint8_t *r, const game_cam *g, float view4[12], double *gap, int *turn, int *view_id, double *k_out,
                         double share)
{
    if (!g->ok || (int16_t)sim_ld16(r + 0xA8) != 0)
        return 0;
    const int view = (int16_t)sim_ld16(r + 0xA4), seat = (int16_t)sim_ld16(r + 2);
    if (view < 0 || view >= 5 || seat < 0 || seat >= 30)
        return 0;
    const uint32_t m = sim_img_machine((uint32_t)seat);
    if (m < 0x80000000u || m >= 0x81800000u || (share <= 0 && sim_gf(m + 0x17C) != 0.0f))
        return 0;   /* (the step: only at a standstill, the field not eased there; the goal alone: any speed) */
    uint8_t out[0x24];
    memset(out, 0, sizeof out);
    fn_1_8B10((void *)r, out);
    float x0 = sim_ldf(out), y0 = sim_ldf(out + 4);
    const float x2 = sim_ldf(out + 0x18), y2 = sim_ldf(out + 0x1C);
    int16_t a0 = (int16_t)sim_ld16(out + 8);
    const int16_t a2 = (int16_t)sim_ld16(out + 0x20);
    if (share > 0 && view != 3) {   /* (a machine moving: fn_1_90E0's speed share of the row first, fovt = clamp(speed, rodata
                                     * 0x230, 0x290) / 0x290: x0 + fovt (x1 - x0), the same for y and the angle (an s16); 0 at
                                     * rest, so the standstill goal above is this one's) */
        const uint32_t lo = sim_g32(SIM_RODATA(0x230)), hi = sim_g32(SIM_RODATA(0x290));
        float flo, fhi, v = sim_gf(m + 0x17C);
        memcpy(&flo, &lo, 4), memcpy(&fhi, &hi, 4);
        if (!(fhi > 0))
            return 0;
        float ft = v < flo ? flo : v > fhi ? fhi : v;
        if (!isfinite(ft))
            ft = flo;
        ft /= fhi;
        const float x1 = sim_ldf(out + 0xC), y1 = sim_ldf(out + 0x10);
        const int16_t a1r = (int16_t)sim_ld16(out + 0x14);
        x0 = x0 + (float)(ft * (x1 - x0)), y0 = y0 + (float)(ft * (y1 - y0));
        a0 = (int16_t)(a0 + (float)(ft * (float)(a1r - a0)));
    }
    const float lerp = sim_ldf(r + 0x70);
    float gx = x0, gy = y0;
    gx += (float)(lerp * (x2 - gx));
    gy += (float)(lerp * (y2 - gy));
    const int16_t ga = (int16_t)(a0 + (double)(float)(lerp * (float)(a2 - a0)) / 2.0);
    const uint32_t kh = sim_g32(SIM_RODATA(0x2D8)), kl = sim_g32(SIM_RODATA(0x2DC));
    const uint64_t kb = (uint64_t)kh << 32 | kl;
    double k;
    memcpy(&k, &kb, sizeof k);
    if (!(k > 0 && k <= 1))
        return 0;
    const double ks = share > 0 ? share : k;
    const int16_t ca = (int16_t)sim_ld16(r + 6), a1 = (int16_t)(ca + ks * (ga - ca));
    float R[12];
    for (int i = 0; i < 12; i++)
        R[i] = sim_ldf(r + 0x34 + 4u * (uint32_t)i);
    const float cx = sim_ldf(r + 0x90), cy = sim_ldf(r + 0x94);
    const double dy = ks * (gx - cx), dz = ks * (gy - cy);
    double dw[3], ax[3] = {R[0], R[4], R[8]};
    for (int i = 0; i < 3; i++)
        dw[i] = (double)R[4 * i + 1] * dy + (double)R[4 * i + 2] * dz;
    const double an = sqrt(ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]);
    for (int i = 0; i < 3; i++)
        ax[i] /= an > 0 ? an : 1;
    const double th = (double)(int16_t)(a1 - ca) * (2 * 3.14159265358979323846 / 65536.0), c = cos(th), sn = sin(th);
    double Rw[3][3];   /* (the turn th about R's x, Rodrigues) */
    const double K[3][3] = {{0, -ax[2], ax[1]}, {ax[2], 0, -ax[0]}, {-ax[1], ax[0], 0}};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            Rw[i][j] = (i == j ? c : 0) + sn * K[i][j] + (1 - c) * ax[i] * ax[j];
    double eye[3];
    for (int i = 0; i < 3; i++)
        eye[i] = g->eye[i] + dw[i];
    for (int rr = 0; rr < 3; rr++) {   /* (the camera's axes, the view's rows, turned; then its place) */
        double row[3];
        for (int i = 0; i < 3; i++)
            row[i] = a1 == ca ? g->view[4 * rr + i] : Rw[i][0] * g->view[4 * rr] + Rw[i][1] * g->view[4 * rr + 1] + Rw[i][2] * g->view[4 * rr + 2];
        for (int i = 0; i < 3; i++)
            view4[4 * rr + i] = (float)row[i];
        view4[4 * rr + 3] = (float)-(row[0] * eye[0] + row[1] * eye[1] + row[2] * eye[2]);
    }
    {   /* (what is left to the settled framing, for the log: the eye's whole way and the angle's whole turn, s16 units) */
        const double Y = gx - cx, Z = gy - cy;
        double w2 = 0;
        for (int i = 0; i < 3; i++) {
            const double d = (double)R[4 * i + 1] * Y + (double)R[4 * i + 2] * Z;
            w2 += d * d;
        }
        *gap = sqrt(w2), *turn = (int16_t)(ga - ca);
    }
    *view_id = view, *k_out = k;
    return isfinite(view4[0] + view4[3] + view4[7] + view4[11]);
}
/* the chase camera of the race whose memory is read (the shown race's, or a race behind's under ppc_mem_bias), in its
 * machine's frame: `next` its own next step's framing (cc_first_step; tan 0 none), `goal` its settled framing (tan 0 none) */
static int cc_chase_here(cp_local *l, cp_local *next, cp_local *goal)
{
    if (next)
        memset(next, 0, sizeof *next);
    if (goal)
        memset(goal, 0, sizeof *goal);
    const uint32_t g = sim_g32(REC_POINTERS);
    if (!g || (sim_g32(g) & 0x80000000u))
        return 0;
    const int mode = (int8_t)sim_g8(g + 0x48);
    const uint32_t rec = sim_g32(REC_POINTERS + 4u);
    if (mode == 11 || mode == 9 || mode == 10 || rec < 0x80000000u || rec >= 0x81800000u)
        return 0;
    const int follow = (int16_t)sim_g16(rec + 2);
    const uint32_t m = sim_img_machine(follow >= 0 && follow < 30 ? (uint32_t)follow : 0u);
    if (m < 0x80000000u || m >= 0x81800000u)
        return 0;
    float pose[12];
    for (int i = 0; i < 12; i++)
        pose[i] = sim_gf(m + 0x14C + 4u * (uint32_t)i);
    game_cam gc;
    game_camera_read(rec, 0xDC, 8, &gc);
    /* (a chase camera is near its machine: a record not yet a chase camera's, the race's first steps or a race standing
     * behind the build with the game's own record left from before, is far: not taken) */
    if (!(gc.ok && cp_local_of(pose, gc.view, tan(0.5 * gc.fovy * DEG), l) && cp_radius(l) < 40.0))
        return 0;
    float v4[12];
    double gap, k;
    int turn, view;
    if (next && cc_first_step(game_record(rec), &gc, v4, &gap, &turn, &view, &k, 0) &&
        !cp_local_of(pose, v4, tan(0.5 * gc.fovy * DEG), next))
        next->tan = 0;
    if (goal && (!cc_first_step(game_record(rec), &gc, v4, &gap, &turn, &view, &k, 1) ||
                 !cp_local_of(pose, v4, tan(0.5 * gc.fovy * DEG), goal)))
        goal->tan = 0;
    return 1;
}
/* the same, of the race waiting behind the shown one (at rest at its gate, or a lobby's race running on unseen, read only
 * between its whole steps: render1-vk136): 1 read; *waits 1 when it stood at rest to be read */
static int cc_behind(cp_local *l, cp_local *next, cp_local *goal, int *waits)
{
    const uint8_t *b = app_races_ready_bias ? app_races_ready_bias() : NULL;
    *waits = b != NULL;
    if (!b && app_races_behind_bias)
        b = app_races_behind_bias();
    if (!b)
        return 0;
    uint8_t *const was = ppc_mem_bias;
    ppc_mem_bias = (uint8_t *)b;   /* (its memory read, nothing written; the game thread's own base put back at once) */
    const int ok = cc_chase_here(l, next, goal);
    ppc_mem_bias = was;
    return ok;
}
/* the chase record's camera in the drawn frame of its machine: 0 none (a TV or free camera) */
static int cc_chase_local(cp_local *l, int *seat)
{
    const uint32_t g = sim_g32(REC_POINTERS), rec = sim_g32(REC_POINTERS + 4u);
    if (!g || (sim_g32(g) & 0x80000000u) || rec < 0x80000000u || rec >= 0x81800000u)
        return 0;
    const int mode = (int8_t)sim_g8(g + 0x48), s = (int16_t)sim_g16(rec + 2);
    float pose[12];
    if (mode == 9 || mode == 10 || mode == 11 || s < 0 || s >= 30 || !cc_pose(s, pose))
        return 0;
    game_cam gc;
    game_camera_read(rec, 0xDC, 8, &gc);
    if (!gc.ok || !cp_local_of(pose, gc.view, tan(0.5 * gc.fovy * DEG), l))
        return 0;
    *seat = s;
    return 1;
}

/* ---- a race's or a replay's start (RACE, REPLAY) ----
 * The owner: "your machine can be in any type of position". Through the way out and its void the machine never turns on
 * the screen: the camera does. From the cut (the owner, 2026-11-19: the race is never held, no drawn-ahead camera) the
 * camera is the race's own, its record untouched in every view (the one-camera rule): the race runs, its own lead-in (the
 * chase camera closing in) plays in the void and the build. A replay stands on its first step from the cut (no lead): its
 * camera can often be read only after most of the way out (PLAY to GO 1.1-1.7 s, OUT 1.4 s): read late, it is settled onto
 * in the void, and the cut waits for that (cp late). (render1-vk136, the hand-over check's first finding, the owner's "a
 * small jump" from the lobby into the race: a race of the lobby's goes on running behind the demo from its go: read only
 * where it stood, it was read in the cut's own frame and the swing ended on its stand-in: 2.7 units, 6 degrees and its
 * field 0.878 to 0.441 at the cut; it is read while it runs on too, each true view) */
static void cc_race_read_into(cp_plan *p, double t);
static void cc_race_read(double t) { cc_race_read_into(&s_cc.p, t); }
/* (render1-vk164) the race's own camera read into plan `p` (a copy at the step's own evaluation of the next true view,
 * menu_step_camera: THE ONE BETWEEN's far end is that view, so the step reads the destination as the true view will) */
static void cc_race_read_into(cp_plan *p, double t)
{
    cp_local l, next;
    int waits;
    static int said;
    if (!p->on)
        return;
    if (!cc_behind(&l, &next, NULL, &waits)) {
        if (!said++)
            fprintf(stderr, "menu: scene load: the race behind is not at rest to read (yet)\n");
        return;
    }
    if (!p->real_on && p == &s_cc.p)
        fprintf(stderr, "menu: scene load: the race's own camera read from the race behind at %.3f s (share %.3f): eye %.3f %.3f %.3f "
                "(the machine's frame), field tangent %.4f%s\n", t, cp_share(p, t), l.p[0], l.p[1], l.p[2], l.tan,
                s_cc.to == CC_REPLAY || !(next.tan > 0) ? ": the camera lands at rest" : ": its next step the lead");
    cp_read(p, t, &l, s_cc.to == CC_REPLAY ? NULL : &next);   /* (a replay stands: no lead) */
}
static void cc_race_begin(int replay)
{
    float pose[12];
    cp_local from, stand;
    cp_rate rate;
    memset(&rate, 0, sizeof rate);
    /* (render1-vk157) under the drive at rest the plan is drawn in the drive's record (as a drive's load's camera) and on the
     * drive's clock, true frames (dl_now): the menu's clock stood under the drive, so ours stood still for 22 frames over a
     * lobby race's start while the player drove, then jumped 58.7 degrees, 4.9 units (session 4's run l11 g1, frames
     * 3999-4022). Its source, as on the menu's path, the camera it leaves read live (cc_live) */
    /* (render1-vk162) on the menu's path too the plan's clock is true frames: the menu's clock is the host's time taken at the
     * menu's update (app_menu.c), whose spacing frame to frame is not the pictures' (a frame begun late, the next at once: 2.0
     * then 0.3 fields of the plan in two frames that are shown a field apart, the swing's field 0.0089 then 0.0014: 0.75
     * units, 6.0 degrees, run rb1 frame 701; rc1 frame 307), so the share stuttered while the race under it stepped evenly */
    const int drive = drive_rest();
    s_cc.to = replay ? CC_REPLAY : CC_RACE, s_cc.on = 1, s_cc.seat = (int)menu_seat();
    s_cc.menu = !drive, s_cc.clk = 1, s_cc.t0 = dl_now(), s_cc.live = 1;
    const int got = M.on && machine_pose(pose);
    if (drive ? !got || !M.game.ok || !cp_local_of(pose, M.game.view, tan(0.5 * M.game.fovy * DEG), &from)
              : !got || !M.dv_kind || !(M.dv_fovy > 1.0f) || !cp_local_of(pose, M.dv_view, tan(0.5 * M.dv_fovy * DEG), &from)) {
        fprintf(stderr, "menu: scene load: no camera of the %s to start from: the camera is left alone\n", drive ? "drive's" : "menu's");
        return;
    }
    stand = from;
    if (cc_chase_here(&stand, NULL, NULL) && replay)   /* (the demo's own chase camera until the race's is read) */
        stand.tan = tan(0.5 * SL_REPLAY_STAND_FOVY * DEG);   /* (its field widened by the demo's speed: a standstill's) */
    cp_shape sh = cc_shape(app_sceneload_camera_span ? app_sceneload_camera_span() : 1.4 - CP_FIELD_S);
    sh.shift0 = M.shift_now;
    cp_begin(&s_cc.p, &sh, &from, &rate, &stand);
    s_cc.p.never = !replay;   /* (a race whose camera is never read: the cut, said at the cut; a replay's waits for its) */
    cc_race_read(0);
}
/* the cut (app_world_change_cut): the race is the shown one from the next frame */
static void cc_race_cut(void)
{
    /* (the time goes on by true frames from the last true view the menu drew: the cut's frame is the next one's) */
    s_cc.t_cut = s_cc.f_view ? s_cc.t_view : (s_cc.clk ? dl_now() : M.now) - s_cc.t0;
    s_cc.on = 2, s_cc.f_cut = s_cc.f_view ? s_cc.f_view : app_frame_number(), s_cc.tau = s_cc.t_cut;
    if (s_cc.p.on && !s_cc.p.real_on)
        fprintf(stderr, "menu: scene load: the race's own camera was never read from the race behind: the cut jumps to it\n");
}
static void cc_end(const char *why)
{
    fprintf(stderr, "menu: scene load: ended (%s)\n", why);
    memset(&s_cc, 0, sizeof s_cc);
    if (app_sceneload_end)
        app_sceneload_end();
}
/* after a race start's cut, each true frame: the time by true frames since the cut, the end (the HUD held until its beat:
 * app_hud.c) */
static int cc_tick(void)
{
    if (s_cc.on != 2)
        return 0;
    s_cc.tau = s_cc.t_cut + (double)(app_frame_number() - s_cc.f_cut) * CP_FIELD_S;
    if (app_sceneload_over && app_sceneload_over(s_cc.tau)) {
        cc_end("the build is whole");
        return 0;
    }
    return 1;
}
/* (render1-vk145) A live course switch's cut under the menu (menu_view, as it carries the menu's follow into the new race's
 * machine: cam_rebase): the camera goes on from the shown race's as drawn, in the machine's frame and moving as it moved
 * relative to the machine (the drawn views' history), onto the menu's own camera in the new race, read each view, over
 * CC_CARRY_S. The follow's state carried alone kept the camera's place but not its motion against the new machine, which
 * runs and turns at its own rate (the old one at another: 0.3 degrees at the cut with the new machine at rest, 1.3-1.7 with it
 * under way, run b1b) */
#define CC_CARRY_S 0.5
/* the carry from `from` (moving at `rate`, NULL at rest) onto the menu's own camera, read each view: its clock from the next
 * true view of the menu's (t0 < 0 until then) */
static void cc_carry_from(const cp_local *from, const cp_rate *rate, double shift)
{
    memset(&s_cc, 0, sizeof s_cc);
    cp_shape sh = cc_shape(CC_CARRY_S);
    sh.late_u = 0, sh.shift0 = sh.shift1 = shift;
    s_cc.to = CC_CARRY, s_cc.on = 1, s_cc.menu = 1, s_cc.t0 = -1, s_cc.seat = (int)menu_seat();
    cp_begin(&s_cc.p, &sh, from, rate, from);
}
static void cc_carry_begin(void)
{
    cp_rate rate;
    cp_local from;
    if (s_cc.on || !(s_hist.n && cp_rate_at(&s_hist, M.now, &rate, &from)))
        return;
    cc_carry_from(&from, &rate, M.shift_now);
    s_cc.t0 = M.now;
}
static int cc_carry_camera(const float pose[12], float view[12], float eye[3], float *tanv, float *shift)
{
    if (s_cc.t0 < 0) {
        if (M.at_between)
            return 0;
        s_cc.t0 = M.now;   /* (the menu's first true view after a way back's cut: the carry's clock from here) */
    }
    const double t = M.now - s_cc.t0;
    if (t >= s_cc.p.sh.span - 1e-9) {
        if (M.at_between == 0)
            memset(&s_cc, 0, sizeof s_cc);   /* (landed: the menu's own camera from here) */
        return 0;
    }
    cp_local d, l;
    double sh;
    if (!cp_local_of(pose, view, s_cc.p.from.tan, &d))
        return 0;
    cp_plan q = s_cc.p;
    if (M.at_between == 0 || !s_cc.p.real_on)
        cp_read(&s_cc.p, t, &d, NULL), q = s_cc.p;   /* (a true view: the menu's camera as it is now) */
    else
        cp_read(&q, t, &d, NULL);
    q.sh.shift1 = *shift;   /* (the menu's own lens shift as it is now: the carry lands on it too) */
    if (!cp_at(&q, t, &l, &sh) || !cp_view_of(pose, &l, view, eye))
        return 0;
    if (M.at_between == 0)
        pd_note(PD_CARRY, &q, t, pose, NULL, 0), s_pd[2].our_tan = l.tan;
    *tanv = (float)l.tan, *shift = (float)sh;
    return 1;
}
/* the menu's camera path (menu_view, menu_view_at: M.now the moment asked): the menu's camera replaced before the cut */
static int cc_menu_camera(const float pose[12], float view[12], float eye[3], float *tanv, float *shift)
{
    if (s_cc.on == 1 && s_cc.to == CC_CARRY)
        return cc_carry_camera(pose, view, eye, tanv, shift);
    if (s_cc.on != 1 || !s_cc.menu || (s_cc.to != CC_RACE && s_cc.to != CC_REPLAY))
        return 0;
    /* (the plan's clock: true frames; a picture between at its share of the field past the last true view) */
    const double t = M.at_between ? s_cc.t_view + M.at_share * CP_FIELD_S : dl_now() - s_cc.t0;
    /* (render1-vk157) the source live: the menu's own camera as camera_make made it at this moment (`view`, its lens shift),
     * so the way starts ON the camera it leaves and goes on from it as it moves (cp_live). Carried on by its last step
     * instead, held in the machine's drawn frame, it took the body's frame-to-frame wobble (1-3 degrees of second difference
     * a frame, the Replays page's demo) the menu's own camera does not have: 0.4-1.0 degrees in a way's first frames
     * (session 4's part a, frames 552 and 2070) */
    cp_local src;
    const int live = s_cc.live && cp_local_of(pose, view, TAN_HALF_HFOV / (M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f), &src);
    cp_plan q;
    if (M.at_between == 0) {
        if (live)
            cp_live(&s_cc.p, t, &src), s_cc.p.sh.shift0 = *shift;
        cc_race_read(t);   /* (a true view: the race's camera read again, as it is at this frame) */
        s_cc.t_view = t, s_cc.f_view = app_frame_number();
        q = s_cc.p;
    } else {
        q = s_cc.p;
        if (live)
            cp_live(&q, t, &src), q.sh.shift0 = *shift;
        cc_race_read_into(&q, t);   /* (render1-vk164: the destination as the true view will read it) */
    }
    cp_local l;
    double sh;
    float own[12];   /* (the menu's own camera this moment: the live source's, for the check) */
    memcpy(own, view, sizeof own);
    if (!cp_at(&q, t, &l, &sh) || !cp_view_of(pose, &l, view, eye))
        return 0;
    if (M.at_between == 0)
        pd_note(PD_MENU, &q, t, pose, live ? own : NULL, live ? src.tan : 0), s_pd[2].our_tan = l.tan;
    *tanv = (float)l.tan, *shift = (float)sh;
    return 1;
}

/* ---- the way back (BACK), the retry (SAME), the retry past the reach (AGAIN): the menu off, ours in the race's record ---- */
__attribute__((weak)) int app_direct_way_back_replay(void);   /* (a replay's way back: the Replays page) */
__attribute__((weak)) int app_lobby_in_lobby(void);           /* (net_lobby.cpp: a lobby's race's way back: the lobby's page) */
static struct {
    int shown_pending;    /* the cut came: the menu's next show starts its camera fresh and holds its page */
    int held;             /* the page after the race held out: not drawn, no input */
    double appear_t0;     /* the menu's clock when it came in (its appear: motion); < 0 none */
    int page;             /* the page framed and come back to: PAGE_AFTER (QUIT), PAGE_REPLAYS (leaving a replay) */
} s_wb = {.appear_t0 = -1, .page = PAGE_AFTER};
static void cc_src_reset(void);   /* (render1-vk162: the way back's live source, below) */
/* the menu's framing of the page the way back comes to, on the demo's next race's followed machine, read from that race
 * waiting behind: as the menu's first view will make it there (a fresh state) */
static int wb_menu_framing(cp_local *to, float *shift)
{
    const uint8_t *b = app_races_ready_bias ? app_races_ready_bias() : NULL;
    if (!b)
        return 0;
    uint8_t *const was = ppc_mem_bias;
    ppc_mem_bias = (uint8_t *)b;   /* (its memory read, nothing written; the game thread's own base put back at once) */
    float pose[12], eye[3], target[3], up[3], loc[3], look[3], view[12], sh = 0;
    menu_road_words w;
    const int page = M.page, tr = M.tr_on;
    M.page = s_wb.page, M.tr_on = 0;   /* (the page menu_show comes back on: camera_now's) */
    cam_state cs;
    memset(&cs, 0, sizeof cs);
    int ok = machine_pose(pose);
    const int have = ok && road_words(&w);
    ok = ok && camera_make(&cs, pose, have ? &w : NULL, M.now, 0, eye, target, up, loc, look, view, &sh) >= 0;
    M.page = page, M.tr_on = tr;
    ppc_mem_bias = was;
    const double tanv = TAN_HALF_HFOV / (M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f);
    if (!ok || !cp_local_of(pose, view, tanv, to))
        return 0;
    *shift = sh;
    return 1;
}
/* QUIT on the pause menu, a race's end, B in a replay: the race's world pulled back in onto the player's machine while the
 * camera goes from the race's own camera to the menu's framing of the page after (a replay's: the Replays page). A TV
 * camera kind (9, 10) is the TV record's, a replay's and a live watch's alike (render1-vk142: a watch left in a TV kind was
 * "not a chase camera" here, the camera left the game's, while the scene load anchored on the racer watched); the racer is
 * the view's, the one answer (sim_seat_view) */
static void cc_back_begin(void)
{
    s_wb.appear_t0 = -1, s_wb.shown_pending = 0, s_wb.held = 0;
    const int replay = app_direct_way_back_replay && app_direct_way_back_replay();
    /* (the page the menu comes back on, by app_menu.c app_menu_race_shown's own facts: a race of the lobby's, raced or watched,
     * the lobby's page; render1-vk149: framed on the page after the race, SPECTATE's way back cut to the lobby's page's
     * camera, 7.5 units and 54 degrees, run ms) */
    s_wb.page = replay ? PAGE_REPLAYS : app_lobby_in_lobby && app_lobby_in_lobby() ? PAGE_LOBBY : PAGE_AFTER;
    const uint32_t g = sim_g32(REC_POINTERS);
    const int tv = g && !(sim_g32(g) & 0x80000000u) && ((int8_t)sim_g8(g + 0x48) == 9 || (int8_t)sim_g8(g + 0x48) == 10);
    const uint32_t rec = sim_g32(REC_POINTERS + (tv ? 8u : 4u));
    float pose[12], shift = 0;
    game_cam gc;
    cp_local from, to;
    if (M.on || !g || (sim_g32(g) & 0x80000000u) || rec < 0x80000000u || rec >= 0x81800000u) {
        fprintf(stderr, "menu: the way back: no race camera to start from: the camera is left the game's\n");
        return;
    }
    const int mode = (int8_t)sim_g8(g + 0x48), seat = sim_seat_view();
    if (mode == 11 || seat < 0 || seat >= 30 || !cc_pose(seat, pose)) {
        fprintf(stderr, "menu: the way back: the race's camera is not a chase camera (mode %d, seat %d): the camera is left the "
                "game's\n", mode, seat);
        return;
    }
    game_camera_read(rec, tv ? 0x12C : 0xDC, tv ? 0x58 : 8, &gc);
    if (!gc.ok || !cp_local_of(pose, gc.view, tan(0.5 * gc.fovy * DEG), &from) || !wb_menu_framing(&to, &shift)) {
        fprintf(stderr, "menu: the way back: no %s: the camera is left the game's\n", gc.ok ? "framing of the menu's to go to" :
                "race camera");
        return;
    }
    cp_shape sh = cc_shape((app_sceneload_cut_due ? app_sceneload_cut_due() : 1.4) - CP_FIELD_S);
    sh.shift1 = shift;
    cp_begin(&s_cc.p, &sh, &from, NULL, &to);
    cp_read(&s_cc.p, 0, &to, NULL);   /* (the demo's next race stands behind at its gate: its framing as it will be) */
    s_cc.on = 1, s_cc.seat = seat, s_cc.tan_step = from.tan, s_cc.fresh = 1;
    s_cc.live = 1, cc_src_reset();   /* (render1-vk162: its source live from its first step: cc_src_step) */
    fprintf(stderr, "menu: the way back: the camera from the %s's (eye %.3f %.3f %.3f in the machine's frame, field tangent %.4f) "
            "to the menu's %s (eye %.3f %.3f %.3f, field tangent %.4f, lens shift %.3f), seat %d\n",
            tv ? (replay ? "replay's TV camera kind" : "watch's TV camera kind") : replay ? "replay" : "race", from.p[0], from.p[1], from.p[2], from.tan,
            s_wb.page == PAGE_REPLAYS ? "Replays page" : s_wb.page == PAGE_LOBBY ? "lobby's page" : "page after the race", to.p[0], to.p[1], to.p[2], to.tan, shift, seat);
}
/* RETRY within the rewind's reach: the race stands as the pause left it while its world is pulled back in, and the camera
 * goes from the race's camera to the camera of the race's first moment, the one the jump at OUT's end shows: the game's own
 * record then, taken as that moment was first drawn (menu_retry_first: app_pause.c, the frame after the race phase's first
 * step), arriving moving with the game's own next step (taken a frame later: the lead; run rt-07). First person at both
 * ends: none (a camera of ours in the record is an outside camera's, kind 2: the game drew the body round the eye, its canopy
 * over the picture, run rt-05; the game's own is left, the eye's place in the cockpit jumping at the cut by the distance said) */
static struct {
    int have_first, have_next, seat;
    cp_local first, next;
} s_rtf;
void menu_retry_first(int which)
{
    int seat = -1;
    if (which == 1) {
        s_rtf.have_next = s_rtf.have_first && cc_chase_local(&s_rtf.next, &seat) && seat == s_rtf.seat;
        return;
    }
    s_rtf.have_next = 0;
    s_rtf.have_first = cc_chase_local(&s_rtf.first, &s_rtf.seat);
    if (s_rtf.have_first)
        fprintf(stderr, "menu: the retry: the race's first moment's camera taken: eye %.3f %.3f %.3f in the machine's frame, field "
                "tangent %.4f, seat %d\n", s_rtf.first.p[0], s_rtf.first.p[1], s_rtf.first.p[2], s_rtf.first.tan, s_rtf.seat);
    else
        fprintf(stderr, "menu: the retry: no chase camera at the race's first moment: a retry's camera will be left the game's\n");
}
static void cc_same_begin(void)
{
    int seat = -1;
    cp_local from;
    if (M.on || !s_rtf.have_first || !cc_chase_local(&from, &seat) || seat != s_rtf.seat) {
        fprintf(stderr, "menu: the retry: %s: the camera is left the game's\n", M.on ? "the menu is on" : !s_rtf.have_first ?
                "no camera of the race's first moment" : seat < 0 ? "the race's camera is not a chase camera" : "another seat followed");
        return;
    }
    if (cp_radius(&from) < CP_IN_R && cp_radius(&s_rtf.first) < CP_IN_R) {
        fprintf(stderr, "menu: the retry: first person at both ends: the camera is left the game's\n");
        return;
    }
    const cp_shape sh = cc_shape(app_sceneload_cut_due ? app_sceneload_cut_due() : 0.4);   /* (the cut's frame is the jump's: `first`) */
    cp_begin(&s_cc.p, &sh, &from, NULL, NULL);
    cp_read(&s_cc.p, 0, &s_rtf.first, s_rtf.have_next ? &s_rtf.next : NULL);
    s_cc.on = 1, s_cc.seat = seat, s_cc.tan_step = from.tan, s_cc.fresh = 1;
    fprintf(stderr, "menu: the retry: the camera from the race's (eye %.3f %.3f %.3f in the machine's frame, field tangent %.4f) "
            "to the race's first moment's (eye %.3f %.3f %.3f, field tangent %.4f)%s, seat %d\n", from.p[0], from.p[1], from.p[2],
            from.tan, s_rtf.first.p[0], s_rtf.first.p[1], s_rtf.first.p[2], s_rtf.first.tan,
            s_rtf.have_next ? ", arriving with its next step" : "", seat);
}
/* RETRY once the rewind no longer reaches the race's start, as one load: from the hand-over (the old race's core ended, the
 * same race entered behind it, loading) the old race runs on under the way out, and the camera goes from the race's camera
 * to the new race's own at the step it waits at behind (read while it waits; its next step the lead). First person (the eye
 * inside the machine at the pause and at the new race's wait): a straight slide, the record's kind left the game's (an
 * outside camera's kind 2 made the game draw the body round the eye: run rt-05) */
static void cc_again_read(double t)
{
    cp_local l, next;
    int waits;
    if (s_cc.p.real_on && s_cc.p.late)
        return;   /* (settling onto it: the read it settles onto kept) */
    if (!cc_behind(&l, &next, NULL, &waits)) {
        if (waits && !s_cc.p.real_on && !s_cc.p.never) {
            s_cc.p.never = 1;
            fprintf(stderr, "menu: the retry past the reach: the race behind has no chase camera to read at its wait: the cut will "
                    "jump\n");
        }
        return;
    }
    if (!s_cc.p.real_on)
        fprintf(stderr, "menu: the retry past the reach: the new race's own camera read from it behind at %.3f s (share %.3f): eye "
                "%.3f %.3f %.3f in the machine's frame, field tangent %.4f\n", t, cp_share(&s_cc.p, t), l.p[0], l.p[1], l.p[2], l.tan);
    s_cc.keep_kind = cp_radius(&s_cc.p.from) < CP_IN_R && cp_radius(&l) < CP_IN_R;
    cp_read(&s_cc.p, t, &l, &next);
}
static void cc_again_begin(void)
{
    int seat = -1;
    cp_local from;
    if (M.on || !cc_chase_local(&from, &seat)) {
        fprintf(stderr, "menu: the retry past the reach: %s: the camera is left the game's\n", M.on ? "the menu is on" :
                "the race's camera is not a chase camera");
        return;
    }
    /* (the swing's end: OUT's last frame on the sequence's own clock, true frames since the hand-over) */
    const double due = app_sceneload_cut_due ? app_sceneload_cut_due() : 1.4;
    const cp_shape sh = cc_shape((ceil((due - 1e-6) / CP_FIELD_S) - 1) * CP_FIELD_S);
    cp_begin(&s_cc.p, &sh, &from, NULL, NULL);
    s_cc.on = 1, s_cc.seat = seat, s_cc.tan_step = from.tan, s_cc.fresh = 1;
    s_cc.keep_kind = cp_radius(&from) < CP_IN_R;
    fprintf(stderr, "menu: the retry past the reach: the camera from the race's (eye %.3f %.3f %.3f in the machine's frame, field "
            "tangent %.4f), seat %d, to the new race's at its wait as it is read\n", from.p[0], from.p[1], from.p[2], from.tan, seat);
}
/* the record's kind left the game's (an inside camera of ours: first person) */
static int cc_keeps_kind(void) { return s_cc.on == 1 && s_cc.keep_kind && !M.on && !gfx_background; }
/* the camera of the menu-off changes at the sequence's time t, held to the machine drawn with `pose`; the lens shift */
/* the menu-off changes' span, from the sequence's cut as it is due now (app_sceneload_cut_due: it moves as the sequence learns
 * its times, so it is taken again each step, as the planners before the one planner took it at each camera; taken once at
 * the start, the retry's swing was still at a share of 0.1 when the cut came: 1.95 units, 15.9 degrees, run b1a) */
static void cc_span_now(void)
{
    if (!app_sceneload_cut_due || s_cc.on != 1 || s_cc.menu || s_cc.to < CC_BACK || s_cc.to > CC_AGAIN)
        return;
    const double due = app_sceneload_cut_due();
    const double T = s_cc.to == CC_BACK ? due - CP_FIELD_S : s_cc.to == CC_SAME ? due
                                        : (ceil((due - 1e-6) / CP_FIELD_S) - 1) * CP_FIELD_S;
    if (T > 1e-3)
        s_cc.p.sh.span = T;
}
static int cc_record_at(const cp_plan *q, double t, const float pose[12], float view[12], float eye[3], double *tanv, float *shift)
{
    cp_local l;
    double sh;
    cc_span_now();
    if (!cp_at(q, t, &l, &sh) || !cp_view_of(pose, &l, view, eye))
        return 0;
    *tanv = l.tan, *shift = (float)sh;
    return 1;
}
/* ---- (render1-vk162) the way back's source, live: the race's own camera as each step makes it ----
 * The race goes on being drawn under the way back, and its camera with it; the way's source was the camera read as the way
 * back was asked, held in the machine's drawn frame. After an online race with the player out that is the watch's TV
 * camera, a trackside shot 640 units out (run ks1): read 20 frames before the way out began (the demo's next race readied
 * first), our first frame was 11.1 units off the camera shown (0.39-85 units in four runs), and a camera so far out held in
 * the machine's frame took the body's wobble times its distance: 200 units up and down over the way's first frames. So the
 * source is read live, as a race start's is (cp_live): this step's own camera (the chase record's or the TV record's, as the
 * mode draws), in the world, each step; the pictures between carry it on by its last step. A cut of its own (the TV camera's
 * next shot: its kind changes, or it leaves its own way) is not taken: from then the source is its last shot carried along
 * with the machine, as the title's flights hold a TV shot that cuts in mid-flight (menu_view: M.hold) */
static const float CC_WORLD[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
static struct {
    int n, kind, held;
    double t[2];
    cp_local w[2];          /* (the last two steps' cameras in the world; [1] the newest) */
    float at[2][3];         /* (the machine's place at each) */
    float at_hold[3];       /* (the machine's place at the hold) */
} s_src;
static void cc_src_reset(void) { memset(&s_src, 0, sizeof s_src); }
static int cc_own_world(cp_local *w, int *kind)
{
    const uint32_t g = sim_g32(REC_POINTERS);
    if (!g || (sim_g32(g) & 0x80000000u))
        return 0;
    const int mode = (int8_t)sim_g8(g + 0x48), tv = mode == 9 || mode == 10;
    const uint32_t rec = sim_g32(REC_POINTERS + (tv ? 8u : 4u));
    if (mode == 11 || rec < 0x80000000u || rec >= 0x81800000u)
        return 0;
    game_cam gc;
    game_camera_read(rec, tv ? 0x12C : 0xDC, tv ? 0x58 : 8, &gc);
    *kind = mode * 16 + (tv ? (int)(int16_t)sim_g16(rec + 2) & 15 : 0);
    return gc.ok && cp_local_of(CC_WORLD, gc.view, tan(0.5 * gc.fovy * DEG), w);
}
/* the source as due at time t from its reads, the machine at `at`: its last step carried on (two reads a step apart), else
 * its last read carried along with the machine (one read, or two in one frame: a step's own x past 1 thousands of times
 * over, run la4: the way back off the watch, the source 1500 steps on, its field 0.32, then 0.01) */
static void cc_src_due(double t, const float at[3], cp_local *o)
{
    const double dt = s_src.t[1] - s_src.t[0];
    if (s_src.n >= 2 && dt > 0.5 * CP_FIELD_S && dt < 4 * CP_FIELD_S) {
        cp_carry(&s_src.w[0], &s_src.w[1], (t - s_src.t[0]) / dt, o);
        return;
    }
    *o = s_src.w[1];
    for (int i = 0; i < 3; i++)
        o->p[i] += at[i] - s_src.at[1][i];
}
/* the source at time t (a step's, or a picture between's past the last step), the machine at `at`: 0 none read */
static int cc_src_at(double t, const float at[3], cp_local *o)
{
    if (!s_src.n)
        return 0;
    if (s_src.held) {
        *o = s_src.w[1];
        for (int i = 0; i < 3; i++)
            o->p[i] += at[i] - s_src.at_hold[i];
        return 1;
    }
    cc_src_due(t, at, o);
    return 1;
}
/* a new read of the race's own camera is a cut of its own against the source as due: its kind changed, or it left the
 * source's own way (the eye off by more than 2 units and a twentieth of its distance, the field by a tenth, the view turned
 * past 30 degrees: the core's test of a camera's step, runahead.cpp JudgeCamera) */
static int cc_src_cut(double t, const float at[3], const cp_local *w, int kind)
{
    if (!s_src.n)
        return 0;
    if (kind != s_src.kind)
        return 1;
    cp_local pred;
    cc_src_due(t, at, &pred);
    double e = 0, r = 0, c = 0;
    for (int i = 0; i < 3; i++)
        e += (w->p[i] - pred.p[i]) * (w->p[i] - pred.p[i]), r += (w->p[i] - at[i]) * (w->p[i] - at[i]);
    for (int i = 0; i < 4; i++)
        c += w->q[i] * pred.q[i];
    const double turn = 2 * acos(fmin(1.0, fabs(c))) / DEG;
    return sqrt(e) > 2.0 + 0.05 * sqrt(r) || fabs(w->tan - pred.tan) > 0.1 * pred.tan || turn > 30;
}
static void cc_src_step(double t, const float at[3])
{
    cp_local w;
    int kind = 0;
    if (s_src.held || !cc_own_world(&w, &kind))
        return;
    if (s_src.n && fabs(t - s_src.t[1]) < 1e-9) {   /* (a frame with no camera task of its own: the same step's camera) */
        if (!cc_src_cut(t, at, &w, kind))
            s_src.w[1] = w, memcpy(s_src.at[1], at, sizeof s_src.at[1]);
        return;
    }
    if (cc_src_cut(t, at, &w, kind)) {
        /* (held from its last read, carried along with the machine from where it was then: the camera our last view drew) */
        s_src.held = 1;
        memcpy(s_src.at_hold, s_src.at[1], sizeof s_src.at_hold);
        fprintf(stderr, "menu: %s: the race's own camera cut (kind %d to %d) at %.3f s: the way leaves from its last shot, held "
                "in the machine's frame\n", CC_NAMES[s_cc.to], s_src.kind, kind, t);
        return;
    }
    s_src.w[0] = s_src.w[1], s_src.t[0] = s_src.t[1], memcpy(s_src.at[0], s_src.at[1], sizeof s_src.at[0]);
    s_src.w[1] = w, s_src.t[1] = t, s_src.kind = kind, memcpy(s_src.at[1], at, sizeof s_src.at[1]);
    s_src.n = s_src.n < 2 ? s_src.n + 1 : 2;
}
/* the plan's source as it is at t, the machine drawn with `pose`: in its frame (src_view: its view in the world) */
static int cc_src_live(cp_plan *q, double t, const float pose[12], float src_view[12], double *src_tan)
{
    const float at[3] = {pose[3], pose[7], pose[11]};
    cp_local w, l;
    float eye[3];
    /* (a source that cut: no longer read; the plan's source stays its last live one, held in the machine's frame as a plan's
     * source is: carried in the world with the machine, its pictures between drifted off their true pictures' way, 0.07 to
     * 4.4 units over the way back's first frames off the watch, run mi1) */
    if (s_src.held)
        return 0;
    if (!cc_src_at(t, at, &w) || !cp_view_of(CC_WORLD, &w, src_view, eye) || !cp_local_of(pose, src_view, w.tan, &l))
        return 0;
    cp_live(q, t, &l);
    *src_tan = w.tan;
    return 1;
}
/* the step's camera (menu_step_camera, the menu off): 1 with the change's */
static int cc_step_camera(float view[12], float eye[3], float *fovy)
{
    double t, tn;
    float pose[12], sh;
    if (s_cc.on != 1 || s_cc.menu || M.on || gfx_background || s_cc.to < CC_BACK || !app_world_change_clock ||
        !app_world_change_clock(s_cc.to, &t) || !cc_pose(s_cc.seat, pose))
        return 0;
    float src[12];
    double src_tan = 0;
    int live = 0;
    if (s_cc.live) {   /* (render1-vk162: the way back's source, live: this step's own camera) */
        const float at[3] = {pose[3], pose[7], pose[11]};
        cc_src_step(t, at);
        live = cc_src_live(&s_cc.p, t, pose, src, &src_tan);
        s_cc.fresh = 0;
    }
    if (s_cc.fresh && t < 0.5 * CP_FIELD_S && s_cc.to != CC_AGAIN) {
        /* (the plan's first step: its source the race's camera as this frame's own camera task made it, so ours starts exactly
         * on the camera the frame would have shown. Not the retry past the reach's (render1-vk153): it starts on the paused
         * race's camera, the one shown, and this frame's camera task is the race's resumed step, its chase camera 0.24 units
         * off the paused framing in the machine's frame: the jump at AGAIN's first frame, run g10) */
        cp_local l;
        int seat = -1;
        if (cc_chase_local(&l, &seat) && seat == s_cc.seat)
            s_cc.p.from = l;
        s_cc.fresh = 0;
    }
    if (s_cc.to == CC_AGAIN)
        cc_again_read(t);
    if (!cc_record_at(&s_cc.p, t, pose, view, eye, &tn, &sh))
        return 0;
    pd_note(PD_STEP, &s_cc.p, t, pose, live ? src : NULL, live ? src_tan : 0), s_pd[2].our_tan = tn;
    s_cc.t_step = t, s_cc.tan_step = tn, s_cc.shift_step = sh;
    *fovy = (float)(2.0 * atan(tn) / DEG);
    return isfinite(*fovy);
}
/* the true view's lens shift (menu_view, after the view is built: the projection's P02, as the menu's) */
static void cc_view_shift(void)
{
    if (s_cc.on != 1 || s_cc.menu || !s_gcam.on || gfx_background || M.on)
        return;
    float *v = (float *)sim_host(GAME_PROJ);
    if (sim_ldf(&v[0]) == 0.0f && s_cc.shift_step != 0) {
        sim_stf(&v[2], 2.0f * s_cc.shift_step);
        GXSetProjectionv(v);
    }
}
/* app_pause.c (the retry's stood steps), app_replays.c (a replay's way back: its frames do not always run the camera task,
 * run rq-04), each frame of a menu-off change at its start: our camera put in for the frame's draws, as the camera task's
 * apply does (the game's own taken back first) */
void menu_change_apply(void)
{
    if (s_cc.on != 1 || s_cc.menu || gfx_background || M.on)
        return;
    menu_game_camera_restore();
    menu_game_camera_apply();
}

/* ---- the change's ends (app_sceneload.c "THE ONE WORLD CHANGE": world_begin, the cut, the drop, the cut's may) ---- */
static void dl_end_camera(void);
static int cc_landed_now(void);
static int s_cc_kind = -1;   /* (render1-vk145) the world change under way's kind (app_world), the menu's own switch too */
void menu_change_begin(int to)
{
    s_cc_kind = to;
    if (to == CC_MENU)
        return;   /* (the menu's own course switch: the menu's camera goes on; a drive's load: menu_drive_load_begin) */
    dl_end_camera();
    memset(&s_cc, 0, sizeof s_cc);
    s_cc.to = to;
    if (to == CC_RACE || to == CC_REPLAY)
        cc_race_begin(to == CC_REPLAY);
    else if (to == CC_BACK)
        cc_back_begin();
    else if (to == CC_SAME)
        cc_same_begin();
    else if (to == CC_AGAIN)
        cc_again_begin();
}
void menu_change_cut(void)
{
    /* (render1-vk145) the menu's own course switch under a scene load, the menu on: its camera carried into the new race's
     * machine at its first view, as a live switch's (cam_rebase), and its motion against the machine (cc_carry_begin); it
     * started afresh on the new machine before: 0.3 degrees at the cut with that machine at rest, 1.4 units and 9 degrees at
     * the frame after with it under way (run b2b) */
    if (s_cc_kind == CC_MENU && M.on && !drive_rest() && s_shown_cam.ok && !s_lv.rebase) {
        s_lv.rebase = 1;
        memcpy(s_lv.from, s_shown_cam.pose, sizeof s_lv.from);
        fprintf(stderr, "menu: the course switch's cut under the scene load: the menu's camera goes on into the new race\n");
    }
    s_cc_kind = -1;
    if (s_cc.to == CC_BACK)
        s_wb.shown_pending = 1;   /* (the menu's show next: its camera fresh, its page held: wb_shown) */
    if (s_cc.on != 1 || s_cc.to == CC_MENU || s_cc.to == CC_CARRY)
        return;
    if (s_cc.to == CC_RACE || s_cc.to == CC_REPLAY) {
        cc_race_cut();
        return;
    }
    if (s_cc.p.on && !cc_landed_now())
        fprintf(stderr, "menu: %s: the cut before the camera landed on the destination's\n", CC_NAMES[s_cc.to]);
    cp_local last;
    double sh;
    if (s_cc.to == CC_BACK && s_cc.p.on && cp_at(&s_cc.p, s_cc.t_step, &last, &sh)) {
        /* (render1-vk149) the way back's destination is the menu's framing on the demo's next race as it WAITED behind; shown,
         * that race runs on from the next step and the menu's own camera on it is another, moving (0.09 units and 0.73
         * degrees at QUIT's cut, 0.21 and 2.1 at a replay's B, run ma): ours goes on from its last frame, at rest in the
         * machine's frame, onto the menu's own camera as it is at each view (the carry), and lands on it there */
        cc_carry_from(&last, NULL, sh);
        fprintf(stderr, "menu: the way back: the cut: the camera carried on onto the menu's own over %.2f s\n", CC_CARRY_S);
        return;
    }
    memset(&s_cc, 0, sizeof s_cc);   /* (the destination's own camera from its first frame) */
}
void menu_change_drop(void)
{
    if (s_cc.to != CC_MENU && s_cc.to != CC_CARRY)
        memset(&s_cc, 0, sizeof s_cc);
}
/* the cut may come: the camera has landed on the destination's (read, and a late read's settle run); 1 with none of ours */
int menu_change_landed(double t)
{
    if (s_cc.on != 1 || s_cc.to == CC_MENU || s_cc.to == CC_CARRY)
        return 1;
    cc_span_now();
    return cp_landed(&s_cc.p, t);
}
static int cc_landed_now(void)
{
    double t;
    return !app_world_change_clock || !app_world_change_clock(s_cc.to, &t) || cp_landed(&s_cc.p, t);
}
/* a race start's clock (app_sceneload.c's sequence: the menu's clock before the cut, true frames after) */
int menu_change_clock(double *t)
{
    if (s_cc.to != CC_RACE && s_cc.to != CC_REPLAY)
        return 0;
    if (!s_cc.on)
        return 0;
    if (s_cc.on == 2 && !cc_tick())
        return 0;   /* (the build is whole: ended) */
    *t = s_cc.on == 1 ? (s_cc.clk ? dl_now() : M.now) - s_cc.t0 : s_cc.tau;
    return 1;
}
/* after a race start's cut, the menu off, each step (menu_step_camera): the race's HUD held until the build is whole, the
 * end; the race's camera is never touched */
static void cc_race_tick(void)
{
    if (s_cc.on == 2 && !gfx_background)
        cc_tick();
}

/* ---- Driving through a load (the owner, 2026-11-19: "if the player is driving when a load starts, the AI drives. The
 * camera orbits the player's machine through the whole unbuild and build"; 2026-11-20: "I don't need the countdown with our
 * HUD overlay for the menu demo", "the pan around is cool, but maybe takes too long if you're in the middle of racing",
 * "make the camera not pan to the left at all just stay with the vehicle smoothly", then "The camera freezes in the load
 * sequence when it should be moving to the position that the car starts to and be done as the level begins to load";
 * app_sceneload.c "Driving through a load" has the sequence's side, its own timing (N's drive_* numbers), the HUD's word) ----
 * A course switch that begins under the drive at rest (the D-pad's course; app_world_change asks menu_drive_load_begin as its
 * sequence begins) is a drive's load:
 *   - the seat: from the way out's first frame the AI drives it (menu_drive_ai: app_step.c writes "the AI drives" into the
 *     demo seat's record), through the cut (the new race's seat too) until the build is whole: the pad's from the next step,
 *     no countdown;
 *   - the camera, two plans of the one planner: (1) from the chase camera as this step made it (moving as it moved: the
 *     drawn views' history) to the new race's own chase camera's settled framing at its start (the goal its own ease goes to
 *     at the machine's speed: straight behind the machine at the game's distance and height; read from the race behind's
 *     own record while it waits), there at the build's start (IN: the void's end, just after the cut), the short way round,
 *     the shape's swing and turns (drive_swing, drive_turn: 0, the owner's "not pan"); until it is read the end is a
 *     stand-in (the camera put straight behind, a standstill's field); (2) from the build's start into the new race's own
 *     chase camera, read each view from the game's record, over `drive_settle` (done by the whole at the latest): the game's
 *     own camera starts too far back (its reset) and closes in over ~0.8 s, which that hides; at its end the camera is the
 *     game's own, untouched (HOST.md D's one-camera rule). Ours goes into the game's record for the step (dl_step: the game
 *     culls with it) and the drawing (dl_view); the pictures between are THE ONE BETWEEN's (app_menu.c);
 *   - the HUD fades in from the whole (app_sceneload.c), the seat already the player's.
 * Another pick during the load waits until it is whole (dl_busy: the D-pad's dc_busy), then asks its switch: the AI drives
 * on, the HUD stays out. START during the load is kept until the build is whole and the camera is the chase camera, then the
 * flight back as ever, the seat the CPU's. */
__attribute__((weak)) int app_sceneload_drive_numbers(double *swing, double *turn, double *settle);
__attribute__((weak)) int app_sceneload_drive_times(double *t, double *whole);
__attribute__((weak)) double app_sceneload_drive_build(void);
__attribute__((weak)) unsigned app_races_cuts(void);   /* app_races.c: the cuts so far (the move lands after the next) */
static struct {
    int on;
    volatile int asked;     /* a drive's load began (app_sceneload.c, in the step): taken by dl_take */
    int leg;                /* 1 to the new race's chase camera at its start, 2 into the game's own, 3 the game's */
    double swing, turns, settle;
    double tc;              /* dl_now() of the build's start: leg 1's end */
    double q0;              /* dl_now() less the sequence's own clock (both true frames) */
    unsigned cuts0;         /* app_races_cuts() at its start: the cut is past once it changes */
    double whole;           /* dl_now() of the build's whole (the sequence's; -1 not known) */
    int cut, at_whole, read_said;
    int drawn;              /* this view's camera is ours */
    int last_ok;            /* the camera last drawn under the drive, in the machine's frame (the next load's start) */
    cp_local last;
} s_dl;
static int dl_on(void) { return s_dl.on || s_dl.asked; }
/* app_sceneload.c, as a course switch's sequence begins: a drive's load when the drive is at rest */
int menu_drive_load_begin(void)
{
    if (!menu_drive_seated())
        return 0;
    s_dl.asked = 1;
    return 1;
}
/* app_step.c (app_menu.c app_menu_drive_ai): the demo seat is the AI's while a drive's load runs, to its hand-back */
static int drive_wheel_ai(void);   /* (section "Driving in the lobby": the drive's facts) */
int menu_drive_ai(void) { return menu_driving() && drive_wheel_ai(); }
static int dl_pick(void) { return s_dc.want || drive_later() || (app_races_letting_go && app_races_letting_go()); }
/* app_sceneload.c: the HUD kept out past the whole (another pick under way, or START kept) */
int menu_drive_load_hold(void) { return s_dl.on && (dl_pick() || s_dc.start_kept); }
static int dl_whole_reached(void) { return s_dl.whole > 0 && dl_now() >= s_dl.whole - 1e-6; }
/* the D-pad waits (dc_busy) until the whole */
static int dl_busy(void) { return s_dl.on && !s_dl.at_whole; }
static void dl_whole_read(void)
{
    double t, w;
    const int r = app_sceneload_drive_times ? app_sceneload_drive_times(&t, &w) : 0;
    if (r && w < 1e8)
        s_dl.whole = dl_now() + (w - t);
    s_dl.cut = r == 2;
}
/* leg 1's end: the build's start (IN: the void's end, after the cut), on the sequence's clock */
static void dl_leg1_end(void)
{
    const double b = app_sceneload_drive_build ? app_sceneload_drive_build() : -1;
    s_dl.tc = s_dl.q0 + (b > 0 ? b : 0.7);
    if (s_cc.to == CC_MENU && s_dl.leg == 1 && s_cc.p.on && s_dl.tc - s_cc.t0 > 1e-3)
        s_cc.p.sh.span = s_dl.tc - s_cc.t0;
}
static void dl_end_camera(void)
{
    if (s_cc.to == CC_MENU)
        memset(&s_cc, 0, sizeof s_cc);
}
/* leg 1's end, read from the race behind while it waits (each step until read): its settled framing (the goal; the camera at
 * its wait when no goal is read). Not its camera at its wait: the game's reset leaves that too far back (r 9.48, the demo's
 * new race rolling at ~1030 km/h: its camera then closes in to r 6.66 over ~0.8 s from the cut, run dlm-04) */
static void dl_leg1_read(void)
{
    if (!s_dl.on || s_dl.leg != 1 || s_cc.to != CC_MENU || !s_cc.p.on || s_cc.p.real_on)
        return;
    cp_local l, goal;
    int waits;
    const double x = dl_now() - s_cc.t0;
    if (!app_races_ready_bias || !app_races_ready_bias() || !cc_behind(&l, NULL, &goal, &waits)) {
        if (app_races_ready_bias && app_races_ready_bias() && !s_dl.read_said++)
            fprintf(stderr, "menu: driving through a load: the race behind has no chase camera at its wait to read (yet, %.3f s)\n", x);
        return;
    }
    cp_read(&s_cc.p, x, goal.tan > 0 ? &goal : &l, NULL);
    double r, y, phi, fov;
    cp_orbit_words(&s_cc.p.real, &r, &y, &phi, &fov);
    fprintf(stderr, "menu: driving through a load: the new race's chase camera read at %.3f s (share %.3f): %s r %.3f, up %.3f, "
            "azimuth %.1f deg, field %.2f deg\n", x, cp_share(&s_cc.p, x), goal.tan > 0 ? "settled" : "at its wait (no goal read)",
            r, y, phi, fov);
}
/* the build's start, the new race shown (the races' own cut: app_races_cuts): leg 2, from leg 1's end into the new race's own
 * chase camera over `settle` (done by the whole at the latest) */
static void dl_land(void)
{
    if (!s_dl.on || s_dl.leg != 1)
        return;
    double t, w;
    const int cut = app_races_cuts ? app_races_cuts() != s_dl.cuts0 : app_sceneload_drive_times && app_sceneload_drive_times(&t, &w) == 2;
    if (!cut)
        dl_leg1_end();   /* (the build's start as the sequence has it now) */
    const double now = dl_now();
    if (!cut || now < s_dl.tc - 1e-6)
        return;
    double e = s_dl.settle > 1e-3 ? s_dl.settle : 1e-3;
    if (s_dl.whole > 0 && s_dl.whole - now < e)
        e = s_dl.whole - now > 1e-3 ? s_dl.whole - now : 1e-3;
    s_dl.leg = 2;
    cp_local from;
    if (s_cc.to != CC_MENU || !cp_at(&s_cc.p, now - s_cc.t0, &from, NULL)) {
        dl_end_camera();
        return;
    }
    cp_shape sh = cc_shape(e);
    sh.late_u = 0;   /* (the game's own camera is there from the leg's start: read each frame) */
    cp_begin(&s_cc.p, &sh, &from, NULL, NULL);
    s_cc.t0 = now;
    fprintf(stderr, "menu: driving through a load: the build's start, frame %llu: the camera eases into the new race's own chase "
            "camera over %.2f s\n", (unsigned long long)app_frame_number(), e);
}
/* a drive's load began (app_sceneload.c): leg 1 from the camera as drawn */
static void dl_take(void)
{
    if (!s_dl.asked)
        return;
    s_dl.asked = 0;
    if (!app_sceneload_drive_numbers || !app_sceneload_drive_numbers(&s_dl.swing, &s_dl.turns, &s_dl.settle))
        s_dl.swing = 0, s_dl.turns = 0, s_dl.settle = 1.3;
    dl_whole_read();
    s_dl.leg = 1, s_dl.at_whole = 0, s_dl.read_said = 0, s_dl.cuts0 = app_races_cuts ? app_races_cuts() : 0;
    s_dl.on = 1;
    double t = 0, w;
    if (!app_sceneload_drive_times || !app_sceneload_drive_times(&t, &w))
        t = 0;
    s_dl.q0 = dl_now() - t;
    memset(&s_cc, 0, sizeof s_cc);
    cp_local from = s_dl.last;
    cp_rate rate;
    memset(&rate, 0, sizeof rate);
    if (!(s_hist.n && cp_rate_at(&s_hist, dl_now(), &rate, &from)) && !s_dl.last_ok) {
        fprintf(stderr, "menu: driving through a load: no camera drawn to start from: the camera stays the game's\n");
        return;   /* (the AI drives to the whole; the camera the game's) */
    }
    s_cc.to = CC_MENU, s_cc.on = 1, s_cc.t0 = dl_now(), s_cc.seat = (int)menu_seat(), s_cc.fresh = 1;
    dl_leg1_end();
    cp_shape sh = cc_shape(s_dl.tc - s_cc.t0 > 1e-3 ? s_dl.tc - s_cc.t0 : 0.7);
    sh.swing = s_dl.swing, sh.turns = s_dl.turns, sh.short_way = 1;
    cp_local stand;   /* (until read: the camera put straight behind the machine, a standstill's field; an eye inside kept) */
    cp_put_behind(&from, tan(0.5 * SL_REPLAY_STAND_FOVY * DEG), &stand);
    cp_begin(&s_cc.p, &sh, &from, &rate, &stand);
    double r, y, phi, fov;
    cp_orbit_words(&from, &r, &y, &phi, &fov);
    fprintf(stderr, "menu: driving through a load: the AI drives; the camera from the chase camera as drawn (r %.3f, up %.3f, "
            "azimuth %.1f deg) to the new race's chase camera at its start, there %.3f s from now (the build's start), then into the "
            "game's own over %.2f s\n", r, y, phi, s_dl.tc - s_cc.t0, s_dl.settle);
}
/* the camera drawn under the drive at the drive's time t: a drive's load's leg (its leg 2 eased into the game's own `g`,
 * read as it is), or a race start under the drive (its plan at the race start's time). 0: the game's own */
/* (render1-vk157) the drawn plan's words as of a true view (dl_view): the pictures between that view and the next are drawn
 * from these, not from the plan as the next frame's update left it before its pictures are asked (a leg's start: the D-pad
 * load's leg 2 begun in the update of frame 1032, the pictures from 1031's true view were leg 2's at leg 1's time: their
 * true picture 0.28 units off the one drawn at that frame, the pictures between 0.21 / 0.15 / 0.09 off their way at 240) */
typedef struct {
    int drawn, on, to, menu, live, dl_on, leg;
    cp_plan p;
    double t_view;
} dl_words;
static dl_words s_dlv;   /* (the last true view's: dl_view) */
static void dl_words_now(dl_words *w)
{
    w->drawn = s_dl.drawn, w->on = s_cc.on, w->to = s_cc.to, w->menu = s_cc.menu, w->live = s_cc.live, w->dl_on = s_dl.on;
    w->leg = s_dl.leg, w->p = s_cc.p, w->t_view = s_cc.t_view;
}
static int dl_local_of(dl_words *w, double t, const cp_local *g, cp_local *out, cp_plan *used)
{
    if (w->on != 1 || !w->p.on)
        return 0;
    cp_plan q = w->p;   /* (used: the plan as drawn, for the check's design: pd_note) */
    if (w->to == CC_MENU) {
        if (!w->dl_on || w->leg == 3)
            return 0;
        if (w->leg == 2) {
            if (t >= w->p.sh.span || !g)
                return 0;
            if (!w->p.real_on)
                cp_read(&w->p, 0, g, NULL);   /* (read from the leg's start: its curve is the game's camera's, as it is) */
            q = w->p;   /* (the game's camera at this moment: the leg's end as it is) */
            cp_read(&q, t, g, NULL);
        }
    } else if ((w->to == CC_RACE || w->to == CC_REPLAY) && !w->menu && drive_rest()) {
        if (w->live && g)   /* (render1-vk157: its source the game's chase camera it leaves, live: cc_menu_camera's) */
            cp_live(&q, t, g);
    } else
        return 0;
    if (used)
        *used = q;
    return cp_at(&q, t, out, NULL);
}
static int dl_local(double t, const cp_local *g, cp_local *out, cp_plan *used)
{
    dl_words w;
    dl_words_now(&w);
    const int r = dl_local_of(&w, t, g, out, used);
    if (w.p.real_on != s_cc.p.real_on)
        s_cc.p = w.p;   /* (leg 2's first read, kept: the plan's own) */
    return r;
}
/* the drive's clock for the plan drawn: a race start's (the menu's), a drive's load's (true frames from its leg's start) */
static double dl_t(void) { return s_cc.to == CC_MENU || s_cc.clk ? dl_now() - s_cc.t0 : M.now - s_cc.t0; }
/* each menu update (before the input): the load's whole, the legs, the hand-back */
static void dl_frame(void)
{
    if (!dl_on())
        return;
    if (!menu_driving()) {
        if (s_dl.on)
            fprintf(stderr, "menu: driving through a load: the drive is over (the seat the CPU's)\n");
        memset(&s_dl, 0, sizeof s_dl);
        dl_end_camera();
        return;
    }
    dl_take();
    if (!s_dl.on)
        return;
    dl_land();
    if (!s_dl.at_whole)
        dl_whole_read();
    const double now = dl_now();
    if (s_dl.leg == 2 && (s_cc.to != CC_MENU || now >= s_cc.t0 + s_cc.p.sh.span - 1e-6)) {
        s_dl.leg = 3;
        dl_end_camera();
        fprintf(stderr, "menu: driving through a load: the camera is the game's chase camera again at frame %llu\n",
                (unsigned long long)app_frame_number());
    }
    if (s_dl.leg == 1 && s_cc.to != CC_MENU && s_dl.cut)
        s_dl.leg = 3;   /* (no camera of ours: the game's from the cut) */
    if (s_dl.leg == 3 && !s_dl.at_whole && dl_whole_reached()) {
        s_dl.at_whole = 1;
        if (s_dc.start_kept) {
            memset(&s_dl, 0, sizeof s_dl);   /* (START kept: taken now, the drive's flight back; the seat stays the CPU's) */
            return;
        }
    }
    if (s_dl.leg != 3 || !s_dl.at_whole || dl_pick())   /* (a pick under way: the AI keeps the seat; its load begins as ever) */
        return;
    const uint64_t f = app_frame_number();
    fprintf(stderr, "menu: driving through a load: the hand-back, frame %llu: the seat is the player's from the next step (no "
            "countdown)", (unsigned long long)f);
    if (s_dc.press_f && s_dc.press_f <= f)
        fprintf(stderr, "; from the D-pad's press (frame %llu) %.3f s to control\n", (unsigned long long)s_dc.press_f,
                (double)(f - s_dc.press_f) * CP_FIELD_S);
    else
        fprintf(stderr, "\n");
    s_dc.press_f = 0;
    memset(&s_dl, 0, sizeof s_dl);
}
/* the drive's game page at rest, each view (menu_view): ours into the game's record for the drawing (put back with the
 * overlay, put_back); the camera drawn kept (the next load's start) (the HUD: app_hud.c's answer) */
static void dl_view(uint32_t rec, const float pose[12])
{
    s_dl.drawn = 0, s_dlv.drawn = 0;
    if (!drive_rest())
        return;
    if (dl_on())
        dl_take();
    dl_land();
    cp_local g, l;
    const int gok = M.game.ok && cp_local_of(pose, M.game.view, tan(0.5 * M.game.fovy * DEG), &g);
    const int race = s_cc.on == 1 && (s_cc.to == CC_RACE || s_cc.to == CC_REPLAY) && !s_cc.menu;
    if (race && s_cc.live && gok)
        cp_live(&s_cc.p, dl_t(), &g);   /* (the source live: the game's chase camera it leaves; its way round kept) */
    if (race)
        cc_race_read(dl_t());   /* (a race start under the drive: the race behind read each true view, on the drive's clock) */
    const double t = dl_t();
    cp_plan used;
    const int ours = dl_local(t, gok ? &g : NULL, &l, &used);
    if (ours) {
        float view[12], eye[3], target[3];
        if (!cp_view_of(pose, &l, view, eye))
            return;
        pd_note(PD_DRIVE, &used, t, pose, race && s_cc.live && gok ? M.game.view : NULL, gok ? g.tan : 0), s_pd[2].our_tan = l.tan;
        const float fovy = 2.0f * atanf((float)l.tan) / DEG;
        memcpy(M.rec_saved, sim_host(rec), 0x1FC);
        M.rec = rec, M.rec_size = 0x1FC;                   /* (the chase record: put_back gives it back) */
        for (int i = 0; i < 12; i++) {
            sim_stf(sim_host(rec + 0xAC + 4u * (uint32_t)i), view[i]);
            sim_stf(sim_host(rec + 0xDC + 4u * (uint32_t)i), view[i]);
        }
        for (int i = 0; i < 3; i++)
            target[i] = eye[i] - view[8 + i];
        put3(rec + 0x10, eye), put3(rec + 0x28, target), put3(rec + 0x64, view + 4);
        sim_s16(rec + 0xA8, 2);                            /* (a camera outside the machine: menu_view's) */
        sim_stf(sim_host(rec + 8), fovy);
        memcpy(M.dv_view, view, sizeof M.dv_view);
        M.dv_fovy = fovy, M.dv_shift = 0, M.dv_now = M.now, M.dv_kind = 1;
        M.game_cam = 0, M.cam_ok = 1, M.shift_now = 0;     /* (the menu's camera path's words: its pictures between) */
        s_dl.drawn = 1, s_dl.last = l, s_dl.last_ok = 1, s_cc.t_view = t;
        dl_words_now(&s_dlv);   /* (the pictures between this view and the next: as of here) */
        if (race)
            s_cc.f_view = app_frame_number();
        cc_history(pose, view, l.tan, dl_now());
        return;
    }
    if (gok) {
        s_dl.last = g, s_dl.last_ok = 1;
        cc_history(pose, M.game.view, g.tan, dl_now());
    }
}
/* (render1-vk162) a view the drive's page does not draw (the menu's path: a page, a flight): "this view's camera is the
 * drive's" was left from the drive's last view (dl_view sets it only where it runs), so after a lobby race begun under the
 * drive the menu's own follow camera on the page after the race was taken for a plan of ours (menu_view_planned) and judged
 * as one: run ks1 frame 6643, the demo machine's own bump under the menu's follow, 11.8 px, a FAILURE */
static void dl_not_drawn(void) { s_dl.drawn = 0, s_dlv.drawn = 0; }
/* the step's camera (menu_step_camera): ours at the moment the next view draws, so the game culls with it */
static int dl_step(float view[12], float eye[3], float *fovy)
{
    if (!drive_rest())
        return 0;
    if (dl_on()) {
        dl_take();
        dl_land();
        dl_leg1_read();   /* (the new race's camera at its wait, from the race behind, in the step: its memory's base is this thread's) */
    }
    float pose[12];
    const uint32_t rec = sim_g32(REC_POINTERS + 4u);
    if (!machine_pose(pose) || !rec)
        return 0;
    game_cam gc;
    game_camera_read(rec, 0xDC, 8, &gc);
    cp_local g, l;
    const int gok = gc.ok && cp_local_of(pose, gc.view, tan(0.5 * gc.fovy * DEG), &g);
    const double t = dl_t();
    if (s_cc.on == 1 && s_cc.fresh && gok && s_cc.to == CC_MENU && s_dl.leg == 1) {
        /* (the plan's first step: its source the chase camera as this step's own camera task made it: ours starts exactly on
         * the camera this frame would have shown; before, the last drawn view moved on by its fit: 0.25 units off, run oa3) */
        if (t < 0.5 * CP_FIELD_S)
            s_cc.p.from = g;
        s_cc.fresh = 0;
    }
    if (!dl_local(t, gok ? &g : NULL, &l, NULL) || !cp_view_of(pose, &l, view, eye))
        return 0;
    *fovy = 2.0f * atanf((float)l.tan) / DEG;
    return 1;
}
/* ---- the way back's page (the camera: above) ---- */
/* menu_show after the way back's cut: the menu's camera state fresh (its first view is the framing the way out ended on),
 * the page held out until the scene load says */
void app_seam_part(const char *what, double seconds) __attribute__((weak));
__attribute__((weak)) int app_sceneload_back_page(void);
static void wb_shown(void)
{
    if (!s_wb.shown_pending)
        return;
    s_wb.shown_pending = 0;
    memset(&M.cs, 0, sizeof M.cs);
    s_wb.held = 1, s_wb.appear_t0 = -1;
    fprintf(stderr, "menu: the way back: the menu on, its camera fresh on the page after the race; the page held out\n");
    /* The build raced goes on the followed seat here, in the demo's first step at its gate, before its frame routine
     * draws: the way back's demo is set up from the window main() left for it (a stock machine on seat 0, app_races.c),
     * and race_back's swap in the menu's next update came a frame after the demo's first picture, which showed the
     * stock machine once (co3-wb2, copy 1647). Under the old fade that frame was black; here it is the anchor. The swap
     * is the same one (its look, trail and emblems with it), only a frame sooner */
    if (s_race_back) {
        struct timespec t0, t1;           /* (render1-vk135: its time, named in the long frames' line) */
        timespec_get(&t0, TIME_UTC);
        race_back();
        garage_demo_look_now();           /* (the build raced, when race_back found the seat's as the block has it: a replay's) */
        garage_demo_emblems_now();        /* (a swap takes the seat's emblems off: on again before the draw too) */
        timespec_get(&t1, TIME_UTC);
        if (app_seam_part)
            app_seam_part("the way back's swap", (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9);
    }
}
/* each menu update: the page comes in when the scene load says (its appear from now); 1 while it is held (no input) */
static int wb_page_held(void)
{
    if (!s_wb.held)
        return 0;
    if (app_sceneload_back_page && !app_sceneload_back_page())
        return 1;
    s_wb.held = 0, s_wb.appear_t0 = M.now;
    fprintf(stderr, "menu: the way back: the page after the race comes in (its appear), its input live\n");
    return 0;
}

/* the camera this frame was drawn with (app_sceneload.c's motion log; read at the post point): 1 the menu's own camera
 * path (the menu on and its view drawn), 2 a camera of ours in the game's record (menu_game_camera_apply), 0 the game's */
int menu_view_kind(void)
{
    if (M.on && M.dv_kind == 1 && !M.game_cam)
        return 1;
    return s_gcam.on ? 2 : 0;
}
/* (render1-vk153; app_sceneload.c "THE HAND-OVER CHECK") the view drawn is a change's camera of ours: a plan of the planner
 * under way (a title flight; a race or replay start's swing on the menu's path; a carry onto a new machine; a drive's load's
 * leg; ours in the game's record). 0: a camera's own (the game's, or the menu's own follow and road camera, its pages) */
int menu_view_planned(void)
{
    const int kind = menu_view_kind();
    if (kind == 2)
        return 1;
    if (kind != 1)
        return 0;
    /* (render1-vk157: a flight's only while it draws: past its share's end, START's flight in still under way, the menu's own
     * camera is drawn, its own motion its own: part b frame 1453, the demo machine moving off under it) */
    return (title_way() != 0 && M.fly_tan > 0) || s_dl.drawn ||
           (s_cc.on == 1 && (s_cc.to == CC_CARRY || (s_cc.menu && (s_cc.to == CC_RACE || s_cc.to == CC_REPLAY))));
}
static int layer_step_camera(float view[12], float eye[3], float *fovy);
static void layer_take(void)
{
    memset(&s_lv, 0, sizeof s_lv);
    s_lv.seat = (int)menu_seat();
    s_lv.on = M.on;
}
/* app_races.c's word for the outgoing race's layer (GXAurora.h GX_AURORA_LAYER): no host correction kind (its pictures between
 * are its own request's: aurora_present_redraw_layer) and its followed machine (bits 24..31, 0xFF none) */
uint32_t menu_layer_flags(void)
{
    return s_lv.on ? (uint32_t)(s_lv.seat & 0xFF) << 24 : 0xFF000000u;
}
/* the outgoing race's camera this step (menu_game_camera_apply, in its step: the game culls, picks its levels of detail
 * and places its sound from it, as the shown race's): the shown race's last view carried from its machine's frame into this
 * race's machine's. 0 without a shown view or a machine, or with the game's free camera */
static int layer_step_camera(float view[12], float eye[3], float *fovy)
{
    if (!s_lv.on || !s_shown_cam.ok)
        return 0;
    const uint32_t g = sim_g32(REC_POINTERS);
    if (!g || (sim_g32(g) & 0x80000000u))
        return 0;
    if ((int8_t)sim_g8(g + 0x48) == 11)
        return 0;
    /* (the planner's own carry: the shown view in the shown machine's frame, put in this race's machine's: the same rotation and
     * place relative to the machine, a machine of another size the same share of the picture) */
    float pose[12];
    cp_local l;
    if (!cc_pose(s_lv.seat, pose) || !cp_local_of(s_shown_cam.pose, s_shown_cam.view, tan(0.5 * s_shown_cam.fovy * DEG), &l) ||
        !cp_view_of(pose, &l, view, eye))
        return 0;
    *fovy = s_shown_cam.fovy;
    s_lv.shift = s_shown_cam.shift;
    return 1;
}
/* the menu's follow carried from frame `from` (the outgoing machine's at the shown race's last view) into `to` (the new race's
 * machine now): every place and turn it holds, so it goes on from the same place relative to the machine (no fresh start, no
 * jump at the cut). Heights over the road and times are relative already */
static void quat_turn(const double m[3][3], double q[4])
{
    const float r[3] = {(float)m[0][0], (float)m[1][0], (float)m[2][0]}, u[3] = {(float)m[0][1], (float)m[1][1], (float)m[2][1]},
                b[3] = {(float)m[0][2], (float)m[1][2], (float)m[2][2]};
    double t[4], a[4];
    menu_quat_from_axes(r, u, b, t);
    memcpy(a, q, sizeof a);   /* t * a (x y z w) */
    q[0] = t[3] * a[0] + t[0] * a[3] + t[1] * a[2] - t[2] * a[1];
    q[1] = t[3] * a[1] - t[0] * a[2] + t[1] * a[3] + t[2] * a[0];
    q[2] = t[3] * a[2] + t[0] * a[1] - t[1] * a[0] + t[2] * a[3];
    q[3] = t[3] * a[3] - t[0] * a[0] - t[1] * a[1] - t[2] * a[2];
}
static void map_point_d(const rframe *a, const rframe *b, const double m[3][3], double p[3])
{
    const double k = b->s / a->s, d[3] = {p[0] - a->o[0], p[1] - a->o[1], p[2] - a->o[2]};
    for (int i = 0; i < 3; i++)
        p[i] = b->o[i] + k * (m[i][0] * d[0] + m[i][1] * d[1] + m[i][2] * d[2]);
}
static void map_point_f(const rframe *a, const rframe *b, const double m[3][3], float p[3])
{
    double d[3] = {p[0], p[1], p[2]};
    map_point_d(a, b, m, d);
    p[0] = (float)d[0], p[1] = (float)d[1], p[2] = (float)d[2];
}
static void map_dir_d(const double m[3][3], double k, double v[3])
{
    const double d[3] = {v[0], v[1], v[2]};
    for (int i = 0; i < 3; i++)
        v[i] = k * (m[i][0] * d[0] + m[i][1] * d[1] + m[i][2] * d[2]);
}
static void map_dir_f(const double m[3][3], float v[3])
{
    double d[3] = {v[0], v[1], v[2]};
    map_dir_d(m, 1, d);
    v[0] = (float)d[0], v[1] = (float)d[1], v[2] = (float)d[2];
}
static void cam_rebase(cam_state *cs, const float from[12], const float to[12])
{
    rframe a, b;
    if (!rframe_of(from, &a) || !rframe_of(to, &b))
        return;
    double m[3][3];
    rframe_turn(&a, &b, m);
    const double k = b.s / a.s;
    menu_follow *f = &cs->follow;
    map_point_d(&a, &b, m, f->p), map_point_d(&a, &b, m, f->raw_p);
    map_dir_d(m, k, f->v), map_dir_d(m, 1, f->w);
    quat_turn(m, f->q), quat_turn(m, f->raw_q);
    menu_road *r = &cs->road;
    quat_turn(m, r->q), quat_turn(m, r->tq);
    map_dir_d(m, 1, r->w);
    map_dir_d(m, 1, f->err), map_dir_d(m, 1, r->err);   /* (render1-vk164: the lags, world turns, carried as the rates are) */
    map_point_f(&a, &b, m, r->last_pos);
    map_point_f(&a, &b, m, cs->words.ground_at), map_dir_f(m, cs->words.ground_up), map_dir_f(m, cs->words.course_fwd);
    map_point_f(&a, &b, m, cs->pos);
    cs->carry_due = 1;
    fprintf(stderr, "menu: a live switch's cut: the menu's camera carried into the new race's machine frame\n");
}
/* the outgoing race's drawing (gfx_frame.c's layer view hook): its camera is in its record from its step
 * (menu_game_camera_apply); here no HUD and no 2D, and the shown view's lens shift */
void menu_layer_view(void *user, uint32_t viewport, int after)
{
    (void)user;
    if (viewport != 0)
        return;
    if (after == GFX_VIEW_BEFORE) {
        /* no race HUD and no 2D layers through the whole fade, as under the menu: the menu's leaving at the cut put the
         * byte back (put_back), and the HUD's late part (fn_1_C6F8C, after the viewport loop) drew its pilot rings */
        *(uint8_t *)sim_host(G_NO_2D) = 1;   /* (and no HUD: a live fade's outgoing race draws none, gfx.h gfx_hud_hidden) */
    } else if (after == 0 && s_lv.on && s_gcam.on) {
        float *v = (float *)sim_host(GAME_PROJ);
        if (sim_ldf(&v[0]) == 0.0f) {                      /* perspective: the lens shift, as menu_view's */
            sim_stf(&v[2], 2.0f * s_lv.shift);
            GXSetProjectionv(v);
        }
    }
}

/* ---- the game's camera is the one shown (README.md, "The camera shown is the game's camera") ----
 * The owner (2026-11-15): the camera the view is drawn with is always the game's own camera. The game culls, picks its
 * levels of detail, aims its billboards and flares, places its 3D sound and sets its fog from its camera record in the
 * step's tasks and the draw manager (fn_1_435C), before any viewport's view (menu_view) is set: a camera put into the
 * record for the drawing alone left those on the game's chase camera (the lobby's held TV camera on Aeropolis: white sky
 * and bits of track, the towers culled for the machine's place). So the camera asked for (menu_step_camera) goes into
 * the record in the step itself: the app calls menu_game_camera_restore before each of the game's own camera tasks
 * (fn_1_90E0 the chase camera, fn_1_EE44 the TV cameras: they advance the camera from its own last state, which is the
 * game's, kept) and menu_game_camera_apply after it (the record then the one asked for until the next camera task:
 * CameraExec, StageCalc, the draw manager, the views, the next step's sound). A record that is no longer what was put in
 * (a restore: a rollback, a rewind) is the game's own and is left as it is; the next apply puts the camera in again. */
/* the camera asked for this step: 1 with its view (world to camera, 3x4 row-major, the record's +0xDC form), eye and
 * vertical field (degrees), 0 the game's own */
static float s_step_shift;   /* (render1-vk164) the lens shift of the camera menu_step_camera asked for (menu_step_view) */
static int menu_step_camera(float view[12], float eye[3], float *fovy)
{
    static int off = -1;
    s_step_shift = 0;
    if (off < 0)
        off = getenv("MENU_GAME_CAMERA_OFF") != NULL;      /* (tests: the drawn view alone, as before 2026-11-15) */
    if (!M.on)
        cc_race_tick();                                    /* a race start after its cut: its HUD and end, never the camera */
    if (!M.on && !off && cc_step_camera(view, eye, fovy)) {
        s_step_shift = s_cc.shift_step;
        return 1;
    }                                          /* (the way back, the retries: "THE ONE CAMERA PLANNER's readers") */
    if (!M.on || off)
        return 0;
    if (dl_step(view, eye, fovy))                          /* driving through a load's camera ("Driving through a load") */
        return 1;
    /* the menu's own camera (the pages, the title's flights, the course switch's circling, the Garage's page): the
     * view the next true view will draw, from the step's pose (menu_view_at at the menu's clock: what menu_view makes
     * from the same pose and words, MENU_VIEW_AT_CHECK). None while the last true view was the game's own (the title,
     * driving) or not the menu's yet.
     * None either once a flight has landed on the game's camera (X's or Back's: the page is the game's from this
     * frame's tick, before its step): the next true view is the game's own record, untouched (menu_view), so the step
     * leaves it the game's. Before, the landing's step put in the menu's last camera (the game's of the step before,
     * with the outside kind, +0xA8 2) and nothing took it out before the draw: the landing's true picture and its
     * pictures between were drawn a step behind the machines, the owner's "single frame snap" pressing X */
    if (!M.cam_ok || M.game_cam || !(M.dv_fovy > 1.0f) || (!M.tr_on && game_page(M.page)))
        return 0;
    float pose[12], proj[12], shift;
    menu_road_words w;
    if (!machine_pose(pose) || !menu_view_at(pose, road_words(&w) ? &w : NULL, M.now - M.cs.now, view, &shift, proj))
        return 0;
    for (int i = 0; i < 3; i++)
        eye[i] = -(view[i] * view[3] + view[4 + i] * view[7] + view[8 + i] * view[11]);
    s_step_shift = shift;
    const float tan_true = tanf(0.5f * M.dv_fovy * DEG);   /* (proj[0]: the true picture's lens over this one's) */
    *fovy = proj[0] > 0 ? 2.0f * atanf(tan_true / proj[0]) / DEG : M.dv_fovy;
    return isfinite(eye[0] + eye[1] + eye[2] + *fovy);
}
/* the menu's camera is held in the game's record now (the rollback worker's jobs start only without it: app_worker.cpp) */
int menu_game_camera_held(void) { return s_gcam.on; }
/* The core's tick (app_core.cpp app_core_tick) takes the game's own camera (on 1: the record as the game's camera task
 * left it put in, if the camera shown is in it; on 0: the camera shown put back). Between the menu's drawing and the
 * next step's camera task the record holds the camera shown, a frame older than the game's own; the core's pictures
 * between blend from the record at the tick, so where the menu's camera hands over to the game's (the drive's landing)
 * they went a step back (native/viewcut). Nothing of the game's runs between the two calls. */
static SIM_INST int s_gcam_own;
void menu_game_camera_own(int on)
{
    if (on) {
        s_gcam_own = s_gcam.on && memcmp(sim_host(s_gcam.rec), s_gcam.ours, s_gcam.size) == 0;
        if (s_gcam_own)
            memcpy(sim_host(s_gcam.rec), s_gcam.game, s_gcam.size);
        /* (the last true view drew the record untouched, a game page, and the record holds a camera of ours: the core
         * would correct its pictures between from a view other than the one drawn. menu_view takes ours out before
         * such a draw, so this never holds; said if it ever does) */
        if (s_gcam_own && M.game_cam && !gfx_background) {
            static unsigned said;
            if (said++ < 8)
                fprintf(stderr, "menu: tick: the game's own view was drawn with a camera of ours in its record (%u so far): "
                        "the pictures between are corrected from another view than the one drawn\n", said);
        }
    } else if (s_gcam_own) {
        s_gcam_own = 0;
        memcpy(sim_host(s_gcam.rec), s_gcam.ours, s_gcam.size);
    }
}
int menu_game_camera_restore(void)
{
    if (!s_gcam.on)
        return 0;
    s_gcam.on = 0;
    if (memcmp(sim_host(s_gcam.rec), s_gcam.ours, s_gcam.size) == 0) {
        memcpy(sim_host(s_gcam.rec), s_gcam.game, s_gcam.size);
        return 1;
    }
    if (getenv("MENU_GCAM_LOG")) {
        static int n;
        const uint8_t *r = (const uint8_t *)sim_host(s_gcam.rec);
        char buf[512];
        int at = 0, k = 0;
        for (uint32_t i = 0; i < s_gcam.size && at < 480; i += 4)
            if (memcmp(r + i, s_gcam.ours + i, 4) != 0 && k++ < 24)
                at += snprintf(buf + at, sizeof buf - (size_t)at, " %X", i);
        if (n++ < 40)
            fprintf(stderr, "menu: gcam: the record changed under the camera shown (%d words:%s); left as it is\n", k, at ? buf : "");
    }
    return 0;
}
void menu_game_camera_apply(void)
{
    float view[12], eye[3], fovy;
    /* (a live fade's outgoing race: its own view, the menu's last of it, carried with its machine: layer_step_camera) */
    const int outgoing = gfx_background && gfx_layer == 1;
    /* the shown race's camera task has just run: the record is the game's camera of this step. The menu's camera asked
     * for below is built on it (a flight's share of the game's camera, menu_view_at at the step's whole share:
     * game_camera_between blends M.game to M.game_next), so it is read now. Before, M.game_next was the last draw's,
     * the game's camera of the step before: a flight's step culled, picked its levels of detail and placed its sound
     * from a camera up to a step behind the one its true picture then drew (at the flight's end a whole step) */
    if (!s_gcam.on && !gfx_background)
        menu_game_camera_next();
    if (s_gcam.on || !(outgoing ? layer_step_camera(view, eye, &fovy) : menu_step_camera(view, eye, &fovy)))
        return;
    const uint32_t g = sim_g32(REC_POINTERS);
    if (!g || (sim_g32(g) & 0x80000000u))
        return;                                            /* (the game's free camera: left alone) */
    const int mode = (int8_t)sim_g8(g + 0x48);
    if (mode == 11)
        return;
    const int tv = mode == 9 || mode == 10;
    const uint32_t rec = sim_g32(REC_POINTERS + (tv ? 8u : 4u));
    if (!rec)
        return;
    const uint32_t o_fov = tv ? 0x58 : 8, o_eye = tv ? 0x1C : 0x10, o_a = tv ? 0xFC : 0xAC, o_b = tv ? 0x12C : 0xDC;
    s_gcam.rec = rec, s_gcam.size = tv ? 0x1E0 : 0x1FC;    /* (fn_1_5124's blocks, as menu_view's) */
    memcpy(s_gcam.game, sim_host(rec), s_gcam.size);
    for (int i = 0; i < 12; i++) {
        sim_stf(sim_host(rec + o_a + 4u * (uint32_t)i), view[i]);
        sim_stf(sim_host(rec + o_b + 4u * (uint32_t)i), view[i]);
    }
    put3(rec + o_eye, eye);
    if (!tv) {
        float target[3];
        for (int i = 0; i < 3; i++)
            target[i] = eye[i] - view[8 + i];
        put3(rec + 0x28, target), put3(rec + 0x64, view + 4);
        if (!cc_keeps_kind())                              /* (the retry past the reach's first person: the game's own kind) */
            sim_s16(rec + 0xA8, 2);                        /* (a camera outside the machine: menu_view's) */
    }
    sim_stf(sim_host(rec + o_fov), fovy);
    memcpy(s_gcam.view, view, sizeof s_gcam.view), s_gcam.fovy = fovy, s_gcam.shift = outgoing ? 0 : s_step_shift;
    memcpy(s_gcam.ours, sim_host(rec), s_gcam.size);
    memcpy(s_gcam.eye, eye, sizeof s_gcam.eye);
    s_gcam.on = 1;
    static int said;
    if (!said)
        said = 1, fprintf(stderr, "menu: the game's camera is the one shown (mode %d, record %08X)\n", mode, rec);
}

/* (render1-vk164) THE ONE BETWEEN's far end (app_menu.c app_menu_view_between, asked at DRAW_ASK = 1, after this frame's
 * steps): this step's camera as the next true view will draw it. The owner's declared next view first: START pressed over the
 * game's camera, the flight not begun (its first frame is the camera shown carried on by its last step: title_flight's
 * source, cp_rate_at on the drawn views). Then the camera this step put into the game's record (ours: the menu's own path,
 * a change's, the drive's: menu_game_camera_apply). Else the game's own record as the step left it */
int menu_step_view(float view[12], double *tanv, float *shift)
{
    float pose[12], eye[3];
    *shift = 0;
    if (M.on && M.game_cam && title_way() > 0 && !s_tf.on && machine_pose(pose)) {
        cp_rate rate;
        cp_local from;
        if (cp_rate_at(&s_hist, dl_now(), &rate, &from) && cp_view_of(pose, &from, view, eye)) {
            *tanv = from.tan;
            return 2;
        }
    }
    if (s_gcam.on && !gfx_background) {
        memcpy(view, s_gcam.view, sizeof s_gcam.view);
        *tanv = tan(0.5 * s_gcam.fovy * DEG), *shift = s_gcam.shift;
        return 2;
    }
    const uint32_t g = sim_g32(REC_POINTERS);
    if (!g || (sim_g32(g) & 0x80000000u))
        return -1;
    const int mode = (int8_t)sim_g8(g + 0x48), tv = mode == 9 || mode == 10;
    const uint32_t rec = sim_g32(REC_POINTERS + (tv ? 8u : 4u));
    if (mode == 11 || rec < 0x80000000u || rec >= 0x81800000u)
        return -1;
    game_cam gc;
    game_camera_read(rec, tv ? 0x12C : 0xDC, tv ? 0x58 : 8, &gc);
    if (!gc.ok)
        return -1;
    memcpy(view, gc.view, sizeof gc.view);
    *tanv = tan(0.5 * gc.fovy * DEG);
    return 0;
}

/* (hfr-flip) the field (degrees, up and down) of the camera record the game's view set-up (fn_1_5948) projects screen 0
 * from, as it is now: the chase camera's +8, a TV camera's +0x58 (menu_step_view's record). 0: none. Read where the view is
 * set up (app_sceneload.c's view watch), it is the field that view's projection was made from: the game's projection is not
 * always that field (in Wide Screen without true widescreen fn_1_5948 multiplies it by 0.8660254 first: image/sites_view.py) */
int menu_record_field(float *fovy)
{
    const uint32_t g = sim_g32(REC_POINTERS);
    if (!g || (sim_g32(g) & 0x80000000u))
        return 0;
    const int mode = (int8_t)sim_g8(g + 0x48), tv = mode == 9 || mode == 10;
    const uint32_t rec = sim_g32(REC_POINTERS + (tv ? 8u : 4u));
    if (mode == 11 || rec < 0x80000000u || rec >= 0x81800000u)
        return 0;
    const float f = sim_gf(rec + (tv ? 0x58u : 8u));
    if (!(f > 0.0f && f < 180.0f))
        return 0;
    *fovy = f;
    return 1;
}

/* The background's draw groups (app-sites.tsv, fn_1_9CC6C after fn_1_9C724): the game draws the course's scenery and
 * the track's own pieces by groups (each placed object's +4 against the mask .data 0x2A7E0 +0x50, fn_1_9BBE4), the ones
 * of the followed machine's place, not of its camera's: its own cameras stay near that machine. fn_1_9C724 makes the
 * mask from two sources: the course's volumes the machine is in (fn_1_1FC98 of its position: the high bits, the same
 * over most of a course) and the group of the track node the machine is on (its progress +0xB8 into the course
 * header's nodes, the node's segment +0x38: the low bits, which change along the course). A camera of ours away from
 * the machine (the lobby's held TV camera on Aeropolis) had neither: the groups of the machine's place, so white sky,
 * the dash plates and machines with no track under them, the towers gone (o3, ab2: 0.9 of the picture white). The
 * groups of the camera shown are added: the volumes its eye is in, and the track node nearest its eye and nearest the
 * track point it serves (the held TV camera's), as the game takes the machine's. More drawn, never less. The mask is
 * the drawing's: fn_1_9C724 makes it again before each view, and it already differs between two players online. */
#define BG_DRAW_MASK (SIM_DATA(0x2A7E0) + 0x50u)
#define COURSE_HEADER SIM_BSS(0x3BE0)      /* the course's collision header: +8 the track nodes' count, +0xC the nodes */
extern uint32_t fn_1_1FC98(void *, uint32_t);
/* the group of the track node nearest p: a node is 12 bytes (+0 its checkpoints' count, +4 the checkpoints, +8 its
 * segment, whose +0x38 is the group fn_1_9C724 reads), a checkpoint 0x50 (fn_1_16BA0: +0x18 its start's place, +0x34
 * its end's); the distance is p's to the line from start to end. -1 when the course has none */
static int64_t node_group(const float p[3], float *dist, uint32_t *node)
{
    const uint32_t h = sim_g32(COURSE_HEADER);
    if (!h)
        return -1;
    const uint32_t count = sim_g32(h + 8), nodes = sim_g32(h + 0xC);
    if (!nodes || count == 0 || count > 100000)
        return -1;
    float best = INFINITY;
    uint32_t best_node = 0;
    for (uint32_t j = 0; j < count; j++) {
        const uint32_t n = nodes + 12u * j, cps = sim_g32(n + 4), ncp = sim_g32(n);
        for (uint32_t k = 0; cps && k < ncp && k < 64; k++) {
            float a[3], b[3], d[3], e[3];
            for (int i = 0; i < 3; i++)
                a[i] = sim_gf(cps + 0x50u * k + 0x18u + 4u * (uint32_t)i), b[i] = sim_gf(cps + 0x50u * k + 0x34u + 4u * (uint32_t)i);
            v3_sub(b, a, d), v3_sub(p, a, e);
            const float dd = v3_dot(d, d);
            float t = dd > 0 ? v3_dot(e, d) / dd : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            for (int i = 0; i < 3; i++)
                e[i] -= d[i] * t;
            const float q = v3_dot(e, e);
            if (q < best)
                best = q, best_node = j;
        }
    }
    if (!(best < INFINITY))
        return -1;
    const uint32_t seg = sim_g32(nodes + 12u * best_node + 8);
    *dist = sqrtf(best), *node = best_node;
    return seg ? (int64_t)sim_g32(seg + 0x38) : 0;
}
void menu_view_groups(void)
{
    if (!s_gcam.on)
        return;
    uint8_t v[12];
    for (int i = 0; i < 3; i++)
        sim_stf(v + 4 * i, s_gcam.eye[i]);
    uint32_t seen = fn_1_1FC98(v, 0x7FFFFFFF);
    float d_eye = 0, d_at = 0;
    uint32_t n_eye = 0, n_at = 0;
    int64_t g_eye = node_group(s_gcam.eye, &d_eye, &n_eye), g_at = -1;
    if (g_eye > 0)
        seen |= (uint32_t)g_eye;
    static uint32_t said, said_mask;
    const uint32_t mask = sim_g32(BG_DRAW_MASK);
    static int groups_log_l;
    static const char *groups_log;
    if (env_once("MENU_GROUPS_LOG", &groups_log_l, &groups_log) && (seen != said || mask != said_mask)) {
        /* (the check: the nearest node to the followed machine against the game's own node for it, progress +0xB8) */
        const uint32_t car = sim_img_machine(menu_seat());
        const uint32_t prog = car ? sim_g32(car + 0x49C) : 0;   /* (fn_1_8627C) */
        float mp[3], d_m = 0;
        uint32_t n_m = 0;
        for (int i = 0; i < 3; i++)
            mp[i] = car ? sim_gf(car + 0x7C + 4u * (uint32_t)i) : 0;
        const int64_t g_m = car ? node_group(mp, &d_m, &n_m) : -1;
        said = seen, said_mask = mask;
        fprintf(stderr, "menu: draw groups %08X added to the machine's %08X (track nodes: the eye's %u group %llX at %.0f, "
                "the track point's %u group %llX at %.0f; the machine's nearest %u group %llX at %.0f, the game's %d)\n",
                seen, mask, n_eye, (long long)g_eye, d_eye, n_at, (long long)g_at, d_at, n_m, (long long)g_m, d_m,
                prog ? (int)sim_g32(prog + 0xB8) : -1);
    }
    sim_s32(BG_DRAW_MASK, mask | seen);
    gfx_world_region_more(seen);   /* (world-s3: the held course's region inputs carry them) */
}

static void put_back(void)
{
    if (!M.overridden)
        return;
    memcpy(sim_host(M.rec), M.rec_saved, M.rec_size);
    *(uint8_t *)sim_host(G_NO_2D) = M.no2d_saved;
    M.overridden = 0;
}

/* ---- the drawing ---- */
#define MAXQ 512
static menu_vtx s_q[MAXQ * 4];
static int s_nq;
static int s_stages;

static void flush(void)
{
    menu_gx_quads(s_q, s_nq, s_stages);
    s_nq = 0;
}

static float s_pages_fade = 1;   /* the pages' drawing's alpha (a scene load's way out: draw_menu) */
static void quad(const float p[4][3], const float st[4][2], const uint32_t c[4])
{
    if (s_nq >= MAXQ)
        flush();
    for (int i = 0; i < 4; i++) {
        menu_vtx *v = &s_q[s_nq * 4 + i];
        v->x = p[i][0], v->y = p[i][1], v->z = p[i][2];
        v->rgba = s_pages_fade >= 1 ? c[i] : (c[i] & 0xFFFFFF00u) | (uint32_t)((float)(c[i] & 0xFFu) * s_pages_fade + 0.5f);
        v->s = st[i][0], v->t = st[i][1];
    }
    s_nq++;
}

/* the element space -> camera matrix, loaded; the screen's pixels per element unit at its origin (for the field's
 * slope). The one call that puts the pages' drawing before the menu's camera, and so the one that tells its frame for
 * high refresh's pictures between (menu_gx_load_in: the pages', menu_host_at's kind 0). s_held (the anchor word, the
 * plate under it): `world` is then the thing's place before the camera itself, loaded as it is, in no frame: it holds
 * on the screen while the camera sweeps, and a picture between leaves it as the true picture has it. A draw's frame is
 * said nowhere else in this file (until 2026-11-16 by marks set apart from the matrices, about forty of them). */
static int s_held;
static float load(const mtx34 *world)
{
    mtx34 inv, m;
    if (s_held) {
        m = *world;
        menu_gx_load_mtx(&m);
    } else {
        m34_rigid_inverse(&inv, &M.cam_now);
        m34_mul(&m, &inv, world);
        menu_gx_load_in(1, &m);
    }
    const float depth = -m.m[2][3];
    const float unit = sqrtf(m.m[0][0] * m.m[0][0] + m.m[1][0] * m.m[1][0] + m.m[2][0] * m.m[2][0]);
    if (depth <= 0.01f)
        return 0;
    /* the picture's pixels across (the screen's at native resolution; the EFB's at render scale 2 without one) */
    const float across = M.picture_width ? (float)M.picture_width : (float)menu_gx_efb_width() * 2.0f;
    return unit / depth * (1.0f / TAN_HALF_HFOV) * across * 0.5f;
}

static int stages_for(float em_px_screen, int face)
{
    const float mag = em_px_screen / (face == MENU_DISPLAY ? 64.0f : 40.0f);
    const float k = 12.0f * mag;
    return k < 8 ? 1 : k < 32 ? 2 : 3;
}

/* a text in its own space (Blender's text object: x right, y up, the face toward +z), its caps centred on y = 0;
 * align: 0 left, 1 right */
static void text(const mtx34 *world, int face, const char *s, float size, float spacing, float shear, int align, uint32_t rgba)
{
    if (s_nq)
        flush();
    const float px_per_unit = load(world);
    const menu_face *f = &M.atlas.face[face];
    const float em = size * f->em_per_size;
    s_stages = stages_for(px_per_unit * em, face);
    const float W = (float)M.atlas.w, Hh = (float)M.atlas.h;
    float x = align ? -menu_font_width(f, s, spacing) * em : 0;
    const float base = -f->cap * em * 0.5f;
    int prev = -1;
    const uint32_t c[4] = {rgba, rgba, rgba, rgba};
    for (const char *p = s; *p;) {
        const int cp = (int)menu_utf8_next(&p);
        int idx = -1;
        const menu_glyph *g = cp == ' ' ? 0 : menu_font_glyph(f, cp, &idx);
        if (prev >= 0 && idx >= 0)
            x += menu_font_kern(f, prev, g->cp) * em;
        if (g && g->aw) {
            const float x0 = x + g->x0 * em, x1 = x + g->x1 * em, y0 = base + g->y0 * em, y1 = base + g->y1 * em;
            const float pts[4][3] = {{x0 + shear * y0, y0, 0}, {x1 + shear * y0, y0, 0}, {x1 + shear * y1, y1, 0}, {x0 + shear * y1, y1, 0}};
            const float u0 = (float)g->ax / W, u1 = (float)(g->ax + g->aw) / W, v0 = (float)g->ay / Hh, v1 = (float)(g->ay + g->ah) / Hh;
            const float st[4][2] = {{u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}};
            quad(pts, st, c);
        }
        x += (g ? g->advance : f->space) * spacing * em;
        prev = idx >= 0 ? g->cp : -1;
    }
    flush();
}

/* a filled convex polygon in its space's x-z plane at depth y, with a soft edge `e` wide (its outer ring fades) */
static void filled(const mtx34 *world, const float (*pt)[2], int n, float y, float e, uint32_t rgba)
{
    if (s_nq)
        flush();
    if (menu_gx_mask_pass)
        return;                                            /* shapes (the plate, the dot) get no backing */
    load(world);
    s_stages = 1;
    const float su = ((float)M.atlas.white_x + 0.5f) / (float)M.atlas.w, sv = ((float)M.atlas.white_y + 0.5f) / (float)M.atlas.h;
    const float st[4][2] = {{su, sv}, {su, sv}, {su, sv}, {su, sv}};
    float cx = 0, cz = 0;
    for (int i = 0; i < n; i++)
        cx += pt[i][0] / (float)n, cz += pt[i][1] / (float)n;
    float out[32][2];
    for (int i = 0; i < n; i++) {
        /* the edges' outward normals at this corner, mitred */
        const float *a = pt[(i + n - 1) % n], *b = pt[i], *c = pt[(i + 1) % n];
        float n1[2] = {b[1] - a[1], -(b[0] - a[0])}, n2[2] = {c[1] - b[1], -(c[0] - b[0])};
        float l1 = sqrtf(n1[0] * n1[0] + n1[1] * n1[1]), l2 = sqrtf(n2[0] * n2[0] + n2[1] * n2[1]);
        n1[0] /= l1, n1[1] /= l1, n2[0] /= l2, n2[1] /= l2;
        if ((b[0] - cx) * n1[0] + (b[1] - cz) * n1[1] < 0)
            n1[0] = -n1[0], n1[1] = -n1[1], n2[0] = -n2[0], n2[1] = -n2[1];
        const float d = 1.0f + n1[0] * n2[0] + n1[1] * n2[1];
        out[i][0] = b[0] + e * (n1[0] + n2[0]) / d, out[i][1] = b[1] + e * (n1[1] + n2[1]) / d;
    }
    const uint32_t in_c = rgba, out_c = rgba & 0xFFFFFF00u;
    for (int i = 1; i + 1 < n; i++) {
        const float p[4][3] = {{pt[0][0], y, pt[0][1]}, {pt[i][0], y, pt[i][1]}, {pt[i + 1][0], y, pt[i + 1][1]}, {pt[i + 1][0], y, pt[i + 1][1]}};
        const uint32_t c[4] = {in_c, in_c, in_c, in_c};
        quad(p, st, c);
    }
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        const float p[4][3] = {{pt[i][0], y, pt[i][1]}, {out[i][0], y, out[i][1]}, {out[j][0], y, out[j][1]}, {pt[j][0], y, pt[j][1]}};
        const uint32_t c[4] = {in_c, out_c, out_c, in_c};
        quad(p, st, c);
    }
    flush();
}

/* the menu object's frame (startmenu.py: parented to its camera, at `at`, turned (-90, yaw, 0), scaled) */
static void object_frame(int pg, const float at[3], float yaw, float scale, mtx34 *o)
{
    anchor(pg, o);
    then_translate(o, at[0], at[1], at[2]);
    then_rot(o, 'y', yaw);
    then_rot(o, 'x', -90);
    then_scale(o, scale);
}

/* each page's motion now: per row its fold (0 open .. 1 shut) and whether it is there; the plate's; the title's
 * slide (title-space x) and whether it is there */
typedef struct {
    int shown;
    float fold[ROWS_MAX];
    int there[ROWS_MAX];
    float plate_fold;
    int plate_there;
    float title_x;
    int title_there;
} page_motion;

/* the demo picker takes the main page's place at the bottom left: its rows fold shut toward the left edge as it opens
 * (staggered, as a page leaving) and open again as it closes; the logo stays */
static void picker_fold(int pg, int n, page_motion *o)
{
    const float k = pg == s_pick_page ? mpk_amount(M.now) : 0;
    if (!(k > 0))
        return;
    for (int i = 0; i < n; i++) {
        const float f = clamp01(k * 1.5f - (float)i * 0.1f);
        o->fold[i] = fmaxf(o->fold[i], f);
        o->there[i] = o->there[i] && f < 0.45f;
    }
    o->plate_fold = fmaxf(o->plate_fold, clamp01(k * 1.5f));
    o->plate_there = o->plate_there && k * 1.5f < 0.45f;
}

/* ("The way back's camera") the page after the race's appear (motion): as a change's page coming in, its rows swinging open at once (no page going out before it);
 * 1 when it made o */
static int wb_page_motion(int pg, page_motion *o)
{
    if (s_wb.appear_t0 < 0 || M.tr_on || pg != M.page)
        return 0;
    const float t = (float)(M.now - s_wb.appear_t0) + T_OPEN_AT;
    const page_t *p = &s_pages[pg];
    const int n = p->rows;
    if (t > T_TITLE_IN + T_TITLE + T_OPEN + (float)n * T_STAGGER + T_OPEN_AT) {
        s_wb.appear_t0 = -1;   /* (whole: the page at rest from here) */
        return 0;
    }
    memset(o, 0, sizeof *o);
    o->shown = 1;
    for (int i = 0; i < n; i++) {
        const float ti = t - T_OPEN_AT - (float)i * T_STAGGER;
        o->fold[i] = 1 - (ti > 0 ? ease_d(ti / T_OPEN) : 0);
        o->there[i] = ti >= 0;
    }
    o->plate_fold = 1 - (t > T_OPEN_AT ? ease_d((t - T_OPEN_AT) / T_OPEN) : 0);
    o->plate_there = t >= T_OPEN_AT;
    o->title_x = MT.title_slide * (1 - ease_d((t - T_TITLE_IN) / T_TITLE));
    o->title_there = t >= T_TITLE_IN;
    picker_fold(pg, n, o);
    return 1;
}

static void motion(int pg, page_motion *o)
{
    if (wb_page_motion(pg, o))
        return;   /* (the way back's page after the race coming in: "The way back's camera") */
    memset(o, 0, sizeof *o);
    const page_t *p = &s_pages[pg];
    const int n = p->rows;
    if (!M.tr_on) {
        if (pg != M.page)
            return;
        o->shown = 1;
        for (int i = 0; i < n; i++)
            o->there[i] = 1;
        o->plate_there = o->title_there = 1;
        picker_fold(pg, n, o);
        return;
    }
    const float t = (float)(M.now - M.tr_t0);
    if (pg == M.tr_from) {
        o->shown = 1;
        for (int i = 0; i < n; i++) {
            const float ti = t - (float)i * T_STAGGER;
            o->fold[i] = ti > 0 ? ease_d(ti / T_SHUT) : 0;
            o->there[i] = ti < T_GONE;
        }
        o->plate_fold = t > 0 ? ease_d(t / T_SHUT) : 0;
        o->plate_there = t < T_GONE;
        o->title_x = MT.title_slide * ease_in(t / T_SHUT);
        o->title_there = t < T_SHUT + 0.0167f;
    } else if (pg == M.tr_to) {
        o->shown = 1;
        const float t = (float)(M.now - M.tr_t0) - tr_delay();
        for (int i = 0; i < n; i++) {
            const float ti = t - T_OPEN_AT - (float)i * T_STAGGER;
            o->fold[i] = 1 - (ti > 0 ? ease_d(ti / T_OPEN) : 0);
            o->there[i] = ti >= 0;
        }
        o->plate_fold = 1 - (t > T_OPEN_AT ? ease_d((t - T_OPEN_AT) / T_OPEN) : 0);
        o->plate_there = t >= T_OPEN_AT;
        o->title_x = MT.title_slide * (1 - ease_d((t - T_TITLE_IN) / T_TITLE));
        o->title_there = t >= T_TITLE_IN;
    }
    picker_fold(pg, n, o);
}

/* ---- the anchor: the word chosen in the parent page stays on the left of the page it opened ----
 * It is the parent's row word, taken over by the anchor when the change starts: the parent's other rows and its plate
 * fold away as before, the word turns white as the plate goes, and it glides (in the camera's frame, with the orbit's
 * easing) from its row to the page's anchor place, where it stays while the page shows. Back runs the same backwards:
 * it glides to its row, turns black as the parent's plate opens under it (the plate held with the word in the camera's
 * frame meanwhile), and the parent's row takes it back at the end of the change. The anchor is never on a plate (the plate marks the hovered row of the list in use); it is the
 * largest word in view, full white: where you are. */
typedef struct {
    int on, parent, row;
    float at;            /* 0 at its row in the parent, 1 at the page's anchor place */
    float black;         /* 1 black (on the parent's plate) .. 0 white */
    int child;
} anchor_state;

static void anchor_now(anchor_state *o)
{
    memset(o, 0, sizeof *o);
    if (!M.tr_on) {
        const page_t *p = &s_pages[M.page];
        if (p->parent < 0 || M.page == PAGE_GARAGE || M.page == PAGE_OPTIONS || M.page == PAGE_PRACTICE ||
            M.page == PAGE_REPLAYS || M.page == PAGE_CUSTOM || quick_flat(M.page) || create_flat(M.page) >= 0)
            return;                                        /* (the Garage's stations and Options draw theirs themselves) */
        o->on = 1, o->child = M.page, o->parent = p->parent, o->row = M.hover[p->parent], o->at = 1;
        return;
    }
    const float t = (float)(M.now - M.tr_t0);
    const float u = ease_orbit((t - T_ORBIT_AT) / T_ORBIT);
    if (s_pages[M.tr_to].parent == M.tr_from) {             /* opening: from the row to the anchor place */
        o->child = M.tr_to, o->parent = M.tr_from, o->at = u;
        o->black = 1 - ease_d(t / T_GONE);                  /* white by the time the plate is gone */
    } else if (s_pages[M.tr_from].parent == M.tr_to) {      /* back: from the anchor place to the row */
        o->child = M.tr_from, o->parent = M.tr_to, o->at = 1 - u;
        const float tb = t - tr_delay();
        o->black = tb > T_OPEN_AT ? ease_d((tb - T_OPEN_AT) / T_OPEN) : 0;   /* with the parent's plate opening */
    } else
        return;
    o->on = 1, o->row = M.hover[o->parent];
}

/* a similarity transform (rotation, one scale, place) as its parts, and back */
static void sim_parts(const mtx34 *m, double q[4], float *scale, float at[3])
{
    float c[3][3];
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++)
            c[j][i] = m->m[i][j];
    const float sc = sqrtf(v3_dot(c[0], c[0]));
    for (int j = 0; j < 3; j++)
        v3_norm(c[j]);
    menu_quat_from_axes(c[0], c[1], c[2], q);
    *scale = sc;
    at[0] = m->m[0][3], at[1] = m->m[1][3], at[2] = m->m[2][3];
}

/* the parent's row word in its camera's frame (as draw_page places it, open, the press spring included) */
static void row_word_rel(int pg, int i, mtx34 *o)
{
    const page_t *p = &s_pages[pg];
    m34_translate(o, p->menu_at[0], p->menu_at[1], p->menu_at[2]);
    then_rot(o, 'y', p->menu_yaw);
    then_rot(o, 'x', -90);
    then_scale(o, p->menu_scale);
    rows_fit_apply(pg, o);
    then_translate(o, 0, 0, row_z(p, i));
    const float pr = (M.press_page == pg && M.press_row == i) ? spring((float)((M.now - M.press_t0) / T_PRESS)) : 1.0f;
    then_translate(o, p->word_u, -0.27f, p->word_dz);
    then_scale(o, pr);                                     /* the hovered row: full size (its share of the plate 1) */
    then_rot(o, 'x', 90);
}

static void draw_anchor(const anchor_state *a)
{
    const page_t *c = &s_pages[a->child], *p = &s_pages[a->parent];
    /* both ends in the camera's frame (where each is seen from its own page's camera): the word holds still on the
     * screen while the world orbits behind it (the row's place and the anchor place are the same by default) */
    mtx34 from, to, rel;
    row_word_rel(a->parent, a->row, &from);
    m34_translate(&to, c->anchor_at[0], c->anchor_at[1], c->anchor_at[2]);
    then_rot(&to, 'y', c->anchor_yaw);
    then_scale(&to, c->anchor_scale);
    double q0[4], q1[4], q[4];
    float s0, s1, p0[3], p1[3];
    sim_parts(&from, q0, &s0, p0);
    sim_parts(&to, q1, &s1, p1);
    menu_quat_slerp(q0, q1, a->at, q);
    float r[3], u[3], b[3];
    menu_quat_to_axes(q, r, u, b);
    const float sc = s0 + (s1 - s0) * a->at;
    for (int i = 0; i < 3; i++)
        rel.m[i][0] = r[i] * sc, rel.m[i][1] = u[i] * sc, rel.m[i][2] = b[i] * sc, rel.m[i][3] = p0[i] + (p1[i] - p0[i]) * a->at;
    /* the course picker over the page (RACE's): the word under its piece fades with the page's rows, and is not drawn
     * while the piece covers it */
    const float cover = !M.tr_on && a->child == s_pick_page ? mpk_amount(M.now) : 0;
    if (cover >= 0.998f)
        return;
    uint32_t rgba = mix_rgba(TC(MENU_WHITE), TC(MENU_BLACK), a->black);
    rgba = (rgba & 0xFFFFFF00u) | (uint32_t)((float)(rgba & 0xFFu) * (1 - cover) + 0.5f);
    s_held = 1;                                            /* it moves with the camera, not the world: held before it */
    text(&rel, MENU_DISPLAY, p->row[a->row].word, p->word_size, 1.04f, LEAN, 0, rgba);
    s_held = 0;
}

/* ---- the pointer over the rows (menu.h menu_pointer_at): each row's word and its description a hit region of the
 * frame's drawing (menu_gx_hit_quad), its id the page and the row ---- */
#define HIT_ROW0 0x100
#define HIT_ROW(pg, i) (HIT_ROW0 + (pg) * 8 + (i))
/* the box of the words text() just drew, in their space (its matrix still loaded): as wide as the words and a tenth
 * of the capitals' height more at each end, half their height more above and below, leaning with them */
static void hit_text(int id, int face, const char *s, float size, float spacing, float shear)
{
    const menu_face *f = &M.atlas.face[face];
    const float em = size * f->em_per_size, c = f->cap * em, x0 = -0.1f * c, x1 = menu_font_width(f, s, spacing) * em + 0.1f * c;
    const float h = c;   /* (the capitals span -c/2..c/2 about the line, text()'s base) */
    const float q[4][3] = {{x0 - shear * h, -h, 0}, {x1 - shear * h, -h, 0}, {x1 + shear * h, h, 0}, {x0 + shear * h, h, 0}};
    menu_gx_hit_quad(id, q);
}

static int s_drive_drawn;   /* the C-stick's rewind drawn this frame (its pointer's parts: mpz_drive_*; overlay_frame) */
void menu_click(int row, uint32_t button)
{
    if (s_drive_drawn && mpz_drive_hits() && mpz_drive_owns(row)) {   /* the C-stick's rewind standing (menu_pause.c) */
        mpz_drive_click(row, button);
        return;
    }
    if (mpz_open_now()) {
        mpz_click(row, button);
        return;
    }
    if (mo_hint_owns(row)) {                               /* a hint of the hint row: its button pressed (a hold's: none) */
        s_hint_press |= button == MENU_BTN_OK ? mo_hint_click(row) : 0;
        return;
    }
    if (!M.on && mrb_shown()) {                            /* a replay's bar over its race (menu_replaybar.c) */
        mrb_click(row, button);
        return;
    }
    if (M.on && row >= 0)
        s_click_row = row, s_click_btn = button;
}

static int s_look;
int menu_pointer_kind(void) { return s_look; }
static int bars_take(float x, float y);
/* ==== the keyboard and the mouse (menu.h menu_keys_off; chat-0731, chatkey-1): the pages the pointer covers are the
 * pointer's. Covered (every act there has a click: README.md "The chat box", "Keys"): the main page, ONLINE, QUICK PLAY,
 * the lobby with its vote and machine choice (not the host's Edit rules), the chat; a question over them (its YES and NO
 * take clicks). Elsewhere (the Garage, Options, Practice, Replays, Create, custom lobbies, the pickers, the drive, the
 * pause menu) the arrows and Space stay until each page's own audit; Enter is the chat's everywhere, never a confirm. */
static int keys_page(int pg)
{
    return pg == PAGE_MAIN || pg == PAGE_ONLINE || pg == PAGE_QUICK || pg == PAGE_LOBBY;
}
int menu_keys_off(void)
{
    return M.on && keys_page(M.page) && !(M.tr_on && !keys_page(M.tr_to)) && !mpk_open_now() &&
           !(M.page == PAGE_LOBBY && mcl_edit_shown());
}
uint32_t menu_keys_mask(void)
{
    if (!menu_keys_off())
        return ~0u;
    return ~(uint32_t)(MENU_BTN_L | MENU_BTN_R | MENU_BTN_X | MENU_BTN_Y | MENU_BTN_Z | MENU_BTN_CLEFT | MENU_BTN_CRIGHT |
                       MENU_BTN_DLEFT | MENU_BTN_DRIGHT | MENU_BTN_START | MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_LEFT |
                       MENU_BTN_RIGHT | MENU_BTN_OK);
}
unsigned menu_hint_glyph(unsigned action)
{
    if (!menu_keys_off() || !menu_glyphs_keyboard() || (action & ~menu_keys_mask()) == 0)
        return action;
    return MENU_GLYPH_CLICK;
}

int menu_chat_wheel(float x, float y, float turns)
{
    return M.on && !mpz_open_now() && ms_wheel(x, y, turns);   /* (the box: over its pages and their changes) */
}
int menu_pointer_wheel(float x, float y, float turns)
{
    return bars_take(x, y) && mui_bars_wheel(x, y, turns);
}
static uint32_t s_keys_raw;
void menu_set_keys(uint32_t held) { s_keys_raw = held; }
uint32_t menu_keys(void) { return M.on ? s_keys_raw : 0; }
int menu_pointer_owns_right(float x, float y)
{
    if (!M.on || M.tr_on || M.pending_to >= 0 || mcf_asking() >= 0 || mpk_open_now() || ms_covers(x, y))
        return 0;
    return M.page == PAGE_GARAGE && gui_owns_right(x, y);
}
/* the lists' scroll bars (menu_ui.h mui_bar) take the pointer on the menu's pages and the demo picker, never under a
 * question, the pause menu or Social's panel */
static int bars_take(float x, float y)
{
    return M.on && !M.tr_on && M.pending_to < 0 && mcf_asking() < 0 && !mpz_open_now() && !ms_covers(x, y);
}
void menu_pointer(float x, float y, int valid, int held)
{
    mpz_pointer(x, y, valid, held);                        /* (the pause menu's timeline: its drag) */
    mpz_drive_pointer(x, y, valid, held);                  /* (the C-stick's rewind's timeline: its drag) */
    mrb_pointer(x, y, valid, held);                        /* (a replay's bar: its drag) */
    if (mui_bars_pointer(x, y, valid && bars_take(x, y), held, M.now))
        return;                                            /* a scroll bar's press or drag: no page takes it */
    if (M.on && !M.tr_on && M.page == PAGE_GARAGE)
        gui_pointer(x, y, valid, held);
    if (M.on && !M.tr_on && M.page == PAGE_OPTIONS)
        opt_pointer(x, y, valid, held);
    if (M.on && !M.tr_on && M.page == PAGE_PRACTICE)
        prk_pointer(x, y, valid, held);
    if (M.on && !M.tr_on && M.page == PAGE_REPLAYS)
        mr_pointer(x, y, valid, held, 0);
    if (M.on && !M.tr_on && create_flat(M.page) >= 0)
        mc_pointer(create_flat(M.page), x, y, valid, held, 0);
    if (M.on && !M.tr_on && (M.page == PAGE_CUSTOM || (M.page == PAGE_LOBBY && mcl_edit_shown())))
        mcl_pointer(x, y, valid, held, 0);
    if (M.on && !M.tr_on && quick_flat(M.page))
        mqp_pointer(x, y, valid, held);
    if (M.on && mpk_open_now())
        mpk_pointer(x, y, valid, held);
}
static float s_ptr_x, s_ptr_y;                             /* the pointer's last place (EFB pixels), for the tone */
int menu_pointer_at(float x, float y, int valid, int *keep)
{
    if (keep)   /* the Garage's pages, and the way into them and out */
        *keep = (M.on && (in_garage(M.page) || (M.tr_on && in_garage(M.tr_to)) || M.page == PAGE_OPTIONS
                          || (M.tr_on && M.tr_to == PAGE_OPTIONS) || M.page == PAGE_PRACTICE
                          || (M.tr_on && M.tr_to == PAGE_PRACTICE) || M.page == PAGE_REPLAYS
                          || (M.tr_on && M.tr_to == PAGE_REPLAYS) || M.page == PAGE_CUSTOM
                          || (M.tr_on && M.tr_to == PAGE_CUSTOM) || create_flat(M.page) >= 0
                          || quick_flat(M.page) || (M.tr_on && quick_flat(M.tr_to))
                          || (M.tr_on && create_flat(M.tr_to) >= 0) || race_pick_open()
                          || (M.page == PAGE_LOBBY && (mo_sheet_now() || mcl_edit_shown())))) || mpz_open_now();
    s_look = 0;
    s_np_over = 0;
    s_ptr_x = x, s_ptr_y = y;
    if (mpz_open_now())                                    /* the pause menu over a race (menu_pause.c): the menu is off */
        return mpz_pointer_at(x, y, valid, &s_look);
    if (s_drive_drawn && mpz_drive_hits()) {               /* the C-stick's rewind standing: its timeline and hints */
        const int it = mpz_drive_pointer_at(x, y, valid, &s_look);
        if (it >= 0 || !M.on)
            return it;
    }
    const int hint = valid ? menu_gx_hit(x, y, NULL, NULL) : 0;   /* the hint row's (menu_online.c mo_hint_row) */
    if (mo_hint_owns(hint) && (M.on ? !M.tr_on && M.pending_to < 0 && mcf_asking() < 0 && !mpk_open_now() : ml_watch_shown()))
        return s_look = 1, hint;
    if (!M.on && mrb_shown())                              /* a replay's bar over its race: no screen takes the pointer */
        return mrb_pointer_at(x, y, valid, &s_look);       /* (keep 0: it hides at rest, as over any race) */
    if (!M.on || !valid || M.tr_on || M.pending_to >= 0)
        return -1;
    if (mcf_asking() >= 0)                                 /* a question open: its choices, or off it (a click there: NO) */
        return mcf_pointer_at(x, y, valid, &s_look);
    if (mpk_open_now() && mui_bars_pointer_at(x, y, &s_look))
        return -1;                                         /* the picker's list's scroll bar */
    if (mpk_open_now())                                    /* the demo picker: its parts, or off it (a click there closes it) */
        return mpk_pointer_at(x, y, valid, &s_look);
    if (ms_covers(x, y))
        return -1;                                         /* Social's panel over the page: its own (menu_social.c) */
    if (mui_bars_pointer_at(x, y, &s_look))
        return -1;                                         /* a list's scroll bar: no row under it (menu_ui.h mui_bar) */
    if (M.page == PAGE_GARAGE) {
        const int it = gui_pointer_at(x, y, &s_look);
        return it;
    }
    if (M.page == PAGE_OPTIONS)
        return opt_pointer_at(x, y, &s_look);
    if (M.page == PAGE_PRACTICE)
        return prk_pointer_at(x, y, &s_look);
    if (M.page == PAGE_REPLAYS)
        return mr_pointer_at(x, y, &s_look);
    if (M.page == PAGE_CUSTOM || (M.page == PAGE_LOBBY && mcl_edit_shown()))
        return mcl_pointer_at(x, y, &s_look);
    if (quick_flat(M.page))
        return mqp_pointer_at(x, y, &s_look);
    if (create_flat(M.page) >= 0)
        return mc_pointer_at(create_flat(M.page), x, y, &s_look);
    if (race_pick_open()) {                                /* RACE's machine picker: its parts (as Practice's sheet) */
        const int id = menu_gx_hit(x, y, NULL, NULL);
        s_look = id >= RACE_PICK_HITS && id < RACE_PICK_HITS + MPICK_SHEET_HITS;
        return s_look ? id : -1;
    }
    if (M.page == PAGE_TITLE)
        return 0;                                          /* the title: a click anywhere starts */
    if (M.page == PAGE_DRIVE)
        return -1;                                         /* driving: the race's */
    if (chat_page(M.page) && ms_pointer_over(x, y)) {     /* closed Social's mark and feed (menu_social.c): its click */
        s_look = 1;
        return -1;
    }
    const int id = menu_gx_hit(x, y, NULL, NULL) - HIT_ROW0;
    if (M.page == PAGE_MAIN && id + HIT_ROW0 == HIT_CLASSIC) {   /* Classic: it takes the focus on hover */
        s_look = 1;
        return ITEM_CLASSIC;
    }
    if (M.page == PAGE_MAIN && id + HIT_ROW0 == HIT_STATS) {   /* the Stats control */
        s_look = 1;
        return ITEM_STATS;
    }
    if (M.page == PAGE_MAIN && id == ITEM_PLAYING) {       /* Now playing (menu_nowplaying.c): it tones itself */
        s_look = s_np_over = 1;
        return id;
    }
    if (M.page == PAGE_MAIN && (id == HINT_DRIVE || id == HINT_PICKER || id == HINT_COURSE)) {   /* the X, Y, D-pad hints */
        s_look = 1;
        return id;
    }
    if (M.page == PAGE_LOBBY && mo_sheet_now()) {          /* the machine choice's sheet: its parts (as RACE's sheet) */
        s_look = mo_sheet_item(id + HIT_ROW0);
        return s_look ? id + HIT_ROW0 : -1;
    }
    if (M.page == PAGE_LOBBY && mo_lobby_extra(id + HIT_ROW0)) {   /* a custom lobby's Kick, a team (menu_online.c) */
        s_look = 1;
        return id + HIT_ROW0;
    }
    if (M.page == PAGE_LOBBY) {                            /* the lobby's votes and toggles (menu_online.c) */
        const int row = id >= 0 && id / 8 == PAGE_LOBBY ? id % 8 : -1;
        if (!mo_lobby_pointer(row))
            return -1;
        s_look = 1;
        return row;
    }
    if (id < 0 || id / 8 != M.page || id % 8 >= s_pages[M.page].rows)
        return -1;
    s_look = 1;
    return id % 8;
}

/* ---- the pointer's hover (menu.h menu_hover; README.md "The pointer's hover"): the item it moved onto takes the
 * page's focus at the next update, as the pad's Up and Down would give it; an item with no focus of its own is toned
 * (its box one tone up) ---- */
static int s_hover_ask = -1;                               /* the item the pointer moved onto (the next update's) */
static int s_tone_item = -1;                               /* the item toned now (-1 none) */
static float s_tone, s_tone_q[4][2], s_tone_r, s_tone_clip[4];   /* the tone's share (eased in and out), its last shape */
static double s_tone_t = -1;
/* the item under the pointer has a focus of its own on the page shown (menu_pointer_at's item) */
static int hover_focusable(int item)
{
    if (mo_hint_owns(item))
        return 0;                                          /* (a hint: toned) */
    if (M.page == PAGE_MAIN && (item == ITEM_PLAYING || item == ITEM_CLASSIC))
        return 1;                                          /* (Now playing tones its own plate; Classic is focused) */
    if (mcf_asking() >= 0)
        return mcf_focusable(item);
    if (mpk_open_now())
        return mpk_hover(item, 0);
    if (race_pick_open())
        return mpick_sheet_hover(&s_race_pick, item, 0, M.now);
    switch (M.page) {
    case PAGE_GARAGE: return gui_hover(item, 0, M.now);
    case PAGE_OPTIONS: return opt_hover(item, 0);
    case PAGE_PRACTICE: return prk_hover(item, 0);
    case PAGE_REPLAYS: return mr_hover(item, 0);
    case PAGE_MODS:
    case PAGE_BALANCE: return mc_hover(create_flat(M.page), item, 0);
    case PAGE_CUSTOM: return mcl_hover(item, 0);
    case PAGE_QUICK: return mqp_hover(item, 0);
    case PAGE_TITLE: return 1;                             /* (the whole picture: no box to tone) */
    case PAGE_LOBBY: return mcl_edit_shown() ? mcl_hover(item, 0) : mo_sheet_now() ? mo_sheet_hover(item, 0) : 1;   /* (its cards and toggles all take the focus) */
    default: return item >= 0 && item < s_pages[M.page].rows;
    }
}
void menu_hover(int item, int moved, int shown)
{
    mo_hint_hover(!M.on && shown ? item : -1);             /* (the watch's hint row tones its own: no draw_tone there) */
    if (mpz_open_now()) {                                  /* the pause menu: the row the pointer moves onto takes the focus */
        if (moved && item >= 0)
            mpz_hover(item);
        s_tone_item = -1;
        return;
    }
    mpz_drive_hover(item, shown && s_drive_drawn);         /* the C-stick's rewind standing: its part's tone */
    if (s_drive_drawn && mpz_drive_owns(item)) {
        s_tone_item = -1;
        return;
    }
    if (!M.on) {
        mrb_hover(item, shown);                            /* a replay's bar: the part under a pointer that shows */
        return;
    }
    if (moved && item >= 0)
        s_hover_ask = item;
    s_tone_item = shown && item >= 0 && s_look == 1 && !hover_focusable(item) ? item : -1;
}
/* the next update's share (menu_update, before the clicks): the focus to the item the pointer moved onto */
static void hover_take(void)
{
    const int it = s_hover_ask;
    s_hover_ask = -1;
    if (it < 0 || M.tr_on || M.pending_to >= 0 || mcf_asking() >= 0 || mo_hint_owns(it))
        return;                                            /* (a question moves its own plate: mcf_pointer_at) */
    if (mpk_open_now())
        mpk_hover(it, 1);
    else if (M.page == PAGE_GARAGE)
        gui_hover(it, 1, M.now);
    else if (M.page == PAGE_OPTIONS)
        opt_hover(it, 1);
    else if (M.page == PAGE_PRACTICE)
        prk_hover(it, 1);
    else if (M.page == PAGE_REPLAYS)
        mr_hover(it, 1);
    else if (M.page == PAGE_CUSTOM || (M.page == PAGE_LOBBY && mcl_edit_shown()))
        mcl_hover(it, 1);
    else if (quick_flat(M.page))
        mqp_hover(it, 1);
    else if (create_flat(M.page) >= 0)
        mc_hover(create_flat(M.page), it, 1);
    else if (race_pick_open())
        mpick_sheet_hover(&s_race_pick, it, 1, M.now);
    else if (M.page == PAGE_LOBBY && mo_sheet_now())
        mo_sheet_hover(it, 1);
    else if (M.page == PAGE_LOBBY)
        mo_lobby_hover(it);
    else if (M.page == PAGE_MAIN && it == ITEM_CLASSIC)
        classic_focus(1);
    else if (M.page != PAGE_TITLE && M.page != PAGE_DRIVE && it < s_pages[M.page].rows) {
        if (M.page == PAGE_MAIN)
            classic_focus(0);                              /* (onto a row: the rows' focus again) */
        if (it != M.hover[M.page])
            set_hover(M.page, it, 1);
    }
}
/* the tone over the toned item (flat, last): white over the shape it shows (menu_gx_hit_shape: the look its page gave
 * the region, a leaning plate leaning with it, else the region's own quad), in Direction D's Quick 120 ms with its
 * EaseOut, out the same way from the shape it had. Round corners only where the item is round: its look's radius;
 * a region with none, D's 6 when it stands upright (a chip, a hint, a key), sharp when it leans (a plate) */
static void draw_tone(void)
{
    const double dt = s_tone_t < 0 ? 0 : M.now - s_tone_t;
    s_tone_t = M.now;
    int on = 0;
    if (s_tone_item >= 0 && !M.tr_on && M.pending_to < 0) {
        float q[4][2], r, clip[4];
        if (menu_gx_hit_shape(s_ptr_x, s_ptr_y, q, &r, clip) > 0) {   /* (the region under the pointer, as menu_pointer_at read it) */
            on = 1, memcpy(s_tone_q, q, sizeof q), memcpy(s_tone_clip, clip, sizeof clip);
            const int upright = (fabsf(q[0][0] - q[3][0]) < 0.5f && fabsf(q[1][0] - q[2][0]) < 0.5f
                                 && fabsf(q[0][1] - q[1][1]) < 0.5f && fabsf(q[2][1] - q[3][1]) < 0.5f)
                             || (fabsf(q[0][0] - q[1][0]) < 0.5f && fabsf(q[2][0] - q[3][0]) < 0.5f
                                 && fabsf(q[0][1] - q[3][1]) < 0.5f && fabsf(q[1][1] - q[2][1]) < 0.5f);
            s_tone_r = r >= 0 ? r : upright ? 6.0f * (float)menu_gx_efb_height() / 1080.0f : 0;   /* (D's 6: rows, chips, buttons) */
        }
    }
    const float step = opt_reduced() ? 1.0f : (float)(dt / 0.12);
    s_tone = on ? fminf(1.0f, s_tone + step) : fmaxf(0.0f, s_tone - step);
    if (!(s_tone > 0.002f) || menu_gx_mask_pass)
        return;
    if (s_nq)
        flush();
    menu_gx_2d();
    const float k = ease_d(s_tone);
    menu_gx_clip_push(s_tone_clip[0], s_tone_clip[1], s_tone_clip[2], s_tone_clip[3]);   /* (the region's own scissor) */
    menu_gx_quad_round((const float (*)[2])s_tone_q, s_tone_r, 0xFFFFFF00u | (uint32_t)(60.0f * k + 0.5f));
    menu_gx_clip_pop();
    menu_gx_3d();
}

/* ---- the main page's logo (README.md "The main page's logo"): the game's own F-ZERO GX logo from the disc in the
 * PICONET wordmark's place (its right end where the word's right end was, its middle on the word's line), with its
 * motion. main.logo: its width (the title's units: the wordmark's own size and scale), and 0 standing turned in 3D as
 * the word stood, or 1 flat to the view as the game draws it, the size of the turned one's middle. ---- */
static float s_logo[2] = {2.2f, 0};
static void main_logo(const mtx34 *t)
{
    if (s_nq)
        flush();
    if (menu_gx_mask_pass)
        return;                                            /* (its own surround is its backing, as on the title) */
    const float w = s_logo[0], h = w * (128.0f / 584.0f);
    load(t);                                               /* the title's space: x right, y up, z toward the camera */
    if (s_logo[1] < 0.5f) {
        title_art_logo_rect(-w, 0.5f * h, 0, -0.5f * h, 1);
        return;
    }
    const float c[3] = {-0.5f * w, 0, 0}, top[3] = {-0.5f * w, 0.5f * h, 0}, bot[3] = {-0.5f * w, -0.5f * h, 0};
    float sc[2], st[2], sb[2];
    if (!menu_gx_to_screen(c, sc) || !menu_gx_to_screen(top, st) || !menu_gx_to_screen(bot, sb))
        return;
    /* its true shape in menu_gx_2d's pixels, which lie over the whole picture: a pixel across is (W / H) / aspect of one
     * down (the turned logo, in the 3D space, has it already) */
    const float px = (float)menu_gx_efb_width() / (float)menu_gx_efb_height() / (M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f);
    const float hp = sqrtf((st[0] - sb[0]) * (st[0] - sb[0]) + (st[1] - sb[1]) * (st[1] - sb[1])), wp = hp * (584.0f / 128.0f) * px;
    menu_gx_2d();
    title_art_logo_rect(sc[0] - 0.5f * wp, sc[1] - 0.5f * hp, sc[0] + 0.5f * wp, sc[1] + 0.5f * hp, 1);
    menu_gx_3d();
}

static void draw_page(int pg, const anchor_state *an)
{
    page_motion mo;
    motion(pg, &mo);
    if (!mo.shown || s_pages[pg].rows == 0)
        return;                                            /* (the title view's words: draw_title) */
    if (PICK_PAGE(pg) && s_race_pick.open)
        return;                                            /* (the machine picker stands in the rows' place) */
    const page_t *p = &s_pages[pg];
    mt_push(s_page_key[pg], MT_PAGE, NULL, 0, 0);
    mtx34 menu;
    object_frame(pg, p->menu_at, p->menu_yaw, p->menu_scale, &menu);
    rows_fit_apply(pg, &menu);
    float py, pw, amt[ROWS_MAX];
    hover_now(pg, &py, &pw, amt);
    const float side = pg == PAGE_MAIN ? classic_amt() : 0;   /* (Classic's focus: the rows' plate and word out) */
    for (int i = 0; i < p->rows; i++)
        amt[i] *= 1 - side;
    const float pr = (M.press_page == pg) ? spring((float)((M.now - M.press_t0) / T_PRESS)) : 1.0f;
    /* the plate: under the menu itself (not a row), slid to the hovered row's z, stretched to its words. While the
     * anchor stands in for this page's chosen word, the plate is with the word: held in the camera's frame like it
     * (the page itself stands in its own camera's frame and swings in with the orbit around them) */
    if (mo.plate_there) {
        mtx34 m = menu;
        const int fixed = an->on && pg == an->parent;      /* held before the camera with the anchor (load's s_held) */
        if (fixed) {
            m34_translate(&m, p->menu_at[0], p->menu_at[1], p->menu_at[2]);
            then_rot(&m, 'y', p->menu_yaw);
            then_rot(&m, 'x', -90);
            then_scale(&m, p->menu_scale);
            rows_fit_apply(pg, &m);
        }
        then_translate(&m, 0, -0.22f, py);
        then_rot(&m, 'z', MT.fold_deg * mo.plate_fold);
        then_scale(&m, pr);
        const float h = p->plate_h, d = h * PLATE_LEAN;
        const float pts[4][2] = {{-d / 2, -h / 2}, {pw - d / 2, -h / 2}, {pw + d / 2, h / 2}, {d / 2, h / 2}};
        s_held = fixed;
        if (side < 0.998f)
            filled(&m, pts, 4, -0.04f, MT.plate_soft, with_alpha(TC(MENU_ACCENT), 1 - side));
        s_held = 0;
    }
    for (int i = 0; i < p->rows; i++) {
        if (!mo.there[i] || (an->on && pg == an->parent && i == an->row))
            continue;                                      /* gone, or the anchor stands in for it */
        mtx34 row = menu;
        then_translate(&row, 0, 0, row_z(p, i));
        then_rot(&row, 'z', MT.fold_deg * mo.fold[i]);
        {   /* the row's box for the pointer: the plate's shape as it stands on this row (the hovered row's plate: as wide
             * as its words and its pad, plate_h high, leaning), the same focused or not; the words' own regions over it */
            mtx34 b = menu;
            then_translate(&b, 0, -0.22f, row_z(p, i));
            then_rot(&b, 'z', MT.fold_deg * mo.fold[i]);
            const float h = p->plate_h, d = h * PLATE_LEAN, bw = word_width(p, i) + p->plate_extra, y = -0.04f;
            const float q[4][3] = {{-d / 2, y, -h / 2}, {bw - d / 2, y, -h / 2}, {bw + d / 2, y, h / 2}, {d / 2, y, h / 2}};
            if (s_nq)
                flush();
            load(&b);
            menu_gx_hit_quad(HIT_ROW(pg, i), q);
        }
        const float sc = (IDLE_SCALE + (1 - IDLE_SCALE) * amt[i]) * (M.press_page == pg && M.press_row == i ? pr : 1.0f);
        mtx34 w = row;
        then_translate(&w, p->word_u, -0.27f, p->word_dz);
        then_scale(&w, sc);
        then_rot(&w, 'x', 90);
        const int dim = (pg == PAGE_ONLINE && mo_online_dim(i)) ||
                        (pg == PAGE_TIMEATTACK && mta_row_dim(i)) || (pg == PAGE_GRANDPRIX && mgp_row_dim(i)) ||
                        (pg == PAGE_SOLO && solo_id(i) == SOLO_STORY);   /* (STORY: not built) */
        text(&w, MENU_DISPLAY, p->row[i].word, p->word_size, 1.04f, LEAN, 0,
             mix_rgba(TC(dim ? MENU_OFF : p->word_idle), TC(MENU_BLACK), amt[i]));
        hit_text(HIT_ROW(pg, i), MENU_DISPLAY, p->row[i].word, p->word_size, 1.04f, LEAN);
        mt_node(row_key(pg, i), MT_ROW, p->row[i].word, HIT_ROW(pg, i),
                MT_IF(i == M.hover[pg] && pg == tree_page() && !(pg == PAGE_MAIN && s_classic.on), MT_FOCUSED) |
                    MT_IF(dim, MT_DISABLED),
                p->row[i].desc && p->row[i].desc[0] ? p->row[i].desc : NULL);
        if (p->row[i].desc) {
            mtx34 d = row;
            then_translate(&d, p->desc_u, -0.27f, p->desc_dz);
            then_rot(&d, 'x', 90);
            /* (a row's line is what it says, over a race that may be bright: pure white on every page, as the house's
             * text, the words' black edge under them; until 2026-11-18 only the online pages', the others' grey was
             * hard to read over a bright course) */
            text(&d, MENU_UI, p->row[i].desc, p->desc_size, 1.0f, 0, 0, mix_rgba(TC(dim ? MENU_OFF : MENU_WHITE), TC(MENU_BLACK), amt[i]));
            if (p->row[i].desc[0])
                hit_text(HIT_ROW(pg, i), MENU_UI, p->row[i].desc, p->desc_size, 1.0f, 0);
        }
    }
    if (mo.title_there && p->title) {
        /* its height kept as a share of the picture's at any shape: the lens fixes the width seen, so a narrower
         * picture sees more above and below and the title would sink toward the machine (title_at is 16:9's) */
        const float at[3] = {p->title_at[0], p->title_at[1] * (16.0f / 9.0f) / M.aspect, p->title_at[2]};
        mtx34 t;
        object_frame(pg, at, p->title_yaw, p->title_scale, &t);
        then_translate(&t, mo.title_x, 0, 0);
        then_rot(&t, 'x', 90);
        if (pg == PAGE_MAIN && title_art_logo())
            main_logo(&t);                                 /* the game's own logo (README.md "The main page's logo") */
        else
            text(&t, MENU_DISPLAY, p->title, p->title_size, 1.02f, LEAN, 1, TC(MENU_WHITE));
    }
    mt_pop();
}

/* the Garage's stations' share: 0 .. 1 on the way in (as the rows open once the sweep lands), 1 .. 0 on the way out */
static float garage_appear(void)
{
    if (!M.tr_on)
        return M.page == PAGE_GARAGE ? 1.0f : 0.0f;
    const float t = (float)(M.now - M.tr_t0);
    if (M.tr_to == PAGE_GARAGE)
        return ease_d((t - tr_delay() - T_OPEN_AT) / T_OPEN);
    if (M.tr_from == PAGE_GARAGE)
        return 1 - ease_d(t / T_SHUT);
    return 0;
}

/* Practice's share, as Options' */
static float practice_appear(void)
{
    if (!M.tr_on)
        return M.page == PAGE_PRACTICE ? 1.0f : 0.0f;
    const float t = (float)(M.now - M.tr_t0);
    if (M.tr_to == PAGE_PRACTICE)
        return ease_d((t - tr_delay() - T_OPEN_AT) / T_OPEN);
    if (M.tr_from == PAGE_PRACTICE)
        return 1 - ease_d(t / T_SHUT);
    return 0;
}
/* Options' share, as the stations' */
static float options_appear(void)
{
    if (!M.tr_on)
        return M.page == PAGE_OPTIONS ? 1.0f : 0.0f;
    const float t = (float)(M.now - M.tr_t0);
    if (M.tr_to == PAGE_OPTIONS)
        return ease_d((t - tr_delay() - T_OPEN_AT) / T_OPEN);
    if (M.tr_from == PAGE_OPTIONS)
        return 1 - ease_d(t / T_SHUT);
    return 0;
}

/* Custom lobbies' share, as Options' */
static float custom_appear(void)
{
    if (!M.tr_on)
        return M.page == PAGE_CUSTOM ? 1.0f : 0.0f;
    const float t = (float)(M.now - M.tr_t0);
    if (M.tr_to == PAGE_CUSTOM)
        return ease_d((t - tr_delay() - T_OPEN_AT) / T_OPEN);
    if (M.tr_from == PAGE_CUSTOM)
        return 1 - ease_d(t / T_SHUT);
    return 0;
}
/* Quick Play's flat page's share, as Custom's */
static float quick_appear(void)
{
    if (!M.tr_on)
        return M.page == PAGE_QUICK ? 1.0f : 0.0f;
    const float t = (float)(M.now - M.tr_t0);
    if (M.tr_to == PAGE_QUICK)
        return ease_d((t - tr_delay() - T_OPEN_AT) / T_OPEN);
    if (M.tr_from == PAGE_QUICK)
        return 1 - ease_d(t / T_SHUT);
    return 0;
}
/* Replays' share, as Options' */
static float replays_appear(void)
{
    if (!M.tr_on && M.page == PAGE_REPLAYS && s_wb.page == PAGE_REPLAYS && (s_wb.held || s_wb.appear_t0 >= 0))
        return s_wb.held ? 0.0f : ease_d((float)(M.now - s_wb.appear_t0) / T_OPEN);   /* (after a replay's way back: its appear) */
    if (!M.tr_on)
        return M.page == PAGE_REPLAYS ? 1.0f : 0.0f;
    const float t = (float)(M.now - M.tr_t0);
    if (M.tr_to == PAGE_REPLAYS)
        return ease_d((t - tr_delay() - T_OPEN_AT) / T_OPEN);
    if (M.tr_from == PAGE_REPLAYS)
        return 1 - ease_d(t / T_SHUT);
    return 0;
}
/* MODS' or BALANCE's share (pg), as Options' */
static float create_appear(int pg)
{
    if (!M.tr_on)
        return M.page == pg ? 1.0f : 0.0f;
    const float t = (float)(M.now - M.tr_t0);
    if (M.tr_to == pg)
        return ease_d((t - tr_delay() - T_OPEN_AT) / T_OPEN);
    if (M.tr_from == pg)
        return 1 - ease_d(t / T_SHUT);
    return 0;
}

/* ---- the title view's words (README.md "The title screen"): the logo and PRESS START, fixed to the view ---- */
/* the matrix of a word at a place of the picture (x -1 left .. 1 right, y 0 top .. 1 bottom), before the camera itself at
 * a fixed depth with the lens's shift undone (drawn held: load's s_held), and its size for capitals `cap` pixels tall
 * in a 1080-line picture */
static float title_place(int face, float x, float y, float cap, mtx34 *o)
{
    const float a = M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f, D = 2.5f, tn = TAN_HALF_HFOV;
    m34_translate(o, (x + 2.0f * M.shift_now) * D * tn, (1.0f - 2.0f * y) * D * tn / a, -D);
    const menu_face *f = &M.atlas.face[face];
    return cap / 540.0f * D * tn / a / (f->cap * f->em_per_size);
}
/* a line of words centred across the picture at y, scaled about its middle; plate != 0: on the leaning plate of that
 * colour (Controls/Plate's, as the hovered row's), sized to the words */
static void title_line(int face, const char *s, float y, float cap, float spacing, float shear, uint32_t rgba, float scale,
                       uint32_t plate)
{
    mtx34 m;
    const float size = title_place(face, 0, y, cap, &m) * scale;
    const float w = menu_font_width(&M.atlas.face[face], s, spacing) * text_em(face, size);
    then_translate(&m, -0.5f * w, 0, 0);
    s_held = 1;                                            /* (title_place's: before the camera itself) */
    if (plate & 0xFFu) {
        const float c = M.atlas.face[face].cap * text_em(face, size), h = 2.1f * c, pad = 1.5f * c, d = h * PLATE_LEAN;
        const float pts[4][2] = {{-0.5f * pad - 0.5f * d, -0.5f * h}, {w + 0.5f * pad - 0.5f * d, -0.5f * h},
                                 {w + 0.5f * pad + 0.5f * d, 0.5f * h}, {-0.5f * pad + 0.5f * d, 0.5f * h}};
        mtx34 pm = m;
        then_rot(&pm, 'x', -90);                           /* (filled() draws in its space's x-z plane) */
        filled(&pm, pts, 4, 0.002f * c, 0.03f * c, plate);
    }
    text(&m, face, s, size, spacing, shear, 0, rgba);
    s_held = 0;
}
static uint32_t with_alpha(uint32_t rgba, float a)
{
    const float k = clamp01(a) * (float)(rgba & 0xFFu);
    return (rgba & 0xFFFFFF00u) | (uint32_t)(k + 0.5f);
}
static void draw_title(void)
{
    if (!M.title_on || drive_side())
        return;
    const int way = title_way();
    float show = 0;
    if (!M.tr_on)
        show = M.page == PAGE_TITLE ? 1.0f : 0.0f;
    else if (way > 0)                                      /* START: the words leave as the camera sets off */
        show = 1 - ease_in((float)(M.now - M.tr_t0) / TI_LEAVE);
    else if (way < 0)                                      /* back: they come as the TV camera takes over */
        show = ease_d((fly_time() - (M.fly_s - 0.5f * TI_BACK)) / TI_BACK);
    if (!(show > 0.002f))
        return;
    if (s_nq)
        flush();
    /* the game's own title as its title module draws it (menu_titleart.c): the logo, PRESS START blinking on the game's
     * rhythm (a frame count at 60 a second: the menu's clock), the copyright lines; under PRESS START, quietly, the
     * keys that start it on a keyboard and a mouse (owner, 2026-11-15) */
    title_art_draw(show, (long)(M.now * 60.0), TI_ART, M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f);
    const float prompt_bottom = title_art_prompt_bottom(TI_ART);
    mt_push(s_page_key[PAGE_TITLE], MT_PAGE, NULL, 0, 0);
    mt_node("press_start", MT_TEXT, "PRESS START", 0, 0, NULL);   /* (the game's own art's words, or ours) */
    mt_node("keys", MT_TEXT, "Space or click", 0, 0, NULL);
    mt_pop();
    if (!title_art_prompt())                               /* a disc without the game's PRESS START: the words alone */
        title_line(MENU_DISPLAY, "PRESS START", prompt_bottom - 0.025f, 26, 1.08f, LEAN, with_alpha(TC(MENU_WHITE), show), 1, 0);
    title_line(MENU_UI, "Space or click", prompt_bottom + TI_KEYS_GAP, TI_KEYS_CAP, 1.0f, 0,
               with_alpha(TC(MENU_WHITE), show * TI_KEYS_A), 1, 0);
}

static void draw_online(void);
/* the main page's key hint (section "Driving the demo"): X Drive at the bottom right (the owner, 2026-11-15: at the
 * far right, so it covers nothing), in the stations' hint style and at their right-hand margin (menu_garage_ui.c
 * hint, draw_controls: the picture's width less 52), there while the main page's plate is; a click on it drives as X
 * does */
/* Stats on the bottom line: the stat pack every offline race runs on, its name on a dark plate with the label before
 * it. On the main page it is the control (keys 1: L R, or a click; under the pointer, or for a moment after a change,
 * the line of what it is over it), in the hints' group at the right, ending at `right` (the page's seventh row, EXIT,
 * stands at the bottom left since CREATE came); on the RACE, TIME ATTACK and GRAND PRIX pages the same words as a plain value at the bottom left
 * (keys 0: no keys, no hit region). */
static void draw_stats(int keys, float cap, float a, float right)
{
    const char *pack = stats_now();
    if (!pack)
        return;
    const float y = 1030, lw = m2_tw(MENU_DISPLAY, "STATS", 30), vw = m2_tw(MENU_UI, pack, 32);
    const float kw = keys ? menu_button_glyph_width(MENU_BTN_L | MENU_BTN_R, cap) : 0;
    const float x0 = keys ? right - (lw + 18 + vw + 36 + 14 + kw) : 64;
    const float px0 = x0 + lw + 18, px1 = px0 + vw + 36;
    m2_tx(x0, y, MENU_DISPLAY, "STATS", 30, 0, TC(MENU_WHITE));
    m2_rrect(px0, y - 28, px1, y + 28, 10, 0x0C0E0CE0u);
    m2_tx(px0 + 18, y, MENU_UI, pack, 32, 0, TC(MENU_WHITE));
    mt_node("stats", keys ? MT_CHOICE : MT_TEXT, "STATS", keys ? HIT_STATS : 0, 0, pack);
    if (!keys) {
        m2_tree_rect(x0, y - 28, px1, y + 28);
        return;
    }
    const float x1 = px1 + 14 + kw;
    menu_button_glyph(MENU_BTN_L | MENU_BTN_R, px1 + 14, y, cap, a);
    m2_hit(HIT_STATS, x0 - 8, y - 34, x1 + 8, y + 34);
    m2_hit_look_rrect(HIT_STATS, px0, y - 28, px1, y + 28, 10);   /* (the tone: the pack's plate one tone up) */
    /* (its explaining line only under the pointer: never on a step, owner 2026-11-19 "get rid of" the pop-up at each switch) */
    const float la = s_tone_item == ITEM_STATS ? 1.0f : 0.0f;
    if (la > 0.002f) {
        const char *line = "The machines' stats in every race offline. Online, each lobby has its own.";
        /* (over the control, from its left edge; kept inside the hints' right-hand margin when the control is short) */
        const float tw = m2_tw(MENU_UI, line, 28), lx = fminf(x0, s_stats_margin - (tw + 28));
        m2_rrect(lx - 8, y - 96, lx + tw + 28, y - 44, 10, with_alpha(0x0C0E0CE0u, la));
        m2_tx(lx + 10, y - 70, MENU_UI, line, 28, 0, with_alpha(TC(MENU_WHITE), la));
    }
}
/* the RACE, TIME ATTACK and GRAND PRIX pages': the pack their race runs on (the main page's Stats), a plain value in
 * the same place */
static void draw_race_stats(int pg)
{
    page_motion mo;
    motion(pg, &mo);
    if (!mo.shown || !mo.plate_there || s_race_pick.open || mcf_shown(M.now) || mpk_shown(M.now))
        return;
    const float a = 1 - mo.plate_fold;
    if (!(a > 0.002f))
        return;
    if (s_nq)
        flush();
    m2_frame(M.aspect, M.picture_width);
    m2_group(0, 1, a);
    mt_push(s_page_key[pg], MT_PAGE, NULL, 0, 0);
    draw_stats(0, 0, a, 0);
    mt_pop();
    menu_gx_3d();
}
/* Classic (section "Classic" above): under the logo, its right edge a little in from the logo's */
static void draw_classic(float W)
{
    const float k = classic_amt(), size = 34, h = 52, pad = 22;
    const char *word = "CLASSIC";
    const float pw = m2_tw(MENU_DISPLAY, word, size) + 2 * pad, x = W - 92 - pw, y = 300;
    if (k > 0.002f)
        m2_plate(x, y, pw, h, with_alpha(TC(MENU_ACCENT), k));
    m2_tx(x + pad, y, MENU_DISPLAY, word, size, 0, mix_rgba(TC(s_pages[PAGE_MAIN].word_idle), TC(MENU_BLACK), k));
    m2_hit(HIT_CLASSIC, x - 12, y - h / 2 - 6, x + pw + 12, y + h / 2 + 6);
    m2_hit_look_plate(HIT_CLASSIC, x, y, pw, h);
    if (MT_ON) {
        mt_node_("classic", MT_BUTTON, word, HIT_CLASSIC, MT_IF(s_classic.on, MT_FOCUSED), NULL);
        m2_tree_rect(x - 12, y - h / 2 - 6, x + pw + 12, y + h / 2 + 6);
    }
    if (k > 0.002f)
        m2_tx(x + pw - 6, y + 54, MENU_UI, "The game as it shipped.", 26, 1, with_alpha(TC(MENU_WHITE), k));
}
static void draw_main_hints(void)
{
    page_motion mo;
    motion(PAGE_MAIN, &mo);
    if (!mo.shown || !mo.plate_there || mcf_shown(M.now) || mpk_shown(M.now))
        return;                                            /* (a question and the picker show their own control line) */
    const float a = 1 - mo.plate_fold;
    if (!(a > 0.002f))
        return;
    if (s_nq)
        flush();
    const float W = m2_frame(M.aspect, M.picture_width);
    m2_group(0, 1, a);
    mui_frame(M.aspect, M.picture_width);                  /* (the glyph's frame: menu_glyph.h) */
    mt_push(s_page_key[PAGE_MAIN], MT_PAGE, NULL, 0, 0);   /* (its container again: the rows said it first) */
    /* right to left: X Drive (when the program lets the seat be driven), then Y Course & Music (the demo picker), then
     * the D-pad's Course (section "The D-pad's course": a pad's only, the keyboard having no course keys) */
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);   /* (the glyph by its word) */
    float x = W - 52;
    static const struct { unsigned action; const char *word; int row; } hints[3] = {
        {MENU_BTN_X, "Drive", HINT_DRIVE}, {MENU_BTN_Y, "Course & Music", HINT_PICKER},
        {MENU_BTN_LEFT | MENU_BTN_RIGHT, "Course", HINT_COURSE}};
    for (int i = 0; i < 3; i++) {
        if ((i == 0 && !menu_drive_ok) || (i >= 1 && !menu_demo_chosen) || (i == 2 && menu_glyphs_keyboard()) ||
            !menu_pad_hint(PO_MENU, hints[i].action))   /* (a hint offers what the page takes now: app_padowner.c) */
            continue;
        /* (X taken, waiting for the course switch: the word on the chosen item's green plate says the drive comes) */
        const int waiting = i == 0 && M.drive_wait;
        const char *word = waiting ? "Drive once the course is in" : hints[i].word;
        const unsigned glyph = menu_hint_glyph(hints[i].action);   /* (a chat style's pointer: the click, menu.h) */
        const float h = 52, y = 1030, ww = m2_tw(MENU_UI, word, 30), kw = menu_button_glyph_width(glyph, cap);
        const float x0 = x - (kw + gap + ww);
        if (waiting)
            m2_plate(x0 + kw + gap - 10, y, ww + 22, 44, TC(MENU_ACCENT));
        menu_button_glyph(glyph, x0, y, cap, a);
        m2_tx(x0 + kw + gap, y, MENU_UI, word, 30, 0, waiting ? TC(MENU_BLACK) : TC(MENU_WHITE));
        m2_hit(HIT_ROW(PAGE_MAIN, hints[i].row), x0 - 6, y - h / 2 - 6, x0 + kw + gap + ww + 6, y + h / 2 + 6);
        if (MT_ON) {
            mt_node_(i == 0 ? "drive" : i == 1 ? "course_music" : "course", MT_BUTTON, word, HIT_ROW(PAGE_MAIN, hints[i].row),
                    MT_IF(waiting, MT_BUSY), menu_glyph_said(glyph));
            m2_tree_rect(x0 - 6, y - h / 2 - 6, x0 + kw + gap + ww + 6, y + h / 2 + 6);
        }
        x = x0 - 34;
    }
    s_stats_margin = W - 52;
    draw_stats(1, cap, a, x);   /* (left of the hints, their gap kept) */
    draw_classic(W);
    mt_pop();
    menu_gx_3d();
}

__attribute__((weak)) double app_sceneload_pages(void);
static void draw_menu_pages(float fade);
/* a scene load's way out: the pages fade with it (app_sceneload_pages), gone from the void on */
static void draw_menu(void)
{
    const float fade = app_sceneload_pages ? (float)app_sceneload_pages() : 1.0f;
    if (!(fade > 0.002f))
        return;
    s_pages_fade = fade;
    draw_menu_pages(fade);
    s_pages_fade = 1;
}
static void draw_menu_pages(float fade)
{
    draw_title();
    anchor_state an;
    anchor_now(&an);
    for (int pg = 0; pg < PAGES; pg++)
        if (pg != PAGE_GARAGE)
            draw_page(pg, &an);
    const float ga = garage_appear() * fade;
    if (ga > 0) {
        if (s_nq)
            flush();
        mt_push(s_page_key[PAGE_GARAGE], MT_PAGE, NULL, 0, 0);
        gui_draw(M.now, ga, &M.cam_now, M.shift_now, M.aspect, M.picture_width, M.room_depth);
        mo_draw_strip(M.now, ga, M.aspect, M.picture_width, 0);   /* (in a lobby: how it is going, menu_online.c) */
        mt_pop();
        menu_gx_3d();                                      /* the pages' space again */
    }
    const float oa = options_appear() * fade;
    if (oa > 0) {
        if (s_nq)
            flush();
        mt_push(s_page_key[PAGE_OPTIONS], MT_PAGE, NULL, 0, 0);
        opt_draw(M.now, oa, !M.tr_on, M.aspect, M.picture_width);
        mt_pop();   /* its OPTIONS at rest only: draw_anchor glides it till then */
        menu_gx_3d();
    }
    const float pa = practice_appear() * fade;
    if (pa > 0) {
        if (s_nq)
            flush();
        mt_push(s_page_key[PAGE_PRACTICE], MT_PAGE, NULL, 0, 0);
        prk_draw(M.now, pa, !M.tr_on, M.aspect, M.picture_width);
        mt_pop();   /* its PRACTICE at rest only, as Options' */
        menu_gx_3d();
    }
    const float ra = replays_appear() * fade;
    if (ra > 0) {
        if (s_nq)
            flush();
        mt_push(s_page_key[PAGE_REPLAYS], MT_PAGE, NULL, 0, 0);
        mr_draw(M.now, ra, !M.tr_on, M.aspect, M.picture_width);
        mt_pop();   /* its REPLAYS at rest only, as Options' */
        menu_gx_3d();
    }
    for (int pg = PAGE_MODS; pg <= PAGE_BALANCE; pg++) {   /* MODS, BALANCE (menu_create.c) */
        const float ca = create_appear(pg) * fade;
        if (ca > 0) {
            if (s_nq)
                flush();
            mt_push(s_page_key[pg], MT_PAGE, NULL, 0, 0);
            mc_draw(create_flat(pg), M.now, ca, !M.tr_on, M.aspect, M.picture_width);
            mt_pop();
            menu_gx_3d();
        }
    }
    const float ca = custom_appear() * fade;
    if (ca > 0) {
        if (s_nq)
            flush();
        mt_push(s_page_key[PAGE_CUSTOM], MT_PAGE, NULL, 0, 0);
        mcl_draw(M.now, ca, !M.tr_on, M.aspect, M.picture_width);
        mt_pop();   /* its CUSTOM LOBBIES at rest only, as Options' */
        menu_gx_3d();
    }
    const float qa = quick_appear();
    if (qa > 0) {
        if (s_nq)
            flush();
        mt_push(s_page_key[PAGE_QUICK], MT_PAGE, NULL, 0, 0);
        mqp_draw(M.now, qa, !M.tr_on, !M.tr_on || !an.on, M.aspect, M.picture_width);
        mt_pop();   /* its QUICK PLAY where no anchor
                                                                                        * glides into it (menu_quick.c) */
        menu_gx_3d();
    }
    if (an.on)
        draw_anchor(&an);
    draw_main_hints();
    draw_race_stats(PAGE_RACE);
    draw_race_stats(PAGE_TIMEATTACK);
    draw_race_stats(PAGE_GRANDPRIX);
    if (mpk_shown(M.now)) {                                /* the demo picker (menu_picker.c): flat, over the page */
        if (s_nq)
            flush();
        const int paged = MT_ON && strcmp(mpk_tree_key(), "courses") == 0;
        if (MT_ON) {   /* (Course & Music at the root; a page's course picker under its page: PAGE/courses) */
            if (paged)
                mt_push_(s_page_key[M.page], MT_PAGE, NULL, 0, 0);
            mt_push_(mpk_tree_key(), MT_DIALOG, NULL, 0, MT_OPEN);
        }
        mpk_draw(M.now, M.aspect, M.picture_width);
        if (MT_ON) {
            mt_pop_();
            if (paged)
                mt_pop_();
        }
        menu_gx_3d();
    } else
        mpk_hidden();                                      /* (its cards' memory given back once it is gone) */
    if (s_race_pick.open && (PICK_PAGE(M.page) || (M.tr_on && PICK_PAGE(M.tr_from)))) {
        if (s_nq)                                          /* RACE's machine picker: flat, over the page */
            flush();
        m2_frame(M.aspect, M.picture_width);
        mt_push(s_page_key[PICK_PAGE(M.page) ? M.page : M.tr_from], MT_PAGE, NULL, 0, 0);   /* (its page's: PAGE/machines) */
        mpick_sheet_draw(&s_race_pick, M.now, 1, 0.82f);
        mt_pop();
        menu_gx_3d();
    }
    draw_online();
    if (mcf_shown(M.now)) {                                /* a question over everything (menu_confirm.c): flat, last */
        if (s_nq)
            flush();
        mcf_draw(M.now, M.aspect, M.picture_width);
        menu_gx_3d();
    }
    draw_tone();                                           /* the pointer's tone over a hint, a tab (menu_hover) */
}

/* the lobby's page's share: 0 .. 1 on the way in (as rows open once the camera turns), 1 .. 0 on the way out */
static float lobby_appear(void)
{
    if (!M.tr_on)
        return M.page == PAGE_LOBBY ? 1.0f : 0.0f;
    const float t = (float)(M.now - M.tr_t0);
    if (M.tr_to == PAGE_LOBBY)
        return ease_d((t - tr_delay() - T_OPEN_AT) / (T_OPEN * 2.5f));
    if (M.tr_from == PAGE_LOBBY)
        return 1 - ease_d(t / (T_SHUT * 1.5f));
    return 0;
}

/* a plane fixed to the view: its origin at a place of the picture (x -1 left .. 1 right, y 0 top .. 1 bottom) at depth
 * D, turned `yaw` degrees about the vertical, its units 1080ths of the picture's height at that depth (x right, y up);
 * loaded, the screen's pixels a unit returned (mui_plane's) */
float menu_view_plane_local(float x, float y, float yaw, float D, const mtx34 *local)
{
    const float a = M.aspect > 0.5f ? M.aspect : 16.0f / 9.0f, tn = TAN_HALF_HFOV;
    mtx34 rel, placed;
    m34_translate(&rel, (x + 2.0f * M.shift_now) * D * tn, (1.0f - 2.0f * y) * D * tn / a, -D);
    then_rot(&rel, 'y', yaw);
    then_scale(&rel, 2.0f * D * tn / (a * 1080.0f));
    m34_mul(&placed, &rel, local);
    if (s_nq)
        flush();
    s_held = 1;                                            /* before the camera itself: in no frame, as drawn */
    const float px = load(&placed);
    s_held = 0;
    return px;
}

/* the lobby's page (menu_online.c draws, here placed), the followed racer's tag, the hints and Social */
static void draw_online(void)
{
    const float la = lobby_appear();
    if (s_nq)
        flush();
    if (la > 0.002f) {
        mt_push(s_page_key[PAGE_LOBBY], MT_PAGE, NULL, 0, 0);
        mo_lobby_hits(HIT_ROW0 + PAGE_LOBBY * 8);          /* (the votes' and the toggles' pointer regions) */
        ml_draw(la, M.aspect, M.picture_width);            /* the page C and its vote D2, flat (menu_lobby.c); the
                                                            * machine choice's hand (menu_online.c) */
        if (mo_panel_now() == 2)
            mo_draw_cards(la);
        mo_draw_sheet(la, M.aspect, M.picture_width);      /* (the machine choice's picker, flat) */
        mcl_edit_draw(M.now, la, M.aspect, M.picture_width);   /* (the host's Edit rules, flat: menu_custom.c) */
        mt_pop();
    }
    if (drive_side() && M.drive_home == PAGE_LOBBY)       /* the lobby's drive's flights: the strip as the column goes */
        lobby_drive_draw(1 - la, 0);
    /* the hints of the page (Social adds its own), Social: flat, last */
    const char *const *h_lobby;
    const int n_lobby = mo_lobby_hints(&h_lobby);          /* (the vote's, the machine choice's, the lobby's) */
    static const char *const h_quick[] = {"A", "Join", "L R", "Lobbies", "B", "Back"};   /* (menu_quick.c's page) */
    static const char *const h_quick_new[] = {"A", "New lobby", "L R", "Lobbies", "B", "Back"};   /* (no lobby: A opens one) */
    static const char *const h_quick_no[] = {"L R", "Lobbies", "B", "Back"};   /* (the focused lobby takes no join: full, another version) */
    static const char *const h_online[] = {"A", "Choose", "B", "Back"};   /* (Solo's pages say the same) */
    const int pg = M.tr_on ? M.tr_to : M.page;
    /* (Solo's pages: none while their pickers or a question show their own control line) */
    const int solo_hints = solo_page(pg) && !s_race_pick.open && !mpk_shown(M.now) && !mcf_shown(M.now);
    const char *const *h = pg == PAGE_LOBBY ? h_lobby : pg == PAGE_QUICK ? (mqp_can_join() == 2 ? h_quick_new : mqp_can_join() ? h_quick : h_quick_no)
                         : pg == PAGE_ONLINE || solo_hints ? h_online : 0;
    const int nh = !h ? 0 : pg == PAGE_LOBBY ? n_lobby : pg == PAGE_QUICK && mqp_can_join() ? 3 : 2;
    const float ha = M.tr_on ? (online_page(M.tr_to) || solo_page(M.tr_to) ? ease_d((float)(M.now - M.tr_t0) / 0.4f) : 0) : 1;
    mt_push(s_page_key[pg], MT_PAGE, NULL, 0, 0);   /* (the hints are the page's; the chat box goes to the root itself) */
    ms_draw(M.now, M.aspect, M.picture_width, h, nh, ha);
    mt_pop();
    menu_gx_3d();
}

/* "Screenshot saved" (menu.h menu_screenshot_age): the screenshot key's answer, in the frame rate's plate with the accent's dot before the words, at the bottom's middle over the hints' line: no page and no race
 * HUD stands there. In over 0.2 s (D's EaseOut), there 1.6 s, out over 0.35 s; at once with Reduced motion. Not drawn
 * while a screenshot is on its way (it is never in a picture). saved_amount: how much of it shows now (0 none). */
static float notice_of_age(double age)
{
    if (age < 0 || age >= 0.2 + 1.6 + 0.35)
        return 0;
    if (opt_reduced())
        return age < 0.2 + 1.6 ? 1.0f : 0.0f;
    return age < 0.2 ? ease_d((float)(age / 0.2)) : age < 1.8 ? 1.0f : 1 - ease_in((float)((age - 1.8) / 0.35));
}
/* the notice in that plate now: "Screenshot saved", or "Music off" / "Music on" (menu.h menu_music_told: the M key, the
 * replay viewer's Music), the newer of the two when both would show; its words and its key in the driver's tree */
static const char *s_notice_words = "Screenshot saved", *s_notice_key = "screenshot_saved";
static float saved_amount(void)
{
    if (menu_tv)
        return 0;   /* (Piconet TV: no "Screenshot saved" on the stream) */
    int on_way = 0, on = 0;
    const double age = menu_screenshot_age ? menu_screenshot_age(&on_way) : -1;
    const double music = menu_music_told ? menu_music_told(&on) : -1;
    if (on_way)
        return 0;   /* (no screenshot holds a notice) */
    const float a = notice_of_age(age), b = notice_of_age(music);
    if (b > 0 && (!(a > 0) || music < age)) {
        s_notice_words = on ? "Music on" : "Music off", s_notice_key = "music_told";
        return b;
    }
    s_notice_words = "Screenshot saved", s_notice_key = "screenshot_saved";
    return a;
}
static void draw_saved(float a)
{
    if (!(a > 0.002f))
        return;
    const float W = m2_frame(M.aspect, M.picture_width);
    m2_group(0, 1, 1);
    const char *const words = s_notice_words;
    const float size = 26, tw = m2_tw(MENU_UI, words, size), pad = 18, dot = 6, gap = 12;
    const float width = pad + dot * 2 + gap + tw + pad, x0 = (W - width) / 2, y0 = 930, y1 = y0 + 52, ty = (y0 + y1) / 2;
    m2_rrect(x0, y0, x0 + width, y1, 6, with_alpha(0x171917FFu, 0.86f * a));
    m2_disc(x0 + pad + dot, ty, dot, with_alpha(TC(MENU_ACCENT), a));
    m2_tx(x0 + pad + dot * 2 + gap, ty, MENU_UI, words, size, 0, with_alpha(TC(MENU_WHITE), a));
    if (MT_ON) {   /* (the driver's tree: a root notice) */
        mt_node_(s_notice_key, MT_TEXT, words, 0, 0, NULL);
        m2_tree_rect(x0, y0, x0 + width, y1);
    }
}
/* A game mode's message over a race (menu.h menu_mode_say; protocol MODE-REFERENCE.md `say`: shown "until the next
 * say or say off"): a plate with the accent's dot at the bottom's middle, where no part of the race's HUD stands; a
 * race is raced at speed, so it is one short line, large, in the display face. A new line fades in (T_SAY), a line
 * that goes fades out with its last words kept. mode_say_frame reads the line once a frame (it says whether the plate
 * shows), draw_mode_say draws it; not under the pause menu (its own page stands there). */
#define T_SAY 0.15
static struct {
    char now[192], shown[208];
    char more[3][96]; /* the lines under the name (menu.h: after a `|` each), none while it is still to come */
    int n_more;
    int next;         /* the line names what is still to come (menu.h menu_mode_next): NEXT: before its words */
    double changed;   /* when the line last changed (s_rs_now) */
    int on;           /* a line is said now */
    float a;          /* the plate's share now */
} s_say = {.changed = -1e9};
static int mode_say_frame(double now)
{
    if (!menu_mode_say)
        return 0;
    char buf[192];
    const int on = menu_mode_say(buf, (int)sizeof buf) && buf[0] && !(buf[0] == '(' && buf[1] == '=');   /* (a wait's: mode_hold_frame) */
    const int next = on && menu_mode_next && menu_mode_next();
    if (on != s_say.on || (on && (strcmp(buf, s_say.now) != 0 || next != s_say.next))) {
        s_say.changed = now, s_say.on = on;
        if (on) {
            /* the line's mark (menu.h menu_mode_cue): its cue, and the plate shows the words after it */
            const int good = strncmp(buf, "(+)", 3) == 0, bad = strncmp(buf, "(-)", 3) == 0;
            const char *words = buf + (good || bad ? 3 : 0);
            while (*words == ' ')
                words++;
            s_say.next = next;
            snprintf(s_say.now, sizeof s_say.now, "%s", buf);
            char name[192];
            snprintf(name, sizeof name, "%s", words);
            s_say.n_more = 0;
            for (char *bar = strchr(name, '|'); bar;) {   /* the name, then a line after each `|` */
                *bar++ = 0;
                char *const end = strchr(bar, '|');
                if (!next && s_say.n_more < 3 && *bar)
                    snprintf(s_say.more[s_say.n_more++], sizeof s_say.more[0], "%.*s", end ? (int)(end - bar) : (int)strlen(bar), bar);
                bar = end;
            }
            snprintf(s_say.shown, sizeof s_say.shown, "%s%s", next ? "NEXT: " : "", name);
            if (menu_mode_cue)
                menu_mode_cue(next ? 0 : good ? 2 : bad ? 3 : 1);
        }
    }
    const double age = now - s_say.changed;
    s_say.a = (float)(s_say.on ? (age < T_SAY ? age / T_SAY : 1.0) : (age < T_SAY ? 1.0 - age / T_SAY : 0.0));
    return s_say.a > 0.002f && s_say.shown[0];
}
static void draw_mode_say(void)
{
    const float a = s_say.a;
    if (!(a > 0.002f) || !s_say.shown[0])
        return;
    const char *const words = s_say.shown;
    const float W = m2_frame(M.aspect, M.picture_width);
    m2_group(0, 1, 1);
    const float pad = 30, dot = 10, gap = 18, h = 100;   /* (the owner, 2026-12-13, twice: larger) */
    const float more_size = 34, more_h = 44;             /* the lines under the name: small, read in a glance */
    float size = 68, tw = m2_tw(MENU_DISPLAY, words, size);
    if (pad * 2 + (dot * 2 + gap) * 2 + tw > W * 0.6f) {   /* (a long line: smaller, never under 28) */
        size = fmaxf(28, size * (W * 0.6f - pad * 2 - (dot * 2 + gap) * 2) / tw);
        tw = m2_tw(MENU_DISPLAY, words, size);
    }
    float width = pad * 2 + (dot * 2 + gap) * 2 + tw;   /* (the accent's dot at both ends) */
    for (int i = 0; i < s_say.n_more; i++)
        width = fmaxf(width, pad * 2 + m2_tw(MENU_UI, s_say.more[i], more_size));
    /* the bottom's middle: no race HUD and no reserved zone stands there (hud_move.cpp RESERVED; "Screenshot saved"
     * and the D-pad's course use the same band, a line above). The band menu_hud_clear gives at the top is where a
     * mode's TIMER clock stands (2026-12-13: Party's line lay in its clock). The plate's foot is near the picture's
     * foot, in the CHECK sign's row (hud_move's (320, 445) of 480: a mode that says much moves that sign away, as
     * Party does); with lines under the name it grows upward. */
    const float tall = h + (s_say.n_more ? s_say.n_more * more_h + 12 : 0);
    const float x0 = (W - width) / 2, y1 = 1064, y0 = y1 - tall, ty = y0 + h / 2;   /* (the owner, 2026-12-13: lower, twice) */
    m2_rrect(x0, y0, x0 + width, y1, 8, with_alpha(0x171917FFu, 0.80f * a));
    m2_disc(x0 + pad + dot, ty, dot, with_alpha(TC(MENU_ACCENT), a));
    m2_disc(x0 + width - pad - dot, ty, dot, with_alpha(TC(MENU_ACCENT), a));
    m2_tx((W - tw) / 2, ty, MENU_DISPLAY, words, size, 0, with_alpha(TC(MENU_WHITE), a));
    for (int i = 0; i < s_say.n_more; i++)
        m2_tx((W - m2_tw(MENU_UI, s_say.more[i], more_size)) / 2, y0 + h - 6 + more_h * ((float)i + 0.5f), MENU_UI, s_say.more[i],
              more_size, 0, with_alpha(TC(MENU_WHITE), 0.82f * a));
    if (MT_ON) {   /* (the driver's tree: the mode's line, its words) */
        mt_node_("mode_say", MT_TEXT, words, 0, 0, NULL);
        m2_tree_rect(x0, y0, x0 + width, y1);
    }
}
/* A game mode's wait before the start (menu.h: a `say` line that begins "(=N)"): the line's name and words large at
 * the picture's middle over a dimmed picture, and the N seconds counting down on the overlay's own clock (the race
 * stands paused meanwhile and its own clock with it), each second a tick, the last five higher and the digit in the
 * accent, a chord at the end. mode_hold_frame reads the line once a frame, draw_mode_hold draws it. */
#define T_HOLD_FADE 0.25
static struct {
    int on, secs, left;
    double from, tick, gone;   /* when the wait began, when the seconds last changed, when the line went */
    char title[48], line[128];
} s_hold;
static int mode_hold_frame(double now)
{
    char buf[192];
    const int on = menu_mode_say && menu_mode_say(buf, (int)sizeof buf) && buf[0] == '(' && buf[1] == '=';
    if (on && !s_hold.on) {
        const char *close = strchr(buf, ')');
        const char *words = close ? close + 1 : buf;
        const char *bar = strchr(words, '|');
        s_hold.secs = atoi(buf + 2);
        s_hold.secs = s_hold.secs < 1 ? 1 : s_hold.secs > 99 ? 99 : s_hold.secs;
        snprintf(s_hold.title, sizeof s_hold.title, "%.*s", bar ? (int)(bar - words) : (int)strlen(words), words);
        snprintf(s_hold.line, sizeof s_hold.line, "%s", bar ? bar + 1 : "");
        for (char *c = s_hold.line; *c; c++)   /* (one line here: a further `|` reads as a space) */
            if (*c == '|')
                *c = ' ';
        s_hold.from = now, s_hold.left = s_hold.secs + 1;
        fprintf(stderr, "menu: a game mode's wait before the start: %d s (%s)\n", s_hold.secs, s_hold.title);
    }
    if (!on && s_hold.on)
        s_hold.gone = now;
    s_hold.on = on;
    if (on) {
        int left = (int)ceil((double)s_hold.secs - (now - s_hold.from));
        left = left < 0 ? 0 : left;
        if (left != s_hold.left) {
            if (menu_mode_cue)
                menu_mode_cue(left == 0 ? 7 : left <= 5 ? 6 : 5);
            s_hold.left = left, s_hold.tick = now;
        }
    }
    return on || now - s_hold.gone < T_HOLD_FADE;
}
static void draw_mode_hold(double now)
{
    const float W = m2_frame(M.aspect, M.picture_width), cx = W / 2;
    m2_group(0, 1, 1);
    const float a = s_hold.on ? clamp01((float)((now - s_hold.from) / T_HOLD_FADE)) : clamp01(1 - (float)((now - s_hold.gone) / T_HOLD_FADE));
    if (!(a > 0.002f))
        return;
    m2_rrect(-4, -4, W + 4, 1084, 0, with_alpha(0x000000FFu, 0.55f * a));
    const float p = clamp01((float)(now - s_hold.tick)), beat = (1 - p) * (1 - p);
    const int late = s_hold.left <= 5;
    m2_tx(cx - m2_tw(MENU_DISPLAY, s_hold.title, 80) / 2, 150, MENU_DISPLAY, s_hold.title, 80, 0, with_alpha(TC(MENU_ACCENT), a));
    /* the words very large at the picture's middle (the owner, 2026-12-13): two lines when they are two sentences,
     * each as large as the picture's width lets it be */
    {
        char one[128], two[128] = "";
        snprintf(one, sizeof one, "%s", s_hold.line);
        for (char *c = one; *c; c++)   /* (the display face has capitals and figures alone: seen 2026-12-13, "M ." of the line) */
            if (*c >= 'a' && *c <= 'z')
                *c = (char)(*c - 'a' + 'A');
        char *cut = strstr(one, ". ");
        if (cut) {
            snprintf(two, sizeof two, "%s", cut + 2);
            cut[1] = 0;
        }
        const float most = W - 200;
        const float w1 = m2_tw(MENU_DISPLAY, one, 120), w2 = two[0] ? m2_tw(MENU_DISPLAY, two, 120) : 0;
        const float wide = w1 > w2 ? w1 : w2, size = wide > most ? 120 * most / wide : 120;
        const float y1 = two[0] ? 400 : 470;
        m2_tx(cx - m2_tw(MENU_DISPLAY, one, size) / 2, y1, MENU_DISPLAY, one, size, 0, with_alpha(TC(MENU_WHITE), a));
        if (two[0])
            m2_tx(cx - m2_tw(MENU_DISPLAY, two, size) / 2, y1 + size * 1.15f, MENU_DISPLAY, two, size, 0, with_alpha(TC(MENU_ACCENT), a));
    }
    static const char label[] = "RACE STARTS IN";
    m2_tx(cx - m2_tw(MENU_DISPLAY, label, 30) / 2, 700, MENU_DISPLAY, label, 30, 0, with_alpha(TC(MENU_WHITE), 0.62f * a));
    char n[8];
    snprintf(n, sizeof n, "%d", s_hold.left > s_hold.secs ? s_hold.secs : s_hold.left);
    const float size = 190 * (1 + (late ? 0.30f : 0.10f) * beat);
    m2_tx(cx - m2_tw(MENU_DISPLAY, n, size) / 2, 830, MENU_DISPLAY, n, size, 0, with_alpha(late ? TC(MENU_ACCENT) : TC(MENU_WHITE), a));
    /* the wait as a bar that runs out */
    const float bw = 640, done = s_hold.on ? clamp01((float)((now - s_hold.from) / (double)s_hold.secs)) : 1;
    m2_rrect(cx - bw / 2, 960, cx + bw / 2, 972, 6, with_alpha(TC(MENU_WHITE), 0.18f * a));
    if (done < 0.995f)
        m2_rrect(cx - bw / 2, 960, cx - bw / 2 + bw * (1 - done), 972, 6, with_alpha(TC(MENU_ACCENT), a));
    if (MT_ON) {   /* (the driver's tree: the wait, its seconds left) */
        char b[96];
        snprintf(b, sizeof b, "%s: %d s left of %d", s_hold.title, s_hold.left, s_hold.secs);
        mt_node_("mode_hold", MT_TEXT, b, 0, 0, NULL);
        m2_tree_rect(0, 0, W, 1080);
    }
}
/* A distance mode's board (menu.h menu_mode_board) at the picture's left, where the game's six faces stand in a race
 * with places (such a mode hides them): a row a racer, the most metres first; the first three larger, their place in
 * gold, silver and bronze; the followed racer's row marked with the accent, and shown in the last row with its own
 * place when it is further down; a racer out dimmed. mode_board_frame reads the rows once a frame. */
#define BOARD_ROWS 10
static struct {
    menu_board_row rows[30];
    int n;
} s_board;
static int mode_board_frame(void)
{
    s_board.n = menu_mode_board ? menu_mode_board(s_board.rows, 30) : 0;
    return s_board.n > 0;
}
static void draw_mode_board(void)
{
    if (s_board.n <= 0)
        return;
    m2_frame(M.aspect, M.picture_width);
    m2_group(0, 1, 1);
    static const uint32_t medal[3] = {0xFFD24AFFu, 0xCDD3DBFFu, 0xD9925AFFu};
    const int shown = s_board.n < BOARD_ROWS ? s_board.n : BOARD_ROWS;
    int own = -1;
    for (int i = 0; i < s_board.n; i++)
        if (s_board.rows[i].own)
            own = i;
    /* the picture's top left corner, on the top plates' line (menu_nowplaying.c TOP) and clear of Now playing's box
     * (from 354 across): the owner, 2026-12-13, "less wide", "all the way up at the top left with fitting paddings" */
    const float x0 = 28, y_top = 24;
    float y = y_top;
    for (int k = 0; k < shown; k++) {
        const int i = k == shown - 1 && own >= shown ? own : k;   /* (the followed racer further down: the last row is its) */
        const menu_board_row *const r = &s_board.rows[i];
        const int big = i < 3;
        const float h = big ? 48 : 32, size = big ? 27 : 19, width = big ? 306 : 268, ty = y + (h - 4) / 2;
        const float dim = r->out ? 0.45f : 1.0f;
        m2_rrect(x0, y, x0 + width, y + h - 4, 6, with_alpha(0x171917FFu, r->own ? 0.86f : 0.62f));
        if (r->own)
            m2_rrect(x0, y, x0 + 5, y + h - 4, 2.5f, TC(MENU_ACCENT));
        char b[32];
        snprintf(b, sizeof b, "%d", i + 1);
        m2_tx(x0 + 14, ty, MENU_DISPLAY, b, size, 0, with_alpha(i < 3 ? medal[i] : TC(MENU_WHITE), dim));
        char name[24];
        snprintf(name, sizeof name, "%.*s", big ? 11 : 13, r->name);
        m2_tx(x0 + (big ? 50 : 44), ty, MENU_UI, name, size * (big ? 0.84f : 1.0f), 0,
              with_alpha(r->own ? TC(MENU_ACCENT) : TC(MENU_WHITE), dim));
        snprintf(b, sizeof b, "%.1f km", (double)r->metres / 1000.0);
        m2_tx(x0 + width - 12 - m2_tw(MENU_DISPLAY, b, size * 0.86f), ty, MENU_DISPLAY, b, size * 0.86f, 0, with_alpha(TC(MENU_WHITE), dim));
        y += h;
    }
    if (MT_ON) {   /* (the driver's tree: the board, its leader) */
        char b[64];
        snprintf(b, sizeof b, "%d rows, first %s %d m", s_board.n, s_board.rows[0].name, (int)s_board.rows[0].metres);
        mt_node_("mode_board", MT_TEXT, b, 0, 0, NULL);
        m2_tree_rect(x0, y_top, x0 + 306, y);
    }
}
/* A game mode's look (menu.h menu_mode_look, menu_mode_rush) over the race's picture and its HUD, under the mode's
 * `say` line, which stays readable; not under the pause menu. mode_look_frame moves each part once a frame (it says
 * whether any shows), draw_mode_look draws them: the speed lines first, then the tunnel, then the eyelids.
 *   the eyelids  shut in T_LID_SHUT while the mode holds the eyes shut and open in T_LID_OPEN after; each lid's edge
 *                is an arc, its ends at the picture's corners and its middle ahead, as an eye's (shut, the two overlap
 *                along the middle line and nothing is seen)
 *   the tunnel   a round opening at the picture's middle, TUNNEL_R across at its narrowest, in plain black (its thin
 *                white ring is gone too: the owner, 2026-12-13) (the owner, 2026-12-13: the rifled gun barrel of before "looks cheap:
 *                far more detail, or wholly minimal with no shading"); it closes from beyond the corners in T_TUNNEL
 *                and opens the same way
 *   G-force      a red-out by the racer's speed (none under RUSH_FROM km/h, whole at RUSH_FULL): red closing in from
 *                the rim and over the picture, beating (the owner, 2026-12-13; it was warp speed's lines before)
 *   the bomb     the fuse's seconds as a large red digit at the middle, beating as each comes; its blast a flash
 *                of white and orange over the picture (menu.h menu_mode_bomb), and Blood Falcon's own picture from the
 *                disc at the middle for T_FACE (the owner, 2026-12-13: "a picture of Blood Falcon shown briefly in
 *                the middle when the speed bomb kills one"): read at the fuse's first second, kept after */
#define T_LID_SHUT 0.09
#define T_LID_OPEN 0.16
#define T_TUNNEL 0.60
#define TUNNEL_R 250.0f
#define RUSH_LINES 220
#define RUSH_FROM 1100.0f   /* (the owner, 2026-12-13: "only from 1100 km/h"; was 400) */
#define RUSH_FULL 1800.0f
#define T_BLAST 0.55     /* the bomb's flash */
#define T_FACE 1.0       /* Blood Falcon's picture as the fuse starts; the blast's state is kept as long */
#define FACE_FILE "chara/blood_face.tpl"   /* his head's own picture, 128 x 128 (picture 0): the disc's one close picture
                                            * of his face. He does not smile in it: a smile is in the films alone,
                                            * and the program decodes no film's picture */
#define T_END_NOTE 3.0   /* the 30 seconds' notice stays this long */
#define T_DRAIN_BEAT 1.0 /* an energy drain's beat sounds this often while its beam holds the followed racer */
static struct {
    double at;     /* the clock at the frame before (s_rs_now) */
    float shut;    /* the eyelids: 0 open to 1 shut */
    float tunnel;  /* the tunnel: 0 open to 1 closed in */
    float rush;    /* the speed lines: 0 none to 1 all */
    int left;      /* a timed mode's seconds left at the frame before (menu.h menu_mode_left); -1 none */
    double tick;   /* when the seconds last changed */
    double note;   /* when the 30 seconds' notice began; 0 none */
    int bomb;      /* the speed bomb at the frame before (menu.h menu_mode_bomb) */
    double fuse;   /* when its seconds last changed */
    double blast;  /* when it went off; 0 none */
    menu_gx_image icon;   /* the program's symbol for the wreck's screen (menu.h menu_app_icon), once read */
    int icon_tried;
    double lit;    /* the clock when the bomb's fuse started (Blood Falcon's picture for T_FACE from it) */
    int dead;      /* 1: a wreck's black and notice stand (menu.h menu_mode_dead) */
    double died;   /* the clock when they came */
    int boost;     /* the seconds until the boost at the frame before (menu.h menu_mode_boost) */
    double ready;  /* when it was given; 0 none */
    menu_gx_image face;   /* Blood Falcon's picture (FACE_FILE), once read */
    int face_tried;
    int drain;     /* the followed racer's beams at the frame before (menu.h menu_mode_drain) */
    double drained;   /* when the drain's sound last sounded */
} s_mlook = {.left = -1, .bomb = -1, .boost = -1};
static int mode_look_frame(double now)
{
    const int look = menu_mode_look ? menu_mode_look() : 0, level = menu_mode_rush ? menu_mode_rush() : -1;
    double dt = now - s_mlook.at;
    s_mlook.at = now;
    if (!(dt > 0) || dt > 0.25)   /* (the first frame, or a clock that stood: no leap) */
        dt = 0;
    s_mlook.shut = look == 1 ? fminf(1, s_mlook.shut + (float)(dt / T_LID_SHUT)) : fmaxf(0, s_mlook.shut - (float)(dt / T_LID_OPEN));
    s_mlook.tunnel = look == 2 ? fminf(1, s_mlook.tunnel + (float)(dt / T_TUNNEL)) : fmaxf(0, s_mlook.tunnel - (float)(dt / T_TUNNEL));
    const float want = level < 0 ? 0 : clamp01(((float)level * 20.0f - RUSH_FROM) / (RUSH_FULL - RUSH_FROM));
    const float step = (float)(dt * 2.5);   /* (the lines follow the speed within about half a second) */
    s_mlook.rush = want > s_mlook.rush ? fminf(want, s_mlook.rush + step) : fmaxf(want, s_mlook.rush - step);
    /* the round's end (menu.h menu_mode_left): the notice at 30, the alarm at 10 (each as the seconds come down to it,
     * not a view that opens there), the seconds' beat */
    const int left = menu_mode_left ? menu_mode_left() : -1;
    if (left != s_mlook.left) {
        if (left == 30 && s_mlook.left == 31) {
            s_mlook.note = now;
            if (menu_mode_cue)
                menu_mode_cue(0);
        }
        if (left == 10 && s_mlook.left == 11 && menu_mode_cue)
            menu_mode_cue(4);
        s_mlook.left = left, s_mlook.tick = now;
    }
    if (s_mlook.note > 0 && (now - s_mlook.note > T_END_NOTE || left < 0))
        s_mlook.note = 0;
    {
        const int dead = menu_mode_dead && menu_mode_dead();
        if (dead && !s_mlook.dead)
            s_mlook.died = now;
        s_mlook.dead = dead;
    }
    const int boost = menu_mode_boost ? menu_mode_boost() : -1;
    if (boost != s_mlook.boost) {
        if (boost == 5 && s_mlook.boost == 6 && menu_mode_cue)
            menu_mode_cue(0);
        /* (given: the game's own YOU GOT BOOST POWER says so, raised by the mode. No note or cue of ours: the owner,
         * 2026-12-13, "the announcement, not merely a green text") */
        s_mlook.boost = boost;
    }
    if (s_mlook.ready > 0 && now - s_mlook.ready > T_END_NOTE)
        s_mlook.ready = 0;
    const int bomb = menu_mode_bomb ? menu_mode_bomb() : -1;
    if (bomb != s_mlook.bomb) {
        if (bomb == 0)
            s_mlook.blast = now;
        if (bomb >= 0 && !s_mlook.face_tried) {   /* (once: before the blast needs it) */
            int w = 0, h = 0;
            s_mlook.face_tried = 1;
            s_mlook.face = title_art_picture(FACE_FILE, 0, &w, &h);
            fprintf(stderr, "menu: a game mode's speed bomb: Blood Falcon's picture %s: %s (%d x %d)\n", FACE_FILE,
                    s_mlook.face ? "read" : "none", w, h);
        }
        if (bomb >= 0 && menu_mode_cue)
            menu_mode_cue(bomb == 0 ? 8 : 6);
        if (bomb > 0 && s_mlook.bomb <= 0)
            s_mlook.lit = now;   /* (the fuse starts) */
        s_mlook.bomb = bomb, s_mlook.fuse = now;
    }
    if (s_mlook.blast > 0 && now - s_mlook.blast > T_FACE)
        s_mlook.blast = 0;
    /* the energy drain's sound (menu.h menu_mode_drain): a beam's own cue as it takes hold, then the beat while it holds */
    const int drain = menu_mode_drain ? menu_mode_drain() : 0;
    if (drain & ~s_mlook.drain) {
        if (menu_mode_cue)
            menu_mode_cue((drain & ~s_mlook.drain & 2) ? 10 : 9);
        s_mlook.drained = now;
    } else if (drain && now - s_mlook.drained >= T_DRAIN_BEAT) {
        if (menu_mode_cue)
            menu_mode_cue(11);
        s_mlook.drained = now;
    }
    s_mlook.drain = drain;
    return s_mlook.shut > 0.002f || s_mlook.tunnel > 0.002f || s_mlook.rush > 0.002f || s_mlook.note > 0 ||
           (left >= 1 && left <= 10) || bomb > 0 || s_mlook.blast > 0 || (boost >= 1 && boost <= 5) || s_mlook.ready > 0 || s_mlook.dead;
}
static void draw_mode_look(void)
{
    const float W = m2_frame(M.aspect, M.picture_width), cx = W / 2, cy = 540;
    m2_group(0, 1, 1);
    if (s_mlook.dead) {
        /* a wreck: black at once, and a broadcaster's notice (the owner, 2026-12-13: "a funny text such as Technical
         * difficulties. Will be back shortly!"), its second line blinking slowly. Under everything else of the look. */
        static const char name[] = "PICONET", one[] = "TECHNICAL DIFFICULTIES.", two[] = "REPLACING DRIVER...";
        const float age = (float)(s_mlook.at - s_mlook.died), blink = 0.55f + 0.45f * cosf(age * 5.0f);
        m2_rrect(-4, -4, W + 4, 1084, 0, 0x000000FFu);
        if (!s_mlook.icon_tried) {   /* the program's own symbol (menu.h menu_app_icon), once */
            enum { ICON = 256 };
            s_mlook.icon_tried = 1;
            uint8_t *px = menu_app_icon ? menu_app_icon(ICON) : 0;
            if (px && (s_mlook.icon = menu_gx_image_new(ICON, ICON, MENU_GX_RGBA8, 0)))
                menu_gx_image_write(s_mlook.icon, 0, 0, ICON, ICON, px, ICON * 4);
            fprintf(stderr, "menu: a game mode's wreck screen: the program's symbol: %s\n", s_mlook.icon ? "read" : "none");
            free(px);
        }
        const float top = s_mlook.icon ? 0 : -150;   /* (no symbol: the words alone, higher) */
        if (s_mlook.icon && !menu_gx_mask_pass) {
            const float half = 170, my = 300;
            if (s_nq)
                flush();
            menu_gx_image_rect(m2_x_efb(cx - half), m2_y_efb(my - half), m2_x_efb(cx + half), m2_y_efb(my + half), s_mlook.icon, NULL,
                               0xFFFFFFFFu);
        }
        m2_tx(cx - m2_tw(MENU_DISPLAY, name, 96) / 2, 560 + top, MENU_DISPLAY, name, 96, 0, TC(MENU_ACCENT));
        m2_tx(cx - m2_tw(MENU_DISPLAY, one, 66) / 2, 690 + top, MENU_DISPLAY, one, 66, 0, TC(MENU_WHITE));
        m2_tx(cx - m2_tw(MENU_DISPLAY, two, 48) / 2, 775 + top, MENU_DISPLAY, two, 48, 0, with_alpha(TC(MENU_WHITE), blink));
    }
    if (s_mlook.rush > 0.002f && !s_mlook.dead) {
        /* G-force (the owner, 2026-12-13: "red, as G-forces are in flight simulators such as War Thunder; tie it to
         * the speed"): a red-out. Red closes in from the picture's rim, further and deeper the faster, the whole
         * picture tinted red with it, beating like a pulse. No lines. */
        const float k = s_mlook.rush, beat = 0.5f + 0.5f * sinf((float)(s_mlook.at * (5.0 + 6.0 * k)));
        const uint32_t red = 0xB00010FFu;
        m2_rrect(-4, -4, W + 4, 1084, 0, with_alpha(red, k * k * (0.16f + 0.06f * beat)));
        /* (thin faint steps from the rim to the picture's very middle, most of them near the rim: the red falls
         * off as a square and ends at nothing, so no edge shows where it stops. The owner, 2026-12-13: "less
         * step-like, smoother", then "the middle is plainly free of red with no transition") */
        enum { RIM = 48 };
        const float a = k * 1.2f / RIM * (0.85f + 0.15f * beat);
        for (int i = 0; i < RIM; i++) {
            const float in = 1 - sqrtf(((float)i + 0.5f) / RIM), dx = cx * in, dy = cy * in;   /* (the first the widest) */
            m2_rrect(0, 0, W, dy, 0, with_alpha(red, a));
            m2_rrect(0, 1080 - dy, W, 1080, 0, with_alpha(red, a));
            m2_rrect(0, dy, dx, 1080 - dy, 0, with_alpha(red, a));
            m2_rrect(W - dx, dy, W, 1080 - dy, 0, with_alpha(red, a));
        }
    }
    if (s_mlook.tunnel > 0.002f) {
        /* plain black round a round opening; it closes from beyond the picture's
         * corners. Each piece of the black a convex quad, a little over its share so that no seam shows. */
        const float t = s_mlook.tunnel, e = t * t * (3 - 2 * t), far = sqrtf(cx * cx + cy * cy) + 60;
        const float r = far + (TUNNEL_R - far) * e, out = far + 120;
        enum { SEG = 72 };
        for (int i = 0; i < SEG; i++) {
            const float a0 = 6.2831853f * ((float)i - 0.06f) / SEG, a1 = 6.2831853f * ((float)i + 1.06f) / SEG;
            const float q[4][2] = {{cx + cosf(a0) * r, cy + sinf(a0) * r}, {cx + cosf(a1) * r, cy + sinf(a1) * r},
                                   {cx + cosf(a1) * out, cy + sinf(a1) * out}, {cx + cosf(a0) * out, cy + sinf(a0) * out}};
            m2_poly(q, 4, 0x000000FFu);
        }
    }
    if (s_mlook.shut > 0.002f) {
        const float t = s_mlook.shut, e = t * t * (3 - 2 * t);   /* (eased) */
        enum { ARC = 24 };
        const float bulge = 150, edge = e * (540 + bulge);     /* the lid's edge at the middle of the picture's width */
        float top[ARC + 3][2], foot[ARC + 3][2];
        int n = 0;
        top[n][0] = -8, top[n][1] = -8, foot[n][0] = -8, foot[n][1] = 1088, n++;
        top[n][0] = W + 8, top[n][1] = -8, foot[n][0] = W + 8, foot[n][1] = 1088, n++;
        for (int i = 0; i <= ARC; i++) {   /* the arc, right to left */
            const float u = 1 - 2 * (float)i / ARC, x = (W + 16) * (u + 1) / 2 - 8, y = edge - bulge * u * u;
            top[n][0] = x, top[n][1] = y, foot[n][0] = x, foot[n][1] = 1080 - y, n++;
        }
        m2_poly((const float (*)[2])top, n, 0x000000FFu);
        m2_poly((const float (*)[2])foot, n, 0x000000FFu);
    }
    /* the round's end, over all of it (a blink does not hide the count): the last 10 seconds large at the upper
     * middle, under the mode's clock and clear of the race's own parts, each beating as it comes, and a red rim
     * round the picture that fades through the second; the 30 seconds' notice on a small plate at the same place */
    if (s_mlook.left >= 1 && s_mlook.left <= 10) {
        const float p = clamp01((float)(s_mlook.at - s_mlook.tick)), beat = (1 - p) * (1 - p);
        const uint32_t red = 0xFF3B30FFu;
        const float rim = 16 + 10 * beat, ra = 0.20f + 0.55f * beat;
        m2_rrect(0, 0, W, rim, 0, with_alpha(red, ra));
        m2_rrect(0, 1080 - rim, W, 1080, 0, with_alpha(red, ra));
        m2_rrect(0, rim, rim, 1080 - rim, 0, with_alpha(red, ra));
        m2_rrect(W - rim, rim, W, 1080 - rim, 0, with_alpha(red, ra));
        char n[8];
        snprintf(n, sizeof n, "%d", s_mlook.left);
        const float size = 190 * (1 + 0.28f * beat);
        m2_tx((W - m2_tw(MENU_DISPLAY, n, size)) / 2 + 4, 344, MENU_DISPLAY, n, size, 0, with_alpha(0x000000FFu, 0.45f));
        m2_tx((W - m2_tw(MENU_DISPLAY, n, size)) / 2, 340, MENU_DISPLAY, n, size, 0,
              with_alpha(s_mlook.left <= 3 ? red : TC(MENU_WHITE), 0.70f + 0.30f * beat));
    } else if (s_mlook.note > 0) {
        static const char note[] = "30 SECONDS LEFT";
        const double age = s_mlook.at - s_mlook.note;
        const float na = (float)(age < 0.15 ? age / 0.15 : age > T_END_NOTE - 0.3 ? (T_END_NOTE - age) / 0.3 : 1.0);
        const float size = 52, tw = m2_tw(MENU_DISPLAY, note, size), x0 = (W - tw) / 2 - 30;
        m2_rrect(x0, 300, x0 + tw + 60, 380, 8, with_alpha(0x171917FFu, 0.80f * clamp01(na)));
        m2_tx(x0 + 30, 340, MENU_DISPLAY, note, size, 0, with_alpha(TC(MENU_WHITE), clamp01(na)));
    }
    /* the boost's last seconds before a mode gives it (menu.h menu_mode_boost) */
    if (s_mlook.boost >= 1 && s_mlook.boost <= 5) {
        char note[32];
        snprintf(note, sizeof note, "BOOST IN %d", s_mlook.boost);
        const float size = 52, tw = m2_tw(MENU_DISPLAY, note, size), x0 = (W - tw) / 2 - 30;
        m2_rrect(x0, 300, x0 + tw + 60, 380, 8, with_alpha(0x171917FFu, 0.80f));
        m2_tx(x0 + 30, 340, MENU_DISPLAY, note, size, 0, TC(MENU_WHITE));
    }
    /* the speed bomb: its blast, then (while it burns) the fuse's seconds */
    if (s_mlook.blast > 0) {
        const float since = (float)(s_mlook.at - s_mlook.blast);
        const float p = clamp01(since / (float)T_BLAST), q = (1 - p) * (1 - p);
        if (p < 1) {
            m2_rrect(-4, -4, W + 4, 1084, 0, with_alpha(0xFF7A1AFFu, 0.55f * (1 - p)));
            m2_rrect(-4, -4, W + 4, 1084, 0, with_alpha(0xFFFFFFFFu, 0.95f * q));
        }
    }
    if (s_mlook.bomb > 0) {
        const float p = clamp01((float)(s_mlook.at - s_mlook.fuse)), beat = (1 - p) * (1 - p);
        const float shown = (float)(s_mlook.at - s_mlook.lit);
        if (s_mlook.face && !menu_gx_mask_pass && shown < (float)T_FACE) {
            /* his face behind the digit as the fuse starts, for T_FACE (the owner, 2026-12-13: "show Blood Falcon
             * while the timer runs", then "much smaller, and shown for one second only"): see-through, small */
            const float a = 0.40f * clamp01(shown / 0.08f) * clamp01(((float)T_FACE - shown) / 0.25f);
            const float half = 190 * (1 + 0.06f * shown / (float)T_FACE), my = 540;
            static const float face[4] = {0.06f, 0.04f, 0.94f, 0.92f};   /* (the picture without its dark rim) */
            if (s_nq)
                flush();
            menu_gx_image_rect(m2_x_efb(cx - half), m2_y_efb(my - half), m2_x_efb(cx + half), m2_y_efb(my + half), s_mlook.face, face,
                               0xFFFFFF00u | (uint32_t)(255 * a));
        }
        char n[8];
        snprintf(n, sizeof n, "%d", s_mlook.bomb);
        const float size = 300 * (1 + 0.30f * beat), x = (W - m2_tw(MENU_DISPLAY, n, size)) / 2;
        m2_tx(x + 6, 546, MENU_DISPLAY, n, size, 0, with_alpha(0x000000FFu, 0.55f));
        m2_tx(x, 540, MENU_DISPLAY, n, size, 0, with_alpha(0xFF3B30FFu, 0.80f + 0.20f * beat));
    }
    if (MT_ON) {   /* (the driver's tree: the look, how far each part is on) */
        char b[96];
        snprintf(b, sizeof b, "lids %.2f tunnel %.2f rush %.2f left %d bomb %d", (double)s_mlook.shut, (double)s_mlook.tunnel,
                 (double)s_mlook.rush, s_mlook.left, s_mlook.bomb);
        mt_node_("mode_look", MT_TEXT, b, 0, 0, NULL);
        m2_tree_rect(0, 0, W, 1080);
    }
}
/* the D-pad's course picked (section "The D-pad's course"): its venue in the display face and its course's name, in
 * "Screenshot saved"'s plate with the accent's dot, at the bottom's middle a line above that notice (no page, no race
 * HUD, no reserved zone stands there: hud_move.cpp RESERVED); on the main page at rest and in the drive at rest */
static void draw_course_picked(void)
{
    const int here = drive_rest() || (M.page == PAGE_MAIN && !M.tr_on && M.pending_to < 0 && !mpk_shown(M.now) &&
                                      mcf_asking() < 0 && !ms_typing());
    const float a = here ? dc_amount() : 0;
    if (!(a > 0.002f))
        return;
    char v[48], t[48], up[48];
    menu_course_words(s_dc.named, v, sizeof v, t, sizeof t);
    size_t i = 0;
    for (; v[i] && i + 1 < sizeof up; i++)
        up[i] = (char)(v[i] >= 'a' && v[i] <= 'z' ? v[i] - 32 : v[i]);
    up[i] = 0;
    const float W = m2_frame(M.aspect, M.picture_width);
    m2_group(0, 1, 1);
    const float vs = 30, ts = 28, pad = 20, dot = 6, gap = 12, sep = t[0] ? 14 : 0;
    const float vw = m2_tw(MENU_DISPLAY, up, vs), tw = t[0] ? m2_tw(MENU_UI, t, ts) : 0;
    const float width = pad + dot * 2 + gap + vw + sep + tw + pad, x0 = (W - width) / 2, y0 = 858, y1 = y0 + 56;
    const float ty = (y0 + y1) / 2, tx = x0 + pad + dot * 2 + gap;
    m2_rrect(x0, y0, x0 + width, y1, 6, with_alpha(0x171917FFu, 0.86f * a));
    m2_disc(x0 + pad + dot, ty, dot, with_alpha(TC(MENU_ACCENT), a));
    m2_tx(tx, ty, MENU_DISPLAY, up, vs, 0, with_alpha(TC(MENU_WHITE), a));
    if (t[0])
        m2_tx(tx + vw + sep, ty, MENU_UI, t, ts, 0, with_alpha(TC(MENU_WHITE), a));
    mt_push(s_page_key[M.page], MT_PAGE, NULL, 0, 0);
    if (MT_ON) {
        mt_node_("course_picked", MT_TEXT, up, 0, 0, t[0] ? t : NULL);
        m2_tree_rect(x0, y0, x0 + width, y1);
    }
    mt_pop();
}

/* ---- A replay's start (menu_replays.h menu_replay_start; app/app_replays.c "The replay's start") ----
 * The owner, 2026-11-16: "Replays should feel seamless to start", no course intro and no countdown seen; 2026-11-17:
 * "Navigating into a replay is rather jarring as it just cuts straight to it. Can we start it paused at frame 0 and fade
 * into it". PLAY: the replay readies itself behind the demo, which stays on the screen and moving under the page (the
 * page's own line says it is starting: menu_replays.c). Once it waits at its GO, standing on its first step
 * (MR_START_HELD), the picture on the screen is kept at that frame's end, whole: the demo and the page over it
 * (menu_gx_fade_keep after the menu's drawing). From the next frame it is laid whole over a full cover; the program
 * asks the cut once it is laid (menu_replay_start_covered: a copy read before the cut is the one that comes over the
 * new race, cw_overlay's finding). From the replay's first bar (MR_START_SHOWN) the kept picture blends away over the
 * replay and what is drawn over it, its bar (RS_BLEND s, the course switch's curve): the paused first frame comes up
 * from under the demo with its bar. Reduced motion: no picture kept, a plain cut (RS_PLAIN).
 * A replay set up in the demo's place (no second race possible) is MR_START_HELD from PLAY: the kept picture stands
 * through the hand-back, the load, the intro and the countdown (the core runs them unseen and unpaced), then blends
 * away the same way. A replay that hands back before it is shown (the core refused it) keeps the cover until the page
 * is back over the demo, then blends into it. */
enum { RS_NONE, RS_KEEP, RS_COVER, RS_PLAIN, RS_TO_RACE, RS_TO_PAGE };
#define RS_BLEND 0.45
static struct {
    int phase;
    double t0;
} s_rs;
/* menu_overlay's start. 1: this frame's overlay is the start's alone (the kept picture, or nothing at all) */
static int rs_begin(void)
{
    const int st = menu_replay_start ? menu_replay_start() : MR_START_NONE;
    if (s_rs.phase == RS_NONE || s_rs.phase == RS_TO_RACE || s_rs.phase == RS_TO_PAGE) {
        if (st != MR_START_HELD || s_rs.phase == RS_TO_RACE)
            return 0;   /* (a blend under way is laid at the frame's end: rs_end) */
        s_rs.phase = opt_reduced() ? RS_PLAIN : RS_KEEP;
        if (s_rs.phase == RS_PLAIN)
            fprintf(stderr, "menu: a replay's start: reduced motion, no picture kept: a plain cut\n");
    }
    if (s_rs.phase == RS_PLAIN) {
        if (st != MR_START_HELD) {
            s_rs.phase = RS_NONE;
            if (st == MR_START_BACK && menu_replay_start_seen)
                menu_replay_start_seen();
            return 0;
        }
        if (menu_replay_start_covered)
            menu_replay_start_covered();
        return menu_replay_start_unseen && menu_replay_start_unseen();
    }
    if (s_rs.phase == RS_COVER) {
        if (st == MR_START_SHOWN) {
            s_rs.phase = RS_TO_RACE, s_rs.t0 = s_rs_now;
            fprintf(stderr, "menu: a replay's start: the replay is shown, the kept picture blends away over it\n");
        } else if ((st == MR_START_BACK || st == MR_START_NONE) && M.on && M.page == PAGE_REPLAYS && M.viewed) {
            s_rs.phase = RS_TO_PAGE, s_rs.t0 = s_rs_now;
            if (menu_replay_start_seen)
                menu_replay_start_seen();
            fprintf(stderr, "menu: a replay's start: handed back before its race, the kept picture blends into the page\n");
        } else if (menu_replay_start_unseen && menu_replay_start_unseen()) {
            return 1;   /* (a frame that draws and copies nothing: the cover laid before stays on the screen) */
        } else {
            menu_gx_scene_begin(0x000000FFu, 0.0f);   /* the race put aside: nothing of it drawn under the cover */
            menu_gx_fade_lay(1.0f);
            menu_gx_scene_end(0.0f);
            if (menu_replay_start_covered)
                menu_replay_start_covered();
            return 1;
        }
    }
    return 0;
}
/* menu_overlay's end, after the frame's own drawing: the picture kept (the menu's page in it), or laid over the replay
 * and its bar at the blend's falling amount */
static void rs_end(void)
{
    if (s_rs.phase == RS_KEEP) {
        menu_gx_fade_keep();
        s_rs.phase = RS_COVER;
        fprintf(stderr, "menu: a replay's start: the picture on the screen kept, laid whole until the replay is shown\n");
        return;
    }
    if (s_rs.phase != RS_TO_RACE && s_rs.phase != RS_TO_PAGE)
        return;
    const float t = (float)((s_rs_now - s_rs.t0) / RS_BLEND);
    if (t >= 1)
        s_rs.phase = RS_NONE;
    else
        menu_gx_fade_lay(1.0f - smooth01(t));
}

/* the machine's box on the screen (where the race stays sharp) */
/* The motion blur's place (gfx.h gfx_post_point, gfx_set_post_owner): this frame's overlay draws the Garage room over the
 * race, so the world ends there (menu_overlay), not at the race's own end */
static float room_amount(void)
{
    static int gt_l;
    static const char *gt_v;
    const char *gt = env_once("GARAGE_TEST", &gt_l, &gt_v);   /* tests: the room at this much, any page */
    return gt ? (float)atof(gt) : garage_amount();
}
/* (app_sceneload.c app_world_change) the Garage's room is drawn over the race (its way in and out too): the post point,
 * where the scene load acts on everything drawn, comes after it, so a world change would take the room for the course */
int menu_room_shown(void) { return M.on && room_amount() > 0; }
static int menu_posts(void)
{
    return M.on && !drive_rest() && s_rs.phase == RS_NONE && (M.overridden || M.viewed) && room_amount() > 0;
}
/* the machine the menu's own camera follows is held sharp by the blur (gfx.h gfx_motion_still): the camera moves about
 * it (the main page, a title flight, the drive's way in), as the race's camera keeps its machine; none in the Garage
 * room (its turntable is the blur's), at the title view (the game's own camera) or over a race */
static void still_machine(void)
{
    gfx_motion_still(M.on && !drive_rest() && !M.game_cam && !(room_amount() > 0) ? menu_seat() + 1u : 0u);
}

/* APP_OVERLAY_PARTS=1 (a measuring tool): the overlay's parts timed on the host's clock, summed by page (the race's own
 * overlay apart), a table in the log at the program's end: what in the overlay costs */
enum { OP_ROOM, OP_THUMBS, OP_LAYERS, OP_HALO, OP_MENU, OP_FLUSH, OP_STRIPS, OP_HUD, OP_END, OP_RACE, OP_N };
static const char *const OP_NAME[OP_N] = {"room", "thumbs", "cw+tv", "halo", "menu", "flush", "strips", "hud", "end", "race"};
static double s_op[PAGES + 1][OP_N], s_op_t;
static unsigned s_op_frames[PAGES + 1];
static int s_op_on = -1, s_op_page;
static double op_now(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
/* app_launch.c (app_launch.h): one of our handlers for the program's end, in place of atexit */
void app_at_end(void (*fn)(void));
/* (passes-1) APP_OVERLAY_PARTS's GX draws by piece of the overlay over a race (menu_gx_begins: the menu's GXBegins), a line at the
 * program's end beside the times: what each of our pieces over a race draws */
enum { PC_TAGS, PC_HALO, PC_MAP, PC_PAUSE, PC_BAR, PC_LOBBY, PC_DRIVE, PC_LOBBY_DRIVE, PC_CLOCK, PC_SAVED, PC_PICKED, PC_PLAYING,
       PC_TOLD, PC_PAD, PC_HUD, PC_CHAT, PC_N };
static const char *const PC_NAME[PC_N] = {"tags", "backing", "course map", "pause", "replay bar", "lobby column", "rewind hint",
                                          "lobby drive", "results clock", "saved", "course picked", "now playing", "told",
                                          "pad note", "frame rate etc.", "chat"};
static unsigned long long s_pc[PC_N], s_pc_last, s_pc_frames;
static void pc_start(void)
{
    if (s_op_on > 0)
        s_pc_last = menu_gx_begins(), s_pc_frames++;
}
static void pc_mark(int k)
{
    if (s_op_on > 0) {
        const unsigned long long n = menu_gx_begins();
        s_pc[k] += n - s_pc_last, s_pc_last = n;
    }
}

static void op_table(void)
{
    static const char *const pn[PAGES + 1] = {"main", "solo", "garage", "parts", "race", "after", "options", "title", "drive",
                                              "online", "quick", "lobby", "practice", "replays", "custom", "create", "mods",
                                              "balance", "timeattack", "grandprix", "(over a race)"};
    extern double gfx_overlay_catch_up_s;
    extern unsigned long long gfx_overlay_calls;
    fprintf(stderr, "menu: overlay parts (APP_OVERLAY_PARTS, ms a frame); the game's FIFO read first (gfx_fifo_catch_up): "
                    "%.3f ms a frame over %llu frames\n", gfx_overlay_calls ? gfx_overlay_catch_up_s * 1e3 / (double)gfx_overlay_calls : 0.0,
            gfx_overlay_calls);
    for (int pg = 0; pg <= PAGES; pg++) {
        if (!s_op_frames[pg])
            continue;
        char line[512];
        int n = snprintf(line, sizeof line, "menu: overlay parts: %-12s %6u frames:", pn[pg], s_op_frames[pg]);
        double sum = 0;
        for (int k = 0; k < OP_N; k++)
            if (s_op[pg][k] > 0)
                sum += s_op[pg][k], n += snprintf(line + n, sizeof line - (size_t)n, " %s %.3f", OP_NAME[k], s_op[pg][k] * 1e3 / s_op_frames[pg]);
        fprintf(stderr, "%s; all %.3f\n", line, sum * 1e3 / s_op_frames[pg]);
    }
    if (s_pc_frames) {
        char line[768];
        int n = snprintf(line, sizeof line, "menu: overlay pieces over a race (APP_OVERLAY_PARTS), GX draws a picture over %llu pictures:",
                         s_pc_frames);
        for (int k = 0; k < PC_N; k++)
            if (s_pc[k])
                n += snprintf(line + n, sizeof line - (size_t)n, " %s %.1f", PC_NAME[k], (double)s_pc[k] / (double)s_pc_frames);
        fprintf(stderr, "%s\n", line);
    }
}
static void op_start(int page)
{
    if (s_op_on < 0) {
        s_op_on = getenv("APP_OVERLAY_PARTS") != NULL;
        if (s_op_on)
            app_at_end(op_table);
    }
    if (s_op_on)
        s_op_page = page, s_op_frames[page]++, s_op_t = op_now();
}
static void op_mark(int part)
{
    if (s_op_on > 0) {
        const double t = op_now();
        s_op[s_op_page][part] += t - s_op_t, s_op_t = t;
    }
}

static void overlay_frame(void);
void menu_overlay(void *user)
{
    still_machine();
    (void)user;
    const int start = M.arena && M.atlas_ok;   /* "A replay's start" */
    if (start && rs_begin()) {
        /* the camera record put back in the start's frames too, as in every frame (before the next step): left taken
         * through the cover, the record kept at PLAY (the demo's with the menu's camera in it: the demo's seat, and the
         * outside kind, +0xA8 2, which is the game's camera of a racer who has finished) was laid into the replay's own
         * camera once the cover had blended away, half a second after GO: the replay opened on a finished racer's
         * camera, circling the machine and changing view */
        put_back();
        return;
    }
    overlay_frame();
    if (start)
        rs_end();
}
/* the drive's rewind as the program reads it (app_core.h app_core_drive_view; weak: a menu built without the app has
 * none): its moments for Practice's timeline, its countdown's figure, its save; *standing while the picture stands at an
 * earlier moment or counts down to the resume */
__attribute__((weak)) int app_core_drive_view(uint32_t *first, uint32_t *front, uint32_t *shown, int *mode, uint32_t *figure,
                                              uint32_t *save);
#include "app_core.h"   /* (app_core_practice_view: a practice's moments) */
__attribute__((weak)) int app_core_practice(app_core_practice_view *v);
/* app_core.cpp: a results page of an online race this game raced stands on its timer: the time left to the A pressed
 * for the player, and the page's whole time (weak: the menu's own tests) */
__attribute__((weak)) int app_core_results_clock(int32_t *left_ms, int32_t *total_ms);
__attribute__((weak)) void app_core_practice_seek(uint32_t step);
__attribute__((weak)) void app_core_practice_resume(int now);
__attribute__((weak)) uint32_t app_step_race_clock(void);   /* app_step.c: the shown race's clock (steps) */
static int drive_rewind_view(mpz_view *v, int *standing)
{
    memset(v, 0, sizeof *v);
    *standing = 0;
    int mode = 0;
    uint32_t save = 0xFFFFFFFFu;
    if (!M.on) {   /* a practice's (Solo's race, Practice's): its C-stick's rewind, as the drive's */
        app_core_practice_view pv;
        if (!app_core_practice || !app_core_practice(&pv))
            return 0;
        v->first = pv.first, v->front = pv.front, v->shown = pv.shown, v->figure = pv.figure;
        *standing = pv.held && (pv.paused || pv.figure);
        v->can_save = pv.can_save, save = pv.save;
    } else if (!app_core_drive_view || !app_core_drive_view(&v->first, &v->front, &v->shown, &mode, &v->figure, &save))
        return 0;
    else
        *standing = mode != 0, v->can_save = 1;
    /* the one save (the C-stick's up, a practice's D-pad right): Practice's gold mark on the timeline (menu_pause.c) */
    v->save_on = save != 0xFFFFFFFFu && v->front > v->first;
    v->save_at = save;
    if (v->save_on)
        v->save_along = (float)((double)(save > v->first ? save - v->first : 0) / (double)(v->front - v->first));
    v->shown_s = app_step_race_clock ? (float)app_step_race_clock() / 60.0f : 0;   /* (the memory holds the moment shown) */
    return 1;
}
static int drive_rewind_standing(void)
{
    mpz_view v;
    int standing = 0;
    return drive_rewind_view(&v, &standing) && standing;
}
/* Now playing through a scene load (menu_nowplaying.c mnp_hold; the coordinator, 2026-11-19: one rule for every load):
 * held from the load's start until its new world is whole (app_sceneload_np_held: the HUD's or the page's moment; a drive's
 * load past it while the drive keeps its HUD out), the track followed each frame meanwhile. The menu's own course switch
 * keeps its pages, and the piece goes out and comes back all the same: it names the world's music, and the world on
 * screen is the void and a build until whole */
__attribute__((weak)) int app_sceneload_np_held(void);
static void np_frame(void)
{
    const int held = app_sceneload_np_held && app_sceneload_np_held();
    mnp_hold(s_rs_now, held);
    if (held)
        mnp_track(s_rs_now);
}
/* the driver's tree over a race (the menu off): our parts under the root container `race`, role hud (handbook/driver.md
 * "The tree"); the drive at rest (the menu on) says them at the root, beside its page. Each pair one branch when off */
static void race_in(void)
{
    if (!M.on)
        mt_push_("race", MT_HUD, NULL, 0, 0);
}
static void race_out(void)
{
    if (!M.on)
        mt_pop_();
}
#define RACE_IN() (MT_ON ? race_in() : (void)0)
#define RACE_OUT() (MT_ON ? race_out() : (void)0)
/* the game's HUD's one answer (app/app_hud.h; weak: a menu built without the app has the race's HUD whole) */
__attribute__((weak)) int app_hud_shown(void);
__attribute__((weak)) int app_hud_map(void);
__attribute__((weak)) float app_hud_opacity(void);
static int hud_shown(void) { return app_hud_shown ? app_hud_shown() : 1; }
static int hud_map(void) { return app_hud_map ? app_hud_map() : 1; }
static float hud_opacity(void) { return app_hud_opacity ? app_hud_opacity() : 1.0f; }
static void overlay_frame(void)
{
    np_frame();
    s_drive_drawn = 0;
    if (!M.on || drive_rest()) {
        op_start(PAGES);
        if ((!M.on || drive_rest()) && M.arena && M.atlas_ok && s_cw.phase >= CW_LIVE_KEEP)
            cw_overlay();   /* (a race's own live switch, the drive's: the old race kept, then laid over the new one, fading) */
        put_back();
        const int pause = !M.on && M.arena && M.atlas_ok && mpz_shown(mpz_now());
        const int bar = !M.on && M.arena && M.atlas_ok && !pause && mrb_shown();   /* a replay of the Replays page */
        /* the race's own overlay (our course map): over a race, never under the menu's pages nor with the race's HUD
         * held, as the game's own map was part of that HUD; under the lobby's column over a watched race the game's HUD
         * is off and ours kept (the HUD's one answer, app_hud.h: its map; its opacity, the scene load's fade, its own) */
        /* (a game mode's raw flight, menu.h menu_mode_raw: none of ours either, the map and Now playing; the frame rate stays) */
        const int raw = !M.on && menu_mode_raw && menu_mode_raw();
        const int hud_ours = hud_map() && !raw;
        const int race_own = !M.on && M.arena && M.atlas_ok && menu_race_overlay && hud_ours && menu_race_overlay(0);
        const float saved = M.arena && M.atlas_ok ? saved_amount() : 0;   /* the screenshot key's notice */
        const int told = !M.on && M.arena && M.atlas_ok && mtd_wanted(s_rs_now, MTD_RACE);   /* what the player is told (menu_told.c) */
        /* a game mode's `say` line (draw_mode_say): over a race with its HUD, never under the pause menu */
        /* (raw flight: the running effect's own plate is not drawn either; the name of the next one is. The owner, 2026-12-13) */
        const int said_now = !M.on && M.arena && M.atlas_ok && !pause && hud_shown() && mode_say_frame(s_rs_now);
        const int said = said_now && !(raw && !(menu_mode_next && menu_mode_next()));
        const int lids = !M.on && M.arena && M.atlas_ok && !pause && mode_look_frame(s_rs_now);
        const int board = !M.on && M.arena && M.atlas_ok && !pause && hud_shown() && mode_board_frame();
        const int hold = !M.on && M.arena && M.atlas_ok && !pause && mode_hold_frame(s_rs_now);   /* a mode's wait before the start */
        /* the drive at rest, or a practice's race with its HUD and no pause menu: the C-stick rewind's hint, timeline,
         * figure (README "Rewinding with the C-stick") */
        app_core_practice_view prv;
        const int drive = M.arena && M.atlas_ok &&
                          (M.on || (!pause && hud_shown() && app_core_practice && app_core_practice(&prv)));
        mpz_view dv;
        int dv_ok = 0, standing = 0;
        if (drive)
            dv_ok = drive_rewind_view(&dv, &standing);
        s_drive_drawn = dv_ok;
        const mpz_view *dvp = dv_ok ? &dv : NULL;
        /* the hint's "◀ ▶ Course" (section "The D-pad's course"): the menu's drive, a pad's, its D-pad not the game's */
        const int dc_hint = drive && M.on && menu_demo_chosen && !menu_glyphs_keyboard() && dc_drive_ok() &&
                            menu_pad_hint(PO_DRIVE, MENU_BTN_DLEFT | MENU_BTN_DRIGHT);   /* (the D-pad the drive's now) */
        /* (the lobby's drive while the AI has the seat, a sheet up or its race asked: no rewind to offer) */
        /* (the rewind's hint while the C-stick is the rewind's: none while the AI has the lobby's drive, a sheet up or
         * its race asked; app_padowner.c) */
        const float drive_hint_a = (drive && menu_pad_hint(PO_REWIND, MENU_BTN_CLEFT | MENU_BTN_CRIGHT) ? 1.0f : 0.0f) *
                                   hud_opacity();   /* (it comes and goes with the HUD: its opacity the HUD's one answer's, app_hud.h) */
        /* START, the drive's way back (render1-vk173, flow-map.md session 3): ONE hint for every drive, the drive's own
         * row's (menu_pause.c), worded by where START goes back to (drive_end: the lobby's column or the main page) */
        const char *drive_back = M.drive_home == PAGE_LOBBY ? "Lobby" : "Back";
        const float drive_back_a = (drive && menu_pad_hint(PO_DRIVE, MENU_BTN_START) ? 1.0f : 0.0f) * hud_opacity();
        {
            static int was = -1;
            if (drive && M.on && dc_hint != was) {
                fprintf(stderr, "menu: D-pad course in the drive: %s\n",
                        dc_hint ? "on (the hint says Course)"
                        : dc_lobby_holds() ? "off (the lobby's course is drawn: no Course)"
                        : s_dc_game ? "off (the game's setup has the D-pad: no Course)"
                        : "off (no pad, or the keyboard's glyphs: no Course)");
                was = dc_hint;
            }
        }
        /* the pointer's asks while it stands (the timeline dragged, "A Resume", the L and R glyphs): to the core's seek
         * and resume, the drive's and a practice's alike (a place on the timeline; practice_session.cpp Frame) */
        double ask_seek;
        int ask_resume, ask_by;
        if (dv_ok && standing && mpz_drive_asked(&ask_seek, &ask_resume, &ask_by)) {
            if (ask_by != 0) {
                const long to = (long)dv.shown + ask_by;
                ask_seek = to < (long)dv.first ? dv.first : to > (long)dv.front ? dv.front : (double)to;
            }
            if (ask_seek >= 0 && app_core_practice_seek)
                app_core_practice_seek((uint32_t)ask_seek);
            if (ask_resume && app_core_practice_resume)
                app_core_practice_resume(0);
        }
        const int chat = M.arena && M.atlas_ok && ms_box_wanted();   /* the chat box over the race (menu_social.c) */
        const int lobbycol = !M.on && M.arena && M.atlas_ok && !pause && ml_watch_shown();   /* the lobby page C's column */
        int32_t res_left = 0, res_total = 0;               /* a results page's clock (menu_lobby.c ml_results_clock; never on
                                                            * Piconet TV: nobody presses A there) */
        const int resclock = !M.on && !menu_tv && M.arena && M.atlas_ok && !pause && app_core_results_clock
                             && app_core_results_clock(&res_left, &res_total) && res_total > 0;
        {
            static int was = -1;
            static int32_t was_total;
            if (resclock != was || (resclock && res_total != was_total)) {
                if (resclock)
                    fprintf(stderr, "menu: the results' clock shows: %d of %d ms\n", (int)res_left, (int)res_total);
                else if (was > 0)
                    fprintf(stderr, "menu: the results' clock is off\n");
                was = resclock, was_total = res_total;
            }
        }
        const int playing = M.arena && M.atlas_ok && (M.on || hud_ours);   /* Now playing: the drive, a race's view with its HUD */
        /* (the name tags are drawn before the game's HUD, not here: menu_hud_piece) */
        if (M.arena && M.atlas_ok && (opt_hud_wanted() || pause || bar || race_own || saved > 0.002f || told || chat || drive || playing || lobbycol || resclock || said || lids || board || hold)) {   /* over the race: the map, the frame rate, the inputs */
            menu_gx_frame f;
            memset(&f, 0, sizeof f);
            menu_projection(f.proj);
            if (pause || bar || drive)                     /* the main page's dark backing hugging the words (owner 11-15) */
                f.halo = getenv("MENU_HALO") ? (float)atof(getenv("MENU_HALO")) : MT.halo;
            menu_gx_copy_ctx((M.on ? 1 : 0) | (pause ? 2 : 0) | (bar ? 4 : 0) | (drive ? 8 : 0) | (race_own ? 16 : 0));
            menu_gx_begin(&f);
            pc_start();
            if (M.on)                                      /* (the drive at rest: the menu's page; a race's: none) */
                mt_page(s_page_key[tree_page()], tree_changing());
            if (f.halo > 0) {                              /* (as the pages: the words once as the backing's mask; its clear */
                menu_gx_halo_begin();                      /*  is drawn in begin's flat space, so before any projection) */
                if (drive)
                    mpz_draw_drive(M.on ? M.now : s_rs_now, M.aspect, M.picture_width, dvp, standing, drive_hint_a, dc_hint,
                               drive_back, drive_back_a);
                else if (pause)
                    mpz_draw(mpz_now(), M.aspect, M.picture_width);
                else
                    mrb_draw(M.aspect, M.picture_width);
                if (s_nq)
                    flush();
                menu_gx_halo_end();
            }
            pc_mark(PC_HALO);
            menu_gx_load_projection(f.proj);
            if (race_own) {                                /* the course map (menu.h menu_race_overlay): under the rest */
                menu_gx_2d();
                menu_race_overlay(1);
                if (MT_ON) {                               /* (the map's square is the core's: no rect of ours) */
                    race_in();
                    mt_node_("map", MT_HUD, NULL, 0, 0, NULL);
                    race_out();
                }
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_MAP);
            if (said || lids || board || hold) {   /* a game mode's board, its look (draw_mode_look) over that, its `say` line over all */
                RACE_IN();
                if (board && !hold)
                    draw_mode_board();
                if (lids)
                    draw_mode_look();
                if (said)
                    draw_mode_say();
                if (hold)
                    draw_mode_hold(s_rs_now);
                RACE_OUT();
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            if (pause) {                                   /* the pause menu (menu_pause.c): flat, fixed to the view */
                mpz_draw(mpz_now(), M.aspect, M.picture_width);
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_PAUSE);
            if (bar) {                                     /* its bar, tower and card (menu_replaybar.c): flat */
                mrb_draw(M.aspect, M.picture_width);
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_BAR);
            if (lobbycol) {                                /* the lobby page C over a watched race (menu_lobby.c) */
                RACE_IN();
                mt_push("lobby", MT_PANEL, NULL, 0, 0);   /* (race/lobby/...: the column's own nodes, as its page's) */
                ml_watch_draw(M.aspect, M.picture_width);
                mt_pop();
                RACE_OUT();
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_LOBBY);
            if (drive) {                                   /* (README "Rewinding the drive") */
                mpz_draw_drive(M.on ? M.now : s_rs_now, M.aspect, M.picture_width, dvp, standing, drive_hint_a, dc_hint,
                               drive_back, drive_back_a);
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_DRIVE);
            if (drive && M.on && lobby_drive()) {          /* the lobby's drive: its slim strip, a sheet over it (section
                                                            * "Driving in the lobby") */
                lobby_drive_draw(1, 1);
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_LOBBY_DRIVE);
            if (resclock) {                                /* the results page's timer: a ring draining round A */
                ml_results_clock(res_left, res_total, M.aspect, M.picture_width);
                if (MT_ON) {                               /* (a ring, no number: its value the time left of the whole) */
                    race_in();
                    mt_node_("results_clock", MT_METER, NULL, 0, 0, mt_k("%d/%d", (int)res_left, (int)res_total));
                    race_out();
                }
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_CLOCK);
            if (saved > 0.002f) {
                draw_saved(saved);
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_SAVED);
            if (drive && M.on) {                           /* the D-pad's course picked while driving */
                draw_course_picked();
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_PICKED);
            if (playing) {                                 /* the drive at rest, a race, Practice, a replay: its fixed box,
                                                            * a race's chip alone (menu_nowplaying.c) */
                RACE_IN();
                mnp_draw(s_rs_now, M.aspect, M.picture_width, M.on ? 1 : 3, 0, 0, 0);
                RACE_OUT();
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_PLAYING);
            if (told) {                                    /* (the menu's clock stands in a race: the replay start's runs) */
                mtd_draw(s_rs_now, M.aspect, M.picture_width, 0, MTD_RACE, 1);
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_TOLD);
            if (mctl_note_wanted()) {                      /* a controller's note: port 1 taken (menu_ctl.c) */
                mctl_note_draw(s_rs_now, M.aspect, M.picture_width, 1);
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
            }
            pc_mark(PC_PAD);
            if (opt_hud_wanted()) {
                RACE_IN();
                opt_hud_draw(M.aspect, M.picture_width, 0);
                RACE_OUT();
            }
            pc_mark(PC_HUD);
            if (chat) {                                    /* the race's chat (its zone above the course map): last of
                                                            * the interface over the race, over everything (chat-072) */
                if (s_nq)
                    flush();
                menu_gx_3d();
                menu_gx_load_projection(f.proj);
                ms_box_draw(M.aspect, M.picture_width);   /* (one drawing for the pages and the race) */
            }
            menu_gx_end();
            pc_mark(PC_CHAT);
        }
        op_mark(OP_RACE);
        return;
    }
    /* A frame with no view of ours (the game drew no race view, or its own camera's path) still gets the menu, from
     * the last view's camera (the menu is placed in the machine's frame, not the world's): the menu is our layer
     * and never blinks with the race. Seen at each demo course switch: the new course's first field is the game's
     * own black one, with no view, and the menu was gone for that field. Before any view: nothing. */
    if (!M.overridden && !M.viewed)
        return;
    op_start(M.page < PAGES ? M.page : 0);
    {
        /* the Garage's scene under the menu (menu_garage.c), from the menu's camera in the machine's frame */
        const float amount = room_amount();
        garage_music(amount);
        M.room_drawn = 0, M.room_depth = 0;
        if (amount > 0) {
            float loc[3], look[3], sh;
            camera_now(loc, look, &sh);
            memcpy(M.room_loc, loc, 12), memcpy(M.room_look, look, 12);
            M.room_spin = s_spin, M.room_scale = M.scale_now, M.room_drawn = 1;
            M.room_depth = garage_draw(loc, look, TAN_HALF_HFOV, M.aspect, M.shift_now, amount, s_spin, M.scale_now)
                           ? M.scale_now : 0;
        }
        /* the world is drawn (the race behind, the room over it): the one motion blur here (gfx.h gfx_post_point), before
         * the menu's own layers */
        gfx_post_point();
        op_mark(OP_ROOM);
        /* CHOOSE's machines made from the menu's start, so the Garage opens on them (garage_thumbs_make's tile in
         * the picture's corner, laid back) */
        if (M.now > 2.0)
            gui_thumbs(M.now);
        garage_thumbs_make();
        op_mark(OP_THUMBS);
    }
    cw_overlay();
    pip_overlay();
    op_mark(OP_LAYERS);
    menu_gx_frame f;
    memset(&f, 0, sizeof f);
    menu_projection(f.proj);
    /* the race behind stays as the game draws it (the owner, 2026-11-14: no blur); the words get a dark backing */
    f.halo = MT.halo;                                      /* 0.72 */
    const char *e;
    if ((e = getenv("MENU_HALO")))                         /* tests: the backing's strength (0: none) */
        f.halo = (float)atof(e);
    if (app_sceneload_pages)
        f.halo *= (float)app_sceneload_pages();            /* (a scene load's way out: the backing goes with the pages) */
    menu_gx_copy_ctx(0x100 | (int)M.page);
    menu_gx_begin(&f);
    mt_page(s_page_key[tree_page()], tree_changing());
    if (f.halo > 0) {
        menu_gx_halo_begin();
        draw_menu();
        menu_gx_halo_end();
    } else
        menu_gx_load_projection(f.proj);
    op_mark(OP_HALO);
    draw_menu();
    op_mark(OP_MENU);
    if (s_nq)
        flush();
    op_mark(OP_FLUSH);
    /* Now playing (menu_nowplaying.c), under it: on every menu screen, the title view, the drive and Course & Music
     * too (the owner, 2026-11-19: "on all screens constantly showing"); under Course & Music a chip at rest beside its
     * strip, never opened by its previews; on the main page at rest a click on it opens Course & Music's MUSIC tab */
    mnp_draw(s_rs_now, M.aspect, M.picture_width, mpk_music_open() ? 2 : 1, room_amount(),
             M.page == PAGE_MAIN && !M.tr_on && M.pending_to < 0 && !mpk_open_now() && mcf_asking() < 0 && !ms_typing(),
             s_np_over);
    mtd_draw(M.now, M.aspect, M.picture_width, mnp_bottom(), (M.tr_on ? M.tr_to : M.page) == PAGE_ONLINE ? MTD_ONLINE : online_page(M.tr_on ? M.tr_to : M.page) || (M.tr_on ? M.tr_to : M.page) == PAGE_CUSTOM ? MTD_PAGE : MTD_NONE, !title_shown() && !drive_side());   /* what the player is told (menu_told.c) */
    if (mctl_note_wanted())                                /* a controller's note: port 1 taken (menu_ctl.c) */
        mctl_note_draw(M.now, M.aspect, M.picture_width, 0);
    draw_saved(saved_amount());                            /* "Screenshot saved" at the bottom's middle */
    draw_course_picked();                                  /* the D-pad's course, a line above it */
    menu_gx_3d();
    op_mark(OP_STRIPS);
    if (opt_hud_wanted()) {
        if (s_nq)
            flush();
        opt_hud_draw(M.aspect, M.picture_width, 1);
        menu_gx_3d();
    }
    if (s_nq)
        flush();
    ms_box_draw(M.aspect, M.picture_width);                /* the chat box: last of the interface, over everything */
    menu_gx_3d();
    menu_gx_test_draw();                                  /* the draw layer's test page (MENU_GX_TEST=1) */
    mui_test_draw(M.aspect, M.picture_width);              /* the online pieces' test page (MENU_TEXT_TEST=1) */
    menu_tune_draw();                                      /* the F1 panel, when open */
    op_mark(OP_HUD);
    menu_gx_end();
    op_mark(OP_END);
    if (menu_debug_env()) {                                /* did the drawn matrix move after the view was made? */
        const uint32_t m = sim_img_machine(menu_seat());
        float d = 0;
        for (int i = 0; i < 12; i++)
            d = fmaxf(d, fabsf(sim_gf(m + 0x14C + 4u * (uint32_t)i) - M.drawn[i]));
        fprintf(stderr, "menu: the machine's matrix moved %.5f between the view and the overlay\n", d);
    }
    put_back();
}

/* the pages' numbers, for menu_tune.c (menu-tune.txt, the F1 panel): each its own default */
static void menu_tune_pages(void)
{
    static const char *const name[PAGES] = {"main", "solo", "garage", "parts", "race", "after", "options", "title", "drive"};
    for (int pg = 0; pg < PAGE_TITLE; pg++) {             /* (the title view's numbers: title.*, below) */
        page_t *p = &s_pages[pg];
        char k[48];
#define TUNE(field, v, n, lo, hi, help) snprintf(k, sizeof k, "%s.%s", name[pg], field), menu_tune_float(k, v, n, lo, hi, help)
        TUNE("camera", p->cam, 3, 0, 0, "the camera, the machine's frame (Blender units, Z up)");
        TUNE("look", p->look, 3, 0, 0, "where the camera looks");
        TUNE("shift", &p->shift, 1, -0.6f, 0.6f, "the lens shift (the machine to the side)");
        TUNE("list_at", p->menu_at, 3, 0, 0, "the list's place in the camera's frame");
        TUNE("list_turn", &p->menu_yaw, 1, -90, 90, "the list's turn, degrees");
        TUNE("list_scale", &p->menu_scale, 1, 0.05f, 0.6f, "the list's scale");
        TUNE("row_gap", &p->gap, 1, 0.2f, 2, "between rows");
        TUNE("word_size", &p->word_size, 1, 0.1f, 1, "the words' size");
        TUNE("word_at", &p->word_u, 1, -1, 1, "the words' start");
        TUNE("word_dz", &p->word_dz, 1, -0.5f, 0.5f, "the words' height in their row");
        TUNE("desc_size", &p->desc_size, 1, 0, 0.5f, "the descriptions' size (Solo)");
        TUNE("desc_at", &p->desc_u, 1, -1, 1, "the descriptions' start");
        TUNE("desc_dz", &p->desc_dz, 1, -0.5f, 0.5f, "the descriptions' height in their row");
        TUNE("plate_h", &p->plate_h, 1, 0.2f, 2, "the plate's height");
        TUNE("plate_pad", &p->plate_extra, 1, 0, 2, "the plate's length past its words");
        if (p->title) {
            TUNE("title_size", &p->title_size, 1, 0.1f, 2, "the title's size");
            TUNE("title_at", p->title_at, 3, 0, 0, "the title's place in the camera's frame (16:9; its height kept as a share of the picture's)");
            TUNE("title_turn", &p->title_yaw, 1, -90, 90, "the title's turn, degrees");
            TUNE("title_scale", &p->title_scale, 1, 0.1f, 2, "the title's scale");
        }
        if (pg == PAGE_MAIN)
            TUNE("logo", s_logo, 2, 0, 0, "the game's logo in the title's place: its width (the title's units), and 0 turned in 3D or 1 flat to the view");
        TUNE("follow", &p->follow, 1, 0, 1, "the camera's follow: 1 smoothed, 0 fixed to the machine's drawn frame");
        if (p->parent >= 0) {
            TUNE("anchor_at", p->anchor_at, 3, 0, 0, "the chosen word's place on this page, the camera's frame");
            TUNE("anchor_turn", &p->anchor_yaw, 1, -90, 90, "the chosen word's turn, degrees");
            TUNE("anchor_scale", &p->anchor_scale, 1, 0.05f, 0.6f, "the chosen word's scale");
        }
#undef TUNE
    }
    menu_tune_float("title.art", &s_title[0], 1, 0.3f, 2, "the game's logo, PRESS START and copyright: their size (1: the game's own, by the picture's height)");
    menu_tune_float("title.keys", &s_title[1], 3, 0, 0, "the keys line: its gap below PRESS START (share of the picture's height), its capitals' height (pixels of 1080), its strength (0..1)");
    menu_tune_float("title.fly_s", &s_title[4], 2, 0.2f, 6, "s: START's flight to the machine when the TV camera is near, and far");
    menu_tune_float("title.reach", &s_title[6], 2, 0.5f, 2000, "near and far (Blender units from the TV camera to the machine)");
    menu_tune_float("title.ease", &s_title[8], 4, 0, 1, "the flight's easing (cubic bezier x1 y1 x2 y2)");
    menu_tune_float("title.words", &s_title[12], 2, 0.05f, 2, "s: the logo and prompt leave on START, come back on Back");
    menu_tune_float("title.turn", &s_title[14], 1, 1, 20, "the flight swings round the machine only within this many times the main page camera's distance (further out it closes in along the TV camera's line of sight)");
    menu_tune_float("garage.sweep_s", &s_sweep[0], 1, 0.2f, 4, "s: the camera's sweep into the Garage and out");
    menu_tune_float("garage.turns", &s_sweep[1], 1, 0, 3, "whole turns around the machine on top of the way to the pose");
    menu_tune_float("garage.ease", &s_sweep[2], 4, 0, 1, "the sweep's easing (cubic bezier x1 y1 x2 y2)");
    menu_tune_float("garage.blend", &s_sweep[6], 2, 0, 1, "the race to the room: start and end, shares of the sweep's time");
    menu_tune_float("garage.spin", &s_sweep[8], 1, 0, 120, "the turntable, degrees a second");
    gui_tune();
    opt_tune();
    prk_tune();
    mr_tune();
    mc_tune();
    mcl_tune();
    menu_tune_float("follow.pos_s", &s_follow[0], 1, 0.01f, 1, "s: the camera's place follows the machine's this smoothly");
    menu_tune_float("follow.turn_s", &s_follow[1], 1, 0.01f, 1, "s: the camera's pitch and roll follow the machine's this smoothly");
    menu_tune_float("follow.yaw_s", &s_follow[2], 1, 0.01f, 1, "s: the camera's heading follows the machine's this smoothly");
    menu_tune_float("follow.max_off", &s_follow[3], 1, 0, 3, "the machine's place in the picture moves at most this far (Blender units)");
    menu_tune_float("follow.max_turn", &s_follow[4], 1, 0, 90, "degrees: the camera's turn lags the machine's at most this far");
    menu_tune_float("follow.max_drop", &s_follow[5], 1, 0, 3, "the camera sits at most this far below the fixed camera's place (Blender units): out of the road");
    menu_tune_float("road.on", &s_road[0], 1, 0, 1, "1: the camera rides the road (its frame the road's under the machine); 0: the machine's smoothed (follow.*)");
    menu_tune_float("road.turn_s", &s_road[1], 1, 0.01f, 1, "s: the camera's pitch and roll follow the road's this smoothly");
    menu_tune_float("road.yaw_s", &s_road[2], 1, 0.01f, 2, "s: the camera's heading follows this smoothly");
    menu_tune_float("road.height_s", &s_road[3], 1, 0.01f, 2, "s: the machine's height over the road is followed this smoothly (its bounce stays in the picture)");
    menu_tune_float("road.air_s", &s_road[4], 1, 0.01f, 2, "s: in the air the camera rejoins the machine over this");
    menu_tune_float("road.max_off", &s_road[5], 1, 0, 3, "the bounce taken out is at most this (Blender units)");
    menu_tune_float("road.max_turn", &s_road[6], 1, 0, 90, "degrees: the camera's frame is never turned further than this from the road's");
    menu_tune_float("road.h_lo", &s_road[7], 1, 0, 50, "Blender units over the road: below this the camera's up is the road's");
    menu_tune_float("road.h_hi", &s_road[8], 1, 0, 100, "Blender units over the road: above this (a jump) the camera's up is the machine's");
    menu_tune_float("road.heading", &s_road[9], 1, 0, 1, "0..1: how much of the machine's heading against the course's the camera turns with");
    menu_tune_float("road.floor", &s_road[10], 1, 0, 3, "the camera's eye is kept this far over the road under the machine (Blender units)");
}

/* (tags-2) THE NAME TAGS' PLACE IN THE FRAME (gfx.h gfx_set_hud_piece): right after the post point, so after the world and its
 * motion blur (a tag is never blurred) and before the game's HUD and all of ours (the course map, the frame rate, the chat, a
 * mode's HUD): the lap time and the place icons' 2D come over a tag, as the old routine drew its tags before the HUD. The tags
 * (menu_tags.c; app/app_tags.h decides them) are drawn in a piece of their own (menu_gx_piece_begin), each name at its anchor's
 * depth in the scene (a wall in front hides it), a mode's tag through walls */
static void menu_hud_piece(void)
{
    if (!M.arena || !M.atlas_ok || mtg_take() <= 0 || !menu_gx_piece_begin())
        return;
    const unsigned long long n0 = menu_gx_begins();
    mtg_draw(M.aspect, M.picture_width);
    if (s_nq)
        flush();
    menu_gx_piece_end();
    if (s_op_on > 0)
        s_pc[PC_TAGS] += menu_gx_begins() - n0;
}

int menu_init(sim_arena *a, const menu_config *c)
{
    memset(&M, 0, sizeof M);
    M.arena = a;
    gfx_set_post_owner(menu_posts);
    gfx_set_hud_piece(menu_hud_piece);
    M.picture_width = c->picture_width;
    M.pending_to = -1;
    M.press_page = -1;
    M.fly_tan = -1;
    M.title_on = c->title;
    if (M.title_on) {                                      /* the title view first (README.md "The title screen") */
        M.page = PAGE_TITLE;
        sim_demo_camera(1), sim_demo_music(1);
    }
    if (menu_font_bake(c->font_dir ? c->font_dir : ".", &M.atlas) != 0)
        return -1;
    if (menu_gx_init(&M.atlas) != 0)
        return -1;
    free(M.atlas.linear);
    M.atlas.linear = 0;
    if (garage_init() != 0)
        fprintf(stderr, "menu: the Garage's scene did not load\n");
    title_art_load();                                      /* the game's logo from the disc: the title view's and the main
                                                            * page's (none: the title without it, the main page's PICONET) */
    if (menu_demo_chosen)                                  /* the demo picker: the disc's tracks, the kept choice */
        mpk_init(c->demo_course, c->demo_music);
    s_pages[PAGE_SOLO].rows = SOLO_SHOWN;                  /* Solo's rows: the ones shown (s_solo_rows) */
    for (int i = 0; i < SOLO_SHOWN; i++)
        s_pages[PAGE_SOLO].row[i] = s_solo_all[s_solo_rows[i]];
    for (int pg = 0; pg < PAGES; pg++) {
        set_hover(pg, pg == PAGE_SOLO ? solo_rest() : 0, 0);
        M.hv_from_y[pg] = row_z(&s_pages[pg], 0);
        M.hv_from_w[pg] = word_width(&s_pages[pg], 0) + s_pages[pg].plate_extra;
        M.hv_amt_from[pg][0] = 1;
    }
    static int tuned;
    if (!tuned)
        menu_tune_pages(), menu_tune_start(c->font_dir), tuned = 1;
    M.on = 1, M.atlas_ok = 1;
    return 0;
}

/* the program's mode list changed (app_modes_frame): Practice's page reads it again */
void menu_modes_changed(void) { prk_modes_changed(); mcl_modes_changed(); }
