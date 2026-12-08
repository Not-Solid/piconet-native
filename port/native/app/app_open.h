/* app_open.h: files opened with the program, and the hand-over to the program already running on the same data folder.
 *
 * A path on the command line (any argument not starting with '-': a file the system opens with the program, e.g. a
 * double-clicked .fzmode) is queued here and given at the next app_open_frame to the handler of its extension
 * (app_open_handler: ".fzmode" app_modes_add_file, ".fzrp" app_replays_open_file).
 *
 * One program per data folder (Windows): the first program started with --data DIR holds the named mutex
 * Local\PiconetNative-<H> (H: the folder's full path, lower case, hashed) and keeps in the named file mapping
 * Local\PiconetNative-<H>-hwnd its PID and a message-only window of its own (class PiconetNativeOpenW). A later program
 * started on the same folder with paths sends each path (absolute, UTF-8) to that window only, as WM_COPYDATA
 * (dwData 'PCOP'), and ends (exit 0) without starting the game; started without paths it runs as before. Nothing is
 * looked up by window class or title: a program on another data folder (an agent's test with its own --data beside the
 * owner's game) has another H and never reaches it. Without --data there is no hand-over at all (the paths are this
 * program's own). Elsewhere than Windows: the queue only.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_OPEN_H
#define APP_OPEN_H
#ifdef __cplusplus
extern "C" {
#endif

/* An argument at argv[index] that is a path to open (main's argument loop); queued */
void app_open_arg(int index, const char *path);
/* After the arguments, before the game: with data_dir (NULL: none), find the program running on that folder. Returns
 * 1 when this program's paths were handed to it (main ends, exit 0), 0 to go on (this program is the folder's first, or
 * has no paths for the one running, or the hand-over failed: the paths are then its own). */
int app_open_start(const char *data_dir, int argc, char **argv);
/* The handler of the files ending in ext (".fzmode", case ignored): 0 taken, -1 refused (said in the log) */
typedef int (*app_open_fn)(const char *path);
void app_open_handler(const char *ext, app_open_fn fn);
/* Once a frame (the game's thread): the hand-over window's messages, then every queued path to its handler */
void app_open_frame(void);

#ifdef __cplusplus
}
#endif
#endif
