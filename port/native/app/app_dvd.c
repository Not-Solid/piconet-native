/* app_dvd.c: the DVD layer over the disc folder (app_disc.h; study 4: "DVDOpen/DVDRead* over the prepared folder;
 * the blocking reads become file reads; no seek timing").
 *
 * The file and command blocks are the game's, in the arena, in the SDK's layout (DVDCommandBlock 0x30 bytes, then
 * DVDFileInfo's startAddr, length, callback). A read is done when it is asked for: the bytes are in memory, the block
 * says DVD_STATE_END and the callback (if any) has run before DVDReadAsyncPrio returns. One game thread: nothing can
 * look at the block between the request and the completion, so finishing at once is what the console's order
 * allows, without the drive's time.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_disc.h"
#include "app_races.h"
#include "app_rt.h"
#include "sim_os.h"
#include "app_sound_acou.h"

extern app_disc app_the_disc;

enum {
    CB_STATE = 0x0C, CB_OFFSET = 0x10, CB_LENGTH = 0x14, CB_ADDR = 0x18, CB_CURR = 0x1C, CB_DONE = 0x20,
    CB_CALLBACK = 0x28, FI_START = 0x30, FI_LENGTH = 0x34, FI_CALLBACK = 0x38,
};
/* the native program's own: the entry number in the block's id word (+0x24, which the SDK uses for its own id) */
#define CB_ENTRY 0x24
#define DVD_STATE_END 0

typedef void (*dvd_cb)(int32_t result, void *fileinfo);

static void open_block(uint32_t fi, uint32_t entry)
{
    const app_disc_entry *e = &app_the_disc.e[entry];
    memset(app_g(fi), 0, 0x3C);
    app_w32(fi + CB_ENTRY, entry);
    app_w32(fi + FI_START, e->disc_off);
    app_w32(fi + FI_LENGTH, e->length);
    app_w32(fi + CB_STATE, DVD_STATE_END);
}

/* the race's current directory (DVDChangeDir): its own, put in the disc's table before each of its lookups (a background
 * race changes it between the shown race's) */
static SIM_INST uint32_t s_cwd;
/* A worker's thread (sim_arena.h sim_on_worker: the rollback worker's steps, the replay's front edge's, app_worker.cpp):
 * the drive is the console's, the game thread's, and a step may ask it for a file (a machine's or a pilot's model at
 * the race's start). On a worker the call does to the arena what it does on the game's thread, from the same disc,
 * with nothing of the game thread's: its own current directory (the race's at its start: app_dvd_cwd on the game's
 * thread, app_dvd_worker_begin on the worker's), its own read buffer (freed by app_dvd_worker_end), the disc's read on
 * its own thread (app_disc_read_here: the kept files' table has its own lock), and nothing told to Aurora (the game
 * thread's own run of the step tells it). The disc's table (entries, names) is written at the disc's open only. */
static __thread uint32_t t_worker_cwd;
static __thread uint8_t *t_worker_bounce;
static __thread uint32_t t_worker_bounce_size;
uint32_t app_dvd_cwd(void) { return s_cwd; }
void app_dvd_worker_begin(uint32_t cwd) { t_worker_cwd = cwd; }
void app_dvd_worker_end(void)
{
    sim_os_pages_free(t_worker_bounce, t_worker_bounce_size);
    t_worker_bounce = 0, t_worker_bounce_size = 0;
}

int32_t DVDConvertPathToEntrynum(uintptr_t path)
{
    if (sim_on_worker)
        return app_disc_entry_from(&app_the_disc, t_worker_cwd, (const char *)app_hostp(path));
    /* (the race's own directory: the shared disc's cwd is the shown race's, written by it alone, DESIGN.md piece B) */
    const int32_t n = app_disc_entry_from(&app_the_disc, s_cwd, (const char *)app_hostp(path));
    if (n < 0 && app_verbose)
        app_say("DVD: no entry %s", (const char *)app_hostp(path));
    return n;
}

/* the game's disc's counts (app_disc_counts), for the logs of host work that reads it (the Garage's swap) */
void app_dvd_counts(uint64_t *opens, uint64_t *reads) { app_disc_counts(&app_the_disc, opens, reads); }
/* a line with the time since the process started and the disc's counts so far (app_disc_mark), for the menu's events */
void app_dvd_mark(const char *what) { app_disc_mark(&app_the_disc, what); }

int32_t DVDFastOpen(int32_t entry, uintptr_t fi)
{
    if (entry <= 0 || (uint32_t)entry >= app_the_disc.count || app_the_disc.e[entry].dir)
        return 0;
    open_block(app_ga(fi), (uint32_t)entry);
    return 1;
}

int32_t DVDOpen(uintptr_t path, uintptr_t fi)
{
    const int32_t n = DVDConvertPathToEntrynum(path);
    if (n < 0)
        return 0;
    if (app_verbose)
        app_say("DVDOpen %s (entry %d)", (const char *)app_hostp(path), n);
    return DVDFastOpen(n, fi);
}

int32_t DVDClose(uintptr_t fi)
{
    (void)fi;
    return 1;
}

int32_t DVDChangeDir(uintptr_t path)
{
    if (sim_on_worker) {
        const int32_t w = app_disc_entry_from(&app_the_disc, t_worker_cwd, (const char *)app_hostp(path));
        if (w < 0 || !app_the_disc.e[w].dir)
            return 0;
        t_worker_cwd = (uint32_t)w;
        return 1;
    }
    const int32_t n = app_disc_entry_from(&app_the_disc, s_cwd, (const char *)app_hostp(path));
    if (n < 0 || !app_the_disc.e[n].dir)
        return 0;
    s_cwd = (uint32_t)n;
    if (!app_race_background)
        app_the_disc.cwd = s_cwd;
    return 1;
}

/* the read's buffer, a race's own (a background race's read may give the thread back in its middle: app_races.h) */
static SIM_INST uint8_t *s_bounce;
static SIM_INST uint32_t s_bounce_size;
void app_dvd_race_free(void)
{
    sim_os_pages_free(s_bounce, s_bounce_size);
    s_bounce = 0, s_bounce_size = 0;
}

int32_t DVDGetDriveStatus(void) { return 0; } /* DVD_STATE_END: idle */
int32_t DVDGetCommandBlockStatus(uintptr_t cb) { return (int32_t)app_r32(app_ga(cb) + CB_STATE); }
/* DVDCancelAsync: a read here ends within its call (DVDReadAsyncPrio), so no command is ever in flight to cancel; the
 * SDK's answer for a block that has ended: the callback with 0, TRUE (main.rel load.c fn_1_46838 cancels its
 * streaming block when a course's load is given up, with no callback) */
int32_t DVDCancelAsync(uintptr_t cb, uintptr_t callback)
{
    sim_fn_any f = app_fn(callback);
    if (f)
        ((dvd_cb)f)(0, app_g(app_ga(cb)));
    return 1;
}
/* the sync cancel and the bytes moved (the movies' stream reader): every read is done in its call, nothing to cancel */
int32_t DVDCancel(uintptr_t cb) { (void)cb; return 0; }
int32_t DVDGetTransferredSize(uintptr_t fi) { return (int32_t)app_r32(app_ga(fi) + CB_DONE); }

int32_t DVDReadAsyncPrio(uintptr_t fi_p, uintptr_t addr_p, int32_t length, int32_t offset, uintptr_t callback, int32_t prio)
{
    (void)prio;
    const uint32_t fi = app_ga(fi_p), addr = app_ga(addr_p), entry = app_r32(fi + CB_ENTRY);
    if (!sim_arena_has(addr, (uint32_t)length))
        app_fail("DVD read of %d bytes into 0x%08X, outside the arena (from %p)", length, addr, __builtin_return_address(0));
    /* The bytes come into a buffer of the program's own and are then copied into the arena: the system never writes
     * the arena itself. The undo log's guard (app_core.cpp RamGuardable) write-protects the pages of main memory it
     * does not watch, and learns of a first write by its fault: a read of the file straight into such a page would be
     * the system's write, which faults nowhere (Linux's read() refuses it with EFAULT, Windows' ReadFile with
     * ERROR_NOACCESS), where the copy is the program's own store, caught like the game's. */
    const int worker = sim_on_worker;   /* (a worker's thread: its own buffer and its own read, s_cwd's note) */
    snd_acou_opened((int32_t)entry);    /* (acoustics, a test word: a course's bake at its file's first read) */
    uint8_t *bounce = worker ? t_worker_bounce : s_bounce;
    uint32_t bounce_size = worker ? t_worker_bounce_size : s_bounce_size;
    if ((uint32_t)length > bounce_size) {
        /* (whole pages, given back whole: sim_os_pages, a race's big buffers; it grows to the largest file the race
         * reads, 6 MiB and more, and the C library's heap kept each size it outgrew: mem-1) */
        sim_os_pages_free(bounce, bounce_size);
        bounce_size = ((uint32_t)length + 0xFFFFu) & ~0xFFFFu;
        bounce = (uint8_t *)sim_os_pages(bounce_size);
        if (!bounce)
            app_fail("DVD read: no room for a buffer of %u bytes", bounce_size);
        if (worker)
            t_worker_bounce = bounce, t_worker_bounce_size = bounce_size;
        else
            s_bounce = bounce, s_bounce_size = bounce_size;
    }
    const int64_t got = worker ? app_disc_read_here(&app_the_disc, entry, (uint64_t)(uint32_t)offset, bounce, (uint32_t)length)
                               : app_disc_read(&app_the_disc, entry, (uint64_t)(uint32_t)offset, bounce, (uint32_t)length);
    if (got < 0)
        app_fail("DVD read: entry %u not readable", entry);
    /* (a background race's copy in parts, the thread given back between them once its slice is used: app_races.h; a
     * worker's at once, as any race but a background one) */
    if (got > 0)
        app_races_copy(app_g(addr), bounce, (size_t)got, "its disc read's copy");
    if (got < length) /* past the file's end the drive gives what the disc has there: 0 for our purpose */
        app_races_copy(app_g(addr) + got, NULL, (size_t)(length - got), "its disc read's copy");
    gfx_mem_written(addr, (uint32_t)length);   /* DMA into main memory: the GPU sees it with no flush */
    app_w32(fi + CB_OFFSET, (uint32_t)offset);
    app_w32(fi + CB_LENGTH, (uint32_t)length);
    app_w32(fi + CB_ADDR, addr);
    app_w32(fi + CB_CURR, 0);
    app_w32(fi + CB_DONE, (uint32_t)length);
    app_w32(fi + CB_STATE, DVD_STATE_END);
    /* the callback: a native function pointer, or a retail address read from memory */
    sim_fn_any f = app_fn(callback);
    app_w32(fi + FI_CALLBACK, f ? sim_fn_guest(f) : 0);
    if (f)
        ((dvd_cb)f)(length, app_g(fi));
    return 1;
}

int32_t DVDReadPrio(uintptr_t fi, uintptr_t addr, int32_t length, int32_t offset, int32_t prio)
{
    DVDReadAsyncPrio(fi, addr, length, offset, 0, prio);
    return length;
}
