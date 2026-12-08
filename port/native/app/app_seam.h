/* app_seam.h: a race start measured. Every race asked from the menu (Solo, Practice, a race of the lobby, a replay) and
 * every way back to the menu leaves one line in the log:
 *   start: WHAT: the first picture N ms after the ask; F fields showed nothing; the longest picture gap G ms (at T ms);
 *          to GO S ms at P pictures/s; the game thread waited W ms in our locks (the longest L ms: WHICH)
 * - the ask: the moment the menu asked (app_seam_ask);
 * - the first picture: the first field of the new race that showed something (app_seam_new_race said the next one is its);
 * - fields that showed nothing: the shown race's fields with no copy to the display (app_frame_unshown) since the ask;
 * - the longest picture gap: the longest time between two fields of the shown race that showed something, since the ask;
 * - to GO: the race's phase word reached the race (sim_image.h SIM_PHASE 0x29); a way back to the menu and a start with
 *   no countdown end 60 fields after their first picture instead; pictures/s is Aurora's own count over the line's time;
 * - the game thread's waits: every lock or wait of ours it sat in since the ask (app_seam_waited: the machine colours,
 *   a dropped race's read, the host units' mutexes when they were held).
 * The game's thread only. Nothing of the game reads any of it.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_SEAM_H
#define APP_SEAM_H
#ifdef __cplusplus
extern "C" {
#endif

double app_seam_now(void);                 /* the host's clock in seconds (any thread) */
void app_seam_ask(const char *what);       /* a start is asked now ("Solo race", "replay", "back to the menu", ...) */
void app_seam_new_race(void);              /* the next field that shows something is the asked race's first picture */
void app_seam_frame(int unshown);          /* app_frame: each field of the shown race, shown or not */
/* the game's thread sat `seconds` in a lock or wait of ours (said by name); any other thread's call is left out */
void app_seam_waited(const char *what, double seconds);
void app_seam_game_thread(void);           /* main(): this thread is the game's */
/* The long frames (app_main.c "Long frames"): a named part of the host's work in the shown race's frame (the cut, the
 * old race freed, ...), said in that frame's line when it was long. The game's thread only; summed by name (a string
 * literal, compared by pointer). The waits in our locks (app_seam_waited) are summed per frame too. */
void app_seam_part(const char *what, double seconds);
/* the frame's parts as "WHAT N ms, ..." into out (empty: none), then cleared for the next frame */
void app_seam_parts_take(char *out, unsigned size);

#ifdef __cplusplus
}
#endif
#endif
