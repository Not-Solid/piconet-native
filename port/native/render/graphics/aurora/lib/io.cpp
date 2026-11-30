#include "io.hpp"

#include <cstring>
#include <limits>
#include <system_error>

namespace aurora::io {

std::string fs_path_to_string(const std::filesystem::path& path) {
  const std::u8string text = path.u8string();
  return {reinterpret_cast<const char*>(text.data()), text.size()};
}

std::filesystem::path fs_path_from_string(std::string_view path) {
  return std::filesystem::path{std::u8string{reinterpret_cast<const char8_t*>(path.data()), path.size()}};
}

std::optional<Reader> open_reader(const std::filesystem::path& path) noexcept {
  Reader r;
  r.in.open(path, std::ios::binary | std::ios::ate);
  if (!r.in)
    return std::nullopt;
  const std::streamoff end = r.in.tellg();
  if (end < 0)
    return std::nullopt;
  r.size = static_cast<uint64_t>(end);
  return r;
}

bool read_at(Reader& reader, uint64_t offset, void* dst, size_t size) noexcept {
  if (offset > reader.size || size > reader.size - offset)
    return false;
  reader.in.clear();
  reader.in.seekg(static_cast<std::streamoff>(offset));
  reader.in.read(static_cast<char*>(dst), static_cast<std::streamsize>(size));
  return static_cast<size_t>(reader.in.gcount()) == size;
}

std::optional<std::vector<uint8_t>> read_file(const std::filesystem::path& path) noexcept {
  auto r = open_reader(path);
  if (!r || r->size > std::numeric_limits<size_t>::max() / 2)
    return std::nullopt;
  std::vector<uint8_t> data;
  try {
    data.resize(static_cast<size_t>(r->size));
  } catch (...) {
    return std::nullopt;  // (a file too large for memory)
  }
  if (!read_at(*r, 0, data.data(), data.size()))
    return std::nullopt;
  return data;
}

bool create_directories(const std::filesystem::path& path) noexcept {
  if (path.empty())
    return true;
  std::error_code ec;
  std::filesystem::create_directories(path, ec);
  return !ec && std::filesystem::is_directory(path, ec);
}

bool write_file(const std::filesystem::path& path, std::span<const uint8_t> data) noexcept {
  if (!io::create_directories(path.parent_path()))
    return false;
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out)
    return false;
  out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  out.close();
  return !out.fail();
}

} // namespace aurora::io
