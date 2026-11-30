#pragma once
// (worker copy1, fzr2/CUTOUT.md M4) THE COPY COMMAND FROM THE RECORD (the only way; its line `[fzr-copy] copies from the
// record` every 300 copies to the display). The copy and the clear (GXFrameBuffer.cpp copy_tex / copy_xfb), the copies' target
// viewport and clear (lib/fzr/part_copies.cpp), the frame's first clear and viewport and "is this a copy target"
// (lib/gfx/recording.cpp) are made from the COPY / CLEAR record (fzr/rec.hpp CopyRecord) and the draws' TARGET record, by one
// rule for every copy. Nothing here names the GX path's state; its ONE adapter (gx_*) is GXFrameBuffer.cpp's, compiled only while
// the GX path exists (AURORA_GX_STATE_GONE, a compile definition, unset: nogx0's probe and F set it).
// The stream's thread only (the decode's).
#include "../../gfx/types.hpp"

#include <dolphin/gx/GXEnum.h>

#include <cstdint>

namespace aurora::gx::copyrec {
// a site found no record: 0 a copy, 1 the copies' targets, 2 the frame, 3 a copy target ask
void no_record(unsigned site) noexcept;
// THE CLEAR RECORD's members (the newest copy's: what its clear left in the EFB)
struct Clear {
  gfx::ClipRect src{};  // the copy's source rectangle (logical)
  bool colorUpdate = false, alphaUpdate = false, depthUpdate = false;
  GXPixelFmt pixelFmt = GX_PF_RGB8_Z24;
  Vec4<float> clearColor{0.f, 0.f, 0.f, 1.f};
  uint32_t clearZ = 0xFFFFFF;  // 24 bits
};
bool clear_of_record(Clear& out) noexcept;  // false: no copy record yet
float clear_depth(uint32_t z) noexcept;     // the drawing side's depth of a 24-bit clear word (gx clear_depth_value's arithmetic)
// IS THIS (the host's name of a texture: a copy command's `dest`) A COPY TARGET, from the records
bool target_named(const void* data) noexcept;
}  // namespace aurora::gx::copyrec
namespace aurora::fzr {
// (render1 step 6, THE ONE COPY SYSTEM; lib/fzr/part_copies.cpp) a texture copy made while a picture target that keeps CELLS is
// open (the portraits' atlas): taken there, named by its destination and read through the texture table as a plain render
// target (a cell of the one pass, copied out at its end): true = done here (no conversion, no pass break), false = as before
struct TargetCopy {
  const void* dest = nullptr;
  gfx::ClipRect src{};                // the copy's source rectangle (logical)
  uint32_t dstWidth = 0, dstHeight = 0;  // its destination's size (logical)
  uint32_t format = 0;                   // its texture format (GXTexFmt)
  bool clearColor = false, clearAlpha = false, clearDepth = false;
  Vec4<float> clearValue{};
  float clearDepthValue = 1.f;
};
bool copies_take(const TargetCopy& c) noexcept;
}  // namespace aurora::fzr
