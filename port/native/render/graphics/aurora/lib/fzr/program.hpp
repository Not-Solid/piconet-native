#pragma once
// fzr::prog: A PROGRAM WRITTEN BY GX CALLS (render1 step 1, plan section 3: "the Program is the one material description").
// The core's half of the material interpreter: a writer whose functions are the GX calls a game's material set-up makes
// (GXSetTevOrder, GXSetTevColorIn, GXSetTexCoordGen2, GXSetChanCtrl, ...), each a write into the material's output:
// (a) the uber::Program (uber.hpp's words), (b) the block's values (konst / TEV colours, the channels' colours, the light
// mask), (c) the fixed state (blend, cull, z, write masks, destination alpha, the fog's type), (d) the texture words (the
// guest address of the texture object loaded into each map). It knows no game: the game layer (gma.hpp, F-Zero GX's own
// model renderer fn_80075908) calls it exactly where the DOL calls its cached GX wrappers.
//
// The words are the recorder's (rec.cpp state_of) after the same reductions, so a Program written here and one decoded from
// the recorded registers of the same draw are equal word for word when the calls are the same: what no input of a stage
// reads is out of the words (konst selections, the raster channel and its swap, the coordinate of a stage with no map), an
// unread swap table is the identity, a channel no stage reads is the default, texgens past the count are absent.
// (THE BACKING STATE is today a gx::ShaderConfig, so the encoding is uber::program_from_gx's own, one encoder; it is the
// writer's private detail and moves onto the Program's words when step 10 deletes the GX key types.)
#include <array>
#include <cstdint>
#include <type_traits>

#include "uber.hpp"
#include "../gx/gx.hpp"

namespace aurora::fzr::prog {
// (b) the block's values the writer sets (colours as RGBA8, the GX path's u8 values)
struct Block {
  std::array<uint32_t, 4> konst{};   // GX_KCOLOR0..3
  std::array<uint32_t, 4> tevReg{};  // GX_TEVPREV, GX_TEVREG0..2 (GXSetTevColor)
  std::array<uint32_t, 2> chanAmb{}, chanMat{};  // GX_COLOR0A0, GX_COLOR1A1 (GXSetChanAmbColor / GXSetChanMatColor)
  std::array<uint32_t, 4> lightMask{};  // COLOR0, COLOR1, ALPHA0, ALPHA1 (GXSetChanCtrl's light mask)
  uint32_t konstSet = 0, tevRegSet = 0, chanSet = 0;  // bit i: that value was written
};
// (c) the fixed state
struct Fixed {
  uint8_t blendMode = GX_BM_BLEND, blendSrc = GX_BL_SRCALPHA, blendDst = GX_BL_INVSRCALPHA, logicOp = GX_LO_CLEAR;
  bool blendSet = false;
  uint8_t fogType = GX_FOG_NONE;  // the fog's type at the draw (0: none)
  bool fogSet = false;
  uint8_t zero = 0;  // (render1-a3s16) the struct's last byte, named and zero: without it a padding byte left as the stack held it
                     //   reached packet_gma's kept-item key (its hash of the fixed state) and any copy compared byte for byte
};
static_assert(std::has_unique_object_representations_v<Fixed>);
struct Out {
  uber::Program program;
  Block block;
  Fixed fixed;
  std::array<uint32_t, 8> texObj{};  // (d) map n: the guest address of the GXTexObj loaded (0: none)
  uint32_t mapsLoaded = 0;           // bit n: map n was loaded by this set-up
  uint32_t stages = 0, texGens = 0, indStages = 0, chans = 0;
};

class Gx {
public:
  Gx() noexcept;
  // ---- the TEV ----
  void SetNumTevStages(uint32_t n) noexcept;
  void SetTevOrder(uint32_t stage, uint32_t coord, uint32_t map, uint32_t channel) noexcept;
  void SetTevColorIn(uint32_t stage, uint32_t a, uint32_t b, uint32_t c, uint32_t d) noexcept;
  void SetTevAlphaIn(uint32_t stage, uint32_t a, uint32_t b, uint32_t c, uint32_t d) noexcept;
  void SetTevColorOp(uint32_t stage, uint32_t op, uint32_t bias, uint32_t scale, bool clamp, uint32_t reg) noexcept;
  void SetTevAlphaOp(uint32_t stage, uint32_t op, uint32_t bias, uint32_t scale, bool clamp, uint32_t reg) noexcept;
  void SetTevKColorSel(uint32_t stage, uint32_t sel) noexcept;
  void SetTevKAlphaSel(uint32_t stage, uint32_t sel) noexcept;
  void SetTevSwapMode(uint32_t stage, uint32_t ras, uint32_t tex) noexcept;
  void SetTevSwapModeTable(uint32_t table, uint32_t r, uint32_t g, uint32_t b, uint32_t a) noexcept;
  void SetTevKColor(uint32_t id, uint32_t rgba) noexcept;
  void SetTevColor(uint32_t id, uint32_t rgba) noexcept;
  void SetAlphaCompare(uint32_t comp0, uint32_t ref0, uint32_t op, uint32_t comp1, uint32_t ref1) noexcept;
  // ---- the indirect stages ----
  void SetNumIndStages(uint32_t n) noexcept;
  void SetIndTexOrder(uint32_t indStage, uint32_t coord, uint32_t map) noexcept;
  void SetIndTexCoordScale(uint32_t indStage, uint32_t s, uint32_t t) noexcept;
  void SetTevIndirect(uint32_t stage, uint32_t indStage, uint32_t format, uint32_t bias, uint32_t mtx, uint32_t wrapS, uint32_t wrapT,
                      bool addPrev, bool utcLod, uint32_t alphaSel) noexcept;
  void SetTevDirect(uint32_t stage) noexcept { SetTevIndirect(stage, 0, 0, 0, 0, 0, 0, false, false, 0); }
  // ---- the texgens and channels ----
  void SetNumTexGens(uint32_t n) noexcept;
  void SetTexCoordGen2(uint32_t coord, uint32_t func, uint32_t src, uint32_t mtx, bool normalize, uint32_t postMtx) noexcept;
  void SetNumChans(uint32_t n) noexcept;
  void SetChanCtrl(uint32_t chan, bool enable, uint32_t ambSrc, uint32_t matSrc, uint32_t lightMask, uint32_t diffFn, uint32_t attnFn) noexcept;
  void SetChanAmbColor(uint32_t chan, uint32_t rgba) noexcept;
  void SetChanMatColor(uint32_t chan, uint32_t rgba) noexcept;
  // ---- the vertex layout (the descriptor's bits as the game's GXSetVtxDesc loop sets them: bit = GXAttr, DIRECT) ----
  void SetVtxDescBits(uint32_t bits) noexcept;
  void SetVtxAttrFmt(uint32_t attr, uint32_t cnt, uint32_t type, uint32_t frac) noexcept;
  // ---- textures, blend, fog ----
  void LoadTexObj(uint32_t texObjGuest, uint32_t map) noexcept;
  void SetBlendMode(uint32_t mode, uint32_t src, uint32_t dst, uint32_t op) noexcept;
  void SetFogType(uint32_t type) noexcept;
  // the output: the reductions, then the words
  // `cfg` (tests, and the text back end until step 10): the reduced state the words are encoded from
  void finish(Out& out, gx::ShaderConfig* cfg = nullptr) const noexcept;
  // (the compare's) the backing state as it stands (the step-10 deletion's list)
  const gx::ShaderConfig& state() const noexcept { return c_; }

private:
  gx::ShaderConfig c_{};
  uint32_t vcd_ = 0, gens_ = 0, chans_ = 0;
  struct Fmt {
    uint8_t cnt = 0, type = 0, frac = 0;
  };
  std::array<Fmt, GX_VA_TEX7 + 1> fmt_{};
  std::array<uint32_t, 4> chanRaw_{};  // the four channel controls as set (COLOR0, COLOR1, ALPHA0, ALPHA1)
  Out o_{};
};
// The reductions the recorder applies to a decoded state (rec.cpp state_of), as one function: both sides of the compare use
// it, and so does the writer's finish()
void reduce(gx::ShaderConfig& c) noexcept;
}  // namespace aurora::fzr::prog
