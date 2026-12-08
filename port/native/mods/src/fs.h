// fs.h: host paths for the mod library. A host path is the system's narrow encoding (app_paths.h); a path inside a
// mod is UTF-8 with '/'. std::filesystem holds both apart.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace mods::fsx
{
namespace fs = std::filesystem;

inline fs::path Path(const std::string& narrow) { return fs::path(narrow); }
inline fs::path Path8(std::string_view utf8)
{
  return fs::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}
// A path's UTF-8 with '/'.
inline std::string Utf8(const fs::path& p)
{
  const std::u8string s = p.generic_u8string();
  return std::string(reinterpret_cast<const char*>(s.data()), s.size());
}
// A host path back as the system's narrow encoding, the system's separators.
inline std::string Narrow(const fs::path& p) { return fs::path(p).make_preferred().string(); }
// Path.Combine(a, b): b under a (b a path inside the mod, UTF-8)
inline std::string Combine(const std::string& folder, std::string_view utf8)
{
  return (Path(folder) / Path8(utf8)).string();
}
// Path.GetFullPath
inline std::string Full(const std::string& path)
{
  std::error_code ec;
  fs::path p = fs::absolute(Path(path), ec);
  if (ec)
    p = Path(path);
  return Narrow(p.lexically_normal());
}

inline bool ReadAll(const fs::path& file, std::vector<std::uint8_t>* out, std::string* why)
{
  std::ifstream in(file, std::ios::binary);
  if (!in)
  {
    if (why)
      *why = "Could not open " + Utf8(file.filename()) + ".";
    return false;
  }
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  in.seekg(0, std::ios::beg);
  if (size < 0)
  {
    if (why)
      *why = "Could not read " + Utf8(file.filename()) + ".";
    return false;
  }
  out->resize(static_cast<std::size_t>(size));
  if (size > 0 && !in.read(reinterpret_cast<char*>(out->data()), size))
  {
    if (why)
      *why = "Could not read " + Utf8(file.filename()) + ".";
    return false;
  }
  return true;
}

inline bool WriteAll(const fs::path& file, const void* data, std::size_t size, std::string* why)
{
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  if (!out || (size > 0 && !out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size))) || !out.flush())
  {
    if (why)
      *why = "Could not write " + Utf8(file.filename()) + ".";
    return false;
  }
  out.close();
  if (!out)
  {
    if (why)
      *why = "Could not write " + Utf8(file.filename()) + ".";
    return false;
  }
  return true;
}
}  // namespace mods::fsx
