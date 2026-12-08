/* app_hang.h: a hang of the game's thread (its dump), a close that always closes, a bounded end (app_hang.c)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_HANG_H
#define APP_HANG_H
#include <stdint.h>

/* the game's thread, at each take of the window's messages (app_window_pump): the hang's clock */
void app_hang_pumped(void);
/* the game's thread, where the program's clean end begins (app_main.c): 5 s from here at most */
void app_hang_ending(void);
/* the window's thread, at a close asked (WM_CLOSE; Linux: the watch's look, SDL's close): 1 for the first, whose clock
 * (app_hang_close_tick every 250 ms or so) then runs */
int app_hang_close_asked(void);
/* the window's thread's clock after a close: ends the process when the close is not taken in 2 s or the game's thread
 * hangs; 0 once the close is taken (the clock can stop), 1 while it is still waited for */
int app_hang_close_tick(void);
/* the watch's thread, every 200 ms (Windows app_watch.c; Linux app_hang_linux_start's): the hang said and dumped, its
 * end said, the close's and the end's bounds kept. DOING: the long work the game's thread named (no hang over it) */
void app_hang_watch(const char *doing);
/* Linux, with the window (app_window_sdl.c): the watch's thread, which also looks at the program's own X connection
 * (X_FD) for WINDOW's WM_DELETE_WINDOW without taking it */
void app_hang_linux_start(int x_fd, unsigned long window, unsigned long wm_delete);
/* app_frame's, each frame: APP_TEST_HANG */
void app_hang_frame(uint64_t frame);

#endif
