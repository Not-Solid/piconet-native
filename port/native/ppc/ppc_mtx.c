/* ppc_mtx.c: see ppc_mtx.h. Written from the functions' PowerPC instructions as the community decompilation's
 * build disassembles them; no game bytes are in this file. Comments give the retail address of each entry.
 * Memory follows the memory rule (ppc_mem.h): every vector, matrix and locked-cache word is read with LD (sim_ldf:
 * lfs, the bits untouched) and written with ST (sim_stf: stfs) or ppc_psq_st, big-endian; the matrix stack's top
 * with sim_ld32 / sim_st32. A float result and every paired-single load or store (psq_l, psq_st) go through
 * ppc_canon (ppc_ops.h says why). Local arrays (a result being built) are host values. */
/* the game's own code: the arena's base read once a function (sim_mem.h SIM_BIAS) */
#define SIM_BIAS_ONCE 1
#include "ppc_mtx.h"
#include "ppc_ops.h"
#include "ppc_mtx_check.h"

/* MTX_FAST: the matrices' fast paths (below, "the fast paths") are compiled: x86-64 with AVX2 and FMA, the plain copy
 * of this unit. Never in the tracked copy (a whole row stored writes words the record would see as written), the
 * lanes' audit (which is told every access), the tests' build of the AArch64 guards, or on AArch64. */
#if defined(__x86_64__) && defined(__AVX2__) && defined(__FMA__) && SIM_MEMORY_BIG_ENDIAN && !PPC_TINY_GUARD && \
    !defined(SIM_LC_TRACKED) && !defined(SIM_MEM_AUDIT) && !defined(PPC_MTX_NO_FAST)
#define MTX_FAST 1
#include <immintrin.h>
#else
#define MTX_FAST 0
#endif

/* (the plain build's: this unit is built twice, sim/lc-tracked.tsv, and the tracked copy reads the plain one's; so
 * does a measuring build's second copy, SIM_AB_COPY: fastbuild.py FASTBUILD_LC_AB) */
#if !defined(SIM_LC_TRACKED) && !defined(SIM_AB_COPY)
const float *ppc_mtx_sin_table, *ppc_mtx_tan_table, *ppc_mtx_atan_table;
/* (ppc_mtx_check.h) */
int ppc_mtx_mode;
uint64_t ppc_mtx_check_n[PPC_MTX_GROUPS][4];
const int ppc_mtx_fast = MTX_FAST;
#endif

#define LC PPC_LC
#define LD(p) sim_ldf(p)
#define ST(p, v) sim_stf((p), (v))
/* the locked cache's constants: 0, 1, 0.5 */
#define LC_ZERO LD(&LC->zero)
#define LC_ONE LD(&LC->one)
#define LC_HALF LD(&LC->half)

/* ---- the class of a single, as the library reads it from FPSCR after an operation (mcrfs) ---- */
PPC_INLINE int is_nan_bits(uint32_t b) { return (b & 0x7FFFFFFFu) > 0x7F800000u; }
/* a positive normal number: the only class the root code computes on */
PPC_INLINE int is_pos_normal_bits(uint32_t b) { return b - 0x00800000u < 0x7F000000u; }

#define BITS_INF 0x7F800000u
#define BITS_NAN 0x7FFF0000u /* the library's own NaN (lis r0, 0x7fff) */

/* 0x8006D088: 1/sqrt(x) for a positive normal x: the estimate, then two Newton steps y = y * (1.5 - 0.5*x*y*y).
 * x is the register's double: two of the entries narrow a copy for the class test and leave the double here.
 * The estimate is a double of 27 bits; the first two multiplies see it (ppc_fmuls_d). */
PPC_INLINE float rsqrt_newton(double x, float half) {
    float hs = ppc_fmuls_d((double)half, x);
    float three_half = ppc_fadds(ppc_fadds(half, half), half);
    double e = ppc_frsqrte(x);
    float t = ppc_fmuls_d(e, e);
    t = ppc_fnmsubs(t, hs, three_half);
    float y = ppc_frsp(e * (double)t);
    t = ppc_fmuls(y, y);
    t = ppc_fnmsubs(t, hs, three_half);
    return ppc_fmuls(y, t);
}

/* 0x8006D0B4 */
float ppc_mtx_lbl_8006D0B4(double x) {
    float s = ppc_canon(ppc_frsp(x));
    uint32_t b = ppc_f32_bits(s);
    if (!is_pos_normal_bits(b)) {
        if (b == BITS_INF)
            return ppc_f32_from_bits(BITS_INF);
        return ppc_f32_from_bits(is_nan_bits(b) ? BITS_NAN : 0u);
    }
    return ppc_canon(ppc_fmuls(rsqrt_newton(x, LC_HALF), s));
}

/* 0x8006D0E8 */
float ppc_mtx_lbl_8006D0E8(double x) {
    float s = ppc_canon(ppc_frsp(x));
    uint32_t b = ppc_f32_bits(s);
    if (!is_pos_normal_bits(b)) {
        if (b == BITS_INF)
            return 0.0f;
        return ppc_f32_from_bits(is_nan_bits(b) ? BITS_NAN : BITS_INF);
    }
    return ppc_canon(rsqrt_newton(s, LC_HALF));
}

/* 0x8006D118. For +infinity retail stores 0 and returns +infinity (the two swapped); kept. */
float ppc_mtx_lbl_8006D118(float *root, double x) {
    float s = ppc_canon(ppc_frsp(x));
    uint32_t b = ppc_f32_bits(s);
    if (!is_pos_normal_bits(b)) {
        uint32_t out = 0u, ret = BITS_INF;
        if (is_nan_bits(b))
            out = ret = BITS_NAN;
        else if (b == (0x80000000u | BITS_INF))
            out = BITS_INF, ret = 0u;
        ST(root, ppc_f32_from_bits(out));
        return ppc_f32_from_bits(ret);
    }
    float y = rsqrt_newton(x, LC_HALF);
    ST(root, ppc_fmuls(y, s));
    return ppc_canon(y);
}

/* 0x8006D188 */
float ppc_mtx_lbl_8006D188(int32_t angle) {
    uint32_t a = (uint32_t)angle, i = a & 0x3FFFu;
    if (a & 0x4000u)
        i = 0x4000u - i;
    float f = ppc_mtx_sin_table[i];
    return ppc_canon(a & 0x8000u ? -f : f);
}

/* 0x8006D1C8, shared by the three entries below */
PPC_INLINE ppc_sincos_t sincos(uint32_t a) {
    uint32_t i = a & 0x3FFFu;
    int neg = (a & 0x8000u) != 0, quarter = (a & 0x4000u) != 0;
    if (quarter)
        i = 0x4000u - i;
    ppc_sincos_t r;
    r.sin = ppc_mtx_sin_table[i];
    r.cos = ppc_mtx_sin_table[0x4000u - i];
    if (neg)
        r.sin = ppc_fnabsf(r.sin);
    if (neg != quarter)
        r.cos = ppc_fnabsf(r.cos);
    r.sin = ppc_canon(r.sin);
    r.cos = ppc_canon(r.cos);
    return r;
}
/* 0x8006D1C4 */
ppc_sincos_t ppc_mtx_lbl_8006D1C4(int32_t angle) { return sincos((uint32_t)angle); }
/* 0x8006D1BC */
void ppc_mtx_lbl_8006D1BC(int32_t angle, float *sin_out, float *cos_out) {
    ppc_sincos_t r = sincos((uint32_t)angle);
    ST(sin_out, r.sin);
    ST(cos_out, r.cos);
}
/* 0x8006D1B8 */
void ppc_mtx_lbl_8006D1B8(int32_t angle, float *sin_cos) { ppc_mtx_lbl_8006D1BC(angle, sin_cos, sin_cos + 1); }

/* 0x8006D21C */
float ppc_mtx_lbl_8006D21C(int32_t angle) {
    uint32_t a = (uint32_t)angle, i = a & 0x3FFFu;
    if (a & 0x4000u)
        return ppc_canon(ppc_fnabsf(ppc_mtx_tan_table[0x4000u - i]));
    return ppc_canon(ppc_mtx_tan_table[i]);
}

/* ---- arc functions: angles out, 0x10000 a turn, sign-extended from 16 bits ---- */

PPC_INLINE int32_t s16(uint32_t v) { return (int32_t)(int16_t)(uint16_t)v; }
/* "negative" as FPSCR's FL bit says it of a canonical single: below zero (not -0, not a NaN) */
PPC_INLINE int fl(float s) { return s < 0.0f; }
PPC_INLINE int32_t atan_diagonal(int neg1, int diff) { return s16(0x2000u | ((uint32_t)neg1 << 15) | ((uint32_t)diff << 14)); }

/* 0x8006D2F0: the angle of a ratio in [0, 1) from the table (a slope and a base for each of 4096 steps of the
 * ratio's fixed-point value), rounded to nearest, then unfolded by the three flags. */
PPC_INLINE int32_t atan_tail(float ratio, int swapped, int diff, int neg1) {
    uint32_t b = ppc_canon_bits(ppc_f32_bits(ratio));
    uint32_t m = (b & 0x007FFFFFu) | 0x00800000u;
    uint32_t sh = 0x87u - ((b >> 23) & 0xFFu);
    if (sh & ~31u)
        sh |= 0x20u;
    uint32_t off = ppc_srw(m, sh) & 0x7FF8u;
    const float *e = (const float *)((const uint8_t *)ppc_mtx_atan_table + off);
    uint32_t r = (uint32_t)ppc_fctiw((double)ppc_fmadds(ratio, e[0], e[1]));
    if (swapped)
        r = 0x4000u - r;
    if (diff)
        r = 0x8000u - r;
    if (neg1)
        r -= 0x8000u;
    return s16(r);
}

/* 0x8006D24C: atan2(y, x) */
int32_t ppc_mtx_lbl_8006D24C(double y, double x) {
    float s2 = ppc_canon(ppc_frsp(x));
    float s1 = ppc_canon(ppc_frsp(y));
    uint32_t m1 = ppc_f32_bits(s1) & 0x7FFFFFFFu, m2 = ppc_f32_bits(s2) & 0x7FFFFFFFu;
    int neg1 = fl(s1), neg2 = fl(s2);
    if (m1 >= BITS_INF || m2 >= BITS_INF) {
        if (m1 > BITS_INF || m2 > BITS_INF)
            return 0;
        if (m1 == m2)
            return atan_diagonal(neg1, neg1 ^ neg2);
        /* one infinity: retail takes the sign from both operands (so y = +inf with a negative x is -90 degrees) */
        return s16(((uint32_t)(neg1 ^ neg2) << 15) | (m1 == BITS_INF ? 0x4000u : 0u));
    }
    if (m1 == 0 && m2 == 0)
        return 0;
    float a1 = ppc_fabsf(s1), a2 = ppc_fabsf(s2);
    if (a2 == a1)
        return atan_diagonal(neg1, neg1 ^ neg2);
    if (a2 > a1)
        return atan_tail(ppc_fdivs(a1, a2), 0, neg1 ^ neg2, neg1);
    return atan_tail(ppc_fdivs(a2, a1), 1, neg1 ^ neg2, neg1);
}

/* 0x8006D2AC: atan(x). For an infinity retail reads the caller's CR7 (a leftover: the code is shared with
 * atan2, where CR7 holds the other operand's class); here that bit counts as clear, so +inf is 0x4000 and
 * -inf is -0x4000. */
int32_t ppc_mtx_lbl_8006D2AC(double x) {
    float s = ppc_canon(ppc_frsp(x));
    uint32_t m = ppc_f32_bits(s) & 0x7FFFFFFFu;
    int neg = fl(s);
    if (m >= BITS_INF)
        return m > BITS_INF ? 0 : s16(((uint32_t)neg << 15) | 0x4000u);
    if (m == 0)
        return 0;
    float a = ppc_fabsf(s), one = LC_ONE;
    if (a == one)
        return atan_diagonal(neg, neg);
    if (a < one)
        return atan_tail(a, 0, neg, neg);
    return atan_tail(ppc_fdivs(one, a), a > one, neg, neg);
}

/* 0x8006D3D0: asin(x) */
int32_t ppc_mtx_lbl_8006D3D0(float x) {
    if ((double)ppc_fabsf(x) > 1.0)
        return x > 0.0f ? 0x4000 : -0x4000;
    float c = ppc_mtx_lbl_8006D0B4((double)ppc_fsubs(1.0f, ppc_fmuls(x, x)));
    if (c > 0x1p-23f)
        return ppc_mtx_lbl_8006D2AC((double)ppc_fdivs(x, c));
    return x > 0.0f ? 0x4000 : -0x4000;
}

/* 0x8006D46C: acos(x) */
int32_t ppc_mtx_lbl_8006D46C(float x) {
    if ((double)ppc_fabsf(x) > 1.0)
        return x > 0.0f ? 0 : -0x8000;
    int32_t r;
    float c = ppc_mtx_lbl_8006D0B4((double)ppc_fsubs(1.0f, ppc_fmuls(x, x)));
    if (c > 0x1p-23f)
        r = ppc_mtx_lbl_8006D2AC((double)ppc_fdivs(x, c));
    else
        r = x > 0.0f ? 0x4000 : -0x4000;
    return s16(0x4000u - (uint32_t)r);
}

/* ---- vectors (float[3]) ---- */

/* 0x8006D534: the cosine of the angle between a and b: dot / sqrt(|a|^2 |b|^2); 0 when the product of the
 * squares is zero, tiny or negative, +inf when it is +inf */
float ppc_mtx_lbl_8006D534(const float *a, const float *b) {
    float a0 = LD(&a[0]), a1 = LD(&a[1]), a2 = LD(&a[2]), b0 = LD(&b[0]), b1 = LD(&b[1]), b2 = LD(&b[2]);
    float aa = ppc_fmuls(a0, a0), bb = ppc_fmuls(b0, b0), ab = ppc_fmuls(a0, b0);
    aa = ppc_fmadds(a1, a1, aa);
    bb = ppc_fmadds(b1, b1, bb);
    ab = ppc_fmadds(a1, b1, ab);
    aa = ppc_fmadds(a2, a2, aa);
    bb = ppc_fmadds(b2, b2, bb);
    ab = ppc_fmadds(a2, b2, ab);
    float p = ppc_canon(ppc_fmuls(aa, bb));
    uint32_t pb = ppc_f32_bits(p);
    if (!is_pos_normal_bits(pb)) {
        if (pb == BITS_INF)
            return ppc_f32_from_bits(BITS_INF);
        return ppc_f32_from_bits(is_nan_bits(pb) ? BITS_NAN : 0u);
    }
    return ppc_canon(ppc_fmuls(rsqrt_newton((double)p, LC_HALF), ab));
}

/* 0x8006D5A4: out = a + t * (b - a), a component at a time (out may be a or b) */
void ppc_mtx_lbl_8006D5A4(const float *a, const float *b, float *out, float t) {
    for (int i = 0; i < 3; i++) {
        float x = LD(&a[i]);
        ST(&out[i], ppc_fadds(x, ppc_fmuls(t, ppc_fsubs(LD(&b[i]), x))));
    }
}

/* 0x8006D5F0: dst = src scaled to length len; zero when |src|^2 is not a positive normal number */
void ppc_mtx_lbl_8006D5F0(const float *src, float *dst, float len) {
    float x = LD(&src[0]), y = LD(&src[1]), z = LD(&src[2]);
    float sq = ppc_canon(ppc_fmadds(z, z, ppc_fmadds(y, y, ppc_fmuls(x, x))));
    if (!is_pos_normal_bits(ppc_f32_bits(sq))) {
        float zero = LC_ZERO;
        ST(&dst[0], zero);
        ST(&dst[1], zero);
        ST(&dst[2], zero);
        return;
    }
    float k = ppc_fmuls(rsqrt_newton((double)sq, LC_HALF), len);
    ST(&dst[0], ppc_fmuls(x, k));
    ST(&dst[1], ppc_fmuls(y, k));
    ST(&dst[2], ppc_fmuls(z, k));
}

/* 0x8006D668: v normalised in place; returns its length (0 and a zero vector when |v|^2 is not a positive
 * normal number) */
float ppc_mtx_lbl_8006D668(float *v) {
    float x = LD(&v[0]), y = LD(&v[1]), z = LD(&v[2]);
    float sq = ppc_canon(ppc_fmadds(z, z, ppc_fmadds(y, y, ppc_fmuls(x, x))));
    if (!is_pos_normal_bits(ppc_f32_bits(sq))) {
        float zero = LC_ZERO;
        ST(&v[0], zero);
        ST(&v[1], zero);
        ST(&v[2], zero);
        return ppc_canon(zero);
    }
    float k = rsqrt_newton((double)sq, LC_HALF);
    ST(&v[0], ppc_fmuls(x, k));
    ST(&v[1], ppc_fmuls(y, k));
    ST(&v[2], ppc_fmuls(z, k));
    return ppc_canon(ppc_fmuls(k, sq));
}

/* 0x8006D6FC: as 0x8006D534 without the class test (a zero vector gives a NaN, as in retail) */
float ppc_mtx_lbl_8006D6FC(const float *a, const float *b) {
    float a0 = LD(&a[0]), b0 = LD(&b[0]);
    float aa = ppc_fmuls(a0, a0);
    float a1 = LD(&a[1]);
    float bb = ppc_fmuls(b0, b0);
    float b1 = LD(&b[1]);
    float ab = ppc_fmuls(a0, b0);
    float a2 = LD(&a[2]);
    aa = ppc_fmadds(a1, a1, aa);
    float b2 = LD(&b[2]);
    bb = ppc_fmadds(b1, b1, bb);
    ab = ppc_fmadds(a1, b1, ab);
    aa = ppc_fmadds(a2, a2, aa);
    bb = ppc_fmadds(b2, b2, bb);
    ab = ppc_fmadds(a2, b2, ab);
    float p = ppc_canon(ppc_fmuls(aa, bb));
    return ppc_canon(ppc_fmuls(rsqrt_newton((double)p, LC_HALF), ab));
}

/* ---- matrices: float[12], rows of four; A is mtxA, B is mtxB ---- */
#define A (&LC->mtxA[0][0])
#define B (&LC->mtxB[0][0])
/* the two byte pairs the library builds its constants from: retail a = (0, 1), b = (1, 0) */
#define PAIR_A0 ((float)sim_ld8(&LC->pair_a[0]))
#define PAIR_A1 ((float)sim_ld8(&LC->pair_a[1]))
#define PAIR_B0 ((float)sim_ld8(&LC->pair_b[0]))
#define PAIR_B1 ((float)sim_ld8(&LC->pair_b[1]))

/* A matrix's words read at once: where the record serves every word of the first n inline (sim_lc_span; in no batch:
 * always) straight from that place, big-endian, the bits untouched (as LD); else word by word through LD, the record's
 * own path. Only the words `want` names (bit i: m[i]) are read either way, so the record sees the same reads. */
PPC_INLINE float raw_ldf(const uint8_t *s, unsigned i) {
    uint32_t v;
    __builtin_memcpy(&v, s + 4u * i, 4);
    return ppc_f32_from_bits(SIM_SWAP32(v));
}
PPC_INLINE void rd_mtx(const float *m, float *o, unsigned n, unsigned want) {
    const uint8_t *s = (const uint8_t *)sim_lc_span(m, 4u * n, 0);
    if (s) {
        for (unsigned i = 0; i < n; i++)
            if (want >> i & 1u)
                o[i] = raw_ldf(s, i);
    } else {
        for (unsigned i = 0; i < n; i++)
            if (want >> i & 1u)
                o[i] = LD(&m[i]);
    }
}
#define RD12(m, o) rd_mtx((m), (o), 12, 0xFFFu)
#define RD3X3(m, o) rd_mtx((m), (o), 11, 0x777u) /* m[0..2], m[4..6], m[8..10] */

/* ---- the fast paths (MTX_FAST: x86-64 with AVX2 and FMA, the plain copy) ----
 * Each `X_old` below is the code as it was before the fast paths, unchanged: on every other build (the tracked copy,
 * AArch64, the audit's and the guards' builds) an entry is exactly that. With MTX_FAST an entry first tries `X_fast`:
 * the same operations in the same order on a matrix row or column at a time (one SSE lane an operation: each lane is
 * the scalar instruction's result bit for bit), 16 bytes a load and a store (a matrix row; a vector is read 4 bytes a
 * word and written 8 and 4, so a caller's stores forward into the loads and these stores into a caller's loads).
 * A fast path stores only what `X_old` would store:
 *   - a fused lane that ppc_fmadds's tested form would hand to its slow sequence (a zero exponent with both factors
 *     not zero) is either made by that sequence in place (v_fma_fix, in a second try `X_fix`: the transforms and
 *     translates) or sends the call to `X_old`. (Under ppc_ops.h's plain forms `X_old` no longer has that sequence:
 *     the fused instruction alone is the reference, a lane of the packed one too (proven lane by lane by the former
 *     ppc/test harness). The detour
 *     here gives the same bits and is kept until the fast paths are measured without it.);
 *   - every computed lane must be plain: a zero or a normal number. Then ppc_canon leaves it as it is (ppc_psq_st),
 *     and no NaN or infinity took part (only sums, products and fused ones are computed, which keep both), so the
 *     operand order, which picks a NaN's payload, cannot matter. Otherwise nothing is stored and `X_old` runs;
 *   - a word copied through a register is canonicalised by v_canon / v_canon_be, ppc_canon_bits lane by lane;
 *   - a word of a matrix row the entry does not write is written again with the bits it had (a whole row a store:
 *     word stores would stall the next row load). Only for mtxA's rows; no word outside the entry's own is touched
 *     anywhere else.
 * ppc_mtx_mode (ppc_mtx.h): 0 as above; 1 the check: every such call runs the fast path and `X_old` from the same
 * memory and compares all they wrote (ppc_mtx_check_n); 2 `X_old` only (tests and measurements). */
#if MTX_FAST
#define MTX_OLD static __attribute__((noinline, unused))
#define MTX_LIKELY(x) __builtin_expect(!!(x), 1)
typedef __m128 vf;
typedef __m128i vi;
#define V_I(x) _mm_set1_epi32((int)(x))
#define V_BSWAP _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12)
#define V_MASK(v) _mm_movemask_ps(_mm_castsi128_ps(v))
/* four words of a matrix row: big-endian memory to host lanes and back, the bits untouched (as lfs / stfs) */
PPC_INLINE vf v_ldrow(const float *p) {
    return _mm_castsi128_ps(_mm_shuffle_epi8(_mm_loadu_si128((const __m128i *)(const void *)p), V_BSWAP));
}
PPC_INLINE void v_strow(float *p, vf v) {
    _mm_storeu_si128((__m128i *)(void *)p, _mm_shuffle_epi8(_mm_castps_si128(v), V_BSWAP));
}
/* a vector's three words (x, y, z, 0): three loads of a word each (the barriers keep the compiler from making one
 * 8-byte load of two, which no caller's two word stores would forward into), never the word after. The words pass as
 * they lie in memory, bits only. */
PPC_INLINE vf v_ld3(const float *p) {
    float a, b, c;
    __builtin_memcpy(&a, p, 4);
    __builtin_memcpy(&b, p + 1, 4);
    __builtin_memcpy(&c, p + 2, 4);
    PPC_BARRIER(a);
    PPC_BARRIER(b);
    PPC_BARRIER(c);
    const vf v = _mm_movelh_ps(_mm_unpacklo_ps(_mm_set_ss(a), _mm_set_ss(b)), _mm_set_ss(c));
    return _mm_castsi128_ps(_mm_shuffle_epi8(_mm_castps_si128(v), V_BSWAP));
}
/* lanes 0..2 to a vector's three words: 8 bytes and 4, never the word after */
PPC_INLINE void v_st3(float *p, vf v) {
    const vi b = _mm_shuffle_epi8(_mm_castps_si128(v), V_BSWAP);
    _mm_storel_epi64((__m128i *)(void *)p, b);
    const uint32_t z = (uint32_t)_mm_extract_epi32(b, 2);
    __builtin_memcpy(p + 2, &z, 4);
}
/* fneg: the sign bit, of a NaN too */
PPC_INLINE vf v_neg(vf v) { return _mm_xor_ps(v, _mm_castsi128_ps(V_I(0x80000000u))); }
/* the lanes not zero, as C's a != 0.0f (a NaN is not zero; a denormal is zero under denormals-are-zero) */
PPC_INLINE vi v_nz(vf a) { return _mm_castps_si128(_mm_cmp_ps(a, _mm_setzero_ps(), _CMP_NEQ_UQ)); }
/* the lanes where ppc_fmadds(a, b, c) = r takes its slow sequence: r's exponent zero, a and b not zero. Under
 * ppc_ops.h's plain forms ppc_fmadds has no slow sequence (the fused instruction alone is the reference, a lane of the
 * packed one too, proven by the former ppc/test harness), so no lane does (render1-vk66: the detour measured, 8.2 of
 * what-made-it-run.md, and dropped there; its operands' tests fall away with it). */
PPC_INLINE vi v_fma_slow(vf r, vi nza, vi nzb) {
#if PPC_PLAIN_FORMS && !defined(PPC_MTX_V0)
    (void)r, (void)nza, (void)nzb;
    return _mm_setzero_si128();
#else
    const vi ez = _mm_cmpeq_epi32(_mm_and_si128(_mm_castps_si128(r), V_I(0x7F800000u)), _mm_setzero_si128());
    return _mm_and_si128(ez, _mm_and_si128(nza, nzb));
#endif
}
/* the lanes that are a zero or a normal number. Every lane it is asked about is COMPUTED here (a product, sum or fused
 * result: never a word copied from memory), and under the plain forms the thread is in the sim's float mode (ppc_ops.h:
 * flush-to-zero), where no computed result is a denormal: there the test is "finite", one compare (render1-vk66). */
PPC_INLINE vi v_plain(vf t) {
#if PPC_PLAIN_FORMS && !defined(PPC_MTX_V0)
    const vf abs = _mm_and_ps(t, _mm_castsi128_ps(V_I(0x7FFFFFFFu)));
    return _mm_castps_si128(_mm_cmp_ps(abs, _mm_castsi128_ps(V_I(0x7F800000u)), _CMP_LT_OQ));
#else
    const vi abs = _mm_and_si128(_mm_castps_si128(t), V_I(0x7FFFFFFFu));
    const vi u = _mm_sub_epi32(abs, V_I(0x00800000u));
    const vi normal = _mm_cmpeq_epi32(_mm_min_epu32(u, V_I(0x7EFFFFFFu)), u);
    return _mm_or_si128(normal, _mm_cmpeq_epi32(abs, _mm_setzero_si128()));
#endif
}
PPC_INLINE int v_all(vi ok, int lanes) { return (V_MASK(ok) & lanes) == lanes; }
/* (PPC_MTX_V0, a measuring build only: the integer forms and the detour, as before render1-vk66) */
#if PPC_PLAIN_FORMS && !defined(PPC_MTX_V0)
/* ppc_canon on four host lanes under the plain forms: ppc_canon_plain's one subtraction of zero, packed (the same
 * instruction on each lane, in the sim's float mode: a denormal its signed zero, a signalling NaN quiet, anything
 * else itself: the reference on every one of the 2^32 singles, proven by the former ppc/test harness). Three
 * instructions with the
 * byte order's two shuffles where the integer form took ten (render1-vk66: the matrix stack's push and pop) */
PPC_INLINE vf v_canon(vf v) {
    vf z = _mm_setzero_ps();
    PPC_BARRIER(z);
    PPC_MODE_CHECKED();
    return _mm_sub_ps(v, z);
}
PPC_INLINE vi v_canon_be(vi be) {
    return _mm_shuffle_epi8(_mm_castps_si128(v_canon(_mm_castsi128_ps(_mm_shuffle_epi8(be, V_BSWAP)))), V_BSWAP);
}
#else
/* ppc_canon_bits on four host lanes */
PPC_INLINE vf v_canon(vf v) {
    const vi b = _mm_castps_si128(v), e = _mm_and_si128(b, V_I(0x7F800000u));
    vi r = b;
    if (PPC_NI)
        r = _mm_blendv_epi8(b, _mm_and_si128(b, V_I(0x80000000u)), _mm_cmpeq_epi32(e, _mm_setzero_si128()));
    const vi nan = _mm_andnot_si128(_mm_cmpeq_epi32(_mm_and_si128(b, V_I(0x007FFFFFu)), _mm_setzero_si128()),
                                    _mm_cmpeq_epi32(e, V_I(0x7F800000u)));
    return _mm_castsi128_ps(_mm_or_si128(r, _mm_and_si128(nan, V_I(0x00400000u))));
}
/* ppc_canon_bits on four big-endian words as they lie in memory (the masks in memory order): no byte swaps */
PPC_INLINE vi v_canon_be(vi be) {
    const vi exp = V_I(0x0000807Fu), e = _mm_and_si128(be, exp);
    vi r = be;
    if (PPC_NI)
        r = _mm_blendv_epi8(be, _mm_and_si128(be, V_I(0x00000080u)), _mm_cmpeq_epi32(e, _mm_setzero_si128()));
    const vi nan = _mm_andnot_si128(_mm_cmpeq_epi32(_mm_and_si128(be, V_I(0xFFFF7F00u)), _mm_setzero_si128()),
                                    _mm_cmpeq_epi32(e, exp));
    return _mm_or_si128(r, _mm_and_si128(nan, V_I(0x00004000u)));
}
#endif
/* the lanes `slow` names of r = fmadd(a, b, c), each made as ppc_fmadds makes it there: by its slow sequence */
static __attribute__((noinline, cold)) void mtx_fma_slow_lanes(float *r, const float *a, const float *b, const float *c,
                                                                 int slow) {
    for (int i = 0; i < 4; i++)
        if (slow >> i & 1) {
            PPC_COVER(100);
            r[i] = ppc_fmadds_slow(a[i], b[i], c[i]);
        }
}
PPC_INLINE vf v_fma_fix(vf r, vf a, vf b, vf c, int slow) {
    float fr[4], fa[4], fb[4], fc[4];
    _mm_storeu_ps(fr, r), _mm_storeu_ps(fa, a), _mm_storeu_ps(fb, b), _mm_storeu_ps(fc, c);
    mtx_fma_slow_lanes(fr, fa, fb, fc, slow);
    return _mm_loadu_ps(fr);
}
/* mtxA's fourth column (m3, m7, m11, m11) from its rows */
PPC_INLINE vf v_col3(vf r0, vf r1, vf r2) {
    return _mm_shuffle_ps(_mm_unpackhi_ps(r0, r1), r2, _MM_SHUFFLE(3, 3, 3, 2));
}

/* the check (ppc_mtx_mode 1): what a call's two ways wrote, compared. mtxA and the n bytes at out are all an entry
 * with a fast path writes (out may be in mtxA, or overlap it). Counts: ppc_mtx_check_n[group] = calls, fast path
 * taken, sent to the old code, differing (the fast path's memory against the old code's from the same start; or a fast
 * path that gave up after a store). */
typedef struct {
    uint8_t a[48], o[48], fa[48], fo[48];
    uint8_t *out;
    unsigned n, k, fast, bad;
} mtx_chk_t;
static __attribute__((noinline, cold)) void mtx_chk_begin(mtx_chk_t *c, unsigned k, void *out, unsigned n) {
    c->out = (uint8_t *)out, c->n = n, c->k = k, c->fast = 0, c->bad = 0;
    __builtin_memcpy(c->a, A, 48);
    __builtin_memcpy(c->o, c->out, n);
}
static __attribute__((noinline, cold)) void mtx_chk_fast(mtx_chk_t *c, int took) {
    c->fast = took != 0;
    if (!took) {
        c->bad = __builtin_memcmp(c->a, A, 48) != 0 || __builtin_memcmp(c->o, c->out, c->n) != 0;
        return;
    }
    __builtin_memcpy(c->fa, A, 48);
    __builtin_memcpy(c->fo, c->out, c->n);
    __builtin_memcpy(c->out, c->o, c->n);
    __builtin_memcpy(A, c->a, 48);
}
static __attribute__((noinline, cold)) void mtx_chk_end(mtx_chk_t *c) {
    if (c->fast)
        c->bad = __builtin_memcmp(c->fa, A, 48) != 0 || __builtin_memcmp(c->fo, c->out, c->n) != 0;
    __atomic_fetch_add(&ppc_mtx_check_n[c->k][0], 1, __ATOMIC_RELAXED);
    __atomic_fetch_add(&ppc_mtx_check_n[c->k][c->fast ? 1 : 2], 1, __ATOMIC_RELAXED);
    if (c->bad)
        __atomic_fetch_add(&ppc_mtx_check_n[c->k][3], 1, __ATOMIC_RELAXED);
}
/* MTX_PATH: the helper NAME SIG. FAST is 1 when the fast path did the work and 0 when it stored nothing; OLD is the
 * code as it was (a call that is not inlined, so the fast path carries none of its frame); K the check's group, OUT
 * and N the N (<= 48) bytes the two write beside mtxA. ARGS: SIG's names, for the call of the check's own function. */
#define MTX_PATH(NAME, SIG, ARGS, K, OUT, N, FAST, OLD) MTX_PATH2(NAME, SIG, ARGS, K, OUT, N, FAST, OLD, FAST, OLD)
/* MTX_PATH2: as MTX_PATH where the fast path has a second try. ELSE is what runs when FAST stored nothing (a call
 * that is not inlined and ends in the old code itself); TRY is all of it for the check: 1 when either try stored. */
#define MTX_PATH2(NAME, SIG, ARGS, K, OUT, N, FAST, ELSE, TRY, OLD)                                                   \
    static __attribute__((noinline, cold)) void NAME##_slow SIG {                                                     \
        if (ppc_mtx_mode != 1) {                                                                                      \
            OLD;                                                                                                      \
            return;                                                                                                   \
        }                                                                                                             \
        mtx_chk_t c_;                                                                                                 \
        mtx_chk_begin(&c_, (K), (OUT), (N));                                                                          \
        mtx_chk_fast(&c_, (TRY));                                                                                     \
        OLD;                                                                                                          \
        mtx_chk_end(&c_);                                                                                             \
    }                                                                                                                 \
    PPC_INLINE void NAME SIG {                                                                                        \
        const int mode_ = ppc_mtx_mode;                                                                               \
        if (MTX_LIKELY(mode_ == 0)) {                                                                                 \
            if (MTX_LIKELY(FAST))                                                                                     \
                return;                                                                                               \
            ELSE;                                                                                                     \
            return;                                                                                                   \
        }                                                                                                             \
        if (mode_ == 2) {                                                                                             \
            OLD;                                                                                                      \
            return;                                                                                                   \
        }                                                                                                             \
        NAME##_slow ARGS;                                                                                             \
    }
#else
#define MTX_OLD PPC_INLINE
#define MTX_PATH(NAME, SIG, ARGS, K, OUT, N, FAST, OLD)                                                               \
    PPC_INLINE void NAME SIG { OLD; }
#define MTX_PATH2(NAME, SIG, ARGS, K, OUT, N, FAST, ELSE, TRY, OLD) MTX_PATH(NAME, SIG, ARGS, K, OUT, N, FAST, OLD)
#endif
/* the check's groups (ppc_mtx.h PPC_MTX_GROUP_NAMES, in this order) */
enum { K_XFORM, K_FRAME, K_TRANS, K_ROT, K_MULT, K_SET, K_SCALE, K_INV, K_COPY, K_COPY9, K_QUAT, K_UNIT, K_N };
_Static_assert(K_N == PPC_MTX_GROUPS, "ppc_mtx.h: PPC_MTX_GROUPS");

MTX_OLD void set12_old(float *m, float m0, float m1, float m2, float m3, float m4, float m5, float m6, float m7,
                       float m8, float m9, float m10, float m11) {
    ppc_psq_st(&m[0], m0); ppc_psq_st(&m[1], m1); ppc_psq_st(&m[2], m2); ppc_psq_st(&m[3], m3);
    ppc_psq_st(&m[4], m4); ppc_psq_st(&m[5], m5); ppc_psq_st(&m[6], m6); ppc_psq_st(&m[7], m7);
    ppc_psq_st(&m[8], m8); ppc_psq_st(&m[9], m9); ppc_psq_st(&m[10], m10); ppc_psq_st(&m[11], m11);
}
#if MTX_FAST
/* (the same twelve values through ppc_canon, a row a store) */
PPC_INLINE int set12_fast(float *m, float m0, float m1, float m2, float m3, float m4, float m5, float m6, float m7,
                          float m8, float m9, float m10, float m11) {
    const vf r0 = v_canon(_mm_setr_ps(m0, m1, m2, m3)), r1 = v_canon(_mm_setr_ps(m4, m5, m6, m7)),
             r2 = v_canon(_mm_setr_ps(m8, m9, m10, m11));
    v_strow(&m[0], r0);
    v_strow(&m[4], r1);
    v_strow(&m[8], r2);
    return 1;
}
#endif
MTX_PATH(set12, (float *m, float m0, float m1, float m2, float m3, float m4, float m5, float m6, float m7, float m8,
                 float m9, float m10, float m11),
         (m, m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11), K_SET, m, 48,
         set12_fast(m, m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11),
         set12_old(m, m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11))
PPC_INLINE void identity(float *m) {
    float a0 = PAIR_A0, a1 = PAIR_A1, b0 = PAIR_B0, b1 = PAIR_B1;
    set12(m, b0, b1, 0.0f, 0.0f, a0, a1, 0.0f, 0.0f, 0.0f, 0.0f, b0, b1);
}
/* 0x8006D758: mtxA = identity */
void ppc_mtx_lbl_8006D758(void) { identity(A); }
/* 0x8006D784: m = identity */
void ppc_mtx_lbl_8006D784(float *m) { identity(m); }
/* 0x8006D7B0: mtxA's 3x3 part = identity (the fourth column stays) */
void ppc_mtx_lbl_8006D7B0(void) {
    float a0 = PAIR_A0, a1 = PAIR_A1, b0 = PAIR_B0, b1 = PAIR_B1;
    float *m = A;
    ST(&m[0], b0); ST(&m[1], b1); ST(&m[2], 0.0f);
    ST(&m[4], a0); ST(&m[5], a1); ST(&m[6], 0.0f);
    ST(&m[8], 0.0f); ST(&m[9], 0.0f); ST(&m[10], b0);
}
/* 0x8006D800: mtxA = a translation */
PPC_INLINE void set_translate(float x, float y, float z) {
    float zero = LC_ZERO, one = LC_ONE;
    float a0 = PAIR_A0, a1 = PAIR_A1, b0 = PAIR_B0, b1 = PAIR_B1;
    set12(A, b0, b1, zero, x, a0, a1, zero, y, zero, zero, one, z);
}
/* 0x8006D7DC */
void ppc_mtx_lbl_8006D7DC(const float *v) { set_translate(LD(&v[0]), LD(&v[1]), LD(&v[2])); }
/* 0x8006D7F4 */
void ppc_mtx_lbl_8006D7F4(float x, float y, float z) { set_translate(x, y, z); }
/* 0x8006D86C: mtxA = a scale */
PPC_INLINE void set_scale(float x, float y, float z) {
    float zero = LC_ZERO;
    set12(A, x, zero, zero, zero, zero, y, zero, zero, zero, zero, z, zero);
}
/* 0x8006D848 */
void ppc_mtx_lbl_8006D848(float s) { set_scale(s, s, s); }
/* 0x8006D860 */
void ppc_mtx_lbl_8006D860(float x, float y, float z) { set_scale(x, y, z); }

/* 0x8006D89C: mtxA = a rotation about X, from the sine and cosine */
void ppc_mtx_lbl_8006D89C(float sin, float cos) {
    float b0 = PAIR_B0, b1 = PAIR_B1;
    set12(A, b0, b1, b1, b1, b1, cos, ppc_fneg(sin), b1, b1, sin, cos, b1);
}
/* 0x8006D890: the same from an angle */
void ppc_mtx_lbl_8006D890(int32_t angle) {
    ppc_sincos_t r = sincos((uint32_t)angle);
    ppc_mtx_lbl_8006D89C(r.sin, r.cos);
}
/* 0x8006D8E4: about Y */
void ppc_mtx_lbl_8006D8E4(float sin, float cos) {
    float a0 = PAIR_A0, a1 = PAIR_A1;
    set12(A, cos, a0, sin, a0, a0, a1, a0, a0, ppc_fneg(sin), a0, cos, a0);
}
/* 0x8006D8D8 */
void ppc_mtx_lbl_8006D8D8(int32_t angle) {
    ppc_sincos_t r = sincos((uint32_t)angle);
    ppc_mtx_lbl_8006D8E4(r.sin, r.cos);
}
/* 0x8006D91C: about Z */
void ppc_mtx_lbl_8006D91C(int32_t angle) {
    ppc_sincos_t r = sincos((uint32_t)angle);
    float b0 = PAIR_B0, b1 = PAIR_B1;
    set12(A, r.cos, ppc_fneg(r.sin), b1, b1, r.sin, r.cos, b1, b1, b1, b1, b0, b1);
}
/* 0x8006D95C: mtxA's 3x3 part = a rotation about Y (the fourth column stays) */
void ppc_mtx_lbl_8006D95C(int32_t angle) {
    ppc_sincos_t r = sincos((uint32_t)angle);
    float a0 = PAIR_A0, a1 = PAIR_A1;
    float *m = A;
    ST(&m[0], r.cos); ST(&m[1], a0); ST(&m[2], r.sin);
    ST(&m[4], a0); ST(&m[5], a1); ST(&m[6], a0);
    ST(&m[8], ppc_canon(ppc_fneg(r.sin))); ST(&m[9], a0); ST(&m[10], r.cos);
}
/* 0x8006D998: mtxA's 3x3 part = a rotation about Z */
void ppc_mtx_lbl_8006D998(int32_t angle) {
    ppc_sincos_t r = sincos((uint32_t)angle);
    float b0 = PAIR_B0, b1 = PAIR_B1;
    float *m = A;
    ST(&m[4], r.sin); ST(&m[5], r.cos);
    ST(&m[0], r.cos); ST(&m[1], ppc_canon(ppc_fneg(r.sin)));
    ST(&m[2], b1); ST(&m[6], b1);
    ST(&m[8], b1); ST(&m[9], b1); ST(&m[10], b0);
}

#if MTX_FAST
/* 0x8006E204 / 0x8006E0F0 / 0x8006D9F8 on a matrix's rows r0..r2 and v = (x, y, z, .): t's lanes 0..2 = for each row
 * fadds(fmadds(m2, z, fmuls(m0, x)), fmadds(m3, w, fmuls(m1, y))); 1 when the three are plain (lane 3 is a mix of row
 * 2's words: never read). fix 0 (the first try: no call, so no frame): 0 too when a fused lane is a slow one; fix 1
 * (the second try, `X_fix`): such a lane is made in place by the slow sequence. A translation that cancels (mtxA's
 * fourth column plus the opposite vector: an exact zero from factors that are not zero) is such a lane, and common. */
PPC_INLINE int v_xform(vf r0, vf r1, vf r2, vf v, float w, vf *t, int fix) {
    const vf lo = _mm_unpacklo_ps(r0, r1), hi = _mm_unpackhi_ps(r0, r1);   /* m0 m4 m1 m5; m2 m6 m3 m7 */
    const vf c0 = _mm_movelh_ps(lo, r2);                                   /* m0 m4 m8 */
    const vf c1 = _mm_shuffle_ps(lo, r2, _MM_SHUFFLE(1, 1, 3, 2));         /* m1 m5 m9 */
    const vf c2 = _mm_shuffle_ps(hi, r2, _MM_SHUFFLE(2, 2, 1, 0));         /* m2 m6 m10 */
    const vf c3 = _mm_shuffle_ps(hi, r2, _MM_SHUFFLE(3, 3, 3, 2));         /* m3 m7 m11 */
    const vf x = _mm_shuffle_ps(v, v, 0x00), y = _mm_shuffle_ps(v, v, 0x55), z = _mm_shuffle_ps(v, v, 0xAA);
    const vf ww = _mm_set1_ps(w);
    const vf q0 = _mm_mul_ps(c0, x), q1 = _mm_mul_ps(c1, y);
    vf p0 = _mm_fmadd_ps(c2, z, q0), p1 = _mm_fmadd_ps(c3, ww, q1);
    const vi s0 = v_fma_slow(p0, v_nz(c2), v_nz(z)), s1 = v_fma_slow(p1, v_nz(c3), v_nz(ww));
    if (!fix) {
        *t = _mm_add_ps(p0, p1);
        return v_all(_mm_andnot_si128(_mm_or_si128(s0, s1), v_plain(*t)), 7);
    }
    p0 = v_fma_fix(p0, c2, z, q0, V_MASK(s0) & 7);
    p1 = v_fma_fix(p1, c3, ww, q1, V_MASK(s1) & 7);
    *t = _mm_add_ps(p0, p1);
    return v_all(v_plain(*t), 7);
}
#endif

/* 0x8006D9F8: mtxA = mtxB * translation(x, y, z); w multiplies mtxB's fourth column */
MTX_OLD void b_translate_old(float x, float y, float z, float w) {
    float *a = A;
    const float *b = B;
    float out[12];
    for (int r = 0; r < 3; r++) {
        float b0 = LD(&b[4 * r]), b1 = LD(&b[4 * r + 1]), b2 = LD(&b[4 * r + 2]), b3 = LD(&b[4 * r + 3]);
        float p0 = ppc_fmadds(b2, z, ppc_fmuls(b0, x));
        float p1 = ppc_fmadds(b3, w, ppc_fmuls(b1, y));
        out[4 * r] = b0; out[4 * r + 1] = b1; out[4 * r + 2] = b2;
        out[4 * r + 3] = ppc_fadds(p0, p1);
    }
    for (int i = 0; i < 12; i++)
        ppc_psq_st(&a[i], out[i]);
}
#if MTX_FAST
PPC_INLINE int b_translate_fast(vf v, float w, int fix) {
    const float *b = B;
    float *a = A;
    const vf r0 = v_ldrow(b), r1 = v_ldrow(b + 4), r2 = v_ldrow(b + 8);
    vf t;
    if (!v_xform(r0, r1, r2, v, w, &t, fix))
        return 0;
    /* (mtxB's words through a register, the new fourth column plain) */
    v_strow(a, v_canon(_mm_insert_ps(r0, t, 0x30)));
    v_strow(a + 4, v_canon(_mm_insert_ps(r1, t, 0x70)));
    v_strow(a + 8, v_canon(_mm_insert_ps(r2, t, 0xB0)));
    return 1;
}
static __attribute__((noinline)) void b_translate_fix(float x, float y, float z, float w) {
    if (!b_translate_fast(_mm_setr_ps(x, y, z, 0.0f), w, 1))
        b_translate_old(x, y, z, w);
}
#endif
MTX_PATH2(b_translate, (float x, float y, float z, float w), (x, y, z, w), K_TRANS, A, 48,
          b_translate_fast(_mm_setr_ps(x, y, z, 0.0f), w, 0), b_translate_fix(x, y, z, w),
          b_translate_fast(_mm_setr_ps(x, y, z, 0.0f), w, 1), b_translate_old(x, y, z, w))
/* 0x8006D9D8 */
void ppc_mtx_lbl_8006D9D8(const float *v) { b_translate(LD(&v[0]), LD(&v[1]), LD(&v[2]), 1.0f); }
/* 0x8006D9E8 */
void ppc_mtx_lbl_8006D9E8(float x, float y, float z) { b_translate(x, y, z, LC_ONE); }

/* 0x8006DA50: each column of mtxA's 3x3 part scaled to unit length (no class test: a zero column gives NaNs) */
MTX_OLD void unit_columns_old(void) {
    float *m = A;
    float half = LC_HALF;
    float m00 = LD(&m[0]), m01 = LD(&m[1]), m02 = LD(&m[2]), m10 = LD(&m[4]), m11 = LD(&m[5]), m12 = LD(&m[6]),
          m20 = LD(&m[8]), m21 = LD(&m[9]), m22 = LD(&m[10]);
    float c0 = ppc_fmadds(m20, m20, ppc_fmadds(m10, m10, ppc_fmuls(m00, m00)));
    float c1 = ppc_fmadds(m21, m21, ppc_fmadds(m11, m11, ppc_fmuls(m01, m01)));
    float c2 = ppc_fmadds(m22, m22, ppc_fmadds(m12, m12, ppc_fmuls(m02, m02)));
    float y0 = rsqrt_newton((double)ppc_canon(c0), half);
    float y1 = rsqrt_newton((double)ppc_canon(c1), half);
    ppc_psq_st(&m[0], ppc_fmuls(m00, y0)); ppc_psq_st(&m[1], ppc_fmuls(m01, y1));
    ppc_psq_st(&m[4], ppc_fmuls(m10, y0)); ppc_psq_st(&m[5], ppc_fmuls(m11, y1));
    ppc_psq_st(&m[8], ppc_fmuls(m20, y0)); ppc_psq_st(&m[9], ppc_fmuls(m21, y1));
    float y2 = rsqrt_newton((double)ppc_canon(c2), half);
    ST(&m[2], ppc_fmuls(m02, y2));
    ST(&m[6], ppc_fmuls(m12, y2));
    ST(&m[10], ppc_fmuls(m22, y2));
}
#if MTX_FAST
/* (the old code's own scalar arithmetic; only the nine stores are three rows: the first two columns through a
 * register, the third's and the fourth's bits as they are. Stores only when the nine are plain: a NaN, which this
 * entry makes of a zero column, is the old code's) */
PPC_INLINE int unit_columns_fast(void) {
    float *m = A;
    float half = LC_HALF;
    const vf r0 = v_ldrow(m), r1 = v_ldrow(m + 4), r2 = v_ldrow(m + 8);
    float m00 = LD(&m[0]), m01 = LD(&m[1]), m02 = LD(&m[2]), m10 = LD(&m[4]), m11 = LD(&m[5]), m12 = LD(&m[6]),
          m20 = LD(&m[8]), m21 = LD(&m[9]), m22 = LD(&m[10]);
    float c0 = ppc_fmadds(m20, m20, ppc_fmadds(m10, m10, ppc_fmuls(m00, m00)));
    float c1 = ppc_fmadds(m21, m21, ppc_fmadds(m11, m11, ppc_fmuls(m01, m01)));
    float c2 = ppc_fmadds(m22, m22, ppc_fmadds(m12, m12, ppc_fmuls(m02, m02)));
    float y0 = rsqrt_newton((double)ppc_canon(c0), half);
    float y1 = rsqrt_newton((double)ppc_canon(c1), half);
    float y2 = rsqrt_newton((double)ppc_canon(c2), half);
    const vf n0 = _mm_setr_ps(ppc_fmuls(m00, y0), ppc_fmuls(m01, y1), ppc_fmuls(m02, y2), 0.0f);
    const vf n1 = _mm_setr_ps(ppc_fmuls(m10, y0), ppc_fmuls(m11, y1), ppc_fmuls(m12, y2), 0.0f);
    const vf n2 = _mm_setr_ps(ppc_fmuls(m20, y0), ppc_fmuls(m21, y1), ppc_fmuls(m22, y2), 0.0f);
    if (!v_all(_mm_and_si128(_mm_and_si128(v_plain(n0), v_plain(n1)), v_plain(n2)), 7))
        return 0;
    v_strow(m, _mm_blend_ps(r0, n0, 7));
    v_strow(m + 4, _mm_blend_ps(r1, n1, 7));
    v_strow(m + 8, _mm_blend_ps(r2, n2, 7));
    return 1;
}
#endif
MTX_PATH(unit_columns, (void), (), K_UNIT, A, 48, unit_columns_fast(), unit_columns_old())
void ppc_mtx_lbl_8006DA50(void) { unit_columns(); }

/* ---- copies and the matrix stack: every float goes through a register (ppc_canon) ---- */
/* Four words at once, as ppc_canon_bits each: memory's big-endian words to host order, a denormal (under NI) its
 * signed zero, a signalling NaN quieted, and back. Lane by lane the same bits as the scalar path. */
typedef uint32_t ppc_v4u __attribute__((vector_size(16)));
typedef uint8_t ppc_v16b __attribute__((vector_size(16)));
PPC_INLINE ppc_v4u canon4_be(ppc_v4u be) {
    ppc_v16b x = (ppc_v16b)be;
    const ppc_v4u h = (ppc_v4u)__builtin_shufflevector(x, x, 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
    const ppc_v4u e = h & 0x7F800000u, m = h & 0x007FFFFFu;
    ppc_v4u r = h;
    if (PPC_NI) {
        const ppc_v4u tiny = (ppc_v4u)(e == 0u);
        r = (r & ~tiny) | (h & 0x80000000u & tiny);
    }
    const ppc_v4u nan = (ppc_v4u)(e == 0x7F800000u) & (ppc_v4u)(m != 0u);
    r |= nan & 0x00400000u;
    x = (ppc_v16b)r;
    return (ppc_v4u)__builtin_shufflevector(x, x, 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
}
/* 12 floats from src to dst through registers: all read, then all written (src and dst may overlap). Where both
 * places are whole words the record serves inline (sim_mem.h sim_lc_span; in no batch: always), three 16-byte moves;
 * else a word at a time, the record's own order. The same bits and the same record either way. */
#if defined(SIM_LC_TRACKED)
/* A copy of whole words within the batch's scratch, made by the record so that it knows where each moved word's value
 * came from (ppc_mem.c; app_partial.cpp LaneMove): n words, word i idx[i] words past dst and src, canonicalised as
 * ppc_canon_bits when bit i of canon is set; all read, then all written. 1: done; 0: not both in the batch's scratch
 * (or no batch), the caller copies as it always does. (Declared here: only this unit moves.) */
int sim_lc_move(void *dst, const void *src, const uint8_t *idx, unsigned n, uint32_t canon);
static const uint8_t MOVE12[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const uint8_t MOVE9[9] = {0, 1, 2, 4, 5, 6, 8, 9, 10};
#define MOVE9_CANON 0xDBu /* the first two columns canonicalised, the third's bits untouched (lfs / stfs) */
#endif
MTX_OLD void copy12_old(float *dst, const float *src) {
    /* (in a batch: every source word already the job's own and every destination word touched, the record served
     * inline, three moves; else, within the scratch, the record's move, which keeps where a start value went) */
    const uint8_t *s = (const uint8_t *)sim_lc_span(src, 48, 0);
    void *d = s ? sim_lc_span(dst, 48, 1) : 0;
    if (SIM_MEMORY_BIG_ENDIAN && s && d) {
        ppc_v4u v[3];
        __builtin_memcpy(v, s, 48);
        v[0] = canon4_be(v[0]), v[1] = canon4_be(v[1]), v[2] = canon4_be(v[2]);
        __builtin_memcpy(d, v, 48);
        return;
    }
#if defined(SIM_LC_TRACKED)
    if (sim_lc_from && sim_lc_move(dst, src, MOVE12, 12, 0xFFFu))
        return;
#endif
    /* (the reads at once when the record serves them, the writes through it: a push onto words not yet touched) */
    float t[12];
    if (s)
        for (int i = 0; i < 12; i++)
            t[i] = ppc_canon(raw_ldf(s, (unsigned)i));
    else
        for (int i = 0; i < 12; i++)
            t[i] = ppc_canon(LD(&src[i]));
    for (int i = 0; i < 12; i++)
        ST(&dst[i], t[i]);
}
#if MTX_FAST
/* (the three moves with the words canonicalised as they lie: no byte swaps) */
PPC_INLINE int copy12_fast(float *dst, const float *src) {
    const vi v0 = _mm_loadu_si128((const __m128i *)(const void *)src), v1 = _mm_loadu_si128((const __m128i *)(const void *)(src + 4)),
             v2 = _mm_loadu_si128((const __m128i *)(const void *)(src + 8));
    _mm_storeu_si128((__m128i *)(void *)dst, v_canon_be(v0));
    _mm_storeu_si128((__m128i *)(void *)(dst + 4), v_canon_be(v1));
    _mm_storeu_si128((__m128i *)(void *)(dst + 8), v_canon_be(v2));
    return 1;
}
#endif
MTX_PATH(copy12, (float *dst, const float *src), (dst, src), K_COPY, dst, 48, copy12_fast(dst, src), copy12_old(dst, src))
/* the 3x3 part: two columns as pairs, the third with lfs / stfs (its bits untouched) */
MTX_OLD void copy9(float *dst, const float *src) {
#if defined(SIM_LC_TRACKED)
    if (sim_lc_from && sim_lc_move(dst, src, MOVE9, 9, MOVE9_CANON))
        return;
#endif
    float t[9], a[11];
    RD3X3(src, a);
    for (int r = 0; r < 3; r++) {
        t[3 * r] = ppc_canon(a[4 * r]);
        t[3 * r + 1] = ppc_canon(a[4 * r + 1]);
        t[3 * r + 2] = a[4 * r + 2];
    }
    for (int r = 0; r < 3; r++) {
        ST(&dst[4 * r], t[3 * r]);
        ST(&dst[4 * r + 1], t[3 * r + 1]);
        ST(&dst[4 * r + 2], t[3 * r + 2]);
    }
}
#if MTX_FAST
/* mtxA's 3x3 part = src's: src's words 0..10 read (never its word 11), mtxA's rows written whole, their fourth words
 * with the bits they had */
PPC_INLINE int copy9_to_a_fast(const float *src) {
    float *m = A;
    const vf s0 = v_ldrow(src), s1 = v_ldrow(src + 4), s2 = v_ld3(src + 8);
    const vf a0 = v_ldrow(m), a1 = v_ldrow(m + 4), a2 = v_ldrow(m + 8);
    v_strow(m, _mm_blend_ps(_mm_blend_ps(s0, v_canon(s0), 3), a0, 8));
    v_strow(m + 4, _mm_blend_ps(_mm_blend_ps(s1, v_canon(s1), 3), a1, 8));
    v_strow(m + 8, _mm_blend_ps(_mm_blend_ps(s2, v_canon(s2), 3), a2, 8));
    return 1;
}
#endif
MTX_PATH(copy9_to_a, (const float *src), (src), K_COPY9, A, 48, copy9_to_a_fast(src), copy9(A, src))
/* 0x8006DAEC: push mtxA */
MTX_OLD void push_any(void) {
    uint32_t sp = sim_ld32(&LC->mtx_sp) - 0x30u;
    copy12((float *)PPC_AT(sp), A);
    sim_st32(&LC->mtx_sp, sp);
}
/* 0x8006DB30: pop to mtxA */
MTX_OLD void pop_any(void) {
    uint32_t sp = sim_ld32(&LC->mtx_sp);
    copy12(A, (const float *)PPC_AT(sp));
    sim_st32(&LC->mtx_sp, sp + 0x30u);
}
#if MTX_FAST
/* (the same two, the default mode's copy inline and the other modes' a call that is the entry's last act: copy12's
 * own test would put a call before the stack pointer's store, and with it saved registers on every push and pop) */
void ppc_mtx_lbl_8006DAEC(void) {
    if (MTX_LIKELY(ppc_mtx_mode == 0)) {
        uint32_t sp = sim_ld32(&LC->mtx_sp) - 0x30u;
        copy12_fast((float *)PPC_AT(sp), A);
        sim_st32(&LC->mtx_sp, sp);
        return;
    }
    push_any();
}
void ppc_mtx_lbl_8006DB30(void) {
    if (MTX_LIKELY(ppc_mtx_mode == 0)) {
        uint32_t sp = sim_ld32(&LC->mtx_sp);
        copy12_fast(A, (const float *)PPC_AT(sp));
        sim_st32(&LC->mtx_sp, sp + 0x30u);
        return;
    }
    pop_any();
}
#else
void ppc_mtx_lbl_8006DAEC(void) { push_any(); }
void ppc_mtx_lbl_8006DB30(void) { pop_any(); }
#endif
/* 0x8006DB74: m = mtxA */
void ppc_mtx_lbl_8006DB74(float *m) { copy12(m, A); }
/* 0x8006DBAC: mtxA = m */
void ppc_mtx_lbl_8006DBAC(const float *m) { copy12(A, m); }
/* 0x8006DBE4: mtxA = the stack's top (no pop) */
void ppc_mtx_lbl_8006DBE4(void) { copy12(A, (const float *)PPC_AT(sim_ld32(&LC->mtx_sp))); }
/* 0x8006DC20: drop the stack's top */
void ppc_mtx_lbl_8006DC20(void) { sim_st32(&LC->mtx_sp, sim_ld32(&LC->mtx_sp) + 0x30u); }
/* 0x8006DC34: m's 3x3 part = mtxA's */
void ppc_mtx_lbl_8006DC34(float *m) { copy9(m, A); }
/* 0x8006DC6C: mtxA's 3x3 part = m's */
void ppc_mtx_lbl_8006DC6C(const float *m) { copy9_to_a(m); }
/* 0x8006DCA4: mtxA = mtxB */
void ppc_mtx_lbl_8006DCA4(void) { copy12(A, B); }
/* 0x8006DCDC: mtxB = mtxA */
void ppc_mtx_lbl_8006DCDC(void) { copy12(B, A); }
/* 0x8006DD14: dst = src */
void ppc_mtx_lbl_8006DD14(const float *src, float *dst) { copy12(dst, src); }
/* 0x8006DD48: dst's 3x3 part = src's */
void ppc_mtx_lbl_8006DD48(const float *src, float *dst) { copy9(dst, src); }

/* 0x8006DD7C: mtxA = its inverse (cofactors over the determinant of the 3x3 part) */
void ppc_mtx_lbl_8006DD7C(void) {
    float *m = A;
    float a[12];
    RD12(m, a);
    float m00 = a[0], m01 = a[1], m02 = a[2], m03 = a[3], m10 = a[4], m11 = a[5], m12 = a[6], m13 = a[7], m20 = a[8],
          m21 = a[9], m22 = a[10], m23 = a[11];
    float c13 = ppc_fmsubs(m11, m22, ppc_fmuls(m21, m12));
    float c14 = ppc_fmsubs(m21, m02, ppc_fmuls(m01, m22));
    float c15 = ppc_fmsubs(m01, m12, ppc_fmuls(m11, m02));
    float c17 = ppc_fmsubs(m12, m20, ppc_fmuls(m22, m10));
    float c18 = ppc_fmsubs(m22, m00, ppc_fmuls(m02, m20));
    float c19 = ppc_fmsubs(m02, m10, ppc_fmuls(m12, m00));
    float c21 = ppc_fmsubs(m10, m21, ppc_fmuls(m20, m11));
    float c22 = ppc_fmsubs(m20, m01, ppc_fmuls(m00, m21));
    float c23 = ppc_fmsubs(m00, m11, ppc_fmuls(m10, m01));
    float det = ppc_fmadds(m20, c15, ppc_fmadds(m10, c14, ppc_fmuls(m00, c13)));
    float t16 = ppc_fmadds(m13, c14, ppc_fmuls(m03, c13));
    float t20 = ppc_fmadds(m13, c18, ppc_fmuls(m03, c17));
    float t24 = ppc_fmadds(m13, c22, ppc_fmuls(m03, c21));
    float inv = ppc_fdivs(LC_ONE, det);
    t16 = ppc_fnmadds(m23, c15, t16);
    t20 = ppc_fnmadds(m23, c19, t20);
    t24 = ppc_fnmadds(m23, c23, t24);
    ST(&m[0], ppc_fmuls(c13, inv)); ST(&m[1], ppc_fmuls(c14, inv)); ST(&m[2], ppc_fmuls(c15, inv));
    ST(&m[3], ppc_fmuls(t16, inv)); ST(&m[4], ppc_fmuls(c17, inv)); ST(&m[5], ppc_fmuls(c18, inv));
    ST(&m[6], ppc_fmuls(c19, inv)); ST(&m[7], ppc_fmuls(t20, inv)); ST(&m[8], ppc_fmuls(c21, inv));
    ST(&m[9], ppc_fmuls(c22, inv)); ST(&m[10], ppc_fmuls(c23, inv)); ST(&m[11], ppc_fmuls(t24, inv));
}

/* 0x8006DF44: mtxA = its inverse as a rigid transform (the 3x3 part transposed; the diagonal is not rewritten) */
MTX_OLD void rigid_inverse_old(void) {
    float *m = A;
    float a[12];
    RD12(m, a);
    float m00 = a[0], m01 = a[1], m02 = a[2], m03 = a[3], m10 = a[4], m11 = a[5], m12 = a[6], m13 = a[7], m20 = a[8],
          m21 = a[9], m22 = a[10], m23 = a[11];
    float t0 = ppc_fnmadds(m23, m20, ppc_fmadds(m13, m10, ppc_fmuls(m03, m00)));
    float t1 = ppc_fnmadds(m23, m21, ppc_fmadds(m13, m11, ppc_fmuls(m03, m01)));
    float t2 = ppc_fnmadds(m23, m22, ppc_fmadds(m13, m12, ppc_fmuls(m03, m02)));
    ST(&m[4], m01);
    ST(&m[8], m02);
    ST(&m[9], m12);
    ST(&m[1], m10);
    ST(&m[2], m20);
    ST(&m[6], m21);
    ST(&m[3], t0);
    ST(&m[7], t1);
    ST(&m[11], t2);
}
#if MTX_FAST
PPC_INLINE int rigid_inverse_fast(void) {
    float *m = A;
    const vf r0 = v_ldrow(m), r1 = v_ldrow(m + 4), r2 = v_ldrow(m + 8);
    const vf s0 = _mm_shuffle_ps(r0, r0, 0xFF), s1 = _mm_shuffle_ps(r1, r1, 0xFF), s2 = _mm_shuffle_ps(r2, r2, 0xFF);
    const vf a1 = _mm_fmadd_ps(s1, r1, _mm_mul_ps(s0, r0));
    const vf a2 = _mm_fmadd_ps(s2, r2, a1);
    const vf t = v_neg(a2);   /* fnmadds: the finished result negated */
    const vi bad = _mm_or_si128(v_fma_slow(a1, v_nz(s1), v_nz(r1)), v_fma_slow(a2, v_nz(s2), v_nz(r2)));
    if (!v_all(_mm_andnot_si128(bad, v_plain(t)), 7))
        return 0;
    const vf lo = _mm_unpacklo_ps(r0, r1), hi = _mm_unpackhi_ps(r0, r1);
    const vf c0 = _mm_movelh_ps(lo, r2);                             /* m00 m10 m20 */
    const vf c1 = _mm_shuffle_ps(lo, r2, _MM_SHUFFLE(1, 1, 3, 2));   /* m01 m11 m21 */
    const vf c2 = _mm_shuffle_ps(hi, r2, _MM_SHUFFLE(2, 2, 1, 0));   /* m02 m12 m22 */
    v_strow(m, _mm_insert_ps(c0, t, 0x30));
    v_strow(m + 4, _mm_insert_ps(c1, t, 0x70));
    v_strow(m + 8, _mm_insert_ps(c2, t, 0xB0));
    return 1;
}
#endif
MTX_PATH(rigid_inverse, (void), (), K_INV, A, 48, rigid_inverse_fast(), rigid_inverse_old())
void ppc_mtx_lbl_8006DF44(void) { rigid_inverse(); }

/* 0x8006E000: dst = l * r (3x4 affine product); every load before the first store */
MTX_OLD void mult_old(const float *l, const float *r, float *dst) {
    float out[12];
    float a0 = PAIR_A0, a1 = PAIR_A1;
    float rm[12], lm[12];
    RD12(r, rm);
    RD12(l, lm);
    float r00 = rm[0], r01 = rm[1], r02 = rm[2], r03 = rm[3], r10 = rm[4], r11 = rm[5], r12 = rm[6], r13 = rm[7],
          r20 = rm[8], r21 = rm[9], r22 = rm[10], r23 = rm[11];
    for (int i = 0; i < 3; i++) {
        float l0 = lm[4 * i], l1 = lm[4 * i + 1], l2 = lm[4 * i + 2], l3 = lm[4 * i + 3];
        out[4 * i] = ppc_fmadds(r20, l2, ppc_fmadds(r10, l1, ppc_fmuls(r00, l0)));
        out[4 * i + 1] = ppc_fmadds(r21, l2, ppc_fmadds(r11, l1, ppc_fmuls(r01, l0)));
        float p2 = ppc_fmadds(r22, l2, ppc_fmadds(r12, l1, ppc_fmuls(r02, l0)));
        float p3 = ppc_fmadds(r23, l2, ppc_fmadds(r13, l1, ppc_fmuls(r03, l0)));
        out[4 * i + 2] = ppc_fmadds(a0, l2, p2);
        out[4 * i + 3] = ppc_fmadds(a1, l3, p3);
    }
    for (int i = 0; i < 12; i++)
        ppc_psq_st(&dst[i], out[i]);
}
#if MTX_FAST
PPC_INLINE int mult_fast(const float *l, const float *r, float *dst) {
    const float a0 = PAIR_A0, a1 = PAIR_A1;
    const vf r0 = v_ldrow(r), r1 = v_ldrow(r + 4), r2 = v_ldrow(r + 8);
    const vf lr[3] = {v_ldrow(l), v_ldrow(l + 4), v_ldrow(l + 8)};
    const vf av = _mm_setr_ps(0.0f, 0.0f, a0, a1);
    const vi nz1 = v_nz(r1), nz2 = v_nz(r2), nza = v_nz(av);
    vi ok = V_I(0xFFFFFFFFu);
    vf o[3];
    for (int i = 0; i < 3; i++) {
        const vf li = lr[i];
        const vf l0 = _mm_shuffle_ps(li, li, 0x00), l1 = _mm_shuffle_ps(li, li, 0x55), l2 = _mm_shuffle_ps(li, li, 0xAA);
        const vf p0 = _mm_mul_ps(r0, l0);
        const vf p1 = _mm_fmadd_ps(r1, l1, p0);
        const vf p2 = _mm_fmadd_ps(r2, l2, p1);
        const vf fin = _mm_fmadd_ps(av, li, p2);                 /* lanes 2, 3: fmadds(a0, l2, p2), fmadds(a1, l3, p3) */
        o[i] = _mm_blend_ps(p2, fin, 0xC);
        const vi nzl = v_nz(li);
        const vi bad = _mm_or_si128(_mm_or_si128(v_fma_slow(p1, nz1, _mm_shuffle_epi32(nzl, 0x55)),
                                                 v_fma_slow(p2, nz2, _mm_shuffle_epi32(nzl, 0xAA))),
                                    v_fma_slow(fin, nza, nzl));
        ok = _mm_and_si128(ok, _mm_andnot_si128(bad, v_plain(o[i])));
    }
    if (!v_all(ok, 15))
        return 0;
    v_strow(dst, o[0]);
    v_strow(dst + 4, o[1]);
    v_strow(dst + 8, o[2]);
    return 1;
}
#endif
MTX_PATH(mult, (const float *l, const float *r, float *dst), (l, r, dst), K_MULT, dst, 48, mult_fast(l, r, dst),
         mult_old(l, r, dst))
/* 0x8006DFC4: mtxA = mtxA * m */
void ppc_mtx_lbl_8006DFC4(const float *m) { mult(A, m, A); }
/* 0x8006DFD8: mtxA = m * mtxA */
void ppc_mtx_lbl_8006DFD8(const float *m) { mult(m, A, A); }
/* 0x8006DFE8: mtxA = mtxB * m */
void ppc_mtx_lbl_8006DFE8(const float *m) { mult(B, m, A); }
/* 0x8006DFFC: dst = l * r */
void ppc_mtx_lbl_8006DFFC(const float *l, const float *r, float *dst) { mult(l, r, dst); }

/* 0x8006E0F0: mtxA = mtxA * translation(x, y, z): only its fourth column changes; w multiplies the old one */
MTX_OLD void translate_old(float x, float y, float z, float w) {
    float *m = A;
    float t[3], a[12];
    RD12(m, a);
    for (int r = 0; r < 3; r++) {
        float m0 = a[4 * r], m1 = a[4 * r + 1], m2 = a[4 * r + 2], m3 = a[4 * r + 3];
        float p0 = ppc_fmadds(m2, z, ppc_fmuls(m0, x));
        float p1 = ppc_fmadds(m3, w, ppc_fmuls(m1, y));
        t[r] = ppc_fadds(p0, p1);
    }
    ppc_psq_st(&m[3], t[0]);
    ppc_psq_st(&m[7], t[1]);
    ppc_psq_st(&m[11], t[2]);
}
#if MTX_FAST
PPC_INLINE int translate_fast(vf v, float w, int fix) {
    float *m = A;
    const vf r0 = v_ldrow(m), r1 = v_ldrow(m + 4), r2 = v_ldrow(m + 8);
    vf t;
    if (!v_xform(r0, r1, r2, v, w, &t, fix))
        return 0;
    v_strow(m, _mm_insert_ps(r0, t, 0x30));
    v_strow(m + 4, _mm_insert_ps(r1, t, 0x70));
    v_strow(m + 8, _mm_insert_ps(r2, t, 0xB0));
    return 1;
}
static __attribute__((noinline)) void translate_fix(float x, float y, float z, float w) {
    if (!translate_fast(_mm_setr_ps(x, y, z, 0.0f), w, 1))
        translate_old(x, y, z, w);
}
#endif
/* (by a vector in memory, by its negation, and by components) */
MTX_PATH2(translate_v, (const float *v, float w), (v, w), K_TRANS, A, 48, translate_fast(v_ld3(v), w, 0),
          translate_fix(LD(&v[0]), LD(&v[1]), LD(&v[2]), w), translate_fast(v_ld3(v), w, 1),
          translate_old(LD(&v[0]), LD(&v[1]), LD(&v[2]), w))
MTX_PATH2(translate_nv, (const float *v, float w), (v, w), K_TRANS, A, 48, translate_fast(v_neg(v_ld3(v)), w, 0),
          translate_fix(ppc_fneg(LD(&v[0])), ppc_fneg(LD(&v[1])), ppc_fneg(LD(&v[2])), w),
          translate_fast(v_neg(v_ld3(v)), w, 1),
          translate_old(ppc_fneg(LD(&v[0])), ppc_fneg(LD(&v[1])), ppc_fneg(LD(&v[2])), w))
MTX_PATH2(translate, (float x, float y, float z, float w), (x, y, z, w), K_TRANS, A, 48,
          translate_fast(_mm_setr_ps(x, y, z, 0.0f), w, 0), translate_fix(x, y, z, w),
          translate_fast(_mm_setr_ps(x, y, z, 0.0f), w, 1), translate_old(x, y, z, w))
/* 0x8006E0A4 */
void ppc_mtx_lbl_8006E0A4(const float *v) { translate_v(v, 1.0f); }
/* 0x8006E0B4 */
void ppc_mtx_lbl_8006E0B4(float x, float y, float z) { translate(x, y, z, LC_ONE); }
/* 0x8006E0C8: by -v */
void ppc_mtx_lbl_8006E0C8(const float *v) { translate_nv(v, LC_ONE); }
/* 0x8006E0D8: by -(x, y, z) */
void ppc_mtx_lbl_8006E0D8(float x, float y, float z) { translate(ppc_fneg(x), ppc_fneg(y), ppc_fneg(z), LC_ONE); }

/* 0x8006E164: the columns of mtxA's 3x3 part scaled */
MTX_OLD void scale_old(float x, float y, float z) {
    float *m = A;
    float a[11];
    RD3X3(m, a);
    float m00 = a[0], m01 = a[1], m02 = a[2], m10 = a[4], m11 = a[5], m12 = a[6], m20 = a[8], m21 = a[9], m22 = a[10];
    ppc_psq_st(&m[0], ppc_fmuls(m00, x)); ppc_psq_st(&m[1], ppc_fmuls(m01, y)); ST(&m[2], ppc_fmuls(m02, z));
    ppc_psq_st(&m[4], ppc_fmuls(m10, x)); ppc_psq_st(&m[5], ppc_fmuls(m11, y)); ST(&m[6], ppc_fmuls(m12, z));
    ppc_psq_st(&m[8], ppc_fmuls(m20, x)); ppc_psq_st(&m[9], ppc_fmuls(m21, y)); ST(&m[10], ppc_fmuls(m22, z));
}
#if MTX_FAST
PPC_INLINE int scale_fast(vf k) {
    float *m = A;
    const vf r0 = v_ldrow(m), r1 = v_ldrow(m + 4), r2 = v_ldrow(m + 8);
    const vf n0 = _mm_mul_ps(r0, k), n1 = _mm_mul_ps(r1, k), n2 = _mm_mul_ps(r2, k);
    if (!v_all(_mm_and_si128(_mm_and_si128(v_plain(n0), v_plain(n1)), v_plain(n2)), 7))
        return 0;
    v_strow(m, _mm_blend_ps(r0, n0, 7));
    v_strow(m + 4, _mm_blend_ps(r1, n1, 7));
    v_strow(m + 8, _mm_blend_ps(r2, n2, 7));
    return 1;
}
#endif
MTX_PATH(scale, (float x, float y, float z), (x, y, z), K_SCALE, A, 48, scale_fast(_mm_setr_ps(x, y, z, 0.0f)),
         scale_old(x, y, z))
/* 0x8006E13C */
void ppc_mtx_lbl_8006E13C(const float *v) { scale(LD(&v[0]), LD(&v[1]), LD(&v[2])); }
/* 0x8006E14C */
void ppc_mtx_lbl_8006E14C(float s) { scale(s, s, s); }
/* 0x8006E15C */
void ppc_mtx_lbl_8006E15C(float x, float y, float z) { scale(x, y, z); }

/* 0x8006E204: dst = mtxA * (x, y, z, w) */
MTX_OLD void transform_old(float *dst, float x, float y, float z, float w) {
    const float *m = A;
    float t[3], a[12];
    RD12(m, a);
    for (int r = 0; r < 3; r++) {
        float m0 = a[4 * r], m1 = a[4 * r + 1], m2 = a[4 * r + 2], m3 = a[4 * r + 3];
        float p0 = ppc_fmadds(m2, z, ppc_fmuls(m0, x));
        float p1 = ppc_fmadds(m3, w, ppc_fmuls(m1, y));
        t[r] = ppc_fadds(p0, p1);
    }
    ppc_psq_st(&dst[0], t[0]);
    ppc_psq_st(&dst[1], t[1]);
    ppc_psq_st(&dst[2], t[2]);
}
#if MTX_FAST
PPC_INLINE int transform_fast(float *dst, vf v, float w, int fix) {
    const float *m = A;
    vf t;
    if (!v_xform(v_ldrow(m), v_ldrow(m + 4), v_ldrow(m + 8), v, w, &t, fix))
        return 0;
    v_st3(dst, t);
    return 1;
}
static __attribute__((noinline)) void transform_fix(float *dst, float x, float y, float z, float w) {
    if (!transform_fast(dst, _mm_setr_ps(x, y, z, 0.0f), w, 1))
        transform_old(dst, x, y, z, w);
}
#endif
MTX_PATH2(transform_v, (float *dst, const float *src, float w), (dst, src, w), K_XFORM, dst, 12,
          transform_fast(dst, v_ld3(src), w, 0), transform_fix(dst, LD(&src[0]), LD(&src[1]), LD(&src[2]), w),
          transform_fast(dst, v_ld3(src), w, 1), transform_old(dst, LD(&src[0]), LD(&src[1]), LD(&src[2]), w))
MTX_PATH2(transform, (float *dst, float x, float y, float z, float w), (dst, x, y, z, w), K_XFORM, dst, 12,
          transform_fast(dst, _mm_setr_ps(x, y, z, 0.0f), w, 0), transform_fix(dst, x, y, z, w),
          transform_fast(dst, _mm_setr_ps(x, y, z, 0.0f), w, 1), transform_old(dst, x, y, z, w))
/* 0x8006E1B0: a point */
void ppc_mtx_lbl_8006E1B0(const float *src, float *dst) { transform_v(dst, src, 1.0f); }
/* 0x8006E1C0: a direction */
void ppc_mtx_lbl_8006E1C0(const float *src, float *dst) { transform_v(dst, src, LC_ZERO); }
/* 0x8006E1D8: a point from its components */
void ppc_mtx_lbl_8006E1D8(float *dst, float x, float y, float z) { transform(dst, x, y, z, LC_ONE); }
/* 0x8006E1F0: a direction from its components */
void ppc_mtx_lbl_8006E1F0(float *dst, float x, float y, float z) { transform(dst, x, y, z, LC_ZERO); }

/* 0x8006E2D8: dst = transpose(mtxA's 3x3 part) * (x, y, z); negated when neg */
MTX_OLD void transform_transposed(float *dst, float x, float y, float z, int neg) {
    const float *m = A;
    float a[11];
    RD3X3(m, a);
    float m00 = a[0], m01 = a[1], m02 = a[2], m10 = a[4], m11 = a[5], m12 = a[6], m20 = a[8], m21 = a[9], m22 = a[10];
    float t0 = ppc_fmadds(m10, y, ppc_fmuls(m00, x));
    float t1 = ppc_fmadds(m11, y, ppc_fmuls(m01, x));
    float t2 = ppc_fmadds(m12, y, ppc_fmuls(m02, x));
    if (neg) {
        t0 = ppc_fnmadds(m20, z, t0);
        t1 = ppc_fnmadds(m21, z, t1);
        t2 = ppc_fnmadds(m22, z, t2);
    } else {
        t0 = ppc_fmadds(m20, z, t0);
        t1 = ppc_fmadds(m21, z, t1);
        t2 = ppc_fmadds(m22, z, t2);
    }
    ppc_psq_st(&dst[0], t0);
    ppc_psq_st(&dst[1], t1);
    ST(&dst[2], t2);
}
/* 0x8006E250: dst = the point src in mtxA's frame (the inverse of a rigid mtxA applied to src) */
MTX_OLD void frame_point_old(const float *src, float *dst) {
    const float *m = A;
    float x = LD(&src[0]), y = LD(&src[1]), z = LD(&src[2]);
    transform_transposed(dst, ppc_fsubs(x, LD(&m[3])), ppc_fsubs(y, LD(&m[7])), ppc_fsubs(z, LD(&m[11])), 0);
}
/* 0x8006E294: dst = the origin in mtxA's frame */
MTX_OLD void frame_origin_old(float *dst) {
    const float *m = A;
    transform_transposed(dst, LD(&m[3]), LD(&m[7]), LD(&m[11]), 1);
}
#if MTX_FAST
/* lane j of t = fmadds(m2j, z, fmadds(m1j, y, fmuls(m0j, x))): mtxA's rows as they lie; negated when neg. `how`: 0 v
 * is (x, y, z); 1 v less mtxA's fourth column (0x8006E250); 2 that column itself (0x8006E294) */
PPC_INLINE int frame_fast(float *dst, vf v, int how, int neg) {
    const float *m = A;
    const vf r0 = v_ldrow(m), r1 = v_ldrow(m + 4), r2 = v_ldrow(m + 8);
    if (how == 1)
        v = _mm_sub_ps(v, v_col3(r0, r1, r2));
    else if (how == 2)
        v = v_col3(r0, r1, r2);
    const vf x = _mm_shuffle_ps(v, v, 0x00), y = _mm_shuffle_ps(v, v, 0x55), z = _mm_shuffle_ps(v, v, 0xAA);
    const vf p = _mm_fmadd_ps(r1, y, _mm_mul_ps(r0, x));
    vf t = _mm_fmadd_ps(r2, z, p);
    const vi bad = _mm_or_si128(v_fma_slow(p, v_nz(r1), v_nz(y)), v_fma_slow(t, v_nz(r2), v_nz(z)));
    if (neg)
        t = v_neg(t);   /* fnmadds: the finished result negated */
    if (!v_all(_mm_andnot_si128(bad, v_plain(t)), 7))
        return 0;
    v_st3(dst, t);
    return 1;
}
#endif
MTX_PATH(frame_point, (const float *src, float *dst), (src, dst), K_FRAME, dst, 12, frame_fast(dst, v_ld3(src), 1, 0),
         frame_point_old(src, dst))
MTX_PATH(frame_origin, (float *dst), (dst), K_FRAME, dst, 12, frame_fast(dst, _mm_setzero_ps(), 2, 1), frame_origin_old(dst))
MTX_PATH(frame_dir_v, (const float *src, float *dst), (src, dst), K_FRAME, dst, 12, frame_fast(dst, v_ld3(src), 0, 0),
         transform_transposed(dst, LD(&src[0]), LD(&src[1]), LD(&src[2]), 0))
MTX_PATH(frame_dir, (float *dst, float x, float y, float z), (dst, x, y, z), K_FRAME, dst, 12,
         frame_fast(dst, _mm_setr_ps(x, y, z, 0.0f), 0, 0), transform_transposed(dst, x, y, z, 0))
void ppc_mtx_fn_8006E250(const float *src, float *dst) { frame_point(src, dst); }
void ppc_mtx_fn_8006E294(float *dst) { frame_origin(dst); }
/* 0x8006E2B0: dst = the direction src in mtxA's frame */
void ppc_mtx_fn_8006E2B0(const float *src, float *dst) { frame_dir_v(src, dst); }
/* 0x8006E2C0: the same from components */
void ppc_mtx_lbl_8006E2C0(float *dst, float x, float y, float z) { frame_dir(dst, x, y, z); }

/* ---- mathutil ---- */

#if MTX_FAST
/* mtxA = mtxA * rotation, columns P and Q of each row: newP = P*kpp + Q*kqp, newQ = P*kpq + Q*kqq (each product
 * rounded, then the sum, as fadds(fmuls, fmuls)); k1 holds kpp and kqq at P's and Q's lanes, k2 kpq and kqp; SWAP
 * exchanges the two lanes, LANES is their mask. The rows' other words are written again as they were. */
#define FAST_ROTATE(NAME, SWAP, LANES)                                                                                \
    PPC_INLINE int NAME(vf k1, vf k2) {                                                                               \
        float *m = A;                                                                                                 \
        vf o[3];                                                                                                      \
        vi ok = V_I(0xFFFFFFFFu);                                                                                     \
        for (int i = 0; i < 3; i++) {                                                                                 \
            const vf row = v_ldrow(m + 4 * i);                                                                        \
            const vf a = _mm_mul_ps(row, k1), b = _mm_mul_ps(row, k2);                                                \
            const vf n = _mm_add_ps(a, _mm_shuffle_ps(b, b, SWAP));                                                   \
            ok = _mm_and_si128(ok, v_plain(n));                                                                       \
            o[i] = _mm_blend_ps(row, n, LANES);                                                                       \
        }                                                                                                             \
        if (!v_all(ok, LANES))                                                                                        \
            return 0;                                                                                                 \
        v_strow(m, o[0]);                                                                                             \
        v_strow(m + 4, o[1]);                                                                                         \
        v_strow(m + 8, o[2]);                                                                                         \
        return 1;                                                                                                     \
    }
FAST_ROTATE(rotate_x_fast, _MM_SHUFFLE(3, 1, 2, 0), 6)
FAST_ROTATE(rotate_y_fast, _MM_SHUFFLE(3, 0, 1, 2), 5)
FAST_ROTATE(rotate_z_fast, _MM_SHUFFLE(3, 2, 0, 1), 3)
#endif
/* 0x8006E330: mtxA = mtxA * rotation about X, from the sine and cosine (through a register already) */
MTX_OLD void rotate_x_old(float sin, float cos) {
    ppc_sincos_t r = {sin, cos};
    float *m = A;
    float ns = ppc_fneg(r.sin);
    float n[6], a[11];
    rd_mtx(m, a, 11, 0x666u);
    for (int i = 0; i < 3; i++) {
        float p = a[4 * i + 1], q = a[4 * i + 2];
        n[i] = ppc_fadds(ppc_fmuls(p, r.cos), ppc_fmuls(q, r.sin));
        n[3 + i] = ppc_fadds(ppc_fmuls(p, ns), ppc_fmuls(q, r.cos));
    }
    for (int i = 0; i < 3; i++)
        ppc_psq_st(&m[4 * i + 1], n[i]);
    for (int i = 0; i < 3; i++)
        ppc_psq_st(&m[4 * i + 2], n[3 + i]);
}
MTX_PATH(rotate_x, (float sin, float cos), (sin, cos), K_ROT, A, 48,
         rotate_x_fast(_mm_setr_ps(0.0f, cos, cos, 0.0f), _mm_setr_ps(0.0f, ppc_fneg(sin), sin, 0.0f)), rotate_x_old(sin, cos))
/* 0x8006E324 */
void ppc_mtx_mathutil_mtxA_rotate_x(int32_t angle) {
    ppc_sincos_t r = sincos((uint32_t)angle);
    rotate_x(r.sin, r.cos);
}
/* 0x8006E330: the same from a sine and cosine the caller holds (the entry after the table lookup) */
void ppc_mtx_mathutil_mtxA_rotate_x__fzgx_offset_C(float sin, float cos) { rotate_x(ppc_canon(sin), ppc_canon(cos)); }
/* 0x8006E398: about Y */
MTX_OLD void rotate_y_old(float sin, float cos) {
    ppc_sincos_t r = {sin, cos};
    float *m = A;
    float ns = ppc_fneg(r.sin);
    float n[6], a[11];
    rd_mtx(m, a, 11, 0x555u);
    for (int i = 0; i < 3; i++) {
        float p = a[4 * i], q = a[4 * i + 2];
        n[i] = ppc_fadds(ppc_fmuls(p, r.sin), ppc_fmuls(q, r.cos));
        n[3 + i] = ppc_fadds(ppc_fmuls(p, r.cos), ppc_fmuls(q, ns));
    }
    for (int i = 0; i < 3; i++)
        ppc_psq_st(&m[4 * i + 2], n[i]);
    for (int i = 0; i < 3; i++)
        ppc_psq_st(&m[4 * i], n[3 + i]);
}
MTX_PATH(rotate_y, (float sin, float cos), (sin, cos), K_ROT, A, 48,
         rotate_y_fast(_mm_setr_ps(cos, 0.0f, cos, 0.0f), _mm_setr_ps(sin, 0.0f, ppc_fneg(sin), 0.0f)), rotate_y_old(sin, cos))
void ppc_mtx_mathutil_mtxA_rotate_y(int32_t angle) {
    ppc_sincos_t r = sincos((uint32_t)angle);
    rotate_y(r.sin, r.cos);
}
/* 0x8006E430: about Z, from the sine and cosine (through a register already) */
MTX_OLD void rotate_z_old(float sin, float cos) {
    ppc_sincos_t r = {sin, cos};
    float *m = A;
    float ns = ppc_fneg(r.sin);
    float n[6], a[10];
    rd_mtx(m, a, 10, 0x333u);
    for (int i = 0; i < 3; i++) {
        float p = a[4 * i], q = a[4 * i + 1];
        n[i] = ppc_fadds(ppc_fmuls(p, r.cos), ppc_fmuls(q, r.sin));
        n[3 + i] = ppc_fadds(ppc_fmuls(p, ns), ppc_fmuls(q, r.cos));
    }
    for (int i = 0; i < 3; i++)
        ppc_psq_st(&m[4 * i], n[i]);
    for (int i = 0; i < 3; i++)
        ppc_psq_st(&m[4 * i + 1], n[3 + i]);
}
MTX_PATH(rotate_z, (float sin, float cos), (sin, cos), K_ROT, A, 48,
         rotate_z_fast(_mm_setr_ps(cos, cos, 0.0f, 0.0f), _mm_setr_ps(ppc_fneg(sin), sin, 0.0f, 0.0f)), rotate_z_old(sin, cos))
/* 0x8006E424 */
void ppc_mtx_mathutil_mtxA_rotate_z(int32_t angle) {
    ppc_sincos_t r = sincos((uint32_t)angle);
    rotate_z(r.sin, r.cos);
}
/* 0x8006E430: the same from a sine and cosine the caller holds (the entry after the table lookup) */
void ppc_mtx_mathutil_mtxA_rotate_z__fzgx_offset_C(float sin, float cos) { rotate_z(ppc_canon(sin), ppc_canon(cos)); }

/* 0x8006E540: dst = a * b (quaternions x, y, z, w). The first four products are double multiplies (fmul):
 * each is exact and enters its fused operation unrounded. */
void ppc_mtx_mathutil_quat_mult(float *dst, const float *a, const float *b) {
    float ax = LD(&a[0]), ay = LD(&a[1]), az = LD(&a[2]), aw = LD(&a[3]), bx = LD(&b[0]), by = LD(&b[1]), bz = LD(&b[2]),
          bw = LD(&b[3]);
    double dax = (double)ppc_canon(ax), day = (double)ppc_canon(ay), daz = (double)ppc_canon(az);
    double dbx = (double)ppc_canon(bx), dby = (double)ppc_canon(by), dbz = (double)ppc_canon(bz);
    double p0 = daz * dby, p1 = dax * dbz, p2 = day * dbx, p3 = daz * dbz;
    float f0 = ppc_fmsubs_d(day, dbz, p0);
    float f1 = ppc_fmsubs_d(daz, dbx, p1);
    float f2 = ppc_fmsubs_d(dax, dby, p2);
    float f3 = ppc_fmadds_d(day, dby, p3);
    f0 = ppc_fmadds(ax, bw, f0);
    f1 = ppc_fmadds(ay, bw, f1);
    f2 = ppc_fmadds(az, bw, f2);
    f3 = ppc_fmadds(ax, bx, f3);
    f0 = ppc_fmadds(aw, bx, f0);
    f1 = ppc_fmadds(aw, by, f1);
    f2 = ppc_fmadds(aw, bz, f2);
    f3 = ppc_fmsubs(aw, bw, f3);
    ST(&dst[0], f0);
    ST(&dst[1], f1);
    ST(&dst[2], f2);
    ST(&dst[3], f3);
}

/* 0x8006E498: mtxA = the rotation of the unit quaternion q (x, y, z, w); the fourth column zero. Every load
 * comes before the first store (q may lie in the locked cache). */
MTX_OLD void from_quat_old(const float *q) {
    float x = LD(&q[0]), y = LD(&q[1]), one = LC_ONE, z = LD(&q[2]);
    float zero = ppc_fsubs(one, one), two = ppc_fadds(one, one);
    float w = LD(&q[3]);
    float *m = A;
    ST(&m[3], zero);
    ST(&m[7], zero);
    ST(&m[11], zero);
    float xx_zz = ppc_fmadds(z, z, ppc_fmuls(x, x));
    float xx_yy = ppc_fmadds(x, x, ppc_fmuls(y, y));
    float yy_zz = ppc_fmadds(y, y, ppc_fmuls(z, z));
    ST(&m[5], ppc_fnmsubs(xx_zz, two, one));
    ST(&m[10], ppc_fnmsubs(xx_yy, two, one));
    ST(&m[0], ppc_fnmsubs(yy_zz, two, one));
    float x2 = ppc_fadds(x, x), y2 = ppc_fadds(y, y), z2 = ppc_fadds(z, z);
    float wx2 = ppc_fmuls(w, x2), wy2 = ppc_fmuls(w, y2), wz2 = ppc_fmuls(w, z2);
    ST(&m[6], ppc_fmsubs(y, z2, wx2));
    ST(&m[9], ppc_fmadds(y, z2, wx2));
    ST(&m[8], ppc_fmsubs(x, z2, wy2));
    ST(&m[2], ppc_fmadds(x, z2, wy2));
    ST(&m[1], ppc_fmsubs(x, y2, wz2));
    ST(&m[4], ppc_fmadds(x, y2, wz2));
}
#if MTX_FAST
/* (the old code's own scalar arithmetic; only the twelve stores are three rows. Stores only when the twelve are
 * plain: a NaN is the old code's) */
PPC_INLINE int from_quat_fast(const float *q) {
    float x = LD(&q[0]), y = LD(&q[1]), one = LC_ONE, z = LD(&q[2]);
    float zero = ppc_fsubs(one, one), two = ppc_fadds(one, one);
    float w = LD(&q[3]);
    float *m = A;
    float xx_zz = ppc_fmadds(z, z, ppc_fmuls(x, x));
    float xx_yy = ppc_fmadds(x, x, ppc_fmuls(y, y));
    float yy_zz = ppc_fmadds(y, y, ppc_fmuls(z, z));
    float m5 = ppc_fnmsubs(xx_zz, two, one);
    float m10 = ppc_fnmsubs(xx_yy, two, one);
    float m0 = ppc_fnmsubs(yy_zz, two, one);
    float x2 = ppc_fadds(x, x), y2 = ppc_fadds(y, y), z2 = ppc_fadds(z, z);
    float wx2 = ppc_fmuls(w, x2), wy2 = ppc_fmuls(w, y2), wz2 = ppc_fmuls(w, z2);
    float m6 = ppc_fmsubs(y, z2, wx2);
    float m9 = ppc_fmadds(y, z2, wx2);
    float m8 = ppc_fmsubs(x, z2, wy2);
    float m2 = ppc_fmadds(x, z2, wy2);
    float m1 = ppc_fmsubs(x, y2, wz2);
    float m4 = ppc_fmadds(x, y2, wz2);
    const vf r0 = _mm_setr_ps(m0, m1, m2, zero), r1 = _mm_setr_ps(m4, m5, m6, zero), r2 = _mm_setr_ps(m8, m9, m10, zero);
    if (!v_all(_mm_and_si128(_mm_and_si128(v_plain(r0), v_plain(r1)), v_plain(r2)), 15))
        return 0;
    v_strow(m, r0);
    v_strow(m + 4, r1);
    v_strow(m + 8, r2);
    return 1;
}
#endif
MTX_PATH(from_quat, (const float *q), (q), K_QUAT, A, 48, from_quat_fast(q), from_quat_old(q))
void ppc_mtx_mathutil_mtxA_from_quat(const float *q) { from_quat(q); }
