/* app_os.c: the Dolphin OS natively (study 4: "one game thread; alarms as timers; OSGetTick for the boot seeds").
 *
 *   time        OSGetTick, OSGetTime: the virtual clock (app_rt.h), deterministic: the same run gives the same reads
 *   arena       OSGet/SetArenaLo/Hi over the OS's own words (__OSArenaLo .sdata 0x801A6428, __OSArenaHi .sbss
 *               0x801A6790), so the game's allocations land where the console's do; OSInitArena sets them as OSInit
 *   threads     OSCreateThread records the thread and never runs it: the game's threads are CRI's server threads,
 *               whose work the frame loop runs in their order instead (app_sound.c)
 *   interrupts  one thread, no interrupt can come between: disable/restore keep the word
 *   the MMU     the machine table's page-table mapping at 0x23800000 (fn_800074C4 maps, fn_800075AC protects):
 *               the arena's own part (sim_arena.h SIM_ARENA_CARDATA), kept equal to the main memory it maps
 *               (app_os_mapping_written, app_os_mapping_sync: "the mapping's two views" below)
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_rt.h"
#include "app_start.h"
#include "sim_os.h"
#include "sim_image.h"
#include "sim_lanes.h"   /* LCStoreBlocks: a lane's serial point */
#include "app_launch.h"

#define OS_ARENA_LO 0x801A6428u
#define OS_ARENA_HI 0x801A6790u
/* main.dol's link-time arena bounds (OSInit's lis/addi pairs at 0x8000A4C0, 0x8000A51C) and _stack_addr */
#define DOL_ARENA_LO 0x801B9940u
#define DOL_ARENA_HI 0x81700000u
#define DOL_STACK_ADDR 0x801A7930u

int app_verbose;

void app_say(const char *fmt, ...)
{
    /* one write (a line each, never two threads' lines interleaved: views run on threads of their own, app_races.c) */
    char line[2048];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line + 5, sizeof line - 6, fmt, ap);
    va_end(ap);
    memcpy(line, "app: ", 5);
    n = n < 0 ? 0 : n > (int)sizeof line - 7 ? (int)sizeof line - 7 : n;
    line[5 + n] = '\n', line[6 + n] = 0;
    fputs(line, stderr);
}

/* where: the words on the stack that look like return addresses into the program (a non-PIE executable below
 * 0x10000000), as the sim's fault report gives them (the tree's units have no unwind tables); stale words come
 * between the live ones. llvm-symbolizer --obj=piconet-native names them */
void app_stack_words(void)
{
    fputs("; stack", stderr);
    const uint64_t *sp = (const uint64_t *)__builtin_frame_address(0);
    const uint64_t *top = (const uint64_t *)sim_stack_top(app_arena);   /* the sim's stack ends there */
    if (sp > top || sp + SIM_ARENA_STACK_SIZE / 8 < top)
        top = sp + 512;
    for (int i = 0, k = 0; sp + i < top && k < 32; i++)
        if (sp[i] >= 0x200000u && sp[i] < 0x10000000u) {
            fprintf(stderr, " 0x%06llX", (unsigned long long)sp[i]);
            k++;
        }
}

void app_fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fputs("app: STOP: ", stderr);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    app_stack_words();
    fputc('\n', stderr);
    fflush(stderr);
    app_last_resort(NULL);   /* (the player's message: app_start.h; never a box in a hidden or headless run) */
    app_exit(70);
}

void app_once(const char *what)
{
    static const char *seen[512];
    static unsigned n;
    if (!app_verbose)
        return;
    for (unsigned i = 0; i < n; i++)
        if (seen[i] == what)
            return;
    if (n < 512)
        seen[n++] = what;
    app_say("first call: %s", what);
}

/* ---- time ---- */
static SIM_INST uint64_t s_time = 0x0000001234567890ull; /* a boot time of its own; the race seeds come from the race block */

uint64_t app_time(void) { return s_time; }
void app_time_advance(uint64_t ticks)
{
    /* APP_TEST_CLOCK_FIELDS=1 (tests only, off by default): each field begins on the fields' own grid, whatever the
     * reads of the field before added (each read adds 40 ticks, below). The game times every task it runs with two
     * reads (_prolog.c fn_1_3BDC / fn_1_3C18), so one task more or less a frame moves every later read of the clock,
     * and with it what the game seeds from the clock (the CPUs' generator at each race, fn_1_C40A0; a save's key,
     * fn_1_F85A0): with the switch two runs that differ only in such a task read the same clock at the same place of
     * the same frame (a cup's race in an instance of its own against the cup in one instance: app_grandprix.c) */
    static int fields = -1;
    if (fields < 0)
        fields = getenv("APP_TEST_CLOCK_FIELDS") != NULL;
    s_time = fields ? (s_time / ticks + 1) * ticks : s_time + ticks;
}
/* the console's clock runs on across a cut to a race instance that stands for the same console (app_solo.c: a Solo
 * mode's race takes the clock of the race it follows) */
void app_time_set(uint64_t ticks) { s_time = ticks; }
static SIM_INST uint64_t s_irq_time; /* nonzero: the time of the AID interrupt running now (app_rt.h) */
void app_time_at_interrupt(uint64_t t) { s_irq_time = t; }
/* The rollback worker's steps (sim_on_worker, app_worker.cpp) read a clock of their own, the game's at the job's start
 * (app_os_worker_begin), and an interrupts' word of their own; no GPU runs for them and none of their interrupts is
 * delivered (their drawing's bytes are dropped, gfx_dev.c). The game's thread's clock is left as it was. */
static __thread uint64_t t_worker_time;
static __thread uint32_t t_worker_irq;
static uint64_t *clock_now(void)
{
    if (__builtin_expect(sim_on_worker, 0))
        return &t_worker_time;
    return s_irq_time ? &s_irq_time : &s_time;
}

void gfx_gpu_run(void);
static SIM_INST uint32_t s_irq = 1; /* the interrupts' state (OSDisableInterrupts and the rest, below) */
/* (the game's thread: the clock and the interrupts' word a job starts from) */
void app_os_worker_state(uint64_t *time, uint32_t *irq) { *time = *(s_irq_time ? &s_irq_time : &s_time), *irq = s_irq; }
/* (the worker's thread, before a job's first step) */
void app_os_worker_begin(uint64_t time, uint32_t irq) { t_worker_time = time, t_worker_irq = irq; }
uint32_t OSGetTick(void)
{
    uint64_t *t = clock_now();
    *t += 40; /* about a microsecond: a loop that waits on the clock ends */
    if (s_irq && !sim_on_worker)
        gfx_gpu_run();
    return (uint32_t)*t;
}
int64_t OSGetTime(void)
{
    uint64_t *t = clock_now();
    *t += 40;
    if (s_irq && !sim_on_worker)
        gfx_gpu_run();
    return (int64_t)*t;
}

/* OSTicksToCalendarTime: the date the game shows and keeps, from the PC's clock (owner 2026-11-18: ghost files all said
 * 13/11/26, the fixed date this was). No race reads it: its callers are the memory card's (a save's date stamp, fn_1_C3688;
 * a file's date in the game's file lists, fn_1_BC310) and the Grand Prix interview's clock (fn_17_8E68). Two kinds of
 * ticks come: a card file's time (app_card.c DE_TIME: seconds since 2000 in UTC, times the bus clock / 4) is that
 * moment in the PC's local time; OSGetTime's own clock (app_rt.h: a virtual clock from 0x1234567890 at boot, the same
 * in every run, so in the first year after 2000 by its count) is now. */
void OSTicksToCalendarTime(int64_t ticks, uintptr_t td)
{
    const uint32_t bus = app_r32(0x800000F8u);
    const int64_t per_s = bus ? (int64_t)(bus / 4) : 40500000;
    const int64_t s2000 = ticks > 0 ? ticks / per_s : 0;
    const int64_t ms = ticks > 0 ? ticks % per_s * 1000 / per_s : 0;
    time_t when = s2000 < 366LL * 24 * 3600 ? time(NULL) : (time_t)(s2000 + 946684800LL);
    struct tm tm;
    memset(&tm, 0, sizeof tm);
#ifdef _WIN32
    localtime_s(&tm, &when);
#else
    localtime_r(&when, &tm);
#endif
    const uint32_t date[10] = {(uint32_t)tm.tm_sec, (uint32_t)tm.tm_min, (uint32_t)tm.tm_hour, (uint32_t)tm.tm_mday,
                               (uint32_t)tm.tm_mon, (uint32_t)(tm.tm_year + 1900), (uint32_t)tm.tm_wday,
                               (uint32_t)tm.tm_yday, s2000 < 366LL * 24 * 3600 ? 0 : (uint32_t)ms, 0};   /* sec min hour mday mon year wday yday ms us */
    for (int i = 0; i < 10; i++)
        app_w32(app_ga(td) + 4 * i, date[i]);
}

/* ---- the arena ---- */
void app_os_init_arena(void)
{
    /* OSInit: the boot information's arenaLo is 0 (Dolphin's boot leaves it so) and the debug flag below 2, so the
     * low end is _stack_addr rounded; the high end is the boot information's arenaHi (0x80000034) */
    app_w32(OS_ARENA_LO, (DOL_STACK_ADDR + 0x1Fu) & ~0x1Fu);
    const uint32_t hi = app_r32(0x80000034u);
    app_w32(OS_ARENA_HI, hi ? hi : DOL_ARENA_HI);
    (void)DOL_ARENA_LO;
}

/* an address the SDK returns is a host pointer into the window: a caller that declares it u32 keeps its low half,
 * the guest address; one that declares a pointer uses it */
uintptr_t OSGetArenaLo(void) { return (uintptr_t)app_g(app_r32(OS_ARENA_LO)); }
uintptr_t OSGetArenaHi(void) { return (uintptr_t)app_g(app_r32(OS_ARENA_HI)); }
void OSSetArenaLo(uintptr_t v) { app_w32(OS_ARENA_LO, app_ga(v)); }
void OSSetArenaHi(uintptr_t v)
{
    if (app_verbose)
        app_say("OSSetArenaHi 0x%08X (was 0x%08X) from %p", app_ga(v), app_r32(OS_ARENA_HI), __builtin_return_address(0));
    app_w32(OS_ARENA_HI, app_ga(v));
}

uintptr_t OSAllocFromArenaLo(uint32_t size, uint32_t align)
{
    uint32_t lo = ((uint32_t)OSGetArenaLo() + align - 1) & ~(align - 1);
    const uint32_t at = lo;
    lo = (lo + size + align - 1) & ~(align - 1);
    app_w32(OS_ARENA_LO, lo);
    return (uintptr_t)app_g(at);
}
uintptr_t OSAllocFromArenaHi(uint32_t size, uint32_t align)
{
    uint32_t hi = (uint32_t)OSGetArenaHi() & ~(align - 1);
    hi = (hi - size) & ~(align - 1);
    if (app_verbose)
        app_say("OSAllocFromArenaHi 0x%X -> 0x%08X from %p", size, hi, __builtin_return_address(0));
    app_w32(OS_ARENA_HI, hi);
    return (uintptr_t)app_g(hi);
}

/* ---- interrupts and the processor ---- */
/* The GPU's turns (stage 3b's command processor, gfx_dev.c): where the console's GPU would have run meanwhile, when
 * interrupts come back on and when the CPU reads the clock (its waits), as gfx_sdk.c's stand-ins do. Its draw-done
 * and token interrupts call the SDK's handlers there. */
void gfx_gpu_run(void);
/* The GPU's interrupts (stage 3b's devices call the SDK's handlers, GXFinishInterruptHandler and
 * GXTokenInterruptHandler, when the command processor meets a draw-done or a token): delivered at once while
 * interrupts are on, and held while they are off until they come back on, as the processor takes them. GXDrawDone
 * needs it: it writes the draw-done and flushes with interrupts off, clears its flag, then waits for the handler to
 * set it. The link wraps both names (build.sh: --wrap), so every caller, the devices' among them, comes here. */
void __real_GXFinishInterruptHandler(int16_t irq, uintptr_t context);
void __real_GXTokenInterruptHandler(int16_t irq, uintptr_t context);
static SIM_INST uint8_t s_held[64];
static SIM_INST unsigned s_n_held;
static void hold(uint8_t kind)
{
    if (s_n_held == sizeof s_held)
        app_fail("the GPU's interrupts: more than %u held while interrupts are off", (unsigned)sizeof s_held);
    s_held[s_n_held++] = kind;
}
void __wrap_GXFinishInterruptHandler(int16_t irq, uintptr_t context)
{
    if (s_irq)
        __real_GXFinishInterruptHandler(irq, context);
    else {
        if (app_verbose)
            app_say("a draw-done held (interrupts off), from %p", __builtin_return_address(0));
        hold(1);
    }
}
void __wrap_GXTokenInterruptHandler(int16_t irq, uintptr_t context)
{
    if (s_irq)
        __real_GXTokenInterruptHandler(irq, context);
    else
        hold(2);
}
static void deliver_held(void)
{
    for (unsigned i = 0; i < s_n_held; i++) {
        if (s_held[i] == 1)
            __real_GXFinishInterruptHandler(0x13, 0);
        else
            __real_GXTokenInterruptHandler(0x12, 0);
    }
    s_n_held = 0;
}

uint32_t OSDisableInterrupts(void)
{
    if (__builtin_expect(sim_on_worker, 0)) {
        const uint32_t was = t_worker_irq;
        t_worker_irq = 0;
        return was;
    }
    const uint32_t was = s_irq;
    s_irq = 0;
    return was;
}
uint32_t OSRestoreInterrupts(uint32_t level)
{
    if (__builtin_expect(sim_on_worker, 0)) {
        if (level)
            sim_rule_lane_serial(SIM_LANE_IRQ);   /* (a lane: the game's thread would deliver held interrupts here) */
        const uint32_t was = t_worker_irq;
        t_worker_irq = level;
        return was;
    }
    const uint32_t was = s_irq;
    s_irq = level;
    if (s_irq) {
        deliver_held();
        gfx_gpu_run();
    }
    return was;
}
uint32_t OSEnableInterrupts(void)
{
    if (__builtin_expect(sim_on_worker, 0)) {
        sim_rule_lane_serial(SIM_LANE_IRQ);
        const uint32_t was = t_worker_irq;
        t_worker_irq = 1;
        return was;
    }
    const uint32_t was = s_irq;
    s_irq = 1;
    deliver_held();
    gfx_gpu_run();
    return was;
}
/* The data cache: nothing to keep natively (one coherent memory), but a store or flush is the game's word that the GPU
 * may now read the range (the console's GPU reads main memory, not the cache): the drawing tells Aurora, which hashes
 * the textures there again (gfx_dev.c GFX_TEX_WRITES). These stand over sim_sdk.c's empty ones in the program. */
void DCStoreRange(uintptr_t p, uint32_t n) { gfx_mem_written(app_ga(p), n); }
void DCStoreRangeNoSync(uintptr_t p, uint32_t n) { gfx_mem_written(app_ga(p), n); }
void DCFlushRange(uintptr_t p, uint32_t n) { gfx_mem_written(app_ga(p), n); }
void DCFlushRangeNoSync(uintptr_t p, uint32_t n) { gfx_mem_written(app_ga(p), n); }
/* The locked cache's DMA to main memory (sim_sdk.c's copy of 32-byte blocks, 0 meaning 128), told as written after:
 * fn_800791E8 flushes its destination before the DMA, so that flush comes before the bytes */
__thread uint64_t app_lc_stores;   /* each thread's race's copies out of the cache, counted (per-machine rollback: app_partial.cpp) */
uint32_t LCStoreBlocks(uintptr_t dest, uintptr_t src, uint32_t n)
{
    const uint32_t bytes = (n ? n : 128u) * 32u;
    sim_rule_lane_serial(SIM_LANE_STORE);   /* (a lane's job: no put-back gives a copy into main memory back, sim_lanes.h) */
    if (!sim_on_worker)
        app_lc_stores++;
    /* (in a batch of per-machine rollback the scratch is the batch's: read through its record, sim_mem.h sim_lc_at;
     * anything else, and every copy outside a batch, as it is) */
    const void *from = app_hostp(src);
    if (sim_lc_from && (uint32_t)(uintptr_t)from - 0xE0000000u < 0x4000u)
        from = sim_lc_at(from, bytes, 0);
    memmove(app_hostp(dest), from, bytes);
    gfx_mem_written(app_ga(dest), bytes);
    return 0;
}
/* LCEnable (__LCEnable 0x8000B738): of its work only HID2's word has a meaning natively: oris 0x100F (LCE and the
 * DMA error enables), which a later mfspr HID2 reads (the movie's MPV set-up fn_12_D0B8 tests LCE) */
uint32_t PPCMfhid2(void);
void PPCMthid2(uint32_t v);
uint32_t LCEnable(void) { PPCMthid2(PPCMfhid2() | 0x100F0000u); return 0; }
void fn_80009FF4(void) {} /* `sc`: the system call that flushes the processor's state; nothing natively */
/* `mfspr r3, PMC1` .. `PMC4`: the processor's performance counters, which the start movie's JPEG decoder (fn_8003C1A4,
 * fn_8003E344, from the monitors' worker fn_1_106CAC) stores into its own timing records and nothing reads back for
 * the picture: none natively */
uint32_t fn_8000A020(void) { return 0; }
uint32_t fn_8000A030(void) { return 0; }
uint32_t fn_8000A040(void) { return 0; }
uint32_t fn_8000A050(void) { return 0; }

/* ---- threads: recorded, never run, but for the workers below ---- */
typedef struct {
    uint32_t thread, entry, arg, stack, size, prio;
    int ready;   /* a worker resumed and not yet run */
} app_thread;
static SIM_INST app_thread s_threads[16];
static SIM_INST unsigned s_thread_n;

/* The game's one-shot worker threads, by retail entry: a body that runs to its end and returns (the thread then
 * terminates, and the game makes it again when it wants the next piece of work). On the console such a thread, of a
 * priority below the game's, runs while the game thread waits for the field; here app_os_run_workers runs each one
 * resumed, at the same place (app_frame, the field wait), to its end, and marks it terminated, as the scheduler
 * would leave it. Every other thread is only recorded: the sound's work runs in the frame loop (app_cri_*).
 *   fn_1_106CAC: the start countdown's monitors, one JPEG frame of jpeg/compo.arc decoded into the 128 x 128 RGBA8
 *       texture they show (bg_common.c; made and resumed by fn_1_106D30 once the one before has ended). Without it
 *       the monitors stayed black (nativepicture, 2026-11-14: the texture at 0x8145D520 all zero, the recomp's the
 *       decoded frame). */
static const uint32_t s_worker_entries[] = {0x106CAC};
static int is_worker(uint32_t entry)
{
    for (unsigned i = 0; i < sizeof s_worker_entries / sizeof s_worker_entries[0]; i++)
        if (entry == SIM_TEXT(s_worker_entries[i]))
            return 1;
    return 0;
}

int32_t OSCreateThread(uintptr_t thread, uintptr_t entry, uintptr_t arg, uintptr_t stack, uint32_t size, int32_t prio,
                       uint32_t attr)
{
    (void)attr;
    /* entry is a native function pointer from SIM_FN... or a retail address the code read from memory */
    /* (a worker's steps, the rollback worker's or the replay's front edge's: the thread's record is the game thread's,
     * made when its own run of the step made the thread; a step run on a worker leaves its memory as the call does and
     * no record, and reads none of the game thread's: the audit, app_audit.c, saw the count below read here) */
    if (sim_on_worker) {
        app_w16(app_ga(thread) + 0x2C8, 1);
        return 1;
    }
    const sim_fn_any ef = app_fn(entry);
    const uint32_t e = ef ? sim_fn_guest(ef) : 0;
    unsigned at = 0;
    while (at < s_thread_n && s_threads[at].thread != app_ga(thread))
        at++;   /* the same OSThread made again (a worker each time it is wanted): its record */
    if (at < 16) {
        const int fresh = at == s_thread_n;
        if (fresh)
            s_thread_n++;
        s_threads[at] = (app_thread){app_ga(thread), e, app_ga(arg), app_ga(stack), size, (uint32_t)prio, 0};
        if (app_verbose && fresh)
            app_say("OSCreateThread %08X entry %08X prio %d (%s)", app_ga(thread), e, prio,
                    is_worker(e) ? "a worker: run at the field wait when resumed" : "recorded; its work runs in the frame loop");
    }
    /* the thread's state word (+0x2C8 of OSThread, OS_THREAD_STATE_READY = 1) so OSIsThreadTerminated says no */
    app_w16(app_ga(thread) + 0x2C8, 1);
    return 1;
}
int app_cri_resume(uint32_t entry);   /* app_sound.c: CRI's server threads at their end */
/* (its own function, never inlined: the compiler read the records' count before OSResumeThread's test of the thread,
 * a read of the game thread's console on a worker's thread, as the audit saw it, app_audit.c) */
static __attribute__((noinline)) void resume_record(uint32_t thread)
{
    for (unsigned i = 0; i < s_thread_n; i++) {
        if (s_threads[i].thread != thread)
            continue;
        if (is_worker(s_threads[i].entry))
            s_threads[i].ready = 1;
        else
            app_cri_resume(s_threads[i].entry);
    }
}
int32_t OSResumeThread(uintptr_t thread)
{
    if (sim_on_worker)   /* (a worker's steps: the game thread's own run of the step resumed it) */
        return 1;
    resume_record(app_ga(thread));
    return 1;
}
void app_os_run_workers(void)
{
    typedef int32_t (*worker_fn)(uint32_t);
    static int s_no_workers = -1;   /* APP_NO_WORKERS=1 (a test): no worker runs (the race must not read their writes) */
    if (s_no_workers < 0)
        s_no_workers = getenv("APP_NO_WORKERS") != NULL;
    if (s_no_workers)
        return;
    /* a replay's start under the menu's cover (app_replays.c): the monitors' movie is seen by nobody, its worker waits
     * resumed for the first frame that is (the race never reads their writes: APP_NO_WORKERS) */
    /* (the same on its way to its GO behind the demo: app_races.h) */
    /* ... but for the countdown's last fields (the facts table's START_COUNTDOWN: GO when it falls below 60): the
     * monitors' picture is the one for the count (bg_common.c fn_1_1049E0: 178 - (count - 60) / 2, asked once the one
     * before is decoded), so two or three runs there leave them the picture they have at GO, as on the console. A replay
     * opens standing on its first step (app_replays.c "The replay's start"): the scrubber puts the memory of before
     * that step back each frame, and with no run before it the monitors stood black for as long as it stood */
    int app_replays_start_unseen(void);
    int app_races_bg_unseen(void);
    enum { GO_BELOW = 60, LAST_FIELDS = 8 };
    if ((app_replays_start_unseen() || app_races_bg_unseen()) &&
        !(app_r16(SIM_PHASE) == 0x28 && app_r16(SIM_MAIN_REL + SIM_START_COUNTDOWN) < GO_BELOW + LAST_FIELDS))
        return;
    for (unsigned i = 0; i < s_thread_n; i++) {
        app_thread *t = &s_threads[i];
        if (!t->ready)
            continue;
        t->ready = 0;
        if (app_r16(t->thread + 0x2C8) != 1)
            continue;   /* cancelled before it ran */
        /* Aurora draws a frame after the game hands it over and reads its textures then: a worker's writes (the start
         * movie's next picture into its buffer) must not reach a frame already handed over, or which picture the
         * monitors show depends on the threads' timing (wincheck --exact: ~90 of 1701 frames differed run to run).
         * The ranges the worker stores for the GPU (its DCFlushRange) are noted, and each frame's draws read them
         * from a copy made as the frame was drawn (gfx_dev.c, "Worker textures held at their frame"): no wait. */
        gfx_worker_writes(1);
        ((worker_fn)sim_fn_host(t->entry))(t->arg);
        gfx_worker_writes(0);
        app_w16(t->thread + 0x2C8, 8);   /* OS_THREAD_STATE_MORIBUND: its entry returned (OSExitThread) */
    }
}
void OSCancelThread(uintptr_t thread) { app_w16(app_ga(thread) + 0x2C8, 8); }
int32_t OSIsThreadTerminated(uintptr_t thread)
{
    const uint16_t st = app_r16(app_ga(thread) + 0x2C8);
    return st == 8 || st == 0;
}
/* one thread runs: the scheduler's count is kept for the game's pairs, nothing is ever switched to */
static SIM_INST int32_t s_sched_off;
static __thread int32_t t_worker_sched_off;   /* (the rollback worker's steps: a count of their own) */
int32_t OSDisableScheduler(void) { return sim_on_worker ? t_worker_sched_off++ : s_sched_off++; }
int32_t OSEnableScheduler(void) { return sim_on_worker ? t_worker_sched_off-- : s_sched_off--; }
int32_t OSSetThreadPriority(uintptr_t thread, int32_t prio) { (void)thread, (void)prio; return 1; }
int32_t OSSuspendThread(uintptr_t thread) { (void)thread; return 0; }
void OSWakeupThread(uintptr_t queue) { (void)queue; }
/* A wait on a queue (the GX draw-done and FIFO waits): one thread natively, so the waiter's wake-up is the GPU
 * running now (gfx_gpu_run calls the SDK's interrupt handlers, which wake it); the caller tests its condition again.
 * A wait the GPU cannot end stops the program instead of spinning. */
static SIM_INST uint32_t s_sleeps;
void OSSleepThread(uintptr_t queue)
{
    (void)queue;
    gfx_gpu_run();
    if (++s_sleeps > 100000)
        app_fail("OSSleepThread: a wait that nothing ends (100000 sleeps in one frame), from %p and %p",
                 __builtin_return_address(0), __builtin_extract_return_addr(__builtin_frame_address(0)));
}
void app_os_frame(void) { s_sleeps = 0; }
void OSInitThreadQueue(uintptr_t q)
{
    app_w32(app_ga(q), 0);
    app_w32(app_ga(q) + 4, 0);
}

/* ---- the system ---- */
uint32_t app_original_reset_button(void);   /* app_original.c: the keyboard's Escape, in the original game */
uint32_t OSGetResetButtonState(void) { return app_original_reset_button(); }
uint32_t OSGetSoundMode(void) { return 1; } /* stereo */
/* the progressive-scan choice the title asks for (B held at the start on a component cable: VIGetDTVStatus says none
 * natively, so the game never asks; kept for whoever reads it): the picture is the program's own either way */
static uint32_t s_progressive;
uint32_t OSGetProgressiveMode(void) { return s_progressive; }
void OSSetProgressiveMode(uint32_t on) { s_progressive = on ? 1u : 0u; }
/* main.dol fn_8003D4C0 (asm only): the Gekko's chip id, the four ECID registers (SPR 924..927) xor'ed. Its one user is
 * main.rel ranking.c fn_1_15AC10, the ranking password a finished run shows (with the card's serial number, which is
 * app_card.c's, and a save byte): a console's own number, which a PC has none of: 0, the same on every start */
uint32_t fn_8003D4C0(void) { return 0; }
uint32_t OSRegisterVersion(uintptr_t v)
{
    (void)v;
    return 0;
}
uint16_t OSGetFontEncode(void) { return 0; } /* ANSI (the USA console) */
int32_t __OSReadROM(uintptr_t dst, int32_t len, uint32_t off)
{
    (void)off;
    memset(app_hostp(dst), 0, (size_t)len); /* the IPL's font: no drawing natively yet (stage 3b) */
    return 1;
}
void OSResetSystem(int reset, uint32_t code, int force)
{
    int app_original_reset(void);   /* app_original.c: the original game's reset: Piconet again */
    app_original_reset();
    fprintf(stderr, "app: OSResetSystem(%d, %u, %d): the game asked to reset; the native program ends", reset, code, force);
    app_stack_words();
    fprintf(stderr, "; interrupts %s, %u GPU interrupts held, draw-done word %u\n", s_irq ? "on" : "off", s_n_held,
            *(const uint8_t *)app_hostp(0x801A6CB4u));
    { void gfx_dev_debug(const char *where); gfx_dev_debug("reset"); }
    fflush(stderr);
    app_exit(0);
}
void OSPanic(uintptr_t file, int32_t line, uintptr_t msg, ...)
{
    app_fail("OSPanic %s:%d %s", (const char *)app_hostp(file), line, msg ? (const char *)app_hostp(msg) : "");
}

/* ---- the MMU: the machine table's mapping ----
 * The mapping's two views. On the console 0x23800000.. and main memory 0x81554000.. are one memory: a store to
 * either shows in the other at once. The arena cannot map the same pages twice on every system: Windows maps a
 * shared section only at 64 KiB places and 64 KiB offsets, and the two addresses differ by 0x4000 modulo 64 KiB
 * (0x23800000 - 0x81554000), so the view at 0x23800000 is a copy, kept equal to main memory:
 *   - from the map to the protect: the copy is main memory as the game writes it (fn_1_95C reads names through the
 *     mapping in between), taken again at the protect; a store the game made through the mapping before the
 *     protect is not modelled and stops the program (it never happened: checked against the copy made at the map);
 *   - after the protect the view is read only (a store faults, as on the console);
 *   - the host's stores into main memory under it (the core's: a stat pack's values, boot.cpp LayStats through
 *     Guest::Write and Host::Written) reach it at once: app_os_mapping_written;
 *   - the game's own stores there, if any, at the next frame's step site (app_os_mapping_sync), said once. */
/* (where the view is and what it shows: the arena's own words, sim_mem.h SIM_ARENA_MAP, so a step's site reads the
 * running thread's arena's and the rollback worker's are its own) */
#define s_map_va (SIM_ARENA_MAP->va)
#define s_map_pa (SIM_ARENA_MAP->pa)
#define s_map_size (SIM_ARENA_MAP->size)
#define s_map_protected (SIM_ARENA_MAP->is_protected)
static SIM_INST uint64_t s_map_game_stores, s_map_host_stores; /* frames whose step site found the game's store; host stores */
static SIM_INST uint8_t s_map_taken[0x6000]; /* the view as the map left it (SIM_ARENA_CARDATA_SIZE) */

void fn_800074C4(uint32_t va, uintptr_t pa, uint32_t size, uint32_t a3, uint32_t a4, uint32_t a5)
{
    (void)a3, (void)a4, (void)a5;
    s_map_va = va, s_map_pa = app_ga(pa), s_map_size = size, s_map_protected = 0;
    if (!sim_arena_has(va, size))
        app_fail("the game maps 0x%08X (0x%X bytes), which is not a part of the arena (sim_arena.h)", va, size);
    if (size > sizeof s_map_taken)
        app_fail("the game maps 0x%X bytes at 0x%08X, more than the machine table's 0x%X", size, va, (unsigned)sizeof s_map_taken);
    /* on the console the mapping shows the bytes at once: fn_1_95C reads the machines' names through it (strlen from
     * 0x23801CE0) between this call and the protect; without the copy every name was one byte after the one before */
    memcpy(app_g(va), app_g(s_map_pa), size);
    memcpy(s_map_taken, app_g(va), size);
    if (app_verbose)
        app_say("page-table map: 0x%08X <- 0x%08X, 0x%X bytes", va, s_map_pa, size);
}

void fn_800075AC(uintptr_t pa, uint32_t size, uint32_t protect)
{
    /* the game protects the table once it has written it: the mapping takes its bytes now and is read only after */
    if (s_map_size && app_ga(pa) == s_map_pa && size <= s_map_size) {
        if (memcmp(s_map_taken, app_g(s_map_va), s_map_size) != 0)
            app_fail("the game stored into the machine table's mapping at 0x%08X before protecting it: the mapping's "
                     "second view is a copy (app_os.c), which does not carry such a store back", s_map_va);
        memcpy(app_g(s_map_va), app_g(s_map_pa), size);
        if (protect && sim_os_read_only(app_g(s_map_va), s_map_size) != 0)
            app_fail("the machine table's mapping cannot be made read only");
        s_map_protected = protect != 0;
    } else if (app_verbose)
        app_say("page-table protect 0x%08X 0x%X: not the mapped range, nothing done", app_ga(pa), size);
}

/* main memory [from, from + n) into the view over it, the view made writable for the copy */
static void mapping_copy(uint32_t from, uint32_t n)
{
    uint8_t *view = app_g(s_map_va + (from - s_map_pa));
    if (s_map_protected && sim_os_read_write(app_g(s_map_va), s_map_size) != 0)
        app_fail("the machine table's mapping cannot be made writable for a store under it");
    memcpy(view, app_g(from), n);
    if (s_map_protected && sim_os_read_only(app_g(s_map_va), s_map_size) != 0)
        app_fail("the machine table's mapping cannot be made read only");
}

void app_os_mapping_written(uint32_t addr, uint32_t size)
{
    if (!s_map_size)
        return;
    const uint64_t lo = addr > s_map_pa ? addr : s_map_pa;
    const uint64_t hi = (uint64_t)addr + size < (uint64_t)s_map_pa + s_map_size ? (uint64_t)addr + size
                                                                                  : (uint64_t)s_map_pa + s_map_size;
    if (lo < hi) {
        s_map_host_stores++;
        mapping_copy((uint32_t)lo, (uint32_t)(hi - lo));
    }
}

/* the machine table's view of the game's arena into the rollback worker's (a job's start, the game's thread): its
 * bytes, read only as the game's is */
void app_os_mapping_into(uint8_t *bias)
{
    if (!s_map_size)
        return;
    sim_os_read_write(bias + s_map_va, s_map_size);
    memcpy(bias + s_map_va, app_g(s_map_va), s_map_size);
    if (s_map_protected)
        sim_os_read_only(bias + s_map_va, s_map_size);
}

/* the run's line: every run says how often each view took the other's bytes (a game store found is never 0 silently) */
void app_os_mapping_report(void)
{
    static int s_done;
    if (s_done++ || !s_map_size)
        return;
    app_say("machine table mapping: %llu host stores under it copied at once, %llu frames found a game store under it "
            "(copied at the step site)%s", (unsigned long long)s_map_host_stores, (unsigned long long)s_map_game_stores,
            s_map_game_stores ? ": NOT ZERO, the view lagged main memory by up to a frame" : "");
}

void app_os_mapping_sync(void)
{
    if (!s_map_size || memcmp(app_g(s_map_va), app_g(s_map_pa), s_map_size) == 0)
        return;
    if (sim_on_worker) {   /* (the worker's own view, in its arena: made writable, copied, read only again; not counted) */
        if (s_map_protected)
            sim_os_read_write(app_g(s_map_va), s_map_size);
        memcpy(app_g(s_map_va), app_g(s_map_pa), s_map_size);
        if (s_map_protected)
            sim_os_read_only(app_g(s_map_va), s_map_size);
        return;
    }
    if (!s_map_game_stores++) {
        uint32_t at = 0;
        while (at < s_map_size && *app_g(s_map_va + at) == *app_g(s_map_pa + at))
            at++;
        app_say("the game stored into the machine table in main memory (first 0x%08X); its mapping at 0x%08X takes "
                "the bytes at this frame's step site (said once; counted in the run's last line)", s_map_pa + at, s_map_va + at);
    }
    mapping_copy(s_map_pa, s_map_size);
}

/* ---- main.dol's init: what has no C (asm-only in the decomp) and no native meaning beyond its words ---- */
/* the main thread as OSInit leaves it (the recomp's low memory in a race: __OSCurrentThread 0x800000E4 and the
 * default thread 0x800000D8 are main.dol's DefaultThread 0x8015C430, running, priority 16): OSGetCurrentThread and
 * OSGetThreadPriority read it */
#define DEFAULT_THREAD 0x8015C430u
void OSInit(void)
{
    app_os_init_arena();
    app_w32(0x800000D8u, DEFAULT_THREAD);
    app_w32(0x800000E4u, DEFAULT_THREAD);
    app_w16(DEFAULT_THREAD + 0x2C8, 2); /* OS_THREAD_STATE_RUNNING */
    app_w16(DEFAULT_THREAD + 0x2CA, 1); /* OS_THREAD_ATTR_DETACH */
    app_w32(DEFAULT_THREAD + 0x2D0, 16);
    app_w32(DEFAULT_THREAD + 0x2D4, 16);
}
uint32_t OSGetResetCode(void) { return 0; } /* a cold boot */
void DVDInit(void) {}
/* mathutil_init: the paired-single quantization registers (stage 1's ppc_psq_* take the GQR as given; the image
 * decoder's kernels read them, sim_imgdec.c): GQR0 floats, GQR2..5 u8, u16, s8, s16 at scale 0, GQR6 and GQR7 zero */
extern __thread uint32_t sim_gqr[8];
void mathutil_init(void)
{
    sim_gqr[0] = 0;
    sim_gqr[2] = 0x00040004u;
    sim_gqr[3] = 0x00050005u;
    sim_gqr[4] = 0x00060006u;
    sim_gqr[5] = 0x00070007u;
    sim_gqr[6] = 0;
    sim_gqr[7] = 0;
}

/* fn_80005E0C: a timed wait (stores to an uncached word, busy loops, BAT reads); the word ends at 1 */
void fn_80005E0C(void) { app_w32(0x801A66D0u, 1); }

/* fn_800071B8: the hashed page table: 256 KiB from the arena's top, aligned to its size, cleared, and its words
 * (SDR1, the segment registers and the BATs have no native meaning; the machine table's mapping is the host's) */
void fn_800071B8(void)
{
    app_w32(0x801A6714u, 1);
    const uint32_t htab = ((uint32_t)OSGetArenaHi() - 0x40000u) & ~0x3FFFFu;
    app_w32(OS_ARENA_HI, htab);
    app_w32(0x801A671Cu, 0x1000u);
    if (app_r32(0x801A6CE0u) & 8u)
        app_fail("fn_800071B8: the page table's other layout (.sdata 0x801A6CE0 bit 3) is not written natively");
    app_w32(0x801A6718u, 0x40000u);
    app_w32(0x801A6710u, (htab & 0x0FFFFFFFu) | 0xC0000000u);
    memset(app_g(htab), 0, 0x40000u);
    app_w16(0x801A6726u, 0);
    app_w16(0x801A6724u, 0xFFFF);
    app_w32(0x801A6720u, 0);
}

/* The interrupt handlers' table (GXInit registers the PE's): one thread natively and no interrupts; stage 3b's
 * devices call the SDK's handlers themselves where the GPU would have raised them (gfx_dev.c), so the table is kept
 * only to answer the previous handler, as the SDK's does. */
static SIM_INST uintptr_t s_irq_handler[32];
uintptr_t __OSSetInterruptHandler(int16_t irq, uintptr_t handler)
{
    if (irq < 0 || irq >= 32)
        app_fail("__OSSetInterruptHandler: interrupt %d", irq);
    const uintptr_t was = s_irq_handler[irq];
    s_irq_handler[irq] = handler;
    return was;
}
static SIM_INST uint32_t s_irq_mask = 0xFFFFFFFFu; /* all masked at the boot */
uint32_t __OSUnmaskInterrupts(uint32_t mask)
{
    const uint32_t was = s_irq_mask;
    s_irq_mask &= ~mask;
    return was;
}

/* The reset functions (GXInit's, the sound's): the program never resets the console, so none is ever called */
void OSRegisterResetFunction(uintptr_t info) { (void)info; }

/* The processor's special registers GXInit and the performance counters write (HID2's write-gather pipe and paired
 * single bits, WPAR the pipe's address, MMCR0/1 the monitor): nothing natively, the pipe is stage 3b's device at
 * 0xCC008000; HID2 is kept so a read gives the last write */
static SIM_INST uint32_t s_hid2 = 0xE0000000u; /* LSQE, WPE, PSE as the boot leaves them */
uint32_t PPCMfhid2(void) { return s_hid2; }
void PPCMthid2(uint32_t v) { s_hid2 = v; }
void PPCMtwpar(uint32_t v) { (void)v; }
void PPCMtmmcr0(uint32_t v) { (void)v; }
void PPCMtmmcr1(uint32_t v) { (void)v; }
