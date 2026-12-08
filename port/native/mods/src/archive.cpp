// archive.cpp: mods/archive.h (ModArchive.cs). The folder reader is here; a .zip's and a .7z's entries come from
// archive_zip.cpp and archive_7z.cpp (archive_raw.h), and this file makes their paths safe and holds the limits.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "mods/archive.h"

#include <deque>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "archive_raw.h"
#include "fs.h"
#include "text.h"

namespace fs = std::filesystem;

namespace mods
{
bool ModArchive::IsArchive(std::string_view path)
{
  return text::EndsWithIgnoreCase(path, ".zip") || text::EndsWithIgnoreCase(path, ".7z");
}

std::optional<std::string> ModArchive::Safe(std::string_view key)
{
  const std::u16string k = text::Utf16(key);
  bool white = true;
  for (char16_t c : k)
    white = white && text::IsWhite(c);
  if (white)
    return std::nullopt;
  std::u16string path = k;
  for (auto& c : path)
    if (c == u'\\')
      c = u'/';
  std::vector<std::u16string> parts;
  std::size_t at = 0;
  while (at <= path.size())
  {
    std::size_t end = path.find(u'/', at);
    if (end == std::u16string::npos)
      end = path.size();
    if (end > at)
      parts.push_back(path.substr(at, end - at));
    at = end + 1;
  }
  if (parts.empty() || k[0] == u'/' || k[0] == u'\\')
    return std::nullopt;
  for (const auto& p : parts)
  {
    if (p == u"." || p == u".." || p.find(u':') != std::u16string::npos)
      return std::nullopt;
    for (char16_t c : p)
      if (text::IsControl(c))
        return std::nullopt;
  }
  std::u16string joined;
  for (std::size_t i = 0; i < parts.size(); ++i)
    joined += (i ? u"/" : u"") + parts[i];
  return text::Utf8(joined);
}

namespace
{
// The files of a folder as .NET's recursive enumeration gives them: each folder's files in the system's order, its
// folders queued and walked after it (breadth first); links (reparse points) neither listed nor entered, folders that
// cannot be opened passed over. false when the folder itself cannot be read or there are too many.
bool FolderFiles(const fs::path& root, std::vector<ModEntry>* out, bool* too_many)
{
  std::deque<fs::path> pending{root};
  bool first = true;
  while (!pending.empty())
  {
    const fs::path dir = pending.front();
    pending.pop_front();
    std::error_code ec;
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
    if (ec)
    {
      if (first)
        return false;
      continue;
    }
    first = false;
    for (; it != end; it.increment(ec))
    {
      if (ec)
        break;
      std::error_code e2;
      const fs::file_status link = it->symlink_status(e2);
      if (e2 || fs::is_symlink(link))
        continue;
      if (fs::is_directory(link))
      {
        pending.push_back(it->path());
        continue;
      }
      const std::uintmax_t size = it->file_size(e2);
      if (e2)
        return false;
      out->push_back({fsx::Utf8(it->path().lexically_relative(root)), static_cast<std::int64_t>(size)});
      if (out->size() > static_cast<std::size_t>(ModArchive::MostFiles))
      {
        *too_many = true;
        return false;
      }
    }
  }
  return true;
}

enum class Kind
{
  None,
  Zip,
  SevenZ,
};

Kind KindOf(const std::string& source)
{
  if (raw::IsZip(source))
    return Kind::Zip;
  if (raw::Is7z(source))
    return Kind::SevenZ;
  return Kind::None;
}
}  // namespace

ModArchive::Listing ModArchive::List(const std::string& source)
{
  std::vector<ModEntry> entries;
  std::error_code ec;
  const fs::path root = fsx::Path(source);
  if (fs::is_directory(root, ec))
  {
    bool too_many = false;
    if (!FolderFiles(root, &entries, &too_many))
      return {std::nullopt, too_many ? "Too many files" : "Not readable"};
  }
  else
  {
    std::vector<raw::Entry> listed;
    std::string why;
    const Kind kind = KindOf(source);
    if (kind == Kind::None || !(kind == Kind::Zip ? raw::ZipList(source, &listed, &why) : raw::SevenZList(source, &listed, &why)))
      return {std::nullopt, "Not readable"};
    for (const auto& e : listed)
    {
      if (e.directory)
        continue;
      const auto path = Safe(e.key);
      if (!path)
        continue;
      entries.push_back({*path, e.size > static_cast<std::uint64_t>(INT64_MAX) ? INT64_MAX : static_cast<std::int64_t>(e.size)});
      if (entries.size() > static_cast<std::size_t>(MostFiles))
        return {std::nullopt, "Too many files"};
    }
  }
  std::int64_t sum = 0;
  bool large = false;
  for (const auto& e : entries)
  {
    large = large || e.size > LargestFile;
    sum = e.size > MostBytes || sum > MostBytes ? MostBytes + 1 : sum + e.size;
  }
  if (large || sum > MostBytes)
    return {std::nullopt, "Too large"};
  if (entries.empty())
    return {std::nullopt, "Empty"};
  return {std::move(entries), {}};
}

bool ModArchive::Each(const std::string& source, const std::function<bool(const std::string& path)>& wanted,
                      const std::function<void(const std::string& path, Bytes&& bytes)>& take, const Cancelled& cancelled,
                      bool* stopped, std::string* why)
{
  bool stop = false;
  auto asked = [&] { return stop = stop || (cancelled && cancelled()); };
  if (stopped)
    *stopped = false;
  std::error_code ec;
  const fs::path root = fsx::Path(source);
  if (fs::is_directory(root, ec))
  {
    const Listing listing = List(source);
    if (!listing.entries)
    {
      if (why)
        *why = listing.refusal;
      return false;
    }
    for (const auto& entry : *listing.entries)
    {
      if (asked())
      {
        if (stopped)
          *stopped = true;
        return false;
      }
      if (!wanted(entry.path))
        continue;
      Bytes bytes;
      if (!fsx::ReadAll(root / fsx::Path8(entry.path), &bytes, why))
        return false;
      take(entry.path, std::move(bytes));
    }
    return true;
  }
  const Kind kind = KindOf(source);
  if (kind == Kind::None)
  {
    if (why)
      *why = "Not readable";
    return false;
  }
  // the safe path of the entry the reader is at (asked by `wanted`, used by `take`)
  std::string path;
  const raw::Wanted want = [&](const raw::Entry& e) {
    if (e.directory || e.size > static_cast<std::uint64_t>(LargestFile))
      return false;
    const auto safe = Safe(e.key);
    if (!safe || !wanted(*safe))
      return false;
    path = *safe;
    return true;
  };
  const raw::Take got = [&](const raw::Entry& e, std::vector<std::uint8_t>&& bytes) {
    if (bytes.size() > static_cast<std::size_t>(LargestFile))
      return;
    const auto safe = Safe(e.key);
    take(safe ? *safe : path, std::move(bytes));
  };
  std::string broke;
  const bool ok = kind == Kind::Zip ? raw::ZipEach(source, LargestFile, want, got, asked, &broke)
                                    : raw::SevenZEach(source, LargestFile, want, got, asked, &broke);
  if (!ok)
  {
    if (why)
      *why = broke.empty() ? "Not readable" : broke;
    return false;
  }
  if (stop)
  {
    if (stopped)
      *stopped = true;
    return false;
  }
  return true;
}
}  // namespace mods
