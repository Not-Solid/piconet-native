/* sim_rules_rumble.c: the local racer's rumble (rule-sites-rumble.tsv), as the recomp's image asks for it:
 *
 *   rumble_port    routines/seatport.py's RUMBLE_SITES: the 18 reads of a machine's pad port (+0x474) just before a
 *                  rumble request (fn_1_F7338(port, kind, frames)) in the contact pair fn_1_239C4, the KO fn_1_25004,
 *                  the wall response fn_1_266A8, the boost fn_1_26F34, the track query fn_1_2A694, the wall corner
 *                  fn_1_2A8D0 and fn_1_2BA48. In a race of ours no machine has a port (the hand-over took seat 0's),
 *                  so the helper (follow.py follow) gives port 0 for the local racer's machine (its index, +4, the
 *                  slot 'FZSI' +4) and -1 for every other
 *   rumble_lookup  seatport.py LOOKUP_SITE, fn_1_F7338's `bl fn_1_866B4` (the port's machine): port 0 is the local seat
 *                  (counted at control block +708), any other port the game's own lookup
 *   (sites.py `rumble`, mute.py, is sim_rules_mute.c's)
 *   rumble_word    fn_1_F7338's kind and frames, numbers the decomp's prototype calls pointers (not an image rule: the
 *                  generator's side of it; see the function)
 * In a plain start (the mode word 0) each leaves the game's own reading. Nothing here writes the simulation's memory:
 * the requests land in pad 0's slot (.bss 0x7F02C), which no step reads; the rumble task (fn_1_F7128, RumbleMain, a
 * presentation task) drives the motor through PADControlMotor (port/native/app/app_pad.c), held still by the core's
 * RumbleAllowed (app_input.c).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"
#include "sim_lanes.h"

#define LOCAL_SEAT (SIM_IMG_SLOT + 4u)   /* the slot 'FZSI' +4: this game's seat */
#define CTL_RUMBLES 708u                 /* seatport.py RUMBLES: rumble requests asked for pad 0 by the local racer */

int32_t sim_rule_rumble_port(const void *port)
{
    const int8_t own = (int8_t)sim_ld8(port);
    if (!sim_img_race_on())
        return own;
    const int16_t index = (int16_t)sim_ld16((const uint8_t *)port - 0x474 + 4);
    return (int32_t)index == (int32_t)sim_g32(LOCAL_SEAT) ? 0 : -1;
}

extern int fn_1_866B4(int8_t);
int32_t sim_rule_rumble_lookup(int8_t port)
{
    sim_rule_lane_serial(SIM_LANE_RUMBLE);   /* (the lookup reads other machines' records; the request writes pad 0's slot) */
    if (!sim_img_race_on() || port != 0)
        return fn_1_866B4(port);
    sim_img_control_set(CTL_RUMBLES, sim_img_control(CTL_RUMBLES) + 1u);
    return (int32_t)sim_g32(LOCAL_SEAT);
}

/* fn_1_F7338(port, kind, frames): kind and frames are numbers (r4, r5; fn_1_F73A8 stores them as words), the decomp's
 * prototype says void *. Callers writing (void *)N reach here as the generator's address N (SIM_P: a host pointer in the
 * arena's window), the wall response (fn_1_266A8) and the track query (fn_1_2A694) pass the bare number through their
 * own prototypes. Either way: N. */
uint32_t sim_rule_rumble_word(void *arg)
{
    const uint64_t d = (uint64_t)((const uint8_t *)arg - ppc_mem_bias);
    if (arg && d != 0 && d <= 0xFFFFFFFFu)
        return (uint32_t)d;
    return (uint32_t)(uintptr_t)arg;
}

/* For the host's RumbleAllowed (app_input.c): whether the local seat is the player's own this step, as the session's
 * RumbleWanted asks (net/rumble.cpp: not a playback, not while the AI drives the seat, not once it is over the line).
 * A plain start: 1. A race of ours in a session (control block +116): the seat's record at the step is not "the AI
 * drives" (rejoin.cpp PadFor's own_from: the menu's demo race, sim_demo_record, until the player drives it), and the
 * machine not over the line; a playback is the core's to refuse (RumbleAllowed). Outside one (a race from a data
 * window: the local seat from the pad, standin.py's capture): 1 until the machine is over the line. */
int sim_rule_rumble_local_drives(void)
{
    if (!sim_img_race_on())
        return 1;
    const uint32_t seat = sim_g32(LOCAL_SEAT);
    if (seat >= 30 || seat >= sim_img_machine_n())
        return 0;
    if (sim_img_control(116) != 0) {
        const uint32_t idx = sim_img_control(120) != 0 ? sim_img_control(124) : 1023u;
        if (sim_g8(SIM_IMG_INPUTS + (((idx & 1023u) * 30u + seat) << 3) + 1) == 0x80)
            return 0;
    }
    return (sim_g32(sim_img_machine(seat)) & SIM_IMG_MACHINE_FLAG_FINISHED) == 0;
}
