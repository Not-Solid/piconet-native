/* app_json.h: a JSON text of somebody else's (a player's file, a shared preset, a host's, a downloaded one) checked
 * before picojson parses it (C++, header only: the presets' store, the modes, app_core.cpp, the disc's record). picojson
 * has no depth limit, so 64 KB of '[' in a .fzpreset overflowed the presets' worker's stack whenever Practice or the
 * lobby's editor opened (review 2026-11-20 item 9); and it ends the program on a number too large to be one (1e999: its
 * value's constructor). app_json::Parseable says whether the text's first value (what picojson::parse reads) is one
 * JSON value nested 64 deep at most with no such number. The core's own files have files.h TooDeep and TooLarge; the
 * Mods library its json.h ParseBounded.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_JSON_H
#define APP_JSON_H
#ifdef __cplusplus
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

namespace app_json
{
constexpr int MOST_DEPTH = 64;
// the end of the JSON value that starts at s[i] (spaces before it skipped), npos when it is not one: nested deeper than
// MOST_DEPTH, cut short, or a number too large to be one
inline std::size_t SkipValue(const std::string& s, std::size_t i, int depth = 0)
{
  auto space = [&](std::size_t k) {
    while (k < s.size() && (s[k] == ' ' || s[k] == '\t' || s[k] == '\r' || s[k] == '\n'))
      ++k;
    return k;
  };
  i = space(i);
  if (i >= s.size() || depth > MOST_DEPTH)
    return std::string::npos;
  if (s[i] == '"')
  {
    for (++i; i < s.size(); ++i)
      if (s[i] == '\\')
        ++i;
      else if (s[i] == '"')
        return i + 1;
    return std::string::npos;
  }
  if (s[i] == '{' || s[i] == '[')
  {
    const char close = s[i] == '{' ? '}' : ']';
    i = space(i + 1);
    if (i < s.size() && s[i] == close)
      return i + 1;
    for (;;)
    {
      if (close == '}')
      {
        i = SkipValue(s, i, depth + 1);   // (the key)
        if (i == std::string::npos || (i = space(i)) >= s.size() || s[i] != ':')
          return std::string::npos;
        ++i;
      }
      i = SkipValue(s, i, depth + 1);
      if (i == std::string::npos || (i = space(i)) >= s.size())
        return std::string::npos;
      if (s[i] == close)
        return i + 1;
      if (s[i] != ',')
        return std::string::npos;
      ++i;
    }
  }
  if ((s[i] == '-' || (s[i] >= '0' && s[i] <= '9')) && !std::isfinite(std::strtod(s.c_str() + i, nullptr)))
    return std::string::npos;   // (1e999: picojson would end the program on it)
  while (i < s.size() && std::strchr(" \t\r\n,]}:", s[i]) == nullptr)
    ++i;
  return i;
}
// the text's first value may be given to picojson::parse
inline bool Parseable(const std::string& s) { return SkipValue(s, 0) != std::string::npos; }
}  // namespace app_json
#endif
#endif
