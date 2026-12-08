// json.h: JSON as the launcher's System.Text.Json read it, over picojson (port/core/third_party/picojson): a document
// parsed whole (nothing after it, at most 64 deep, a UTF-8 mark dropped, bytes that are no UTF-8 read as U+FFFD as
// File.ReadAllText reads them), and JsonElement's typed reads, which fail (the whole file then unreadable) where
// .NET's throw. Writing: the launcher's form (JsonObject.ToJsonString, compact or indented) by hand.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "picojson.h"
#include "text.h"

namespace mods::json
{
using picojson::value;

struct Fail
{
};

// A number past a double's range: this tree's picojson aborts the program on one (its value(double) takes no
// infinity), so the text is refused before it is parsed. One too small for a double is 0, as picojson reads it.
inline bool NumberTooLarge(std::string_view token)
{
  double d = 0;
  const auto r = std::from_chars(token.data(), token.data() + token.size(), d);
  if (r.ec != std::errc::result_out_of_range)
    return !std::isfinite(d);
  const auto e = token.find_first_of("eE");
  return e == std::string_view::npos || e + 1 >= token.size() || token[e + 1] != '-';
}

inline bool Parse(std::string bytes, value* out)
{
  if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF && static_cast<unsigned char>(bytes[1]) == 0xBB &&
      static_cast<unsigned char>(bytes[2]) == 0xBF)
    bytes.erase(0, 3);
  if (!text::ValidUtf8(bytes))
    bytes = text::Utf8(text::Utf16(bytes));
  // JsonDocument's default depth: 64; and no number past a double's range
  int depth = 0;
  for (std::size_t i = 0; i < bytes.size(); ++i)
  {
    const char c = bytes[i];
    if (c == '"')
    {
      for (++i; i < bytes.size() && bytes[i] != '"'; ++i)
        if (bytes[i] == '\\')
          ++i;
      continue;
    }
    if (c == '-' || (c >= '0' && c <= '9'))
    {
      std::size_t end = i;
      while (end < bytes.size() && std::string_view("0123456789+-.eE").find(bytes[end]) != std::string_view::npos)
        ++end;
      if (NumberTooLarge(std::string_view(bytes).substr(i, end - i)))
        return false;
      i = end - 1;
    }
    else if (c == '[' || c == '{')
    {
      if (++depth > 64)
        return false;
    }
    else if (c == ']' || c == '}')
      --depth;
  }
  try
  {
    std::string err;
    auto end = picojson::parse(*out, bytes.cbegin(), bytes.cend(), &err);
    if (!err.empty())
      return false;
    for (; end != bytes.cend(); ++end)
      if (*end != ' ' && *end != '\t' && *end != '\n' && *end != '\r')
        return false;
    return true;
  }
  catch (const std::exception&)
  {
    return false;
  }
}

// JsonElement.GetProperty: the member, or Fail (KeyNotFoundException; on no object, InvalidOperationException)
inline const value& Get(const value& v, const char* name)
{
  if (!v.is<picojson::object>())
    throw Fail{};
  const auto& o = v.get<picojson::object>();
  const auto it = o.find(name);
  if (it == o.end())
    throw Fail{};
  return it->second;
}
// TryGetProperty (on no object it throws too)
inline const value* Find(const value& v, const char* name)
{
  if (!v.is<picojson::object>())
    throw Fail{};
  const auto& o = v.get<picojson::object>();
  const auto it = o.find(name);
  return it == o.end() ? nullptr : &it->second;
}
// GetString: a string, or nothing for null; Fail for anything else
inline std::optional<std::string> String(const value& v)
{
  if (v.is<picojson::null>())
    return std::nullopt;
  if (!v.is<std::string>())
    throw Fail{};
  return v.get<std::string>();
}
inline bool Bool(const value& v)
{
  if (!v.is<bool>())
    throw Fail{};
  return v.get<bool>();
}
inline std::int64_t Integer(const value& v, double least, double most)
{
  if (!v.is<double>())
    throw Fail{};
  const double d = v.get<double>();
  if (std::floor(d) != d || d < least || d > most)
    throw Fail{};
  return static_cast<std::int64_t>(d);
}
inline int Int32(const value& v)
{
  return static_cast<int>(Integer(v, -2147483648.0, 2147483647.0));
}
inline std::int64_t Int64(const value& v)
{
  return Integer(v, -9223372036854775808.0, 9223372036854775807.0);
}
inline const picojson::array& Array(const value& v)
{
  if (!v.is<picojson::array>())
    throw Fail{};
  return v.get<picojson::array>();
}
inline const picojson::object& Object(const value& v)
{
  if (!v.is<picojson::object>())
    throw Fail{};
  return v.get<picojson::object>();
}
}  // namespace mods::json
