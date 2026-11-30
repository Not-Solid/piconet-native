/* ppc_ops.h: the Gekko's arithmetic as the native sim needs it (stage 1 of the native runner).
 *
 * The reference for every function here is the recompiled game (DolRecomp's closed bodies, which follow
 * Dolphin's Jit64 as configured for GX: FPSCR[NI] set, round to nearest). "Exact" means the same bits as that
 * reference; the differential harness in test/ holds every helper and every hand-written function to it.
 *
 * Build rules for every file that includes this (clang, C11): -ffp-contract=off, no fast-math, SSE or NEON
 * floats (never x87), hardware FMA (x86: -mfma or -march=x86-64-v3; AArch64 always has it). The hand-written
 * files of this folder also take -frounding-math: the optimiser then leaves every operation as written (it
 * otherwise moves negations across operations, which is exact for numbers and changes the sign of NaNs).
 * The sim thread runs under ppc_fpenv_enter() (ppc_fp.c): round to nearest, flush-to-zero, denormals-are-zero.
 *
 * What a single is, in the reference, under NI (found with the harness, function by function):
 *   - a denormal operand counts as zero (DAZ on x86, FZ on AArch64): plain C arithmetic does that;
 *   - a result that is tiny after rounding is a signed zero, exact or not (x86's flush-to-zero): plain C
 *     arithmetic does that on x86. So no operation makes a denormal; one can only come from data;
 *   - a scalar load followed by a scalar store (lfs, stfs) copies the bits untouched, a denormal or a
 *     signalling NaN included: plain C does that too;
 *   - the reference's REGISTERS are doubles widened with denormals-are-zero, so where a loaded single crosses
 *     a register for real, a denormal becomes a signed zero and a signalling NaN quiet: a function's float
 *     arguments and result, and everything that goes through the paired-single instructions (psq_l, psq_st,
 *     ps_* arithmetic). ppc_canon() gives those bits; ppc_psq_l / ppc_psq_st load and store through it;
 *   - AArch64's FZ flushes every result that is tiny BEFORE rounding, so a product, quotient, fused result or
 *     narrowing that rounds up to exactly FLT_MIN is zero there and FLT_MIN in the reference. ppc_fmuls,
 *     ppc_fdivs, ppc_frsp and the fused helpers carry a guard for that case, compiled only where needed (and
 *     in the tests' second build). Sums and differences have no such case (a tiny sum is exact, and flushed
 *     on both hosts).
 * NaNs: a NaN made by an invalid operation is the host's default NaN (negative on x86, positive on AArch64);
 * of two different NaN operands the host picks one by the operand order the compiler chose. Neither is
 * defined by any source, here or in the recompiled code; the harness counts such cases apart. As in the
 * reference, fmsubs is the host's fused subtract (a NaN addend keeps its sign on x86) and fnmadds / fnmsubs
 * negate the finished result as an operation of its own, NaN included. The sim is expected never to make a NaN (to be shown on the
 * replay corpus in stage 2).
 *
 * Two forms of ppc_canon and of the fused family, the same bits wherever both are defined (test/t_fpx.c holds both
 * to the reference on the same inputs):
 *   - the plain forms (PPC_PLAIN_FORMS 1: x86 with FMA under NI, every build's default there): one host instruction
 *     and no test. The fused family is the single-precision fused instruction written out in the reference's form
 *     and operand order (so the NaN that survives and a NaN addend's sign are the reference's, not the compiler's
 *     choice); ppc_canon is one subtraction of zero. Both are the reference only UNDER THE SIM'S FLOAT MODE (0x9FC0):
 *     in the host's default mode a denormal would pass ppc_canon unchanged and a tiny fused result would stay a
 *     denormal. Every thread that runs the game's code is in that mode from its start (app_main.c, app_worker.cpp,
 *     app_races.c, app_partial.cpp, sim_step.c, gfx); code that may run in another mode (the tests building their
 *     arguments, the per-machine rollback's put-back) uses ppc_canon_bits, the integer form, right in any mode.
 *     A build with -DPPC_MODE_CHECK (FASTBUILD_SIM_DEFS) reads the mode at every such call and counts the calls
 *     outside it (ppc_mode_check_n, told at the program's end).
 *   - the tested forms (PPC_PLAIN_FORMS 0: AArch64, whose flush differs at FLT_MIN; the IEEE variant; an x86 build
 *     without FMA; the tests' second build; a measuring build's second copies): the integer canon, and the fused
 *     builtin with a test that sends a zero or tiny result to the reference sequence. */
#ifndef PICONET_PPC_OPS_H
#define PICONET_PPC_OPS_H

#include <stdint.h>
#include "ppc_mem.h" /* the memory rule: psq_l / psq_st and the byte-reversed loads read big-endian memory */

#ifndef PPC_NI
#define PPC_NI 1 /* FPSCR[NI] as the race runs: flush-to-zero. 0 builds the IEEE variant (tests only). */
#endif

#if defined(__x86_64__) || defined(_M_X64)
#define PPC_HOST_X86 1
#else
#define PPC_HOST_X86 0
#endif
/* PPC_TINY_GUARD: 1 where the host's flush mode differs from the reference at FLT_MIN (see above). The tests
 * build with -DPPC_TINY_GUARD=1 on x86 as well, to run the guards' code against x86's own behaviour. */
#ifndef PPC_TINY_GUARD
#define PPC_TINY_GUARD (PPC_NI && !PPC_HOST_X86)
#endif

/* PPC_PLAIN_FORMS: see the header comment. */
#ifndef PPC_PLAIN_FORMS
#if PPC_HOST_X86 && defined(__FMA__) && PPC_NI && !PPC_TINY_GUARD
#define PPC_PLAIN_FORMS 1
#else
#define PPC_PLAIN_FORMS 0
#endif
#endif
#if PPC_PLAIN_FORMS && !(PPC_HOST_X86 && defined(__FMA__) && PPC_NI)
#error "ppc_ops.h: the plain forms are proven for x86 with FMA under NI only"
#endif

#define PPC_INLINE static inline __attribute__((always_inline, unused))
#define PPC_UNLIKELY(x) __builtin_expect(!!(x), 0)

#ifdef __cplusplus
extern "C" {
#endif

/* Keeps the compiler from merging what is on either side of it (a negation into a fused operation). */
#if PPC_HOST_X86
#define PPC_BARRIER(f) __asm__("" : "+x"(f))
#elif defined(__aarch64__)
#define PPC_BARRIER(f) __asm__("" : "+w"(f))
#else
#define PPC_BARRIER(f) ((void)0)
#endif

/* PPC_COVER(i): a branch reached, counted in the tests' coverage build (-DPPC_COVERAGE); nothing otherwise. */
#ifdef PPC_COVERAGE
extern unsigned long ppc_cover[256];
#define PPC_COVER(i) ((void)ppc_cover[(i)]++)
#else
#define PPC_COVER(i) ((void)0)
#endif

/* ---- bits ---- */
PPC_INLINE uint32_t ppc_f32_bits(float f) { uint32_t b; __builtin_memcpy(&b, &f, 4); return b; }
PPC_INLINE float ppc_f32_from_bits(uint32_t b) { float f; __builtin_memcpy(&f, &b, 4); return f; }
PPC_INLINE uint64_t ppc_f64_bits(double f) { uint64_t b; __builtin_memcpy(&b, &f, 8); return b; }
PPC_INLINE double ppc_f64_from_bits(uint64_t b) { double f; __builtin_memcpy(&f, &b, 8); return f; }

/* The bits a single has after a pass through a guest register: a signalling NaN quieted; under NI a denormal
 * is a signed zero. Integer code: the same on every host. */
PPC_INLINE uint32_t ppc_canon_bits(uint32_t b) {
    uint32_t e = b & 0x7F800000u;
    if (PPC_NI && PPC_UNLIKELY(e == 0))
        return b & 0x80000000u;
    if (PPC_UNLIKELY(e == 0x7F800000u) && (b & 0x007FFFFFu))
        return b | 0x00400000u;
    return b;
}
PPC_INLINE float ppc_canon_tested(float f) { return ppc_f32_from_bits(ppc_canon_bits(ppc_f32_bits(f))); }
/* PPC_MODE_CHECKED(): in a -DPPC_MODE_CHECK build, a plain form counts its call and whether the thread is outside
 * the sim's float mode (ppc_fp.c ppc_mode_bad keeps the first few callers). Nothing otherwise. */
#if defined(PPC_MODE_CHECK) && PPC_HOST_X86
extern uint64_t ppc_mode_check_n[2];
void ppc_mode_bad(void);
#define PPC_MODE_CHECKED()                                                                                             \
    do {                                                                                                               \
        uint32_t mode_;                                                                                                \
        __asm__ volatile("stmxcsr %0" : "=m"(mode_));                                                                  \
        __atomic_fetch_add(&ppc_mode_check_n[0], 1, __ATOMIC_RELAXED);                                                 \
        if (PPC_UNLIKELY((mode_ & 0xFFC0u) != 0x9FC0u))                                                                \
            ppc_mode_bad();                                                                                            \
    } while (0)
#else
#define PPC_MODE_CHECKED() ((void)0)
#endif
#if PPC_HOST_X86
/* The plain form: one subtraction of zero. Under the sim's mode a denormal operand counts as a signed zero (and
 * x - (+0) keeps the sign of a zero), a signalling NaN comes out quiet with its payload, anything else is itself:
 * the reference's widening and narrowing on every one of the 2^32 singles (t_fpx canon). The barrier keeps the
 * compiler from folding the subtraction away. */
PPC_INLINE float ppc_canon_plain(float f) {
    float z = 0.0f;
    PPC_BARRIER(z);
    PPC_MODE_CHECKED();
    return f - z;
}
#endif
#if PPC_PLAIN_FORMS
PPC_INLINE float ppc_canon(float f) { return ppc_canon_plain(f); }
#else
PPC_INLINE float ppc_canon(float f) { return ppc_canon_tested(f); }
#endif

/* psq_l / psq_st with GQR0 (plain floats), one lane, at p in retail memory (big-endian, ppc_mem.h): the value
 * goes through a register. lfs and stfs are sim_ldf / sim_stf: the bits, untouched. */
PPC_INLINE float ppc_psq_l(const float *p) { return ppc_canon(sim_ldf(p)); }
PPC_INLINE void ppc_psq_st(float *p, float f) { sim_stf(p, ppc_canon(f)); }


/* ---- out of line (ppc_fp.c) ---- */
float ppc_round_single_slow(double d);                     /* the narrowing, written out below FLT_MIN */
float ppc_fmadds_slow(float a, float b, float c);          /* the reference sequence of a*b+c */
float ppc_fmadds_d(double a, double c, double b);          /* fmadds, fmsubs on registers that hold doubles */
float ppc_fmsubs_d(double a, double c, double b);
double ppc_native_frsqrte(double x);                       /* the chip's estimate tables */
double ppc_native_fres(double x);
void ppc_fpenv_enter(void);                                /* MXCSR / FPCR for the sim thread */
void ppc_fpenv_leave(void);
int ppc_fpenv_ok(void);                                    /* 1 when the thread's mode is the sim's */

/* frsqrte, fres: the double in the register in, a double out (not a single: see ppc_fmuls_d). Inline names,
 * so that no symbol of this library collides with GXRuntime's interpreter in a program that links both. */
/* frsqrte's common case, a positive normal double (the matrix library's square roots and normalisations, ~1,100
 * a step of a 30-machine race), inline (render1-vk66): ppc_native_frsqrte's own computation for that case, the same
 * expressions on the same table, so the same bits by construction (and test/t_ops.c holds it to the reference); every
 * other input (zero, a denormal, negative, infinity, NaN) goes to it. A call there cost ~29 instructions and every
 * float the caller kept live across it. */
typedef struct {
    int32_t base, dec;
} ppc_estimate_t;
extern const ppc_estimate_t ppc_native_frsqrte_table[32];
PPC_INLINE double ppc_frsqrte(double x) {
    const uint64_t bits = ppc_f64_bits(x);
#if !defined(PPC_MTX_V0)   /* (a measuring build only: the call, as before) */
    if (__builtin_expect(bits - 0x0010000000000000ull < 0x7FE0000000000000ull, 1)) {   /* sign 0, exponent 1..0x7FE */
        const uint64_t mantissa = bits & 0x000FFFFFFFFFFFFFull;
        int64_t exponent = (int64_t)(bits & 0x7FF0000000000000ull);
        const uint64_t exponent_lsb = (uint64_t)exponent & 0x0010000000000000ull;
        exponent = ((int64_t)0x3FF0000000000000ull - (exponent - (int64_t)0x3FE0000000000000ull) / 2) &
                   (int64_t)0x7FF0000000000000ull;
        const uint32_t i = (uint32_t)((exponent_lsb | mantissa) >> 37);
        const ppc_estimate_t *e = &ppc_native_frsqrte_table[i / 2048u];
        return ppc_f64_from_bits((uint64_t)exponent | ((uint64_t)(e->base + e->dec * (int32_t)(i % 2048u)) << 26));
    }
#endif
    return ppc_native_frsqrte(x);
}
PPC_INLINE double ppc_fres(double x) { return ppc_native_fres(x); }

/* ---- narrowing and the four single operations ---- */

/* frsp, and the rounding of any double result to single. */
PPC_INLINE float ppc_frsp(double d) {
#if PPC_TINY_GUARD
    if (PPC_UNLIKELY(__builtin_fabs(d) < 0x1p-126))
        return ppc_round_single_slow(d);
#endif
    return (float)d;
}

PPC_INLINE float ppc_fadds(float a, float b) { return a + b; }
PPC_INLINE float ppc_fsubs(float a, float b) { return a - b; }
PPC_INLINE float ppc_fmuls(float a, float b) {
    float r = a * b;
#if PPC_TINY_GUARD
    if (PPC_UNLIKELY(__builtin_fabsf(r) <= 0x1p-126f) && a != 0.0f && b != 0.0f && r == r)
        return ppc_round_single_slow((double)ppc_canon_tested(a) * (double)ppc_canon_tested(b));
#endif
    return r;
}
PPC_INLINE float ppc_fdivs(float a, float b) {
    float r = a / b;
#if PPC_TINY_GUARD
    if (PPC_UNLIKELY(__builtin_fabsf(r) <= 0x1p-126f) && a != 0.0f && r == r)
        return ppc_round_single_slow((double)ppc_canon_tested(a) / (double)ppc_canon_tested(b));
#endif
    return r;
}

/* fmuls with a register that holds a double (only after frsqrte/fres or double code): the chip and Jit64 round
 * the multiplier frC to 25 bits first; the product of that and a 27-bit value is exact in double. */
PPC_INLINE double ppc_round25(double c) {
    uint64_t b = ppc_f64_bits(c);
    b = (b & 0xFFFFFFFFF8000000ull) + (b & 0x0000000008000000ull);
    return ppc_f64_from_bits(b);
}
PPC_INLINE float ppc_fmuls_d(double a, double c) { return ppc_frsp(a * ppc_round25(c)); }

/* ---- fused multiply-add: only where retail fuses ----
 * The tested form: fmaf is the single-precision instruction on both hosts. The reference (double FMA, Jit64's tie
 * correction, narrowing) equals it whenever the result is a normal number; a zero or denormal result (and on
 * AArch64 a flushed one) takes the reference sequence. A product with a zero factor cannot be tiny: no detour.
 * (On x86 under the sim's mode the detour never changes a bit: t_fpx. It stays for AArch64.) */
PPC_INLINE float ppc_fmadds_tested(float a, float b, float c) {
    float r = __builtin_fmaf(a, b, c);
    if (PPC_UNLIKELY((ppc_f32_bits(r) & 0x7F800000u) == 0) && a != 0.0f && b != 0.0f)
        return ppc_fmadds_slow(a, b, c);
    return r;
}
/* fmsubs: the addend's negation belongs to the fused operation (x86's fmsub, AArch64's fnmsub), as in the
 * reference: a NaN addend keeps its sign. fnmadds / fnmsubs negate the finished result as an operation of
 * its own, NaN included. (The tested form leaves the instruction's form to the compiler, so which NaN's sign
 * survives is its choice; the plain form writes the reference's instruction.) */
PPC_INLINE float ppc_fmsubs_tested(float a, float b, float c) { return ppc_fmadds_tested(a, b, -c); }
#if PPC_HOST_X86 && defined(__FMA__)
/* The plain forms: the single-precision fused instruction alone, as the reference's double one is written
 * (vfmadd213 / vfmsub213, frA the destination). Under the sim's mode it is the reference on every input, a zero, a
 * tiny result and a NaN's bits included (t_fpx: every triple of 390 special singles and built sweeps by the billion,
 * the four operations; the packed instructions lane by lane). */
PPC_INLINE float ppc_fmadds_plain(float a, float b, float c) {
    PPC_MODE_CHECKED();
    __asm__("vfmadd213ss %2, %1, %0" : "+x"(a) : "x"(b), "x"(c));
    return a;
}
PPC_INLINE float ppc_fmsubs_plain(float a, float b, float c) {
    PPC_MODE_CHECKED();
    __asm__("vfmsub213ss %2, %1, %0" : "+x"(a) : "x"(b), "x"(c));
    return a;
}
#endif
#if PPC_PLAIN_FORMS
PPC_INLINE float ppc_fmadds(float a, float b, float c) { return ppc_fmadds_plain(a, b, c); }
PPC_INLINE float ppc_fmsubs(float a, float b, float c) { return ppc_fmsubs_plain(a, b, c); }
#else
PPC_INLINE float ppc_fmadds(float a, float b, float c) { return ppc_fmadds_tested(a, b, c); }
PPC_INLINE float ppc_fmsubs(float a, float b, float c) { return ppc_fmsubs_tested(a, b, c); }
#endif
PPC_INLINE float ppc_fnmadds(float a, float b, float c) {
    float r = ppc_fmadds(a, b, c);
    PPC_BARRIER(r);
    return -r;
}
PPC_INLINE float ppc_fnmsubs(float a, float b, float c) {
    float r = ppc_fmsubs(a, b, c);
    PPC_BARRIER(r);
    return -r;
}

/* fmadds / fmsubs where a register holds a double that is no single (retail: an addend made by fmul): the
 * reference sequence on the doubles, frA * frC +- frB, frC rounded to 25 bits: ppc_fmadds_d, ppc_fmsubs_d. */
/* ---- MWCC's comparison sense ----
 * MWCC compiles some comparisons as the branch around the code: "fcmpo; blt skip" for a >= b, "fcmpo; bgt skip"
 * for a <= b. Unordered (a NaN) sets neither LT nor GT, so such a test is TRUE on a NaN, where C's >= and <= are
 * false. Where the assembly has that form, the C must say so: ppc_nlt (not less), ppc_ngt (not greater). (Where
 * MWCC used cror for >=, plain C is right; the assembly decides, site by site.) */
PPC_INLINE int ppc_nlt(double a, double b) { return !(a < b); }
PPC_INLINE int ppc_ngt(double a, double b) { return !(a > b); }

/* ---- double-precision fused operations (MWCC's __fmadd, __fmsub, __fnmadd, __fnmsub and contracted double
 * a*b + c): the host's double FMA, as the reference (no 25-bit multiplier, no tie correction: the result is
 * double). fmsub's negation belongs to the fused operation; fnm* negate the finished result. ---- */
PPC_INLINE double ppc_fmadd(double a, double b, double c) { return __builtin_fma(a, b, c); }
PPC_INLINE double ppc_fmsub(double a, double b, double c) { return __builtin_fma(a, b, -c); }
PPC_INLINE double ppc_fnmadd(double a, double b, double c) {
    double r = __builtin_fma(a, b, c);
    PPC_BARRIER(r);
    return -r;
}
PPC_INLINE double ppc_fnmsub(double a, double b, double c) {
    double r = __builtin_fma(a, b, -c);
    PPC_BARRIER(r);
    return -r;
}

/* ---- sign operations (bit operations in the chip: no rounding, no flush) ----
 * ppc_fabs and ppc_fnabs are MWCC's __fabs and __fnabs: double in, double out. ppc_fabsf / ppc_fnabsf are the
 * same on a single (a float passed to the double form would be widened, which zeroes a denormal under DAZ and
 * quiets a signalling NaN). */
PPC_INLINE double ppc_fabs(double f) { return __builtin_fabs(f); }
PPC_INLINE double ppc_fnabs(double f) { return -__builtin_fabs(f); }
PPC_INLINE float ppc_fabsf(float f) { return __builtin_fabsf(f); }
PPC_INLINE float ppc_fnabsf(float f) { return -__builtin_fabsf(f); }
/* fneg flips the sign bit, of a NaN too; the barrier keeps the compiler from folding the negation into the next
 * operation (an fnmadd, a negated product), which is exact for numbers but changes the sign of a NaN */
PPC_INLINE float ppc_fneg(float f) {
    float r = -f;
    PPC_BARRIER(r);
    return r;
}

/* ---- float to integer ----
 * fctiwz: truncation; Jit64 clamps the top (minsd with 2147483647.0) and x86 gives 0x80000000 below the range
 * and for a NaN. Written out so that no host conversion rule is used. */
PPC_INLINE int32_t ppc_fctiwz(double x) {
    if (PPC_UNLIKELY(!(x < 2147483647.0)))
        return x != x ? INT32_MIN : INT32_MAX;
    if (PPC_UNLIKELY(!(x > -2147483649.0)))
        return INT32_MIN;
    return (int32_t)x;
}
/* MWCC's float to unsigned 32 (the runtime's __cvt_fp2unsigned, 0x80079764): below 0 (and -0) is 0; 2^32 and
 * above, and a NaN, 0xFFFFFFFF; else truncation, through 2^31 by a subtraction. */
PPC_INLINE uint32_t ppc_cvt_fp2unsigned(double x) {
    if (x < 0.0)
        return 0u;
    if (!(x < 4294967296.0))
        return 0xFFFFFFFFu;
    if (x < 2147483648.0)
        return (uint32_t)ppc_fctiwz(x);
    return (uint32_t)ppc_fctiwz(x - 2147483648.0) + 0x80000000u;
}
/* fctiw under round-to-nearest (ties to even). */
PPC_INLINE int32_t ppc_fctiw(double x) {
    if (PPC_UNLIKELY(!(x < 2147483647.0)))
        return x != x ? INT32_MIN : INT32_MAX;
    if (PPC_UNLIKELY(!(x >= -2147483648.5)))
        return INT32_MIN;
    return (int32_t)__builtin_rint(x);
}
/* fctiw between `mtfsb1 30; mtfsb1 31` and the FPSCR's restore: round toward minus infinity (the game's floor;
 * the decomp's fpscr_floor / fpscr_floorf). */
PPC_INLINE int32_t ppc_fctiw_floor(double x) {
    if (PPC_UNLIKELY(!(x < 2147483647.0)))
        return x != x ? INT32_MIN : INT32_MAX;
    if (PPC_UNLIKELY(!(x >= -2147483648.0)))
        return INT32_MIN;
    return (int32_t)__builtin_floor(x);
}

/* ---- integers ---- */
PPC_INLINE uint32_t ppc_rotl32(uint32_t x, unsigned sh) { sh &= 31u; return sh ? (x << sh) | (x >> (32u - sh)) : x; }
PPC_INLINE uint32_t ppc_mask(unsigned mb, unsigned me) {
    uint32_t a = 0xFFFFFFFFu >> (mb & 31u), b = 0xFFFFFFFFu << (31u - (me & 31u));
    return (mb & 31u) <= (me & 31u) ? (a & b) : (a | b);
}
PPC_INLINE uint32_t ppc_rlwinm(uint32_t x, unsigned sh, unsigned mb, unsigned me) {
    return ppc_rotl32(x, sh) & ppc_mask(mb, me);
}
PPC_INLINE uint32_t ppc_rlwnm(uint32_t x, uint32_t sh, unsigned mb, unsigned me) {
    return ppc_rotl32(x, sh & 31u) & ppc_mask(mb, me);
}
PPC_INLINE uint32_t ppc_rlwimi(uint32_t a, uint32_t s, unsigned sh, unsigned mb, unsigned me) {
    uint32_t m = ppc_mask(mb, me);
    return (a & ~m) | (ppc_rotl32(s, sh) & m);
}
PPC_INLINE uint32_t ppc_cntlzw(uint32_t x) { return x ? (uint32_t)__builtin_clz(x) : 32u; }
/* MWCC's __abs: wraps (the most negative stays itself) */
PPC_INLINE int32_t ppc_abs(int32_t x) { return x < 0 ? (int32_t)(0u - (uint32_t)x) : x; }
/* lwbrx / lhbrx / stwbrx / sthbrx: the bytes of a word (halfword) in retail memory in the other order. Memory is
 * big-endian (ppc_mem.h), so the byte-reversed load is the little-endian reading of the bytes: the swap of
 * sim_ld32's value. base + offset as MWCC's intrinsics take them. */
PPC_INLINE uint32_t ppc_lwbrx(const void *base, int32_t off) { return __builtin_bswap32(sim_ld32((const uint8_t *)base + off)); }
PPC_INLINE uint16_t ppc_lhbrx(const void *base, int32_t off) { return __builtin_bswap16(sim_ld16((const uint8_t *)base + off)); }
PPC_INLINE void ppc_stwbrx(uint32_t v, void *base, int32_t off) { sim_st32((uint8_t *)base + off, __builtin_bswap32(v)); }
PPC_INLINE void ppc_sthbrx(uint16_t v, void *base, int32_t off) { sim_st16((uint8_t *)base + off, __builtin_bswap16(v)); }
/* slw / srw / sraw: a 6-bit count, 32..63 shifts everything out */
PPC_INLINE uint32_t ppc_slw(uint32_t x, uint32_t n) { n &= 63u; return n > 31u ? 0u : x << n; }
PPC_INLINE uint32_t ppc_srw(uint32_t x, uint32_t n) { n &= 63u; return n > 31u ? 0u : x >> n; }
PPC_INLINE int32_t ppc_sraw(int32_t x, uint32_t n) { n &= 63u; return n > 31u ? (x < 0 ? -1 : 0) : (int32_t)(x >> n); }
/* divw / divwu, and MWCC's remainder after them (divw, mullw, subf): the console gives a value where C traps or is
 * undefined. divw by 0, or of the least int by -1: -1 for a negative dividend, else 0 (the recompiler's and Dolphin's
 * reading of the hardware); divwu by 0: 0. The remainder is the dividend less quotient times divisor, wrapping (by 0:
 * the dividend). */
PPC_INLINE int32_t ppc_divw(int32_t a, int32_t b)
{
    return (b == 0 || ((uint32_t)a == 0x80000000u && b == -1)) ? (a < 0 ? -1 : 0) : a / b;
}
PPC_INLINE uint32_t ppc_divwu(uint32_t a, uint32_t b) { return b == 0 ? 0u : a / b; }
PPC_INLINE int32_t ppc_modw(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)ppc_divw(a, b) * (uint32_t)b); }
PPC_INLINE uint32_t ppc_modwu(uint32_t a, uint32_t b) { return a - ppc_divwu(a, b) * b; }

#ifdef __cplusplus
}
#endif
#endif /* PICONET_PPC_OPS_H */
