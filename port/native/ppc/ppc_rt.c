/* ppc_rt.c: see ppc_rt.h. Written from the functions' PowerPC instructions as the community decompilation's
 * build disassembles them; no game bytes are in this file. */
/* the game's own code: the arena's base read once a function (sim_mem.h SIM_BIAS) */
#define SIM_BIAS_ONCE 1
#include "ppc_rt.h"
#include "ppc_ops.h"

/* __div2i. The magnitudes are divided by restoring division, one quotient bit a step, with the carry as the
 * PowerPC has it: the step's carry is the next quotient bit and also the bit shifted into the dividend. The
 * comparison that decides a step is the sign of the high word of the trial remainder (retail's subfe.), not
 * the carry, so the carry of a failed step goes on into the next as retail's does. The shifts are slw / srw,
 * which shift everything out for counts 32..63 (counts here reach -1 and 65). */
uint64_t __div2i(uint64_t a, uint32_t b_hi, uint32_t b_lo) {
    uint32_t hi = (uint32_t)(a >> 32), lo = (uint32_t)a;
    uint32_t neg_a = hi & 0x80000000u, neg_b = b_hi & 0x80000000u;
    if (neg_a) {
        uint64_t m = 0u - (((uint64_t)hi << 32) | lo);
        hi = (uint32_t)(m >> 32), lo = (uint32_t)m;
    }
    if (neg_b) {
        uint64_t m = 0u - (((uint64_t)b_hi << 32) | b_lo);
        b_hi = (uint32_t)(m >> 32), b_lo = (uint32_t)m;
    }
    int32_t za = hi ? (int32_t)ppc_cntlzw(hi) : 32 + (int32_t)ppc_cntlzw(lo);
    int32_t zb = b_hi ? (int32_t)ppc_cntlzw(b_hi) : 32 + (int32_t)ppc_cntlzw(b_lo);
    if (za > zb)
        return 0;
    int32_t up = za + (63 - zb);      /* the dividend's shift left */
    uint32_t n = (uint32_t)(zb - za + 1); /* the steps: 1..65 */
    uint32_t rh, rl;                  /* the remainder: the dividend shifted right by n */
    if ((int32_t)n >= 32) {
        rl = ppc_srw(hi, n - 32u);
        rh = 0;
    } else {
        rl = ppc_srw(lo, n) | ppc_slw(hi, 32u - n);
        rh = ppc_srw(hi, n);
    }
    if (up >= 32) {
        hi = ppc_slw(lo, (uint32_t)(up - 32));
        lo = 0;
    } else {
        hi = ppc_slw(hi, (uint32_t)up) | ppc_srw(lo, (uint32_t)(32 - up));
        lo = ppc_slw(lo, (uint32_t)up);
    }
    uint32_t ca = 0;
    do {
        /* the four words shifted left as one, the carry in at the bottom */
        uint32_t c1 = lo >> 31, c2 = hi >> 31, c3 = rl >> 31, c4 = rh >> 31;
        lo = (lo << 1) | ca;
        hi = (hi << 1) | c1;
        rl = (rl << 1) | c2;
        rh = (rh << 1) | c3;
        (void)c4; /* adde r7's carry is overwritten by subfc before anything reads it */
        uint32_t tl = rl - b_lo;
        uint32_t borrow = rl < b_lo;  /* subfc: carry = no borrow */
        uint32_t th = rh - b_hi - borrow;
        /* subfe: carry out of rh + ~b_hi + !borrow */
        ca = (uint32_t)(((uint64_t)rh + (uint64_t)(uint32_t)~b_hi + (uint64_t)(borrow ^ 1u)) >> 32);
        if ((int32_t)th >= 0) {
            rl = tl;
            rh = th;
            ca = 1; /* addic r0, -1, 1 */
        }
    } while (--n);
    {
        uint32_t c1 = lo >> 31;
        lo = (lo << 1) | ca;
        hi = (hi << 1) | c1;
    }
    uint64_t q = ((uint64_t)hi << 32) | lo;
    if (neg_a ^ neg_b)
        q = 0u - q;
    return q;
}

uint32_t __cvt_fp2unsigned(double x) { return ppc_cvt_fp2unsigned(x); }

/* PSMTXScale: m is retail memory (big-endian, ppc_mem.h); stfs stores the bits */
void PSMTXScale(float *m, float x, float y, float z) {
    const float zero = 0.0f; /* lbl_801A6F4C */
    sim_stf(&m[0], x);
    sim_stf(&m[1], zero), sim_stf(&m[2], zero), sim_stf(&m[3], zero), sim_stf(&m[4], zero);
    sim_stf(&m[5], y);
    sim_stf(&m[6], zero), sim_stf(&m[7], zero), sim_stf(&m[8], zero), sim_stf(&m[9], zero);
    sim_stf(&m[10], z);
    sim_stf(&m[11], zero);
}

/* PSMTXQuat: retail's lanes, one at a time (q and m retail memory: ppc_psq_l / ppc_psq_st read and write them
 * big-endian); lanes whose results no store reads are left out. s is 2 / |q|^2
 * from fres and one Newton step. */
void PSMTXQuat(float *m, const float *q) {
    const float one = 1.0f; /* lbl_801A6F48 */
    float x = ppc_psq_l(&q[0]), y = ppc_psq_l(&q[1]), z = ppc_psq_l(&q[2]), w = ppc_psq_l(&q[3]);
    float zero = ppc_fsubs(one, one), two = ppc_fadds(one, one);
    float xx = ppc_fmuls(x, x), yy = ppc_fmuls(y, y);
    float zz_xx = ppc_fmadds(z, z, xx), ww_yy = ppc_fmadds(w, w, yy);
    float zz = ppc_fmuls(z, z);
    float n = ppc_fadds(zz_xx, ww_yy);
    float yw = ppc_fmuls(y, w), xw = ppc_fmuls(x, w);
    float r = (float)ppc_fres((double)n);
    float zz_yy = ppc_fadds(zz, yy);
    float t = ppc_fnmsubs(n, r, two);
    float zw = ppc_fmuls(z, w);
    t = ppc_fmuls(r, t);
    float xx_yy = ppc_fadds(xx, yy);
    float s = ppc_fmuls(t, two);
    float xy_p = ppc_fmadds(x, y, zw), xy_m = ppc_fmsubs(x, y, zw);
    ppc_psq_st(&m[3], zero);
    float m10 = ppc_fnmsubs(xx_yy, s, one);
    float m5 = ppc_fnmsubs(zz_xx, s, one), m0 = ppc_fnmsubs(zz_yy, s, one);
    ppc_psq_st(&m[11], zero);
    xy_p = ppc_fmuls(xy_p, s);
    xy_m = ppc_fmuls(xy_m, s);
    ppc_psq_st(&m[10], m10);
    float xz_p = ppc_fmadds(x, z, yw), yz_p = ppc_fmadds(y, z, xw);
    float xz_m = ppc_fnmsubs(yw, two, xz_p), yz_m = ppc_fnmsubs(xw, two, yz_p);
    ppc_psq_st(&m[4], xy_p);
    ppc_psq_st(&m[5], m5);
    xz_p = ppc_fmuls(xz_p, s), yz_p = ppc_fmuls(yz_p, s);
    xz_m = ppc_fmuls(xz_m, s), yz_m = ppc_fmuls(yz_m, s);
    ppc_psq_st(&m[0], m0);
    ppc_psq_st(&m[1], xy_m);
    ppc_psq_st(&m[2], xz_p);
    ppc_psq_st(&m[6], yz_m);
    ppc_psq_st(&m[7], zero);
    ppc_psq_st(&m[8], xz_m);
    ppc_psq_st(&m[9], yz_p);
}

int32_t fn_8006FC1C(const char *a, const char *b) {
    if (a[0] != b[0])
        return 0;
    for (uint32_t i = 1;; i++) {
        if (a[i] != b[i])
            return 0;
        if (a[i] == 0)
            return 1;
    }
}

int32_t fn_8006FC5C(const char *a, const char *b, int32_t n) {
    uint32_t left = (uint32_t)n;
    if (left == 0)
        return 0;
    left--;
    if (a[0] != b[0])
        return 0;
    for (uint32_t i = 1; left != 0; i++) {
        left--;
        if (a[i] != b[i])
            return 0;
        if (left == 0 || a[i] == 0)
            return 1;
    }
    return 1;
}

/* __shl2i (0x80079D04, assembly only): MWCC's 64-bit shift left, (hi:lo) << n, n in r5. Each part shifts with slw,
 * which takes the amount's low six bits and gives 0 from 32 on, so the result is the C shift for n & 63 (0 for
 * 64..63+). Declared by its callers (main.rel spline.c fn_1_F8158: (u32 hi, u32 lo, s16 count)); no prototype in
 * ppc_rt.h, as the decomp's units declare it in three ways. */
uint64_t __shl2i(uint32_t hi, uint32_t lo, int32_t n)
{
    const uint32_t s = (uint32_t)n & 63u;
    const uint64_t v = (uint64_t)hi << 32 | lo;
    return s < 64u ? v << s : 0u;
}
