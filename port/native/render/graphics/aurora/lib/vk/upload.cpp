// THE CPU's WRITES INTO GPU BUFFERS, IN FRAME ORDER (upload.hpp says what and why; render1-vk13)
#include "upload.hpp"

#include "frame.hpp"
#include "lifecheck.hpp"  // (amd-6: AURORA_VK_TRY lifecheck)

#include <algorithm>
#include <cstring>
#include <mutex>
#include <vector>

namespace aurora::vk::upload {
namespace {
constexpr VkDeviceSize kChunk = VkDeviceSize{8} << 20;  // (a chunk; a bigger write takes one of its own size)
struct Op {
  VkBuffer src, dst;
  VkDeviceSize srcAt, dstAt, n;
};
struct Chunk {
  Buf b{};
  VkDeviceSize size = 0;
};
std::mutex g_lock;
std::vector<Chunk> g_free;  // (chunks no frame in flight reads: written again from their start)
std::vector<Chunk> g_used;  // (this frame's chunks, full or in use)
Chunk g_cur;
VkDeviceSize g_curAt = 0;
std::vector<Op> g_ops;
Counts g_counts;

// (g_lock held) room for `n` bytes in the current chunk, a fresh one taken where it lacks it
void room(VkDeviceSize n) {
  if (g_cur.b.b != VK_NULL_HANDLE && g_curAt + n <= g_cur.size)
    return;
  if (g_cur.b.b != VK_NULL_HANDLE)
    g_used.push_back(g_cur);
  const VkDeviceSize want = std::max(n, kChunk);
  for (size_t i = 0; i < g_free.size(); ++i)
    if (g_free[i].size >= want) {
      g_cur = g_free[i], g_curAt = 0;
      g_free.erase(g_free.begin() + static_cast<std::ptrdiff_t>(i));
      return;
    }
  g_cur = {staging_buffer(device(), want), want}, g_curAt = 0;
  ++g_counts.chunks;
}
}  // namespace

void write(VkBuffer dst, VkDeviceSize at, const void* bytes, size_t n) noexcept {
  if (dst == VK_NULL_HANDLE || n == 0)
    return;
  lifecheck::wrote(dst, at, bytes, n);  // (amd-6: AURORA_VK_TRY lifecheck's shadow of the engine's buffers)
  std::lock_guard lock{g_lock};
  room(n);
  std::memcpy(static_cast<uint8_t*>(g_cur.b.p) + g_curAt, bytes, n);
  g_ops.push_back({g_cur.b.b, dst, g_curAt, at, n});
  g_curAt += (n + 15) & ~VkDeviceSize{15};
  ++g_counts.writes, g_counts.bytes += n;
}

void copy(VkBuffer src, VkDeviceSize srcAt, VkBuffer dst, VkDeviceSize dstAt, VkDeviceSize n) noexcept {
  if (src == VK_NULL_HANDLE || dst == VK_NULL_HANDLE || n == 0)
    return;
  lifecheck::copied(src, srcAt, dst, dstAt, n);  // (amd-6)
  std::lock_guard lock{g_lock};
  g_ops.push_back({src, dst, srcAt, dstAt, n});
}

void record(VkCommandBuffer cb) noexcept {
  std::vector<Op> ops;
  std::vector<Chunk> chunks;
  {
    std::lock_guard lock{g_lock};
    if (g_ops.empty())
      return;
    ops.swap(g_ops);
    if (g_cur.b.b != VK_NULL_HANDLE)
      g_used.push_back(g_cur), g_cur = Chunk{}, g_curAt = 0;
    chunks.swap(g_used);
  }
  const auto global = [cb](VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
    VkMemoryBarrier2 m{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    m.srcStageMask = srcStage, m.srcAccessMask = srcAccess, m.dstStageMask = dstStage, m.dstAccessMask = dstAccess;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &m;
    vkCmdPipelineBarrier2(cb, &di);
  };
  // (every earlier submission's reads and writes of these buffers before the copies: the frames before, still on the GPU)
  global(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
         VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
  struct Span {
    VkBuffer b;
    VkDeviceSize lo, hi;
  };
  std::vector<Span> written;  // (since the last barrier)
  std::vector<VkBufferCopy> regions;
  VkBuffer runSrc = VK_NULL_HANDLE, runDst = VK_NULL_HANDLE;
  uint32_t barriers = 0;
  const auto flush_run = [&] {
    if (!regions.empty())
      vkCmdCopyBuffer(cb, runSrc, runDst, static_cast<uint32_t>(regions.size()), regions.data());
    regions.clear();
  };
  for (const Op& o : ops) {
    const auto hits = [&](VkBuffer b, VkDeviceSize lo, VkDeviceSize hi) {
      return std::any_of(written.begin(), written.end(), [&](const Span& s) { return s.b == b && lo < s.hi && s.lo < hi; });
    };
    // (a copy over bytes written earlier in this batch, or reading them: the earlier ones first)
    if (hits(o.dst, o.dstAt, o.dstAt + o.n) || hits(o.src, o.srcAt, o.srcAt + o.n)) {
      flush_run();
      global(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
             VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
      written.clear(), ++barriers;
    }
    if (o.src != runSrc || o.dst != runDst)
      flush_run(), runSrc = o.src, runDst = o.dst;
    regions.push_back({o.srcAt, o.dstAt, o.n});
    written.push_back({o.dst, o.dstAt, o.dstAt + o.n});
  }
  flush_run();
  // (the copies before every later read: this frame's draws, and the frames after)
  global(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
         VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
  {
    std::lock_guard lock{g_lock};
    g_counts.barriers += barriers;
  }
  // (the chunks written again once this frame is done: only this frame's own commands read them, render1-vk53)
  retire_frame([chunks = std::move(chunks)] {
    std::lock_guard lock{g_lock};
    g_free.insert(g_free.end(), chunks.begin(), chunks.end());
  });
}

Kept kept() noexcept {
  std::lock_guard lock{g_lock};
  Kept k;
  for (const Chunk& c : g_free)
    ++k.freeN, k.freeBytes += c.size;
  for (const Chunk& c : g_used)
    ++k.usedN, k.usedBytes += c.size;
  if (g_cur.b.b != VK_NULL_HANDLE)
    ++k.usedN, k.usedBytes += g_cur.size;
  return k;
}

Counts counts() noexcept {
  std::lock_guard lock{g_lock};
  return g_counts;
}
}  // namespace aurora::vk::upload
