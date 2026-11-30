// fzr::prog: a Program written by GX calls (program.hpp says what and why). Each function writes what the GX SDK's own
// function of that name writes into the hardware's registers, as the recorder decodes those registers (rec.cpp state_of):
// the round trip through the register's fields is done here once, so both sides carry the same values.
#include "program.hpp"

#include <cstring>

#include "../gx/look_keys.hpp"
#include "../gx/shader_info.hpp"

namespace aurora::fzr::prog {
namespace {
using namespace gx;
// a TEV order's channel as the register holds it (the SDK's c2r) and as the recorder reads it back (its r2c)
GXChannelID channel_round_trip(uint32_t ch) noexcept {
  switch (ch) {
  case GX_COLOR0:
  case GX_ALPHA0:
  case GX_COLOR0A0:
    return GX_COLOR0A0;
  case GX_COLOR1:
  case GX_ALPHA1:
  case GX_COLOR1A1:
    return GX_COLOR1A1;
  case GX_ALPHA_BUMP:
    return GX_ALPHA_BUMP;
  case GX_ALPHA_BUMPN:
    return GX_ALPHA_BUMPN;
  default:  // (GX_COLOR_ZERO, GX_COLOR_NULL: register value 7)
    return GX_COLOR_ZERO;
  }
}
// a combiner's operation as the register holds it and the recorder reads it back (tev_op): a compare keeps no bias / scale
TevOp op_round_trip(uint32_t op, uint32_t bias, uint32_t scale, bool clamp, uint32_t reg) noexcept {
  TevOp o{};
  o.clamp = clamp;
  o.outReg = static_cast<GXTevRegID>(reg & 3u);
  if (op <= GX_TEV_SUB) {
    o.op = static_cast<GXTevOp>(op);
    o.bias = static_cast<GXTevBias>(bias & 3u);
    o.scale = static_cast<GXTevScale>(scale & 3u);
  } else {
    o.op = static_cast<GXTevOp>(op);
    o.bias = GX_TB_ZERO, o.scale = GX_CS_SCALE_1;
  }
  return o;
}
}  // namespace

Gx::Gx() noexcept {
  for (uint32_t i = 0; i < MaxTevStages; ++i)
    c_.tevStages[i] = TevStage{};
}

void Gx::SetNumTevStages(uint32_t n) noexcept {
  c_.tevStageCount = n < 1 ? 1 : n > MaxTevStages ? MaxTevStages : n;
  o_.stages = n;
}
void Gx::SetTevOrder(uint32_t stage, uint32_t coord, uint32_t map, uint32_t channel) noexcept {
  if (stage >= MaxTevStages)
    return;
  auto& s = c_.tevStages[stage];
  // (the SDK: a null map disables the stage's map and keeps map 0; a null coordinate is coordinate 0)
  s.texMapId = (map & 0xFFu) == GX_TEXMAP_NULL || (map & 0x100u) != 0 ? GX_TEXMAP_NULL : static_cast<GXTexMapID>(map & 7u);
  s.texCoordId = (coord & 0xFFu) == GX_TEXCOORD_NULL ? GX_TEXCOORD0 : static_cast<GXTexCoordID>(coord & 7u);
  s.channelId = channel_round_trip(channel);
}
void Gx::SetTevColorIn(uint32_t stage, uint32_t a, uint32_t b, uint32_t c, uint32_t d) noexcept {
  if (stage >= MaxTevStages)
    return;
  auto& p = c_.tevStages[stage].colorPass;
  p.a = static_cast<GXTevColorArg>(a & 15u), p.b = static_cast<GXTevColorArg>(b & 15u);
  p.c = static_cast<GXTevColorArg>(c & 15u), p.d = static_cast<GXTevColorArg>(d & 15u);
}
void Gx::SetTevAlphaIn(uint32_t stage, uint32_t a, uint32_t b, uint32_t c, uint32_t d) noexcept {
  if (stage >= MaxTevStages)
    return;
  auto& p = c_.tevStages[stage].alphaPass;
  p.a = static_cast<GXTevAlphaArg>(a & 7u), p.b = static_cast<GXTevAlphaArg>(b & 7u);
  p.c = static_cast<GXTevAlphaArg>(c & 7u), p.d = static_cast<GXTevAlphaArg>(d & 7u);
}
void Gx::SetTevColorOp(uint32_t stage, uint32_t op, uint32_t bias, uint32_t scale, bool clamp, uint32_t reg) noexcept {
  if (stage < MaxTevStages)
    c_.tevStages[stage].colorOp = op_round_trip(op, bias, scale, clamp, reg);
}
void Gx::SetTevAlphaOp(uint32_t stage, uint32_t op, uint32_t bias, uint32_t scale, bool clamp, uint32_t reg) noexcept {
  if (stage < MaxTevStages)
    c_.tevStages[stage].alphaOp = op_round_trip(op, bias, scale, clamp, reg);
}
void Gx::SetTevKColorSel(uint32_t stage, uint32_t sel) noexcept {
  if (stage < MaxTevStages)
    c_.tevStages[stage].kcSel = static_cast<GXTevKColorSel>(sel & 31u);
}
void Gx::SetTevKAlphaSel(uint32_t stage, uint32_t sel) noexcept {
  if (stage < MaxTevStages)
    c_.tevStages[stage].kaSel = static_cast<GXTevKAlphaSel>(sel & 31u);
}
void Gx::SetTevSwapMode(uint32_t stage, uint32_t ras, uint32_t tex) noexcept {
  if (stage >= MaxTevStages)
    return;
  c_.tevStages[stage].tevSwapRas = static_cast<GXTevSwapSel>(ras & 3u);
  c_.tevStages[stage].tevSwapTex = static_cast<GXTevSwapSel>(tex & 3u);
}
void Gx::SetTevSwapModeTable(uint32_t table, uint32_t r, uint32_t g, uint32_t b, uint32_t a) noexcept {
  auto& t = c_.tevSwapTable[table & 3u];
  t.red = static_cast<GXTevColorChan>(r & 3u), t.green = static_cast<GXTevColorChan>(g & 3u);
  t.blue = static_cast<GXTevColorChan>(b & 3u), t.alpha = static_cast<GXTevColorChan>(a & 3u);
}
void Gx::SetTevKColor(uint32_t id, uint32_t rgba) noexcept {
  o_.block.konst[id & 3u] = rgba, o_.block.konstSet |= 1u << (id & 3u);
}
void Gx::SetTevColor(uint32_t id, uint32_t rgba) noexcept {
  o_.block.tevReg[id & 3u] = rgba, o_.block.tevRegSet |= 1u << (id & 3u);
}
void Gx::SetAlphaCompare(uint32_t comp0, uint32_t ref0, uint32_t op, uint32_t comp1, uint32_t ref1) noexcept {
  AlphaCompare ac{};
  ac.comp0 = static_cast<GXCompare>(comp0 & 7u), ac.ref0 = ref0 & 255u, ac.op = static_cast<GXAlphaOp>(op & 3u);
  ac.comp1 = static_cast<GXCompare>(comp1 & 7u), ac.ref1 = ref1 & 255u;
  c_.alphaCompare = ac ? ac : AlphaCompare{};  // (the recorder keeps a compare that is not "always" only)
}

void Gx::SetNumIndStages(uint32_t n) noexcept {
  c_.numIndStages = n & 7u;
  o_.indStages = n;
}
void Gx::SetIndTexOrder(uint32_t indStage, uint32_t coord, uint32_t map) noexcept {
  if (indStage >= MaxIndStages)
    return;
  c_.indStages[indStage].texCoordId = static_cast<GXTexCoordID>(coord & 7u);
  c_.indStages[indStage].texMapId = static_cast<GXTexMapID>(map & 7u);
}
void Gx::SetIndTexCoordScale(uint32_t indStage, uint32_t s, uint32_t t) noexcept {
  if (indStage >= MaxIndStages)
    return;
  c_.indStages[indStage].scaleS = static_cast<GXIndTexScale>(s & 15u);
  c_.indStages[indStage].scaleT = static_cast<GXIndTexScale>(t & 15u);
}
void Gx::SetTevIndirect(uint32_t stage, uint32_t indStage, uint32_t format, uint32_t bias, uint32_t mtx, uint32_t wrapS, uint32_t wrapT,
                        bool addPrev, bool utcLod, uint32_t alphaSel) noexcept {
  if (stage >= MaxTevStages)
    return;
  auto& s = c_.tevStages[stage];
  s.indTexStage = static_cast<GXIndTexStageID>(indStage & 3u);
  s.indTexFormat = static_cast<GXIndTexFormat>(format & 3u);
  s.indTexBiasSel = static_cast<GXIndTexBiasSel>(bias & 7u);
  s.indTexAlphaSel = static_cast<GXIndTexAlphaSel>(alphaSel & 3u);
  s.indTexMtxId = static_cast<GXIndTexMtxID>(mtx & 15u);
  s.indTexWrapS = static_cast<GXIndTexWrap>(wrapS & 7u);
  s.indTexWrapT = static_cast<GXIndTexWrap>(wrapT & 7u);
  s.indTexUseOrigLOD = utcLod;
  s.indTexAddPrev = addPrev;
}

void Gx::SetNumTexGens(uint32_t n) noexcept {
  gens_ = n & 15u;
  o_.texGens = n;
}
void Gx::SetTexCoordGen2(uint32_t coord, uint32_t func, uint32_t src, uint32_t mtx, bool normalize, uint32_t postMtx) noexcept {
  if (coord >= MaxTexCoord)
    return;
  auto& t = c_.tcgs[coord];
  t = TcgConfig{};
  // (the SDK's source row, read back by the recorder's row table: a bump's TEXCOORDn source keeps row 5 = TEX0 and n as the
  // emboss source)
  GXTexGenSrc s = GX_TG_TEX0;
  if (src <= GX_TG_TEX7 || src == GX_TG_COLOR0 || src == GX_TG_COLOR1)
    s = src == GX_TG_COLOR1 ? GX_TG_COLOR0 : static_cast<GXTexGenSrc>(src);
  if (func == GX_TG_MTX2x4 || func == GX_TG_MTX3x4) {
    t.type = static_cast<GXTexGenType>(func);
  } else if (func >= GX_TG_BUMP0 && func <= GX_TG_BUMP7) {
    t.type = static_cast<GXTexGenType>(func);
    t.embossSrc = static_cast<u8>((src - GX_TG_TEXCOORD0) & 7u);
  } else {  // (GX_TG_SRTG: the colour's source)
    t.type = GX_TG_SRTG;
    s = src == GX_TG_COLOR1 ? GX_TG_COLOR1 : GX_TG_COLOR0;
  }
  t.src = s;
  t.mtx = static_cast<GXTexMtx>(mtx & 63u);
  t.postMtx = static_cast<GXPTTexMtx>(((postMtx - 64u) & 63u) + 64u);
  t.normalize = normalize;
}
void Gx::SetNumChans(uint32_t n) noexcept {
  chans_ = n;
  o_.chans = n;
}
void Gx::SetChanCtrl(uint32_t chan, bool enable, uint32_t ambSrc, uint32_t matSrc, uint32_t lightMask, uint32_t diffFn, uint32_t attnFn) noexcept {
  // (the SDK's register: a specular attenuation writes no diffuse function)
  ColorChannelConfig cc{};
  cc.matSrc = static_cast<GXColorSrc>(matSrc & 1u);
  cc.lightingEnabled = enable;
  cc.ambSrc = static_cast<GXColorSrc>(ambSrc & 1u);
  cc.diffFn = attnFn == GX_AF_SPEC ? GX_DF_NONE : static_cast<GXDiffuseFn>(diffFn & 3u);
  cc.attnFn = static_cast<GXAttnFn>(attnFn);
  const auto one = [&](uint32_t i) {
    c_.colorChannels[i] = cc;
    o_.block.lightMask[i] = lightMask & 0xFFu;
    o_.block.chanSet |= 1u << (4 + i);
  };
  if (chan == GX_COLOR0A0 || chan == GX_COLOR1A1) {
    one(chan - GX_COLOR0A0);
    one(chan - GX_COLOR0A0 + 2);
  } else if (chan < 4) {
    one(chan);
  }
}
void Gx::SetChanAmbColor(uint32_t chan, uint32_t rgba) noexcept {
  const uint32_t i = chan == GX_COLOR1A1 || chan == GX_COLOR1 || chan == GX_ALPHA1 ? 1u : 0u;
  uint32_t& v = o_.block.chanAmb[i];
  if (chan == GX_ALPHA0 || chan == GX_ALPHA1)
    v = (v & ~0xFFu) | (rgba & 0xFFu);
  else if (chan == GX_COLOR0 || chan == GX_COLOR1)
    v = (v & 0xFFu) | (rgba & ~0xFFu);
  else
    v = rgba;
  o_.block.chanSet |= 1u << i;
}
void Gx::SetChanMatColor(uint32_t chan, uint32_t rgba) noexcept {
  const uint32_t i = chan == GX_COLOR1A1 || chan == GX_COLOR1 || chan == GX_ALPHA1 ? 1u : 0u;
  uint32_t& v = o_.block.chanMat[i];
  if (chan == GX_ALPHA0 || chan == GX_ALPHA1)
    v = (v & ~0xFFu) | (rgba & 0xFFu);
  else if (chan == GX_COLOR0 || chan == GX_COLOR1)
    v = (v & 0xFFu) | (rgba & ~0xFFu);
  else
    v = rgba;
  o_.block.chanSet |= 1u << (2 + i);
}
void Gx::SetVtxDescBits(uint32_t bits) noexcept { vcd_ = bits; }
void Gx::SetVtxAttrFmt(uint32_t attr, uint32_t cnt, uint32_t type, uint32_t frac) noexcept {
  if (attr == GX_VA_NBT) {  // (the SDK: NBT is the normal's format with the NBT count)
    fmt_[GX_VA_NRM] = Fmt{static_cast<uint8_t>(GX_NRM_NBT), static_cast<uint8_t>(type), static_cast<uint8_t>(frac)};
    return;
  }
  if (attr <= GX_VA_TEX7)
    fmt_[attr] = Fmt{static_cast<uint8_t>(cnt), static_cast<uint8_t>(type), static_cast<uint8_t>(frac)};
}
void Gx::LoadTexObj(uint32_t texObjGuest, uint32_t map) noexcept {
  if (map < 8)
    o_.texObj[map] = texObjGuest, o_.mapsLoaded |= 1u << map;
}
void Gx::SetBlendMode(uint32_t mode, uint32_t src, uint32_t dst, uint32_t op) noexcept {
  o_.fixed.blendMode = static_cast<uint8_t>(mode), o_.fixed.blendSrc = static_cast<uint8_t>(src);
  o_.fixed.blendDst = static_cast<uint8_t>(dst), o_.fixed.logicOp = static_cast<uint8_t>(op);
  o_.fixed.blendSet = true;
}
void Gx::SetFogType(uint32_t type) noexcept {
  o_.fixed.fogType = static_cast<uint8_t>(type), o_.fixed.fogSet = true;
}

void reduce(ShaderConfig& c) noexcept {
  const uint32_t stages = c.tevStageCount;
  bool readsRaster = false;
  for (uint32_t i = 0; i < stages && i < MaxTevStages; ++i) {
    auto& st = c.tevStages[i];
    const auto reads = [](const auto& pass, auto... args) { return ((pass.a == args || pass.b == args || pass.c == args || pass.d == args) || ...); };
    if (!reads(st.colorPass, GX_CC_KONST))
      st.kcSel = GX_TEV_KCSEL_1;
    if (!reads(st.alphaPass, GX_CA_KONST))
      st.kaSel = GX_TEV_KASEL_1;
    if (!reads(st.colorPass, GX_CC_RASC, GX_CC_RASA) && !reads(st.alphaPass, GX_CA_RASA)) {
      st.channelId = GX_COLOR_NULL;
      st.tevSwapRas = GX_TEV_SWAP0;
    } else {
      readsRaster = true;
    }
    if (st.texMapId == GX_TEXMAP_NULL && st.indTexStage == GX_INDTEXSTAGE0 && st.indTexMtxId == GX_ITM_OFF) {
      st.texCoordId = GX_TEXCOORD0;
      st.tevSwapTex = GX_TEV_SWAP0;
    }
  }
  unread_swaps_out(c);
  const auto sampled = build_shader_info(c).sampledColorChannels;
  for (uint32_t i = 0; i < MaxColorChannels; ++i) {
    auto& cc = c.colorChannels[i];
    if (!readsRaster || !sampled.test(i % 2)) {
      cc = ColorChannelConfig{};
      continue;
    }
    if (!cc.lightingEnabled)
      cc = ColorChannelConfig{.matSrc = cc.matSrc};
  }
}

void Gx::finish(Out& out, ShaderConfig* cfg) const noexcept {
  ShaderConfig c = c_;
  for (uint32_t i = gens_; i < MaxTexCoord; ++i)
    c.tcgs[i] = TcgConfig{};
  for (uint32_t i = c.tevStageCount; i < MaxTevStages; ++i)
    c.tevStages[i] = TevStage{};
  for (uint32_t i = c.numIndStages; i < MaxIndStages; ++i)
    std::memset(&c.indStages[i], 0, sizeof c.indStages[i]);
  if (chans_ == 0)
    for (auto& cc : c.colorChannels)
      cc = ColorChannelConfig{};
  // THE LAYOUT (rec.cpp state_of's loop: every attribute of the descriptor DIRECT, in GX order)
  for (auto& a : c.attrs)
    a = AttrConfig{};
  u8 at = 0;
  for (int i = GX_VA_PNMTXIDX; i <= GX_VA_TEX7; ++i) {
    if (((vcd_ >> i) & 1u) == 0 && !(i == GX_VA_NRM && ((vcd_ >> GX_VA_NBT) & 1u) != 0))  // (the SDK: NBT is the normal's slot)
      continue;
    const auto attr = static_cast<GXAttr>(i);
    const Fmt& f = fmt_[i];
    const u8 n = comp_cnt_count(attr, static_cast<GXCompCnt>(f.cnt));
    const bool nbt3 = attr == GX_VA_NRM && f.cnt == GX_NRM_NBT3;
    const uint8_t frac = attr == GX_VA_NRM ? static_cast<uint8_t>(f.type == GX_U8 || f.type == GX_S8 ? 6 : f.type == GX_U16 || f.type == GX_S16 ? 14 : 0)
                                           : f.frac;
    c.attrs[i] = AttrConfig{.attrType = GX_DIRECT, .cnt = n, .compType = f.type, .offset = at, .stride = 0, .frac = frac, .le = false, .nbt3 = nbt3};
    at = static_cast<u8>(at + comp_type_size(attr, static_cast<GXCompType>(f.type)) * n);
  }
  c.vtxStride = at;
  reduce(c);
  c.fogType = o_.fixed.fogType;
  out = o_;
  out.program = uber::program_from_gx(c);
  if (cfg != nullptr)
    *cfg = c;
}

}  // namespace aurora::fzr::prog
