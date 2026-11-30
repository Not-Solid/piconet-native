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
  bool marked = false;  // (the alpha marks' fill, PipelineConfig::marked: color.a is its alpha, the shader's)
  // (render1-vk13) what it clears, as its pipeline's config: the Vulkan backend draws the clear itself (vk.cpp)
  bool clearColor = false, clearAlpha = false, clearDepth = false;
};

constexpr uint32_t ClearPipelineConfigVersion = 5;
struct PipelineConfig {
  uint32_t version = ClearPipelineConfigVersion;
  bool clearColor = true;
  bool clearAlpha = true;
  bool clearDepth = true;
  // The alpha marks' fill (gx/pipeline.hpp alpha_mark; clearAlpha alone with it): the alpha written only into the samples
  // whose stencil is marked (not 0), with the blender off (clear.cpp create_pipeline), and their marks cleared. 0: a clear
  // as ever (the byte was padding, always 0).
  uint8_t marked = 0;
};
static_assert(std::has_unique_object_representations_v<PipelineConfig>);

} // namespace aurora::gfx::clear
