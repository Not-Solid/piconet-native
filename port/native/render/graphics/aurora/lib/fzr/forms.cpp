// fzr::forms: the one maker of the draws' shader forms (forms.hpp says what and why).
#include "forms.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include "text.hpp"
#include "form_key.hpp"
#include "uber.hpp"
#include "batch.hpp"
#include "handlers.hpp"
#include "imm_seed.hpp"
#include "gen.hpp"  // (the families: records with no Program)
#include "fzr.hpp"
#include "../gfx/hash.hpp"
#include "../gfx/pipeline_cache.hpp"
#include "../gx/gx.hpp"
#include "../gx/pipeline.hpp"
#include "../vk/vk.hpp"

namespace aurora::fzr::forms {
namespace {
std::atomic<uint32_t> g_made{0}, g_empty{0}, g_told{0};
std::atomic<uint32_t> g_hits{0}, g_unprepared{0};
uint32_t g_lastMade = ~0u, g_lastHits = ~0u;
// THE PROGRAM KEY's table (forms.hpp)
std::mutex g_tableLock;
std::unordered_map<uint64_t, int> g_vkTold;  // (by program key: 1 told to the Vulkan backend, 0 no text)
uint64_t program_key(const uber::Program& p, const text::Class& c, const text::Fixed& f, const gfx::RenderTargetLayout& target,
                     std::string_view head, uint32_t layoutKind) noexcept {
  // (packed by hand: the structs have padding)
  const uint32_t cw[8] = {c.fogType, 0, c.rangeFog, c.logicOutput, c.perPixelLight, c.lineMode, c.dstAlpha, c.alphaCoverage};
  const uint32_t cx[4] = {c.normalAttachment, c.gbufferAttachment, c.motionAttachment, c.ask};
  const uint32_t fw[15] = {f.blendMode, f.blendSrc, f.blendDst, f.logicOp, f.cull, f.depthCompare, f.depthUpdate, f.depthFunc,
                           f.colorUpdate, f.alphaUpdate, f.dstAlpha, f.polygonOffsetBits, f.polygonOffsetScaleBits,
                           f.polygonOffsetClampBits, 0};
  uint64_t h = xxh3_hash_s(p.w, sizeof(p.w), target.key);
  h = xxh3_hash_s(cw, sizeof(cw), h);
  h = xxh3_hash_s(cx, sizeof(cx), h);
  h = xxh3_hash_s(fw, sizeof(fw), h);
  h = xxh3_hash_s(head.data(), head.size(), h);
  return xxh3_hash_s(&layoutKind, sizeof layoutKind, h);
}
}  // namespace

void parts_of(const gx::PipelineConfig& draw, uint32_t ask, uber::Program& program, text::Class& cls, text::Fixed& fx) noexcept {
  const gx::PipelineConfig config = form_key::canonical(draw);  // (THE FORM KEY: the one maker makes by the structure only)
  const auto& sc = config.shaderConfig;
  program = uber::program_from_gx(sc);
  cls = text::Class{};
  cls.fogType = sc.fogType, cls.rangeFog = sc.fogRangeEnabled != 0;
  cls.logicOutput = sc.logicOutput, cls.perPixelLight = sc.perPixelLight != 0, cls.lineMode = sc.lineMode, cls.ask = ask;
  fx = text::Fixed{};
  fx.blendMode = static_cast<uint8_t>(config.blendMode), fx.blendSrc = static_cast<uint8_t>(config.blendFacSrc);
  fx.blendDst = static_cast<uint8_t>(config.blendFacDst), fx.logicOp = static_cast<uint8_t>(config.blendOp);
  fx.cull = static_cast<uint8_t>(config.cullMode), fx.depthCompare = config.depthCompare, fx.depthUpdate = config.depthUpdate;
  fx.depthFunc = static_cast<uint8_t>(config.depthFunc), fx.colorUpdate = config.colorUpdate, fx.alphaUpdate = config.alphaUpdate;
  fx.dstAlpha = config.dstAlpha, fx.polygonOffsetBits = config.polygonOffsetBits;
  fx.polygonOffsetScaleBits = config.polygonOffsetScaleBits, fx.polygonOffsetClampBits = config.polygonOffsetClampBits;
}

const void* make(const gx::PipelineConfig& config, const gfx::RenderTargetLayout& target, std::string_view head, uint32_t ask,
                 uint32_t layoutKind, const char* label, uint64_t formKey, std::string* sourceOut) {
  (void)formKey;
  uber::Program program;
  text::Class cls;
  text::Fixed fx;
  parts_of(config, ask, program, cls, fx);
  if (const gx::PipelineConfig cc = form_key::canonical(config);
      gx::blend_data(cc, target, ask) && form_key::u_covers(cc)) {
    // (lane A item 3, gpu-1 piece 1, form_key.hpp (6)) the ONE U pipeline of every equation it takes: the equation, the fixed alpha
    // and the write mask are the record's blend word, so the fixed state holds none of them (the same text, one pipeline)
    gx::PipelineConfig f = cc;
    form_key::fold_blend(f);
    fx.blendMode = static_cast<uint8_t>(f.blendMode), fx.blendSrc = static_cast<uint8_t>(f.blendFacSrc);
    fx.blendDst = static_cast<uint8_t>(f.blendFacDst), fx.logicOp = static_cast<uint8_t>(f.blendOp), fx.dstAlpha = f.dstAlpha;
    fx.colorUpdate = f.colorUpdate, fx.alphaUpdate = f.alphaUpdate;
  }
  const uint64_t pk = program_key(program, cls, fx, target, head, layoutKind);
  {
    // the text and the fixed state go to the Vulkan backend, named by the program key (one id a pipeline)
    const void* id = reinterpret_cast<const void*>(static_cast<uintptr_t>(pk | 1u));
    int told = -1;
    {
      std::lock_guard lock{g_tableLock};
      if (const auto it = g_vkTold.find(pk); it != g_vkTold.end())
        told = it->second, g_hits.fetch_add(1, std::memory_order_relaxed);
    }
    if (told < 0) {  // (two threads on one key both tell it: the same recipe twice, harmless)
      std::string source;
      (void)gx::tell_pipeline_text(program, cls, fx, target, head, label, &source, id);
      told = source.empty() ? 0 : 1;
      if (sourceOut != nullptr)
        *sourceOut = std::move(source);
      (told != 0 ? g_made : g_empty).fetch_add(1, std::memory_order_relaxed);
      std::lock_guard lock{g_tableLock};
      g_vkTold[pk] = told;
    }
    return told != 0 ? id : nullptr;
  }
}

uint32_t unprepared() noexcept { return g_unprepared.load(std::memory_order_relaxed); }
void line() noexcept {
  const uint32_t made = g_made.load(std::memory_order_relaxed), hits = g_hits.load(std::memory_order_relaxed);
  if (made == g_lastMade && hits == g_lastHits)
    return;
  g_lastMade = made, g_lastHits = hits;
  std::fprintf(stderr, "[fzr-forms] the T maker since the start: forms made %u, no form %u, Program-key hits %u, UNPREPARED %u; the "
               "handlers' table: %s\n", made, g_empty.load(), hits, g_unprepared.load(), handlers::line().c_str());
  std::fprintf(stderr, "[fzr-forms] the families: records made with no Program %llu\n", (unsigned long long)gen::no_program_blocks());
}
}  // namespace aurora::fzr::forms
