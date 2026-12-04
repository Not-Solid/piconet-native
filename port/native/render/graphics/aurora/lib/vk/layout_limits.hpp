#pragma once
// (intel-1) EVERY LAYOUT AGAINST THE DEVICE's DESCRIPTOR LIMITS. Installed by make_device (vk_core.inl VK_DEVICE_MADE, defined in
// device.cpp) before any layout is made: vkCreateDescriptorSetLayout, vkCreatePipelineLayout and vkCreateDescriptorPool (the
// pointers of device.hpp) go through a check that keeps each set layout's bindings and judges each pipeline layout the way the
// specification's limits do: per shader stage and over the whole layout, the sets WITHOUT the update-after-bind flag against the
// plain limits (VkPhysicalDeviceLimits) and ALL sets against the update-after-bind ones (descriptor indexing); a push set against
// maxPushDescriptors; the sets bound against maxBoundDescriptorSets, the push constants against maxPushConstantsSize; the
// update-after-bind pools' descriptors against maxUpdateAfterBindDescriptorsInAllPools. A layout over a limit is made as before
// (the driver decides) and said once: `[vk-limits] OVER THE LIMIT: ...` (a player's log names the layout and the limit).
// AURORA_TEST_LIMITS=intel (a test; renderer switches have no SWITCHES.md row): the probed device's descriptor limits are replaced,
// before the requirements' list and the check read them, by the Windows Intel UHD driver's (vulkan.gpuinfo.org reports 30486 and
// 38533: plain 200 sampled images and resources a stage, update-after-bind 1,048,576), and every pipeline layout is said with its
// counts (`[vk-limits] pipeline layout N: ...`): a run on any GPU judges the game's layouts as that driver would.
#include "device.hpp"

#include <cstdint>

namespace aurora::vk::limits {
// (make_device's probe) AURORA_TEST_LIMITS: the limits replaced in place (one line says it); false: left as they are
bool simulate(VkPhysicalDeviceLimits& plain, VkPhysicalDeviceDescriptorIndexingProperties& uab, uint32_t& pushDescriptors) noexcept;
// (make_device, before any layout) the check installed over the device's entry points, against these limits
void watch(const VkPhysicalDeviceLimits& plain, const VkPhysicalDeviceDescriptorIndexingProperties& uab, uint32_t pushDescriptors) noexcept;
}  // namespace aurora::vk::limits
