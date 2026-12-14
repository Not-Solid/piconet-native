/* sim_frame.c: the image's frame routine for one race step, in C (port/image/routines netframe.py, frame_entry.py,
 * frame_replay.py, frame_tasks.py, frame_checksum.py; the frame function fn_1_37AA8's clock), and the simulation
 * manager's walk (fn_1_407C) with the native task policy.
 *
 * One step here is what the recomp does between two network hooks (the core's dumps and traces are taken there:
 * port/core/src/session.cpp): the step proper (stepclock, the step wrapper `manager`, the task manager, genlog, the
 * image's checksum, the step word), then, for a frame's last step, the frame's tail that changes race state (the race
 * clock, the executable's frame counters, the race-over test) and the next frame's entry (`racetasks`). So the arena
 * after sim_step(s) is comparable with the recomp's memory at the hook of step s + 1.
 *
 * What the routine does that is presentation is not here (README, "The frame routine"; image-sites.tsv): finwatch,
 * spectate, speccontrols, hudstate, spechud, results_watch, leave, lapscroll, the installers of follow,
 * banners, raceview, othersound, seatport, playernames, smooth and untracked, the camera request, the press of A,
 * the start gate's wait (a host matter natively) and the delayed-free pass of the effects (fn_1_4928). The spectator's
 * two routines of the step are: `specstep` before the walk and `specwatch` at its cameras' list (sim_rules_spectate.c;
 * they write the cameras, which the step's own camera tasks then run from, in a rollback's steps too).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"
#include "sim_step.h"
#include "sim_arena.h"
#include "sim_os.h"
#include "sim_inst.h"

extern const int portable_memory_rule __attribute__((weak));
void sim_rule_effects_clear(void);
void sim_rule_specstep(void), sim_rule_specwatch(void);   /* sim_rules_spectate.c */
void sim_rule_contact_clear(void);

/* set by sim_step_with from sim_inputs.extra: the step is not its frame's last (the image's re-simulation); the
 * running thread's own (sim_inst.h) */
SIM_THREAD uint32_t sim_step_extra;

#define FRAME_COUNTERS_N 5
static const uint32_t frame_counters[FRAME_COUNTERS_N] = {0x801A66A0u, 0x801A66A4u, 0x801A66A8u, 0x801A66C0u,
                                                          0x801A66C8u};
#define DATA_3599C SIM_DATA(0x3599C)   /* cleared while the steps before a frame's last run (fn_1_A96EC) */

int (*sim_presentation_task)(uint32_t fn, uint32_t arg);
/* Per-machine rollback (port/native/app/app_partial.cpp): the walk's call of the machines' task (CarCalc, fn_1_83858)
 * with the manager, its node and the walk's filter; 1 when the host ran it (or put it back) itself */
int (*sim_machines_task)(uint32_t mgr, uint32_t node, uint32_t arg, uint32_t filter);
/* the rivals' smoothing (sim_step.h) */
void (*sim_rivals_draw)(void);

/* ---- the task policy, by retail address (README, "The step entry") ---- */
enum { RUN, SKIP, EFFECTS, STOP };
typedef struct {
    uint32_t text;
    uint8_t what;
    const char *name;
} task_rule;
static const task_rule s_tasks[] = {
    {0xC42F4, RUN, "EnemyTotalControlMain"}, {0xC4ABC, RUN, "CPU driver"}, {0x83858, RUN, "CarCalc"},
    {0xE49D4, RUN, "PhysObjCalc"}, {0x850C4, RUN, "CarUpdate"}, {0x2C768, RUN, "dummy_count_up"},
    {0x9A5CC, RUN, "BackGroundCalc"}, {0x789E8, RUN, "StageCalc"}, {0x34924, RUN, "start_countdown"},
    {0xF3AB0, RUN, "replay record"}, {0xF326C, RUN, "replay playback"}, {0x2FDBC, RUN, "car_status_check"},
    {0x1049E0, RUN, "Starter"},
    /* Time Attack (race type 2): its ghost's sim task (fn_1_E9770 registers it, priority 29, flag 0): one sample a step
     * of machine 0 into the run's buffer, and the ghosts' pseudo machines; nothing of the race reads either */
    {0xE9BA8, RUN, "GhostCalc"},
    {0x58694, EFFECTS, "effects (their race-state clear runs: sim_rule_effects_clear)"},
    {0x34F38, SKIP, "sound_init"}, {0x35124, SKIP, "machine sound"}, {0x98230, SKIP, "burner"},
    {0x128F54, SKIP, "Check"}, {0xD2404, SKIP, "Face"}, {0x90E0, SKIP, "chase camera"}, {0xEE44, SKIP, "TV cameras"},
    {0xDCED0, SKIP, "FixCameraExec"}, {0x6394, SKIP, "CameraExec"}, {0x56D4C, SKIP, "CarShadowCalc"},
    {0x14A028, SKIP, "GameResultCtrl"}, {0xF7128, SKIP, "RumbleMain"}, {0x15E1E8, SKIP, "count_down_event"},
    {0x15E220, SKIP, "ex_time_cnt"},
    {0x2DB50, SKIP, "reward message (Time Attack's results)"},
    /* Grand Prix (race type 1): its phases' tasks, the course intro (0x25), the machine setting (0x26), the retire
     * (0x2B) and the cup's end (0x2D); presentation, the race reads none */
    {0x8F62C, SKIP, "the setting screen's pilot (fn_1_12D404)"},
    {0x40BE4, SKIP, "the finish's picture (fn_1_40E08), its copy to ARAM"}, {0x40D44, SKIP, "the finish's picture's copy"},
};
#define N_TASKS (sizeof s_tasks / sizeof s_tasks[0])
static SIM_THREAD uint32_t s_skipped[N_TASKS];   /* (the running thread's: the report counts the game thread's steps) */

uint32_t sim_frame_skipped(unsigned i, const char **name, uint32_t *text)
{
    if (i >= N_TASKS)
        return 0;
    *name = s_tasks[i].name;
    *text = s_tasks[i].text;
    return s_skipped[i];
}

static void say_task(const char *what, uint32_t fn)
{
    char h[11];
    sim_os_say(what);
    sim_os_say(sim_hex32(h, fn));
}

/* SIM_TASK_TIMERS (a measuring build only: build.sh with SIM_CFLAGS=-DSIM_TASK_TIMERS): the time stamp counter
 * around each task the step runs, summed per task (sim_frame_task_time), for the comparison with the recomp's probe
 * (its debug.taskTimers: the same counter around the same calls) */
#if defined(SIM_TASK_TIMERS) && defined(__x86_64__)
static uint64_t s_task_tsc[N_TASKS], s_task_calls[N_TASKS];
#define TASK_T0() const uint64_t t0_ = __builtin_ia32_rdtsc()
#define TASK_T1(i) (s_task_tsc[i] += __builtin_ia32_rdtsc() - t0_, s_task_calls[i]++)
#else
static const uint64_t s_task_tsc[N_TASKS], s_task_calls[N_TASKS];
#define TASK_T0() (void)0
#define TASK_T1(i) (void)0
#endif

uint64_t sim_frame_task_time(unsigned i, const char **name, uint64_t *calls)
{
    if (i >= N_TASKS)
        return 0;
    *name = s_tasks[i].name;
    *calls = s_task_calls[i];
    return s_task_tsc[i];
}

/* (render1-vk41) the game thread's frame split (sim_step.h): the group of a sim task, by its retail address */
SIM_THREAD int sim_split_live;
SIM_THREAD uint64_t sim_split_ticks[SIM_SPLIT_N];
static unsigned split_group(uint32_t text)
{
    switch (text) {
    case 0xC42F4u: case 0xC4ABCu: return SIM_SPLIT_AI;
    case 0x83858u: return SIM_SPLIT_MACHINES;
    case 0x850C4u: return SIM_SPLIT_CARUPDATE;
    case 0xE49D4u: return SIM_SPLIT_OBJECTS;
    case 0x9A5CCu: case 0x789E8u: return SIM_SPLIT_COURSE;
    case 0xF3AB0u: case 0xF326Cu: return SIM_SPLIT_REPLAY;
    default: return SIM_SPLIT_OTHER;
    }
}
static int present_timed(uint32_t fn, uint32_t arg)
{
    if (!sim_split_live)
        return sim_presentation_task(fn, arg);
    const uint64_t t0 = sim_split_tsc();
    const int ran = sim_presentation_task(fn, arg);
    sim_split_ticks[SIM_SPLIT_PRESENT] += sim_split_tsc() - t0;
    return ran;
}

static void run_task(uint32_t mgr, uint32_t node, uint32_t filter, uint32_t fn, uint32_t arg)
{
    const uint32_t text = fn - SIM_TEXT(0);
    if (text == 0x83858u && sim_machines_task) {
        const uint64_t t0 = sim_split_live ? sim_split_tsc() : 0;
        const int ran = sim_machines_task(mgr, node, arg, filter);
        if (t0)
            sim_split_ticks[SIM_SPLIT_MACHINES] += sim_split_tsc() - t0;
        if (ran)
            return;
    }
    for (unsigned i = 0; i < N_TASKS; i++) {
        if (s_tasks[i].text != text)
            continue;
        switch (s_tasks[i].what) {
        case RUN: {
            TASK_T0();
            const uint64_t s0 = sim_split_live ? sim_split_tsc() : 0;
            ((sim_fn_v1)sim_fn_host(fn))(sim_host(arg));
            if (s0)
                sim_split_ticks[split_group(text)] += sim_split_tsc() - s0;
            TASK_T1(i);
            return;
        }
        case SKIP:
            if (sim_presentation_task && present_timed(fn, arg))
                return;
            s_skipped[i]++;
            return;
        case EFFECTS:
            if (sim_presentation_task && present_timed(fn, arg))
                return;   /* the effect update ran whole: its row eo_clear clears car object +0x390 before the
                           * camera check (rule-sites-mines.tsv); the game's own clear is the local camera's */
            s_skipped[i]++;
            sim_rule_effects_clear();
            return;
        default:
            say_task(s_tasks[i].name, fn);
            sim_missing("sim_race_step: a task the native step cannot run yet");
        }
    }
    say_task("sim_race_step: a task of the simulation manager in neither the sim set nor the presentation list:", fn);
    sim_missing("sim_race_step: unknown task (port/native/sim/sim_frame.c s_tasks)");
}

/* fn_1_407C, the task manager, over the simulation manager: the same walk, the same words (the current node at
 * mgr+8, .bss 0xDAC and 0xDA8), with filter `filter` (0: every task). The time each task took (node +0x1C,
 * fn_1_3BDC/fn_1_3C18: the time base) is not kept: it is the console's clock, read by nothing of the race. */
static SIM_THREAD int s_walk_shown;   /* the walk is a displayed frame's last step's (sim_frame_site, not `extra`) */
static void walk(uint32_t mgr, uint32_t filter)
{
    const uint32_t skip = sim_g32(mgr + 16);
    for (uint32_t k = 0; k < 32; k++) {
        /* smooth.py's hook at the top of each list: at the cameras' list of a step the spectator's routine marked,
         * `specwatch` (sim_rules_spectate.c): after the race's lists, before the cameras' tasks */
        if (k == 20 && sim_g32(SIM_IMG_SPEC_STEP) != 0) {
            sim_s32(SIM_IMG_SPEC_STEP, 0);
            sim_rule_specwatch();
        }
        /* the rivals' smoothing (sim_step.h; smooth.py's smooth_hook at list 10): a displayed frame's last step only */
        if (k == 10 && s_walk_shown && sim_rivals_draw)
            sim_rivals_draw();
        if (skip & (1u << k))
            continue;
        uint32_t node = sim_g32(sim_g32(mgr + 24 + 4 * k) + 8);
        while (node) {
            const uint32_t fn = sim_g32(node);
            sim_s32(mgr + 8, node);
            sim_s32(SIM_BSS(0xDAC), mgr);
            sim_s32(SIM_BSS(0xDA8), mgr);
            if ((filter == 0 || (filter & sim_g32(node + 20) & 0xFFu) != 0) && fn != 0)
                run_task(mgr, node, filter, fn, sim_g32(node + 4));
            sim_s32(SIM_BSS(0xDAC), mgr);
            sim_s32(SIM_BSS(0xDA8), mgr);
            if (sim_g32(mgr + 8) == node) {
                const uint32_t next = sim_g32(node + 8);
                if (fn == 0)
                    ((sim_fn_i0)sim_fn_host(SIM_TEXT(0x43A4)))();
                node = next;
            } else
                node = 0;
        }
    }
    sim_s32(mgr + 8, 0);
    sim_s32(SIM_BSS(0xDAC), mgr);
    sim_s32(SIM_BSS(0xDA8), 0);
}

/* frame_tasks.py `rt_cam`: in a session, flag bit 1 on the presentation tasks that are race state (from the race
 * phase) and on the two cameras' tasks (from the countdown); the tests' lap-1 boost rule. The flags decide which
 * tasks run in the steps before a frame's last (filter 1), so they are kept as the image keeps them. */
static void rt_cam(void)
{
    const int16_t phase = (int16_t)sim_g16(SIM_PHASE);
    if (phase < 0x28)
        return;
    uint32_t want[6];
    unsigned n = 0;
    want[n++] = SIM_TEXT(0x90E0);
    want[n++] = SIM_TEXT(0xEE44);
    if (phase >= 0x29) {
        /* 1 boosting on the first lap; 2 (a mode of api 0.7.60 without `boost_start on`, boot.cpp) not, in every race
         * type: the free run's own flag (fn_1_36330, race type 3) cleared */
        if (sim_img_control(520) == 1)
            sim_s32(SIM_RULE, sim_g32(SIM_RULE) | 0x10u);
        else if (sim_img_control(520) == 2)
            sim_s32(SIM_RULE, sim_g32(SIM_RULE) & ~0x10u);
        want[n++] = SIM_TEXT(0x15E1E8);
        want[n++] = SIM_TEXT(0x9A5CC);
        want[n++] = SIM_TEXT(0x58694);
        want[n++] = SIM_TEXT(0x98230);
    }
    const uint32_t mgr = sim_g32(SIM_SIM_MANAGER);
    static const uint32_t lists[5] = {0x40, 0x44, 0x4C, 0x68, 0x74};   /* lists 10, 11, 13, 20, 23 */
    for (unsigned l = 0; l < 5; l++) {
        const uint32_t head = sim_g32(mgr + lists[l]);
        if (head == 0)
            continue;
        for (uint32_t node = sim_g32(head + 8); node; node = sim_g32(node + 8)) {
            const uint32_t fn = sim_g32(node);
            for (unsigned i = 0; i < n; i++)
                if (fn == want[i]) {
                    sim_s32(node + 20, sim_g32(node + 20) | 1u);
                    break;
                }
        }
    }
}

/* frame_replay.py `simgen` (sites_generator.py): the simulation's own generator seeded from the step (`run`: the running
 * steps before this one, the step itself in every race that never stood: race_step) */
static void simgen(uint32_t run)
{
    uint32_t shift = 0;
    if (sim_img_control(120) != 0 && sim_img_race(SIM_IMG_RACE_SIM_GENERATOR) != 0) {
        uint32_t x = sim_img_race(SIM_IMG_RACE_CPUSEED) ^ (run * 0x9E3779B9u);
        x ^= x >> 16;
        x *= 0x85EBCA6Bu;
        x ^= x >> 13;
        x *= 0xC2B2AE35u;
        x ^= x >> 16;
        sim_s32(SIM_IMG_SIM_GENERATOR, x);
        shift = SIM_IMG_SIM_GENERATOR - SIM_IMG_EXECUTABLE_GENERATOR;
    }
    sim_s32(SIM_IMG_SIM_GENERATOR_SHIFT, shift);
}

/* frame_checksum.py `checksum`: outside a session, or with control +216, the image's own ring entry */
static void image_checksum(void)
{
    if (sim_img_control(116) != 0 && sim_img_control(216) == 0)
        return;
    static const uint32_t skip_block[13] = SIM_BLOCK_SKIP_INIT, skip_prog[4] = SIM_PROGRESS_SKIP_INIT;
    uint32_t h = 0x811C9DC5u;
    const uint32_t n = sim_img_machine_n();
    uint32_t m = sim_g32(SIM_MACHINE_ARRAY);
    for (uint32_t i = 0; i < n; i++, m += SIM_IMG_MACHINE_SIZE) {
        for (uint32_t o = 0; o < SIM_IMG_MACHINE_SIZE; o += 4)
            if (!((skip_block[o >> 7] << ((o >> 2) & 31)) & 0x80000000u))
                h = (h ^ sim_g32(m + o)) * 0x01000193u;
        const uint32_t p = sim_g32(m + SIM_IMG_MACHINE_PROGRESS);
        for (uint32_t o = 0; o < 0x1FC; o += 4)
            if (!((skip_prog[o >> 7] << ((o >> 2) & 31)) & 0x80000000u))
                h = (h ^ sim_g32(p + o)) * 0x01000193u;
    }
    const uint32_t at = sim_img_control(120) != 0 ? sim_img_control(124) : sim_g32(SIM_CLOCK);
    sim_img_control_set(20, at);
    sim_s32(SIM_IMG_CHECKSUMS + ((at & 1023u) << 2), h);
}

/* frame_checksum.py `genlog`: the tests' log of the two generator words (kept only where the host says) */
static void genlog(void)
{
    if (sim_img_control(120) == 0 || sim_g32(SIM_IMG_IMAGE_LOGS) == 0)
        return;
    const uint32_t at = SIM_IMG_GENERATOR_LOG + ((sim_img_control(124) & (SIM_IMG_GENERATOR_LOG_STEPS - 1u)) << 3);
    sim_s32(at, sim_g32(SIM_IMG_EXECUTABLE_GENERATOR + sim_g32(SIM_IMG_SIM_GENERATOR_SHIFT)));
    sim_s32(at + 4, sim_g32(SIM_DATA(SIM_IMG_EFFECTS_GENERATOR_DATA)));
}

/* What the native step does not run of the frame's own flow: it stops on a state that would need it. The phases whose
 * steps it runs are the countdown (0x28), the race (0x29) and the two that follow a race's end: the results (0x2A,
 * race_result: fn_1_3A330's race-over answer 1) and the failed results (0x2B, fail_result: the answer -1, the time
 * limit). The frame's phase machine (fn_1_36B10, after the frame's tail) moves from one to the next and runs each
 * one's update (the phase table .data 0x5ABC: init, update, exit, name from phase 0x24), so a phase still to come is
 * one of these or none. Any other (the intro, the course view, the pilot points, "over", the ticket) stops. */
#define SIM_NEXT_PHASE (SIM_R + 0x14B8u)    /* .bss 0x50E8, a halfword: the phase fn_1_36B10 changes to, -1 none */
static int phase_run(int16_t p) { return p >= 0x28 && p <= 0x2B; }

int sim_race_handed_back(void) { return sim_g32(SIM_BSS(0x25BA0)) != 0; }

static void frame_flow_guard(void)
{
    const int16_t phase = (int16_t)sim_g16(SIM_PHASE), next = (int16_t)sim_g16(SIM_NEXT_PHASE);
    if (sim_race_handed_back())
        sim_missing("sim_race_step: the race has handed back to the menus (.bss 0x25BA0): what runs after it (the fade, "
                    "the scene's exit, the next scene) is not the race step");
    if (!phase_run(phase))
        sim_missing("sim_race_step: the countdown (0x28), the race (0x29) and the results (0x2A, 0x2B) only: the intro "
                    "and the phases after the results are not in the native step");
    if (next != -1 && (!phase_run(next) || next < phase))
        sim_missing("sim_race_step: the phase machine changes to a phase the native step does not run");
    if (sim_g32(SIM_RULE) & 0x800000u)
        sim_missing("sim_race_step: the game's own replay catch-up (rule 0x800000) is not in the native step");
}

/* The step proper: what the image's frame routine does in place of fn_1_37AA8's call of the simulation manager
 * (fn_1_407C at 0x37C14): stepclock, the manager's mute words, a mode's pause, rt_cam, the simulation's generator,
 * the walk, the generator log, the image's checksum, the step word; for a step that is not its frame's last, the race
 * clock as frame_entry.py `extra_on` counts it. The frame's last step's clock, its tail and the next frame's entry are
 * the frame function's own (fn_1_37AA8 and the phase machine, natively: stage 3's game loop), or sim_race_step's.
 * Returns 1 when the step stood (a mode's pause): the frame function must then not count the race clock for it (the
 * image's `done_ret` takes that count back). */
/* The memory a rollback never puts back (image/routines/untracked.py `untracked_write`, which the recomp's frame routine
 * runs on entry every frame before the network hook; its numbers through gen_facts.py, so the lists are one): the
 * control block's +0x700, the count then start, end pairs, read by the core's undo log when rollback starts. The sound
 * system's heap (both ADX players, their stream and decode buffers) and descriptor, the sound manager's variables, the
 * face board's variables, heap and descriptor, the file loader's state, then the HUD's presentation words, the sprite
 * pool, the rumble, the countdown movie's request and the lap list's highlight (the native form's list). Without it
 * (native until pausemenu) a practice's pause put the sound heap back every frame and the music repeated one stretch.
 * The caller writes it before every network hook (app_step.c). */
static uint32_t ut_os_heap(uint32_t id) { return sim_g32(SIM_UT_OS_HEAP_TABLE) + id * 12u; }
void sim_untracked_write(void)
{
    static const uint32_t manager[SIM_UT_MANAGER_N][2] = SIM_UT_MANAGER_INIT, rest[SIM_UT_REST_N][2] = SIM_UT_REST_INIT;
    _Static_assert(2 + SIM_UT_MANAGER_N + 4 + SIM_UT_REST_N <= SIM_UT_MAX, "untracked.py: more ranges than the list holds");
    uint32_t r[SIM_UT_MAX][2], n = 0;
    /* the sound heap: its cells' lowest start and highest end (both lists, +4 and +8), and its descriptor */
    uint32_t lo = 0, hi = 0, desc = 0;
    const uint32_t id = sim_g32(SIM_BSS(SIM_UT_SOUND_HEAP_ID));
    if (id <= 7) {
        desc = ut_os_heap(id), lo = 0xFFFF0000u, hi = 0;
        for (uint32_t list = 0; list < 2; list++) {
            uint32_t cell = sim_g32(desc + 4u + 4u * list);
            for (uint32_t left = SIM_UT_HEAP_CELLS - 1u; cell != 0 && left > 0; left--) {
                if (cell < lo)
                    lo = cell;
                const uint32_t end = cell + sim_g32(cell + 8u);
                if (end > hi)
                    hi = end;
                cell = sim_g32(cell + 4u);
            }
        }
        if (lo >= hi)
            lo = hi = desc = 0;
    }
    r[n][0] = lo, r[n][1] = hi, n++;
    r[n][0] = desc, r[n][1] = desc ? desc + 12u : 0, n++;
    for (unsigned k = 0; k < SIM_UT_MANAGER_N; k++)
        r[n][0] = SIM_BSS(manager[k][0]), r[n][1] = SIM_BSS(manager[k][1]), n++;
    /* the face board's variables, the file loader's state, its heap (none yet: empty) and its descriptor (-1: none) */
    r[n][0] = SIM_BSS(SIM_UT_FACE_VARS_LO), r[n][1] = SIM_BSS(SIM_UT_FACE_VARS_HI), n++;
    r[n][0] = SIM_BSS(SIM_UT_FILE_LOADER_LO), r[n][1] = SIM_BSS(SIM_UT_FILE_LOADER_HI), n++;
    const uint32_t heap = sim_g32(SIM_BSS(SIM_UT_FACE_HEAP));
    r[n][0] = heap, r[n][1] = heap ? heap + sim_g32(SIM_BSS(SIM_UT_FACE_HEAP_SIZE)) : 0, n++;
    const uint32_t face_id = sim_g32(SIM_DATA(SIM_UT_FACE_HEAP_ID));
    r[n][0] = face_id == 0xFFFFFFFFu ? 0 : ut_os_heap(face_id), r[n][1] = face_id == 0xFFFFFFFFu ? 0 : r[n][0] + 12u, n++;
    for (unsigned k = 0; k < SIM_UT_REST_N; k++)
        r[n][0] = SIM_BSS(rest[k][0]), r[n][1] = SIM_BSS(rest[k][1]), n++;
    for (uint32_t k = 0; k < n; k++) {
        sim_img_control_set(SIM_UT_LIST + 4u + 8u * k, r[k][0]);
        sim_img_control_set(SIM_UT_LIST + 8u + 8u * k, r[k][1]);
    }
    sim_img_control_set(SIM_UT_LIST, n);
}

/* The practice's pause as stood steps (port/native/menu/README.md "The pause as stood steps"; port/core rollback.h
 * StandRow): in a race whose race block says RACE_STANDS, a step whose row (any seat's, at the step's slot of the input
 * ring) has the stick byte STAND_MARK stands. The race must not change for it (the owner, 2026-11-16: "a pause must never
 * change the race"), so what the simulation takes from the step number it takes from the running steps instead: the
 * step less the steps before it that stood (STOOD_STEPS, which the core writes before every step from its ledger of the
 * rows: sim_running_steps), the step itself in every race that never stood and in every race without RACE_STANDS. */
static int stand_row_at(uint32_t step)
{
    const uint32_t slot = SIM_IMG_INPUTS + (((step & 1023u) * 30u) << 3);
    for (uint32_t seat = 0; seat < 30; seat++)
        if (sim_g8(slot + (seat << 3) + 1) == (uint8_t)SIM_IMG_STAND_MARK)
            return 1;
    return 0;
}
static int stands_on(void) { return sim_img_control(120) != 0 && sim_img_race(SIM_IMG_RACE_STANDS) != 0; }
uint32_t sim_running_steps(void)
{
    const uint32_t step = sim_img_control(124);
    return stands_on() ? step - sim_g32(SIM_IMG_STOOD_STEPS) : step;
}
/* A frame that stands for its relay (sim_step.h sim_frame_stands; the core's net::FrameStands: an online race's frame
 * that cannot be held, the countdown, the results, a watcher behind live, the frame that settles the race, whose official
 * frame is not here): as a stood
 * row's step, but with no row and no step: nothing of the race runs, STOOD 2 (the phase update and the race clock not made, the effects' generator
 * held as for a pause), and the step word, the stood steps' count, the mute words, the step's checksum and generator
 * log are not touched, so the next frame runs the same step as if this one had not been. Its sounds are let down by
 * the host (app_step.c, app_sound.c), not by the game's own stop. */
__thread int sim_frame_stands;   /* (per thread: the rollback worker's threads run steps, never a stand) */
/* the last step run stood on its row (STOOD 2): fn_1_36B10's phase update is not made in the frame after it, as the
 * game's own pause makes none (app-sites.tsv) */
int sim_row_stood(void)
{
    /* (a step stood on its row: only in the countdown or the race, of a race that can stand: a race handed back on a
     * stood step leaves the word at 2 for the next race's intro, whose phases must run. A frame that stands for its
     * relay: in every phase, this frame's STOOD 2 being its own. A watcher whose race is shown at once (no scene load)
     * stands at step 0, in the intro's last frame: with the phase change made there, its countdown began a step early
     * and every later step was the racers' two steps on: a headless TV's race differed from step 181) */
    if (sim_g32(SIM_IMG_STOOD) != 2)
        return 0;
    return sim_frame_stands || (stands_on() && (int16_t)sim_g16(SIM_PHASE) >= 0x28);
}

/* The game's own stop of the race's sounds (fn_1_A0C68) sent by a stood step and not yet undone by its restart
 * (fn_1_A0D20): the sound manager's channels stay shut until the restart, whatever the race does meanwhile. The stop and
 * the restart act on the sound manager's memory, which no undo or rewind puts back (README-rollback.md: untracked), so
 * this is the race's console-side state (SIM_INST), in real time: a jump of the practice (RETRY to the race's first
 * moment, a resume at once from an earlier moment) lands on a step whose step before was a running one, and the restart
 * is still owed. Until 12-09 the restart came only at a running step whose step before stood: after a RETRY within the
 * rewind's reach (the seek to the race's first moment and its resume at once) every sound effect of the race stayed
 * shut until the next pause's resume (retry-1: a player's report on 0.7.51/0.7.52). */
static SIM_INST int s_se_stopped;

int sim_frame_site(int extra)
{
    if (&portable_memory_rule == 0)
        sim_missing("sim_frame_site: the generated tree does not follow the memory rule yet");
    /* the simulation manager, made the current one as fn_1_37AA8 does before its call (fn_1_435C): the drawing's
     * managers (stage 3b) leave .bss 0xDAC at their own */
    const uint32_t mgr = sim_g32(SIM_SIM_MANAGER);
    sim_s32(SIM_TASKS, mgr);
    sim_rule_contact_clear();   /* (sim_rules_mode.c: this thread's contact flag is 0 between steps) */

    /* stepclock: the executable's frame counters from the step (the machines' bob and sway read them): from the running
     * steps, and in a step that stands on its row the last running step's, so the drawn sway a respawn takes its pose
     * from is the one the race had before the pause */
    const int local = sim_frame_stands && sim_img_control(120) != 0;   /* (a frame that stands for its relay) */
    const int row_stands = local || (stands_on() && stand_row_at(sim_img_control(124)));
    const uint32_t run = sim_running_steps();
    if (sim_img_control(120) != 0)
        for (unsigned i = 0; i < FRAME_COUNTERS_N; i++)
            sim_s32(frame_counters[i], 0x100000u + run - (row_stands ? 1u : 0u));
    /* replay: a frame of one step (K = 0) marks its last step for smooth.py */
    if (!extra)
        sim_img_control_set(460, 1);

    /* manager: the mute words (+488 this step was simulated before, +492 the highest step simulated + 1) */
    uint32_t again = 0;
    if (local)
        ;   /* (no step: the mute words stay the last step's) */
    else if (sim_img_control(120) == 0)
        sim_img_control_set(492, 0);
    else if (sim_img_control(124) < sim_img_control(492))
        again = 1;
    else
        sim_img_control_set(492, sim_img_control(124) + 1u);
    if (!local)
        sim_img_control_set(488, again);
    /* a step that stands on its row (the practice's pause): nothing of the race runs, not even the mode (its run counts
     * its runs), STOOD 2. At the pause's first step the game's own stop of the race's sounds (fn_1_A0C68, as its Start
     * calls it), and in every stood step its stop of the motors (fn_1_F7578, as its paused frame calls it); neither in a
     * step a practice runs again to show a moment (the mute word at SILENT) */
    const uint32_t modes = sim_img_modes();
    if (row_stands) {
        sim_s32(SIM_IMG_STOOD, 2);
        if (local)
            return 1;   /* (no step: nothing after it of a step's either) */
        if (sim_img_control(492) != 0xFFFFFFFFu) {
            const uint32_t step = sim_img_control(124);
            if (step == 0 || !stand_row_at(step - 1u))
                ((void (*)(void))sim_fn_host(SIM_TEXT(0xA0C68)))(), s_se_stopped = 1;
            ((void (*)(void))sim_fn_host(SIM_TEXT(0xF7578)))();
        }
        sim_s32(SIM_IMG_STOOD_STEPS, sim_g32(SIM_IMG_STOOD_STEPS) + 1u);   /* (the core writes it again before the next) */
    } else if (modes && sim_g32(modes + SIM_IMG_MODE_PAUSED) != 0) {
        sim_s32(SIM_IMG_STOOD, 1);
        if (!sim_host_mode)
            sim_missing("sim_race_step: a mode's pause and no host mode engine (sim_host_mode)");
        sim_host_mode();
    } else {
        sim_s32(SIM_IMG_STOOD, 0);
        /* the first running step after a pause's stood steps, or after the stop by any way (a RETRY's or a resume's jump
         * at once: s_se_stopped): the game's own restart of the race's sounds (fn_1_A0D20, as its resume fn_1_33A20
         * calls it: the sound manager's channels the stop shut, open again), so the engines come back; not in a step a
         * practice runs again to show a moment */
        {
            const uint32_t step = sim_img_control(124);
            if (sim_img_control(492) != 0xFFFFFFFFu && stands_on() &&
                (s_se_stopped || (step != 0 && stand_row_at(step - 1u))))
                ((void (*)(void))sim_fn_host(SIM_TEXT(0xA0D20)))(), s_se_stopped = 0;
        }
        if (sim_img_control(116) != 0) {
            rt_cam();
            sim_rule_specstep();   /* frame_replay.py `manager`: the spectator's choices into the cameras, every step */
        }
        simgen(run);
        /* the simulation manager: filter 1 in a step before its frame's last, with .data 0x3599C cleared. A practice's
         * step run again to show a moment (the core's mute word +492 at SILENT: practice_session.cpp ShowMoment and Extra,
         * never a relay's rollback, which keeps it at the highest step run + 1) runs whole, as the step ran the first time
         * (every step of a practice's race ran as its frame's last): so the moment shown after a jump forwards holds the
         * presentation the race had there (the effects, the course's animation, the burners), not one left behind by the
         * tasks a step before its frame's last leaves out (pausemenu: the memory of a moment shown against the same moment
         * played straight). Its sounds and rumble stay dropped by the mute word. */
        const int whole = extra && sim_img_control(492) == 0xFFFFFFFFu;
        uint32_t keep_3599c = 0;
        if (extra && !whole) {
            keep_3599c = sim_g32(DATA_3599C);
            sim_s32(DATA_3599C, 0);
        }
        const uint64_t w0 = sim_split_live ? sim_split_tsc() : 0;
        s_walk_shown = !extra;
        walk(mgr, extra && !whole ? 1u : (sim_g32(mgr + 20) & 0xFFu));
        s_walk_shown = 0;
        if (w0)
            sim_split_ticks[SIM_SPLIT_WALK] += sim_split_tsc() - w0;
        if (extra && !whole)
            sim_s32(DATA_3599C, keep_3599c);
    }
    genlog();
    const uint64_t c0 = sim_split_live ? sim_split_tsc() : 0;
    image_checksum();
    if (c0)
        sim_split_ticks[SIM_SPLIT_CHECKSUM] += sim_split_tsc() - c0;
    if (sim_img_control(120) != 0)                        /* net_step (sim_step writes the same word after) */
        sim_img_control_set(124, sim_img_control(124) + 1u);

    const int stood = sim_g32(SIM_IMG_STOOD) != 0;
    if (extra && !stood && (int16_t)sim_g16(SIM_PHASE) >= 0x29)   /* frame_entry.py `extra_on` */
        sim_s32(SIM_CLOCK, sim_g32(SIM_CLOCK) + 1u);
    return stood;
}

/* The presentation's race state: fn_1_37AA8's per-viewport pass (the presentation manager's list 10, fn_1_9A7BC ->
 * fn_1_9AD88 -> fn_1_9CC6C -> fn_1_9BBE4) calls fn_1_9AF80(object, 1, 0) for every object with an animation
 * (flag 0x40000) or a list (+0x38), before its drawing tests. With count 1 that call starts a triggered animation
 * (the viewport's frame from -1 to 0 when the viewport's machine is inside the trigger, fn_1_1FB80) and writes the
 * animation into the object's position, rotation and scale, which are the colliders of the next step's fn_1_15578:
 * course 41's gates close so (story41-1: the recomp starts them in frame 842, and seat 7 meets one at step 955). It
 * also sets the object's bit 0x800000. The viewport's slot and machine are fn_1_9C724's, as the presentation last
 * left them in .data 0x2A7E0 (+0x60 slot, +0x5C machine, +0x48 the rank bits): one viewport. Once a displayed frame,
 * after the race clock, as the frame function runs its presentation; not in sim_frame_site, whose caller runs the
 * game's own frame tail and presentation (stage 3a), so that the pass is not made twice. */
#define COURSE_HEADER_PTR SIM_BSS(0x3BE0)   /* lbl_1_bss_3BE0: +0x54 the objects (0x40 bytes each), +0x48 their count */
static void view_pass(void)
{
    const uint32_t hdr = sim_g32(COURSE_HEADER_PTR);
    if (hdr == 0)
        return;
    const uint32_t objs = sim_g32(hdr + 0x54), count = sim_g32(hdr + 0x48);
    if (objs == 0)
        return;                             /* fn_1_9CC6C: arg0 != 0 */
    for (uint32_t k = 0; k < count; k++) {
        const uint32_t o = objs + k * 0x40u;
        if ((sim_g32(o) & 0x40000u) != 0 || sim_g32(o + 0x38) != 0)
            ((void (*)(void *, int32_t, int32_t))sim_fn_host(SIM_TEXT(0x9AF80)))(sim_host(o), 1, 0);
    }
}

void sim_race_step(sim_arena *a, uint32_t step, void *ctx)
{
    (void)a, (void)step, (void)ctx;
    if (&portable_memory_rule == 0)
        sim_missing("sim_race_step: the generated tree does not follow the memory rule yet (port/native/sim/README.md, "
                    "\"What the generator emits\"; it defines portable_memory_rule when it does)");
    frame_flow_guard();
    const int extra = sim_step_extra != 0;
    const int stood = sim_frame_site(extra);
    if (extra)
        return;
    /* the race clock after the frame's last step: the frame function fn_1_37AA8's count, up to its top (`done_ret`
     * takes back the count of a step that stood) */
    const uint32_t clock = sim_g32(SIM_CLOCK);
    if (!stood && (int16_t)sim_g16(SIM_PHASE) >= 0x29 && clock < SIM_CLOCK_CAP)
        sim_s32(SIM_CLOCK, clock + 1u);

    view_pass();

    /* the frame's tail */
    sim_img_control_set(460, 0);
    for (unsigned i = 0; i < FRAME_COUNTERS_N; i++)        /* _prolog's main loop counts them once a pass */
        sim_s32(frame_counters[i], sim_g32(frame_counters[i]) + 1u);
    /* the frame's phase machine, once a displayed frame: the phase change (the countdown's exit and the race's init),
     * then the phase's update: the countdown's fn_1_39C60 (GO: the change to the race when the count is below 60),
     * the race's fn_1_3A330 (the timed rule's timer, the race-over test R+0xCC) */
    ((void (*)(void))sim_fn_host(SIM_TEXT(0x36B10)))();
    /* the next frame's entry: `racetasks` in a session (the no-pause rule flag, rt_cam) */
    if (sim_img_control(116) != 0) {
        if (sim_img_control(260) == 0)
            sim_s32(SIM_RULE, sim_g32(SIM_RULE) | 0x08000000u);
        rt_cam();
    }
}
