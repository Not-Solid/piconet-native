// fzr geom: the game's model geometry from its load to its free (geom.hpp says what and why; native gfx_fzr_geom.c tells it).
//
// The packets (part 9; the bytes in the host's own order, read back with memcpy on the same machine):
//   op 1 LOAD  u64 bias, u32 file[, u32 shared lo, hi]   the model file's header as fn_80078DA8 left it (guest address;
//                                   host = bias + guest: the race's memory the file is in, so nothing depends on the layer
//                                   being decoded); the guest range one block of memory holds in EVERY race's memory (the
//                                   host's presentation memory: the Garage's instance loads the menu's and the Garage's
//                                   machines there and the race shown draws them): a file or mesh there is keyed by its guest
//                                   address alone (key_of), whichever instance loaded, freed or draws it
//   op 2 FREE  the same             fn_800711A8's entry
// The header (0x20 bytes, big-endian): +0 the model count, +4 the models' base, +8 the entries ({model, name}, 8 bytes each;
// model 0: none), +0x10 flags, +0x14 the texture objects. A model (GCMF): +4 attributes (1 16-bit vertices, 4 stitched, 8
// skinned, 0x10 effect vertices), +8 its sphere's centre, +0x14 its radius, +0x1A / +0x1C the opaque / translucent mesh counts,
// +0x20 its header's size (the first mesh is there), +0x40 the layer records. A mesh: +0 render flags, +0x13 which lists it has
// (1, 2: the two lists; 4 / 8: a stitched pair after them, behind a 0x20-byte header with its two sizes at +8), +0x1C the vertex
// descriptor's bits (bit = GXAttr, all direct), +0x28 the two lists' sizes, the lists from +0x60 (fn_800789D8's own walk).
// A model with attributes 8 or 0x10 is drawn by another routine from indexed vertex arrays (fn_800786B0): counted, not converted.
//
// The part: fzr::Part::Geom (9), always on.
#include "geom.hpp"
#include "kit.hpp"
#include "models.hpp"  // (render1-vk171: THE HELD CHECK's notes)
#include "tri_emit.hpp"
#include <cstdlib>
#include <cstring>

#include "fzr.hpp"
#include "../gfx/recording.hpp"
#include "../gx/recomp.hpp"
#include "../internal.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace aurora::fzr {
void part_geom_init() noexcept;
}

namespace aurora::fzr::geom {
void bake_line() noexcept;  // (render1-vk61: the bake's line, below with its state)
namespace {
enum : uint8_t { OP_LOAD = 1, OP_FREE = 2, OP_TEX = 3, OP_TEXELS = 5, OP_GONE = 6 };  // (render1-vk133: 3 a kit object's new words, 5 texels
                                                                                    //  given; render1-vk138: 6 ids whose memory died)
enum : uint8_t { PRIM_QUADS = 0x80, PRIM_TRIANGLES = 0x90, PRIM_STRIP = 0x98, PRIM_FAN = 0xA0 };

uint32_t be32(const uint8_t* p) noexcept { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint16_t be16(const uint8_t* p) noexcept { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
float bef(const uint8_t* p) noexcept {
  const uint32_t w = be32(p);
  float f;
  std::memcpy(&f, &w, 4);
  return f;
}

// The key of a guest address of a race's memory: its host address, or in the block every race's memory shares (the LOAD /
// FREE packets' range) the guest address with the top bit set (no host address has it)
uint32_t g_sharedLo = 0, g_sharedHi = 0;
constexpr uint64_t kShared = uint64_t{1} << 63;
bool shared(uint32_t guest) noexcept { return guest >= g_sharedLo && guest < g_sharedHi; }
uint64_t key_of(uint64_t bias, uint32_t guest) noexcept { return shared(guest) ? kShared | guest : bias + guest; }

const bool g_log = [] {
  const char* l = std::getenv("AURORA_FZR_GEOM_LOG");
  return l != nullptr && l[0] != '\0' && l[0] != '0';
}();

// ---- the pools: first fit over the given-back spans, else the end (which grows) ----
struct Spans {
  uint64_t end = 0;
  std::vector<std::pair<uint64_t, uint64_t>> free;  // (at, size), by address, merged
  uint64_t take(uint64_t n) noexcept {
    for (auto it = free.begin(); it != free.end(); ++it)
      if (it->second >= n) {
        const uint64_t at = it->first;
        if (it->second == n)
          free.erase(it);
        else
          it->first += n, it->second -= n;
        return at;
      }
    const uint64_t at = end;
    end += n;
    return at;
  }
  void give(uint64_t at, uint64_t n) noexcept {
    if (n == 0)
      return;
    auto it = std::lower_bound(free.begin(), free.end(), std::make_pair(at, uint64_t{0}));
    it = free.insert(it, {at, n});
    if (it + 1 != free.end() && it->first + it->second == (it + 1)->first) {
      it->second += (it + 1)->second;
      free.erase(it + 1);
    }
    if (it != free.begin() && (it - 1)->first + (it - 1)->second == it->first) {
      (it - 1)->second += it->second;
      it = free.erase(it) - 1;
    }
    if (it->first + it->second == end) {  // (the last span: the pool's end comes back)
      end = it->first;
      free.erase(it);
    }
  }
};
Spans g_vtxSpans, g_idxSpans;
std::vector<uint8_t> g_vtx;
std::vector<uint32_t> g_idx;
uint64_t g_version = 0;

struct File {
  uint64_t key = 0;  // the header's host address
  uint32_t number = 0, at = 0;
  uint64_t lo = 0, hi = 0;  // the host bytes its models and lists were read from (a later file loaded over them replaces it)
  uint64_t vtxAt = 0, vtxBytes = 0, idxAt = 0, idxCount = 0;
  uint32_t models = 0, notConverted = 0, lists = 0;
  uint32_t stitchedLists = 0, stitchedNoBone = 0;  // (worm-1)
  std::vector<uint32_t> meshes;  // ids
};
std::unordered_map<uint64_t, File> g_files;
std::vector<Mesh> g_meshes;        // by id (gen kept over a free)
std::vector<uint8_t> g_live;       // by id: 1 loaded
std::vector<uint32_t> g_freeIds;
std::unordered_map<uint64_t, uint32_t> g_byKey;  // the mesh header's host address -> id
Stats g_s;
uint32_t g_fileNumber = 0;

// What a vertex of this descriptor holds (GX attribute order, all direct). `nrm16`: a 16-bit model's normal as three s16 (else
// three s8): the list's own bytes say which (parse() must come out even)
uint32_t stride_of(uint32_t attrs, bool wide, bool nrm16, Mesh* m) noexcept {
  uint32_t at = 0;
  for (uint32_t b = 0; b <= 8; ++b)
    at += (attrs >> b) & 1u;  // the position matrix's and the eight texture matrices' indices, a byte each
  if ((attrs >> 9) & 1u) {
    if (m != nullptr)
      m->posAt = static_cast<uint8_t>(at);
    at += wide ? 6 : 12;
  }
  const bool nbt = ((attrs >> 25) & 1u) != 0;
  if (((attrs >> 10) & 1u) != 0 || nbt) {
    if (m != nullptr)
      m->nrmAt = static_cast<uint8_t>(at);
    at += (wide ? (nrm16 ? 6 : 3) : 12) * (nbt ? 3 : 1);
  }
  for (uint32_t b = 11; b <= 12; ++b)
    if ((attrs >> b) & 1u) {
      if (m != nullptr && b == 11)
        m->clrAt = static_cast<uint8_t>(at);
      at += 4;
    }
  for (uint32_t b = 13; b <= 20; ++b)
    if ((attrs >> b) & 1u) {
      if (m != nullptr && m->texAt == 0xFF)
        m->texAt = static_cast<uint8_t>(at);
      at += wide ? 4 : 8;
    }
  return at;
}

// A display list's draws: its vertex bytes strip after strip into `v`, the GX path's triangle indices (prepare_idx_buffer's
// own patterns, 0-based in the list, 32-bit) into `ix`, its draws into `strips`. False: not only whole draws of triangles
// (nothing appended is kept by the caller).
bool parse(const uint8_t* p, uint32_t size, uint32_t stride, std::vector<uint8_t>& v, std::vector<uint32_t>& ix,
           std::vector<uint32_t>& strips, List& out) noexcept {
  uint32_t at = 0, total = 0, draws = 0;
  const size_t ix0 = ix.size();
  while (at < size) {
    const uint8_t cmd = p[at++];
    if (cmd == 0)
      continue;  // (NOP: the padding)
    if (cmd < 0x80 || cmd >= 0xC0 || size - at < 2)
      return false;
    const uint8_t prim = cmd & 0xF8, fmt = cmd & 7;
    if (prim != PRIM_QUADS && prim != PRIM_TRIANGLES && prim != PRIM_STRIP && prim != PRIM_FAN)
      return false;
    const uint32_t n = be16(p + at);
    at += 2;
    if (uint64_t{n} * stride > size - at)
      return false;
    if (draws == 0)
      out.prim = prim, out.fmt = fmt;
    else if (prim != out.prim || fmt != out.fmt)
      out.mixed = 1;
    v.insert(v.end(), p + at, p + at + n * stride);
    at += n * stride;
    const uint32_t s = total;
    // (tri_emit.hpp, THE TRIANGLE EMIT every index source shares: the same patterns)
    tri::emit(prim, s, n, [&](uint32_t i) { ix.push_back(i); });
    strips.push_back(uint32_t{prim} << 16 | n);
    total += n;
    ++draws;
  }
  if (draws == 0 || ix.size() == ix0)
    return false;
  out.vtxCount = total;
  out.indexCount = static_cast<uint32_t>(ix.size() - ix0);
  out.strips = draws;
  return true;
}

// (the log's) the tables now: what is registered, and the pools' and the id table's sizes (they never shrink but at the end)
void tables_line(const char* what) noexcept {
  std::fprintf(stderr, "[fzr] geom tables after %s: %llu files, %llu meshes registered (%zu keys), ids %zu (%zu free), vertex pool %llu bytes in use of %zu, "
               "index pool %llu in use of %zu\n",
               what, static_cast<unsigned long long>(g_s.files), static_cast<unsigned long long>(g_s.meshes), g_byKey.size(),
               g_meshes.size(), g_freeIds.size(), static_cast<unsigned long long>(g_s.vertexBytes), g_vtx.size(),
               static_cast<unsigned long long>(g_s.indices), g_idx.size());
}

void drop(File& f) noexcept {
  kit::file_freed(f.number);  // (render1-vk85: the file's kit, stage 1 rule 4)
  for (const uint32_t id : f.meshes) {
    g_byKey.erase(g_meshes[id].key);
    g_live[id] = 0;
    g_freeIds.push_back(id);
    g_s.lists -= g_meshes[id].lists;
  }
  g_s.meshes -= f.meshes.size();
  g_s.models -= f.models;
  g_s.notConverted -= f.notConverted;
  g_s.stitchedLists -= f.stitchedLists, g_s.stitchedNoBone -= f.stitchedNoBone;
  g_s.vertexBytes -= f.vtxBytes;
  g_s.indices -= f.idxCount;
  g_vtxSpans.give(f.vtxAt, f.vtxBytes);
  g_idxSpans.give(f.idxAt, f.idxCount);
  --g_s.files;
  ++g_version;
}

void free_file(uint64_t bias, uint32_t at) noexcept {
  const auto it = g_files.find(key_of(bias, at));
  if (it == g_files.end()) {
    ++g_s.freesUnknown;
    return;
  }
  if (g_log)
    std::fprintf(stderr, "[fzr] geom free: file %u at %08x: %u models, %zu meshes, %llu vertex bytes, %llu indices\n", it->second.number,
                 at, it->second.models, it->second.meshes.size(), static_cast<unsigned long long>(it->second.vtxBytes),
                 static_cast<unsigned long long>(it->second.idxCount));
  drop(it->second);
  g_files.erase(it);
  ++g_s.frees;
  if (g_log)
    tables_line("the free");
}

// (render1-vk133) THE DECODE READS THE FILE's COPY ONLY (geom.hpp Copy): every read of the walk is cp.at(), a read outside it loses
// the walk (counted), as a read past the file's sizes did
void load_file(uint64_t bias, uint32_t at, const Copy& cp) noexcept {
  const auto t0 = std::chrono::steady_clock::now();
  const uint8_t* h = cp.at(at, 0x20);
  if (h == nullptr)
    return models::held_note(models::Held::Unreadable);
  const uint32_t count = be32(h), entries = be32(h + 8);
  if (count > 0x10000u || cp.at(entries, 8u * count) == nullptr)
    return models::held_note(models::Held::Unreadable);
  File f;
  f.key = key_of(bias, at), f.at = at, f.number = ++g_fileNumber;
  f.lo = UINT64_MAX;
  std::vector<uint8_t> v;
  std::vector<uint32_t> ix, strips;
  std::vector<Mesh> made;
  uint32_t bad = 0;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t modelAt = be32(cp.at(entries + 8 * i, 8));
    if (modelAt == 0)
      continue;
    const uint8_t* model = cp.at(modelAt, 0x24);
    if (model == nullptr) {
      ++bad;
      continue;
    }
    const uint32_t attrs = be32(model + 4);
    const uint32_t meshes = uint32_t{be16(model + 0x1A)} + be16(model + 0x1C), head = be32(model + 0x20);
    ++f.models;
    if ((attrs & 0x18u) != 0) {
      ++f.notConverted;
      continue;
    }
    if (head < 0x40 || head > 0x100000u) {
      ++bad;
      continue;
    }
    f.lo = std::min<uint64_t>(f.lo, key_of(bias, modelAt));
    const bool wide = (attrs & 1u) != 0;
    uint32_t meshAt = modelAt + head;
    // (worm-1) the matrix slots as the game's uploads leave them, mesh by mesh (sticky_bones): the model's table first
    uint8_t held[8];
    std::memset(held, 0xFF, 8);
    if (const uint8_t* mb = cp.at(modelAt + 0x28, 8); mb != nullptr && (attrs & 4u) != 0)
      sticky_bones(held, mb);
    const uint32_t boneCount = (attrs & 4u) != 0 && model[0x1E] != 0 ? model[0x1E] : 0;
    for (uint32_t k = 0; k < meshes; ++k) {
      const uint8_t* mh = cp.at(meshAt, 0x60);
      if (mh == nullptr) {
        ++bad;
        break;
      }
      Mesh m;
      m.model = static_cast<uint16_t>(i), m.index = static_cast<uint16_t>(k);
      m.modelAt = modelAt, m.meshAt = meshAt, m.layersAt = modelAt + 0x40, m.key = key_of(bias, meshAt);
      m.modelAttrs = attrs, m.vtxAttrs = be32(mh + 0x1C), m.renderFlags = be32(mh);
      m.wide = wide, m.translucent = k >= be16(model + 0x1A);
      for (int c = 0; c < 3; ++c)
        m.centre[c] = bef(model + 8 + 4 * c);
      m.radius = bef(model + 0x14);
      if (const uint8_t* mb = cp.at(modelAt + 0x28, 8))
        std::memcpy(m.bones[0], mb, 8);
      std::memset(m.bones[2], 0xFF, 8);
      sticky_bones(held, mh + 0x20);  // (worm-1: fn_800789D8's fn_80078BC4, at the mesh's start: what its two lists draw with)
      std::memcpy(m.bones[1], held, 8);
      const uint8_t which = mh[0x13];
      // the lists, by the game's own walk: (address, size, which)
      struct Src {
        uint32_t at, size;
        uint8_t which;
      } src[4];
      uint32_t n = 0, p = meshAt + 0x60;
      bool ok = true;
      for (uint32_t d = 0; d < 2; ++d)
        if ((which >> d) & 1u) {
          const uint32_t size = be32(mh + 0x28 + 4 * d);
          src[n++] = {p, size, static_cast<uint8_t>(d)};
          p += size;
        }
      if ((which & 12u) != 0) {
        const uint8_t* x = cp.at(p, 0x20);
        if (x == nullptr) {
          ++bad;
          break;
        }
        const uint32_t s0 = be32(x + 8), s1 = be32(x + 12);
        sticky_bones(held, x);  // (worm-1: the pair's fn_80078BC4 before its lists; the next mesh starts from it)
        std::memcpy(m.bones[2], held, 8);
        p += 0x20;
        src[n++] = {p, s0, 2};
        p += s0;
        src[n++] = {p, s1, 3};
        p += s1;
      }
      for (uint32_t d = 0; d < n; ++d)
        ok = ok && src[d].size <= 0x1000000u;
      if (!ok || p < meshAt) {
        ++bad;
        break;  // (the walk is lost: the model's later meshes are not known)
      }
      // the vertex size: the descriptor's; a 16-bit model's normal by what the lists hold (both sizes tried, the first that
      // parses every list)
      for (int tryN = 0; tryN < (wide ? 2 : 1); ++tryN) {
        Mesh t = m;
        const uint32_t stride = stride_of(m.vtxAttrs, wide, tryN == 0, &t);
        const size_t v0 = v.size(), i0 = ix.size(), s0 = strips.size();
        bool good = stride != 0 && stride < 256;
        for (uint32_t d = 0; good && d < n; ++d) {
          if (src[d].size == 0)
            continue;
          while ((v.size() & 3u) != 0)
            v.push_back(0);
          List& l = t.list[t.lists];
          l = {};
          l.which = src[d].which;
          l.vtxAt = static_cast<uint32_t>(v.size()), l.firstIndex = static_cast<uint32_t>(ix.size());
          const uint8_t* list = cp.at(src[d].at, src[d].size);
          good = list != nullptr && parse(list, src[d].size, stride, v, ix, strips, l);
          if (good)
            ++t.lists;
        }
        if (good && t.lists != 0) {
          t.stride = static_cast<uint8_t>(stride);
          if (boneCount != 0 && (t.vtxAttrs & 1u) != 0)  // (worm-1) a stitched mesh's lists: the slots their vertices name (PNMTXIDX
            for (uint32_t d = 0; d < t.lists; ++d) {     // is the vertex's first byte), each checked for a bone of the model
              List& l = t.list[d];
              for (uint32_t i = 0; i < l.vtxCount; ++i)
                l.slots |= static_cast<uint16_t>(1u << std::min<uint32_t>(v[l.vtxAt + size_t{i} * stride] / 3u, 15u));
              const uint8_t* b = t.bones[l.which >= 2 ? 2 : 1];
              bool ok = (l.slots & 0xFC00u) == 0;  // (slots 10..: no position matrix the game loads)
              for (uint32_t sl = 1; sl <= 8; ++sl)
                if ((l.slots >> sl) & 1u)
                  ok = ok && b[sl - 1] != 0xFF && b[sl - 1] < boneCount;
              ++f.stitchedLists, f.stitchedNoBone += ok ? 0u : 1u;
            }
          made.push_back(t);
          break;
        }
        v.resize(v0), ix.resize(i0), strips.resize(s0);
        if (tryN + 1 == (wide ? 2 : 1))
          ++bad;
      }
      f.hi = std::max<uint64_t>(f.hi, key_of(bias, p));
      meshAt = p;
    }
  }
  while ((v.size() & 3u) != 0)
    v.push_back(0);
  g_s.parseMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  // a file loaded where an earlier one was (the game gave a whole heap back without freeing each file): the earlier one goes
  for (auto it = g_files.begin(); it != g_files.end();) {
    const File& o = it->second;
    if (o.key == f.key || (f.lo < o.hi && o.lo < f.hi)) {
      if (g_log)
        std::fprintf(stderr, "[fzr] geom load: file %u at %08x replaced (never freed by the game)\n", o.number, o.at);
      drop(it->second);
      it = g_files.erase(it);
      ++g_s.replaced;
    } else {
      ++it;
    }
  }
  // into the pools
  f.vtxBytes = v.size(), f.idxCount = ix.size();
  f.vtxAt = g_vtxSpans.take(f.vtxBytes), f.idxAt = g_idxSpans.take(f.idxCount);
  if (g_vtx.size() < g_vtxSpans.end)
    g_vtx.resize(g_vtxSpans.end);
  if (g_idx.size() < g_idxSpans.end)
    g_idx.resize(g_idxSpans.end);
  if (!v.empty())
    std::memcpy(g_vtx.data() + f.vtxAt, v.data(), v.size());
  if (!ix.empty())
    std::memcpy(g_idx.data() + f.idxAt, ix.data(), ix.size() * 4);
  for (Mesh& m : made) {
    uint32_t id;
    if (!g_freeIds.empty()) {
      id = g_freeIds.back();
      g_freeIds.pop_back();
    } else {
      id = static_cast<uint32_t>(g_meshes.size());
      g_meshes.emplace_back();
      g_live.push_back(0);
    }
    m.id = id, m.gen = g_meshes[id].gen + 1, m.file = f.number;
    for (uint32_t d = 0; d < m.lists; ++d) {
      m.list[d].vtxAt += static_cast<uint32_t>(f.vtxAt);
      m.list[d].firstIndex += static_cast<uint32_t>(f.idxAt);
    }
    g_meshes[id] = m;
    g_live[id] = 1;
    g_byKey[m.key] = id;
    f.meshes.push_back(id);
    f.lists += m.lists;
  }
  const auto tk = std::chrono::steady_clock::now();
  kit::file_loaded(f.number, bias, f.meshes, cp);  // (render1-vk85: the file's kit, stage 1 rule 4: made here, in stream order)
  g_s.kitMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tk).count();
  g_s.files += 1, g_s.models += f.models, g_s.meshes += f.meshes.size(), g_s.lists += f.lists;
  g_s.notConverted += f.notConverted, g_s.badLists += bad;
  g_s.stitchedLists += f.stitchedLists, g_s.stitchedNoBone += f.stitchedNoBone;
  for (uint32_t i = 0; i < f.stitchedNoBone; ++i)
    models::held_note(models::Held::StitchedNoBone);  // (worm-1: a stitched list the renderer cannot draw as the game: THE HELD CHECK)
  g_s.vertexBytes += f.vtxBytes, g_s.indices += f.idxCount;
  ++g_s.loads, ++g_version;
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  g_s.loadMs += ms;
  g_s.maxLoadMs = std::max(g_s.maxLoadMs, ms);
  if (g_log)
    std::fprintf(stderr,
                 "[fzr] geom load: file %u at %08x: %u models (%u with indexed vertices, not converted), %zu meshes, %u lists, %llu vertex "
                 "bytes, %llu indices, %u not parsed, %.3f ms\n",
                 f.number, at, f.models, f.notConverted, f.meshes.size(), f.lists, static_cast<unsigned long long>(f.vtxBytes),
                 static_cast<unsigned long long>(f.idxCount), bad, ms);
  g_files.emplace(f.key, std::move(f));
  if (g_log)
    tables_line("the load");
}

void packet(uint8_t op, const uint8_t* data, uint32_t size) noexcept {
  if ((op == OP_LOAD || op == OP_FREE) && size >= 12) {
    uint64_t bias;
    uint32_t at;
    std::memcpy(&bias, data, 8), std::memcpy(&at, data + 8, 4);
    if (size >= 20)
      std::memcpy(&g_sharedLo, data + 12, 4), std::memcpy(&g_sharedHi, data + 16, 4);
    if (op == OP_LOAD) {
      Copy cp;
      if (size > 20 && cp.open(data + 20, size - 20))
        load_file(bias, at, cp);
      else
        ++g_s.noCopy, models::held_note(models::Held::NoCopy);  // (no copy: never decoded from the file's memory)
    } else {
      free_file(bias, at);
    }
  } else if (op == OP_TEX) {
    kit::object_changed(data, size);
  } else if (op == OP_TEXELS) {
    kit::texels_given(data, size);
  } else if (op == OP_GONE) {
    kit::given_gone(data, size);
  }
}
void line(double frames) {
  (void)frames;
  const Stats s = g_s;
  std::fprintf(stderr,
               "[fzr] geom: loaded now: %llu files, %llu models (%llu with indexed vertices, not converted), %llu meshes, %llu lists, %llu "
               "vertex bytes, %llu indices (pools %zu bytes, %zu indices); since the start: %llu loads, %llu frees (%llu of a file not "
               "known), %llu replaced, %llu lists not parsed; the stream thread's load time %.2f ms in all, the longest load %.3f ms; "
               "(render1-vk133) loads with no copy %llu, reads outside a copy %llu; (worm-1) stitched lists %llu, of them naming a matrix slot "
               "that holds no bone of their model %llu\n",
               static_cast<unsigned long long>(s.files), static_cast<unsigned long long>(s.models),
               static_cast<unsigned long long>(s.notConverted), static_cast<unsigned long long>(s.meshes),
               static_cast<unsigned long long>(s.lists), static_cast<unsigned long long>(s.vertexBytes),
               static_cast<unsigned long long>(s.indices), g_vtx.size(), g_idx.size(), static_cast<unsigned long long>(s.loads),
               static_cast<unsigned long long>(s.frees), static_cast<unsigned long long>(s.freesUnknown),
               static_cast<unsigned long long>(s.replaced),
               static_cast<unsigned long long>(s.badLists), s.loadMs, s.maxLoadMs, static_cast<unsigned long long>(s.noCopy),
               static_cast<unsigned long long>(s.outside), static_cast<unsigned long long>(s.stitchedLists),
               static_cast<unsigned long long>(s.stitchedNoBone));
  bake_line();
}
// ---- THE BAKED VERTICES (geom.hpp says what and why) ----
// One step of a vertex's bake: `kind` 0 a float's 4 bytes turned, 1 a 16-bit integer's 2 turned, 2 a byte copied; `n` components
// from `src` to `dst` (bytes in the vertex)
struct Step {
  uint8_t kind = 0, n = 0, src = 0, dst = 0;
};
struct Recipe {
  std::vector<Step> steps;
  uint16_t out = 0;
};
std::mutex g_layoutLock;
std::vector<VertexLayout> g_layoutList;            // (ids 1..: [id - 1]; reserved, never moved: read on any thread by id)
std::atomic<uint32_t> g_layoutCount{0};            // (the ids given: g_layoutList's size, published after each push)
std::vector<Recipe> g_recipes;                     // (by id - 1: the stream thread's)
std::unordered_map<std::string, uint16_t> g_layoutIds;  // (the layout's attrs + stride, as bytes)
constexpr size_t kMaxLayouts = 4096;
struct BakeStats {
  uint64_t lists = 0, vertices = 0, rawBytes = 0, bakedBytes = 0, refused = 0;
} g_bk;
uint32_t be_at(const uint8_t* p, uint32_t cs) noexcept { return cs == 1 ? p[0] : cs == 2 ? be16(p) : be32(p); }
// a non-colour attribute's place: `loc`, `comps` components of the attribute's type at `src`; false: not a GX list's
bool place(VertexLayout& L, Recipe& R, uint32_t loc, uint32_t comps, uint8_t ct, uint32_t src, uint32_t stride) noexcept {
  const uint32_t cs = ct >= 4 ? 4u : ct >= 2 ? 2u : 1u;
  if (ct > 4 || comps == 0 || comps > 3 || src + comps * cs > stride)
    return false;
  const bool sgn = ct == 1 || ct == 3;
  Step s{0, static_cast<uint8_t>(comps), static_cast<uint8_t>(src), static_cast<uint8_t>(R.out)};
  uint32_t bytes = 0;
  VFmt f = VFmt::None;
  if (ct == 4) {
    s.kind = 0;
    f = comps == 1 ? VFmt::F32x1 : comps == 2 ? VFmt::F32x2 : VFmt::F32x3;
    bytes = 4 * comps;
  } else if (cs == 2) {
    s.kind = 1;
    f = comps <= 2 ? (sgn ? VFmt::S16x2 : VFmt::U16x2) : (sgn ? VFmt::S16x4 : VFmt::U16x4);
    bytes = comps <= 2 ? 4 : 8;
  } else {
    s.kind = 2;
    f = sgn ? VFmt::S8x4 : VFmt::U8x4;
    bytes = 4;
  }
  L.at[loc] = {f, static_cast<uint8_t>(R.out)};
  R.steps.push_back(s);
  R.out = static_cast<uint16_t>(R.out + bytes);
  return R.out <= 255;
}
}  // namespace
void stop_line() { line(0); }  // (render1-vk133, geom.hpp)

uint16_t bake_layout(const AttrForm* a, uint32_t stride) noexcept {
  std::string key(reinterpret_cast<const char*>(a), sizeof(AttrForm) * 21);
  key.append(reinterpret_cast<const char*>(&stride), 4);
  std::lock_guard lock{g_layoutLock};
  if (const auto it = g_layoutIds.find(key); it != g_layoutIds.end())
    return it->second;
  VertexLayout L;
  Recipe R;
  bool ok = stride != 0 && stride < 256 && g_layoutList.size() < kMaxLayouts;
  for (uint32_t i = 0; ok && i <= 20; ++i)
    ok = a[i].attrType == 0 || a[i].attrType == 1;  // (direct only: an indexed attribute's values are in its array)
  // GX attribute order: the matrix indices (12 bytes), position, normal (and NBT), the colours, the coordinates
  bool idx = false;
  for (uint32_t i = 0; i <= 8; ++i)
    idx = idx || a[i].attrType != 0;
  if (ok && idx) {
    for (uint32_t i = 0; ok && i <= 8; ++i)
      if (a[i].attrType != 0) {
        ok = a[i].offset < stride;
        R.steps.push_back({2, 1, a[i].offset, static_cast<uint8_t>(R.out + i)});
      }
    L.at[14] = {VFmt::U32x3, static_cast<uint8_t>(R.out)};
    R.out = static_cast<uint16_t>(R.out + 12);
  }
  if (ok && a[9].attrType != 0)
    ok = place(L, R, 0, a[9].cnt, a[9].compType, a[9].offset, stride);
  if (ok && a[10].attrType != 0) {
    const uint32_t cs = a[10].compType >= 4 ? 4u : a[10].compType >= 2 ? 2u : 1u;
    ok = a[10].cnt == 3 || a[10].cnt == 9;
    for (uint32_t k = 0; ok && k < a[10].cnt / 3u; ++k)  // (the normal; with NBT the binormal and the tangent after it)
      ok = place(L, R, 1 + k, 3, a[10].compType, a[10].offset + k * 3u * cs, stride);
  }
  for (uint32_t c = 0; ok && c < 2; ++c) {
    const AttrForm& x = a[11 + c];
    if (x.attrType == 0)
      continue;
    static constexpr uint8_t kBytes[6] = {2, 3, 4, 2, 3, 4};  // (RGB565, RGB8, RGBX8, RGBA4, RGBA6, RGBA8)
    ok = x.compType <= 5 && x.offset + kBytes[x.compType] <= stride;
    if (!ok)
      break;
    R.steps.push_back({2, kBytes[x.compType], x.offset, static_cast<uint8_t>(R.out)});
    L.at[4 + c] = {VFmt::U32x1, static_cast<uint8_t>(R.out)};
    R.out = static_cast<uint16_t>(R.out + 4);
  }
  for (uint32_t t = 0; ok && t < 8; ++t)
    if (a[13 + t].attrType != 0)
      ok = place(L, R, 6 + t, a[13 + t].cnt, a[13 + t].compType, a[13 + t].offset, stride);
  ok = ok && R.out != 0 && R.out <= 252;
  uint16_t id = 0;
  if (ok) {
    L.stride = R.out;
    for (uint32_t loc = 0; loc < kVertexInputs; ++loc)  // (a location the mesh lacks: its vertex's first word, of the input's type)
      if (L.at[loc].f == VFmt::None)
        L.at[loc] = {loc == 4 || loc == 5 || loc == 14 ? VFmt::U32x1 : VFmt::F32x1, 0};
    if (g_layoutList.capacity() < kMaxLayouts)
      g_layoutList.reserve(kMaxLayouts);
    g_layoutList.push_back(L);
    g_recipes.push_back(std::move(R));
    id = static_cast<uint16_t>(g_layoutList.size());
    g_layoutCount.store(id, std::memory_order_release);
  } else {
    ++g_bk.refused;  // (a vertex format the bake does not take: its lists are not drawn, models.cpp counts them)
  }
  g_layoutIds.emplace(std::move(key), id);
  return id;
}

void bake(const uint8_t* src, uint32_t n, uint32_t stride, const AttrForm* attrs, uint16_t id, std::vector<uint8_t>& out) noexcept {
  if (id == 0 || id > g_recipes.size())
    return;
  const Recipe& R = g_recipes[id - 1];
  const size_t at0 = out.size();
  out.resize(at0 + size_t{n} * R.out, 0);
  for (uint32_t v = 0; v < n; ++v) {
    const uint8_t* s = src + size_t{v} * stride;
    uint8_t* d = out.data() + at0 + size_t{v} * R.out;
    for (const Step& st : R.steps)
      for (uint32_t k = 0; k < st.n; ++k) {
        switch (st.kind) {
        case 0: {  // (a float: its word turned)
          const uint32_t w = be32(s + st.src + 4 * k);
          std::memcpy(d + st.dst + 4 * k, &w, 4);
          break;
        }
        case 1: {
          const uint16_t h = be16(s + st.src + 2 * k);
          std::memcpy(d + st.dst + 2 * k, &h, 2);
          break;
        }
        default:
          d[st.dst + k] = s[st.src + k];
          break;
        }
      }
  }
  ++g_bk.lists, g_bk.vertices += n, g_bk.rawBytes += uint64_t{n} * stride, g_bk.bakedBytes += uint64_t{n} * R.out;
}

const VertexLayout* layout(uint16_t id) noexcept {
  return id != 0 && id <= g_layoutCount.load(std::memory_order_acquire) ? &g_layoutList[id - 1] : nullptr;
}
void descriptor(uint16_t id, uint32_t out[kDescriptorWords]) noexcept {
  std::memset(out, 0, kDescriptorWords * sizeof(uint32_t));
  const VertexLayout* L = layout(id);
  if (L == nullptr)
    return;
  out[0] = L->stride;
  for (uint32_t loc = 0; loc < kVertexInputs; ++loc) {
    const uint32_t e = uint32_t{static_cast<uint8_t>(L->at[loc].f)} << 8 | L->at[loc].off;
    out[(loc + 1) / 2] |= e << (16 * ((loc + 1) & 1u));
  }
}
void bake_line() noexcept {
  std::fprintf(stderr,
               "[fzr] geom bake (render1-vk61): %u vertex layouts (%llu refused), %llu lists baked, %llu vertices, %llu GX bytes -> %llu baked "
               "bytes\n",
               g_layoutCount.load(), static_cast<unsigned long long>(g_bk.refused), static_cast<unsigned long long>(g_bk.lists),
               static_cast<unsigned long long>(g_bk.vertices), static_cast<unsigned long long>(g_bk.rawBytes),
               static_cast<unsigned long long>(g_bk.bakedBytes));
}

bool on() noexcept { return true; }
// ---- (render1-vk133) THE COPY (geom.hpp) ----
constexpr uint32_t kCopyMagic = 0x4E564947u;
bool Copy::open(const uint8_t* data, uint32_t n) noexcept {
  uint32_t h[4];
  if (n < 16)
    return false;
  std::memcpy(h, data, 16);
  if (h[0] != kCopyMagic || h[3] != n || uint64_t{16} + 12ull * h[1] + uint64_t{sizeof(Tex)} * h[2] > n)
    return false;
  p = data, ranges = h[1], textures = h[2], size = n;
  return true;
}
const uint8_t* Copy::at(uint32_t guest, uint32_t n) const noexcept {
  uint32_t lo = 0, hi = ranges;
  while (lo < hi) {  // (the last range starting at or below `guest`)
    const uint32_t mid = (lo + hi) / 2;
    uint32_t g;
    std::memcpy(&g, p + 16 + 12u * mid, 4);
    if (g <= guest)
      lo = mid + 1;
    else
      hi = mid;
  }
  if (lo != 0) {
    uint32_t r[3];
    std::memcpy(r, p + 16 + 12u * (lo - 1), 12);
    if (guest - r[0] <= r[1] && n <= r[1] - (guest - r[0]) && uint64_t{r[2]} + r[1] <= size)
      return p + r[2] + (guest - r[0]);
  }
  ++g_s.outside;
  return nullptr;
}
const Copy::Tex* Copy::tex_at(uint32_t i) const noexcept {
  return i < textures ? reinterpret_cast<const Tex*>(p + 16 + 12u * ranges + sizeof(Tex) * i) : nullptr;
}
const Copy::Tex* Copy::tex(uint32_t obj) const noexcept {
  for (uint32_t i = 0; i < textures; ++i)
    if (const Tex* t = tex_at(i); t->obj == obj)
      return t;
  return nullptr;
}
const uint8_t* Copy::texels(const Tex& t) const noexcept {
  return t.at != UINT32_MAX && uint64_t{t.at} + t.bytes <= size ? p + t.at : nullptr;
}
uint64_t key_of_obj(uint64_t bias, uint32_t guest) noexcept { return key_of(bias, guest); }
const Mesh* find_host(const void* meshHeader) noexcept {
  const auto it = g_byKey.find(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(meshHeader)));
  return it != g_byKey.end() ? &g_meshes[it->second] : nullptr;
}
const Mesh* find(uint32_t model, uint32_t mesh) noexcept {
  (void)model;
  if (g_byKey.empty() || mesh == 0)
    return nullptr;
  if (shared(mesh)) {
    const auto it = g_byKey.find(kShared | mesh);
    const Mesh* m = it != g_byKey.end() ? &g_meshes[it->second] : nullptr;
    return m != nullptr && (model == 0 || m->modelAt == model) ? m : nullptr;
  }
  const void* data = nullptr;
  uint32_t avail = 0;
  if (!gx::recomp::resolve_guest_address(mesh, 0x60, &data, &avail) ||
      data == nullptr)
    return nullptr;
  const Mesh* m = find_host(data);
  return m != nullptr && (model == 0 || m->modelAt == model) ? m : nullptr;
}
const Mesh* by_id(uint32_t id) noexcept { return id < g_meshes.size() && g_live[id] != 0 ? &g_meshes[id] : nullptr; }
uint32_t id_limit() noexcept { return static_cast<uint32_t>(g_meshes.size()); }
Pools pools() noexcept { return {g_vtx.data(), g_vtx.size(), g_idx.data(), g_idx.size(), g_version}; }
Stats stats() noexcept { return g_s; }

}  // namespace aurora::fzr::geom

namespace aurora::fzr {
void part_geom_init() noexcept {
  Hooks h;
  h.packet = geom::packet;
  h.line = geom::line;
  set_hooks(Part::Geom, h);
}
}  // namespace aurora::fzr
