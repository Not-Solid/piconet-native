/* sim_movie.c: the movie module's (fze.movie_module.rel, CRI Sofdec) parts the decomp has only as assembly or as
 * inline-assembly macros, in C from that assembly (src/rel/movie_module/<name>.s and include/sofdec/*.h at the pinned
 * commit 15729eaa). Assembly by evidence, as sim_imgdec.c and gfx_asm.c: each function is its instructions in their
 * order, register for register (the C names are the assembly's registers, labels the assembly's), nothing rearranged
 * or simplified. The paired-single unit and the GQRs are sim_ps.h's (sim_imgdec.c's header says what a lane is).
 *
 * Memory: a function the C calls with pointers takes the host addresses the memory rule gives it; the words it reads
 * from memory that hold addresses are guest addresses (H() makes them host ones).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim_ps.h"

/* ---- the GQRs around a decode (fn_12_A858: save, the decoder's formats, ..., restore) ---- */

/* fn_12_33698: mfspr r0/r4..r8, GQR2..GQR7; stw at saved + 0x8 .. 0x1C */
void fn_12_33698(void *saved)
{
    u8 *r3 = saved;
    sim_st32(r3 + 0x8, sim_gqr[2]);
    sim_st32(r3 + 0xC, sim_gqr[3]);
    sim_st32(r3 + 0x10, sim_gqr[4]);
    sim_st32(r3 + 0x14, sim_gqr[5]);
    sim_st32(r3 + 0x18, sim_gqr[6]);
    sim_st32(r3 + 0x1C, sim_gqr[7]);
}

/* fn_12_33664: lwz r0/r4..r7/r3 from saved + 0x8 .. 0x1C; mtspr GQR2..GQR7 */
void fn_12_33664(void *saved)
{
    const u8 *r3 = saved;
    sim_gqr[2] = sim_ld32(r3 + 0x8);
    sim_gqr[3] = sim_ld32(r3 + 0xC);
    sim_gqr[4] = sim_ld32(r3 + 0x10);
    sim_gqr[5] = sim_ld32(r3 + 0x14);
    sim_gqr[6] = sim_ld32(r3 + 0x18);
    sim_gqr[7] = sim_ld32(r3 + 0x1C);
}

/* fn_12_12564: li r0, 4; oris r0, r0, 4; mtspr GQR4 (u8 both ways, scale 0); li 4; oris 7: GQR3 (store u8, load
 * s16); li 0x3F04; oris 0x3F07: GQR5 (store u8 scale -1, load s16 scale -1) */
void fn_12_12564(void)
{
    sim_gqr[4] = 0x00040004u;
    sim_gqr[3] = 0x00070004u;
    sim_gqr[5] = 0x3F073F04u;
}

/* fn_12_52E8: li r0, 7; oris r0, r0, 7; mtspr GQR7 (s16 both ways, scale 0) */
void fn_12_52E8(void)
{
    sim_gqr[7] = 0x00070007u;
}

/* ---- the cache instructions the movie's C writes as kernels (ppc_ops.h ppc_dcbi, ppc_lc.h ppc_dcbz_l, MWCC's
 * __dcbt) and the time base (ppc_ops.h ppc_get_time_base) ----
 * As the recomp's runtime (Dolphin's interpreter) does them: dcbi and dcbt leave memory as it is (no cache is
 * emulated); dcbz_l zeroes the 32-byte block holding base + offset (Dolphin's dcbz_l, with HID2.LCE set, clears the
 * line at that address). The time base is the OS's clock, which OSGetTime reads (app_os.c). */
void ppc_dcbi(void *base, s32 offset) { (void)base, (void)offset; }
void __dcbt(void *base, s32 offset) { (void)base, (void)offset; }
void ppc_dcbz_l(void *base, s32 offset)
{
    u32 a = ((u32)((u8 *)base - ppc_mem_bias) + (u32)offset) & ~31u;
    u8 *h = ppc_mem_bias + a;
    for (unsigned i = 0; i < 32; i++)
        h[i] = 0;
}
extern int64_t OSGetTime(void);
int64_t ppc_get_time_base(void) { return OSGetTime(); }

/* ---- fn_12_D0B8: the MPEG decoder's set-up (MPV_Init: id decoders' work blocks of 0x2000 bytes in buf) ---- */
#define MOVIE_RODATA(off) (sim_module_section[12][4] + (u32)(off))
#define MOVIE_BSS(off) (sim_module_section[12][6] + (u32)(off))
extern uint32_t PPCMfhid2(void);
extern s32 fn_12_A660(void *context, s32 error);
extern s32 fn_12_11168(void);
extern void fn_12_33428(void *dst, u32 value, u32 count);
extern void fn_12_33364(void *dst, void *src, u32 count);
extern void fn_12_A790(void);
extern void fn_12_A9C0(void);
extern void fn_12_10F3C(void *vlc, void *ixa);
extern void fn_12_6FEC(void *arg0);
extern void fn_12_12624(void);
extern void DCT_FsriInit(void);
extern void DCT_FsriInitScaleTbl(void *scale_table);
extern void fn_12_20188(void);

s32 fn_12_D0B8(s32 id, void *buf)
{
    u32 r3, r4, r5, r6, r27, r28, r29, r30, r31, ctr, sp8;
    r5 = 0x340u & 31u;                               /* li r5, 0x340; clrlwi. r5, r5, 27 (0: beq taken) */
    r31 = MOVIE_BSS(0x4E78);
    r29 = (u32)id;
    r30 = SIM_A(buf);
    r28 = 0x2000;
    STW(r31 + 0x470, MOVIE_RODATA(0x890));
    if (r5 != 0) {
        r3 = (u32)fn_12_A660(SIM_P(void, 0), (s32)0xFF03FF01u);
        goto L_D174;
    }
    if (fn_12_11168() != 0) {
        r3 = (u32)fn_12_A660(SIM_P(void, 0), (s32)0xFF03FF03u);
        goto L_D174;
    }
    if (r28 > 0x2000u) {                             /* cmplwi r28, 0x2000; ble */
        r3 = (u32)fn_12_A660(SIM_P(void, 0), (s32)0xFF03FF01u);
        goto L_D174;
    }
    r3 = LWZ(MOVIE_RODATA(0x8E4) + 0x40) - 0x5A5A0000u;   /* subis r3, r3, 0x5a5a; cmplwi r3, 0x5a5a */
    if (r3 != 0x5A5Au) {
        r3 = (u32)fn_12_A660(SIM_P(void, 0), (s32)0xFF03FF02u);
        goto L_D174;
    }
    r3 = 0;
L_D174:
    if (r3 != 0) {
        r4 = r3 + 0x00FD0000u;                       /* addis r4, r3, 0xfd; cmplwi r4, 0xff05 */
        if (r4 != 0xFF05u)
            for (;;) {                               /* L_D18C: b L_D18C */
            }
        return (s32)r3;
    }
    sp8 = PPCMfhid2();                               /* mfspr r0, HID2; stw r0, 0x8(r1) */
    if (LWZ(r31 + 0x0) == 0)
        sp8 &= ~0x10000000u;                         /* rlwinm r3, r0, 0, 4, 2: LCE cleared */
    r4 = r31 + 0x414;
    r5 = sp8;
    r3 = LWZ(r4 + 0x44);
    r6 = r30;
    STW(r4 + 0x48, r5);
    if (r3 != 0)
        r6 = r30 | 0x02000000u;                      /* oris r6, r30, 0x200 */
    r4 = r6 + 0x1F;
    r3 = r29 << 13;
    r27 = r4 & ~31u;                                 /* clrrwi r27, r4, 5 */
    r5 = (r3 + 0x2000u) >> 2;
    fn_12_33428(H(r27), 0, r5);
    r3 = LWZ(r31 + 0x414 + 0x48);
    r28 = r27 + (r29 << 13);
    r30 = r28 + 0x14A0;
    if (r3 & 0x10000000u) {                          /* rlwinm. r3, r3, 0, 3, 3: HID2.LCE */
        r4 = 0;
        for (ctr = 0xD; ctr != 0; ctr--) {           /* seven dcbi; dcbz_l pairs a pass, 0x20 apart */
            for (unsigned k = 0; k < 7; k++) {
                ppc_dcbi(H(r30), (s32)r4);
                ppc_dcbz_l(H(r30), (s32)r4);
                r4 += 0x20;
            }
        }
    }
    fn_12_33364(H(r31 + 0x414), H(MOVIE_RODATA(0x8E4)), 0x10);
    r3 = r31 + 0x414;
    STW(r3 + 0x4C, r28);
    STW(r3 + 0x50, r30);
    STW(r3 + 0x54, r29);
    STW(r3 + 0x58, r27);
    fn_12_A790();
    fn_12_A9C0();
    fn_12_10F3C(H(r30 + 0x1B0), SIM_P(void, 0));     /* r4 is what fn_12_A9C0 left: fn_12_10F3C never reads it */
    fn_12_6FEC(H(r30));
    fn_12_12624();
    r5 = r31 + 4;                                    /* the clip table: 0x180 zeros, 0..0xFF, 0x180 of 0xFF */
    r4 = 0;
    for (ctr = 0x30; ctr != 0; ctr--)
        for (unsigned k = 0; k < 8; k++)
            sim_st8(H(r5++), (u8)r4);
    for (ctr = 0x20; ctr != 0; ctr--)
        for (unsigned k = 0; k < 8; k++)
            sim_st8(H(r5++), (u8)r4++);
    r4 = 0xFF;
    for (ctr = 0x30; ctr != 0; ctr--)
        for (unsigned k = 0; k < 8; k++)
            sim_st8(H(r5++), (u8)r4);
    r4 = r31 + 4;
    r3 = r30 + 0x760;                                /* addic. r3, r30, 0x760 */
    STW(r31 + 0x404, r4 + 0x180);
    if (r3 != 0) {
        fn_12_33364(H(r30 + 0x760), H(r4), 0x100);
        STW(r31 + 0x404, r30 + 0x8E0);
    }
    r3 = r31 + 0x414;
    r5 = 1;
    r4 = LWZ(r3 + 0x54);
    r6 = LWZ(r3 + 0x58);
    if ((s32)r4 > 0) {
        r3 = r4 >> 3;                                /* srwi. r3, r4, 3 */
        if (r3 != 0) {
            for (ctr = r3; ctr != 0; ctr--) {        /* L_D3BC: eight work blocks a pass */
                STW(r6 + 0x188, r5);
                STW(r6 + 0x2188, r5);
                STW(r6 + 0x4188, r5);
                STW(r6 + 0x6188, r5);
                r6 += 0x6000;
                STW(r6 + 0x2188, r5);
                STW(r6 + 0x4188, r5);
                STW(r6 + 0x6188, r5);
                r6 += 0x6000;
                STW(r6 + 0x2188, r5);
                r6 += 0x4000;
            }
            r4 &= 7u;                                /* andi. r4, r4, 0x7 */
            if (r4 == 0)
                goto L_D404;
        }
        for (ctr = r4; ctr != 0; ctr--) {            /* L_D3F4 */
            STW(r6 + 0x188, r5);
            r6 += 0x2000;
        }
    }
L_D404:
    DCT_FsriInit();
    DCT_FsriInitScaleTbl(H(r30 + 0x60));
    fn_12_20188();
    return 0;
}

/* ---- fn_12_4F3C: the inverse DCT of a macroblock's six blocks (MPVIDCT, include/sofdec/mpvidct_ppc.h's kernels in
 * the decomp's C; the instructions here are retail's, fn_12_4F3C.s) ----
 * ctx (host): +0x0.. one coded flag a block (lbz; extsb.), +0x2C the coefficients (r6, 0x40 floats a block), +0x30
 * the output pointers (r7, one guest word a block), +0x48 the work area (r8). k1..k6 (f1..f6) the table at
 * lbl_12_data_0 (psq_lu 0 then 8 each, qr0). For each block with mask's top bit: a block with no coded flag is its DC
 * rounded half away from zero (lfs; fcmpo with 0.0 as a double; fsubs / fadds 0.5f; fctiwz; extsh) in both halves
 * of 32 words; any other goes through pass 1 (eight pairs a column pair, transposed into the work area) and pass 2
 * (eight pairs a row pair, rounded by ps_sel's +-0.5 and stored as s16 pairs through GQR7). */
#define MOVIE_DATA(off) (sim_module_section[12][5] + (u32)(off))
#define MOVIE_RODATA_LFD(off) sim_ldd(H(MOVIE_RODATA(off)))
void fn_12_4F3C(void *ctx_, s32 mask)
{
    u8 *r3 = ctx_;
    u32 r4 = (u32)mask, r5, r6, r7, r8, r9, r31, r0, ctr;
    pair f0, f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f31;
    r5 = MOVIE_DATA(0x0);
    r8 = sim_ld32(r3 + 0x48);
    r7 = r5;
    f1 = PSQ_L(r7 += 0x0, 0, 0);
    f2 = PSQ_L(r7 += 0x8, 0, 0);
    f3 = PSQ_L(r7 += 0x8, 0, 0);
    f4 = PSQ_L(r7 += 0x8, 0, 0);
    f5 = PSQ_L(r7 += 0x8, 0, 0);
    f6 = PSQ_L(r7 += 0x8, 0, 0);
    r6 = sim_ld32(r3 + 0x2C);
    r7 = sim_ld32(r3 + 0x30);
    for (ctr = 6; ctr != 0; ctr--) {
        if ((s32)r4 >= 0)                                     /* cmpwi r4, 0; bge L_529C */
            goto L_529C;
        if ((int8_t)sim_ld8(r3) == 0) {                       /* lbz; extsb.; bne L_5074 */
            f7 = lfs(r6);                                     /* lfs f7, 0(r6) */
            r9 = LWZ(r7);
            if ((double)f7.p0 < MOVIE_RODATA_LFD(0x658)) {    /* fcmpo f7, 0.0 (lbl_12_rodata_658); bge */
                r5 = MOVIE_RODATA(0x650);
                f0 = lfs(r5);                                 /* 0.5f */
                r0 = (u32)(s32)(s16)ppc_fctiwz(ppc_fsubs(f7.p0, f0.p0));   /* fsubs; fctiwz; extsh */
            } else {
                r5 = MOVIE_RODATA(0x650);
                f0 = lfs(r5);
                r0 = (u32)(s32)(s16)ppc_fctiwz(ppc_fadds(f0.p0, f7.p0));   /* fadds; fctiwz; extsh */
            }
            r0 = (r0 << 16) | (r0 & 0xFFFFu);                 /* rlwimi r0, r0, 16, 0, 15 */
            for (int k = 0x7C; k >= 0; k -= 4)
                STW(r9 + (u32)k, r0);
            goto L_529C;
        }
        r9 = LWZ(r7);                                         /* L_5074 */
        r5 = r6 - 8;
        r31 = r8 - 8;
        r0 = 4;
        do {                                                  /* pass 1 */
            f0 = PSQ_L(r5 += 8, 0, 0);
            f7 = PSQ_L(r5 += 8, 0, 0);
            f8 = PSQ_L(r5 += 8, 0, 0);
            f9 = PSQ_L(r5 += 8, 0, 0);
            f10 = PSQ_L(r5 += 8, 0, 0);
            f11 = PSQ_L(r5 += 8, 0, 0);
            f12 = PSQ_L(r5 += 8, 0, 0);
            f13 = PSQ_L(r5 += 8, 0, 0);
            f31 = ps_sub(f8, f12);
            f12 = ps_add(f8, f12);
            f8 = ps_sub(f0, f10);
            f31 = ps_mul(f31, f1);
            f10 = ps_add(f0, f10);
            f31 = ps_sub(f31, f12);
            f0 = ps_sub(f10, f12);
            f12 = ps_add(f10, f12);
            f10 = ps_sub(f8, f31);
            f31 = ps_add(f8, f31);
            f8 = ps_sub(f11, f9);
            f9 = ps_add(f11, f9);
            f11 = ps_sub(f7, f13);
            f13 = ps_add(f7, f13);
            f7 = ps_sub(f13, f9);
            f9 = ps_add(f13, f9);
            f13 = ps_sub(f8, f11);
            f11 = ps_mul(f11, f3);
            f8 = ps_mul(f8, f2);
            f13 = ps_mul(f13, f4);
            f7 = ps_mul(f7, f1);
            f11 = ps_sub(f11, f13);
            f8 = ps_sub(f8, f13);
            f13 = ps_sub(f12, f9);
            f11 = ps_sub(f11, f9);
            f9 = ps_add(f12, f9);
            f7 = ps_sub(f7, f11);
            f12 = ps_sub(f31, f11);
            f11 = ps_add(f31, f11);
            f8 = ps_sub(f8, f7);
            f31 = ps_sub(f0, f8);
            f8 = ps_add(f0, f8);
            f0 = ps_sub(f10, f7);
            f7 = ps_add(f10, f7);
            f10 = ps_merge00(f9, f11);
            PSQ_ST(r31 += 8, f10, 0, 0);
            f10 = ps_merge00(f7, f8);
            PSQ_ST(r31 += 8, f10, 0, 0);
            f10 = ps_merge00(f31, f0);
            PSQ_ST(r31 += 8, f10, 0, 0);
            f10 = ps_merge00(f12, f13);
            PSQ_ST(r31 += 8, f10, 0, 0);
            f10 = ps_merge11(f9, f11);
            PSQ_ST(r31 += 8, f10, 0, 0);
            f10 = ps_merge11(f7, f8);
            PSQ_ST(r31 += 8, f10, 0, 0);
            f10 = ps_merge11(f31, f0);
            PSQ_ST(r31 += 8, f10, 0, 0);
            f10 = ps_merge11(f12, f13);
            r0 -= 1;                                          /* subic. r0, r0, 1 */
            PSQ_ST(r31 += 8, f10, 0, 0);
        } while ((s32)r0 > 0);                                /* bgt */
        r31 = r9;
        r5 = r8;
        r0 = 4;
        for (;;) {                                            /* pass 2 */
            f0 = PSQ_L(r5 += 0x0, 0, 0);
            f11 = PSQ_L(r5 += 0x20, 0, 0);
            f12 = PSQ_L(r5 += 0x20, 0, 0);
            f9 = PSQ_L(r5 += 0x20, 0, 0);
            f31 = PSQ_L(r5 += 0x20, 0, 0);
            f8 = PSQ_L(r5 += 0x20, 0, 0);
            f13 = PSQ_L(r5 += 0x20, 0, 0);
            f7 = PSQ_L(r5 += 0x20, 0, 0);
            f10 = ps_sub(f12, f13);
            f13 = ps_add(f12, f13);
            f12 = ps_sub(f0, f31);
            f10 = ps_mul(f10, f1);
            f31 = ps_add(f0, f31);
            f10 = ps_sub(f10, f13);
            f0 = ps_sub(f31, f13);
            f13 = ps_add(f31, f13);
            f31 = ps_sub(f12, f10);
            f10 = ps_add(f12, f10);
            f12 = ps_sub(f8, f9);
            f9 = ps_add(f8, f9);
            f8 = ps_sub(f11, f7);
            f7 = ps_add(f11, f7);
            f11 = ps_sub(f7, f9);
            f9 = ps_add(f7, f9);
            f7 = ps_sub(f12, f8);
            f8 = ps_mul(f8, f3);
            f12 = ps_mul(f12, f2);
            f7 = ps_mul(f7, f4);
            f11 = ps_mul(f11, f1);
            f8 = ps_sub(f8, f7);
            f12 = ps_sub(f12, f7);
            f7 = ps_sub(f13, f9);
            f8 = ps_sub(f8, f9);
            f9 = ps_add(f13, f9);
            f11 = ps_sub(f11, f8);
            f13 = ps_sub(f10, f8);
            f8 = ps_add(f10, f8);
            f12 = ps_sub(f12, f11);
            f10 = ps_sub(f0, f12);
            f12 = ps_add(f0, f12);
            f0 = ps_sub(f31, f11);
            f11 = ps_add(f31, f11);
            f31 = ps_sel(f9, f5, f6);
            f9 = ps_add(f9, f31);
            f31 = ps_sel(f8, f5, f6);
            f8 = ps_add(f8, f31);
            f31 = ps_sel(f11, f5, f6);
            f11 = ps_add(f11, f31);
            PSQ_ST(r31 += 0x0, f9, 0, 7);
            f31 = ps_sel(f12, f5, f6);
            f12 = ps_add(f12, f31);
            PSQ_ST(r31 += 0x10, f8, 0, 7);
            f31 = ps_sel(f10, f5, f6);
            PSQ_ST(r31 += 0x10, f11, 0, 7);
            f10 = ps_add(f10, f31);
            PSQ_ST(r31 += 0x10, f12, 0, 7);
            f31 = ps_sel(f0, f5, f6);
            f0 = ps_add(f0, f31);
            f31 = ps_sel(f13, f5, f6);
            PSQ_ST(r31 += 0x10, f10, 0, 7);
            f13 = ps_add(f13, f31);
            PSQ_ST(r31 += 0x10, f0, 0, 7);
            f31 = ps_sel(f7, f5, f6);
            PSQ_ST(r31 += 0x10, f13, 0, 7);
            f7 = ps_add(f7, f31);
            r0 -= 1;                                          /* subic. r0, r0, 1 */
            PSQ_ST(r31 += 0x10, f7, 0, 7);
            if ((s32)r0 <= 0)                                 /* ble L_529C */
                break;
            r5 -= 0xD8;
            r31 -= 0x6C;
        }
L_529C:
        r4 <<= 1;
        r6 += 0x100;
        r7 += 4;
        r3 += 1;
    }
}

/* ---- psq3_row (include/psvec_quant.h, fn_12_12324's kernel): four qr3 pairs from src + 0, 4, 8, 12 to dst + 0, 2,
 * 4, 6 (psq_l a..d, then psq_st a..d; GQR3 is fn_12_12564's: s16 in, u8 out, so a pair of the IDCT's samples
 * becomes two clamped pixels) */
void psq3_row(const void *src_, void *dst_)
{
    const u8 *src = src_;
    u8 *dst = dst_;
    pair a, b, c, d;
    a = psq_l(src + 0, 0, 3);
    b = psq_l(src + 4, 0, 3);
    c = psq_l(src + 8, 0, 3);
    d = psq_l(src + 12, 0, 3);
    psq_st(dst + 0, a, 0, 3);
    psq_st(dst + 2, b, 0, 3);
    psq_st(dst + 4, c, 0, 3);
    psq_st(dst + 6, d, 0, 3);
}

/* ---- motion compensation, 8x8 chroma blocks (include/sofdec/mpvmc_ppc.h, mpvmc_ppc_h2.h: the inline-assembly
 * kernels of fn_12_DC78 and fn_12_D55C, one per source alignment) ----
 * The context (host): +0x18 the destination (a guest word: 64 bytes, eight rows of 8), +0x20 the reference's
 * stride, +0x24 reference 0. Each alignment's kernel loads the source rows with the loads its alignment allows and
 * re-packs them (rlwimi / slwi / rotlwi) into the same words: row r's bytes s[r * stride + 0..7] as the word pair
 * (A, C), and for the half-pel kernels the bytes one to the right, s[.. + 1..8], as (B, D). So every kernel stores the
 * same bytes, and the C does that once over the arena's bytes; what differs between the kernels is only how the
 * console's loads reach those bytes (and dcbt, which changes nothing). */
#define MC_DEST 0x18
#define MC_STRIDE 0x20
#define MC_REF0 0x24

/* MPVMC08_OneRef1p: lfd/stfd (8-aligned), lwz/lwzux pairs (4-aligned) or the re-packed words: the 8x8 block copied */
void fn_12_DC78(void *context)
{
    const u8 *c = context;
    u32 s = sim_ld32(c + MC_REF0), d = sim_ld32(c + MC_DEST);
    s32 stride = (s32)sim_ld32(c + MC_STRIDE);
    for (u32 r = 0; r < 8; r++, s += (u32)stride, d += 8) {
        STW(d, LWZ(s));
        STW(d + 4, LWZ(s + 4));
    }
}

/* MPVMC08_OneRefH2: two rows an expansion, four times; m1 = 0xFEFEFEFE, m2 = 0x01010101. For p = (A or C) and q = (B
 * or D): x = p ^ q; (p & q) + (x & m2) + ((x & m1) >> 1), the bytewise mean rounded up (no carry leaves a byte) */
void fn_12_D55C(void *context)
{
    const u8 *c = context;
    u32 s = sim_ld32(c + MC_REF0), d = sim_ld32(c + MC_DEST);
    s32 stride = (s32)sim_ld32(c + MC_STRIDE);
    const u32 m1 = 0xFEFEFEFEu, m2 = 0x01010101u;
    for (u32 r = 0; r < 8; r++, s += (u32)stride, d += 8) {
        u32 A = LWZ(s), C = LWZ(s + 4);
        u32 B = (A << 8) | (C >> 24);                 /* slwi B, A, 8; rlwimi B, C, 8, 24, 31 */
        u32 D = (C << 8) | LBZ(s + 8);                /* lbz D, 8(s); rlwimi D, C, 8, 0, 23 */
        u32 x = A ^ B, y = C ^ D;
        STW(d, (A & B) + (x & m2) + ((x & m1) >> 1));
        STW(d + 4, (C & D) + (y & m2) + ((y & m1) >> 1));
    }
}

/* ---- include/sfxmc.h: the motion compensation's row kernels (fn_12_11CE0, fn_12_118E8), instruction for instruction
 * (generated from the header's asm blocks by the same reading as asmcheck.py: psq_l / psq_st with their offsets, W
 * bits and GQRs, ps_add, ps_merge11). f8, the bias, is the paired register sfxmc_load_bias leaves for the avg rows:
 * psq_l with W = 1 makes its second lane 1.0 and ps_merge11 copies that lane to both, so the bias is (1.0, 1.0). */
static __thread pair sfxmc_f8;   /* (a register: the running thread's own) */

void sfxmc_add_row0(const void *coef_, const void *pred_, void *dst_)
{
    u8 *coef = (u8 *)coef_;
    u8 *pred = (u8 *)pred_;
    u8 *dst = (u8 *)dst_;
    pair f0, f1, f2, f3, f4, f5, f6, f7;
    f0 = psq_l(coef + 0x0, 0, 3);
    f4 = psq_l(pred + 0x0, 0, 4);
    f1 = psq_l(coef + 0x4, 0, 3);
    f5 = psq_l(pred + 0x2, 0, 4);
    f2 = psq_l(coef + 0x8, 0, 3);
    f6 = psq_l(pred + 0x4, 0, 4);
    f3 = psq_l(coef + 0xc, 0, 3);
    f7 = psq_l(pred + 0x6, 0, 4);
    f0 = ps_add(f0, f4);
    f1 = ps_add(f1, f5);
    f2 = ps_add(f2, f6);
    f3 = ps_add(f3, f7);
    psq_st(dst + 0x0, f0, 0, 4);
    psq_st(dst + 0x2, f1, 0, 4);
    psq_st(dst + 0x4, f2, 0, 4);
    psq_st(dst + 0x6, f3, 0, 4);
}

void sfxmc_add_row1(const void *coef_, const void *pred_, void *dst_)
{
    u8 *coef = (u8 *)coef_;
    u8 *pred = (u8 *)pred_;
    u8 *dst = (u8 *)dst_;
    pair f0, f1, f2, f3, f4, f5, f6, f7;
    f0 = psq_l(coef + 0x10, 0, 3);
    f4 = psq_l(pred + 0x8, 0, 4);
    f1 = psq_l(coef + 0x14, 0, 3);
    f5 = psq_l(pred + 0xa, 0, 4);
    f2 = psq_l(coef + 0x18, 0, 3);
    f6 = psq_l(pred + 0xc, 0, 4);
    f3 = psq_l(coef + 0x1c, 0, 3);
    f7 = psq_l(pred + 0xe, 0, 4);
    f0 = ps_add(f0, f4);
    f1 = ps_add(f1, f5);
    f2 = ps_add(f2, f6);
    f3 = ps_add(f3, f7);
    psq_st(dst + 0x0, f0, 0, 4);
    psq_st(dst + 0x2, f1, 0, 4);
    psq_st(dst + 0x4, f2, 0, 4);
    psq_st(dst + 0x6, f3, 0, 4);
}

void sfxmc_load_bias(const void *bias_)
{
    u8 *bias = (u8 *)bias_;
    sfxmc_f8 = psq_l(bias + 0x0, 1, 0);
    sfxmc_f8 = ps_merge11(sfxmc_f8, sfxmc_f8);
}

void sfxmc_avg_row0(const void *pred0_, const void *pred1_, void *dst_)
{
    u8 *pred0 = (u8 *)pred0_;
    u8 *pred1 = (u8 *)pred1_;
    u8 *dst = (u8 *)dst_;
    pair f0, f1, f2, f3, f4, f5, f6, f7;
    f0 = psq_l(pred0 + 0x0, 0, 4);
    f4 = psq_l(pred1 + 0x0, 0, 4);
    f1 = psq_l(pred0 + 0x2, 0, 4);
    f5 = psq_l(pred1 + 0x2, 0, 4);
    f2 = psq_l(pred0 + 0x4, 0, 4);
    f6 = psq_l(pred1 + 0x4, 0, 4);
    f3 = psq_l(pred0 + 0x6, 0, 4);
    f7 = psq_l(pred1 + 0x6, 0, 4);
    f0 = ps_add(f0, f4);
    f1 = ps_add(f1, f5);
    f2 = ps_add(f2, f6);
    f3 = ps_add(f3, f7);
    f0 = ps_add(f0, sfxmc_f8);
    f1 = ps_add(f1, sfxmc_f8);
    f2 = ps_add(f2, sfxmc_f8);
    f3 = ps_add(f3, sfxmc_f8);
    psq_st(dst + 0x0, f0, 0, 5);
    psq_st(dst + 0x2, f1, 0, 5);
    psq_st(dst + 0x4, f2, 0, 5);
    psq_st(dst + 0x6, f3, 0, 5);
}

void sfxmc_avg_row1(const void *pred0_, const void *pred1_, void *dst_)
{
    u8 *pred0 = (u8 *)pred0_;
    u8 *pred1 = (u8 *)pred1_;
    u8 *dst = (u8 *)dst_;
    pair f0, f1, f2, f3, f4, f5, f6, f7;
    f0 = psq_l(pred0 + 0x8, 0, 4);
    f4 = psq_l(pred1 + 0x8, 0, 4);
    f1 = psq_l(pred0 + 0xa, 0, 4);
    f5 = psq_l(pred1 + 0xa, 0, 4);
    f2 = psq_l(pred0 + 0xc, 0, 4);
    f6 = psq_l(pred1 + 0xc, 0, 4);
    f3 = psq_l(pred0 + 0xe, 0, 4);
    f7 = psq_l(pred1 + 0xe, 0, 4);
    f0 = ps_add(f0, f4);
    f1 = ps_add(f1, f5);
    f2 = ps_add(f2, f6);
    f3 = ps_add(f3, f7);
    f0 = ps_add(f0, sfxmc_f8);
    f1 = ps_add(f1, sfxmc_f8);
    f2 = ps_add(f2, sfxmc_f8);
    f3 = ps_add(f3, sfxmc_f8);
    psq_st(dst + 0x0, f0, 0, 5);
    psq_st(dst + 0x2, f1, 0, 5);
    psq_st(dst + 0x4, f2, 0, 5);
    psq_st(dst + 0x6, f3, 0, 5);
}

void sfxmc_avg_add_row0(const void *coef_, const void *pred0_, const void *pred1_, void *dst_)
{
    u8 *coef = (u8 *)coef_;
    u8 *pred0 = (u8 *)pred0_;
    u8 *pred1 = (u8 *)pred1_;
    u8 *dst = (u8 *)dst_;
    pair f0, f1, f2, f3, f4, f5, f6, f7;
    f0 = psq_l(pred0 + 0x0, 0, 4);
    f4 = psq_l(pred1 + 0x0, 0, 4);
    f1 = psq_l(pred0 + 0x2, 0, 4);
    f5 = psq_l(pred1 + 0x2, 0, 4);
    f2 = psq_l(pred0 + 0x4, 0, 4);
    f6 = psq_l(pred1 + 0x4, 0, 4);
    f3 = psq_l(pred0 + 0x6, 0, 4);
    f7 = psq_l(pred1 + 0x6, 0, 4);
    f0 = ps_add(f0, f4);
    f1 = ps_add(f1, f5);
    f2 = ps_add(f2, f6);
    f3 = ps_add(f3, f7);
    f4 = psq_l(coef + 0x0, 0, 5);
    f5 = psq_l(coef + 0x4, 0, 5);
    f6 = psq_l(coef + 0x8, 0, 5);
    f7 = psq_l(coef + 0xc, 0, 5);
    f0 = ps_add(f0, sfxmc_f8);
    f1 = ps_add(f1, sfxmc_f8);
    f2 = ps_add(f2, sfxmc_f8);
    f3 = ps_add(f3, sfxmc_f8);
    f0 = ps_add(f0, f4);
    f1 = ps_add(f1, f5);
    f2 = ps_add(f2, f6);
    f3 = ps_add(f3, f7);
    psq_st(dst + 0x0, f0, 0, 5);
    psq_st(dst + 0x2, f1, 0, 5);
    psq_st(dst + 0x4, f2, 0, 5);
    psq_st(dst + 0x6, f3, 0, 5);
}

void sfxmc_avg_add_row1(const void *coef_, const void *pred0_, const void *pred1_, void *dst_)
{
    u8 *coef = (u8 *)coef_;
    u8 *pred0 = (u8 *)pred0_;
    u8 *pred1 = (u8 *)pred1_;
    u8 *dst = (u8 *)dst_;
    pair f0, f1, f2, f3, f4, f5, f6, f7;
    f0 = psq_l(pred0 + 0x8, 0, 4);
    f4 = psq_l(pred1 + 0x8, 0, 4);
    f1 = psq_l(pred0 + 0xa, 0, 4);
    f5 = psq_l(pred1 + 0xa, 0, 4);
    f2 = psq_l(pred0 + 0xc, 0, 4);
    f6 = psq_l(pred1 + 0xc, 0, 4);
    f3 = psq_l(pred0 + 0xe, 0, 4);
    f7 = psq_l(pred1 + 0xe, 0, 4);
    f0 = ps_add(f0, f4);
    f1 = ps_add(f1, f5);
    f2 = ps_add(f2, f6);
    f3 = ps_add(f3, f7);
    f4 = psq_l(coef + 0x10, 0, 5);
    f5 = psq_l(coef + 0x14, 0, 5);
    f6 = psq_l(coef + 0x18, 0, 5);
    f7 = psq_l(coef + 0x1c, 0, 5);
    f0 = ps_add(f0, sfxmc_f8);
    f1 = ps_add(f1, sfxmc_f8);
    f2 = ps_add(f2, sfxmc_f8);
    f3 = ps_add(f3, sfxmc_f8);
    f0 = ps_add(f0, f4);
    f1 = ps_add(f1, f5);
    f2 = ps_add(f2, f6);
    f3 = ps_add(f3, f7);
    psq_st(dst + 0x0, f0, 0, 5);
    psq_st(dst + 0x2, f1, 0, 5);
    psq_st(dst + 0x4, f2, 0, 5);
    psq_st(dst + 0x6, f3, 0, 5);
}
