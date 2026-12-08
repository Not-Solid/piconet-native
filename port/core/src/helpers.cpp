// The core's small helpers (helpers.h): strings and base64. Written from the C++20 standard library and RFC 4648.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "helpers.h"

namespace fzgx
{
std::vector<std::string> SplitString(std::string_view text, char separator)
{
  std::vector<std::string> parts;
  for (;;)
  {
    const std::size_t at = text.find(separator);
    parts.emplace_back(text.substr(0, at));
    if (at == std::string_view::npos)
      return parts;
    text.remove_prefix(at + 1);
  }
}

std::string StripWhitespace(std::string_view text)
{
  constexpr std::string_view SPACE = " \t\r\n\v\f";
  const std::size_t first = text.find_first_not_of(SPACE);
  if (first == std::string_view::npos)
    return {};
  return std::string(text.substr(first, text.find_last_not_of(SPACE) - first + 1));
}

namespace
{
// RFC 4648 table 1: a letter's six bits, or -1
int Sextet(char c)
{
  if (c >= 'A' && c <= 'Z')
    return c - 'A';
  if (c >= 'a' && c <= 'z')
    return c - 'a' + 26;
  if (c >= '0' && c <= '9')
    return c - '0' + 52;
  if (c == '+')
    return 62;
  if (c == '/')
    return 63;
  return -1;
}
}  // namespace

std::optional<std::vector<u8>> Base64Bytes(std::string_view text)
{
  if (text.size() % 4 != 0)
    return std::nullopt;
  std::vector<u8> bytes;
  bytes.reserve(text.size() / 4 * 3);
  for (std::size_t group = 0; group < text.size(); group += 4)
  {
    const bool last = group + 4 == text.size();
    // '=' only as the last letter, or the last two, of the last group
    const std::size_t pad = last ? (text[group + 3] == '=') + (text[group + 3] == '=' && text[group + 2] == '=') : 0;
    u32 bits = 0;
    for (std::size_t i = 0; i < 4; ++i)
    {
      const int v = i < 4 - pad ? Sextet(text[group + i]) : 0;
      if (v < 0)
        return std::nullopt;
      bits = bits << 6 | static_cast<u32>(v);
    }
    bytes.push_back(static_cast<u8>(bits >> 16));
    if (pad < 2)
      bytes.push_back(static_cast<u8>(bits >> 8));
    if (pad < 1)
      bytes.push_back(static_cast<u8>(bits));
  }
  return bytes;
}
}  // namespace fzgx
