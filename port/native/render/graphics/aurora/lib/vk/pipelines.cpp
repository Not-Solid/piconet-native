// THE BACKEND's PIPELINES (pipelines.hpp says what and why; render1-vk7's design, written by render1-vk10 from vk.cpp's first piece)
#include "pipelines.hpp"
#include "vk.hpp"

#include "../fzr/batch.hpp"
#include "../fzr/text.hpp"

#include "../screen/screen.hpp"
#include "../core.hpp"
#include "../internal.hpp"
#include "../io.hpp"
#include "../thread.hpp"
#include "textures.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#if defined(__linux__) && defined(__GLIBC__)
#include <malloc.h>
#endif

namespace aurora::vk {
namespace pipes {
namespace {
std::mutex g_tellLock;
std::unordered_map<const void*, Recipe> g_recipes;  // (by the told id: the route draw's / the batch item's pipeline names it)
std::unordered_map<uint64_t, std::string> g_texts;  // (by the text's hash: one copy a distinct text)


VkBlendFactor factor(gpu::BlendFactor f) {
  switch (f) {
  case gpu::BlendFactor::Zero: return VK_BLEND_FACTOR_ZERO;
  case gpu::BlendFactor::One: return VK_BLEND_FACTOR_ONE;
  case gpu::BlendFactor::Src: return VK_BLEND_FACTOR_SRC_COLOR;
  case gpu::BlendFactor::OneMinusSrc: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
  case gpu::BlendFactor::SrcAlpha: return VK_BLEND_FACTOR_SRC_ALPHA;
  case gpu::BlendFactor::OneMinusSrcAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  case gpu::BlendFactor::Dst: return VK_BLEND_FACTOR_DST_COLOR;
  case gpu::BlendFactor::OneMinusDst: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
  case gpu::BlendFactor::DstAlpha: return VK_BLEND_FACTOR_DST_ALPHA;
  case gpu::BlendFactor::OneMinusDstAlpha: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
  case gpu::BlendFactor::SrcAlphaSaturated: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
  case gpu::BlendFactor::Constant: return VK_BLEND_FACTOR_CONSTANT_COLOR;
  case gpu::BlendFactor::OneMinusConstant: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
  case gpu::BlendFactor::Src1: return VK_BLEND_FACTOR_SRC1_COLOR;
  case gpu::BlendFactor::OneMinusSrc1: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR;
  case gpu::BlendFactor::Src1Alpha: return VK_BLEND_FACTOR_SRC1_ALPHA;
  case gpu::BlendFactor::OneMinusSrc1Alpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA;
  default: return VK_BLEND_FACTOR_ONE;
  }
}
VkBlendOp blend_op(gpu::BlendOperation o) {
  switch (o) {
  case gpu::BlendOperation::Subtract: return VK_BLEND_OP_SUBTRACT;
  case gpu::BlendOperation::ReverseSubtract: return VK_BLEND_OP_REVERSE_SUBTRACT;
  case gpu::BlendOperation::Min: return VK_BLEND_OP_MIN;
  case gpu::BlendOperation::Max: return VK_BLEND_OP_MAX;
  default: return VK_BLEND_OP_ADD;
  }
}
VkCompareOp compare_op(gpu::CompareFunction c) {
  switch (c) {
  case gpu::CompareFunction::Never: return VK_COMPARE_OP_NEVER;
  case gpu::CompareFunction::Less: return VK_COMPARE_OP_LESS;
  case gpu::CompareFunction::Equal: return VK_COMPARE_OP_EQUAL;
  case gpu::CompareFunction::LessEqual: return VK_COMPARE_OP_LESS_OR_EQUAL;
  case gpu::CompareFunction::Greater: return VK_COMPARE_OP_GREATER;
  case gpu::CompareFunction::NotEqual: return VK_COMPARE_OP_NOT_EQUAL;
  case gpu::CompareFunction::GreaterEqual: return VK_COMPARE_OP_GREATER_OR_EQUAL;
  default: return VK_COMPARE_OP_ALWAYS;
  }
}
VkFormat vertex_format(gpu::VertexFormat f) {
  switch (f) {
  case gpu::VertexFormat::Uint8x2: return VK_FORMAT_R8G8_UINT;
  case gpu::VertexFormat::Uint8x4: return VK_FORMAT_R8G8B8A8_UINT;
  case gpu::VertexFormat::Sint8x2: return VK_FORMAT_R8G8_SINT;
  case gpu::VertexFormat::Sint8x4: return VK_FORMAT_R8G8B8A8_SINT;
  case gpu::VertexFormat::Unorm8x2: return VK_FORMAT_R8G8_UNORM;
  case gpu::VertexFormat::Unorm8x4: return VK_FORMAT_R8G8B8A8_UNORM;
  case gpu::VertexFormat::Snorm8x2: return VK_FORMAT_R8G8_SNORM;
  case gpu::VertexFormat::Snorm8x4: return VK_FORMAT_R8G8B8A8_SNORM;
  case gpu::VertexFormat::Uint16x2: return VK_FORMAT_R16G16_UINT;
  case gpu::VertexFormat::Uint16x4: return VK_FORMAT_R16G16B16A16_UINT;
  case gpu::VertexFormat::Sint16x2: return VK_FORMAT_R16G16_SINT;
  case gpu::VertexFormat::Sint16x4: return VK_FORMAT_R16G16B16A16_SINT;
  case gpu::VertexFormat::Unorm16x2: return VK_FORMAT_R16G16_UNORM;
  case gpu::VertexFormat::Unorm16x4: return VK_FORMAT_R16G16B16A16_UNORM;
  case gpu::VertexFormat::Snorm16x2: return VK_FORMAT_R16G16_SNORM;
  case gpu::VertexFormat::Snorm16x4: return VK_FORMAT_R16G16B16A16_SNORM;
  case gpu::VertexFormat::Float16x2: return VK_FORMAT_R16G16_SFLOAT;
  case gpu::VertexFormat::Float16x4: return VK_FORMAT_R16G16B16A16_SFLOAT;
  case gpu::VertexFormat::Float32: return VK_FORMAT_R32_SFLOAT;
  case gpu::VertexFormat::Float32x2: return VK_FORMAT_R32G32_SFLOAT;
  case gpu::VertexFormat::Float32x3: return VK_FORMAT_R32G32B32_SFLOAT;
  case gpu::VertexFormat::Float32x4: return VK_FORMAT_R32G32B32A32_SFLOAT;
  case gpu::VertexFormat::Uint32: return VK_FORMAT_R32_UINT;
  case gpu::VertexFormat::Uint32x2: return VK_FORMAT_R32G32_UINT;
  case gpu::VertexFormat::Uint32x3: return VK_FORMAT_R32G32B32_UINT;
  case gpu::VertexFormat::Uint32x4: return VK_FORMAT_R32G32B32A32_UINT;
  case gpu::VertexFormat::Sint32: return VK_FORMAT_R32_SINT;
  case gpu::VertexFormat::Sint32x2: return VK_FORMAT_R32G32_SINT;
  case gpu::VertexFormat::Sint32x3: return VK_FORMAT_R32G32B32_SINT;
  case gpu::VertexFormat::Sint32x4: return VK_FORMAT_R32G32B32A32_SINT;
  default: return VK_FORMAT_UNDEFINED;
  }
}
}  // namespace

void set_vertex_input(VkCommandBuffer cb, const Recipe& r) noexcept {
  if (r.vtxAttrs == 0) {
    vkCmdSetVertexInputEXT(cb, 0, nullptr, 0, nullptr);
    return;
  }
  VkVertexInputBindingDescription2EXT b{VK_STRUCTURE_TYPE_VERTEX_INPUT_BINDING_DESCRIPTION_2_EXT};
  b.binding = 0, b.stride = r.vtxStride, b.inputRate = VK_VERTEX_INPUT_RATE_VERTEX, b.divisor = 1;
  VkVertexInputAttributeDescription2EXT a[8];
  for (uint32_t i = 0; i < r.vtxAttrs; ++i) {
    a[i] = VkVertexInputAttributeDescription2EXT{VK_STRUCTURE_TYPE_VERTEX_INPUT_ATTRIBUTE_DESCRIPTION_2_EXT};
    a[i].location = r.va[i].location, a[i].binding = 0, a[i].format = r.va[i].format, a[i].offset = r.va[i].offset;
  }
  vkCmdSetVertexInputEXT(cb, 1, &b, r.vtxAttrs, a);
}

const Recipe* recipe(const void* id) noexcept {
  std::lock_guard lock{g_tellLock};
  const auto it = g_recipes.find(id);
  return it != g_recipes.end() ? &it->second : nullptr;  // (never erased: the map's nodes stay put)
}
// (render1-vk110) THE HDR HUD's TWIN's STATE (pipelines.hpp twin_of): the draw's recipe, its text (so its pipeline) the same
namespace {
std::unordered_map<const Recipe*, Recipe> g_twins;  // (under g_tellLock; nodes stay put)
}
const Recipe* twin_of(const Recipe& r) noexcept {
  std::lock_guard lock{g_tellLock};
  auto [it, fresh] = g_twins.try_emplace(&r, r);
  if (fresh) {
    Recipe& t = it->second;
    t.depthWrite = false, t.stencilMark = false, t.zMasks = false;
    for (uint32_t i = 0; i < 4; ++i)
      t.att[i] = Att{.blend = VK_FALSE, .mask = 0};
    t.att[0].blend = VK_TRUE;
    t.att[0].eq = {VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_MIN, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD};
    t.att[0].mask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    for (uint32_t i = 0; i < 4; ++i)
      t.attNoZ[i] = t.att[i];
  }
  return &it->second;
}

uint64_t formats_key(const Formats& f) noexcept {
  uint64_t k = f.count * 0x9E3779B97F4A7C15ull ^ static_cast<uint64_t>(f.depth);
  for (uint32_t i = 0; i < f.count; ++i)
    k = (k ^ static_cast<uint64_t>(f.color[i])) * 0x100000001B3ull;
  return k;
}

// ---- (render1-vk13) THE MAKING: every (text, target formats, layout kind) one pipeline: its two stages taken from the text
// (fzr::text::stages) and compiled (the SPIR-V cache first), a library a distinct stage (shared by every text and target that has it), the fragment
// output library a target, and the LTO link. Made AHEAD on worker threads from what the preparation tells (ahead()), the cover
// held until they are all made (making()); a draw meeting one not made yet makes it at once (make()), or waits for the worker
// already on it ----
namespace {
struct Key {
  uint64_t text, formats;
  bool own;
  auto operator<=>(const Key&) const = default;
};
struct Entry {
  uint8_t state = 0;  // 0 queued, 1 being made, 2 made (or failed: not made again)
  Formats f;
  Made m;
};
struct Job {
  Key k;
  Formats f;
};
std::mutex g_madeLock;  // (the entries, the queue, the counts)
std::condition_variable g_workCv, g_doneCv;
std::map<Key, Entry> g_made;
std::deque<Job> g_queue;
uint32_t g_busy = 0, g_workers = 0;
bool g_begun = false, g_saveWanted = false;
// (render1-vk25) the write asked by the cover's lift (settled()), and one being written (no lock held while it runs)
bool g_saveNow = false, g_saving = false;
// the clear's text id (no told text hashes to it) and its layout (made at begin)
constexpr uint64_t kClearText = 0xC1EAC1EAC1EAC1EAull;
// (render1-vk101) the pipelines their owners make (ahead_by / by): the maker of each id
std::unordered_map<uint64_t, MakeBy> g_by;
VkPipelineLayout g_clearLayout = VK_NULL_HANDLE;
// (render1-vk19, the Linux lane's ask) a drain that made nothing new writes nothing: no new SPIR-V (no stage compiled) and the
// VkPipelineCache's size as last written or read (RADV's grows with a new pipeline; NVIDIA's keeps one size, its new SPIR-V says it)
size_t g_pcBytesSaved = 0;
uint32_t g_saves = 0, g_savesSkipped = 0;
const Dev* g_dev = nullptr;
VkPipelineCache g_cache = VK_NULL_HANDLE;
VkPipeline g_vi = VK_NULL_HANDLE;
struct AheadCounts {
  uint32_t queued = 0, made = 0, failed = 0, inPlay = 0, waited = 0, afterDrain = 0;
  uint32_t stages = 0, stagesCached = 0, libraries = 0, outputs = 0;
  double beginMs = -1, firstMs = -1, drainMs = -1, makeMs = 0;
  double stagesMs = 0, spirvMs = 0, layoutMs = 0, libMs = 0, linkMs = 0;  // (the making's phases, summed over the threads)
  bool drained = false;
} g_ac;

double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// the SPIR-V cache (vk_bench's file form: "VKBS" count { u64 key, u32 words, words }), keyed by the stage's GLSL and its stage
std::mutex g_spvLock;
std::unordered_map<uint64_t, std::vector<uint32_t>> g_spv;
bool g_spvDirty = false;
// (render1-vk71) g_spv let go after the caches were written with nothing left to make (let_go_compile_data): read again from the file
// at the next ask, before anything is added, so a later write still holds every stage
bool g_spvLetGo = false;
std::filesystem::path g_dir;  // (the disk caches' folder; empty: none)
void read_spirv_cache(const std::filesystem::path& p);
void spv_back() {  // (g_spvLock held)
  if (g_spvLetGo) {
    g_spvLetGo = false;
    read_spirv_cache(g_dir / "vk_spirv.bin");
  }
}
uint64_t stage_key(const std::string& glsl, Stage st) { return std::hash<std::string_view>{}(glsl) ^ (st == Stage::Vertex ? 0x5653ull : 0x4653ull); }
std::vector<uint32_t> spirv_cached(const std::string& glsl, Stage st, uint64_t key, std::string& err) {
  {
    std::lock_guard lock{g_spvLock};
    spv_back();
    if (const auto it = g_spv.find(key); it != g_spv.end()) {
      std::lock_guard l2{g_madeLock};
      ++g_ac.stagesCached;
      return it->second;
    }
  }
  auto w = spirv_of(glsl, st, err);
  if (!w.empty()) {
    std::lock_guard lock{g_spvLock};
    spv_back();
    g_spv.emplace(key, w), g_spvDirty = true;
  }
  std::lock_guard l2{g_madeLock};
  ++g_ac.stages;
  return w;
}
void read_spirv_cache(const std::filesystem::path& p) {
  FILE* f = std::fopen(p.string().c_str(), "rb");
  if (f == nullptr)
    return;
  char magic[4];
  uint32_t n = 0;
  if (std::fread(magic, 1, 4, f) == 4 && std::memcmp(magic, "VKBS", 4) == 0 && std::fread(&n, 4, 1, f) == 1)
    for (uint32_t i = 0; i < n; ++i) {
      uint64_t h;
      uint32_t w;
      if (std::fread(&h, 8, 1, f) != 1 || std::fread(&w, 4, 1, f) != 1 || w > (1u << 24))
        break;
      std::vector<uint32_t> v(w);
      if (std::fread(v.data(), 4, w, f) != w)
        break;
      g_spv.emplace(h, std::move(v));
    }
  std::fclose(f);
}
bool write_file(const std::filesystem::path& p, const std::vector<uint8_t>& bytes) {
  const std::filesystem::path tmp = p.string() + ".tmp";
  FILE* f = std::fopen(tmp.string().c_str(), "wb");
  if (f == nullptr)
    return false;
  const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
  if (std::fclose(f) != 0 || !ok)
    return false;
  std::error_code ec;
  std::filesystem::rename(tmp, p, ec);
  return !ec;
}
// (a worker, once the queue is empty) both caches to disk where they changed
void save_caches() {
  if (g_dir.empty())
    return;
  std::vector<uint8_t> spv;
  {
    std::lock_guard lock{g_spvLock};
    if (g_spvDirty) {
      const uint32_t n = static_cast<uint32_t>(g_spv.size());
      spv.insert(spv.end(), {'V', 'K', 'B', 'S'});
      spv.insert(spv.end(), reinterpret_cast<const uint8_t*>(&n), reinterpret_cast<const uint8_t*>(&n) + 4);
      for (const auto& [h, v] : g_spv) {
        const uint32_t w = static_cast<uint32_t>(v.size());
        spv.insert(spv.end(), reinterpret_cast<const uint8_t*>(&h), reinterpret_cast<const uint8_t*>(&h) + 8);
        spv.insert(spv.end(), reinterpret_cast<const uint8_t*>(&w), reinterpret_cast<const uint8_t*>(&w) + 4);
        spv.insert(spv.end(), reinterpret_cast<const uint8_t*>(v.data()), reinterpret_cast<const uint8_t*>(v.data() + w));
      }
      g_spvDirty = false;
    }
  }
  size_t n = 0;
  const bool sized = vkGetPipelineCacheData(g_dev->dev, g_cache, &n, nullptr) == VK_SUCCESS;
  if (spv.empty() && (!sized || n == g_pcBytesSaved)) {
    ++g_savesSkipped;  // (nothing new made: no write)
    return;
  }
  const double t0 = now_ms();
  size_t pcBytes = 0;
  if (!spv.empty())
    (void)write_file(g_dir / "vk_spirv.bin", spv);
  if (sized && n != 0 && (n != g_pcBytesSaved || !spv.empty())) {  // (new SPIR-V: new pipelines, whatever the size says: NVIDIA's
                                                                  // cache keeps one size)
    std::vector<uint8_t> pc(n);
    if (vkGetPipelineCacheData(g_dev->dev, g_cache, &n, pc.data()) == VK_SUCCESS) {
      pc.resize(n), pcBytes = n;
      if (write_file(g_dir / "vk_pipeline_cache.bin", pc))
        g_pcBytesSaved = n;
    }
  }
  ++g_saves;
  std::fprintf(stderr, "[vk] pipelines: the caches written (%u, %u drains with nothing new not written) in %.0f ms: SPIR-V %zu bytes%s, "
               "the VkPipelineCache %zu bytes%s (%s)\n", g_saves, g_savesSkipped, now_ms() - t0, spv.size(), spv.empty() ? " (unchanged)" : "",
               pcBytes, pcBytes == 0 ? " (unchanged)" : "", g_dir.string().c_str());
}

// the libraries, made once a distinct stage (or target) and kept for the process
std::mutex g_libLock;
std::map<std::pair<uint64_t, VkPipelineLayout>, VkPipeline> g_libs;  // (by the stage's key and the layout)
std::map<uint64_t, VkPipeline> g_outputs;                            // (by target formats: the fragment output library)
VkPipeline stage_library(const Dev& d, VkGraphicsPipelineLibraryFlagsEXT part, uint64_t key, const std::vector<uint32_t>* words,
                         VkPipelineLayout pl) {
  {
    std::lock_guard lock{g_libLock};
    if (const auto it = g_libs.find({key, pl}); it != g_libs.end())
      return it->second;
  }
  // (two threads on one stage may both make it: the first kept, the other let go; nothing has used it)
  const VkShaderModule m = words != nullptr ? module_of(d, *words) : VK_NULL_HANDLE;
  const VkPipeline lib = library(d, g_cache, part, m, true, Formats{}, pl);
  if (m != VK_NULL_HANDLE)
    vkDestroyShaderModule(d.dev, m, nullptr);
  std::lock_guard lock{g_libLock};
  const auto [it, fresh] = g_libs.emplace(std::pair{key, pl}, lib);
  if (!fresh)
    vkDestroyPipeline(d.dev, lib, nullptr);
  else {
    std::lock_guard l2{g_madeLock};
    ++g_ac.libraries;
  }
  return it->second;
}
VkPipeline output_library(const Dev& d, const Formats& f) {
  const uint64_t fk = formats_key(f);
  std::lock_guard lock{g_libLock};
  auto& out = g_outputs[fk];
  if (out == VK_NULL_HANDLE) {
    out = library(d, g_cache, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_OUTPUT_INTERFACE_BIT_EXT, VK_NULL_HANDLE, true, f);
    std::lock_guard l2{g_madeLock};
    ++g_ac.outputs;
  }
  return out;
}

bool uint_format(VkFormat f) {
  switch (f) {
  case VK_FORMAT_R8_UINT: case VK_FORMAT_R8G8_UINT: case VK_FORMAT_R8G8B8A8_UINT: case VK_FORMAT_R16_UINT: case VK_FORMAT_R16G16_UINT:
  case VK_FORMAT_R16G16B16A16_UINT: case VK_FORMAT_R32_UINT: case VK_FORMAT_R32G32_UINT: case VK_FORMAT_R32G32B32A32_UINT: return true;
  default: return false;
  }
}
// the clear's pipeline for `f` (no lock held): the colour into the first target by its write mask, zero into the others (the draw
// sets which it writes), a uint target's zero as uvec4
Made make_clear(const Dev& d, const Formats& f) {
  Made out;
  out.tried = true;
  const std::string vs = "#version 460\nvoid main() {\n  const vec2 p[3] = vec2[](vec2(-1.0, 1.0), vec2(-1.0, -3.0), vec2(3.0, 1.0));\n"
                         "  gl_Position = vec4(p[gl_VertexIndex], 0.0, 1.0);\n}\n";
  std::string fs = "#version 460\nlayout(push_constant) uniform P { vec4 color; } p;\n", body;
  for (uint32_t i = 0; i < f.count; ++i) {
    const bool u = uint_format(f.color[i]);
    fs += "layout(location = " + std::to_string(i) + ") out " + (u ? "uvec4" : "vec4") + " o" + std::to_string(i) + ";\n";
    body += "  o" + std::to_string(i) + " = " + (i == 0 ? std::string("p.color") : u ? std::string("uvec4(0u)") : std::string("vec4(0.0)")) + ";\n";
  }
  fs += "void main() {\n" + body + "}\n";
  std::string err;
  const uint64_t vk = stage_key(vs, Stage::Vertex), fk = stage_key(fs, Stage::Fragment);
  const auto vw = spirv_cached(vs, Stage::Vertex, vk, err);
  const auto fw = err.empty() ? spirv_cached(fs, Stage::Fragment, fk, err) : std::vector<uint32_t>{};
  if (vw.empty() || fw.empty() || g_clearLayout == VK_NULL_HANDLE) {
    std::fprintf(stderr, "[vk] the clear's pipeline not made: %s\n", err.empty() ? "no layout" : err.c_str());
    return out;
  }
  const VkPipeline libs[4] = {g_vi, stage_library(d, VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT, vk, &vw, g_clearLayout),
                              stage_library(d, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT, fk, &fw, g_clearLayout),
                              output_library(d, f)};
  out.pipeline = link(d, g_cache, libs, true, g_clearLayout);
  return out;
}

// (render1-vk71) THE SPIR-V HELD IN MEMORY LET GO once the caches are written and nothing is left to make (a worker, g_madeLock not
// held): 31 MB the file holds; a form told later reads it back first (spv_back). (The stage libraries stay: destroying them after
// the links stopped the render worker on the 4090 at the next frame (run m-b3-60): a linked pipeline here still needs them.)
void let_go_compile_data() {
  size_t stages = 0, words = 0;
  if (!g_dir.empty()) {
    std::lock_guard lock{g_spvLock};
    if (!g_spvDirty && !g_spvLetGo) {
      for (const auto& [h, v] : g_spv)
        ++stages, words += v.size();
      std::unordered_map<uint64_t, std::vector<uint32_t>>{}.swap(g_spv);
      g_spvLetGo = true;
    }
  }
#if defined(__linux__) && defined(__GLIBC__)
  // (render1-vk71) the makers' and the driver's compile-time heap given back to the system: glibc keeps freed memory in each thread's
  // arena; one trim here, after the peak (nothing left to make), not in play
  malloc_trim(0);
#endif
  if (stages != 0)
    std::fprintf(stderr, "[vk] pipelines: the SPIR-V let go after the caches were written: %zu stages (%.1f MiB; read again from the file "
                 "if a form is told later)\n", stages, words * 4 / 1048576.0);
}

// one pipeline made (no lock held)
Made make_one(const Dev& d, const Key& k, const Formats& f) {
  if (k.text == kClearText)
    return make_clear(d, f);
  MakeBy fn = nullptr;
  {
    std::lock_guard lock{g_madeLock};
    if (const auto it = g_by.find(k.text); it != g_by.end())
      fn = it->second;
  }
  if (fn != nullptr) {
    Made out;
    out.tried = true;
    out.pipeline = fn(d, k.text, f);
    return out;
  }
  std::string text;
  {
    std::lock_guard lock{g_tellLock};
    if (const auto it = g_texts.find(k.text); it != g_texts.end())
      text = it->second;
  }
  Made out;
  out.tried = true;
  double t = now_ms();
  const auto lap = [&t](double& into) {
    const double n = now_ms();
    std::lock_guard lock{g_madeLock};
    into += n - t, t = n;
  };
  const auto st = fzr::text::stages(text);
  lap(g_ac.stagesMs);
  std::string err = st.vert.empty() || st.frag.empty() ? "no vertex or fragment entry" : "";
  std::vector<uint32_t> vw, fw;
  const uint64_t vk = stage_key(st.vert, Stage::Vertex), fk = stage_key(st.frag, Stage::Fragment);
  if (err.empty())
    vw = spirv_cached(st.vert, Stage::Vertex, vk, err);
  if (err.empty())
    fw = spirv_cached(st.frag, Stage::Fragment, fk, err);
  lap(g_ac.spirvMs);
  const sets::Layout* lay = k.own && err.empty() ? sets::layout_of(d, st.vert, st.frag) : nullptr;
  if (!err.empty() || vw.empty() || fw.empty() || (k.own && (lay == nullptr || lay->layout == VK_NULL_HANDLE))) {
    std::fprintf(stderr, "[vk] text %016llx not made%s: %s\n", (unsigned long long)k.text, k.own ? " (own layout)" : "", err.c_str());
    return out;
  }
  lap(g_ac.layoutMs);
  const VkPipelineLayout pl = lay != nullptr ? lay->layout : VK_NULL_HANDLE;
  const VkPipeline libs[4] = {g_vi, stage_library(d, VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT, vk, &vw, pl),
                              stage_library(d, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT, fk, &fw, pl),
                              output_library(d, f)};
  lap(g_ac.libMs);
  out.pipeline = link(d, g_cache, libs, true, pl);
  lap(g_ac.linkMs);
  out.layout = lay;
  return out;
}
// (g_madeLock held) an entry's end: made, the waiters woken; the last of the queue's made: the drain said, the caches saved
void finished(std::unique_lock<std::mutex>& lock, Entry& e, const Made& m, double ms) {
  e.m = m, e.state = 2;
  g_ac.makeMs += ms;
  (m.pipeline != VK_NULL_HANDLE ? g_ac.made : g_ac.failed) += 1;
  g_doneCv.notify_all();
  (void)lock;
}
void worker_main() {
  thread::set_below_normal(thread::own_handle(), true);  // (decision 38: the game's threads first)
  std::unique_lock lock{g_madeLock};
  for (;;) {
    // (render1-vk25) under a cover the caches wait for its lift's word (settled(): g_saveNow), so a cold start writes them once
    const auto saveDue = [] {
      return g_saveWanted && g_busy == 0 && !g_saving && (g_saveNow || !(fzr::cover_holding() || fzr::layout_cover_holding()));
    };
    g_workCv.wait(lock, [&] { return !g_queue.empty() || saveDue(); });
    if (g_queue.empty()) {
      if (saveDue()) {
        g_saveWanted = false, g_saveNow = false, g_saving = true;
        lock.unlock();
        save_caches();
        lock.lock();
        g_saving = false;
        if (g_queue.empty() && g_busy == 0 && !g_saveWanted) {  // (render1-vk71: nothing left to make: the SPIR-V let go)
          lock.unlock();
          let_go_compile_data();
          lock.lock();
        }
        g_doneCv.notify_all();
      }
      continue;
    }
    const Job j = g_queue.front();
    g_queue.pop_front();
    Entry& e = g_made[j.k];
    if (e.state != 0)
      continue;  // (taken by a draw meanwhile)
    e.state = 1, ++g_busy;
    lock.unlock();
    const double t0 = now_ms();
    const Made m = make_one(*g_dev, j.k, j.f);
    const double ms = now_ms() - t0;
    lock.lock();
    --g_busy;
    if (!fzr::cover_holding() && !fzr::layout_cover_holding())
      ++g_ac.afterDrain;  // (made ahead after the cover lifted: a form told late)
    finished(lock, e, m, ms);
    if (g_queue.empty() && g_busy == 0) {
      // (each time the queue empties, the first 8: the cover's making ends at one of them)
      static uint32_t s_drains = 0;
      g_ac.drained = true, g_ac.drainMs = now_ms();
      std::string kinds;
      if (s_drains < 8) {  // (the target kinds: pipelines a target formats set, and the distinct texts)
        std::map<uint64_t, std::pair<uint32_t, Formats>> by;
        std::map<uint64_t, uint32_t> texts;
        for (const auto& [k, e] : g_made)
          ++by[k.formats].first, by[k.formats].second = e.f, ++texts[k.text];
        kinds = " texts " + std::to_string(texts.size()) + "; by target:";
        for (const auto& [fk, n] : by) {
          kinds += " [" + std::to_string(n.second.count) + " colour";
          for (uint32_t i = 0; i < n.second.count; ++i)
            kinds += " " + std::to_string(static_cast<int>(n.second.color[i]));
          kinds += ", depth " + std::to_string(static_cast<int>(n.second.depth)) + "] " + std::to_string(n.first);
        }
      }
      if (s_drains++ < 8)
        std::fprintf(stderr,
                     "[vk] pipelines MADE AHEAD (the queue empty, %u): %u (%u failed) of %u told, %.0f ms wall from the first told (%.0f ms "
                     "of making on %u threads: stages %.0f, SPIR-V %.0f, layouts %.0f, libraries %.0f, links %.0f); stages compiled %u, from the SPIR-V "
                     "cache %u; libraries %u + %u output; made by a draw %u;%s\n",
                     s_drains, g_ac.made, g_ac.failed, g_ac.queued, g_ac.drainMs - g_ac.firstMs, g_ac.makeMs, g_workers, g_ac.stagesMs, g_ac.spirvMs, g_ac.layoutMs, g_ac.libMs, g_ac.linkMs, g_ac.stages,
                     g_ac.stagesCached, g_ac.libraries, g_ac.outputs, g_ac.inPlay, kinds.c_str());
      g_saveWanted = true;
      g_workCv.notify_all();
    }
  }
}
// (g_madeLock held) a job queued for (text, formats, kind), once
void queue(const Key& k, const Formats& f) {
  const auto [it, fresh] = g_made.try_emplace(k);
  if (!fresh)
    return;
  it->second.f = f;
  g_queue.push_back({k, f});
  ++g_ac.queued;
  if (g_ac.firstMs < 0)
    g_ac.firstMs = now_ms();
  g_workCv.notify_one();
}
}  // namespace

void begin(const Dev& d) noexcept {
  std::unique_lock lock{g_madeLock};
  if (g_begun)
    return;
  g_dev = &d;
  if (const char* dir = core::config().dataDir; dir != nullptr && *dir != 0) {
    g_dir = io::fs_path_from_string(dir);
    std::error_code ec;
    std::filesystem::create_directories(g_dir, ec);
  }
  const double t0 = now_ms();
  std::vector<uint8_t> initial;
  if (!g_dir.empty()) {
    read_spirv_cache(g_dir / "vk_spirv.bin");
    if (FILE* f = std::fopen((g_dir / "vk_pipeline_cache.bin").string().c_str(), "rb")) {
      uint8_t chunk[1 << 16];
      for (size_t n; (n = std::fread(chunk, 1, sizeof chunk, f)) != 0;)
        initial.insert(initial.end(), chunk, chunk + n);
      std::fclose(f);
    }
  }
  VkPipelineCacheCreateInfo pc{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
  pc.initialDataSize = initial.size(), pc.pInitialData = initial.empty() ? nullptr : initial.data();
  if (vkCreatePipelineCache(d.dev, &pc, nullptr, &g_cache) != VK_SUCCESS) {
    pc.initialDataSize = 0, pc.pInitialData = nullptr;  // (a cache the driver refuses: an empty one)
    (void)vkCreatePipelineCache(d.dev, &pc, nullptr, &g_cache);
  }
  if (size_t n = 0; vkGetPipelineCacheData(d.dev, g_cache, &n, nullptr) == VK_SUCCESS)
    g_pcBytesSaved = n;  // (as read: written again only once it grew)
  g_vi = library(d, g_cache, VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT, VK_NULL_HANDLE, true);
  {  // (render1-vk25) the clear's layout: its colour, 16 bytes for the fragment stage
    const VkPushConstantRange pr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16};
    VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    lc.pushConstantRangeCount = 1, lc.pPushConstantRanges = &pr;
    if (vkCreatePipelineLayout(d.dev, &lc, nullptr, &g_clearLayout) != VK_SUCCESS)
      g_clearLayout = VK_NULL_HANDLE;
  }
  g_ac.beginMs = now_ms();
  const uint32_t hc = std::max(1u, std::thread::hardware_concurrency());
  g_workers = std::clamp<uint32_t>(hc / 2, 2, 8);
  for (uint32_t i = 0; i < g_workers; ++i)
    std::thread(worker_main).detach();
  g_begun = true;
  std::fprintf(stderr, "[vk] pipelines: %u makers; the disk caches read in %.0f ms from %s: SPIR-V %zu stages, VkPipelineCache %zu bytes; %u told before\n",
               g_workers, g_ac.beginMs - t0, g_dir.empty() ? "(no cache folder)" : g_dir.string().c_str(), g_spv.size(), initial.size(),
               g_ac.queued);
  g_workCv.notify_all();
}

void ahead(const void* id, bool own) noexcept {
  if (id == nullptr)
    return;
  Key k{};
  Formats f;
  {
    std::lock_guard lock{g_tellLock};
    const auto it = g_recipes.find(id);
    if (it == g_recipes.end())
      return;
    if (!it->second.fragment)
      return;  // (a form with no fragment stage (a depth-only target's): not drawn on this backend, the owner 11-26: no real shadows)
    k = {it->second.text, formats_key(it->second.f), own}, f = it->second.f;
  }
  std::lock_guard lock{g_madeLock};
  queue(k, f);
  if (f.count != 0)
    queue({kClearText, k.formats, false}, f);  // (render1-vk25: the target's clear, once a formats)
}

bool making() noexcept {
  std::lock_guard lock{g_madeLock};
  return !g_queue.empty() || g_busy != 0;
}

bool settled() noexcept {
  std::lock_guard lock{g_madeLock};
  if (!g_queue.empty() || g_busy != 0 || g_saving)
    return false;
  if (!g_saveWanted)
    return true;
  if (!g_saveNow) {
    g_saveNow = true;
    g_workCv.notify_one();
  }
  return false;
}

Clear clear(const Formats& f) noexcept {
  Recipe r;
  r.text = kClearText;
  Made m = made(r, f, false);
  if (!m.tried) {
    uint32_t n = 0, failed = 0;
    make({&r}, f, false, n, failed);
    m = made(r, f, false);
  }
  return {m.pipeline, g_clearLayout};
}

void ahead_by(uint64_t id, const Formats& f, MakeBy fn) noexcept {
  std::lock_guard lock{g_madeLock};
  g_by.emplace(id, fn);
  queue({id, formats_key(f), false}, f);
}

VkPipeline by(uint64_t id, const Formats& f, MakeBy fn, uint32_t& now) noexcept {
  now = 0;
  Recipe r;
  r.text = id;
  {
    std::lock_guard lock{g_madeLock};
    g_by.emplace(id, fn);
  }
  if (const Made m = made(r, f, false); m.tried)
    return m.pipeline;
  uint32_t n = 0, failed = 0;
  make({&r}, f, false, n, failed);
  now = n + failed;
  return made(r, f, false).pipeline;
}

Made made(const Recipe& r, const Formats& f, bool own) noexcept {
  std::lock_guard lock{g_madeLock};
  const auto it = g_made.find({r.text, formats_key(f), own});
  return it != g_made.end() && it->second.state == 2 ? it->second.m : Made{};
}

void make(const std::vector<const Recipe*>& recipes, const Formats& f, bool own, uint32_t& made, uint32_t& failed) noexcept {
  const uint64_t fk = formats_key(f);
  std::vector<Key> mine, waits;
  {
    std::lock_guard lock{g_madeLock};
    for (const Recipe* r : recipes) {
      const Key k{r->text, fk, own};
      if (std::find(mine.begin(), mine.end(), k) != mine.end() || std::find(waits.begin(), waits.end(), k) != waits.end())
        continue;  // (two recipes of one text)
      auto [it, fresh] = g_made.try_emplace(k);
      Entry& e = it->second;
      if (fresh)
        e.f = f;
      if (e.state == 0)
        e.state = 1, mine.push_back(k);  // (queued or new: made here, now; the queue's job finds it taken)
      else if (e.state == 1)
        waits.push_back(k);
    }
  }
  for (const Key& k : mine) {
    const double t0 = now_ms();
    const Made m = make_one(*g_dev, k, f);
    const double ms = now_ms() - t0;
    std::unique_lock lock{g_madeLock};
    ++g_ac.inPlay;
    finished(lock, g_made[k], m, ms);
    (m.pipeline != VK_NULL_HANDLE ? made : failed) += 1;
    g_saveWanted = true;
    g_workCv.notify_one();
  }
  if (!waits.empty()) {
    std::unique_lock lock{g_madeLock};
    for (const Key& k : waits) {
      g_doneCv.wait(lock, [&] { return g_made[k].state == 2; });
      ++g_ac.waited;
      (g_made[k].m.pipeline != VK_NULL_HANDLE ? made : failed) += 1;
    }
  }
}

std::string line() noexcept {
  std::lock_guard lock{g_madeLock};
  char b[512];
  std::snprintf(b, sizeof b,
                "pipelines: %u told ahead, %u made (%u failed) in %.0f ms of making; made by a draw %u, waited for by a draw %u, made after "
                "the lift %u; queued now %zu, being made %u; stages compiled %u, from the cache %u; libraries %u + %u output",
                g_ac.queued, g_ac.made, g_ac.failed, g_ac.makeMs, g_ac.inPlay, g_ac.waited, g_ac.afterDrain, g_queue.size(), g_busy,
                g_ac.stages, g_ac.stagesCached, g_ac.libraries, g_ac.outputs);
  return b;
}

void set_draw_state(VkCommandBuffer cb, const Recipe& r, uint32_t count, bool depthTarget, bool stencilTarget) noexcept {
  vkCmdSetCullMode(cb, r.cull);
  vkCmdSetFrontFace(cb, r.front);
  vkCmdSetPrimitiveTopology(cb, r.topology);
  vkCmdSetDepthBiasEnable(cb, r.bias != 0 || r.slope != 0 ? VK_TRUE : VK_FALSE);
  vkCmdSetDepthBias(cb, r.bias, r.clamp, r.slope);
  vkCmdSetDepthTestEnable(cb, depthTarget && r.depth ? VK_TRUE : VK_FALSE);
  vkCmdSetDepthWriteEnable(cb, depthTarget && r.depthWrite ? VK_TRUE : VK_FALSE);
  vkCmdSetDepthCompareOp(cb, r.compare);
  const bool mark = stencilTarget && r.stencilMark;
  vkCmdSetStencilTestEnable(cb, mark ? VK_TRUE : VK_FALSE);
  vkCmdSetStencilOp(cb, VK_STENCIL_FACE_FRONT_AND_BACK, VK_STENCIL_OP_KEEP, mark ? VK_STENCIL_OP_INCREMENT_AND_CLAMP : VK_STENCIL_OP_KEEP,
                    VK_STENCIL_OP_KEEP, VK_COMPARE_OP_ALWAYS);
  if (count == 0)
    return;
  VkBool32 en[4];
  VkColorBlendEquationEXT eq[4];
  VkColorComponentFlags masks[4];
  for (uint32_t i = 0; i < count; ++i)
    en[i] = r.att[i].blend, eq[i] = r.att[i].eq, masks[i] = r.att[i].mask;
  vkCmdSetColorBlendEnableEXT(cb, 0, count, en);
  vkCmdSetColorBlendEquationEXT(cb, 0, count, eq);
  vkCmdSetColorWriteMaskEXT(cb, 0, count, masks);
}

void set_draw_z(VkCommandBuffer cb, const Recipe& r, uint32_t z, uint32_t count, bool depthTarget) noexcept {
  if ((z & 1u) == 0)
    return;
  const uint32_t cull = z >> 8 & 3u;
  vkCmdSetCullMode(cb, cull == 1 ? VK_CULL_MODE_FRONT_BIT : cull == 2 ? VK_CULL_MODE_BACK_BIT : cull == 3 ? VK_CULL_MODE_FRONT_AND_BACK
                                                                                                       : VK_CULL_MODE_NONE);
  const bool test = depthTarget && r.depth && (z & 2u) != 0;
  vkCmdSetDepthTestEnable(cb, test ? VK_TRUE : VK_FALSE);
  vkCmdSetDepthWriteEnable(cb, test && (z & 4u) != 0 ? VK_TRUE : VK_FALSE);
  vkCmdSetDepthCompareOp(cb, compare_op(static_cast<gpu::CompareFunction>(z >> 4 & 15u)));
  if ((z & 4u) != 0 || !r.zMasks || count == 0)
    return;
  VkBool32 en[4];
  VkColorBlendEquationEXT eq[4];
  VkColorComponentFlags masks[4];
  for (uint32_t i = 0; i < count; ++i)
    en[i] = r.attNoZ[i].blend, eq[i] = r.attNoZ[i].eq, masks[i] = r.attNoZ[i].mask;
  vkCmdSetColorBlendEnableEXT(cb, 0, count, en);
  vkCmdSetColorBlendEquationEXT(cb, 0, count, eq);
  vkCmdSetColorWriteMaskEXT(cb, 0, count, masks);
}
DrawZ draw_z(const Recipe& r, uint32_t z) noexcept {
  DrawZ d;
  d.depth = r.depth, d.depthWrite = r.depth && r.depthWrite, d.compare = r.compare, d.att = r.att;
  if ((z & 1u) == 0)
    return d;
  d.depth = r.depth && (z & 2u) != 0, d.depthWrite = d.depth && (z & 4u) != 0;
  d.compare = compare_op(static_cast<gpu::CompareFunction>(z >> 4 & 15u));
  if ((z & 4u) == 0 && r.zMasks)
    d.att = r.attNoZ;
  return d;
}
}  // namespace pipes

void make_ahead(const void* id, bool own) noexcept { pipes::ahead(id, own); }
bool making_ahead() noexcept { return pipes::making(); }
bool caches_settled() noexcept { return pipes::settled(); }
std::string pipelines_line() noexcept { return pipes::line(); }

void tell_pipeline(const void* pipeline, const std::string& text, const gpu::RenderPipelineDescriptor& d,
                   const gpu::FragmentState* noDepthWrite) noexcept {
  using namespace pipes;
  Recipe r;
  r.text = std::hash<std::string_view>{}(text);
  r.discards = text.find("discard;") != std::string::npos;
  switch (d.primitive.topology) {
  case gpu::PrimitiveTopology::PointList: r.topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; break;
  case gpu::PrimitiveTopology::LineList: r.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; break;
  case gpu::PrimitiveTopology::LineStrip: r.topology = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; break;
  case gpu::PrimitiveTopology::TriangleStrip: r.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; break;
  default: r.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; break;
  }
  r.cull = d.primitive.cullMode == gpu::CullMode::Front  ? VK_CULL_MODE_FRONT_BIT
           : d.primitive.cullMode == gpu::CullMode::Back ? VK_CULL_MODE_BACK_BIT
                                                          : VK_CULL_MODE_NONE;
  r.front = d.primitive.frontFace == gpu::FrontFace::CW ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
  if (d.depthStencil != nullptr) {
    const auto& ds = *d.depthStencil;
    r.depth = true;
    r.depthWrite = ds.depthWriteEnabled == gpu::OptionalBool::True;
    r.compare = compare_op(ds.depthCompare);
    r.bias = static_cast<float>(ds.depthBias), r.slope = ds.depthBiasSlopeScale, r.clamp = ds.depthBiasClamp;
    r.stencilMark = ds.stencilFront.passOp == gpu::StencilOperation::IncrementClamp;
  }
  if (d.vertex.bufferCount != 0 && d.vertex.buffers != nullptr) {  // (buffer 0: the GX path's one vertex buffer)
    const auto& vb = d.vertex.buffers[0];
    r.vtxStride = static_cast<uint32_t>(vb.arrayStride);
    for (size_t i = 0; i < vb.attributeCount && r.vtxAttrs < 8; ++i) {
      const VkFormat f = vertex_format(vb.attributes[i].format);
      if (f != VK_FORMAT_UNDEFINED)
        r.va[r.vtxAttrs++] = {vb.attributes[i].shaderLocation, static_cast<uint32_t>(vb.attributes[i].offset), f};
    }
  }
  // (render1-vk13) the target formats it is made for (the target layout's: the pass kinds the code made it for)
  if (d.fragment != nullptr)
    for (uint32_t i = 0; i < std::min<uint32_t>(static_cast<uint32_t>(d.fragment->targetCount), 4); ++i)
      r.f.color[i] = format_of_wgpu(static_cast<uint32_t>(d.fragment->targets[i].format));
  r.f.count = d.fragment != nullptr ? std::min<uint32_t>(static_cast<uint32_t>(d.fragment->targetCount), 4) : 0;
  for (uint32_t i = r.f.count; i < 4; ++i)
    r.f.color[i] = VK_FORMAT_UNDEFINED;
  r.f.depth = d.depthStencil != nullptr ? format_of_wgpu(static_cast<uint32_t>(d.depthStencil->format)) : VK_FORMAT_UNDEFINED;
  r.fragment = d.fragment != nullptr;
  if (d.fragment != nullptr) {
    r.count = std::min<uint32_t>(static_cast<uint32_t>(d.fragment->targetCount), 4);
    for (uint32_t i = 0; i < r.count; ++i) {
      const auto& t = d.fragment->targets[i];
      r.att[i].mask = static_cast<VkColorComponentFlags>(static_cast<uint32_t>(t.writeMask) & 0xF);
      if (t.blend != nullptr) {
        r.att[i].blend = VK_TRUE;
        r.att[i].eq = {factor(t.blend->color.srcFactor), factor(t.blend->color.dstFactor), blend_op(t.blend->color.operation),
                       factor(t.blend->alpha.srcFactor), factor(t.blend->alpha.dstFactor), blend_op(t.blend->alpha.operation)};
      }
    }
  }
  for (uint32_t i = 0; i < 4; ++i)
    r.attNoZ[i] = r.att[i];
  if (noDepthWrite != nullptr)  // (render1-vk52: the targets of a draw that writes no depth)
    for (uint32_t i = 0; i < std::min<uint32_t>(static_cast<uint32_t>(noDepthWrite->targetCount), r.count); ++i) {
      const auto& t = noDepthWrite->targets[i];
      Att& a = r.attNoZ[i];
      a = Att{};
      a.mask = static_cast<VkColorComponentFlags>(static_cast<uint32_t>(t.writeMask) & 0xF);
      if (t.blend != nullptr) {
        a.blend = VK_TRUE;
        a.eq = {factor(t.blend->color.srcFactor), factor(t.blend->color.dstFactor), blend_op(t.blend->color.operation),
                factor(t.blend->alpha.srcFactor), factor(t.blend->alpha.dstFactor), blend_op(t.blend->alpha.operation)};
      }
      r.zMasks = r.zMasks || std::memcmp(&a, &r.att[i], sizeof a) != 0;
    }
  std::lock_guard lock{g_tellLock};
  g_recipes[pipeline] = r;
  g_texts.try_emplace(r.text, text);
}
}  // namespace aurora::vk
