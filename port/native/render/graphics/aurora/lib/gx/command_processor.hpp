#pragma once

#include <vector>

#include <cstdint>

namespace aurora::gx::fifo {
// A GX draw's triangle indices as the GX path makes them (0-based; QUADS, TRIANGLES, fans and strips), their count (fzr parts)
// (render1-vk111: the decode's leftovers, process / clear_draw_cache / stream_sum_rows / stream_process_sum with no definition and
// layer_stats answering zeros, are gone)
uint32_t triangle_indices(std::vector<uint16_t>& out, uint8_t prim, uint16_t vtxCount) noexcept;
} // namespace aurora::gx::fifo
