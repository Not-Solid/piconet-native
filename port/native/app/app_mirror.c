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
int app_mirror_on(void) { return __atomic_load_n(&s_on, __ATOMIC_RELAXED) && !app_tv_on() && app_mirror_available(); }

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
