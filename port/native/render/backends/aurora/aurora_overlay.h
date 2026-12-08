// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// aurora_overlay: the colour filter of the whole window (its pass: lib/gx/overlay_vk, run by the frame tail).
#pragma once

#include <stdint.h>

// Aurora's thread, Aurora up: the filter of the start's switch (AURORA_COLOURBLIND) set
void aurora_overlay_start();
// The colour filter while running (aurora_present_settings, Aurora's thread): 0 off, 1 deuteranopia, 2 protanopia, 3 tritanopia;
// from the next present
void aurora_overlay_colour_filter(int kind);
