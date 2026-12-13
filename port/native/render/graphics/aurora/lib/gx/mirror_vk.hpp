#pragma once
// MIRROR MODE's picture (the host's Mirror mode, GX_AURORA_POST_MIRROR in GXAurora.h; AURORA_FEATURE_MIRROR): the world drawn so
// far, left and right swapped, in each of the host's columns of the display copy's rectangle (1: the whole picture; 2: its left and
// right halves apart, a split screen's side-by-side views). Picture only: the race, its camera and everything the host draws after
// the world (the HUD, the name tags, the course map, the menu) are as they were; the host mirrors its own parts and its steering.
//
// Where: an encoder task of the frame pushed at the host's GX_AURORA_POST, right after the motion blur's (so the blur reads the
// world, its motion and depth as they were drawn) and before the scene load's keep (so a course change's dissolve keeps the picture
// as it is shown). Drawn by the Vulkan backend at the task's place, again in every picture between.
//
// How: one copy of the EFB's colour (an MSAA EFB resolved: post_vk take()), then one full-screen draw into the EFB that reads it
// mirrored (texelFetch, nearest: a pixel's own value, no filtering). Its depth and motion stay as drawn: nothing after the world reads
// them for the picture but the name tags' depth test, which the host leaves off while mirrored.
#include <cstdint>

namespace aurora::gx::mirror {
// (the stream's thread, at GX_AURORA_POST) the frame's mirror: `columns` 1 or 2 (0: none, nothing pushed)
void post(uint32_t columns) noexcept;
// (the device idle) its pipelines and images let go
void shutdown() noexcept;
}  // namespace aurora::gx::mirror
