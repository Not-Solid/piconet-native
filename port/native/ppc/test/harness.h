/* harness.h: the differential harness of the native runner's stage 1.
 *
 * One side is the recompiled game: DolRecomp's closed bodies (func_ADDR_closed, the objects of a kept Linux
 * module build), run on a CPUState with big-endian guest RAM and the locked cache, as the spike of 14 October
 * did (research/spike-decomp-native.md; this file grew from its harness.c). The other side is the native C of
 * port/native/ppc, run on a copy of the same memory at the same guest addresses, big-endian as the guest's (the
 * memory rule, ppc_mem.h): the two memories are byte for byte alike, and a comparison is of bytes.
 * A case writes its inputs to both sides with the put_* functions, runs both, and compares: the results
 * (floats bitwise), and every word of memory either side may have written.
 *
 * Not compared, because the native side has no such thing: guest registers other than a function's results,
 * CR, FPSCR's result class, the cycle count, guest stack memory below r1, and the locked cache's register
 * scratch (0x98..0x147: retail saves f14..f24 there in the inverse). */
#ifndef HARNESS_H
#define HARNESS_H
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <signal.h>
#include <unistd.h>
#include <execinfo.h>
#include <xmmintrin.h>

/* GXRuntime's interpreter declares helpers under names ppc_ops.h also uses; its declarations are set aside */
#define ppc_frsp gxr_ppc_frsp
#define ppc_fctiw gxr_ppc_fctiw
#define ppc_fres gxr_ppc_fres
#define ppc_frsqrte gxr_ppc_frsqrte
#define ppc_fctiwz gxr_ppc_fctiwz
#define ppc_fmadds gxr_ppc_fmadds
#define ppc_fmsubs gxr_ppc_fmsubs
#define ppc_fnmadds gxr_ppc_fnmadds
#define ppc_fnmsubs gxr_ppc_fnmsubs
#define ppc_fadds gxr_ppc_fadds
#define ppc_fsubs gxr_ppc_fsubs
#define ppc_fmuls gxr_ppc_fmuls
#define ppc_fdivs gxr_ppc_fdivs
#define ppc_fabs gxr_ppc_fabs
#define ppc_fneg gxr_ppc_fneg
#define ppc_fnabs gxr_ppc_fnabs
#define ppc_rlwinm gxr_ppc_rlwinm
#define ppc_rlwnm gxr_ppc_rlwnm
#define ppc_rlwimi gxr_ppc_rlwimi
#define ppc_cntlzw gxr_ppc_cntlzw
#define ppc_slw gxr_ppc_slw
#define ppc_srw gxr_ppc_srw
#define ppc_sraw gxr_ppc_sraw
#include "core/cpu.h"
#undef ppc_frsp
#undef ppc_fctiw
#undef ppc_fres
#undef ppc_frsqrte
#undef ppc_fctiwz
#undef ppc_fmadds
#undef ppc_fmsubs
#undef ppc_fnmadds
#undef ppc_fnmsubs
#undef ppc_fadds
#undef ppc_fsubs
#undef ppc_fmuls
#undef ppc_fdivs
#undef ppc_fabs
#undef ppc_fneg
#undef ppc_fnabs
#undef ppc_rlwinm
#undef ppc_rlwnm
#undef ppc_rlwimi
#undef ppc_cntlzw
#undef ppc_slw
#undef ppc_srw
#undef ppc_sraw
#include "../ppc_mem.h"
#include "../ppc_ops.h"

typedef struct {
    uint64_t cycles, guard;
} ClosedResult;
#define PRESERVE_NONE __attribute__((preserve_none))
typedef PRESERVE_NONE ClosedResult (*ClosedFn)(CPUState *, uint64_t, uint64_t, uint64_t);

/* ---- what the chunks import from the module and the runtime ---- */
__attribute__((visibility("hidden"))) _Thread_local void *dolrecomp_gather_pipe[3]; /* thread-local in the module */
/* ppc_fallback_instruction, ppc_fp_available, ppc_psq_load/store, ppc_approx_rsqrt: GXRuntime's library */

/* ---- random numbers ---- */
static uint64_t rng = 88172645463325252ull;
static inline uint64_t rnd(void) {
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}
static inline uint32_t r32(void) { return (uint32_t)(rnd() >> 16); }
static inline double unit(void) { return (double)(rnd() >> 11) * (1.0 / 9007199254740992.0); }

static inline uint32_t fbits(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
static inline float bitsf(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
/* a test's own canon of an argument it builds: the integer form, right under any float mode (the tests build their
 * cases in the host's mode, where ppc_canon's plain form is not the reference: ppc_ops.h) */
static inline float test_canon(float f) { return bitsf(ppc_canon_bits(fbits(f))); }
static inline uint64_t dbits(double f) { uint64_t b; memcpy(&b, &f, 8); return b; }
static inline double bitsd(uint64_t b) { double f; memcpy(&f, &b, 8); return f; }

/* One NaN payload per case: of two different NaN operands the host picks one, by the operand order the
 * compiler chose, which no source defines. case_nan is quiet; case_snan is the same payload, signalling. */
static uint32_t case_nan = 0x7FC00000u, case_snan = 0x7FA00000u;
static void new_case_nan(void) {
    uint32_t payload = r32() & 0x003FFFFFu, sign = r32() & 0x80000000u;
    if (r32() % 4 == 0)
        payload = 0;
    case_nan = sign | 0x7FC00000u | payload;
    case_snan = payload ? (sign | 0x7F800000u | payload) : case_nan;
}

/* Edge classes, counted so that a run can say what it covered. */
enum { K_USUAL, K_ZERO, K_NZERO, K_DENORM, K_INF, K_QNAN, K_SNAN, K_ANYBITS, K_TINY, K_HUGE, K_MINNORM, K_POW2, K_NEAR1, K_SHORT, K_COUNT };
static uint64_t class_count[K_COUNT];
static const char *class_name[K_COUNT] = {"usual", "+0", "-0", "denormal", "infinity", "quiet NaN", "signalling NaN",
                                          "any bits", "tiny", "huge", "around FLT_MIN", "power of two", "around 1",
                                          "short mantissa"};
static int edge_rate = 24; /* one value in edge_rate is an edge value; 0 = never */

static float edge_float(float usual) {
    if (!edge_rate || r32() % (uint32_t)edge_rate) {
        class_count[K_USUAL]++;
        return usual;
    }
    uint32_t k = 1 + r32() % (K_COUNT - 1);
    class_count[k]++;
    switch (k) {
    case K_ZERO: return 0.0f;
    case K_NZERO: return -0.0f;
    case K_DENORM: return bitsf((r32() & 0x807FFFFFu) | (r32() % 4 ? 0 : 1));
    case K_INF: return r32() & 1 ? __builtin_inff() : -__builtin_inff();
    case K_QNAN: return bitsf(case_nan);
    case K_SNAN: return bitsf(case_snan);
    case K_ANYBITS: {
        uint32_t b = r32();
        if ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu))
            b = case_nan;
        return bitsf(b);
    }
    case K_TINY: return bitsf((r32() & 0x80000000u) | (0x00800000u + r32() % 0x0C000000u)); /* 2^-126 .. 2^-102 */
    case K_HUGE: return bitsf((r32() & 0x80000000u) | (0x7F7FFFFFu - r32() % 0x0C000000u));
    case K_MINNORM: return bitsf((r32() & 0x80000000u) | (0x00800000u + r32() % 5u - 2u));
    case K_POW2: return bitsf((r32() & 0x80000000u) | ((r32() % 254u + 1u) << 23));
    case K_NEAR1: return bitsf((r32() & 0x80000000u) | (0x3F800000u + r32() % 9u - 4u));
    default: /* the usual value with only its top 0..8 fraction bits: exact products, sums that cancel, equal
              * magnitudes, ties */
        return bitsf(fbits(usual) & ~(0x007FFFFFu >> (r32() % 9u)));
    }
}
static void print_classes(void) {
    printf("  input classes:");
    for (int i = 0; i < K_COUNT; i++)
        printf(" %s %llu;", class_name[i], (unsigned long long)class_count[i]);
    printf("\n");
}
/* a float of ordinary size: mostly game-like magnitudes, some wide */
static float usual_float(void) {
    switch (r32() % 8) {
    case 0: return (float)(unit() * 2 - 1);
    case 1: return (float)((unit() * 2 - 1) * 4000.0);
    case 2: return (float)((unit() * 2 - 1) * 1e-3);
    case 3: return bitsf((r32() & 0x80000000u) | (0x30000000u + r32() % 0x20000000u)); /* 2^-31 .. 2^33 */
    default: return (float)((unit() * 2 - 1) * 50.0);
    }
}
static float any_float(void) { return edge_float(usual_float()); }

/* ---- the two memories ---- */
#define RAM_SIZE 0x01800000u
#ifndef LC_SIZE
#define LC_SIZE 0x4000u /* a test may map more (t_skin: the DMA ring at 0x3800 writes up to 0x4200) */
#endif
static uint8_t *g_ram, *g_lc; /* guest: big-endian */
static uint8_t *n_bias;       /* native: big-endian too (the memory rule), at n_bias + guest address */
static CPUState G;

static inline uint8_t *gptr(uint32_t ea) {
    ea &= ~0x40000000u;
    return ea >= 0xA0000000u ? g_lc + (ea - 0xA0000000u) : g_ram + (ea - 0x80000000u);
}
static inline uint8_t *nptr(uint32_t ea) { return n_bias + ea; }
/* the same bytes into both memories */
static inline void put_bytes(uint32_t ea, const void *b, unsigned n) {
    memcpy(gptr(ea), b, n);
    memcpy(nptr(ea), b, n);
}
static inline void put32(uint32_t ea, uint32_t v) { v = __builtin_bswap32(v); put_bytes(ea, &v, 4); }
static inline void put8(uint32_t ea, uint8_t v) { put_bytes(ea, &v, 1); }
static inline void put16(uint32_t ea, uint16_t v) { v = __builtin_bswap16(v); put_bytes(ea, &v, 2); }
static inline void put64(uint32_t ea, uint64_t v) { v = __builtin_bswap64(v); put_bytes(ea, &v, 8); }
static inline void putf(uint32_t ea, float f) { put32(ea, fbits(f)); }
static inline uint32_t gget32(uint32_t ea) { uint32_t v; memcpy(&v, gptr(ea), 4); return __builtin_bswap32(v); }
static inline uint32_t nget32(uint32_t ea) { uint32_t v; memcpy(&v, nptr(ea), 4); return __builtin_bswap32(v); }
/* the native copy of the word at ea (aligned down) made equal to the guest's */
static inline void sync_word(uint32_t ea) {
    ea &= ~3u;
    memcpy(nptr(ea), gptr(ea), 4);
}
/* the main.dol table at ea (n floats, big-endian in memory) as the host-order copy the embedder hands the matrix
 * library (ppc_mtx.h: its one host-side buffer; stage 2's sim_step.c makes the same) */
static const float *host_table(uint32_t ea, uint32_t n) {
    float *t = malloc(4u * n);
    for (uint32_t i = 0; i < n; i++)
        t[i] = bitsf(nget32(ea + 4u * i));
    return t;
}

static long failures;
/* Words where both sides hold a NaN that differs in sign or payload: the host's choice among NaN operands
 * and of an instruction form, which no source defines (ppc_ops.h). Counted apart, not as differences. */
static long nan_choice;
static inline int both_nan(uint32_t a, uint32_t b) { return (a & 0x7FFFFFFFu) > 0x7F800000u && (b & 0x7FFFFFFFu) > 0x7F800000u; }
static const char *case_what = "";
static long case_index;

static void fail_head(void) {
    if (failures < 20)
        printf("DIFFERENCE in %s, case %ld:\n", case_what, case_index);
}
/* the words of [ea, ea + bytes) equal on both sides (ea aligned down, bytes rounded up to words). A word where both
 * hold a NaN (as a single) of another sign or payload is the host's choice (above): counted apart, and the native
 * copy synced so that the cases after it start equal. */
static int cmp_mem(uint32_t ea, uint32_t bytes, const char *what) {
    int bad = 0;
    uint32_t lo = ea & ~3u, hi = (ea + bytes + 3u) & ~3u;
    for (uint32_t f = lo; f < hi; f += 4) {
        uint32_t g = gget32(f), v = nget32(f);
        if (g == v)
            continue;
        if (both_nan(g, v)) {
            nan_choice++;
            sync_word(f);
            continue;
        }
        if (!bad)
            fail_head();
        if (failures < 20)
            printf("  %s +0x%X (%08X): recomp %08x native %08x\n", what, f - ea, f, g, v);
        bad = 1;
    }
    return bad;
}
/* words [ea, ea + 4n) */
static int cmp_words(uint32_t ea, uint32_t n, const char *what) { return cmp_mem(ea, 4 * n, what); }
static int cmp_f(double recomp_reg, float native, const char *what) {
    /* the register's double must be the native single widened (both sides canonical) */
    uint32_t nb = ppc_canon_bits(fbits(native));
    uint64_t gb = dbits(recomp_reg), nd;
    int g_nan = recomp_reg != recomp_reg, n_nan = (nb & 0x7FFFFFFFu) > 0x7F800000u;
    if (g_nan || n_nan) {
        /* a NaN widens with its payload shifted; compare as singles */
        uint32_t gs = (uint32_t)((gb >> 63) << 31) | 0x7F800000u | (uint32_t)((gb >> 29) & 0x007FFFFFu);
        if (g_nan && n_nan && gs == nb && (gb & 0x1FFFFFFFu) == 0)
            return 0;
        if (g_nan && n_nan) {
            nan_choice++;
            return 0;
        }
    } else {
        nd = dbits((double)bitsf(nb));
        if (nd == gb)
            return 0;
    }
    fail_head();
    if (failures < 20)
        printf("  %s: recomp %016llx (%a) native %08x (%a)\n", what, (unsigned long long)gb, recomp_reg, nb, (double)bitsf(nb));
    return 1;
}
static int cmp_u(uint32_t recomp, uint32_t native, const char *what) {
    if (recomp == native)
        return 0;
    fail_head();
    if (failures < 20)
        printf("  %s: recomp %08x native %08x\n", what, recomp, native);
    return 1;
}
/* the locked cache but its register scratch; the pair bytes at 0x1AC are bytes on both sides */
static int cmp_lc(void) {
    int bad = cmp_words(0xE0000000u, 0x98 / 4, "locked cache") | cmp_words(0xE0000148u, (0x1AC - 0x148) / 4, "locked cache 0x148");
    if (memcmp(g_lc + 0x1AC, nptr(0xE00001ACu), 4)) {
        fail_head();
        printf("  locked cache pair bytes differ\n");
        bad = 1;
    }
    return bad;
}
/* everything: main RAM below the guest stack, and the locked cache */
#define STACK_LOW 0x817E0000u
#define STACK_TOP 0x817F0000u
static int cmp_all(void) {
    int bad = 0;
    const uint32_t *g = (const uint32_t *)g_ram, *n = (const uint32_t *)(n_bias + 0x80000000u);
    for (uint32_t i = 0; i < (STACK_LOW - 0x80000000u) / 4; i++) {
        uint32_t gv = __builtin_bswap32(g[i]), nv = __builtin_bswap32(n[i]);
        if (gv != nv && !both_nan(gv, nv)) {
            if (!bad)
                fail_head();
            if (bad < 8)
                printf("  RAM %08X: recomp %08x native %08x\n", 0x80000000u + 4 * i, gv, nv);
            bad++;
        }
    }
    return (bad != 0) | cmp_lc();
}

/* ---- the game's data: main.dol's sections into both memories (the library's tables live there) ---- */
static uint32_t dol_r2 = 0x801AEE40u, dol_r13 = 0x801AE3C0u; /* main.dol's small-data bases (__init_registers) */
static void load_dol(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(2);
    }
    static uint8_t hdr[0x100];
    if (fread(hdr, 1, 0x100, f) != 0x100)
        exit(2);
#define BE32(p) __builtin_bswap32(*(const uint32_t *)(p))
    for (int s = 0; s < 18; s++) {
        uint32_t off = BE32(hdr + 4 * s), addr = BE32(hdr + 0x48 + 4 * s), size = BE32(hdr + 0x90 + 4 * s);
        if (!size || addr < 0x80000000u || addr + size > 0x80000000u + RAM_SIZE)
            continue;
        fseek(f, off, SEEK_SET);
        if (fread(g_ram + (addr - 0x80000000u), 1, size, f) != size)
            exit(2);
        memcpy(n_bias + addr, g_ram + (addr - 0x80000000u), size);
    }
    fclose(f);
}

/* main.rel as the game has it in memory: the file relocated for its load address (port/image/relink.py
 * MAIN.REL 801BA660 803746A0 OUT), up to the end of its data; its .bss (0x803746A0 on) is zero. */
#define REL_LOAD_AT 0x801BA660u
#define REL_IMAGE_END 0x80374624u /* .data's end, rounded up to a word: the file's relocation tables lie after it */
static void load_rel(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(2);
    }
    uint32_t size = REL_IMAGE_END - REL_LOAD_AT;
    uint8_t *dst = g_ram + (REL_LOAD_AT - 0x80000000u);
    if (fread(dst, 1, size, f) != size)
        exit(2);
    fclose(f);
    memcpy(n_bias + REL_LOAD_AT, dst, size);
}

/* The locked cache as the game keeps it (constants, the pair bytes, the matrix stack's top). */
#define MTX_STACK_TOP 0xE0001000u
static void lc_reset(void) {
    putf(0xE0000198u, 0.0f);
    putf(0xE000019Cu, 1.0f);
    putf(0xE00001A0u, 0.5f);
    put8(0xE00001ACu, 0);
    put8(0xE00001ADu, 1);
    put8(0xE00001AEu, 1);
    put8(0xE00001AFu, 0);
    put32(0xE0000094u, MTX_STACK_TOP);
}

static uint32_t host_mxcsr0;
static int force_ordinary; /* ORDINARY=1: never the closed bodies (the recompiler's two forms against each other) */
/* a crash says which case and where (the addresses resolve with llvm-symbolizer against the test binary) */
static void on_crash(int sig, siginfo_t *si, void *uc) {
    (void)uc;
    void *frames[24];
    char msg[160];
    int n = snprintf(msg, sizeof msg, "signal %d at address %p in %s, case %ld; frames:\n", sig, si->si_addr, case_what, case_index);
    if (write(2, msg, (size_t)n) < 0)
        _exit(4);
    backtrace_symbols_fd(frames, backtrace(frames, 24), 2);
    _exit(4);
}
/* SIM_NZ's and SIM_NZW's cold halves (sim_mem.h), as sim_arena.c has them, for the generated objects a test links
 * (t_stc's fn_1_163BC and fn_1_15578): a read at NULL plus k is the window's low page (zeros, harness_init), a write
 * there goes to a sink */
static uint8_t s_low_sink[2 * SIM_LOW];
const void *sim_low_page(const void *p) { return ppc_mem_bias + (uintptr_t)p; }
void *sim_low_sink(const void *p) { return s_low_sink + (uintptr_t)p; }
static void harness_init(int argc, char **argv, const char *dol) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_crash;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    if (argc > 3)
        rng ^= strtoull(argv[3], 0, 0) * 0x9E3779B97F4A7C15ull;
    for (int i = 0; i < 8; i++)
        rnd();
    g_ram = calloc(1, RAM_SIZE);
    g_lc = calloc(1, LC_SIZE);
    n_bias = mmap(NULL, 1ull << 32, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (n_bias == MAP_FAILED || mprotect(n_bias + 0x80000000u, RAM_SIZE, PROT_READ | PROT_WRITE) ||
        mprotect(n_bias + 0xE0000000u, LC_SIZE, PROT_READ | PROT_WRITE) ||
        mprotect(n_bias + 0x90200000u, 0x1000, PROT_READ | PROT_WRITE) || /* (sim_mem.h SIM_ARENA_INST: the section tables) */
        mprotect(n_bias, SIM_LOW, PROT_READ)) { /* (the low page: zeros, read only, as the arena's) */
        perror("mmap");
        exit(2);
    }
    ppc_mem_bias = n_bias;
    if (dol)
        load_dol(dol);
    force_ordinary = getenv("ORDINARY") != NULL;
    lc_reset();
    host_mxcsr0 = _mm_getcsr();
    memset(&G, 0, sizeof G);
    G.ram = g_ram;
    G.ram_size = RAM_SIZE;
    G.exram = g_lc;
    G.exram_size = LC_SIZE; /* its last 8 bytes: the module's write-tracking pointer, null */
    G.msr = 0x00002032u;
    G.hid2 = 0xA0000000u; /* LSQE, PSE */
    G.gqr[2] = 0x00040004u;
    G.gqr[3] = 0x00050005u;
    G.gqr[4] = 0x00060006u;
    G.gqr[5] = 0x00070007u;
    G.fpscr = 0x00000004u; /* NI, round to nearest: the race's */
    /* the bodies metered by cycles (a function with a loop and no closed body runs through its budget variant)
     * leave at a loop head once their cycles reach this; zero would leave at every head without a step */
    G.cycle_budget = 1ll << 40;
}

/* Registers a case does not set hold noise, so that a function reading one it should not is caught. */
static void noise_registers(void) {
    for (int i = 3; i < 13; i++)
        G.gpr[i] = r32();
    for (int i = 0; i < 14; i++) {
        G.fpr[i] = (double)usual_float();
        G.ps1[i] = (double)usual_float();
    }
    G.cr = r32();
    G.gpr[1] = STACK_TOP - 0x100u;
    G.gpr[2] = dol_r2;
    G.gpr[13] = dol_r13;
}

/* The sim's host float mode for both sides; restored for printf and the like. */
#define SIM_MXCSR (PPC_NI ? 0x9FC0u : 0x1F80u)
static inline void sim_mode(void) { _mm_setcsr(SIM_MXCSR); }
static inline void host_mode(void) { _mm_setcsr(host_mxcsr0); }

/* The recompiled bodies of the chunks linked in (closed_syms.h, generated): a closed body where the module
 * has one (the functions the race step reaches), and the ordinary body of every chunk. */
typedef struct {
    uint32_t addr;
    ClosedFn closed;
    void (*ordinary)(CPUState *);
    void (*budget)(void);
} GuestFn;
static const GuestFn *guest_fns;
static int guest_fn_count;
static long ran_closed, ran_ordinary, ran_escaped;
static int (*loop_hook)(uint32_t pc); /* callee.h: a recorded callee entered from an ordinary body */

/* The table the closed bodies look an indirect call's target up in (the module's native_tables.c, made here for
 * the functions linked): a word index from the base to an entry, the entry's budget body. */
#define NATIVE_INDEX_MAX 0x200000u
__attribute__((visibility("hidden"))) unsigned int dolrecomp_native_base, dolrecomp_native_count;
__attribute__((visibility("hidden"))) unsigned short dolrecomp_native_index[NATIVE_INDEX_MAX];
__attribute__((visibility("hidden"))) void (*dolrecomp_native_entries[4096])(void);
static void native_table_fill(void) {
    uint32_t lo = 0xFFFFFFFFu, hi = 0;
    for (int i = 0; i < guest_fn_count; i++)
        if (guest_fns[i].budget) {
            lo = guest_fns[i].addr < lo ? guest_fns[i].addr : lo;
            hi = guest_fns[i].addr > hi ? guest_fns[i].addr : hi;
        }
    if (hi < lo || (hi - lo) / 4 >= NATIVE_INDEX_MAX || guest_fn_count >= 4096) {
        dolrecomp_native_count = 0;
        return;
    }
    dolrecomp_native_base = lo;
    dolrecomp_native_count = (hi - lo) / 4 + 1;
    for (int i = 0, k = 1; i < guest_fn_count; i++)
        if (guest_fns[i].budget) {
            dolrecomp_native_index[(guest_fns[i].addr - lo) / 4] = (unsigned short)k;
            dolrecomp_native_entries[k++] = guest_fns[i].budget;
        }
}
#define RETURN_ADDR 0x80003100u

/* Run the guest function at entry from G until it returns; 0 when it did so normally. Through its closed
 * body when there is one; else through the ordinary bodies, re-entered at ctx->pc as the run loop does. */
static int call_guest(uint32_t entry) {
    const GuestFn *g = NULL;
    for (int i = 0; i < guest_fn_count; i++)
        if (guest_fns[i].addr == entry)
            g = &guest_fns[i];
    G.lr = RETURN_ADDR;
    G.exception = 0;
    uint32_t fpscr0 = G.fpscr;
    uint64_t guard = 0;
    sim_mode();
    int in_loop = 1;
    if (g && g->closed && !force_ordinary) {
        ClosedResult r = g->closed(&G, ((uint64_t)G.lr << 32) | entry, 0, 0);
        ran_closed++;
        in_loop = (int)(r.guard >> 63); /* an escape: the run loop goes on at ctx->pc in the ordinary bodies */
        ran_escaped += in_loop;
    } else {
        G.pc = entry;
        ran_ordinary++;
    }
    if (in_loop) {
        for (int steps = 0; G.pc != RETURN_ADDR && !G.exception && steps < 100000; steps++) {
            if (loop_hook && loop_hook(G.pc))
                continue;
            const GuestFn *at = NULL;
            for (int i = 0; i < guest_fn_count; i++)
                if (guest_fns[i].addr <= G.pc && (!at || guest_fns[i].addr > at->addr))
                    at = &guest_fns[i];
            if (!at)
                break;
            at->ordinary(&G);
        }
        if (G.pc != RETURN_ADDR)
            guard = 1ull << 63;
    }
    uint32_t m = _mm_getcsr();
    host_mode();
    if ((guard >> 63) || G.exception || (m & 0xFFC0u) != SIM_MXCSR) {
        fail_head();
        printf("  the recompiled body of %08X did not return normally: guard %016llx exception %x pc %08x mxcsr %x\n", entry,
               (unsigned long long)guard, G.exception, G.pc, m);
        return 1;
    }
    /* FPSCR's control bits (RN, NI, the enables): a function that sets a rounding mode must put it back. The
     * status bits (FX, FPRF, the sticky flags) are not compared: nothing in the sim reads them (study 2.1). */
    if ((G.fpscr ^ fpscr0) & 0xFFu) {
        fail_head();
        printf("  the recompiled body of %08X left FPSCR %08x (was %08x)\n", entry, G.fpscr, fpscr0);
        return 1;
    }
    return 0;
}

/* The native side under the sim's mode; it must leave the mode as it found it (a hand-written function that
 * changes the rounding for a floor must restore it). */
static int native_mode_bad;
#define NATIVE(stmt)                                                                                             \
    do {                                                                                                         \
        sim_mode();                                                                                              \
        stmt;                                                                                                    \
        uint32_t m_ = _mm_getcsr();                                                                              \
        host_mode();                                                                                             \
        if ((m_ & 0xFFC0u) != SIM_MXCSR) {                                                                       \
            fail_head();                                                                                         \
            printf("  the native function left MXCSR %x\n", m_);                                               \
            native_mode_bad = 1;                                                                                 \
        }                                                                                                        \
    } while (0)

/* the branches the native functions reached (the plain build's coverage counters), then cleared */
static void print_cover(int first, int count) {
#ifdef PPC_COVERAGE
    printf("  branches reached:");
    for (int i = first; i < first + count; i++)
        printf(" %d:%lu", i, ppc_cover[i]);
    printf("\n");
    for (int i = first; i < first + count; i++)
        if (!ppc_cover[i])
            printf("  BRANCH %d NEVER REACHED\n", i);
    memset(ppc_cover, 0, sizeof ppc_cover);
#else
    (void)first, (void)count;
#endif
}
static void report(const char *name, long cases) {
    printf("%-34s %10ld cases, %ld differences", name, cases, failures);
    if (nan_choice)
        printf(" (%ld NaN words of another sign or payload)", nan_choice);
    printf("\n");
    nan_choice = 0;
}
#endif
