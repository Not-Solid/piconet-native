/* app_start.h: a player's start around the game: its output, the log's first line, the message of last resort
 * (app_start.c)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_START_H
#define APP_START_H

/* main's first call: whether a window will be shown (the box's rule), --version answered (1: the program ends), and
 * the build's line first on an output that was given */
int app_start_begin(int argc, char **argv);
/* after app_paths_init: a start given nowhere to write writes its own log (APP_PATH_LOGS/piconet.log, 19 kept) */
void app_start_output(void);
/* what the start could not do, in the player's words, for app_last_resort (a string that lives on) */
void app_start_why(const char *player_words);
/* the end of a start that cannot go on: the line in the log and, when a window would be shown, a message box with
 * WHAT (NULL: app_start_why's words, else "Piconet stopped because of an error.") and where the log is. Once a run */
void app_last_resort(const char *what);

/* The parts of it, for a crash (app_crash.c), which says them where no lock or allocation may be taken:
 *   app_last_resort_claim   1 for the first caller of a run (app_last_resort's own "once"); 0 after
 *   app_last_resort_words   the log's line (ending in a newline) and the box's text for WHAT (as app_last_resort);
 *                           returns why no box may be shown (NULL: one may)
 *   app_start_box_bind      Linux: SDL's box looked up once aurora-present is loaded (no lookup at the crash)
 *   app_start_box           the box itself (Windows MessageBoxW; Linux SDL's in a process of its own, else the
 *                           desktop's helpers); 1 shown */
#include <stddef.h>
int app_last_resort_claim(void);
int app_last_resort_said(void);   /* 1 once claimed: the run is ending on its last resort (its box may be up) */
const char *app_last_resort_words(const char *what, char *line, size_t n, char *text, size_t m);
void app_start_box_bind(void);
int app_start_box(const char *text);

#endif
