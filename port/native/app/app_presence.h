/* app_presence.h: the player's status on Discord ("Playing Piconet", then what the player does), the launcher's
 * presence (Launcher.Core Presence.cs, DiscordPresence.cs, DiscordLink.cs) in the native program. It only reads the
 * program's state (the lobby's view, the core's race, the board's snapshot) and talks to the player's own Discord by
 * its local IPC (Windows: \\.\pipe\discord-ipc-0..9; Linux: discord-ipc-N under XDG_RUNTIME_DIR, TMPDIR, TMP, TEMP or
 * /tmp) on a thread of its own: the frame never waits on Discord. handbook/app.md "Discord status".
 *
 * On for a player's start only (a window shown, not a hidden run) with settings.json "showOnDiscord" (true by
 * default, as the launcher's). Off in every hidden or headless run, unless the test variable names an endpoint:
 *   PICONET_DISCORD_PIPE=NAME   Windows: a pipe's name (\\.\pipe\NAME, or the whole \\.\pipe\... path); Linux: a unix
 *                               socket's path. Only that endpoint is tried, whatever the window; a name with
 *                               "discord-ipc-" in it is refused (a test never reaches the owner's own Discord).
 *   PICONET_DISCORD_GAP_MS=N    (tests) the least time between two cards, 5000 by default (the launcher's LeastGap)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_PRESENCE_H
#define APP_PRESENCE_H

/* once a frame (app_main.c app_frame, after app_lobby_frame): the card the program's state makes now, handed to the
 * thread when it changed (a few reads every quarter second; never a wait). The first call decides on or off. */
void app_presence_frame(void);

/* Options' "Discord status" (app_menu.c apply_now, at the start and at each change of a setting): off, the card is
 * cleared at once and none is shown; on, the card comes back (the link made now when the start had it off). Nothing
 * when it is as it was. Never a wait. */
void app_presence_setting(int on);

/* the thread stopped (its card cleared, the connection closed): atexit, registered by the first frame that starts it */
void app_presence_stop(void);

#endif
