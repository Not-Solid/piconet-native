/* app_hw.c: the console's devices the game reaches through the SDK, natively.
 *
 *   VI     the video interface: VIWaitForRetrace is the frame loop's hook (app_frame); the rest keeps no state
 *   SI/PAD the controllers: app_pad.c, over the input module app_input.c
 *   CARD   app_card.c: slot A holds one file, the player's save (menu_progress.c's record)
 *   AR/ARQ ARAM: 16 MiB beside the arena (app_aram), DMA as a copy at once, the callback at once
 *   GX     not here: the game's own GX library (the tree) writes the command stream into stage 3b's devices
 *          (port/native/gfx gfx_dev.c), which Aurora draws
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <string.h>

#include "app_rt.h"

/* ---- VI ---- */
void VIInit(void) {}
int32_t VIConfigure(uintptr_t mode)
{
    (void)mode;
    return 0;
}
void VIFlush(void) {}
void VISetNextFrameBuffer(uintptr_t fb) { (void)fb; }
void VISetBlack(int32_t black) { (void)black; }
int32_t VIGetTvFormat(void) { return 0; } /* VI_NTSC */
uint32_t VIGetDTVStatus(void) { return 0; }
/* the next field of an interlaced picture (the movie player's field test): the native frames are whole, every field the
 * same (VI_FIELD_BELOW 1, as a progressive or non-interlaced mode answers) */
uint32_t VIGetNextField(void) { return 1; }
/* The retrace callbacks (fn_8001A78C VISetPreRetraceCallback, fn_8001A7D0 VISetPostRetraceCallback; the game's
 * driver.c sets a field counter and fn_1_3920): __VIRetraceHandler's turn, once a field, with the retrace count
 * (lbl_801A6924) it counts, before the frame's wait ends (app_vi_retrace from app_frame) */
#define VI_RETRACE_COUNT 0x801A6924u
static SIM_INST uintptr_t s_vi_pre, s_vi_post;
uintptr_t fn_8001A78C(uintptr_t cb)
{
    const uintptr_t was = s_vi_pre;
    s_vi_pre = cb;
    return was;
}
uintptr_t fn_8001A7D0(uintptr_t cb)
{
    const uintptr_t was = s_vi_post;
    s_vi_post = cb;
    return was;
}
typedef void (*vi_cb)(uint32_t count);
void app_vi_retrace(void)
{
    const uint32_t count = app_r32(VI_RETRACE_COUNT) + 1u;
    app_w32(VI_RETRACE_COUNT, count);
    sim_fn_any f = app_fn(s_vi_pre);
    if (f)
        ((vi_cb)f)(count);
    f = app_fn(s_vi_post);
    if (f)
        ((vi_cb)f)(count);
}
void VIWaitForRetrace(void) { app_frame(); }

/* ---- SI and PAD: app_pad.c (the controllers' SDK layer over app_input.c) ---- */

/* ---- CARD: app_card.c (slot A holds the player's save, menu_progress.c's record) ---- */
