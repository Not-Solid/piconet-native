#pragma once

#include "frame_packet.hpp"

namespace aurora::gfx {

// What a recorded GX draw command is (recording.cpp): the Vulkan backend draws the EFB clears (vk.cpp draw_clear)
constexpr detail::DrawEncoder gx_draw_encoder() noexcept { return detail::DrawEncoder::Gx; }
constexpr detail::DrawEncoder clear_draw_encoder() noexcept { return detail::DrawEncoder::Clear; }

namespace detail {
// AURORA_TEST_PACKET_SUMS=<file> (a test, off by default): each true frame's recorded data hashed apart (vertices, indices, uniforms,
// storage, texture uploads, the draws' own words), a line a frame, so two runs can be compared part by part
void test_packet_sums(const FramePacket& frame, uint64_t ended);
}

} // namespace aurora::gfx
