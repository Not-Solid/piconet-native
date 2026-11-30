/* sim_imgdec.c: main's JPEG decoder (the start movie's frames on the countdown monitors, jpeg/compo.arc), the parts
 * stage 0 leaves for hand C, in C from their assembly:
 *   - the GQR accesses of gqr.h (tables/kernels.tsv: "instruction mfspr", "mtspr", "li");
 *   - fn_8003B9AC and fn_8003BB30, whose units are the asm macros psq2_merge4 and psq27_merge2 of psvec_quant.h (clang
 *     cannot compile them: the build's tree-failed.tsv);
 *   - fn_8003AB08, fn_8003B010, fn_8003BCE4 and fn_8003BD78, asm-only in the decomp (src/dol/<name>.s at the
 *     pinned commit 15729eaa).
 * Assembly by evidence, as gfx_asm.c's skinning (Surface Slide): each function is its instructions in their order,
 * register for register (the C names are the assembly's registers; labels are the assembly's), and is held to the
 * recomp by the decoded picture (port/native/README.md, "The start movie's decoder"). Nothing is rearranged or
 * simplified: a float operation stays where the assembly has it and of the kind it has.
 *
 * The registers are the chip's GQR0..7 for the sim thread: zero after __OSPSInit, then mathutil_init's formats
 * (GQR2..5 u8, u16, s8, s16 at scale 0; app_os.c). The image decoder (fn_8003CBB0, fn_8003C6D0, fn_8003CE74) saves
 * GQR2/5/6/7 into its context, loads its own formats and puts the saved words back at the end.
 *
 * A GQR word: store type bits 0-2, store scale bits 8-13, load type bits 16-18, load scale bits 24-29; a scale is
 * a signed 6-bit number. Types 0 f32, 4 u8, 5 u16, 6 s8, 7 s16. What a lane is, as the recomp computes it (DolRecomp
 * src/backend/llvm/psq_convert.cpp, psq_static.cpp):
 *   - psq_l of an integer type: the integer converted to a single, times 2^-scale (a single product); of f32: the
 *     bits through a register (ppc_psq_l: a denormal is a signed zero, a signalling NaN quiet). W = 1 loads one
 *     lane, the second is 1.0;
 *   - psq_st of an integer type: the single times 2^scale, a NaN gives 0, at or below the type's least value that
 *     value, at or above its greatest that value, otherwise converted toward zero; the store keeps the type's width.
 *     Of f32: ppc_psq_st.
 * The paired arithmetic is the single operations of ppc_ops.h lane by lane, as the recomp's paired code
 * (paired_fma.cpp): ps_add, ps_sub, ps_mul one operation; ps_madd frD, frA, frC, frB is frA * frC + frB fused
 * (ppc_fmadds), ps_msub frA * frC - frB fused (ppc_fmsubs), ps_nmsub that result negated (ppc_fnmsubs); ps_muls0 /
 * ps_madds0 (s1) take frC's lane 0 (1) for both lanes; ps_merge a lane copy. A constant loaded with lfs stands in
 * both lanes of its register.
 *
 * Memory: the assembly's own functions (fn_8003AB08, fn_8003B010) work on guest addresses (the decoder's words hold
 * guest pointers) and read and write through the arena (big-endian); the kernels the C calls with pointers
 * (fn_8003B9AC, fn_8003BB30, fn_8003BCE4, fn_8003BD78) take the host addresses the memory rule gives them.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim_ps.h"

SIM_INST uint32_t sim_gqr[8];

/* gqr.h: mfspr / mtspr of GQR2, 5, 6, 7, and the decoder's formats (`li; oris; mtspr`) */
u32 gqr_get2(void) { return sim_gqr[2]; }
u32 gqr_get5(void) { return sim_gqr[5]; }
u32 gqr_get6(void) { return sim_gqr[6]; }
u32 gqr_get7(void) { return sim_gqr[7]; }
void gqr_put2(u32 v) { sim_gqr[2] = v; }
void gqr_put5(u32 v) { sim_gqr[5] = v; }
void gqr_put6(u32 v) { sim_gqr[6] = v; }
void gqr_put7(u32 v) { sim_gqr[7] = v; }
void gqr_set2_decode(void) { sim_gqr[2] = 0x00040004u; }
void gqr_set5_decode(void) { sim_gqr[5] = 0x00070007u; }
void gqr_set6_decode(void) { sim_gqr[6] = 0x3D043D04u; }
void gqr_set7_decode(void) { sim_gqr[7] = 0x01040104u; }

/* MWCC's __dcbz(p, off) (fn_8003B63C's four, before the coefficients): the 32-byte block holding p + off zeroed */
void __dcbz(void *p, s32 off)
{
    u32 a = ((u32)((u8 *)p - ppc_mem_bias) + (u32)off) & ~31u;
    u8 *h = ppc_mem_bias + a;
    for (unsigned i = 0; i < 32; i++)
        h[i] = 0;
}

/* ---- fn_8003B9AC (psq2_merge4), the loop `for (i = 0; i < n; i += 4)` around it ----
 * Two pairs from a and one each from b and c (qr2), scaled (ps_madd x, x, k, k0), merged, four pairs stored; every
 * access pre-increments by 2 */
void fn_8003B9AC(void *d_, void *a_, void *b_, void *c_, u32 n)
{
    u8 *d = d_, *a = a_, *b = b_, *c = c_;
    pair k0 = lfs(0x801A7194u), k1 = lfs(0x801A7198u), k2 = lfs(0x801A719Cu), k3 = lfs(0x801A71A0u);
    u32 i;
    for (i = 0; i < n; i += 4) {
        pair f4, f5, f6, f7, f8;
        f4 = psq_l(a += 2, 0, 2);
        f6 = psq_l(b += 2, 0, 2);
        f4 = ps_madd(f4, k1, k0);
        f6 = ps_madd(f6, k2, k0);
        f5 = psq_l(a += 2, 0, 2);
        f7 = psq_l(c += 2, 0, 2);
        f5 = ps_madd(f5, k1, k0);
        f7 = ps_madd(f7, k3, k0);
        f8 = ps_merge00(f4, f6);
        f4 = ps_merge10(f4, f7);
        psq_st(d += 2, f8, 0, 2);
        psq_st(d += 2, f4, 0, 2);
        f4 = ps_merge01(f5, f6);
        f5 = ps_merge11(f5, f7);
        psq_st(d += 2, f4, 0, 2);
        psq_st(d += 2, f5, 0, 2);
    }
}

/* ---- fn_8003BB30 (psq27_merge2_setup, then psq27_merge2 in the loop `for (i = 0; i < n; i += 2)`) ----
 * One pair from a (qr2) and one each from b and c (qr7), summed, scaled by f4/f5, two pairs stored */
void fn_8003BB30(void *d_, void *a_, void *b_, void *c_, u32 n)
{
    u8 *d = d_, *a = a_, *b = b_, *c = c_;
    pair k0 = lfs(0x801A7194u), k1 = lfs(0x801A7198u), k2 = lfs(0x801A719Cu), k3 = lfs(0x801A71A0u);
    pair f4 = ps_merge00(k1, k2);
    pair f5 = ps_merge00(k1, k3);
    u32 i;
    for (i = 0; i < n; i += 2) {
        pair t1, t2, t3;
        t1 = psq_l(a += 2, 0, 2);
        t3 = psq_l(c += 2, 0, 7);
        t2 = psq_l(b += 2, 0, 7);
        t3 = (pair){ppc_fadds(t3.p0, t3.p1), t1.p1};   /* ps_sum0 t3, t3, t1, t3 */
        t1 = (pair){t1.p0, ppc_fadds(t2.p0, t2.p1)};   /* ps_sum1 t1, t2, t1, t2 */
        t3 = ps_merge10(t3, t3);
        t1 = ps_madd(t1, f4, k0);
        t3 = ps_madd(t3, f5, k0);
        psq_st(d += 2, t1, 0, 2);
        psq_st(d += 2, t3, 0, 2);
    }
}

/* ---- fn_8003BCE4 (0x94 bytes): two pixels of two rows with alpha (fn_8003CE74), chroma subtracted by 128 ----
 * r3 out, r4 y, r5 u, r6 v, r7 alpha; qr2 */
void fn_8003BCE4(void *r3_, void *r4_, void *r5_, void *r6_, void *r7_)
{
    u8 *r3 = r3_, *r4 = r4_, *r5 = r5_, *r6 = r6_, *r7 = r7_;
    pair f0 = lfs(0x801A71A4u), f1 = lfs(0x801A71A8u), f2 = lfs(0x801A71ACu), f3 = lfs(0x801A71B0u);
    pair f4 = lfs(0x801A71B4u), f5, f6, f7, f8, f9, f10, f11;
    f5 = psq_l(r5, 0, 2);
    f6 = psq_l(r6, 0, 2);
    f5 = ps_sub(f5, f0);
    f6 = ps_sub(f6, f0);
    f0 = psq_l(r4, 0, 2);
    f9 = psq_l(r7, 1, 2);
    f8 = ps_madds0(f4, f5, f0);
    f7 = ps_madds0(f2, f6, f0);
    f0 = ps_madds0(f1, f6, f0);
    f7 = ps_madds0(f3, f5, f7);
    f10 = ps_merge00(f9, f0);
    f11 = ps_merge00(f7, f8);
    psq_st(r3 + 0x0, f10, 0, 2);
    psq_st(r3 + 0x20, f11, 0, 2);
    f10 = ps_merge01(f9, f0);
    f11 = ps_merge11(f7, f8);
    psq_st(r3 + 0x2, f10, 0, 2);
    psq_st(r3 + 0x22, f11, 0, 2);
    f0 = psq_l(r4 + 0x2, 0, 2);
    f8 = ps_madds1(f4, f5, f0);
    f7 = ps_madds1(f2, f6, f0);
    f0 = ps_madds1(f1, f6, f0);
    f7 = ps_madds1(f3, f5, f7);
    f10 = ps_merge00(f9, f0);
    f11 = ps_merge00(f7, f8);
    psq_st(r3 + 0x4, f10, 0, 2);
    psq_st(r3 + 0x24, f11, 0, 2);
    f10 = ps_merge01(f9, f0);
    f11 = ps_merge11(f7, f8);
    psq_st(r3 + 0x6, f10, 0, 2);
    psq_st(r3 + 0x26, f11, 0, 2);
}

/* ---- fn_8003BD78 (0xA4 bytes): the same with a chroma pair per luma pair (fn_8003CE74) ---- */
void fn_8003BD78(void *r3_, void *r4_, void *r5_, void *r6_, void *r7_)
{
    u8 *r3 = r3_, *r4 = r4_, *r5 = r5_, *r6 = r6_, *r7 = r7_;
    pair f0 = lfs(0x801A71A4u), f1 = lfs(0x801A71A8u), f2 = lfs(0x801A71ACu), f3 = lfs(0x801A71B0u);
    pair f4 = lfs(0x801A71B4u), f5, f6, f7, f8, f9, f10;
    f6 = psq_l(r5, 0, 2);
    f7 = psq_l(r6, 0, 2);
    f6 = ps_sub(f6, f0);
    f7 = ps_sub(f7, f0);
    f5 = psq_l(r4, 0, 2);
    f10 = psq_l(r7, 1, 2);
    f9 = ps_madd(f6, f4, f5);
    f8 = ps_madd(f7, f2, f5);
    f5 = ps_madd(f7, f1, f5);
    f8 = ps_madd(f6, f3, f8);
    f6 = ps_merge00(f10, f5);
    f7 = ps_merge00(f8, f9);
    psq_st(r3 + 0x0, f6, 0, 2);
    psq_st(r3 + 0x20, f7, 0, 2);
    f6 = ps_merge01(f10, f5);
    f7 = ps_merge11(f8, f9);
    psq_st(r3 + 0x2, f6, 0, 2);
    psq_st(r3 + 0x22, f7, 0, 2);
    f6 = psq_l(r5 + 0x2, 0, 2);
    f7 = psq_l(r6 + 0x2, 0, 2);
    f6 = ps_sub(f6, f0);
    f7 = ps_sub(f7, f0);
    f5 = psq_l(r4 + 0x2, 0, 2);
    f9 = ps_madd(f6, f4, f5);
    f8 = ps_madd(f7, f2, f5);
    f5 = ps_madd(f7, f1, f5);
    f8 = ps_madd(f6, f3, f8);
    f6 = ps_merge00(f10, f5);
    f7 = ps_merge00(f8, f9);
    psq_st(r3 + 0x4, f6, 0, 2);
    psq_st(r3 + 0x24, f7, 0, 2);
    f6 = ps_merge01(f10, f5);
    f7 = ps_merge11(f8, f9);
    psq_st(r3 + 0x6, f6, 0, 2);
    psq_st(r3 + 0x26, f7, 0, 2);
}

/* fn_8003B63C: one block's Huffman decode into 64 halfwords (the tree's C); host pointers */
extern void fn_8003B63C(u8 *self, u8 idx, s16 *out);

/* The block buffer both MCU routines use: lbl_801788C0, 8 x 8 singles */
#define BLOCK 0x801788C0u

/* ---- fn_8003AB08 (0x508 bytes): one MCU row: every block's coefficients (fn_8003B63C), each 8 x 8 block's
 * dequantised rows by the shape of its non-zero coefficients (qr5 s16 in, f32 to the block buffer), then its
 * columns to the component's plane (qr6: u8 at scale -3) ---- */
void fn_8003AB08(void *dec)
{
    u32 r0, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, r25, r26, r27, r28, r29, r30, r31, ctr;
    pair f0, f1, f2, f3, f4, f5, f6, f7, f8, f9, f27, f28, f29, f30, f31;

    r31 = BLOCK;
    r29 = (u32)((u8 *)dec - ppc_mem_bias);
    r30 = 0;
    f27 = lfs(0x801A7180u);
    f28 = lfs(0x801A7184u);
    f29 = lfs(0x801A7188u);
    f30 = lfs(0x801A718Cu);
    f31 = lfs(0x801A7190u);
    goto L_AF9C;
L_AB54:
    r26 = 0;
    goto L_AB80;
L_AB5C:
    r3 = r26 & 0xFFu;
    r0 = (r26 & 0xFFu) << 2;
    r4 = r29 + r3;
    r3 = r29 + r0;
    r4 = LBZ(r4 + 0x790);
    r5 = LWZ(r3 + 0x750);
    fn_8003B63C(H(r29), (u8)r4, (s16 *)H(r5));
    r26 += 1;
L_AB80:
    r0 = LHZ(r29 + 0x7A2);
    r3 = r26 & 0xFFu;
    if (LT(r3, r0))
        goto L_AB5C;
    r0 = r30 & 0xFFu;
    r4 = 0;
    r3 = 0;
    goto L_AF24;
L_ABA0:
    r6 = r3 & 0xFFu;
    r5 = LBZ(r29 + 0x41B);
    r6 = r6 * 0x30u;
    r8 = LHZ(r29 + 0x7AA);
    r9 = r6 + 0x6C0;
    r9 = r29 + r9;
    r7 = LBZ(r9 + 0x2);
    r12 = r29 + r6;
    r6 = 0;
    r5 = r5 - r7;
    r8 = sraw(r8, r5);
    goto L_AF10;
L_ABD0:
    r7 = LWZ(r9 + 0x24);
    r27 = r4 & 0xFFu;
    r5 = 0;
    r7 = r0 * r7;
    goto L_AEF0;
L_ABE4:
    r10 = r5 & 0xFFu;
    r11 = LBZ(r12 + 0x6C3);
    r10 = r27 + r10;
    r10 = r10 << 2;
    r28 = r29 + r10;
    r10 = 8;
    r25 = LWZ(r28 + 0x750);
    r11 = r11 << 8;
    ctr = r10;
    r28 = r29 + r11;
    r11 = r31 - 0x8;
L_AC10:
    r10 = LWZ(r25 + 0xC);
    if (r10 != 0)
        goto L_AD48;
    r10 = LWZ(r25 + 0x8);
    if (r10 != 0)
        goto L_AD48;
    r10 = LWZ(r25 + 0x4);
    if (r10 != 0)
        goto L_ACC4;
    r10 = LHZ(r25 + 0x2);
    if (r10 != 0)
        goto L_AC68;
    f9 = PSQ_L(r25, 1, 5);
    f8 = lfs(r28);
    r25 += 0x10;
    f9 = ps_muls0(f8, f9);
    r28 += 0x20;
    PSQ_ST(r11 += 8, f9, 0, 0);
    PSQ_ST(r11 += 8, f9, 0, 0);
    PSQ_ST(r11 += 8, f9, 0, 0);
    PSQ_ST(r11 += 8, f9, 0, 0);
    goto L_ADF8;
L_AC68:
    f9 = PSQ_L(r25, 0, 5);
    f1 = PSQ_L(r28, 0, 0);
    f8 = ps_sub(f28, f29);
    f9 = ps_mul(f9, f1);
    r25 += 0x10;
    f7 = ps_msub(f9, f28, f9);
    f0 = ps_merge00(f9, f9);
    f6 = ps_msub(f9, f27, f7);
    f4 = ps_merge11(f9, f7);
    f5 = ps_nmsub(f9, f8, f6);
    f2 = ps_add(f0, f4);
    f4 = ps_sub(f0, f4);
    f3 = ps_merge11(f6, f5);
    PSQ_ST(r11 += 8, f2, 0, 0);
    f1 = ps_add(f0, f3);
    f3 = ps_sub(f0, f3);
    PSQ_ST(r11 += 8, f1, 0, 0);
    f3 = ps_merge10(f3, f3);
    f4 = ps_merge10(f4, f4);
    PSQ_ST(r11 += 8, f3, 0, 0);
    r28 += 0x20;
    PSQ_ST(r11 += 8, f4, 0, 0);
    goto L_ADF8;
L_ACC4:
    f9 = PSQ_L(r25, 0, 5);
    f1 = PSQ_L(r28, 0, 0);
    f9 = ps_mul(f9, f1);
    f8 = PSQ_L(r25 + 0x4, 0, 5);
    f0 = PSQ_L(r28 + 0x8, 0, 0);
    f8 = ps_mul(f8, f0);
    r25 += 0x10;
    f6 = ps_sub(f9, f8);
    f7 = ps_add(f9, f8);
    f5 = ps_madd(f8, f27, f6);
    f4 = ps_nmsub(f8, f27, f7);
    f1 = ps_mul(f6, f28);
    f5 = ps_merge00(f7, f5);
    f3 = ps_nmsub(f8, f30, f1);
    f4 = ps_merge00(f4, f6);
    f3 = ps_sub(f3, f7);
    f2 = ps_nmsub(f9, f29, f1);
    f7 = ps_merge11(f7, f3);
    f1 = ps_msub(f6, f27, f3);
    f0 = ps_add(f5, f7);
    f2 = ps_sub(f2, f1);
    PSQ_ST(r11 += 8, f0, 0, 0);
    f6 = ps_merge11(f1, f2);
    f5 = ps_sub(f5, f7);
    f9 = ps_add(f4, f6);
    f8 = ps_sub(f4, f6);
    PSQ_ST(r11 += 8, f9, 0, 0);
    f8 = ps_merge10(f8, f8);
    f5 = ps_merge10(f5, f5);
    PSQ_ST(r11 += 8, f8, 0, 0);
    r28 += 0x20;
    PSQ_ST(r11 += 8, f5, 0, 0);
    goto L_ADF8;
L_AD48:
    f1 = PSQ_L(r25, 0, 5);
    f5 = PSQ_L(r28, 0, 0);
    f1 = ps_mul(f1, f5);
    f0 = PSQ_L(r25 + 0x4, 0, 5);
    f4 = PSQ_L(r28 + 0x8, 0, 0);
    f0 = ps_mul(f0, f4);
    f7 = PSQ_L(r25 + 0x8, 0, 5);
    f3 = PSQ_L(r28 + 0x10, 0, 0);
    f9 = ps_merge01(f1, f0);
    f6 = PSQ_L(r25 + 0xC, 0, 5);
    f8 = ps_merge01(f0, f1);
    f2 = PSQ_L(r28 + 0x18, 0, 0);
    f5 = ps_madd(f7, f3, f9);
    f4 = ps_nmsub(f7, f3, f9);
    f3 = ps_madd(f6, f2, f8);
    f2 = ps_nmsub(f6, f2, f8);
    f9 = ps_add(f5, f3);
    f6 = ps_sub(f5, f3);
    f7 = ps_msub(f2, f27, f3);
    f1 = ps_sub(f2, f4);
    f8 = ps_add(f4, f7);
    f7 = ps_sub(f4, f7);
    f1 = ps_mul(f1, f28);
    f8 = ps_merge00(f9, f8);
    f3 = ps_nmsub(f4, f30, f1);
    f5 = ps_msub(f2, f29, f1);
    f7 = ps_merge00(f7, f6);
    f3 = ps_sub(f3, f9);
    r25 += 0x10;
    f4 = ps_madd(f6, f27, f3);
    f2 = ps_merge11(f9, f3);
    f5 = ps_sub(f5, f4);
    f6 = ps_add(f8, f2);
    f5 = ps_merge11(f4, f5);
    f9 = ps_sub(f8, f2);
    PSQ_ST(r11 += 8, f6, 0, 0);
    f4 = ps_add(f7, f5);
    f3 = ps_sub(f7, f5);
    f4 = ps_merge10(f4, f4);
    PSQ_ST(r11 += 8, f3, 0, 0);
    f9 = ps_merge10(f9, f9);
    PSQ_ST(r11 += 8, f4, 0, 0);
    r28 += 0x20;
    PSQ_ST(r11 += 8, f9, 0, 0);
L_ADF8:
    if (--ctr != 0)
        goto L_AC10;
    r28 = LWZ(r12 + 0x6C8);
    r10 = 4;
    ctr = r10;
    r26 = LWZ(r12 + 0x6D4);
    r10 = r8 * r28;
    r11 = r31 + 0x0;
    r10 = r7 + r10;
L_AE18:
    f9 = PSQ_L(r11 + 0x0, 0, 0);
    f8 = PSQ_L(r11 + 0x80, 0, 0);
    r25 = r26 + r10;
    f3 = ps_add(f9, f8);
    f7 = PSQ_L(r11 + 0x40, 0, 0);
    f1 = ps_sub(f9, f8);
    f3 = ps_add(f3, f31);
    f6 = PSQ_L(r11 + 0xC0, 0, 0);
    f2 = ps_add(f7, f6);
    f0 = ps_sub(f7, f6);
    f5 = PSQ_L(r11 + 0x20, 0, 0);
    f9 = ps_add(f3, f2);
    f1 = ps_add(f1, f31);
    f4 = PSQ_L(r11 + 0x60, 0, 0);
    f0 = ps_msub(f0, f27, f2);
    f6 = ps_sub(f3, f2);
    f3 = PSQ_L(r11 + 0xA0, 0, 0);
    f8 = ps_add(f1, f0);
    f2 = PSQ_L(r11 + 0xE0, 0, 0);
    f7 = ps_sub(f1, f0);
    f1 = ps_add(f3, f4);
    f3 = ps_sub(f3, f4);
    f0 = ps_add(f5, f2);
    f5 = ps_sub(f5, f2);
    f2 = ps_add(f0, f1);
    f4 = ps_sub(f0, f1);
    f1 = ps_add(f3, f5);
    f0 = ps_add(f9, f2);
    f1 = ps_mul(f1, f28);
    f9 = ps_sub(f9, f2);
    f3 = ps_madd(f3, f30, f1);
    PSQ_ST(r25 + 0x0, f0, 0, 6);
    f3 = ps_sub(f3, f2);
    f5 = ps_msub(f5, f29, f1);
    f0 = ps_add(f8, f3);
    f4 = ps_msub(f4, f27, f3);
    f8 = ps_sub(f8, f3);
    PSQ_ST(r25 += r28, f0, 0, 6);
    f1 = ps_add(f7, f4);
    f5 = ps_add(f5, f4);
    PSQ_ST(r25 += r28, f1, 0, 6);
    f0 = ps_sub(f6, f5);
    f6 = ps_add(f6, f5);
    PSQ_ST(r25 += r28, f0, 0, 6);
    f1 = ps_sub(f7, f4);
    PSQ_ST(r25 += r28, f6, 0, 6);
    r11 += 0x8;
    PSQ_ST(r25 += r28, f1, 0, 6);
    r10 += 0x2;
    PSQ_ST(r25 += r28, f8, 0, 6);
    PSQ_ST(r25 += r28, f9, 0, 6);
    if (--ctr != 0)
        goto L_AE18;
    r7 += 0x8;
    r5 += 0x1;
L_AEF0:
    r10 = LWZ(r9 + 0x18);
    r11 = r5 & 0xFFu;
    if (LT(r11, r10))
        goto L_ABE4;
    r5 = r10 & 0xFFu;
    r4 = r4 + r5;
    r6 += 0x1;
    r8 += 0x8;
L_AF10:
    r5 = LWZ(r9 + 0x1C);
    r7 = r6 & 0xFFu;
    if (LT(r7, r5))
        goto L_ABD0;
    r3 += 0x1;
L_AF24:
    r5 = LBZ(r29 + 0x41C);
    r6 = r3 & 0xFFu;
    if (LTU(r6, r5))
        goto L_ABA0;
    r0 = LBZ(r29 + 0x41E);
    if (r0 == 0)
        goto L_AF98;
    r3 = LHZ(r29 + 0x7B0);
    r0 = r3 - 0x1;
    STH(r29 + 0x7B0, r0);
    r0 = LHZ(r29 + 0x7B0);
    if (r0 != 0)
        goto L_AF98;
    r4 = LHZ(r29 + 0x7AE);
    r0 = 0x21;
    r3 = 0;
    STH(r29 + 0x7B0, r4);
    r5 = 0;
    STW(r29 + 0x414, r0);
    goto L_AF88;
L_AF74:
    r0 = r3 & 0xFFu;
    r0 = r0 * 0x30u;
    r4 = r29 + r0;
    STH(r4 + 0x6C6, r5);
    r3 += 0x1;
L_AF88:
    r0 = LBZ(r29 + 0x41C);
    r4 = r3 & 0xFFu;
    if (LTU(r4, r0))
        goto L_AF74;
L_AF98:
    r30 += 0x1;
L_AF9C:
    r0 = LHZ(r29 + 0x7A0);
    r3 = r30 & 0xFFu;
    if (LT(r3, r0))
        goto L_AB54;
    r3 = LHZ(r29 + 0x7A6);
    r0 = r3 + 0x1;
    STH(r29 + 0x7A6, r0);
    r3 = LHZ(r29 + 0x7AA);
    r0 = LHZ(r29 + 0x7A8);
    r0 = r3 + r0;
    STH(r29 + 0x7AA, r0);
    /* the result (lhz 0x7A6 >= lhz 0x7A4) is in r3; the callers' declarations take none */
}

/* ---- fn_8003B010 (0x62C bytes): fn_8003AB08's work, scheduled differently (fn_8003CBB0): the rows' loads of the
 * next block are made in the block before; the columns two rows of output apart, three passes and the last ---- */
void fn_8003B010(void *dec)
{
    u32 r0, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, r23, r24, r25, r26, r27, r28, r29, r30, r31, ctr;
    pair f0, f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f27, f28, f29, f30, f31;

    r31 = BLOCK;
    r29 = (u32)((u8 *)dec - ppc_mem_bias);
    r30 = 0;
    f27 = lfs(0x801A7180u);
    f28 = lfs(0x801A7184u);
    f29 = lfs(0x801A7188u);
    f30 = lfs(0x801A718Cu);
    f31 = lfs(0x801A7190u);
    goto L_B5C8;
L_B05C:
    r23 = 0;
    goto L_B088;
L_B064:
    r3 = r23 & 0xFFu;
    r0 = (r23 & 0xFFu) << 2;
    r4 = r29 + r3;
    r3 = r29 + r0;
    r4 = LBZ(r4 + 0x790);
    r5 = LWZ(r3 + 0x750);
    fn_8003B63C(H(r29), (u8)r4, (s16 *)H(r5));
    r23 += 1;
L_B088:
    r0 = LHZ(r29 + 0x7A2);
    r3 = r23 & 0xFFu;
    if (LT(r3, r0))
        goto L_B064;
    r28 = r30 & 0xFFu;
    r0 = 0;
    r3 = 0;
    goto L_B550;
L_B0A8:
    r5 = r3 & 0xFFu;
    r4 = LBZ(r29 + 0x41B);
    r5 = r5 * 0x30u;
    r8 = LHZ(r29 + 0x7AA);
    r7 = r5 + 0x6C0;
    r7 = r29 + r7;
    r6 = LBZ(r7 + 0x2);
    r11 = r29 + r5;
    r5 = 0;
    r4 = r4 - r6;
    r6 = sraw(r8, r4);
    goto L_B53C;
L_B0D8:
    r8 = LWZ(r7 + 0x24);
    r12 = r0 & 0xFFu;
    r4 = 0;
    r8 = r28 * r8;
    r8 = r8 << 2;
    goto L_B51C;
L_B0F0:
    r10 = r4 & 0xFFu;
    r9 = LBZ(r11 + 0x6C3);
    r10 = r12 + r10;
    r10 = r10 << 2;
    r10 = r29 + r10;
    r9 = r9 << 8;
    r23 = LWZ(r10 + 0x750);
    r27 = r29 + r9;
    r24 = r31 - 0x8;
    r10 = 8;
    ctr = r10;
L_B11C:
    f7 = PSQ_L(r23, 0, 5);
    f6 = PSQ_L(r27, 0, 0);
    f7 = ps_mul(f7, f6);
    r26 = LWZ(r23 + 0xC);
    r9 = LWZ(r23 + 0x8);
    r26 = r26 | r9;
    r25 = LWZ(r23 + 0x4);
    r10 = LHZ(r23 + 0x2);
L_B13C:
    if (r26 != 0)
        goto L_B288;
    if (r25 != 0)
        goto L_B1EC;
    if (r10 != 0)
        goto L_B178;
    f4 = ps_merge00(f7, f7);
    r27 += 0x20;
    PSQ_ST(r24 += 8, f4, 0, 0);
    PSQ_ST(r24 += 8, f4, 0, 0);
    r23 += 0x10;
    PSQ_ST(r24 += 8, f4, 0, 0);
    PSQ_ST(r24 += 8, f4, 0, 0);
    if (--ctr != 0)
        goto L_B11C;
    goto L_B350;
L_B178:
    f13 = ps_msub(f7, f28, f7);
    r23 += 0x10;
    f2 = ps_merge00(f7, f7);
    r27 += 0x20;
    f1 = ps_sub(f28, f29);
    r25 = LWZ(r23 + 0x4);
    f12 = ps_msub(f7, f27, f13);
    r10 = LHZ(r23 + 0x2);
    f10 = ps_merge11(f7, f13);
    f6 = PSQ_L(r27, 0, 0);
    f11 = ps_nmsub(f7, f1, f12);
    f8 = ps_add(f2, f10);
    f7 = PSQ_L(r23, 0, 5);
    f9 = ps_merge11(f12, f11);
    f10 = ps_sub(f2, f10);
    r26 = LWZ(r23 + 0xC);
    f3 = ps_add(f2, f9);
    r9 = LWZ(r23 + 0x8);
    f9 = ps_sub(f2, f9);
    PSQ_ST(r24 += 8, f8, 0, 0);
    f9 = ps_merge10(f9, f9);
    PSQ_ST(r24 += 8, f3, 0, 0);
    f10 = ps_merge10(f10, f10);
    r26 = r26 | r9;
    PSQ_ST(r24 += 8, f9, 0, 0);
    f7 = ps_mul(f7, f6);
    PSQ_ST(r24 += 8, f10, 0, 0);
    if (--ctr != 0)
        goto L_B13C;
    goto L_B350;
L_B1EC:
    f1 = PSQ_L(r23 + 0x4, 0, 5);
    f2 = PSQ_L(r27 + 0x8, 0, 0);
    r23 += 0x10;
    f1 = ps_mul(f1, f2);
    r27 += 0x20;
    f12 = ps_sub(f7, f1);
    f13 = ps_add(f7, f1);
    r26 = LWZ(r23 + 0xC);
    f11 = ps_madd(f1, f27, f12);
    f10 = ps_nmsub(f1, f27, f13);
    f3 = ps_mul(f12, f28);
    f11 = ps_merge00(f13, f11);
    r9 = LWZ(r23 + 0x8);
    f9 = ps_nmsub(f1, f30, f3);
    f10 = ps_merge00(f10, f12);
    r25 = LWZ(r23 + 0x4);
    f9 = ps_sub(f9, f13);
    f8 = ps_nmsub(f7, f29, f3);
    r10 = LHZ(r23 + 0x2);
    f13 = ps_merge11(f13, f9);
    f3 = ps_msub(f12, f27, f9);
    f7 = PSQ_L(r23, 0, 5);
    f2 = ps_add(f11, f13);
    f8 = ps_sub(f8, f3);
    f6 = PSQ_L(r27, 0, 0);
    f12 = ps_merge11(f3, f8);
    f11 = ps_sub(f11, f13);
    PSQ_ST(r24 += 8, f2, 0, 0);
    f4 = ps_add(f10, f12);
    f1 = ps_sub(f10, f12);
    r26 = r26 | r9;
    PSQ_ST(r24 += 8, f4, 0, 0);
    f1 = ps_merge10(f1, f1);
    f11 = ps_merge10(f11, f11);
    PSQ_ST(r24 += 8, f1, 0, 0);
    f7 = ps_mul(f7, f6);
    PSQ_ST(r24 += 8, f11, 0, 0);
    if (--ctr != 0)
        goto L_B13C;
    goto L_B350;
L_B288:
    f2 = PSQ_L(r23 + 0x4, 0, 5);
    f10 = PSQ_L(r27 + 0x8, 0, 0);
    f2 = ps_mul(f2, f10);
    f13 = PSQ_L(r23 + 0x8, 0, 5);
    f9 = PSQ_L(r27 + 0x10, 0, 0);
    f4 = ps_merge01(f7, f2);
    f12 = PSQ_L(r23 + 0xC, 0, 5);
    f1 = ps_merge01(f2, f7);
    f8 = PSQ_L(r27 + 0x18, 0, 0);
    r23 += 0x10;
    f11 = ps_madd(f13, f9, f4);
    f10 = ps_nmsub(f13, f9, f4);
    f9 = ps_madd(f12, f8, f1);
    f8 = ps_nmsub(f12, f8, f1);
    r27 += 0x20;
    f4 = ps_add(f11, f9);
    f12 = ps_sub(f11, f9);
    f13 = ps_msub(f8, f27, f9);
    r26 = LWZ(r23 + 0xC);
    f3 = ps_sub(f8, f10);
    f1 = ps_add(f10, f13);
    f13 = ps_sub(f10, f13);
    f3 = ps_mul(f3, f28);
    r9 = LWZ(r23 + 0x8);
    f1 = ps_merge00(f4, f1);
    f9 = ps_nmsub(f10, f30, f3);
    f11 = ps_msub(f8, f29, f3);
    r25 = LWZ(r23 + 0x4);
    f9 = ps_sub(f9, f4);
    f13 = ps_merge00(f13, f12);
    r10 = LHZ(r23 + 0x2);
    f10 = ps_madd(f12, f27, f9);
    f8 = ps_merge11(f4, f9);
    f7 = PSQ_L(r23, 0, 5);
    f11 = ps_sub(f11, f10);
    f12 = ps_add(f1, f8);
    f6 = PSQ_L(r27, 0, 0);
    f11 = ps_merge11(f10, f11);
    f4 = ps_sub(f1, f8);
    f7 = ps_mul(f7, f6);
    f10 = ps_add(f13, f11);
    f9 = ps_sub(f13, f11);
    PSQ_ST(r24 += 8, f12, 0, 0);
    f10 = ps_merge10(f10, f10);
    PSQ_ST(r24 += 8, f9, 0, 0);
    f4 = ps_merge10(f4, f4);
    PSQ_ST(r24 += 8, f10, 0, 0);
    r26 = r26 | r9;
    PSQ_ST(r24 += 8, f4, 0, 0);
    if (--ctr != 0)
        goto L_B13C;
L_B350:
    r10 = LWZ(r11 + 0x6C8);
    r24 = r31;
    r23 = LWZ(r11 + 0x6D4);
    f7 = PSQ_L(r24 + 0x0, 0, 0);
    r26 = r10 * r6;
    f6 = PSQ_L(r24 + 0x80, 0, 0);
    f5 = PSQ_L(r24 + 0x40, 0, 0);
    r27 = r10 << 2;
    f9 = ps_add(f7, f6);
    r26 = r26 + r8;
    f4 = PSQ_L(r24 + 0xC0, 0, 0);
    f3 = ps_sub(f7, f6);
    r27 = r26 + r27;
    f9 = ps_add(f9, f31);
    r25 = 3;
    f8 = ps_add(f5, f4);
    r10 = r23 + r26;
    f2 = ps_sub(f5, f4);
    r9 = r23 + r27;
    f4 = ps_add(f9, f8);
    ctr = r25;
    f3 = ps_add(f3, f31);
L_B3A8:
    f11 = PSQ_L(r24 + 0x20, 0, 0);
    f2 = ps_msub(f2, f27, f8);
    f10 = PSQ_L(r24 + 0x60, 0, 0);
    f12 = ps_sub(f9, f8);
    f1 = ps_add(f3, f2);
    f9 = PSQ_L(r24 + 0xA0, 0, 0);
    f13 = ps_sub(f3, f2);
    f8 = PSQ_L(r24 + 0xE0, 0, 0);
    f3 = ps_add(f9, f10);
    f9 = ps_sub(f9, f10);
    f2 = ps_add(f11, f8);
    f11 = ps_sub(f11, f8);
    r24 += 0x8;
    f8 = ps_add(f2, f3);
    f10 = ps_sub(f2, f3);
    f7 = PSQ_L(r24 + 0x0, 0, 0);
    f3 = ps_add(f9, f11);
    f6 = PSQ_L(r24 + 0x80, 0, 0);
    f2 = ps_add(f4, f8);
    f3 = ps_mul(f3, f28);
    f5 = PSQ_L(r24 + 0x40, 0, 0);
    f0 = ps_sub(f4, f8);
    f9 = ps_madd(f9, f30, f3);
    f4 = PSQ_L(r24 + 0xC0, 0, 0);
    f9 = ps_sub(f9, f8);
    r26 += 0x2;
    PSQ_ST(r10 + 0x0, f2, 0, 6);
    f11 = ps_msub(f11, f29, f3);
    f2 = ps_add(f1, f9);
    f10 = ps_msub(f10, f27, f9);
    f1 = ps_sub(f1, f9);
    PSQ_ST(r10 += 8, f2, 0, 6);
    f3 = ps_add(f13, f10);
    f11 = ps_add(f11, f10);
    PSQ_ST(r10 += 8, f3, 0, 6);
    r27 += 0x2;
    f2 = ps_sub(f12, f11);
    f3 = ps_add(f12, f11);
    PSQ_ST(r10 += 8, f2, 0, 6);
    f2 = ps_sub(f13, f10);
    f9 = ps_add(f7, f6);
    PSQ_ST(r9 + 0x0, f3, 0, 6);
    f3 = ps_sub(f7, f6);
    f9 = ps_add(f9, f31);
    PSQ_ST(r9 += 8, f2, 0, 6);
    f8 = ps_add(f5, f4);
    f2 = ps_sub(f5, f4);
    PSQ_ST(r9 += 8, f1, 0, 6);
    r10 = r23 + r26;
    f4 = ps_add(f9, f8);
    PSQ_ST(r9 += 8, f0, 0, 6);
    f3 = ps_add(f3, f31);
    r9 = r23 + r27;
    if (--ctr != 0)
        goto L_B3A8;
    f11 = PSQ_L(r24 + 0x20, 0, 0);
    f2 = ps_msub(f2, f27, f8);
    f10 = PSQ_L(r24 + 0x60, 0, 0);
    f12 = ps_sub(f9, f8);
    f1 = ps_add(f3, f2);
    f9 = PSQ_L(r24 + 0xA0, 0, 0);
    f13 = ps_sub(f3, f2);
    f8 = PSQ_L(r24 + 0xE0, 0, 0);
    f3 = ps_add(f9, f10);
    f9 = ps_sub(f9, f10);
    f2 = ps_add(f11, f8);
    f11 = ps_sub(f11, f8);
    f8 = ps_add(f2, f3);
    f10 = ps_sub(f2, f3);
    f3 = ps_add(f9, f11);
    f2 = ps_add(f4, f8);
    f3 = ps_mul(f3, f28);
    f0 = ps_sub(f4, f8);
    f9 = ps_madd(f9, f30, f3);
    PSQ_ST(r10 + 0x0, f2, 0, 6);
    f9 = ps_sub(f9, f8);
    f11 = ps_msub(f11, f29, f3);
    PSQ_ST(r9 + 0x18, f0, 0, 6);
    f2 = ps_add(f1, f9);
    f10 = ps_msub(f10, f27, f9);
    f1 = ps_sub(f1, f9);
    PSQ_ST(r10 + 0x8, f2, 0, 6);
    f3 = ps_add(f13, f10);
    f11 = ps_add(f11, f10);
    PSQ_ST(r10 + 0x10, f3, 0, 6);
    f2 = ps_sub(f12, f11);
    PSQ_ST(r9 + 0x10, f1, 0, 6);
    f3 = ps_add(f12, f11);
    PSQ_ST(r10 + 0x18, f2, 0, 6);
    f2 = ps_sub(f13, f10);
    PSQ_ST(r9 + 0x0, f3, 0, 6);
    PSQ_ST(r9 + 0x8, f2, 0, 6);
    r8 += 0x20;
    r4 += 0x1;
L_B51C:
    r9 = LWZ(r7 + 0x18);
    r10 = r4 & 0xFFu;
    if (LT(r10, r9))
        goto L_B0F0;
    r4 = r9 & 0xFFu;
    r0 = r0 + r4;
    r5 += 0x1;
    r6 += 0x8;
L_B53C:
    r4 = LWZ(r7 + 0x1C);
    r8 = r5 & 0xFFu;
    if (LT(r8, r4))
        goto L_B0D8;
    r3 += 0x1;
L_B550:
    r4 = LBZ(r29 + 0x41C);
    r5 = r3 & 0xFFu;
    if (LTU(r5, r4))
        goto L_B0A8;
    r0 = LBZ(r29 + 0x41E);
    if (r0 == 0)
        goto L_B5C4;
    r3 = LHZ(r29 + 0x7B0);
    r0 = r3 - 0x1;
    STH(r29 + 0x7B0, r0);
    r0 = LHZ(r29 + 0x7B0);
    if (r0 != 0)
        goto L_B5C4;
    r4 = LHZ(r29 + 0x7AE);
    r0 = 0x21;
    r3 = 0;
    STH(r29 + 0x7B0, r4);
    r5 = 0;
    STW(r29 + 0x414, r0);
    goto L_B5B4;
L_B5A0:
    r0 = r3 & 0xFFu;
    r0 = r0 * 0x30u;
    r4 = r29 + r0;
    STH(r4 + 0x6C6, r5);
    r3 += 0x1;
L_B5B4:
    r0 = LBZ(r29 + 0x41C);
    r4 = r3 & 0xFFu;
    if (LTU(r4, r0))
        goto L_B5A0;
L_B5C4:
    r30 += 0x1;
L_B5C8:
    r0 = LHZ(r29 + 0x7A0);
    r3 = r30 & 0xFFu;
    if (LT(r3, r0))
        goto L_B05C;
    r3 = LHZ(r29 + 0x7A6);
    r0 = r3 + 0x1;
    STH(r29 + 0x7A6, r0);
    r3 = LHZ(r29 + 0x7AA);
    r0 = LHZ(r29 + 0x7A8);
    r0 = r3 + r0;
    STH(r29 + 0x7AA, r0);
}
