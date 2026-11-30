/* t_rel.c: main.rel's assembly-only functions (ppc_rel.c) against the recompiled game's closed bodies.
 *   t_rel N FILTER SEED */
#include "harness.h"
#include "closed_syms.h"
#include "../ppc_rel.h"

static int bad;
#define CALL(addr) bad |= call_guest(0x##addr##u)

/* fn_1_9DFB8: two thirds realistic sorted curves, one third garbage (any floats, unsorted keys, wild counts
 * and cached indices, the index word inside the key array), as the spike's harness had them */
static void t_fn_1_9DFB8(void) {
    int realistic = case_index % 3 != 0;
    uint32_t n = realistic ? 2 + r32() % 24 : r32() % 40;
    if (!realistic && r32() % 50 == 0)
        n = (uint32_t)(-(int32_t)(r32() % 4));
    uint32_t nn = n > 64 ? 2 : n;
    uint32_t base = 0x80500000u + (r32() % 0x1000u) * 4u;
    float t0 = (float)(unit() * 200 - 100);
    for (uint32_t i = 0; i < nn + 3; i++) { /* one key before the array and one after are read by garbage cases */
        uint32_t ea = base - 20u + i * 20u;
        uint32_t type = realistic ? r32() % 3 : (r32() % 5 == 0 ? r32() : r32() % 3);
        float time = realistic ? t0 + (float)i * (float)(0.1 + unit() * 3) : edge_float((float)(unit() * 200 - 100));
        put32(ea, type);
        putf(ea + 4, time);
        putf(ea + 8, realistic && r32() % 16 ? (float)(unit() * 20 - 10) : any_float());
        putf(ea + 12, realistic && r32() % 16 ? (float)(unit() * 4 - 2) : any_float());
        putf(ea + 16, realistic && r32() % 16 ? (float)(unit() * 4 - 2) : any_float());
    }
    uint32_t cache = r32() % 8 == 0 ? base + (r32() % (nn + 1)) * 20u + (r32() % 5) * 4u : base + (nn + 4) * 20u;
    uint32_t cached = realistic ? r32() % (n + 2) : (r32() % 3 == 0 ? (uint32_t)(int32_t)(r32() % 9 - 4) : r32() % (nn + 4) - 2);
    if ((int32_t)cached > (int32_t)nn + 1)
        cached = nn;
    uint32_t keep = gget32(cache);
    put32(cache, cached);
    float t;
    if (realistic) {
        t = (float)(t0 - 1 + unit() * ((double)nn * 3.5 + 2));
        if (r32() % 4 == 0)
            t = bitsf(gget32(base + (r32() % (nn + 1)) * 20u + 4)); /* exactly on a key's time */
    } else {
        t = edge_float((float)(unit() * 200 - 100));
    }
    t = test_canon(t);
    int32_t flag = r32() % 3 == 0 ? -(int32_t)(r32() % 3) : (int32_t)(r32() % 2);
    G.gpr[3] = n; G.gpr[4] = base; G.gpr[5] = cache; G.gpr[6] = (uint32_t)flag;
    G.fpr[1] = (double)t;
    CALL(802586F4);
    float r;
    NATIVE(r = fn_1_9DFB8((int32_t)n, PPC_PTR(const ppc_curve_key_t, base), PPC_PTR(int32_t, cache), flag, t));
    bad |= cmp_f(G.fpr[1], r, "f1") | cmp_words(base - 20u, (nn + 4) * 5 + 8, "keys and the index word");
    if (bad && failures < 20)
        printf("  n=%u cached=%d flag=%d t=%a realistic=%d cache at %08x base %08x\n", n, (int32_t)cached, flag, (double)t, realistic, cache, base);
    put32(cache, keep);
}

#include "t_rel_list.h"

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
    printf("t_rel: %ld cases, %ld differences\n", total, total_fail);
    return total_fail != 0;
}
