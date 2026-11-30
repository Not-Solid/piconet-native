// SPDX-License-Identifier: GPL-3.0-or-later
// aurora_overlay: the colour filter of the whole window (its pass: lib/gx/overlay_vk, run by the frame tail).
#pragma once

#include <stdint.h>

// Aurora's thread, Aurora up: the filter of the start's switch (AURORA_COLOURBLIND) set
void aurora_overlay_start();
// The colour filter while running (aurora_present_settings, Aurora's thread): 0 off, 1 deuteranopia, 2 protanopia, 3 tritanopia;
// from the next present
void aurora_overlay_colour_filter(int kind);
