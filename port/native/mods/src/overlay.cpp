// overlay.cpp: mods/overlay.h (ModOverlay.cs).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "mods/overlay.h"

#include <unordered_map>

#include "fs.h"
#include "text.h"

namespace mods
{
namespace
{
// The list with each disc path once (any case), where its last entry stood: the runner would lay the later one over
// the earlier anyway.
std::vector<OverlayFile> LastWins(const std::vector<OverlayFile>& files)
{
  std::unordered_map<std::string, std::size_t> last;
  for (std::size_t i = 0; i < files.size(); ++i)
    last[text::Folded(files[i].disc)] = i;
  std::vector<OverlayFile> out;
  for (std::size_t i = 0; i < files.size(); ++i)
    if (last[text::Folded(files[i].disc)] == i)
      out.push_back(files[i]);
  return out;
}
}  // namespace

bool ModOverlay::UsedOnline(const ModFile& file)
{
  // a car data or course file that passed the guard goes too, marked race_same
  return file.online && file.kind != ModFileClass::Code;
}

ModOverlay ModOverlay::Of(const std::vector<InstalledMod>& mods)
{
  std::vector<OverlayFile> offline, guarded;
  // the bottom mod first, so the top one's file is the last of its disc path, the one kept
  for (auto mod = mods.rbegin(); mod != mods.rend(); ++mod)
  {
    if (!mod->on)
      continue;
    for (const auto& file : mod->manifest.Files())
    {
      if (file.kind == ModFileClass::Code)
        continue;
      OverlayFile entry;
      entry.disc = file.disc;
      entry.from = fsx::Full(mod->PathOf(file));
      entry.race_same = file.online && (file.kind == ModFileClass::CarData || file.kind == ModFileClass::Course);
      offline.push_back(entry);
      if (UsedOnline(file))
        guarded.push_back(entry);
    }
  }
  return {LastWins(offline), LastWins(guarded)};
}
}  // namespace mods
