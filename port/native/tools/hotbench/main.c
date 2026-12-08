/* hotbench: the race's simulation steps from a frame's memory, timed, in one of the bench's forms (README.md here).
 *
 *   hotbench PREFIX [--steps K] [--reps R] [--count OUT] [--dump OUT] [--cold MB]
 *
 * PREFIX is the native game's dump of the arena before a frame's steps (APP_MOMENT_DUMP_DRAWN=STEP:PREFIX:
 * PREFIX-drawn-live-STEP.ram/.l1/.win/.lc). The arena is opened at one fixed address (HOTBENCH_BIAS, the reserve
 * wrapped: the same in every form, so form b's constant base is this arena's), loaded, and the K steps from it are run
 * R times, the arena put back between repetitions (outside the timing). Each step is sim_race_step on seat 0's demo
 * record (the menu's demo race: every seat a CPU), presentation tasks skipped (sim_presentation_task NULL), as
 * simrun's native body. Printed: each repetition's time, the median and spread; the step's groups (sim_split_ticks:
 * CarCalc, CarUpdate, the CPU drivers, ...); fn_1_15578 (the course collision's ray query, the hottest root of the
 * simulation's samples) inclusive; the count of low-page tests taken and write-gather stores; a hash of main memory,
 * the locked cache and the data window after the K steps (every form must print the same).
 *   --count OUT   instead: the K steps once in a child, single-stepped by ptrace: every executed instruction's address
 *                 and count to OUT (hotcount.py names the functions)
 *   --dump OUT    main memory after the first repetition, to OUT (tools/ramdiff.py compares two forms')
 *   --cold MB     before each step MB MiB of another buffer read and written, outside the timing: the caches as a frame
 *                 of the game leaves them (its drawing and packets: not this step's data)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#define _GNU_SOURCE 1
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <signal.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <stddef.h>

#include "sim_arena.h"
#include "sim_step.h"
#include "sim_image.h"
#include "sim_demo.h"

#define HOTBENCH_BIAS 0x100000000000ull   /* fixed_bias.h's */

/* ---- the arena at one address (sim_os_posix.c's reserve, wrapped) ---- */
void *__wrap_sim_os_reserve_shared(uint64_t size, uint64_t at, uint64_t len)
{
    uint8_t *p = (uint8_t *)mmap((void *)(uintptr_t)HOTBENCH_BIAS, (size_t)size, PROT_NONE,
                                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if ((void *)p == MAP_FAILED || p != (uint8_t *)(uintptr_t)HOTBENCH_BIAS)
        return 0;
    if (mmap(p + at, (size_t)len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != p + at)
        return 0;
    return p;
}

/* ---- what the forms must not differ in: counted ---- */
static uint64_t s_low, s_sink, s_wg, s_q_top, s_q_all, s_q_ticks;
static int s_q_depth;
const void *__real_sim_low_page(const void *p);
void *__real_sim_low_sink(const void *p);
const void *__wrap_sim_low_page(const void *p) { s_low++; return __real_sim_low_page(p); }
void *__wrap_sim_low_sink(const void *p) { s_sink++; return __real_sim_low_sink(p); }
/* the write-gather pipe (gfx_dev.c's in the game): a step that wrote it would differ between forms a and b */
void gfx_wg_put8(uint32_t v) { (void)v; s_wg++; }
void gfx_wg_put16(uint32_t v) { (void)v; s_wg++; }
void gfx_wg_put32(uint32_t v) { (void)v; s_wg++; }
/* the drawing's words sim_rules_picture.c reads (gfx.h; gfx_dev.c in the game): no drawing here, no background race */
__thread int gfx_background, gfx_layer;
/* fn_1_15578 (the collision ray query), inclusive at its outermost call */
typedef int32_t (*q_fn)(void *, void *, void *, void *, uint32_t, void *, int32_t, int32_t, int32_t, void *);
int32_t __real_fn_1_15578(void *a0, void *a1, void *t, void *n, uint32_t fl, void *a5, int32_t a6, int32_t a7, int32_t a8, void *r);
int32_t __wrap_fn_1_15578(void *a0, void *a1, void *t, void *n, uint32_t fl, void *a5, int32_t a6, int32_t a7, int32_t a8, void *r)
{
    s_q_all++;
    if (s_q_depth++) {
        const int32_t v = __real_fn_1_15578(a0, a1, t, n, fl, a5, a6, a7, a8, r);
        s_q_depth--;
        return v;
    }
    s_q_top++;
    const uint64_t t0 = __builtin_ia32_rdtsc();
    const int32_t v = __real_fn_1_15578(a0, a1, t, n, fl, a5, a6, a7, a8, r);
    s_q_ticks += __builtin_ia32_rdtsc() - t0;
    s_q_depth--;
    return v;
}

/* the native program's image addresses (app/app_direct.c, the binds after its race set-up) */
#define IMG_SEAT_ROUTINE 0x81800058u
#define IMG_RANK_REFS 0x81800910u
#define IMG_RACE_OVER 0x81800A40u

static uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static uint64_t fnv(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++)
        h = (h ^ p[i]) * 1099511628211ull;
    return h;
}
static int cmp_u64(const void *x, const void *y)
{
    const uint64_t a = *(const uint64_t *)x, b = *(const uint64_t *)y;
    return a < b ? -1 : a > b;
}
static int load_part(uint8_t *to, const char *prefix, const char *ext, size_t n)
{
    char path[4096];
    snprintf(path, sizeof path, "%s.%s", prefix, ext);
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    const size_t got = fread(to, 1, n, f);
    fclose(f);
    return got == n ? 0 : -1;
}

typedef struct {
    uint32_t guest, size;
    uint8_t *keep;
} part_t;
static part_t s_parts[] = {
    {SIM_ARENA_RAM, SIM_ARENA_RAM_SIZE, 0},
    {SIM_ARENA_WINDOW, SIM_ARENA_WINDOW_SIZE, 0},
    {SIM_ARENA_LC, SIM_ARENA_LC_SIZE, 0},
};
#define N_PARTS (sizeof s_parts / sizeof s_parts[0])
static sim_arena s_arena;

static void restore(void)
{
    for (unsigned i = 0; i < N_PARTS; i++)
        memcpy(s_arena.bias + s_parts[i].guest, s_parts[i].keep, s_parts[i].size);
}
/* --cold MB: before each step, MB MiB of another buffer read and written (outside the timing), so the step finds the
 * caches as a frame of the game leaves them (the drawing, its packets, the mixer: not this step's data) */
static uint8_t *s_cold;
static size_t s_cold_n;
static volatile uint64_t s_cold_sink;
static void evict(void)
{
    uint64_t x = 0;
    for (size_t i = 0; i < s_cold_n; i += 64)
        x += s_cold[i]++;
    s_cold_sink += x;
}
/* the K steps; returns their own time (ns), the evictions left out */
static uint64_t run_steps(unsigned k)
{
    uint64_t t = 0;
    for (unsigned i = 0; i < k; i++) {
        sim_inputs in = {.step = sim_step_word(&s_arena), .seats = 1u << SIM_DEMO_SEAT};
        sim_demo_record(in.record[SIM_DEMO_SEAT]);
        if (s_cold)
            evict();
        const uint64_t t0 = now_ns();
        sim_step_with(&in, sim_race_step, 0);
        t += now_ns() - t0;
    }
    return t;
}
__attribute__((noinline)) void hotbench_count_end(void) { __asm__ volatile("" ::: "memory"); }

/* --count: the K steps single-stepped; an open-addressing table of instruction addresses */
static int count_steps(unsigned k, const char *out)
{
    restore();
    fflush(0);
    const pid_t pid = fork();
    if (pid == 0) {
        ptrace(PTRACE_TRACEME, 0, 0, 0);
        raise(SIGSTOP);
        run_steps(k);
        hotbench_count_end();
        _exit(0);
    }
    int st;
    if (waitpid(pid, &st, 0) != pid || !WIFSTOPPED(st))
        return fprintf(stderr, "hotbench: the child did not stop\n"), 1;
    const size_t cap = 1u << 24;
    uint64_t *key = calloc(cap, 8), *val = calloc(cap, 8);
    const uint64_t end = (uint64_t)(uintptr_t)&hotbench_count_end;
    uint64_t n = 0;
    const uint64_t t0 = now_ns();
    for (;;) {
        if (ptrace(PTRACE_SINGLESTEP, pid, 0, 0) != 0)
            return perror("hotbench: PTRACE_SINGLESTEP"), 1;
        if (waitpid(pid, &st, 0) != pid || !WIFSTOPPED(st))
            return fprintf(stderr, "hotbench: the child left (status %x) after %llu instructions\n", st, (unsigned long long)n), 1;
        const uint64_t rip = (uint64_t)ptrace(PTRACE_PEEKUSER, pid, offsetof(struct user_regs_struct, rip), 0);
        if (rip == end)
            break;
        size_t h = (size_t)((rip * 0x9E3779B97F4A7C15ull) >> 40) & (cap - 1);
        while (key[h] && key[h] != rip)
            h = (h + 1) & (cap - 1);
        key[h] = rip, val[h]++, n++;
    }
    kill(pid, SIGKILL);
    waitpid(pid, &st, 0);
    FILE *f = fopen(out, "w");
    if (!f)
        return fprintf(stderr, "hotbench: cannot write %s\n", out), 1;
    fprintf(f, "# hotbench --count: %u steps, %llu instructions, %.1f s\n", k, (unsigned long long)n, (now_ns() - t0) * 1e-9);
    for (size_t i = 0; i < cap; i++)
        if (key[i])
            fprintf(f, "%llx %llu\n", (unsigned long long)key[i], (unsigned long long)val[i]);
    fclose(f);
    fprintf(stderr, "hotbench: %llu instructions in %u steps (%s)\n", (unsigned long long)n, k, out);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: hotbench PREFIX [--steps K] [--reps R] [--count OUT] [--dump OUT] [--cold MB]\n");
        return 2;
    }
    const char *prefix = argv[1], *count = 0, *dump = 0;
    unsigned k = 10, reps = 30;
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--steps")) k = (unsigned)atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--reps")) reps = (unsigned)atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--count")) count = argv[i + 1];
        else if (!strcmp(argv[i], "--dump")) dump = argv[i + 1];
        else if (!strcmp(argv[i], "--cold")) s_cold_n = (size_t)atoi(argv[i + 1]) << 20;
        else return fprintf(stderr, "hotbench: unknown %s\n", argv[i]), 2;
    }
    if (sim_arena_open(&s_arena) != 0 || s_arena.bias != (uint8_t *)(uintptr_t)HOTBENCH_BIAS)
        return fprintf(stderr, "hotbench: the arena is not at %llx\n", HOTBENCH_BIAS), 1;
    if (sim_arena_load_snapshot(&s_arena, prefix) != 0)
        return 1;
    /* the whole locked-cache window (the dump's .lc; .l1 is its first 16 KiB) when the dump has it */
    if (load_part(s_arena.bias + SIM_ARENA_LC, prefix, "lc", SIM_ARENA_LC_SIZE) != 0)
        fprintf(stderr, "hotbench: no %s.lc: the locked cache's first 16 KiB only\n", prefix);
    if (sim_init(&s_arena) != 0)
        return 1;
    sim_image_bind("seat_routine", IMG_SEAT_ROUTINE);
    sim_image_bind("rank_refs", IMG_RANK_REFS);
    sim_image_bind("race_over", IMG_RACE_OVER);
    sim_image_bind("demo_rule", SIM_DEMO_RULE_GUEST);
    sim_image_bind("demo_rules", SIM_DEMO_RULES_GUEST);
    for (unsigned i = 0; i < N_PARTS; i++) {
        s_parts[i].keep = malloc(s_parts[i].size);
        memcpy(s_parts[i].keep, s_arena.bias + s_parts[i].guest, s_parts[i].size);
    }
    const uint32_t step0 = sim_step_word(&s_arena);
    if (s_cold_n)
        s_cold = calloc(1, s_cold_n);
    if (count)
        return count_steps(k, count);
    uint64_t *ns = calloc(reps, 8), ticks[SIM_SPLIT_N] = {0}, h0 = 0;
    int same = 1;
    sim_split_live = 1;
    const uint64_t c0 = __builtin_ia32_rdtsc(), w0 = now_ns();
    uint64_t tsc_steps = 0;
    for (unsigned r = 0; r < reps; r++) {
        restore();
        memset(sim_split_ticks, 0, sizeof sim_split_ticks);
        const uint64_t k0 = __builtin_ia32_rdtsc();
        ns[r] = run_steps(k);
        tsc_steps += __builtin_ia32_rdtsc() - k0;
        for (unsigned g = 0; g < SIM_SPLIT_N; g++)
            ticks[g] += sim_split_ticks[g];
        const uint64_t h = fnv(s_arena.bias + SIM_ARENA_RAM, SIM_ARENA_RAM_SIZE) ^
                           fnv(s_arena.bias + SIM_ARENA_LC, 0x4000) * 3 ^ fnv(s_arena.bias + SIM_ARENA_WINDOW, SIM_ARENA_WINDOW_SIZE) * 7;
        if (r == 0) {
            h0 = h;
            if (dump) {
                FILE *f = fopen(dump, "wb");
                if (!f || fwrite(s_arena.bias + SIM_ARENA_RAM, 1, SIM_ARENA_RAM_SIZE, f) != SIM_ARENA_RAM_SIZE)
                    fprintf(stderr, "hotbench: cannot write %s\n", dump);
                if (f)
                    fclose(f);
            }
        } else if (h != h0)
            same = 0;
    }
    const double tpn = (double)(__builtin_ia32_rdtsc() - c0) / (double)(now_ns() - w0);   /* ticks a ns */
    uint64_t *srt = calloc(reps, 8);
    memcpy(srt, ns, reps * 8);
    qsort(srt, reps, 8, cmp_u64);
    const double per = 1e-3 / k;   /* ns for K steps -> us a step */
    printf("hotbench: steps %u..%u (%u a repetition), %u repetitions\n", step0, step0 + k - 1, k, reps);
    printf("us a step: median %.1f, min %.1f, p10 %.1f, p90 %.1f, max %.1f\n", srt[reps / 2] * per, srt[0] * per,
           srt[reps / 10] * per, srt[reps - 1 - reps / 10] * per, srt[reps - 1] * per);
    static const char *gn[SIM_SPLIT_N] = {"AI", "CarCalc", "CarUpdate", "PhysObj", "course", "replay", "other", "present", "walk", "checksum"};
    printf("groups (us a step, mean): ");
    for (unsigned g = 0; g < SIM_SPLIT_N; g++)
        printf("%s %.1f%s", gn[g], ticks[g] / tpn * 1e-3 / k / reps, g + 1 < SIM_SPLIT_N ? ", " : "\n");
    printf("fn_1_15578: %.1f us a step (mean, inclusive), %.1f outer calls a step, %.1f calls a step\n",
           s_q_ticks / tpn * 1e-3 / k / reps, (double)s_q_top / k / reps, (double)s_q_all / k / reps);
    if (!s_cold)
        printf("steps whole (tsc): %.1f us a step (mean)\n", tsc_steps / tpn * 1e-3 / k / reps);
    else
        printf("cold: %zu MiB read and written before each step (outside the times above)\n", s_cold_n >> 20);
    printf("low-page tests taken %llu, low sink %llu, write-gather stores %llu (all repetitions)\n", (unsigned long long)s_low,
           (unsigned long long)s_sink, (unsigned long long)s_wg);
    extern void hotbench_host_report(void);
    hotbench_host_report();
    /* (ppc_mem.c: the pipe's audit, PORTABLE_PIPE_AUDIT: a plain store from data that met the pipe; 0 in every other form) */
    extern const void *gfx_wg_audit_at[32];
    extern uint64_t gfx_wg_audit_n[32];
    for (unsigned i = 0; i < 32 && gfx_wg_audit_at[i]; i++)
        printf("pipe audit: a plain store from data met the pipe at %p, %llu times\n", gfx_wg_audit_at[i],
               (unsigned long long)gfx_wg_audit_n[i]);
    printf("memory after the steps: %016llx (%s)\n", (unsigned long long)h0, same ? "every repetition the same" : "REPETITIONS DIFFER");
    return same ? 0 : 3;
}
