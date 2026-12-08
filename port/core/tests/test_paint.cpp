// One car's paint (paint.cpp FindCarCopy, PaintCarCopy: the native Garage's stand and its live swap): a copy found
// where it is loaded, painted from its own stock file, and a stock file put back in its place, by the rule the
// race's PaintMachines paints each racer's copy with.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "harness.h"

#include "files.h"
#include "internal.h"

namespace
{
using namespace fzgx;
using Set = std::array<paint::Bytes, 4>;

void Put32(u8* p, u32 v)
{
  p[0] = u8(v >> 24), p[1] = u8(v >> 16), p[2] = u8(v >> 8), p[3] = u8(v);
}

// A set of four texture files as the disc has them: one CMPR slot (format 14) of `blocks` 8-byte blocks; the four
// differ in the paint's blocks (the even ones) and agree elsewhere
Set MakeSet(int blocks, u32 seed)
{
  Set set;
  for (int v = 0; v < 4; ++v)
  {
    paint::Bytes f(0x20 + 8 * blocks, 0);
    Put32(f.data(), 1);          // one texture
    Put32(f.data() + 4, 14);     // CMPR
    Put32(f.data() + 8, 0x20);   // its offset
    f[16] = 1;                   // levels (+12 as 16 bits: 0x0100)
    for (int b = 0; b < blocks; ++b)
    {
      u8* p = f.data() + 0x20 + 8 * b;
      const u32 x = seed * 2654435761u + u32(b) * 40503u + (b % 2 == 0 ? u32(v) * 7919u : 0);
      const u16 c0 = u16(0x8000 | (x & 0x7FFF)), c1 = u16(x >> 17 & 0x7FFF);   // c0 > c1: four colours
      p[0] = u8(c0 >> 8), p[1] = u8(c0), p[2] = u8(c1 >> 8), p[3] = u8(c1);
      Put32(p + 4, x * 31u);
    }
    set[v] = f;
  }
  return set;
}
}  // namespace

// A copy is found where it stands (32-byte aligned, in either set), painted from its own stock file, painted again
// the same way, and given a stock file back; nothing outside it is written.
void TestOneCarsPaint()
{
  BEGIN_TEST();
  const Set main = MakeSet(40, 1), opponent = MakeSet(40, 2);
  CHECK(fzgx::paint::Slots(main[0]).size() == 1);
  std::vector<u8> mem(0x1000, 0xA5);
  const u32 at = 0x240;
  std::copy(opponent[2].begin(), opponent[2].end(), mem.begin() + at);
  const auto found = paint::FindCarCopy(mem.data(), mem.size(), main, opponent);
  CHECK(found && found->at == at && !found->main && found->variant == 2);
  // not 32-byte aligned, or not whole: none
  std::vector<u8> off(0x1000, 0xA5);
  std::copy(opponent[2].begin(), opponent[2].end(), off.begin() + at + 8);
  CHECK(!paint::FindCarCopy(off.data(), off.size(), main, opponent));
  CHECK(!paint::FindCarCopy(mem.data(), at + opponent[2].size() - 1, main, opponent));
  // the main set's file is found as main
  std::vector<u8> m2(0x1000, 0);
  std::copy(main[1].begin(), main[1].end(), m2.begin() + 0x40);
  const auto fm = paint::FindCarCopy(m2.data(), m2.size(), main, opponent);
  CHECK(fm && fm->at == 0x40 && fm->main && fm->variant == 1);

  // painted: the header and the blocks the four files agree on stay; the paint's blocks change; the same colour twice
  // gives the same bytes; another colour others
  const std::vector<u8> before = mem;
  CHECK(paint::PaintCarCopy(mem.data() + at, opponent, 2, paint::Rgb{255, 32, 32}, -1));
  const std::vector<u8> red = mem;
  CHECK(std::equal(red.begin(), red.begin() + at + 0x20, before.begin()));
  CHECK(std::equal(red.begin() + at + opponent[2].size(), red.end(), before.begin() + at + opponent[2].size()));
  int changed = 0, kept = 0;
  for (int b = 0; b < 40; ++b)
  {
    const bool same = std::memcmp(red.data() + at + 0x20 + 8 * b, before.data() + at + 0x20 + 8 * b, 8) == 0;
    (b % 2 == 0 ? changed : kept) += b % 2 == 0 ? !same : same;
  }
  CHECK(changed > 15 && kept == 20);
  CHECK(paint::PaintCarCopy(mem.data() + at, opponent, 2, paint::Rgb{255, 32, 32}, -1) && mem == red);
  CHECK(paint::PaintCarCopy(mem.data() + at, opponent, 2, paint::Rgb{20, 200, 40}, -1) && mem != red);
  // a stock colour in its place: the set's file, whole; and back to the copy's own file, which is found again
  CHECK(paint::PaintCarCopy(mem.data() + at, opponent, 2, std::nullopt, 0));
  CHECK(std::equal(opponent[0].begin(), opponent[0].end(), mem.begin() + at));
  CHECK(paint::PaintCarCopy(mem.data() + at, opponent, 2, std::nullopt, 2) && mem == before);
  // refused: no colour and no stock file, a variant outside the set, a stock file of another size
  CHECK(!paint::PaintCarCopy(mem.data() + at, opponent, 2, std::nullopt, -1));
  CHECK(!paint::PaintCarCopy(mem.data() + at, opponent, 4, paint::Rgb{1, 2, 3}, -1));
  Set odd = opponent;
  odd[3].resize(odd[3].size() - 8);
  CHECK(!paint::PaintCarCopy(mem.data() + at, odd, 2, std::nullopt, 3));
  CHECK(mem == before);
}
