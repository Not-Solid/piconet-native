// vk_bench (render1-vk1; tests/vk_bench/CMakeLists.txt says what and why). A TEST PROGRAM ONLY: no game, no window, never wired
// into the game. Phases, each timed (wall ms, and the per-unit sum over the worker threads):
//   seed     the shipped seed beside the program, expanded as the game does (imm_seed::all: families x states)
//   keys     every seed key as the immediate route makes it (imm_forms.cpp make_gx -> forms.cpp make -> gen_pipeline.cpp
//            create_pipeline_text): the form key, the head, the Program / Class / Fixed, the pipeline key; the pipelines today
//   emit     the generator's text once per distinct text (GLSL, gen_source.cpp) and its two stages (fzr::text::stages)
//   spirv    glslang: each distinct stage source to SPIR-V (warm: from this program's SPIR-V cache)
//   vi / pre / frag / out   the graphics pipeline libraries, each made once per distinct part (warm: the VkPipelineCache)
//   link     every combination the game would draw, fast-linked (no LINK_TIME_OPTIMIZATION); and once per today's pipeline
// Usage: vk_bench --cache DIR [--threads N] [--gpu N] [--dump DIR] [--no-device] [--draw-cost] [--per-key-links 0|1] [--lto 0|1]
#include "fzr/form_key.hpp"
#include "fzr/forms.hpp"
#include "fzr/gen.hpp"
#include "fzr/imm_forms.hpp"
#include "fzr/imm_seed.hpp"
#include "fzr/text.hpp"
#include "fzr/uber.hpp"
#include "gfx/frame_packet.hpp"
#include "gfx/hash.hpp"
#include "gfx/resources.hpp"
#include "gx/gx.hpp"
#include "gx/pipeline.hpp"
#include "screen/screen.hpp"

#include <aurora/gfx.hpp>
#include <fmt/format.h>

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <SPIRV/GlslangToSpv.h>

#include <vulkan/vulkan.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/resource.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace aurora;
namespace aurora::fzr::text {
void seam_state(const uber::Program& p, const Class& k, gx::ShaderConfig& c) noexcept;  // (text.cpp; declared in gen_pipeline.cpp only)
}

namespace {
double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
// the process's CPU time (user + system), ms
double cpu_ms() {
#ifdef _WIN32
  FILETIME c, e, k, u;
  if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u))
    return 0;
  const auto t = [](const FILETIME& f) { return (static_cast<unsigned long long>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
  return static_cast<double>(t(k) + t(u)) / 10000.0;
#else
  rusage r{};
  getrusage(RUSAGE_SELF, &r);
  return (r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1000.0 + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1000.0;
#endif
}
uint64_t hash_s(std::string_view s) { return xxh3_hash_s(s.data(), s.size(), 0); }

// ---- the timing table ----
struct Row {
  std::string phase;
  size_t units = 0, fresh = 0;  // units done; of them made now (not from a cache)
  double wall = 0, sum = 0, cpu = 0;
};
std::vector<Row> g_rows;
void row(const Row& r) {
  g_rows.push_back(r);
  std::printf("vk_bench: PHASE %-22s units %7zu (made %7zu)  wall %10.1f ms  per-unit sum %10.1f ms (%.3f ms a unit)  cpu %10.1f ms\n",
              r.phase.c_str(), r.units, r.fresh, r.wall, r.sum, r.units ? r.sum / static_cast<double>(r.units) : 0.0, r.cpu);
  std::fflush(stdout);
}

// a job list over N threads; each job's own ms summed
double run_jobs(size_t n, unsigned threads, const std::function<void(size_t)>& job) {
  std::atomic<size_t> next{0};
  std::atomic<uint64_t> sumUs{0};
  auto work = [&] {
    for (size_t i; (i = next.fetch_add(1)) < n;) {
      const double t0 = now_ms();
      job(i);
      sumUs += static_cast<uint64_t>((now_ms() - t0) * 1000.0);
    }
  };
  std::vector<std::thread> ts;
  for (unsigned t = 1; t < threads; ++t)
    ts.emplace_back(work);
  work();
  for (auto& t : ts)
    t.join();
  return static_cast<double>(sumUs.load()) / 1000.0;
}

// ---- the keys: what the game makes for the seed (imm_forms.cpp make_gx, forms.cpp make, gen_pipeline.cpp create_pipeline_text) ----
struct TextKey {
  fzr::uber::Program program;
  fzr::text::Class cls;
  std::string head;
  uint32_t stages = 0;
};
struct Text {
  TextKey key;
  std::string text;
  fzr::text::Stages glsl;
  uint32_t vs = ~0u, fs = ~0u;  // the distinct stage sources
};
struct Pipe {
  uint32_t text;  // the text it draws (its VS / FS libraries)
};

gfx::RenderTargetLayout scene_layout() {
  gfx::RenderTargetLayout l{
      .colorAttachmentCount = 1,
      .colorAttachments = {{{.semantic = gfx::ColorAttachmentSemantic::SceneColor, .format = gpu::TextureFormat::BGRA8Unorm,
                             .width = 2560, .height = 1440}}},
      .depthStencilFormat = gpu::TextureFormat::Depth32Float,
      .sampleCount = 1,
  };
  gfx::detail::finalize_render_target_layout(l);
  return l;
}

uint64_t program_key(const fzr::uber::Program& p, const fzr::text::Class& c, const fzr::text::Fixed& f, uint64_t target,
                     std::string_view head) {  // (forms.cpp program_key, the pipeline layout left out: one here)
  const uint32_t cw[8] = {c.fogType, 0, c.rangeFog, c.logicOutput, c.perPixelLight, c.lineMode, c.dstAlpha, c.alphaCoverage};
  const uint32_t cx[4] = {c.normalAttachment, c.gbufferAttachment, c.motionAttachment, c.ask};
  const uint32_t fw[15] = {f.blendMode, f.blendSrc, f.blendDst, f.logicOp, f.cull, f.depthCompare, f.depthUpdate, f.depthFunc,
                           f.colorUpdate, f.alphaUpdate, f.dstAlpha, f.polygonOffsetBits, f.polygonOffsetScaleBits,
                           f.polygonOffsetClampBits, 0};
  uint64_t h = xxh3_hash_s(p.w, sizeof(p.w), target);
  h = xxh3_hash_s(cw, sizeof(cw), h);
  h = xxh3_hash_s(cx, sizeof(cx), h);
  h = xxh3_hash_s(fw, sizeof(fw), h);
  return xxh3_hash_s(head.data(), head.size(), h);
}
uint64_t text_key_hash(const TextKey& k) {
  const auto& c = k.cls;
  const uint32_t cw[12] = {c.fogType, c.rangeFog, c.logicOutput, c.perPixelLight, c.lineMode, c.dstAlpha, c.alphaCoverage,
                           c.normalAttachment, c.gbufferAttachment, c.motionAttachment, c.ask, 0};
  uint64_t h = xxh3_hash_s(k.program.w, sizeof(k.program.w), 0);
  h = xxh3_hash_s(cw, sizeof(cw), h);
  return xxh3_hash_s(k.head.data(), k.head.size(), h);
}

struct Keys {
  size_t seedKeys = 0, noForm = 0, alphaFirst = 0, slots = 0;
  std::vector<Pipe> pipes;
  std::vector<Text> texts;
};
Keys collect_keys(const std::vector<gx::PipelineConfig>& seed, const gfx::RenderTargetLayout& target) {
  Keys out;
  out.seedKeys = seed.size();
  const uint32_t ask = gx::GenForm::OwnClip | gx::GenForm::Whole | gx::GenForm::OwnArrays | gx::GenForm::LineHead;
  struct ShapeOf {
    uint32_t flags, maps, headVec4;
  };
  std::unordered_map<uint64_t, ShapeOf> shapes;  // (by the form's shader config: the shape is the structure's)
  std::unordered_set<uint64_t> pks;
  std::unordered_map<uint64_t, uint32_t> textOf;
  std::unordered_set<uint64_t> slots;  // (the forms' jobs: imm_forms.cpp slot_form, the folded state's whole hash)
  for (const auto& key : seed) {
    const gx::PipelineConfig config = fzr::form_key::canonical(key);
    {
      gx::PipelineConfig f = config;
      fzr::form_key::fold_blend(f);  // (the scene layout folds: dual source, one colour target, one sample)
      slots.insert(xxh3_hash(f));
    }
    const uint64_t sh = xxh3_hash(config.shaderConfig);
    auto it = shapes.find(sh);
    if (it == shapes.end()) {
      gx::GenForm shape{.ask = ask};
      (void)gx::build_shader_source(config.shaderConfig, gx::DstAlphaMode::None, UINT32_MAX, UINT32_MAX, UINT32_MAX, false, &shape);
      it = shapes.emplace(sh, ShapeOf{shape.flags, shape.maps, shape.headVec4}).first;
    }
    const ShapeOf s = it->second;
    if (s.flags & (gx::GenForm::SoftCard | gx::GenForm::Layout)) {
      ++out.noForm;
      continue;
    }
    const bool lines = (s.flags & gx::GenForm::Lines) != 0, arrays = (s.flags & gx::GenForm::IndexedAttrs) != 0;
    TextKey tk;
    tk.head = fzr::imm_forms::head_text(s.maps, s.headVec4, arrays, lines);
    fzr::text::Fixed fx;
    fzr::forms::parts_of(config, ask, tk.program, tk.cls, fx);
    if (fzr::form_key::is_family(config.shaderConfig) && gx::blend_data(config, target, ask) && fzr::form_key::blend_class(config) >= 0) {
      gx::PipelineConfig f = config;
      fzr::form_key::fold_blend(f);
      fx.blendMode = static_cast<uint8_t>(f.blendMode), fx.blendSrc = static_cast<uint8_t>(f.blendFacSrc);
      fx.blendDst = static_cast<uint8_t>(f.blendFacDst), fx.logicOp = static_cast<uint8_t>(f.blendOp), fx.dstAlpha = f.dstAlpha;
    }
    if (!pks.insert(program_key(tk.program, tk.cls, fx, target.key, tk.head)).second)
      continue;  // (the Program key's table: one pipeline)
    // (create_pipeline_text: the class's target bits)
    gx::PipelineConfig pc{};
    fzr::text::seam_state(tk.program, tk.cls, pc.shaderConfig);
    pc.depthFunc = static_cast<GXCompare>(fx.depthFunc), pc.cullMode = static_cast<GXCullMode>(fx.cull);
    pc.blendMode = static_cast<GXBlendMode>(fx.blendMode), pc.blendFacSrc = static_cast<GXBlendFactor>(fx.blendSrc);
    pc.blendFacDst = static_cast<GXBlendFactor>(fx.blendDst), pc.blendOp = static_cast<GXLogicOp>(fx.logicOp);
    pc.dstAlpha = fx.dstAlpha, pc.depthCompare = fx.depthCompare, pc.depthUpdate = fx.depthUpdate;
    pc.alphaUpdate = fx.alphaUpdate, pc.colorUpdate = fx.colorUpdate;
    pc.polygonOffsetBits = fx.polygonOffsetBits, pc.polygonOffsetScaleBits = fx.polygonOffsetScaleBits;
    pc.polygonOffsetClampBits = fx.polygonOffsetClampBits;
    const gx::GenOptions go = gx::gen_options(pc, target, tk.cls.ask);
    if (go.alphaFirst) {
      ++out.alphaFirst;
      continue;
    }
    tk.cls.dstAlpha = go.dstAlphaMode == gx::DstAlphaMode::Replace      ? 1
                      : go.dstAlphaMode == gx::DstAlphaMode::DualSource ? 2
                      : go.dstAlphaMode == gx::DstAlphaMode::BlendData  ? 3
                                                                        : 0;
    tk.cls.alphaCoverage = go.alphaCoverage;
    tk.cls.normalAttachment = tk.cls.gbufferAttachment = tk.cls.motionAttachment = 0xFF;  // (one colour target; motion off)
    tk.stages = pc.shaderConfig.tevStageCount;
    const uint64_t th = text_key_hash(tk);
    auto [ti, fresh] = textOf.try_emplace(th, static_cast<uint32_t>(out.texts.size()));
    if (fresh)
      out.texts.push_back(Text{.key = std::move(tk)});
    out.pipes.push_back(Pipe{ti->second});
  }
  out.slots = slots.size();
  return out;
}

// ---- glslang ----
struct Spirv {
  std::vector<uint32_t> words;
  std::string error;
};
Spirv compile_glsl(const std::string& src, bool vertex) {
  Spirv out;
  const EShLanguage lang = vertex ? EShLangVertex : EShLangFragment;
  glslang::TShader sh(lang);
  const char* s = src.c_str();
  sh.setStrings(&s, 1);
  sh.setEnvInput(glslang::EShSourceGlsl, lang, glslang::EShClientVulkan, 100);
  sh.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_3);
  sh.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_6);
  sh.setEntryPoint("main");
  const auto msgs = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
  if (!sh.parse(GetDefaultResources(), 460, false, msgs)) {
    out.error = sh.getInfoLog();
    return out;
  }
  glslang::TProgram prog;
  prog.addShader(&sh);
  if (!prog.link(msgs)) {
    out.error = prog.getInfoLog();
    return out;
  }
  glslang::SpvOptions opt;
  opt.generateDebugInfo = false;
  opt.disableOptimizer = true;
  opt.validate = false;
  glslang::GlslangToSpv(*prog.getIntermediate(lang), out.words, &opt);
  return out;
}

// the SPIR-V cache: <cache>/spirv.bin = "VKBS" count { u64 source hash, u32 words, words }
std::unordered_map<uint64_t, std::vector<uint32_t>> read_spirv_cache(const std::filesystem::path& p) {
  std::unordered_map<uint64_t, std::vector<uint32_t>> m;
  FILE* f = std::fopen(p.string().c_str(), "rb");
  if (f == nullptr)
    return m;
  char magic[4];
  uint32_t n = 0;
  if (std::fread(magic, 1, 4, f) == 4 && std::memcmp(magic, "VKBS", 4) == 0 && std::fread(&n, 4, 1, f) == 1) {
    for (uint32_t i = 0; i < n; ++i) {
      uint64_t h;
      uint32_t w;
      if (std::fread(&h, 8, 1, f) != 1 || std::fread(&w, 4, 1, f) != 1)
        break;
      std::vector<uint32_t> v(w);
      if (std::fread(v.data(), 4, w, f) != w)
        break;
      m.emplace(h, std::move(v));
    }
  }
  std::fclose(f);
  return m;
}
bool write_spirv_cache(const std::filesystem::path& p, const std::vector<std::pair<uint64_t, const std::vector<uint32_t>*>>& all) {
  const std::string tmp = p.string() + ".tmp";
  FILE* f = std::fopen(tmp.c_str(), "wb");
  if (f == nullptr)
    return false;
  const uint32_t n = static_cast<uint32_t>(all.size());
  bool ok = std::fwrite("VKBS", 1, 4, f) == 4 && std::fwrite(&n, 4, 1, f) == 1;
  for (const auto& [h, v] : all) {
    const uint32_t w = static_cast<uint32_t>(v->size());
    ok = ok && std::fwrite(&h, 8, 1, f) == 1 && std::fwrite(&w, 4, 1, f) == 1 && std::fwrite(v->data(), 4, w, f) == w;
  }
  ok = std::fclose(f) == 0 && ok;
  std::error_code ec;
  std::filesystem::rename(tmp, p, ec);
  return ok && !ec;
}
std::vector<uint8_t> read_file(const std::filesystem::path& p) {
  std::vector<uint8_t> b;
  FILE* f = std::fopen(p.string().c_str(), "rb");
  if (f == nullptr)
    return b;
  uint8_t chunk[1 << 16];
  for (size_t n; (n = std::fread(chunk, 1, sizeof chunk, f)) != 0;)
    b.insert(b.end(), chunk, chunk + n);
  std::fclose(f);
  return b;
}
bool write_file(const std::filesystem::path& p, const void* d, size_t n) {
  const std::string tmp = p.string() + ".tmp";
  FILE* f = std::fopen(tmp.c_str(), "wb");
  if (f == nullptr)
    return false;
  bool ok = std::fwrite(d, 1, n, f) == n;
  ok = std::fclose(f) == 0 && ok;
  std::error_code ec;
  std::filesystem::rename(tmp, p, ec);
  return ok && !ec;
}
}  // namespace

namespace {
struct SpvModule {  // a distinct stage's SPIR-V: one library
  const std::vector<uint32_t>* words;
  bool vertex;
  uint32_t stages;  // (the first text's TEV stage count: the draw-cost pick)
};
}  // namespace
#include "vk_device.inl"

int main(int argc, char** argv) {
  std::filesystem::path cache, dump;
  unsigned threads = 4;
  int gpu = -1;
  bool device = true, drawCost = false, forms = false, perKeyLinks = true, ltoAll = false, monoAll = false, libsOn = true, unitLines = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string{}; };
    if (a == "--cache")
      cache = next();
    else if (a == "--dump")
      dump = next();
    else if (a == "--threads")
      threads = std::max(1, std::atoi(next().c_str()));
    else if (a == "--gpu")
      gpu = std::atoi(next().c_str());
    else if (a == "--no-device")
      device = false;
    else if (a == "--draw-cost")
      drawCost = true;
    else if (a == "--forms")
      forms = true;
    else if (a == "--lto")
      ltoAll = next() != "0";
    else if (a == "--mono")
      monoAll = next() != "0";
    else if (a == "--units")
      unitLines = next() != "0";
    else if (a == "--libs")
      libsOn = next() != "0";
    else if (a == "--per-key-links")
      perKeyLinks = next() != "0";
    else {
      std::fprintf(stderr, "vk_bench: unknown argument %s\n", a.c_str());
      return 2;
    }
  }
  if (cache.empty()) {
    std::fprintf(stderr, "vk_bench: --cache DIR is needed (a throwaway folder: the SPIR-V cache and the VkPipelineCache)\n");
    return 2;
  }
  std::filesystem::create_directories(cache);
  const double tStart = now_ms();
#ifdef _WIN32
  if (const char* v = std::getenv("APP_PRIORITY"); v != nullptr && v[0] == '1')  // (the house's timing rule: the player's priority)
    std::printf("vk_bench: prio 1 (ABOVE_NORMAL): %s\n", SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS) ? "set" : "NOT set");
#endif
  std::printf("vk_bench: render1-vk1; threads %u; cache %s\n", threads, cache.string().c_str());

  // ---- seed ----
  // (the device's uniform alignment the forms' blocks are rounded to: WebGPU's 256, the game's on both PCs)
  gfx::detail::resources().limits.minUniformBufferOffsetAlignment = 256;
  double t0 = now_ms(), c0 = cpu_ms();
  const std::vector<gx::PipelineConfig>& seed = fzr::imm_seed::all();
  row({"seed", seed.size(), seed.size(), now_ms() - t0, now_ms() - t0, cpu_ms() - c0});
  if (seed.empty()) {
    std::fprintf(stderr, "vk_bench: no seed beside the program (fzr_imm_seed.bin)\n");
    return 1;
  }
  // ---- keys ----
  const gfx::RenderTargetLayout target = scene_layout();
  t0 = now_ms(), c0 = cpu_ms();
  Keys keys = collect_keys(seed, target);
  {  // (render1-vk1 1b, the 304: a key canon'd ONCE, as a draw met in play is, against the seed's keys, canon'd when read and again
     // by the route: canon() must give a family key back unchanged, or one draw has two slots)
    std::vector<gx::PipelineConfig> raw;
    const auto path = (std::filesystem::path(argv[0]).parent_path() / "fzr_imm_seed.bin").string();
    if (fzr::imm_seed::read_file(path.c_str(), raw)) {
      std::unordered_set<uint64_t> twice, once;
      for (const auto& c : seed) {
        gx::PipelineConfig f = fzr::form_key::canonical(c);
        fzr::form_key::fold_blend(f);
        twice.insert(xxh3_hash(f));
      }
      size_t missing = 0;
      for (const auto& c : raw) {
        gx::PipelineConfig f = fzr::form_key::canonical(c);
        fzr::form_key::fold_blend(f);
        if (once.insert(xxh3_hash(f)).second && !twice.count(xxh3_hash(f)))
          ++missing;
      }
      std::printf("vk_bench: UNITS the seed's own records canon'd once: %zu slots, %zu of them not among the seed's (canon'd twice)\n",
                  once.size(), missing);
    }
  }
  row({"keys", keys.pipes.size(), keys.pipes.size(), now_ms() - t0, now_ms() - t0, cpu_ms() - c0});
  std::printf("vk_bench: UNITS seed keys %zu -> the route's jobs (folded states) %zu -> pipelines today (the Program key) %zu; no form %zu; "
              "alpha pass first %zu; distinct texts %zu\n",
              keys.seedKeys, keys.slots, keys.pipes.size(), keys.noForm, keys.alphaFirst, keys.texts.size());

  // ---- emit: the generator's GLSL, then each text's two stages ----
  t0 = now_ms(), c0 = cpu_ms();
  double sumW = run_jobs(keys.texts.size(), threads, [&](size_t i) {
    Text& t = keys.texts[i];
    t.text = fzr::text::text_from_program(t.key.program, t.key.cls, t.key.head);
  });
  row({"emit text", keys.texts.size(), keys.texts.size(), now_ms() - t0, sumW, cpu_ms() - c0});
  t0 = now_ms(), c0 = cpu_ms();
  std::atomic<uint32_t> stageFail{0};
  double sumG = run_jobs(keys.texts.size(), threads, [&](size_t i) {
    Text& t = keys.texts[i];
    t.glsl = fzr::text::stages(t.text);
    if ((t.glsl.vert.empty() || t.glsl.frag.empty()) && stageFail.fetch_add(1) < 5)
      std::fprintf(stderr, "vk_bench: text %zu has no vertex or fragment entry\n", i);
  });
  row({"stages", keys.texts.size(), keys.texts.size(), now_ms() - t0, sumG, cpu_ms() - c0});
  // ---- the SPIR-V cache: by each stage's source, as the renderer keys it ----
  t0 = now_ms();
  const auto spvPath = cache / "spirv.bin";
  const auto spvCache = read_spirv_cache(spvPath);
  const double tRead = now_ms() - t0;
  const auto stage_key = [](const Text& t, bool vertex) { return hash_s(vertex ? t.glsl.vert : t.glsl.frag) ^ (vertex ? 0x5653ull : 0x4653ull); };
  if (!dump.empty()) {
    std::filesystem::create_directories(dump);
    for (size_t i = 0; i < keys.texts.size(); ++i) {
      const Text& t = keys.texts[i];
      const std::string base = (dump / fmt::format("t{:04}_s{}", i, t.key.stages)).string();
      write_file(base + ".glsl", t.text.data(), t.text.size());
      write_file(base + ".vert", t.glsl.vert.data(), t.glsl.vert.size());
      write_file(base + ".frag", t.glsl.frag.data(), t.glsl.frag.size());
    }
    std::printf("vk_bench: dumped %zu texts to %s\n", keys.texts.size(), dump.string().c_str());
  }
  if (stageFail.load() != 0) {
    std::printf("vk_bench: FAIL %u texts without both stages\n", stageFail.load());
    return 1;
  }
  // ---- spirv: each distinct stage source not in the cache, through glslang ----
  std::vector<std::vector<uint32_t>> words(keys.texts.size() * 2);  // (text i: [2i] vertex, [2i + 1] fragment)
  struct Job {
    const std::string* src;
    bool vertex;
    std::vector<size_t> slots;
    Spirv out;
  };
  std::vector<Job> jobs;
  {
    std::unordered_map<uint64_t, size_t> jobOf;
    for (size_t i = 0; i < keys.texts.size(); ++i)
      for (int v = 1; v >= 0; --v) {
        const size_t slot = 2 * i + (v ? 0 : 1);
        if (const auto c = spvCache.find(stage_key(keys.texts[i], v != 0)); c != spvCache.end()) {
          words[slot] = c->second;
          continue;
        }
        const std::string& src = v ? keys.texts[i].glsl.vert : keys.texts[i].glsl.frag;
        auto [it, fresh] = jobOf.try_emplace(hash_s(src) ^ (v ? 0x5653ull : 0x4653ull), jobs.size());
        if (fresh)
          jobs.push_back(Job{&src, v != 0, {}, {}});
        jobs[it->second].slots.push_back(slot);
      }
  }
  t0 = now_ms(), c0 = cpu_ms();
  glslang::InitializeProcess();
  std::atomic<uint32_t> spvFail{0};
  double sumS = run_jobs(jobs.size(), threads, [&](size_t i) {
    Job& j = jobs[i];
    j.out = compile_glsl(*j.src, j.vertex);
    if (!j.out.error.empty() && spvFail.fetch_add(1) < 5)
      std::fprintf(stderr, "vk_bench: glslang refused a %s stage: %.2000s\n", j.vertex ? "vertex" : "fragment", j.out.error.c_str());
  });
  for (const auto& j : jobs)
    for (size_t slot : j.slots)
      words[slot] = j.out.words;
  if (!dump.empty())
    for (const auto& j : jobs)
      if (!j.out.error.empty()) {
        const size_t i = j.slots[0] / 2;
        const std::string p = (dump / fmt::format("t{:04}_s{}.{}.glslang", i, keys.texts[i].key.stages, j.vertex ? "vert" : "frag")).string();
        write_file(p, j.out.error.data(), j.out.error.size());
      }
  if (spvFail.load() != 0) {
    std::printf("vk_bench: FAIL glslang refused %u stage sources\n", spvFail.load());
    return 1;
  }
  const double tWrite0 = now_ms();
  if (!jobs.empty()) {
    std::vector<std::pair<uint64_t, const std::vector<uint32_t>*>> all;
    for (size_t i = 0; i < keys.texts.size(); ++i)
      for (int v = 1; v >= 0; --v)
        all.emplace_back(stage_key(keys.texts[i], v != 0), &words[2 * i + (v ? 0 : 1)]);
    write_spirv_cache(spvPath, all);
  }
  const double tWrite = now_ms() - tWrite0;
  row({"spirv (glslang)", keys.texts.size() * 2, jobs.size(), now_ms() - t0 + tRead, sumS + tRead + tWrite, cpu_ms() - c0});
  std::printf("vk_bench: spirv cache read %.1f ms (%zu entries), written %.1f ms\n", tRead, spvCache.size(), tWrite);
  // ---- the distinct modules (by their SPIR-V): one library each ----
  std::vector<SpvModule> mods;
  {
    std::unordered_map<uint64_t, uint32_t> of;
    for (size_t i = 0; i < keys.texts.size(); ++i)
      for (int v = 1; v >= 0; --v) {
        const auto& w = words[2 * i + (v ? 0 : 1)];
        const uint64_t h = xxh3_hash_s(w.data(), w.size() * 4, v ? 1 : 2);
        auto [it, fresh] = of.try_emplace(h, static_cast<uint32_t>(mods.size()));
        if (fresh)
          mods.push_back(SpvModule{&w, v != 0, keys.texts[i].key.stages});
        (v ? keys.texts[i].vs : keys.texts[i].fs) = it->second;
      }
  }
  size_t nVs = 0, nFs = 0;
  for (const auto& m : mods)
    (m.vertex ? nVs : nFs)++;
  std::printf("vk_bench: UNITS distinct vertex modules %zu, fragment modules %zu (of %zu texts)\n", nVs, nFs, keys.texts.size());
  if (!device) {
    std::printf("vk_bench: (no device) total %.1f ms\n", now_ms() - tStart);
    return 0;
  }
  return run_device(keys, mods, cache, threads, gpu, drawCost, perKeyLinks, ltoAll, monoAll, libsOn, unitLines, tStart, forms);
}
