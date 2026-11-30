// THE GX PATH's SHARED VERTEX AND INDEX BUFFERS ON THE VULKAN BACKEND (gx_buffers.hpp says what and why; render1-vk7)
#include "gx_buffers.hpp"

#include "frame.hpp"
#include "sets.hpp"
#include "upload.hpp"
#include "../gfx/frame.hpp"
#include "../gfx/resources.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace aurora::vk::gxbuf {
namespace {
std::once_flag g_once;
Buf g_v{}, g_i{};
uint64_t g_vBytes = 0, g_iBytes = 0, g_set = 0;
uint32_t g_grows = 0;
uint64_t set_of(VkBuffer b) noexcept {
  sets::Content c;
  c.h[0] = reinterpret_cast<uint64_t>(b);
  return sets::id_of(c);
}
bool made() noexcept {
  std::call_once(g_once, [] {
    const Dev& d = device();
    if (d.dev == VK_NULL_HANDLE)
      return;
    g_vBytes = gfx::VertexBufferSize + gfx::retained_bytes(false), g_iBytes = gfx::IndexBufferSize + gfx::retained_bytes(true);
    g_v = mapped_buffer(d, g_vBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    g_i = mapped_buffer(d, g_iBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    g_set = set_of(g_v.b);
  });
  return g_v.p != nullptr && g_i.p != nullptr;
}
}  // namespace

VkBuffer vertices() noexcept { return made() ? g_v.b : VK_NULL_HANDLE; }
VkBuffer indices() noexcept { return made() ? g_i.b : VK_NULL_HANDLE; }
uint64_t vertices_set() noexcept { return made() ? g_set : 0; }

void write_retained(bool idx, uint32_t at, const uint8_t* data, size_t bytes) noexcept {
  if (!made())
    return;
  const Buf& b = idx ? g_i : g_v;
  const uint64_t room = idx ? g_iBytes : g_vBytes;
  if (uint64_t{at} + bytes <= room)
    upload::write(b.b, at, data, bytes);  // (render1-vk13: staged, copied at the next frame's head: frames in flight)
}

void reserve(uint64_t vBytes, uint64_t iBytes) noexcept {
  if (!made())
    return;
  const Dev* d = &device();
  // (the retained part copied: past the frames' own part, which each frame writes whole)
  const auto grow = [d](Buf& b, uint64_t& have, uint64_t want, uint64_t keepFrom, VkBufferUsageFlags usage) {
    if (want <= have)
      return false;
    uint64_t now = have;
    while (now < want)
      now *= 2;
    const auto t0 = std::chrono::steady_clock::now();
    Buf n = mapped_buffer(*d, now, usage);
    if (have > keepFrom)
      upload::copy(b.b, keepFrom, n.b, keepFrom, have - keepFrom);
    retire([old = b, d]() mutable { destroy(*d, old); });  // (a frame in flight may read it)
    std::fprintf(stderr, "[vk] (render1-vk171) the retained %s grown %.1f -> %.1f MiB (the old bytes copied on the GPU): made in %.2f ms\n",
                 (usage & VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) != 0 ? "vertices" : "indices", double(have) / 1048576.0, double(now) / 1048576.0,
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    b = n, have = now;
    ++g_grows;
    return true;
  };
  if (grow(g_v, g_vBytes, vBytes, gfx::VertexBufferSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT))
    g_set = set_of(g_v.b);
  grow(g_i, g_iBytes, iBytes, gfx::IndexBufferSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
}
uint32_t grows() noexcept { return g_grows; }

void write_frame(const uint8_t* verts, size_t vertBytes, const uint8_t* idx, size_t idxBytes) noexcept {
  if (!made())
    return;
  upload::write(g_v.b, 0, verts, std::min<uint64_t>(vertBytes, gfx::VertexBufferSize));  // (render1-vk13: staged, as above)
  upload::write(g_i.b, 0, idx, std::min<uint64_t>(idxBytes, gfx::IndexBufferSize));
}
}  // namespace aurora::vk::gxbuf
