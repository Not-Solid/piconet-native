/* t_rt.c: main.dol's runtime, SDK and string functions with no C (ppc_rt.c) against the recompiled game's
 * closed bodies.
 *   t_rt N FILTER SEED    N cases a function; FILTER a part of a name or "all" */
#include "harness.h"
#include "closed_syms.h"
#include "../ppc_rt.h"

#define A0 0x80400000u /* scratch areas for arguments */
#define A1 0x80400100u
#define NP(ea) PPC_PTR(float, ea)

static int bad;
#define CALL(addr) bad |= call_guest(0x##addr##u)

/* ---- __div2i: magnitudes of every size, signs, zero and -1 divisors, the most negative dividend ---- */
static uint64_t div_operand(void) {
    switch (r32() % 10) {
    case 0: return 0;
    case 1: return (uint64_t)(int64_t)-1;
    case 2: return 0x8000000000000000ull;
    case 3: return 1;
    case 4: return (uint64_t)(int64_t)(int32_t)r32();                     /* a sign-extended word */
    case 5: return r32();                                                 /* a high word of zero */
    case 6: return 0x8000000000000000ull + r32() % 4u - 2u;              /* around the most negative */
    default: {
        uint64_t v = ((uint64_t)r32() << 32 | r32()) ^ ((uint64_t)r32() << 48);
        unsigned sh = r32() % 64u; /* every magnitude */
        v >>= sh;
        return r32() % 2 ? 0u - v : v;
    }
    }
}
static void t_div2i(void) {
    uint64_t a = div_operand(), b = div_operand();
    if (r32() % 8 == 0 && b != 0) /* an exact multiple, a near one */
        a = b * (uint64_t)(r32() % 1000u) + (uint64_t)(int64_t)(int32_t)(r32() % 3u - 1u);
    G.gpr[3] = (uint32_t)(a >> 32); G.gpr[4] = (uint32_t)a; G.gpr[5] = (uint32_t)(b >> 32); G.gpr[6] = (uint32_t)b;
    CALL(800799DC);
    uint64_t r;
    NATIVE(r = __div2i(a, (uint32_t)(b >> 32), (uint32_t)b));
    bad |= cmp_u(G.gpr[3], (uint32_t)(r >> 32), "r3") | cmp_u(G.gpr[4], (uint32_t)r, "r4");
    if (bad && failures < 20)
        printf("  a = %016llx b = %016llx\n", (unsigned long long)a, (unsigned long long)b);
}

/* ---- __cvt_fp2unsigned: a double in f1 ---- */
static double cvt_arg(void) {
    switch (r32() % 8) {
    case 0: return (double)any_float();
    case 1: return (unit() * 2 - 1) * 5e9;
    case 2: { /* around 0, 2^31, 2^32 and each power of two, to the last bit */
        static const double at[] = {0.0, 2147483648.0, 4294967296.0, 1.0, 65536.0};
        double c = at[r32() % 5];
        int64_t ulps = (int64_t)(r32() % 9u) - 4;
        return bitsd(dbits(c == 0.0 ? 1e-300 : c) + (uint64_t)ulps) * (r32() % 4 == 0 ? -1.0 : 1.0);
    }
    case 3: return (double)(int64_t)((uint64_t)r32() << (r32() % 33u)) + (unit() - 0.5); /* integers and halves */
    case 4: return bitsd((uint64_t)r32() << 32 | r32());                                 /* any bits */
    case 5: return bitsd(((uint64_t)r32() << 32 | r32()) & 0x800FFFFFFFFFFFFFull);       /* double denormals */
    default: return unit() * 4294967296.0;
    }
}
static void t_cvt_fp2unsigned(void) {
    double x = cvt_arg();
    G.fpr[1] = x;
    CALL(80079764);
    uint32_t r;
    NATIVE(r = __cvt_fp2unsigned(x));
    bad |= cmp_u(G.gpr[3], r, "r3");
    if (bad && failures < 20)
        printf("  x = %a\n", x);
}

/* ---- PSMTXScale, PSMTXQuat ---- */
static float mat_float(void) { return r32() % 2 ? edge_float((float)(unit() * 2 - 1)) : any_float(); }
static float arg_float(void) { return test_canon(mat_float()); }
static void fill(uint32_t ea, int n) {
    for (int i = 0; i < n; i++)
        putf(ea + 4u * (uint32_t)i, mat_float());
}
static void t_PSMTXScale(void) {
    fill(A0, 16);
    float x = arg_float(), y = arg_float(), z = arg_float();
    G.gpr[3] = A0; G.fpr[1] = (double)x; G.fpr[2] = (double)y; G.fpr[3] = (double)z;
    CALL(80015B50);
    NATIVE(PSMTXScale(NP(A0), x, y, z));
    bad |= cmp_words(A0, 16, "matrix");
}
/* a quaternion: mostly near unit length (the game's), some of any length, some of any floats */
static void quat_at(uint32_t ea) {
    if (r32() % 4 == 0) {
        fill(ea, 4);
        return;
    }
    double v[4], n = 0;
    for (int i = 0; i < 4; i++)
        n += (v[i] = unit() * 2 - 1) * v[i];
    double scale = r32() % 4 ? 1.0 / __builtin_sqrt(n) * (1 + (unit() - 0.5) * 1e-5) : unit() * 100;
    for (int i = 0; i < 4; i++)
        putf(ea + 4u * (uint32_t)i, edge_float((float)(v[i] * scale)));
}
static void t_PSMTXQuat(void) {
    fill(A0, 16);
    fill(A1, 16);
    quat_at(A0);
    uint32_t m = r32() % 6 ? A1 : (r32() % 2 ? A0 : A0 + 4u * (r32() % 4u)); /* sometimes in place */
    G.gpr[3] = m; G.gpr[4] = A0;
    CALL(80015B78);
    NATIVE(PSMTXQuat(NP(m), NP(A0)));
    bad |= cmp_words(A0, 16, "area 0") | cmp_words(A1, 16, "area 1");
}

/* ---- the string compares: strings of a small alphabet, often equal or sharing a prefix; random bytes after
 * the terminator (retail reads past it in some cases) ---- */
static void strings(uint32_t *pa, uint32_t *pb) {
    uint32_t a = 0x80400000u + r32() % 64u, b = 0x80400200u + r32() % 64u;
    unsigned la = r32() % 10u, lb = r32() % 4 ? la : r32() % 10u;
    for (unsigned i = 0; i < 48; i++) {
        put8(a + i, (uint8_t)("abcAB\xff\x80"[r32() % 7]));
        put8(b + i, r32() % 3 ? *gptr(a + i) : (uint8_t)("abcAB\xff\x80"[r32() % 7]));
    }
    if (r32() % 4) { /* b a copy of a up to its length, but for one place now and then */
        for (unsigned i = 0; i < la; i++)
            put8(b + i, *gptr(a + i));
        if (la && r32() % 3 == 0)
            put8(b + r32() % la, (uint8_t)r32());
    }
    put8(a + la, 0);
    put8(b + lb, 0);
    if (r32() % 8 == 0) /* both ends at once, and after them equal bytes then a difference */
        for (unsigned i = la + 1; i < la + 4; i++)
            put8(b + i, *gptr(a + i));
    if (r32() % 16 == 0) /* the same string */
        b = a;
    *pa = a, *pb = b;
}
static void t_fn_8006FC1C(void) {
    uint32_t a, b;
    strings(&a, &b);
    put8(a + 40, 0); /* an end for the over-read */
    put8(b + 40, 0);
    G.gpr[3] = a; G.gpr[4] = b;
    CALL(8006FC1C);
    int32_t r;
    NATIVE(r = fn_8006FC1C(PPC_PTR(const char, a), PPC_PTR(const char, b)));
    bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3");
}
static void t_fn_8006FC5C(void) {
    uint32_t a, b;
    strings(&a, &b);
    put8(a + 40, 0);
    put8(b + 40, 0);
    int32_t n = r32() % 8 == 0 ? -(int32_t)(r32() % 3) - 1 : (int32_t)(r32() % 14u);
    G.gpr[3] = a; G.gpr[4] = b; G.gpr[5] = (uint32_t)n;
    CALL(8006FC5C);
    int32_t r;
    NATIVE(r = fn_8006FC5C(PPC_PTR(const char, a), PPC_PTR(const char, b), n));
    bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3");
    if (bad && failures < 20)
        printf("  n = %d\n", n);
}

#include "t_rt_list.h"

int main(int argc, char **argv) {
    long n = argc > 1 ? atol(argv[1]) : 100000;
    const char *filter = argc > 2 ? argv[2] : "all";
    harness_init(argc, argv, getenv("DOL") ? getenv("DOL") : "main.dol");
    closed_enable_all();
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
    printf("  recompiled bodies run: %ld closed (%ld of them left for the ordinary bodies part way), %ld ordinary only\n", ran_closed, ran_escaped, ran_ordinary);
    printf("t_rt: %ld cases, %ld differences\n", total, total_fail);
    return total_fail != 0;
}
