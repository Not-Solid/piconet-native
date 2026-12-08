/* app_alone.h: a real race runs alone.
 *
 * The owner's rule (2026-11-17): "When a real race has started, we should be cleaning up any other objects like that
 * running in the background as a rule." A real race is one the player or a recording races: Solo, Practice, a race of
 * the lobby, a replay (later Time Attack, Grand Prix, Story); the menu's demo is not one. When it starts, every other
 * race and what belongs to one is ended and freed, and nothing of the menu's runs or sounds until the menu is back.
 *
 * ONE place: every race from the menu becomes the shown race through app_direct.c's race_shown, which calls
 * app_alone_begin; nothing is ended page by page. What ends there, and whose code ends it:
 *   the menu                  off (app_menu_race_shown: its picker and drive ended, the Garage's edit kept, its music
 *                             wanted no more); it draws nothing and runs no page from here
 *   the menu's music          the Garage's Feather, the engine's two decks and its preview deck fall silent in a quarter
 *                             of a second (app_sound_host_music_end), the engine's source and reads end
 *                             (app_music_race_alone), and the decks' tracks are given back once silent
 *   other races               the demo is freed by the cut itself; the demo's next course, a race prepared before START
 *                             or let go, a live fade's outgoing race are dropped where the race is asked (app_races.c
 *                             app_races_want_race, app_races_drop); none can be made until the way back
 *   the Garage's instance     parked: a job of its still out is held where it stands from the race's ask on, none is
 *                             taken, and a request to it is counted as a fault (app_races_alone). Its memory stays
 *                             (README-instances.md: it lives as long as the program; the stand, the room and CHOOSE's
 *                             41 machines would be loaded again at every way back)
 *   the graphics preparation  held (app_prepgfx_frame, from the menu's frame: app_menu_racing)
 * The race's own are not "other": its course map's worker, the rollback worker.
 * The one exception (the seamless way back, app_direct.c): from the race's hand-back the demo's next race loads behind
 * the race's end fade, and the menu's music source starts under it.
 *
 * The census (app_alone_frame, each frame of the shown race): what else lives is counted, and said
 *   alone: WHAT: at its GO nothing else runs (...)            once a race, a second and a half after it was shown and
 *                                                              past its GO (or at its hand-back, before a GO)
 *   alone: BROKEN: WHAT: ...                                   whenever something lives that may not, each new case
 * tools/seam-check.sh and seam-online.sh want the first of every race and none of the second.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_ALONE_H
#define APP_ALONE_H
#ifdef __cplusplus
extern "C" {
#endif

void app_alone_asked(void);              /* a race is asked to race now (START, a match start, PLAY) */
void app_alone_begin(const char *what);  /* its first moment as the shown race: the one place */
void app_alone_way_back(void);           /* it hands back: the way back's demo and its music may come from here */
void app_alone_end(void);                /* the demo is the shown race again, or the ask was refused */
int app_alone(void);                     /* 0 no real race, 1 asked, 2 it runs alone, 3 on its way back */
void app_alone_frame(void);              /* the shown race's frame: the census */

#ifdef __cplusplus
}
#endif
#endif
