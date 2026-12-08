// Rivals drawn smoothly through rollbacks: the image's smooth.py (port/image/routines/smooth.py, which says why) ported
// to the native program with its own rule per seat (below), on the image's memory (layout::SMOOTH in the data
// window, 48 bytes a seat, its globals at +0x600, its log at layout::SMOOTH_LOG), so that every reader of the image's
// record reads it natively too: the shadow's and the effects' sites (sim_rules_picture.c, the image's
// sites_shadow.py and sites_effects.py), the hit display's lunge (hits.cpp ShrinkLunges), the spectator's places
// (spectate.cpp), the pictures between (runahead.cpp) and the race's summary (playback.cpp ReportPresentation).
//
// A rollback puts a rival whose inputs were guessed wrong where it really is. Each rival keeps its own offset, made
// by its own corrections only (not the image's rule, which held every rival's offset on any frame that corrected any
// seat and rebuilt it from a dead-reckoned place: with a rollback in nearly every frame, a 30-seat race at depth 8 or
// more, it held offsets of 30+ units for many frames; agent_docs/rivals-1/DESIGN.md "Part 3"): when a rollback moved
// a rival's place at the step last drawn (the race's place drawn then, the entry's +0, against the re-run's place
// at that same step), that difference is added to its offset, and every frame every offset shrinks to 0.85 of itself.
// An isolated correction (none for this rival the frame before) is added whole, so the rival is drawn on from where
// it was and the difference fades from the next frame: the image's look, which the owner kept (2026-12-08). One in a
// run of corrections, frame after frame, fades from its own frame (it moves 0.15 of itself at once): added whole, such
// a sum crossed the 50-unit snap and jumped (measured: agent_docs/rivals-1/DESIGN.md); so does a whole one that would
// snap where the faded one does not. A rival no rollback moved is drawn where the race has it once its offset is
// gone. A correction too large even faded (over 50 units: a restore) is shown as the race has it, the offset before
// kept as it was. The offset snaps to 0 below 0.01 or when it is not a number. A machine on the road keeps
// only the offset's part along the road (its part along the up vector, +0x1BC, is cut: a straight line between two
// points of a curved road cuts through it); one in the air (flags bit 0x2) keeps it all. A frame advancing more than
// 30 steps, a rival with no frame before, starts over with none. The local racer and the racer the camera follows
// are never smoothed (the owner's rule: the own view is the true state).
//
// What is written: the drawn translation (+0x158, +0x168, +0x178) of each smoothed machine, at list 10 of the frame's
// last step (between the race's task lists and the presentation's), and the race's own put back on the next frame's
// entry before the hook and any step (SmoothRestore). The race, its checksums and the undo log see only the race's
// values. Plain memory work with no session in it, so that it is tested alone (tests/test_rivals.cpp).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "fzgx/guest.h"

namespace fzgx::net
{
// The seat's entry (layout::SMOOTH + 48 x machine index) and the globals (layout::SMOOTH + 0x600), as smooth.py.
constexpr u32 SMOOTH_ENTRY_SIZE = 48;
constexpr u32 SMOOTH_RACE = 0, SMOOTH_OFFSET = 12, SMOOTH_DRAWN = 24, SMOOTH_WRITTEN = 36, SMOOTH_HISTORY = 37;
constexpr u32 SMOOTH_CORRECTED_BEFORE = 38;  // (native: this rival had a correction in the frame before)
constexpr u32 SMOOTH_GLOBALS = 0x600;
constexpr u32 SMOOTH_LAST_STEP = 0, SMOOTH_LAST_CORRECTIONS = 4, SMOOTH_FRAMES = 8, SMOOTH_JUMPING = 12,
              SMOOTH_JUMPING_RAW = 20, SMOOTH_FADE = 24, SMOOTH_SNAP = 28, SMOOTH_TINY = 32, SMOOTH_JUMP = 36,
              SMOOTH_LIFT = 40, SMOOTH_ZERO = 44, SMOOTH_CUT = 48, SMOOTH_CUT_SEAT = 52, SMOOTH_SHADOW_PARTED = 56;
// The frame's flags (the log's third byte): 1 it advanced 0 to 30 steps, 2 a rival was corrected, 4 no smoothing,
// 8 the part along the up vector is left in, 16 the shadows are left, 32 the effects are left (the last four: the
// tests' bits, `tests`, shifted).
constexpr u32 SMOOTH_ADVANCED = 1, SMOOTH_CORRECTED = 2, SMOOTH_NONE = 4, SMOOTH_KEEP_UP = 8;
constexpr float SMOOTH_FADE_BY = 0.85f;

struct SmoothFrame
{
  bool race = false;    // a race of a session, in its race phase, running: else nothing is drawn and the next starts over
  u32 step = 0;         // the step word: the frame's last step
  u32 corrections = 0;  // the session's count of the corrections so far (kept in the globals for the log only)
  // each machine's place (its drawn translation) at the end of the step last drawn, as the race has it now (after any
  // rollback's re-run of it): the step's end kept before the next step ran. nullptr, or a machine past after_count:
  // not known, no correction. (A frame that ran no step reads the machines' own places.)
  const float (*after)[3] = nullptr;
  u32 after_count = 0;
  u32 tests = 0;        // bit 1 no smoothing, 2 the part along the up vector kept, 4 the shadows left, 8 the effects left
  u32 lift = 0;         // tests: seat + 1 (31 every rival) drawn 5 units up its own up axis
  bool logs = false;    // a game told to keep the logs: the frame's entry in layout::SMOOTH_LOG
  u32 local = 30, followed = 30;  // the machines never smoothed (30: none)
};

// smooth_draw: the frame's last step, at list 10.
void SmoothDraw(Guest& g, const SmoothFrame& f);
// smooth_restore: the next frame's entry. Puts back only where the drawn place still stands (a moment loaded since,
// a practice's rewind, keeps its own). The machines put back and the ones left.
struct SmoothRestored
{
  u32 put_back = 0, left = 0;
};
SmoothRestored SmoothRestore(Guest& g);
}  // namespace fzgx::net
