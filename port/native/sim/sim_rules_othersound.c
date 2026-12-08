/* sim_rules_othersound.c: other racers' player sounds turned down (port/image/routines/othersound.py;
 * rule-sites-othersound.tsv), in a race of ours. Before a player-only sound of a machine the camera does not follow, the
 * volume command sent is the voice's volume times the setting / 256, and the voice's own volume is sent again after
 * the sound, so the engine and what CPUs make too keep the game's volume. The control block's words, as the image's:
 *   +528  the voice's volume + 1 to send again after the sounds (0: none)
 *   +548  the setting + 1 (the launcher's "other racers' sounds": 257 full, 132 quieter, 1 off; 0: SCALE), written by
 *         the core's boot (boot.cpp OnFrame: OTHER_SOUNDS, the match's otherSounds)
 * Presentation only (the sound system's memory is not the step's).
 *
 *   boost, boost_next   fn_1_A31E4: the boost's start (0x15) and its voice loop's next voice
 *   lean, lean_end      fn_1_A3654 (the machine sound update fn_1_739C's): at its CPU check, before the lean sounds and
 *                       the destroyed alarm, the scaled volume sent only for a machine the camera does not follow; the
 *                       voice's own volume sent again on its way out
 *   slide, slide_next   fn_1_A3C78: the volume before the sound 0x0F, and its voice loop's next voice
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"

#define OS_SCALE 131u     /* / 256 = 0.51 (othersound.py SCALE) */
#define OS_RESTORE 528u
#define OS_SETTING 548u

/* the volume to send before the sound of `machine` (the voice's `volume`), `followed` the camera's machine
 * (camera_get_mode, fn_1_6A80) */
uint32_t sim_rule_os_volume(int32_t machine, uint32_t volume, int32_t followed)
{
    if (!sim_img_race_on() || machine == followed || volume == 0)
        return volume;
    sim_img_control_set(OS_RESTORE, volume + 1u);
    uint32_t scale = sim_img_control(OS_SETTING);
    scale = scale ? scale - 1u : OS_SCALE;
    return volume * scale >> 8;
}

/* lean (fn_1_A3654 at its CPU check: `machine` its first argument, the machine's index as a pointer, as the decomp
 * declares it; `volume` its voice's, .bss 0x6EA98 + 0x74E + 0x14 x voice; `followed` the camera's machine): the scaled volume + 1 to send, 0 to send
 * nothing (the camera's machine, or a silent voice), as othersound.py's lean helper sends only then */
uint32_t sim_rule_os_scaled(const void *machine, uint32_t volume, int32_t followed)
{
    if (!sim_img_race_on())
        return 0;
    const int32_t m = (int32_t)SIM_A(machine);
    if (m == followed || volume == 0)
        return 0;
    return sim_rule_os_volume(m, volume, followed) + 1u;
}

/* after the sound: the voice's volume + 1 to send again, 0 none (the word cleared) */
uint32_t sim_rule_os_again(void)
{
    const uint32_t again = sim_img_race_on() ? sim_img_control(OS_RESTORE) : 0;
    if (again)
        sim_img_control_set(OS_RESTORE, 0);
    return again;
}
