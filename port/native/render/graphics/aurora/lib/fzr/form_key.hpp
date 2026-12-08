#pragma once
// THE FORM KEY (render1 step 10, the shader redesign A1; DESIGN INVARIANT 1: "shaders are made per STRUCTURE only; VALUES are data
// at draw time"): the ONE function that turns a draw's gx::PipelineConfig into the key its shader and pipeline are made and looked
// up by, and the ONE function that takes the values it leaves out into the draw's data. Every key site applies canon(): the one
// maker (forms.cpp parts_of), the generator's forms (gen.cpp kept_of / form_id), the immediate route's rows and forms (packet_draw.cpp
// row_of, imm_forms.cpp told_key), the seed (imm_seed.cpp: as read and as met) and the offline census
// (backends/aurora/tools/list_rule.hpp). Every site that makes a draw's Values from its key calls data_of() (shadow.hpp
// rec::data_of: packet_imm.cpp, packet_gma.cpp mesh_now, packet_imm.cpp call_draw), so the record holds what the key held.
// THE VALUES canon() takes out (each is read by the text from the record; gen.cpp block_pass, gen_source.cpp):
// (1) texgen: a sampled MTX2x4 / MTX3x4 / SRTG slot's matrix, post-matrix and normalize flag (the record's TgMtx / TgPost and
//     Data.x; form_key data_slots) become GX_IDENTITY, GX_PTIDENTITY, false; a slot no stage reads (sampled_slots) the default;
// (2) fog: the fog's TYPE becomes GX_FOG_PERSP_LIN for "fog on" (Data.y; the text picks the curve at the pixel). In a family
//     (canon) fog on / off is data too: every family has the fog's lines and block member, type 0 draws none;
// (3) the destination alpha's VALUE: its class stays (UINT32_MAX none, 0, 255 written); the value is the blend constant the
//     client sets at the draw from the record (Values::dstAlpha);
// (4) the alpha compare's two references become 0 (Data.z, Data.w); the compares and their op stay structure.
// The konst colours, TEV colours, channel colours, fog colour / distance and texture maps were data already (the block, the
// texture group); the konst SELECTION is structure.
// (5) CULL (lane A item 3, A2: cull out of the pipeline): a FRONT-culled triangle draw is keyed BACK and its triangles are turned
//     (reversed(): tri_emit.hpp's flag, the draw's turned indices); NONE, BACK and ALL stay as they are (ALL is never drawn);
// (6) THE BLEND MODE AND THE FIXED ALPHA (lane A item 3): on a dual-source layout a family form's colour blend class and its fixed
//     destination alpha (on / off and its value) and its write mask are the record's Data.y (blend_word), its pipeline the one U
//     state for every equation U takes (gpu-1: u_codes; gen_pipeline.cpp blend_data / tell_pipeline; forms.cpp make).
// (7) THE DEPTH AND THE CULL ARE THE DRAW's STATE (render1-vk52, main's ruling 11-27: what Vulkan treats as dynamic state leaves the
//     key): the depth compare (on / off and its function), the depth update and the cull (after (5)'s turn) are set per draw as
//     Vulkan dynamic state on every supported path (core 1.3: VK_DYNAMIC_STATE_CULL_MODE, DEPTH_TEST_ENABLE, DEPTH_WRITE_ENABLE,
//     DEPTH_COMPARE_OP; the device asks them in every library, vk_core.inl) and no text reads them, so the key holds one neutral
//     value (compare on, LEQUAL, update on, cull NONE) and the draw carries its own as THE Z WORD (z_word: Data::z, the batch item's
//     and the immediate draw's `z`, vk pipelines.cpp set_draw_z). The colour targets' masks a draw's depth write decides (the
//     normal, object id and motion targets: gen_pipeline.cpp tell_pipeline) are told both ways with the pipeline; the draw picks.
//     The blend stays: the text reads its class (the destination alpha's mode, the motion target, coverage: tell_pipeline_text).
// THE FAMILY (step 10 lane A, item 2): after the values, canon() turns the STRUCTURE into its family (family_bits: lit,
// indirect, alpha test, fog, line mode, per-pixel lighting, logic output, card range, matrix-indexed, soft card), a fixed union
// config marked by vtxStride kFamilyStride. The structure itself becomes data: rec::program_of (gen.cpp) makes the draw's
// uber::Program words from its canon_structure() key and data_of puts them in the record's Prog member; the family text
// (gen_source.cpp family_*) reads stages, swaps, konsts, texgens, channels and attribute forms from those words.
// Header only, no state: the census (one translation unit, no renderer) includes it as it is.
#include "../gx/gx.hpp"
#include "../gx/pipeline.hpp"  // (gx::PipelineConfig)

#include <cstdint>

namespace aurora::fzr::form_key {
// the texgen slots a config's stages read, as bits (gen_info.cpp's sampledTexCoords: TEXC / TEXA args with a texture map, the
// indirect stages' and the TEV stages' indirect coordinates, an emboss bump's source, and a slot made from another slot)
inline uint32_t sampled_slots(const gx::ShaderConfig& s) noexcept {
  uint32_t used = 0;
  const auto mark = [&](uint32_t t) {
    if (t < gx::MaxTexCoord) used |= 1u << t;
  };
  for (uint32_t i = 0; i < s.tevStageCount && i < s.tevStages.size(); ++i) {
    const auto& st = s.tevStages[i];
    const auto& c = st.colorPass;
    const auto& a = st.alphaPass;
    bool tex = false;
    for (const GXTevColorArg x : {c.a, c.b, c.c, c.d})
      tex = tex || x == GX_CC_TEXC || x == GX_CC_TEXA;
    for (const GXTevAlphaArg x : {a.a, a.b, a.c, a.d})
      tex = tex || x == GX_CA_TEXA;
    if (tex && st.texMapId != GX_TEXMAP_NULL)
      mark(st.texCoordId);
    if (st.indTexStage >= s.numIndStages)
      continue;
    const bool usesInd = st.indTexMtxId != GX_ITM_OFF || st.channelId == GX_ALPHA_BUMP || st.channelId == GX_ALPHA_BUMPN;
    const bool usesTevTc = st.indTexMtxId != GX_ITM_OFF || st.indTexWrapS != GX_ITW_OFF || st.indTexWrapT != GX_ITW_OFF || st.indTexAddPrev;
    if (usesTevTc && st.texCoordId != GX_TEXCOORD_NULL)
      mark(st.texCoordId);
    if (usesInd)
      mark(s.indStages[st.indTexStage].texCoordId);
  }
  for (uint32_t i = 0; i < gx::MaxTexCoord; ++i) {
    const auto& t = s.tcgs[i];
    if ((used >> i & 1u) && t.type >= GX_TG_BUMP0 && t.type <= GX_TG_BUMP7)
      mark(t.embossSrc);
  }
  for (uint32_t pass = 0; pass < gx::MaxTexCoord; ++pass)  // (gen.cpp canon_slots: a slot made from another slot)
    for (uint32_t i = 0; i < gx::MaxTexCoord; ++i)
      if ((used >> i & 1u) && s.tcgs[i].src >= GX_TG_TEXCOORD0 && s.tcgs[i].src <= GX_TG_TEXCOORD6)
        mark(s.tcgs[i].src - GX_TG_TEXCOORD0);
  return used;
}
// the slots a stage reads that hold the default TcgConfig (no GXSetTexCoordGen of the draw's own set it: the game reading the
// slot's leftover XF state, past its numTexGens), as bits
inline uint32_t unset_reads(const gx::ShaderConfig& s) noexcept {
  const uint32_t used = sampled_slots(s);
  uint32_t out = 0;
  for (uint32_t i = 0; i < gx::MaxTexCoord; ++i)
    if ((used >> i & 1u) && s.tcgs[i] == gx::TcgConfig{})
      out |= 1u << i;
  return out;
}
// the slots whose matrix, post-matrix and normalize flag are the record's (the texgen value, (1) above)
inline uint32_t data_slots(const gx::ShaderConfig& s) noexcept {
  uint32_t out = 0;
  const uint32_t used = sampled_slots(s);
  for (uint32_t i = 0; i < gx::MaxTexCoord; ++i)
    if ((used >> i & 1u) && (s.tcgs[i].type == GX_TG_MTX2x4 || s.tcgs[i].type == GX_TG_MTX3x4 || s.tcgs[i].type == GX_TG_SRTG))
      out |= 1u << i;
  return out;
}
// the destination alpha's class (3): what the pipeline reads of it (gen_pipeline.cpp gen_options / to_blend_state)
inline uint32_t dst_class(const gx::PipelineConfig& c) noexcept {
  if (!c.alphaUpdate || c.dstAlpha == UINT32_MAX)
    return UINT32_MAX;
  return c.dstAlpha == 0 ? 0u : 255u;
}
// THE FAMILIES (render1 step 10 item 2; DESIGN INVARIANT 0, the owner's "FAMILIES + RENDER SCALE"): the key holds a draw's FAMILY,
// the few structure bits its text branches on (lit, indirect, alpha test, fog, the line / point mode, per-pixel light, the logic
// output, range fog, matrix-indexed vertices, a soft card), beside the real pipeline state. Everything else of the shader is the
// draw's PROGRAM (uber.hpp's words: the stage count, every stage's inputs, ops, swaps, konst selects, coordinate, map and channel,
// the indirect stages and the bump alpha, the alpha compare's tests, the vertex side: the attributes' forms, the channels and the
// texgens), read by the family's one text from the record (gen.hpp Member::Prog; shadow.hpp rec::data_of writes it).
// A family's key config (family_config) is marked by vtxStride kFamilyStride: no GX vertex is 255 bytes (129 at most), and the
// mark rides the Program's round trip (V word 0), so T's decode (text.cpp state_of) gives the same config back.
inline constexpr uint8_t kFamilyStride = 0xFF;
inline bool is_family(const gx::ShaderConfig& s) noexcept { return s.vtxStride == kFamilyStride; }
enum : uint32_t { kLit = 1u, kInd = 2u, kAlphaTest = 4u, kFog = 8u, kPpl = 64u, kRange = 512u, kMatrixIdx = 1024u };  // + line mode << 4, logic << 7, soft card << 11
inline uint32_t family_bits(const gx::ShaderConfig& s) noexcept {
  uint32_t b = 0;
  for (const auto& c : s.colorChannels)
    b |= c.lightingEnabled ? kLit : 0u;
  for (const auto& t : s.tcgs)  // (an emboss texgen reads a light)
    b |= t.src != GX_MAX_TEXGENSRC && t.type >= GX_TG_BUMP0 && t.type <= GX_TG_BUMP7 ? kLit : 0u;
  for (uint32_t i = 0; i < s.tevStageCount && i < s.tevStages.size(); ++i) {
    const auto& t = s.tevStages[i];
    if (t.indTexMtxId != GX_ITM_OFF || t.indTexWrapS != GX_ITW_OFF || t.indTexWrapT != GX_ITW_OFF || t.indTexAddPrev ||
        t.channelId == GX_ALPHA_BUMP || t.channelId == GX_ALPHA_BUMPN)
      b |= kInd;
  }
  b |= static_cast<bool>(s.alphaCompare) ? kAlphaTest : 0u;
  b |= s.fogType != GX_FOG_NONE ? kFog : 0u;
  b |= uint32_t{s.lineMode} << 4 | (s.perPixelLight != 0 ? kPpl : 0u) | uint32_t{s.logicOutput} << 7 | (s.fogRangeEnabled != 0 ? kRange : 0u);
  b |= uint32_t{s.softCard} << 11;
  bool idx = s.attrs[GX_VA_PNMTXIDX].attrType != GX_NONE;
  for (uint32_t n = 0; n < 8; ++n)
    idx = idx || s.attrs[GX_VA_TEX0MTXIDX + n].attrType != GX_NONE;
  return b | (idx ? kMatrixIdx : 0u);
}
// the family's key config: a real config with the family's bits (family_bits(family_config(b, x)) == b), every attribute and
// texgen present (the text reads which are the draw's from the Program), the channels lit or not, one stage
inline gx::ShaderConfig family_config(uint32_t b, const gx::ShaderConfig& from) noexcept {
  gx::ShaderConfig s{};
  s.vtxStride = kFamilyStride;
  s.fogType = (b & kFog) != 0 ? GX_FOG_PERSP_LIN : GX_FOG_NONE;
  s.lineMode = b >> 4 & 3u, s.perPixelLight = (b & kPpl) != 0 ? 1 : 0, s.logicOutput = b >> 7 & 3u;
  s.fogRangeEnabled = (b & kRange) != 0 ? 1 : 0, s.softCard = b >> 11 & 3u, s.cardRange = from.cardRange;
  const auto attr = [&](uint32_t a, uint8_t cnt, uint8_t type) {
    auto& m = s.attrs[a];
    m = gx::AttrConfig{};
    m.attrType = GX_DIRECT, m.cnt = cnt, m.compType = type, m.le = false;
  };
  attr(GX_VA_POS, 3, GX_F32), attr(GX_VA_NRM, 3, GX_F32), attr(GX_VA_CLR0, 4, GX_RGBA8), attr(GX_VA_CLR1, 4, GX_RGBA8);
  for (uint32_t n = 0; n < 8; ++n)
    attr(GX_VA_TEX0 + n, 2, GX_F32);
  if ((b & kMatrixIdx) != 0) {
    attr(GX_VA_PNMTXIDX, 1, GX_U8);
    for (uint32_t n = 0; n < 8; ++n)
      attr(GX_VA_TEX0MTXIDX + n, 1, GX_U8);
  }
  // F1io (THE OWNER 11-25, invariant 0): the TEV program's stage count and each stage's INPUTS and OPS are the text's (gen_source.cpp
  // family_stages writes them as code); its swaps, konst selects, map / coordinate / channel and indirect work stay the Program's
  s.tevStageCount = from.tevStageCount != 0 ? from.tevStageCount : 1;
  for (uint32_t i = 0; i < s.tevStageCount && i < s.tevStages.size(); ++i) {
    const auto& f = from.tevStages[i];
    auto& t = s.tevStages[i];
    t.colorPass = f.colorPass, t.alphaPass = f.alphaPass, t.colorOp = f.colorOp, t.alphaOp = f.alphaOp;
  }
  if ((b & kInd) != 0) {
    s.numIndStages = 1;
    s.indStages[0] = gx::IndStage{GX_TEXCOORD0, GX_TEXMAP0, GX_ITS_1, GX_ITS_1};
    s.tevStages[0].indTexStage = GX_INDTEXSTAGE0, s.tevStages[0].indTexMtxId = GX_ITM_0;
  }
  // THE VERTEX STAGE BY STRUCTURE (render1-vk1 step 1b, main 11-25): which attributes the draw sends, which texgens it has (each
  // one's source and kind) and which channels it lights are the text's (the vertex stage writes only those); every attribute's
  // form, every matrix, light and function stays the Program's (V words). The record's block does not follow these (gen_info.cpp,
  // gen.cpp block_pass: the family's bits); the stages' interface follows only which texgens are 3x4 ones, so the fragment text
  // is the same for every other choice. A per-pixel-lit family, or one lit only by an emboss, keeps every channel lit
  for (uint32_t a = GX_VA_NRM; a <= GX_VA_TEX7; ++a)
    if (from.attrs[a].attrType == GX_NONE)
      s.attrs[a] = gx::AttrConfig{};
  bool anyLit = false;
  for (const auto& c : from.colorChannels)
    anyLit = anyLit || c.lightingEnabled;
  for (uint32_t i = 0; i < s.colorChannels.size(); ++i) {
    auto& c = s.colorChannels[i];
    c = gx::ColorChannelConfig{};
    if ((b & kLit) != 0 && ((b & kPpl) != 0 || !anyLit || from.colorChannels[i].lightingEnabled))
      c.lightingEnabled = true, c.diffFn = GX_DF_CLAMP, c.attnFn = GX_AF_SPOT;
  }
  for (uint32_t n = 0; n < s.tcgs.size(); ++n) {
    auto& t = s.tcgs[n];
    t = gx::TcgConfig{};
    const auto& f = from.tcgs[n];
    if (f.src == GX_MAX_TEXGENSRC)
      continue;
    // (its source, and its kind: a 2x4 or a 3x4 matrix one (a 3x4's coordinate is three wide and divided at the pixel: the stages'
    // interface follows it), an emboss (its light: the Program's), SRTG)
    t.src = f.src;
    t.type = f.type == GX_TG_MTX2x4 || f.type == GX_TG_MTX3x4 ? f.type
             : f.type >= GX_TG_BUMP0 && f.type <= GX_TG_BUMP7 ? GX_TG_BUMP0
                                                               : GX_TG_SRTG;
  }
  if ((b & kAlphaTest) != 0)
    s.alphaCompare.comp0 = GX_GREATER;
  return s;
}
// THE STRUCTURE (A1's canon): the values out of the key, the structure kept (the Program of a draw is made from it: rec::data_of)
inline void canon_structure(gx::PipelineConfig& c) noexcept {
  auto& s = c.shaderConfig;
  if (s.fogType != GX_FOG_NONE)
    s.fogType = GX_FOG_PERSP_LIN;
  c.dstAlpha = dst_class(c);
  s.alphaCompare.ref0 = 0, s.alphaCompare.ref1 = 0;
  // (render1-vk1 1b) A FAMILY's texgens are its structure already (family_config: which the draw has, no values): canon() of a family
  // key gives it back unchanged (the seed's keys are canon'd when read and again by the maker: its unsampled slots were reset there,
  // so one family had two texts, by the route that made it)
  const uint32_t used = is_family(s) ? 0xFFu : sampled_slots(s), data = is_family(s) ? 0u : data_slots(s);
  for (uint32_t i = 0; i < gx::MaxTexCoord; ++i) {
    auto& t = s.tcgs[i];
    if (!(used >> i & 1u)) {
      t = gx::TcgConfig{};
      continue;
    }
    if (data >> i & 1u)
      t.mtx = GX_IDENTITY, t.postMtx = GX_PTIDENTITY, t.normalize = false;
  }
}
// (5) a triangle draw the game culls FRONT: drawn reversed by the BACK pipeline (a line / point form's quads keep their cull)
inline bool reversed(const gx::PipelineConfig& c) noexcept { return c.cullMode == GX_CULL_FRONT && c.shaderConfig.lineMode == 0; }
// (6) THE ONE BLEND STATE U (gpu-1 piece 1, one route for every card: the blend is the pipeline's, fixed, never dynamic state).
// U = dual source: colour {ONE, ONE_MINUS_SRC1_COLOR}, alpha {ONE, ONE_MINUS_SRC1_ALPHA}, every channel written: out = S0 + D x
// (1 - S1). The shader forms S0 = c x srcFactor and S1 = 1 - dstFactor (gen_source.cpp's BlendData output) from the draw's codes
// below, so U is exactly the game's blend for every equation whose source factor does not read the destination: the source
// factor ZERO, ONE, SRCALPHA, INVSRCALPHA, the destination factor any of those or the source's colour (SRCCLR / INVSRCCLR as a
// destination factor), and "screen" (INVDSTCLR / ONE: c + D (1 - c)). The alpha follows the renderer's rule (its factors are the
// colour's, read on the alpha). A fixed destination alpha is S0.a = its value, S1.a = 1; a channel not written is S0 = 0,
// S1 = 0 (D x 1 + 0: exact). Every other equation (the destination's colour or alpha as a source factor, the destination's alpha as
// a destination factor, a subtract, a logic op that reads the destination) keeps its own factors in its pipeline ("own").
// The codes: source 0 ZERO, 1 ONE, 2 SRCALPHA, 3 INVSRCALPHA; destination 0 ZERO, 1 ONE, 2 SRCALPHA, 3 INVSRCALPHA, 4 the source's
// colour, 5 one minus it. false: an own equation
inline bool u_codes(const gx::PipelineConfig& c, uint32_t& s, uint32_t& d) noexcept {
  GXBlendFactor sf = GX_BL_ONE, df = GX_BL_ZERO;  // (NONE and the logic copies: a replace)
  if (c.blendMode == GX_BM_BLEND) {
    sf = c.blendFacSrc, df = c.blendFacDst;
  } else if (c.blendMode == GX_BM_LOGIC) {
    // (the logic ops by blending, gen_pipeline.cpp to_blend_state: COPY, INVCOPY, SET are replaces of the shader's output (its
    // logic output), CLEAR draws zero, NOOP keeps the destination; the others read the destination's colour)
    switch (c.blendOp) {
    case GX_LO_COPY: case GX_LO_INVCOPY: case GX_LO_SET: break;
    case GX_LO_CLEAR: sf = GX_BL_ZERO, df = GX_BL_ZERO; break;
    case GX_LO_NOOP: sf = GX_BL_ZERO, df = GX_BL_ONE; break;
    default: return false;
    }
  } else if (c.blendMode != GX_BM_NONE) {
    return false;  // (a subtract)
  }
  if (sf == GX_BL_INVSRCCLR && df == GX_BL_ONE) {  // ("screen": INVDSTCLR / ONE = c + D (1 - c))
    s = 1, d = 5;
    return true;
  }
  switch (sf) {
  case GX_BL_ZERO: s = 0; break;
  case GX_BL_ONE: s = 1; break;
  case GX_BL_SRCALPHA: s = 2; break;
  case GX_BL_INVSRCALPHA: s = 3; break;
  default: return false;  // (the destination's colour or alpha as a source factor)
  }
  switch (df) {
  case GX_BL_ZERO: d = 0; break;
  case GX_BL_ONE: d = 1; break;
  case GX_BL_SRCALPHA: d = 2; break;
  case GX_BL_INVSRCALPHA: d = 3; break;
  case GX_BL_SRCCLR: d = 4; break;
  case GX_BL_INVSRCCLR: d = 5; break;
  default: return false;  // (the destination's alpha as a destination factor)
  }
  return true;
}
inline bool u_covers(const gx::PipelineConfig& c) noexcept {
  uint32_t s = 0, d = 0;
  return u_codes(c, s, d);
}
// (6) THE BLEND WORD (the record's Data.y above the fog type's 4 bits; gen_source.cpp's BlendData output reads it): bits 4-6 the
// source code, 7-9 the destination code, bit 10 "own" (the pipeline's own factors: S0 = the colour, S1 = the colour, as plain dual
// source), bit 11 the fixed destination alpha written, bits 12-19 its value, bit 20 the colour not written, bit 21 the alpha not
// written (both folded into U only; an own pipeline has its write mask)
inline uint32_t blend_word(const gx::PipelineConfig& c) noexcept {
  uint32_t s = 0, d = 0;
  const bool u = u_codes(c, s, d);
  const bool fixed = c.alphaUpdate && c.dstAlpha != UINT32_MAX;
  return (u ? s << 4 | d << 7 : 1u << 10) | (fixed ? 1u << 11 | (c.dstAlpha & 255u) << 12 : 0u) | (c.colorUpdate ? 0u : 1u << 20) |
         (c.alphaUpdate ? 0u : 1u << 21);
}
// (6) the pipeline state of a family form on a layout where its blend is data (gx::blend_data: one colour target): every equation
// U takes, with any fixed alpha and any write mask, is the ONE U pipeline, so its key holds none of them (forms.cpp make, the
// immediate route's slot: imm_forms.cpp told_key, the seed's product imm_seed.cpp). An own equation keeps its own
inline void fold_blend(gx::PipelineConfig& c) noexcept {
  if (!is_family(c.shaderConfig) || !u_covers(c))
    return;
  c.blendMode = GX_BM_BLEND, c.blendFacSrc = GX_BL_ONE, c.blendFacDst = GX_BL_ZERO, c.blendOp = GX_LO_CLEAR, c.dstAlpha = UINT32_MAX;
  c.colorUpdate = true, c.alphaUpdate = true;
}
// (7) THE Z WORD: the draw's depth and cull as the Vulkan side sets them (bit 0 present; 0: the pipeline's own as told), bit 1 the
// depth tested, bit 2 written, bits 4-7 the compare (gpu::CompareFunction, the reversed depth's: UseReversedZ), bits 8-9 the cull
// (0 none, 1 front, 2 back, 3 both: GX_CULL_ALL draws no triangle) after (5)'s turn; (gpu-1 piece 4) bits 10-11 THE MOTION CLASS:
// which draws the motion pass draws (vk.cpp; the motion target's old rule: a draw that writes its colour and either its depth or,
// unblended, its whole colour, a sky drawn without depth): bit 10 the colour written (a surface where its depth is written),
// bit 11 unblended too (a surface whether or not)
inline gpu::CompareFunction depth_fn(GXCompare f) noexcept {
  switch (f) {
  case GX_NEVER: return gpu::CompareFunction::Never;
  case GX_LESS: return gx::UseReversedZ ? gpu::CompareFunction::Greater : gpu::CompareFunction::Less;
  case GX_EQUAL: return gpu::CompareFunction::Equal;
  case GX_LEQUAL: return gx::UseReversedZ ? gpu::CompareFunction::GreaterEqual : gpu::CompareFunction::LessEqual;
  case GX_GREATER: return gx::UseReversedZ ? gpu::CompareFunction::Less : gpu::CompareFunction::Greater;
  case GX_NEQUAL: return gpu::CompareFunction::NotEqual;
  case GX_GEQUAL: return gx::UseReversedZ ? gpu::CompareFunction::LessEqual : gpu::CompareFunction::GreaterEqual;
  default: return gpu::CompareFunction::Always;
  }
}
inline uint32_t z_word(const gx::PipelineConfig& c) noexcept {
  const GXCullMode cull = reversed(c) ? GX_CULL_BACK : c.cullMode;
  const uint32_t fn = static_cast<uint32_t>(c.depthCompare ? depth_fn(c.depthFunc) : gpu::CompareFunction::Always);
  return 1u | (c.depthCompare ? 2u : 0u) | (c.depthCompare && c.depthUpdate ? 4u : 0u) | (fn & 15u) << 4 |
         (static_cast<uint32_t>(cull) & 3u) << 8 | (c.colorUpdate ? 1u << 10 : 0u) |
         (c.colorUpdate && c.blendMode == GX_BM_NONE ? 1u << 11 : 0u);
}
inline constexpr uint32_t kZMotionColour = 1u << 10, kZMotionUnblended = 1u << 11;
inline bool z_culls_all(uint32_t z) noexcept { return (z & 1u) != 0 && (z >> 8 & 3u) == 3u; }
// (7) the key's neutral depth and cull (what the pipeline is told with; every draw sets its own)
inline void neutral_z(gx::PipelineConfig& c) noexcept {
  c.depthCompare = true, c.depthUpdate = true, c.depthFunc = GX_LEQUAL, c.cullMode = GX_CULL_NONE;
}
// THE FORM KEY: the family of the draw's structure and the real pipeline state but its depth and cull (7)
inline void canon(gx::PipelineConfig& c) noexcept {
  canon_structure(c);
  neutral_z(c);
  // (F1io, main 11-25 ~20:0x) FOG ON / OFF IS DATA too: every family's text holds the fog lines and its block the fog member; the
  // draw's type in Data.y (0: none) picks them at the pixel (gen_source.cpp's FogData lines: "if (gen_fty != 0u)")
  if (!is_family(c.shaderConfig))
    c.shaderConfig = family_config(family_bits(c.shaderConfig) | kFog, c.shaderConfig);
}
inline gx::PipelineConfig canonical(gx::PipelineConfig c) noexcept {
  canon(c);
  return c;
}
// THE DATA canon() takes out of a draw's key (the key as the draw set it): the draw's Values members of the same names
struct Data {
  // GXTexMtx / GXPTTexMtx of texgen i (a Values no key filled: identity, as the default TcgConfig)
  uint8_t tgMtx[8] = {GX_IDENTITY, GX_IDENTITY, GX_IDENTITY, GX_IDENTITY, GX_IDENTITY, GX_IDENTITY, GX_IDENTITY, GX_IDENTITY};
  uint8_t tgPost[8] = {GX_PTIDENTITY, GX_PTIDENTITY, GX_PTIDENTITY, GX_PTIDENTITY, GX_PTIDENTITY, GX_PTIDENTITY, GX_PTIDENTITY, GX_PTIDENTITY};
  uint8_t tgNorm = 0;           // bit i: texgen i normalizes before its post-matrix
  uint8_t fogType = 0;          // GXFogType (0 none)
  uint8_t alphaRef[2] = {};     // the alpha compare's references
  uint32_t dstAlpha = UINT32_MAX;  // the fixed destination alpha as set (UINT32_MAX none)
  uint32_t blend = 0;           // (6) blend_word: the U codes or own, the fixed alpha and its value, the masks (Data.y bits 4-21)
  bool reversed = false;        // (5) the draw's triangles turned: its cull FRONT, drawn by the BACK pipeline
  uint32_t z = 0;               // (7) z_word: the draw's depth and cull, set as Vulkan dynamic state at its draw
  const uint32_t* prog = nullptr;  // (the families) the draw's Program words (uber.hpp, 104; rec::data_of; null: none, zeros)
};
inline void data_of(const gx::PipelineConfig& c, Data& d) noexcept {
  const auto& s = c.shaderConfig;
  d.tgNorm = 0;
  for (uint32_t i = 0; i < 8; ++i) {
    const auto& t = s.tcgs[i];
    d.tgMtx[i] = static_cast<uint8_t>(t.mtx), d.tgPost[i] = static_cast<uint8_t>(t.postMtx);
    d.tgNorm |= static_cast<uint8_t>((t.normalize ? 1u : 0u) << i);
  }
  d.fogType = s.fogType;
  d.alphaRef[0] = static_cast<uint8_t>(s.alphaCompare.ref0), d.alphaRef[1] = static_cast<uint8_t>(s.alphaCompare.ref1);
  d.dstAlpha = c.dstAlpha;
  d.blend = blend_word(c), d.reversed = reversed(c), d.z = z_word(c);
}
}  // namespace aurora::fzr::form_key
