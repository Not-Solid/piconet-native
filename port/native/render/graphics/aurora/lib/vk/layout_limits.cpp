// (intel-1) EVERY LAYOUT AGAINST THE DEVICE's DESCRIPTOR LIMITS (layout_limits.hpp says what and why)
#include "layout_limits.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace aurora::vk::limits {
namespace {
// the kinds a limit counts: samplers, uniform buffers, of them dynamic, storage buffers, of them dynamic, sampled images, storage
// images, input attachments
enum Kind { S, U, UD, B, BD, I, SI, IA, kKinds };
struct Tally {
  uint64_t v[kKinds]{};
  uint64_t resources() const { return v[U] + v[B] + v[I] + v[SI] + v[IA]; }  // (a sampler alone is no resource: the spec's list)
};
void add(Tally& t, VkDescriptorType type, uint64_t n) {
  switch (type) {
  case VK_DESCRIPTOR_TYPE_SAMPLER: t.v[S] += n; break;
  case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER: t.v[S] += n, t.v[I] += n; break;
  case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
  case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER: t.v[I] += n; break;
  case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
  case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER: t.v[SI] += n; break;
  case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER: t.v[U] += n; break;
  case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC: t.v[U] += n, t.v[UD] += n; break;
  case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER: t.v[B] += n; break;
  case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC: t.v[B] += n, t.v[BD] += n; break;
  case VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT: t.v[IA] += n; break;
  default: break;
  }
}
struct SetInfo {
  bool uab = false, push = false;
  std::vector<VkDescriptorSetLayoutBinding> b;  // (pImmutableSamplers not kept)
};

VkPhysicalDeviceLimits g_plain{};
VkPhysicalDeviceDescriptorIndexingProperties g_uab{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES};
uint32_t g_push = 0;
bool g_simulated = false;  // (AURORA_TEST_LIMITS: every pipeline layout said)
PFN_vkCreateDescriptorSetLayout g_realSet = nullptr;
PFN_vkCreatePipelineLayout g_realPipe = nullptr;
PFN_vkCreateDescriptorPool g_realPool = nullptr;
std::mutex g_lock;
std::unordered_map<VkDescriptorSetLayout, SetInfo> g_sets;
std::set<std::string> g_said;
struct {
  uint64_t setLayouts = 0, pipelineLayouts = 0, over = 0;
} g_n;
uint64_t g_uabPoolDescriptors = 0;  // (the update-after-bind pools made: the table's, never destroyed)

void over(const std::string& what) {  // (g_lock held) said once a distinct excess, at most 64
  ++g_n.over;
  if (g_said.size() < 64 && g_said.insert(what).second)
    std::fprintf(stderr, "[vk-limits] OVER THE LIMIT: %s (the layout is made; the driver decides)\n", what.c_str());
}
void check(const char* where, const char* name, uint64_t have, uint64_t limit) {
  if (have > limit)
    over(std::string(where) + ": " + std::to_string(have) + " " + name + " > " + std::to_string(limit));
}

VKAPI_ATTR VkResult VKAPI_CALL set_layout_made(VkDevice dev, const VkDescriptorSetLayoutCreateInfo* ci, const VkAllocationCallbacks* a,
                                               VkDescriptorSetLayout* out) {
  const VkResult r = g_realSet(dev, ci, a, out);
  if (r != VK_SUCCESS || ci == nullptr)
    return r;
  SetInfo s;
  s.uab = (ci->flags & VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT) != 0;
  s.push = (ci->flags & VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR) != 0;
  uint64_t total = 0;
  bool dynamic = false;
  for (uint32_t i = 0; i < ci->bindingCount; ++i) {
    VkDescriptorSetLayoutBinding b = ci->pBindings[i];
    b.pImmutableSamplers = nullptr;
    s.b.push_back(b);
    total += b.descriptorCount;
    dynamic = dynamic || b.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC || b.descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
  }
  std::lock_guard lock{g_lock};
  ++g_n.setLayouts;
  if (s.push)
    check("a push set layout", "descriptors (maxPushDescriptors)", total, g_push);
  if (s.uab && dynamic)
    over("an update-after-bind set layout holds a dynamic buffer (not allowed)");
  g_sets[*out] = std::move(s);
  return r;
}

VKAPI_ATTR VkResult VKAPI_CALL pipeline_layout_made(VkDevice dev, const VkPipelineLayoutCreateInfo* ci, const VkAllocationCallbacks* a,
                                                    VkPipelineLayout* out) {
  const VkResult r = g_realPipe(dev, ci, a, out);
  if (r != VK_SUCCESS || ci == nullptr)
    return r;
  constexpr VkShaderStageFlagBits kStages[] = {VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT,
                                               VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, VK_SHADER_STAGE_GEOMETRY_BIT,
                                               VK_SHADER_STAGE_FRAGMENT_BIT, VK_SHADER_STAGE_COMPUTE_BIT};
  constexpr const char* kStageNames[] = {"vertex", "tessellation control", "tessellation evaluation", "geometry", "fragment", "compute"};
  Tally plainStage[6], allStage[6], plainWhole, allWhole;
  uint32_t uabSets = 0, unknown = 0;
  std::lock_guard lock{g_lock};
  const uint64_t n = ++g_n.pipelineLayouts;
  for (uint32_t k = 0; k < ci->setLayoutCount; ++k) {
    const auto it = g_sets.find(ci->pSetLayouts[k]);
    if (it == g_sets.end()) {
      unknown += ci->pSetLayouts[k] != VK_NULL_HANDLE;
      continue;
    }
    const SetInfo& s = it->second;
    uabSets += s.uab;
    for (const VkDescriptorSetLayoutBinding& b : s.b) {
      if (b.stageFlags == 0)
        continue;
      add(allWhole, b.descriptorType, b.descriptorCount);
      if (!s.uab)
        add(plainWhole, b.descriptorType, b.descriptorCount);
      for (int st = 0; st < 6; ++st)
        if ((b.stageFlags & kStages[st]) != 0) {
          add(allStage[st], b.descriptorType, b.descriptorCount);
          if (!s.uab)
            add(plainStage[st], b.descriptorType, b.descriptorCount);
        }
    }
  }
  const std::string at = "pipeline layout " + std::to_string(n);
  check(at.c_str(), "sets (maxBoundDescriptorSets)", ci->setLayoutCount, g_plain.maxBoundDescriptorSets);
  for (uint32_t i = 0; i < ci->pushConstantRangeCount; ++i)
    check(at.c_str(), "bytes of push constants (maxPushConstantsSize)",
          uint64_t{ci->pPushConstantRanges[i].offset} + ci->pPushConstantRanges[i].size, g_plain.maxPushConstantsSize);
  const VkPhysicalDeviceLimits& p = g_plain;
  const VkPhysicalDeviceDescriptorIndexingProperties& u = g_uab;
  Tally most, mostAll;
  uint64_t mostRes = 0, mostAllRes = 0;
  for (int st = 0; st < 6; ++st) {
    const std::string w = at + ", " + kStageNames[st] + " stage";
    const Tally& t = plainStage[st];
    const Tally& x = allStage[st];
    check(w.c_str(), "samplers, sets without update-after-bind (maxPerStageDescriptorSamplers)", t.v[S], p.maxPerStageDescriptorSamplers);
    check(w.c_str(), "uniform buffers, sets without update-after-bind (maxPerStageDescriptorUniformBuffers)", t.v[U], p.maxPerStageDescriptorUniformBuffers);
    check(w.c_str(), "storage buffers, sets without update-after-bind (maxPerStageDescriptorStorageBuffers)", t.v[B], p.maxPerStageDescriptorStorageBuffers);
    check(w.c_str(), "sampled images, sets without update-after-bind (maxPerStageDescriptorSampledImages)", t.v[I], p.maxPerStageDescriptorSampledImages);
    check(w.c_str(), "storage images, sets without update-after-bind (maxPerStageDescriptorStorageImages)", t.v[SI], p.maxPerStageDescriptorStorageImages);
    check(w.c_str(), "input attachments, sets without update-after-bind (maxPerStageDescriptorInputAttachments)", t.v[IA], p.maxPerStageDescriptorInputAttachments);
    check(w.c_str(), "resources, sets without update-after-bind (maxPerStageResources)", t.resources(), p.maxPerStageResources);
    check(w.c_str(), "samplers, all sets (maxPerStageDescriptorUpdateAfterBindSamplers)", x.v[S], u.maxPerStageDescriptorUpdateAfterBindSamplers);
    check(w.c_str(), "uniform buffers, all sets (maxPerStageDescriptorUpdateAfterBindUniformBuffers)", x.v[U], u.maxPerStageDescriptorUpdateAfterBindUniformBuffers);
    check(w.c_str(), "storage buffers, all sets (maxPerStageDescriptorUpdateAfterBindStorageBuffers)", x.v[B], u.maxPerStageDescriptorUpdateAfterBindStorageBuffers);
    check(w.c_str(), "sampled images, all sets (maxPerStageDescriptorUpdateAfterBindSampledImages)", x.v[I], u.maxPerStageDescriptorUpdateAfterBindSampledImages);
    check(w.c_str(), "storage images, all sets (maxPerStageDescriptorUpdateAfterBindStorageImages)", x.v[SI], u.maxPerStageDescriptorUpdateAfterBindStorageImages);
    check(w.c_str(), "input attachments, all sets (maxPerStageDescriptorUpdateAfterBindInputAttachments)", x.v[IA], u.maxPerStageDescriptorUpdateAfterBindInputAttachments);
    check(w.c_str(), "resources, all sets (maxPerStageUpdateAfterBindResources)", x.resources(), u.maxPerStageUpdateAfterBindResources);
    for (int k = 0; k < kKinds; ++k)
      most.v[k] = std::max(most.v[k], t.v[k]), mostAll.v[k] = std::max(mostAll.v[k], x.v[k]);
    mostRes = std::max(mostRes, t.resources()), mostAllRes = std::max(mostAllRes, x.resources());
  }
  {
    const Tally& t = plainWhole;
    const Tally& x = allWhole;
    check(at.c_str(), "samplers, sets without update-after-bind (maxDescriptorSetSamplers)", t.v[S], p.maxDescriptorSetSamplers);
    check(at.c_str(), "uniform buffers, sets without update-after-bind (maxDescriptorSetUniformBuffers)", t.v[U], p.maxDescriptorSetUniformBuffers);
    check(at.c_str(), "dynamic uniform buffers, sets without update-after-bind (maxDescriptorSetUniformBuffersDynamic)", t.v[UD], p.maxDescriptorSetUniformBuffersDynamic);
    check(at.c_str(), "storage buffers, sets without update-after-bind (maxDescriptorSetStorageBuffers)", t.v[B], p.maxDescriptorSetStorageBuffers);
    check(at.c_str(), "dynamic storage buffers, sets without update-after-bind (maxDescriptorSetStorageBuffersDynamic)", t.v[BD], p.maxDescriptorSetStorageBuffersDynamic);
    check(at.c_str(), "sampled images, sets without update-after-bind (maxDescriptorSetSampledImages)", t.v[I], p.maxDescriptorSetSampledImages);
    check(at.c_str(), "storage images, sets without update-after-bind (maxDescriptorSetStorageImages)", t.v[SI], p.maxDescriptorSetStorageImages);
    check(at.c_str(), "input attachments, sets without update-after-bind (maxDescriptorSetInputAttachments)", t.v[IA], p.maxDescriptorSetInputAttachments);
    check(at.c_str(), "samplers, all sets (maxDescriptorSetUpdateAfterBindSamplers)", x.v[S], u.maxDescriptorSetUpdateAfterBindSamplers);
    check(at.c_str(), "uniform buffers, all sets (maxDescriptorSetUpdateAfterBindUniformBuffers)", x.v[U], u.maxDescriptorSetUpdateAfterBindUniformBuffers);
    check(at.c_str(), "dynamic uniform buffers, all sets (maxDescriptorSetUpdateAfterBindUniformBuffersDynamic)", x.v[UD], u.maxDescriptorSetUpdateAfterBindUniformBuffersDynamic);
    check(at.c_str(), "storage buffers, all sets (maxDescriptorSetUpdateAfterBindStorageBuffers)", x.v[B], u.maxDescriptorSetUpdateAfterBindStorageBuffers);
    check(at.c_str(), "dynamic storage buffers, all sets (maxDescriptorSetUpdateAfterBindStorageBuffersDynamic)", x.v[BD], u.maxDescriptorSetUpdateAfterBindStorageBuffersDynamic);
    check(at.c_str(), "sampled images, all sets (maxDescriptorSetUpdateAfterBindSampledImages)", x.v[I], u.maxDescriptorSetUpdateAfterBindSampledImages);
    check(at.c_str(), "storage images, all sets (maxDescriptorSetUpdateAfterBindStorageImages)", x.v[SI], u.maxDescriptorSetUpdateAfterBindStorageImages);
    check(at.c_str(), "input attachments, all sets (maxDescriptorSetUpdateAfterBindInputAttachments)", x.v[IA], u.maxDescriptorSetUpdateAfterBindInputAttachments);
  }
  if (g_simulated)
    std::fprintf(stderr, "[vk-limits] pipeline layout %llu: %u sets (%u update-after-bind%s), a stage at most: sets without "
                 "update-after-bind: resources %llu, samplers %llu, sampled images %llu, uniform buffers %llu, storage buffers %llu, "
                 "storage images %llu; all sets: resources %llu, sampled images %llu; the layout's sets without update-after-bind: "
                 "samplers %llu, sampled images %llu, storage buffers %llu (dynamic %llu), uniform buffers %llu (dynamic %llu); over a "
                 "limit so far: %llu\n",
                 static_cast<unsigned long long>(n), ci->setLayoutCount, uabSets, unknown ? ", some not seen made" : "",
                 static_cast<unsigned long long>(mostRes), static_cast<unsigned long long>(most.v[S]), static_cast<unsigned long long>(most.v[I]),
                 static_cast<unsigned long long>(most.v[U]), static_cast<unsigned long long>(most.v[B]),
                 static_cast<unsigned long long>(most.v[SI]), static_cast<unsigned long long>(mostAllRes),
                 static_cast<unsigned long long>(mostAll.v[I]), static_cast<unsigned long long>(plainWhole.v[S]),
                 static_cast<unsigned long long>(plainWhole.v[I]), static_cast<unsigned long long>(plainWhole.v[B]),
                 static_cast<unsigned long long>(plainWhole.v[BD]), static_cast<unsigned long long>(plainWhole.v[U]),
                 static_cast<unsigned long long>(plainWhole.v[UD]), static_cast<unsigned long long>(g_n.over));
  return r;
}

VKAPI_ATTR VkResult VKAPI_CALL pool_made(VkDevice dev, const VkDescriptorPoolCreateInfo* ci, const VkAllocationCallbacks* a,
                                         VkDescriptorPool* out) {
  const VkResult r = g_realPool(dev, ci, a, out);
  if (r != VK_SUCCESS || ci == nullptr || (ci->flags & VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT) == 0)
    return r;
  std::lock_guard lock{g_lock};
  for (uint32_t i = 0; i < ci->poolSizeCount; ++i)
    g_uabPoolDescriptors += ci->pPoolSizes[i].descriptorCount;
  check("the update-after-bind pools made", "descriptors (maxUpdateAfterBindDescriptorsInAllPools)", g_uabPoolDescriptors,
        g_uab.maxUpdateAfterBindDescriptorsInAllPools);
  return r;
}
}  // namespace

bool simulate(VkPhysicalDeviceLimits& plain, VkPhysicalDeviceDescriptorIndexingProperties& uab, uint32_t& pushDescriptors) noexcept {
  const char* v = std::getenv("AURORA_TEST_LIMITS");
  if (v == nullptr || std::strcmp(v, "intel") != 0)
    return false;
  // the Windows Intel UHD driver's (vulkan.gpuinfo.org 30486: driver 101.5518; 38533: UHD 770, 101.6464; the same numbers)
  plain.maxBoundDescriptorSets = 32;
  plain.maxPerStageDescriptorSamplers = 64, plain.maxPerStageDescriptorUniformBuffers = 200;
  plain.maxPerStageDescriptorStorageBuffers = 200, plain.maxPerStageDescriptorSampledImages = 200;
  plain.maxPerStageDescriptorStorageImages = 16, plain.maxPerStageDescriptorInputAttachments = 7, plain.maxPerStageResources = 200;
  plain.maxDescriptorSetSamplers = 576, plain.maxDescriptorSetUniformBuffers = 1800, plain.maxDescriptorSetUniformBuffersDynamic = 16;
  plain.maxDescriptorSetStorageBuffers = 1800, plain.maxDescriptorSetStorageBuffersDynamic = 16;
  plain.maxDescriptorSetSampledImages = 1800, plain.maxDescriptorSetStorageImages = 144, plain.maxDescriptorSetInputAttachments = 7;
  plain.maxPushConstantsSize = std::min<uint32_t>(plain.maxPushConstantsSize, 256);
  constexpr uint32_t M = 1048576;
  uab.maxUpdateAfterBindDescriptorsInAllPools = M;
  uab.maxPerStageDescriptorUpdateAfterBindSamplers = M, uab.maxPerStageDescriptorUpdateAfterBindUniformBuffers = M;
  uab.maxPerStageDescriptorUpdateAfterBindStorageBuffers = M, uab.maxPerStageDescriptorUpdateAfterBindSampledImages = M;
  uab.maxPerStageDescriptorUpdateAfterBindStorageImages = M, uab.maxPerStageDescriptorUpdateAfterBindInputAttachments = M;
  uab.maxPerStageUpdateAfterBindResources = M;
  uab.maxDescriptorSetUpdateAfterBindSamplers = M, uab.maxDescriptorSetUpdateAfterBindUniformBuffers = M;
  uab.maxDescriptorSetUpdateAfterBindUniformBuffersDynamic = 16, uab.maxDescriptorSetUpdateAfterBindStorageBuffers = M;
  uab.maxDescriptorSetUpdateAfterBindStorageBuffersDynamic = 16, uab.maxDescriptorSetUpdateAfterBindSampledImages = M;
  uab.maxDescriptorSetUpdateAfterBindStorageImages = M, uab.maxDescriptorSetUpdateAfterBindInputAttachments = M;
  pushDescriptors = std::min<uint32_t>(pushDescriptors, 32);
  static std::once_flag said;
  std::call_once(said, [] {
    std::fprintf(stderr, "[vk-limits] AURORA_TEST_LIMITS=intel: every device's descriptor limits replaced by the Windows Intel UHD "
                         "driver's (plain: 200 sampled images, 64 samplers, 200 resources a stage; update-after-bind: 1,048,576)\n");
  });
  g_simulated = true;
  return true;
}

void watch(const VkPhysicalDeviceLimits& plain, const VkPhysicalDeviceDescriptorIndexingProperties& uab, uint32_t pushDescriptors) noexcept {
  g_plain = plain, g_uab = uab, g_push = pushDescriptors;
  g_uab.pNext = nullptr;
  // (make_device has just fetched the device's own entry points: each is taken as the real one and the check put in its place)
  if (vkCreateDescriptorSetLayout != nullptr && vkCreateDescriptorSetLayout != set_layout_made)
    g_realSet = vkCreateDescriptorSetLayout, vkCreateDescriptorSetLayout = set_layout_made;
  if (vkCreatePipelineLayout != nullptr && vkCreatePipelineLayout != pipeline_layout_made)
    g_realPipe = vkCreatePipelineLayout, vkCreatePipelineLayout = pipeline_layout_made;
  if (vkCreateDescriptorPool != nullptr && vkCreateDescriptorPool != pool_made)
    g_realPool = vkCreateDescriptorPool, vkCreateDescriptorPool = pool_made;
}
}  // namespace aurora::vk::limits
