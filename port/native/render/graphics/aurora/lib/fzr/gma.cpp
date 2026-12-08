// fzr::gma: F-Zero GX's material set-up, ported line by line (gma.hpp says what, which functions, and what is not ported).
// Each block below names the DOL function it is; each Gx call is the DOL wrapper's GX call (fn_800734A8 GXSetTevOrder,
// fn_80072C24 / fn_80072D64 GXSetTevColorIn / Op, fn_80072CC4 / fn_80072E20 GXSetTevAlphaIn / Op, fn_80073C6C a direct
// stage, fn_80072AB0 GXSetTevSwapMode, fn_800729B0 GXSetTevSwapModeTable, fn_800735C8 / fn_80073620 GXSetTevKColorSel /
// KAlphaSel, fn_800736C0 GXSetTevKColor, fn_800371F8 GXSetTevColor, fn_800745A4 GXSetTexCoordGen2, fn_80073778
// GXLoadTexObj, fn_800747D0 GXSetChanCtrl, fn_80072614 / fn_800725DC the channel's ambient / material colour, fn_800738E0
// GXSetIndTexOrder, fn_80073B50 GXSetTevIndirect, fn_8007264C GXSetVtxAttrFmt, fn_800728A8 GXSetBlendMode).
#include "gma.hpp"

#include <algorithm>
#include <cstring>

namespace aurora::fzr::gma {
namespace {
constexpr uint32_t ZERO_C = GX_CC_ZERO, TEXC = GX_CC_TEXC, KONST_C = GX_CC_KONST, ONE_C = GX_CC_ONE;
constexpr uint32_t ZERO_A = GX_CA_ZERO, TEXA = GX_CA_TEXA, KONST_A = GX_CA_KONST;

// fn_80075908's state record loc_54 (the counters) and loc_8 (the raster inputs and the layer's ops)
struct St {
  uint32_t stage = 0, coord = 0, texmtx = GX_TEXMTX5, map = 1, ind = 0;  // a[0], a[1], a[2], a[3] (map 0: the specular ramp's), a[4]
  Live* live = nullptr;  // (render1-vk87) the registers loaded by a rule of live_colour
};
struct Ras {
  uint32_t c = GX_CC_RASC, a = GX_CA_RASA;  // loc_8 a[2], a[3]: the colour / alpha the next stage starts from
  uint32_t colorOp = 0, alphaOp = 0;        // loc_8 b[0], b[1] (s16 at +16 / +18)
};
uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) noexcept { return uint32_t{r} << 24 | uint32_t{g} << 16 | uint32_t{b} << 8 | a; }
// the PPC's float to byte (fctiwz, the low byte stored)
uint8_t fbyte(float f) noexcept { return static_cast<uint8_t>(static_cast<int32_t>(f)); }
// THE DOL'S WRAPPERS (fn_80072C24 / fn_80072CC4, fn_800728A8, fn_800735C8 / fn_80073620, fn_800739E0): every write taken, as the
// game means it (render1-vk82: the caches' skipped writes are not modelled; a kit is made at the file's load)
class Dol : public prog::Gx {
public:
  // fn_800728A8 (mode 1 here: the model renderer's)
  void Blend(uint32_t src, uint32_t dst) noexcept { Gx::SetBlendMode(GX_BM_BLEND, src, dst, GX_LO_CLEAR); }
};

// fn_80075D48: a plain layer's stage(s) (its texgen is set by the caller)
void plain(Dol& g, St& st, Ras& r) noexcept {
  g.SetTevDirect(st.stage);
  g.SetTevSwapMode(st.stage, 0, 0);
  g.SetTevOrder(st.stage, st.coord, st.map, GX_COLOR0A0);
  switch (r.colorOp) {
  case 1:
    g.SetTevColorIn(st.stage, ZERO_C, TEXC, ONE_C, r.c);
    g.SetTevColorOp(st.stage, 0, 0, 0, true, 0);
    break;
  case 2:
    g.SetTevColorIn(st.stage, ZERO_C, TEXC, ONE_C, r.c);
    g.SetTevColorOp(st.stage, 1, 0, 0, true, 0);
    break;
  case 0:
    g.SetTevColorIn(st.stage, ZERO_C, TEXC, r.c, ZERO_C);
    g.SetTevColorOp(st.stage, 0, 0, 0, true, 0);
    break;
  case 4:  // (decal: two stages; the second takes the alpha switch below)
    g.SetTevColorIn(st.stage, ZERO_C, TEXC, GX_CC_RASC, ZERO_C);
    g.SetTevColorOp(st.stage, 0, 0, 0, true, 3);
    g.SetTevAlphaIn(st.stage, ZERO_A, ZERO_A, ZERO_A, r.a);
    g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
    st.stage++;
    g.SetTevDirect(st.stage);
    g.SetTevSwapMode(st.stage, 0, 0);
    g.SetTevOrder(st.stage, st.coord, st.map, GX_COLOR_NULL);
    g.SetTevColorIn(st.stage, r.c, GX_CC_C2, GX_CC_TEXA, ZERO_C);
    g.SetTevColorOp(st.stage, 0, 0, 0, true, 0);
    break;
  case 3:
    g.SetTevColorIn(st.stage, ZERO_C, ZERO_C, ZERO_C, r.c);
    g.SetTevColorOp(st.stage, 0, 0, 0, true, 0);
    break;
  default:  // (no write: the stage keeps what it held)
    break;
  }
  switch (r.alphaOp) {
  case 1:
    g.SetTevAlphaIn(st.stage, TEXA, ZERO_A, ZERO_A, r.a);
    g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
    break;
  case 2:
    g.SetTevAlphaIn(st.stage, TEXA, ZERO_A, ZERO_A, r.a);
    g.SetTevAlphaOp(st.stage, 1, 0, 0, true, 0);
    break;
  case 0:
    g.SetTevAlphaIn(st.stage, ZERO_A, TEXA, r.a, ZERO_A);
    g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
    break;
  case 4:
    g.SetTevAlphaIn(st.stage, ZERO_A, ZERO_A, ZERO_A, TEXA);
    g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
    break;
  case 5:
    g.SetTevKAlphaSel(st.stage, GX_TEV_KASEL_1);
    g.SetTevAlphaIn(st.stage, ZERO_A, ZERO_A, ZERO_A, KONST_A);
    g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
    break;
  case 3:
    g.SetTevAlphaIn(st.stage, ZERO_A, ZERO_A, ZERO_A, r.a);
    g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
    break;
  default:
    break;
  }
  st.stage++;
  st.coord++;
}

// fn_80076238: a reflection (sphere map by the normal; K0 = the strength; added, or multiplied with flag 0x400000)
void reflection(Dol& g, St& st, Ras& r, uint8_t k, bool mul) noexcept {
  g.SetTevDirect(st.stage);
  g.SetTevSwapMode(st.stage, 0, 0);
  g.SetTevOrder(st.stage, st.coord, st.map, GX_COLOR0A0);
  g.SetTevKColor(0, rgba(k, k, k, k));
  g.SetTevKColorSel(st.stage, GX_TEV_KCSEL_K0);
  g.SetTexCoordGen2(st.coord, GX_TG_MTX3x4, GX_TG_NRM, GX_TEXMTX0, true, GX_PTTEXMTX0);
  if (mul)
    g.SetTevColorIn(st.stage, ZERO_C, TEXC, r.c, ZERO_C);
  else
    g.SetTevColorIn(st.stage, ZERO_C, TEXC, KONST_C, r.c);
  g.SetTevColorOp(st.stage, 0, 0, 0, true, 0);
  g.SetTevAlphaIn(st.stage, ZERO_A, ZERO_A, ZERO_A, r.a);
  g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
  st.stage++;
  st.coord++;
}
// fn_800764A0: the raster-modulated reflection (two stages: tex x K0 into REG1, then + REG1 x the raster colour)
void reflection_raster(Dol& g, St& st, Ras& r, uint8_t k) noexcept {
  g.SetTevDirect(st.stage);
  g.SetTevSwapMode(st.stage, 0, 0);
  g.SetTevOrder(st.stage, st.coord, st.map, GX_COLOR0A0);
  g.SetTevKColor(0, rgba(k, k, k, k));
  g.SetTevKColorSel(st.stage, GX_TEV_KCSEL_K0);
  g.SetTexCoordGen2(st.coord, GX_TG_MTX3x4, GX_TG_NRM, GX_TEXMTX0, true, GX_PTTEXMTX0);
  g.SetTevColorIn(st.stage, ZERO_C, TEXC, KONST_C, ZERO_C);
  g.SetTevColorOp(st.stage, 0, 0, 0, true, 2);
  g.SetTevAlphaIn(st.stage, ZERO_A, ZERO_A, ZERO_A, r.a);
  g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 2);
  st.stage++;
  st.coord++;
  g.SetTevDirect(st.stage);
  g.SetTevSwapMode(st.stage, 0, 0);
  g.SetTevOrder(st.stage, 0xFF, 0xFF, 0xFF);
  g.SetTevColorIn(st.stage, ZERO_C, GX_CC_C1, GX_CC_RASC, r.c);
  g.SetTevColorOp(st.stage, 0, 0, 0, true, 0);
  g.SetTevAlphaIn(st.stage, ZERO_A, ZERO_A, ZERO_A, GX_CA_A1);
  g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
  st.stage++;
}
// fn_8007698C: world specular (two stages: the ramp (map 0) by the normal x K1 into REG2, then + tex(normal) x C2)
void specular(Dol& g, St& st, Ras& r, const material::Records& rec, const Values& v) noexcept {
  g.SetTevKColor(1, live_colour(Src::SpecK1, rec, v)), st.live->konst[1] = Src::SpecK1;
  g.LoadTexObj(kRampTexObj, 0);
  const uint32_t s = st.stage;
  g.SetTevDirect(s);
  g.SetTevSwapMode(s, 0, 0);
  g.SetTevKColorSel(s, GX_TEV_KCSEL_K1);
  g.SetTexCoordGen2(st.coord, GX_TG_MTX3x4, GX_TG_NRM, GX_TEXMTX0, true, GX_PTTEXMTX2);
  g.SetTevOrder(s, st.coord, 0, GX_COLOR0A0);
  g.SetTevColorIn(s, ZERO_C, TEXC, KONST_C, ZERO_C);
  g.SetTevColorOp(s, 0, 0, 0, true, 3);
  g.SetTevAlphaIn(s, ZERO_A, ZERO_A, ZERO_A, r.a);
  g.SetTevAlphaOp(s, 0, 0, 0, true, 3);
  g.SetTevDirect(s + 1);
  g.SetTevSwapMode(s + 1, 0, 0);
  g.SetTevKColorSel(s + 1, GX_TEV_KCSEL_K1);
  g.SetTexCoordGen2(st.coord + 1, GX_TG_MTX3x4, GX_TG_NRM, GX_TEXMTX0, true, GX_PTTEXMTX1);
  g.SetTevOrder(s + 1, st.coord + 1, st.map, GX_COLOR0A0);
  g.SetTevColorIn(s + 1, ZERO_C, TEXC, GX_CC_C2, r.c);
  g.SetTevColorOp(s + 1, 0, 0, 0, true, 0);
  g.SetTevAlphaIn(s + 1, ZERO_A, ZERO_A, ZERO_A, r.a);
  g.SetTevAlphaOp(s + 1, 0, 0, 0, true, 0);
  st.stage += 2;
  st.coord += 2;
}

// fn_80076CD4: the layers loop; returns the layers set up
uint32_t layers(Dol& g, const material::Records& rec, const std::array<uint16_t, 3>& index, const Values& v, St& st, Ras& r) noexcept {
  uint32_t left = rec.layerCount, slot = 0, set = 0, src = GX_TG_TEX0;
  uint16_t cached[3] = {v.layerLoaded[0], v.layerLoaded[1], v.layerLoaded[2]};
  while (left > 0) {
    if (slot >= 3)
      break;  // (the records hold three; past them the game reads the mesh header's next fields: refused by the caller)
    const auto& L = rec.layer[slot];
    const uint32_t fl = L.flags, kind = fl & 0x50A003u;
    bool go = true;
    if (cached[slot] != index[slot] || (fl & 0x10000u) != 0) {
      if (L.texObj != 0) {
        cached[slot] = index[slot];
      } else {
        go = false;  // (no texture object: the layer is skipped, and the loop reads the same layer again)
      }
    }
    if (go) {
      if (L.texObj != 0)  // (the texture word: the map holds this layer's texture, loaded now or by a mesh before with the same layer)
        g.LoadTexObj(L.texObj, st.map);
      r.colorOp = L.combine & 0xFu;
      r.alphaOp = (L.combine >> 4) & 0xFu;
      if (kind == 0) {
        uint32_t mtx = GX_IDENTITY;
        if ((fl & 0x20000u) != 0) {
          const uint32_t e = (L.combine >> 8) & 3u;
          mtx = e != 0 ? e * 3u + 0x30u : 0x24u;  // (TEXMTX7..9 by the scroll entry, TEXMTX2 for entry 0)
        }
        g.SetTexCoordGen2(st.coord, GX_TG_MTX2x4, src, mtx, false, GX_PTIDENTITY);
        plain(g, st, r);
      } else if ((fl & 0x2000u) != 0) {  // an alpha mask: alpha x the texture's channel by swap table 2 (or table 1)
        g.SetTevDirect(st.stage);
        switch (fl & 0xC0000u) {
        case 0x40000u:
          g.SetTevSwapModeTable(2, 0, 1, 2, 1);
          g.SetTevSwapMode(st.stage, 0, 2);
          break;
        case 0x80000u:
          g.SetTevSwapModeTable(2, 0, 1, 2, 2);
          g.SetTevSwapMode(st.stage, 0, 2);
          break;
        case 0xC0000u:
          g.SetTevSwapModeTable(2, 0, 1, 2, 3);
          g.SetTevSwapMode(st.stage, 0, 2);
          break;
        default:
          g.SetTevSwapMode(st.stage, 0, 1);
          break;
        }
        g.SetTexCoordGen2(st.coord, GX_TG_MTX2x4, src, (fl & 0x20000u) != 0 ? 0x24u : GX_IDENTITY, false, GX_PTIDENTITY);
        g.SetTevOrder(st.stage, st.coord, st.map, GX_COLOR0A0);
        g.SetTevColorIn(st.stage, ZERO_C, ZERO_C, ZERO_C, r.c);
        g.SetTevColorOp(st.stage, 0, 0, 0, true, 0);
        g.SetTevAlphaIn(st.stage, ZERO_A, TEXA, r.a, ZERO_A);
        g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
        st.stage++;
        st.coord++;
      } else if ((fl & 2u) != 0) {  // bump (emboss): + tex unclamped, then - tex at the coordinate shifted toward light 0
        const uint32_t embossFrom = st.coord + GX_TG_TEXCOORD0;
        g.SetVtxAttrFmt(GX_VA_NBT, GX_NRM_NBT, GX_F32, 0);
        g.SetTevDirect(st.stage);
        g.SetTexCoordGen2(st.coord, GX_TG_MTX2x4, src, GX_IDENTITY, false, GX_PTIDENTITY);
        g.SetTevOrder(st.stage, st.coord, st.map, GX_COLOR0A0);
        g.SetTevSwapMode(st.stage, 0, 0);
        g.SetTevColorIn(st.stage, TEXC, ZERO_C, ZERO_C, r.c);
        g.SetTevColorOp(st.stage, 0, 0, 0, false, 0);
        g.SetTevAlphaIn(st.stage, ZERO_A, ZERO_A, ZERO_A, r.a);
        g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
        st.stage++;
        st.coord++;
        g.SetTevDirect(st.stage);
        g.SetTexCoordGen2(st.coord, GX_TG_BUMP0, embossFrom, GX_IDENTITY, false, GX_PTIDENTITY);
        g.SetTevOrder(st.stage, st.coord, st.map, GX_COLOR_NULL);
        g.SetTevSwapMode(st.stage, 0, 0);
        g.SetTevColorIn(st.stage, TEXC, ZERO_C, ZERO_C, GX_CC_CPREV);
        g.SetTevColorOp(st.stage, 1, 0, 0, true, 0);
        g.SetTevAlphaIn(st.stage, ZERO_A, ZERO_A, ZERO_A, GX_CA_APREV);
        g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
        st.stage++;
        st.coord++;
      } else if ((fl & 1u) != 0) {
        const uint8_t k = (fl & 0x100000u) != 0 ? L.reflK : 0x80;
        if (v.reflRaster != 0)
          reflection_raster(g, st, r, k);
        else
          reflection(g, st, r, k, (fl & 0x400000u) != 0);
      } else {
        specular(g, st, r, rec, v);
      }
      r.c = GX_CC_CPREV, r.a = GX_CA_APREV;
      ++slot, ++set, ++src, ++st.map;
    }
    --left;
  }
  return set;
}

// fn_80077240: the no-texture stage (the raster's colour as it is); its full write (the cache's skip keeps the same state)
void simple(Dol& g, St& st, const Ras& r) noexcept {
  g.SetTevOrder(st.stage, 0xFF, 0xFF, GX_COLOR0A0);
  g.SetTevColorIn(st.stage, ZERO_C, ZERO_C, ZERO_C, r.c);
  g.SetTevColorOp(st.stage, 0, 0, 0, true, 0);
  g.SetTevAlphaIn(st.stage, ZERO_A, ZERO_A, ZERO_A, r.a);
  g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
  st.stage++;
}

// fn_80074D88: the indirect distortion (render flag 0x200, lbl_801A6D54 on)
void indirect(Dol& g, const material::Records& rec, const Values& v, St& st) noexcept {
  if (v.indOn == 0)
    return;
  (void)rec;
  g.LoadTexObj(kIndTexObj, st.map);
  g.SetIndTexOrder(st.ind, st.coord, st.map);
  g.SetTexCoordGen2(st.coord, GX_TG_MTX3x4, GX_TG_NRM, GX_TEXMTX5, false, GX_PTTEXMTX3);
  g.SetTevIndirect(st.stage, st.ind, GX_ITF_8, GX_ITB_STU, GX_ITM_0, GX_ITW_OFF, GX_ITW_OFF, false, false, GX_ITBA_OFF);
  st.ind++, st.coord++, st.map++;
  g.LoadTexObj(kIndColourTexObj, st.map);
  g.SetTexCoordGen2(st.coord, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX0, false, GX_PTTEXMTX4);
  g.SetTevKColor(1, live_colour(Src::IndK1, rec, v)), st.live->konst[1] = Src::IndK1;
  g.SetTevKColorSel(st.stage, GX_TEV_KCSEL_K1);
  g.SetTevSwapMode(st.stage, 0, 0);
  g.SetTevOrder(st.stage, st.coord, st.map, GX_COLOR0A0);
  g.SetTevColorIn(st.stage, GX_CC_CPREV, TEXC, KONST_C, ZERO_C);
  g.SetTevColorOp(st.stage, 0, 0, 0, true, 0);
  g.SetTevAlphaIn(st.stage, GX_CA_APREV, KONST_A, KONST_A, ZERO_A);
  g.SetTevAlphaOp(st.stage, 0, 0, 0, true, 0);
  st.stage++, st.coord++, st.map++;
}

// THE MATERIAL HOOKS (lbl_801A6D40, called by fn_80075908 after the layers with its counters; render1-a1b, item 3), ported line
// by line. fn_1_8E3A4 (car.c, kHookColour): when lbl_1_bss_6D824's car value names this mesh's code (+0x15) it copies the colour
// into the mesh header's +4 and +8 for the NEXT read (fn_80075080 has read them already): no GX call, nothing for this draw.
// fn_1_D523C (mdlload.c, kHookHaze): one stage; returns true when it is ported (the caller counts it)
bool hook_haze(Dol& g, St& st, const Values& v, Out& out) noexcept {
  if (v.hookSel == -1)
    return false;
  const uint8_t mode = v.meshCode;
  if (mode == 2)  // (render1-vk82: its memory of the words it saw last is a skipped write's cache: not modelled, the stage is set)
    return false;
  const uint32_t nC = st.stage, n10_1 = st.coord + 1, n18 = st.map, n18_1 = st.map + 1, n14_3 = st.texmtx + 3, n1C = st.ind;
  // fn_80072EDC(nC, 1): the DECAL inputs (the stage's ops stay what the hardware holds)
  if (nC == 0) {
    g.SetTevColorIn(nC, GX_CC_RASC, TEXC, GX_CC_TEXA, ZERO_C);
    g.SetTevAlphaIn(nC, ZERO_A, ZERO_A, ZERO_A, GX_CA_RASA);
  } else {
    g.SetTevColorIn(nC, GX_CC_CPREV, TEXC, GX_CC_TEXA, ZERO_C);
    g.SetTevAlphaIn(nC, ZERO_A, ZERO_A, ZERO_A, GX_CA_APREV);
  }
  g.SetTevOrder(nC, n10_1, n18_1, GX_COLOR0A0);
  g.SetTexCoordGen2(n10_1, GX_TG_MTX2x4, GX_TG_TEX0, n14_3, false, GX_PTIDENTITY);
  g.LoadTexObj(v.hookTex, n18_1);
  if (n14_3 >= GX_TEXMTX0 && n14_3 <= GX_TEXMTX9 && (n14_3 - GX_TEXMTX0) % 3u == 0)
    out.hookTexMtx[(n14_3 - GX_TEXMTX0) / 3u] = 1;  // (GXLoadTexMtxImm(n14_3): the block's matrix 0)
  out.hookInd[0] = 1;                              // (fn_80073E8C's indirect matrix 0, scale 10: the block's 0)
  g.SetTevSwapMode(nC, 0, 0);
  // (GXLoadTexMtxImm(n14_3): a block value; fn_80073E8C's indirect matrix 0 = 16 x its constant, scale 10: a block value)
  g.SetIndTexOrder(n1C, n10_1, n18);
  g.LoadTexObj(v.hookFrame, n18);
  g.SetTevIndirect(nC, n1C, GX_ITF_4, GX_ITB_NONE, GX_ITM_0, GX_ITW_16, GX_ITW_16, false, true, GX_ITBA_OFF);
  g.SetIndTexCoordScale(n1C, GX_ITS_16, GX_ITS_16);
  st.ind = n1C + 1, st.stage = nC + 1, st.coord = st.coord + 2, st.map = st.map + 2, st.texmtx = st.texmtx + 6;
  return true;
}

// THE MESH HOOK fn_1_56724 (kHookFlat: objput.c, it returns 1: the mesh is drawn with the state in force, no GMA material). Its one
// installer is the silhouettes' pass (shadowmap fn_1_5672C, CarShadowPreRend: fn_80077BAC(fn_1_56724) around the machine's draw into
// the 128 x 128 target), whose set-up is ported here as it is written there: shadow_set_chan (1 channel, no texgen, 1 stage, no
// indirect stage, the material colour 0, 255, 0, 255), fn_800747D0(4, 0, 0, 0, 1, 2, 1) the channel unlit from the registers,
// fn_80073C6C(0) / fn_800734A8(0, 255, 255, 4) / fn_80072EDC(0, 4) one direct PASSCLR stage of the channel, fn_800728A8(1, 1, 0, 0)
// ONE / ZERO. (Fog: the pass sets none; the mask is drawn with none)
void hook_flat(Dol& g) noexcept {
  g.SetChanMatColor(GX_COLOR0A0, rgba(0, 255, 0, 255));
  g.SetChanCtrl(GX_COLOR0A0, false, GX_SRC_REG, GX_SRC_REG, 1, GX_DF_CLAMP, GX_AF_SPEC);
  g.SetTevDirect(0);
  g.SetTevOrder(0, 0xFF, 0xFF, GX_COLOR0A0);
  g.SetTevColorIn(0, ZERO_C, ZERO_C, ZERO_C, GX_CC_RASC);
  g.SetTevAlphaIn(0, ZERO_A, ZERO_A, ZERO_A, GX_CA_RASA);
  g.SetTevColorOp(0, 0, 0, 0, true, 0);
  g.SetTevAlphaOp(0, 0, 0, 0, true, 0);
  g.SetFogType(GX_FOG_NONE);
  g.SetNumChans(1);
  g.SetNumTevStages(1);
  g.SetNumTexGens(0);
  g.SetNumIndStages(0);
  g.Blend(GX_BL_ONE, GX_BL_ZERO);
}

// fn_1_FBFE4 (main.rel bg_cas.c:1068, kHookCas; Big Blue), ported line by line: for the first active entry whose id is the mesh
// header's +0x15, it rewrites the LAST up to three layer stages k = count - j - 1 (j = 0..2): a flagged stage becomes direct with
// PASSCLR inputs (fn_80073C6C, fn_80072EDC(k, 4), fn_800734A8 null order); an active upper layer adds a palette map read through
// an indirect stage on stage k (GXLoadTexMtxImm: a value; texgen fn_800745A4; fn_80073778 the palette's texture; fn_800738E0
// ind order; fn_80073D60 the indirect stage; fn_800739E0 its scale; fn_80073A58 its matrix: a value), else stage k direct; an
// active lower layer orders stage k from a palette map. The counters (CasAlloc: x = coord, tex = texmtx, y = map, z = ind stage,
// w = ind matrix, the set-up's a[7] = 1) advance past what it used; the stage count does not move
bool hook_cas(Dol& g, St& st, const Values& v, Out& out) noexcept {
  const uint8_t* E = v.cas;
  const uint32_t baseCount = st.stage, bx = st.coord, btex = st.texmtx, by = st.map, bz = st.ind, bw = 1;
  uint32_t cx = bx, ctex = btex, cy = by, cz = bz;
  auto palette = [&](uint32_t pal) noexcept { return pal < 14 ? b32_of(E + 240 + 4 * pal) : 0u; };
  for (uint32_t i = 0; i < 5; ++i) {
    const uint8_t* e = E + 48 * i;
    if (e[0] == 0 || e[1] != v.meshCode)
      continue;
    for (int32_t j = 0; j < 3; ++j) {
      const int32_t k = static_cast<int32_t>(baseCount) - j - 1;
      if (k < 0)
        continue;
      const uint32_t s = static_cast<uint32_t>(k);
      if ((e[2] >> j & 1u) != 0) {
        g.SetTevDirect(s);  // fn_80073C6C
        // fn_80072EDC(k, 4): PASSCLR (the stage's colour / alpha from the previous stage, or the raster's at stage 0)
        g.SetTevColorIn(s, ZERO_C, ZERO_C, ZERO_C, s == 0 ? GX_CC_RASC : GX_CC_CPREV);
        g.SetTevAlphaIn(s, ZERO_A, ZERO_A, ZERO_A, s == 0 ? GX_CA_RASA : GX_CA_APREV);
        g.SetTevColorOp(s, 0, 0, 0, true, 0);
        g.SetTevAlphaOp(s, 0, 0, 0, true, 0);
        g.SetTevOrder(s, 0xFF, 0xFF, 0xFF);  // fn_800734A8(k, 0xff, 0xff, 0xff)
      }
      const uint8_t* up = e + 8 + 6 * j;
      if (up[0] != 0) {
        const auto off = [&](uint32_t n) noexcept { return static_cast<int32_t>(static_cast<int8_t>(up[2 + n])); };
        const uint32_t x = static_cast<uint32_t>(static_cast<int32_t>(bx) + off(0)), y = static_cast<uint32_t>(static_cast<int32_t>(by) + off(1));
        const uint32_t z = static_cast<uint32_t>(static_cast<int32_t>(bz) + off(2)), w = static_cast<uint32_t>(static_cast<int32_t>(bw) + off(3));
        const uint32_t tex = up[1];
        cx = std::max(cx, x + 1), ctex = std::max(ctex, tex + 3), cy = std::max(cy, y + 1), cz = std::max(cz, z + 1);
        // (GXLoadTexMtxImm(layer->mtx, tex, 2x4): a value, the shadow's)
        g.SetTexCoordGen2(x, GX_TG_MTX2x4, GX_TG_TEX0, tex, false, GX_PTIDENTITY);  // fn_800745A4(x, 1, 4, tex, 0, 0x7d)
        if (tex >= GX_TEXMTX0 && tex <= GX_TEXMTX9 && (tex - GX_TEXMTX0) % 3u == 0)
          out.hookTexMtx[(tex - GX_TEXMTX0) / 3u] = static_cast<uint8_t>(1 + 6 * i + static_cast<uint32_t>(j));
        if (w >= 1 && w <= 3)
          out.hookInd[w - 1] = static_cast<uint8_t>(1 + 3 * i + static_cast<uint32_t>(j));
        g.LoadTexObj(palette(e[4 + j]), y);                                          // fn_80073778
        g.SetIndTexOrder(z, x, y);                                                   // fn_800738E0
        g.SetTevIndirect(s, z, GX_ITF_8, GX_ITB_NONE, w, GX_ITW_OFF, GX_ITW_OFF, false, false, GX_ITBA_OFF);  // fn_80073D60(k, z, 0, 0, w)
        g.SetIndTexCoordScale(z, GX_ITS_1, GX_ITS_1);                                // fn_800739E0(z, 0, 0)
        // (fn_80073A58(w, {sx, 0, 0; 0, sy, 0}, 0): the indirect matrix, a value, the shadow's)
      } else {
        g.SetTevDirect(s);  // fn_80073C6C
      }
      const uint8_t* lo = e + 8 + 6 * (3 + j);
      if (lo[0] != 0) {
        const uint32_t x2 = static_cast<uint32_t>(static_cast<int32_t>(bx) + static_cast<int8_t>(lo[2]));
        const uint32_t y2 = static_cast<uint32_t>(static_cast<int32_t>(by) + static_cast<int8_t>(lo[3]));
        const uint32_t tex2 = lo[1];
        cx = std::max(cx, x2 + 1), ctex = std::max(ctex, tex2 + 3), cy = std::max(cy, y2 + 1);
        g.LoadTexObj(palette(e[4 + j]), y2);                                           // fn_80073778
        // (GXLoadTexMtxImm(layer->mtx, tex2, 2x4): a value)
        g.SetTexCoordGen2(x2, GX_TG_MTX2x4, GX_TG_TEX0, tex2, false, GX_PTIDENTITY);  // fn_800745A4(x2, 1, 4, tex2, 0, 0x7d)
        if (tex2 >= GX_TEXMTX0 && tex2 <= GX_TEXMTX9 && (tex2 - GX_TEXMTX0) % 3u == 0)
          out.hookTexMtx[(tex2 - GX_TEXMTX0) / 3u] = static_cast<uint8_t>(1 + 6 * i + 3 + static_cast<uint32_t>(j));
        g.SetTevOrder(s, x2, y2, GX_COLOR0A0);                                         // fn_800734A8(k, x2, y2, 4)
      }
    }
    st.coord = cx, st.texmtx = ctex, st.map = cy, st.ind = cz;  // state->alloc = cur (w: the set-up's a[7], not kept by St)
    return true;
  }
  return false;
}

// fn_80072EDC(s, 1): the DECAL inputs (the stage's ops stay what the hardware holds)
void decal_in(Dol& g, uint32_t s) noexcept {
  g.SetTevColorIn(s, s == 0 ? GX_CC_RASC : GX_CC_CPREV, TEXC, GX_CC_TEXA, ZERO_C);
  g.SetTevAlphaIn(s, ZERO_A, ZERO_A, ZERO_A, s == 0 ? GX_CA_RASA : GX_CA_APREV);
}
// fn_1_E87FC (phys.c, kHookSand; Sand Ocean), ported line by line: one DECAL stage of lbl_1_bss_7AEB8 +0x274's map through a
// texgen from the position by the light frustum's matrix (the block's matrix 0, loaded at the texture matrix counter); every
// counter + 1 (the texture matrix's too, as written)
void hook_sand(Dol& g, St& st, Out& out) noexcept {
  const uint32_t s = st.stage, c = st.coord, m = st.map, t = st.texmtx;
  g.SetTevOrder(s, c, m, GX_COLOR0A0);                                      // fn_800734A8(unk_C, unk_10, unk_18, 4)
  decal_in(g, s);                                                           // fn_80072EDC(unk_C, 1)
  g.SetTexCoordGen2(c, GX_TG_MTX3x4, GX_TG_POS, t, false, GX_PTIDENTITY);  // fn_800745A4(unk_10, 0, 0, unk_14, 0, 0x7d)
  g.LoadTexObj(kHookTex0, m);                                               // fn_80073778(lbl_1_bss_7AEB8 + 0x274, unk_18)
  if (t >= GX_TEXMTX0 && t <= GX_TEXMTX9 && (t - GX_TEXMTX0) % 3u == 0)
    out.hookTexMtx[(t - GX_TEXMTX0) / 3u] = 1;
  st.stage++, st.coord++, st.map++, st.texmtx++;
}
// fn_1_103B00 (bg_common.c, kHookWarp), ported line by line: its map (the block's texture 0) read by an indirect stage on TEV stage
// 0 through the indirect matrix the set-up's counter names (a[7] = 1: GX_ITM_0) from an identity texgen; the matrix is the block's
// (the warp at rest: 0, scale 2^1; its random pull is the effect's and is not made here); the map counter does not move
void hook_warp(Dol& g, St& st, Out& out) noexcept {
  const uint32_t w = 1;  // (BgTexState unk_1C: the set-up's a[7])
  g.LoadTexObj(kHookTex0, st.map);                                                      // fn_80073778(.., unk_C)
  out.hookInd[w - 1] = 1;                                                               // fn_80073A58(unk_1C, mtx, 1)
  g.SetTexCoordGen2(st.coord, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, false, GX_PTIDENTITY);  // fn_800745A4(unk_4, 1, 4, 0x3c, 0, 0x7d)
  g.SetIndTexOrder(st.ind, st.coord, st.map);                                           // fn_800738E0(unk_10, unk_4, unk_C)
  g.SetIndTexCoordScale(st.ind, GX_ITS_1, GX_ITS_1);                                    // fn_800739E0(unk_10, 0, 0)
  g.SetTevIndirect(0, st.ind, GX_ITF_5, GX_ITB_NONE, w, GX_ITW_OFF, GX_ITW_OFF, false, false, GX_ITBA_OFF);  // fn_80073D60(0, unk_10, 1, 0, unk_1C)
  st.ind++, st.coord++;
}
// THE MESH HOOK fn_1_FCF50 (kHookEmblem: bg_cas.c, "fn_1_FCA10(); return 1": the mesh drawn with fn_1_FCA10's material), ported line
// by line: K0 white; stages 0-3 K0 / K0_A; maps 0-3 the block's textures 0-3 (lbl_1_bss_85224, *lbl_1_data_3EFA8, +0x20,
// lbl_1_bss_85204); TEXMTX0 / 1 / 2 and PTTEXMTX2 the block's matrices 0-3; four texgens, four stages, no indirect stage. The
// channel and the depth are its caller's state in force. THE BLEND (render1-vk92): the hook sets none and fn_1_FDD7C neither, so the
// console blends with what the draw before left (in a walk: SA/ISA after an ordinary mesh, ONE/ONE after an additive one): a stale
// blend word, a quirk not reproduced (10.H); the emblem is drawn as every model's blend is set, SA/ISA (fn_800756B0's default)
void hook_emblem(Dol& g, Out& out) noexcept {
  g.SetTevKColor(0, 0xFFFFFFFFu);  // fn_800736C0(0, white)
  for (uint32_t j = 0; j < 4; ++j)
    g.SetTevKColorSel(j, GX_TEV_KCSEL_K0), g.SetTevKAlphaSel(j, GX_TEV_KASEL_K0_A);
  for (uint32_t k = 0; k < 4; ++k)
    g.LoadTexObj(kHookTex0 + k, k);
  out.hookTexMtx[0] = 1, out.hookTexMtx[1] = 2, out.hookTexMtx[2] = 3, out.hookPost[2] = 4;
  g.SetNumTexGens(4);
  g.SetTexCoordGen2(0, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX0, false, GX_PTIDENTITY);
  g.SetTexCoordGen2(1, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX1, false, GX_PTIDENTITY);
  g.SetTexCoordGen2(2, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX1, false, GX_PTIDENTITY);
  g.SetNumTevStages(4);
  g.SetNumIndStages(0);
  const auto stage = [&g](uint32_t s, uint32_t chan, std::array<uint32_t, 4> c, std::array<uint32_t, 4> a, std::array<uint32_t, 5> co,
                          std::array<uint32_t, 5> ao) {
    g.SetTevDirect(s);                                                                    // fn_80073C6C
    g.SetTevSwapMode(s, 0, 0);                                                            // fn_80072AB0(s, 0, 0)
    g.SetTevOrder(s, s, s, chan);                                                         // fn_800734A8
    g.SetTevColorIn(s, c[0], c[1], c[2], c[3]);                                           // fn_80072C24
    g.SetTevColorOp(s, co[0], co[1], co[2], co[3] != 0, co[4]);                           // fn_80072D64
    g.SetTevAlphaIn(s, a[0], a[1], a[2], a[3]);                                           // fn_80072CC4
    g.SetTevAlphaOp(s, ao[0], ao[1], ao[2], ao[3] != 0, ao[4]);                           // fn_80072E20
  };
  stage(0, 0xFF, {15, 15, 15, 15}, {7, 7, 7, 4}, {0, 0, 0, 1, 0}, {0, 0, 0, 1, 0});
  stage(1, 0xFF, {15, 15, 15, 15}, {4, 0, 6, 7}, {0, 0, 0, 1, 0}, {14, 0, 0, 0, 0});
  stage(2, GX_COLOR0A0, {15, 15, 15, 8}, {7, 0, 4, 7}, {0, 0, 0, 1, 0}, {0, 0, 1, 1, 0});
  g.SetTexCoordGen2(3, GX_TG_MTX3x4, GX_TG_NRM, GX_TEXMTX2, true, GX_PTTEXMTX2);         // fn_800745A4(3, 0, 1, 36, 1, 70)
  stage(3, GX_COLOR0A0, {15, 15, 15, 0}, {7, 4, 0, 7}, {0, 0, 0, 1, 0}, {0, 0, 0, 1, 0});
  g.SetNumChans(1);
  g.Blend(GX_BL_SRCALPHA, GX_BL_INVSRCALPHA);
}

// fn_80077654 / fn_80077714: the post stages
void k2_stage(Dol& g, uint32_t s) noexcept {
  g.SetTevKColorSel(s, GX_TEV_KCSEL_K2);
  g.SetTevKAlphaSel(s, GX_TEV_KASEL_K2_A);
  g.SetTevDirect(s);
  g.SetTevOrder(s, 0xFF, 0xFF, 0xFF);
  g.SetTevColorIn(s, ZERO_C, GX_CC_CPREV, KONST_C, ZERO_C);
  g.SetTevColorOp(s, 0, 0, 0, true, 0);
  g.SetTevAlphaIn(s, ZERO_A, GX_CA_APREV, KONST_A, ZERO_A);
  g.SetTevAlphaOp(s, 0, 0, 0, true, 0);
}
void k3_stage(Dol& g, uint32_t s) noexcept {
  g.SetTevKColorSel(s, GX_TEV_KCSEL_K3);
  g.SetTevKAlphaSel(s, GX_TEV_KASEL_K3_A);
  g.SetTevDirect(s);
  g.SetTevOrder(s, 0xFF, 0xFF, 0xFF);
  g.SetTevColorIn(s, GX_CC_CPREV, ZERO_C, ZERO_C, KONST_C);
  g.SetTevColorOp(s, 0, 0, 0, true, 0);
  g.SetTevAlphaIn(s, GX_CA_APREV, ZERO_A, ZERO_A, KONST_A);
  g.SetTevAlphaOp(s, 0, 0, 0, true, 0);
}
}  // namespace

uint32_t live_colour(Src s, const material::Records& rec, const Values& v) noexcept {
  const uint32_t fl = rec.renderFlags;
  const float sa = v.scene[3];
  switch (s) {
  case Src::LitAmb: {  // fn_80075080: the mesh's ambient (white without flag 8) x the scene colour, the scene alpha
    const bool mesh = (fl & 8u) != 0;
    const float ar = mesh ? static_cast<float>(rec.ambColor >> 24 & 0xFFu) : 255.f;
    const float ag = mesh ? static_cast<float>(rec.ambColor >> 16 & 0xFFu) : 255.f;
    const float ab = mesh ? static_cast<float>(rec.ambColor >> 8 & 0xFFu) : 255.f;
    return rgba(fbyte(ar * v.scene[0]), fbyte(ag * v.scene[1]), fbyte(ab * v.scene[2]), fbyte(255.f * sa));
  }
  case Src::LitMat:    // fn_80075080: the mesh's material colour (white without flags 0x88), its alpha x the scene alpha
  case Src::UnlitReg: {  // fn_80077488: the same into TEVREG0
    const uint32_t m = (fl & 0x88u) != 0 ? rec.matColor : 0xFFFFFFFFu;
    return rgba(m >> 24 & 0xFFu, m >> 16 & 0xFFu, m >> 8 & 0xFFu, fbyte(sa * static_cast<float>(rec.alpha)));
  }
  case Src::SpecK1: {  // fn_8007698C (K1 once a model): the model's first mesh's specular colour, white when black, x the highlight scale
    uint8_t c[4];
    std::memcpy(c, v.modelSpec, 4);
    if (c[0] == 0 && c[1] == 0 && c[2] == 0)
      c[0] = c[1] = c[2] = 255;
    return rgba(fbyte(c[0] * v.specScale[0]), fbyte(c[1] * v.specScale[1]), fbyte(c[2] * v.specScale[2]), c[3]);
  }
  case Src::IndK1: return v.indK;  // fn_80074D88
  case Src::K2: return v.k2;       // fn_800756B0's per-model part
  case Src::K3: return v.k3;
  default: return 0;
  }
}

bool program_from_gma(const material::Records& rec, const std::array<uint16_t, 3>& layerIndex, const Values& v, Out& out,
                      const char** why, gx::ShaderConfig* cfg) noexcept {
  out = Out{};
  if (rec.layerCount > 3) {
    if (why != nullptr)
      *why = "a layer count past 3";
    return false;
  }
  Dol g;
  const uint32_t fl = rec.renderFlags;
  // the state the renderer's own set-up leaves for every model (fn_80075240): swap table 1 = R, G, B, R (the alpha mask's
  // default branch reads the red channel through it). (The compare found it: a screen effect or a movie may set it otherwise)
  // (render1-a3c, G5: Classic (--original-game) draws with table 1 not R, G, B, R, step1.md CHECK 5; render1-vk82: the hardware's
  // tables at the draw are not read)
  g.SetTevSwapModeTable(1, 0, 1, 2, 0);
  // fn_800789D8: the vertex descriptor (fn_8007245C: bit = GXAttr, direct), the format the lists use (fn_80070100's tables:
  // format 0 float, format 1 the 16-bit models'), the cull of each list (fn_80078D60)
  g.SetVtxDescBits(rec.vtxAttrs);
  {
    const bool s16 = (rec.modelAttrs & 1u) != 0;
    g.SetVtxAttrFmt(GX_VA_POS, GX_POS_XYZ, s16 ? GX_S16 : GX_F32, s16 ? 13 : 0);
    g.SetVtxAttrFmt(GX_VA_NRM, GX_NRM_XYZ, s16 ? GX_S16 : GX_F32, s16 ? 14 : 0);
    g.SetVtxAttrFmt(GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    for (uint32_t t = 0; t < 8; ++t)
      g.SetVtxAttrFmt(GX_VA_TEX0 + t, GX_TEX_ST, s16 && t < 3 ? GX_S16 : GX_F32, s16 && t < 3 ? 13 : 0);
  }
  {
    const uint32_t base = v.cullBase ^ 2u;
    out.cullList[0] = static_cast<uint8_t>((fl & 2u) != 0 ? 0u : base);
    out.cullList[1] = static_cast<uint8_t>((fl & 2u) != 0 ? 0u : v.cullBase ^ 1u);
  }
  if (v.batch == 0 && v.meshHook == kHookFlat) {  // (render1-vk89) THE SILHOUETTES: their mesh hook's material is its caller's
    hook_flat(g);
    g.finish(out, cfg);
    return true;
  }
  if (v.batch == 0 && v.meshHook == kHookEmblem) {  // (render1-vk90) THE EMBLEMS: fn_1_FCA10's material
    hook_emblem(g, out);
    g.finish(out, cfg);
    return true;
  }
  if (v.meshHook != 0 || v.batch != 0) {
    out.notInterpreted = true;
    return true;
  }
  // fn_800756B0's per-model part: the post stages' colours
  if (v.k2On != 0)
    g.SetTevKColor(2, live_colour(Src::K2, rec, v)), out.live.konst[2] = Src::K2;
  if (v.k3On != 0)
    g.SetTevKColor(3, live_colour(Src::K3, rec, v)), out.live.konst[3] = Src::K3;

  // ---- fn_80075908 ----
  St st;
  st.live = &out.live;
  Ras r;
  if ((fl & 1u) == 0) {  // fn_80075080: the lit channel's colours
    g.SetChanAmbColor(GX_COLOR0A0, live_colour(Src::LitAmb, rec, v)), out.live.chanAmb[0] = Src::LitAmb;
    g.SetChanMatColor(GX_COLOR0A0, live_colour(Src::LitMat, rec, v)), out.live.chanMat[0] = Src::LitMat;
  }
  // fn_80072168: the fog on (its saved type) or off (render flag 4), when the fog unit is on. (render1-a1c, MEASURED c11 / c12-lc: its
  // cache +0x24 skips a write of the type it holds, and fn_80071ED4 (the fog's set-up: GXSetFog with the type +0xC) keeps the cache's
  // OLD type bits, so the cache can say "off" while the hardware fogs (151 draws of 6 flag-4 meshes, the recorder holding type 4). The
  // game's memory cannot tell which: taking +0xC where the cache skips made 41,399 other draws wrong. The port writes the call, as
  // the game means it; render1-vk82: the shadow of the type last sent is deleted with the mesh packets)
  if (v.fogUnit != 0) {
    const uint32_t want = (fl & 4u) != 0 ? GX_FOG_NONE : v.fogType;
    g.SetFogType(want);
  }
  if ((fl & 1u) != 0) {  // fn_80077488: unlit
    if ((fl & 0x100u) != 0) {
      if (v.scene[3] == 1.f) {
        g.SetChanCtrl(GX_COLOR0A0, false, GX_SRC_VTX, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
      } else {
        g.SetChanCtrl(GX_ALPHA0, false, GX_SRC_REG, GX_SRC_REG, 0, GX_DF_NONE, GX_AF_NONE);
        g.SetChanCtrl(GX_COLOR0, false, GX_SRC_VTX, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
      }
    } else {
      g.SetTevColor(GX_TEVREG0, live_colour(Src::UnlitReg, rec, v)), out.live.tevReg[GX_TEVREG0] = Src::UnlitReg;
      r.c = GX_CC_C0, r.a = GX_CA_A0;
    }
  } else {  // fn_80077384: lit
    if ((fl & 0x100u) != 0) {
      g.SetChanCtrl(GX_ALPHA0, false, GX_SRC_REG, v.scene[3] == 1.f ? GX_SRC_VTX : GX_SRC_REG, 0, GX_DF_NONE, GX_AF_NONE);
      g.SetChanCtrl(GX_COLOR0, true, GX_SRC_REG, GX_SRC_VTX, v.lightMask, GX_DF_CLAMP, v.attnFn);
    } else {
      g.SetChanCtrl(GX_ALPHA0, false, GX_SRC_REG, GX_SRC_REG, 0, GX_DF_NONE, GX_AF_NONE);
      g.SetChanCtrl(GX_COLOR0, true, GX_SRC_REG, GX_SRC_REG, v.lightMask, GX_DF_CLAMP, v.attnFn);
    }
  }
  if ((fl & 0x80u) != 0 || v.forceSimple != 0) {
    simple(g, st, r);
  } else {
    g.SetVtxAttrFmt(GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);  // (fn_8007264C(0, NRM, XYZ, F32, 0): format 0's)
    if ((rec.modelAttrs & 1u) != 0)
      g.SetVtxAttrFmt(GX_VA_NRM, GX_NRM_XYZ, GX_S16, 14);  // (the 16-bit models' lists use format 1: untouched)
    out.layersSet = layers(g, rec, layerIndex, v, st, r);
    if (out.layersSet == 0)
      simple(g, st, r);
  }
  if ((fl & 0x200u) != 0)
    indirect(g, rec, v, st);
  out.hook = v.matHook;
  if (v.matHook == kHookHaze) {
    const uint32_t before = st.stage;
    (void)hook_haze(g, st, v, out);
    out.hookStages = st.stage - before;
  } else if (v.matHook == kHookCas) {
    (void)hook_cas(g, st, v, out);
    out.hookStages = 0;  // (it rewrites the last layers' stages; it adds none)
  } else if (v.matHook == kHookSand) {
    hook_sand(g, st, out);
    out.hookStages = 1;
  } else if (v.matHook == kHookWarp) {
    hook_warp(g, st, out);
    out.hookStages = 0;
  } else if (v.matHook != 0 && v.matHook != kHookColour && v.matHook != kHookPaint) {  // (shopfix-1: the paint hook adds no stage)
    out.hooked = true;  // (not ported: counted and named by the compare)
  }
  // the post stages: the game's, or the neutral ones (plan section 3)
  out.layerStages = st.stage;
  out.gameStages = st.stage + (v.k2On != 0 ? 1u : 0u) + (v.k3On != 0 ? 1u : 0u);
  if (v.k2On == 0)
    g.SetTevKColor(2, 0xFFFFFFFFu), out.neutralTail |= 1;
  k2_stage(g, st.stage++);
  if (v.k3On == 0)
    g.SetTevKColor(3, 0), out.neutralTail |= 2;
  k3_stage(g, st.stage++);
  g.SetNumChans(1);
  g.SetNumTevStages(st.stage);
  g.SetNumTexGens(st.coord);
  g.SetNumIndStages(st.ind);
  {  // fn_80075C78: the blend
    uint32_t src = GX_BL_SRCALPHA, dst = GX_BL_INVSRCALPHA;
    if (v.blendSrcOv == -1) {
      if ((fl & 0x20u) != 0)
        src = rec.blend & 0xFu;
    } else {
      src = static_cast<uint32_t>(v.blendSrcOv);
    }
    if (v.blendDstOv == -1) {
      if ((fl & 0x40u) != 0)
        dst = (rec.blend >> 4) & 0xFu;
    } else {
      dst = static_cast<uint32_t>(v.blendDstOv);
    }
    g.Blend(src, dst);
  }
  g.finish(out, cfg);
  return true;
}
}  // namespace aurora::fzr::gma
