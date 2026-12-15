// rng.h: the manager's own draws. One generator (SplitMix64) seeded from the save's seed and what the draw is for, so
// a save plays the same on every machine and a draw never depends on how many were made before it.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <cstdint>

namespace manager
{
class Rng
{
public:
  // a stream of its own for each purpose: the save's seed, then up to four numbers that name the draw
  explicit Rng(uint64_t seed, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0, uint64_t d = 0)
  {
    m_state = seed;
    for (uint64_t v : {a, b, c, d})
      m_state = Mix(m_state ^ (v + 0x9E3779B97F4A7C15ull));
  }
  uint64_t Next()
  {
    m_state += 0x9E3779B97F4A7C15ull;
    return Mix(m_state);
  }
  // 0 to n - 1; 0 when n <= 0
  int Below(int n) { return n <= 0 ? 0 : static_cast<int>(Next() % static_cast<uint64_t>(n)); }
  // lo to hi, both included
  int Between(int lo, int hi) { return lo + Below(hi - lo + 1); }
  bool Percent(int p) { return Below(100) < p; }

private:
  static uint64_t Mix(uint64_t z)
  {
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
  }
  uint64_t m_state;
};

// what a stream is for (Rng's second number)
enum Draw : uint64_t { kDrawRivals = 1, kDrawCalendar, kDrawForm, kDrawStandIn, kDrawWear, kDrawGrowth, kDrawNewcomer };
}  // namespace manager
