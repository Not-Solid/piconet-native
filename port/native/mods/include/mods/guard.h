// mods/guard.h: the guard a mod's files pass at import (Launcher.Core Files/ModGuard.cs): which files are code (never
// used), which may be used in a race and which in offline play only. A race is the same in every game of it only while
// what the race reads is the disc's: so the car data and a course file are compared with the disc's own, field by
// field, and pass for the race only when every field the race reads is the disc's. The Why words are shown to players
// (on hover): they are the launcher's letter for letter.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "mods/archive.h"

namespace mods
{
// What a mod's file is to the game, by its path on the disc (ModGuard::Classify).
enum class ModFileClass
{
  Look,     // anything else: textures, models, backgrounds, music, menus, movies (a course's own models: single player
            // only when changed)
  Code,     // sys/*, main.dol, *.dol, *.rel, enemy_line/*, the pinned files: never used
  CarData,  // game/cardata.lz
  Course,   // stage/COLI_COURSE*.lz
  Ghost,    // staff_ghost/*, story_ghost/*: offline only
};

// The class's word in a manifest ("look", "code", "cardata", "course", "ghost").
std::string_view ClassWord(ModFileClass kind);
// A manifest's word read back as the launcher's Enum.TryParse(ignoreCase) takes it; nothing when it is none.
std::optional<ModFileClass> ClassOfWord(std::string_view word);

// What the guard says of one file of a mod: whether a start other than offline play may use it, and why not
// (nothing: it may).
struct ModVerdict
{
  bool online = true;
  std::optional<std::string> why;
  static ModVerdict Anywhere() { return {true, std::nullopt}; }
  bool operator==(const ModVerdict&) const = default;
};

struct ModGuard
{
  // Why a code file is never used.
  static constexpr std::string_view CodeWhy = "Code changes are not used: Piconet runs its own compiled game";
  // Why a course's own models that are not the disc's are single player only.
  static constexpr std::string_view TrackWhy = "Track changed: single player only";
  // The largest file a mod's packed file may unpack to here (a course file is under 2 MiB).
  static constexpr int MostUnpacked = 16 << 20;

  // The class of a file by its path under the disc's files/ (forward slashes, any case); a path that starts with sys/
  // is the system area's.
  static ModFileClass Classify(std::string_view disc_path);
  // A course's own models, the track raced on (stage/stNN.gma, packed or not).
  static bool IsTrackModel(std::string_view disc_path);

  // The guard's word on one file of a mod by its path on the disc: the mod's bytes against the disc's (null: the disc
  // has no such file). Check and Course throw std::runtime_error (its what(): "Reading 4 bytes at offset 0x... passes
  // the end (0x...).") for a changed course file whose readers run past its end, as the launcher's did (its import
  // then fails: "Not imported: " and those words; ModImport::Import catches it).
  static ModVerdict Check(std::string_view disc_path, const Bytes& mod, const Bytes* disc);
  static ModVerdict Check(ModFileClass kind, const Bytes& mod, const Bytes* disc);
  // The car data: every word of the 116 blocks but the camera's two (0x4C, 0x50) must be the disc's.
  static ModVerdict CarData(const Bytes& mod, const Bytes* disc);
  // A course file: every byte but the fog's must be the disc's, the file the same length.
  static ModVerdict Course(const Bytes& mod, const Bytes* disc);

  // A packed file's bytes unpacked (the disc's .lz); the bytes themselves when they are not packed so; nothing when
  // they do not unpack.
  static std::optional<Bytes> Unpacked(const Bytes& file);
  // Two files are the same game file: the same bytes, or the same once unpacked.
  static bool Same(const Bytes& a, const Bytes& b);
  // A file's bytes as unpacked car data (StatPackImport.CarDataOf): the file itself, or what it unpacks to; nothing
  // when it is not car data by its shape.
  static std::optional<Bytes> CarDataOf(const Bytes& file);
};
}  // namespace mods
