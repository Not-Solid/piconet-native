// A stat pack file (NAME.fzstats; handbook/stat-packs.md) read into the form a match start carries a pack in
// ("setup.stats": name, fingerprint, values): the launcher's StatPackText.Read and StatPack.ToWire in C++, for the
// program that writes its own practice's match start (the native Practice page: port/native/app/app_modes.cpp).
// The file's form is the launcher's; what a pack may hold is judged by the reader of a match start's own rules
// (files_stats.cpp), the one set a race is held to.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace fzgx::stats
{
struct PackOfAFile
{
  std::string name;
  std::string author;       // "" when the file names none; no part of the fingerprint
  std::string version;      // the file's "version" line ("5", "5.0.4"), which every pack file has; no part of the fingerprint
  std::string fingerprint;  // 40 hex digits, lower case
  std::string values;       // base64 of the entries, 6 bytes each, by block and offset, the constants last
};

// The pack of a file's text; nothing, and `why` is the sentence that says what is wrong (with the line's number
// where a line is).
std::optional<PackOfAFile> PackOfText(std::string_view text, std::string* why);
}  // namespace fzgx::stats
