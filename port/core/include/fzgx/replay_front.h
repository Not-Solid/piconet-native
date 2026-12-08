// The replay scrubber's front edge on a thread of its own (port/core/src/scrub_front.cpp; scrub.cpp says what the
// front edge is): what the host gives the core for it, and what the host's thread calls.
//
// The host has a second context for the race's steps, as for the rollback worker (fzgx/rollback_worker.h): a memory
// of its own that the game's code reaches on the front's thread, and a thread that runs the frame routine's steps
// there, every one a step before its frame's last, calling Hook between two steps. The core owns everything else:
// what the memory holds at the race's first frame, each step's words, the front's undo log, keys and checks, and
// the hand-over to the game's thread. A host that gives no context (SetContext never called, or `memory` false)
// keeps the front edge's steps in the game's frames, as before.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "fzgx/host.h"

namespace fzgx::replay_front
{
struct Context
{
  // The front's memory, asked once a playback at the race's first frame, on the game's thread: `ram_size` bytes of
  // main memory, the locked cache's window (`cache_size` bytes) and the data window's bytes (`window_size`), each
  // where the game's code finds it on the front's thread. False: none (the front edge runs in the game's frames).
  bool (*memory)(u32 ram_size, u32 cache_size, u32 window_size, u8** ram, u8** cache, u8** window) = nullptr;
  // The game's thread, at the race's first frame, once the core has made the front's memory the game's of that
  // moment: the host's own state of the context from the game's (its clock, its tables) and the thread started. The
  // thread calls ThreadStarts, runs the steps (Hook between two of them, ModePoint at the mode point, RaceOver when
  // the race's end cuts them, GiveUp at anything it cannot do) and calls ThreadEnds when Hook has said false or the
  // steps were left. False: no thread (the front edge runs in the game's frames).
  bool (*start)() = nullptr;
  // The game's thread: the front's thread has ended (ThreadEnds) or was never started; the host joins it.
  void (*join)() = nullptr;
  // Tests: the steps run on the game's thread, by turns (`turn` runs steps until Hook has been called `steps` times
  // more, then comes back; it comes back for good when Hook says false): the same context and the same steps with
  // no second thread, so that an audit of what the game's thread reaches sees the front's steps too. `start` then
  // starts no thread.
  bool sync = false;
  void (*turn)(u32 steps) = nullptr;
};
void SetContext(const Context& context);

// The calling thread runs the front's steps now (between ThreadStarts and ThreadEnds; in a test's turn).
bool OnFront();
void ThreadStarts();
void ThreadEnds();
// Between two steps, and before the first: the step just run is taken (its undo entry, its checksum against the
// recording's, a key every so many steps) and published whole, the thread stands aside while the game's thread
// reads the front's memory or log, and the next step's words are written. False: no step follows (the recording's
// end, the session's stop, or a give-up).
bool Hook();
// The mode point of a step (the image's HOST_MODE): the game mode's rules, on the front's memory.
void ModePoint();
// The step just run made the race look over, and the frame routine cut the steps there: that step is taken as any,
// and the front edge stands for good. No step follows.
void RaceOver();
// The steps met what the front's thread cannot do (a fault in its memory, a host entry that is the game thread's):
// the front edge stops at its last whole step, and the game's thread ends the scrubber (the replay plays on plainly).
void GiveUp(const char* why);
// A write fault at `address` on the front's thread, asked by the host's own fault handler before it gives up: true,
// the front's undo log caught it (its guard: the page noted and opened) and the write may go on.
bool OwnFault(const void* address);
}  // namespace fzgx::replay_front
