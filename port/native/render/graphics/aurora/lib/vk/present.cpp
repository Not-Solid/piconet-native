// render1-vk3: the window and its present on Vulkan directly (present.hpp says what and why).
#include "present.hpp"
#include "present_fns.hpp"
#include "lost.hpp"  // (lost-1)
#include "vk.hpp"  // (amd-0731: vk_try's fifo)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>

#include <SDL3/SDL.h>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <vulkan/vulkan_win32.h>
#elif defined(__ANDROID__)
#include <vulkan/vulkan_android.h>  // (L-ANDROID.3: the surface of SDL's ANativeWindow)
#elif defined(__linux__)
#include <X11/Xlib.h>
#include <vulkan/vulkan_xlib.h>
#include <vulkan/vulkan_wayland.h>
#endif

namespace aurora::vk::swapchain {
namespace {
Fns g_fns;
VkInstance g_instance = VK_NULL_HANDLE;
VkSurfaceKHR g_surface = VK_NULL_HANDLE;
bool g_caps2 = false;           // VK_KHR_get_surface_capabilities2 on the instance
bool g_surfaceMaint1 = false;   // VK_EXT_surface_maintenance1 on the instance
bool g_colorspaceExt = false;   // VK_EXT_swapchain_colorspace on the instance

Dev g_dev;
std::mutex g_wantLock;
Want g_want, g_wantNew;  // (g_wantLock) g_want: what the swap chain was made for
bool g_wantChanged = false;  // (g_wantLock)
uint32_t g_width = 0, g_height = 0;  // the window's pixels asked
std::atomic<bool> g_resized{false};

// the surface's offer (read at start and at each making)
std::vector<VkSurfaceFormatKHR> g_formats;
std::vector<VkPresentModeKHR> g_modes;
VkSurfaceFormatKHR g_sdrFormat{}, g_hdrFormat{};
bool g_hdrOffered = false;

struct Chain {
  VkSwapchainKHR swapchain = VK_NULL_HANDLE;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkColorSpaceKHR space = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
  VkExtent2D extent{};
  VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
  std::vector<VkPresentModeKHR> switchable;  // (swapchain maintenance 1) modes a present can change to with no re-creation
  std::vector<VkImage> images;
  std::vector<VkImageView> views;
  std::vector<VkSemaphore> rendered;  // one per image
  std::vector<VkSemaphore> acquiredOf;  // the acquire semaphore last used for each image (handed back to the spares at its next acquire)
  bool outOfDate = false;
  bool readable = false;  // (amd-0731: made with TRANSFER_SRC)
};
Chain g_chain;
std::vector<VkSemaphore> g_spareAcquire;
std::atomic<uint64_t> g_made{0};
uint64_t g_presentId = 0;
VkPresentModeKHR g_presentMode = VK_PRESENT_MODE_FIFO_KHR;  // the present's mode now (may differ from g_chain.mode by maintenance 1)
// (amdlog-1) WITHOUT PRESENT WAIT (AMD's Windows driver on RX 5000 / 6000): what the driver does with our presents, LOGGED ONLY:
// nothing waits on these and nothing of the acquire, the present, the image count or the mode changes. Each acquire is handed a
// fence of its own that is only LOOKED AT (vkWaitForFences with a timeout of 0, never a wait): just after the acquire returns
// (unsignalled = the driver handed back an image the presentation engine had not let go yet: it still shows it or still reads it)
// and again at each later acquire until it is signalled (still unsignalled one acquire later = held a whole frame: the queue
// runs deep). Then reset and used again. Eight given out and none come back: the acquire goes without one (counted). One line
// every 10 s on the render worker (nw_line); none of it on a device with present wait.
struct NoWaitLog {
  struct Out {
    VkFence fence = VK_NULL_HANDLE;
    bool counted = false;  // (its "still not free at the next acquire" counted once)
  };
  std::vector<VkFence> free;
  std::vector<Out> out;
  std::vector<double> acquireMs, presentMs;
  uint64_t acquires = 0, notFree = 0, stillHeld = 0, noFence = 0, failed = 0;
  std::chrono::steady_clock::time_point since{};
};
NoWaitLog g_nw;
float g_metaPeak = 0.f, g_metaPaper = 0.f;
bool g_metaGiven = false;

bool has(const std::vector<VkExtensionProperties>& list, const char* name) {
  for (const auto& e : list)
    if (std::strcmp(e.extensionName, name) == 0)
      return true;
  return false;
}
bool offered(VkPresentModeKHR m) { return std::find(g_modes.begin(), g_modes.end(), m) != g_modes.end(); }

void load_instance(VkInstance instance) {
  g_instance = instance;
#define VKP_LOAD_I(n) g_fns.n = reinterpret_cast<PFN_##n>(vkGetInstanceProcAddr(instance, #n));
  VKP_INSTANCE_FNS(VKP_LOAD_I)
#undef VKP_LOAD_I
}
void load_device(VkDevice device) {
#define VKP_LOAD_D(n) g_fns.n = reinterpret_cast<PFN_##n>(vkGetDeviceProcAddr(device, #n));
  VKP_DEVICE_FNS(VKP_LOAD_D)
#undef VKP_LOAD_D
}

const char* space_name(VkColorSpaceKHR s) {
  switch (s) {
  case VK_COLOR_SPACE_SRGB_NONLINEAR_KHR: return "SRGB_NONLINEAR";
  case VK_COLOR_SPACE_HDR10_ST2084_EXT: return "HDR10_ST2084";
  case VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT: return "EXTENDED_SRGB_LINEAR";
  case VK_COLOR_SPACE_DISPLAY_P3_NONLINEAR_EXT: return "DISPLAY_P3_NONLINEAR";
  case VK_COLOR_SPACE_BT2020_LINEAR_EXT: return "BT2020_LINEAR";
  case VK_COLOR_SPACE_HDR10_HLG_EXT: return "HDR10_HLG";
  case VK_COLOR_SPACE_PASS_THROUGH_EXT: return "PASS_THROUGH";
  case VK_COLOR_SPACE_EXTENDED_SRGB_NONLINEAR_EXT: return "EXTENDED_SRGB_NONLINEAR";
  default: return "other";
  }
}
const char* format_name(VkFormat f) {
  switch (f) {
  case VK_FORMAT_B8G8R8A8_UNORM: return "B8G8R8A8_UNORM";
  case VK_FORMAT_B8G8R8A8_SRGB: return "B8G8R8A8_SRGB";
  case VK_FORMAT_R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
  case VK_FORMAT_R8G8B8A8_SRGB: return "R8G8B8A8_SRGB";
  case VK_FORMAT_A2B10G10R10_UNORM_PACK32: return "A2B10G10R10_UNORM";
  case VK_FORMAT_A2R10G10B10_UNORM_PACK32: return "A2R10G10B10_UNORM";
  case VK_FORMAT_R16G16B16A16_SFLOAT: return "R16G16B16A16_SFLOAT";
  default: return "other";
  }
}

// the surface's formats and modes, and the two picks: SDR (8-bit UNORM in sRGB: the picture's values are sRGB-encoded already, as
// Dawn's to_linear pick), HDR10 (A2B10G10R10 in ST.2084; A2R10G10B10 if that is all)
void read_offer(bool say) {
  uint32_t n = 0;
  g_fns.vkGetPhysicalDeviceSurfaceFormatsKHR(g_dev.phys, g_surface, &n, nullptr);
  g_formats.resize(n);
  g_fns.vkGetPhysicalDeviceSurfaceFormatsKHR(g_dev.phys, g_surface, &n, g_formats.data());
  g_formats.resize(n);
  n = 0;
  g_fns.vkGetPhysicalDeviceSurfacePresentModesKHR(g_dev.phys, g_surface, &n, nullptr);
  g_modes.resize(n);
  g_fns.vkGetPhysicalDeviceSurfacePresentModesKHR(g_dev.phys, g_surface, &n, g_modes.data());
  g_modes.resize(n);
  g_sdrFormat = {};
  g_hdrOffered = false;
  // (amd-0731) AURORA_VK_TRY's bgra: B8G8R8A8_UNORM taken where listed, whatever comes first (AMD's driver lists R8G8B8A8 first)
  const bool bgra = vk_try("bgra");
  for (const auto& f : g_formats) {
    if (f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR &&
        (g_sdrFormat.format == VK_FORMAT_UNDEFINED || (bgra && f.format == VK_FORMAT_B8G8R8A8_UNORM)) &&
        (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM))
      g_sdrFormat = f;
    if (f.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT &&
        (f.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || (!g_hdrOffered && f.format == VK_FORMAT_A2R10G10B10_UNORM_PACK32))) {
      g_hdrFormat = f;
      g_hdrOffered = true;
    }
  }
  if (g_sdrFormat.format == VK_FORMAT_UNDEFINED && !g_formats.empty()) {
    // (no 8-bit UNORM in sRGB: the first sRGB-space one, an _SRGB format's view written as UNORM is not ours to make here)
    for (const auto& f : g_formats)
      if (f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
        g_sdrFormat = f;
        break;
      }
    if (g_sdrFormat.format == VK_FORMAT_UNDEFINED)
      g_sdrFormat = g_formats[0];
  }
  if (!say)
    return;
  std::string fs, ms;
  for (const auto& f : g_formats) {
    const char* name = format_name(f.format);
    fs += fs.empty() ? "" : " ";
    fs += std::strcmp(name, "other") == 0 ? std::to_string(static_cast<int>(f.format)) : name;
    fs += "/";
    fs += space_name(f.colorSpace);
  }
  for (const auto m : g_modes) {
    ms += ms.empty() ? "" : " ";
    ms += mode_name(m);
  }
  std::fprintf(stderr, "[vk-present] the window's surface: formats %s; present modes %s; SDR %s, HDR10 %s\n", fs.c_str(), ms.c_str(),
               format_name(g_sdrFormat.format), g_hdrOffered ? format_name(g_hdrFormat.format) : "not offered");
}

VkPresentModeKHR forced_mode() {
  if (vk_try("fifo"))  // (amd-0731: AURORA_VK_TRY's fifo: plain FIFO always, no mode switched at a present)
    return VK_PRESENT_MODE_FIFO_KHR;
  const char* v = SDL_getenv("AURORA_VK_PRESENT_MODE");  // (SDL's environment: the process's, and a test's SDL_setenv)
  if (v == nullptr || v[0] == '\0')
    return VK_PRESENT_MODE_MAX_ENUM_KHR;
  const std::string_view s{v};
  const VkPresentModeKHR m = s == "fifo"      ? VK_PRESENT_MODE_FIFO_KHR
                             : s == "relaxed" ? VK_PRESENT_MODE_FIFO_RELAXED_KHR
                             : s == "mailbox" ? VK_PRESENT_MODE_MAILBOX_KHR
                             : s == "immediate" ? VK_PRESENT_MODE_IMMEDIATE_KHR
                                                : VK_PRESENT_MODE_MAX_ENUM_KHR;
  return offered(m) ? m : VK_PRESENT_MODE_MAX_ENUM_KHR;
}

// gpu.cpp select_present_mode's choice, here
VkPresentModeKHR pick_mode(const Want& w) {
  if (const VkPresentModeKHR f = forced_mode(); f != VK_PRESENT_MODE_MAX_ENUM_KHR)
    return f;
  if (w.crt)
    return VK_PRESENT_MODE_FIFO_KHR;
  if (w.vrr)
    return !w.vrrFifo && offered(VK_PRESENT_MODE_IMMEDIATE_KHR) ? VK_PRESENT_MODE_IMMEDIATE_KHR : VK_PRESENT_MODE_FIFO_KHR;
  if (w.vsync)
    return offered(VK_PRESENT_MODE_FIFO_RELAXED_KHR) ? VK_PRESENT_MODE_FIFO_RELAXED_KHR : VK_PRESENT_MODE_FIFO_KHR;
  if (offered(VK_PRESENT_MODE_MAILBOX_KHR))
    return VK_PRESENT_MODE_MAILBOX_KHR;
  if (offered(VK_PRESENT_MODE_IMMEDIATE_KHR))
    return VK_PRESENT_MODE_IMMEDIATE_KHR;
  return VK_PRESENT_MODE_FIFO_KHR;
}

// (swapchain maintenance 1) the modes a swap chain made in `mode` can switch to at a present
std::vector<VkPresentModeKHR> switchable_with(VkPresentModeKHR mode) {
  std::vector<VkPresentModeKHR> out{mode};
  if (vk_try("fifo") || !g_dev.swapchainMaintenance1 || !g_surfaceMaint1 || !g_caps2 || g_fns.vkGetPhysicalDeviceSurfaceCapabilities2KHR == nullptr)
    return out;
  VkSurfacePresentModeEXT asked{VK_STRUCTURE_TYPE_SURFACE_PRESENT_MODE_EXT, nullptr, mode};
  const VkPhysicalDeviceSurfaceInfo2KHR info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR, &asked, g_surface};
  VkPresentModeKHR modes[8]{};
  VkSurfacePresentModeCompatibilityEXT compat{VK_STRUCTURE_TYPE_SURFACE_PRESENT_MODE_COMPATIBILITY_EXT};
  compat.presentModeCount = 8;
  compat.pPresentModes = modes;
  VkSurfaceCapabilities2KHR caps{VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR, &compat};
  if (g_fns.vkGetPhysicalDeviceSurfaceCapabilities2KHR(g_dev.phys, &info, &caps) != VK_SUCCESS)
    return out;
  for (uint32_t i = 0; i < compat.presentModeCount && i < 8; ++i)
    if (modes[i] != mode && offered(modes[i]))
      out.push_back(modes[i]);
  return out;
}

void destroy_views(Chain& c) {
  for (auto v : c.views)
    vkDestroyImageView(g_dev.dev, v, nullptr);
  for (auto s : c.rendered)
    vkDestroySemaphore(g_dev.dev, s, nullptr);
  for (auto s : c.acquiredOf)
    if (s != VK_NULL_HANDLE)
      g_spareAcquire.push_back(s);
  c.views.clear(), c.rendered.clear(), c.acquiredOf.clear(), c.images.clear();
}

// (a re-creation: the device's work done; no frame is submitted meanwhile, the caller's render worker is the one asking)
void idle() { device_wait_idle(g_dev); }  // (vk2's: under the one queue lock)

VkSemaphore new_semaphore() {
  const VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  VkSemaphore s = VK_NULL_HANDLE;
  vkCreateSemaphore(g_dev.dev, &info, nullptr, &s);
  return s;
}

void give_metadata() {
  if (!g_dev.hdrMetadata || g_fns.vkSetHdrMetadataEXT == nullptr || g_chain.swapchain == VK_NULL_HANDLE ||
      g_chain.space != VK_COLOR_SPACE_HDR10_ST2084_EXT || g_metaPeak <= 0.f)
    return;
  VkHdrMetadataEXT m{VK_STRUCTURE_TYPE_HDR_METADATA_EXT};
  m.displayPrimaryRed = {0.708f, 0.292f}, m.displayPrimaryGreen = {0.170f, 0.797f}, m.displayPrimaryBlue = {0.131f, 0.046f};
  m.whitePoint = {0.3127f, 0.3290f};
  m.maxLuminance = g_metaPeak, m.minLuminance = 0.f, m.maxContentLightLevel = g_metaPeak, m.maxFrameAverageLightLevel = g_metaPaper;
  g_fns.vkSetHdrMetadataEXT(g_dev.dev, 1, &g_chain.swapchain, &m);
  if (!g_metaGiven)
    std::fprintf(stderr, "[vk-present] HDR10 metadata (Rec. 2020, D65, peak and MaxCLL %.0f nits, MaxFALL %.0f): given (VK_EXT_hdr_metadata)\n",
                 g_metaPeak, g_metaPaper);
  g_metaGiven = true;
}

// (amdlog-1) a fence to hand the acquire: the ones given out looked at first (signalled: reset, free again); none: VK_NULL_HANDLE
VkFence nw_take() {
  NoWaitLog& n = g_nw;
  for (size_t i = 0; i < n.out.size();) {
    if (vkWaitForFences(g_dev.dev, 1, &n.out[i].fence, VK_TRUE, 0) == VK_SUCCESS) {
      vkResetFences(g_dev.dev, 1, &n.out[i].fence);
      n.free.push_back(n.out[i].fence);
      n.out.erase(n.out.begin() + static_cast<std::ptrdiff_t>(i));
      continue;
    }
    if (!n.out[i].counted)
      n.out[i].counted = true, ++n.stillHeld;
    ++i;
  }
  if (!n.free.empty()) {
    const VkFence f = n.free.back();
    n.free.pop_back();
    return f;
  }
  if (n.out.size() >= 8) {
    ++n.noFence;
    return VK_NULL_HANDLE;
  }
  const VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  VkFence f = VK_NULL_HANDLE;
  if (vkCreateFence(g_dev.dev, &fi, nullptr, &f) != VK_SUCCESS)
    ++n.noFence;
  return f;
}
double nw_ms(std::chrono::steady_clock::time_point a, std::chrono::steady_clock::time_point b) {
  return std::chrono::duration<double, std::milli>(b - a).count();
}
// (amdlog-1) the 10 s line
void nw_line() {
  NoWaitLog& n = g_nw;
  const auto now = std::chrono::steady_clock::now();
  if (n.since == std::chrono::steady_clock::time_point{})
    n.since = now;
  if (now - n.since < std::chrono::seconds(10))
    return;
  const auto pick = [](std::vector<double>& v, double& p50, double& most) {
    p50 = most = 0;
    if (v.empty())
      return;
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
    p50 = v[v.size() / 2];
    most = *std::max_element(v.begin(), v.end());
  };
  double a50, aMost, p50, pMost;
  pick(n.acquireMs, a50, aMost);
  pick(n.presentMs, p50, pMost);
  std::fprintf(stderr,
               "[vk-present] no present wait, the last 10 s: %llu acquires (%s): the acquire call p50 %.3f ms, most %.3f; %llu handed back "
               "an image not yet free (its fence unsignalled just after), %llu still not free at the next acquire, %llu with no fence "
               "to look; %llu presents: the present call p50 %.3f ms, most %.3f; %llu acquires found no image\n",
               static_cast<unsigned long long>(n.acquires), mode_name(g_presentMode), a50, aMost,
               static_cast<unsigned long long>(n.notFree), static_cast<unsigned long long>(n.stillHeld),
               static_cast<unsigned long long>(n.noFence), static_cast<unsigned long long>(n.presentMs.size()), p50, pMost,
               static_cast<unsigned long long>(n.failed));
  n.acquireMs.clear(), n.presentMs.clear();
  n.acquires = n.notFree = n.stillHeld = n.noFence = n.failed = 0;
  n.since = now;
}

// The swap chain (made again): the device's work done first (a re-creation is a settings change or a resize, never a frame's)
bool make_chain(const char* why) {
  VkSurfaceCapabilitiesKHR caps{};
  if (g_fns.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_dev.phys, g_surface, &caps) != VK_SUCCESS)
    return false;
  read_offer(false);
  VkExtent2D extent = caps.currentExtent;
  if (extent.width == UINT32_MAX) {
    extent.width = std::clamp(g_width, caps.minImageExtent.width, caps.maxImageExtent.width);
    extent.height = std::clamp(g_height, caps.minImageExtent.height, caps.maxImageExtent.height);
  }
  if (extent.width == 0 || extent.height == 0)
    return false;  // (minimised: nothing to make until the window has pixels again)
  Want w;
  {
    std::lock_guard lock{g_wantLock};
    g_want = g_wantNew;
    g_wantChanged = false;
    w = g_want;
  }
  const bool hdr = w.hdr && g_hdrOffered && g_colorspaceExt;
  const VkSurfaceFormatKHR sf = hdr ? g_hdrFormat : g_sdrFormat;
  const VkPresentModeKHR mode = pick_mode(w);
  uint32_t images = std::max(3u, caps.minImageCount);
  if (caps.maxImageCount != 0)
    images = std::min(images, caps.maxImageCount);
  VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  usage |= caps.supportedUsageFlags & (VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
  const VkCompositeAlphaFlagBitsKHR alpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) != 0
                                                ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                                : static_cast<VkCompositeAlphaFlagBitsKHR>(caps.supportedCompositeAlpha & -caps.supportedCompositeAlpha);

  const std::vector<VkPresentModeKHR> switchable = switchable_with(mode);
  VkSwapchainPresentModesCreateInfoEXT modesInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODES_CREATE_INFO_EXT};
  modesInfo.presentModeCount = static_cast<uint32_t>(switchable.size());
  modesInfo.pPresentModes = switchable.data();
  VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  info.pNext = switchable.size() > 1 ? &modesInfo : nullptr;
  info.surface = g_surface;
  info.minImageCount = images;
  info.imageFormat = sf.format;
  info.imageColorSpace = sf.colorSpace;
  info.imageExtent = extent;
  info.imageArrayLayers = 1;
  info.imageUsage = usage;
  info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  info.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0 ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                                                                                               : caps.currentTransform;
  info.compositeAlpha = alpha;
  info.presentMode = mode;
  info.clipped = VK_TRUE;
  info.oldSwapchain = g_chain.swapchain;

  const auto t0 = SDL_GetTicksNS();
  idle();
  VkSwapchainKHR made = VK_NULL_HANDLE;
  const VkResult r = g_fns.vkCreateSwapchainKHR(g_dev.dev, &info, nullptr, &made);
  destroy_views(g_chain);
  if (g_chain.swapchain != VK_NULL_HANDLE)
    g_fns.vkDestroySwapchainKHR(g_dev.dev, g_chain.swapchain, nullptr);
  g_chain.swapchain = VK_NULL_HANDLE;
  if (r != VK_SUCCESS) {
    std::fprintf(stderr, "[vk-present] the swap chain could not be made (%s): vkCreateSwapchainKHR %d\n", why, static_cast<int>(r));
    return false;
  }
  g_chain.swapchain = made;
  g_chain.format = sf.format, g_chain.space = sf.colorSpace, g_chain.extent = extent, g_chain.mode = mode;
  g_chain.switchable = switchable;
  g_chain.readable = (usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
  g_chain.outOfDate = false;
  g_presentMode = mode;
  uint32_t n = 0;
  g_fns.vkGetSwapchainImagesKHR(g_dev.dev, made, &n, nullptr);
  g_chain.images.resize(n);
  g_fns.vkGetSwapchainImagesKHR(g_dev.dev, made, &n, g_chain.images.data());
  for (uint32_t i = 0; i < n; ++i) {
    VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    v.image = g_chain.images[i];
    v.viewType = VK_IMAGE_VIEW_TYPE_2D;
    v.format = sf.format;
    v.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view = VK_NULL_HANDLE;
    vkCreateImageView(g_dev.dev, &v, nullptr, &view);
    g_chain.views.push_back(view);
    g_chain.rendered.push_back(new_semaphore());
    g_chain.acquiredOf.push_back(VK_NULL_HANDLE);
  }
  g_made.fetch_add(1, std::memory_order_relaxed);
  g_metaGiven = false;
  give_metadata();
  std::string sw;
  for (size_t i = 1; i < switchable.size(); ++i)
    sw += std::string(i > 1 ? " " : "") + mode_name(switchable[i]);
  std::fprintf(stderr, "[vk-present] swap chain %llu (%s): %ux%u %s/%s, %u images, %s%s%s; %.1f ms\n",
               static_cast<unsigned long long>(g_made.load()), why, extent.width, extent.height, format_name(sf.format),
               space_name(sf.colorSpace), n, mode_name(mode), sw.empty() ? "" : ", switchable at a present to ", sw.c_str(),
               static_cast<double>(SDL_GetTicksNS() - t0) / 1e6);
  if (!g_dev.presentWait)  // (amdlog-1: what a Radeon's driver offers the swap chain, beside the line above)
    std::fprintf(stderr, "[vk-present] no present wait on this device: the surface's image count least %u, most %u (we made %u, %s); "
                 "composite alpha offered 0x%x (taken 0x%x); transform now 0x%x (offered 0x%x); usage offered 0x%x\n",
                 caps.minImageCount, caps.maxImageCount, n, mode_name(mode), static_cast<unsigned>(caps.supportedCompositeAlpha),
                 static_cast<unsigned>(alpha), static_cast<unsigned>(caps.currentTransform),
                 static_cast<unsigned>(caps.supportedTransforms), static_cast<unsigned>(caps.supportedUsageFlags));
  if (w.hdr && !hdr)
    std::fprintf(stderr, "[vk-present] HDR asked, the swap chain is SDR: %s\n",
                 !g_colorspaceExt ? "the instance has no VK_EXT_swapchain_colorspace" : "the surface offers no HDR10 (A2B10G10R10 in ST.2084)");
  return true;
}
} // namespace

const Fns& fns() noexcept { return g_fns; }

const char* mode_name(VkPresentModeKHR m) noexcept {
  switch (m) {
  case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
  case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
  case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
  case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
  case VK_PRESENT_MODE_SHARED_DEMAND_REFRESH_KHR: return "SHARED_DEMAND";
  case VK_PRESENT_MODE_SHARED_CONTINUOUS_REFRESH_KHR: return "SHARED_CONTINUOUS";
  default: return "other";
  }
}

std::vector<const char*> instance_extensions() {
  uint32_t n = 0;
  vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
  std::vector<VkExtensionProperties> listed(n);
  vkEnumerateInstanceExtensionProperties(nullptr, &n, listed.data());
  listed.resize(n);
  std::vector<const char*> out;
  const auto add = [&](const char* name) {
    if (has(listed, name))
      out.push_back(name);
  };
  add(VK_KHR_SURFACE_EXTENSION_NAME);
#ifdef _WIN32
  add(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
#elif defined(__ANDROID__)
  add(VK_KHR_ANDROID_SURFACE_EXTENSION_NAME);
#elif defined(__linux__)
  add(VK_KHR_XLIB_SURFACE_EXTENSION_NAME);
  add(VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME);
#endif
  return out;
}

VkSurfaceKHR make_surface(const Instance& in, SDL_Window* window, void* hostWindow) {
  const VkInstance instance = in.inst;
  load_instance(instance);
  g_colorspaceExt = in.colorspace, g_caps2 = in.surfaceCaps2, g_surfaceMaint1 = in.surfaceMaintenance1;
  const auto gipa = vkGetInstanceProcAddr;
  VkSurfaceKHR s = VK_NULL_HANDLE;
  VkResult r = VK_ERROR_INITIALIZATION_FAILED;
  const char* how = "no window";
  const auto props = window != nullptr ? SDL_GetWindowProperties(window) : 0;
#ifdef _WIN32
  VkWin32SurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
  info.hinstance = GetModuleHandleW(nullptr);
  info.hwnd = static_cast<HWND>(hostWindow);
  if (info.hwnd == nullptr && window != nullptr)
    info.hwnd = static_cast<HWND>(SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
  const auto create = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(gipa(instance, "vkCreateWin32SurfaceKHR"));
  if (info.hwnd != nullptr && create != nullptr)
    r = create(instance, &info, nullptr, &s), how = hostWindow != nullptr ? "the host's window (win32)" : "the SDL window (win32)";
#elif defined(__ANDROID__)
  (void)hostWindow;  // (Android: always SDL's own window, its ANativeWindow)
  VkAndroidSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
  info.window = static_cast<ANativeWindow*>(SDL_GetPointerProperty(props, SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr));
  const auto create = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(gipa(instance, "vkCreateAndroidSurfaceKHR"));
  if (create != nullptr && info.window != nullptr)
    r = create(instance, &info, nullptr, &s), how = "the SDL window (android)";
#elif defined(__linux__)
  const char* driver = SDL_GetCurrentVideoDriver();
  if (driver != nullptr && std::strcmp(driver, "wayland") == 0 && window != nullptr) {
    VkWaylandSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR};
    info.display = static_cast<wl_display*>(SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr));
    info.surface = static_cast<wl_surface*>(SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr));
    const auto create = reinterpret_cast<PFN_vkCreateWaylandSurfaceKHR>(gipa(instance, "vkCreateWaylandSurfaceKHR"));
    if (create != nullptr && info.display != nullptr && info.surface != nullptr)
      r = create(instance, &info, nullptr, &s), how = "the SDL window (wayland)";
  } else if (window != nullptr) {
    VkXlibSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR};
    info.dpy = static_cast<Display*>(SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr));
    info.window = static_cast<Window>(SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
    if (hostWindow != nullptr)
      info.window = static_cast<Window>(reinterpret_cast<uintptr_t>(hostWindow));  // (the host's X window, on SDL's connection)
    const auto create = reinterpret_cast<PFN_vkCreateXlibSurfaceKHR>(gipa(instance, "vkCreateXlibSurfaceKHR"));
    if (create != nullptr && info.dpy != nullptr && info.window != 0)
      r = create(instance, &info, nullptr, &s), how = hostWindow != nullptr ? "the host's window (xlib)" : "the SDL window (xlib)";
  }
#endif
  if (r != VK_SUCCESS) {
    std::fprintf(stderr, "[vk-present] the window's surface could not be made from %s: %d\n", how, static_cast<int>(r));
    return VK_NULL_HANDLE;
  }
  std::fprintf(stderr, "[vk-present] the window's surface made from %s\n", how);
  g_surface = s;
  return s;
}

bool start(const Dev& device, uint32_t width, uint32_t height, const Want& want) {
  g_dev = device;
  load_device(device.dev);
  g_width = width, g_height = height;
  {
    std::lock_guard lock{g_wantLock};
    g_wantNew = want;
  }
  // (a window the GPU cannot present to, an X server with no DRI3 such as Xvfb: making a swap chain there is invalid use, and RADV
  // then closed SDL's X connection, dawn/x11_present.hpp: none is made, every frame is drawn and not shown)
  VkBool32 can = VK_FALSE;
  if (g_surface == VK_NULL_HANDLE || vkGetPhysicalDeviceSurfaceSupportKHR(device.phys, device.qfam, g_surface, &can) != VK_SUCCESS ||
      can != VK_TRUE) {
    std::fprintf(stderr, "[vk-present] the GPU's queue cannot present to the window (an X server with no DRI3, e.g. Xvfb?): no swap "
                         "chain is made, every picture is drawn and not shown\n");
    return false;
  }
  read_offer(true);
  std::fprintf(stderr, "[vk-present] device: HDR metadata %s, present id/wait %s, swapchain maintenance 1 %s, colour spaces %s\n",
               device.hdrMetadata ? "yes" : "no", device.presentWait ? "yes" : "no", device.swapchainMaintenance1 ? "yes" : "no",
               g_colorspaceExt ? "yes" : "no");
  return make_chain("start");
}

void want(const Want& w) {
  std::lock_guard lock{g_wantLock};
  g_wantNew = w;
  g_wantChanged = true;
}

void resize(uint32_t width, uint32_t height) {
  g_width = width, g_height = height;
  g_resized.store(true, std::memory_order_release);
}

bool acquire(Frame& f) {
  if (g_surface == VK_NULL_HANDLE)
    return false;
  bool remake = g_chain.swapchain == VK_NULL_HANDLE || g_chain.outOfDate || g_resized.exchange(false, std::memory_order_acq_rel);
  const char* why = g_chain.swapchain == VK_NULL_HANDLE ? "none yet" : g_chain.outOfDate ? "out of date" : "resized";
  {
    std::lock_guard lock{g_wantLock};
    if (g_wantChanged) {
      const bool hdrNow = g_chain.space == VK_COLOR_SPACE_HDR10_ST2084_EXT;
      const bool hdrNew = g_wantNew.hdr && g_hdrOffered && g_colorspaceExt;
      const VkPresentModeKHR newMode = pick_mode(g_wantNew);
      if (hdrNow != hdrNew) {
        remake = true, why = "HDR changed";
      } else if (newMode != g_presentMode) {
        if (std::find(g_chain.switchable.begin(), g_chain.switchable.end(), newMode) != g_chain.switchable.end()) {
          std::fprintf(stderr, "[vk-present] present mode %s -> %s at the next present (no re-creation)\n", mode_name(g_presentMode),
                       mode_name(newMode));
          g_presentMode = newMode;  // (swapchain maintenance 1: the next present says it)
          g_want = g_wantNew;
          g_wantChanged = false;
        } else {
          remake = true, why = "present mode changed";
        }
      } else {
        g_want = g_wantNew;
        g_wantChanged = false;
      }
    }
  }
  if (remake && !make_chain(why))
    return false;
  for (int attempt = 0; attempt < 2; ++attempt) {
    VkSemaphore sem = VK_NULL_HANDLE;
    if (!g_spareAcquire.empty()) {
      sem = g_spareAcquire.back();
      g_spareAcquire.pop_back();
    } else {
      sem = new_semaphore();
    }
    uint32_t index = 0;
    // (bounded, main 11-25: no present path may hold the render worker; a refresh at FIFO waits at most a few ms here. A window that
    // gives no image in 250 ms (hidden, covered, a compositor that holds them) is a frame not shown, its hooks run all the same)
    constexpr uint64_t AcquireTimeoutNs = 250'000'000;
    // (amdlog-1) without present wait only: a fence only looked at, the call timed (logged; NoWaitLog above)
    const bool look = !g_dev.presentWait;
    const VkFence fence = look ? nw_take() : VK_NULL_HANDLE;
    const auto a0 = look ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const VkResult r = g_fns.vkAcquireNextImageKHR(g_dev.dev, g_chain.swapchain, AcquireTimeoutNs, sem, fence, &index);
    if (r == VK_ERROR_DEVICE_LOST)  // (lost-1: said, the renderer stopped for the run; lost.hpp)
      lost::failed("vkAcquireNextImageKHR", r, __FILE__, __LINE__, "the swap chain's acquire");
    if (look) {
      NoWaitLog& n = g_nw;
      n.acquireMs.push_back(nw_ms(a0, std::chrono::steady_clock::now()));
      ++n.acquires;
      if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        ++n.failed;
        if (fence != VK_NULL_HANDLE)
          n.free.push_back(fence);  // (an acquire that failed or timed out signals nothing)
      } else if (fence != VK_NULL_HANDLE) {
        if (vkWaitForFences(g_dev.dev, 1, &fence, VK_TRUE, 0) == VK_SUCCESS) {  // (a look: timeout 0)
          vkResetFences(g_dev.dev, 1, &fence);
          n.free.push_back(fence);
        } else {
          ++n.notFree;
          n.out.push_back({fence, false});
        }
      }
      nw_line();
    }
    if (r == VK_TIMEOUT || r == VK_NOT_READY) {
      static std::atomic<uint64_t> s_timeouts{0};
      if (s_timeouts.fetch_add(1, std::memory_order_relaxed) % 600 == 0)
        std::fprintf(stderr, "[vk-present] no swap chain image within 250 ms (%llu times): the frame not shown\n",
                     static_cast<unsigned long long>(s_timeouts.load()));
      g_spareAcquire.push_back(sem);  // (not signalled)
      return false;
    }
    if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
      if (r == VK_SUBOPTIMAL_KHR)
        g_chain.outOfDate = true;  // (drawn and presented now; made again at the next acquire)
      // the image's last acquire semaphore was waited on by its last frame's submit, done before that frame's present let the
      // image come back: free for another acquire
      if (g_chain.acquiredOf[index] != VK_NULL_HANDLE)
        g_spareAcquire.push_back(g_chain.acquiredOf[index]);
      g_chain.acquiredOf[index] = sem;
      f.image = g_chain.images[index];
      f.view = g_chain.views[index];
      f.format = g_chain.format;
      f.space = g_chain.space;
      f.extent = g_chain.extent;
      f.index = index;
      f.acquired = sem;
      f.rendered = g_chain.rendered[index];
      f.hdr10 = g_chain.space == VK_COLOR_SPACE_HDR10_ST2084_EXT;
      f.readable = g_chain.readable;
      f.presentId = 0;
      return true;
    }
    g_spareAcquire.push_back(sem);  // (not signalled: an acquire that failed signals nothing)
    if (r != VK_ERROR_OUT_OF_DATE_KHR || !make_chain("out of date at acquire"))
      return false;
  }
  return false;
}

VkResult present(Frame& f) {
  VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  info.waitSemaphoreCount = 1;
  info.pWaitSemaphores = &f.rendered;
  info.swapchainCount = 1;
  info.pSwapchains = &g_chain.swapchain;
  info.pImageIndices = &f.index;
  const void** tail = &info.pNext;
  VkPresentIdKHR id{VK_STRUCTURE_TYPE_PRESENT_ID_KHR};
  if (g_dev.presentId) {
    f.presentId = ++g_presentId;
    id.swapchainCount = 1;
    id.pPresentIds = &g_presentId;
    *tail = &id;
    tail = &id.pNext;
  }
  VkSwapchainPresentModeInfoEXT modeInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_EXT};
  if (g_chain.switchable.size() > 1) {
    modeInfo.swapchainCount = 1;
    modeInfo.pPresentModes = &g_presentMode;
    *tail = &modeInfo;
    tail = &modeInfo.pNext;
  }
  const bool look = !g_dev.presentWait;  // (amdlog-1: the present call timed, logged only)
  const auto p0 = look ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  const VkResult r = vk::present(g_dev, info);  // (the one queue lock every submit takes)
  if (r == VK_ERROR_DEVICE_LOST)  // (lost-1: said after the queue lock; lost.hpp)
    lost::failed("vkQueuePresentKHR", r, __FILE__, __LINE__, "the present");
  if (look)
    g_nw.presentMs.push_back(nw_ms(p0, std::chrono::steady_clock::now()));
  if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR)
    g_chain.outOfDate = true;
  return r;
}

bool wait_shown(uint64_t id, uint64_t timeoutNs) {
  if (!g_dev.presentWait || g_fns.vkWaitForPresentKHR == nullptr || id == 0 || g_chain.swapchain == VK_NULL_HANDLE)
    return false;
  return g_fns.vkWaitForPresentKHR(g_dev.dev, g_chain.swapchain, id, timeoutNs) == VK_SUCCESS;
}

const Dev& device() noexcept { return g_dev; }
VkPresentModeKHR mode() noexcept { return g_presentMode; }
bool hdr10_offered() noexcept { return g_hdrOffered && g_colorspaceExt; }
bool hdr10_on() noexcept { return g_chain.space == VK_COLOR_SPACE_HDR10_ST2084_EXT; }
VkExtent2D extent() noexcept { return g_chain.extent; }
uint64_t made_count() noexcept { return g_made.load(std::memory_order_relaxed); }

void hdr_metadata(float peakNits, float paperNits) {
  if (peakNits == g_metaPeak && paperNits == g_metaPaper && g_metaGiven)
    return;
  g_metaPeak = peakNits, g_metaPaper = paperNits;
  g_metaGiven = false;
  give_metadata();
}

void stop() {
  if (g_dev.dev != VK_NULL_HANDLE) {
    idle();
    destroy_views(g_chain);
    if (g_chain.swapchain != VK_NULL_HANDLE)
      g_fns.vkDestroySwapchainKHR(g_dev.dev, g_chain.swapchain, nullptr);
    for (auto s : g_spareAcquire)
      vkDestroySemaphore(g_dev.dev, s, nullptr);
    for (auto f : g_nw.free)  // (amdlog-1: the free ones; one never signalled is left: the presentation engine may still signal it)
      g_fns.vkDestroyFence(g_dev.dev, f, nullptr);
    g_nw.free.clear();
  }
  g_spareAcquire.clear();
  g_chain = {};
  if (g_surface != VK_NULL_HANDLE && g_fns.vkDestroySurfaceKHR != nullptr)
    g_fns.vkDestroySurfaceKHR(g_instance, g_surface, nullptr);
  g_surface = VK_NULL_HANDLE;
  g_dev = {};
}
} // namespace aurora::vk::swapchain
