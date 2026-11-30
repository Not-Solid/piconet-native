// AURORA_GBUF=1: the draws' identities and motion beside the colour (gbuffer.hpp). This file: the switch and the material hash.
#include "gbuffer.hpp"

#include "../gfx/hash.hpp"
#include "../screen/screen.hpp"

#include <cstdlib>

namespace aurora::gx::gbuffer {
u32 g_blockAt = 0;
u32 g_material = 0;

bool on() noexcept { return screen::g_graphicsConfig.gbuffer || screen::motion_shaders(); }
bool kept() noexcept { return screen::g_graphicsConfig.motion; }
bool ids() noexcept { return screen::g_graphicsConfig.gbuffer; }

u32 view() noexcept {
  static const u32 v = [] {
    const char* e = std::getenv("AURORA_GBUF_VIEW");
    return e != nullptr ? static_cast<u32>(std::strtoul(e, nullptr, 10)) : 0u;
  }();
  return ids() ? v : 0u;
}

u32 material_of(u64 shaderHash, u32 blend, u32 texture) noexcept {
  const u64 h = xxh3_hash(texture, xxh3_hash(blend, shaderHash));
  const u32 m = static_cast<u32>(h ^ (h >> 16) ^ (h >> 32) ^ (h >> 48)) & 0xFFFFu;
  return m != 0 ? m : 1u;  // (0: no material, a cleared pixel)
}
} // namespace aurora::gx::gbuffer
