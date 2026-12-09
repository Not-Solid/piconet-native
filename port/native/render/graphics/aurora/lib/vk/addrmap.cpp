// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// (amd-6) THE FAULT ADDRESS's OWNER (addrmap.hpp says what and why).
#include "addrmap.hpp"

#include "vk.hpp"  // (vk_try)
#include "../gfx/pipeline_cache.hpp"  // (ms_since_process_start)

#include <cstdio>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace aurora::vk::addrmap {
namespace {
struct Range {  // (one of the driver's reports)
  uint64_t base = 0, size = 0, handle = 0;
  VkObjectType type = VK_OBJECT_TYPE_UNKNOWN;
  bool bound = true;
  double ms = 0;
};
struct Ours {
  const char* kind = "";
  const char* what = "";
  uint64_t memory = 0;
  VkDeviceSize offset = 0, size = 0;  // (size 0: to the memory's end)
  bool dead = false;
  double madeMs = 0, deadMs = 0;
};
std::mutex g_lk;
std::vector<Range> g_ranges;  // (every report, in order; at most kMost)
constexpr size_t kMost = 200000;
uint64_t g_lost = 0;  // (reports past kMost)
std::unordered_map<uint64_t, Ours> g_ours;
VkDebugUtilsMessengerEXT g_messenger = VK_NULL_HANDLE;
bool g_reported = false;  // (the device's feature enabled)
PFN_vkBindBufferMemory g_realBindBuffer = nullptr;
PFN_vkBindImageMemory g_realBindImage = nullptr;

const char* type_name(VkObjectType t) {
  switch (t) {
  case VK_OBJECT_TYPE_DEVICE_MEMORY: return "memory";
  case VK_OBJECT_TYPE_BUFFER: return "buffer";
  case VK_OBJECT_TYPE_IMAGE: return "image";
  default: return "an object";
  }
}

VKAPI_ATTR VkBool32 VKAPI_CALL reported(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT type,
                                        const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
  if ((type & VK_DEBUG_UTILS_MESSAGE_TYPE_DEVICE_ADDRESS_BINDING_BIT_EXT) == 0 || data == nullptr)
    return VK_FALSE;
  for (auto* p = static_cast<const VkBaseInStructure*>(data->pNext); p != nullptr; p = p->pNext) {
    if (p->sType != VK_STRUCTURE_TYPE_DEVICE_ADDRESS_BINDING_CALLBACK_DATA_EXT)
      continue;
    const auto* b = reinterpret_cast<const VkDeviceAddressBindingCallbackDataEXT*>(p);
    Range r;
    r.base = b->baseAddress, r.size = b->size, r.bound = b->bindingType == VK_DEVICE_ADDRESS_BINDING_TYPE_BIND_EXT;
    r.ms = gfx::ms_since_process_start();
    if (data->objectCount > 0 && data->pObjects != nullptr)
      r.handle = data->pObjects[0].objectHandle, r.type = data->pObjects[0].objectType;
    std::lock_guard lk{g_lk};
    if (g_ranges.size() < kMost)
      g_ranges.push_back(r);
    else
      ++g_lost;
  }
  return VK_FALSE;
}

VKAPI_ATTR VkResult VKAPI_CALL bind_buffer(VkDevice d, VkBuffer b, VkDeviceMemory m, VkDeviceSize off) {
  made(reinterpret_cast<uint64_t>(b), "buffer", m, off, 0, "a plain buffer (host_buffer or another vkBindBufferMemory)");
  return g_realBindBuffer(d, b, m, off);
}
VKAPI_ATTR VkResult VKAPI_CALL bind_image(VkDevice d, VkImage i, VkDeviceMemory m, VkDeviceSize off) {
  made(reinterpret_cast<uint64_t>(i), "image", m, off, 0, "a plain image (a target: image() or another vkBindImageMemory)");
  return g_realBindImage(d, i, m, off);
}
}  // namespace

bool on() noexcept {
  static const bool s_on = vk_try("addrmap");
  return s_on;
}
bool want_instance_extension() noexcept { return on(); }
void instance_made(VkInstance inst, bool debugUtils) noexcept {
  if (!on())
    return;
  if (!debugUtils) {
    std::fprintf(stderr, "[vk] (amd-6) AURORA_VK_TRY addrmap: VK_EXT_debug_utils not offered: the GPU addresses stay unknown\n");
    return;
  }
  const auto make = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(inst, "vkCreateDebugUtilsMessengerEXT"));
  if (make == nullptr)
    return;
  VkDebugUtilsMessengerCreateInfoEXT ci{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
  ci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT |
                       VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
  ci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_DEVICE_ADDRESS_BINDING_BIT_EXT;
  ci.pfnUserCallback = &reported;
  const VkResult r = make(inst, &ci, nullptr, &g_messenger);
  std::fprintf(stderr, "[vk] (amd-6) AURORA_VK_TRY addrmap: the address binding messenger %s\n", r == VK_SUCCESS ? "made" : "NOT made");
}
bool want_device_feature(VkPhysicalDevice phys, bool listed, VkPhysicalDeviceAddressBindingReportFeaturesEXT& feature) noexcept {
  if (!on() || g_messenger == VK_NULL_HANDLE)
    return false;
  VkPhysicalDeviceAddressBindingReportFeaturesEXT q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ADDRESS_BINDING_REPORT_FEATURES_EXT};
  VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &q};
  if (listed)
    vkGetPhysicalDeviceFeatures2(phys, &f2);
  g_reported = listed && q.reportAddressBinding != VK_FALSE;
  std::fprintf(stderr, "[vk] (amd-6) AURORA_VK_TRY addrmap: VK_EXT_device_address_binding_report %s\n",
               g_reported ? "enabled (the GPU addresses of our memory are told)" : listed ? "listed, its feature not offered" : "not offered");
  if (g_reported)
    feature.reportAddressBinding = VK_TRUE;
  return g_reported;
}
void install(const Dev&) noexcept {
  if (!on() || g_realBindBuffer != nullptr)
    return;
  g_realBindBuffer = vkBindBufferMemory, vkBindBufferMemory = &bind_buffer;
  g_realBindImage = vkBindImageMemory, vkBindImageMemory = &bind_image;
}
void made(uint64_t handle, const char* kind, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, const char* what) noexcept {
  if (!on() || handle == 0)
    return;
  Ours o;
  o.kind = kind, o.what = what, o.memory = reinterpret_cast<uint64_t>(memory), o.offset = offset, o.size = size;
  o.madeMs = gfx::ms_since_process_start();
  std::lock_guard lk{g_lk};
  g_ours[handle] = o;
}
void let_go(uint64_t handle) noexcept {
  if (!on() || handle == 0)
    return;
  std::lock_guard lk{g_lk};
  if (const auto it = g_ours.find(handle); it != g_ours.end())
    it->second.dead = true, it->second.deadMs = gfx::ms_since_process_start();
}

void say(uint64_t address, uint64_t precision) noexcept {
  if (!on() || !g_reported) {
    std::fprintf(stderr, "[vk] device fault: the address's owner: NOT LEARNT (the GPU addresses of the game's memory are not known to "
                 "it: %s)\n", !on() ? "AURORA_VK_TRY addrmap off" : "VK_EXT_device_address_binding_report not offered");
    return;
  }
  const uint64_t lo = precision > 1 ? address & ~(precision - 1) : address, hi = lo + (precision > 1 ? precision : 1);
  std::lock_guard lk{g_lk};
  std::fprintf(stderr, "[vk] device fault: the address 0x%016llx (0x%016llx..0x%016llx) against %zu reported ranges%s:\n",
               static_cast<unsigned long long>(address), static_cast<unsigned long long>(lo), static_cast<unsigned long long>(hi - 1),
               g_ranges.size(), g_lost != 0 ? " (some not kept)" : "");
  const auto ours_in = [&](const Range& r) {
    if (r.type != VK_OBJECT_TYPE_DEVICE_MEMORY)
      return;
    for (const auto& [h, o] : g_ours) {
      if (o.memory != r.handle)
        continue;
      const uint64_t a = r.base + o.offset, b = o.size != 0 ? a + o.size : r.base + r.size;
      if (a < hi && lo < b)
        std::fprintf(stderr, "[vk]       OURS: %s 0x%llx at its memory's offset %llu (%llu bytes), %s, made at %.0f ms%s\n", o.kind,
                     static_cast<unsigned long long>(h), static_cast<unsigned long long>(o.offset), static_cast<unsigned long long>(b - a),
                     o.what, o.madeMs, o.dead ? (", LET GO at " + std::to_string(static_cast<long long>(o.deadMs)) + " ms").c_str() : ", alive");
    }
  };
  const Range* below = nullptr;
  uint32_t said = 0;
  for (const Range& r : g_ranges) {
    if (r.base < hi && lo < r.base + r.size) {
      if (++said <= 24) {
        std::fprintf(stderr, "[vk]   IN: %s 0x%llx 0x%016llx..0x%016llx (%llu bytes), %s at %.0f ms\n", type_name(r.type),
                     static_cast<unsigned long long>(r.handle), static_cast<unsigned long long>(r.base),
                     static_cast<unsigned long long>(r.base + r.size - 1), static_cast<unsigned long long>(r.size),
                     r.bound ? "BOUND" : "UNBOUND (let go)", r.ms);
        if (r.bound)
          ours_in(r);
      }
    } else if (r.base + r.size <= lo && (below == nullptr || r.base + r.size > below->base + below->size)) {
      below = &r;
    }
  }
  if (said == 0)
    std::fprintf(stderr, "[vk]   IN: no reported range (never bound by this device)\n");
  if (below != nullptr)
    std::fprintf(stderr, "[vk]   JUST PAST: %s 0x%llx 0x%016llx..0x%016llx (%llu bytes, ends %llu bytes below), %s at %.0f ms\n",
                 type_name(below->type), static_cast<unsigned long long>(below->handle), static_cast<unsigned long long>(below->base),
                 static_cast<unsigned long long>(below->base + below->size - 1), static_cast<unsigned long long>(below->size),
                 static_cast<unsigned long long>(lo - (below->base + below->size)), below->bound ? "bound" : "unbound", below->ms);
}
}  // namespace aurora::vk::addrmap
