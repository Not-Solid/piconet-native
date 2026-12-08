// guard.cpp: mods/guard.h (ModGuard.cs, with StatPackImport.CarDataOf). The .lz unpacking is the core's
// (fzgx/art.h UnpackWhole: the launcher's AvLz), the car data's blocks the core's (stat_ranges.h), the pinned files
// the disc checks' (disc_check.h, DiscPins.json).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "mods/guard.h"

#include <algorithm>
#include <cstring>
#include <set>

#include "coli.h"
#include "disc_check.h"
#include "fzgx/art.h"
#include "stat_ranges.h"
#include "text.h"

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

// The disc's .lz packed form, as Unpacked and CarDataOf take it: the first word (low byte first) the packed length.
bool LooksPacked(const Bytes& file)
{
  return file.size() >= 8 && Le32(file.data()) == static_cast<std::uint32_t>(file.size() - 8);
}

constexpr std::size_t LargestCarData = 0x6000;
constexpr std::size_t CarNames = fzgx::file::CAR_NAMES_AT, CarPartNames = fzgx::file::CAR_PART_NAMES_AT;

// StatPackImport.CarDataOf: the bytes as unpacked car data, or nothing when they are not car data by their shape.
std::optional<Bytes> CarDataOf(const Bytes& file)
{
  Bytes data = file;
  if (LooksPacked(file))
  {
    if (Le32(file.data() + 4) > LargestCarData)
      return std::nullopt;
    if (!fzgx::art::UnpackWhole(file, &data))
      return std::nullopt;
  }
  if (data.size() < CarPartNames || data.size() > LargestCarData)
    return std::nullopt;
  for (std::uint32_t block = 0; block < fzgx::stats::BLOCKS; ++block)
    if (Le32(data.data() + fzgx::stats::BlockAt(block)) != 0)
      return std::nullopt;
  for (std::size_t i = fzgx::stats::MACHINES * fzgx::stats::BLOCK_SIZE; i < CarNames; ++i)
    if (data[i] != 0)
      return std::nullopt;
  return data;
}

constexpr std::uint32_t FogCurvesAt = 0x80, FogAt = 0x84, FogSize = 0x24, FogCurves = 6, FogKeySize = 0x14, MostFogKeys = 4096;

// Where the fog's values are in a course file: the fog itself, and each fog curve's keys.
std::vector<std::pair<std::int64_t, std::int64_t>> FogRanges(const Bytes& data)
{
  std::vector<std::pair<std::int64_t, std::int64_t>> ranges;
  if (data.size() < 0xE8)
    return ranges;
  const std::int64_t length = static_cast<std::int64_t>(data.size());
  const std::int32_t fog = static_cast<std::int32_t>(Be32(data.data() + FogAt));
  if (fog > 0 && std::int64_t{fog} + FogSize <= length)
    ranges.emplace_back(fog, std::int64_t{fog} + FogSize);
  const std::int32_t curves = static_cast<std::int32_t>(Be32(data.data() + FogCurvesAt));
  if (curves > 0 && std::int64_t{curves} + FogCurves * 8 <= length)
    for (std::uint32_t c = 0; c < FogCurves; ++c)
    {
      const std::int32_t count = static_cast<std::int32_t>(Be32(data.data() + curves + c * 8));
      const std::int32_t keys = static_cast<std::int32_t>(Be32(data.data() + curves + c * 8 + 4));
      if (count > 0 && count <= static_cast<std::int32_t>(MostFogKeys) && keys > 0 &&
          std::int64_t{keys} + std::int64_t{count} * FogKeySize <= length)
        ranges.emplace_back(keys, std::int64_t{keys} + std::int64_t{count} * FogKeySize);
    }
  return ranges;
}

bool OnlyFogDiffers(const Bytes& mod, const Bytes& disc)
{
  const auto free = FogRanges(disc);
  for (std::size_t i = 0; i < disc.size(); ++i)
    if (mod[i] != disc[i] &&
        std::none_of(free.begin(), free.end(), [&](const auto& r) { return std::int64_t(i) >= r.first && std::int64_t(i) < r.second; }))
      return false;
  return true;
}

// Which part of a course differs, by the stage editor's readers. coli::PastEnd goes on up, as the C#'s
// EndOfStreamException did.
std::string WhatDiffers(const Bytes& mod, const Bytes& disc)
{
  try
  {
    const coli::Scene ms = coli::ReadScene(mod), ds = coli::ReadScene(disc);
    const coli::Track mt = coli::ReadTrack(mod), dt = coli::ReadTrack(disc);
    if (!coli::SameTrack(mt, dt) || ms.track_length != ds.track_length || ms.open != ds.open)
      return "track shape";
    if (!coli::SameObjects(ms.objects, ds.objects) || ms.track_min_height != ds.track_min_height)
      return "objects";
    return "collision or other course data";
  }
  catch (const coli::Bad&)
  {
    return "not readable";
  }
}

bool TrackModelPath(std::string_view path)
{
  // ^stage/st\d+\.gma(\.lz)?$, any case ($ also before a last '\n')
  std::string p(path);
  if (!p.empty() && p.back() == '\n')
    p.pop_back();
  const std::string lower = text::LowerInvariant(p);
  if (lower.rfind("stage/st", 0) != 0)
    return false;
  std::size_t i = 8, digits = 0;
  while (i < lower.size() && lower[i] >= '0' && lower[i] <= '9')
    ++i, ++digits;
  if (digits == 0)
    return false;
  const std::string rest = lower.substr(i);
  return rest == ".gma" || rest == ".gma.lz";
}

std::string Cleaned(std::string_view disc_path)
{
  std::string path(disc_path);
  std::replace(path.begin(), path.end(), '\\', '/');
  const std::size_t start = path.find_first_not_of('/');
  return start == std::string::npos ? std::string() : path.substr(start);
}

bool StartsWith(const std::string& s, std::string_view p)
{
  return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}
bool EndsWith(const std::string& s, std::string_view p)
{
  return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}
}  // namespace

std::string_view ClassWord(ModFileClass kind)
{
  switch (kind)
  {
  case ModFileClass::Code: return "code";
  case ModFileClass::CarData: return "cardata";
  case ModFileClass::Course: return "course";
  case ModFileClass::Ghost: return "ghost";
  default: return "look";
  }
}

std::optional<ModFileClass> ClassOfWord(std::string_view word)
{
  // Enum.TryParse(ignoreCase): names or numbers, a list of them OR'ed, spaces around each
  static const char* names[] = {"look", "code", "cardata", "course", "ghost"};
  int value = 0;
  std::size_t at = 0;
  if (word.empty())
    return std::nullopt;
  while (at <= word.size())
  {
    std::size_t end = word.find(',', at);
    if (end == std::string_view::npos)
      end = word.size();
    const std::u16string part = text::Trim(text::Utf16(word.substr(at, end - at)));
    const std::string one = text::LowerInvariant(text::Utf8(part));
    if (one.empty())
      return std::nullopt;
    int v = -1;
    for (int i = 0; i < 5; ++i)
      if (one == names[i])
        v = i;
    if (v < 0)
    {
      std::size_t k = one[0] == '+' || one[0] == '-' ? 1 : 0;
      if (k == one.size())
        return std::nullopt;
      long long n = 0;
      for (; k < one.size(); ++k)
      {
        if (one[k] < '0' || one[k] > '9' || n > 1'000'000'000)
          return std::nullopt;
        n = n * 10 + (one[k] - '0');
      }
      v = static_cast<int>(one[0] == '-' ? -n : n);
    }
    value |= v;
    at = end + 1;
  }
  if (value < 0 || value > 4)
    return std::nullopt;  // (the launcher keeps an undefined number as a class of no name)
  return static_cast<ModFileClass>(value);
}

ModFileClass ModGuard::Classify(std::string_view disc_path)
{
  const std::string path = Cleaned(disc_path);
  const std::string lower = text::LowerInvariant(path);
  bool code = StartsWith(lower, "sys/") || lower == "main.dol" || EndsWith(lower, ".dol") || EndsWith(lower, ".rel") ||
              StartsWith(lower, "enemy_line/");
  for (int i = 0; !code && i < disc_pins_game.nnamed; ++i)
    code = text::EqualsIgnoreCase(disc_pins_game.named[i].name, "files/" + path);
  if (code)
    return ModFileClass::Code;
  if (lower == "game/cardata.lz")
    return ModFileClass::CarData;
  if (StartsWith(lower, "stage/coli_course") && EndsWith(lower, ".lz"))
    return ModFileClass::Course;
  return StartsWith(lower, "staff_ghost/") || StartsWith(lower, "story_ghost/") ? ModFileClass::Ghost : ModFileClass::Look;
}

bool ModGuard::IsTrackModel(std::string_view disc_path)
{
  return TrackModelPath(Cleaned(disc_path));
}

ModVerdict ModGuard::Check(std::string_view disc_path, const Bytes& mod, const Bytes* disc)
{
  const ModFileClass kind = Classify(disc_path);
  if (kind == ModFileClass::Look && IsTrackModel(disc_path))
    return disc && Same(mod, *disc) ? ModVerdict::Anywhere() : ModVerdict{false, std::string(TrackWhy)};
  return Check(kind, mod, disc);
}

ModVerdict ModGuard::Check(ModFileClass kind, const Bytes& mod, const Bytes* disc)
{
  switch (kind)
  {
  case ModFileClass::Code: return {false, std::string(CodeWhy)};
  case ModFileClass::Ghost: return {false, std::string("Ghosts: single player only")};
  case ModFileClass::CarData: return CarData(mod, disc);
  case ModFileClass::Course: return Course(mod, disc);
  default: return ModVerdict::Anywhere();
  }
}

ModVerdict ModGuard::CarData(const Bytes& mod, const Bytes* disc)
{
  const std::optional<Bytes> d = disc ? CarDataOf(*disc) : std::nullopt;
  if (!d)
    return {false, std::string("Car data: the disc's cannot be read")};
  const std::optional<Bytes> m = CarDataOf(mod);
  if (!m)
    return {false, std::string("Car data: not readable")};
  std::set<std::uint32_t> machines;
  int parts = 0;
  for (std::uint32_t block = 0; block < fzgx::stats::BLOCKS; ++block)
  {
    const std::uint32_t at0 = fzgx::stats::BlockAt(block);
    for (std::uint32_t at = 4; at < fzgx::stats::BLOCK_SIZE; at += 4)
    {
      // the per-machine camera (CameraReorienting 0x4C, CameraRepositioning 0x50) is no word the race reads
      if (at == 0x4C || at == 0x50 || std::memcmp(m->data() + at0 + at, d->data() + at0 + at, 4) == 0)
        continue;
      if (block < fzgx::stats::MACHINES)
        machines.insert(block);
      else
        ++parts;
    }
  }
  if (machines.empty() && parts == 0)
    return ModVerdict::Anywhere();
  if (!machines.empty())
    return {false, "Machine stats changed (" + std::to_string(machines.size()) + " machines): single player only"};
  return {false, std::string("Custom part stats changed: single player only")};
}

ModVerdict ModGuard::Course(const Bytes& mod, const Bytes* disc)
{
  const std::optional<Bytes> d = disc ? Unpacked(*disc) : std::nullopt;
  if (!d)
    return {false, std::string("Course file: the disc's cannot be read")};
  const std::optional<Bytes> m = Unpacked(mod);
  if (!m)
    return {false, std::string("Course file: not readable")};
  try
  {
    coli::ReadScene(*d);
  }
  catch (const coli::Bad&)
  {
    return {false, std::string("Course file: the disc's cannot be read")};
  }
  if (m->size() == d->size() && OnlyFogDiffers(*m, *d))
    return ModVerdict::Anywhere();
  return {false, "Course changed: " + WhatDiffers(*m, *d) + ": single player only"};
}

std::optional<Bytes> ModGuard::CarDataOf(const Bytes& file) { return mods::CarDataOf(file); }

std::optional<Bytes> ModGuard::Unpacked(const Bytes& file)
{
  if (!LooksPacked(file))
    return file;
  if (Le32(file.data() + 4) > static_cast<std::uint32_t>(MostUnpacked))
    return std::nullopt;
  Bytes out;
  if (!fzgx::art::UnpackWhole(file, &out))
    return std::nullopt;
  return out;
}

bool ModGuard::Same(const Bytes& a, const Bytes& b)
{
  if (a == b)
    return true;
  // the same once unpacked: both packed, both unpacking
  if (!LooksPacked(a) || !LooksPacked(b))
    return false;
  const auto ua = Unpacked(a);
  if (!ua)
    return false;
  const auto ub = Unpacked(b);
  return ub && *ua == *ub;
}
}  // namespace mods
