/* app_shuffle.h: the track shuffle (experimental; Practice's "Track shuffle (experimental)", app_modes.cpp): a race
 * alone on the track whose course changes at every lap's line but the last, faded in while driving
 * (README.md "The track shuffle").
 *
 * The switch is the menu's course switch (app_races.h: two races at once, the live fade): right after the race's GO and
 * after each switch the next course (a shuffle bag over the demo's course list, no repeats) boots and loads beside the
 * shown race in its spare time, as a race of the race block's (the game's own set-up, intro and countdown, all unseen);
 * past its gate the demo's CPU record drives its machine to just past its start line, and it waits there, warmed. At the
 * line the shown race asks the cut; the new race is the session's from its next step (the data window carried, the
 * practice's undo log begun again: app_core_course_moved) and its machine takes the player's speed, energy, boost, laps
 * and clocks (shuffle_carry). Never recorded (a replay holds one course).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef APP_SHUFFLE_H
#define APP_SHUFFLE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* a race of the menu asked with the track shuffle (app_direct.c app_race_ask): its laps and its first course; _end at
 * its hand-back or refusal (a preloaded race not shown is dropped: app_races_drop) */
void app_shuffle_arm(uint32_t laps, uint32_t course);
void app_shuffle_end(void);
/* the race of the menu shown is a track shuffle */
int app_shuffle_on(void);
/* the shown race's step site, after the frame's steps (app_step.c): the next course asked, the line watched */
void app_shuffle_frame(int running);
/* the next course's background race, running: its machine is just past its start line (it waits there) */
int app_shuffle_at_line(void);
/* the cut (app_races.c app_races_cut), the outgoing race still the one running: the player's machine taken */
void app_shuffle_take(void);
/* the new race, resumed at its line as the shown one (app_step.c): the machine taken written into its seat 0 */
void app_shuffle_arrive(void);
/* the outgoing race's step site while it fades (app_step.c): seat 0 keeps the player's last row (no core writes its
 * rows any more) */
void app_shuffle_outgoing_row(void);

#ifdef __cplusplus
}
#endif
#endif
