// THE TEXTURE TABLE (table.hpp says what and why; render1-vk93)
#include "table.hpp"
#include "frame.hpp"  // (retire)
#include "sets.hpp"   // (the stand-ins)
#include "vk.hpp"     // (amd-5: vk_try's tablecopy)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <memory>
#include <unordered_map>
#include <vector>

namespace aurora::vk::table {
namespace {
std::vector<uint64_t> g_view(kSlots, 0);  // what each slot binds from the next version
std::vector<uint8_t> g_dirty(kSlots, 0);
// (render1-vk123) A DEATH IS OF THE OBJECT, NOT OF THE HANDLE VALUE: the driver gives a destroyed view's value to the next view
// it makes, so a death queued before a slot's put is another object's (the emblem drawn twice: a live slot killed for good).
// One order for puts and deaths (forget is called before the destroy, so any view made after it is put after it): a slot dies
// only if its view was put before the death.
std::atomic<uint64_t> g_order{0};
std::vector<uint64_t> g_putAt(kSlots, 0);
std::vector<uint32_t> g_changed, g_free;
uint32_t g_next = 0;  // (slots never taken lie past it)
// (amd-5) each slot's STAMP: a new one at every mark (a view put, a death, a give); a version holds the stamps it was written with
std::vector<uint64_t> g_stamp(kSlots, 1);
uint64_t g_stampNext = 2;
struct Ver {
  VkDescriptorSet s = VK_NULL_HANDLE;
  VkDescriptorPool p = VK_NULL_HANDLE;
  VkDescriptorSetLayout l = VK_NULL_HANDLE;
  std::shared_ptr<std::vector<uint64_t>> held;  // (amd-5: the stamps it holds; null: the tablecopy way, none kept)
} g_cur;
// (amd-5) THE SPARES: versions the frames are done with, kept to be written again (the render worker's: retire runs there)
constexpr size_t kSparesMost = 16;
std::vector<Ver> g_spares;
std::vector<VkDescriptorPool> g_pools;
Counts g_n;
std::mutex g_deadLock;
std::vector<std::pair<uint64_t, uint64_t>> g_dead;  // (the view, its death's order)

inline double ms_now() noexcept {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void mark(uint32_t s, uint64_t view) noexcept {
  g_view[s] = view;
  g_stamp[s] = g_stampNext++;
  if (g_dirty[s] == 0)
    g_dirty[s] = 1, g_changed.push_back(s);
}
VkDescriptorSet allocate(const Dev& d, VkDescriptorSetLayout l, VkDescriptorPool& from) noexcept {
  const double t0 = ms_now();
  struct Clock {
    double t0;
    ~Clock() { g_n.allocMs += ms_now() - t0; }
  } clock{t0};
  ++g_n.allocated;
  VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  ai.descriptorSetCount = 1, ai.pSetLayouts = &l;
  VkDescriptorSet s = VK_NULL_HANDLE;
  for (VkDescriptorPool p : g_pools) {
    ai.descriptorPool = p;
    if (vkAllocateDescriptorSets(d.dev, &ai, &s) == VK_SUCCESS)
      return from = p, s;
  }
  const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kSlots * 4};
  VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  // (intel-1) an update-after-bind pool: the table's set layout is one (sets.cpp set_layout), so its sets come from such a pool only
  ci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT | VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
  ci.maxSets = 4, ci.poolSizeCount = 1, ci.pPoolSizes = &size;
  VkDescriptorPool p = VK_NULL_HANDLE;
  if (vkCreateDescriptorPool(d.dev, &ci, nullptr, &p) != VK_SUCCESS)
    return VK_NULL_HANDLE;
  g_pools.push_back(p), ++g_n.pools;
  ai.descriptorPool = p;
  if (vkAllocateDescriptorSets(d.dev, &ai, &s) != VK_SUCCESS)
    return VK_NULL_HANDLE;
  return from = p, s;
}
}  // namespace

uint32_t take() noexcept {
  uint32_t s;
  if (!g_free.empty())
    s = g_free.back(), g_free.pop_back();
  else if (g_next < kSlots)
    s = g_next++;
  else
    return ++g_n.full, UINT32_MAX;
  g_n.peak = std::max(g_n.peak, ++g_n.used);
  return s;
}
void put(uint32_t s, uint64_t view) noexcept {
  if (s >= kSlots)
    return;
  g_putAt[s] = g_order.fetch_add(1) + 1;
  if (g_view[s] != view || view != 0)  // (the same value put again may be another object: written again)
    mark(s, view);
}
void give(uint32_t s) noexcept {
  if (s >= kSlots)
    return;
  mark(s, 0);
  g_free.push_back(s), --g_n.used;
}
void forget(uint64_t view) noexcept {
  if (view == 0)
    return;
  std::lock_guard lock{g_deadLock};
  g_dead.emplace_back(view, g_order.fetch_add(1) + 1);
}

VkDescriptorSet set(const Dev& d, VkDescriptorSetLayout l) noexcept {
  // (the device takes kSampledImagesNeeded a stage and a set: required at its making, vk_core.inl, render1-vk96)
  if (l == VK_NULL_HANDLE)
    return ++g_n.refused, VK_NULL_HANDLE;
  {
    std::vector<std::pair<uint64_t, uint64_t>> dead;
    {
      std::lock_guard lock{g_deadLock};
      dead.swap(g_dead);
    }
    if (!dead.empty()) {
      std::unordered_map<uint64_t, uint64_t> gone;  // (each value's last death)
      for (const auto& [view, at] : dead)
        gone[view] = std::max(gone[view], at);
      for (uint32_t s = 0; s < g_next; ++s)
        if (g_view[s] != 0)
          if (const auto it = gone.find(g_view[s]); it != gone.end()) {
            if (g_putAt[s] < it->second)
              mark(s, 0);
            else
              ++g_n.reused;
          }
    }
  }
  const bool same = g_cur.s != VK_NULL_HANDLE && g_cur.l == l;
  if (same && g_changed.empty())
    return g_cur.s;
  const double tv0 = ms_now();
  const VkImageView standIn = sets::stand_ins().image;
  static const bool s_copy = vk_try("tablecopy");  // (amd-5: the old way, a comparison only)
  Ver v;
  v.l = l;
  if (!s_copy) {  // (amd-5) a spare of this layout, else a new set; then every slot whose stamp differs from what it holds
    for (size_t i = g_spares.size(); i-- > 0;)
      if (g_spares[i].l == l) {
        v = std::move(g_spares[i]);
        g_spares.erase(g_spares.begin() + static_cast<std::ptrdiff_t>(i));
        ++g_n.spares;
        break;
      }
  }
  if (v.s == VK_NULL_HANDLE) {
    v.s = allocate(d, l, v.p);
    if (v.s == VK_NULL_HANDLE)
      return ++g_n.refused, VK_NULL_HANDLE;
  }
  std::vector<VkDescriptorImageInfo> ii;
  std::vector<VkWriteDescriptorSet> w;
  const auto info = [&](uint32_t s) {
    return VkDescriptorImageInfo{VK_NULL_HANDLE, g_view[s] != 0 ? reinterpret_cast<VkImageView>(g_view[s]) : standIn, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  };
  double tu = 0;
  if (!s_copy) {
    if (!v.held)
      v.held = std::make_shared<std::vector<uint64_t>>(kSlots, 0);  // (0: no stamp is 0: every slot written)
    std::vector<uint64_t>& h = *v.held;
    // runs of consecutive slots that differ, one write each (a new set: one write of all)
    std::vector<std::pair<uint32_t, uint32_t>> runs;
    for (uint32_t s = 0; s < kSlots;) {
      if (h[s] == g_stamp[s]) {
        ++s;
        continue;
      }
      const uint32_t first = s;
      while (s < kSlots && h[s] != g_stamp[s])
        h[s] = g_stamp[s], ++s;
      runs.emplace_back(first, s - first);
    }
    size_t n = 0;
    for (const auto& r : runs)
      n += r.second;
    ii.reserve(n);
    w.reserve(runs.size());
    for (const auto& [first, count] : runs) {
      const size_t at = ii.size();
      for (uint32_t s = first; s < first + count; ++s)
        ii.push_back(info(s));
      VkWriteDescriptorSet x{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
      x.dstSet = v.s, x.dstBinding = 0, x.dstArrayElement = first, x.descriptorCount = count;
      x.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, x.pImageInfo = ii.data() + at;
      w.push_back(x);
    }
    const double t0 = ms_now();
    if (!w.empty())
      vkUpdateDescriptorSets(d.dev, static_cast<uint32_t>(w.size()), w.data(), 0, nullptr);
    tu = ms_now() - t0;
  } else if (same) {  // (AURORA_VK_TRY tablecopy) the last version copied whole, then the changed slots written over it
    VkCopyDescriptorSet c{VK_STRUCTURE_TYPE_COPY_DESCRIPTOR_SET};
    c.srcSet = g_cur.s, c.dstSet = v.s, c.descriptorCount = kSlots;
    double t0 = ms_now();
    vkUpdateDescriptorSets(d.dev, 0, nullptr, 1, &c);
    tu += ms_now() - t0;
    g_n.copied += kSlots;
    ii.reserve(g_changed.size());
    for (uint32_t s : g_changed)
      ii.push_back(info(s));
    w.resize(g_changed.size(), VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET});
    for (size_t i = 0; i < g_changed.size(); ++i) {
      w[i].dstSet = v.s, w[i].dstBinding = 0, w[i].dstArrayElement = g_changed[i], w[i].descriptorCount = 1;
      w[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, w[i].pImageInfo = &ii[i];
    }
    t0 = ms_now();
    vkUpdateDescriptorSets(d.dev, static_cast<uint32_t>(w.size()), w.data(), 0, nullptr);
    tu += ms_now() - t0;
  } else {  // (tablecopy: the first version, or another layout: every slot)
    ii.reserve(kSlots);
    for (uint32_t s = 0; s < kSlots; ++s)
      ii.push_back(info(s));
    w.resize(1, VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET});
    w[0].dstSet = v.s, w[0].dstBinding = 0, w[0].descriptorCount = kSlots, w[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    w[0].pImageInfo = ii.data();
    const double t0 = ms_now();
    vkUpdateDescriptorSets(d.dev, static_cast<uint32_t>(w.size()), w.data(), 0, nullptr);
    tu = ms_now() - t0;
  }
  g_n.written += ii.size(), g_n.writes += w.size(), ++g_n.versions, g_n.updateMs += tu;
  for (uint32_t s : g_changed)
    g_dirty[s] = 0;
  g_changed.clear();
  if (g_cur.s != VK_NULL_HANDLE)  // (after every frame that may bind it: a spare again, or freed)
    retire([dev = d.dev, old = std::move(g_cur)]() mutable {
      if (old.held && g_spares.size() < kSparesMost) {
        g_spares.push_back(std::move(old));
      } else {
        vkFreeDescriptorSets(dev, old.p, 1, &old.s);
        g_n.sparesFreed += old.held ? 1 : 0;
      }
    });
  g_cur = std::move(v);
  g_n.versionMs += ms_now() - tv0;
  return g_cur.s;
}

Counts counts() noexcept { return g_n; }
size_t spares_now() noexcept { return g_spares.size(); }
}  // namespace aurora::vk::table
