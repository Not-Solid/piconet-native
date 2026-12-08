// The Aurora switches a start's launch file brings: the player's picture settings ("auroraEdges", "auroraTextures",
// "auroraColourblind", "auroraHighRefresh", "auroraRayTracing") as the environment variables Aurora reads for itself
// once it starts. The adapter's aurora.cpp sets them before Aurora starts; here they are plain strings with no emulator
// in them, so that the mapping is tested without one (tests/test_aurora_switches.cpp).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "fzgx/core.h"

#include <functional>
#include <span>
#include <string>
#include <vector>

namespace fzgx::aurora
{
struct Switch
{
  const char* name;
  const char* value;
};

// High refresh's tested set (owner-slots240-unleashed.cmd, gxr/240-slots), beside AURORA_RUNAHEAD: the pictures
// between drawn again from the true frame's draws, paced to the refreshes, asked on time while the next true frame
// decodes, each picture its own refresh (Fifo)
std::span<const Switch> HighRefreshSet();

// Ray tracing's tested set ("auroraRayTracing"): what this renderer reads of the owner's set of 0.6.0's build c
// (v060c-rtx.cmd, 2026-11-03), and effect cards in the game's own range (AURORA_RT_CARDS).
// A GPU without DirectX 12 ray tracing (DXR 1.1) shows the game's own picture: Aurora says "[rt] live pass off" in its log.
std::span<const Switch> RayTracingSet();

// A switch's value in the start's environment, or nullptr when it is not set (std::getenv in the runner)
using Environment = std::function<const char*(const char*)>;

struct Setting
{
  std::string name;
  std::string value;
};

// The switches to set for this start, in order, each at most once. The player's own choices (edges, textures,
// colourblind filter, the refresh rate asked for) are set as asked. A set a setting brings with it (high refresh's,
// ray tracing's) leaves a switch the environment already has alone, so a test's own value stays (0 = off).
std::vector<Setting> Switches(const Options& o, const Environment& environment);

// The runner's log line of them: "fzgx: aurora: ray tracing on|off, switches set: NAME=VALUE ..." (or "none"); a switch
// the start had set itself is not in it
std::string Line(const Options& o, const std::vector<Setting>& set);
}  // namespace fzgx::aurora
