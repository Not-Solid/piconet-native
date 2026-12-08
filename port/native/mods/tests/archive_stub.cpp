// archive_stub.cpp: the zip and 7z readers (archive_raw.h) as "not readable", for the tests until archive_zip.cpp and
// archive_7z.cpp are in src/ (tests/run.sh links this file only when they are not).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "archive_raw.h"

namespace mods::raw
{
bool IsZip(const std::string&) { return false; }
bool Is7z(const std::string&) { return false; }
bool ZipList(const std::string&, std::vector<Entry>*, std::string* why)
{
  if (why)
    *why = "no zip reader in this build";
  return false;
}
bool SevenZList(const std::string&, std::vector<Entry>*, std::string* why)
{
  if (why)
    *why = "no 7z reader in this build";
  return false;
}
bool ZipEach(const std::string&, std::uint64_t, const Wanted&, const Take&, const Cancelled&, std::string* why)
{
  if (why)
    *why = "no zip reader in this build";
  return false;
}
bool SevenZEach(const std::string&, std::uint64_t, const Wanted&, const Take&, const Cancelled&, std::string* why)
{
  if (why)
    *why = "no 7z reader in this build";
  return false;
}
}  // namespace mods::raw
