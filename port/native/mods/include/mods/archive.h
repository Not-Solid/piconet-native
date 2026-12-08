// mods/archive.h: a mod as it was handed over, a .zip, a .7z or a folder (Launcher.Core Files/ModArchive.cs). Somebody
// else's, so it can be anything: its paths are taken only when they stay inside it (no "..", no root, no drive), and its
// sizes are held to limits before anything is read. Nothing in it is run. A .7z is read from start to end in one pass,
// as a solid archive must be.
// Host paths (the archive's or the folder's) are the system's narrow encoding (app_paths.h); paths inside a mod are
// UTF-8 with '/'.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mods
{
using Bytes = std::vector<std::uint8_t>;

// Asked between files: true stops the work (an import then leaves nothing).
using Cancelled = std::function<bool()>;

// One file of a mod as it came: its path in the archive or folder (UTF-8, forward slashes) and its size (ModEntry).
struct ModEntry
{
  std::string path;
  std::int64_t size = 0;
  bool operator==(const ModEntry&) const = default;
};

struct ModArchive
{
  // The most files a mod may have, the largest one, and all of them together, unpacked.
  static constexpr int MostFiles = 50'000;
  static constexpr std::int64_t LargestFile = std::int64_t{512} << 20, MostBytes = std::int64_t{8} << 30;

  // The kinds of file the importer takes (by the name's ending: .zip, .7z, any case).
  static bool IsArchive(std::string_view path);

  // Every file of the mod, or why it cannot be read ("Too many files", "Too large", "Empty", "Not readable").
  struct Listing
  {
    std::optional<std::vector<ModEntry>> entries;
    std::string refusal;  // empty when entries
  };
  static Listing List(const std::string& source);

  // Reads the wanted files in the mod's own order, each handed over whole (at most LargestFile), and stops when
  // `cancelled` says so (returns false, *stopped true). false and `why` when the mod cannot be read.
  static bool Each(const std::string& source, const std::function<bool(const std::string& path)>& wanted,
                   const std::function<void(const std::string& path, Bytes&& bytes)>& take, const Cancelled& cancelled,
                   bool* stopped = nullptr, std::string* why = nullptr);

  // An archive's path as a relative path with forward slashes, or nothing when it would leave the folder it is
  // unpacked into.
  static std::optional<std::string> Safe(std::string_view key);
};
}  // namespace mods
