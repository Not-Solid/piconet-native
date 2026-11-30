#pragma once
// THE IMMEDIATE FORMS' SEED FILE, format 3 (render1-a3r2, decision 37: the compact form; render1 step 10 (3b): each key's CALLER):
// the encoding alone, shared by the program's reader (imm_seed.cpp) and the offline tools (backends/aurora/tools: pipeline_census
// --list-out writes it; app/tools/imm-seed-merge.py). A config is ~2.8 KB and nearly all of it is its ShaderConfig; a seed of ~8k
// keys holds ~1.4k distinct ones. So the file keeps each distinct ShaderConfig once and each key as a small record: the index of its
// shader, the key's caller (the handlers' table name of the code that drew it, imm_seed::caller; 0: made by a rule, never met) and
// route (imm_seed::caller's part), and the config's bytes outside the ShaderConfig. Every byte of every config is kept (the keys
// are hashes of the whole config: xxh3_hash(config)), so a key decodes to the same bytes and hash it was written from.
//   head (36 bytes): "fzrimms\0", u32 format 3, u32 sizeof(gx::PipelineConfig), u32 gx::GXPipelineConfigVersion, u32 the record
//                    count, u32 sizeof(gx::ShaderConfig), u32 its offset in the config, u32 the shader count (all little-endian);
//   the shaders:     each a ShaderConfig's bytes whole;
//   the records:     each u32 its shader's index, u32 its caller, u32 its route, then the config's bytes before its shaderConfig
//                    and after it.
// A head of another format, size or version: not read (format 2, the same without the caller and route, is read as caller 0 for
// the tools' older met files).
#include "../gx/pipeline.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace aurora::fzr::imm_seed_file {
constexpr size_t kShaderAt = offsetof(gx::PipelineConfig, shaderConfig), kShaderEnd = kShaderAt + sizeof(gx::ShaderConfig),
                 kRest = sizeof(gx::PipelineConfig) - sizeof(gx::ShaderConfig), kRecord2 = 4 + kRest,
                 kRecord = 12 + kRest;
// a key's caller and route (imm_seed::caller's who / part; who 0: a rule's key)
struct Who {
  uint32_t who = 0, part = 0;
};
struct Head {
  char magic[8] = {'f', 'z', 'r', 'i', 'm', 'm', 's', 0};
  uint32_t format = 3, configSize = sizeof(gx::PipelineConfig), configVersion = gx::GXPipelineConfigVersion, count = 0,
           shaderSize = sizeof(gx::ShaderConfig), shaderAt = static_cast<uint32_t>(kShaderAt), shaders = 0;
};
static_assert(sizeof(Head) == 36);

// `callers` (when given: one a key) the keys' callers; none: every key caller 0
inline std::vector<uint8_t> encode(const std::vector<gx::PipelineConfig>& keys, const std::vector<Who>* callers = nullptr) {
  Head h{};
  h.count = static_cast<uint32_t>(keys.size());
  std::unordered_map<std::string, uint32_t> index;
  std::vector<const uint8_t*> shaders;
  std::vector<uint32_t> of(keys.size());
  for (size_t i = 0; i < keys.size(); ++i) {
    const auto* b = reinterpret_cast<const uint8_t*>(&keys[i]);
    auto [it, fresh] = index.emplace(std::string(reinterpret_cast<const char*>(b + kShaderAt), sizeof(gx::ShaderConfig)),
                                     static_cast<uint32_t>(shaders.size()));
    if (fresh) shaders.push_back(b + kShaderAt);
    of[i] = it->second;
  }
  h.shaders = static_cast<uint32_t>(shaders.size());
  std::vector<uint8_t> out(sizeof h + shaders.size() * sizeof(gx::ShaderConfig) + keys.size() * kRecord);
  uint8_t* w = out.data();
  std::memcpy(w, &h, sizeof h), w += sizeof h;
  for (const uint8_t* s : shaders) std::memcpy(w, s, sizeof(gx::ShaderConfig)), w += sizeof(gx::ShaderConfig);
  for (size_t i = 0; i < keys.size(); ++i) {
    const auto* b = reinterpret_cast<const uint8_t*>(&keys[i]);
    const Who c = callers != nullptr && i < callers->size() ? (*callers)[i] : Who{};
    std::memcpy(w, &of[i], 4), std::memcpy(w + 4, &c.who, 4), std::memcpy(w + 8, &c.part, 4), w += 12;
    std::memcpy(w, b, kShaderAt), w += kShaderAt;
    std::memcpy(w, b + kShaderEnd, sizeof(gx::PipelineConfig) - kShaderEnd), w += sizeof(gx::PipelineConfig) - kShaderEnd;
  }
  return out;
}
// false (and `out` as it was) when the bytes are not a format-3 (or 2) seed of this build's config form; `callers` (when given)
// gets each key's caller beside it
inline bool decode(const uint8_t* d, size_t n, std::vector<gx::PipelineConfig>& out, std::vector<Who>* callers = nullptr) {
  const Head want{};
  Head h{};
  if (n < sizeof h) return false;
  std::memcpy(&h, d, sizeof h);
  const size_t rec = h.format == 2 ? kRecord2 : kRecord, head = rec - kRest;
  if (std::memcmp(h.magic, want.magic, sizeof h.magic) != 0 || (h.format != 3 && h.format != 2) || h.configSize != want.configSize ||
      h.configVersion != want.configVersion || h.shaderSize != want.shaderSize || h.shaderAt != want.shaderAt ||
      n != sizeof h + uint64_t(h.shaders) * sizeof(gx::ShaderConfig) + uint64_t(h.count) * rec)
    return false;
  const uint8_t* shaders = d + sizeof h;
  const uint8_t* r = shaders + size_t(h.shaders) * sizeof(gx::ShaderConfig);
  const size_t at = out.size();
  const size_t cat = callers != nullptr ? callers->size() : 0;
  out.resize(at + h.count);
  if (callers != nullptr) callers->resize(cat + h.count);
  for (uint32_t i = 0; i < h.count; ++i, r += rec) {
    uint32_t s;
    std::memcpy(&s, r, 4);
    if (s >= h.shaders) {
      out.resize(at);
      if (callers != nullptr) callers->resize(cat);
      return false;
    }
    if (callers != nullptr && head == 12) std::memcpy(&(*callers)[cat + i].who, r + 4, 4), std::memcpy(&(*callers)[cat + i].part, r + 8, 4);
    auto* b = reinterpret_cast<uint8_t*>(&out[at + i]);
    std::memcpy(b, r + head, kShaderAt);
    std::memcpy(b + kShaderAt, shaders + size_t(s) * sizeof(gx::ShaderConfig), sizeof(gx::ShaderConfig));
    std::memcpy(b + kShaderEnd, r + head + kShaderAt, sizeof(gx::PipelineConfig) - kShaderEnd);
  }
  return true;
}
}  // namespace aurora::fzr::imm_seed_file
