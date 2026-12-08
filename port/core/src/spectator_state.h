// The advanced spectator controls' state in a session (net_internal.h includes this; spectator_frame.cpp says what
// it does).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "fzgx/observer.h"
#include "fzgx/spectator.h"

#include <array>
#include <memory>

namespace fzgx::net
{
using u32 = std::uint32_t;
using u16 = std::uint16_t;

// The observer HUD's numbers kept through a race watched (observer_frame.cpp).
struct ObserverState
{
  observer::FrontClock front;   // the race's front by step shown, for the gaps
  bool named = false;           // the seats' colours and names, and their machines' names, were read
  std::array<u32, 30> colour{};
  std::array<std::array<char, 16>, 30> name{};
  std::array<std::array<char, 24>, 30> machine{};
  bool hud_hidden = false;      // the game's own HUD was hidden behind the observer HUD or the clean picture
  u32 kept = 0;                 // ... and the HUD mask the image kept (control block +60) before it was
  // for the log: displayed frames in each view, the game's HUD put back, the first frame's line said
  std::array<u32, spectator::VIEWS> frames{};
  u32 hud_back = 0;
  u32 game_mask[2] = {0, 0};  // frames in the game HUD view with its mask off, on
  bool said = false;
};

// The advanced spectator controls applied to a race watched (spectator_frame.cpp).
struct SpectatorState
{
  std::unique_ptr<spectator::Controls> controls;  // from the race phase's first frame
  bool tv = false;       // the image's spectator cameras are the controls' (control block +248, +56)
  bool leaving = false;  // ... and are handed back to the chase camera in this frame
  bool shown = false;    // the overlay was told something to show
  bool overlay = true;   // ... and not the clean picture (Z, the mode button): with it the course map
  u32 camera_mode = 0xFFFFFFFF;  // the image's mode LiveCameras asked for last
  ObserverState observer;
  u32 followed = 0xFFFFFFFF;  // ... and the racer it followed
  u32 last_step = 0;     // the step the frame before showed: another than the next is a move of the picture
  bool before_go = false;  // a frame before the race phase was shown (not one of a catch-up): the director's race
                           // begins at its go
  u32 rows_read = 0;     // for the director: the input rows read for the seats their players have left ...
  u32 away = 0;          // ... and those seats (a bit a player seat, in the seats' order)
  u32 said_done = 0;     // for the director's log: the racers said finished or out (a bit a racer)
  // what the pad and the overlay asked of the scrubber this frame (spectators and replays only)
  int scrub = 0, stick = 0;
  bool pause = false;
  u32 jump = 0xFFFFFFFF;
  // for the log; and the pad of the frame before, for the presses a racer who is out may not make (scrub, pause)
  u32 follows = 0, kind_changes = 0, clicks = 0, refused = 0, kinds_used = 0, held_back = 0;
  u32 moved_on = 0;  // ... of them: the racer followed went out and the view took the game's own camera's next (MovedOn)
  u16 pad_before = 0;
  u32 gone = 0;  // for the log: the racers (a bit each) a watcher may not pick, out with the body gone (Pickable)
  // Piconet TV's race told to its host (tv_show.cpp): the lives a racer starts with as first shown (-1 none yet), the
  // status told last, the frames told, the log's first line said
  s32 tv_lives = -1;
  u32 tv_status = 0, tv_frames = 0;
  bool tv_said = false;
};
}  // namespace fzgx::net
