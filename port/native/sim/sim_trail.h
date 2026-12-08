/* sim_trail.h: a boost trail's colour, one level for every trail (the owner, 2026-11-17: "We lock their brightness
 * and richness. And just let them set the color."). On its own, with no other header, so the picture's sites
 * (sim_rules_picture.c, through sim_image.h), the Garage (menu_garage.c) and the settings (app_core.cpp) hold a
 * colour with the same sum.
 *
 * A trail colour is a hue and nothing else. Its strongest part is SIM_TRAIL_BRIGHT and its weakest SIM_TRAIL_PALE.
 * The brightness is the game's own: its nozzle colours (the machines' .fmi nozzle entries, +0x60 idle and +0x6C boost)
 * are 204 at the strongest and 153 at the weakest on 95 of the disc's 98 stock nozzles (Blue Falcon's idle 153 153
 * 204). The richness is three times the game's (weakest 51, richness 0.75 against the game's 0.25): at the game's own
 * the flame burnt near white and the hues were hard to tell apart (the owner, the same day: "I do want stronger
 * colour"); at 51 the weak parts still add up to a white core where the flame's sprites lie over each other, so a
 * boost glows. The game's own flame is a trail of none (0), never a colour held here. The flame's textures are grey
 * and added to the picture, so a dark colour drew nothing: no trail is darker than the game's own now, the player's,
 * a saved one or one another player sends.
 * sim_trail_locked: `rgb` RRGGBB held to the level, its hue kept (whole numbers: holding it again gives the same); 0
 * for a colour with no hue (a grey, black, white): the game's own.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_TRAIL_H
#define SIM_TRAIL_H
#include <stdint.h>

#define SIM_TRAIL_BRIGHT 204u
#define SIM_TRAIL_PALE 51u
static inline uint32_t sim_trail_locked(uint32_t rgb)
{
    const uint32_t c[3] = {rgb >> 16 & 0xFFu, rgb >> 8 & 0xFFu, rgb & 0xFFu};
    const uint32_t most = c[0] > c[1] ? (c[0] > c[2] ? c[0] : c[2]) : (c[1] > c[2] ? c[1] : c[2]);
    const uint32_t least = c[0] < c[1] ? (c[0] < c[2] ? c[0] : c[2]) : (c[1] < c[2] ? c[1] : c[2]);
    if (most == least)
        return 0;
    const uint32_t span = most - least, room = SIM_TRAIL_BRIGHT - SIM_TRAIL_PALE;
    uint32_t o = 0;
    for (int i = 0; i < 3; i++)
        o = o << 8 | (SIM_TRAIL_PALE + (2u * room * (c[i] - least) + span) / (2u * span));
    return o;
}

#endif
