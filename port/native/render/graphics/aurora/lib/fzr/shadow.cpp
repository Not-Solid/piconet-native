// fzr shadow (shadow.hpp): THE KEPT GX REGISTER DECODE, moved unchanged from rec.cpp (render1 step 10, item 3). The decode of
// each register is gx regs.cpp's (bp_* / cp_* / xf_*), of the whole key gx.cpp populate_pipeline_config's, restated on the
// shadow's words. Nothing here reads the GX path's state.
#include "shadow.hpp"

#include "../gx/gx.hpp"
#include "../gx/look_keys.hpp"
#include "../gx/shader_info.hpp"

#include <cmath>
#include <cstring>

namespace aurora::fzr::rec {
namespace {
inline uint32_t rg(uint32_t v, uint32_t n, uint32_t at) noexcept { return v >> at & ((1u << n) - 1u); }
inline float fl(uint32_t bits) noexcept {
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}
inline int32_t sext11(uint32_t v) noexcept {
  return (v & 0x400u) != 0 ? static_cast<int32_t>(v | ~0x7FFu) : static_cast<int32_t>(v);
}
inline float fog_float(uint32_t v) noexcept { return fl(rg(v, 1, 19) << 31 | rg(v, 8, 11) << 23 | rg(v, 11, 0) << 12); }
inline void colour(float* dst, uint32_t packed) noexcept {
  dst[0] = static_cast<float>(packed >> 24 & 0xFFu) / 255.f, dst[1] = static_cast<float>(packed >> 16 & 0xFFu) / 255.f;
  dst[2] = static_cast<float>(packed >> 8 & 0xFFu) / 255.f, dst[3] = static_cast<float>(packed & 0xFFu) / 255.f;
}
// a stage's combiner register (0xC0 + 2i colour, 0xC1 + 2i alpha): the operation's part (bits 16-23), as bp_tev_color / _alpha
inline gx::TevOp tev_op(uint32_t v) noexcept {
  gx::TevOp o{};
  o.clamp = rg(v, 1, 19) != 0;
  o.outReg = static_cast<GXTevRegID>(rg(v, 2, 22));
  if (rg(v, 2, 16) == 3) {
    o.op = static_cast<GXTevOp>((rg(v, 1, 18) | rg(v, 2, 20) << 1) + 8);
    o.bias = GX_TB_ZERO, o.scale = GX_CS_SCALE_1;
  } else {
    o.op = static_cast<GXTevOp>(rg(v, 1, 18));
    o.bias = static_cast<GXTevBias>(rg(v, 2, 16)), o.scale = static_cast<GXTevScale>(rg(v, 2, 20));
  }
  return o;
}
}  // namespace

void state_of(const Shadow& s, uint32_t op, gx::PipelineConfig& key) noexcept {
  using namespace gx;
  const uint32_t fmt = op & 7u, prim = op & 0xF8u;
  const uint32_t gen = s.bp[0x00], cm0 = s.bp[0x41], cm1 = s.bp[0x42], fog3 = s.bp[0xF1];
  ShaderConfig c{};
  c.fogType = static_cast<u8>(rg(fog3, 3, 21) | rg(fog3, 1, 20) << 3);
  c.fogRangeEnabled = rg(s.bp[0xE8], 1, 10);
  const GXBlendMode blendMode =
      rg(cm0, 1, 11) != 0 ? GX_BM_SUBTRACT : rg(cm0, 1, 0) != 0 ? GX_BM_BLEND : rg(cm0, 1, 1) != 0 ? GX_BM_LOGIC : GX_BM_NONE;
  const auto blendOp = static_cast<GXLogicOp>(rg(cm0, 4, 12));
  if (blendMode == GX_BM_LOGIC)
    c.logicOutput = blendOp == GX_LO_INV || blendOp == GX_LO_SET ? 1 : blendOp == GX_LO_INVCOPY ? 2 : 0;

  // THE LAYOUT: VCD (CP 0x50 / 0x60), the format's VAT row (0x70 / 0x80 / 0x90 + fmt), the arrays' strides (0xB0 + n)
  uint8_t vd[GX_VA_TEX7 + 1] = {}, cnt[GX_VA_TEX7 + 1] = {}, type[GX_VA_TEX7 + 1] = {}, frac[GX_VA_TEX7 + 1] = {};
  const uint32_t lo = s.cp[0x50], hi = s.cp[0x60], va = s.cp[0x70 + fmt], vb = s.cp[0x80 + fmt], vc = s.cp[0x90 + fmt];
  for (uint32_t i = 0; i < 9; i++)
    vd[GX_VA_PNMTXIDX + i] = static_cast<uint8_t>(rg(lo, 1, i));
  vd[GX_VA_POS] = static_cast<uint8_t>(rg(lo, 2, 9)), vd[GX_VA_NRM] = static_cast<uint8_t>(rg(lo, 2, 11));
  vd[GX_VA_CLR0] = static_cast<uint8_t>(rg(lo, 2, 13)), vd[GX_VA_CLR1] = static_cast<uint8_t>(rg(lo, 2, 15));
  for (uint32_t i = 0; i < 8; i++)
    vd[GX_VA_TEX0 + i] = static_cast<uint8_t>(rg(hi, 2, i * 2));
  const auto vat = [&](int a, uint32_t c_, uint32_t t, uint32_t f) {
    cnt[a] = static_cast<uint8_t>(c_), type[a] = static_cast<uint8_t>(t), frac[a] = static_cast<uint8_t>(f);
  };
  vat(GX_VA_POS, rg(va, 1, 0), rg(va, 3, 1), rg(va, 5, 4));
  {
    const uint32_t t = rg(va, 3, 10);
    vat(GX_VA_NRM, rg(va, 1, 31) != 0 ? GX_NRM_NBT3 : rg(va, 1, 9) != 0 ? GX_NRM_NBT : GX_NRM_XYZ, t,
        t == GX_U8 || t == GX_S8 ? 6 : t == GX_U16 || t == GX_S16 ? 14 : 0);
  }
  vat(GX_VA_CLR0, rg(va, 1, 13), rg(va, 3, 14), 0);
  vat(GX_VA_CLR1, rg(va, 1, 17), rg(va, 3, 18), 0);
  vat(GX_VA_TEX0, rg(va, 1, 21), rg(va, 3, 22), rg(va, 5, 25));
  vat(GX_VA_TEX1, rg(vb, 1, 0), rg(vb, 3, 1), rg(vb, 5, 4));
  vat(GX_VA_TEX2, rg(vb, 1, 9), rg(vb, 3, 10), rg(vb, 5, 13));
  vat(GX_VA_TEX3, rg(vb, 1, 18), rg(vb, 3, 19), rg(vb, 5, 22));
  vat(GX_VA_TEX4, rg(vb, 1, 27), rg(vb, 3, 28), rg(vc, 5, 0));
  vat(GX_VA_TEX5, rg(vc, 1, 5), rg(vc, 3, 6), rg(vc, 5, 9));
  vat(GX_VA_TEX6, rg(vc, 1, 14), rg(vc, 3, 15), rg(vc, 5, 18));
  vat(GX_VA_TEX7, rg(vc, 1, 23), rg(vc, 3, 24), rg(vc, 5, 27));
  u8 at = 0;
  for (int i = GX_VA_PNMTXIDX; i <= GX_VA_TEX7; ++i) {
    if (vd[i] == GX_NONE)
      continue;
    const auto attr = static_cast<GXAttr>(i);
    const u8 n = comp_cnt_count(attr, static_cast<GXCompCnt>(cnt[i]));
    const bool nbt3 = attr == GX_VA_NRM && cnt[i] == GX_NRM_NBT3;
    auto& m = c.attrs[i];
    m = AttrConfig{.attrType = vd[i], .cnt = n, .compType = type[i], .offset = at, .stride = 0, .frac = frac[i], .le = false, .nbt3 = nbt3};
    if (vd[i] == GX_DIRECT) {
      at += comp_type_size(attr, static_cast<GXCompType>(type[i])) * n;
    } else {
      m.stride = i >= GX_VA_POS ? static_cast<u8>(s.cp[0xB0 + (i - GX_VA_POS)]) : 0;
      at += vd[i] == GX_INDEX8 ? (nbt3 ? 3 : 1) : (nbt3 ? 6 : 2);
    }
  }
  c.vtxStride = at;
  c.lineMode = prim == 0xA8 ? 1 : prim == 0xB0 ? 2 : prim == 0xB8 ? 3 : 0;

  // THE TEV: the swap table (0xF6-0xFD), a stage's order (0x28 + i / 2), indirect word (0x10 + i), combiners (0xC0 + 2i,
  // 0xC1 + 2i), konst selections (0xF6 + i / 2); the indirect stages (0x27, 0x25 / 0x26)
  for (uint32_t j = 0; j < MaxTevSwap; j++) {
    const uint32_t a = s.bp[0xF6 + 2 * j], b = s.bp[0xF7 + 2 * j];
    c.tevSwapTable[j].red = static_cast<GXTevColorChan>(rg(a, 2, 0)), c.tevSwapTable[j].green = static_cast<GXTevColorChan>(rg(a, 2, 2));
    c.tevSwapTable[j].blue = static_cast<GXTevColorChan>(rg(b, 2, 0)), c.tevSwapTable[j].alpha = static_cast<GXTevColorChan>(rg(b, 2, 2));
  }
  static constexpr GXChannelID r2c[] = {GX_COLOR0A0, GX_COLOR1A1,   GX_COLOR0A0,    GX_COLOR1A1,
                                        GX_COLOR0A0, GX_ALPHA_BUMP, GX_ALPHA_BUMPN, GX_COLOR_ZERO};
  const uint32_t stages = rg(gen, 4, 10) + 1;
  bool readsRaster = false;
  for (uint32_t i = 0; i < stages && i < MaxTevStages; i++) {
    auto& st = c.tevStages[i];
    const uint32_t tref = s.bp[0x28 + i / 2], sh = (i & 1u) * 12, ind = s.bp[0x10 + i];
    const uint32_t col = s.bp[0xC0 + 2 * i], alp = s.bp[0xC1 + 2 * i], ks = s.bp[0xF6 + i / 2];
    st.texMapId = rg(tref, 1, sh + 6) != 0 ? static_cast<GXTexMapID>(rg(tref, 3, sh)) : GX_TEXMAP_NULL;
    st.texCoordId = static_cast<GXTexCoordID>(rg(tref, 3, sh + 3));
    st.channelId = r2c[rg(tref, 3, sh + 7)];
    st.indTexStage = static_cast<GXIndTexStageID>(rg(ind, 2, 0));
    st.indTexFormat = static_cast<GXIndTexFormat>(rg(ind, 2, 2));
    st.indTexBiasSel = static_cast<GXIndTexBiasSel>(rg(ind, 3, 4));
    st.indTexAlphaSel = static_cast<GXIndTexAlphaSel>(rg(ind, 2, 7));
    st.indTexMtxId = static_cast<GXIndTexMtxID>(rg(ind, 4, 9));
    st.indTexWrapS = static_cast<GXIndTexWrap>(rg(ind, 3, 13));
    st.indTexWrapT = static_cast<GXIndTexWrap>(rg(ind, 3, 16));
    st.indTexUseOrigLOD = rg(ind, 1, 19) != 0;
    st.indTexAddPrev = rg(ind, 1, 20) != 0;
    st.colorPass.d = static_cast<GXTevColorArg>(rg(col, 4, 0)), st.colorPass.c = static_cast<GXTevColorArg>(rg(col, 4, 4));
    st.colorPass.b = static_cast<GXTevColorArg>(rg(col, 4, 8)), st.colorPass.a = static_cast<GXTevColorArg>(rg(col, 4, 12));
    st.colorOp = tev_op(col);
    st.tevSwapRas = static_cast<GXTevSwapSel>(rg(alp, 2, 0)), st.tevSwapTex = static_cast<GXTevSwapSel>(rg(alp, 2, 2));
    st.alphaPass.d = static_cast<GXTevAlphaArg>(rg(alp, 3, 4)), st.alphaPass.c = static_cast<GXTevAlphaArg>(rg(alp, 3, 7));
    st.alphaPass.b = static_cast<GXTevAlphaArg>(rg(alp, 3, 10)), st.alphaPass.a = static_cast<GXTevAlphaArg>(rg(alp, 3, 13));
    st.alphaOp = tev_op(alp);
    st.kcSel = static_cast<GXTevKColorSel>(rg(ks, 5, (i & 1u) ? 14 : 4));
    st.kaSel = static_cast<GXTevKAlphaSel>(rg(ks, 5, (i & 1u) ? 19 : 9));
    // (what no input of the stage reads is out of the key: populate_pipeline_config's rule)
    const auto reads = [](const auto& pass, auto... args) {
      return ((pass.a == args || pass.b == args || pass.c == args || pass.d == args) || ...);
    };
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
  c.tevStageCount = stages;
  const uint32_t inds = rg(gen, 3, 16);
  for (uint32_t i = 0; i < inds && i < MaxIndStages; i++) {
    const uint32_t ref = s.bp[0x27], sc = s.bp[0x25 + i / 2];
    c.indStages[i].texMapId = static_cast<GXTexMapID>(rg(ref, 3, i * 6));
    c.indStages[i].texCoordId = static_cast<GXTexCoordID>(rg(ref, 3, i * 6 + 3));
    c.indStages[i].scaleS = static_cast<GXIndTexScale>(rg(sc, 4, (i & 1u) * 8));
    c.indStages[i].scaleT = static_cast<GXIndTexScale>(rg(sc, 4, (i & 1u) * 8 + 4));
  }
  c.numIndStages = inds;
  unread_swaps_out(c);

  // THE CHANNELS (XF 0x100E + n) and THE TEXGENS (XF 0x103F their number, 0x1040 + n, 0x1050 + n, the matrix indices 0x1018 / 0x1019)
  const auto sampled = build_shader_info(c).sampledColorChannels;
  for (uint32_t i = 0; i < MaxColorChannels; i++) {
    const uint32_t v = s.xf[0x100E + i];
    if (!readsRaster || !sampled.test(i % 2))
      continue;
    auto& cc = c.colorChannels[i];
    cc.matSrc = static_cast<GXColorSrc>(rg(v, 1, 0));
    if (rg(v, 1, 1) == 0)
      continue;  // (only the material's source matters with the lighting off)
    cc.lightingEnabled = true;
    cc.ambSrc = static_cast<GXColorSrc>(rg(v, 1, 6));
    cc.diffFn = static_cast<GXDiffuseFn>(rg(v, 2, 7));
    cc.attnFn = rg(v, 1, 10) == 0 ? GX_AF_SPEC : rg(v, 1, 9) == 0 ? GX_AF_NONE : GX_AF_SPOT;
  }
  static constexpr GXTexGenSrc rowToSrc[] = {GX_TG_POS,  GX_TG_NRM,  GX_TG_COLOR0, GX_TG_BINRM, GX_TG_TANGENT,
                                             GX_TG_TEX0, GX_TG_TEX1, GX_TG_TEX2,   GX_TG_TEX3,  GX_TG_TEX4,
                                             GX_TG_TEX5, GX_TG_TEX6, GX_TG_TEX7};
  const uint32_t gens = s.xf[0x103F];
  for (uint32_t i = 0; i < gens && i < MaxTexCoord; i++) {
    auto& t = c.tcgs[i];
    const uint32_t v = s.xf[0x1040 + i], post = s.xf[0x1050 + i];
    const uint32_t tg = rg(v, 3, 4), row = rg(v, 5, 7);
    if (tg == 0)
      t.type = rg(v, 1, 1) != 0 ? GX_TG_MTX3x4 : GX_TG_MTX2x4;
    else if (tg == 1)
      t.type = static_cast<GXTexGenType>(rg(v, 3, 15) + 2);
    else if (tg == 2 || tg == 3)
      t.type = GX_TG_SRTG, t.src = tg == 2 ? GX_TG_COLOR0 : GX_TG_COLOR1;
    t.embossSrc = static_cast<u8>(rg(v, 3, 12));
    if (tg != 2 && tg != 3 && row < 13)
      t.src = rowToSrc[row];
    t.mtx = static_cast<GXTexMtx>(i < 4 ? rg(s.xf[0x1018], 6, 6 + i * 6) : rg(s.xf[0x1019], 6, (i - 4) * 6));
    t.postMtx = static_cast<GXPTTexMtx>(rg(post, 6, 0) + 64);
    t.normalize = rg(post, 1, 8) != 0;
  }
  {
    const uint32_t v = s.bp[0xF3];
    AlphaCompare ac{};
    ac.ref0 = rg(v, 8, 0), ac.ref1 = rg(v, 8, 8);
    ac.comp0 = static_cast<GXCompare>(rg(v, 3, 16)), ac.comp1 = static_cast<GXCompare>(rg(v, 3, 19));
    ac.op = static_cast<GXAlphaOp>(rg(v, 2, 22));
    if (ac)
      c.alphaCompare = ac;
  }

  // THE PIPELINE'S OWN REGISTERS: genMode's cull, zmode 0x40, cmode0 0x41, cmode1 0x42, the pixel format 0x43
  const uint32_t hwCull = rg(gen, 2, 14);
  const GXCullMode cull = c.lineMode != 0 ? GX_CULL_NONE
                          : hwCull == GX_CULL_FRONT ? GX_CULL_BACK : hwCull == GX_CULL_BACK ? GX_CULL_FRONT : static_cast<GXCullMode>(hwCull);
  const bool hasAlpha = rg(s.bp[0x43], 3, 0) == 1;  // (GX_PF_RGBA6_Z24)
  const bool alphaUpdate = hasAlpha && rg(cm0, 1, 4) != 0;
  const auto factor = [hasAlpha](uint32_t f) {
    if (!hasAlpha && f == GX_BL_DSTALPHA)
      return GX_BL_ONE;
    if (!hasAlpha && f == GX_BL_INVDSTALPHA)
      return GX_BL_ZERO;
    return static_cast<GXBlendFactor>(f);
  };
  key = {
      .shaderConfig = c,
      .depthFunc = static_cast<GXCompare>(rg(s.bp[0x40], 3, 1)),
      .cullMode = cull,
      .blendMode = blendMode,
      .blendFacSrc = factor(rg(cm0, 3, 8)),
      .blendFacDst = factor(rg(cm0, 3, 5)),
      .blendOp = blendOp,
      .dstAlpha = alphaUpdate && rg(cm1, 1, 8) != 0 ? rg(cm1, 8, 0) : UINT32_MAX,
      .polygonOffsetBits = 0,       // (the polygon offset is a host command of Aurora's own: no register of the game's)
      .polygonOffsetScaleBits = 0,
      .polygonOffsetClampBits = 0,
      .depthCompare = rg(s.bp[0x40], 1, 0) != 0,
      .depthUpdate = rg(s.bp[0x40], 1, 4) != 0,
      .alphaUpdate = alphaUpdate,
      .colorUpdate = rg(cm0, 1, 3) != 0,
  };
  if (ppl_on()) [[unlikely]]  // (a host setting, no GX state: Per-pixel lighting)
    key.shaderConfig.perPixelLight = look::per_pixel_applies(key.shaderConfig);
}

void values_of(const Shadow& s, uint32_t groups, gen::Values& v) noexcept {
  const auto has = [groups](uint32_t g) { return (groups >> g & 1u) != 0; };
  if (has(FZR_REC_MTX)) {
    v.currentPnMtx = rg(s.xf[0x1018], 6, 0) / 3;
    std::memset(v.pn, 0, sizeof v.pn);
    for (uint32_t i = 0; i < 10; i++) {
      std::memcpy(v.pn[i], s.xf + i * 12, 48);  // the position matrix (XF memory 12 i)
      for (uint32_t k = 0; k < 9; k++)          // its normal matrix (0x400 + 9 i): 3 x 3 into rows of 4
        v.pn[i][12 + k / 3 * 4 + k % 3] = fl(s.xf[0x400 + i * 9 + k]);
    }
    std::memcpy(v.texMtx, s.xf + 0x78, sizeof v.texMtx);
  }
  if (has(FZR_REC_POST))
    std::memcpy(v.ptTexMtx, s.xf + 0x500, sizeof v.ptTexMtx);
  if (has(FZR_REC_LIGHT)) {
    std::memset(v.lights, 0, sizeof v.lights);
    for (uint32_t i = 0; i < 8; i++) {
      const uint32_t* l = s.xf + 0x600 + i * 16;
      float* d = v.lights[i];  // position, direction, colour, angle attenuation, distance attenuation
      d[0] = fl(l[10]), d[1] = fl(l[11]), d[2] = fl(l[12]);
      d[4] = fl(l[13]), d[5] = fl(l[14]), d[6] = fl(l[15]);
      colour(d + 8, l[3]);
      d[12] = fl(l[4]), d[13] = fl(l[5]), d[14] = fl(l[6]);
      d[16] = fl(l[7]), d[17] = fl(l[8]), d[18] = fl(l[9]);
    }
    for (uint32_t ch = 0; ch < 4; ch++) {  // COLOR0, COLOR1, ALPHA0, ALPHA1
      const uint32_t ctl = s.xf[0x100E + ch];
      v.lightMask[ch] = rg(ctl, 4, 2) | rg(ctl, 4, 11) << 4;
      colour(v.chanAmb[ch], s.xf[0x100A + (ch & 1u)]);
      colour(v.chanMat[ch], s.xf[0x100C + (ch & 1u)]);
    }
  }
  if (has(FZR_REC_TEV)) {
    for (uint32_t i = 0; i < 4; i++) {
      const uint32_t ra = s.bp[0xE0 + 2 * i], bg = s.bp[0xE1 + 2 * i], kra = s.bp[0x100 + 2 * i], kbg = s.bp[0x101 + 2 * i];
      v.tevReg[i][0] = static_cast<float>(sext11(rg(ra, 11, 0))) / 255.f, v.tevReg[i][3] = static_cast<float>(sext11(rg(ra, 11, 12))) / 255.f;
      v.tevReg[i][2] = static_cast<float>(sext11(rg(bg, 11, 0))) / 255.f, v.tevReg[i][1] = static_cast<float>(sext11(rg(bg, 11, 12))) / 255.f;
      v.konst[i][0] = static_cast<float>(rg(kra, 8, 0)) / 255.f, v.konst[i][3] = static_cast<float>(rg(kra, 8, 12)) / 255.f;
      v.konst[i][2] = static_cast<float>(rg(kbg, 8, 0)) / 255.f, v.konst[i][1] = static_cast<float>(rg(kbg, 8, 12)) / 255.f;
    }
  }
  if (has(FZR_REC_FOG)) {
    const uint32_t f0 = s.bp[0xEE], f1 = s.bp[0xEF], f2 = s.bp[0xF0], f3 = s.bp[0xF1], fc = s.bp[0xF2];
    const uint32_t type = rg(f3, 3, 21) | rg(f3, 1, 20) << 3, shift = f2 & 0x1Fu;
    v.fogType = static_cast<uint8_t>(type);
    v.fogA = (type & 8u) != 0 ? fog_float(f0) : std::ldexp(fog_float(f0), static_cast<int>(shift));
    v.fogB = std::ldexp(static_cast<float>(rg(f1, 24, 0)) / 8388638.0f, static_cast<int>(shift) - 1);
    v.fogC = fog_float(f3);
    v.fogColor[0] = static_cast<float>(rg(fc, 8, 16)) / 255.f, v.fogColor[1] = static_cast<float>(rg(fc, 8, 8)) / 255.f;
    v.fogColor[2] = static_cast<float>(rg(fc, 8, 0)) / 255.f, v.fogColor[3] = 1.f;
    v.fogRangeCenter = static_cast<int16_t>(static_cast<int16_t>(rg(s.bp[0xE8], 10, 0)) - 342);
    for (uint32_t j = 0; j < 5; j++) {
      v.fogRangeK[2 * j] = static_cast<uint16_t>(rg(s.bp[0xE9 + j], 12, 0));
      v.fogRangeK[2 * j + 1] = static_cast<uint16_t>(rg(s.bp[0xE9 + j], 12, 12));
    }
  }
  if (has(FZR_REC_TEXV)) {
    for (uint32_t i = 0; i < 8; i++) {
      v.texScale[i][0] = static_cast<uint16_t>(s.bp[0x30 + 2 * i]);
      v.texScale[i][1] = static_cast<uint16_t>(s.bp[0x31 + 2 * i]);
    }
    for (uint32_t i = 0; i < 3; i++) {
      uint32_t raw = 0;
      bool seen = false;  // (the exponent is made at a write of any of the matrix's three registers: gx bp_ind_mtx; before one it is 0)
      for (uint32_t col = 0; col < 3; col++) {
        const uint32_t w = s.bp[0x06 + 3 * i + col];
        seen = seen || s.bpSeen[0x06 + 3 * i + col] != 0;
        v.indMtx[i][2 * col] = static_cast<float>(sext11(rg(w, 11, 0))) / 1024.0f;
        v.indMtx[i][2 * col + 1] = static_cast<float>(sext11(rg(w, 11, 11))) / 1024.0f;
        raw |= (col == 2 ? rg(w, 2, 22) & 1u : rg(w, 2, 22)) << (col * 2);
      }
      v.indScaleExp[i] = seen ? static_cast<int8_t>(static_cast<int8_t>(raw) - 17) : int8_t{0};
    }
  }
  if (has(FZR_REC_VIEW)) {
    const float sx = fl(s.xf[0x101A]), sy = fl(s.xf[0x101B]), ox = fl(s.xf[0x101D]);
    const float width = sx * 2.0f;
    v.logicalW = width;
    v.logicalH = -sy * 2.0f;
    v.logicalLeft = ox - static_cast<float>(static_cast<int32_t>(rg(s.bp[0x59], 10, 0)) * 2) - width / 2.0f;
    std::memset(v.proj, 0, sizeof v.proj);
    const uint32_t* p = s.xf + 0x1020;
    v.proj[0] = fl(p[0]), v.proj[5] = fl(p[2]), v.proj[10] = fl(p[4]), v.proj[11] = fl(p[5]);
    if (p[6] == 1)  // GX_ORTHOGRAPHIC
      v.proj[3] = fl(p[1]), v.proj[7] = fl(p[3]), v.proj[15] = 1.0f;
    else
      v.proj[2] = fl(p[1]), v.proj[6] = fl(p[3]), v.proj[14] = -1.0f;
  }
  if (has(FZR_REC_LINE)) {
    const uint32_t w = s.bp[0x22];
    v.lineWidth = static_cast<uint8_t>(rg(w, 8, 0)), v.pointSize = static_cast<uint8_t>(rg(w, 8, 8));
    v.lineTexOffset = static_cast<uint8_t>(rg(w, 3, 16)), v.pointTexOffset = static_cast<uint8_t>(rg(w, 3, 19));
    v.lineHalfAspect = static_cast<uint8_t>(rg(w, 1, 22));
    v.pointMask = v.lineMask = 0;
    for (uint32_t i = 0; i < 8; i++) {
      v.lineMask |= static_cast<uint8_t>(rg(s.bp[0x30 + 2 * i], 1, 18) << i);
      v.pointMask |= static_cast<uint8_t>(rg(s.bp[0x30 + 2 * i], 1, 19) << i);
    }
  }
}

// (rec7) THE TARGET FROM THE SHADOW: gx regs.cpp's xf_load_viewport / bp_scissor / xf_load_projection, the same arithmetic
void target_of(const Shadow& s, Target& t) noexcept {
  const bool offSeen = s.bpSeen[0x59] != 0;  // (before 0x59 is written: 342, regs.cpp scissor_box_origin)
  const int32_t offsX = offSeen ? static_cast<int32_t>(rg(s.bp[0x59], 10, 0)) * 2 : 342;
  const int32_t offsY = offSeen ? static_cast<int32_t>(rg(s.bp[0x59], 10, 10)) * 2 : 342;
  const float sx = fl(s.xf[0x101A]), sy = fl(s.xf[0x101B]), sz = fl(s.xf[0x101C]);
  const float ox = fl(s.xf[0x101D]), oy = fl(s.xf[0x101E]), oz = fl(s.xf[0x101F]);
  const float width = sx * 2.0f, height = -sy * 2.0f;
  t.viewport[0] = ox - static_cast<float>(offsX) - width / 2.0f;
  t.viewport[1] = oy - static_cast<float>(offsY) - height / 2.0f;
  t.viewport[2] = width, t.viewport[3] = height;
  t.viewport[4] = (oz - sz) / 1.6777215e7f, t.viewport[5] = oz / 1.6777215e7f;
  const uint32_t scis0 = s.bp[0x20], scis1 = s.bp[0x21];
  const int32_t tp = static_cast<int32_t>(rg(scis0, 11, 0)) - offsY, lf = static_cast<int32_t>(rg(scis0, 11, 12)) - offsX;
  const int32_t bm = static_cast<int32_t>(rg(scis1, 11, 0)) - offsY, rt = static_cast<int32_t>(rg(scis1, 11, 12)) - offsX;
  t.scissor[0] = lf, t.scissor[1] = tp, t.scissor[2] = rt - lf + 1 > 0 ? rt - lf + 1 : 0, t.scissor[3] = bm - tp + 1 > 0 ? bm - tp + 1 : 0;
  t.projType = s.xf[0x1026], t.pad = 0;
}
}  // namespace aurora::fzr::rec
