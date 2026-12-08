// archive_raw.h: an archive's entries as the archive names them, for archive.cpp (which makes the paths safe and holds
// the limits). One reader per format: archive_zip.cpp, archive_7z.cpp.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace mods::raw
{
struct Entry
{
  std::string key;         // the entry's name as stored, UTF-8; '/' or '\\' between names, as the archive has them
  std::uint64_t size = 0;  // unpacked
  bool directory = false;
};
using Wanted = std::function<bool(const Entry&)>;
using Take = std::function<void(const Entry&, std::vector<std::uint8_t>&&)>;
using Cancelled = std::function<bool()>;

// 1 when the file at `path` (system narrow encoding) starts as this format does
bool IsZip(const std::string& path);
bool Is7z(const std::string& path);
// Every entry, in the archive's order. false and `why` (one sentence) when it cannot be read.
bool ZipList(const std::string& path, std::vector<Entry>* out, std::string* why);
bool SevenZList(const std::string& path, std::vector<Entry>* out, std::string* why);
// Each entry `wanted` says yes to, in the archive's order, handed over whole (an entry larger than `largest` is passed
// over, never unpacked). Stops, returning true, when `cancelled` says so. false and `why` when the archive breaks.
bool ZipEach(const std::string& path, std::uint64_t largest, const Wanted& wanted, const Take& take, const Cancelled& cancelled, std::string* why);
bool SevenZEach(const std::string& path, std::uint64_t largest, const Wanted& wanted, const Take& take, const Cancelled& cancelled, std::string* why);
}  // namespace mods::raw
