// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// aurora_overlay.h: the colour filter of the whole window (its matrix, given to lib/gx/overlay_vk's filter pass, which the frame
// tail runs). (render1-vk35: where the last present laid the picture, aurora_present_picture_in_window, had no caller: deleted.)
// (render1-vk25: the host's overlay, its mailbox
// of frames and textures and their drawing, had no caller since the host draws its own: deleted.)

#include "aurora_overlay.h"

#include "gxruntime/aurora_present.h"

#include "gx/overlay_source.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
// ---- the colour filter: AURORA_COLOURBLIND=deuteranopia|protanopia|tritanopia ------------------------------------------
// The whole window in a last pass. It corrects, not simulates: what the deficiency loses is moved to what it keeps (Fidaner's
// daltonization, on Machado, Oliveira and Fernandes 2009's matrices at severity 1, in linear light).
struct Mat3 {
  float m[3][3];
};
Mat3 mul(const Mat3& a, const Mat3& b) {
  Mat3 r{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      for (int k = 0; k < 3; ++k)
        r.m[i][j] += a.m[i][k] * b.m[k][j];
  return r;
}
constexpr Mat3 PROTAN = {{{0.152286f, 1.052583f, -0.204868f}, {0.114503f, 0.786281f, 0.099216f}, {-0.003882f, -0.048116f, 1.051998f}}};
constexpr Mat3 DEUTAN = {{{0.367322f, 0.860646f, -0.227968f}, {0.280085f, 0.672501f, 0.047413f}, {-0.011820f, 0.042940f, 0.968881f}}};
constexpr Mat3 TRITAN = {{{1.255528f, -0.076749f, -0.178779f}, {-0.078411f, 0.930809f, 0.147602f}, {0.004733f, 0.691367f, 0.303900f}}};
// What was lost in red moves to green and blue; what was lost in blue, to red and green.
constexpr Mat3 SHIFT_RED = {{{0, 0, 0}, {0.7f, 1, 0}, {0.7f, 0, 1}}};
constexpr Mat3 SHIFT_BLUE = {{{1, 0, 0.7f}, {0, 1, 0.7f}, {0, 0, 0}}};

// corrected = rgb + shift * (rgb - simulated)
Mat3 correction(const Mat3& simulated, const Mat3& shift) {
  Mat3 lost{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      lost.m[i][j] = (i == j ? 1.0f : 0.0f) - simulated.m[i][j];
  Mat3 r = mul(shift, lost);
  for (int i = 0; i < 3; ++i)
    r.m[i][i] += 1;
  return r;
}

int s_filter_kind = 0;  // 0 off, 1 deuteranopia, 2 protanopia, 3 tritanopia (Aurora's thread's: the start, then the settings)
constexpr const char* FILTER_NAMES[] = {"off", "deuteranopia", "protanopia", "tritanopia"};

// the kind's matrix (3 rows of 4, w unused) to overlay_vk, whose filter pass the frame tail runs while one is set
void set_filter_kind(int kind) {
  s_filter_kind = kind;
  const Mat3 m = kind == 1 ? correction(DEUTAN, SHIFT_RED) : kind == 2 ? correction(PROTAN, SHIFT_RED)
               : kind == 3 ? correction(TRITAN, SHIFT_BLUE) : Mat3{};
  float rows[12] = {};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      rows[i * 4 + j] = m.m[i][j];
  aurora::gx::overlay_vk::set_filter(kind != 0 ? rows : nullptr);
}
}  // namespace

void aurora_overlay_start() {
  const char* v = std::getenv("AURORA_COLOURBLIND");
  if (v == nullptr || v[0] == 0 || std::strcmp(v, "off") == 0) {
    set_filter_kind(0);
    return;
  }
  for (int k = 1; k < 4; ++k)
    if (std::strcmp(v, FILTER_NAMES[k]) == 0) {
      set_filter_kind(k);
      std::fprintf(stderr, "[aurora-present] colour filter: %s\n", v);
      return;
    }
  set_filter_kind(0);
  std::fprintf(stderr, "[aurora-present] AURORA_COLOURBLIND=%s is none of deuteranopia, protanopia, tritanopia, off: off\n", v);
}

void aurora_overlay_colour_filter(int kind) {
  if (kind < 0 || kind >= 4 || kind == s_filter_kind)
    return;
  set_filter_kind(kind);
  std::fprintf(stderr, "[aurora-present] colour filter now %s\n", FILTER_NAMES[kind]);
}

