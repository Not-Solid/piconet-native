// THE DRAWS' DESCRIPTOR SETS AND PIPELINE LAYOUTS ON THE VULKAN BACKEND (sets.hpp says what and why; render1-vk7)
#include "sets.hpp"
#include "frame.hpp"  // (render1-vk77: retire)
#include "table.hpp"  // (render1-vk93: the texture table)

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace aurora::vk::sets {
namespace {
uint64_t mix(uint64_t h, uint64_t v) noexcept { return (h ^ (v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2))) * 0x100000001B3ull; }

std::mutex g_contentLock;
std::deque<Content> g_contents;                     // (index + 1 = the id; never erased: a pointer stays good)
std::unordered_map<uint64_t, std::vector<uint64_t>> g_byHash;

std::mutex g_layoutLock;
std::map<uint64_t, VkDescriptorSetLayout> g_setLayouts;  // by set shape
std::map<uint64_t, std::unique_ptr<Layout>> g_layouts;   // by text shape
Counts g_counts;

// (render1-vk77, C2) the content ids that contain a handle (forget: each dies with it) and the ones dead since the worker last looked
std::unordered_map<uint64_t, std::vector<uint64_t>> g_byHandle;
std::vector<uint64_t> g_dead;
// (the render worker's) THE KEPT SETS by content id (index id - 1): each content's sets by set layout; the pools they come from
// (sets freed one by one: FREE_DESCRIPTOR_SET)
struct Kept {
  VkDescriptorSetLayout l;
  VkDescriptorSet s;
  VkDescriptorPool p;
};
struct ById {
  std::vector<Kept> sets;
  bool dead = false;
};
std::vector<ById> g_kept;
std::vector<VkDescriptorPool> g_pools;
size_t g_poolAt = 0;
StandIns g_in;

// one GLSL binding line: `layout(set = S, binding = B) uniform texture2DArray x;` / `... uniform sampler x;` (either with `x[N]`:
// an array of N, render1-vk38) / `layout(set = S, binding = B, std430) readonly buffer B_x {` / `... std140) uniform B_x {`
bool read_binding(const std::string& text, size_t at, uint32_t& s, uint32_t& b, VkDescriptorType& t, bool& array, uint32_t& count) {
  const char* p = text.c_str() + at + std::strlen("layout(set = ");
  char* e = nullptr;
  s = static_cast<uint32_t>(std::strtoul(p, &e, 10));
  if (std::strncmp(e, ", binding = ", 12) != 0)
    return false;
  b = static_cast<uint32_t>(std::strtoul(e + 12, &e, 10));
  array = false;
  count = 1;
  if (std::strncmp(e, ", std430)", 9) == 0) {
    t = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  } else if (std::strncmp(e, ", std140)", 9) == 0) {
    t = s == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
  } else if (std::strncmp(e, ") uniform texture", 17) == 0) {
    t = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    const char* sp = std::strchr(e + 17, ' ');
    array = sp != nullptr && std::string_view(e + 17, static_cast<size_t>(sp - (e + 17))).find("Array") != std::string_view::npos;
  } else if (std::strncmp(e, ") uniform sampler", 17) == 0) {
    t = VK_DESCRIPTOR_TYPE_SAMPLER;
  } else {
    return false;
  }
  if (t == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || t == VK_DESCRIPTOR_TYPE_SAMPLER) {
    const char* semi = std::strchr(e, ';');
    const char* lb = std::strchr(e, '[');
    if (semi != nullptr && lb != nullptr && lb < semi)
      count = static_cast<uint32_t>(std::strtoul(lb + 1, nullptr, 10));
  }
  if (t == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && !array && b == 0 && count == table::kSlots)  // (render1-vk93: the texture table)
    return s < 4;
  return s < 4 && b < kMost && count >= 1 && b + count <= kMost;
}
VkDescriptorSetLayout set_layout(const Dev& d, const Layout& l, uint32_t s) {  // (g_layoutLock held)
  auto& slot = g_setLayouts[l.shape[s]];
  if (slot != VK_NULL_HANDLE)
    return slot;
  const bool table = ((l.table >> s) & 1u) != 0;
  std::vector<VkDescriptorSetLayoutBinding> bs;
  for (uint32_t b = 0; b < kMost; ++b)
    if ((l.used[s] >> b) & 1u)
      bs.push_back({b, l.type[s][b], table ? l.tableCount[s] : l.count[s][b], VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                    nullptr});
  VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  ci.bindingCount = static_cast<uint32_t>(bs.size()), ci.pBindings = bs.data();
  // (intel-1) THE TEXTURE TABLE's SET IS UPDATE-AFTER-BIND (table.hpp): its descriptors count against the device's update-after-bind
  // limits only (requirements.hpp; Intel's plain 200 sampled images a stage cannot hold it). Its versions are still never written
  // once bound (table.cpp: copied on a change), so the flag changes no write; its pools are update-after-bind ones (table.cpp)
  std::vector<VkDescriptorBindingFlags> flags(bs.size(), table ? VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT : 0);
  VkDescriptorSetLayoutBindingFlagsCreateInfo fi{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
  fi.bindingCount = static_cast<uint32_t>(flags.size()), fi.pBindingFlags = flags.data();
  if (table)
    ci.pNext = &fi, ci.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
  if (vkCreateDescriptorSetLayout(d.dev, &ci, nullptr, &slot) != VK_SUCCESS)
    slot = VK_NULL_HANDLE;
  ++g_counts.setLayouts;
  return slot;
}
VkDescriptorPool new_pool(const Dev& d) {
  const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4096}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 512},
                                        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 512}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8192},
                                        {VK_DESCRIPTOR_TYPE_SAMPLER, 8192}};
  VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  ci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;  // (render1-vk77: a dead content's sets freed one by one)
  ci.maxSets = 2048, ci.poolSizeCount = static_cast<uint32_t>(std::size(sizes)), ci.pPoolSizes = sizes;
  VkDescriptorPool p = VK_NULL_HANDLE;
  if (vkCreateDescriptorPool(d.dev, &ci, nullptr, &p) != VK_SUCCESS)
    return VK_NULL_HANDLE;
  return p;
}
}  // namespace

uint64_t id_of(const Content& c) noexcept {
  uint64_t h = c.uniformRange;
  for (uint64_t v : c.h)
    h = mix(h, v);
  std::lock_guard lock{g_contentLock};
  auto& ids = g_byHash[h];
  for (uint64_t id : ids)
    if (std::memcmp(&g_contents[id - 1], &c, sizeof c) == 0)
      return id;
  g_contents.push_back(c);
  const uint64_t id = g_contents.size();
  ids.push_back(id);
  for (uint32_t b = 0; b < kMost; ++b)  // (render1-vk77: the content dies with any of its handles, forget)
    if (c.h[b] != 0 && std::find(c.h, c.h + b, c.h[b]) == c.h + b)
      g_byHandle[c.h[b]].push_back(id);
  ++g_counts.contents;
  return id;
}
const Content* content(uint64_t id) noexcept {
  std::lock_guard lock{g_contentLock};
  return id != 0 && id <= g_contents.size() ? &g_contents[id - 1] : nullptr;
}

void forget(uint64_t handle) noexcept {
  if (handle == 0)
    return;
  table::forget(handle);  // (render1-vk93: a slot of the texture table that holds it holds the stand-in from the next version)
  std::lock_guard lock{g_contentLock};
  const auto it = g_byHandle.find(handle);
  if (it == g_byHandle.end())
    return;
  for (const uint64_t id : it->second) {
    const Content& c = g_contents[id - 1];
    uint64_t h = c.uniformRange;
    for (uint64_t v : c.h)
      h = mix(h, v);
    if (const auto hi = g_byHash.find(h); hi != g_byHash.end()) {
      std::erase(hi->second, id);  // (a new content of the same handle values is a new id: its handle is another object)
      if (hi->second.empty())
        g_byHash.erase(hi);
    }
    g_dead.push_back(id);
  }
  g_byHandle.erase(it);
}

const Layout* layout_of(const Dev& d, const std::string& vert, const std::string& frag) noexcept {
  Layout l;
  for (const std::string* text : {&vert, &frag})
    for (size_t at = text->find("layout(set = "); at != std::string::npos; at = text->find("layout(set = ", at + 1)) {
      uint32_t s = 0, b = 0, count = 1;
      VkDescriptorType t{};
      bool array = false;
      if (!read_binding(*text, at, s, b, t, array, count))
        continue;
      if (count > kMost)  // (render1-vk93: the texture table, read_binding's)
        l.table |= 1u << s, l.tableCount[s] = count, count = 1;
      l.used[s] |= 1u << b, l.type[s][b] = t, l.count[s][b] = static_cast<uint8_t>(count);
      if (array)
        l.arrays[s] |= 1u << b;
      l.sets = std::max(l.sets, s + 1);
    }
  uint64_t key = l.sets;
  for (uint32_t s = 0; s < 4; ++s) {
    uint64_t k = l.used[s];
    for (uint32_t b = 0; b < kMost; ++b)
      if ((l.used[s] >> b) & 1u)
        k = mix(k, static_cast<uint64_t>(l.count[s][b]) << 40 | static_cast<uint64_t>(l.type[s][b]) << 8 | b);
    k = mix(k, l.tableCount[s]);
    l.shape[s] = l.used[s] != 0 ? k | 1u : 0;
    key = mix(key, l.shape[s]);
  }
  for (uint32_t b = 0; b < kMost; ++b)
    l.dynamic += ((l.used[0] >> b) & 1u) != 0 && l.type[0][b] == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
  std::lock_guard lock{g_layoutLock};
  auto& slot = g_layouts[key];
  if (slot)
    return slot.get();
  auto made = std::make_unique<Layout>(l);
  for (uint32_t s = 0; s < l.sets; ++s)
    made->set[s] = set_layout(d, *made, s);  // (an empty set: a layout of no bindings, never bound)
  VkPipelineLayoutCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  ci.setLayoutCount = l.sets, ci.pSetLayouts = made->set;
  if (vkCreatePipelineLayout(d.dev, &ci, nullptr, &made->layout) != VK_SUCCESS)
    made->layout = VK_NULL_HANDLE;
  ++g_counts.layouts;
  slot = std::move(made);
  return slot.get();
}

// ---- (render1-vk77, C2) THE KEPT SETS: a set is made once a (set layout, content) and kept until a handle of its content is let go
// (forget: the content is dead from then; frame_begin lets its sets go once the GPU is past every frame that may bind them) ----
namespace {
VkDescriptorSet allocate(const Dev& d, VkDescriptorSetLayout sl, VkDescriptorPool& from) {
  VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  ai.descriptorSetCount = 1, ai.pSetLayouts = &sl;
  VkDescriptorSet set = VK_NULL_HANDLE;
  // the pool of the last make first, then the others (their freed sets: a dead content's), then a new one
  const size_t n = g_pools.size();
  for (size_t i = 0; i < n; ++i) {
    const size_t at = (g_poolAt + i) % n;
    ai.descriptorPool = g_pools[at];
    if (vkAllocateDescriptorSets(d.dev, &ai, &set) == VK_SUCCESS) {
      g_poolAt = at, from = g_pools[at];
      return set;
    }
  }
  const VkDescriptorPool p = new_pool(d);
  if (p == VK_NULL_HANDLE)
    return VK_NULL_HANDLE;
  g_pools.push_back(p);
  ai.descriptorPool = p;
  if (vkAllocateDescriptorSets(d.dev, &ai, &set) == VK_SUCCESS) {
    g_poolAt = n, from = p;
    return set;
  }
  return VK_NULL_HANDLE;
}
// the kept set of (sl, id), else made by `write`; null: a dead content, or none could be made
template <class Write>
VkDescriptorSet kept(const Dev& d, VkDescriptorSetLayout sl, uint64_t id, Write&& write) {
  if (id == 0 || sl == VK_NULL_HANDLE)
    return VK_NULL_HANDLE;
  if (id > g_kept.size())
    g_kept.resize(id + 256);
  ById& b = g_kept[id - 1];
  if (b.dead)
    return ++g_counts.deadAsked, VK_NULL_HANDLE;
  for (const Kept& k : b.sets)
    if (k.l == sl)
      return k.s;
  const Content* c = content(id);
  if (c == nullptr)
    return VK_NULL_HANDLE;
  const auto t0 = std::chrono::steady_clock::now();
  Kept k{sl, VK_NULL_HANDLE, VK_NULL_HANDLE};
  k.s = allocate(d, sl, k.p);
  if (k.s == VK_NULL_HANDLE)
    return VK_NULL_HANDLE;
  write(k.s, *c);
  b.sets.push_back(k);
  ++g_counts.setsMade, ++g_counts.setsKept;
  g_counts.makeMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();  // (amd-5)
  return k.s;
}
}  // namespace

const StandIns& stand_ins() noexcept { return g_in; }
void frame_begin(const Dev& d, const StandIns& s) noexcept {
  g_in = s;
  std::vector<uint64_t> dead;
  {
    std::lock_guard lock{g_contentLock};
    dead.swap(g_dead);
  }
  if (dead.empty())
    return;
  std::vector<std::pair<VkDescriptorPool, VkDescriptorSet>> free;
  for (const uint64_t id : dead) {
    if (id > g_kept.size())
      g_kept.resize(id + 256);
    ById& b = g_kept[id - 1];
    if (b.dead)
      continue;
    b.dead = true;
    for (const Kept& k : b.sets)
      free.emplace_back(k.p, k.s);
    g_counts.setsKept -= b.sets.size(), g_counts.setsLetGo += b.sets.size(), ++g_counts.deadContents;
    b.sets.clear(), b.sets.shrink_to_fit();
  }
  if (!free.empty())
    retire([dev = d.dev, free = std::move(free)] {  // (the frames that may bind them done: vk.hpp retire)
      for (const auto& [p, s] : free)
        vkFreeDescriptorSets(dev, p, 1, &s);
    });
}

VkDescriptorSet set_for(const Dev& d, const Layout& l, uint32_t s, uint64_t id) noexcept {
  if (s >= l.sets || l.shape[s] == 0 || l.set[s] == VK_NULL_HANDLE)
    return VK_NULL_HANDLE;
  return kept(d, l.set[s], id, [&](VkDescriptorSet set, const Content& c) {
    VkDescriptorImageInfo ii[kMost]{};
    VkDescriptorBufferInfo bi[kMost]{};
    VkWriteDescriptorSet w[kMost];
    uint32_t n = 0;
    for (uint32_t b = 0; b < kMost; ++b) {
      if (((l.used[s] >> b) & 1u) == 0)
        continue;
      VkWriteDescriptorSet& x = w[n++];
      x = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
      const uint32_t cnt = std::max<uint32_t>(l.count[s][b], 1);  // (an array binding: its elements from h[b + i], each empty one a stand-in)
      x.dstSet = set, x.dstBinding = b, x.descriptorCount = cnt, x.descriptorType = l.type[s][b];
      const uint64_t h = c.h[b];
      switch (l.type[s][b]) {
      case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
        for (uint32_t i = 0; i < cnt; ++i) {
          const uint64_t hi = c.h[b + i];
          ii[b + i].imageView = hi != 0 ? reinterpret_cast<VkImageView>(hi) : ((l.arrays[s] >> b) & 1u) ? g_in.imageArray : g_in.image;
          ii[b + i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        x.pImageInfo = &ii[b];
        break;
      case VK_DESCRIPTOR_TYPE_SAMPLER:
        for (uint32_t i = 0; i < cnt; ++i) {
          const uint64_t hi = c.h[b + i];
          ii[b + i].sampler = hi != 0 ? reinterpret_cast<VkSampler>(hi) : g_in.sampler;
        }
        x.pImageInfo = &ii[b];
        break;
      default:
        bi[b].buffer = h != 0 ? reinterpret_cast<VkBuffer>(h) : g_in.buffer;
        bi[b].range = l.type[s][b] == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC && h != 0 && c.uniformRange != 0 ? c.uniformRange
                      : l.type[s][b] == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC                              ? 256
                                                                                                               : VK_WHOLE_SIZE;
        x.pBufferInfo = &bi[b];
        break;
      }
    }
    vkUpdateDescriptorSets(d.dev, n, w, 0, nullptr);
  });
}

VkDescriptorSet group_set(const Dev& d, VkDescriptorSetLayout sl, uint64_t id) noexcept {
  return kept(d, sl, id, [&](VkDescriptorSet set, const Content& c) {
    VkDescriptorImageInfo ii[8], si[8];
    for (uint32_t i = 0; i < 8; ++i) {
      ii[i] = {VK_NULL_HANDLE, c.h[i] != 0 ? reinterpret_cast<VkImageView>(c.h[i]) : g_in.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      si[i] = {c.h[8 + i] != 0 ? reinterpret_cast<VkSampler>(c.h[8 + i]) : g_in.sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
    }
    VkWriteDescriptorSet w[2];
    w[0] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w[0].dstSet = set, w[0].dstBinding = 0, w[0].descriptorCount = 8, w[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, w[0].pImageInfo = ii;
    w[1] = w[0];
    w[1].dstBinding = 1, w[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER, w[1].pImageInfo = si;
    vkUpdateDescriptorSets(d.dev, 2, w, 0, nullptr);
  });
}

VkDescriptorSet buffers_set(const Dev& d, VkDescriptorSetLayout sl, uint64_t id, uint32_t n) noexcept {
  return kept(d, sl, id, [&](VkDescriptorSet set, const Content& c) {
    VkDescriptorBufferInfo bi[kMost];
    VkWriteDescriptorSet w[kMost];
    for (uint32_t b = 0; b < n && b < kMost; ++b) {
      bi[b] = {c.h[b] != 0 ? reinterpret_cast<VkBuffer>(c.h[b]) : g_in.buffer, 0, VK_WHOLE_SIZE};
      w[b] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
      w[b].dstSet = set, w[b].dstBinding = b, w[b].descriptorCount = 1, w[b].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      w[b].pBufferInfo = &bi[b];
    }
    vkUpdateDescriptorSets(d.dev, std::min(n, kMost), w, 0, nullptr);
  });
}

Counts counts() noexcept {
  std::lock_guard lock{g_layoutLock};
  Counts c = g_counts;
  return c;
}
}  // namespace aurora::vk::sets
