/* sim_rules_lanes.c: the lanes' serial points (sim_lanes.h; rule-sites-lanes.tsv puts the calls at the places). Not an
 * image rule: no race changes by it. On the game's thread (every race, every step but a lane's job) the hook is NULL
 * and the call is a test.
 * SPDX-License-Identifier: GPL-3.0-or-later */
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
