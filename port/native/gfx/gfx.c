/* gfx.c: the native renderer's entry points (gfx.h). SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim_image.h"
#include "sim_arena.h"
#include "gfx.h"
#include "gfx_internal.h"

#define SDK_CPU_FIFO 0x801A6BF0u   /* the SDK's CPU FIFO object pointer (GXSetCPUFifo) */
#define SDK_GP_FIFO 0x801A6BF4u    /* the SDK's GP FIFO object pointer (GXSetGPFifo) */

void gfx_frame_use(sim_arena *a);
void ppc_fpenv_enter(void);
void ppc_fpenv_leave(void);

static int s_open;

static void finish_body(void *unused)
{
    (void)unused;
    gfx_dev_finish_outstanding();
}

/* The display state the game sets once, at its video start (fn_80070774) and when it changes, never in a frame's
 * stream: the copy filter (BP 0x53/0x54, GXSetCopyFilter's vertical filter), the display copy's y scale (BP 0x4E,
 * GXSetDispCopyYScale) and the copy clear (BP 0x4F..0x51, GXSetCopyClear). A stream that starts at a snapshot
 * lacks them; the recomp's Aurora has them from the boot. Without them Aurora's copy filter sums to 0 and every
 * picture is black. The values are the game's own: its render mode (lbl_801A6CF4) and its clear cache
 * (lbl_801A6D38 + 0xB20, fn_800744F8), written as the SDK writes them, read by the GPU ahead of the stream. */
#define GAME_RENDER_MODE 0x801A6CF4u
#define GAME_GX_CACHE 0x801A6D38u
static void bp(uint8_t *o, unsigned *n, uint32_t v)
{
    o[(*n)++] = 0x61;
    o[(*n)++] = (uint8_t)(v >> 24), o[(*n)++] = (uint8_t)(v >> 16), o[(*n)++] = (uint8_t)(v >> 8), o[(*n)++] = (uint8_t)v;
}

/* (render1-vk27, step 10 cut C) the words above as the COPY packet's keeper holds them (gfx_fzr_copies.c: GXData keeps none) */
void gfx_fzr_copy_word(uint32_t word);
void gfx_fzr_copy_start(void);
static void display_state_keep(const uint8_t *o, unsigned n)
{
    for (unsigned i = 0; i + 5 <= n; i += 5)
        gfx_fzr_copy_word((uint32_t)o[i + 1] << 24 | (uint32_t)o[i + 2] << 16 | (uint32_t)o[i + 3] << 8 | o[i + 4]);
}
static unsigned display_state_words(uint8_t *o);
static void display_state(void)
{
    uint8_t o[64];
    const unsigned n = display_state_words(o);
    gfx_dev_feed(o, n);
    display_state_keep(o, n);
    gfx_fzr_copy_start();   /* (the stream's START copy: the clear in force before its first copy) */
}
static unsigned display_state_words(uint8_t *o)
{
    const uint32_t rm = sim_g32(GAME_RENDER_MODE), cache = sim_g32(GAME_GX_CACHE);
    unsigned n = 0;
    if (rm) {
        uint8_t vf[7];
        for (int i = 0; i < 7; i++)
            vf[i] = sim_g8(rm + 0x32 + (uint32_t)i);
        bp(o, &n, 0x53000000u | vf[0] | (uint32_t)vf[1] << 6 | (uint32_t)vf[2] << 12 | (uint32_t)vf[3] << 18);
        bp(o, &n, 0x54000000u | vf[4] | (uint32_t)vf[5] << 6 | (uint32_t)vf[6] << 12);
        const float efb = (float)sim_g16(rm + 6), xfb = (float)sim_g16(rm + 8);
        const float scale = efb > 0 ? xfb / efb : 1.0f;
        bp(o, &n, 0x4E000000u | ((uint32_t)(256.0f / scale) & 0x1FFu));
    }
    if (cache) {
        uint32_t rgba = sim_g32(cache + 0xB20);
        const uint32_t z = sim_g32(cache + 0xB24);
        const char *t = getenv("GFX_TEST_CLEAR");   /* a check of the picture's way back: this RGBA clears the EFB */
        if (t)
            rgba = (uint32_t)strtoul(t, 0, 16);
        const uint32_t r = rgba >> 24, g = rgba >> 16 & 0xFF, b = rgba >> 8 & 0xFF, al = rgba & 0xFF;
        bp(o, &n, 0x4F000000u | al << 8 | r);
        bp(o, &n, 0x50000000u | g << 8 | b);
        bp(o, &n, 0x51000000u | (z & 0xFFFFFFu));
    }
    return n;
}

int gfx_init(sim_arena *a, const gfx_config *c)
{
    if (gfx_dev_open() != 0)
        return -1;
    const uint32_t cpu = sim_g32(SDK_CPU_FIFO), gp = sim_g32(SDK_GP_FIFO);
    if (!cpu || !gp) {
        fprintf(stderr, "gfx: the SDK's FIFO objects are not set (GXInit has not run in this arena)\n");
        return -1;
    }
    gfx_dev_reset(cpu, gp);
    gfx_frame_use(a);
    if (c->from_dump) {
        ppc_fpenv_enter();
        sim_call_on_stack(sim_stack_top(a), finish_body, 0);
        ppc_fpenv_leave();
    }
    if (gfx_stream_open(c->stream_path) != 0) {
        fprintf(stderr, "gfx: cannot write %s\n", c->stream_path);
        return -1;
    }
    if (c->aurora_library && gfx_aurora_start(c) != 0)
        return -1;
    display_state();
    s_open = 1;
    return 0;
}

/* a background race's GXInit (gfx.h): its devices in its own arena, nothing more (Aurora and the stream are the
 * process's, the display state is the shown race's) */
int gfx_init_background(void)
{
    if (gfx_dev_open() != 0)
        return -1;
    const uint32_t cpu = sim_g32(SDK_CPU_FIFO), gp = sim_g32(SDK_GP_FIFO);
    if (!cpu || !gp)
        return -1;
    gfx_dev_reset(cpu, gp);
    {   /* (render1-vk27) its copies' words from its own memory, as the shown race's (display_state): not fed, kept */
        uint8_t o[64];
        display_state_keep(o, display_state_words(o));
    }
    return 0;
}

/* The simulation manager's presentation tasks, by retail address (port/native/sim/sim_frame.c: SKIP and EFFECTS).
 * Sound (machine sound, its start) and rumble are stage 3a's; GameResultCtrl is the results' (it runs as drawing). */
static const uint32_t s_pres_tasks[] = {
    0x98230, /* burner */ 0x58694, /* effects */ 0x128F54, /* Check */ 0xD2404, /* Face */ 0x90E0, /* chase camera */
    0xEE44, /* TV cameras */ 0xDCED0, /* FixCameraExec */ 0x6394, /* CameraExec */ 0x56D4C, /* CarShadowCalc */
    0x14A028, /* GameResultCtrl */ 0x15E1E8, /* count_down_event */ 0x15E220, /* ex_time_cnt */
};

static int is_pres_task(uint32_t fn)
{
    for (unsigned i = 0; i < sizeof s_pres_tasks / sizeof s_pres_tasks[0]; i++)
        if (fn == SIM_TEXT(s_pres_tasks[i]))
            return 1;
    return 0;
}

int gfx_presentation_task(uint32_t fn, uint32_t arg)
{
    if (!is_pres_task(fn))
        return 0;
    ((sim_fn_v1)sim_fn_host(fn))(sim_host(arg));
    return 1;
}

/* Until the step calls gfx_presentation_task in its walk (stage 2's hook): after the frame's last step, the
 * presentation tasks of the simulation manager in their lists' order, with the task manager's words as fn_1_407C
 * keeps them (the same walk as sim_frame.c's). Their order against the sim's tasks of the same step differs: each
 * runs after every sim task of its step instead of between them. Only tools/gfxrun.c calls this: the native program
 * runs the game's own walk. */
typedef struct { uint32_t mgr; } walk_ctx;
static void pres_walk_body(void *p)
{
    const uint32_t mgr = ((walk_ctx *)p)->mgr;
    const uint32_t skip = sim_g32(mgr + 16);
    for (uint32_t k = 0; k < 32; k++) {
        if (skip & (1u << k))
            continue;
        uint32_t node = sim_g32(sim_g32(mgr + 24 + 4 * k) + 8);
        while (node) {
            const uint32_t fn = sim_g32(node);
            sim_s32(mgr + 8, node);
            sim_s32(SIM_BSS(0xDAC), mgr);
            sim_s32(SIM_BSS(0xDA8), mgr);
            if (fn != 0)
                gfx_presentation_task(fn, sim_g32(node + 4));
            if (sim_g32(mgr + 8) == node)
                node = sim_g32(node + 8);
            else
                node = 0;
        }
    }
    sim_s32(mgr + 8, 0);
    sim_s32(SIM_BSS(0xDAC), mgr);
    sim_s32(SIM_BSS(0xDA8), 0);
}

void gfx_run_presentation_tasks(sim_arena *a)
{
    walk_ctx w = {sim_g32(SIM_BSS(0x3C00 + 0x21F88))};
    ppc_fpenv_enter();
    sim_call_on_stack(sim_stack_top(a), pres_walk_body, &w);
    ppc_fpenv_leave();
}

int gfx_take_picture(gfx_picture *out)
{
    return gfx_aurora_take(&out->rgba, &out->width, &out->height, &out->copy);
}

int gfx_wait_pictures(uint32_t ms) { return gfx_aurora_wait(ms); }

void gfx_pipelines_ahead(const char *set) { gfx_aurora_pipelines_ahead(set); }
int gfx_veil(int ask) { return gfx_aurora_veil(ask); }
long long gfx_presents_shown(void) { return gfx_aurora_presents_shown(); }

void gfx_get_counts(gfx_counts *o)
{
    memset(o, 0, sizeof *o);
    o->bursts = gfx_dev_counts.bursts;
    o->unlinked_bursts = gfx_dev_counts.unlinked_bursts;
    o->gp_bursts = gfx_dev_counts.gp_bursts;
    o->draws = gfx_dev_counts.draws;
    o->xfb_copies = gfx_copies_shown();   /* (the shown race's, from any thread) */
    o->draw_done = gfx_dev_counts.draw_done;
    o->tokens = gfx_dev_counts.tokens;
    o->unknown_opcodes = gfx_dev_counts.unknown_opcodes;
    o->no_handler = gfx_dev_counts.no_handler;
    o->stream_bytes = gfx_stream_total();
}

void gfx_shutdown(void)
{
    if (!s_open)
        return;
    if (gfx_dev_counts.lists)   /* (render1-vk111: a list is walked here for its CPU words; render1-vk116: drawn as a kit and a row,
                                 * gfx_fzr_imm.c's line "THE DISPLAY LISTS") */
        fprintf(stderr, "gfx: display lists: %llu calls walked for their CPU words\n", (unsigned long long)gfx_dev_counts.lists);
    const gfx_tex_write_stats *w = &gfx_tex_write_counts;
    if (w->calls)
        fprintf(stderr, "gfx: texture writes told: %llu writes heard, %llu ranges told (%llu bytes), %llu widened\n",
                (unsigned long long)w->calls, (unsigned long long)w->told, (unsigned long long)w->told_bytes,
                (unsigned long long)w->widened);
    const gfx_worker_tex_stats *h = &gfx_worker_tex_counts;
    if (h->ranges)
        fprintf(stderr, "gfx: worker textures held at their frame: %llu ranges (%llu bytes), %llu copies made, %llu draws "
                "pointed at a copy, %llu frames kept the copy before; %llu copies over a frame Aurora had not drawn yet, "
                "%llu ranges with no room; the copies' own time %.3f us a frame over %llu frames (%llu us in all), %.1f lookups a frame\n",
                (unsigned long long)h->ranges, (unsigned long long)h->range_bytes,
                (unsigned long long)h->copies, (unsigned long long)h->redirects, (unsigned long long)h->kept,
                (unsigned long long)h->over_undrawn, (unsigned long long)h->no_room,
                (double)h->copy_ns / 1e3 / (double)(gfx_dev_counts.xfb_copies ? gfx_dev_counts.xfb_copies : 1),
                (unsigned long long)gfx_dev_counts.xfb_copies, (unsigned long long)(h->copy_ns / 1000u),
                (double)h->lookups / (double)(gfx_dev_counts.xfb_copies ? gfx_dev_counts.xfb_copies : 1));
    gfx_stream_close();
    gfx_aurora_stop();
    s_open = 0;
}
