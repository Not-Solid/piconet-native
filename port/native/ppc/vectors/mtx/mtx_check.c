/* mtx_check.c: the matrix vectors (L-ARM.3; handbook/sim.md "The matrix library's fast paths"). Every entry of
 * ppc_mtx.h is called on chosen inputs (splitmix64, the seed below) from the same memory, and everything it can
 * change is hashed: its result's bits, the locked cache's library block (mtxA, mtxB, the stack pointer, the constants),
 * the guest buffers its pointers lead to and the matrix stack. One line an entry: name, calls, FNV-1a 64 hash.
 * mtx.tsv holds the lines of the x86-64-v3 build with the fast paths (APP_MTX's default); every other build, mode and
 * host must print the same:
 *   x86-64-v3, mode 0 (fast paths), 1 (both ways, compared: no DIFFERING), 2 (the old code only)
 *   x86-64-v3 with -DPPC_TINY_GUARD=1: the tested forms every non-x86 host compiles
 *   AArch64 (the arm64 runner): the old code and the tested forms on the host's own FMA and FPCR
 *
 * The inputs: about 80% normal singles of moderate exponent (the fast paths' own ground), the rest zeros, denormals,
 * infinities, quiet and signalling NaNs, extreme exponents; angles over the whole int32 range. The library's tables
 * (sine, tangent, arc tangent: game data, ppc_mtx.h) are stand-ins made of exact values: what is tested is that two
 * builds compute the same bits from the same table, not the table.
 *
 *   mtx_check [--mode 0|1|2] [--calls N] [--record]    (check.sh builds and runs it)
 * Without --record it compares with mtx.tsv (next to the binary's source, or MTX_TSV) and exits 1 on a difference.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "ppc_mtx.h"
#include "ppc_mtx_check.h"
#include "ppc_ops.h"

void ppc_fpenv_enter(void);
void ppc_fpenv_leave(void);

#define SEED 0x4C2D41524D2E33ull /* "L-ARM.3" */
#define G_BUF 0x80001000u        /* guest buffers: 16 blocks of 64 bytes */
#define G_STACK_LO 0x80010000u   /* the matrix stack: 0x80010000 .. 0x80020000, its pointer starts mid-way */
#define G_STACK_SP 0x80018000u
#define G_STACK_HI 0x80020000u
#define LC_ADDR 0xE0000000u
#define LC_HASHED 0x1B0u

static uint64_t s_rng;
static uint64_t next(void) {
    uint64_t z = (s_rng += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
static uint32_t rnd_bits(void) {
    const uint32_t r = (uint32_t)next(), m = (uint32_t)next() & 0x007FFFFFu, s = r & 0x80000000u;
    switch ((r >> 8) % 100) {
    case 0: case 1: return s;                                     /* zero */
    case 2: case 3: return s | (m ? m : 1);                       /* denormal */
    case 4: return s | 0x7F800000u;                               /* infinity */
    case 5: return s | 0x7FC00000u | (m & 0x3FFFFFu);             /* quiet NaN */
    case 6: return s | 0x7F800000u | ((m & 0x3FFFFFu) | 1u);      /* signalling NaN */
    case 7: case 8: return s | (((r >> 16) & 0xFFu) << 23) | m;   /* any exponent */
    case 9: return s | 0x3F800000u;                               /* one */
    default: return s | ((107u + ((r >> 16) % 40u)) << 23) | m;   /* 2^-20 .. 2^19 */
    }
}
static float rnd(void) { return ppc_f32_from_bits(rnd_bits()); }
static double rnd_d(void) {
    /* a register's double: a single widened, or a double with low bits (the entries that narrow it themselves) */
    const uint64_t r = next();
    if (r & 1)
        return (double)rnd();
    const uint32_t b = rnd_bits();
    const uint64_t e = (b >> 23) & 0xFF;
    if (e == 0 || e == 0xFF)
        return (double)ppc_f32_from_bits(b);
    return ppc_f64_from_bits(((uint64_t)(b & 0x80000000u) << 32) | ((e - 127 + 1023) << 52) |
                             ((uint64_t)(b & 0x7FFFFFu) << 29) | ((r >> 8) & 0x1FFFFFFFu));
}
static int32_t rnd_angle(void) {
    const uint64_t r = next();
    switch (r & 3) {
    case 0: return (int32_t)(r >> 32);                  /* any */
    case 1: return (int16_t)(r >> 32);                  /* a 16-bit angle */
    case 2: return (int32_t)((r >> 32) & 0x3) * 0x4000; /* a quarter turn's multiple */
    default: return (int32_t)(r >> 40) - 0x800000;
    }
}

static uint8_t *s_bias;
static uint8_t *at(uint32_t g) { return s_bias + g; }
static float *buf(int i) { return (float *)at(G_BUF + 64u * (unsigned)i); }
static void st_be(void *p, uint32_t v) { v = __builtin_bswap32(v); memcpy(p, &v, 4); }

static float s_sin[0x4001], s_tan[0x4001], s_atan[0x2000];
static void tables(void) {
    for (int i = 0; i <= 0x4000; i++)
        s_sin[i] = (float)i * 0x1p-14f, s_tan[i] = (float)i * 0x1p-10f;
    for (int i = 0; i < 0x2000; i++)
        s_atan[i] = (i & 1) ? (float)(i >> 1) * 0x1p-12f : (float)(i >> 1) * 0x1p-1f;
    ppc_mtx_sin_table = s_sin, ppc_mtx_tan_table = s_tan, ppc_mtx_atan_table = s_atan;
}

static void fill(void) {
    uint8_t *lc = at(LC_ADDR);
    memset(lc, 0, LC_HASHED);
    for (int i = 0; i < 24; i++) /* mtxA, mtxB */
        st_be(lc + 4 * i, rnd_bits());
    st_be(lc + 0x94, G_STACK_SP);
    st_be(lc + 0x198, 0x00000000u);
    st_be(lc + 0x19C, 0x3F800000u);
    st_be(lc + 0x1A0, 0x3F000000u);
    lc[0x1AC] = 0, lc[0x1AD] = 1, lc[0x1AE] = 1, lc[0x1AF] = 0;
    for (int i = 0; i < 16 * 16; i++)
        st_be(at(G_BUF) + 4 * i, rnd_bits());
    for (uint32_t g = G_STACK_LO; g < G_STACK_HI; g += 4)
        st_be(at(g), (g - G_STACK_LO) * 0x9E3779B1u);
}

static uint64_t fnv(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++)
        h = (h ^ b[i]) * 0x100000001B3ull;
    return h;
}
/* the hashed words: the locked cache's block, the buffers, the stack around its pointer (big-endian words) */
static uint64_t hash_words(uint64_t h, const uint8_t *p, size_t n, int canon) {
    for (size_t i = 0; i < n; i += 4) {
        uint32_t w;
        memcpy(&w, p + i, 4);
        w = __builtin_bswap32(w);
        if (canon && (w & 0x7FFFFFFFu) > 0x7F800000u)
            w = 0x7FC00000u;
        h = fnv(h, &w, 4);
    }
    return h;
}
static uint64_t hash_state(uint64_t h, uint64_t r, int canon) {
    uint32_t rw[2] = {(uint32_t)r, (uint32_t)(r >> 32)};
    for (int i = 0; i < 2 && canon; i++)
        if ((rw[i] & 0x7FFFFFFFu) > 0x7F800000u)
            rw[i] = 0x7FC00000u;
    h = fnv(h, rw, 8);
    h = hash_words(h, at(LC_ADDR), LC_HASHED, canon);
    h = hash_words(h, at(G_BUF), 16 * 64, canon);
    return hash_words(h, at(G_STACK_SP - 0x600), 0xC00, canon);
}

/* one call of entry k on fresh inputs; its result's bits into *res */
#define F(x) ppc_f32_bits(x)
enum {
#define E(name, ...) K_##name,
#include "mtx_entries.inc"
#undef E
};
static int call(int k, uint64_t *res) {
    float *a = buf(0), *b = buf(1), *d = buf(2), *m = buf(3), *m2 = buf(4);
    float f;
    switch (k) {
#define E(name, ...) case K_##name: { __VA_ARGS__; } return 1;
#include "mtx_entries.inc"
#undef E
    default: (void)a, (void)b, (void)d, (void)m, (void)m2, (void)f; return 0;
    }
}
static const char *const s_names[] = {
#define E(name, ...) #name,
#include "mtx_entries.inc"
#undef E
};
#define N_ENTRIES ((int)(sizeof s_names / sizeof s_names[0]))

static const char *tsv_path(void) {
    const char *p = getenv("MTX_TSV");
    return p ? p : MTX_TSV_DEFAULT;
}

int main(int argc, char **argv) {
    int mode = 0, record = 0, nan_exact = 0;
    long calls = 20000;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--mode") && i + 1 < argc)
            mode = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--calls") && i + 1 < argc)
            calls = atol(argv[++i]);
        else if (!strcmp(argv[i], "--record"))
            record = 1;
        else if (!strcmp(argv[i], "--nan-exact"))
            nan_exact = 1;
        else {
            fprintf(stderr, "usage: mtx_check [--mode 0|1|2] [--calls N] [--record] [--nan-exact]\n");
            return 2;
        }
    }
    /* the window: 4 GiB at a 4 GiB boundary (sim_mem.h), the two parts the library reaches made writable */
    uint8_t *w = mmap(NULL, 1ull << 33, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (w == MAP_FAILED) {
        perror("mtx_check: mmap");
        return 2;
    }
    s_bias = (uint8_t *)(((uintptr_t)w + (1ull << 32) - 1) & ~((1ull << 32) - 1));
    if (mprotect(at(0x80000000u), 0x100000, PROT_READ | PROT_WRITE) ||
        mprotect(at(LC_ADDR), 0x4000, PROT_READ | PROT_WRITE)) {
        perror("mtx_check: mprotect");
        return 2;
    }
    ppc_mem_bias = s_bias;
    tables();
    ppc_mtx_mode = mode;

    char (*lines)[96] = calloc((size_t)N_ENTRIES, sizeof *lines);
    const char *dump = getenv("MTX_DUMP"); /* an entry's name: each call's inputs and outputs, a line a call */
    ppc_fpenv_enter();
    for (int k = 0; k < N_ENTRIES; k++) {
        s_rng = SEED ^ ((uint64_t)k << 48);
        uint64_t h = 0xCBF29CE484222325ull, hc = h;
        for (long c = 0; c < calls; c++) {
            fill();
            const int show = dump && !strcmp(dump, s_names[k]);
            uint32_t before[24 + 64];
            if (show)
                memcpy(before, at(LC_ADDR), 96), memcpy(before + 24, at(G_BUF), 256);
            const uint64_t rng0 = s_rng;
            uint64_t r = 0;
            call(k, &r);
            if (show) {
                const uint64_t rng1 = s_rng;
                printf("call %ld result %016llx\n", c, (unsigned long long)r);
                const uint32_t *now = (const uint32_t *)at(LC_ADDR), *nb = (const uint32_t *)at(G_BUF);
                for (int i = 0; i < 24; i++)
                    printf(" lc%02d %08x -> %08x\n", i, __builtin_bswap32(before[i]), __builtin_bswap32(now[i]));
                for (int i = 0; i < 64; i++)
                    printf(" b%02d %08x -> %08x\n", i, __builtin_bswap32(before[24 + i]), __builtin_bswap32(nb[i]));
                (void)rng0, (void)rng1;
            }
            h = hash_state(h, r, 0);
            hc = hash_state(hc, r, 1);
        }
        snprintf(lines[k], sizeof lines[k], "%s\t%ld\t%016llx\t%016llx", s_names[k], calls, (unsigned long long)hc,
                 (unsigned long long)h);
    }
    ppc_fpenv_leave();

    printf("# matrix vectors: %s, mode %d (%s), %d entries x %ld calls\n",
#if defined(__aarch64__)
           "AArch64",
#elif PPC_TINY_GUARD
           "x86-64 with the tested forms (PPC_TINY_GUARD=1)",
#else
           "x86-64",
#endif
           mode, ppc_mtx_fast ? (mode == 0 ? "fast paths" : mode == 1 ? "both ways, compared" : "old code") : "old code",
           N_ENTRIES, calls);
    int bad = 0;
    if (mode == 1) {
        static const char *const g[] = {PPC_MTX_GROUP_NAMES};
        for (int i = 0; i < PPC_MTX_GROUPS; i++) {
            printf("# check %-18s calls %8llu fast %8llu old %8llu DIFFERING %llu\n", g[i],
                   (unsigned long long)ppc_mtx_check_n[i][0], (unsigned long long)ppc_mtx_check_n[i][1],
                   (unsigned long long)ppc_mtx_check_n[i][2], (unsigned long long)ppc_mtx_check_n[i][3]);
            bad += ppc_mtx_check_n[i][3] != 0;
        }
    }
    if (record) {
        printf("# entry\tcalls\tFNV-1a 64 of every call's result, locked cache block, buffers and stack (NaNs as 7fc00000)\tthe same, NaN bits as they are\n");
        for (int k = 0; k < N_ENTRIES; k++)
            printf("%s\n", lines[k]);
        return bad ? 1 : 0;
    }
    FILE *t = fopen(tsv_path(), "r");
    if (!t) {
        perror(tsv_path());
        return 2;
    }
    char line[256];
    int seen = 0, diff = 0, nan_diff = 0;
    while (fgets(line, sizeof line, t)) {
        if (line[0] == '#' || line[0] == '\n')
            continue;
        line[strcspn(line, "\r\n")] = 0;
        char name[64], canon[24], exact[24];
        long n_calls;
        if (sscanf(line, "%63s %ld %23s %23s", name, &n_calls, canon, exact) != 4) {
            printf("BAD row %s\n", line);
            diff++;
            continue;
        }
        int found = 0;
        for (int k = 0; k < N_ENTRIES; k++) {
            if (strcmp(name, s_names[k]))
                continue;
            found = 1, seen++;
            char mine_c[24], mine_e[24];
            long mine_n;
            sscanf(lines[k], "%*s %ld %23s %23s", &mine_n, mine_c, mine_e);
            if (mine_n != n_calls || strcmp(mine_c, canon)) {
                printf("DIFFERENT %s: here %s, recorded %s\n", name, mine_c, canon);
                diff++;
            } else if (strcmp(mine_e, exact)) {
                printf("%s %s: equal but for a NaN's sign or payload\n", nan_exact ? "DIFFERENT" : "nan-bits", name);
                nan_diff++;
            }
        }
        if (!found) {
            printf("UNKNOWN row %s\n", line);
            diff++;
        }
    }
    fclose(t);
    if (seen != N_ENTRIES) {
        printf("%d of %d entries have no row in %s\n", N_ENTRIES - seen, N_ENTRIES, tsv_path());
        diff++;
    }
    if (nan_exact)
        diff += nan_diff;
    printf("matrix vectors: %d entries checked, %d different; %d equal but for NaN bits (%s)%s\n", seen, diff, nan_diff,
           nan_exact ? "held to x86's NaN bits too" : "NaN bits are the host's: handbook/sim.md",
           bad ? ", and the check mode found DIFFERING calls" : "");
    return diff || bad ? 1 : 0;
}
