/* gekko_fp.h: the console processor's own float results that the program needs bit-exact, in ONE place for the whole
 * program: the reciprocal square root estimate (frsqrte), the reciprocal estimate (fres), the 25-bit rounding of a
 * single multiply's multiplier, and the single-precision fused multiply-add rounded once.
 *
 * Its callers: port/native/ppc (ppc_ops.h, ppc_fp.c: the game's own code natively), port/core/src/mode.cpp and
 * port/native/fzmode/src/operators.cpp (the game modes' square root, GameSqrt). Each of them includes this header
 * by its relative path; none keeps a copy of its own. Everything here is static inline (C and C++ alike): no build
 * compiles a file of its own for it, and the estimates inline where ppc_ops.h calls them.
 *
 * Written (clean-float-1, 2026-12-06) from: the processor's recorded outputs in vectors/ (frsqrte_index.tsv and
 * fres_index.tsv are the estimates' data, through gekko_fp_table.py; every other file there is the check), IBM's
 * PowerPC 750CL User's Manual (fres, frsqrte: what the estimates are and their special operands), IEEE 754-2008
 * (formats, fusedMultiplyAdd, rounding), and the textbook rounding-to-odd argument (Boldo and Melquiond, "Emulation of
 * FMA and correctly-rounded sums: proved algorithms using rounding to odd", IEEE Trans. Computers 57(4), 2008).
 * The check: port/native/ppc/vectors/check.sh (every row of every file there).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef GEKKO_FP_H
#define GEKKO_FP_H
#include <stdint.h>
#include "gekko_fp_table.h"
#ifdef __cplusplus
extern "C" {
#endif

#define GEKKO_FP_INLINE static inline __attribute__((always_inline, unused))
#define GEKKO_FP_COLD static __attribute__((noinline, cold, unused))
#define GEKKO_FP_LIKELY(x) __builtin_expect(!!(x), 1)
#define GEKKO_FP_SIGN 0x8000000000000000ULL
#define GEKKO_FP_EXP 0x7FF0000000000000ULL
#define GEKKO_FP_FRAC 0x000FFFFFFFFFFFFFULL
#define GEKKO_FP_QUIET 0x0008000000000000ULL

GEKKO_FP_INLINE uint64_t gekko_fp_bits(double d) { uint64_t b; __builtin_memcpy(&b, &d, 8); return b; }
GEKKO_FP_INLINE double gekko_fp_double(uint64_t b) { double d; __builtin_memcpy(&d, &b, 8); return d; }

/* ---- frsqrte: the processor's estimate of 1/sqrt(x), the double in the register in, the double it leaves out ----
 * A positive normal x: the estimate reads the exponent's lowest bit and the top 15 fraction bits (16 bits, an index i);
 * its fraction is gekko_frsqrte_blocks' rule for block i >> 11, place k = i & 2047 (gekko_fp_table.py), and its
 * exponent is (3068 - E) >> 1 for x's biased exponent E (1/sqrt halves the power of two; 3068 = 3 * 1023 - 1, the
 * shift's floor taking the odd exponents' extra half into the table's two halves). Every other input as the rows of
 * frsqrte_special.tsv: a zero or a denormal gives its own bits with the exponent all ones (zero: an infinity of its
 * sign), +infinity +0, a negative number (-infinity too) the positive default quiet NaN, a NaN itself quieted. */
GEKKO_FP_COLD double gekko_frsqrte_other(uint64_t b) {
    uint64_t mag = b & ~GEKKO_FP_SIGN;
    if (mag < 0x0010000000000000ULL) /* zero, denormal */
        return gekko_fp_double(b | GEKKO_FP_EXP);
    if (mag > GEKKO_FP_EXP) /* NaN */
        return gekko_fp_double(b | GEKKO_FP_QUIET);
    if (b == GEKKO_FP_EXP) /* +infinity */
        return 0.0;
    return gekko_fp_double(GEKKO_FP_EXP | GEKKO_FP_QUIET); /* negative */
}
GEKKO_FP_INLINE double gekko_frsqrte(double x) {
    uint64_t b = gekko_fp_bits(x);
    if (GEKKO_FP_LIKELY(b - 0x0010000000000000ULL < 0x7FE0000000000000ULL)) { /* positive normal */
        uint64_t i = (b >> 37) & 0xFFFF;
        uint64_t w = gekko_frsqrte_blocks[i >> 11];
        uint64_t frac = (w & GEKKO_FP_FRAC) - (((w >> 52) * (i & 2047)) << 26);
        return gekko_fp_double(((3068 - (b >> 52)) >> 1) << 52 | frac);
    }
    return gekko_frsqrte_other(b);
}

/* ---- fres: the processor's estimate of 1/x, the double in the register in, the double it leaves out ----
 * A normal x (either sign): the estimate reads the top 15 fraction bits (an index i); its fraction is gekko_fres_blocks'
 * rule for block i >> 10, place k = i & 1023, cut to a single's 23 bits; its exponent 2045 - E (1/x negates the power
 * of two; 2045 = 2 * 1023 - 1, the fraction's 1/m lying in (1/2, 1]), its sign x's. A result above a single's range
 * (exponent over 0x47E) is the largest single of that sign, one below it (under 0x381, the least normal single's) a
 * zero of that sign. Every other input as the rows of fres_special.tsv: a zero or a denormal its own bits with the
 * exponent all ones, an infinity a zero of its sign, a NaN itself quieted. */
GEKKO_FP_COLD double gekko_fres_other(uint64_t b) {
    uint64_t mag = b & ~GEKKO_FP_SIGN, sign = b & GEKKO_FP_SIGN;
    if (mag < 0x0010000000000000ULL) /* zero, denormal */
        return gekko_fp_double(b | GEKKO_FP_EXP);
    if (mag > GEKKO_FP_EXP) /* NaN */
        return gekko_fp_double(b | GEKKO_FP_QUIET);
    if (mag == GEKKO_FP_EXP) /* infinity */
        return gekko_fp_double(sign);
    if (mag < 0x37F0000000000000ULL) /* E < 0x37F: 1/x above a single's range */
        return gekko_fp_double(sign | 0x47EFFFFFE0000000ULL);
    return gekko_fp_double(sign); /* E > 0x47C: 1/x below a normal single */
}
GEKKO_FP_INLINE double gekko_fres(double x) {
    uint64_t b = gekko_fp_bits(x), mag = b & ~GEKKO_FP_SIGN;
    /* exponents 0x37F..0x47C: the result's exponent 2045 - E is 0x381..0x47E, a normal single */
    if (GEKKO_FP_LIKELY(mag - 0x37F0000000000000ULL < 0x0FE0000000000000ULL)) {
        uint64_t i = (b >> 37) & 0x7FFF;
        uint64_t w = gekko_fres_blocks[i >> 10];
        uint64_t frac = ((w & GEKKO_FP_FRAC) - (((w >> 52) * (i & 1023)) << 28)) & 0x000FFFFFE0000000ULL;
        return gekko_fp_double((b & GEKKO_FP_SIGN) | (2045 - (mag >> 52)) << 52 | frac);
    }
    return gekko_fres_other(b);
}

/* ---- the multiplier of a single multiply, as the processor uses it when the register holds a double ----
 * The rule (found from vectors/round25.tsv, 72,233 rows in the full set, every one held to it): the bit pattern is
 * rounded to a multiple of 2^28, halves away from zero: add 2^27 and clear the low 28 bits, as an integer modulo 2^64.
 * That keeps 25 significant bits (the hidden one and 24 fraction bits), rounds a half up in magnitude (2,000 tie rows:
 * ties to even would differ on 975), lets a carry run into the exponent (a largest double becomes an infinity) and,
 * as the rows show, through everything else as well: a NaN with a small payload becomes an infinity, the all-ones
 * patterns wrap to a zero of the other sign. The identity on every single (their low 29 bits are zero). */
GEKKO_FP_INLINE double gekko_round25(double c) {
    return gekko_fp_double((gekko_fp_bits(c) + 0x0000000008000000ULL) & ~0x000000000FFFFFFFULL);
}

/* ---- a * c + b, one fused operation rounded ONCE to single, returned as a double ----
 * The host's double fused multiply-add rounds the exact value once to a double r; narrowing r to single rounds a second
 * time, and that differs from rounding the exact value once only when r lies exactly halfway between two neighbouring
 * values of the single grid and the exact value does not (round to nearest moves to a representable midpoint, never
 * past it). Such a midpoint has its low 28 bits zero (a normal single's halfway point leaves bit 28 alone set; below
 * the normal range, the grid is coarser and the point has more zeros), so a result with any of those bits set is
 * returned at once. Otherwise gekko_fma_single_slow rounds to odd (Boldo-Melquiond): when r is not exact it steps r one
 * place towards the exact value; a double whose last bit is set is no midpoint of any coarser grid, so the caller's
 * narrowing (to nearest, ties to even; with gradual underflow or with flush-to-zero after rounding) gives the once
 * rounded result. Infinities and NaNs as the host's fused operation. An operand that the thread's mode counts as zero
 * (a denormal under denormals-are-zero) is zero for the exact value too, as for the hardware's r. */
#if defined(__SIZEOF_INT128__)
typedef unsigned __int128 gekko_fp_u128;
#else
#error "gekko_fp.h: needs a 128-bit integer (clang, gcc)"
#endif
/* One of the three terms, floor(value / 2^low) modulo 2^128; *frac set when the floor dropped something. */
GEKKO_FP_INLINE gekko_fp_u128 gekko_fma_term(int neg, gekko_fp_u128 m, int e, int low, int *frac) {
    gekko_fp_u128 q = 0;
    int rem = 0, k = e - low;
    if (m == 0)
        return 0;
    if (k >= 0)
        q = k < 128 ? m << k : 0;
    else if (-k < 128) {
        q = m >> -k;
        rem = (m & (((gekko_fp_u128)1 << -k) - 1)) != 0;
    } else
        rem = 1;
    *frac |= rem;
    return neg ? (gekko_fp_u128)0 - q - (gekko_fp_u128)rem : q;
}
/* The double's value as  m * 2^e  (m < 2^53), m zero when the thread's mode counts it as zero. */
GEKKO_FP_INLINE uint64_t gekko_fma_split(double x, int *e) {
    uint64_t b = gekko_fp_bits(x), E = (b >> 52) & 0x7FF;
    if (!(x != 0.0))
        return *e = 0, 0;
    *e = E ? (int)E - 1075 : -1074;
    return E ? (b & GEKKO_FP_FRAC) | 0x0010000000000000ULL : b & GEKKO_FP_FRAC;
}
GEKKO_FP_COLD double gekko_fma_single_slow(double a, double c, double b, double r) {
    uint64_t rb = gekko_fp_bits(r), mag = rb & ~GEKKO_FP_SIGN;
    /* below 2^-152 every exact value rounds to a zero of r's sign; above 2^130 (infinities and NaNs too) the single is
     * an infinity or r's own; a normal single r is its own rounding */
    if (mag < 0x3670000000000000ULL || mag > 0x4810000000000000ULL)
        return r;
    if (mag >= 0x3810000000000000ULL && (rb & 0x1FFFFFFFULL) == 0)
        return r;
    int ea, ec, eb, frac;
    uint64_t ma = gekko_fma_split(a, &ea), mc = gekko_fma_split(c, &ec), mb = gekko_fma_split(b, &eb);
    int er = (int)(mag >> 52) - 1075; /* r is normal: r = (2^52 + fraction) * 2^er */
    gekko_fp_u128 mr = (rb & GEKKO_FP_FRAC) | 0x0010000000000000ULL;
    int np = ((gekko_fp_bits(a) ^ gekko_fp_bits(c)) >> 63) != 0, nb = (int)(gekko_fp_bits(b) >> 63);
    /* d = a*c + b - r, |d| <= 2^(er-1) (r is the nearest double). In units of 2^low (low = er - 64 first) the three
     * terms' floors sum modulo 2^128 to h, and d / 2^low = h + f, f in [0, 2) the dropped parts (r drops none). h is
     * then within (-2^63 - 2, 2^63]: its sign is d's, except h == -1 with something dropped (d in [-1, 1) units): then
     * again 120 places lower, where |d| < 2^(low+1) fits as well; once low is below every term, nothing is dropped. */
    int low = er - 64, s = 0;
    for (;;) {
        frac = 0;
        gekko_fp_u128 h = gekko_fma_term(np, (gekko_fp_u128)ma * mc, ea + ec, low, &frac)
                        + gekko_fma_term(nb, mb, eb, low, &frac) + gekko_fma_term(!(rb >> 63), mr, er, low, &frac);
        if ((h >> 127) == 0) {
            s = (h != 0 || frac) ? 1 : 0;
            break;
        }
        if (h != ~(gekko_fp_u128)0 || !frac) {
            s = -1;
            break;
        }
        low -= 120;
    }
    if (s == 0)
        return r;
    /* one place towards the exact value: away from zero when d has r's sign */
    return gekko_fp_double((s > 0) == !(rb >> 63) ? rb + 1 : rb - 1);
}
GEKKO_FP_INLINE double gekko_fma_single_d(double a, double c, double b) {
    double r = __builtin_fma(a, c, b);
    if (GEKKO_FP_LIKELY((gekko_fp_bits(r) & 0x0FFFFFFFULL) != 0))
        return r;
    return gekko_fma_single_slow(a, c, b, r);
}

#ifdef __cplusplus
}
#endif
#endif
