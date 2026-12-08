// mods/library.h: the player's mods (Launcher.Core Files/ModLibrary.cs): the Mods folder, one folder a mod
// (Mods/ID/manifest.json, Mods/ID/store/<sha256>, Mods/ID/picture.png; a mod of the first form Mods/ID/files/<disc
// path>), and Mods/mods.json (their order, which are on, which of each mod's parts are ticked). The same files the
// 0.6.5 launcher reads and writes.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "mods/guard.h"

namespace mods
{
// One file a mod lays over the disc: its path under the disc's files/, its class, the guard's word, whether the disc
// has no such file (is_new: the manifest's "new"), its size and SHA-256. A code file is listed and not kept.
struct ModFile
{
  std::string disc;
  ModFileClass kind = ModFileClass::Look;  // the manifest's "class"
  bool online = true;
  std::optional<std::string> why;
  bool is_new = false;
  std::int64_t size = 0;
  std::string sha256;
  bool operator==(const ModFile&) const = default;
};

// One of the mod's own text files (a readme, the author's notes), kept as it came in the store.
struct ModText
{
  std::string path;
  std::int64_t size = 0;
  std::string sha256;
  bool operator==(const ModText&) const = default;

  // The most of a text shown.
  static constexpr int MostShown = 256 << 10;
  // A text file's words (UTF-8 out): UTF-8 (its mark dropped) where it is that, else Latin-1; lines ended by '\n'; no
  // control characters but tabs; at most MostShown bytes of it; the end trimmed.
  static std::string Decode(const Bytes& bytes);
};

// One part of a mod: a folder of it laid out like the disc, its path in the mod ("" its top), whether it is ticked,
// its files kept, and the paths of its files that are the disc's own (in a later part they put the disc's file back).
struct ModPart
{
  std::string path;
  bool on = false;
  std::vector<ModFile> files;
  std::vector<std::string> same;
  bool operator==(const ModPart&) const = default;
};

// A mod's own manifest (Mods/ID/manifest.json), of form 2 (today's) or 1 (before the parts: fixed).
struct ModManifest
{
  static constexpr int Format = 2;
  static constexpr const char* FileName = "manifest.json";
  static constexpr const char* PictureFile = "picture.png";
  static constexpr const char* StoreFolder = "store";

  std::string id, name, source, source_sha256;
  std::string imported;           // as the manifest has it ("2026-11-03T07:33:22.8236176+00:00")
  std::int64_t imported_ticks = 0;  // the same moment, in 100 ns since 1970 UTC (the order of mods no list names)
  std::vector<ModPart> parts;
  std::map<std::string, int> dropped;  // why ("extra", "region", "identical") to how many
  std::optional<std::string> picture;  // PictureFile or nothing
  int form = Format;
  std::vector<ModText> texts;

  // A mod of the first form: its parts are as they were chosen at its import.
  bool Fixed() const { return form < 2; }
  // The paths of the parts ticked.
  std::set<std::string> PartsOn() const;
  // The manifest with these parts ticked (a fixed one as it is).
  ModManifest WithOn(const std::set<std::string>& on) const;
  // The files the mod lays over the disc: those of the ticked parts in Explorer's order, a later part's over an
  // earlier one's (and a later part's file that is the disc's own takes an earlier one's away), by disc path.
  std::vector<ModFile> Files() const;
  // The courses the mod's files name (stage/stNN, selstNN, COLI_COURSENN), in order.
  std::vector<int> Courses() const;
};

// One mod in the player's list: its manifest, its folder (host path), and whether it is on.
struct InstalledMod
{
  ModManifest manifest;
  std::string folder;
  bool on = false;

  // Where a mod of the first form keeps its files (folder/files), and where a mod keeps them by SHA-256 (folder/store).
  std::string FilesFolder() const;
  std::string Store() const;
  // The file (host path) that holds a kept file's bytes.
  std::string PathOf(const ModFile& file) const;
  // The mod's own picture's file, or nothing.
  std::optional<std::string> Picture() const;
  // One of the mod's text files read (Decode); nothing: no such file, or it cannot be read.
  std::optional<std::string> ReadText(const std::string& path) const;
  // The kept car data file of the ticked parts, when there is one.
  std::optional<std::string> CarData() const;
};

// The player's mods: the Mods folder (app_path(APP_PATH_MODS); the launcher's DATA/Mods) and its mods.json. A mod's
// folder whose manifest cannot be read is no mod (left as it is); a mod the list does not name comes at the end, off,
// in the order of import.
class ModLibrary
{
public:
  static constexpr const char* FolderName = "Mods";
  static constexpr const char* ListFile = "mods.json";

  // `mods_folder`: the Mods folder itself (host path).
  explicit ModLibrary(std::string mods_folder) : folder_(std::move(mods_folder)) {}
  // The library of a launcher data folder (DATA/Mods).
  static ModLibrary InData(const std::string& data_folder);

  const std::string& Folder() const { return folder_; }

  // The mods in the player's order.
  std::vector<InstalledMod> Read() const;
  // Writes the order, the switches and the parts ticked (mods.json, through a .new file). false and `why` when it
  // cannot be written.
  bool Save(const std::vector<InstalledMod>& mods, std::string* why = nullptr) const;
  // A mod's folder removed, and the mod with it (only a folder directly in this library's).
  bool Remove(const InstalledMod& mod, std::string* why = nullptr) const;

  // Writes a mod's manifest into its folder (today's form; false for a manifest of the first form, never written).
  static bool WriteManifest(const std::string& folder, const ModManifest& manifest, std::string* why = nullptr);
  // A mod's manifest, of either form; nothing when it is not one the launcher wrote (or cannot be read). The files it
  // names are held to paths inside the mod's folder.
  static std::optional<ModManifest> ReadManifest(const std::string& folder);
  // A SHA-256 as the import writes it: 64 hex digits in small letters.
  static bool IsSha256(std::string_view s);

private:
  std::string folder_;
};
}  // namespace mods
