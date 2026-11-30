#pragma once

#include "types.hpp"

namespace aurora::gfx {

// A texture group by what it binds (its entries' views and samplers): its id, the same for the same entries; the group is kept
// (its handles held, so no identity it names is reused) and told to the Vulkan backend once (vk::tex::group)
BindGroupRef bind_group_ref(const gpu::BindGroupDescriptor& descriptor);
// A group made before marked used this frame (as bind_group_ref does on a hit); false: it is gone (expired), make it again
bool touch_bind_group(BindGroupRef id) noexcept;
uint64_t bind_groups_made() noexcept;  // (bind groups made so far: the cache's misses)
gpu::Sampler sampler_ref(const gpu::SamplerDescriptor& descriptor);

namespace detail {
void clear_bind_group_cache();
void expire_cached_bind_groups();
void shutdown_resource_cache();
} // namespace detail

} // namespace aurora::gfx
