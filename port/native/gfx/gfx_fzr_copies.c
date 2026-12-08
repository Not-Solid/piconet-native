/* fzr's picture copies, the host's side (Aurora lib/fzr/part_copies.cpp, part 8; gfx.h "fzr"; ~/projects/fzr2-copies/README.md):
 * where the game draws a picture of its own into a corner of the EFB and copies it into a texture, sim_rules_copies.c's rows
 * (rule-sites-copies.tsv) tell where that drawing begins and ends, and this puts it in the stream at those places. Aurora's
 * part then draws that stretch into a target of the corner's own (an offscreen pass) instead of the EFB, and the game's
 * copies read it there: the same texture at the same name (the game's destination), the EFB's pass never broken for it.
 * Read only: game memory is never written. Sent only while Aurora has the part on (gfx_fzr.c).
 *
 * Ops (part 8; the host's byte order, read back with memcpy):
 *   op 1 BEGIN: u32 what (1 the portraits, FaceDisp fn_1_D27B8; 3 a machine's silhouette, fn_1_568F8; 4 a select screen's picture, fn_1_8D3F8; 5 the Story boulders' picture, fn_1_8D210; 6 a projector's depth, bg_cas.c fn_1_FC760), i32 x, y, w, h: the EFB rectangle, logical units = 20 bytes
 *   op 2 END:   u8 cleared (the game's last copy cleared its rectangle: Aurora clears the EFB's the same way)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sim_image.h"
#include "sim_mem.h"
#include "sim_arena.h"
#include "sim_inst.h"
#include "gfx.h"

enum { OP_BEGIN = 1, OP_END = 2 };

extern void (*sim_fzr_copy_target)(uint32_t what, int32_t x, int32_t y, int32_t w, int32_t h);   /* sim_rules_copies.c */
extern void (*sim_fzr_copy_target_end)(uint32_t what, uint32_t cleared);

static void target(uint32_t what, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint8_t b[20];
    const int32_t r[4] = {x, y, w, h};
    memcpy(b, &what, 4), memcpy(b + 4, r, 16);
    gfx_fzr_put(GFX_FZR_COPIES, OP_BEGIN, b, sizeof b);
}

static void target_end(uint32_t what, uint32_t cleared)
{
    const uint8_t b = cleared != 0;
    (void)what;
    gfx_fzr_put(GFX_FZR_COPIES, OP_END, &b, 1);
}

/* ---- (render1-vk27, step 10 cut C) THE COPY PACKET (Aurora lib/fzr/packet.hpp kCopy 34; read by lib/fzr/stream.cpp packet_in) ----
 * At every copy command (sim_rules_copies.c copy_cmd: GXCopyTex / GXCopyDisp right before their BP 0x52) the copy's registers as
 * the hardware holds them when the copy runs are sent as a packet whose mark stands right in front of the copy command, and the
 * renderer makes the copy there (the recorder's copy record, made from its register shadow, is gone):
 *   COPY 34  [34, flags (bit 0: THE START: no copy, the words in force when the stream opens; bit 1: a copy to the display), 0, 0] then rec.hpp's fzr_rec_copy
 *            (96 bytes, host order): u64 serial (every copy's, process-wide: one number per copy whatever its race), u64 0, then
 *            the words (24 bits each): control (BP 0x52), source, size, destination, stride, y scale, clear AR, GB, Z, filter
 *            [0x01-0x04, 0x53, 0x54], zmode, cmode0, cmode1, peCtrl (BP 0x40-0x43), then the seen word (0x1FFF; bit 31 THE START).
 * From the SDK's GXData (*0x801A7058, the IMM's shadow): the copy's own source / size / stride / control (cpTex* or cpDisp*,
 * set before the row) and the pixel engine's words; the ones GXCopyTex / GXCopyDisp write for the copy itself are as written:
 * with the clear flag zmode compare on / always and cmode0 without blend or logic op (the SDK's arithmetic), peCtrl as the row
 * passes it. The words GXData does not keep (the clear's colour and depth, the y scale, the filter) are kept here, per race
 * (SIM_INST), from the rows on their setters and, at a race's GXInit, from the game's own memory (gfx.c display_state: the
 * stream starts at a snapshot). A background race's copy to the display is no picture's (its layer leaves it out): dropped where
 * its packet is read (gfx_dev.c pk_splice_body). */
static SIM_INST uint32_t s_cw[0x56];   /* the BP words by register (0x01-0x04, 0x4E-0x51, 0x53, 0x54), 24 bits */
static uint64_t s_copy_serial;
unsigned long long gfx_copy_pk[5];   /* COPY packets sent (the shown race's), the START sent, a background race's display copies
                                      * not sent, copy commands with no GXData, COPY packets sent (a background race's) */
static uint32_t gd32(const uint8_t *g, uint32_t at) { return (uint32_t)g[at] << 24 | (uint32_t)g[at + 1] << 16 | (uint32_t)g[at + 2] << 8 | g[at + 3]; }
void gfx_fzr_copy_word(uint32_t word)
{
    const uint32_t r = word >> 24;
    if (!sim_on_worker && r < sizeof s_cw / sizeof s_cw[0])
        s_cw[r] = word & 0xFFFFFFu;
}
static int copy_send(uint32_t flags, uint32_t to_display, uint32_t dest, uint32_t clear, uint32_t pe_ctrl, int has_pe)
{
    const uint32_t gxa = sim_g32(0x801A7058u);
    if (gxa < 0x80000000u || gxa + 0x208u > 0x84000000u) {
        gfx_copy_pk[3]++;
        return 0;
    }
    const uint8_t *g = SIM_PA(const uint8_t, gxa);
    const uint32_t at = to_display ? 0x1E0u : 0x1F0u;   /* cpDispSrc, Size, Stride, cpDisp / cpTexSrc, Size, Stride, cpTex */
    uint32_t zmode = gd32(g, 0x1D8), cmode0 = gd32(g, 0x1D0);
    if (clear)
        zmode = (zmode & ~0xFu) | 0xFu, cmode0 &= ~3u;   /* (GXCopyTex / GXCopyDisp: the clear's z mode and colour mode) */
    struct { uint8_t h[4]; uint64_t serial, id; uint32_t w[20]; } b;
    memset(&b, 0, sizeof b);
    b.h[0] = 34, b.h[1] = (uint8_t)flags;
    b.serial = flags & 1u ? 0 : __atomic_add_fetch(&s_copy_serial, 1, __ATOMIC_RELAXED);
    uint32_t *w = b.w;
    w[0] = flags & 1u ? 0 : gd32(g, at + 12), w[1] = gd32(g, at), w[2] = gd32(g, at + 4), w[3] = (dest >> 5) & 0x1FFFFFu;
    w[4] = gd32(g, at + 8), w[5] = s_cw[0x4E], w[6] = s_cw[0x4F], w[7] = s_cw[0x50], w[8] = s_cw[0x51];
    for (unsigned i = 0; i < 4; i++)
        w[9 + i] = s_cw[0x01 + i];
    w[13] = s_cw[0x53], w[14] = s_cw[0x54];
    w[15] = zmode, w[16] = cmode0, w[17] = gd32(g, 0x1D4), w[18] = has_pe ? pe_ctrl : gd32(g, 0x1DC);
    for (unsigned i = 0; i < 19; i++)
        w[i] &= 0xFFFFFFu;
    w[19] = 0x1FFFu | (flags & 1u ? 1u << 31 : 0u);
    gfx_fzr_packet(b.h, 4, &b.serial, 96);
    return 1;
}
static void copy_cmd(uint32_t to_display, uint32_t dest, uint32_t clear, uint32_t pe_ctrl)
{
    if (sim_on_worker)
        return;
    /* (render1-vk30) a copy to the display is sent whatever the race's role (flag 2): whether it is the shown stream's is
     * known only where its packet is read (gfx_dev.c pk_splice_body drops it on a background race's stream). A race that
     * takes the shown role reads its unread commands as shown: its last copy, made as a background race's, was not sent */
    if (copy_send(to_display ? 2u : 0u, to_display, dest, clear, pe_ctrl, 1))
        gfx_copy_pk[gfx_background ? 4 : 0]++;
}
/* gfx_fzr.c, the end's lines: every copy command the shown stream read had its packet (a copy with none is not made: a defect) */
void gfx_copy_line(void)
{
    extern unsigned long long gfx_copy_bp_read, gfx_copy_pk_shown;   /* gfx_dev.c */
    fprintf(stderr, "gfx: THE COPY PACKET (render1-vk27, step 10 cut C): sent %llu (a background race's %llu), the START %llu; copy "
            "commands read on the shown stream %llu, COPY packets spliced into it %llu%s; a background race's display copies not sent %llu; "
            "no GXData %llu\n",
            gfx_copy_pk[0], gfx_copy_pk[4], gfx_copy_pk[1], gfx_copy_bp_read, gfx_copy_pk_shown,
            gfx_copy_bp_read != gfx_copy_pk_shown ? " (NOT EQUAL: a copy with no packet)" : "", gfx_copy_pk[2],
            gfx_copy_pk[3]);
}
/* gfx.c, at the shown race's GXInit (after the display state's words): THE START, the words in force when the stream opens */
void gfx_fzr_copy_start(void)
{
    if (gfx_fzr_packets_on() && copy_send(1, 1, 0, 0, 0, 0))
        gfx_copy_pk[1]++;
}

/* gfx_aurora.c, when Aurora starts: the rows' hooks set while the part is on (else they do nothing) */
void gfx_fzr_copies_start(void)
{
    extern void (*sim_fzr_copy_word)(uint32_t word);   /* sim_rules_copies.c (render1-vk27) */
    extern void (*sim_fzr_copy_cmd)(uint32_t to_display, uint32_t dest, uint32_t clear, uint32_t pe_ctrl);
    sim_fzr_copy_word = gfx_fzr_packets_on() ? gfx_fzr_copy_word : 0;
    sim_fzr_copy_cmd = gfx_fzr_packets_on() ? copy_cmd : 0;
    const int on = (gfx_fzr_parts() >> GFX_FZR_COPIES) & 1u;
    sim_fzr_copy_target = on ? target : 0;
    sim_fzr_copy_target_end = on ? target_end : 0;
}
