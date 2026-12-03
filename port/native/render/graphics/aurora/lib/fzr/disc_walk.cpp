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
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#include "../gfx/hash.hpp"
#include "../gfx/pipeline_cache.hpp"
#include "../gx/pipeline.hpp"
#include "batch.hpp"
#include "form_key.hpp"
#include "gen.hpp"
#include "gma.hpp"
#include "handlers.hpp"  // (render1-vk155: the list call's write states)
#include "material.hpp"
#include "imm_forms.hpp"  // (render1-a3s3, S1: told_ahead / told_take_now)
#include "imm_seed.hpp"   // (render1-a3s3, S1: the seed told with the walk)

namespace aurora::fzr::disc_walk {
namespace {
uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }

const char* disc() noexcept {
  static const char* d = [] {
    const char* v = std::getenv("AURORA_FZR_DISC");
    return v != nullptr && v[0] != '\0' ? v : nullptr;
  }();
  return d;
}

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
bool g_folder = false;        // (render1-a3r7) the disc named is a game folder (sys/fst.bin + files/)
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

// the ISO's file table (the disc header's FST at +0x424 / +0x428), every .gma / .arc file in disc order
void run() {
  Walk w;
  const double t0 = now_ms();
  g_writes = handlers::list_writes();
  double reading = 0;
  // the file table's entries in disc order: a file's lower-case path (the walk's names: folders, classes) and its own spelling (a
  // folder disc's file name), its data by `data(spelt, offset, size)`
  const auto walk_fst = [&w](const std::vector<uint8_t>& fst, const auto& data) {
    const uint32_t count = fst.size() >= 12 ? be32(fst.data() + 8) : 0;
    const size_t names = size_t(count) * 12;
    std::vector<std::pair<std::string, uint32_t>> stack{{"", count}};
    std::vector<std::string> spelt{""};
    for (uint32_t i = 1; i < count && names <= fst.size(); ++i) {
      while (stack.size() > 1 && i >= stack.back().second)
        stack.pop_back(), spelt.pop_back();
      const uint8_t* e = fst.data() + i * 12;
      const uint32_t no = be32(e) & 0xFFFFFFu, a = be32(e + 4), b = be32(e + 8);
      std::string nm, sp;
      for (size_t k = names + no; k < fst.size() && fst[k] != 0; ++k)
        sp.push_back(static_cast<char>(fst[k])), nm.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(fst[k]))));
      const std::string path = stack.back().first + nm;
      if (e[0] != 0) {
        stack.emplace_back(path + "/", b);
        spelt.push_back(spelt.back() + sp + "/");
        continue;
      }
      const auto ends = [&](const char* s) { const size_t n = std::strlen(s); return path.size() >= n && path.compare(path.size() - n, n, s) == 0; };
      if (ends(".gma") || ends(".gma.lz")) {
        auto d = data(spelt.back() + sp, a, b);
        walk_gma(ends(".lz") ? av_lz(d) : d, path, w);
      } else if (ends(".arc") || ends(".arc.lz")) {
        auto d = data(spelt.back() + sp, a, b);
        walk_arc(ends(".lz") ? av_lz(d) : d, path, w);
      }
    }
  };
  // (render1-a3r7, main's (a)) A FOLDER DISC: a game folder as the host opens one (app_disc.c: sys/fst.bin, the image's own table, and
  // files/<the table's path>): the same table walked, each file read whole from files/; the same forms as the image's walk
  const std::string root = disc();
  const auto whole = [&w, &reading](const std::string& path) {
    const double r0 = now_ms();
    std::vector<uint8_t> b;
    if (FILE* f = std::fopen(path.c_str(), "rb")) {
      std::fseek(f, 0, SEEK_END);
      const long n = std::ftell(f);
      std::fseek(f, 0, SEEK_SET);
      b.resize(n > 0 ? static_cast<size_t>(n) : 0u);
      b.resize(std::fread(b.data(), 1, b.size(), f));
      std::fclose(f);
    }
    w.bytes += b.size(), reading += now_ms() - r0;
    return b;
  };
  if (auto fst = whole(root + "/sys/fst.bin"); !fst.empty()) {
    g_folder = true;
    walk_fst(fst, [&](const std::string& spelt, uint32_t, uint32_t) { return whole(root + "/files/" + spelt); });
  } else if (FILE* f = std::fopen(disc(), "rb")) {
    const auto read = [f, &w, &reading](uint64_t at, size_t n) {
      const double r0 = now_ms();
      std::vector<uint8_t> b(n);
#ifdef _WIN32
      _fseeki64(f, static_cast<long long>(at), SEEK_SET);
#else
      fseeko(f, static_cast<off_t>(at), SEEK_SET);
#endif
      b.resize(std::fread(b.data(), 1, n, f));
      w.bytes += b.size(), reading += now_ms() - r0;
      return b;
    };
    const auto h = read(0, 0x440);
    if (h.size() == 0x440)
      walk_fst(read(be32(h.data() + 0x424), be32(h.data() + 0x428)), [&](const std::string&, uint32_t a, uint32_t b) { return read(a, b); });
    std::fclose(f);
  } else
    std::fprintf(stderr, "[fzr-walk] !!! the disc %s could not be opened: the walk makes nothing !!!\n", disc());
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
    std::fprintf(stderr, "[fzr-walk] (render1-a3r7) the walk read a disc %s: %llu files, %zu keys (forms), the key set's signature %016llx; "
                 "(render1-vk155) told under the list call's write states (colour / alpha):%s%s%s%s\n",
                 g_folder ? "FOLDER (sys/fst.bin + files/)" : "IMAGE", (unsigned long long)w.files, w.keys.size(),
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
}
}  // namespace

bool on() noexcept { return disc() != nullptr; }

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
