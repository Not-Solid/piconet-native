#pragma once
// THE CPU's WRITES INTO GPU BUFFERS, IN FRAME ORDER (render1-vk13, for frames in flight). With more than one frame on the GPU, a
// buffer a frame in flight reads must not be written by the CPU in place. So every write into a buffer the draws read (the GX
// path's vertex / index buffers, the route's storage and records, the fzr core's camera / corrections / slots / data) is STAGED:
// its bytes copied at once into a staging chunk (host memory, mapped), and the copy into the buffer recorded at the head of the
// next frame's command buffer (record()): after a barrier on every earlier submission's reads, before that frame's draws. One
// mechanism for every such buffer (the DXVK / Dolphin staging pattern); the chunks are given back when that frame is done (the
// frame's retire list, frame.hpp retire()). Writes to one place in one frame are kept in order (a barrier between overlapping
// copies). Threads: write / copy from any thread; record on the render worker.
#include "device.hpp"

#include <cstddef>
#include <cstdint>

namespace aurora::vk::upload {
// `n` bytes of `bytes` into `dst` at `at`, staged now, copied at the next frame's head
void write(VkBuffer dst, VkDeviceSize at, const void* bytes, size_t n) noexcept;
// `n` bytes of `src` from `srcAt` into `dst` at `dstAt` (a grown buffer's old contents), in order with the writes
void copy(VkBuffer src, VkDeviceSize srcAt, VkBuffer dst, VkDeviceSize dstAt, VkDeviceSize n) noexcept;
// (the render worker) everything staged so far recorded on `cb` (its first commands); the chunks retired with the frame
void record(VkCommandBuffer cb) noexcept;
struct Counts {
  uint64_t writes = 0, bytes = 0, chunks = 0, barriers = 0;
};
Counts counts() noexcept;
// (render1-vk71, AURORA_MEM_STATS) the chunks kept: free (count, bytes) and this frame's
struct Kept {
  uint64_t freeN = 0, freeBytes = 0, usedN = 0, usedBytes = 0;
};
Kept kept() noexcept;
}  // namespace aurora::vk::upload
