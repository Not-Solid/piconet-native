/* app_launch.h: the runner's words the launcher gives every start (app_launch.c)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_LAUNCH_H
#define APP_LAUNCH_H

/* --fzgx-log FILE: standard output and error into FILE (19 kept beside it); 0, or -1 (the output stays where it was) */
int app_launch_output_to(const char *asked);
/* the file the output goes to (--fzgx-log's, or a player's own log: app_start.c), or "" */
const char *app_launch_log_file(void);
/* the core's exit code (fzgx::ExitCode) as the process's, once all else has closed: called first in main */
void app_launch_exit_code_at_end(void);
/* The program's own end (every exit of ours once main's start has begun: the window's close, EXIT, a frame limit, a
 * stop, main's return): exit(status), so every atexit handler of ours runs (the updates' apply, the sound, the
 * drawing, the core's session); then the last of them (app_launch_exit_code_at_end's) ends the process at once:
 * TerminateProcess on Windows, _exit on Linux (sim_os_exit), with the core's exit code when it has one, else STATUS.
 * No DLL detach and no C++ static's teardown after our handlers: on Windows ExitProcess killed the other threads and
 * then ran every DLL's detach, which could wait for good on what they held (a windowless process that never ended,
 * Velopack's Update.exe waiting on its PID). The C library's buffers are flushed first */
__attribute__((noreturn)) void app_exit(int status);
/* One of our handlers for the program's end, in place of atexit (render1-linux, 2026-11-23): atexit's, and on Linux
 * at_quick_exit's too, where app_exit ends by quick_exit: the C++ statics of the libraries we load (the renderer's Dawn,
 * Tint, SPIRV-Tools) are made lazily during the run, so exit() ran their teardown FIRST (its list is one, last in first
 * out), before our handlers and while the renderer's compiles abandoned in flight still ran: on the Linux test PC every end
 * printed Tint's "Produced invalid SPIRV" and aborted (an absl at() throwing, exit code 134). quick_exit runs our handlers
 * alone, in the same order, then exit_code_at_end's _exit: the end Windows already has (TerminateProcess). An exit() of
 * someone else's (a library's) still runs both lists' atexit half, as before */
void app_at_end(void (*fn)(void));
/* the exit code the end will give (the core's when it has one, else app_exit's status): for the driver's `ending` */
int app_launch_exit_code(void);

#endif
