/* app_update.h: the program's own updates, the launcher's (Launcher.App Updates.cs, UpdateViewModel.cs) in C, through
 * Velopack's own C library (net/net_update.h). A thread of its own looks at the feed (app_update.c UPDATE_FEED, the
 * one place: GitHub piconet-live/piconet-native releases/latest/download, releases.CHANNEL.json, the channel the
 * installed package was packed for; the 0.6.5 launcher's piconet-launcher feed holds 0.7.0 once, the bridge that
 * brings its players here: handbook/app.md "The bridge"). Velopack's library picks what to take: the delta packages from this copy's version to the newest when
 * the feed has them and this copy's own full package is in Velopack's `packages` folder (a few MB), else the newest
 * full package; it builds the new full package from the deltas (Velopack's `Update.exe patch`), checks its checksum
 * and keeps it in `packages`. The files come through our fetch (net/net_feed.h). When the program ends by the
 * player's choice the library hands the apply to Velopack's Update.exe (`apply --waitPid PID --package FILE`):
 * Velopack swaps `current`, runs the hooks (app_install.h) and leaves the new version for the next start.
 * handbook/app.md "Updates and the package".
 *
 * Linux: the same in an AppImage copy (app_install.h: Velopack's AppImage, run by its runtime): Velopack's Linux library
 * (velopack_libc.so beside the program in the AppImage), its UpdateNix replaces the AppImage file at the end, the
 * packages in /var/tmp/velopack/ID/packages.
 *
 * On only in an installed copy (app_install.h: Velopack's layout around the program; its portable zip too, whose files
 * stay beside `current`: app_paths.h; an AppImage, with its portable home or without)
 * in a player's start (a window shown, not hidden), never with --data or a portable.txt copy, never without
 * Velopack's library beside the program. Looks by itself only with settings.json
 * "autoUpdate" (on by default): at the start, every 2 hours (a few minutes' spread), and when a race, a practice, a
 * replay or a lobby ends if the last look is over 30 minutes old; never while one runs (app_core_menu_race, a lobby:
 * the state the Discord unit reads), and a download running then is held and resumed after. Nothing is applied,
 * restarted or touched in `current` while one runs. Quiet when offline: one log line a look. The frame never waits
 * on it.
 *
 * Test variables (each logged):
 *   PICONET_UPDATE_FEED=F       a test's feed: a folder, or http://127.0.0.1:PORT / http://localhost:PORT (anything
 *                               else refused); it turns the unit on in a hidden or headless run too (still only in an
 *                               installed layout). With it the apply is NEVER run: it is logged
 *                               ("updates: the apply, not run (a test's feed): ...") unless PICONET_UPDATE_APPLY=run
 *   PICONET_UPDATE_EVERY_S=N    the time between looks (7200 by default)
 *   PICONET_UPDATE_AFTER_PLAY_S=N  a race's end looks again when the last look is older than this (1800)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_UPDATE_H
#define APP_UPDATE_H

typedef enum {
    APP_UPDATE_OFF,           /* not an installed copy or an AppImage, a test run: never updated */
    APP_UPDATE_NOT_CHECKED,   /* no look yet ("autoUpdate" off, and nobody asked) */
    APP_UPDATE_CHECKING,
    APP_UPDATE_UP_TO_DATE,
    APP_UPDATE_DOWNLOADING,
    APP_UPDATE_READY,         /* downloaded and checked: applied when the program ends, or by app_update_restart_now */
    APP_UPDATE_FAILED,        /* the last look or download failed (offline, the feed not answering or not there
                               * yet, a 404): Options' "Couldn't check"; tried again at the next look */
} app_update_stage;

typedef struct app_update_info {
    app_update_stage stage;
    char version[64];         /* the newer version (downloading or ready); "" none */
    int percent;              /* the download's share done, 0..100 */
    int can_restart;          /* "Restart to update" may be done now: ready, and nothing races */
} app_update_info;

/* once a frame (app_main.c app_frame, after app_presence_frame): the first call decides on or off; then every quarter
 * second the race state read, the looks asked, the thread's lines logged. Never a wait. */
void app_update_frame(void);

/* ---- for a later Options row and a "Restart to update" (none on screen yet) ---- */
/* where the update stands (any time, read only) */
void app_update_state(app_update_info *out);
/* a look asked by the player (with "autoUpdate" off too: the package downloaded, kept for a restart). 1 asked */
int app_update_check_now(void);
/* "Restart to update": the ready package handed to Update.exe, which waits for this program to end, applies it and
 * starts the new version. 1 handed: the caller then closes the program as EXIT does (app_window_closed); 0 nothing
 * done (no update ready, or a race runs) */
int app_update_restart_now(void);

#endif
