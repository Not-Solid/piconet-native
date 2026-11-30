/* gfx_asm.c: the drawing's functions the decomp has only as assembly, in C from that assembly (dtk's split of the
 * decomp's commit; each says its instructions). Memory is the arena's (big-endian); the FIFO stores go through the
 * write-gather pipe (gfx_dev.c) in the same order and widths as the assembly's.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "sim_mem.h"
#include "portable_devices.h"
#include "ppc_ops.h"

extern void sim_rule_geom_pnm(uint32_t src, uint32_t slot);   /* (render1-b5c: sim_rules_geom.c, the one shadow) */
extern void sim_rule_imm_strip(uint32_t prim, uint32_t fmt, uint32_t vertices, const void *at);   /* (render1-b5g: sim_rules_2d.c) */

#define LC 0xE0000000u   /* the locked cache: mtxA, the matrix library's current matrix (12 floats, row-major 3x4) */

static uint32_t lc32(unsigned i) { return sim_ld32(ppc_mem_bias + LC + 4u * i); }

/* fn_80072558: mtxA to the GPU as position matrix 0 and normal matrix 0.
 *   r5 = 0xB0000: XF write of 12 words at 0x0000 (stb 0x10, stw r5), then psq_st of f0..f5 (12 floats, pairs);
 *   r3 = 0x80400: XF write of 9 words at 0x0400 (stb 0x10, stw r3), then f0..f5 alternately as pairs and as their
 *   first float (psq_st W=1): m00 m01 m02, m10 m11 m12, m20 m21 m22. Floats move as their bits (psq_l/psq_st of
 *   type f32, qr0: no conversion). */
void fn_80072558(void)
{
    gfx_wg_put8(0x10);
    gfx_wg_put32(0x000B0000u);
    for (unsigned i = 0; i < 12; i++)
        gfx_wg_put32(lc32(i));
    gfx_wg_put8(0x10);
    gfx_wg_put32(0x00080400u);
    static const uint8_t nrm[9] = {0, 1, 2, 4, 5, 6, 8, 9, 10};
    for (unsigned i = 0; i < 9; i++)
        gfx_wg_put32(lc32(nrm[i]));
    /* (render1-b5c, step 5) the words just sent into the one shadow (sim_rules_geom.c, lane A's matrix writer: XF 0 .. 11 and
     * the normal 0x400 .. 0x408; it sets sim_geom_changed): native only, reads only. The immediate draws after it (the font's
     * bitmaps fn_1_4EDAC, Casino's fn_1_FAB40, ...) read matrix 0 from here */
    sim_rule_geom_pnm(LC, 0);
}

/* WriteLightObjPS (the decomp's include/psvec_fifo.h, inlined into GXLoadLightObjImm fn_800356B8): a light object to
 * the FIFO after its XF header: three zero words (stw of r0 = 0), the colour word at +0xC (lwz, stw), then the twelve
 * floats from +0x10 (psq_l/psq_st pairs, qr0: their bits). `src` is the light object (the arena's memory) */
void WriteLightObjPS(const void *src, volatile void *dest)
{
    (void)dest;                               /* &GXWGFifo: the pipe */
    const uint8_t *s = (const uint8_t *)src;
    gfx_wg_put32(0);
    gfx_wg_put32(0);
    gfx_wg_put32(0);
    gfx_wg_put32(sim_ld32(s + 12));
    for (unsigned i = 0; i < 12; i++)
        gfx_wg_put32(sim_ld32(s + 16 + 4 * i));
}

/* psvec_fill4 (the decomp's include/psvec_fill.h): six psq_st of the pair `v` at dst + 0, 8, .. 40: twelve copies of
 * v (its single-precision load leaves both halves of the pair equal) */
void psvec_fill4(void *dst, float v)
{
    for (unsigned i = 0; i < 12; i++)
        sim_stf((uint8_t *)dst + 4 * i, v);
}

/* u_gxutil_upload_some_mtx (0x800724CC): the matrix at guest address `mtx` (12 floats, row-major 3x4) to the GPU as
 * position matrix `id` and normal matrix `id`.
 *   r4 = 9 * id, r5 = 12 * id + 0xB0000: XF write of 12 words at 12 * id (stb 0x10, stw r5), then psq_st of f0..f5
 *   (the 12 floats, pairs); r4 + 0x80000 + 0x400: XF write of 9 words at 0x400 + 9 * id, then f0..f5 alternately as
 *   pairs and as their first float (psq_st W=1): m00 m01 m02, m10 m11 m12, m20 m21 m22. Floats move as their bits
 *   (psq_l/psq_st of type f32, qr0: no conversion). */
void u_gxutil_upload_some_mtx(uint32_t mtx, uint32_t id)
{
    const uint8_t *m = ppc_mem_bias + mtx;
    gfx_wg_put8(0x10);
    gfx_wg_put32(0x000B0000u + 12u * id);
    for (unsigned i = 0; i < 12; i++)
        gfx_wg_put32(sim_ld32(m + 4 * i));
    gfx_wg_put8(0x10);
    gfx_wg_put32(0x00080400u + 9u * id);
    static const uint8_t nrm[9] = {0, 1, 2, 4, 5, 6, 8, 9, 10};
    for (unsigned i = 0; i < 9; i++)
        gfx_wg_put32(sim_ld32(m + 4 * nrm[i]));
    /* (render1-b5c, step 5) as fn_80072558's: its callers outside the mesh draw (effect.c, bg_san.c) can come before an
     * immediate draw, so the shadow takes the load here, not at its callers (lane A's rows at fn_80078BC4 / fn_80078C28 write
     * the same words: the last writer wins, equal) */
    sim_rule_geom_pnm(mtx, id);
}

/* fn_80078538 (0x80078538, 0x178 bytes): a skinned model's vertices on the CPU (fn_800780A4, fn_80077E7C and
 * fn_80077F8C call it when the model's flags have 8 and not 4 or 0x40). The block D (r3) holds the vertex count
 * (+0), the offset of the influence stream (+4) and the offset of the vertex records (+8). An influence is 32
 * bytes: a position (x, y, z at +0), a normal (+0xC), the index of a matrix (u16 at +0x18: an entry of the table
 * *0x801A6DA4, the address of a 3x4 matrix) and a weight (+0x1C). A vertex record is 0x40 bytes: its position
 * (+0), its normal (+0xC) and, at +0x34, the number of influences (a byte). Each vertex: the sum over its
 * influences of the matrix times the position, scaled by the weight, and the sum of the matrix times the normal
 * (unweighted, the translation column left out), stored over the record's position and normal.
 * The stream goes through the locked cache: a DMA of 0x800 bytes to 0xE0003800 first, then 0x400 more each time
 * the 32 influences of a half are used up (r8), into the other half (offset r3 ^ 0x400, rounded down to 0x200),
 * while the influences are read in a ring of 0x800 bytes. The DMA is a copy made at once, as the recomp makes it
 * (mtspr DMA_L); the wait on HID2's DMA queue and the dcbt hints have no native meaning.
 * The arithmetic is the assembly's, instruction by instruction: paired-single products (ps_mul), fused
 * multiply-adds (ps_madd: the matrix's third column times z plus the first product; ps_madds0: the weighted
 * sums), the dot products' sums (ps_sum0, ps_sum1) in its order, and the accumulators cleared by x - x (ps_sub)
 * from the previous vertex's values (0 for the first: the caller's registers are not known). A pair (ps0, ps1)
 * is two floats; psq_l/psq_st with qr0 move floats through ppc_canon (ppc_psq_l, ppc_psq_st), and W=1 loads 1.0
 * into ps1. Returns r3 as the assembly leaves it: the ring offset. */
typedef struct { float a, b; } gfx_ps;

static gfx_ps ps_l(uint32_t ea) {
    const float *p = (const float *)(ppc_mem_bias + ea);
    return (gfx_ps){ppc_psq_l(p), ppc_psq_l(p + 1)};
}
static gfx_ps ps_l1(uint32_t ea) { return (gfx_ps){ppc_psq_l((const float *)(ppc_mem_bias + ea)), 1.0f}; }
static gfx_ps ps_mul(gfx_ps a, gfx_ps c) { return (gfx_ps){ppc_fmuls(a.a, c.a), ppc_fmuls(a.b, c.b)}; }
static gfx_ps ps_madd(gfx_ps a, gfx_ps c, gfx_ps b) {
    return (gfx_ps){ppc_fmadds(a.a, c.a, b.a), ppc_fmadds(a.b, c.b, b.b)};
}
static gfx_ps ps_madds0(gfx_ps a, gfx_ps c, gfx_ps b) {
    return (gfx_ps){ppc_fmadds(a.a, c.a, b.a), ppc_fmadds(a.b, c.a, b.b)};
}
static gfx_ps ps_add(gfx_ps a, gfx_ps b) { return (gfx_ps){ppc_fadds(a.a, b.a), ppc_fadds(a.b, b.b)}; }
static gfx_ps ps_sub(gfx_ps a, gfx_ps b) { return (gfx_ps){ppc_fsubs(a.a, b.a), ppc_fsubs(a.b, b.b)}; }
/* ps_sum0 d,a,c,b: (a0 + b1, c1); ps_sum1 d,a,c,b: (c0, a0 + b1) */
static gfx_ps ps_sum0(gfx_ps a, gfx_ps c, gfx_ps b) { return (gfx_ps){ppc_fadds(a.a, b.b), c.b}; }
static gfx_ps ps_sum1(gfx_ps a, gfx_ps c, gfx_ps b) { return (gfx_ps){c.a, ppc_fadds(a.a, b.b)}; }

/* the locked cache's DMA from main memory (DMA_U's address: physical, 32-byte lines) to dst, len bytes */
static void lc_dma_load(uint32_t dst, uint32_t src, uint32_t len) {
    __builtin_memcpy(ppc_mem_bias + dst, ppc_mem_bias + (0x80000000u | (src & 0x0FFFFFE0u)), len);
}


/* ---- GFX_ASM_CAPTURE=FILE: each call of fn_80078538, fn_80078884 and fn_80078944 recorded with the memory it reads,
 * as it is at the call, for ppc/test's t_skin (its differential test against the recompiled game's code for them).
 * The first 4000 calls are recorded (GFX_ASM_CAPTURE_MAX and _EVERY, used by nothing, went in render1-a3s9). A record: 'GASM', the routine, r3..r6, a region count, then
 * each region (guest address, length, the bytes; host-order words, the bytes as memory holds them). Off: one test of
 * a static per call. ---- */
static int cap_on = -1;
static FILE *cap_f;
static long cap_left = 4000;
static int cap_begin(void) {
    if (cap_on < 0) {
        const char *p = getenv("GFX_ASM_CAPTURE");
        cap_f = p ? fopen(p, "wb") : NULL;
        cap_on = cap_f != NULL;
    }
    if (!cap_on || cap_left <= 0)
        return 0;
    if (--cap_left == 0)
        fflush(cap_f);
    return 1;
}
static void cap_head(uint32_t fn, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6, uint32_t nreg) {
    uint32_t h[7] = {0x4D534147u, fn, r3, r4, r5, r6, nreg};
    fwrite(h, 4, 7, cap_f);
}
static void cap_region(uint32_t ea, uint32_t len) {
    uint32_t h[2] = {ea, len};
    fwrite(h, 4, 2, cap_f);
    fwrite(ppc_mem_bias + ea, 1, len, cap_f);
}
/* fn_80078538's inputs: the block, the matrix table's pointer, the vertex records, the stream as its DMAs read it
 * and the table entries and matrices its influences name (found by walking the ring as the routine does) */
static void cap_80078538(const uint8_t *d) {
    uint32_t b = (uint32_t)(d - ppc_mem_bias), nv = sim_ld32(d), r4 = b + sim_ld32(d + 4), r5 = b + sim_ld32(d + 8);
    if (!nv || nv > 0x100000u)
        return;
    static uint8_t ring[0xA00], used[0x10000];
    __builtin_memset(used, 0, sizeof used);
    uint32_t s0 = r4 & 0x0FFFFFE0u;
    __builtin_memcpy(ring, ppc_mem_bias + (0x80000000u | s0), 0x800);
    r4 += 0x800u;
    uint32_t off = 0, maxidx = 0, nm = 0;
    int32_t r8 = 0x20;
    for (uint32_t v = 0; v < nv; v++) {
        uint32_t n = sim_ld8(ppc_mem_bias + r5 + 0x40u * v + 0x34u);
        r8 -= (int32_t)n;
        int more = r8 > 0;
        do {
            uint32_t i = (uint32_t)ring[off + 0x18] << 8 | ring[off + 0x19];
            nm += !used[i], used[i] = 1, maxidx = i > maxidx ? i : maxidx;
            off = (off + 0x20u) & 0x7FFu;
        } while ((int32_t)--n > 0);
        if (!more) {
            r8 += 0x20;
            __builtin_memcpy(ring + (((0x3800u + (off ^ 0x400u)) & ~0x1FFu) - 0x3800u),
                             ppc_mem_bias + (0x80000000u | (r4 & 0x0FFFFFE0u)), 0x400);
            r4 += 0x400u;
        }
    }
    uint32_t tab = sim_ld32(ppc_mem_bias + 0x801A6DA4u);
    cap_head(0x80078538u, b, 0, 0, 0, 5 + nm);
    cap_region(b, 12);
    cap_region(0x801A6DA4u, 4);
    cap_region(r5, 0x40u * nv);
    cap_region(0x80000000u | s0, ((r4 - 0x400u) & 0x0FFFFFE0u) + 0x400u - s0);
    cap_region(tab, 4u * (maxidx + 1));
    for (uint32_t i = 0; i <= maxidx; i++)
        if (used[i])
            cap_region(sim_ld32(ppc_mem_bias + tab + 4u * i), 0x30);
}
/* the strip routines' inputs: the stream as they walk it, and the records between the lowest and highest offset */
static void cap_strips(uint32_t fn, uint32_t flags, uint32_t base, uint32_t stream, uint32_t total) {
    int words = fn == 0x80078884u;
    uint32_t p = stream, lo = 0xFFFFFFFFu, hi = 0;
    int32_t r6 = (int32_t)total;
    do {
        uint32_t c = words ? sim_ld32(ppc_mem_bias + p) : sim_ld16(ppc_mem_bias + p);
        if (c > 0x100000u)
            return;
        p += words ? 4u : 2u;
        for (uint32_t i = 0; i < (c ? c : 1); i++, p += words ? 4u : 2u) {
            uint32_t o = words ? sim_ld32(ppc_mem_bias + p) : sim_ld16(ppc_mem_bias + p);
            lo = o < lo ? o : lo, hi = o > hi ? o : hi;
        }
        r6 -= (int32_t)c + 1;
    } while (r6 > 0);
    p += words ? 4u : 2u; /* the one word read past the last strip (fn_80078884) */
    cap_head(fn, flags, base, stream, total, 2);
    cap_region(stream, p - stream);
    cap_region(base + lo, hi - lo + 0x40u);
}

int32_t fn_80078538(void *block)
{
    if (__builtin_expect(cap_on != 0, 0) && cap_begin())
        cap_80078538((const uint8_t *)block);
    const uint8_t *d = (const uint8_t *)block;
    uint32_t r3 = (uint32_t)(d - ppc_mem_bias);
    uint32_t r4 = r3 + sim_ld32(d + 4);                 /* the influences in main memory */
    uint32_t r5 = r3 + sim_ld32(d + 8);                 /* the vertex records */
    const uint32_t r10 = 0xE0003800u;                   /* the ring in the locked cache */
    lc_dma_load(r10, r4, 0x800u);                       /* DMA_U r4|0x10, DMA_L 0xE0003800|0x12: 64 lines */
    r4 += 0x800u;
    uint32_t r6 = sim_ld32(ppc_mem_bias + 0x801A6DA4u); /* lbl_801A6DA4: the matrix table */
    uint32_t r7 = sim_ld32(d);                          /* the vertex count */
    int32_t r8 = 0x20;
    uint32_t off = 0;                                   /* r3 from here: the ring offset */
    gfx_ps f5 = {0, 0}, f6, f7 = {0, 0}, f8 = {0, 0};
    do {
        r5 += 0x40u;
        uint32_t n = sim_ld8(ppc_mem_bias + r5 - 0xCu); /* lbz r9, -0xc(r5) */
        r8 = r8 - (int32_t)n;                           /* subf. r8, r9, r8 (cr5) */
        int more = r8 > 0;
        f5 = ps_sub(f5, f5);
        f7 = ps_sub(f7, f7);
        f6 = f5;                                        /* ps_mr */
        f8 = ps_sub(f8, f8);
        do {
            uint32_t r12 = r10 + off;
            float w = sim_ldf(ppc_mem_bias + r12 + 0x1Cu);              /* lfs f4 */
            gfx_ps f4 = {w, w};
            gfx_ps f0 = ps_l(r12), f1 = ps_l1(r12 + 8u), f2 = ps_l(r12 + 0xCu), f3 = ps_l1(r12 + 0x14u);
            uint32_t idx = sim_ld16(ppc_mem_bias + r12 + 0x18u);
            uint32_t m = sim_ld32(ppc_mem_bias + r6 + 4u * idx);       /* lwzx r11, r6, r11 */
            gfx_ps f9 = ps_l(m), f10 = ps_l(m + 8u);
            gfx_ps f11 = ps_mul(f9, f0);
            f11 = ps_madd(f10, f1, f11);
            f11 = ps_sum0(f11, f11, f11);
            gfx_ps f13 = ps_mul(f9, f2);
            f10 = ps_mul(f10, f3);
            f13 = ps_sum1(f13, f10, f13);
            f9 = ps_l(m + 0x10u), f10 = ps_l(m + 0x18u);
            gfx_ps f12 = ps_mul(f9, f0);
            f12 = ps_madd(f10, f1, f12);
            f11 = ps_sum1(f12, f11, f12);
            f9 = ps_mul(f9, f2);
            f10 = ps_mul(f10, f3);
            f10 = ps_sum1(f9, f10, f9);
            f10 = ps_sum1(f10, f13, f10);
            f13 = ps_sum0(f13, f10, f13);
            f9 = ps_l(m + 0x20u), f10 = ps_l(m + 0x28u);
            f0 = ps_mul(f9, f0);
            f1 = ps_madd(f10, f1, f0);
            f1 = ps_sum0(f1, f1, f1);
            f9 = ps_mul(f9, f2);
            f10 = ps_mul(f10, f3);
            f3 = ps_sum1(f9, f10, f9);
            f3 = ps_sum0(f3, f3, f3);
            f5 = ps_madds0(f11, f4, f5);
            f6 = ps_madds0(f1, f4, f6);
            f7 = ps_add(f13, f7);
            f8 = ps_add(f3, f8);
            off = (off + 0x20u) & 0x7FFu;
        } while ((int32_t)--n > 0);                     /* subic. r9, r9, 1; bgt */
        float *o = (float *)(ppc_mem_bias + r5 - 0x40u);
        ppc_psq_st(o + 0, f5.a), ppc_psq_st(o + 1, f5.b);
        ppc_psq_st(o + 2, f6.a);
        ppc_psq_st(o + 3, f7.a), ppc_psq_st(o + 4, f7.b);
        ppc_psq_st(o + 5, f8.a);
        if (!more) {                                    /* bgt cr5 skips the refill */
            r8 += 0x20;
            lc_dma_load((r10 + (off ^ 0x400u)) & ~0x1FFu, r4, 0x400u); /* DMA_U r4|0x8: 32 lines */
            r4 += 0x400u;
        }
    } while (--r7 != 0);                                /* subic. r7, r7, 1; bne */
    return (int32_t)off;
}

/* psq_l then psq_st (qr0) of one float to the pipe: its bits through ppc_canon */
static void wg_ps(uint32_t ea) { gfx_wg_put32(ppc_f32_bits(ppc_psq_l((const float *)(ppc_mem_bias + ea)))); }

/* fn_80078884 (0x80078884, 0xC0 bytes): fn_80078360's triangle strips of a skinned model's vertex records (0x40
 * bytes each: fn_80078538's layout) to the FIFO, by offset. flags (r3) say which attributes go; base (r4) is the
 * records' guest address; stream (r5) is guest words: a strip's vertex count, then that many byte offsets from
 * base, strip after strip; total (r6) counts down by count + 1 a strip while it stays above 0.
 * A strip: GX_DRAW_TRIANGLE_STRIP of format 0 (stb 0x98) and its count (sth), then each vertex: the position
 * (psq_st of x,y and z) and the normal (+0xC: of nx,ny and nz), the colour word +0x30 when flags bit 0x800
 * (extrwi 20) is set, and the pairs at +0x18 (bit 0x2000), +0x20 (0x4000) and +0x28 (0x8000). The inner loop is a
 * do-while: a count of 0 still sends one vertex, as retail does. The dcbt hints have no native meaning. */
uint32_t fn_80078884(uint32_t flags, uint32_t base, uint32_t stream, uint32_t total)
{
    if (__builtin_expect(cap_on != 0, 0) && cap_begin())
        cap_strips(0x80078884u, flags, base, stream, total);
    uint32_t r5 = stream;
    int32_t r6 = (int32_t)total;
    do {
        int32_t r7 = (int32_t)sim_ld32(ppc_mem_bias + r5);
        int32_t r8 = r7 + 1;
        sim_rule_imm_strip(0x98u, 0u, (uint32_t)r7 & 0xFFFFu, __builtin_return_address(0));   /* (render1-b5g) the strip's IMM */
        gfx_wg_put8(0x98);
        gfx_wg_put16((uint32_t)r7 & 0xFFFFu);
        r5 += 4u;
        uint32_t r0 = base + sim_ld32(ppc_mem_bias + r5);
        int more;
        do {
            r5 += 4u;
            uint32_t r11 = sim_ld32(ppc_mem_bias + r5);   /* the next offset (one past the strip at its end) */
            uint32_t v = r0;
            more = --r7 > 0;
            if (more)
                r0 = base + r11;
            wg_ps(v), wg_ps(v + 4u), wg_ps(v + 8u);           /* f0 (pair), f1 (W=1) */
            wg_ps(v + 0xCu), wg_ps(v + 0x10u), wg_ps(v + 0x14u); /* f2 (pair), f3 (W=1) */
            if (flags & 0x800u)
                gfx_wg_put32(sim_ld32(ppc_mem_bias + v + 0x30u));
            if (flags & 0x2000u)
                wg_ps(v + 0x18u), wg_ps(v + 0x1Cu);
            if (flags & 0x4000u)
                wg_ps(v + 0x20u), wg_ps(v + 0x24u);
            if (flags & 0x8000u)
                wg_ps(v + 0x28u), wg_ps(v + 0x2Cu);
        } while (more);
        r6 -= r8;
    } while (r6 > 0);
    return flags;
}

/* fn_80078944 (0x80078944, 0x94 bytes): the same for fn_80078360's other vertex format (its flag 1): format 1
 * strips (stb 0x99), the stream in halfwords (lhzu: a count, then offsets from base), and each vertex's words
 * moved as they are (lwz/stw): +0, +4, +8, then +0x30 when flags bit 0x1000 (extrwi 19) is set, +0xC (0x2000),
 * +0x10 (0x4000) and +0x14 (0x8000). The inner loop is a do-while here too: a count of 0 still sends one vertex. */
uint32_t fn_80078944(uint32_t flags, uint32_t base, uint32_t stream, uint32_t total)
{
    if (__builtin_expect(cap_on != 0, 0) && cap_begin())
        cap_strips(0x80078944u, flags, base, stream, total);
    uint32_t r5 = stream - 2u;
    int32_t r6 = (int32_t)total;
    do {
        r5 += 2u;
        int32_t r7 = (int32_t)sim_ld16(ppc_mem_bias + r5);
        int32_t r8 = r7 + 1;
        sim_rule_imm_strip(0x98u, 1u, (uint32_t)r7 & 0xFFFFu, __builtin_return_address(0));   /* (render1-b5g) the strip's IMM */
        gfx_wg_put8(0x99);
        gfx_wg_put16((uint32_t)r7);
        do {
            r5 += 2u;
            uint32_t v = base + sim_ld16(ppc_mem_bias + r5);
            gfx_wg_put32(sim_ld32(ppc_mem_bias + v));
            gfx_wg_put32(sim_ld32(ppc_mem_bias + v + 4u));
            gfx_wg_put32(sim_ld32(ppc_mem_bias + v + 8u));
            if (flags & 0x1000u)
                gfx_wg_put32(sim_ld32(ppc_mem_bias + v + 0x30u));
            if (flags & 0x2000u)
                gfx_wg_put32(sim_ld32(ppc_mem_bias + v + 0xCu));
            if (flags & 0x4000u)
                gfx_wg_put32(sim_ld32(ppc_mem_bias + v + 0x10u));
            if (flags & 0x8000u)
                gfx_wg_put32(sim_ld32(ppc_mem_bias + v + 0x14u));
        } while (--r7 > 0);
        r6 -= r8;
    } while (r6 > 0);
    return flags;
}
