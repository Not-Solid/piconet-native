// THE VULKAN DEVICE AND CORE RESOURCE API (device.hpp says what it is): vk_bench's core (vk_core.inl) in aurora::vk, plus the
// calls the renderer's backend adds.
#include "device.hpp"
#include "addrmap.hpp"  // (amd-6: AURORA_VK_TRY addrmap)
#include "lifecheck.hpp"  // (amd-6: AURORA_VK_TRY lifecheck)
#include "lost.hpp"  // (lost-1: a failed call)
#include "sets.hpp"  // (render1-vk77: forget)

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <SPIRV/GlslangToSpv.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

// (render1-vk5) VMA 3.2.0, its entry points fetched through the loader's (VK_NO_PROTOTYPES: nothing linked)
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#define VMA_VULKAN_VERSION 1003000
#define VMA_IMPLEMENTATION
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#include <vk_mem_alloc.h>
#ifdef __clang__
#pragma clang diagnostic pop
#endif

#include <algorithm>
#include <atomic>
#include <cstdio>
#include "gpu_choice.hpp"  // (hotfix-071c: make_device's choice of GPU)
#include "layout_limits.hpp"  // (intel-1: every layout against the device's limits)
#include "requirements.hpp"   // (intel-1: the requirements' one list)
#include "table.hpp"

#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

namespace aurora::vk {
bool vk_try(const char* word) noexcept;  // (vk.hpp; amd-0731: the device's "asamd" experiment, vk_core.inl VK_AS_AMD)
#define VK_TAG "[vk]"
#define VK_OUT stderr
#define VK_DEF(...)
#define VK_AS_AMD() vk_try("asamd")
#define VK_TRY_ROBUST(id) (vk_try("robust") || ((id) == VK_DRIVER_ID_AMD_PROPRIETARY && !vk_try("norobust")))  // (amd-6)
#define VK_LIMITS_AS(p) limits::simulate((p).p2.properties.limits, (p).diP, (p).pushP.maxPushDescriptors)
#define VK_DEVICE_MADE(d, p) \
  limits::watch((p).p2.properties.limits, (p).diP, (p).pushP.maxPushDescriptors), lifecheck::install(d), addrmap::install(d)  // (amd-6)
#define VK_ADDRMAP_INSTANCE() addrmap::want_instance_extension()
#define VK_INSTANCE_MADE(inst, debugUtils) addrmap::instance_made(inst, debugUtils)
#define VK_ADDRMAP_DEVICE(phys, listed, feature) addrmap::want_device_feature(phys, listed, feature)
// (lost-1) a failed call: said, kept for the host, the renderer stopped for the run (lost.hpp); never exit
#define VK_FAILED(text, r, line) ::aurora::vk::lost::failed(text, r, __FILE__, line)
#include "vk_core.inl"

namespace {
std::mutex g_submitLock;
std::once_flag g_glslangOnce;
}  // namespace

std::vector<uint32_t> spirv_of(const std::string& src, Stage stage, std::string& error) {
  std::call_once(g_glslangOnce, [] { glslang::InitializeProcess(); });
  std::vector<uint32_t> words;
  const EShLanguage lang = stage == Stage::Vertex ? EShLangVertex : stage == Stage::Fragment ? EShLangFragment : EShLangCompute;
  glslang::TShader sh(lang);
  const char* s = src.c_str();
  sh.setStrings(&s, 1);
  sh.setEnvInput(glslang::EShSourceGlsl, lang, glslang::EShClientVulkan, 100);
  sh.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_3);
  sh.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_6);
  sh.setEntryPoint("main");
  const auto msgs = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
  if (!sh.parse(GetDefaultResources(), 460, false, msgs)) {
    error = sh.getInfoLog();
    return words;
  }
  glslang::TProgram prog;
  prog.addShader(&sh);
  if (!prog.link(msgs)) {
    error = prog.getInfoLog();
    return words;
  }
  glslang::SpvOptions opt;
  opt.disableOptimizer = true;
  glslang::GlslangToSpv(*prog.getIntermediate(lang), words, &opt);
  return words;
}

VkPipeline compute_pipeline(const Dev& d, VkPipelineCache cache, VkShaderModule cs, VkPipelineLayout layout) {
  VkComputePipelineCreateInfo cc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
  cc.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  cc.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT, cc.stage.module = cs, cc.stage.pName = "main";
  cc.layout = layout;
  VkPipeline p;
  VKCHECK(vkCreateComputePipelines(d.dev, cache, 1, &cc, nullptr, &p));
  return p;
}

// ---- VMA: one allocator for the device (made at its first use, on any thread) ----
VmaAllocator vma(const Dev& d) {
  static std::mutex lock;
  static VkDevice of = VK_NULL_HANDLE;
  static VmaAllocator a = VK_NULL_HANDLE;
  std::lock_guard g{lock};
  if (of != d.dev) {
    VmaVulkanFunctions fns{};
    fns.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    fns.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo ci{};
    ci.physicalDevice = d.phys, ci.device = d.dev, ci.instance = d.inst;
    ci.vulkanApiVersion = VK_API_VERSION_1_3;
    ci.pVulkanFunctions = &fns;
    VKCHECK(vmaCreateAllocator(&ci, &a));
    of = d.dev;
  }
  return a;
}
void vma_line(const Dev& d, const char* when) noexcept {
  const VmaAllocator a = vma(d);
  VmaTotalStatistics st{};
  vmaCalculateStatistics(a, &st);
  VmaBudget bud[VK_MAX_MEMORY_HEAPS]{};
  vmaGetHeapBudgets(a, bud);
  const VkPhysicalDeviceMemoryProperties* mp = nullptr;
  vmaGetMemoryProperties(a, &mp);
  constexpr double M = 1048576.0;
  std::string s;
  char b[320];
  for (uint32_t h = 0; h < mp->memoryHeapCount; ++h) {
    const VmaStatistics& x = st.memoryHeap[h].statistics;
    std::snprintf(b, sizeof b, " heap %u (%s%.0f MiB): blocks %u = %.1f MiB, allocations %u = %.1f MiB, unused %.1f; usage %.1f of budget %.0f;", h,
                  (mp->memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0 ? "device " : "host ", mp->memoryHeaps[h].size / M,
                  x.blockCount, x.blockBytes / M, x.allocationCount, x.allocationBytes / M, (x.blockBytes - x.allocationBytes) / M,
                  bud[h].usage / M, bud[h].budget / M);
    s += b;
  }
  for (uint32_t t = 0; t < mp->memoryTypeCount; ++t) {
    const VmaStatistics& x = st.memoryType[t].statistics;
    if (x.blockCount == 0)
      continue;
    const VkMemoryPropertyFlags f = mp->memoryTypes[t].propertyFlags;
    std::snprintf(b, sizeof b, " type %u (heap %u, %s%s%s): blocks %u = %.1f MiB, allocations %u = %.1f MiB;", t, mp->memoryTypes[t].heapIndex,
                  (f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0 ? "device" : "host", (f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0 ? " visible" : "",
                  (f & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) != 0 ? " cached" : "", x.blockCount, x.blockBytes / M, x.allocationCount,
                  x.allocationBytes / M);
    s += b;
  }
  std::fprintf(stderr, "[vk-mem] %s: VMA:%s\n", when, s.c_str());
}
namespace {
// (amd-6, AURORA_VK_TRY addrmap) a VMA object's memory and place, for a fault address's owner (addrmap.hpp)
void vma_made(const Dev& d, uint64_t handle, const char* kind, VmaAllocation al, const char* what) {
  if (!addrmap::on() || al == VK_NULL_HANDLE)
    return;
  VmaAllocationInfo info{};
  vmaGetAllocationInfo(vma(d), al, &info);
  addrmap::made(handle, kind, info.deviceMemory, info.offset, info.size, what);
}
}  // namespace
Img texture_image(const Dev& d, VkFormat f, uint32_t w, uint32_t h, uint32_t mips, VkComponentMapping map, VkImageUsageFlags extraUsage) {
  Img r{};
  VkImageCreateInfo ic{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ic.imageType = VK_IMAGE_TYPE_2D, ic.format = f, ic.extent = {w, h, 1}, ic.mipLevels = std::max(mips, 1u), ic.arrayLayers = 1;
  ic.samples = VK_SAMPLE_COUNT_1_BIT, ic.tiling = VK_IMAGE_TILING_OPTIMAL;
  ic.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | extraUsage;
  VmaAllocationCreateInfo ac{};
  ac.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
  VmaAllocation al = VK_NULL_HANDLE;
  VKCHECK(vmaCreateImage(vma(d), &ic, &ac, &r.i, &al, nullptr));
  r.a = al;
  lifecheck::made_image(r.i, w, h, "texture_image (VMA)");
  vma_made(d, reinterpret_cast<uint64_t>(r.i), "image", al, "texture_image (VMA)");
  VkImageViewCreateInfo vc{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vc.image = r.i, vc.viewType = VK_IMAGE_VIEW_TYPE_2D, vc.format = f, vc.components = map;
  vc.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, ic.mipLevels, 0, 1};
  VKCHECK(vkCreateImageView(d.dev, &vc, nullptr, &r.v));
  return r;
}
Buf staging_buffer(const Dev& d, VkDeviceSize n) {
  Buf r{};
  VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bc.size = std::max<VkDeviceSize>(n, 4), bc.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
  VmaAllocationCreateInfo ac{};
  ac.usage = VMA_MEMORY_USAGE_AUTO;
  ac.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
  ac.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;  // (written by the CPU, read by a copy: no flush needed)
  VmaAllocation al = VK_NULL_HANDLE;
  VmaAllocationInfo info{};
  VKCHECK(vmaCreateBuffer(vma(d), &bc, &ac, &r.b, &al, &info));
  r.a = al, r.p = info.pMappedData;
  lifecheck::made_buffer(r.b, bc.size, r.p, "staging_buffer (VMA)");
  vma_made(d, reinterpret_cast<uint64_t>(r.b), "buffer", al, "staging_buffer (VMA)");
  return r;
}
Buf mapped_buffer(const Dev& d, VkDeviceSize n, VkBufferUsageFlags usage) {
  Buf r{};
  VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bc.size = std::max<VkDeviceSize>(n, 16), bc.usage = usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  VmaAllocationCreateInfo ac{};
  ac.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
  ac.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
  ac.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  VmaAllocation al = VK_NULL_HANDLE;
  VmaAllocationInfo info{};
  VKCHECK(vmaCreateBuffer(vma(d), &bc, &ac, &r.b, &al, &info));
  r.a = al, r.p = info.pMappedData;
  lifecheck::made_buffer(r.b, bc.size, r.p, "mapped_buffer (VMA)");
  vma_made(d, reinterpret_cast<uint64_t>(r.b), "buffer", al, "mapped_buffer (VMA)");
  return r;
}
Img texture_array(const Dev& d, VkFormat f, uint32_t w, uint32_t h, uint32_t mips, uint32_t layers, VkComponentMapping map) {
  Img r{};
  VkImageCreateInfo ic{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ic.imageType = VK_IMAGE_TYPE_2D, ic.format = f, ic.extent = {w, h, 1}, ic.mipLevels = std::max(mips, 1u);
  ic.arrayLayers = std::max(layers, 1u), ic.samples = VK_SAMPLE_COUNT_1_BIT, ic.tiling = VK_IMAGE_TILING_OPTIMAL;
  ic.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  VmaAllocationCreateInfo ac{};
  ac.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
  VmaAllocation al = VK_NULL_HANDLE;
  VKCHECK(vmaCreateImage(vma(d), &ic, &ac, &r.i, &al, nullptr));
  r.a = al;
  lifecheck::made_image(r.i, w, h, "texture_array (VMA)");
  vma_made(d, reinterpret_cast<uint64_t>(r.i), "image", al, "texture_array (VMA)");
  VkImageViewCreateInfo vc{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vc.image = r.i, vc.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY, vc.format = f, vc.components = map;
  vc.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, ic.mipLevels, 0, ic.arrayLayers};
  VKCHECK(vkCreateImageView(d.dev, &vc, nullptr, &r.v));
  return r;
}

void destroy(const Dev& d, Buf& b, std::source_location at) {
  lost::freed("buffer", reinterpret_cast<uint64_t>(b.b));  // (lost-1: the recent past, said at a failure)
  sets::forget(reinterpret_cast<uint64_t>(b.b));  // (render1-vk77: the kept sets that hold it die with it)
  addrmap::let_go(reinterpret_cast<uint64_t>(b.b));  // (amd-6: AURORA_VK_TRY addrmap)
  if (lifecheck::let_go_buffer(b.b, at)) {  // (amd-6, AURORA_VK_TRY lifecheck: marked dead, kept)
    b = Buf{};
    return;
  }
  if (b.a != nullptr) {
    vmaDestroyBuffer(vma(d), b.b, static_cast<VmaAllocation>(b.a));
    b = Buf{};
    return;
  }
  if (b.b != VK_NULL_HANDLE)
    vkDestroyBuffer(d.dev, b.b, nullptr);
  if (b.m != VK_NULL_HANDLE)
    vkFreeMemory(d.dev, b.m, nullptr);
  b = Buf{};
}
void destroy(const Dev& d, Img& i, std::source_location at) {
  lost::freed("image", reinterpret_cast<uint64_t>(i.i));  // (lost-1: the recent past, said at a failure)
  sets::forget(reinterpret_cast<uint64_t>(i.v));  // (render1-vk77: the kept sets that hold its view die with it)
  addrmap::let_go(reinterpret_cast<uint64_t>(i.i));  // (amd-6: AURORA_VK_TRY addrmap)
  if (lifecheck::let_go_image(i.i, i.v, at)) {  // (amd-6, AURORA_VK_TRY lifecheck: marked dead, kept)
    i = Img{};
    return;
  }
  if (i.v != VK_NULL_HANDLE)
    vkDestroyImageView(d.dev, i.v, nullptr);
  if (i.a != nullptr) {
    vmaDestroyImage(vma(d), i.i, static_cast<VmaAllocation>(i.a));
    i = Img{};
    return;
  }
  if (i.i != VK_NULL_HANDLE)
    vkDestroyImage(d.dev, i.i, nullptr);
  if (i.m != VK_NULL_HANDLE)
    vkFreeMemory(d.dev, i.m, nullptr);
  i = Img{};
}
VkSampler make_sampler(const Dev& d, VkFilter filter, VkSamplerAddressMode address) {
  VkSamplerCreateInfo sc{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sc.magFilter = sc.minFilter = filter;
  sc.addressModeU = sc.addressModeV = sc.addressModeW = address;
  sc.maxLod = VK_LOD_CLAMP_NONE;
  VkSampler s;
  VKCHECK(vkCreateSampler(d.dev, &sc, nullptr, &s));
  return s;
}

Commands make_commands(const Dev& d, const char* what) {
  Commands c;
  c.what = what;
  VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  cp.queueFamilyIndex = d.qfam;
  VKCHECK(vkCreateCommandPool(d.dev, &cp, nullptr, &c.pool));
  VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  VKCHECK(vkCreateFence(d.dev, &fc, nullptr, &c.fence));
  return c;
}
VkCommandBuffer begin(const Dev& d, Commands& c) {
  VKCHECK(vkResetCommandPool(d.dev, c.pool, 0));
  if (c.cb == VK_NULL_HANDLE) {  // (render1-vk71: made once, recorded again from here on: device.hpp Commands)
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = c.pool, ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, ai.commandBufferCount = 1;
    VKCHECK(vkAllocateCommandBuffers(d.dev, &ai, &c.cb));
  }
  VkCommandBuffer cb = c.cb;
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  VKCHECK(vkBeginCommandBuffer(cb, &bi));
  return cb;
}
void submit(const Dev& d, Commands& c, VkCommandBuffer cb, const std::vector<VkSemaphoreSubmitInfo>& waits,
            const std::vector<VkSemaphoreSubmitInfo>& signals, bool wait) {
  VKCHECK(vkEndCommandBuffer(cb));
  VkCommandBufferSubmitInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
  ci.commandBuffer = cb;
  VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
  si.waitSemaphoreInfoCount = static_cast<uint32_t>(waits.size()), si.pWaitSemaphoreInfos = waits.data();
  si.commandBufferInfoCount = 1, si.pCommandBufferInfos = &ci;
  si.signalSemaphoreInfoCount = static_cast<uint32_t>(signals.size()), si.pSignalSemaphoreInfos = signals.data();
  VKCHECK(vkResetFences(d.dev, 1, &c.fence));
  // (lost-1) the result taken under the queue lock, said after it (a failure parks its thread: never with the lock held); the
  // Commands' kind named. AURORA_VK_TRY lost: the walk's Scope asks this submit to answer VK_ERROR_DEVICE_LOST, the driver not called
  const lost::Doing* doing = lost::doing();
  VkResult r = VK_ERROR_DEVICE_LOST;
  if (doing == nullptr || !doing->lose) {
    std::lock_guard lock{g_submitLock};
    r = vkQueueSubmit2(d.queue, 1, &si, c.fence);
  }
  if (r != VK_SUCCESS)
    lost::failed("vkQueueSubmit2(d.queue, 1, &si, c.fence)", r, __FILE__, __LINE__, c.what);
  if (wait)
    fence_wait(d, c);
}
void submit_wait(const Dev& d, Commands& c, VkCommandBuffer cb) { submit(d, c, cb, {}, {}, true); }
void fence_wait(const Dev& d, Commands& c) {
  if (const VkResult r = vkWaitForFences(d.dev, 1, &c.fence, VK_TRUE, UINT64_MAX); r != VK_SUCCESS)
    lost::failed("vkWaitForFences(d.dev, 1, &c.fence, VK_TRUE, UINT64_MAX)", r, __FILE__, __LINE__, c.what);
}
VkResult present(const Dev& d, const VkPresentInfoKHR& info) {
  std::lock_guard lock{g_submitLock};
  return vkQueuePresentKHR(d.queue, &info);
}
void under_queue_lock(const Dev&, void (*fn)(void*), void* user) {
  std::lock_guard lock{g_submitLock};
  fn(user);
}
void device_wait_idle(const Dev& d) {
  VkResult r;
  {
    std::lock_guard lock{g_submitLock};
    r = vkDeviceWaitIdle(d.dev);
  }
  if (r != VK_SUCCESS)  // (lost-1: said after the lock)
    lost::failed("vkDeviceWaitIdle(d.dev)", r, __FILE__, __LINE__);
}
VkSemaphore make_semaphore(const Dev& d) {
  VkSemaphoreCreateInfo sc{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  VkSemaphore s;
  VKCHECK(vkCreateSemaphore(d.dev, &sc, nullptr, &s));
  return s;
}
}  // namespace aurora::vk
