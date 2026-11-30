#pragma once
// THE GX PATH's SHARED VERTEX AND INDEX BUFFERS ON THE VULKAN BACKEND (render1-vk7, groups E / F): one buffer each, as the Dawn
// path's (gfx/frame.cpp "Shared Vertex Buffer" / "Shared Index Buffer"): the frame's own region at its start (the packet's verts /
// indices, written at the frame's end, before its submit) and the RETAINED region past VertexBufferSize / IndexBufferSize (the
// retained display lists and the engine's meshes: gfx::retained_write, the stream thread, written in place). Mapped and coherent
// (vk::mapped_buffer): a write is a memcpy, no copy command. The route draws read the vertices as storage (set 0), the batch
// items as their own set (vertices_set) and their indices from the index buffer.
// (render1-vk171, course-missing-with-picture.md) THE RETAINED REGIONS GROW: no fixed size. Every race alive holds its meshes there
// at once (the shown, every view's, every coming one); fzr.cpp's region asks for more and the buffers grow at the next frame's
// mesh upload (reserve), before anything of that frame reads them: a new buffer, the old retained bytes copied over on the GPU in
// order with the staged writes, the old one let go once no frame in flight reads it (batch.cpp's grow, the same way).
// Threads: the render worker. Made at the first ask.
#include "device.hpp"

#include <cstddef>
#include <cstdint>

namespace aurora::vk::gxbuf {
VkBuffer vertices() noexcept;  // (null: no device)
VkBuffer indices() noexcept;
void write_retained(bool indices, uint32_t at, const uint8_t* data, size_t bytes) noexcept;
// (render1-vk171) the buffers hold at least `vBytes` / `iBytes` (the frames' own part included); grown by doubling. Grows so far
void reserve(uint64_t vBytes, uint64_t iBytes) noexcept;
uint32_t grows() noexcept;
void write_frame(const uint8_t* verts, size_t vertBytes, const uint8_t* idx, size_t idxBytes) noexcept;
uint64_t vertices_set() noexcept;  // (the sets.hpp content: binding 0 the vertex buffer as a whole storage buffer)
}  // namespace aurora::vk::gxbuf
