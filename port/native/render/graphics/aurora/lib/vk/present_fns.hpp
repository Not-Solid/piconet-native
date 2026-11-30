#pragma once
// render1-vk3: the Vulkan entry points the present part and its output pass call (present.cpp, output.cpp) that render1-vk2's
// table (lib/vk/core_types.inl, in aurora::vk) does not hold: the surface's, the swap chain's and a few of the output pass's,
// fetched through that loader once (make_surface: the instance's; start: the device's).
#include "device.hpp"

namespace aurora::vk::swapchain {
#define VKP_INSTANCE_FNS(X) \
  X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
  X(vkGetPhysicalDeviceSurfacePresentModesKHR) X(vkGetPhysicalDeviceSurfaceCapabilities2KHR) \
  X(vkGetPhysicalDeviceFormatProperties)
#define VKP_DEVICE_FNS(X) \
  X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) \
  X(vkSetHdrMetadataEXT) X(vkWaitForPresentKHR) \
  X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdBlitImage) \
  X(vkCmdClearAttachments) X(vkDestroyFence)
struct Fns {
#define VKP_DECL(n) PFN_##n n = nullptr;
  VKP_INSTANCE_FNS(VKP_DECL)
  VKP_DEVICE_FNS(VKP_DECL)
#undef VKP_DECL
};
const Fns& fns() noexcept;  // (present.cpp: filled at start)
} // namespace aurora::vk::swapchain
