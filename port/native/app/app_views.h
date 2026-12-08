/* app_views.h: views, the program's side (app_views.c; README-views.md): what each view shows and when it lives. The
 * instances are app_races.c's (app_races.h "Views"), the drawing the menu's (menu.h menu_view_*).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_VIEWS_H
#define APP_VIEWS_H
#ifdef __cplusplus
extern "C" {
#endif

/* each shown frame (app_menu.c, after the menu's update): views booted, shown, let go, looped */
void app_views_frame(void);
/* view v's replay file (its instance's title request: app_direct.c view_enter); NULL none */
const char *app_views_replay(int v);
/* a race is asked (app_direct.c): 1 while a view lives (each one is asked to leave now: a view's replay holds the core's
 * one session), 0 none */
int app_views_busy(void);
/* the program's end: each view's line (always, when one ever lived) */
void app_views_report(void);
/* view v's live lobby race (its instance's title request: app_direct.c view_enter): the spectator's match start text
 * and its relay's host (README-views.md "The live lobby view"); NULL none (then its replay, app_views_replay) */
const char *app_views_watch(int v, const char **relay);

/* The live lobby view (README-views.md "The live lobby view"): another lobby's race as it runs now, for the Quick Play
 * page's hero card, in view app_hero_view(). Test switch APP_HERO=1, off by default (every call then does nothing and
 * app_hero_ask says -1). All on the game's thread; the menu reaches them by weak declarations (menu_hero.c).
 *   app_hero_ask      the page wants lobby `lobby_id`'s live race this frame, drawn at 1 / `scale` of the picture: called
 *                     every frame it is wanted (a frame without the ask lets it go). 0 asked or live; -1 none possible
 *                     (off, no spectator's start for that lobby)
 *   app_hero_ready    1 once it has caught up with live and its first live picture is kept: the page cuts from the
 *                     course's still to it (menu_hero_lay)
 *   app_hero_let_go   at once: the page left, a race asked (app_views_busy lets it go too)
 *   app_hero_handover JOIN on the hero card: its race goes on into the lobby, the lobby's picture once in (render1-vk152) */
int app_hero_ask(const char *lobby_id, int scale);
int app_hero_ready(const char *lobby_id);
int app_hero_view(void);
void app_hero_let_go(const char *why);
void app_hero_handover(const char *lobby_id);
/* SPECTATE over the lobby's picture: its view's race taken as it runs, the race behind the shown one (render1-vk150):
 * 1 taken; 0 not yet; -1 no such view */
int app_views_watch_take(void);
/* ... and back: START off it, the race view 1's again as it runs, the lobby's picture (render1-vk152) */
void app_views_watch_back(const char *lobby_id);

#ifdef __cplusplus
}
#endif
#endif
