/* app_flow.h: where the player is, in one line, and THE FLOW CHECK (app_flow.c; fzgx-docs agent_docs online-flow/flow-map.md)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_FLOW_H
#define APP_FLOW_H
/* each frame (app_menu.c app_menu_frame, after the pad's owner): the state put together, a line at each change */
void app_flow_frame(void);
/* the counts' line (every 3600 frames, and at the run's end) */
void app_flow_line(void);
/* a shown race left: by the world change's way back (app_direct.c way_back_cut), by the game's own hand-back (the one
 * exception, app_direct_hand_back) */
void app_flow_way_back(void);
void app_flow_hand_back(void);
/* the state now, as the last line said it (the driver's state: "flow") */
const char *app_flow_where(void);
#endif
