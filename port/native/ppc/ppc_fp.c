/* ppc_fp.c: the out-of-line parts of ppc_ops.h: the narrowing below FLT_MIN, the fused single operations on
 * registers that hold doubles, the float mode. They are integer code where they can be: the same on every host.
 *
 * The processor's estimates (frsqrte, fres), the 25-bit multiplier and the once-rounded single fused multiply-add are
 * gekko_fp.h's, one copy for the program, written from the processor's recorded outputs (port/native/ppc/vectors),
 * IEEE 754 and the processor's manual.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* the game's own code: the arena's base read once a function (sim_mem.h SIM_BIAS) */
#define SIM_BIAS_ONCE 1
#include "ppc_ops.h"

/* The reference's narrowing of a double to single under NI (cvtsd2ss with flush-to-zero), for any d: round
 * to nearest; a result that is tiny after rounding is a signed zero, exact or not. Below FLT_MIN the only
 * value that is not tiny after rounding is one that rounds up to FLT_MIN: |d| >= FLT_MIN * (1 - 2^-25), the
 * midpoint going to the even FLT_MIN. Integer compares below FLT_MIN, so no host flush rule is involved. */
float ppc_round_single_slow(double d) {
    uint64_t b = ppc_f64_bits(d);
    uint64_t mag = b & 0x7FFFFFFFFFFFFFFFull;
    uint32_t sign = (uint32_t)(b >> 32) & 0x80000000u;
    if (mag >= 0x3810000000000000ull) /* |d| >= 2^-126, infinities and NaNs */
        return (float)d;
#if PPC_NI
    if (mag >= 0x380FFFFFF0000000ull) /* 2^-126 * (1 - 2^-25) */
        return ppc_f32_from_bits(sign | 0x00800000u);
    return ppc_f32_from_bits(sign);
#else
    return (float)d;
#endif
}

/* The fused single operations written out (clean-float-1, 2026-12-06, from IEEE 754-2008's fusedMultiplyAdd and the
 * narrowing above; the rules themselves are gekko_fp.h's): the exact a*c+b rounded once to single (gekko_fma_single_d
 * gives a double that narrows to it), then the sim's narrowing, ppc_round_single_slow (a result tiny after rounding is
 * a zero of its sign). Checked by port/native/ppc/vectors/check.sh: fmadds_single.tsv, fmadds_d.tsv.
 *
 * ppc_fmadds_slow: a*b+c on singles. An operand goes through a register first (ppc_canon_bits: under NI a denormal is
 * a zero of its sign, a signalling NaN comes out quiet), so the result does not depend on the host's input flush. */
float ppc_fmadds_slow(float a, float b, float c) {
    return ppc_round_single_slow(gekko_fma_single_d(ppc_canon_tested(a), ppc_canon_tested(b), ppc_canon_tested(c)));
}
/* fmadds / fmsubs with registers that hold doubles: frA * frC +- frB, the multiplier frC rounded as the processor
 * does (gekko_round25).
 *
 * A NaN result is the reference's (fmadds_d.tsv, every NaN row): the first NaN of frA, the rounded frC, frB, made
 * quiet, frB with its own sign in fmsubs too; a NaN made by the operation (infinity times zero, infinity minus
 * infinity) is the negative default NaN. x86's fused instruction gives exactly that. AArch64's does not (L-ARM.1,
 * the arm64 runner: 748 rows of fmadds_d.tsv): it takes the addend's NaN first, negates a NaN addend in fnmsub and
 * makes the positive default NaN. So on any host but x86 a NaN result is written out by that rule
 * (PPC_NAN_BY_RULE; the vectors check builds it on x86 as well with -DPPC_NAN_BY_RULE=1, to hold the rule to
 * x86's own outputs). */
#ifndef PPC_NAN_BY_RULE
#define PPC_NAN_BY_RULE (!PPC_HOST_X86)
#endif
#if PPC_NAN_BY_RULE
__attribute__((cold, noinline)) static double fused_nan(double a, double rc, double b) {
    const uint64_t v[3] = { ppc_f64_bits(a), ppc_f64_bits(rc), ppc_f64_bits(b) };
    for (int i = 0; i < 3; i++)
        if ((v[i] & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull)
            return ppc_f64_from_bits(v[i] | 0x0008000000000000ull);
    return ppc_f64_from_bits(0xFFF8000000000000ull);
}
#endif
float ppc_fmadds_d(double a, double c, double b) {
    const double rc = gekko_round25(c);
    double r = gekko_fma_single_d(a, rc, b);
#if PPC_NAN_BY_RULE
    if (PPC_UNLIKELY(r != r))
        r = fused_nan(a, rc, b);
#endif
    return ppc_round_single_slow(r);
}
float ppc_fmsubs_d(double a, double c, double b) {
    const double rc = gekko_round25(c);
    double r = gekko_fma_single_d(a, rc, -b);
#if PPC_NAN_BY_RULE
    if (PPC_UNLIKELY(r != r))
        r = fused_nan(a, rc, b);
#endif
    return ppc_round_single_slow(r);
}

/* ---- the float mode of the sim thread ----
 * x86: MXCSR = round to nearest, every exception masked, flush-to-zero and denormals-are-zero (0x9FC0), as
 * the recompiled game runs while FPSCR[NI] is set. AArch64: FPCR = round to nearest, FZ, default NaN off, no
 * traps. The mode before is kept and put back by ppc_fpenv_leave (calls nest one level: enter, leave). */
#if PPC_HOST_X86
static inline uint32_t host_get(void) { uint32_t v; __asm__ volatile("stmxcsr %0" : "=m"(v)); return v; }
static inline void host_set(uint32_t v) { __asm__ volatile("ldmxcsr %0" : : "m"(v)); }
#define HOST_SIM_MODE (PPC_NI ? 0x9FC0u : 0x1F80u)
#define HOST_MODE_MASK 0xFFC0u /* everything but the sticky flags */
#elif defined(__aarch64__)
static inline uint32_t host_get(void) { uint64_t v; __asm__ volatile("mrs %0, fpcr" : "=r"(v)); return (uint32_t)v; }
static inline void host_set(uint32_t v) { uint64_t w = v; __asm__ volatile("msr fpcr, %0" : : "r"(w)); }
#define HOST_SIM_MODE (PPC_NI ? 0x01000000u : 0u) /* FZ (bit 24); RMode 00; DN 0; AHP 0; traps off */
#define HOST_MODE_MASK 0x07F79F00u
#else
#error "ppc_fp.c: no float mode for this host"
#endif

static _Thread_local uint32_t saved_mode;

/* -DPPC_MODE_CHECK builds (ppc_ops.h PPC_MODE_CHECKED): the plain forms' calls, those made outside the sim's float
 * mode, and the first few of those callers (code addresses). The embedder tells them at its end (app_step.c). */
uint64_t ppc_mode_check_n[2];
void *ppc_mode_check_first[8];
__attribute__((noinline, cold)) void ppc_mode_bad(void) {
    uint64_t k = __atomic_fetch_add(&ppc_mode_check_n[1], 1, __ATOMIC_RELAXED);
    if (k < 8)
        ppc_mode_check_first[k] = __builtin_return_address(0);
}

void ppc_fpenv_enter(void) {
    saved_mode = host_get();
    host_set(HOST_SIM_MODE);
}
void ppc_fpenv_leave(void) { host_set(saved_mode); }
int ppc_fpenv_ok(void) { return (host_get() & HOST_MODE_MASK) == HOST_SIM_MODE; }
