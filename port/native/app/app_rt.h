/* app_rt.h: what the native program's SDK layer (app_os.c, app_dvd.c, app_hw.c, app_sound.c) shares.
 *
 * The game's code calls the SDK with host pointers (the memory rule: calls keep host pointers as arguments) or, where
 * the decomp declares an address as u32, with the guest address. The arena's window is 4 GiB at a 4 GiB boundary, so
 * both have the guest address as their low 32 bits: every SDK entry here takes such arguments as uintptr_t and
 * reads the arena through app_g (guest address -> host bytes, big-endian as the console's). A pointer outside the
 * window (a string literal of the native program) is used as it is (app_hostp).
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_RT_H
#define APP_RT_H
#include <stdint.h>
#include "sim_arena.h"
#ifdef __cplusplus
extern "C" {
#endif

extern __thread sim_arena *app_arena;   /* per thread (the rollback worker's: app_worker.cpp) */

static inline uint32_t app_ga(uintptr_t p) { return (uint32_t)p; }  /* the guest address of an argument */
static inline uint8_t *app_g(uint32_t guest) { return app_arena->bias + guest; }
static inline uint8_t *app_hostp(uintptr_t p)
{
    const uintptr_t b = (uintptr_t)app_arena->bias;
    if (p >= b && p - b < 0x100000000ull)
        return (uint8_t *)p;
    if (p < 0x100000000ull)
        return app_g((uint32_t)p);
    return (uint8_t *)p;
}
static inline uint32_t app_r32(uint32_t g) { return sim_ld32(app_g(g)); }
static inline uint16_t app_r16(uint32_t g) { return sim_ld16(app_g(g)); }
static inline void app_w32(uint32_t g, uint32_t v) { sim_st32(app_g(g), v); }
static inline void app_w16(uint32_t g, uint16_t v) { sim_st16(app_g(g), v); }

/* Main memory written where the console's GPU reads it next (the game's cache stores, the devices' DMA): the drawing
 * tells Aurora (port/native/gfx gfx_dev.c, GFX_TEX_WRITES) */
void gfx_mem_written(uint32_t addr, uint32_t size);
void gfx_worker_writes(int on);   /* gfx.h: a worker thread runs (1) or has ended (0) */
void gfx_tex_hold(uint32_t addr, uint32_t size);     /* gfx.h: a texture the game's thread writes after its draw, held */
void gfx_tex_unhold(uint32_t addr, uint32_t size);   /* gfx.h: let go */

/* A guest function pointer (a retail code address) called natively, or 0 for none. */
#include "sim_fntab.h"
sim_fn_any sim_fn_host(uint32_t retail);
uint32_t sim_fn_guest(sim_fn_any fn);
/* A callback argument: a retail code address (read from memory, main memory's range) or a native function pointer
 * (the program is linked without PIE, so its code is below 4 GiB too: the range tells them apart) */
static inline sim_fn_any app_fn(uintptr_t cb)
{
    if (!cb)
        return 0;
    if (cb >= 0x80000000u && cb < 0x81800000u)
        return sim_fn_host((uint32_t)cb);
    const uintptr_t b = (uintptr_t)app_arena->bias;
    if (cb >= b && cb - b < 0x100000000ull)
        return sim_fn_host((uint32_t)cb); /* a host pointer into the window at a code address */
    return (sim_fn_any)cb;
}

/* The virtual clock: the console's time base (bus clock / 4 = 40.5 MHz), advanced by the frame loop and a little
 * by every read, so a wait on the clock ends (app_os.c). */
#define APP_TIMER_HZ 40500000u
uint64_t app_time(void);
void app_time_advance(uint64_t ticks);
/* The clock an AID interrupt reads (app_sound_field): from app_time_at_interrupt(t) to app_time_at_interrupt(0), OSGetTick
 * and OSGetTime read t (and the little by every read) instead of the frame loop's clock, which is the field's end. */
void app_time_at_interrupt(uint64_t t);

/* The frame loop's per-frame work, called from VIWaitForRetrace (app_main.c). */
void app_frame(void);
void app_card_frame(void);   /* app_card.c: the card's callbacks, once a frame */
void app_card_race_saves(int on);   /* app_card.c: this race's game data is the player's save, loaded by the game's card
                                     * code: the game's save after its results is taken (0 at every race's set-up) */
int app_card_save_held(void);       /* ... 1: the results' save step waits (app-sites.tsv, fn_1_14C9A0) */

/* Logging: APP_LOG=1 prints the SDK calls the program meets the first time. */
extern int app_verbose;
void app_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void app_once(const char *what);
/* the machine table's mapping at 0x23800000 kept equal to the main memory it maps (app_os.c): the host stored
 * [addr, addr + size); the frame's check for the game's own stores */
void app_os_mapping_written(uint32_t addr, uint32_t size);
void app_os_mapping_sync(void);
void app_os_mapping_report(void);
void app_stack_words(void); /* the stack's return-address words to stderr (app_os.c) */
/* the window's watchdog (app_watch.c, Windows): a second without the window's messages taken is written into the log
 * with the window thread's stack; app_watch_doing names the long work the thread is in (a literal, NULL none) */
void app_watch_start(void *hwnd);
void app_watch_pumped(void);
void app_watch_doing(const char *what);
/* the arena as it is now (app_main.c): main memory PREFIX.ram (0x80000000, 24 MiB, a recomp .ram dump's form), the locked
 * cache PREFIX.l1 (0xE0000000, 16 KiB), the data window PREFIX.win (0x81800000, 384 KiB), and for the comparisons of a
 * whole start (app_fresh.c) the locked cache's whole window PREFIX.lc (256 KiB), the hardware page PREFIX.hw
 * (0xCC000000, 64 KiB) and ARAM PREFIX.aram (16 MiB, once the sound has it) */
void app_dump_arena(const char *prefix);
/* a race in this process from the boot's state (app_fresh.c): kept at the boot's first title request, put back at a
 * later one whose race is in this process */
void app_fresh_take_game(void);
void app_fresh_put_game(void);
int app_fresh_put_cars(void);   /* the car data put back to the disc's (1), or nothing kept yet (0) */
void app_fresh_take_heap(void);
void app_fresh_put_heap(void);
int app_fresh_put_done(void);
__attribute__((noreturn)) void app_fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#ifdef __cplusplus
}
#endif
#endif
