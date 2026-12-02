#pragma once
// THE VULKAN DEVICE AND CORE RESOURCE API (render1-vk2 owns it; the renderer's Vulkan backend, AURORA_BACKEND=vk). vk3 (present)
// and vk4 (post passes, UI) build on it and never edit it: ask render1-vk2 through main.
// - The loader is opened at run time (open_loader); every entry point below is a pointer in aurora::vk, fetched by name
//   (core_types.inl's lists: VKB_FNS global, VKB_IFNS instance, VKB_DFNS device, VKB_XFNS extensions). Include this header,
//   never <vulkan/vulkan.h> with prototypes: VK_NO_PROTOTYPES is the build's.
// - make_device: Vulkan 1.3 (dynamic rendering, sync2), graphics pipeline libraries, EDS2 / EDS3, vertex-input dynamic state,
//   demote; every pipeline state is dynamic (Dev::dynAll), so a pipeline is made per shader pair and target formats only. Its one
//   pipeline layout (Dev::layout: set 0 = 2 storage buffers, set 1 = 1 storage buffer, set 2 = 8 x (sampled image, sampler)) is
//   the generator's texts'. A device without them ends the process with a line (exit 4): there is no fallback here.
// - Memory: host_buffer / image are plain vkAllocateMemory (one allocation an object: few objects); texture_image and
//   staging_buffer go through VMA 3.2.0 (render1-vk5), which takes over the rest behind the same calls. Buf / Img's
//   memory field is the API's own: never free it yourself, call destroy().
// - Threads: object creation is thread-safe; a Commands (pool + fence) belongs to one thread; queue submits take the device's
//   submit lock (submit_wait).
#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

namespace aurora::vk {
#include "core_types.inl"
#define VKB_EXTERN(n) extern PFN_##n n;
VKB_FNS(VKB_EXTERN)
VKB_IFNS(VKB_EXTERN)
VKB_DFNS(VKB_EXTERN)
VKB_XFNS(VKB_EXTERN)
#undef VKB_EXTERN
extern PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;

// ---- the instance and the device (the order: open_loader, make_instance, the window's surface (vk3), make_device) ----
bool open_loader();
// `wanted`: SDL_Vulkan_GetInstanceExtensions' list (VK_KHR_surface + the platform's); none headless. Where the loader lists them,
// VK_EXT_swapchain_colorspace, VK_KHR_get_surface_capabilities2 and VK_EXT_surface_maintenance1 are enabled too (Instance's flags)
// (amd-0731) `colorspace` false: VK_EXT_swapchain_colorspace left off (AURORA_VK_TRY's sdrsafe: the surface then lists sRGB only)
Instance make_instance(const std::vector<const char*>& wanted, bool colorspace = true);
// gpu < 0: the first discrete or integrated GPU (with `surface`: of those that present to it). instance null: a headless instance
// of its own. With `surface`: the one queue family is graphics + present, VK_KHR_swapchain is on, and where listed (with their
// features) VK_EXT_hdr_metadata, VK_KHR_present_id + VK_KHR_present_wait, VK_EXT_swapchain_maintenance1 (Dev's flags)
Dev make_device(int gpu, VkInstance instance = VK_NULL_HANDLE, VkSurfaceKHR surface = VK_NULL_HANDLE);
// (render1-vk96) what the renderer requires and the device lacked (make_device's one list, vk_core.inl): its name and the GPU's,
// for the start's message; null when the device met them all or none was made yet. make_device then returns an empty Dev.
const char* unmet_requirement() noexcept;

// ---- pipelines: libraries and their links (state all dynamic) ----
VkShaderModule module_of(const Dev& d, const std::vector<uint32_t>& spirv);
// One library of `part` (VK_GRAPHICS_PIPELINE_LIBRARY_*_BIT_EXT): `module` is the vertex stage for PRE_RASTERIZATION, the fragment
// stage for FRAGMENT_SHADER, null for the two interface parts; `retain` keeps what an LTO link needs; `formats`: the target's
// (fragment shader / output parts)
VkPipeline library(const Dev& d, VkPipelineCache cache, VkGraphicsPipelineLibraryFlagsEXT part, VkShaderModule module, bool retain,
                   const Formats& formats = {}, VkPipelineLayout layout = VK_NULL_HANDLE,  // (layout null: Dev::layout)
                   VkResult* failed = nullptr);  // (amd-072: null, a refusal ends the process; else written there, null returned)
// The four libraries {vertex input, pre-raster, fragment shader, fragment output} linked; lto: link-time optimised (drawn after
// the cover), else a fast link (a fallback only); `failed` as library's; `rendering` (amd-072, an experiment: AURORA_VK_TRY's linkfmt)
// the target's formats chained into the link as its VkPipelineRenderingCreateInfo (null: none, as before)
VkPipeline link(const Dev& d, VkPipelineCache cache, const VkPipeline libs[4], bool lto, VkPipelineLayout layout = VK_NULL_HANDLE,
                VkResult* failed = nullptr, const Formats* rendering = nullptr);
// One whole pipeline (no libraries) for the target's `formats`, the libraries' static state and every listed state dynamic; `failed`
// as library's (amd-0731: AURORA_VK_TRY's nolib, the game's and the passes' pipelines made so)
VkPipeline monolithic(const Dev& d, VkPipelineCache cache, VkShaderModule vs, VkShaderModule fs, VkPipelineLayout layout = VK_NULL_HANDLE,
                      const Formats& formats = {}, VkResult* failed = nullptr,
                      const VkPipelineColorBlendAttachmentState* blend = nullptr);  // ((amd-3) level 2's static blend; null: off)
VkPipeline compute_pipeline(const Dev& d, VkPipelineCache cache, VkShaderModule cs, VkPipelineLayout layout);
// GLSL (the generator's, fzr/text.hpp stages, or a pass's own) to SPIR-V 1.6 for Vulkan 1.3; empty with `error` set when it does
// not compile
enum class Stage { Vertex, Fragment, Compute };
std::vector<uint32_t> spirv_of(const std::string& glsl, Stage stage, std::string& error);

// ---- memory, buffers, images, samplers ----
uint32_t mem_type(const Dev& d, uint32_t bits, VkMemoryPropertyFlags want);
// A host-visible, coherent buffer, mapped (Buf::p): storage, index, transfer source and destination. `read` (render1-vk87): the host
// READS it (a readback): host-cached memory where the device has it (an uncached map read byte by byte took the render worker 1.8 s
// for one 2560x1440 picture), else as before
Buf host_buffer(const Dev& d, VkDeviceSize n, bool read = false);
// A device-local 2D image of one mip and one layer with its view (`aspect`); `samples` > 1: a multisampled target
Img image(const Dev& d, VkFormat f, uint32_t w, uint32_t h, VkImageUsageFlags usage, VkImageAspectFlags aspect,
          VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
// (render1-vk5) THROUGH VMA (3.2.0; many objects share a block of memory, so thousands of textures stay far under the driver's
// allocation count). A sampled 2D image of `mips` mips (sampled, transfer source and destination, plus `extraUsage`) and its view
// read through `map` (the GX one- and two-channel forms' swizzles)
Img texture_image(const Dev& d, VkFormat f, uint32_t w, uint32_t h, uint32_t mips, VkComponentMapping map,
                  VkImageUsageFlags extraUsage = 0);
// A host-visible buffer for uploads (transfer source), mapped (Buf::p)
Buf staging_buffer(const Dev& d, VkDeviceSize n);
// (render1-vk71, AURORA_MEM_STATS) VMA's own statistics, one line: by heap (blocks and their bytes, allocations and their
// bytes, the budget's usage) and the host-visible memory types' share (mapped memory is the process's commit on Windows)
void vma_line(const Dev& d, const char* when) noexcept;
// (render1-vk7) THROUGH VMA: a buffer the CPU writes in place and draws read (`usage`, plus transfer source and destination),
// mapped (Buf::p) and coherent; device-local where the device maps it (resizable BAR), else host memory
Buf mapped_buffer(const Dev& d, VkDeviceSize n, VkBufferUsageFlags usage);
// (render1-vk7) THROUGH VMA: a sampled 2D ARRAY image of `mips` mips and `layers` layers (sampled, transfer source and
// destination) and its 2D_ARRAY view read through `map`
Img texture_array(const Dev& d, VkFormat f, uint32_t w, uint32_t h, uint32_t mips, uint32_t layers, VkComponentMapping map);
void destroy(const Dev& d, Buf& b);  // (either kind: VMA's or a plain allocation's)
void destroy(const Dev& d, Img& i);
VkSampler make_sampler(const Dev& d, VkFilter filter, VkSamplerAddressMode address);

// ---- commands ----
struct Commands {
  VkCommandPool pool = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;
  // (render1-vk71) the ONE command buffer, made at the first begin and recorded again at every later one: a pool reset gives a
  // command buffer back to its start but never frees it, so one made at every begin stayed in the pool for the run (with the
  // driver's memory it had recorded into): +72 KB of commit a submit on the 4090, 4.3 MB/s at 60, 16.5 at 240
  VkCommandBuffer cb = VK_NULL_HANDLE;
};
Commands make_commands(const Dev& d);
VkCommandBuffer begin(const Dev& d, Commands& c);  // (the pool reset: one command buffer in flight a Commands)
// `cb` ended and submitted (vkQueueSubmit2) under THE QUEUE LOCK, waiting on `waits` (e.g. the swapchain's acquire semaphore at
// COLOR_ATTACHMENT_OUTPUT | TRANSFER) and signalling `signals` (e.g. the image's present semaphore) and the Commands' fence;
// `wait`: the fence waited before the return
void submit(const Dev& d, Commands& c, VkCommandBuffer cb, const std::vector<VkSemaphoreSubmitInfo>& waits,
            const std::vector<VkSemaphoreSubmitInfo>& signals, bool wait);
void submit_wait(const Dev& d, Commands& c, VkCommandBuffer cb);  // (submit with no semaphores, waited)
void fence_wait(const Dev& d, Commands& c);                       // (the Commands' last submit waited)
// vkQueuePresentKHR on the same queue, under THE QUEUE LOCK (every submit and present of the process takes it)
VkResult present(const Dev& d, const VkPresentInfoKHR& info);
VkSemaphore make_semaphore(const Dev& d);
// vkDeviceWaitIdle under THE QUEUE LOCK (no submit or present runs meanwhile): a swapchain's re-creation
void device_wait_idle(const Dev& d);
// `fn(user)` run under THE QUEUE LOCK: for code that submits to the device's queue itself (imgui_impl_vulkan's font upload: its own
// vkQueueSubmit + vkQueueWaitIdle), so no submit or present of ours runs meanwhile. Never call submit / present / device_wait_idle
// inside it (the lock is not recursive)
void under_queue_lock(const Dev& d, void (*fn)(void*), void* user);
template <class F>
void under_queue_lock(const Dev& d, F&& f) {
  using G = std::remove_reference_t<F>;
  under_queue_lock(d, [](void* u) { (*static_cast<G*>(u))(); }, const_cast<void*>(static_cast<const void*>(&f)));
}
// One image layout change (sync2). (render1-vk79, D5) Its stages and accesses from its two layouts (vk_core.inl scope_before /
// scope_after): the uses the old layout is for against the uses the new one is for; GENERAL or an unknown layout: every stage
void barrier(VkCommandBuffer cb, VkImage img, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to);
// the barrier calls recorded and the image barriers in them, since the start (barrier and barriers)
void barrier_counts(uint64_t& calls, uint64_t& images) noexcept;
// (render1-vk24) SEVERAL images' layout changes in ONE barrier, as barrier() each (core_types.inl Move): the GPU waits once
// for all of them (each barrier is a wait and a cache flush: ~12-14 us on the 4090, measured by gpu_passes), not once an image
void barriers(VkCommandBuffer cb, const Move* moves, uint32_t n);
// Every dynamic state set once (a w x h viewport and scissor, no depth, no blend for `colors` colour targets): a pass's start; its
// draws set their own (amd-0731: every state of Dev's lists, at the States' static values)
void set_state(const Dev& d, VkCommandBuffer cb, uint32_t w, uint32_t h, uint32_t colors = 1);
}  // namespace aurora::vk
