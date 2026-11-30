/* t_skin.c: the native drawing's C of three hand-written assembly routines (port/native/gfx/gfx_asm.c) against the
 * recompiled game's code for them (the 0.6.5 module's chunks: DolRecomp's bodies of the same instructions).
 *   t_skin N FILTER SEED        (CAPTURE=FILE: also every call recorded by the native program, gfx_asm.c's
 *                                GFX_ASM_CAPTURE; ENTRY_NONFINITE=1: the caller's f5..f8 not finite, see below)
 *   fn_80078538  a skinned model's vertices on the CPU through the locked cache (DMA_U/DMA_L, the HID2 wait,
 *                paired singles, psq_l/psq_st)
 *   fn_80078884  format-0 triangle strips to the write-gather pipe through paired singles
 *   fn_80078944  format-1 triangle strips (words)
 * Compared, every case: the memory either side may write (the vertex records, the locked cache's ring at
 * 0xE0003800, all of RAM every 1024 cases and at the end), the bytes sent to the pipe (every byte, in order) and r3.
 * The locked cache's DMA on the recompiled side is the game's: mtspr DMA_L calls the runtime's SPR hook, which in
 * the game is StaticRecompCore::HookSPRWrite (MMU::DMA_MemoryToLC); spr_write below is that hook's DMA branch.
 * The pipe on the recompiled side is the module's own inline pipe (dolrecomp_gather_pipe); on the native side
 * gfx_wg_put8/16/32 (gfx_dev.c's are bytes in order, here they are recorded).
 * Not compared: the floating registers the routines leave (their callers are C: MWCC keeps nothing in f0..f13
 * across a call) and CR. */
/* the locked cache: the console's 16 KiB, and past it what fn_80078538's refill writes (up to 0x4200; the game's
 * runtime keeps 256 KiB there, as the native arena does); the module's write-tracking pointer in the last 8 bytes */
#define LC_SIZE 0x8000u
#include "harness.h"
#include "closed_syms.h"

int32_t fn_80078538(void *block);
uint32_t fn_80078884(uint32_t flags, uint32_t base, uint32_t stream, uint32_t total);
uint32_t fn_80078944(uint32_t flags, uint32_t base, uint32_t stream, uint32_t total);

static int bad;
#define CALL(addr) bad |= call_guest(0x##addr##u)

/* ---- the pipe: both sides' bytes ---- */
#define LOG_MAX (8u << 20)
static uint8_t *log_g, *log_n;
static uint32_t len_g, len_n;
static uint8_t pipe_buf[4096];
static uint8_t *pipe_pos;
static int log_over;
static void pipe_flush(CPUState *c) {
    (void)c;
    uint32_t n = (uint32_t)(pipe_pos - pipe_buf);
    if (len_g + n > LOG_MAX)
        log_over = 1;
    else
        memcpy(log_g + len_g, pipe_buf, n), len_g += n;
    pipe_pos = pipe_buf;
}
void gfx_wg_put8(uint32_t v) {
    if (len_n < LOG_MAX)
        log_n[len_n++] = (uint8_t)v;
    else
        log_over = 1;
}
void gfx_wg_put16(uint32_t v) { gfx_wg_put8(v >> 8), gfx_wg_put8(v); }
void gfx_wg_put32(uint32_t v) { gfx_wg_put8(v >> 24), gfx_wg_put8(v >> 16), gfx_wg_put8(v >> 8), gfx_wg_put8(v); }
static void logs_reset(void) {
    pipe_pos = pipe_buf;
    len_g = len_n = 0;
    log_over = 0;
}
static int cmp_logs(void) {
    pipe_flush(&G);
    if (log_over) {
        fail_head();
        printf("  the pipe's log overflowed\n");
        return 1;
    }
    uint32_t n = len_g < len_n ? len_g : len_n, i = 0;
    while (i < n && log_g[i] == log_n[i])
        i++;
    if (i == n && len_g == len_n)
        return 0;
    fail_head();
    if (failures < 20) {
        printf("  pipe bytes: recomp %u native %u, first difference at %u:", len_g, len_n, i);
        for (uint32_t k = i & ~3u; k < (i & ~3u) + 16 && k < len_g; k++)
            printf(" %02x", log_g[k]);
        printf(" / native");
        for (uint32_t k = i & ~3u; k < (i & ~3u) + 16 && k < len_n; k++)
            printf(" %02x", log_n[k]);
        printf("\n");
    }
    return 1;
}

/* ---- the locked cache's DMA as the game's runtime does it (StaticRecompCore_Hooks.cpp, HookSPRWrite: SPR_DMAL
 * with DMA_T; MMU::DMA_MemoryToLC: CopyFromEmu of 32 * length bytes to L1 + (LC_ADDR & 0x3FFFF)) ---- */
static uint32_t spr_dmau, spr_dmal;
static long dma_loads, dma_lines;
static void spr_write(CPUState *c, u16 spr, u32 v, u32 cia) {
    (void)c;
    if (spr == 922) {
        spr_dmau = v;
        return;
    }
    if (spr != 923) {
        printf("t_skin: mtspr %u at %08x\n", spr, cia);
        exit(3);
    }
    spr_dmal = v;
    if (v & 2u) {
        uint32_t mem = spr_dmau & ~0x1Fu, lc = (v & ~0x1Fu) & 0x3FFFFu;
        uint32_t len = ((spr_dmau & 0x1Fu) << 2) | ((v >> 2) & 3u);
        if (!len)
            len = 128;
        if (!(v & 0x10u) || mem + 32u * len > RAM_SIZE || lc + 32u * len > LC_SIZE - 8u) {
            printf("t_skin: a DMA the test does not model: DMA_U %08x DMA_L %08x\n", spr_dmau, v);
            exit(3);
        }
        memcpy(g_lc + lc, g_ram + mem, 32u * len);
        dma_loads++, dma_lines += len;
    }
    spr_dmal &= ~2u;
}

/* ---- coverage of the assembly's paths (the C's own branch coverage: the cov build, llvm-cov) ---- */
enum {
    P_REFILL, P_NOREFILL, P_N0, P_N1, P_NMANY, P_RING_WRAP, P_R8_NEG, P_UNALIGNED, P_ONE_VERTEX, P_LONG,
    F_C0, F_MULTI, F_TOTAL_LE0, F_TOTAL_SHORT, F_BIG_COUNT, F_BIT0, F_BIT1, F_BIT2, F_BIT3, F_NOBIT0, F_NOBIT1,
    F_NOBIT2, F_NOBIT3, P_COUNT
};
static const char *path_name[P_COUNT] = {
    "538 refill", "538 no refill at a vertex", "538 a vertex of 0 influences", "538 of 1", "538 of >32",
    "538 ring wrapped", "538 r8 <= -32", "538 stream not 32-aligned", "538 one vertex", "538 >500 vertices",
    "strip of count 0", "several strips", "total <= 0 at the start", "total short of the strips",
    "count > 0xFFFF (884) or > 1000 (944)", "flag a set", "flag b set", "flag c set", "flag d set", "flag a clear",
    "flag b clear", "flag c clear", "flag d clear"};
static long path_count[3][P_COUNT];

/* ---- inputs ---- */
#define BLOCK_AT 0x80400000u
#define TABLE_PTR 0x801A6DA4u /* lbl_801A6DA4: the matrix table's address */
#define TABLE_AT 0x80700000u
#define MTX_AT 0x80710000u
#define STREAM_AT 0x80800000u
#define RECORDS_AT 0x80C00000u

static float game_pos(void) { return edge_float((float)((unit() * 2 - 1) * (r32() % 4 ? 30.0 : 3000.0))); }
static float game_unit(void) { return edge_float((float)(unit() * 2 - 1)); }

/* the influences' matrices: nm matrices (rotation-like with a translation), the table of their addresses */
static void put_matrices(uint32_t nm) {
    for (uint32_t i = 0; i < nm; i++) {
        uint32_t m = MTX_AT + 0x30u * i + (r32() % 16 == 0 ? 0x10000u + 4u * (r32() % 64) : 0); /* some elsewhere */
        put32(TABLE_AT + 4u * i, m);
        for (int k = 0; k < 12; k++)
            putf(m + 4u * (uint32_t)k, (k & 3) == 3 ? game_pos() : game_unit());
    }
}

/* NaN words that differ between the sides (counted apart by cmp_mem, as the harness does everywhere): which kind.
 * x86's default NaN (an invalid operation: inf - inf, 0 * inf) is 0xFFC00000; the case's own NaN is case_nan. */
static long nan_kind[4]; /* sign only; default against the case's; the case's quiet against signalling; other */
static void nan_tally(uint32_t ea, uint32_t bytes) {
    for (uint32_t a = ea; a < ea + bytes; a += 4) {
        uint32_t g = gget32(a), v = nget32(a);
        if (g == v || !both_nan(g, v))
            continue;
        if ((g ^ v) == 0x80000000u)
            nan_kind[0]++;
        else if (g == 0xFFC00000u || v == 0xFFC00000u)
            nan_kind[1]++;
        else if (((g ^ v) & 0x7FFFFFFFu) == 0x00400000u)
            nan_kind[2]++;
        else
            nan_kind[3]++;
    }
}

/* fn_80078538: r3 = the block: count, influence stream offset, record offset */
static void t_fn_80078538(void) {
    uint32_t nm = 1 + r32() % 40;
    put_matrices(nm);
    put32(TABLE_PTR, TABLE_AT);
    uint32_t nv;
    switch (r32() % 8) {
    case 0: nv = 1; break;
    case 1: nv = 500 + r32() % 1500; break;
    default: nv = 1 + r32() % 120; break;
    }
    int heavy = r32() % 6 == 0;                       /* many influences a vertex: the ring wraps, r8 far below 0 */
    if (heavy && nv > 200)
        nv = 200;
    uint32_t block = BLOCK_AT + 4u * (r32() % 256);
    uint32_t stream = STREAM_AT + (r32() % 3 ? 32u * (r32() % 64) : 4u * (r32() % 512));
    uint32_t recs = RECORDS_AT + 4u * (r32() % 64);
    put32(block, nv);
    put32(block + 4, stream - block);
    put32(block + 8, recs - block);
    uint32_t total = 0;
    int r8 = 0x20, seen_refill = 0, seen_norefill = 0;
    for (uint32_t v = 0; v < nv; v++) {
        uint32_t rec = recs + 0x40u * v;
        uint32_t n = heavy ? r32() % 120 : (r32() % 10 == 0 ? 0 : 1 + r32() % 4);
        if (r32() % 400 == 0)
            n = 200 + r32() % 56;
        for (uint32_t k = 0; k < 0x40; k += 4)
            put32(rec + k, r32());
        put8(rec + 0x34, (uint8_t)n);
        path_count[0][P_N0] += n == 0;
        path_count[0][P_N1] += n == 1;
        path_count[0][P_NMANY] += n > 32;
        r8 -= (int)n;
        if (r8 <= -32)
            path_count[0][P_R8_NEG]++;
        if (r8 > 0)
            seen_norefill = 1;
        else
            seen_refill = 1, r8 += 0x20;
        total += n ? n : 1;
    }
    path_count[0][P_REFILL] += seen_refill;
    path_count[0][P_NOREFILL] += seen_norefill;
    path_count[0][P_RING_WRAP] += total > 64;
    path_count[0][P_UNALIGNED] += (stream & 31u) != 0;
    path_count[0][P_ONE_VERTEX] += nv == 1;
    path_count[0][P_LONG] += nv > 500;
    /* the stream and what the DMA reads after it (up to 0x400 bytes past each refill) */
    uint32_t bytes = 0x800u + 0x400u * nv + 64u; /* the first DMA, then at most one refill a vertex */
    for (uint32_t a = stream & ~31u; a < stream + bytes; a += 32) {
        float w = r32() % 3 ? (float)unit() : edge_float((float)unit());
        putf(a + 0x00, game_pos()), putf(a + 0x04, game_pos()), putf(a + 0x08, game_pos());
        putf(a + 0x0C, game_unit()), putf(a + 0x10, game_unit()), putf(a + 0x14, game_unit());
        put16(a + 0x18, (uint16_t)(r32() % nm));
        put16(a + 0x1A, (uint16_t)r32());
        putf(a + 0x1C, w);
    }
    G.gpr[3] = block;
    CALL(80078538);
    int32_t r;
    NATIVE(r = fn_80078538(nptr(block)));
    bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3 (the ring offset)");
    nan_tally(recs, 0x40u * nv);
    bad |= cmp_mem(recs, 0x40u * nv, "the vertex records");
    bad |= cmp_mem(0xE0003800u, 0xA00u, "the locked cache's ring and past it");
    bad |= cmp_words(block, 3, "the block");
    bad |= cmp_logs();
    if (bad && failures < 20)
        printf("  nv=%u nm=%u total influences=%u stream %08x records %08x heavy=%d\n", nv, nm, total, stream, recs, heavy);
}

/* the strips' records: floats (some edge values) in every word, the colour word at +0x30 any bits */
static void put_records(uint32_t base, uint32_t bytes, int colour) {
    for (uint32_t k = 0; k < bytes; k += 4)
        put32(base + k, colour && (k & 0x3Fu) == 0x30u ? r32() : fbits(k % 0x40u < 0x0Cu ? game_pos() : game_unit()));
}
static void strip_paths(int f, uint32_t flags, const uint32_t bits[4], int strips, int c0, int big, int32_t total,
                        uint32_t sum) {
    for (int b = 0; b < 4; b++)
        path_count[f][(flags & bits[b] ? F_BIT0 : F_NOBIT0) + b]++;
    path_count[f][F_C0] += c0;
    path_count[f][F_MULTI] += strips > 1;
    path_count[f][F_TOTAL_LE0] += total <= 0;
    path_count[f][F_TOTAL_SHORT] += total > 0 && (uint32_t)total < sum;
    path_count[f][F_BIG_COUNT] += big;
}
static uint32_t strip_flags(const uint32_t bits[4]) {
    uint32_t flags = 0;
    for (int b = 0; b < 4; b++)
        if (r32() & 1)
            flags |= bits[b];
    if (r32() % 3 == 0)
        flags |= r32() & ~(bits[0] | bits[1] | bits[2] | bits[3]); /* the caller's other bits */
    return flags;
}

/* fn_80078884: r3 flags, r4 the records, r5 the stream of words, r6 the total */
static void t_fn_80078884(void) {
    static const uint32_t bits[4] = {0x800u, 0x2000u, 0x4000u, 0x8000u};
    uint32_t nrec = 1 + r32() % 300;
    uint32_t base = RECORDS_AT + 4u * (r32() % 64);
    put_records(base, 0x40u * nrec, 1);
    uint32_t flags = strip_flags(bits);
    int strips = r32() % 4 == 0 ? 1 : 1 + (int)(r32() % 30);
    uint32_t s = STREAM_AT + 4u * (r32() % 64), w = s, sum = 0;
    int c0 = 0, big = 0;
    for (int k = 0; k < strips; k++) {
        uint32_t c = r32() % 8 == 0 ? 0 : 1 + r32() % 40;
        if (r32() % 4000 == 0)
            c = 0x10000u + r32() % 8, big = 1;
        c0 |= c == 0;
        put32(w, c), w += 4;
        uint32_t m = c ? c : 1; /* a count of 0 still sends one vertex */
        for (uint32_t i = 0; i < m; i++, w += 4)
            put32(w, r32() % 16 ? 0x40u * (r32() % nrec) : 4u * (r32() % (0x40u * nrec / 4u)));
        sum += c + 1;
    }
    put32(w, r32()); /* the inner loop reads one word past the last strip */
    int32_t total = (int32_t)sum;
    switch (r32() % 6) {
    case 0: total = -(int32_t)(r32() % 3); break;           /* one strip all the same */
    case 1: total = (int32_t)(1 + r32() % sum); break;      /* ends early (on the first strip that reaches it) */
    default: break;
    }
    G.gpr[3] = flags, G.gpr[4] = base, G.gpr[5] = s, G.gpr[6] = (uint32_t)total;
    CALL(80078884);
    uint32_t r;
    NATIVE(r = fn_80078884(flags, base, s, (uint32_t)total));
    bad |= cmp_u(G.gpr[3], r, "r3");
    bad |= cmp_logs();
    strip_paths(1, flags, bits, strips, c0, big, total, sum);
    if (bad && failures < 20)
        printf("  flags=%08x strips=%d sum=%u total=%d\n", flags, strips, sum, total);
}

/* fn_80078944: r3 flags, r4 the records, r5 the stream of halfwords, r6 the total */
static void t_fn_80078944(void) {
    static const uint32_t bits[4] = {0x1000u, 0x2000u, 0x4000u, 0x8000u};
    uint32_t base = RECORDS_AT + 2u * (r32() % 64);
    uint32_t span = r32() % 4 ? 0x40u * (1 + r32() % 100) : 0x10000u;  /* offsets are halfwords: up to 0xFFFF */
    put_records(base, span + 0x40u, r32() & 1);
    uint32_t flags = strip_flags(bits);
    int strips = r32() % 4 == 0 ? 1 : 1 + (int)(r32() % 30);
    uint32_t s = STREAM_AT + 2u * (r32() % 64), w = s, sum = 0;
    int c0 = 0, big = 0;
    for (int k = 0; k < strips; k++) {
        uint32_t c = r32() % 8 == 0 ? 0 : 1 + r32() % 40;
        if (r32() % 500 == 0)
            c = 1000 + r32() % 0xF000u, big = 1;
        c0 |= c == 0;
        put16(w, (uint16_t)c), w += 2;
        uint32_t m = c ? c : 1;
        for (uint32_t i = 0; i < m; i++, w += 2) {
            uint32_t o = r32() % 8 ? 0x40u * (r32() % (span / 0x40u ? span / 0x40u : 1)) : r32() % span;
            put16(w, (uint16_t)(r32() % 4 ? o & ~3u : o & ~1u)); /* some only halfword-aligned */
        }
        sum += c + 1;
    }
    put16(w, (uint16_t)r32());
    int32_t total = (int32_t)sum;
    switch (r32() % 6) {
    case 0: total = -(int32_t)(r32() % 3); break;
    case 1: total = (int32_t)(1 + r32() % sum); break;
    default: break;
    }
    G.gpr[3] = flags, G.gpr[4] = base, G.gpr[5] = s, G.gpr[6] = (uint32_t)total;
    CALL(80078944);
    uint32_t r;
    NATIVE(r = fn_80078944(flags, base, s, (uint32_t)total));
    bad |= cmp_u(G.gpr[3], r, "r3");
    bad |= cmp_logs();
    strip_paths(2, flags, bits, strips, c0, big, total, sum);
    if (bad && failures < 20)
        printf("  flags=%08x strips=%d sum=%u total=%d\n", flags, strips, sum, total);
}

/* ---- calls recorded by the native program (gfx_asm.c, GFX_ASM_CAPTURE=FILE): each record is the routine, its
 * arguments, then regions of memory (guest address, length, the bytes) as they were at the call. Replayed into
 * both memories, the routine run on both sides, and compared as above. ---- */
static long captured[3];
static int run_capture(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return 1;
    }
    int fails = 0;
    long index = 0;
    uint32_t hdr[6];
    uint8_t *buf = malloc(1u << 24);
    while (fread(hdr, 4, 6, f) == 6) { /* magic 'GASM', routine, r3, r4, r5, r6; then a region count */
        if (hdr[0] != 0x4D534147u) {
            printf("t_skin: %s: a bad record at %ld\n", path, index);
            return 1;
        }
        uint32_t nreg;
        if (fread(&nreg, 4, 1, f) != 1)
            break;
        for (uint32_t i = 0; i < nreg; i++) {
            uint32_t at[2];
            if (fread(at, 4, 2, f) != 2 || at[1] > (1u << 24) || fread(buf, 1, at[1], f) != at[1]) {
                printf("t_skin: %s: a short record at %ld\n", path, index);
                return 1;
            }
            put_bytes(at[0], buf, at[1]);
        }
        case_index = index++;
        noise_registers();
        logs_reset();
        bad = 0;
        native_mode_bad = 0;
        uint32_t fn = hdr[1];
        G.gpr[3] = hdr[2], G.gpr[4] = hdr[3], G.gpr[5] = hdr[4], G.gpr[6] = hdr[5];
        if (fn == 0x80078538u) {
            case_what = "captured fn_80078538";
            uint32_t nv = gget32(hdr[2]), recs = hdr[2] + gget32(hdr[2] + 8);
            CALL(80078538);
            int32_t r;
            NATIVE(r = fn_80078538(nptr(hdr[2])));
            bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3 (the ring offset)");
            nan_tally(recs, 0x40u * nv);
            bad |= cmp_mem(recs, 0x40u * nv, "the vertex records");
            bad |= cmp_mem(0xE0003800u, 0xA00u, "the locked cache's ring and past it");
            captured[0]++;
        } else if (fn == 0x80078884u || fn == 0x80078944u) {
            case_what = fn == 0x80078884u ? "captured fn_80078884" : "captured fn_80078944";
            uint32_t r;
            if (fn == 0x80078884u) {
                CALL(80078884);
                NATIVE(r = fn_80078884(hdr[2], hdr[3], hdr[4], hdr[5]));
                captured[1]++;
            } else {
                CALL(80078944);
                NATIVE(r = fn_80078944(hdr[2], hdr[3], hdr[4], hdr[5]));
                captured[2]++;
            }
            bad |= cmp_u(G.gpr[3], r, "r3");
        } else {
            printf("t_skin: %s: routine %08x at %ld\n", path, fn, index);
            return 1;
        }
        bad |= cmp_logs() | native_mode_bad;
        if ((index & 1023) == 0)
            bad |= cmp_all();
        if (bad)
            failures++, fails++;
        if (failures >= 20)
            break;
    }
    bad = cmp_all();
    fails += bad;
    fclose(f);
    printf("%-34s %10ld calls (fn_80078538 %ld, fn_80078884 %ld, fn_80078944 %ld), %d differences", path, index,
           captured[0], captured[1], captured[2], fails);
    if (nan_choice)
        printf(" (%ld NaN words of another sign or payload)", nan_choice);
    printf("\n");
    nan_choice = 0;
    return fails;
}

#include "t_skin_list.h"

int main(int argc, char **argv) {
    long n = argc > 1 ? atol(argv[1]) : 10000;
    const char *filter = argc > 2 ? argv[2] : "all";
    harness_init(argc, argv, getenv("DOL") ? getenv("DOL") : "main.dol");
    closed_enable_all();
    G.spr_write = spr_write;
    log_g = malloc(LOG_MAX), log_n = malloc(LOG_MAX);
    dolrecomp_gather_pipe[0] = &pipe_pos;
    dolrecomp_gather_pipe[1] = pipe_buf;
    dolrecomp_gather_pipe[2] = (void *)pipe_flush;
    int nonfinite = getenv("ENTRY_NONFINITE") != NULL;
    if (getenv("EDGE_RATE")) /* one value in EDGE_RATE an edge value (0: none); default 24 */
        edge_rate = atoi(getenv("EDGE_RATE"));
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
            /* The caller's f5..f8: the routine clears its sums as x - x from them, which is +0 for every finite
             * value (the native C starts from 0). ENTRY_NONFINITE=1 puts an infinity or a NaN in one lane. */
            if (nonfinite) {
                double v[3] = {__builtin_inf(), -__builtin_inf(), __builtin_nan("")};
                int reg = 5 + (int)(r32() % 4);
                if (r32() & 1)
                    G.fpr[reg] = v[r32() % 3];
                else
                    G.ps1[reg] = v[r32() % 3];
            }
            logs_reset();
            bad = 0;
            native_mode_bad = 0;
            tests[t].one();
            bad |= native_mode_bad;
            if ((i & 1023) == 1023 || i == n - 1)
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
    if (getenv("CAPTURE"))
        total_fail += run_capture(getenv("CAPTURE"));
    print_classes();
    for (int f = 0; f < 3; f++) {
        static const char *fn[3] = {"fn_80078538", "fn_80078884", "fn_80078944"};
        printf("  paths %s:", fn[f]);
        for (int p = f ? F_C0 : 0; p < (f ? P_COUNT : F_C0); p++)
            printf(" %s %ld;", path_name[p], path_count[f][p]);
        printf("\n");
    }
    printf("  NaN words of another sign or payload (fn_80078538's records): sign only %ld; x86's default NaN against an "
           "operand's %ld; quiet against signalling %ld; other %ld\n", nan_kind[0], nan_kind[1], nan_kind[2], nan_kind[3]);
    printf("  locked cache DMA: %ld loads, %ld lines\n", dma_loads, dma_lines);
    printf("  recompiled bodies run: %ld closed (%ld of them left for the ordinary bodies part way), %ld ordinary only\n",
           ran_closed, ran_escaped, ran_ordinary);
    printf("t_skin: %ld cases, %ld differences\n", total, total_fail);
    return total_fail != 0;
}
