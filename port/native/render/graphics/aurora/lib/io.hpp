#pragma once
// Files for the renderer (render1-vk49, ours: it replaces Aurora's SDL_IOStream helpers): whole-file reads and writes, a read at an
// offset, directories, and the UTF-8 <-> path conversions. Callers: texture packs (gfx/texture_replacement, dds_io, png_io), the
// pipeline caches (vk/pipelines), the forms' seed (fzr/imm_seed).

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aurora::io {

// A path as UTF-8 text, and back (std::filesystem's u8 forms: Windows paths are wide)
std::string fs_path_to_string(const std::filesystem::path& path);
std::filesystem::path fs_path_from_string(std::string_view path);

// The whole file, or nothing when it cannot be opened or read
std::optional<std::vector<uint8_t>> read_file(const std::filesystem::path& path) noexcept;
// The file whole, its folders made first; false when a step fails
bool write_file(const std::filesystem::path& path, std::span<const uint8_t> data) noexcept;
// The folder and its parents; true when it is there after the call
bool create_directories(const std::filesystem::path& path) noexcept;

// A file opened for reads at offsets (dds_io's mip tail: the header, then one range)
struct Reader {
  std::ifstream in;
  uint64_t size = 0;
};
std::optional<Reader> open_reader(const std::filesystem::path& path) noexcept;
bool read_at(Reader& reader, uint64_t offset, void* dst, size_t size) noexcept;

} // namespace aurora::io
