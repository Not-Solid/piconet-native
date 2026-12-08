// The rivals drawn smoothly through rollbacks (src/rivals_smooth.h: each rival's own corrections, faded, on the
// image's smooth.py record): the image's checks of it that still hold (port/image/tests/test_smooth.py: the height
// kept on the road, the air, the snaps, a held frame, the log, the tests' bits) against a made-up race of two
// machines, and the native program's own: a rival's own correction only, the fade on a correction frame too, the local
// and the followed racer never smoothed, the race's places put back. No game data.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "harness.h"

#include "rivals_smooth.h"

#include <bit>
#include <cmath>
#include <limits>
#include <vector>

namespace
{
using namespace fzgx::net;

constexpr u32 BLOCKS = 0x80600000;  // the machines' blocks (two)
constexpr u32 RIVAL = 0, LOCAL = 1;
constexpr u32 AIR = 0x2;
constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
const u32 GLOBALS = layout::SMOOTH + SMOOTH_GLOBALS;

struct V
{
  float x = 0, y = 0, z = 0;
  float operator[](int k) const { return k == 0 ? x : k == 1 ? y : z; }
};

float F(const Guest& g, u32 at) { return std::bit_cast<float>(g.Read32(at)); }
void SetF(Guest& g, u32 at, float v) { g.Write32(at, std::bit_cast<u32>(v)); }
V Get3(const Guest& g, u32 at) { return {F(g, at), F(g, at + 4), F(g, at + 8)}; }
void Set3(Guest& g, u32 at, V v)
{
  SetF(g, at, v.x), SetF(g, at + 4, v.y), SetF(g, at + 8, v.z);
}
V Drawn(const Guest& g, u32 machine) { return {F(g, machine + 0x158), F(g, machine + 0x168), F(g, machine + 0x178)}; }
bool Near(float a, float b, float within = 1e-4f) { return std::fabs(a - b) <= within; }
bool Near(V a, V b, float within = 1e-4f) { return Near(a.x, b.x, within) && Near(a.y, b.y, within) && Near(a.z, b.z, within); }
float Along(V o, V u) { return o.x * u.x + o.y * u.y + o.z * u.z; }

struct Out
{
  V offset, drawn;
  std::array<u8, 8> log{};
  bool block_kept = true;  // of the rival's block, only the drawn translation was written
};

struct Race
{
  TestHost host;
  Guest g{host, Data()};
  const V at{100, 20, 300}, moved{1, 0, 2};

  // One displayed frame of the smoothing for the rival: it stands at (100, 20, 300), was drawn with `offset` last
  // frame and has moved (1, 0, 2) in this frame's one step (`since` steps since the frame before; 0: a frame the time
  // sync held, its step run again). `from`: the race's place it was drawn from last frame; `after`: that step's place
  // as the race has it now (nullptr: not known). Both default to at - moved: no rollback moved it. (In a frame of no
  // step the rival's own place is the place after.)
  Out Frame(V offset, V up, u32 flags = 0, const V* from = nullptr, const V* after = nullptr, u32 tests = 0,
            u32 since = 1, bool logs = true, u32 followed = 30, bool after_known = true, bool corrected_before = false)
  {
    const u32 step = 1000;
    for (u32 a = layout::SMOOTH; a < layout::SMOOTH + SMOOTH_GLOBALS + 64; a += 4)
      g.Write32(a, 0);
    for (u32 a = layout::SMOOTH_LOG; a < layout::SMOOTH_LOG + 8 * layout::SMOOTH_LOG_FRAMES; a += 4)
      g.Write32(a, 0);
    g.Write32(game::MACHINES_AT, BLOCKS);
    g.Write8(game::MACHINE_COUNT_AT, LOCAL + 1);
    g.Write32(GLOBALS + SMOOTH_LAST_STEP, step - since);
    g.Write32(GLOBALS + SMOOTH_FRAMES, 7);
    const u32 m = BLOCKS + RIVAL * game::MACHINE_SIZE, seat = layout::SMOOTH + RIVAL * SMOOTH_ENTRY_SIZE;
    for (u32 a = BLOCKS; a < BLOCKS + 2 * game::MACHINE_SIZE; a += 4)
      g.Write32(a, 0x5A5A5A5A);
    g.Write32(m, flags);
    Set3(g, m + 0x7C, at);
    Set3(g, m + 0x88, {at.x - moved.x, at.y - moved.y, at.z - moved.z});
    for (int k = 0; k < 3; ++k)
      SetF(g, m + 0x158 + 0x10 * k, at[k]);
    Set3(g, m + 0x1BC, up);
    Set3(g, seat + SMOOTH_OFFSET, offset);
    const V still = since == 0 ? at : V{at.x - moved.x, at.y - moved.y, at.z - moved.z};
    const V drawn_from = from ? *from : still;
    Set3(g, seat + SMOOTH_RACE, drawn_from);
    Set3(g, seat + SMOOTH_DRAWN, {drawn_from.x + offset.x, drawn_from.y + offset.y, drawn_from.z + offset.z});
    g.Write8(seat + SMOOTH_HISTORY, 1);
    g.Write8(seat + SMOOTH_CORRECTED_BEFORE, corrected_before ? 1 : 0);
    const V now_after = after ? *after : still;
    float places[2][3] = {{now_after.x, now_after.y, now_after.z}, {0, 0, 0}};
    std::vector<u8> before(host.ram.begin() + (m - 0x80000000), host.ram.begin() + (m - 0x80000000) + game::MACHINE_SIZE);
    SmoothFrame f;
    f.race = true, f.step = step, f.tests = tests, f.logs = logs, f.local = LOCAL;
    f.followed = followed;
    if (after_known)
      f.after = places, f.after_count = 2;
    SmoothDraw(g, f);
    Out out;
    out.offset = Get3(g, seat + SMOOTH_OFFSET);
    out.drawn = Drawn(g, m);
    for (u32 i = 0; i < 8; ++i)
      out.log[i] = g.Read8(layout::SMOOTH_LOG + 8 * 8 + i);  // frame 8 of the log
    for (u32 i = 0; i < game::MACHINE_SIZE; ++i)
    {
      const bool place = (i >= 0x158 && i < 0x15C) || (i >= 0x168 && i < 0x16C) || (i >= 0x178 && i < 0x17C);
      if (!place && host.ram[m - 0x80000000 + i] != before[i])
        out.block_kept = false;
    }
    return out;
  }
};

u16 Upper(float f) { return static_cast<u16>(std::bit_cast<u32>(f) >> 16); }
u16 Half(const std::array<u8, 8>& log, int at) { return static_cast<u16>(log[at] << 8 | log[at + 1]); }
}  // namespace

// A rival on the road keeps its height: of an offset fading out, only the part along the road is drawn (flat,
// banked, a loop's top, a wall); its drawn place is the race's plus that; the log names the frame and the part cut.
void TestASmoothedRivalOnTheRoadKeepsItsHeight()
{
  BEGIN_TEST();
  for (V up : {V{0, 1, 0}, V{0.6f, 0.8f, 0}, V{0, -1, 0}, V{0, 0.6f, -0.8f}})
  {
    Race r;
    const V was{3, 4, -2};
    const Out out = r.Frame(was, up);
    const V faded{0.85f * was.x, 0.85f * was.y, 0.85f * was.z};
    const float cut = Along(faded, up);
    CHECK(Near(Along(out.offset, up), 0.0f));
    CHECK(Near(out.offset, {faded.x - cut * up.x, faded.y - cut * up.y, faded.z - cut * up.z}));
    CHECK(Near(out.drawn, {r.at.x + out.offset.x, r.at.y + out.offset.y, r.at.z + out.offset.z}));
    CHECK(Half(out.log, 0) == 1000 && out.log[2] == RIVAL && out.log[3] == SMOOTH_ADVANCED);
    CHECK(Half(out.log, 4) == Upper(std::fabs(cut)));
    CHECK(out.block_kept);
  }
}

// A frame the time sync held (no step advanced): a frame like any other, the offset fades on; with a correction in it
// (the rival's own place moved since it was drawn) the rival is drawn exactly where it was drawn before (on the road,
// less the height). More than 30 steps, or no frame before, start over.
void TestAHeldFrameKeepsTheOffset()
{
  BEGIN_TEST();
  Race r;
  const V offset{3, 4, -2}, flat{0, 1, 0};
  Out out = r.Frame(offset, flat, AIR, nullptr, nullptr, 0, 0);
  CHECK(Near(out.offset, {0.85f * 3, 0.85f * 4, 0.85f * -2}));
  CHECK(Near(out.drawn, {r.at.x + 0.85f * 3, r.at.y + 0.85f * 4, r.at.z + 0.85f * -2}, 1e-3f));
  CHECK(out.log[3] == SMOOTH_ADVANCED);
  const V moved_from{r.at.x + offset.x, r.at.y + offset.y, r.at.z + offset.z};
  out = r.Frame({0, 0, 0}, flat, AIR, &moved_from, nullptr, 0, 0);
  CHECK(Near(out.offset, offset, 1e-3f) && Near(out.drawn, moved_from, 1e-3f));
  CHECK((out.log[3] & 3) == 3);
  out = r.Frame({0, 0, 0}, flat, 0, &moved_from, nullptr, 0, 0);
  CHECK(Near(out.drawn, {103, 20, 298}, 1e-3f));
  out = r.Frame(offset, flat, AIR, nullptr, nullptr, 0, 31);
  CHECK(Near(out.offset, {0, 0, 0}, 0) && Near(out.drawn, r.at, 0) && (out.log[3] & SMOOTH_ADVANCED) == 0);
  out = r.Frame(offset, flat, AIR, nullptr, nullptr, 0, 30);
  CHECK((out.log[3] & SMOOTH_ADVANCED) != 0);
}

// A players' game keeps no log: the drawing is the same, the log's entry not written.
void TestAPlayersGameKeepsNoSmoothingLog()
{
  BEGIN_TEST();
  Race r;
  const Out with = r.Frame({3, 4, -2}, {0.6f, 0.8f, 0});
  const Out without = r.Frame({3, 4, -2}, {0.6f, 0.8f, 0}, 0, nullptr, nullptr, 0, 1, false);
  CHECK(Near(with.offset, without.offset, 0) && Near(with.drawn, without.drawn, 0));
  CHECK(without.log == (std::array<u8, 8>{}));
}

// What is not a number snaps (an offset, a place drawn from) or cuts nothing (an up vector).
void TestWhatIsNotANumberSnapsOrCutsNothing()
{
  BEGIN_TEST();
  Race r;
  Out out = r.Frame({NaN, 4, -2}, {0, 1, 0}, AIR);
  CHECK(Near(out.offset, {0, 0, 0}, 0) && Near(out.drawn, r.at, 0));
  const V lost{NaN, 26, 298};
  out = r.Frame({0, 0, 0}, {0, 1, 0}, 0, &lost);
  CHECK(Near(out.offset, {0, 0, 0}, 0) && Near(out.drawn, r.at, 0));
  out = r.Frame({3, 4, -2}, {NaN, 1, 0});
  CHECK(Near(out.offset, {0.85f * 3, 0.85f * 4, 0.85f * -2}));
}

// A machine in the air keeps the whole offset; nothing is cut.
void TestARivalInTheAirKeepsTheWholeOffset()
{
  BEGIN_TEST();
  Race r;
  const Out out = r.Frame({3, 4, -2}, {0, 1, 0}, AIR);
  CHECK(Near(out.offset, {0.85f * 3, 0.85f * 4, 0.85f * -2}));
  CHECK(Near(out.drawn.y, 20 + 0.85f * 4, 1e-4f));
  CHECK(Half(out.log, 4) == 0 && Half(out.log, 6) == 0);
}

// A rollback's isolated correction of this rival: it was drawn from (103, 26, 296), the re-run has that step's place
// at (99, 20, 298): the difference (4, 6, -2) is its offset, so it is drawn on from where it was (the image's look),
// less the height on the road: drawn 4 ahead and 2 beside; a correction frame, 6 cut. One larger than 50 units even
// once faded (a restore) is shown as the race has it, the offset before kept; one over 50 whole but under it faded is
// faded from its own frame.
void TestARollbacksCorrectionIsSmoothedAndCut()
{
  BEGIN_TEST();
  Race r;
  const V from{103, 26, 296};
  Out out = r.Frame({0, 0, 0}, {0, 1, 0}, 0, &from);
  CHECK(Near(out.offset, {4, 0, -2}, 1e-4f) && Near(out.drawn, {104, 20, 298}, 1e-4f));
  CHECK(out.log[3] == (SMOOTH_ADVANCED | SMOOTH_CORRECTED) && Half(out.log, 4) == Upper(6.0f));
  CHECK(r.g.Read8(layout::SMOOTH + RIVAL * SMOOTH_ENTRY_SIZE + SMOOTH_CORRECTED_BEFORE) == 1);
  const V far{159, 20, 298};
  out = r.Frame({0, 0, 0}, {0, 1, 0}, 0, &far);
  CHECK(Near(out.offset, {0, 0, 0}, 0) && Near(out.drawn, r.at, 0));
  out = r.Frame({2, 0, 1}, {0, 1, 0}, 0, &far);
  CHECK(Near(out.offset, {2, 0, 1}, 1e-5f) && Near(out.drawn, {102, 20, 301}, 1e-4f));
  const V over{154, 20, 298};  // (55: whole it would snap, faded it is 46.75)
  out = r.Frame({0, 0, 0}, {0, 1, 0}, 0, &over);
  CHECK(Near(out.offset, {55 * 0.85f, 0, 0}, 1e-3f));
}

// Not the image's hold: a rival corrected the frame before too fades its offset on this correction frame, the new
// correction with it (a rival corrected every frame carries a small fading sum, not a held one); an isolated one is
// added whole to the faded offset; a rival whose place after is not known gets no correction, and one no rollback
// moved only fades, whatever the other seats' corrections.
void TestEachRivalFadesWithItsOwnCorrections()
{
  BEGIN_TEST();
  Race r;
  const V from{100, 20, 298};  // (1 ahead of the place after, 99 20 298)
  Out out = r.Frame({10, 0, 0}, {0, 1, 0}, AIR, &from, nullptr, 0, 1, true, 30, true, true);
  CHECK(Near(out.offset, {0.85f * 11, 0, 0}, 1e-4f));
  CHECK(out.log[3] == (SMOOTH_ADVANCED | SMOOTH_CORRECTED));
  out = r.Frame({10, 0, 0}, {0, 1, 0}, AIR, &from);
  CHECK(Near(out.offset, {0.85f * 10 + 1, 0, 0}, 1e-4f));
  out = r.Frame({10, 0, 0}, {0, 1, 0}, AIR, &from, nullptr, 0, 1, true, 30, false);
  CHECK(Near(out.offset, {0.85f * 10, 0, 0}, 1e-4f) && out.log[3] == SMOOTH_ADVANCED);
  out = r.Frame({10, 0, 0}, {0, 1, 0}, AIR);
  CHECK(Near(out.offset, {0.85f * 10, 0, 0}, 1e-4f) && out.log[3] == SMOOTH_ADVANCED);
}

// The tests' bits: 2 leaves the part along the up vector (flag 8), 4 is the shadows' and changes nothing here, 1 is no
// smoothing at all (flag 4: the image's test of the race's own places).
void TestTheSmoothingsTestBits()
{
  BEGIN_TEST();
  Race r;
  Out out = r.Frame({3, 4, -2}, {0, 1, 0}, 0, nullptr, nullptr, 2);
  CHECK(Near(out.offset, {0.85f * 3, 0.85f * 4, 0.85f * -2}));
  CHECK(out.log[3] == (SMOOTH_ADVANCED | SMOOTH_KEEP_UP) && Half(out.log, 4) == Upper(0.85f * 4));
  out = r.Frame({3, 4, -2}, {0, 1, 0}, 0, nullptr, nullptr, 4);
  CHECK(out.log[3] == (SMOOTH_ADVANCED | 16) && Near(out.offset.y, 0, 1e-5f));
  out = r.Frame({3, 4, -2}, {0, 1, 0}, 0, nullptr, nullptr, 1);
  CHECK(out.log[3] == (SMOOTH_ADVANCED | SMOOTH_NONE) && Near(out.offset, {0, 0, 0}, 0) && Near(out.drawn, r.at, 0));
}

// The local racer and the followed one are drawn as the race has them (the own view is the true state): no record of
// theirs is written, and the followed one's history is dropped, so that it starts over once it is a rival again.
void TestTheOwnViewIsNeverSmoothed()
{
  BEGIN_TEST();
  Race r;
  const V from{103, 26, 296};
  const Out out = r.Frame({3, 4, -2}, {0, 1, 0}, 0, &from, nullptr, 0, 1, true, RIVAL);
  const u32 seat = layout::SMOOTH + RIVAL * SMOOTH_ENTRY_SIZE;
  CHECK(Near(out.drawn, r.at, 0));
  CHECK(r.g.Read8(seat + SMOOTH_WRITTEN) == 0 && r.g.Read8(seat + SMOOTH_HISTORY) == 0);
  const u32 local = layout::SMOOTH + LOCAL * SMOOTH_ENTRY_SIZE;
  CHECK(r.g.Read8(local + SMOOTH_WRITTEN) == 0);
  CHECK(r.g.Read32(BLOCKS + LOCAL * game::MACHINE_SIZE + 0x158) == 0x5A5A5A5A);
}

// The next frame's entry puts the race's place back where the drawn one still stands, and leaves a place that
// another moment's memory holds since (a practice's rewind); outside a race nothing is drawn and the next frame starts
// over.
void TestTheRacesPlaceIsPutBack()
{
  BEGIN_TEST();
  Race r;
  const V from{103, 26, 296};
  const u32 m = BLOCKS + RIVAL * game::MACHINE_SIZE;
  r.Frame({0, 0, 0}, {0, 1, 0}, 0, &from);
  CHECK(Near(Drawn(r.g, m), {104, 20, 298}, 1e-4f));
  SmoothRestored back = SmoothRestore(r.g);
  CHECK(back.put_back == 1 && back.left == 0 && Near(Drawn(r.g, m), r.at, 0));
  CHECK(r.g.Read8(layout::SMOOTH + RIVAL * SMOOTH_ENTRY_SIZE + SMOOTH_WRITTEN) == 0);
  back = SmoothRestore(r.g);
  CHECK(back.put_back == 0 && back.left == 0);
  r.Frame({0, 0, 0}, {0, 1, 0}, 0, &from);
  SetF(r.g, m + 0x168, 77.0f);  // (a moment loaded since)
  back = SmoothRestore(r.g);
  CHECK(back.put_back == 0 && back.left == 1 && Near(F(r.g, m + 0x168), 77.0f, 0));
  SmoothDraw(r.g, SmoothFrame{});
  CHECK(r.g.Read32(GLOBALS + SMOOTH_LAST_STEP) == 0x7FFFFFFF);
}
