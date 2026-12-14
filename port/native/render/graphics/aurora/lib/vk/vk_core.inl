// THE VULKAN DEVICE CORE (render1-vk1's vk_bench device, moved here by render1-vk2 for the renderer's own Vulkan backend): a
// Vulkan 1.3 device, whole pipelines (gpu-1 piece 3: no graphics pipeline libraries; the colour blend, the write masks and the
// sample count each pipeline's own, the rest of the state dynamic), buffers, images and barriers. The loader is opened at run time; every entry point is fetched by name. Included inside an
// anonymous namespace by its two users (tests/vk_bench/vk_device.inl, lib/vk/vk.cpp), each defining VK_TAG (its log lines'
// tag) and VK_OUT (the stream of its information lines) first; <vulkan/vulkan.h> with VK_NO_PROTOTYPES before it.
#include "core_types.inl"
#ifndef VK_DEF
#define VK_DEF(...) = __VA_ARGS__
#endif
// (amd-0731) whether make_device answers as the reports' Radeons do (AURORA_VK_TRY's asamd: lib/vk/device.cpp defines it; the
// bench: never)
#ifndef VK_AS_AMD
#define VK_AS_AMD() false
#endif
// (intel-1) a test's limits in place of probed device `p`'s (lib/vk/device.cpp: layout_limits.cpp's AURORA_TEST_LIMITS; the bench:
// none), and the device made (`d`, of probe `p`: the layouts' check is installed before any layout is made)
#ifndef VK_LIMITS_AS
#define VK_LIMITS_AS(p)
#endif
#ifndef VK_TRY_ROBUST  // (lost-1: AURORA_VK_TRY's robust in the renderer; the bench: off. amd-6: by the driver's id)
#define VK_TRY_ROBUST(driverId) false
#endif
#ifndef VK_DEVICE_MADE
#define VK_DEVICE_MADE(d, p)
#endif
// (amd-6) AURORA_VK_TRY's addrmap in the renderer (addrmap.hpp: the GPU addresses of our memory, told by the driver); the bench: off
#ifndef VK_ADDRMAP_INSTANCE
#define VK_ADDRMAP_INSTANCE() false
#define VK_INSTANCE_MADE(inst, debugUtils)
#define VK_ADDRMAP_DEVICE(phys, listed, feature) false
#endif
#define VKB_DECL(n) PFN_##n n = nullptr;
VKB_FNS(VKB_DECL)
VKB_IFNS(VKB_DECL)
VKB_DFNS(VKB_DECL)
VKB_XFNS(VKB_DECL)
PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;

bool open_loader() {
#ifdef _WIN32
  HMODULE m = LoadLibraryA("vulkan-1.dll");
  if (m == nullptr)
    return false;
  vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(m, "vkGetInstanceProcAddr"));
#else
  void* m = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
  if (m == nullptr)
    m = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);  // (Android's loader has no .1)
  if (m == nullptr)
    return false;
  vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(m, "vkGetInstanceProcAddr"));
#endif
  if (vkGetInstanceProcAddr == nullptr)
    return false;
#define VKB_G(n) n = reinterpret_cast<PFN_##n>(vkGetInstanceProcAddr(nullptr, #n));
  VKB_FNS(VKB_G)
  return vkCreateInstance != nullptr;
}

// (lost-1) VK_FAILED(call text, result, line): the includer's answer to a failed call (the renderer's: lost.cpp failed, which
// never ends the process); the bench's default: the line and exit 3
#ifndef VK_FAILED
#define VK_FAILED(text, r, line)                                                                   \
  do {                                                                                             \
    std::fprintf(stderr, VK_TAG ": %s failed: %d (line %d)\n", text, static_cast<int>(r), line); \
    std::exit(3);                                                                                  \
  } while (0)
#endif
#define VKCHECK(x)                  \
  do {                              \
    const VkResult r_ = (x);        \
    if (r_ != VK_SUCCESS)           \
      VK_FAILED(#x, r_, __LINE__);  \
  } while (0)


bool has_ext(const std::vector<VkExtensionProperties>& e, const char* n) {
  for (const auto& x : e)
    if (std::strcmp(x.extensionName, n) == 0)
      return true;
  return false;
}

// THE INSTANCE (render1-vk2): `wanted` (SDL_Vulkan_GetInstanceExtensions' list; none headless) and, where listed, the optional
// present extensions (Instance's flags)
// (amd-0731) `colorspace` false (AURORA_VK_TRY's sdrsafe): VK_EXT_swapchain_colorspace not enabled, so the surface lists sRGB only
Instance make_instance(const std::vector<const char*>& wanted, bool colorspace VK_DEF(true)) {
  Instance r;
  uint32_t n = 0;
  vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
  std::vector<VkExtensionProperties> e(n);
  vkEnumerateInstanceExtensionProperties(nullptr, &n, e.data());
  std::vector<const char*> on = wanted;
  const auto opt = [&](const char* name, bool& flag) {
    if (has_ext(e, name))
      on.push_back(name), flag = true;
  };
  if (!wanted.empty()) {
    if (colorspace)
      opt(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME, r.colorspace);
    opt(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME, r.surfaceCaps2);
    if (r.surfaceCaps2)
      opt(VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME, r.surfaceMaintenance1);
  }
  // (obs-win-1) the layers the loader offers: the game enables none itself, but an implicit layer (a capture hook such as OBS's
  // VK_LAYER_OBS_HOOK, an overlay: Steam's, Overwolf's, ReShade's ...) loads into the process by itself; said once for support
  {
    uint32_t ln = 0;
    std::string names;
    if (vkEnumerateInstanceLayerProperties != nullptr && vkEnumerateInstanceLayerProperties(&ln, nullptr) == VK_SUCCESS && ln > 0) {
      std::vector<VkLayerProperties> lp(ln);
      if (vkEnumerateInstanceLayerProperties(&ln, lp.data()) == VK_SUCCESS)
        for (uint32_t i = 0; i < ln; ++i)
          names += std::string(i ? ", " : "") + lp[i].layerName;
    }
    std::fprintf(stderr, VK_TAG ": Vulkan layers the loader offers (the game asks for none; implicit ones, overlays and capture hooks, "
                         "load by themselves): %u%s%s\n", ln, ln ? ": " : "", names.c_str());
  }
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = VK_TAG;
  app.apiVersion = VK_API_VERSION_1_3;
  VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ic.pApplicationInfo = &app;
  bool debugUtils = false;  // (amd-6: AURORA_VK_TRY addrmap)
  if (VK_ADDRMAP_INSTANCE() && has_ext(e, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
    on.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME), debugUtils = true;
  ic.enabledExtensionCount = static_cast<uint32_t>(on.size()), ic.ppEnabledExtensionNames = on.data();
  VKCHECK(vkCreateInstance(&ic, nullptr, &r.inst));
  VK_INSTANCE_MADE(r.inst, debugUtils);
  (void)debugUtils;
  return r;
}

// (render1-vk96) the first requirement the device lacked, in words (empty: met, or not asked yet)
std::string g_unmet;
const char* unmet_requirement() noexcept { return g_unmet.empty() ? nullptr : g_unmet.c_str(); }

// (hotfix-071c) WHAT make_device READS OF A DEVICE: its properties, extensions and features, read for every device (each is
// checked against the one list, first_unmet, for the choice) and kept for the one made. Filled in place: its query chains point
// into it, so it is never copied or moved.
struct Probe {
  VkPhysicalDevice phys = VK_NULL_HANDLE;
  VkPhysicalDeviceDriverProperties drv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
  VkPhysicalDeviceSubgroupProperties sgP{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
  // (intel-1) the update-after-bind limits the texture table's set counts against (not Vulkan12Properties: it may not be chained
  // with the driver properties above)
  VkPhysicalDeviceDescriptorIndexingProperties diP{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES};
  VkPhysicalDevicePushDescriptorPropertiesKHR pushP{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PUSH_DESCRIPTOR_PROPERTIES_KHR};
  VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
  std::vector<VkExtensionProperties> exts;
  bool presents = false;  // a graphics queue family presents to the window's surface (no surface: true)
  VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
  VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
  Probe() = default;
  Probe(const Probe&) = delete;
  Probe& operator=(const Probe&) = delete;
};

void probe_device(Probe& p, VkPhysicalDevice phys, VkSurfaceKHR surface) {
  p.phys = phys;
  uint32_t en = 0;
  vkEnumerateDeviceExtensionProperties(phys, nullptr, &en, nullptr);
  p.exts.resize(en);
  vkEnumerateDeviceExtensionProperties(phys, nullptr, &en, p.exts.data());
  p.exts.resize(en);
  // (a struct of an extension the device lacks is left out of the query)
  p.p2.pNext = &p.drv;
  p.drv.pNext = &p.sgP;
  p.sgP.pNext = &p.diP;
  void** ptail = &p.diP.pNext;
  if (has_ext(p.exts, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME))
    *ptail = &p.pushP;
  vkGetPhysicalDeviceProperties2(phys, &p.p2);
  VK_LIMITS_AS(p);
  void** tail = &p.f2.pNext;
  const auto chain = [&](auto& s) {
    *tail = &s;
    tail = &s.pNext;
  };
  chain(p.v13);
  chain(p.v12);
  vkGetPhysicalDeviceFeatures2(phys, &p.f2);
  p.presents = surface == VK_NULL_HANDLE;
  if (!p.presents) {
    uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qf(qn);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qn, qf.data());
    for (uint32_t q = 0; q < qn && !p.presents; ++q) {
      VkBool32 can = VK_FALSE;
      if ((qf[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0)
        vkGetPhysicalDeviceSurfaceSupportKHR(phys, q, surface, &can);
      p.presents = can == VK_TRUE;
    }
  }
}

// (render1-vk96) WHAT THE RENDERER REQUIRES OF THE GPU AND ITS DRIVER: THE ONE LIST (requirements.hpp, since intel-1 a function of
// plain facts, tested with made-up devices). A device without one of them is not made: the first missing one is named
// (unmet_requirement(): the start's message to the player) and an empty Dev is returned, so the start fails cleanly (core.cpp
// start, the host's message) instead of a broken picture or a crash.
// (hotfix-071c) A function of the device: the first requirement it lacks, nullptr when it meets them all (`count`: the list's
// length). make_device's choice (gpu < 0) checks every device with it.
const char* first_unmet(const Probe& p, VkSurfaceKHR surface, std::size_t* count = nullptr, std::string* list = nullptr) {
  // AURORA_TEST_UNMET=1 (a test of the start's message): multi-draw indirect counted as missing
  const bool testUnmet = std::getenv("AURORA_TEST_UNMET") != nullptr && std::getenv("AURORA_TEST_UNMET")[0] == '1';
  ::aurora::vk::req::DeviceFacts f;
  f.api13 = p.p2.properties.apiVersion >= VK_API_VERSION_1_3;
  f.dynamicRendering = p.v13.dynamicRendering != VK_FALSE;
  f.synchronization2 = p.v13.synchronization2 != VK_FALSE;
  f.demote = p.v13.shaderDemoteToHelperInvocation != VK_FALSE;
  f.presents = surface == VK_NULL_HANDLE || has_ext(p.exts, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
  f.arrayDynamicIndexing = p.f2.features.shaderSampledImageArrayDynamicIndexing != VK_FALSE;
  f.sampledImageUpdateAfterBind = p.v12.descriptorBindingSampledImageUpdateAfterBind != VK_FALSE;
  f.uabStageSampledImages = p.diP.maxPerStageDescriptorUpdateAfterBindSampledImages;
  f.uabSetSampledImages = p.diP.maxDescriptorSetUpdateAfterBindSampledImages;
  f.uabStageResources = p.diP.maxPerStageUpdateAfterBindResources;
  f.multiDrawIndirect = p.f2.features.multiDrawIndirect != VK_FALSE && !testUnmet;
  f.drawIndirectFirstInstance = p.f2.features.drawIndirectFirstInstance != VK_FALSE;
  f.dualSourceBlend = p.f2.features.dualSrcBlend != VK_FALSE && p.p2.properties.limits.maxFragmentDualSrcAttachments >= 1;
  if (list == nullptr)
    return ::aurora::vk::req::first_unmet(f, count);
  return ::aurora::vk::req::first_unmet(f, count, [](const char* what, bool met, void* u) {
    std::string& l = *static_cast<std::string*>(u);
    l += (l.empty() ? "" : "; ") + std::string(what) + (met ? " yes" : " NO");
  }, list);
}

const char* kind_name(VkPhysicalDeviceType t) {
  switch (t) {
  case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
    return "discrete GPU";
  case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
    return "integrated GPU";
  case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
    return "virtual GPU";
  case VK_PHYSICAL_DEVICE_TYPE_CPU:
    return "CPU";
  default:
    return "other";
  }
}

// (amd-0731) a dynamic state's name for the log (the ones the lists hold; else its number)
const char* dynamic_state_name(VkDynamicState s) {
  switch (s) {
  case VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY: return "PRIMITIVE_TOPOLOGY";
  case VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE: return "PRIMITIVE_RESTART_ENABLE";
  case VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT: return "VIEWPORT_WITH_COUNT";
  case VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT: return "SCISSOR_WITH_COUNT";
  case VK_DYNAMIC_STATE_CULL_MODE: return "CULL_MODE";
  case VK_DYNAMIC_STATE_FRONT_FACE: return "FRONT_FACE";
  case VK_DYNAMIC_STATE_DEPTH_BIAS: return "DEPTH_BIAS";
  case VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE: return "DEPTH_BIAS_ENABLE";
  case VK_DYNAMIC_STATE_RASTERIZER_DISCARD_ENABLE: return "RASTERIZER_DISCARD_ENABLE";
  case VK_DYNAMIC_STATE_LINE_WIDTH: return "LINE_WIDTH";
  case VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE: return "DEPTH_TEST_ENABLE";
  case VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE: return "DEPTH_WRITE_ENABLE";
  case VK_DYNAMIC_STATE_DEPTH_COMPARE_OP: return "DEPTH_COMPARE_OP";
  case VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE: return "DEPTH_BOUNDS_TEST_ENABLE";
  case VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE: return "STENCIL_TEST_ENABLE";
  case VK_DYNAMIC_STATE_STENCIL_OP: return "STENCIL_OP";
  case VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK: return "STENCIL_COMPARE_MASK";
  case VK_DYNAMIC_STATE_STENCIL_WRITE_MASK: return "STENCIL_WRITE_MASK";
  case VK_DYNAMIC_STATE_STENCIL_REFERENCE: return "STENCIL_REFERENCE";
  case VK_DYNAMIC_STATE_BLEND_CONSTANTS: return "BLEND_CONSTANTS";
  default: return "(other)";
  }
}

// THE DEVICE: on `instance` (null: a headless one of its own) and, with `surface`, a GPU and queue family that present to it, with
// VK_KHR_swapchain and the optional present extensions (Dev's flags). `gpu` < 0 (the game): every device is checked against the
// one list and the choice is choose_gpu's (gpu_choice.hpp: a discrete GPU that meets it, else an integrated one, ...); one log
// line a device (name, kind, presents, meets the requirements or the first it lacks) and one for the device used and why.
// `gpu` >= 0 (tests): that device, checked, no search.
Dev make_device(int gpu, VkInstance instance VK_DEF(VK_NULL_HANDLE), VkSurfaceKHR surface VK_DEF(VK_NULL_HANDLE)) {
  Dev d;
  d.inst = instance != VK_NULL_HANDLE ? instance : make_instance({}).inst;
#define VKB_I(n) n = reinterpret_cast<PFN_##n>(vkGetInstanceProcAddr(d.inst, #n));
  VKB_IFNS(VKB_I)
  uint32_t n = 0;
  vkEnumeratePhysicalDevices(d.inst, &n, nullptr);
  std::vector<VkPhysicalDevice> pds(n);
  vkEnumeratePhysicalDevices(d.inst, &n, pds.data());
  std::vector<Probe> probes(n);
  std::vector<::aurora::vk::GpuCandidate> cands(n);
  for (uint32_t i = 0; i < n; ++i) {
    Probe& p = probes[i];
    probe_device(p, pds[i], surface);
    const VkPhysicalDeviceProperties& pp = p.p2.properties;
    const char* unmet = first_unmet(p, surface);
    cands[i] = {pp.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? ::aurora::vk::GpuKind::Discrete
                : pp.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? ::aurora::vk::GpuKind::Integrated
                                                                          : ::aurora::vk::GpuKind::Other,
                p.presents, unmet};
    std::fprintf(VK_OUT, VK_TAG ": GPU %u: %s (%s, api %u.%u.%u, driver %s %s): %s; %s%s\n", i, pp.deviceName, kind_name(pp.deviceType),
                 VK_API_VERSION_MAJOR(pp.apiVersion), VK_API_VERSION_MINOR(pp.apiVersion), VK_API_VERSION_PATCH(pp.apiVersion),
                 p.drv.driverName, p.drv.driverInfo,
                 surface == VK_NULL_HANDLE ? "no window" : p.presents ? "can present to the window" : "cannot present to the window",
                 unmet != nullptr ? "lacks " : "meets the requirements", unmet != nullptr ? unmet : "");
  }
  int pick = gpu, named = -1;
  const char* why = "the device asked for";
  if (gpu < 0) {
    const ::aurora::vk::GpuChoice c = ::aurora::vk::choose_gpu(cands.data(), cands.size());
    pick = c.use, named = c.named, why = c.why;
  }
  const int at = pick >= 0 ? pick : named;  // (the device used, or the one whose lack the start's message names)
  if (at < 0 || at >= static_cast<int>(n)) {
    std::fprintf(stderr, VK_TAG ": no such GPU\n");
    g_unmet = "a graphics card with Vulkan (none was found)";
    return Dev{};
  }
  const char* deviceName = probes[at].p2.properties.deviceName;
  if (pick >= 0)
    std::fprintf(VK_OUT, VK_TAG ": using GPU %d (%s): %s\n", pick, deviceName, why);
  {  // (gpu-1) THE ONE LIST as this start reads it (requirements.hpp), each row met or not by the device used (or named)
    std::string list;
    std::size_t rows = 0;
    (void)first_unmet(probes[at], surface, &rows, &list);
    std::fprintf(VK_OUT, VK_TAG ": THE REQUIREMENTS (%zu, lib/vk/requirements.hpp) of GPU %d (%s): %s\n", rows, at, deviceName, list.c_str());
  }
  const char* lack = cands[at].unmet != nullptr ? cands[at].unmet : pick < 0 ? "presenting to the game's window" : nullptr;
  if (lack != nullptr) {
    std::fprintf(stderr, VK_TAG ": REQUIRED and missing on %s: %s (%s; the device is not made; the start fails with this named)\n",
                 deviceName, lack, why);
    g_unmet = std::string(lack) + " on " + deviceName;
    return Dev{};
  }
  Probe& pr = probes[pick];
  // (amd-0731) AURORA_VK_TRY's asamd: THE DEVICE ANSWERS AS THE REPORTS' RADEONS (RX 6650 XT / 6800 XT, AMD's Windows driver 26.11.2)
  // for every answer our code branches on, so this PC runs the same lists and state calls as those cards: present id + wait 0,
  // swapchain maintenance 1 0 (below). Their other answers equal what our path needs of any device (dual-source 1, non-uniform
  // indexing 1, ballot in the fragment stage 1) or are never branched on (the subgroup size, 64 there: printed only)
  const bool asAmd = VK_AS_AMD();
  if (asAmd)
    std::fprintf(VK_OUT, VK_TAG ": AURORA_VK_TRY asamd: the device answers as the reports' Radeons: present id + wait 0, swapchain "
                 "maintenance 1 0 (the subgroup size is not branched on)\n");
  d.phys = pr.phys;
  std::fprintf(VK_OUT, VK_TAG ": PIPELINES: every pipeline made whole (gpu-1: no graphics pipeline libraries on any card; driver id "
               "%d, \"%s\" \"%s\", version %u)\n", static_cast<int>(pr.drv.driverID), pr.drv.driverName, pr.drv.driverInfo,
               pr.p2.properties.driverVersion);
  vkGetPhysicalDeviceMemoryProperties(d.phys, &d.mem);
  d.props = pr.p2.properties;
  const std::vector<VkExtensionProperties>& exts = pr.exts;
  const auto& sgP = pr.sgP;
  const auto& v13 = pr.v13;
  const auto& v12 = pr.v12;
  const auto& f2 = pr.f2;
  void** tail = nullptr;
  const auto chain = [&](auto& s) {
    *tail = &s;
    tail = &s.pNext;
  };
  std::fprintf(VK_OUT, VK_TAG ": FEATURE dualSrcBlend %u (maxFragmentDualSrcAttachments %u); "
              "dynamicRendering %u synchronization2 %u\n", f2.features.dualSrcBlend,
              pr.p2.properties.limits.maxFragmentDualSrcAttachments, v13.dynamicRendering, v13.synchronization2);
  // (render1-vk38) the generated texts' texture arrays and the wave's record: the arrays' index (dynamic; non-uniform where the
  // driver has it) and the wave's operations in the fragment stage
  d.arrayDynamic = f2.features.shaderSampledImageArrayDynamicIndexing != VK_FALSE;
  d.arrayNonUniform = v12.shaderSampledImageArrayNonUniformIndexing != VK_FALSE;
  d.waveFragment = (sgP.supportedStages & VK_SHADER_STAGE_FRAGMENT_BIT) != 0 && (sgP.supportedOperations & VK_SUBGROUP_FEATURE_BALLOT_BIT) != 0;
  std::fprintf(VK_OUT, VK_TAG ": FEATURE sampled image arrays: dynamic indexing %u, non-uniform indexing %u; subgroup size %u, fragment stage %u, "
              "ballot %u, quad ops in all stages %u\n", d.arrayDynamic ? 1u : 0u, d.arrayNonUniform ? 1u : 0u, sgP.subgroupSize,
              (sgP.supportedStages & VK_SHADER_STAGE_FRAGMENT_BIT) != 0 ? 1u : 0u, (sgP.supportedOperations & VK_SUBGROUP_FEATURE_BALLOT_BIT) != 0 ? 1u : 0u,
              sgP.quadOperationsInAllStages);
  const VkPhysicalDeviceLimits& lim = pr.p2.properties.limits;
  std::size_t needed = 0;
  first_unmet(pr, surface, &needed);
  std::fprintf(VK_OUT, VK_TAG ": REQUIRED: all %zu met (texture table, update-after-bind: %u a stage / %u a set / %u resources a stage "
               "needed: the device %u / %u / %u; the plain limits, for the sets without it: %u / %u / %u, samplers %u a stage, storage "
               "buffers %u a stage)\n", needed, ::aurora::vk::req::kSampledImagesNeeded, ::aurora::vk::req::kSampledImagesNeeded,
               ::aurora::vk::req::kStageResourcesNeeded, pr.diP.maxPerStageDescriptorUpdateAfterBindSampledImages,
               pr.diP.maxDescriptorSetUpdateAfterBindSampledImages, pr.diP.maxPerStageUpdateAfterBindResources,
               lim.maxPerStageDescriptorSampledImages, lim.maxDescriptorSetSampledImages, lim.maxPerStageResources,
               lim.maxPerStageDescriptorSamplers, lim.maxPerStageDescriptorStorageBuffers);
  // the device: what the bench uses, of what is there
  // (gpu-1 piece 1) NO EXTENDED DYNAMIC STATE 2 OR 3 on any card: the colour blend, the write masks, the sample count, the logic op,
  // the sample mask and alpha to coverage are every pipeline's own, static (States, and each pipeline's blend: pipes::blend_key);
  // EDS2's states (depth bias enable, primitive restart, rasterizer discard) are core Vulkan 1.3
  VkPhysicalDeviceVulkan13Features v13E{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  v13E.dynamicRendering = VK_TRUE, v13E.synchronization2 = VK_TRUE;
  // glslang's SPIR-V 1.6 `discard` is OpDemoteToHelperInvocation (WGSL's discard is a demote too): core 1.3, but it must be enabled
  v13E.shaderDemoteToHelperInvocation = v13.shaderDemoteToHelperInvocation;
  VkPhysicalDeviceVulkan12Features v12E{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
  v12E.shaderSampledImageArrayNonUniformIndexing = v12.shaderSampledImageArrayNonUniformIndexing;
  v12E.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;  // (intel-1: required above; the texture table's set, sets.cpp)
  VkPhysicalDeviceFeatures2 f2E{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
  f2E.features.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
  f2E.features.multiDrawIndirect = VK_TRUE, f2E.features.drawIndirectFirstInstance = VK_TRUE;  // (render1-vk96: required above)
  f2E.features.dualSrcBlend = VK_TRUE;  // (gpu-1 piece 1: required, the U state's; the core logicOp feature not enabled: never used)
  // (render1-vk5) the game's textures: BC-compressed forms (CMPR) and anisotropic samplers, where the GPU has them
  f2E.features.textureCompressionBC = f2.features.textureCompressionBC;
  f2E.features.samplerAnisotropy = f2.features.samplerAnisotropy;
  // (render1-vk54) the overdraw count's queries (vk/hidden.hpp; an instrument, off by default)
  f2E.features.pipelineStatisticsQuery = f2.features.pipelineStatisticsQuery;
  f2E.features.occlusionQueryPrecise = f2.features.occlusionQueryPrecise;
  d.pipeStats = f2.features.pipelineStatisticsQuery != VK_FALSE, d.occlusionPrecise = f2.features.occlusionQueryPrecise != VK_FALSE;
  // (lost-1) AURORA_VK_TRY's robust (an experiment, never a default): robust buffer access and (1.3) robust image access where the
  // device has them, so an out-of-bounds read of a buffer or an image is defined instead of a fault: a lost device that goes away
  // with it was such a read
  // (amd-6) and ON BY DEFAULT ON AMD's OWN DRIVER (VK_DRIVER_ID_AMD_PROPRIETARY), a stop-gap: a player's RX 6650 XT lost the device
  // at every start of 0.7.51 and not with it; AURORA_VK_TRY norobust turns it off there (a test)
  if (VK_TRY_ROBUST(pr.drv.driverID)) {
    f2E.features.robustBufferAccess = f2.features.robustBufferAccess;
    v13E.robustImageAccess = v13.robustImageAccess;
    std::fprintf(VK_OUT, VK_TAG ": ROBUST ACCESS on (%s): robustBufferAccess %u, robustImageAccess %u (where the device has them)\n",
                 pr.drv.driverID == VK_DRIVER_ID_AMD_PROPRIETARY ? "AMD's own driver: the stop-gap, AURORA_VK_TRY norobust turns it off"
                                                                  : "AURORA_VK_TRY robust",
                 f2.features.robustBufferAccess, v13.robustImageAccess);
  }
  tail = &f2E.pNext;
  chain(v13E);
  chain(v12E);
  std::vector<const char*> on;
  if (has_ext(exts, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME))
    on.push_back(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME), d.pushDescriptor = true;
  // (render1-vk2, for vk3) PRESENTING: VK_KHR_swapchain, and where listed (and their features there) HDR metadata, present id +
  // present wait, swapchain maintenance 1
  VkPhysicalDevicePresentIdFeaturesKHR pidE{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
  VkPhysicalDevicePresentWaitFeaturesKHR pwE{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR};
  VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT smE{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT};
  if (surface != VK_NULL_HANDLE) {
    on.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME), d.swapchain = true;
    if (has_ext(exts, VK_EXT_HDR_METADATA_EXTENSION_NAME))
      on.push_back(VK_EXT_HDR_METADATA_EXTENSION_NAME), d.hdrMetadata = true;
    VkPhysicalDevicePresentIdFeaturesKHR pid{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
    VkPhysicalDevicePresentWaitFeaturesKHR pw{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR, &pid};
    VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT sm{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT, &pw};
    VkPhysicalDeviceFeatures2 q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &sm};
    vkGetPhysicalDeviceFeatures2(d.phys, &q);
    if (!asAmd && has_ext(exts, VK_KHR_PRESENT_ID_EXTENSION_NAME) && has_ext(exts, VK_KHR_PRESENT_WAIT_EXTENSION_NAME) && pid.presentId &&
        pw.presentWait) {
      pidE.presentId = VK_TRUE, pwE.presentWait = VK_TRUE;
      chain(pidE), chain(pwE);
      on.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME), on.push_back(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
      d.presentId = d.presentWait = true;
    }
    if (!asAmd && has_ext(exts, VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME) && sm.swapchainMaintenance1) {
      smE.swapchainMaintenance1 = VK_TRUE;
      chain(smE), on.push_back(VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME);
      d.swapchainMaintenance1 = true;
    }
    std::fprintf(VK_OUT, VK_TAG ": PRESENT swapchain 1, hdr metadata %d, present id + wait %d, swapchain maintenance 1 %d\n",
                 d.hdrMetadata ? 1 : 0, d.presentWait ? 1 : 0, d.swapchainMaintenance1 ? 1 : 0);
  }
  // (lost-1) VK_EXT_device_fault where the device offers it (its deviceFault alone, not the vendor's binary dump): at a lost device
  // the driver's description, the faulting addresses and the vendor's codes go to the log (lost.cpp)
  VkPhysicalDeviceFaultFeaturesEXT dfE{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT};
  if (has_ext(exts, VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) {
    VkPhysicalDeviceFaultFeaturesEXT df{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT};
    VkPhysicalDeviceFeatures2 q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &df};
    vkGetPhysicalDeviceFeatures2(d.phys, &q);
    if (df.deviceFault) {
      dfE.deviceFault = VK_TRUE;
      chain(dfE), on.push_back(VK_EXT_DEVICE_FAULT_EXTENSION_NAME);
      d.deviceFault = true;
    }
  }
  std::fprintf(VK_OUT, VK_TAG ": DEVICE FAULT REPORTS (VK_EXT_device_fault): %s\n",
               d.deviceFault ? "enabled (a lost device's cause is asked of the driver)" : has_ext(exts, VK_EXT_DEVICE_FAULT_EXTENSION_NAME)
                                                                                           ? "listed, its feature not offered"
                                                                                           : "not offered by this driver");
  // (amd-6) AURORA_VK_TRY addrmap: VK_EXT_device_address_binding_report where offered (the GPU addresses of our memory, addrmap.hpp)
  VkPhysicalDeviceAddressBindingReportFeaturesEXT abE{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ADDRESS_BINDING_REPORT_FEATURES_EXT};
  if (VK_ADDRMAP_DEVICE(d.phys, has_ext(exts, VK_EXT_DEVICE_ADDRESS_BINDING_REPORT_EXTENSION_NAME), abE))
    chain(abE), on.push_back(VK_EXT_DEVICE_ADDRESS_BINDING_REPORT_EXTENSION_NAME);
  uint32_t qn = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(d.phys, &qn, nullptr);
  std::vector<VkQueueFamilyProperties> qf(qn);
  vkGetPhysicalDeviceQueueFamilyProperties(d.phys, &qn, qf.data());
  for (uint32_t i = 0; i < qn; ++i) {
    VkBool32 can = surface == VK_NULL_HANDLE ? VK_TRUE : VK_FALSE;
    if (surface != VK_NULL_HANDLE && (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0)
      vkGetPhysicalDeviceSurfaceSupportKHR(d.phys, i, surface, &can);
    if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0 && can == VK_TRUE) {
      d.qfam = i;
      break;
    }
  }
  const float prio = 1.0f;
  VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  qc.queueFamilyIndex = d.qfam, qc.queueCount = 1, qc.pQueuePriorities = &prio;
  VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2E};
  dc.queueCreateInfoCount = 1, dc.pQueueCreateInfos = &qc;
  dc.enabledExtensionCount = static_cast<uint32_t>(on.size()), dc.ppEnabledExtensionNames = on.data();
  VKCHECK(vkCreateDevice(d.phys, &dc, nullptr, &d.dev));
#define VKB_D(n) n = reinterpret_cast<PFN_##n>(vkGetDeviceProcAddr(d.dev, #n));
  VKB_DFNS(VKB_D)
  VKB_XFNS(VKB_D)
  VK_DEVICE_MADE(d, pr);
  vkGetDeviceQueue(d.dev, d.qfam, 0, &d.queue);
  // THE DYNAMIC STATE (every state set per draw, as data), by the part of the pipeline it belongs to (dynAll: all of them)
  // (gpu-1 piece 2: no vertex input state: every text pulls its vertices from storage; each pipeline's vertex input is empty)
  d.dynVI = {VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY, VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE};
  d.dynPR = {VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT, VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT, VK_DYNAMIC_STATE_CULL_MODE,
             VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE,
             VK_DYNAMIC_STATE_RASTERIZER_DISCARD_ENABLE, VK_DYNAMIC_STATE_LINE_WIDTH};
  d.dynFS = {VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
             VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE, VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE, VK_DYNAMIC_STATE_STENCIL_OP,
             VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_STENCIL_REFERENCE};
  d.dynFO = {VK_DYNAMIC_STATE_BLEND_CONSTANTS};  // (gpu-1 piece 1: the blend, the masks and the sample count are the pipeline's own)
  for (const auto* v : {&d.dynVI, &d.dynPR, &d.dynFS, &d.dynFO})
    for (VkDynamicState s : *v)
      if (std::find(d.dynAll.begin(), d.dynAll.end(), s) == d.dynAll.end())
        d.dynAll.push_back(s);
  std::fprintf(VK_OUT, VK_TAG ": dynamic states: vertex input %zu, pre-raster %zu, fragment %zu, output %zu (%zu in all)\n", d.dynVI.size(),
              d.dynPR.size(), d.dynFS.size(), d.dynFO.size(), d.dynAll.size());
  {  // (amd-0731) the lists by name: one log settles which states a player's pipelines have dynamic
    std::string names;
    const char* part[4] = {"vertex input", "pre-raster", "fragment", "output"};
    int i = 0;
    for (const auto* v : {&d.dynVI, &d.dynPR, &d.dynFS, &d.dynFO}) {
      if (i != 0)
        names += "; ";
      names += std::string(part[i]) + ":";
      ++i;
      for (VkDynamicState s : *v)
        names += std::string(" ") + dynamic_state_name(s);
    }
    std::fprintf(VK_OUT, VK_TAG ": dynamic states by name: %s; static: the colour blend, the write masks and the sample count (each "
                 "pipeline's own), logic op (off, COPY), sample mask (all), alpha to coverage (off)\n",
                 names.c_str());
  }
  // THE ONE PIPELINE LAYOUT (the head's bindings: the same in every text)
  std::vector<VkDescriptorSetLayoutBinding> b0 = {{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
                                                  {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr}};
  std::vector<VkDescriptorSetLayoutBinding> b1 = {{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr}};
  // (render1-vk38: the GX maps as two arrays: binding 0 the 8 textures, binding 1 their 8 samplers; element n = GX map n)
  std::vector<VkDescriptorSetLayoutBinding> b2 = {{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                                                  {1, VK_DESCRIPTOR_TYPE_SAMPLER, 8, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
  const std::vector<VkDescriptorSetLayoutBinding>* bs[3] = {&b0, &b1, &b2};
  for (int i = 0; i < 3; ++i) {
    VkDescriptorSetLayoutCreateInfo sc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    sc.bindingCount = static_cast<uint32_t>(bs[i]->size()), sc.pBindings = bs[i]->data();
    VKCHECK(vkCreateDescriptorSetLayout(d.dev, &sc, nullptr, &d.sets[i]));
  }
  VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  lc.setLayoutCount = 3, lc.pSetLayouts = d.sets;
  VKCHECK(vkCreatePipelineLayout(d.dev, &lc, nullptr, &d.layout));
  return d;
}

// ---- the pipelines' state ----
// (amd-0731) THE STATIC STATE RULE: every static value a pipeline is given is the value set_state sets at a pass's start
// (blend off ONE/ZERO/ADD, every colour written, logic op off and COPY, 1 sample, the mask all ones, no coverage, no depth or stencil
// test with ALWAYS / KEEP and full masks, no bias, CCW, fill, no cull), never a zero that means something destructive: a driver
// that takes a static value where the state is dynamic (its fault, or a state we failed to set) then draws as a pass's start does.
// The viewport and scissor counts stay 0: with VIEWPORT_WITH_COUNT / SCISSOR_WITH_COUNT dynamic the specification requires 0.
struct States {  // the fixed parts each pipeline is given (the dynamic ones are the draw's)
  Formats f;
  VkPipelineColorBlendAttachmentState atts[4]{};
  VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  VkPipelineColorBlendAttachmentState att{};
  VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  explicit States(const Formats& formats = {}) : f(formats) {
    rendering.colorAttachmentCount = f.count, rendering.pColorAttachmentFormats = f.color, rendering.depthAttachmentFormat = f.depth;
    if (f.depth == VK_FORMAT_D32_SFLOAT_S8_UINT || f.depth == VK_FORMAT_D24_UNORM_S8_UINT)
      rendering.stencilAttachmentFormat = f.depth;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, ia.primitiveRestartEnable = VK_FALSE;
    rs.polygonMode = VK_POLYGON_MODE_FILL, rs.lineWidth = 1.0f, rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, rs.depthBiasEnable = VK_FALSE, rs.rasterizerDiscardEnable = VK_FALSE;
    ms.rasterizationSamples = static_cast<VkSampleCountFlagBits>(f.samples < 1 ? 1u : f.samples);  // (gpu-1: the pipeline's own)
    ms.pSampleMask = nullptr, ms.alphaToCoverageEnable = VK_FALSE, ms.alphaToOneEnable = VK_FALSE, ms.sampleShadingEnable = VK_FALSE;
    ds.depthTestEnable = VK_FALSE, ds.depthWriteEnable = VK_FALSE, ds.depthCompareOp = VK_COMPARE_OP_ALWAYS;
    ds.depthBoundsTestEnable = VK_FALSE, ds.minDepthBounds = 0.0f, ds.maxDepthBounds = 1.0f, ds.stencilTestEnable = VK_FALSE;
    ds.front = {VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_COMPARE_OP_ALWAYS, 0xFF, 0xFF, 0};
    ds.back = ds.front;
    att.blendEnable = VK_FALSE, att.colorWriteMask = 0xF;
    att.srcColorBlendFactor = VK_BLEND_FACTOR_ONE, att.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO, att.colorBlendOp = VK_BLEND_OP_ADD;
    att.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE, att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO, att.alphaBlendOp = VK_BLEND_OP_ADD;
    for (auto& a : atts)
      a = att;
    cb.logicOpEnable = VK_FALSE, cb.logicOp = VK_LOGIC_OP_COPY;  // (amd-0731: was 0 = CLEAR; never dynamic now)
    cb.attachmentCount = f.count, cb.pAttachments = atts;
  }
  States(const States&) = delete;
};

VkShaderModule module_of(const Dev& d, const std::vector<uint32_t>& w) {
  VkShaderModuleCreateInfo mc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  mc.codeSize = w.size() * 4, mc.pCode = w.data();
  VkShaderModule m;
  VKCHECK(vkCreateShaderModule(d.dev, &mc, nullptr, &m));
  return m;
}
// ONE WHOLE PIPELINE (gpu-1 piece 3: the only way on every card): the static state (States) and every listed state dynamic
// (dynAll), for the target's `formats` (and sample count); `blend` (null: the States' blend off, every colour written): the static
// blend of each colour target. (amd-072) `failed`: null, a driver's refusal ends the process (VKCHECK, the bench's way); else the
// refusal is written there and VK_NULL_HANDLE returned (the game's preparation: pipelines.cpp, which stops the start with the
// player's message)
VkPipeline monolithic(const Dev& d, VkPipelineCache cache, VkShaderModule vs, VkShaderModule fs,
                      VkPipelineLayout layout VK_DEF(VK_NULL_HANDLE), const Formats& formats VK_DEF({}), VkResult* failed VK_DEF(nullptr),
                      const VkPipelineColorBlendAttachmentState* blend VK_DEF(nullptr)) {
  States st{formats};
  for (uint32_t i = 0; blend != nullptr && i < formats.count && i < 4; ++i)
    st.atts[i] = blend[i];
  VkPipelineShaderStageCreateInfo ss[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
  ss[0].stage = VK_SHADER_STAGE_VERTEX_BIT, ss[0].module = vs, ss[0].pName = "main";
  ss[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT, ss[1].module = fs, ss[1].pName = "main";
  VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dyn.dynamicStateCount = static_cast<uint32_t>(d.dynAll.size()), dyn.pDynamicStates = d.dynAll.data();
  VkGraphicsPipelineCreateInfo gc{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &st.rendering};
  gc.stageCount = 2, gc.pStages = ss, gc.pVertexInputState = &st.vi, gc.pInputAssemblyState = &st.ia, gc.pViewportState = &st.vp;
  gc.pRasterizationState = &st.rs, gc.pMultisampleState = &st.ms, gc.pDepthStencilState = &st.ds, gc.pColorBlendState = &st.cb;
  gc.pDynamicState = &dyn, gc.layout = layout != VK_NULL_HANDLE ? layout : d.layout;
  VkPipeline p = VK_NULL_HANDLE;
  if (failed == nullptr) {
    VKCHECK(vkCreateGraphicsPipelines(d.dev, cache, 1, &gc, nullptr, &p));
  } else if (const VkResult r = vkCreateGraphicsPipelines(d.dev, cache, 1, &gc, nullptr, &p); r != VK_SUCCESS) {
    *failed = r;
    return VK_NULL_HANDLE;
  }
  return p;
}

// ---- the draw-cost pass ----
uint32_t mem_type(const Dev& d, uint32_t bits, VkMemoryPropertyFlags want) {
  for (uint32_t i = 0; i < d.mem.memoryTypeCount; ++i)
    if ((bits & (1u << i)) && (d.mem.memoryTypes[i].propertyFlags & want) == want)
      return i;
  std::fprintf(stderr, VK_TAG ": no memory type\n");
  std::exit(3);
}
Buf host_buffer(const Dev& d, VkDeviceSize n, bool read VK_DEF(false)) {
  Buf r{};
  VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bc.size = n, bc.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
  VKCHECK(vkCreateBuffer(d.dev, &bc, nullptr, &r.b));
  VkMemoryRequirements mr;
  vkGetBufferMemoryRequirements(d.dev, r.b, &mr);
  VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  ai.allocationSize = mr.size;
  constexpr VkMemoryPropertyFlags kHost = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  ai.memoryTypeIndex = UINT32_MAX;
  for (uint32_t i = 0; read && i < d.mem.memoryTypeCount; ++i)
    if ((mr.memoryTypeBits & (1u << i)) && (d.mem.memoryTypes[i].propertyFlags & (kHost | VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) ==
                                                (kHost | VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) {
      ai.memoryTypeIndex = i;
      break;
    }
  if (ai.memoryTypeIndex == UINT32_MAX)
    ai.memoryTypeIndex = mem_type(d, mr.memoryTypeBits, kHost);
  VKCHECK(vkAllocateMemory(d.dev, &ai, nullptr, &r.m));
  VKCHECK(vkBindBufferMemory(d.dev, r.b, r.m, 0));
  VKCHECK(vkMapMemory(d.dev, r.m, 0, VK_WHOLE_SIZE, 0, &r.p));
  return r;
}
Img image(const Dev& d, VkFormat f, uint32_t w, uint32_t h, VkImageUsageFlags usage, VkImageAspectFlags aspect,
          VkSampleCountFlagBits samples VK_DEF(VK_SAMPLE_COUNT_1_BIT)) {
  Img r{};
  VkImageCreateInfo ic{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ic.imageType = VK_IMAGE_TYPE_2D, ic.format = f, ic.extent = {w, h, 1}, ic.mipLevels = 1, ic.arrayLayers = 1;
  ic.samples = samples, ic.tiling = VK_IMAGE_TILING_OPTIMAL, ic.usage = usage;
  VKCHECK(vkCreateImage(d.dev, &ic, nullptr, &r.i));
  VkMemoryRequirements mr;
  vkGetImageMemoryRequirements(d.dev, r.i, &mr);
  VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  ai.allocationSize = mr.size, ai.memoryTypeIndex = mem_type(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  VKCHECK(vkAllocateMemory(d.dev, &ai, nullptr, &r.m));
  VKCHECK(vkBindImageMemory(d.dev, r.i, r.m, 0));
  VkImageViewCreateInfo vc{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vc.image = r.i, vc.viewType = VK_IMAGE_VIEW_TYPE_2D, vc.format = f, vc.subresourceRange = {aspect, 0, 1, 0, 1};
  VKCHECK(vkCreateImageView(d.dev, &vc, nullptr, &r.v));
  return r;
}
// (render1-vk79, D5) a layout change's two scopes from its layouts: before, the stages that may have used the image in its old
// layout and the writes to make available; after, the stages and accesses its new layout is for. A layout no use is known for
// (GENERAL, the old UNDEFINED) keeps every stage; reads need no availability, only the wait.
namespace {
constexpr VkPipelineStageFlags2 kShaders = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                                           VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
constexpr VkPipelineStageFlags2 kTests = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
bool depth_aspect(VkImageAspectFlags a) { return (a & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) != 0; }
void scope_before(VkImageLayout l, VkImageAspectFlags a, VkPipelineStageFlags2& stage, VkAccessFlags2& access) {
  switch (l) {
  case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
    stage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, access = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    return;
  case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
  case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL:
    stage = kTests, access = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    return;
  case VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL:
  case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
  case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
  case VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL:
    stage = kShaders | (depth_aspect(a) ? kTests : 0), access = 0;
    return;
  case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
    stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, access = 0;
    return;
  case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
    stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, access = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    return;
  case VK_IMAGE_LAYOUT_UNDEFINED:  // (its contents let go; the uses before it still waited for)
  case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
    stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, access = 0;
    return;
  default:
    stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, access = VK_ACCESS_2_MEMORY_WRITE_BIT;
    return;
  }
}
void scope_after(VkImageLayout l, VkImageAspectFlags a, VkPipelineStageFlags2& stage, VkAccessFlags2& access) {
  switch (l) {
  case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
    stage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    access = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    return;
  case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
  case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL:
    stage = kTests, access = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    return;
  case VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL:
  case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
  case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
  case VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL:
    stage = kShaders | (depth_aspect(a) ? kTests : 0);
    access = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
             (depth_aspect(a) ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT : 0);
    return;
  case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
    stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, access = VK_ACCESS_2_TRANSFER_READ_BIT;
    return;
  case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
    stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, access = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    return;
  default:
    stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, access = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    return;
  }
}
void barrier_fill(VkImageMemoryBarrier2& b, VkImage img, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to) {
  b = VkImageMemoryBarrier2{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
  scope_before(from, aspect, b.srcStageMask, b.srcAccessMask);
  scope_after(to, aspect, b.dstStageMask, b.dstAccessMask);
  b.oldLayout = from, b.newLayout = to, b.image = img;
  b.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};  // (every mip and layer)
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
}
}  // namespace
std::atomic<uint64_t> g_barrierCalls{0}, g_imageBarriers{0};
void barrier_counts(uint64_t& calls, uint64_t& images) noexcept {
  calls = g_barrierCalls.load(std::memory_order_relaxed), images = g_imageBarriers.load(std::memory_order_relaxed);
}
void barrier(VkCommandBuffer cb, VkImage img, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to) {
  VkImageMemoryBarrier2 b;
  barrier_fill(b, img, aspect, from, to);
  VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
  di.imageMemoryBarrierCount = 1, di.pImageMemoryBarriers = &b;
  vkCmdPipelineBarrier2(cb, &di);
  g_barrierCalls.fetch_add(1, std::memory_order_relaxed), g_imageBarriers.fetch_add(1, std::memory_order_relaxed);
}
void barriers(VkCommandBuffer cb, const Move* moves, uint32_t n) {
  VkImageMemoryBarrier2 b[16];
  uint32_t k = 0;
  const auto flush = [&] {
    if (k == 0)
      return;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = k, di.pImageMemoryBarriers = b;
    vkCmdPipelineBarrier2(cb, &di);
    g_barrierCalls.fetch_add(1, std::memory_order_relaxed), g_imageBarriers.fetch_add(k, std::memory_order_relaxed);
    k = 0;
  };
  for (uint32_t i = 0; i < n; ++i) {
    const Move& m = moves[i];
    if (m.img == VK_NULL_HANDLE || m.from == m.to)
      continue;
    if (k == 16)
      flush();
    barrier_fill(b[k++], m.img, m.aspect, m.from, m.to);
  }
  flush();
}
// every dynamic state set, as a draw sets its own: here a fill test's (no depth). (amd-0731) EVERY state of the four lists
// (Dev::dynVI/dynPR/dynFS/dynFO) is set here; the values are the States' static ones (THE STATIC STATE RULE). The blend, the write
// masks, the sample count, the logic op, the sample mask and alpha to coverage are every pipeline's own (gpu-1 piece 1; `colors`:
// unread since)
void set_state(const Dev& d, VkCommandBuffer cb, uint32_t w, uint32_t h, uint32_t colors VK_DEF(1)) {
  (void)colors;
  VkViewport vp{0, 0, static_cast<float>(w), static_cast<float>(h), 0, 1};
  VkRect2D sc{{0, 0}, {w, h}};
  vkCmdSetViewportWithCount(cb, 1, &vp);
  vkCmdSetScissorWithCount(cb, 1, &sc);
  vkCmdSetCullMode(cb, VK_CULL_MODE_NONE);
  vkCmdSetFrontFace(cb, VK_FRONT_FACE_COUNTER_CLOCKWISE);
  vkCmdSetDepthBias(cb, 0, 0, 0);
  vkCmdSetDepthBiasEnable(cb, VK_FALSE);
  vkCmdSetRasterizerDiscardEnable(cb, VK_FALSE);
  vkCmdSetLineWidth(cb, 1.0f);
  vkCmdSetDepthTestEnable(cb, VK_FALSE);
  vkCmdSetDepthWriteEnable(cb, VK_FALSE);
  vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_ALWAYS);
  vkCmdSetDepthBoundsTestEnable(cb, VK_FALSE);
  vkCmdSetStencilTestEnable(cb, VK_FALSE);
  vkCmdSetStencilOp(cb, VK_STENCIL_FACE_FRONT_AND_BACK, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_COMPARE_OP_ALWAYS);
  vkCmdSetStencilCompareMask(cb, VK_STENCIL_FACE_FRONT_AND_BACK, 0xFF);
  vkCmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_AND_BACK, 0xFF);
  vkCmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_AND_BACK, 0);
  vkCmdSetPrimitiveTopology(cb, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
  vkCmdSetPrimitiveRestartEnable(cb, VK_FALSE);
  const float bc[4] = {0, 0, 0, 0};
  vkCmdSetBlendConstants(cb, bc);
}
