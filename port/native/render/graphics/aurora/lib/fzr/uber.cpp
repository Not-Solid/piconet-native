// fzr::uber: the Program's words from a GX state (uber.hpp has the layout). The uber form itself is deleted (render1 step 10).
#include "uber.hpp"

#include "../gx/gx.hpp"
#include "../gx/pipeline.hpp"
#include "../gx/shader_info.hpp"

#include <cstring>

namespace aurora::fzr::uber {
namespace {
bool samples(const gx::TevStage& s) noexcept {
  if (s.texMapId == GX_TEXMAP_NULL)
    return false;
  const auto& c = s.colorPass;
  const auto& a = s.alphaPass;
  const auto tc = [](GXTevColorArg v) { return v == GX_CC_TEXC || v == GX_CC_TEXA; };
  return tc(c.a) || tc(c.b) || tc(c.c) || tc(c.d) || a.a == GX_CA_TEXA || a.b == GX_CA_TEXA || a.c == GX_CA_TEXA || a.d == GX_CA_TEXA;
}
}  // namespace

bool expressible(const gx::ShaderConfig& c, const char** why) noexcept {
  const auto no = [&](const char* w) {
    if (why != nullptr)
      *why = w;
    return false;
  };
  if (c.lineMode != 0)
    return no("lines / points");
  if (c.softCard != 0)
    return no("a soft card");
  if (c.cardRange != 0)
    return no("a card range (the raw picture)");
  if (c.tevStageCount == 0 || c.tevStageCount > gx::MaxTevStages)
    return no("no stage");
  for (uint32_t i = 0; i < c.tevStageCount; ++i) {
    const auto& s = c.tevStages[i];
    // (step 4: the indirect stages and the bump alpha are data: the I and D words)
    if (s.indTexStage < c.numIndStages && (s.indTexMtxId != GX_ITM_OFF || s.channelId == GX_ALPHA_BUMP || s.channelId == GX_ALPHA_BUMPN)) {
      const auto& is = c.indStages[s.indTexStage];
      if (is.texCoordId > GX_TEXCOORD7 || is.texMapId > GX_TEXMAP7 || is.scaleS > GX_ITS_256 || is.scaleT > GX_ITS_256 ||
          c.tcgs[is.texCoordId].src == GX_MAX_TEXGENSRC)
        return no("an indirect stage's coordinate, map or scale");
    }
    if (s.indTexMtxId > GX_ITM_T2 || s.indTexMtxId == 4 || s.indTexMtxId == 8 || s.indTexWrapS > GX_ITW_0 || s.indTexWrapT > GX_ITW_0 ||
        s.indTexFormat > GX_ITF_3 || s.indTexBiasSel > GX_ITB_STU || s.indTexAlphaSel > GX_ITBA_U)
      return no("an indirect stage's form");
    if (samples(s) && (s.texCoordId > GX_TEXCOORD7 || s.texMapId > GX_TEXMAP7 || c.tcgs[s.texCoordId].src == GX_MAX_TEXGENSRC))
      return no("a stage's coordinate or map");
  }
  // the vertex side (step 2): what the fetch and the texgen loop read as data
  const auto plain = [](const gx::AttrConfig& a) { return a.attrType == GX_NONE || (a.compType <= GX_F32 && a.cnt >= 1 && a.cnt <= 9); };
  const auto& nrm = c.attrs[GX_VA_NRM];
  if (c.attrs[GX_VA_POS].attrType == GX_NONE || !plain(c.attrs[GX_VA_POS]) || !plain(nrm))
    return no("an attribute's form");
  for (uint32_t n = 0; n < 8; ++n)
    if (!plain(c.attrs[GX_VA_TEX0 + n]))
      return no("an attribute's form");
  for (uint32_t n = 0; n < 2; ++n)
    if (c.attrs[GX_VA_CLR0 + n].attrType != GX_NONE && c.attrs[GX_VA_CLR0 + n].compType > GX_RGBA8)
      return no("an attribute's form");
  const bool nbt = nrm.attrType != GX_NONE && nrm.cnt == 9;
  for (uint32_t n = 0; n < 8; ++n) {
    const auto& g = c.tcgs[n];
    if (g.src == GX_MAX_TEXGENSRC)
      continue;
    const bool bump = g.type >= GX_TG_BUMP0 && g.type <= GX_TG_BUMP7;
    if (g.src > GX_TG_COLOR1 || g.type > GX_TG_SRTG || (bump && g.embossSrc >= n))
      return no("a texgen's form");
    if ((bump || g.src == GX_TG_BINRM || g.src == GX_TG_TANGENT) && !nbt)
      return no("a texgen's form");
    if (g.src >= GX_TG_TEXCOORD0 && g.src <= GX_TG_TEXCOORD6 && static_cast<uint32_t>(g.src - GX_TG_TEXCOORD0) >= n)
      return no("a texgen's form");
    if (g.mtx != GX_IDENTITY && g.mtx / 3u >= 20u)
      return no("a texgen's form");
    if (g.postMtx != GX_PTIDENTITY && (g.postMtx < GX_PTTEXMTX0 || (g.postMtx - GX_PTTEXMTX0) / 3u >= 20u))
      return no("a texgen's form");
  }
  return true;
}

Program program_from_gx(const gx::ShaderConfig& c) noexcept {
  Program p;
  const auto& ac = c.alphaCompare;
  const uint32_t loads = static_cast<uint32_t>(gx::build_shader_info(c).loadsTevReg.to_ulong()) & 15u;
  p.w[0] = ((c.tevStageCount - 1u) & 15u) | loads << 4 | (static_cast<uint32_t>(ac.comp0) & 7u) << 8 | (static_cast<uint32_t>(ac.op) & 3u) << 11 |
           (static_cast<uint32_t>(ac.comp1) & 7u) << 13 | (ac.ref0 & 255u) << 16 | (ac.ref1 & 255u) << 24;
  for (uint32_t t = 0; t < 4 && t < c.tevSwapTable.size(); ++t) {
    const auto& sw = c.tevSwapTable[t];
    p.w[1] |= ((static_cast<uint32_t>(sw.red) & 3u) | (static_cast<uint32_t>(sw.green) & 3u) << 2 | (static_cast<uint32_t>(sw.blue) & 3u) << 4 |
               (static_cast<uint32_t>(sw.alpha) & 3u) << 6)
              << (8 * t);
  }
  for (uint32_t i = 0; i < c.tevStageCount && i < gx::MaxTevStages; ++i) {
    const auto& s = c.tevStages[i];
    const auto u = [](auto v) { return static_cast<uint32_t>(v); };
    uint32_t channel = 2;
    if (s.channelId <= GX_COLOR1A1)
      channel = gx::color_channel(s.channelId);
    else if (s.channelId == GX_ALPHA_BUMP || s.channelId == GX_ALPHA_BUMPN)
      channel = s.channelId == GX_ALPHA_BUMP ? 3 : 4;
    {  // THE INDIRECT WORDS (step 4; uber.hpp "I and D words"), by the generator's own conditions
      const bool hasInd = s.indTexStage < c.numIndStages;
      const bool needsCoord = s.indTexMtxId != GX_ITM_OFF;
      const bool tc = needsCoord || s.indTexWrapS != GX_ITW_OFF || s.indTexWrapT != GX_ITW_OFF || s.indTexAddPrev;
      const bool baseCoord = s.texCoordId != GX_TEXCOORD_NULL && s.texMapId != GX_TEXMAP_NULL && s.texCoordId <= GX_TEXCOORD7;
      p.w[kS + 4 * i + 3] = (u(s.indTexStage) & 3u) | (u(s.indTexFormat) & 3u) << 2 | (u(s.indTexBiasSel) & 7u) << 4 | (u(s.indTexAlphaSel) & 3u) << 7 |
                    (u(s.indTexMtxId) & 15u) << 9 | (u(s.indTexWrapS) & 7u) << 13 | (u(s.indTexWrapT) & 7u) << 16 |
                    (s.indTexAddPrev ? 1u : 0u) << 19 | (tc ? 1u : 0u) << 20 | (needsCoord && hasInd ? 1u : 0u) << 21 |
                    (baseCoord ? 1u : 0u) << 22 | (hasInd && s.indTexAlphaSel != GX_ITBA_OFF ? 1u : 0u) << 23;
      if (hasInd && (needsCoord || channel >= 3)) {  // (shader_info's usedIndStages)
        const auto& is = c.indStages[s.indTexStage];
        p.w[kI0] |= 1u << 31;
        p.w[kI + s.indTexStage] = (u(is.texCoordId) & 7u) | (u(is.texMapId) & 7u) << 3 | (u(is.scaleS) & 15u) << 6 | (u(is.scaleT) & 15u) << 10 | 1u << 14;
      }
    }
    p.w[kS + 4 * i] = (u(s.colorPass.a) & 15u) | (u(s.colorPass.b) & 15u) << 4 | (u(s.colorPass.c) & 15u) << 8 | (u(s.colorPass.d) & 15u) << 12 |
                     (u(s.colorOp.op) & 15u) << 16 | (u(s.colorOp.bias) & 3u) << 20 | (u(s.colorOp.scale) & 3u) << 22 |
                     (s.colorOp.clamp ? 1u : 0u) << 24 | (u(s.colorOp.outReg) & 3u) << 25;
    p.w[kS + 4 * i + 1] = (u(s.alphaPass.a) & 7u) | (u(s.alphaPass.b) & 7u) << 3 | (u(s.alphaPass.c) & 7u) << 6 | (u(s.alphaPass.d) & 7u) << 9 |
                     (u(s.alphaOp.op) & 15u) << 12 | (u(s.alphaOp.bias) & 3u) << 16 | (u(s.alphaOp.scale) & 3u) << 18 |
                     (s.alphaOp.clamp ? 1u : 0u) << 20 | (u(s.alphaOp.outReg) & 3u) << 21;
    p.w[kS + 4 * i + 2] = (u(s.texCoordId) & 15u) | (u(s.texMapId) & 15u) << 4 | channel << 8 | (u(s.tevSwapRas) & 3u) << 11 |
                     (u(s.tevSwapTex) & 3u) << 13 | (u(s.kcSel) & 31u) << 15 | (u(s.kaSel) & 31u) << 20 | (samples(s) ? 1u : 0u) << 25;
  }
  // THE VERTEX SIDE (step 2; uber.hpp "V words")
  uint32_t* v = p.w + kV;
  v[0] = c.vtxStride;
  for (uint32_t a = 0; a <= GX_VA_TEX7; ++a) {
    const auto& m = c.attrs[a];
    if (m.attrType == GX_NONE)
      continue;
    const bool indexed = m.attrType == GX_INDEX8 || m.attrType == GX_INDEX16;
    v[1 + a] = (m.attrType & 3u) | uint32_t{m.offset} << 2 | (m.compType & 7u) << 10 | (m.cnt & 15u) << 13 | (m.frac & 31u) << 17 |
               (indexed && m.le ? 1u : 0u) << 22 | uint32_t{m.stride} << 23 | (m.nbt3 ? 1u : 0u) << 31;
  }
  for (uint32_t i = 0; i < 4; ++i) {
    const auto& cc = c.colorChannels[i];  // (COLOR0, COLOR1, ALPHA0, ALPHA1)
    v[22] |= ((cc.lightingEnabled ? 1u : 0u) | (cc.matSrc == GX_SRC_VTX ? 2u : 0u) | (cc.ambSrc == GX_SRC_VTX ? 4u : 0u) |
              (static_cast<uint32_t>(cc.diffFn) & 3u) << 3 | (static_cast<uint32_t>(cc.attnFn) & 3u) << 5)
             << (8 * i);
  }
  for (uint32_t n = 0; n < 8; ++n) {
    const auto& g = c.tcgs[n];
    if (g.src == GX_MAX_TEXGENSRC)
      continue;
    const uint32_t msel = c.attrs[GX_VA_TEX0MTXIDX + n].attrType == GX_DIRECT ? 2u : g.mtx == GX_IDENTITY ? 0u : 1u;
    const bool post = g.postMtx != GX_PTIDENTITY;
    if (g.type == GX_TG_MTX3x4)
      p.w[kI0] |= 1u << n;  // (i0 bits 0-7: texgen n divides by its third component at the pixel: one word for the eight)
    v[23 + n] = (static_cast<uint32_t>(g.src) & 31u) | (static_cast<uint32_t>(g.type) & 15u) << 5 | msel << 9 |
                (msel == 1 ? (static_cast<uint32_t>(g.mtx) / 3u) & 31u : 0u) << 11 | (g.normalize ? 1u : 0u) << 16 | (post ? 1u : 0u) << 17 |
                (post ? ((static_cast<uint32_t>(g.postMtx) - GX_PTTEXMTX0) / 3u) & 31u : 0u) << 18 | (uint32_t{g.embossSrc} & 7u) << 24 | 1u << 31;
  }
  return p;
}
}  // namespace aurora::fzr::uber
