/* app_kdiag.h: where the process's time goes, for one player's log (app_kdiag.cpp; handbook/app.md "Where kernel time
 * goes"). Log lines only: nothing of the race or the menu reads any of it.
 *
 * At the start: the processor (CPUID), the hypervisor, the system's version, the memory, the clock, a debugger, and the
 * cost of one protection fault's round trip (a scratch page, 1,000 writes); the modules loaded into the process that
 * are neither ours, Windows' own nor the graphics driver's, at the start and again at about 30 s (with the round trip
 * again). Every 10 s and at the end: each named thread's user and kernel time over the period, the busiest other
 * threads, all others, the process; the faults the program's handlers heard and the page protection calls, with their
 * time. The game thread's own CPU and kernel time go into the long frame line (app_main.c long_frame).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#pragma once
#include <stdint.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif

/* a fault handler's counts (app_worker.cpp app_kd_worker, app_partial.cpp app_kd_lanes: each unit's own, read here):
 * its calls, those it handled, its time; the page protection calls it made, their time. Ticks: app_kd_now's */
typedef struct app_kd_handler {
    uint64_t calls, handled, ticks, protects, protect_ticks;
} app_kd_handler;

/* the clock the counts use: Windows' performance counter, Linux's monotonic ns (safe in a handler and a signal handler) */
static inline uint64_t app_kd_now(void)
{
#if defined(_WIN32)
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (uint64_t)t.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
#endif
}
static inline void app_kd_add(uint64_t *at, uint64_t v) { __atomic_fetch_add(at, v, __ATOMIC_RELAXED); }

/* (main's thread, early, once the log has its place) the start's lines and the 10 s thread; app_at_end gets the end */
void app_kdiag_start(void);
void app_kdiag_end(void);
/* this thread's name in thread lists and in the 10 s line (Windows' description; Linux's 15 bytes, never main's) */
void app_kdiag_name_thread(const char *name);
/* this thread's user and kernel time so far (s; Windows' are counted at the system's clock ticks) */
void app_kdiag_thread_times(double *user_s, double *kernel_s);

#ifdef __cplusplus
}
#endif
