// mods/import.h: a first look at a mod and its import (Launcher.Core Files/ModImport.cs). Every part of the mod (its
// folders laid out like the disc), each part's files kept under Mods/ID/store once by their SHA-256, what is no game
// file left out (save files, cheat codes, emulator settings, previews, loose pictures, the Japanese disc's bmp) and
// every file that is the player's own disc's. Each file kept is classed and checked by ModGuard; the manifest says so
// and which parts are ticked. The import is written as Mods/ID.part and renamed when whole: a stopped or failed import
// leaves nothing. Nothing is rebuilt and nothing in the mod is run.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "mods/archive.h"
#include "mods/library.h"
#include "mods/tree.h"

namespace mods
{
// The player's disc, filled by the caller (the native program reads an ISO in place).
struct Disc
{
  virtual ~Disc() = default;
  // Every file under files/, as the disc's table spells them ("stage/st05.tpl.lz").
  virtual std::vector<std::string> Paths() const = 0;
  // A file's bytes by its path as Paths() spells it; nothing when it cannot be read.
  virtual std::optional<Bytes> Read(const std::string& path) const = 0;
};

// The disc's files by path under files/ (any case) to their spelling there (ModImport.DiscFiles).
class DiscFiles
{
public:
  DiscFiles() = default;
  explicit DiscFiles(const std::vector<std::string>& paths);
  explicit DiscFiles(const Disc& disc) : DiscFiles(disc.Paths()) {}
  bool Contains(std::string_view path) const { return Spelling(path) != nullptr; }
  // The path as the disc spells it, or null.
  const std::string* Spelling(std::string_view path) const;
  const std::vector<std::string>& Paths() const { return paths_; }

private:
  std::vector<std::string> paths_;
  std::unordered_map<std::string, std::string> by_folded_;
};

// A folder of a mod laid out like the disc's files/: one part of the mod, to tick or not.
struct ModRoot
{
  std::string path;  // its place in the mod ("" its top)
  int files = 0;
  bool on_by_default = false;
  bool operator==(const ModRoot&) const = default;
};

// What a first look at a mod found: its name, its folders laid out like the disc, its own picture, its files, and
// its own text files (a readme, the author's notes; no game file), by path in the mod.
struct ModSurvey
{
  std::string source;  // host path
  std::string name;
  std::vector<ModRoot> roots;
  std::optional<std::string> picture;
  std::vector<ModEntry> entries;
  std::vector<std::string> texts;

  // The player has a choice to make: more than one folder.
  bool AsksChoice() const { return roots.size() > 1; }
  // The mod's parts as a tree to tick.
  ModTree Tree() const;
  // The parts ticked until the player says otherwise.
  std::set<std::string> OnByDefault() const;
};

// How far an import is: files done of all to read.
struct ModProgress
{
  int done = 0, total = 0;
  bool operator==(const ModProgress&) const = default;
};

struct ModImport
{
  // The largest text file of a mod's that is kept, and how many at most.
  static constexpr int MostText = 1 << 20, MostTexts = 500;

  struct Surveyed
  {
    std::optional<ModSurvey> survey;
    std::string refusal;  // empty when survey ("No game files", or ModArchive::List's)
  };
  // The first look: which folders of the mod are laid out like the disc, and its preview picture.
  static Surveyed Survey(const std::string& source, const DiscFiles& disc);
  // The first look from the mod's list of files (ModArchive::List).
  static Surveyed Survey(const std::string& source, const std::vector<ModEntry>& entries, const DiscFiles& disc);

  // A text file of the mod read from the mod itself (in the chooser, before the import); nothing: it cannot be.
  static std::optional<std::string> ReadText(const ModSurvey& survey, const std::string& path);

  // The folders on until the player says otherwise: every one but those marked optional, those of another region
  // (Japanese, PAL), and, of lettered alternatives side by side ("2A", "2B"; "Step 2A" to "Step 2E"), all but the first.
  static std::set<std::string> Defaults(const std::vector<ModRoot>& roots);

  struct Imported
  {
    std::optional<ModManifest> mod;
    std::string refusal;     // empty when mod: "Every file is the disc's own", "Not imported: ..."
    bool cancelled = false;  // stopped by `cancelled` (nothing left behind; refusal empty)
  };
  // The import: every part of the mod into `mods_folder`, beside the mods already there, those in `on` ticked. Runs on
  // the caller's thread (a worker's): `progress` after each file of a part, `cancelled` asked before each file.
  static Imported Import(const ModSurvey& survey, const std::set<std::string>& on, const Disc& disc,
                         const DiscFiles& files, const std::string& mods_folder,
                         const std::function<void(ModProgress)>& progress = {}, const Cancelled& cancelled = {});
  static Imported Import(const ModSurvey& survey, const std::set<std::string>& on, const Disc& disc,
                         const std::string& mods_folder, const std::function<void(ModProgress)>& progress = {},
                         const Cancelled& cancelled = {})
  {
    return Import(survey, on, disc, DiscFiles(disc), mods_folder, progress, cancelled);
  }

  // A mod's id: the same source is the same mod (imported again, it replaces itself). 12 hex digits.
  static std::string Id(const std::string& source);
  // A name to show: underscores as spaces, a trailing "complete" or "all versions" dropped, words written all in small
  // letters given a capital; at most 60 units; "Mod" when nothing is left.
  static std::string NameOf(const std::string& file);
  // Why a file of a part is left out ("region", "extra"), or nothing: it is kept.
  static std::optional<std::string> LeftOut(const std::string& disc_path);
};
}  // namespace mods
