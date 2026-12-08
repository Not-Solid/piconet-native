/* app_crash.h: what a player gets when the program crashes (app_crash.c; handbook/app.md "The start")
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_CRASH_H
#define APP_CRASH_H
#include <stdint.h>

/* main's, once the log is known (after app_start_output): the crash's words made ready, old dumps pruned (Windows),
 * the crash's own thread started when it has work (a dump to write, a box to show), the hook given to the fault
 * reporter (sim_os.h sim_os_crash_hook), APP_TEST_CRASH read */
void app_crash_begin(void);
/* main's first call: `piconet-native --crash-dump PID TID EP FILE` is the dump's writer, started by a crashed program
 * (Windows): it writes the dump of process PID and returns its exit code (0 written); -1 for any other command line */
int app_crash_dump_main(int argc, char **argv);
/* app_frame's, each frame: APP_TEST_CRASH's crash at its frame; Linux: SDL's box looked up once Aurora is loaded */
void app_crash_frame(uint64_t frame);
/* APP_TEST_CRASH=end[,gone] (a test): the crash made at the program's end, after its handlers (app_launch.c's last);
 * `gone`: the crash's own thread ended first, as an ExitProcess ends every other thread. Nothing without the switch */
void app_crash_test_end(void);
/* 1 once the crash's hook ran (a crash is being reported: no hang is said over it) */
int app_crash_crashed(void);
/* the process id of the dump's writer made ahead (Windows: this program again, suspended, `--crash-dump PID ASK`;
 * app_update.c's look for another Piconet leaves it out), 0 none (Linux, none made) */
unsigned long app_crash_writer_pid(void);

/* A hang's dump (Windows; app_hang.c): APP_PATH_LOGS/piconet-hang YYYY-MM-DD HH.MM.SS.dmp by the crash's writer, every
 * thread's stack and the process's handles, WORDS as its comment, and its line "hang: the dump is ...". ID names the
 * hang (one dump each: asked again, nothing new is written). Written on a thread of its own; the caller waits at most
 * WAIT_MS: 1 written, 0 tried and none written, -2 still being written, -1 none possible (no Logs folder; Linux) */
int app_crash_hang_dump(uint64_t id, const char *words, unsigned wait_ms);
const char *app_crash_hang_path(void);   /* the newest hang dump's file ("" none) */
/* the hang is over (the game runs again): the writer made ahead again, the oldest hang dumps removed (five kept); 0
 * while its dump is still being written (asked again later), 1 done */
int app_crash_hang_over(void);

#endif
