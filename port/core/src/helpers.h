// The core's small helpers: strings, a whole-text number, a file of this computer by its UTF-8 path (File, whose
// members are in files_os.cpp), SHA-1 and SHA-256 as hex, base64, a byte swap, and the log by level.
// Written from the C++20 standard library, FIPS 180-4 (the hashes) and RFC 4648 (base64).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "fzgx/host.h"

namespace fzgx
{
// ---- strings ----

// `text` cut at every `separator`: one part more than there are separators, empty parts kept ("a::b" is "a", "", "b";
// "" is one empty part).
std::vector<std::string> SplitString(std::string_view text, char separator);
// `text` without the spaces, tabs, carriage returns, line feeds, vertical tabs and form feeds at either end.
std::string StripWhitespace(std::string_view text);

// The whole of `text` as an integer of type T: decimal digits (base 10), or hex digits with an optional "0x" or "0X"
// in front (base 16). No sign but a '-' for a signed T, no space, nothing after the digits, nothing out of T's range;
// `*out` is written only when the text is a number.
template <std::integral T>
bool TryParse(std::string_view text, T* out, int base = 10)
{
  if (base == 16 && text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
  {
    text.remove_prefix(2);
    if (text[0] == '-')
      return false;
  }
  if (text.empty())  // (from_chars itself takes no '+', no space, and a '-' only for a signed T)
    return false;
  T value{};
  const char* const end = text.data() + text.size();
  const auto [at, error] = std::from_chars(text.data(), end, value, base);
  if (error != std::errc{} || at != end)
    return false;
  *out = value;
  return true;
}

// ---- files of this computer (files_os.cpp) ----

// A file opened by its UTF-8 path as fopen's `mode` asks; closed when it goes. Close says whether everything written
// reached the file (a write the system refuses at the flush makes it false).
class File
{
public:
  File() = default;
  File(const std::string& path, const char* mode) { Open(path, mode); }
  ~File() { Close(); }
  File(const File&) = delete;
  File& operator=(const File&) = delete;

  bool Open(const std::string& path, const char* mode);
  bool Close();
  bool IsOpen() const { return m_file != nullptr; }
  // The file's size in bytes (0 when none is open); where it reads or writes next is left as it was.
  std::size_t GetSize();
  // All `size` bytes, or false.
  bool ReadBytes(void* data, std::size_t size);
  bool WriteBytes(const void* data, std::size_t size);
  bool Flush();

private:
  std::FILE* m_file = nullptr;
};

// Whether `path` is a regular file.
bool IsFile(const std::string& path);
// `from` renamed to `to`, over a file already there.
bool MoveOver(const std::string& from, const std::string& to);
// `path` removed; nothing said when it cannot be.
void RemoveQuietly(const std::string& path);
// The names (not paths) of the files in `folder` whose names end in `ending`, letters compared without their case,
// sorted by their bytes. No folder: none.
std::vector<std::string> FolderFiles(const std::string& folder, const std::string& ending);
// The whole file, or false.
bool ReadFileToBytes(const std::string& path, std::vector<u8>& out);
bool ReadFileToString(const std::string& path, std::string& out);

// ---- hashes and encodings ----

// The digest of `size` bytes at `data`, lower-case hex (FIPS 180-4): 40 digits for SHA-1, 64 for SHA-256.
std::string Sha1Hex(const void* data, std::size_t size);
std::string Sha256Hex(const void* data, std::size_t size);
// Base64's standard alphabet (RFC 4648 section 4) with its padding: a text of whole four-letter groups, '=' only at
// the end of the last (one or two). Anything else, spaces and line breaks included: nothing.
std::optional<std::vector<u8>> Base64Bytes(std::string_view text);

// The four bytes of `value` in the other order.
constexpr u32 Swap32(u32 value)
{
  return (value >> 24) | ((value >> 8) & 0x0000FF00u) | ((value << 8) & 0x00FF0000u) | (value << 24);
}

// ---- the log ----

// The text to the host's log at `level` (core.cpp; nothing while no host is set).
void LogText(LogLevel level, const std::string& text);

template <typename... Args>
void Notice(std::format_string<Args...> format, Args&&... args)
{
  LogText(LogLevel::Notice, std::format(format, std::forward<Args>(args)...));
}
template <typename... Args>
void Warn(std::format_string<Args...> format, Args&&... args)
{
  LogText(LogLevel::Warning, std::format(format, std::forward<Args>(args)...));
}
template <typename... Args>
void Error(std::format_string<Args...> format, Args&&... args)
{
  LogText(LogLevel::Error, std::format(format, std::forward<Args>(args)...));
}
}  // namespace fzgx
