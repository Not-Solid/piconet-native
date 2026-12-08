// fzr::disc_walk (disc_walk.hpp): the disc's GMA files read, every mesh's material set-up run, its lists' pipeline keys learnt
#include "disc_walk.hpp"
#include "../thread.hpp"

#include <fmt/format.h>
#include <unordered_map>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <type_traits>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#include "../core.hpp"
#include "../gfx/hash.hpp"
#include "../io.hpp"
#include "../gfx/pipeline_cache.hpp"
#include "../gx/pipeline.hpp"
#include "batch.hpp"
#include "form_key.hpp"
#include "gen.hpp"
#include "gma.hpp"
#include "handlers.hpp"  // (render1-vk155: the list call's write states)
#include "material.hpp"
#include "imm_forms.hpp"  // (render1-a3s3, S1: told_ahead / told_take_now)
#include "imm_seed.hpp"   // (render1-a3s3, S1: the seed told with the walk; gpu-2: the walk's records and part)
#include "../gx/look_keys.hpp"  // (gpu-2: per_pixel_applies)

namespace aurora::fzr::disc_walk {
namespace {
uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }

// (gpu-1 piece 6) the host's disc layer (set_reader, once before the start; read only after it)
Reader g_reader;
std::atomic<bool> g_readerTold{false};

// the game's LZ (the fzr_sweep walk's reader: the archives' and files' .lz)
std::vector<uint8_t> av_lz(const std::vector<uint8_t>& d) {
  std::vector<uint8_t> out;
  if (d.size() < 8)
    return out;
  int32_t sizeField, outSize;
  std::memcpy(&sizeField, d.data(), 4), std::memcpy(&outSize, d.data() + 4, 4);
  const size_t n = static_cast<size_t>(sizeField) == d.size() - 8 ? sizeField : sizeField - 8;
  const uint8_t* src = d.data() + 8;
  const size_t len = std::min(n, d.size() - 8);
  uint8_t ring[4096] = {};
  uint32_t rp = 4096 - 18, flags = 0;
  size_t p = 0;
  out.reserve(outSize > 0 ? outSize : 0);
  while (p < len) {
    flags >>= 1;
    if ((flags & 0x100u) == 0)
      flags = src[p++] | 0xFF00u;
    if (p >= len)
      break;
    if ((flags & 1u) != 0) {
      const uint8_t b = src[p++];
      out.push_back(b), ring[rp++ % 4096] = b;
    } else {
      if (p + 1 >= len)
        break;
      const uint32_t idx = ((src[p + 1] & 0xF0u) << 4) | src[p], cnt = (src[p + 1] & 0x0Fu) + 3;
      p += 2;
      for (uint32_t i = 0; i < cnt; ++i) {
        const uint8_t b = ring[(idx + i) % 4096];
        out.push_back(b), ring[rp++ % 4096] = b;
      }
    }
  }
  return out;
}

struct Walk {
  std::vector<gx::PipelineConfig> keys;  // the distinct keys (by their form id), in the order met
  // (gpu-2) THE SEED's RECORDS BY RULE: each list's key as the GAME's GX state holds it at the list's draw (the engine's neutral post
  // stages out: imm_record), not canon'd (the rule expands it as the file's records: imm_seed_expand), one a canonical key; and the
  // seed's part the walk adds (imm_seed::walk_part: the rule over the records file's and these, less the build's told keys), kept
  std::vector<gx::PipelineConfig> imm;
  std::unordered_set<uint64_t> immForms;
  std::vector<gx::PipelineConfig> seedPart;
  uint64_t seedFileMade = 0;
  double seedMs = 0;
  std::unordered_set<uint64_t> forms;    // their form ids
  std::map<std::string, std::unordered_set<uint64_t>> byClass;  // form ids by the file's top folder
  std::vector<std::string> fileOf;  // (render1-vk50) keys[i]'s first file (with its variant's tag): the after-lift line names it
  uint64_t files = 0, archives = 0, models = 0, meshes = 0, lists = 0, refused = 0, hooked = 0, bytes = 0;
  double readMs = 0, walkMs = 0;
};
std::unordered_set<uint64_t> g_collapse[4];
std::map<uint32_t, uint64_t> g_blendOther;
Walk g_w;
// (render1-a3l probe) THE RECORDS COMPARE: a mesh's identity (every record word the set-up reads but the render flags and the runtime
// texture objects: model attributes, colours, alpha, counts, vertex attributes, blend, distortion, the used layers' words) -> the
// render flags met with it on the disc; the walk's Programs (fog type and range as keys_of sets them)
uint64_t rec_id(const material::Records& r) {
  uint32_t w[8 + 3 * 5] = {r.modelAttrs, r.matColor, r.ambColor, r.specColor, uint32_t(r.alpha) | uint32_t(r.layerCount) << 8 | uint32_t(r.dlFlags) << 16,
                           r.vtxAttrs, r.blend, 0};
  std::memcpy(&w[7], &r.distortion, 4);
  for (uint32_t L = 0; L < 3 && L < r.layerCount; ++L) {
    const auto& l = r.layer[L];
    w[8 + 5 * L] = l.flags, w[9 + 5 * L] = l.texture | uint32_t(uint8_t(l.lodBias)) << 16 | uint32_t(l.aniso) << 24;
    w[10 + 5 * L] = l.texObj != 0 ? 1u : 0u, w[11 + 5 * L] = l.reflK, w[12 + 5 * L] = l.combine;
  }
  return xxh3_hash_s(w, sizeof w);
}
uint64_t sc_id(const gx::ShaderConfig& sc) {
  gx::ShaderConfig c = sc;
  c.fogType = GX_FOG_PERSP_LIN, c.fogRangeEnabled = 0;
  return xxh3_hash(c);
}
uint64_t g_clr0Set = 0, g_clr0Had = 0, g_rClr0[2] = {}, g_rNoClr0[2] = {};  // (the walk's: set / had; the route's by 0x100)
std::mutex g_rlock;
std::unordered_map<uint64_t, std::vector<uint32_t>> g_walkRec;  // (walk thread, then read only) identity -> render flags met
std::unordered_set<uint64_t> g_walkSc;
std::unordered_set<uint64_t> g_routeMeshes;  // identity ^ flags ^ program, the route's distinct meshes
uint64_t g_rmScWalked = 0, g_rmSame = 0, g_rmFlags = 0, g_rmNone = 0;
std::map<uint32_t, uint64_t> g_rmFlagXor;      // (class C) route flags ^ the disc's nearest (fewest bits) -> meshes
std::map<uint64_t, uint64_t> g_rmValSig;       // (class B) the values' signature -> meshes
std::vector<std::string> g_rmTold;
std::string g_from;           // (gpu-1 piece 6) where the keys came from: "walked" (and what was read) or "kept"
std::atomic<int> g_state{0};  // 0 not started, 1 reading, 2 read (keys ready), 3 fed
std::thread g_thread;
uint64_t g_learnt = 0;
double g_feedMs = 0, g_readyAt = 0, g_fedAt = 0;
// (render1-a3s12, step 2 (a)) the forms shaped on the walk's thread; the keys taken in so far (feed, a budget a frame)
size_t g_shapedN = 0, g_fedKeys = 0;
double g_shapeMs = 0;
uint32_t g_feedFrames = 0;
constexpr double kFeedBudgetMs = 1.0;
std::unordered_set<uint64_t> g_routeSeen, g_routeWalked;
// (a probe: why a route form is not the walk's) the nearest walk key's differing parts, a bit each: 0 vtxStride, 1 attrs, 2 swap
// table, 3 TEV stages (+ count), 4 colour channels, 5 texgens, 6 alpha compare, 7 indirect stages (+ count), 8 the misc bits
// (line mode, logic output, ...), 9 cull, 10 blend, 11 z, 12 destination alpha, 13 colour / alpha update
std::map<uint32_t, uint32_t> g_missMask;
std::unordered_set<uint64_t> g_missed;
std::map<uint32_t, uint32_t> g_missAttr;  // (bit 1 misses) the attribute indices that differ
uint32_t dst_of(const gx::PipelineConfig& c) { return c.alphaUpdate && c.dstAlpha != UINT32_MAX && c.dstAlpha != 0 ? 255u : c.dstAlpha; }
uint32_t diff_of(const gx::PipelineConfig& a, const gx::PipelineConfig& b, uint32_t* attrs = nullptr) {
  const auto& x = a.shaderConfig;
  const auto& y = b.shaderConfig;
  uint32_t m = 0;
  const auto ne = [](const auto& p, const auto& q) { return std::memcmp(&p, &q, sizeof p) != 0; };
  m |= (x.vtxStride != y.vtxStride) ? 1u : 0u;
  if (ne(x.attrs, y.attrs)) {
    m |= 2u;
    if (attrs != nullptr)
      for (size_t i = 0; i < x.attrs.size(); ++i)
        if (ne(x.attrs[i], y.attrs[i]))
          *attrs |= 1u << i;
  }
  m |= ne(x.tevSwapTable, y.tevSwapTable) ? 4u : 0u;
  m |= (ne(x.tevStages, y.tevStages) || x.tevStageCount != y.tevStageCount) ? 8u : 0u;
  m |= ne(x.colorChannels, y.colorChannels) ? 16u : 0u;
  m |= ne(x.tcgs, y.tcgs) ? 32u : 0u;
  m |= ne(x.alphaCompare, y.alphaCompare) ? 64u : 0u;
  m |= (ne(x.indStages, y.indStages) || x.numIndStages != y.numIndStages) ? 128u : 0u;
  m |= (x.lineMode != y.lineMode || x.logicOutput != y.logicOutput || x.softCard != y.softCard || x.perPixelLight != y.perPixelLight ||
        x.cardRange != y.cardRange) ? 256u : 0u;
  m |= a.cullMode != b.cullMode ? 512u : 0u;
  m |= (a.blendMode != b.blendMode || a.blendFacSrc != b.blendFacSrc || a.blendFacDst != b.blendFacDst || a.blendOp != b.blendOp) ? 1024u : 0u;
  m |= (a.depthFunc != b.depthFunc || a.depthCompare != b.depthCompare || a.depthUpdate != b.depthUpdate) ? 2048u : 0u;
  m |= dst_of(a) != dst_of(b) ? 4096u : 0u;
  m |= (a.colorUpdate != b.colorUpdate || a.alphaUpdate != b.alphaUpdate) ? 8192u : 0u;
  return m;
}

// (render1-a3l probe) THE KEY COLLAPSED: the destination alpha dropped (blend-constant alpha), then the cull (front_facing in the
// shader), then the blend factors classed (opaque ONE/ZERO; one premultiplied for alpha blend and additive; other), then z update
std::unordered_set<uint64_t> g_routeC[2], g_routeCWalked[2];
uint64_t collapse(const gx::PipelineConfig& key, bool walk) {
  gx::PipelineConfig c1 = key;
  c1.dstAlpha = UINT32_MAX;
  if (walk)
    g_collapse[0].insert(gen::form_id(c1));
  c1.cullMode = GX_CULL_NONE;
  if (walk)
    g_collapse[1].insert(gen::form_id(c1));
  const auto bs = c1.blendFacSrc, bd = c1.blendFacDst;
  const bool opaque = c1.blendMode == GX_BM_NONE || (c1.blendMode == GX_BM_BLEND && bs == GX_BL_ONE && bd == GX_BL_ZERO);
  const bool premul = c1.blendMode == GX_BM_BLEND && ((bs == GX_BL_SRCALPHA && bd == GX_BL_INVSRCALPHA) || (bd == GX_BL_ONE &&
                      (bs == GX_BL_ONE || bs == GX_BL_SRCALPHA)));
  if (opaque || premul) {
    c1.blendMode = GX_BM_BLEND, c1.blendFacSrc = opaque ? GX_BL_ONE : GX_BL_SRCALPHA, c1.blendFacDst = opaque ? GX_BL_ZERO : GX_BL_INVSRCALPHA;
    c1.blendOp = GX_LO_CLEAR;
  } else if (walk)
    ++g_blendOther[uint32_t(c1.blendMode) << 8 | uint32_t(bs) << 4 | uint32_t(bd)];
  const uint64_t k2 = gen::form_id(c1);
  c1.depthUpdate = false;
  const uint64_t k3 = gen::form_id(c1);
  if (walk)
    g_collapse[2].insert(k2), g_collapse[3].insert(k3);
  else {
    g_routeC[0].insert(k2), g_routeC[1].insert(k3);
    if (g_collapse[2].count(k2) != 0)
      g_routeCWalked[0].insert(k2);
    if (g_collapse[3].count(k3) != 0)
      g_routeCWalked[1].insert(k3);
  }
  return k2;
}

// (the fixed runtime set: render1-a3k's measure, ebb5630) the destination alpha off / written. (render1-vk52, form_key.hpp (7): the
// depth compare, the depth update and the cull are the DRAW's state, not the key's: the walk's fixed z axis (LEQUAL with the update
// on / off, LESS for the init folder's files, the cull either way round) is deleted with them. The keys are kept CANONICAL (the
// form key itself: what learn() keys by), so a route form's nearest walk key differs only in what the key holds)
// (render1-vk155) THE WRITE STATES BY THE GAME's CODE: the colour and alpha writes are pipeline state the key holds and a model's
// own set-up never sets (models_entry.cpp config_of reads them from the game's cmode0 as it stands), so each list is told under
// EVERY (colour, alpha) write pair the list call's callers can be reached with (handlers::list_writes, from the census of the
// game's code and the host's spans in it: today on / on; the alpha write off, which bg_common's fn_1_103FCC and Sand Ocean's
// fn_1_DC204 set around model draws; and both off, the hidden HUD's span over the HUD's layers, whose face board and viewport
// banners draw baked models at a race's results); a pair with the alpha write off has no destination alpha (form_key dst_class)
uint32_t g_writes = 0;  // (render1-vk155) handlers::list_writes(), read once a walk
// (gpu-2) A LIST's KEY AS THE GAME's GX STATE HOLDS IT: the engine's program (gma.cpp) always ends with the K2 and K3 post stages, a
// NEUTRAL one where the game's is off (its K colour white / black: the same picture, one program whether or not); the game's own
// set-up (fn_80075908 and fn_80077654 / fn_80077714) leaves a post stage out while it is off, so the immediate route (which keys the
// GX state: rec::state_of) meets the program without them. A K3 that is on moves down to the K2's place when the K2 is off
void game_stages(gx::ShaderConfig& c, const gma::Out& out) noexcept {
  const uint32_t n = c.tevStageCount;
  if (out.neutralTail == 0 || n < 2)
    return;
  if ((out.neutralTail & 2u) != 0)
    c.tevStages[n - 1] = gx::TevStage{};
  if ((out.neutralTail & 1u) != 0) {
    c.tevStages[n - 2] = (out.neutralTail & 2u) != 0 ? gx::TevStage{} : c.tevStages[n - 1];
    if ((out.neutralTail & 2u) == 0)
      c.tevStages[n - 1] = gx::TevStage{};
  }
  c.tevStageCount = n - static_cast<uint32_t>(std::popcount(static_cast<uint32_t>(out.neutralTail & 3u)));
}
// (gpu-2) the seed's record of a list's key (raw: depth and cull neutral, the rest the game's), and its Per-pixel lighting form (a host
// setting the draw's key carries while on: shadow.cpp state_of, look_keys.hpp per_pixel_applies), one a canonical key
void imm_record(const gx::PipelineConfig& raw, const gma::Out& out, Walk& w) {
  gx::PipelineConfig r = raw;
  game_stages(r.shaderConfig, out);
  for (int p = 0; p < 2; ++p) {
    if (p == 1) {
      if (!gx::look::per_pixel_applies(r.shaderConfig))
        break;
      r.shaderConfig.perPixelLight = 1;
    }
    if (w.immForms.insert(xxh3_hash(form_key::canonical(r))).second)
      w.imm.push_back(r);
  }
}
void keys_of(const gx::ShaderConfig& sc, const gma::Out& out, Walk& w, const std::string& cls, const std::string& file) {
  const prog::Fixed& fx = out.fixed;
  const auto mode = static_cast<GXBlendMode>(fx.blendMode);
  gx::ShaderConfig c = sc;
  c.fogType = GX_FOG_PERSP_LIN;  // (the fog's type is data: gen.cpp g_fogData)
  c.fogRangeEnabled = 0;
  if (mode == GX_BM_LOGIC)
    c.logicOutput = fx.logicOp == GX_LO_INV || fx.logicOp == GX_LO_SET ? 1 : fx.logicOp == GX_LO_INVCOPY ? 2 : 0;
  for (uint32_t wr = 0; wr < 4; ++wr)
  for (uint32_t dst = 0; dst < 2; ++dst) {
    if ((g_writes >> wr & 1u) == 0 || (dst != 0 && (wr & 1u) == 0))
      continue;  // (a write pair the game never draws a list with; a destination alpha needs the alpha written)
    gx::PipelineConfig key{};
    key.shaderConfig = c;
    key.blendMode = mode;
    key.blendFacSrc = static_cast<GXBlendFactor>(fx.blendSrc), key.blendFacDst = static_cast<GXBlendFactor>(fx.blendDst);
    key.blendOp = static_cast<GXLogicOp>(fx.logicOp);
    key.dstAlpha = dst != 0 ? 255u : UINT32_MAX;
    key.polygonOffsetBits = key.polygonOffsetScaleBits = key.polygonOffsetClampBits = 0;
    key.alphaUpdate = (wr & 1u) != 0, key.colorUpdate = (wr & 2u) != 0;
    form_key::neutral_z(key);
    collapse(key, true);
    imm_record(key, out, w);
    form_key::canon(key);
    const uint64_t id = gen::form_id(key);
    w.byClass[cls].insert(id);
    if (w.forms.insert(id).second)
      w.keys.push_back(key), w.fileOf.push_back(file);
  }
}

struct Mesh {
  material::Records rec;
  std::array<uint16_t, 3> idx;
  uint8_t code;  // the mesh header's +0x15 (the stage hooks' mesh code)
  gma::Values values;
};
void walk_gma(const std::vector<uint8_t>& d, const std::string& name, Walk& w) {
  if (d.size() < 8)
    return;
  std::vector<Mesh> meshes;
  const int32_t n = static_cast<int32_t>(be32(d.data())), base = static_cast<int32_t>(be32(d.data() + 4));
  if (n <= 0 || n > 4096 || 8 + size_t(n) * 8 > d.size())
    return;
  ++w.files;
  const std::string cls = name.substr(0, name.find('/'));
  for (int32_t i = 0; i < n; ++i) {
    const int32_t mo = static_cast<int32_t>(be32(d.data() + 8 + i * 8));
    if (mo == -1)
      continue;
    const size_t s = size_t(base) + size_t(mo);
    if (s + 0x40 > d.size() || be32(d.data() + s) != 0x47434D46u)
      continue;
    ++w.models;
    const uint8_t* m = d.data() + s;
    const uint32_t attrs = be32(m + 4), nl = be16(m + 0x18), nop = be16(m + 0x1A), ntr = be16(m + 0x1C), hs = be32(m + 0x20);
    const bool indexed = (attrs & 0x18u) != 0;
    size_t p = s + hs;
    gma::Values values{};
    if (p + 0x10 <= d.size())  // (fn_800756B0(model, the block): the first block's +0xC; the layers' indices start at none)
      std::memcpy(values.modelSpec, d.data() + p + 0xC, 4);
    if (indexed)
      p += 0x20;
    const size_t head = meshes.size();
    for (uint32_t k = 0; k < nop + ntr && p + 0x60 <= d.size(); ++k) {
      const uint8_t* h = d.data() + p;
      material::Records rec{};
      rec.modelAttrs = attrs;
      rec.renderFlags = be32(h), rec.matColor = be32(h + 4), rec.ambColor = be32(h + 8), rec.specColor = be32(h + 0xC);
      rec.alpha = h[0x11], rec.layerCount = h[0x12], rec.dlFlags = h[0x13], rec.vtxAttrs = be32(h + 0x1C);
      // (render1-a3l) THE VERTEX COLOURS' FLAG: in game memory every mesh with a colour attribute (vtxAttrs 0x800, GX_VA_CLR0) carries
      // render flag 0x100 (the route's records against the disc's: Loop Cross 63 meshes differ only in it, all with the attribute;
      // the files leave it clear on these): the game sets it after the load, so the walk sets it as the game does
      if ((rec.vtxAttrs & 0x800u) != 0 && (rec.renderFlags & 0x100u) == 0)
        rec.renderFlags |= 0x100u, ++g_clr0Set;
      else if ((rec.vtxAttrs & 0x800u) != 0)
        ++g_clr0Had;
      uint32_t dw = be32(h + 0x3C);
      std::memcpy(&rec.distortion, &dw, 4);
      rec.blend = be32(h + 0x40);
      std::array<uint16_t, 3> idx{0xFFFF, 0xFFFF, 0xFFFF};
      for (uint32_t L = 0; L < 3 && L < rec.layerCount; ++L) {
        idx[L] = be16(h + 0x16 + 2 * L);
        if (idx[L] >= nl)
          continue;
        const uint8_t* l = m + 0x40 + 0x20u * idx[L];
        auto& r = rec.layer[L];
        r.flags = be32(l), r.texture = be16(l + 4), r.lodBias = static_cast<int8_t>(l[6]), r.aniso = l[7];
        r.texObj = 0x80000000u | (0x100u * L + 0x40u);  // (a texture object for every layer: the game's runtime pointer)
        r.reflK = l[0xC], r.combine = be32(l + 0x10);
      }
      size_t q = p + 0x60;
      for (uint32_t g = 0; g < 2 && !indexed; ++g)
        if ((rec.dlFlags & (1u << g)) != 0)
          q += be32(h + 0x28 + 4 * g);
      if (!indexed && (rec.dlFlags & 0xCu) != 0 && q + 0x20 <= d.size()) {
        const uint32_t a = be32(d.data() + q + 8), b = be32(d.data() + q + 0xC);
        q += 0x20;
        if ((rec.dlFlags & 4u) != 0)
          q += a;
        if ((rec.dlFlags & 8u) != 0)
          q += b;
      }
      p = q;
      ++w.meshes;
      meshes.push_back({rec, idx, h[0x15], values});
    }
    // A BATCHED RUN (render1-vk90; fn_80077E0C): the model's first mesh's set-up for every mesh of the run, each mesh's own vertex
    // layout (fn_800789D8): a mesh whose layout is not the first's is told with the first's material in its own layout too. The
    // runs' models are indexed ones (burner.c: fn_80077E0C under the model's attrs & 0x18)
    for (size_t k = head + 1, n = indexed ? meshes.size() : head; k < n; ++k) {
      if (meshes[k].rec.vtxAttrs == meshes[head].rec.vtxAttrs)
        continue;
      Mesh x = meshes[head];
      x.rec.vtxAttrs = meshes[k].rec.vtxAttrs, x.rec.dlFlags = meshes[k].rec.dlFlags;
      meshes.push_back(x);
    }
  }
  // THE RUNTIME VARIANTS BY RULE (render1-a3i5, P3; main's decision 26): the set-up runs once with the default values, and again
  // for each runtime state the game draws THIS mesh with, decided from the disc's records alone:
  // - HAZE (Lightning's stage hook fn_1_D523C: its venue init fn_1_D3C58, row 6 / 7 of the venues' table, installs it): a mesh of a
  //   course model (stage/stNN) whose meshes carry the hook's own mesh codes (+0x15 = 1 always, 2 never: met only in st08, st09 and
  //   st34) takes its one DECAL stage unless its code is 2 (0: when the counters moved, so either form); not on the bg / machine
  //   files (the route: every hooked mesh met is a course file's);
  // - CAS (Big Blue's stage hook fn_1_FBFE4, its entries as fn_1_DA7E4 makes them: bg_cas.c fn_1_FB87C ids, fn_1_FB96C(0, 1, 2, 4),
  //   FB9DC's active layers, FBA88's textures and counter offsets; the flags zero): a course mesh whose +0x15 is an active entry's id;
  // - SCENE ALPHA (lbl_8019F130 +0xC != 1): a mesh with the vertex colours' flag 0x100 takes its alpha from the register (gma.cpp's
  //   fn_80077488 / fn_80077384 branches; any value but 1 makes the same form; the value is register data). (render1-a3r10) ANY
  //   FILE's mesh, not only stage/ and bg/: the setter fn_80077B04 is called by the draw queue's model entries (main_rel
  //   fn_1_563E4 / fn_1_56470: the queued state's own alpha, e.g. fn_1_55FF0's faded followed machine) and customize's
  //   toolkit fade, whatever model the entry draws; course 28's demo race drew 5 such forms after the lift (not walked)
  // - THE SILHOUETTES (render1-vk89): a machine file's mesh (vehicle/, vehicle_parts/) under the mesh hook fn_1_56724 (the shadow
  //   pass CarShadowPreRend draws every machine so: gma.cpp hook_flat)
  // - THE GHOSTS (ghost-1): a machine file's mesh in Time Attack's ghost pass (fn_1_EE530, and a Ghost race's seats drawn the same
  //   way: the program's sim_rules_ghost.c): the blend factors' override fn_80074A60(4, 1), SRCALPHA / ONE (additive); with the
  //   draw's alpha (fn_1_875EC) too for a mesh with the vertex colours' flag 0x100, as SCENE ALPHA. The K2 tint is register data
  //   (its stage is always in the form). Without them the first Ghost race made its machines' additive forms at GO
  static const std::array<uint8_t, 0x128> casBlock = [] {
    std::array<uint8_t, 0x128> b{};
    const uint8_t ids[5] = {0x49, 0x4A, 0x4B, 0x4C, 0x64};
    const uint8_t upper[5] = {1, 3, 5, 5, 3}, lower[5] = {1, 0, 0, 0, 0};  // (fn_1_FB9DC: the active layers, a bit each)
    const uint8_t tex[6] = {0x2D, 0x30, 0x2A, 0x27, 0x39, 0x36};
    for (uint32_t i = 0; i < 5; ++i) {
      uint8_t* o = b.data() + 48 * i;
      o[0] = i != 3 ? 1 : 0, o[1] = ids[i];  // (fn_1_DA7E4 activates entries 0, 1, 2 and 4)
      uint32_t t = 0, c = 0;
      for (uint32_t j = 0; j < 3; ++j)
        if ((upper[i] >> j & 1u) != 0) {
          uint8_t* q = o + 8 + 6 * j;
          q[0] = 1, q[1] = tex[t++];
          q[2] = q[3] = q[4] = q[5] = static_cast<uint8_t>(c++);
        }
      for (uint32_t j = 0; j < 3; ++j)
        if ((lower[i] >> j & 1u) != 0) {
          uint8_t* q = o + 8 + 6 * (3 + j);
          q[0] = 1, q[1] = tex[t++], q[2] = static_cast<uint8_t>(c++), q[3] = static_cast<uint8_t>(-1 - static_cast<int32_t>(j));
        }
    }
    for (uint32_t k = 0; k < 14; ++k) {  // (the palette table: a texture object each)
      const uint32_t a = 0x80000C00u + 0x40u * k;
      b[240 + 4 * k] = a >> 24, b[241 + 4 * k] = a >> 16 & 0xFFu, b[242 + 4 * k] = a >> 8 & 0xFFu, b[243 + 4 * k] = a & 0xFFu;
    }
    return b;
  }();
  const auto casId = [](uint8_t code) { return code == 0x49 || code == 0x4A || code == 0x4B || code == 0x64; };
  const bool course = name.rfind("stage/st", 0) == 0;
  const bool machine = name.rfind("vehicle", 0) == 0;  // (vehicle/ and vehicle_parts/: the machines' and the custom parts' models)
  const bool sandFile = name.rfind("stage/st25", 0) == 0 || name.rfind("stage/st26", 0) == 0;  // (Sand Ocean's courses: bg_san.c's hook)
  bool hazeFile = false;
  for (const auto& m : meshes)
    hazeFile = hazeFile || (course && (m.code == 1 || m.code == 2));
  for (const auto& m : meshes) {
    const material::Records& rec = m.rec;
    enum : uint32_t { kBase, kHaze, kCas, kAlpha, kFlat, kSand, kEmblem, kGhost, kGhostAlpha };
    for (uint32_t var = kBase; var <= kGhostAlpha; ++var) {
      if ((var == kHaze && (!hazeFile || m.code == 2)) || (var == kCas && (!course || !casId(m.code))) ||
          ((var == kAlpha || var == kGhostAlpha) && (rec.renderFlags & 0x100u) == 0) ||
          ((var == kFlat || var == kEmblem || var == kGhost || var == kGhostAlpha) && !machine) || (var == kSand && !sandFile))
        continue;
      // THE SET-UP's RUNTIME GLOBALS (gma::Values) the walk runs it with: the lit channel's attenuation function and light mask as
      // the game sets them in every scene measured (lbl_801A6D64 = GX_AF_SPOT, lbl_801A6D74 = 1: render1-a3k's line, Loop Cross and
      // Big Blue), and the variant's state
      gma::Values vv = m.values;
      vv.attnFn = GX_AF_SPOT, vv.lightMask = 1, vv.meshCode = m.code;
      if (var == kHaze)
        vv.matHook = gma::kHookHaze, vv.hookSel = 0, vv.meshCode = 1, vv.hookTex = 0x80000800u, vv.hookFrame = 0x80000840u;
      else if (var == kCas)
        vv.matHook = gma::kHookCas, std::memcpy(vv.cas, casBlock.data(), sizeof vv.cas);
      else if (var == kAlpha)
        vv.scene[3] = 0.5f;
      else if (var == kFlat)  // (render1-vk89) the silhouettes' pass draws a machine's meshes under the mesh hook fn_1_56724 (gma.cpp hook_flat)
        vv.meshHook = gma::kHookFlat;
      else if (var == kSand)  // (render1-vk90) Sand Ocean's material hook fn_1_E87FC on its courses' meshes (gma.cpp hook_sand)
        vv.matHook = gma::kHookSand;
      else if (var == kEmblem)  // (render1-vk90) the emblems' mesh hook fn_1_FCF50 on a machine's meshes (gma.cpp hook_emblem)
        vv.meshHook = gma::kHookEmblem;
      else if (var == kGhost || var == kGhostAlpha) {  // (ghost-1) the ghost pass's additive blend (fn_80074A60(4, 1))
        vv.blendSrcOv = GX_BL_SRCALPHA, vv.blendDstOv = GX_BL_ONE;
        if (var == kGhostAlpha)
          vv.scene[3] = 0.5f;
      }
      gma::Out out;
      gx::ShaderConfig sc{};
      if (!gma::program_from_gma(rec, m.idx, vv, out, nullptr, &sc)) {
        ++w.refused;
        continue;
      }
      if (out.hooked)
        ++w.hooked;
      if (var == kBase) {  // (render1-a3l probe)
        auto& fl = g_walkRec[rec_id(rec)];
        if (std::find(fl.begin(), fl.end(), rec.renderFlags) == fl.end())
          fl.push_back(rec.renderFlags);
      }
      g_walkSc.insert(sc_id(sc));
      static const char* const kTag[9] = {"", "+haze", "+cas", "+alpha", "+flat", "+sand", "+emblem", "+ghost", "+ghost+alpha"};
      for (uint32_t g = 0; g < 2; ++g)
        if ((rec.dlFlags & (1u << g)) != 0)
          ++w.lists, keys_of(sc, out, w, cls + kTag[var], name + kTag[var]);
    }
  }
}

void walk_arc(const std::vector<uint8_t>& d, const std::string& name, Walk& w) {
  if (d.size() < 0x20 || be32(d.data()) != 0x55AA382Du)
    return;
  ++w.archives;
  const uint32_t root = be32(d.data() + 4);
  if (root + 12 > d.size())
    return;
  const uint32_t count = be32(d.data() + root + 8);
  const size_t names = root + size_t(count) * 12;
  if (names > d.size())
    return;
  for (uint32_t i = 1; i < count; ++i) {
    const uint8_t* nd = d.data() + root + i * 12;
    if (nd[0] != 0)
      continue;
    const uint32_t no = be32(nd) & 0xFFFFFFu, at = be32(nd + 4), size = be32(nd + 8);
    std::string fn;
    for (size_t k = names + no; k < d.size() && d[k] != 0; ++k)
      fn.push_back(static_cast<char>(d[k]));
    for (auto& ch : fn)
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (size_t(at) + size > d.size() || fn.find(".gma") == std::string::npos)
      continue;
    std::vector<uint8_t> f(d.begin() + at, d.begin() + at + size);
    const bool lz = fn.size() > 3 && fn.compare(fn.size() - 3, 3, ".lz") == 0;
    walk_gma(lz ? av_lz(f) : f, name, w);
  }
}

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// (gpu-1 piece 6) THE TABLE's MODEL FILES through the host's disc layer (aurora_present.h AuroraDiscReader: the mods' files laid over
// the disc's, the same reads the game's own get), in table order: entry, lower-case path (the walk's names: folders, classes),
// length and what its bytes are read from
struct Listed {
  uint32_t n = 0, length = 0;
  std::string path, source;
  bool gma = false, lz = false;
};
bool listed_files(std::vector<Listed>& out) {
  char p[1024];
  bool sourced = g_reader.source != nullptr;
  for (uint32_t n = 1; n < g_reader.count; ++n) {
    uint32_t len = 0;
    int dir = 0;
    if (g_reader.entry(g_reader.user, n, p, sizeof p, &len, &dir) != 0 || dir != 0)
      continue;
    Listed l;
    l.n = n, l.length = len;
    for (const char* c = p; *c != 0; ++c)
      l.path.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*c))));
    const auto ends = [&l](const char* s) { const size_t k = std::strlen(s); return l.path.size() >= k && l.path.compare(l.path.size() - k, k, s) == 0; };
    l.lz = ends(".lz");
    l.gma = ends(".gma") || ends(".gma.lz");
    if (!l.gma && !ends(".arc") && !ends(".arc.lz"))
      continue;
    char id[1600];
    if (sourced && g_reader.source(g_reader.user, n, id, sizeof id) == 0)
      l.source = id;
    else
      sourced = false;
    out.push_back(std::move(l));
  }
  return sourced;
}
std::vector<uint8_t> read_whole(const Listed& l) {
  std::vector<uint8_t> d(l.length);
  const int64_t got = l.length != 0 ? g_reader.read(g_reader.user, l.n, 0, d.data(), l.length) : 0;
  d.resize(got > 0 ? static_cast<size_t>(got) : 0u);
  return d;
}

// (gpu-1 C) THE WALK's KEPT RESULT (<the caches' folder>/fzr_walk.bin, beside vk_spirv.bin): the walk's keys and counts, kept between
// starts so a start whose disc reads exactly as the last walk's does not walk again. ITS KEY is everything the keys follow from, held
// WHOLE in the file and compared byte for byte (no hash stands for it): the file's format, gx::PipelineConfig's size and version, the
// list call's write states (handlers), the host's build and this library's own file (path, size, time written: aurora_present.cpp),
// the table's entry count, and for every model file the walk reads: its entry, path, length, what its bytes come from (the host's
// line: a mod's file, a game folder's file or the disc image, each with its size and time written) and, for a mod's file, its bytes'
// own hash (read: a mod's file may be rewritten within its time's resolution). Any difference: the kept result is thrown away whole
// and the disc walked again (a mod switched on or off, changed, moved in the list; another disc; another build). A kept file that
// does not read whole (short, another format) is a difference too. Written after a walk (a temporary file renamed over the old).
// (gpu-2) FORMAT 2: the key holds the seed files' identities too (the build's told keys and the records: imm_seed told_identity,
// records_identity), the result the seed's part the walk adds (Walk::seedPart, its count of the file's records the walk makes)
constexpr char kKeptMagic[8] = {'F', 'Z', 'W', 'A', 'L', 'K', '0', '2'};
constexpr uint32_t kKeptFormat = 2;
void put32(std::vector<uint8_t>& b, uint32_t v) { b.insert(b.end(), reinterpret_cast<const uint8_t*>(&v), reinterpret_cast<const uint8_t*>(&v) + 4); }
void put64(std::vector<uint8_t>& b, uint64_t v) { b.insert(b.end(), reinterpret_cast<const uint8_t*>(&v), reinterpret_cast<const uint8_t*>(&v) + 8); }
void put_text(std::vector<uint8_t>& b, const std::string& s) { put32(b, static_cast<uint32_t>(s.size())), b.insert(b.end(), s.begin(), s.end()); }
std::vector<uint8_t> kept_key(const std::vector<Listed>& files) {
  static_assert(std::is_trivially_copyable_v<gx::PipelineConfig>);
  std::vector<uint8_t> k;
  put32(k, kKeptFormat), put32(k, sizeof(gx::PipelineConfig)), put32(k, gx::GXPipelineConfigVersion), put32(k, g_writes);
  put_text(k, g_reader.build), put32(k, g_reader.count), put32(k, static_cast<uint32_t>(files.size()));
  put64(k, imm_seed::told_identity()), put64(k, imm_seed::records_identity());
  for (const Listed& l : files) {
    put32(k, l.n), put32(k, l.length), put_text(k, l.path), put_text(k, l.source);
    if (l.source.compare(0, 4, "mod ") == 0) {
      const auto d = read_whole(l);
      put64(k, d.size()), put64(k, xxh3_hash_s(d.data(), d.size()));
    }
  }
  return k;
}
std::filesystem::path kept_path() {
  const char* dir = core::config().dataDir;
  return dir != nullptr && *dir != 0 ? io::fs_path_from_string(dir) / "fzr_walk.bin" : std::filesystem::path{};
}
// the kept result for `key` into w: true when the file is there, whole, and its key is `key` byte for byte
bool read_kept(const std::vector<uint8_t>& key, Walk& w) {
  const auto path = kept_path();
  if (path.empty())
    return false;
  std::vector<uint8_t> b;
  if (FILE* f = std::fopen(path.string().c_str(), "rb")) {
    uint8_t chunk[1 << 16];
    for (size_t n; (n = std::fread(chunk, 1, sizeof chunk, f)) != 0;)
      b.insert(b.end(), chunk, chunk + n);
    std::fclose(f);
  }
  size_t at = 0;
  bool ok = true;
  const auto take = [&](void* out, size_t n) {
    if (!ok || at + n > b.size())
      return ok = false;
    std::memcpy(out, b.data() + at, n), at += n;
    return true;
  };
  const auto u32 = [&] { uint32_t v = 0; take(&v, 4); return v; };
  const auto u64 = [&] { uint64_t v = 0; take(&v, 8); return v; };
  const auto text = [&] {
    const uint32_t n = u32();
    std::string s;
    if (ok && at + n <= b.size())
      s.assign(reinterpret_cast<const char*>(b.data() + at), n), at += n;
    else
      ok = false;
    return s;
  };
  char magic[8];
  if (!take(magic, 8) || std::memcmp(magic, kKeptMagic, 8) != 0)
    return false;
  const uint32_t keyBytes = u32();
  if (!ok || keyBytes != key.size() || at + keyBytes > b.size() || std::memcmp(b.data() + at, key.data(), keyBytes) != 0)
    return false;  // (another disc, another mod set, another build: walked again)
  at += keyBytes;
  Walk k;
  k.files = u64(), k.archives = u64(), k.models = u64(), k.meshes = u64(), k.lists = u64(), k.refused = u64(), k.hooked = u64();
  k.bytes = u64();
  const uint32_t nKeys = u32();
  if (!ok || nKeys > (1u << 20) || at + size_t(nKeys) * sizeof(gx::PipelineConfig) > b.size())
    return false;
  k.keys.resize(nKeys);
  take(k.keys.data(), size_t(nKeys) * sizeof(gx::PipelineConfig));
  k.fileOf.resize(nKeys);
  for (auto& f : k.fileOf)
    f = text();
  const uint32_t nClasses = u32();
  for (uint32_t c = 0; ok && c < nClasses; ++c) {
    auto& ids = k.byClass[text()];
    const uint32_t n = u32();
    for (uint32_t i = 0; ok && i < n; ++i)
      ids.insert(u64());
  }
  k.seedFileMade = u64();
  const uint32_t nSeed = u32();
  if (!ok || nSeed > (1u << 20) || at + size_t(nSeed) * sizeof(gx::PipelineConfig) > b.size())
    return false;
  k.seedPart.resize(nSeed);
  take(k.seedPart.data(), size_t(nSeed) * sizeof(gx::PipelineConfig));
  if (!ok || at != b.size())
    return false;
  for (const auto& key2 : k.keys)
    k.forms.insert(gen::form_id(key2));
  w = std::move(k);
  return true;
}
void write_kept(const std::vector<uint8_t>& key, const Walk& w) {
  const auto path = kept_path();
  if (path.empty())
    return;
  std::vector<uint8_t> b(kKeptMagic, kKeptMagic + 8);
  put32(b, static_cast<uint32_t>(key.size()));
  b.insert(b.end(), key.begin(), key.end());
  for (const uint64_t v : {w.files, w.archives, w.models, w.meshes, w.lists, w.refused, w.hooked, w.bytes})
    put64(b, v);
  put32(b, static_cast<uint32_t>(w.keys.size()));
  const auto* kp = reinterpret_cast<const uint8_t*>(w.keys.data());
  b.insert(b.end(), kp, kp + w.keys.size() * sizeof(gx::PipelineConfig));
  for (size_t i = 0; i < w.keys.size(); ++i)
    put_text(b, i < w.fileOf.size() ? w.fileOf[i] : std::string{});
  put32(b, static_cast<uint32_t>(w.byClass.size()));
  for (const auto& [c, ids] : w.byClass) {
    put_text(b, c), put32(b, static_cast<uint32_t>(ids.size()));
    for (const uint64_t id : ids)
      put64(b, id);
  }
  put64(b, w.seedFileMade), put32(b, static_cast<uint32_t>(w.seedPart.size()));
  const auto* sp = reinterpret_cast<const uint8_t*>(w.seedPart.data());
  b.insert(b.end(), sp, sp + w.seedPart.size() * sizeof(gx::PipelineConfig));
  const auto tmp = std::filesystem::path(path.string() + ".tmp");
  bool ok = false;
  if (FILE* f = std::fopen(tmp.string().c_str(), "wb")) {
    ok = std::fwrite(b.data(), 1, b.size(), f) == b.size();
    ok = std::fclose(f) == 0 && ok;
  }
  std::error_code ec;
  if (ok)
    std::filesystem::rename(tmp, path, ec);
  if (!ok || ec)
    std::fprintf(stderr, "[fzr-walk] (gpu-1 C) the kept result could not be written to %s\n", path.string().c_str());
}

// the table's model files, every .gma / .arc in table order, through the host's disc layer; or the kept result of the last walk of
// exactly these files
void run() {
  Walk w;
  const double t0 = now_ms();
  g_writes = handlers::list_writes();
  double reading = 0, keying = 0;
  std::vector<Listed> files;
  const bool sourced = listed_files(files);
  uint32_t mods = 0;
  for (const Listed& l : files)
    mods += l.source.compare(0, 4, "mod ") == 0 ? 1u : 0u;
  std::vector<uint8_t> key;
  if (sourced) {
    const double k0 = now_ms();
    key = kept_key(files);
    keying = now_ms() - k0;
  }
  if (sourced && read_kept(key, w)) {
    g_from = fmt::format("KEPT (fzr_walk.bin: the last walk's result for exactly these {} model files, {} of them a mod's; key {} bytes "
                         "made in {:.0f} ms)", files.size(), mods, key.size(), keying);
  } else {
    for (const Listed& l : files) {
      const double r0 = now_ms();
      const auto d = read_whole(l);
      w.bytes += d.size(), reading += now_ms() - r0;
      if (l.gma)
        walk_gma(l.lz ? av_lz(d) : d, l.path, w);
      else
        walk_arc(l.lz ? av_lz(d) : d, l.path, w);
    }
    {  // (gpu-2) THE SEED's PART: the rule over the records file's and the walk's records, here on the walk's thread, kept with it
      const double s0 = now_ms();
      size_t fileMade = 0;
      imm_seed::walk_part(w.imm, w.seedPart, &fileMade);
      w.seedFileMade = fileMade, w.seedMs = now_ms() - s0;
    }
    if (sourced)
      write_kept(key, w);
    g_from = fmt::format("WALKED ({} model files through the host's disc layer, {} of them a mod's; {})", files.size(), mods,
                         sourced ? "kept for the next start" : "NOT KEPT: the host said no source for a file");
  }
  w.readMs = reading, w.walkMs = now_ms() - t0;
  // (render1-a3s12, step 2 (a)) THE WALK's FORMS SHAPED HERE, on the walk's own thread below normal (never on the stream thread):
  // feed() then only takes them in
  {
    const double s0 = now_ms();
    thread::set_background(true);
    g_shapedN = gen::shape_ahead(w.keys.data(), w.keys.size(), gen::Head::Own);
    g_shapeMs = now_ms() - s0;
  }
  {  // (render1-a3r7) THE KEY SET's SIGNATURE (the image's walk and a folder's of the same disc give the same: main's (a) check)
    std::vector<uint64_t> ids(w.forms.begin(), w.forms.end());
    std::sort(ids.begin(), ids.end());
    std::fprintf(stderr, "[fzr-walk] (render1-a3r7) the walk's keys %s: %llu files, %zu keys (forms), the key set's signature %016llx; "
                 "(render1-vk155) told under the list call's write states (colour / alpha):%s%s%s%s\n",
                 g_from.c_str(), (unsigned long long)w.files, w.keys.size(),
                 (unsigned long long)xxh3_hash_s(ids.data(), ids.size() * sizeof(uint64_t)), (g_writes & 8u) != 0 ? " on/on" : "",
                 (g_writes & 4u) != 0 ? " on/off" : "", (g_writes & 2u) != 0 ? " off/on" : "", (g_writes & 1u) != 0 ? " off/off" : "");
  }
  g_w = std::move(w);
  g_readyAt = gfx::ms_since_process_start();
  g_state.store(2, std::memory_order_release);
}
}  // namespace

namespace {
// (render1-a3s3, S1; decisions 19 and 27) THE IMMEDIATE SEED told ahead, ONE call a run: the seed's configs' route forms started now
// for the scene's layout (imm_forms::told_take_now); a later layout's ask (batch.cpp layout_ahead -> imm_forms::layout_ahead) starts them for it
// (with no walk: told only; the route's first draw for the scene's layout takes them in, imm_forms.cpp ahead_take, as the host's sets)
void seed_tell(const char* how, bool now = true) noexcept {
  const std::vector<gx::PipelineConfig>& seed = imm_seed::all();  // (render1-a3r9, item 2b: in place, never copied)
  if (!seed.empty()) {
    imm_forms::told_ahead_kept(seed.data(), seed.size());  // (keyed as every route draw: the config's plain hash; render1-a3s4)
    if (now)
      imm_forms::told_take_now();
  }
  std::fprintf(stderr, "[fzr-walk] (render1-a3s3) the immediate seed told ahead %s: %zu keys\n", how, seed.size());
  if (!on())
    imm_seed::add(nullptr);  // (gpu-2: no walk, no walk part: the seed is complete as it is)
}
}  // namespace

void set_reader(const Reader& reader) noexcept {
  if (g_readerTold.load(std::memory_order_acquire) || reader.entry == nullptr || reader.read == nullptr)
    return;  // (once, before the start: the walk's thread reads it unlocked after)
  g_reader = reader;
  g_readerTold.store(true, std::memory_order_release);
}
bool on() noexcept { return g_readerTold.load(std::memory_order_acquire); }

void feed() noexcept {
  const int s = g_state.load(std::memory_order_acquire);
  if (s == 3)
    return;
  {
    // (render1-a3r7, main's (b)) THE SEED's TELL DOES NOT WAIT ON THE WALK: the immediate seed is told ahead under the up-front
    // preparation, once, at the first frame (taken now: no draw takes it after the cut, render1-vk102). (render1-vk105, STAGE 2
    // session 3: with a walk too. Told at the walk's end, the first frames' immediate rows (the start screen, ~12 frames before the
    // disc was read) asked their forms before any was told and were counted "not in the seed": 17 forms and 10 twins, every one in
    // the seed. The seed is a file beside the program: nothing of it waits on the disc)
    static bool s_told = false;
    if (!s_told)
      s_told = true, seed_tell(on() ? "at the first frame (the walk's forms follow)" : "with no walk (no disc named for it)");
    if (!on())
      return;
  }
  if (s == 0) {
    g_state.store(1, std::memory_order_relaxed);
    g_thread = std::thread(run);
    g_thread.detach();
    return;
  }
  if (s != 2)
    return;
  static bool s_part = false;
  if (!s_part) {  // (gpu-2) THE SEED's PART the walk adds, told once the walk is ready (kept with its result, or made by its thread)
    s_part = true;
    imm_seed::add(&g_w.seedPart);
    std::fprintf(stderr, "[fzr-walk] (gpu-2) THE SEED's WALK PART: %zu keys the walk's records add to the build's %zu (the rule over the "
                 "records file and the walk's %zu records, one a list's key as the game's GX state holds it); the records file's caller-0 keys "
                 "the walk also makes %llu; %s; told at %.0f ms\n", g_w.seedPart.size(), imm_seed::all().size(), g_w.imm.size(),
                 (unsigned long long)g_w.seedFileMade, g_w.imm.empty() ? "kept with the walk's result" :
                 fmt::format("made on the walk's thread in {:.0f} ms", g_w.seedMs).c_str(), gfx::ms_since_process_start());
  }
  const double t0 = now_ms();
  const uint8_t was = pipeline_source(1);  // (render1-a3l probe)
  // (render1-a3s12, step 2 (a)) THE FORMS TAKEN IN BY A BUDGET A FRAME (kFeedBudgetMs of the stream thread's frame; the forms
  // were shaped on the walk's thread): the rest at the next frames, so the stream's frame never holds for the walk
  while (g_fedKeys < g_w.keys.size()) {
    const auto& k = g_w.keys[g_fedKeys++];
    if (gen::prepare(k, gen::Head::Own) != nullptr)  // (the entries' head: models_entry.cpp learns every baked list's form under it)
      ++g_learnt;
    if (now_ms() - t0 >= kFeedBudgetMs)
      break;
  }
  pipeline_source(was);
  g_feedMs += now_ms() - t0, ++g_feedFrames;
  if (g_fedKeys < g_w.keys.size())
    return;
  if (imm_forms::told_waiting())
    return;  // (gpu-2: the seed's walk part not all queued to the makers yet: the walk's hand-over waits for it)
  // (render1-vk105: the immediate seed was told here, with the walk's forms; it is told at the first frame now, above: the cover still
  // holds for both, prepare_told(2) the seed's and prepare_told(4) the walk's below)
  g_fedAt = gfx::ms_since_process_start();
  std::fprintf(stderr, "[fzr-walk] (render1-a3s12) the walk's forms: %zu shaped on the walk's thread in %.0f ms; taken in on the "
               "stream thread over %u frames, %.1f ms in all (at most %.1f ms a frame and the seed's tell)\n",
               g_shapedN, g_shapeMs, g_feedFrames, g_feedMs, kFeedBudgetMs);
  g_state.store(3, std::memory_order_release);
  prepare_told(4);
  line();
}

uint32_t nearest_diff(const gx::PipelineConfig& key, const char** file) noexcept {
  if (file != nullptr)
    *file = "(none)";
  if (g_state.load(std::memory_order_acquire) < 2)
    return ~0u;
  uint32_t best = ~0u;
  bool any = false;
  const gx::PipelineConfig ck = form_key::canonical(key);  // (render1-vk52: the walk's keys are canonical)
  for (size_t i = 0; i < g_w.keys.size(); ++i)
    if (const uint32_t m = diff_of(ck, g_w.keys[i]); !any || std::popcount(m) < std::popcount(best)) {
      best = m, any = true;
      if (file != nullptr && i < g_w.fileOf.size())
        *file = g_w.fileOf[i].c_str();
    }
  return best;
}
bool ready() noexcept { return g_state.load(std::memory_order_acquire) >= 2; }
bool probes() noexcept {
  static const bool s_on = [] {
    const char* v = std::getenv("AURORA_FZR_PACKET_CHECK");  // (the packet check's run: no word of its own)
    return v != nullptr && v[0] == '1';
  }();
  return s_on;
}
bool walked(const gx::PipelineConfig& key) noexcept {
  const uint64_t id = gen::form_id(key);
  g_routeSeen.insert(id);
  if (g_state.load(std::memory_order_acquire) < 2)
    return false;
  const bool w = g_w.forms.count(id) != 0;
  if (probes())
    (void)collapse(key, false);  // (render1-a3l probe; render1-a3s12: off the hot path but in the packet check's run)
  if (w)
    g_routeWalked.insert(id);
  else if (g_missed.insert(id).second) {
    uint32_t best = UINT32_MAX;
    const gx::PipelineConfig* bk = nullptr;
    const gx::PipelineConfig ck = form_key::canonical(key);  // (render1-vk52: the walk's keys are canonical)
    for (const auto& k : g_w.keys)
      if (const uint32_t m = diff_of(ck, k); bk == nullptr || std::popcount(m) < std::popcount(best))
        best = m, bk = &k;
    ++g_missMask[best];
    static uint32_t told = 0;
    if (bk != nullptr && (best & ~(16u | 1024u)) == 0 && told++ < 8) {  // (the probe: the channels / blend that differ, a few)
      std::string t;
      for (const auto* c : {&ck, bk}) {
        t += c == &ck ? " route" : " | walk";
        for (const auto& ch : c->shaderConfig.colorChannels)
          t += " [" + std::to_string(ch.matSrc) + std::to_string(ch.ambSrc) + std::to_string(ch.diffFn) + std::to_string(ch.attnFn) +
               std::to_string(ch.lightingEnabled) + "]";
        t += " blend " + std::to_string(c->blendMode) + "/" + std::to_string(c->blendFacSrc) + "/" + std::to_string(c->blendFacDst) + "/" +
             std::to_string(c->blendOp);
      }
      std::fprintf(stderr, "[fzr-walk] (render1-a3k probe) a route form not walked, parts %u: (mat amb diff attn lit a channel)%s\n", best, t.c_str());
    }
    if ((best & 2u) != 0 && bk != nullptr) {
      uint32_t a = 0;
      (void)diff_of(ck, *bk, &a);
      ++g_missAttr[a];
    }
  }
  return w;
}

void line() noexcept {
  if (!on())
    return;
  {
    std::lock_guard lock{g_rlock};
    std::string t;
    for (const auto& [x, n] : g_rmFlagXor)
      t += fmt::format(" {:x}:{}", x, n);
    std::string sg;
    for (const auto& [x, n] : g_rmValSig)
      sg += fmt::format(" {:x}:{}", x, n);
    std::fprintf(stderr, "[fzr-walk] (render1-a3l probe) THE RECORDS COMPARE: route meshes %zu (distinct records x flags x Program), their "
                 "Program walked %llu; not walked: B same records on the disc %llu (values signature:%s), C other render flags %llu (xor:%s), "
                 "D not on the walked disc %llu; the colour attribute's flag 0x100: the walk set it on %llu meshes (%llu had it), the route's meshes with the attribute "
                 "%llu with / %llu without it, without the attribute %llu with / %llu without\n", g_routeMeshes.size(), (unsigned long long)g_rmScWalked, (unsigned long long)g_rmSame,
                 sg.c_str(), (unsigned long long)g_rmFlags, t.c_str(), (unsigned long long)g_rmNone, (unsigned long long)g_clr0Set,
                 (unsigned long long)g_clr0Had, (unsigned long long)g_rClr0[1], (unsigned long long)g_rClr0[0], (unsigned long long)g_rNoClr0[1],
                 (unsigned long long)g_rNoClr0[0]);
    std::string bo;
    for (const auto& [k, n] : g_blendOther)
      bo += fmt::format(" mode {} src {} dst {}: {}", k >> 8, k >> 4 & 15, k & 15, n);
    std::fprintf(stderr, "[fzr-walk] (render1-a3l probe) THE KEY COLLAPSED: %zu forms; the destination alpha dropped %zu; and the cull %zu; and "
                 "the blend classed (opaque / one premultiplied / other) %zu; and z update %zu; blends not covered (keys):%s; THE ROUTE's forms under the collapsed key (blend classed): %zu, walked %zu; and z too: %zu, walked %zu\n", g_w.keys.size(),
                 g_collapse[0].size(), g_collapse[1].size(), g_collapse[2].size(), g_collapse[3].size(), bo.c_str(), g_routeC[0].size(), g_routeCWalked[0].size(), g_routeC[1].size(), g_routeCWalked[1].size());
    static size_t told = 0;
    for (; told < g_rmTold.size(); ++told)
      std::fprintf(stderr, "[fzr-walk] (render1-a3l probe) not walked, %s\n", g_rmTold[told].c_str());
  }
  std::string miss;
  for (const auto& [m, n] : g_missMask)
    miss += " " + std::to_string(m) + ":" + std::to_string(n);
  for (const auto& [m, n] : g_missAttr)
    miss += " attrs " + std::to_string(m) + ":" + std::to_string(n);
  size_t seenWalked = 0;
  if (g_state.load(std::memory_order_acquire) >= 2)
    for (const uint64_t id : g_routeSeen)
      seenWalked += g_w.forms.count(id);
  std::string cls;
  for (const auto& [c, s] : g_w.byClass)
    cls += " " + (c.empty() ? std::string("(root)") : c) + " " + std::to_string(s.size()) + ";";
  std::fprintf(stderr, "[fzr-walk] (render1-a3k) THE WALK FROM THE DISC's GMA FILES: %llu files (%llu archives), %llu models, %llu meshes, "
               "%llu lists (refused %llu, a hook not ported %llu); %zu forms (keys a layout) learnt %llu, by the file's folder:%s; read %.0f MB "
               "in %.0f ms (%.0f ms reading), keys ready at %.0f ms, learnt in %.0f ms at %.0f ms after the process started; the route's "
               "forms met %zu, from the walk %zu, NOT from the walk %zu (the nearest walk key's differing parts, disc_walk.cpp diff_of -> forms:%s); "
               "(render1-a3i5) the route's forms in the walk's set at this line (a form met before the keys were ready too) %zu\n",
               (unsigned long long)g_w.files, (unsigned long long)g_w.archives, (unsigned long long)g_w.models, (unsigned long long)g_w.meshes,
               (unsigned long long)g_w.lists, (unsigned long long)g_w.refused, (unsigned long long)g_w.hooked, g_w.keys.size(),
               (unsigned long long)g_learnt, cls.c_str(), g_w.bytes / 1e6, g_w.walkMs, g_w.readMs, g_readyAt, g_feedMs, g_fedAt,
               g_routeSeen.size(), g_routeWalked.size(), g_routeSeen.size() - g_routeWalked.size(), miss.c_str(), seenWalked);
}
}  // namespace aurora::fzr::disc_walk
