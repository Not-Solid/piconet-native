/* sim_inst.h: the race's host state, and the game thread's two races (port/native/app/README.md, "Two races at once").
 *
 * A race is an arena (its window and bias) and the host's statics its run reads and writes: the OS's clock and alarms,
 * the devices, the sound hardware, the sim's rule state, the tree's own host globals. Those statics sit in one linker
 * section, SIM_INST: a race not running keeps a copy of it, and switching races copies the section out and the other
 * race's in (sim_inst_save, sim_inst_load). The tree's units put all their host data there (the generator's portable.h,
 * SIM_INST_UNIT); host files mark their per-race statics with SIM_INST. What is the process's (the window, input, the
 * menu, Aurora, the sound device, the core) is left out and shared.
 *
 * Each race runs on its own sim stack, as a coroutine of the one game thread: sim_ctx_make lays a stack out to start
 * `entry(arg)` at the first switch to it, sim_ctx_switch saves the callee-saved registers and the stack pointer of the
 * running side and takes the other's (on Windows the thread's stack bounds go with them, sim_ctx_bounds).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_INST_H
#define SIM_INST_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* SIM_INST is thread-local (~/projects/inst-threads/DESIGN.md, piece A): each thread has its own copy of the section, so
 * an instance can run on a thread of its own while the game's thread runs its own races. The game's thread still copies
 * ITS copy out and in at a switch of its races (sim_inst_save/_load work on the running thread's copy). The section
 * keeps the members together in every thread's TLS block: Linux a TLS section "pinstt" (its place in a thread's block
 * found through a marker alone in "pinsttm": sim_arena.c), Windows ".tls$PINST_M" between the markers of
 * ".tls$PINST_A" and ".tls$PINST_Z" (the linker sorts the .tls$ parts by name, all before the C runtime's .tls$ZZZ).
 * An extern declaration of a member says __thread too (the link refuses a mismatch). */
#if defined(_WIN32)
#define SIM_INST_SECTION ".tls$PINST_M"
#else
#define SIM_INST_SECTION "pinstt"
#endif
#define SIM_INST __thread __attribute__((section(SIM_INST_SECTION)))
/* the same for the tree's host objects (the decomp's globals with no place in the arena, a function's statics): the
 * generator (portable/memrule.py host_object_mark) writes it at each declaration of one */
#define SIM_HOST_OBJ __attribute__((section(SIM_INST_SECTION))) _Thread_local

/* What the code of a step may keep outside the arena (README.md, "A step's host data"). A step runs on the game's
 * thread and, at the same time, on the rollback worker's threads over arenas of their own (port/native/app
 * app_worker.cpp), and the game's thread copies SIM_INST out and in under them when it switches races. So SIM_INST is
 * the game thread's: the console around a race (its clock, devices, sound), which no step run again reaches. A step's
 * own host data is one of:
 *   - the arena's: what belongs to the race the step runs is read through ppc_mem_bias, the running thread's own
 *     (main.rel's and the other modules' section tables: SIM_ARENA_INST, sim_arena.h);
 *   - SIM_THREAD: scratch of one call chain, the running thread's own (a flag a caller sets for its callee, a byte a
 *     rule hands the game by pointer);
 *   - a cache of a value that is the same in every arena, written with the same value by whoever comes first (the
 *     generated tree's SIM_STR_AT: a string literal's offset in its module's data, section pstr);
 *   - a table written at set-up only, before any step, and read after.
 * tools/hostdata.py holds the step's objects (the tree, sim/, ppc/) to that at every build: a writable symbol there is
 * thread-local, in pstr, or a row of step-host-data.tsv with its kind and reason; app_audit.c holds a run to it. */
#define SIM_THREAD __thread
/* a tree unit's host data, all of it (the generator's portable.h names this once, at its top). Not thread-local yet (a
 * pragma cannot make data thread-local): its sections are plain, copied out and in with the thread-local part by the
 * game's thread (DESIGN.md piece A2 marks each of the tree's host objects instead) */
/* (the zeros in a section of their own: one section cannot hold both kinds) */
#if defined(_WIN32)
#define SIM_INST_UNIT _Pragma("clang section bss=\".pinsb$m\" data=\".pinst$m\"")
#else
#define SIM_INST_UNIT _Pragma("clang section bss=\"pinstb\" data=\"pinst\"")
#endif

/* the state's bytes in this process: their count, and a copy of them out of their places or into them */
uint32_t sim_inst_size(void);
void sim_inst_save(uint8_t *to);
void sim_inst_load(const uint8_t *from);
/* p is in the state; the state's parts are where they should be (a zero part and a data part inside it) */
int sim_inst_holds(const void *p);
int sim_inst_check(void);

/* a context: the stack pointer it stopped at (in its own stack), and on Windows its stack's bounds */
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define SIM_CTX_TSAN 1   /* (a TSan build, FASTBUILD_SANITIZE=thread: each context a fiber of TSan's, sim_arena.c) */
#endif
#endif
typedef struct sim_ctx {
    void *sp;
    void *stack_lo, *stack_hi;
#ifdef SIM_CTX_TSAN
    void *fiber;
#endif
} sim_ctx;
/* `c` ready to start entry(arg) on the stack [lo, hi) at the first sim_ctx_switch to it; entry never returns */
void sim_ctx_make(sim_ctx *c, void *lo, void *hi, void (*entry)(void *), void *arg);
/* the running side stops into `from` and `to` goes on where it stopped */
void sim_ctx_switch(sim_ctx *from, sim_ctx *to);

#ifdef __cplusplus
}
#endif
#endif
