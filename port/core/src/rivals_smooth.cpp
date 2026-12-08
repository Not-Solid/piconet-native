// Rivals drawn smoothly through rollbacks: rivals_smooth.h (each rival's own corrections, faded).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "rivals_smooth.h"

#include "game_facts.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace fzgx::net
{
namespace
{
constexpr u32 SEATS = 30;
constexpr u32 BLOCK = game::MACHINE_SIZE;
constexpr u32 POS = game::MACHINE_POSITION_X, START = 0x88, UP = game::MACHINE_UP_X;
constexpr u32 PLACE[3] = {0x158, 0x168, 0x178};  // the drawn matrix's translation (+0x14C, three rows of four)
constexpr u32 UP_AXIS[3] = {0x150, 0x160, 0x170};  // its second column: the machine's own up axis (tests' lift)
constexpr u32 AIRBORNE = 0x2;
constexpr u32 STARTS_OVER = 31;  // a frame advancing this many steps or more starts over
constexpr float SNAP = 2500.0f, TINY = 1e-4f, JUMP = 9.0f, LIFT = 5.0f;

float F(const Guest& g, u32 at) { return std::bit_cast<float>(g.Read32(at)); }
void SetF(Guest& g, u32 at, float v) { g.Write32(at, std::bit_cast<u32>(v)); }
}  // namespace

void SmoothDraw(Guest& g, const SmoothFrame& f)
{
  const u32 globals = layout::SMOOTH + SMOOTH_GLOBALS;
  const u32 machines = g.Read32(game::MACHINES_AT);
  if (!f.race || machines == 0)
  {
    g.Write32(globals + SMOOTH_LAST_STEP, 0x7FFFFFFF);
    return;
  }
  const u32 count = std::min<u32>(g.Read8(game::MACHINE_COUNT_AT), SEATS);
  if (g.Ram(machines, count * BLOCK) == nullptr)
  {
    g.Write32(globals + SMOOTH_LAST_STEP, 0x7FFFFFFF);
    return;
  }
  const u32 advanced = f.step - g.Read32(globals + SMOOTH_LAST_STEP);
  g.Write32(globals + SMOOTH_LAST_STEP, f.step);
  u32 flags = advanced < STARTS_OVER ? SMOOTH_ADVANCED : 0;
  g.Write32(globals + SMOOTH_LAST_CORRECTIONS, f.corrections);
  flags |= (f.tests & 0xF) << 2;
  // (the constants, where the image keeps them, and the frame's largest cut and body-to-shadow distance)
  SetF(g, globals + SMOOTH_FADE, SMOOTH_FADE_BY);
  SetF(g, globals + SMOOTH_SNAP, SNAP);
  SetF(g, globals + SMOOTH_TINY, TINY);
  SetF(g, globals + SMOOTH_JUMP, JUMP);
  SetF(g, globals + SMOOTH_LIFT, LIFT);
  for (u32 at : {SMOOTH_ZERO, SMOOTH_CUT, SMOOTH_CUT_SEAT, SMOOTH_SHADOW_PARTED})
    g.Write32(globals + at, 0);
  g.Write32(globals + SMOOTH_FRAMES, g.Read32(globals + SMOOTH_FRAMES) + 1);
  for (u32 i = 0; i < count; ++i)
  {
    const u32 m = machines + i * BLOCK, entry = layout::SMOOTH + i * SMOOTH_ENTRY_SIZE;
    if (i == f.local || i == f.followed)
    {
      // (drawn as the race has it; a racer followed later starts over then, not from this frame's place)
      g.Write8(entry + SMOOTH_HISTORY, 0);
      g.Write8(entry + SMOOTH_CORRECTED_BEFORE, 0);
      continue;
    }
    float p[3], o[3] = {0, 0, 0}, corr[3] = {0, 0, 0}, e[3] = {0, 0, 0};
    for (int k = 0; k < 3; ++k)
      p[k] = F(g, m + PLACE[k]);
    bool has = false, zero = true, corrected = false;
    if ((flags & SMOOTH_ADVANCED) != 0 && g.Read8(entry + SMOOTH_HISTORY) != 0)
    {
      // the rival's own correction: where it was drawn from last frame (the race's place then, +0) against where the
      // race has it now at that same step (the frame's own place when no step was run, else the step's end as kept
      // before the next step ran: f.after); a rival no rollback moved gets none
      const float* after = advanced == 0 ? p : (f.after != nullptr && i < f.after_count ? f.after[i] : nullptr);
      if (after != nullptr)
        for (int k = 0; k < 3; ++k)
          corr[k] = F(g, entry + SMOOTH_RACE + 4 * k) - after[k];
      has = true;
      // an isolated correction (none for this rival the frame before) is added whole: the rival is drawn on from
      // where it was, as the image's rule drew it; one in a run of corrections fades from its own frame (added whole
      // frame after frame, a sum crosses the snap), and so does a whole one that would snap where the faded one does
      // not
      const bool isolated = g.Read8(entry + SMOOTH_CORRECTED_BEFORE) == 0;
      float was[3], raw = 0, whole = 0;
      for (int k = 0; k < 3; ++k)
      {
        was[k] = F(g, entry + SMOOTH_OFFSET + 4 * k);
        o[k] = was[k] * SMOOTH_FADE_BY + corr[k];
        whole += o[k] * o[k];
        raw += corr[k] * corr[k];
      }
      if (!isolated || !(whole <= SNAP))
        for (int k = 0; k < 3; ++k)
          o[k] = (was[k] + corr[k]) * SMOOTH_FADE_BY;
      corrected = raw > TINY;
      if (raw > JUMP)
        g.Write32(globals + SMOOTH_JUMPING_RAW, g.Read32(globals + SMOOTH_JUMPING_RAW) + 1);
      if (corrected)
        flags |= SMOOTH_CORRECTED;
      float size = o[0] * o[0] + o[1] * o[1] + o[2] * o[2];
      if (size > SNAP)
      {
        // a correction too large to smooth even faded (a restore, a crash put right) is shown as the race has it: the
        // offset before is kept as it was, so the rival jumps by the correction alone, no further than unsmoothed
        for (int k = 0; k < 3; ++k)
          o[k] = was[k];
        size = o[0] * o[0] + o[1] * o[1] + o[2] * o[2];
      }
      // (a size that is not a number fails every compare: it snaps too)
      zero = (flags & SMOOTH_NONE) != 0 || !(size == size) || size > SNAP || size < TINY;
      for (int k = 0; k < 3; ++k)
        e[k] = was[k] + corr[k];  // the offset that would hold the drawn place still this frame
    }
    if (zero)
      o[0] = o[1] = o[2] = 0;
    if ((g.Read32(m + game::MACHINE_FLAGS) & AIRBORNE) == 0)
    {
      // on the road: only the part along the road is smoothed
      float u[3];
      for (int k = 0; k < 3; ++k)
        u[k] = F(g, m + UP + 4 * k);
      const float along = o[0] * u[0] + o[1] * u[1] + o[2] * u[2];
      if (along == along)
      {
        if ((flags & SMOOTH_KEEP_UP) == 0)
          for (int k = 0; k < 3; ++k)
            o[k] -= along * u[k];
        if (std::fabs(along) > F(g, globals + SMOOTH_CUT))
        {
          SetF(g, globals + SMOOTH_CUT, std::fabs(along));
          g.Write32(globals + SMOOTH_CUT_SEAT, i);
        }
      }
    }
    if (f.lift != 0 && (f.lift == 31 || f.lift - 1 == i))
      for (int k = 0; k < 3; ++k)
        o[k] = F(g, m + UP_AXIS[k]) * LIFT;
    if (has)
    {
      float off = 0;
      for (int k = 0; k < 3; ++k)
      {
        // (the drawn move against the race's own move from the corrected place: what the eye sees jump)
        const float d = o[k] - e[k];
        off += d * d;
      }
      if (off > JUMP)
        g.Write32(globals + SMOOTH_JUMPING, g.Read32(globals + SMOOTH_JUMPING) + 1);
    }
    for (int k = 0; k < 3; ++k)
    {
      const float d = p[k] + o[k];
      SetF(g, entry + SMOOTH_RACE + 4 * k, p[k]);
      SetF(g, entry + SMOOTH_OFFSET + 4 * k, o[k]);
      SetF(g, entry + SMOOTH_DRAWN + 4 * k, d);
      SetF(g, m + PLACE[k], d);
    }
    g.Write8(entry + SMOOTH_WRITTEN, 1);
    g.Write8(entry + SMOOTH_HISTORY, 1);
    g.Write8(entry + SMOOTH_CORRECTED_BEFORE, corrected ? 1 : 0);
  }
  if (!f.logs)
    return;
  const u32 at = layout::SMOOTH_LOG + 8 * (g.Read32(globals + SMOOTH_FRAMES) & (layout::SMOOTH_LOG_FRAMES - 1));
  g.Write16(at, static_cast<u16>(f.step));
  g.Write8(at + 2, static_cast<u8>(g.Read32(globals + SMOOTH_CUT_SEAT)));
  g.Write8(at + 3, static_cast<u8>(flags));
  g.Write16(at + 4, static_cast<u16>(g.Read32(globals + SMOOTH_CUT) >> 16));
  g.Write16(at + 6, 0);
}

SmoothRestored SmoothRestore(Guest& g)
{
  SmoothRestored out;
  const u32 machines = g.Read32(game::MACHINES_AT);
  if (machines == 0)
    return out;
  const u32 count = std::min<u32>(g.Read8(game::MACHINE_COUNT_AT), SEATS);
  if (g.Ram(machines, count * BLOCK) == nullptr)
    return out;
  for (u32 i = 0; i < count; ++i)
  {
    const u32 m = machines + i * BLOCK, entry = layout::SMOOTH + i * SMOOTH_ENTRY_SIZE;
    if (g.Read8(entry + SMOOTH_WRITTEN) == 0)
      continue;
    g.Write8(entry + SMOOTH_WRITTEN, 0);
    bool stands = true;
    for (int k = 0; k < 3; ++k)
      stands = stands && g.Read32(m + PLACE[k]) == g.Read32(entry + SMOOTH_DRAWN + 4 * k);
    if (!stands)
    {
      ++out.left;
      continue;
    }
    for (int k = 0; k < 3; ++k)
      g.Write32(m + PLACE[k], g.Read32(entry + SMOOTH_RACE + 4 * k));
    ++out.put_back;
  }
  return out;
}
}  // namespace fzgx::net
