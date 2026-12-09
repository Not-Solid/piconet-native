// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
// (amd-6) THE LIFE CHECK: AURORA_VK_TRY's `lifecheck` (off by default; a test on any card, NVIDIA's included, which does not fault
// where AMD's driver does). A player's RX 6650 XT lost the device 62 ms after the cover's lift with VK_EXT_device_fault naming an
// INVALID READ: the GPU read memory that was not (or no longer) mapped. On the check:
//   - NOTHING IS DESTROYED: every buffer, image, view, descriptor set, secondary command buffer, pipeline and sampler the renderer
//     lets go is marked dead (with who let it go: the retire list's caller, the frame it was told in and the one it ran in) and
//     kept, so a late reader reads live memory and the check can say who read it;
//   - every command a command buffer records that NAMES an object (binds, draws, copies, barriers, renderings, pushed and bound
//     descriptor sets, executed secondaries) is noted with the pass being recorded; at EVERY SUBMIT (a true frame, each picture
//     between that runs the true frame's recorded pieces again, the tail, the others) each object named is checked: a dead one,
//     a range past its buffer's end (an index range, an indirect draw's commands and each command's index range, a dynamic
//     uniform's offset, a copy's region), a descriptor set's content (each buffer, view and sampler it holds), an indirect draw's
//     commands changed since its first submit (a picture between runs them again), a set without update-after-bind written after it was bound;
//   - at every let-go, every write of a descriptor set and every re-recording of a command buffer: whether a submit not yet done
//     on the GPU names it.
// Each finding is one loud `[vk-life] ...` line (the first 48 of each kind, then counted), and `[vk-life] THE LIFE CHECK ...:
// PASS|FAILURE` every 600 frames and at a device failure. The objects' memory grows for the run (a test only).
#include "device.hpp"

#include <cstdint>
#include <source_location>

namespace aurora::vk::lifecheck {
bool on() noexcept;  // (vk_try("lifecheck"), read once)
// (vk_core.inl make_device, its entry points loaded) the device's entry points the check watches replaced by its own
void install(const Dev& d) noexcept;
// what made an object (device.cpp's VMA makers: they do not go through the entry points)
void made_buffer(VkBuffer b, VkDeviceSize size, void* mapped, const char* what) noexcept;
void made_image(VkImage i, uint32_t w, uint32_t h, const char* what) noexcept;
// (device.cpp destroy) an object let go: true when the check is on (the caller destroys nothing: it is marked dead)
bool let_go_buffer(VkBuffer b, std::source_location at) noexcept;
bool let_go_image(VkImage i, VkImageView v, std::source_location at) noexcept;
// (vk.cpp retire / retire_frame) THE LET-GO's SITE: a retired function wrapped so that what it lets go names who told it, in which
// frame and walk, and when it ran
const char* site_of(std::source_location at, const char* how) noexcept;  // (interned: kept for the run)
class Site {
public:
  explicit Site(const char* told) noexcept;
  ~Site() noexcept;
  Site(const Site&) = delete;
  Site& operator=(const Site&) = delete;

private:
  const char* before_;
};
// (vk.cpp walk_pass) the pass being recorded on this thread (its index and label; -1: none), named by the findings
void pass_now(int32_t index, const char* label) noexcept;
// (vk.cpp frame_end / device.cpp submit, this thread) the next submit's kind in words (a true frame, a picture between ...)
void submit_kind(const char* kind) noexcept;
// (vk.cpp frame_end) the frame walked now (named by every let-go and finding)
void walk_now(uint64_t frame) noexcept;
// (amd-6) THE ENGINE's BUFFERS watched (batch.cpp make_gpu: role "slots", "prev", "data"): the CPU's writes into them kept
// (upload.cpp write / copy), so each draw's data-driven reads (instance -> slot -> user0 -> the record's base) are checked
void watch(VkBuffer b, const char* role) noexcept;
void wrote(VkBuffer dst, VkDeviceSize at, const void* bytes, size_t n) noexcept;
void copied(VkBuffer src, VkDeviceSize srcAt, VkBuffer dst, VkDeviceSize dstAt, VkDeviceSize n) noexcept;
// the line (every 600 frames: vk.cpp; at a failure: lost.cpp)
void line(const char* when) noexcept;
}  // namespace aurora::vk::lifecheck
