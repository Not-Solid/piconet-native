/* app_prepgfx.h: the graphics cache's stamp, written when the start's cover lifts (app_prepgfx.c)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_PREPGFX_H
#define APP_PREPGFX_H

/* Before Aurora's start (a menu run with Aurora): whether Aurora's folder holds a whole cache for this runtime, these drivers
 * and this lighting form (its stamp), said in the log; APP_PREPGFX_EXIT read. */
void app_prepgfx_decide(const char *aurora_dir, const char *library);
/* The start's hold is over (app_main.c start_gate): once the renderer has nothing left to make under the cover, the stamp is
 * written (when it was not this one's), and with APP_PREPGFX_EXIT=1 the program ends. */
void app_prepgfx_start_over(void);
/* Each menu frame (the game's thread): APP_FRAME_STATS=1's frame times */
void app_prepgfx_frame(void);

#endif
