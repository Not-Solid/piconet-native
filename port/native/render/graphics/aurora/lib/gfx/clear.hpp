#pragma once

#include <aurora/gfx.hpp>

#include "types.hpp"

#include <array>

#include <aurora/gpu.hpp>

namespace aurora::gfx::clear {
struct DrawData {
  PipelineRef pipeline;
  gpu::Color color;
  float depth = 0.f;
  ClipRect rect{};
  // (render1-vk13) what it clears, as its pipeline's config: the Vulkan backend draws the clear itself (vk.cpp)
  bool clearColor = false, clearAlpha = false, clearDepth = false;
};

constexpr uint32_t ClearPipelineConfigVersion = 6;
struct PipelineConfig {
  uint32_t version = ClearPipelineConfigVersion;
  bool clearColor = true;
  bool clearAlpha = true;
  bool clearDepth = true;
  uint8_t pad = 0;  // (always 0: the config's bytes are its identity; gpu-1 piece 5: the alpha marks' fill word was here)
};
static_assert(std::has_unique_object_representations_v<PipelineConfig>);

} // namespace aurora::gfx::clear
