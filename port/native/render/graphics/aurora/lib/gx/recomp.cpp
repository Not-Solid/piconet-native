#include "recomp.hpp"

#include "gx.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>

namespace aurora::gx::texture {
void memory_moved() noexcept;  // (render1-vk96: texture.hpp)
}  // namespace aurora::gx::texture
namespace aurora::gx::recomp {
namespace {
constexpr std::uint32_t kPhysicalMask = 0x1FFFFFFFu;  // (GX's: a virtual address's physical offset)
std::atomic<const std::uint8_t*> g_ram{nullptr};      // (moved on the stream's thread, read on Aurora's and the workers')
std::uint32_t g_ramSize = 0;

std::uint32_t texture_physical_base(std::uint32_t reg) noexcept {
  return (reg & 0x001FFFFFu) << 5;
}

bool retail_texture_has_mips(const GXTexObj_& obj) noexcept {
  switch (GXTexObj_::get_bits(obj.mode0, 3, 5)) {
  case 1:
  case 2:
  case 5:
  case 6:
    return true;
  default:
    return false;
  }
}

std::uint32_t max_lod_for_buffer_size(const GXTexObj_& obj) noexcept {
  const auto lod = obj.max_lod();
  if (!std::isfinite(lod) || lod <= 0.f) {
    return 0;
  }
  return std::min<std::uint32_t>(static_cast<std::uint32_t>(lod), 255u);
}
} // namespace

void set_ram(const void* base, std::uint32_t size) noexcept {
  g_ramSize = base != nullptr ? size : 0;
  g_ram.store(static_cast<const std::uint8_t*>(base), std::memory_order_relaxed);
}

const void* move_ram(const void* base) noexcept {
  return g_ram.exchange(static_cast<const std::uint8_t*>(base), std::memory_order_relaxed);
}

std::atomic<std::uint64_t> g_ramMoves{0};
std::uint64_t ram_moves() noexcept { return g_ramMoves.load(std::memory_order_relaxed); }
void ram_moved(const void* base) noexcept {
  g_ramMoves.fetch_add(1, std::memory_order_relaxed);
  const void* was = move_ram(base);
  move_copy_textures(was, g_ramSize, base);
  texture::memory_moved();  // (render1-vk96: the host no longer tells all of main memory written at the cut)
  std::fprintf(stderr, "[aurora-present] main memory moved (a second race's cut)\n");
}

const void* ram() noexcept { return g_ram.load(std::memory_order_relaxed); }

std::uint32_t ram_size() noexcept { return g_ramSize; }

bool has_ram() noexcept { return g_ram.load(std::memory_order_relaxed) != nullptr; }

bool resolve_guest_address(std::uint32_t address, std::uint32_t size, const void** data, std::uint32_t* available) {
  if (data != nullptr) {
    *data = nullptr;
  }
  if (available != nullptr) {
    *available = 0;
  }
  const std::uint8_t* ram = g_ram.load(std::memory_order_relaxed);
  if (ram == nullptr || data == nullptr || available == nullptr || size == 0) {
    return false;
  }
  const std::uint32_t physical = address & kPhysicalMask;
  if (physical >= g_ramSize) {
    return false;
  }
  *data = ram + physical;
  *available = g_ramSize - physical;
  return true;
}

std::uint32_t texture_byte_size(const GXTexObj_& obj) noexcept {
  const auto width = obj.width();
  const auto height = obj.height();
  if (width == 0 || height == 0 || width > UINT16_MAX || height > UINT16_MAX) {
    return 0;
  }
  const bool mips = obj.has_mips() || retail_texture_has_mips(obj);
  // GXGetTexBufferSize's maxLod is the SDK's count of levels (GXInitTexObjLOD's max_lod + 1): with the max LOD
  // register itself, a mipmapped texture whose max LOD is 0 measured 0 bytes and was never resolved (F-Zero's
  // exhaust glows: I8 32x32, a mip filter, max LOD 0).
  return GXGetTexBufferSize(static_cast<u16>(width), static_cast<u16>(height), obj.format(), mips ? GX_TRUE : GX_FALSE,
                            static_cast<u8>(mips ? std::min<std::uint32_t>(max_lod_for_buffer_size(obj) + 1, 255u) : 0));
}

// (render1-vk133, no-late-reads.md) THE ONE GATE: a renderer thread never reads game memory through an address it was told earlier (the
// game frees and reuses its memory meanwhile: replay-start-crash.md). Texels and palettes come only as the game thread gave them (fzr
// kit.cpp's store, gx::texture::bind_given); a read of the game's memory asked here is REFUSED, counted and said as a FAILURE (the
// first lines, and the stop's count): a late read left anywhere is found by our tests, never masked. Nothing is read
std::atomic<std::uint64_t> g_refused[2]{};  // texels, palettes
void refused(int what, std::uint32_t phys, std::uint32_t bytes) noexcept {
  const std::uint64_t n = g_refused[what].fetch_add(1, std::memory_order_relaxed);
  if (n < 8)
    std::fprintf(stderr, "[aurora] FAILURE: a late read of game memory refused (render1-vk133's gate): %s at physical %08X, %u bytes\n",
                 what == 0 ? "texels" : "a palette", phys, bytes);
}
bool resolve_texture_data(GXTexObj_& obj) noexcept {
  if (obj.has_data())
    return true;
  refused(0, texture_physical_base(obj.image3), texture_byte_size(obj));
  return false;
}
bool resolve_tlut_at(std::uint32_t physical, std::uint32_t entries, std::uint32_t format, std::uint32_t objId, std::uint32_t version,
                     GXTlutObj_* out) noexcept {
  (void)format, (void)objId, (void)version, (void)out;
  if (entries != 0)
    refused(1, physical, entries * 2u);
  return false;
}
bool retail_mips(const GXTexObj_& obj) noexcept { return retail_texture_has_mips(obj); }
void gate_line() noexcept {
  const std::uint64_t t = g_refused[0].load(), p = g_refused[1].load();
  std::fprintf(stderr, "[aurora] (render1-vk133) THE GATE: late reads of game memory refused %llu (texels %llu, palettes %llu)%s\n",
               static_cast<unsigned long long>(t + p), static_cast<unsigned long long>(t), static_cast<unsigned long long>(p),
               t + p != 0 ? " FAILURE" : "");
}

} // namespace aurora::gx::recomp
