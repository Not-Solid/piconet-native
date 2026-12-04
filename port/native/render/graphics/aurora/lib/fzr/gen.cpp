// fzr::gen (gen.hpp): generated materials. The GLSL is the GX generator's (lib/gx/shader.cpp gen_form); this file gives it the
// engine's side (the head: the core's prelude, the table, the sampler page, the vertex bytes) and keeps the forms.
#include "gen.hpp"
#include "form_key.hpp"  // (kept_of: the one form key)
#include <cstdlib>
#include <cstring>
#include "rec.hpp"
#include "batch.hpp"
#include "material.hpp"
#include "table.hpp"
#include "disc_walk.hpp"
#include "forms.hpp"
#include "uber.hpp"  // (the families: rec::program_of)
#include "stagecpu.hpp"  // (render1-vk33: the in-run A / B subject)

#include "../gfx/hash.hpp"
#include "../gfx/recording.hpp"
#include "../gx/gbuffer.hpp"     // (the adapter only: the motion target's identity words)
#include "../gx/gx.hpp"
#include "../gx/mblur.hpp"       // (the adapter only)
#include "../gx/pipeline.hpp"
#include "../gx/rt_parked.hpp"   // (the adapter only; ray tracing parked: was rt_capture.hpp)
#include "../gx/shader_info.hpp"
#include "../screen/screen.hpp"
#include "../vk/vk.hpp"  // (render1-vk5: AURORA_BACKEND=vk)
#include "../vk/table.hpp"  // (render1-vk93: the texture table's size, the Own head's)

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <thread>
#include <vector>


namespace aurora::fzr::gen {
namespace {
// THE ONE RECORD: the members' table, in Member's order: an element's index range and its vec4s; a member's first slot in a
// form's table of places (kFirst), then the two "the draw's current matrix" slots (PnPos, PnNrm)
constexpr uint32_t kMembers = static_cast<uint32_t>(Member::Count);
constexpr MemberDim kDim[kMembers] = {{1, 4}, {10, 3}, {10, 3}, {10, 3}, {4, 1}, {8, 5}, {1, 1}, {4, 1}, {4, 1}, {4, 1},
                                      {20, 3}, {1, 5}, {8, 1}, {3, 2}, {8, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 4},
                                      {8, 3}, {8, 3}, {1, 1}, {1, 26}};
constexpr std::array<uint16_t, kMembers + 1> kFirst = [] {
  std::array<uint16_t, kMembers + 1> a{};
  uint16_t n = 0;
  for (uint32_t i = 0; i < kMembers; ++i) {
    a[i] = n;
    n = static_cast<uint16_t>(n + kDim[i].count);
  }
  a[kMembers] = n;
  return a;
}();
constexpr uint32_t kPlaces = kFirst[kMembers];
constexpr uint32_t kCurPos = kPlaces, kCurNrm = kPlaces + 1, kPlacesAll = kPlaces + 2;
constexpr uint16_t kNone16 = 0xFFFF;
constexpr uint32_t slot_of(Member m, uint32_t i = 0) noexcept { return kFirst[static_cast<uint32_t>(m)] + i; }
// THE SLOT-FREE KEY's ranks of a config (canon_slots): each texgen matrix slot (GX_TEXMTXn, n 0..9) and post-transform slot
// (GX_PTTEXMTXn, n 0..19) the config's sampled texgens name, by first use in texgen order (0xFF: none)
struct Slots {
  std::array<uint8_t, 10> texOfRank, rankOfTex;
  std::array<uint8_t, 20> ptOfRank, rankOfPt;
  Slots() noexcept { texOfRank.fill(0xFF), rankOfTex.fill(0xFF), ptOfRank.fill(0xFF), rankOfPt.fill(0xFF); }
};
}  // namespace
struct Form {
  Shape shape;
  gx::PipelineConfig config;
  gx::ShaderInfo info;
  std::string head;
  std::vector<uint32_t> rec;  // (gx.hpp GenForm::rec: the record's block from the GX block)
  std::vector<uint32_t> crec;  // (render1-vk69, gx.hpp GenForm::crec / constPlaces / tgAt: the constant block's form part)
  uint32_t constPlaces = 0;
  std::array<uint32_t, 16> tgAt{};
  Head kind = Head::Table;
  uint32_t ask = 0;  // (gx.hpp GenForm::ask: FogData)
  // THE ONE RECORD (member_at): a member element's first vec4 in the record's block (kNone16: not held), by slot_of(); and
  // where block() writes it in the GX-layout block (its dry pass: the unit pass's "written at all")
  std::array<uint16_t, kPlacesAll> at{};
  std::array<uint16_t, kPlaces> gxAt{};
  bool placeFault = false;  // (a member not at a whole vec4 in block()'s layout: never; the unit pass counts it)
  // (nogxB2) THE SLOT-FREE KEY: `slots` this config's ranks; `core` non-null = an ALIAS: this config differs from the core's
  // only in matrix slots (or in texgens no stage reads), draws by the core's pipeline and text, and its `rec` is the core's
  // with each texture / post matrix vec4 moved to this config's own slot of the same rank (learn: "THE SLOT-FREE KEY")
  Slots slots;
  const Form* core = nullptr;
};
namespace {
std::unordered_map<uint64_t, std::unique_ptr<Form>> g_forms;  // (stream thread)
std::atomic<uint32_t> g_made{0}, g_failed{0}, g_noSource{0};
std::atomic<uint32_t> g_ownMade{0}, g_ownFailed{0};  // (of them, the own-group head's)
// (the seed probe: a few of the seed's states whose REAL pipelines are then asked under the own-group head's layout)
std::vector<gx::PipelineConfig> g_ownTry;
uint32_t g_flagCount[6] = {};  // (stream thread) forms by flag bit
uint32_t g_noPipeline = 0, g_recMin = UINT32_MAX, g_recMax = 0;
uint64_t g_recSum = 0, g_asks = 0;
uint32_t g_mapsMax = 0;
uint32_t g_ownForms = 0;
// THE FOG TYPE IS DATA (gx.hpp GenForm::FogData; main 2026-11-22: "fold fog ... into the generated form's data"): a form's key
// leaves the draw's fog type out (the kept config has GX_FOG_PERSP_LIN, "no fog" included), the record's Data vec4 holds the
// draw's own type (form_key.hpp), the form picks the curve at the pixel (the only way)
// THE DESTINATION ALPHA'S VALUE IS DATA (form_key.hpp canon: the key holds its class; the value is the blend constant the client
// sets at the draw from the record)
inline uint32_t dst_class(const gx::PipelineConfig& c) noexcept { return form_key::dst_class(c); }
// THE GENERATOR's KEY: THE FORM KEY (form_key.hpp canon: structure only), and with the fog type as data "no fog" folded in too
// (the type 0 in the record's Data vec4: no fog drawn). The one function same(), form_id() and learn() key by.
gx::PipelineConfig keep(const gx::PipelineConfig& config) noexcept {
  gx::PipelineConfig kept = config;
  form_key::canon(kept);
  kept.shaderConfig.fogType = GX_FOG_PERSP_LIN;
  return kept;
}
// AURORA_FZR_GEN_TIME=1 (a measure): learn()'s and fill()'s own time on the stream thread, in the stats line (two clock reads
// a call are in the numbers)
const bool g_time = [] {
  const char* v = std::getenv("AURORA_FZR_GEN_TIME");
  return v != nullptr && v[0] == '1';
}();
uint64_t g_learnNs = 0, g_makeNs = 0, g_fillNs = 0, g_fills = 0;
struct Timed {
  uint64_t* acc;
  std::chrono::steady_clock::time_point t0;
  explicit Timed(uint64_t* a) noexcept : acc(g_time ? a : nullptr) {
    if (acc != nullptr)
      t0 = std::chrono::steady_clock::now();
  }
  ~Timed() {
    if (acc != nullptr)
      *acc += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
  }
};
uint64_t g_mru = 0;  // (asks answered by the last forms' configs alone: no hash)
// the last forms asked, by head (learn: a draw's state is most often one of the last few; as the GX path's own pipeline memo)
constexpr uint32_t kLast = 8;
std::array<std::array<const Form*, kLast>, 2> g_last{};
std::array<uint32_t, 2> g_lastNext{};
std::unordered_map<uint64_t, gpu::BindGroup> g_ownGroups;  // (stream thread)

}  // namespace
// THE TEXT FORMS THE DEVICE TAKES (gen.hpp TextForms; render1-vk38): set once at the device's start, before any text
namespace {
TextForms g_forms0{};
}  // namespace
void set_text_forms(TextForms f) noexcept { g_forms0 = f; }
TextForms text_forms() noexcept { return g_forms0; }
static std::string nu(std::string_view index) {
  return g_forms0.nonUniform ? fmt::format("nonuniformEXT({})", index) : fmt::format("({})", index);
}
// (intel-1) THE SAMPLED IMAGE ITSELF NON-UNIFORM: the specification wants NonUniform on the resource operand of the image
// instruction (the sampler2D the texture() call samples), and glslang does not carry the index's qualifier through the
// sampler2D(...) constructor (its OpSampledImage came out undecorated: only the access chains and the loads were). Wrapped, the
// constructor's result is decorated too (an OpCopyObject with NonUniform). NVIDIA drew right without it; Intel's driver may not.
static std::string nus(std::string_view sampled) {
  return g_forms0.nonUniform ? fmt::format("nonuniformEXT({})", sampled) : std::string(sampled);
}
// THE TEXTURE ARRAYS (render1-vk38): a head's maps are ONE array binding indexed by the map number (by its rank in the table's
// form), its samplers one array indexed by the sampler's place: one texture read a sample, no chain of cases. The index is the
// record's (data): wave-uniform under the wave's record (gen_source.cpp), else per pixel (nonuniformEXT where the device has it)
// (render1-vk93, what-made-it-run.md 10.K) THE OWN HEAD's MAPS ARE THE TEXTURE TABLE (vk/table.hpp): one array every baked model's draw
// binds, element = the map's word in the row's record (the texture's slot), so a draw's textures never split it
std::string head_maps_own(uint32_t texGroup) {
  return fmt::format("layout(set = {}, binding = 0) uniform texture2D gtab[{}];\n"
                     "vec4 gen_tex(uint map, uint word, uint place, vec2 uv, float bias) {{\n"
                     "  return texture({}, uv, bias);\n}}\n",
                     texGroup, vk::table::kSlots, nus(fmt::format("sampler2D(gtab[{}], fsamp[{}])", nu("word"), nu("place"))));
}
std::string head_maps_pairs(uint32_t group) {
  return fmt::format("layout(set = {0}, binding = 0) uniform texture2D gtex[8];\nlayout(set = {0}, binding = 1) uniform sampler gsamp[8];\n"
                     "vec4 gen_tex(uint map, uint word, uint place, vec2 uv, float bias) {{\n"
                     "  return texture({1}, uv, bias);\n}}\n",
                     group, nus(fmt::format("sampler2D(gtex[{0}], gsamp[{0}])", nu("map"))));
}
gpu::BindGroup own_group(const gpu::TextureView* viewsByMap) noexcept {
  // (an identity of the eight views: the Vulkan backend binds the run's own maps; the group keeps them alive)
  uint64_t h = 8;
  for (uint32_t i = 0; i < 8; ++i)
    h = xxh3_hash(reinterpret_cast<uintptr_t>(viewsByMap[i] ? viewsByMap[i].Get() : nullptr), h);
  auto& slot = g_ownGroups[h];
  if (!slot) {
    std::array<gpu::BindGroupEntry, 8> e{};
    for (uint32_t i = 0; i < 8; ++i)
      e[i] = {.binding = i, .textureView = viewsByMap[i]};
    slot = gpu::make_bind_group({.label = "fzr gen textures (own group)", .entryCount = e.size(), .entries = e.data()});
  }
  return slot;
}
void own_groups_forget() noexcept { g_ownGroups.clear(); }
void pack(const gx::GenForm& shape, const uint8_t* block, uint32_t currentPnMtx, float* dstBlock) noexcept {
  const uint32_t cur = 3u * currentPnMtx;
  for (size_t i = 0; i < shape.rec.size(); ++i) {
    const uint32_t v = (shape.rec[i] & 0xFFFFFFu) + ((shape.rec[i] >> 31) != 0 ? cur : 0u);
    std::memcpy(dstBlock + 4 * i, block + size_t{16} * v, 16);
  }
}
namespace {
// The engine's side of the generated form (gx.hpp GenForm::head). gen_base: with the stub in models.cpp the slot's user0 stays
// the engine's own record (its anchor's rows are written there) and that record's last word names the generated record; with
// the engine's seam it is user0 itself. `maps`: the GX maps the form samples; the table's Classes
// form holds table::kMaps arrays a draw, so a map is told to it by its rank among the sampled ones.
std::string head_of(uint32_t maps, Head kind = Head::Table) {
  std::string s = fzr::glsl_prelude();
  s += "layout(set = 3, binding = 0, std430) readonly buffer B_vbuf {\n  uint vbuf[];\n};\n";
  if (kind == Head::Table)
    s += table::glsl(1);
  s += fmt::format("layout(set = 2, binding = 0) uniform sampler fsamp[{}];\n", table::kSamplers);
  if (kind == Head::Own) {
    // THE OWN-GROUP HEAD: the maps are group 1's array (element n = GX map n), their samplers the page's
    s += head_maps_own(1);
  } else {
    uint32_t rank[8] = {};
    for (uint32_t n = 0, r = 0; n < 8; ++n)
      if ((maps >> n) & 1u)
        rank[n] = r++;
    s += fmt::format("const uint GEN_RANK[8] = uint[8]({}u, {}u, {}u, {}u, {}u, {}u, {}u, {}u);\n", rank[0], rank[1], rank[2], rank[3], rank[4],
                     rank[5], rank[6], rank[7]);
    // (the map's class array by its rank, the word's layer in it, the sampler by its place)
    s += fmt::format("vec4 gen_tex(uint map, uint word, uint place, vec2 uv, float bias) {{\n  uint r = GEN_RANK[map];\n"
                     "  return texture({}, vec3(uv, float(int(word & 0xFFFu))), bias);\n}}\n",
                     nus(fmt::format("sampler2DArray(fzr_t[{}], fsamp[{}])", nu("r"), nu("place"))));
  }
  // (render1-vk69: gen_cbase, the way's constant block: the same vec4 of the engine's record, its .z; models.cpp's flush writes both;
  // render1-vk73: gen_sbase, the scene block (gen.hpp kSceneVec4), its .y)
  s += R"(uint gen_base(uint inst) { return floatBitsToUint(fzr_data[fzr_slots[inst].user0 + 20u]).w; }
uint gen_cbase(uint inst) { return floatBitsToUint(fzr_data[fzr_slots[inst].user0 + 20u]).z; }
uint gen_sbase(uint inst) { return floatBitsToUint(fzr_data[fzr_slots[inst].user0 + 20u]).y; }
vec4 gen_rd(uint i) { return fzr_data[i]; }
vec4 gen_clip(uint inst, vec3 pos) { return fzr_clip(inst, pos); }
vec4 gen_clip_view(uint inst, vec3 mv) {
  if (fzr_hidden(inst)) {
    return vec4(2.0, 2.0, 2.0, 1.0);
  }
  return vec4(mv, 1.0) * fzr_corr[fzr_class_row(fzr_slots[inst].motion)] * fzr_camera.proj;
}
)";
  // (the place in the picture before: the core's in a picture between; in a true frame the ENGINE's, as material.cpp's vertex
  // stage has it: the instance's own matrix of the frame before, or the anchor's times its matrix relative to the anchor, under
  // the projection of the frame before the engine keeps before the instance's fog in its frame record)
  s += R"(vec4 gen_prev(uint inst, vec3 pos, vec3 mv, vec4 clip) {
  vec4 prev = fzr_clip_prev(inst, pos);
  if (fzr_picture().x == 0.0) {
    vec4 mpos = vec4(pos, 1.0);
    vec4 pm = fzr_mv_apply(fzr_prev[inst], mpos);
    uint anchorAt = fzr_slots[inst].user1;
    uint da = fzr_slots[inst].user0;
    if (anchorAt != 0u) {
      vec3 rel = vec3(dot(fzr_data[da + 3u], mpos), dot(fzr_data[da + 4u], mpos), dot(fzr_data[da + 5u], mpos));
      pm = fzr_mv_apply(fzr_prev[anchorAt - 1u], vec4(rel, 1.0));
    }
    uint fa = floatBitsToUint(fzr_data[da + 19u].w);
    prev = pm * mat4(fzr_data[fa - 4u], fzr_data[fa - 3u], fzr_data[fa - 2u], fzr_data[fa - 1u]);
  }
  return prev;
}
vec4 gen_motion(vec4 cur, vec4 prev, uint inst) { return fzr_motion_px(cur, prev, inst); }
)";
  // MATRIX-INDEXED VERTICES (stitched models), the place before: the vertex as its bone of the TRUE FRAME BEFORE places it
  // in the slot's space, then the rigid path above. The bones are the engine's set by the instance (models.cpp bones_write,
  // the pilots' layout: its base in the w of the engine record's vec4 0; a bone = material::BoneVec4 vec4s: the matrix
  // relative to the slot's, the same of the true frame before by the instance's key, the normal matrix). No set: no motion
  s += fmt::format(R"(vec4 gen_prev_idx(uint inst, vec3 pos, uint bone, vec3 mv, vec4 clip) {{
  uint bs = floatBitsToUint(fzr_data[fzr_slots[inst].user0].w);
  if (bs == 0u) {{
    return clip;
  }}
  uint k = bs + min(bone, {}u) * {}u + 3u;
  vec4 p = vec4(pos, 1.0);
  return gen_prev(inst, vec3(dot(fzr_data[k], p), dot(fzr_data[k + 1u], p), dot(fzr_data[k + 2u], p)), mv, clip);
}}
)",
                   material::Bones - 1, material::BoneVec4);
  return s;
}

}  // namespace
std::string head_text(uint32_t maps, Head kind) { return head_of(maps, kind); }
namespace {
std::atomic<uint32_t> g_vkTold{0};  // (render1-vk5: forms told to the Vulkan backend, AURORA_BACKEND=vk)
const void* make(const gfx::RenderTargetLayout& target, uint32_t, void* user) {
  auto* f = static_cast<Form*>(user);
  // the text and state told to the Vulkan backend; the core keeps the id (batch.hpp)
  const void* vkId = forms::make(f->config, target, f->head, f->ask, 1u, "fzr gen", f->shape.key);
  (vkId != nullptr ? g_vkTold : g_failed).fetch_add(1, std::memory_order_relaxed);
  vk::make_ahead(vkId, true);  // (render1-vk13: made on the backend's makers now, under the cover)
  return vkId;
}
}  // namespace

bool same(const Form& f, const gx::PipelineConfig& config) noexcept {
  const gx::PipelineConfig kept = keep(config);  // (the values are the form's data: the key's structure only is compared)
  return std::memcmp(&f.config, &kept, sizeof kept) == 0;
}

uint64_t form_id(const gx::PipelineConfig& key, Head kind) noexcept {
  const uint64_t head = kind == Head::Own ? 0x9E3779B97F4A7C15ull : 0ull;
  return xxh3_hash(keep(key)) ^ head;  // (THE FORM ID: the hash of what same() compares)
}

// (GenForm::BlendData: the record head word 3's bits 4-6, the form's colour blend class and whether its fixed alpha is written)
inline uint32_t blend_word(const Form& f) noexcept {
  if ((f.ask & gx::GenForm::BlendData) == 0)
    return 0;
  const int cls = gx::blend_class(f.config);
  const bool fixedAlpha = f.config.alphaUpdate && f.config.dstAlpha != UINT32_MAX;
  return (static_cast<uint32_t>(cls < 0 ? 0 : cls) << 4) | (fixedAlpha ? 64u : 0u);
}

static void places_of(Form& f) noexcept;
// A FORM'S SHAPE FROM ITS KEY ALONE (no device, no GX state: learn()'s first half and the unit pass's whole form): the kept
// config, its ShaderInfo, a first pass of the generator (the record's layout and the maps do not depend on the target or
// the head) and THE ONE RECORD's table of places
// (render1-vk69) THE ENGINE's FORMS read the way's members from its CONSTANT BLOCK (gx.hpp ConstBlock: learn and shape_ahead ask it;
// the unit pass's forms keep the one record)
constexpr uint32_t kEngineAsk = gx::GenForm::ConstBlock;
static void shape_form(Form& f, const gx::PipelineConfig& kept, Head kind, uint32_t ask) noexcept {
  f.config = kept;
  f.kind = kind;
  // (GenForm::BlendData: with the fog type as data, a form of a blend class the shared pipeline takes says its class in its record)
  if ((ask & gx::GenForm::FogData) != 0 && gx::blend_class(kept) >= 0)
    ask |= gx::GenForm::BlendData;
  // (render1-vk61) THE VERTICES BAKED: every engine form draws a mesh's baked stream (models.cpp route_span, geom.hpp "THE BAKED
  // VERTICES") through the fixed vertex input, never the GX bytes through `vbuf`
  ask |= gx::GenForm::VertexIn;
  f.ask = ask;
  f.info = gx::build_shader_info(kept.shaderConfig, true);
  gx::GenForm g{};
  g.ask = f.ask;
  (void)gx::build_shader_source(kept.shaderConfig, gx::DstAlphaMode::None, UINT32_MAX, UINT32_MAX, UINT32_MAX, false, &g);
  f.shape.headVec4 = g.headVec4;
  f.shape.blockVec4 = g.blockVec4;
  f.shape.recordVec4 = g.headVec4 + g.blockVec4;
  f.shape.maps = g.maps;
  f.shape.flags = g.flags;
  f.rec = std::move(g.rec);
  f.crec = std::move(g.crec), f.constPlaces = g.constPlaces, f.tgAt = g.tgAt;
  f.shape.constVec4 = f.constPlaces + static_cast<uint32_t>(f.crec.size()), f.shape.constPlaces = f.constPlaces;
  f.shape.sceneVec4 = g.sceneVec4;  // (render1-vk73: the scene tier)
  places_of(f);
}

// ---- THE SLOT-FREE KEY (nogxB2, 2026-11-23; main: "a slot-free key, aliases sharing the core's pipeline, the slot applied once in
// the record map, zero per-draw cost and no text change") ----
// A form's text names a texgen's matrices by SLOT (gen_source.cpp: `ubuf.postex_mtx[k]` for GX_TEXMTXn, `ubuf.postmtx[k]` for
// GX_PTTEXMTXn), but under Compact the record holds only the matrices the text reads and the text reads them by their compacted
// place: the slot number lives on only in GenForm::rec (record vec4 <- GX block vec4). So two configs that differ only in which
// slots their texgens use (or in a texgen no stage reads: no text at all) draw by ONE text and pipeline, each with its own
// record map. Cold runs met such twins at random course switches after the preparing ring had lifted (nogxA2's tail: postMtx
// 64 / 67 / 70; sc5's unsampled texgen) and made a pipeline in play for each; now the twin is an ALIAS of the form made first.
// canon_slots: the slot-free key. Every texgen no stage samples (ShaderInfo::sampledTexCoords, with the coordinates sampled ones
// are made from) is the default TcgConfig; a sampled one's GX_TEXMTXn and GX_PTTEXMTXn are renumbered densely by first use in
// texgen order (which texgens share a matrix stays in the key). GX_TEXMTXn is left as it is when the array is read by a per-vertex
// index (a matrix index attribute, lines: the array is whole then, no compacted place to move); GX_PNMTXn is never moved.
// AURORA_FZR_GEN_SLOTS=2 (a TEST, the alias path's exactness proof): every form whose key has slots is drawn as the ALIAS of its
// REVERSED twin (rank r -> GX_TEXMTX(9 - r), GX_PTTEXMTX(19 - r): the compacted order opposite), made first as the core; an exact
// run with it must give the default's picture sums. The alias is never written to the kept list (it is no new form).
namespace {
const uint32_t g_slotsMode = [] {
  const char* v = std::getenv("AURORA_FZR_GEN_SLOTS");
  return v != nullptr && v[0] == '2' ? 2u : 1u;
}();
std::unordered_map<uint64_t, const Form*> g_cores;  // (stream thread) by the slot-free key's form id: the first form of each
uint32_t g_aliases = 0, g_aliasRefused = 0;
bool canon_slots(const gx::PipelineConfig& in, gx::PipelineConfig& out, Slots& s) noexcept {
  out = in;
  s = Slots{};
  auto& sc = out.shaderConfig;
  const gx::ShaderInfo info = gx::build_shader_info(in.shaderConfig, true);
  std::bitset<gx::MaxTexCoord> used = info.sampledTexCoords;
  for (uint32_t pass = 0; pass < gx::MaxTexCoord; ++pass)
    for (uint32_t i = 0; i < gx::MaxTexCoord; ++i)
      if (used.test(i) && sc.tcgs[i].src >= GX_TG_TEXCOORD0 && sc.tcgs[i].src <= GX_TG_TEXCOORD6)
        used.set(sc.tcgs[i].src - GX_TG_TEXCOORD0);
  bool texWhole = sc.lineMode != 0;
  for (uint32_t a = GX_VA_PNMTXIDX; a <= GX_VA_TEX7MTXIDX; ++a)
    texWhole = texWhole || sc.attrs[a].attrType != GX_NONE;
  bool any = false;
  uint8_t nTex = 0, nPt = 0;
  for (uint32_t i = 0; i < gx::MaxTexCoord; ++i) {
    auto& t = sc.tcgs[i];
    if (!used.test(i)) {
      any = any || t != gx::TcgConfig{};
      t = gx::TcgConfig{};
      continue;
    }
    const uint32_t m = static_cast<uint32_t>(t.mtx);
    if (!texWhole && m >= GX_TEXMTX0 && m <= GX_TEXMTX9 && (m - GX_TEXMTX0) % 3u == 0) {
      const uint32_t k = (m - GX_TEXMTX0) / 3u;
      if (s.rankOfTex[k] == 0xFF)
        s.rankOfTex[k] = nTex, s.texOfRank[nTex++] = static_cast<uint8_t>(k);
      t.mtx = static_cast<GXTexMtx>(GX_TEXMTX0 + 3u * s.rankOfTex[k]);
      any = true;
    }
    const uint32_t p = static_cast<uint32_t>(t.postMtx);
    if (p >= GX_PTTEXMTX0 && p <= GX_PTTEXMTX19 && (p - GX_PTTEXMTX0) % 3u == 0) {
      const uint32_t k = (p - GX_PTTEXMTX0) / 3u;
      if (s.rankOfPt[k] == 0xFF)
        s.rankOfPt[k] = nPt, s.ptOfRank[nPt++] = static_cast<uint8_t>(k);
      t.postMtx = static_cast<GXPTTexMtx>(GX_PTTEXMTX0 + 3u * s.rankOfPt[k]);
      any = true;
    }
  }
  return any;  // (false: the key has no slot and no unsampled texgen: it is its own slot-free key)
}
// (AURORA_FZR_GEN_SLOTS=2) the slot-free key's REVERSED twin: rank r on the highest slots, in the opposite order
gx::PipelineConfig reversed_slots(const gx::PipelineConfig& canon, const Slots& s) noexcept {
  gx::PipelineConfig r = canon;
  for (auto& t : r.shaderConfig.tcgs) {
    const uint32_t m = static_cast<uint32_t>(t.mtx), p = static_cast<uint32_t>(t.postMtx);
    if (s.texOfRank[0] != 0xFF && m >= GX_TEXMTX0 && m <= GX_TEXMTX9)
      t.mtx = static_cast<GXTexMtx>(GX_TEXMTX0 + 3u * (9u - (m - GX_TEXMTX0) / 3u));
    if (s.ptOfRank[0] != 0xFF && p >= GX_PTTEXMTX0 && p <= GX_PTTEXMTX19)
      t.postMtx = static_cast<GXPTTexMtx>(GX_PTTEXMTX0 + 3u * (19u - (p - GX_PTTEXMTX0) / 3u));
  }
  return r;
}
// the alias `a` of `core` for the config `kept` (its ranks in a.slots): the core's shape, pipeline and head; this config's own
// info and places; the core's record map with each texture / post matrix vec4 moved to this config's slot of the same rank.
// False (a fault, counted: the form is then made as its own) when this config's own layout is not the core's
// (render1-a3s13, (B)) `pre`: this config's form shaped ahead (gen::shape_ahead, off the stream thread) when its kind and ask are the
// core's (the same shape_form result): taken as `own`, not shaped again here
bool make_alias(Form& a, const Form& core, const gx::PipelineConfig& kept, Head kind, std::unique_ptr<Form> pre = {}) noexcept {
  Form own;
  if (pre && pre->kind == kind && pre->ask == core.ask)
    own = std::move(*pre);
  else
    shape_form(own, kept, kind, core.ask);
  if (own.shape.headVec4 != core.shape.headVec4 || own.shape.blockVec4 != core.shape.blockVec4 || own.shape.maps != core.shape.maps ||
      own.shape.flags != core.shape.flags || own.gxAt != core.gxAt || own.rec.size() != core.rec.size())
    return false;
  const uint32_t tb = core.gxAt[slot_of(Member::TexMtx)], pb = core.gxAt[slot_of(Member::PtTexMtx)];
  const auto move = [](uint32_t v, uint32_t base, uint32_t n, const std::array<uint8_t, 20>& rankOf, const std::array<uint8_t, 20>& slotOf,
                       bool& bad) {
    if (base == kNone16 || v < base || v >= base + 3u * n)
      return v;
    const uint32_t c = (v - base) / 3u, k = (v - base) % 3u, r = rankOf[c];
    if (r == 0xFF)
      return v;  // (not ranked: the array is read by a per-vertex index; the slot is the same in both keys)
    if (slotOf[r] == 0xFF)
      bad = true;
    return base + 3u * slotOf[r] + k;
  };
  std::array<uint8_t, 20> cTex{}, aTex{};
  cTex.fill(0xFF), aTex.fill(0xFF);
  std::copy(core.slots.rankOfTex.begin(), core.slots.rankOfTex.end(), cTex.begin());
  std::copy(a.slots.texOfRank.begin(), a.slots.texOfRank.end(), aTex.begin());
  bool bad = false;
  a.rec = core.rec;
  for (uint32_t& e : a.rec) {
    if ((e >> 31) != 0)
      continue;  // (the draw's current position / normal matrix: no texgen's slot)
    uint32_t v = e & 0xFFFFFFu;
    v = move(v, tb, 10, cTex, aTex, bad);
    v = move(v, pb, 20, core.slots.rankOfPt, a.slots.ptOfRank, bad);
    e = (e & ~0xFFFFFFu) | v;
  }
  if (bad)
    return false;
  a.config = kept;
  a.kind = kind;
  a.ask = core.ask;
  a.info = std::move(own.info);
  a.head = core.head;
  a.shape = core.shape;
  a.crec = core.crec, a.constPlaces = core.constPlaces, a.tgAt = core.tgAt;  // (render1-vk69: the core's text reads them so)
  a.core = &core;
  places_of(a);
  return true;
}
}  // namespace

namespace {
std::recursive_mutex g_learnLock;
bool g_ownTried = false;
}  // namespace
namespace {
uint64_t g_pAsk[8] = {}, g_pNew[8] = {}, g_pAlias[8] = {};
std::map<uint32_t, uint64_t> g_pParts[8];
}  // namespace
std::string parts_line() {
  std::lock_guard lock{g_learnLock};  // (render1-vk65)
  static const char* const names[8] = {"other", "walk", "kept", "kept-twin", "uber", "imm", "seed", "?"};
  std::string t = "gen forms by source (asks / new with a pipeline / aliases; new by parts blend.zupd.dst.cull.fog):";
  for (uint32_t s = 0; s < 8; ++s) {
    if (g_pAsk[s] == 0)
      continue;
    t += fmt::format(" {} {}/{}/{} (", names[s], g_pAsk[s], g_pNew[s], g_pAlias[s]);
    for (const auto& [k, n] : g_pParts[s])
      t += fmt::format(" {}.{}.{}.{}.{}:{}", k >> 8 & 3, k >> 6 & 3, k >> 4 & 1, k >> 2 & 3, k & 1, n);
    t += " );";
  }
  return t;
}
thread_local const char* t_who = nullptr;
const Form* prepare(const gx::PipelineConfig& config, Head kind) noexcept { return learn(config, kind); }
namespace {
// (render1-a3s12, step 2 (a)) the forms shaped ahead (shape_ahead), by form id: taken out by learn()'s miss path
struct Shaped {
  std::unique_ptr<Form> form;
  gx::PipelineConfig ck{};
  Slots ks{};
  bool slotted = false;
  uint64_t cid = 0;
};
std::mutex g_shapedLock;
std::unordered_map<uint64_t, Shaped> g_shaped;
std::atomic<size_t> g_shapedLeft{0};
uint64_t g_shapedTaken = 0;
gx::PipelineConfig kept_of(const gx::PipelineConfig& config) noexcept { return keep(config); }
}  // namespace
size_t shape_ahead(const gx::PipelineConfig* keys, size_t n, Head head) noexcept {
  size_t made = 0;
  for (size_t i = 0; i < n; ++i) {
    const gx::PipelineConfig kept = kept_of(keys[i]);
    const uint64_t key = form_id(kept, head);
    {
      std::lock_guard lock{g_shapedLock};
      if (g_shaped.contains(key))
        continue;
    }
    Shaped s;
    s.slotted = canon_slots(kept, s.ck, s.ks);
    s.cid = form_id(s.ck, head);
    s.form = std::make_unique<Form>();
    shape_form(*s.form, kept, head, kEngineAsk | uint32_t{gx::GenForm::FogData});
    std::lock_guard lock{g_shapedLock};
    if (g_shaped.try_emplace(key, std::move(s)).second)
      ++made, g_shapedLeft.fetch_add(1, std::memory_order_release);
  }
  return made;
}
// (render1-vk65) THE FORMS' TABLES ARE ASKED FROM TWO THREADS: the stream thread (Aurora's: the immediate route's own-group asks,
// the disc walk's feed, the GX path's) and THE GAME THREAD (row.cpp: a draw row's way, at its first draw; what-made-it-run.md 5.1b).
// ONE lock over learn() and every reader of its tables (g_forms, g_cores, g_last, the counts); recursive: learn() asks itself (the
// probe's own-group trial, the slot test's twin). A form once returned is never changed or freed (the run's), so a Form* is read
// with no lock on any thread. The game thread asks only at a way's first draw (its ways are memoized there), so the lock is
// uncontended in play
thread_local bool t_gameSide = false;
static const Form* learn_locked(const gx::PipelineConfig& config, Head kind) noexcept;
const Form* learn(const gx::PipelineConfig& config, Head kind) noexcept {
  std::lock_guard lock{g_learnLock};
  return learn_locked(config, kind);
}
static const Form* learn_locked(const gx::PipelineConfig& config, Head kind) noexcept {
  ++g_pAsk[fzr::pipeline_source_now() & 7];
  if (!g_ownTried && !t_gameSide) {  // (render1-vk65: the stream thread's first ask: the layout below is its pass's)
    g_ownTried = true;
    // (the probe's own-group trial: REAL pipelines, the own-group layout and the page, for the scene's target: made on the
    // core's maker threads, never drawn; counted in the stats line's `own-group forms`)
    const auto target = gfx::get_render_target_layout();
    for (const auto& c : g_ownTry)
      if (const Form* f = learn_locked(c, Head::Own))
        (void)state(*f, target);
    g_ownTry.clear();
  }
  ++g_asks;
  Timed timed{&g_learnNs};
  // (the verify: one compare of the config against the last forms', the newest first: the hash and the map only for a state
  // not just seen)
  auto& last = g_last[kind == Head::Own ? 1 : 0];
  const uint32_t newest = g_lastNext[kind == Head::Own ? 1 : 0] + kLast - 1;
  const gx::PipelineConfig kept = kept_of(config);  // (one canon an ask: the values are the record's)
  for (uint32_t k = 0; k < kLast; ++k) {
    const Form* l = last[(newest - k) % kLast];
    if (l != nullptr && std::memcmp(&l->config, &kept, sizeof kept) == 0) {
      ++g_mru;
      return l;
    }
  }
  const auto keep = [&](const Form* f) {
    auto& next = g_lastNext[kind == Head::Own ? 1 : 0];
    last[next] = f;
    next = (next + 1) % kLast;
    return f;
  };
  const uint64_t key = form_id(kept, kind);  // (THE FORM ID: the hash of what same() compares)
  if (const auto it = g_forms.find(key); it != g_forms.end() && it->second)
    return keep(it->second.get());
  if (timed.acc != nullptr)
    timed.acc = &g_makeNs;  // (a form's making, once: not an ask's cost)
  // (render1-a3s12, step 2 (a)) a form shaped ahead off the stream thread (shape_ahead): taken, not shaped here
  Shaped pre;
  if (g_shapedLeft.load(std::memory_order_acquire) != 0) {  // (keyed by the form id: the head's own)
    std::lock_guard lock{g_shapedLock};
    if (const auto it = g_shaped.find(key); it != g_shaped.end()) {
      pre = std::move(it->second);
      g_shaped.erase(it);
      g_shapedLeft.fetch_sub(1, std::memory_order_relaxed);
      ++g_shapedTaken;
    }
  }
  // THE SLOT-FREE KEY (above learn): a config whose slot-free key has a form already is that form's ALIAS (no pipeline, no text,
  // not on the kept list); else it is made as today and becomes its key's core
  Slots ks;
  gx::PipelineConfig ck;
  bool slotted;
  uint64_t cid;
  if (pre.form) {
    ks = pre.ks, ck = pre.ck, slotted = pre.slotted, cid = pre.cid;
  } else {
    slotted = canon_slots(kept, ck, ks);
    cid = form_id(ck, kind);
  }
  const Form* core = nullptr;
  if (const auto c = g_cores.find(cid); c != g_cores.end()) {
    core = c->second;
  } else if (g_slotsMode == 2 && slotted) {
    const gx::PipelineConfig rv = reversed_slots(ck, ks);
    if (std::memcmp(&rv, &kept, sizeof rv) != 0) {
      (void)learn_locked(rv, kind);  // (the test's core: the reversed twin, made as its own form)
      if (const auto c2 = g_cores.find(cid); c2 != g_cores.end())
        core = c2->second;
    }
  }
  auto& slot = g_forms[key];
  if (core != nullptr) {
    auto a = std::make_unique<Form>();
    a->slots = ks;
    if (make_alias(*a, *core, kept, kind, std::move(pre.form))) {
      a->shape.key = key;
      if (++g_aliases <= 24 || g_slotsMode == 2)  // (the test: every one, the proof's count)
        std::fprintf(stderr, "[fzr-gen] form %016llx: drawn by form %016llx's pipeline (the slot-free key)\n", (unsigned long long)key,
                     (unsigned long long)core->shape.key);
      slot = std::move(a);
      ++g_pAlias[fzr::pipeline_source_now() & 7];
      return keep(slot.get());
    }
    if (++g_aliasRefused <= 8)
      std::fprintf(stderr, "[fzr-gen] form %016llx: not an alias of form %016llx (its layout differs): made as its own\n",
                   (unsigned long long)key, (unsigned long long)core->shape.key);
  }
  if (pre.form) {
    slot = std::move(pre.form);  // (shaped ahead: shape_form's work done off the stream thread)
  } else {
    slot = std::make_unique<Form>();
    shape_form(*slot, kept, kind, kEngineAsk | uint32_t{gx::GenForm::FogData});
  }
  Form& f = *slot;
  f.shape.key = key;
  f.slots = ks;
  g_cores.emplace(cid, &f);
  struct {
    uint32_t maps, flags;
  } const g{f.shape.maps, f.shape.flags};
  f.head = head_of(g.maps, kind);
  for (uint32_t b = 0; b < 6; ++b)
    g_flagCount[b] += (g.flags >> b) & 1u;
  g_recMin = std::min(g_recMin, f.shape.recordVec4);
  g_recMax = std::max(g_recMax, f.shape.recordVec4);
  g_recSum += f.shape.recordVec4;
  g_mapsMax = std::max<uint32_t>(g_mapsMax, static_cast<uint32_t>(std::popcount(g.maps)));
  g_ownForms += kind == Head::Own ? 1u : 0u;
  const bool noForm = (g.flags & (gx::GenForm::Lines | gx::GenForm::SoftCard | gx::GenForm::Layout)) != 0;
  if (noForm) {
    ++g_noPipeline;
    std::fprintf(stderr, "[fzr-gen] form %016llx: no pipeline asked (flags 0x%x)\n", (unsigned long long)key, g.flags);
    return keep(&f);
  }
  f.shape.pipeline = fzr::pipeline_register(Part::Meshes, make, &f);  // (render1-vk92: a pipeline's part names only the GPU time's segment of an item, and every item is a model row now)
  {
    const uint8_t src = fzr::pipeline_source_now() & 7;
    ++g_pNew[src];
    // (render1-vk52: the depth and the cull are the draw's, form_key.hpp (7): the asking draw's own, as the key no longer holds them)
    const uint32_t zu = (config.depthCompare ? 1u : 0u) | (config.depthUpdate ? 2u : 0u);
    ++g_pParts[src][(static_cast<uint32_t>(kept.blendMode) & 3u) << 8 | zu << 6 | (dst_class(kept) != UINT32_MAX ? 16u : 0u) |
                    (static_cast<uint32_t>(config.cullMode) & 3u) << 2 | (config.shaderConfig.fogType != GX_FOG_NONE ? 1u : 0u)];
  }
  if (const bool fail = fzr::lift_failing(); fail || fzr::cover_telling()) {  // (render1-a3s2: told after the lift) a form born after the start's cover lifted: who asked, its parts, the walk's nearest
    static uint32_t told = 0;
    const uint64_t n = fail ? fzr::lift_failure(true) : 0;  // (render1-vk155: THE LIFT CHECK, a form)
    const char* nearFile = nullptr;
    const uint32_t nearDiff = told < 64 ? disc_walk::nearest_diff(config, &nearFile) : 0u;
    if (told++ < 64)
      std::fprintf(stderr, "[fzr-gen] %s(render1-a3s2) A NEW FORM AFTER THE LIFT at %.0f ms: form %016llx (%p), pipeline %u, source %u, head %u, by %s; "
                   "blend %u/%u/%u cull %u z %u/%u/%u fog %u dst %u stages %u ind %u writes colour %u alpha %u; the walk's nearest key differs in parts 0x%x (its file %s)\n",
                   fail ? fmt::format("THE LIFT CHECK FAILURE (form {}): ", n).c_str() : "",
                   gfx::ms_since_process_start(), (unsigned long long)key, (const void*)&f, f.shape.pipeline, fzr::pipeline_source_now() & 7u,
                   static_cast<uint32_t>(kind), t_who != nullptr ? t_who : "(not named)", kept.blendMode, kept.blendFacSrc, kept.blendFacDst,
                   config.cullMode, config.depthCompare ? 1u : 0u, config.depthUpdate ? 1u : 0u, config.depthFunc,
                   static_cast<uint32_t>(config.shaderConfig.fogType), kept.dstAlpha, kept.shaderConfig.tevStageCount,
                   kept.shaderConfig.numIndStages, config.colorUpdate ? 1u : 0u, config.alphaUpdate ? 1u : 0u, nearDiff, nearFile);
  }
  return keep(&f);
}

const Shape& shape(const Form& f) noexcept { return f.shape; }

int state(const Form& f, const gfx::RenderTargetLayout& target) noexcept {
  if (f.shape.pipeline == 0)
    return -1;
  const int st = fzr::pipeline_state_for(f.shape.pipeline, target);
  if (st == -2)
    fzr::pipeline_prepare(f.shape.pipeline, target);
  return st;
}

uint64_t g_note[4] = {};
void note(uint32_t what) noexcept {
  if (what < 4)
    ++g_note[what];
}

// THE GX-LAYOUT BLOCK FROM THE VALUES: build_uniform's layout for `info` (lib/gx/shader_info.cpp fill_uniform, member for
// member and in its order; the channels' members by the form's own config, as the generator declares them), every byte from
// `v`. AURORA_FZR_GEN_VERIFY and the sweep's own check compare it with the GX path's block
// ONE PASS for the bytes and for the places (THE ONE RECORD): `p` null = the dry pass (nothing written); `gxAt` (kPlaces + 1
// words, or null): where each member's element starts in this layout, in vec4s, by slot_of() (the last word: a count of
// members that did not start at a whole vec4: 0). block() and member_at() are this function and no other
// THE TEXGEN AXIS: data slot i's own matrix / post-matrix, as the game's index words pick them (gen_source.cpp read them before as
// `postex_mtx[mtx / 3]`: position matrices 0-9, texture matrices 10-19; `postmtx[(post - 64) / 3]`); identity otherwise
static constexpr float kIdentity34[12] = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
static const float* tg_mtx(const Values& v, uint32_t m) noexcept {
  if (m < GX_TEXMTX0)
    return m % 3u == 0 ? v.pn[m / 3u] : kIdentity34;
  if (m <= GX_TEXMTX9 && (m - GX_TEXMTX0) % 3u == 0)
    return v.texMtx[(m - GX_TEXMTX0) / 3u];
  return kIdentity34;
}
static const float* tg_post(const Values& v, uint32_t p) noexcept {
  if (p >= GX_PTTEXMTX0 && p <= GX_PTTEXMTX19 && (p - GX_PTTEXMTX0) % 3u == 0)
    return v.ptTexMtx[(p - GX_PTTEXMTX0) / 3u];
  return kIdentity34;
}
std::atomic<uint64_t> g_noProgram{0};  // (the families) records made with no Program (a Values no data_of filled)
uint64_t no_program_blocks() noexcept { return g_noProgram.load(std::memory_order_relaxed); }
// (render1-vk45) THE MEMBERS THE BLOCK COMPUTES (not a copy of a Values member as it is): the one place of each one's arithmetic,
// for block_pass and the copy list's draw (fill_copies). `v` the held values (the decode's groups), `x` the draw's own (the render
// viewport, the textures' sizes, the identity, the key's data: render1-vk45 "THE RECORD BY COPIES")
static void viewport_vec(const Values& v, const Values& x, float* o) noexcept { o[0] = x.renderW, o[1] = x.renderH, o[2] = v.logicalW, o[3] = v.logicalH; }
static void line_vec(uint32_t lineMode, const Values& v, uint32_t* o) noexcept {
  static constexpr float kTexOffset[6] = {0.f, 1.f / 16.f, 1.f / 8.f, 1.f / 4.f, 1.f / 2.f, 1.f};  // (GXTexOffset)
  float f[3];
  uint32_t m;
  if (lineMode == 3) {  // GX_POINTS
    f[0] = static_cast<float>(v.pointSize) / 6.f, f[1] = 1.0f, f[2] = kTexOffset[v.pointTexOffset < 6 ? v.pointTexOffset : 0], m = v.pointMask;
  } else {  // GX_LINES / GX_LINESTRIP
    f[0] = static_cast<float>(v.lineWidth) / 6.f, f[1] = v.lineHalfAspect != 0 ? 0.5f : 1.f;
    f[2] = kTexOffset[v.lineTexOffset < 6 ? v.lineTexOffset : 0], m = v.lineMask;
  }
  std::memcpy(o, f, 12), o[3] = m;
}
static void proj_rows(const Values& v, float* proj) noexcept {  // (the depth row as the shaders read it: reversed, just inside the far plane)
  std::memcpy(proj, v.proj, 64);
  const float s = gx::clip_depth_scale(proj[15]);
  for (uint32_t k = 0; k < 4; ++k)
    proj[8 + k] = gx::UseReversedZ ? proj[8 + k] * -s : proj[8 + k] * s + proj[12 + k];
}
static void fog_vecs(const Values& v, const Values& x, float* o) noexcept {  // (5 vec4: colour; a, b, c, the range centre; the table)
  const float logicalWidth = std::max(v.logicalW, 1.f);
  const float renderWidth = std::max(x.renderW, 1.f);
  std::memcpy(o, v.fogColor, 16);
  o[4] = v.fogA, o[5] = v.fogB, o[6] = v.fogC;
  o[7] = ((static_cast<float>(v.fogRangeCenter) - v.logicalLeft) / logicalWidth) * 2.f - 1.f + (x.renderLeft / renderWidth) * 2.f;
  float* k = o + 8;
  for (uint32_t i = 0; i < 10; ++i)
    k[i] = static_cast<float>(v.fogRangeK[(i & ~1u) | (1u - (i & 1u))]) / 64.f;
  k[10] = k[9];
  k[11] = k[9];
}
static void data_vec(const Values& x, uint32_t* o) noexcept {  // (.y: the fog type, the blend word above it: form_key.hpp (6))
  o[0] = x.kd.tgNorm, o[1] = x.kd.fogType | x.kd.blend, o[2] = x.kd.alphaRef[0], o[3] = x.kd.alphaRef[1];
}
static void texscale_vec(const Values& v, uint32_t i, float* o) noexcept {
  o[0] = static_cast<float>(v.texScale[i][0]) + 1.0f, o[1] = static_cast<float>(v.texScale[i][1]) + 1.0f, o[2] = o[3] = 0.0f;
}
static void indmtx_vec(const Values& v, uint32_t i, float* o) noexcept {
  const float* m = v.indMtx[i];
  o[0] = m[0], o[1] = m[1], o[2] = m[2], o[3] = m[3], o[4] = m[4], o[5] = m[5], o[6] = std::exp2f(v.indScaleExp[i]), o[7] = 0.0f;
}
// (render1-vk45) THE TRACE of a pass (copy_list): for each GX block byte, where it comes from: a Values byte (its offset), a constant
// byte (the form's and the key's data: its value), or a computed member (above: its member, element and byte in it)
struct Trace {
  const uint8_t* base = nullptr;  // (the Values the pass reads)
  std::vector<uint8_t> kind;      // 0 nothing, 1 Values, 2 constant, 3 computed
  std::vector<uint32_t> val;      // Values offset; the constant byte; member << 24 | element << 16 | byte
};
// (render1-vk33) `need`: null, or the GX block's 16-byte units a reader takes (a bit a unit, gx::MaxUniformSize / 16 bits): a put
// that touches none of them is not written (the rest of the block's bytes are left as they were); the projection, which the motion
// target's block copies from inside the block, is written always
constexpr uint32_t kNeedWords = (gx::MaxUniformSize / 16u + 63u) / 64u;
static uint32_t block_pass(const gx::ShaderInfo& info, const gx::ShaderConfig& sc, const Values& v, uint8_t* p, uint16_t* gxAt,
                           const uint64_t* need = nullptr, Trace* tr = nullptr) noexcept {
  uint32_t at = 0;
  const auto wanted = [&](size_t n) {
    if (need == nullptr)
      return true;
    for (uint32_t u = at / 16u, e = static_cast<uint32_t>((at + n - 1) / 16u); u <= e; ++u)
      if ((need[u >> 6] >> (u & 63u) & 1u) != 0)
        return true;
    return false;
  };
  const auto trace = [&](const void* src, size_t n, uint32_t member, uint32_t index) {
    const auto* b = static_cast<const uint8_t*>(src);
    for (size_t k = 0; k < n && at + k < tr->kind.size(); ++k) {
      if (member != 0xFF)
        tr->kind[at + k] = 3, tr->val[at + k] = member << 24 | index << 16 | static_cast<uint32_t>(k);
      else if (b + k >= tr->base && b + k < tr->base + sizeof(Values))
        tr->kind[at + k] = 1, tr->val[at + k] = static_cast<uint32_t>(b + k - tr->base);
      else
        tr->kind[at + k] = 2, tr->val[at + k] = b[k];
    }
  };
  const auto put = [&](const void* src, size_t n) {
    if (tr != nullptr)
      trace(src, n, 0xFF, 0);
    if (p != nullptr && wanted(n))
      std::memcpy(p + at, src, n);
    at += static_cast<uint32_t>(n);
  };
  // (render1-vk45) a computed member's bytes (above): put, and traced as computed
  const auto putc = [&](Member m, uint32_t i, const void* src, size_t n) {
    if (tr != nullptr)
      trace(src, n, static_cast<uint32_t>(m), i);
    if (p != nullptr && wanted(n))
      std::memcpy(p + at, src, n);
    at += static_cast<uint32_t>(n);
  };
  // (`n` elements of `bytes` each start here, the first one element `i` of member `m`)
  const auto mark = [&](Member m, uint32_t i = 0, uint32_t n = 1, uint32_t bytes = 0) {
    if (gxAt == nullptr)
      return;
    if (at % 16u != 0 || bytes % 16u != 0)
      ++gxAt[kPlaces];
    for (uint32_t k = 0; k < n; ++k)
      gxAt[slot_of(m, i + k)] = static_cast<uint16_t>((at + k * bytes) / 16u);
  };
  mark(Member::Viewport);
  {
    float o[4];
    viewport_vec(v, v, o);
    putc(Member::Viewport, 0, o, 16);
  }
  if (info.lineMode != 0) {
    mark(Member::Line);
    uint32_t o[4];
    line_vec(info.lineMode, v, o);
    putc(Member::Line, 0, o, 16);
  }
  float proj[16];
  proj_rows(v, proj);
  mark(Member::Proj);
  if (tr != nullptr)
    trace(proj, sizeof proj, static_cast<uint32_t>(Member::Proj), 0);
  if (p != nullptr)
    std::memcpy(p + at, proj, sizeof proj);  // (always: PrevProj below is the same rows)
  at += static_cast<uint32_t>(sizeof proj);
  mark(Member::PnPos, 0, 10, 48);
  for (uint32_t i = 0; i < 10; ++i)
    put(v.pn[i], 48);
  mark(Member::TexMtx, 0, 10, 48);
  put(v.texMtx, sizeof v.texMtx);
  mark(Member::PnNrm, 0, 10, 48);
  for (uint32_t i = 0; i < 10; ++i)
    put(v.pn[i] + 12, 48);
  for (uint32_t i = 0; i < info.loadsTevReg.size(); ++i)
    if (info.loadsTevReg.test(i)) {
      mark(Member::TevReg, i);
      put(v.tevReg[i], 16);
    }
  if (info.lightingEnabled) {
    mark(Member::Lights, 0, 8, 80);
    put(v.lights, sizeof v.lights);
    mark(Member::LightMask);
    put(v.lightMask, sizeof v.lightMask);
  }
  for (uint32_t i = 0; i < info.sampledColorChannels.size(); ++i) {
    if (!info.sampledColorChannels.test(i))
      continue;
    for (uint32_t c = i; c < 4; c += 2) {  // (the colour channel, then its alpha channel)
      // (THE CONTROLS THE RECORD FOLLOWS: the form's own key `sc`, never the live GX controls: gen.hpp "THE ONE RECORD")
      const auto& cc = sc.colorChannels[c];
      // (render1-vk1 1b: a family's block by its bits, form_key family_config: the channel's own lighting is its vertex text's)
      if ((fzr::form_key::is_family(sc) ? info.lightingEnabled : cc.lightingEnabled) && cc.ambSrc == GX_SRC_REG) {
        mark(Member::ChanAmb, c);
        put(v.chanAmb[c], 16);
      }
      if (cc.matSrc == GX_SRC_REG) {
        mark(Member::ChanMat, c);
        put(v.chanMat[c], 16);
      }
    }
  }
  for (uint32_t i = 0; i < info.sampledKColors.size(); ++i)
    if (info.sampledKColors.test(i)) {
      mark(Member::Konst, i);
      put(v.konst[i], 16);
    }
  if (info.usesPTTexMtx.any()) {
    mark(Member::PtTexMtx, 0, 20, 48);
    put(v.ptTexMtx, sizeof v.ptTexMtx);
  }
  // THE KEY's DATA (gen_info.cpp's room, gen_source.cpp's `tg{i}_mtx`, `tg{i}_post`, `gen_data`): the values canon() took out
  for (uint32_t i = 0; i < 8; ++i) {
    if ((info.tgData >> i & 1u) == 0)
      continue;
    mark(Member::TgMtx, i);
    put(tg_mtx(v, v.kd.tgMtx[i]), 48);
    mark(Member::TgPost, i);
    put(tg_post(v, v.kd.tgPost[i]), 48);
  }
  if (info.usesData) {
    mark(Member::Data);
    uint32_t o[4];
    data_vec(v, o);
    putc(Member::Data, 0, o, 16);
  }
  if (info.usesProg) {  // (the families: the draw's Program, rec::data_of; none: zeros, one stage passing zero, counted)
    static constexpr uint32_t kNoProgram[uber::ProgramVec4 * 4] = {};
    if (v.kd.prog == nullptr && p != nullptr)
      g_noProgram.fetch_add(1, std::memory_order_relaxed);
    mark(Member::Prog, 0, 1, uber::ProgramVec4 * 16);
    put(v.kd.prog != nullptr ? v.kd.prog : kNoProgram, uber::ProgramVec4 * 16);
  }
  if (info.usesFog) {
    mark(Member::Fog);
    float o[20];
    fog_vecs(v, v, o);
    putc(Member::Fog, 0, o, sizeof o);
  }
  for (uint32_t i = 0; i < 8; ++i) {
    float sv[4];
    texscale_vec(v, i, sv);
    mark(Member::TexScale, i);
    putc(Member::TexScale, i, sv, 16);
  }
  if (info.usedIndTexMtxs.any()) {
    for (uint32_t i = 0; i < 3; ++i) {
      float rows[8];
      indmtx_vec(v, i, rows);
      mark(Member::IndMtx, i);
      putc(Member::IndMtx, i, rows, sizeof rows);
    }
  }
  for (uint32_t i = 0; i < info.sampledTextures.size(); ++i)
    if (info.sampledTextures.test(i)) {
      mark(Member::SizeBias, i);
      put(v.sizeBias[i], 16);
    }
  if (info.softCard != 0) {  // (no generated form reads it: a soft card has no form; the member's room only)
    static constexpr float kNone[4] = {};
    put(kNone, 16);
  }
  if (info.gbAt != 0) {
    // the motion target's block: the picture before's projection is this one's (the head's own lines place a draw in the
    // picture before), then the draw's identity words
    mark(Member::PrevProj);
    putc(Member::PrevProj, 0, proj, sizeof proj);
    mark(Member::Ident);
    put(v.ident, 16);
  }
  return at;
}
}  // namespace aurora::fzr::gen
namespace aurora::fzr::rec {
// THE DRAW's PROGRAM (shadow.hpp): made once a structure (the key's ShaderConfig bytes; ~0.15 us a draw for the hash and the find)
const uint32_t* program_of(const gx::PipelineConfig& key) noexcept {
  thread_local std::unordered_map<uint64_t, std::unique_ptr<uber::Program>> t_programs;
  thread_local uint64_t t_last = 0;
  thread_local const uber::Program* t_lastProgram = nullptr;
  const uint64_t h = xxh3_hash_s(&key.shaderConfig, sizeof key.shaderConfig, 0);
  if (h == t_last && t_lastProgram != nullptr)
    return t_lastProgram->w;
  auto& slot = t_programs[h];
  if (!slot) {
    gx::PipelineConfig c = key;
    form_key::canon_structure(c);
    slot = std::make_unique<uber::Program>(uber::program_from_gx(c.shaderConfig));
  }
  t_last = h, t_lastProgram = slot.get();
  return slot->w;
}
}  // namespace aurora::fzr::rec
namespace aurora::fzr::gen {
uint32_t block(const gx::ShaderInfo& info, const gx::ShaderConfig& sc, const Values& v, uint8_t* p) noexcept {
  return block_pass(info, sc, v, p, nullptr);
}

// THE ONE RECORD: a form's table of places: block()'s dry pass over the form's own (info, key) = where each member starts in
// the GX-layout block, then the inverse of GenForm::rec = where the record's block holds that vec4 (rec[i]: the GX vec4 that
// record vec4 i holds; bit 31: + 3 x the draw's current matrix = the "current matrix" slot of a compacted array)
static void places_of(Form& f) noexcept {
  static const Values kZero{};
  std::array<uint16_t, kPlaces + 1> gxAt;
  gxAt.fill(kNone16);
  gxAt[kPlaces] = 0;
  (void)block_pass(f.info, f.config.shaderConfig, kZero, nullptr, gxAt.data());
  f.placeFault = gxAt[kPlaces] != 0;
  std::copy(gxAt.begin(), gxAt.begin() + kPlaces, f.gxAt.begin());
  f.at.fill(kNone16);
  const auto find = [&](uint32_t want) noexcept {
    for (size_t i = 0; i < f.rec.size(); ++i)
      if (f.rec[i] == want)
        return static_cast<uint16_t>(i);
    return kNone16;
  };
  for (uint32_t s = 0; s < kPlaces; ++s)
    if (gxAt[s] != kNone16)
      f.at[s] = find(gxAt[s]);
  if (gxAt[slot_of(Member::PnPos)] != kNone16)
    f.at[kCurPos] = find(gxAt[slot_of(Member::PnPos)] | 0x80000000u);
  if (gxAt[slot_of(Member::PnNrm)] != kNone16)
    f.at[kCurNrm] = find(gxAt[slot_of(Member::PnNrm)] | 0x80000000u);
}
MemberDim member_dim(Member m) noexcept { return m < Member::Count ? kDim[static_cast<uint32_t>(m)] : MemberDim{0, 0}; }
uint32_t member_at(const Form& f, Member m, uint32_t index) noexcept {
  if (m >= Member::Count)
    return kAbsent;
  if (index == kCurrentMtx)
    return m == Member::PnPos ? f.at[kCurPos] : m == Member::PnNrm ? f.at[kCurNrm] : kAbsent;
  return index < kDim[static_cast<uint32_t>(m)].count ? f.at[slot_of(m, index)] : kAbsent;
}
// (render1-vk86) THE RECORD AS THE FORM's INTERFACE (gen.hpp Plan): each vec4 of the record's block and of the constant block named by
// the member element it holds (the inverse of the form's places), once a form
bool plan_of(const Form& f, Plan& out) noexcept {
  out = Plan{};
  std::vector<Place> inv(gx::MaxUniformSize / 16u + 64u, Place{0xFF, 0, 0, 0});
  for (uint32_t m = 0; m < kMembers; ++m)
    for (uint32_t i = 0; i < kDim[m].count; ++i) {
      const uint16_t at = f.gxAt[slot_of(static_cast<Member>(m), i)];
      for (uint32_t s = 0; at != kNone16 && s < kDim[m].vec4 && at + s < inv.size(); ++s)
        if (inv[at + s].member == 0xFF)  // (the projection's rows are PrevProj's too: the first member claims them)
          inv[at + s] = Place{static_cast<uint8_t>(m), static_cast<uint8_t>(i), static_cast<uint8_t>(s), 0};
    }
  bool ok = true;
  const auto name = [&](uint32_t gx, std::vector<Place>& to) {
    const uint32_t g = gx & 0xFFFFFFu;  // (bit 31, the current matrix's slot: the draw's current matrix is 0, the row's matrix 0)
    if (g >= inv.size() || inv[g].member == 0xFF) {
      ok = false;
      to.push_back(Place{0xFF, 0, 0, 0});
      return;
    }
    to.push_back(inv[g]);
  };
  for (const uint32_t r : f.rec)
    name(r, out.rec);
  for (const uint32_t r : f.crec)
    name(r, out.cst);
  out.headVec4 = f.shape.headVec4, out.constPlaces = f.constPlaces;
  for (uint32_t q = 0; q < 16; ++q)
    out.tg[q] = f.tgAt[q] != UINT32_MAX ? 1 : 0;
  out.word3 = (f.ask & gx::GenForm::FogData) != 0 ? blend_word(f) : 0u;
  out.ok = ok;
  return ok;
}

// THE ENTRY ON THE STATE STRUCT: the record from the values (no GX state read)
uint32_t fill(const Form& f, const Values& v, float* dst, uint32_t vtxAt, const uint32_t* words, uint32_t places, uint32_t spare,
              const uint32_t* arrays) noexcept {
  // (word 3: the form's own data in the low 8 bits (BlendData's class; the fog type is the block's Data vec4 now), the caller's
  // spare above them)
  const uint32_t word3 = (f.ask & gx::GenForm::FogData) != 0 ? (spare << 8) | blend_word(f) : spare;
  uint32_t head[24] = {vtxAt, v.currentPnMtx, places, word3};
  if (words != nullptr)
    std::memcpy(head + 4, words, 8 * sizeof(uint32_t));
  if (arrays != nullptr)
    std::memcpy(head + 12, arrays, 12 * sizeof(uint32_t));
  std::memcpy(dst, head, f.shape.headVec4 * 16u);
  // the GX-layout block, then the record's block: the vec4s the form reads (gx.hpp GenForm::rec). (render1-vk33) Only the block's
  // members that hold a vec4 the record takes are written (block_pass `need`; render1-vk81: the whole block's compare, AURORA_FZR_FILL_VERIFY,
  // is gone)
  alignas(16) uint8_t blk[gx::MaxUniformSize + 64];
  const uint32_t cur = 3u * v.currentPnMtx;
  uint64_t need[kNeedWords] = {};
  constexpr bool sparse = true;
  if (sparse)
    for (size_t i = 0; i < f.rec.size(); ++i) {
      const uint32_t at = (f.rec[i] & 0xFFFFFFu) + ((f.rec[i] >> 31) != 0 ? cur : 0u);
      if (at < kNeedWords * 64u)
        need[at >> 6] |= uint64_t{1} << (at & 63u);
    }
  const uint32_t n = block_pass(f.info, f.config.shaderConfig, v, blk, nullptr, sparse ? need : nullptr);
  std::memset(blk + n, 0, 64);  // (the block's last vec4 may end past what was written: its alignment)
  float* out = dst + f.shape.headVec4 * 4u;
  for (size_t i = 0; i < f.rec.size(); ++i) {
    const uint32_t at = (f.rec[i] & 0xFFFFFFu) + ((f.rec[i] >> 31) != 0 ? cur : 0u);
    std::memcpy(out + 4 * i, blk + size_t{16} * at, 16);
  }
  return f.shape.recordVec4;
}

// (render1-vk45, handles.md step 4) THE RECORD BY COPIES: a form's record traced once (copy_list: block_pass over values whose
// key's data is the way's), each record vec4 then a few copies: from the held values (a value group's decode, in place), from the
// draw's own (extras: the render viewport, the textures' sizes, the identity; the key's data), a constant (the key's data's Program,
// the identity matrices, the neutral K2 / K3), or a computed member (block_pass's own helpers, once a member a draw)
namespace {
constexpr bool extra_at(uint32_t off) noexcept {
  return off < offsetof(Values, logicalW) || (off >= offsetof(Values, sizeBias) && off < offsetof(Values, sizeBias) + sizeof(Values::sizeBias)) ||
         (off >= offsetof(Values, ident) && off < offsetof(Values, ident) + sizeof(Values::ident)) || off >= offsetof(Values, kd);
}
constexpr uint32_t kKonst2 = offsetof(Values, konst) + 32, kKonst3 = offsetof(Values, konst) + 48;
}  // namespace
bool copy_list(const Form& f, const form_key::Data& kd, uint8_t neutralTail, Copies& out) noexcept {
  out = Copies{};
  thread_local Values tv;  // (render1-vk65: the game thread makes copy lists too)
  std::memset(&tv, 0, sizeof tv);
  tv.kd = kd;
  Trace tr;
  tr.base = reinterpret_cast<const uint8_t*>(&tv);
  tr.kind.assign(gx::MaxUniformSize + 64, 0), tr.val.assign(gx::MaxUniformSize + 64, 0);
  const uint32_t n = block_pass(f.info, f.config.shaderConfig, tv, nullptr, nullptr, nullptr, &tr);
  (void)n;
  static constexpr float kWhite[4] = {1.f, 1.f, 1.f, 1.f};
  // (render1-vk69) one vec4 of the GX block (`gxVec4`, `cur`: + the draw's current matrix) as ops into `ops` at byte `dstAt`
  const auto emit = [&](uint32_t gxVec4, bool cur, uint32_t dstAt, std::vector<Copies::Op>& ops) {
    const uint32_t g = 16u * gxVec4;
    uint32_t k = 0;
    while (k < 16) {
      const uint32_t b = g + k;
      const uint8_t kind = b < tr.kind.size() ? tr.kind[b] : 0;
      Copies::Op op{};
      op.dst = static_cast<uint16_t>(dstAt + k);
      uint32_t len = 1;
      if (kind == 1) {
        const uint32_t off = tr.val[b];
        while (k + len < 16 && tr.kind[b + len] == 1 && tr.val[b + len] == off + len)
          ++len;
        const bool k2 = (neutralTail & 1u) != 0 && off >= kKonst2 && off < kKonst2 + 16, k3 = (neutralTail & 2u) != 0 && off >= kKonst3 && off < kKonst3 + 16;
        if (k2 || k3) {  // (the neutral post stages' constants: the Program's own, packet_gma values_now)
          op.base = Copies::kConst, op.src = static_cast<uint32_t>(out.consts.size());
          for (uint32_t j = 0; j < len; ++j) {
            const uint32_t at = off - (k2 ? kKonst2 : kKonst3) + j;
            out.consts.push_back(k2 ? reinterpret_cast<const uint8_t*>(kWhite)[at] : 0);
          }
        } else
          op.base = extra_at(off) ? Copies::kExtra : static_cast<uint8_t>(Copies::kHeld | (cur ? Copies::kCur : 0)), op.src = off;
      } else if (kind == 2) {
        while (k + len < 16 && tr.kind[b + len] == 2)
          ++len;
        op.base = Copies::kConst, op.src = static_cast<uint32_t>(out.consts.size());
        for (uint32_t j = 0; j < len; ++j)
          out.consts.push_back(static_cast<uint8_t>(tr.val[b + j]));
      } else if (kind == 3) {
        const uint32_t v0 = tr.val[b];
        while (k + len < 16 && tr.kind[b + len] == 3 && tr.val[b + len] == v0 + len)
          ++len;
        op.base = Copies::kComputed, op.member = static_cast<uint8_t>(v0 >> 24), op.index = static_cast<uint8_t>(v0 >> 16), op.src = v0 & 0xFFFFu;
        out.computed |= 1u << op.member;
      } else {
        while (k + len < 16 && (b + len >= tr.kind.size() || tr.kind[b + len] == 0))
          ++len;
        op.base = Copies::kZero;
      }
      op.n = static_cast<uint16_t>(len);
      // (one op a run: joined to the one before where it continues it)
      if (!ops.empty()) {
        Copies::Op& l = ops.back();
        if (l.base == op.base && l.dst + l.n == op.dst && op.base != Copies::kComputed && op.base != Copies::kConst && op.base != Copies::kZero &&
            l.src + l.n == op.src) {
          l.n = static_cast<uint16_t>(l.n + op.n), k += len;
          continue;
        }
        if (l.base == op.base && l.dst + l.n == op.dst && (op.base == Copies::kConst || op.base == Copies::kZero) &&
            (op.base == Copies::kZero || l.src + l.n == op.src)) {
          l.n = static_cast<uint16_t>(l.n + op.n), k += len;
          continue;
        }
      }
      ops.push_back(op);
      k += len;
    }
  };
  for (size_t i = 0; i < f.rec.size(); ++i)
    emit(f.rec[i] & 0xFFFFFFu, (f.rec[i] >> 31) != 0, static_cast<uint32_t>(16u * i), out.ops);
  // (render1-vk69) THE CONSTANT BLOCK: the form's members of the way (gx.hpp ConstBlock), then each texgen slot matrix: the block's when
  // every byte of it is a constant of the way (an identity: tg_mtx / tg_post), else the record's, after the form's block
  for (size_t i = 0; i < f.crec.size(); ++i)
    emit(f.crec[i], false, static_cast<uint32_t>(16u * (f.constPlaces + i)), out.cops);
  uint32_t cAt = f.constPlaces + static_cast<uint32_t>(f.crec.size()), rAt = static_cast<uint32_t>(f.rec.size());
  out.places.fill(0);
  for (uint32_t q = 0; q < 16; ++q) {
    if (f.tgAt[q] == UINT32_MAX)
      continue;
    bool fixed = true;
    for (uint32_t b = 16u * f.tgAt[q]; b < 16u * (f.tgAt[q] + 3u); ++b)
      fixed = fixed && b < tr.kind.size() && tr.kind[b] == 2;
    for (uint32_t r = 0; r < 3; ++r)
      emit(f.tgAt[q] + r, false, 16u * ((fixed ? cAt : rAt) + r), fixed ? out.cops : out.ops);
    out.places[q] = fixed ? 0x80000000u | cAt : rAt;
    (fixed ? cAt : rAt) += 3;
  }
  out.recVec4 = f.shape.headVec4 + rAt, out.constVec4 = cAt;
  // (render1-vk65) THE HOST's OPS: the copies the game thread cannot make (the draw's extras the renderer alone knows: the render
  // viewport, the textures' sizes, the identity; the computed members that read them: the viewport vec4, the fog's range centre).
  // The game thread fills the whole record with those extras 0 (and the key's data its own); fill_host makes these ops again
  for (size_t i = 0; i < out.ops.size(); ++i) {
    const Copies::Op& o = out.ops[i];
    if ((o.base & 7u) == Copies::kExtra ||
        ((o.base & 7u) == Copies::kComputed && (o.member == static_cast<uint8_t>(Member::Viewport) || o.member == static_cast<uint8_t>(Member::Fog))))
      out.host.push_back(static_cast<uint16_t>(i));
  }
  out.ok = true;
  return true;
}
namespace {
// (render1-vk69) the ops `ops` of a copy list into `out` (bytes) from `held` and `x`: the record's and the constant block's one runner
void run_ops(const Form& f, const Copies& c, const std::vector<Copies::Op>& ops, const Values& held, const Values& x, uint8_t* out) noexcept {
  const auto* hb = reinterpret_cast<const uint8_t*>(&held);
  const auto* xb = reinterpret_cast<const uint8_t*>(&x);
  const uint32_t cur = 96u * (held.currentPnMtx < 10 ? held.currentPnMtx : 0u);
  // the computed members a draw needs, each once (its bytes; by member and element)
  alignas(16) uint8_t comp[kMembers][8][80];
  uint8_t have[kMembers] = {};
  const auto computed = [&](uint32_t m, uint32_t i) -> const uint8_t* {
    if (i >= 8)
      i = 0;
    if ((have[m] >> i & 1u) != 0)
      return comp[m][i];
    have[m] |= static_cast<uint8_t>(1u << i);
    auto* o = comp[m][i];
    switch (static_cast<Member>(m)) {
    case Member::Viewport: viewport_vec(held, x, reinterpret_cast<float*>(o)); break;
    case Member::Line: line_vec(f.info.lineMode, held, reinterpret_cast<uint32_t*>(o)); break;
    case Member::Proj:
    case Member::PrevProj: proj_rows(held, reinterpret_cast<float*>(o)); break;
    case Member::Fog: fog_vecs(held, x, reinterpret_cast<float*>(o)); break;
    case Member::Data: data_vec(x, reinterpret_cast<uint32_t*>(o)); break;
    case Member::TexScale: texscale_vec(held, i, reinterpret_cast<float*>(o)); break;
    case Member::IndMtx: indmtx_vec(held, i < 3 ? i : 0, reinterpret_cast<float*>(o)); break;
    default: std::memset(o, 0, 80); break;
    }
    return o;
  };
  for (const Copies::Op& op : ops) {
    uint8_t* d = out + op.dst;
    switch (op.base & 7u) {
    case Copies::kHeld: std::memcpy(d, hb + op.src + ((op.base & Copies::kCur) != 0 ? cur : 0u), op.n); break;
    case Copies::kExtra: std::memcpy(d, xb + op.src, op.n); break;
    case Copies::kConst: std::memcpy(d, c.consts.data() + op.src, op.n); break;
    case Copies::kComputed: std::memcpy(d, computed(op.member, op.index) + op.src, op.n); break;
    default: std::memset(d, 0, op.n); break;
    }
  }
}
}  // namespace
uint32_t fill_copies(const Form& f, const Copies& c, const Values& held, const Values& x, float* dst, uint32_t vtxAt,
                     const uint32_t* words, uint32_t places, uint32_t spare) noexcept {
  const uint32_t word3 = (f.ask & gx::GenForm::FogData) != 0 ? (spare << 8) | blend_word(f) : spare;
  uint32_t head[24] = {vtxAt, held.currentPnMtx, places, word3};
  if (words != nullptr)
    std::memcpy(head + 4, words, 8 * sizeof(uint32_t));
  std::memcpy(dst, head, f.shape.headVec4 * 16u);
  run_ops(f, c, c.ops, held, x, reinterpret_cast<uint8_t*>(dst + f.shape.headVec4 * 4u));
  return c.recVec4;
}
void const_block(const Form& f, const Copies& c, const form_key::Data& kd, float* dst) noexcept {
  thread_local Values z;  // (no held value: every op of the block is the way's; the key's data for the Data vec4)
  std::memset(&z, 0, sizeof z);
  z.kd = kd;
  std::memset(dst, 0, size_t{c.constVec4} * 16);
  std::memcpy(dst, c.places.data(), std::min<size_t>(sizeof c.places, size_t{f.constPlaces} * 16));
  run_ops(f, c, c.cops, z, z, reinterpret_cast<uint8_t*>(dst));
}
// (render1-vk65) the host's part of a record the game thread filled (Copies::host): the vertex bytes' start (head word 0) and the
// ops that read the draw's extras, made from `held` and `x` as fill_copies makes them (the same helpers, the same bytes)
void fill_host(const Form& f, const Copies& c, const Values& held, const Values& x, float* dst, uint32_t vtxAt) noexcept {
  std::memcpy(dst, &vtxAt, 4);
  auto* out = reinterpret_cast<uint8_t*>(dst + f.shape.headVec4 * 4u);
  const auto* xb = reinterpret_cast<const uint8_t*>(&x);
  alignas(16) float vp[4], fog[20];
  bool haveVp = false, haveFog = false;
  for (const uint16_t i : c.host) {
    const Copies::Op& op = c.ops[i];
    uint8_t* d = out + op.dst;
    if ((op.base & 7u) == Copies::kExtra) {
      std::memcpy(d, xb + op.src, op.n);
      continue;
    }
    if (op.member == static_cast<uint8_t>(Member::Viewport)) {
      if (!haveVp)
        viewport_vec(held, x, vp), haveVp = true;
      std::memcpy(d, reinterpret_cast<const uint8_t*>(vp) + op.src, op.n);
    } else {
      if (!haveFog)
        fog_vecs(held, x, fog), haveFog = true;
      std::memcpy(d, reinterpret_cast<const uint8_t*>(fog) + op.src, op.n);
    }
  }
}
std::string stats_line() {
  std::lock_guard lock{g_learnLock};  // (render1-vk65: learn()'s tables, the game thread asks too)
  const size_t n = g_forms.size();
  return fmt::format("gen: {} forms learnt in {} asks (lines {}, matrix-indexed {}, range fog {}, soft card {}, layout fault {}, "
                     "indexed attributes {}; no pipeline asked {}), pipelines made {}, refused {}, no source {}; a record {}-{} "
                     "vec4 (mean {:.1f}), most maps {}; own-group forms {} (pipelines made {}, refused {}); asks answered by the last forms {}; the fog type is DATA (one form for every type, none included)",
                     n, g_asks, g_flagCount[0], g_flagCount[1], g_flagCount[2], g_flagCount[3], g_flagCount[4], g_flagCount[5],
                     g_noPipeline, g_made.load(), g_failed.load(), g_noSource.load(), n != 0 ? g_recMin : 0, g_recMax,
                     n != 0 ? double(g_recSum) / double(n) : 0.0, g_mapsMax, g_ownForms, g_ownMade.load(), g_ownFailed.load(), g_mru) +
         fmt::format("; the slot-free key{}: {} aliases (forms drawn by another's pipeline), {} refused", g_slotsMode == 2 ? " (AURORA_FZR_GEN_SLOTS=2: reversed cores)" : "",
                     g_aliases, g_aliasRefused) +
         fmt::format("; stub since the start: drawn {}, not for its maps {}, pipeline not made {}, no room {}", g_note[0], g_note[1],
                     g_note[2], g_note[3]) +
         (g_time ? fmt::format("; AURORA_FZR_GEN_TIME: learn {:.0f} ns an ask (the forms' making apart: {:.1f} ms in all), fill {:.0f} "
                               "ns a draw ({} fills)",
                               double(g_learnNs) / double(std::max<uint64_t>(g_asks, 1)), double(g_makeNs) / 1e6,
                               double(g_fillNs) / double(std::max<uint64_t>(g_fills, 1)), g_fills)
                 : std::string{});
}

// THE UNIT PASS of THE ONE RECORD (gen.hpp member_check; tests/fzr_gen_unit; no game, no device, no GX state)
std::string member_check(const std::vector<gx::PipelineConfig>& seed, int* mismatches, bool selfTest) {
  if (mismatches != nullptr)
    *mismatches = -1;
  // values that are all different (whole numbers a float holds exactly), so a member found at another member's place shows
  Values mv{};
  {
    float next = 3.f;
    const auto seq = [&](float* a, size_t n) {
      for (size_t i = 0; i < n; ++i)
        a[i] = next, next += 1.f;
    };
    mv.renderW = 2560.f, mv.renderH = 1440.f, mv.renderLeft = 0.f, mv.logicalW = 640.f, mv.logicalH = 480.f, mv.logicalLeft = 0.f;
    mv.fogType = 2, mv.pointSize = 12, mv.lineWidth = 18, mv.pointTexOffset = 1, mv.lineTexOffset = 2, mv.lineHalfAspect = 1;
    mv.pointMask = 0x35, mv.lineMask = 0x5A;
    seq(mv.proj, 16), seq(&mv.pn[0][0], 240), seq(&mv.texMtx[0][0], 120), seq(&mv.ptTexMtx[0][0], 240), seq(&mv.tevReg[0][0], 16);
    seq(&mv.konst[0][0], 16), seq(&mv.lights[0][0], 160), seq(&mv.chanMat[0][0], 16), seq(&mv.chanAmb[0][0], 16), seq(mv.fogColor, 4);
    seq(&mv.fogA, 1), seq(&mv.fogB, 1), seq(&mv.fogC, 1), seq(&mv.indMtx[0][0], 18), seq(&mv.sizeBias[0][0], 32);
    for (uint32_t i = 0; i < 4; ++i)
      mv.lightMask[i] = 0xA0000001u + i, mv.ident[i] = 0xC0DE0000u + i;
    for (uint32_t i = 0; i < 8; ++i)
      mv.texScale[i][0] = static_cast<uint16_t>(20000 + 2 * i), mv.texScale[i][1] = static_cast<uint16_t>(20001 + 2 * i);
    mv.fogRangeCenter = 320;
    for (uint32_t i = 0; i < 10; ++i)
      mv.fogRangeK[i] = static_cast<uint16_t>(30000 + i);
    for (uint32_t i = 0; i < 3; ++i)
      mv.indScaleExp[i] = static_cast<int8_t>(i + 1);
    // (render1-vk25) THE KEY's DATA (form_key.hpp Data, block_pass's TgMtx / TgPost / Data / Prog): data slot i names texture
    // matrix i and post matrix i (each its own values above), the Data words and the Program words all different
    for (uint32_t i = 0; i < 8; ++i)
      mv.kd.tgMtx[i] = static_cast<uint8_t>(GX_TEXMTX0 + 3 * i), mv.kd.tgPost[i] = static_cast<uint8_t>(GX_PTTEXMTX0 + 3 * i);
    mv.kd.tgNorm = 0xA5, mv.kd.fogType = 2, mv.kd.blend = 0x350, mv.kd.alphaRef[0] = 17, mv.kd.alphaRef[1] = 201;
  }
  static uint32_t s_prog[uber::ProgramVec4 * 4];
  for (uint32_t i = 0; i < uber::ProgramVec4 * 4; ++i)
    s_prog[i] = 0xB0000000u + i;
  mv.kd.prog = s_prog;
  constexpr uint32_t kAsks = 3;
  static const uint32_t kAsk[kAsks] = {gx::GenForm::FogData, gx::GenForm::FogData | gx::GenForm::OwnClip | gx::GenForm::LineHead,
                                       gx::GenForm::FogData | gx::GenForm::Whole};
  static const char* const kAskName[kAsks] = {"the engine's (Compact)", "the plain head's (Compact, lines)", "Whole"};
  struct Tot {
    uint64_t forms = 0, noForm = 0, found = 0, cur = 0, leftOut = 0, notHeld = 0, vec4s = 0, mismatch = 0, unexplained = 0, fault = 0;
  } tot[kAsks];
  uint32_t rows = 0, configs = 0, said = 0;
  std::unordered_map<uint64_t, bool> seen;
  std::vector<float> rec;
  std::vector<uint8_t> covered;
  {
    for (const gx::PipelineConfig& key : seed) {
      ++rows;
      // (render1-vk25: THE FORM KEY, as every key site: a key not canon'd is no family and has no text, build_shader_source)
      gx::PipelineConfig kept = key;
      form_key::canon(kept);
      kept.shaderConfig.fogType = GX_FOG_PERSP_LIN;  // (the fog type is data: a form's key leaves it out)
      if (!seen.emplace(xxh3_hash(kept.shaderConfig), true).second)
        continue;
      ++configs;
      for (uint32_t a = 0; a < kAsks; ++a) {
        Tot& t = tot[a];
        Form f;
        shape_form(f, kept, Head::Table, kAsk[a]);
        if (selfTest)  // (the pass must be able to fail: two members' places exchanged in this copy of the form's table)
          std::swap(f.at[slot_of(Member::TexScale, 0)], f.at[slot_of(Member::TexScale, 1)]);
        uint32_t none = gx::GenForm::SoftCard | gx::GenForm::Layout;
        if ((kAsk[a] & gx::GenForm::LineHead) == 0)
          none |= gx::GenForm::Lines;
        if ((f.shape.flags & none) != 0) {
          ++t.noForm;
          continue;
        }
        ++t.forms;
        t.fault += f.placeFault ? 1u : 0u;
        mv.currentPnMtx = static_cast<uint32_t>((configs + a) % 10u);
        rec.assign(size_t{4} * f.shape.recordVec4 + 4, -7.f);
        (void)fill(f, mv, rec.data(), 0x1234u, nullptr, 0, 0, nullptr);
        const float* blk = rec.data() + size_t{4} * f.shape.headVec4;  // the record's block
        const uint32_t nb = f.shape.blockVec4;
        covered.assign(nb, 0);
        t.vec4s += nb;
        const auto bad = [&](Member m, uint32_t i, const char* why) {
          ++t.mismatch;
          if (said++ < 12)
            std::fprintf(stderr, "[fzr-gen] member_at: config %016llx ask %s: member %u[%u]: %s\n",
                         (unsigned long long)xxh3_hash(kept.shaderConfig), kAskName[a], static_cast<unsigned>(m), i, why);
        };
        // (one element: looked up, its floats `want` compared where `cmp` has the float's bit, its vec4s taken)
        const auto check = [&](Member m, uint32_t i, const float* want, uint32_t cmp, bool written) {
          const uint32_t at = member_at(f, m, i);
          const uint32_t n = member_dim(m).vec4;
          if (at == kAbsent) {
            const bool matrices = m == Member::PnPos || m == Member::TexMtx || m == Member::PnNrm || m == Member::PtTexMtx;
            if (i == kCurrentMtx || !written)
              ++t.notHeld;
            else if (matrices)
              ++t.leftOut;  // (a matrix the specialised form does not read: Compact left it out)
            else
              bad(m, i, "block() writes it and the record does not hold it");
            return;
          }
          if (!written)
            return bad(m, i, "a place for a member block() does not write");
          if (at + n > nb)
            return bad(m, i, "its place is past the record's block");
          for (uint32_t k = 0; k < n; ++k)
            if (covered[at + k]++ != 0)
              return bad(m, i, "its place is another member's too");
          for (uint32_t k = 0; k < 4 * n; ++k)
            if (((cmp >> k) & 1u) != 0 && std::memcmp(&blk[size_t{4} * at + k], &want[k], 4) != 0)
              return bad(m, i, "the record holds something else at its place");
          i == kCurrentMtx ? ++t.cur : ++t.found;
        };
        const auto wr = [&](Member m, uint32_t i) { return f.gxAt[slot_of(m, i)] != kNone16; };
        float w[20];
        const uint32_t c = mv.currentPnMtx;
        check(Member::Viewport, 0, (w[0] = mv.renderW, w[1] = mv.renderH, w[2] = mv.logicalW, w[3] = mv.logicalH, w), 0xFu, true);
        {
          const bool points = f.info.lineMode == 3;
          w[0] = static_cast<float>(points ? mv.pointSize : mv.lineWidth) / 6.f;
          const uint32_t mask = points ? mv.pointMask : mv.lineMask;
          std::memcpy(&w[3], &mask, 4);
          check(Member::Line, 0, w, 0x9u, wr(Member::Line, 0));
        }
        check(Member::Proj, 0, mv.proj, 0xF0FFu, wr(Member::Proj, 0));  // (the depth row is the fill's own: not compared)
        for (uint32_t i = 0; i < 10; ++i) {
          check(Member::PnPos, i, mv.pn[i], 0xFFFu, wr(Member::PnPos, i));
          check(Member::TexMtx, i, mv.texMtx[i], 0xFFFu, wr(Member::TexMtx, i));
          check(Member::PnNrm, i, mv.pn[i] + 12, 0xFFFu, wr(Member::PnNrm, i));
        }
        check(Member::PnPos, kCurrentMtx, mv.pn[c], 0xFFFu, true);
        check(Member::PnNrm, kCurrentMtx, mv.pn[c] + 12, 0xFFFu, true);
        for (uint32_t i = 0; i < 4; ++i) {
          check(Member::TevReg, i, mv.tevReg[i], 0xFu, wr(Member::TevReg, i));
          check(Member::ChanAmb, i, mv.chanAmb[i], 0xFu, wr(Member::ChanAmb, i));
          check(Member::ChanMat, i, mv.chanMat[i], 0xFu, wr(Member::ChanMat, i));
          check(Member::Konst, i, mv.konst[i], 0xFu, wr(Member::Konst, i));
        }
        for (uint32_t i = 0; i < 8; ++i) {
          check(Member::Lights, i, mv.lights[i], 0xFFFFFu, wr(Member::Lights, i));
          w[0] = static_cast<float>(mv.texScale[i][0]) + 1.f, w[1] = static_cast<float>(mv.texScale[i][1]) + 1.f, w[2] = 0.f, w[3] = 0.f;
          check(Member::TexScale, i, w, 0xFu, wr(Member::TexScale, i));
          check(Member::SizeBias, i, mv.sizeBias[i], 0xFu, wr(Member::SizeBias, i));
        }
        std::memcpy(w, mv.lightMask, 16);
        check(Member::LightMask, 0, w, 0xFu, wr(Member::LightMask, 0));
        for (uint32_t i = 0; i < 20; ++i)
          check(Member::PtTexMtx, i, mv.ptTexMtx[i], 0xFFFu, wr(Member::PtTexMtx, i));
        std::memcpy(w, mv.fogColor, 16);
        w[4] = mv.fogA, w[5] = mv.fogB, w[6] = mv.fogC;
        check(Member::Fog, 0, w, 0x7Fu, wr(Member::Fog, 0));  // (the range centre and table are the fill's own sums)
        for (uint32_t i = 0; i < 3; ++i)
          check(Member::IndMtx, i, mv.indMtx[i], 0x3Fu, wr(Member::IndMtx, i));
        {
          // (the picture before's projection is this picture's: the record's own Proj again)
          const uint32_t pj = member_at(f, Member::Proj);
          float none[16] = {};
          check(Member::PrevProj, 0, pj != kAbsent ? &blk[size_t{4} * pj] : none, 0xFFFFu, wr(Member::PrevProj, 0));
        }
        std::memcpy(w, mv.ident, 16);
        check(Member::Ident, 0, w, 0xFu, wr(Member::Ident, 0));
        for (uint32_t i = 0; i < 8; ++i) {
          check(Member::TgMtx, i, mv.texMtx[i], 0xFFFu, wr(Member::TgMtx, i));
          check(Member::TgPost, i, mv.ptTexMtx[i], 0xFFFu, wr(Member::TgPost, i));
        }
        {
          const uint32_t d[4] = {mv.kd.tgNorm, mv.kd.fogType | mv.kd.blend, mv.kd.alphaRef[0], mv.kd.alphaRef[1]};
          std::memcpy(w, d, 16);
          check(Member::Data, 0, w, 0xFu, wr(Member::Data, 0));
        }
        {
          float pw[uber::ProgramVec4 * 4];
          std::memcpy(pw, s_prog, sizeof pw);
          // (one element of 26 vec4s: its 104 words compared, the mask's 32 bits a time)
          const uint32_t at = member_at(f, Member::Prog);
          const bool written = wr(Member::Prog, 0);
          if (at == kAbsent) {
            if (written)
              bad(Member::Prog, 0, "block() writes it and the record does not hold it");
          } else if (!written) {
            bad(Member::Prog, 0, "a place for a member block() does not write");
          } else if (at + uber::ProgramVec4 > nb) {
            bad(Member::Prog, 0, "its place is past the record's block");
          } else {
            bool clash = false, differ = false;
            for (uint32_t k = 0; k < uber::ProgramVec4; ++k)
              clash |= covered[at + k]++ != 0;
            differ = std::memcmp(&blk[size_t{4} * at], pw, sizeof pw) != 0;
            if (clash)
              bad(Member::Prog, 0, "its place is another member's too");
            else if (differ)
              bad(Member::Prog, 0, "the record holds something else at its place");
            else
              ++t.found;
          }
        }
        for (uint32_t k = 0; k < nb; ++k)
          if (covered[k] == 0) {
            if (t.unexplained++ == 0 && said++ < 12)
              std::fprintf(stderr, "[fzr-gen] member_at: config %016llx ask %s: record block vec4 %u (GX vec4 %u) is no member's\n",
                           (unsigned long long)xxh3_hash(kept.shaderConfig), kAskName[a], k, f.rec[k] & 0xFFFFFFu);
          }
      }
    }
  }
  uint64_t all = 0, forms = 0;
  std::string by;
  for (uint32_t a = 0; a < kAsks; ++a) {
    const Tot& t = tot[a];
    all += t.mismatch + t.unexplained + t.fault;
    forms += t.forms;
    by += fmt::format("{}ask {}: {} forms ({} no form), {} members found at rec's places + {} current-matrix slots, {} matrices left out "
                      "(not read by the form), {} record vec4s, {} mismatches, {} record vec4s unexplained, {} layout faults",
                      a != 0 ? "; " : "", kAskName[a], t.forms, t.noForm, t.found, t.cur, t.leftOut, t.vec4s, t.mismatch, t.unexplained,
                      t.fault);
  }
  if (mismatches != nullptr)
    *mismatches = forms != 0 ? static_cast<int>(std::min<uint64_t>(all, 1u << 30)) : -1;
  return fmt::format("[fzr-gen] member_at: {} seed keys read, {} distinct ShaderConfigs (the fog type as data), motion block {}: {}; "
                     "IN ALL {} forms, {} mismatches",
                     rows, configs, gx::gbuffer::on() ? "on" : "off", by, forms, all);
}

// ==================================== THE ONE ADAPTER ====================================
// STEP F (nogx3; AURORA_GX_STATE_GONE): the whole adapter is the GX path's and is not in the product: values come from the
// record (rec::values_for, the recorder's Values), textures' size and bias from the texture record; its last callers (the
// engine's claimed-GX-draw face, models.cpp take_gen) are the engine9 LAST row's
}  // namespace aurora::fzr::gen
