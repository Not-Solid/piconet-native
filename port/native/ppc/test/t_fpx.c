/* t_fpx.c: the proofs of ppc_ops.h's plain forms (the forms with no runtime test: ppc_canon as a subtraction of zero,
 * the fused family as the single-precision instruction written out) and of the candidates written here that the game
 * does not use yet (float to integer, the shifts, round25, the packed instructions a vector matrix library would use),
 * against the reference sequences of t_ops.c (Jit64's scheme with the x86 instructions the recompiled game uses, under
 * the sim's MXCSR), on every input where the domain allows it and on large built sweeps otherwise. The tested forms
 * run beside them on the same inputs. Stands alone (no chunk, no GXRuntime):
 *   t_fpx WHAT [N-millions] [THREADS] [SEED]
 *   WHAT: canon | fma | cube | conv | ident | packed | shift | round25 | all
 * It ends with "t_fpx: 0 differences" and exit 0, or the count and exit 1. Built by build.sh (OUT/t_fpx; with
 * FPX_WIN=1 also OUT/t_fpx.exe, the Windows target's compiler and runtime, one thread, no packed proofs). */
#define _GNU_SOURCE
#include <immintrin.h>
#ifndef _WIN32
#include <pthread.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ppc_ops.h"
#if !PPC_PLAIN_FORMS
#error "t_fpx.c proves the plain forms: build it for x86 with FMA under NI"
#endif

/* the names of the proofs' tables: the plain forms as the game calls them, the tested ones beside them */
#define ppc_canon_x ppc_canon_plain
#define ppc_fmadds_x ppc_fmadds
#define ppc_fmsubs_x ppc_fmsubs
#define ppc_fnmadds_x ppc_fnmadds
#define ppc_fnmsubs_x ppc_fnmsubs
/* the same through the compiler's builtin with no test (it picks the instruction's form: which NaN survives is its
 * choice, counted apart) */
static inline float ppc_fmadds_xb(float a, float b, float c) { return __builtin_fmaf(a, b, c); }
static inline float ppc_fmsubs_xb(float a, float b, float c) { return __builtin_fmaf(a, b, -c); }

/* ---- candidates the game does not use yet ---- */
/* float to integer: Jit64's own two instructions (minsd with 2147483647.0, x the second operand so a NaN comes
 * through; then the conversion, which gives 0x80000000 below the range and for a NaN) */
typedef double v2d_ __attribute__((vector_size(16)));
static inline double min_top_(double x) {
    double top = 2147483647.0;
    __asm__("vminsd %1, %0, %0" : "+x"(top) : "x"(x));
    return top;
}
static inline int32_t ppc_fctiwz_x(double x) { return __builtin_ia32_cvttsd2si((v2d_){min_top_(x), 0.0}); }
static inline int32_t ppc_fctiw_x(double x) { return __builtin_ia32_cvtsd2si((v2d_){min_top_(x), 0.0}); }
static inline int32_t ppc_fctiw_floor_x(double x) { return __builtin_ia32_cvttsd2si((v2d_){__builtin_floor(min_top_(x)), 0.0}); }
/* the shifts in 64 bits, where a count of 32..63 is an ordinary shift */
static inline uint32_t ppc_slw_x(uint32_t x, uint32_t n) { return (uint32_t)((uint64_t)x << (n & 63u)); }
static inline uint32_t ppc_srw_x(uint32_t x, uint32_t n) { return (uint32_t)((uint64_t)x >> (n & 63u)); }
static inline int32_t ppc_sraw_x(int32_t x, uint32_t n) { return (int32_t)((int64_t)x >> (n & 63u)); }

#define SIM_MXCSR 0x9FC0u
#define BARRIER_F(f) __asm__("" : "+x"(f))

static inline uint32_t fb(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
static inline float bf(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
static inline uint64_t db(double f) { uint64_t b; memcpy(&b, &f, 8); return b; }
static inline double bd(uint64_t b) { double f; memcpy(&f, &b, 8); return f; }

/* ---- the reference (t_ops.c's sequences, word for word) ---- */
static inline double ref_widen(float f) { return _mm_cvtsd_f64(_mm_cvtss_sd(_mm_setzero_pd(), _mm_set_ss(f))); }
static inline float ref_narrow(double d) { return _mm_cvtss_f32(_mm_cvtsd_ss(_mm_setzero_ps(), _mm_set_sd(d))); }
static _Thread_local uint64_t tie_fixes; /* cases whose reference took Jit64's tie correction */
__attribute__((noinline)) static double ref_tie_fix(double r, double a, double c, double b) {
    double t4 = r - b, t5 = r - t4;
    double t7 = _mm_cvtsd_f64(_mm_fmadd_sd(_mm_set_sd(a), _mm_set_sd(c), _mm_set_sd(-t4)));
    double t8 = t5 - b, t9 = t7 - t8;
    uint64_t rb = db(r), eb = db(t9);
    int64_t adjust = (t9 == 0.0 || t9 != t9) ? 0 : (((int64_t)(eb ^ rb) >> 63) | 1);
    return bd(rb + (uint64_t)adjust);
}
__attribute__((noinline)) static double ref_fma(float a, float b, float c, int sub) {
    double da = ref_widen(a), dbl = ref_widen(b), dc = ref_widen(c);
    double r = da;
    if (sub)
        __asm__("vfmsub213sd %2, %1, %0" : "+x"(r) : "x"(dbl), "x"(dc));
    else
        __asm__("vfmadd213sd %2, %1, %0" : "+x"(r) : "x"(dbl), "x"(dc));
    if ((db(r) & 0x1FFFFFFFu) == 0x10000000u) {
        tie_fixes++;
        r = ref_tie_fix(r, da, dbl, sub ? -dc : dc);
    }
    return r;
}
/* a candidate that is NOT exact: the double fused operation and one narrowing, no tie correction */
__attribute__((noinline)) static float cand_dnarrow(float a, float b, float c) {
    double da = ref_widen(a), dbl = ref_widen(b), dc = ref_widen(c);
    double r = da;
    __asm__("vfmadd213sd %2, %1, %0" : "+x"(r) : "x"(dbl), "x"(dc));
    return ref_narrow(r);
}

/* ---- canon's other candidates ---- */
static inline float canon_mul(float f) {
    float one = 1.0f;
    BARRIER_F(one);
    return f * one;
}
static inline uint32_t canon_mask(uint32_t b) { /* integer, no branch */
    uint32_t den = (uint32_t) - (int32_t)((b & 0x7F800000u) == 0);
    uint32_t nan = (uint32_t) - (int32_t)((b & 0x7FFFFFFFu) > 0x7F800000u);
    return (b & ~(den & 0x007FFFFFu)) | (nan & 0x00400000u);
}
static inline float canon_blend(float f) { /* SSE compare and mask, no move to an integer register */
    __m128i i = _mm_castps_si128(_mm_set_ss(f));
    __m128i den = _mm_cmpeq_epi32(_mm_and_si128(i, _mm_set1_epi32(0x7F800000)), _mm_setzero_si128());
    __m128i nan = _mm_cmpgt_epi32(_mm_and_si128(i, _mm_set1_epi32(0x7FFFFFFF)), _mm_set1_epi32(0x7F800000));
    i = _mm_andnot_si128(_mm_and_si128(den, _mm_set1_epi32(0x007FFFFF)), i);
    i = _mm_or_si128(i, _mm_and_si128(nan, _mm_set1_epi32(0x00400000)));
    return _mm_cvtss_f32(_mm_castsi128_ps(i));
}
/* round25 without leaving the vector registers */
static inline double round25_vec(double c) {
    __m128i b = _mm_castpd_si128(_mm_set_sd(c));
    b = _mm_add_epi64(_mm_and_si128(b, _mm_set1_epi64x((long long)0xFFFFFFFFF8000000ull)),
                      _mm_and_si128(b, _mm_set1_epi64x(0x0000000008000000ll)));
    return _mm_cvtsd_f64(_mm_castsi128_pd(b));
}

/* ---- threads ---- */
typedef struct {
    uint64_t s;
} Rng;
static inline uint64_t rnd(Rng *r) {
    r->s ^= r->s << 13;
    r->s ^= r->s >> 7;
    r->s ^= r->s << 17;
    return r->s;
}
static inline uint32_t r32(Rng *r) { return (uint32_t)(rnd(r) >> 16); }
static inline double unit(Rng *r) { return (double)(rnd(r) >> 11) * (1.0 / 9007199254740992.0); }

#define MAXT 64
#define NSTAT 56
typedef struct {
    int t, nt;
    uint64_t n, seed;
    uint64_t stat[NSTAT];
    char first[8][200]; /* the first differing case of a few kinds */
#ifndef _WIN32
    pthread_t th;
#endif
    void (*fn)(void *);
} Job;
static Job jobs[MAXT];
static void *job_main(void *p) {
    Job *j = p;
    _mm_setcsr(SIM_MXCSR);
    j->fn(j);
    return NULL;
}
static void run(void (*fn)(void *), int nt, uint64_t n, uint64_t seed) {
    memset(jobs, 0, sizeof jobs);
    for (int t = 0; t < nt; t++) {
        jobs[t].t = t, jobs[t].nt = nt, jobs[t].n = n, jobs[t].fn = fn;
        jobs[t].seed = 88172645463325252ull ^ (seed * 0x9E3779B97F4A7C15ull) ^ ((uint64_t)(t + 1) * 0xD1B54A32D192ED03ull);
#ifdef _WIN32
        job_main(&jobs[t]); /* the Windows build: one job after another on this thread (no pthreads) */
    }
    _mm_setcsr(0x1F80u);
#else
        pthread_create(&jobs[t].th, NULL, job_main, &jobs[t]);
    }
    for (int t = 0; t < nt; t++)
        pthread_join(jobs[t].th, NULL);
#endif
    for (int t = 1; t < nt; t++) {
        for (int i = 0; i < NSTAT; i++)
            jobs[0].stat[i] += jobs[t].stat[i];
        for (int k = 0; k < 8; k++)
            if (!jobs[0].first[k][0] && jobs[t].first[k][0])
                memcpy(jobs[0].first[k], jobs[t].first[k], 200);
    }
}
static void firsts(void) {
    for (int k = 0; k < 8; k++)
        if (jobs[0].first[k][0])
            printf("    first: %s\n", jobs[0].first[k]);
}
static long total_bad;

/* ---- 1. canon: every single ---- */
enum { C_N, C_TODAY, C_SUB, C_MUL, C_MASK, C_BLEND, C_CHANGED };
static void canon_job(void *p) {
    Job *j = p;
    uint64_t lo = (0x100000000ull * (uint64_t)j->t) / (uint64_t)j->nt, hi = (0x100000000ull * (uint64_t)(j->t + 1)) / (uint64_t)j->nt;
    for (uint64_t x = lo; x < hi; x++) {
        uint32_t b = (uint32_t)x;
        float f = bf(b);
        uint32_t ref = fb(ref_narrow(ref_widen(f)));
        uint32_t got[5] = {ppc_canon_bits(b), fb(ppc_canon_x(f)), fb(canon_mul(f)), canon_mask(b), fb(canon_blend(f))};
        j->stat[C_N]++;
        j->stat[C_CHANGED] += ref != b;
        for (int k = 0; k < 5; k++)
            if (got[k] != ref) {
                if (!j->stat[C_TODAY + k])
                    snprintf(j->first[k], 200, "candidate %d: %08x -> reference %08x, got %08x", k, b, ref, got[k]);
                j->stat[C_TODAY + k]++;
            }
    }
}
static void do_canon(int nt) {
    run(canon_job, nt, 0, 0);
    uint64_t *s = jobs[0].stat;
    printf("canon: %llu singles (every one), %llu of them change under the reference (cvtss2sd, cvtsd2ss)\n",
           (unsigned long long)s[C_N], (unsigned long long)s[C_CHANGED]);
    printf("  differing from the reference: the tested form (ppc_canon_bits) %llu | the plain form (subtract zero) %llu | multiply by one %llu | integer mask %llu | SSE compare and mask %llu\n",
           (unsigned long long)s[C_TODAY], (unsigned long long)s[C_SUB], (unsigned long long)s[C_MUL],
           (unsigned long long)s[C_MASK], (unsigned long long)s[C_BLEND]);
    firsts();
    total_bad += (long)(s[C_TODAY] + s[C_SUB] + s[C_MUL] + s[C_MASK] + s[C_BLEND]);
}

/* ---- 2. the fused family ---- */
static _Thread_local uint32_t case_nan, case_snan;
static float usual_float(Rng *r) {
    switch (r32(r) % 8) {
    case 0: return (float)(unit(r) * 2 - 1);
    case 1: return (float)((unit(r) * 2 - 1) * 4000.0);
    case 2: return (float)((unit(r) * 2 - 1) * 1e-3);
    case 3: return bf((r32(r) & 0x80000000u) | (0x30000000u + r32(r) % 0x20000000u));
    default: return (float)((unit(r) * 2 - 1) * 50.0);
    }
}
static float any_float(Rng *r) { /* harness.h's edge classes, one value in 6 */
    float usual = usual_float(r);
    if (r32(r) % 6)
        return usual;
    switch (1 + r32(r) % 13) {
    case 1: return 0.0f;
    case 2: return -0.0f;
    case 3: return bf((r32(r) & 0x807FFFFFu) | (r32(r) % 4 ? 0 : 1));
    case 4: return r32(r) & 1 ? __builtin_inff() : -__builtin_inff();
    case 5: return bf(case_nan);
    case 6: return bf(case_snan);
    case 7: {
        uint32_t b = r32(r);
        if ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu))
            b = r32(r) % 8 ? case_nan : b; /* one in 8: a NaN of any payload (the host's choice among NaNs, counted apart) */
        return bf(b);
    }
    case 8: return bf((r32(r) & 0x80000000u) | (0x00800000u + r32(r) % 0x0C000000u));
    case 9: return bf((r32(r) & 0x80000000u) | (0x7F7FFFFFu - r32(r) % 0x0C000000u));
    case 10: return bf((r32(r) & 0x80000000u) | (0x00800000u + r32(r) % 5u - 2u));
    case 11: return bf((r32(r) & 0x80000000u) | ((r32(r) % 254u + 1u) << 23));
    case 12: return bf((r32(r) & 0x80000000u) | (0x3F800000u + r32(r) % 9u - 4u));
    default: return bf(fb(usual) & ~(0x007FFFFFu >> (r32(r) % 9u)));
    }
}
#define NCLASS 12
static const char *class_name[NCLASS] = {
    "product near FLT_MIN", "sum cancels the product", "short mantissas (exact ties)", "overflowing product",
    "product at the FLT_MIN edge", "cancelling to the FLT_MIN edge", "exact knife edge at FLT_MIN (integers)",
    "at the overflow edge", "any", "any", "any", "any"};
static int fma_operands(Rng *r, float *a, float *b, float *c) {
    *a = any_float(r), *b = any_float(r), *c = any_float(r);
    int k = (int)(r32(r) % NCLASS);
    switch (k) {
    case 0:
        *a = bf((r32(r) & 0x80000000u) | ((r32(r) % 120u + 1u) << 23) | (r32(r) & 0x007FFFFFu));
        *b = bf((r32(r) & 0x80000000u) | ((128u - ((fb(*a) >> 23) & 0xFFu) + r32(r) % 3u) << 23) | (r32(r) & 0x007FFFFFu));
        *c = r32(r) % 3 ? bf((r32(r) & 0x80000000u) | (r32(r) % 0x01800000u)) : 0.0f;
        break;
    case 1:
        *a = usual_float(r), *b = usual_float(r);
        *c = bf(fb(-(*a * *b)) + r32(r) % 5u - 2u);
        break;
    case 2:
        *a = bf(fb(usual_float(r)) & 0xFFFFF000u);
        *b = bf(fb(usual_float(r)) & 0xFFFFF000u);
        *c = bf((fb(*a * *b) & 0xFF800000u) - (r32(r) % 26u << 23) + (r32(r) % 3u));
        break;
    case 3:
        *a = bf((r32(r) & 0x80000000u) | (0x5F000000u + r32(r) % 0x20000000u));
        *b = bf((r32(r) & 0x80000000u) | (0x5F000000u + r32(r) % 0x20000000u));
        break;
    case 4: { /* a*b = +-2^-126 (1 + k 2^-25) to within an ulp or two of b; c nothing, a denormal, or tiny */
        *a = bf((r32(r) & 0x80000000u) | ((r32(r) % 200u + 28u) << 23) | (r32(r) & 0x007FFFFFu));
        double t = 0x1p-126 * (1.0 + (double)((int)(r32(r) % 17u) - 8) * 0x1p-25);
        *b = bf(fb((float)(t / (double)*a)) + r32(r) % 5u - 2u);
        switch (r32(r) % 4) {
        case 0: *c = 0.0f; break;
        case 1: *c = bf((r32(r) & 0x807FFFFFu)); break;
        case 2: *c = bf((r32(r) & 0x80000000u) | (0x00800000u + r32(r) % 16u)); break;
        default: *c = r32(r) & 1 ? -0.0f : 0.0f; break;
        }
        break;
    }
    case 5: { /* a*b in 2^-127..2^-112; c = (target - a*b) rounded, the target at +-2^-126 (1 + k 2^-25) or anywhere tiny */
        *a = bf((r32(r) & 0x80000000u) | ((r32(r) % 120u + 60u) << 23) | (r32(r) & 0x007FFFFFu));
        uint32_t eb = 127u + 127u - ((fb(*a) >> 23) & 0xFFu) - 127u + r32(r) % 15u;
        *b = bf((r32(r) & 0x80000000u) | (eb << 23) | (r32(r) & 0x007FFFFFu));
        double pr = (double)*a * (double)*b;
        double t = r32(r) % 4 ? 0x1p-126 * (1.0 + (double)((int)(r32(r) % 33u) - 16) * 0x1p-26)
                             : __builtin_ldexp(1.0 + unit(r), -150 + (int)(r32(r) % 26u));
        if (r32(r) & 1)
            t = -t;
        *c = (float)(t - pr);
        if (r32(r) % 4 == 0)
            *c = bf(fb(*c) + r32(r) % 3u - 1u);
        break;
    }
    case 6: { /* exactly a*b + c = +-T 2^-151, T = 2^25 - 4 .. 2^25 + 6: the knife edge is T = 2^25 - 1 (FLT_MIN (1 - 2^-25)) */
        uint32_t T = 0x02000000u - 4u + r32(r) % 11u, A, B, M;
        do {
            A = 0x1000u + r32(r) % 0x1000u, B = 0x2000u + r32(r) % 0x2000u, M = A * B;
        } while (M < T + 0x02000000u || M - T >= 0x04000000u || ((M - T) & 3u));
        uint32_t N = (M - T) >> 2; /* 2^23 .. 2^24: c = N 2^-149 is a normal number of exponent -126 */
        int ea = -130 + (int)(r32(r) % 100u);
        float s = r32(r) & 1 ? -1.0f : 1.0f;
        *a = s * (float)__builtin_ldexp((double)A, ea);
        *b = (float)__builtin_ldexp((double)B, -151 - ea);
        *c = -s * bf(N); /* N as the bits of a single: 0x00800000 + fraction */
        if (r32(r) & 1)
            *b = -*b, *c = -*c;
        break;
    }
    case 7: { /* a*b = +-2^128 (1 - 2^-25 + k 2^-27) to within an ulp or two; c nothing or up to a few ulps of FLT_MAX */
        *a = bf((r32(r) & 0x80000000u) | ((r32(r) % 120u + 70u) << 23) | (r32(r) & 0x007FFFFFu));
        double t = 0x1p128 * (1.0 - 0x1p-25 + (double)((int)(r32(r) % 17u) - 8) * 0x1p-27);
        *b = bf(fb((float)(t / (double)*a)) + r32(r) % 5u - 2u);
        *c = r32(r) % 2 ? 0.0f : bf((r32(r) & 0x80000000u) | (0x73000000u - r32(r) % 0x04000000u));
        break;
    }
    default: break;
    }
    return k;
}
/* per operation (4 each): cases; then for each form, differences where not both are NaN, and where both are NaN
 * (another sign or payload: with the builtin, the compiler's choice of instruction form and operand order) */
enum { F_N, F_X_DIFF = 4, F_X_NAN = 8, F_TODAY_DIFF = 12, F_TODAY_NAN = 16, F_XB_DIFF = 20, F_XB_NAN = 24, F_DN_DIFF = 28, F_DN_DIFF_TIE,
       F_SLOW_REGION, F_TIE_FIX, F_RES_ZERO, F_RES_FLTMIN, F_RES_INF, F_RES_NAN, F_CLASS = 36 };
static inline int is_nan32(uint32_t b) { return (b & 0x7FFFFFFFu) > 0x7F800000u; }
static inline float neg_after(float r) {
    BARRIER_F(r);
    return -r;
}
static void fma_case(Job *j, float a, float b, float c, int k) {
    for (int op = 0; op < 4; op++) {
        uint64_t before = tie_fixes;
        double rd = ref_fma(a, b, c, op & 1);
        if (op & 2)
            rd = -rd;
        uint32_t ref = fb(ref_narrow(rd));
        float xf = op == 0 ? ppc_fmadds_x(a, b, c) : op == 1 ? ppc_fmsubs_x(a, b, c) : op == 2 ? ppc_fnmadds_x(a, b, c) : ppc_fnmsubs_x(a, b, c);
        float tf = op == 0 ? ppc_fmadds_tested(a, b, c) : op == 1 ? ppc_fmsubs_tested(a, b, c)
                 : op == 2 ? neg_after(ppc_fmadds_tested(a, b, c)) : neg_after(ppc_fmsubs_tested(a, b, c));
        float bfv = op == 0 ? ppc_fmadds_xb(a, b, c) : op == 1 ? ppc_fmsubs_xb(a, b, c) : op == 2 ? neg_after(ppc_fmadds_xb(a, b, c)) : neg_after(ppc_fmsubs_xb(a, b, c));
        uint32_t got[3] = {fb(xf), fb(tf), fb(bfv)};
        static const int at[3] = {F_X_DIFF, F_TODAY_DIFF, F_XB_DIFF};
        j->stat[F_N + op]++;
        for (int f = 0; f < 3; f++)
            if (got[f] != ref) {
                int both = is_nan32(got[f]) && is_nan32(ref);
                if (!j->stat[at[f] + op] && !both)
                    snprintf(j->first[f], 200, "form %d (0 plain, 1 tested, 2 builtin) op %d class %d: a %08x b %08x c %08x reference %08x, got %08x",
                             f, op, k, fb(a), fb(b), fb(c), ref, got[f]);
                if (f == 0 && both && !j->stat[F_X_NAN + op])
                    snprintf(j->first[3], 200, "written-out form, NaN bits: op %d a %08x b %08x c %08x reference %08x, got %08x", op, fb(a), fb(b), fb(c), ref, got[f]);
                j->stat[at[f] + (both ? 4 : 0) + op]++;
            }
        if (op == 0) {
            int tie = tie_fixes != before;
            uint32_t d = fb(cand_dnarrow(a, b, c));
            if (d != ref) {
                if (!j->stat[F_DN_DIFF])
                    snprintf(j->first[4], 200, "double fused + one narrowing: a %08x b %08x c %08x reference %08x, got %08x (tie correction taken: %d)",
                             fb(a), fb(b), fb(c), ref, d, tie);
                j->stat[F_DN_DIFF]++;
                j->stat[F_DN_DIFF_TIE] += tie;
            }
            j->stat[F_TIE_FIX] += tie;
            /* where the tested form leaves the fused instruction's result and takes the reference sequence */
            j->stat[F_SLOW_REGION] += (fb(__builtin_fmaf(a, b, c)) & 0x7F800000u) == 0 && a != 0.0f && b != 0.0f;
            j->stat[F_RES_ZERO] += (ref & 0x7FFFFFFFu) == 0;
            j->stat[F_RES_FLTMIN] += (ref & 0x7FFFFFFFu) == 0x00800000u;
            j->stat[F_RES_INF] += (ref & 0x7FFFFFFFu) == 0x7F800000u;
            j->stat[F_RES_NAN] += is_nan32(ref);
        }
    }
}
static void fma_job(void *p) {
    Job *j = p;
    Rng r = {j->seed};
    for (uint64_t i = 0; i < j->n; i++) {
        uint32_t payload = r32(&r) & 0x003FFFFFu, sign = r32(&r) & 0x80000000u;
        if (r32(&r) % 4 == 0)
            payload = 0;
        case_nan = sign | 0x7FC00000u | payload;
        case_snan = payload ? (sign | 0x7F800000u | payload) : case_nan;
        float a, b, c;
        int k = fma_operands(&r, &a, &b, &c);
        j->stat[F_CLASS + k]++;
        fma_case(j, a, b, c, k);
    }
}
static void fma_report(const char *what) {
    uint64_t *s = jobs[0].stat;
    static const char *opn[4] = {"fmadds", "fmsubs", "fnmadds", "fnmsubs"};
    printf("%s: %llu cases of each of the four operations\n", what, (unsigned long long)s[F_N]);
    for (int op = 0; op < 4; op++) {
        printf("  %s differing from the reference (numbers, infinities, one side NaN | both NaN, other bits): the instruction written out %llu | %llu; "
               "the builtin, no test %llu | %llu; the tested form %llu | %llu\n",
               opn[op], (unsigned long long)s[F_X_DIFF + op], (unsigned long long)s[F_X_NAN + op], (unsigned long long)s[F_XB_DIFF + op],
               (unsigned long long)s[F_XB_NAN + op], (unsigned long long)s[F_TODAY_DIFF + op], (unsigned long long)s[F_TODAY_NAN + op]);
        total_bad += (long)(s[F_X_DIFF + op] + s[F_X_NAN + op] + s[F_XB_DIFF + op] + s[F_TODAY_DIFF + op]);
    }
    printf("  fmadds cases where the tested form's test fires (zero result, both factors nonzero: the slow sequence) %llu; reference result zero %llu, +-FLT_MIN %llu, infinite %llu, NaN %llu; Jit64's tie correction taken %llu\n",
           (unsigned long long)s[F_SLOW_REGION], (unsigned long long)s[F_RES_ZERO], (unsigned long long)s[F_RES_FLTMIN],
           (unsigned long long)s[F_RES_INF], (unsigned long long)s[F_RES_NAN], (unsigned long long)s[F_TIE_FIX]);
    printf("  another candidate, double fused then one narrowing (no tie correction): differing %llu, of them %llu where the reference took the tie correction\n",
           (unsigned long long)s[F_DN_DIFF], (unsigned long long)s[F_DN_DIFF_TIE]);
    firsts();
}
static void do_fma(int nt, uint64_t n, uint64_t seed) {
    run(fma_job, nt, n / (uint64_t)nt, seed);
    fma_report("fused, built sweeps");
    printf("  classes:");
    for (int k = 0; k < 8; k++)
        printf(" %s %llu;", class_name[k], (unsigned long long)jobs[0].stat[F_CLASS + k]);
    printf(" any %llu\n", (unsigned long long)(jobs[0].stat[F_CLASS + 8] + jobs[0].stat[F_CLASS + 9] + jobs[0].stat[F_CLASS + 10] + jobs[0].stat[F_CLASS + 11]));
}

/* every triple of a set of special singles */
static uint32_t special[512];
static int nspecial;
static void specials(void) {
    static const uint32_t mag[] = {
        0x00000000u, 0x00000001u, 0x00000002u, 0x00400000u, 0x007FFFFFu,             /* zero, denormals */
        0x00800000u, 0x00800001u, 0x00800002u, 0x00FFFFFFu, 0x01000000u, 0x01000001u, /* FLT_MIN and above */
        0x7F7FFFFFu, 0x7F7FFFFEu, 0x7F000000u, 0x7F800000u,                            /* the top, infinity */
        0x7FC12345u, 0x7F812345u,                                                      /* a quiet NaN, the same signalling */
        0x3F800000u, 0x3F800001u, 0x3F7FFFFFu, 0x3FC00000u, 0x40000000u, 0x40400000u, 0x3F000000u,
        0x4B000000u, 0x4B7FFFFFu, 0x4B800000u, 0x33800000u, 0x33000000u, 0x34000000u}; /* 2^23, 2^24-1, 2^24, 2^-24, 2^-25, 2^-23 */
    static const uint32_t ex[] = {2, 3, 12, 24, 25, 26, 40, 62, 63, 64, 65, 87, 88, 100, 101, 102, 103, 104, 126, 128, 129, 150, 151, 152,
                                  153, 167, 190, 191, 192, 215, 230, 253, 254};
    static const uint32_t fr[] = {0, 1, 0x400000u, 0x7FFFFFu, 0x000800u};
    nspecial = 0;
    for (unsigned s = 0; s < 2; s++) {
        for (unsigned i = 0; i < sizeof mag / sizeof mag[0]; i++)
            special[nspecial++] = mag[i] | (s << 31);
        for (unsigned i = 0; i < sizeof ex / sizeof ex[0]; i++)
            for (unsigned k = 0; k < sizeof fr / sizeof fr[0]; k++)
                special[nspecial++] = (ex[i] << 23) | fr[k] | (s << 31);
    }
}
static void cube_job(void *p) {
    Job *j = p;
    for (int ia = j->t; ia < nspecial; ia += j->nt)
        for (int ib = 0; ib < nspecial; ib++)
            for (int ic = 0; ic < nspecial; ic++)
                fma_case(j, bf(special[ia]), bf(special[ib]), bf(special[ic]), 8);
}
static void do_cube(int nt) {
    specials();
    run(cube_job, nt, 0, 0);
    printf("(%d special singles: zeros, denormals, FLT_MIN's neighbours, the top, infinities, one NaN quiet and signalling, powers of two and their neighbours)\n", nspecial);
    fma_report("fused, every triple of the special singles");
}

/* ---- 3. float to integer ---- */
enum { V_N, V_Z_REF, V_N_REF, V_F_REF, V_Z_TODAY, V_N_TODAY, V_F_TODAY, V_OUT };
static inline int32_t ref_z(double x) { return _mm_cvttsd_si32(_mm_min_sd(_mm_set_sd(2147483647.0), _mm_set_sd(x))); }
static inline int32_t ref_n(double x) { return _mm_cvtsd_si32(_mm_min_sd(_mm_set_sd(2147483647.0), _mm_set_sd(x))); }
__attribute__((noinline)) static int32_t ref_floor(double x) {
    volatile double v = x;
    _mm_setcsr(SIM_MXCSR | 0x2000u);
    int32_t r = _mm_cvtsd_si32(_mm_min_sd(_mm_set_sd(2147483647.0), _mm_set_sd(v)));
    _mm_setcsr(SIM_MXCSR);
    return r;
}
static void conv_case(Job *j, double x) {
    int32_t z = ref_z(x), n = ref_n(x), f = ref_floor(x);
    j->stat[V_N]++;
    j->stat[V_OUT] += !(x < 2147483647.0) || !(x > -2147483649.0);
    int bz = ppc_fctiwz_x(x) != z, bn = ppc_fctiw_x(x) != n, bfl = ppc_fctiw_floor_x(x) != f;
    if ((bz || bn || bfl) && !(j->stat[V_Z_REF] + j->stat[V_N_REF] + j->stat[V_F_REF]))
        snprintf(j->first[0], 200, "x %016llx: fctiwz %08x / %08x, fctiw %08x / %08x, floor %08x / %08x (reference / no-test form)",
                 (unsigned long long)db(x), (uint32_t)z, (uint32_t)ppc_fctiwz_x(x), (uint32_t)n, (uint32_t)ppc_fctiw_x(x), (uint32_t)f,
                 (uint32_t)ppc_fctiw_floor_x(x));
    j->stat[V_Z_REF] += bz, j->stat[V_N_REF] += bn, j->stat[V_F_REF] += bfl;
    j->stat[V_Z_TODAY] += ppc_fctiwz(x) != z, j->stat[V_N_TODAY] += ppc_fctiw(x) != n, j->stat[V_F_TODAY] += ppc_fctiw_floor(x) != f;
}
static void conv_job(void *p) {
    Job *j = p;
    Rng r = {j->seed};
    if (j->n == 0) { /* every single, widened as a register holds it (bits to double: a denormal kept, so both paths see it) */
        uint64_t lo = (0x100000000ull * (uint64_t)j->t) / (uint64_t)j->nt, hi = (0x100000000ull * (uint64_t)(j->t + 1)) / (uint64_t)j->nt;
        for (uint64_t x = lo; x < hi; x++)
            conv_case(j, (double)bf((uint32_t)x));
        return;
    }
    for (uint64_t i = 0; i < j->n; i++) {
        double x;
        switch (r32(&r) % 7) {
        case 0: x = (double)(int32_t)r32(&r) + (double)((int)(r32(&r) % 5u) - 2) * 0.5; break;
        case 1: x = (r32(&r) & 1 ? 2147483647.0 : -2147483648.0) + (double)((int)(r32(&r) % 33u) - 16) * 0.125; break;
        case 2: x = bd(rnd(&r)); break;
        case 3: x = bd(((r32(&r) & 1 ? 0x41DFFFFFFFC00000ull : 0xC1E0000000000000ull) + rnd(&r) % 0x4000ull) - 0x2000ull); break; /* the last bits around the limits */
        case 4: x = (double)((int)(r32(&r) % 2001u) - 1000) + (double)((int)(r32(&r) % 9u) - 4) * 0.125; break;
        case 5: x = bd((rnd(&r) & 0x800FFFFFFFFFFFFFull) | ((uint64_t)(0x3FFu - 2u + r32(&r) % 36u) << 52)); break; /* 0.25 .. 2^33, every fraction */
        default: x = (unit(&r) * 2 - 1) * 5e9; break;
        }
        conv_case(j, x);
    }
}
static void conv_report(const char *what) {
    uint64_t *s = jobs[0].stat;
    printf("float to integer, %s: %llu values (%llu outside the range or NaN)\n", what, (unsigned long long)s[V_N], (unsigned long long)s[V_OUT]);
    printf("  no-test forms differing from the reference: fctiwz %llu, fctiw %llu, fctiw floor %llu; the forms in use: %llu, %llu, %llu\n",
           (unsigned long long)s[V_Z_REF], (unsigned long long)s[V_N_REF], (unsigned long long)s[V_F_REF], (unsigned long long)s[V_Z_TODAY],
           (unsigned long long)s[V_N_TODAY], (unsigned long long)s[V_F_TODAY]);
    firsts();
    total_bad += (long)(s[V_Z_REF] + s[V_N_REF] + s[V_F_REF] + s[V_Z_TODAY] + s[V_N_TODAY] + s[V_F_TODAY]);
}

/* ---- 4. the shifts, round25 ---- */
static void shift_job(void *p) {
    Job *j = p;
    Rng r = {j->seed};
    for (uint64_t i = 0; i < j->n; i++) {
        uint32_t x = r32(&r);
        switch (r32(&r) % 8) {
        case 0: x = 0; break;
        case 1: x = 0xFFFFFFFFu; break;
        case 2: x = 0x80000000u >> (r32(&r) % 32u); break;
        case 3: x = ~(0x80000000u >> (r32(&r) % 32u)); break;
        default: break;
        }
        uint32_t hi = r32(&r) & ~63u;
        for (uint32_t n = 0; n < 64; n++) { /* every count, under any upper bits */
            uint32_t m = n | hi, k = m & 63u;
            /* the instruction's definition, written out: a count of 32..63 shifts everything out */
            uint32_t slw = k > 31 ? 0 : x << k, srw = k > 31 ? 0 : x >> k;
            int32_t sraw = k > 31 ? ((int32_t)x < 0 ? -1 : 0) : (int32_t)x >> k;
            j->stat[0]++;
            j->stat[1] += ppc_slw_x(x, m) != slw;
            j->stat[2] += ppc_srw_x(x, m) != srw;
            j->stat[3] += ppc_sraw_x((int32_t)x, m) != sraw;
        }
    }
}
static void round25_job(void *p) {
    Job *j = p;
    Rng r = {j->seed};
    for (uint64_t i = 0; i < j->n; i++) {
        uint64_t b = rnd(&r);
        switch (r32(&r) % 6) {
        case 0: b |= 0x000FFFFFF8000000ull; break;                  /* a carry into the exponent */
        case 1: b = (b & ~0x0FFFFFFFull) | 0x08000000ull; break;    /* exactly half */
        case 2: b |= 0x7FF0000000000000ull; break;                  /* infinities and NaNs */
        case 3: b &= 0x800FFFFFFFFFFFFFull; break;                  /* double denormals */
        default: break;
        }
        double c = bd(b);
        j->stat[0]++;
        j->stat[1] += db(round25_vec(c)) != db(ppc_round25(c));
    }
}

/* ---- 5. what value tracking rests on: an arithmetic result is canonical already, and arithmetic gives the same
 * bits whether its operands went through canon or not; a sign operation commutes with canon ---- */
static inline uint32_t cb(float f) { return ppc_canon_bits(fb(f)); }
static inline float cf(float f) { return bf(cb(f)); }
static inline float op_add(float a, float b) { return a + b; }
static inline float op_sub(float a, float b) { return a - b; }
static inline float op_mul(float a, float b) { return a * b; }
static inline float op_div(float a, float b) { return a / b; }
static void ident_case(Job *j, float a, float b, float c) {
    j->stat[0]++;
    float (*const two[4])(float, float) = {op_add, op_sub, op_mul, op_div};
    for (int k = 0; k < 4; k++) {
        uint32_t raw = fb(two[k](a, b)), can = fb(two[k](cf(a), cf(b)));
        j->stat[1] += raw != can;      /* operands through canon or not: other bits */
        j->stat[2] += cb(bf(raw)) != raw; /* the result changes under canon */
    }
    for (int op = 0; op < 4; op++) {
        float r = op == 0 ? ppc_fmadds_x(a, b, c) : op == 1 ? ppc_fmsubs_x(a, b, c) : op == 2 ? ppc_fnmadds_x(a, b, c) : ppc_fnmsubs_x(a, b, c);
        float q = op == 0 ? ppc_fmadds_x(cf(a), cf(b), cf(c)) : op == 1 ? ppc_fmsubs_x(cf(a), cf(b), cf(c))
                : op == 2 ? ppc_fnmadds_x(cf(a), cf(b), cf(c)) : ppc_fnmsubs_x(cf(a), cf(b), cf(c));
        j->stat[3] += fb(r) != fb(q);
        j->stat[4] += cb(r) != fb(r);
    }
    /* the narrowing of a double, an integer made a float: canonical */
    float n = ref_narrow((double)a * 1.0000001), i = (float)(int32_t)fb(a);
    j->stat[5] += cb(n) != fb(n) || cb(i) != fb(i);
    /* fneg, fabs, fnabs: bit operations; canon after equals canon before */
    j->stat[6] += cb(bf(fb(a) ^ 0x80000000u)) != (cb(a) ^ 0x80000000u) || cb(bf(fb(a) & 0x7FFFFFFFu)) != (cb(a) & 0x7FFFFFFFu) ||
                  cb(bf(fb(a) | 0x80000000u)) != (cb(a) | 0x80000000u);
    /* a compare sees the same order with or without canon */
    j->stat[7] += (a < b) != (cf(a) < cf(b)) || (a == b) != (cf(a) == cf(b)) || (a > b) != (cf(a) > cf(b)) ||
                  ppc_fctiwz_x((double)a) != ppc_fctiwz_x((double)cf(a));
}
static void ident_job(void *p) {
    Job *j = p;
    Rng r = {j->seed};
    if (j->n == 0) {
        for (int ia = j->t; ia < nspecial; ia += j->nt)
            for (int ib = 0; ib < nspecial; ib++)
                for (int ic = 0; ic < nspecial; ic++)
                    ident_case(j, bf(special[ia]), bf(special[ib]), bf(special[ic]));
        return;
    }
    for (uint64_t i = 0; i < j->n; i++) {
        case_nan = (r32(&r) & 0x803FFFFFu) | 0x7FC00000u;
        case_snan = (case_nan & ~0x00400000u) | 1u;
        float a, b, c;
        fma_operands(&r, &a, &b, &c);
        if (r32(&r) % 4 == 0)
            a = bf(r32(&r)), b = bf(r32(&r)); /* any bits: denormals and NaNs of every payload */
        ident_case(j, a, b, c);
    }
}
static void ident_report(const char *what) {
    uint64_t *s = jobs[0].stat;
    printf("value tracking, %s: %llu cases: + - * / with operands through canon or not: other bits %llu, result not canonical %llu; "
           "fused (4 forms): other bits %llu, result not canonical %llu; narrowing and int-to-float not canonical %llu; "
           "sign operations not commuting with canon %llu; compares and fctiwz seeing another value %llu\n",
           what, (unsigned long long)s[0], (unsigned long long)s[1], (unsigned long long)s[2], (unsigned long long)s[3],
           (unsigned long long)s[4], (unsigned long long)s[5], (unsigned long long)s[6], (unsigned long long)s[7]);
    for (int i = 1; i < 8; i++)
        total_bad += (long)s[i];
}

#ifndef _WIN32 /* (the Windows target's compiler refuses these vector operands in inline assembly: Linux only) */
/* ---- 6. the same forms on four lanes (what a vector matrix library would use): subtract zero as canon, the packed
 * fused instructions, each lane against the scalar reference ---- */
static void packed_canon_job(void *p) {
    Job *j = p;
    uint64_t lo = (0x100000000ull * (uint64_t)j->t) / (uint64_t)j->nt, hi = (0x100000000ull * (uint64_t)(j->t + 1)) / (uint64_t)j->nt;
    lo &= ~3ull, hi &= ~3ull;
    if (j->t == j->nt - 1)
        hi = 0x100000000ull;
    for (uint64_t x = lo; x < hi; x += 4) {
        __m128 v = _mm_castsi128_ps(_mm_add_epi32(_mm_set1_epi32((int)(uint32_t)x), _mm_setr_epi32(0, 1, 2, 3)));
        __m128 z = _mm_setzero_ps();
        __asm__("" : "+x"(z));
        uint32_t got[4];
        _mm_storeu_si128((__m128i *)got, _mm_castps_si128(_mm_sub_ps(v, z)));
        for (uint32_t k = 0; k < 4; k++) {
            j->stat[0]++;
            j->stat[1] += got[k] != fb(ref_narrow(ref_widen(bf((uint32_t)x + k))));
        }
    }
}
static void packed_fma_job(void *p) {
    Job *j = p;
    Rng r = {j->seed};
    for (uint64_t i = 0; i < j->n; i++) {
        float a[4], b[4], c[4];
        uint32_t add[4], sub[4];
        for (int k = 0; k < 4; k++) {
            case_nan = (r32(&r) & 0x803FFFFFu) | 0x7FC00000u;
            case_snan = (case_nan & ~0x00400000u) | 1u;
            fma_operands(&r, &a[k], &b[k], &c[k]);
        }
        __m128 va = _mm_loadu_ps(a), vb = _mm_loadu_ps(b), vc = _mm_loadu_ps(c), vs = va;
        __asm__("vfmadd213ps %2, %1, %0" : "+x"(va) : "x"(vb), "x"(vc));
        __asm__("vfmsub213ps %2, %1, %0" : "+x"(vs) : "x"(vb), "x"(vc));
        _mm_storeu_si128((__m128i *)add, _mm_castps_si128(va));
        _mm_storeu_si128((__m128i *)sub, _mm_castps_si128(vs));
        for (int k = 0; k < 4; k++) {
            j->stat[0]++;
            j->stat[1] += add[k] != fb(ref_narrow(ref_fma(a[k], b[k], c[k], 0)));
            j->stat[2] += sub[k] != fb(ref_narrow(ref_fma(a[k], b[k], c[k], 1)));
            j->stat[3] += (add[k] & 0x7F800000u) == 0 && a[k] != 0.0f && b[k] != 0.0f;
        }
    }
}

#endif

int main(int argc, char **argv) {
    const char *what = argc > 1 ? argv[1] : "all";
    uint64_t n = (uint64_t)(argc > 2 ? atof(argv[2]) : 200) * 1000000ull;
    int nt = argc > 3 ? atoi(argv[3]) : 16;
    uint64_t seed = argc > 4 ? strtoull(argv[4], NULL, 0) : 1;
    int all = !strcmp(what, "all");
    if (nt < 1 || nt > MAXT)
        nt = 16;
    printf("t_fpx: PPC_NI %d, MXCSR %04x in every thread, %d threads, seed %llu\n", PPC_NI, SIM_MXCSR, nt, (unsigned long long)seed);
    if (all || !strcmp(what, "canon"))
        do_canon(nt);
    if (all || !strcmp(what, "cube"))
        do_cube(nt);
    if (all || !strcmp(what, "fma"))
        do_fma(nt, n, seed);
    if (all || !strcmp(what, "conv")) {
        run(conv_job, nt, 0, seed);
        conv_report("every single widened");
        run(conv_job, nt, n / (uint64_t)nt, seed);
        conv_report("built doubles");
    }
    if (all || !strcmp(what, "ident")) {
        specials();
        run(ident_job, nt, 0, seed);
        ident_report("every triple of the special singles");
        run(ident_job, nt, n / (uint64_t)nt, seed);
        ident_report("built sweeps");
    }
#ifndef _WIN32
    if (all || !strcmp(what, "packed")) {
        run(packed_canon_job, nt, 0, seed);
        printf("packed canon (vsubps with zero): %llu lanes (every single): differing from the reference %llu\n",
               (unsigned long long)jobs[0].stat[0], (unsigned long long)jobs[0].stat[1]);
        total_bad += (long)jobs[0].stat[1];
        run(packed_fma_job, nt, n / 4 / (uint64_t)nt, seed);
        printf("packed fused (vfmadd213ps, vfmsub213ps, frA the destination): %llu lanes: differing from the scalar reference (NaN bits included): "
               "fmadds %llu, fmsubs %llu; lanes where the tested form would take the slow sequence %llu\n",
               (unsigned long long)jobs[0].stat[0], (unsigned long long)jobs[0].stat[1], (unsigned long long)jobs[0].stat[2],
               (unsigned long long)jobs[0].stat[3]);
        total_bad += (long)(jobs[0].stat[1] + jobs[0].stat[2]);
    }
#endif
    if (all || !strcmp(what, "shift")) {
        run(shift_job, nt, n / 64 / (uint64_t)nt, seed);
        printf("shifts: %llu (value, count) pairs, every count 0..63 under any upper bits: 64-bit forms differing from the definition: slw %llu, srw %llu, sraw %llu\n",
               (unsigned long long)jobs[0].stat[0], (unsigned long long)jobs[0].stat[1], (unsigned long long)jobs[0].stat[2],
               (unsigned long long)jobs[0].stat[3]);
        total_bad += (long)(jobs[0].stat[1] + jobs[0].stat[2] + jobs[0].stat[3]);
    }
    if (all || !strcmp(what, "round25")) {
        run(round25_job, nt, n / (uint64_t)nt, seed);
        printf("round25: %llu doubles: the vector-register form differing from ppc_round25 %llu\n", (unsigned long long)jobs[0].stat[0],
               (unsigned long long)jobs[0].stat[1]);
        total_bad += (long)jobs[0].stat[1];
    }
    printf("t_fpx: %ld differences in the forms meant to be exact (the double-fused candidate is reported apart)\n", total_bad);
    return total_bad != 0;
}
