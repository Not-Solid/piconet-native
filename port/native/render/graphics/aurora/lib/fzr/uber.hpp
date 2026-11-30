#pragma once
// fzr::uber: THE PROGRAM (render1: the words every producer writes and T, lib/fzr/text.hpp, reads). A material's TEV program
// and its vertex side as data: the stages (inputs, ops, bias, scale, clamp, registers, konst selects, order, swap tables), the
// alpha compare, the attributes' forms, the channels and the texgens (the layout below). The uber form that ran these words at
// the pixel (and its hybrid rule, its class texts and its pipelines) is deleted (render1 step 10, the twins' deletion): T makes
// each Program's own text.
//
// THE CORE / GAME-LAYER BOUNDARY: nothing here knows the game; the state comes in as the GX state struct (ONE adapter:
// program_from_gx reads gx::ShaderConfig; nothing reads g_gxState).
#include <cstdint>

namespace aurora::gx {
struct ShaderConfig;
}  // namespace aurora::gx
namespace aurora::fzr::uber {
// THE LAYOUT (uber3: ONE read a stage at the pixel): vec4 0 = w0, w1, i0, spare; vec4 1 + s = stage s's A, B, C, D words
// (16 stages); vec4 17-24 = the 31 V words (the vertex side); vec4 25 = the four indirect stages' I words. 104 words.
inline constexpr uint32_t ProgramVec4 = 26;
inline constexpr uint32_t kI0 = 2;           // i0 (see kI)
inline constexpr uint32_t kS = 4;            // stage s: words kS + 4s .. kS + 4s + 3 = A, B, C, D
inline constexpr uint32_t kV = 68;           // the first V word
inline constexpr uint32_t kI = 100;          // the I words: i0 (word kI0) bit 31 = any indirect stage is used, bits 0-7: texgen n is a 3x4 one (the pixel divides
                                             // its coordinate by the third component: one word for the eight); kI + n, n = indirect stage 0..3:
                                             // its coordinate (0-2), map (3-5), scale S (6-9) and T (10-13) as GXIndTexScale, used (14)
                                             // the D word of a TEV stage (kS + 4s + 3): indirect stage (0-1), format (2-3), bias (4-6), bump-alpha
                                             // select (7-8), matrix id (9-12), wrap S (13-15), T (16-18), add-previous (19), the stage
                                             // has a TEV coordinate (20), an indirect offset (21), a base coordinate (22), a bump alpha (23).
                                             // A stage's channel (C word, 8-10) is 3 / 4 for the bump alpha (GX_ALPHA_BUMP / BUMPN)
struct Program {
  uint32_t w[ProgramVec4 * 4] = {};
};
// whether the Program can hold this state (T and the GMA check read it); `why` (optional): the first reason it cannot
bool expressible(const gx::ShaderConfig& state, const char** why = nullptr) noexcept;
// THE ADAPTER (the only read of the GX state struct's TEV half): the program's words
//   w0: stage count - 1 (bits 0-3), the registers loaded from the block (4-7: prev, 0, 1, 2), alpha compare comp0 (8-10), op (11-12), comp1 (13-15), ref0 (16-23), ref1 (24-31)
//   w1: the four swap tables, 8 bits each (2 bits a component: red, green, blue, alpha)
//   stage s at kS + 4s: A = colour a b c d (4 bits each), op (16-19), bias (20-21), scale (22-23), clamp (24), register (25-26)
//                      B = alpha a b c d (3 bits each), op (12-15), bias (16-17), scale (18-19), clamp (20), register (21-22)
//                      C = coordinate (0-3), map (4-7), channel (8-10: 0, 1, 2 none), ras swap (11-12), tex swap (13-14),
//                          konst colour select (15-19), konst alpha select (20-24), samples (25)
// THE VERTEX SIDE (step 2, batch 8): the V words, from word kV
//   v0: the vertex's stride in the list (bits 0-7)
//   v1 + a, a = GXAttr 0..20 (PNMTXIDX, TEX0-7MTXIDX, POS, NRM, CLR0, CLR1, TEX0-7): the attribute's form: type (bits 0-1: 0 none,
//       1 direct, 2 index8, 3 index16), its place in the vertex (2-9), component type (10-12), count (13-16), fraction bits
//       (17-21), little-endian array (22), the array's stride (23-30), NBT3 (31)
//   v22: the four channel controls, 8 bits each (COLOR0, COLOR1, ALPHA0, ALPHA1): lit (0), material from the vertex (1),
//       ambient from the vertex (2), diffuse function (3-4), attenuation function (5-6). The light masks are the block's.
//   v23 + n, n = texgen 0..7: source (0-4), type (5-8), matrix: 0 identity, 1 the constant index at 11-15, 2 the vertex's
//       TEXnMTXIDX (9-10), normalize (16), a post matrix (17) and its index (18-22), the emboss source (24-26), exists (31)
Program program_from_gx(const gx::ShaderConfig& state) noexcept;
}  // namespace aurora::fzr::uber
