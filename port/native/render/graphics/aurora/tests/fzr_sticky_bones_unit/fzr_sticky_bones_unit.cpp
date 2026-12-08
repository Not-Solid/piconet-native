// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// fzr_sticky_bones_unit (worm-1): THE STICKY SLOTS (lib/fzr/sticky_bones.hpp) on made-up tables: no game, no device. A stitched
// model's matrix slots as the game's uploads leave them: the model's table, then mesh after mesh its own table and its stitched
// pair's, an entry 0xFF loading nothing. The case the renderer got wrong before worm-1: a mesh whose table leaves a slot out draws
// that slot with the bone the mesh BEFORE it loaded (not the model's table's), and a pair's 0xFF keeps its own mesh's bone.
// Exit 0: every check held.
//   g++ -std=c++17 -O1 -I lib tests/fzr_sticky_bones_unit/fzr_sticky_bones_unit.cpp -o fzr_sticky_bones_unit && ./fzr_sticky_bones_unit
#include "fzr/sticky_bones.hpp"

#include <cstdio>
#include <cstring>

using aurora::fzr::geom::sticky_bones;
namespace {
int g_fail = 0;
void check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  g_fail += ok ? 0 : 1;
}
constexpr uint8_t N = 0xFF;
}  // namespace

int main() {
  const uint8_t model[8] = {30, 31, 32, 33, 34, 35, 36, 37};
  uint8_t held[8];
  std::memset(held, N, 8);
  sticky_bones(held, model);
  check(std::memcmp(held, model, 8) == 0, "the model's table loads every slot it names");

  const uint8_t meshA[8] = {21, 20, 19, N, N, N, N, N};
  sticky_bones(held, meshA);
  const uint8_t afterA[8] = {21, 20, 19, 33, 34, 35, 36, 37};
  check(std::memcmp(held, afterA, 8) == 0, "a mesh's table: its entries loaded, its 0xFF slots keep the model's");

  const uint8_t meshB[8] = {N, N, N, 15, 16, 17, 18, N};
  sticky_bones(held, meshB);
  check(held[2] == 19, "the next mesh's 0xFF slot 3 holds the bone the mesh before loaded (19), not the model's (32)");
  check(held[3] == 15 && held[6] == 18 && held[7] == 37, "its own entries loaded, the rest kept");

  uint8_t own[8];
  std::memcpy(own, held, 8);
  const uint8_t pair[8] = {N, 5, N, N, N, N, N, N};
  sticky_bones(held, pair);
  check(held[1] == 5 && held[0] == own[0] && held[3] == own[3], "a stitched pair's 0xFF keeps its own mesh's bone");

  uint8_t none[8];
  std::memset(none, N, 8);
  const uint8_t loose[8] = {N, 2, N, N, N, N, N, N};
  sticky_bones(none, loose);
  check(none[0] == N && none[1] == 2, "a slot no table loaded stays without a bone (0xFF: THE HELD CHECK counts a list naming it)");

  std::printf("%s\n", g_fail ? "FAIL" : "PASS");
  return g_fail ? 1 : 0;
}
