// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// vk::spirv_pack (spirv_pack.hpp says what and why)
#include "spirv_pack.hpp"
#include "device.hpp"

#include <xxhash.h>

#include <cstdio>
#include <cstring>

namespace aurora::vk::spirv_pack {
Key key_of(std::string_view glsl, bool vertex) noexcept {
  const XXH128_hash_t h = XXH3_128bits_withSeed(glsl.data(), glsl.size(), vertex ? 0x5653ull : 0x4653ull);
  return Key{h.low64, h.high64};
}

bool read(const std::filesystem::path& p, const char (&magic)[4], Map& into) noexcept {
  FILE* f = std::fopen(p.string().c_str(), "rb");
  if (f == nullptr)
    return false;
  char m[4];
  uint32_t maker = 0, n = 0;
  bool ok = std::fread(m, 1, 4, f) == 4 && std::memcmp(m, magic, 4) == 0 && std::fread(&maker, 4, 1, f) == 1 && maker == kMaker &&
            std::fread(&n, 4, 1, f) == 1;
  for (uint32_t i = 0; ok && i < n; ++i) {
    Key k;
    uint32_t w = 0;
    ok = std::fread(&k.lo, 8, 1, f) == 1 && std::fread(&k.hi, 8, 1, f) == 1 && std::fread(&w, 4, 1, f) == 1 && w <= (1u << 24);
    if (!ok)
      break;
    std::vector<uint32_t> v(w);
    ok = std::fread(v.data(), 4, w, f) == w;
    if (ok)
      into.try_emplace(k, std::move(v));
  }
  std::fclose(f);
  return ok;
}

std::vector<uint8_t> bytes(const char (&magic)[4], const Map& m) {
  std::vector<uint8_t> out;
  const auto put = [&out](const void* p, size_t n) {
    out.insert(out.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n);
  };
  const uint32_t n = static_cast<uint32_t>(m.size());
  put(magic, 4), put(&kMaker, 4), put(&n, 4);
  for (const auto& [k, v] : m) {
    const uint32_t w = static_cast<uint32_t>(v.size());
    put(&k.lo, 8), put(&k.hi, 8), put(&w, 4), put(v.data(), size_t{w} * 4);
  }
  return out;
}

std::vector<uint32_t> compile(const std::string& glsl, bool vertex, std::string& error) {
  return spirv_of(glsl, vertex ? Stage::Vertex : Stage::Fragment, error);
}
}  // namespace aurora::vk::spirv_pack
