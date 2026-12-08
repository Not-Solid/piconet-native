/* sim_arena.h: the arena, the one block of memory the native sim reads and writes (README.md, "The arena").
 * Guest address a is at ppc_mem_bias + a (sim_mem.h). The window is 4 GiB of reserved address space; these parts
 * of it are committed, at their guest addresses:
 *
 *   SIM_ARENA_RAM     0x80000000  24 MiB  main memory: main.rel and its .data/.bss, the heaps (machines, progress
 *                                         records, CPU blocks, the course file, racing lines, collision trees)
 *   SIM_ARENA_WINDOW  0x81800000  384 KiB the image's data window: control block, checksum ring, input rows, race block
 *   SIM_ARENA_LC      0xE0000000  256 KiB the locked cache (16 KiB on the console; the recomp maps 256): the maths area and the collision work area
 *   SIM_ARENA_STACK   0x90000000  1 MiB   the sim's own stack (not a retail range): sim_call_on_stack
 *   SIM_ARENA_INST    0x90200000  4 KiB   the instance page (sim_mem.h): main.rel's and the other modules' section
 *                                         tables, which the game's code reads at every global of a module. Host
 *                                         words, no console range and no race state: outside the undo log, the
 *                                         snapshots and the replays; a worker's arena takes the game's at a job's
 *                                         start (sim_arena_inst_into)
 *   SIM_ARENA_CARDATA 0x23800000  24 KiB  the machine table (cardata.lz): main.rel's prolog fn_1_95C loads it below the
 *                                         arena's top in main memory and maps it here with a BAT; the race reads it
 *                                         here (fn_1_82EDC, fn_1_14F6F8). The snapshot fills it from main memory and
 *                                         it is then read only (a write would fault: the two copies cannot differ)
 *   SIM_ARENA_PRES    0x81A00000  38 MiB  presentation memory (the menu's and the Garage's drawing data: port/native/menu
 *                                         menu_pres.c): no heap of the game's lies here, so no mode change, course switch,
 *                                         snapshot or restore of the race touches it. The GPU reads it as main memory
 *                                         (physical 0x01A00000..0x04000000: GX's addresses are 26 bits, so the part ends at 64 MiB and grows down: CP's array
 *                                         bases and the FIFO's words are masked to 0x03FFFFFF, gfx_dev.c); no step
 *                                         reads it. One block shared by every arena of the process (sim_os_reserve_shared:
 *                                         the same bytes at the same guest address in each race and the Garage's
 *                                         instance; app/README-instances.md), zeroed once at the first arena's opening
 *   SIM_ARENA_HWREGS  0xCC000000  64 KiB  the hardware registers (CP, PE, VI, PI, MI, DSP, DI, SI, EXI, AI) and the
 *                                         write-gather pipe at 0xCC008000 (GXWGFifo): a sink. The GX commands a step's
 *                                         own code sends (Lightning's scenery step sets a viewport through fn_1_5948,
 *                                         GXSetViewport fn_80038DE8) go to the GPU's FIFO on the console, which no race
 *                                         state reads; here they land in a page nothing reads (presentation, stage 3's;
 *                                         the app's direct register accesses land here too)
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_ARENA_H
#define SIM_ARENA_H
#include <stdint.h>
#include <stddef.h>
#include "sim_mem.h"
#ifdef __cplusplus
extern "C" {
#endif

#define SIM_ARENA_RAM 0x80000000u
#define SIM_ARENA_RAM_SIZE 0x01800000u
#define SIM_ARENA_WINDOW 0x81800000u
#define SIM_ARENA_WINDOW_SIZE 0x00060000u
#define SIM_ARENA_LC 0xE0000000u
#define SIM_ARENA_LC_SIZE 0x00040000u  /* the recomp's window: 256 KiB, the console's cache 16 KiB of it */
#define SIM_ARENA_STACK 0x90000000u
#define SIM_ARENA_STACK_SIZE 0x00100000u
_Static_assert(SIM_ARENA_INST >= SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE + 0x00100000u, "a gap above the stack's top");
#define SIM_ARENA_CARDATA 0x23800000u
#define SIM_ARENA_CARDATA_SIZE 0x00006000u
#define SIM_ARENA_PRES 0x81A00000u
#define SIM_ARENA_PRES_SIZE 0x02600000u
/* the top 2 MiB + 64 KiB of it: the GPU side's own (gfx_dev.c, "Worker textures held at their frame": the two JPEG
 * buffers' 16 copies each, 2 MiB, and the small textures held at a module's link, app_module.c); menu_pres.c below it */
#define SIM_ARENA_PRES_GPU (SIM_ARENA_PRES + SIM_ARENA_PRES_SIZE - SIM_ARENA_PRES_GPU_SIZE)
#define SIM_ARENA_PRES_GPU_SIZE 0x00210000u
_Static_assert(SIM_ARENA_PRES + SIM_ARENA_PRES_SIZE <= 0x84000000u, "the GPU reads the part: physical 64 MiB at most");
_Static_assert(SIM_ARENA_PRES >= SIM_ARENA_WINDOW + SIM_ARENA_WINDOW_SIZE, "the part lies above the data window");
#define SIM_ARENA_HWREGS 0xCC000000u
#define SIM_ARENA_HWREGS_SIZE 0x00010000u
#define SIM_ARENA_LOW 0x00000000u       /* guest 0..64 KiB: read-only zeros (SIM_PA, Dolphin's unmapped read) */
#define SIM_ARENA_LOW_SIZE 0x00010000u
/* __OSArenaHi (GFZE01 symbols.txt, .sbss): fn_1_95C sets it to the table's place in main memory, and nothing lowers
 * it again before a race; the first name word (machine 40's word 0, at +40 * 0xB4) proves the table is there */
#define SIM_OS_ARENA_HI 0x801A6790u
#define SIM_CARDATA_NAME0 0x23801CE0u

typedef struct sim_arena {
    uint8_t *bias;    /* host address of guest 0 (= ppc_mem_bias while this arena is the active one) */
    uint32_t module;  /* main.rel's header (the module list's first entry), 0 before a load */
} sim_arena;

/* The calling thread runs the rollback worker's steps (app/app_worker.cpp): its memory base is its own arena's, and the
 * host's devices a step reaches take its own state or none (the clock, the interrupts' word, the drawing's pipe and
 * GPU, the texture writes told to Aurora). Per thread (`__thread`, the same spelling in C and C++). */
extern __thread int sim_on_worker;

/* Reserves the window and commits the parts, zeroed. 0 on success; -1 with a message on stderr. */
int sim_arena_open(sim_arena *a);
void sim_arena_close(sim_arena *a);
/* Makes a the arena the sim's code reads (sets ppc_mem_bias). */
void sim_arena_use(const sim_arena *a);
/* Copies the running arena's instance page (SIM_ARENA_INST) into the arena at `bias`. */
void sim_arena_inst_into(uint8_t *bias);

SIM_INLINE uint8_t *sim_at(const sim_arena *a, uint32_t guest) { return a->bias + guest; }
SIM_INLINE uint32_t sim_r32(const sim_arena *a, uint32_t guest) { return sim_ld32(a->bias + guest); }
SIM_INLINE uint16_t sim_r16(const sim_arena *a, uint32_t guest) { return sim_ld16(a->bias + guest); }
SIM_INLINE uint8_t sim_r8(const sim_arena *a, uint32_t guest) { return a->bias[guest]; }
SIM_INLINE void sim_w32(const sim_arena *a, uint32_t guest, uint32_t v) { sim_st32(a->bias + guest, v); }
/* 1 when [guest, guest + size) lies inside one committed part. */
int sim_arena_has(uint32_t guest, uint32_t size);

/* The snapshot route: the arena from a dump of the recomp's memory, the core's debug.dump files
 * (PREFIX.ram: main memory, PREFIX.l1: the locked cache, PREFIX.win: the data window; port/core/src/instruments.cpp).
 * Then main.rel's sections are read from its header (sim_rel_section). 0 on success, -1 with a message. */
int sim_arena_load_snapshot(sim_arena *a, const char *prefix);
/* main.rel's section addresses from its header in the arena, into sim_rel_section (sim_mem.h). */
int sim_arena_read_sections(sim_arena *a);

/* Runs fn(arg) on the sim's stack (inside the window, so a local's address is a guest address). */
void sim_call_on_stack(void *stack_top, void (*fn)(void *), void *arg);
SIM_INLINE void *sim_stack_top(const sim_arena *a) { return a->bias + SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE - 64; }

/* Stops the process with a message naming what is missing: the loud stubs (sim_stubs.c) and every place the
 * framework has no code yet end here. Never returns. */
__attribute__((noreturn)) void sim_missing(const char *what);

#ifdef __cplusplus
}
#endif
#endif
