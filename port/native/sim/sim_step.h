/* sim_step.h: the native race step's entry (README.md, "The step entry").
 *
 *   sim_init(arena)   an arena already holding a race (sim_arena_load_snapshot, or the loader route): checks it,
 *                     makes it the sim's memory, builds the function table, arms the fault reporter
 *   sim_step(inputs)  one step: the seats' control records into the arena's input ring at the step's slot (as the
 *                     core's Rollback::UseInputs writes them), then the step itself on the sim's stack
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_STEP_H
#define SIM_STEP_H
#include <stdint.h>
#include "sim_arena.h"
#ifdef __cplusplus
extern "C" {
#endif

/* The presentation's tasks in their places in the step (stage 3b's gfx_presentation_task): a task of the simulation
 * manager the native step does not run as the sim (sim_frame.c's SKIP and EFFECTS rows) is offered to this hook, in
 * its place in the walk and under the walk's filter, as fn_1_407C would call it. The hook returns 1 when it ran the
 * task (the effects task then ran whole, its race-state clear with it), 0 when the task is not its own (the step then
 * skips it, and makes the effects' clear itself). Null (the default, and the comparison tools): every such task is
 * skipped. */
extern int (*sim_presentation_task)(uint32_t fn, uint32_t arg);
/* per-machine rollback (port/native/app/app_partial.cpp): the walk's call of the machines' task, 1 when the host ran it */
extern int (*sim_machines_task)(uint32_t mgr, uint32_t node, uint32_t arg, uint32_t filter);
/* The rivals' smoothing through rollbacks (port/core/src/rivals.h, the image's smooth.py; the host's app_step.c): the
 * walk calls sim_rivals_draw at the top of list 10 (the burner's, the first of the presentation's lists) in a step run
 * with the whole filter (a displayed frame's last), after the race's lists, where the image's smooth_hook drew: the host
 * moves each smoothed rival's drawn place there, and the burner, the effects and the shadows follow it (their sites read
 * the seat's record at SIM_IMG_SMOOTH: sim_rules_picture.c). Null (the default): nothing. */
extern void (*sim_rivals_draw)(void);

#define SIM_RECORD 6  /* a seat's control record (protocol/formats.md 1) */

typedef struct sim_inputs {
    uint32_t step;                    /* the step about to run: the arena's step word must say the same */
    uint32_t seats;                   /* bit i: seat i's record is given (the replay's player seats) */
    uint8_t record[30][SIM_RECORD];   /* by seat */
    uint32_t extra;                   /* 1: not its frame's last step (a re-simulation's: the task filter 1, no frame
                                         tail); 0: a frame's last or only step, as every step of a straight playback */
} sim_inputs;

int sim_init(sim_arena *a);
void sim_step(const sim_inputs *in);

/* The step body sim_step runs: the native race step (sim_race_step), or a test's own (the comparison tool's
 * reference and broken bodies run through the same entry: input ring, stack switch, step word). */
typedef void (*sim_step_body)(sim_arena *a, uint32_t step, void *ctx);
void sim_step_with(const sim_inputs *in, sim_step_body body, void *ctx);
/* sim_step_with on the caller's stack (no switch to the sim stack's top): for a caller already on the sim stack */
void sim_step_here(const sim_inputs *in, sim_step_body body, void *ctx);
/* The step proper at fn_1_37AA8's simulation-manager call (0x37C14), the game's own frame tail kept (sim_frame.c);
 * extra: not its frame's last step. Returns 1 when the step stood (a mode's pause). */
int sim_frame_site(int extra);
/* the practice's pause as stood steps (sim_frame.c): the running steps before the step about to run (the step itself in
 * every race that never stood), and whether the last step run stood on its row */
uint32_t sim_running_steps(void);
int sim_row_stood(void);
/* 1: this frame's step stands for its relay (sim_frame.c; set by app_step.c from the core before the frame's step) */
extern __thread int sim_frame_stands;
/* the memory a rollback never puts back, written into the control block's +0x700 (untracked.py's list; sim_frame.c):
 * before every network hook, as the recomp's frame routine writes it on entry */
void sim_untracked_write(void);

/* The native race step: what the image's frame routine does for one step (the race map 2.1-2.3; port/image
 * routines frame_entry, frame_replay, frame_tasks, netframe, standin_*), then the simulation manager's tasks by
 * the task manager fn_1_407C with the step's filter. */
void sim_race_step(sim_arena *a, uint32_t step, void *ctx);
/* 1 once the game has started to leave the race (.bss 0x25BA0, which every way out sets with the scene to go to,
 * .bss 0x53F4: the results' menu, a retry, the pause menu's quit): the race has handed back to the menus. No race
 * step follows it: sim_race_step stops on one, so a caller checks this after each step and stops cleanly there. */
int sim_race_handed_back(void);

/* Task i of the native step's task policy (sim_frame.c): its name, the calls run and the time stamp counter's ticks
 * they took. The ticks and calls are 0 unless the library was built with SIM_TASK_TIMERS (a measuring build). */
uint64_t sim_frame_task_time(unsigned i, const char **name, uint64_t *calls);

/* (render1-vk41) The game thread's frame split (APP_FRAME_TIMES's game-split columns, app/app_main.c; a measure, off by
 * default): app_step.c sets sim_split_live around the shown race's steps on the game thread only while APP_FRAME_TIMES
 * is on; while it is set the walk adds the time stamp counter's ticks of each task call to its group here (two counter
 * reads a task call, none a draw), the walk's whole and the image's checksum. The app takes and zeroes them once a
 * frame. Nothing reads a clock while it is 0 (every other thread, every run without the measure). Changes nothing. */
enum {
    SIM_SPLIT_AI,          /* EnemyTotalControlMain, the CPU driver */
    SIM_SPLIT_MACHINES,    /* CarCalc (fn_1_83858, a call a machine; per-machine rollback's batch at the first) */
    SIM_SPLIT_CARUPDATE,   /* CarUpdate */
    SIM_SPLIT_OBJECTS,     /* PhysObjCalc */
    SIM_SPLIT_COURSE,      /* BackGroundCalc, StageCalc */
    SIM_SPLIT_REPLAY,      /* the replay's record (and its playback) */
    SIM_SPLIT_OTHER,       /* the other sim tasks (countdown, status check, Starter, the ghost, the counter) */
    SIM_SPLIT_PRESENT,     /* the presentation's tasks in the walk (sim_presentation_task: cameras, effects, sounds, burners) */
    SIM_SPLIT_WALK,        /* the walk, whole (the groups above and the walk's own) */
    SIM_SPLIT_CHECKSUM,    /* the image's checksum */
    SIM_SPLIT_N
};
extern __thread int sim_split_live;
extern __thread uint64_t sim_split_ticks[SIM_SPLIT_N];
static inline uint64_t sim_split_tsc(void)
{
#if defined(__x86_64__) || defined(_M_X64)
    return __builtin_ia32_rdtsc();
#elif defined(__aarch64__)
    uint64_t v;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
    return v;
#else
    return 0;
#endif
}

/* The arena's step word (the data window's control block): the step about to run. */
uint32_t sim_step_word(const sim_arena *a);

#ifdef __cplusplus
}
#endif
#endif
