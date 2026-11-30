#pragma once
// The colour filter on Vulkan, its Vulkan-free side (render1-vk4; render1-vk25: the host's overlay drawing is gone, the filter
// stays): what backends/aurora/aurora_overlay.cpp gives the backend without Vulkan's headers. overlay_vk.hpp runs it.
namespace aurora::gx::overlay_vk {
// The colour filter's matrix (3 rows of 4, w unused; aurora_overlay.cpp's kind and its daltonization), any thread; null: off.
// The output chain runs it with overlay_vk::filter (overlay_vk.hpp) when filter_on()
void set_filter(const float* rows) noexcept;
} // namespace aurora::gx::overlay_vk
