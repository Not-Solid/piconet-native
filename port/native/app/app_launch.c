/* app_launch.c: the runner's command-line words the launcher gives every start (Launcher.Core RecompLaunch.cs Common),
 * ported from the runner (piconet-runner port/moderngekko/src/adapter.cpp WriteOutputTo, switches.cpp, release 0.6.5):
 *
 *   --fzgx-log FILE   standard output and error into FILE from here on, for a game started with no console (the
 *                     launcher's): the 19 runs before kept beside it (FILE's name with .1 to .19 before its extension, .1
 *                     the latest; fzgx::loglines::LogFileToWrite through app_core_log_file). A log that cannot be moved
 *                     aside is one a game still holds: this start writes a file beside it. If FILE cannot be made,
 *                     the output stays where it was.
 *                     The file's first line names the build (app_version.h); a player's start with nowhere to write
 *                     its output takes the same way into APP_PATH_LOGS/piconet.log (app_start.c).
 *   the exit code     the core's own (fzgx::ExitCode: EXIT_RACE_OVER 3, EXIT_LEFT_RACING 4) once everything else has
 *                     closed: app_launch_exit_code_at_end, the program's first atexit (so it runs last)
 *
 * --game, --module, --user-dir, --no-mods, --title, --config and --controllers are taken in app_main.c.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>
#include <io.h>
#else
#include <sys/syscall.h>
#include <unistd.h>
#endif
#include "app_core.h"
#include "app_launch.h"
#include "app_tv.h"   /* (APP_TV_RESTART_EXIT) */
#include "app_version.h"
#include "app_crash.h"
#include "app_start.h"   /* (lost-1: app_last_resort at a foreign exit) */
#include "sim_os.h"

enum { LOGS_KEPT = 19 };
static char s_file[4096];   /* the file the output goes to (app_launch_log_file) */

const char *app_launch_log_file(void) { return s_file; }

int app_launch_output_to(const char *asked)
{
    char file[4096];
    if (app_core_log_file(asked, LOGS_KEPT, file, sizeof file) != 0)
        return -1;
    /* (freopen closes the stream even when it fails: only into a file that can be written) */
    FILE *probe = fopen(file, "a");
    if (!probe)
        return -1;
    fclose(probe);
    fflush(stdout);
    if (!freopen(file, "w", stderr))
        return -1;
#if defined(_WIN32)
    /* One file, one position: standard output becomes the same open file, for the C library and for the system.
     * Started without a console it has no descriptor yet and is given one first. */
    if (_fileno(stdout) < 0 && !freopen("NUL", "w", stdout))
        return -1;
    if (_dup2(_fileno(stderr), _fileno(stdout)) != 0)
        return -1;
    const HANDLE handle = (HANDLE)_get_osfhandle(_fileno(stderr));
    SetStdHandle(STD_ERROR_HANDLE, handle);
    SetStdHandle(STD_OUTPUT_HANDLE, handle);
#else
    if (dup2(fileno(stderr), fileno(stdout)) < 0)
        return -1;
#endif
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    snprintf(s_file, sizeof s_file, "%s", file);
    fprintf(stderr, "%s\n", app_build_line());
    return 0;
}

/* An exit code of the core's own, which the program's ordinary end (0 after a stop) has no word for: after every other
 * atexit (the drawing stopped, the logs and the replay closed), the process ends with it. And app_exit's end: the
 * process ended here, at once (app_launch.h). An exit nobody of ours asked for (a library's exit()) goes on as before */
static int s_end_armed, s_end_status;
static void exit_code_at_end(void)
{
    /* (Piconet TV's restart, app_tv.h: its code is the start script's word, never a watched race's code) */
    const int code = s_end_status == APP_TV_RESTART_EXIT ? 0 : app_core_exit_code();
    if (code != 0 || __atomic_load_n(&s_end_armed, __ATOMIC_ACQUIRE)) {
        app_crash_test_end();   /* (APP_TEST_CRASH=end: a test's crash here) */
        fprintf(stderr, "app: the end: every handler has run; the process ends now (exit code %d)\n", code != 0 ? code : s_end_status);
        fflush(NULL);
        sim_os_exit(code != 0 ? code : s_end_status);   /* (TerminateProcess / _exit: no DLL detach, no static's teardown) */
    }
}

/* (lost-1) A FOREIGN EXIT: exit() called by a library (not app_exit) on a thread that is not main's and has never run the game's code
 * (its ppc_mem_bias, the thread's base of the game's arena, is null). Our handlers do the game's thread's work: they read the
 * arena (guest memory and its host pages: the instance page's machine-table record, SIM_ARENA_MAP) through ppc_mem_bias, so on
 * such a thread they read address 0 + the guest address and fault, while the game's thread goes on beside them. Seen 2026-12-08:
 * the renderer's exit(3) on its render worker after a lost device, app_os_mapping_report reading 0x90200F88, a crash box, a frozen
 * window, a process that never ended. So each handler is called through a trampoline that first asks whether this exit is foreign:
 * if so none of the game's handlers runs; one line says so, the player is told (the last resort, once), and the process ends at
 * once (TerminateProcess / _exit, exit code 70 as app_fail's: the status given to exit() is not known here). The same order
 * as before otherwise (one atexit a handler, registered when it was). More handlers than trampolines: atexit's own, as before */
static unsigned long s_main_tid;
static unsigned long this_tid(void)
{
#if defined(_WIN32)
    return (unsigned long)GetCurrentThreadId();
#else
    return (unsigned long)syscall(SYS_gettid);
#endif
}
extern __thread unsigned char *ppc_mem_bias;   /* (sim/sim_mem.h: the running thread's base of the game's arena; null: none) */
static void foreign_exit_check(void)
{
    if (__atomic_load_n(&s_end_armed, __ATOMIC_ACQUIRE) || !s_main_tid || this_tid() == s_main_tid || ppc_mem_bias)
        return;
    static int s_once;
    if (__atomic_exchange_n(&s_once, 1, __ATOMIC_SEQ_CST))
        return;
    fprintf(stderr, "app: the end: exit() was called on thread %lu, not the game's (a library's, not the program's own end): none of "
            "the game's end handlers runs there; the process ends now (exit code 70)\n", this_tid());
    fflush(NULL);
    app_last_resort(NULL);   /* (the player told, once a run: "stopped because of an error" unless a start's words were given) */
    sim_os_exit(70);
}
enum { AT_END_SLOTS = 64 };
static void (*s_at_end[AT_END_SLOTS])(void);
static unsigned s_at_end_n;
#define AT_END_T(b, i) static void at_end_t##b##i(void) { foreign_exit_check(); s_at_end[(b) * 8 + (i)](); }
#define AT_END_T8(b) AT_END_T(b, 0) AT_END_T(b, 1) AT_END_T(b, 2) AT_END_T(b, 3) AT_END_T(b, 4) AT_END_T(b, 5) AT_END_T(b, 6) AT_END_T(b, 7)
AT_END_T8(0) AT_END_T8(1) AT_END_T8(2) AT_END_T8(3) AT_END_T8(4) AT_END_T8(5) AT_END_T8(6) AT_END_T8(7)
#define AT_END_R(b, i) at_end_t##b##i,
#define AT_END_R8(b) AT_END_R(b, 0) AT_END_R(b, 1) AT_END_R(b, 2) AT_END_R(b, 3) AT_END_R(b, 4) AT_END_R(b, 5) AT_END_R(b, 6) AT_END_R(b, 7)
static void (*const s_at_end_t[AT_END_SLOTS])(void) = {AT_END_R8(0) AT_END_R8(1) AT_END_R8(2) AT_END_R8(3) AT_END_R8(4) AT_END_R8(5)
                                                         AT_END_R8(6) AT_END_R8(7)};

void app_at_end(void (*fn)(void))
{
    void (*t)(void) = fn;
    const unsigned k = __atomic_fetch_add(&s_at_end_n, 1, __ATOMIC_ACQ_REL);   /* (a slot of its own, whatever thread registers) */
    if (k < AT_END_SLOTS) {
        s_at_end[k] = fn;
        t = s_at_end_t[k];
    }
    atexit(t);
#if !defined(_WIN32)
    at_quick_exit(t);
#endif
}

void app_exit(int status)
{
    s_end_status = status;
    __atomic_store_n(&s_end_armed, 1, __ATOMIC_RELEASE);
#if defined(_WIN32)
    exit(status);
#else
    quick_exit(status);   /* (our handlers alone, no C++ static's teardown: app_launch.h app_at_end) */
#endif
}

void app_launch_exit_code_at_end(void)
{
    s_main_tid = this_tid();   /* (lost-1: main's thread, the one whose exit is never foreign) */
    app_at_end(exit_code_at_end);
}
int app_launch_exit_code(void)
{
    const int code = s_end_status == APP_TV_RESTART_EXIT ? 0 : app_core_exit_code();
    return code != 0 ? code : s_end_status;
}
