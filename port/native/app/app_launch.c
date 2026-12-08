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
#include <unistd.h>
#endif
#include "app_core.h"
#include "app_launch.h"
#include "app_tv.h"   /* (APP_TV_RESTART_EXIT) */
#include "app_version.h"
#include "app_crash.h"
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

void app_at_end(void (*fn)(void))
{
    atexit(fn);
#if !defined(_WIN32)
    at_quick_exit(fn);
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

void app_launch_exit_code_at_end(void) { app_at_end(exit_code_at_end); }
int app_launch_exit_code(void)
{
    const int code = s_end_status == APP_TV_RESTART_EXIT ? 0 : app_core_exit_code();
    return code != 0 ? code : s_end_status;
}
