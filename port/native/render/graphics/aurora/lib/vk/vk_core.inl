// THE VULKAN DEVICE CORE (render1-vk1's vk_bench device, moved here by render1-vk2 for the renderer's own Vulkan backend): a
// Vulkan 1.3 device with graphics pipeline libraries and every pipeline state dynamic, the four library kinds and their links,
// buffers, images and barriers. The loader is opened at run time; every entry point is fetched by name. Included inside an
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
// (amd-3) the safe level of probed device `p` (Dev::level; lib/vk/device.cpp defines it as whole.cpp safe_level, `why` a
// std::string* or nullptr for the log's reason; the bench: 0): at 1 and up every pipeline is made whole, and graphics pipeline
// libraries are neither required nor enabled
#ifndef VK_LEVEL_FOR
#define VK_LEVEL_FOR(p, why) 0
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
    return false;
  vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(m, "vkGetInstanceProcAddr"));
#endif
  if (vkGetInstanceProcAddr == nullptr)
    return false;
#define VKB_G(n) n = reinterpret_cast<PFN_##n>(vkGetInstanceProcAddr(nullptr, #n));
  VKB_FNS(VKB_G)
  return vkCreateInstance != nullptr;
}

#define VKCHECK(x)                                                                                    \
  do {                                                                                                \
    const VkResult r_ = (x);                                                                          \
    if (r_ != VK_SUCCESS) {                                                                           \
      std::fprintf(stderr, VK_TAG ": %s failed: %d (line %d)\n", #x, static_cast<int>(r_), __LINE__); \
      std::exit(3);                                                                                   \
    }                                                                                                 \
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
  ic.enabledExtensionCount = static_cast<uint32_t>(on.size()), ic.ppEnabledExtensionNames = on.data();
  VKCHECK(vkCreateInstance(&ic, nullptr, &r.inst));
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
  VkPhysicalDeviceGraphicsPipelineLibraryPropertiesEXT gplP{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_PROPERTIES_EXT};
  VkPhysicalDeviceSubgroupProperties sgP{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
  VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
  std::vector<VkExtensionProperties> exts;
  bool hasGpl = false, hasEds3 = false, hasEds2 = false, hasVi = false;
  bool presents = false;  // a graphics queue family presents to the window's surface (no surface: true)
  VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT gplF{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT};
  VkPhysicalDeviceVertexInputDynamicStateFeaturesEXT viF{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_INPUT_DYNAMIC_STATE_FEATURES_EXT};
  VkPhysicalDeviceExtendedDynamicState2FeaturesEXT eds2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_2_FEATURES_EXT};
  VkPhysicalDeviceExtendedDynamicState3FeaturesEXT eds3{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT};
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
  p.hasGpl = has_ext(p.exts, VK_EXT_GRAPHICS_PIPELINE_LIBRARY_EXTENSION_NAME) && has_ext(p.exts, VK_KHR_PIPELINE_LIBRARY_EXTENSION_NAME);
  p.hasEds3 = has_ext(p.exts, VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME);
  p.hasEds2 = has_ext(p.exts, VK_EXT_EXTENDED_DYNAMIC_STATE_2_EXTENSION_NAME);
  p.hasVi = has_ext(p.exts, VK_EXT_VERTEX_INPUT_DYNAMIC_STATE_EXTENSION_NAME);
  // (a struct of an extension the device lacks is left out of the query)
  p.p2.pNext = &p.drv;
  p.drv.pNext = &p.sgP;
  if (p.hasGpl)
    p.sgP.pNext = &p.gplP;
  vkGetPhysicalDeviceProperties2(phys, &p.p2);
  void** tail = &p.f2.pNext;
  const auto chain = [&](auto& s) {
    *tail = &s;
    tail = &s.pNext;
  };
  chain(p.v13);
  chain(p.v12);
  if (p.hasGpl)
    chain(p.gplF);
  if (p.hasVi)
    chain(p.viF);
  if (p.hasEds2)
    chain(p.eds2);
  if (p.hasEds3)
    chain(p.eds3);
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

// (render1-vk96) WHAT THE RENDERER REQUIRES OF THE GPU AND ITS DRIVER: THE ONE LIST. A device without one of them is not made:
// the first missing one is named (unmet_requirement(): the start's message to the player) and an empty Dev is returned, so the
// start fails cleanly (core.cpp start, the host's message) instead of a broken picture or a crash. What is used only where the
// device has it (non-uniform indexing, the dynamic states 2/3, vertex input, BC, anisotropy, the present extensions) is not here.
// (hotfix-071c) A function of the device: the first requirement it lacks, nullptr when it meets them all (`count`: the list's
// length). make_device's choice (gpu < 0) checks every device with it.
constexpr uint32_t kStageResourcesNeeded = table::kSlots + 4 * 16;  // (amd-072: maxPerStageResources, below)
const char* first_unmet(const Probe& p, VkSurfaceKHR surface, std::size_t* count = nullptr) {
  const VkPhysicalDeviceLimits& lim = p.p2.properties.limits;
  // AURORA_TEST_UNMET=1 (a test of the start's message): multi-draw indirect counted as missing
  const bool testUnmet = std::getenv("AURORA_TEST_UNMET") != nullptr && std::getenv("AURORA_TEST_UNMET")[0] == '1';
  const struct {
    const char* what;
    bool met;
  } needs[] = {
      {"Vulkan 1.3", p.p2.properties.apiVersion >= VK_API_VERSION_1_3},
      {"graphics pipeline libraries (VK_EXT_graphics_pipeline_library)", (p.hasGpl && p.gplF.graphicsPipelineLibrary != VK_FALSE) || VK_LEVEL_FOR(p, nullptr) >= 1},
      {"dynamic rendering (Vulkan 1.3 dynamicRendering)", p.v13.dynamicRendering != VK_FALSE},
      {"synchronization2 (Vulkan 1.3)", p.v13.synchronization2 != VK_FALSE},
      {"shaderDemoteToHelperInvocation (Vulkan 1.3)", p.v13.shaderDemoteToHelperInvocation != VK_FALSE},
      {"presenting to a window (VK_KHR_swapchain)", surface == VK_NULL_HANDLE || has_ext(p.exts, VK_KHR_SWAPCHAIN_EXTENSION_NAME)},
      // the texture table (table.hpp): one array of kSlots sampled images, indexed in the shaders
      {"indexing arrays of textures in shaders (shaderSampledImageArrayDynamicIndexing)",
       p.f2.features.shaderSampledImageArrayDynamicIndexing != VK_FALSE},
      {"8,208 textures a shader stage (maxPerStageDescriptorSampledImages)", lim.maxPerStageDescriptorSampledImages >= table::kSampledImagesNeeded},
      {"8,208 textures a descriptor set (maxDescriptorSetSampledImages)", lim.maxDescriptorSetSampledImages >= table::kSampledImagesNeeded},
      // (amd-072) and every resource a stage of a table's layout takes, all kinds together (the spec's limit on a pipeline layout):
      // the table and at most 16 other descriptors in each of the 4 sets (sets.cpp read_binding: b + count <= kMost)
      {"8,256 resources a shader stage (maxPerStageResources)", lim.maxPerStageResources >= kStageResourcesNeeded},
      // a group's lists as one indirect draw (vk.cpp emit), each list's record found by its first instance (gl_InstanceIndex)
      {"multi-draw indirect (multiDrawIndirect)", p.f2.features.multiDrawIndirect != VK_FALSE && !testUnmet},
      {"indirect draws with a first instance (drawIndirectFirstInstance)", p.f2.features.drawIndirectFirstInstance != VK_FALSE},
      // (amd-0731) the states every draw sets as data, called with no fallback (vk.cpp emit / draw_clear, pipelines.cpp
      // set_draw_state / set_vertex_input): without them those calls were null calls, a crash at the first draw
      {"the blend set per draw (VK_EXT_extended_dynamic_state3 colorBlendEnable, colorBlendEquation, colorWriteMask)",
       p.hasEds3 && p.eds3.extendedDynamicState3ColorBlendEnable != VK_FALSE && p.eds3.extendedDynamicState3ColorBlendEquation != VK_FALSE &&
           p.eds3.extendedDynamicState3ColorWriteMask != VK_FALSE},
      {"the vertex input set per draw (VK_EXT_vertex_input_dynamic_state)", p.hasVi && p.viF.vertexInputDynamicState != VK_FALSE},
  };
  if (count != nullptr)
    *count = sizeof needs / sizeof needs[0];
  for (const auto& need : needs)
    if (!need.met)
      return need.what;
  return nullptr;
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
  case VK_DYNAMIC_STATE_VERTEX_INPUT_EXT: return "VERTEX_INPUT";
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
  case VK_DYNAMIC_STATE_RASTERIZATION_SAMPLES_EXT: return "RASTERIZATION_SAMPLES";
  case VK_DYNAMIC_STATE_SAMPLE_MASK_EXT: return "SAMPLE_MASK";
  case VK_DYNAMIC_STATE_ALPHA_TO_COVERAGE_ENABLE_EXT: return "ALPHA_TO_COVERAGE_ENABLE";
  case VK_DYNAMIC_STATE_BLEND_CONSTANTS: return "BLEND_CONSTANTS";
  case VK_DYNAMIC_STATE_LOGIC_OP_EXT: return "LOGIC_OP";
  case VK_DYNAMIC_STATE_LOGIC_OP_ENABLE_EXT: return "LOGIC_OP_ENABLE";
  case VK_DYNAMIC_STATE_COLOR_BLEND_ENABLE_EXT: return "COLOR_BLEND_ENABLE";
  case VK_DYNAMIC_STATE_COLOR_BLEND_EQUATION_EXT: return "COLOR_BLEND_EQUATION";
  case VK_DYNAMIC_STATE_COLOR_WRITE_MASK_EXT: return "COLOR_WRITE_MASK";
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
  const char* lack = cands[at].unmet != nullptr ? cands[at].unmet : pick < 0 ? "presenting to the game's window" : nullptr;
  if (lack != nullptr) {
    std::fprintf(stderr, VK_TAG ": REQUIRED and missing on %s: %s (%s; the device is not made; the start fails with this named)\n",
                 deviceName, lack, why);
    g_unmet = std::string(lack) + " on " + deviceName;
    return Dev{};
  }
  Probe& pr = probes[pick];
  // (amd-0731) AURORA_VK_TRY's asamd: THE DEVICE ANSWERS AS THE REPORTS' RADEONS (RX 6650 XT / 6800 XT, AMD's Windows driver 26.11.2)
  // for every answer our code branches on, so this PC runs the same lists and state calls as those cards: EDS2 logicOp 0, present
  // id + wait 0, swapchain maintenance 1 0 (below). Their other answers equal what our path needs of any device (EDS3 colour
  // blend / write mask / samples 1, vertex input 1, dual-source 1, non-uniform indexing 1, ballot in the fragment stage 1) or are
  // never branched on (the subgroup size, 64 there: printed only; fast linking: only AURORA_VK_TRY's nolto)
  const bool asAmd = VK_AS_AMD();
  if (asAmd) {
    pr.eds2.extendedDynamicState2LogicOp = VK_FALSE;
    std::fprintf(VK_OUT, VK_TAG ": AURORA_VK_TRY asamd: the device answers as the reports' Radeons: EDS2 logicOp 0, present id + wait 0, "
                 "swapchain maintenance 1 0 (the subgroup size and fast linking are not branched on)\n");
  }
  d.phys = pr.phys;
  {  // (amd-3) the safe level: one line says which, why, and the driver it was chosen for
    std::string why;
    d.level = VK_LEVEL_FOR(pr, &why);
    d.whole = d.level >= 1;
    d.blendDyn = d.level < 2;
    std::fprintf(VK_OUT, VK_TAG ": PIPELINES: safe level %d, %s: %s (driver id %d, \"%s\" \"%s\", version %u; graphicsPipelineLibrary"
                 "IndependentInterpolationDecoration %u)\n", d.level, d.whole ? "WHOLE (every pipeline made whole: no libraries, no link)" :
                 "libraries (four a pipeline, linked with link-time optimisation)", why.c_str(), static_cast<int>(pr.drv.driverID),
                 pr.drv.driverName, pr.drv.driverInfo, pr.p2.properties.driverVersion,
                 pr.gplP.graphicsPipelineLibraryIndependentInterpolationDecoration);
  }
  vkGetPhysicalDeviceMemoryProperties(d.phys, &d.mem);
  d.props = pr.p2.properties;
  const std::vector<VkExtensionProperties>& exts = pr.exts;
  const bool hasEds3 = pr.hasEds3, hasEds2 = pr.hasEds2, hasVi = pr.hasVi;
  const auto& gplP = pr.gplP;
  const auto& sgP = pr.sgP;
  const auto& gplF = pr.gplF;
  const auto& viF = pr.viF;
  const auto& eds2 = pr.eds2;
  const auto& eds3 = pr.eds3;
  const auto& v13 = pr.v13;
  const auto& v12 = pr.v12;
  const auto& f2 = pr.f2;
  void** tail = nullptr;
  const auto chain = [&](auto& s) {
    *tail = &s;
    tail = &s.pNext;
  };
  std::fprintf(VK_OUT, VK_TAG ": FEATURE graphicsPipelineLibrary %u (extension %u); graphicsPipelineLibraryFastLinking %u; "
              "graphicsPipelineLibraryIndependentInterpolationDecoration %u\n",
              gplF.graphicsPipelineLibrary, pr.hasGpl ? 1u : 0u, gplP.graphicsPipelineLibraryFastLinking,
              gplP.graphicsPipelineLibraryIndependentInterpolationDecoration);
  std::fprintf(VK_OUT, VK_TAG ": FEATURE EDS3 %u: colorBlendEnable %u colorBlendEquation %u colorWriteMask %u rasterizationSamples %u "
              "sampleMask %u alphaToCoverageEnable %u logicOpEnable %u; EDS2 logicOp %u; vertexInputDynamicState %u; dualSrcBlend %u; "
              "dynamicRendering %u synchronization2 %u\n",
              hasEds3 ? 1u : 0u, eds3.extendedDynamicState3ColorBlendEnable, eds3.extendedDynamicState3ColorBlendEquation,
              eds3.extendedDynamicState3ColorWriteMask, eds3.extendedDynamicState3RasterizationSamples, eds3.extendedDynamicState3SampleMask,
              eds3.extendedDynamicState3AlphaToCoverageEnable, eds3.extendedDynamicState3LogicOpEnable, eds2.extendedDynamicState2LogicOp,
              viF.vertexInputDynamicState, f2.features.dualSrcBlend, v13.dynamicRendering, v13.synchronization2);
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
  std::fprintf(VK_OUT, VK_TAG ": REQUIRED: all %zu met (texture table %u a stage / %u a set / %u resources a stage needed: the device "
               "%u / %u / %u)\n", needed, table::kSampledImagesNeeded, table::kSampledImagesNeeded, kStageResourcesNeeded,
               lim.maxPerStageDescriptorSampledImages, lim.maxDescriptorSetSampledImages, lim.maxPerStageResources);
  // the device: what the bench uses, of what is there
  VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT gplE{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT};
  gplE.graphicsPipelineLibrary = VK_TRUE;
  VkPhysicalDeviceVertexInputDynamicStateFeaturesEXT viE{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_INPUT_DYNAMIC_STATE_FEATURES_EXT};
  viE.vertexInputDynamicState = viF.vertexInputDynamicState;
  VkPhysicalDeviceExtendedDynamicState2FeaturesEXT eds2E{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_2_FEATURES_EXT};
  eds2E.extendedDynamicState2LogicOp = eds2.extendedDynamicState2LogicOp;
  VkPhysicalDeviceExtendedDynamicState3FeaturesEXT eds3E{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT};
  eds3E.extendedDynamicState3ColorBlendEnable = eds3.extendedDynamicState3ColorBlendEnable;
  eds3E.extendedDynamicState3ColorBlendEquation = eds3.extendedDynamicState3ColorBlendEquation;
  eds3E.extendedDynamicState3ColorWriteMask = eds3.extendedDynamicState3ColorWriteMask;
  eds3E.extendedDynamicState3RasterizationSamples = eds3.extendedDynamicState3RasterizationSamples;
  // (amd-0731) NEVER DYNAMIC: the logic op (its enable and its op), the sample mask and alpha to coverage. No draw of ours uses
  // them (the GX logic ops are done by blending; the alpha compare by coverage writes gl_SampleMask in the shader): one static path
  // on every device (States: logic op off and COPY, the mask all ones, coverage off), their features not enabled. Before, a Radeon
  // on AMD's Windows driver (EDS2 logicOp 0, EDS3 logicOpEnable 1) was the one device made with the enable dynamic and the op
  // STATIC CLEAR ("write zeros"): the black screen's leading suspect (amd-0731 STATE)
  eds3E.extendedDynamicState3SampleMask = VK_FALSE;
  eds3E.extendedDynamicState3AlphaToCoverageEnable = VK_FALSE;
  eds3E.extendedDynamicState3LogicOpEnable = VK_FALSE;
  eds2E.extendedDynamicState2LogicOp = VK_FALSE;
  VkPhysicalDeviceVulkan13Features v13E{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  v13E.dynamicRendering = VK_TRUE, v13E.synchronization2 = VK_TRUE;
  // glslang's SPIR-V 1.6 `discard` is OpDemoteToHelperInvocation (WGSL's discard is a demote too): core 1.3, but it must be enabled
  v13E.shaderDemoteToHelperInvocation = v13.shaderDemoteToHelperInvocation;
  VkPhysicalDeviceVulkan12Features v12E{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
  v12E.shaderSampledImageArrayNonUniformIndexing = v12.shaderSampledImageArrayNonUniformIndexing;
  VkPhysicalDeviceFeatures2 f2E{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
  f2E.features.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
  f2E.features.multiDrawIndirect = VK_TRUE, f2E.features.drawIndirectFirstInstance = VK_TRUE;  // (render1-vk96: required above)
  f2E.features.dualSrcBlend = f2.features.dualSrcBlend;  // ((amd-0731) the core logicOp feature not enabled: never used)
  // (render1-vk5) the game's textures: BC-compressed forms (CMPR) and anisotropic samplers, where the GPU has them
  f2E.features.textureCompressionBC = f2.features.textureCompressionBC;
  f2E.features.samplerAnisotropy = f2.features.samplerAnisotropy;
  // (render1-vk54) the overdraw count's queries (vk/hidden.hpp; an instrument, off by default)
  f2E.features.pipelineStatisticsQuery = f2.features.pipelineStatisticsQuery;
  f2E.features.occlusionQueryPrecise = f2.features.occlusionQueryPrecise;
  d.pipeStats = f2.features.pipelineStatisticsQuery != VK_FALSE, d.occlusionPrecise = f2.features.occlusionQueryPrecise != VK_FALSE;
  tail = &f2E.pNext;
  chain(v13E);
  chain(v12E);
  std::vector<const char*> on;
  if (!d.whole) {  // ((amd-3) whole pipelines: the libraries' extensions not enabled)
    chain(gplE);
    on = {VK_KHR_PIPELINE_LIBRARY_EXTENSION_NAME, VK_EXT_GRAPHICS_PIPELINE_LIBRARY_EXTENSION_NAME};
  }
  if (hasVi)
    chain(viE), on.push_back(VK_EXT_VERTEX_INPUT_DYNAMIC_STATE_EXTENSION_NAME);
  if (hasEds2)
    chain(eds2E), on.push_back(VK_EXT_EXTENDED_DYNAMIC_STATE_2_EXTENSION_NAME);
  if (hasEds3)
    chain(eds3E), on.push_back(VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME);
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
  vkGetDeviceQueue(d.dev, d.qfam, 0, &d.queue);
  d.vertexInputDyn = hasVi && viE.vertexInputDynamicState;
  d.eds3 = eds3E;
  if (!hasEds3)
    d.eds3 = VkPhysicalDeviceExtendedDynamicState3FeaturesEXT{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT};
  // THE DYNAMIC STATE (every state set per draw, as data): each library names the state of its part
  d.dynVI = {VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY, VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE};
  if (d.vertexInputDyn)
    d.dynVI.push_back(VK_DYNAMIC_STATE_VERTEX_INPUT_EXT);
  d.dynPR = {VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT, VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT, VK_DYNAMIC_STATE_CULL_MODE,
             VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE,
             VK_DYNAMIC_STATE_RASTERIZER_DISCARD_ENABLE, VK_DYNAMIC_STATE_LINE_WIDTH};
  // (the multisample state: in both the fragment shader's and the output's library; (amd-0731) the sample count only: the sample
  // mask and alpha to coverage are static, above)
  std::vector<VkDynamicState> ms;
  if (d.eds3.extendedDynamicState3RasterizationSamples)
    ms.push_back(VK_DYNAMIC_STATE_RASTERIZATION_SAMPLES_EXT);
  d.dynFS = {VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
             VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE, VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE, VK_DYNAMIC_STATE_STENCIL_OP,
             VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_STENCIL_REFERENCE};
  d.dynFS.insert(d.dynFS.end(), ms.begin(), ms.end());
  d.dynFO = {VK_DYNAMIC_STATE_BLEND_CONSTANTS};
  if (d.blendDyn && d.eds3.extendedDynamicState3ColorBlendEnable)  // ((amd-3) level 2: the blend static, a pipeline a blend)
    d.dynFO.push_back(VK_DYNAMIC_STATE_COLOR_BLEND_ENABLE_EXT);
  if (d.blendDyn && d.eds3.extendedDynamicState3ColorBlendEquation)
    d.dynFO.push_back(VK_DYNAMIC_STATE_COLOR_BLEND_EQUATION_EXT);
  if (d.eds3.extendedDynamicState3ColorWriteMask)
    d.dynFO.push_back(VK_DYNAMIC_STATE_COLOR_WRITE_MASK_EXT);
  d.dynFO.insert(d.dynFO.end(), ms.begin(), ms.end());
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
    std::fprintf(VK_OUT, VK_TAG ": dynamic states by name: %s; static: logic op (off, COPY), sample mask (all), alpha to coverage (off)\n",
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

// ---- the four library kinds ----
// (amd-0731) THE STATIC STATE RULE: every static value a library or pipeline is given is the value set_state sets at a pass's start
// (blend off ONE/ZERO/ADD, every colour written, logic op off and COPY, 1 sample, the mask all ones, no coverage, no depth or stencil
// test with ALWAYS / KEEP and full masks, no bias, CCW, fill, no cull), never a zero that means something destructive: a driver
// that takes a static value where the state is dynamic (its fault, or a state we failed to set) then draws as a pass's start does.
// The viewport and scissor counts stay 0: with VIEWPORT_WITH_COUNT / SCISSOR_WITH_COUNT dynamic the specification requires 0.
struct States {  // the fixed parts each library is given (the dynamic ones are the draw's)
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
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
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
// one library of `part`, with `module` for the two shader parts; `retain` keeps what a link-time-optimised link needs.
// (amd-072) `failed`: null, a driver's refusal ends the process (VKCHECK, the bench's way); else the refusal is written there and
// VK_NULL_HANDLE returned (the game's preparation: pipelines.cpp, which stops the start with the player's message)
VkPipeline library(const Dev& d, VkPipelineCache cache, VkGraphicsPipelineLibraryFlagsEXT part, VkShaderModule module, bool retain,
                   const Formats& formats VK_DEF({}), VkPipelineLayout layout VK_DEF(VK_NULL_HANDLE),
                   VkResult* failed VK_DEF(nullptr)) {
  const VkPipelineLayout lay = layout != VK_NULL_HANDLE ? layout : d.layout;
  States st{formats};
  VkGraphicsPipelineLibraryCreateInfoEXT li{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT, &st.rendering};
  li.flags = part;
  VkGraphicsPipelineCreateInfo gc{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &li};
  gc.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | (retain ? VK_PIPELINE_CREATE_RETAIN_LINK_TIME_OPTIMIZATION_INFO_BIT_EXT : 0);
  VkPipelineShaderStageCreateInfo ss{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  ss.module = module, ss.pName = "main";
  VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  const std::vector<VkDynamicState>* dl = nullptr;
  if (part == VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT) {
    gc.pVertexInputState = &st.vi, gc.pInputAssemblyState = &st.ia, dl = &d.dynVI;
  } else if (part == VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT) {
    ss.stage = VK_SHADER_STAGE_VERTEX_BIT;
    gc.stageCount = 1, gc.pStages = &ss, gc.pViewportState = &st.vp, gc.pRasterizationState = &st.rs, gc.layout = lay;
    dl = &d.dynPR;
  } else if (part == VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT) {
    ss.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    gc.stageCount = 1, gc.pStages = &ss, gc.pDepthStencilState = &st.ds, gc.pMultisampleState = &st.ms, gc.layout = lay;
    dl = &d.dynFS;
  } else {
    gc.pColorBlendState = &st.cb, gc.pMultisampleState = &st.ms, dl = &d.dynFO;
  }
  dyn.dynamicStateCount = static_cast<uint32_t>(dl->size()), dyn.pDynamicStates = dl->data();
  gc.pDynamicState = &dyn;
  VkPipeline p = VK_NULL_HANDLE;
  if (failed == nullptr) {
    VKCHECK(vkCreateGraphicsPipelines(d.dev, cache, 1, &gc, nullptr, &p));
  } else if (const VkResult r = vkCreateGraphicsPipelines(d.dev, cache, 1, &gc, nullptr, &p); r != VK_SUCCESS) {
    *failed = r;
    return VK_NULL_HANDLE;
  }
  return p;
}
// (amd-072) `failed`: as library's. `rendering` (an experiment, AURORA_VK_TRY's linkfmt; null: none, as before): the output
// library's target formats chained into the link as its VkPipelineRenderingCreateInfo too (legal; a linked pipeline takes them
// from its output library)
VkPipeline link(const Dev& d, VkPipelineCache cache, const VkPipeline libs[4], bool lto, VkPipelineLayout layout VK_DEF(VK_NULL_HANDLE),
                VkResult* failed VK_DEF(nullptr), const Formats* rendering VK_DEF(nullptr)) {
  VkPipelineLibraryCreateInfoKHR lib{VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR};
  lib.libraryCount = 4, lib.pLibraries = libs;
  States st{rendering != nullptr ? *rendering : Formats{}};
  if (rendering != nullptr)
    lib.pNext = &st.rendering;
  VkGraphicsPipelineCreateInfo gc{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &lib};
  gc.flags = lto ? VK_PIPELINE_CREATE_LINK_TIME_OPTIMIZATION_BIT_EXT : 0;
  gc.layout = layout != VK_NULL_HANDLE ? layout : d.layout;
  VkPipeline p = VK_NULL_HANDLE;
  if (failed == nullptr) {
    VKCHECK(vkCreateGraphicsPipelines(d.dev, cache, 1, &gc, nullptr, &p));
  } else if (const VkResult r = vkCreateGraphicsPipelines(d.dev, cache, 1, &gc, nullptr, &p); r != VK_SUCCESS) {
    *failed = r;
    return VK_NULL_HANDLE;
  }
  return p;
}
// (amd-0731: AURORA_VK_TRY's nolib) one whole pipeline, no libraries: the same static state (States) and every listed state
// dynamic (dynAll), for the target's `formats`; `failed` as library's
// (amd-3) `blend` (null: the States' blend off, every colour written): the static blend of each colour target (level 2: the
// blend is not dynamic)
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
// every dynamic state set, as a draw sets its own: here a fill test's (no depth, no blend). (amd-0731) EVERY state of the four lists
// (Dev::dynVI/dynPR/dynFS/dynFO) is set here, the blend's for `colors` attachments (the pass's colour targets, 1-4); the values are
// the States' static ones (THE STATIC STATE RULE). The logic op, the sample mask and alpha to coverage are static (make_device)
void set_state(const Dev& d, VkCommandBuffer cb, uint32_t w, uint32_t h, uint32_t colors VK_DEF(1)) {
  colors = colors < 1 ? 1u : colors > 4 ? 4u : colors;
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
  if (d.vertexInputDyn)
    vkCmdSetVertexInputEXT(cb, 0, nullptr, 0, nullptr);
  const float bc[4] = {0, 0, 0, 0};
  vkCmdSetBlendConstants(cb, bc);
  const VkBool32 off[4] = {VK_FALSE, VK_FALSE, VK_FALSE, VK_FALSE};
  if (d.blendDyn && d.eds3.extendedDynamicState3ColorBlendEnable)  // ((amd-3) level 2: the blend is the pipeline's own)
    vkCmdSetColorBlendEnableEXT(cb, 0, colors, off);
  if (d.blendDyn && d.eds3.extendedDynamicState3ColorBlendEquation) {
    VkColorBlendEquationEXT eq[4];
    for (auto& e : eq)
      e = {VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD};
    vkCmdSetColorBlendEquationEXT(cb, 0, colors, eq);
  }
  if (d.eds3.extendedDynamicState3ColorWriteMask) {
    const VkColorComponentFlags m[4] = {0xF, 0xF, 0xF, 0xF};
    vkCmdSetColorWriteMaskEXT(cb, 0, colors, m);
  }
  if (d.eds3.extendedDynamicState3RasterizationSamples)
    vkCmdSetRasterizationSamplesEXT(cb, VK_SAMPLE_COUNT_1_BIT);
}
