#pragma once
// (lost-1) A VULKAN CALL THAT FAILED, ABOVE ALL A LOST DEVICE (VK_ERROR_DEVICE_LOST: a player's RX 6600 XT on AMD's Windows driver
// 26.11.2, 0.7.50, the frame's submit at frame 53, ~0.2 s after the cover's lift). Before, every VKCHECK answered a failure with
// std::exit(3) on the calling thread (the render worker): the program's exit handlers ran there, beside the game's thread, read
// the game's arena through a thread-local bias that thread never had (a fault), and the process never ended. Now:
//   - ONE line names the call, the result by name, the place, the thread (id and name), the frame and the time since the cover's
//     lift; on a lost device what the driver can tell (VK_EXT_device_fault, enabled where the device offers it: its description,
//     address infos and vendor infos) and what the failing submit held (the frame's walk counts, through a Scope);
//   - the failure's words are kept for the host (failure_words: the game's thread ends the program at its frame's end with the
//     player's message, as a refused pipeline does, app_main.c);
//   - the renderer stops for the run by its fatal path (Log.fatal: aurora_present.cpp on_fatal parks this thread, the host's frames
//     are no longer waited for). No thread of the renderer calls exit.
// A failure on a second thread after the first: one short line, and that thread parks too.
#include "device.hpp"

#include <cstdint>

namespace aurora::vk::lost {
// What the calling thread is submitting, said at a failure: set for the scope of a recording + submit (frame_end's walk)
struct Doing {
  uint64_t frame = 0;                         // the frame (0: none)
  void (*say)(const void* user) = nullptr;    // its lines (the walk's counts), called at a failure on this thread
  const void* user = nullptr;
  bool lose = false;                          // (AURORA_VK_TRY lost: the submit answers VK_ERROR_DEVICE_LOST, the driver not called)
};
class Scope {
public:
  explicit Scope(const Doing& d) noexcept;
  ~Scope() noexcept;
  Scope(const Scope&) = delete;
  Scope& operator=(const Scope&) = delete;

private:
  const Doing* before_;
};
const Doing* doing() noexcept;  // (this thread's; null: none)

// the device whose faults are asked (make_device's end); the frame now being walked (frame_end's start: the line's frame when no
// Scope names one)
void device_made(const Dev& d) noexcept;
void frame_now(uint64_t frame) noexcept;

// THE FAILURE: the lines above, the words kept, the renderer stopped for the run; never returns. `what`: the Commands' kind
// (device.hpp Commands::what) when the call was a submit or its fence wait
[[noreturn]] void failed(const char* call, VkResult r, const char* file, int line, const char* what = nullptr) noexcept;
// a VkResult by its name ("VK_ERROR_DEVICE_LOST"); an unknown one "a failure"
const char* result_name(VkResult r) noexcept;
// the first failure in words for the host ("vkQueueSubmit2 returned VK_ERROR_DEVICE_LOST (-4) on <GPU>, frame N, ..."); null:
// none. `lost` (may be null): 1 when the result was VK_ERROR_DEVICE_LOST
const char* failure_words(int* lost) noexcept;

// (lost-1, part 2) THE RECENT PAST said at a failure: the GPU may have faulted on any submit not yet done, not only on the one
// whose call failed. `sent` (frame_end, after its submit): one frame's numbers, the last 6 kept; `done` (frame_end's slot wait):
// the newest frame the GPU finished; `freed` (device.cpp destroy, any thread): an image or buffer let go, the last 32 kept with the
// frame being walked and the frame done at that moment (one let go while frames it may be in are not done is the suspect)
struct Sent {
  uint64_t frame = 0;
  const char* kind = "";
  uint32_t draws = 0, indirect = 0, commands = 0, most = 0, firstBound = 0, passes = 0, made = 0;  // (made: pipelines made in its walk)
  uint64_t textures = 0, uploads = 0;
  // (amd-6) WHAT IT BOUND: the frame's buffers (handles) and the bytes of each its commands read: the records (dynamic uniforms),
  // the storage, the GX vertices and indices (the frame's region; the retained regions follow it in the same buffers), the items'
  // indirect commands (its region of the indirect buffer: [indirectAt, indirectAt + indirectBytes)). A picture between on the
  // recorded commands reads the true frame's storage and indices (0 bytes here: not written again)
  uint64_t records = 0, recordsBytes = 0, storage = 0, storageBytes = 0, vertices = 0, vertexBytes = 0, indices = 0, indexBytes = 0;
  uint64_t indirectBuf = 0, indirectAt = 0, indirectBytes = 0;
};
void sent(const Sent& s) noexcept;
void done(uint64_t frame) noexcept;
void freed(const char* what, uint64_t handle) noexcept;

// (AURORA_VK_TRY lost / lost=N) whether the submit of true frame `frame` is to answer VK_ERROR_DEVICE_LOST: N, the first true
// frame at or after N; the word alone, the third true frame after the cover's lift (as the player's: frame 53, the picture shown
// at frame 50). Once a run
bool test_due(uint64_t frame, bool trueFrame) noexcept;
}  // namespace aurora::vk::lost
