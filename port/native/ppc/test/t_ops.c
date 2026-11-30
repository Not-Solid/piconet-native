/* t_ops.c: the helpers of ppc_ops.h against the reference sequences, written here with the x86 instructions
 * the recompiled game uses (Jit64's scheme: every single operation in double under the live MXCSR, cvtsd2ss,
 * cvtss2sd again for the register), under the sim's MXCSR. The reference sequences are those of the spike's
 * native_9dfb8.c, which the game gates held. Built twice (build.sh): plain, and with the AArch64 guards.
 *   t_ops N FILTER SEED */
#include "harness.h"
#include <immintrin.h>

double ppc_approx_rsqrt(double);       /* GXRuntime's, which the recompiled game calls */
double ppc_approx_reciprocal(double);

/* ---- the reference ---- */
static inline double ref_widen(float f) { return _mm_cvtsd_f64(_mm_cvtss_sd(_mm_setzero_pd(), _mm_set_ss(f))); }
static inline float ref_narrow(double d) { return _mm_cvtss_f32(_mm_cvtsd_ss(_mm_setzero_ps(), _mm_set_sd(d))); }
/* a single result: what cvtsd2ss leaves under the sim's MXCSR */
static inline uint32_t ref_result(double d) { return fbits(ref_narrow(d)); }

__attribute__((noinline)) static double ref_tie_fix(double r, double a, double c, double b) {
    double t4 = r - b, t5 = r - t4;
    double t7 = _mm_cvtsd_f64(_mm_fmadd_sd(_mm_set_sd(a), _mm_set_sd(c), _mm_set_sd(-t4)));
    double t8 = t5 - b, t9 = t7 - t8;
    uint64_t rb = dbits(r), eb = dbits(t9);
    int64_t adjust = (t9 == 0.0 || t9 != t9) ? 0 : (((int64_t)(eb ^ rb) >> 63) | 1);
    return bitsd(rb + (uint64_t)adjust);
}
/* sub: the fmsub instruction itself, as the chunks have it (a NaN addend keeps its sign) */
__attribute__((noinline)) static double ref_fma(float a, float b, float c, int sub) {
    double da = ref_widen(a), db = ref_widen(b), dc = ref_widen(c);
    double r = da;
    if (sub)
        __asm__("vfmsub213sd %2, %1, %0" : "+x"(r) : "x"(db), "x"(dc));
    else
        __asm__("vfmadd213sd %2, %1, %0" : "+x"(r) : "x"(db), "x"(dc));
    if ((dbits(r) & 0x1FFFFFFFu) == 0x10000000u)
        r = ref_tie_fix(r, da, db, sub ? -dc : dc);
    return r;
}
__attribute__((noinline)) static int32_t ref_cvt_mode(double x, uint32_t mxcsr) {
    volatile double v = x;
    _mm_setcsr(mxcsr);
    int32_t r = _mm_cvtsd_si32(_mm_min_sd(_mm_set_sd(2147483647.0), _mm_set_sd(v)));
    _mm_setcsr(SIM_MXCSR);
    return r;
}

static int bad;
static void check(uint32_t ref, float got, const char *what, float a, float b, float c) {
    uint32_t g = fbits(got);
    if (g == ref)
        return;
    host_mode();
    fail_head();
    if (failures < 20)
        printf("  %s(%08x, %08x, %08x): reference %08x, helper %08x\n", what, fbits(a), fbits(b), fbits(c), ref, g);
    bad = 1;
    sim_mode();
}

/* operands that make tiny, tie and cancelling results likely */
static void fma_operands(float *a, float *b, float *c) {
    *a = any_float();
    *b = any_float();
    *c = any_float();
    switch (r32() % 8) {
    case 0: /* a product near FLT_MIN */
        *a = bitsf((r32() & 0x80000000u) | ((r32() % 120u + 1u) << 23) | (r32() & 0x007FFFFFu));
        *b = bitsf((r32() & 0x80000000u) | ((128u - ((fbits(*a) >> 23) & 0xFFu) + r32() % 3u) << 23) | (r32() & 0x007FFFFFu));
        *c = r32() % 3 ? bitsf((r32() & 0x80000000u) | (r32() % 0x01800000u)) : 0.0f;
        break;
    case 1: /* the sum cancels the product: c = -(a*b) rounded, or its neighbours */
        *a = usual_float();
        *b = usual_float();
        *c = bitsf(fbits(-(*a * *b)) + r32() % 5u - 2u);
        break;
    case 2: /* few significant bits: exact ties between singles in the double result */
        *a = bitsf((fbits(usual_float()) & 0xFFFFF000u));
        *b = bitsf((fbits(usual_float()) & 0xFFFFF000u));
        *c = bitsf((fbits(*a * *b) & 0xFF800000u) - (r32() % 26u << 23) + (r32() % 3u));
        break;
    case 3: /* an overflowing product */
        *a = bitsf((r32() & 0x80000000u) | (0x5F000000u + r32() % 0x20000000u));
        *b = bitsf((r32() & 0x80000000u) | (0x5F000000u + r32() % 0x20000000u));
        break;
    default: break;
    }
}

static void t_fmadds(void) {
    float a, b, c;
    fma_operands(&a, &b, &c);
    check(ref_result(ref_fma(a, b, c, 0)), ppc_fmadds(a, b, c), "fmadds", a, b, c);
}
static void t_fmsubs(void) {
    float a, b, c;
    fma_operands(&a, &b, &c);
    check(ref_result(ref_fma(a, b, c, 1)), ppc_fmsubs(a, b, c), "fmsubs", a, b, c);
}
static void t_fnmadds(void) {
    float a, b, c;
    fma_operands(&a, &b, &c);
    check(ref_result(-ref_fma(a, b, c, 0)), ppc_fnmadds(a, b, c), "fnmadds", a, b, c);
}
static void t_fnmsubs(void) {
    float a, b, c;
    fma_operands(&a, &b, &c);
    check(ref_result(-ref_fma(a, b, c, 1)), ppc_fnmsubs(a, b, c), "fnmsubs", a, b, c);
}
static void two_operands(float *a, float *b, int quotient) {
    *a = any_float();
    *b = any_float();
    if (r32() % 4 == 0) { /* a result near FLT_MIN */
        uint32_t ea = r32() % 200u + 30u;
        *a = bitsf((r32() & 0x80000000u) | (ea << 23) | (r32() & 0x007FFFFFu));
        uint32_t eb = quotient ? ea + 126u + r32() % 3u - 1u : 128u - ea + r32() % 3u;
        if (eb >= 1u && eb <= 254u)
            *b = bitsf((r32() & 0x80000000u) | (eb << 23) | (r32() & 0x007FFFFFu));
    }
}
static void t_fmuls(void) {
    float a, b;
    two_operands(&a, &b, 0);
    check(ref_result(ref_widen(a) * ref_widen(b)), ppc_fmuls(a, b), "fmuls", a, b, 0);
}
static void t_fdivs(void) {
    float a, b;
    two_operands(&a, &b, 1);
    check(ref_result(ref_widen(a) / ref_widen(b)), ppc_fdivs(a, b), "fdivs", a, b, 0);
}
static void t_fadds(void) {
    float a = any_float(), b = any_float();
    if (r32() % 4 == 0)
        b = bitsf((fbits(a) ^ 0x80000000u) + r32() % 9u - 4u);
    check(ref_result(ref_widen(a) + ref_widen(b)), ppc_fadds(a, b), "fadds", a, b, 0);
    check(ref_result(ref_widen(a) - ref_widen(b)), ppc_fsubs(a, b), "fsubs", a, b, 0);
}
static void t_frsp(void) {
    double d;
    switch (r32() % 4) {
    case 0: d = bitsd(rnd()); break;
    case 1: d = bitsd(0x380FFFFF00000000ull + (rnd() % 0x200000000ull)) * (r32() & 1 ? 1 : -1); break; /* around FLT_MIN */
    case 2: d = (double)any_float() * (1.0 + (unit() - 0.5) * 1e-7); break;
    default: d = bitsd(0x36A0000000000000ull + rnd() % 0x0170000000000000ull) * (r32() & 1 ? 1 : -1); break; /* 2^-149..2^-126 */
    }
    if (d != d)
        d = (double)bitsf(case_nan);
    uint32_t ref = ref_result(d), got = fbits(ppc_frsp(d));
    if (ref != got) {
        host_mode();
        fail_head();
        printf("  frsp(%016llx): reference %08x, helper %08x\n", (unsigned long long)dbits(d), ref, got);
        bad = 1;
        sim_mode();
    }
}
/* The out-of-line sequences on every input, not only where a host needs them: their code uses no host flush
 * rule below FLT_MIN, so agreement here is what an AArch64 build relies on. */
static void t_slow_paths(void) {
    float a, b, c;
    fma_operands(&a, &b, &c);
    check(ref_result(ref_fma(a, b, c, 0)), ppc_fmadds_slow(a, b, c), "fmadds (slow sequence)", a, b, c);
    two_operands(&a, &b, 0);
    if (a == a && b == b)
        check(ref_result(ref_widen(a) * ref_widen(b)), ppc_round_single_slow((double)ppc_canon_tested(a) * (double)ppc_canon_tested(b)),
              "product (slow narrowing)", a, b, 0);
    two_operands(&a, &b, 1);
    if (a == a && b == b && ppc_canon_tested(b) != 0.0f)
        check(ref_result(ref_widen(a) / ref_widen(b)), ppc_round_single_slow((double)ppc_canon_tested(a) / (double)ppc_canon_tested(b)),
              "quotient (slow narrowing)", a, b, 0);
    double d = bitsd(0x36A0000000000000ull + rnd() % 0x0180000000000000ull) * (r32() & 1 ? 1 : -1);
    if (r32() % 4 == 0)
        d = bitsd(0x380FFFFF00000000ull + (rnd() % 0x200000000ull));
    check(ref_result(d), ppc_round_single_slow(d), "narrowing (slow)", (float)d, 0, 0);
}
/* fmadds / fmsubs on registers holding doubles (ppc_fmadds_d, ppc_fmsubs_d): the double FMA of frA, frC rounded to
 * 25 bits, and frB; the tie correction; the narrowing. Half the cases are built to be a tie between two
 * singles in the double result with a nonzero error below it (Jit64's correction decides those): frA and frC
 * just off 1, frB the rest of a midpoint far above, everything scaled by one power of two. */
__attribute__((noinline)) static double ref_fma_d(double a, double c, double b, int sub) {
    uint64_t cb = dbits(c);
    c = bitsd((cb & 0xFFFFFFFFF8000000ull) + (cb & 0x0000000008000000ull));
    double r = a;
    if (sub)
        __asm__("vfmsub213sd %2, %1, %0" : "+x"(r) : "x"(c), "x"(b));
    else
        __asm__("vfmadd213sd %2, %1, %0" : "+x"(r) : "x"(c), "x"(b));
    if ((dbits(r) & 0x1FFFFFFFu) == 0x10000000u)
        r = ref_tie_fix(r, a, c, sub ? -b : b);
    return r;
}
static long ties_made;
static void fma_d_operands(double *a, double *c, double *b, int sub) {
    if (r32() % 2) {
        *a = (double)any_float() * (r32() % 4 ? 1.0 : 1.0 + (unit() - 0.5) * 1e-9);
        *c = (double)any_float() * (r32() % 4 ? 1.0 : 1.0 + (unit() - 0.5) * 1e-9);
        *b = (double)any_float() * (r32() % 2 ? 1.0 : 1.0 + (unit() - 0.5) * 1e-9);
        if (*a != *a) *a = (double)bitsf(case_nan);
        if (*c != *c) *c = (double)bitsf(case_nan);
        if (*b != *b) *b = (double)bitsf(case_nan);
        return;
    }
    /* x = 1 + i 2^-23, y = 1 +- j 2^-23 (or 2^-24 below 1): x y = 1 + s + e, e = +-i j 2^-46 (2^-47) */
    int i = 1 + (int)(r32() % 5u), j = 1 + (int)(r32() % 5u), below = r32() % 2;
    double x = 1.0 + i * 0x1p-23, y = below ? 1.0 - j * 0x1p-24 : 1.0 + j * 0x1p-23;
    double s = below ? i * 0x1p-23 - j * 0x1p-24 : (i + j) * 0x1p-23;
    /* a single midpoint T of magnitude 2^12..2^20: half an ulp there is 2^-41 or more, above |e| */
    int ex = 12 + (int)(r32() % 9u);
    double t = (double)bitsf(((uint32_t)(127 + ex) << 23) | (r32() & 0x007FFFFFu)) + __builtin_ldexp(1.0, ex - 24);
    double rest = t - (1.0 + s); /* exact: bits from 2^20 down to 2^-24 */
    double k = __builtin_ldexp(1.0, (int)(r32() % 61u) - 30), sg = r32() % 2 ? 1.0 : -1.0;
    *a = sg * x * k;
    *c = y;
    *b = (sub ? -rest : rest) * sg * k;
    if (r32() % 2) { double tmp = *a; *a = sg * y * k; *c = tmp / (sg * k); }
    ties_made++;
}
static void check_d(uint32_t ref, float got, const char *what, double a, double c, double b) {
    uint32_t g = fbits(got);
    if (g == ref)
        return;
    host_mode();
    fail_head();
    if (failures < 20)
        printf("  %s(%a, %a, %a): reference %08x, helper %08x\n", what, a, c, b, ref, g);
    bad = 1;
    sim_mode();
}
static void t_fmadds_d(void) {
    double a, c, b;
    fma_d_operands(&a, &c, &b, 0);
    check_d(ref_result(ref_fma_d(a, c, b, 0)), ppc_fmadds_d(a, c, b), "fmadds (double operands)", a, c, b);
}
static void t_fmsubs_d(void) {
    double a, c, b;
    fma_d_operands(&a, &c, &b, 1);
    check_d(ref_result(ref_fma_d(a, c, b, 1)), ppc_fmsubs_d(a, c, b), "fmsubs (double operands)", a, c, b);
}

/* the double-precision fused operations (fmadd, fmsub, fnmadd, fnmsub): the host FMA on the registers; fmsub is
 * the fused subtract itself (a NaN addend keeps its sign), fnm* negate the result after (an xor of the sign, a
 * NaN too); no 25-bit rounding and no tie correction (the result stays double). As the machine code of chunk
 * 8005DCEC has them (fnmsub at 8005E52C: vfmsub132sd, then vxorpd with the sign mask). */
__attribute__((noinline)) static double ref_fma_dd(double a, double c, double b, int sub, int neg) {
    double r = a;
    if (sub)
        __asm__("vfmsub213sd %2, %1, %0" : "+x"(r) : "x"(c), "x"(b));
    else
        __asm__("vfmadd213sd %2, %1, %0" : "+x"(r) : "x"(c), "x"(b));
    return neg ? bitsd(dbits(r) ^ 0x8000000000000000ull) : r;
}
static double dd_operand(void) {
    switch (r32() % 8) {
    case 0: return bitsd(rnd());                                                       /* any bits */
    case 1: return bitsd(rnd() & 0x800FFFFFFFFFFFFFull);                               /* double denormals */
    case 2: return bitsd((rnd() & 0x800FFFFFFFFFFFFFull) | (uint64_t)(r32() % 40u + 1u) << 52); /* tiny */
    case 3: return (double)any_float();
    default: return (unit() * 2 - 1) * __builtin_ldexp(1.0, (int)(r32() % 64u) - 32);
    }
}
static void dd_operands(double *a, double *c, double *b) {
    *a = dd_operand(), *c = dd_operand(), *b = dd_operand();
    if (r32() % 3 == 0) /* the sum cancels the product, to the last bits */
        *b = bitsd(dbits(-(*a * *c)) + (uint64_t)(int64_t)(int)(r32() % 5u - 2u));
    if (*a != *a) *a = (double)bitsf(case_nan);
    if (*c != *c) *c = (double)bitsf(case_nan);
    if (*b != *b && r32() % 2) *b = (double)bitsf(case_nan);
}
static void check_dd(double ref, double got, const char *what, double a, double c, double b) {
    if (dbits(ref) == dbits(got))
        return;
    /* two different NaN operands: which one comes out is the host's choice by operand order (ppc_ops.h) */
    if (ref != ref && got != got && b != b && (a != a || c != c) && dbits(b) != dbits(a != a ? a : c)) {
        nan_choice++;
        return;
    }
    host_mode();
    fail_head();
    if (failures < 20)
        printf("  %s(%a, %a, %a): reference %016llx, helper %016llx\n", what, a, c, b, (unsigned long long)dbits(ref),
               (unsigned long long)dbits(got));
    bad = 1;
    sim_mode();
}
static void t_fmadd(void) { double a, c, b; dd_operands(&a, &c, &b); check_dd(ref_fma_dd(a, c, b, 0, 0), ppc_fmadd(a, c, b), "fmadd", a, c, b); }
static void t_fmsub(void) { double a, c, b; dd_operands(&a, &c, &b); check_dd(ref_fma_dd(a, c, b, 1, 0), ppc_fmsub(a, c, b), "fmsub", a, c, b); }
static void t_fnmadd(void) { double a, c, b; dd_operands(&a, &c, &b); check_dd(ref_fma_dd(a, c, b, 0, 1), ppc_fnmadd(a, c, b), "fnmadd", a, c, b); }
static void t_fnmsub(void) { double a, c, b; dd_operands(&a, &c, &b); check_dd(ref_fma_dd(a, c, b, 1, 1), ppc_fnmsub(a, c, b), "fnmsub", a, c, b); }
/* fabs / fnabs: the sign bit set or cleared, on doubles and singles, NaNs and denormals untouched */
static void t_fabs(void) {
    double d = dd_operand();
    if (r32() % 4 == 0) d = bitsd(rnd() | 0x7FF0000000000000ull); /* NaNs of any payload, signalling ones too */
    float f = r32() % 2 ? any_float() : bitsf(r32());
    uint64_t db = dbits(d) & 0x7FFFFFFFFFFFFFFFull;
    uint32_t fb = fbits(f) & 0x7FFFFFFFu;
    if (dbits(ppc_fabs(d)) != db || dbits(ppc_fnabs(d)) != (db | 0x8000000000000000ull) || fbits(ppc_fabsf(f)) != fb ||
        fbits(ppc_fnabsf(f)) != (fb | 0x80000000u)) {
        host_mode();
        fail_head();
        printf("  fabs / fnabs: %016llx %08x\n", (unsigned long long)dbits(d), fbits(f));
        bad = 1;
        sim_mode();
    }
}

/* a multiply whose operands are doubles (after frsqrte): Jit64 rounds frC to 25 bits */
static void t_fmuls_d(void) {
    double a = ppc_approx_rsqrt((double)bitsf(0x00800000u + r32() % 0x7F000000u));
    double c = r32() & 1 ? a : (double)usual_float();
    uint64_t cb = dbits(c);
    double c25 = bitsd((cb & 0xFFFFFFFFF8000000ull) + (cb & 0x0000000008000000ull));
    check(ref_result(a * c25), ppc_fmuls_d(a, c), "fmuls (double operands)", (float)a, (float)c, 0);
}
static void t_canon(void) {
    float f = any_float();
    if (r32() & 1)
        f = bitsf(r32());
    uint32_t b = fbits(f);
    if ((b & 0x7FFFFFFFu) > 0x7F800000u && r32() % 2)
        f = bitsf(case_snan);
    check(fbits(ref_narrow(ref_widen(f))), ppc_canon(f), "canon", f, 0, 0);
}

/* float to integer: Jit64's fctiwx is minsd(2147483647.0, x) then cvt(t)sd2si */
static double conv_arg(void) {
    switch (r32() % 6) {
    case 0: return (double)(int32_t)r32() + (double)(int)(r32() % 5u - 2u) * 0.5;
    case 1: return (r32() & 1 ? 2147483647.0 : -2147483648.0) + (double)(int)(r32() % 17u - 8u) * 0.25;
    case 2: return bitsd(rnd());
    case 3: return (double)any_float();
    case 4: return (double)(int)(r32() % 2001u - 1000u) + (double)(int)(r32() % 9u - 4u) * 0.125;
    default: return (unit() * 2 - 1) * 5e9;
    }
}
static void check_i(int32_t ref, int32_t got, const char *what, double x) {
    if (ref == got)
        return;
    host_mode();
    fail_head();
    printf("  %s(%016llx = %a): reference %08x, helper %08x\n", what, (unsigned long long)dbits(x), x, (uint32_t)ref, (uint32_t)got);
    bad = 1;
    sim_mode();
}
static void t_fctiwz(void) {
    double x = conv_arg();
    __m128d m = _mm_min_sd(_mm_set_sd(2147483647.0), _mm_set_sd(x));
    check_i(_mm_cvttsd_si32(m), ppc_fctiwz(x), "fctiwz", x);
    check_i(_mm_cvtsd_si32(m), ppc_fctiw(x), "fctiw", x);
    check_i(ref_cvt_mode(x, SIM_MXCSR | 0x2000u), ppc_fctiw_floor(x), "fctiw (floor)", x); /* round down: the game's floor */
}
/* the estimate tables: every row, its edges, every class */
static void t_estimates(void) {
    double x;
    switch (r32() % 4) {
    case 0: x = bitsd(rnd()); break;
    case 1: x = bitsd(((uint64_t)(r32() % 2047u) << 52) | ((uint64_t)(r32() % 64u) << 46) | (rnd() & 0x3FFFFFFFFFFull)) * (r32() % 8 ? 1 : -1); break;
    case 2: x = bitsd((rnd() & 0xFFF0000000000000ull) | ((uint64_t)(r32() % 64u) << 46) | (uint64_t)(0x3FFFFFFFFFFull * (r32() & 1))); break;
    default: x = (double)any_float(); break;
    }
    uint64_t a = dbits(ppc_approx_rsqrt(x)), b = dbits(ppc_frsqrte(x));
    uint64_t c = dbits(ppc_approx_reciprocal(x)), d = dbits(ppc_fres(x));
    if (a != b || c != d) {
        host_mode();
        fail_head();
        printf("  x %016llx: frsqrte %016llx / %016llx, fres %016llx / %016llx\n", (unsigned long long)dbits(x),
               (unsigned long long)a, (unsigned long long)b, (unsigned long long)c, (unsigned long long)d);
        bad = 1;
        sim_mode();
    }
}
/* lwbrx and the rest: the bytes in memory, in the other order. Memory is big-endian (the memory rule, ppc_mem.h):
 * a byte-reversed load is the bytes read least significant first, written out here byte by byte */
static int bytes_bad(uint32_t x) {
    uint8_t buf[12];
    for (int i = 0; i < 12; i++)
        buf[i] = (uint8_t)r32();
    int off = (int)(r32() % 8u);
    const uint8_t *b = buf + off;
    uint32_t le = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    uint16_t le16 = (uint16_t)(b[0] | b[1] << 8);
    int bad_ = ppc_lwbrx(buf, off) != le || ppc_lhbrx(buf, off) != le16;
    uint8_t out[12] = {0};
    ppc_stwbrx(x, out, off);
    bad_ |= out[off] != (uint8_t)x || out[off + 1] != (uint8_t)(x >> 8) || out[off + 2] != (uint8_t)(x >> 16) ||
            out[off + 3] != (uint8_t)(x >> 24);
    ppc_sthbrx((uint16_t)(x >> 8), out, off + 4);
    bad_ |= out[off + 4] != (uint8_t)(x >> 8) || out[off + 5] != (uint8_t)(x >> 16);
    /* a byte-reversed store read back by the plain big-endian load is the value swapped */
    bad_ |= sim_ld32(out + off) != __builtin_bswap32(x);
    return bad_;
}
/* integer helpers against the definitions written out bit by bit */
static void t_integers(void) {
    uint32_t x = r32(), sh = r32() % 32u, mb = r32() % 32u, me = r32() % 32u, m = 0;
    for (uint32_t i = mb;; i = (i + 1) % 32u) {
        m |= 0x80000000u >> i;
        if (i == me)
            break;
    }
    uint32_t rot = 0;
    for (uint32_t i = 0; i < 32; i++)
        if (x & (1u << i))
            rot |= 1u << ((i + sh) % 32u);
    uint32_t lz = 0;
    while (lz < 32 && !(x & (0x80000000u >> lz)))
        lz++;
    uint32_t y = r32() >> (r32() % 33u == 32u ? 31 : r32() % 32u) >> 1;
    uint32_t lzy = 0;
    while (lzy < 32 && !(y & (0x80000000u >> lzy)))
        lzy++;
    uint32_t n = r32() % 64u;
    if (ppc_rlwinm(x, sh, mb, me) != (rot & m) || ppc_cntlzw(x) != lz || ppc_cntlzw(y) != lzy ||
        ppc_rlwimi(y, x, sh, mb, me) != ((y & ~m) | (rot & m)) || ppc_slw(x, n) != (n > 31 ? 0 : x << n) ||
        ppc_srw(x, n) != (n > 31 ? 0 : x >> n) || ppc_abs((int32_t)x) != (int32_t)(x >> 31 ? 0u - x : x) || bytes_bad(x)) {
        host_mode();
        fail_head();
        printf("  integer helper: x %08x y %08x sh %u mb %u me %u n %u\n", x, y, sh, mb, me, n);
        bad = 1;
        sim_mode();
    }
}

#include "t_ops_list.h"

int main(int argc, char **argv) {
    long n = argc > 1 ? atol(argv[1]) : 1000000;
    const char *filter = argc > 2 ? argv[2] : "all";
    harness_init(argc, argv, NULL);
    edge_rate = 6;
    long total_fail = 0, total = 0;
    for (size_t t = 0; t < sizeof tests / sizeof tests[0]; t++) {
        if (strcmp(filter, "all") && !strstr(tests[t].name, filter))
            continue;
        failures = 0;
        case_what = tests[t].name;
        long i;
        sim_mode();
        for (i = 0; i < n && failures < 5; i++) {
            case_index = i;
            new_case_nan();
            bad = 0;
            tests[t].one();
            failures += bad;
        }
        host_mode();
        report(tests[t].name, i);
        total_fail += failures;
        total += i;
    }
    print_classes();
    printf("  ties built for the double-operand fused operations: %ld\n", ties_made);
    printf("t_ops (PPC_TINY_GUARD %d): %ld cases, %ld differences\n", PPC_TINY_GUARD, total, total_fail);
    return total_fail != 0;
}
