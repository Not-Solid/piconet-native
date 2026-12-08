// A race's stat pack (the match start's "setup.stats"; protocol/formats.md section 2,
// handbook/stat-packs.md): a table of changed words of the game's car data, which the server hands every game of a
// race. Read here into checked values, or refused whole with a sentence that says which rule: a pack is the server's
// word, or a file's (a replay's header holds the match start), and its values go into the physics as they are.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "files.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <format>
#include <set>

#include "fzgx/stat_pack_text.h"

#include "const_ranges.h"
#include "stat_ranges.h"

namespace fzgx::stats
{
const Rule* RuleAt(u32 offset)
{
  if (offset % 4 != 0)
    return nullptr;
  for (const Rule& rule : RULES)
  {
    const u32 words = rule.kind == Kind::Points ? 12 : 1;
    if (offset >= rule.at && offset < rule.at + words * 4)
      return &rule;
  }
  return nullptr;
}

std::string WordName(u32 offset)
{
  const Rule* rule = RuleAt(offset);
  if (!rule)
    return std::format("+0x{:02X}", offset);
  if (rule->kind != Kind::Points)
    return rule->name;
  const u32 word = (offset - rule->at) / 4;
  return std::format("{}{}{}", rule->name, word / 3, "XYZ"[word % 3]);
}

std::string Text(float value)
{
  std::string text = std::format("{:f}", value);
  text.erase(text.find_last_not_of('0') + 1);
  if (text.back() == '.')
    text.pop_back();
  return text;
}

std::optional<std::string> Refusal(u32 block, u32 offset, u32 bits)
{
  const Rule& rule = *RuleAt(offset);
  if (rule.kind == Kind::Bytes)
  {
    if (((bits >> 16) & 0xFF) > static_cast<u32>(rule.high) || (bits & 0xFFFF) != 0)
      return std::format("is {:08X}: the second byte is at most {} and the last two are 0", bits, Text(rule.high));
    return std::nullopt;
  }
  // On the bits, before anything is compared: a number is the bits of 0, or a normal number. A denormal is read as
  // zero where the race runs, so it is neither "above" a floor nor "not 0" whatever a comparison here says.
  const u32 exponent = (bits >> 23) & 0xFF;
  if (bits != 0 && (exponent == 0 || exponent == 0xFF))
    return std::format("is the bits {:08X}, which is no number a pack may hold (a denormal, -0, an infinity or none at all)", bits);
  const float v = std::bit_cast<float>(bits);
  if (block >= MACHINES)
  {
    // a custom part: what it adds to a custom machine, of either sign; held by its size alone (stat_ranges.h)
    if (rule.below ? !(std::fabs(v) < rule.high) : !(std::fabs(v) <= rule.high))
      return std::format("is {}, and a part's value is {} {} from 0", Text(v), rule.below ? "less than" : "at most", Text(rule.high));
    return std::nullopt;
  }
  const bool z = rule.z_least != 0 && (offset - rule.at) / 4 % 3 == 2;
  if (z && std::fabs(v) < rule.z_least)
    return std::format("is {}, and a machine's hover point's Z is at least {} from 0", Text(v), Text(rule.z_least));
  if (!(v >= rule.low))
    return std::format("is {}, and must be at least {}", Text(v), Text(rule.low));
  if (rule.below ? !(v < rule.high) : !(v <= rule.high))
    return std::format("is {}, and must be {} {}", Text(v), rule.below ? "below" : "at most", Text(rule.high));
  return std::nullopt;
}
}  // namespace fzgx::stats

namespace fzgx::boot
{
namespace
{
// Standard base64 with its padding, and nothing else: no line break, no other alphabet. Nothing: not that.
std::optional<std::vector<u8>> Base64(const std::string& text)
{
  if (text.size() % 4 != 0)
    return std::nullopt;
  const auto six = [](char c) -> int {
    return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 :
           c == '+' ? 62 : c == '/' ? 63 : -1;
  };
  std::vector<u8> out;
  out.reserve(text.size() / 4 * 3);
  for (size_t i = 0; i < text.size(); i += 4)
  {
    const bool last = i + 4 == text.size();
    const int pad = last && text[i + 3] == '=' ? (text[i + 2] == '=' ? 2 : 1) : 0;
    u32 group = 0;
    for (int k = 0; k < 4; ++k)
    {
      const int v = k >= 4 - pad ? 0 : six(text[i + k]);
      if (v < 0)
        return std::nullopt;
      group = group << 6 | static_cast<u32>(v);
    }
    // the bits a padded group leaves over are zero in the one way to write its bytes
    if ((pad == 1 && (group & 0xFF) != 0) || (pad == 2 && (group & 0xFFFF) != 0))
      return std::nullopt;
    out.push_back(static_cast<u8>(group >> 16));
    if (pad < 2)
      out.push_back(static_cast<u8>(group >> 8));
    if (pad < 1)
      out.push_back(static_cast<u8>(group));
  }
  return out;
}

// A pack's name: what a log line and a list can show as it is.
bool NameOfAPack(const std::string& name)
{
  if (name.empty() || name.size() > MAX_STAT_NAME || name.front() == ' ' || name.back() == ' ')
    return false;
  for (const char c : name)
  {
    if (c < 0x20 || c > 0x7E)
      return false;
  }
  return true;
}

// The entries of a pack's bytes, each checked: the car data's and the constants', apart; nothing, and `why` says
// which rule. Every entry stands after the one before it, by block and offset, so the constants (CONST_BLOCK) come
// last, and a double's two slots stand together.
struct Entries
{
  std::vector<StatEntry> cars;
  std::vector<StatEntry> constants;
};

// The constants' entries, judged whole: a double's high slot is followed by its low slot and a low slot follows its
// high slot, and every value is in its range.
bool ConstantsHold(const std::vector<StatEntry>& constants, std::string* why)
{
  for (size_t i = 0; i < constants.size(); ++i)
  {
    const StatEntry& e = constants[i];
    const consts::Constant& c = consts::CONSTANTS[e.at];
    const bool high = c.kind == consts::Kind::Number64High;
    const bool paired = high ? i + 1 < constants.size() && constants[i + 1].at == e.at + 1
                             : c.kind != consts::Kind::Number64Low || (i != 0 && constants[i - 1].at + 1 == e.at);
    if (!paired)
    {
      *why = std::format("the constant {} is a 64-bit number, and the pack holds one of its two words", c.name);
      return false;
    }
    if (c.kind == consts::Kind::Number64Low)
      continue;
    if (const auto refused = consts::Refusal(e.at, e.value, high ? constants[i + 1].value : 0))
    {
      *why = std::format("the constant {} {}", c.name, *refused);
      return false;
    }
  }
  return true;
}

std::optional<Entries> EntriesOf(const std::vector<u8>& bytes, std::string* why)
{
  constexpr size_t MOST = stats::MOST_ENTRIES + consts::SLOTS;
  if (bytes.empty() || bytes.size() % file::STAT_ENTRY != 0 || bytes.size() / file::STAT_ENTRY > MOST)
  {
    *why = std::format("its values are {} bytes, which is not 1 to {} entries of {} bytes", bytes.size(), MOST,
                       file::STAT_ENTRY);
    return std::nullopt;
  }
  Entries out;
  out.cars.reserve(bytes.size() / file::STAT_ENTRY);
  StatEntry last{};
  for (size_t i = 0; i < bytes.size(); i += file::STAT_ENTRY)
  {
    const StatEntry e{bytes[i], bytes[i + 1], paint::Be32(bytes.data() + i + 2)};
    const size_t n = i / file::STAT_ENTRY;
    const bool constant = e.block == file::CONST_BLOCK;
    const bool out_of_order = n != 0 && (e.block < last.block || (e.block == last.block && e.at <= last.at));
    if (constant && out_of_order)
      *why = std::format("entry {} (block {}, slot {}) is there twice or out of order", n, e.block, e.at);
    else if (constant && e.at >= consts::SLOTS)
      *why = std::format("entry {} names the constant slot {}: the game has {}", n, e.at, consts::SLOTS);
    else if (constant)
    {
      out.constants.push_back(e);
      last = e;
      continue;
    }
    else if (e.block >= stats::BLOCKS)
      *why = std::format("entry {} names block {}: the car data has {}", n, e.block, stats::BLOCKS);
    else if (e.at == 0)
      *why = std::format("entry {} would write block {}'s word 0, the place of its name: a pack changes no name", n, e.block);
    else if (!stats::RuleAt(e.at))
      *why = std::format("entry {} names offset 0x{:02X} of block {}: no word a pack may change is there", n, e.at, e.block);
    else if (out_of_order)
      *why = std::format("entry {} (block {}, {}) is there twice or out of order", n, e.block, stats::WordName(e.at));
    else if (const auto refused = stats::Refusal(e.block, e.at, e.value))
      *why = std::format("block {}'s {} {}", e.block, stats::WordName(e.at), *refused);
    else
    {
      out.cars.push_back(e);
      last = e;
      continue;
    }
    return std::nullopt;
  }
  if (!ConstantsHold(out.constants, why))
    return std::nullopt;
  return out;
}
}  // namespace

namespace
{
// Why a pack's values, as they travel, are none a race takes ("" they are): the rules of EntriesOf, for the reader
// of a pack file's text (below).
std::string ValuesRefusal(const std::vector<u8>& bytes)
{
  std::string why;
  return EntriesOf(bytes, &why) ? std::string() : why;
}
}  // namespace

std::string StatFingerprint(const std::vector<u8>& values)
{
  std::vector<u8> hashed{file::STAT_FORMAT};
  hashed.insert(hashed.end(), values.begin(), values.end());
  return Sha1Hex(hashed.data(), hashed.size());
}

namespace
{
// A pack as the match start writes one (an object of name, fingerprint and values); empty: it is one, else why not.
std::string PackOfJson(const picojson::value& value, StatPack* pack)
{
  if (!value.is<picojson::object>())
    return "it is not an object";
  const auto& json = value.get<picojson::object>();
  const auto text = [&](const char* key) -> const std::string* {
    const auto member = json.find(key);
    return member != json.end() && member->second.is<std::string>() ? &member->second.get<std::string>() : nullptr;
  };
  const std::string* name = text("name");
  const std::string* fingerprint = text("fingerprint");
  const std::string* values = text("values");
  // (the longest text a whole table makes: four characters for three bytes)
  const std::optional<std::vector<u8>> bytes =
      values && values->size() <= ((stats::MOST_ENTRIES + consts::SLOTS) * file::STAT_ENTRY + 2) / 3 * 4
          ? Base64(*values)
          : std::nullopt;
  if (!name || !NameOfAPack(*name))
    return std::format("its name is not 1 to {} characters of plain ASCII, without a space at either end", MAX_STAT_NAME);
  if (!fingerprint || !values)
    return "it has no fingerprint or no values";
  if (!bytes)
    return "its values are not base64, or are more than the whole car data";
  std::string why;
  std::optional<Entries> entries = EntriesOf(*bytes, &why);
  if (!entries)
    return why;
  pack->entries = std::move(entries->cars);
  pack->constants = std::move(entries->constants);
  pack->fingerprint = StatFingerprint(*bytes);
  pack->name = *name;
  if (pack->fingerprint != *fingerprint)
    return std::format("its values' fingerprint is {}, and it says another", pack->fingerprint);
  return "";
}
}  // namespace

bool StatsOfSetup(const picojson::object& setup, const std::string& path, std::optional<StatPack>* out)
{
  out->reset();
  const auto it = setup.find("stats");
  if (it == setup.end() || it->second.is<picojson::null>())
    return true;
  StatPack pack;
  if (const std::string why = PackOfJson(it->second, &pack); !why.empty())
  {
    Error("fzgx: {}: the race's stat pack is refused: {}", path, why);
    return false;
  }
  *out = std::move(pack);
  return true;
}

std::optional<StatPack> PackOfStatsText(std::string_view text, std::string* why)
{
  picojson::value value;
  StatPack pack;
  const std::string all(text);
  // (a pack of somebody else's: a download, a host's lobby: nested too deep or a number too large ends the parser)
  if (boot::TooDeep(all) || boot::TooLarge(all) || !picojson::parse(value, all).empty())
    *why = "it is not JSON";
  else
    *why = PackOfJson(value, &pack);
  if (!why->empty())
    return std::nullopt;
  return pack;
}

bool PacksOfSetup(const picojson::object& setup, const std::string& path, std::vector<StatPack>* out)
{
  out->clear();
  const auto it = setup.find("packs");
  if (it == setup.end() || it->second.is<picojson::null>())
    return true;
  if (!it->second.is<picojson::array>() || it->second.get<picojson::array>().size() > MAX_SEAT_PACKS)
  {
    Error("fzgx: {}: the race's packs a seat are refused: not a list of at most {}", path, MAX_SEAT_PACKS);
    return false;
  }
  for (const picojson::value& value : it->second.get<picojson::array>())
  {
    StatPack pack;
    if (const std::string why = PackOfJson(value, &pack); !why.empty())
    {
      Error("fzgx: {}: the race's pack a seat {} is refused: {}", path, out->size() + 1, why);
      return false;
    }
    out->push_back(std::move(pack));
  }
  return true;
}
}  // namespace fzgx::boot

// ---- a stat pack file's text (fzgx/stat_pack_text.h): the launcher's StatPackText.Read and StatPack.ToWire ----
namespace fzgx::stats
{
namespace
{
constexpr std::string_view HEADER = "fzstats 1";
constexpr size_t MOST_CHARACTERS = size_t{1} << 20;   // (a whole car data's values are a tenth of it)
constexpr std::array<std::string_view, 3> PART_KINDS = {"body", "cockpit", "booster"};
constexpr u32 PARTS_OF_A_KIND = file::CAR_PARTS / 3;

std::string_view Trimmed(std::string_view line)
{
  while (!line.empty() && line.back() == '\r')
    line.remove_suffix(1);
  while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
    line.remove_prefix(1);
  while (!line.empty() && (line.back() == ' ' || line.back() == '\t'))
    line.remove_suffix(1);
  return line;
}

std::vector<std::string_view> Words(std::string_view line)
{
  std::vector<std::string_view> words;
  for (size_t i = 0; i < line.size();)
  {
    if (line[i] == ' ' || line[i] == '\t')
    {
      ++i;
      continue;
    }
    size_t end = i;
    while (end < line.size() && line[end] != ' ' && line[end] != '\t')
      ++end;
    words.push_back(line.substr(i, end - i));
    i = end;
  }
  return words;
}

// A word as a sentence may show it: its first 24 characters, anything not plain ASCII a question mark.
std::string Shown(std::string_view word)
{
  std::string out(word.substr(0, 24));
  for (char& c : out)
    if (c < ' ' || c > '~')
      c = '?';
  return out;
}

// A whole number of at most three digits, no sign, at most `most`.
bool Whole(std::string_view text, u32 most, u32* value)
{
  if (text.empty() || text.size() > 3)
    return false;
  u32 v = 0;
  for (const char c : text)
  {
    if (c < '0' || c > '9')
      return false;
    v = v * 10 + static_cast<u32>(c - '0');
  }
  *value = v;
  return v <= most;
}

// A decimal number and nothing else (-?digits(.digits)?([eE][+-]?digits)?): no sign of plus, no "NaN", no space.
bool Decimal(std::string_view t)
{
  size_t i = 0;
  const auto digits = [&] {
    const size_t from = i;
    while (i < t.size() && t[i] >= '0' && t[i] <= '9')
      ++i;
    return i > from;
  };
  if (i < t.size() && t[i] == '-')
    ++i;
  if (!digits())
    return false;
  if (i < t.size() && t[i] == '.')
  {
    ++i;
    if (!digits())
      return false;
  }
  if (i < t.size() && (t[i] == 'e' || t[i] == 'E'))
  {
    ++i;
    if (i < t.size() && (t[i] == '+' || t[i] == '-'))
      ++i;
    if (!digits())
      return false;
  }
  return i == t.size();
}

// The nearest number of the size to a decimal number's text; false: past what the size holds.
template <typename T>
bool Nearest(std::string_view text, T* value)
{
  const auto result = std::from_chars(text.data(), text.data() + text.size(), *value, std::chars_format::general);
  return result.ec == std::errc() && result.ptr == text.data() + text.size();
}

std::optional<u32> OffsetOf(std::string_view name)
{
  for (u32 offset = 4; offset < BLOCK_SIZE; offset += 4)
    if (RuleAt(offset) && WordName(offset) == name)
      return offset;
  return std::nullopt;
}

std::string Base64Of(const std::vector<u8>& bytes)
{
  static constexpr char ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((bytes.size() + 2) / 3 * 4);
  for (size_t i = 0; i < bytes.size(); i += 3)
  {
    const size_t n = std::min<size_t>(3, bytes.size() - i);
    const u32 group = static_cast<u32>(bytes[i]) << 16 | (n > 1 ? static_cast<u32>(bytes[i + 1]) << 8 : 0) |
                      (n > 2 ? static_cast<u32>(bytes[i + 2]) : 0);
    out.push_back(ALPHABET[group >> 18]);
    out.push_back(ALPHABET[(group >> 12) & 0x3F]);
    out.push_back(n > 1 ? ALPHABET[(group >> 6) & 0x3F] : '=');
    out.push_back(n > 2 ? ALPHABET[group & 0x3F] : '=');
  }
  return out;
}

// A value's line (machine ID, or body, cockpit, booster and its number; the stat's name; the value): its entry, or
// the sentence's end that says what is wrong.
// A pack's version (a pack file's "version" line; Online.Protocol StatPack.IsVersion): 1 to 4 whole numbers from 0 to
// 9999 with a dot between, each without a leading 0, so that one version has one text
bool VersionOfAPack(std::string_view version)
{
  size_t parts = 0;
  for (size_t from = 0; from <= version.size(); ++parts)
  {
    const size_t end = std::min(version.find('.', from), version.size());
    const std::string_view part = version.substr(from, end - from);
    if (part.empty() || part.size() > 4 || (part.size() > 1 && part[0] == '0') ||
        !std::all_of(part.begin(), part.end(), [](char c) { return c >= '0' && c <= '9'; }))
      return false;
    from = end + 1;
  }
  return parts <= 4;
}

std::optional<boot::StatEntry> EntryOf(const std::vector<std::string_view>& words, std::string* problem)
{
  std::optional<u32> part;
  for (u32 k = 0; k < PART_KINDS.size(); ++k)
    if (words[0] == PART_KINDS[k])
      part = k;
  if (!part && words[0] != "machine")
  {
    *problem = std::format("\"{}\" is not machine, body, cockpit or booster.", Shown(words[0]));
    return std::nullopt;
  }
  const u32 count = part ? PARTS_OF_A_KIND : MACHINES;
  u32 number = 0;
  if (words.size() < 2 || !Whole(words[1], count - 1, &number))
  {
    *problem = std::format("a {}'s number is 0 to {}.", words[0], count - 1);
    return std::nullopt;
  }
  const u32 block = part ? MACHINES + *part * PARTS_OF_A_KIND + number : number;
  if (words.size() >= 3 && words[2] == "Name")
  {
    *problem = "a pack changes no name.";
    return std::nullopt;
  }
  const std::optional<u32> at = words.size() < 3 ? std::nullopt : OffsetOf(words[2]);
  if (!at)
  {
    *problem = std::format("\"{}\" is no stat of a pack.", Shown(words.size() < 3 ? "" : words[2]));
    return std::nullopt;
  }
  if (*at == file::CAR_BYTES_AT)
  {
    u32 first = 0, second = 0;
    if (words.size() == 5 && Whole(words[3], 255, &first) && Whole(words[4], 255, &second))
      return boot::StatEntry{static_cast<u8>(block), static_cast<u8>(*at), first << 24 | second << 16};
    *problem = std::format("{} is two bytes: two whole numbers from 0 to 255.", words[2]);
    return std::nullopt;
  }
  float value = 0;
  if (words.size() != 4 || !Decimal(words[3]))
  {
    *problem = std::format("{}'s value is one decimal number.", words[2]);
    return std::nullopt;
  }
  if (!Nearest(words[3], &value))
  {
    *problem = std::format("{}'s value is past what a pack's number holds.", words[2]);
    return std::nullopt;
  }
  return boot::StatEntry{static_cast<u8>(block), static_cast<u8>(*at), std::bit_cast<u32>(value)};
}

// A constant's line (constant NAME VALUE): its entry, or its two for a 64-bit number, or the sentence's end.
bool ConstantOf(const std::vector<std::string_view>& words, std::vector<boot::StatEntry>* out, std::string* problem)
{
  std::optional<u32> slot;
  if (words.size() >= 2)
    for (u32 k = 0; k < consts::SLOTS && !slot; ++k)
      if (consts::CONSTANTS[k].kind != consts::Kind::Number64Low && words[1] == consts::CONSTANTS[k].name)
        slot = k;
  if (!slot)
  {
    *problem = std::format("\"{}\" is no constant of a pack.", Shown(words.size() < 2 ? "" : words[1]));
    return false;
  }
  const consts::Constant& constant = consts::CONSTANTS[*slot];
  if (words.size() != 3 || !Decimal(words[2]))
  {
    *problem = std::format("{}'s value is one decimal number.", constant.name);
    return false;
  }
  u32 bits = 0, low = 0;
  bool read = false;
  if (constant.kind == consts::Kind::Number32)
  {
    float value = 0;
    read = Nearest(words[2], &value);
    bits = std::bit_cast<u32>(value);
  }
  else
  {
    double value = 0;
    read = Nearest(words[2], &value);
    const std::uint64_t all = std::bit_cast<std::uint64_t>(value);
    bits = static_cast<u32>(all >> 32), low = static_cast<u32>(all);
  }
  if (!read)
  {
    *problem = std::format("{}'s value is past what a pack's number holds.", constant.name);
    return false;
  }
  out->push_back({file::CONST_BLOCK, static_cast<u8>(*slot), bits});
  if (constant.kind == consts::Kind::Number64High)
    out->push_back({file::CONST_BLOCK, static_cast<u8>(*slot + 1), low});
  return true;
}
}  // namespace

std::optional<PackOfAFile> PackOfText(std::string_view text, std::string* why)
{
  if (text.size() > MOST_CHARACTERS)
  {
    *why = "The file is longer than any stat pack.";
    return std::nullopt;
  }
  PackOfAFile pack;
  bool headed = false, named = false, authored = false, versioned = false, values = false;
  std::vector<boot::StatEntry> entries;
  std::set<std::pair<u32, u32>> seen;
  size_t n = 0;
  for (size_t from = 0; from <= text.size();)
  {
    const size_t end = std::min(text.find('\n', from), text.size());
    const std::string_view line = Trimmed(text.substr(from, end - from));
    from = end + 1;
    ++n;
    if (line.empty() || line[0] == '#')
      continue;
    if (!headed)
    {
      if (line != HEADER)
      {
        *why = std::format("Line {}: a stat pack file begins with \"{}\".", n, HEADER);
        return std::nullopt;
      }
      headed = true;
    }
    else if (!named)
    {
      if (!line.starts_with("name ") || !boot::NameOfAPack(std::string(line.substr(5))))
      {
        *why = std::format("Line {}: the second line is \"name\" and the pack's name, 1 to {} characters of plain ASCII.", n,
                           boot::MAX_STAT_NAME);
        return std::nullopt;
      }
      pack.name = line.substr(5);
      named = true;
    }
    else if (!values && !authored && (line == "author" || line.starts_with("author ")))
    {
      if (line.size() < 8 || !boot::NameOfAPack(std::string(line.substr(7))))
      {
        *why = std::format("Line {}: \"author\" is followed by 1 to {} characters of plain ASCII.", n, boot::MAX_STAT_NAME);
        return std::nullopt;
      }
      pack.author = line.substr(7);
      authored = true;
    }
    else if (!values && !versioned && (line == "version" || line.starts_with("version ")))
    {
      if (line.size() < 9 || !VersionOfAPack(line.substr(8)))
      {
        *why = std::format("Line {}: \"version\" is followed by the pack's version, 1 to 4 whole numbers from 0 to 9999 with "
                           "a dot between, without a leading 0 (5, or 5.0.4).", n);
        return std::nullopt;
      }
      pack.version = line.substr(8);
      versioned = true;
    }
    else
    {
      values = true;
      const std::vector<std::string_view> words = Words(line);
      std::string problem;
      const size_t before = entries.size();
      if (words[0] == "constant")
      {
        if (!ConstantOf(words, &entries, &problem))
        {
          *why = std::format("Line {}: {}", n, problem);
          return std::nullopt;
        }
      }
      else if (const std::optional<boot::StatEntry> entry = EntryOf(words, &problem))
        entries.push_back(*entry);
      else
      {
        *why = std::format("Line {}: {}", n, problem);
        return std::nullopt;
      }
      const boot::StatEntry& e = entries[before];
      if (!seen.insert({e.block, e.at}).second)
      {
        *why = e.block == file::CONST_BLOCK
                   ? std::format("Line {}: the constant {} is there twice.", n, consts::CONSTANTS[e.at].name)
                   : std::format("Line {}: {} {} is there twice.", n, words[0], WordName(e.at));
        return std::nullopt;
      }
    }
  }
  if (!named)
  {
    *why = std::format("The file has no \"{}\" line and \"name\" line at its top.", HEADER);
    return std::nullopt;
  }
  if (!versioned)   // every pack file says its version (the owner, 2026-11-19; Online.Protocol StatPackText.NoVersion)
  {
    *why = "This stat pack has no version line (version 1, for example).";
    return std::nullopt;
  }
  if (entries.empty())
  {
    *why = "The pack holds no value.";
    return std::nullopt;
  }
  // as a pack travels: by block and offset, so the constants (the last block) come last; 6 bytes an entry
  std::sort(entries.begin(), entries.end(), [](const boot::StatEntry& a, const boot::StatEntry& b) {
    return a.block != b.block ? a.block < b.block : a.at < b.at;
  });
  std::vector<u8> bytes;
  bytes.reserve(entries.size() * file::STAT_ENTRY);
  for (const boot::StatEntry& e : entries)
    bytes.insert(bytes.end(), {e.block, e.at, static_cast<u8>(e.value >> 24), static_cast<u8>(e.value >> 16),
                               static_cast<u8>(e.value >> 8), static_cast<u8>(e.value)});
  // what a pack may hold: the one set of rules a match start's pack is read by
  if (const std::string refused = boot::ValuesRefusal(bytes); !refused.empty())
  {
    *why = "The pack is refused: " + refused + ".";
    return std::nullopt;
  }
  pack.fingerprint = boot::StatFingerprint(bytes);
  pack.values = Base64Of(bytes);
  return pack;
}
}  // namespace fzgx::stats
