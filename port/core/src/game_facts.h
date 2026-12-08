// The game's and the mod's addresses, offsets and masks for the core's sources, by their names: the facts table
// (port/facts/game.tsv; generated: port/facts/generated/facts.h, which fzgx/guest.h includes). No game address is
// typed in this folder as a number. This file is the two short names the core's sources say them by.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <array>
#include <cstdint>

#include "fzgx/guest.h"

namespace fzgx
{
namespace table = layout;  // the mod's memory: the data window's names, and every offset's address (NAME_AT)
// game::NAME is the header's own fzgx::game: main memory, main.rel, a machine's block, the checksum's masks

// The courses' declared properties (the facts table's `courses` rows; course: the race block's course word). Every
// place that acts on one reads it here (the native C reads the same rows: port/native/sim/gen_facts.py), never a
// course number of its own.
// The drawing feeds the step (game::DRAWING_FEEDS_STEP, course 41): a race there is what its own game drew and its
// camera followed, so no frame's drawing is skipped or left undrawn, and no other racer is followed.
constexpr bool DrawingFeedsStep(std::uint32_t course) { return game::OnCourse(game::DRAWING_FEEDS_STEP, course); }
// Hazard objects push and damage machines (game::HAZARD_COURSES: 37, 38, 41).
constexpr bool HazardCourse(std::uint32_t course) { return game::OnCourse(game::HAZARD_COURSES, course); }
}  // namespace fzgx
