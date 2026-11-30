#pragma once

#include "types.hpp"

namespace aurora::gfx {
inline constexpr uint64_t UniformBufferSize = 25165824; // 24 MiB (nogxU: the uniforms and the storage FIRST sizes: they grow, frame.hpp StagingLayout)
inline constexpr uint64_t VertexBufferSize = 33554432;  // 32 MiB
inline constexpr uint64_t IndexBufferSize = 8388608;    // 8 MiB
inline constexpr uint64_t StorageBufferSize = 16777216; // 16 MiB

namespace detail {
// (render1-vk17) the frame data's alignments: the Vulkan backend reads the uniforms and the storage as storage buffers at these
struct Limits {
  uint32_t minUniformBufferOffsetAlignment = 256;
  uint32_t minStorageBufferOffsetAlignment = 256;
};
struct Resources {
  Limits limits{};
  AuroraStats stats{};
};

Resources& resources() noexcept;
} // namespace detail
} // namespace aurora::gfx
