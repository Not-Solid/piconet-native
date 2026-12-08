// statpack.cpp: mods/statpack.h (Launcher.Core Files/StatPackImport.cs: Differences, FileNameOf, and the pack's text as
// Online.Protocol's StatPackText.Write writes it; StatPack.Of's checks with the core's rows, fzgx/stat_ranges.h).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "mods/statpack.h"

#include <charconv>
#include <cstdint>
#include <cstring>
#include <format>
#include <set>
#include <vector>

#include "mods/guard.h"
#include "stat_ranges.h"

namespace mods
{
namespace
{
std::uint32_t Le32(const std::uint8_t* p)
{
  return std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8) | (std::uint32_t{p[2]} << 16) | (std::uint32_t{p[3]} << 24);
}
std::uint32_t Be32(const std::uint8_t* p)
{
  return (std::uint32_t{p[0]} << 24) | (std::uint32_t{p[1]} << 16) | (std::uint32_t{p[2]} << 8) | std::uint32_t{p[3]};
}

// A word of a block as a pack holds it: the file's words are low byte first, the game's high byte first, and a pack's
// bits are the game's; the four bytes at 0x48 stand as they are in both.
std::uint32_t Word(const Bytes& data, std::uint32_t block, std::uint32_t at)
{
  const std::uint8_t* p = data.data() + fzgx::stats::BlockAt(block) + at;
  return at == fzgx::file::CAR_BYTES_AT ? Be32(p) : Le32(p);
}

std::string BlockName(std::uint32_t block)
{
  static const char* const kinds[3] = {"body", "cockpit", "booster"};
  const std::uint32_t per = fzgx::file::CAR_PARTS / 3;
  return block < fzgx::stats::MACHINES ? std::format("machine {}", block)
                                       : std::format("{} {}", kinds[(block - fzgx::stats::MACHINES) / per], (block - fzgx::stats::MACHINES) % per);
}

// A number as the pack file writes it: the shortest text that reads back to the same bits (StatPackRules.Number, "R")
std::string Number(std::uint32_t bits)
{
  float v;
  std::memcpy(&v, &bits, 4);
  char out[40];
  const auto r = std::to_chars(out, out + sizeof out, v);
  return std::string(out, r.ptr);
}

bool IsName(const std::string& name)
{
  if (name.empty() || name.size() > StatPackImport::MostName || name.front() == ' ' || name.back() == ' ')
    return false;
  for (const char c : name)
    if (c < 0x20 || c > 0x7E)
      return false;
  return true;
}
}  // namespace

std::string StatPackImport::NameOf(const std::string& mod_name)
{
  std::string name;
  for (const char c : mod_name)
    if (c >= ' ' && c < 0x7F)
      name.push_back(c);
  const auto trim = [](std::string& s) {
    while (!s.empty() && s.front() == ' ')
      s.erase(s.begin());
    while (!s.empty() && s.back() == ' ')
      s.pop_back();
  };
  trim(name);
  if (name.size() > MostName)
    name.resize(MostName), trim(name);
  return name.empty() ? "Mod" : name;
}

std::string StatPackImport::FileNameOf(const std::string& name)
{
  std::string plain;
  for (const char c : name)
    plain.push_back((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ? c : '-');
  while (!plain.empty() && plain.front() == '.')
    plain.erase(plain.begin());
  while (!plain.empty() && plain.back() == '.')
    plain.pop_back();
  return (plain.empty() ? std::string("pack") : plain) + ".fzstats";
}

StatPackImport::Made StatPackImport::Of(const Bytes& disc_file, const Bytes& changed_file, const std::string& name)
{
  Made made;
  const std::optional<Bytes> disc = ModGuard::CarDataOf(disc_file);
  if (!disc)
  {
    made.refusal = "The disc's car data cannot be read.";
    return made;
  }
  const std::optional<Bytes> changed = ModGuard::CarDataOf(changed_file);
  if (!changed)
  {
    made.refusal = "The mod's car data is not a car data file.";
    return made;
  }
  if (!IsName(name))
  {
    made.refusal = std::format("A pack's name is 1 to {} characters of plain ASCII, without a space at either end.", MostName);
    return made;
  }
  struct Entry
  {
    std::uint32_t block, at, bits;
  };
  std::vector<Entry> entries;
  for (std::uint32_t block = 0; block < fzgx::stats::BLOCKS; ++block)
    for (std::uint32_t at = 4; at < fzgx::stats::BLOCK_SIZE; at += 4)
      if (const std::uint32_t w = Word(*changed, block, at); w != Word(*disc, block, at))
        entries.push_back({block, at, w});
  const auto differ = [&](std::size_t from, std::size_t to) {
    to = std::min({to, disc->size(), changed->size()});
    return disc->size() != changed->size() || std::memcmp(disc->data() + from, changed->data() + from, to - from) != 0;
  };
  made.names_differ = differ(fzgx::file::CAR_NAMES_AT, fzgx::file::CAR_PARTS_AT) || differ(fzgx::file::CAR_PART_NAMES_AT, disc->size());
  if (entries.empty())
  {
    made.refusal = "Every value of the file is the disc's own: there is nothing for a pack to hold.";
    return made;
  }
  // StatPack.Of's checks, entry by entry, with the core's rows
  for (const Entry& e : entries)
  {
    const std::string where = BlockName(e.block);
    if (!fzgx::stats::RuleAt(e.at))
    {
      made.refusal = std::format("{}: no word a pack may change is at offset 0x{:02X}.", where, e.at);
      return made;
    }
    if (const std::optional<std::string> problem = fzgx::stats::Refusal(e.block, e.at, e.bits))
    {
      made.refusal = std::format("{} {} {}.", where, fzgx::stats::WordName(e.at), *problem);
      return made;
    }
  }
  // the text (StatPackText.Write), with its version line
  std::string text = "fzstats 1\nname " + name + "\nversion 1\n";
  std::set<std::uint32_t> machines, parts;
  for (const Entry& e : entries)
  {
    (e.block < fzgx::stats::MACHINES ? machines : parts).insert(e.block);
    const std::string value = e.at == fzgx::file::CAR_BYTES_AT ? std::format("{} {}", e.bits >> 24, (e.bits >> 16) & 0xFF) : Number(e.bits);
    text += BlockName(e.block) + " " + fzgx::stats::WordName(e.at) + " " + value + "\n";
  }
  made.text = std::move(text);
  made.values = static_cast<int>(entries.size());
  made.machines = static_cast<int>(machines.size()), made.parts = static_cast<int>(parts.size());
  return made;
}
}  // namespace mods
