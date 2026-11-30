/* ppc_fp.c: the out-of-line parts of ppc_ops.h: the rare-case sequences, the estimate tables, the float mode.
 *
 * The estimate tables and their two functions follow GXRuntime's cpu_interpreter_float.c / _table.c (which
 * follow Dolphin's; GPL-3.0-or-later, as this repository). They are integer code: the same on every host. */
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

/* Jit64's correction of a fused double result that lies exactly between two singles. */
static double fma_tie_fix(double r, double a, double c, double b) {
    double t4 = r - b;
    double t5 = r - t4;
    double t7 = __builtin_fma(a, c, -t4);
    double t8 = t5 - b;
    double t9 = t7 - t8;
    uint64_t rb = ppc_f64_bits(r), eb = ppc_f64_bits(t9);
    int64_t adjust = (t9 == 0.0 || t9 != t9) ? 0 : (((int64_t)(eb ^ rb) >> 63) | 1);
    return ppc_f64_from_bits(rb + (uint64_t)adjust);
}

/* fmadds as the reference computes it: the operands widened (a denormal is zero under NI), one fused
 * operation in double, the tie correction, the narrowing. */
__attribute__((noinline, cold)) float ppc_fmadds_slow(float a, float b, float c) {
    double da = (double)ppc_canon_tested(a), db = (double)ppc_canon_tested(b), dc = (double)ppc_canon_tested(c);
    double r = __builtin_fma(da, db, dc);
    if ((ppc_f64_bits(r) & 0x1FFFFFFFu) == 0x10000000u)
        r = fma_tie_fix(r, da, db, dc);
    return ppc_round_single_slow(r);
}

/* The same on doubles: frA * frC + frB with frC rounded to 25 bits (the identity on a single). */
float ppc_fmadds_d(double a, double c, double b) {
    c = ppc_round25(c);
    double r = __builtin_fma(a, c, b);
    if ((ppc_f64_bits(r) & 0x1FFFFFFFu) == 0x10000000u)
        r = fma_tie_fix(r, a, c, b);
    return ppc_round_single_slow(r);
}
/* frA * frC - frB: the host's fused subtract, as in the reference (a NaN frB keeps its sign on x86) */
float ppc_fmsubs_d(double a, double c, double b) {
    c = ppc_round25(c);
    double r = __builtin_fma(a, c, -b);
    if ((ppc_f64_bits(r) & 0x1FFFFFFFu) == 0x10000000u)
        r = fma_tie_fix(r, a, c, -b);
    return ppc_round_single_slow(r);
}

typedef ppc_estimate_t Estimate;   /* (ppc_ops.h: frsqrte's table is read by its inline common path too) */

const Estimate ppc_native_frsqrte_table[32] = {
    {0x1a7e800, -0x568}, {0x17cb800, -0x4f3}, {0x1552800, -0x48d}, {0x130c000, -0x435},
    {0x10f2000, -0x3e7}, {0x0eff000, -0x3a2}, {0x0d2e000, -0x365}, {0x0b7c000, -0x32e},
    {0x09e5000, -0x2fc}, {0x0867000, -0x2d0}, {0x06ff000, -0x2a8}, {0x05ab800, -0x283},
    {0x046a000, -0x261}, {0x0339800, -0x243}, {0x0218800, -0x226}, {0x0105800, -0x20b},
    {0x3ffa000, -0x7a4}, {0x3c29000, -0x700}, {0x38aa000, -0x670}, {0x3572000, -0x5f2},
    {0x3279000, -0x584}, {0x2fb7000, -0x524}, {0x2d26000, -0x4cc}, {0x2ac0000, -0x47e},
    {0x2881000, -0x43a}, {0x2665000, -0x3fa}, {0x2468000, -0x3c2}, {0x2287000, -0x38e},
    {0x20c1000, -0x35e}, {0x1f12000, -0x332}, {0x1d79000, -0x30a}, {0x1bf4000, -0x2e6},
};

static const Estimate fres_table[32] = {
    {0x7ff800, 0x3e1}, {0x783800, 0x3a7}, {0x70ea00, 0x371}, {0x6a0800, 0x340},
    {0x638800, 0x313}, {0x5d6200, 0x2ea}, {0x579000, 0x2c4}, {0x520800, 0x2a0},
    {0x4cc800, 0x27f}, {0x47ca00, 0x261}, {0x430800, 0x245}, {0x3e8000, 0x22a},
    {0x3a2c00, 0x212}, {0x360800, 0x1fb}, {0x321400, 0x1e5}, {0x2e4a00, 0x1d1},
    {0x2aa800, 0x1be}, {0x272c00, 0x1ac}, {0x23d600, 0x19b}, {0x209e00, 0x18b},
    {0x1d8800, 0x17c}, {0x1a9000, 0x16e}, {0x17ae00, 0x15b}, {0x14f800, 0x15b},
    {0x124400, 0x143}, {0x0fbe00, 0x143}, {0x0d3800, 0x12d}, {0x0ade00, 0x12d},
    {0x088400, 0x11a}, {0x065000, 0x11a}, {0x041c00, 0x108}, {0x020c00, 0x106},
};

/* frsqrte: the double in the register in, a double out (27 significant bits: see ppc_fmuls_d). */
double ppc_native_frsqrte(double value) {
    uint64_t bits = ppc_f64_bits(value);
    uint64_t mantissa = bits & 0x000FFFFFFFFFFFFFull;
    uint64_t sign = bits & 0x8000000000000000ull;
    int64_t exponent = (int64_t)(bits & 0x7FF0000000000000ull);

    /* the module's runtime tests "value == 0.0" as a float compare: under NI (denormals-are-zero) a double
     * denormal takes this exit too, with its fraction left in (no single widens to such a double) */
    if (exponent == 0 && (PPC_NI || mantissa == 0))
        return ppc_f64_from_bits(bits | 0x7FF0000000000000ull);
    if (exponent == (int64_t)0x7FF0000000000000ull) {
        if (mantissa == 0)
            return sign ? ppc_f64_from_bits(0x7FF8000000000000ull) : 0.0;
        return ppc_f64_from_bits(bits | 0x0008000000000000ull);
    }
    if (sign)
        return ppc_f64_from_bits(0x7FF8000000000000ull);
    if (exponent == 0) {
        do {
            exponent -= (int64_t)0x0010000000000000ull;
            mantissa <<= 1;
        } while ((mantissa & 0x0010000000000000ull) == 0);
        mantissa &= 0x000FFFFFFFFFFFFFull;
        exponent += (int64_t)0x0010000000000000ull;
    }
    uint64_t exponent_lsb = (uint64_t)exponent & 0x0010000000000000ull;
    exponent = ((int64_t)0x3FF0000000000000ull - (exponent - (int64_t)0x3FE0000000000000ull) / 2) &
               (int64_t)0x7FF0000000000000ull;
    uint32_t i = (uint32_t)((exponent_lsb | mantissa) >> 37);
    const Estimate *e = &ppc_native_frsqrte_table[i / 2048u];
    return ppc_f64_from_bits((uint64_t)exponent | ((uint64_t)(e->base + e->dec * (int32_t)(i % 2048u)) << 26));
}

/* fres */
double ppc_native_fres(double value) {
    uint64_t bits = ppc_f64_bits(value);
    uint64_t mantissa = bits & 0x000FFFFFFFFFFFFFull;
    uint64_t sign = bits & 0x8000000000000000ull;
    uint64_t exponent = bits & 0x7FF0000000000000ull;

    if (exponent == 0 && (PPC_NI || mantissa == 0)) /* as in frsqrte */
        return ppc_f64_from_bits(bits | 0x7FF0000000000000ull);
    if (exponent == 0x7FF0000000000000ull) {
        if (mantissa == 0)
            return ppc_f64_from_bits(sign);
        return ppc_f64_from_bits(bits | 0x0008000000000000ull);
    }
    if (exponent < (895ull << 52))
        return ppc_f64_from_bits(sign | 0x47EFFFFFE0000000ull);
    if (exponent >= (1149ull << 52))
        return ppc_f64_from_bits(sign);
    exponent = 0x7FD0000000000000ull - exponent;
    uint32_t i = (uint32_t)(mantissa >> 37);
    const Estimate *e = &fres_table[i / 1024u];
    return ppc_f64_from_bits(sign | exponent | ((uint64_t)(e->base - (e->dec * (int32_t)(i % 1024u) + 1) / 2) << 29));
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
