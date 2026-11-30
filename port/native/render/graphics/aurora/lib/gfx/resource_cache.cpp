#include "../vk/textures.hpp"
#include "resource_cache.hpp"

#include "frame.hpp"
#include "hash.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>

#include <absl/container/flat_hash_map.h>

namespace aurora {
template <>
inline HashType xxh3_hash(const gpu::BindGroupDescriptor& input, HashType seed) {
  HashType h = xxh3_hash(static_cast<uint64_t>(input.entryCount), seed);
  for (size_t i = 0; i < input.entryCount; ++i) {
    const auto& e = input.entries[i];
    const uint64_t w[3] = {e.binding, reinterpret_cast<uintptr_t>(e.textureView.Get()), reinterpret_cast<uintptr_t>(e.sampler.Get())};
    h = xxh3_hash(w, h);
  }
  return h;
}

template <>
inline HashType xxh3_hash(const gpu::SamplerDescriptor& input, HashType seed) {
  constexpr auto offset = offsetof(gpu::SamplerDescriptor, addressModeU);
  return xxh3_hash_s(reinterpret_cast<const u8*>(&input) + offset, sizeof(gpu::SamplerDescriptor) - offset - 2, seed);
}
} // namespace aurora

namespace aurora::gfx {
namespace {

constexpr Module Log{"aurora::gfx"};

struct CachedBindGroup {
  gpu::BindGroup bindGroup;
  uint32_t lastUsedFrame = 0;
};

constexpr uint32_t BindGroupCacheRetainFrames = 32;
constexpr uint32_t BindGroupCacheSweepPeriod = 16;

absl::flat_hash_map<BindGroupRef, CachedBindGroup> g_cachedBindGroups;
absl::flat_hash_map<SamplerRef, gpu::Sampler> g_cachedSamplers;
std::atomic<uint64_t> g_bindGroupsMade{0};
std::mutex g_bindGroupCacheMutex;
std::mutex g_samplerCacheMutex;

} // namespace

namespace detail {

void clear_bind_group_cache() {
  std::lock_guard lock{g_bindGroupCacheMutex};
  g_cachedBindGroups.clear();
}

void expire_cached_bind_groups() {
  std::lock_guard lock{g_bindGroupCacheMutex};
  const auto frameIndex = current_frame();
  if (g_cachedBindGroups.empty() || frameIndex == UINT32_MAX || frameIndex % BindGroupCacheSweepPeriod != 0) {
    return;
  }

  for (auto it = g_cachedBindGroups.begin(); it != g_cachedBindGroups.end();) {
    if (frameIndex - it->second.lastUsedFrame > BindGroupCacheRetainFrames) {
      g_cachedBindGroups.erase(it++);
    } else {
      ++it;
    }
  }
}

void shutdown_resource_cache() {
  clear_bind_group_cache();
  std::lock_guard lock{g_samplerCacheMutex};
  g_cachedSamplers.clear();
}

} // namespace detail

BindGroupRef bind_group_ref(const gpu::BindGroupDescriptor& descriptor) {
  const auto id = xxh3_hash(descriptor);
  std::lock_guard lock{g_bindGroupCacheMutex};
  const auto it = g_cachedBindGroups.find(id);
  if (it == g_cachedBindGroups.end()) {
    g_bindGroupsMade.fetch_add(1, std::memory_order_relaxed);
    auto bindGroup = gpu::make_bind_group(descriptor);
    vk::tex::group(id, descriptor);  // (what it binds, for the Vulkan backend's draws)
    g_cachedBindGroups.emplace(id, CachedBindGroup{
                                       .bindGroup = std::move(bindGroup),
                                       .lastUsedFrame = current_frame(),
                                   });
  } else {
    it->second.lastUsedFrame = current_frame();
  }
  return id;
}

uint64_t bind_groups_made() noexcept { return g_bindGroupsMade.load(std::memory_order_relaxed); }

bool touch_bind_group(BindGroupRef id) noexcept {
  std::lock_guard lock{g_bindGroupCacheMutex};
  const auto it = g_cachedBindGroups.find(id);
  if (it == g_cachedBindGroups.end())
    return false;
  it->second.lastUsedFrame = current_frame();
  return true;
}

gpu::Sampler sampler_ref(const gpu::SamplerDescriptor& descriptor) {
  const auto id = xxh3_hash(descriptor);
  std::lock_guard lock{g_samplerCacheMutex};
  auto it = g_cachedSamplers.find(id);
  if (it == g_cachedSamplers.end()) {
    it = g_cachedSamplers.try_emplace(id, gpu::make_sampler(descriptor)).first;
    vk::tex::sampler(it->second.Get(), descriptor);  // (its VkSampler)
  }
  return it->second;
}

} // namespace aurora::gfx
