// Drawing fixes in the loaded course (course_fix.h says what and why).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "course_fix.h"

#include <array>
#include <cstring>

#include "internal.h"
#include "rollback.h"

namespace fzgx::course_fix
{
namespace
{
constexpr u32 COURSE_FILE = game::COURSE_FILE;  // in main.rel's .bss: the loaded course file, 0 before one
constexpr u32 PLACED_COUNT = file::COLI_PLACED_COUNT, PLACED = file::COLI_PLACED, PLACED_SIZE = file::COLI_PLACED_SIZE;
constexpr u32 PLACED_SCENE = file::COLI_PLACED_SCENE, SCENE_LOD_COUNT = file::COLI_SCENE_LOD_COUNT;
constexpr u32 SCENE_LODS = file::COLI_SCENE_LODS, LOD_MODEL = file::COLI_LOD_MODEL;
constexpr u32 NO_Z_UPDATE = file::COLI_PLACED_NO_Z_UPDATE, SCROLLS = file::COLI_PLACED_SCROLLS;
constexpr u32 MOST_PLACED = 8192;  // more than any course file of the disc has (Green Plant's Spiral: 3,111)
constexpr char GROUND[] = "MUT_GROUND_A";

// What the last walk found: the course it looked at (its file's address, its placements' count and list) and the
// placement's address, 0 when the course has none to fix. A course loaded again (a restart, the next race on the same
// course) is a new file with the bit clear: the found word is looked at every field, and a walk runs again when the
// course differs.
struct Found
{
  u32 file = 0, count = 0, list = 0;
  u32 placed = 0;
};
Found s_found;
bool s_said = false;

// A pointer of the loaded file: the loader made the offsets pointers; an offset still (a part it leaves alone) counts
// from the file's start.
u32 Pointer(u32 value, u32 file)
{
  return value >= layout::RAM ? value : file + value;
}

// The placement's model is MUT_GROUND_A: its scene object's first level of detail names it.
bool IsGround(const Guest& g, u32 placed, u32 file)
{
  const u32 scene = Pointer(g.Read32(placed + PLACED_SCENE), file);
  if (!g.Ram(scene, SCENE_LODS + 4) || g.Read32(scene + SCENE_LOD_COUNT) == 0)
    return false;
  const u32 lod = Pointer(g.Read32(scene + SCENE_LODS), file);
  if (!g.Ram(lod, LOD_MODEL + 4))
    return false;
  const u32 name = Pointer(g.Read32(lod + LOD_MODEL), file);
  if (!g.Ram(name, sizeof GROUND))
    return false;
  std::array<u8, sizeof GROUND> bytes{};
  g.CopyFrom(bytes.data(), name, bytes.size());
  return std::memcmp(bytes.data(), GROUND, sizeof GROUND) == 0;  // (the ending zero too: not MUT_GROUND_AB)
}

// The walk over the course's placements: the first ground placement with the venue's four scroll entries, or 0.
u32 Walk(const Guest& g, u32 file, u32 count, u32 list)
{
  for (u32 k = 0; k < count; ++k)
  {
    const u32 placed = list + k * PLACED_SIZE;
    if ((g.Read32(placed) & SCROLLS) == SCROLLS && IsGround(g, placed, file))
      return placed;
  }
  return 0;
}
}  // namespace

void Field(Guest& g, bool on)
{
  if (!on || !g.Ram(net::MODULE_POINTER, 4) || g.Read32(net::MODULE_POINTER) != layout::MAIN_REL)
    return;
  const u32 module = boot::MainRel(g);
  if (module == 0)
    return;
  const u32 file = g.Read32(module + COURSE_FILE);
  if (file == 0 || !g.Ram(file, PLACED + 4))
  {
    s_found = {};
    return;
  }
  const u32 count = g.Read32(file + PLACED_COUNT), list = Pointer(g.Read32(file + PLACED), file);
  if (count == 0 || count > MOST_PLACED || !g.Ram(list, count * PLACED_SIZE))
    return;
  if (s_found.file != file || s_found.count != count || s_found.list != list)
    s_found = {file, count, list, Walk(g, file, count, list)};
  if (s_found.placed == 0)
    return;
  const u32 flags = g.Read32(s_found.placed);
  if (flags & NO_Z_UPDATE)
    return;
  g.Write32(s_found.placed, flags | NO_Z_UPDATE);
  if (!s_said)
  {
    s_said = true;
    Notice("fzgx: muteCityGroundFix: the Mute City ground's lights drawn without depth writes (placement {} of {}, "
           "flags {:08X} -> {:08X}); the launch file's \"muteCityGroundFix\": false draws them as the game does",
           (s_found.placed - list) / PLACED_SIZE, count, flags, flags | NO_Z_UPDATE);
  }
}
}  // namespace fzgx::course_fix
