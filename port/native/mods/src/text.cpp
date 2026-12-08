// text.cpp: text.h.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "text.h"

#include <algorithm>

#include "disc_sha256.h"

namespace mods::text
{
std::u16string Utf16(std::string_view s)
{
  std::u16string out;
  out.reserve(s.size());
  std::size_t i = 0;
  while (i < s.size())
  {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    char32_t cp = 0xFFFD;
    std::size_t n = 1;
    auto cont = [&](std::size_t k) { return i + k < s.size() && (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80; };
    auto at = [&](std::size_t k) { return static_cast<unsigned char>(s[i + k]) & 0x3Fu; };
    if (c < 0x80)
      cp = c;
    else if (c >= 0xC2 && c < 0xE0 && cont(1))
      cp = ((c & 0x1Fu) << 6) | at(1), n = 2;
    else if (c >= 0xE0 && c < 0xF0 && cont(1) && cont(2))
    {
      const char32_t v = ((c & 0x0Fu) << 12) | (at(1) << 6) | at(2);
      if (v >= 0x800 && (v < 0xD800 || v > 0xDFFF))
        cp = v, n = 3;
    }
    else if (c >= 0xF0 && c < 0xF5 && cont(1) && cont(2) && cont(3))
    {
      const char32_t v = ((c & 0x07u) << 18) | (at(1) << 12) | (at(2) << 6) | at(3);
      if (v >= 0x10000 && v <= 0x10FFFF)
        cp = v, n = 4;
    }
    if (cp >= 0x10000)
    {
      out.push_back(static_cast<char16_t>(0xD800 + ((cp - 0x10000) >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + ((cp - 0x10000) & 0x3FF)));
    }
    else
      out.push_back(static_cast<char16_t>(cp));
    i += n;
  }
  return out;
}

static void Put(std::string& out, char32_t cp)
{
  if (cp < 0x80)
    out.push_back(static_cast<char>(cp));
  else if (cp < 0x800)
  {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
  else if (cp < 0x10000)
  {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
  else
  {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

std::string Utf8(std::u16string_view s)
{
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i)
  {
    char32_t cp = s[i];
    if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000)
      cp = 0x10000 + ((cp - 0xD800) << 10) + (s[++i] - 0xDC00);
    else if (cp >= 0xD800 && cp < 0xE000)
      cp = 0xFFFD;
    Put(out, cp);
  }
  return out;
}

bool ValidUtf8(std::string_view s)
{
  const std::u16string u = Utf16(s);
  // valid when nothing became U+FFFD that was not U+FFFD (EF BF BD) in the bytes
  std::size_t marks = 0;
  for (std::size_t i = 0; i + 2 < s.size(); ++i)
    if (static_cast<unsigned char>(s[i]) == 0xEF && static_cast<unsigned char>(s[i + 1]) == 0xBF &&
        static_cast<unsigned char>(s[i + 2]) == 0xBD)
      ++marks;
  return static_cast<std::size_t>(std::count(u.begin(), u.end(), u'\xFFFD')) == marks;
}

char16_t Upper(char16_t c)
{
  if (c < 0x80)
    return c >= u'a' && c <= u'z' ? static_cast<char16_t>(c - 32) : c;
  if (c == 0xB5)
    return 0x39C;
  if ((c >= 0xE0 && c <= 0xFE && c != 0xF7))
    return static_cast<char16_t>(c - 32);
  if (c == 0xFF)
    return 0x178;
  if (c >= 0x100 && c <= 0x17F)
  {
    if (c == 0x131)
      return u'I';
    if (c == 0x17F)
      return u'S';
    if ((c <= 0x12F || (c >= 0x132 && c <= 0x137) || (c >= 0x14A && c <= 0x177)) && (c & 1))
      return static_cast<char16_t>(c - 1);
    if (((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) && !(c & 1))
      return static_cast<char16_t>(c - 1);
    return c;
  }
  if (c >= 0x3AC && c <= 0x3CE)
  {
    if (c == 0x3AC)
      return 0x386;
    if (c >= 0x3AD && c <= 0x3AF)
      return static_cast<char16_t>(c - 37);
    if (c == 0x3C2)
      return 0x3A3;
    if (c >= 0x3B1 && c <= 0x3CB)
      return static_cast<char16_t>(c - 32);
    if (c == 0x3CC)
      return 0x38C;
    if (c >= 0x3CD)
      return static_cast<char16_t>(c - 63);
    return c;
  }
  if (c >= 0x430 && c <= 0x44F)
    return static_cast<char16_t>(c - 32);
  if (c >= 0x450 && c <= 0x45F)
    return static_cast<char16_t>(c - 80);
  if (c >= 0xFF41 && c <= 0xFF5A)
    return static_cast<char16_t>(c - 32);
  return c;
}

char16_t Lower(char16_t c)
{
  if (c < 0x80)
    return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 32) : c;
  if (c >= 0xC0 && c <= 0xDE && c != 0xD7)
    return static_cast<char16_t>(c + 32);
  if (c >= 0x100 && c <= 0x17F)
  {
    if (c == 0x130)
      return u'i';
    if (c == 0x178)
      return 0xFF;
    if ((c <= 0x12F || (c >= 0x132 && c <= 0x137) || (c >= 0x14A && c <= 0x177)) && !(c & 1))
      return static_cast<char16_t>(c + 1);
    if (((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) && (c & 1))
      return static_cast<char16_t>(c + 1);
    return c;
  }
  if (c >= 0x386 && c <= 0x3AB)
  {
    if (c == 0x386)
      return 0x3AC;
    if (c >= 0x388 && c <= 0x38A)
      return static_cast<char16_t>(c + 37);
    if (c == 0x38C)
      return 0x3CC;
    if (c == 0x38E || c == 0x38F)
      return static_cast<char16_t>(c + 63);
    if ((c >= 0x391 && c <= 0x3A1) || (c >= 0x3A3 && c <= 0x3AB))
      return static_cast<char16_t>(c + 32);
    return c;
  }
  if (c >= 0x410 && c <= 0x42F)
    return static_cast<char16_t>(c + 32);
  if (c >= 0x400 && c <= 0x40F)
    return static_cast<char16_t>(c + 80);
  if (c >= 0xFF21 && c <= 0xFF3A)
    return static_cast<char16_t>(c + 32);
  return c;
}

bool IsLetter(char16_t c)
{
  if (c < 0x80)
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z');
  if (c == 0xAA || c == 0xB5 || c == 0xBA)
    return true;
  if (c < 0xC0)
    return false;
  if (c <= 0x24F)
    return c != 0xD7 && c != 0xF7;
  if (c <= 0x2C1 || (c >= 0x2C6 && c <= 0x2D1) || (c >= 0x2E0 && c <= 0x2E4) || c == 0x2EC || c == 0x2EE)
    return true;
  if (c >= 0x370 && c <= 0x3FF)
    return c != 0x375 && c != 0x37E && c != 0x384 && c != 0x385 && c != 0x387 && c != 0x3F6 && !(c >= 0x378 && c <= 0x379) &&
           !(c >= 0x380 && c <= 0x383) && c != 0x38B && c != 0x38D && c != 0x3A2;
  if ((c >= 0x400 && c <= 0x481) || (c >= 0x48A && c <= 0x52F))
    return true;
  if ((c >= 0x531 && c <= 0x556) || (c >= 0x561 && c <= 0x587) || (c >= 0x5D0 && c <= 0x5EA) || (c >= 0x620 && c <= 0x64A))
    return true;
  if ((c >= 0xE01 && c <= 0xE30) || (c >= 0x1E00 && c <= 0x1FBC))
    return true;
  if ((c >= 0x3041 && c <= 0x3096) || (c >= 0x309D && c <= 0x309F) || (c >= 0x30A1 && c <= 0x30FA) || (c >= 0x30FC && c <= 0x30FF))
    return true;
  if ((c >= 0x3105 && c <= 0x312F) || (c >= 0x3131 && c <= 0x318E) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0x4E00 && c <= 0x9FFF))
    return true;
  if ((c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF))
    return true;
  return (c >= 0xFF21 && c <= 0xFF3A) || (c >= 0xFF41 && c <= 0xFF5A) || (c >= 0xFF66 && c <= 0xFFDC);
}

bool IsUpper(char16_t c)
{
  return Lower(c) != c;
}

bool IsControl(char16_t c)
{
  return c < 0x20 || (c >= 0x7F && c <= 0x9F);
}

bool IsWhite(char16_t c)
{
  return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
         c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

bool IsWord(char16_t c)
{
  return IsLetter(c) || IsAsciiDigit(c) || c == u'_' || (c >= 0x300 && c <= 0x36F) || c == 0x203F || c == 0x2040;
}

std::u16string Lower(std::u16string_view s)
{
  std::u16string out(s);
  for (auto& c : out)
    c = Lower(c);
  return out;
}

std::u16string Upper(std::u16string_view s)
{
  std::u16string out(s);
  for (auto& c : out)
    c = Upper(c);
  return out;
}

std::string LowerInvariant(std::string_view utf8)
{
  return Utf8(Lower(Utf16(utf8)));
}

std::string Folded(std::string_view utf8)
{
  bool ascii = true;
  for (char c : utf8)
    ascii = ascii && static_cast<unsigned char>(c) < 0x80;
  if (ascii)
  {
    std::string out(utf8);
    for (auto& c : out)
      if (c >= 'a' && c <= 'z')
        c = static_cast<char>(c - 32);
    return out;
  }
  return Utf8(Upper(Utf16(utf8)));
}

int CompareIgnoreCase(std::u16string_view a, std::u16string_view b)
{
  const std::size_t n = std::min(a.size(), b.size());
  for (std::size_t i = 0; i < n; ++i)
  {
    const char16_t x = Upper(a[i]), y = Upper(b[i]);
    if (x != y)
      return x < y ? -1 : 1;
  }
  return a.size() == b.size() ? 0 : a.size() < b.size() ? -1 : 1;
}

int CompareOrdinal(std::u16string_view a, std::u16string_view b)
{
  const int c = a.compare(b);
  return c < 0 ? -1 : c > 0 ? 1 : 0;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b)
{
  return Folded(a) == Folded(b);
}

bool StartsWithIgnoreCase(std::string_view s, std::string_view start)
{
  const std::u16string a = Upper(Utf16(s)), b = Upper(Utf16(start));
  return a.size() >= b.size() && a.compare(0, b.size(), b) == 0;
}

bool EndsWithIgnoreCase(std::string_view s, std::string_view end)
{
  const std::u16string a = Upper(Utf16(s)), b = Upper(Utf16(end));
  return a.size() >= b.size() && a.compare(a.size() - b.size(), b.size(), b) == 0;
}

bool ContainsIgnoreCase(std::string_view s, std::string_view part)
{
  const std::u16string a = Upper(Utf16(s)), b = Upper(Utf16(part));
  return a.find(b) != std::u16string::npos;
}

std::u16string Trim(std::u16string_view s)
{
  std::size_t b = 0, e = s.size();
  while (b < e && IsWhite(s[b]))
    ++b;
  while (e > b && IsWhite(s[e - 1]))
    --e;
  return std::u16string(s.substr(b, e - b));
}

std::string JsonString(std::string_view utf8)
{
  static const char* digits = "0123456789ABCDEF";
  std::string out = "\"";
  for (char16_t c : Utf16(utf8))
  {
    switch (c)
    {
    case u'\n': out += "\\n"; continue;
    case u'\r': out += "\\r"; continue;
    case u'\t': out += "\\t"; continue;
    case u'\b': out += "\\b"; continue;
    case u'\f': out += "\\f"; continue;
    case u'\\': out += "\\\\"; continue;
    default: break;
    }
    const bool plain = c >= 0x20 && c <= 0x7E && c != u'"' && c != u'&' && c != u'\'' && c != u'+' && c != u'<' && c != u'>' &&
                       c != u'`';
    if (plain)
      out.push_back(static_cast<char>(c));
    else
    {
      out += "\\u";
      for (int shift = 12; shift >= 0; shift -= 4)
        out.push_back(digits[(c >> shift) & 15]);
    }
  }
  return out + "\"";
}

std::string Hex(const std::uint8_t* bytes, std::size_t size)
{
  static const char* digits = "0123456789abcdef";
  std::string out;
  out.reserve(size * 2);
  for (std::size_t i = 0; i < size; ++i)
  {
    out.push_back(digits[bytes[i] >> 4]);
    out.push_back(digits[bytes[i] & 15]);
  }
  return out;
}

std::string Sha256Hex(const void* data, std::size_t size)
{
  char hex[65];
  if (disc_sha256_hex(data, size, hex) != 0)
    return {};
  return std::string(hex, 64);
}
}  // namespace mods::text
