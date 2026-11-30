#pragma once
// fzr::stream: THE RECORD READER (F step 2; worker nogx5, main 14:4x (1); fzr2/handbacks/nogx4.md "F STEP 2 = THE RECORD READER").
//
// CORE: the stream's bytes in (whole commands or pieces), takers out, ONE dispatch BY COMMAND KIND (never by screen or part). No
// game symbol, address, file format or rule row; nothing of the GX path (no g_gxState, no decode, no settle). It sits in pipe.cpp
// drain's place in the GONE build: the bytes the native reader passed (every host command, every recorder packet, every register
// write; no draw command and no vertex byte; render1-vk111: no display list, the host counts its list calls) are framed by the
// framing table below (stream.cpp command_length / aurora_present_rec_host_length: host commands only) and handed, command by
// command, in the stream's order:
//   GX_AURORA_FZR (0x50 0x0079)               -> fzr::packet (the part's packet: the models' and the immediate draws' RUN, part
//                                                Meshes, is the render worker's to draw: part_models.cpp, models_draw.cpp)
//   a COPY packet (the copy's record)         -> the copies' taker; to the display: THE FRAME TURN (fzr::frame_end)
//   GX_AURORA_LAYER / _RAM_BASE / _POST / ...  -> their takers (each named in stream.cpp, one line each)
// Anything no taker takes is COUNTED by kind and a FAILURE (rec::fallback, "stream.cpp KIND").
#include "rec.hpp"  // (FZR_REC_API)

#include <cstdint>

#ifdef __cplusplus
extern "C" {
#endif
// THE FRAMING (the one table; render1-vk31: moved here with the immediate route's deletion; its command lengths stream.cpp's own).
// The host's reader binds the host length by name (gfx_dev.c)
// the bytes of a host command (0x50) with sub-command `sub`, its three header bytes included (the bytes that follow it: not)
FZR_REC_API uint32_t aurora_present_rec_host_length(uint32_t sub);
#ifdef __cplusplus
}
#endif

namespace aurora::fzr::stream {
// (pipe.cpp drain, the stream's thread) the next `n` bytes of the stream
void read(const uint8_t* p, uint32_t n) noexcept;
// (nogxW, P5: tlist.hpp) the next `n` bytes of THE TYPED FRAME LIST: its entries in order. A typed entry is dispatched in place
// when the framing above is idle and the entry is whole by this reader's own length table; otherwise its original bytes go to read
// (the same dispatch as the stream's, call for call)
void walk(const uint8_t* p, uint32_t n) noexcept;
// (pipe.cpp end_frame, after the drain) THE FRAME TURN: the route's open Draw, fzr::frame_end (the parts' ends, stream_frame),
// the reader's line `[fzr-stream]` every 300 stream frames with the stats switch (AURORA_PART_STATS; none without it)
void frame_end() noexcept;

// (nogx6t) THE LAYER'S CULL (GX_AURORA_LAYER's fourth word, the host's: the mark kinds the layer never draws, e.g. a view's HUD in the
// picture in picture), as the GX path's command processor keeps it (layer_culls): true = a draw of this mark kind is left out here
bool layer_culls(uint32_t kind) noexcept;
// (render1-vk27, cut D1) THE LAYER THE STREAM DRAWS NOW and its flags: GX_AURORA_LAYER's words at the newest switch (0, 0 before
// any). The packets are taken in it; fzr::draw_layer / draw_host read it (rec::host_from_words' layer arithmetic)
uint32_t layer_now() noexcept;
uint32_t layer_flags() noexcept;

// the reader's counts since the start (the stats line `[fzr-stream]`): by command kind, taken and not taken
struct Counts {
  uint64_t commands = 0, bytes = 0, unknown = 0;
  uint64_t framed = 0;  // (render1-vk111) the bytes read through the framing (kBytes entries: a layer's replayed frames, multi-command puts)
  uint64_t packets = 0;
  uint64_t copies = 0, frames = 0, host = 0, hostNotTaken = 0;
  uint64_t hostPackets = 0, hostPacketsBad = 0;  // (render1-s10e (a)(i)) host commands that came as HOST packets; bad packets
};
const Counts& counts() noexcept;
}  // namespace aurora::fzr::stream
