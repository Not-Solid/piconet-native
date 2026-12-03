// THE VULKAN CORE's TYPES AND ENTRY-POINT LISTS (render1-vk2): included once a translation unit, inside the includer's namespace
// (lib/vk/device.hpp: aurora::vk; tests/vk_bench: an anonymous one, through vk_core.inl)
#ifndef AURORA_VK_CORE_TYPES
#define AURORA_VK_CORE_TYPES
#define VKB_FNS(X) X(vkCreateInstance) X(vkEnumerateInstanceVersion) X(vkEnumerateInstanceExtensionProperties) X(vkEnumerateInstanceLayerProperties)
#define VKB_IFNS(X)                                                                                                            \
  X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceFeatures2)        \
  X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkGetPhysicalDeviceQueueFamilyProperties) \
  X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceFormatProperties)
#define VKB_DFNS(X)                                                                                                            \
  X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreateGraphicsPipelines)         \
  X(vkDestroyPipeline) X(vkCreatePipelineLayout) X(vkCreateDescriptorSetLayout) X(vkCreatePipelineCache)                       \
  X(vkDestroyPipelineCache) X(vkGetPipelineCacheData) X(vkCreateCommandPool) X(vkAllocateCommandBuffers)                      \
  X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkQueueSubmit) X(vkCreateFence) X(vkWaitForFences) X(vkResetFences)          \
  X(vkCreateQueryPool) X(vkGetQueryPoolResults) X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp) X(vkCreateBuffer)                \
  X(vkCreateImage) X(vkCreateImageView) X(vkCreateSampler) X(vkAllocateMemory) X(vkMapMemory) X(vkBindBufferMemory)            \
  X(vkBindImageMemory) X(vkGetBufferMemoryRequirements) X(vkGetImageMemoryRequirements) X(vkCreateDescriptorPool)              \
  X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCmdPipelineBarrier2) X(vkCmdClearColorImage) X(vkCmdBeginRendering) \
  X(vkCmdEndRendering) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdDraw) X(vkCmdSetViewportWithCount)               \
  X(vkCmdSetScissorWithCount) X(vkCmdSetCullMode) X(vkCmdSetFrontFace) X(vkCmdSetDepthBias) X(vkCmdSetDepthBiasEnable)         \
  X(vkCmdSetRasterizerDiscardEnable) X(vkCmdSetLineWidth) X(vkCmdSetDepthTestEnable) X(vkCmdSetDepthWriteEnable)               \
  X(vkCmdSetDepthCompareOp) X(vkCmdSetDepthBoundsTestEnable) X(vkCmdSetStencilTestEnable) X(vkCmdSetStencilOp)                 \
  X(vkCmdSetStencilCompareMask) X(vkCmdSetStencilWriteMask) X(vkCmdSetStencilReference) X(vkCmdSetPrimitiveTopology)           \
  X(vkCmdSetPrimitiveRestartEnable) X(vkCmdSetBlendConstants) X(vkDeviceWaitIdle) X(vkCmdBindIndexBuffer) X(vkCmdBindVertexBuffers) X(vkCmdDrawIndexed) X(vkCmdDrawIndexedIndirect)\
  X(vkCmdCopyImageToBuffer) X(vkDestroyBuffer) X(vkFreeMemory) X(vkDestroyImage) X(vkDestroyImageView) X(vkDestroyDescriptorPool) \
  X(vkResetCommandPool) X(vkQueueSubmit2) X(vkQueuePresentKHR) X(vkCreateSemaphore) X(vkDestroySemaphore)                  \
  X(vkCreateComputePipelines) X(vkCmdDispatch) X(vkCmdPushConstants) X(vkCmdCopyImage) X(vkCmdCopyBufferToImage)             \
  X(vkCmdResolveImage) X(vkCmdCopyBuffer) X(vkCmdFillBuffer) X(vkDestroyPipelineLayout) X(vkDestroyDescriptorSetLayout)       \
  X(vkCmdExecuteCommands) X(vkFreeCommandBuffers) X(vkFreeDescriptorSets)                                                     \
  X(vkDestroySampler) X(vkResetDescriptorPool) X(vkCmdWriteTimestamp2) X(vkCmdBeginQuery) X(vkCmdEndQuery)
#define VKB_XFNS(X)                                                                                                            \
  X(vkCmdSetVertexInputEXT) X(vkCmdSetLogicOpEXT) X(vkCmdSetColorBlendEnableEXT) X(vkCmdSetColorBlendEquationEXT)             \
  X(vkCmdSetColorWriteMaskEXT) X(vkCmdSetRasterizationSamplesEXT) X(vkCmdSetSampleMaskEXT) X(vkCmdSetAlphaToCoverageEnableEXT) \
  X(vkCmdSetLogicOpEnableEXT) X(vkCmdPushDescriptorSetKHR)

// (render1-vk2, for vk3's present) the instance: SDL's surface extensions + the optional present ones where the loader lists them
struct Instance {
  VkInstance inst = VK_NULL_HANDLE;
  bool colorspace = false;           // VK_EXT_swapchain_colorspace (HDR10)
  bool surfaceCaps2 = false;         // VK_KHR_get_surface_capabilities2
  bool surfaceMaintenance1 = false;  // VK_EXT_surface_maintenance1
};
struct Dev {
  VkInstance inst = VK_NULL_HANDLE;
  VkPhysicalDevice phys = VK_NULL_HANDLE;
  VkDevice dev = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;  // (the one queue: graphics, and present when a surface was given)
  bool pushDescriptor = false;  // VK_KHR_push_descriptor, where listed (vkCmdPushDescriptorSetKHR: null without it)
  bool swapchain = false, hdrMetadata = false, presentId = false, presentWait = false, swapchainMaintenance1 = false;
  uint32_t qfam = 0;
  VkPhysicalDeviceProperties props{};
  VkPhysicalDeviceMemoryProperties mem{};
  bool vertexInputDyn = false;  // ((amd-0731) logicOpDyn gone: the logic op is never dynamic)
  // (amd-3) THE SAFE LEVEL (lib/vk/whole.cpp: the start words, the vendor rule, the level remembered for this GPU and driver after a
  // black picture, a device without libraries): 0 four libraries and a link; 1 and up EVERY PIPELINE MADE WHOLE (`whole`: no
  // graphics pipeline libraries made or enabled)
  int level = 0;
  bool whole = false;
  // (amd-3) level 2 and up: the colour blend's enable and equation (with them dual-source blending) STATIC in every pipeline, a
  // pipeline a blend state (pipes::blend_key); else set per draw as data (VK_EXT_extended_dynamic_state3). The write mask stays
  // dynamic at every level (it is no part of a driver's dual-source choice, and static it multiplied the pipelines)
  bool blendDyn = true;
  bool arrayDynamic = false, arrayNonUniform = false, waveFragment = false;  // (render1-vk38: the generated texts' arrays and wave)
  bool pipeStats = false, occlusionPrecise = false;  // (render1-vk54: the overdraw count's queries, where the GPU has them)
  VkPhysicalDeviceExtendedDynamicState3FeaturesEXT eds3{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT};
  VkPipelineLayout layout = VK_NULL_HANDLE;
  VkDescriptorSetLayout sets[3]{};
  std::vector<VkDynamicState> dynVI, dynPR, dynFS, dynFO, dynAll;
};

constexpr VkFormat kColor = VK_FORMAT_B8G8R8A8_UNORM, kDepth = VK_FORMAT_D32_SFLOAT;
// THE TARGET's FORMATS a fragment shader / fragment output library is made for (the bench: one BGRA8 colour + D32)
struct Formats {
  uint32_t count = 1;
  VkFormat color[4]{kColor, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED};
  VkFormat depth = kDepth;
};

struct Buf {
  VkBuffer b;
  VkDeviceMemory m;
  void* p;
  void* a = nullptr;  // (render1-vk5: its VMA allocation, when made through VMA; m is then null)
};

// (render1-vk24) an image's layout change, for barriers(): several in one barrier
struct Move {
  VkImage img;
  VkImageAspectFlags aspect;
  VkImageLayout from, to;
};
struct Img {
  VkImage i;
  VkDeviceMemory m;
  VkImageView v;
  void* a = nullptr;  // (render1-vk5: as Buf's)
};
#endif
