// THE FRAME (frame.hpp; render1-vk17: Dawn deleted). A frame's data lives in host memory of its own (HostBlock, taken from a pool at
// its start and given back when the packet that holds it is let go: the frame packet's life depends on nothing of the GPU's), is
// recorded by the stream thread (recording.cpp), and is walked on Vulkan by the render worker at the frame's end (vk::frame_end).
// AURORA_REDRAW: the frame last ended is held, and each picture between walks it again with its uniforms patched (redraw_held).
#include "../vk/vk.hpp"
#include "../vk/gx_buffers.hpp"
#include "../fzr/fzr.hpp"
#include "../fzr/batch.hpp"
#include "../fzr/models.hpp"  // (render1-vk85: the baked models' kits and markers)
#include "../fzr/geom.hpp"
#include "../fzr/kit.hpp"
#include "../gx/recomp.hpp"
#include "stagelog.hpp"
#include "stall.hpp"
#include "efb_readback.hpp"
#include "frame.hpp"
#include "pipeline_cache.hpp"
#include "recording.hpp"
#include "render_worker.hpp"
#include "resource_cache.hpp"
#include "texture_replacement.hpp"
#include "../gx/gx.hpp"
#include "../gx/redraw.hpp"
#include "../gx/sload.hpp"
#include "../gx/gbuffer.hpp"
#include "encoding.hpp"
#include "../screen/screen.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>


namespace aurora::gfx {
using namespace detail;

namespace {
constexpr Module Log{"aurora::gfx"};

Resources g_resources;

// (nogxU) the frame's buffers' sizes now and the sizes the next frame wants (g_want: frame_buffers_end). (render1-vk71) ALL FOUR
// start small and grow by the same rule (the vertices and the indices up to their GPU regions, VertexBufferSize / IndexBufferSize:
// the GPU's layout is unchanged): a block of 80 MiB was taken for every frame where the most any frame of the walk used is 4.7 MiB
// (vertices 0.75, indices 0.14, uniforms 1.96, storage 1.81), and on Windows every byte of it is commit
constexpr uint64_t kFirstVertices = uint64_t{4} << 20, kFirstIndices = uint64_t{1} << 20, kFirstUniforms = uint64_t{8} << 20,
                   kFirstStorage = uint64_t{8} << 20;
struct FrameBufferSizes {
  uint64_t vertices = kFirstVertices, indices = kFirstIndices, uniforms = kFirstUniforms, storage = kFirstStorage;
  [[nodiscard]] uint64_t total() const noexcept { return vertices + indices + uniforms + storage; }
};
FrameBufferSizes g_gpuBytes, g_want;
// the `[frame-buffers]` lines' numbers: a window of 600 frames and the run (the recording thread's)
struct FrameBufferStats {
  uint64_t frames = 0, firstFrame = 0, peak[FrameBufferCount] = {}, drops[FrameBufferCount] = {}, dropFrames = 0;
  uint64_t runFrames = 0, runPeak[FrameBufferCount] = {}, runDrops[FrameBufferCount] = {}, runDropFrames = 0;
  uint64_t grown = 0, lastGrownFrame = 0;
  bool failureSaid = false;
} s_fb;
uint64_t first_frame_buffer_bytes(uint64_t constant) noexcept {
  // AURORA_TEST_FRAME_BUFFERS=<bytes> (a test): the uniforms and the storage start this small (at least 1 MiB), to prove the growth
  static const uint64_t test = [] {
    const char* v = std::getenv("AURORA_TEST_FRAME_BUFFERS");
    const uint64_t n = v != nullptr ? std::strtoull(v, nullptr, 10) : 0;
    return n == 0 ? 0 : std::max<uint64_t>(AURORA_ALIGN(n, 256), 1u << 20);
  }();
  return test != 0 ? std::min(test, constant) : constant;
}
uint32_t g_frameIndex = UINT32_MAX;

std::array<FramePacket, FrameSlotCount> g_framePackets;
uint64_t g_nextFrameId = 1;
std::atomic<uint64_t> g_doneFrameId{0};  // (render1-a3r9: frame_done_id, frame.hpp)
render_worker::FrameSlotPool g_frameSlots{FrameSlotCount};

// THE FRAME's HOST MEMORY: blocks kept for reuse (warm: no page faults a frame), handed out by size, given back by the packet's
// shared_ptr when the packet is let go (a true frame's at its end task, or the held frame's when the next one is held)
struct HostPool {
  std::mutex lock;
  std::vector<std::pair<std::unique_ptr<u8[]>, uint64_t>> free;
  uint64_t liveN = 0, liveBytes = 0;  // (render1-vk71: every block made and not deleted, the free ones included)
};
HostPool& host_pool() noexcept {
  static HostPool* const p = new HostPool;  // (never destroyed: packets let go by static destructors still find it)
  return *p;
}
std::shared_ptr<u8> take_host(uint64_t bytes) {
  auto& p = host_pool();
  std::unique_ptr<u8[]> block;
  uint64_t size = 0;
  {
    std::lock_guard lock{p.lock};
    for (size_t i = 0; i < p.free.size();) {
      if (p.free[i].second < bytes) {  // (render1-vk71: the sizes only grow: a smaller block is never taken again: let go)
        --p.liveN, p.liveBytes -= p.free[i].second;
        p.free.erase(p.free.begin() + static_cast<std::ptrdiff_t>(i));
        continue;
      }
      block = std::move(p.free[i].first), size = p.free[i].second;
      p.free.erase(p.free.begin() + static_cast<std::ptrdiff_t>(i));
      break;
    }
  }
  if (!block) {
    block.reset(new u8[bytes]), size = bytes;
    std::lock_guard lock{p.lock};
    ++p.liveN, p.liveBytes += bytes;
  }
  u8* const at = block.release();
  return std::shared_ptr<u8>(at, [size](u8* b) {
    auto& q = host_pool();
    std::lock_guard lock{q.lock};
    if (q.free.size() < FrameSlotCount + 2) {
      q.free.emplace_back(std::unique_ptr<u8[]>(b), size);
    } else {
      delete[] b;
      --q.liveN, q.liveBytes -= size;
    }
  });
}

struct RuntimeType {
  std::string label;
  bool live = false;
  uint32_t generation = 1;
};
constexpr uint32_t type_index(uint64_t id) { return static_cast<uint32_t>(id & 0xFFFFFFFFu); }
constexpr uint32_t type_generation(uint64_t id) { return static_cast<uint32_t>(id >> 32); }
constexpr uint64_t make_type_id(uint32_t index, uint32_t generation) { return static_cast<uint64_t>(generation) << 32 | index; }
struct TypeTable {
  std::vector<RuntimeType> slots;
  std::vector<uint32_t> free;
  uint64_t add(const char* label) {
    uint32_t idx;
    if (!free.empty()) {
      idx = free.back();
      free.pop_back();
    } else {
      idx = static_cast<uint32_t>(slots.size());
      slots.emplace_back();
    }
    auto& slot = slots[idx];
    slot.label = label != nullptr ? label : "";
    slot.live = true;
    return make_type_id(idx, slot.generation);
  }
  bool known(uint64_t id) const {
    const auto idx = type_index(id);
    return id != 0 && idx < slots.size() && slots[idx].live && slots[idx].generation == type_generation(id);
  }
  void remove(uint64_t id) {
    if (!known(id))
      return;
    auto& slot = slots[type_index(id)];
    slot = RuntimeType{.generation = slot.generation + 1};
    free.push_back(type_index(id));
  }
  void clear() { slots.clear(), free.clear(); }
};
TypeTable g_drawTypes, g_taskTypes;
std::mutex g_runtimeTypeMutex;

using PresentClock = std::chrono::steady_clock;
constexpr auto PresentFpsWindow = std::chrono::seconds{1};
std::mutex g_presentStatsMutex;
std::deque<PresentClock::time_point> g_presentTimes;
std::atomic_int64_t g_lastPresentNs = 0;
std::atomic_int64_t g_presentPeriodNs = 0;
constexpr auto MaxPacingSample = std::chrono::milliseconds{250};
constexpr uint32_t PacingEmaWeight = 8;

int64_t timestamp_ns(PresentClock::time_point time) {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count();
}
int64_t duration_ns(PresentClock::duration duration) { return std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count(); }
void update_ema(std::atomic_int64_t& value, int64_t sample) {
  if (sample <= 0 || sample > duration_ns(MaxPacingSample))
    return;
  int64_t current = value.load(std::memory_order_acquire);
  while (true) {
    const int64_t next = current == 0 ? sample : current + (sample - current) / static_cast<int64_t>(PacingEmaWeight);
    if (value.compare_exchange_weak(current, next, std::memory_order_acq_rel, std::memory_order_acquire))
      return;
  }
}
void prune_present_times(PresentClock::time_point now) {
  while (!g_presentTimes.empty() && g_presentTimes.front() + PresentFpsWindow < now)
    g_presentTimes.pop_front();
}
} // namespace

namespace detail {
Resources& resources() noexcept { return g_resources; }
bool draw_type_known(DrawTypeId id) {
  std::lock_guard lock{g_runtimeTypeMutex};
  return g_drawTypes.known(id);
}
bool encoder_task_known(EncoderTaskId id) {
  std::lock_guard lock{g_runtimeTypeMutex};
  return g_taskTypes.known(id);
}
} // namespace detail

gpu::TextureFormat color_format() noexcept { return screen::scene_format(); }
gpu::TextureFormat depth_format() noexcept { return screen::g_graphicsConfig.depthFormat; }
uint32_t sample_count() noexcept { return screen::g_graphicsConfig.msaaSamples; }

RenderTargetLayout scene_render_target_layout() noexcept {
  return scene_render_target_layout_at(screen::g_graphicsConfig.msaaSamples);
}

RenderTargetLayout scene_render_target_layout_at(uint32_t samples) noexcept {
  const bool now = samples == screen::g_graphicsConfig.msaaSamples;
  return scene_render_target_layout_at(
      samples, now ? screen::g_graphicsConfig.motion && !screen::g_graphicsConfig.gbuffer : screen::scene_motion_at(samples));
}

// (the attachments' sizes are not in the layout's key: the frame buffer's now stand for the ones a change of MSAA makes)
// `motion`: with the motion blur's motion attachment (AURORA_MBLUR=1, gx/mblur.hpp), the layout's last: the layout without it
// is the same but for that one, and the GX shaders write the motion at that place either way (gx/shader.cpp build_shader)
RenderTargetLayout scene_render_target_layout_at(uint32_t samples, bool motion) noexcept {
  const bool now = samples == screen::g_graphicsConfig.msaaSamples;
  RenderTargetLayout layout{
      .colorAttachmentCount = 1,
      .colorAttachments = {{{
          .semantic = ColorAttachmentSemantic::SceneColor,
          .format = screen::g_frameBuffer.format,
          .width = screen::g_frameBuffer.size.width,
          .height = screen::g_frameBuffer.size.height,
      }}},
      .depthStencilFormat = screen::g_graphicsConfig.depthFormat,
      .sampleCount = samples,
  };
  if (now ? screen::g_graphicsConfig.gbuffer : screen::scene_gbuffer_at(samples)) {  // AURORA_GBUF=1 (gx/gbuffer.hpp)
    layout.colorAttachments[layout.colorAttachmentCount++] = {
        .semantic = ColorAttachmentSemantic::ObjectId,
        .format = screen::IdBufferFormat,
        .width = screen::g_frameBuffer.size.width,
        .height = screen::g_frameBuffer.size.height,
    };
    layout.colorAttachments[layout.colorAttachmentCount++] = {
        .semantic = ColorAttachmentSemantic::Motion,
        .format = screen::MotionBufferFormat,
        .width = screen::g_frameBuffer.size.width,
        .height = screen::g_frameBuffer.size.height,
    };
    motion = false;  // (the G-buffer's own)
  }
  if (now ? screen::g_graphicsConfig.normalBuffer : screen::scene_normals_at(samples)) {
    layout.colorAttachments[layout.colorAttachmentCount++] = {
        .semantic = ColorAttachmentSemantic::Normal,
        .format = screen::NormalBufferFormat,
        .width = screen::g_frameBuffer.size.width,
        .height = screen::g_frameBuffer.size.height,
    };
  }
  // (the alpha marks' stencil beside the depth, with the motion attachment: webgpu scene_depth_format)
  layout.depthStencilFormat = screen::scene_depth_format(motion);
  if (motion) {
    layout.colorAttachments[layout.colorAttachmentCount++] = {
        .semantic = ColorAttachmentSemantic::Motion,
        .format = screen::MotionOnlyFormat,
        .width = screen::g_frameBuffer.size.width,
        .height = screen::g_frameBuffer.size.height,
    };
  }
  finalize_render_target_layout(layout);
  return layout;
}

bool uses_reversed_z() noexcept { return gx::UseReversedZ; }

DrawTypeId register_draw_type(const DrawTypeDescriptor& desc) {
  std::lock_guard lock{g_runtimeTypeMutex};
  const DrawTypeId id = g_drawTypes.add(desc.label);
  vk::tell_draw_type(id, desc.label != nullptr ? desc.label : "");  // (the pass census names its custom draws)
  return id;
}
void unregister_draw_type(DrawTypeId type) noexcept {
  std::lock_guard lock{g_runtimeTypeMutex};
  g_drawTypes.remove(type);
}
EncoderTaskId register_encoder_task_type(const EncoderTaskDescriptor& desc) {
  std::lock_guard lock{g_runtimeTypeMutex};
  return g_taskTypes.add(desc.label);
}
void unregister_encoder_task_type(EncoderTaskId type) noexcept {
  std::lock_guard lock{g_runtimeTypeMutex};
  g_taskTypes.remove(type);
}

void initialize() {
  g_frameIndex = 0;
  g_lastPresentNs.store(0, std::memory_order_release);
  g_presentPeriodNs.store(0, std::memory_order_release);
  {
    std::lock_guard lock{g_presentStatsMutex};
    g_presentTimes.clear();
  }
  render_worker::initialize();
  // (nogxU) the uniforms' and the storage's first sizes (AURORA_TEST_FRAME_BUFFERS: smaller, a test)
  g_gpuBytes = g_want = {std::min(kFirstVertices, VertexBufferSize), std::min(kFirstIndices, IndexBufferSize),
                         first_frame_buffer_bytes(kFirstUniforms), first_frame_buffer_bytes(kFirstStorage)};
}

void shutdown() {
  render_worker::synchronize();
  render_worker::shutdown();
  g_lastPresentNs.store(0, std::memory_order_release);
  g_presentPeriodNs.store(0, std::memory_order_release);
  {
    std::lock_guard lock{g_presentStatsMutex};
    g_presentTimes.clear();
  }
  texture_replacement::shutdown();
  // (render1-vk133) THE STOP's counts of no-late-reads.md, always (not only under AURORA_PART_STATS): the decode's copies, the kits'
  // given texels and binds, and THE GATE (gx::texture::shutdown, where it stood first, is never called)
  fzr::geom::stop_line();
  fzr::kit::line(0);
  gx::recomp::gate_line();
  shutdown_resource_cache();
  {
    std::lock_guard lock{g_runtimeTypeMutex};
    g_drawTypes.clear();
    g_taskTypes.clear();
  }
  for (auto& packet : g_framePackets)
    packet = {};
  shutdown_recording();
  g_frameIndex = UINT32_MAX;
  g_frameSlots.reset();
}

// (nogxU) NO SILENT DROP (frame.hpp): at each frame's end its use of each buffer and what had no room. A frame with a drop is
// said at once the first time (`[frame-buffers] FAILURE`), then in its window's line; every 600 frames and at the run's end a line
// of the peaks against the sizes, the drops and the growths. The uniforms and the storage: the next frame wants double the room
// when this one used more than half of it or had none left (up to 1 GiB)
static void frame_buffers_say(const char* what, uint64_t frames, const uint64_t (&peak)[FrameBufferCount],
                       const uint64_t (&drops)[FrameBufferCount], uint64_t dropFrames) {
  uint64_t all = 0;
  for (const auto d : drops)
    all += d;
  std::fprintf(stderr,
               "[frame-buffers] %s: %llu frames, the most a frame used: vertices %.2f of %.2f MiB, indices %.2f of %.2f, uniforms "
               "%.2f of %.2f, storage %.2f of %.2f; left out %llu (vertices %llu, indices %llu, uniforms %llu, storage %llu, other "
               "%llu) in %llu frames; grown %llu (the last at frame %llu): %s\n",
               what, (unsigned long long)frames, peak[0] / 1048576.0, g_gpuBytes.vertices / 1048576.0, peak[1] / 1048576.0,
               g_gpuBytes.indices / 1048576.0, peak[2] / 1048576.0, g_gpuBytes.uniforms / 1048576.0, peak[3] / 1048576.0,
               g_gpuBytes.storage / 1048576.0, (unsigned long long)all, (unsigned long long)drops[0], (unsigned long long)drops[1],
               (unsigned long long)drops[2], (unsigned long long)drops[3], (unsigned long long)drops[4], (unsigned long long)dropFrames,
               (unsigned long long)s_fb.grown, (unsigned long long)s_fb.lastGrownFrame, all == 0 ? "PASS 0" : "FAILURE: draws left out");
}
namespace detail {
HostBlocks host_blocks() noexcept {
  auto& p = host_pool();
  std::lock_guard lock{p.lock};
  HostBlocks h{p.liveN, p.liveBytes, p.free.size(), 0};
  for (const auto& f : p.free)
    h.freeBytes += f.second;
  return h;
}
void frame_buffers_end(const FramePacket& frame, const uint64_t (&dropsBy)[FrameBufferCount]) noexcept {
  auto& st = s_fb;
  if (st.frames == 0)
    st.firstFrame = frame.frameId;
  ++st.frames;
  const uint64_t used[FrameBufferCount] = {frame.verts.size(), frame.indices.size(), frame.uniforms.size(), frame.storage.size(), 0};
  uint64_t dropped = 0;
  for (size_t k = 0; k < FrameBufferCount; ++k) {
    st.peak[k] = std::max(st.peak[k], used[k]);
    st.drops[k] += dropsBy[k];
    dropped += dropsBy[k];
  }
  if (dropped != 0) {
    ++st.dropFrames;
    if (!st.failureSaid) {
      st.failureSaid = true;
      std::fprintf(stderr,
                   "[frame-buffers] FAILURE: frame %llu left out %llu draws or blocks with no room (vertices %llu, indices %llu, "
                   "uniforms %llu, storage %llu, other %llu); the uniforms and the storage grow from the next frame\n",
                   (unsigned long long)frame.frameId, (unsigned long long)dropped, (unsigned long long)dropsBy[0],
                   (unsigned long long)dropsBy[1], (unsigned long long)dropsBy[2], (unsigned long long)dropsBy[3],
                   (unsigned long long)dropsBy[4]);
    }
  }
  // the next frame's room: double while this frame used more than half, or had none left
  constexpr uint64_t most = uint64_t{1} << 30;  // (1 GiB: the Vulkan backend's storage buffers grow to the frame's, vk.cpp put)
  const auto want = [&](uint64_t now, uint64_t usedNow, bool full, uint64_t top = most) {
    uint64_t w = now;
    while (w < top && (usedNow * 2 > w || (full && w == now)))
      w = std::min(w * 2, top);
    return w;
  };
  g_want.vertices = std::max(g_want.vertices, want(g_gpuBytes.vertices, used[0], dropsBy[0] != 0, VertexBufferSize));
  g_want.indices = std::max(g_want.indices, want(g_gpuBytes.indices, used[1], dropsBy[1] != 0, IndexBufferSize));
  g_want.uniforms = std::max(g_want.uniforms, want(g_gpuBytes.uniforms, used[2], dropsBy[2] != 0));
  g_want.storage = std::max(g_want.storage, want(g_gpuBytes.storage, used[3], dropsBy[3] != 0));
  if (st.frames >= 600) {
    char what[64];
    std::snprintf(what, sizeof what, "frames %llu-%llu", (unsigned long long)st.firstFrame, (unsigned long long)frame.frameId);
    frame_buffers_say(what, st.frames, st.peak, st.drops, st.dropFrames);
    st.runFrames += st.frames, st.runDropFrames += st.dropFrames;
    for (size_t k = 0; k < FrameBufferCount; ++k)
      st.runPeak[k] = std::max(st.runPeak[k], st.peak[k]), st.runDrops[k] += st.drops[k], st.peak[k] = 0, st.drops[k] = 0;
    st.frames = 0, st.dropFrames = 0;
  }
}
void frame_buffers_run_end() noexcept {
  auto& st = s_fb;
  st.runFrames += st.frames, st.runDropFrames += st.dropFrames;
  for (size_t k = 0; k < FrameBufferCount; ++k)
    st.runPeak[k] = std::max(st.runPeak[k], st.peak[k]), st.runDrops[k] += st.drops[k], st.peak[k] = 0, st.drops[k] = 0;
  st.frames = 0, st.dropFrames = 0;
  if (st.runFrames != 0)
    frame_buffers_say("the run", st.runFrames, st.runPeak, st.runDrops, st.runDropFrames);
}
} // namespace detail

// (nogxU) THE FRAME'S BUFFERS GROWN: at a frame's start, when the frame before asked for more (frame_buffers_end), the frame's host
// memory is taken at the new sizes (the Vulkan backend's buffers follow the frame's data, vk.cpp write_frame_data)
static void frame_buffers_grow() {
  if (g_want.vertices <= g_gpuBytes.vertices && g_want.indices <= g_gpuBytes.indices && g_want.uniforms <= g_gpuBytes.uniforms &&
      g_want.storage <= g_gpuBytes.storage) [[likely]]
    return;
  const FrameBufferSizes before = g_gpuBytes,
                         after{std::max(g_want.vertices, before.vertices), std::max(g_want.indices, before.indices),
                               std::max(g_want.uniforms, before.uniforms), std::max(g_want.storage, before.storage)};
  g_gpuBytes = after;
  ++s_fb.grown, s_fb.lastGrownFrame = g_nextFrameId;
  std::fprintf(stderr,
               "[frame-buffers] grown at frame %llu (growth %llu of the run): vertices %.2f -> %.2f MiB, indices %.2f -> %.2f MiB, "
               "uniforms %.2f -> %.2f MiB, storage %.2f -> %.2f MiB (the frame before used more than half or had no room; a race's "
               "count must be 0)\n",
               (unsigned long long)g_nextFrameId, (unsigned long long)s_fb.grown, before.vertices / 1048576.0, after.vertices / 1048576.0,
               before.indices / 1048576.0, after.indices / 1048576.0, before.uniforms / 1048576.0,
               after.uniforms / 1048576.0, before.storage / 1048576.0, after.storage / 1048576.0);
}

bool begin_frame() {
  const auto waited = PresentClock::now();
  frame_buffers_grow();  // (nogxU: only when the frame before asked for more)
  const auto slotFrom = stall::Clock::now();
  const size_t frameSlot = g_frameSlots.acquire();  // (given back by the frame's end task on the render worker)
  stall::g_slotWait = stall::Clock::now() - slotFrom, stall::g_stagingWait = {};  // (fault 6's stall line)
  if (stagelog::on())
    stagelog::note("begin_slot_wait", waited);

  auto& frame = g_framePackets[frameSlot];
  frame = {};
  frame.frameId = g_nextFrameId++;
  frame.frameIndex = g_frameIndex;
  const uint64_t need = g_gpuBytes.total();
  frame.host = take_host(need);
  uint64_t at = 0;
  const auto place = [&](ByteBuffer& buf, uint64_t size) {
    buf = ByteBuffer{frame.host.get() + at, static_cast<size_t>(size)};
    at += size;
  };
  place(frame.verts, g_gpuBytes.vertices);
  place(frame.uniforms, g_gpuBytes.uniforms);
  place(frame.indices, g_gpuBytes.indices);
  place(frame.storage, g_gpuBytes.storage);

  begin_recording(frame, frameSlot);
  render_worker::enqueue_begin_frame(frame.frameId, [] {});
  return true;
}

namespace {
// AURORA_REDRAW: the frame last ended, kept for the pictures between (the render worker's), and its uniforms patched for one
FramePacket g_held;
std::vector<uint8_t> g_patched;
EndFrameCallback g_heldCallback;
uint64_t g_heldTargets = 0;  // screen::targets_made() when it was held: drawn again only on those targets
std::vector<bool> g_heldOffscreen;

void note_held_passes(const FramePacket& g_held) {
  // A pass into another size than the picture's, or ending in a copy smaller than half of it: an offscreen pass
  uint32_t width = 0, height = 0;
  for (const auto& pass : g_held.renderPasses) {
    if (pass.colorAttachmentCount != 0) {
      width = std::max(width, pass.colorAttachments[SceneColorAttachmentIndex].size.width);
      height = std::max(height, pass.colorAttachments[SceneColorAttachmentIndex].size.height);
    }
  }
  g_heldOffscreen.clear();
  for (const auto& pass : g_held.renderPasses) {
    bool off = false;
    if (pass.colorAttachmentCount != 0) {
      const auto& size = pass.colorAttachments[SceneColorAttachmentIndex].size;
      off = size.width != width || size.height != height;
    }
    // (render1-vk111: no pass is marked with a layer's picture divisor any more: nothing called mark_pass_layer_scale)
    if (pass.resolveTarget && pass.resolveRect.width * pass.resolveRect.height * 2 < static_cast<int64_t>(width) * height) {
      off = true;
    }
    g_heldOffscreen.push_back(off);
  }
}
} // namespace

bool redraw_pass_offscreen(uint32_t pass) noexcept { return pass < g_heldOffscreen.size() && g_heldOffscreen[pass]; }

uint64_t retained_bytes(bool indices) noexcept {
  // (16 MiB of vertices, 4 MiB of indices. render1-a3r9, measured over 21 demo race cuts on Windows, cold and warm: with the lists
  // the packet route draws from geom's own copy no longer converted again (lists.cpp, models::takes_list_unread) and retired places
  // given back by the worker's count (fzr.cpp, ~2 frames, was 16), the vertices peak at 9.3 MB cold / 7.7 MB warm (was 17-20.5 MB
  // with the memo's second copies: "no room" at cuts), the indices at 1.1 MB: the region is that peak + 50%, rounded up).
  // (render1-vk171) THE FIRST SIZE ONLY: the regions grow when full (fzr.cpp take_grown, vk/gx_buffers.cpp reserve); that peak was
  // two races', and every race alive holds its meshes here (the shown, every view's, every coming one)
  return indices ? 4194304u : 16777216u;
}
void retained_write(bool indices, uint32_t at, const uint8_t* data, size_t bytes) {
  vk::gxbuf::write_retained(indices, at, data, bytes);  // (the Vulkan backend's shared buffers, written in place)
}
uint64_t frame_recording_id() noexcept { return g_nextFrameId - 1; }
uint64_t frame_done_id() noexcept { return g_doneFrameId.load(std::memory_order_acquire); }
void redraw_write_vertices(uint32_t at, const uint8_t* data, size_t bytes) {
  // (the held frame's own vertices: a picture between's walk writes them to the GPU as a true frame's)
  if (size_t{at} + bytes <= g_held.verts.size())
    std::memcpy(g_held.verts.data() + at, data, bytes);
}

namespace {
std::atomic<uint64_t> g_framesEnded{0}, g_frameHeld{0};
} // namespace
uint64_t frames_ended() noexcept { return g_framesEnded.load(std::memory_order_acquire); }
uint64_t frame_held() noexcept { return g_frameHeld.load(std::memory_order_acquire); }

bool redraw_held(const std::function<void(uint8_t* uniforms, size_t bytes)>& patch) {
  if (!g_heldCallback || g_held.ops.empty())
    return false;
  // (its passes' pipelines and attachments are of the targets it was made on: after a change of MSAA none until the next frame)
  if (g_heldTargets != screen::targets_made())
    return false;
  // AURORA_PRESENT_OVERLAP: the next frame may already have set the present source: this picture presents its own and leaves that
  struct Between {
    screen::TextureWithSampler saved;
    Between() {
      g_drawingBetween = true;
      if (g_overlap)
        saved = screen::present_override();
    }
    ~Between() {
      g_drawingBetween = false;
      if (g_overlap)
        screen::restore_present_override(saved);
    }
  } between;
  {
    stagelog::Scope t{"rd_patch"};
    g_patched.assign(g_held.uniforms.data(), g_held.uniforms.data() + g_held.uniforms.size());
    patch(g_patched.data(), g_patched.size());
  }
  {
    stagelog::Scope t{"rd_walk"};
    vk::frame_end(g_held, g_patched.data());
  }
  stagelog::Scope t{"rd_tail"};
  g_heldCallback({});
  return true;
}

// The veil (frame.hpp veil): decided on the render worker at each true frame's end; the pictures between take the last true frame's.
// (render1-vk17) Every pipeline is made before play (the Vulkan backend's, vk/pipelines.hpp): a true frame is whole on the GX side;
// fzr's say (set_veil_ready) decides
namespace {
std::atomic<int> g_veil{0};             // 0 shown, 1 held, 2 held until a whole true frame
std::atomic<bool> g_veilShown{false};   // the present's word (render worker)
uint64_t g_veilHeldFrames = 0;  // since the ask to show (render worker)
std::atomic<double> g_veilAskedMs{0};
std::atomic<uint64_t> g_veilAskHanded{0};  // the frames handed over when the host asked to show: only a later one is shown
uint64_t g_veilCurHanded = 0;  // (the stream thread: the frame it decodes now)
std::atomic<int (*)(int)> g_veilReady{nullptr};  // (nogx6v: fzr's say, frame.hpp set_veil_ready)
std::atomic<bool> g_veilForReady{false};          // the last true frame under the veil was whole but for fzr's say
double g_veilReadyFrom = -1;                       // (render worker) ms since the process started of the first such frame
uint64_t g_veilReadyHeld = 0;                      // (render worker) true frames held for it
} // namespace

void set_veil_ready(int (*ready)(int phase)) noexcept { g_veilReady.store(ready, std::memory_order_release); }

void veil_frame_handed(uint64_t handed) noexcept { g_veilCurHanded = handed; }

int veil(int ask, uint64_t handed) noexcept {
  if (ask == 1) {
    if (g_veil.exchange(1) != 1)
      std::fprintf(stderr, "[veil] the picture held black from now, %.0f ms after the process started\n", ms_since_process_start());
    g_veilShown.store(true);
  } else if (ask == 0) {
    int held = 1;
    g_veilAskHanded.store(handed);
    if (g_veil.compare_exchange_strong(held, 2)) {
      g_veilAskedMs.store(ms_since_process_start());
      std::fprintf(stderr, "[veil] shown from the first frame with every draw handed over after frame %llu, asked %.0f ms after the process started\n",
                   static_cast<unsigned long long>(handed), g_veilAskedMs.load());
    }
  } else if (ask == -1) {
    if (const int was = g_veil.exchange(0); was != 0) {
      std::fprintf(stderr, "[veil] shown now, whole or not (the host's cap), %.0f ms after the process started, %.0f ms after the ask to show%s\n",
                   ms_since_process_start(), was == 2 ? ms_since_process_start() - g_veilAskedMs.load() : 0.0,
                   g_veilForReady.load() ? " (it was held for fzr's pipelines)" : "");
      if (auto* const ready = g_veilReady.load(std::memory_order_acquire); ready != nullptr)
        (void)ready(1);
    }
  }
  const int state = g_veil.load();
  return state == 2 && g_veilForReady.load(std::memory_order_relaxed) ? 3 : state;  // (3: held for fzr's pipelines, frame.hpp)
}

bool veiled_now() noexcept { return g_veilShown.load(std::memory_order_relaxed); }

// (the render worker, a true frame's end: its draws counted since the last one's)
// (a frame handed over before the ask to show, Aurora still behind at a start, stays held: the boot's black ones would show)
static void veil_true_frame(uint64_t ended, uint64_t handed) {
  auto* const ready = g_veilReady.load(std::memory_order_acquire);
  if (g_veil.load() == 2 && handed > g_veilAskHanded.load()) {
    constexpr bool gxWhole = true;
    const bool readyNow = !gxWhole || ready == nullptr || ready(0) != 0;  // (asked only of a frame the GX path's count calls whole)
    if (gxWhole && !readyNow) {
      if (g_veilReadyFrom < 0)
        g_veilReadyFrom = ms_since_process_start();
      ++g_veilReadyHeld, ++g_veilHeldFrames;
      g_veilForReady.store(true, std::memory_order_relaxed);
    } else if (gxWhole) {
      int waiting = 2;
      if (g_veil.compare_exchange_strong(waiting, 0)) {
        g_veilForReady.store(false, std::memory_order_relaxed);
        if (ready != nullptr)
          (void)ready(1);
        std::fprintf(stderr, "[veil] shown from true frame %llu (handed %llu), %.0f ms after the process started, "
                     "%.0f ms after the ask to show; %llu true frames held since the ask; held for fzr's pipelines %.0f ms (%llu true frames)\n",
                     static_cast<unsigned long long>(ended), static_cast<unsigned long long>(handed), ms_since_process_start(),
                     ms_since_process_start() - g_veilAskedMs.load(), static_cast<unsigned long long>(g_veilHeldFrames),
                     g_veilReadyFrom < 0 ? 0.0 : ms_since_process_start() - g_veilReadyFrom, static_cast<unsigned long long>(g_veilReadyHeld));
      }
    }
  }
  g_veilShown.store(g_veil.load() != 0, std::memory_order_relaxed);
}

void end_frame(EndFrameCallback callback) {
  fzr::kit::rebind();  // (render1-vk86: the kits' textures bound again record their uploads into this frame)
  const auto recorded = end_recording();
  auto& frame = *recorded.packet;
  const size_t frameSlot = recorded.frameSlot;
  const uint64_t frameId = frame.frameId;
  ++g_frameIndex;

  // (render1-vk77, E3) the frame's own word: it draws pictures between (redraw.hpp g_live, decided at its first piece)
  const bool live = gx::redraw::g_live;
  gx::redraw::Notes notes;
  if (live || gx::gbuffer::on())
    notes = gx::redraw::take_notes();
  auto fzrMeshes = fzr::mesh_take_writes();  // (nogxE2: the meshes' writes gathered this frame: written by the worker first)
  gx::sload::frame_end(frameId);  // (render1-vk22: the scene load's marks for this frame's pictures; render1-vk165: the cover check's)
  auto fzrKits = fzr::kit::take();  // (render1-vk85, fzr kit.hpp: the baked models' kits made and freed this frame, in stream order)
  const uint64_t ended = g_framesEnded.fetch_add(1, std::memory_order_acq_rel) + 1;
  render_worker::enqueue_end_frame(frameId, [frameId, frameSlot, ended, live, veilHanded = g_veilCurHanded, callback = std::move(callback), notes = std::move(notes), fzrMeshes = std::move(fzrMeshes), fzrKits = std::move(fzrKits)]() mutable {
    fzr::mesh_upload(std::move(fzrMeshes));  // (nogxE2: before anything of this frame reads them)
    fzr::core_true_frame();  // (render1-vk118: the corrections back to a true frame's, after the held frame's last picture between)
    auto& packet = g_framePackets[frameSlot];
    // The motion (gx/gbuffer.hpp, the motion blur's): the true picture's motion against the held frame (still the one before),
    // written into its uniforms before the walk, and so into the held frame too: at high refresh the true picture is drawn again from
    // it (the pictures between write their own motion over it, gx/redraw.cpp draw_picture)
    if (gx::gbuffer::kept())
      gx::redraw::motion_true_frame(notes, packet.uniforms.data(), packet.uniforms.size());
    detail::test_packet_sums(packet, ended);  // (AURORA_TEST_PACKET_SUMS, a test)
    if (live)
      gx::redraw::keep_vertices(notes, packet.verts.data(), packet.verts.size());
    fzr::models::expand(packet, std::move(fzrKits));  // (render1-vk85, fzr models.hpp: the kits applied, the markers read)
    vk::frame_end(packet);
    fzr::models::done();  // (the frame's freed kits, after its walk)
    const auto stats = packet.stats;
    auto afterSubmitCallbacks = std::move(packet.afterSubmitCallbacks);
    if (live) {
      g_held = std::move(packet);  // (its host memory goes with it: the held frame's own, until the next frame is held)
      g_frameHeld.store(ended, std::memory_order_release);
      g_heldCallback = callback;
      g_heldTargets = screen::targets_made();
      gx::redraw::hold(std::move(notes));
      note_held_passes(g_held);
    } else {
      // (render1-vk77, E3) no pictures between of this frame: no held frame (a picture between asked of the one before would show
      // an older picture after this one: none is drawn), its host block let go with the packet
      g_held = {}, g_heldCallback = {};
      if (gx::gbuffer::on())
        gx::redraw::hold(std::move(notes));  // (only the next frame's motion reads them)
    }
    packet = {};
    g_resources.stats.drawCallCount = stats.drawCallCount;
    g_resources.stats.mergedDrawCallCount = stats.mergedDrawCallCount;
    g_resources.stats.lastVertSize = stats.lastVertSize;
    g_resources.stats.lastUniformSize = stats.lastUniformSize;
    g_resources.stats.lastIndexSize = stats.lastIndexSize;
    g_resources.stats.lastStorageSize = stats.lastStorageSize;
    veil_true_frame(ended, veilHanded);
    if (callback) {
      stagelog::Scope callbackTime{"ef_callback"};
      callback(std::move(afterSubmitCallbacks));
    }
    g_doneFrameId.store(frameId, std::memory_order_release);  // (render1-a3r9: submitted, and the held frame is this one now)
    g_frameSlots.release(frameSlot);
    expire_cached_bind_groups();
  });
}

uint32_t current_frame() noexcept { return g_frameIndex; }

namespace {
// AURORA_REDRAW_IDLE=1 (the native program, high refresh off at its start): the redraw readied, no pictures between asked yet
std::atomic<bool> g_picturesBetween{[] {
  const char* v = std::getenv("AURORA_REDRAW_IDLE");
  return v == nullptr || v[0] != '1';
}()};
}
void set_pictures_between(bool asked) noexcept { g_picturesBetween.store(asked, std::memory_order_relaxed); }
bool pictures_between_asked() noexcept { return g_picturesBetween.load(std::memory_order_relaxed); }

void gpu_synchronize() { render_worker::synchronize(); }

void synchronize() { render_worker::synchronize(); }

void after_present() noexcept {
  const auto now = PresentClock::now();
  const int64_t nowNs = timestamp_ns(now);
  const int64_t previousPresentNs = g_lastPresentNs.exchange(nowNs, std::memory_order_acq_rel);
  if (previousPresentNs != 0) {
    update_ema(g_presentPeriodNs, nowNs - previousPresentNs);
  }
  std::lock_guard lock{g_presentStatsMutex};
  g_presentTimes.push_back(now);
  prune_present_times(now);
}

namespace {
std::atomic<std::uint64_t> g_presentedTrue{0}, g_presentedBetween{0};
} // namespace
void note_presented(bool between) noexcept { (between ? g_presentedBetween : g_presentedTrue).fetch_add(1, std::memory_order_relaxed); }
std::uint64_t presented(bool between) noexcept {
  return (between ? g_presentedBetween : g_presentedTrue).load(std::memory_order_relaxed);
}

float calculate_fps() noexcept {
  const auto now = PresentClock::now();
  std::lock_guard lock{g_presentStatsMutex};
  prune_present_times(now);
  if (g_presentTimes.size() < 2) {
    return 0.f;
  }

  const auto elapsed = std::chrono::duration<float>(g_presentTimes.back() - g_presentTimes.front()).count();
  if (elapsed <= 0.f) {
    return 0.f;
  }
  return static_cast<float>(g_presentTimes.size() - 1) / elapsed;
}
} // namespace aurora::gfx

const AuroraStats* aurora_get_stats() { return &aurora::gfx::detail::resources().stats; }
float aurora_get_fps() { return aurora::gfx::calculate_fps(); }

void aurora_request_framebuffer_readback() { aurora::gfx::efb_readback::request(); }
void aurora_request_true_framebuffer_readback() { aurora::gfx::efb_readback::request(true); }
bool aurora_framebuffer_readback_halves(const uint16_t** rgba16f) { return aurora::gfx::efb_readback::halves(rgba16f); }

bool aurora_take_framebuffer_readback(const uint8_t** rgba, uint32_t* width, uint32_t* height) {
  return aurora::gfx::efb_readback::take(rgba, width, height);
}

