// mods/statpack.h: a stat pack made from a mod's car data (Launcher.Core Files/StatPackImport.cs, as the launcher's
// Mods page runs it: AppState.StatPackOfModAsync): every word of the file's 116 blocks that differs from the disc's,
// as a pack file's text. Never word 0 of a block (the place of the name's address), and no name: a pack carries none.
// The pack's file says "version 1" (a pack file has a version line since 2026-11-19: fzgx/stat_pack_text.h).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <optional>
#include <string>

#include "mods/archive.h"

namespace mods
{
struct StatPackImport
{
  // The most characters of a pack's name (Online.Protocol StatPack.MostName).
  static constexpr std::size_t MostName = 40;

  // A pack's name from a mod's: its plain ASCII characters, trimmed, at most MostName; "Mod" when none is left.
  static std::string NameOf(const std::string& mod_name);
  // The file a pack of this name is written to: the name's letters, digits, '.' and '_', the rest as '-', dots at
  // the ends dropped, ".fzstats"; "pack.fzstats" when nothing is left.
  static std::string FileNameOf(const std::string& name);

  struct Made
  {
    std::optional<std::string> text;  // the pack file's text
    std::string refusal;              // why there is none: one sentence, the launcher's words
    int values = 0, machines = 0, parts = 0;
    bool names_differ = false;        // the file also changes names, which no pack carries
  };
  // The pack named `name` of every word of `changed` (a car data file, packed as the disc's or not) that differs from
  // `disc`'s (the disc's game/cardata.lz).
  static Made Of(const Bytes& disc, const Bytes& changed, const std::string& name);
};
}  // namespace mods
