/* sim_lanes.h: what the step's code knows of lanes (port/native/app/app_partial.cpp "Lanes"; handbook/sim.md "Lanes"):
 * CarCalc's machine jobs of one batch run on several threads over the one arena, each job with its own record of the
 * locked cache, and their results are taken in game order on the game's thread. A job on a lane must never write
 * what another job reads, outside its own machine's records: at each place where the game's code does (the effects,
 * sound, the rumble, a mine's hit, the hand-over to a computer driver: rule-sites-lanes.tsv and the rule C that calls
 * sim_rule_lane_serial), the job stops there, before its write, and runs again on the game's thread in its turn, with
 * every job after it (a serial point). Off a lane every call here is nothing.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_LANES_H
#define SIM_LANES_H
#include <stdint.h>
#ifndef __cplusplus
#include "sim_inst.h"   /* SIM_THREAD */
/* the lane's stop (app_partial.cpp LaneSerial): set on a lane's thread while it runs a job, NULL otherwise; it never
 * returns (the job's context is left: its writes were its own records' and its lane's, which the game's thread puts
 * back). `why` names the place (SIM_LANE_*), for the stop line's counts. */
extern SIM_THREAD void (*sim_lane_hook)(int why);
void sim_rule_lane_serial(int why);
#define sim_on_lane() (sim_lane_hook != 0)
/* the seat's machine setting on a lane (sim_rules_seat.c): its word (the seat block's SEAT_SETTING) is the running
 * job's alone between fn_1_331EC's begin and end, so a lane keeps it in its thread; the game's thread then writes the
 * word's end (0) at that job's turn (sim_rule_lane_setting_put) */
extern SIM_THREAD int sim_lane_setting_used;
void sim_rule_lane_setting_put(void);
#endif
/* (C++, app_partial.cpp: the places' numbers alone; it declares the hooks with the program's convention) */
enum {
    SIM_LANE_MINE = 1,      /* fn_1_163BC: a course object hit (its flags, read by every later job's own test) */
    SIM_LANE_RUMBLE,        /* fn_1_F7338's lookup (sim_rule_rumble_lookup): another machine's port and flags, pad 0's slot */
    SIM_LANE_SOUND,         /* fn_80067898 (sim_rule_sound_queue_muted: the commands' counts), fn_80067344 */
    SIM_LANE_EFFECTS,       /* the effects and their generator (effect.c, effect_car.c, avline.c fn_1_584AC) */
    SIM_LANE_HANDOVER,      /* a machine handed to a computer driver (fn_1_C489C), the heap (fn_1_3F8C, fn_80009830) */
    SIM_LANE_TARGET,        /* fn_1_8D894 (the CPU target's words, .bss 0x6D868) */
    SIM_LANE_STORE,         /* LCStoreBlocks (app_os.c): a copy out of the locked cache into main memory */
    SIM_LANE_COPY,          /* a copy out of the locked cache into main memory outside the job's records (ppc_mem.c) */
    SIM_LANE_FAULT,         /* an access of the arena's own locked cache the record did not see */
    SIM_LANE_IRQ,           /* OSRestoreInterrupts / OSEnableInterrupts (app_os.c): the game's thread delivers held interrupts there */
    SIM_LANE_WHYS
};
#endif
