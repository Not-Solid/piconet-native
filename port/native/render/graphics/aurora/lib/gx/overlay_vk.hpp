#pragma once
// The colour filter of the whole window on Vulkan (render1-vk4; render1-vk25: the host's overlay drawing that stood beside it had no
// caller and is deleted): the window's picture through a 3x3 matrix in linear light, a picture into the surface (a full-screen
// draw), on render1-vk2's device (lib/vk/device.hpp). The matrix comes from aurora_overlay.cpp (overlay_source.hpp set_filter).
#include "overlay_source.hpp"
#include "post_vk.hpp"

namespace aurora::gx::overlay_vk {
// The colour filter: `source` (the window's picture, the surface's format and size) through `rows` (3 rows of 4, w unused) into
// `target` (whole, in COLOR_ATTACHMENT_OPTIMAL)
bool colour_filter(const vkpost::Device& d, VkCommandBuffer cb, const vkpost::Use& source, const vkpost::Use& target,
                   const float rows[12]) noexcept;
// THE COLOUR FILTER'S ONE CALL for the output chain (render1-vk3's): whether it is on (the host's set_filter), and the filter of
// the window's picture `source` into `target` with the host's matrix (false: off, nothing recorded)
bool filter_on() noexcept;
bool filter(const vkpost::Device& d, VkCommandBuffer cb, const vkpost::Use& source, const vkpost::Use& target) noexcept;
void shutdown(const vkpost::Device& d) noexcept;  // (the device idle)
} // namespace aurora::gx::overlay_vk
