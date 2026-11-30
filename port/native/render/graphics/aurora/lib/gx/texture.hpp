#pragma once

#include "gx.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace aurora::fzr::rec {
struct TexRecord;  // (rec.hpp: bind_of_record's record)
}
namespace aurora::gx {
struct TextureStats {
  uint64_t uploadBytes = 0;
  uint64_t hashedBytes = 0;
  uint64_t objectHits = 0;
  uint64_t contentHits = 0;
  uint64_t replacementHits = 0;
  uint64_t misses = 0;
  uint64_t evictions = 0;
  uint64_t contentCacheBytes = 0;
  uint64_t contentCacheEntries = 0;
  uint64_t copyCacheBytes = 0;
  uint64_t copyCacheEntries = 0;
  uint64_t copyCacheHits = 0;
  uint64_t copyCacheMisses = 0;
  uint64_t copyCacheEvictions = 0;
  uint64_t currentCopyBytes = 0;
  uint64_t pendingLoads = 0;
  uint64_t publishes = 0;
  uint64_t publishBytes = 0;
};

const TextureStats& texture_stats() noexcept;

namespace texture {
constexpr uint64_t ContentCacheBudgetBytes = 128ull * 1024ull * 1024ull;
constexpr uint64_t ObjectCacheIdleFrames = 600;
constexpr bool AsyncTextureReplacements = true;
constexpr uint32_t ReplacementThumbnailDim = 64;
constexpr uint64_t ReplacementPublishBudgetBytes = 4ull * 1024ull * 1024ull;  // (a frame's replacements put in GPU memory: ~1.5 ms of Aurora's thread at most, one bigger texture alone)

size_t texture_source_size(u32 format, u32 width, u32 height, u32 mipCount) noexcept;
size_t tlut_source_size(u16 numEntries) noexcept;

void invalidate_bindings() noexcept;
void invalidate_bindings_kept_learned() noexcept;  // (copies and TLUT objects: texture.cpp)
uint64_t current_bind_generation() noexcept;
void invalidate_replacement(uint64_t replacementId) noexcept;
void end_frame() noexcept;
} // namespace texture
// recomp seam: ends the retail bind memo's generation (texture.cpp)
void end_raw_texture_generation() noexcept;
// AURORA_PART_STATS: the sampled slots' resolves a frame ([texres] line)
void texture_resolve_line(double frames) noexcept;
// A learned bind: a texture's resolve kept across frames, valid while its bind generation (learned_generation) and content
// key are as they were. (render1-vk30, step 10 cut D2(c): the by-record learning that filled them, learn_raw_slot /
// use_raw_slot, is deleted with the record layer; models.cpp's two `lt` arrays are left unfilled, for the models lane to drop.)
struct LearnedTex {
  gfx::TextureBind bind;
  u32 phys = 0, bytes = 0;
  uint64_t bindGeneration = 0;  // (texture.cpp's count of the invalidations a learned bind does not check itself)
  u32 tlutFormat = 0;
  u16 tlutOffset = 0;
  bool tlutValid = false;
  alignas(8) unsigned char content[64]{};  // (texture.cpp's content key)
};
uint64_t learned_generation() noexcept;  // (LearnedTex::bindGeneration's now)
namespace texture {
void shutdown() noexcept;

// (render1-vk99, what-made-it-run.md 10.M) THE ONE PLACE A COPY's TARGET FORMAT IS CHOSEN: of a copy in GX format `fmt` of a picture
// in `picture` (the colour of the pass it reads). A COLOUR COPY OF A FLOAT PICTURE IS MADE FLOAT (RGBA16Float: the copy keeps the
// picture's range, whatever console format is named) where its conversion carries the colour as numbers (copy_vk::keeps_range);
// else as before: a conversion's RGBA8Unorm, a blit's the surface's format. resolve_copy_texture's and a picture target's scaled cells'
gpu::TextureFormat copy_format(GXTexFmt fmt, gpu::TextureFormat picture) noexcept;
// a copy's texture at key.dest, in copy_format's format for the picture drawn now (the current pass's colour)
GXState::CopyTextureRef resolve_copy_texture(const GXState::CopyTextureKey& key) noexcept;
// (render1 step 6, THE ONE COPY SYSTEM) a picture target's texture at the game's destination `dest`: a plain render texture of
// `format` (the target's colour format), w x h render pixels, read through the same table as every copy (its revision moved,
// the binds told): filled by the target's cell copy (gfx add_cell_copy), never converted
GXState::CopyTextureRef resolve_target_texture(const void* dest, u32 width, u32 height, gpu::TextureFormat format) noexcept;

// Internal resolvers exposed for cache tests.
gfx::TextureHandle resolve_static_texture(const GXTexObj_& obj, u32 guestPhys = UINT32_MAX);
gfx::TextureHandle resolve_static_palette_texture(const GXTexObj_& obj, const GXTlutObj_& tlut,
                                                  u32 guestPhys = UINT32_MAX);
void set_content_cache_budget_for_testing(uint64_t bytes) noexcept;
void set_copy_cache_budget_for_testing(uint64_t bytes) noexcept;

// The host's word on main memory's writes (GX_AURORA_TEX_WRITES, GX_AURORA_MEM_WRITTEN; texture.cpp texwrite): mode 0
// none (every resolve hashes its texels), 1 every write told (a range unwritten since its hash is not hashed again),
// 2 the host's check (hashed every time, the reuses that would have been wrong counted). Physical addresses.
void set_write_tracking(u32 mode) noexcept;
// (render1-b5d, step 5: the immediate packet's reader) the same resolve from a TEXTURE record the caller made (rec::tex_record_of
// of the packet's register file), not the draw's record: kept by its `resolved` id as bind_by_id keeps it. False: as bind_of
bool bind_of_record(u32 map, const fzr::rec::TexRecord& t, gfx::TextureBind& out) noexcept;
// (render1-vk133, no-late-reads.md) THE BIND FROM GIVEN TEXELS: the record's texture from `texels` (`n` bytes: the renderer's own
// copy, given by the game thread: fzr kit.cpp), or the copy standing at the texels' place in the memory at `base` (null: the shown
// race's; the place is an address the copies are known by, never read). False: not bound (too few bytes, a palette, nothing given).
// host_at: that place. copies_made: the places a copy was made into or dropped from since the last call (swapped into `out`);
// copy_serial_at: the newest such event at a place (0: none). Stream thread only
bool bind_given(const void* base, u32 map, const fzr::rec::TexRecord& t, const void* texels, u32 n, gfx::TextureBind& out) noexcept;
const void* host_at(const void* base, u32 phys) noexcept;
void copies_made(std::vector<const void*>& out) noexcept;
uint64_t copy_serial_at(const void* at) noexcept;
// (render1-vk96) GX_AURORA_MEM_WRITTEN_IN: a race's writes while it runs behind, in its own memory at `base`; memory_moved:
// GX_AURORA_RAM_BASE's word to the hash memos (every page of main memory counts as written; the binds in a race's memory stand)
void mem_written_in(const void* base, u32 phys, u32 size) noexcept;
void memory_moved() noexcept;
// (render1-vk167) the texels hashed for the content cache's key (texel_hash), summed from the start: the cut's line (core.cpp)
struct HashClock {
  uint64_t n = 0, bytes = 0, ns = 0;
};
const HashClock& hash_clock() noexcept;
// (tex1) the copy texture made at a destination (texture.cpp's own table of copies, kept with the GX path's; rec8's COPY record
// replaces the key by its serial): null when none. The stream's thread, or where that thread's tables are at rest
gfx::TextureHandle copy_texture_at(const void* dest) noexcept;
void mem_written(u32 phys, u32 size) noexcept;
// (render1-vk30) the newest write serial told over [phys, phys + bytes) (0: none told; texwrite's pages): a TEXTURE record's content
uint64_t content_serial(u32 phys, u32 bytes) noexcept;
// GX_AURORA_PREPARE_TEXTURE: the texture whose registers are these and whose texels are `texels` (`size` bytes), made into
// the content cache now (as resolve_static_texture would at its first draw) unless it is there; palette formats and a
// size that is not the registers' are left out
void prepare_static_texture(const void* texels, u32 size, u32 mode0, u32 mode1, u32 image0, u32 image3) noexcept;
} // namespace texture
} // namespace aurora::gx
