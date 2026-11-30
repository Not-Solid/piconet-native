#pragma once
// fzr shadow (render1 step 10, item 3 = join1's step 2; plan row 10's ONE SHADOW): THE KEPT GX REGISTER DECODE. The register
// shadow's read access (rec::Shadow), the key and the values from it (rec::state_of / values_of: gen::State's two parts,
// gen::Values), the target (rec::target_of). Moved here unchanged from rec.hpp / rec.cpp / gen.hpp so the recorder and the
// generator can be deleted around it: the packets' readers (packet_gma.cpp, packet_imm.cpp) build a Shadow over the
// register words a packet carries (the game side's shadow rows: native sim_rules_geom.c) and decode it here.
// The value groups' numbers (FZR_REC_*) are the C interface's (the reader in gfx_dev.c counts by them).
#include <stdint.h>

enum {
  FZR_REC_FORM, FZR_REC_MTX, FZR_REC_POST, FZR_REC_LIGHT, FZR_REC_TEV, FZR_REC_FOG, FZR_REC_TEXV, FZR_REC_VIEW,
  FZR_REC_LINE, FZR_REC_TEXTURES, FZR_REC_TARGET, FZR_REC_ARRAYS, FZR_REC_TAG, FZR_REC_GROUPS
};

#ifdef __cplusplus
#include "../gx/pipeline.hpp"  // (gx::PipelineConfig: gen::State's key part)
#include "form_key.hpp"

namespace aurora::fzr::gen {
// THE STATE STRUCT (batch 6, the re-aim: fzr2/COMMON.md "THE RE-AIM", fzr2/RECORDER.md 3 and 4.1). Everything a generated form
// or its values depend on, PASSED IN: learn / same / shape / fill / block read this and nothing else (no gx::g_gxState, no GX
// texture state, no global of the GX path). ONE adapter fills it from the GX path's state today (state_from_gx /
// values_from_gx below); the recorder fills it on the game's thread later.
// - THE KEY PART (`key`): what a form's TEXT and PIPELINE depend on: the TEV stages with their konst and swap selections and
//   the swap table, the indirect stages, the texgens, the channels' sources and lighting functions, the alpha compare, the fog
//   type and its range bit, the vertex description (each attribute's type, count, format, place and stride), the line mode,
//   and the pipeline's own registers (blend, depth, cull, the colour / alpha / depth masks, the destination alpha, the polygon
//   offset). It is what same() compares, and THE FORM ID is its hash (form_id; with the fog type as data the fog byte is left
//   out of both: the type is a value then; and the destination alpha's VALUE is left out of both too, its CLASS kept (none
//   / 0 / written): the value is the blend constant the client sets at the draw. Default since batch 8;
//   AURORA_FZR_GEN_DSTDATA=0: the value in the key).
// - THE VALUES PART (`values`): what a draw's RECORD is made of: the registers as the game set them, plain words and floats
//   (no pointer, no GX type): the matrices and the current matrix index, the TEV and konst colours, the channels' colours,
//   the lights and their masks, the fog's numbers and type, the texture coordinates' scales, the indirect matrices, each
//   sampled map's size and LOD bias, the viewports' sizes, the line / point registers, the draw's identity words.
struct Values {
  float renderW, renderH, renderLeft;     // the render viewport (the block's head; the fog's range centre)
  float logicalW, logicalH, logicalLeft;  // the game's own viewport
  uint32_t currentPnMtx;                  // THE MATRIX INDEX: the draw's current position / normal matrix (0..9)
  uint8_t fogType;                        // GXFogType (0 none): a VALUE with the fog type as data, else also in the key
  uint8_t pointSize, lineWidth;           // (lines / points) in sixths of a pixel
  uint8_t pointTexOffset, lineTexOffset;  // GXTexOffset
  uint8_t lineHalfAspect;
  uint8_t pointMask, lineMask;            // bit n: texture coordinate n takes the point's / the line's offset
  float proj[16];                         // the projection as the game loaded it (rows; the depth's scale is the fill's)
  float pn[10][24];                       // position matrix i (3 rows of 4), then its normal matrix (3 rows of 4)
  float texMtx[10][12];                   // the texgens' matrices
  float ptTexMtx[20][12];                 // the post-transform matrices
  float tevReg[4][4];                     // TEVPREV, TEVREG0-2
  float konst[4][4];                      // the konst colours
  float lights[8][20];                    // a light: position, direction, colour, angle and distance attenuation (vec4 each)
  uint32_t lightMask[4];                  // by channel (COLOR0, COLOR1, ALPHA0, ALPHA1)
  float chanMat[4][4], chanAmb[4][4];     // the channels' material and ambient registers
  float fogColor[4];
  float fogA, fogB, fogC;
  int16_t fogRangeCenter;
  uint16_t fogRangeK[10];
  uint16_t texScale[8][2];                // a texture coordinate's scale registers (width - 1, height - 1)
  float indMtx[3][6];                     // the indirect matrices (3 rows of 2)
  int8_t indScaleExp[3];
  float sizeBias[8][4];                   // by GX map: width, height, LOD bias, 0 (of the texture the client binds)
  uint32_t ident[4];                      // the draw's identity words (the motion target's block: identity, material, object, flags)
  // THE KEY's DATA (form_key.hpp: what canon() leaves out of the key; rec::data_of below writes it from the draw's key): the
  // texgens' matrix / post indices and normalize bits, the fog type, the alpha compare's references, the destination alpha
  form_key::Data kd;
};
struct State {
  gx::PipelineConfig key;
  Values values;
};
}  // namespace aurora::fzr::gen

namespace aurora::fzr::rec {
// THE SHADOW'S READ ACCESS: an instance's registers as the game wrote them (plain words; the writer's own thread, or any
// thread while the writer stands still). bp: 272 words: register r at [r] (24 bits, the mask register applied), the konst
// register behind 0xE0 + i at [0x100 + i]. cp: 256 words. xf: 0x1100 words: the memory at [0 .. 0x67F], register 0x1000 + r
// at [0x1000 + r] (a float as its bits).
struct Shadow {
  const uint32_t* bp;
  const uint32_t* cp;
  const uint32_t* xf;
  const uint8_t* bpSeen;  // 272: the BP register was written at least once (a register never written is 0 in bp)
};
// THE KEY FROM THE SHADOW: the key part of gen::State (gx::PipelineConfig: what gx populate_pipeline_config makes from the
// GX path's settled state) from the registers alone. `op`: the draw's command byte (primitive | vertex format: the VAT row
// of the layout and the line mode). What of the key is no register of the game's: the polygon offset (a host command of
// Aurora's own, never sent by the native program: 0) and the ray-tracing looks (parked: not applied).
void state_of(const Shadow& s, uint32_t op, gx::PipelineConfig& key) noexcept;
// THE VALUES FROM THE SHADOW, by group: the members of gen::Values that the groups in `groups` (bit FZR_REC_*) hold are
// written, the others left as they are. MTX: currentPnMtx, pn, texMtx. POST: ptTexMtx. LIGHT: lights, lightMask, chanMat,
// chanAmb. TEV: tevReg, konst. FOG: fogType, fogColor, fogA, fogB, fogC, fogRangeCenter, fogRangeK. TEXV: texScale, indMtx,
// indScaleExp. VIEW: logicalW, logicalH, logicalLeft, proj. LINE: pointSize, lineWidth, pointTexOffset, lineTexOffset,
// lineHalfAspect, pointMask, lineMask. NOT the shadow's: renderW / renderH / renderLeft (the host's target mapping),
// sizeBias (the TEXTURE record's), ident (the tag's content: the game layer's).
void values_of(const Shadow& s, uint32_t groups, gen::Values& v) noexcept;
// THE KEY's DATA into the values (form_key.hpp data_of): at every site that makes a draw's Values beside its key (the key as the
// draw set it, before any canon), so the record holds what canon() takes out of the key
// (render1 step 10, the families) and the draw's PROGRAM: uber.hpp's words of the key's structure (form_key canon_structure), made
// once a structure and kept for the run by the structure's bytes (gen.cpp; any thread, each its own table)
const uint32_t* program_of(const gx::PipelineConfig& key) noexcept;
inline void data_of(const gx::PipelineConfig& key, gen::Values& v) noexcept {
  form_key::data_of(key, v.kd);
  v.kd.prog = program_of(key);
}
// THE TARGET of a record: the game's own (logical) viewport and scissor and the projection's type, from the VIEW group's
// registers as gx regs.cpp makes them (xf_load_viewport, bp_scissor with the scissor box offset 0x59, xf_load_projection).
// What the target is NOT: the host's mapping of it onto the render target (the layer's scale, the copy target's origin):
// that is the drawing side's (gx::map_logical_viewport / map_logical_scissor of these, on the stream's thread, where the
// target is known); and the copy registers: group[FZR_REC_TARGET]'s id (step 2's COPY record).
struct Target {
  float viewport[6];   // left, top, width, height, znear, zfar (gfx::Viewport's order)
  int32_t scissor[4];  // x, y, width, height (gfx::ClipRect's order)
  uint32_t projType;   // GX_PERSPECTIVE 0, GX_ORTHOGRAPHIC 1 (XF 0x1026 as written)
  uint32_t pad;
};
void target_of(const Shadow& s, Target& t) noexcept;
}  // namespace aurora::fzr::rec
namespace aurora::fzr {
// (render1-vk102, STAGE 2 rule 4: what-made-it-run.md 10.J) THE TARGET IN FORCE (fzr.hpp target_in_force): the newest VIEW record
// of the layer the stream draws now, its target and its projection as a 4 x 4 (row-major, as values_of's VIEW group)
struct TargetNow {
  rec::Target target{};
  float proj[16] = {};
};
}  // namespace aurora::fzr
#endif
