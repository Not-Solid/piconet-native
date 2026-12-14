#pragma once

#include <filesystem>
#include <optional>

#include "texture_convert.hpp"

namespace aurora::gfx::png {
// The widest and tallest picture a PNG may be (the Mods page's picture limit, app_mods.cpp PIC_SIDE, is the same 8192:
// the game's code and this library include none of each other's headers), and the most one ancillary chunk may take.
inline constexpr uint32_t kMaxSide = 8192;
inline constexpr size_t kMaxChunk = 8u << 20;
std::optional<ConvertedTexture> parse_png_bytes(ArrayRef<uint8_t> bytes) noexcept;
std::optional<ConvertedTexture> load_png_file(const std::filesystem::path& path) noexcept;
// A tightly packed 8-bit RGBA picture into a PNG file at `path` (the presenter's pictures: the test shots and the player's
// screenshot, aurora_present.cpp). opaque: RGB, the alpha left out (the display copy's alpha is the EFB's, not a picture's);
// otherwise RGBA. level: zlib's, 0 stored (the test shots: the writer's thread keeps up with a film) to 9. true when the
// whole file was written.
bool write_png_file(const std::filesystem::path& path, const uint8_t* rgba, uint32_t width, uint32_t height, bool opaque,
                    int level) noexcept;
} // namespace aurora::gfx::png
