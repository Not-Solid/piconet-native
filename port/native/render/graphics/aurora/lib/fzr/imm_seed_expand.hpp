#pragma once
// THE SEED's EXPANSION (render1 step 10 (3b)), header only: shared by the program's reader (imm_seed.cpp read_seed) and the offline
// count (a tool's own build: no other part of the renderer is needed beyond handlers.cpp and its tables).
// (gpu-seed-1) and THE SEED PER CALLER (per_caller, below): the keys the reader tells, the same function offline.
#include "../gx/pipeline.hpp"
#include "form_key.hpp"
#include "handlers.hpp"

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <utility>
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

// (gpu-seed-1) the logic output a draw's blend gives its family: the draw's own state function (shadow.cpp state_of) sets the family's
// logic-output bit from the blend (INV / SET: 1, INVCOPY: 2, any other: 0), so a state meets only the families of its own bit
inline uint8_t logic_output_of(const gx::PipelineConfig& c) noexcept {
  if (c.blendMode != GX_BM_LOGIC)
    return 0;
  return c.blendOp == GX_LO_INV || c.blendOp == GX_LO_SET ? 1 : c.blendOp == GX_LO_INVCOPY ? 2 : 0;
}

// (gpu-seed-1) THE SEED PER CALLER: the keys told ahead, from the file's records (`keys`, each with its drawer `who`), every key
// form_key::canon'd. A family is told only the states ITS OWN drawers can set:
// - a record whose drawer the file names (a caller of the handlers' table): every family that caller draws, with every state that
//   caller draws or its code sets (its records and their expansion above); within the caller, any of its states may meet any of its
//   structures (the code puts no rule between them), across callers nothing does;
// - a record with no drawer named (caller 0: the rule's list-call meshes, with their own material state, and the runs' code-set forms
//   joined whole, imm_seed.hpp): its own pair, and the states the code of EVERY drawer of the table can set on it (expand under each
//   row), since no record says which drawer draws it;
// - in both, a state meets a family only where the draw's state function gives that family that state's logic output
//   (logic_output_of), and the seed adds no family and no state the records (and the named callers' expansion) do not hold: it only
//   narrows which of them meet. No other rule, no list of single draws.
// `stats` (optional): families, states, the keys from the named callers' products, from caller 0, the pairs before the fold.
struct PerCaller {
  size_t families = 0, states = 0, named = 0, rule = 0, records = 0, withCaller = 0;
};
template <typename Hash, typename Canon>
inline void per_caller(const std::vector<gx::PipelineConfig>& keys, const std::vector<uint32_t>& who, Hash hash, Canon canon,
                       std::vector<gx::PipelineConfig>& out, PerCaller* stats = nullptr) {
  struct Set {
    std::unordered_map<uint64_t, size_t> at;  // (hash -> index in v)
    std::vector<gx::PipelineConfig> v;
    bool add(const gx::PipelineConfig& c, uint64_t h) {
      if (!at.try_emplace(h, v.size()).second)
        return false;
      v.push_back(c);
      return true;
    }
  };
  const auto fam_of = [&](const gx::PipelineConfig& c) { return hash(&c.shaderConfig, sizeof c.shaderConfig); };
  const auto state_of = [&](gx::PipelineConfig c) {
    c.shaderConfig = gx::ShaderConfig{};
    return hash(&c, sizeof c);
  };
  std::unordered_set<uint64_t> F, S;  // (the records' families and states, the named callers' expansion with them)
  std::unordered_map<uint32_t, std::pair<Set, Set>> byCaller;  // (a named caller: its families, its states)
  Set rule;  // (caller 0: its keys canon'd, one a pair; the raw key kept beside for the expansion)
  std::vector<gx::PipelineConfig> ruleRaw;
  PerCaller st{};
  st.records = keys.size();
  for (size_t i = 0; i < keys.size(); i++) {
    if (who[i] == 0) {
      const gx::PipelineConfig c = canon(keys[i]);
      F.insert(fam_of(c)), S.insert(state_of(c));
      if (rule.add(c, hash(&c, sizeof c)))
        ruleRaw.push_back(keys[i]);
      continue;
    }
    ++st.withCaller;
    std::vector<gx::PipelineConfig> made{keys[i]};
    expand(keys[i], who[i], made);
    auto& [fs, ss] = byCaller[who[i]];
    for (const auto& m : made) {
      const gx::PipelineConfig c = canon(m);
      const uint64_t f = fam_of(c), s = state_of(c);
      F.insert(f), S.insert(s);
      gx::PipelineConfig t = c;
      t.shaderConfig = gx::ShaderConfig{};
      fs.add(c, f), ss.add(t, s);
    }
  }
  Set told;
  std::unordered_set<uint64_t> refused;  // (keys outside: asked again by another expansion)
  const auto tell = [&](const gx::PipelineConfig& c) {
    if (logic_output_of(c) != c.shaderConfig.logicOutput)
      return false;
    const uint64_t h = hash(&c, sizeof c);
    if (told.at.contains(h) || refused.contains(h))
      return false;
    if (!F.contains(fam_of(c)) || !S.contains(state_of(c)))
      return refused.insert(h), false;
    return told.add(c, h);
  };
  for (const auto& c : rule.v)
    st.rule += tell(c) ? 1 : 0;
  size_t nRows = 0;
  const handlers::Row* rows = handlers::rows(nRows);
  std::vector<uint32_t> drawers;  // (one row of each distinct (combos, placed): the rows alike expand a key alike)
  {
    std::unordered_set<uint64_t> seen;
    for (size_t r = 0; r < nRows; r++) {
      if (rows[r].combos == 0 && rows[r].placed == 0)
        continue;  // (expand adds nothing)
      const uint64_t h = hash(handlers::combos(rows[r]), rows[r].combos * sizeof(handlers::Combo)) ^ (rows[r].placed != 0 ? 1u : 0u);
      if (seen.insert(h).second)
        drawers.push_back(rows[r].name);
    }
  }
  std::vector<gx::PipelineConfig> more;
  std::unordered_set<uint64_t> raws;  // (a key's expansions alike but for the texgen matrices: one canon, which drops those matrices
                                      // from a key that is no family yet, form_key canon_structure / family_config)
  for (const auto& raw : ruleRaw) {
    raws.clear();
    for (const uint32_t d : drawers) {
      more.clear();
      expand(raw, d, more);
      for (auto& m : more) {
        if (!form_key::is_family(m.shaderConfig)) {  // (a family keeps its matrices through canon)
          gx::PipelineConfig k = m;
          for (auto& t : k.shaderConfig.tcgs)
            t.mtx = GX_IDENTITY;
          if (!raws.insert(hash(&k, sizeof k)).second)
            continue;
        }
        st.rule += tell(canon(m)) ? 1 : 0;
      }
    }
  }
  std::vector<uint32_t> names;
  for (const auto& [n, _] : byCaller)
    names.push_back(n);
  std::sort(names.begin(), names.end());  // (a fixed order: the makes' order the same every start)
  for (const uint32_t n : names) {
    const auto& [fs, ss] = byCaller[n];
    for (const auto& f : fs.v)
      for (const auto& s : ss.v) {
        gx::PipelineConfig c = s;
        c.shaderConfig = f.shaderConfig;
        st.named += tell(c) ? 1 : 0;
      }
  }
  st.families = F.size(), st.states = S.size();
  out.insert(out.end(), told.v.begin(), told.v.end());
  if (stats != nullptr)
    *stats = st;
}

}  // namespace aurora::fzr::imm_seed_expand
