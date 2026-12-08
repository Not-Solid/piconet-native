// fzr models (part 10, Part::Meshes): THE GAME's MODELS, the core's one part for them (render1-vk82, stage 1: what-made-it-run.md
// 10.H). It claims the marks the game's model renderer draws under: BODY 1 (a machine's body, pilot and parts), COURSE 4,
// SCENERY 5, OBJECT 9, SCREEN 14, and VIEW 3 with bits 16-23 == 1 (a Garage machine's model; the menu part has VIEW's 0).
// What it draws: their immediate draws and list calls, straight from their packets as every part's are (a model whose vertices
// the game rewrites, attr & 0x18: fn_80078360's path, pilots and animated venue meshes, keeps the game's body and so its draws);
// and (render1-vk85, RULE 5) THE BAKED MODELS' RUNS: op 1 RUN, the rows of consecutive model draws (models.hpp), each copied once
// into the frame's storage and recorded as ONE command, the marker, at its place in the stream; the render worker draws it
// (models_draw.cpp). (render1-vk116) op 2 LIST_KIT / op 3 LIST_FREE: a display list's kit, made at its first call, and its retire
// (kit.hpp list_made); each call is a LIST row in a run.
#include "fzr.hpp"
#include "models.hpp"
#include "stream.hpp"
#include "world.hpp"
#include "kit.hpp"
#include "gma.hpp"
#include "models_entry.hpp"
#include "shadow.hpp"  // (render1-vk102: TargetNow)
#include "material.hpp"  // (render1-vk104: the TEX records' sampler places)
#include "rec.hpp"

#include "../gfx/recording.hpp"
#include "../gx/fifo.hpp"
#include "../gx/gx.hpp"

#include <aurora/gfx.hpp>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace aurora::gx::fifo {
extern bool g_drawingOff;  // (lib/gx/pipe.cpp: set_drawing_off, the host's word around a frame)
}
namespace aurora::fzr {
namespace {
constexpr uint8_t kOpRun = 1, kOpListKit = 2, kOpListFree = 3;  // (render1-vk116: 2 / 3 the display lists' kits)
gfx::DrawTypeId g_type = gfx::InvalidDrawType;
uint32_t g_markers = 0;
uint64_t g_runs = 0, g_runBytes = 0, g_off = 0, g_noRoom = 0;

// THE HOOKS' TEXTURES AND PAGES (render1-vk90; kit.hpp loose / hook_places), on the stream thread in stream order: a STATE whose
// hooks' block names textures binds them (the events carry them to the worker before the frame's rows); a row under such a STATE
// (its version, by layer, as the worker reads them) gets its mesh's sampler page with the hook's maps, once a (mesh, hook shape).
// (render1-vk93, 10.K: the stream thread does nothing per row) ONLY THE RECORDS THE RUN's TAIL NAMES are read (gfx_fzr_geom.c: the
// hooked STATEs and the first row of each material and version under one); the rows are never walked here
struct HookedState {
  std::vector<uint32_t> words;  // (the STATE's words and block, copied: the packet is gone after this call)
  uint64_t shape = 0;
};
std::unordered_map<uint32_t, std::vector<HookedState>> g_hooked;  // (by layer: by version - 1; an empty shape: no hook)
std::unordered_set<uint64_t> g_placesDone;
// (render1-vk102, STAGE 2 rule 4: what-made-it-run.md 10.J) THE TARGET IN FORCE, by layer: the newest VIEW record the run's tail
// names (gfx_fzr_geom.c: every VIEW written goes into it). Its words [0..15) are __GXData +0x420 (projType, projMtx[6], the viewport's
// six, zOffset, zScale), [15..17) suScis0 / suScis1: decoded as the register file's would be (shadow.cpp target_of, the scissor box
// origin 342: the game never moves it)
struct LayerTarget {
  TargetNow now;
  bool have = false;
};
std::unordered_map<uint32_t, LayerTarget> g_targets;
uint64_t g_targetRecords = 0;
void target_from_view(const uint32_t* w, TargetNow& t) noexcept {
  float f[13];
  std::memcpy(f, w + 1, sizeof f);  // (projMtx[6], then the viewport's six; zOffset)
  for (int i = 0; i < 6; ++i)
    t.target.viewport[i] = f[6 + i];
  const uint32_t s0 = w[15], s1 = w[16];
  const int32_t tp = static_cast<int32_t>(s0 & 0x7FFu) - 342, lf = static_cast<int32_t>(s0 >> 12 & 0x7FFu) - 342;
  const int32_t bm = static_cast<int32_t>(s1 & 0x7FFu) - 342, rt = static_cast<int32_t>(s1 >> 12 & 0x7FFu) - 342;
  t.target.scissor[0] = lf, t.target.scissor[1] = tp;
  t.target.scissor[2] = rt - lf + 1 > 0 ? rt - lf + 1 : 0, t.target.scissor[3] = bm - tp + 1 > 0 ? bm - tp + 1 : 0;
  t.target.projType = w[0], t.target.pad = 0;
  float* m = t.proj;
  std::memset(m, 0, sizeof t.proj);
  m[0] = f[0], m[5] = f[2], m[10] = f[4], m[11] = f[5];
  if (w[0] == 1)  // (GX_ORTHOGRAPHIC)
    m[3] = f[1], m[7] = f[3], m[15] = 1.f;
  else
    m[2] = f[1], m[6] = f[3], m[14] = -1.f;
}
// (render1-vk104, STAGE 2 rule 5: what-made-it-run.md 10.N session 2) AN IMMEDIATE ROW's TEXTURES, a TEX record (gfx_fzr_geom.c's head
// comment) in the frame's own copy of the run: each map it describes made into its texture by identity (kit::imm_tex) HERE, the thread
// that owns textures, before the frame's rows reach the render worker; the answers written into the record in place (the live
// texture, its size and LOD bias; the maps' samplers' places in their page). The worker reads them; it never binds
constexpr uint32_t kTexHead = 4, kTexMap = 14, kTexAns = 6;  // (render1-vk133: word 13 the texels' given id)
uint64_t g_texRecs = 0, g_texMaps = 0, g_texNone = 0;
// (render1-vk105, rule 5's paletted kind) the maps of a palette format (CI4 / CI8 / CI14X2): a guest texture's, a host texture's, and of
// each those with no texture
uint64_t g_texPal[4] = {};
void tex_answers(uint8_t* q, uint32_t body) noexcept {
  uint32_t w[4];
  std::memcpy(w, q, 16);
  const uint32_t maps = w[1];
  gpu::SamplerDescriptor sd[8]{};
  uint32_t at = 16;
  ++g_texRecs;
  for (uint32_t m = 0; m < 8; ++m) {
    if ((maps >> m & 1u) == 0)
      continue;
    if (at + 4 * (kTexMap + kTexAns) > body)
      return;
    uint32_t o[kTexMap];
    std::memcpy(o, q + at, sizeof o);
    uint32_t bp[272] = {};
    const uint32_t b = m < 4 ? 0x80u : 0xA0u, k = m & 3u;
    bp[b + k] = o[0], bp[b + 4 + k] = o[1], bp[b + 8 + k] = o[2], bp[b + 0x14 + k] = o[3], bp[b + 0x18 + k] = o[4];
    const rec::Shadow sh{bp, nullptr, nullptr, nullptr};
    rec::HostTexWords hw;
    if (o[5] != 0)
      hw.address = uint64_t{o[6]} | uint64_t{o[7]} << 32, hw.width = o[8], hw.height = o[9], hw.format = o[10], hw.id = o[11], hw.version = o[12];
    const rec::TexRecord t = rec::tex_record_of(sh, m, o[5] != 0 ? &hw : nullptr);
    const kit::Tex* x = kit::imm_tex(t, o[5] != 0 ? 0u : o[13]);
    ++g_texMaps;
    if (const uint32_t f = t.host != 0 ? t.hostFormat : t.format; f >= 8u && f <= 10u)
      ++g_texPal[t.host != 0 ? 1 : 0], g_texPal[t.host != 0 ? 3 : 2] += x == nullptr ? 1u : 0u;
    uint8_t* a = q + at + 4 * kTexMap;
    const uint64_t live = reinterpret_cast<uintptr_t>(x != nullptr ? x->live.get() : nullptr);
    std::memcpy(a, &live, 8);
    if (x != nullptr)
      std::memcpy(a + 8, x->sizeBias, 16), sd[m] = x->sampler;
    else
      std::memset(a + 8, 0, 16), ++g_texNone;
    at += 4 * (kTexMap + kTexAns);
  }
  uint32_t page = 0;
  const uint32_t places = material::sampler_places(sd, 8, page);
  (void)material::vk_sampler_set(page);  // (render1-vk114: a page a TEX record grew gets its set now, as a kit's and a hook's do)
  std::memcpy(q + 8, &places, 4), std::memcpy(q + 12, &page, 4);
}
// (world-s2) THE HELD COURSE's hook places: a held view names, for each hooked template (its STATE, met before it in the layer's
// table), the meshes of the held placements under that hook: their places made as a row of theirs would make them (below)
void held_places(std::vector<HookedState>& tab, const uint8_t* q, uint32_t body) noexcept {
  world::HeldView v;
  std::memcpy(&v, q, sizeof v);
  if (v.sub != world::kView || v.nTpl > 64)
    return;
  const size_t keys = sizeof v + size_t{v.nTpl} * sizeof(world::Tpl) + size_t{v.nSlot} * sizeof(world::Slot) + size_t{v.nS} * sizeof(world::SRun);
  if (keys + size_t{v.nHook} * sizeof(world::HookKey) > body)
    return;
  for (uint32_t i = 0; i < v.nHook; ++i) {
    world::HookKey k;
    std::memcpy(&k, q + keys + size_t{i} * sizeof k, sizeof k);
    if (k.tpl >= v.nTpl)
      continue;
    world::Tpl t;
    std::memcpy(&t, q + sizeof v + size_t{k.tpl} * sizeof t, sizeof t);
    if (t.ver == 0 || t.ver > tab.size() || tab[t.ver - 1].shape == 0)
      continue;
    const HookedState& h = tab[t.ver - 1];
    const uint64_t matKey = uint64_t{k.keyLo} | uint64_t{k.keyHi} << 32, key = models::places_key(matKey, h.shape);
    if (!g_placesDone.insert(key).second)
      continue;
    if (const kit::MeshKit* mat = kit::mesh_of(matKey)) {
      models::Row r;
      r.key = r.matKey = matKey, r.flags = k.flags, r.model[0] = k.model0;
      const models::HookView hv = models::hook_of(h.words.data());
      gma::Out out;
      if (gma::program_from_gma(mat->rec, mat->layerIndex, models::values_of(h.words.data(), r, mat->code), out))
        kit::hook_places(key, *mat, hv.tex, hv.nTex, out.texObj);
    }
  }
}
// the run's records the tail names; `first` / `last`: the run's first and last VIEW (have: one met). `out`: the frame's own copy of
// the run (render1-vk104: the TEX records' answers written there; null: none, no room)
// (world-s3) the run's other view with a rectangle (world.hpp HeldMore, kMoreRect): it is the run's whole (gfx_fzr_world.c flushes around
// it); its rectangle is cleared (colour, alpha, depth) before the run's marker
struct MoreRect {
  bool have = false;
  float rect[4] = {};
};
void hooks_of(uint32_t layer, const uint8_t* p, uint8_t* out, uint32_t size, LayerTarget& first, LayerTarget& last, MoreRect& more) noexcept {
  const uint32_t* list = nullptr;
  uint32_t count = 0;
  const uint32_t records = models::run_tail(p, size, list, count);
  if (count == 0)
    return;
  auto& tab = g_hooked[layer];
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t at;
    std::memcpy(&at, list + i, 4);
    if (uint64_t{at} + 4 > records)
      continue;
    uint16_t n;
    std::memcpy(&n, p + at + 2, 2);
    if (n == 0 && p[at] == world::kHeld && uint64_t{at} + 8 <= records) {  // (world-s2) a held view: its hooked templates' meshes' places
      uint32_t big;
      std::memcpy(&big, p + at + 4, 4);
      if (big >= 8 + sizeof(world::HeldView) && at + big <= records)
        held_places(tab, p + at + 8, big - 8);
      if (big >= 8 + sizeof(world::HeldMore) && at + big <= records) {
        world::HeldMore mo;
        std::memcpy(&mo, p + at + 8, sizeof mo);
        if (mo.sub == world::kMore && (mo.flags & world::kMoreRect) != 0)
          more.have = true, std::memcpy(more.rect, mo.rect, sizeof more.rect);
      }
      continue;
    }
    if (n < 4 || at + n > records)
      continue;
    const uint8_t kind = p[at];
    const uint8_t* q = p + at + 4;
    const uint32_t body = n - 4u;
    if (kind == 8 && body >= 4 * kTexHead) {
      if (out != nullptr)
        tex_answers(out + at + 4, body);
    } else if (kind == 2 && body >= 4 + 4 * 17) {
      LayerTarget& t = first.have ? last : first;
      target_from_view(reinterpret_cast<const uint32_t*>(q + 4), t.now), t.have = true;
      if (&t == &first)
        last = first;
      ++g_targetRecords;
    } else if (kind == 1 && body >= 4 + 4 * (models::kStateWords + 1)) {
      uint32_t ver;
      std::memcpy(&ver, q, 4);
      if (ver == 0)
        continue;
      if (tab.size() < ver)
        tab.resize(ver);
      HookedState& h = tab[ver - 1];
      h.words.clear(), h.shape = 0;
      const uint32_t* w = reinterpret_cast<const uint32_t*>(q + 4);
      const models::HookView hv = models::hook_of(w);
      if (hv.hook != 0 && body >= 4 + 4 * (models::kStateWords + 1 + w[models::kStateWords])) {
        h.words.assign(w, w + models::kStateWords + 1 + w[models::kStateWords]);
        h.shape = models::hook_shape(hv);
        for (uint32_t k = 0; k < hv.nTex; ++k)
          (void)kit::loose(hv.tex + 9 * k);
      }
    } else if (kind == 4 && body >= models::kRowBytes) {
      models::Row r;
      models::row_of(q, r);
      const uint32_t sv = r.versions & 0xFFFFu;
      if (sv != 0 && sv <= tab.size() && tab[sv - 1].shape != 0) {
        const HookedState& h = tab[sv - 1];
        const uint64_t matKey = r.matKey != 0 ? r.matKey : r.key, key = models::places_key(matKey, h.shape);
        if (g_placesDone.insert(key).second)
          if (const kit::MeshKit* mat = kit::mesh_of(matKey)) {
            const models::HookView hv = models::hook_of(h.words.data());
            gma::Out out;
            if (gma::program_from_gma(mat->rec, mat->layerIndex, models::values_of(h.words.data(), r, mat->code), out))
              kit::hook_places(key, *mat, hv.tex, hv.nTex, out.texObj);
          }
      }
    }
  }
}

void packet(uint8_t op, const uint8_t* data, uint32_t size) noexcept {
  if (op == kOpListKit) {  // (render1-vk116: a display list's kit, made at its first call; and its retire)
    kit::list_made(data, size);
    return;
  }
  if (op == kOpListFree) {
    if (size >= 4) {
      uint32_t id;
      std::memcpy(&id, data, 4);
      kit::list_freed(id);
    }
    return;
  }
  if (op != kOpRun || size == 0)
    return;
  ++g_runs, g_runBytes += size;
  const uint32_t layer = stream::layer_now();
  models::imm_patterns();  // (render1-vk104: the immediate rows' index patterns, made once)
  LayerTarget first, last;
  MoreRect more;
  const auto r = gfx::push_storage(data, size);
  hooks_of(layer, data, r.size != 0 ? gfx::storage_bytes(r) : nullptr, size, first, last, more);
  if (first.have)
    g_targets[layer] = first;  // (the marker's screen block: the run's first view; the run's last stays in force after it)
  if (r.size == 0) {
    if (last.have)
      g_targets[layer] = last;
    ++g_noRoom;
    return;
  }
  models::Marker m;
  m.id = ++g_markers;
  m.at = r.offset, m.bytes = size;
  m.layer = stream::layer_now();
  {  // (the mapping now: map_logical_viewport is a scale and a move)
    const gfx::Viewport u = gx::map_logical_viewport({.left = 0, .top = 0, .width = 1, .height = 1, .znear = 0, .zfar = 1});
    m.scale[0] = u.width, m.scale[1] = u.height, m.move[0] = u.left, m.move[1] = u.top;
  }
  if (gx::fifo::g_drawingOff) {
    m.culls = ~0u, ++g_off;  // (a frame left out: nothing drawn, its states read: the frame's rows after it read them)
  } else {
    for (uint32_t k = 1; k < 32; ++k)
      m.culls |= stream::layer_culls(k) ? 1u << k : 0u;
  }
  m.worldClass = world_class(), m.machineClass0 = machine_class(0), m.screenBlock = screen_block();
  if (last.have)
    g_targets[layer] = last;
  if (g_type == gfx::InvalidDrawType)
    g_type = gfx::register_draw_type({.label = "fzr models"});
  const gx::fifo::HoldDrain hold;  // (from inside the stream: no drain of it)
  if (more.have && !gx::fifo::g_drawingOff) {  // (world-s3) another view's rectangle cleared first: black, the far depth
    const gfx::ClipRect logical{static_cast<int32_t>(std::lround(more.rect[0])), static_cast<int32_t>(std::lround(more.rect[1])),
                                static_cast<int32_t>(std::lround(more.rect[2])), static_cast<int32_t>(std::lround(more.rect[3]))};
    gfx::push_clear_rect(gx::map_logical_scissor(logical), true, true, true, {0.f, 0.f, 0.f, 1.f}, gx::UseReversedZ ? 0.f : 1.f);
  }
  if (!gfx::push_custom_draw(g_type, &m, sizeof m))
    ++g_noRoom;
}
void line(double frames) {
  if (frames <= 0)
    return;
  std::fprintf(stderr, "[fzr] (render1-vk85) the models' runs: %.1f a frame, %.0f bytes a frame; in frames left out %llu; no room %llu; "
               "(render1-vk102, rule 4) target records %.1f a frame; (render1-vk104, rule 5) TEX records %.1f a frame, maps %.1f, of them no "
               "texture %.1f; (render1-vk105) paletted maps: guest %llu (no texture %llu), host %llu (no texture %llu)\n", g_runs / frames,
               g_runBytes / frames, (unsigned long long)g_off, (unsigned long long)g_noRoom, g_targetRecords / frames, g_texRecs / frames,
               g_texMaps / frames, g_texNone / frames, (unsigned long long)g_texPal[0], (unsigned long long)g_texPal[2],
               (unsigned long long)g_texPal[1], (unsigned long long)g_texPal[3]);
  g_runs = g_runBytes = g_targetRecords = g_texRecs = g_texMaps = g_texNone = 0;
  g_texPal[0] = g_texPal[1] = g_texPal[2] = g_texPal[3] = 0;
  models::line(frames);
  kit::line(frames);
}
}  // namespace

uint64_t models::draw_type() noexcept { return g_type; }

// (render1-vk121) THE SCENE LOAD's ANCHOR MARKER (models.hpp Marker::late): no run, the layer now; its draws are the worker's
bool models::put_late(uint32_t anchorPlusOne) noexcept {
  if (g_type == gfx::InvalidDrawType || anchorPlusOne == 0)
    return false;
  models::Marker m;
  m.id = ++g_markers;
  m.layer = stream::layer_now();
  m.late = anchorPlusOne;
  const gx::fifo::HoldDrain hold;  // (from inside the stream: no drain of it)
  if (gfx::push_custom_draw(g_type, &m, sizeof m))
    return true;
  ++g_noRoom;
  return false;
}

// (render1-vk102, STAGE 2 rule 4) THE TARGET IN FORCE (fzr.hpp target_now / target_in_force): the layer's newest VIEW (g_targets)
const TargetNow* target_in_force() noexcept {
  const auto it = g_targets.find(stream::layer_now());
  return it != g_targets.end() && it->second.have ? &it->second.now : nullptr;
}
bool target_now(rec::Target& t) noexcept {
  const TargetNow* n = target_in_force();
  if (n == nullptr)
    return false;
  t = n->target;
  return true;
}

void part_models_init() noexcept {
  Hooks h;
  h.packet = packet;
  h.line = line;
  set_hooks(Part::Meshes, h);
}
}  // namespace aurora::fzr
