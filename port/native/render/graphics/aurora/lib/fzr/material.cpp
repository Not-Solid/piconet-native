// fzr::material (material.hpp): our own WGSL materials from a GMA mesh's records. The layer kinds and ops are the drawing
// library's (fn_80075908, fn_80076CD4, fn_80075D48, fn_80076238, fn_8007698C; the stage editor's
// fzgx-docs/research/layer-blending.md has every bit with its citation); the shader is ours, in floats (no 8-bit TEV rounding).
#include "material.hpp"

#include <atomic>
#include "imm_forms.hpp"  // (nogx6y: told_ahead)
#include "batch.hpp"
#include "table.hpp"

#include "../gfx/hash.hpp"
#include "../gfx/pipeline_cache.hpp"
#include "../internal.hpp"
#include "../gx/gx.hpp"
#include "../gx/recomp.hpp"
#include "../thread.hpp"  // (render1-a3s13, (B): the told sets' shaper below normal)
#include "../screen/screen.hpp"
#include "../vk/sets.hpp"
#include "../vk/textures.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <future>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace aurora::fzr::material {
namespace {
uint32_t be32(const uint8_t* p) noexcept { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint16_t be16(const uint8_t* p) noexcept { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
const uint8_t* guest(uint32_t address, uint32_t size) noexcept {
  const void* data = nullptr;
  uint32_t avail = 0;
  if (address == 0 || !gx::recomp::resolve_guest_address(address, size, &data, &avail) ||
      data == nullptr || avail < size)
    return nullptr;
  return static_cast<const uint8_t*>(data);
}
}  // namespace

bool read(const Source& src, Records& out) noexcept {
  const uint8_t* model = guest(src.model, 8);
  const uint8_t* mesh = guest(src.mesh, 0x60);
  if (model == nullptr || mesh == nullptr)
    return false;
  out = {};
  out.modelAttrs = be32(model + 4);
  out.renderFlags = be32(mesh + 0x00);
  out.matColor = be32(mesh + 0x04), out.ambColor = be32(mesh + 0x08), out.specColor = be32(mesh + 0x0C);
  out.alpha = mesh[0x11];
  out.layerCount = mesh[0x12];
  out.dlFlags = mesh[0x13];
  out.vtxAttrs = be32(mesh + 0x1C);
  uint32_t d = be32(mesh + 0x3C);
  std::memcpy(&out.distortion, &d, 4);
  out.blend = be32(mesh + 0x40);
  const uint32_t n = out.layerCount < 3 ? out.layerCount : 3;
  for (uint32_t i = 0; i < n; ++i) {
    const uint16_t index = be16(mesh + 0x16 + 2 * i);
    if (index == 0xFFFF)
      break;
    const uint8_t* l = guest(src.layers + 0x20u * index, 0x20);
    if (l == nullptr)
      return false;
    auto& r = out.layer[i];
    r.flags = be32(l + 0x00);
    r.texture = be16(l + 0x04);
    r.lodBias = static_cast<int8_t>(l[0x06]);
    r.aniso = l[0x07];
    r.texObj = be32(l + 0x08);
    r.reflK = l[0x0C];
    r.combine = be32(l + 0x10);
  }
  return true;
}

namespace {
// (one rule for both inputs: `at_attr(a, desc, cnt, type, frac)` gives attribute a's descriptor and format)
struct AttrIn {
  GXAttrType desc;
  int cnt;
  GXCompType type;
  uint8_t frac;
};
template <typename F>
bool layout_of(F&& attr_in, VertexLayout& out) noexcept {
  using namespace aurora::gx;
  out = {};
  uint32_t at = 0;
  const auto typeSize = [](GXCompType t) -> uint32_t { return t == GX_U8 || t == GX_S8 ? 1u : t == GX_F32 ? 4u : 2u; };
  for (int a = GX_VA_PNMTXIDX; a <= GX_VA_TEX7; ++a) {
    const AttrIn f = attr_in(a);
    const auto desc = f.desc;
    if (desc == GX_NONE)
      continue;
    if (desc != GX_DIRECT)
      return false;  // (indexed attributes: not a retained mesh's)
    if (a == GX_VA_PNMTXIDX) {
      out.pnmtxAt = static_cast<uint8_t>(at), at += 1;
    } else if (a < GX_VA_POS) {
      at += 1;  // (a texture matrix index: not read)
    } else if (a == GX_VA_POS) {
      if (f.cnt != GX_POS_XYZ)
        return false;
      out.posAt = static_cast<uint8_t>(at), out.posType = static_cast<uint8_t>(f.type), out.posFrac = f.frac;
      at += 3 * typeSize(f.type);
    } else if (a == GX_VA_NRM || a == GX_VA_NBT) {
      if (f.type != GX_F32 && f.type != GX_S16 && f.type != GX_S8)
        return false;
      out.nrmAt = static_cast<uint8_t>(at), out.nrmType = static_cast<uint8_t>(f.type);
      out.nrmNbt = a == GX_VA_NBT || f.cnt != GX_NRM_XYZ;
      at += (out.nrmNbt ? 9u : 3u) * typeSize(f.type);
    } else if (a == GX_VA_CLR0 || a == GX_VA_CLR1) {
      uint32_t size;
      switch (f.type) {
      case GX_RGB565: case GX_RGBA4: size = 2; break;
      case GX_RGB8: case GX_RGBA6: size = 3; break;
      default: size = 4; break;
      }
      if (a == GX_VA_CLR0) {
        if (f.type != GX_RGBA8 && f.type != GX_RGB8 && f.type != GX_RGBX8)
          return false;
        out.clrAt = static_cast<uint8_t>(at), out.clrType = static_cast<uint8_t>(f.type);
      }
      at += size;
    } else {
      const uint32_t t = a - GX_VA_TEX0;
      if (t < 3) {
        if (f.cnt != GX_TEX_ST)
          return false;
        out.texAt[t] = static_cast<uint8_t>(at), out.texType[t] = static_cast<uint8_t>(f.type), out.texFrac[t] = f.frac;
      }
      at += (f.cnt == GX_TEX_ST ? 2u : 1u) * typeSize(f.type);
    }
  }
  if (at == 0 || at > 255)
    return false;
  out.stride = static_cast<uint8_t>(at);
  return true;
}

}  // namespace
bool vertex_layout(uint8_t fmt, VertexLayout& out) noexcept {
  using namespace aurora::gx;
  if (fmt >= MaxVtxFmt)
    return false;
  // STEP F (nogx4e): the GX path's vertex formats are gone: a layout comes from a draw's KEY (the overload below); none here, counted
  (void)out;
  gone_default();
  return false;
}
// (engine9, CUTOUT M1) the same layout from a draw's KEY (its shader config's attributes, as gx populate_pipeline_config made them:
// the descriptor, the component count as a number, the type, the fraction): no read of the GX path's state
bool vertex_layout(const gx::PipelineConfig& key, VertexLayout& out) noexcept {
  using namespace aurora::gx;
  return layout_of([&](int a) {
    const auto& m = key.shaderConfig.attrs[a];
    int cnt = 0;  // (back to the GXCompCnt the rule reads: comp_cnt_count's inverse for the attributes it tests)
    if (a == GX_VA_POS)
      cnt = m.cnt == 3 ? GX_POS_XYZ : GX_POS_XY;
    else if (a == GX_VA_NRM || a == GX_VA_NBT)
      cnt = m.cnt == 3 ? GX_NRM_XYZ : m.nbt3 ? GX_NRM_NBT3 : GX_NRM_NBT;
    else if (a >= GX_VA_TEX0 && a <= GX_VA_TEX7)
      cnt = m.cnt == 2 ? GX_TEX_ST : GX_TEX_S;
    return AttrIn{static_cast<GXAttrType>(m.attrType), cnt, static_cast<GXCompType>(m.compType), m.frac};
  }, out);
}

bool describe(const Records& rec, const Site& site, const VertexLayout& vtx, Desc& out, const char** why) noexcept {
  const auto no = [&](const char* w) { if (why != nullptr) *why = w; return false; };
  out = {};
  // (a stitched model, attr 4, is ours since batch 4c: its vertices' matrix index picks a bone in the batch vertex stage
  // (material.hpp "STITCHED meshes"; the engine gives it back off batches); a skinned one, attr 8, is drawn by fn_800786B0)
  if ((rec.modelAttrs & 0x8u) != 0)
    return no("skinned model");
  if ((rec.renderFlags & 0x200u) != 0)
    return no("indirect distortion");
  const uint32_t rf = rec.renderFlags;
  out.lit = (rf & 1u) == 0;
  out.vtxColor = (rf & 0x100u) != 0 && vtx.clrAt != 0xFF;
  out.matColor = (rf & 0x88u) != 0;
  out.fog = (rf & 4u) == 0;
  out.cull = site.cull;
  out.blendSrc = (rf & 0x20u) != 0 ? static_cast<uint8_t>(rec.blend & 0xFu) : 4u;  // (GX_BL_SRCALPHA)
  out.blendDst = (rf & 0x40u) != 0 ? static_cast<uint8_t>((rec.blend >> 4) & 0xFu) : 5u;  // (GX_BL_INVSRCALPHA)
  if (out.blendSrc > 7 || out.blendDst > 7)
    return no("blend factor");
  out.zCompare = site.zCompare, out.zUpdate = site.zUpdate;
  out.dstAlpha = site.alphaWrite && site.alphaMode != 0 ? site.dstAlpha : 0;
  out.alphaMode = out.dstAlpha ? site.alphaMode : 0;
  out.alphaWrite = site.alphaWrite;
  out.alphaReg = out.vtxColor && site.alphaReg;
  out.vtx = vtx;
  if (vtx.posType > 4)
    return no("position type");
  const bool simple = (rf & 0x80u) != 0;
  uint32_t n = 0;
  for (uint32_t i = 0; !simple && i < rec.layerCount && i < 3; ++i) {
    const auto& r = rec.layer[i];
    if (r.texObj == 0)
      continue;  // (the game skips a layer without its texture)
    if (n >= kLayers)
      return no("specular: a fifth texture");
    auto& l = out.layer[n];
    l.texCoord = static_cast<uint8_t>(n);
    const uint32_t f = r.flags;
    if ((f & 1u) != 0) {
      l.kind = static_cast<uint8_t>(Kind::Reflection);
      l.reflMul = (f & 0x400000u) != 0;
      if (vtx.nrmAt == 0xFF)
        return no("reflection without normals");
    } else if ((f & 0x8000u) != 0) {
      // world specular (fn_8007698C): the highlight (the game's ramp texture) and the layer's texture: two entries
      if (vtx.nrmAt == 0xFF)
        return no("specular without normals");
      if (n + 2 > kLayers)
        return no("specular: a fifth texture");
      l.kind = static_cast<uint8_t>(Kind::Specular);
      ++n;
      out.layer[n].kind = static_cast<uint8_t>(Kind::SpecularTex);
      out.layer[n].texCoord = static_cast<uint8_t>(n);
    } else if ((f & 0x2000u) != 0) {
      l.kind = static_cast<uint8_t>(Kind::AlphaMask);
      l.maskChannel = static_cast<uint8_t>((f >> 18) & 3u);
      l.scroll = (f & 0x20000u) != 0 ? 1 : 0;  // (alpha masks always use entry 0)
    } else if ((f & 2u) != 0) {
      return no("bump layer (emboss: not a material yet)");
    } else {
      l.kind = static_cast<uint8_t>(Kind::Plain);
      l.colorOp = static_cast<uint8_t>(r.combine & 0xFu);
      l.alphaOp = static_cast<uint8_t>((r.combine >> 4) & 0xFu);
      if (l.colorOp > 4 || l.alphaOp > 5)
        return no("layer op");
      l.scroll = (f & 0x20000u) != 0 ? static_cast<uint8_t>(1u + ((r.combine >> 8) & 3u)) : 0;
    }
    ++n;
  }
  out.layers = static_cast<uint8_t>(n);
  // Opaque only when the blend is a replace for every pixel: SRCALPHA / INVSRCALPHA with alpha 1 everywhere (the caller's proof for
  // the draw's values and textures), no vertex alpha, nothing that writes an alpha below 1 here
  bool alphaOne = site.alphaOne && !site.translucentList && out.blendSrc == 4 && out.blendDst == 5 && site.zUpdate && !out.vtxColor;
  for (uint32_t i = 0; i < n && alphaOne; ++i) {
    const auto& l = out.layer[i];
    if (l.kind == static_cast<uint8_t>(Kind::AlphaMask) ||
        (l.kind == static_cast<uint8_t>(Kind::Plain) && l.alphaOp != 3 && l.alphaOp != 5))
      alphaOne = false;
  }
  out.cls = static_cast<uint8_t>(alphaOne ? Class::Opaque : Class::Blended);
  return true;
}

uint64_t key(const Desc& desc) noexcept { return xxh3_hash_s(&desc, sizeof desc, 0x6d61746c); }

uint32_t gx_stages(const Desc& desc) noexcept {
  uint32_t n = 0;
  for (uint32_t i = 0; i < desc.layers; ++i) {
    const auto& l = desc.layer[i];
    switch (static_cast<Kind>(l.kind)) {
    case Kind::Plain: n += l.colorOp == 4 ? 2 : 1; break;
    case Kind::Bump: n += 2; break;  // (Specular and SpecularTex: a stage each)
    default: n += 1; break;
    }
  }
  return (n == 0 ? 1 : n) + ((desc.post & 3u) != 0 ? 1u : 0u);
}

// ---- the shader ----
namespace {
std::string fetch_vec3(uint8_t type, uint8_t frac, const std::string& at) {
  switch (type) {
  case 4: return fmt::format("vec3f(ldf({0}), ldf({0} + 4u), ldf({0} + 8u))", at);
  case 3: return fmt::format("vec3f(f32(lds16({0})), f32(lds16({0} + 2u)), f32(lds16({0} + 4u))) * {1}", at, 1.0f / float(1u << frac));
  case 2: return fmt::format("vec3f(f32(ldu16({0})), f32(ldu16({0} + 2u)), f32(ldu16({0} + 4u))) * {1}", at, 1.0f / float(1u << frac));
  case 1: return fmt::format("vec3f(f32(lds8({0})), f32(lds8({0} + 1u)), f32(lds8({0} + 2u))) * {1}", at, 1.0f / float(1u << frac));
  default: return fmt::format("vec3f(f32(ld8({0})), f32(ld8({0} + 1u)), f32(ld8({0} + 2u))) * {1}", at, 1.0f / float(1u << frac));
  }
}
std::string fetch_vec2(uint8_t type, uint8_t frac, const std::string& at) {
  switch (type) {
  case 4: return fmt::format("vec2f(ldf({0}), ldf({0} + 4u))", at);
  case 3: return fmt::format("vec2f(f32(lds16({0})), f32(lds16({0} + 2u))) * {1}", at, 1.0f / float(1u << frac));
  case 2: return fmt::format("vec2f(f32(ldu16({0})), f32(ldu16({0} + 2u))) * {1}", at, 1.0f / float(1u << frac));
  case 1: return fmt::format("vec2f(f32(lds8({0})), f32(lds8({0} + 1u))) * {1}", at, 1.0f / float(1u << frac));
  default: return fmt::format("vec2f(f32(ld8({0})), f32(ld8({0} + 1u))) * {1}", at, 1.0f / float(1u << frac));
  }
}
}  // namespace


// THE SETS TOLD AHEAD (the host's gfx::pipelines_ahead, at the library's load): the immediate route's forms of those GX states, made
// on the core's makers under the start's cover (imm_forms::told_ahead). (render1-vk89) The engine's half is deleted with the engine
// (the stage-1 cut deleted the mesh path): it learnt each told state as a Head::Table form that nothing draws, and its hand-over
// (prepare_told(1)) came only from the engine's first draw, which never comes now: the start gate waited out the cover's 20 s guard
namespace {
struct Registration {
  Registration() {
    gfx::set_pipelines_ahead_sink(+[](const gx::PipelineConfig* configs, size_t count, const char* set) {
      imm_forms::told_ahead(configs, count);
      std::fprintf(stderr, "[fzr] gen: set \"%s\" told ahead: %zu GX states\n", set != nullptr ? set : "", count);
    });
  }
} g_registration;
}  // namespace

// ---- the fixed sampler set (stream thread) ----
namespace {
struct SamplerPage {
  std::array<gpu::SamplerDescriptor, kSamplerSet> desc{};
  uint32_t size = 0, made = 0;
  gpu::BindGroup group;
  uint64_t vkSet = 0;  // (render1-vk7: the page's Vulkan content, made for vkMade samplers)
  uint32_t vkMade = 0;
};
std::vector<SamplerPage> g_pages;
constexpr uint32_t kNewest = 64;
std::array<std::atomic<uint64_t>, kNewest> g_newest{};  // (render1-vk93: each page's newest content, read by the render worker)
std::vector<gpu::SamplerDescriptor> g_setAll;  // (every distinct sampler met: for the count)
}  // namespace
uint32_t sampler_places(const gpu::SamplerDescriptor* d, uint32_t count, uint32_t& page) noexcept {
  std::array<gpu::SamplerDescriptor, 8> sd{};  // (table::kMaps: a generated form's draw has up to GX's eight maps)
  count = std::min<uint32_t>(count, 8);
  for (uint32_t i = 0; i < count; ++i) {
    sd[i] = d[i];
    sd[i].compare = gpu::CompareFunction::Undefined;
    bool met = false;
    for (const auto& a : g_setAll)
      met = met || std::memcmp(&a, &sd[i], sizeof a) == 0;
    if (!met)
      g_setAll.push_back(sd[i]);
  }
  const auto find = [](const SamplerPage& pg, const gpu::SamplerDescriptor& x) {
    for (uint32_t k = 0; k < pg.size; ++k)
      if (std::memcmp(&pg.desc[k], &x, sizeof x) == 0)
        return k;
    return UINT32_MAX;
  };
  // the first page that holds them all, else the first with room for the missing ones, else a new page
  for (int pass = 0; pass < 3; ++pass) {
    if (pass == 2)
      g_pages.emplace_back();
    for (uint32_t pi = pass == 2 ? static_cast<uint32_t>(g_pages.size()) - 1 : 0; pi < g_pages.size(); ++pi) {
      auto& pg = g_pages[pi];
      uint32_t missing = 0;
      for (uint32_t i = 0; i < count; ++i) {
        bool before = false;
        for (uint32_t j = 0; j < i; ++j)
          before = before || std::memcmp(&sd[j], &sd[i], sizeof sd[i]) == 0;
        missing += !before && find(pg, sd[i]) == UINT32_MAX ? 1 : 0;
      }
      if (missing != 0 && (pass == 0 || pg.size + missing > kSamplerSet))
        continue;
      uint32_t bits = 0;
      for (uint32_t i = 0; i < count; ++i) {
        uint32_t at = find(pg, sd[i]);
        if (at == UINT32_MAX) {
          at = pg.size++;
          pg.desc[at] = sd[i];
        }
        bits |= at << (4u * i);
      }
      page = pi;
      return bits;
    }
  }
  page = 0;
  return 0;
}
uint64_t vk_sampler_set(uint32_t page) noexcept {
  if (g_pages.empty())
    g_pages.emplace_back();
  auto& pg = g_pages[std::min<size_t>(page, g_pages.size() - 1)];
  if (pg.vkSet == 0 || pg.vkMade != pg.size) {
    vk::sets::Content c;
    std::array<gpu::SamplerDescriptor, kSamplerSet> sd = pg.desc;
    if (pg.size == 0)
      sd[0] = gpu::SamplerDescriptor{};
    for (uint32_t i = 0; i < kSamplerSet && i < vk::sets::kMost; ++i)
      c.h[i] = reinterpret_cast<uint64_t>(vk::tex::sampler_for(sd[i < std::max(pg.size, 1u) ? i : 0]));
    pg.vkSet = vk::sets::id_of(c);
    pg.vkMade = pg.size;
    if (const size_t at = static_cast<size_t>(&pg - g_pages.data()); at < kNewest)
      g_newest[at].store(pg.vkSet, std::memory_order_release);
  }
  return pg.vkSet;
}
uint64_t vk_sampler_newest(uint32_t page) noexcept { return page < kNewest ? g_newest[page].load(std::memory_order_acquire) : 0; }

std::string stats_line() {
  return fmt::format("the sampler set: {} samplers, {} pages", g_setAll.size(), g_pages.size());
}

}  // namespace aurora::fzr::material
