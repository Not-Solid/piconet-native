/* app_mirror.c: Mirror mode (app_mirror.h says what it is and where each part lives).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_mirror.h"

#include "app_launch.h"
#include "app_rt.h"
#include "app_tv.h"
#include "gfx.h"
#include "sim_image.h"

#define GX_CONTEXT 0x801A7058u     /* the GX library's context pointer (__GXData), as app_tags.c reads it */
#define GX_VIEWPORT 0x43Cu         /* +0x43C x, y, width, height, near, far (EFB pixels) */
#define NARROW 0.75f               /* a view narrower than this share of the EFB's width is one of two side by side */

uint32_t menu_gx_efb_width(void);  /* menu_internal.h */

static int s_on;                   /* the setting (written on the game thread, read by the sound's records too) */
static int s_invert;               /* a game mode's inverted steering: the viewed racer's TEXT reads INVERT (party.fzmode; game thread) */
static int s_mode;                 /* a game mode's mirror: the viewed racer's TEXT reads MIRROR (party.fzmode; game thread) */
static uint32_t s_views, s_narrow; /* the shown race's views this frame, and those of them side by side */
static uint64_t s_frames, s_said;

void app_mirror_set(int on)
{
    const int was = __atomic_exchange_n(&s_on, on != 0, __ATOMIC_RELAXED);
    if (was != (on != 0))
        app_say("mirror: Mirror mode %s%s", on ? "on" : "off", app_mirror_available() ? "" : " (this renderer has none: nothing mirrored)");
}
int app_mirror_available(void) { return gfx_aurora_has_mirror(); }
/* (Piconet TV, app_tv.h: the program is an observer whose picture others watch: never mirrored) */
int app_mirror_setting_on(void) { return __atomic_load_n(&s_on, __ATOMIC_RELAXED) && !app_tv_on() && app_mirror_available(); }
/* A mode's mirror turns the picture over from what the setting gives: a racer who races mirrored sees the course as it is
 * while the mode says MIRROR, as everyone else sees it mirrored. */
int app_mirror_on(void)
{
    const int on = __atomic_load_n(&s_on, __ATOMIC_RELAXED) != __atomic_load_n(&s_mode, __ATOMIC_RELAXED);
    return on && !app_tv_on() && app_mirror_available();
}

/* A GAME MODE'S MIRROR (app_mirror.h): the mode HUD pass's word for the image, the viewed racer's TEXT (mode_hud.h
 * WINDOW_TEXT: the address of one of the package's texts in the window, 0 when none is shown), read as the text MIRROR.
 * The text is the mode's block's (SIM: every game in the race and the replay show the same at the same step, a rollback
 * puts it back), so whoever is mirrored is mirrored at the same moments; only what this game shows and how its pad is read
 * follow it, never the race. An address outside the window's texts is no text. */
static int mode_text_is(const char *word, uint32_t size)   /* (size: the NUL too, MIRRORS is not MIRROR) */
{
    const uint32_t at = sim_g32(SIM_IMG_MODE_HUD_TEXT);
    if (at < SIM_IMG_MODE_HUD_TAG_TEXTS || at >= SIM_IMG_MODE_HUD_TAG_TEXTS + 8u * SIM_IMG_MODE_HUD_TAG_TEXT ||
        (at - SIM_IMG_MODE_HUD_TAG_TEXTS) % SIM_IMG_MODE_HUD_TAG_TEXT != 0)
        return 0;
    for (uint32_t i = 0; i < size; i++)
        if (sim_g8(at + i) != (uint8_t)word[i])
            return 0;
    return 1;
}
static int mode_says_mirror(void)
{
    static const char word[] = "MIRROR";
    return mode_text_is(word, sizeof word);
}
/* A GAME MODE'S OTHER WORDS (app_mirror.h), the same TEXT read: BLINK and TUNNEL for the menu's race overlay (menu.h
 * menu_mode_look: 1 and 2), once a shown frame of a race; FPV for the step's first person view (app_step.c) */
int app_mirror_mode_look(void)
{
    static const char blink[] = "BLINK", tunnel[] = "TUNNEL";
    return mode_text_is(blink, sizeof blink) ? 1 : mode_text_is(tunnel, sizeof tunnel) ? 2 : 0;
}
int app_mirror_mode_fpv(void)
{
    static const char word[] = "FPV";
    return mode_text_is(word, sizeof word);
}
/* A GAME MODE'S SIGNS BY WORDS NO PLAYER SEES (app_mirror.h): the viewed racer's OBJECTS part is never shown by such
 * a mode (`show_objects seat, n, of;` with no `show seat, OBJECTS`), and its words carry signs (mode_hud.h: the
 * window's of + 1, then of - n): of is 92 and a sum of 1, n is the speed for the speed lines (20 km/h a point); 2, the
 * `say` line names what is still to come; 4, the racer's speed bomb counts down; 8, it is a wreck. An of 16 less (68 to 83)
 * says the racer draws energy from the seat n - 1 (party.fzmode's energy drain; app_tags.h draws the beam, for every seat,
 * from the mode's block): n is that seat's then, so the signs that read n (1 and 4) do not stand. And the round's seconds left are the
 * SCORE part's number while its label reads TIME LEFT (the mode moves the part off the screen to hide it, never
 * `show_score off`). */
static int mode_signs(void)
{
    const uint32_t of = sim_g32(SIM_IMG_MODE_HUD_OBJECTS) - 1u;
    if (of >= 68u && of <= 83u)
        return (int)(of - 68u) & 10;
    return of > 84u && of <= 99u ? (int)(of - 84u) : 0;
}
int app_mirror_mode_rush(void)   /* n, 0 to 99; -1 none */
{
    if (!(mode_signs() & 1))
        return -1;
    const int32_t n = (int32_t)(sim_g32(SIM_IMG_MODE_HUD_OBJECTS) - 1u) - (int32_t)sim_g32(SIM_IMG_MODE_HUD_OBJECTS + 4u);
    return n < 0 ? 0 : n > 99 ? 99 : n;
}
int app_mirror_mode_next(void) { return (mode_signs() & 2) != 0; }   /* 1: the line names what is still to come */
/* the viewed racer's speed bomb: its fuse's seconds left (1 to 9), 0 the blast, -1 none (n is the fuse's while the
 * sign 4 stands: the speed lines' sign 1 never stands with it) */
int app_mirror_mode_bomb(void)
{
    if ((mode_signs() & 5) != 4)
        return -1;
    const int32_t n = (int32_t)(sim_g32(SIM_IMG_MODE_HUD_OBJECTS) - 1u) - (int32_t)sim_g32(SIM_IMG_MODE_HUD_OBJECTS + 4u);
    return n < 0 ? 0 : n > 9 ? 9 : n;
}
int app_mirror_mode_dead(void) { return (mode_signs() & 8) != 0; }   /* 1: the viewed racer is a wreck until it drives again */
int app_mirror_mode_raw(void)   /* 1: the viewed racer's TEXT reads RAW (no map, frame rate or Now playing of ours) */
{
    static const char word[] = "RAW";
    return mode_text_is(word, sizeof word);
}
/* the viewed racer's SCORE number when its label is `label` (with its 0); -1 otherwise */
static int mode_score_under(const char *label, uint32_t size)
{
    const uint32_t n = sim_g32(SIM_IMG_MODE_HUD_SCORE), at = sim_g32(SIM_IMG_MODE_HUD_SCORE_LABEL);
    if (n == 0 || n > 100000u || at < SIM_IMG_MODE_HUD_TAG_TEXTS || at >= SIM_IMG_MODE_HUD_TAG_TEXTS + 8u * SIM_IMG_MODE_HUD_TAG_TEXT)
        return -1;
    for (uint32_t i = 0; i < size; i++)
        if (sim_g8(at + i) != (uint8_t)label[i])
            return -1;
    return (int)(n - 1u);
}
int app_mirror_mode_left(void)   /* the round's seconds left; -1 none */
{
    static const char label[] = "TIME LEFT";
    return mode_score_under(label, sizeof label);
}
int app_mirror_mode_boost(void)   /* the seconds until a mode gives the boost (its label BOOST IN); -1 none */
{
    static const char label[] = "BOOST IN";
    return mode_score_under(label, sizeof label);
}
/* the steering swapped as the pad is read (app_pad.c): Mirror mode's, turned over by a mode's INVERT (inverted
 * controls: the steering alone, the picture as it is) */
int app_mirror_steer(void)
{
    const int inverted = __atomic_load_n(&s_invert, __ATOMIC_RELAXED) && !app_tv_on();
    return (app_mirror_on() != 0) != (inverted != 0);
}

/* gfx's view hook (0): one of the shown race's views set up; its viewport's width says whether it is one of two side by side */
static void seen(uint32_t viewport)
{
    (void)viewport;
    s_views++;
    const uint32_t gx = sim_g32(GX_CONTEXT);
    if (gx < 0x80000000u || gx + 0x460u > 0x81800000u)
        return;
    const float width = sim_gf(gx + GX_VIEWPORT + 8u), efb = (float)menu_gx_efb_width();
    if (efb > 0 && width > 0 && width < NARROW * efb)
        s_narrow++;
}
/* gfx's ask at the shown frame's post point: the columns the world is mirrored in (0 none: no view this frame, or off) */
static uint32_t columns(void)
{
    const uint32_t views = s_views, narrow = s_narrow;
    s_views = s_narrow = 0;
    /* a mode's word is read only while a race is shown: off it (the menus, the course cards) nothing a mode said stays */
    const int mode = views ? mode_says_mirror() : 0;
    static const char invert[] = "INVERT";
    const int inv = views ? mode_text_is(invert, sizeof invert) : 0;
    if (__atomic_exchange_n(&s_invert, inv, __ATOMIC_RELAXED) != inv)
        app_say("mirror: the game mode's inverted steering %s", inv ? "on" : "off");
    if (__atomic_exchange_n(&s_mode, mode, __ATOMIC_RELAXED) != mode)
        app_say("mirror: the game mode's mirror %s", mode ? "on" : "off");
    if (!views || !app_mirror_on())
        return 0;
    const uint32_t c = narrow ? 2u : 1u;
    if (s_said++ == 0)
        app_say("mirror: the first mirrored picture: %u view%s, %u column%s", views, views == 1 ? "" : "s", c, c == 1 ? "" : "s");
    s_frames++;
    return c;
}
static void end_line(void)
{
    if (s_frames)
        app_say("mirror: %llu pictures mirrored", (unsigned long long)s_frames);
}
void app_mirror_start(void)
{
    gfx_set_mirror(seen, columns);
    app_at_end(end_line);
}
