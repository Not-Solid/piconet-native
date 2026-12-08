// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
// vk::spirv_pack: THE SPIR-V OF A STAGE BY ITS SOURCE (gpu-1 piece 5). One file form for the two SPIR-V stores the makers read
// (pipelines.cpp spirv_cached): the player's own cache (the disk caches' folder, kUserName: what this PC compiled) and THE SHIPPED
// PACK beside the program (kShippedName: made when the renderer is built, by render/tools/fzr_spirv_pack over the immediate seed's
// forms at every scene layout a player can choose; read only). A stage is found by key_of(its GLSL, its stage): the 128-bit XXH3
// of the whole source, the same on every compiler and system (std::hash is not), so a stage whose source differs by one byte is
// another key and is compiled here (glslang stays in the program for what the pack lacks: the disc walk's forms, a mod's, another
// disc's). A file of another form or of another SPIR-V maker (kMaker: spirv_of's options) is not read at all.
// THE FILE: magic (4 bytes) | u32 kMaker | u32 count | count x { u64 lo, u64 hi, u32 words, words }.
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace aurora::vk::spirv_pack {
struct Key {
  uint64_t lo = 0, hi = 0;
  bool operator==(const Key&) const = default;
};
struct KeyHash {
  size_t operator()(const Key& k) const noexcept { return static_cast<size_t>(k.lo ^ (k.hi * 0x9E3779B97F4A7C15ull)); }
};
using Map = std::unordered_map<Key, std::vector<uint32_t>, KeyHash>;
// (bump when spirv_of's options change: the SPIR-V of the same source would differ)
constexpr uint32_t kMaker = 1;
constexpr char kUserMagic[4] = {'V', 'K', 'B', '2'};
constexpr char kShippedMagic[4] = {'F', 'Z', 'S', 'P'};
constexpr const char* kUserName = "vk_spirv.bin";
constexpr const char* kShippedName = "fzr_spirv.bin";

Key key_of(std::string_view glsl, bool vertex) noexcept;
// the file's stages added to `into` (none when absent, of another form or maker, or cut short: then false)
bool read(const std::filesystem::path& p, const char (&magic)[4], Map& into) noexcept;
std::vector<uint8_t> bytes(const char (&magic)[4], const Map& m);
// glslang over one stage (vk::spirv_of, the makers' own): for the build's pack, which has no device
std::vector<uint32_t> compile(const std::string& glsl, bool vertex, std::string& error);
}  // namespace aurora::vk::spirv_pack
