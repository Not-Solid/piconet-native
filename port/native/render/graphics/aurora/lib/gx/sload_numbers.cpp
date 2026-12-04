// The scene load's numbers (sload_numbers.hpp; render1-vk22): the matrices and the pass's numbers for a picture.
#include "sload_numbers.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace aurora::gx::sload::numbers {
M34 mul(const M34& a, const M34& b) noexcept {
  M34 r{};
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 4; ++j)
      r[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j];
    r[i * 4 + 3] += a[i * 4 + 3];
  }
  return r;
}
M34 inverse(const M34& m) noexcept {
  const float a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], gg = m[8], h = m[9], i = m[10];
  const float A = e * i - f * h, B = f * gg - d * i, C = d * h - e * gg;
  float det = a * A + b * B + c * C;
  if (std::fabs(det) < 1e-20f)
    return Identity;
  det = 1.f / det;
  M34 r{};
  r[0] = A * det, r[1] = (c * h - b * i) * det, r[2] = (b * f - c * e) * det;
  r[4] = B * det, r[5] = (a * i - c * gg) * det, r[6] = (c * d - a * f) * det;
  r[8] = C * det, r[9] = (b * gg - a * h) * det, r[10] = (a * e - b * d) * det;
  for (int k = 0; k < 3; ++k)
    r[k * 4 + 3] = -(r[k * 4] * m[3] + r[k * 4 + 1] * m[7] + r[k * 4 + 2] * m[11]);
  return r;
}
namespace {
M34 of(const redraw::Matrix& m) noexcept {
  M34 r;
  std::memcpy(r.data(), m.data(), sizeof r);
  return r;
}
} // namespace
void apply(const M34& m, const float p[3], float out[3]) noexcept {
  for (int k = 0; k < 3; ++k)
    out[k] = m[k * 4] * p[0] + m[k * 4 + 1] * p[1] + m[k * 4 + 2] * p[2] + m[k * 4 + 3];
}

float env_float(const char* name, float otherwise) {
  const char* v = std::getenv(name);
  return v != nullptr && v[0] != 0 ? static_cast<float>(std::atof(v)) : otherwise;
}

// The pass's numbers for the picture drawn now (a picture between's: the redraw's corrections: the anchor's machine's for the anchor,
// each machine's for its place, the camera's for the world; its clock and way on by its share of a field)
sload_vk::Params params_of(const Frame& f, const redraw::Picture* pic, u32 betweenMachines, u32 seed) noexcept {
  const Host& h = f.host;
  sload_vk::Params q{};
  q.vp[0] = f.vp[0], q.vp[1] = f.vp[1], q.vp[2] = 1.f / std::max(f.vp[2], 1.f), q.vp[3] = 1.f / std::max(f.vp[3], 1.f);
  q.pxy[0] = 1.f / f.p[0], q.pxy[1] = f.p[1], q.pxy[2] = 1.f / f.p[2], q.pxy[3] = f.p[3];
  q.pz[0] = f.p[4], q.pz[1] = f.p[5], q.pz[2] = f.depth[0], q.pz[3] = 1.f / std::max(f.depth[1], 1e-6f);
  M34 frame, world;
  std::memcpy(frame.data(), h.frame, sizeof frame);
  std::memcpy(world.data(), h.world, sizeof world);
  const auto corr = [&](s32 machine) -> M34 {
    if (pic == nullptr)
      return Identity;
    if (machine >= 0 && static_cast<u32>(machine) < Machines && ((betweenMachines >> machine) & 1u) != 0)
      return of(pic->machine[static_cast<std::size_t>(machine)]);
    return of(pic->camera);
  };
  if (pic != nullptr) {
    frame = mul(corr(h.anchor), frame);
    world = mul(world, inverse(of(pic->camera)));
  }
  const M34 body = inverse(frame);
  std::memcpy(q.body, body.data(), sizeof q.body);
  std::memcpy(q.world, world.data(), sizeof q.world);
  q.anchorAt[0] = frame[3], q.anchorAt[1] = frame[7], q.anchorAt[2] = frame[11];
  q.anchorAt[3] = 1.f / std::max(h.reach, 1.f);
  q.floorAt[1] = h.box[1];  // (render1-vk121: the host's box is its floor alone; the anchor's own draws are the one real thing)
  static const float grain = env_float("AURORA_SLOAD_GRAIN", 0.07f);  // (a test's own over the look's: seconds)
  const float share = pic != nullptr ? pic->fraction : 0.f;
  q.time[0] = h.clock + share * f.rate, q.time[1] = h.sweep, q.time[2] = h.power > 0 ? h.power : 1.f, q.time[3] = grain;
  // (flick-1) a change's picture is never more built than the change allows: the void held (the clock standing at its last value
  // while the race behind is not ready) kept the frame before's step and went past it in the pictures between (the owner's logs:
  // THE LOAD's COVER CHECK FAILURE, past the allowed, clock -0.995 for -1.000)
  if (h.change != 0)
    q.time[0] = std::min(q.time[0], h.allow);
  q.steps[0] = h.violet, q.steps[1] = h.blue, q.steps[2] = h.colour, q.steps[3] = std::clamp(h.dim, 0.f, 1.f);
  q.misc[0] = h.voidLevel, q.misc[1] = std::clamp(h.motion, 0.f, 1.f), q.misc[2] = 0, q.misc[3] = static_cast<float>(seed & 63u);
  // the tones (the void black; the movie's violet as it arrives and its blue's floor), the host's own when it gives any
  constexpr float tones[9] = {0.f, 0.f, 0.f, 0.690f, 0.486f, 0.984f, 0.030f, 0.068f, 0.270f};
  const bool own = std::any_of(std::begin(h.look), std::end(h.look), [](float v) { return v != 0.f; });
  for (int k = 0; k < 3; ++k) {
    q.toneVoid[k] = own ? h.look[k] : tones[k];
    q.toneViolet[k] = own ? h.look[3 + k] : tones[3 + k];
    q.toneBlue[k] = own ? h.look[6 + k] : tones[6 + k];
  }
  q.travel[0] = f.travel[0] + share * f.step[0];
  q.travel[1] = f.travel[1] + share * f.step[1];
  q.travel[2] = 3.f;
  q.travel[3] = (0.55f + 0.45f * std::clamp(h.motion, 0.f, 1.f));
  q.sky[0] = f.extent > 0.f ? std::min(f.extent / std::max(h.reach, 1.f), 1.f) : 1.f;
  return q;
}

// (v5, render1-vk135) THE MACHINE's OWN LOAD's numbers: the world's pass's words with the machine's: its centre for the anchor's
// place (moved by the picture's correction of its own rows), its reach, clock, front and steps; no floor points, no dim, no sky
sload_vk::Params machine_params_of(const Frame& f, const redraw::Picture* pic, u32 betweenMachines, u32 seed) noexcept {
  const Host& h = f.host;
  sload_vk::Params q = params_of(f, pic, betweenMachines, seed);
  M34 corr = Identity;
  const u32 mark = h.machineMark, kind = mark >> 8 & 0xFFu, low = mark & 0xFFu;
  if (pic != nullptr) {
    if (kind == 0 && low >= 1 && low <= Machines && ((betweenMachines >> (low - 1)) & 1u) != 0)
      corr = of(pic->machine[low - 1]);  // (a racer's: its machine's correction)
    else if (kind == 3 && low >= 1 && low <= pic->host.size())
      corr = of(pic->host[low - 1]);  // (the host's own drawing, sub-kind 1 + j: its kind's correction)
    else if (kind == 0)
      corr = of(pic->camera);
  }
  float at[3];
  apply(corr, h.machineAt, at);
  q.anchorAt[0] = at[0], q.anchorAt[1] = at[1], q.anchorAt[2] = at[2];
  q.anchorAt[3] = 1.f / std::max(h.machineReach, 1e-3f);
  constexpr float grain = 0.02f;  // (seconds: the machine's own, its steps being short; app_sceneload.c MC_GRAIN_HALF its half)
  const float share = pic != nullptr ? pic->fraction : 0.f;
  q.time[0] = h.machineClock + share * f.machineRate, q.time[1] = h.machineSweep, q.time[2] = h.machinePower > 0 ? h.machinePower : 1.f;
  q.time[3] = grain;
  q.steps[0] = h.machineSteps[0], q.steps[1] = h.machineSteps[1], q.steps[2] = h.machineSteps[2], q.steps[3] = 0.f;
  q.misc[0] = 0.f, q.misc[1] = 0.f;
  q.travel[3] = 0.f;  // (no void floor points: what is behind the machine is the world itself)
  q.sky[0] = 1.f;
  if (kind != 0)  // (a VIEW mark's machine: its grain in its view's own place; the world's matrix is the race's)
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 4; ++c)
        q.world[r][c] = Identity[static_cast<std::size_t>(r * 4 + c)];
  return q;
}

} // namespace aurora::gx::sload::numbers
