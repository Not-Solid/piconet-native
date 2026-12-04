#pragma once
// (render1-vk96, hotfix-071c, intel-1) WHAT THE RENDERER REQUIRES OF THE GPU AND ITS DRIVER: THE ONE LIST, as a function of plain
// facts (no Vulkan type) so it is tested with made-up devices (tests/vk_gpu_choice). vk_core.inl first_unmet fills the facts from
// the probed device; a device without one of them is not made, and the first missing one is named (the start's message to the
// player, in these words). What is used only where the device has it (non-uniform indexing, the dynamic states 2, BC, anisotropy,
// the present extensions) is not here.
// Included by vk_core.inl's two users before their namespaces (lib/vk/device.cpp, tests/vk_bench/vk_device.inl) and by table.hpp.
//
// THE TEXTURE TABLE AND THE LIMITS (intel-1): the table (table.hpp, kTableSlots sampled images in one binding) is in a set made
// UPDATE-AFTER-BIND (its set layout's UPDATE_AFTER_BIND_POOL, its binding's UPDATE_AFTER_BIND, its pool's): such a set's
// descriptors count against the update-after-bind limits ONLY (Vulkan 1.2 descriptor indexing), while every set without the flag
// counts against the plain limits AND the update-after-bind ones. Intel's Windows driver gives a stage 200 sampled images plain and
// 1,048,576 after bind: the table asks the second. The plain limits are left to what the sets without the flag take (each <= 16 a
// set, sets.cpp read_binding; the walk in handbook/gfx.md "The texture table and the device's limits"): within Vulkan's guaranteed
// minimums but for the 5 storage buffers a stage of the engine's head, and judged at every layout's making by layout_limits.cpp.
#include <cstddef>
#include <cstdint>

namespace aurora::vk::req {
constexpr uint32_t kTableSlots = 8192;  // (table.hpp kSlots)
// the sampled images a stage and a set must take: the table and the head's other maps
constexpr uint32_t kSampledImagesNeeded = kTableSlots + 16;
// every resource a stage of a table's layout takes, all kinds together: the table and at most 16 other descriptors in each of the
// 4 sets (sets.cpp read_binding: b + count <= kMost) (amd-072)
constexpr uint32_t kStageResourcesNeeded = kTableSlots + 4 * 16;

struct DeviceFacts {
  bool api13 = false;                // Vulkan 1.3
  bool libraries = false;            // graphics pipeline libraries, or a safe level that makes every pipeline whole (amd-3)
  bool dynamicRendering = false, synchronization2 = false, demote = false;  // (Vulkan 1.3 features)
  bool presents = false;             // VK_KHR_swapchain (true with no window)
  bool arrayDynamicIndexing = false; // shaderSampledImageArrayDynamicIndexing
  bool sampledImageUpdateAfterBind = false;  // descriptorBindingSampledImageUpdateAfterBind (Vulkan 1.2)
  uint32_t uabStageSampledImages = 0;  // maxPerStageDescriptorUpdateAfterBindSampledImages
  uint32_t uabSetSampledImages = 0;    // maxDescriptorSetUpdateAfterBindSampledImages
  uint32_t uabStageResources = 0;      // maxPerStageUpdateAfterBindResources
  bool multiDrawIndirect = false, drawIndirectFirstInstance = false;
  bool blendPerDraw = false;         // VK_EXT_extended_dynamic_state3 colorBlendEnable, colorBlendEquation, colorWriteMask
  bool vertexInputPerDraw = false;   // VK_EXT_vertex_input_dynamic_state
};

// the first requirement `f` lacks, in the player's message's words; nullptr: it meets them all (`count`: the list's length)
inline const char* first_unmet(const DeviceFacts& f, std::size_t* count = nullptr) noexcept {
  const struct {
    const char* what;
    bool met;
  } needs[] = {
      {"Vulkan 1.3", f.api13},
      {"graphics pipeline libraries (VK_EXT_graphics_pipeline_library)", f.libraries},
      {"dynamic rendering (Vulkan 1.3 dynamicRendering)", f.dynamicRendering},
      {"synchronization2 (Vulkan 1.3)", f.synchronization2},
      {"shaderDemoteToHelperInvocation (Vulkan 1.3)", f.demote},
      {"presenting to a window (VK_KHR_swapchain)", f.presents},
      // the texture table (table.hpp): one array of kTableSlots sampled images, indexed in the shaders, in an update-after-bind set
      {"indexing arrays of textures in shaders (shaderSampledImageArrayDynamicIndexing)", f.arrayDynamicIndexing},
      {"a texture table in an update-after-bind set (descriptorBindingSampledImageUpdateAfterBind)", f.sampledImageUpdateAfterBind},
      {"8,208 textures a shader stage (maxPerStageDescriptorUpdateAfterBindSampledImages)", f.uabStageSampledImages >= kSampledImagesNeeded},
      {"8,208 textures a descriptor set (maxDescriptorSetUpdateAfterBindSampledImages)", f.uabSetSampledImages >= kSampledImagesNeeded},
      // (amd-072) and every resource a stage of a table's layout takes, all kinds together (the table's set counts here only)
      {"8,256 resources a shader stage (maxPerStageUpdateAfterBindResources)", f.uabStageResources >= kStageResourcesNeeded},
      // a group's lists as one indirect draw (vk.cpp emit), each list's record found by its first instance (gl_InstanceIndex)
      {"multi-draw indirect (multiDrawIndirect)", f.multiDrawIndirect},
      {"indirect draws with a first instance (drawIndirectFirstInstance)", f.drawIndirectFirstInstance},
      // (amd-0731) the states every draw sets as data, called with no fallback (vk.cpp emit / draw_clear, pipelines.cpp
      // set_draw_state / set_vertex_input): without them those calls were null calls, a crash at the first draw
      {"the blend set per draw (VK_EXT_extended_dynamic_state3 colorBlendEnable, colorBlendEquation, colorWriteMask)", f.blendPerDraw},
      {"the vertex input set per draw (VK_EXT_vertex_input_dynamic_state)", f.vertexInputPerDraw},
  };
  if (count != nullptr)
    *count = sizeof needs / sizeof needs[0];
  for (const auto& need : needs)
    if (!need.met)
      return need.what;
  return nullptr;
}
}  // namespace aurora::vk::req
