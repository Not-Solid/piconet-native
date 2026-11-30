#pragma once
// fzr order (CORE): what presentation asks at its place in the stream (the target in force there, the layer the stream draws).
// (render1-vk111: the order rule by tag, its wait classes and fzr's own deferred list are gone: since stage 2 nothing held a draw,
// so the rows, presentation's waits, flush / flush_inside / drop had no draw to act on)
#include "../gfx/types.hpp"

#include <cstddef>
#include <cstdint>

namespace aurora::fzr::order {
// ---- THE PLACE'S TARGET (sload4, CUTOUT M8; cutsl1's step 3): what presentation asks at its place in the stream ----
// The render viewport and scissor in force there (the host's mapping, gx::map_logical_*, of the game's logical ones), the
// render viewport as the draws have it (`render`), and with `withProj` the projection (rows, as the game loaded it) and its kind.
// AURORA_FZR_SLOAD_REC=1 (off by default; needs AURORA_FZR_REC_WIDE=1, whose records it reads): from THE NEWEST RECORD (the host
// packet's own while one is handled: rec::host_now; else rec::record_newest) by its TARGET / VALUES rows, never the GX path's
// state. Off, or no record / no row (counted): THE ONE ADAPTER below reads the GX path's state (it goes with the GX stream).
// AURORA_FZR_SLOAD_REC_CHECK=1 (a test): each record's answer compared with the GX state's (`differed`).
struct Now {
  gfx::Viewport viewport{};  // map_logical_viewport of the logical viewport
  gfx::ClipRect scissor{};   // map_logical_scissor of the logical scissor
  gfx::Viewport render{};    // the render viewport (the same mapping as the draws take it)
  float proj[16] = {};       // (withProj) the projection, rows
  bool perspective = false;  // (withProj) GX_PERSPECTIVE
};
void now(Now& out, bool withProj = false) noexcept;
// (the log's) 0 from the record, 1 the GX state (switch off), 2 no record, 3 no row, 4 checked, 5 differed
uint64_t now_count(int what) noexcept;
// THE DRAW'S LAYER (sload5; REQUESTS "rec9 09:5x": rec9b's step 7): rec::host_of's `layer` (the TAG record's slot 10) of the
// newest record, found as `now` finds it. AURORA_FZR_SLOAD_LAYERREC=1 (off by default; needs AURORA_FZR_REC_WIDE=1): from the
// record. False: the switch off, or no record / no row (counted): the caller takes its own (its adapter's).
bool layer_now(uint32_t& layer) noexcept;
// (the log's) 0 from the record, 1 not asked (switch off), 2 no record, 3 no row
uint64_t layer_count(int what) noexcept;
} // namespace aurora::fzr::order
