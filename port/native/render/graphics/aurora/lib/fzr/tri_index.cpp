// A draw's triangle indices (fzr9-move1, main's batch 21 ask: fifo::triangle_indices out of the decode units): triangle_indices
// and the prepare_idx_buffer it and the GX path's draws use, moved here unchanged from lib/gx/command_processor.cpp (declared where
// they were: command_processor.hpp / command_processor.cpp). From the primitive and the vertex count alone: no GX state.
#include "../gx/gx.hpp"
#include "../gx/command_processor.hpp"
#include "tri_emit.hpp"

#include <algorithm>
#include <vector>

namespace aurora::gx::fifo {
// A draw's triangle indices from vertex vtxStart on. Written in place (one reserve, then stores): the indices are those of the
// loops this replaced (append per index), the same values in the same order (the hot part of the stream thread's draws).
u16 prepare_idx_buffer(ByteBuffer& buf, GXPrimitive prim, u16 vtxStart, u16 vtxCount) noexcept {
  if (prim == GX_QUADS || prim == GX_TRIANGLES || prim == GX_TRIANGLEFAN || prim == GX_TRIANGLESTRIP) {
    // (render1 step 10 (3b) part 2: fzr/tri_emit.hpp, THE TRIANGLE EMIT every index source shares)
    const u32 count = fzr::tri::emit_count(static_cast<uint8_t>(prim), vtxCount);
    auto* out = reinterpret_cast<u16*>(buf.append_uninit(count * sizeof(u16)));
    fzr::tri::emit(static_cast<uint8_t>(prim), vtxStart, vtxCount, [&](uint32_t i) { *out++ = static_cast<u16>(i); });
    return static_cast<u16>(count);
  }
  if (prim == GX_LINES || prim == GX_LINESTRIP || prim == GX_POINTS) {
    auto* out = reinterpret_cast<u16*>(buf.append_uninit(6 * sizeof(u16)));
    out[0] = 0, out[1] = 1, out[2] = 3, out[3] = 3, out[4] = 2, out[5] = 0;
    return 6;
  }
  // (render1-b5m4, decision 28: never a stop) a primitive the GameCube has no meaning for draws nothing, counted
  invalid_gx_value("primitive type", static_cast<u32>(prim), "nothing");
  return 0;
}

uint32_t triangle_indices(std::vector<uint16_t>& out, uint8_t prim, uint16_t vtxCount) noexcept {
  static ByteBuffer buf;
  buf.clear();
  const u16 n = prepare_idx_buffer(buf, static_cast<GXPrimitive>(prim), 0, vtxCount);
  const auto* p = reinterpret_cast<const u16*>(buf.data());
  out.assign(p, p + n);
  return n;
}
} // namespace aurora::gx::fifo
