#include "texture.hpp"
#include <cstdlib>
#include <cstring>
#include "recomp.hpp"

#include "../gfx/lru_cache.hpp"
#include "../gfx/recording.hpp"
#include "../gfx/stagelog.hpp"
#include "../gfx/tex_copy_conv.hpp"
#include "../gfx/tex_palette_conv.hpp"
#include "copy_vk.hpp"
#include "../gfx/texture_convert.hpp"
#include "../gfx/texture_replacement.hpp"
#include "../fzr/rec.hpp"
#include "shader_info.hpp"
#include "../fzr/fzr.hpp"  // (engine9, grant g3: fzr::partstats_on)

#include <absl/container/flat_hash_map.h>
#include <absl/container/flat_hash_set.h>
#include <xxhash.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include "../fzr/stagecpu.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

namespace aurora::gx {
void texture_resolve_frame() noexcept;  // (AURORA_PART_STATS, below)
namespace byid { void line() noexcept; }  // (tex1: AURORA_FZR_TEX_BY_ID's line, below)
namespace byid { void gone_line() noexcept; }  // (STEP F, nogx4t: the maps the record could not give, below)
namespace {
constexpr Module Log{"aurora::gx::texture"};

// the raw texture generation (end_raw_texture_generation: where texture memory can change under the same registers)
uint64_t s_rawGeneration = 1;

struct DynamicPaletteKey {
  const void* sourceIdentity = nullptr;
  u32 width = 0;
  u32 height = 0;
  u32 format = 0;

  bool operator==(const DynamicPaletteKey& rhs) const = default;
  template <typename H>
  friend H AbslHashValue(H h, const DynamicPaletteKey& key) {
    return H::combine(std::move(h), key.sourceIdentity, key.width, key.height, key.format);
  }
};

struct DynamicPaletteEntry {
  gfx::TextureHandle handle;
  u32 sourceRevision = 0;
  u32 tlutDataVersion = 0;
  uint64_t lastUsedFrame = 0;
};

struct CachedTextureEntry {
  gfx::TextureHandle handle;
  u32 texDataVersion = 0;
  u32 tlutObjId = 0;
  u32 tlutDataVersion = 0;
  uint64_t replacementId = 0;
  uint64_t lastUsedFrame = 0;
};

struct CachedTlutTextureEntry {
  gfx::TextureHandle handle;
  u32 tlutDataVersion = 0;
};

struct TlutObjectCache {
  CachedTlutTextureEntry tlutTexture;
  absl::flat_hash_map<DynamicPaletteKey, DynamicPaletteEntry> dynamicPaletteTextures;
  absl::flat_hash_set<u32> staticTextureUsers;
  uint64_t lastUsedFrame = 0;
};

struct TextureContentKey {
  XXH128_hash_t textureHash{};
  u32 width = 0;
  u32 height = 0;
  u32 format = 0;
  u32 mipCount = 0;
  XXH128_hash_t tlutHash{};
  u32 tlutFormat = 0;
  u16 tlutEntries = 0;

  bool operator==(const TextureContentKey& rhs) const noexcept {
    return textureHash.low64 == rhs.textureHash.low64 && textureHash.high64 == rhs.textureHash.high64 &&
           width == rhs.width && height == rhs.height && format == rhs.format && mipCount == rhs.mipCount &&
           tlutHash.low64 == rhs.tlutHash.low64 && tlutHash.high64 == rhs.tlutHash.high64 &&
           tlutFormat == rhs.tlutFormat && tlutEntries == rhs.tlutEntries;
  }

  template <typename H>
  friend H AbslHashValue(H h, const TextureContentKey& key) {
    return H::combine(std::move(h), key.textureHash.low64, key.textureHash.high64, key.width, key.height, key.format,
                      key.mipCount, key.tlutHash.low64, key.tlutHash.high64, key.tlutFormat, key.tlutEntries);
  }
};

constexpr size_t SourceKeyCacheMaxEntries = 16384;

struct SourceKeyCacheEntry {
  aurora::texture::TextureSourceKey sourceKey;
  uint32_t minTlutIndex = UINT32_MAX;
  uint32_t maxTlutIndex = 0;
};

// (the texels' content hash AND the texture's shape: two textures of the same bytes but another size or format, all
// zeros the commonest, have other Dolphin names, so the source key kept for one is not the other's)
struct SourceKeyCacheKey {
  XXH128_hash_t hash;
  u32 width = 0, height = 0, format = 0;

  bool operator==(const SourceKeyCacheKey& rhs) const noexcept {
    return hash.low64 == rhs.hash.low64 && hash.high64 == rhs.hash.high64 && width == rhs.width &&
           height == rhs.height && format == rhs.format;
  }

  template <typename H>
  friend H AbslHashValue(H h, const SourceKeyCacheKey& key) {
    return H::combine(std::move(h), key.hash.low64, key.hash.high64, key.width, key.height, key.format);
  }
};

absl::flat_hash_map<u32, CachedTextureEntry> s_textureObjectCaches;
absl::flat_hash_map<u32, TlutObjectCache> s_tlutObjectCaches;
absl::flat_hash_map<SourceKeyCacheKey, SourceKeyCacheEntry> s_sourceKeyCache;
absl::flat_hash_map<uint64_t, absl::flat_hash_set<u32>> s_replacementUsers;
TextureStats s_stats;
gfx::LruCache<TextureContentKey, gfx::TextureHandle> s_contentCache{
    {.bytes = texture::ContentCacheBudgetBytes},
    [](const gfx::TextureHandle& h) {
      ++s_stats.evictions;
    },
};
void retire_copy_texture(const GXState::CopyTextureRef& copy);
gfx::LruCache<GXState::CopyTextureKey, GXState::CopyTextureRef> s_copyCache{
    gfx::RenderTextureCacheLimits,
    retire_copy_texture,
};
// (tex1, CUTOUT M3) THE COPIES BY DESTINATION, texture.cpp's own: every copy texture made here (resolve_copy_texture) at its
// destination, kept as the GX path's table is kept (moved, dropped, evicted, cleared with it), so the resolve by id finds a
// copy at a texture's address without the GX path's state (rec8's COPY record replaces the key by its serial)
absl::flat_hash_map<const void*, GXState::CopyTextureRef> s_copiesAt;
uint64_t s_frameCount = 0;
uint64_t s_bindGeneration = 1;
std::atomic<uint64_t> s_pendingInvalidations = 0;
std::atomic<uint64_t> s_pendingCacheClears = 0;
// (texture.hpp learned binds) every invalidation of the binds but the copies' and TLUT objects'
std::atomic<uint64_t> s_learnInvalidations = 0;

#if DEBUG
constexpr bool BuildSourceKeyForDebug = true;
#else
constexpr bool BuildSourceKeyForDebug = false;
#endif

constexpr uint32_t div_ceil(uint32_t value, uint32_t divisor) noexcept { return (value + divisor - 1) / divisor; }

void do_clear_static_texture_cache() noexcept {
  s_textureObjectCaches.clear();
  s_replacementUsers.clear();
  for (auto& [_, cache] : s_tlutObjectCaches) {
    cache.staticTextureUsers.clear();
  }
}

// (nogxV, step 4: the only way) the pending counts are read before they are exchanged (an exchange of 0 for 0 changes nothing;
// render1-a4g: the kept items' half, by_id_stamp / by_id_leave_kept, is deleted)
void apply_pending_invalidations() noexcept {
  const uint64_t pendingCacheClears = s_pendingCacheClears.load(std::memory_order_relaxed) != 0
                                          ? s_pendingCacheClears.exchange(0, std::memory_order_acq_rel)
                                          : 0;
  const uint64_t pendingInvalidations = s_pendingInvalidations.load(std::memory_order_relaxed) != 0
                                            ? s_pendingInvalidations.exchange(0, std::memory_order_acq_rel)
                                            : 0;
  if (pendingCacheClears != 0)
    do_clear_static_texture_cache();
  s_bindGeneration += pendingCacheClears + pendingInvalidations;
  if (s_bindGeneration == 0) {
    s_bindGeneration = 1;
  }
}

DynamicPaletteKey make_dynamic_palette_key(const GXTexObj_& obj, const GXState::CopyTextureRef& source) {
  return {
      .sourceIdentity = source.handle.get(),
      .width = obj.width(),
      .height = obj.height(),
      .format = obj.format(),
  };
}

void clear_texture_dependency(u32 texObjId, u32 tlutObjId, uint64_t replacementId) {
  if (texObjId == 0) {
    return;
  }
  if (tlutObjId != 0) {
    if (auto it = s_tlutObjectCaches.find(tlutObjId); it != s_tlutObjectCaches.end()) {
      it->second.staticTextureUsers.erase(texObjId);
      if (!it->second.tlutTexture.handle && it->second.dynamicPaletteTextures.empty() &&
          it->second.staticTextureUsers.empty()) {
        s_tlutObjectCaches.erase(it);
      }
    }
  }
  if (replacementId != 0) {
    if (auto it = s_replacementUsers.find(replacementId); it != s_replacementUsers.end()) {
      it->second.erase(texObjId);
      if (it->second.empty()) {
        s_replacementUsers.erase(it);
      }
    }
  }
}

void clear_texture_dependency(u32 texObjId, const CachedTextureEntry& entry) {
  clear_texture_dependency(texObjId, entry.tlutObjId, entry.replacementId);
}

void store_cached_texture(const GXTexObj_& obj, gfx::TextureHandle handle, u32 tlutObjId = 0, u32 tlutDataVersion = 0,
                          uint64_t replacementId = 0) {
  if (obj.texObjId == 0) {
    return;
  }

  auto& entry = s_textureObjectCaches[obj.texObjId];
  if (entry.tlutObjId != tlutObjId || entry.replacementId != replacementId) {
    clear_texture_dependency(obj.texObjId, entry);
  }

  entry.handle = std::move(handle);
  entry.texDataVersion = obj.texDataVersion;
  entry.tlutObjId = tlutObjId;
  entry.tlutDataVersion = tlutDataVersion;
  entry.replacementId = replacementId;
  entry.lastUsedFrame = s_frameCount;

  if (tlutObjId != 0) {
    auto& cache = s_tlutObjectCaches[tlutObjId];
    cache.staticTextureUsers.insert(obj.texObjId);
    cache.lastUsedFrame = s_frameCount;
  }
  if (replacementId != 0) {
    s_replacementUsers[replacementId].insert(obj.texObjId);
  }
}

gfx::TextureHandle find_content_texture(const TextureContentKey& key) {
  if (const auto* handle = s_contentCache.find(key)) {
    ++s_stats.contentHits;
    return *handle;
  }
  return {};
}

uint64_t texture_handle_size(const gfx::TextureHandle& handle) noexcept {
  if (!handle) {
    return 0;
  }
  return gfx::calc_texture_size(handle->format, handle->size.width, handle->size.height, handle->mipCount);
}

void update_cache_stats() {
  s_stats.contentCacheBytes = s_contentCache.cached_bytes();
  s_stats.contentCacheEntries = s_contentCache.cached_count();
  s_stats.copyCacheBytes = s_copyCache.cached_bytes();
  s_stats.copyCacheEntries = s_copyCache.cached_count();
  s_stats.currentCopyBytes = s_copyCache.pinned_bytes();
}

void retire_copy_texture(const GXState::CopyTextureRef& copy) {
  for (auto& [_, cache] : s_tlutObjectCaches) {
    absl::erase_if(cache.dynamicPaletteTextures,
                   [&](const auto& entry) { return entry.first.sourceIdentity == copy.handle.get(); });
  }
  ++s_stats.copyCacheEvictions;
}

void cache_content_texture(TextureContentKey key, const gfx::TextureHandle& handle) {
  const uint64_t bytes = texture_handle_size(handle);
  if (bytes == 0 || bytes > s_contentCache.budget()) {
    return;
  }
  s_contentCache.insert(std::move(key), handle, bytes);
  update_cache_stats();
}

struct TextureKeys {
  TextureContentKey contentKey;
  std::optional<aurora::texture::TextureSourceKey> sourceKey;
};

// The host's word on main memory's writes (GX_AURORA_TEX_WRITES / GX_AURORA_MEM_WRITTEN, GXAurora.h; aurora-present's
// AURORA_FEATURE_TEX_WRITES). A retail texture's texels are guest memory, hashed (XXH3_128) at every resolve: the
// raw-stream textures have no object id. A host that sees every write to main memory the GPU can read (the native
// program: the game's cache flushes and stores before the GPU reads, its DMA) says so once (mode 1), then tells each
// written range, in stream order, before the first command that may read it. A range hashed since its last write is
// then not hashed again: its hash is reused. Pages of 1 KiB carry the serial of their last write; a hash carries the
// serial it was made at, and stands while no page under it has a later one. Mode 2 (the host's check) hashes every
// time and checks each reuse; mode 1 reuses with no check (render1-vk76: its audit, which turned the reuse off for the run
// at a wrong one, and AURORA_TEXWRITES=0, never reused, are gone: a write the host does not tell is a fault of the host's to
// fix). In mode 2 a reuse whose bytes differ is a suspect, not yet a fault: Aurora decodes a frame after the host has run on
// (the host answers the GPU's draw-done at once), so the bytes it reads may already be a write the host told after the draw (a
// texture slot the game fills by DMA for its next frame; the draw then shows the bytes as they were, as on the console). A
// suspect cleared by a range told within 8 frames is counted as told later (in the same frame, or after); one that is not is
// wrong: said.
// ---- (tex2, batch 21 / rec9's step 7) THE LAYER FROM THE RECORD: texture.cpp's reads of `g_layer` (the GX path's "another
// race's layer is being decoded") take the layer from the newest record's TAG slot 10 (rec::host_of(tag).layer: the reader
// puts GX_AURORA_LAYER's (layer, flags) there). The one source (nogxC2 B6; render1-vk76: its check and counters that nothing
// incremented are gone)
namespace layerrec {
uint64_t g_taken = 0, g_frames = 0;
// THE ONE READ: the layer the stream draws now (render1-vk27, cut D1: fzr::draw_layer, the stream's own; never without one)
u32 now() noexcept { return ++g_taken, fzr::draw_layer(); }
void line() noexcept {
  if (!fzr::partstats_on() || ++g_frames % 300 != 0)  // (render1-vk77, E9: the stats switch)
    return;
  std::fprintf(stderr, "[tex-layer] (tex2) texture.cpp's layer from the record: a frame %.1f taken\n", g_taken / 300.0);
  g_taken = 0;
}
}  // namespace layerrec
constexpr u32 kMainBytes = 0x01800000u;  // (render1-vk96: physical main memory, the console's 24 MiB; past it the presentation part)
namespace texwrite {
constexpr u32 NoGuest = UINT32_MAX;
constexpr u32 PageShift = 10;
// THE TOLD SPAN (render1-vk116): every physical byte whose writes the host tells (gfx_dev.c gfx_mem_written): main memory and the
// presentation part after it (sim_arena.h SIM_ARENA_PRES, physical 0x01A00000 .. 0x04000000: the menu's and the Garage's models and
// textures, the GPU side's own block at its top, whose copies are told too). It was 32 MiB, ending inside the presentation part: a
// texture loaded above it (the Garage stand's car, its texture file at physical 0x026C8E40) was never keepable, so its kit bound it
// once at the load and a told write over it (the Garage's paint) was dropped here: the machine kept its first colours
constexpr u32 SpanBytes = 0x04000000u;
constexpr size_t MostMemos = 1u << 16;
constexpr uint64_t SuspectFrames = 8;
struct Suspect {
  u32 phys = 0;
  u32 bytes = 0;
  uint64_t frame = 0;
};
std::vector<Suspect> s_suspects;
struct Memo {
  XXH128_hash_t hash{};
  uint64_t serial = 0;
};
u32 s_mode = 0;
uint64_t s_serial = 1;
std::vector<uint64_t> s_pages;
absl::flat_hash_map<uint64_t, Memo> s_memos;
struct Counts {
  uint64_t told = 0, toldBytes = 0, reused = 0, reusedBytes = 0, hashed = 0, hashedBytes = 0, checked = 0, wrong = 0,
           suspects = 0, toldSameFrame = 0, toldLater = 0, toldIn = 0;
} s_counts;

bool unwritten_since(u32 phys, size_t bytes, uint64_t serial) noexcept {
  const u32 last = static_cast<u32>((phys + bytes - 1) >> PageShift);
  for (u32 p = phys >> PageShift; p <= last; ++p) {
    if (s_pages[p] > serial) {
      return false;
    }
  }
  return true;
}

XXH128_hash_t texel_hash_now(const void* data, size_t bytes, u32 phys) noexcept;
// AURORA_STAGELOG: the texels' hashes (made, reused or checked), summed a frame (row st_tex_hash: time, calls)
gfx::stagelog::Sum s_hashSum;
// AURORA_STAGELOG: the textures made ahead (GX_AURORA_PREPARE_TEXTURE), summed a frame (row st_tex_prepare: time, calls)
gfx::stagelog::Sum s_prepareSum;
texture::HashClock s_hashClock;  // (render1-vk167: the cut's line, core.cpp)
XXH128_hash_t texel_hash(const void* data, size_t bytes, u32 phys) noexcept {
  const auto start = std::chrono::steady_clock::now();
  const XXH128_hash_t h = texel_hash_now(data, bytes, phys);
  const auto ns = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
  ++s_hashClock.n, s_hashClock.bytes += bytes, s_hashClock.ns += ns;
  if (gfx::stagelog::on())
    s_hashSum.ns += ns, ++s_hashSum.n;
  return h;
}

XXH128_hash_t texel_hash_now(const void* data, size_t bytes, u32 phys) noexcept {
  // (a layer's textures, GX_AURORA_LAYER: another race's memory at the same physical addresses, its writes never told)
  if (s_mode == 0 || layerrec::now() != 0 || phys == NoGuest || bytes == 0 || phys >= SpanBytes || bytes > SpanBytes - phys) {
    return XXH3_128bits(data, bytes);
  }
  if (s_memos.size() >= MostMemos) {
    s_memos.clear();
  }
  const auto [it, made] = s_memos.try_emplace(static_cast<uint64_t>(phys) << 32 | static_cast<uint32_t>(bytes));
  Memo& memo = it->second;
  if (!made && unwritten_since(phys, bytes, memo.serial)) {
    if (s_mode == 2) {
      const XXH128_hash_t now = XXH3_128bits(data, bytes);
      const bool same = XXH128_isEqual(now, memo.hash) != 0;
      memo.hash = now;
      memo.serial = s_serial;
      ++s_counts.checked;
      if (!same) {
        ++s_counts.suspects;
        if (s_suspects.size() < 4096) {
          s_suspects.push_back({phys, static_cast<u32>(bytes), s_frameCount});
        }
      }
      return now;
    }
    ++s_counts.reused;
    s_counts.reusedBytes += bytes;
    return memo.hash;
  }
  memo.hash = XXH3_128bits(data, bytes);
  memo.serial = s_serial;
  ++s_counts.hashed;
  s_counts.hashedBytes += bytes;
  return memo.hash;
}

void set_mode(u32 mode) noexcept {
  s_mode = mode > 2 ? 0 : mode;
  s_memos.clear();
  if (s_mode != 0 && s_pages.empty()) {
    s_pages.assign(SpanBytes >> PageShift, 0);
  }
}

void written(u32 phys, u32 size) noexcept {
  ++s_counts.told;
  s_counts.toldBytes += size;
  if (s_pages.empty() || size == 0 || phys >= SpanBytes) {
    return;
  }
  const u32 end = size > SpanBytes - phys ? SpanBytes : phys + size;
  if (!s_suspects.empty()) {
    std::erase_if(s_suspects, [&](const Suspect& v) {
      if (v.phys >= end || v.phys + v.bytes <= phys) {
        return false;
      }
      ++(v.frame == s_frameCount ? s_counts.toldSameFrame : s_counts.toldLater);
      return true;
    });
  }
  ++s_serial;
  for (u32 p = phys >> PageShift, last = (end - 1) >> PageShift; p <= last; ++p) {
    s_pages[p] = s_serial;
  }
}
// (render1-vk96) a race's writes while it runs behind, in its own memory (GX_AURORA_MEM_WRITTEN_IN): counted (render1-vk133: what the
// renderer holds of that memory it was given, and given again after such a write: gfx_fzr_given.c)
void written_in(const void* base, u32 phys, u32 size) noexcept {
  (void)base, (void)phys, (void)size;
  ++s_counts.toldIn;
}
// (render1-vk96) main memory moved (GX_AURORA_RAM_BASE): every memo was the old memory's, so every page counts as written; the binds
// kept in a race's own memory stand (its writes behind were told in it: written_in)
void memory_moved() noexcept {
  if (s_pages.empty())
    return;
  ++s_serial;
  std::fill(s_pages.begin(), s_pages.begin() + (kMainBytes >> PageShift), s_serial);  // (main memory: the presentation part is every race's)
  s_suspects.clear();
}
// (render1-vk30, step 10 cut D2(a)) THE CONTENT SERIAL of a range: the newest serial told over its pages (0: none told, or no
// tracking). One page table for the texture cache's reuse and the packets' TEXTURE records (rec::tex_record_of's `content`): the
// recorder's own copy of these pages (its op 5, fed beside every MEM_WRITTEN) is gone. The stream's thread, as written()
uint64_t content_serial(u32 phys, u32 bytes) noexcept {
  phys &= 0x3FFFFFFFu;
  if (s_pages.empty() || bytes == 0 || phys >= SpanBytes)
    return 0;
  struct Memo {
    uint64_t key = ~0ull, at = 0, v = 0;
  };
  static std::array<Memo, 4096> memo;  // (a write told moves s_serial: every memo stale)
  const uint64_t key = uint64_t{phys} << 32 | bytes;
  Memo& mm = memo[(key ^ key >> 29) & 4095u];
  if (mm.key == key && mm.at == s_serial)
    return mm.v;
  const u32 end = bytes > SpanBytes - phys ? SpanBytes : phys + bytes;
  uint64_t v = 0;
  for (u32 p = phys >> PageShift, last = (end - 1) >> PageShift; p <= last; ++p)
    v = s_pages[p] > v ? s_pages[p] : v;
  mm = {key, s_serial, v};
  return v;
}

void say_counts() noexcept;
// at a frame's end (the FIFO thread drained): the suspects judged, and the counts every 600 frames when the host checks (mode
// 2) or AURORA_TEXWRITE_STATS=1
void end_frame() noexcept {
  if (!s_suspects.empty()) {
    std::erase_if(s_suspects, [](const Suspect& v) {
      if (v.frame + SuspectFrames > s_frameCount) {
        return false;
      }
      if (s_counts.wrong++ < 16) {
        std::fprintf(stderr, "[aurora] texture writes: %08X (%u bytes) changed in frame %llu with no write told\n",
                     v.phys, v.bytes, static_cast<unsigned long long>(v.frame));
      }
      return true;
    });
  }
  gfx::stagelog::sum_row_any("st_tex_hash", s_hashSum);
  gfx::stagelog::sum_row_any("st_tex_prepare", s_prepareSum);
  if (s_frameCount % 600 == 599 && fzr::partstats_on()) {  // (render1-vk77, E9: the stats switch)
    say_counts();
  }
}

void say_counts() noexcept {
  static const bool stats = [] {
    const char* v = std::getenv("AURORA_TEXWRITE_STATS");
    return v != nullptr && v[0] == '1';
  }();
  if (s_mode == 2 || stats) {
    const auto& c = s_counts;
    std::fprintf(stderr,
                 "[aurora] texture writes (mode %u, frame %llu): %llu ranges told (%llu bytes), %llu hashes reused (%llu "
                 "bytes), %llu made (%llu bytes), %llu checked; %llu changed (%llu told in the frame, %llu "
                 "told later), %llu wrong\n",
                 s_mode, static_cast<unsigned long long>(s_frameCount + 1), static_cast<unsigned long long>(c.told),
                 static_cast<unsigned long long>(c.toldBytes), static_cast<unsigned long long>(c.reused),
                 static_cast<unsigned long long>(c.reusedBytes), static_cast<unsigned long long>(c.hashed),
                 static_cast<unsigned long long>(c.hashedBytes), static_cast<unsigned long long>(c.checked),
                 static_cast<unsigned long long>(c.suspects),
                 static_cast<unsigned long long>(c.toldSameFrame), static_cast<unsigned long long>(c.toldLater),
                 static_cast<unsigned long long>(c.wrong));
  }
}

void reset() noexcept {
  if (s_counts.told != 0) {
    say_counts();
  }
  s_mode = 0;
  s_serial = 1;
  s_pages.clear();
  s_memos.clear();
  s_suspects.clear();
  s_counts = {};
}
} // namespace texwrite

// Dolphin's names made (texture packs or Dump Textures on: texture_replacement.hpp), their bytes and time on Aurora's
// thread, said at the stop
uint64_t s_sourceKeysMade = 0, s_sourceKeyBytes = 0, s_sourceKeyNs = 0;

TextureKeys hash_texture_source(const GXTexObj_& obj, const GXTlutObj_* tlut, bool buildSourceKey,
                                u32 guestPhys = texwrite::NoGuest) {
  const size_t textureBytes = texture::texture_source_size(obj.format(), obj.width(), obj.height(), obj.mip_count());
  CHECK(obj.has_data() && textureBytes != 0, "invalid texture source for content hash");

  TextureKeys keys;
  keys.contentKey = {
      .textureHash = texwrite::texel_hash(obj.data, textureBytes, guestPhys),
      .width = obj.width(),
      .height = obj.height(),
      .format = obj.format(),
      .mipCount = obj.mip_count(),
  };
  s_stats.hashedBytes += textureBytes;

  uint32_t minTlutIndex = UINT32_MAX;
  uint32_t maxTlutIndex = 0;
  if (buildSourceKey) {
    if (const auto it = s_sourceKeyCache.find(
            SourceKeyCacheKey{keys.contentKey.textureHash, obj.width(), obj.height(), obj.format()});
        it != s_sourceKeyCache.end()) {
      keys.sourceKey = it->second.sourceKey;
      minTlutIndex = it->second.minTlutIndex;
      maxTlutIndex = it->second.maxTlutIndex;
      buildSourceKey = false;
    }
  }
  if (buildSourceKey) {
    const auto sourceKeyStart = std::chrono::steady_clock::now();
    const size_t baseBytes = texture::texture_source_size(obj.format(), obj.width(), obj.height(), 1);
    keys.sourceKey = aurora::texture::TextureSourceKey{
        .textureHash = XXH64(obj.data, baseBytes, 0),
        .width = obj.width(),
        .height = obj.height(),
        .format = obj.format(),
        .hasTlut = is_palette_format(obj.format()),
    };

    const auto* textureData = static_cast<const uint8_t*>(obj.data);
    switch (obj.format()) {
    case GX_TF_C4:
      for (size_t i = 0; i < baseBytes; ++i) {
        minTlutIndex = std::min(
            {minTlutIndex, static_cast<uint32_t>(textureData[i] & 0xf), static_cast<uint32_t>(textureData[i] >> 4)});
        maxTlutIndex = std::max(
            {maxTlutIndex, static_cast<uint32_t>(textureData[i] & 0xf), static_cast<uint32_t>(textureData[i] >> 4)});
      }
      break;
    case GX_TF_C8:
      for (size_t i = 0; i < baseBytes; ++i) {
        minTlutIndex = std::min(minTlutIndex, static_cast<uint32_t>(textureData[i]));
        maxTlutIndex = std::max(maxTlutIndex, static_cast<uint32_t>(textureData[i]));
      }
      break;
    case GX_TF_C14X2:
      // Dolphin's range of a C14X2 texture's palette (TextureInfo::CalculateTextureName swaps one byte widened to 16
      // bits: (byte & 0x3f) << 8 of each even byte): kept so the TLUT hash in the name is Dolphin's (texture_replacement.cpp)
      for (size_t i = 0; i < baseBytes; i += sizeof(uint16_t)) {
        const uint32_t index = (static_cast<uint32_t>(textureData[i]) << 8) & 0x3fff;
        minTlutIndex = std::min(minTlutIndex, index);
        maxTlutIndex = std::max(maxTlutIndex, index);
      }
      break;
    default:
      break;
    }

    if (s_sourceKeyCache.size() >= SourceKeyCacheMaxEntries) {
      s_sourceKeyCache.clear();
    }
    s_sourceKeyCache.emplace(SourceKeyCacheKey{keys.contentKey.textureHash, obj.width(), obj.height(), obj.format()},
                             SourceKeyCacheEntry{*keys.sourceKey, minTlutIndex, maxTlutIndex});
    ++s_sourceKeysMade;
    s_sourceKeyBytes += baseBytes;
    s_sourceKeyNs += static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - sourceKeyStart).count());
  }

  if (tlut != nullptr) {
    const size_t tlutBytes = texture::tlut_source_size(tlut->numEntries);
    CHECK(tlut->data != nullptr && tlutBytes != 0, "invalid TLUT source for content hash");
    keys.contentKey.tlutHash = XXH3_128bits(tlut->data, tlutBytes);
    keys.contentKey.tlutFormat = static_cast<u32>(tlut->format);
    keys.contentKey.tlutEntries = tlut->numEntries;
    s_stats.hashedBytes += tlutBytes;

    if (keys.sourceKey.has_value() && minTlutIndex != UINT32_MAX) {
      const size_t tlutOffset = static_cast<size_t>(minTlutIndex) * sizeof(uint16_t);
      const size_t referencedBytes = static_cast<size_t>(maxTlutIndex + 1 - minTlutIndex) * sizeof(uint16_t);
      if (tlutOffset + referencedBytes <= tlutBytes) {
        const auto* tlutData = static_cast<const uint8_t*>(tlut->data);
        keys.sourceKey->tlutHash = XXH64(tlutData + tlutOffset, referencedBytes, 0);
      }
    }
  }
  return keys;
}

gfx::TextureHandle get_tlut_texture(const GXTlutObj_& tlut) {
  if (tlut.tlutObjId != 0) {
    auto& cache = s_tlutObjectCaches[tlut.tlutObjId];
    cache.lastUsedFrame = s_frameCount;
    if (cache.tlutTexture.handle && cache.tlutTexture.tlutDataVersion == tlut.tlutDataVersion) {
      return cache.tlutTexture.handle;
    }
    cache.dynamicPaletteTextures.clear();
    for (const u32 texObjId : cache.staticTextureUsers) {
      if (const auto textureIt = s_textureObjectCaches.find(texObjId); textureIt != s_textureObjectCaches.end()) {
        const uint64_t replacementId = textureIt->second.replacementId;
        s_textureObjectCaches.erase(textureIt);
        clear_texture_dependency(texObjId, 0, replacementId);
      }
    }
    cache.staticTextureUsers.clear();
  }

  const size_t sourceBytes = texture::tlut_source_size(tlut.numEntries);
  const auto handle = gfx::new_static_texture_2d(tlut.numEntries, 1, 1, gfx::tlut_texture_format(tlut.format),
                                                 {static_cast<const u8*>(tlut.data), sourceBytes}, true, "Loaded TLUT");
  if (tlut.tlutObjId != 0) {
    auto& cache = s_tlutObjectCaches[tlut.tlutObjId];
    cache.tlutTexture.handle = handle;
    cache.tlutTexture.tlutDataVersion = tlut.tlutDataVersion;
    cache.lastUsedFrame = s_frameCount;
  }
  return handle;
}

gfx::TextureHandle resolve_dynamic_palette_texture(const GXTexObj_& obj, const GXState::CopyTextureRef& source,
                                                   const GXTlutObj_& tlut) {

  const auto tlutHandle = get_tlut_texture(tlut);
  auto& tlutCache = s_tlutObjectCaches[tlut.tlutObjId];
  tlutCache.lastUsedFrame = s_frameCount;
  auto& entry = tlutCache.dynamicPaletteTextures[make_dynamic_palette_key(obj, source)];
  entry.lastUsedFrame = s_frameCount;
  if (!entry.handle) {
    // Use source size instead of target (logical) size.
    entry.handle = gfx::new_conv_texture(source.handle->size.width, source.handle->size.height, GX_TF_RGBA8,
                                         "GX Dynamic Palette Texture");
  }
  if (entry.sourceRevision != source.revision || entry.tlutDataVersion != tlut.tlutDataVersion) {
    gfx::queue_palette_conv({
        .variant = obj.format() == GX_TF_C4 ? gfx::tex_palette_conv::Variant::FromFloat4
                                            : gfx::tex_palette_conv::Variant::FromFloat8,
        .src = source.handle,
        .dst = entry.handle,
        .tlut = tlutHandle,
    });
    entry.sourceRevision = source.revision;
    entry.tlutDataVersion = tlut.tlutDataVersion;
  }
  return entry.handle;
}

u32 resolved_format_for_handle(const gfx::TextureHandle& handle) {
  if (!handle) {
    return GX_TF_RGBA8;
  }
  if (handle->gxFormat != gfx::InvalidTextureFormat) {
    return handle->gxFormat;
  }
  return GX_TF_RGBA8_PC;
}


void sweep_object_caches() {
  const auto expired = [](uint64_t lastUsedFrame) {
    return s_frameCount > lastUsedFrame && s_frameCount - lastUsedFrame > texture::ObjectCacheIdleFrames;
  };

  for (auto it = s_textureObjectCaches.begin(); it != s_textureObjectCaches.end();) {
    if (expired(it->second.lastUsedFrame)) {
      const u32 texObjId = it->first;
      const CachedTextureEntry entry = it->second;
      s_textureObjectCaches.erase(it++);
      clear_texture_dependency(texObjId, entry);
    } else {
      ++it;
    }
  }

  for (auto cacheIt = s_tlutObjectCaches.begin(); cacheIt != s_tlutObjectCaches.end();) {
    auto& cache = cacheIt->second;
    for (auto it = cache.dynamicPaletteTextures.begin(); it != cache.dynamicPaletteTextures.end();) {
      if (expired(it->second.lastUsedFrame)) {
        cache.dynamicPaletteTextures.erase(it++);
      } else {
        ++it;
      }
    }
    if (expired(cache.lastUsedFrame) && cache.staticTextureUsers.empty() && cache.dynamicPaletteTextures.empty()) {
      s_tlutObjectCaches.erase(cacheIt++);
    } else {
      ++cacheIt;
    }
  }
}

bool use_replacement(std::optional<gfx::texture_replacement::ReplacementResult> replacement, gfx::TextureHandle& handle,
                     uint64_t& replacementId) noexcept {
  if (!replacement.has_value()) {
    return false;
  }
  handle = std::move(replacement->handle);
  replacementId = replacement->id;
  if (handle) {
    ++s_stats.replacementHits;
  }
  return true;
}

// (render1-vk133) THE COPIES MADE AT AN ADDRESS (texture.hpp copies_made, copy_serial_at): a copy made into (or dropped from) a host
// address is noted, so what holds a bind over texels there (fzr kit.cpp) binds it again to what the address names now. (render1-vk78's
// kept binds and their tickets are gone with the reads of game memory they guarded: no-late-reads.md)
namespace copyat {
std::vector<const void*> s_made;
absl::flat_hash_map<const void*, uint64_t> s_serial;
uint64_t s_next = 0;
void at(const void* dest) noexcept {
  s_made.push_back(dest);
  s_serial[dest] = ++s_next;
}
}  // namespace copyat
} // namespace

const TextureStats& texture_stats() noexcept { return s_stats; }

namespace texture {
gpu::TextureFormat copy_format(GXTexFmt fmt, gpu::TextureFormat picture) noexcept {
  if (picture == gpu::TextureFormat::RGBA16Float && copy_vk::keeps_range(fmt))
    return gpu::TextureFormat::RGBA16Float;
  return copy_vk::needs_conversion(fmt) ? gfx::to_wgpu(fmt) : screen::g_graphicsConfig.surfaceConfiguration.format;
}

GXState::CopyTextureRef resolve_copy_texture(const GXState::CopyTextureKey& asked) noexcept {
  const gpu::TextureFormat target =
      copy_format(asked.format, gfx::get_render_target_layout().colorAttachments[gfx::SceneColorAttachmentIndex].format);
  GXState::CopyTextureKey key = asked;
  key.target = static_cast<u32>(target);  // (a picture that turns float or back makes another texture)
  auto* copy = s_copyCache.pin(key);
  auto& current = s_copiesAt[key.dest];  // (STEP F, nogx4t: texture.cpp's own table of copies is the only one; the resolve by id reads it)
  if (current && current.key != key) {
    s_copyCache.unpin(current.key);
  }
  if (copy) {
    ++s_stats.copyCacheHits;
  } else {
    auto handle = copy_vk::needs_conversion(key.format)
                      ? gfx::new_conv_texture(key.width, key.height, key.format, "Copy Conv Texture", target)
                      : gfx::new_render_texture(key.width, key.height, GX_TF_RGBA8, "Resolved Texture", target);
    const uint64_t bytes = texture_handle_size(handle);
    copy = &s_copyCache.insert_pinned(key, {.handle = std::move(handle), .key = key}, bytes);
    ++s_stats.copyCacheMisses;
  }
  ++copy->revision;
  current = *copy;
  update_cache_stats();
  invalidate_bindings_kept_learned();
  copyat::at(key.dest);  // (the address names this copy now)
  return current;
}

GXState::CopyTextureRef resolve_target_texture(const void* dest, u32 width, u32 height, gpu::TextureFormat format) noexcept {
  // (the key's format: a value no GX copy format takes, one for each surface format, so a target's texture and a converted copy
  // at the same destination are never taken for each other, and a format change makes a new one)
  const GXState::CopyTextureKey key{.dest = dest, .width = width, .height = height,
                                    .format = static_cast<GXTexFmt>(0x10000u | static_cast<u32>(format))};
  auto* copy = s_copyCache.pin(key);
  auto& current = s_copiesAt[key.dest];
  if (current && current.key != key) {
    s_copyCache.unpin(current.key);
  }
  if (copy) {
    ++s_stats.copyCacheHits;
  } else {
    auto handle = gfx::new_render_texture(width, height, GX_TF_RGBA8, "Target Texture", format);
    const uint64_t bytes = texture_handle_size(handle);
    copy = &s_copyCache.insert_pinned(key, {.handle = std::move(handle), .key = key}, bytes);
    ++s_stats.copyCacheMisses;
  }
  ++copy->revision;
  current = *copy;
  update_cache_stats();
  invalidate_bindings_kept_learned();
  copyat::at(key.dest);  // (the address names this copy now)
  return current;
}

size_t texture_source_size(u32 format, u32 width, u32 height, u32 mipCount) noexcept {
  if (width == 0 || height == 0 || mipCount == 0) {
    return 0;
  }

  uint64_t total = 0;
  for (u32 mip = 0; mip < mipCount; ++mip) {
    const uint64_t mipWidth = std::max(width >> mip, 1u);
    const uint64_t mipHeight = std::max(height >> mip, 1u);
    switch (format) {
    case GX_TF_R8_PC:
      total += mipWidth * mipHeight;
      break;
    case GX_TF_RG8_PC:
      total += mipWidth * mipHeight * 2;
      break;
    case GX_TF_RGBA8_PC:
      total += mipWidth * mipHeight * 4;
      break;
    case GX_TF_BC1_PC:
      total += div_ceil(static_cast<u32>(mipWidth), 4) * div_ceil(static_cast<u32>(mipHeight), 4) * 8;
      break;
    case GX_TF_I4:
    case GX_TF_C4:
    case GX_TF_CMPR:
      total += div_ceil(static_cast<u32>(mipWidth), 8) * div_ceil(static_cast<u32>(mipHeight), 8) * 32;
      break;
    case GX_TF_I8:
    case GX_TF_IA4:
    case GX_TF_C8:
      total += div_ceil(static_cast<u32>(mipWidth), 8) * div_ceil(static_cast<u32>(mipHeight), 4) * 32;
      break;
    case GX_TF_IA8:
    case GX_TF_RGB565:
    case GX_TF_RGB5A3:
    case GX_TF_C14X2:
      total += div_ceil(static_cast<u32>(mipWidth), 4) * div_ceil(static_cast<u32>(mipHeight), 4) * 32;
      break;
    case GX_TF_RGBA8:
      total += div_ceil(static_cast<u32>(mipWidth), 4) * div_ceil(static_cast<u32>(mipHeight), 4) * 64;
      break;
    default:
      return 0;
    }
  }
  CHECK(total <= SIZE_MAX, "texture source size overflow");
  return static_cast<size_t>(total);
}

size_t tlut_source_size(u16 numEntries) noexcept { return static_cast<size_t>(numEntries) * sizeof(u16); }

void invalidate_bindings() noexcept {
  s_learnInvalidations.fetch_add(1, std::memory_order_release);
  s_pendingInvalidations.fetch_add(1, std::memory_order_release);
}
// (an EFB copy made or evicted, a TLUT object changed: a learned bind checks copies at its address itself and is never a palette)
void invalidate_bindings_kept_learned() noexcept { s_pendingInvalidations.fetch_add(1, std::memory_order_release); }

uint64_t current_bind_generation() noexcept {
  apply_pending_invalidations();
  return s_bindGeneration;
}

void invalidate_replacement(uint64_t replacementId) noexcept {
  const auto users = s_replacementUsers.find(replacementId);
  if (users == s_replacementUsers.end()) {
    return;
  }

  auto texObjIds = std::move(users->second);
  s_replacementUsers.erase(users);
  for (const u32 texObjId : texObjIds) {
    const auto it = s_textureObjectCaches.find(texObjId);
    if (it == s_textureObjectCaches.end()) {
      continue;
    }
    const CachedTextureEntry entry = it->second;
    s_textureObjectCaches.erase(it);
    clear_texture_dependency(texObjId, entry.tlutObjId, 0);
  }
}

// the last static resolve's content key (ok: its handle the content cache's own for it; render1-vk78: what makes a bind keepable,
// byid::bind_of) or an object-cache hit (no hash: the cached handle, whatever the bytes now)
TextureContentKey g_lastResolveKey{};
bool g_lastResolveKeyOk = false, g_lastResolveObjHit = false;
gfx::TextureHandle resolve_static_texture(const GXTexObj_& obj, u32 guestPhys) {
  g_lastResolveKeyOk = false, g_lastResolveObjHit = false;

  if (obj.texObjId != 0) {
    if (const auto it = s_textureObjectCaches.find(obj.texObjId); it != s_textureObjectCaches.end()) {
      auto& entry = it->second;
      if (entry.handle && entry.texDataVersion == obj.texDataVersion && entry.tlutObjId == 0) {
        entry.lastUsedFrame = s_frameCount;
        ++s_stats.objectHits;
        g_lastResolveObjHit = true;
        return entry.handle;
      }
    }
  }

  gfx::TextureHandle handle;
  uint64_t replacementId = 0;
  std::optional<TextureKeys> keys;
  if (!use_replacement(gfx::texture_replacement::find_pointer_replacement(obj), handle, replacementId)) {
    // (Dolphin's names only for the game's own textures, read from main memory: never the host's own drawing's, which
    // has no guest address and which no Dolphin pack can name)
    const bool buildSourceKey =
        (guestPhys != texwrite::NoGuest && gfx::texture_replacement::should_build_source_key()) || BuildSourceKeyForDebug;
    keys = hash_texture_source(obj, nullptr, buildSourceKey, guestPhys);
    if (keys->sourceKey.has_value() && guestPhys != texwrite::NoGuest) {
      use_replacement(gfx::texture_replacement::find_source_replacement(obj, *keys->sourceKey), handle, replacementId);
    }
  }
  if (!handle) {
    if (!keys.has_value()) {
      keys = hash_texture_source(obj, nullptr, BuildSourceKeyForDebug, guestPhys);
    }
    handle = find_content_texture(keys->contentKey);
    if (!handle) {
#if DEBUG
      const auto name = gfx::texture_replacement::build_texture_replacement_name(*keys->sourceKey);
      const auto nameStr = name.c_str();
#else
      const auto nameStr = "GX Static Texture";
#endif
      const size_t sourceBytes = texture_source_size(obj.format(), obj.width(), obj.height(), obj.mip_count());
      handle = gfx::new_static_texture_2d(obj.width(), obj.height(), obj.mip_count(), obj.format(),
                                          {static_cast<const uint8_t*>(obj.data), sourceBytes}, false, nameStr);
      ++s_stats.misses;
      s_stats.uploadBytes += texture_handle_size(handle);
      cache_content_texture(std::move(keys->contentKey), handle);
    }
  }
  if (keys.has_value() && replacementId == 0) {
    g_lastResolveKey = keys->contentKey;
    g_lastResolveKeyOk = true;
  }
  if (!obj.no_cache()) {
    store_cached_texture(obj, handle, 0, 0, replacementId);
  }
  return handle;
}

uint64_t s_prepared = 0, s_preparedThere = 0, s_preparedSkipped = 0;

void prepare_static_texture(const void* texels, u32 size, u32 mode0, u32 mode1, u32 image0, u32 image3) noexcept {
  const bool timed = gfx::stagelog::on();
  const auto start = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  GXTexObj_ obj;
  obj.mode0 = mode0;
  obj.mode1 = mode1;
  obj.image0 = image0;
  obj.image3 = image3;
  // as recomp::resolve_texture_data makes a draw's (its mips' rule, its byte count), with the texels given
  const u32 bytes = recomp::texture_byte_size(obj);
  // (with texture packs on, the same is made ahead AND the texture's replacement, if a pack has one, is read and decoded
  // ahead on the texture workers: texture_replacement.hpp prefetch; the texture drawn first is the game's until it is in)
  const bool packs = gfx::texture_replacement::should_build_source_key();
  if (texels == nullptr || bytes == 0 || size < bytes || is_palette_format(obj.format())) {
    ++s_preparedSkipped;
  } else {
    obj.data = texels;
    obj.flags = 0x80;
    if (GXTexObj_::get_bits(mode0, 3, 5) == 1 || GXTexObj_::get_bits(mode0, 3, 5) == 2 ||
        GXTexObj_::get_bits(mode0, 3, 5) == 5 || GXTexObj_::get_bits(mode0, 3, 5) == 6) {
      obj.flags |= 1u;
    }
    const size_t sourceBytes = texture_source_size(obj.format(), obj.width(), obj.height(), obj.mip_count());
    std::optional<TextureKeys> keys;
    if (sourceBytes != 0 && sourceBytes <= size) {
      // (no guest address: the texels are not main memory's now, so no hash of an address is kept for them)
      keys = hash_texture_source(obj, nullptr, packs, texwrite::NoGuest);
      if (packs && keys->sourceKey.has_value()) {
        gfx::texture_replacement::prefetch(*keys->sourceKey);
      }
    }
    if (!keys.has_value()) {
      ++s_preparedSkipped;
    } else if (find_content_texture(keys->contentKey)) {
      ++s_preparedThere;
    } else {
      auto handle = gfx::new_static_texture_2d(obj.width(), obj.height(), obj.mip_count(), obj.format(),
                                               {static_cast<const uint8_t*>(texels), sourceBytes}, false,
                                               "GX Static Texture (made ahead)");
      ++s_stats.misses;
      s_stats.uploadBytes += texture_handle_size(handle);
      cache_content_texture(std::move(keys->contentKey), handle);
      ++s_prepared;
    }
  }
  if (timed) {
    texwrite::s_prepareSum.ns += static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
    ++texwrite::s_prepareSum.n;
  }
}

gfx::TextureHandle resolve_static_palette_texture(const GXTexObj_& obj, const GXTlutObj_& tlut, u32 guestPhys) {
  g_lastResolveKeyOk = false, g_lastResolveObjHit = false;

  if (obj.texObjId != 0) {
    if (const auto it = s_textureObjectCaches.find(obj.texObjId); it != s_textureObjectCaches.end()) {
      auto& entry = it->second;
      if (entry.handle && entry.texDataVersion == obj.texDataVersion && entry.tlutObjId == tlut.tlutObjId &&
          entry.tlutDataVersion == tlut.tlutDataVersion) {
        entry.lastUsedFrame = s_frameCount;
        if (auto tlutIt = s_tlutObjectCaches.find(tlut.tlutObjId); tlutIt != s_tlutObjectCaches.end()) {
          tlutIt->second.lastUsedFrame = s_frameCount;
        }
        ++s_stats.objectHits;
        g_lastResolveObjHit = true;
        return entry.handle;
      }
    }
  }

  gfx::TextureHandle handle;
  uint64_t replacementId = 0;
  std::optional<TextureKeys> keys;
  if (!use_replacement(gfx::texture_replacement::find_pointer_replacement(obj), handle, replacementId)) {
    keys = hash_texture_source(obj, &tlut,
                               guestPhys != texwrite::NoGuest && gfx::texture_replacement::should_build_source_key(),
                               guestPhys);
    if (keys->sourceKey.has_value()) {
      use_replacement(gfx::texture_replacement::find_source_replacement(obj, *keys->sourceKey, &tlut), handle,
                      replacementId);
    }
  }
  if (!handle) {
    if (!keys.has_value()) {
      keys = hash_texture_source(obj, &tlut, false, guestPhys);
    }
    handle = find_content_texture(keys->contentKey);
    if (!handle) {
      const size_t textureBytes = texture_source_size(obj.format(), obj.width(), obj.height(), obj.mip_count());
      const size_t tlutBytes = tlut_source_size(tlut.numEntries);
      auto converted = gfx::convert_texture_palette(obj.format(), obj.width(), obj.height(), obj.mip_count(),
                                                    {static_cast<const u8*>(obj.data), textureBytes}, tlut.format,
                                                    tlut.numEntries, {static_cast<const u8*>(tlut.data), tlutBytes});
      if (converted.data.empty()) {
        return {};
      }
      handle = gfx::new_static_texture_2d(obj.width(), obj.height(), obj.mip_count(), GX_TF_RGBA8_PC,
                                          {converted.data.data(), converted.data.size()}, false,
                                          "GX Static Palette Texture");
      handle->hasArbitraryMips = converted.hasArbitraryMips;
      ++s_stats.misses;
      s_stats.uploadBytes += texture_handle_size(handle);
      cache_content_texture(std::move(keys->contentKey), handle);
    }
  }
  if (keys.has_value() && replacementId == 0) {
    g_lastResolveKey = keys->contentKey;
    g_lastResolveKeyOk = true;
  }
  if (!obj.no_cache() && !tlut.no_cache()) {
    store_cached_texture(obj, handle, tlut.tlutObjId, tlut.tlutDataVersion, replacementId);
  }
  return handle;
}

void end_frame() noexcept {
  end_raw_texture_generation();
  texture_resolve_frame();
  texwrite::end_frame();
  const auto streamingStats = gfx::texture_replacement::process_streaming();
  s_stats.pendingLoads = streamingStats.pendingLoads;
  s_stats.publishes = streamingStats.publishes;
  s_stats.publishBytes = streamingStats.publishBytes;

  s_stats = {};
  s_stats.pendingLoads = streamingStats.pendingLoads;
  s_stats.publishes = streamingStats.publishes;
  s_stats.publishBytes = streamingStats.publishBytes;
  ++s_frameCount;
  apply_pending_invalidations();
  sweep_object_caches();
  s_copyCache.end_frame();
  s_contentCache.end_frame();
  update_cache_stats();
}

void shutdown() noexcept {
  if (s_prepared + s_preparedThere + s_preparedSkipped != 0) {
    std::fprintf(stderr, "[aurora] textures made ahead (GX_AURORA_PREPARE_TEXTURE): %llu made, %llu already cached, %llu left out\n",
                 static_cast<unsigned long long>(s_prepared), static_cast<unsigned long long>(s_preparedThere),
                 static_cast<unsigned long long>(s_preparedSkipped));
  }
  if (s_sourceKeysMade != 0) {
    std::fprintf(stderr, "[aurora] texture packs: %llu textures named as Dolphin names them (%.1f MB hashed, %.1f ms on Aurora's thread)\n",
                 static_cast<unsigned long long>(s_sourceKeysMade), static_cast<double>(s_sourceKeyBytes) / 1048576.0,
                 static_cast<double>(s_sourceKeyNs) / 1e6);
  }
  s_sourceKeysMade = s_sourceKeyBytes = s_sourceKeyNs = 0;
  texwrite::reset();
  clear_copy_texture_cache();
  s_copyCache.set_budget(gfx::RenderTextureCacheLimits.bytes);
  s_textureObjectCaches.clear();
  s_tlutObjectCaches.clear();
  s_replacementUsers.clear();
  s_contentCache.clear();
  s_sourceKeyCache.clear();
  s_contentCache.set_budget(ContentCacheBudgetBytes);
  s_frameCount = 0;
  s_bindGeneration = 1;
  s_pendingInvalidations.store(0, std::memory_order_release);
  s_pendingCacheClears.store(0, std::memory_order_release);
  s_stats = {};
}

void set_content_cache_budget_for_testing(uint64_t bytes) noexcept {
  s_contentCache.set_budget(bytes);
  update_cache_stats();
}

void set_copy_cache_budget_for_testing(uint64_t bytes) noexcept {
  s_copyCache.set_budget(bytes);
  update_cache_stats();
}
} // namespace texture

void clear_copy_texture_cache() noexcept {
  release_xfb_copy();
  s_copiesAt.clear();
  s_copyCache.clear();
  update_cache_stats();
  texture::invalidate_bindings();
}

void clear_static_texture_cache() noexcept { s_pendingCacheClears.fetch_add(1, std::memory_order_release); }

static size_t s_ramSize = 0;  // (move_copy_textures': the main memory's size, for drop_copy_textures)
void move_copy_textures(const void* from, size_t size, const void* to) noexcept {
  const auto* lo = static_cast<const u8*>(from);
  const bool keep = g_layerKeepCopies;  // (a live cut: the outgoing race's layer reads its own copies at its own keys)
  g_layerKeepCopies = false;
  s_ramSize = size;
  absl::flat_hash_map<const void*, GXState::CopyTextureRef> moved;
  moved.reserve(s_copiesAt.size() * (keep ? 2 : 1));  // (STEP F, nogx4t: texture.cpp's own table of copies is the only one)
  for (auto& [dest, ref] : s_copiesAt) {
    const auto* d = static_cast<const u8*>(dest);
    const bool in = from != nullptr && d >= lo && static_cast<size_t>(d - lo) < size;
    if (in && keep) {
      moved[dest] = ref;
    }
    moved[in ? static_cast<const void*>(static_cast<const u8*>(to) + (d - lo)) : dest] = std::move(ref);
  }
  s_copiesAt = std::move(moved);
  texture::invalidate_bindings();
}

void drop_copy_textures(const void* ram) noexcept {
  if (ram == nullptr || s_ramSize == 0) {
    return;
  }
  const auto* lo = static_cast<const u8*>(ram);
  for (auto it = s_copiesAt.begin(); it != s_copiesAt.end();) {
    const auto* d = static_cast<const u8*>(it->first);
    if (d >= lo && static_cast<size_t>(d - lo) < s_ramSize) {
      s_copiesAt.erase(it++);
    } else {
      ++it;
    }
  }
  s_copyCache.erase_if([&](const auto& key) {
    const auto* d = static_cast<const u8*>(key.dest);
    return d >= lo && static_cast<size_t>(d - lo) < s_ramSize;
  });
  update_cache_stats();
  texture::invalidate_bindings();
}

void evict_copy_texture(const void* dest) noexcept {
  copyat::at(dest);  // (what was bound to the copy at that address binds again)
  s_copiesAt.erase(dest);
  s_copyCache.erase_if([&](const auto& key) { return key.dest == dest; });
  update_cache_stats();
  texture::invalidate_bindings_kept_learned();
}

// AURORA_PART_STATS (a measure, texture_resolve_line): what the resolves of sampled slots were, and of the full ones how
// many a memo with more entries would have taken: the same registers seen before in this raw generation, or in the frame
// before (by the registers alone: what a memo kept across frames would still have to check)
namespace rstats {
u64 slots = 0, bound = 0, rawHit = 0, full = 0, fullRaw = 0, seenGen = 0, seenFrameBefore = 0, copies = 0, palettes = 0;
absl::flat_hash_set<u64> g_gen, g_frame, g_frameBefore;
u64 g_genAt = 0;
}  // namespace rstats
void texture_resolve_line(double frames) noexcept {
  using namespace rstats;
  const double n = std::max(frames, 1.0);
  std::fprintf(stderr, "[texres] a frame %.1f sampled slots: bound already %.1f, raw memo %.1f, resolved %.1f (raw %.1f: copies %.1f, "
               "palettes %.1f); of the raw ones resolved, the same registers seen before in the generation %.1f, in the frame "
               "before %.1f\n", slots / n, bound / n, rawHit / n, full / n, fullRaw / n, copies / n, palettes / n, seenGen / n,
               seenFrameBefore / n);
  slots = bound = rawHit = full = fullRaw = seenGen = seenFrameBefore = copies = palettes = 0;
}
void texture_resolve_frame() noexcept {
  byid::line();
  byid::gone_line();
  layerrec::line();
  std::swap(rstats::g_frame, rstats::g_frameBefore);
  rstats::g_frame.clear();
}

// ---- (tex1, fzr2/CUTOUT.md M3) THE RESOLVE BY ID: AURORA_FZR_TEX_BY_ID=1 (off by default; needs the TEXTURE record's feed:
// AURORA_FZR_REC_WIDE / _VERIFY / _DRAW and the ids in the stream). A sampled map's texture is resolved from the draw's TEXTURE
// record (rec::textures_for: the registers the reader saw, the upload's address, size, format, levels and palette), never from
// the GX path's loaded slots, its TLUT slots or its copy table: the texels through the guest address of the record's address,
// the palette through its own source (recomp::resolve_tlut_at), a copy at the address from texture.cpp's own table of copies
// (s_copiesAt); then the same content-keyed caches as the GX path (the same handle for the same texels). Kept by the record's
// `resolved` (id + content): a CPU write told into the texels or the palette (texwrite's / rec's op 5) moves the content
// serial, a palette load into the TMEM place moves the id (its serial), a copy into the address moves the id (the copy's
// serial): a new texture, never a stale one. The memo holds only while the host tells every write (texwrite mode 1) and
// no invalidation of the binds came (cache clears, packs, replacements). WHERE THE RECORD CANNOT STAND (counted by why, the
// GX path's resolve as before): another layer (no records), a list call's inner draw or a host packet (the record is the
// entry state), no row, a map the row lacks, no guest memory at the address (a host texture: GX_AURORA_LOAD_TEXOBJ is not in
// the record: ASKED of rec8). =2: THE CHECK: both, the GX path's kept, each by-id bind compared ([tex-id] line, 300 frames).
// =3: THE AUDIT: both, compared as =2, the by-id bind kept (what =1 draws, with the GX path's memos as they would be)
namespace byid {
enum Why : u32 { WTaken, WLayer, WNoRecord, WKind, WNoRow, WNoMap, WNoData, WNoTlut, WListWrites, WWhys };
// STEP F (nogx4t, CUTOUT F): THE RECORD IS THE ONLY SOURCE. A sampled map the draw's TEXTURE record cannot give (another layer,
// no record, an entry state that writes textures inside, no row, a map the row lacks, no texels, no palette: g_why says which)
// gets the record's default, NO texture (an empty bind), counted here by where it was asked: the resolve (resolve_sampled_textures)
// and a draw route (bind_by_id). texture_of's misses (raw_bind_of: a memo's answer, the caller gives the draw back) are counted
// apart, never drawn from. The line every 300 frames: PASS on 0
// maps without their texture, else a FAILURE line (never a silent fallback)
enum Gone : u32 { GResolve, GRoute, GOf, GGones };
uint64_t g_gone[GGones] = {}, g_goneAll = 0, g_goneFrames = 0;
u32 g_askMap = ~0u;  // (nogx6t) the map being asked (bind_by_id's, the resolve's loop): the miss's line names it
void gone_detail(Gone where) noexcept;  // (nogx6t, below draw_rows)
// (main 13:5x, nogx4) every miss also reports through THE FALLBACKS' ONE COUNT (rec::fallback): a FAILURE
void gone(Gone where) noexcept {
  static const char* const kWho[GGones] = {"texture.cpp resolve (no texture from the record)", "texture.cpp bind_by_id (a draw route)",
                                           "texture.cpp texture_of (no record standing)"};
  ++g_gone[where];
  gone_detail(where);
  fzr::rec::fallback(kWho[where], fzr::rec::kNoRow);
}
void gone_line() noexcept {
  if (!fzr::partstats_on() || ++g_goneFrames % 300 != 0)  // (render1-vk77, E9: the stats switch)
    return;
  const uint64_t miss = g_gone[GResolve] + g_gone[GRoute];
  g_goneAll += miss;
  std::fprintf(stderr, "[tex-gone] NO_GX textures: %s a frame %.1f sampled maps with no texture from the record (the resolve %.1f, a draw route %.1f; "
                 "so far %llu); texture_of with no record standing %.1f (given back, not drawn)\n",
                 miss == 0 ? "PASS" : "FAILURE", miss / 300.0, g_gone[GResolve] / 300.0, g_gone[GRoute] / 300.0,
                 (unsigned long long)g_goneAll, g_gone[GOf] / 300.0);
  std::fill(std::begin(g_gone), std::end(g_gone), 0);
}
uint64_t g_why[WWhys] = {}, g_memoHits = 0, g_memoStores = 0, g_copies = 0, g_routes = 0;
uint64_t g_checked = 0, g_differ = 0, g_differHandle = 0, g_differRegs = 0, g_differDyn = 0, g_differAll = 0, g_frames = 0;
// (tex2) THE SIDE EFFECTS' INSTRUMENT (with AURORA_FZR_TEX_BY_ID, counted only then): texture_of's answers (raw_bind_of) by
// how they were found, the learned binds' proofs (use_raw_slot's codes, learn_raw_slot), and at =3 the by-id bind and the slot memo
// =1 would leave against the GX path's, field by field ([tex2] line, 300 frames)
enum Side : u32 { RCalls, RById, RStands, RMemo, RMemoStands, RTexmemo, RTexmemoStands, RNone, RNoneStands, REarly, RSides };
uint64_t g_hostTaken = 0;  // (pages1) host maps resolved from their record a frame (the [tex3] line)
uint64_t g_hostPaletted = 0;  // (rec13) of them paletted (their palette from the record: the map's guest load or LOAD_TLUT's slot)
uint64_t g_side[RSides] = {}, g_use[8] = {}, g_learn[2] = {}, g_field[16] = {}, g_fieldN = 0, g_lTaken = 0, g_lChecked = 0, g_lDiffer = 0;
// the GX path's form of a register: its BP number in the top byte (bp_tex), the record's 24 bits below
inline u32 reg_of(u32 map, u32 at, u32 value) noexcept { return ((map < 4 ? 0x80u : 0xA0u) + at + (map & 3u)) << 24 | (value & 0xFFFFFFu); }
// the record's map as the GX path's raw slot holds it (bp_tex + mark_recomp_texture_metadata), its texels resolved
GXTexObj_ obj_of(const fzr::rec::TexRecord& t) noexcept {
  GXTexObj_ obj{};
  obj.mode0 = reg_of(t.map, 0x00, t.mode0), obj.mode1 = reg_of(t.map, 0x04, t.mode1);
  obj.image0 = reg_of(t.map, 0x08, t.image0), obj.image3 = reg_of(t.map, 0x14, t.image3);
  obj.flags = 0x80;
  return obj;
}
// (render1-vk133) `at`: the texels' host address the copies are known by (arithmetic only: never read); obj.data the texels given
gfx::TextureHandle resolve_of(GXTexObj_& obj, const fzr::rec::TexRecord& t, bool& noTlut, GXTlutObj_& tlut, bool& atCopy, const void* at) noexcept {
  const u32 guestPhys = texwrite::NoGuest;  // (render1-vk133: given texels are hashed as given, never memoised by an address)
  const auto copyIt = s_copiesAt.find(at);
  const GXState::CopyTextureRef* copyRef = copyIt != s_copiesAt.end() ? &copyIt->second : nullptr;
  g_copies += copyRef != nullptr;
  atCopy = copyRef != nullptr;
  gfx::TextureHandle handle;
  if (is_palette_format(obj.format())) {
    // (its own TLUT-cache names: 0x40000000 | the TMEM place, the load's serial: never the GX path's numbering)
    if (!recomp::resolve_tlut_at(t.tlutSrc, t.tlutCount, t.tlutFormat, 0x40000000u | (t.palette & 0x3FFu),
                                 static_cast<u32>(t.tlutSerial ^ t.tlutSerial >> 32), &tlut)) {
      noTlut = true;
      return {};
    }
    if (copyRef != nullptr) {
      handle = resolve_dynamic_palette_texture(obj, *copyRef, tlut);
    } else {
      handle = texture::resolve_static_palette_texture(obj, tlut, guestPhys);
    }
  } else if (copyRef != nullptr) {
    handle = copyRef->handle;
  } else {
    handle = texture::resolve_static_texture(obj, guestPhys);
  }
  return handle;
}
// a sampled map's bind from the record; false: the record cannot stand for it (why counted). (render1-vk133) A guest map's texels are
// THE ONES GIVEN (texture.hpp bind_given: `base` the memory the copies are known in, null the shown race's; `texels` / `given` the
// renderer's own copy): never read from game memory here
const void* g_givenTexels = nullptr;
u32 g_givenBytes = 0;
const void* g_givenBase = nullptr;
bool bind_of(const fzr::rec::TexRecord& t, gfx::TextureBind& out) noexcept {
  // (pages1) A HOST TEXTURE's row (rec10's TexRecord::host: GX_AURORA_LOAD_TEXOBJ after the map's registers): the map as the GX
  // path's LOAD_TEXOBJ makes its slot (command_processor.cpp: the host's pointer, size, format, palette, mips, id, version; the
  // registers as written), then the GX path's own resolve of such a slot (the copy named by the pointer, else the texels, no guest
  // address). Not memoised (an id 0 is read at each draw). (rec13) A PALETTED one takes its palette as the GX path's resolve does:
  // an id 0 first the map's own guest palette (the row's palette load: the GX path's recomp::resolve_texture_tlut), else the host
  // palette of its LOAD_TLUT slot (TexRecord::hostTlut*: the GX path's loaded TLUT slot with data); none: WNoTlut, as a guest row
  if (t.host != 0) {
    GXTexObj_ obj = obj_of(t);
    obj.data = reinterpret_cast<const void*>(static_cast<uintptr_t>(t.hostAddress));
    obj.mWidth = t.hostWidth, obj.mHeight = t.hostHeight, obj.mFormat = t.hostFormat;
    obj.tlut = static_cast<GXTlut>(t.hostTlut);
    obj.flags = t.hostFlags != 0 ? 1u : 0u;  // (LOAD_TEXOBJ: the no-cache flag reset, bit 0 the mips)
    obj.texObjId = t.hostId, obj.texDataVersion = t.hostVersion;
    gfx::TextureHandle handle;
    const auto it = s_copiesAt.find(obj.data);
    if (is_palette_format(static_cast<GXTexFmt>(t.hostFormat))) {
      GXTlutObj_ tlut{};
      bool have = t.hostId == 0 && t.tlutCount != 0 &&
                  recomp::resolve_tlut_at(t.tlutSrc, t.tlutCount, t.tlutFormat, 0x40000000u | (t.palette & 0x3FFu),
                                          static_cast<u32>(t.tlutSerial ^ t.tlutSerial >> 32), &tlut);
      if (!have && t.hostTlutLoaded != 0) {
        tlut = GXTlutObj_{};
        tlut.data = reinterpret_cast<const void*>(static_cast<uintptr_t>(t.hostTlutAddress));
        tlut.format = static_cast<GXTlutFmt>(t.hostTlutFormat);
        tlut.numEntries = static_cast<u16>(t.hostTlutEntries);
        tlut.tlutObjId = t.hostTlutId, tlut.tlutDataVersion = t.hostTlutVersion;
        have = true;
      }
      if (!have)
        return ++g_why[WNoTlut], false;
      if (it != s_copiesAt.end()) {
        ++g_copies;
        handle = resolve_dynamic_palette_texture(obj, it->second, tlut);
      } else if (obj.has_data()) {
        handle = texture::resolve_static_palette_texture(obj, tlut, texwrite::NoGuest);
      }
      ++g_hostPaletted;
    } else if (it != s_copiesAt.end()) {
      ++g_copies;
      handle = it->second.handle;
    } else {
      handle = texture::resolve_static_texture(obj, texwrite::NoGuest);
    }
    ++g_hostTaken;
    obj.mFormat = resolved_format_for_handle(handle);
    out = gfx::TextureBind{obj, std::move(handle), s_bindGeneration};
    return true;
  }
  GXTexObj_ obj = obj_of(t);
  const auto* mem = static_cast<const uint8_t*>(g_givenBase != nullptr ? g_givenBase : recomp::ram());
  const void* at = mem != nullptr && t.address < texwrite::SpanBytes ? mem + t.address : nullptr;  // (the copies' key: never read)
  bool noTlut = false, atCopy = at != nullptr && s_copiesAt.contains(at);
  if (!atCopy) {
    const u32 bytes = recomp::texture_byte_size(obj);
    if (g_givenTexels == nullptr || bytes == 0 || g_givenBytes < bytes) {
      ++g_why[WNoData];
      return false;
    }
    obj.data = g_givenTexels;
    obj.texObjId = 0, obj.texDataVersion = 0;
    if (recomp::retail_mips(obj))
      obj.flags |= 1u;
    obj.set_no_cache(true);
  }
  GXTlutObj_ tlut{};
  gfx::TextureHandle handle = resolve_of(obj, t, noTlut, tlut, atCopy, at);
  if (noTlut) {
    ++g_why[WNoTlut];
    return false;
  }
  obj.mFormat = resolved_format_for_handle(handle);
  out = gfx::TextureBind{obj, std::move(handle), s_bindGeneration};
  return true;
}
// THE DRAW'S TEXTURE RECORD, if it stands for the draw being resolved: layer 0 (another layer's bytes make no records), the
// newest record a draw's own (kind 0: a list call's inner draws and a host packet's share an entry state), its row there
// (rec14) A RECORD IN ANOTHER LAYER: every view's writer makes its own records, TEXTURE rows with them, and the reader announces
// the writer whose bytes follow (op 7): in a layer's bytes record_newest() is that writer's own. So a record stands in any layer
// whose writer was announced (rec::writer_now() != 0); in a layer with none announced the newest record is the shown stream's:
// refused (WLayer). One rule for every layer; nothing names a view
uint64_t g_layerTaken = 0;  // (rec14) maps of a draw in a layer > 0 resolved from its record (the [tex-id] line)
bool g_inner = false;     // (=2: the resolve's own check of the map: no second check inside)
uint64_t g_routeChecked = 0;
uint64_t g_listChecked = 0, g_listDiffer = 0;
// (tex2, on rec9's FZR_REC_LIST_WRITES_TEXTURES) A LIST CALL'S INNER DRAWS take the call's TEXTURES row (the entry state) when
// the record says the list writes no texture register inside (BP 0x64 / 0x65 / 0x80-0xBB: the reader's dlc_scan); a list that
// does: the GX path's resolve (counted: "a list that writes textures inside"). AURORA_FZR_TEX_BY_ID_LISTS=1 (off by default: NOT
// byte-equal yet: tex2's =2 run s8 on LC, 1045.5 inner-draw maps a frame checked, 4543 differed in 300 frames with the flag never set)
bool lists_on() noexcept {
  return true;  // (STEP F, nogx4t: a list call's entry state stands for its inner draws: the record is the only source)
}
// (tex3) A HOST TEXTURE's row (GX_AURORA_LOAD_TEXOBJ: TexRecord::host, rec10's ask 3): (pages1) resolved by bind_of as the GX
// path's LOAD_TEXOBJ slot; (rec13) a paletted one too, its palette in the record (GX_AURORA_LOAD_TLUT: TexRecord::hostTlut*):
// no row is left to the GX path for being a host's (g_hostRows stays the [tex3] line's "left" count: 0 by construction)
uint64_t g_hostRows = 0;
// (nogx6t) THE MISS'S LINE: the first 24 maps with no texture from the record, each with where it was asked, why (the reasons
// counted since the miss before), the map, the layer and writer, the newest record (kind, op, serial, list, form, its texture
// set and where that set's row stands: the table, the previous table, neither), the rows the record has. An instrument: it
// changes nothing drawn
uint64_t g_whySnap[WWhys] = {}, g_detailN = 0;
void gone_detail(Gone where) noexcept {
  static const char* const kWhere[GGones] = {"the resolve", "a draw route (bind_by_id)", "texture_of"};
  static const char* const kWhy[WWhys] = {"taken", "another layer", "no record", "a list's or host packet's", "no row", "a map the row lacks",
                                          "no guest texels", "no palette", "a list that writes textures inside"};
  char whys[256];
  int at = 0;
  whys[0] = 0;
  for (u32 w = 1; w < WWhys; ++w)
    if (g_why[w] != g_whySnap[w] && at < static_cast<int>(sizeof whys) - 48)
      at += std::snprintf(whys + at, sizeof whys - at, "%s%s %llu", at != 0 ? ", " : "", kWhy[w], (unsigned long long)(g_why[w] - g_whySnap[w]));
  std::copy(std::begin(g_why), std::end(g_why), std::begin(g_whySnap));
  if (g_detailN++ >= 24)
    return;
  std::fprintf(stderr, "[tex-gone] (nogx6t) MISS %llu at %s (stream frame %llu): map %u, why: %s; layer %u\n",
               (unsigned long long)g_detailN, kWhere[where], (unsigned long long)fzr::stream_frame(), g_askMap, at != 0 ? whys : "none counted",
               layerrec::now());
}
// (tex3, step 1: THE SPLIT RUN, rec10 10:5x) at a list check (=2, a list call's record): splits (a) the GX path draws the list's
// inner draws with state it holds (a retained / by-number list) from (b) the record compared is not the call's (record_newest moved
// or stale). Counted by where the resolve runs: inside a stored list's expansion (gx_reads' KListCall depth, AURORA_GX_READS=1) or
// not (a retained list's mesh draw, or no list at all: a stale record), and by the n-th resolve under the same record; the first
// differences print the record's serial / kind / list number, the depth, and the GX path's mode0 register beside its slot's mode0.
// An instrument only (=2 runs): nothing drawn changes.
uint64_t g_splitChk[2] = {}, g_splitDiff[2] = {}, g_splitMode0[2] = {}, g_splitBpSlot = 0, g_splitNth[4] = {};
uint32_t g_splitSerial = 0, g_splitN = 0;
uint8_t g_splitKind = 0xFF;
void split_line(double n) noexcept {
  std::fprintf(stderr, "[tex3] split (a list call's record at its inner draws, a frame): in a stored list's expansion checked %.1f differed %.1f "
               "(mode0 %.1f); outside one (a retained mesh draw or no list) checked %.1f differed %.1f (mode0 %.1f); GX register != slot %.1f; "
               "differed at the record's resolve 1 / 2-4 / 5-32 / later: %.1f %.1f %.1f %.1f\n",
               g_splitChk[1] / n, g_splitDiff[1] / n, g_splitMode0[1] / n, g_splitChk[0] / n, g_splitDiff[0] / n, g_splitMode0[0] / n,
               g_splitBpSlot / n, g_splitNth[0] / n, g_splitNth[1] / n, g_splitNth[2] / n, g_splitNth[3] / n);
  g_splitChk[0] = g_splitChk[1] = g_splitDiff[0] = g_splitDiff[1] = g_splitMode0[0] = g_splitMode0[1] = g_splitBpSlot = 0;
  std::fill(std::begin(g_splitNth), std::end(g_splitNth), 0);
}
bool same_texture(const gfx::TextureBind& a, const gfx::TextureBind& b, bool& regs) noexcept {
  const auto& x = a.texObj;
  const auto& y = b.texObj;
  regs = (x.mode0 & 0xFFFFFFu) != (y.mode0 & 0xFFFFFFu) || (x.mode1 & 0xFFFFFFu) != (y.mode1 & 0xFFFFFFu) ||
         (x.image0 & 0xFFFFFFu) != (y.image0 & 0xFFFFFFu) || (x.image3 & 0xFFFFFFu) != (y.image3 & 0xFFFFFFu) || x.data != y.data ||
         x.mFormat != y.mFormat;
  return !regs && a.ref.get() == b.ref.get();
}
void line() noexcept {
  if (!fzr::partstats_on() || ++g_frames % 300 != 0)  // (render1-vk77, E9: the stats switch)
    return;
  const double n = 300.0;
  std::fprintf(stderr,
               "[tex-id] (tex1) resolve by id (%s): a frame %.1f maps from the TEXTURE record (%.1f for a draw route; memo %.1f, stored %.1f, at a copy %.1f); "
               "by the GX path's state %.1f (another layer %.1f, no record %.1f, a list's or host packet's %.1f, a list that writes textures inside %.1f, no row %.1f, a map the row "
               "lacks %.1f, no guest texels %.1f, no palette %.1f); checked %.1f (%.1f at a draw route): differed %llu (the texture %llu, the registers / texels' "
               "pointer %llu, of them a copy's palette made apart %llu); so far differed %llu; a list call's inner draws by its entry state: "
               "checked %.1f, differed %llu; (rec14) of the maps from the record in a layer > 0 %.1f\n",
               "on", g_why[WTaken] / n, g_routes / n, g_memoHits / n, g_memoStores / n, g_copies / n,
               (g_why[WLayer] + g_why[WNoRecord] + g_why[WKind] + g_why[WListWrites] + g_why[WNoRow] + g_why[WNoMap] + g_why[WNoData] + g_why[WNoTlut]) / n,
               g_why[WLayer] / n, g_why[WNoRecord] / n, g_why[WKind] / n, g_why[WListWrites] / n, g_why[WNoRow] / n, g_why[WNoMap] / n, g_why[WNoData] / n,
               g_why[WNoTlut] / n, g_checked / n, g_routeChecked / n, (unsigned long long)g_differ, (unsigned long long)g_differHandle,
               (unsigned long long)g_differRegs, (unsigned long long)g_differDyn, (unsigned long long)(g_differAll + g_differ), g_listChecked / n,
               (unsigned long long)g_listDiffer, g_layerTaken / n);
  g_layerTaken = 0;
  std::fprintf(stderr,
               "[tex2] side effects (%s): texture_of a frame %.1f: by id %.1f; else (the record %s %.1f): slot memo %.1f (%.1f where it stands), "
               "generation memo %.1f (%.1f), none %.1f (%.1f), pending %.1f; use_raw_slot 0..6 %.1f %.1f %.1f %.1f %.1f %.1f %.1f; learn_raw_slot "
               "yes %.1f no %.1f (by id %.1f; checked %.1f, differed %llu); =3 by-id vs the GX path (%.1f maps): tlut %llu flags %llu texObjId %llu texDataVersion %llu mWidth %llu mHeight %llu "
               "userData %llu mFormat %llu data %llu handle %llu regs32 %llu; slot memo tlut %llu tlutValid %llu tlutOffset %llu tlutFormat %llu regs %llu\n",
               "on", g_side[RCalls] / n, g_side[RById] / n, "stood",
               g_side[RStands] / n, g_side[RMemo] / n, g_side[RMemoStands] / n, g_side[RTexmemo] / n, g_side[RTexmemoStands] / n,
               g_side[RNone] / n, g_side[RNoneStands] / n, g_side[REarly] / n, g_use[0] / n, g_use[1] / n, g_use[2] / n, g_use[3] / n,
               g_use[4] / n, g_use[5] / n, g_use[6] / n, g_learn[1] / n, g_learn[0] / n, g_lTaken / n, g_lChecked / n, (unsigned long long)g_lDiffer, g_fieldN / n,
               (unsigned long long)g_field[0], (unsigned long long)g_field[1], (unsigned long long)g_field[2], (unsigned long long)g_field[3],
               (unsigned long long)g_field[4], (unsigned long long)g_field[5], (unsigned long long)g_field[6], (unsigned long long)g_field[7],
               (unsigned long long)g_field[8], (unsigned long long)g_field[9], (unsigned long long)g_field[10], (unsigned long long)g_field[11],
               (unsigned long long)g_field[12], (unsigned long long)g_field[13], (unsigned long long)g_field[14], (unsigned long long)g_field[15]);
  if (lists_on())
    split_line(n);
  std::fprintf(stderr, "[tex3] host textures (LOAD_TEXOBJ rows): resolved from the record %.1f a frame (pages1; rec13: of them paletted %.1f), paletted ones left to the GX path %.1f\n",
               g_hostTaken / n, g_hostPaletted / n, g_hostRows / n);
  g_hostRows = g_hostTaken = g_hostPaletted = 0;
  std::fill(std::begin(g_side), std::end(g_side), 0), std::fill(std::begin(g_use), std::end(g_use), 0);
  std::fill(std::begin(g_learn), std::end(g_learn), 0), std::fill(std::begin(g_field), std::end(g_field), 0), g_fieldN = 0;
  g_lTaken = g_lChecked = g_lDiffer = 0;
  g_differAll += g_differ;
  for (auto& w : g_why)
    w = 0;
  g_listChecked = g_listDiffer = g_routeChecked = 0;
  g_memoHits = g_memoStores = g_copies = g_routes = g_checked = g_differ = g_differHandle = g_differRegs = g_differDyn = 0;
}
}  // namespace byid
namespace texture {
bool bind_of_record(u32 map, const fzr::rec::TexRecord& t, gfx::TextureBind& out) noexcept {
  if (map >= MaxTextures || byid::g_inner)
    return false;
  byid::g_askMap = map;
  apply_pending_invalidations();
  if (!byid::bind_of(t, out))
    return false;
  ++byid::g_why[byid::WTaken];
  byid::g_layerTaken += layerrec::now() != 0;
  ++byid::g_routes;
  return true;
}
// (render1-vk133) texture.hpp: THE BIND FROM GIVEN TEXELS
bool bind_given(const void* base, u32 map, const fzr::rec::TexRecord& t, const void* texels, u32 n, gfx::TextureBind& out) noexcept {
  byid::g_givenTexels = texels, byid::g_givenBytes = n, byid::g_givenBase = base;
  const bool ok = bind_of_record(map, t, out);
  byid::g_givenTexels = nullptr, byid::g_givenBytes = 0, byid::g_givenBase = nullptr;
  return ok && out;
}
const void* host_at(const void* base, u32 phys) noexcept {
  const auto* mem = static_cast<const uint8_t*>(base != nullptr ? base : recomp::ram());
  return mem != nullptr && phys < texwrite::SpanBytes ? mem + phys : nullptr;
}
void copies_made(std::vector<const void*>& out) noexcept {
  out.clear();
  out.swap(copyat::s_made);
}
uint64_t copy_serial_at(const void* at) noexcept {
  const auto it = copyat::s_serial.find(at);
  return it != copyat::s_serial.end() ? it->second : 0;
}
void mem_written_in(const void* base, u32 phys, u32 size) noexcept { texwrite::written_in(base, phys & 0x3FFFFFFFu, size); }
void memory_moved() noexcept { texwrite::memory_moved(); }
const HashClock& hash_clock() noexcept { return texwrite::s_hashClock; }
gfx::TextureHandle copy_texture_at(const void* dest) noexcept {
  const auto it = s_copiesAt.find(dest);
  return it != s_copiesAt.end() ? it->second.handle : gfx::TextureHandle{};
}
}  // namespace texture

void end_raw_texture_generation() noexcept { ++s_rawGeneration; }

// (render1-b5m7) raw_bind_of (fzr.hpp texture_of's answer from the memos alone) and its texture::known_by_id ARE DELETED:
// nothing called them (the [tex2] line's texture_of counts now stay 0)

// texture.hpp learned binds: a raw slot's resolve kept across frames, valid while every input of the resolve is as it was
static_assert(sizeof(TextureContentKey) <= sizeof(LearnedTex::content) && std::is_trivially_copyable_v<TextureContentKey>);
uint64_t learned_generation() noexcept { return s_learnInvalidations.load(std::memory_order_acquire); }
namespace texture {
void set_write_tracking(u32 mode) noexcept { texwrite::set_mode(mode); }
void mem_written(u32 phys, u32 size) noexcept { texwrite::written(phys, size); }
uint64_t content_serial(u32 phys, u32 bytes) noexcept { return texwrite::content_serial(phys, bytes); }
} // namespace texture
} // namespace aurora::gx
