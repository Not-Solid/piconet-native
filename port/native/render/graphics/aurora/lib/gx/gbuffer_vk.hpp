#pragma once
// The G-buffer's debug view on Vulkan (render1-vk4; gbuffer.hpp is the Dawn one: AURORA_GBUF=1 and its views). One full-screen
// draw over the target that shows the identities (RGBA32Uint) and the motion (RGBA16Float) as colours, by `mode` (gbuffer::view():
// 1 objects, 2 the surface's motion, 3 kinds, 4 the top draw's motion, 5 materials). Single-sampled (the G-buffer has no MSAA).
#include "post_vk.hpp"

namespace aurora::gx::gbuffer_vk {
struct Inputs {
  vkpost::Use target;  // written
  vkpost::Use ids, motion;
};
bool record(const vkpost::Device& d, VkCommandBuffer cb, const Inputs& in, uint32_t mode) noexcept;
void shutdown(const vkpost::Device& d) noexcept;  // (the device idle)
} // namespace aurora::gx::gbuffer_vk
