#pragma once

#include <filesystem>
#include <optional>

#include "texture_convert.hpp"

namespace aurora::gfx::png {
std::optional<ConvertedTexture> parse_png_bytes(ArrayRef<uint8_t> bytes) noexcept;
std::optional<ConvertedTexture> load_png_file(const std::filesystem::path& path) noexcept;
// A tightly packed 8-bit RGBA picture into a PNG file at `path` (the presenter's pictures: the test shots and the player's
// screenshot, aurora_present.cpp). opaque: RGB, the alpha left out (the display copy's alpha is the EFB's, not a picture's);
// otherwise RGBA. level: zlib's, 0 stored (the test shots: the writer's thread keeps up with a film) to 9. true when the
// whole file was written.
bool write_png_file(const std::filesystem::path& path, const uint8_t* rgba, uint32_t width, uint32_t height, bool opaque,
                    int level) noexcept;
} // namespace aurora::gfx::png
