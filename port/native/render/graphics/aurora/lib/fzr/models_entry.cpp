// fzr models, THE ENTRIES (models_entry.hpp; render1-vk86, stage 1 rule 6)
#include "models_entry.hpp"

#include "form_key.hpp"
#include "gma.hpp"
#include "shadow.hpp"
#include "../gfx/hash.hpp"
#include "../gx/gx.hpp"
#include "../vk/gx_buffers.hpp"
#include "../vk/sets.hpp"
#include "../vk/table.hpp"
#include "../vk/textures.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>

namespace aurora::fzr::models {
namespace {
inline uint32_t rg(uint32_t v, uint32_t n, uint32_t at) noexcept { return v >> at & ((1u << n) - 1u); }
inline float fl(uint32_t bits) noexcept {
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}
inline uint32_t be32(const uint8_t* p) noexcept { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
inline void colour(float* d, uint32_t c) noexcept {
  d[0] = float(c >> 24 & 0xFFu) / 255.f, d[1] = float(c >> 16 & 0xFFu) / 255.f, d[2] = float(c >> 8 & 0xFFu) / 255.f, d[3] = float(c & 0xFFu) / 255.f;
}
inline float fog_float(uint32_t v) noexcept { return fl(rg(v, 1, 19) << 31 | rg(v, 8, 11) << 23 | rg(v, 11, 0) << 12); }
constexpr float kIdentity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
constexpr float kZero4[4] = {};

// THE ENTRIES, by their key's bytes (the render worker's). (render1-vk87, main's ruling) AN ENTRY IS KEYED BY SHAPE, NEVER BY VALUES:
// the key holds only what decides the program's form and pipeline: the meshes, the STATE words values_of reads into the set-up's
// choices (kChoice), the scene alpha's side of 1, the fog unit's switch and type, the GX words of the pipeline (the swap tables, the
// colour and depth modes, the pixel format, genMode), the VIEW fog's type and range switch. What moves without changing the form (the
// scene colour, the header's colours, K1 / K2 / K3, the highlight's scale, the fog's colour and distances, the scroll and eye words)
// is not in it: the colours are made per row by their rule (gma::live_colour, Entry::List::Patch from 2), the rest per row or view
constexpr uint8_t kChoice[] = {0, 1, 5, 6, 7, 8, 9, 13, 17, 18, 20, 22};
// (render1-vk93, 10.K) THE STATE's SHAPE, once a STATE record (state_shape): its words above as a number; the VIEW's (view_shape) its
// fog's type and range switch. An entry's key is then (the meshes, the two numbers): the same classes as the words, no words a row
struct ShapeKey {
  uint32_t st[sizeof kChoice];
  uint32_t gx[13];  // (STATE [116..129))
  uint32_t sceneOpaque, fogType, pad;
  uint64_t hookShape;  // (render1-vk90) the hooks' block's shape (hook_shape; 0 none)
};
static_assert(std::has_unique_object_representations_v<ShapeKey>);
struct Key {
  const kit::MeshKit* geo;
  const kit::MeshKit* mat;
  uint32_t ss, vs;
};
static_assert(std::has_unique_object_representations_v<Key>);
struct Held {
  Key key;
  Entry e;
};
std::unordered_map<uint64_t, kit::Places> g_hookPlaces;  // (render1-vk90: the stream thread's pages for hooked meshes, from the events)
std::unordered_map<uint64_t, std::shared_ptr<const kit::Tex>> g_loose;  // (render1-vk90: the hooks' textures, from the events)
const kit::Tex* loose_of(const HookView& h, uint32_t slot) noexcept {
  if (slot >= h.nTex)
    return nullptr;
  const auto it = g_loose.find(kit::loose_key(h.tex + 9 * slot));
  return it != g_loose.end() ? it->second.get() : nullptr;
}
// (render1-vk93, 10.K) THE TEXTURES' SLOTS in the texture table (vk/table.hpp), by their live object: taken at a texture's first sight
// (an entry's make, a hook's prepared record), its view put there when it is ready or bound again (slots_refresh, once a frame),
// given back with its kit (a loose texture's never: it is every kit's)
struct TexSlot {
  const kit::Live* live = nullptr;
  uint32_t serial = 0;
  uint64_t view = 0;
  bool listed = false;  // (render1-vk114: in g_notReady)
};
std::vector<TexSlot> g_texSlots;
std::unordered_map<const kit::Live*, uint32_t> g_slotOf;
uint64_t g_noSlot = 0;
std::vector<uint32_t> g_notReady;  // (render1-vk114: the slots whose view was not ready when put: entries_walk asks them again)
std::vector<std::shared_ptr<const kit::Tex>> g_gone[2];  // (render1-vk114: [0] this frame's events, [1] the frame before's)
void slot_view(uint32_t at) noexcept {
  TexSlot& t = g_texSlots[at];
  t.serial = t.live->serial.load(std::memory_order_acquire);
  t.view = vk::tex::view_of(t.live->view.load(std::memory_order_acquire));
  vk::table::put(at, t.view);
  if (t.view == 0 && !t.listed)
    t.listed = true, g_notReady.push_back(at);
}
uint32_t slot_of(const kit::Live* l) noexcept {
  if (const auto it = g_slotOf.find(l); it != g_slotOf.end())
    return it->second;
  const uint32_t at = vk::table::take();
  if (at == UINT32_MAX)
    return ++g_noSlot, 0u;
  if (at >= g_texSlots.size())
    g_texSlots.resize(std::max<size_t>(at + 1, g_texSlots.size() * 2));
  g_texSlots[at].live = l, g_slotOf.emplace(l, at);
  slot_view(at);
  return at;
}
std::unordered_map<uint64_t, std::vector<std::unique_ptr<Held>>> g_entries;
std::unordered_map<uint64_t, std::vector<std::pair<ShapeKey, uint32_t>>> g_shapes;
uint32_t g_shapeCount = 0;
struct Counts {
  uint64_t made = 0, madeNow = 0, failed = 0, lists = 0, texNotPorted = 0, postNotPorted = 0, stitchedMtx = 0, finds = 0, shapes = 0, prepared = 0;
} g_n;
std::unordered_map<const char*, uint64_t> g_why;
uint64_t g_frameNow = 0;
bool g_clockOn = false;
double g_texmtxMs = 0;
inline double clock_ms() noexcept { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
// the material records a row's colours are made from: the kit's, with the mesh header's colour words as they are now (the colour hooks
// rewrite them) unless the row is a batched run's (its first mesh's set-up)
void colours_of(const Row& r, material::Records& rec) noexcept {
  if ((r.flags & 2u) == 0)
    rec.matColor = be32(r.hdr), rec.ambColor = be32(r.hdr + 4), rec.specColor = be32(r.hdr + 8), rec.alpha = r.hdr[13];
}
// (render1-vk93) the same into records kept for an entry (a batched run's row: the kit's own colours)
void colours_into(const Row& r, const material::Records& kit, material::Records& rec) noexcept {
  if ((r.flags & 2u) == 0)
    colours_of(r, rec);
  else
    rec.matColor = kit.matColor, rec.ambColor = kit.ambColor, rec.specColor = kit.specColor, rec.alpha = kit.alpha;
}
// the game's globals the set-up reads, from the STATE record's words (gfx_fzr_geom.c's head comment: lbl_801A6D40 + 4 i at [i])
}  // namespace
HookView hook_of(const uint32_t* s) noexcept {
  HookView h;
  const uint32_t n = s[kStateWords];
  const uint32_t* w = s + kStateWords + 1;
  if (n < 5)
    return h;
  const uint32_t need = 5 + 9 * w[1] + 12 * w[2] + 7 * w[3] + w[4];
  if (need > n)
    return h;
  h.hook = w[0], h.nTex = w[1], h.nMtx = w[2], h.nInd = w[3], h.nSt = w[4];
  h.tex = w + 5, h.mtx = h.tex + 9 * h.nTex, h.ind = h.mtx + 12 * h.nMtx, h.st = h.ind + 7 * h.nInd;
  return h;
}
uint64_t hook_shape(const HookView& h) noexcept {
  if (h.hook == 0)
    return 0;
  uint64_t k = xxh3_hash_s(h.st, size_t{h.nSt} * 4, h.hook);
  for (uint32_t i = 0; i < h.nTex; ++i)
    k = xxh3_hash_s(h.tex + 9 * i + 1, 12, k);
  return k | 1u;
}
gma::Values values_of(const uint32_t* w, const Row& r, uint8_t meshCode) noexcept {
  gma::Values v;
  v.meshCode = meshCode;
  if (const HookView h = hook_of(w); h.hook != 0) {  // (render1-vk90) the hooks' block: the structure; its textures by slot
    if (h.hook == gma::kHookHaze && h.nSt >= 1) {
      v.hookSel = static_cast<int32_t>(h.st[0]);
      if (v.hookSel >= 0)
        v.hookTex = gma::kHookTex0, v.hookFrame = gma::kHookTex0 + 1;
    } else if (h.hook == gma::kHookCas && h.nSt * 4 >= sizeof v.cas) {
      std::memcpy(v.cas, h.st, sizeof v.cas);
      for (uint32_t k = 0; k < 14; ++k) {  // (the palette table: the block's textures 0..13)
        const uint32_t a = gma::kHookTex0 + k;
        v.cas[240 + 4 * k] = uint8_t(a >> 24), v.cas[241 + 4 * k] = uint8_t(a >> 16), v.cas[242 + 4 * k] = uint8_t(a >> 8), v.cas[243 + 4 * k] = uint8_t(a);
      }
    }
  }
  v.matHook = w[0], v.reflRaster = w[1], v.indScale = fl(w[3]), v.indK = w[4], v.indOn = w[5], v.forceSimple = w[6];
  v.blendDstOv = static_cast<int32_t>(w[7]), v.blendSrcOv = static_cast<int32_t>(w[8]), v.attnFn = w[9];
  v.specScale[0] = fl(w[12]), v.specScale[1] = fl(w[11]), v.specScale[2] = fl(w[10]);
  v.lightMask = w[13], v.k3 = w[15], v.k2 = w[16], v.k3On = w[17], v.k2On = w[18];
  v.meshHook = (r.flags & 4u) != 0 ? w[20] : 0u;  // (lbl_801A6D90: the row drawn under a mesh hook, its material the hook's)
  v.batch = 0;  // (a batched run's rows draw with its first mesh's set-up, which ran with none: fn_80077E0C)
  v.cullBase = w[22];
  for (uint32_t i = 0; i < 4; ++i)
    v.scene[i] = fl(w[23 + i]);
  v.fogType = w[30 + 3], v.fogUnit = w[30 + 11] & 1u;
  const uint32_t ms = r.model[0];
  v.modelSpec[0] = uint8_t(ms >> 24), v.modelSpec[1] = uint8_t(ms >> 16), v.modelSpec[2] = uint8_t(ms >> 8), v.modelSpec[3] = uint8_t(ms);
  return v;
}
namespace {
// THE PIPELINE's KEY of a list (as the deleted row.cpp key_of had it): the set-up's ShaderConfig, the fog's type and range, the blend from
// the set-up, the depth from the zmode word, the masks from cmode0, the fixed destination alpha from cmode1, the pixel format from
// peCtrl, the cull from fn_80078D60's value for the list (the API's cull is the hardware's with front and back swapped)
void config_of(const gma::Out& o, gx::ShaderConfig c, const uint32_t* s, const ViewVals& v, uint32_t which, gx::PipelineConfig& key) noexcept {
  for (uint32_t j = 0; j < 4; ++j) {  // (the swap tables, BP 0xF6 .. 0xFD as GXData keeps them)
    const uint32_t a = s[116 + 2 * j], b = s[117 + 2 * j];
    c.tevSwapTable[j].red = static_cast<GXTevColorChan>(rg(a, 2, 0)), c.tevSwapTable[j].green = static_cast<GXTevColorChan>(rg(a, 2, 2));
    c.tevSwapTable[j].blue = static_cast<GXTevColorChan>(rg(b, 2, 0)), c.tevSwapTable[j].alpha = static_cast<GXTevColorChan>(rg(b, 2, 2));
  }
  if (o.fixed.fogSet)
    c.fogType = o.fixed.fogType;
  else
    c.fogType = v.fog3 != 0 ? static_cast<uint8_t>(rg(v.fog3, 3, 21) | rg(v.fog3, 1, 20) << 3) : uint8_t{GX_FOG_NONE};
  c.fogRangeEnabled = v.fogR != 0 ? rg(v.fogR, 1, 10) : 0;
  const uint32_t cm0 = s[124], cm1 = s[125], zm = s[126], pe = s[127];
  const prog::Fixed& fx = o.fixed;
  const bool hasAlpha = rg(pe, 3, 0) == 1;  // (GX_PF_RGBA6_Z24)
  const bool alphaUpdate = hasAlpha && rg(cm0, 1, 4) != 0;
  const auto factor = [hasAlpha](uint32_t f) {
    if (!hasAlpha && f == GX_BL_DSTALPHA)
      return GX_BL_ONE;
    if (!hasAlpha && f == GX_BL_INVDSTALPHA)
      return GX_BL_ZERO;
    return static_cast<GXBlendFactor>(f);
  };
  const auto mode = static_cast<GXBlendMode>(fx.blendMode);
  if (mode == GX_BM_LOGIC)
    c.logicOutput = fx.logicOp == GX_LO_INV || fx.logicOp == GX_LO_SET ? 1 : fx.logicOp == GX_LO_INVCOPY ? 2 : 0;
  const uint8_t hw = o.cullList[which & 1u];
  key = {};
  key.shaderConfig = c;
  key.depthFunc = static_cast<GXCompare>(rg(zm, 3, 1));
  key.cullMode = hw == GX_CULL_FRONT ? GX_CULL_BACK : hw == GX_CULL_BACK ? GX_CULL_FRONT : static_cast<GXCullMode>(hw);
  key.blendMode = mode;
  key.blendFacSrc = factor(fx.blendSrc), key.blendFacDst = factor(fx.blendDst);
  key.blendOp = static_cast<GXLogicOp>(fx.logicOp);
  key.dstAlpha = alphaUpdate && rg(cm1, 1, 8) != 0 ? rg(cm1, 8, 0) : UINT32_MAX;
  key.polygonOffsetBits = key.polygonOffsetScaleBits = key.polygonOffsetClampBits = 0;
  key.depthCompare = rg(zm, 1, 0) != 0, key.depthUpdate = rg(zm, 1, 4) != 0;
  key.alphaUpdate = alphaUpdate, key.colorUpdate = rg(cm0, 1, 3) != 0;
}
// THE ENTRY's OWN VALUES (once): the members that are the same for every row of the entry
struct Own {
  float konst[4][4], tevReg[4][4], chanAmb[4][4], chanMat[4][4], sizeBias[8][4], texScale[8][4];
  uint32_t lightMask[4], data[4];
  const uint32_t* prog = nullptr;
};
void own_of(const gma::Out& o, const gx::ShaderConfig& sc, const kit::MeshKit& mat, const form_key::Data& kd, const gx::PipelineConfig& cfg,
            const kit::Tex* const hookTex[8], Own& w) noexcept {
  std::memset(&w, 0, sizeof w);
  for (uint32_t i = 0; i < 4; ++i) {
    colour(w.konst[i], o.block.konst[i]), colour(w.tevReg[i], o.block.tevReg[i]);
    colour(w.chanAmb[i], o.block.chanAmb[i & 1u]), colour(w.chanMat[i], o.block.chanMat[i & 1u]);
    w.lightMask[i] = o.block.lightMask[i];
  }
  for (uint32_t n = 0; n < 8; ++n)
    if (const kit::Tex* t = hookTex[n] != nullptr ? hookTex[n] : kit::tex_of(mat, o.texObj[n]))
      std::memcpy(w.sizeBias[n], t->sizeBias, 16);
  for (uint32_t s = 0; s < sc.tevStageCount && s < sc.tevStages.size(); ++s) {  // (a coordinate's scale: its map's size, as the SDK sets it)
    const uint32_t coord = sc.tevStages[s].texCoordId, map = sc.tevStages[s].texMapId;
    if (coord < 8 && map < 8 && w.texScale[coord][0] == 0.f)
      w.texScale[coord][0] = w.sizeBias[map][0], w.texScale[coord][1] = w.sizeBias[map][1];
  }
  w.data[0] = kd.tgNorm, w.data[1] = kd.fogType | kd.blend, w.data[2] = kd.alphaRef[0], w.data[3] = kd.alphaRef[1];
  w.prog = rec::program_of(cfg);
}
// a member's vec4 that the entry knows (null: the row's or the view's)
const float* own_value(const Own& w, const gen::Place& p) noexcept {
  using M = gen::Member;
  const uint32_t i = p.index < 8 ? p.index : 0;
  switch (static_cast<M>(p.member)) {
  case M::TevReg: return w.tevReg[i & 3u];
  case M::Konst: return w.konst[i & 3u];
  case M::ChanAmb: return w.chanAmb[i & 3u];
  case M::ChanMat: return w.chanMat[i & 3u];
  case M::LightMask: return reinterpret_cast<const float*>(w.lightMask);
  case M::SizeBias: return w.sizeBias[i];
  case M::TexScale: return w.texScale[i];
  case M::Data: return reinterpret_cast<const float*>(w.data);
  case M::Prog: return w.prog != nullptr ? reinterpret_cast<const float*>(w.prog + 4u * p.sub) : kZero4;
  case M::Line:
  case M::Ident: return kZero4;  // (no line; no identity words yet)
  default: return nullptr;
  }
}
bool from_view(uint8_t m) noexcept {
  using M = gen::Member;
  const auto x = static_cast<M>(m);
  return x == M::Proj || x == M::PrevProj || x == M::Lights || x == M::Fog || x == M::Viewport;
}
// a slot matrix the key's data names: identity (the constant block's), else the row's (0)
bool slot_identity(uint32_t idx, bool post) noexcept {
  if (post)
    return !(idx >= GX_PTTEXMTX0 && idx <= GX_PTTEXMTX19 && (idx - GX_PTTEXMTX0) % 3u == 0);
  if (idx < GX_TEXMTX0)
    return idx % 3u != 0;
  return !(idx <= GX_TEXMTX9 && (idx - GX_TEXMTX0) % 3u == 0);
}
// the rule a member's vec4 moves by (gma::Live; Fixed: the entry's own)
gma::Src live_of(const gma::Live& lv, const gen::Place& p) noexcept {
  using M = gen::Member;
  switch (static_cast<M>(p.member)) {
  case M::TevReg: return lv.tevReg[p.index & 3u];
  case M::Konst: return lv.konst[p.index & 3u];
  case M::ChanAmb: return lv.chanAmb[p.index & 1u];
  case M::ChanMat: return lv.chanMat[p.index & 1u];
  default: return gma::Src::Fixed;
  }
}
// (render1-vk93, 10.K) WHAT THE ROW ALONE DECIDES: a texture matrix the one ported function makes from the row's mtxA or its eye
// (TEXMTX 0 and 5, PTTEXMTX 0..2), not a hook's
bool tex_by_row(const Entry& e, uint32_t i) noexcept { return (i == 0 || i == 5) && e.hookTexMtx[i] == 0; }
bool post_by_row(const Entry& e, uint32_t i) noexcept { return i <= 2 && e.hookPost[i] == 0; }
// a member the row decides (its matrices, the texture matrices above, a colour that moves); every other one is the same for
// every row of the entry under one STATE and VIEW (the prepared record's)
bool by_row(const Entry& e, const Entry::List::Patch& p) noexcept {
  using M = gen::Member;
  if (p.from == 2)
    return true;
  if (p.from == 1)
    return false;
  switch (static_cast<M>(p.member)) {
  case M::PnPos:
  case M::PnNrm: return true;
  case M::TexMtx: return tex_by_row(e, p.index % 10u);
  case M::PtTexMtx: return post_by_row(e, p.index % 20u);
  case M::TgMtx: return p.index < GX_TEXMTX0 || tex_by_row(e, (p.index - GX_TEXMTX0) / 3u % 10u);
  case M::TgPost: return post_by_row(e, (p.index - GX_PTTEXMTX0) / 3u % 20u);
  default: return false;
  }
}
// `perVertex`: the vertices carry texture matrix indices (GX_VA_TEX0MTXIDX ..): every matrix of the array may be read
const char* list_make(const Entry& e, Entry::List& L, const gen::Form& f, const form_key::Data& kd, const Own& w, const gma::Live& lv,
                      uint32_t places, bool perVertex) noexcept {
  // THE MATRICES A TEXGEN NAMES (render1-vk90): a form that reads its matrices by index holds the whole array in the record; a
  // member no texgen names (and no vertex index reaches) is never read: identity in the template, not asked of the row
  uint32_t namedTex = perVertex ? ~0u : 0u, namedPost = 0;
  for (uint32_t q = 0; q < 8; ++q) {
    if (kd.tgMtx[q] >= GX_TEXMTX0 && kd.tgMtx[q] <= GX_TEXMTX9 && (kd.tgMtx[q] - GX_TEXMTX0) % 3u == 0)
      namedTex |= 1u << ((kd.tgMtx[q] - GX_TEXMTX0) / 3u);
    if (kd.tgPost[q] >= GX_PTTEXMTX0 && kd.tgPost[q] <= GX_PTTEXMTX19 && (kd.tgPost[q] - GX_PTTEXMTX0) % 3u == 0)
      namedPost |= 1u << ((kd.tgPost[q] - GX_PTTEXMTX0) / 3u);
  }
  gen::Plan plan;
  if (!gen::plan_of(f, plan))
    return "a record vec4 no member names";
  const uint32_t rec = static_cast<uint32_t>(plan.rec.size()), cst = static_cast<uint32_t>(plan.cst.size());
  uint32_t rAt = rec, cAt = plan.constPlaces + cst;
  uint32_t place[16] = {};
  bool fixed[16] = {};
  for (uint32_t q = 0; q < 16; ++q) {
    if (plan.tg[q] == 0)
      continue;
    fixed[q] = slot_identity((q & 1u) != 0 ? kd.tgPost[q / 2] : kd.tgMtx[q / 2], (q & 1u) != 0);
    place[q] = fixed[q] ? 0x80000000u | cAt : rAt;
    (fixed[q] ? cAt : rAt) += 3;
  }
  L.recVec4 = plan.headVec4 + rAt, L.constVec4 = cAt;
  L.tmpl.assign(size_t{L.recVec4} * 4, 0.f), L.cblock.assign(size_t{L.constVec4} * 4, 0.f);
  // (the baked layout's descriptor's place: gpu-1 piece 2, geom.hpp; the current matrix 0; the samplers' places)
  const uint32_t head[4] = {L.l->lay, 0u, places, plan.word3};
  std::memcpy(L.tmpl.data(), head, 16);
  float* blk = L.tmpl.data() + size_t{plan.headVec4} * 4;
  for (uint32_t i = 0; i < rec; ++i) {
    const gen::Place& p = plan.rec[i];
    if (const gma::Src src = live_of(lv, p); src != gma::Src::Fixed) {  // (a colour that moves: made per row by its rule)
      L.patches.push_back({static_cast<uint16_t>(plan.headVec4 + i), p.member, p.index, static_cast<uint8_t>(src), 2});
      L.live = true;
      continue;
    }
    if (const float* v = own_value(w, p)) {
      std::memcpy(blk + 4 * i, v, 16);
      continue;
    }
    using M = gen::Member;
    const auto m = static_cast<M>(p.member);
    if ((m == M::TexMtx && (namedTex >> p.index & 1u) == 0) || (m == M::PtTexMtx && (namedPost >> p.index & 1u) == 0)) {
      std::memcpy(blk + 4 * i, kIdentity + 4 * (p.sub % 3u), 16);
      continue;
    }
    if (m == M::TexMtx)
      L.wantTex |= 1u << p.index;
    else if (m == M::PtTexMtx)
      L.wantPost |= 1u << p.index;
    else if (!from_view(p.member) && m != M::PnPos && m != M::PnNrm && m != M::IndMtx)
      return "a record member the rows do not carry";
    L.patches.push_back({static_cast<uint16_t>(plan.headVec4 + i), p.member, p.index, p.sub, static_cast<uint8_t>(from_view(p.member) ? 1 : 0)});
  }
  std::memcpy(L.cblock.data(), place, std::min<size_t>(sizeof place, size_t{plan.constPlaces} * 16));
  for (uint32_t i = 0; i < cst; ++i) {
    const float* v = live_of(lv, plan.cst[i]) == gma::Src::Fixed ? own_value(w, plan.cst[i]) : nullptr;
    if (v == nullptr)
      return "a constant block member that moves";
    std::memcpy(L.cblock.data() + 4 * (plan.constPlaces + i), v, 16);
  }
  for (uint32_t q = 0; q < 16; ++q) {
    if (plan.tg[q] == 0)
      continue;
    const bool post = (q & 1u) != 0;
    const uint32_t idx = post ? kd.tgPost[q / 2] : kd.tgMtx[q / 2];
    const uint32_t at = place[q] & 0xFFFFu;
    if (fixed[q]) {
      std::memcpy(L.cblock.data() + 4 * at, kIdentity, 48);
      continue;
    }
    if (post)
      L.wantPost |= 1u << ((idx - GX_PTTEXMTX0) / 3u);
    else if (idx >= GX_TEXMTX0)
      L.wantTex |= 1u << ((idx - GX_TEXMTX0) / 3u);
    for (uint8_t s = 0; s < 3; ++s)
      L.patches.push_back({static_cast<uint16_t>(plan.headVec4 + at + s), static_cast<uint8_t>(post ? gen::Member::TgPost : gen::Member::TgMtx),
                           static_cast<uint8_t>(idx), s, 0});
  }
  // (render1-vk93) the row's own members apart: the prepared record holds the rest
  std::vector<Entry::List::Patch> all;
  all.swap(L.patches);
  for (const Entry::List::Patch& p : all)
    (by_row(e, p) ? L.rowPatches : L.patches).push_back(p);
  for (uint32_t i = 0; i < 10; ++i)
    if ((L.wantTex >> i & 1u) != 0 && tex_by_row(e, i))
      L.wantTexRow |= 1u << i;
  for (uint32_t i = 0; i < 20; ++i)
    if ((L.wantPost >> i & 1u) != 0 && post_by_row(e, i))
      L.wantPostRow |= 1u << i;
  L.live = false;
  for (const Entry::List::Patch& p : L.rowPatches)
    L.live = L.live || p.from == 2;
  return nullptr;
}
const char* entry_make(Entry& e, const Row& r, const kit::MeshKit& geo, const kit::MeshKit& mat, const uint32_t* s, const ViewVals& v) noexcept {
  e.geo = &geo, e.mat = &mat;
  if (!geo.baked || geo.lists == 0)
    return "the mesh is not baked";
  // THE MATERIAL's SHAPE FROM THE RUN's HEAD, THE VERTEX LAYOUT FROM THE MESH (render1-vk90): a batched run's rows draw with its
  // first mesh's set-up (fn_80077E0C runs fn_80075908 once), while fn_800789D8 sets each mesh's own vertex descriptor and format
  material::Records rec = mat.rec;
  rec.vtxAttrs = geo.rec.vtxAttrs, rec.modelAttrs = geo.rec.modelAttrs, rec.dlFlags = geo.rec.dlFlags;
  colours_of(r, rec);
  const gma::Values gv = values_of(s, r, mat.code);
  gma::Out out;
  gx::ShaderConfig sc{};
  const char* why = nullptr;
  if (!gma::program_from_gma(rec, mat.layerIndex, gv, out, &why, &sc))
    return why != nullptr ? why : "no program";
  if (out.notInterpreted)
    return gv.meshHook != 0 ? "a mesh hook not ported" : "no set-up for the mesh";
  e.plainWhy = (rec.renderFlags & 0x80u) != 0 ? 1u : gv.forceSimple != 0 ? 2u : rec.layerCount != 0 && out.layersSet == 0 && gv.meshHook == 0 ? 3u : 0u;  // (a mesh hook's material is its own)
  e.hookNotPorted = out.hooked ? gv.matHook : 0u;
  for (uint32_t n = 0; n < 8; ++n)
    if (const kit::Tex* t = kit::tex_of(mat, out.texObj[n]))
      e.tex[n] = t->live.get();
    else if (out.texObj[n] >= gma::kHookTex0 && out.texObj[n] - gma::kHookTex0 < 255)
      e.hookMap[n] = static_cast<uint8_t>(out.texObj[n] - gma::kHookTex0 + 1), e.hooked = true;
  std::memcpy(e.hookTexMtx, out.hookTexMtx, 10), std::memcpy(e.hookPost, out.hookPost, 20), std::memcpy(e.hookInd, out.hookInd, 3);
  for (uint32_t n = 0; n < 8; ++n)  // (render1-vk93: the texture table's slots, by GX map)
    e.slot[n] = e.tex[n] != nullptr ? slot_of(e.tex[n]) : 0u;
  e.samplers = mat.samplerSet, e.places = mat.places, e.page = mat.page;
  const kit::Tex* hookTex[8] = {};
  if (e.hooked) {  // (the hook's textures, this row's: their sizes; the sampler page with the hook's maps: the stream thread's, kit::hook_places)
    const HookView h = hook_of(s);
    for (uint32_t n = 0; n < 8; ++n)
      if (e.hookMap[n] != 0 && (hookTex[n] = loose_of(h, e.hookMap[n] - 1u)) == nullptr)
        return "a hook's texture not bound";
    const auto it = g_hookPlaces.find(places_key(mat.key, hook_shape(hook_of(s))));
    if (it == g_hookPlaces.end())
      return "a hook's sampler page not told";
    e.places = it->second.places, e.samplers = it->second.samplerSet, e.page = it->second.page;
  }
  // (the list drawn first: the mesh header's +0x13 bit 0)
  const uint32_t first = (rec.dlFlags & 1u) != 0 ? 0u : 1u;
  const kit::List* order[4];
  uint32_t n = 0;
  for (uint32_t pass = 0; pass < 2; ++pass)
    for (uint32_t d = 0; d < geo.lists; ++d)
      if (((geo.list[d].which & 1u) == first) == (pass == 0))
        order[n++] = &geo.list[d];
  for (uint32_t d = 0; d < n; ++d) {
    Entry::List& L = e.list[d];
    L.l = order[d];
    gx::PipelineConfig cfg;
    config_of(out, sc, s, v, L.l->which, cfg);
    form_key::Data kd;
    form_key::data_of(cfg, kd);
    gen::t_who = "the baked models' entries (render1-vk86)", gen::t_gameSide = true;
    L.form = gen::learn(cfg, gen::Head::Own);
    gen::t_who = nullptr, gen::t_gameSide = false;
    if (L.form == nullptr || gen::shape(*L.form).pipeline == 0)
      return "no form";
    L.pipeline = gen::shape(*L.form).pipeline;
    Own w;
    own_of(out, sc, mat, kd, cfg, hookTex, w);
    if (const char* bad = list_make(e, L, *L.form, kd, w, out.live, e.places, (rec.vtxAttrs & 0x1FEu) != 0))
      return bad;
    L.z = kd.z, L.reversed = kd.reversed;
    L.dstAlpha = cfg.alphaUpdate && cfg.dstAlpha != UINT32_MAX ? cfg.dstAlpha : UINT32_MAX;
    L.opaque = (cfg.blendMode == GX_BM_NONE || (cfg.blendMode == GX_BM_BLEND && cfg.blendFacSrc == GX_BL_ONE && cfg.blendFacDst == GX_BL_ZERO)) &&
               cfg.depthCompare && cfg.depthUpdate && (cfg.depthFunc == GX_LESS || cfg.depthFunc == GX_LEQUAL);
    ++g_n.lists;
  }
  e.lists = static_cast<uint8_t>(n);
  bool live = false;
  for (uint32_t d = 0; d < n; ++d)
    live = live || e.list[d].live;
  if (live) {  // (render1-vk93: the records a row's colours are made from, kept: the row writes only its header's colours into them)
    e.live = std::make_unique<Entry::LiveRec>();
    e.live->rec = mat.rec;
  }
  e.shared = true;  // (not a stitched pair's: its lists read other slots)
  for (uint32_t d = 0; d < n; ++d)
    e.shared = e.shared && e.list[d].l->which < 2;
  for (uint32_t d = 1; d < n; ++d)
    e.shared = e.shared && e.list[d].recVec4 == e.list[0].recVec4 && e.list[d].tmpl == e.list[0].tmpl && e.list[d].form == e.list[0].form &&
               e.list[d].patches.size() == e.list[0].patches.size() && e.list[d].rowPatches.size() == e.list[0].rowPatches.size();
  return nullptr;
}
}  // namespace

void row_of(const uint8_t* p, Row& r) noexcept {
  std::memcpy(&r.key, p, 8), std::memcpy(&r.matKey, p + 8, 8);
  uint32_t w[8];
  std::memcpy(w, p + 16, 32);
  r.mark = w[0], r.thing = w[1], r.flags = w[2], r.layerWord = w[3], r.model[0] = w[4], r.model[1] = w[5], r.model[2] = w[6], r.versions = w[7];
  std::memcpy(r.hdr, p + 48, 16);
  std::memcpy(r.m0, p + 64, 48), std::memcpy(r.nrm, p + 112, 36), std::memcpy(r.mtxA, p + 148, 48);
  std::memcpy(&r.no, p + 196, 4);
}

void view_vals(const uint32_t* w, const float scale[2], const float move[2], ViewVals& o) noexcept {
  std::memset(&o, 0, sizeof o);
  {  // the projection (GXData +0x420: its type, its six) as GXSetProjection loads it, then the depth row as the shaders read it
    float* p = o.proj;
    p[0] = fl(w[1]), p[5] = fl(w[3]), p[10] = fl(w[5]), p[11] = fl(w[6]);
    if (w[0] == 1)
      p[3] = fl(w[2]), p[7] = fl(w[4]), p[15] = 1.f;
    else
      p[2] = fl(w[2]), p[6] = fl(w[4]), p[14] = -1.f;
    const float s = gx::clip_depth_scale(p[15]);
    for (uint32_t k = 0; k < 4; ++k)
      p[8 + k] = gx::UseReversedZ ? p[8 + k] * -s : p[8 + k] * s + p[12 + k];
  }
  const float left = fl(w[7]), top = fl(w[8]), width = fl(w[9]), height = fl(w[10]);
  o.vp[0] = left * scale[0] + move[0], o.vp[1] = top * scale[1] + move[1], o.vp[2] = width * scale[0], o.vp[3] = height * scale[1];
  o.vp[4] = fl(w[11]), o.vp[5] = fl(w[12]);
  o.viewport[0] = o.vp[2], o.viewport[1] = o.vp[3], o.viewport[2] = width, o.viewport[3] = height;
  {  // the scissor (GXData +0xF8: the SU words, the SDK's offset 342 in them)
    const int32_t tp = int32_t(rg(w[15], 11, 0)) - 342, lf = int32_t(rg(w[15], 11, 12)) - 342;
    const int32_t bm = int32_t(rg(w[16], 11, 0)) - 342, rt = int32_t(rg(w[16], 11, 12)) - 342;
    o.sc[0] = int32_t(std::floor(float(lf) * scale[0] + move[0])), o.sc[1] = int32_t(std::floor(float(tp) * scale[1] + move[1]));
    o.sc[2] = int32_t(std::ceil(float(rt + 1) * scale[0] + move[0])), o.sc[3] = int32_t(std::ceil(float(bm + 1) * scale[1] + move[1]));
  }
  for (uint32_t i = 0; i < 8; ++i) {  // the XF light memory as the game loaded it (shadow.cpp values_of's decode)
    const uint32_t* l = w + 17 + 16 * i;
    float* d = o.lights[i];
    d[0] = fl(l[10]), d[1] = fl(l[11]), d[2] = fl(l[12]);
    d[4] = fl(l[13]), d[5] = fl(l[14]), d[6] = fl(l[15]);
    colour(d + 8, l[3]);
    d[12] = fl(l[4]), d[13] = fl(l[5]), d[14] = fl(l[6]);
    d[16] = fl(l[7]), d[17] = fl(l[8]), d[18] = fl(l[9]);
  }
  {  // the fog (BP 0xE8 .. 0xF2 at [145 ..]): shadow.cpp values_of's decode, then gen.cpp fog_vecs
    const uint32_t* b = w + 145;
    const uint32_t f0 = b[6], f1 = b[7], f2 = b[8], f3 = b[9], fc = b[10];
    const uint32_t type = rg(f3, 3, 21) | rg(f3, 1, 20) << 3, shift = f2 & 0x1Fu;
    o.fog3 = f3, o.fogR = b[0];
    float* f = o.fog;
    f[0] = float(rg(fc, 8, 16)) / 255.f, f[1] = float(rg(fc, 8, 8)) / 255.f, f[2] = float(rg(fc, 8, 0)) / 255.f, f[3] = 1.f;
    f[4] = (type & 8u) != 0 ? fog_float(f0) : std::ldexp(fog_float(f0), int(shift));
    f[5] = std::ldexp(float(rg(f1, 24, 0)) / 8388638.0f, int(shift) - 1);
    f[6] = fog_float(f3);
    const float centre = float(int16_t(int16_t(rg(b[0], 10, 0)) - 342));
    f[7] = ((centre - left) / std::max(width, 1.f)) * 2.f - 1.f + (o.vp[0] / std::max(o.vp[2], 1.f)) * 2.f;
    uint16_t k[10];
    for (uint32_t j = 0; j < 5; ++j)
      k[2 * j] = uint16_t(rg(b[1 + j], 12, 0)), k[2 * j + 1] = uint16_t(rg(b[1 + j], 12, 12));
    for (uint32_t i = 0; i < 10; ++i)
      f[8 + i] = float(k[(i & ~1u) | (1u - (i & 1u))]) / 64.f;
    f[18] = f[17], f[19] = f[17];
  }
}

// THE ONE PORTED FUNCTION for the rows' texture matrices (render1-vk86, render1-vk87): what the deleted body loaded, from the row's mtxA,
// the model's sphere (the kit's), the eye vector and the STATE. fn_800756B0: TEXMTX2 the scroll by lbl_801A6D78, TEXMTX7..9 by the
// switches at lbl_8019F040 +0xE0 (else lbl_8019F158 +0x20's), THE EYE VECTOR (lbl_801A3220 +0x50: mtxA x the model's centre, its z less
// the radius, when lbl_801A6D48 is set, else lbl_8019F130 +0x10; normalised). fn_80076238 / fn_8007698C: TEXMTX0 = mtxA with its
// translation zeroed; PTTEXMTX0 = the reflection's (fn_8006F120 from the origin to the eye, then the sphere map's half scale and
// offset). fn_80076790: PTTEXMTX1 / 2 = the world specular's (a look at the half way of the eye and the light lbl_8019F14C).
// fn_80074D88 (the indirect stage, render flag 0x200 with lbl_801A6D54): TEXMTX0 = mtxA whole, TEXMTX5 = its upper rows' rotation,
// PTTEXMTX3 = the distortion map's half scale, PTTEXMTX4 = the screen's (from the projection lbl_8019F008). Every other one: identity,
// counted. The console's math library (ppc_mtx.h) in float, its angles in 16-bit turns (pictures, not races)
namespace {
namespace mx {
constexpr float kTurn = 3.14159265358979f / 32768.f;
void mul(const float* a, const float* b, float* o) noexcept {  // o = a x b (3 x 4 each, the fourth row 0 0 0 1)
  float t[12];
  for (int r = 0; r < 3; ++r)
    for (int k = 0; k < 4; ++k)
      t[4 * r + k] = a[4 * r] * b[k] + a[4 * r + 1] * b[4 + k] + a[4 * r + 2] * b[8 + k] + (k == 3 ? a[4 * r + 3] : 0.f);
  std::memcpy(o, t, 48);
}
int32_t atan2s(float y, float x) noexcept { return static_cast<int16_t>(static_cast<int32_t>(std::atan2(y, x) / kTurn)); }
void rot_x(float* m, int32_t a) noexcept {  // (0x8006D890) m = the rotation about X
  const float s = std::sin(float(int16_t(a)) * kTurn), c = std::cos(float(int16_t(a)) * kTurn);
  const float r[12] = {1, 0, 0, 0, 0, c, -s, 0, 0, s, c, 0};
  std::memcpy(m, r, 48);
}
void times_rot_y(float* m, int32_t a) noexcept {  // (mathutil_mtxA_rotate_y) m = m x the rotation about Y
  const float s = std::sin(float(int16_t(a)) * kTurn), c = std::cos(float(int16_t(a)) * kTurn);
  const float r[12] = {c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0};
  mul(m, r, m);
}
float norm(float* v) noexcept {  // (0x8006D668) in place; the length (0: left as it was)
  const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (l > 0.f)
    v[0] /= l, v[1] /= l, v[2] /= l;
  return l;
}
void cross(const float* a, const float* b, float* o) noexcept {
  o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0];
}
// the sphere map's form of a view matrix (fn_80076238 / fn_80076790: row 0's translation and row 1's 0.5, row 1 turned, row 2 0 0 0 1,
// then x the scale 0.5)
void sphere(float* m) noexcept {
  m[3] = 0.5f, m[4] = -m[4], m[5] = -m[5], m[6] = -m[6], m[7] = 0.5f, m[8] = m[9] = m[10] = 0.f, m[11] = 1.f;
  for (int r = 0; r < 3; ++r)
    m[4 * r] *= 0.5f, m[4 * r + 1] *= 0.5f, m[4 * r + 2] *= 0.5f;
}
}  // namespace mx
// the eye vector (fn_800756B0's end)
void eye_of(const Row& r, const uint32_t* s, const kit::MeshKit& geo, float* e) noexcept {
  if (s[2] != 0) {  // (lbl_801A6D48)
    const float* m = r.mtxA;
    for (int i = 0; i < 3; ++i)
      e[i] = m[4 * i] * geo.centre[0] + m[4 * i + 1] * geo.centre[1] + m[4 * i + 2] * geo.centre[2] + m[4 * i + 3];
    e[2] -= geo.radius;
  } else {
    e[0] = fl(s[27]), e[1] = fl(s[28]), e[2] = fl(s[29]);
  }
  mx::norm(e);
}
}  // namespace
uint32_t texmtx(const Entry& en, const Row& r, const uint32_t* s, const kit::MeshKit& geo, bool indirect, uint32_t want, uint32_t wantPost,
                TexMtx& o) noexcept {
  uint32_t missing = 0;
  const HookView h = hook_of(s);
  const auto hooked = [&h](uint8_t slot, float* m) noexcept {  // (the hooks' block's matrix: its slot + 1)
    if (slot == 0)
      return false;
    std::memcpy(m, slot - 1u < h.nMtx ? reinterpret_cast<const float*>(h.mtx + 12 * (slot - 1u)) : kIdentity, 48);
    return true;
  };
  float e[3];
  bool eye = false;
  const auto eye_now = [&] {
    if (!eye)
      eye_of(r, s, geo, e), eye = true;
  };
  for (uint32_t i = 0; i < 10; ++i) {
    if ((want >> i & 1u) == 0)
      continue;
    float* m = o.tex[i];
    if (hooked(en.hookTexMtx[i], m)) {
    } else if (i == 0) {
      std::memcpy(m, r.mtxA, 48);
      if (!indirect)  // (fn_80074D88 loads mtxA whole, after the layers: the last load stands at the draw)
        m[3] = m[7] = m[11] = 0.f;
    } else if (i == 2)
      std::memcpy(m, s[14] != 0 ? s + 53 : s + 104, 48);
    else if (i == 5) {  // (fn_80074D88: mtxA's rows 0 and 1 with no translation, row 2 0 0 0 1)
      std::memcpy(m, r.mtxA, 48);
      m[3] = m[7] = 0.f, m[8] = m[9] = m[10] = 0.f, m[11] = 1.f;
    } else if (i >= 7)
      std::memcpy(m, s[101 + (i - 7)] != 0 ? s + 65 + 12 * (i - 7) : s + 104, 48);
    else
      std::memcpy(m, kIdentity, 48), ++missing;
  }
  for (uint32_t i = 0; i < 20; ++i) {
    if ((wantPost >> i & 1u) == 0)
      continue;
    float* m = o.post[i];
    if (hooked(en.hookPost[i], m)) {
    } else if (i == 0) {  // (fn_80076238: fn_8006F120 from lbl_8015AD1C, the origin, to the eye)
      eye_now();
      const float dx = -e[0], dy = e[1], dz = -e[2];
      mx::rot_x(m, -mx::atan2s(dy, std::sqrt(dx * dx + dz * dz)));
      mx::times_rot_y(m, -mx::atan2s(dx, dz));
      mx::sphere(m);
    } else if (i == 1 || i == 2) {  // (fn_80076790: a look from the origin toward the half way of the eye x -0.9 and the light)
      eye_now();
      float view[12];
      {
        const float l[3] = {fl(s[42]), fl(s[43]), fl(s[44])};
        float a[3], t[3], up[3], v[3], w[3], u[3];
        for (int k = 0; k < 3; ++k)
          a[k] = e[k] * -0.9f, t[k] = 0.5f * (a[k] + l[k]), up[k] = t[k] - a[k], v[k] = -t[k];
        std::memcpy(view, kIdentity, 48);  // (fn_8006F1F0: a zero length leaves mtxA the translation to the origin)
        if (mx::norm(v) != 0.f && (mx::cross(up, v, w), mx::norm(w) != 0.f) && (mx::cross(v, w, u), mx::norm(u) != 0.f)) {
          const float rt[12] = {w[0], w[1], w[2], 0, u[0], u[1], u[2], 0, v[0], v[1], v[2], 0};  // (the rigid inverse: the transpose)
          std::memcpy(view, rt, 48);
        }
      }
      if (i == 1) {
        std::memcpy(m, view, 48);
        mx::sphere(m);
      } else {
        const float a[12] = {0, 0, 0.5f, 0.5f, 0, 0, 0, 0, 0, 0, 0, 1};
        mx::mul(a, view, m);
      }
    } else if (i == 3) {  // (fn_80074D88: the distortion map's)
      const float a[12] = {0.5f, 0, 0.5f, 0, 0, 0.5f, 0.5f, 0, 0, 0, 1, 0};
      std::memcpy(m, a, 48);
    } else if (i == 4) {  // (the screen's, from the projection's x and y scale)
      const float a[12] = {0.5f * -fl(s[130]), 0, 0.5f, 0, 0, 0.5f * fl(s[132]), 0.5f, 0, 0, 0, 1, 0};
      std::memcpy(m, a, 48);
    } else
      std::memcpy(m, kIdentity, 48), ++missing;
  }
  o.have = want, o.havePost = wantPost;
  return missing;
}

uint32_t state_shape(const uint32_t* s) noexcept {
  ShapeKey k;
  std::memset(&k, 0, sizeof k);
  for (uint32_t i = 0; i < sizeof kChoice; ++i)
    k.st[i] = s[kChoice[i]];
  std::memcpy(k.gx, s + 116, sizeof k.gx);
  k.sceneOpaque = fl(s[26]) == 1.f ? 1u : 0u;
  k.fogType = (s[41] & 1u) != 0 ? 0x100u | s[33] : 0u;  // (the fog unit's switch and the type it sets: values_of's fogUnit / fogType)
  k.hookShape = hook_shape(hook_of(s));
  auto& b = g_shapes[xxh3_hash_s(&k, sizeof k, 0)];
  for (const auto& [x, n] : b)
    if (std::memcmp(&x, &k, sizeof k) == 0)
      return n;
  b.emplace_back(k, ++g_shapeCount), ++g_n.shapes;
  return g_shapeCount;
}
uint32_t view_shape(const uint32_t* w) noexcept {
  const uint32_t fog3 = w[145 + 9], fogR = w[145];  // (view_vals' fog3 / fogR)
  return (fog3 != 0 ? 0x100u | rg(fog3, 3, 21) | rg(fog3, 1, 20) << 3 : 0u) | (fogR != 0 ? rg(fogR, 1, 10) << 12 : 0u);
}

const Entry* entry_of(const Row& r, const kit::MeshKit& geo, const kit::MeshKit& mat, uint32_t ss, uint32_t vs, const uint32_t* state,
                      const ViewVals& v, const char** why) noexcept {
  ++g_n.finds;
  const Key k{&geo, &mat, ss, vs};
  auto& b = g_entries[xxh3_hash_s(&k, sizeof k, 0)];
  for (const auto& x : b)
    if (std::memcmp(&x->key, &k, sizeof k) == 0) {
      *why = x->e.why;
      return x->e.why == nullptr ? &x->e : nullptr;
    }
  auto x = std::make_unique<Held>();
  x->key = k;
  x->e.why = entry_make(x->e, r, geo, mat, state, v);
  ++(x->e.why == nullptr ? g_n.made : g_n.failed), ++g_n.madeNow;
  if (x->e.why != nullptr)
    ++g_why[x->e.why];
  *why = x->e.why;
  b.push_back(std::move(x));
  return b.back()->e.why == nullptr ? &b.back()->e : nullptr;
}

// a patch's vec4 (record_row's and prepare's: the same member rules)
namespace {
void patch(const Entry& e, const Entry::List::Patch& p, const Row& r, const uint32_t* state, const ViewVals* v, const TexMtx& tm,
           const float* const* bones, const material::Records* rec, const gma::Values* gv, float* dst) noexcept {
  using M = gen::Member;
  float* d = dst + size_t{p.dst} * 4;
  const uint32_t s = p.sub;
  if (p.from == 2) {
    colour(d, gma::live_colour(static_cast<gma::Src>(p.sub), *rec, *gv));
    return;
  }
  switch (static_cast<M>(p.member)) {
  case M::Proj:
  case M::PrevProj: std::memcpy(d, v->proj + 4 * s, 16); break;
  case M::Lights: std::memcpy(d, v->lights[p.index & 7u] + 4 * s, 16); break;
  case M::Fog: std::memcpy(d, v->fog + 4 * s, 16); break;
  case M::Viewport: std::memcpy(d, v->viewport, 16); break;
  case M::PnPos:  // (matrix 0 the row's; 1..8 a stitched model's slots from the palette)
    if (p.index != 0 && p.index != gen::kCurrentMtx && bones == nullptr)
      ++g_n.stitchedMtx;
    std::memcpy(d, (bones != nullptr && p.index < 10 ? bones[p.index] : r.m0) + 4 * s, 16);
    break;
  case M::PnNrm:  // (a slot's normal matrix: its position matrix's 3 x 3, as the palette's upload loads it)
    if (bones != nullptr && p.index != 0 && p.index < 10)
      d[0] = bones[p.index][4 * s], d[1] = bones[p.index][4 * s + 1], d[2] = bones[p.index][4 * s + 2], d[3] = 0.f;
    else
      d[0] = r.nrm[3 * s], d[1] = r.nrm[3 * s + 1], d[2] = r.nrm[3 * s + 2], d[3] = 0.f;
    break;
  case M::IndMtx: {  // (fn_80074D88: GX_ITM_0 = ((0, 0, -h), (0, h, 0)), h = the mesh's distortion x lbl_801A6D4C / 2, scale 2^1; the
                     // record's order: column by column, then the scale)
    if (const uint8_t slot = p.index < 3 ? e.hookInd[p.index] : 0; slot != 0) {  // (render1-vk90: a hook's, the block's slot)
      const HookView h = hook_of(state);
      float m[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
      if (slot - 1u < h.nInd) {
        const uint32_t* q = h.ind + 7 * (slot - 1u);
        float a[6];
        std::memcpy(a, q, 24);
        m[0] = a[0], m[1] = a[3], m[2] = a[1], m[3] = a[4], m[4] = a[2], m[5] = a[5], m[6] = std::ldexp(1.f, static_cast<int32_t>(q[6]));
      }
      std::memcpy(d, m + 4 * (s & 1u), 16);
      break;
    }
    const float h = p.index == 0 ? 0.5f * e.mat->rec.distortion * fl(state[3]) : 0.f;
    const float m[8] = {0.f, 0.f, 0.f, h, -h, 0.f, p.index == 0 ? 2.f : 1.f, 0.f};
    std::memcpy(d, m + 4 * (s & 1u), 16);
    break;
  }
  case M::TexMtx: std::memcpy(d, tm.tex[p.index % 10u] + 4 * s, 16); break;
  case M::PtTexMtx: std::memcpy(d, tm.post[p.index % 20u] + 4 * s, 16); break;
  case M::TgMtx:
    if (p.index < GX_TEXMTX0)
      std::memcpy(d, (p.index == 0 ? r.m0 : bones != nullptr && p.index / 3u < 10 ? bones[p.index / 3u] : (++g_n.stitchedMtx, kIdentity)) + 4 * s, 16);
    else
      std::memcpy(d, tm.tex[(p.index - GX_TEXMTX0) / 3u % 10u] + 4 * s, 16);
    break;
  case M::TgPost: std::memcpy(d, tm.post[(p.index - GX_PTTEXMTX0) / 3u % 20u] + 4 * s, 16); break;
  default: break;
  }
}
bool indirect_of(const Entry& e, const uint32_t* state) noexcept { return (e.mat->rec.renderFlags & 0x200u) != 0 && state[5] != 0; }
}  // namespace

bool prepare(const Entry& e, const Entry::List& l, const Row& r, const uint32_t* state, const ViewVals& v, float* dst) noexcept {
  ++g_n.prepared;
  std::memcpy(dst, l.tmpl.data(), l.tmpl.size() * 4);
  bool ready = true;
  {  // the maps' words: each map's texture slot (a hook's map: the STATE's texture, by the hooks' block's slot)
    uint32_t words[8] = {};
    const HookView h = e.hooked ? hook_of(state) : HookView{};
    for (uint32_t n = 0; n < 8; ++n) {
      if (e.hookMap[n] == 0) {
        words[n] = e.slot[n];
        continue;
      }
      const kit::Tex* t = loose_of(h, e.hookMap[n] - 1u);
      if (t == nullptr || !t->live) {
        ready = false;
        continue;
      }
      words[n] = slot_of(t->live.get());
      // (ltflick-1) a texture bound and not yet sampled (its texels uploaded in this frame: a hook's animation names a new one each
      // frame, Lightning's haze) is drawn as every other: its slot listed, its view put at the walk's marker after the upload
      // (entries_walk, render1-vk114). Its rows left out instead dropped the course's hooked meshes at each texture's first sight
    }
    std::memcpy(dst + 4, words, sizeof words);  // (the head's vec4 1 and 2)
  }
  TexMtx tm;
  tm.have = tm.havePost = 0;
  if (((l.wantTex & ~l.wantTexRow) | (l.wantPost & ~l.wantPostRow)) != 0)
    g_n.texNotPorted += texmtx(e, r, state, *e.geo, indirect_of(e, state), l.wantTex & ~l.wantTexRow, l.wantPost & ~l.wantPostRow, tm);
  for (const Entry::List::Patch& p : l.patches)
    patch(e, p, r, state, &v, tm, nullptr, nullptr, nullptr, dst);
  return ready;
}

void record_row(const Entry& e, const Entry::List& l, const Row& r, const uint32_t* state, const float* prep, const float* const* bones,
                float* dst) noexcept {
  std::memcpy(dst, prep, size_t{l.recVec4} * 16);
  TexMtx tm;
  tm.have = tm.havePost = 0;
  if ((l.wantTexRow | l.wantPostRow) != 0) {
    const double t0 = g_clockOn ? clock_ms() : 0;
    g_n.texNotPorted += texmtx(e, r, state, *e.geo, indirect_of(e, state), l.wantTexRow, l.wantPostRow, tm);
    if (g_clockOn)
      g_texmtxMs += clock_ms() - t0;
  }
  const material::Records* rec = nullptr;
  const gma::Values* gv = nullptr;
  if (l.live && e.live) {  // (the row's colours: the kept records with the header's words now, the STATE's values once a STATE)
    Entry::LiveRec& c = *e.live;
    if (c.state != state || c.frame != g_frameNow)
      c.vals = values_of(state, r, e.mat->code), c.state = state, c.frame = g_frameNow;
    colours_into(r, e.mat->rec, c.rec);
    rec = &c.rec, gv = &c.vals;
  }
  for (const Entry::List::Patch& p : l.rowPatches)
    patch(e, p, r, state, nullptr, tm, bones, rec, gv, dst);
}

void hook_events(const kit::Events& ev) noexcept {
  for (const auto& [k, t] : ev.loose)
    g_loose[k] = t;
  for (const kit::Places& p : ev.places)
    g_hookPlaces[p.key] = p;
  g_gone[0].insert(g_gone[0].end(), ev.gone.begin(), ev.gone.end());
}
void entries_walk() noexcept {
  for (size_t i = 0; i < g_notReady.size();) {
    TexSlot& t = g_texSlots[g_notReady[i]];
    if (t.live != nullptr && t.view == 0)
      slot_view(g_notReady[i]);
    if (t.live == nullptr || t.view != 0)
      t.listed = false, g_notReady[i] = g_notReady.back(), g_notReady.pop_back();
    else
      ++i;
  }
}
uint64_t entries_made() noexcept { return g_n.made + g_n.failed; }
double entries_texmtx_ms() noexcept { return g_texmtxMs; }
uint32_t table_slot(const kit::Live* l) noexcept { return slot_of(l); }
void entries_frame(uint64_t frame, bool clock) noexcept {
  g_frameNow = frame, g_clockOn = clock;
  // (render1-vk114) the immediate rows' textures their identity left: named at the latest by the frame before's rows (an identity's
  // records after its leaving name the new one), whose walk and pictures between are done now: their slots back, then the stream thread
  for (const auto& x : g_gone[1])
    if (const auto it = g_slotOf.find(x->live.get()); it != g_slotOf.end()) {
      vk::table::give(it->second), g_texSlots[it->second] = TexSlot{};
      g_slotOf.erase(it);
    }
  kit::give_back(std::move(g_gone[1]));
  g_gone[1].swap(g_gone[0]);
  for (uint32_t at = 0; at < g_texSlots.size(); ++at)  // (THE SLOTS REFRESHED: a texture ready now, or bound again)
    if (const TexSlot& t = g_texSlots[at]; t.live != nullptr && (t.view == 0 || t.live->serial.load(std::memory_order_acquire) != t.serial))
      slot_view(at);
}

void entries_forget(const kit::FileKit& k) noexcept {
  for (const kit::MeshKit& m : k.meshes)  // (render1-vk93: its own textures' slots back to the table; a loose one's stays)
    for (const kit::Tex& t : m.tex)
      if (t.live && !t.live->loose)
        if (const auto it = g_slotOf.find(t.live.get()); it != g_slotOf.end()) {
          vk::table::give(it->second), g_texSlots[it->second] = TexSlot{};
          g_slotOf.erase(it);
        }
  for (auto it = g_entries.begin(); it != g_entries.end();) {
    auto& v = it->second;
    std::erase_if(v, [&k](const std::unique_ptr<Held>& x) { return x->key.geo->file == k.file || x->key.mat->file == k.file; });
    it = v.empty() ? g_entries.erase(it) : std::next(it);
  }
}

void entries_line(double frames) noexcept {
  std::string why;
  for (const auto& [w, n] : g_why)
    why += std::string(why.empty() ? "" : ", ") + w + " " + std::to_string(n);
  size_t alive = 0;
  for (const auto& [h, b] : g_entries)
    alive += b.size();
  std::fprintf(stderr,
               "[fzr] (render1-vk87) the models' entries: made %llu (lists %llu), alive %zu, %.2f a frame made in this period (%llu), not "
               "made %llu (%s); texture matrices not ported %llu, stitched matrices %llu\n",
               (unsigned long long)g_n.made, (unsigned long long)g_n.lists, alive, frames > 0 ? double(g_n.madeNow) / frames : 0.0,
               (unsigned long long)g_n.madeNow,
               (unsigned long long)g_n.failed, why.c_str(), (unsigned long long)g_n.texNotPorted, (unsigned long long)g_n.stitchedMtx);
  const vk::table::Counts t = vk::table::counts();
  std::fprintf(stderr,
               "[fzr] (render1-vk93) the rows' lookups a frame: entries found by their key (a hash and a map) %.2f, prepared records (once an "
               "entry list, STATE and VIEW) %.2f; state shapes %llu; the texture table: slots used %u (most %u), full %llu, no slot %llu, "
               "versions %llu, descriptors written %llu, refused %llu, deaths of a reused handle value (the slot kept) %llu\n",
               frames > 0 ? double(g_n.finds) / frames : 0.0, frames > 0 ? double(g_n.prepared) / frames : 0.0, (unsigned long long)g_n.shapes,
               t.used, t.peak, (unsigned long long)t.full, (unsigned long long)g_noSlot, (unsigned long long)t.versions,
               (unsigned long long)t.written, (unsigned long long)t.refused, (unsigned long long)t.reused);
  g_n.madeNow = 0, g_n.finds = 0, g_n.prepared = 0, g_texmtxMs = 0;
}
}  // namespace aurora::fzr::models
