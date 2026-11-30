#pragma once

#include "texture.hpp"
#include <aurora/texture.hpp>
#include <optional>
#include <string_view>

namespace aurora::gfx::texture_replacement {
struct ReplacementResult {
  TextureHandle handle;
  uint64_t id = 0;
};

struct StreamingStats {
  uint64_t pendingLoads = 0;
  uint64_t publishes = 0;
  uint64_t publishBytes = 0;
};

void shutdown() noexcept;

// Dolphin's texture packs and Dump Textures (aurora_present_texture_packs): root "" off; dump "" none. Any thread; the
// folders are walked on a thread of their own.
void set_texture_packs(std::string_view rootUtf8, std::string_view gameId, std::string_view dumpUtf8) noexcept;
struct PackState {
  uint32_t state = 0;    // 0 off, 1 looking for the files, 2 on
  uint32_t files = 0;    // replacement files registered
  uint32_t folders = 0;  // the pack folders found
  uint64_t dumped = 0;   // textures dumped
  uint64_t prefetches = 0;  // replacements read ahead (prefetch)
  uint64_t pending = 0;     // replacements being read now
  uint64_t resident = 0;    // replacements in GPU memory
  uint64_t residentBytes = 0;
};
PackState pack_state() noexcept;
// A texture the host is about to draw (made ahead: GX_AURORA_PREPARE_TEXTURE): its replacement, if a pack has one, is
// read and decoded now on the texture workers, so it is ready when the texture is first drawn.
void prefetch(const texture::TextureSourceKey& key) noexcept;
void stop_pack_threads() noexcept;
StreamingStats process_streaming() noexcept;
std::optional<ReplacementResult> find_pointer_replacement(const GXTexObj_& obj) noexcept;
// tlut: the palette the texture is drawn with (a dump decodes with it; the slot's loaded one when null)
std::optional<ReplacementResult> find_source_replacement(const GXTexObj_& obj, const texture::TextureSourceKey& sourceKey,
                                                         const GXTlutObj_* tlut = nullptr) noexcept;
bool should_build_source_key() noexcept;
// (gx texture.cpp learned binds) nothing registered (no pointer or source replacement) and no dumps: a resolve finds none
bool none_registered() noexcept;
bool has_replacement(const GXTexObj_& obj) noexcept;
bool has_replacement(const GXTexObj_& obj, const GXTlutObj_& tlut) noexcept;
std::string build_texture_replacement_name(const GXTexObj_& obj) noexcept;
std::string build_texture_replacement_name(const texture::TextureSourceKey& sourceKey) noexcept;

namespace testing {
void set_workers_paused(bool paused) noexcept;
void set_worker_count(uint32_t count) noexcept;
bool wait_for_completions(uint64_t id, uint32_t count, uint32_t timeoutMs) noexcept;
} // namespace testing
} // namespace aurora::gfx::texture_replacement
