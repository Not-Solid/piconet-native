/* app_hud.c: THE GAME's HUD, ONE ANSWER A FRAME (app_hud.h; render1-vk144, 2026-11-29).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <string.h>

#include "app_hud.h"
#include "app_launch.h"
#include "app_rt.h"
#include "app_sceneload.h"
#include "gfx.h"
#include "menu.h"
#include "sim_facts.h"
#include "sim_image.h"

extern int app_race_background;
int app_menu_driving(void);   /* app_menu.c: X .. START */
int app_direct_way_back(void);   /* app_direct.c: a way back as a world change, from its ask to its cut */
int app_tv_on(void);             /* app_tv.h: Piconet TV's start */
int app_tv_map(void);            /* app_tv.h: --tv-map game */
int app_core_online_shown(void); /* app_core.h: a race of the lobby shown past its catch-up */

static const char *const WHY[APP_HUD_WHYS] = {
    "a race", "the drive: the speed alone", "a scene load fades it in", "a scene load holds it", "the column over a watched race",
    "the menu over the race", "Piconet TV's clean picture", "the game's own screen, no race"};
static app_hud s_now = {.shown = 1, .map = 1, .opacity = 1, .why = APP_HUD_RACE};
static unsigned long long s_frames[APP_HUD_WHYS];
/* THE CHECK's own counts: the part mask found written by another between the answer's put and the next frame's drawing */
static unsigned long long s_mask_around;
static uint8_t *s_mask_at;    /* the race's mask word as last put (its host place: another race's is another place), NULL none */
static uint32_t s_mask_put;

#define HUD_PARTS SIM_DATA(0x3D544)   /* viewport 0's HUD part mask (port/facts/game.tsv HUD_PARTS): only drawing reads it */
#define MD_GAME 2                     /* the game's mode word (.bss 0x960): its race */
#define HUD_SPEED 0x08000000u         /* the speedometer's bit (mode_hud.h PART_BITS[PART_SPEED]) */

/* (the static names are the file's own on purpose: winabi's table (tools/winabi.py) keys functions by name, static ones too;
 * a `static void said(...)` here took app_races.c's variadic said's row, its body got SysV's convention and its va_list
 * SysV's, and ucrt's vsnprintf faulted at the alone census: render1-vk144 walk ma, 2026-11-29) */
/* THE ONE FUNCTION: the answer from the program's state */
static app_hud hud_answer(void)
{
    app_hud h = {.shown = 1, .map = 1, .opacity = 1, .why = APP_HUD_RACE};
    const double word = app_sceneload_hud_word();   /* (-1: no scene load; its HUD word otherwise, 0 .. 1) */
    if (word >= 0 && word < 1)
        h.opacity = (float)word;
    if (menu_hud_over())                  /* the menu's pages or title view: no race HUD and none of ours behind them */
        h.shown = 0, h.map = 0, h.why = APP_HUD_MENU;
    else if (app_tv_on())   /* Piconet TV: never the game's HUD on the stream: between races the demo's racer is nobody's,
                             * over a watched race the overlay's race page carries what a viewer needs (tv_show.cpp: the
                             * clean picture); our map only over a watched race, and only with --tv-map game */
        h.shown = 0, h.map = app_tv_map() && app_core_online_shown(), h.why = APP_HUD_TV;
    else if (menu_hud_column() ||         /* the lobby's column over a watched race: the game's HUD off, our map kept ... */
             (s_now.why == APP_HUD_COLUMN && app_direct_way_back()))
        h.shown = 0, h.why = APP_HUD_COLUMN;   /* ... and kept so through a way back begun under it (START, the watch's end:
                                                * its wait for the demo's race, the old world's way out) to its cut: the HUD
                                                * came on for the wait and faded out with the world (walk wa, 12 frames) */
    else if (word == 0)                   /* a scene load holds it: from the cut until the build is whole */
        h.shown = 0, h.map = 0, h.why = APP_HUD_BUILD;
    else if (word > 0 && word < 1)
        h.why = APP_HUD_FADE;
    else if (app_menu_driving())
        h.why = APP_HUD_DRIVE;
    else if ((int16_t)app_r16(SIM_BSS(0x960)) != MD_GAME)
        h.map = 0, h.why = APP_HUD_SCREEN;   /* a frame no race draws (the game's own Options: app_gameopts.c): its 2D shown */
    h.speed_alone = app_menu_driving();
    return h;
}

static void hud_said(const app_hud *was, const app_hud *h)
{
    if (was->shown == h->shown && was->map == h->map && was->why == h->why && was->speed_alone == h->speed_alone)
        return;
    app_say("hud: the game's HUD %s%s, our course map %s (%s)", h->shown ? "shown" : "off",
            h->shown && h->speed_alone ? " (the speed alone)" : "", h->map ? "on" : "off", WHY[h->why]);
}

/* gfx's owner (gfx.h gfx_set_hud_owner): asked once every shown frame (at the shown race's drawing's start, or at the first 2D
 * span of a frame no race draws); 1 = the HUD hidden this frame */
static int hud_owner(void)
{
    if (s_mask_at && s_mask_at == app_g(HUD_PARTS) && sim_ld32(s_mask_at) != s_mask_put) {
        if (s_mask_around++ < 4)
            app_say("hud: THE HUD CHECK FAILURE: the race's part mask is %08X at the drawing's start, the answer put %08X after "
                    "the steps: written around the HUD's one answer", sim_ld32(s_mask_at), s_mask_put);
    }
    s_mask_at = NULL;
    const app_hud h = hud_answer();
    hud_said(&s_now, &h);
    s_now = h;
    s_frames[h.why]++;
    return !h.shown;
}

/* the answer's parts after the steps (app_step.c, the demo's shown race): the drive's speed alone (the owner, 2026-11-15: "hide
 * everything except the speed"): the mask keeps the speedometer's bit, the faces board's task left out (the window's
 * WINDOW_FACES, sim_rules_modehud.c mode_faces, as a mode's hide FACES); the race's own mask kept and put back as the drive
 * ends, as the observer puts the game's HUD back (observer_frame.cpp ObserverGameHud); the window's word back to 0 */
void app_hud_parts(int running)
{
    static uint32_t kept;   /* the race's mask while the drive's stands in it (0: none kept) */
    const int on = running && app_menu_driving();
    if (on) {
        const uint32_t mask = app_r32(HUD_PARTS);
        if (mask & ~HUD_SPEED) {
            if (kept == 0) {
                kept = mask;
                app_say("drive: the HUD shows the speed alone (the race's part mask %08X kept)", mask);
            }
            app_w32(HUD_PARTS, mask & HUD_SPEED);
        }
        app_w32(SIM_IMG_MODE_HUD_FACES, 1);
        s_mask_at = app_g(HUD_PARTS), s_mask_put = app_r32(HUD_PARTS);
    } else if (kept != 0) {
        if (app_r32(HUD_PARTS) != 0)   /* (0: the game's own HUD off, a hand-back under way: left off) */
            app_w32(HUD_PARTS, kept);
        app_w32(SIM_IMG_MODE_HUD_FACES, 0);
        app_say("drive: the race's HUD back (part mask %08X)", kept);
        kept = 0;
        s_mask_at = NULL;
    }
}

const app_hud *app_hud_now(void) { return &s_now; }
int app_hud_shown(void) { return s_now.shown; }
int app_hud_map(void) { return s_now.map; }
float app_hud_opacity(void) { return s_now.opacity; }

static void hud_end_line(void)
{
    unsigned long long rows = 0, open = 0, all = 0;
    gfx_hud_check_counts(&rows, &open);
    for (int k = 0; k < APP_HUD_WHYS; k++)
        all += s_frames[k];
    const int fail = s_mask_around != 0 || rows != 0 || open != 0;
    fprintf(stderr, "[hud] THE HUD's ONE ANSWER: %llu frames (a race %llu, the drive %llu, fading in %llu, held %llu, under the "
            "column %llu, under the menu %llu, the TV's clean picture %llu, the game's own screens %llu); THE CHECK: the part mask written around it %llu, host rows inside the HUD's pass %llu, "
            "HUD passes never ended %llu: %s\n", all, s_frames[APP_HUD_RACE], s_frames[APP_HUD_DRIVE], s_frames[APP_HUD_FADE],
            s_frames[APP_HUD_BUILD], s_frames[APP_HUD_COLUMN], s_frames[APP_HUD_MENU], s_frames[APP_HUD_TV], s_frames[APP_HUD_SCREEN],
            s_mask_around, rows, open,
            fail ? "FAILURE" : "PASS");
}

void app_hud_start(void)
{
    gfx_set_hud_owner(hud_owner);
    app_at_end(hud_end_line);
}
