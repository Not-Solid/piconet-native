// Drawing fixes the core makes in a course the game has loaded, in memory, never in a disc file. One so far: the Mute
// City ground's lights (the launch file's "muteCityGroundFix", on unless false).
//
// The game: a course file's placed object (0x40 bytes; header +0x48 the count, +0x54 the list, which the loader
// stcoli.c fn_1_13B98 uses in place, its offsets made pointers) starts with a word of flags that the course object
// draw (burner.c fn_1_9BBE4, 0x9C3A0 and 0x9C5F0) reads for each placement: with bit 0x800 the object is drawn with
// fn_1_56000(1, 3, 0), the draw settings' Z mode (GXSetZMode through fn_1_563E4 -> fn_80074918 -> fn_80037BC0):
// compare on, GX_LEQUAL, no depth write, and the mode goes back to update on after it. The game sets it on its
// overlapping translucent objects (leaves, smoke, glares, the dash plates' signs) and on MUT_GROUND_A, the city's
// ground lights below the road (bg_mut.gma: four translucent meshes, one alpha-blended and three additive), on Sonic
// Oval (course 36: 0x0021E80F). Twist Road (1), Serial Gaps (3) and the Mute City story course 43 place the same model
// with 0x0021E00F: drawn with depth writes, its first mesh hides the later light layers behind it (fzgx-docs
// research/layer-blending.md section 1.3).
//
// The fix: once a course is loaded, the placement whose model (its scene object's first level of detail) is
// MUT_GROUND_A and whose flags have all four texture scroll entries (0x1E000: the Mute City venue's copy of the model,
// as on 1, 3 and 43) gets bit 0x800, as Sonic Oval's has. The story courses 37, 49 and 50 place other ground models
// under that name with one scroll entry (0x0020200F) and are left as they are. Drawing only: the bit is read by the
// draw alone (the steps' walks over the placements, fn_1_15578's walls and fn_1_163BC's mines, test other bits), and
// the state checksum covers only the machines. Off ("muteCityGroundFix": false): nothing is written.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "fzgx/guest.h"

namespace fzgx::course_fix
{
// A field's part, in a race, a playback or a plain start: with `on`, the loaded course's MUT_GROUND_A placement gets its
// no-depth-write bit if it lacks it (one look at its word a field once found; a walk of the placements when the course
// changes). Off: nothing.
void Field(Guest& g, bool on);
}  // namespace fzgx::course_fix
