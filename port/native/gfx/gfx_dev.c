/* gfx_dev.c: the hardware the drawing code writes (handbook/gfx.md, "The GX device").
 *
 * The decomp's drawing is the console's: the SDK's GX library and the game's own code write commands to the
 * write-gather pipe (0xCC008000), which the processor interface (PI) puts into the CPU FIFO in main memory 32 bytes
 * at a time; with the FIFO linked to the graphics processor (CP control bit 4) the same bytes are the GPU's command
 * stream. That is what this file is, and nothing more:
 *
 *   - the device pages (CP 0xCC000000, PE 0xCC001000, VI 0xCC002000, PI 0xCC003000, MI 0xCC004000) are arena memory,
 *     committed here, so a register written through a volatile or a plain pointer holds its value, as Dolphin's
 *     register files do; the registers the GPU side changes (the PI write pointer, the CP's FIFO pointers, the PE's
 *     interrupt status and token) are written back here as the console's GPU would leave them;
 *   - the write-gather pipe gathers 32 bytes, writes them at the PI's write pointer into main memory (wrapping from
 *     the FIFO's end to its base), and, linked, hands them to the sinks (gfx_stream.c);
 *   - the GPU side reads the stream as the command processor does, command by command (the vertex sizes from the
 *     stream's own CP registers), for what the CPU waits on: a draw-done (BP 0x45) and a token (BP 0x47/0x48) are
 *     answered at once by the SDK's own interrupt handlers, and a copy to the display (BP 0x52 with the XFB bit) ends
 *     a picture;
 *   - the EFB peek window (0xC8000000, 8 MiB: the colour peeks below +0x400000, the Z peeks above, GXPeekZ's 0x400000
 *     bit) is memory too: the CPU's peeks read 0 (handbook/gfx.md, "The GX device"). Course 14's lens flare (fn_1_9E1D0) peeks Z.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include "sim_mem.h"
#include "host_cpu.h"   /* host_ticks (L-ARM.5) */
#include "sim_os.h"
#include "sim_arena.h"
#include "gfx_internal.h"
#include "gfx.h"
/* app_launch.c (app_launch.h): one of our handlers for the program's end, in place of atexit */
void app_at_end(void (*fn)(void));

__thread int gfx_background;   /* gfx.h: a background race runs: nothing of its stream goes on */
__thread int gfx_layer;        /* gfx.h: what a background race's stream is kept for (0 nothing, 1 the outgoing race, 2 the coming one) */

/* The hot state in two structs (DESIGN.md piece A/B, "TLS on the hot paths"). On Windows each thread-local variable a
 * function reads costs a chain of three loads (_tls_index, the TEB's array, the slot) in every block that reads it, and
 * the compiler shares one chain only between reads of the same variable: the gather pipe's words, the CP's state and
 * the reading's per-thread words, separate, cost 2-13 chains in each of the functions called per GX word and command
 * (gfx_wg_put32, command, vertex_size, gpu_read). One variable each: one chain a function. The names stay (macros).
 * s_gi: the race's own (SIM_INST, swapped with its instance): the write-gather pipe and the race's own stream positions
 * (bytes its gather pipe sent to its FIFO, bytes its command processor read: gpu_read; a layer is put in the stream
 * where the shown race's own bytes stood when it was asked for, the GP reading a frame while the CPU makes the next:
 * gfx_layer_send), its CPU FIFO's check (fifo_check), the direct reading (gfx_dev_direct) and the command processor's
 * view of the stream (s_cp: what the CPU waits on). s_gt: the reading thread's (a view's runner reads its own stream). */
static SIM_INST struct gfx_inst {
    uint8_t gather[32];
    unsigned gathered;
    uint64_t fifo_written, fifo_read;
    uint32_t fifo_wp;
    uint64_t fifo_unread;
    int direct;
    int vcap;              /* (render1 step 5) the immediate draw's vertex copy is armed: every put goes to gfx_vcap_put first */
    struct {
    uint32_t vcd_lo, vcd_hi, vat[3][8];   /* the vertex state a list is read under (its event's, from GXData) */
    uint32_t mtx_a;        /* the matrix index register A (CP 0x30): bits 0-5 the current position matrix (the tap's) */
    uint8_t buf[40];       /* (the tap's framing only: the command being read) */
    unsigned have, need;   /* the current command's bytes so far and in all (0: none open) */
    uint64_t skip;         /* a draw's vertex bytes still to pass */
    int cut;               /* a copy to the display was read inside a list: its cut comes after the list */
    } cp;
    struct {               /* (render1-vk46) THE EVENTS not delivered yet, in order: [at, n) of b (ev_push, ev_run) */
    uint8_t *b;
    size_t n, at, cap;
    uint64_t seq, popped;  /* events pushed and taken so far (a layer's tie with an event at its place: the one pushed first goes
                            * first: the layer's seq is the events pushed before it) */
    } ev;
} s_gi;
static __thread struct gfx_thr {
    uint8_t vsize_ok;
    struct { uint32_t lo, hi, a, b, c; unsigned n; } vsize[8];
    int run_on;
    uint64_t run_added;
    uint64_t run_r0, run_n;   /* a run read at once (gfx_dev_read_ahead_run): the read count at its start, its bytes */
} s_gt;
#define s_gather s_gi.gather
#define s_gathered s_gi.gathered
#define s_fifo_written s_gi.fifo_written
#define s_fifo_read s_gi.fifo_read
#define s_fifo_wp s_gi.fifo_wp
#define s_fifo_unread s_gi.fifo_unread
#define s_direct s_gi.direct
#define s_cp s_gi.cp
#define s_ev s_gi.ev
#define s_vsize_ok s_gt.vsize_ok
#define s_vsize s_gt.vsize
#define s_run_on s_gt.run_on
#define s_run_added s_gt.run_added
#define s_run_r0 s_gt.run_r0
#define s_run_n s_gt.run_n
/* the layers' frames (gfx.h gfx_layer_send): the frame being read and the last whole one, per layer */
/* A kept layer (lay_kept: 1, the outgoing race of a fade, and the views GFX_VIEW_LAYER ..): its frames go into the shown
 * stream one after another, every frame. fl: each frame's AURORA_LIST_COVER / KEEP, as tl_out flags the shown race's (its
 * bytes go as stream bytes, which the library no longer searches: render1-vk111) */
static struct lay {
    uint8_t *b[2]; size_t n[2], cap[2]; int cur, whole; uint64_t frames, draws, whole_draws;
    uint32_t fl[2];
    uint64_t sent, sent_again;   /* (a view's: gfx_layer_sends) */
    uint64_t laid;               /* (render1-vk148: gfx_layer_laid; written by the shown race, read by the layer's race) */
    uint64_t bias;               /* (render1-vk171: the race whose frames these are: its memory, at its last whole frame) */
    uint64_t held_back;          /* (render1-vk171: sends held back, its race's model files not all told) */
} s_lay[GFX_LAYERS];
/* (render1-vk148) frame `no` of layer l laid into the shown stream (gfx.h gfx_layer_laid) */
static void lay_laid(struct lay *l, uint32_t no)
{
    const uint64_t was = __atomic_load_n(&l->laid, __ATOMIC_ACQUIRE);
    uint32_t s = (uint32_t)(was >> 32), m = (uint32_t)was;
    if (no >= s)
        m = no - s >= 32u ? 1u : (m << (no - s)) | 1u, s = no;
    else if (s - no < 32u)
        m |= 1u << (s - no);
    __atomic_store_n(&l->laid, (uint64_t)s << 32 | m, __ATOMIC_RELEASE);
}
static int lay_kept(int layer) { return layer == 1 || (layer >= GFX_VIEW_LAYER && layer < GFX_LAYERS); }
/* the write-gather pipe (below) and the race's own stream positions: bytes its gather pipe sent to its FIFO, bytes its
 * command processor read (gpu_read); a layer is put in the stream where the shown race's own bytes stood when it was
 * asked for (the GP reads a frame while the CPU makes the next: gfx_layer_send) */
/* (s_gi below) */
/* the layers asked for and not yet reached in the stream, in order (a fade's layer and every view's in one frame); an entry
 * of layer 0 carries only the copy waits' word (gfx_copy_waits_off); layer -1 an entry let go (gfx_layer_forget) */
enum { LAY_PEND_MOST = 16 };
/* ... a view's layer (GFX_VIEW_LAYER ..) carries its frame's bytes taken at its send (snap): its instance may run on a
 * runner of its own (DESIGN.md piece B), whose next frame's end would change the layer's buffers before the stream
 * reaches the entry */
/* (render1-vk46) seq: the shown race's events pushed before it (s_ev.seq at its ask): an event at its place goes first only when
 * it was pushed first (ev_run) */
static struct lay_pend { int layer, nowait; uint64_t at; uint8_t *ram; uint32_t flags; uint8_t *snap; size_t snap_n; uint64_t seq; uint32_t snap_fl; } s_lay_q[LAY_PEND_MOST];
static unsigned s_lay_qh, s_lay_qn;
static struct lay_pend *lay_tail(void) { return s_lay_qn ? &s_lay_q[(s_lay_qh + s_lay_qn - 1) % LAY_PEND_MOST] : 0; }
static int lay_due(void) { return s_lay_qn && s_fifo_read >= s_lay_q[s_lay_qh].at; }
static void lay_emit(void);
static int s_lay_debug = -1, s_lay_debug_n;   /* (read at the first command: gfx_dev_open) */   /* GFX_LAYER_DEBUG=1: where the layers land against the shown copies */
static uint32_t cover_flags(const uint8_t *p, size_t n);
static void lay_put(const uint8_t *p, size_t n)
{
    struct lay *l = &s_lay[gfx_layer];
    const int c = l->cur;
    l->fl[c] |= cover_flags(p, n);
    if (l->n[c] + n > l->cap[c]) {
        size_t cap = l->cap[c] ? l->cap[c] : 1u << 20;
        while (cap < l->n[c] + n)
            cap *= 2;
        uint8_t *q = (uint8_t *)realloc(l->b[c], cap);
        if (!q)
            return;   /* (no room: this frame is short, the whole one before stays) */
        l->b[c] = q, l->cap[c] = cap;
    }
    memcpy(l->b[c] + l->n[c], p, n);
    l->n[c] += n;
}
/* (render1-vk163) WHAT A LAYER's FRAME WAS GIVEN, kept beside its bytes: the given store's packets (texels, an object's words:
 * gfx_given_landed) spliced into the frame being filled. A race behind cut to (app_races.c, the cut) is shown from the middle of
 * that frame: its GP side reads the rest into the shown stream (gfx_move_ram), and the frame's bytes so far go with the layer
 * (gfx_layer_forget). Its rows read after the cut name texels given before it, whose packets were in those bytes: FAILED binds
 * 87-90 at a lobby race's cut in 5 walks of 6 (the game's 2D bitmaps, fn_1_4EDAC's GXBegin, 64x64 / 72x72 maps: no-late-reads.md
 * session 8). The cut hands them over first (gfx_layer_hand_over): the copy reaches the renderer before the rows that need it */
static struct { uint8_t *b; size_t n, cap; unsigned k; } s_lay_gv[GFX_LAYERS][2];
static void lay_gv_put(int layer, const uint8_t *p, size_t n)
{
    __typeof__(&s_lay_gv[0][0]) g = &s_lay_gv[layer][s_lay[layer].cur];
    if (g->n + n > g->cap) {
        size_t cap = g->cap ? g->cap : 1u << 16;
        while (cap < g->n + n)
            cap *= 2;
        uint8_t *q = (uint8_t *)realloc(g->b, cap);
        if (!q) {
            fprintf(stderr, "gfx: FAILURE: no room to keep a layer frame's given packets (%zu bytes): a cut from it would lose them\n", n);
            return;
        }
        g->b = q, g->cap = cap;
    }
    memcpy(g->b + g->n, p, n);
    g->n += n, g->k++;
}
/* the live fade's warm-up (gfx_layer_send): the coming race's first frame that drew its machines' drop-shadow pictures (the
 * game draws them once, in its first drawing), kept; s_lay_shadowed: the frame being read draws one (a SHADOW event: gfx_draw_mark's
 * AURORA_TAG_SHADOW in that race's stream). (render1-vk46: the GX state it began under is no longer kept: nobody reads it) */
static struct { uint8_t *b; size_t n; uint32_t fl, no; } s_lay_shadow;   /* (render1-vk148: no, its layer frame's number) */
static int s_lay_shadowed;
static void lay2_keep_shadow(struct lay *l)
{
    if (!s_lay_shadowed || s_lay_shadow.b || !l->n[l->cur] || !(s_lay_shadow.b = (uint8_t *)malloc(l->n[l->cur])))
        return;
    memcpy(s_lay_shadow.b, l->b[l->cur], l->n[l->cur]);
    s_lay_shadow.n = l->n[l->cur], s_lay_shadow.fl = l->fl[l->cur], s_lay_shadow.no = (uint32_t)l->frames + 1u;
    if (getenv("APP_RACES_LOG"))
        fprintf(stderr, "gfx: the coming race's frame %llu drew its shadow pictures: kept for its warm-up (%zu bytes)\n",
                (unsigned long long)l->frames + 1, s_lay_shadow.n);
}
static void lay2_frame_end(struct lay *l)
{
    lay2_keep_shadow(l);
    s_lay_shadowed = 0;
}
/* the layer race's copy to the display: its frame is whole */
static void lay_frame_end(void)
{
    struct lay *l = &s_lay[gfx_layer];
    if (gfx_layer == 2)
        lay2_frame_end(l);
    l->whole = l->cur, l->cur ^= 1, l->n[l->cur] = 0, l->fl[l->cur] = 0, l->frames++, l->whole_draws = l->draws, l->draws = 0;
    __atomic_store_n(&l->bias, (uint64_t)(uintptr_t)ppc_mem_bias, __ATOMIC_RELEASE);   /* (render1-vk171: gfx_layer_send's rule) */
    s_lay_gv[gfx_layer][l->cur].n = 0, s_lay_gv[gfx_layer][l->cur].k = 0;   /* (render1-vk163: the frame being filled's given packets) */
    if (s_lay_debug > 0 && gfx_layer == 1 && l->frames < 12)
        fprintf(stderr, "gfx layer debug: layer %d frame %llu whole (%llu draws) at shown copy %llu\n", gfx_layer,
                                 (unsigned long long)l->frames, (unsigned long long)l->whole_draws,
                                 (unsigned long long)gfx_dev_counts.xfb_copies);
}
#include "gxruntime/aurora_present.h"   /* the commands in GXAurora.h */
#ifndef AURORA_FEATURE_TEX_WRITES
#define AURORA_FEATURE_TEX_WRITES 2u   /* the same for the texture writes told (aurora/texwrite) */
#endif
#ifndef AURORA_FEATURE_HOST_COPIES
#define AURORA_FEATURE_HOST_COPIES 4096u   /* the host's textures and copies by host address (aurora/hostdraw) */
#endif
#if defined(__linux__)
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

#define CP 0xCC000000u
#define PE 0xCC001000u
#define PI 0xCC003000u
#define DEV_PAGES 0x00010000u
#define EFB_PEEK 0xC8000000u
#define EFB_PEEK_SIZE 0x00800000u
#define RAM_SIZE 0x01800000u

__thread gfx_dev_stats gfx_dev_counts;
static uint64_t s_copies_shown;   /* (atomic) the shown race's copies to the display, as its thread counts them */
uint64_t gfx_copies_shown(void) { return __atomic_load_n(&s_copies_shown, __ATOMIC_RELAXED); }
uint64_t gfx_shown_written, gfx_shown_read;   /* gfx_internal.h */
/* the background race's bursts written to its GP FIFO and not yet read by its GPU (unlinked): the shown race's unread
 * ones from its cut on (gfx_move_ram). Before, the places counted both races' bursts, and the old race's last list,
 * written and never read, put every request a list ahead of its copy from the first cut on: no request met its copy
 * and the pictures between stopped, 60 a second with High refresh at 240 (owner, menu-dev 98400915, 2026-11-15) */
static __thread uint64_t s_bg_unread;   /* (per thread: the coming race's is the game thread's; a view's runner keeps its own) */

static uint16_t cp_r(unsigned i) { return sim_ld16(ppc_mem_bias + CP + 2 * i); }
static void cp_w(unsigned i, uint16_t v) { sim_st16(ppc_mem_bias + CP + 2 * i, v); }
static uint32_t pi_r(unsigned off) { return sim_ld32(ppc_mem_bias + PI + off); }
static void pi_w(unsigned off, uint32_t v) { sim_st32(ppc_mem_bias + PI + off, v); }
static uint16_t pe_r(unsigned i) { return sim_ld16(ppc_mem_bias + PE + 2 * i); }
static void pe_w(unsigned i, uint16_t v) { sim_st16(ppc_mem_bias + PE + 2 * i, v); }


/* (nogxT) AURORA_STAGE_CPU (the renderer's fzr/stagecpu.hpp): the reader's own stages on the shown race's thread, summed here by
 * the time stamp counter (a clock a STAGE; the list replay, entered once a list call, one call in 61) and handed to the
 * renderer's table once a frame (where the frame's packet is put): gt_reading = gfx_gpu_run's whole reading (it holds the two
 * below and every recorder call), gt_list_replay = a list call's register writes replayed into the recorder, gt_to_sinks = the
 * bytes handed on */
enum { STG_READ, STG_SINK, STG_N };
static inline uint64_t rt_now(void) { return host_ticks(); }
static int s_stg = -1;
static uint64_t s_stg_c[STG_N], s_stg_n[STG_N], s_stg_b[STG_N];
static uint32_t (SIM_HOSTCALL *s_stg_is)(void);
static void (SIM_HOSTCALL *s_stg_add)(const char *, uint64_t, uint64_t, uint64_t);
void *gfx_aurora_rec_sym(const char *name);   /* gfx_aurora.c */
static int stg_on(void)
{
    if (__builtin_expect(s_stg < 0, 0)) {
        *(void **)&s_stg_is = gfx_aurora_rec_sym("aurora_present_stage_cpu_on");
        if (!s_stg_is)
            return 0;   /* (the renderer is not loaded yet) */
        *(void **)&s_stg_add = gfx_aurora_rec_sym("aurora_present_stage_cpu");
        s_stg = s_stg_is && s_stg_add && s_stg_is() ? 1 : 0;
    }
    return s_stg;
}
static void stg_hand(void)
{
    static const char *const name[STG_N] = {"gt_reading", "gt_to_sinks"};
    if (s_stg <= 0)
        return;
    for (int k = 0; k < STG_N; k++)
        if (s_stg_n[k])
            s_stg_add(name[k], s_stg_c[k], s_stg_n[k], s_stg_b[k]), s_stg_c[k] = s_stg_n[k] = s_stg_b[k] = 0;
}

/* ---- the command processor's view of the stream: what the CPU waits on ---- */
/* the CP's state: s_cp (s_gi, at the top) */

static const unsigned DIRECT_SIZE_POS[5] = {1, 1, 2, 2, 4};
static unsigned comp_bytes(unsigned fmt) { return fmt < 5 ? DIRECT_SIZE_POS[fmt] : 4; }
static unsigned color_bytes(unsigned fmt)
{
    static const unsigned b[8] = {2, 3, 4, 2, 3, 4, 4, 4};
    return b[fmt & 7];
}

/* A vertex's bytes in format `v` (the CP's VCD and VAT registers, as Dolphin's VertexLoader sizes them) */
static unsigned vertex_size_of(unsigned v);
/* A vertex's bytes under the CP's vertex state for format v, kept for the state it was worked out under (the state is
 * set from several places: the stream's CP writes, the list cache's states, the background race's hand-over), so a draw
 * asks five compares, not the walk below (the cost map, 2026-11-17: about 0.1 ms of a menu frame). By value: right in
 * every race whatever wrote the state. */
/* s_vsize, s_vsize_ok: s_gt (per thread: a view's runner reads its own stream) */
static unsigned vertex_size(unsigned v)
{
    const uint32_t lo = s_cp.vcd_lo, hi = s_cp.vcd_hi, a = s_cp.vat[0][v], b = s_cp.vat[1][v], c = s_cp.vat[2][v];
    if ((s_vsize_ok >> v & 1u) && s_vsize[v].lo == lo && s_vsize[v].hi == hi && s_vsize[v].a == a && s_vsize[v].b == b &&
        s_vsize[v].c == c)
        return s_vsize[v].n;
    const unsigned n = vertex_size_of(v);
    s_vsize[v].lo = lo, s_vsize[v].hi = hi, s_vsize[v].a = a, s_vsize[v].b = b, s_vsize[v].c = c, s_vsize[v].n = n;
    s_vsize_ok |= (uint8_t)(1u << v);
    return n;
}
static unsigned vertex_size_of(unsigned v)
{
    const uint32_t lo = s_cp.vcd_lo, hi = s_cp.vcd_hi, a = s_cp.vat[0][v], b = s_cp.vat[1][v], c = s_cp.vat[2][v];
    unsigned n = 0;
    for (unsigned i = 0; i < 9; i++)          /* position/normal matrix index, the eight texture matrix indices */
        n += (lo >> i) & 1u;
    unsigned d = (lo >> 9) & 3u;              /* position */
    if (d == 1)
        n += comp_bytes((a >> 1) & 7u) * (((a >> 0) & 1u) ? 3u : 2u);
    else if (d >= 2)
        n += d - 1;
    d = (lo >> 11) & 3u;                      /* normal (and binormal, tangent) */
    if (d) {
        const unsigned nbt = (a >> 9) & 1u, idx3 = (a >> 31) & 1u;
        if (d == 1)
            n += comp_bytes((a >> 10) & 7u) * (nbt ? 9u : 3u);
        else
            n += (d - 1) * (nbt && idx3 ? 3u : 1u);
    }
    for (unsigned k = 0; k < 2; k++) {        /* the two colours */
        d = (lo >> (13 + 2 * k)) & 3u;
        if (d == 1)
            n += color_bytes((a >> (14 + 4 * k)) & 7u);
        else if (d >= 2)
            n += d - 1;
    }
    /* the eight texture coordinates: count bit and format of each, across VAT A, B and C */
    static const struct { uint8_t reg, cnt, fmt; } tc[8] = {
        {0, 21, 22}, {1, 0, 1}, {1, 9, 10}, {1, 18, 19}, {1, 27, 28}, {2, 5, 6}, {2, 14, 15}, {2, 23, 24}};
    for (unsigned t = 0; t < 8; t++) {
        d = (hi >> (2 * t)) & 3u;
        if (d == 1) {
            const uint32_t r = tc[t].reg == 0 ? a : tc[t].reg == 1 ? b : c;
            n += comp_bytes((r >> tc[t].fmt) & 7u) * (((r >> tc[t].cnt) & 1u) ? 2u : 1u);
        } else if (d >= 2)
            n += d - 1;
    }
    return n;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
/* a CP register write (0x08 r v): the vertex descriptors and formats, the matrix index A (what sizes and places a draw) */
static void cp_write(uint8_t r, uint32_t v)
{
    if (r == 0x50)
        s_cp.vcd_lo = v;
    else if (r == 0x60)
        s_cp.vcd_hi = v;
    else if (r >= 0x70 && r < 0xA0)
        s_cp.vat[(r - 0x70) >> 4][r & 7] = v;
    else if (r == 0x30)
        s_cp.mtx_a = v;
}

/* The SDK's interrupt handlers, compiled from the decomp with the rest of GX (weak: a build without them answers the
 * waits by the registers alone). They read and clear the PE's status register, set the SDK's flags, call the game's
 * callbacks (the draw-done one sets fn_8006FDEC's word) and wake the waiting thread (one thread natively: a no-op). */
extern void GXFinishInterruptHandler(int16_t interrupt, void *context) __attribute__((weak));
extern void GXTokenInterruptHandler(int16_t interrupt, void *context) __attribute__((weak));

static int debug_level(void);
static void finish_interrupt(void)
{
    gfx_dev_counts.draw_done++;
    if (__builtin_expect(debug_level() >= 1, 0))
        fprintf(stderr, "gfx_dev: draw done %llu (PE %04x)\n", (unsigned long long)gfx_dev_counts.draw_done, pe_r(5));
    pe_w(5, (uint16_t)(pe_r(5) | 8u));        /* PE_INTRPT_STATUS: the finish bit */
    if (!(pe_r(5) & 2u))                      /* its interrupt not enabled */
        return;
    if (GXFinishInterruptHandler)
        GXFinishInterruptHandler(0x13, 0);
    else
        gfx_dev_counts.no_handler++;
}

static void token_interrupt(uint16_t token)
{
    gfx_dev_counts.tokens++;
    pe_w(7, token);
    pe_w(5, (uint16_t)(pe_r(5) | 4u));
    if (!(pe_r(5) & 1u))
        return;
    if (GXTokenInterruptHandler)
        GXTokenInterruptHandler(0x12, 0);
    else
        gfx_dev_counts.no_handler++;
}

/* ---- The next race's textures made ahead (gfx.h gfx_next_textures_*) ----
 * At a course switch's cut Aurora met the new course's textures at their first draws and made them all at once: 30-90 ms
 * of its stream thread in each of the new race's first frames, the pictures stopped for about 0.1 s (owner 2026-11-15:
 * "an extremely brief stutter" at each new track). The background race's stream is read here as ever (for its
 * interrupts) and handed to no one: the textures its draws load (each texture map's registers at its image address's
 * write, the SDK's GXLoadTexObj order: mode0, mode1, image0, then image3) are kept, once each, and once it waits at its
 * gate they go to Aurora in the shown race's frames, a share a frame, with their texels as they are in its memory
 * (GX_AURORA_PREPARE_TEXTURE: Aurora hashes, decodes and uploads them into its cache by content, so the cut's draws
 * find them there). Palette formats are left out (their TLUTs are not given). */
typedef struct { uint32_t mode0, mode1, image0, image3; } next_tex;
static next_tex *s_next;
static uint32_t s_next_n, s_next_cap, s_next_sent, s_next_said;
static uint32_t s_next_slot[4096];   /* s_next's index + 1 by a hash of the registers (0: free) */
static uint32_t s_next_regs[8][3];   /* the background race's mode0, mode1, image0 per texture map */
static const uint8_t *s_next_ram;    /* the background race's main memory while its textures go (0: none to send) */
static uint64_t s_next_bytes;

/* a texture's bytes in main memory (GXGetTexBufferSize: its levels in whole tiles of 32 bytes), 0 for a palette format */
static uint32_t tex_bytes(const next_tex *t)
{
    const uint32_t fmt = (t->image0 >> 20) & 15u;
    uint32_t w = (t->image0 & 0x3FFu) + 1, h = ((t->image0 >> 10) & 0x3FFu) + 1, bw, bh, tile = 32;
    switch (fmt) {
    case 0: case 14: bw = 8, bh = 8; break;          /* I4, CMPR */
    case 1: case 2: bw = 8, bh = 4; break;           /* I8, IA4 */
    case 3: case 4: case 5: bw = 4, bh = 4; break;   /* IA8, RGB565, RGB5A3 */
    case 6: bw = 4, bh = 4, tile = 64; break;        /* RGBA8 */
    default: return 0;                               /* C4, C8, C14X2 (palettes), and no texture format */
    }
    const uint32_t filter = (t->mode0 >> 5) & 7u;
    const int mips = filter == 1 || filter == 2 || filter == 5 || filter == 6;
    const uint32_t levels = mips ? ((t->mode1 >> 8) & 0xFFu) / 16u + 1u : 1u;
    uint32_t bytes = 0;
    for (uint32_t l = 0; l < levels && l < 11; l++) {
        bytes += ((w + bw - 1) / bw) * ((h + bh - 1) / bh) * tile;
        if (w == 1 && h == 1)
            break;
        w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1;
    }
    return bytes;
}

static void next_tex_reg(uint8_t r, uint32_t v)
{
    const uint32_t idx = r - 0x80u, kind = (idx & 0x1Fu) / 4u, map = (idx & 3u) + (idx >= 0x20u ? 4u : 0u);
    if (kind <= 2) {
        s_next_regs[map][kind] = v;
        return;
    }
    if (kind != 5)
        return;
    const next_tex t = {s_next_regs[map][0], s_next_regs[map][1], s_next_regs[map][2], v};
    if (!tex_bytes(&t))
        return;
    uint32_t h = (t.image3 * 2654435761u) ^ (t.image0 * 40503u) ^ (t.mode0 & 0xE0u) ^ (t.mode1 & 0xFF00u);
    for (uint32_t probe = 0; probe < 4096; probe++) {
        uint32_t *slot = &s_next_slot[(h + probe) & 4095u];
        if (*slot == 0) {
            if (s_next_n == s_next_cap) {
                const uint32_t cap = s_next_cap ? s_next_cap * 2 : 512;
                if (cap > 3000)
                    return;   /* (the table's room: a race's textures are some hundreds) */
                next_tex *q = (next_tex *)realloc(s_next, cap * sizeof *q);
                if (!q)
                    return;
                s_next = q, s_next_cap = cap;
            }
            s_next[s_next_n++] = t;
            *slot = s_next_n;
            return;
        }
        const next_tex *o = &s_next[*slot - 1];
        if (o->image3 == t.image3 && o->image0 == t.image0 && ((o->mode0 ^ t.mode0) & 0xE0u) == 0 &&
            ((o->mode1 ^ t.mode1) & 0xFF00u) == 0)
            return;
    }
}




unsigned long long gfx_copy_bp_read;   /* (render1-vk27) the shown stream's copy commands (BP 0x52) read */
unsigned long long gfx_copy_pk_shown;  /* (render1-vk30) the COPY packets spliced into the shown stream (pk_splice_body) */

/* The bytes of the command that opcode `op` starts (a draw's and an XF write's header only: the rest is skipped) */
static unsigned command_length(uint8_t op)
{
    if (op >= 0x80)                           /* a draw: opcode, count (u16), then the vertices */
        return 3;
    switch (op) {
    case 0x00: case 0x48: case 0x44: return 1;  /* NOP, vertex cache invalidate, (unknown, one byte) */
    case 0x08: return 6;
    case 0x10: return 5;                      /* the header; its words are skipped after */
    case 0x20: case 0x28: case 0x30: case 0x38: return 5;
    case 0x40: return 9;                      /* call a display list (its bytes are in memory) */
    case 0x61: return 5;
    case 0x50: return 7;                      /* Aurora's command: gfx_frame.c's draw mark (sub 0x0060, a u32); its draw
                                               * identity (sub 0x0061, two u32) is longer: the stream parser's own test */
    default:
        gfx_dev_counts.unknown_opcodes++;
        return 1;
    }
}

/* GX_AURORA_SCENE_LOAD's commands read here (gfx.h gfx_scene_load_counts: the stream check of the scene load's bytes) */
static uint64_t s_sl_read, s_sl_bytes;
static void scene_load_read(uint32_t size)
{
    __atomic_add_fetch(&s_sl_read, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&s_sl_bytes, size, __ATOMIC_RELAXED);
}
void gfx_scene_load_read_counts(uint64_t *commands, uint64_t *bytes)
{
    *commands = __atomic_load_n(&s_sl_read, __ATOMIC_RELAXED), *bytes = __atomic_load_n(&s_sl_bytes, __ATOMIC_RELAXED);
}

/* The bytes of an Aurora command (0x50) with subcommand `sub`: most are a u32 after it (gfx_frame.c's draw mark,
 * GX_AURORA_COVER); these are longer or shorter */
static unsigned aur_length(unsigned sub)
{
    switch (sub) {
    case 0x0042: return 4;                    /* GX_AURORA_SET_DRAWS_BLOCKING (gfx_draws_blocking): a byte */
    case 0x0061: return 11;                   /* gfx_draw_ident: the material and object words */
    case 0x0068: return 11;                   /* gfx_post_point (GX_AURORA_POST): the cut flags and the shutter */
    case 0x0030: return 37;                   /* GX_AURORA_LOAD_TEXOBJ (gfx_host_texture): map, address, five words, mips */
    case 0x0031: return 26;                   /* GX_AURORA_LOAD_TLUT (a host palette): slot, address, format, entries, id, version */
    case 0x0034: return 11;                   /* GX_AURORA_DESTROY_COPY_TEX: a u64 */
    case 0x0078: return 15;                   /* GX_AURORA_COPY_DEST_HOST: a u32 and a u64 */
    case 0x0079: return 9;                    /* GX_AURORA_FZR (gfx_fzr_put): part, op, a u32 size; its bytes follow as a draw's */
    case 0x007A: return 7;                    /* GX_AURORA_SCENE_LOAD (gfx_frame.c scene_load_put): a u32 size; its bytes follow */
    default: return 7;
    }
}

/* ---- the vertices drawn, told (gfx.h gfx_vertex_tap_begin) ----
 * While a tap is on: the XF's position matrices are kept as they are loaded (the writes in the FIFO and in lists), and
 * each called list is walked at its call, before it goes on: every draw's vertices decoded (a direct position: the
 * VAT's count, type and fraction bits) and placed by their matrix (XF memory at 4 x the index: three rows of four).
 * The list's own CP writes size the draws after them inside it; the command processor's view is put back after (the
 * list is read again for the sinks, as ever).
 * The tap is the thread's that began it (__thread): a tap is only on while that thread's own drawing is read as it is
 * written (direct), so its reading is on that thread. Every race reads its stream on its own thread (a race thread's
 * course-switch race beside the Garage's thread: app_races.c "Race threads"); with one tap for the process the coming
 * race's reading saw the Garage's grid fit's tap, walked its own lists into it (its draws in the machine's bounds and
 * `unread`) and called fn as the Garage's thread ended the tap: a call of a null pointer (the start check of c62441d2,
 * 2026-11-19: "pc 0x00000000 ... on the sim's stack", tap_draw <- gpu_read_body <- gfx_gpu_run on the race's thread;
 * ~/projects/fault-pc0/README.md). */
static __thread struct {
    void (*fn)(void *user, const float at[3]);
    void (*prim)(void *user, unsigned op, unsigned count);   /* gfx_vertex_tap_prims: each draw's kind before its vertices */
    void *user;
    gfx_vertex_tap_stats st;
    float xf[256];
    uint8_t known[256];        /* the word was loaded inside the span */
    uint32_t xf_at, xf_left;   /* an XF write's words passing in the FIFO: the next address, the words left */
    uint8_t word[4];
    unsigned have;
} s_tap;
static const uint8_t *ram_at(uint32_t addr, uint32_t size);
static void tap_xf(uint32_t at, uint32_t v)
{
    if (at < 256u) {
        memcpy(&s_tap.xf[at], &v, 4);
        s_tap.known[at] = 1;
    }
}
static void tap_draw(const uint8_t *v, unsigned count, unsigned op, unsigned size)
{
    const unsigned fmt = op & 7u;
    const uint32_t lo = s_cp.vcd_lo, a = s_cp.vat[0][fmt];
    const unsigned type = (a >> 1) & 7u, n = (a & 1u) ? 3u : 2u, bytes = comp_bytes(type);
    unsigned before = 0;                      /* the matrix index bytes before the position */
    for (unsigned i = 0; i < 9; i++)
        before += (lo >> i) & 1u;
    if (((lo >> 9) & 3u) != 1u || type > 4u || before + n * bytes > size) {
        s_tap.st.unread++;
        return;
    }
    const float scale = type == 4u ? 1.0f : 1.0f / (float)(1u << ((a >> 4) & 31u));
    if (s_tap.prim)
        s_tap.prim(s_tap.user, op & 0xF8u, count);
    for (unsigned k = 0; k < count; k++, v += size) {
        const unsigned row = 4u * ((lo & 1u) ? v[0] & 63u : s_cp.mtx_a & 63u);
        if (row + 12u > 256u || !s_tap.known[row] || !s_tap.known[row + 11u]) {
            s_tap.st.unread++;
            return;
        }
        float p[3] = {0, 0, 0};
        const uint8_t *c = v + before;
        for (unsigned i = 0; i < n; i++, c += bytes) {
            if (type == 4u) {
                const uint32_t w = be32(c);
                memcpy(&p[i], &w, 4);
            } else if (type == 0u)
                p[i] = (float)c[0] * scale;
            else if (type == 1u)
                p[i] = (float)(int8_t)c[0] * scale;
            else if (type == 2u)
                p[i] = (float)(uint16_t)(c[0] << 8 | c[1]) * scale;
            else
                p[i] = (float)(int16_t)(c[0] << 8 | c[1]) * scale;
        }
        const float *m = &s_tap.xf[row];
        const float at[3] = {m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3], m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7],
                             m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11]};
        s_tap.fn(s_tap.user, at);
    }
    s_tap.st.draws++, s_tap.st.vertices += count;
}
static void tap_list(const uint8_t *d, uint32_t size, unsigned depth)
{
    if (!d || depth >= 16)
        return;
    const uint32_t lo = s_cp.vcd_lo, hi = s_cp.vcd_hi, mtx = s_cp.mtx_a;
    uint32_t vat[3][8];
    memcpy(vat, s_cp.vat, sizeof vat);
    for (uint32_t i = 0; i < size;) {
        const uint8_t op = d[i];
        uint64_t len = command_length(op);
        if (op >= 0x80 && i + 3 <= size)
            len = 3 + (uint64_t)((unsigned)d[i + 1] << 8 | d[i + 2]) * vertex_size(op & 7u);
        else if (op == 0x10 && i + 5 <= size)
            len = 5 + 4ull * (((be32(d + i + 1) >> 16) & 0xFFFFu) + 1u);
        if (i + len > size)
            break;
        if (op >= 0x80)
            tap_draw(d + i + 3, (unsigned)d[i + 1] << 8 | d[i + 2], op, vertex_size(op & 7u));
        else if (op == 0x10) {
            const uint32_t h = be32(d + i + 1);
            for (uint32_t w = 0; w <= ((h >> 16) & 0xFFFFu); w++)
                tap_xf((h & 0xFFFFu) + w, be32(d + i + 5 + 4 * w));
        } else if (op == 0x08) {
            const uint8_t r = d[i + 1];
            const uint32_t v = be32(d + i + 2);
            if (r == 0x50)
                s_cp.vcd_lo = v;
            else if (r == 0x60)
                s_cp.vcd_hi = v;
            else if (r >= 0x70 && r < 0xA0)
                s_cp.vat[(r - 0x70) >> 4][r & 7] = v;
            else if (r == 0x30)
                s_cp.mtx_a = v;
        } else if (op == 0x40)
            tap_list(ram_at(be32(d + i + 1), be32(d + i + 5)), be32(d + i + 5), depth + 1);
        i += (uint32_t)len;
    }
    s_cp.vcd_lo = lo, s_cp.vcd_hi = hi, s_cp.mtx_a = mtx;
    memcpy(s_cp.vat, vat, sizeof vat);
}


/* the thread that writes the shown stream (its thread-local word's address: one per thread), handed over only at
 * gfx_role_take; a write from any other thread is counted and said (app_races.c "Race threads": one thread shows the
 * race at a time) */
static uintptr_t s_out_owner;
static unsigned s_out_handovers, s_out_strays;
static void out_owner_check(void)
{
    const uintptr_t me = (uintptr_t)&s_bg_unread;
    if (__builtin_expect(s_out_owner == me, 1))
        return;
    if (!s_out_owner) {
        s_out_owner = me;
        return;
    }
    if (!s_out_strays++)
        fprintf(stderr, "gfx: the shown stream was written by a thread that does not hold it (no hand-over): a bug\n");
}
/* ---- (nogxW, P5, 2026-11-23) THE TYPED FRAME LIST (Aurora lib/fzr/tlist.hpp; the only way since nogxC2 B2p) ----
 * With the library's AURORA_FEATURE_TYPED_LIST and no stream file,
 * the shown stream is written as ENTRIES into the library's own buffers and each buffer is handed over whole at the flush
 * (aurora_present_list_put): no copy into Aurora's frame vector, no feed into its pipe buffer, no framing by length there and no
 * copy of a packet's payload. ONE place types: out_put. A piece's FIRST command is an entry of its own when it is a whole host
 * command (its length by the library's own table, its follow by the reader's) or a BP copy; the bytes that follow a host command
 * go into its entry; everything else is a run of stream bytes. Every entry keeps the command's ORIGINAL bytes, and the library
 * reads an entry in place only when its framing is idle and the entry is whole by ITS tables, else as stream bytes: the same
 * dispatch as the stream's, whatever this writer types (a wrong guess here costs speed, never a picture). */
#ifndef AURORA_FEATURE_TYPED_LIST
#define AURORA_FEATURE_TYPED_LIST 256u
#endif
struct tl_w {
    uint8_t *b;                  /* the library's buffer (aurora_present_list_alloc) */
    size_t n, cap, at;           /* used, room, the open entry's head */
    unsigned char kind;          /* the open entry's kind: 1 host, 2 copy, 3 bytes; 0 none open */
    uint32_t follow;             /* the open host entry's bytes still to come */
    uint32_t flags;              /* AURORA_LIST_COVER: a cover command among its entries */
    uint32_t last;               /* (a new buffer's room: this writer's last piece and a quarter; 0: 256 KB) */
};
static int s_tl = -1;
static void *(SIM_HOSTCALL *s_tl_alloc)(uint32_t, uint32_t *);   /* (the library's calls: its ABI, SIM_HOSTCALL, as the stage calls') */
static void (SIM_HOSTCALL *s_tl_free)(void *);
static void (SIM_HOSTCALL *s_tl_put)(void *, uint32_t, uint32_t);
static uint32_t (SIM_HOSTCALL *s_tl_hlen)(uint32_t);
static struct tl_w s_tlm, s_tlf;           /* the frame's (held to the copy as s_out is) and the front's (tw_front) */
static uint64_t s_tl_entries[4], s_tl_puts;
static uint8_t s_tl_len[256];   /* (the library's own host command lengths, subs 0x00-0xFF, read once: no call a command) */
/* (nogxC2 B2p, R1 part B) THE ONLY WAY: the stream's bytes (aurora_present_write) are gone, and so is the transport's in-run A/B; a
 * stream file (tests) takes the same bytes from the entries at each put (tl_put); an Aurora without the list's exports is refused */
static int tl_on(void)
{
    if (__builtin_expect(s_tl >= 0, 1))
        return s_tl;
    s_tl = 0;
    if (gfx_aurora_features() & AURORA_FEATURE_TYPED_LIST) {
        *(void **)&s_tl_alloc = gfx_aurora_rec_sym("aurora_present_list_alloc");
        *(void **)&s_tl_free = gfx_aurora_rec_sym("aurora_present_list_free");
        *(void **)&s_tl_put = gfx_aurora_rec_sym("aurora_present_list_put");
        *(void **)&s_tl_hlen = gfx_aurora_rec_sym("aurora_present_rec_host_length");
        s_tl = s_tl_alloc && s_tl_free && s_tl_put && s_tl_hlen;
        for (unsigned k = 0; s_tl && k < 256; k++) {
            const uint32_t z = s_tl_hlen(k);
            s_tl_len[k] = z <= 96 ? (uint8_t)z : 0;
        }
    }
    if (!s_tl && gfx_aurora_on())
        sim_missing("gfx_dev: the Aurora library has no typed frame list (aurora_present_list_*): the only way the stream is handed over");
    if (s_tl)
        fprintf(stderr, "gfx: the typed frame list: on: the shown stream goes as entries in the library's buffers (the only way)\n");
    return s_tl;   /* (0: no Aurora, a headless run: the bytes go to a test's stream file only, or nowhere) */
}
static void tl_room(struct tl_w *w, size_t k)
{
    if (w->n + k <= w->cap)
        return;
    size_t want = w->cap ? w->cap * 2 : w->last ? w->last : 256u * 1024u;
    while (want < w->n + k)
        want *= 2;
    uint32_t got = 0;
    uint8_t *q = (uint8_t *)s_tl_alloc((uint32_t)want, &got);
    if (!q || got < w->n + k) {
        fprintf(stderr, "gfx: the typed frame list: the library gave %p with room %u for %zu bytes (asked %zu)\n", (void *)q, got,
                w->n + k, want);
        sim_missing("gfx_dev: no memory for the typed frame list");
    }
    if (w->n)
        memcpy(q, w->b, w->n);
    if (w->b)
        s_tl_free(w->b);
    w->b = q, w->cap = got;
}
static inline uint8_t *tl_reserve(struct tl_w *w, size_t k)   /* k more bytes at the end (the buffer grown when it must) */
{
    if (__builtin_expect(w->n + k > w->cap, 0))
        tl_room(w, k);
    uint8_t *q = w->b + w->n;
    w->n += k;
    return q;
}
/* (render1-s10j, step 10 (a)(ii)) THE PACKET QUEUE's BUFFERS (gfx_fzr.c "THE QUEUE's FRAME BUFFERS") come from the library's pool, so
 * the drain can give one back after it has read the packets the typed list references in it */
uint8_t *gfx_tl_buffer(uint32_t want, uint32_t *got)
{
    if (tl_on())
        return (uint8_t *)s_tl_alloc(want, got);
    uint8_t *b = (uint8_t *)malloc(want);
    *got = b ? want : 0;
    return b;
}
void gfx_tl_buffer_free(uint8_t *b)
{
    if (!b)
        return;
    if (tl_on())
        s_tl_free(b);
    else
        free(b);
}
/* a buffer the drain gives back: a kPacketGive entry at the end of the shown stream's next piece (tl_put), after every reference
 * into it (the references are written at the marks, in order, before the buffer is read to its end) */
static uint8_t **s_tl_gives;
static uint32_t s_tl_ngives, s_tl_capgives;
static uint64_t s_tl_refs, s_tl_given;
void gfx_tl_give_later(uint8_t *b)
{
    if (s_tl_ngives == s_tl_capgives) {
        const uint32_t cap = s_tl_capgives ? s_tl_capgives * 2u : 16u;
        uint8_t **q = (uint8_t **)realloc(s_tl_gives, cap * sizeof *q);
        if (!q)
            sim_missing("gfx_dev: no memory for the packet buffers' list");
        s_tl_gives = q, s_tl_capgives = cap;
    }
    s_tl_gives[s_tl_ngives++] = b;
}
static inline void tl_head_at(uint8_t *h, unsigned char kind, unsigned char complete, uint16_t len, uint32_t size)
{
    h[0] = kind, h[1] = complete;
    memcpy(h + 2, &len, 2);
    memcpy(h + 4, &size, 4);
}
/* AURORA_LIST_COVER (1) / AURORA_LIST_KEEP (4) of a host COVER / KEEP (gfx_frame.c gfx_cover, gfx_keep_frame) at p: the
 * command itself, or a host packet's (its wire bytes: gfx_fzr.c "THE PACKETS' TRANSPORT") */
static uint32_t cover_flags(const uint8_t *p, size_t n)
{
    if (n >= 7u + 4u + 7u && p[0] == 0x50 && p[1] == 0x00 && p[2] == 0x7C && p[7] == GFX_FZR_PK_HOST)
        p += 11, n -= 11;
    if (n < 7 || p[0] != 0x50 || p[1] != 0x00)
        return 0;
    if (p[2] == 0x62 && be32(p + 3) == 0x434F5652u)
        return 1u;
    if (p[2] == 0x64 && be32(p + 3) == 0x4B454550u)
        return 4u;
    return 0;
}
static uint32_t tl_follow(const uint8_t *c, unsigned sub)   /* (stream.cpp follow_of's table: a guess here costs speed only) */
{
    switch (sub) {
    case 0x0079: return be32(c + 5);   /* GX_AURORA_FZR: a packet's bytes */
    case 0x007A: return be32(c + 3);   /* GX_AURORA_SCENE_LOAD */
    case 0x0090: return be32(c + 19);  /* GX_AURORA_PREPARE_TEXTURE */
    default: return 0;
    }
}
/* A host command's entry is written with its whole size (the command and all it is followed by) and marked whole at once; its
 * following bytes are copied in as they come (nothing else is written between: the reader's own order). A piece handed over
 * before they are all in has its head made true (the bytes in it, not whole): tl_put */
static void tl_out(struct tl_w *w, const uint8_t *p, size_t n)
{
    if (w->kind == 1) {   /* the open host command's following bytes */
        const size_t k = n < w->follow ? n : w->follow;
        memcpy(tl_reserve(w, k), p, k);
        w->follow -= (uint32_t)k, p += k, n -= k;
        if (!w->follow)
            w->kind = 0;
        if (!n)
            return;
    } else if (n >= 3 && p[0] == 0x50) {   /* a piece's first command: a host command whole */
        const unsigned sub = (unsigned)p[1] << 8 | p[2];
        const uint32_t len = sub < 256 ? s_tl_len[sub] : s_tl_hlen(sub);
        if (len >= 3 && len <= n) {
            const uint32_t fol = tl_follow(p, sub);
            const size_t take = n - len < fol ? n - len : fol;
            w->at = w->n;
            uint8_t *h = tl_reserve(w, 8 + len + take);
            tl_head_at(h, 1, 1, (uint16_t)len, len + fol);
            memcpy(h + 8, p, len + take);
            s_tl_entries[1]++;
            w->flags |= cover_flags(p, len);
            w->follow = fol - (uint32_t)take, w->kind = w->follow ? 1 : 0;
            p += len + take, n -= len + take;
            if (!n)
                return;
        }
    }
    /* the rest: a run of stream bytes (one entry while nothing else comes between) */
    if (w->kind != 3) {
        w->at = w->n;
        tl_head_at(tl_reserve(w, 8), 3, 1, 0, 0);
        w->kind = 3;
        s_tl_entries[3]++;
    }
    memcpy(tl_reserve(w, n), p, n);
    uint32_t z;
    memcpy(&z, w->b + w->at + 4, 4);
    z += (uint32_t)n;
    memcpy(w->b + w->at + 4, &z, 4);
}
static void tl_put(struct tl_w *w)
{
    if (!w->n)
        return;
    if (w->kind == 1 && w->follow) {   /* (a host command not whole in this piece: its head made true) */
        const uint32_t z = (uint32_t)(w->n - w->at - 8);
        w->b[w->at + 1] = 0;
        memcpy(w->b + w->at + 4, &z, 4);
    }
    if (w == &s_tlm && s_tl_ngives) {   /* (render1-s10j (a)(ii): the packet buffers read to their end, after every reference) */
        for (uint32_t k = 0; k < s_tl_ngives; k++) {
            uint8_t *h = tl_reserve(w, 8 + 8);
            const uint64_t a = (uint64_t)(uintptr_t)s_tl_gives[k];
            tl_head_at(h, 6, 1, 0, 8);
            memcpy(h + 8, &a, 8);
        }
        s_tl_given += s_tl_ngives, s_tl_ngives = 0;
    }
    const uint32_t used = (uint32_t)w->n;
    w->last = used + used / 4 > 64u * 1024u ? used + used / 4 : 64u * 1024u;
    if (__builtin_expect(gfx_stream_has_file(), 0))   /* (a test's stream file: each entry's ORIGINAL bytes, in order; a packet's
                                                       * reference its packet's bytes, a buffer's give none: s10j) */
        for (uint32_t at = 0; at + 8 <= used;) {
            uint32_t z;
            memcpy(&z, w->b + at + 4, 4);
            const uint8_t kind = w->b[at];
            at += 8;
            if (z > used - at)
                z = used - at;
            if (kind == 5 && z == 16) {
                uint64_t a;
                uint32_t pz;
                memcpy(&a, w->b + at, 8), memcpy(&pz, w->b + at + 8, 4);
                gfx_stream_file_bytes((const uint8_t *)(uintptr_t)a, pz);
            } else if (kind != 6)
                gfx_stream_file_bytes(w->b + at, z);
            at += z;
        }
    s_tl_put(w->b, used, w->flags);
    gfx_stream_count(used);
    s_tl_puts++;
    /* (a host command whose following bytes are not all in yet: they come as stream bytes in the next piece, read on by the
     * library's framing, which holds the command half read) */
    w->b = NULL, w->n = w->cap = w->at = 0, w->kind = 0, w->follow = 0, w->flags = 0;   /* (w->last kept) */
}
static void out_put(const uint8_t *p, size_t n)
{
    if (gfx_background) {
        if (gfx_layer)
            lay_put(p, n);
        return;
    }
    out_owner_check();
    if (tl_on())
        tl_out(&s_tlm, p, n);   /* (nogxW, P5: THE TYPED FRAME LIST; nogxC2 B2p: the only way) */
    else
        gfx_stream_file_bytes(p, (unsigned)n), gfx_stream_count((unsigned)n);   /* (no Aurora: a test's stream file only) */
}
/* (render1 step 2) A PACKET at its mark (gfx_fzr.c "THE PACKETS' TRANSPORT"): the shown race's as an entry of its own kind
 * (tlist kPacketAt = 5: its reference), a layer race's into its layer's bytes (the
 * same wire bytes: Aurora's stream reads them as the host command 0x007C), a background race's nowhere */
static void tl_packet(struct tl_w *w, const uint8_t *p, size_t n)
{
    if (w->kind == 1 && w->follow) {   /* (never: a host command's bytes still to come; then as stream bytes, in order) */
        tl_out(w, p, n);
        return;
    }
    /* (render1-s10j, step 10 (a)(ii)) THE SPLICE OFF: the packet stays in the queue's buffer, where the game thread put it; the
     * entry is its reference (tlist kPacketAt: u64 the wire bytes' address, u32 their size, u32 0), read there by the drain */
    uint8_t *h = tl_reserve(w, 8 + 16);
    tl_head_at(h, 5, 1, 7, 16);
    const uint64_t a = (uint64_t)(uintptr_t)p;
    const uint32_t z = (uint32_t)n, zero = 0;
    memcpy(h + 8, &a, 8), memcpy(h + 16, &z, 4), memcpy(h + 20, &zero, 4);
    gfx_fzr_packet_ref();
    s_tl_refs++;
    w->kind = 0;
    s_tl_entries[0]++;
    w->flags |= cover_flags(p, n);   /* (render1-s10e (a)(i): a host packet's COVER / KEEP, flagged as tl_out flags the FIFO's) */
}
static void scene_load_read(uint32_t size);
static void pk_splice_body(uint32_t seq)
{
    uint32_t z = 0;
    const uint8_t *w = gfx_fzr_packet_take(seq, &z);
    if (!w)
        return;
    if (z >= 7u + 4u + 2u && w[7] == 34u && !(w[8] & 1u) && !gfx_background)
        gfx_copy_pk_shown++;   /* (render1-vk30) a COPY packet (core kind 34, not the START) spliced into the shown stream: the
                                * copy line's count, taken where the packet lands (a race's packets sent while it was a background
                                * race and read after its cut are the shown stream's) */
    if (z >= 7u + 4u + 9u && w[7] == GFX_FZR_PK_HOST && w[11] == 0x50 && w[12] == 0x00 && w[13] == 0x79 && w[14] == 10u && w[15] == 1u) {
        /* (render1-vk102, stage 2) a RUN (GX_AURORA_FZR, part Meshes 10, op 1: the rows of the models' and the immediate draws, gfx_fzr_geom.c):
         * the frame's draws counted (a run holds one or more; before the cut each IMM packet of a draw was counted) */
        gfx_dev_counts.draws++;
        if (gfx_background && gfx_layer)
            s_lay[gfx_layer].draws++;   /* (a kept layer's frame is laid only once one with draws is whole) */
    }
    if (z >= 7u + 4u + 3u + 4u && w[7] == GFX_FZR_PK_HOST && w[11] == 0x50 && w[12] == 0x00 && w[13] == 0x7A)
        scene_load_read(be32(w + 14));   /* (GX_AURORA_SCENE_LOAD's bytes: the stream check's count, at its packet now) */
    if (gfx_background && z >= 7u + 4u && w[7] == 34u && (w[8] & 2u)) {
        extern unsigned long long gfx_copy_pk[5];
        gfx_copy_pk[2]++;   /* (a background race's copy to the display is no picture's: its layer leaves it out) */
        return;
    }
    if (gfx_background) {
        if (gfx_layer) {
            if (gfx_given_landed(w, z, gfx_layer, s_lay[gfx_layer].frames + 1u))   /* (render1-vk158: the frame it is in) */
                lay_gv_put(gfx_layer, w, z);   /* (render1-vk163: kept for a cut from this frame: gfx_layer_hand_over) */
            lay_put(w, z);
        }
        return;
    }
    out_owner_check();
    if (tl_on())
        tl_packet(&s_tlm, w, z);
    else
        gfx_stream_file_bytes(w, (unsigned)z), gfx_stream_count((unsigned)z);
}
static void pk_splice(uint32_t seq)
{
    const unsigned long long t = gfx_pk_t0();   /* (render1-vk63: a measure, GFX_ROW_TSC=1 only) */
    pk_splice_body(seq);
    GFX_PK_ADD(gfx_pk_cyc[1], t);
}
static void out_flush(void)
{
    if (gfx_background)
        return;   /* (a background race's bytes go to its layer, never here: a view's runner zeroing the count lost the shown
                   * race's bytes not yet flushed) */
    if (tl_on()) {   /* (nogxW, P5) the frame's entries handed over whole */
        const uint64_t ts = stg_on() ? rt_now() : 0;
        const size_t z = s_tlm.n;
        tl_put(&s_tlm);
        if (ts)
            s_stg_c[STG_SINK] += rt_now() - ts, s_stg_n[STG_SINK]++, s_stg_b[STG_SINK] += z;
    }
}
/* GFX_TEX_WRITES holds a frame's bytes until its copy to the display (gpu_read): the ranges written meanwhile go first.
 * (render1-a3s17, THE PIPELINED DECODE) held, the frame's entries are still handed over in pieces of about TL_CUT bytes, each
 * after the ranges written before it (tw_front: told in stream order before what may read them, texture.cpp's rule), so the
 * library walks a frame's pieces while the game makes the rest of it; the copy hands over the tail. Nothing the race reads. */
#define TL_CUT (64u * 1024u)
static int s_out_hold;
static void tw_front(void);
/* (render1-vk46) every place the typed list is cut is a whole-command boundary of the entries now: the reader puts only our own
 * whole commands (no stream byte of the game's reaches the list), so the cut waits only for an open host command's following
 * bytes */
static void out_flush_soft(void)
{
    if (!s_out_hold)
        out_flush();
    else if (s_tlm.n >= TL_CUT && !gfx_background && tl_on() && !(s_tlm.kind == 1 && s_tlm.follow))
        tw_front(), out_flush();
}

/* main memory, or the arena's presentation part (sim_arena.h SIM_ARENA_PRES: the menu's and the Garage's display
 * lists and textures, physical 0x02000000..) */
#define PRES_PHYS (SIM_ARENA_PRES - SIM_ARENA_RAM)
static const uint8_t *ram_at(uint32_t addr, uint32_t size)
{
    const uint32_t phys = addr & 0x3FFFFFFFu;
    if (phys >= PRES_PHYS && phys - PRES_PHYS < SIM_ARENA_PRES_SIZE && size <= SIM_ARENA_PRES_SIZE - (phys - PRES_PHYS))
        return ppc_mem_bias + 0x80000000u + phys;
    if (phys >= RAM_SIZE || size > RAM_SIZE - phys)
        return 0;
    return ppc_mem_bias + 0x80000000u + phys;
}


enum { AUR_OP = 0x50 };   /* (a host command's first byte: GXAurora.h) */
#define HOST_LIST (1ull << 63)   /* (a host list's event key: its pointer | HOST_LIST, gfx_host_list) */
static void put_be16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v; }
static void put_be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }

/* ---- GFX_TEX_WRITES: Aurora is told where main memory was written (README.md, "Texture writes told") ----
 *
 * Aurora hashes a texture's bytes in main memory at every use (the stream's textures have no object of their own). On
 * the console the GPU reads main memory, not the processor's cache: before the GPU may read what the processor wrote,
 * the game stores the range from the cache (DCFlushRange, DCFlushRangeNoSync, DCStoreRange: the SDK's, at the app's
 * OS layer) or the bytes came by DMA (the disc, ARAM, the locked cache: the app's devices, which copy at once). Each of
 * those calls gfx_mem_written. Aurora decodes a frame after its copy to the display, from main memory as the game has
 * left it by then: so the ranges written during a frame are told at the frame's front (GX_AURORA_MEM_WRITTEN, the
 * frame's bytes held here until its copy), and every texture under one is hashed again at its first use in the frame,
 * as without the word. A texture under none keeps its hash. (Told where the write falls in the stream instead, a draw
 * before a write in its own frame would show the bytes before it, where Aurora showed those after: the game fills a
 * texture slot by ARAM DMA, fn_1_45890, in a frame that drew from the slot before.) The mode goes first (GX_AURORA_TEX_WRITES): 1 on, 2
 * the check (Aurora hashes every time and counts the reuses that would have been wrong). On only with an Aurora that has
 * the commands (aurora_present_features) and no stream file; GFX_TEX_WRITES=0 off, =2 the check. Writes before the
 * stream's first byte need no word: Aurora has hashed nothing yet. */
enum { AUR_TEX_WRITES = 0x0074, AUR_MEM_WRITTEN = 0x0075 };
#define TW_PEND 256u
static int s_tw = -1;                         /* -1 not decided yet (gpu_read's first call), 0 off, 1 on, 2 check */
static int s_tw_mode_due;
static uint32_t s_tw_lo[TW_PEND], s_tw_hi[TW_PEND];
static unsigned s_tw_n;
gfx_tex_write_stats gfx_tex_write_counts;
#if defined(__linux__)
static uint32_t s_tw_watch;                   /* GFX_TEX_WATCH: the watched page's physical address + 1 (0: none) */
static uint32_t s_tw_watch_lo, s_tw_watch_hi;  /* the watched range */
#endif

static void wt_written(uint32_t lo, uint32_t hi);
static void tw_add(uint32_t lo, uint32_t hi);
/* (render1-vk96) A RACE's WRITES WHILE IT RUNS BEHIND (a course switch's coming race, a view, the Garage's instance), told in its
 * own memory (GX_AURORA_MEM_WRITTEN_IN): Aurora binds a race's model textures in that race's memory at their file's tell (fzr
 * kit.cpp), so their tickets die by that memory's writes alone, and the cut has nothing left to hash. Each race's ranges are kept
 * here by its bias (the writing thread's, under one lock) and told at the shown race's next frame front (tw_front) or at the cut
 * (gfx_move_ram); a full race's table widens into its nearest range, as tw_add's */
#define TWB_RACES 8u
#define TWB_PEND 64u
static struct twb_race { uintptr_t ram; unsigned n; uint32_t lo[TWB_PEND], hi[TWB_PEND]; } s_twb[TWB_RACES];
static int s_twb_lock;
static void twb_lock(void) { while (__atomic_exchange_n(&s_twb_lock, 1, __ATOMIC_ACQUIRE)) {} }
static void twb_unlock(void) { __atomic_store_n(&s_twb_lock, 0, __ATOMIC_RELEASE); }
static void twb_add(uintptr_t ram, uint32_t lo, uint32_t hi)
{
    twb_lock();
    struct twb_race *r = NULL;
    for (unsigned i = 0; i < TWB_RACES && !r; i++)
        if (s_twb[i].ram == ram)
            r = &s_twb[i];
    for (unsigned i = 0; i < TWB_RACES && !r; i++)
        if (s_twb[i].ram == 0)
            r = &s_twb[i], r->ram = ram, r->n = 0;
    if (!r) {                                 /* (more races behind than slots: the first one's table takes it, widened) */
        r = &s_twb[0];
        gfx_tex_write_counts.widened++;
    }
    unsigned best = 0;
    uint32_t gap = UINT32_MAX;
    for (unsigned i = 0; i < r->n; i++) {
        if (lo <= r->hi[i] && hi >= r->lo[i]) {
            gap = 0, best = i;
            break;
        }
        const uint32_t g = hi < r->lo[i] ? r->lo[i] - hi : lo - r->hi[i];
        if (g < gap)
            gap = g, best = i;
    }
    if (gap != 0 && r->n < TWB_PEND)
        r->lo[r->n] = lo, r->hi[r->n] = hi, r->n++;
    else {
        r->lo[best] = lo < r->lo[best] ? lo : r->lo[best];
        r->hi[best] = hi > r->hi[best] ? hi : r->hi[best];
    }
    twb_unlock();
}
/* the races' ranges as GX_AURORA_MEM_WRITTEN_IN commands into `buf` (room for TWB_RACES * TWB_PEND of 19 bytes); `only`: that race's
 * alone (0: every race's). Returns the bytes */
enum { AUR_MEM_WRITTEN_IN = 0x007D };
static unsigned twb_take(uint8_t *buf, uintptr_t only)
{
    unsigned n = 0;
    twb_lock();
    for (unsigned k = 0; k < TWB_RACES; k++) {
        struct twb_race *r = &s_twb[k];
        if (r->ram == 0 || (only && r->ram != only))
            continue;
        for (unsigned i = 0; i < r->n; i++, n += 19) {
            const uint64_t a = (uint64_t)r->ram;
            buf[n] = AUR_OP, put_be16(buf + n + 1, AUR_MEM_WRITTEN_IN);
            put_be32(buf + n + 3, (uint32_t)(a >> 32)), put_be32(buf + n + 7, (uint32_t)a);
            put_be32(buf + n + 11, r->lo[i]), put_be32(buf + n + 15, r->hi[i] - r->lo[i]);
        }
        gfx_tex_write_counts.told += r->n;
        r->ram = 0, r->n = 0;
    }
    twb_unlock();
    return n;
}
/* gfx.h gfx_race_memory_gone: a race let go (its thread ended, its arena retired): its writes behind not told yet are dropped, so
 * no word on its memory reaches the stream past the point its arena is closed after */
void gfx_race_memory_gone(uint8_t *ram)
{
    twb_lock();
    for (unsigned k = 0; k < TWB_RACES; k++)
        if (s_twb[k].ram == (uintptr_t)ram)
            s_twb[k].ram = 0, s_twb[k].n = 0;
    twb_unlock();
}
void gfx_mem_written(uint32_t addr, uint32_t size)
{
    /* (a background race's writes: told in its own memory, twb_add (render1-vk96); the rollback worker's are its own memory's,
     * which no GPU reads: app_worker.cpp) */
    if (size == 0 || sim_on_worker)
        return;
    const uint32_t lo = addr & 0x3FFFFFFFu;   /* cached and uncached views alike: the physical address */
    gfx_given_written(lo, size > 0xFFFFFFFFu - lo ? 0xFFFFFFFFu : lo + size);   /* (render1-vk133: what was given over it, given again) */
    /* main memory, or the presentation part (ram_at: the GPU reads textures there as well). Since 8ae0ff02 (2026-11-15)
     * the part starts at physical 0x01A00000, inside the span whose texture hashes Aurora reuses until a write is told
     * (its texture.cpp texwrite SpanBytes, 32 MiB), but its writes were still dropped here: the title logo's fire
     * (menu_titleart.c, a 16 x 16 texture in the menu zone, stepped and flushed each frame) stood on its first hash
     * until Aurora's audit found it changed (frame 140) and turned hash reuse off for the rest of the run, and which
     * bytes that first hash read hung on how far Aurora was behind: two runs of one build drew different pictures. The
     * part is one block for every arena, so a background race's (or the Garage instance's) writes there are told too:
     * the cut's "all of main memory" covers main memory only. */
    uint32_t end;
    if (lo < RAM_SIZE) {
        if (gfx_background) {   /* (render1-vk96: told in its own memory, twb_add) */
            if (s_tw > 0)
                twb_add((uintptr_t)(ppc_mem_bias + SIM_ARENA_RAM), lo, size > RAM_SIZE - lo ? RAM_SIZE : lo + size);
            return;
        }
        end = RAM_SIZE;
    } else if (lo >= PRES_PHYS && lo - PRES_PHYS < SIM_ARENA_PRES_SIZE)
        end = PRES_PHYS + SIM_ARENA_PRES_SIZE;
    else
        return;                               /* neither (the locked cache, a mapped table): no texture */
    const uint32_t hi = size > end - lo ? end : lo + size;
    wt_written(lo, hi);
    if (s_tw <= 0)
        return;
    gfx_tex_write_counts.calls++;
    tw_add(lo, hi);
}
/* a physical range into the table told at the frame's front */
static void tw_add(uint32_t lo, uint32_t hi)
{
    for (unsigned i = 0; i < s_tw_n; i++)
        if (lo <= s_tw_hi[i] && hi >= s_tw_lo[i]) {   /* touching or overlapping: one range */
            s_tw_lo[i] = lo < s_tw_lo[i] ? lo : s_tw_lo[i];
            s_tw_hi[i] = hi > s_tw_hi[i] ? hi : s_tw_hi[i];
            return;
        }
    if (s_tw_n == TW_PEND) {                  /* full: into the nearest (a wider range: more hashed again, never less) */
        unsigned best = 0;
        uint32_t gap = UINT32_MAX;
        for (unsigned i = 0; i < s_tw_n; i++) {
            const uint32_t g = hi < s_tw_lo[i] ? s_tw_lo[i] - hi : lo - s_tw_hi[i];
            if (g < gap)
                gap = g, best = i;
        }
        s_tw_lo[best] = lo < s_tw_lo[best] ? lo : s_tw_lo[best];
        s_tw_hi[best] = hi > s_tw_hi[best] ? hi : s_tw_hi[best];
        gfx_tex_write_counts.widened++;
        return;
    }
    s_tw_lo[s_tw_n] = lo, s_tw_hi[s_tw_n] = hi, s_tw_n++;
#if defined(__linux__)
    if (__builtin_expect(s_tw_watch != 0, 0) && lo < s_tw_watch_hi && hi > s_tw_watch_lo)
        fprintf(stderr, "gfx_dev: watch: told %08x..%08x in copy %llu (from %p)\n", lo, hi,
                (unsigned long long)gfx_dev_counts.xfb_copies, __builtin_return_address(0));
#endif
}

/* GFX_TEX_WATCH=ADDR[:SIZE] (Linux x86-64, a debugging aid): who writes main memory [ADDR, ADDR + SIZE) (SIZE 1 by
 * default, inside one page). The page is read only from the first copy to the display; each store to it faults, is let
 * through one instruction (the trap flag, then the page read only again), and a store inside the range is said: the
 * copy, the host pc and the return addresses on the stack (llvm-symbolizer --obj=piconet-native), once a copy for each
 * pc. Each range told that touches it is said too: a store with no range told after it before the GPU reads it is a
 * write the hashes would miss. */
/* (x86-64 only: the step after the store is the trap flag's, which AArch64's user code does not have; L-ARM.5) */
#if defined(__linux__) && defined(__x86_64__)
static struct sigaction s_tw_watch_prev;
static void tw_watch_step(int sig, siginfo_t *si, void *ctx)
{
    (void)sig, (void)si;
    mprotect(ppc_mem_bias + 0x80000000u + (s_tw_watch - 1), 4096, PROT_READ);
    ((ucontext_t *)ctx)->uc_mcontext.gregs[17] &= ~0x100ll;   /* REG_EFL: the trap flag off */
}
static void tw_watch_fault(int sig, siginfo_t *si, void *ctx)
{
    uint8_t *page = ppc_mem_bias + 0x80000000u + (s_tw_watch - 1);
    if (s_tw_watch && (uint8_t *)si->si_addr >= page && (uint8_t *)si->si_addr < page + 4096) {
        const uint32_t at = (uint32_t)((uint8_t *)si->si_addr - (ppc_mem_bias + 0x80000000u));
        static uint64_t said_pc[16], said_copy;
        const uint64_t pc = (uint64_t)((ucontext_t *)ctx)->uc_mcontext.gregs[16];
        int say = at >= s_tw_watch_lo && at < s_tw_watch_hi;
        if (say) {
            if (said_copy != gfx_dev_counts.xfb_copies)
                said_copy = gfx_dev_counts.xfb_copies, memset(said_pc, 0, sizeof said_pc);
            for (int i = 0; i < 16 && say; i++)
                if (said_pc[i] == pc)
                    say = 0;
                else if (!said_pc[i]) {
                    said_pc[i] = pc;
                    break;
                }
        }
        mprotect(page, 4096, PROT_READ | PROT_WRITE);
        ((ucontext_t *)ctx)->uc_mcontext.gregs[17] |= 0x100ll;    /* one instruction, then tw_watch_step */
        if (!say)
            return;
        char line[512];
        int n = snprintf(line, sizeof line, "gfx_dev: watch: store to %08x in copy %llu",
                         (unsigned)((uint8_t *)si->si_addr - (ppc_mem_bias + 0x80000000u)),
                         (unsigned long long)gfx_dev_counts.xfb_copies);
#if defined(__x86_64__)
        const ucontext_t *uc = (const ucontext_t *)ctx;
        const uint64_t *sp = (const uint64_t *)uc->uc_mcontext.gregs[15];
        n += snprintf(line + n, sizeof line - (size_t)n, "; pc %llx; stack", (unsigned long long)uc->uc_mcontext.gregs[16]);
        /* (the game runs on the sim's stack in the arena: its words end at the stack's top) */
        const uint64_t *top = (const uint8_t *)sp >= ppc_mem_bias + SIM_ARENA_STACK &&
                                      (const uint8_t *)sp < ppc_mem_bias + SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE
                                  ? (const uint64_t *)(ppc_mem_bias + SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE)
                                  : sp + 256;
        for (int i = 0, k = 0; sp + i < top && k < 12 && n < (int)sizeof line - 24; i++)
            if (sp[i] >= 0x200000u && sp[i] < 0x10000000u)
                n += snprintf(line + n, sizeof line - (size_t)n, " %llx", (unsigned long long)sp[i]), k++;
#endif
        line[n++] = '\n';
        if (write(2, line, (size_t)n) < 0) {
        }
        return;
    }
    if (s_tw_watch_prev.sa_flags & SA_SIGINFO)
        s_tw_watch_prev.sa_sigaction(sig, si, ctx);
    else
        _exit(70);
}
static void tw_watch_arm(void)
{
    static int set;
    if (!set) {
        set = 1;
        const char *w = getenv("GFX_TEX_WATCH");
        if (!w)
            return;
        char *end;
        s_tw_watch_lo = (uint32_t)strtoul(w, &end, 16) & 0x01FFFFFFu;
        const uint32_t size = *end == ':' ? (uint32_t)strtoul(end + 1, 0, 0) : 1u;
        s_tw_watch_hi = s_tw_watch_lo + (size ? size : 1u);
        s_tw_watch = (s_tw_watch_lo & ~0xFFFu) + 1;
        if (s_tw_watch_hi > s_tw_watch - 1 + 4096)
            s_tw_watch_hi = s_tw_watch - 1 + 4096;
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = tw_watch_fault;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, &s_tw_watch_prev);
        sa.sa_sigaction = tw_watch_step;
        sigaction(SIGTRAP, &sa, 0);
        fprintf(stderr, "gfx_dev: watch: %08x..%08x\n", s_tw_watch_lo, s_tw_watch_hi);
        mprotect(ppc_mem_bias + 0x80000000u + (s_tw_watch - 1), 4096, PROT_READ);
    }
}
#endif

/* ---- Worker textures held at their frame (README.md, "Worker textures held at their frame") ----
 *
 * Aurora decodes a frame after its copy to the display and reads its textures from main memory then. The game's
 * worker threads (app_os.c: the start countdown's monitors, a JPEG frame decoded into one of two buffers each time)
 * run at the field wait, after that copy, so a frame Aurora had not decoded yet showed the next picture: which one
 * depended on the threads' timing (wincheck --exact: ~90 of 1701 frames differed run to run). On the console the GPU
 * has read the frame's textures before the field wait. So, as the display lists are read at their call (dl_expand),
 * the ranges a worker stores for the GPU (its DCFlushRange: gfx_mem_written while gfx_worker_writes is on) are read as
 * the frame is drawn: a frame's first texture address inside one copies the range into the next of WT_SLOTS places in
 * the GPU side's own block (sim_arena.h SIM_ARENA_PRES_GPU, which nothing else writes), told written, and every
 * texture address inside the range is pointed at that copy for the frame (BP 0x94..0x97 and 0xB4..0xB7, the
 * texture's image base). A frame with no write to the range since keeps the copy before. A copy is overwritten
 * WT_SLOTS frames later; one made while Aurora is that far behind is counted (over_undrawn). Nothing waits.
 * TWO CLOCKS (render1-vk42). The stream's reader (wt_bp) reads a BP command when it reads the bytes, long after the game
 * wrote them, so its frame is the copies to the display it has read (gfx_dev_counts.xfb_copies), as above. The packets'
 * rows (gfx_tex_held: VALUES' and the immediate draws' map words) look up AT THE DRAW, in the game's own time, where the
 * reader's count is no frame: with the draws in packets few bytes reach the FIFO, and the reader read the copy that ends a
 * frame only near the end of the NEXT frame (17 of 327 VALUES before the field wait, Twist Road's start). So the copy was
 * made before the worker's write at the field and kept for the whole next frame: the monitors showed each movie picture a
 * frame late (render1-vk42: single-frame shots against the baseline with GFX_AURORA_WAIT_DRAWN=1, which reads the buffer
 * after the worker, a frame early, as the waiting build did). In the game's time a lookup needs no frame: it is AT its draw,
 * so the rows' clock makes a new copy at its first lookup after a write (the range as the draw finds it, as the console's GPU
 * reads it in FIFO order), and keeps it while nothing writes. Each clock keeps its own copy in use and its own "written
 * since"; gfx_tex_held_writes counts the writes, so VALUES looks its maps up again after one. */
#define WT_MOST 8u                            /* ranges (the two JPEG buffers, the textures held at a module's link) */
#define WT_SLOTS 16u                          /* copies of each, in turn */
gfx_worker_tex_stats gfx_worker_tex_counts;
static __thread int s_wt_on;   /* (this thread runs a game worker: a view's runner has its own, DESIGN.md B) */
enum { WT_STREAM, WT_GAME };   /* the two clocks (above) */
static uint64_t s_wt_writes;   /* writes told over a held range (gfx_tex_held_writes) */
uint64_t gfx_tex_held_writes(void) { return s_wt_writes; }
static unsigned s_wt_n;
static uint32_t s_wt_room = SIM_ARENA_PRES_GPU - SIM_ARENA_RAM;   /* physical: the next free byte of the block */
static struct {
    uint32_t lo, hi;                          /* physical; lo 32-byte aligned */
    uint32_t base;                            /* physical: its WT_SLOTS places, (hi - lo) bytes each */
    uint32_t at[2];                           /* by clock (WT_STREAM, WT_GAME): the copy in use (physical), 0 none yet */
    unsigned next;                            /* the place the next copy goes */
    uint64_t frame[2];                        /* by clock: the stream's copy to the display (+ 1) whose draws use `at`; the
                                               * rows' copies made */
    int dirty[2];                             /* by clock: written since its copy was made */
    int off;                                  /* let go (gfx_tex_unhold): looked up no more; its places kept for its return */
} s_wt[WT_MOST];

void gfx_worker_writes(int on) { s_wt_on = on; }
static void wt_add(uint32_t lo, uint32_t hi);
static int wt_log(void);
/* gfx.h gfx_tex_hold: a texture of the game's thread held at its frame as a worker's is (the title logo's fire) */
void gfx_tex_hold(uint32_t addr, uint32_t size)
{
    const uint32_t lo = addr & 0x3FFFFFFFu;
    if (size && ((lo < RAM_SIZE && size <= RAM_SIZE - lo) ||
                 (lo >= PRES_PHYS && lo - PRES_PHYS < SIM_ARENA_PRES_SIZE && size <= SIM_ARENA_PRES_SIZE - (lo - PRES_PHYS))))
        wt_add(lo, lo + size);
}
/* gfx.h gfx_tex_unhold: a held range let go (its module unlinked: the bytes become another module's); the same range held
 * again takes its places back (a module is linked where it was before) */
void gfx_tex_unhold(uint32_t addr, uint32_t size)
{
    const uint32_t lo = addr & 0x3FFFFFFFu & ~31u, hi = ((addr & 0x3FFFFFFFu) + size + 31u) & ~31u;
    for (unsigned i = 0; i < s_wt_n; i++)
        if (!s_wt[i].off && s_wt[i].lo == lo && s_wt[i].hi == hi) {
            s_wt[i].off = 1;
            if (debug_level() >= 1 || wt_log())
                fprintf(stderr, "gfx_dev: worker textures: %08x..%08x let go\n", lo, hi);
        }
}
/* GFX_WT_LOG=1: each write to a range and each frame's copy of one, said */
static int wt_log(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("GFX_WT_LOG") != NULL;
    return on;
}

static void wt_written(uint32_t lo, uint32_t hi)
{
    for (unsigned i = 0; i < s_wt_n; i++)
        if (!s_wt[i].off && lo < s_wt[i].hi && hi > s_wt[i].lo) {
            s_wt[i].dirty[WT_STREAM] = s_wt[i].dirty[WT_GAME] = 1, s_wt_writes++;
            if (__builtin_expect(wt_log(), 0))
                fprintf(stderr, "gfx_dev: worker textures: copy %llu: %08x..%08x written (%s), range %u\n",
                        (unsigned long long)gfx_dev_counts.xfb_copies, lo, hi, s_wt_on ? "the worker" : "the game", i);
        }
    if (s_wt_on)
        wt_add(lo, hi);
}
/* a range held at its frame from here on (lo..hi physical) */
static void wt_add(uint32_t lo, uint32_t hi)
{
    lo &= ~31u, hi = (hi + 31u) & ~31u;
    for (unsigned i = 0; i < s_wt_n; i++)
        if (!s_wt[i].off && lo >= s_wt[i].lo && hi <= s_wt[i].hi)
            return;                           /* a range known */
    for (unsigned i = 0; i < s_wt_n; i++)
        if (s_wt[i].off && lo == s_wt[i].lo && hi == s_wt[i].hi) {
            s_wt[i].off = 0;   /* held again: its own places */
            for (unsigned c = 0; c < 2; c++)
                s_wt[i].at[c] = 0, s_wt[i].frame[c] = 0, s_wt[i].dirty[c] = 1;
            return;
        }
    const uint32_t end = SIM_ARENA_PRES_GPU - SIM_ARENA_RAM + SIM_ARENA_PRES_GPU_SIZE;
    if (s_wt_n == WT_MOST || (uint64_t)(hi - lo) * WT_SLOTS > end - s_wt_room) {
        if (gfx_worker_tex_counts.no_room++ < 4)
            fprintf(stderr, "gfx_dev: worker textures: no room to hold %08x..%08x at its frame (drawn as written)\n", lo, hi);
        return;
    }
    /* (a range that grew is a new one: the old one's places stay, unused) */
    s_wt[s_wt_n] = (typeof(s_wt[0])){lo, hi, s_wt_room, {0, 0}, 0, {0, 0}, {1, 1}, 0};
    s_wt_room += (hi - lo) * WT_SLOTS;
    s_wt_n++;
    gfx_worker_tex_counts.ranges++, gfx_worker_tex_counts.range_bytes += hi - lo;
    if (debug_level() >= 1 || gfx_worker_tex_counts.ranges <= 4)
        fprintf(stderr, "gfx_dev: worker textures: %08x..%08x (%u bytes) held at their frame, %u copies in turn at %08x\n",
                lo, hi, hi - lo, WT_SLOTS, s_wt[s_wt_n - 1].base);
}

/* a texture address inside a held range: this frame's copy of the range (made here at the frame's first such address), else
 * the address itself (wt_bp's, and gfx.h gfx_tex_held's for an immediate draw's map words); `clock`: whose frame (above) */
static uint32_t wt_held(uint32_t phys, unsigned clock)
{
    for (unsigned i = 0; i < s_wt_n; i++) {
        if (phys < s_wt[i].lo || phys >= s_wt[i].hi || s_wt[i].off)
            continue;
        gfx_worker_tex_counts.lookups++;
        /* (the rows' clock: no frame, a new copy at the first lookup after a write: above) */
        const uint64_t frame = clock == WT_GAME ? (s_wt[i].dirty[WT_GAME] ? s_wt[i].frame[WT_GAME] + 1 : s_wt[i].frame[WT_GAME])
                                                : gfx_dev_counts.xfb_copies + 1;
        if (s_wt[i].frame[clock] != frame || !s_wt[i].at[clock]) {
            s_wt[i].frame[clock] = frame;
            if (s_wt[i].dirty[clock] || !s_wt[i].at[clock]) {
                const uint32_t size = s_wt[i].hi - s_wt[i].lo;
                const uint32_t at = s_wt[i].base + (s_wt[i].next++ % WT_SLOTS) * size;
                if (gfx_aurora_behind() >= WT_SLOTS)
                    gfx_worker_tex_counts.over_undrawn++;
                struct timespec t0, t1;
                timespec_get(&t0, TIME_UTC);
                memcpy(ppc_mem_bias + 0x80000000u + at, ppc_mem_bias + 0x80000000u + s_wt[i].lo, size);
                timespec_get(&t1, TIME_UTC);
                gfx_worker_tex_counts.copy_ns += (uint64_t)((t1.tv_sec - t0.tv_sec) * 1000000000ll + (t1.tv_nsec - t0.tv_nsec));
                s_wt[i].at[clock] = at, s_wt[i].dirty[clock] = 0;
                gfx_worker_tex_counts.copies++;
                if (s_tw > 0)
                    tw_add(at, at + size);    /* told at this frame's front: Aurora hashes the place again */
            } else {
                gfx_worker_tex_counts.kept++;
            }
            if (__builtin_expect(wt_log(), 0))
                fprintf(stderr, "gfx_dev: worker textures: copy %llu: range %u drawn from %08x (%s)\n",
                        (unsigned long long)gfx_dev_counts.xfb_copies, i, s_wt[i].at[clock],
                        clock == WT_GAME ? "the rows' lookup at the draw" : "the stream's reader");
        }
        return s_wt[i].at[clock] + (phys - s_wt[i].lo);
    }
    return phys;
}
/* gfx.h gfx_tex_held */
uint32_t gfx_tex_held(uint32_t image3)
{
    if (!s_wt_n)
        return image3;
    return (image3 & 0xFF000000u) | (wt_held((image3 & 0x00FFFFFFu) << 5, WT_GAME) >> 5);
}

/* (nogxW) the front's bytes: to the sinks at once, or with the typed frame list into the front's own piece */
static void tw_send(const uint8_t *p, unsigned n)
{
    if (tl_on())
        tl_out(&s_tlf, p, n);
    else
        gfx_stream_file_bytes(p, n), gfx_stream_count(n);
}
/* At a copy to the display, before the frame's bytes: the mode (the first frame) and the ranges written since the copy
 * before */
static void tw_front(void)
{
    static uint8_t buf[7 + 11 * TW_PEND];
    unsigned n = 0;
    if (s_tw_mode_due) {
        s_tw_mode_due = 0;
        buf[0] = AUR_OP, put_be16(buf + 1, AUR_TEX_WRITES), put_be32(buf + 3, (uint32_t)s_tw);
        n = 7;
    }
    for (unsigned i = 0; i < s_tw_n; i++, n += 11) {
        buf[n] = AUR_OP, put_be16(buf + n + 1, AUR_MEM_WRITTEN), put_be32(buf + n + 3, s_tw_lo[i]);
        put_be32(buf + n + 7, s_tw_hi[i] - s_tw_lo[i]);
        gfx_tex_write_counts.told++;
        gfx_tex_write_counts.told_bytes += s_tw_hi[i] - s_tw_lo[i];
    }
    s_tw_n = 0;
    if (n)
        tw_send(buf, n);
    static uint8_t bbuf[19 * TWB_RACES * TWB_PEND];
    if ((n = twb_take(bbuf, 0)) != 0)   /* (render1-vk96: the races behind, each in its own memory) */
        tw_send(bbuf, n);
    tl_put(&s_tlf);   /* (nogxW: the front's entries, handed over ahead of the frame's held ones) */
}

/* ==== (render1-vk46) THE COMMAND ROUND TRIP WITHOUT THE PARSE ====
 * The GPU side no longer reads a command back. Every SDK word still goes into the race's FIFO and its PI / CP pointers, the
 * bursts, the lap guard and gfx_gpu_run's places are as before; our own words (the packets' marks, the host commands, the draw
 * marks, the host lists and textures) no longer go there at all. What the reader found by parsing is an EVENT pushed at its
 * source with its byte place in the race's stream (s_fifo_written + s_gathered, the place the parse found the command's END):
 *   - the draw-done and the token: read-only rows right after the SDK writes the word (GXSetDrawDone, GXDrawDone, fn_8003401C =
 *     GXSetDrawSync: sim_rules_roundtrip.c, rule-sites-roundtrip.tsv);
 *   - the copies: the copy_cmd row right before GXCopyTex's / GXCopyDisp's BP 0x52 (its place + the command's 5 bytes);
 *   - a list call: a row right after fn_80078344 (the game's only one) writes its 0x40, with the SDK's vertex state from GXData
 *     (the dirty state is sent before it, as the list's IMM reads it);
 *   - a packet (pk_put), a host list's call (gfx_host_list), the coming race's shadow-picture frame (gfx_draw_mark): our calls.
 * "Reading" n bytes moves the read count and delivers, in order, every event whose place it has passed (ev_run), so each answer
 * lands in the same gfx_gpu_run / catch-up call as the parse gave it: fn_8006FDEC spins on the draw-done's flag through OSGetTime,
 * and every OSGetTime moves the game's clock. A row whose word was read inside its own store (a linked or direct burst) delivers
 * at once, as the parse did inside the store. The layers' places (s_lay_q) are merged in by place, a tie going to the one asked
 * first. A list's own draw-done / token / copy / nested call (the bytes are the list's: no SDK call to hang a row on) is found by
 * walking the list at its call (dl_walk), as the cache's scan finds them. The vertex tap frames the direct bytes for itself, only
 * while a tap is on (tap_read). The rollback worker pushes nothing (its pipe's bytes are dropped). */
enum { EV_PK = 1, EV_DRAW_DONE, EV_TOKEN_SET, EV_TOKEN, EV_COPY, EV_LIST, EV_HOST_LIST, EV_SHADOW, EV_KINDS };
struct ev_head { uint64_t pos, p; uint32_t a, b; uint16_t kind, words; uint32_t pad; };
#define EV_VSTATE 26u
/* pushed / delivered by kind; [0] of pushed: events dropped at a GXInit with bytes unread, of delivered: delivered at their push */
unsigned long long gfx_ev_pushed[EV_KINDS], gfx_ev_delivered[EV_KINDS];
unsigned long long gfx_ev_walk[5];   /* lists walked in place, their draw-dones, tokens, copies, nested calls */
unsigned long long gfx_ev_in_dl;     /* rows met inside a display list being built (their word is the list's: none pushed) */
static unsigned long long s_ev_most;   /* the most bytes of events waiting at once */
static uint32_t *ev_push(unsigned kind, uint64_t pos, uint32_t a, uint32_t b, uint64_t p, unsigned words)
{
    const size_t need = (sizeof(struct ev_head) + 4u * words + 7u) & ~(size_t)7u;
    if (s_ev.n + need > s_ev.cap) {
        if (s_ev.at) {   /* (the delivered ones' room first) */
            memmove(s_ev.b, s_ev.b + s_ev.at, s_ev.n - s_ev.at);
            s_ev.n -= s_ev.at, s_ev.at = 0;
        }
        if (s_ev.n + need > s_ev.cap) {
            size_t cap = s_ev.cap ? 2 * s_ev.cap : 64u * 1024u;
            while (cap < s_ev.n + need)
                cap *= 2;
            uint8_t *q = (uint8_t *)realloc(s_ev.b, cap);
            if (!q)
                sim_missing("gfx_dev: no memory for the GPU side's events");
            s_ev.b = q, s_ev.cap = cap;
        }
    }
    struct ev_head *e = (struct ev_head *)(void *)(s_ev.b + s_ev.n);
    e->pos = pos, e->p = p, e->a = a, e->b = b, e->kind = (uint16_t)kind, e->words = (uint16_t)words, e->pad = 0;
    s_ev.n += need, s_ev.seq++;
    if (s_ev.n - s_ev.at > s_ev_most)
        s_ev_most = s_ev.n - s_ev.at;
    gfx_ev_pushed[kind]++;
    return (uint32_t *)(void *)(e + 1);
}
static uint64_t ev_here(void) { return s_fifo_written + s_gathered; }
static void ev_run(void);

/* the SDK's vertex state now (GXData: vcdLo, vcdHi, vatA / B / C[8]), as the events carry it (EV_VSTATE) */
#define GX_DATA_PTR 0x801A7058u
static uint32_t gxd(void) { return sim_ld32(ppc_mem_bias + GX_DATA_PTR); }
static int gxd_ok(uint32_t gx) { return gx >= 0x80000000u && gx + 0x500u <= 0x81800000u; }
static void gxd_vstate(uint32_t gx, uint32_t *v)
{
    for (unsigned i = 0; i < EV_VSTATE; i++)
        v[i] = sim_ld32(ppc_mem_bias + gx + 0x14u + 4u * i);
}
static void vstate_set(const uint32_t *v)
{
    s_cp.vcd_lo = v[0], s_cp.vcd_hi = v[1];
    memcpy(s_cp.vat, v + 2, sizeof s_cp.vat);
}

/* ---- the sources ---- */
/* (gfx_fzr.c pk_put) a packet's place: where its mark stood */
void gfx_dev_packet_at(uint32_t seq)
{
    if (sim_on_worker)
        return;
    ev_push(EV_PK, ev_here(), seq, 0, 0, 0);
}
/* (gfx_frame.c, a background layer-2 race's AURORA_TAG_SHADOW mark) the coming race's frame being read draws a shadow picture */
void gfx_dev_shadow_mark(void)
{
    if (sim_on_worker)
        return;
    ev_push(EV_SHADOW, ev_here(), 0, 0, 0, 0);
}
/* the SDK's rows (sim_rules_roundtrip.c's hook): 0 a BP word just written (`a`; the draw-done 0x45, the token's 0x48 and 0x47),
 * 1 a copy's BP 0x52 about to be written (`a` 1: to the display), 2 a list call just written (`a` its address, `b` its size) */
static void gx_row(uint32_t what, uint32_t a, uint32_t b)
{
    if (sim_on_worker)
        return;
    if (what == 3) {   /* (a background race's texture loads: the next race's textures made ahead, gfx_next_textures_*) */
        const uint8_t r = (uint8_t)(a >> 24);
        if (gfx_background && !lay_kept(gfx_layer) && r >= 0x80 && r < 0xC0)
            next_tex_reg(r, a & 0xFFFFFFu);
        return;
    }
    const uint32_t gx = gxd();
    if (!gxd_ok(gx))
        return;
    if (sim_ld8(ppc_mem_bias + gx + 0x4F0u) != 0) {   /* (GXData's inDispList: the word goes into a list being built) */
        gfx_ev_in_dl++;
        return;
    }
    const uint64_t pos = ev_here() + (what == 1 ? 5u : 0u);
    if (what == 0) {
        const uint8_t r = (uint8_t)(a >> 24);
        if (r == 0x45)
            ev_push(EV_DRAW_DONE, pos, a, 0, 0, 0);
        else if (r == 0x48)
            ev_push(EV_TOKEN_SET, pos, a, 0, 0, 0);
        else if (r == 0x47)
            ev_push(EV_TOKEN, pos, a, 0, 0, 0);
        else
            return;
    } else if (what == 1)
        ev_push(EV_COPY, pos, a != 0, 0, 0, 0);
    else if (what == 2) {
        gxd_vstate(gx, ev_push(EV_LIST, pos, a, b, 0, EV_VSTATE));
        gfx_fzr_list_call(ram_at(a, b), a, b, 0);   /* (render1-vk116: its kit and its row, at the call's place in the game's order) */
    }
    else
        return;
    if (pos <= s_fifo_read) {   /* (its burst was read inside the store: linked or direct, as the parse answered there) */
        gfx_ev_delivered[0]++;
        ev_run();
    }
}

/* ---- what the events do ---- */
static void copy_read(int display)
{
    if (gfx_background) {
        if (display && gfx_layer)
            lay_frame_end();   /* (a layer race's copy to the display: its frame is whole; the copy itself is the shown race's alone) */
        return;
    }
    gfx_copy_bp_read++;   /* (render1-vk27: the copy commands read, against the COPY packets sent: gfx_fzr_copies.c) */
    static int s_told;
    if (gfx_copy_bp_read > gfx_copy_pk_shown && !s_told) {   /* (once: the first copy read ahead of the shown stream's packets) */
        extern unsigned long long gfx_copy_pk[5];
        s_told = 1;
        fprintf(stderr, "gfx: (render1-vk27) a copy command read with no COPY packet before it: read %llu, packets %llu (background "
                "%llu, not sent %llu, no GXData %llu), to the display %d, layer %d\n", gfx_copy_bp_read, gfx_copy_pk_shown,
                gfx_copy_pk[4], gfx_copy_pk[2], gfx_copy_pk[3], display, gfx_layer);
    }
    if (display) {
        gfx_dev_counts.xfb_copies++, s_cp.cut = 1;   /* the frame ends at this copy (copy_cut) */
        __atomic_store_n(&s_copies_shown, gfx_dev_counts.xfb_copies, __ATOMIC_RELAXED);
    }
}
/* the shown race's frame ends at the copy to the display read at `pos` */
static void copy_cut(uint64_t pos)
{
    if (!s_cp.cut)
        return;
    s_cp.cut = 0;
    stg_hand();   /* (nogxT: this thread's reader stages to the renderer's table, once a frame) */
    if (s_run_on && pos > s_run_r0 && pos <= s_run_r0 + s_run_n) {   /* (a run of the FIFO read at once: the copy's place, as
                                                                      * read a block at a time) */
        const uint64_t to = (pos - s_run_r0 + 31u) / 32u;
        gfx_shown_read += to - s_run_added, s_run_added = to;
    }
    if (s_lay_debug > 0 && s_lay_debug_n < 400 && s_lay[2].frames + s_lay[1].frames)
        s_lay_debug_n++, fprintf(stderr, "gfx layer debug: copy %llu read, draws %llu\n",
                                 (unsigned long long)gfx_dev_counts.xfb_copies, (unsigned long long)gfx_dev_counts.draws);
#if defined(__linux__) && defined(__x86_64__)
    tw_watch_arm();
#endif
    if (s_out_hold)
        tw_front();   /* the ranges written during the frame, before its bytes */
    out_flush();
    gfx_stream_mark(GFX_MARK_XFB_COPY, (uint32_t)gfx_dev_counts.xfb_copies);
}
static void draw_done_read(void)
{
    if (!gfx_background)
        out_flush_soft();   /* (a mark comes after the bytes before it) */
    gfx_stream_mark(GFX_MARK_DRAW_DONE, 0), finish_interrupt();
}
static void token_read(uint32_t v, int set)
{
    if (!gfx_background)
        out_flush_soft();
    if (set)
        pe_w(7, (uint16_t)v);
    else
        gfx_stream_mark(GFX_MARK_TOKEN, v & 0xFFFFu), token_interrupt((uint16_t)v);
}
/* A list's own words the CPU waits on, found by walking it at its call: its draw-dones, tokens and copies, and its nested calls (16 deep at most, as Aurora's command processor);
 * its CP writes size the draws after them in it; a background race's texture loads for the next race's textures */
static void dl_walk(const uint8_t *d, uint32_t addr, uint32_t size, unsigned depth)
{
    if (!d || depth >= 16) {
        static unsigned said;
        if (said++ < 8)
            fprintf(stderr, "gfx_dev: display list %08x (%u bytes) %s: left out\n", addr, size,
                    d ? "nested too deep" : "outside main memory");
        return;
    }
    gfx_dev_counts.lists++, gfx_ev_walk[0]++;
    for (uint32_t i = 0; i < size;) {
        const uint8_t op = d[i];
        uint64_t len = command_length(op);
        if (op >= 0x80 && i + 3 <= size)
            len = 3 + (uint64_t)((unsigned)d[i + 1] << 8 | d[i + 2]) * vertex_size(op & 7u);
        else if (op == 0x10 && i + 5 <= size)
            len = 5 + 4ull * (((be32(d + i + 1) >> 16) & 0xFFFFu) + 1u);
        if (i + len > size) {
            /* (a command past the list's end: the rest is left out, said with the vertex state it was sized under) */
            static unsigned said;
            if (said++ < 8) {
                const unsigned v = op & 7u;
                fprintf(stderr, "gfx_dev: display list %08x (%u bytes): command %02x at %u runs past its end (%llu bytes): "
                        "the rest left out; vertex format %u, %u bytes a vertex (VCD %08x %08x, VAT %08x %08x %08x)\n", addr, size, op,
                        i, (unsigned long long)len, v, op >= 0x80 ? vertex_size(v) : 0u, s_cp.vcd_lo, s_cp.vcd_hi, s_cp.vat[0][v],
                        s_cp.vat[1][v], s_cp.vat[2][v]);
            }
            return;
        }
        if (op == 0x40) {
            gfx_ev_walk[4]++;
            const uint32_t a = be32(d + i + 1), z = be32(d + i + 5);
            dl_walk(ram_at(a, z), a, z, depth + 1);
        } else if (op == 0x61) {
            const uint32_t v = be32(d + i + 1);
            const uint8_t r = (uint8_t)(v >> 24);
            if (r == 0x45)
                gfx_ev_walk[1]++, draw_done_read();
            else if (r == 0x48 || r == 0x47)
                gfx_ev_walk[2]++, token_read(v, r == 0x48);
            else if (r == 0x52) {
                gfx_ev_walk[3]++;
                if (!gfx_background)
                    out_flush_soft();
                copy_read((v & (1u << 14)) != 0);   /* (its cut after the whole list: list_read) */
            } else if (r >= 0x80 && r < 0xC0 && gfx_background && !lay_kept(gfx_layer))
                next_tex_reg(r, v & 0xFFFFFFu);
        } else if (op == 0x08)
            cp_write(d[i + 1], be32(d + i + 2));
        else if (op >= 0x80 && gfx_background && gfx_layer)
            s_lay[gfx_layer].draws++;
        i += (uint32_t)len;
    }
}
/* a list call read: walked for the words the CPU waits on (gfx_dev_counts.lists counts the calls; render1-vk116: it is drawn by the
 * kit and the row its call wrote, gfx_fzr_lists.c gfx_fzr_list_call), then the cut of a copy to the display in it */
static void list_read(const uint8_t *d, uint64_t key, uint32_t size, const uint32_t *vstate, uint64_t pos)
{
    vstate_set(vstate);
    if (gfx_background && gfx_layer)
        s_lay[gfx_layer].draws++;   /* (a list called: the layer frame draws) */
    dl_walk(d, key & HOST_LIST ? 0u : (uint32_t)key, size, 0);   /* (its CPU words found; render1-vk116: drawn by its kit and row) */
    copy_cut(pos);
}
static void ev_deliver(const struct ev_head *e, const uint32_t *w)
{
    gfx_ev_delivered[e->kind]++;
    switch (e->kind) {
    case EV_PK:
        pk_splice(e->a);
        break;
    case EV_DRAW_DONE:
        draw_done_read();
        break;
    case EV_TOKEN_SET:
    case EV_TOKEN:
        token_read(e->a, e->kind == EV_TOKEN_SET);
        break;
    case EV_COPY:
        if (!gfx_background)
            out_flush_soft();
        copy_read((int)e->a);
        copy_cut(e->pos);
        break;
    case EV_LIST:
        list_read(ram_at(e->a, e->b), e->a, e->b, w, e->pos);
        break;
    case EV_HOST_LIST:
        list_read((const uint8_t *)(uintptr_t)e->p, e->p | HOST_LIST, e->b, w, e->pos);
        break;
    case EV_SHADOW:
        s_lay_shadowed = 1;
        break;
    default:
        break;
    }
}
/* every event the read count has passed, in order, with the layers due merged in by place (gfx_layer_send's queue) */
static void ev_run(void)
{
    for (;;) {
        const struct ev_head *e = s_ev.at < s_ev.n ? (const struct ev_head *)(const void *)(s_ev.b + s_ev.at) : 0;
        const int lay = !gfx_background && lay_due();
        const struct lay_pend *q = lay ? &s_lay_q[s_lay_qh] : 0;
        if (e && e->pos <= s_fifo_read && (!q || e->pos < q->at || (e->pos == q->at && s_ev.popped < q->seq))) {
            uint32_t w[EV_VSTATE];
            const struct ev_head h = *e;
            if (h.words)
                memcpy(w, e + 1, 4u * (h.words < EV_VSTATE ? h.words : EV_VSTATE));
            s_ev.at += (sizeof(struct ev_head) + 4u * h.words + 7u) & ~(size_t)7u;
            if (s_ev.at == s_ev.n)
                s_ev.at = s_ev.n = 0;
            s_ev.popped++;
            ev_deliver(&h, w);
            continue;
        }
        if (q) {
            lay_emit();
            continue;
        }
        break;
    }
}
/* the events not delivered (a GXInit with bytes unread: never read, as the console's GPU never reads them) */
static size_t ev_waiting(void) { return s_ev.n - s_ev.at; }
static void ev_drop_all(void)
{
    for (size_t at = s_ev.at; at < s_ev.n;) {
        const struct ev_head *e = (const struct ev_head *)(const void *)(s_ev.b + at);
        gfx_ev_pushed[0]++;
        s_ev.popped++;
        at += (sizeof(struct ev_head) + 4u * e->words + 7u) & ~(size_t)7u;
    }
    s_ev.at = s_ev.n = 0;
}

/* ---- the vertex tap's own framing of the direct bytes (only while a tap is on: gfx.h gfx_vertex_tap_begin) ---- */
static void tap_read(const uint8_t *p, unsigned n)
{
    while (n) {
        if (s_cp.skip) {
            const uint64_t k = s_cp.skip < n ? s_cp.skip : n;
            for (uint64_t q = 0; q < k && s_tap.xf_left; q++) {   /* (an XF write's words) */
                s_tap.word[s_tap.have++] = p[q];
                if (s_tap.have == 4)
                    tap_xf(s_tap.xf_at++, be32(s_tap.word)), s_tap.have = 0, s_tap.xf_left--;
            }
            s_cp.skip -= k, p += k, n -= (unsigned)k;
            continue;
        }
        s_cp.buf[s_cp.have++] = *p++, n--;
        if (s_cp.have == 1)
            s_cp.need = command_length(s_cp.buf[0]);
        else if (s_cp.have == 3 && s_cp.buf[0] == 0x50)
            s_cp.need = aur_length((unsigned)s_cp.buf[1] << 8 | s_cp.buf[2]);
        if (s_cp.have < s_cp.need)
            continue;
        const uint8_t op = s_cp.buf[0];
        if (op >= 0x80) {
            s_cp.skip = (uint64_t)((unsigned)s_cp.buf[1] << 8 | s_cp.buf[2]) * vertex_size(op & 7u);
            s_tap.xf_left = 0, s_tap.st.unread++;   /* (a draw outside a list: its vertices pass unread) */
        } else if (op == 0x10) {
            const uint32_t h = be32(s_cp.buf + 1);
            s_cp.skip = 4ull * (((h >> 16) & 0xFFFFu) + 1u);
            s_tap.xf_at = h & 0xFFFFu, s_tap.xf_left = ((h >> 16) & 0xFFFFu) + 1u, s_tap.have = 0;
        } else if (op == 0x08)
            cp_write(s_cp.buf[1], be32(s_cp.buf + 2));
        else if (op == 0x40)
            tap_list(ram_at(be32(s_cp.buf + 1), be32(s_cp.buf + 5)), be32(s_cp.buf + 5), 0);
        else if (op == 0x50 && s_cp.buf[1] == 0x00 && s_cp.buf[2] == 0x79)
            s_cp.skip = be32(s_cp.buf + 5);
        else if (op == 0x50 && s_cp.buf[1] == 0x00 && s_cp.buf[2] == 0x7A)
            s_cp.skip = be32(s_cp.buf + 3);
        s_cp.have = 0;
    }
}

/* ---- the GPU reads `n` bytes ---- */
static void ev_report(void);
static int s_read_set;
static void gpu_read_set(void)
{
    s_read_set = 1;
    const char *t = getenv("GFX_TEX_WRITES");
    s_tw = !(t && t[0] == '0') && !gfx_stream_has_file() && (gfx_aurora_features() & AURORA_FEATURE_TEX_WRITES);
    if (s_tw && t && t[0] == '2')
        s_tw = 2;
    s_tw_mode_due = s_out_hold = s_tw > 0;
    if (__builtin_expect(debug_level() >= 1, 0) || (t && t[0] != '0' && !s_tw))
        fprintf(stderr, "gfx_dev: texture writes told %s\n", s_tw == 2 ? "on, with the check" : s_tw ? "on" : "off");
    if (gfx_aurora_on())
        app_at_end(ev_report), fprintf(stderr, "gfx: (render1-vk46) no command is read back: the GPU side delivers events by place\n");
}
static void gpu_read(const uint8_t *p, unsigned n)
{
    if (__builtin_expect(!s_read_set, 0))
        gpu_read_set();
    if (__builtin_expect(s_tap.fn != 0, 0))
        tap_read(p, n);
    s_fifo_read += n;
    ev_run();
    out_flush_soft();
}
/* everything written so far read (the bytes in the pipe straight, as gfx_dev_direct), and the events up to here delivered */
static void read_gathered(void)
{
    if (s_gathered) {
        s_fifo_written += s_gathered;
        gpu_read(s_gather, s_gathered);
        s_gathered = 0;
    } else
        ev_run();
}
static void ev_report(void)
{
    if (s_tl > 0) {
        extern unsigned long long gfx_pk_bufs[4];
        fprintf(stderr, "gfx: the typed frame list (nogxW): pieces handed %llu; entries: host commands %llu, runs of stream bytes %llu\n",
                (unsigned long long)s_tl_puts, (unsigned long long)s_tl_entries[1], (unsigned long long)s_tl_entries[3]);
        fprintf(stderr, "gfx: (render1-s10j, (a)(ii)) the packets by reference: %llu references handed (no copy at the mark); the queue's "
                        "buffers: opened %llu, given back by the drain %llu (entries written %llu, waiting %u), given back here %llu, the most "
                        "in use at once %llu\n",
                (unsigned long long)s_tl_refs, gfx_pk_bufs[0], gfx_pk_bufs[1], (unsigned long long)s_tl_given, s_tl_ngives, gfx_pk_bufs[2],
                gfx_pk_bufs[3]);
        extern unsigned long long gfx_pk_runs[3];
        fprintf(stderr, "gfx: (render1-vk111) the models' runs in place (no copy into the queue): %llu put, %llu given to the drain, "
                        "%llu freed here\n", gfx_pk_runs[0], gfx_pk_runs[1], gfx_pk_runs[2]);
    }
    gfx_pk_line(gfx_dev_counts.xfb_copies);   /* (render1 step 2, check 3) */
    const unsigned long long *u = gfx_ev_pushed, *d = gfx_ev_delivered;
    fprintf(stderr, "gfx: (render1-vk46) THE ROUND TRIP's EVENTS (no command read back), pushed / delivered: packets %llu / %llu, "
            "draw-dones %llu / %llu, token sets %llu / %llu, tokens %llu / %llu, copies %llu / %llu, list calls %llu / %llu, host lists "
            "%llu / %llu, shadow frames %llu / %llu; delivered at their push %llu; dropped at a GXInit %llu; rows inside a list being "
            "built %llu; the most waiting %llu bytes; lists walked in place %llu (their draw-dones %llu, tokens %llu, copies %llu, "
            "nested calls %llu); copy events delivered %llu = COPY packets spliced %llu%s\n",
            u[EV_PK], d[EV_PK], u[EV_DRAW_DONE], d[EV_DRAW_DONE], u[EV_TOKEN_SET], d[EV_TOKEN_SET], u[EV_TOKEN], d[EV_TOKEN],
            u[EV_COPY], d[EV_COPY], u[EV_LIST], d[EV_LIST], u[EV_HOST_LIST], d[EV_HOST_LIST], u[EV_SHADOW], d[EV_SHADOW], d[0],
            u[0], gfx_ev_in_dl, s_ev_most, gfx_ev_walk[0], gfx_ev_walk[1], gfx_ev_walk[2], gfx_ev_walk[3], gfx_ev_walk[4],
            gfx_copy_bp_read, gfx_copy_pk_shown, gfx_copy_bp_read != gfx_copy_pk_shown ? " (NOT EQUAL)" : "");
}

/* (nogx11, gfx.h) the renderer prepares every pipeline up front (Aurora's AURORA_FEATURE_PREPARED_UP_FRONT): asked once */
int gfx_prepared_up_front(void)
{
    static int on = -1;
    if (on < 0)
        on = (gfx_aurora_features() & AURORA_FEATURE_PREPARED_UP_FRONT) != 0;
    return on;
}

/* The cut to a background race (gfx.h gfx_move_ram): the old race's frames are all in the stream (its last copy was
 * flushed); Aurora reads main memory at `ram` from this command on (GX_AURORA_RAM_BASE: a u64 host address), every list
 * of the cache is dropped (they are the old race's bytes); Aurora takes the move as every hash memo void (every texture the
 * shown race resolves is hashed again at its next use), and the new race's writes behind, told in its own memory (render1-vk96:
 * MEM_WRITTEN_IN), are all its model textures needed. */
enum { AUR_RAM_BASE = 0x0076 };
static gfx_dev_stats s_role_counts;   /* (the shown counts between gfx_role_give and gfx_role_take) */
void gfx_role_give(void) { s_role_counts = gfx_dev_counts; }
void gfx_role_take(void)
{
    gfx_dev_counts = s_role_counts;
    gfx_shown_read = gfx_shown_written - s_bg_unread;   /* (gfx_move_ram's: this thread counted the new race's) */
    s_bg_unread = 0;
    s_out_owner = (uintptr_t)&s_bg_unread;
    s_out_handovers++;
    if (getenv("APP_RACES_LOG") || s_out_strays)
        fprintf(stderr, "gfx: the shown stream handed to another thread (hand-over %u; writes from a thread not holding it so far: %u)\n",
                s_out_handovers, s_out_strays);
}
void gfx_move_ram(uint8_t *ram)
{
    if (s_tw > 0) {   /* (render1-vk96) its writes behind not told yet, in its own memory, before the move */
        static uint8_t bbuf[19 * TWB_RACES * TWB_PEND];
        const unsigned bn = twb_take(bbuf, (uintptr_t)ram);
        if (bn)
            out_put(bbuf, bn);
    }
    uint8_t c[11];
    c[0] = AUR_OP, put_be16(c + 1, AUR_RAM_BASE);
    const uint64_t a = (uint64_t)(uintptr_t)ram;
    put_be32(c + 3, (uint32_t)(a >> 32)), put_be32(c + 7, (uint32_t)a);
    out_put(c, sizeof c);
    /* (render1-vk46: the coming race's BP / CP / XF state and the shown array bases are no longer given here: since the recorder
     * went the renderer reads past them, and the reader that kept them is gone) */
    s_next_ram = 0;
    gfx_shown_read = gfx_shown_written - s_bg_unread;   /* the new race's lists still to read are the shown ones */
    s_bg_unread = 0;
    {   /* main memory's ranges: all of it is told below; the presentation part's stay for the next frame's front */
        unsigned k = 0;
        for (unsigned i = 0; i < s_tw_n; i++)
            if (s_tw_hi[i] > RAM_SIZE)   /* (a range widened across both: its presentation part) */
                s_tw_lo[k] = s_tw_lo[i] > PRES_PHYS ? s_tw_lo[i] : PRES_PHYS, s_tw_hi[k] = s_tw_hi[i], k++;
        s_tw_n = k;
    }
    /* (render1-vk96: no range of all of main memory any more: GX_AURORA_RAM_BASE is Aurora's word that every hash memo was the old
     * memory's, and the textures bound in this race's own memory were told its writes behind: MEM_WRITTEN_IN) */
    out_flush();
}

/* ---- layers (gfx.h gfx_layer_send; Aurora's GX_AURORA_LAYER) ---- */
#ifndef AURORA_FEATURE_LAYER
#define AURORA_FEATURE_LAYER 1024u   /* GX_AURORA_LAYER (aurora/livefade's aurora_present.h) */
#endif
enum { AUR_LAYER = 0x0077, AUR_LAYER_FORK = 1, AUR_LAYER_DROP = 2, AUR_LAYER_NO_COPY_WAIT = 4 };
/* the LAYER command's fourth word, the draw marks' kinds the layer never draws (GXAurora.h GX_AURORA_LAYER; engine7, batch 15:
 * the host names them, the renderer's core keeps none): a race behind the shown one (layers 1 and up: the live fade's two,
 * the views) shows only its world, never its HUD and 2D: AURORA_TAG_HUD 8, AURORA_TAG_FLAT 10 (GFX_TAG_FLAT), AURORA_TAG_QUEUE2D 13 */
#define AUR_LAYER_CULL_KINDS ((1u << 8) | (1u << GFX_TAG_FLAT) | (1u << 13))
static uint32_t s_layer_told[2];
static int s_layer_told_n;
int gfx_layer_told(uint32_t w[2]) { w[0] = s_layer_told[0], w[1] = s_layer_told[1]; return s_layer_told_n; }
static void layer_cmd(uint32_t layer, uint32_t flags, const uint8_t *ram)
{
    uint8_t c[23];
    const uint64_t a = (uint64_t)(uintptr_t)ram;
    c[0] = AUR_OP, put_be16(c + 1, AUR_LAYER), put_be32(c + 3, layer), put_be32(c + 7, flags);
    put_be32(c + 11, (uint32_t)(a >> 32)), put_be32(c + 15, (uint32_t)a);
    put_be32(c + 19, layer != 0 ? AUR_LAYER_CULL_KINDS : 0u);
    /* (rec9, step 7: THE HOST GROUPS) a layer switch's words (layer, flags) into the record's TAG slot 10, as the decode switches:
     * a NO_COPY_WAIT or DROP command switches nothing there, so none here */
    if (!(flags & (AUR_LAYER_NO_COPY_WAIT | AUR_LAYER_DROP)))   /* (render1-b5d) kept for the immediate packet, as slot 10 */
        s_layer_told[0] = layer, s_layer_told[1] = flags, s_layer_told_n = 1;
    out_put(c, sizeof c);
}
/* GFX_LAYERS_NO_AURORA=1 (a test switch, off by default: a headless Linux run under TSan, DESIGN.md piece B): the
 * layers and the views run with no Aurora, their bytes going where the shown stream's go (nowhere) */
static int layers_without_aurora(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("GFX_LAYERS_NO_AURORA");
        on = e && e[0] == '1' && !gfx_aurora_on();
        if (on)
            fprintf(stderr, "gfx: layers and views on with no Aurora (GFX_LAYERS_NO_AURORA=1, a test)\n");
    }
    return on;
}
int gfx_layer_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("GFX_LAYERS");
        on = !(e && e[0] == '0') && gfx_aurora_on() && (gfx_aurora_features() & AURORA_FEATURE_LAYER) && !gfx_stream_has_file();
        on = on || layers_without_aurora();
    }
    return on;
}
static uint32_t s_lay_forked;   /* layers whose state is to be taken from the shown one at their next send */
/* a view's layer's place (gfx_layer_send): [0] put in after the shown race's bytes so far, all read; [1] by its place;
 * [2] sends where the read and written counts were not even, all read */
static uint64_t s_view_puts[3];
/* every byte the shown race has written so far read by the command processor, at a command's end: the CPU FIFO read
 * ahead (gfx_frame.c gfx_fifo_catch_up, as the overlay's drawing does) and the bytes in the write-gather pipe read
 * straight (as gfx_dev_direct). 0 where the GPU has not read the frame before yet */
static int view_caught_up(void)
{
    if (!s_direct && !gfx_fifo_catch_up(0))
        return 0;
    read_gathered();
    if (s_fifo_read != s_fifo_written && !s_view_puts[2]++)   /* (all read here: the two counts must be even) */
        fprintf(stderr, "gfx: the stream's read count is %lld bytes off its written count at a view's send: a place by "
                "the byte counts (a fade's layers) would be off by as much\n",
                (long long)(s_fifo_read - s_fifo_written));
    return 1;
}
void gfx_view_puts(uint64_t *caught_up, uint64_t *by_place, uint64_t *uneven)
{
    *caught_up = s_view_puts[0], *by_place = s_view_puts[1], *uneven = s_view_puts[2];
}
int sim_geom_race_drawn(uint64_t bias, uint32_t out[5]);   /* sim_rules_geom.c (render1-vk171) */
uint32_t gfx_layer_side(uint32_t side, int scale) { return AURORA_LAYER_SIDE(side, scale < 1 ? 1u : (uint32_t)scale); }
int gfx_layer_send(int layer, uint8_t *ram, uint32_t flags)
{
    if (layer < 1 || layer >= GFX_LAYERS || (layer > 2 && !gfx_view_layers_on()) || gfx_background || !gfx_layer_on())
        return 0;
    struct lay *l = &s_lay[layer];
    if (layer == 2)
        lay2_keep_shadow(l);   /* (the race's first drawing, the frame it stopped in at its gate: its copy not read yet) */
    /* (layer 1, the outgoing race: its frame is taken when the layer is put in, a frame later: the GP reads a frame while
     * the CPU makes the next, so the race's last shown frame, which ends the race's first layer frame, is read in its
     * first field behind; the cut's next picture had no old race in it) */
    /* (a kept layer only once a frame of its with draws is whole: the outgoing race's first, the end of its last shown
     * frame read in its first field behind, has none: laid, it was a black picture; the menu lays its kept picture
     * meanwhile. A view's first frames, its load's, have none either) */
    if ((lay_kept(layer) && (!l->frames || !l->whole_draws)) || (layer == 2 && (!l->frames || !l->n[l->whole]) && !s_lay_shadow.b)) {
        static unsigned told[GFX_LAYERS];
        if (!told[layer]++)
            fprintf(stderr, "gfx: layer %d not sent: %s\n", layer, !l->frames ? "no whole frame kept" : "its frame is empty");
        return 0;
    }
    /* (render1-vk171, course-missing-with-picture.md) THE COPY BEFORE THE ROWS, FOR EVERY RACE: a layer's frame goes into the shown
     * stream only once every model file its race has set up is told (its LOAD in the shown stream, sim_rules_geom.c sim_geom_pending,
     * before these bytes). A race drawn is not behind: what of its files can be told is told here, at once (sim_geom_race_drawn); a race
     * behind told its files a share a shown frame while its frames were laid, and the renderer dropped their rows for a model it did
     * not hold yet (a lobby's picture: 750-1400 rows over its first frames). Held back only for a file whose copy its race's own next
     * frame start takes (set up in the frame just whole). The coming race at its gate is ready only once all are told (app_races.c) */
    uint32_t wait[5];
    if (sim_geom_race_drawn(__atomic_load_n(&l->bias, __ATOMIC_ACQUIRE), wait)) {
        if (l->held_back++ < 4)
            fprintf(stderr, "gfx: (render1-vk171) layer %d's frame held back: its race's model files are not all told yet: %u (copies due %u, "
                    "checked %u, the presentation part's %u; the first %08x)\n", layer, wait[0], wait[1], wait[2], wait[3], wait[4]);
        return 0;
    }
    /* The GP reads a frame while the CPU makes the next (the game's two FIFOs), so the shown race's previous frame,
     * its copy to the display included, may not be read yet: the layer waits in the stream's order, after the shown
     * race's bytes so far (its FIFO's and the gather pipe's), before what it sends next (gpu_read, lay_emit). Several
     * layers in one frame (a fade's and the views') wait in the order asked, each after the bytes before its ask (the
     * menu's copy of the layer before it) */
    /* A view's layer goes in at once, after every byte the shown race has written so far, the command processor made to
     * read them first (view_caught_up), before the layer is queued: queued first, that reading put it in by its place on
     * the way (lay_due). Its place by the byte counts was 30 bytes early on the owner's Fire Field demo (gfx_dev_feed's
     * bytes, counted read and not written until 2026-11-20): before the end of the shown frame's copy to the display,
     * which the game writes at the frame's end, before the next drawing's start that sends the views. The view was drawn
     * into the frame before, over its menu, and the menu's copy of it (menu_gx_view_keep) took the cleared picture
     * (README-views.md "Where a view's layer goes") */
    const int caught_up = layer >= GFX_VIEW_LAYER && view_caught_up();
    /* (a fade's layers 1 and 2 keep their place by the byte counts: exact while the counts are even, which the views'
     * sends check with all read. Here only the half seen without reading: a read count past the written one is never
     * right and puts the layer in early, as gfx_dev_feed's 30 bytes did; counted with the views' uneven sends) */
    if (layer < GFX_VIEW_LAYER && s_fifo_read > s_fifo_written + s_gathered && !s_view_puts[2]++)
        fprintf(stderr, "gfx: the stream's read count is %lld bytes past its written count at layer %d's send: its place "
                "by the byte counts is early by as much\n", (long long)(s_fifo_read - s_fifo_written - s_gathered), layer);
    struct lay_pend *t = lay_tail();
    if (t && t->layer == 0) {
        t->layer = layer, t->ram = ram, t->flags = flags;   /* (only the copy waits' word waited: it goes with this layer, nowait kept) */
    } else {
        if (s_lay_qn == LAY_PEND_MOST) {   /* (a queue full of ones not reached yet: the oldest goes now, where it is) */
            static unsigned told;
            if (!told++)
                fprintf(stderr, "gfx: %u layers asked for before the first was reached in the stream: the first put in now\n",
                        (unsigned)LAY_PEND_MOST);
            lay_emit();
        }
        t = &s_lay_q[(s_lay_qh + s_lay_qn++) % LAY_PEND_MOST];
        *t = (struct lay_pend){layer, 0, 0, ram, flags, 0, 0, 0};
    }
    t->at = s_fifo_written + s_gathered, t->seq = s_ev.seq;
    if (layer >= GFX_VIEW_LAYER) {   /* (the frame's bytes now) */
        free(t->snap);
        t->snap = (uint8_t *)malloc(l->n[l->whole] + 1);
        if (!t->snap)
            sim_missing("gfx_dev: no memory for a view layer's frame");
        memcpy(t->snap, l->b[l->whole], l->n[l->whole]);
        t->snap_n = l->n[l->whole], t->snap_fl = l->fl[l->whole];
        lay_laid(l, (uint32_t)l->frames);   /* (render1-vk148: this frame goes in, as it is now) */
    }
    l->sent_again += l->sent == l->frames;   /* (the same whole frame as the last send: no newer one came) */
    l->sent = l->frames;
    if (caught_up) {
        s_view_puts[0]++;
        while (s_lay_qn)
            lay_emit();   /* (the ones asked before it too: their bytes before are all read as well) */
        return 1;
    }
    if (layer >= GFX_VIEW_LAYER && !s_view_puts[1]++)
        fprintf(stderr, "gfx: a view's layer put in by its place in the stream: the command processor could not read the "
                "shown race's bytes so far first\n");
    ev_run();   /* (render1-vk46: a layer whose place is read already goes in now, after the events before it) */
    return 1;
}
/* the queue's first: put into the stream now */
static void lay_emit(void)
{
    if (!s_lay_qn)
        return;
    const struct lay_pend p = s_lay_q[s_lay_qh];
    s_lay_qh = (s_lay_qh + 1) % LAY_PEND_MOST, s_lay_qn--;
    const int layer = p.layer;
    uint32_t flags = p.flags;
    if (p.nowait) {
        out_flush_soft();
        layer_cmd(0, AUR_LAYER_NO_COPY_WAIT, ppc_mem_bias + 0x80000000u);
    }
    if (layer <= 0) {
        free(p.snap);
        return;
    }
    struct lay *l = &s_lay[layer];
    /* the coming race's warm-up: its frame that drew its machines' shadow pictures when it has one (their pipelines
     * made before its cut, which draws them again: the render worker waited 170-270 ms for them there), else its last */
    const int shadow = layer == 2 && s_lay_shadow.b;
    if (p.snap) {   /* a view's: its frame as it was at its send */
        out_flush_soft();
        if (s_lay_forked & (1u << layer))
            flags |= AUR_LAYER_FORK, s_lay_forked &= ~(1u << layer);
        layer_cmd((uint32_t)layer, flags, p.ram);
        out_put(p.snap, p.snap_n);
        s_tlm.flags |= p.snap_fl;
        free(p.snap);
        layer_cmd(0, 0, ppc_mem_bias + 0x80000000u);
        out_flush_soft();
        return;
    }
    if (!shadow && (!l->frames || !l->n[l->whole] || (lay_kept(layer) && !l->whole_draws))) {
        static unsigned told;
        if (!told++)
            fprintf(stderr, "gfx: layer %d had no frame when put in: its picture is the cleared one\n", layer);
        return;
    }
    if (s_lay_debug < 0)
        s_lay_debug = getenv("GFX_LAYER_DEBUG") != NULL;
    if (s_lay_debug > 0 && s_lay_debug_n < 400)
        s_lay_debug_n++, fprintf(stderr, "gfx layer debug: layer %d put in after copy %llu, draws %llu\n", layer,
                                 (unsigned long long)gfx_dev_counts.xfb_copies, (unsigned long long)gfx_dev_counts.draws);
    out_flush_soft();
    if (s_lay_forked & (1u << layer))
        flags |= AUR_LAYER_FORK, s_lay_forked &= ~(1u << layer);
    layer_cmd((uint32_t)layer, flags, p.ram);
    if (shadow)
        out_put(s_lay_shadow.b, s_lay_shadow.n), s_tlm.flags |= s_lay_shadow.fl, lay_laid(l, s_lay_shadow.no);
    else
        out_put(l->b[l->whole], l->n[l->whole]), s_tlm.flags |= l->fl[l->whole], lay_laid(l, (uint32_t)l->frames);
    layer_cmd(0, 0, ppc_mem_bias + 0x80000000u);
    out_flush_soft();
}
void gfx_layer_fork(uint8_t *old_ram)
{
    if (!gfx_layer_on())
        return;
    /* (layer 1's state is the race shown until now: taken here, before the cut gives the new race's) */
    layer_cmd(1, AUR_LAYER_FORK, old_ram);
    layer_cmd(0, 0, old_ram);
    s_lay_forked &= ~2u;
}
/* a race that had a live fade is freed: the copies Aurora kept at its keys through the fade go (GXAurora.h
 * GX_AURORA_LAYER_DROP), before its memory is another race's */
/* the shown race's drop-shadow pictures drawn in its next frames are not waited for (GXAurora.h
 * GX_AURORA_LAYER_NO_COPY_WAIT), in the stream where its bytes stand now (as a layer: gfx_layer_send) */
void gfx_copy_waits_off(void)
{
    if (!gfx_layer_on() || gfx_background)
        return;
    struct lay_pend *t = lay_tail();
    if (!t) {
        t = &s_lay_q[(s_lay_qh + s_lay_qn++) % LAY_PEND_MOST];
        *t = (struct lay_pend){0, 0, s_fifo_written + s_gathered, 0, 0, 0, 0, s_ev.seq};
    }
    t->nowait = 1;
    ev_run();
}
void gfx_layer_drop(uint8_t *ram)
{
    if (gfx_layer_on())
        layer_cmd(0, AUR_LAYER_DROP, ram);
}
void gfx_layer_forget(int layer)
{
    if (layer < 1 || layer >= GFX_LAYERS)
        return;
    for (unsigned k = 0; k < s_lay_qn; k++)
        if (s_lay_q[(s_lay_qh + k) % LAY_PEND_MOST].layer == layer)
            s_lay_q[(s_lay_qh + k) % LAY_PEND_MOST].layer = -1;   /* (its race's memory goes: not put in; a nowait word kept) */
    if (layer == 2) {
        free(s_lay_shadow.b);
        memset(&s_lay_shadow, 0, sizeof s_lay_shadow);
        s_lay_shadowed = 0;
    }
    struct lay *l = &s_lay[layer];
    for (int k = 0; k < 2; k++)
        free(l->b[k]), free(s_lay_gv[layer][k].b);
    memset(l, 0, sizeof *l);
    memset(s_lay_gv[layer], 0, sizeof s_lay_gv[layer]);
    s_lay_forked |= 1u << layer;
}
/* (render1-vk163) the cut to a race behind (app_races.c): the given packets of its frame being filled go into the shown stream
 * now, before the rest of that frame, which its GP side reads into the shown stream from the cut (above, s_lay_gv) */
void gfx_layer_hand_over(int layer)
{
    if (layer < 1 || layer >= GFX_LAYERS || gfx_background)
        return;
    __typeof__(&s_lay_gv[0][0]) g = &s_lay_gv[layer][s_lay[layer].cur];
    if (!g->n)
        return;
    const unsigned packets = g->k;
    out_put(g->b, g->n);   /* (the same wire bytes as in the layer's frame: the stream reads each as its host command) */
    static unsigned said;
    if (said++ < 8)
        fprintf(stderr, "gfx: (render1-vk163) the cut to the race behind: its frame being filled (layer %d frame %llu) handed over its "
                "given packets first: %u (%zu bytes)\n", layer, (unsigned long long)s_lay[layer].frames + 1u, packets, g->n);
    g->n = 0, g->k = 0;
}
uint64_t gfx_layer_frames(int layer) { return layer >= 1 && layer < GFX_LAYERS ? s_lay[layer].frames : 0; }
uint64_t gfx_layer_laid(int layer) { return layer >= 1 && layer < GFX_LAYERS ? __atomic_load_n(&s_lay[layer].laid, __ATOMIC_ACQUIRE) : 0; }
int gfx_layer_drawn(int layer) { return layer >= 1 && layer < GFX_LAYERS && s_lay[layer].frames && s_lay[layer].whole_draws; }
/* a layer's sends (gfx_layer_send): how many, and how many sent the same whole frame again (no newer one had come) */
void gfx_layer_sends(int layer, uint64_t *sent, uint64_t *again)
{
    *sent = *again = 0;
    if (layer >= 1 && layer < GFX_LAYERS)
        *sent = s_lay[layer].sent, *again = s_lay[layer].sent_again;
}
/* views (GXAurora.h layers 3 ..): an Aurora that takes them */
int gfx_view_layers_on(void)
{
#ifndef AURORA_FEATURE_VIEW_LAYERS
#define AURORA_FEATURE_VIEW_LAYERS 33554432u
#endif
    return gfx_layer_on() && ((gfx_aurora_features() & AURORA_FEATURE_VIEW_LAYERS) != 0 || layers_without_aurora());
}

enum { AUR_PREPARE_TEXTURE = 0x0090 };   /* (GXAurora.h GX_AURORA_PREPARE_TEXTURE) */
/* AURORA_FEATURE_PREPARE_TEXTURE; GFX_NEXT_TEXTURES=0: off (the textures made at their first draws, for comparisons) */
int gfx_next_textures_on(void)
{
    static int off = -1;
    if (off < 0) {
        const char *e = getenv("GFX_NEXT_TEXTURES");
        off = e && e[0] == '0';
    }
    return !off && (gfx_aurora_features() & 512u) != 0;
}

void gfx_next_textures_go(uint8_t *ram)
{
    s_next_ram = gfx_next_textures_on() ? ram : 0;
    s_next_sent = 0, s_next_bytes = 0, s_next_said = 0;
}

int gfx_next_textures_step(uint32_t budget_bytes)
{
    if (!s_next_ram || gfx_background)
        return 1;
    uint32_t spent = 0;
    while (s_next_sent < s_next_n && (spent == 0 || spent < budget_bytes)) {
        const next_tex *t = &s_next[s_next_sent++];
        const uint32_t phys = (t->image3 & 0x1FFFFFu) << 5, bytes = tex_bytes(t);
        if (phys >= RAM_SIZE || bytes > RAM_SIZE - phys)
            continue;
        uint8_t c[23];
        c[0] = AUR_OP, put_be16(c + 1, AUR_PREPARE_TEXTURE);
        put_be32(c + 3, t->mode0), put_be32(c + 7, t->mode1), put_be32(c + 11, t->image0), put_be32(c + 15, t->image3);
        put_be32(c + 19, bytes);
        out_put(c, sizeof c);
        out_put(s_next_ram + phys, bytes);
        spent += bytes, s_next_bytes += bytes;
    }
    if (s_next_sent < s_next_n)
        return 0;
    if (!s_next_said++)
        fprintf(stderr, "gfx: the next race's textures made ahead: %u (%.1f MB), sent over its gate's frames\n", s_next_n,
                (double)s_next_bytes / 1e6);
    return 1;
}

/* A stream recorded elsewhere (a recomp dump's FIFO: tools/gxstream.py frame), read by the command processor as if
 * from the GP FIFO: the same cuts and marks, the same sinks */
/* bytes the host gives the command processor itself (gfx.c display_state: the display state at the start, 30 bytes):
 * written as well as read, so the race's read and written counts stay even (a layer's place by them: gfx_layer_send) */
void gfx_dev_feed(const uint8_t *p, unsigned n)
{
    s_fifo_written += n;
    gpu_read(p, n);
}

/* ---- the write-gather pipe and the PI's FIFO ---- */

/* The CPU FIFO's bytes written since it was set or last read ahead (gfx_fifo_catch_up), unlinked: the check that a
 * frame's commands fit the game's FIFO. A frame past its size laps its own unread start: the GPU reads a cut stream,
 * the frame's draw-done is lost and the game's GPU watchdog (fn_8006FDEC) resets it (the Garage's machine switch,
 * 2026-11-15: the menu's draws in the FIFO, 790,080 bytes against 786,432). Said once a program, near and over. */
/* s_fifo_wp, s_fifo_unread: s_gi */
static void fifo_check(uint32_t wp_reg, uint32_t base, uint32_t end)
{
    static int said_near, said_over;
    if (wp_reg != s_fifo_wp)
        s_fifo_unread = 0;                    /* the FIFO set anew (GXSetCPUFifo: the frame's other one) */
    s_fifo_unread += 32;
    const uint64_t size = (uint64_t)(end - base) + 32u;
    if (end <= base || (cp_r(1) & 0x10u))
        return;                               /* linked: the GPU reads it as written */
    if (!said_near && s_fifo_unread * 10u >= size * 9u)
        said_near = 1, fprintf(stderr, "gfx: a frame's commands came within 10%% of the game's FIFO (%llu of %llu bytes, "
                                       "copy %llu)\n", (unsigned long long)s_fifo_unread, (unsigned long long)size,
                                       (unsigned long long)gfx_dev_counts.xfb_copies);
    if (!said_over && s_fifo_unread > size)
        said_over = 1, fprintf(stderr, "gfx: a frame's commands lapped the game's FIFO (over %llu bytes, copy %llu): the GPU "
                                       "reads a cut frame and its draw-done is lost\n", (unsigned long long)size,
                                       (unsigned long long)gfx_dev_counts.xfb_copies);
}
/* the CPU FIFO read by the GPU up to its write pointer, ahead of its hand-off (gfx_frame.c gfx_fifo_catch_up): one
 * burst, counted read as gfx_gpu_run counts it (a burst written and a burst read are high refresh's same place:
 * gfx_internal.h), and then all of it */
void gfx_dev_read_ahead(const uint8_t *p)
{
    gfx_dev_counts.gp_bursts++;
    if (gfx_background)
        s_bg_unread -= s_bg_unread > 0;
    else
        gfx_shown_read++;
    gpu_read(p, 32);
}
/* ... `blocks` bursts in a row at once, read as one run: the counts as the bursts' one at a time, and the bursts read
 * as a copy's place says it (gfx_aurora.c bursts_read: the burst that holds the copy's last byte counted) where the run
 * holds a copy */
void gfx_dev_read_ahead_run(const uint8_t *p, unsigned blocks)
{
    if (!blocks)
        return;
    gfx_dev_counts.gp_bursts += blocks;
    if (gfx_background) {
        s_bg_unread = s_bg_unread > blocks ? s_bg_unread - blocks : 0;
        gpu_read(p, 32u * blocks);
        return;
    }
    s_run_on = 1, s_run_added = 0, s_run_r0 = s_fifo_read, s_run_n = 32u * blocks;
    gpu_read(p, 32u * blocks);
    s_run_on = 0;
    gfx_shown_read += blocks - s_run_added;
}
void gfx_dev_read_ahead_done(void) { s_fifo_unread = 0; }

/* Our drawing (the menu's, gfx_frame.c's overlay hook) straight to the command processor, never into the game's FIFO:
 * the game's memory holds none of it and its FIFO's room is the game's alone. Turned on only once the GPU has read
 * every command the game wrote before (gfx_fifo_catch_up), so the order is the same: the bytes waiting in the pipe go
 * first, then each burst is read as it is written, as linked. The PI's write pointer stays where the game left it. */
/* s_direct: s_gi */
void gfx_dev_direct(int on)
{
    on = on != 0;
    if (on == s_direct)
        return;
    read_gathered();   /* (a part burst: the game's before ours, ours before the game's after; written and read stay even) */
    s_direct = on;
}

/* gfx.h: the tap on only while our drawing is read as it is written (the bytes waiting in the pipe read first, as
 * gfx_shown_fog), so the span's draws are told inside it; _end reads the span's last bytes the same way */
static void tap_flush(void) { read_gathered(); }
int gfx_vertex_tap_begin(void (*fn)(void *user, const float at[3]), void *user)
{
    if (!fn || s_tap.fn || !s_direct || gfx_background || sim_on_worker)
        return 0;
    tap_flush();
    memset(&s_tap, 0, sizeof s_tap);
    /* (render1-vk46) the tap frames the direct bytes for itself from here (tap_read): the command processor's vertex state and
     * matrix index as the SDK holds them now (GXData; its dirty state is sent before the draws it sizes, which the tap reads) */
    s_cp.have = 0, s_cp.skip = 0;
    const uint32_t gx = gxd();
    if (gxd_ok(gx)) {
        uint32_t v[EV_VSTATE];
        gxd_vstate(gx, v);
        vstate_set(v);
        s_cp.mtx_a = sim_ld32(ppc_mem_bias + gx + 0x80u);   /* (matIdxA, the CP's 0x30) */
    }
    s_tap.fn = fn, s_tap.user = user;
    return 1;
}
void gfx_vertex_tap_prims(void (*prim)(void *user, unsigned op, unsigned count))
{
    if (s_tap.fn)
        s_tap.prim = prim;
}
void gfx_vertex_tap_end(gfx_vertex_tap_stats *st)
{
    if (!s_tap.fn)
        return;
    tap_flush();
    if (st)
        *st = s_tap.st;
    s_tap.fn = 0;
}
/* (render1-vk92) A BAKED MESH's DRAW IS TOLD FROM ITS ROW. Stage 1's cut (what-made-it-run.md 10.H): fn_800789D8 records a row and
 * returns, so a baked model's lists never reach the FIFO and the tap, which read them at their call, heard nothing of them (the
 * Garage's grid fit fell back to its models' spheres for all 41 machines: the icon grids at half size; the emblem station's
 * "from this face" met no face). What reads the drawing reads the draw's record: gfx_fzr_geom.c's row hands its mesh here while
 * a tap is on, and the lists are read as fn_800789D8 called them: from +0x60 by the mesh's +0x13 bits (1, 2: the two lists,
 * their sizes at +0x28; 4 / 8: the stitched pair behind a 0x20-byte header, its sizes at +8, its bones at +0), every attribute
 * of the descriptor's bits (+0x1C) direct, the positions float or s16 with 13 fraction bits by the model's attr 1 (fn_80070100's
 * formats: lib/fzr/gma.cpp), a 16-bit model's normal three s16 or three s8 as the lists' own bytes say (lib/fzr/geom.cpp
 * parse). A vertex is placed by matrix 0, or by the slot its matrix index names (index / 3: 1..8 the stitched bones, the mesh's
 * or the pair's bone bytes, else the model's +0x28, into the palette: lib/fzr/models_draw.cpp bones_of). */
int gfx_vertex_tap_on(void) { return s_tap.fn != 0; }
static unsigned row_stride(uint32_t va, int wide, int nrm16, unsigned *pos)
{
    unsigned at = 0;
    for (unsigned b = 0; b <= 8; b++)
        at += (va >> b) & 1u;
    *pos = at;
    if (!((va >> 9) & 1u))
        return 0;
    at += wide ? 6u : 12u;
    const unsigned nbt = (va >> 25) & 1u;
    if (((va >> 10) & 1u) || nbt)
        at += (wide ? (nrm16 ? 6u : 3u) : 12u) * (nbt ? 3u : 1u);
    for (unsigned b = 11; b <= 12; b++)
        at += ((va >> b) & 1u) * 4u;
    for (unsigned b = 13; b <= 20; b++)
        at += ((va >> b) & 1u) * (wide ? 4u : 8u);
    return at;
}
/* a list's draws: told (tell), or only checked to come out even */
static int row_list(const uint8_t *d, uint32_t size, unsigned stride, unsigned pos, int idx, int wide, float m[9][12], int tell)
{
    for (uint32_t i = 0; i < size;) {
        const uint8_t op = d[i++];
        if (op == 0)
            continue;
        if (op < 0x80 || op >= 0xC0 || size - i < 2)
            return 0;
        const unsigned n = (unsigned)d[i] << 8 | d[i + 1];
        i += 2;
        if ((uint64_t)n * stride > size - i)
            return 0;
        if (tell) {
            if (s_tap.prim)
                s_tap.prim(s_tap.user, op & 0xF8u, n);
            for (unsigned k = 0; k < n; k++) {
                const uint8_t *v = d + i + k * stride, *c = v + pos;
                const unsigned slot = idx ? v[0] / 3u : 0u;
                if (slot >= 9u) {
                    s_tap.st.unread++;
                    continue;
                }
                float p[3];
                for (int j = 0; j < 3; j++) {
                    if (wide)
                        p[j] = (float)(int16_t)(c[2 * j] << 8 | c[2 * j + 1]) * (1.0f / 8192.0f);
                    else {
                        const uint32_t w = be32(c + 4 * j);
                        memcpy(&p[j], &w, 4);
                    }
                }
                const float *x = m[slot];
                const float at[3] = {x[0] * p[0] + x[1] * p[1] + x[2] * p[2] + x[3], x[4] * p[0] + x[5] * p[1] + x[6] * p[2] + x[7],
                                     x[8] * p[0] + x[9] * p[1] + x[10] * p[2] + x[11]};
                s_tap.fn(s_tap.user, at);
            }
            s_tap.st.draws++, s_tap.st.vertices += n;
        }
        i += n * stride;
    }
    return 1;
}
void gfx_vertex_tap_row(const uint8_t *model, const uint8_t *mesh, const float m0[12], const void *pal, unsigned pal_n)
{
    if (!s_tap.fn)
        return;
    const uint32_t ma = be32(model + 4), va = be32(mesh + 0x1C);
    const int wide = (ma & 1u) != 0, stitched = (ma & 4u) != 0;
    const uint8_t which = mesh[0x13];
    struct { const uint8_t *at; uint32_t size; const uint8_t *bones; } l[4];
    unsigned n = 0;
    const uint8_t *p = mesh + 0x60;
    for (unsigned d = 0; d < 2; d++)
        if ((which >> d) & 1u) {
            l[n].at = p, l[n].size = be32(mesh + 0x28 + 4 * d), l[n].bones = mesh + 0x20, p += l[n].size, n++;
        }
    if (which & 12u) {
        const uint8_t *x = p;
        p += 0x20;
        for (unsigned d = 0; d < 2; d++)
            l[n].at = p, l[n].size = be32(x + 8 + 4 * d), l[n].bones = x, p += l[n].size, n++;
    }
    for (unsigned d = 0; d < n; d++)
        if (l[d].size > 0x1000000u) {
            s_tap.st.unread++;
            return;
        }
    unsigned pos = 0, stride = 0;
    for (int t = 0; t < (wide ? 2 : 1) && !stride; t++) {
        stride = row_stride(va, wide, t == 0, &pos);
        for (unsigned d = 0; d < n && stride; d++)
            if (!row_list(l[d].at, l[d].size, stride, pos, 0, wide, 0, 0))
                stride = 0;
    }
    if (!stride) {
        s_tap.st.unread++;
        return;
    }
    for (unsigned d = 0; d < n; d++) {
        float m[9][12];
        for (unsigned s = 0; s < 9; s++) {
            memcpy(m[s], m0, 48);
            if (s == 0 || !stitched)
                continue;
            uint8_t b = l[d].bones[s - 1];
            if (b == 0xFF)
                b = model[0x28 + s - 1];
            if (b != 0xFF && b < pal_n)
                memcpy(m[s], (const uint8_t *)pal + 48u * b, 48);
        }
        row_list(l[d].at, l[d].size, stride, pos, (va & 1u) != 0, wide, m, 1);
    }
}

static void burst(void)
{
    s_gathered = 0;
    s_fifo_written += 32;
    gfx_dev_counts.bursts++;
    if (s_direct) {                           /* ours: read at once, written nowhere */
        if (!gfx_background)   /* (never written by another thread's race: a view's runner, DESIGN.md piece B) */
            gfx_shown_written++, gfx_shown_read++;
        gpu_read(s_gather, 32);
        return;
    }
    /* (a read-modify-write of the shown stream's counts only by the shown race's thread: a view's runner adding 0 to
     * them lost the game thread's adds, high refresh's requests then named places before their frames: 60 pictures a
     * second with a tile on its runner) */
    if (!gfx_background)
        gfx_shown_written++;
    const uint32_t wp_reg = pi_r(0x14);
    uint32_t wp = wp_reg & 0x03FFFFE0u, wrap = wp_reg & 0x04000000u;
    /* the PI's end register holds the FIFO's top (base + size - 4, GXInitFifoBase), its block base + size - 32: the
     * burst at that block is written and the pointer then wraps (Dolphin's GPFifo: `== end ? base : += 32`), as the
     * command processor reads it (gfx_gpu_run). Wrapping one block early left the CP a stale block at each wrap: a
     * command cut, the draw-done lost, the frame's GPU-late reset after ~8 frames. */
    const uint32_t base = pi_r(0x0C) & 0x03FFFFE0u, end = pi_r(0x10) & 0x03FFFFE0u;
    if (wp + 32 > RAM_SIZE) {
        sim_os_say("gfx: the PI's FIFO write pointer is outside main memory");
        sim_missing("gfx_dev: a write-gather burst with nowhere to go");
    }
    if (!(cp_r(1) & 0x10u) && end > base && wp_reg == s_fifo_wp && s_fifo_unread + 32u > (uint64_t)(end - base) + 32u) {
        /* (render1-b5m3, P1b: THE LAP GUARD) this burst would write over bytes the GPU has not read (their marks never read: the
         * packets lost, the frame cut, its draw-done lost): the GPU reads the FIFO so far first, as the console's CPU waits at its
         * FIFO's high mark; the same reading as the overlay's catch-up (gfx_frame.c gfx_fifo_lap_guard). Only where a lap would come */
        (void)gfx_fifo_lap_guard(0x80000000u | wp, base, s_fifo_unread);
    }
    if (!(cp_r(1) & 0x10u) && end > base && wp_reg == s_fifo_wp && s_fifo_unread + 32u > (uint64_t)(end - base) + 32u)
        gfx_fzr_packet_drop_site(0);   /* (a lap: this burst writes over unread bytes) */
    memcpy(ppc_mem_bias + 0x80000000u + wp, s_gather, 32);
    fifo_check(wp_reg, base, end);
    if (wp == end && end > base)
        wp = base, wrap = 0x04000000u;
    else
        wp += 32;
    pi_w(0x14, wp | wrap);
    s_fifo_wp = wp | wrap;
    if (cp_r(1) & 0x10u) {                    /* CP_CR GP link: the GPU reads what the CPU writes */
        cp_w(26, (uint16_t)wp), cp_w(27, (uint16_t)(wp >> 16));   /* CP_FIFO_WRITE_POINTER */
        cp_w(28, (uint16_t)wp), cp_w(29, (uint16_t)(wp >> 16));   /* CP_FIFO_READ_POINTER: all read */
        cp_w(24, 0), cp_w(25, 0);                                 /* CP_FIFO_RW_DISTANCE */
        if (!gfx_background)
            gfx_shown_read++;
        gpu_read(s_gather, 32);
    } else {
        gfx_dev_counts.unlinked_bursts++;   /* not linked: the GP FIFO's reads are gfx_gpu_run's */
        if (gfx_background)
            s_bg_unread++;
    }
}

static uint32_t cp32(unsigned lo) { return ((uint32_t)cp_r(lo + 1) << 16 | cp_r(lo)) & 0x03FFFFFFu; }

/* The command processor, not linked (the game's FIFOs, one per frame: fn_8006FD1C hands the frame's FIFO to the GP
 * with GXSetGPFifo): with reads enabled (CP_CR bit 0) it reads 32 bytes at its read pointer while that is not its
 * write pointer, wrapping from its end (32-byte aligned: the last block) to its base, as Dolphin's command processor.
 * Run where the console's GPU would have run meanwhile, outside the CPU's critical sections: when interrupts come
 * back on (OSRestoreInterrupts), when the CPU reads the time (its waits), and at the drawing's start and end. */
void gfx_gpu_run(void)
{
    static __thread int running;   /* (each thread's race: a view's runner reads its own FIFO) */
    if (sim_on_worker || running || !(cp_r(1) & 1u) || (cp_r(1) & 0x10u))
        return;
    running = 1;
    const uint32_t base = cp32(16) & ~31u, end = cp32(18) & ~31u;
    uint32_t rp = cp32(28) & ~31u;
    const uint32_t wp = cp32(26) & ~31u;
    unsigned guard = 0;
    const uint64_t stg_t = rp != wp && !gfx_background && stg_on() ? rt_now() : 0;   /* (nogxT: the whole reading, a clock a call) */
    const uint32_t stg_rp = rp;
    while (rp != wp) {
        if (rp + 32 > RAM_SIZE || ++guard > RAM_SIZE / 32) {
            sim_os_say("gfx: the CP's read pointer left main memory or never met its write pointer");
            sim_missing("gfx_gpu_run: a GP FIFO the GPU cannot read");
        }
        uint8_t block[32];
        memcpy(block, ppc_mem_bias + 0x80000000u + rp, 32);
        rp = rp == end ? base : rp + 32;
        cp_w(28, (uint16_t)rp), cp_w(29, (uint16_t)(rp >> 16));
        gfx_dev_counts.gp_bursts++;
        if (gfx_background)
            s_bg_unread--;
        else
            gfx_shown_read++;
        gpu_read(block, 32);
    }
    cp_w(24, 0), cp_w(25, 0);                 /* CP_FIFO_RW_DISTANCE: all read */
    if (stg_t)
        s_stg_c[STG_READ] += rt_now() - stg_t, s_stg_n[STG_READ]++, s_stg_b[STG_READ] += (wp - stg_rp) & 0x3FFFFFFu;
    running = 0;
}

static int s_debug = -1;
static int debug_level(void)
{
    if (s_debug < 0) {
        const char *e = getenv("GFX_DEV_DEBUG");
        s_debug = e ? atoi(e) : 0;
    }
    return s_debug;
}

/* The rollback worker's steps (sim_on_worker, app_worker.cpp): a step run again sends its bytes again (a projection
 * set twice), which nothing of the race reads back; the game's own run of it sent them already. Dropped and counted, as
 * the recomp's worker drops its per-thread pipe's bytes (port/moderngekko rollback_worker.cpp PipeDrop). */
__thread uint64_t gfx_worker_dropped;
/* The per-byte route (and its debug lines, GFX_DEV_DEBUG): taken when the debug level is not 0 (or not read yet) and for
 * a word that crosses a burst. The plain route (gfx_wg_put16/32 below) stores a whole word into the pipe at once: the
 * same bytes in the same order, one check of the worker and the debug level a word instead of one a byte (the cost map
 * of 2026-11-17: the per-byte calls were about 1.7 ms of a 6.2 ms menu frame). */
static inline __attribute__((always_inline)) void wg_put8_slow(uint32_t v)
{
    if (__builtin_expect(debug_level() >= 2, 0) && (uint8_t)v == 0x40)   /* who writes display-list calls */
        fprintf(stderr, "gfx_dev: byte 0x40 from %p at PI wp %08x\n", __builtin_return_address(0), pi_r(0x14));
    s_gather[s_gathered++] = (uint8_t)v;
    if (s_gathered == 32)
        burst();
}
void gfx_wg_put8(uint32_t v)
{
    if (__builtin_expect(sim_on_worker, 0)) {
        gfx_worker_dropped++;
        return;
    }
    if (__builtin_expect(s_gi.vcap, 0))
        gfx_vcap_put(v, 1);
    if (__builtin_expect(s_debug != 0, 0)) {
        wg_put8_slow(v);
        return;
    }
    s_gather[s_gathered++] = (uint8_t)v;
    if (s_gathered == 32)
        burst();
}
void gfx_wg_put16(uint32_t v)
{
    if (__builtin_expect(sim_on_worker, 0)) {
        gfx_worker_dropped += 2;
        return;
    }
    if (__builtin_expect(s_gi.vcap, 0))
        gfx_vcap_put(v, 2);
    const unsigned g = s_gathered;
    if (__builtin_expect(s_debug == 0 && g <= 30, 1)) {
        const uint16_t be = __builtin_bswap16((uint16_t)v);
        memcpy(s_gather + g, &be, 2);
        if ((s_gathered = g + 2) == 32)
            burst();
        return;
    }
    wg_put8_slow((v >> 8) & 0xFFu);
    wg_put8_slow(v & 0xFFu);
}
void gfx_wg_put32(uint32_t v)
{
    if (__builtin_expect(sim_on_worker, 0)) {   /* (dropped as gfx_wg_put8 drops them, with no read of the program's own) */
        gfx_worker_dropped += 4;
        return;
    }
    if (__builtin_expect(s_gi.vcap, 0))
        gfx_vcap_put(v, 4);
    const unsigned g = s_gathered;
    if (__builtin_expect(s_debug == 0 && g <= 28, 1)) {
        const uint32_t be = __builtin_bswap32(v);
        memcpy(s_gather + g, &be, 4);
        if ((s_gathered = g + 4) == 32)
            burst();
        return;
    }
    if (__builtin_expect(debug_level() >= 1, 0) && (v >> 24) == 0x45u)
        fprintf(stderr, "gfx_dev: draw-done command %08x from %p at PI wp %08x (+%u)\n", v, __builtin_return_address(0),
                pi_r(0x14), s_gathered);
    wg_put8_slow(v >> 24);
    wg_put8_slow((v >> 16) & 0xFFu);
    wg_put8_slow((v >> 8) & 0xFFu);
    wg_put8_slow(v & 0xFFu);
}

unsigned gfx_wg_pending(void) { return s_gathered; }
/* (render1 step 5, gfx_fzr_imm.c "THE VERTEX COPY") the copy armed or not, for this race's pipe */
void gfx_vcap_set(int on) { s_gi.vcap = on != 0; }

/* ---- the host's own drawing data by host address (gfx.h) ---- */
/* (render1-vk46) a host list's call is an event at its place (no FIFO bytes): read there as a list in main memory is, under the
 * SDK's vertex state now (menu_gx_list sends the dirty state first) */
void gfx_host_list(const void *list, uint32_t size)
{
    if (sim_on_worker)
        return;
    const uint32_t gx = gxd();
    uint32_t *v = ev_push(EV_HOST_LIST, ev_here(), 0, size, (uint64_t)(uintptr_t)list, EV_VSTATE);
    if (gxd_ok(gx))
        gxd_vstate(gx, v);
    else
        memset(v, 0, 4u * EV_VSTATE);
    gfx_fzr_list_call((const uint8_t *)list, (uint64_t)(uintptr_t)list, size, 1);   /* (render1-vk116: its kit and its row) */
}
/* (render1-vk46: its GX_AURORA_LOAD_TEXOBJ no longer goes into the pipe: nobody read it; render1-vk102: the immediate row names it) */
void gfx_host_texture(uint32_t map, const void *texels, uint32_t w, uint32_t h, uint32_t gx_format, uint32_t id,
                      uint32_t version)
{
    gfx_fzr_imm_host_texture(map, texels, w, h, gx_format, id, version);
}
void gfx_host_copy_key(uint32_t physical, const void *key)
{
    const uint64_t k = (uint64_t)(uintptr_t)key;
    uint8_t c[15] = {0x50, 0x00, 0x78};
    put_be32(c + 3, physical), put_be32(c + 7, (uint32_t)(k >> 32)), put_be32(c + 11, (uint32_t)k);
    gfx_fzr_host(c, sizeof c, 0, 0);   /* (render1-s10e (a)(i): a packet; render1-vk46: no FIFO copy) */
}
void gfx_host_forget_copy(const void *key)
{
    const uint64_t k = (uint64_t)(uintptr_t)key;
    uint8_t c[11] = {0x50, 0x00, 0x34};
    put_be32(c + 3, (uint32_t)(k >> 32)), put_be32(c + 7, (uint32_t)k);
    gfx_fzr_host(c, sizeof c, 0, 0);
}
int gfx_host_copies(void) { return (gfx_aurora_features() & AURORA_FEATURE_HOST_COPIES) != 0; }

/* At a start from a recomp dump: the draw-done the frame before the dump asked for (fn_8006FD1C's GXSetDrawDone, in
 * the recomp's FIFO before the dump) has been met by the recomp's GPU by the time the game waits for it; its finish
 * interrupt comes now, before the first native frame. The SDK's handler marks the draw done and calls the game's
 * callback (fn_800700F4 sets the frame's flag), as when the GPU reaches it. */
void gfx_dev_finish_outstanding(void)
{
    finish_interrupt();
    gfx_dev_counts.draw_done--;              /* not one of this program's own */
}

/* GFX_DEV_DEBUG=1: the FIFO registers after each half of a frame (stderr); 2: also who writes each byte 0x40 (a
 * display list's call, mostly) */
void gfx_dev_debug(const char *where)
{
    if (debug_level() < 1)
        return;
    fprintf(stderr, "gfx_dev %s: CP_CR %04x base %08x end %08x wp %08x rp %08x | PI base %08x end %08x wp %08x | "
            "PE %04x | bursts %llu gp %llu draws %llu\n", where, cp_r(1), cp32(16), cp32(18), cp32(26), cp32(28),
            pi_r(0x0C), pi_r(0x10), pi_r(0x14), pe_r(5), (unsigned long long)gfx_dev_counts.bursts,
            (unsigned long long)gfx_dev_counts.gp_bursts, (unsigned long long)gfx_dev_counts.draws);
}

int gfx_dev_open(void)
{
    if (s_lay_debug < 0)
        s_lay_debug = getenv("GFX_LAYER_DEBUG") != NULL;
    extern void (*sim_gx_row)(uint32_t what, uint32_t a, uint32_t b);   /* sim_rules_roundtrip.c (render1-vk46) */
    sim_gx_row = gx_row;
    if (sim_os_commit(ppc_mem_bias + CP, DEV_PAGES) != 0 || sim_os_commit(ppc_mem_bias + EFB_PEEK, EFB_PEEK_SIZE) != 0) {
        sim_os_say("gfx: cannot commit the device pages or the EFB peek window in the arena's window");
        return -1;
    }
    /* the write-gather pipe's page read-only: every store to it must be the pipe's (vsim_*, portable_devices.h); a
     * plain store faults where it is (the sim's fault report gives its pc), not lost in memory */
    if (sim_os_read_only(ppc_mem_bias + 0xCC008000u, 0x1000) != 0) {
        sim_os_say("gfx: cannot make the write-gather pipe's page read-only");
        return -1;
    }
    return 0;
}

/* The registers as the arena's snapshot cannot hold them (the recomp's devices are Dolphin's, not memory): the PI's
 * FIFO as the SDK's CPU FIFO object says it is, the CP's as its GP FIFO object says (the same object: linked), with
 * everything before the dump read (the recomp's GPU read it), the CP idle, no interrupt pending, the interrupts the
 * SDK enables at GXInit (PE finish and token) enabled. */
static uint32_t fifo_word(uint32_t fifo, unsigned off) { return sim_ld32(ppc_mem_bias + fifo + off) & 0x03FFFFFFu; }
void gfx_dev_reset(uint32_t cpu_fifo, uint32_t gp_fifo)
{
    memset(ppc_mem_bias + CP, 0, 0x8000u);                       /* the registers, up to the pipe's page */
    memset(ppc_mem_bias + 0xCC009000u, 0, DEV_PAGES - 0x9000u);
    if (ev_waiting() || s_gathered || (gfx_background && s_bg_unread)) {
        gfx_fzr_packet_drop_site(1);   /* (render1-b5m3: bytes never read: any mark among them is lost, gfx_fzr.c) */
        gfx_given_stream_broke();      /* (render1-vk143: a packet at a lost mark is never taken: what this stream gave may not
                                        * arrive, a new epoch; the owner's data at the menu: 4 texels "given and never received") */
    }
    memset(&s_cp, 0, sizeof s_cp);
    s_gathered = 0;
    ev_drop_all();                 /* (render1-vk46: their events never come: the console's GPU never reads those bytes) */
    s_fifo_read = s_fifo_written;  /* (and the places from here on are the read count's again) */
    if (gfx_background)
        s_bg_unread = 0;   /* (a background race's GXInit: a race dropped before its cut left its count) */
    if (gfx_background && !lay_kept(gfx_layer)) {   /* (the coming race's: a view's GXInit leaves them, DESIGN.md B) */
        s_next_n = 0, s_next_ram = 0;   /* (and its textures: this race's are found anew) */
        memset(s_next_slot, 0, sizeof s_next_slot);
    }
    pi_w(0x0C, fifo_word(cpu_fifo, 0));
    pi_w(0x10, fifo_word(cpu_fifo, 4));
    pi_w(0x14, fifo_word(cpu_fifo, 24) & ~31u);
    const uint32_t gb = fifo_word(gp_fifo, 0), gt = fifo_word(gp_fifo, 4), gw = fifo_word(gp_fifo, 24) & ~31u;
    cp_w(0, 0x000Cu);                         /* CP_SR: read idle, command idle */
    cp_w(1, cpu_fifo == gp_fifo ? 0x0011u : 0x0001u);   /* CP_CR: read enable, GP link */
    cp_w(16, (uint16_t)gb), cp_w(17, (uint16_t)(gb >> 16));
    cp_w(18, (uint16_t)gt), cp_w(19, (uint16_t)(gt >> 16));
    cp_w(26, (uint16_t)gw), cp_w(27, (uint16_t)(gw >> 16));
    cp_w(28, (uint16_t)gw), cp_w(29, (uint16_t)(gw >> 16));
    pe_w(5, 0x0003u);                         /* PE_INTRPT_STATUS: token and finish interrupts enabled */
}
