/* sim_rules_core.c: the rule sites of the computer drivers, the simulation's generator and the CPU seed (rule-sites.tsv;
 * the image's sites_cpu.py, sites_generator.py and sites.py `cpu_seed`). Each reads the words its image routine reads.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"

/* The mode test every site of the image makes first: [memmap.MODE] != 0, a race (not a plain start). */
int sim_rule_race_on(void) { return sim_img_race_on(); }

/* cpu_refs, cpu_leader: the rubber band is off in a race whose race block says so (RACE_RUBBER_BAND_ON 0: every race
 * and practice from 0.4.0); 1 (a replay recorded before) and a plain start take the stock way. */
int sim_rule_band_off(void) { return sim_img_race_on() && sim_img_race(SIM_IMG_RACE_RUBBER_BAND_ON) == 0; }

/* simgen_cpu, simgen_hazard: the word the race's own draws step, 0x801A63C0 + SIM_GENERATOR_SHIFT (the shift is 0, the
 * executable's word, unless the frame routine seeded the simulation's own generator for this step: sim_frame.c).
 * The sites read the shift without the mode test, as the image's routines do. */
uint32_t *sim_rule_simgen(void)
{
    return SIM_P(uint32_t, SIM_IMG_EXECUTABLE_GENERATOR + sim_g32(SIM_IMG_SIM_GENERATOR_SHIFT));
}

/* cpu_seed: fn_1_F47AC in a race gives the race block's CPU seed. */
uint32_t sim_rule_cpu_seed(void) { return sim_img_race(SIM_IMG_RACE_CPUSEED); }
