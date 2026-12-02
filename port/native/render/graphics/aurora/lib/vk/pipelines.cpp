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
#include <array>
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
  uint64_t blend = 0;  // ((amd-3) safe level 2: blend_key's static blend; 0 below it)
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

// (amd-072) A PIPELINE THE DRIVER REFUSED (vkCreateGraphicsPipelines not VK_SUCCESS for a library or a link of the game's): before,
// VKCHECK ended the process from the maker thread (exit 3, its exit handlers run there while the game and the other makers went on,
// no word to the player). Now the entry fails (counted, never made again), one line a refusal, and the FIRST refusal's words are
// kept for the host (pipelines_refused: the start stops with the player's message under the preparing screen, app_main.c
// start_gate). AURORA_TEST_PIPELINE_FAIL=1 (a test of that message): the first link of a told form is counted as refused with
// VK_ERROR_INITIALIZATION_FAILED, the driver not called.
std::atomic<bool> g_refused{false};
char g_refusedWords[400];
std::atomic<uint32_t> g_refusals{0};
const char* result_name(VkResult r) {
  switch (r) {
  case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
  case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
  case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
  case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
  case VK_ERROR_INVALID_SHADER_NV: return "VK_ERROR_INVALID_SHADER_NV";
  case VK_PIPELINE_COMPILE_REQUIRED: return "VK_PIPELINE_COMPILE_REQUIRED";
  default: return "a refusal";
  }
}
void refused(const Dev& d, const char* what, uint64_t text, VkResult r) {
  const uint32_t n = g_refusals.fetch_add(1, std::memory_order_relaxed) + 1;
  std::fprintf(stderr, "[vk] pipelines: REFUSED BY THE DRIVER (%u): %s of text %016llx: vkCreateGraphicsPipelines returned %d (%s)\n", n,
               what, static_cast<unsigned long long>(text), static_cast<int>(r), result_name(r));
  static std::once_flag s_once;
  std::call_once(s_once, [&] {
    std::snprintf(g_refusedWords, sizeof g_refusedWords, "vkCreateGraphicsPipelines returned %d, %s, for %s on %s", static_cast<int>(r),
                  result_name(r), what, d.props.deviceName);
    g_refused.store(true, std::memory_order_release);
  });
}
bool test_refuse_first_link() {
  static const bool on = std::getenv("AURORA_TEST_PIPELINE_FAIL") != nullptr && std::getenv("AURORA_TEST_PIPELINE_FAIL")[0] == '1';
  static std::atomic<bool> s_done{false};
  return on && !s_done.exchange(true);
}
// (amd-072) AURORA_VK_TRY's experiments (vk.hpp vk_try): the cache the game's libraries and links are made with ("nocache": none),
// and the one-at-a-time lock ("serial")
VkPipelineCache try_cache() { return vk_try("nocache") ? VK_NULL_HANDLE : g_cache; }
std::mutex g_serialLock;
std::unique_lock<std::mutex> try_serial() { return vk_try("serial") ? std::unique_lock{g_serialLock} : std::unique_lock<std::mutex>{}; }
// (rel-072) A stage library's shader module is KEPT for the process, as its library is (the EFB copies' way, post_vk: their modules
// live past the LTO link): the likely step around AMD's Windows driver crashing in our links (amd-072 STATE "driver side" 1: a
// driver that keeps a pointer into the module's SPIR-V reads freed memory at the link). Never destroyed: like the libraries, the
// links and g_cache, the modules end with the process (the device is never destroyed; the detached makers may be linking at any
// shutdown). AURORA_VK_TRY's "dropmod" gives the old way (the module destroyed as soon as its library is made).
std::mutex g_keptModulesLock;
std::vector<VkShaderModule> g_keptModules;

// the libraries, made once a distinct stage (or target) and kept for the process
std::mutex g_libLock;
std::map<std::pair<uint64_t, VkPipelineLayout>, VkPipeline> g_libs;  // (by the stage's key and the layout)
std::map<uint64_t, VkPipeline> g_outputs;                            // (by target formats: the fragment output library)
// (amd-072) `f`: the target's formats, given to the library only under AURORA_VK_TRY's stagefmt (an experiment: then a library a
// stage and target, its key mixed with the formats'); else the default Formats{} as before
VkPipeline stage_library(const Dev& d, VkGraphicsPipelineLibraryFlagsEXT part, uint64_t key, const std::vector<uint32_t>* words,
                         VkPipelineLayout pl, const Formats& f) {
  const bool targetFormats = vk_try("stagefmt");
  if (targetFormats)
    key = (key ^ formats_key(f)) * 0x100000001B3ull;
  {
    std::lock_guard lock{g_libLock};
    if (const auto it = g_libs.find({key, pl}); it != g_libs.end())
      return it->second;
  }
  // (two threads on one stage may both make it: the first kept, the other let go; nothing has used it)
  const VkShaderModule m = words != nullptr ? module_of(d, *words) : VK_NULL_HANDLE;
  VkResult r = VK_SUCCESS;
  VkPipeline lib = VK_NULL_HANDLE;
  {
    const auto serial = try_serial();
    lib = library(d, try_cache(), part, m, true, targetFormats ? f : Formats{}, pl, &r);
  }
  // (rel-072) the module goes with its library: kept while the library is kept (a twin let go: its module too); "dropmod" (or no
  // library): destroyed here, as soon as the library is made, as before 0.7.2
  VkShaderModule keptModule = m;
  if (m != VK_NULL_HANDLE && (lib == VK_NULL_HANDLE || vk_try("dropmod")))
    vkDestroyShaderModule(d.dev, m, nullptr), keptModule = VK_NULL_HANDLE;
  if (lib == VK_NULL_HANDLE) {  // (amd-072: not kept: the entry that asked fails)
    refused(d, part == VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT ? "a vertex stage's library" : "a fragment stage's library",
            key, r);
    return VK_NULL_HANDLE;
  }
  std::lock_guard lock{g_libLock};
  const auto [it, fresh] = g_libs.emplace(std::pair{key, pl}, lib);
  const bool keep = fresh || vk_try("keepdup");  // ("keepdup": the twin kept for the process, never destroyed)
  if (!keep)
    vkDestroyPipeline(d.dev, lib, nullptr);
  if (keptModule != VK_NULL_HANDLE) {
    if (keep) {
      std::lock_guard kept{g_keptModulesLock};
      g_keptModules.push_back(keptModule);
    } else {
      vkDestroyShaderModule(d.dev, keptModule, nullptr);
    }
  }
  if (fresh) {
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
    VkResult r = VK_SUCCESS;
    const auto serial = try_serial();
    out = library(d, try_cache(), VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_OUTPUT_INTERFACE_BIT_EXT, VK_NULL_HANDLE, true, f, VK_NULL_HANDLE,
                  &r);
    if (out == VK_NULL_HANDLE) {
      refused(d, "a target's output library", fk, r);
      return VK_NULL_HANDLE;
    }
    std::lock_guard l2{g_madeLock};
    ++g_ac.outputs;
  }
  return out;
}
// (amd-072) the link of four libraries, any of them refused (null): not asked of the driver, the entry fails
VkPipeline link_made(const Dev& d, const VkPipeline libs[4], VkPipelineLayout pl, uint64_t text, const Formats& f) {
  for (int i = 0; i < 4; ++i)
    if (libs[i] == VK_NULL_HANDLE)
      return VK_NULL_HANDLE;
  if (text != kClearText && test_refuse_first_link()) {
    refused(d, "a link (AURORA_TEST_PIPELINE_FAIL: not asked of the driver)", text, VK_ERROR_INITIALIZATION_FAILED);
    return VK_NULL_HANDLE;
  }
  VkResult r = VK_SUCCESS;
  VkPipeline p = VK_NULL_HANDLE;
  {
    const auto serial = try_serial();
    // ("nolto": a fast link, the libraries' own code; "linkfmt": the target's rendering info chained into the link too)
    p = link(d, try_cache(), libs, !vk_try("nolto"), pl, &r, vk_try("linkfmt") ? &f : nullptr);
  }
  if (p == VK_NULL_HANDLE)
    refused(d, "a link", text, r);
  return p;
}

// (amd-0731) AURORA_VK_TRY's nolib: a told form made as ONE whole pipeline (vk_core.inl monolithic: no libraries, no link, the
// same static state and dynamic lists), its two modules let go once it is made; a refusal as a link's
// (amd-3) the static blend of key `blend` (null: none, 0)
std::mutex g_blendLock;
std::map<uint64_t, std::array<VkPipelineColorBlendAttachmentState, 4>> g_blends;
const VkPipelineColorBlendAttachmentState* static_blend(uint64_t blend) {
  if (blend == 0)
    return nullptr;
  std::lock_guard lock{g_blendLock};
  const auto it = g_blends.find(blend);
  return it != g_blends.end() ? it->second.data() : nullptr;  // (map nodes stay put: the pointer outlives the lock)
}
VkPipeline whole_made(const Dev& d, const std::vector<uint32_t>& vw, const std::vector<uint32_t>& fw, VkPipelineLayout pl, uint64_t text,
                      const Formats& f, uint64_t blend = 0) {
  if (text != kClearText && test_refuse_first_link()) {
    refused(d, "a whole pipeline (AURORA_TEST_PIPELINE_FAIL: not asked of the driver)", text, VK_ERROR_INITIALIZATION_FAILED);
    return VK_NULL_HANDLE;
  }
  const VkShaderModule vm = module_of(d, vw), fm = module_of(d, fw);
  VkResult r = VK_SUCCESS;
  VkPipeline p = VK_NULL_HANDLE;
  {
    const auto serial = try_serial();
    p = monolithic(d, try_cache(), vm, fm, pl, f, &r, static_blend(blend));
  }
  vkDestroyShaderModule(d.dev, vm, nullptr);
  vkDestroyShaderModule(d.dev, fm, nullptr);
  if (p == VK_NULL_HANDLE)
    refused(d, "a whole pipeline", text, r);
  return p;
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
Made make_clear(const Dev& d, const Formats& f, uint64_t blend) {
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
  if (d.whole) {  // (amd-0731 nolib; amd-3 Dev::whole: one whole pipeline, no libraries)
    out.pipeline = whole_made(d, vw, fw, g_clearLayout, kClearText, f, blend);
    return out;
  }
  const VkPipeline libs[4] = {g_vi, stage_library(d, VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT, vk, &vw, g_clearLayout, f),
                              stage_library(d, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT, fk, &fw, g_clearLayout, f),
                              output_library(d, f)};
  out.pipeline = link_made(d, libs, g_clearLayout, kClearText, f);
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
    return make_clear(d, f, k.blend);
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
  if (d.whole) {  // (amd-0731 nolib; amd-3 Dev::whole: one whole pipeline, no libraries; the layout null: Dev::layout, as the link's)
    out.pipeline = whole_made(d, vw, fw, pl, k.text, f, k.blend);
    lap(g_ac.linkMs);
    out.layout = lay;
    return out;
  }
  const VkPipeline libs[4] = {g_vi, stage_library(d, VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT, vk, &vw, pl, f),
                              stage_library(d, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT, fk, &fw, pl, f),
                              output_library(d, f)};
  lap(g_ac.libMs);
  out.pipeline = link_made(d, libs, pl, k.text, f);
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
  VkResult viResult = VK_SUCCESS;
  if (!d.whole) {  // (amd-0731 nolib; amd-3 Dev::whole: whole pipelines make no library at all)
    g_vi = library(d, g_cache, VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT, VK_NULL_HANDLE, true, Formats{}, VK_NULL_HANDLE,
                   &viResult);
    if (g_vi == VK_NULL_HANDLE)  // (amd-072: every link then fails, not asked of the driver)
      refused(d, "the vertex input library", 0, viResult);
  }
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
  std::vector<uint64_t> variants;  // ((amd-3) level 2's blends)
  {
    std::lock_guard lock{g_tellLock};
    const auto it = g_recipes.find(id);
    if (it == g_recipes.end())
      return;
    if (!it->second.fragment)
      return;  // (a form with no fragment stage (a depth-only target's): not drawn on this backend, the owner 11-26: no real shadows)
    k = {it->second.text, formats_key(it->second.f), own}, f = it->second.f;
    // ((amd-3) level 2: the blends a draw of this recipe can take (vk.cpp emit): the told targets', a depth-less draw's (attNoZ),
    // and each with the first target's blending off where it is an identity (the drawer's blendOff); any other at a draw)
    if (safe_level_now() >= 2 && f.count != 0) {
      const uint32_t n = std::min<uint32_t>(f.count, 4);
      const bool unorm = f.color[0] != VK_FORMAT_R16G16B16A16_SFLOAT;
      const auto add = [&](const Att* att) {
        Att a[4];
        std::copy(att, att + n, a);
        for (int off = 0; off < 2; ++off) {
          if (off == 1) {
            if (!(unorm || n == 1) || !identity_blend(a[0], unorm))
              break;
            a[0].blend = VK_FALSE;
          }
          const uint64_t b = blend_key(a, n);
          if (std::find(variants.begin(), variants.end(), b) == variants.end())
            variants.push_back(b);
        }
      };
      add(it->second.att);
      if (it->second.zMasks)
        add(it->second.attNoZ);
    }
  }
  uint64_t clearBlend = 0;
  if (!variants.empty()) {  // ((amd-3) level 2: the clear's blend, off on every target: vk.cpp draw_clear)
    Att off[4];
    for (Att& a : off)
      a.blend = VK_FALSE;
    clearBlend = blend_key(off, std::min<uint32_t>(f.count, 4));
  }
  std::lock_guard lock{g_madeLock};
  if (variants.empty())
    queue(k, f);
  for (const uint64_t b : variants)
    queue({k.text, k.formats, k.own, b}, f);
  if (f.count != 0)
    queue({kClearText, k.formats, false, clearBlend}, f);  // (render1-vk25: the target's clear, once a formats)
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

Clear clear(const Formats& f, uint64_t blend) noexcept {
  Recipe r;
  r.text = kClearText;
  Made m = made(r, f, false, blend);
  if (!m.tried) {
    uint32_t n = 0, failed = 0;
    make({&r}, f, false, n, failed, blend);
    m = made(r, f, false, blend);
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

uint64_t blend_key(const Att* att, uint32_t count) noexcept {
  std::array<VkPipelineColorBlendAttachmentState, 4> s{};
  uint64_t h = 0xcbf29ce484222325ull;
  const auto mix = [&h](uint64_t v) { h = (h ^ v) * 0x100000001B3ull; };
  for (uint32_t i = 0; i < 4; ++i) {
    VkPipelineColorBlendAttachmentState& a = s[i];
    a.colorWriteMask = 0xF, a.srcColorBlendFactor = a.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;  // (the States' default: off, all written)
    a.dstColorBlendFactor = a.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    if (i < count) {
      const Att& t = att[i];
      a.blendEnable = t.blend;  // (the write mask: dynamic at every level, 0xF here)
      a.srcColorBlendFactor = t.eq.srcColorBlendFactor, a.dstColorBlendFactor = t.eq.dstColorBlendFactor, a.colorBlendOp = t.eq.colorBlendOp;
      a.srcAlphaBlendFactor = t.eq.srcAlphaBlendFactor, a.dstAlphaBlendFactor = t.eq.dstAlphaBlendFactor, a.alphaBlendOp = t.eq.alphaBlendOp;
    }
    for (const uint32_t v : {static_cast<uint32_t>(a.blendEnable), static_cast<uint32_t>(a.srcColorBlendFactor),
                             static_cast<uint32_t>(a.dstColorBlendFactor), static_cast<uint32_t>(a.colorBlendOp),
                             static_cast<uint32_t>(a.srcAlphaBlendFactor), static_cast<uint32_t>(a.dstAlphaBlendFactor),
                             static_cast<uint32_t>(a.alphaBlendOp), static_cast<uint32_t>(a.colorWriteMask)})
      mix(v);
  }
  h |= 1;  // (never 0)
  std::lock_guard lock{g_blendLock};
  g_blends.emplace(h, s);
  return h;
}

Made made(const Recipe& r, const Formats& f, bool own, uint64_t blend) noexcept {
  std::lock_guard lock{g_madeLock};
  const auto it = g_made.find({r.text, formats_key(f), own, blend});
  return it != g_made.end() && it->second.state == 2 ? it->second.m : Made{};
}

void make(const std::vector<const Recipe*>& recipes, const Formats& f, bool own, uint32_t& made, uint32_t& failed, uint64_t blend) noexcept {
  const uint64_t fk = formats_key(f);
  std::vector<Key> mine, waits;
  {
    std::lock_guard lock{g_madeLock};
    for (const Recipe* r : recipes) {
      const Key k{r->text, fk, own, blend};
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

const char* refused_words() noexcept { return g_refused.load(std::memory_order_acquire) ? g_refusedWords : nullptr; }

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
// (render1-vk61, step 3 (a)) THE BLEND AS AN IDENTITY: the one BlendData pipeline's equation (gen_pipeline.cpp: colour src0 + dst x
// (1 - src1), alpha src0.a + dA x (1 - src1.a)) writes src0 exactly where src1 is 1: its record's class 0, or SA/ISA with the
// alpha 1 (gen_source.cpp's output). A draw the drawer proved so (BatchItemView::blendOff) is drawn with blending off. A fixed
// alpha (the blend constant's) keeps blending where it writes alpha
// (render1-vk79, D7) and the class's own pipeline (no dual source: Motion Blur's second target, or no dual-source blending): the
// source's alpha proven 1, a source factor of ONE or SRC_ALPHA and a destination factor of ZERO or ONE_MINUS_SRC_ALPHA, added,
// write the source exactly
bool identity_blend(const Att& a, bool own) noexcept {
  const auto& e = a.eq;
  const auto src_one = [](VkBlendFactor f) { return f == VK_BLEND_FACTOR_ONE || f == VK_BLEND_FACTOR_SRC_ALPHA; };
  const auto dst_none = [](VkBlendFactor f) { return f == VK_BLEND_FACTOR_ZERO || f == VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; };
  const bool dual = e.srcColorBlendFactor == VK_BLEND_FACTOR_ONE && e.dstColorBlendFactor == VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR &&
                    e.colorBlendOp == VK_BLEND_OP_ADD;
  own = own && src_one(e.srcColorBlendFactor) && dst_none(e.dstColorBlendFactor) && e.colorBlendOp == VK_BLEND_OP_ADD;
  const bool al = (a.mask & VK_COLOR_COMPONENT_A_BIT) == 0 ||
                  (dual && e.srcAlphaBlendFactor == VK_BLEND_FACTOR_ONE && e.dstAlphaBlendFactor == VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA &&
                   e.alphaBlendOp == VK_BLEND_OP_ADD) ||
                  (own && src_one(e.srcAlphaBlendFactor) && dst_none(e.dstAlphaBlendFactor) && e.alphaBlendOp == VK_BLEND_OP_ADD);
  return a.blend && (dual || own) && al;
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
const char* pipelines_refused() noexcept { return pipes::refused_words(); }
bool vk_try(const char* word) noexcept {
  // (read once: the words between commas; an unknown word is said once and taken as nothing)
  static const std::vector<std::string> s_words = [] {
    static const char* const known[] = {"dropmod", "nolto", "nocache", "serial", "keepdup", "nowave", "nonu", "linkfmt", "stagefmt",
                                                "asamd", "nolib", "fifo", "sdrsafe", "bgra"};  // (amd-0731: the last five)
    std::vector<std::string> w;
    const char* v = std::getenv("AURORA_VK_TRY");
    std::string said;
    for (std::string_view rest = v != nullptr ? v : ""; !rest.empty();) {
      const size_t c = rest.find(',');
      const std::string one{rest.substr(0, c)};
      rest = c == std::string_view::npos ? std::string_view{} : rest.substr(c + 1);
      if (one.empty())
        continue;
      const bool ok = std::find_if(std::begin(known), std::end(known), [&](const char* k) { return one == k; }) != std::end(known);
      if (ok)
        w.push_back(one);
      said += (said.empty() ? "" : ", ") + one + (ok ? "" : " (unknown: not taken)");
    }
    if (!said.empty())
      std::fprintf(stderr, "[vk] AURORA_VK_TRY (an experiment, never a player's default): %s\n", said.c_str());
    return w;
  }();
  return std::find(s_words.begin(), s_words.end(), word) != s_words.end();
}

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
