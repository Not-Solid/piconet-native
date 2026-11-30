/* t_mtx_fast.c: ppc_mtx.c's fast paths against the old code (ppc_mtx.c "the fast paths"), bit for bit, and their
 * time a call. A program of its own: it includes ppc_mtx.c, no chunk and no game data.
 *   t_mtx_fast diff N SEED     N cases an entry: random inputs of every class (normal, zero, -0, denormal, infinity,
 *                              quiet and signalling NaN, the largest and smallest normals, products at the smallest
 *                              normal, sums that cancel), pointers that sometimes alias each other or mtxA. Each case
 *                              three times from the same memory: the old code (mode 2), the default (mode 0), the
 *                              check (mode 1); all touched memory compared, every bit (a NaN's too); under the sim's
 *                              float mode (MXCSR 0x9FC0) and, in the build with ppc_ops.h's tested forms
 *                              (t_mtx_fast-tested), under the default one too (0x1F80; the plain forms are the
 *                              reference under the sim's mode only). Says how often the fast
 *                              path stored and how many fused lanes took the slow sequence in place.
 *   t_mtx_fast bench           ns a call, the old code and the default, an entry alone and job-like sequences
 * Built by build.sh (OUT/t_mtx_fast) with stage 1's flags. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include "../ppc_mtx.c"
__thread uint8_t *ppc_mem_bias;
SIM_THREAD uint8_t *sim_lc_from;
#ifdef PPC_COVERAGE
unsigned long ppc_cover[256];
#endif
const void *sim_low_page(const void *p) { return p; }
void *sim_low_sink(const void *p) { return (void *)p; }
void *sim_lc_at(const void *p, unsigned size, int write) { (void)size, (void)write; return (void *)p; }
int sim_lc_move(void *dst, const void *src, const uint8_t *idx, unsigned n, uint32_t canon) { (void)dst, (void)src, (void)idx, (void)n, (void)canon; return 0; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }
static float tab[0x4001];

static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint32_t r32(void) { rs ^= rs << 13, rs ^= rs >> 7, rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static uint32_t float_bits(int cls) {
    const uint32_t sign = r32() & 0x80000000u;
    switch (cls) {
    case 0: return sign;                                                    /* zero */
    case 1: return sign | (r32() % 0x007FFFFFu + 1u);                       /* denormal */
    case 2: return sign | 0x7F800000u;                                      /* infinity */
    case 3: return sign | 0x7FC00000u | (r32() & 0x003FFFFFu);              /* quiet NaN */
    case 4: return sign | 0x7F800000u | (r32() % 0x003FFFFFu + 1u);         /* signalling NaN */
    case 5: return sign | 0x7F7FFFFFu - r32() % 4u;                         /* the largest */
    case 6: return sign | 0x00800000u + r32() % 4u;                         /* the smallest normal */
    case 7: return sign | ((r32() % 40u + 1u) << 23) | (r32() & 0x007FFFFFu);   /* tiny: products underflow */
    case 8: return sign | ((r32() % 40u + 214u) << 23) | (r32() & 0x007FFFFFu); /* huge: products overflow */
    case 9: return sign | 0x3F800000u;                                      /* one */
    default: return sign | ((r32() % 24u + 115u) << 23) | (r32() & 0x007FFFFFu); /* 2^-12 .. 2^12 */
    }
}
/* a case's flavour: 0 every value an ordinary number; 4 and 5: any_bits; 1 ordinary with zeros and ones mixed in (a real matrix);
 * 2 one odd value among ordinary ones; 3 anything */
static uint32_t any_bits(int flavour) {
    switch (flavour) {
    case 0: return float_bits(10);
    case 1: { const uint32_t k = r32() % 8u; return float_bits(k < 3 ? 0 : k < 4 ? 9 : 10); }
    case 2: return r32() % 14u == 0 ? float_bits((int)(r32() % 9u)) : float_bits(r32() % 4u ? 10 : 0);
    case 3: return float_bits((int)(r32() % 14u));
    case 4: {   /* products at the smallest normal number: fused results that are flushed, or just not */
        const uint32_t k = r32() % 8u;
        if (k == 0) return float_bits(9);
        if (k == 1) return float_bits(0);
        return (r32() & 0x80000000u) | ((r32() % 4u + 62u) << 23) | (r32() & 0x007FFFFFu);
    }
    default: {  /* small whole numbers: sums that cancel exactly with factors that are not zero */
        const float f = (float)((int)(r32() % 9u) - 4);
        uint32_t b;
        __builtin_memcpy(&b, &f, 4);
        return b;
    }
    }
}
static void put_bits(float *p, uint32_t b) { sim_st32(p, b); }

#define LCB ((uint8_t *)PPC_AT(0xE0000000u))
#define ARG 0x80000000u
#define NARG 0x400u
static uint8_t snap_lc[0x2000], snap_arg[NARG], res_lc[0x2000], res_arg[NARG];
typedef struct { float f[4]; int32_t angle; uint32_t p[3]; } args_t;
typedef void (*entry_fn)(const args_t *a);
#define P(i) ((float *)PPC_AT(a->p[i]))
#define E0(name, call) static void name(const args_t *a) { (void)a; call; }
E0(e_E1B0, ppc_mtx_lbl_8006E1B0(P(0), P(1))) E0(e_E1C0, ppc_mtx_lbl_8006E1C0(P(0), P(1)))
E0(e_E1D8, ppc_mtx_lbl_8006E1D8(P(1), a->f[0], a->f[1], a->f[2])) E0(e_E1F0, ppc_mtx_lbl_8006E1F0(P(1), a->f[0], a->f[1], a->f[2]))
E0(e_E250, ppc_mtx_fn_8006E250(P(0), P(1))) E0(e_E294, ppc_mtx_fn_8006E294(P(1)))
E0(e_E2B0, ppc_mtx_fn_8006E2B0(P(0), P(1))) E0(e_E2C0, ppc_mtx_lbl_8006E2C0(P(1), a->f[0], a->f[1], a->f[2]))
E0(e_E0A4, ppc_mtx_lbl_8006E0A4(P(0))) E0(e_E0B4, ppc_mtx_lbl_8006E0B4(a->f[0], a->f[1], a->f[2]))
E0(e_E0C8, ppc_mtx_lbl_8006E0C8(P(0))) E0(e_E0D8, ppc_mtx_lbl_8006E0D8(a->f[0], a->f[1], a->f[2]))
E0(e_D9D8, ppc_mtx_lbl_8006D9D8(P(0))) E0(e_D9E8, ppc_mtx_lbl_8006D9E8(a->f[0], a->f[1], a->f[2]))
E0(e_rotx, ppc_mtx_mathutil_mtxA_rotate_x(a->angle)) E0(e_roty, ppc_mtx_mathutil_mtxA_rotate_y(a->angle))
E0(e_rotz, ppc_mtx_mathutil_mtxA_rotate_z(a->angle))
E0(e_rotxc, ppc_mtx_mathutil_mtxA_rotate_x__fzgx_offset_C(a->f[0], a->f[1]))
E0(e_rotzc, ppc_mtx_mathutil_mtxA_rotate_z__fzgx_offset_C(a->f[0], a->f[1]))
E0(e_DFC4, ppc_mtx_lbl_8006DFC4(P(0))) E0(e_DFD8, ppc_mtx_lbl_8006DFD8(P(0))) E0(e_DFE8, ppc_mtx_lbl_8006DFE8(P(0)))
E0(e_DFFC, ppc_mtx_lbl_8006DFFC(P(0), P(1), P(2)))
E0(e_DF44, ppc_mtx_lbl_8006DF44())
E0(e_D758, ppc_mtx_lbl_8006D758()) E0(e_D784, ppc_mtx_lbl_8006D784(P(2))) E0(e_D7DC, ppc_mtx_lbl_8006D7DC(P(0)))
E0(e_D7F4, ppc_mtx_lbl_8006D7F4(a->f[0], a->f[1], a->f[2])) E0(e_D848, ppc_mtx_lbl_8006D848(a->f[0]))
E0(e_D860, ppc_mtx_lbl_8006D860(a->f[0], a->f[1], a->f[2])) E0(e_D89C, ppc_mtx_lbl_8006D89C(a->f[0], a->f[1]))
E0(e_D890, ppc_mtx_lbl_8006D890(a->angle)) E0(e_D8E4, ppc_mtx_lbl_8006D8E4(a->f[0], a->f[1]))
E0(e_D8D8, ppc_mtx_lbl_8006D8D8(a->angle)) E0(e_D91C, ppc_mtx_lbl_8006D91C(a->angle))
E0(e_E13C, ppc_mtx_lbl_8006E13C(P(0))) E0(e_E14C, ppc_mtx_lbl_8006E14C(a->f[0]))
E0(e_E15C, ppc_mtx_lbl_8006E15C(a->f[0], a->f[1], a->f[2]))
E0(e_push, ppc_mtx_lbl_8006DAEC()) E0(e_pop, ppc_mtx_lbl_8006DB30()) E0(e_DBAC, ppc_mtx_lbl_8006DBAC(P(0)))
E0(e_DB74, ppc_mtx_lbl_8006DB74(P(2))) E0(e_DBE4, ppc_mtx_lbl_8006DBE4()) E0(e_DCA4, ppc_mtx_lbl_8006DCA4())
E0(e_DCDC, ppc_mtx_lbl_8006DCDC()) E0(e_DD14, ppc_mtx_lbl_8006DD14(P(0), P(2)))
E0(e_DC6C, ppc_mtx_lbl_8006DC6C(P(0)))
E0(e_quat, ppc_mtx_mathutil_mtxA_from_quat(P(0)))
E0(e_DA50, ppc_mtx_lbl_8006DA50())
static const struct { const char *name; entry_fn fn; int group; } entries[] = {
    {"8006E1B0 mtxA*point", e_E1B0, K_XFORM}, {"8006E1C0 mtxA*direction", e_E1C0, K_XFORM},
    {"8006E1D8 mtxA*(x,y,z,1)", e_E1D8, K_XFORM}, {"8006E1F0 mtxA*(x,y,z,0)", e_E1F0, K_XFORM},
    {"8006E250 point into frame", e_E250, K_FRAME}, {"8006E294 origin into frame", e_E294, K_FRAME},
    {"8006E2B0 direction into frame", e_E2B0, K_FRAME}, {"8006E2C0 (x,y,z) into frame", e_E2C0, K_FRAME},
    {"8006E0A4 translate v", e_E0A4, K_TRANS}, {"8006E0B4 translate x,y,z", e_E0B4, K_TRANS},
    {"8006E0C8 translate -v", e_E0C8, K_TRANS}, {"8006E0D8 translate -x,-y,-z", e_E0D8, K_TRANS},
    {"8006D9D8 mtxA=mtxB*translation v", e_D9D8, K_TRANS}, {"8006D9E8 mtxA=mtxB*translation x,y,z", e_D9E8, K_TRANS},
    {"rotate_x", e_rotx, K_ROT}, {"rotate_y", e_roty, K_ROT}, {"rotate_z", e_rotz, K_ROT},
    {"rotate_x (sin, cos)", e_rotxc, K_ROT}, {"rotate_z (sin, cos)", e_rotzc, K_ROT},
    {"8006DFC4 mtxA*=m", e_DFC4, K_MULT}, {"8006DFD8 mtxA=m*mtxA", e_DFD8, K_MULT},
    {"8006DFE8 mtxA=mtxB*m", e_DFE8, K_MULT}, {"8006DFFC dst=l*r", e_DFFC, K_MULT},
    {"8006DF44 rigid inverse", e_DF44, K_INV},
    {"8006D758 identity", e_D758, K_SET}, {"8006D784 m=identity", e_D784, K_SET}, {"8006D7DC set translate v", e_D7DC, K_SET},
    {"8006D7F4 set translate", e_D7F4, K_SET}, {"8006D848 set scale s", e_D848, K_SET}, {"8006D860 set scale", e_D860, K_SET},
    {"8006D89C set rotation x (sin, cos)", e_D89C, K_SET}, {"8006D890 set rotation x", e_D890, K_SET},
    {"8006D8E4 set rotation y (sin, cos)", e_D8E4, K_SET}, {"8006D8D8 set rotation y", e_D8D8, K_SET},
    {"8006D91C set rotation z", e_D91C, K_SET},
    {"8006E13C scale v", e_E13C, K_SCALE}, {"8006E14C scale s", e_E14C, K_SCALE}, {"8006E15C scale x,y,z", e_E15C, K_SCALE},
    {"8006DAEC push", e_push, K_COPY}, {"8006DB30 pop", e_pop, K_COPY}, {"8006DBAC mtxA=m", e_DBAC, K_COPY},
    {"8006DB74 m=mtxA", e_DB74, K_COPY}, {"8006DBE4 mtxA=top", e_DBE4, K_COPY}, {"8006DCA4 mtxA=mtxB", e_DCA4, K_COPY},
    {"8006DCDC mtxB=mtxA", e_DCDC, K_COPY}, {"8006DD14 dst=src", e_DD14, K_COPY},
    {"8006DC6C mtxA 3x3=m 3x3", e_DC6C, K_COPY9},
    {"mtxA_from_quat", e_quat, K_QUAT},
    {"8006DA50 unit columns", e_DA50, K_UNIT},
};
#define N_ENTRIES (sizeof entries / sizeof entries[0])
static void lc_constants(void) {
    ppc_lc_t *lc = PPC_LC;
    sim_stf(&lc->zero, 0.0f), sim_stf(&lc->one, 1.0f), sim_stf(&lc->half, 0.5f);
    lc->pair_a[0] = 0, lc->pair_a[1] = 1, lc->pair_b[0] = 1, lc->pair_b[1] = 0;
    sim_st32(&lc->mtx_sp, 0xE0001000u);
}
static void set_mxcsr(uint32_t v) { __asm__ volatile("ldmxcsr %0" : : "m"(v)); }

static int diff(long n, uint64_t seed) {
    int failures = 0;
    static const uint32_t modes[2] = {0x9FC0u, 0x1F80u};
    for (int fm = 0; fm < (PPC_PLAIN_FORMS ? 1 : 2); fm++) {
        set_mxcsr(modes[fm]);
        rs = seed + (uint64_t)fm;
        for (unsigned e = 0; e < N_ENTRIES; e++) {
            long differing = 0, fast = 0, fell = 0, nans = 0;
            long by_flavour[6][2] = {{0}};
            for (long c = 0; c < n; c++) {
                const int flavour = (int)(r32() % 6u);
                args_t a;
                /* memory: mtxA, mtxB, the stack's top and three argument areas (which sometimes alias each other or mtxA) */
                for (int i = 0; i < 24; i++)
                    put_bits((float *)LCB + i, any_bits(flavour));
                for (int i = 0; i < 24; i++)
                    put_bits((float *)(LCB + 0x1000 - 0x30) + i, any_bits(flavour));
                for (unsigned i = 0; i < NARG / 4; i++)
                    put_bits((float *)PPC_AT(ARG) + i, any_bits(flavour));
                lc_constants();
                if (r32() % 64u == 0)
                    sim_st32(&PPC_LC->zero, any_bits(3)), sim_st32(&PPC_LC->one, any_bits(3));   /* (never so in a race: the code reads them) */
                for (int i = 0; i < 3; i++) {
                    const uint32_t k = r32() % 16u;
                    a.p[i] = k == 0 ? 0xE0000000u : k == 1 && i ? a.p[0] : k == 2 ? 0xE0000030u : ARG + 0x100u * (unsigned)i + 4u * (r32() % 8u);
                }
                for (int i = 0; i < 4; i++) {
                    const uint32_t b = any_bits(flavour);
                    __builtin_memcpy(&a.f[i], &b, 4);
                }
                a.angle = (int32_t)r32();
                memcpy(snap_lc, LCB, sizeof snap_lc), memcpy(snap_arg, PPC_AT(ARG), NARG);
                /* the old code */
                ppc_mtx_mode = 2;
                entries[e].fn(&a);
                memcpy(res_lc, LCB, sizeof res_lc), memcpy(res_arg, PPC_AT(ARG), NARG);
                /* the fast path (mode 2 counts whether it took it; its own compare is counted too) */
                memcpy(LCB, snap_lc, sizeof snap_lc), memcpy(PPC_AT(ARG), snap_arg, NARG);
                const uint64_t f0 = ppc_mtx_check_n[entries[e].group][1], d0 = ppc_mtx_check_n[entries[e].group][3],
                               n0 = ppc_mtx_check_n[entries[e].group][0];
                ppc_mtx_mode = 1;
                entries[e].fn(&a);
                const int took = ppc_mtx_check_n[entries[e].group][1] != f0;
                if (ppc_mtx_check_n[entries[e].group][3] != d0 || ppc_mtx_check_n[entries[e].group][0] != n0 + 1) {
                    differing++;
                    if (failures++ < 10)
                        printf("  THE CHECK: %s, mxcsr %04x, case %ld, flavour %d: it counted %s\n", entries[e].name, modes[fm], c, flavour,
                               ppc_mtx_check_n[entries[e].group][0] != n0 + 1 ? "no call or more than one" : "a difference");
                }
                if (memcmp(res_lc, LCB, sizeof res_lc) || memcmp(res_arg, PPC_AT(ARG), NARG)) {   /* (the check leaves the old code's memory) */
                    differing++;
                    if (failures++ < 10)
                        printf("  THE CHECK'S MEMORY: %s, mxcsr %04x, case %ld, flavour %d\n", entries[e].name, modes[fm], c, flavour);
                }
                memcpy(LCB, snap_lc, sizeof snap_lc), memcpy(PPC_AT(ARG), snap_arg, NARG);
                ppc_mtx_mode = 0;
                entries[e].fn(&a);
                fast += took, fell += !took, by_flavour[flavour][took]++;
                /* a word that is a NaN on both sides with other bits: counted apart (which NaN of two an operation
                 * keeps is the compiler's operand order, in today's code too: ppc_ops.h) */
                int real = 0, nan_only = 0;
                for (unsigned i = 0; i < sizeof res_lc + NARG; i += 4) {
                    const uint32_t x = i < sizeof res_lc ? __builtin_bswap32(*(uint32_t *)(res_lc + i)) : __builtin_bswap32(*(uint32_t *)(res_arg + i - sizeof res_lc));
                    const uint32_t y = i < sizeof res_lc ? sim_ld32(LCB + i) : sim_ld32((uint8_t *)PPC_AT(ARG) + i - sizeof res_lc);
                    if (x == y)
                        continue;
                    (void)nan_only;
                    real = 1;   /* (every bit: a NaN is the old code's own in both runs) */
                }
                nans += nan_only && !real;
                if (real) {
                    differing++;
                    if (failures++ < 10) {
                        printf("  DIFFERS: %s, mxcsr %04x, case %ld, flavour %d, fast path %s\n", entries[e].name, modes[fm], c, flavour, took ? "taken" : "not taken");
                        for (unsigned i = 0; i < sizeof res_lc; i += 4)
                            if (memcmp(res_lc + i, LCB + i, 4))
                                printf("    cache +%03x: today %08x fast %08x (start %08x)\n", i, __builtin_bswap32(*(uint32_t *)(res_lc + i)),
                                       sim_ld32(LCB + i), __builtin_bswap32(*(uint32_t *)(snap_lc + i)));
                        for (unsigned i = 0; i < NARG; i += 4)
                            if (memcmp(res_arg + i, (uint8_t *)PPC_AT(ARG) + i, 4))
                                printf("    args +%03x: today %08x fast %08x\n", i, __builtin_bswap32(*(uint32_t *)(res_arg + i)), sim_ld32((uint8_t *)PPC_AT(ARG) + i));
                    }
                }
            }
            unsigned long fixed = 0;
#ifdef PPC_COVERAGE
            fixed = ppc_cover[100], ppc_cover[100] = 0;
#endif
            printf("%s|mxcsr %04x|%ld cases|%ld differing|fast path stored %ld (ordinary %ld of %ld, with zeros %ld of %ld, one odd value %ld of %ld, anything %ld of %ld, "
                   "at the smallest normal %ld of %ld, cancelling %ld of %ld)|slow fused lanes made in place %lu\n",
                   entries[e].name, modes[fm], n, differing, fast, by_flavour[0][1], by_flavour[0][0] + by_flavour[0][1], by_flavour[1][1],
                   by_flavour[1][0] + by_flavour[1][1], by_flavour[2][1], by_flavour[2][0] + by_flavour[2][1], by_flavour[3][1],
                   by_flavour[3][0] + by_flavour[3][1], by_flavour[4][1], by_flavour[4][0] + by_flavour[4][1], by_flavour[5][1],
                   by_flavour[5][0] + by_flavour[5][1], fixed);
            (void)fell, (void)nans;
        }
    }
    printf("diff: %d failing cases\n", failures);
    return failures != 0;
}

static void bench(void) {
    set_mxcsr(0x9FC0u);
    lc_constants();
    float *mats = (float *)PPC_AT(0x80010000u), *vecs = (float *)PPC_AT(0x80020000u), *outs = (float *)PPC_AT(0x80030000u);
    uint32_t r = 12345;
    /* rigid matrices: a rotation about y with a translation (real zeros and ones in them), and points */
    for (int k = 0; k < 64; k++) {
        const double an = k * 0.37;
        const float c = (float)__builtin_cos(an), s = (float)__builtin_sin(an);
        const float m[12] = {c, 0, s, (float)(k * 13 % 97) - 40.0f, 0, 1, 0, (float)(k % 7) * 3.5f, -s, 0, c, (float)(k * 29 % 61) - 30.0f};
        for (int i = 0; i < 12; i++)
            sim_stf(&mats[k * 12 + i], m[i]);
    }
    for (int i = 0; i < 64 * 4; i++) { r = r * 1103515245u + 12345u; sim_stf(&vecs[i], (float)(r >> 8) / 16777216.0f * 10.0f + 0.1f); }
    const int N = 4000000;
    static const char *const names[] = {"8006E1B0 mtxA*point", "8006E0B4 translate", "rotate_y", "8006DFC4 mtxA*=m", "8006DF44 rigid inverse",
                                        "8006DAEC+DB30 push, pop", "8006DBAC mtxA=m", "8006D758 identity",
                                        "sequence: push, translate, rotate_y, 4 points, pop (a call)",
                                        "sequence: mtxA=m, mtxA*=m, rigid inverse, 2 points (a call)",
                                        "8006E2B0 direction into frame", "8006DC6C 3x3 to mtxA, rotate_y, point (a call)"};
    static const int calls[] = {1, 1, 1, 1, 1, 2, 1, 1, 8, 5, 1, 3};
    volatile float sink = 0;
    for (int f = 0; f < 12; f++) {
        double best[2] = {1e30, 1e30};
        for (int round = 0; round < 7; round++)
            for (int mode = 0; mode < 2; mode++) {
                ppc_mtx_mode = mode ? 0 : 2;
                ppc_mtx_lbl_8006DBAC(&mats[0]);
                const double t0 = now();
                for (int i = 0; i < N; i++) {
                    const int k = i & 63;
                    switch (f) {
                    case 0: ppc_mtx_lbl_8006E1B0(&vecs[k * 4], &outs[k * 4]); break;
                    case 1: ppc_mtx_lbl_8006E0B4(LD(&vecs[k * 4]), LD(&vecs[k * 4 + 1]), LD(&vecs[k * 4 + 2])); if ((i & 15) == 0) ppc_mtx_lbl_8006DBAC(&mats[k * 12]); break;
                    case 2: ppc_mtx_mathutil_mtxA_rotate_y((int32_t)(i * 977)); if ((i & 15) == 0) ppc_mtx_lbl_8006DBAC(&mats[k * 12]); break;
                    case 3: ppc_mtx_lbl_8006DFC4(&mats[k * 12]); if ((i & 15) == 0) ppc_mtx_lbl_8006DBAC(&mats[k * 12]); break;
                    case 4: ppc_mtx_lbl_8006DF44(); break;
                    case 5: ppc_mtx_lbl_8006DAEC(); ppc_mtx_lbl_8006DB30(); break;
                    case 6: ppc_mtx_lbl_8006DBAC(&mats[k * 12]); break;
                    case 7: ppc_mtx_lbl_8006D758(); break;
                    case 8:
                        ppc_mtx_lbl_8006DAEC();
                        ppc_mtx_lbl_8006E0B4(LD(&vecs[k * 4]), LD(&vecs[k * 4 + 1]), LD(&vecs[k * 4 + 2]));
                        ppc_mtx_mathutil_mtxA_rotate_y((int32_t)(i * 977));
                        for (int j = 0; j < 4; j++)
                            ppc_mtx_lbl_8006E1B0(&vecs[((k + j) & 63) * 4], &outs[((k + j) & 63) * 4]);
                        ppc_mtx_lbl_8006DB30();
                        break;
                    case 9:
                        ppc_mtx_lbl_8006DBAC(&mats[k * 12]);
                        ppc_mtx_lbl_8006DFC4(&mats[((k + 5) & 63) * 12]);
                        ppc_mtx_lbl_8006DF44();
                        ppc_mtx_lbl_8006E1B0(&vecs[k * 4], &outs[k * 4]);
                        ppc_mtx_lbl_8006E1B0(&vecs[((k + 1) & 63) * 4], &outs[((k + 1) & 63) * 4]);
                        break;
                    case 10: ppc_mtx_fn_8006E2B0(&vecs[k * 4], &outs[k * 4]); break;
                    case 11:
                        ppc_mtx_lbl_8006DC6C(&mats[k * 12]);
                        ppc_mtx_mathutil_mtxA_rotate_y((int32_t)(i * 977));
                        ppc_mtx_lbl_8006E1B0(&vecs[k * 4], &outs[k * 4]);
                        break;
                    }
                }
                const double t = (now() - t0) / N / calls[f];
                best[mode] = t < best[mode] ? t : best[mode];
            }
        sink += LD(&outs[0]);
        printf("%s|old %.2f ns|fast %.2f ns (%+.0f%%)\n", names[f], best[0], best[1], 100 * (best[1] / best[0] - 1));
    }
    ppc_mtx_mode = 0;
}

int main(int argc, char **argv) {
    uint8_t *bias = (uint8_t *)0x200000000000ull;
    if (mmap(bias + 0x80000000u, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED ||
        mmap(bias + 0xE0000000u, 1 << 18, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED)
        return 1;
    ppc_mem_bias = bias;
    for (int i = 0; i <= 0x4000; i++)
        tab[i] = (float)__builtin_sin(i * 3.14159265358979 / 32768.0);
    ppc_mtx_sin_table = tab;
    if (argc >= 2 && !strcmp(argv[1], "diff"))
        return diff(argc > 2 ? atol(argv[2]) : 200000, argc > 3 ? strtoull(argv[3], 0, 0) : 1);
    bench();
    return 0;
}
