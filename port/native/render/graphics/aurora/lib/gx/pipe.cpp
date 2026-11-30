// pipe.cpp (STEP F, the deletion: the GX path's decode units leave the product): THE PIPE WRITER the GX calls use and the
// stream's LIFECYCLE, MOVED here out of the decode units (fifo.cpp, command_processor.cpp), so the product links with
// command_processor regs fifo dl gx shader_info shader pipeline attr_fmt OUT of its build (CUTOUT PART 1's second table, rows
// "F (the pipe writer / lifecycle)"; main 09:4x: HoldDrain moves with drain, g_drawingOff with set_drawing_off). The headers
// (fifo.hpp, command_processor.hpp) are unchanged, so every user compiles as before. NOTHING HERE DECODES: the bytes the SDK
// calls write are buffered as before and handed to nobody (fzr draws from the RECORDS the native reader makes at the pipe's
// reader, RECORDER.md 4 step 5); drain() ends the buffer's bytes and answers the draw-done callback as the processor did.
// The decode units themselves stay in the tree for the tools (the trace replayer's checks), out of the product.
// (render1-vk35: the writer and its byte buffer are gone with the GX API (GXInit and the rest): nothing wrote it; what stays is the
// stream's lifecycle (drain: the typed frame list; the frame turn), the drawing-off flag, the cover and the RAM takers.)
#include "fifo.hpp"
#include "command_processor.hpp"
#include "../fzr/fzr.hpp"
#include "../fzr/rec.hpp"
#include "../fzr/stream.hpp"
#include "../fzr/tlist.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace aurora::gx::fifo {
void shutdown() {
  if (fzr::tlist::on())
    fzr::tlist::line("the run's end");
  fzr::tlist::mem_line("the run's end");
}

void end_frame() noexcept {
  fzr::stream::frame_end();  // (nogx5, F step 2: THE FRAME TURN, after the drain, as the processor's fifo end_frame did)
}

thread_local int HoldDrain::depth = 0;

void drain() {
  // (render1-vk35: the byte buffer is gone with the GX API; what is drained is THE TYPED FRAME LIST's pieces fed and not yet read)
  if (HoldDrain::depth != 0 || !fzr::tlist::any_pending())
    return;
  fzr::tlist::walk_pending();
}

// (from command_processor.cpp) set_drawing_off (Patch 25) and the cover: state the host sets around a frame
bool g_drawingOff = false;
void set_drawing_off(bool off) noexcept {
  if (off == g_drawingOff)
    return;
  drain();
  g_drawingOff = off;
}
// (render1-a4q) GX_AURORA_KEEP (GXAurora.h): a true frame left out to catch up that keeps a tile's picture; its TILE ... KEEP
// spans are decoded with drawing on (stream.cpp). Set for each true frame before its bytes are fed, as drawing off is
bool g_keepLift = false;
void set_keep_lift(bool on) noexcept {
  if (on == g_keepLift)
    return;
  drain();
  g_keepLift = on;
}
bool g_coverPending = false;
void set_cover_pending() noexcept {
  drain();
  g_coverPending = true;
  g_drawingOff = true;
}
bool cover_pending() noexcept {
  drain();
  return g_coverPending;
}
void cover_missed() noexcept {
  drain();
  g_coverPending = false;
  g_drawingOff = false;
}
} // namespace aurora::gx::fifo

// (from command_processor.cpp, engine9's ONE STATS SWITCH) AURORA_PART_STATS, read once here now: partstats_on() for every reader
namespace aurora::fzr {
bool partstats_on() noexcept {
  static const bool on = [] {
    const char* v = std::getenv("AURORA_PART_STATS");
    return v != nullptr && std::strtoul(v, nullptr, 10) != 0;
  }();
  return on;
}
} // namespace aurora::fzr
