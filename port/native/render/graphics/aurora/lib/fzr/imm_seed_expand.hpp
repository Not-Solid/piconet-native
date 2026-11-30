#pragma once
// THE SEED's EXPANSION (render1 step 10 (3b)), header only: shared by the program's reader (imm_seed.cpp read_seed) and the offline
// count (a tool's own build: no other part of the renderer is needed beyond handlers.cpp and its tables).
#include "../gx/pipeline.hpp"
#include "handlers.hpp"

#include <cstdint>
#include <vector>

namespace aurora::fzr::imm_seed_expand {
// (render1 step 10 (3b)) THE EXPANSION: a met key (one with a caller) prepared across ITS caller's run-time axes: each per-path combo
// of the handlers' table (handlers_combos.inc) applied to the key as the GX state would make it (shadow.cpp state_of's reads: the cull
// of a line form stays NONE, a logic blend's colour, destination alpha only with alpha written, the destination-alpha factors of a
// target with no alpha); then, for a caller up the course loop's paths, the placements' destination alpha 255 and 128 (list_rule.hpp)
inline void expand(const gx::PipelineConfig& key, uint32_t who, std::vector<gx::PipelineConfig>& out) {
  const handlers::Row* row = handlers::find(who);
  if (row == nullptr)
    return;
  using C = handlers::Combo;
  std::vector<gx::PipelineConfig> made{key};
  const C* cs = handlers::combos(*row);
  for (uint32_t i = 0; i < row->combos; i++) {
    const int16_t* f = cs[i].v;
    gx::PipelineConfig v = key;
    auto& sc = v.shaderConfig;
    if (f[C::ZCompare] >= 0) v.depthCompare = f[C::ZCompare] != 0;
    if (f[C::ZFunc] >= 0) v.depthFunc = static_cast<GXCompare>(f[C::ZFunc]);
    if (f[C::ZWrite] >= 0) v.depthUpdate = f[C::ZWrite] != 0;
    if (f[C::Cull] >= 0 && sc.lineMode == 0) v.cullMode = static_cast<GXCullMode>(f[C::Cull]);
    if (f[C::BlendType] >= 0) v.blendMode = static_cast<GXBlendMode>(f[C::BlendType]);
    if (f[C::BlendSrc] >= 0) v.blendFacSrc = static_cast<GXBlendFactor>(f[C::BlendSrc]);
    if (f[C::BlendDst] >= 0) v.blendFacDst = static_cast<GXBlendFactor>(f[C::BlendDst]);
    if (f[C::BlendOp] >= 0) v.blendOp = static_cast<GXLogicOp>(f[C::BlendOp]);
    if (f[C::BlendType] >= 0 || f[C::BlendOp] >= 0)
      sc.logicOutput = v.blendMode != GX_BM_LOGIC ? 0 : v.blendOp == GX_LO_INV || v.blendOp == GX_LO_SET ? 1 : v.blendOp == GX_LO_INVCOPY ? 2 : 0;
    if (f[C::ColourWrite] >= 0) v.colorUpdate = f[C::ColourWrite] != 0;
    if (f[C::AlphaWrite] >= 0) v.alphaUpdate = f[C::AlphaWrite] != 0;
    if (!v.alphaUpdate) v.dstAlpha = UINT32_MAX;
    for (int t = 0; t < 8; t++)
      if (f[C::TexMtx0 + t] >= 0 && !(sc.tcgs[t] == gx::TcgConfig{}))
        sc.tcgs[t].mtx = static_cast<GXTexMtx>(f[C::TexMtx0 + t]);
    if (f[C::AlphaComp0] >= 0) {
      gx::AlphaCompare ac{};
      ac.comp0 = static_cast<GXCompare>(f[C::AlphaComp0]), ac.ref0 = static_cast<u32>(f[C::AlphaRef0]);
      ac.op = static_cast<GXAlphaOp>(f[C::AlphaOp]);
      ac.comp1 = static_cast<GXCompare>(f[C::AlphaComp1]), ac.ref1 = static_cast<u32>(f[C::AlphaRef1]);
      sc.alphaCompare = ac ? ac : gx::AlphaCompare{};
    }
    made.push_back(v);
    if (!v.alphaUpdate && (v.blendFacSrc == GX_BL_DSTALPHA || v.blendFacSrc == GX_BL_INVDSTALPHA ||
                           v.blendFacDst == GX_BL_DSTALPHA || v.blendFacDst == GX_BL_INVDSTALPHA)) {
      const auto fold = [](GXBlendFactor x) { return x == GX_BL_DSTALPHA ? GX_BL_ONE : x == GX_BL_INVDSTALPHA ? GX_BL_ZERO : x; };
      v.blendFacSrc = fold(v.blendFacSrc), v.blendFacDst = fold(v.blendFacDst);  // (a target with no alpha: shadow.cpp's factor)
      made.push_back(v);
    }
  }
  if (row->placed != 0)
    for (size_t i = 0, n = made.size(); i < n; i++)
      if (made[i].alphaUpdate)
        for (const uint32_t d : {255u, 128u}) {
          gx::PipelineConfig v = made[i];
          v.dstAlpha = d;
          made.push_back(v);
        }
  out.insert(out.end(), made.begin() + 1, made.end());
}

}  // namespace aurora::fzr::imm_seed_expand
