// fzr::kit (kit.hpp): STAGE 1 RULE 4, a baked model's kit made once at its file's load (render1-vk85)
#include "kit.hpp"

#include "geom.hpp"
#include "models.hpp"  // (render1-vk171: THE HELD CHECK's notes)
#include "gma.hpp"
#include "rec.hpp"
#include "shadow.hpp"
#include "../gfx/hash.hpp"
#include "../gx/shader_info.hpp"
#include "../gx/recomp.hpp"
#include "../gx/texture.hpp"
#include "../vk/textures.hpp"
#include "../gfx/frame.hpp"
#include "tlist.hpp"
#include "../../../../include/gxruntime/aurora_present.h"   // (render1-vk138: THE RECEIPTS' table and the object receipt)

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace aurora::fzr::kit {
namespace {
uint32_t be32(const uint8_t* p) noexcept { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint16_t be16(const uint8_t* p) noexcept { return static_cast<uint16_t>(p[0] << 8 | p[1]); }

std::unordered_map<uint32_t, std::shared_ptr<const FileKit>> g_files;  // (the stream thread's: by geom file number)
// (gpu-1 piece 2) a baked layout's descriptor (geom::descriptor) put once in the vertex buffer, never retired: its byte place;
// UINT32_MAX: no room now (asked again at the next bake)
uint32_t layout_place(uint16_t lid) noexcept {
  static std::mutex lock;
  static std::unordered_map<uint16_t, uint32_t> places;
  std::lock_guard lk(lock);
  if (const auto it = places.find(lid); it != places.end())
    return it->second;
  uint32_t d[geom::kDescriptorWords];
  geom::descriptor(lid, d);
  Mesh m;
  if (!mesh_make(d, sizeof d, nullptr, 0, m))
    return UINT32_MAX;
  places.emplace(lid, m.vtxAt);
  return m.vtxAt;
}
std::shared_ptr<Events> g_events;
std::mutex g_backLock;
std::vector<std::shared_ptr<const FileKit>> g_back;  // (given back by the render worker; let go on the stream thread)
std::vector<std::shared_ptr<const Tex>> g_texBack;   // (render1-vk114: the immediate rows' textures given back; likewise)
struct Stats {
  uint64_t files = 0, meshes = 0, baked = 0, notBaked = 0, noProgram = 0, tex = 0, texFixed = 0, texFailed = 0, lists = 0, noRoom = 0, noCopy = 0;
} g_st;

// THE RECORDS out of the file's COPY (render1-vk133: the bytes the game thread took at the file's set-up, geom::Copy; material::read's
// fields). A read outside the copy is lost (counted by the copy)
bool records_of(const geom::Copy& cp, uint32_t modelAt, uint32_t meshAt, uint32_t layersAt, material::Records& out,
                std::array<uint16_t, 3>& idx) noexcept {
  const uint8_t* model = cp.at(modelAt, 8);
  const uint8_t* mesh = cp.at(meshAt, 0x60);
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
  const uint32_t d = be32(mesh + 0x3C);
  std::memcpy(&out.distortion, &d, 4);
  out.blend = be32(mesh + 0x40);
  idx = {0xFFFF, 0xFFFF, 0xFFFF};
  const uint32_t n = out.layerCount < 3 ? out.layerCount : 3;
  for (uint32_t i = 0; i < n; ++i) {
    const uint16_t index = be16(mesh + 0x16 + 2 * i);
    idx[i] = index;
    if (index == 0xFFFF)
      break;
    const uint8_t* l = cp.at(layersAt + 0x20u * index, 0x20);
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
// (render1-vk96) A KIT TEXTURE's MEMORY: its race's own (the host address of that race's physical 0: bias + 0x80000000), where its file
// was loaded, whichever race is shown; null: the shown race's (the presentation part, one block every race shares). (render1-vk133) It
// names only the place the copies are known by (gx::texture::host_at): never read
constexpr uint32_t kMainBytes = 0x01800000u;
const void* memory_of(uint64_t bias, uint32_t phys) noexcept {
  return phys >= kMainBytes || bias == 0 ? nullptr : reinterpret_cast<const void*>(static_cast<uintptr_t>(bias + 0x80000000u));
}
// ---- (render1-vk133, no-late-reads.md) THE GIVEN STORE: the texels the game thread gave, by id (gfx_fzr_given.c: an id names a race's
// memory and a physical range for good), the newest bytes each; and by place (phys, bytes: the hooks' textures, whose STATE words carry
// no id) the newest id given there. The renderer's own memory: nothing here ever reads the game's ----
struct Given {
  std::vector<uint8_t> bytes;
  uint32_t phys = 0, gen = 0;  // (render1-vk138: gen, the game side's generation of these bytes: an older one never replaces a newer)
  uint64_t version = 0;
};
std::unordered_map<uint32_t, Given> g_given;
std::unordered_map<uint64_t, uint32_t> g_givenAt;
std::vector<uint32_t> g_givenNew;  // (ids given again since the last rebind: their Lives written again there)
uint64_t g_givenVersion = 0;
size_t g_givenBytes = 0;  // (render1-vk138: the store's bytes now)
struct GivenStats {
  uint64_t texels = 0, bytes = 0, fromCopies = 0, copyBytes = 0, objects = 0, objectsPending = 0, noTexels = 0, older = 0, gone = 0,
           goneBytes = 0, goneUnknown = 0, mostIds = 0, mostBytes = 0;
} g_gs;
// (render1-vk138, no-late-reads.md "THE RECEIPTS") what the store holds, for the host's game threads to read (aurora_present.h): written
// here only, after the bytes are in the store
volatile uint64_t g_held[AURORA_GIVEN_HELD_TEX + AURORA_GIVEN_HELD_OBJ] = {};
void held_set(uint32_t at, uint64_t v) noexcept { __atomic_store_n(&g_held[at], v, __ATOMIC_RELEASE); }
uint64_t held_get(uint32_t at) noexcept { return __atomic_load_n(&g_held[at], __ATOMIC_ACQUIRE); }
void given_put(uint32_t id, uint32_t phys, const uint8_t* p, uint32_t n, uint32_t gen) noexcept {
  if (id == 0)
    return;
  auto [it, made] = g_given.try_emplace(id);
  if (!made && gen < it->second.gen) {
    ++g_gs.older;  // (another stream's older bytes, decoded after newer ones: never over them)
    return;
  }
  g_givenBytes += size_t{n} - it->second.bytes.size();
  it->second.bytes.assign(p, p + n), it->second.phys = phys, it->second.gen = gen, it->second.version = ++g_givenVersion;
  g_givenAt[uint64_t{phys} << 32 | n] = id;
  held_set(id & (AURORA_GIVEN_HELD_TEX - 1u), uint64_t{id} << 32 | gen);
  g_gs.mostIds = std::max<uint64_t>(g_gs.mostIds, g_given.size()), g_gs.mostBytes = std::max<uint64_t>(g_gs.mostBytes, g_givenBytes);
  if (!made)
    g_givenNew.push_back(id);
}
const Given* given_of(uint32_t id) noexcept {
  const auto it = g_given.find(id);
  return it != g_given.end() ? &it->second : nullptr;
}
// A TEXTURE OBJECT's bind (the GXTexObj's four register words, as the hardware takes them at GXLoadTexObj: the same TEXTURE
// record the immediate draws make from the registers, rec::tex_record_of) from the texels given under `id`, or the copy standing at
// its place in the memory at `base`
rec::TexRecord record_of_words(const uint32_t w[4], uint32_t map) noexcept {
  static uint32_t bp[272];
  std::memset(bp, 0, sizeof bp);
  const uint32_t q = map & 3u, b = map < 4 ? 0x80u : 0xA0u;
  bp[b + q] = w[0], bp[b + 4 + q] = w[1], bp[b + 8 + q] = w[2], bp[b + 0x14 + q] = w[3];
  const rec::Shadow s{bp, nullptr, nullptr, nullptr};
  return rec::tex_record_of(s, map, nullptr);
}
// the Lives by what moves them: their texels' id, their object (its key: geom's), their texels' place (a copy made there)
std::unordered_map<uint32_t, std::vector<Live*>> g_byGiven;
std::unordered_map<uint64_t, std::vector<Live*>> g_byObj;
std::unordered_map<const void*, std::vector<Live*>> g_byPlace;
template <class K>
void index_drop(std::unordered_map<K, std::vector<Live*>>& m, const K& k, Live* l) noexcept {
  const auto it = m.find(k);
  if (it == m.end())
    return;
  std::erase(it->second, l);
  if (it->second.empty())
    m.erase(it);
}
void index_add(Live* l) noexcept {
  if (l->given != 0)
    g_byGiven[l->given].push_back(l);
  if (l->objKey != 0)
    g_byObj[l->objKey].push_back(l);
  if (l->at != nullptr)
    g_byPlace[l->at].push_back(l);
}
void index_forget(Live* l) noexcept {
  index_drop(g_byGiven, l->given, l), index_drop(g_byObj, l->objKey, l), index_drop(g_byPlace, l->at, l);
}
uint64_t texels_hash(const Live& l) noexcept {
  const Given* g = l.atCopy ? nullptr : given_of(l.given);
  return g != nullptr && !g->bytes.empty() ? xxh3_hash_s(g->bytes.data(), g->bytes.size(), 0) | 1u : 0u;
}
// (the stream thread) `l`'s bind from its record and its given texels (or the copy at its place); false: none (the old bind stands)
// (render1-vk148) A PLACE THE RENDERER MADE A COPY AT IS ITS OWN PICTURE: bound now from texels given out of game memory (no copy stands
// there: never made in a frame the renderer drew, or dropped), it is said (its first 24) and counted: the rule's check
uint64_t g_copyPlaceGiven = 0;
void copy_place_check(const void* at, bool atCopy, const rec::TexRecord& r, uint32_t given, const char* who) noexcept {
  if (atCopy || at == nullptr || gx::texture::copy_serial_at(at) == 0)
    return;
  if (g_copyPlaceGiven++ < 24)
    std::fprintf(stderr, "[fzr] (render1-vk148) FAILURE: a place the renderer made a copy at, bound from texels given out of game memory (%s): "
                 "%08x %ux%u format %u, given id %u, the copy's serial %llu\n", who, r.address, r.width, r.height, r.format, given,
                 (unsigned long long)gx::texture::copy_serial_at(at));
}
bool bind_live(Live& l, gfx::TextureBind& out) noexcept {
  const Given* g = given_of(l.given);
  l.at = gx::texture::host_at(l.base, l.rec.address);
  l.atCopy = l.at != nullptr && gx::texture::copy_texture_at(l.at) != nullptr;
  copy_place_check(l.at, l.atCopy, l.rec, l.given, l.loose ? "a hook's" : "a kit's");
  if (!l.atCopy && g == nullptr)
    ++g_gs.noTexels;
  return gx::texture::bind_given(l.base, l.map, l.rec, g != nullptr ? g->bytes.data() : nullptr,
                                 g != nullptr ? static_cast<uint32_t>(g->bytes.size()) : 0u, out);
}
bool bind_words(uint32_t obj, const uint32_t w[4], uint32_t map, uint64_t bias, uint32_t id, Tex& t) noexcept {
  auto live = std::make_shared<Live>();
  live->rec = record_of_words(w, map), live->map = map, live->given = id;
  live->base = memory_of(bias, live->rec.address);
  if (!bind_live(*live, live->bind) || !live->bind)
    return false;
  t.obj = obj;
  t.sampler = live->bind.get_descriptor();
  const auto sb = gx::size_bias_of(live->bind);
  std::memcpy(t.sizeBias, &sb, sizeof t.sizeBias);
  live->view = live->bind.ref->sampleTextureView.Get();
  live->hash = texels_hash(*live);
  t.live = std::move(live);
  return true;
}
// THE OBJECTS CHANGED (gfx_fzr_given.c op 3: a race's frame start found its file's object's words other than those given), newest by
// object; applied at the next rebind to the Lives of that object, and at a file's decode to its own (a race behind tells its loads later)
struct ObjNew {
  uint32_t w[4] = {}, id = 0;
};
std::unordered_map<uint64_t, ObjNew> g_objNew;
std::vector<uint64_t> g_objDue;
bool bind_of(const geom::Copy& cp, uint64_t bias, uint32_t obj, uint32_t map, uint64_t objKey, Tex& t) noexcept {
  const geom::Copy::Tex* ct = cp.tex(obj);
  if (ct == nullptr)
    return false;
  uint32_t w[4];
  std::memcpy(w, ct->w, 16);
  uint32_t id = ct->id;
  if (const auto it = g_objNew.find(objKey); it != g_objNew.end())
    std::memcpy(w, it->second.w, 16), id = it->second.id;  // (changed since the copy, told before the file's decode)
  if (!bind_words(obj, w, map, bias, id, t))
    return false;
  t.live->obj = obj, t.live->objKey = objKey;
  std::memcpy(t.live->words, w, 16);
  return true;
}
std::unordered_map<uint64_t, std::shared_ptr<Tex>> g_loose;  // (the hooks' textures, by loose_key)
std::unordered_map<uint64_t, const MeshKit*> g_keyed;        // (the kits' meshes by key: hook_places)
std::unordered_map<uint64_t, bool> g_placesTold;
Events& events();
// (render1-vk126) A BIND A KIT TEXTURE LEFT (bound again in place: re-pointed, its own place made, a copy at its address): held on the
// stream thread for kHoldFrames of its frames before it is let go. The render worker reads a Live's view at its frame's preparation
// and keeps it in its table slot until it sees the serial move; the stream thread runs at most FrameSlotCount frames ahead of the
// worker's frame end (frame.cpp's slots), so a view the worker may still name never loses its texture
struct LeftBind {
  uint64_t frame = 0;
  gfx::TextureBind bind;
  gfx::TextureHandle own;
};
constexpr uint64_t kHoldFrames = gfx::detail::FrameSlotCount + 2;
std::deque<LeftBind> g_left;
uint64_t g_rebindFrame = 0;
void leave(gfx::TextureBind&& b, gfx::TextureHandle&& own) noexcept {
  g_left.push_back(LeftBind{g_rebindFrame, std::move(b), std::move(own)});
}
struct Moves {
  uint64_t repointed = 0, repointFailed = 0, otherSize = 0, otherFormat = 0, otherSampler = 0, toldSame = 0, toldWritten = 0, ownMade = 0,
           copyBound = 0, copyFailed = 0;
} g_mv;
// a Live bound again IN PLACE from what it stands on now (its record, its given texels, the copy at its place): its view and serial move,
// the old bind held for the worker. Texels of another size / format / sampler than the load's are drawn with the load's Tex (sampler,
// size and LOD bias) and its mesh's sampler page, counted
bool rebind_live(Live& l) noexcept {
  gfx::TextureBind b;
  const void* oldAt = l.at;
  if (!bind_live(l, b) || !b)
    return false;
  if (l.at != oldAt) {
    index_drop(g_byPlace, oldAt, &l);
    if (l.at != nullptr)
      g_byPlace[l.at].push_back(&l);
  }
  leave(std::exchange(l.bind, std::move(b)), std::exchange(l.own, {}));
  l.hash = texels_hash(l);
  l.view = l.bind.ref->sampleTextureView.Get();
  ++l.serial;
  return true;
}
// THE KITS' TEXTURES MOVED (once a frame, the stream thread, gfx end_frame): (1) objects changed: re-pointed from their new words and
// texels; (2) texels given again: written again into the kit's own place when the bytes differ (the content cache's texture may be
// another's: the own place is made at the first change), the same bytes nothing; (3) a copy made at (or dropped from) a Live's place:
// bound again to what the place names now. Nothing here reads game memory: only what was given
std::vector<const void*> g_copies;
// (render1-vk151) THE SHOWN MEMORY MOVED (a cut: gx recomp::ram_moved; the copies' table moves with it, gx move_copy_textures): a Live
// that stands on the shown race's memory (base null: the presentation part, the hooks' textures) names its place in that memory, so it
// is bound again from where its place is now (bind_live: the copy standing there, else its given texels) and indexed there. Before, it
// kept the place and the copy of the memory before the cut, and a copy made at the new place never reached it: the emblems' depth
// picture (fn_1_FC760's Z8 copy, made again at each race's set-up) stayed the menu's for good (no-late-reads.md, session 5)
const void* g_ramWas = nullptr;
uint64_t g_movedLives = 0, g_movedPlaces = 0, g_moves = 0;
void memory_moved_rebind() noexcept {
  const void* now = gx::recomp::ram();
  const void* was = std::exchange(g_ramWas, now);
  if (was == nullptr || was == now)
    return;
  const auto* lo = static_cast<const uint8_t*>(was);
  const size_t size = gx::recomp::ram_size();
  std::vector<Live*> moved;
  for (const auto& [at, lives] : g_byPlace) {
    const auto* a = static_cast<const uint8_t*>(at);
    if (a < lo || static_cast<size_t>(a - lo) >= size)
      continue;
    for (Live* l : lives)
      if (l->base == nullptr && !l->imm)
        moved.push_back(l);
  }
  // (a Live bound to a copy, or whose new place holds one, is bound again; any other only moves its place: its given texels are the
  // same bytes, so its bind stands)
  for (Live* l : moved) {
    const void* at = gx::texture::host_at(l->base, l->rec.address);
    if (l->atCopy || (at != nullptr && gx::texture::copy_texture_at(at) != nullptr)) {
      ++(rebind_live(*l) ? g_movedLives : g_mv.copyFailed);
      continue;
    }
    index_drop(g_byPlace, l->at, l);
    l->at = at;
    if (at != nullptr)
      g_byPlace[at].push_back(l);
    ++g_movedPlaces;
  }
  ++g_moves;
}
void rebind_all() noexcept {
  ++g_rebindFrame;
  memory_moved_rebind();
  if (g_rebindFrame % 600 == 0) {  // (render1-vk138: the store's size and the process's commit through a session: no-late-reads.md)
    std::fprintf(stderr, "[fzr] (render1-vk138) the given store at frame %llu: %zu ids (%.1f MB)\n", (unsigned long long)g_rebindFrame,
                 g_given.size(), g_givenBytes / 1e6);
    tlist::mem_line("the given store's window");
  }
  while (!g_left.empty() && g_left.front().frame + kHoldFrames <= g_rebindFrame)
    g_left.pop_front();
  for (const uint64_t key : g_objDue) {
    const auto on = g_objNew.find(key);
    const auto lv = g_byObj.find(key);
    if (on == g_objNew.end() || lv == g_byObj.end())
      continue;
    const ObjNew n = on->second;
    g_objNew.erase(on);
    const std::vector<Live*> lives = lv->second;
    for (Live* l : lives) {
      if (std::memcmp(l->words, n.w, 16) == 0 && l->given == n.id)
        continue;
      const rec::TexRecord r = record_of_words(n.w, l->map);
      const rec::TexRecord was = l->rec;
      const uint32_t wasId = l->given;
      index_drop(g_byGiven, l->given, l);
      l->rec = r, l->given = n.id;
      l->base = memory_of(l->objBias, r.address);
      if (!rebind_live(*l)) {
        l->rec = was, l->given = wasId;
        ++g_mv.repointFailed;
      } else {
        g_mv.otherSize += r.width != was.width || r.height != was.height;
        g_mv.otherFormat += r.format != was.format;
        g_mv.otherSampler += r.mode0 != was.mode0 || r.mode1 != was.mode1;
        std::memcpy(l->words, n.w, 16);
        ++g_mv.repointed;
      }
      if (l->given != 0)
        g_byGiven[l->given].push_back(l);
    }
  }
  g_objDue.clear();
  std::vector<uint32_t> ids;
  ids.swap(g_givenNew);
  std::sort(ids.begin(), ids.end());
  ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
  for (const uint32_t id : ids) {
    const auto lv = g_byGiven.find(id);
    const Given* g = given_of(id);
    if (lv == g_byGiven.end() || g == nullptr)
      continue;
    for (Live* l : lv->second) {
      if (l->imm || l->atCopy)
        continue;  // (an immediate row's: asked again at its identity's next record; a copy's: the copy stands)
      const uint64_t h = xxh3_hash_s(g->bytes.data(), g->bytes.size(), 0) | 1u;
      if (h == l->hash) {
        ++g_mv.toldSame;
        continue;
      }
      const uint32_t need = l->rec.bytes;
      if (g->bytes.size() < need) {
        ++g_gs.noTexels;
        continue;
      }
      if (l->own) {
        gfx::write_texture(*l->own, {g->bytes.data(), need});
        ++g_mv.toldWritten;
      } else {  // (the first change: the kit's own place, once)
        const GXTexObj_& obj = l->bind.texObj;
        l->own = gfx::new_static_texture_2d(obj.width(), obj.height(), obj.mip_count(), obj.format(), {g->bytes.data(), need}, false,
                                            "fzr kit texture");
        gfx::TextureBind ownBind(l->bind.texObj, l->own, l->bind.generation);
        leave(std::exchange(l->bind, std::move(ownBind)), {});
        l->view = l->bind.ref->sampleTextureView.Get();
        ++l->serial, ++g_mv.ownMade;
      }
      l->hash = h;
    }
  }
  gx::texture::copies_made(g_copies);
  for (const void* at : g_copies) {
    const auto lv = g_byPlace.find(at);
    if (lv == g_byPlace.end())
      continue;
    const std::vector<Live*> lives = lv->second;
    for (Live* l : lives) {
      if (l->imm)
        continue;
      ++(rebind_live(*l) ? g_mv.copyBound : g_mv.copyFailed);
    }
  }
}

MakeClock g_make;
double ms_since(std::chrono::steady_clock::time_point& t) noexcept {
  const auto n = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(n - t).count();
  t = n;
  return ms;
}
void make_mesh(const geom::Copy& cp, uint64_t bias, const geom::Mesh& g, MeshKit& k) noexcept {
  auto tm = std::chrono::steady_clock::now();
  k.key = g.key, k.id = g.id, k.gen = g.gen, k.file = g.file;
  std::memcpy(k.centre, g.centre, sizeof k.centre), k.radius = g.radius;
  std::memcpy(k.bones, g.bones, sizeof k.bones);
  if (!records_of(cp, g.modelAt, g.meshAt, g.layersAt, k.rec, k.layerIndex))
    return;
  if (const uint8_t* c = cp.at(g.meshAt + 0x15u, 1))
    k.code = *c;
  if (const uint8_t* model = cp.at(g.modelAt, 0x24)) {  // (the model's first mesh's specular colour: fn_800756B0's lbl_801A3220 +0x10)
    const uint32_t head = be32(model + 0x20);
    if (const uint8_t* m = cp.at(g.modelAt + head, 0x10))
      k.modelSpec = be32(m + 0xC);
  }
  // THE DEFAULT PROGRAM: the vertex format and the textures the set-up loads
  gma::Values v;
  std::memcpy(v.modelSpec, &k.modelSpec, 4);
  gma::Out out;
  gx::ShaderConfig sc{};
  if (!gma::program_from_gma(k.rec, k.layerIndex, v, out, nullptr, &sc)) {
    ++g_st.noProgram;
    return;
  }
  g_make.programMs += ms_since(tm);
  for (uint32_t n = 0; n < 8; ++n) {
    const uint32_t obj = out.texObj[n];
    if (obj == 0 || tex_of(k, obj) != nullptr)
      continue;
    if (obj == gma::kRampTexObj || obj == gma::kIndTexObj || obj == gma::kIndColourTexObj) {  // (the game's fixed objects: one
      uint32_t w[9] = {obj};                                                                     //  texture each, every kit's)
      const uint8_t* o = cp.at(obj, 0x20);
      if (o == nullptr)
        continue;
      for (uint32_t i = 0; i < 8; ++i)
        w[1 + i] = be32(o + 4 * i);
      if (const Tex* t = loose(w))
        k.tex.push_back(*t), k.tex.back().obj = obj;
      continue;
    }
    Tex t;
    const uint64_t objKey = geom::key_of_obj(bias, obj);
    if (bind_of(cp, bias, obj, n, objKey, t))
      k.tex.push_back(std::move(t)), ++g_st.tex;
    else
      ++g_st.texFailed;
  }
  {  // the maps' samplers' places (the fixed page: the stream thread's)
    gpu::SamplerDescriptor sd[8]{};
    for (uint32_t n = 0; n < 8; ++n) {
      k.mapObj[n] = out.texObj[n];
      if (const Tex* t = tex_of(k, out.texObj[n]))
        sd[n] = t->sampler;
    }
    uint32_t page = 0;
    k.places = material::sampler_places(sd, 8, page);
    k.samplerSet = material::vk_sampler_set(page), k.page = page;
  }
  g_make.texMs += ms_since(tm);
  // THE BAKE (models.cpp route_span at cedbcff, once a list at the load): the format's attributes, the list's GX bytes baked, its
  // triangle indices as 16-bit, then the same turned (a, c, b)
  geom::AttrForm af[21];
  for (uint32_t a = 0; a <= GX_VA_TEX7; ++a) {
    const gx::AttrConfig& x = sc.attrs[a];
    af[a] = x.attrType == GX_NONE ? geom::AttrForm{} : geom::AttrForm{x.attrType, x.offset, x.compType, x.cnt};
  }
  const uint16_t lid = sc.vtxStride == g.stride ? geom::bake_layout(af, g.stride) : uint16_t{0};
  k.vertexKey = xxh3_hash_s(af, sizeof af, g.stride);
  const uint32_t lay = lid != 0 ? layout_place(lid) : UINT32_MAX;
  if (lid != 0 && lay == UINT32_MAX) {
    ++g_st.noRoom;
    models::held_note(models::Held::NotBaked);
    return;
  }
  if (lid == 0) {
    ++g_st.notBaked;
    models::held_note(models::Held::NotBaked);  // (render1-vk171: never drawn: THE HELD CHECK)
    return;
  }
  const geom::Pools p = geom::pools();
  static std::vector<uint8_t> baked;
  static std::vector<uint16_t> idx;
  bool all = true;
  for (uint32_t d = 0; d < g.lists; ++d) {
    const geom::List& l = g.list[d];
    List& o = k.list[k.lists];
    if (l.mixed != 0 || l.vtxCount == 0 || l.vtxCount > 65535u || l.indexCount == 0 ||
        uint64_t{l.vtxAt} + uint64_t{l.vtxCount} * g.stride > p.vertexBytes || uint64_t{l.firstIndex} + l.indexCount > p.indexCount) {
      all = false;
      continue;
    }
    idx.resize(size_t{l.indexCount} * 2);
    for (uint32_t i = 0; i < l.indexCount; ++i)
      idx[i] = idx[l.indexCount + i] = static_cast<uint16_t>(p.indices[l.firstIndex + i]);
    for (uint32_t i = 0; i + 2 < l.indexCount; i += 3)
      std::swap(idx[l.indexCount + i + 1], idx[l.indexCount + i + 2]);
    baked.clear();
    geom::bake(p.vertices + l.vtxAt, l.vtxCount, g.stride, af, lid, baked);
    g_make.bakeMs += ms_since(tm);
    const bool made = mesh_make(baked.data(), static_cast<uint32_t>(baked.size()), idx.data(), static_cast<uint32_t>(idx.size() * 2), o.m,
                   geom::layout(lid)->stride);
    g_make.meshMs += ms_since(tm);
    if (!made) {  // (render1-vk96: at a whole vertex: the group's draws name it by its vertex offset)
      ++g_st.noRoom, all = false;
      continue;
    }
    o.count = l.indexCount, o.layout = lid, o.lay = lay, o.which = l.which, o.slots = l.slots;
    o.first = o.m.idxAt / 2u, o.vertexOffset = static_cast<int32_t>(o.m.vtxAt / geom::layout(lid)->stride);
    ++k.lists, ++g_st.lists;
  }
  k.baked = k.lists != 0;
  ++(k.baked && all ? g_st.baked : g_st.notBaked);
  if (!(k.baked && all))
    models::held_note(models::Held::NotBaked);  // (render1-vk171: a list of it never drawn: THE HELD CHECK)
}
void let_go(const FileKit& f) noexcept {
  for (const MeshKit& m : f.meshes)
    for (uint32_t d = 0; d < m.lists; ++d) {
      Mesh c = m.list[d].m;  // (the kit stays as it is: the render worker may read it until the frame's walk is done)
      mesh_retire(c);
    }
}
Events& events() {
  if (!g_events)
    g_events = std::make_shared<Events>();
  return *g_events;
}
}  // namespace

const Tex* tex_of(const MeshKit& m, uint32_t obj) noexcept {
  for (const Tex& t : m.tex)
    if (t.obj == obj)
      return &t;
  return nullptr;
}

void file_loaded(uint32_t file, uint64_t bias, const std::vector<uint32_t>& meshIds, const geom::Copy& cp) noexcept {
  auto f = std::make_shared<FileKit>();
  f->file = file;
  f->meshes.resize(meshIds.size());
  for (uint32_t i = 0; i < cp.textures; ++i)  // (the texels the copy carries into the store: never over newer ones given)
    if (const geom::Copy::Tex* t = cp.tex_at(i); t != nullptr && t->id != 0)
      if (const uint8_t* p = cp.texels(*t)) {
        given_put(t->id, t->phys, p, t->bytes, t->gen);
        ++g_gs.fromCopies, g_gs.copyBytes += t->bytes;
      }
  for (size_t i = 0; i < meshIds.size(); ++i)
    if (const geom::Mesh* g = geom::by_id(meshIds[i]))
      make_mesh(cp, bias, *g, f->meshes[i]);
  ++g_st.files, g_st.meshes += meshIds.size();
  for (MeshKit& m : f->meshes) {
    if (m.key != 0)
      g_keyed[m.key] = &m;
    for (Tex& t : m.tex)
      if (t.live && !t.live->loose) {
        t.live->objBias = bias;
        index_add(t.live.get());
        g_objNew.erase(t.live->objKey);
      }
  }
  std::shared_ptr<const FileKit> c = f;
  g_files[file] = c;
  events().made.push_back(std::move(c));
}
void file_freed(uint32_t file) noexcept {
  const auto it = g_files.find(file);
  if (it == g_files.end())
    return;
  // (its retained regions given back now: mesh_retire holds them until the frame after this one ended on the render worker)
  let_go(*it->second);
  for (const MeshKit& m : it->second->meshes)  // (render1-vk133: its Lives leave the indexes: nothing moves them any more)
    for (const Tex& t : m.tex)
      if (t.live && !t.live->loose)
        index_forget(t.live.get());
  for (const MeshKit& m : it->second->meshes)
    if (const auto k = g_keyed.find(m.key); k != g_keyed.end() && k->second == &m)
      g_keyed.erase(k);
  events().freed.push_back(std::move(it->second));
  g_files.erase(it);
}
double g_rebindMs = 0;
void rebind() noexcept {
  const auto t0 = std::chrono::steady_clock::now();
  rebind_all();
  g_rebindMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}
double rebind_ms() noexcept { return g_rebindMs; }
const MakeClock& make_clock() noexcept { return g_make; }
uint64_t loose_key(const uint32_t* w) noexcept { return xxh3_hash_s(w, 36, 0x100Eu) | 1u; }
const Tex* loose(const uint32_t* w) noexcept {
  if (w[0] == 0)
    return nullptr;
  const uint64_t key = loose_key(w);
  if (const auto it = g_loose.find(key); it != g_loose.end())
    return it->second->live ? it->second.get() : nullptr;
  auto t = std::make_shared<Tex>();
  const uint32_t regs[4] = {w[1], w[2], w[3], w[4]};  // (the GXTexObj's mode0, mode1, image0, image3: the words bind_of reads)
  // (render1-vk133) its texels: the newest given at their place (the game thread gave them with the STATE's words, or with a file's
  // copy for the fixed objects: gfx_fzr_given.c); the shown race's memory names the copies' place
  const rec::TexRecord r = record_of_words(regs, 0);
  const auto at = g_givenAt.find(uint64_t{r.address} << 32 | r.bytes);
  if (bind_words(w[0], regs, 0, 0, at != g_givenAt.end() ? at->second : 0u, *t))
    ++g_st.tex;
  else
    ++g_st.texFailed;
  g_loose[key] = t;
  if (t->live)
    t->live->loose = true, index_add(t->live.get()), events().loose.emplace_back(key, t);
  return t->live ? t.get() : nullptr;
}
// (render1-vk104) THE IMMEDIATE ROWS' TEXTURES (kit.hpp imm_tex), by identity
std::unordered_map<uint64_t, std::shared_ptr<Tex>> g_imm;
uint64_t g_immBound = 0, g_immFailed = 0, g_immAgain = 0, g_immAsked = 0;
// (render1-vk114) the texture a record stands on, as a Live of its own. (render1-vk133) A guest map's texels: the ones given under `given`
// (or the copy at its place); asked again when that id was given anew, when a copy was made at its place, or (a host texture) at another
// version; a host texture of id 0 at every record
bool imm_bind(Live& l, const rec::TexRecord& t, uint32_t given, gfx::TextureBind& out) noexcept {
  if (t.host != 0)
    return gx::texture::bind_of_record(t.map, t, out) && out;
  l.given = given;
  const Given* g = given_of(given);
  l.givenVersion = g != nullptr ? g->version : 0;
  l.at = gx::texture::host_at(nullptr, t.address);
  l.copySerial = gx::texture::copy_serial_at(l.at);
  copy_place_check(l.at, l.at != nullptr && gx::texture::copy_texture_at(l.at) != nullptr, t, given, "an immediate row's");
  return gx::texture::bind_given(nullptr, t.map, t, g != nullptr ? g->bytes.data() : nullptr, g != nullptr ? static_cast<uint32_t>(g->bytes.size()) : 0u,
                                 out);
}
std::shared_ptr<Tex> imm_make(const rec::TexRecord& t, uint32_t given) noexcept {
  auto live = std::make_shared<Live>();
  live->rec = t, live->map = t.map, live->loose = true, live->imm = true;
  if (!imm_bind(*live, t, given, live->bind))
    return nullptr;
  auto x = std::make_shared<Tex>();
  x->sampler = live->bind.get_descriptor();
  const auto sb = gx::size_bias_of(live->bind);
  std::memcpy(x->sizeBias, &sb, sizeof x->sizeBias);
  live->view = live->bind.ref->sampleTextureView.Get();
  live->hash = t.host != 0 ? (t.hostId != 0 ? 1u : 0u) : 1u;
  x->live = std::move(live);
  return x;
}
// (render1-vk151) A FAILED immediate bind is named (its first 24): its place, size, format, the id its texels were given under and
// whether the store holds that id (no: given in a stream that never reached the renderer)
void imm_failed(const rec::TexRecord& t, uint32_t given) noexcept {
  models::held_note(models::Held::ImmFailed);  // (render1-vk171: THE HELD CHECK)
  if (g_immFailed++ < 24)
    std::fprintf(stderr, "[fzr] (render1-vk151) FAILED immediate bind: %08x %ux%u format %u map %u, given id %u (the store %s it)%s\n", t.address,
                 t.width, t.height, t.format, t.map, given, given_of(given) != nullptr ? "holds" : "does NOT hold",
                 t.host != 0 ? " (a host texture)" : "");
}
const Tex* imm_tex(const rec::TexRecord& t, uint32_t given) noexcept {
  const uint64_t key = t.host != 0 ? xxh3_hash_s(&t.map, 4, t.hostId != 0 ? uint64_t{t.hostId} | 1ull << 63 : t.hostAddress) | 1u : t.id;
  const auto it = g_imm.find(key);
  if (it == g_imm.end()) {
    auto x = imm_make(t, given);
    if (!x)
      return imm_failed(t, given), nullptr;
    ++g_immBound;
    return g_imm.emplace(key, std::move(x)).first->second.get();
  }
  Live& l = *it->second->live;
  bool again;
  if (t.host != 0) {
    again = l.hash == 0 || l.rec.hostVersion != t.hostVersion || l.rec.hostAddress != t.hostAddress || l.rec.hostWidth != t.hostWidth ||
            l.rec.hostHeight != t.hostHeight || l.rec.hostFormat != t.hostFormat;
  } else {
    const Given* g = given_of(given);
    again = l.given != given || l.givenVersion != (g != nullptr ? g->version : 0) ||
            l.copySerial != gx::texture::copy_serial_at(gx::texture::host_at(nullptr, t.address));
  }
  if (!again)
    return it->second.get();
  ++g_immAsked;
  gfx::TextureBind b;  // (what stands there now: the copy at the key, the texels as given, the host's new version)
  Live probe;
  if (!imm_bind(probe, t, given, b))
    return imm_failed(t, given), nullptr;
  if (b.ref.get() == l.bind.ref.get()) {  // (the same texture: the frame's order on the GPU gives each row what it held at its draw)
    l.rec = t, l.given = probe.given, l.givenVersion = probe.givenVersion, l.at = probe.at, l.copySerial = probe.copySerial;
    return it->second.get();
  }
  auto x = imm_make(t, given);
  if (!x)
    return imm_failed(t, given), nullptr;
  events().gone.push_back(std::move(it->second));
  it->second = std::move(x);
  ++g_immAgain;
  return it->second.get();
}
// (render1-vk133; stream thread, geom.cpp's part ops 3 and 5) what the game thread gave: texels by id, an object's new words
void texels_given(const uint8_t* data, uint32_t size) noexcept {
  uint32_t h[4];
  if (size < 16)
    return;
  std::memcpy(h, data, 16);
  if (h[2] > size - 16)
    return;
  given_put(h[0], h[1], data + 16, h[2], h[3]);  // (render1-vk138: h[3] the generation)
  ++g_gs.texels, g_gs.bytes += h[2];
}
void object_changed(const uint8_t* data, uint32_t size) noexcept {
  if (size < 32)
    return;
  uint64_t key;
  ObjNew n;
  std::memcpy(&key, data, 8), std::memcpy(n.w, data + 12, 16), std::memcpy(&n.id, data + 28, 4);
  g_objNew[key] = n;
  g_objDue.push_back(key);
  held_set(aurora_given_obj_slot(key), aurora_given_obj_receipt(key, n.w, n.id));  // (render1-vk138: its receipt)
  ++g_gs.objects;
}
// (render1-vk138) THE DEATHS TOLD (gfx_fzr_given.c op 6): u32 count, then the ids whose memory died. The store lets them go (a Live
// standing on one keeps the texture it was bound to: its file was freed before, or the range it names is dead) and their receipts go
void given_gone(const uint8_t* data, uint32_t size) noexcept {
  uint32_t n;
  if (size < 4)
    return;
  std::memcpy(&n, data, 4);
  if (n > (size - 4) / 4)
    return;
  for (uint32_t i = 0; i < n; ++i) {
    uint32_t id;
    std::memcpy(&id, data + 4 + 4 * i, 4);
    const auto it = g_given.find(id);
    if (it == g_given.end()) {
      ++g_gs.goneUnknown;  // (given, never decoded: a packet lost, or a race's stream that reached no one)
      continue;
    }
    const uint64_t place = uint64_t{it->second.phys} << 32 | it->second.bytes.size();
    if (const auto at = g_givenAt.find(place); at != g_givenAt.end() && at->second == id)
      g_givenAt.erase(at);
    const uint32_t slot = id & (AURORA_GIVEN_HELD_TEX - 1u);
    if ((held_get(slot) >> 32) == id)
      held_set(slot, 0);
    ++g_gs.gone, g_gs.goneBytes += it->second.bytes.size();
    g_givenBytes -= it->second.bytes.size();
    g_given.erase(it);
  }
}
volatile uint64_t* given_held() noexcept { return g_held; }
void given_size(size_t& ids, size_t& bytes) noexcept { ids = g_given.size(), bytes = g_givenBytes; }
const MeshKit* mesh_of(uint64_t key) noexcept {
  const auto it = g_keyed.find(key);
  return it != g_keyed.end() ? it->second : nullptr;
}
void hook_places(uint64_t key, const MeshKit& mat, const uint32_t* w, uint32_t nTex, const std::array<uint32_t, 8>& texObj) noexcept {
  if (g_placesTold.count(key) != 0)
    return;
  g_placesTold[key] = true;
  gpu::SamplerDescriptor sd[8]{};
  for (uint32_t n = 0; n < 8; ++n) {
    const uint32_t obj = texObj[n];
    if (obj >= gma::kHookTex0 && obj - gma::kHookTex0 < nTex) {
      if (const Tex* t = loose(w + 9 * (obj - gma::kHookTex0)))
        sd[n] = t->sampler;
    } else if (const Tex* t = tex_of(mat, obj)) {
      sd[n] = t->sampler;
    }
  }
  uint32_t page = 0;
  Places p;
  p.key = key, p.places = material::sampler_places(sd, 8, page), p.samplerSet = material::vk_sampler_set(page), p.page = page;
  events().places.push_back(p);
}
std::shared_ptr<Events> take() noexcept {
  {
    std::vector<std::shared_ptr<const FileKit>> back;
    std::vector<std::shared_ptr<const Tex>> texBack;
    {
      std::lock_guard lock{g_backLock};
      back.swap(g_back), texBack.swap(g_texBack);
    }
  }  // (the kits the worker gave back: their textures let go here, on the stream thread)
  if (!g_events || g_events->empty())
    return nullptr;
  return std::exchange(g_events, nullptr);
}
void give_back(std::shared_ptr<const FileKit>&& k) noexcept {
  std::lock_guard lock{g_backLock};
  g_back.push_back(std::move(k));
}
void give_back(std::vector<std::shared_ptr<const Tex>>&& t) noexcept {
  std::lock_guard lock{g_backLock};
  for (auto& x : t)
    g_texBack.push_back(std::move(x));
  t.clear();
}
// (render1-vk116) THE DISPLAY LISTS' KITS (kit.hpp list_made / list_freed), by id; their retained regions given back at the retire
std::unordered_map<uint32_t, std::shared_ptr<ListKit>> g_lists;
uint64_t g_listMade = 0, g_listFreed = 0, g_listNoRoom = 0, g_listBad = 0, g_listBytes = 0;
void list_made(const uint8_t* data, uint32_t size) noexcept {
  uint32_t h[3];
  if (size < 12) {
    ++g_listBad;
    return;
  }
  std::memcpy(h, data, 12);
  const uint32_t id = h[0], draws = h[1], bytes = h[2];
  if (id == 0 || g_lists.count(id) != 0)
    return;
  if (draws == 0 || bytes == 0 || uint64_t{12} + 8ull * draws + bytes != size) {
    ++g_listBad;
    return;
  }
  auto k = std::make_shared<ListKit>();
  k->id = id;
  if (!mesh_make(data + 12 + 8 * draws, bytes, nullptr, 0, k->m)) {
    ++g_listNoRoom;
    return;
  }
  k->draws.resize(draws);
  for (uint32_t i = 0; i < draws; ++i) {
    uint32_t w[2];
    std::memcpy(w, data + 12 + 8 * i, 8);
    k->draws[i].cmd = w[0] & 0xFFu, k->draws[i].count = w[0] >> 16, k->draws[i].at = k->m.vtxAt + w[1];
  }
  ++g_listMade, g_listBytes += bytes;
  g_lists[id] = k;
  events().listsMade.push_back(std::move(k));
}
void list_freed(uint32_t id) noexcept {
  const auto it = g_lists.find(id);
  if (it == g_lists.end())
    return;
  mesh_retire(it->second->m);  // (held until the frame after this one ended on the render worker: this frame's rows still read it)
  g_lists.erase(it);
  ++g_listFreed;
  events().listsFreed.push_back(id);
}
void line(double frames) {
  (void)frames;
  std::fprintf(stderr, "[fzr] (render1-vk116) the display lists' kits: made %llu (%llu vertex bytes), retired %llu, held %zu; no room %llu, bad %llu\n",
               (unsigned long long)g_listMade, (unsigned long long)g_listBytes, (unsigned long long)g_listFreed, g_lists.size(),
               (unsigned long long)g_listNoRoom, (unsigned long long)g_listBad);
  std::fprintf(stderr,
               "[fzr] (render1-vk87) the kits: files %llu, meshes %llu (baked whole %llu, not baked or in part %llu, no program %llu), lists %llu "
               "(no room %llu), textures bound %llu (failed %llu); files held now %zu\n",
               (unsigned long long)g_st.files, (unsigned long long)g_st.meshes, (unsigned long long)g_st.baked,
               (unsigned long long)g_st.notBaked, (unsigned long long)g_st.noProgram, (unsigned long long)g_st.lists,
               (unsigned long long)g_st.noRoom, (unsigned long long)g_st.tex, (unsigned long long)g_st.texFailed, g_files.size());
  std::fprintf(stderr,
               "[fzr] (render1-vk138) THE GIVEN STORE (no-late-reads.md): held %zu ids (%.1f MB) now, at most %llu ids (%.1f MB); let go at their "
               "deaths %llu (%.1f MB; told and never held %llu); older bytes not taken %llu\n",
               g_given.size(), g_givenBytes / 1e6, (unsigned long long)g_gs.mostIds, g_gs.mostBytes / 1e6, (unsigned long long)g_gs.gone,
               g_gs.goneBytes / 1e6, (unsigned long long)g_gs.goneUnknown, (unsigned long long)g_gs.older);
  const size_t storeBytes = g_givenBytes;
  std::fprintf(stderr,
               "[fzr] (render1-vk133) THE GIVEN TEXELS (no-late-reads.md): held %zu ids (%.1f MB); given %llu (%.1f MB), from the files' copies %llu "
               "(%.1f MB); objects changed %llu (still for a file not decoded %zu); kit textures RE-POINTED %llu (failed %llu; at another size %llu, "
               "format %llu, sampler %llu: drawn with the load's size and sampler page), texels given again: the same bytes %llu, written again in "
               "place %llu, own places made %llu; a copy at their place: bound again %llu (failed %llu); binds with no texels given %llu; left "
               "binds held now %zu\n",
               g_given.size(), storeBytes / 1e6, (unsigned long long)g_gs.texels, g_gs.bytes / 1e6, (unsigned long long)g_gs.fromCopies,
               g_gs.copyBytes / 1e6, (unsigned long long)g_gs.objects, g_objNew.size(), (unsigned long long)g_mv.repointed,
               (unsigned long long)g_mv.repointFailed, (unsigned long long)g_mv.otherSize, (unsigned long long)g_mv.otherFormat,
               (unsigned long long)g_mv.otherSampler, (unsigned long long)g_mv.toldSame, (unsigned long long)g_mv.toldWritten,
               (unsigned long long)g_mv.ownMade, (unsigned long long)g_mv.copyBound, (unsigned long long)g_mv.copyFailed,
               (unsigned long long)g_gs.noTexels, g_left.size());
  std::fprintf(stderr, "[fzr] (render1-vk104, rule 5) the immediate rows' textures by identity: held %zu, bound %llu, (render1-vk114) asked "
               "again %llu, of them another texture (a Live of its own) %llu, FAILED binds %llu\n", g_imm.size(), (unsigned long long)g_immBound,
               (unsigned long long)g_immAsked, (unsigned long long)g_immAgain, (unsigned long long)g_immFailed);
  std::fprintf(stderr, "[fzr] (render1-vk148) PLACES THE RENDERER MADE A COPY AT, BOUND FROM GIVEN TEXELS %llu\n", (unsigned long long)g_copyPlaceGiven);
  std::fprintf(stderr, "[fzr] (render1-vk151) the shown memory moved %llu times: textures on it bound again at their new place (a copy "
               "there or before) %llu, their place moved alone %llu\n", (unsigned long long)g_moves, (unsigned long long)g_movedLives,
               (unsigned long long)g_movedPlaces);
}
}  // namespace aurora::fzr::kit
