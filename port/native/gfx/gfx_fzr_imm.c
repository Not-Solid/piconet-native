/* gfx_fzr_imm.c: (render1-vk102, STAGE 2 rule 1: agent_docs/render1/what-made-it-run.md 10.J) THE IMMEDIATE DRAWS AS ROWS, the
 * game thread's capture. At EVERY GXBegin (the SDK's fn_8003462C: the row imm_begin of rule-sites-2d.tsv, after the SDK's dirty
 * flush and flush primitive, right before GXBegin's three bytes; sim_rules_2d.c calls the hook below) outside a display list being
 * built, on the race shown (or a layer race: gfx_fzr_geom.c rows_here), ONE ROW is opened in the race's RUN (gfx_fzr_geom.c "THE
 * MODELS' RECORDS": the same run the baked models' rows ride in, so model rows and immediate rows share runs and the game's order
 * holds by construction, 10.J rule 8): its tag and the draw command, then room for its vertices, which THE VERTEX COPY writes into
 * the run as the game puts them (as the game wrote them: big-endian, laid out by the vertex format in force). A GXBegin with no
 * vertices writes nothing. The row is closed (its kind written) at its last vertex byte; one broken off (another put across its
 * end, a packet inside its vertices: the run flushed) stays kind 0 and every reader steps over it (counted here).
 * Nothing of the command stream is read; game memory is only read: a race's bytes cannot change.
 * THE VERTEX COPY: armed at the GXBegin, the puts of the write-gather pipe (gfx_dev.c gfx_wg_put8 / 16 / 32: every byte the game
 * sends) are copied while armed: the draw command's three bytes (checked: the GXBegin's primitive and count), then count x stride
 * bytes (the stride from the SDK's vertex layout in force, GXData's vcd and vat, at the GXBegin).
 * Deleted with the cut (render1-vk102): the IMM / IMM_VTX / IMM_CHECK packets, the capture's own buffer, the state IMM before
 * every part packet, the list call's IMM, the host block, the caller id, AURORA_PACKET_IMM_VERIFY.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim_image.h"
#include "sim_mem.h"
#include "sim_arena.h"
#include "sim_inst.h"
#include "gfx.h"
#include "gfx_internal.h"


extern void (*sim_fzr_pk_imm)(uint32_t prim, uint32_t fmt, uint32_t vertices, const void *at);   /* sim_rules_2d.c (the imm_begin row's body) */

enum { GXDATA = 0x500 };
static uint32_t be32_at(uint32_t a) { const uint8_t *p = SIM_PA(const uint8_t, a); return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* ---- THE VERTEX COPY, into the run ---- */
static SIM_INST struct vcap {
    uint8_t phase;     /* 0 off, 1 the draw command's 3 bytes, 2 the vertices */
    uint8_t head[3], headN, prim;
    uint16_t count;
    uint32_t left, n, at;   /* (at: the row's place in the run; its vertices' first byte at + VTX_AT) */
} s_vc;
/* rows opened, closed, not opened: inside a display list being built, empty (count 0), no room in the run; broken: the draw command
 * differs, a put across the last vertex byte or the run flushed inside the vertices; vertex bytes */
unsigned long long gfx_vcap_counts[8];
static uint32_t vtx_at;   /* (the vertices' offset in the row: gfx_fzr_geom.c's head) */

/* a vertex's bytes in the SDK's layout (render1-vk116: gfx_internal.h, the lists' kits read it too) (CP vcd lo / hi, the format's vat A / B / C): GX's attribute sizes */
uint32_t gfx_vtx_stride(const uint8_t *g, uint32_t fmt)
{
    const uint32_t lo = be32(g + 0x14), hi = be32(g + 0x18), a = be32(g + 0x1C + 4 * fmt), b = be32(g + 0x3C + 4 * fmt),
                   c = be32(g + 0x5C + 4 * fmt);
    static const uint8_t comp[8] = {1, 1, 2, 2, 4, 0, 0, 0}, col[8] = {2, 3, 4, 2, 3, 4, 0, 0};
    uint32_t n = 0;
    for (uint32_t i = 0; i < 9; i++)   /* PNMTXIDX, TEX0-7MTXIDX: a byte each when present */
        n += (lo >> i) & 1u;
    const uint32_t pos = (lo >> 9) & 3u, nrm = (lo >> 11) & 3u, c0 = (lo >> 13) & 3u, c1 = (lo >> 15) & 3u;
    if (pos)
        n += pos == 1 ? ((a & 1u) ? 3u : 2u) * comp[(a >> 1) & 7u] : pos - 1u;
    if (nrm) {
        const uint32_t nbt = (a >> 9) & 1u, n3 = (a >> 31) & 1u;
        n += nrm == 1 ? (nbt ? 9u : 3u) * comp[(a >> 10) & 7u] : (nrm - 1u) * (nbt && n3 ? 3u : 1u);
    }
    if (c0)
        n += c0 == 1 ? col[(a >> 14) & 7u] : c0 - 1u;
    if (c1)
        n += c1 == 1 ? col[(a >> 18) & 7u] : c1 - 1u;
    /* TEXn: count (1 or 2 components) and format bits by the vat word that holds them */
    const uint32_t tc[8] = {(a >> 21) & 1u, b & 1u, (b >> 9) & 1u, (b >> 18) & 1u, (b >> 27) & 1u, (c >> 5) & 1u, (c >> 14) & 1u,
                            (c >> 23) & 1u};
    const uint32_t tf[8] = {(a >> 22) & 7u, (b >> 1) & 7u, (b >> 10) & 7u, (b >> 19) & 7u, (b >> 28) & 7u, (c >> 6) & 7u,
                            (c >> 15) & 7u, (c >> 24) & 7u};
    for (uint32_t t = 0; t < 8; t++) {
        const uint32_t ty = (hi >> (2 * t)) & 3u;
        if (ty)
            n += ty == 1 ? (tc[t] ? 2u : 1u) * comp[tf[t]] : ty - 1u;
    }
    return n;
}
static void vcap_stop(void) { s_vc.phase = 0, gfx_vcap_set(0); }
static void vcap_broken(void) { gfx_vcap_counts[6]++, vcap_stop(); }
static void vcap_done(void)
{
    vcap_stop();
    gfx_fzr_imm_row_close(s_vc.at);
    gfx_vcap_counts[1]++, gfx_vcap_counts[7] += s_vc.n;
}
/* gfx_dev.c, every put while armed (before the value enters the pipe): `bytes` 1, 2 or 4 of `v`, big-endian */
/* (GFX_ROW_TSC=1, a measure: the rows' opening at a GXBegin, and the vertices' copy into the run; gfx_frame.c / app_main.c's split) */
unsigned long long gfx_imm_cyc, gfx_imm_vcyc;
void gfx_vcap_put(uint32_t v, unsigned bytes)
{
    if (__builtin_expect(s_vc.phase == 2 && bytes <= s_vc.left, 1)) {   /* (a vertex's value: the bytes as they go, into the run) */
        const unsigned long long v0 = gfx_pk_t0();
        uint8_t *q = gfx_fzr_run_base() + s_vc.at + vtx_at + s_vc.n;
        if (bytes == 4)
            q[0] = (uint8_t)(v >> 24), q[1] = (uint8_t)(v >> 16), q[2] = (uint8_t)(v >> 8), q[3] = (uint8_t)v;
        else if (bytes == 2)
            q[0] = (uint8_t)(v >> 8), q[1] = (uint8_t)v;
        else
            q[0] = (uint8_t)v;
        s_vc.n += bytes, s_vc.left -= bytes;
        if (s_vc.left == 0)
            vcap_done();
        GFX_PK_ADD(gfx_imm_vcyc, v0);
        return;
    }
    if (s_vc.phase != 1) {   /* (a put across the last vertex byte: not GXBegin's own writes) */
        vcap_broken();
        return;
    }
    for (unsigned i = 0; i < bytes; i++) {
        s_vc.head[s_vc.headN++] = (uint8_t)(v >> (8u * (bytes - 1u - i)));
        if (s_vc.headN < 3)
            continue;
        const uint32_t count = (uint32_t)s_vc.head[1] << 8 | s_vc.head[2];
        if (s_vc.head[0] != s_vc.prim || count != s_vc.count || i + 1 != bytes) {   /* (not GXBegin's own three bytes) */
            vcap_broken();
            return;
        }
        s_vc.phase = 2;
        if (s_vc.left == 0)
            vcap_done();
        return;
    }
}
/* gfx_fzr_geom.c, the run about to be flushed (put as a packet): a row still taking its vertices is broken off (kind 0 stays) */
void gfx_vcap_cut(void)
{
    if (s_vc.phase != 0)
        vcap_broken();
}

/* (render1-b5d) gfx_host_texture's words for a map, kept for the row's textures (10.J rule 5: a host texture by its id and version):
 * standing while the map's image 0 / 3 registers in our rows' shadow are the ones it was told under */
extern SIM_INST uint32_t sim_geom_bp[272];
static SIM_INST struct { uint64_t address; uint32_t w[7]; uint32_t image0, image3; int on; } s_ht[8];
static uint32_t map_reg(uint32_t m, uint32_t at) { return sim_geom_bp[(m < 4 ? 0x80u : 0xA0u) + at + (m & 3u)] & 0xFFFFFFu; }
void gfx_fzr_imm_host_texture(uint32_t map, const void *texels, uint32_t w, uint32_t h, uint32_t gx_format, uint32_t id, uint32_t version)
{
    if (map >= 8 || sim_on_worker)
        return;
    const uint32_t v[7] = {w, h, gx_format, 0, 0, id, version};   /* (gfx_host_texture sends no TLUT and no mips) */
    s_ht[map].address = (uint64_t)(uintptr_t)texels;
    memcpy(s_ht[map].w, v, sizeof v);
    s_ht[map].image0 = map_reg(map, 8), s_ht[map].image3 = map_reg(map, 0x14), s_ht[map].on = 1;
}
/* (render1-vk104, rule 5) a map's host texture words while it stands (1), for the row's TEX record (gfx_fzr_geom.c): w, h, format,
 * tlut, flags, id, version; its texels' address */
int gfx_fzr_imm_host_words(uint32_t m, uint32_t w[7])
{
    if (m >= 8 || !s_ht[m].on || s_ht[m].image0 != map_reg(m, 8) || s_ht[m].image3 != map_reg(m, 0x14))
        return 0;
    memcpy(w, s_ht[m].w, sizeof s_ht[m].w);
    return 1;
}
uint64_t gfx_fzr_imm_host_address(uint32_t m) { return m < 8 ? s_ht[m].address : 0; }
/* the maps whose host texture stands (bit m), for the row */
uint32_t gfx_fzr_imm_host_maps(void)
{
    uint32_t mask = 0;
    for (uint32_t m = 0; m < 8; m++)
        if (s_ht[m].on && s_ht[m].image0 == map_reg(m, 8) && s_ht[m].image3 == map_reg(m, 0x14))
            mask |= 1u << m;
    return mask;
}

/* THE ROW at a GXBegin: its tag (the game's), the command, room for its vertices; the copy armed */
static void pk_imm(uint32_t prim, uint32_t fmt, uint32_t vertices, const void *at)
{
    (void)at;
    if (sim_on_worker)
        return;   /* (a worker's puts are dropped before the copy sees them) */
    const unsigned long long t0 = gfx_pk_t0();
    if (s_vc.phase != 0)
        vcap_broken();   /* (a GXBegin inside another's vertices: never the SDK's) */
    const uint32_t gx = be32_at(0x801A7058u);
    if (gx < 0x80000000u || gx + GXDATA > 0x84000000u)
        return;
    const uint8_t *g = SIM_PA(const uint8_t, gx);
    if (g[0x4F0] != 0) {   /* (inside a display list being built: its bytes are read where it is called: not reproduced, 10.J) */
        gfx_vcap_counts[3]++;
        return;
    }
    if (vertices == 0) {   /* (a GXBegin with no vertices writes nothing) */
        gfx_vcap_counts[4]++;
        return;
    }
    const uint8_t cmd = (uint8_t)((prim & 0xF8u) | (fmt & 7u));
    const uint32_t bytes = gfx_vtx_stride(g, fmt & 7u) * vertices;
    const uint32_t row = gfx_fzr_imm_row_open(cmd, vertices, bytes, &vtx_at);
    if (row == UINT32_MAX) {
        gfx_vcap_counts[5]++;   /* (not on the race shown, or no room: nothing written) */
        return;
    }
    s_vc.prim = cmd, s_vc.count = (uint16_t)vertices, s_vc.left = bytes, s_vc.n = 0, s_vc.headN = 0, s_vc.at = row;
    s_vc.phase = 1;
    gfx_vcap_set(1);
    gfx_vcap_counts[0]++;
    GFX_PK_ADD(gfx_imm_cyc, t0);
}

/* gfx_aurora.c, when Aurora starts */
void gfx_fzr_imm_start(void)
{
    sim_fzr_pk_imm = gfx_fzr_packets_on() ? pk_imm : 0;
    gfx_pk_clock_start();   /* (render1-vk63: the counter's rate for the end's lines, one read) */
    const char *r = getenv("GFX_ROW_TSC");    /* (a measure: lane B's rows' own time, sim_rules_geom.c sim_b5_cyc; render1-vk63: and
                                               * the packets' own, gfx.h gfx_pk_timed) */
    if (r && r[0] == '1') {
        extern int sim_b5_tsc;
        gfx_pk_timed = 1, sim_b5_tsc = 1;
    }
}

/* the end's line (gfx_fzr.c gfx_pk_line) */
void gfx_imm_line(unsigned long long frames, double hz)
{
    { extern void gfx_list_line(void); gfx_list_line(); }   /* (render1-vk116: gfx_fzr_lists.c) */
    if (!frames || hz <= 0)
        return;
    fprintf(stderr, "gfx: (render1-vk102, stage 2) THE IMMEDIATE ROWS: opened %.1f a frame, closed %.1f (%.0f vertex bytes a frame); not "
            "opened: inside a display list being built %llu, empty %llu, not here / no room %llu; broken off %llu\n",
            (double)gfx_vcap_counts[0] / (double)frames, (double)gfx_vcap_counts[1] / (double)frames,
            (double)gfx_vcap_counts[7] / (double)frames, gfx_vcap_counts[3], gfx_vcap_counts[4], gfx_vcap_counts[5], gfx_vcap_counts[6]);
    {   /* (render1-vk105, rule 8) what closed the runs, a frame: the packet put while a run was open */
        extern uint32_t gfx_run_closers[48][2];
        extern unsigned long long gfx_run_passed;
        char t[1600];
        int n = 0;
        for (uint32_t i = 0; i < 48 && gfx_run_closers[i][1] && n < (int)sizeof t - 64; i++)
            n += snprintf(t + n, sizeof t - (size_t)n, "%s%08X %.2f", n ? ", " : "", gfx_run_closers[i][0], (double)gfx_run_closers[i][1] / (double)frames);
        fprintf(stderr, "gfx: (render1-vk105, rule 8) THE RUNS CLOSED BY (packet kind << 24 | a host command's sub-command << 8 | part << 4 | op: "
                "a frame): %s; put while a run was open and left it open (copy names, file set up) %.2f\n", n ? t : "none",
                (double)gfx_run_passed / (double)frames);
    }
    /* (render1-b5c) lane B's rows (sim_rules_geom.c's block, sim_rules_2d.c imm_begin): calls a frame, and with GFX_ROW_TSC=1 the
     * game thread's ms a frame of each */
    extern unsigned long long sim_b5_calls[10], sim_b5_cyc[10];
    extern int sim_b5_tsc;
    static const char *const k_row[10] = {"GXSetAlphaCompare", "GXSetTexCoordGen2 (texgen)", "GXSetTexCoordGen2 (post)",
                                         "GXSetChanCtrl fn_80035960", "GXSetTevColor fn_800371F8", "GXSetTevColorS10 fn_8003726C",
                                         "GXSetTevIndirect", "GXLoadTexObjPreLoaded fn_800361F0", "imm_begin",
                                         "imm_strip (gfx_asm.c)"};
    double all = 0;
    for (int i = 0; i < 10; i++) {
        all += (double)sim_b5_cyc[i];
        fprintf(stderr, "gfx: lane B row %d %s: %.1f calls a frame; %.5f ms a frame%s\n", i, k_row[i], (double)sim_b5_calls[i] / (double)frames,
                1e3 * (double)sim_b5_cyc[i] / hz / (double)frames, sim_b5_tsc ? "" : " (GFX_ROW_TSC off: not timed)");
    }
    fprintf(stderr, "gfx: lane B rows: %.5f ms a frame\n", 1e3 * all / hz / (double)frames);
}
