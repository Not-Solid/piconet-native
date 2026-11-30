/* t_mtx.c: the matrix library (ppc_mtx.c) against the recompiled game's closed bodies.
 *   t_mtx N FILTER SEED    N cases a function; FILTER a part of a name or "all"
 * A case: one NaN payload, noise in every register the function is not given, the inputs written to both
 * sides, both run, results and memory compared. All of main RAM and the locked cache are compared every
 * 65,536 cases and at the end of each function. */
#include "harness.h"
#include "closed_syms.h"
#include "../ppc_mtx.h"

#define A0 0x80400000u /* scratch areas for arguments, apart from each other */
#define A1 0x80400100u
#define A2 0x80400200u
#define NP(ea) PPC_PTR(float, ea)

static int bad;
#define CALL(addr) bad |= call_guest(0x##addr##u)

/* an argument the assembly narrows itself: mostly singles, sometimes a double that is none */
static double any_double_arg(void) {
    float f = any_float();
    if (r32() % 8 == 0 && f == f && f - f == 0)
        return (double)f * (1.0 + (unit() - 0.5) * 1e-6) + (unit() - 0.5) * 1e-40;
    return (double)f;
}
static double root_arg(void) {
    switch (r32() % 6) {
    case 0: return (double)bitsf(0x00800000u + r32() % 0x7F000000u); /* every exponent and estimate-table row */
    case 1: { /* the estimate table's row boundaries */
        uint32_t row = r32() % 64u, e = r32() % 254u + 1u;
        return (double)bitsf((e << 23) | ((row << 18) + r32() % 5u - 2u));
    }
    case 2: return (double)(float)(unit() * 1e6);
    case 3: return (double)(float)(unit() * 4.0);
    default: return any_double_arg();
    }
}
static int32_t any_angle(void) {
    switch (r32() % 6) {
    case 0: return (int32_t)r32();
    case 1: return (int32_t)((r32() % 9u - 4u) + (r32() % 8u) * 0x2000u);
    default: return (int32_t)(int16_t)r32();
    }
}

static void t_8006D0B4(void) {
    double x = root_arg();
    G.fpr[1] = x;
    CALL(8006D0B4);
    float r;
    NATIVE(r = ppc_mtx_lbl_8006D0B4(x));
    bad |= cmp_f(G.fpr[1], r, "f1");
    if (bad && failures < 20)
        printf("  x = %016llx (%a)\n", (unsigned long long)dbits(x), x);
}
static void t_8006D0E8(void) {
    double x = root_arg();
    G.fpr[1] = x;
    CALL(8006D0E8);
    float r;
    NATIVE(r = ppc_mtx_lbl_8006D0E8(x));
    bad |= cmp_f(G.fpr[1], r, "f1");
    if (bad && failures < 20)
        printf("  x = %016llx (%a)\n", (unsigned long long)dbits(x), x);
}
static void t_8006D118(void) {
    double x = root_arg();
    G.fpr[1] = x;
    G.gpr[3] = A0;
    put32(A0, r32());
    CALL(8006D118);
    float r;
    NATIVE(r = ppc_mtx_lbl_8006D118(NP(A0), x));
    bad |= cmp_f(G.fpr[1], r, "f1") | cmp_words(A0, 1, "root");
}
static void t_8006D188(void) {
    int32_t a = any_angle();
    G.gpr[3] = (uint32_t)a;
    CALL(8006D188);
    float r;
    NATIVE(r = ppc_mtx_lbl_8006D188(a));
    bad |= cmp_f(G.fpr[1], r, "f1");
}
static void t_8006D1B8(void) {
    int32_t a = any_angle();
    G.gpr[3] = (uint32_t)a;
    G.gpr[4] = A0;
    CALL(8006D1B8);
    NATIVE(ppc_mtx_lbl_8006D1B8(a, NP(A0)));
    bad |= cmp_words(A0, 2, "sin, cos");
}
static void t_8006D1BC(void) {
    int32_t a = any_angle();
    G.gpr[3] = (uint32_t)a;
    G.gpr[4] = A0;
    G.gpr[5] = r32() % 8 ? A1 : A0; /* both to one place: the cosine is stored last */
    CALL(8006D1BC);
    NATIVE(ppc_mtx_lbl_8006D1BC(a, NP(A0), NP(G.gpr[5])));
    bad |= cmp_words(A0, 1, "sin") | cmp_words(A1, 1, "cos");
}
static void t_8006D1C4(void) {
    int32_t a = any_angle();
    G.gpr[3] = (uint32_t)a;
    CALL(8006D1C4);
    ppc_sincos_t r;
    NATIVE(r = ppc_mtx_lbl_8006D1C4(a));
    bad |= cmp_f(G.fpr[1], r.sin, "f1") | cmp_f(G.fpr[2], r.cos, "f2");
}
static void t_8006D21C(void) {
    int32_t a = any_angle();
    G.gpr[3] = (uint32_t)a;
    CALL(8006D21C);
    float r;
    NATIVE(r = ppc_mtx_lbl_8006D21C(a));
    bad |= cmp_f(G.fpr[1], r, "f1");
}

/* operands for the arc functions: related magnitudes, the diagonal, the table's steps */
static void arc_pair(double *y, double *x) {
    float a = any_float(), b = any_float();
    switch (r32() % 6) {
    case 0: b = bitsf((fbits(a) & 0x7FFFFFFFu) | (r32() & 0x80000000u)); break;                    /* |y| == |x| */
    case 1: b = bitsf(fbits(a) + r32() % 5u - 2u); break;                                          /* neighbours */
    case 2: b = a * (float)(unit() * 2); break;
    case 3: a = (float)(int)(r32() % 4097u) * (1.0f / 4096.0f) * b; break;                         /* on a table step */
    default: break;
    }
    *y = r32() % 8 ? (double)a : (double)a * (1.0 + (unit() - 0.5) * 1e-7);
    *x = r32() % 8 ? (double)b : (double)b * (1.0 + (unit() - 0.5) * 1e-7);
    if (*y != *y) *y = (double)bitsf(case_nan);
    if (*x != *x) *x = (double)bitsf(case_nan);
}
static void t_8006D24C(void) {
    double y, x;
    arc_pair(&y, &x);
    G.fpr[1] = y;
    G.fpr[2] = x;
    uint32_t cr = G.cr;
    CALL(8006D24C);
    int32_t r;
    NATIVE(r = ppc_mtx_lbl_8006D24C(y, x));
    bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3") | cmp_u(G.cr, cr, "CR kept");
    if (bad && failures < 20)
        printf("  y = %a, x = %a\n", y, x);
}
static double arc_arg(void) {
    double y, x;
    arc_pair(&y, &x);
    switch (r32() % 4) {
    case 0: return y;
    case 1: return (double)(float)(unit() * 2.2 - 1.1);
    case 2: return (double)bitsf((r32() & 0x80000000u) | (0x3F800000u + r32() % 33u - 16u));
    default: return (double)(float)(y / x);
    }
}
static void t_8006D2AC(void) {
    double x = arc_arg();
    if (x != x) x = (double)bitsf(case_nan);
    G.fpr[1] = x;
    G.cr &= ~0x00000008u; /* CR7's LT: retail reads this leftover for an infinity; the native code has none */
    CALL(8006D2AC);
    int32_t r;
    NATIVE(r = ppc_mtx_lbl_8006D2AC(x));
    bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3");
    if (bad && failures < 20)
        printf("  x = %a\n", x);
}
static void t_8006D3D0(void) {
    float x = test_canon((float)arc_arg());
    if (x != x) x = bitsf(case_nan);
    G.fpr[1] = (double)x;
    G.cr &= ~0x00000008u;
    CALL(8006D3D0);
    int32_t r;
    NATIVE(r = ppc_mtx_lbl_8006D3D0(x));
    bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3");
    if (bad && failures < 20)
        printf("  x = %a\n", (double)x);
}
static void t_8006D46C(void) {
    float x = test_canon((float)arc_arg());
    if (x != x) x = bitsf(case_nan);
    G.fpr[1] = (double)x;
    G.cr &= ~0x00000008u;
    CALL(8006D46C);
    int32_t r;
    NATIVE(r = ppc_mtx_lbl_8006D46C(x));
    bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3");
    if (bad && failures < 20)
        printf("  x = %a\n", (double)x);
}

/* ---- vectors and matrices ---- */
static float mat_float(void) { return r32() % 2 ? edge_float((float)(unit() * 2 - 1)) : any_float(); }
/* a float argument: a register never holds a denormal single or a signalling NaN (ppc_ops.h) */
static float arg_float(void) { return test_canon(mat_float()); }
static void fill(uint32_t ea, int n) {
    for (int i = 0; i < n; i++)
        putf(ea + 4u * (uint32_t)i, mat_float());
}
#define MTXA 0xE0000000u
#define MTXB 0xE0000030u
#define STACK_AT 0xE0000800u /* the matrix stack's top for a case; three matrices below and above are compared */
/* everything a matrix function can read or write: both matrices, a stack, three argument areas of 16 floats */
static void scene(void) {
    fill(MTXA, 12);
    fill(MTXB, 12);
    fill(STACK_AT - 0x60u, 48);
    put32(0xE0000094u, STACK_AT);
    fill(A0, 16);
    fill(A1, 16);
    fill(A2, 16);
}
static void scene_check(void) {
    bad |= cmp_lc() | cmp_words(STACK_AT - 0x90u, 0x120 / 4, "matrix stack") | cmp_words(A0, 16, "area 0") |
           cmp_words(A1, 16, "area 1") | cmp_words(A2, 16, "area 2");
}
/* a second pointer: its own area, the first one (in place), or overlapping it */
static uint32_t alias(uint32_t first, uint32_t own) {
    switch (r32() % 6) {
    case 0: return first;
    case 1: return first + 4u * (r32() % 4u);
    default: return own;
    }
}
#define F(i) (float)G.fpr[i]
#define SETF3 float x = arg_float(), y = arg_float(), z = arg_float(); G.fpr[1] = (double)x; G.fpr[2] = (double)y; G.fpr[3] = (double)z

static void t_8006D534(void) {
    scene();
    G.gpr[3] = A0; G.gpr[4] = alias(A0, A1);
    uint32_t b = G.gpr[4];
    CALL(8006D534);
    float r;
    NATIVE(r = ppc_mtx_lbl_8006D534(NP(A0), NP(b)));
    bad |= cmp_f(G.fpr[1], r, "f1");
    scene_check();
}
static void t_8006D5A4(void) {
    scene();
    float t = arg_float();
    uint32_t b = alias(A0, A1), o = r32() % 3 ? A2 : (r32() & 1 ? A0 : b);
    G.gpr[3] = A0; G.gpr[4] = b; G.gpr[5] = o; G.fpr[1] = (double)t;
    CALL(8006D5A4);
    NATIVE(ppc_mtx_lbl_8006D5A4(NP(A0), NP(b), NP(o), t));
    scene_check();
}
static void t_8006D5F0(void) {
    scene();
    float len = arg_float();
    uint32_t d = alias(A0, A1);
    G.gpr[3] = A0; G.gpr[4] = d; G.fpr[1] = (double)len;
    CALL(8006D5F0);
    NATIVE(ppc_mtx_lbl_8006D5F0(NP(A0), NP(d), len));
    scene_check();
}
static void t_8006D668(void) {
    scene();
    G.gpr[3] = A0;
    CALL(8006D668);
    float r;
    NATIVE(r = ppc_mtx_lbl_8006D668(NP(A0)));
    bad |= cmp_f(G.fpr[1], r, "f1");
    scene_check();
}
static void t_8006D6FC(void) {
    scene();
    uint32_t b = alias(A0, A1);
    G.gpr[3] = A0; G.gpr[4] = b;
    CALL(8006D6FC);
    float r;
    NATIVE(r = ppc_mtx_lbl_8006D6FC(NP(A0), NP(b)));
    bad |= cmp_f(G.fpr[1], r, "f1");
    scene_check();
}
/* no arguments */
#define T_VOID(addr, name) static void t_##addr(void) { scene(); CALL(addr); NATIVE(name()); scene_check(); }
/* one pointer in r3 */
#define T_PTR(addr, name) static void t_##addr(void) { scene(); G.gpr[3] = A0; CALL(addr); NATIVE(name(NP(A0))); scene_check(); }
/* three floats */
#define T_F3(addr, name) static void t_##addr(void) { scene(); SETF3; CALL(addr); NATIVE(name(x, y, z)); scene_check(); }
/* an angle */
#define T_ANGLE(addr, name) static void t_##addr(void) { scene(); int32_t a = any_angle(); G.gpr[3] = (uint32_t)a; CALL(addr); NATIVE(name(a)); scene_check(); }
/* src, dst */
#define T_SRC_DST(addr, name) static void t_##addr(void) { scene(); uint32_t d = alias(A0, A1); G.gpr[3] = A0; G.gpr[4] = d; CALL(addr); NATIVE(name(NP(A0), NP(d))); scene_check(); }
/* dst, three floats */
#define T_DST_F3(addr, name) static void t_##addr(void) { scene(); SETF3; G.gpr[3] = A0; CALL(addr); NATIVE(name(NP(A0), x, y, z)); scene_check(); }

T_VOID(8006D758, ppc_mtx_lbl_8006D758)
T_PTR(8006D784, ppc_mtx_lbl_8006D784)
T_VOID(8006D7B0, ppc_mtx_lbl_8006D7B0)
T_PTR(8006D7DC, ppc_mtx_lbl_8006D7DC)
T_F3(8006D7F4, ppc_mtx_lbl_8006D7F4)
static void t_8006D848(void) { scene(); float x = arg_float(); G.fpr[1] = (double)x; CALL(8006D848); NATIVE(ppc_mtx_lbl_8006D848(x)); scene_check(); }
T_F3(8006D860, ppc_mtx_lbl_8006D860)
T_ANGLE(8006D890, ppc_mtx_lbl_8006D890)
static void t_8006D89C(void) { scene(); float x = arg_float(), y = arg_float(); G.fpr[1] = (double)x; G.fpr[2] = (double)y; CALL(8006D89C); NATIVE(ppc_mtx_lbl_8006D89C(x, y)); scene_check(); }
T_ANGLE(8006D8D8, ppc_mtx_lbl_8006D8D8)
static void t_8006D8E4(void) { scene(); float x = arg_float(), y = arg_float(); G.fpr[1] = (double)x; G.fpr[2] = (double)y; CALL(8006D8E4); NATIVE(ppc_mtx_lbl_8006D8E4(x, y)); scene_check(); }
T_ANGLE(8006D91C, ppc_mtx_lbl_8006D91C)
T_ANGLE(8006D95C, ppc_mtx_lbl_8006D95C)
T_ANGLE(8006D998, ppc_mtx_lbl_8006D998)
T_PTR(8006D9D8, ppc_mtx_lbl_8006D9D8)
T_F3(8006D9E8, ppc_mtx_lbl_8006D9E8)
T_VOID(8006DA50, ppc_mtx_lbl_8006DA50)
T_VOID(8006DAEC, ppc_mtx_lbl_8006DAEC)
T_VOID(8006DB30, ppc_mtx_lbl_8006DB30)
T_PTR(8006DB74, ppc_mtx_lbl_8006DB74)
T_PTR(8006DBAC, ppc_mtx_lbl_8006DBAC)
T_VOID(8006DBE4, ppc_mtx_lbl_8006DBE4)
T_VOID(8006DC20, ppc_mtx_lbl_8006DC20)
T_PTR(8006DC34, ppc_mtx_lbl_8006DC34)
T_PTR(8006DC6C, ppc_mtx_lbl_8006DC6C)
T_VOID(8006DCA4, ppc_mtx_lbl_8006DCA4)
T_VOID(8006DCDC, ppc_mtx_lbl_8006DCDC)
T_SRC_DST(8006DD14, ppc_mtx_lbl_8006DD14)
T_SRC_DST(8006DD48, ppc_mtx_lbl_8006DD48)
T_VOID(8006DD7C, ppc_mtx_lbl_8006DD7C)
T_VOID(8006DF44, ppc_mtx_lbl_8006DF44)
T_PTR(8006DFC4, ppc_mtx_lbl_8006DFC4)
T_PTR(8006DFD8, ppc_mtx_lbl_8006DFD8)
T_PTR(8006DFE8, ppc_mtx_lbl_8006DFE8)
static void t_8006DFFC(void) {
    scene();
    uint32_t r = alias(A0, A1), d = r32() % 3 ? A2 : (r32() & 1 ? A0 : r);
    G.gpr[3] = A0; G.gpr[4] = r; G.gpr[5] = d;
    CALL(8006DFFC);
    NATIVE(ppc_mtx_lbl_8006DFFC(NP(A0), NP(r), NP(d)));
    scene_check();
}
T_PTR(8006E0A4, ppc_mtx_lbl_8006E0A4)
T_F3(8006E0B4, ppc_mtx_lbl_8006E0B4)
T_PTR(8006E0C8, ppc_mtx_lbl_8006E0C8)
T_F3(8006E0D8, ppc_mtx_lbl_8006E0D8)
T_PTR(8006E13C, ppc_mtx_lbl_8006E13C)
static void t_8006E14C(void) { scene(); float x = arg_float(); G.fpr[1] = (double)x; CALL(8006E14C); NATIVE(ppc_mtx_lbl_8006E14C(x)); scene_check(); }
T_F3(8006E15C, ppc_mtx_lbl_8006E15C)
T_SRC_DST(8006E1B0, ppc_mtx_lbl_8006E1B0)
T_SRC_DST(8006E1C0, ppc_mtx_lbl_8006E1C0)
T_DST_F3(8006E1D8, ppc_mtx_lbl_8006E1D8)
T_DST_F3(8006E1F0, ppc_mtx_lbl_8006E1F0)
T_SRC_DST(8006E250, ppc_mtx_fn_8006E250)
T_PTR(8006E294, ppc_mtx_fn_8006E294)
T_SRC_DST(8006E2B0, ppc_mtx_fn_8006E2B0)
T_DST_F3(8006E2C0, ppc_mtx_lbl_8006E2C0)
T_ANGLE(8006E324, ppc_mtx_mathutil_mtxA_rotate_x)
/* the second entry: the sine in f1, the cosine in f2 */
static void t_8006E330(void) { scene(); float x = arg_float(), y = arg_float(); G.fpr[1] = (double)x; G.fpr[2] = (double)y; CALL(8006E330); NATIVE(ppc_mtx_mathutil_mtxA_rotate_x__fzgx_offset_C(x, y)); scene_check(); }
T_ANGLE(8006E398, ppc_mtx_mathutil_mtxA_rotate_y)
T_ANGLE(8006E424, ppc_mtx_mathutil_mtxA_rotate_z)
static void t_8006E430(void) { scene(); float x = arg_float(), y = arg_float(); G.fpr[1] = (double)x; G.fpr[2] = (double)y; CALL(8006E430); NATIVE(ppc_mtx_mathutil_mtxA_rotate_z__fzgx_offset_C(x, y)); scene_check(); }
/* the quaternion: anywhere in the areas, or in mtxA itself (every load comes before a store) */
static void t_8006E498(void) {
    scene();
    uint32_t q = r32() % 8 ? A0 : (r32() & 1 ? MTXA + 4u * (r32() % 9u) : A1);
    if (r32() % 2) { /* a unit quaternion, as the game passes */
        float v[4], n = 0;
        for (int i = 0; i < 4; i++) { v[i] = (float)(unit() * 2 - 1); n += v[i] * v[i]; }
        n = 1.0f / __builtin_sqrtf(n);
        for (int i = 0; i < 4; i++) putf(q + 4u * (uint32_t)i, v[i] * n);
    }
    G.gpr[3] = q;
    CALL(8006E498);
    NATIVE(ppc_mtx_mathutil_mtxA_from_quat(NP(q)));
    scene_check();
}
/* quaternions whose w component's first fused operation, ay by + az bz in double, is a tie between two singles
 * with a nonzero error below it (Jit64's tie correction decides it): ay = by = 1 + i 2^-23,
 * az, bz = 2^-12 (1 - u 2^-23), 2^-12 (1 -+ v 2^-23) with v -+ u = 2 i j, each quaternion scaled by a power of two */
static long quat_ties;
static void quat_tie(uint32_t a, uint32_t b) {
    int i = 1 + (int)(r32() % 4u), j = r32() % 2 ? i : 1 + (int)(r32() % 4u), up = r32() % 2;
    int u = 1 + (int)(r32() % (uint32_t)(2 * i * j - 1)), v = 2 * i * j - u;
    if (!up) /* the error below zero: (1 - u 2^-23)(1 + v 2^-23) with v - u = -2 i j */
        u = 2 * i * j + 1 + (int)(r32() % 8u), v = u - 2 * i * j;
    double ka = __builtin_ldexp(1.0, (int)(r32() % 41u) - 20), kb = __builtin_ldexp(1.0, (int)(r32() % 41u) - 20);
    double sa = r32() % 2 ? 1 : -1, sb = r32() % 2 ? 1 : -1;
    putf(a + 4, (float)(sa * ka * (1.0 + i * 0x1p-23)));
    putf(b + 4, (float)(sb * kb * (1.0 + j * 0x1p-23)));
    putf(a + 8, (float)(sa * ka * 0x1p-12 * (1.0 - u * 0x1p-23)));
    putf(b + 8, (float)(sb * kb * 0x1p-12 * (up ? 1.0 - v * 0x1p-23 : 1.0 + v * 0x1p-23)));
    if (r32() % 2) putf(a, 0.0f); /* x and w products out of the way, sometimes */
    if (r32() % 2) putf(a + 12, 0.0f);
    quat_ties++;
}
static void t_8006E540(void) {
    scene();
    uint32_t b = alias(A0, A1), d = r32() % 3 ? A2 : (r32() & 1 ? A0 : b);
    if (b != A0 && r32() % 4 == 0)
        quat_tie(A0, b);
    G.gpr[3] = d; G.gpr[4] = A0; G.gpr[5] = b;
    CALL(8006E540);
    NATIVE(ppc_mtx_mathutil_quat_mult(NP(d), NP(A0), NP(b)));
    scene_check();
}

#include "t_mtx_list.h"

int main(int argc, char **argv) {
    long n = argc > 1 ? atol(argv[1]) : 100000;
    const char *filter = argc > 2 ? argv[2] : "all";
    harness_init(argc, argv, getenv("DOL") ? getenv("DOL") : "main.dol");
    closed_enable_all();
    ppc_mtx_sin_table = host_table(0x80132820u, 0x4001);
    ppc_mtx_tan_table = host_table(0x80142840u, 0x4001);
    ppc_mtx_atan_table = host_table(0x80152860u, 0x2000);
    long total_fail = 0, total = 0;
    for (size_t t = 0; t < sizeof tests / sizeof tests[0]; t++) {
        if (strcmp(filter, "all") && !strstr(tests[t].name, filter))
            continue;
        failures = 0;
        case_what = tests[t].name;
        long i;
        for (i = 0; i < n && failures < 5; i++) {
            case_index = i;
            new_case_nan();
            noise_registers();
            bad = 0;
            native_mode_bad = 0;
            tests[t].one();
            bad |= native_mode_bad;
            if ((i & 0xFFFF) == 0xFFFF || i == n - 1)
                bad |= cmp_all();
            if (bad) {
                failures++;
                lc_reset();
            }
        }
        report(tests[t].name, i);
        total_fail += failures;
        total += i;
    }
    print_classes();
    if (quat_ties)
        printf("  quaternion products built as ties: %ld\n", quat_ties);
    printf("  recompiled bodies run: %ld closed (%ld of them left for the ordinary bodies part way), %ld ordinary only\n", ran_closed, ran_escaped, ran_ordinary);
    printf("t_mtx: %ld cases, %ld differences\n", total, total_fail);
    return total_fail != 0;
}
