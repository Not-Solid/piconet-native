/* sim_axfx.c: the aux effects' sample loops (the SDK's AXFX, as F-Zero GX links it), asm-only in the decomp
 * (src/dol/<name>.s at the pinned commit 15729eaa), in C from their assembly:
 *   - fn_80023B70: the high-quality reverb's crosstalk (paired singles), called from fn_800243C4;
 *   - fn_80023D00: the high-quality reverb, one channel (fn_800243C4, once per channel);
 *   - fn_800248D4: the standard reverb, its three channels (fn_80024E3C);
 *   - fn_80024E6C and fn_80025004: the chorus, one channel at pitch step 0 and 1 (fn_80025504).
 * Assembly by evidence, as sim_imgdec.c: each function is its instructions in their order, register for register
 * (the C names are the assembly's registers; labels are the assembly's; the count register is ctr, mtctr / bdnz /
 * bdz as such), and nothing is rearranged, merged or simplified: a float operation stays where the assembly has it
 * and of the kind it has. Left out are only the frame's own instructions (stwu, stmw / lmw, the stfd / lfd of the
 * non-volatile FPRs, addi r1, blr): they save and restore the caller's registers, which the C's locals do not touch.
 *
 * Registers. A GPR is a u32. A condition field crN is its EQ bit (an int): these functions test nothing else
 * (cmpw/cmpwi then beq/bne; mcrxr's EQ is XER[CA]). xer_ca is XER's carry (addc sets it, mcrxr moves it to cr0 and
 * clears it). An FPR is, by what the assembly puts in it:
 *   - f32: a single (lfs, lfsx, the single operations, fmr of one): the reference's register holds that single
 *     widened, so an f32 is exact for it. lfs / stfs move the bits (ppc_ops.h: a scalar load then store copies them
 *     untouched; a denormal operand counts as zero in the arithmetic, as plain C does under the sim's DAZ);
 *   - double: a register an lfd fills (the constant 2^52 + 2^31, lbl_801A6FA8 / 6FF0 / 6FF8, or the stack's
 *     0x43300000:(n ^ 0x80000000), i.e. 2^52 + 2^31 + n). fsubs of two such registers is fsubs_d below; its single
 *     result stays in the double variable (exact), read as (f32) where a single operation takes it;
 *   - pair: fn_80023B70's paired registers, two f32 lanes as sim_imgdec.c holds them;
 *   - fNw: the low word fctiw / fctiwz leaves in fN, which stfiwx stores (fN is not read as a float after it).
 * ps1 after scalar operations: the recomp writes both lanes for lfs (DolRecomp scalar_fp.cpp, noteFloatLaneWrite);
 * these functions never read lane 1 of a register a scalar instruction wrote (fn_80023B70's ps_merge00 reads lane
 * 0 of f1, f2, f5..f8 and ps_muls0 lane 0 of f5), so P() below gives lane 0 the register's single and lane 1 the same.
 *
 * Arithmetic: ppc_ops.h's. fadds / fsubs / fmuls are ppc_fadds / ppc_fsubs / ppc_fmuls (one operation on singles),
 * fmadds frD, frA, frC, frB is ppc_fmadds(frA, frC, frB) and fnmsubs ppc_fnmsubs(frA, frC, frB); no fmadds here
 * has a double operand, so none needs ppc_fmadds_d. fctiw is ppc_fctiw (round to nearest, ties to even: the mode
 * the game runs in), fctiwz ppc_fctiwz (toward zero); both saturate as the reference. The paired instructions are
 * the single operations lane by lane (sim_imgdec.c; DolRecomp paired_fma.cpp): ps_mul lane by lane, ps_muls0 frC's
 * lane 0 for both lanes, ps_sum0 frD, frA, frC, frB = (frA0 + frB1, frC1), ps_merge00 = (frA0, frB0); their
 * definitions are copied from sim_imgdec.c / gfx_asm.c (static there).
 *
 * Memory: every address is a guest address; reads and writes go through the arena (big-endian). The constants are
 * read from their guest addresses as the assembly reads them (lis / lfs, lfd). The stack frame is a local byte
 * array named r1, the frame's size, written and read big-endian as the assembly does (stw then lfd: the
 * 0x43300000 trick). fn_80024E6C and fn_80025004 take the host pointer the generated caller passes (&arg1->unk_6c,
 * the memory rule) and turn it into the guest address r3 holds (SIM_A).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdint.h>
#include "sim_mem.h"
#include "ppc_ops.h"

typedef uint8_t u8;
typedef int32_t s32;
typedef uint32_t u32;
typedef float f32;

/* guest-address forms (sim_imgdec.c's, and the float ones) */
#define H(a) (ppc_mem_bias + (u32)(a))
#define LWZ(a) (sim_ld32(H(a)))
#define STW(a, v) sim_st32(H(a), (u32)(v))
#define LFS(a) (sim_ldf(H(a)))
#define LFD(a) (sim_ldd(H(a)))
#define STFS(a, v) sim_stf(H(a), (v))
#define STFIWX(a, w) sim_st32(H(a), (u32)(w))

/* fsubs of two registers that hold doubles: the exact difference rounded once to single. Here the operands are
 * 2^52 + 2^31 + n and 2^52 + 2^31 (n a signed word), so the double difference n is exact and ppc_frsp is the one
 * rounding the chip makes. The result is the single the register then holds. */
static double fsubs_d(double a, double b) { return ppc_frsp(a - b); }

/* addc rD, rA, rB: the sum, XER[CA] its carry out. mcrxr cr0: XER[SO, OV, CA] to cr0's LT, GT, EQ, then cleared;
 * the EQ bit (the carry) is the one beq reads. */
static u32 addc(u32 a, u32 b, u32 *ca) { u32 d = a + b; *ca = d < a; return d; }
static int mcrxr(u32 *ca) { int eq = (int)*ca; *ca = 0; return eq; }

/* ---- the paired-single unit (fn_80023B70): sim_imgdec.c's pair and ps_mul / ps_muls0 / ps_merge00, gfx_asm.c's
 * ps_sum0 ---- */
typedef struct { f32 p0, p1; } pair;
static pair ps_mul(pair a, pair c) { return (pair){ppc_fmuls(a.p0, c.p0), ppc_fmuls(a.p1, c.p1)}; }
static pair ps_muls0(pair a, pair c) { return (pair){ppc_fmuls(a.p0, c.p0), ppc_fmuls(a.p1, c.p0)}; }
static pair ps_merge00(pair a, pair b) { return (pair){a.p0, b.p0}; }
/* ps_sum0 d, a, c, b: (a0 + b1, c1) */
static pair ps_sum0(pair a, pair c, pair b) { return (pair){ppc_fadds(a.p0, b.p1), c.p1}; }
/* a scalar register read by a paired instruction: the single it holds (lane 1 is never read here) */
static pair P(double d) { return (pair){(f32)d, (f32)d}; }

/* ---- fn_80023B70 (0x80023B70, 0x190 bytes): the high-quality reverb's crosstalk over the 160 samples of the left
 * (r3) and right (r4) buffers, two samples of each a step: left' = left * f2 + right * f1, right' = left * f1 *
 * 1.0 + right * f2 * 1.0 (each product a single, then the sum), to the nearest integer (fctiw) ----
 * The caller (fn_800243C4) passes f1 = 0.5 * crosstalk and f2 = 1 - f1; they arrive as its registers hold them
 * (ppc_canon: the single widened). */
void fn_80023B70(u32 left_guest, u32 right_guest, f32 f1_arg, f32 f2_arg)
{
    u32 r3 = left_guest, r4 = right_guest, r5, r6, r7, r8, r9, r10, r11, ctr;
    u8 r1[0x30];
    double f0, f5, f6, f7, f8;
    pair f1 = {ppc_canon(f1_arg), ppc_canon(f1_arg)}, f2 = {ppc_canon(f2_arg), ppc_canon(f2_arg)};
    pair f3, f4, f9, f10, f11, f12, f13, f14;
    u32 f11w, f12w, f13w, f14w;

    /* stwu r1, -0x30(r1); stfd f14, 0x28(r1) */
    r5 = 0x801A0000u;                       /* lis r5, lbl_801A6FA8@ha */
    f0 = LFD(r5 + 0x6FA8);                  /* lbl_801A6FA8: 2^52 + 2^31 */
    r5 = 0x43300000u;
    sim_st32(r1 + 0x8, r5);
    sim_st32(r1 + 0x10, r5);
    sim_st32(r1 + 0x18, r5);
    sim_st32(r1 + 0x20, r5);
    f3 = ps_merge00(f2, f1);
    f4 = ps_merge00(f1, f2);
    r5 = 0x801A0000u;                       /* lis r5, lbl_801A6FB0@ha */
    f5 = LFS(r5 + 0x6FB0);                  /* lbl_801A6FB0: 1.0 */
    r5 = 0x4F;
    ctr = r5;
    r10 = 0xFFFFFFF8u;                      /* li r10, -0x8 */
    r11 = 0xFFFFFFFCu;                      /* li r11, -0x4 */
    f4 = ps_muls0(f4, P(f5));
    r6 = LWZ(r3 + 0x0);
    r7 = LWZ(r4 + 0x0);
    r6 = r6 ^ 0x80000000u;                  /* xoris r6, r6, 0x8000 */
    r8 = LWZ(r3 + 0x4);
    r7 = r7 ^ 0x80000000u;
    r9 = LWZ(r4 + 0x4);
    r8 = r8 ^ 0x80000000u;
    sim_st32(r1 + 0xC, r6);
    r9 = r9 ^ 0x80000000u;
    sim_st32(r1 + 0x14, r7);
    sim_st32(r1 + 0x1C, r8);
    sim_st32(r1 + 0x24, r9);
    f5 = sim_ldd(r1 + 0x8);
    f6 = sim_ldd(r1 + 0x10);
    f5 = fsubs_d(f5, f0);
    f7 = sim_ldd(r1 + 0x18);
    f6 = fsubs_d(f6, f0);
    f8 = sim_ldd(r1 + 0x20);
    f7 = fsubs_d(f7, f0);
    f8 = fsubs_d(f8, f0);
L_80023C08:
    f9 = ps_merge00(P(f5), P(f6));
    r6 = LWZ(r3 += 0x8);                    /* lwzu r6, 0x8(r3) */
    f10 = ps_merge00(P(f7), P(f8));
    r7 = LWZ(r4 += 0x8);
    r6 = r6 ^ 0x80000000u;
    r8 = LWZ(r3 + 0x4);
    f11 = ps_mul(f9, f3);
    r7 = r7 ^ 0x80000000u;
    f12 = ps_mul(f9, f4);
    r9 = LWZ(r4 + 0x4);
    f13 = ps_mul(f10, f3);
    r8 = r8 ^ 0x80000000u;
    f14 = ps_mul(f10, f4);
    sim_st32(r1 + 0xC, r6);
    f11 = ps_sum0(f11, f11, f11);
    r9 = r9 ^ 0x80000000u;
    f12 = ps_sum0(f12, f12, f12);
    sim_st32(r1 + 0x14, r7);
    f13 = ps_sum0(f13, f13, f13);
    sim_st32(r1 + 0x1C, r8);
    f14 = ps_sum0(f14, f14, f14);
    sim_st32(r1 + 0x24, r9);
    f11w = (u32)ppc_fctiw(f11.p0);
    f5 = sim_ldd(r1 + 0x8);
    f12w = (u32)ppc_fctiw(f12.p0);
    f6 = sim_ldd(r1 + 0x10);
    f13w = (u32)ppc_fctiw(f13.p0);
    f5 = fsubs_d(f5, f0);
    f14w = (u32)ppc_fctiw(f14.p0);
    f7 = sim_ldd(r1 + 0x18);
    STFIWX(r10 + r3, f11w);
    f6 = fsubs_d(f6, f0);
    STFIWX(r10 + r4, f12w);
    f8 = sim_ldd(r1 + 0x20);
    STFIWX(r11 + r3, f13w);
    f7 = fsubs_d(f7, f0);
    STFIWX(r11 + r4, f14w);
    f8 = fsubs_d(f8, f0);
    if (--ctr != 0)
        goto L_80023C08;
    f9 = ps_merge00(P(f5), P(f6));
    r3 = r3 + 0x8;
    f10 = ps_merge00(P(f7), P(f8));
    r4 = r4 + 0x8;
    f11 = ps_mul(f9, f3);
    f12 = ps_mul(f9, f4);
    f13 = ps_mul(f10, f3);
    f14 = ps_mul(f10, f4);
    f11 = ps_sum0(f11, f11, f11);
    f12 = ps_sum0(f12, f12, f12);
    f13 = ps_sum0(f13, f13, f13);
    f14 = ps_sum0(f14, f14, f14);
    f11w = (u32)ppc_fctiw(f11.p0);
    f12w = (u32)ppc_fctiw(f12.p0);
    f13w = (u32)ppc_fctiw(f13.p0);
    f14w = (u32)ppc_fctiw(f14.p0);
    STFIWX(r10 + r3, f11w);
    STFIWX(r10 + r4, f12w);
    STFIWX(r11 + r3, f13w);
    STFIWX(r11 + r4, f14w);
    /* lfd f14, 0x28(r1); addi r1, r1, 0x30; blr */
}

/* ---- fn_80023D00 (0x80023D00, 0x50C bytes): the high-quality reverb, channel r5 (0..2) of the state r4, over the
 * 160 samples at r3 in place: the pre-delay (when the word at 0x1A4 is not 0), three combs, two all-passes, the
 * low-pass, a third all-pass, then wet * f3 + dry * f4, toward zero (fctiwz). The pre-delay's pointer is stored at
 * the line's own address + 0x1B8 (stw r29, 0x1b8(r30)), not the state's, as retail does. ---- */
void fn_80023D00(u32 samples_guest, u32 state_guest, u32 channel)
{
    u32 r3 = samples_guest, r4 = state_guest, r5 = channel, r6, r7, r8, r9, r10, r11, r12, r14, r15, r16, r17, r18,
        r19, r20, r21, r22, r23, r24, r25, r26, r27, r28, r29, r30, r31, ctr;
    int cr0, cr1, cr5, cr6, cr7;
    u8 r1[0xC0];
    double f5, f10, f12;
    f32 f2, f3, f4, f6, f8, f9, f13, f14, f15, f16, f17, f18, f19, f20, f21, f22, f23, f24, f25;
    u32 f14w;

    /* stwu r1, -0xc0(r1); stmw r14, 0x8(r1); stfd f14..f25, 0x60..0xb8(r1) */
    sim_st32(r1 + 0x50, r5);
    sim_st32(r1 + 0x54, r4);
    r31 = 0x801A0000u;                      /* lis r31, lbl_801A6FB4@ha */
    f6 = LFS(r31 + 0x6FB4);                 /* lbl_801A6FB4: 0.3 */
    r31 = 0x801A0000u;                      /* lis r31, lbl_801A6FB8@ha */
    f9 = LFS(r31 + 0x6FB8);                 /* lbl_801A6FB8: 0.6 */
    r31 = 0x801A0000u;                      /* lis r31, lbl_801A6FA8@ha */
    f5 = LFD(r31 + 0x6FA8);                 /* lbl_801A6FA8: 2^52 + 2^31 */
    f2 = LFS(r4 + 0x168);
    f15 = LFS(r4 + 0x1A0);
    f8 = LFS(r4 + 0x19C);
    f3 = ppc_fmuls(f8, f9);
    f4 = ppc_fsubs(f9, f3);
    r30 = r5 << 1;
    r30 = r30 + r5;
    r31 = r30 * 0x14u;
    r29 = r4 + 0xB4;
    r29 = r29 + r31;
    r27 = r4 + 0x0;
    r27 = r27 + r31;
    r31 = r30 << 2;
    r31 = r31 + r4;
    f22 = LFS(r31 + 0x16C);
    f23 = LFS(r31 + 0x170);
    f24 = LFS(r31 + 0x174);
    r31 = r5 << 2;
    r31 = r31 + r4;
    f25 = LFS(r31 + 0x190);
    r31 = LWZ(r4 + 0x1A4);
    r30 = 0x43300000u;
    sim_st32(r1 + 0x58, r30);
    r22 = r31 - 0x1;
    r22 = r22 << 2;
    r28 = r5 << 2;
    r28 = r28 + r4;
    cr7 = r31 == 0;                         /* cmpwi cr7, r31, 0x0 */
    r21 = LWZ(r29 + 0x0);
    r20 = LWZ(r29 + 0x4);
    r19 = LWZ(r29 + 0x14);
    r18 = LWZ(r29 + 0x18);
    r17 = LWZ(r29 + 0x28);
    r16 = LWZ(r29 + 0x2C);
    f16 = LFS(r29 + 0x10);
    f17 = LFS(r29 + 0x24);
    f18 = LFS(r29 + 0x38);
    r25 = LWZ(r29 + 0x8);
    r24 = LWZ(r29 + 0x1C);
    r23 = LWZ(r29 + 0x30);
    r4 = LWZ(r29 + 0xC);
    r5 = LWZ(r29 + 0x20);
    r6 = LWZ(r29 + 0x34);
    r12 = LWZ(r27 + 0x0);
    r11 = LWZ(r27 + 0x4);
    r10 = LWZ(r27 + 0x14);
    r9 = LWZ(r27 + 0x18);
    r8 = LWZ(r27 + 0x28);
    r7 = LWZ(r27 + 0x2C);
    f19 = LFS(r27 + 0x10);
    f20 = LFS(r27 + 0x24);
    f21 = LFS(r27 + 0x38);
    r15 = LWZ(r27 + 0x8);
    r14 = LWZ(r27 + 0x1C);
    r30 = LWZ(r3 + 0x0);
    r30 = r30 ^ 0x80000000u;                /* xoris r30, r30, 0x8000 */
    sim_st32(r1 + 0x5C, r30);
    f12 = sim_ldd(r1 + 0x58);
    f12 = fsubs_d(f12, f5);
    r31 = 0x9F;
    ctr = r31;
L_80023E4C:
    f13 = (f32)f12;                         /* fmr f13, f12 */
    if (cr7)
        goto L_80023E7C;
    r30 = LWZ(r28 + 0x1AC);
    r29 = LWZ(r28 + 0x1B8);
    r31 = r22 + r30;
    r29 = r29 + 0x4;
    f13 = LFS(r29 - 0x4);
    cr0 = r29 == r31;
    STFS(r29 - 0x4, (f32)f12);
    if (!cr0)
        goto L_80023E78;
    r29 = r30;
L_80023E78:
    STW(r30 + 0x1B8, r29);
L_80023E7C:
    f8 = ppc_fmadds(f22, f16, f13);
    r29 = LWZ(r3 += 0x4);                   /* lwzu r29, 0x4(r3) */
    f9 = ppc_fmadds(f23, f17, f13);
    STFS(r4 + r21, f8);                     /* stfsx f8, r4, r21 */
    r21 = r21 + 0x4;
    STFS(r5 + r19, f9);
    f14 = LFS(r4 + r20);                    /* lfsx f14, r4, r20 */
    r20 = r20 + 0x4;
    f17 = LFS(r5 + r18);
    cr0 = r21 == r25;
    cr1 = r20 == r25;
    r19 = r19 + 0x4;
    r18 = r18 + 0x4;
    f16 = f14;                              /* fmr f16, f14 */
    cr5 = r19 == r24;
    f14 = ppc_fadds(f14, f17);
    cr6 = r18 == r24;
    if (!cr0)
        goto L_80023EC8;
    r21 = 0;
L_80023EC8:
    f8 = ppc_fmadds(f24, f18, f13);
    if (!cr1)
        goto L_80023ED4;
    r20 = 0;
L_80023ED4:
    STFS(r6 + r17, f8);
    r17 = r17 + 0x4;
    if (!cr5)
        goto L_80023EE4;
    r19 = 0;
L_80023EE4:
    f18 = LFS(r6 + r16);
    r16 = r16 + 0x4;
    cr0 = r17 == r23;
    if (!cr6)
        goto L_80023EF8;
    r18 = 0;
L_80023EF8:
    f14 = ppc_fadds(f14, f18);
    cr1 = r16 == r23;
    r26 = LWZ(r27 + 0xC);
    f9 = ppc_fmadds(f2, f19, f14);
    if (!cr0)
        goto L_80023F10;
    r17 = 0;
L_80023F10:
    if (!cr1)
        goto L_80023F18;
    r16 = 0;
L_80023F18:
    r29 = r29 ^ 0x80000000u;
    STFS(r26 + r12, f9);
    f14 = ppc_fnmsubs(f2, f9, f19);
    r12 = r12 + 0x4;
    f19 = LFS(r26 + r11);
    cr5 = r12 == r15;
    r11 = r11 + 0x4;
    r26 = LWZ(r27 + 0x20);
    cr6 = r11 == r15;
    f8 = ppc_fmadds(f2, f20, f14);
    if (!cr5)
        goto L_80023F48;
    r12 = 0;
L_80023F48:
    sim_st32(r1 + 0x5C, r29);
    STFS(r26 + r10, f8);
    f14 = ppc_fnmsubs(f2, f8, f20);
    r10 = r10 + 0x4;
    if (!cr6)
        goto L_80023F60;
    r11 = 0;
L_80023F60:
    f20 = LFS(r26 + r9);
    cr0 = r10 == r14;
    f14 = ppc_fmuls(f14, f6);
    r9 = r9 + 0x4;
    cr1 = r9 == r14;
    f10 = sim_ldd(r1 + 0x58);
    f14 = ppc_fmadds(f15, f25, f14);
    if (!cr0)
        goto L_80023F84;
    r10 = 0;
L_80023F84:
    r26 = LWZ(r27 + 0x34);
    f9 = ppc_fmadds(f2, f21, f14);
    f25 = f14;
    if (!cr1)
        goto L_80023F98;
    r9 = 0;
L_80023F98:
    STFS(r26 + r8, f9);
    f14 = ppc_fnmsubs(f2, f9, f21);
    r31 = LWZ(r27 + 0x30);
    f8 = ppc_fmuls(f4, (f32)f12);
    f21 = LFS(r26 + r7);
    r8 = r8 + 0x4;
    r7 = r7 + 0x4;
    f14 = ppc_fmadds(f3, f14, f8);
    cr5 = r8 == r31;
    cr6 = r7 == r31;
    f14w = (u32)ppc_fctiwz(f14);
    if (!cr5)
        goto L_80023FCC;
    r8 = 0;
L_80023FCC:
    if (!cr6)
        goto L_80023FD4;
    r7 = 0;
L_80023FD4:
    r31 = 0xFFFFFFFCu;                      /* li r31, -0x4 */
    f12 = fsubs_d(f10, f5);
    STFIWX(r3 + r31, f14w);                 /* stfiwx f14, r3, r31 */
    if (--ctr != 0)
        goto L_80023E4C;
    f13 = (f32)f12;                         /* fmr f13, f12 */
    if (cr7)
        goto L_80024014;
    r30 = LWZ(r28 + 0x1AC);
    r29 = LWZ(r28 + 0x1B8);
    r31 = r22 + r30;
    r29 = r29 + 0x4;
    f13 = LFS(r29 - 0x4);
    cr0 = r29 == r31;
    STFS(r29 - 0x4, (f32)f12);
    if (!cr0)
        goto L_80024010;
    r29 = r30;
L_80024010:
    STW(r30 + 0x1B8, r29);
L_80024014:
    f8 = ppc_fmadds(f22, f16, f13);
    f9 = ppc_fmadds(f23, f17, f13);
    STFS(r4 + r21, f8);
    r21 = r21 + 0x4;
    STFS(r5 + r19, f9);
    f14 = LFS(r4 + r20);
    r20 = r20 + 0x4;
    f17 = LFS(r5 + r18);
    cr0 = r21 == r25;
    cr1 = r20 == r25;
    r19 = r19 + 0x4;
    r18 = r18 + 0x4;
    f16 = f14;
    cr5 = r19 == r24;
    f14 = ppc_fadds(f14, f17);
    cr6 = r18 == r24;
    if (!cr0)
        goto L_8002405C;
    r21 = 0;
L_8002405C:
    f8 = ppc_fmadds(f24, f18, f13);
    if (!cr1)
        goto L_80024068;
    r20 = 0;
L_80024068:
    STFS(r6 + r17, f8);
    r17 = r17 + 0x4;
    if (!cr5)
        goto L_80024078;
    r19 = 0;
L_80024078:
    f18 = LFS(r6 + r16);
    r16 = r16 + 0x4;
    cr0 = r17 == r23;
    if (!cr6)
        goto L_8002408C;
    r18 = 0;
L_8002408C:
    f14 = ppc_fadds(f14, f18);
    cr1 = r16 == r23;
    r26 = LWZ(r27 + 0xC);
    f9 = ppc_fmadds(f2, f19, f14);
    if (!cr0)
        goto L_800240A4;
    r17 = 0;
L_800240A4:
    if (!cr1)
        goto L_800240AC;
    r16 = 0;
L_800240AC:
    STFS(r26 + r12, f9);
    f14 = ppc_fnmsubs(f2, f9, f19);
    r12 = r12 + 0x4;
    f19 = LFS(r26 + r11);
    cr5 = r12 == r15;
    r11 = r11 + 0x4;
    r26 = LWZ(r27 + 0x20);
    cr6 = r11 == r15;
    f8 = ppc_fmadds(f2, f20, f14);
    if (!cr5)
        goto L_800240D8;
    r12 = 0;
L_800240D8:
    STFS(r26 + r10, f8);
    f14 = ppc_fnmsubs(f2, f8, f20);
    r10 = r10 + 0x4;
    if (!cr6)
        goto L_800240EC;
    r11 = 0;
L_800240EC:
    f20 = LFS(r26 + r9);
    cr0 = r10 == r14;
    f14 = ppc_fmuls(f14, f6);
    r9 = r9 + 0x4;
    cr1 = r9 == r14;
    f14 = ppc_fmadds(f15, f25, f14);
    if (!cr0)
        goto L_8002410C;
    r10 = 0;
L_8002410C:
    r26 = LWZ(r27 + 0x34);
    r5 = sim_ld32(r1 + 0x50);
    r4 = sim_ld32(r1 + 0x54);
    f9 = ppc_fmadds(f2, f21, f14);
    f25 = f14;
    if (!cr1)
        goto L_80024128;
    r9 = 0;
L_80024128:
    STFS(r26 + r8, f9);
    f14 = ppc_fnmsubs(f2, f9, f21);
    r29 = LWZ(r27 + 0x30);
    f8 = ppc_fmuls(f4, (f32)f12);
    f21 = LFS(r26 + r7);
    r8 = r8 + 0x4;
    r7 = r7 + 0x4;
    f14 = ppc_fmadds(f3, f14, f8);
    cr5 = r8 == r29;
    cr6 = r7 == r29;
    f14w = (u32)ppc_fctiwz(f14);
    if (!cr5)
        goto L_8002415C;
    r8 = 0;
L_8002415C:
    if (!cr6)
        goto L_80024164;
    r7 = 0;
L_80024164:
    r30 = r5 << 1;
    r30 = r30 + r5;
    r31 = r30 * 0x14u;
    STFIWX(r3, f14w);                       /* stfiwx f14, r0, r3 (rA = 0) */
    r29 = r4 + 0xB4;
    r29 = r29 + r31;
    STW(r29 + 0x0, r21);
    STW(r29 + 0x4, r20);
    STW(r29 + 0x14, r19);
    STW(r29 + 0x18, r18);
    STW(r29 + 0x28, r17);
    STW(r29 + 0x2C, r16);
    STFS(r29 + 0x10, f16);
    STFS(r29 + 0x24, f17);
    STFS(r29 + 0x38, f18);
    STW(r27 + 0x0, r12);
    STW(r27 + 0x4, r11);
    STW(r27 + 0x14, r10);
    STW(r27 + 0x18, r9);
    STW(r27 + 0x28, r8);
    STW(r27 + 0x2C, r7);
    STFS(r27 + 0x10, f19);
    STFS(r27 + 0x24, f20);
    STFS(r27 + 0x38, f21);
    r31 = r5 << 2;
    r31 = r31 + r4;
    STFS(r31 + 0x190, f25);
    /* lfd f14..f25, 0x60..0xb8(r1); lmw r14, 0x8(r1); addi r1, r1, 0xc0; blr */
}

/* ---- fn_800248D4 (0x800248D4, 0x3B4 bytes): the standard reverb of the state r4 over its three channels, 160
 * samples each, from r3 on (the three buffers one after the other): the pre-delay (when the word at 0x120 is not
 * 0), two combs, an all-pass, the low-pass, a second all-pass, then wet * f3 + dry * f4, toward zero (fctiwz) ----
 * Returns r3 as the blr leaves it: samples_guest + 3 * 160 * 4 (lwzu advances it 159 words a channel, the addi one
 * more). fn_80024E3C returns it. */
u32 fn_800248D4(u32 samples_guest, u32 state_guest)
{
    u32 r3 = samples_guest, r4 = state_guest, r5, r6, r7, r8, r9, r10, r11, r12, r17, r18, r19, r20, r21, r22, r23,
        r24, r25, r26, r27, r28, r29, r30, r31, ctr;
    int cr0, cr1, cr5, cr6, cr7;
    u8 r1[0x90];
    double f5, f10, f12;
    f32 f2, f3, f4, f6, f7, f8, f9, f11, f13, f14, f15, f16, f17, f18, f19, f20;
    u32 f14w;

    /* stwu r1, -0x90(r1); stmw r17, 0x8(r1); stfd f14..f20, 0x58..0x88(r1) */
    r31 = 0x801A0000u;                      /* lis r31, lbl_801A6FE8@ha */
    f6 = LFS(r31 + 0x6FE8);                 /* lbl_801A6FE8: 0.3 */
    r31 = 0x801A0000u;                      /* lis r31, lbl_801A6FEC@ha */
    f9 = LFS(r31 + 0x6FEC);                 /* lbl_801A6FEC: 0.6 */
    r31 = 0x801A0000u;                      /* lis r31, lbl_801A6FF0@ha */
    f5 = LFD(r31 + 0x6FF0);                 /* lbl_801A6FF0: 2^52 + 2^31 */
    f2 = LFS(r4 + 0xF0);
    f11 = LFS(r4 + 0x11C);
    f8 = LFS(r4 + 0x118);
    f3 = ppc_fmuls(f8, f9);
    f4 = ppc_fsubs(f9, f3);
    r30 = 0x43300000u;
    sim_st32(r1 + 0x50, r30);
    r5 = 0;
L_80024930:
    r31 = r5 << 3;
    r31 = r31 + r4;
    f19 = LFS(r31 + 0xF4);
    f20 = LFS(r31 + 0xF8);
    r31 = r5 << 2;
    r31 = r31 + r4;
    f7 = LFS(r31 + 0x10C);
    r27 = LWZ(r31 + 0x124);
    r28 = LWZ(r31 + 0x130);
    r31 = LWZ(r4 + 0x120);
    r22 = r31 - 0x1;
    r22 = r22 << 2;
    r22 = r22 + r27;
    cr7 = r31 == 0;                         /* cmpwi cr7, r31, 0x0 */
    r31 = r5 * 0x28u;
    r29 = r4 + 0x78;
    r29 = r29 + r31;
    r30 = r4 + 0x0;
    r30 = r30 + r31;
    r21 = LWZ(r29 + 0x0);
    r20 = LWZ(r29 + 0x4);
    r19 = LWZ(r29 + 0x14);
    r18 = LWZ(r29 + 0x18);
    f15 = LFS(r29 + 0x10);
    f16 = LFS(r29 + 0x24);
    r26 = LWZ(r29 + 0x8);
    r25 = LWZ(r29 + 0x1C);
    r7 = LWZ(r29 + 0xC);
    r8 = LWZ(r29 + 0x20);
    r12 = LWZ(r30 + 0x0);
    r11 = LWZ(r30 + 0x4);
    r10 = LWZ(r30 + 0x14);
    r9 = LWZ(r30 + 0x18);
    f17 = LFS(r30 + 0x10);
    f18 = LFS(r30 + 0x24);
    r24 = LWZ(r30 + 0x8);
    r23 = LWZ(r30 + 0x1C);
    r17 = LWZ(r30 + 0xC);
    r6 = LWZ(r30 + 0x20);
    r30 = LWZ(r3 + 0x0);
    r30 = r30 ^ 0x80000000u;                /* xoris r30, r30, 0x8000 */
    sim_st32(r1 + 0x54, r30);
    f12 = sim_ldd(r1 + 0x50);
    f12 = fsubs_d(f12, f5);
    r31 = 0x9F;
    ctr = r31;
L_800249E8:
    f13 = (f32)f12;                         /* fmr f13, f12 */
    if (cr7)
        goto L_80024A08;
    f13 = LFS(r28 + 0x0);
    r28 = r28 + 0x4;
    cr0 = r28 == r22;
    STFS(r28 - 0x4, (f32)f12);
    if (!cr0)
        goto L_80024A08;
    r28 = r27;
L_80024A08:
    f8 = ppc_fmadds(f19, f15, f13);
    r29 = LWZ(r3 += 0x4);                   /* lwzu r29, 0x4(r3) */
    f9 = ppc_fmadds(f20, f16, f13);
    STFS(r7 + r21, f8);                     /* stfsx f8, r7, r21 */
    r21 = r21 + 0x4;
    STFS(r8 + r19, f9);
    f14 = LFS(r7 + r20);                    /* lfsx f14, r7, r20 */
    r20 = r20 + 0x4;
    f16 = LFS(r8 + r18);
    cr0 = r21 == r26;
    cr1 = r20 == r26;
    r19 = r19 + 0x4;
    r18 = r18 + 0x4;
    f15 = f14;                              /* fmr f15, f14 */
    cr5 = r19 == r25;
    f14 = ppc_fadds(f14, f16);
    cr6 = r18 == r25;
    if (!cr0)
        goto L_80024A54;
    r21 = 0;
L_80024A54:
    r29 = r29 ^ 0x80000000u;
    f9 = ppc_fmadds(f2, f17, f14);
    if (!cr1)
        goto L_80024A64;
    r20 = 0;
L_80024A64:
    sim_st32(r1 + 0x54, r29);
    if (!cr5)
        goto L_80024A70;
    r19 = 0;
L_80024A70:
    STFS(r17 + r12, f9);
    f14 = ppc_fnmsubs(f2, f9, f17);
    r12 = r12 + 0x4;
    if (!cr6)
        goto L_80024A84;
    r18 = 0;
L_80024A84:
    f17 = LFS(r17 + r11);
    cr5 = r12 == r24;
    r11 = r11 + 0x4;
    cr6 = r11 == r24;
    if (!cr5)
        goto L_80024A9C;
    r12 = 0;
L_80024A9C:
    if (!cr6)
        goto L_80024AA4;
    r11 = 0;
L_80024AA4:
    f14 = ppc_fmuls(f14, f6);
    f10 = sim_ldd(r1 + 0x50);
    f14 = ppc_fmadds(f11, f7, f14);
    f9 = ppc_fmadds(f2, f18, f14);
    f7 = f14;                               /* fmr f7, f14 */
    STFS(r6 + r10, f9);
    f14 = ppc_fnmsubs(f2, f9, f18);
    f8 = ppc_fmuls(f4, (f32)f12);
    f18 = LFS(r6 + r9);
    r10 = r10 + 0x4;
    r9 = r9 + 0x4;
    f14 = ppc_fmadds(f3, f14, f8);
    cr5 = r10 == r23;
    cr6 = r9 == r23;
    f14w = (u32)ppc_fctiwz(f14);
    if (!cr5)
        goto L_80024AE8;
    r10 = 0;
L_80024AE8:
    if (!cr6)
        goto L_80024AF0;
    r9 = 0;
L_80024AF0:
    r31 = 0xFFFFFFFCu;                      /* li r31, -0x4 */
    f12 = fsubs_d(f10, f5);
    STFIWX(r3 + r31, f14w);                 /* stfiwx f14, r3, r31 */
    if (--ctr != 0)
        goto L_800249E8;
    f13 = (f32)f12;                         /* fmr f13, f12 */
    if (cr7)
        goto L_80024B20;
    f13 = LFS(r28 + 0x0);
    r28 = r28 + 0x4;
    cr0 = r28 == r22;
    STFS(r28 - 0x4, (f32)f12);
    if (!cr0)
        goto L_80024B20;
    r28 = r27;
L_80024B20:
    f8 = ppc_fmadds(f19, f15, f13);
    f9 = ppc_fmadds(f20, f16, f13);
    STFS(r7 + r21, f8);
    r21 = r21 + 0x4;
    STFS(r8 + r19, f9);
    f14 = LFS(r7 + r20);
    r20 = r20 + 0x4;
    f16 = LFS(r8 + r18);
    cr0 = r21 == r26;
    cr1 = r20 == r26;
    r19 = r19 + 0x4;
    r18 = r18 + 0x4;
    f15 = f14;
    cr5 = r19 == r25;
    f14 = ppc_fadds(f14, f16);
    cr6 = r18 == r25;
    if (!cr0)
        goto L_80024B68;
    r21 = 0;
L_80024B68:
    f9 = ppc_fmadds(f2, f17, f14);
    if (!cr1)
        goto L_80024B74;
    r20 = 0;
L_80024B74:
    if (!cr5)
        goto L_80024B7C;
    r19 = 0;
L_80024B7C:
    STFS(r17 + r12, f9);
    f14 = ppc_fnmsubs(f2, f9, f17);
    r12 = r12 + 0x4;
    if (!cr6)
        goto L_80024B90;
    r18 = 0;
L_80024B90:
    f17 = LFS(r17 + r11);
    cr5 = r12 == r24;
    r11 = r11 + 0x4;
    cr6 = r11 == r24;
    if (!cr5)
        goto L_80024BA8;
    r12 = 0;
L_80024BA8:
    if (!cr6)
        goto L_80024BB0;
    r11 = 0;
L_80024BB0:
    f14 = ppc_fmuls(f14, f6);
    f14 = ppc_fmadds(f11, f7, f14);
    r31 = r5 * 0x28u;
    f9 = ppc_fmadds(f2, f18, f14);
    f7 = f14;
    r29 = r4 + 0x78;
    r29 = r29 + r31;
    STFS(r6 + r10, f9);
    f14 = ppc_fnmsubs(f2, f9, f18);
    f8 = ppc_fmuls(f4, (f32)f12);
    f18 = LFS(r6 + r9);
    r10 = r10 + 0x4;
    r9 = r9 + 0x4;
    f14 = ppc_fmadds(f3, f14, f8);
    cr5 = r10 == r23;
    cr6 = r9 == r23;
    f14w = (u32)ppc_fctiwz(f14);
    if (!cr5)
        goto L_80024BFC;
    r10 = 0;
L_80024BFC:
    if (!cr6)
        goto L_80024C04;
    r9 = 0;
L_80024C04:
    r30 = r4 + 0x0;
    r30 = r30 + r31;
    STFIWX(r3, f14w);                       /* stfiwx f14, r0, r3 (rA = 0) */
    STW(r29 + 0x0, r21);
    STW(r29 + 0x4, r20);
    STW(r29 + 0x14, r19);
    STW(r29 + 0x18, r18);
    r3 = r3 + 0x4;
    STFS(r29 + 0x10, f15);
    STFS(r29 + 0x24, f16);
    r31 = r5 << 2;
    r31 = r31 + r4;
    r5 = r5 + 0x1;
    STW(r30 + 0x0, r12);
    STW(r30 + 0x4, r11);
    STW(r30 + 0x14, r10);
    STW(r30 + 0x18, r9);
    cr0 = r5 == 3;                          /* cmpwi r5, 0x3 */
    STFS(r30 + 0x10, f17);
    STFS(r30 + 0x24, f18);
    STFS(r31 + 0x10C, f7);
    STW(r31 + 0x130, r28);
    if (!cr0)
        goto L_80024930;
    /* lfd f14..f20, 0x58..0x88(r1); lmw r17, 0x8(r1); addi r1, r1, 0x90; blr */
    return r3;
}

/* ---- fn_80024E6C (0x80024E6C, 0x198 bytes): the chorus, one channel, pitch step 0 (fn_80025504 when the word
 * at +0x18 is 0). The block at r3 (the state's +0x6C): +0 the output pointer, +4 the sample ring, +8 the three
 * kept samples, +0xC / +0x10 the position (fraction, ring index), +0x14 the fraction's step, +0x1C the ring's
 * length, +0x20 the index it wraps to. 160 samples: the four samples f1..f4 times the four weights of
 * lbl_80128190's row (the fraction's top bits), toward zero (fctiwz); a carry of the fraction shifts in the next
 * sample of the ring. ---- */
void fn_80024E6C(void *p)
{
    u32 r3 = SIM_A(p), r4, r5, r6, r7, r8, r9, r10, r11, r12, r26, r27, r28, r29, r30, r31, ctr, xer_ca = 0;
    int cr0;
    u8 r1[0x40];
    double f1, f2, f3, f4, f9;
    f32 f5, f6, f7, f8, f10;
    u32 f1w, f2w, f3w, f10w;

    /* stwu r1, -0x40(r1); stmw r26, 0x28(r1) */
    r4 = LWZ(r3 + 0xC);
    r5 = LWZ(r3 + 0x10);
    r6 = LWZ(r3 + 0x14);
    r8 = LWZ(r3 + 0x1C);
    r7 = LWZ(r3 + 0x20);
    r31 = LWZ(r3 + 0x4);
    r30 = LWZ(r3 + 0x0);
    r9 = LWZ(r3 + 0x8);
    r10 = 0x43300000u;
    sim_st32(r1 + 0x8, r10);
    sim_st32(r1 + 0x10, r10);
    sim_st32(r1 + 0x18, r10);
    sim_st32(r1 + 0x20, r10);
    r10 = 0x801A0000u;                      /* lis r10, lbl_801A6FF8@ha */
    f9 = LFD(r10 + 0x6FF8);                 /* lbl_801A6FF8: 2^52 + 2^31 */
    r10 = r5 << 2;
    r11 = LWZ(r9 + 0x0);
    r29 = LWZ(r9 + 0x4);
    r28 = LWZ(r9 + 0x8);
    r27 = LWZ(r31 + r10);                   /* lwzx r27, r31, r10 */
    r11 = r11 ^ 0x80000000u;                /* xoris r11, r11, 0x8000 */
    r29 = r29 ^ 0x80000000u;
    sim_st32(r1 + 0xC, r11);
    r28 = r28 ^ 0x80000000u;
    sim_st32(r1 + 0x14, r29);
    r27 = r27 ^ 0x80000000u;
    sim_st32(r1 + 0x1C, r28);
    f1 = sim_ldd(r1 + 0x8);
    sim_st32(r1 + 0x24, r27);
    f2 = sim_ldd(r1 + 0x10);
    f1 = fsubs_d(f1, f9);
    f3 = sim_ldd(r1 + 0x18);
    f2 = fsubs_d(f2, f9);
    f4 = sim_ldd(r1 + 0x20);
    f3 = fsubs_d(f3, f9);
    f4 = fsubs_d(f4, f9);
    r26 = 0xFFFFFFFCu;                      /* li r26, -0x4 */
    r12 = 0x80130000u;                      /* lis r12, lbl_80128190@ha */
    r12 = r12 - 0x7E70u;                    /* addi r12, r12, lbl_80128190@l (-0x7E70) */
    r9 = 0xA0;
    ctr = r9;
L_80024F18:
    r10 = ppc_rlwinm(r4, 7, 21, 27);
    r4 = addc(r4, r6, &xer_ca);
    r10 = r10 + r12;
    cr0 = mcrxr(&xer_ca);
    f5 = LFS(r10 + 0x0);
    if (cr0)
        goto L_80024F60;
    f6 = LFS(r10 + 0x4);
    f10 = ppc_fmuls((f32)f1, f5);
    f7 = LFS(r10 + 0x8);
    f10 = ppc_fmadds((f32)f2, f6, f10);
    f8 = LFS(r10 + 0xC);
    f10 = ppc_fmadds((f32)f3, f7, f10);
    r30 = r30 + 0x4;
    f10 = ppc_fmadds((f32)f4, f8, f10);
    f10w = (u32)ppc_fctiwz(f10);
    STFIWX(r26 + r30, f10w);                /* stfiwx f10, r26, r30 */
    if (--ctr != 0)
        goto L_80024F18;
    goto L_80024FCC;
L_80024F60:
    r5 = r5 + 0x1;
    f6 = LFS(r10 + 0x4);
    f10 = ppc_fmuls((f32)f1, f5);
    cr0 = r5 == r8;
    f1 = f2;                                /* fmr f1, f2 */
    f7 = LFS(r10 + 0x8);
    f10 = ppc_fmadds((f32)f2, f6, f10);
    f2 = f3;
    f8 = LFS(r10 + 0xC);
    f10 = ppc_fmadds((f32)f3, f7, f10);
    r30 = r30 + 0x4;
    f3 = f4;
    if (!cr0)
        goto L_80024F98;
    r5 = r7;
L_80024F98:
    f10 = ppc_fmadds((f32)f4, f8, f10);
    r9 = r5 << 2;
    if (--ctr == 0)
        goto L_80024FC4;
    r10 = LWZ(r9 + r31);                    /* lwzx r10, r9, r31 */
    f10w = (u32)ppc_fctiwz(f10);
    r10 = r10 ^ 0x80000000u;
    sim_st32(r1 + 0xC, r10);
    STFIWX(r26 + r30, f10w);
    f4 = sim_ldd(r1 + 0x8);
    f4 = fsubs_d(f4, f9);
    goto L_80024F18;
L_80024FC4:
    f10w = (u32)ppc_fctiwz(f10);
    STFIWX(r26 + r30, f10w);
L_80024FCC:
    r9 = LWZ(r3 + 0x8);
    f1w = (u32)ppc_fctiwz(f1);
    f2w = (u32)ppc_fctiwz(f2);
    f3w = (u32)ppc_fctiwz(f3);
    STFIWX(r9, f1w);                        /* stfiwx f1, r0, r9 (rA = 0) */
    r10 = r9 + 0x4;
    STFIWX(r10, f2w);
    r10 = r9 + 0x8;
    STFIWX(r10, f3w);
    STW(r3 + 0xC, r4);
    STW(r3 + 0x10, r5);
    /* lmw r26, 0x28(r1); addi r1, r1, 0x40; blr */
}

/* ---- fn_80025004 (0x80025004, 0x1EC bytes): the chorus at pitch step 1 (fn_80025504 when the word at +0x18 is
 * 1): fn_80024E6C's block and sum, the ring index advanced by one each sample and by two on a carry ---- */
void fn_80025004(void *p)
{
    u32 r3 = SIM_A(p), r4, r5, r6, r7, r8, r9, r10, r11, r12, r26, r27, r28, r29, r30, r31, ctr, xer_ca = 0;
    int cr0;
    u8 r1[0x40];
    double f1, f2, f3, f4, f9;
    f32 f5, f6, f7, f8, f10;
    u32 f1w, f2w, f3w, f10w;

    /* stwu r1, -0x40(r1); stmw r26, 0x28(r1) */
    r4 = LWZ(r3 + 0xC);
    r5 = LWZ(r3 + 0x10);
    r6 = LWZ(r3 + 0x14);
    r8 = LWZ(r3 + 0x1C);
    r7 = LWZ(r3 + 0x20);
    r31 = LWZ(r3 + 0x4);
    r30 = LWZ(r3 + 0x0);
    r9 = LWZ(r3 + 0x8);
    r10 = 0x43300000u;
    sim_st32(r1 + 0x8, r10);
    sim_st32(r1 + 0x10, r10);
    sim_st32(r1 + 0x18, r10);
    sim_st32(r1 + 0x20, r10);
    r10 = 0x801A0000u;                      /* lis r10, lbl_801A6FF8@ha */
    f9 = LFD(r10 + 0x6FF8);                 /* lbl_801A6FF8: 2^52 + 2^31 */
    r10 = r5 << 2;
    r11 = LWZ(r9 + 0x0);
    r29 = LWZ(r9 + 0x4);
    r28 = LWZ(r9 + 0x8);
    r27 = LWZ(r31 + r10);                   /* lwzx r27, r31, r10 */
    r11 = r11 ^ 0x80000000u;                /* xoris r11, r11, 0x8000 */
    r29 = r29 ^ 0x80000000u;
    sim_st32(r1 + 0xC, r11);
    r28 = r28 ^ 0x80000000u;
    sim_st32(r1 + 0x14, r29);
    r27 = r27 ^ 0x80000000u;
    sim_st32(r1 + 0x1C, r28);
    f1 = sim_ldd(r1 + 0x8);
    sim_st32(r1 + 0x24, r27);
    f2 = sim_ldd(r1 + 0x10);
    f1 = fsubs_d(f1, f9);
    f3 = sim_ldd(r1 + 0x18);
    f2 = fsubs_d(f2, f9);
    f4 = sim_ldd(r1 + 0x20);
    f3 = fsubs_d(f3, f9);
    f4 = fsubs_d(f4, f9);
    r26 = 0xFFFFFFFCu;                      /* li r26, -0x4 */
    r12 = 0x80130000u;                      /* lis r12, lbl_80128190@ha */
    r12 = r12 - 0x7E70u;                    /* addi r12, r12, lbl_80128190@l (-0x7E70) */
    r9 = 0xA0;
    ctr = r9;
L_800250B0:
    r10 = ppc_rlwinm(r4, 7, 21, 27);
    r4 = addc(r4, r6, &xer_ca);
    r10 = r10 + r12;
    cr0 = mcrxr(&xer_ca);
    r5 = r5 + 0x1;
    f5 = LFS(r10 + 0x0);
    if (cr0)
        goto L_8002512C;
    f6 = LFS(r10 + 0x4);
    f10 = ppc_fmuls((f32)f1, f5);
    cr0 = r5 == r8;
    f1 = f2;                                /* fmr f1, f2 */
    f7 = LFS(r10 + 0x8);
    f10 = ppc_fmadds((f32)f2, f6, f10);
    f2 = f3;
    f8 = LFS(r10 + 0xC);
    f10 = ppc_fmadds((f32)f3, f7, f10);
    r30 = r30 + 0x4;
    f3 = f4;
    if (!cr0)
        goto L_80025100;
    r5 = r7;
L_80025100:
    f10 = ppc_fmadds((f32)f4, f8, f10);
    r9 = r5 << 2;
    if (--ctr == 0)
        goto L_800251B0;
    r10 = LWZ(r9 + r31);                    /* lwzx r10, r9, r31 */
    f10w = (u32)ppc_fctiwz(f10);
    r10 = r10 ^ 0x80000000u;
    sim_st32(r1 + 0xC, r10);
    STFIWX(r26 + r30, f10w);                /* stfiwx f10, r26, r30 */
    f4 = sim_ldd(r1 + 0x8);
    f4 = fsubs_d(f4, f9);
    goto L_800250B0;
L_8002512C:
    cr0 = r5 == r8;
    f6 = LFS(r10 + 0x4);
    if (!cr0)
        goto L_8002513C;
    r5 = r7;
L_8002513C:
    r11 = r5 << 2;
    r5 = r5 + 0x1;
    r29 = LWZ(r11 + r31);                   /* lwzx r29, r11, r31 */
    f10 = ppc_fmuls((f32)f1, f5);
    cr0 = r5 == r8;
    r29 = r29 ^ 0x80000000u;
    f1 = f3;                                /* fmr f1, f3 */
    f7 = LFS(r10 + 0x8);
    sim_st32(r1 + 0xC, r29);
    f10 = ppc_fmadds((f32)f2, f6, f10);
    f8 = LFS(r10 + 0xC);
    f10 = ppc_fmadds((f32)f3, f7, f10);
    f3 = sim_ldd(r1 + 0x8);
    f2 = f4;
    r30 = r30 + 0x4;
    f3 = fsubs_d(f3, f9);
    if (!cr0)
        goto L_80025184;
    r5 = r7;
L_80025184:
    f10 = ppc_fmadds((f32)f4, f8, f10);
    r9 = r5 << 2;
    if (--ctr == 0)
        goto L_800251B0;
    r10 = LWZ(r9 + r31);
    f10w = (u32)ppc_fctiwz(f10);
    r10 = r10 ^ 0x80000000u;
    sim_st32(r1 + 0xC, r10);
    STFIWX(r26 + r30, f10w);
    f4 = sim_ldd(r1 + 0x8);
    f4 = fsubs_d(f4, f9);
    goto L_800250B0;
L_800251B0:
    f10w = (u32)ppc_fctiwz(f10);
    STFIWX(r26 + r30, f10w);
    r9 = LWZ(r3 + 0x8);
    f1w = (u32)ppc_fctiwz(f1);
    f2w = (u32)ppc_fctiwz(f2);
    f3w = (u32)ppc_fctiwz(f3);
    STFIWX(r9, f1w);                        /* stfiwx f1, r0, r9 (rA = 0) */
    r10 = r9 + 0x4;
    STFIWX(r10, f2w);
    r10 = r9 + 0x8;
    STFIWX(r10, f3w);
    STW(r3 + 0xC, r4);
    STW(r3 + 0x10, r5);
    /* lmw r26, 0x28(r1); addi r1, r1, 0x40; blr */
}
