// fzr: the parts' common ground (fzr.hpp): switches, packets, GX draws taken over, retained GPU memory
#include "fzr.hpp"
#include <cstdlib>
#include <cstring>
#include <mutex>
#include "rec.hpp"
#include "stream.hpp"  // (render1-vk27: the layer the stream draws now)
#include "batch.hpp"
#include "disc_walk.hpp"  // (render1-a3k: the walk from the disc fed at a frame's end)
#include "imm_forms.hpp"
#include "material.hpp"  // (render1-a3s14: the told sets' take at a frame's end)
#include "order.hpp"  // sload2 (batch 9): the order rule at the dispatch

#include "../gfx/frame.hpp"
#include "../vk/gx_buffers.hpp"  // (render1-vk171: the retained regions grown)
#include "../gfx/hash.hpp"
#include "../gfx/recording.hpp"
#include "../gfx/resource_cache.hpp"
#include "../gx/gx.hpp"
#include "../gx/gbuffer.hpp"
#include "../gx/redraw.hpp"
#include "../gfx/stagelog.hpp"
#include "../gx/shader_info.hpp"
#include "../gx/texture.hpp"
#include "../gfx/texture.hpp"
#include "../thread.hpp"
#include "dolphin/gx/GXAurora.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <vector>

namespace aurora::fzr {
namespace {
std::array<Hooks, kParts> g_hooks{};
uint64_t g_frame = 0, g_frameBytes = 0;
const uint64_t g_budget = [] {
  const char* v = std::getenv("AURORA_RETAIN_BUDGET");
  const uint64_t b = v != nullptr ? std::strtoull(v, nullptr, 0) : uint64_t{1} << 20;
  return b != 0 ? b : ~uint64_t{0};
}();

// A region's free ranges (offset -> size, past the frames' own part), first fit, joined when given back
struct Region {
  std::map<uint32_t, uint32_t> free;
  uint64_t used = 0, size = 0;
  void init(uint32_t base, uint64_t bytes) {
    free.clear();
    if (bytes != 0)
      free.emplace(base, static_cast<uint32_t>(bytes));
    size = bytes;
  }
  // (render1-vk96) `align`: the place a multiple of it (a mesh's vertices at a whole vertex of the buffer: a draw names them by its
  // vertex offset); the bytes before it stay free
  bool take(uint32_t bytes, uint32_t& at, uint32_t align = 4) {
    for (auto it = free.begin(); it != free.end(); ++it) {
      const uint32_t start = it->first, room = it->second;
      const uint32_t pad = (align - start % align) % align;
      if (room < pad || room - pad < bytes)
        continue;
      at = start + pad;
      const uint32_t left = room - pad - bytes;
      free.erase(it);
      if (pad != 0)
        free.emplace(start, pad);
      if (left != 0)
        free.emplace(at + bytes, left);
      used += bytes;
      return true;
    }
    return false;
  }
  // (render1-vk171) THE REGION GROWS (course-missing-with-picture.md): `bytes` more past its end, free (joined to a free range there)
  void extend(uint32_t base, uint64_t bytes) {
    const uint64_t was = used;
    give(static_cast<uint32_t>(base + size), static_cast<uint32_t>(bytes));
    used = was, size += bytes;
  }
  void give(uint32_t at, uint32_t bytes) {
    if (bytes == 0)
      return;
    used -= bytes;
    auto next = free.lower_bound(at);
    if (next != free.begin()) {
      auto prev = std::prev(next);
      if (prev->first + prev->second == at) {
        at = prev->first, bytes += prev->second;
        free.erase(prev);
      }
    }
    if (next != free.end() && at + bytes == next->first) {
      bytes += next->second;
      free.erase(next);
    }
    free.emplace(at, bytes);
  }
} g_vtx, g_idx;
bool g_regions = false;
struct Stale {
  uint64_t frame;  // (render1-a3r9: the gfx frame recorded when retired, gfx::frame_recording_id)
  Mesh mesh;
};
std::vector<Stale> g_stale;
uint64_t g_made = 0, g_madeBytes = 0, g_full = 0;
// (render1-vk171) the regions' sizes now (the stream thread's; the render worker's mesh_upload grows the GPU buffers to them first)
std::atomic<uint64_t> g_want[2]{};
uint64_t g_grown = 0;

void regions() {
  if (g_regions)
    return;
  g_regions = true;
  g_vtx.init(static_cast<uint32_t>(gfx::VertexBufferSize), gfx::retained_bytes(false));
  g_idx.init(static_cast<uint32_t>(gfx::IndexBufferSize), gfx::retained_bytes(true));
  g_want[0].store(gfx::VertexBufferSize + g_vtx.size), g_want[1].store(gfx::IndexBufferSize + g_idx.size);
}
// (render1-vk171, course-missing-with-picture.md) A PLACE IS ALWAYS FOUND: the region full, it doubles (or more, for one big list),
// and the GPU buffers follow at this frame's upload (mesh_upload: vk::gxbuf::reserve), before any draw reads the new places. Before,
// the regions had one fixed size, from a measured two-race peak: with the lobby's picture running (three races' meshes at once) a
// course change's coming course found no room for ~300 of its lists, and their rows were never drawn (the road, the sky)
bool take_grown(Region& r, bool indices, uint32_t bytes, uint32_t& at, uint32_t align) {
  if (r.take(bytes, at, align))
    return true;
  const uint64_t base = indices ? gfx::IndexBufferSize : gfx::VertexBufferSize;
  uint64_t more = std::max<uint64_t>(r.size, 1u << 20);
  while (more < uint64_t{bytes} + align)
    more *= 2;
  if (base + r.size + more > 0xFFFFFFFFull)
    return false;   // (past what a place's u32 names: counted as full)
  r.extend(static_cast<uint32_t>(base), more);
  g_want[indices ? 1 : 0].store(base + r.size);
  ++g_grown;
  return r.take(bytes, at, align);
}

}  // namespace

// The parts' set-ups (fzr.hpp "Parts' files"): aurora_gx is a static library, so a part file that only had a static
// initializer would be left out by the linker; each part's file defines `void part_NAME_init() noexcept` (it calls
// set_hooks, and nothing else of this file: never parts() or on()) and adds its two lines below when it lands. Called once,
// before any hook is read.
void part_copies_init() noexcept;    // part_copies.cpp
void part_geom_init() noexcept;      // geom.cpp
void part_models_init() noexcept;    // part_models.cpp
static void init_parts() noexcept {
  // (a part's line: `extern void part_NAME_init() noexcept;` above this function and `part_NAME_init();` here)
  part_copies_init();
  part_geom_init();  // (geom.cpp: geometry at load, AURORA_FZR_GEOM)
  part_models_init();  // (part_models.cpp, render1-vk82: the game's models, Part::Meshes)
}
static void ensure_parts() noexcept {
  static const bool once = (init_parts(), true);
  (void)once;
}

const char* name(Part part) noexcept {
  switch (part) {
  case Part::Hud: return "hud";
  case Part::Copies: return "copies";
  case Part::Geom: return "geom";
  case Part::Meshes: return "meshes";
  }
  return "?";
}

uint32_t parts() noexcept {
  static const uint32_t mask = [] {
    ensure_parts();
    return kDefaultParts;  // (geom's load and free packets go through the packet path, whose only gate is this mask)
  }();
  return mask;
}

void set_hooks(Part part, const Hooks& hooks) noexcept { g_hooks[static_cast<uint32_t>(part)] = hooks; }


void packet(uint8_t part, uint8_t op, const uint8_t* data, uint32_t size) noexcept {
  if (part >= kParts || ((parts() >> part) & 1u) == 0 || g_hooks[part].packet == nullptr)
    return;  // (a part off: its packets are read past; the host sends none then)
  g_hooks[part].packet(op, data, size);
}

void frame_end() noexcept {
  ensure_parts();
  for (const auto& h : g_hooks)
    if (h.frameEnd != nullptr)
      h.frameEnd();
  imm_forms::ahead_pump_frame_end();  // (render1-a3r9, item 2b: the told makes queued ~1 ms a frame, never all in one)
  disc_walk::feed();  // (render1-a3k: started at the first frame, its keys learnt at the first frame's end after it is read)
  ++g_frame;
  g_frameBytes = 0;
  std::size_t kept = 0;
  // (render1-a3r9) A RETIRED PLACE IS GIVEN BACK ONCE THE FRAME AFTER ITS LAST READER HAS ENDED ON THE WORKER (gfx::frame_done_id):
  // that frame's submit and its pictures between are done, and the place's next write is a queue write after them. Before, STALE
  // (16) stream frames held up to 7.6 MB at a race's cut; this is the worker's own count (~2 frames: the two frame slots)
  const uint64_t done = gfx::frame_done_id();
  for (const Stale& s : g_stale) {
    if (s.frame < done) {
      g_vtx.give(s.mesh.vtxAt, s.mesh.vtxBytes);
      g_idx.give(s.mesh.idxAt, s.mesh.idxBytes);
    } else {
      g_stale[kept++] = s;
    }
  }
  g_stale.resize(kept);
}

// THE DRAW'S HOST GROUPS (engine11): the layer's members from THE LAYER THE STREAM DRAWS NOW (render1-vk102, stage 2: the newest
// draw state went with the IMM packet; the mark, the ident and the scope ride in each row)
const rec::Host& draw_host(std::source_location at) noexcept {
  (void)at;
  thread_local rec::Host out;
  rec::host_from_words(0, 0, 0, 0, true, stream::layer_now(), stream::layer_flags(), out);
  return out;
}
uint32_t draw_layer(std::source_location at) noexcept {
  (void)at;
  return stream::layer_now();  // (render1-vk27: the stream's own layer, no state read)
}

void lines(double frames) {
  imm_forms::line(frames);  // (render1-vk102: the immediate forms told ahead from the seed)
  for (uint32_t p = 0; p < kParts; ++p)
    if (((parts() >> p) & 1u) != 0 && g_hooks[p].line != nullptr)
      g_hooks[p].line(frames);
}

uint64_t stream_frame() noexcept { return g_frame; }

bool budget(uint64_t bytes) noexcept { return g_frameBytes + bytes <= g_budget || g_frameBytes == 0; }

namespace {
std::shared_ptr<MeshWrites> g_writes;
// (render1-vk167, what-made-it-run.md 15) THE WRITES' BUFFERS KEPT: a frame's gathered meshes go back here once the render worker has
// written them (mesh_upload), their room kept: a race's files decoded in one frame grew a new buffer of 10-30 MB by doubling, every
// byte copied again at each growth and every page new (the "mesh uploads" part of a course change's decode: 40-50% of it)
std::mutex g_spareLock;
std::vector<std::shared_ptr<MeshWrites>> g_spare;
void gather(bool indices, uint32_t at, const uint8_t* data, uint32_t bytes, uint32_t padded) {
  if (!g_writes) {
    std::lock_guard lk(g_spareLock);
    if (!g_spare.empty())
      g_writes = std::move(g_spare.back()), g_spare.pop_back();
    else
      g_writes = std::make_shared<MeshWrites>();
  }
  auto& b = g_writes->bytes[indices ? 1 : 0];
  auto& runs = g_writes->runs[indices ? 1 : 0];
  const uint32_t off = static_cast<uint32_t>(b.size());
  b.insert(b.end(), data, data + bytes);
  b.resize(b.size() + (padded - bytes), 0);
  if (!runs.empty() && runs.back().at + runs.back().bytes == at)
    runs.back().bytes += padded;  // (the neighbouring place: one write)
  else
    runs.push_back({at, off, padded});
}
}  // namespace
std::shared_ptr<MeshWrites> mesh_take_writes() noexcept { return std::exchange(g_writes, nullptr); }
void mesh_upload(std::shared_ptr<MeshWrites>&& writes) noexcept {
  vk::gxbuf::reserve(g_want[0].load(), g_want[1].load());  // (render1-vk171: the regions grown, before this frame's writes)
  if (!writes)
    return;
  for (int t = 0; t < 2; ++t)
    for (const auto& r : writes->runs[t])
      gfx::retained_write(t == 1, r.at, writes->bytes[t].data() + r.off, r.bytes);
  for (int t = 0; t < 2; ++t)
    writes->bytes[t].clear(), writes->runs[t].clear();
  std::lock_guard lk(g_spareLock);
  if (g_spare.size() < 2 && writes.use_count() == 1)  // (the worker's own: nothing else names it)
    g_spare.push_back(std::move(writes));
  writes.reset();
}

bool mesh_make(const void* verts, uint32_t vtxBytes, const void* idx, uint32_t idxBytes, Mesh& out, uint32_t vtxAlign) noexcept {
  regions();
  if (g_vtx.size == 0 || g_idx.size == 0 || vtxBytes == 0 || vtxAlign == 0)
    return false;
  const uint32_t vb = (vtxBytes + 3u) & ~3u, ib = (idxBytes + 3u) & ~3u;
  uint32_t vtxAt = 0, idxAt = 0;
  if (!take_grown(g_vtx, false, vb, vtxAt, vtxAlign)) {
    ++g_full;
    return false;
  }
  if (ib != 0 && !take_grown(g_idx, true, ib, idxAt, 4)) {
    g_vtx.give(vtxAt, vb);
    ++g_full;
    return false;
  }
  // (nogxE2: gathered, written by the render worker before the frame's submit)
  const auto write = [](bool indices, uint32_t at, const void* data, uint32_t bytes, uint32_t padded) {
    gather(indices, at, static_cast<const uint8_t*>(data), bytes, padded);
  };
  write(false, vtxAt, verts, vtxBytes, vb);
  if (ib != 0)
    write(true, idxAt, idx, idxBytes, ib);
  out = Mesh{vtxAt, vb, idxAt, ib};
  ++g_made;
  g_madeBytes += uint64_t{vb} + ib;
  g_frameBytes += uint64_t{vb} + ib;
  return true;
}

void mesh_retire(Mesh& mesh) noexcept {
  if (mesh)
    g_stale.push_back({gfx::frame_recording_id(), mesh});
  mesh = {};
}

MemoryStats memory_stats() noexcept {
  return {g_vtx.used, g_vtx.size, g_idx.used, g_idx.size, g_stale.size(), g_made, g_madeBytes, g_full};
}

}  // namespace aurora::fzr
