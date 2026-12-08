/* sim_rules_playersound.c: the local racer's player sounds (rule-sites-playersound.tsv), the sound half of
 * port/image/routines/seatport.py (its rumble half is sim_rules_rumble.c), as the recomp's image asks for them.
 *
 * Fourteen sound starts of a machine are a player's only. Each is guarded by the machine's player index (+0x475; -1:
 * not a player) and then by its flags against 0x04000200 (0x04000000: driven by a CPU, fn_1_8D894's hand-over, which
 * a versus player gets only at the finish; 0x200: a CPU's rules): the contact pair's 0xA9092100 for each machine of a
 * contact (fn_1_239C4), the crash bit's 0xA9072100 / 0xA9072200 (fn_1_248C0), the breakdown's and the KO's 0xA9091200
 * (fn_1_24A4C, fn_1_2BA48) and the restore's eight (fn_1_2BF8C: 0xA9092200, 2300, 2500, 2600, 2400, 0xA9061C00, 2400,
 * 1200). In a race of ours only seat 0 has a player index (0) and it carries 0x04000000 from its first step (the
 * hand-over to a CPU driver, sim_seat.c), every other seat -1: none of them played for anyone. So, as seatport.py:
 *
 *   player_index  SOUND_SITES' +0x475 reads (helpers s24, s25, s29, s30: follow.py `follow`): 0 for the local racer's
 *                 machine (its index, +4, the slot 'FZSI' +4: the seat the camera and the HUD follow; in a replay
 *                 the racer watched) and -1 for every other
 *   player_mask   the mask after it (`addi r0, r3, 0x200`, the flags 0x04000200 a player's sound skips; seatport.py
 *                 `mask`): 0x200, plus 0x04000000 once the machine has finished (+0 bit 0x10000), as the hand-over
 *                 sets it for a versus player then; reached for the local racer only (the read before it gives the
 *                 others -1), and counted at the control block's +712 on a step run for the first time (+488 clear)
 *
 * In a plain start (the mode word 0) each leaves the game's own reading. Nothing here writes the simulation's memory:
 * what changes is whether a sound command is queued (fn_1_A2D84 -> fn_80067898), which no step reads; a step
 * simulated again queues none (sim_rules_mute.c sim_rule_sound_queue_muted). The count is the control block's (the
 * image's own, never rolled back); on a lane it is written only past the sound's serial point (sim_lanes.h), as the
 * queue that follows it is.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"
#include "sim_lanes.h"

#define LOCAL_SEAT (SIM_IMG_SLOT + 4u)     /* the slot 'FZSI' +4: this game's seat */
#define CTL_RESIM 488u                     /* seatport.py RESIM (mute.py): the step about to run was simulated before */
#define CTL_SOUNDS 712u                    /* seatport.py SOUNDS: player-sound checks the local racer reached */
#define PLAYER_SKIPS 0x04000200u           /* the game's mask: driven by a CPU, a CPU's rules */

/* the +0x475 read (`index` the byte's place in the machine's record) */
int32_t sim_rule_player_index(const void *index)
{
    const int8_t own = (int8_t)sim_ld8(index);
    if (!sim_img_race_on())
        return own;
    const int16_t seat = (int16_t)sim_ld16((const uint8_t *)index - 0x475 + 4);
    return (int32_t)seat == (int32_t)sim_g32(LOCAL_SEAT) ? 0 : -1;
}

/* the mask the machine's flags (`flags`, the word the site tests) are tested against */
uint32_t sim_rule_player_mask(uint32_t flags)
{
    if (!sim_img_race_on())
        return PLAYER_SKIPS;
    if (sim_img_control(CTL_RESIM) == 0) {
        sim_rule_lane_serial(SIM_LANE_SOUND);   /* (the count is every job's, as the sound queue's) */
        sim_img_control_set(CTL_SOUNDS, sim_img_control(CTL_SOUNDS) + 1u);
    }
    return 0x200u | ((flags & SIM_IMG_MACHINE_FLAG_FINISHED) ? 0x04000000u : 0u);
}
