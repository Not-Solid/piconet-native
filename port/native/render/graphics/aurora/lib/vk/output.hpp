#pragma once
// render1-vk3: THE OUTPUT PASS on Vulkan (AURORA_BACKEND=vk): the picture to present put on the swap chain's image. What aurora.cpp's
// present blit and webgpu/hdr.cpp's target / final_pass do on Dawn:
//   SDR: the picture (its values sRGB-encoded, as an 8-bit surface holds them) drawn straight into the swap chain's image;
//   HDR10: drawn into a float picture of the swap chain's size first (as hdr::target), then THE PQ ENCODE PASS into the 10-bit
//   swap chain: below the paper white exactly the SDR picture at that brightness, above it up to the display's peak on a curve
//   with no corner (by the brightest channel, so colour holds), Rec. 709 primaries to Rec. 2020 (BT.2087), the nits over 10000
//   into ST.2084. Everything drawn over the picture (the UI, render1-vk4's) goes into the target between draw_picture and finish.
// The shaders are GLSL, compiled once at start (vk::spirv_of: glslang from its source on disk). Command recording and submits are
// the caller's (render1-vk2's); this part records into the frame's command buffer.
#include "present.hpp"

#include <initializer_list>

namespace aurora::vk::output {
// After swapchain::start (its device): the shaders compiled; the pipelines made for each target format when first met
bool start();

struct Target {
  VkImage image = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkExtent2D extent{};
};
// This frame's target, in COLOR_ATTACHMENT_OPTIMAL after the barrier recorded here: the swap chain's image (SDR), the float
// picture (HDR10). Its old contents are not kept.
// (render1-vk79, D5) `also`: one more image's barrier recorded in the same call (the tail's picture)
Target begin(VkCommandBuffer cmd, const swapchain::Frame& frame, const VkImageMemoryBarrier2* also = nullptr);
// The present blit: `src` (in SHADER_READ_ONLY_OPTIMAL) stretched into `rect` of the target, the rest black; `linear` filtering
// (else nearest). One rendering pass (begun and ended here).
void draw_picture(VkCommandBuffer cmd, const Target& target, VkImageView src, VkRect2D rect, bool linear);
// The target black, no picture on it (the frame tail before the backend's first finished picture: the window's present goes on)
void clear(VkCommandBuffer cmd, const Target& target);
// The frame's end: HDR10 the PQ encode pass (the target into the swap chain's image, paper white and peak in nits); SDR nothing
// more. The swap chain's image is left in PRESENT_SRC_KHR.
// (render1-vk79) `direct` (HDR10 only): the PQ pass reads that view (in SHADER_READ_ONLY_OPTIMAL, the swap chain's size: the
// picture itself, nothing drawn over it) instead of the float picture; begin was not called this frame
// (render1-vk79, D5) `before` / `after`: one more image's barrier each, recorded in the same call as the PQ pass's barrier (HDR10)
// and as the swap chain image's change to PRESENT_SRC_KHR
void finish(VkCommandBuffer cmd, const swapchain::Frame& frame, float paperNits, float peakNits, VkImageView direct = VK_NULL_HANDLE,
            const VkImageMemoryBarrier2* before = nullptr, const VkImageMemoryBarrier2* after = nullptr);
// The device's work done first (the caller's)
void stop();

// One image layout change with its stages and accesses (vk::barrier's finer form)
void barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 srcStage,
             VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess);
// (render1-vk79, D5) the same change as a barrier to record with others; barriers: up to 4 in one call (the null ones left out)
VkImageMemoryBarrier2 image_barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 srcStage,
                                    VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess);
void barriers(VkCommandBuffer cmd, std::initializer_list<const VkImageMemoryBarrier2*> list);
} // namespace aurora::vk::output
