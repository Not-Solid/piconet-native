/* app_driver.h: the driver's connection in the program (app_driver.c; port/native/driver/PROTOCOL.md, handbook/driver.md):
 * started with --driver PORT and a one-time key (PICONET_DRIVER_KEY, latched and removed at the process's entry:
 * entry_cpu.c), the program dials 127.0.0.1:PORT, proves the key, and from then on takes a client's requests at one
 * place in each frame (app_driver_frame). Without the switch none of it exists: no socket, no thread, the tree off.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_DRIVER_H
#define APP_DRIVER_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 once a driver is attached (after the handshake); never set without --driver */
extern int app_driver_on;
/* 1 once the program is to end because of its driver (the link ended, or the framing failed): app_frame ends there */
extern int app_driver_end;

/* main's start, once the log is set (app_main.c start(), after app_start_output and app_crash_begin), before the window
 * and the first frame: with neither --driver nor the key, nothing. With either: the dial, the handshake and the
 * socket's thread, or the program says why and ends (exit 78): a switch with no key or a malformed one, a key with no
 * switch, a port that is not one, nobody listening, a handshake failed or not done in 10 s */
void app_driver_start(int argc, char **argv);
/* app_frame's (the shown race's frame, before app_window_frame takes the window's messages and before the next frame's
 * input is read), each frame: the driver's requests. Returns the seconds the game stood still for its driver (the held
 * clock), which the frame times leave out. Without a driver one branch */
double app_driver_frame_on(void);
static inline double app_driver_frame(void) { return app_driver_on ? app_driver_frame_on() : 0.0; }
/* (render1-vk47) the start gate's loop (app_main.c start_gate), each of its turns: the requests that need no frame (a quit ends
 * the gate there: the window's close, or app_driver_end with no window), the link's end; never the held clock */
void app_driver_gate_turn(void);
/* the crash's hook (app_crash.c on_crash, any thread): the crash's line to the driver, when it can be sent with no lock
 * and no allocation (another send in progress: none) */
void app_driver_crash(const char *line);
/* the hang watch's thread (app_hang.c): the game's thread has run no frame for MS ms */
void app_driver_hang(long long ms);
/* the hang watch's thread (app_hang.c, every 200 ms): the alive event about every 500 ms (PROTOCOL.md; app_driver.c) */
void app_driver_alive(unsigned long long frame, long long now_ms);

/* The window's side (app_window.c on Windows, app_window_sdl.c on Linux): the driver's keyboard, typing, mouse, focus
 * and close as the messages or events a player's give, put straight into the queue the window's thread fills, taken at
 * this frame's pump. KEY a row of app_driver_keys.h. 0 done, -1 no window */
int app_window_driver_key(int key, int down);
int app_window_driver_text(const char *utf8, size_t n);
int app_window_driver_mouse(int has_x, float fx, int has_y, float fy, int has_buttons, unsigned buttons, int wheel, int leave);
int app_window_driver_focus(void);
int app_window_driver_close(void);

#ifdef __cplusplus
}
#endif
#endif
