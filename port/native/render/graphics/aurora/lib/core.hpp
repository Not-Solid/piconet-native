// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
// THE RENDERER's CORE (render1-vk43, step 2d of the Aurora removal: ours, in place of Aurora's aurora.cpp start-up design, its
// AuroraConfig / AuroraInfo and the aurora_* C calls). Aurora's thread (aurora_present.cpp run) and nothing else calls it:
//   start: the window (lib/window.hpp: hidden, SDL's pump), the renderer's targets (lib/screen), the frame model and its render
//          worker (lib/gfx), the preparing ring's pass with its 3 pipelines made first (lib/vk/ring), the motion blur's and the scene
//          load's hooks; the window's events read and the first frame begun. The Vulkan device comes up at its first use (lib/vk/vk.cpp).
//   next_frame: the frame's end (the stream drained, the frame finished, the preparing ring made, the tail handed to the render worker:
//          its present with the pace), the window's events read (a close asked: closed()), the next frame begun.
//   stop:  the open frame ended, the stream, the render worker, the ring, the frame model, the tail's swap chain, the targets and the
//          window down, each part's time in one line ("[aurora] shutdown: ...", read by start-check.sh).
#include <cstdint>

namespace aurora::core {
struct Config {
  const char* name = "Piconet Aurora";  // the hidden window's title and the screen saver's inhibit name (SDL): nobody sees it
  const char* dataDir = nullptr;        // the pipeline caches' folder (lib/vk/pipelines.cpp); null: SDL's per-user folder of `name`
  uint32_t width = 1280, height = 960;  // the hidden window's size: the surface's when the host gives no window
  bool fifo = false;                    // presents queue to the refreshes (AURORA_PRESENT_FIFO, a test)
  uint32_t msaa = 1;                    // the scene's samples at the start (0: 1)
  uint16_t anisotropy = 16;             // the most texture anisotropy (0: 16)
};

// False (said) when the window or the targets could not be made: nothing is up then
bool start(const Config& config) noexcept;
// (render1-vk96) after a failed start: what the renderer requires and the GPU or its driver lacked, with the GPU's name (null: not
// that; lib/vk/vk_core.inl's one list)
const char* unmet_requirement() noexcept;
// (amd-072) once the driver refused one of the game's pipelines (a library or a link, lib/vk/pipelines.cpp refused): the first
// refusal in words ("vkCreateGraphicsPipelines returned -3, VK_ERROR_INITIALIZATION_FAILED, for a link on <GPU>"); null before.
// Any thread
const char* pipelines_refused() noexcept;
// (lost-1) once a Vulkan call failed after the start (above all VK_ERROR_DEVICE_LOST: lib/vk/lost.hpp): that first failure in words
// ("vkQueueSubmit2 returned VK_ERROR_DEVICE_LOST (-4) on <GPU>, frame N, M ms after the cover's lift"); null before. `lost` (may be
// null): 1 for a lost device. Any thread
const char* device_failure(int* lost) noexcept;
void next_frame() noexcept;
bool closed() noexcept;  // a close was asked (SDL's quit, or the window's close): no frame is begun after it
void stop() noexcept;
// What start was given, its defaults filled in (lib/screen: vsync, MSAA, anisotropy; lib/vk/pipelines.cpp: the data folder)
const Config& config() noexcept;
} // namespace aurora::core
