#pragma once
// render1-vk8: THE PRESENT's PACE on AURORA_BACKEND=vk (high refresh). What Dawn's tail gave the host's pace (aurora_present.cpp
// namespace pace) beyond the present modes, here on Vulkan:
//   - THE FRAME's GPU TIMES (aurora/gfx.h aurora_timing_*, answered in pace.cpp): the tail's submit, the GPU's
//     work of the frame done (Dawn: OnSubmittedWorkDone), a true frame's smoothed lag, its submit / done count and how much later
//     than usual the last one came. The host times the pictures between from them (AURORA_PRESENT_OVERLAP, AURORA_PACE_EVEN).
//     Watched on a thread of its own ("Aurora vk frame done", asleep in vkWaitForFences): an empty submit with a fence of its own
//     after the tail's (a fence signals once all work before it in the queue is done), so nothing of the render worker's is shared.
//   - THE PRESENT's LATENCY (VK_KHR_present_wait): in a VSync mode (FIFO, FIFO_RELAXED) the render worker waits, before its
//     acquire, until the present `latency` before this one is on the screen (1: the one before), at most 1.5 refreshes. Each picture then goes to the screen at the refresh after the one before it: one
//     picture a refresh, none queued behind another (FIFO's own back pressure queued two). On the render worker itself (the swap
//     chain is externally synchronised: never waited from another thread). A wait past its bound leaves the screen BEHIND: the presents
//     after it do not wait (FIFO's queue paces them; each would only run to the bound too) and each looks, without waiting, whether that
//     present is on the screen now; the first that finds it so waits again as before. No state the waits cannot come back from.
//   - THE SHOWN CLOCK: a wait that blocked returns when its present reached the screen, a refresh's time. From those, the refresh's
//     period (the window's display mode as the prior, SDL), the last refresh seen and its index since the first: the host's pace
//     grid where it has no refresh thread of its own (Linux, the Steam Deck: aurora_timing_shown). Counted every 10 s in one line.
// Presentation only: nothing the game reads.
#include "device.hpp"

namespace aurora::vk::pace {
// (render worker) the tail's submit made: `between` a picture between (else a true frame)
void submitted(const Dev& d, bool between) noexcept;
// (render worker) just before the swap chain's acquire: the latency's wait, in a VSync mode with present wait
void before_acquire(VkPresentModeKHR mode) noexcept;
// (render worker) the present made (its VK_KHR_present_id, 0 without), shown or not
void presented(uint64_t presentId, bool between) noexcept;
// (render worker) the window's display's refresh (Hz, 0 not known): the shown clock's prior
void display_hz(double hz) noexcept;
// the watcher stopped, its fences let go (the device's work done first: the caller's)
void shutdown(const Dev& d) noexcept;

// (any thread) aurora_timing_*'s numbers under vk
uint64_t submit_ns() noexcept;
uint64_t gpu_done_ns() noexcept;
uint64_t true_lag_ns() noexcept;
uint64_t true_submit_seq() noexcept;
uint64_t true_done_seq() noexcept;
uint64_t true_excess_ns() noexcept;
} // namespace aurora::vk::pace
