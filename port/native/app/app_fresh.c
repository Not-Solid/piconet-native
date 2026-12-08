/* app_fresh.c: a race started in this process (the menu's Solo race, a race of the lobby) begins from the state a fresh
 * boot into it would give it (app/README.md, "A race in this process starts as a fresh boot's").
 *
 * Every Piconet race, the recomp's and a launch file's start of the native program, online, practice and replays,
 * starts from a fresh boot. A race in this process followed the demo (or another race), and the game does not clear
 * the state its races are built from: on a console a race after another starts from what the last one left too (the
 * game's own behaviour). The case that showed it: the course-spline workspace (fn_1_14F04: *0x801A66CC + 0x1B0, in the
 * locked cache) is filled by fn_1_17920 only in the fields the segment's kind uses, and fn_1_8A1B4 copies 0x80 bytes
 * of it into every progress record, so a course-1 race after a course-3 demo raced with course 3's P+0x3C/+0x40
 * (80.0, 60.0), its checksum different from step 0 (two players who had watched different demo races desynced).
 *
 * So the race starts from the boot's own bytes of the state the game keeps between races, kept at the boot's first
 * title request (the moment every boot sets its first race up, the launch file's and the demo's alike):
 *   - main.rel's .data and .bss (the game's state: the race block R, the setting table, the game-state blocks, the
 *     cameras', the effects' generator, the stage clock, the mode machine's words), the locked cache (the maths
 *     and course-spline work area) and the car data (the disc's, as fn_1_95C loads it at the boot: a race's stat pack
 *     is laid over it and outlives the race): kept before that request's set-up, put back at a later request whose
 *     race is in this process, before the core is entered again for it (app_fresh_take_game, app_fresh_put_game);
 *   - the mode heap (heap 1, made again from the same base by fn_1_451C at each title request: its own first cells
 *     and one free cell): the bytes a race's allocations find, kept and put back right after fn_1_451C
 *     (app_fresh_take_heap, app_fresh_put_heap).
 * The game's own steps between then and the set-up run again on those bytes as at the boot: the title's sound start
 * and the save's defaults (app_direct.c; app_fresh_put_done). main.dol's state (the SDK's and the middleware's: the OS,
 * GX, the AX voices, CRI, the pads) is not put back: it is the host's live hardware state, and no race state is kept
 * there but the executable's generator, which the image's shuffle writes at every frame up to the race.
 * Tests: APP_FRESH=off keeps nothing (each race starts from what the last one left, as before native/fresh).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdlib.h>
#include <string.h>

#include "app_disc.h"
#include "app_races.h"
#include "app_rt.h"
#include "gfx.h"
#include "sim_arena.h"
#include "sim_image.h"
#include "sim_os.h"

#define OS_HEAP_TABLE 0x801A6744u   /* OSAlloc's heap table: 12 bytes a heap (size, free cells, allocated cells) */
#define MODE_HEAP SIM_BSS(0x71670)  /* the mode heap's handle, fn_1_451C's result as app_direct.c stores it */
#define GAME_DATA (SIM_MAIN_REL + SIM_REL_DATA)   /* main.rel's .data, then its .bss */

static int s_off = -1;
static SIM_INST uint8_t *s_game, *s_lc, *s_cars, *s_heap;
static SIM_INST uint32_t s_game_size, s_cell, s_size;
static SIM_INST int s_put;   /* the game's state was put back at this title request */

static int off(void)
{
    if (s_off < 0) {
        const char *e = getenv("APP_FRESH");
        s_off = e && !strcmp(e, "off");
    }
    return s_off;
}

/* main.rel's .data and .bss: [GAME_DATA, the .bss's end) (the module's header +0x20: the .bss size) */
static uint32_t game_size(void) { return SIM_BSS(0) + app_r32(SIM_MAIN_REL + 0x20) - GAME_DATA; }

/* (the copy is host work of its own, app_disc_work: off the game thread for a background race) */
typedef struct keep_job {
    const uint8_t *from;
    uint32_t size;
    uint8_t *p;
} keep_job;
/* (whole pages, given back whole at the race's free: sim_os_pages, a race's big buffers; main.rel's copy is 15.75 MiB a
 * race, made on the I/O thread, whose C library heap kept it after its free: mem-1) */
static void keep_now(void *arg)
{
    keep_job *j = (keep_job *)arg;
    if ((j->p = sim_os_pages(j->size)) != NULL)
        memcpy(j->p, j->from, j->size);
}

static void *keep(uint32_t at, uint32_t size)
{
    keep_job j = {app_g(at), size, NULL};
    app_disc_work(keep_now, &j);
    if (!j.p)
        app_fail("fresh: no memory to keep 0x%X bytes of the boot's state", size);
    return j.p;
}

void app_fresh_take_game(void)
{
    if (s_game || off())
        return;
    s_game_size = game_size();
    s_game = keep(GAME_DATA, s_game_size);
    s_lc = keep(SIM_ARENA_LC, SIM_ARENA_LC_SIZE);
    s_cars = keep(SIM_CAR_DATA, SIM_CAR_DATA_SIZE);
}

/* the car data as the loader left it (the disc's): a race's stat pack is laid over it (port/core stat_pack.cpp) and
 * stays when the race ends, and the next race's pack is laid only where it has values, its seats' rows read the disc's
 * blocks from it (const_pack.cpp). Also before a demo race's own pack is laid (app_direct.c app_demo_pack: the main
 * page's Stats), so a pack laid before leaves nothing. 1 put, 0 nothing kept yet (the table is the boot's still). */
int app_fresh_put_cars(void)
{
    if (!s_cars)
        return 0;
    memcpy(app_g(SIM_CAR_DATA), s_cars, SIM_CAR_DATA_SIZE);
    gfx_mem_written(SIM_CAR_DATA, SIM_CAR_DATA_SIZE);
    app_os_mapping_written(SIM_CAR_DATA, SIM_CAR_DATA_SIZE);   /* (the view the game reads it by, 0x23800000) */
    return 1;
}

void app_fresh_put_game(void)
{
    if (!s_game)
        return;
    if (game_size() != s_game_size)
        app_fail("fresh: main.rel's .data and .bss changed size");
    memcpy(app_g(GAME_DATA), s_game, s_game_size);
    gfx_mem_written(GAME_DATA, s_game_size);   /* (as a DMA: the GPU's copies of main memory follow) */
    memcpy(app_g(SIM_ARENA_LC), s_lc, SIM_ARENA_LC_SIZE);
    app_fresh_put_cars();
    s_put = 1;
    /* the race's tables (the archive table, its car objects, its task lists) are the boot's again: every handle the
     * menu kept into them dies (README-instances.md, "Handles with owners") */
    app_inst_new_epoch();
}

/* the mode heap as fn_1_451C leaves it: one free cell, after the cells it took for itself; its memory, those cells and
 * the free one, [*lo, *hi); -1 otherwise */
static int mode_heap(uint32_t *lo, uint32_t *hi)
{
    const uint32_t table = app_r32(OS_HEAP_TABLE), heap = app_r32(MODE_HEAP);
    if (table < SIM_ARENA_RAM || table >= SIM_ARENA_RAM + SIM_ARENA_RAM_SIZE || heap > 15)
        return -1;
    const uint32_t free = app_r32(table + 12 * heap + 4), size = free ? app_r32(free + 8) : 0;
    if (free < SIM_ARENA_RAM || app_r32(free + 4) != 0 || size > SIM_ARENA_RAM + SIM_ARENA_RAM_SIZE - free)
        return -1;
    *lo = free, *hi = free + size;
    uint32_t c = app_r32(table + 12 * heap + 8);
    for (int k = 0; c != 0; k++, c = app_r32(c + 4)) {
        if (k == 64 || c < SIM_ARENA_RAM || c >= free)
            return -1;   /* (taken cells only below the free one, as fn_1_451C leaves them) */
        if (c < *lo)
            *lo = c;
    }
    return 0;
}

void app_fresh_take_heap(void)
{
    if (s_heap || off())
        return;
    uint32_t hi;
    if (mode_heap(&s_cell, &hi) != 0)
        app_fail("fresh: the mode heap at the boot's first title request is not as fn_1_451C makes it");
    s_size = hi - s_cell;
    s_heap = keep(s_cell, s_size);
    app_say("fresh: the boot's state kept for the races started in this process (main.rel's .data and .bss, 0x%X bytes; the car data; "
            "the locked cache; heap 1 at 0x%08X, 0x%X bytes)", s_game_size, s_cell, s_size);
}

void app_fresh_put_heap(void)
{
    if (!s_heap || !s_put)
        return;
    uint32_t lo = 0, hi = 0;
    if (mode_heap(&lo, &hi) != 0 || lo != s_cell || hi - lo != s_size)
        app_fail("fresh: the mode heap at this title request (0x%08X, 0x%X bytes) is not the boot's (0x%08X, 0x%X)", lo,
                 hi - lo, s_cell, s_size);
    memcpy(app_g(s_cell), s_heap, s_size);
    gfx_mem_written(s_cell, s_size);
    app_os_mapping_written(s_cell, s_size);   /* (the machine table's view, were it there) */
    app_say("fresh: the next race starts from the boot's state (main.rel's .data and .bss, the locked cache, the car data, heap 1)");
}

/* 1 once at the title request whose state was put back (the save's defaults then run again, as at the boot) */
int app_fresh_put_done(void)
{
    const int put = s_put;
    s_put = 0;
    return put;
}

/* a race's copies, at its free (app_races.c) */
void app_fresh_race_free(void)
{
    sim_os_pages_free(s_game, s_game_size), sim_os_pages_free(s_lc, SIM_ARENA_LC_SIZE);
    sim_os_pages_free(s_cars, SIM_CAR_DATA_SIZE), sim_os_pages_free(s_heap, s_size);
    s_game = s_lc = s_cars = s_heap = 0;
}
