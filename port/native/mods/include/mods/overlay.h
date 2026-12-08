// mods/overlay.h: the overlays of the mods that are on (Launcher.Core ModOverlay.cs), in the player's order, the file
// of a mod higher on the Mods page over a lower one's, and in a mod its ticked parts' files (ModManifest::Files). The
// lists are what the runner's own guard takes (fzgx/mod_files.h Choose: fzgx::OverlayFile, "from" a whole host path).
// Code is never in either.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <vector>

#include "fzgx/core.h"  // fzgx::OverlayFile
#include "mods/library.h"

namespace mods
{
using OverlayFile = fzgx::OverlayFile;

// Which game start an overlay is for: offline play, where the whole mod is used, or any other (a race, Practice, a
// replay, watching), where only what passed the guard is.
enum class OverlayUse
{
  Offline,
  Guarded,
};

struct ModOverlay
{
  std::vector<OverlayFile> offline, guarded;

  // The overlay of a start.
  const std::vector<OverlayFile>& For(OverlayUse use) const { return use == OverlayUse::Offline ? offline : guarded; }
  // Whether one file of a mod is used in a start that is not offline play.
  static bool UsedOnline(const ModFile& file);
  // The overlays of the mods that are on (`mods` in the player's order, top first).
  static ModOverlay Of(const std::vector<InstalledMod>& mods);
};
}  // namespace mods
