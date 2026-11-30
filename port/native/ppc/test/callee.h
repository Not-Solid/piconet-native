/* callee.h: the calls a function under test makes to functions outside it, recorded on the recompiled side and
 * replayed on the native side.
 *
 * A hand-written function of main.rel calls other functions of the game (the decomp's C, compiled by stage 0).
 * The test treats them as given: the recompiled body runs the real callee (its closed body, linked from the
 * module's chunks); a wrapper (the linker's --wrap of func_ADDR_closed) records the call's arguments, its results
 * and every field it wrote in the watched ranges. The native function calls a stub of the same name, which takes
 * the next record, checks that it is the same callee with the same arguments (bitwise), writes the recorded
 * fields into native memory and returns the recorded results. So the test holds the native function to the same
 * calls, in the same order, with the same arguments, and its own arithmetic to the recompiled one.
 * A callee's write outside the watched ranges reaches only the guest side, and the final comparison of all
 * memory reports it. */
#ifndef CALLEE_H
#define CALLEE_H
#include "harness.h"

typedef PRESERVE_NONE ClosedResult (*BudgetFn)(CPUState *, void *, uint64_t, uint64_t, uint64_t);

#define MAX_CALLS 256
#define MAX_WRITES 256
#define MAX_WATCH 8
typedef struct {
    uint32_t addr;
    uint32_t gpr[8];      /* r3..r10 at entry */
    uint64_t fpr[8];      /* f1..f8 at entry, the register's double bits */
    uint32_t r3;          /* results */
    uint64_t f1, f2;
    int nwrites;
    uint32_t w_at[MAX_WRITES]; /* words written: guest address */
    /* an argument that points into the guest stack (the caller's locals): the 16 bytes there before and after */
    uint8_t buf_before[8][16], buf_after[8][16];
} CallRec;
#define IN_STACK(ea) ((ea) >= STACK_LOW && (ea) <= STACK_TOP - 16u)

static CallRec calls[MAX_CALLS];
static int ncalls, ncalls_used, calls_bad;
static struct {
    uint32_t lo, hi;
    uint8_t *copy;
} watch[MAX_WATCH];
static int nwatch;
static long calls_recorded, call_writes;

/* a range whose fields callees may write: [lo, hi) */
static void watch_range(uint32_t lo, uint32_t hi) {
    watch[nwatch].lo = lo;
    watch[nwatch].hi = hi;
    watch[nwatch].copy = malloc(hi - lo);
    nwatch++;
}
static void calls_reset(void) {
    ncalls = ncalls_used = calls_bad = 0;
}

static CallRec *rec_begin(uint32_t addr) {
    if (ncalls == MAX_CALLS) {
        calls_bad = 1;
        return NULL;
    }
    CallRec *r = &calls[ncalls++];
    r->addr = addr;
    for (int i = 0; i < 8; i++) {
        r->gpr[i] = G.gpr[3 + i];
        r->fpr[i] = dbits(G.fpr[1 + i]);
        if (IN_STACK(r->gpr[i]))
            memcpy(r->buf_before[i], gptr(r->gpr[i]), 16);
    }
    for (int w = 0; w < nwatch; w++)
        memcpy(watch[w].copy, gptr(watch[w].lo), watch[w].hi - watch[w].lo);
    return r;
}
static void rec_end(CallRec *r) {
    if (!r)
        return;
    r->r3 = G.gpr[3];
    r->f1 = dbits(G.fpr[1]);
    r->f2 = dbits(G.fpr[2]);
    r->nwrites = 0;
    for (int i = 0; i < 8; i++)
        if (IN_STACK(r->gpr[i]))
            memcpy(r->buf_after[i], gptr(r->gpr[i]), 16);
    for (int w = 0; w < nwatch; w++) {
        const uint8_t *now = gptr(watch[w].lo), *was = watch[w].copy;
        uint32_t n = watch[w].hi - watch[w].lo;
        for (uint32_t i = 0; i < n; i++) {
            if (now[i] == was[i])
                continue;
            uint32_t f = (watch[w].lo + i) & ~3u; /* the word that holds the changed byte */
            if (r->nwrites && r->w_at[r->nwrites - 1] == f)
                continue;
            if (r->nwrites == MAX_WRITES) {
                calls_bad = 1;
                break;
            }
            r->w_at[r->nwrites++] = f;
            i = f + 4 - watch[w].lo - 1;
        }
    }
    calls_recorded++;
    call_writes += r->nwrites;
}

/* Finish a callee whose closed body left for the ordinary bodies: run them until it returns to ret. */
static void run_ordinary_until(uint32_t ret);
static int ordinary_hook(uint32_t pc); /* the run loop's: a recorded callee entered from an ordinary body */

/* the wrapper's body: record around the real closed body */
static ClosedResult wrap_closed(uint32_t addr, ClosedFn real, CPUState *c, uint64_t control, uint64_t cycles, uint64_t guard) {
    CallRec *r = rec_begin(addr);
    ClosedResult res = real(c, control, cycles, guard);
    if (res.guard >> 63) {
        run_ordinary_until((uint32_t)(control >> 32));
        res.guard = guard;
    }
    rec_end(r);
    return res;
}
/* the budget variants are not entered by the closed bodies the tests call; one that is would bypass the record */
static ClosedResult wrap_budget(uint32_t addr) {
    printf("  the budget variant of %08X was entered: not recorded\n", addr);
    calls_bad = 1;
    exit(3);
}
/* the callees, for a call from an ordinary body (after an escape) */
static struct {
    uint32_t addr;
    ClosedFn real;
} callees[32];
static int ncallees;
static int ordinary_hook(uint32_t pc) {
    for (int i = 0; i < ncallees; i++) {
        if (callees[i].addr != pc)
            continue;
        uint32_t ret = G.lr;
        CallRec *r = rec_begin(pc);
        ClosedResult res = callees[i].real(&G, ((uint64_t)ret << 32) | pc, 0, 0);
        if (res.guard >> 63)
            run_ordinary_until(ret);
        else
            G.pc = ret;
        rec_end(r);
        return 1;
    }
    return 0;
}
/* a callee whose recompiled body is replaced, on the recompiled side, by FN (a test's stand-in that writes what
 * the real one could): recorded and replayed like any other */
#define WRAP_CALLEE_FAKE(ADDR, FN)                                                                                 \
    __attribute__((constructor)) static void register_##ADDR(void) {                                               \
        callees[ncallees].addr = 0x##ADDR##u;                                                                      \
        callees[ncallees++].real = FN;                                                                             \
        loop_hook = ordinary_hook;                                                                                 \
    }                                                                                                              \
    PRESERVE_NONE ClosedResult __wrap_func_##ADDR##_closed(CPUState *c, uint64_t p, uint64_t y, uint64_t g) {     \
        return wrap_closed(0x##ADDR##u, FN, c, p, y, g);                                                           \
    }                                                                                                              \
    PRESERVE_NONE ClosedResult __wrap_func_##ADDR##_budget(CPUState *c, void *ch, uint64_t p, uint64_t y, uint64_t g) { \
        (void)c, (void)ch, (void)p, (void)y, (void)g;                                                              \
        return wrap_budget(0x##ADDR##u);                                                                           \
    }
#define WRAP_CALLEE(ADDR)                                                                                          \
    PRESERVE_NONE ClosedResult __real_func_##ADDR##_closed(CPUState *, uint64_t, uint64_t, uint64_t);             \
    __attribute__((constructor)) static void register_##ADDR(void) {                                               \
        callees[ncallees].addr = 0x##ADDR##u;                                                                      \
        callees[ncallees++].real = __real_func_##ADDR##_closed;                                                    \
        loop_hook = ordinary_hook;                                                                                 \
    }                                                                                                              \
    PRESERVE_NONE ClosedResult __wrap_func_##ADDR##_closed(CPUState *c, uint64_t p, uint64_t y, uint64_t g) {     \
        return wrap_closed(0x##ADDR##u, __real_func_##ADDR##_closed, c, p, y, g);                                \
    }                                                                                                              \
    PRESERVE_NONE ClosedResult __wrap_func_##ADDR##_budget(CPUState *c, void *ch, uint64_t p, uint64_t y, uint64_t g) { \
        (void)c, (void)ch, (void)p, (void)y, (void)g;                                                              \
        return wrap_budget(0x##ADDR##u);                                                                           \
    }

/* ---- the native side ---- */
static void call_fail(const char *what, uint32_t addr) {
    if (!calls_bad) {
        fail_head();
        if (failures < 20)
            printf("  call %d to %08X: %s\n", ncalls_used, addr, what);
    }
    calls_bad = 1;
}
/* the next recorded call, which must be to addr; its writes applied to native memory */
static const CallRec *replay(uint32_t addr) {
    static const CallRec none;
    if (ncalls_used >= ncalls) {
        call_fail("the native function makes a call the recompiled one did not", addr);
        return &none;
    }
    const CallRec *r = &calls[ncalls_used++];
    if (r->addr != addr) {
        call_fail("the native function calls another function here", addr);
        return r;
    }
    for (int i = 0; i < r->nwrites; i++)
        sync_word(r->w_at[i]);
    return r;
}
static void replay_arg_u32(const CallRec *r, int i, uint32_t v) {
    if (r->gpr[i] != v)
        call_fail("an integer or pointer argument differs", r->addr);
}
static void replay_arg_ptr(const CallRec *r, int i, const void *p) { replay_arg_u32(r, i, PPC_ADDR(p)); }
static void replay_arg_f(const CallRec *r, int i, double v) {
    if (r->fpr[i] != dbits(v) && !(v != v && bitsd(r->fpr[i]) != bitsd(r->fpr[i])))
        call_fail("a float argument differs", r->addr);
}
static float replay_ret_f(const CallRec *r) { return (float)bitsd(r->f1); }
/* an argument that is a buffer of the caller's (on the guest side in its stack frame, on the native side wherever
 * the native function keeps it): its first n bytes, words, equal before the call; the callee's writes to them
 * applied to the native buffer (its bytes: both sides are big-endian) */
static void replay_arg_buf(const CallRec *r, int i, void *p, unsigned n) {
    if (r->addr == 0 || !IN_STACK(r->gpr[i]) || n > 16) {
        call_fail("a buffer argument is not in the caller's stack frame", r->addr);
        return;
    }
    for (unsigned k = 0; k < n; k += 4) {
        uint32_t g, w; /* both big-endian (the memory rule) */
        memcpy(&g, r->buf_before[i] + k, 4);
        memcpy(&w, (uint8_t *)p + k, 4);
        g = __builtin_bswap32(g), w = __builtin_bswap32(w);
        if (g == w)
            continue;
        if (both_nan(g, w)) {
            nan_choice++;
            continue;
        }
        call_fail("a buffer argument's contents differ", r->addr);
        if (failures < 20)
            printf("    argument %d, word %u: recomp %08x native %08x\n", i, k / 4, g, w);
        return;
    }
    memcpy(p, r->buf_after[i], n);
}
/* an argument that is a result buffer of the caller's (an out-parameter): the callee's bytes applied, nothing
 * compared before (retail leaves whatever its stack slot held) */
static void replay_arg_out(const CallRec *r, int i, void *p, unsigned n) {
    if (r->addr == 0 || !IN_STACK(r->gpr[i]) || n > 16) {
        call_fail("a result argument is not in the caller's stack frame", r->addr);
        return;
    }
    memcpy(p, r->buf_after[i], n);
}
/* a pointer argument that may be null on both sides */
static void replay_arg_ptr0(const CallRec *r, int i, const void *p) { replay_arg_u32(r, i, p ? PPC_ADDR(p) : 0u); }
/* every recorded call made */
static int calls_check(void) {
    if (!calls_bad && ncalls_used != ncalls) {
        call_fail("the native function returned before making every call the recompiled one made", 0);
        if (failures < 20)
            for (int i = 0; i < ncalls; i++)
                printf("    recorded call %d: %08X, r3 %08x -> %08x\n", i, calls[i].addr, calls[i].gpr[0], calls[i].r3);
    }
    return calls_bad;
}

/* the run loop for an escape inside a recorded callee */
static void run_ordinary_until(uint32_t ret) {
    for (int steps = 0; G.pc != ret && !G.exception && steps < 100000; steps++) {
        if (ordinary_hook(G.pc))
            continue;
        const GuestFn *at = NULL;
        for (int i = 0; i < guest_fn_count; i++)
            if (guest_fns[i].addr <= G.pc && (!at || guest_fns[i].addr > at->addr))
                at = &guest_fns[i];
        if (!at)
            break;
        at->ordinary(&G);
    }
}
#endif
