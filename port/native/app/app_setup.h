/* app_setup.h: the first start (handbook/app.md "The first start"; app/README.md "The first start").
 *
 *   The take-over (app_setup_take_launcher, app_setup_take_settings): a player coming from a 0.6.x launcher (its data
 *      folder app_paths_launcher_data: %LOCALAPPDATA%\fzgx-launcher; a portable launcher's `data` beside `current`, the
 *      copy staying portable) whose native program has no settings.json yet gets
 *      the launcher's settings.json (the name, the racer with its custom build and trail, the picture and sound), its
 *      controllers (recomp-user/Config Dolphin.ini, GCPadNew.ini), its replays, its card's files (the newest save, the
 *      ghosts, the game's own replays, the newest emblem), its Mods library and its disc. Copied, never moved; links
 *      never followed or copied; nothing written into the launcher's folder; the log says what was taken. The small
 *      files before the window; the replays and the Mods library after it is up, on a thread of their own (a Mods
 *      library taken over is the Mods page's from the next start, as every change of the list). Once: its own marker
 *      (launcher-taken.txt beside settings.json) is written last, when everything is in; until then every start takes
 *      over again where it stopped. The save and the emblem only when the native program has none of its own.
 *   The disc (app_setup_disc), before the game boots: the disc settings.json names when it still reads (app_disc_probe),
 *      else the disc screen, drawn by the program itself into its window (a software picture: no game and no Aurora
 *      yet; Direction D's tones and the menu's Saira), shown at once: the automatic look (the Disc folder, the
 *      launcher's, Dolphin's game folders) runs on a thread of its own behind it from its first picture, its line saying
 *      where it looks, bounded in time and files ("No disc found by itself: choose your disc file"); the disc it finds,
 *      the file dialog (app_dialog.cpp), a path typed or pasted, a file dropped on the window (the player's own file
 *      ends the look). The whole check
 *      (disc_accept.h) runs on a thread; a refusal shows its reason. Accepted: settings.json "discPath", and the boot
 *      goes on in the same process (Aurora starts into the same window at GXInit).
 *
 * Tests: --setup-script FILE, lines "FRAME WHAT ARG": drop PATH (the window's own WM_DROPFILES; without a window, the
 * path at once), choose PATH (the file dialog's answer arriving), type TEXT (typed into the path field), paste TEXT (as
 * a paste from the clipboard: the clipboard itself is never touched), enter (Enter in the field), keys KEYS (u d l r a b held from that frame), shot
 * FILE (the screen as a PNG). PICONET_DOLPHIN_USER=DIR|none: the automatic look's Dolphin folder (a hidden run looks in
 * none unless it is given).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_SETUP_H
#define APP_SETUP_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

extern const char *app_setup_script;   /* --setup-script */

/* Before settings.json is read (app_settings_open): with no take-over marker of its own (APP_PATH_PROGRAM's
 * launcher-taken.txt) and a launcher's data folder with a settings.json, the small files copied in here (settings.json
 * when the native program has none, the controllers, the card's ghosts and game replays; the save and emblem noted), the
 * replays and the Mods library later (app_setup_take_files). 1 taking over this start (app_setup_take_settings
 * follows), 0 nothing to take. */
int app_setup_take_launcher(void);
/* After app_settings_open, when app_setup_take_launcher took: the launcher's replay folder and disc put in the
 * settings (a disc that no longer reads: the launcher's prepared game, else none: the disc screen asks) */
void app_setup_take_settings(void);
/* The launcher's newest emblem (a card file of its, read only) for menu_emblem's emblem_own_open, or NULL: also NULL
 * when the native program has its own (Emblems/emblem.gci), which is never replaced by the launcher's */
const char *app_setup_taken_emblem(void);
/* The launcher's newest checked save (a card file of its, read only) for progress_set_import, or NULL: also NULL when
 * the native program has its own record (Saves/8P-GFZE-f_zero.dat.gci), which is never replaced by the launcher's */
const char *app_setup_taken_save(void);
/* Once the window is up (app_main.c, after the boot's files and the start's Mods list are read): the take-over's
 * replays and Mods library copied on a thread of its own, then its marker launcher-taken.txt written last. Nothing
 * when no take-over runs this start. APP_TEST_TAKEOVER_HOLD_MS=N: the thread waits N ms after the replays (a test's
 * end in the middle) */
void app_setup_take_files(void);

/* The disc of a player's start: `kept` the disc settings.json names (NULL or "" none). 0 with the disc to open in out
 * (kept when it reads, else the one accepted on the screen, then kept in settings.json); 1 the player closed the
 * program on the screen; -1 no way to ask (no window and no script) or the frame limit reached there. */
int app_setup_disc(const char *kept, const char *font_dir, uint64_t frame_limit, char *out, size_t n);
/* 1 when the disc screen was shown this start */
int app_setup_disc_asked(void);

#ifdef __cplusplus
}
#endif
#endif
