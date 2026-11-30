#pragma once
// fzr::text: THE TEXT BACK END "T" (render1 step 1; plan section 3: "two back ends of ONE interpreter"; design.md 4.5). The normal
// path of the redesign: a material's shader is a small GLSL text made FROM ITS PROGRAM (uber.hpp's words: what
// gma::program_from_gma and uber::program_from_gx write), decoded once when the pipeline is made, never per pixel (step0-bench.md
// PART 2: decoding at the pixel is what makes the data form 2-23x dearer on the Vega 11).
//
// THE INTERFACE takes the Program and the few things that must stay text (Class: design.md 4.5's list), NEVER a GX key type:
// the producers (the interpreter, the immediate packet, a mod's GMA) write Programs, and this is all any of them hands on.
// HOW THE TEXT IS WRITTEN (render1-a1c's choice, step1.md "JOB 3"): the Program's words are decoded into the stage writer's input
// (state_of below, private: the exact inverse of uber::program_from_gx, proven word for word on every Program of the disc and the
// sweep) and the generator's own writer (gen_source.cpp, today's G) writes the text. So T's text IS G's text for the same state:
// the same picture, the same nanoseconds a pixel and the same creation seconds by construction, and both are checked (the
// sweep: T's text against G's on every cell; the pictures at 1/255). The GX key types stay inside this file's one function; step
// 10 moves the writer's reads onto the Program's words and deletes them (the recorder's GX types go with it).
// THE POST STAGES (the K2 multiply, the K3 add) are in the Program itself (gma.hpp: always, neutral when the game adds none): T
// writes every stage the Program has, so a fade or a flash never changes the text.
// THE FOG: the fog's TYPE is data (form_key.hpp: the record's Data vec4; one text for every type); where its
// VALUES are read from is step1.md's measured choice (the per-view uniform against the draw's record, the Vega 11).
// NO gpu:: HERE: the text reaches the GPU through ONE seam (gx::create_pipeline_text, gx/pipeline.hpp; defined in gen_pipeline.cpp: the module and the pipeline).
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "uber.hpp"

namespace aurora::fzr::text {
// WHAT MUST STAY TEXT beside the Program (design.md 4.5): what the pixel's code branches on that is no word of the Program
struct Class {
  uint8_t fogType = 0;           // fog on (any GXFogType but none: the type itself is the record's, at the pixel) or off
  bool rangeFog = false;         // range-adjusted fog (the pixel's x)
  uint8_t logicOutput = 0;       // a logic op's colour: 1 all ones, 2 inverted
  bool perPixelLight = false;    // the channels' lighting in the fragment stage
  uint8_t lineMode = 0;          // 1 lines, 2 a line strip, 3 points (a line head)
  uint8_t dstAlpha = 0;          // the destination alpha's mode on the target: 0 none, 1 replace, 2 dual source, 3 the blend as data
  bool alphaCoverage = false;    // the alpha compare at each sample (the sample mask)
  uint8_t normalAttachment = 0xFF, gbufferAttachment = 0xFF, motionAttachment = 0xFF;  // the target layout's outputs (0xFF none)
  uint32_t ask = 0;              // the head's contract (gx GenForm's ask bits: OwnClip, LineHead, Whole, FogData, OwnArrays)
};
// a text's record and maps, before the head is chosen (the head declares the maps the text samples)
struct Shape {
  uint32_t maps = 0;             // bit n: map n is sampled
  uint32_t flags = 0;            // GenForm's flags (Lines, MatrixIndexed, RangeFog, SoftCard, Layout, IndexedAttrs, Compact)
  uint32_t headVec4 = 0, blockVec4 = 0;
  std::vector<uint32_t> rec;     // the record's block: vec4 i <- GX block vec4 rec[i] (GenForm::rec)
};
Shape shape_of(const uber::Program& p, const Class& c);
// THE TEXT: the whole GLSL of the material under `head` (the client's bindings: the engine's table head, the sweep's own).
// Empty: no form for this Program (Shape::flags says why: lines without a line head, a soft card, a layout fault)
std::string text_from_program(const uber::Program& p, const Class& c, std::string_view head, Shape* shape = nullptr);
// THE TWO STAGES OF A TEXT (render1-vk20, step C: the generator writes the GLSL itself; no other language on the way). A text is
// GLSL's top-level declarations, each starting at a line's first column (a binding, a struct, a constant, a global, a function;
// a line at the first column that is none of them, a comment, is dropped), with two entries: `void fzr_vs()` and `void fzr_fs()`.
// A stage's source is #version, the declarations its entry reaches by name (in the text's order) and its entry as main(): each
// stage holds only what it uses, so a vertex stage two texts share is one source (one SPIR-V, one pipeline library), and the
// pipeline layout is the bindings the two stages use. Empty sources when the text has no such entry.
struct Stages {
  std::string vert, frag;
};
Stages stages(std::string_view text);
// (tests) the Program the text was written for, decoded and encoded again: equal to `p` word for word when the decode is exact
uber::Program round_trip(const uber::Program& p, const Class& c);
// THE FIXED STATE (the pipeline's key beside the text: plan section 3)
struct Fixed {
  uint8_t blendMode = 1, blendSrc = 4, blendDst = 5, logicOp = 0;  // GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR
  uint8_t cull = 0;                                                  // the API's cull (GX values: 0 none, 1 front, 2 back)
  bool depthCompare = true, depthUpdate = true;
  uint8_t depthFunc = 3;                                             // GX_LEQUAL
  bool colorUpdate = true, alphaUpdate = true;
  uint32_t dstAlpha = 0xFFFFFFFFu;                                   // the fixed destination alpha (UINT32_MAX: none)
  uint32_t polygonOffsetBits = 0, polygonOffsetScaleBits = 0, polygonOffsetClampBits = 0;  // (the depth bias as the GX path keys it)
};
// THE ONE SEAM to the GPU: gx::create_pipeline_text (gx/pipeline.hpp, defined in gen_pipeline.cpp, the one file of this path
// that holds wgpu): the module from this text and the pipeline from the fixed state, on a target layout
}  // namespace aurora::fzr::text
