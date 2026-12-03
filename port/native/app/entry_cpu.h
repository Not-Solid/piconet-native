/* entry_cpu.h: the processor check before the program starts, and what a start is (entry_cpu.c: a unit compiled for any
 * x86-64, outside the Windows ABI rewrite: a host function to every caller, README-windows.md "Calls")
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef APP_CPU_H
#define APP_CPU_H
#ifdef __cplusplus
extern "C" {
#endif

/* AURORA_HIDDEN_WINDOW or RECOMP_NO_SHOW set (not empty, not "0") when the process STARTED: a hidden run, which never
 * shows a window or a box. Latched at the process's entry (entry_cpu.c), never the live environment: gfx_aurora.c sets
 * AURORA_HIDDEN_WINDOW in every run. An AURORA_HIDDEN_WINDOW inherited with PICONET_AURORA_HIDDEN_OWN=1 (a child of a
 * Piconet, e.g. Update.exe's restart) is Aurora's switch, not a hidden run's. 0 under APP_TEST_START_AS_PLAYER=1 */
int app_start_hidden_env(void);
/* RECOMP_NO_SHOW set when the process started (latched as above): the program's window is never shown. The window's own
 * rule (app_window.c, app_window_sdl.c, app_inputs_window.c); APP_TEST_START_AS_PLAYER does not change it */
int app_start_no_show_env(void);
/* APP_TEST_START_AS_PLAYER=1 with RECOMP_NO_SHOW=1 at the start (a test): app_start_hidden_env says a player's start,
 * the window stays hidden, no real controller is opened */
int app_start_test_as_player(void);
/* AURORA_HIDDEN_WINDOW set at the start by whoever started the process (not inherited as Aurora's switch) */
int app_start_aurora_hidden_at_start(void);
/* APP_TEST_START_LOG=1 (or APP_TEST_START_AS_PLAYER) at the start: the units that decide by the latch say their
 * decision in the log, also where they are silent otherwise (updates, Discord status) */
int app_start_test_log(void);
/* APP_START_GATE=0 (the game not held under the preparing screen, as before; app_main.c start_gate) and APP_VEIL_MAKING_CAP
 * (seconds, the veil's cap while pipelines are made; 0: not set, app_menu.c veil_frame's default) as they were when the
 * process started (latched as above) */
int app_start_gate_off(void);
int app_start_veil_making_cap_ms(void);
/* PICONET_CHAT_STYLE at the start (a try of chat-0731's alternatives; menu.h menu_chat_style, menu_chat_keys): 0 not set
 * (today's chat), 1 "enter" (the keyboard's Enter is the chat's wherever the box shows; on keyboard and mouse the menus
 * are the pointer's: no key moves or acts on the pages the pointer covers but Esc, Enter (the chat's) and Tab), 2 "still"
 * (enter, and the box holds still: no change under the pointer, a mark always there, a click away closes it); 16 added
 * for "-arrows" ("enter-arrows", "still-arrows": the arrows and Space stay, a keyboard alone can still move); 3 "rl"
 * (Rocket League's: T opens the line in Lobby, Y in Global; Enter confirms in the menus and sends on the line) */
int app_start_chat_style(void);
/* APP_TEST_SCREEN_HZ=N (a test's): the screen the window is on said to run at N Hz (app_window*.c app_window_screen_hz);
 * 0 none */
int app_start_test_screen_hz(void);
/* APP_TEST_ADAPTER_SCAN=vvvv:pppp (hex; a hidden run's only): the GameCube adapter's presence scan made in a hidden run
 * as at a player's first start, against that VID:PID (one that does not exist): HID enumeration only, never an open
 * (app_input_adapter_forbidden stays set). The real adapter's 057e:0337 is refused. 1 with *vid, *pid set; else 0 */
int app_start_test_adapter_scan(unsigned *vid, unsigned *pid);
/* PICONET_DRIVER_KEY as it was when the process started (latched at the entry with the switches above, then taken out
 * of the live environment: no child inherits it): the text (NULL when not set or too long to be one), *set 0 not set,
 * 1 set, 2 set and too long. app_start_driver_key_forget wipes the latched copy (app_driver.c, once read) */
const char *app_start_driver_key(int *set);
void app_start_driver_key_forget(void);
/* Piconet TV's broadcast key (PICONET_TV_KEY, latched and taken out of the environment as the driver's: app_tv.c), *set
 * as above. app_start_tv_key_forget wipes the latched copy once the lobby link holds it */
const char *app_start_tv_key(int *set);
void app_start_tv_key_forget(void);
/* the latch's answer in words, for those lines ("a hidden run (RECOMP_NO_SHOW when the process started)" ...) */
const char *app_start_latch_words(void);
/* a player's start: none of the words that say what a start runs (--disc, --race-from, --config, --demo, --menu,
 * --bundle, --show ...; entry_cpu.c s_run_words). The program then starts as a player's double-click does */
int app_start_is_player(int argc, char *const *argv);
/* the first of those words in the start line (NULL: a player's start), for the start report's "run" row */
const char *app_start_run_word(int argc, char *const *argv);
/* Linux under WSL on WSLg's display (WSL_DISTRO_NAME set and DISPLAY :0, unset, or WAYLAND_DISPLAY named), unless
 * PICONET_WSLG=1: no window (app_window_sdl.c) and no box there. 0 on Windows */
int app_start_wsl_desktop(void);
/* why no message box may be shown (NULL: one may): a hidden run (app_start_hidden_env), neither --show nor a player's
 * start, and on Linux WSL's desktop display (app_start_wsl_desktop) or no display at all */
const char *app_start_no_box(int argc, char *const *argv);
/* a window will be shown: app_start_no_box says none of its reasons. Only then a message box */
int app_start_shows(int argc, char *const *argv);
/* a message box with the program's name, for the player: Windows MessageBoxW; Linux the desktop's zenity, kdialog or
 * xmessage when one is there (its line in the log). 1 when shown. Callers ask app_start_shows first: never in a
 * hidden or headless run */
int app_cpu_box(const char *utf8);

#ifdef __cplusplus
}
#endif
#endif
