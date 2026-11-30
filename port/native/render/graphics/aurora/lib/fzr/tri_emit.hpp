#pragma once
// THE TRIANGLE EMIT (render1 step 10 (3b) part 2, a dedupe of the index sources' own loops; lane A item 3: the winding flag): a GX draw's triangle-list indices, the hardware's meaning of the
// primitive as the GX path's prepare_idx_buffer made them (the same values in the same order: the same triangles and the same
// provoking order), from vertex `start` on. Lines and points have none (their quads are their caller's). Header only, no state: the GX path's tri_index.cpp, the immediate route, the packets' route and geom's
// cached lists all call it. `put(index)` takes each index in order; the count put is returned.
#include <algorithm>
#include <cstdint>

namespace aurora::fzr::tri {
inline constexpr uint8_t kQuads = 0x80, kTriangles = 0x90, kStrip = 0x98, kFan = 0xA0;  // (GXPrimitive)
// the count emit() puts for `prim` over `count` vertices (0: lines, points, an unknown primitive)
inline constexpr uint32_t emit_count(uint8_t prim, uint32_t count) noexcept {
  if (prim == kQuads)
    return (count + 3u) / 4u * 6u;  // (a last part-quad is still six indices, as the GX path's)
  if (prim == kTriangles)
    return count - count % 3u;  // (as the hardware and Dolphin's AddList: only whole triangles)
  if (prim == kStrip || prim == kFan) {
    const uint32_t head = std::min<uint32_t>(count, 3u);
    return head + 3u * (count - head);
  }
  return 0;
}
// (step 10 lane A item 3, A2: CULL OUT OF THE PIPELINE) `reversed`: each triangle turned (a, c, b: the provoking vertex a kept),
// so a draw the game culls FRONT is drawn by its form's BACK pipeline (form_key.hpp canon; form_key::reversed says which draws)
template <class Put>
inline uint32_t emit(uint8_t prim, uint32_t start, uint32_t count, Put&& put, bool reversed = false) noexcept {
  uint32_t n = 0;
  const auto tri = [&](uint32_t a, uint32_t b, uint32_t c) {
    put(start + a);
    put(start + (reversed ? c : b));
    put(start + (reversed ? b : c));
    n += 3;
  };
  if (prim == kQuads) {
    for (uint32_t v = 0; v < count; v += 4)
      tri(v, v + 1, v + 2), tri(v + 2, v + 3, v);
  } else if (prim == kTriangles) {
    for (uint32_t v = 0; v + 3 <= count; v += 3)
      tri(v, v + 1, v + 2);
  } else if (prim == kStrip || prim == kFan) {
    if (count < 3) {  // (a part triangle: its corners as they are, nothing drawn)
      for (uint32_t v = 0; v < count; ++v)
        put(start + v), ++n;
      return n;
    }
    tri(0, 1, 2);
    for (uint32_t v = 3; v < count; ++v) {
      if (prim == kFan)
        tri(0, v - 1, v);
      else if ((v & 1u) == 0)
        tri(v - 2, v - 1, v);
      else
        tri(v - 1, v - 2, v);
    }
  }
  return n;
}
}  // namespace aurora::fzr::tri
