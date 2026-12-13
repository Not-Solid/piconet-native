/* gfx_frame.c: the drawing halves of a frame, as the decomp has them (handbook/gfx.md, "The frame"). gfx_frame_begin and
 * gfx_draw_frame are the test program's (tools/gfxrun.c): the native program runs the game's own _prolog and fn_1_37AA8,
 * and its app-sites.tsv rows call the hooks here (gfx_run_view_hook, gfx_run_overlay_hook, gfx_run_frame_layers) at the
 * same places as draw_body below. Only the drawing:
 * what the loop also does that is not drawing (the input layer, the mode machine, the step, the frame counters, the
 * timing words and OSReport of a late GPU) is the loop's (stage 3a) or the step's (stage 2).
 *
 *   gfx_frame_begin   _prolog's loop from the top: GXClearGPMetric, fn_8006FD1C (the draw-done of the frame before
 *                     and the FIFO's swap), fn_1_D31AC, fn_1_A8FA0, fn_1_4F724, fn_1_54320, fn_8000659C
 *   gfx_draw_frame    fn_1_37AA8 from 0x37C1C (after the step and the race clock): fn_1_3CC4, the draw manager per
 *                     viewport, the HUD, the game's own replay strip, fn_1_C6F8C; then _prolog after the mode
 *                     machine fn_1_ECC: the ordered draws fn_1_545B8 to the frame end fn_8006FEFC, without the
 *                     sound's frame fn_1_A0214 and the heap's delayed frees fn_1_4928 (the game calls them after
 *                     fn_1_545B8 and before fn_1_9E1D0; they draw nothing, the loop calls them)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "sim_image.h"
#include "sim_arena.h"
#include "sim_step.h"
#include "gfx.h"
#include "gfx_internal.h"
#include "portable_devices.h"

typedef int32_t s32;
typedef uint32_t u32;
typedef float f32;

/* the decomp's functions, as the generated tree declares them */
extern void GXClearGPMetric(void);
extern void fn_8006FD1C(void);
extern void fn_1_D31AC(void);
extern void fn_1_A8FA0(void);
extern void fn_1_4F724(void);
extern u32 fn_1_54320(void);
extern void fn_8000659C(void);

extern void fn_1_3CC4(void);
extern u32 fn_1_435C(u32);
extern uint8_t fn_1_8DB94(void);     /* a u8 (car.c), as the definition returns it: research/unprototyped-calls.md B5 */
extern void fn_1_106EB0(void *);
extern void *fn_1_86254(s32 index);
extern s32 camera_get_flags(void);
extern void camera_update(void);
extern uint8_t fn_1_58C4(void);      /* a u8 (alloc.c), as the definition returns it */
extern u32 fn_1_5948(u32);
extern void fn_1_9A770(void);
extern void fn_1_C7224(void);
extern void fn_1_407C(void);
extern u32 fn_1_627C(u32);
extern void fn_1_C6F8C(void);

extern void fn_1_545B8(void);
extern void fn_1_76218(s32);
extern void fn_1_728B0(void);
extern void fn_1_B6B28(void);
extern u32 *fn_1_FB870(void);
extern void fn_1_FC40C(void);
extern void fn_1_FC410(void);
extern void fn_1_79654(void);
extern void fn_1_4DE44(void);
extern void fn_1_4DEC0(void);
extern void fn_1_4FD64(void);
extern void fn_8006CD50(void);
extern void fn_8006CDA8(void);
extern void fn_1_A9250(int);
extern void fn_1_D3144(void);
extern void fn_1_D3178(void);
extern void fn_1_A6E68(void);
extern u32 fn_1_D0D88(void);
extern s32 fn_8006FDEC(void);
extern void fn_1_D0E74(void);
extern void fn_1_D0F60(void);
extern void fn_80007C60(s32);
extern void fn_1_D3474(void);
extern void fn_1_9E1D0(void);
extern void fn_8006FEFC(void);

void ppc_fpenv_enter(void);
void ppc_fpenv_leave(void);

#define G_HUD_OFF SIM_BSS(0x3C10)        /* G+0x10, a byte (fn_1_37AA8 reads it so): the HUD is not drawn while set */
#define DRAW_MANAGER SIM_BSS(0x25CA4)    /* G+0x220A4 */
#define BSS_960 SIM_BSS(0x960)
#define BSS_968 SIM_BSS(0x968)
#define BSS_96A SIM_BSS(0x96A)
#define BSS_6F600 SIM_BSS(0x6F600)
#define BSS_7180C SIM_BSS(0x7180C)
#define G_801A66BB 0x801A66BBu           /* set: the frame draws no 2D layers */

static sim_arena *s_arena;
void gfx_frame_use(sim_arena *a) { s_arena = a; }

static void on_stack(void (*fn)(void *), void *arg)
{
    ppc_fpenv_enter();
    sim_call_on_stack(sim_stack_top(s_arena), fn, arg);
    ppc_fpenv_leave();
}

static void begin_body(void *unused)
{
    (void)unused;
    GXClearGPMetric();
    fn_8006FD1C();
    fn_1_D31AC();
    fn_1_A8FA0();
    fn_1_4F724();
    fn_1_54320();
    fn_8000659C();
}

void gfx_frame_begin(void)
{
    gfx_dev_debug("begin in");
    on_stack(begin_body, 0);
    gfx_gpu_run();
    gfx_dev_debug("begin out");
}

/* fn_1_37AA8's strip of the game's own replay (the rule's 0x800000 replay before the race, 0x800 shown): not drawn
 * natively; the native step stops on that rule bit too (sim_frame.c frame_flow_guard), so no race of ours meets it */
static void replay_strip(void)
{
    const u32 rule = sim_g32(SIM_R);
    const int16_t s960 = (int16_t)sim_g16(BSS_960);
    if ((rule & 0x800000u) && (int16_t)sim_g16(SIM_PHASE) < 0x2A && (rule & 0x800u) && s960 != 0xC && s960 != 0xA)
        sim_missing("gfx_draw_frame: the game's own replay strip (rule 0x800000) is not drawn natively");
}

static gfx_view_fn s_view_hook;
static void *s_view_user;
void gfx_set_view_hook(gfx_view_fn fn, void *user) { s_view_hook = fn, s_view_user = user; }
static gfx_overlay_fn s_overlay_hook;
static void post_frame_begin(void);   /* (the motion blur's frame start: below) */
static void *s_overlay_user;
void gfx_set_overlay_hook(gfx_overlay_fn fn, void *user) { s_overlay_hook = fn, s_overlay_user = user; }
/* The joined program (port/native/app) runs the game's own frame, not gfx_draw_frame: app-sites.tsv calls these at
 * the same places of the game's code (fn_1_37AA8's viewport loop, _prolog's loop between fn_1_9E1D0 and fn_8006FEFC) */
/* the shown race's drawing's start (gfx.h gfx_set_frame_layers): the other races' layers before its own draws */
static void (*s_frame_layers)(void);
void gfx_set_frame_layers(void (*fn)(void)) { s_frame_layers = fn; }
/* the outgoing race's view (gfx.h gfx_set_layer_view_hook): its own camera, set in its game camera before its draws */
static gfx_view_fn s_layer_view_hook;
void gfx_set_layer_view_hook(gfx_view_fn fn) { s_layer_view_hook = fn; }
/* (the joined program's: app-sites.tsv calls it at fn_1_37AA8's draw half's start, before fn_1_3CC4, as draw_body) */
int gfx_split_on;
unsigned long long gfx_split_at[5], gfx_split_ours[4];
unsigned long long gfx_split_ours_now(void)
{
    extern unsigned long long gfx_imm_cyc, gfx_imm_vcyc, sim_b5_cyc[10];
    unsigned long long v = gfx_pk_cyc[0] + gfx_pk_cyc[1] + gfx_imm_cyc + gfx_imm_vcyc;
    for (int i = 0; i < 8; i++)
        v += sim_b5_cyc[i];
    return v;
}
void gfx_run_frame_layers(void)
{
    if (gfx_split_on && !gfx_background)
        gfx_split_at[0] = sim_split_tsc(), gfx_split_ours[0] = gfx_split_ours_now();
    gfx_fzr_frame_mark(GFX_FRAME_START);   /* (render1-vk111: the frame's start, no packet) every race's, in its own stream */
    if (!gfx_background)
        post_frame_begin();
    if (s_frame_layers && !gfx_background)
        s_frame_layers();
}
static gfx_view_fn s_view_watch;
void gfx_set_view_watch(gfx_view_fn fn) { s_view_watch = fn; }
static void (*s_mirror_seen)(uint32_t viewport);   /* (Mirror mode: below, gfx_set_mirror) */
void gfx_run_view_hook(uint32_t viewport, int when)
{
    if (when == 0)
        gfx_fzr_frame_mark(GFX_FRAME_VIEW);   /* (render1-vk111: no VIEW packet) after fn_1_5948 set the view up: the run closed */
    if (gfx_background) {   /* (a background race: only the live fade's outgoing one has a view, its own camera's) */
        if (gfx_layer == 1 && s_layer_view_hook)
            s_layer_view_hook(s_view_user, viewport, when);
        return;
    }
    if (s_view_hook)
        s_view_hook(s_view_user, viewport, when);
    if (s_view_watch)
        s_view_watch(0, viewport, when);
    if (when == 0 && s_mirror_seen)   /* (Mirror mode: the shown race's views this frame, their viewports) */
        s_mirror_seen(viewport);
}
/* ---- THE GAME's HUD (gfx.h gfx_set_hud_owner; app/app_hud.h): one owner's answer a frame, the HUD's pass and its check ---- */
static int s_hud_hidden;
static int (*s_hud_owner)(void);
void gfx_set_hud_owner(int (*owner)(void)) { s_hud_owner = owner; }
/* (read by a view's runner too, DESIGN.md piece B: a word written and read whole; the outgoing race of a live fade draws none) */
int gfx_hud_hidden(void) { return __atomic_load_n(&s_hud_hidden, __ATOMIC_RELAXED) || (gfx_background && gfx_layer == 1); }
static int s_hud_pass;   /* the HUD's pass open (from the post to the overlay's start: gfx_hud_end) */
static int s_hud_piece_now;   /* the HUD's own host piece draws (hud_piece: the name tags, first in the HUD's pass) */
static int s_overlay_now;   /* the overlay's hook runs (overlay_call) */
static unsigned long long s_hud_rows, s_hud_open;   /* THE CHECK: host rows inside the pass; passes never ended */
/* The answer is EVERY shown frame's, a race drawn in it or not: taken at the shown race's drawing's start (post_frame_begin)
 * or, in a frame no race draws (the game's own screens: its Options in the title's place, app_gameopts.c), at the frame's
 * first 2D span (gfx_hud_layer_begin: the main loop's font queue, fn_1_4FD64). Asked once a frame (s_hud_asked, cleared at
 * the frame's end, gfx_run_overlay_hook). Before (render1-vk144 to 0.7.3) only a race's drawing asked: the game's Options
 * kept the last demo frame's "hidden" (the menu over the race) and its whole 2D, every item and text, was drawn with its
 * colour writes off (the owner, 2026-12-01: "Set up in the game ... is just broken": the backdrop alone). */
static int s_hud_asked;
static void hud_ask(void)
{
    if (s_hud_owner)
        __atomic_store_n(&s_hud_hidden, s_hud_owner() ? 1 : 0, __ATOMIC_RELAXED);
    __atomic_store_n(&s_hud_asked, 1, __ATOMIC_RELAXED);
}
static void hud_frame_begin(void)   /* (the shown race's drawing's start: post_frame_begin) */
{
    if (s_hud_pass) {
        if (s_hud_open++ < 4)
            fprintf(stderr, "gfx: THE HUD CHECK FAILURE: the frame before ended with its HUD's pass open (no HUD's end: the "
                    "picture kept at its post never laid back)\n");
        s_hud_pass = 0;
    }
    hud_ask();
}
static void host_cmd32(unsigned sub, uint32_t a, uint32_t b, int two);
void gfx_hud_end(void)
{
    if (!s_hud_pass || gfx_background)
        return;
    s_hud_pass = 0;
    host_cmd32(0x006A, 0x48554445u, 0, 0);   /* GX_AURORA_HUD_END and its word "HUDE" */
}
void gfx_hud_row(void)
{
    if (s_hud_pass && !s_hud_piece_now && !gfx_background && s_hud_rows++ < 4)
        fprintf(stderr, "gfx: THE HUD CHECK FAILURE: a host row drawn inside the game's HUD's pass (before the HUD's end): the "
                "host's interface held with the HUD\n");
}
void gfx_hud_check_counts(unsigned long long *rows, unsigned long long *open) { *rows = s_hud_rows, *open = s_hud_open; }
/* ---- the motion blur (gfx.h; Aurora's lib/gx/mblur.hpp) */
#define GFX_AURORA_FEATURE_MBLUR 65536u   /* aurora_present.h AURORA_FEATURE_MBLUR (aurora/mblur; 32768 is _DECODED's) */
static int s_motion_blur = GFX_MOTION_BLUR_DEFAULT;   /* Motion Blur (gfx.h): the default until the program's settings say */
/* AURORA_MBLUR=1 in the player's environment: Motion Blur on whatever the settings say (tests and references; the
 * default is off, gfx_motion_blur.h). Read once, before gfx_aurora.c's start sets AURORA_MBLUR=1 for Aurora itself (its
 * look_switches asks this first). */
static int mblur_env(void)   /* the player's AURORA_MBLUR, read once: 1 = "1" (on), 2 = "0..." (no blur), 0 = neither */
{
    static int v = -1;
    if (v < 0)
    {
        const char *e = getenv("AURORA_MBLUR");
        v = !e ? 0 : e[0] == '1' && e[1] == '\0' ? 1 : e[0] == '0' ? 2 : 0;
    }
    return v;
}
int gfx_motion_blur_forced(void) { return mblur_env() == 1; }
void gfx_set_motion_blur(int on)
{
    s_motion_blur = on != 0 || gfx_motion_blur_forced();
    /* Aurora keeps each pixel's motion only while it is on (gfx_aurora.c: before Aurora's start the start's switch says it,
     * AURORA_MBLUR_TARGET; while running the scene's targets are made again without it): off costs what no blur costs */
    gfx_aurora_motion_blur(s_motion_blur);
}
int gfx_motion_blur(void) { return s_motion_blur || gfx_motion_blur_forced(); }
/* ---- Per-pixel lighting (gfx.h; Aurora's lib/gx/look_keys.hpp) */
static int s_per_pixel_lighting;   /* off until the program's settings say */
void gfx_set_per_pixel_lighting(int on)
{
    s_per_pixel_lighting = on != 0;
    gfx_aurora_per_pixel_lighting(s_per_pixel_lighting);   /* (before Aurora's start the start's switch says it: AURORA_PPL) */
}
int gfx_per_pixel_lighting(void) { return s_per_pixel_lighting; }
static const int s_shutters[GFX_MOTION_BLUR_SHUTTER_COUNT] = GFX_MOTION_BLUR_SHUTTERS;
static int s_shutter_ms = GFX_MOTION_BLUR_SHUTTER_DEFAULT;
static int shutter_index(int ms)
{
    int best = 0;
    for (int i = 1; i < GFX_MOTION_BLUR_SHUTTER_COUNT; i++)
        if (abs(s_shutters[i] - ms) < abs(s_shutters[best] - ms))
            best = i;
    return best;
}
void gfx_set_motion_blur_shutter_ms(int ms) { s_shutter_ms = s_shutters[shutter_index(ms)]; }
int gfx_motion_blur_shutter_ms(void) { return s_shutter_ms; }
int gfx_motion_blur_shutter_step(int ms, int step)
{
    int i = shutter_index(ms) + (step > 0 ? 1 : step < 0 ? -1 : 0);
    i = i < 0 ? 0 : i >= GFX_MOTION_BLUR_SHUTTER_COUNT ? GFX_MOTION_BLUR_SHUTTER_COUNT - 1 : i;
    return s_shutters[i];
}
static int (*s_post_owner)(void);
void gfx_set_post_owner(int (*overlay_posts)(void)) { s_post_owner = overlay_posts; }
/* ---- Mirror mode (gfx.h gfx_set_mirror; Aurora's lib/gx/mirror_vk.hpp): the world drawn left and right swapped, carried by
 * GX_AURORA_POST's flags (GXAurora.h GX_AURORA_POST_MIRROR_*), so it comes after the motion blur and before the HUD */
#define GFX_AURORA_FEATURE_MIRROR 32u      /* aurora_present.h AURORA_FEATURE_MIRROR */
#define GFX_POST_MIRROR_SHIFT 8u           /* GXAurora.h GX_AURORA_POST_MIRROR_SHIFT, _MASK 0x300 */
static void (*s_mirror_seen)(uint32_t viewport);
static uint32_t (*s_mirror_columns)(void);
static uint32_t s_mirror_now;              /* this frame's columns (0 none): the shown race's post point says them */
void gfx_set_mirror(void (*seen)(uint32_t viewport), uint32_t (*columns)(void)) { s_mirror_seen = seen, s_mirror_columns = columns; }
int gfx_aurora_has_mirror(void) { return (gfx_aurora_features() & GFX_AURORA_FEATURE_MIRROR) != 0; }
static uint64_t (*s_cut_count)(void);
static uint64_t s_cuts_seen;
void gfx_set_cut_count(uint64_t (*cuts)(void)) { s_cut_count = cuts; }
static int s_cut_asked;
void gfx_motion_cut(void) { s_cut_asked = 1; }
static uint32_t s_still_wanted, s_still_told;
void gfx_motion_still(uint32_t machine) { s_still_wanted = machine; }
static int s_posted;          /* this frame's post is in the stream */
static int mblur_on(void)
{
    static int have = -1;
    if (have < 0 && gfx_aurora_on()) {
        have = (gfx_aurora_features() & GFX_AURORA_FEATURE_MBLUR) != 0;
        fprintf(stderr, "gfx: motion blur: %s\n", have ? "Aurora draws it (GX_AURORA POST)" : "this Aurora has none");
    }
    return have > 0;
}
/* ---- the scene load (gfx.h gfx_set_scene_load; Aurora's lib/gx/sload.cpp, GX_AURORA_SCENE_LOAD 0x007A) ----
 * The host's numbers for this frame, asked at the world's place (the post point) and put in the stream right before
 * GX_AURORA_POST: 0x50, u16 0x007A, u32 size, then the bytes in the host's own order (Aurora reads them back with memcpy on
 * the same machine, as GX_AURORA_FZR's). At most once a frame; a frame without it has none. Only with an Aurora that has
 * AURORA_FEATURE_SCENE_LOAD; never for a background race (no post there). APP_SCENE_LOAD_STREAM_TEST=1 (a test): also with
 * no Aurora at all (a headless run's --stream file and the device's reading: gfx_scene_load_read_counts) */
#define GFX_AURORA_FEATURE_SCENE_LOAD 268435456u   /* aurora_present.h AURORA_FEATURE_SCENE_LOAD */
static const void *(*s_sl_source)(uint32_t *size);
static int s_sl_done;          /* this frame's was asked */
static uint64_t s_sl_sent, s_sl_asked;
void gfx_set_scene_load(const void *(*source)(uint32_t *size)) { s_sl_source = source; }
int gfx_scene_load_on(void)
{
    static int have = -1;
    if (have < 0) {
        if (gfx_aurora_on())
            have = (gfx_aurora_features() & GFX_AURORA_FEATURE_SCENE_LOAD) != 0;
        else {
            const char *t = getenv("APP_SCENE_LOAD_STREAM_TEST");
            have = t && t[0] == '1';
        }
        fprintf(stderr, "gfx: scene load: %s\n", have ? (gfx_aurora_on() ? "Aurora draws it (GX_AURORA_SCENE_LOAD)" :
                "no Aurora: sent for the stream test alone") : "this Aurora has none (nothing sent)");
    }
    return have > 0;
}
void gfx_scene_load_sent_counts(uint64_t *asked, uint64_t *sent) { *asked = s_sl_asked, *sent = s_sl_sent; }
/* (render1-s10e, step 10 (a)(i)) a host command of one or two u32 words: a packet (gfx_fzr.c gfx_fzr_host; render1-vk46: no FIFO copy) */
static void host_cmd32(unsigned sub, uint32_t a, uint32_t b, int two)
{
    const uint8_t c[11] = {0x50, (uint8_t)(sub >> 8), (uint8_t)sub, (uint8_t)(a >> 24), (uint8_t)(a >> 16), (uint8_t)(a >> 8),
                           (uint8_t)a, (uint8_t)(b >> 24), (uint8_t)(b >> 16), (uint8_t)(b >> 8), (uint8_t)b};
    gfx_fzr_host(c, two ? 11u : 7u, 0, 0);
}
static void scene_load_put(void)
{
    if (s_sl_done || !s_sl_source || gfx_background)
        return;
    s_sl_done = 1;
    uint32_t size = 0;
    const uint8_t *p = (const uint8_t *)s_sl_source(&size);   /* (asked whatever the Aurora: the host's own log) */
    if (!p || !size)
        return;
    s_sl_asked++;
    if (!gfx_scene_load_on())
        return;
    s_sl_sent++;
    const uint8_t c[7] = {0x50, 0x00, 0x7A, (uint8_t)(size >> 24), (uint8_t)(size >> 16), (uint8_t)(size >> 8), (uint8_t)size};
    gfx_fzr_host(c, sizeof c, p, size);   /* (render1-s10e (a)(i): a packet; render1-vk46: no FIFO copy) */
}
/* the frame's start: the held machine told when it changed (GX_AURORA MOTION_STILL 0x0069) */
static void post_frame_begin(void)
{
    s_posted = 0, s_sl_done = 0;
    hud_frame_begin();   /* (the HUD's one answer for this frame, gfx.h gfx_set_hud_owner) */
    if (mblur_on() && s_still_wanted != s_still_told) {
        host_cmd32(0x0069, s_still_wanted, 0, 0);
        s_still_told = s_still_wanted;
    }
}
void gfx_post_point(void)
{
    if (s_posted || gfx_background)
        return;
    scene_load_put();   /* (before the post: the scene load's pass is at the world's place, before the motion blur's) */
    if (!mblur_on())
        return;
    s_posted = 1;
    /* the cut: the host's own since the last post, or the core's (its count moved) */
    const uint64_t cuts = s_cut_count ? s_cut_count() : 0;
    const int cut = s_cut_asked || cuts != s_cuts_seen;
    s_cut_asked = 0, s_cuts_seen = cuts;
    /* Motion Blur off: a post of no time, the place alone (Aurora keeps no motion past it: the passes after it lighter) */
    const float shutter = gfx_motion_blur() ? (float)s_shutter_ms / 1000.0f : 0.0f;
    uint32_t bits;
    memcpy(&bits, &shutter, 4);
    const uint32_t mirror = (s_mirror_now & 3u) << GFX_POST_MIRROR_SHIFT;   /* (Mirror mode's columns: the race's post point's) */
    s_mirror_now = 0;
    host_cmd32(0x0068, (cut ? 1u : 0u) | mirror, bits, 1);   /* GX_AURORA POST */
    s_hud_pass = 1;   /* (the game's HUD's pass from here to the overlay: Aurora keeps the picture here while the HUD is held) */
    if (s_overlay_now)
        gfx_hud_end();   /* (a post the overlay makes after a world of its own: the game's HUD was drawn before it, none after) */
    static int told;
    if (!told++)
        fprintf(stderr, "gfx: motion blur: the first post (shutter %d ms)\n", s_shutter_ms);
}
/* (the joined program's: app-sites.tsv calls it after _prolog's fn_1_545B8, as draw_body does) the world is drawn (the
 * ordered draws: burners, effects, the translucent): the motion blur here, before the 2D layers and the HUD, unless the
 * overlay draws a world of its own this frame (gfx_set_post_owner) */
int gfx_frame_blank;   /* (app_core.cpp: Piconet TV between races, the shown race's frame draws nothing: no post) */
static void hud_piece(void);
void gfx_run_post_point(void)
{
    if (gfx_frame_blank && !gfx_background)
        return;
    if (gfx_split_on && !gfx_background)   /* (render1-vk41: the game split's world / 2D seam, after DrawOrdSys) */
        gfx_split_at[4] = sim_split_tsc(), gfx_split_ours[3] = gfx_split_ours_now();
    /* Mirror mode's columns are asked every shown frame (the ask ends the frame's views); only the race's own post carries them, never
     * one the overlay makes after a world of its own (the Garage's room) */
    const uint32_t mirror = !gfx_background && s_mirror_columns ? s_mirror_columns() : 0u;
    s_mirror_now = 0;
    if (!gfx_background && !(s_post_owner && s_overlay_hook && s_post_owner())) {
        s_mirror_now = mirror && gfx_aurora_has_mirror() ? mirror : 0u;
        gfx_post_point();
        hud_piece();   /* (tags-2: the HUD's own host piece, first in the HUD's pass: the name tags) */
    }
}
/* The overlay's draws carry Aurora's draw mark of the host's view-fixed drawing (GX_AURORA SET_DRAW_TAG, kind
 * AURORA_TAG_VIEW 3): high refresh's pictures between (AURORA_REDRAW) leave them where the true picture has them
 * instead of moving them with the race's camera (the menu has its own). Whenever Aurora draws (its kind 3 is also the menu's identity in AURORA_GBUF's buffers). */
/* (render1-b5d) the host words as last told in this thread's stream (gfx.h gfx_host_told: the immediate packet carries them) */
static __thread uint32_t s_told[4];   /* mark, material, object, scope */
void gfx_host_told(uint32_t w[4]) { memcpy(w, s_told, sizeof s_told); }
static void overlay_mark(uint32_t tag)
{
    s_told[0] = tag;   /* (render1-vk46: the mark no longer goes into the pipe: the IMM packet carries it) */
    if (gfx_background && gfx_layer == 2 && ((tag >> 8) & 0xFFu) == 7u)
        gfx_dev_shadow_mark();   /* (AURORA_TAG_SHADOW in the coming race's stream: its frame draws a shadow picture) */
}
/* The game's draw marks (sites_marks.py; the recomp's marks.cpp): the same command, at the game's own draw sites */
void gfx_game_mark(uint32_t tag)
{
    if (gfx_aurora_on())
        overlay_mark(tag);
}
/* The host's marks (gfx.h): told, and inside the overlay the only ones told (sim_rules_picture.c sim_rule_mark_host) */
void sim_rule_mark_host(uint32_t tag, int in_host) __attribute__((weak));
static int s_in_overlay;
static __thread uint32_t s_host_mark;   /* (per thread: a view's runner draws its own marks, DESIGN.md piece B) */
uint32_t gfx_host_mark(void) { return s_host_mark; }
int gfx_host_drawing(void) { return s_in_overlay; }
void gfx_draw_mark(uint32_t tag)
{
    if (!gfx_aurora_on())
        return;
    s_host_mark = tag;
    overlay_mark(tag);
    if (sim_rule_mark_host)
        sim_rule_mark_host(tag, s_in_overlay);
}
/* A full cover (gfx.h): GX_AURORA COVER (0x0062) and its word "COVR", to an Aurora that reads it */
#define GFX_AURORA_FEATURE_COVER 2048u   /* aurora_present.h AURORA_FEATURE_COVER (aurora/raceskip) */
void gfx_cover(void)
{
    static int wanted = -1;
    if (wanted < 0)
        wanted = gfx_aurora_on() && (gfx_aurora_features() & GFX_AURORA_FEATURE_COVER) != 0;
    if (wanted)
        host_cmd32(0x0062, 0x434F5652u, 0, 0);
}
/* A picture kept from the screen (gfx.h): GX_AURORA_KEEP (0x0064, GXAurora.h) and its word, to an Aurora that reads covers
 * (one that does not reads the command past) */
static void keep_put(uint32_t word)
{
    static int wanted = -1;
    if (wanted < 0)
        wanted = gfx_aurora_on() && (gfx_aurora_features() & GFX_AURORA_FEATURE_COVER) != 0;
    if (wanted)
        host_cmd32(0x0064, word, 0, 0);
}
void gfx_keep_frame(void) { keep_put(0x4B454550u); }                   /* "KEEP" */
void gfx_keep_tile(int begin) { keep_put(begin ? 0x54494C45u : 0x54454E44u); }   /* "TILE" / "TEND" */
/* Draws that wait for their pipelines (gfx.h): GX_AURORA SET_DRAWS_BLOCKING (0x0042) and its byte (upstream Aurora's, in
 * every runtime the program takes; gfx_dev.c aur_length knows its length). Off is the run's own default: Aurora's
 * AURORA_DRAWS_BLOCKING, read from the same environment */
void gfx_draws_blocking(int on)
{
    static int all = -1;
    if (all < 0) {
        const char *e = getenv("AURORA_DRAWS_BLOCKING");
        all = e && e[0] == '1';
    }
    if (gfx_aurora_on()) {
        const uint8_t c[4] = {0x50, 0x00, 0x42, on || all ? 1u : 0u};
        gfx_fzr_host(c, sizeof c, 0, 0);   /* (render1-s10e (a)(i): a packet; render1-vk46: no FIFO copy) */
    }
}
/* The game's draw identities (sim_rules_ident.c): the material and the object of the draws after it, beside the mark
 * (GX_AURORA SET_DRAW_IDENT 0x0061, Aurora's GXAurora.h). Told only when Aurora asks for them (gfx_aurora.c:
 * AURORA_FEATURE_DRAW_IDENT, the G-buffer or the rays on): with both off the stream is the one before, byte for byte. */
void gfx_draw_ident(uint32_t material, uint32_t object)
{
    if (gfx_aurora_on())
        s_told[1] = material, s_told[2] = object;   /* (render1-vk46: told by the IMM packet only) */
}

/* ---- the GPU's FIFO, read ahead ----
 * The game writes a frame's commands into one FIFO, not linked to the GPU, and hands it over at the frame's end
 * (fn_8006FD1C: GXSetGPFifo, from the FIFO object's read pointer to its write pointer). The catch-up runs the GPU over
 * the FIFO so far, in order, as a linked FIFO is read (the CPU's commands at once), once the GPU has read the frame
 * before; the object's read pointer then says so, and the hand-off gives the GPU only the rest. The commands and their
 * order are the game's: only the time the GPU reads them moves. `over` (bytes): only when more than that is waiting.
 * Answer: 1 when the GPU has read everything written so far (bar the pipe's part burst), 0 when it could not.
 * Used by:
 * - the race's load (menu_emblem.c): it writes all of its commands, the first frame's draws among them, into one such
 *   FIFO, 23719 of its 24576 blocks of 32 bytes in a 30-machine race (2026-11-15). Thirty emblem depth passes overran
 *   it: the write pointer lapped what the GPU had not read, the draw-done was lost and the game's GPU watchdog
 *   (fn_8006FDEC, a quarter second) reset the game (fn_1_D3474);
 * - our drawing (the overlay hook, below), which then goes to the GPU directly and never into the FIFO. */
#define FIFO_SIZE 0x08u
#define FIFO_READ 0x14u
#define FIFO_WRITE 0x18u
#define FIFO_COUNT 0x1Cu
extern uint32_t fn_80032360(void);            /* GXGetCPUFifo */
extern uint32_t fn_80032368(void);            /* GXGetGPFifo */
extern int __GXSaveCPUFifoAux(void *fifo);    /* the CPU FIFO's pointers into its object (the write-gather flushed) */
extern unsigned int GXInitFifoPtrs(void *fifo, uint32_t read, uint32_t write);
extern void GXGetFifoPtrs(void *fifo, uint32_t *read, uint32_t *write);
int gfx_fifo_catch_up(uint32_t over)
{
    gfx_gpu_run();                                   /* the frame before, first */
    const uint32_t cpu = fn_80032360(), gp = fn_80032368();
    if (!cpu || !gp)
        return 0;
    if (cpu == gp)
        return 1;                                    /* linked: read as written */
    uint32_t r, w;
    GXGetFifoPtrs(sim_host(gp), &r, &w);
    if (sim_g32(gp + FIFO_COUNT) != 0)
        return 0;                                    /* the GPU has not read the frame before yet */
    const uint32_t base = sim_g32(cpu) & ~31u, end = sim_g32(cpu + 4) & ~31u, size = sim_g32(cpu + FIFO_SIZE);
    __GXSaveCPUFifoAux(sim_host(cpu));
    uint32_t rp = sim_g32(cpu + FIFO_READ) & ~31u;
    const uint32_t wp = sim_g32(cpu + FIFO_WRITE) & ~31u;
    const uint32_t waiting = wp >= rp ? wp - rp : wp + size - rp;
    if (rp < base || rp > end || wp < base || wp > end)
        return 0;
    if (waiting <= over)
        return waiting == 0;
    /* (read in runs: up to the write pointer, or to the FIFO's last block and then from its base; the same bytes in the
     * same order as a block at a time) */
    for (unsigned guard = 0, left = size / 32; rp != wp && guard < 2; guard++) {
        unsigned blocks = wp > rp ? (wp - rp) / 32 : (end - rp) / 32 + 1;
        blocks = blocks < left ? blocks : left;
        gfx_dev_read_ahead_run(sim_host(rp), blocks);
        left -= blocks;
        rp += 32u * blocks;
        if (rp > end)
            rp = base;
    }
    GXInitFifoPtrs(sim_host(cpu), wp, wp);
    gfx_dev_read_ahead_done();
    return 1;
}

/* (render1-b5m3, P1b) THE LAP GUARD (gfx_dev.c burst, only when the burst it is called for would write over bytes the GPU has not
 * read): the CPU FIFO read so far, as gfx_fifo_catch_up reads it, up to the PI's write pointer `wp` (the burst not written yet:
 * no flush, so nothing is written into the pipe from inside the pipe's own burst). A lap cut the race's load frame on a warm
 * start (render1-b5c, 2026-11-24: "lapped the game's FIFO ... copy 8"): 11,232 packets' marks never read. Answer 1 when read;
 * 0 (counted [1]) when it cannot be: the GPU has not read the frame before, a display list being built, a FIFO not the PI's.
 * (GFX_FIFO_GUARD_TEST, the test word that brought the guard early, went in render1-a3s9) */
/* (render1-b5i2, 2a) [2..7]: each "could not" by its cause, the first that refused (the same tests in the same order; a count only):
 * 2 no CPU / GP FIFO or no GX state, 3 the CPU FIFO is the GP's, 4 a display list being built, 5 the GP FIFO not read empty (the
 * frame before), 6 the CPU FIFO's base not the PI's, 7 its read / write pointer outside it. The first refusal of a program is said
 * once with the words it read */
unsigned long long gfx_fifo_lap_guarded[8];
static int lap_refused(unsigned cause, uint32_t cpu, uint32_t gp, uint32_t gx, uint32_t base_phys, uint32_t wp_virt)
{
    static int said;
    gfx_fifo_lap_guarded[1]++, gfx_fifo_lap_guarded[cause]++;
    if (!said) {
        said = 1;
        fprintf(stderr, "gfx: THE LAP GUARD could not (the first time): cause %u; CPU FIFO %08x (base %08x end %08x read %08x write "
                        "%08x count %08x), GP FIFO %08x (base %08x read %08x write %08x count %08x), GX %08x (+0x4F0 %u), the PI's base "
                        "%08x write %08x\n", cause, cpu, cpu ? sim_g32(cpu) : 0u, cpu ? sim_g32(cpu + 4) : 0u,
                cpu ? sim_g32(cpu + FIFO_READ) : 0u, cpu ? sim_g32(cpu + FIFO_WRITE) : 0u, cpu ? sim_g32(cpu + FIFO_COUNT) : 0u, gp,
                gp ? sim_g32(gp) : 0u, gp ? sim_g32(gp + FIFO_READ) : 0u, gp ? sim_g32(gp + FIFO_WRITE) : 0u,
                gp ? sim_g32(gp + FIFO_COUNT) : 0u, gx, gx ? (unsigned)sim_g8(gx + 0x4F0u) : 0u, base_phys, wp_virt);
    }
    return 0;
}
int gfx_fifo_lap_guard(uint32_t wp_virt, uint32_t base_phys, uint64_t unread)
{
    gfx_gpu_run();                                   /* the frame before, first */
    const uint32_t cpu = fn_80032360(), gp = fn_80032368(), gx = sim_g32(0x801A7058u);
    if (!cpu || !gp || !gx)
        return lap_refused(2, cpu, gp, gx, base_phys, wp_virt);
    if (cpu == gp)
        return lap_refused(3, cpu, gp, gx, base_phys, wp_virt);
    if (sim_g8(gx + 0x4F0u) != 0)
        return lap_refused(4, cpu, gp, gx, base_phys, wp_virt);
    /* (render1-b5i2, 2c) the GP FIFO object's read pointer and count from the CP (GXGetFifoPtrs on the GP FIFO: __GXSaveGPFifo,
     * a read of the CP's registers, nothing written into the pipe), as gfx_fifo_catch_up reads them: gfx_gpu_run moves the CP's
     * read pointer, never the object, so without it the count stood at the hand-off's bytes (0x1A0 at the menu's demo load, warm
     * g03: every lapping burst refused as "the GP FIFO not read", l01 lost 11,232 packets) */
    uint32_t gp_r, gp_w;
    GXGetFifoPtrs(sim_host(gp), &gp_r, &gp_w);
    if (sim_g32(gp + FIFO_COUNT) != 0)
        return lap_refused(5, cpu, gp, gx, base_phys, wp_virt);
    if ((sim_g32(cpu) & 0x03FFFFE0u) != base_phys)
        return lap_refused(6, cpu, gp, gx, base_phys, wp_virt);
    const uint32_t base = sim_g32(cpu) & ~31u, end = sim_g32(cpu + 4) & ~31u, size = sim_g32(cpu + FIFO_SIZE);
    uint32_t rp = sim_g32(cpu + FIFO_READ) & ~31u;
    const uint32_t wp = wp_virt & ~31u;
    if (rp < base || rp > end || wp < base || wp > end)
        return lap_refused(7, cpu, gp, gx, base_phys, wp_virt);
    /* (render1-b5i3) A FULL FIFO: the burst calls the guard at `unread` == the FIFO's size (no margin), where the write pointer has
     * come round onto the read pointer: rp == wp then means every block unread, not none (gp1, the Green Plant demo's load: the
     * loop read nothing and the pointers set below threw the whole FIFO away, 22,561 packets' marks in 2 laps). So the first run
     * goes from rp to the FIFO's end and the second from its base, size / 32 blocks in all, as for any other rp */
    int full = rp == wp && unread >= size;
    for (unsigned guard = 0, left = size / 32; (rp != wp || full) && guard < 2; guard++) {
        unsigned blocks = wp > rp ? (wp - rp) / 32 : (end - rp) / 32 + 1;
        blocks = blocks < left ? blocks : left;
        gfx_dev_read_ahead_run(sim_host(rp), blocks);
        left -= blocks;
        rp += 32u * blocks;
        if (rp > end)
            rp = base;
        full = 0;
    }
    GXInitFifoPtrs(sim_host(cpu), wp, wp);
    gfx_dev_read_ahead_done();
    gfx_fifo_lap_guarded[0]++;
    return 1;
}

/* The host's drawing as a scope Aurora knows (GX_AURORA_HOST_SCOPE, aurora_present.h AURORA_FEATURE_HOST_SCOPE): every draw
 * between is the host's in the pictures between (never the race camera's or a race machine's), whatever game code it runs;
 * one not marked as the host's is counted and said by Aurora (a check of the marks below). Only to an Aurora that reads it */
#define GFX_AURORA_FEATURE_HOST_SCOPE 16384u
static void host_scope(uint32_t on)
{
    static int wanted = -1;
    if (wanted < 0)
        wanted = gfx_aurora_on() && (gfx_aurora_features() & GFX_AURORA_FEATURE_HOST_SCOPE) != 0;
    if (wanted)
        s_told[3] = on;   /* (render1-vk46: told by the IMM packet only) */
}
/* The overlay (the menu, its pages, the Garage's room, CHOOSE's machines, the lobby's cards, Social, the pause menu)
 * draws straight to the GPU, never into the game's FIFO: the game's commands so far read first, then ours as they are
 * written (gfx_dev_direct), then the game's frame end into the FIFO as before. In the FIFO, the Garage's frames held
 * 255-440 KB of ours beside the race's 230-350 KB, and at a machine switch's whip 790,080 bytes lapped the game's
 * 786,432: the draw-done lost, the game's watchdog reset it (2026-11-15). Where the GPU has not read the frame before
 * (never seen), the overlay goes into the FIFO as before. */
double gfx_overlay_catch_up_s;          /* APP_OVERLAY_PARTS (menu.c's table): the catch-up's wall time, summed */
unsigned long long gfx_overlay_calls;
static void overlay_call(int mark)
{
    static int parts = -1;
    if (parts < 0)
        parts = getenv("APP_OVERLAY_PARTS") != NULL;
    struct timespec t0, t1;
    if (parts)
        timespec_get(&t0, TIME_UTC);
    const int direct = gfx_fifo_catch_up(0);
    if (gfx_split_on && !gfx_background)
        gfx_split_at[3] = sim_split_tsc();   /* (render1-vk41: the game split's catch-up, app_main.c split_take) */
    if (parts) {
        timespec_get(&t1, TIME_UTC);
        gfx_overlay_catch_up_s += (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-9;
        gfx_overlay_calls++;
    }
    if (!direct) {
        static int said;
        if (!said++)
            fprintf(stderr, "gfx: the overlay drew into the game's FIFO: the GPU had not read the frame before\n");
    }
    gfx_dev_direct(direct);
    gfx_hud_end();   /* THE HUD's END: the game's HUD drawn; nothing of the host's overlay under the scene load's hold */
    s_in_overlay = mark, s_overlay_now = 1;
    if (mark)
        host_scope(1), gfx_draw_mark(3u << 8);
    s_overlay_hook(s_overlay_user);
    gfx_hud_end();   /* (the overlay's own post, the Garage's room, ended it already) */
    s_in_overlay = 0, s_overlay_now = 0;
    if (mark)
        gfx_draw_mark(0), host_scope(0);
    gfx_dev_direct(0);
}
/* THE HUD's OWN HOST PIECE (tags-2, gfx.h gfx_set_hud_piece): the host's drawing that belongs under the game's HUD, drawn once a
 * frame right after the post point (the world drawn, its motion blur and scene load there), first in the HUD's pass: the name tags
 * (app/app_tags.h). As the overlay's drawing: the game's commands so far read first and ours straight to the GPU, inside the
 * host's scope with the host's view mark (the pictures between move only what the piece marks itself: the tags' flat slots); the
 * HUD CHECK takes its rows as the HUD's own. The game's marks as they were are told again after it (the game's drawing goes on). */
static void (*s_hud_piece)(void);
static uint64_t s_piece_frame = ~0ull;
void gfx_set_hud_piece(void (*piece)(void)) { s_hud_piece = piece; }
uint64_t app_frame_number(void) __attribute__((weak));
void sim_rule_mark_host_back(uint32_t told, uint32_t host) __attribute__((weak));
static void hud_piece(void)
{
    if (!s_hud_piece || gfx_background || s_overlay_now)
        return;
    const uint64_t frame = app_frame_number ? app_frame_number() : 0;
    if (app_frame_number && frame == s_piece_frame)
        return;   /* (once a frame) */
    s_piece_frame = frame;
    const int mark = gfx_aurora_on();
    uint32_t told[4];
    gfx_host_told(told);
    const uint32_t host_mark = s_host_mark;
    const int direct = gfx_fifo_catch_up(0);
    gfx_dev_direct(direct);
    s_hud_piece_now = 1, s_in_overlay = mark;
    if (mark)
        host_scope(1), gfx_draw_mark(3u << 8);
    s_hud_piece();
    s_in_overlay = 0, s_hud_piece_now = 0;
    if (mark) {
        memcpy(s_told, told, sizeof told);   /* (the game's mark, ident and scope words as before the piece) */
        s_host_mark = host_mark;
        if (sim_rule_mark_host_back)
            sim_rule_mark_host_back(told[0], host_mark);
    }
    gfx_dev_direct(0);
}

/* APP_FRAME_TIMES (app_main.c, a measuring tool): the overlay's wall time summed until the frame's line takes it */
double gfx_overlay_s, gfx_overlay_cycles;
double (*gfx_frame_times_cycles)(void);   /* (the program's: the game thread's CPU cycles; set while APP_FRAME_TIMES is on) */
/* APP_DRAW_PARTS=1 (a measure, native-render; sim_rules_picture.c sums): every 600 shown frames the game thread's drawing by
 * the mark's kind, the draw manager's tasks by function and the course placements drawn, a frame */
extern int sim_rule_draw_parts_on(void);
extern void sim_rule_draw_parts_take(double kind_s[16], uint32_t task_fn[64], double task_s[64], uint32_t task_n[64], uint32_t slots[8]);
static void draw_parts_frame(void)
{
    static uint32_t frames;
    if (!sim_rule_draw_parts_on() || ++frames % 600u)
        return;
    static const char *names[16] = {"none", "body", "burner", "view", "course", "scenery", "effect", "shadow", "hud", "object", "flat",
                                    "11", "12", "13", "14", "15"};
    double kind_s[16], task_s[64], sum = 0;
    uint32_t task_fn[64], task_n[64], slots[8];
    sim_rule_draw_parts_take(kind_s, task_fn, task_s, task_n, slots);
    for (int k = 0; k < 16; k++)
        sum += kind_s[k];
    fprintf(stderr, "[draw-parts] frames %u-%u, a frame: marked drawing %.3f ms;", frames - 599u, frames, sum * 1e3 / 600.0);
    for (int k = 0; k < 16; k++)
        if (kind_s[k] > 0)
            fprintf(stderr, " %s %.3f", names[k], kind_s[k] * 1e3 / 600.0);
    fprintf(stderr, " | placements drawn: placed %.1f, at a caller's matrix %.1f, meteors %.1f, starter %.1f | tasks (ms, calls):",
            slots[2] / 600.0, slots[3] / 600.0, (slots[0] + slots[1]) / 600.0, slots[4] / 600.0);
    for (int i = 0; i < 64 && task_fn[i]; i++)
        fprintf(stderr, " fn_1_%X %.3f %.2f", task_fn[i], task_s[i] * 1e3 / 600.0, task_n[i] / 600.0);
    fprintf(stderr, "\n");
}
void gfx_run_overlay_hook(void)
{
    if (gfx_split_on && !gfx_background)
        gfx_split_at[1] = sim_split_tsc(), gfx_split_ours[1] = gfx_split_ours_now();
    gfx_fzr_frame_mark(GFX_FRAME_END);   /* (render1-vk111: no packet) the game's own drawing of the frame is over */
    if (!gfx_background) {
        draw_parts_frame();
        __atomic_store_n(&s_hud_asked, 0, __ATOMIC_RELAXED);   /* (the next frame's answer is its own: hud_ask) */
    }
    if (!s_overlay_hook || gfx_background) {
        if (gfx_split_on && !gfx_background)
            gfx_split_at[2] = gfx_split_at[3] = sim_split_tsc(), gfx_split_ours[2] = gfx_split_ours_now();
        gfx_hud_end();   /* (no overlay: the HUD's end here, before the display copy) */
        return;
    }
    struct timespec a, b;
    double c0 = 0;
    if (gfx_frame_times_cycles)
        timespec_get(&a, TIME_UTC), c0 = gfx_frame_times_cycles();
    overlay_call(gfx_aurora_on());   /* (marked: the redraw's pictures between, and the draws' identities: AURORA_GBUF) */
    if (gfx_frame_times_cycles) {
        gfx_overlay_cycles += gfx_frame_times_cycles() - c0;
        timespec_get(&b, TIME_UTC);
        gfx_overlay_s += (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) * 1e-9;
    }
    if (gfx_split_on)
        gfx_split_at[2] = sim_split_tsc(), gfx_split_ours[2] = gfx_split_ours_now();
}
/* the GX library's state (__GXData): +0x1D0 the PE's cmode0 as last sent, bit 3 the colour writes, bit 4 the alpha's.
 * The game caches both (lbl_801A6D38 +0xEC/+0xED, fn_80072B28/fn_80072B7C): the span calls the library directly and
 * puts the bits back, so the cache stays true; only background units set them, never inside the HUD's draw tasks */
#define GX_DATA 0x801A7058u
extern void fn_80037B68(uint8_t enable);         /* GXSetColorUpdate */
extern void fn_80037B94(uint8_t enable);         /* GXSetAlphaUpdate */
static __thread int s_hud_span;   /* (per thread: a view's runner draws its own HUD's span) */
static __thread uint8_t s_span_colour, s_span_alpha;
int gfx_hud_layer_begin(void)
{
    if (!gfx_background && !__atomic_load_n(&s_hud_asked, __ATOMIC_RELAXED))
        hud_ask();   /* (a frame no race draws: its answer here, at its first 2D span) */
    if (!gfx_hud_hidden() || s_hud_span)
        return 0;
    const uint32_t cmode0 = sim_g32(sim_g32(GX_DATA) + 0x1D0u);
    s_span_colour = (uint8_t)(cmode0 >> 3 & 1u), s_span_alpha = (uint8_t)(cmode0 >> 4 & 1u);
    s_hud_span = 1;
    fn_80037B68(0);
    fn_80037B94(0);
    return 1;
}
void gfx_hud_layer_end(int *began)
{
    if (!*began)
        return;
    fn_80037B68(s_span_colour);
    fn_80037B94(s_span_alpha);
    s_hud_span = 0;
}

static void draw_body(void *unused)
{
    (void)unused;
    if (!gfx_background)
        post_frame_begin();
    if (s_frame_layers && !gfx_background)
        s_frame_layers();
    gfx_view_fn view = !gfx_background ? s_view_hook : gfx_layer == 1 ? s_layer_view_hook : 0;
    /* fn_1_37AA8 from 0x37C1C */
    fn_1_3CC4();
    fn_1_435C(sim_g32(DRAW_MANAGER));
    if (fn_1_8DB94() != 0)
        fn_1_106EB0(fn_1_86254(0));
    if (camera_get_flags() != 0)
        camera_update();
    const u32 n = (u32)fn_1_58C4();
    for (u32 i = 0; i < n; i++) {
        if (view)
            view(s_view_user, i, GFX_VIEW_BEFORE);
        fn_1_5948(i);
        if (view)
            view(s_view_user, i, 0);
        fn_1_9A770();
        if (sim_g8(G_HUD_OFF) == 0 && !gfx_hud_hidden())
            fn_1_C7224();
        fn_1_407C();
        fn_1_627C(i);
        if (view)
            view(s_view_user, i, 1);
    }
    replay_strip();
    fn_1_C6F8C();
    /* _prolog's loop after the mode machine */
    fn_1_545B8();
    /* the world is drawn (the ordered draws: burners, effects, the translucent): the motion blur here, before the 2D
     * layers and the HUD, unless the overlay draws a world of its own this frame (gfx_set_post_owner) */
    gfx_run_post_point();
    /* fn_1_A0214 (sound.c: the sound's frame) is the loop's, stage 3a's: it draws nothing */
    if (sim_g8(G_801A66BB) == 0) {
        fn_1_76218(0);
        fn_1_728B0();
        fn_1_76218(1);
    }
    if (sim_g8(G_801A66BB) == 0 && sim_g32(BSS_7180C) != 0)
        fn_1_B6B28();
    if (sim_ld32(fn_1_FB870()) != 0) {
        fn_1_FC40C();
        fn_1_FC410();
    }
    if (sim_g8(G_801A66BB) == 0)
        fn_1_79654();
    fn_1_4DE44();
    if (sim_g8(G_801A66BB) == 0)
        fn_1_4DEC0();
    fn_1_4FD64();
    fn_8006CD50();
    fn_8006CDA8();
    fn_1_A9250(0);
    fn_1_4FD64();
    fn_1_D3144();
    fn_1_D3178();
    if (sim_g32(BSS_6F600) != 0)
        fn_1_A6E68();
    if (fn_1_D0D88() != 0) {
        fn_8006FDEC();
        fn_1_D0E74();
        fn_1_D0F60();
    }
    fn_80007C60((int16_t)sim_g16(BSS_968) != -1 || (int16_t)sim_g16(BSS_96A) != -1);
    if (fn_8006FDEC() != 0)
        fn_1_D3474();                  /* a GPU later than a quarter second (never natively: the GPU answers at once) */
    /* fn_1_4928 (alloc.c: the heap's delayed frees) is the loop's (stage 3a's): it draws nothing */
    fn_1_9E1D0();
    if (s_overlay_hook && !gfx_background)
        overlay_call(0);
    gfx_hud_end();   /* (no overlay: the HUD's end here, before the display copy) */
    fn_8006FEFC();
}

/* GFX_DRAW_TIMES=1 (a measuring tool): the game's draw half's CPU time (draw_body and the GPU side's reading of its
 * stream, gfx_gpu_run), the shown race's and a background race's apart, summed and said every 600 shown frames */
static double draw_now_s(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static struct { int on; double body[2], gpu[2], most[2]; unsigned n[2]; } s_dt = {-1};
void gfx_draw_frame(void)
{
    if (s_dt.on < 0)
        s_dt.on = getenv("GFX_DRAW_TIMES") != NULL;
    const double t0 = s_dt.on ? draw_now_s() : 0;
    gfx_dev_debug("draw in");
    on_stack(draw_body, 0);
    const double t1 = s_dt.on ? draw_now_s() : 0;
    gfx_gpu_run();
    gfx_dev_debug("draw out");
    if (s_dt.on) {
        const int b = gfx_background != 0;
        const double t2 = draw_now_s();
        s_dt.body[b] += t1 - t0, s_dt.gpu[b] += t2 - t1, s_dt.n[b]++;
        if (t2 - t0 > s_dt.most[b])
            s_dt.most[b] = t2 - t0;
        if (!b && s_dt.n[0] % 600 == 0) {
            for (int k = 0; k < 2; k++)
                if (s_dt.n[k])
                    fprintf(stderr, "gfx: draw times (%s race, %u frames): the game's draw code %.3f ms, the GPU side %.3f ms a "
                            "frame, the longest %.2f ms\n", k ? "background" : "shown", s_dt.n[k], s_dt.body[k] * 1e3 / s_dt.n[k],
                            s_dt.gpu[k] * 1e3 / s_dt.n[k], s_dt.most[k] * 1e3);
            memset(s_dt.body, 0, sizeof s_dt.body), memset(s_dt.gpu, 0, sizeof s_dt.gpu);
            memset(s_dt.most, 0, sizeof s_dt.most), memset(s_dt.n, 0, sizeof s_dt.n);
        }
    }
}
