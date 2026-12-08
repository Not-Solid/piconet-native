/* sim_rules_2d.c: the game's 2D seen where it is drawn (fzr's 2D part, P4; rule-sites-2d.tsv), the C of its sites at
 * the same places of the game's code. Reads only: nothing here writes game memory or what a step reads.
 *
 *   2d_flush   fn_1_4FD64 (the packet queue sorted and drawn: the HUD and the game's queued 2D) begins (1, with the packets
 *              queued) and ends (0)
 *   2d_packet  a packet drawer (fn_1_4EDAC bitmaps, fn_1_48D80 glyphs) is at its GXBegin: the next GXBegin draws a packet
 *   2d_image   a bitmap packet (fn_1_4EDAC) at its GXBegin, after its 2d_packet: the bitmap it draws (the packet's image id, read)
 *   2d_begin   every GXBegin (fn_8003462C), with its primitive, vertex count and caller
 *   imm_begin  every GXBegin after the SDK's dirty flush and flush primitive (render1-b5c, step 5: the immediate packet)
 *   2d_who     a packet drawn at once (fn_1_4E724, fn_1_4EB74, fn_1_4EC74, fn_1_4AC20, fn_1_4F734's flag 0x20000): its caller
 *
 * The host's hook (gfx/gfx_fzr_hud.c, set when Aurora starts with APP_TEST_2D=1 or fzr's 2D part on; none: each site is one
 * test of a pointer): the measure counts them by the draw mark (which draws go through the queue and which draw directly);
 * the part marks the queue's draw in the stream (its packets QUEUE_BEGIN, QUEUE_END).
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>

/* what: 1 flush begins, 2 flush ends, 3 a packet drawer's GXBegin is next, 4 a GXBegin (a prim, b vertices, at caller), 5 a
 * packet drawn at once (at its caller), 6 the bitmap packet at its GXBegin draws image a */
void (*sim_2d_hook)(int what, uint32_t a, uint32_t b, const void *at);

void sim_rule_2d_flush(int begins, uint32_t queued)
{
    if (sim_2d_hook)
        sim_2d_hook(begins ? 1 : 2, queued, 0, 0);
}
void sim_rule_2d_packet(void)
{
    if (sim_2d_hook)
        sim_2d_hook(3, 0, 0, 0);
}
void sim_rule_2d_image(uint32_t image)
{
    if (sim_2d_hook)
        sim_2d_hook(6, image, 0, 0);
}
void sim_rule_2d_begin(uint32_t prim, uint32_t vertices, const void *at)
{
    if (sim_2d_hook)
        sim_2d_hook(4, prim, vertices, at);
}
void sim_rule_2d_who(const void *at)
{
    if (sim_2d_hook)
        sim_2d_hook(5, 0, 0, at);
}

/* ==== (render1-b5c, lane B, step 5) imm_begin: every GXBegin (fn_8003462C) AFTER the SDK's dirty flush and its flush primitive,
 * right before GXBegin's three bytes: the primitive, the vertex format, the count, the caller. The immediate row's hook
 * (gfx/gfx_fzr_imm.c sets it at the start, with Aurora's packets; render1-vk102, stage 2: the draw's row and its vertex copy). sim_b5_calls[8] (sim_rules_geom.c): its calls */
void (*sim_fzr_pk_imm)(uint32_t prim, uint32_t fmt, uint32_t vertices, const void *at);
extern unsigned long long sim_b5_calls[10];
extern __thread int sim_on_worker;   /* (sim_arena.h) */
void sim_rule_imm_begin(uint32_t prim, uint32_t fmt, uint32_t vertices, const void *at)
{
    if (!sim_on_worker)
        sim_b5_calls[8]++;
    if (sim_fzr_pk_imm)
        sim_fzr_pk_imm(prim, fmt, vertices, at);
}

/* ==== (render1-b5g, lane B, step 5) imm_strip: the draws of the frame's own vertices that NO GXBegin sends: the skinned
 * models' triangle strips of fn_80078360 (gfx_asm.c fn_80078884: stb 0x98, format 0; fn_80078944: stb 0x99, format 1), each
 * strip's command byte and count stored straight to the FIFO by the assembly. fn_80078360 runs the SDK's dirty flush
 * (fn_8003458C) before its strips, as GXBegin does before imm_begin; the row stands right before each strip's three bytes,
 * as imm_begin stands before GXBegin's, and gives the same row. Reads only. sim_b5_calls[9]: its calls */
void sim_rule_imm_strip(uint32_t prim, uint32_t fmt, uint32_t vertices, const void *at)
{
    if (!sim_on_worker)
        sim_b5_calls[9]++;
    if (sim_fzr_pk_imm)
        sim_fzr_pk_imm(prim, fmt, vertices, at);
}
