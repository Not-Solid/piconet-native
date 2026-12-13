/* simrun: the native side of the side-by-side comparison (port/native/tools/README.md).
 *
 *   simrun --snapshot PREFIX --rows ROWS --to M --trace OUT [--body native|reference] [--ref REF]
 *          [--break STEP:SEAT:OFFSET:XOR] [--symbols BUNDLE/symbols.json] [--time 1]
 *
 * Loads the arena from the recomp's dump taken before step N (the core's debug.dump: PREFIX.ram/.l1/.win), checks
 * that the arena's checksum is the one the recomp kept for step N - 1, then runs steps N .. M - 1 through sim_step
 * on the replay's inputs (ROWS, replay_rows.py) and writes what the core's debug.trace and debug.traceStates write
 * for the recomp: OUT (a line a step: step,kind,checksum,race clock) and OUT.states (the machines' blocks and
 * progress records after each step). simcompare.py compares the two.
 *
 *   --body native     the native race step (sim_race_step): the library's own
 *   --symbols FILE    the image's routine addresses of the bundle the snapshot was made with (its symbols.json): the
 *                     routines the arena holds pointers to (the seat routine, the race-over test, the references) are
 *                     bound to their C (sim_image.h). Needed by the native body
 *   --time 1          measure instead of trace: no trace is written (OUT is not opened); each step's wall time
 *                     (CLOCK_MONOTONIC around sim_step_with: input ring, stack switch, the body) is kept and summarised,
 *                     and, in a library built with SIM_TASK_TIMERS, each task's time stamp counter ticks (sim_step.h)
 *   --rollback N      a rollback every N steps, natively: before each window of N steps the arena's main memory and
 *                     locked cache are kept; the window runs (its lines go to OUT as usual), the kept arena is put
 *                     back and the window runs again as one frame of N steps (the first N - 1 extra steps, the image's
 *                     re-simulation: sim_inputs.extra), its lines and states written to OUT.rb. The data window is the
 *                     host's channel (control block, checksum ring, input ring): left as the host left it, as the
 *                     recomp's rollback leaves it. simcompare.py REF OUT.rb is the rollback's verdict
 *   --dump RAM        main memory (24 MiB, the arena's console byte order) after the last step, into the file RAM: with
 *                     --to N+1 from a dump before step N it is the recomp's -after- file's twin (ramdiff.py compares them,
 *                     every byte, not only the machine blocks the trace holds)
 *   --watch STEP:SEAT:OFFSET[:LEN]  (hex offset and length) log every store into that part of a machine block during
 *                     (or STEP:@GUEST[:LEN], a guest address)
 *                     step STEP, with the host instruction that made it (x86-64 Linux; addr2line names the function)
 *   --pad N           N more steps after the rows' last, every seat of the mask given the all-zero record (the core's
 *                     NEUTRAL, spectate.cpp: what a watching game feeds when it has no row): a race run on past the end
 *                     of its recording (the CPUs finishing, the results), with no recomp reference for those steps
 *   --flow 1          a line on stderr after each step where the race's flow words change: the phase (G+0x2A) and the
 *                     phase to come (R+0x14B8), the rule word R+0, .bss 0x25BA0 (the leave started), the results'
 *                     menu words (.bss 0x26B14, 0x25BEA, 0x25BEC), the image's race end words (END_OFFICIAL, END_ASKED,
 *                     END_OVER), how many machines have finished (block +0 0x10000) or are broken down (0x80), and the
 *                     race clock: where a race run on past its recording goes
 *   --mode REPLAY     the host's mode engine (simmode.cpp: port/core's mode.cpp over the arena, the package of REPLAY's
 *                     match, with the bundle of --symbols), for a race with a game mode: the image's host call
 *                     HOST_MODE (sim_host_mode)
 *   --demo 1          the menu's demo race (sim_demo.h) from a laps race's snapshot: the snapshot made into the game's
 *                     free run (laps 0, race type 3: rule 0x04008050), seat 0's record "the AI drives" every step,
 *                     sim_demo_check after every step (the run stops where it fails), a "demo:" log of seat 0's laps,
 *                     every machine destroyed, restored or retired, and a line of the whole field every 3600 steps
 *   --states-every N  the machines' states (OUT.states) after every N-th step only (and the snapshot's): a long run
 *   --body reference  a stand-in body for proving the tool: it writes the recomp's machine state of the step
 *                     (REF.states) and its race clock (REF) into the arena where the step would leave them. With --break it then changes
 *                     the bits XOR of the 32-bit word at OFFSET of SEAT's state (block 0..0x61F, progress record
 *                     0x620..0x81B) after step STEP: the deliberately broken native step
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#define _GNU_SOURCE 1 /* REG_RIP for --watch */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "host_cpu.h"   /* host_ticks (L-ARM.5) */
#include "sim_arena.h"
#include "sim_facts.h"
#include "sim_state.h"
#include "sim_step.h"
#include "sim_image.h"
#include "sim_demo.h"

/* simmode.cpp */
int simmode_load(const char *replay, const char *bundle);
unsigned long simmode_calls(void);

/* --watch STEP:SEAT:OFFSET:LEN, a debugging aid: during step STEP every store into seat SEAT's machine block bytes
 * OFFSET..OFFSET+LEN is logged with the host instruction that made it (addr2line -e simrun ADDR names the generated
 * function and line). The page is made read-only; a store faults, is logged, the page opened for that one instruction
 * (the trap flag) and closed again. x86-64 Linux only. */
#if defined(__x86_64__) && defined(__linux__)
#include <signal.h>
#include <sys/mman.h>
#include <ucontext.h>
static uint8_t *watch_lo, *watch_hi, *watch_page;
static uint32_t watch_hits;
static void watch_close(void) { mprotect(watch_page, 4096, PROT_READ); }
static void on_watch_fault(int sig, siginfo_t *si, void *uc_)
{
    ucontext_t *uc = uc_;
    uint8_t *a = si->si_addr;
    if (!watch_page || a < watch_page || a >= watch_page + 4096) {
        signal(sig, SIG_DFL);
        return;
    }
    if (a >= watch_lo && a < watch_hi && watch_hits++ < 200) {
        char b[160];
        int n = snprintf(b, sizeof b, "watch: store at +0x%03X by %#lx (watch_close%+ld)\n",
                         (unsigned)(a - watch_lo) + 0, (unsigned long)uc->uc_mcontext.gregs[REG_RIP],
                         (long)(uc->uc_mcontext.gregs[REG_RIP] - (uintptr_t)&watch_close));
        fwrite(b, 1, (size_t)n, stderr);
    }
    mprotect(watch_page, 4096, PROT_READ | PROT_WRITE);
    uc->uc_mcontext.gregs[REG_EFL] |= 0x100;
}
static void on_watch_trap(int sig, siginfo_t *si, void *uc_)
{
    (void)sig, (void)si;
    ((ucontext_t *)uc_)->uc_mcontext.gregs[REG_EFL] &= ~0x100;
    watch_close();
}
static void watch_arm(uint8_t *lo, uint32_t len)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_flags = SA_SIGINFO;
    sa.sa_sigaction = on_watch_fault;
    sigaction(SIGSEGV, &sa, 0);
    sa.sa_sigaction = on_watch_trap;
    sigaction(SIGTRAP, &sa, 0);
    watch_lo = lo, watch_hi = lo + len;
    watch_page = (uint8_t *)((uintptr_t)lo & ~(uintptr_t)4095);
    watch_close();
}
static void watch_disarm(void)
{
    if (watch_page)
        mprotect(watch_page, 4096, PROT_READ | PROT_WRITE);
    watch_page = 0;
}
#endif

/* symbols.json: one flat object of "name": "8180ABCD" pairs (the image's build.py writes it so) */
static int bind_symbols(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "simrun: cannot read %s\n", path);
        return -1;
    }
    char name[128], hex[32];
    int c, bound = 0;
    while ((c = fgetc(f)) != EOF) {
        if (c != '"')
            continue;
        if (fscanf(f, "%127[^\"]\": \"%31[0-9A-Fa-f]\"", name, hex) == 2)
            bound += sim_image_bind(name, (uint32_t)strtoul(hex, 0, 16));
    }
    fclose(f);
    fprintf(stderr, "simrun: %d of the image's routines bound from %s\n", bound, path);
    return 0;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

/* ---- the replay's rows (replay_rows.py): "FZRW", first step, steps, seat mask, then a row of 6-byte records of
 * the mask's seats, in seat order, per step ---- */
typedef struct {
    uint32_t first, steps, mask, width;
    uint8_t *rows;
} rows_t;

static int read_rows(const char *path, rows_t *r)
{
    FILE *f = fopen(path, "rb");
    uint8_t h[16];
    if (!f || fread(h, 1, 16, f) != 16 || memcmp(h, "FZRW", 4) != 0) {
        fprintf(stderr, "simrun: %s is not a rows file (replay_rows.py)\n", path);
        return -1;
    }
    r->first = be32(h + 4), r->steps = be32(h + 8), r->mask = be32(h + 12);
    r->width = (uint32_t)__builtin_popcount(r->mask) * SIM_RECORD;
    r->rows = malloc((size_t)r->steps * r->width);
    if (fread(r->rows, r->width, r->steps, f) != r->steps) {
        fprintf(stderr, "simrun: %s is cut short\n", path);
        return -1;
    }
    fclose(f);
    return 0;
}

/* ---- the recomp's states file (the core's Trace: "FZST", step, kind, size, the bytes) ---- */
typedef struct {
    uint32_t step, size;
    uint8_t *bytes;
} state_rec;
typedef struct {
    state_rec *r;
    uint32_t n;
} states_t;

static int read_states(const char *path, states_t *s)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "simrun: cannot read %s\n", path);
        return -1;
    }
    uint32_t cap = 0;
    s->r = 0, s->n = 0;
    uint8_t h[16];
    while (fread(h, 1, 16, f) == 16) {
        if (memcmp(h, "FZST", 4) != 0) {
            fprintf(stderr, "simrun: %s: a record without its mark after %u records\n", path, s->n);
            return -1;
        }
        if (s->n == cap)
            s->r = realloc(s->r, (cap = cap ? cap * 2 : 1024) * sizeof *s->r);
        state_rec *x = &s->r[s->n++];
        x->step = be32(h + 4), x->size = be32(h + 12);
        x->bytes = malloc(x->size ? x->size : 1);
        if (fread(x->bytes, 1, x->size, f) != x->size) {
            fprintf(stderr, "simrun: %s is cut short\n", path);
            return -1;
        }
    }
    fclose(f);
    return 0;
}

static const state_rec *state_of(const states_t *s, uint32_t step)
{
    for (uint32_t i = 0; i < s->n; i++)  /* the first record of a step: a re-run of it is the same state */
        if (s->r[i].step == step)
            return &s->r[i];
    return 0;
}

/* ---- the reference body and its break ---- */
typedef struct {
    const states_t *ref;
    uint32_t *clock;      /* the race clock after each step, by step (REF's lines) */
    uint32_t clock_steps;
    uint32_t break_step, break_seat, break_offset, break_xor;
    int breaking;
} ref_ctx;

static void reference_body(sim_arena *a, uint32_t step, void *p)
{
    ref_ctx *c = p;
    const state_rec *s = state_of(c->ref, step);
    if (!s) {
        fprintf(stderr, "simrun: the reference states have no step %u (debug.traceStates must cover the range)\n", step);
        exit(3);
    }
    const uint32_t machines = sim_machines(a), count = sim_machine_count(a);
    if (s->size != count * SIM_SEAT_STATE) {
        fprintf(stderr, "simrun: step %u: the reference holds %u bytes, the arena's race %u machines\n", step, s->size, count);
        exit(3);
    }
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *src = s->bytes + i * SIM_SEAT_STATE;
        const uint32_t block = machines + i * SIM_MACHINE_SIZE;
        memcpy(sim_at(a, block), src, SIM_MACHINE_SIZE);
        const uint32_t progress = sim_r32(a, block + SIM_MACHINE_PROGRESS);
        if (progress)
            memcpy(sim_at(a, progress), src + SIM_MACHINE_SIZE, SIM_PROGRESS_SIZE);
    }
    const uint32_t module = sim_r32(a, SIM_MODULE_LIST);
    if (step >= c->clock_steps || c->clock[step] == 0xFFFFFFFFu) {
        fprintf(stderr, "simrun: the reference trace has no line for step %u\n", step);
        exit(3);
    }
    sim_w32(a, module + SIM_RACE_CLOCK, c->clock[step]);
    if (c->breaking && step == c->break_step) {
        const uint32_t block = machines + c->break_seat * SIM_MACHINE_SIZE;
        const uint32_t at = c->break_offset < SIM_MACHINE_SIZE ? block + c->break_offset
                                                               : sim_r32(a, block + SIM_MACHINE_PROGRESS) + c->break_offset - SIM_MACHINE_SIZE;
        sim_w32(a, at, sim_r32(a, at) ^ c->break_xor);
        fprintf(stderr, "simrun: BROKEN on purpose: step %u, seat %u, offset 0x%X, bits 0x%08X\n", step, c->break_seat,
                c->break_offset, c->break_xor);
    }
}

static void native_body(sim_arena *a, uint32_t step, void *p) { sim_race_step(a, step, p); }

static uint32_t s_states_every = 1;   /* --states-every N: the machines' states after every N-th step only */
static void trace_step(FILE *t, FILE *st, sim_arena *a, uint32_t step, char kind, uint8_t *buf)
{
    const uint32_t module = sim_r32(a, SIM_MODULE_LIST);
    fprintf(t, "%u,%c,%08x,%u\n", step, kind, sim_checksum(a), module ? sim_r32(a, module + SIM_RACE_CLOCK) : 0);
    if (st && (kind == 'S' || step % s_states_every == 0)) {
        const uint32_t n = sim_machine_state(a, buf);
        uint8_t h[16];
        memcpy(h, "FZST", 4);
        put32(h + 4, step), put32(h + 8, (uint32_t)kind), put32(h + 12, n);
        fwrite(h, 1, 16, st);
        fwrite(buf, 1, n, st);
    }
    fflush(t);  /* a step that stops the sim leaves the steps before it in the trace */
}

static uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static int cmp_u64(const void *x, const void *y)
{
    const uint64_t a = *(const uint64_t *)x, b = *(const uint64_t *)y;
    return a < b ? -1 : a > b;
}

/* The host's race end words before a step (port/core frame.cpp, LockstepFrame: OfficialSteps(step + 1) and
 * TakeTheEndsQuestion): every row simrun runs is official, as in the core's playback, so every step below the one about
 * to run is final and the image's race-over test (sim_seat.c sim_img_race_over) may say "over" as soon as every machine
 * has finished or is out. Without it the arena keeps the value the dump was taken with (the step after the dump's),
 * the test asks (END_ASKED) on every frame after the race's end and the race never leaves the race phase. */
static void host_official(sim_arena *a, uint32_t step)
{
    sim_w32(a, SIM_IMG_END_OFFICIAL, step + 1);
    sim_w32(a, SIM_IMG_END_ASKED, 0);
}

/* --time: the steps run back to back with nothing between them but the next step's inputs */
static int time_steps(sim_arena *a, const rows_t *rows, uint32_t from, uint32_t to, sim_step_body b, void *ctx)
{
    const uint32_t n = to - from;
    uint64_t *ns = malloc(n * sizeof *ns), *tk = malloc(n * sizeof *tk);
    const uint64_t tsc0 = host_ticks(), t0 = now_ns();
    for (uint32_t step = from; step < to; step++) {
        sim_inputs in = {.step = step, .seats = rows->mask};
        const uint8_t *row = rows->rows + (size_t)(step - rows->first) * rows->width;
        for (uint32_t seat = 0, k = 0; seat < 30; seat++)
            if (rows->mask >> seat & 1)
                memcpy(in.record[seat], row + SIM_RECORD * k++, SIM_RECORD);
        host_official(a, step);
        const uint64_t s0 = now_ns(), k0 = host_ticks();
        sim_step_with(&in, b, ctx);
        tk[step - from] = host_ticks() - k0;
        ns[step - from] = now_ns() - s0;
    }
    const uint64_t t1 = now_ns(), tsc1 = host_ticks();
    const double ghz = (double)(tsc1 - tsc0) / (double)(t1 - t0);  /* time stamp counter ticks a nanosecond */
    uint64_t sum = 0;
    for (uint32_t i = 0; i < n; i++)
        sum += ns[i];
    uint64_t tsum = 0;
    for (uint32_t i = 0; i < n; i++)
        tsum += tk[i];
    qsort(ns, n, sizeof *ns, cmp_u64);
    qsort(tk, n, sizeof *tk, cmp_u64);
    printf("simrun: %u steps (%u..%u), wall %.3f ms; a step: mean %.2f us, median %.2f us, p90 %.2f us, p99 %.2f us, "
           "min %.2f us, max %.2f us (time stamp counter %.3f GHz)\n",
           n, from, to - 1, (t1 - t0) / 1e6, sum / 1e3 / n, ns[n / 2] / 1e3, ns[n * 9 / 10] / 1e3, ns[n * 99 / 100] / 1e3,
           ns[0] / 1e3, ns[n - 1] / 1e3, ghz);
    printf("simrun: a step in time stamp counter ticks: mean %llu, median %llu, p90 %llu\n", (unsigned long long)(tsum / n),
           (unsigned long long)tk[n / 2], (unsigned long long)tk[n * 9 / 10]);
    for (unsigned i = 0;; i++) {
        const char *name = 0;
        uint64_t calls = 0;
        const uint64_t ticks = sim_frame_task_time(i, &name, &calls);
        if (!name)
            break;
        if (calls)
            printf("simrun:   task %-24s %7llu calls, %8.3f us a call, %8.2f us a step\n", name, (unsigned long long)calls,
                   ticks / ghz / 1e3 / calls, ticks / ghz / 1e3 / n);
    }
    free(ns);
    free(tk);
    return 0;
}

/* --flow: the race's flow words after a step, printed when they change (the clock alone does not print) */
static void flow_line(sim_arena *a, uint32_t step)
{
    static uint32_t last[12];
    static int have;
    const uint32_t m0 = sim_machines(a), n = sim_machine_count(a);
    uint32_t fin = 0, broken = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t f = sim_r32(a, m0 + i * SIM_MACHINE_SIZE);
        fin += (f & 0x10000u) != 0;
        broken += (f & 0x10000u) == 0 && (f & 0x80u) != 0;
    }
    const uint32_t r = SIM_MAIN_REL + SIM_REL_BSS + 0x3C30u;
    uint32_t v[12] = {sim_r16(a, r - 6), sim_r16(a, r + 0x14B8), sim_r32(a, r), sim_r32(a, r - 0x3C30 + 0x25BA0),
                      sim_r32(a, r - 0x3C30 + 0x26B14), sim_r16(a, r - 0x3C30 + 0x25BEA), sim_r32(a, r - 0x3C30 + 0x25BEC),
                      sim_r32(a, SIM_IMG_END_OFFICIAL), sim_r32(a, SIM_IMG_END_ASKED), sim_r32(a, SIM_IMG_END_OVER), fin,
                      broken};
    v[7] = v[7] != step + 1;   /* END_OFFICIAL: printed as whether it is other than the host's step + 1 */
    if (have && !memcmp(v, last, sizeof v))
        return;
    have = 1;
    memcpy(last, v, sizeof v);
    fprintf(stderr, "flow: step %u: phase %04X next %04X rule %08X 25BA0 %u 26B14 %u 25BEA %u 25BEC %08X; end: official %s, "
                    "asked %u, over %u; %u finished, %u broken down of %u; clock %u\n",
            step, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7] ? "not step + 1" : "step + 1", v[8], v[9], fin, broken, n,
            sim_r32(a, r + 0x1474));
}


/* --demo 1: the menu's demo race (sim_demo.h) from a laps race's snapshot. The snapshot is made into the free run the
 * race block's laps 0 sets up: the block's demo words (sim_demo_race_block), and the race's own words as the set-up
 * would have left them for race type 3 (fn_1_3ED8C: R+4 laps 0; fn_1_3EF8C: .data 0x5B7C = 3, copied to R+5;
 * fn_1_36330 0x3683C: the rule word |= 0x04008050). Nothing else of the set-up depends on the laps or the type for a
 * race already under way (README.md, "The demo race"). Then seat 0's record is "the AI drives" every step, and after
 * every step sim_demo_check must hold; the run stops at the first step where it does not. The log (stderr, "demo:")
 * has each of seat 0's laps, each machine off the course (flag 0x800 rising) or destroyed (0x40000000 rising), each
 * restore (M+0x214 from 0, and its end, back on the course) and each retirement (0x08000000 rising), and every 3600 steps a line of the whole field. */
#define DEMO_RESTORE 0x214u          /* M+0x214 (u16): the Restore's countdown, 180 at its start (fn_1_24A4C), out at 20 */
#define DEMO_DESTROYED 0x40000000u   /* M+0 0x40000000 destroyed (an explosion: fn_1_25004) */
typedef struct {
    uint32_t flags[30], restore[30];
    int32_t laps[30];
    uint32_t destroyed[30], offcourse[30], restored[30], retired[30];
    uint32_t pos[30][3];
    uint32_t seat0_lap_step, seat0_best;
    int have;
} demo_t;
static demo_t s_demo;

static void demo_free_run(sim_arena *a)
{
    (void)a;
    sim_demo_race_block();
    sim_s32(SIM_RULE, sim_g32(SIM_RULE) | SIM_DEMO_RULES);
    sim_s8(SIM_R + 4u, 0);
    sim_s8(SIM_RACE_TYPE, 3);
    sim_s8(SIM_DATA(0x5B7C), 3);
    fprintf(stderr, "demo: the snapshot made a free run: R+4 laps 0, R+5 race type 3, .data 0x5B7C 3, rule word %08X; "
                    "race block laps %u, type %u, Restore %u, flow %u; seat 0 driven by its CPU driver\n",
            sim_g32(SIM_RULE), sim_img_race(SIM_IMG_RACE_LAPS), sim_img_race(SIM_IMG_RACE_TYPE),
            sim_img_race(SIM_IMG_RACE_RESTORE), sim_img_race(SIM_IMG_RACE_FLOW));
}

static int32_t demo_laps(uint32_t m) { return (int32_t)sim_g32(sim_g32(m + SIM_IMG_MACHINE_PROGRESS) + SIM_IMG_PROGRESS_LAPS); }

/* returns 1 when the demo's check fails (the run stops) */
static int demo_after(uint32_t step)
{
    demo_t *d = &s_demo;
    const uint32_t n = sim_img_machine_n(), clock = sim_g32(SIM_CLOCK);
    for (uint32_t i = 0; i < n && i < 30; i++) {
        const uint32_t m = sim_img_machine(i);
        const uint32_t f = sim_g32(m), r = sim_g16(m + DEMO_RESTORE);
        const int32_t laps = demo_laps(m);
        const int32_t seat = sim_img_seat_of(m);
        if (d->have) {
            if ((f & SIM_IMG_MACHINE_FLAG_OUT) && !(d->flags[i] & SIM_IMG_MACHINE_FLAG_OUT)) {
                d->offcourse[i]++;
                fprintf(stderr, "demo: step %u: seat %d off the course (flag 0x800; flags %08X, lap %d)\n", step, seat, f, laps);
            }
            if ((f & DEMO_DESTROYED) && !(d->flags[i] & DEMO_DESTROYED)) {
                d->destroyed[i]++;
                fprintf(stderr, "demo: step %u: seat %d destroyed (flag 0x40000000; flags %08X, lap %d)\n", step, seat, f, laps);
            }
            if (r != 0 && d->restore[i] == 0) {
                d->restored[i]++;
                fprintf(stderr, "demo: step %u: seat %d restore starts (M+0x214 %u; flags %08X)\n", step, seat, r, f);
            }
            if (r == 0 && d->restore[i] != 0)
                fprintf(stderr, "demo: step %u: seat %d restore done (flags %08X, energy %.1f)\n", step, seat, f,
                        (double)sim_gf(m + SIM_IMG_MACHINE_ENERGY));
            if ((f & SIM_IMG_MACHINE_FLAG_RETIRED) && !(d->flags[i] & SIM_IMG_MACHINE_FLAG_RETIRED)) {
                d->retired[i]++;
                fprintf(stderr, "demo: step %u: seat %d retired (0x08000000; flags %08X)\n", step, seat, f);
            }
            if (laps < d->laps[i] && seat != 0)
                fprintf(stderr, "demo: step %u: seat %d laps %d -> %d\n", step, seat, d->laps[i], laps);
            if (seat == 0 && laps != d->laps[i]) {
                const uint32_t p = sim_g32(m + SIM_IMG_MACHINE_PROGRESS);
                fprintf(stderr, "demo: step %u: seat 0 laps %d -> %d (clock %u; %u steps since its last lap; race time "
                                "%u'%02u\"%03u, best lap %u'%02u\"%03u)\n",
                        step, d->laps[i], laps, clock, d->seat0_lap_step ? step - d->seat0_lap_step : 0,
                        sim_g8(p + SIM_IMG_PROGRESS_LAP_SUM + 8), sim_g8(p + SIM_IMG_PROGRESS_LAP_SUM + 9),
                        sim_g16(p + SIM_IMG_PROGRESS_LAP_SUM + 10), sim_g8(p + SIM_IMG_PROGRESS_BEST_LAP + 8),
                        sim_g8(p + SIM_IMG_PROGRESS_BEST_LAP + 9), sim_g16(p + SIM_IMG_PROGRESS_BEST_LAP + 10));
                d->seat0_lap_step = step;
            }
        }
        d->flags[i] = f, d->restore[i] = r, d->laps[i] = laps;
    }
    if (d->have && step % 3600u == 0) {
        int32_t lo = 1 << 30, hi = -(1 << 30);
        uint32_t moved = 0, broken = 0, out = 0, restoring = 0, destroyed = 0, offcourse = 0, restored = 0, retired = 0;
        for (uint32_t i = 0; i < n && i < 30; i++) {
            const uint32_t m = sim_img_machine(i);
            lo = d->laps[i] < lo ? d->laps[i] : lo;
            hi = d->laps[i] > hi ? d->laps[i] : hi;
            uint32_t pos[3] = {sim_g32(m + 0x7C), sim_g32(m + 0x80), sim_g32(m + 0x84)};
            moved += memcmp(pos, d->pos[i], sizeof pos) != 0;
            memcpy(d->pos[i], pos, sizeof pos);
            broken += (d->flags[i] & SIM_IMG_MACHINE_FLAG_BROKEN_DOWN) != 0;
            out += (d->flags[i] & SIM_IMG_MACHINE_FLAG_OUT) != 0;
            restoring += d->restore[i] != 0;
            destroyed += d->destroyed[i], offcourse += d->offcourse[i], restored += d->restored[i], retired += d->retired[i];
        }
        fprintf(stderr, "demo: step %u: clock %u, rule %08X; seat 0 laps %d, field laps %d..%d; moved since the last line "
                        "%u of %u; now broken down %u, off the course %u, restoring %u; so far off the course %u, destroyed "
                        "%u, restores %u, retired %u\n",
                step, clock, sim_g32(SIM_RULE), d->laps[0], lo, hi, moved, n, broken, out, restoring, offcourse, destroyed,
                restored, retired);
    }
    d->have = 1;
    const char *why = sim_demo_check();
    if (why) {
        fprintf(stderr, "demo: step %u: the demo race's check fails: %s\n", step, why);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *snapshot = 0, *rows_path = 0, *trace = 0, *body = "native", *ref_path = 0, *brk = 0, *symbols = 0, *dump = 0, *watch = 0, *mode = 0;
    uint32_t to = 0, rollback = 0, pad = 0;
    int timing = 0, flow = 0, demo = 0, demo_failed = 0;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--snapshot")) snapshot = argv[i + 1];
        else if (!strcmp(argv[i], "--rows")) rows_path = argv[i + 1];
        else if (!strcmp(argv[i], "--to")) to = (uint32_t)strtoul(argv[i + 1], 0, 10);
        else if (!strcmp(argv[i], "--trace")) trace = argv[i + 1];
        else if (!strcmp(argv[i], "--body")) body = argv[i + 1];
        else if (!strcmp(argv[i], "--ref")) ref_path = argv[i + 1];
        else if (!strcmp(argv[i], "--break")) brk = argv[i + 1];
        else if (!strcmp(argv[i], "--symbols")) symbols = argv[i + 1];
        else if (!strcmp(argv[i], "--time")) timing = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--rollback")) rollback = (uint32_t)strtoul(argv[i + 1], 0, 10);
        else if (!strcmp(argv[i], "--dump")) dump = argv[i + 1];
        else if (!strcmp(argv[i], "--watch")) watch = argv[i + 1];
        else if (!strcmp(argv[i], "--mode")) mode = argv[i + 1];
        else if (!strcmp(argv[i], "--flow")) flow = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--pad")) pad = (uint32_t)strtoul(argv[i + 1], 0, 10);
        else if (!strcmp(argv[i], "--demo")) demo = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--states-every")) s_states_every = (uint32_t)strtoul(argv[i + 1], 0, 10);
        else { fprintf(stderr, "simrun: unknown %s\n", argv[i]); return 2; }
    }
    if (!snapshot || !rows_path || (!trace && !timing) || !to) {
        fprintf(stderr, "usage: simrun --snapshot PREFIX --rows ROWS --to M --trace OUT [--body native|reference] "
                        "[--ref REF] [--break STEP:SEAT:OFFSET:XOR] [--symbols FILE] [--rollback N] [--dump RAM] [--pad N]\n");
        return 2;
    }
    static sim_arena arena;
    if (sim_arena_open(&arena) != 0 || sim_arena_load_snapshot(&arena, snapshot) != 0 || sim_init(&arena) != 0)
        return 1;
    if (symbols && bind_symbols(symbols) != 0)
        return 1;
    if (s_states_every == 0)
        s_states_every = 1;
    if (demo)
        demo_free_run(&arena);
    if (mode) {   /* the bundle is the folder of the symbols file */
        char bundle[4096];
        const char *slash = symbols ? strrchr(symbols, '/') : 0;
        if (!slash) {
            fprintf(stderr, "simrun: --mode needs --symbols BUNDLE/symbols.json (the bundle the snapshot was made with)\n");
            return 2;
        }
        snprintf(bundle, sizeof bundle, "%.*s", (int)(slash - symbols), symbols);
        if (simmode_load(mode, bundle) != 0)
            return 1;
    }
    rows_t rows;
    if (read_rows(rows_path, &rows) != 0)
        return 1;
    if (pad) {   /* the all-zero records after the rows */
        rows.rows = realloc(rows.rows, (size_t)(rows.steps + pad) * rows.width);
        memset(rows.rows + (size_t)rows.steps * rows.width, 0, (size_t)pad * rows.width);
        fprintf(stderr, "simrun: rows %u..%u from %s, then %u steps of all-zero records (%u..%u)\n", rows.first,
                rows.first + rows.steps - 1, rows_path, pad, rows.first + rows.steps, rows.first + rows.steps + pad - 1);
        rows.steps += pad;
    }
    const uint32_t from = sim_step_word(&arena);
    fprintf(stderr, "simrun: arena from %s: step word %u, %u machines at 0x%08X, checksum %08x (the state after step %u)\n",
            snapshot, from, sim_machine_count(&arena), sim_machines(&arena), sim_checksum(&arena), from - 1);
    if (from < rows.first || to > rows.first + rows.steps || to <= from) {
        fprintf(stderr, "simrun: steps %u..%u are not all in the rows (%u..%u)\n", from, to, rows.first, rows.first + rows.steps);
        return 1;
    }
    states_t ref = {0};
    ref_ctx rc = {0};
    sim_step_body b = native_body;
    void *ctx = 0;
    if (!strcmp(body, "reference")) {
        char sp[4096];
        snprintf(sp, sizeof sp, "%s.states", ref_path ? ref_path : "");
        if (!ref_path || read_states(sp, &ref) != 0)
            return 1;
        rc.ref = &ref;
        rc.clock_steps = 1u << 20;
        rc.clock = malloc(rc.clock_steps * sizeof *rc.clock);
        memset(rc.clock, 0xFF, rc.clock_steps * sizeof *rc.clock);
        FILE *rt = fopen(ref_path, "r");
        unsigned st, val, clk;
        char kind;
        if (!rt) {
            fprintf(stderr, "simrun: cannot read %s\n", ref_path);
            return 1;
        }
        while (fscanf(rt, "%u,%c,%x,%u\n", &st, &kind, &val, &clk) == 4)
            if (st < rc.clock_steps && rc.clock[st] == 0xFFFFFFFFu)
                rc.clock[st] = clk;
        fclose(rt);
        if (brk) {
            if (sscanf(brk, "%u:%u:%i:%i", &rc.break_step, &rc.break_seat, (int *)&rc.break_offset, (int *)&rc.break_xor) != 4) {
                fprintf(stderr, "simrun: --break is STEP:SEAT:OFFSET:XOR\n");
                return 2;
            }
            rc.breaking = 1;
        }
        b = reference_body, ctx = &rc;
    } else if (strcmp(body, "native") != 0) {
        fprintf(stderr, "simrun: --body is native or reference\n");
        return 2;
    }
    if (timing)
        return time_steps(&arena, &rows, from, to, b, ctx);
    char path[4096];
    snprintf(path, sizeof path, "%s.states", trace);
    FILE *t = fopen(trace, "w"), *st = fopen(path, "wb");
    if (!t || !st) {
        fprintf(stderr, "simrun: cannot write %s\n", trace);
        return 1;
    }
    static uint8_t buf[30 * SIM_SEAT_STATE];
    trace_step(t, st, &arena, from - 1, 'S', buf);  /* the snapshot itself: the state after step from - 1 */
    FILE *rt = 0, *rst = 0;
    uint8_t *keep_ram = 0, *keep_lc = 0;
    if (rollback) {
        char rp[4096], rsp[4096];
        snprintf(rp, sizeof rp, "%s.rb", trace);
        snprintf(rsp, sizeof rsp, "%s.rb.states", trace);
        rt = fopen(rp, "w"), rst = fopen(rsp, "wb");
        keep_ram = malloc(SIM_ARENA_RAM_SIZE), keep_lc = malloc(SIM_ARENA_LC_SIZE);
        if (!rt || !rst || !keep_ram || !keep_lc) {
            fprintf(stderr, "simrun: cannot write %s\n", rp);
            return 1;
        }
        trace_step(rt, rst, &arena, from - 1, 'S', buf);
    }
    uint32_t windows = 0, handed_back = 0;
    for (uint32_t step = from; step < to;) {
        const uint32_t n = rollback ? (to - step < rollback ? to - step : rollback) : 1;
        if (rollback) {
            memcpy(keep_ram, arena.bias + SIM_ARENA_RAM, SIM_ARENA_RAM_SIZE);
            memcpy(keep_lc, arena.bias + SIM_ARENA_LC, SIM_ARENA_LC_SIZE);
        }
        for (int pass = 0; pass < (rollback ? 2 : 1); pass++) {
            if (pass == 1) {  /* the rollback: the kept arena back, the window again as one frame */
                memcpy(arena.bias + SIM_ARENA_RAM, keep_ram, SIM_ARENA_RAM_SIZE);
                memcpy(arena.bias + SIM_ARENA_LC, keep_lc, SIM_ARENA_LC_SIZE);
                sim_w32(&arena, SIM_CONTROL + SIM_STEP, step);
            }
            for (uint32_t s = step; s < step + n; s++) {
                sim_inputs in = {.step = s, .seats = rows.mask, .extra = pass == 1 && s + 1 < step + n};
                const uint8_t *row = rows.rows + (size_t)(s - rows.first) * rows.width;
                for (uint32_t seat = 0, k = 0; seat < 30; seat++)
                    if (rows.mask >> seat & 1)
                        memcpy(in.record[seat], row + SIM_RECORD * k++, SIM_RECORD);
                if (demo) {
                    in.seats |= 1u << SIM_DEMO_SEAT;
                    sim_demo_record(in.record[SIM_DEMO_SEAT]);
                }
#if defined(__x86_64__) && defined(__linux__)
                unsigned ws = 0, wseat = 0, woff = 0, wlen = 4;
                if (watch && sscanf(watch, "%u:@%x:%x", &ws, &woff, &wlen) >= 2 && strchr(watch, '@') && ws == s) {
                    fprintf(stderr, "watch: step %u, guest %08X, %u bytes\n", ws, woff, wlen);
                    watch_arm(arena.bias + woff, wlen);
                } else if (watch && !strchr(watch, '@') && sscanf(watch, "%u:%u:%x:%x", &ws, &wseat, &woff, &wlen) >= 3 && ws == s) {
                    fprintf(stderr, "watch: step %u, seat %u block +0x%X, %u bytes\n", ws, wseat, woff, wlen);
                    watch_arm(arena.bias + sim_machines(&arena) + wseat * 0x620u + woff, wlen);
                }
#endif
                host_official(&arena, s);
                sim_step_with(&in, b, ctx);
#if defined(__x86_64__) && defined(__linux__)
                watch_disarm();
#endif
                if (pass == 0)
                    trace_step(t, st, &arena, s, 'N', buf);
                else
                    trace_step(rt, rst, &arena, s, 'R', buf);
                if (flow && pass == 0)
                    flow_line(&arena, s);
                if (demo && pass == 0 && demo_after(s)) {
                    demo_failed = 1;
                    to = s + 1;
                    break;
                }
                if (!rollback && sim_race_handed_back() && !handed_back) {
                    handed_back = s;
                    fprintf(stderr, "simrun: the race handed back to the menus in step %u (.bss 0x25BA0, the scene to go "
                                    "to .bss 0x53F4 = %u); stopping there\n",
                            s, sim_r16(&arena, SIM_MAIN_REL + SIM_REL_BSS + 0x53F4u));
                    to = s + 1;
                    break;
                }
            }
        }
        windows += rollback != 0;
        step += n;
    }
    fclose(t);
    fclose(st);
    if (rollback) {
        fclose(rt);
        fclose(rst);
        fprintf(stderr, "simrun: %u rollbacks of %u steps (each window run, put back and run again as one frame); %s.rb\n",
                windows, rollback, trace);
    }
    fprintf(stderr, "simrun: steps %u..%u run (%s body); %s\n", from, to - 1, body, trace);
    if (mode)
        fprintf(stderr, "simrun: the host's mode engine called %lu times\n", simmode_calls());
    if (demo) {
        uint32_t destroyed = 0, offcourse = 0, restored = 0, retired = 0;
        for (unsigned i = 0; i < 30; i++)
            destroyed += s_demo.destroyed[i], offcourse += s_demo.offcourse[i], restored += s_demo.restored[i],
                retired += s_demo.retired[i];
        fprintf(stderr, "demo: %s after step %u: seat 0 laps %d, race clock %u; off the course %u, destroyed %u, restores %u, "
                        "retired %u (seat 0: off the course %u, destroyed %u, restores %u)\n",
                demo_failed ? "STOPPED" : "the demo race held", to - 1, s_demo.laps[0], sim_g32(SIM_CLOCK), offcourse,
                destroyed, restored, retired, s_demo.offcourse[0], s_demo.destroyed[0], s_demo.restored[0]);
    }
    if (dump) {  /* main memory after the last step, as the recomp's debug.dump -after- file holds it */
        FILE *d = fopen(dump, "wb");
        if (!d || fwrite(arena.bias + SIM_ARENA_RAM, 1, SIM_ARENA_RAM_SIZE, d) != SIM_ARENA_RAM_SIZE || fclose(d)) {
            fprintf(stderr, "simrun: cannot write %s\n", dump);
            return 1;
        }
        fprintf(stderr, "simrun: main memory after step %u in %s\n", to - 1, dump);
    }
    return demo_failed;
}
