#pragma once
// AURORA_GBUF=1 (off by default): beside the colour, every EFB pass writes each pixel's draw identity and its motion
// (scratchpad gfxfound/DESIGN.md; the runner's port/native/gfx README "Draw identities and motion").
//
//  - ids (RGBA32Uint, attachment ObjectId): .r the surface's draw (draws that write depth: the normal buffer's rule), .g the top
//    draw's (every draw that writes colour, the last wins: effects, the HUD, the menu). An identity: bits 0-7 1 + the machine
//    (0 none), 8-15 the kind (the game's draw mark, aurora_present.h AURORA_TAG_*; 0 not marked), 16-31 the material: a hash of
//    the draw's own TEV, blend and texture-coordinate setup and its first texture's identity (derived from the game's data, the
//    same every frame; no table).
//    .b and .a: the surface's material and object words, the game's own records (GX_AURORA_SET_DRAW_IDENT, GXAurora.h
//    AURORA_IDENT_*; 0 without them).
//  - motion (RGBA16Float, attachment Motion): .xy the surface's, .zw the top draw's: where the pixel was in the picture shown
//    before, less where it is now, in render pixels (x right, y down).
//
// AURORA_MBLUR=1 without the G-buffer: the motion attachment alone, RG16Float (.xy the surface's), at the scene's sample count;
// the surface there: a draw that writes colour and depth, or colour with no blend (a sky drawn without depth), in perspective
// (gx.cpp build_pipeline, the shader's blend share); the motion blur reads it (mblur.cpp).
//
// Each GX uniform gets a block at its end (Block, 80 bytes): the projection of the picture before (the draw's projection times
// the high refresh redraw's correction of its class toward that picture, redraw.cpp) and the identity. Off: none of this exists
// (no attachment, no uniform byte, no shader line): the pictures are byte-equal to a build without it.
#include "../internal.hpp"

#include <array>
#include <cstdint>

namespace aurora::gx::gbuffer {
using u32 = std::uint32_t;
using u64 = std::uint64_t;
// Each draw's motion in its uniform and shader (the Block below, the shader's motion lines): the G-buffer's (webgpu
// g_graphicsConfig.gbuffer: AURORA_GBUF=1 and no MSAA) or the motion blur's (AURORA_MBLUR=1, at any MSAA: the surface's motion
// alone, mblur.hpp). The motion blur's is there for the process's whole life, the host's Motion Blur on or off, so its shaders
// are one set (shader.cpp build_shader).
bool on() noexcept;
// The motion is kept now: the motion attachment is in the scene's passes (the G-buffer's, or the motion blur's while the host's
// Motion Blur is on: webgpu request_motion). Off, nothing is worked out for it: no note of a draw's place the frame before,
// no motion written into a true frame's or a picture between's uniforms (their Block stays the draw's own projection: none).
bool kept() noexcept;
// The G-buffer's identities too (AURORA_GBUF=1 and no MSAA): the ObjectId attachment and its debug view
bool ids() noexcept;
// The view of them (AURORA_GBUF_VIEW): 0 none, 1 the surface's identities (the course split by its object word: road, side,
// ground, buildings, sky, road strips hatched), 2 the surface's motion, 3 the top draw's identities, 4 the top draw's motion,
// 5 the surface's material word (reflective, world specular, glowing, distortion, plain). (render1-vk17: its draw was Dawn's, deleted; gbuffer_vk.cpp is not wired yet.)
u32 view() noexcept;

struct Block {
  float prevProj[16];  // as the uniform's proj (row-major rows, z already as the shader reads it)
  u32 id[4];           // [0] the identity, [1] the material word, [2] the object word (GX_AURORA_SET_DRAW_IDENT),
                       // [3] flags: bit 0 the draw has no motion (mblur.hpp: the host's still machine)
};
static_assert(sizeof(Block) == 80);
constexpr u32 BlockBytes = sizeof(Block);

// The stream thread: the block's place in the uniform being built (bytes from its start), set by fill_uniform
extern u32 g_blockAt;
// The stream thread: the current draw's material (material_of), set before its uniform is built
extern u32 g_material;
u32 material_of(u64 shaderHash, u32 blend, u32 texture) noexcept;
inline u32 identity(u32 tag, u32 material) noexcept { return (tag & 0xFFFFu) | (material << 16); }

} // namespace aurora::gx::gbuffer
