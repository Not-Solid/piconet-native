/* sim_rules_lanes.c: the lanes' serial points (sim_lanes.h; rule-sites-lanes.tsv puts the calls at the places). Not an
 * image rule: no race changes by it. On the game's thread (every race, every step but a lane's job) the hook is NULL
 * and the call is a test.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_lanes.h"
#include "sim_image.h"

SIM_THREAD void (*sim_lane_hook)(int why);
SIM_THREAD int sim_lane_setting_used;

void sim_rule_lane_serial(int why)
{
    void (*const hook)(int) = sim_lane_hook;
    if (hook)
        hook(why);
}

void sim_rule_lane_setting_put(void) { sim_s32(SIM_IMG_SEAT_BLOCK + SIM_IMG_SEAT_SETTING, 0); }
