#pragma once

#include "../internal.hpp"

#include <cstring>

namespace aurora::gx::fifo {

// (render1-vk35: the command buffer the SDK's GX calls wrote, its writers, the display-list recording, the draw-done callback and
// the processing mode went with the GX API: nothing wrote the buffer once GXInit was gone)
void shutdown();

void end_frame() noexcept;

// The typed frame list's pieces fed and not yet read are walked (lib/fzr/tlist.hpp).
void drain();
// On the stream's own thread, for a call that would otherwise wait for the stream to reach itself
struct HoldDrain {
  HoldDrain() noexcept { ++depth; }
  ~HoldDrain() { --depth; }
  static thread_local int depth;
};

} // namespace aurora::gx::fifo
