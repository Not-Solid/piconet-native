// The rivals drawn smoothly through rollbacks, the session's side: when to smooth and each rival's correction
// (rivals_smooth.h is how, on the image's smooth.py record), and the tests' record of every displayed race frame's
// rivals for the offline measure.
//
// A race over the relay runs ahead of its official frames: every displayed step is simulated on a guess of each
// rival's input (its last official one, held), and when the real input differs a rollback puts the rival where it
// really is. Drawn from the race as it stands, a rival jumps at each correction. The smoothing draws a corrected rival
// on from where it was and fades the difference out (rivals_smooth.h). A rival's correction is its own: every
// machine's place as each step began is kept (the hook before every step, the worker's hook on its memory, copied
// over at the worker's adoption), so the step last drawn's end, as the race has it after any re-run, is compared with
// the place drawn from. A machine no rollback moved (per-machine rollback re-runs only some) gets none.
//
// Where: RivalsDraw in a displayed frame's last step at the walk's list 10 (sim_frame.c, app_step.c), RivalsRestore at
// the frame routine's entry before the hook and any step (app_step.c). The local racer and the followed one are never
// smoothed.
//
// The log (`--rivals-log FILE`): binary, the host's byte order, a record a tag word. 'C' each step as it becomes
// confirmed (the state before step `checked`, which only the official inputs made: the truth the measure compares
// with; kept by the hook, the worker's hook and the adoption into a ring of 128 steps), 'F' each displayed frame (its
// step, the confirmed step, the corrections so far, the local and the followed racer, then for each machine: whether
// the smoothing drew it, its flags, the race's place, the drawn place, its last step's move and its up vector; from
// version 3: whether the place after was known (1) and the seat had a frame before (2), the place drawn from last
// frame, the place after: the step last drawn as the race has it now).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "fzgx/guest.h"

#include <string>

namespace fzgx::net
{
// core.h SetRivalsLog
void RivalsSet(const std::string& log);
// The hook's capture of the step about to run's state (session.cpp, after the previous step's checksum): the places
// always in a race, the whole state for the log.
void RivalsKeep(const Guest& g);
// The rollback worker's hook on its memory (slot 0 or 1), and its adoption of steps `from` to `to`: the run's states
// become the game's, and the race is corrected in this frame.
void RivalsKeepOnWorker(const Guest& gw, int slot);
void RivalsAdopted(int slot, u32 from, u32 to);
// core.h's RivalsDraw and RivalsRestore on the game's memory.
void RivalsDraw(Guest& g);
void RivalsRestore(Guest& g);
// A frame of a session's race (frame.cpp RunSteps: the frame's steps checked and asked): the frames the smoothing draws.
void RivalsFrame(bool race);
// The race's end: the counts, once (playback.cpp ReportPresentation).
void RivalsSummary();
}  // namespace fzgx::net
