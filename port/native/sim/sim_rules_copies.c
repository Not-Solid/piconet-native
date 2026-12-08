/* sim_rules_copies.c: fzr's picture copies, the game's side (rule-sites-copies.tsv; the host's side gfx/gfx_fzr_copies.c, Aurora
 * lib/fzr/part_copies.cpp). Where the game draws a picture of its own into a corner of the EFB and copies it into a texture
 * (render to texture), a row tells the host where that drawing begins (the rectangle, the game's own values at its call) and
 * where it ends (its last copy made); the host puts it in the stream for Aurora's copy part, which then draws that stretch
 * into a target of its own instead of the EFB's corner. Drawing only: nothing is read or written that a step reads.
 *
 *   copy_target_faces      fn_1_D27B8 (FaceDisp, the racers' portraits): after its scissor (512, 352, 128, 128), before
 *                          the entries' loop, and after the loop, before its z mode is put back
 *   copy_target_silhouette fn_1_568F8 (CarShadowPreRend, a machine's shadow picture): after its scissor (0, 0, 128, 128)
 *                          and after its copy (its GXInvalidateTexAll)
 *   copy_target_select     fn_1_8D3F8 (car.c: a select screen's picture, sel_static_disp.c's sites: machine select's
 *                          machines and the other select pictures): after its scissor (the picture's rectangle, the
 *                          state's own fields converted as at the call) and after its copy (its GXInvalidateTexAll),
 *                          with the copy's clear flag (state +0x38)
 *   copy_target_boulders   fn_1_8D210 (car.c: the Story boulders' shadow picture, PhysShadowPreRend fn_1_E95B4 through
 *                          fn_1_8D1C8): after its scissor and after its copy, only in a call that copies (its `enable`;
 *                          a call that draws without a copy stays in the EFB), with the copy's clear flag
 *   copy_target_projector  fn_1_FC760 (bg_cas.c: a projector's depth picture, 128x128 Z8): after its scissor (0, 0, 128,
 *                          128) and after its second copy (its GXInvalidateTexAll); its first copy only clears
 * The end's `cleared`: the last copy cleared its rectangle (the host then clears the EFB's rectangle the same way).
 *
 * (render1-vk27, step 10 cut C) THE COPY PACKET's rows (the host's side gfx/gfx_fzr_copies.c, Aurora lib/fzr/stream.cpp):
 *   copy_cmd     GXCopyTex (fn_8003526C) and GXCopyDisp (fn_80035110) right before their BP 0x52: the destination, the clear
 *                flag and the pixel control word as written for the copy; the host sends the copy's registers (the SDK's GXData
 *                and the words below) as a COPY packet whose mark stands right in front of the copy command
 *   copy_clear   GXSetCopyClear: the clear colour and depth as written (BP 0x4F-0x51)
 *   copy_bp      GXSetDispCopyYScale: the y scale word as written (BP 0x4E)
 *   copy_filter  GXSetCopyFilter (fn_80034ECC): the sample pattern and the vertical filter as written (BP 0x01-0x04, 0x53, 0x54)
 * GXData keeps none of the words of the last three: the host keeps them (copy_word), as the hardware's registers hold them.
 *
 * Without the host's hook (the part off, the original game, a build without the host) each row does nothing.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>

/* gfx_fzr_copies.c sets it while Aurora has the part on (else 0: the rows do nothing) */
void (*sim_fzr_copy_target)(uint32_t what, int32_t x, int32_t y, int32_t w, int32_t h);
void (*sim_fzr_copy_target_end)(uint32_t what, uint32_t cleared);

void sim_rule_copy_target(uint32_t what, int32_t x, int32_t y, int32_t w, int32_t h)
{
    if (sim_fzr_copy_target)
        sim_fzr_copy_target(what, x, y, w, h);
}

void sim_rule_copy_target_end(uint32_t what, uint32_t cleared)
{
    if (sim_fzr_copy_target_end)
        sim_fzr_copy_target_end(what, cleared);
}

/* (render1-vk27, step 10 cut C) gfx_fzr_copies.c sets them while Aurora's packets are on (else 0: the rows do nothing) */
void (*sim_fzr_copy_word)(uint32_t word);
void (*sim_fzr_copy_cmd)(uint32_t to_display, uint32_t dest, uint32_t clear, uint32_t pe_ctrl);

void sim_rule_copy_cmd(uint32_t to_display, uint32_t dest, uint32_t clear, uint32_t pe_ctrl)
{
    if (sim_fzr_copy_cmd)
        sim_fzr_copy_cmd(to_display, dest, clear, pe_ctrl);
    extern void (*sim_gx_row)(uint32_t what, uint32_t a, uint32_t b);   /* (render1-vk46, sim_rules_roundtrip.c: the copy's place, always) */
    if (sim_gx_row)
        sim_gx_row(1u, to_display, 0u);
}

void sim_rule_copy_bp(uint32_t word)
{
    if (sim_fzr_copy_word)
        sim_fzr_copy_word(word);
}

void sim_rule_copy_clear(uint32_t r, uint32_t g, uint32_t b, uint32_t a, uint32_t z)
{
    if (!sim_fzr_copy_word)
        return;
    sim_fzr_copy_word(0x4F000000u | (a & 0xFFu) << 8 | (r & 0xFFu));   /* (as GXSetCopyClear composes them) */
    sim_fzr_copy_word(0x50000000u | (g & 0xFFu) << 8 | (b & 0xFFu));
    sim_fzr_copy_word(0x51000000u | (z & 0xFFFFFFu));
}

void sim_rule_copy_filter(uint32_t s0, uint32_t s1, uint32_t s2, uint32_t s3, uint32_t v0, uint32_t v1)
{
    if (!sim_fzr_copy_word)
        return;
    sim_fzr_copy_word(s0), sim_fzr_copy_word(s1), sim_fzr_copy_word(s2), sim_fzr_copy_word(s3);
    sim_fzr_copy_word(v0), sim_fzr_copy_word(v1);
}
