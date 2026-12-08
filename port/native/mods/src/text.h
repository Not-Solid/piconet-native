// text.h: what the launcher's .NET strings did for the mod library, on UTF-8 text: UTF-16 units (the launcher's
// comparisons, lengths and case run on them), the invariant culture's simple case mapping and the character classes
// it used (char.IsLetter, IsUpper, IsControl, IsWhiteSpace, a regex's \w), OrdinalIgnoreCase, and the JSON the
// launcher's System.Text.Json writes (its default encoder's escapes).
// The case mapping and the classes cover ASCII, Latin-1, Latin Extended-A, Greek, Cyrillic, the CJK and kana blocks,
// Hangul and the full-width forms: every name a mod has been seen with; another script's letters are letters with no
// case. (A narrower table than .NET's ICU: README.md "Not exactly the launcher's".)
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace mods::text
{
std::u16string Utf16(std::string_view utf8);  // invalid bytes as U+FFFD, as .NET's decoder
std::string Utf8(std::u16string_view utf16);  // a lone surrogate as U+FFFD
bool ValidUtf8(std::string_view bytes);

char16_t Upper(char16_t c);  // char.ToUpperInvariant
char16_t Lower(char16_t c);  // char.ToLowerInvariant
bool IsLetter(char16_t c);
bool IsUpper(char16_t c);
bool IsControl(char16_t c);
bool IsWhite(char16_t c);
bool IsWord(char16_t c);  // a regex's \w
inline bool IsAsciiDigit(char16_t c) { return c >= u'0' && c <= u'9'; }

std::u16string Lower(std::u16string_view s);
std::u16string Upper(std::u16string_view s);
std::string LowerInvariant(std::string_view utf8);  // string.ToLowerInvariant
// A key under which two strings are equal as OrdinalIgnoreCase holds them (each unit upper-cased).
std::string Folded(std::string_view utf8);
// string.Compare(a, b, OrdinalIgnoreCase) and string.CompareOrdinal (UTF-16 units)
int CompareIgnoreCase(std::u16string_view a, std::u16string_view b);
int CompareOrdinal(std::u16string_view a, std::u16string_view b);
bool EqualsIgnoreCase(std::string_view a, std::string_view b);
bool StartsWithIgnoreCase(std::string_view s, std::string_view start);
bool EndsWithIgnoreCase(std::string_view s, std::string_view end);
bool ContainsIgnoreCase(std::string_view s, std::string_view part);
// string.Trim() (char.IsWhiteSpace)
std::u16string Trim(std::u16string_view s);

// A JSON string as System.Text.Json's default encoder writes it (quotes included).
std::string JsonString(std::string_view utf8);

std::string Hex(const std::uint8_t* bytes, std::size_t size);  // lower case
// The lower-case hex SHA-256 of some bytes (port/native/disc/disc_sha256.h); empty when the platform's hash failed.
std::string Sha256Hex(const void* data, std::size_t size);
}  // namespace mods::text
