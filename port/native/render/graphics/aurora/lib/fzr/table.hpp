#pragma once
// fzr's texture table's numbers (native-render fzr2/INTERFACE.md section 9): the eight maps a generated form samples, the sampler
// page's size, and the class arrays' binding as the generated texts declare it. (render1-vk111: the pool's class arrays, the tables
// a part made (make / word / classes / content) and their line had no caller: gone with the pool, pool.cpp)
#include <cstdint>
#include <string>

namespace aurora::fzr::table {
constexpr uint32_t kSamplers = 16;    // the fixed sampler set's size (its own group: binding 0, an array of 16)
constexpr uint32_t kMaps = 8;         // maps a draw samples through the table: GX's eight texture maps (batch 5: 4 -> 8, for
                                      // generated materials; a hand-written material reads the first material::kLayers)
constexpr uint32_t kTexturesAt = 0;   // the textures' first binding in the table's group
// (render1-vk38: the class arrays as ONE binding, indexed by the map's rank: the head's gen_tex)
inline std::string glsl(uint32_t group) {
  return "layout(set = " + std::to_string(group) + ", binding = " + std::to_string(kTexturesAt) + ") uniform texture2DArray fzr_t[" +
         std::to_string(kMaps) + "];\n";
}
}  // namespace aurora::fzr::table
