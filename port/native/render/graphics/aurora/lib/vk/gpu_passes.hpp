#pragma once
// THE GPU's TIME BY PASS (render1-vk24): one switch, AURORA_GPU_PASSES=1 (off by default; off, nothing is recorded or counted:
// on() is one read of a static). On, each command buffer that carries a Stamps (the walk's frames in flight, the tail's) writes a
// GPU timestamp at each mark; the time from the mark before goes to the mark's ROW (a pass's role and the segment in it: the
// part its draws belong to, its copies, a hook, a task, the frame's head, the tail's output). The marks are timestamps at
// ALL_COMMANDS (each waits for the work before it), so the rows add up to the command buffer's GPU time, and the switch itself
// costs a little (said beside every table: compare its frame total with a run without it). Each row also carries the draws and
// pipeline binds counted in it. A table of the window (every 600 walk frames) is written to stderr, "[vk] gpu passes".
#include "device.hpp"

#include <cstdint>
#include <string>

namespace aurora::vk::gpu_passes {
bool on() noexcept;
// AURORA_GPU_PASSES=2: each pass's role also by its place in the frame ("#3 EFB ...": the frame's passes apart)
bool by_place() noexcept;
struct Stamps;  // one command buffer's marks (a slot's): made once, reused each time its slot comes round
Stamps* make(const Dev& d, bool walk) noexcept;  // (walk: the walk's slots, whose frames the table counts; else the tail's)
// the slot's earlier marks read (its fence waited: done) and added to the window; then a new start on `cb`
void begin(const Dev& d, Stamps* s, VkCommandBuffer cb) noexcept;
// the GPU time since the mark before goes to `row` (`pass` its pass's role: a pass is counted once at its first row)
void mark(Stamps* s, VkCommandBuffer cb, const char* pass, const char* row, uint32_t draws = 0, uint32_t binds = 0,
          uint32_t changes = 0, uint64_t verts = 0) noexcept;  // (render1-vk61: verts = the vertices drawn: count x instances)
// a pass counted (its role), once a pass
void pass(Stamps* s, const std::string& pass) noexcept;
// (the walk, once a frame after its slot's marks were read) the window's table when 600 frames are in it
void frame_done(uint64_t frameId) noexcept;
}  // namespace aurora::vk::gpu_passes
