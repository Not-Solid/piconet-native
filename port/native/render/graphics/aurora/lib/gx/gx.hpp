#pragma once
#include <dolphin/gx.h>
#include <aurora/math.hpp>

#include "../internal.hpp"
#include "../gfx/types.hpp"
#include "../gfx/texture.hpp"

#include <absl/container/flat_hash_map.h>
#include <type_traits>
#include <cstring>
#include <bitset>
#include <memory>
#include <array>
#include <cfloat>

#define M_PIF 3.14159265358979323846f

namespace GX {
constexpr u8 MaxLights = 8;
using LightMask = std::bitset<MaxLights>;
} // namespace GX

struct GXLightObj_ {
  GXColor color;
  float a0 = 1.f;
  float a1 = 0.f;
  float a2 = 0.f;
  float k0 = 1.f;
  float k1 = 0.f;
  float k2 = 0.f;
  float px = 0.f;
  float py = 0.f;
  float pz = 0.f;
  float nx = 0.f;
  float ny = 0.f;
  float nz = 0.f;
};
static_assert(sizeof(GXLightObj_) <= sizeof(GXLightObj), "GXLightObj too small!");

#if GX_IS_WII
constexpr float GX_LARGE_NUMBER = -1.0e+18f;
#else
constexpr float GX_LARGE_NUMBER = -1048576.0f;
#endif

namespace aurora::gx {
constexpr bool EnableNormalVisualization = false;
constexpr bool EnableDebugPrints = false;
constexpr bool UseReversedZ = true;
// The depth row's scale as the uniform holds it (shader_info.cpp, redraw.cpp uniform_proj), for an orthographic
// projection only (its last row 0 0 0 1: proj m3[3] != 0): Dolphin's clip depth (its VertexShaderGen, z * (1 - 1e-7)).
// The console keeps a vertex on the near plane that float math puts a hair in front of it: GX's movie quad (2D ortho,
// near 0, far 1000, z 0.0001) comes out at clip z -1.0000001 and the host clipped all of it (F-Zero GX's movies drew
// black). A perspective projection keeps its depth as it was (its draws' depths, fog and depth copies untouched).
constexpr float ClipDepthScale = 1.0f - 1e-7f;
constexpr float clip_depth_scale(float projW) noexcept { return projW != 0.0f ? ClipDepthScale : 1.0f; }

constexpr u32 MaxTextures = GX_MAX_TEXMAP;
constexpr u32 MaxTluts = 20;
// recomp seam: TLUTs loaded by raw BP 0x64/0x65 writes, by TMEM offset (10 bits)
constexpr u32 MaxTmemTlutOffsets = 1024;
constexpr u32 MaxTevStages = GX_MAX_TEVSTAGE;
constexpr u32 MaxColorChannels = 4;
constexpr u32 MaxTevRegs = 4; // TEVPREV, TEVREG0-2
constexpr u32 MaxKColors = GX_MAX_KCOLOR;
constexpr u32 MaxTexMtx = 10;
constexpr u32 MaxPTTexMtx = 20;
constexpr u32 MaxTexCoord = GX_MAX_TEXCOORD;
constexpr u32 MaxVtxAttr = GX_VA_MAX_ATTR;
constexpr u32 MaxTevSwap = GX_MAX_TEVSWAP;
constexpr u32 MaxIndStages = GX_MAX_INDTEXSTAGE;
constexpr u32 MaxIndTexMtxs = 3;
constexpr u32 MaxVtxFmt = GX_MAX_VTXFMT;
constexpr u32 MaxPnMtx = (GX_PNMTX9 / 3) + 1;
constexpr u32 MaxIndexAttr = 12; // VA_POS -> VA_TEX7
constexpr u32 MaxUniformSize = 4352;  // (render1 step 10, the families: a family's block holds every member a member draw may read, the Program's words included: 4176 bytes with lines and the motion target)
constexpr u32 XfRegCount = 0x58; // 0x1000-0x1057

enum DirtyFlag : u8 {
  DirtyPipeline = 1 << 0,
  DirtyTextures = 1 << 1,
  DirtyUniform = 1 << 2,
  DirtyImmediates = 1 << 3,
  DirtyAll = DirtyPipeline | DirtyTextures | DirtyUniform | DirtyImmediates,
};
// The parts of a draw's uniform block whose state changed since the last block was made (GXState::uniDirty; AURORA_UNI_MEMO=1,
// shader_info.cpp build_uniform: a block of the same layout as the last is that one with only these parts written again).
// Every write that sets DirtyUniform says which parts (mark_uniform, or its register table's `uni`: All when it says none).
// The parts not named here (the viewport header, the colour channels, the texture size biases, the soft card's range,
// AURORA_GBUF's block) are written again at every build.
namespace uni {
constexpr u64 PnPos0 = 1ull << 0;    // position matrix i: bit i (0..9)
constexpr u64 PnNrm0 = 1ull << 10;   // normal matrix i: bit 10 + i
constexpr u64 TexMtx0 = 1ull << 20;  // texture matrix i: bit 20 + i
constexpr u64 Proj = 1ull << 30;
constexpr u64 TevReg = 1ull << 31;
constexpr u64 Lights = 1ull << 32;  // the lights and the channels' light masks
constexpr u64 KColor = 1ull << 33;
constexpr u64 PtTex = 1ull << 34;
constexpr u64 Fog = 1ull << 35;  // (its range centre reads the viewports too)
constexpr u64 TexScale = 1ull << 36;
constexpr u64 IndMtx = 1ull << 37;
constexpr u64 All = ~0ull;
}  // namespace uni

struct DrawImmediateData {
  u32 vtxStart = 0;
  u32 currentPnMtx = 0;
  u32 fogRangeBase = 0;
  u32 _pad = 0;
  std::array<u32, MaxIndexAttr> arrayStart{};
};
static_assert(std::has_unique_object_representations_v<DrawImmediateData>);
static_assert(sizeof(DrawImmediateData) == 64);


template <typename Arg, Arg Default>
struct TevPass {
  Arg a = Default;
  Arg b = Default;
  Arg c = Default;
  Arg d = Default;

  bool operator==(const TevPass& rhs) const { return memcmp(this, &rhs, sizeof(*this)) == 0; }
  bool operator!=(const TevPass& rhs) const { return !(*this == rhs); }
};
static_assert(std::has_unique_object_representations_v<TevPass<GXTevColorArg, GX_CC_ZERO>>);
static_assert(std::has_unique_object_representations_v<TevPass<GXTevAlphaArg, GX_CA_ZERO>>);
struct TevOp {
  GXTevOp op = GX_TEV_ADD;
  GXTevBias bias = GX_TB_ZERO;
  GXTevScale scale = GX_CS_SCALE_1;
  GXTevRegID outReg = GX_TEVPREV;
  bool clamp = true;
  u8 _p1 = 0;
  u8 _p2 = 0;
  u8 _p3 = 0;

  bool operator==(const TevOp& rhs) const { return memcmp(this, &rhs, sizeof(*this)) == 0; }
  bool operator!=(const TevOp& rhs) const { return !(*this == rhs); }
};
static_assert(std::has_unique_object_representations_v<TevOp>);
struct TevStage {
  TevPass<GXTevColorArg, GX_CC_ZERO> colorPass;
  TevPass<GXTevAlphaArg, GX_CA_ZERO> alphaPass;
  TevOp colorOp;
  TevOp alphaOp;
  GXTevKColorSel kcSel = GX_TEV_KCSEL_1;
  GXTevKAlphaSel kaSel = GX_TEV_KASEL_1;
  GXTexCoordID texCoordId = GX_TEXCOORD_NULL;
  GXTexMapID texMapId = GX_TEXMAP_NULL;
  GXChannelID channelId = GX_COLOR_NULL;
  GXTevSwapSel tevSwapRas = GX_TEV_SWAP0;
  GXTevSwapSel tevSwapTex = GX_TEV_SWAP0;
  GXIndTexStageID indTexStage = GX_INDTEXSTAGE0;
  GXIndTexFormat indTexFormat = GX_ITF_8;
  GXIndTexBiasSel indTexBiasSel = GX_ITB_NONE;
  GXIndTexAlphaSel indTexAlphaSel = GX_ITBA_OFF;
  GXIndTexMtxID indTexMtxId = GX_ITM_OFF;
  GXIndTexWrap indTexWrapS = GX_ITW_OFF;
  GXIndTexWrap indTexWrapT = GX_ITW_OFF;
  bool indTexUseOrigLOD = false;
  bool indTexAddPrev = false;
  u8 _p1 = 0;
  u8 _p2 = 0;

  bool operator==(const TevStage& rhs) const { return memcmp(this, &rhs, sizeof(*this)) == 0; }
  bool operator!=(const TevStage& rhs) const { return !(*this == rhs); }
};
static_assert(std::has_unique_object_representations_v<TevStage>);
struct IndStage {
  GXTexCoordID texCoordId;
  GXTexMapID texMapId;
  GXIndTexScale scaleS;
  GXIndTexScale scaleT;
};
static_assert(std::has_unique_object_representations_v<IndStage>);
// For shader generation
struct ColorChannelConfig {
  GXColorSrc matSrc = GX_SRC_REG;
  GXColorSrc ambSrc = GX_SRC_REG;
  GXDiffuseFn diffFn = GX_DF_NONE;
  GXAttnFn attnFn = GX_AF_NONE;
  bool lightingEnabled = false;
  u8 _p1 = 0;
  u8 _p2 = 0;
  u8 _p3 = 0;

  bool operator==(const ColorChannelConfig& rhs) const { return memcmp(this, &rhs, sizeof(*this)) == 0; }
  bool operator!=(const ColorChannelConfig& rhs) const { return !(*this == rhs); }
};
static_assert(std::has_unique_object_representations_v<ColorChannelConfig>);
// For uniform generation
struct ColorChannelState {
  Vec4<float> matColor;
  Vec4<float> ambColor;
  GX::LightMask lightMask;
};
struct TcgConfig {
  GXTexGenType type = GX_TG_MTX2x4;
  GXTexGenSrc src = GX_MAX_TEXGENSRC;
  GXTexMtx mtx = GX_IDENTITY;
  GXPTTexMtx postMtx = GX_PTIDENTITY;
  bool normalize = false;
  u8 embossSrc = 0; // Emboss source texcoord (GX_TG_BUMP*)
  u8 _p2 = 0;
  u8 _p3 = 0;

  bool operator==(const TcgConfig& rhs) const { return memcmp(this, &rhs, sizeof(*this)) == 0; }
  bool operator!=(const TcgConfig& rhs) const { return !(*this == rhs); }
};
static_assert(std::has_unique_object_representations_v<TcgConfig>);
struct FogState {
  GXFogType type = GX_FOG_NONE;
  float a = 0.f;
  float b = 0.5f;
  float c = 0.f;
  Vec4<float> color;
  std::array<u16, 10> rangeK{};
  s16 rangeCenter = 0;
  bool rangeEnabled = false;
  // Raw encoded register values for A/B reconstruction across separate BP writes
  u32 fog0Raw = 0; // 0xEE: encoded A parameter
  u32 fog1Raw = 0; // 0xEF: B mantissa
  u32 fog2Raw = 0; // 0xF0: B shift

  bool operator==(const FogState& rhs) const {
    return type == rhs.type && a == rhs.a && b == rhs.b && c == rhs.c && color == rhs.color && rangeK == rhs.rangeK &&
           rangeCenter == rhs.rangeCenter && rangeEnabled == rhs.rangeEnabled;
  }
  bool operator!=(const FogState& rhs) const { return !(*this == rhs); }
};
struct TevSwap {
  GXTevColorChan red = GX_CH_RED;
  GXTevColorChan green = GX_CH_GREEN;
  GXTevColorChan blue = GX_CH_BLUE;
  GXTevColorChan alpha = GX_CH_ALPHA;

  bool operator==(const TevSwap& rhs) const { return memcmp(this, &rhs, sizeof(*this)) == 0; }
  bool operator!=(const TevSwap& rhs) const { return !(*this == rhs); }
  explicit operator bool() const { return !(*this == TevSwap{}); }
};
static_assert(std::has_unique_object_representations_v<TevSwap>);
struct AlphaCompare {
  GXCompare comp0 = GX_ALWAYS;
  u32 ref0; // would be u8 but extended to avoid padding bytes
  GXAlphaOp op = GX_AOP_AND;
  GXCompare comp1 = GX_ALWAYS;
  u32 ref1;

  bool operator==(const AlphaCompare& rhs) const { return memcmp(this, &rhs, sizeof(*this)) == 0; }
  bool operator!=(const AlphaCompare& rhs) const { return !(*this == rhs); }
  explicit operator bool() const { return comp0 != GX_ALWAYS || comp1 != GX_ALWAYS; }
};
static_assert(std::has_unique_object_representations_v<AlphaCompare>);
struct IndTexMtxInfo {
  Mat3x2<float> mtx;
  s8 scaleExp = 0;
  // Accumulated adjScale bits from BP registers (2 bits per row, 3 rows)
  u8 adjScaleRaw = 0;

  bool operator==(const IndTexMtxInfo& rhs) const { return mtx == rhs.mtx && scaleExp == rhs.scaleExp; }
  bool operator!=(const IndTexMtxInfo& rhs) const { return !(*this == rhs); }
};
struct TexCoordScale {
  u16 scaleS = 0; // texture width - 1
  u16 scaleT = 0; // texture height - 1
  bool biasS = false;
  bool biasT = false;
  bool cylWrapS = false;
  bool cylWrapT = false;
  bool lineOffset = false;
  bool pointOffset = false;

  bool operator==(const TexCoordScale& rhs) const {
    return scaleS == rhs.scaleS && scaleT == rhs.scaleT && biasS == rhs.biasS && biasT == rhs.biasT &&
           cylWrapS == rhs.cylWrapS && cylWrapT == rhs.cylWrapT && lineOffset == rhs.lineOffset &&
           pointOffset == rhs.pointOffset;
  }
  bool operator!=(const TexCoordScale& rhs) const { return !(*this == rhs); }
};
struct VtxAttrFmt {
  GXCompCnt cnt;
  GXCompType type;
  u8 frac;
  u8 _p1 = 0;
  u8 _p2 = 0;
  u8 _p3 = 0;
};
static_assert(std::has_unique_object_representations_v<VtxAttrFmt>);
struct VtxFmt {
  std::array<VtxAttrFmt, MaxVtxAttr> attrs;
};
static_assert(std::has_unique_object_representations_v<VtxFmt>);
struct PnMtx {
  Mat3x4<float> pos;
  Mat3x4<float> nrm;
};
static_assert(sizeof(PnMtx) == sizeof(Mat3x4<float>) * 2);
struct Light {
  Vec4<float> pos{0.f, 0.f, 0.f};
  Vec4<float> dir{0.f, 0.f, 0.f};
  Vec4<float> color{0.f, 0.f, 0.f, 0.f};
  Vec4<float> cosAtt{0.f, 0.f, 0.f};
  Vec4<float> distAtt{0.f, 0.f, 0.f};

  bool operator==(const Light& rhs) const {
    return pos == rhs.pos && dir == rhs.dir && color == rhs.color && cosAtt == rhs.cosAtt && distAtt == rhs.distAtt;
  }
  bool operator!=(const Light& rhs) const { return !(*this == rhs); }
};
static_assert(sizeof(Light) == 80);
struct Fog {
  Vec4<float> color;
  float a = 0.f;
  float b = 0.5f;
  float c = 0.f;
  float rangeCenter = 0.f;
  std::array<Vec4<float>, 3> rangeK;
};
static_assert(sizeof(Fog) == 80);
struct AttrArray {
  const void* data;
  u32 size;
  u8 stride;
  bool le = true;
  gfx::Range cachedRange;
  // recomp seam: the bytes the draws' indices reach (0: unknown, push the whole array)
  u32 reserved = 0;
};
inline bool operator==(const AttrArray& lhs, const AttrArray& rhs) {
  return lhs.data == rhs.data && lhs.size == rhs.size && lhs.stride == rhs.stride && lhs.le == rhs.le;
}
inline bool operator!=(const AttrArray& lhs, const AttrArray& rhs) { return !(lhs == rhs); }

struct GXState {
  struct CopyTextureKey {
    const void* dest = nullptr;
    u32 width = 0;
    u32 height = 0;
    GXTexFmt format = GX_TF_I4;
    u32 target = 0;  // (render1-vk99) the target's format (texture::copy_format, set by resolve_copy_texture): float or not

    bool operator==(const CopyTextureKey& rhs) const {
      return dest == rhs.dest && width == rhs.width && height == rhs.height && format == rhs.format && target == rhs.target;
    }

    template <typename H>
    friend H AbslHashValue(H h, const CopyTextureKey& key) {
      return H::combine(std::move(h), key.dest, key.width, key.height, key.format, key.target);
    }
  };

  struct CopyTextureRef {
    gfx::TextureHandle handle;
    u32 revision = 0;
    CopyTextureKey key;
    u32 width = 0;
    u32 height = 0;
    GXPixelFmt pixelFormat = GX_PF_RGB8_Z24;

    operator bool() const noexcept { return handle.operator bool(); }
  };

  // Decoded state
  std::array<PnMtx, MaxPnMtx> pnMtx;
  u32 currentPnMtx;
  Mat4x4<float> proj;
  GXProjectionType projType; // for GXGetProjectionv
  FogState fog;
  GXCullMode cullMode = GX_CULL_BACK;
  u8 lineWidth = 0;
  u8 pointSize = 0;
  GXTexOffset lineTexOffset = GX_TO_ZERO;
  GXTexOffset pointTexOffset = GX_TO_ZERO;
  bool lineHalfAspect = false;
  GXBlendMode blendMode = GX_BM_NONE;
  GXBlendFactor blendFacSrc = GX_BL_SRCALPHA;
  GXBlendFactor blendFacDst = GX_BL_INVSRCALPHA;
  GXLogicOp blendOp = GX_LO_CLEAR;
  GXCompare depthFunc = GX_LEQUAL;
  Vec4<float> clearColor{0.f, 0.f, 0.f, 1.f};
  u32 clearDepth = 0xFFFFFF;
  GXPixelFmt pixelFmt = GX_PF_RGB8_Z24;
  GXZFmt16 zFmt = GX_ZC_LINEAR;
  bool zCompLocBeforeTex = false;
  u32 dstAlpha; // u8; UINT32_MAX = disabled
  AlphaCompare alphaCompare;
  std::array<Vec4<float>, MaxTevRegs> colorRegs;
  std::array<Vec4<float>, GX_MAX_KCOLOR> kcolors;
  std::array<ColorChannelConfig, MaxColorChannels> colorChannelConfig;
  std::array<ColorChannelState, MaxColorChannels> colorChannelState;
  std::array<Light, GX::MaxLights> lights;
  std::array<TevStage, MaxTevStages> tevStages;
  std::array<GXTexObj_, MaxTextures> loadedTextures;
  std::array<GXTlutObj_, MaxTluts> loadedTluts;
  // recomp seam (recomp.hpp): retail TLUT loads by TMEM offset, and each texture map's TLUT register (BP 0x98+)
  std::array<GXTlutObj_, MaxTmemTlutOffsets> loadedTmemTluts;
  std::array<bool, MaxTextures> loadedTextureTlutValid{};
  std::array<u16, MaxTextures> loadedTextureTlutTmemOffsets{};
  std::array<GXTlutFmt, MaxTextures> loadedTextureTlutFormats{};
  std::array<Mat3x4<float>, MaxTexMtx> texMtxs;
  std::array<Mat3x4<float>, MaxPTTexMtx> ptTexMtxs;
  std::array<TcgConfig, MaxTexCoord> tcgs;
  std::array<TexCoordScale, MaxTexCoord> texCoordScales;
  std::array<GXAttrType, MaxVtxAttr> vtxDesc;
  std::array<VtxFmt, MaxVtxFmt> vtxFmts;
  std::array<TevSwap, MaxTevSwap> tevSwapTable{
      TevSwap{},
      TevSwap{GX_CH_RED, GX_CH_RED, GX_CH_RED, GX_CH_ALPHA},
      TevSwap{GX_CH_GREEN, GX_CH_GREEN, GX_CH_GREEN, GX_CH_ALPHA},
      TevSwap{GX_CH_BLUE, GX_CH_BLUE, GX_CH_BLUE, GX_CH_ALPHA},
  };
  std::array<IndStage, MaxIndStages> indStages;
  std::array<IndTexMtxInfo, MaxIndTexMtxs> indTexMtxs;
  std::array<AttrArray, MaxVtxAttr> arrays;
  bool depthCompare = true;
  bool depthUpdate = true;
  bool colorUpdate = true;
  bool alphaUpdate = true;
  u8 numChans = 0;
  u8 numIndStages = 0;
  u8 numTevStages = 0;
  u8 numTexGens = 0;

  // GX2 polygon offset state
  f32 frontOffset = 0.0f;
  f32 frontScale = 0.0f;
  f32 backOffset = 0.0f;
  f32 backScale = 0.0f;
  f32 clamp = 0.0f;

  // View state
  // (viewportPolicy: the host's setting, not GX state: g_viewportPolicy, lib/gfx/host_view.cpp, nogx2)
  gfx::Viewport logicalViewport{0.f, 0.f, 640.f, 480.f, 0.f, 1.f};
  gfx::Viewport renderViewport{0.f, 0.f, 640.f, 480.f, 0.f, 1.f};
  gfx::ClipRect logicalScissor{0, 0, 640, 480};
  gfx::ClipRect renderScissor{0, 0, 640, 480};

  // EFB copy state
  gfx::ClipRect texCopySrc;
  GXTexFmt texCopyFmt;
  u32 texCopyDstWidth = 0;
  u32 texCopyDstHeight = 0;
  bool texCopyDstWide = false;
  const void* texCopyDest = nullptr;
  // recomp seam: the copy destination from BP 0x4B (physical), resolved at the copy trigger
  u32 texCopyDestPhysical = UINT32_MAX;
  absl::flat_hash_map<const void*, CopyTextureRef> copyTextures;

  // Cache state
  bool drawsBlocking = false;
  std::array<gfx::TextureBind, MaxTextures> textures;
  u16 lastVtxSize = 0;
  GXVtxFmt lastVtxFmt = GX_MAX_VTXFMT;
  u8 dirty = DirtyAll;
  u64 uniDirty = uni::All;  // (the uniform block's parts changed since the last block: uni above; with DirtyUniform)

  // Shadow registers
  std::array<u32, 0x100> bpRegCache = [] {
    std::array<u32, 0x100> regs{};
    regs[0xFE] = 0x00FFFFFF;
    return regs;
  }();
  std::bitset<0x100> bpRegValid;
  std::array<u32, 0x100> cpRegCache{};
  std::bitset<0x100> cpRegValid;
  std::array<u32, XfRegCount> xfRegCache{};
  std::bitset<XfRegCount> xfRegValid;
  // The pipeline registers' content as one 64-bit hash (AURORA_MAT_MEMO, command_processor.cpp mat): each BP, CP and XF
  // register whose table says DirtyPipeline (and the bits of BP 0xE8 and XF 0x18 whose decoders say it themselves) is an XOR
  // term of its value, changed at each write that changes it; 0 for the registers as at the start. Kept unless
  // AURORA_MAT_MEMO=0.
  u64 pipeRegHash = 0;

  void clearVtxSizeCache() { lastVtxFmt = GX_MAX_VTXFMT; }
};
extern GXState g_gxState;
// Every bit set in GXState::dirty is set here, and g_dirtyEpoch moves with it (fzr.hpp state_epoch): equal epochs at two
// points of the stream mean no bit was set between them, which is the GX path's own test of a draw merging into the one
// before (dirty == 0 after that draw). A write of an equal value sets no bit (regs.cpp: it returns before), so it moves
// nothing; no bits (0), nothing either.
extern u64 g_dirtyEpoch;
inline void mark_dirty(u8 bits) noexcept {
  if (bits != 0) {
    g_gxState.dirty |= bits;
    ++g_dirtyEpoch;
  }
}
// A write that changes what a draw's uniform block holds: DirtyUniform, and which parts (uni)
inline void mark_uniform(u64 parts) noexcept {
  mark_dirty(DirtyUniform);
  g_gxState.uniDirty |= parts;
}
// GX_AURORA_LAYER (GXAurora.h): the layer the stream draws now (0 the shown race), its render scale divisor (1 the
// picture's), the host correction kind its perspective draws take in the pictures between (layer 1; -1 none) and its
// followed machine (none of a correction; -1 none). Each layer keeps its own GXState across frames (layer_switch).
extern u32 g_layer;
extern u32 g_layerScale;
extern int g_layerHost;
extern int g_layerFollowed;
void layer_switch(u32 to, u32 flags) noexcept;
// a live cut's GX_AURORA_RAM_BASE keeps the outgoing race's copies at their keys as well (set by a fork of layer 1)
extern bool g_layerKeepCopies;
// GX_AURORA_LAYER_DROP: the kept copies keyed in the main memory at `ram` (the present's size) dropped
void drop_copy_textures(const void* ram) noexcept;
// The game's draw mark the stream set last (GX_AURORA_SET_DRAW_TAG; aurora_present.h): the stream's thread; a copy to the XFB clears it
extern u32 g_drawTag;
// GX_AURORA_HOST_SCOPE: the draws now are the host's own (the stream's thread; a copy to the XFB ends it)
extern bool g_hostScope;
extern u32 g_copyWaitsOff;  // GX_AURORA_LAYER_NO_COPY_WAIT: display copies left before shadow pictures are waited for again
extern u32 g_drawMaterial, g_drawObject;  // GX_AURORA_SET_DRAW_IDENT (aurora_present.h AURORA_IDENT_*)
struct ShaderInfo;

void update() noexcept;
void set_viewport_policy(AuroraViewportPolicy policy) noexcept;
// the viewport policy in force (the host's, applied at update(); one for every layer): lib/gfx/host_view.cpp (nogx2, STEP F:
// renderer host state out of the decode units)
extern AuroraViewportPolicy g_viewportPolicy;
void clear_static_texture_cache() noexcept;
void clear_copy_texture_cache() noexcept;
void evict_copy_texture(const void* dest) noexcept;
// main memory moved (GX_AURORA_RAM_BASE, a second race's cut): the copies kept in [from, from + size) are found at the
// same guest addresses from `to` on (their keys are host addresses)
void move_copy_textures(const void* from, size_t size, const void* to) noexcept;
Vec2<uint32_t> logical_fb_size() noexcept;
// fzr copies (lib/fzr/part_copies.cpp; fzr2 REQUESTS.md "copies -> core" 1): while a copy target is open (an offscreen
// pass standing for a rectangle of the EFB), the logical frame buffer and its render scale stay the EFB's and render
// coordinates are moved by -origin (the rectangle's top-left in the EFB's render pixels): a draw, a scissor and a copy's
// source land in the target on the same pixels they had in the EFB, moved by whole pixels. Off: nothing changes.
struct CopyTargetMap {
  bool on = false;
  Vec2<uint32_t> logical{}, render{};  // the EFB's logical and render size when the target opened
  int32_t originX = 0, originY = 0;    // the target's top-left in the EFB's render pixels
};
extern CopyTargetMap g_copyTargetMap;
// The render size a logical size scales by: the EFB's while a copy target is open, else the current pass's target
Vec2<uint32_t> copy_scale_render_size() noexcept;
gfx::ClipRect map_logical_scissor_hardware(const gfx::ClipRect& logicalScissor) noexcept;  // (nogxJ, host_view.cpp)
gfx::Viewport map_logical_viewport(const gfx::Viewport& logicalViewport) noexcept;
gfx::ClipRect map_logical_scissor(const gfx::ClipRect& logicalScissor) noexcept;
// (render1-vk172, host_view.cpp) THE LAYER CHECK: a layer drawn into the shown picture is taken out of it whole (the stream's
// thread): drawn (stream.cpp's GX_AURORA_LAYER switch), copied (every copy into a texture: its render rectangle, whether it
// cleared colour and depth), shown (a copy to the display), line (the count line, with the copies' check line)
namespace layer_check {
void drawn(u32 layer, u32 flags) noexcept;
void copied(const gfx::ClipRect& rect, bool cleared) noexcept;
void shown() noexcept;
void line() noexcept;
}  // namespace layer_check
void set_logical_viewport(const gfx::Viewport& viewport) noexcept;
void set_render_viewport(const gfx::Viewport& viewport) noexcept;
void set_logical_scissor(const gfx::ClipRect& scissor) noexcept;
void set_render_scissor(const gfx::ClipRect& scissor) noexcept;
void copy_tex(const void* dest, GXBool clear) noexcept;
// A display (XFB) copy, BP 0x52 with bit 14: the copy filter, gamma and vertical scale applied on the GPU; the result
// becomes the present source (as the hardware shows the XFB, not the EFB). AURORA_XFB=0 presents the EFB.
void copy_xfb(u32 copyValue) noexcept;
void release_xfb_copy() noexcept;
const gfx::TextureBind& get_texture(GXTexMapID id) noexcept;

inline float clear_depth_value() {
  const float normalizedDepth = static_cast<float>(g_gxState.clearDepth) / 16777215.f;
  return UseReversedZ ? (1.f - normalizedDepth) : normalizedDepth;
}

static inline bool requires_load_conversion(const GXTexObj_& obj) {
  switch (obj.format()) {
  case GX_TF_I4:
  case GX_TF_I8:
  case GX_TF_C4:
  case GX_TF_C8:
  case GX_TF_C14X2:
  case GX_TF_R8_PC:
    return true;
  default:
    return false;
  }
}
static inline bool is_palette_format(u32 fmt) { return fmt == GX_TF_C4 || fmt == GX_TF_C8 || fmt == GX_TF_C14X2; }
static inline bool is_depth_format(u32 fmt) {
  return fmt == GX_TF_Z8 || fmt == GX_TF_Z16 || fmt == GX_TF_Z24X8 || fmt == GX_CTF_Z4 || fmt == GX_CTF_Z8M ||
         fmt == GX_CTF_Z8L || fmt == GX_CTF_Z16L;
}

struct AttrConfig {
  u8 attrType = GX_NONE; // GXAttrType
  u8 cnt = 0xFF;         // Actual count; not GXCompCnt
  u8 compType = 0xFF;    // GXCompType
  u8 offset = 0;         // Offset within vertex
  u8 stride = 0;         // Array stride
  u8 frac = 0;
  bool le = true;
  bool nbt3 = false; // GX_NRM_NBT3
};

// BlendData (render1 step 3 P2, main's decision 26): ONE dual-source pipeline for the colour blends opaque (NONE, ONE/ZERO),
// SA/ISA, ONE/ONE and SA/ONE, the draw's mode being data (record head word 3 bits 4-5, bit 6 the fixed destination alpha
// written: GenForm::BlendData); colour {One, OneMinusSrc1}, alpha {Constant, Zero} with the fixed alpha written (its value the
// blend constant, as before) else {One, OneMinusSrc1Alpha}: the GX alpha exactly (gen_pipeline.cpp pipeline_options)
enum class DstAlphaMode : u8 { None, Replace, DualSource, BlendData };

struct ShaderConfig {
  u8 fogType = GX_FOG_NONE;
  u8 vtxStride = 0;
  u8 lineMode : 2 = 0; // 1 = GX_LINES, 2 = GX_LINESTRIP, 3 = GX_POINTS
  u8 fogRangeEnabled : 1 = false;
  u8 logicOutput : 2 = 0; // a logic op's colour: 1 = all ones (GX_LO_INV, GX_LO_SET), 2 = inverted (GX_LO_INVCOPY)
  u8 softCard : 2 = 0;    // AURORA_RT_SOFT_CARDS (soft_cards.hpp): the fade near the depth behind scales 1 = the alpha, 2 = the colour
  u8 perPixelLight : 1 = 0;  // Per-pixel lighting (look_keys.hpp per_pixel_applies, shader.cpp): 0 on every key while it is off
  u8 cardRange = 0;       // AURORA_RT_CARDS (gx.cpp card_range): the draw's output in the game's own range, 1 = its alpha, 2 = its alpha and colour (a blended card)
  std::array<AttrConfig, MaxVtxAttr> attrs;
  std::array<TevSwap, MaxTevSwap> tevSwapTable;
  std::array<TevStage, MaxTevStages> tevStages;
  u32 tevStageCount = 0;
  std::array<ColorChannelConfig, MaxColorChannels> colorChannels;
  std::array<TcgConfig, MaxTexCoord> tcgs;
  AlphaCompare alphaCompare;
  std::array<IndStage, MaxIndStages> indStages{};
  u32 numIndStages = 0;

  bool operator==(const ShaderConfig& rhs) const { return memcmp(this, &rhs, sizeof(*this)) == 0; }
};
static_assert(std::has_unique_object_representations_v<ShaderConfig>);

struct PipelineConfig;
struct PipelineOptions;

struct GXBindGroups {
  gfx::BindGroupRef textureBindGroup;
  gfx::BindGroupRef softBindGroup;  // a soft card's depth behind (group 3, soft_cards.hpp); 0 for every other draw
};
// Output info from shader generation
struct ShaderInfo {
  std::bitset<MaxTexCoord> sampledTexCoords;
  std::bitset<MaxTextures> sampledTextures;
  std::bitset<MaxKColors> sampledKColors;
  std::bitset<MaxColorChannels / 2> sampledColorChannels;
  std::bitset<MaxTevRegs> loadsTevReg;
  std::bitset<MaxTevRegs> writesTevReg;
  std::bitset<MaxPTTexMtx> usesPTTexMtx;
  std::bitset<MaxVtxAttr> indexAttr;
  std::bitset<MaxIndStages> usedIndStages;
  std::bitset<MaxTextures> sampledIndTextures;
  std::bitset<MaxIndTexMtxs> usedIndTexMtxs;
  u32 uniformSize = 0;
  u32 kcolorAt = 0, texBiasAt = 0, gbAt = 0, texScaleAt = 0;  // (shader_info.cpp uniform_offsets)
  u8 tgData = 0;  // THE KEY's DATA (fzr/form_key.hpp data_slots): bit i, slot i's matrix / post / normalize are the block's members
  bool usesData = false;  // THE KEY's DATA vec4 (gen_data: texgen normalize bits, fog type, the alpha references) is in the block
  bool usesProg = false;  // (render1 step 10, the families: fzr/form_key.hpp) the draw's Program words (26 vec4u) follow the Data vec4
  bool usesFog : 1 = false;
  bool lightingEnabled : 1 = false;
  u8 lineMode : 2 = 0;
  u8 softCard : 2 = 0;
};
struct BindGroupRanges {
  std::array<gfx::Range, MaxIndexAttr> vaRanges{};
};
void populate_pipeline_config(PipelineConfig& config, GXPrimitive primitive, GXVtxFmt fmt) noexcept;
// Per-pixel lighting (the host's Graphics row, AURORA_FEATURE_PPL: AURORA_PPL=1 in the environment at the start,
// aurora_present_per_pixel_lighting while running; look_keys.hpp per_pixel_applies): whether the draws' keys carry it now.
// Set on Aurora's thread between two frames (aurora_present.cpp apply_ppl, after its pipelines were made ahead); read anywhere.
bool ppl_on() noexcept;
void set_ppl(bool on) noexcept;
// The same draw's key in the rays' look (look::rays()) while they are asked on and not shown yet, from the same state: the pipelines
// the first frames with the rays will draw, compiled ahead (pipeline_cache.hpp shadow_look_key)
void populate_pipeline_config_rays(PipelineConfig& config, GXPrimitive primitive, GXVtxFmt fmt) noexcept;
// a form's fixed state for `config` on `layout` (blend, depth, stencil, targets) with its text, told to the Vulkan backend by `vkId`
void tell_pipeline(const PipelineConfig& config, const gfx::RenderTargetLayout& layout, const PipelineOptions& options,
                   const char* label, const std::string& text, const void* vkId) noexcept;
// THE GENERATOR's FORM (fzr/gen_source.cpp; fzr's model engine, lib/fzr/gen.hpp): a GLSL text for a FAMILY's ShaderConfig (the
// only kind it writes: form_key.hpp canon), its `ubuf` values read from the draw's RECORD in a storage array by the instance, its
// textures through the head's gen_tex, its vertices from the head's vertex bytes. `head` (in): the GLSL before the text's own
// declarations (top-level declarations at the first column: fzr/text.hpp stages). It must declare:
//   uint gen_base(uint inst)                      the record's first vec4 for an instance
//   vec4 gen_rd(uint i)                           vec4 i of the storage array the records are in
//   buffer `uint vbuf[]`                          the vertex bytes (GX's own, big-endian; a vertex at the record's start word
//                                                 + index x ShaderConfig::vtxStride), visible to the vertex stage (with ask
//                                                 VertexIn not read: the attributes are the vertex input's)
//   vec4 gen_tex(uint map, uint word, uint place, vec2 uv, float bias)   a map's texel (its record word, its sampler's place)
//   vec4 gen_clip(uint inst, vec3 pos)            the clip position of a model-space point (no matrix index)
//   vec4 gen_clip_view(uint inst, vec3 mv)        of a view-space point (matrix-indexed vertices)
//   vec4 gen_prev(uint inst, vec3 pos, vec3 mv, vec4 clip)   its clip position in the picture before
//   vec4 gen_motion(vec4 cur, vec4 prev, uint inst)          the motion attachment's value
// The record (vec4s): 0 = u32 (vertex bytes' start, current position-matrix index, the 8 maps' sampler places 4 bits each,
// spare: the engine's); 1-2 = the 8 maps' texture words; with IndexedAttrs 3-5 = the arrays' starts (Immediate's
// array_start0-2); then blockVec4 vec4s: the uniform block of the config's ShaderInfo as build_uniform lays it out
// (shader_info.hpp uniform_block: the same bytes).
struct GenForm {
  enum : u32 {
    Lines = 1,          // a line / point config: a line's instance is the line; a form only with ask LineHead (else empty)
    MatrixIndexed = 2,  // per-vertex position / normal matrix indices: drawn through gen_clip_view
    RangeFog = 4,       // range-adjusted fog: the factor computed at the pixel from the record's Fog (the GX table's formula)
    SoftCard = 8,       // (no form: a soft card reads the depth behind) empty
    Layout = 16,        // (the struct's layout is not build_uniform's, or an unknown member: a fault) empty
    IndexedAttrs = 32,  // indexed vertex attributes: the record's head is 6 vec4s
    Compact = 64,       // the record's block holds only the matrices the form reads (below)
  };
  // what the caller asks (in)
  enum : u32 {
    OwnClip = 1,   // the clip position, the place before and the motion are the GX path's own lines from the RECORD's own
                   // proj / gb_prev_proj / gb_id (no gen_clip / gen_clip_view / gen_prev / gen_motion asked of the head): a draw
                   // of the frame's own vertices (the immediate route, our menu, the sweep)
    LineHead = 2,  // a line / point config gets a form: the head gives `uint gen_line(uint inst)` (which line or point of
                   // its draw an instance is; gen_base(inst) its draw's record); the GX path's own expansion, the record's proj
    Whole = 4,     // the block whole (no Compact): the record's block is build_uniform's block byte for byte
    FogData = 8,   // THE FOG TYPE IS DATA: the caller gives the config with fogType = GX_FOG_PERSP_LIN whatever the draw's
                   // is (so the Fog member is in the block: one form for every fog type, none included) and the draw's own
                   // type (GXFogType, 0 none) in the low 4 bits of the record head's word 3; the form picks the curve there
    OwnArrays = 16,  // indexed attributes read the head's own buffer `uint abuf[]` (the frame's arrays, as the
                     // GX path binds them) at the record's array starts, not the vertex bytes `vbuf`: a client that draws
                     // the frame's own vertices with its arrays where the GX path put them (the immediate route)
    BlendData = 32,  // THE BLEND MODE IS DATA (with FogData; gen.cpp shape_form sets it for a config gx::blend_class takes): the
                     // record head's word 3 bits 4-5 the class (0 opaque, 1 SA/ISA, 2 ONE/ONE, 3 SA/ONE), bit 6 the fixed
                     // destination alpha written; where the layout allows dual source (DstAlphaMode::BlendData) the form's
                     // pipeline is one for every class (gen.cpp make: shared), elsewhere the class's own as before
    // (render1-vk69, what-made-it-run.md 5.1c) THE CONSTANT BLOCK: the members whose every value is the WAY's (a function of the
    // draw's key alone: the Program words `prog`, the key's data `gen_data`) are read from a second base, `gen_c` (the head's
    // gen_cbase(inst): a block made once a way and kept), not from the draw's record; each texgen data slot's matrix
    // (`tg{i}_mtx` / `tg{i}_post`, which the key's data names: the identity, a position or a texture matrix) through a place
    // word in that block (bit 31: in the block at the low 16 bits; else in the record at gen_u + the word): the way decides
    // where (an identity is the way's constant, a matrix moves with the draw). crec / tgAt / constPlaces below
    ConstBlock = 64,
    VertexIn = 128,   // THE VERTICES BAKED (render1-vk61; fzr geom.hpp "THE BAKED VERTICES"): a triangle config's attributes come
                     // from the fixed vertex input (`fzr_a_*`, locations 0-14, the draw's own layout set by the walk), the
                     // mesh's stream made once at its first draw: native, each attribute 4-byte aligned, the components as the
                     // list holds them; the V words still say each one's form (none, count, fraction bits, colour format): the
                     // same arithmetic as the storage decode, with no `vbuf` read and no byte swap (gen.cpp: every engine form)
    // (render1-vk110) THE HDR HUD's TWIN IS A VALUE (what-made-it-run.md 10.L, 10.M fifth session): the head gives `uint gen_twin()`,
    // the draw's twin word (fzr/imm_forms.hpp TwinKind; the immediate head reads it from the draw's camera record). The fragment
    // ends with the twin's tail under it: 0 the draw as it is; k != 0 its twin of kind k, white where the draw's coverage by kind k
    // is past 0.02 (the blender's input, before a fixed destination alpha), discarded elsewhere. The twin's blend (MIN on the
    // colour), masks and depth are the draw's dynamic state (vk/pipelines.hpp twin_of): a twin and its draw are ONE pipeline. Every
    // immediate form asks it (imm_forms make_gx): the head's contract, not a variant
    TwinWord = 1u << 24,
  };
  std::string_view head;
  u32 headVec4 = 0, blockVec4 = 0;
  u32 maps = 0;   // bit n: GX map n is sampled
  u32 flags = 0;
  u32 ask = 0;
  // THE RECORD'S BLOCK (out): vec4 i of the record's block is vec4 `rec[i] & 0xFFFFFF` of the GX uniform block (build_uniform's
  // layout for the form's ShaderInfo), plus 3 x the draw's current position-matrix index where bit 31 is set. With Compact a
  // matrix array (postex_mtx: 10 position + 10 texture matrices; nrm_mtx: 10; postmtx: 20) holds only the matrices the form
  // reads, found from the very reads the generator wrote: `[in_pnmtxidx]` of a mesh without matrix indices = the draw's
  // current one, a constant index = that one (`mtxSlots` in all); an array a form indexes per vertex stays whole. Without
  // Compact (ask Whole) rec[i] == i. blockVec4 == rec.size().
  std::vector<u32> rec;
  u32 mtxSlots = 0;
  // (ConstBlock) THE CONSTANT BLOCK's form part: `constPlaces` vec4s of place words (4 when the form reads a texgen data slot, else 0),
  // then vec4 constPlaces + i holds the GX block's vec4 crec[i] (the way's members); tgAt[2 x slot + (0 mtx, 1 post)]: the GX vec4 of
  // that slot matrix's first row (UINT32_MAX: the form reads none). The way's block is constPlaces + crec.size() vec4s and then the
  // slot matrices it holds; the record's block is rec, then the slot matrices that move (the way's copy list places them)
  std::vector<u32> crec;
  u32 constPlaces = 0;
  std::array<u32, 16> tgAt{};
  // (render1-vk73, ConstBlock too) THE SCENE TIER: the members the scene's set-up writes and no draw does, `proj` (GXSetProjection) and
  // `lights` (the XF light memory, GXLoadLightObj), are read from a third base, `gen_s` (the head's gen_sbase(inst): ONE block per
  // scene version in fzr gen.hpp kSceneVec4's layout), not from the record; `sceneVec4`: the block's vec4s the form reads (4, 44 lit)
  u32 sceneVec4 = 0;
};
std::string build_shader_source(const ShaderConfig& config, DstAlphaMode dstAlphaMode,
                                uint32_t normalAttachment = UINT32_MAX, uint32_t gbufferAttachment = UINT32_MAX,
                                uint32_t motionAttachment = UINT32_MAX, bool alphaCoverage = false, GenForm* gen = nullptr) noexcept;
// alphaCoverage: the alpha compare at each sample, by the fragment's sample mask (pipeline.cpp alpha_coverage)
// the source for this layout (its attachments), and its hash
std::string build_shader_source(const ShaderConfig& config, const gfx::RenderTargetLayout& layout, DstAlphaMode dstAlphaMode,
                                bool alphaCoverage, u64* hashOut, GenForm* gen = nullptr) noexcept;
void bind_memo_counts(u64 out[10]) noexcept;  // (AURORA_PART_STATS: the bind memo's hits, misses, bind groups made)
GXBindGroups build_bind_groups(const ShaderInfo& info) noexcept;

u8 comp_type_size(GXAttr attr, GXCompType type) noexcept;
u8 comp_cnt_count(GXAttr attr, GXCompCnt cnt) noexcept;

constexpr bool efb_has_alpha(GXPixelFmt format) noexcept { return format == GX_PF_RGBA6_Z24; }
} // namespace aurora::gx
