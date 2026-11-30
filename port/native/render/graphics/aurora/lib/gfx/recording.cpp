#include "../vk/vk.hpp"
#include "../vk/textures.hpp"
#include "recording.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstdio>

#include "encoding.hpp"
#include "frame.hpp"
#include "lru_cache.hpp"
#include "resource_cache.hpp"

#include "clear.hpp"
#include "pipeline_cache.hpp"
#include "render_worker.hpp"
#include "stagelog.hpp"
#include "tex_copy_conv.hpp"
#include "tex_palette_conv.hpp"
#include "texture.hpp"
#include "../gx/fifo.hpp"
#include "../gx/gx.hpp"
#include "../dolphin/gx/copy_rec.hpp"
#include "../fzr/rec.hpp"
#include "../fzr/fzr.hpp"
#include "../gx/pipeline.hpp"
#include "../window.hpp"

#include <array>
#include <mutex>
#include <cstring>
#include <new>
#include <optional>
#include <ranges>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>


namespace aurora::gfx {
std::atomic<uint64_t> g_renderSize{0};  // (render_size: below)
using namespace detail;

namespace {
constexpr Module Log{"aurora::gfx"};

struct FrameRecorder {
  FramePacket* packet = nullptr;
  size_t frameSlot = 0;
  uint32_t currentRenderPass = UINT32_MAX;
  uint32_t drawCallCount = 0;
  uint32_t mergedDrawCallCount = 0;
  bool inOffscreen = false;
  std::optional<RenderPass> suspendedEfbPass;
  Viewport suspendedEfbViewport;
  ClipRect suspendedEfbScissor;
  screen::TextureWithSampler offscreenColor;
  screen::TextureWithSampler offscreenDepth;
  gpu::TextureView offscreenDepthRead;  // what a copy inside the offscreen pass binds (OffscreenCacheEntry::depthRead)
  screen::TextureWithSampler offscreenResolve;  // (samples > 1)
  Viewport cachedViewport;
  ClipRect cachedScissor;
  bool suppressRenderWorker = false;
  bool normalRequested = false;
#ifdef AURORA_GFX_DEBUG_GROUPS
  std::vector<std::string> debugGroupStack;
#endif

  [[nodiscard]] bool active() const noexcept { return packet != nullptr; }

  FramePacket& frame() const {
    CHECK(packet != nullptr, "No active recording session");
    return *packet;
  }

  RenderPassList& passes() const { return frame().renderPasses; }
};

FrameRecorder g_recorder;

std::string pass_label(std::string_view kind) {
#ifdef AURORA_GFX_DEBUG_GROUPS
  if (!g_recorder.debugGroupStack.empty()) {
    return fmt::format("{} ({})", kind, g_recorder.debugGroupStack.back());
  }
#endif
  return std::string{kind};
}

void set_efb_targets(RenderPass& pass) {
  const auto layout = scene_render_target_layout();
  pass.colorAttachmentCount = layout.colorAttachmentCount;
  auto& sceneColor = pass.colorAttachments[SceneColorAttachmentIndex];
  sceneColor.semantic = ColorAttachmentSemantic::SceneColor;
  sceneColor.format = layout.colorAttachments[SceneColorAttachmentIndex].format;
  sceneColor.size = screen::g_frameBuffer.size;
  sceneColor.view = screen::g_frameBuffer.view;
  sceneColor.resolveView = layout.sampleCount > 1 ? screen::g_frameBufferResolved.view : gpu::TextureView{};
  for (uint32_t i = SceneColorAttachmentIndex + 1; i < layout.colorAttachmentCount; ++i) {
    auto& color = pass.colorAttachments[i];
    color.semantic = layout.colorAttachments[i].semantic;
    color.format = layout.colorAttachments[i].format;
    if (color.semantic == ColorAttachmentSemantic::Normal) {
      color.size = screen::g_normalBuffer.size;
      color.view = screen::g_normalBuffer.view;
    } else if (color.semantic == ColorAttachmentSemantic::ObjectId) {
      color.size = screen::g_idBuffer.size;
      color.view = screen::g_idBuffer.view;
    } else if (color.semantic == ColorAttachmentSemantic::Motion) {
      color.size = screen::g_motionBuffer.size;
      color.view = screen::g_motionBuffer.view;
    } else {
      AURORA_ASSERT(false, "Scene render-target attachment {} has no backing texture", i);
    }
  }
  pass.depthStencilView = screen::g_depthBuffer.view;
  pass.depthStencilFormat = layout.depthStencilFormat;
  pass.copySourceTexture =
      screen::g_graphicsConfig.msaaSamples > 1 ? screen::g_frameBufferResolved.texture : screen::g_frameBuffer.texture;
  pass.copySourceView =
      screen::g_graphicsConfig.msaaSamples > 1 ? screen::g_frameBufferResolved.view : screen::g_frameBuffer.view;
  pass.copySourceDepthView = screen::g_depthOnlyView ? screen::g_depthOnlyView : screen::g_depthBuffer.view;
  if (screen::g_graphicsConfig.normalBuffer) {
    pass.copySourceNormalTexture = screen::g_normalBuffer.texture;
  }
  pass.msaaSamples = layout.sampleCount;
  pass.hasDepth = true;
  pass.hasStencil = false;
}

void set_single_color_target(RenderPass& pass, gpu::TextureFormat format, const gpu::Extent3D size,
                             gpu::TextureView view, gpu::TextureView resolveView = {}) {
  auto& color = pass.colorAttachments[SceneColorAttachmentIndex];
  color.semantic = ColorAttachmentSemantic::SceneColor;
  color.format = format;
  color.size = size;
  color.view = std::move(view);
  color.resolveView = std::move(resolveView);
  pass.colorAttachmentCount = 1;
}

struct OffscreenCacheKey {
  uint32_t width;
  uint32_t height;
  gpu::TextureFormat colorFormat;
  gpu::TextureFormat depthFormat;
  uint32_t samples = 1;

  bool operator==(const OffscreenCacheKey&) const = default;
  template <typename H>
  friend H AbslHashValue(H h, const OffscreenCacheKey& key) {
    return H::combine(std::move(h), key.width, key.height, key.colorFormat, key.depthFormat, key.samples);
  }
};
struct OffscreenCacheEntry {
  screen::TextureWithSampler color;  // multisampled when samples > 1 (then drawn into, resolved into `resolve`)
  screen::TextureWithSampler depth;
  // What a copy of the depth binds: the depth aspect alone when the format has a stencil beside it (a view of both aspects is
  // refused by the depth copy's bind group: device loss, fzr batch 4b copies 21:17), else depth.view (the EFB's pass does the
  // same with g_depthOnlyView)
  gpu::TextureView depthRead;
  screen::TextureWithSampler resolve;  // samples > 1 only: the single-sample colour a copy reads
  uint32_t samples = 1;

  uint64_t size_bytes() const {
    return (calc_texture_size(color.format, color.size.width, color.size.height, 1) +
            calc_texture_size(depth.format, depth.size.width, depth.size.height, 1)) * samples +
           (samples > 1 ? calc_texture_size(color.format, color.size.width, color.size.height, 1) : 0);
  }
};
// (nogxQ) OffscreenTargetCacheLimits: a target a frame uses is never dropped for room (lru_cache.hpp recentFrames)
LruCache<OffscreenCacheKey, OffscreenCacheEntry> g_offscreenCache{OffscreenTargetCacheLimits};
// (nogxQ) THE TARGETS' LINE `[offscreen]`: asked and MADE, so a target made again and again is said, never silent
struct OffscreenTargetStats {
  uint64_t frames = 0, asked = 0, made = 0, madeBytes = 0;
  bool overSaid = false;
  uint64_t ceilingHits = 0;  // (the cache's count at the last line)
  bool ceilingSaid = false;
  uint64_t runFrames = 0, runAsked = 0, runMade = 0, runMadeBytes = 0;  // (the whole run's, said at the end)
} s_offscreenStats;
// THE HARD CEILING for targets held because a frame uses them: four targets of the whole EFB at its samples (from the
// target's own size and formats, no number of any game's), 256 MiB at least; past it the oldest goes, said in the log
uint64_t offscreen_ceiling_bytes() {
  // (the EFB's own textures: this is asked between two passes too, where no pass is current)
  const Vec2<uint32_t> size{screen::g_frameBuffer.size.width, screen::g_frameBuffer.size.height};
  const uint32_t samples = std::max(1u, screen::g_graphicsConfig.msaaSamples);
  const uint64_t pixel = calc_texture_size(screen::scene_format(), 1, 1, 1) +
                         calc_texture_size(screen::g_graphicsConfig.depthFormat, 1, 1, 1);
  const uint64_t whole = static_cast<uint64_t>(size.x) * size.y *
                         (pixel * samples + (samples > 1 ? calc_texture_size(screen::scene_format(), 1, 1, 1) : 0));
  return std::max<uint64_t>(256ull * 1024 * 1024, 4 * whole);
}
void offscreen_stats_turn() {  // (a line's numbers into the run's, then from zero)
  auto& st = s_offscreenStats;
  OffscreenTargetStats next{.overSaid = st.overSaid, .ceilingHits = g_offscreenCache.ceiling_hits(), .ceilingSaid = st.ceilingSaid,
                            .runFrames = st.runFrames + st.frames, .runAsked = st.runAsked + st.asked,
                            .runMade = st.runMade + st.made, .runMadeBytes = st.runMadeBytes + st.madeBytes};
  st = next;
}
void offscreen_stats_end() {  // (the run's end: a short walk has its count too)
  offscreen_stats_turn();
  const auto& st = s_offscreenStats;
  if (st.runAsked != 0)
    std::fprintf(stderr,
                 "[offscreen] the run: %llu frames, targets asked %llu, made %llu (%.4f a frame, %.1f MiB), dropped in use at the "
                 "ceiling %llu\n",
                 (unsigned long long)st.runFrames, (unsigned long long)st.runAsked, (unsigned long long)st.runMade,
                 st.runFrames != 0 ? static_cast<double>(st.runMade) / static_cast<double>(st.runFrames) : 0.0,
                 static_cast<double>(st.runMadeBytes) / 1048576.0, (unsigned long long)g_offscreenCache.ceiling_hits());
  s_offscreenStats = {};
}
void offscreen_stats_frame() {
  auto& st = s_offscreenStats;
  if (++st.frames < 600)
    return;
  if (st.asked != 0) {
    const bool churn = st.made * 4 > st.frames;
    std::fprintf(stderr,
                 "[offscreen] %llu frames: targets asked %.2f a frame, made %llu (%.3f a frame, %.1f MiB)%s; held now %zu targets, "
                 "%.1f MiB (%.0f MiB bounds what the last frame did not use, %.0f MiB what it used: dropped in use at that "
                 "ceiling %llu)\n",
                 (unsigned long long)st.frames, static_cast<double>(st.asked) / static_cast<double>(st.frames),
                 (unsigned long long)st.made, static_cast<double>(st.made) / static_cast<double>(st.frames),
                 static_cast<double>(st.madeBytes) / 1048576.0,
                 churn ? " FAILURE: targets are made again and again (a size that changes every frame, or nothing keeps them)" : "",
                 g_offscreenCache.cached_count(), static_cast<double>(g_offscreenCache.cached_bytes()) / 1048576.0,
                 static_cast<double>(g_offscreenCache.budget()) / 1048576.0,
                 static_cast<double>(g_offscreenCache.ceiling()) / 1048576.0,
                 (unsigned long long)(g_offscreenCache.ceiling_hits() - st.ceilingHits));
  }
  offscreen_stats_turn();
}

FramePacket& current_frame_packet() { return g_recorder.frame(); }

RenderPassList& current_render_passes() { return g_recorder.passes(); }

StagingHighWater current_high_water(const FramePacket& frame) noexcept {
  return {
      .verts = static_cast<uint32_t>(frame.verts.size()),
      .uniforms = static_cast<uint32_t>(frame.uniforms.size()),
      .indices = static_cast<uint32_t>(frame.indices.size()),
      .storage = static_cast<uint32_t>(frame.storage.size()),
  };
}

FrameOp capture_frame_op(FramePacket& frame, FrameOpType type, uint32_t index) {
  FrameOp op{
      .type = type,
      .index = index,
      .renderPass =
          type == FrameOpType::RenderPass && index < frame.renderPasses.size() ? &frame.renderPasses[index] : nullptr,
      .textureCopy = type == FrameOpType::TextureCopy && index < frame.textureCopies.size()
                         ? &frame.textureCopies[index]
                         : nullptr,
      .encoderTask =
          type == FrameOpType::EncoderTask && index < frame.encoderTasks.size() ? &frame.encoderTasks[index] : nullptr,
      .highWater = current_high_water(frame),
  };
  return op;
}

// Sorted runs (recording.hpp sort_mark): the commands a caller marked order-free, consecutive in one pass, are put in the
// order of their keys (stable: equal keys keep the game's order) when the run ends: another marked command not right after
// it, or its pass sealed (before the render worker can read the pass). The pass's own vector, in place.
struct SortRun {
  uint32_t pass = UINT32_MAX, begin = 0, end = 0;
  std::vector<uint64_t> keys;
  std::vector<uint32_t> order;
  std::vector<Command> moved;
  uint64_t runs = 0, commands = 0, reordered = 0;
} s_sortRun;
// AURORA_SORT_TEST (a test): 1 runs found but never reordered, 2 by the pipeline's half of the key only, 3 reversed
const uint32_t s_sortTest = [] {
  const char* v = std::getenv("AURORA_SORT_TEST");
  return v != nullptr ? static_cast<uint32_t>(std::strtoul(v, nullptr, 0)) : 0u;
}();
void sort_run_close(FramePacket& frame) noexcept {
  auto& r = s_sortRun;
  if (s_sortTest == 1)
    r.keys.assign(r.keys.size(), 0);
  else if (s_sortTest == 2)
    for (auto& k : r.keys)
      k >>= 32;
  else if (s_sortTest == 3)
    for (uint64_t i = 0; i < r.keys.size(); ++i)
      r.keys[i] = r.keys.size() - i;
  if (r.pass != UINT32_MAX && r.end - r.begin > 1 && r.pass < frame.renderPasses.size()) {
    auto& cmds = frame.renderPasses[r.pass].commands;
    const uint32_t n = r.end - r.begin;
    if (r.end <= cmds.size() && r.keys.size() == n && !std::is_sorted(r.keys.begin(), r.keys.end())) {
      r.order.resize(n);
      for (uint32_t i = 0; i < n; ++i)
        r.order[i] = i;
      std::stable_sort(r.order.begin(), r.order.end(), [&](uint32_t a, uint32_t b) { return r.keys[a] < r.keys[b]; });
      r.moved.assign(cmds.begin() + r.begin, cmds.begin() + r.end);
      for (uint32_t i = 0; i < n; ++i)
        cmds[r.begin + i] = r.moved[r.order[i]];
      ++r.reordered;
    }
    ++r.runs, r.commands += n;
  }
  r.pass = UINT32_MAX;
  r.keys.clear();
}

void seal_pass(FramePacket& frame, uint32_t passIndex) {
  if (passIndex >= frame.renderPasses.size()) {
    return;
  }
  auto& pass = frame.renderPasses[passIndex];
  if (pass.sealed) {
    return;
  }
  if (s_sortRun.pass == passIndex)
    sort_run_close(frame);
  pass.sealed = true;
}

// Patch 19: a frame's fixed staging buffers never abort the process. What has no room is dropped and counted; a draw is
// dropped whole before anything of it is pushed (draw_fits), so a dropped draw leaves no half-merged state behind.
std::atomic<uint64_t> g_overflowDrops{0};
// (nogxU) NO SILENT DROP: each drop counted by the buffer that had no room (detail::FrameBuffer: vertices, indices, uniforms,
// storage, another), the frame's and the run's; frame.cpp frame_buffers_end says them loud at the frame's end (`[frame-buffers]`)
// and grows the uniforms and the storage from the peaks. Counts only: no clock
std::atomic<uint64_t> g_dropsBy[detail::FrameBufferCount]{};
uint64_t g_frameDropsBy[detail::FrameBufferCount]{};  // (the frame being recorded: the recording thread's)
detail::FrameBuffer buffer_of(const ByteBuffer* target) noexcept {
  if (target == nullptr || !g_recorder.active())
    return detail::FrameBuffer::Other;
  const auto& f = current_frame_packet();
  return target == &f.verts      ? detail::FrameBuffer::Vertices
         : target == &f.indices  ? detail::FrameBuffer::Indices
         : target == &f.uniforms ? detail::FrameBuffer::Uniforms
         : target == &f.storage  ? detail::FrameBuffer::Storage
                                 : detail::FrameBuffer::Other;
}
void note_overflow(const char* what, size_t size, size_t length, detail::FrameBuffer which) {
  const auto k = static_cast<size_t>(which);
  g_dropsBy[k].fetch_add(1, std::memory_order_relaxed);
  ++g_frameDropsBy[k];
  if (g_overflowDrops.fetch_add(1, std::memory_order_relaxed) == 0) {
    Log.error("frame buffer full ({}: {} bytes used, {} more wanted, the {}): what has no room is left out of the frame", what,
              size, length, detail::frame_buffer_name(which));
  }
}
bool has_room(const ByteBuffer& target, size_t length, size_t alignment, size_t keep = 0) {
  if (!target.fixed()) {
    return true;
  }
  const size_t begin = alignment != 0 ? AURORA_ALIGN(target.size(), alignment) : target.size();
  return begin + length + keep <= target.capacity();
}

Range push(ByteBuffer& target, const uint8_t* data, size_t length, size_t alignment) {
  if (!has_room(target, length, alignment, gx::MaxUniformSize)) {
    note_overflow("push", target.size(), length, buffer_of(&target));
    return {};
  }
  if (alignment != 0) {
    const size_t begin = target.size();
    const size_t alignedBegin = AURORA_ALIGN(begin, alignment);
    if (alignedBegin > begin) {
      target.append_zeroes(alignedBegin - begin);
    }
  }
  const auto begin = target.size();
  if (length > 0) {
    target.append(data, length);
  }
  return {static_cast<uint32_t>(begin), static_cast<uint32_t>(length)};
}

Range map(ByteBuffer& target, size_t length, size_t alignment) {
  if (alignment != 0) {
    const size_t begin = target.size();
    const size_t alignedBegin = AURORA_ALIGN(begin, alignment);
    if (alignedBegin > begin) {
      target.append_zeroes(alignedBegin - begin);
    }
  }
  auto begin = target.size();
  if (length > 0) {
    target.append_zeroes(length);
  }
  return {static_cast<uint32_t>(begin), static_cast<uint32_t>(length)};
}

// For our public API, warn instead of fatal-ing when called outside an active recording frame.
bool check_recording(const char* name) {
  if (!g_recorder.active())
    UNLIKELY {
      Log.warn("{}: called outside an active frame", name);
      return false;
    }
  return true;
}

// The alpha marks (recording.hpp alpha_marks_gx_draw; gx/pipeline.hpp alpha_mark): the pass with marks pending and their fixed
// alpha (UINT32_MAX: none), and whether the draw being pushed has been told (a GX draw, or the fill itself)
struct AlphaMarks {
  uint32_t pass = UINT32_MAX;
  uint32_t alpha = UINT32_MAX;
  bool told = false;
  std::atomic<uint64_t> fills{0}, marking{0};  // (counts, read by the motion blur's log line on another thread)
} s_alphaMarks;

void push_command(CommandType type, const Command::Data& data) {
  if (g_recorder.currentRenderPass == UINT32_MAX)
    UNLIKELY {
      Log.warn("Dropping command {}", static_cast<int>(type));
      s_alphaMarks.told = false;  // (a draw left out is no draw: the next one is asked afresh)
      return;
    }
  if (type == CommandType::Draw || type == CommandType::CustomDraw) {
    // (a draw the marks were not told of: filled first, whatever it does)
    if (s_alphaMarks.told)
      s_alphaMarks.told = false;
    else if (s_alphaMarks.alpha != UINT32_MAX)
      alpha_marks_fill();
  }
  auto& renderPass = current_render_passes()[g_recorder.currentRenderPass];
  AURORA_ASSERT(!renderPass.sealed, "Attempted to append command {} to sealed render pass {}",
                static_cast<int>(type), g_recorder.currentRenderPass);
  if (type == CommandType::Draw || type == CommandType::CustomDraw) {
    renderPass.hasDraws = true;
  }
  renderPass.commands.push_back({
      .type = type,
#ifdef AURORA_GFX_DEBUG_GROUPS
      .debugGroupStack = g_recorder.debugGroupStack,
#endif
      .data = data,
  });
}

template <class T>
concept InlinePayload =
    std::is_trivially_copyable_v<T> && std::is_aggregate_v<T> && std::is_trivially_destructible_v<T>;

template <InlinePayload T>
T& inline_payload(void* ptr) noexcept {
  // C++20 equivalent of C++23's std::start_lifetime_as
  return *std::launder(static_cast<T*>(std::memmove(ptr, ptr, sizeof(T))));
}

template <InlinePayload T>
DrawCommand make_draw_command(DrawEncoder encoder, const T& data) {
  static_assert(sizeof(T) <= InlineDrawPayloadSize);
  static_assert(alignof(T) <= alignof(std::max_align_t));
  DrawCommand command{.encoder = encoder};
  std::memcpy(command.payload.data(), &data, sizeof(data));
  return command;
}

void push_draw_command(DrawCommand data) {
  push_command(CommandType::Draw, Command::Data{.draw = data});
  ++g_recorder.drawCallCount;
}

OffscreenCacheEntry get_offscreen_textures(uint32_t width, uint32_t height, uint32_t samples) {
  const auto colorFormat = screen::scene_format();
  const auto depthFormat = screen::g_graphicsConfig.depthFormat;
  const OffscreenCacheKey key{width, height, colorFormat, depthFormat, samples};
  ++s_offscreenStats.asked;
  if (const auto* entry = g_offscreenCache.find(key)) {
    return *entry;
  }
  const gpu::Extent3D size{width, height, 1};
  const gpu::TextureUsage singleUsage = gpu::TextureUsage::RenderAttachment | gpu::TextureUsage::TextureBinding |
                                         gpu::TextureUsage::CopySrc | gpu::TextureUsage::CopyDst;
  const gpu::TextureDescriptor colorDesc{
      .label = "Offscreen Color",
      .usage = samples > 1 ? gpu::TextureUsage::RenderAttachment : singleUsage,
      .dimension = gpu::TextureDimension::e2D,
      .size = size,
      .format = colorFormat,
      .mipLevelCount = 1,
      .sampleCount = samples,
  };
  auto colorTexture = gpu::make_texture(colorDesc);
  auto colorView = colorTexture.CreateView();
  screen::TextureWithSampler color{
      .texture = std::move(colorTexture),
      .view = std::move(colorView),
      .size = size,
      .format = colorFormat,
  };
  const gpu::TextureDescriptor depthDesc{
      .label = "Offscreen Depth",
      .usage = gpu::TextureUsage::RenderAttachment | gpu::TextureUsage::TextureBinding,
      .dimension = gpu::TextureDimension::e2D,
      .size = size,
      .format = depthFormat,
      .mipLevelCount = 1,
      .sampleCount = samples,
  };
  auto depthTexture = gpu::make_texture(depthDesc);
  auto depthView = depthTexture.CreateView();
  gpu::TextureView depthRead = depthView;
  if (depthFormat == gpu::TextureFormat::Depth32FloatStencil8 || depthFormat == gpu::TextureFormat::Depth24PlusStencil8) {
    const gpu::TextureViewDescriptor depthOnly{.dimension = gpu::TextureViewDimension::e2D, .aspect = gpu::TextureAspect::DepthOnly};
    depthRead = depthTexture.CreateView(&depthOnly);
  }
  screen::TextureWithSampler depth{
      .texture = std::move(depthTexture),
      .view = std::move(depthView),
      .size = size,
      .format = depthFormat,
  };
  OffscreenCacheEntry entry{
      .color = std::move(color),
      .depth = std::move(depth),
      .depthRead = std::move(depthRead),
      .samples = samples,
  };
  if (samples > 1) {
    // (P6 copies' stub of the core request "MSAA for begin_offscreen": a target with the EFB's samples, resolved at each pass end
    // as the EFB is, so a copy inside it reads an antialiased picture)
    const gpu::TextureDescriptor resolveDesc{
        .label = "Offscreen Color Resolved",
        .usage = singleUsage,
        .dimension = gpu::TextureDimension::e2D,
        .size = size,
        .format = colorFormat,
        .mipLevelCount = 1,
        .sampleCount = 1,
    };
    auto resolveTexture = gpu::make_texture(resolveDesc);
    auto resolveView = resolveTexture.CreateView();
    entry.resolve = {.texture = std::move(resolveTexture), .view = std::move(resolveView), .size = size, .format = colorFormat};
  }
  ++s_offscreenStats.made;
  s_offscreenStats.madeBytes += entry.size_bytes();
  if (entry.size_bytes() > g_offscreenCache.budget() && !s_offscreenStats.overSaid) {
    s_offscreenStats.overSaid = true;
    std::fprintf(stderr,
                 "[offscreen] a target of %ux%u at %u samples is %.1f MiB, over the cache's %.0f MiB: kept while a frame uses "
                 "it (said once)\n",
                 width, height, samples, static_cast<double>(entry.size_bytes()) / 1048576.0,
                 static_cast<double>(g_offscreenCache.budget()) / 1048576.0);
  }
  if (const uint64_t ceiling = offscreen_ceiling_bytes(); ceiling != g_offscreenCache.ceiling())
    g_offscreenCache.set_ceiling(ceiling);
  const uint64_t hitsBefore = g_offscreenCache.ceiling_hits();
  g_offscreenCache.insert(key, entry, entry.size_bytes());
  if (g_offscreenCache.ceiling_hits() != hitsBefore && !s_offscreenStats.ceilingSaid) {
    s_offscreenStats.ceilingSaid = true;  // (the first time here; every time in the `[offscreen]` line's count)
    std::fprintf(stderr,
                 "[offscreen] THE CEILING for targets a frame uses is hit (%.0f MiB = four of the whole EFB at its samples): a "
                 "target of the frame before is dropped for the new %ux%u at %u samples (%.1f MiB) and is made again at its "
                 "next use (said once; counted in the line)\n",
                 static_cast<double>(g_offscreenCache.ceiling()) / 1048576.0, width, height, samples,
                 static_cast<double>(entry.size_bytes()) / 1048576.0);
  }
  return entry;
}

void enqueue_pass(FramePacket& frame, uint32_t passIndex);

void resume_efb_pass_loading(const RenderPass& prevPass) {
  RenderPass newPass{
      .label = pass_label("EFB"),
      .colorAttachments = prevPass.colorAttachments,
      .colorAttachmentCount = prevPass.colorAttachmentCount,
      .depthStencilView = prevPass.depthStencilView,
      .depthStencilFormat = prevPass.depthStencilFormat,
      .copySourceTexture = prevPass.copySourceTexture,
      .copySourceView = prevPass.copySourceView,
      .copySourceDepthView = prevPass.copySourceDepthView,
      .copySourceNormalTexture = prevPass.copySourceNormalTexture,
      .msaaSamples = prevPass.msaaSamples,
      .clearDepth = false,
      .hasDepth = prevPass.hasDepth,
      .hasStencil = prevPass.hasStencil,
  };
  for (uint32_t i = 0; i < newPass.colorAttachmentCount; ++i) {
    newPass.colorAttachments[i].loadOp = gpu::LoadOp::Undefined;
    newPass.colorAttachments[i].clear = false;
  }
  newPass.commands.reserve(2048);
  current_render_passes().emplace_back(std::move(newPass));
  ++g_recorder.currentRenderPass;
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

void suspend_efb() {
  AURORA_ASSERT(g_recorder.active() && g_recorder.currentRenderPass != UINT32_MAX,
                "suspend_efb called outside of an active recording frame");
  AURORA_ASSERT(!g_recorder.inOffscreen, "suspend_efb called while offscreen rendering is active");
  AURORA_ASSERT(!g_recorder.suspendedEfbPass, "suspend_efb called with an EFB pass already suspended");

  // (the alpha marks: filled before the EFB's pass is left, whether it ends here or is set aside and taken up again under
  // another number: the marks are kept by the pass's number, which the offscreen pass takes meanwhile)
  alpha_marks_fill();
  auto& currentPass = current_render_passes()[g_recorder.currentRenderPass];
  if (!currentPass.has_consumer()) {
    g_recorder.suspendedEfbPass = std::move(currentPass);
    current_render_passes().pop_back();
    --g_recorder.currentRenderPass;
  } else {
    enqueue_pass(current_frame_packet(), g_recorder.currentRenderPass);
  }
  g_recorder.suspendedEfbViewport = g_recorder.cachedViewport;
  g_recorder.suspendedEfbScissor = g_recorder.cachedScissor;
}

void finish_current_offscreen() {
  AURORA_ASSERT(g_recorder.active() && g_recorder.currentRenderPass != UINT32_MAX,
                "finish_current_offscreen called outside of an active recording frame");
  AURORA_ASSERT(g_recorder.inOffscreen, "finish_current_offscreen called without an active offscreen pass");

  auto& offscreenPass = current_render_passes()[g_recorder.currentRenderPass];
  offscreenPass.discardable = !offscreenPass.has_consumer();
  enqueue_pass(current_frame_packet(), g_recorder.currentRenderPass);
  g_recorder.offscreenColor = {};
  g_recorder.offscreenDepth = {};
  g_recorder.offscreenDepthRead = {};
  g_recorder.offscreenResolve = {};
}

void start_offscreen(uint32_t width, uint32_t height, uint32_t samples) {
  AURORA_ASSERT(width != 0 && height != 0, "start_offscreen requires nonzero dimensions ({}x{})", width, height);
  AURORA_ASSERT(g_recorder.active(), "start_offscreen called outside of an active recording frame");

  auto offscreenEntry = get_offscreen_textures(width, height, samples);
  g_recorder.offscreenColor = std::move(offscreenEntry.color);
  g_recorder.offscreenDepth = std::move(offscreenEntry.depth);
  g_recorder.offscreenDepthRead = offscreenEntry.depthRead ? std::move(offscreenEntry.depthRead) : g_recorder.offscreenDepth.view;
  g_recorder.offscreenResolve = std::move(offscreenEntry.resolve);
  const bool msaa = samples > 1;

  RenderPass newPass{
      .label = pass_label("Offscreen"),
      .depthStencilView = g_recorder.offscreenDepth.view,
      .depthStencilFormat = g_recorder.offscreenDepth.format,
      .copySourceTexture = msaa ? g_recorder.offscreenResolve.texture : g_recorder.offscreenColor.texture,
      .copySourceView = msaa ? g_recorder.offscreenResolve.view : g_recorder.offscreenColor.view,
      .copySourceDepthView = g_recorder.offscreenDepthRead,
      .msaaSamples = samples,
      .clearDepthValue = gx::UseReversedZ ? 0.f : 1.f,
      .clearDepth = true,
      .hasDepth = true,
      .hasStencil = false,
  };
  set_single_color_target(newPass, g_recorder.offscreenColor.format, {width, height}, g_recorder.offscreenColor.view,
                          msaa ? g_recorder.offscreenResolve.view : gpu::TextureView{});
  current_render_passes().emplace_back(std::move(newPass));
  ++g_recorder.currentRenderPass;
  g_recorder.inOffscreen = true;

  g_recorder.cachedViewport = {0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
  g_recorder.cachedScissor = {0, 0, static_cast<int32_t>(width), static_cast<int32_t>(height)};
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

void restore_efb() {
  AURORA_ASSERT(g_recorder.active(), "restore_efb called outside of an active recording frame");
  AURORA_ASSERT(g_recorder.inOffscreen, "restore_efb called without a suspended EFB pass");

  g_recorder.inOffscreen = false;
  if (g_recorder.suspendedEfbPass) {
    current_render_passes().emplace_back(std::move(*g_recorder.suspendedEfbPass));
    g_recorder.suspendedEfbPass.reset();
    // (P6 copies' stub, asked of the core in REQUESTS.md: the pass taken up again gets the room a continuation pass has
    // (resume_efb_pass_loading, resolve_pass_into: 2048 commands). It is the frame's first pass, made with no room, and with
    // the portraits in a target of their own the whole world is drawn in it: its command list then grew step by step under
    // the world's first draws, the course's: the menu's stream decode cost of the copy targets)
    constexpr size_t room = 2048;
    if (auto& commands = current_render_passes().back().commands; commands.capacity() < room)
      commands.reserve(room);
  } else {
    auto& pass = current_render_passes().emplace_back();
    pass.label = pass_label("EFB");
    set_efb_targets(pass);
    for (uint32_t i = 0; i < pass.colorAttachmentCount; ++i) {
      pass.colorAttachments[i].clear = false;
      pass.colorAttachments[i].loadOp = gpu::LoadOp::Undefined;
    }
    pass.clearDepth = false;
  }
  ++g_recorder.currentRenderPass;
  set_efb_targets(current_render_passes()[g_recorder.currentRenderPass]);

  g_recorder.cachedViewport = g_recorder.suspendedEfbViewport;
  g_recorder.cachedScissor = g_recorder.suspendedEfbScissor;
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}


void enqueue_pass(FramePacket& frame, uint32_t passIndex) {
  // (the alpha marks: none outlives its pass; what ends the pass, a copy, a task, the frame, finds the alpha written)
  if (s_alphaMarks.alpha != UINT32_MAX && passIndex == g_recorder.currentRenderPass)
    alpha_marks_fill();
  seal_pass(frame, passIndex);
  frame.ops.emplace_back(capture_frame_op(frame, FrameOpType::RenderPass, passIndex));
}
} // namespace

void sort_mark(uint64_t key) noexcept {
  if (g_recorder.packet == nullptr || g_recorder.currentRenderPass == UINT32_MAX)
    return;
  auto& frame = current_frame_packet();
  const uint32_t pass = g_recorder.currentRenderPass;
  const auto& cmds = frame.renderPasses[pass].commands;
  if (cmds.empty() || frame.renderPasses[pass].sealed)
    return;
  const auto at = static_cast<uint32_t>(cmds.size() - 1);
  auto& r = s_sortRun;
  if (r.pass != pass || r.end != at) {
    sort_run_close(frame);
    r.pass = pass, r.begin = at;
  }
  r.end = at + 1;
  r.keys.push_back(key);
}
void sort_unmark_last() noexcept {
  auto& r = s_sortRun;
  if (r.pass == UINT32_MAX || r.pass != g_recorder.currentRenderPass || g_recorder.packet == nullptr)
    return;
  if (r.end == current_frame_packet().renderPasses[r.pass].commands.size() && r.end > r.begin) {
    --r.end;
    r.keys.pop_back();
  }
}
void sort_counts(uint64_t out[3]) noexcept { out[0] = s_sortRun.runs, out[1] = s_sortRun.commands, out[2] = s_sortRun.reordered; }


// (nogx5, main 15:4x (1)) THE FRAME'S START HELD UNTIL THE FIRST RECORD: a frame begun before the stream has given any record
// (the process's first frames: Aurora's start, the frames before the shown stream opens) reads no record: its start is held,
// and the reader resolves it at the stream's state records (the native's START copy and state records, before its first draw
// or copy: frame_start_resolve). A frame that ends held read nothing of any record (nothing drawn into it from the stream)
static bool g_frameStartHeld = false;
// THE FRAME'S START (its first pass's clear, viewport and scissor) from the records (copy1, CUTOUT M4), pushed on pass 0
static void frame_start(RenderPass& pass) noexcept {
  // (AURORA_FZR_COPY_REC, copy1, CUTOUT M4; dolphin/gx/copy_rec.hpp: the frame's first clear from THE CLEAR RECORD, the newest
  // copy's, and its viewport and scissor from the newest record's TARGET; never the GX path's state)
  gx::copyrec::Clear frameClear;
  if (!gx::copyrec::clear_of_record(frameClear))
    gx::copyrec::no_record(2);
  pass.colorAttachments[SceneColorAttachmentIndex].clearValue = frameClear.clearColor;
  pass.clearDepthValue = gx::copyrec::clear_depth(frameClear.clearZ);
  // (render1-vk105) before the stream's FIRST target record (the process's first frames, under the cover: the START copy record is
  // there, no draw state yet) the frame starts on the whole EFB, as a held start does: nothing in it has a target to draw with yet,
  // and every target after the first is the newest's. Not a record missed: not counted as one (it was "the frame 4" of the
  // fallbacks' table, stream frame 1, since the target records rode the run: render1-vk104 rule 4)
  gfx::Viewport frameViewport{0.f, 0.f, 640.f, 480.f, 0.f, 1.f};
  gfx::ClipRect frameScissor{0, 0, 640, 480};
  if (fzr::rec::Target t; fzr::target_now(t)) {  // (render1-vk27: the newest draw state's)
    frameViewport = {t.viewport[0], t.viewport[1], t.viewport[2], t.viewport[3], t.viewport[4], t.viewport[5]};
    frameScissor = {t.scissor[0], t.scissor[1], t.scissor[2], t.scissor[3]};
  }
  g_recorder.cachedViewport = gx::map_logical_viewport(frameViewport);
  g_recorder.cachedScissor = gx::map_logical_scissor(frameScissor);
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

namespace detail {

void begin_recording(FramePacket& packet, size_t frameSlot) {
  CHECK(!g_recorder.active(), "A recording session is already active");
  if (g_recorder.normalRequested && screen::enable_normal_buffer()) {
    g_recorder.normalRequested = false;
  }
  g_recorder.packet = &packet;
  g_recorder.frameSlot = frameSlot;
  g_recorder.drawCallCount = 0;
  g_recorder.mergedDrawCallCount = 0;
  g_recorder.suspendedEfbPass.reset();
  s_alphaMarks.pass = s_alphaMarks.alpha = UINT32_MAX, s_alphaMarks.told = false;
  s_sortRun.pass = UINT32_MAX, s_sortRun.keys.clear();

  current_render_passes().emplace_back();
  auto& pass = current_render_passes()[0];
  pass.label = pass_label("EFB");
  set_efb_targets(pass);
  g_recorder.currentRenderPass = 0;
  {
    // (aurora_present_render_size: what the EFB's pixels are drawn at, for a host whose copies must be 1:1)
    const auto& size = pass.colorAttachments[SceneColorAttachmentIndex].size;
    const auto [logicalWidth, logicalHeight] = gx::logical_fb_size();
    g_renderSize.store(uint64_t{size.width} | uint64_t{size.height} << 16 | uint64_t{logicalWidth} << 32 |
                           uint64_t{logicalHeight} << 48,
                       std::memory_order_relaxed);
  }
  if (fzr::rec::copy_newest() == nullptr) {
    g_frameStartHeld = true;
    const auto& sz = pass.colorAttachments[SceneColorAttachmentIndex].size;
    g_recorder.cachedViewport = {0.f, 0.f, static_cast<float>(sz.width), static_cast<float>(sz.height), 0.f, 1.f};
    g_recorder.cachedScissor = {0, 0, static_cast<int32_t>(sz.width), static_cast<int32_t>(sz.height)};
    push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
    push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
    return;
  }
  g_frameStartHeld = false;
  frame_start(pass);
}
// (nogx5) the held frame start resolved once the stream's records are there (the reader, at each recorder packet: recording.hpp)
void frame_start_resolve() noexcept {
  if (!g_frameStartHeld) [[likely]]
    return;
  if (!g_recorder.active() || current_render_passes().empty() || fzr::rec::copy_newest() == nullptr)
    return;
  g_frameStartHeld = false;
  frame_start(current_render_passes()[0]);
}

RecordedFrame end_recording() {
  CHECK(g_recorder.active(), "No active recording session");
  AURORA_ASSERT(!g_recorder.inOffscreen, "end_frame called while offscreen rendering is active");
  AURORA_ASSERT(g_recorder.currentRenderPass == UINT32_MAX,
                "end_frame called before finish finalized the current render pass");
  auto& frame = g_recorder.frame();
  frame.stats.drawCallCount = g_recorder.drawCallCount;
  frame.stats.mergedDrawCallCount = g_recorder.mergedDrawCallCount;
  frame.stats.lastVertSize = frame.verts.size();
  frame.stats.lastUniformSize = frame.uniforms.size();
  frame.stats.lastIndexSize = frame.indices.size();
  frame.stats.lastStorageSize = frame.storage.size();
  frame_buffers_end(frame, g_frameDropsBy);  // (nogxU: the peaks and drops said, the next frame's sizes; frame.cpp)
  for (auto& d : g_frameDropsBy)
    d = 0;

#if defined(AURORA_GFX_DEBUG_GROUPS)
  if (!g_recorder.debugGroupStack.empty()) {
    for (auto& item : std::ranges::reverse_view(g_recorder.debugGroupStack)) {
      Log.warn("Debug group was not popped at end of frame: {}", item);
    }
    g_recorder.debugGroupStack.clear();
  }
#endif
  const RecordedFrame recorded{.packet = g_recorder.packet, .frameSlot = g_recorder.frameSlot};
  g_recorder.packet = nullptr;
  g_recorder.frameSlot = 0;
  g_offscreenCache.end_frame();
  offscreen_stats_frame();
  return recorded;
}

void shutdown_recording() {
  g_recorder.currentRenderPass = UINT32_MAX;
  offscreen_stats_end();
  frame_buffers_run_end();  // (nogxU: the run's `[frame-buffers]` line; frame.cpp)
  g_offscreenCache.clear();
  g_recorder.offscreenColor = {};
  g_recorder.offscreenDepth = {};
  g_recorder.offscreenDepthRead = {};
  g_recorder.suspendedEfbPass.reset();
  g_recorder.inOffscreen = false;
  g_recorder.packet = nullptr;
  g_recorder.frameSlot = 0;
  g_recorder.suppressRenderWorker = false;
  g_recorder.normalRequested = false;
}

namespace testing {

void suppress_render_worker(bool suppress) noexcept { g_recorder.suppressRenderWorker = suppress; }

void seed_offscreen_cache(uint32_t width, uint32_t height, gpu::TextureFormat colorFormat,
                          gpu::TextureFormat depthFormat) {
  const gpu::Extent3D size{width, height, 1};
  const OffscreenCacheEntry entry{
      .color = {.size = size, .format = colorFormat},
      .depth = {.size = size, .format = depthFormat},
  };
  g_offscreenCache.insert({width, height, colorFormat, depthFormat}, entry, entry.size_bytes());
}

OffscreenCacheStats offscreen_cache_stats() noexcept {
  return {.bytes = g_offscreenCache.cached_bytes(), .entries = g_offscreenCache.cached_count()};
}

bool is_offscreen_cached(uint32_t width, uint32_t height, gpu::TextureFormat colorFormat,
                         gpu::TextureFormat depthFormat) {
  return g_offscreenCache.contains({width, height, colorFormat, depthFormat});
}

} // namespace testing

uint32_t current_pass_index() noexcept { return g_recorder.currentRenderPass; }

void increment_merged_draw_count() noexcept {
  if (g_recorder.active()) {
    ++g_recorder.mergedDrawCallCount;
  }
}

} // namespace detail

// the texels to the texture's Vulkan image (render1-vk5: recorded at this frame's encode)
void queue_texture_upload_data(const uint8_t* data, uint32_t bytesPerRow, uint32_t rowsPerImage,
                               gpu::TexelCopyTextureInfo tex, gpu::Extent3D size) {
  vk::tex::upload(current_frame_packet().frameId, tex.texture.Get(), tex.mipLevel, tex.origin.x, tex.origin.y, size.width, size.height,
                  data, bytesPerRow, rowsPerImage);
}

void queue_texture_copy(gpu::TexelCopyTextureInfo src, gpu::TexelCopyTextureInfo dst, gpu::Extent3D size) {
  auto& frame = current_frame_packet();
  if (g_recorder.currentRenderPass != UINT32_MAX) {
    enqueue_pass(frame, g_recorder.currentRenderPass);
    g_recorder.currentRenderPass = UINT32_MAX;
  }

  const auto copyIndex = static_cast<uint32_t>(frame.textureCopies.size());
  frame.textureCopies.emplace_back(TextureCopy{
      .src = std::move(src),
      .dst = std::move(dst),
      .size = size,
  });
  frame.ops.emplace_back(capture_frame_op(frame, FrameOpType::TextureCopy, copyIndex));
}

void begin_color_pass(const ColorPassDescriptor& desc) {
  auto& frame = current_frame_packet();
  if (g_recorder.currentRenderPass != UINT32_MAX) {
    enqueue_pass(frame, g_recorder.currentRenderPass);
  }

  RenderPass pass{
      .label = desc.label != nullptr ? desc.label : "",
      .depthStencilView = desc.depthStencilView,
      .depthStencilFormat = desc.depthStencilFormat,
      .msaaSamples = desc.sampleCount,
      .clearDepthValue = desc.depthClearValue,
      .depthLoadOp = desc.depthLoadOp,
      .depthStoreOp = desc.depthStoreOp,
      .stencilLoadOp = desc.stencilLoadOp,
      .stencilStoreOp = desc.stencilStoreOp,
      .stencilClearValue = desc.stencilClearValue,
      .clearDepth = desc.depthLoadOp == gpu::LoadOp::Clear,
      .hasDepth = desc.hasDepth,
      .hasStencil = desc.hasStencil,
  };
  set_single_color_target(pass, desc.colorFormat, desc.targetSize, desc.colorView, desc.resolveView);
  auto& color = pass.colorAttachments[SceneColorAttachmentIndex];
  color.clearValue = {
      static_cast<float>(desc.clearColor.r),
      static_cast<float>(desc.clearColor.g),
      static_cast<float>(desc.clearColor.b),
      static_cast<float>(desc.clearColor.a),
  };
  color.loadOp = desc.colorLoadOp;
  color.storeOp = desc.colorStoreOp;
  color.clear = desc.colorLoadOp == gpu::LoadOp::Clear;
  pass.commands.reserve(128);
  frame.renderPasses.emplace_back(std::move(pass));
  g_recorder.currentRenderPass = static_cast<uint32_t>(frame.renderPasses.size() - 1);

  g_recorder.cachedViewport = {
      0.f, 0.f, static_cast<float>(desc.targetSize.width), static_cast<float>(desc.targetSize.height), 0.f, 1.f};
  g_recorder.cachedScissor = {0, 0, static_cast<int32_t>(desc.targetSize.width),
                              static_cast<int32_t>(desc.targetSize.height)};
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

void end_color_pass() {
  if (g_recorder.currentRenderPass == UINT32_MAX) {
    return;
  }
  enqueue_pass(current_frame_packet(), g_recorder.currentRenderPass);
  g_recorder.currentRenderPass = UINT32_MAX;
}


template <>
gx::DrawData* get_last_draw_command() {
  if (g_recorder.currentRenderPass >= current_render_passes().size()) {
    return nullptr;
  }
  auto& last = current_render_passes()[g_recorder.currentRenderPass].commands.back();
  if (last.type != CommandType::Draw || last.data.draw.encoder != DrawEncoder::Gx) {
    return nullptr;
  }
  return &inline_payload<gx::DrawData>(last.data.draw.payload.data());
}

Vec2<uint32_t> get_render_target_size() noexcept {
  if (g_recorder.currentRenderPass < current_render_passes().size()) {
    const auto& size =
        current_render_passes()[g_recorder.currentRenderPass].colorAttachments[SceneColorAttachmentIndex].size;
    return {size.width, size.height};
  }
  const auto windowSize = window::get_window_size();
  return {windowSize.fb_width, windowSize.fb_height};
}

void set_viewport(const Viewport& cmd) noexcept {
  if (cmd != g_recorder.cachedViewport) {
    push_command(CommandType::SetViewport, Command::Data{.setViewport = cmd});
    g_recorder.cachedViewport = cmd;
  }
}

void set_scissor(const ClipRect& cmd) noexcept {
  if (cmd != g_recorder.cachedScissor) {
    push_command(CommandType::SetScissor, Command::Data{.setScissor = cmd});
    g_recorder.cachedScissor = cmd;
  }
}

template <>
void push_draw_command(clear::DrawData data) {
  push_draw_command(make_draw_command(DrawEncoder::Clear, data));
}

// An EFB clear's draw waits for its pipeline, as in AURORA_DRAWS_BLOCKING: a clear left out leaves the frame before in the EFB (the
// wrong picture, not a missing piece), and there are three clear pipelines in all. The game's boot clear (a copy with clear of
// part of the EFB, frame 2: a black picture) was the one draw left out on cold starts (nativepace2, 2026-11-15: 30 ms after
// the compile threads started); a draw waits once for each, a few ms.
template <>
PipelineRef pipeline_ref(const clear::PipelineConfig& config) {
  return xxh3_hash(config);  // (the Vulkan backend draws the clear itself: vk.cpp draw_clear)
}

bool in_render_pass() noexcept { return g_recorder.currentRenderPass != UINT32_MAX; }

bool render_size(uint32_t out[4]) noexcept {
  const uint64_t v = g_renderSize.load(std::memory_order_relaxed);
  if (v == 0)
    return false;
  for (int i = 0; i < 4; ++i)
    out[i] = static_cast<uint32_t>(v >> (16 * i)) & 0xFFFFu;
  return true;
}

void resolve_pass_into(TextureHandle texture, ClipRect rect, bool clearColor, bool clearAlpha, bool clearDepth,
                       Vec4<float> clearColorValue, float clearDepthValue, GXTexFmt resolveFormat,
                       GXPixelFmt sourceFormat, const std::array<float, 8>* xfbParams) {
  // Resolve current render pass
  auto& prevPass = current_render_passes()[g_recorder.currentRenderPass];
  prevPass.resolveTarget = std::move(texture);
  prevPass.resolveRect = rect;
  prevPass.resolveFormat = resolveFormat;
  prevPass.resolveSourceFormat = sourceFormat;
  const auto srcW = static_cast<float>(prevPass.colorAttachments[SceneColorAttachmentIndex].size.width);
  const auto srcH = static_cast<float>(prevPass.colorAttachments[SceneColorAttachmentIndex].size.height);
  const tex_copy_conv::Uniforms uniforms{
      .offset = {static_cast<float>(rect.x) / srcW, static_cast<float>(rect.y) / srcH},
      .scale = {static_cast<float>(rect.width) / srcW, static_cast<float>(rect.height) / srcH},
      .opaqueAlpha = !gx::efb_has_alpha(sourceFormat),
  };
  if (xfbParams != nullptr) {
    // The display copy: filter coefficients and 1/gamma as given; the clamp rows (EFB pixels) as UV row centres
    const auto& p = *xfbParams;
    const tex_copy_conv::XfbUniform xfb{
        .offset = {uniforms.offset.x, uniforms.offset.y},
        .scale = {uniforms.scale.x, uniforms.scale.y},
        .coef = {p[0], p[1], p[2], p[3]},
        .clamp = {(p[4] + 0.5f) / srcH, (p[5] + 0.5f) / srcH, 1.f / srcH, 0.f},
    };
    prevPass.resolveUniformRange = push_uniform(xfb);
    const auto& dst = prevPass.resolveTarget;
    // (render1-vk79, D1: the copy of a float EFB into a float picture is an identity too (copy_vk.cpp kXfbFloat: x 64 / 64); an
    // 8-bit picture of a float EFB is not (its cut at white and its rounding). The pass's trailing pass decides the rest: finish)
    const bool floatEfb = prevPass.colorAttachments[SceneColorAttachmentIndex].format == gpu::TextureFormat::RGBA16Float;
    prevPass.displayIdentity = p[0] == 0.f && p[1] == 64.f && p[2] == 0.f && p[3] == 1.f && rect.x == 0 && rect.y == 0 &&
                               static_cast<float>(rect.width) == srcW && static_cast<float>(rect.height) == srcH && dst &&
                               dst->size.width == static_cast<uint32_t>(rect.width) && dst->size.height == static_cast<uint32_t>(rect.height) &&
                               (dst->format == gpu::TextureFormat::RGBA16Float) == floatEfb;
  } else {
    prevPass.resolveUniformRange = push_uniform(uniforms);
  }
  enqueue_pass(current_frame_packet(), g_recorder.currentRenderPass);

  // Populate new render pass from previous
  const auto msaaSamples = prevPass.msaaSamples;
  const auto& targetSize = prevPass.colorAttachments[SceneColorAttachmentIndex].size;
  const auto left = std::clamp<int32_t>(rect.x, 0, static_cast<int32_t>(targetSize.width));
  const auto top = std::clamp<int32_t>(rect.y, 0, static_cast<int32_t>(targetSize.height));
  const auto right = std::clamp<int32_t>(rect.x + rect.width, left, static_cast<int32_t>(targetSize.width));
  const auto bottom = std::clamp<int32_t>(rect.y + rect.height, top, static_cast<int32_t>(targetSize.height));
  const ClipRect clearRect{.x = left, .y = top, .width = right - left, .height = bottom - top};
  const bool fullTarget = left == 0 && top == 0 && right == targetSize.width && bottom == targetSize.height;
  RenderPass newPass{
      .label = pass_label(g_recorder.inOffscreen ? "Offscreen" : "EFB"),
      .colorAttachments = prevPass.colorAttachments,
      .colorAttachmentCount = prevPass.colorAttachmentCount,
      .depthStencilView = prevPass.depthStencilView,
      .depthStencilFormat = prevPass.depthStencilFormat,
      .copySourceTexture = prevPass.copySourceTexture,
      .copySourceView = prevPass.copySourceView,
      .copySourceDepthView = prevPass.copySourceDepthView,
      .copySourceNormalTexture = prevPass.copySourceNormalTexture,
      .msaaSamples = msaaSamples,
      .clearDepthValue = clearDepthValue,
      .clearDepth = clearDepth && fullTarget,
      .hasDepth = prevPass.hasDepth,
      .hasStencil = prevPass.hasStencil,
  };
  const bool fullColorClear = clearColor && clearAlpha && fullTarget;
  for (uint32_t i = 0; i < newPass.colorAttachmentCount; ++i) {
    auto& color = newPass.colorAttachments[i];
    color.loadOp = gpu::LoadOp::Undefined;
    if (clears_with_depth(color.semantic) && clearDepth && fullTarget) {
      color.clear = true;
    } else {
      color.clear = false;
    }
  }
  if (fullColorClear) {
    auto& sceneColor = newPass.colorAttachments[SceneColorAttachmentIndex];
    sceneColor.clear = true;
    sceneColor.clearValue = clearColorValue;
  }
  newPass.commands.reserve(2048);
  current_render_passes().emplace_back(std::move(newPass));
  ++g_recorder.currentRenderPass;

  const bool drawClearColor = clearColor && !fullColorClear;
  const bool drawClearAlpha = clearAlpha && !fullColorClear;
  const bool drawClearDepth = clearDepth && !fullTarget;
  if (clearRect.width > 0 && clearRect.height > 0 && (drawClearColor || drawClearAlpha || drawClearDepth)) {
    // If we're only clearing a portion of the render target (or only one of color/alpha), perform a clear draw
    push_draw_command(clear::DrawData{
        .pipeline = pipeline_ref(clear::PipelineConfig{
            .clearColor = drawClearColor,
            .clearAlpha = drawClearAlpha,
            .clearDepth = drawClearDepth,
        }),
        .color =
            gpu::Color{
                .r = clearColorValue.x(),
                .g = clearColorValue.y(),
                .b = clearColorValue.z(),
                .a = clearColorValue.w(),
            },
        .depth = clearDepthValue,
        .rect = clearRect,
        .clearColor = drawClearColor,
        .clearAlpha = drawClearAlpha,
        .clearDepth = drawClearDepth,
    });
  }
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

// (render1-vk19) Dawn's conversion deleted; Vulkan never ran one (338199a's paletteConvs were Dawn's encoding.cpp's alone). The game
// draws no palette texture (render1/gc-techniques-map.md: TLUT only in memcard.c), so an ask is said, once, with its count
void queue_palette_conv(tex_palette_conv::ConvRequest req) {
  static std::atomic<uint64_t> asked{0};
  if (asked.fetch_add(1, std::memory_order_relaxed) == 0)
    std::fprintf(stderr, "[gfx] !!! a palette conversion asked (C4/C8 from a copy, %ux%u): not drawn on Vulkan (its texture stays "
                 "as made) !!!\n", req.src ? req.src->size.width : 0u, req.src ? req.src->size.height : 0u);
}

bool is_offscreen() noexcept { return g_recorder.inOffscreen; }
// (render1 step 6) a picture target's cell: see recording.hpp
gpu::TextureFormat offscreen_color_format() noexcept {
  return g_recorder.inOffscreen ? g_recorder.offscreenColor.format : gpu::TextureFormat::Undefined;
}
bool add_cell_copy(TextureHandle dst, ClipRect rect) noexcept {
  if (!g_recorder.inOffscreen || g_recorder.currentRenderPass == UINT32_MAX || !dst)
    return false;
  auto& pass = current_render_passes()[g_recorder.currentRenderPass];
  RenderPass::CellCopy c{.rect = rect};
  if (dst->size.width != static_cast<uint32_t>(rect.width) || dst->size.height != static_cast<uint32_t>(rect.height)) {
    const auto srcW = static_cast<float>(pass.colorAttachments[SceneColorAttachmentIndex].size.width);
    const auto srcH = static_cast<float>(pass.colorAttachments[SceneColorAttachmentIndex].size.height);
    const tex_copy_conv::Uniforms u{
        .offset = {static_cast<float>(rect.x) / srcW, static_cast<float>(rect.y) / srcH},
        .scale = {static_cast<float>(rect.width) / srcW, static_cast<float>(rect.height) / srcH},
    };
    c.uniformRange = push_uniform(u);
    c.scaled = true;
  }
  c.dst = std::move(dst);
  pass.cellCopies.push_back(std::move(c));
  return true;
}

bool has_normal_attachment() noexcept {
  CHECK(g_recorder.currentRenderPass != UINT32_MAX, "has_normal_attachment called outside of a frame");
  const auto& pass = current_render_passes()[g_recorder.currentRenderPass];
  for (uint32_t i = 0; i < pass.colorAttachmentCount; ++i) {
    if (pass.colorAttachments[i].semantic == ColorAttachmentSemantic::Normal) {
      return true;
    }
  }
  return false;
}

// The layout's key is a hash (a streaming XXH3 state): asked up to three times a GPU draw for a value that changes once a
// pass, it cost the stream thread ~0.2-0.4 ms a frame (waste-audit AUDIT.md #6). The last one is kept (per thread) and
// given again while everything the key is made of is equal; else made and hashed as before.
static bool same_target_inputs(const RenderTargetLayout& a, const RenderTargetLayout& b) noexcept {
  if (a.colorAttachmentCount != b.colorAttachmentCount || a.depthStencilFormat != b.depthStencilFormat || a.sampleCount != b.sampleCount)
    return false;
  for (size_t i = 0; i < a.colorAttachments.size(); ++i) {
    const auto &x = a.colorAttachments[i], &y = b.colorAttachments[i];
    if (x.semantic != y.semantic || x.format != y.format || x.width != y.width || x.height != y.height)
      return false;
  }
  return true;
}

RenderTargetLayout get_render_target_layout() noexcept {
  CHECK(g_recorder.currentRenderPass != UINT32_MAX, "get_render_target_layout called outside of a frame");
  thread_local RenderTargetLayout last{};
  thread_local bool have = false;
  RenderTargetLayout layout = current_render_passes()[g_recorder.currentRenderPass].target_layout_unhashed();
  if (have && same_target_inputs(layout, last))
    return last;
  finalize_render_target_layout(layout);
  last = layout, have = true;
  return layout;
}

bool push_custom_draw(DrawTypeId type, const void* payload, size_t payloadSize) {
  if (type == InvalidDrawType) {
    Log.warn("push_custom_draw: invalid draw type");
    return false;
  }
  if (payloadSize > InlineDrawPayloadSize) {
    Log.warn("push_custom_draw: payload size {} exceeds inline payload size {}", payloadSize, InlineDrawPayloadSize);
    return false;
  }
  if (payloadSize > 0 && payload == nullptr) {
    Log.warn("push_custom_draw: non-zero payload size with null payload");
    return false;
  }
  if (!detail::draw_type_known(type)) {
    Log.warn("push_custom_draw: unregistered draw type {:#x}", type);
    return false;
  }

  gx::fifo::drain();

  if (!g_recorder.active() || g_recorder.currentRenderPass == UINT32_MAX) {
    Log.warn("push_custom_draw: called outside an active render pass");
    return false;
  }

  CustomDrawCommand draw{};
  draw.type = type;
  draw.payloadSize = static_cast<uint32_t>(payloadSize);
  if (payloadSize > 0) {
    std::memcpy(draw.payload.data(), payload, payloadSize);
  }
  push_command(CommandType::CustomDraw, Command::Data{.customDraw = draw});
  ++g_recorder.drawCallCount;
  return true;
}

RenderTargetLayout offscreen_target_layout(const RenderTargetLayout& scene, uint32_t samples) noexcept {
  // (start_offscreen's pass: set_single_color_target in the scene's format, the scene's depth format, hasDepth)
  RenderTargetLayout layout{.colorAttachmentCount = 1, .depthStencilFormat = scene.depthStencilFormat, .sampleCount = samples};
  layout.colorAttachments[SceneColorAttachmentIndex] = scene.colorAttachments[SceneColorAttachmentIndex];
  layout.colorAttachments[SceneColorAttachmentIndex].semantic = ColorAttachmentSemantic::SceneColor;
  finalize_render_target_layout(layout);
  return layout;
}

void begin_offscreen(uint32_t width, uint32_t height, uint32_t samples) {
  AURORA_ASSERT(width != 0 && height != 0, "begin_offscreen requires nonzero dimensions ({}x{})", width, height);
  AURORA_ASSERT(g_recorder.active() && g_recorder.currentRenderPass != UINT32_MAX,
                "begin_offscreen called outside of an active recording frame");

  if (g_recorder.inOffscreen) {
    finish_current_offscreen();
  } else {
    suspend_efb();
  }
  start_offscreen(width, height, samples);
}

void end_offscreen() {
  finish_current_offscreen();
  restore_efb();
}

void push_clear_rect(ClipRect rect, bool color, bool alpha, bool depth, Vec4<float> value, float depthValue) noexcept {
  // (P6 copies' stub of the core request (4b): what resolve_pass_into's partial clear does, without a resolve)
  if (!g_recorder.active() || g_recorder.currentRenderPass == UINT32_MAX || !(color || alpha || depth))
    return;
  const auto& size = current_render_passes()[g_recorder.currentRenderPass].colorAttachments[SceneColorAttachmentIndex].size;
  const auto left = std::clamp<int32_t>(rect.x, 0, static_cast<int32_t>(size.width));
  const auto top = std::clamp<int32_t>(rect.y, 0, static_cast<int32_t>(size.height));
  const auto right = std::clamp<int32_t>(rect.x + rect.width, left, static_cast<int32_t>(size.width));
  const auto bottom = std::clamp<int32_t>(rect.y + rect.height, top, static_cast<int32_t>(size.height));
  if (right <= left || bottom <= top)
    return;
  push_draw_command(clear::DrawData{
      .pipeline = pipeline_ref(clear::PipelineConfig{.clearColor = color, .clearAlpha = alpha, .clearDepth = depth}),
      .color = gpu::Color{.r = value.x(), .g = value.y(), .b = value.z(), .a = value.w()},
      .depth = depthValue,
      .rect = {.x = left, .y = top, .width = right - left, .height = bottom - top},
  });
  // (the clear draw sets the whole target's viewport and its own scissor: the pass's back)
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

bool offscreen_load_clear(Vec4<float> value, bool depth, float depthValue) noexcept {
  if (!g_recorder.active() || !g_recorder.inOffscreen || g_recorder.currentRenderPass == UINT32_MAX)
    return false;
  auto& pass = current_render_passes()[g_recorder.currentRenderPass];
  auto& color = pass.colorAttachments[SceneColorAttachmentIndex];
  if (pass.colorAttachmentCount != 1 || !color.clear || !pass.clearDepth || (depth && depthValue != pass.clearDepthValue))
    return false;
  const bool untouched = std::all_of(pass.commands.begin(), pass.commands.end(), [](const Command& c) {
    return c.type == CommandType::SetViewport || c.type == CommandType::SetScissor;
  });
  if (untouched) {
    color.clearValue = value;
    return true;
  }
  return color.clearValue.x() == value.x() && color.clearValue.y() == value.y() && color.clearValue.z() == value.z() &&
         color.clearValue.w() == value.w();
}

bool create_pass(uint32_t width, uint32_t height) {
  if (width == 0 || height == 0) {
    Log.warn("create_pass: invalid size {}x{}", width, height);
    return false;
  }

  gx::fifo::drain();

  if (!g_recorder.active() || g_recorder.currentRenderPass == UINT32_MAX) {
    Log.warn("create_pass: called outside an active render pass");
    return false;
  }
  if (g_recorder.inOffscreen) {
    Log.warn("create_pass: an offscreen pass is already active (nesting is unsupported)");
    return false;
  }

  begin_offscreen(width, height);
  return true;
}


bool push_encoder_task(EncoderTaskId type, const void* payload, size_t payloadSize) {
  if (type == InvalidEncoderTask) {
    Log.warn("push_encoder_task: invalid encoder task type");
    return false;
  }
  if (payloadSize > InlineDrawPayloadSize) {
    Log.warn("push_encoder_task: payload size {} exceeds inline payload size {}", payloadSize, InlineDrawPayloadSize);
    return false;
  }
  if (payloadSize > 0 && payload == nullptr) {
    Log.warn("push_encoder_task: non-zero payload size with null payload");
    return false;
  }
  if (!detail::encoder_task_known(type)) {
    Log.warn("push_encoder_task: unregistered encoder task type {:#x}", type);
    return false;
  }

  gx::fifo::drain();
  // (fzr, imm7's find: a part's open batch / the catch-all's open Draw lands before the task seals the pass, as at every other seal)

  if (!g_recorder.active() || g_recorder.currentRenderPass == UINT32_MAX) {
    Log.warn("push_encoder_task: called outside an active render pass");
    return false;
  }
  if (g_recorder.inOffscreen) {
    Log.warn("push_encoder_task: unsupported while an offscreen pass is active");
    return false;
  }

  // Seal the current EFB pass, record the task between it and a continuation
  // pass that loads the existing contents. EFB writes persist into the continuation, so
  // content keeps the sealed pass alive even without a consumer.
  auto& frame = current_frame_packet();
  auto& prevPass = current_render_passes()[g_recorder.currentRenderPass];
  prevPass.discardable = !prevPass.has_consumer() && !prevPass.has_content();
  enqueue_pass(frame, g_recorder.currentRenderPass);

  const auto taskIndex = static_cast<uint32_t>(frame.encoderTasks.size());
  auto& task = frame.encoderTasks.emplace_back(EncoderTask{.type = type});
  task.payloadSize = static_cast<uint32_t>(payloadSize);
  if (payloadSize > 0) {
    std::memcpy(task.payload.data(), payload, payloadSize);
  }
  frame.ops.emplace_back(capture_frame_op(frame, FrameOpType::EncoderTask, taskIndex));

  resume_efb_pass_loading(prevPass);
  return true;
}

template <>
void push_draw_command(gx::DrawData data) {
  s_alphaMarks.told = true;  // (alpha_marks_gx_draw, by its caller just before)
  push_draw_command(make_draw_command(DrawEncoder::Gx, data));
}

void alpha_marks_gx_draw(uint8_t bits, uint32_t alpha) noexcept {
  using namespace gx::alpha_mark_bits;
  const bool pending = s_alphaMarks.alpha != UINT32_MAX && s_alphaMarks.pass == g_recorder.currentRenderPass;
  if (pending && ((bits & Fills) != 0 || ((bits & (Marks | Fixed)) != 0 && alpha != s_alphaMarks.alpha)))
    alpha_marks_fill();
  if ((bits & Marks) != 0 && g_recorder.currentRenderPass != UINT32_MAX) {
    s_alphaMarks.pass = g_recorder.currentRenderPass;
    s_alphaMarks.alpha = alpha;
    s_alphaMarks.marking.fetch_add(1, std::memory_order_relaxed);
  }
}

void alpha_marks_told() noexcept { s_alphaMarks.told = true; }

void alpha_marks_fill() noexcept {
  if (s_alphaMarks.alpha == UINT32_MAX)
    return;
  const uint32_t alpha = s_alphaMarks.alpha;
  const bool here = s_alphaMarks.pass == g_recorder.currentRenderPass && g_recorder.currentRenderPass != UINT32_MAX;
  s_alphaMarks.alpha = UINT32_MAX;
  if (!here)
    return;  // (its pass is gone: enqueue_pass filled it, or the frame ended)
  const auto& size = current_render_passes()[g_recorder.currentRenderPass].colorAttachments[SceneColorAttachmentIndex].size;
  s_alphaMarks.told = true;  // (the fill's own draw)
  s_alphaMarks.fills.fetch_add(1, std::memory_order_relaxed);
  // the fixed alpha as the alpha draw wrote it (gx/pipeline.cpp render: the same division), by the shader with the blender off
  push_draw_command(clear::DrawData{
      .pipeline = pipeline_ref(clear::PipelineConfig{.clearColor = false, .clearAlpha = true, .clearDepth = false, .marked = 1}),
      .color = gpu::Color{0.f, 0.f, 0.f, static_cast<float>(alpha) / 255.f},
      .depth = 0.f,
      .rect = {0, 0, static_cast<int32_t>(size.width), static_cast<int32_t>(size.height)},
      .marked = true,
      .clearAlpha = true,
  });
  // (the clear draw sets the whole target's viewport and its own scissor: the pass's back)
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

namespace {
std::atomic_bool s_drawsBlocking{false};  // (set_draws_blocking: the host's setting; pipeline_ref reads it on any thread)
}  // namespace
void set_draws_blocking(bool on) noexcept { s_drawsBlocking.store(on, std::memory_order_relaxed); }
bool draws_blocking() noexcept { return s_drawsBlocking.load(std::memory_order_relaxed); }
void alpha_mark_counts(uint64_t out[2]) noexcept {
  out[0] = s_alphaMarks.fills.load(std::memory_order_relaxed), out[1] = s_alphaMarks.marking.load(std::memory_order_relaxed);
}


template <>
PipelineRef pipeline_ref(const gx::PipelineConfig& config) {
  return xxh3_hash(config);  // (the config's identity: the Vulkan backend makes what it draws from the told forms)
}


// (render1-vk79, D6) THE DISPLAY COPY's TRAILING PASS: resolve_pass_into begins the pass after every copy, the display copy's too,
// with that copy's clear. When the frame draws nothing more into it, it goes: the next frame's first pass clears the whole EFB
// (begin_recording's pass 0: colour with its alpha, the depth and every other target, from the newest copy's clear record), so
// its clear (and under MSAA its resolve) was read by no one; and the picture stays in the EFB for the display (D1:
// displayIdentity, vk.cpp's direct picture). A frame that draws after its display copy keeps the pass and shows no copy from
// the EFB (every displayIdentity of the frame off). Its draws: a GX or custom draw other than an EFB clear, or a copy
namespace {
bool trailing_dead(const RenderPassList& passes, uint32_t at) noexcept {
  if (at == 0 || at >= passes.size())
    return false;
  const RenderPass& copy = passes[at - 1];
  if (!copy.resolveTarget || copy.resolveFormat != tex_copy_conv::XfbCopyFormat)
    return false;
  const RenderPass& p = passes[at];
  if (p.has_consumer())
    return false;
  for (const auto& c : p.commands)
    if (c.type == CommandType::CustomDraw || (c.type == CommandType::Draw && c.data.draw.encoder != clear_draw_encoder()))
      return false;
  return true;
}
struct Trailing {
  uint64_t left = 0, drawn = 0;
} s_trailing;
} // namespace

void finish() {
  if (!g_recorder.active()) {
    return;
  }
  AURORA_ASSERT(!g_recorder.inOffscreen, "finish called while offscreen rendering is active");
  if (g_recorder.currentRenderPass != UINT32_MAX) {
    auto& frame = current_frame_packet();
    frame.uniforms.append_zeroes(gx::MaxUniformSize);
    const uint32_t at = g_recorder.currentRenderPass;
    // (what lands in the pass at its end lands first: a part's open batch, the alpha marks' fill: enqueue_pass's own order)
    if (s_alphaMarks.alpha != UINT32_MAX)
      alpha_marks_fill();
    auto& passes = current_render_passes();
    if (trailing_dead(passes, at)) {
      passes.pop_back();
      ++s_trailing.left;
    } else {
      for (auto& p : passes)
        p.displayIdentity = false;
      s_trailing.drawn += at > 0 && passes[at - 1].resolveTarget && passes[at - 1].resolveFormat == tex_copy_conv::XfbCopyFormat;
      enqueue_pass(frame, at);
    }
    if ((s_trailing.left + s_trailing.drawn) % 3600 == 1)
      std::fprintf(stderr, "aurora: the display copy's trailing pass: left out %llu frames, kept %llu (drawn into after the copy)\n",
                   static_cast<unsigned long long>(s_trailing.left), static_cast<unsigned long long>(s_trailing.drawn));
    g_recorder.currentRenderPass = UINT32_MAX;
  }
}

void frame_buffer_bytes(size_t out[4]) noexcept {
  if (!g_recorder.active()) {
    out[0] = out[1] = out[2] = out[3] = 0;
    return;
  }
  auto& frame = current_frame_packet();
  out[0] = frame.verts.size(), out[1] = frame.indices.size(), out[2] = frame.uniforms.size(), out[3] = frame.storage.size();
}

bool draw_fits(size_t vertexBytes, size_t indexBytes) noexcept {
  if (!g_recorder.active()) {
    return true;
  }
  // AURORA_TEST_VERTEX_LIMIT=<bytes> (a test): a frame's vertex buffer as if it were this small
  static const size_t testLimit = [] {
    const char* v = std::getenv("AURORA_TEST_VERTEX_LIMIT");
    return v != nullptr ? static_cast<size_t>(std::strtoull(v, nullptr, 10)) : size_t{0};
  }();
  auto& frame = current_frame_packet();
  const bool vfits = has_room(frame.verts, vertexBytes, 4, gx::MaxUniformSize) &&
                     (testLimit == 0 || frame.verts.size() + vertexBytes <= testLimit);
  const bool ifits = has_room(frame.indices, indexBytes, 4, gx::MaxUniformSize);
  const bool ufits = has_room(frame.uniforms, 2 * gx::MaxUniformSize, resources().limits.minUniformBufferOffsetAlignment,
                              gx::MaxUniformSize);
  const bool fits = vfits && ifits && ufits;
  if (!fits) {
    // (nogxN) which buffer: once at the first drop and once more at each tenfold count (the first line named the vertices' bytes
    // whichever buffer was full)
    const uint64_t n = g_overflowDrops.load(std::memory_order_relaxed);
    if (n == 0 || n == 1000 || n == 100000 || n == 1000000)
      Log.error("frame buffer full at a draw (drop {}): vertices {} of {} (+{}), indices {} of {} (+{}), uniforms {} of {}, storage {} of {}", n,
                frame.verts.size(), frame.verts.capacity(), vertexBytes, frame.indices.size(), frame.indices.capacity(), indexBytes,
                frame.uniforms.size(), frame.uniforms.capacity(), frame.storage.size(), frame.storage.capacity());
    note_overflow("draw", frame.verts.size(), vertexBytes,
                  !ufits ? detail::FrameBuffer::Uniforms : !vfits ? detail::FrameBuffer::Vertices : detail::FrameBuffer::Indices);
  }
  return fits;
}

uint64_t overflow_drops() noexcept { return g_overflowDrops.load(std::memory_order_relaxed); }

// AURORA_DRAW_STATS (gx command_processor.cpp drawstats, a measure): this frame's GX draws, and those of them in passes whose draws are,
// in order, those of the same pass of the frame before: equal in every field (strict), or in all but their buffer places and
// immediates (loose: the same pipelines, textures and counts)
void detail::draw_stats_repeats(uint64_t& draws, uint64_t& strict, uint64_t& loose) noexcept {
  static std::vector<std::pair<uint64_t, uint64_t>> before, now;
  now.clear();
  for (const auto& pass : current_render_passes()) {
    uint64_t a = 0x9E3779B97F4A7C15ull, b = a, n = 0;
    const auto mix = [](uint64_t h, uint64_t v) { return (h ^ v) * 0x100000001B3ull + (h >> 29); };
    for (const auto& c : pass.commands) {
      if (c.type != CommandType::Draw || c.data.draw.encoder != DrawEncoder::Gx) {
        a = mix(a, 0xC0FFEEull + static_cast<uint64_t>(c.type)), b = mix(b, 0xC0FFEEull + static_cast<uint64_t>(c.type));
        continue;
      }
      const auto& d = *reinterpret_cast<const gx::DrawData*>(c.data.draw.payload.data());
      ++n;
      for (const uint64_t v : {static_cast<uint64_t>(d.pipeline), static_cast<uint64_t>(d.bindGroups.textureBindGroup),
                               static_cast<uint64_t>(d.bindGroups.softBindGroup), uint64_t{d.vtxCount}, uint64_t{d.indexCount},
                               uint64_t{d.instanceCount}, uint64_t{d.dstAlpha}}) {
        a = mix(a, v), b = mix(b, v);
      }
      for (const uint64_t v : {uint64_t{d.vertRange.offset}, uint64_t{d.idxRange.offset}, uint64_t{d.uniformRange.offset},
                               uint64_t{d.immediateData.currentPnMtx}, uint64_t{d.immediateData.fogRangeBase}})
        a = mix(a, v);
      for (const auto v : d.immediateData.arrayStart)
        a = mix(a, v);
    }
    now.emplace_back(a, b);
    const size_t k = now.size() - 1;
    draws += n;
    if (k < before.size()) {
      strict += before[k].first == a ? n : 0;
      loose += before[k].second == b ? n : 0;
    }
  }
  std::swap(before, now);
}

Range push_verts(const uint8_t* data, size_t length, size_t alignment) {
  if (!check_recording("push_verts")) {
    return {};
  }
  return push(current_frame_packet().verts, data, length, alignment);
}

Range push_indices(const uint8_t* data, size_t length, size_t alignment) {
  if (!check_recording("push_indices")) {
    return {};
  }
  return push(current_frame_packet().indices, data, length, alignment);
}

Range push_uniform(const uint8_t* data, size_t length) {
  if (!check_recording("push_uniform")) {
    return {};
  }
  auto& frame = current_frame_packet();
  const Range range = push(frame.uniforms, data, length, resources().limits.minUniformBufferOffsetAlignment);
  return range;
}

Range push_storage(const uint8_t* data, size_t length) {
  if (!check_recording("push_storage")) {
    return {};
  }
  return push(current_frame_packet().storage, data, length, resources().limits.minStorageBufferOffsetAlignment);
}
uint8_t* storage_bytes(Range r) noexcept {
  auto& s = current_frame_packet().storage;
  if (r.size == 0 || uint64_t{r.offset} + r.size > s.size())
    return nullptr;
  return s.data() + r.offset;
}


uint32_t align_uniform(uint32_t value) {
  return AURORA_ALIGN(value, detail::resources().limits.minUniformBufferOffsetAlignment);
}

void insert_debug_marker(std::string label) {
#if defined(AURORA_GFX_DEBUG_GROUPS)
  auto& markers = current_frame_packet().debugMarkers;
  const auto idx = markers.size();
  markers.emplace_back(std::move(label));
  push_command(CommandType::DebugMarker, {.debugMarkerIndex = idx});
#endif
}

void push_debug_group(std::string label) {
#if defined(AURORA_GFX_DEBUG_GROUPS)
  g_recorder.debugGroupStack.push_back(std::move(label));
#endif
}
} // namespace aurora::gfx

void push_debug_group(const char* label) {
#ifdef AURORA_GFX_DEBUG_GROUPS
  aurora::gfx::g_recorder.debugGroupStack.emplace_back(label);
#endif
}
void pop_debug_group() {
#ifdef AURORA_GFX_DEBUG_GROUPS
  if (aurora::gfx::g_recorder.debugGroupStack.empty()) {
    aurora::gfx::Log.error("Debug group stack underflowed!");
    return;
  }

  aurora::gfx::g_recorder.debugGroupStack.pop_back();
#endif
}

uint64_t aurora_overflow_drops() { return aurora::gfx::overflow_drops(); }

namespace aurora::gfx {
const uint8_t* staged_verts(uint32_t at, uint32_t bytes) noexcept {
  const auto& v = g_recorder.frame().verts;
  return uint64_t{at} + bytes <= v.size() ? v.data() + at : nullptr;
}
}  // namespace aurora::gfx
