#pragma once
// THE TEXTURE TABLE (render1-vk93, what-made-it-run.md 10.K: a texture is a per-row INDEX into what is bound, not a group that
// splits draws). ONE array of kSlots sampled 2D views, set 1 of every form of the baked models' head (fzr gen.cpp head_maps_own:
// `gtab[kSlots]`, indexed by the record's map word): a draw of any mesh, any texture, binds the same set, so consecutive rows of
// one pipeline are one draw whatever they sample. A slot is taken for a texture at its first sight (fzr models: a kit's texture,
// a hook's) and given back when it goes; its view is put when it is ready or moves. THE SET IS COPIED ON A CHANGE: what the frames
// in flight and a true frame's recorded pieces bind is never written; a frame whose slots changed binds a NEW version (the last
// one copied, the changed slots written over it) and the last goes to the retire list. Empty slots hold the stand-in.
// (intel-1) THE SET IS UPDATE-AFTER-BIND (its layout, sets.cpp set_layout; its pools, here): its 8,192 sampled images count only
// against the device's update-after-bind limits (requirements.hpp), which Intel's Windows driver gives (1,048,576 a stage) where
// its plain limit is 200. Nothing else changes: a version is still never written once a frame may bind it (copied on a change).
// Threads: the render worker takes, puts, gives and asks for the set; forget() (a view let go) any thread.
#include "device.hpp"
#include "requirements.hpp"

#include <cstddef>
#include <cstdint>

namespace aurora::vk::table {
constexpr uint32_t kSlots = req::kTableSlots;
// (render1-vk96) the sampled images a stage and a set must take: the table and the head's other maps (a REQUIREMENT of the
// device, requirements.hpp's one list, against the update-after-bind limits since intel-1; the table no longer checks it itself)
constexpr uint32_t kSampledImagesNeeded = req::kSampledImagesNeeded;
// a free slot (UINT32_MAX: none left: counted)
uint32_t take() noexcept;
// the view slot `s` holds from the next version (0: the stand-in)
void put(uint32_t s, uint64_t view) noexcept;
// slot `s` is free again (the stand-in from the next version)
void give(uint32_t s) noexcept;
// (the walk) the version a draw binds now, made for set layout `l` at the first ask after a change; null: the device's limits
// refuse the table (counted)
VkDescriptorSet set(const Dev& d, VkDescriptorSetLayout l) noexcept;
// (amd-5) THE VERSIONS ARE WRITTEN, NEVER COPIED: a descriptor copy READS the last version's descriptor memory on the CPU, and a
// driver whose descriptor pools are GPU memory mapped write-combined (AMD's) reads it uncached (the suspect of the Radeon logs' 130 ms
// to 3.6 s walks). A version let go comes back as a SPARE once the frames that may bind it are done (the retire list): the next
// version is a spare of the same layout with only the slots that differ from what IT holds written (each slot's put has a stamp;
// a spare keeps the stamps it was written with), else a new set written whole. AURORA_VK_TRY's tablecopy: the copy as before (a
// comparison only)
// (any thread: sets.cpp forget, before the view is destroyed) a view is let go: every slot that holds it, put BEFORE this call,
// holds the stand-in from the next version (a slot put after holds another object of the same handle value: render1-vk123)
void forget(uint64_t view) noexcept;
struct Counts {
  uint32_t used = 0, peak = 0;
  uint64_t versions = 0, written = 0, full = 0, refused = 0;
  uint64_t reused = 0;  // (render1-vk123) deaths of an earlier object whose handle value a slot put since holds: the slot kept
  // (amd-5) THE VERSIONS' COST: descriptors copied (AURORA_VK_TRY tablecopy only: the old way), write calls, sets allocated (a
  // spare's reuse is none), pools made, spares reused / freed past the bound; ms in vkAllocateDescriptorSets (+ pools made),
  // vkUpdateDescriptorSets (writes and copies), the whole of set() where it made a version
  uint64_t copied = 0, writes = 0, allocated = 0, pools = 0, spares = 0, sparesFreed = 0;
  double allocMs = 0, updateMs = 0, versionMs = 0;
};
Counts counts() noexcept;
size_t spares_now() noexcept;  // (amd-5, the render worker: the spares kept now)
}  // namespace aurora::vk::table
