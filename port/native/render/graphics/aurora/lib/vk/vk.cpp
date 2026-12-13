// THE RENDERER's VULKAN BACKEND, first piece (vk.hpp says what it is and its words).
#include "vk.hpp"

#include "../fzr/batch.hpp"
#include "../fzr/geom.hpp"  // (render1-vk61: the baked vertices' layouts)
#include "../fzr/models.hpp"  // (render1-vk86: the baked models' markers)
#include "../fzr/form_key.hpp"  // (gpu-1 piece 4: the z word's motion class)
#include "../fzr/stagecpu.hpp"  // (amd-5: the time stamp counter, the batch phase's parts)
#include "../gfx/clear.hpp"
#include "../gfx/encoding.hpp"
#include "../gfx/frame.hpp"
#include "../gfx/frame_packet.hpp"
#include "../gfx/png_io.hpp"
#include "../gfx/tex_copy_conv.hpp"
#include "../gx/copy_vk.hpp"
#include "../gx/mblur.hpp"
#include "../screen/screen.hpp"

#include "device.hpp"
#include "frame.hpp"
#include "frame_tail.hpp"
#include "gpu_passes.hpp"
#include "hidden.hpp"
#include "lifecheck.hpp"  // (amd-6: AURORA_VK_TRY lifecheck)
#include "lost.hpp"  // (lost-1: a failed call, a lost device)
#include "gx_buffers.hpp"
#include "pipelines.hpp"
#include "sets.hpp"
#include "table.hpp"  // (render1-vk93: the texture table)
#include "textures.hpp"
#include "upload.hpp"
#include "../window.hpp"

#include <algorithm>
#include <tuple>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace aurora::screen {
void* host_window() noexcept;  // dawn/BackendBinding.cpp: the host's own window (aurora_present's)
}
namespace aurora::vk {
namespace {
// (lost-1) a failed call: said, kept for the host, the renderer stopped for the run (lost.hpp); never exit
#define VKCHECK(x)                                          \
  do {                                                      \
    const VkResult r_ = (x);                                \
    if (r_ != VK_SUCCESS)                                   \
      lost::failed(#x, r_, __FILE__, __LINE__);             \
  } while (0)

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ---- the device and what every replay shares ----
struct Shared {
  bool tried = false, ok = false;
  Dev d;
  Commands cmds;
  Img white{}, whiteArray{};
  VkSampler sampler = VK_NULL_HANDLE;
  Buf standInBuffer{};
  Buf storage{}, records{};  // (the frame's storage and uniform bytes as the route draws read them, written through upload.hpp; grown)
  VkDeviceSize storageCap = 0, recordsCap = 0;
  uint64_t replays = 0;
  FramePicture picture;
} g;

// (render1-vk96) THE ITEMS' INDIRECT DRAWS: an item of sub-draws (fzr BatchSub: one indexed indirect command each, as they are) is
// ONE vkCmdDrawIndexedIndirect over its commands, copied into the walk's region of one mapped buffer. Each walk recorded whole takes
// the next of kRegions regions (written again kRegions walks later: past the frames in flight and the pictures between that run a
// true frame's commands again). A walk past its region's room draws no more items of sub-draws (counted: "no indirect room")
namespace ind {
constexpr uint32_t kRegions = 8, kCommands = 16384;
Buf g_buf{};
uint32_t g_region = kRegions - 1, g_at = 0;
uint64_t g_full = 0, g_commands = 0, g_draws = 0;
uint32_t g_walkDraws = 0, g_walkMost = 0, g_walkFull = 0;  // (lost-1: this walk's indirect draws, the most commands in one, no room)
void walk_start() noexcept { g_region = (g_region + 1) % kRegions, g_at = 0, g_walkDraws = g_walkMost = g_walkFull = 0; }
// the commands' place in the buffer (they are copied there); UINT64_MAX: no room
VkDeviceSize put(const fzr::BatchSub* s, uint32_t n, bool tinyOne) noexcept {
  if (g_buf.b == VK_NULL_HANDLE) {
    g_buf = mapped_buffer(g.d, VkDeviceSize{kRegions} * kCommands * sizeof(fzr::BatchSub), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
    if (g_buf.p == nullptr)
      return UINT64_MAX;
  }
  if (n > kCommands - g_at)
    return ++g_full, ++g_walkFull, UINT64_MAX;
  const VkDeviceSize at = (VkDeviceSize{g_region} * kCommands + g_at) * sizeof(fzr::BatchSub);
  auto* d = reinterpret_cast<fzr::BatchSub*>(static_cast<uint8_t*>(g_buf.p) + at);
  std::memcpy(d, s, size_t{n} * sizeof(fzr::BatchSub));
  if (tinyOne)  // (AURORA_VK_TINY=2: each draw one instance of its first triangle)
    for (uint32_t i = 0; i < n; ++i)
      d[i].count = std::min<uint32_t>(d[i].count, 3), d[i].instances = std::min<uint32_t>(d[i].instances, 1);
  g_at += n, g_commands += n, ++g_draws;
  ++g_walkDraws, g_walkMost = std::max(g_walkMost, n);
  return at;
}
}  // namespace ind

// (render1-vk13) A FRAME IN FLIGHT's slot (frame.hpp kInFlight): waited only when it comes round again
struct Slot {
  Commands cmds;
  bool used = false;
  std::vector<std::function<void()>> retire;  // (let go once this slot's frame is done)
  VkQueryPool times = VK_NULL_HANDLE;  // (the frame's GPU start and end)
  gpu_passes::Stamps* stamps = nullptr;  // (render1-vk24: AURORA_GPU_PASSES=1, the time by pass; else none)
  uint64_t frameId = 0;
  uint32_t kind = 0;  // (render1-vk53: the frame it holds: 0 true, 1 a picture between on the recorded commands, 2 one walked whole)
};
Slot g_slots[kInFlight];
uint32_t g_slotAt = 0;
std::mutex g_retireLock;
std::vector<std::function<void()>> g_retireNext;   // (told since the last TRUE frame's submit: go with the next one, render1-vk53)
std::vector<std::function<void()>> g_retireFrame;  // (render1-vk53, retire_frame: go with the next submit, true or between)
// (amd-5) TOLD DURING A TRUE FRAME's OWN WALK: what that walk's recorded pieces may bind (a texture table version made and replaced
// inside the walk, a kept spare written again) is run again by its pictures between, so it goes with the NEXT true frame's submit,
// not with this one's (before: freed once this frame was done, while its pictures between still bound it: vkFreeDescriptorSets on
// a set a pending command buffer used)
std::vector<std::function<void()>> g_retireWalk;
bool g_inTrueWalk = false;  // (under g_retireLock)
// (amd-6) AURORA_VK_TRY retirehold[=N] (a test, off by default): every submit's retire list held N submits more (8 when no N; at
// most 240), run when the slot of the submit N later is waited: a let-go then outlasts N more submits, true or between, on the one
// queue (a fence covers every earlier submit). It stops a crash that is a reader later than the retire list allows
std::deque<std::vector<std::function<void()>>> g_retireHeld;  // (under g_retireLock)

// THE BACKEND's DEVICE, made once at its first use on whichever thread asks first (device(), a replay, a texture told): with the
// window's surface when there is a window (vk3's tail::make_window_device), else headless
std::mutex g_startLock;
bool start() {
  std::lock_guard lock{g_startLock};
  if (g.tried)
    return g.ok;
  g.tried = true;
  if (!open_loader()) {
    std::fprintf(stderr, "[vk] no Vulkan loader: the backend is off\n");
    return false;
  }
  const double t0 = now_ms();
  g.d = tail::make_window_device(-1, window::get_sdl_window(), screen::host_window());
  if (g.d.dev == VK_NULL_HANDLE) {  // (render1-vk96: a requirement the device lacks, unmet_requirement(); the start fails on it)
    g.d = Dev{};
    return false;
  }
  lost::device_made(g.d);  // (lost-1: the device a lost device's faults are asked of)
  g.cmds = make_commands(g.d, "the backend's own waited submit (the start's stand-ins, a picture written)");
  // (render1-vk13) the frames in flight: each slot's command pool + fence, its route sets' pool, its two GPU timestamps
  for (Slot& s : g_slots) {
    s.cmds = make_commands(g.d, "the frame's commands (frame_end: the walk's one command buffer)");
    VkQueryPoolCreateInfo qc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qc.queryType = VK_QUERY_TYPE_TIMESTAMP, qc.queryCount = 2;
    VKCHECK(vkCreateQueryPool(g.d.dev, &qc, nullptr, &s.times));
    s.stamps = gpu_passes::make(g.d, true);
  }
  pipes::begin(g.d);  // (render1-vk13: the disk caches, the VkPipelineCache, the makers: every told form made from here)
  gx::copy_vk::tell_ahead(g.d);  // (render1-vk101: the EFB copies' pipelines, made up front with the rest)
  // (FIRST PIECE: every map a white texel; the textures are the next piece)
  g.white = image(g.d, VK_FORMAT_R8G8B8A8_UNORM, 1, 1, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
  g.sampler = make_sampler(g.d, VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT);
  VkCommandBuffer cb = begin(g.d, g.cmds);
  barrier(cb, g.white.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  const VkClearColorValue one{{1.f, 1.f, 1.f, 1.f}};
  const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdClearColorImage(cb, g.white.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &one, 1, &all);
  barrier(cb, g.white.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  // (render1-vk10) the sets' stand-ins (sets.hpp): a white 2D array texel, a small buffer of zeroes (storage or uniform)
  const VkComponentMapping identity{VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                                    VK_COMPONENT_SWIZZLE_IDENTITY};
  g.whiteArray = texture_array(g.d, VK_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, 1, identity);
  barrier(cb, g.whiteArray.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  vkCmdClearColorImage(cb, g.whiteArray.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &one, 1, &all);
  barrier(cb, g.whiteArray.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  g.standInBuffer = mapped_buffer(g.d, 65536, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
  std::memset(g.standInBuffer.p, 0, 65536);
  submit_wait(g.d, g.cmds, cb);
  std::fprintf(stderr, "[vk] the device is up in %.1f ms\n", now_ms() - t0);
  g.ok = true;
  return true;
}

float half_to_float(uint16_t h) {
  const uint32_t s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
  float v = e == 0 ? std::ldexp(static_cast<float>(m), -24) : e == 31 ? 65504.f : std::ldexp(static_cast<float>(m | 1024), static_cast<int>(e) - 25);
  return s ? -v : v;
}
// ---- the frame hooks (frame.hpp) ----
struct Hook {
  uint32_t id;
  FramePoint at;
  FrameHook fn;
  void* user;
};
std::mutex g_hookLock;
std::vector<Hook> g_hooks;
uint32_t g_hookNext = 1;
struct TaskRunOf {
  uint64_t type;
  TaskRun fn;
  void* user;
};
std::vector<TaskRunOf> g_taskRuns;  // (render1-vk22: under g_hookLock)
bool task_run_of(uint64_t type, TaskRunOf& out) {
  std::lock_guard lock{g_hookLock};
  for (const TaskRunOf& t : g_taskRuns)
    if (t.type == type)
      return out = t, true;
  return false;
}
void run_hooks(FramePoint at, VkCommandBuffer cb, EfbView& efb, uint64_t frameId) {
  std::vector<Hook> hooks;
  {
    std::lock_guard lock{g_hookLock};
    for (const Hook& h : g_hooks)
      if (h.at == at)
        hooks.push_back(h);
  }
  // (render1-vk79, D2) once a hook drew into the colour, the hooks after it see no resolve (it is stale); given back after
  const Img resolved = efb.resolved;
  VkImageLayout resolvedLayout = efb.resolvedLayout;
  bool hidden = false;
  for (const Hook& h : hooks) {
    if (efb.colorDrawn && !hidden && efb.resolved.i != VK_NULL_HANDLE)
      resolvedLayout = efb.resolvedLayout, efb.resolved = {}, hidden = true;
    h.fn(h.user, cb, efb, frameId);
  }
  if (hidden)
    efb.resolved = resolved, efb.resolvedLayout = resolvedLayout;
}
// THE FRAME's POST NUMBERS from its packet (frame.hpp FramePost): the host's post (the motion blur's encoder task) and the display
// copy's rectangle (the pass that resolves into the XFB copy's format)
uint64_t g_postFrames = 0;
FramePost post_of(const gfx::detail::FramePacket& frame) {
  FramePost p;
  for (const auto& t : frame.encoderTasks)
    if (gx::mblur::post_of(t.type, t.payload.data(), t.payload.size(), p.shutter, p.flags))
      p.posted = true;
  // (render1-vk17) a picture between (gfx/frame.cpp redraw_held walks the held frame again) spans its own fields since the picture
  // before it; a true frame the fields since the picture shown last, cut where its camera cut
  p.between = gfx::g_drawingBetween;
  p.fields = gx::mblur::fields(p.between);
  p.cut = g_postFrames++ == 0 || (p.flags & GX_AURORA_POST_CUT) != 0 || (!p.between && gx::mblur::true_cut());
  for (const auto& rp : frame.renderPasses)
    if (rp.resolveTarget && rp.resolveFormat == gfx::tex_copy_conv::XfbCopyFormat) {
      p.rectKnown = true;
      p.rect[0] = rp.resolveRect.x, p.rect[1] = rp.resolveRect.y, p.rect[2] = rp.resolveRect.width, p.rect[3] = rp.resolveRect.height;
    }
  return p;
}
}  // namespace

uint32_t add_frame_hook(FramePoint at, FrameHook fn, void* user) noexcept {
  std::lock_guard lock{g_hookLock};
  const uint32_t id = g_hookNext++;
  g_hooks.push_back({id, at, fn, user});
  return id;
}
void remove_frame_hook(uint32_t id) noexcept {
  std::lock_guard lock{g_hookLock};
  std::erase_if(g_hooks, [id](const Hook& h) { return h.id == id; });
}
void set_task_run(uint64_t type, TaskRun fn, void* user) noexcept {
  std::lock_guard lock{g_hookLock};
  std::erase_if(g_taskRuns, [type](const TaskRunOf& t) { return t.type == type; });
  if (fn != nullptr && type != 0)
    g_taskRuns.push_back({type, fn, user});
}

const Dev& device() noexcept {
  (void)start();  // (made at the first ask; g.d stays empty when there is no loader)
  return g.d;
}


std::mutex g_typeLock;
std::unordered_map<uint64_t, std::string> g_typeLabels;
void tell_draw_type(uint64_t id, const char* label) noexcept {
  std::lock_guard lock{g_typeLock};
  g_typeLabels[id] = label != nullptr ? label : "";
}

namespace {
// THE PASS CENSUS (render1-vk5): at the replay frame, one line a pass: its target, its commands, its draws by kind (the route's,
// each custom draw type's by its label, the GX path's)
uint64_t g_censusFrame = UINT64_MAX;
void census(const gfx::detail::FramePacket& frame, const gfx::detail::RenderPass& pass, uint32_t index) {
  using namespace gfx::detail;
  std::map<uint64_t, uint32_t> custom;
  uint32_t gx = 0;
  for (const auto& c : pass.commands) {
    if (c.type == CommandType::CustomDraw)
      ++custom[c.data.customDraw.type];
    if (c.type == CommandType::Draw)
      ++gx;
  }
  std::string kinds;
  {
    std::lock_guard lock{g_typeLock};
    for (const auto& [t, n] : custom) {
      const auto it = g_typeLabels.find(t);
      kinds += ", " + (it != g_typeLabels.end() ? it->second : std::to_string(t)) + " " + std::to_string(n);
    }
  }
  const auto& c0 = pass.colorAttachments[0];
  std::fprintf(stderr, "[vk] census: frame %llu pass %u (%s) %ux%u, %u colour target(s), depth %d, samples %u: %zu commands; GX %u%s\n",
               (unsigned long long)frame.frameId, index, pass.label.c_str(), pass.colorAttachmentCount != 0 ? c0.size.width : 0u,
               pass.colorAttachmentCount != 0 ? c0.size.height : 0u, pass.colorAttachmentCount, pass.hasDepth ? 1 : 0, pass.msaaSamples,
               pass.commands.size(), gx, kinds.c_str());
}

uint64_t replay_at() {
  static const uint64_t at = [] {
    const char* v = std::getenv("AURORA_VK_REPLAY_FRAME");
    return v != nullptr ? std::strtoull(v, nullptr, 10) : 600ull;
  }();
  return at;
}

struct PassCounts {
  uint32_t batches = 0, items = 0, itemsDrawn = 0, itemNoPipe = 0, itemNotMade = 0, itemNoSet = 0;
  uint32_t itemNoIndirect = 0;           // (render1-vk96: items of sub-draws past the walk's indirect room: not drawn)
  uint32_t gxClears = 0, gxClearsDrawn = 0, gxOther = 0;  // (render1-vk13: the GX path's own draws by kind)
  uint32_t stateSet = 0, stateKept = 0;  // (render1-vk61: the draws' state commands recorded / left out as unchanged: emit's Emit)
  uint32_t drawsRecorded = 0;            // (amd-0731: every draw command recorded by emit: the black-screen probe's count)
  uint32_t firstBound = 0;               // (lost-1: the items' pipelines bound for the first time in the run, said at a failure)
  uint32_t other = 0, gx = 0, made = 0, failed = 0, texts = 0, madeCovered = 0;
  double makeMs = 0, coveredMs = 0;
};
// (amd-5) THE BATCH PHASE's PARTS, a true walk's (the render worker's; read for a LONG frame's line): ticks of the time stamp counter
// in the draws' recording (emit: the vkCmd calls), in first binds of a pipeline, in a draw's pipeline looked up anew (resolve, its
// lock and the made table), counts; the texture table's and the kept sets' own counts are taken around the walk (table / sets
// counts). Cheap: a counter read a draw
struct BatchCost {
  uint64_t emitTicks = 0, firstBindTicks = 0, resolveTicks = 0, slowTicks = 0;
  uint32_t emits = 0, firstBinds = 0, resolves = 0, slowMs = 0;
};
BatchCost g_bc;
// ---- (render1-vk10) THE WHOLE-FRAME WALK: every op of the frame's packet in order on one command buffer, each pass on its OWN
// persistent targets (the pass's attachment views name them), its draws in command order (the route's on Dev::layout: set 0 the
// vertices and the storage, set 1 the records, set 2 the draw's texture group; the batch items on their own layouts, sets.hpp:
// set 0 the core's buffers at the camera record's dynamic offset, sets 1..3 the item's contents), its copies at its end
// (copy_vk::pass_end, the display copy among them); the frame hooks at their places ----
VkAttachmentLoadOp load_of(gpu::LoadOp op, bool clear) {
  if (op == gpu::LoadOp::Clear)
    return VK_ATTACHMENT_LOAD_OP_CLEAR;
  if (op == gpu::LoadOp::Load)
    return VK_ATTACHMENT_LOAD_OP_LOAD;
  return clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
}
VkAttachmentStoreOp store_of(gpu::StoreOp op) { return op == gpu::StoreOp::Discard ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE; }

// A PASS's TARGET, kept across frames by its attachment view (the recorder's own textures: the EFB, its resolve, depth, motion,
// the offscreen targets); made again when its format, size or samples change; let go when no frame used it for a while
struct Target {
  Img img{};
  VkImageView depthOnly = VK_NULL_HANDLE;  // (a depth + stencil image's depth aspect alone, for sampling)
  VkFormat format = VK_FORMAT_UNDEFINED;
  uint32_t w = 0, h = 0, samples = 1;
  VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
  VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
  uint64_t used = 0;
};
std::unordered_map<const void*, Target> g_targets;
void let_go(Target& t) {
  // (render1-vk13: a frame in flight may still draw into it or read it: let go with the retire list)
  if (t.img.i != VK_NULL_HANDLE || t.depthOnly != VK_NULL_HANDLE)
    retire([img = t.img, view = t.depthOnly]() mutable {
      if (view != VK_NULL_HANDLE)
        vkDestroyImageView(g.d.dev, view, nullptr);
      if (img.i != VK_NULL_HANDLE)
        destroy(g.d, img);
    });
  t = Target{};
}
Target* target_for(const void* view, VkFormat f, uint32_t w, uint32_t h, uint32_t samples, bool depth, uint64_t frame) {
  if (view == nullptr || f == VK_FORMAT_UNDEFINED || w == 0 || h == 0)
    return nullptr;
  Target& t = g_targets[view];
  if (t.img.i == VK_NULL_HANDLE || t.format != f || t.w != w || t.h != h || t.samples != samples) {
    let_go(t);  // (retired: a frame in flight may read it)
    t.format = f, t.w = w, t.h = h, t.samples = std::max(samples, 1u);
    t.aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT | (has_stencil(f) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0) : VK_IMAGE_ASPECT_COLOR_BIT;
    // (a depth target takes copies too: Mirror mode's depth, gx/mirror_vk.cpp, copied back mirrored)
    const VkImageUsageFlags usage = (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                    VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    t.img = image(g.d, f, w, h, usage, t.aspect, static_cast<VkSampleCountFlagBits>(t.samples));
    if (depth && has_stencil(f)) {
      VkImageViewCreateInfo vc{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
      vc.image = t.img.i, vc.viewType = VK_IMAGE_VIEW_TYPE_2D, vc.format = f;
      vc.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
      VKCHECK(vkCreateImageView(g.d.dev, &vc, nullptr, &t.depthOnly));
    }
  }
  t.used = frame;
  return &t;
}
Target* known_target(const gpu::TextureView& view) {
  if (!view)
    return nullptr;
  const auto it = g_targets.find(view.Get());
  return it != g_targets.end() && it->second.img.i != VK_NULL_HANDLE ? &it->second : nullptr;
}
// (render1-vk79, D1) THE DIRECT PICTURE: a frame whose display copy is an identity (RenderPass::displayIdentity: the whole EFB 1:1,
// the copy filter's middle row 64, gamma 1, the same kind of format, nothing drawn after it: recording.cpp finish) makes no copy:
// its picture is the EFB's single-sampled colour (MSAA: its resolve) as the copy would have found it, kept by its target's view
// (asked again at each ask: a target let go is no picture). The tail, the readbacks and the shots read it there until the next
// frame draws into the EFB; a true frame with no display copy keeps it first (keep_picture: copied into g.picture at its head)
struct Direct {
  const void* view = nullptr;
  uint64_t frameId = 0;
} g_direct;
}  // namespace
const FramePicture& finished_picture() noexcept {
  // (render1-vk6, main's narrow edit 11-26) the display (XFB) copy when the frame made one (copy_vk::pass_end), else the replay's
  static FramePicture shown;
  if (g_direct.view != nullptr) {
    const auto it = g_targets.find(g_direct.view);
    if (it != g_targets.end() && it->second.img.i != VK_NULL_HANDLE) {
      const Target& t = it->second;
      shown = FramePicture{t.img, {t.w, t.h}, t.format, t.layout, g_direct.frameId};
      return shown;
    }
  }
  return gx::copy_vk::display_copy(shown) ? shown : g.picture;
}
namespace {
void move_to(VkCommandBuffer cb, Target& t, VkImageLayout l) {
  if (t.layout != l)
    barrier(cb, t.img.i, t.aspect, t.layout, l), t.layout = l;
}

struct Op;  // (render1-vk54: a pass's draw, resolved; below)
struct WalkCounts {
  uint32_t passes = 0, passesDrawn = 0, passesLeft = 0, depthOnly = 0, copies = 0, copiesDone = 0, tasks = 0, posts = 0, readbacks = 0;
  uint32_t groups = 0, firstDraws = 0, barriers = 0;  // (render1-vk54: the depth first's groups, their depth-first draws, the barriers)
  uint32_t resolves = 0, resolvesLeft = 0;  // (render1-vk79, D2: the MSAA pass ends' resolves made / left out: nothing reads them)
  // (gpu-1 piece 4) THE MOTION PASS: its passes, draws, clears replayed, and surface draws with no twin made (not drawn there)
  uint32_t motionPasses = 0, motionDraws = 0, motionClears = 0, motionNoTwin = 0;
  PassCounts n;
};
// (render1-vk13) THE WALK's CPU BY PHASE (ms a frame): the frame's data staged, the frame's start (sets, the command buffer, the
// staged copies, the texture uploads), each pass's route draws, its batch draws, its end (hooks and copies), the rest.
// (render1-vk77, C1: the pass's look for pipelines not made is gone: they are made ahead under the cover; a draw that meets one
// not made makes it where it is recorded, counted as before)
enum Phase : uint32_t { PData, PBegin, PRoute, PItems, PEnd, PReuse, PCount };  // (PReuse: a picture between's pieces, render1-vk53)
// ---- (render1-vk53) THE RECORDED FRAME. A true frame's walk is recorded ONCE, in PIECES: its commands in secondary command buffers
// (executed by the frame's own primary, and again by each of its pictures between) and, between them, its LIVE points: the frame
// hooks (WorldDrawn, BeforeDisplayCopy: the motion blur's, the HDR HUD's, the scene load's preparation) and the encoder tasks the
// backend draws (the scene load's), recorded anew into each picture's primary with that picture's own numbers (frame.hpp FramePost,
// the scene load's between). A picture between records only a short primary: its slot's head (the barrier, the staged writes: its
// patched uniforms into the records, its moved vertices, the core's corrections; texture uploads due), then the pieces in order.
// What differs between a true frame and its pictures between is DATA only: gfx/frame.cpp redraw_held walks the same held packet
// (no draw added, dropped or re-sorted; the offscreen passes, the copies and the HUD are walked again as they are), with the
// uniforms patched (gx/redraw.cpp: the projections and the motion's "before"s; fzr's parts' blocks), the vertices moved
// (redraw_write_vertices), the core's corrections table (fzr core_picture: staged) and the hooks' / tasks' numbers.
// Each recorded piece notes the layouts the walk's targets were in when it began and when it ended (its barriers name them as old
// layouts): before it runs again the targets are moved back to the layouts it began from (a live point between may leave them
// elsewhere), after it the backend's record of them is what it left. What the recorded commands bind lives as long as they may
// run: the recording's route pool, its sets' group (sets.hpp) and its command buffers go to the retire list when the NEXT true
// frame is recorded, and what is retired while pictures between are drawn waits for that true frame too (frame.hpp retire) ----
using Layouts = std::vector<std::pair<const void*, VkImageLayout>>;
Layouts layouts_now() {
  Layouts l;
  l.reserve(g_targets.size());
  for (const auto& [view, t] : g_targets)
    if (t.img.i != VK_NULL_HANDLE)
      l.emplace_back(view, t.layout);
  return l;
}
// (a picture between, before a recorded piece) the targets moved back to the layouts the piece was recorded from
void layouts_back(VkCommandBuffer cb, const Layouts& from) {
  // (render1-vk79, D5: in one barrier, 16 at a time)
  Move moves[16];
  uint32_t n = 0;
  for (const auto& [view, l] : from)
    if (const auto it = g_targets.find(view); it != g_targets.end() && it->second.img.i != VK_NULL_HANDLE && l != VK_IMAGE_LAYOUT_UNDEFINED &&
                                              it->second.layout != l) {
      if (n == 16)
        barriers(cb, moves, n), n = 0;
      moves[n++] = {it->second.img.i, it->second.aspect, it->second.layout, l}, it->second.layout = l;
    }
  barriers(cb, moves, n);
}
void layouts_set(const Layouts& to) {
  for (const auto& [view, l] : to)
    if (const auto it = g_targets.find(view); it != g_targets.end() && it->second.img.i != VK_NULL_HANDLE)
      it->second.layout = l;
}
struct Piece {
  enum class Kind : uint8_t { Commands, Hook, Task } kind = Kind::Commands;
  VkCommandBuffer cb = VK_NULL_HANDLE;     // (Commands: the secondary command buffer)
  Layouts from, to;                        // (Commands: the targets' layouts it was recorded from, and left)
  FramePoint at = FramePoint::WorldDrawn;  // (Hook)
  uint32_t op = 0;                         // (Task: its place in the frame's ops)
  bool efbFresh = false;                   // (a live point: the walk's word at its place, frame.hpp EfbView::resolved)
  bool sameGap = false;                    // (render1-vk79, D2: no EFB pass ended since the live point before it)
  // (render1-vk79, D4: Commands) a STILL piece: the portraits' atlas and its cells (offscreen passes the core's corrections and the
  // pictures' patches never reach: their draws have no motion class): its pixels and its cells cannot change in a picture between,
  // which does not run it again (the cells it copied stand)
  bool still = false;
};
struct Recording {
  uint64_t frameId = 0;
  bool reusable = false;  // (its pictures between execute it again: not while the GPU time by pass is on, its marks are one frame's)
  std::vector<Piece> pieces;
  WalkCounts c;                 // (the walk's counts, said again for a picture between)
};
Recording g_rec;  // (the render worker's) the last true frame's
std::vector<std::function<void(VkCommandBuffer)>> g_headWork;  // (render1-vk77, the render worker's: head_work)
VkCommandPool g_recPool = VK_NULL_HANDLE;  // (the secondaries', the render worker's)
std::vector<VkCommandBuffer> g_freeCbs;
VkCommandBuffer take_cb() {
  VkCommandBuffer cb = VK_NULL_HANDLE;
  if (!g_freeCbs.empty()) {
    cb = g_freeCbs.back();
    g_freeCbs.pop_back();
  } else {
    if (g_recPool == VK_NULL_HANDLE) {
      VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
      cp.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, cp.queueFamilyIndex = g.d.qfam;
      VKCHECK(vkCreateCommandPool(g.d.dev, &cp, nullptr, &g_recPool));
    }
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = g_recPool, ai.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY, ai.commandBufferCount = 1;
    VKCHECK(vkAllocateCommandBuffers(g.d.dev, &ai, &cb));
  }
  const VkCommandBufferInheritanceInfo inh{VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO};
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT, bi.pInheritanceInfo = &inh;  // (a frame's primary and its pictures' in flight together)
  VKCHECK(vkBeginCommandBuffer(cb, &bi));  // (its pool's: reset by its begin)
  return cb;
}
// a recording's command buffers given back once nothing that runs them is left on the GPU: `own` (a picture between walked whole:
// only its own primary ran them) with that frame, else with the next true frame (retire's hold). (render1-vk77: the sets they bind
// are the kept ones, sets.hpp: not the recording's)
void recording_let_go(Recording& r, bool own) {
  std::vector<VkCommandBuffer> cbs;
  for (const Piece& p : r.pieces)
    if (p.cb != VK_NULL_HANDLE)
      cbs.push_back(p.cb);
  if (!cbs.empty()) {
    // (render1-vk70, on render1-vk71's note: a free list that never shrinks after a peak) THE FREE LIST's BOUND: at most
    // kFreeCbsMax secondaries kept for reuse (a recording is ~5 pieces; at most kInFlight + 1 recordings are alive at once); one
    // given back past the bound is freed here, where the GPU is done with it
    constexpr size_t kFreeCbsMax = 32;
    std::function<void()> fn = [cbs = std::move(cbs)] {
      for (const VkCommandBuffer cb : cbs) {
        if (g_freeCbs.size() < kFreeCbsMax)
          g_freeCbs.push_back(cb);
        else
          vkFreeCommandBuffers(g.d.dev, g_recPool, 1, &cb);
      }
    };
    own ? retire_frame(std::move(fn)) : retire(std::move(fn));
  }
  r = Recording{};
}
// (render1-vk53) the CPU of a walk by its kind (true frames, pictures between on the recorded commands, pictures between walked whole)
struct KindTimes {
  uint64_t n = 0, gpuN = 0;
  double sum = 0, max = 0, gpuSum = 0, gpuMax = 0;
  uint32_t bins[1000]{};  // (20 us each; the last: 20 ms and more)
  void add(double ms) {
    ++n, sum += ms, max = std::max(max, ms);
    ++bins[std::min<size_t>(999, static_cast<size_t>(std::max(ms, 0.0) / 0.02))];
  }
  double at(double q) const {
    const uint64_t want = static_cast<uint64_t>(std::ceil(q * static_cast<double>(n)));
    uint64_t seen = 0;
    for (size_t i = 0; i < 1000; ++i)
      if ((seen += bins[i]) >= want && want != 0)
        return static_cast<double>(i + 1) * 0.02;
    return 0;
  }
};
KindTimes g_kinds[3];

struct Walk {
  double ph[PCount]{};
  bool between = false;  // (amd-5: a picture between's walk)
  const gfx::detail::FramePacket* frame = nullptr;
  VkCommandBuffer cb = VK_NULL_HANDLE;
  WalkCounts c;
  bool efbFresh = false;     // (the MSAA EFB's resolve made at its last pass's end, nothing drawn into it since)
  // (render1-vk79, D2) a live point since the last EFB pass's end drew into the EFB's colour (its resolve stale); EFB pass ends
  // since the last live point
  bool liveDrew = false;
  bool postNext = false;  // (recording: the op after the pass being walked is the post, GX_AURORA_POST: its hooks read the resolve)
  bool endFresh = false;  // (recording: the last EFB pass's end resolved)
  uint32_t efbEnds = 0;
  bool worldDrawn = false;   // (WorldDrawn has run this frame)
  gpu_passes::Stamps* st = nullptr;  // (render1-vk24: the time by pass, when on)
  hidden::Count* count = nullptr;     // (render1-vk54: the overdraw count, when on)
  std::vector<Op> ops;                // (render1-vk54: the pass being walked, its draws resolved; their classes, the depth first)
  std::vector<Op> mops;               // (gpu-1 piece 4: the pass's motion pass: its surface draws on their twins, its depth clears)
  std::vector<hidden::Cls> cls;
  std::vector<uint16_t> written;
  std::vector<hidden::Why> why;
  std::vector<uint32_t> firsts;
  // (render1-vk53) the frame's primary command buffer (its head, the pieces, its end); cb is the piece being recorded (a secondary)
  // or the primary at a live point; the recording the pieces go into; the targets' layouts the piece being recorded began from
  VkCommandBuffer primary = VK_NULL_HANDLE;
  Recording* rec = nullptr;
  Layouts from;
};

// THE EFB as the hooks see it (frame.hpp EfbView): the targets of the recorder's EFB views, as this frame left them
EfbView efb_view(const Walk& wk) {
  EfbView e;
  e.post = post_of(*wk.frame);
  Target* c = known_target(screen::g_frameBuffer.view);
  if (c == nullptr)
    return e;
  e.color = c->img, e.colorLayout = c->layout, e.colorFormat = c->format, e.extent = {c->w, c->h}, e.samples = c->samples;
  if (Target* d = known_target(screen::g_depthBuffer.view)) {
    e.depth = d->img, e.depthLayout = d->layout, e.depthFormat = d->format;
    if (d->depthOnly != VK_NULL_HANDLE)
      e.depth.v = d->depthOnly;
  }
  if (Target* m = known_target(screen::g_motionBuffer.view))
    e.motion = m->img, e.motionLayout = m->layout, e.motionFormat = m->format;
  if (Target* r = wk.efbFresh ? known_target(screen::g_frameBufferResolved.view) : nullptr)
    e.resolved = r->img, e.resolvedLayout = r->layout;
  return e;
}
// (the layouts a hook or a task run left the EFB's targets in)
void give_back(const EfbView& e) {
  if (Target* c = known_target(screen::g_frameBuffer.view))
    c->layout = e.colorLayout;
  if (Target* d = known_target(screen::g_depthBuffer.view))
    d->layout = e.depthLayout;
  if (Target* m = known_target(screen::g_motionBuffer.view))
    m->layout = e.motionLayout;
  if (Target* r = e.resolved.i != VK_NULL_HANDLE ? known_target(screen::g_frameBufferResolved.view) : nullptr)
    r->layout = e.resolvedLayout;
}
// (render1-vk79, D2) the MSAA EFB resolved again into its resolve target (the hooks before the display copy drew into it after
// its pass's end resolve): by a rendering with no draws whose colour resolves at its end, the same path as the pass's own resolve,
// each image left in its layout
uint64_t g_resolvesAgain = 0;  // (pictures whose EFB was resolved again at the display copy: the hooks drew into it)
void resolve_again(VkCommandBuffer cb) {
  Target* c = known_target(screen::g_frameBuffer.view);
  Target* r = known_target(screen::g_frameBufferResolved.view);
  if (c == nullptr || r == nullptr || c->samples <= 1 || c->w != r->w || c->h != r->h)
    return;
  const Move in[2] = {{c->img.i, VK_IMAGE_ASPECT_COLOR_BIT, c->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
                      {r->img.i, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}};
  barriers(cb, in, 2);
  VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  ca.imageView = c->img.v, ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  ca.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT, ca.resolveImageView = r->img.v, ca.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
  ri.renderArea = {{0, 0}, {c->w, c->h}}, ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca;
  vkCmdBeginRendering(cb, &ri);
  vkCmdEndRendering(cb);
  const Move out[2] = {{c->img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, c->layout},
                       {r->img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, r->layout}};
  barriers(cb, out, 2);
}
void hooks_at(Walk& wk, const Piece& p) {
  EfbView e = efb_view(wk);
  if (e.color.i == VK_NULL_HANDLE)
    return;
  run_hooks(p.at, wk.cb, e, wk.frame->frameId);
  give_back(e);
  wk.worldDrawn |= p.at == FramePoint::WorldDrawn;
  if (e.colorDrawn)
    wk.liveDrew = true, wk.efbFresh = false;
  // (the display copy reads the resolve: what the hooks drew since its pass's end resolved into it again)
  if (p.at == FramePoint::BeforeDisplayCopy && p.efbFresh && wk.liveDrew && e.samples > 1)
    resolve_again(wk.cb), ++g_resolvesAgain;
}
// (render1-vk22) an encoder task the backend draws (frame.hpp set_task_run), at its place
bool task_at(Walk& wk, const gfx::detail::EncoderTask& t) {
  TaskRunOf run;
  if (!task_run_of(t.type, run))
    return false;
  EfbView e = efb_view(wk);
  if (e.color.i == VK_NULL_HANDLE)
    return false;
  run.fn(run.user, wk.cb, e, t.payload.data(), t.payloadSize, wk.frame->frameId);
  give_back(e);
  return true;
}

// (render1-vk79, D4) a pass a picture between need not draw again: an offscreen pass (not the EFB's) into a target some pass of
// the frame ends in cells (the portraits' atlas: fzr/part_copies.cpp; its draws are no part's with a motion class, so neither the
// core's corrections nor the pictures' patches reach them)
uint64_t g_stillPieces = 0, g_stillLeft = 0;
bool is_still(const gfx::detail::FramePacket& frame, const gfx::detail::RenderPass& pass) {
  if (pass.colorAttachmentCount == 0 || !pass.sealed || pass.discardable)
    return false;
  const void* v = pass.colorAttachments[0].view.Get();
  if (v == nullptr || (screen::g_frameBuffer.view && v == screen::g_frameBuffer.view.Get()))
    return false;
  for (const auto& p : frame.renderPasses)
    if (!p.cellCopies.empty() && p.colorAttachmentCount != 0 && p.colorAttachments[0].view.Get() == v)
      return true;
  return false;
}
// (render1-vk53) the piece being recorded begun / ended (ended: executed by the frame's primary, kept in the recording)
void piece_begin(Walk& wk) {
  wk.cb = take_cb();
  wk.from = layouts_now();
}
void piece_end(Walk& wk, bool still = false) {
  VKCHECK(vkEndCommandBuffer(wk.cb));
  Piece p;
  p.cb = wk.cb, p.from = std::move(wk.from), p.to = layouts_now(), p.still = still;
  vkCmdExecuteCommands(wk.primary, 1, &p.cb);
  wk.rec->pieces.push_back(std::move(p));
  wk.cb = wk.primary;
}
// a live point run on the frame's primary (a true frame's, as it is recorded; a picture between's, again): a hook point's hooks
// or an encoder task the backend draws; whether a task was drawn
bool run_live(Walk& wk, const Piece& p) {
  wk.cb = wk.primary;
  // (render1-vk79, D2) the resolve fresh: made at the last EFB pass's end (as recorded) and no live point drew since (this picture's
  // own live points: a blur in one picture, none in another)
  if (!p.sameGap)
    wk.liveDrew = false;
  wk.efbFresh = p.efbFresh && !wk.liveDrew;
  if (p.kind == Piece::Kind::Hook) {
    hooks_at(wk, p);
    return true;
  }
  const auto& ops = wk.frame->ops;
  const bool ran = p.op < ops.size() && ops[p.op].encoderTask != nullptr && task_at(wk, *ops[p.op].encoderTask);
  if (ran)
    wk.liveDrew = true, wk.efbFresh = false;  // (a task may draw into the EFB, as Dawn's efb_resolved_fresh)
  return ran;
}
// (recording) the piece so far ended, the live point run and kept in its place, the next piece begun
bool live_at(Walk& wk, Piece::Kind kind, FramePoint at, uint32_t op) {
  piece_end(wk);
  Piece p;
  p.kind = kind, p.at = at, p.op = op, p.efbFresh = wk.endFresh, p.sameGap = wk.efbEnds == 0;
  wk.efbEnds = 0;
  const bool ran = run_live(wk, p);
  wk.rec->pieces.push_back(std::move(p));
  piece_begin(wk);
  return ran;
}

struct Op;
struct PassRec {
  VkCommandBuffer cb = VK_NULL_HANDLE;
  Formats f;
  bool depth = false, stencil = false;
  uint32_t record = 0;
  PassCounts* n = nullptr;
  // (render1-vk24) THE GPU TIME BY PASS (gpu_passes.hpp; st null when off): the pass's draws in segments by what draws them (the
  // route, a batch item's part, the EFB clears), a segment closed by a mark where that changes; its draws, binds, pipeline changes
  gpu_passes::Stamps* st = nullptr;
  std::string passKey;
  const char* seg = nullptr;
  uint32_t draws = 0, binds = 0, changes = 0;
  uint64_t verts = 0;  // (render1-vk61: the segment's vertices drawn, count x instances)
  bool tinyOne = false;  // (render1-vk61, AURORA_VK_TINY=2: each draw cut to one instance of its first triangle)
  uint64_t fk = 0, frameId = 0;  // (render1-vk77: the target's formats key; the frame, for a pipeline made in play)
  uint32_t index = 0;
  VkPipeline last = VK_NULL_HANDLE;
  // (render1-vk54) the pass's draws resolved (struct Op, below), the viewport and scissor each draws under, the overdraw count
  std::vector<Op>* ops = nullptr;
  // (gpu-1 piece 4) THE MOTION PASS's list (null: none for this pass) and its target's formats (the motion target alone, the depth)
  std::vector<Op>* mops = nullptr;
  Formats fm;
  WalkCounts* wc = nullptr;
  // (render1-vk56) DIRECT: the depth first off and no count: each draw recorded as it is resolved (no list, no class): the
  // walk's CPU as before the list (Windows, the 4090: +0.25 ms a frame with every pass listed first)
  bool direct = false;
  struct Emit* em = nullptr;
  const gfx::detail::RenderPass* pass = nullptr;
  VkViewport vp{}, vp0{};  // (vp0 / sc0: the pass's own at its start, set before its draws)
  VkRect2D sc{}, sc0{};
  hidden::Count* count = nullptr;
};
void seg_close(PassRec& r) {
  if (r.st == nullptr || r.seg == nullptr)
    return;
  gpu_passes::mark(r.st, r.cb, r.passKey.c_str(), r.seg, r.draws, r.binds, r.changes, r.verts);
  r.draws = r.binds = r.changes = 0, r.verts = 0, r.seg = nullptr;
}
void seg_to(PassRec& r, const char* seg) {
  if (r.st != nullptr && (r.seg == nullptr || std::strcmp(r.seg, seg) != 0))
    seg_close(r), r.seg = seg;
}
void seg_draw(PassRec& r, VkPipeline p) {
  if (r.st != nullptr)
    ++r.draws, r.changes += p != r.last, r.last = p;  // (render1-vk61: `binds` counted where a set is bound: emit)
}
// a pass's role for the table: its target (the EFB or the recorder's label), size, samples, and what its end copies into
std::string pass_key(const gfx::detail::RenderPass& pass, bool intoEfb, uint32_t w, uint32_t h, uint32_t samples) {
  char b[160];
  const std::string_view label = pass.label;
  const std::string kind = intoEfb ? "EFB" : std::string(label.substr(0, label.find(' ')));
  int at = std::snprintf(b, sizeof b, "%s %ux%u%s", kind.c_str(), w, h, samples > 1 ? " ms" : "");
  if (pass.resolveTarget)
    at += std::snprintf(b + at, sizeof b - at, pass.resolveFormat == gfx::tex_copy_conv::XfbCopyFormat ? " -> display %dx%d" : " -> copy f%d %dx%d",
                        pass.resolveFormat == gfx::tex_copy_conv::XfbCopyFormat ? pass.resolveRect.width : static_cast<int>(pass.resolveFormat),
                        pass.resolveFormat == gfx::tex_copy_conv::XfbCopyFormat ? pass.resolveRect.height : pass.resolveRect.width,
                        pass.resolveRect.height);
  if (!pass.cellCopies.empty())
    std::snprintf(b + at, sizeof b - at, " +%zu cells", pass.cellCopies.size());
  return b;
}
// ---- (render1-vk54) A PASS's DRAWS RESOLVED FIRST (pipeline, sets, the viewport and scissor each draws under: struct Op), THEN
// RECORDED (record_ops): in the game's order, with hidden.hpp's depth first where it is on ----
struct Op {
  enum Kind : uint8_t { Clear, Item } kind = Item;  // (render1-vk102: the immediate route's Route went with the cut)
  hidden::Cls cls = hidden::Cls::Barrier;
  hidden::Why why = hidden::Why::None;
  uint16_t written = 0;
  uint32_t z = 0;  // (render1-vk52: the draw's z word: its depth and cull, set by pipes::set_draw_z)
  const pipes::Recipe* rc = nullptr;
  VkPipeline p = VK_NULL_HANDLE;
  VkViewport vp{};
  VkRect2D sc{};
  const char* seg = nullptr;   // (the GPU time's segment)
  gfx::clear::DrawData cl{};   // (Clear)
  fzr::BatchItemView iv{};     // (Item)
  const sets::Layout* l = nullptr;
  VkDescriptorSet ss[4]{};
  uint32_t offset = 0;
};
// ---- (render1-vk77, C3) A DRAW's KEPT HANDLES: a told pipeline's recipe, its made pipeline and its layout for one target's
// formats, resolved at its first draw (a pipeline not made yet is made there, counted as before: made in play / under the cover)
// and kept for the process (pipelines are never let go). A batch item keeps its own on its snapshot (BatchItemView::kept: the
// snapshot's, the render worker's). Who: the render worker alone writes and reads them ----
struct DrawKept {
  const void* id = nullptr;
  const pipes::Recipe* rc = nullptr;
  const pipes::Recipe* tw = nullptr;  // (render1-vk110: its HDR HUD twin's state, pipes::twin_of(rc), at the first twin drawn)
  uint64_t fk = 0;
  VkPipeline p = VK_NULL_HANDLE;
  // (gpu-1 piece 1) its other static blends' pipelines (Recipe::bkNoZ: a draw that writes no depth where the targets' masks follow
  // it; Recipe::bkTwin: the HDR HUD twin), resolved at their first draw (null: not yet)
  VkPipeline pNoZ = VK_NULL_HANDLE, pTw = VK_NULL_HANDLE;
  const sets::Layout* l = nullptr;
  bool failed = false;
  // (gpu-1 piece 4) its motion twin's pipeline and layout on the motion pass's formats, resolved at its first surface draw
  bool mTried = false;
  VkPipeline pM = VK_NULL_HANDLE;
  const sets::Layout* lM = nullptr;
};
std::deque<DrawKept> g_drawKept;
// (a miss) the pipeline of `rc` for formats `f` made now on this thread, or waited for; counted as the look counted it before
void count_made(uint32_t made, uint32_t failed, double ms, const Formats& f, PassCounts& n, uint64_t frameId, uint32_t index,
                const char* label);
void make_now(const pipes::Recipe* rc, const Formats& f, bool own, PassCounts& n, uint64_t frameId, uint32_t index, const char* label,
              uint64_t blend = 0) {
  const double tm0 = now_ms();
  uint32_t made = 0, failed = 0;
  ++n.texts;
  pipes::make({rc}, f, own, made, failed, blend);
  count_made(made, failed, now_ms() - tm0, f, n, frameId, index, label);
}
// (render1-vk101) pipelines made at a draw or a copy, counted: under a cover, or MADE IN PLAY (the first 16 printed)
void count_made(uint32_t made, uint32_t failed, double ms, const Formats& f, PassCounts& n, uint64_t frameId, uint32_t index,
                const char* label) {
  if (fzr::cover_holding() || fzr::layout_cover_holding()) {
    n.madeCovered += made, n.coveredMs += ms;
  } else {
    n.made += made, n.makeMs += ms;
    static uint32_t s_told = 0;
    if (s_told++ < 16)
      std::fprintf(stderr, "[vk] THE LIFT CHECK FAILURE (render1-vk155): walk: frame %llu pass %u (%s): %u pipeline(s) MADE IN PLAY in %.1f ms (formats %u colour, depth %d)\n",
                   (unsigned long long)frameId, index, label, made + failed, ms, f.count, static_cast<int>(f.depth));
  }
  n.failed += failed;
}
// `k` resolved for (id, formats), made where it is not made yet; null: never told (no recipe)
DrawKept* resolve(DrawKept* k, const void* id, const Formats& f, uint64_t fk, bool own, PassCounts& n, uint64_t frameId, uint32_t index,
                  const char* label) {
  if (k != nullptr && k->id == id && k->fk == fk && (k->p != VK_NULL_HANDLE || k->failed))
    return k;
  const pipes::Recipe* rc = id != nullptr ? pipes::recipe(id) : nullptr;
  if (rc == nullptr)
    return nullptr;
  // (gpu-1 piece 1) the told blend's pipeline, as made ahead (pipes::ahead); its layout is every blend's
  const uint64_t bk = rc->bk;
  pipes::Made m = pipes::made(*rc, f, own, bk);
  if (!m.tried) {
    make_now(rc, f, own, n, frameId, index, label, bk);
    m = pipes::made(*rc, f, own, bk);
  }
  if (k == nullptr)
    k = &g_drawKept.emplace_back();
  k->id = id, k->rc = rc, k->tw = nullptr, k->fk = fk, k->p = m.pipeline, k->l = m.layout, k->failed = m.pipeline == VK_NULL_HANDLE || (own && m.layout == nullptr);
  k->pNoZ = k->pTw = VK_NULL_HANDLE;
  k->mTried = false, k->pM = VK_NULL_HANDLE, k->lM = nullptr;
  return k;
}
// (gpu-1 piece 1) the pipeline of recipe `rc`'s static blend `bk` (made ahead; else made now, counted as a draw's)
VkPipeline variant(const pipes::Recipe& rc, uint64_t bk, const Formats& f, bool own, PassCounts& n, uint64_t frameId, uint32_t index,
                   const char* label) {
  pipes::Made m = pipes::made(rc, f, own, bk);
  if (!m.tried) {
    make_now(&rc, f, own, n, frameId, index, label, bk);
    m = pipes::made(rc, f, own, bk);
  }
  return m.pipeline;
}

// (gpu-1 piece 4) THE MOTION PASS's DRAW of a pass's draw `o` (its kept handles `k`): where the draw is a surface of the motion
// target (the old rule, the z word's motion class: fzr form_key.hpp (7); a draw with no z word: its recipe's own state), its twin's
// pipeline (made ahead with it: pipes::ahead) on the twin's layout and sets, listed for the pass's motion pass (motion_pass)
void motion_op(PassRec& r, DrawKept& k, const Op& o) {
  const pipes::Recipe& rc = *o.rc;
  bool written, colour, unblended;
  if ((o.z & 1u) != 0) {
    written = rc.depth && (o.z & 2u) != 0 && (o.z & 4u) != 0;
    colour = (o.z & fzr::form_key::kZMotionColour) != 0, unblended = (o.z & fzr::form_key::kZMotionUnblended) != 0;
  } else {
    written = rc.depth && rc.depthWrite;
    colour = (rc.att[0].mask & 7u) != 0, unblended = rc.att[0].blend == VK_FALSE;
  }
  if (!colour || (!written && !unblended))
    return;
  if (!k.mTried) {
    k.mTried = true;
    if (const pipes::Recipe* twin = rc.motion != nullptr ? pipes::recipe(rc.motion) : nullptr) {
      pipes::Made m = pipes::made(*twin, r.fm, true, twin->bk);
      if (!m.tried) {
        make_now(twin, r.fm, true, *r.n, r.frameId, r.index, "motion twin", twin->bk);
        m = pipes::made(*twin, r.fm, true, twin->bk);
      }
      k.pM = m.pipeline, k.lM = m.layout;
    }
  }
  if (k.pM == VK_NULL_HANDLE || k.lM == nullptr) {
    ++r.wc->motionNoTwin;
    return;
  }
  Op m = o;
  m.p = k.pM, m.l = k.lM, m.seg = "the motion pass";
  const sets::Layout& l = *k.lM;
  for (uint32_t s = 0; s < 4; ++s)
    m.ss[s] = VK_NULL_HANDLE;
  for (uint32_t s = 0; s < l.sets; ++s) {
    if (l.shape[s] == 0)
      continue;
    m.ss[s] = ((l.table >> s) & 1u) != 0 ? table::set(g.d, l.set[s])
                                         : sets::set_for(g.d, l, s, s == 0 ? fzr::core_vk_set() : o.iv.sets[s - 1]);
    if (m.ss[s] == VK_NULL_HANDLE) {
      ++r.wc->motionNoTwin;
      return;
    }
  }
  r.mops->push_back(m);
}
void op_class(PassRec& r, Op& o) {
  o.cls = hidden::classify(*o.rc, o.z, r.f.count, r.depth, r.stencil, o.written, o.why);
}
void put(PassRec& r, Op& o);  // (below emit: recorded now (DIRECT) or listed for record_ops)
void draw_item(void* user, const fzr::BatchItemView& v) {
  auto& r = *static_cast<PassRec*>(user);
  ++r.n->items;
  // (render1-vk77, C3) the item's kept handles (its snapshot's slot), resolved at its first draw for this target
  DrawKept* k = static_cast<DrawKept*>(*v.kept);
  if (k == nullptr || k->id != v.vkPipeline || k->fk != r.fk) {
    const uint64_t k0 = fzr::stagecpu::tsc();
    k = v.vkPipeline != nullptr ? resolve(k, v.vkPipeline, r.f, r.fk, true, *r.n, r.frameId, r.index, r.pass->label.c_str()) : nullptr;
    *v.kept = k;
    g_bc.resolveTicks += fzr::stagecpu::tsc() - k0, ++g_bc.resolves;  // (amd-5)
  }
  if (k == nullptr) {
    ++r.n->itemNoPipe;
    return;
  }
  // (render1-vk110) an HDR HUD twin: the draw's pipeline, the twin's state (fzr imm_forms.hpp)
  const pipes::Recipe* rc = !v.twin ? k->rc : k->tw != nullptr ? k->tw : (k->tw = pipes::twin_of(*k->rc));
  if (k->failed) {
    ++r.n->itemNotMade;
    return;
  }
  const sets::Layout& l = *k->l;
  // (gpu-1 piece 1) THE DRAW's STATIC BLEND picks its pipeline: the twin's, a depth-less draw's (its targets' masks follow the depth
  // write: Recipe::attNoZ), else the told one
  VkPipeline p = k->p;
  const bool noZ = rc->zMasks && (v.z & 1u) != 0 && (v.z & 4u) == 0;
  if (v.twin) {
    if (k->pTw == VK_NULL_HANDLE)
      k->pTw = variant(*k->rc, k->rc->bkTwin, r.f, true, *r.n, r.frameId, r.index, r.pass->label.c_str());
    p = k->pTw;
  } else if (noZ) {
    if (k->pNoZ == VK_NULL_HANDLE)
      k->pNoZ = variant(*k->rc, k->rc->bkNoZ, r.f, true, *r.n, r.frameId, r.index, r.pass->label.c_str());
    p = k->pNoZ;
  }
  if (p == VK_NULL_HANDLE) {
    ++r.n->itemNotMade;
    return;
  }
  Op o;
  o.kind = Op::Item, o.rc = rc, o.p = p, o.l = &l, o.iv = v, o.z = v.z, o.vp = r.vp, o.sc = r.sc;
  for (uint32_t s = 0; s < l.sets; ++s) {
    if (l.shape[s] == 0)
      continue;
    o.ss[s] = ((l.table >> s) & 1u) != 0 ? table::set(g.d, l.set[s])  // (render1-vk93: the texture table's version now)
                                          : sets::set_for(g.d, l, s, s == 0 ? fzr::core_vk_set() : v.sets[s - 1]);
    if (o.ss[s] == VK_NULL_HANDLE) {
      ++r.n->itemNoSet;
      return;
    }
  }
  o.offset = r.record * fzr::kRecordBytesVk;
  o.seg = fzr::name(static_cast<fzr::Part>(v.part));
  ++r.n->itemsDrawn;
  if (r.mops != nullptr && !v.twin)
    motion_op(r, *k, o);
  put(r, o);
}
// (render1-vk86, stage 1 rule 6) A MARKER's DRAW (fzr models.hpp view): an item drawn under its own viewport, scissor and camera
// record (render pixels; the viewport flipped as walk_pass's own, the scissor inside the target)
struct ModelsAt {
  PassRec* rec;
  uint32_t w, h;
};
void draw_model(void* user, const fzr::models::Draw& d) {
  auto& a = *static_cast<ModelsAt*>(user);
  PassRec& r = *a.rec;
  r.vp = VkViewport{d.vp[0], d.vp[1] + d.vp[3], d.vp[2], -d.vp[3], d.vp[4], d.vp[5]};
  const int32_t x0 = std::clamp(d.sc[0], 0, static_cast<int32_t>(a.w)), y0 = std::clamp(d.sc[1], 0, static_cast<int32_t>(a.h));
  const int32_t x1 = std::clamp(d.sc[2], x0, static_cast<int32_t>(a.w)), y1 = std::clamp(d.sc[3], y0, static_cast<int32_t>(a.h));
  r.sc = VkRect2D{{x0, y0}, {static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0)}};
  r.record = d.record;
  draw_item(&r, d.item);
}

// (render1-vk104) the storage buffer as a set's content (vk.hpp storage_set), made again when the buffer grows (the old one's content
// dies with it: sets.hpp forget)
uint64_t storage_set_now() noexcept {
  static VkBuffer s_at = VK_NULL_HANDLE;
  static uint64_t s_id = 0;
  if (g.storage.b != s_at) {
    s_at = g.storage.b, s_id = 0;
    if (s_at != VK_NULL_HANDLE) {
      sets::Content c;
      c.h[0] = reinterpret_cast<uint64_t>(s_at);
      s_id = sets::id_of(c);
    }
  }
  return s_id;
}
// the frame's data where the draws read it: the GX buffers' frame regions, the storage and the records (each grown as needed)
void write_frame_data(const gfx::detail::FramePacket& frame, const uint8_t* uniforms) {
  gxbuf::write_frame(frame.verts.data(), frame.verts.size(), frame.indices.data(), frame.indices.size());
  const auto put = [](Buf& b, VkDeviceSize& cap, const ByteBuffer& from, const uint8_t* instead) {
    const VkDeviceSize n = std::max<VkDeviceSize>(from.size(), 256);
    if (n > cap) {
      if (b.p != nullptr)
        retire([old = b]() mutable { destroy(g.d, old); });  // (a frame in flight may read it)
      cap = std::max<VkDeviceSize>(n, cap * 2);
      b = mapped_buffer(g.d, cap, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    }
    upload::write(b.b, 0, instead != nullptr ? instead : from.data(), from.size());  // (render1-vk13: staged, copied at this frame's head)
  };
  put(g.storage, g.storageCap, frame.storage, nullptr);
  put(g.records, g.recordsCap, frame.uniforms, uniforms);
}

// ---- (render1-vk13) THE EFB CLEAR's DRAW (gfx/clear.hpp: a clear of a rectangle, or of the colour / the alpha alone): our own
// small text, one pipeline a target's formats (every state dynamic): a full-target triangle at the clear's
// depth (the viewport's), in its rectangle (the scissor), the colour (a push constant) into the scene colour by its write mask,
// zero into the targets that clear with the depth, the depth written when it clears it, a stencil beside the depth zeroed ----
// (render1-vk54) its viewport and scissor worked out where the walk resolves the pass (clear_view): the draws after it are drawn
// under them until the pass sets its own
void clear_view(const gfx::clear::DrawData& cl, uint32_t w, uint32_t h, VkViewport& vp, VkRect2D& r) {
  vp = VkViewport{0, static_cast<float>(h), static_cast<float>(w), -static_cast<float>(h), cl.depth, cl.depth};
  const int32_t x0 = std::clamp(cl.rect.x, 0, static_cast<int32_t>(w)), y0 = std::clamp(cl.rect.y, 0, static_cast<int32_t>(h));
  const int32_t x1 = std::clamp(cl.rect.x + cl.rect.width, x0, static_cast<int32_t>(w)), y1 = std::clamp(cl.rect.y + cl.rect.height, y0, static_cast<int32_t>(h));
  r = VkRect2D{{x0, y0}, {static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0)}};
}
bool draw_clear(VkCommandBuffer cb, const gfx::detail::RenderPass& pass, const Formats& f, bool depthTarget, bool stencilTarget,
                const gfx::clear::DrawData& cl, const VkViewport& vp, const VkRect2D& r) {
  // (gpu-1 piece 1) the clear's blend (off) and write masks are its pipeline's own: one a mask variant (pipes::clear_blends, told
  // ahead with the target's formats: render1-vk25)
  pipes::Att at[4];
  for (uint32_t i = 0; i < f.count && i < 4; ++i)
    at[i].blend = VK_FALSE, at[i].mask = i == 0 ? (cl.clearColor ? VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT : 0u) |
                                                      (cl.clearAlpha ? VK_COLOR_COMPONENT_A_BIT : 0u)
                                                : cl.clearDepth && clears_with_depth(pass.colorAttachments[i].semantic) ? 0xFu : 0u;
  const pipes::Clear c = f.count != 0 ? pipes::clear(f, pipes::blend_key(at, std::min<uint32_t>(f.count, 4))) : pipes::Clear{};
  if (c.pipeline == VK_NULL_HANDLE)
    return false;
  vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, c.pipeline);
  const float color[4] = {static_cast<float>(cl.color.r), static_cast<float>(cl.color.g), static_cast<float>(cl.color.b),
                          static_cast<float>(cl.color.a)};
  vkCmdPushConstants(cb, c.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16, color);
  vkCmdSetCullMode(cb, VK_CULL_MODE_NONE);
  vkCmdSetPrimitiveTopology(cb, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
  vkCmdSetDepthBiasEnable(cb, VK_FALSE);
  vkCmdSetDepthTestEnable(cb, depthTarget ? VK_TRUE : VK_FALSE);
  vkCmdSetDepthWriteEnable(cb, depthTarget && cl.clearDepth ? VK_TRUE : VK_FALSE);
  vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_ALWAYS);
  vkCmdSetStencilTestEnable(cb, stencilTarget ? VK_TRUE : VK_FALSE);
  vkCmdSetStencilOp(cb, VK_STENCIL_FACE_FRONT_AND_BACK, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_ZERO, VK_STENCIL_OP_ZERO,
                    VK_COMPARE_OP_ALWAYS);
  vkCmdSetViewportWithCount(cb, 1, &vp);
  vkCmdSetScissorWithCount(cb, 1, &r);
  vkCmdDraw(cb, 3, 1, 0, 0);
  vkCmdSetStencilOp(cb, VK_STENCIL_FACE_FRONT_AND_BACK, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_COMPARE_OP_ALWAYS);
  return true;
}

// ---- (render1-vk54) THE PASS's DRAWS RECORDED (hidden.hpp): `how` Normal as the game draws it; Depth the First class's depth
// alone (no colour written); Equal its colour where its depth is the nearest (compare EQUAL, no depth written) ----
// (gpu-1 piece 4) Motion: the motion pass's draw on its twin (motion_pass): the draw's own state over the pass's final depth, never
// written; a draw that wrote its depth there passes where it is as near as that depth or nearer (2 units of bias toward the viewer:
// its twin's vertex stage is not its colour text's one SPIR-V); its clears clear the motion alone
enum class How : uint8_t { Normal, Depth, Equal, Motion };
bool motion_clear(VkCommandBuffer cb, const Formats& f, const VkViewport& vp, const VkRect2D& r);
// (render1-vk61, step 3 (b): THE PER-DRAW COST) THE DRAW STATE KEPT: what the command buffer holds now (every pipeline of the walk has
// these states dynamic: vk_core.inl's dynAll), so a draw records only what differs from what the draw before it left: every draw
// draws under exactly the state it drew under before (the same picture by construction). Nothing is kept across an EFB clear
// (draw_clear records its own pipeline and state) or a pass's start. (render1-vk70, with vk53's recorded pieces) A pass's draws lie
// inside ONE recorded piece (walk_pass's live points come after its vkCmdEndRendering, the frame's between passes), and its Emit
// starts unknown after set_state at the pass's start inside that same command buffer: a piece run again for a picture between
// starts from the state it was recorded from, nothing kept crosses a piece's edge
struct Dyn {
  VkCullModeFlags cull = 0;
  VkFrontFace front = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkBool32 biasOn = VK_FALSE, test = VK_FALSE, write = VK_FALSE, stencil = VK_FALSE;
  float bias[3] = {0, 0, 0};
  VkCompareOp compare = VK_COMPARE_OP_ALWAYS;
  VkStencilOp stencilPass = VK_STENCIL_OP_KEEP;
  float bc[4] = {0, 0, 0, 0};
};
struct Emit {
  VkViewport vp{};
  VkRect2D sc{};
  // (render1-vk61) the state kept (above); `known` false: none
  bool known = false;
  VkPipeline pipe = VK_NULL_HANDLE;
  VkPipelineLayout setLayout = VK_NULL_HANDLE;  // (the items' sets: bound with it; null: none kept)
  VkDescriptorSet sets[4]{};
  uint32_t offset0 = 0;
  Dyn d;
  VkDeviceSize ibAt = ~VkDeviceSize{0};
  VkIndexType ibType = VK_INDEX_TYPE_MAX_ENUM;
};
void emit(PassRec& r, Emit& e, const gfx::detail::RenderPass& pass, const Op& o, How how, hidden::Cls cls, hidden::Why why) {
  VkCommandBuffer cb = r.cb;
  if (std::memcmp(&o.vp, &e.vp, sizeof e.vp) != 0)
    vkCmdSetViewportWithCount(cb, 1, &o.vp), e.vp = o.vp;
  if (std::memcmp(&o.sc, &e.sc, sizeof e.sc) != 0)
    vkCmdSetScissorWithCount(cb, 1, &o.sc), e.sc = o.sc;
  if (r.st != nullptr)
    seg_to(r, how == How::Depth ? "(the depth first)" : o.seg), seg_draw(r, o.kind == Op::Clear ? VK_NULL_HANDLE : o.p);
  if (o.kind == Op::Clear && how == How::Motion) {
    if (motion_clear(cb, r.f, o.vp, o.sc))
      ++r.wc->motionClears;
    e.known = false, e.setLayout = VK_NULL_HANDLE, e.ibAt = ~VkDeviceSize{0};
    e.vp = o.vp, e.sc = o.sc;
    return;
  }
  if (o.kind == Op::Clear) {
    if (draw_clear(cb, pass, r.f, r.depth, r.stencil, o.cl, o.vp, o.sc))
      ++r.n->gxClearsDrawn;
    e.known = false, e.setLayout = VK_NULL_HANDLE, e.ibAt = ~VkDeviceSize{0};  // (render1-vk61: its own state recorded)
    e.vp = o.vp, e.sc = o.sc;
    return;
  }
  const pipes::Recipe& rc = *o.rc;
  // (render1-vk61) the state kept: each command recorded only where it changes what the command buffer holds (Emit, Dyn)
  uint32_t& kept = r.n->stateKept;
  uint32_t& set = r.n->stateSet;
  // (gpu-1 piece 1) the draw's pipeline holds its static blend (draw_item chose it); the depth first's depth-only draws (an instrument,
  // AURORA_VK_DEPTH_FIRST: hidden.hpp) take the told one with no colour written, made here at its first such draw
  VkPipeline pipe = o.p;
  if (how == How::Depth && r.f.count != 0) {
    pipes::Att at[4];
    for (uint32_t i = 0; i < r.f.count && i < 4; ++i)
      at[i] = pipes::Att{.blend = VK_FALSE, .mask = 0};
    pipe = variant(rc, pipes::blend_key(at, std::min<uint32_t>(r.f.count, 4)), r.f, true, *r.n, r.frameId, r.index, r.pass->label.c_str());
    if (pipe == VK_NULL_HANDLE) {
      ++r.n->itemNotMade;
      return;
    }
  }
  if (!e.known || e.pipe != pipe) {
    static std::unordered_set<VkPipeline> s_boundEver;  // (lost-1: the render worker's walk alone)
    const bool first = s_boundEver.insert(pipe).second;
    const uint64_t k0 = first ? fzr::stagecpu::tsc() : 0;
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe), e.pipe = pipe, ++set;
    if (first)
      ++r.n->firstBound, ++g_bc.firstBinds, g_bc.firstBindTicks += fzr::stagecpu::tsc() - k0;  // (amd-5: its time)
  }
  else
    ++kept;
  {
    const sets::Layout& l = *o.l;
    const bool same = e.setLayout == l.layout;
    for (uint32_t s = 0; s < l.sets; ++s) {
      if (o.ss[s] == VK_NULL_HANDLE)
        continue;
      if (same && e.sets[s] == o.ss[s] && (s != 0 || l.dynamic == 0 || e.offset0 == o.offset)) {
        ++kept;
        continue;
      }
      vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, l.layout, s, 1, &o.ss[s], s == 0 ? l.dynamic : 0, s == 0 ? &o.offset : nullptr);
      ++set, ++r.binds;
    }
    if (!same)
      std::fill(std::begin(e.sets), std::end(e.sets), VK_NULL_HANDLE);
    for (uint32_t s = 0; s < l.sets && s < 4; ++s)
      if (o.ss[s] != VK_NULL_HANDLE)
        e.sets[s] = o.ss[s];
    e.setLayout = l.layout, e.offset0 = o.offset;
  }
  // the draw's dynamic state: the recipe's (pipes::set_draw_state), its z word's (pipes::set_draw_z), the depth first's overrides,
  // the identity blend's (render1-vk61), the blend constant
  Dyn d;
  {
    const pipes::DrawZ dz = pipes::draw_z(rc, o.z);
    const bool zw = (o.z & 1u) != 0;
    const uint32_t zc = o.z >> 8 & 3u;
    d.cull = !zw ? rc.cull : zc == 1 ? VK_CULL_MODE_FRONT_BIT : zc == 2 ? VK_CULL_MODE_BACK_BIT : zc == 3 ? VK_CULL_MODE_FRONT_AND_BACK : VK_CULL_MODE_NONE;
    d.front = rc.front, d.topology = rc.topology;
    d.biasOn = rc.bias != 0 || rc.slope != 0 ? VK_TRUE : VK_FALSE;
    d.bias[0] = rc.bias, d.bias[1] = rc.clamp, d.bias[2] = rc.slope;
    const bool test = !zw ? r.depth && rc.depth : r.depth && dz.depth;
    d.test = test ? VK_TRUE : VK_FALSE;
    d.write = (!zw ? r.depth && rc.depthWrite : test && dz.depthWrite) ? VK_TRUE : VK_FALSE;
    d.compare = !zw ? rc.compare : dz.compare;
    d.stencil = VK_FALSE, d.stencilPass = VK_STENCIL_OP_KEEP;  // (gpu-1 piece 5: no draw marks a stencil: the alpha marks are deleted)
    if (how == How::Equal)
      d.compare = VK_COMPARE_OP_EQUAL, d.write = VK_FALSE;
    if (how == How::Motion) {
      if (d.write) {
        d.compare = gx::UseReversedZ ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_LESS_OR_EQUAL;
        d.biasOn = VK_TRUE, d.bias[0] += gx::UseReversedZ ? 2.f : -2.f;
      }
      d.write = VK_FALSE, d.stencil = VK_FALSE, d.stencilPass = VK_STENCIL_OP_KEEP;
    }
    const uint32_t da = o.iv.dstAlpha;
    d.bc[3] = da != UINT32_MAX ? static_cast<float>(da) / 255.f : 0.f;
  }
  const Dyn& k = e.d;
  const bool all = !e.known;
  const auto put_if = [&](bool differ, auto&& fn) {
    if (all || differ)
      fn(), ++set;
    else
      ++kept;
  };
  put_if(k.cull != d.cull, [&] { vkCmdSetCullMode(cb, d.cull); });
  put_if(k.front != d.front, [&] { vkCmdSetFrontFace(cb, d.front); });
  put_if(k.topology != d.topology, [&] { vkCmdSetPrimitiveTopology(cb, d.topology); });
  put_if(k.biasOn != d.biasOn, [&] { vkCmdSetDepthBiasEnable(cb, d.biasOn); });
  put_if(std::memcmp(k.bias, d.bias, sizeof d.bias) != 0, [&] { vkCmdSetDepthBias(cb, d.bias[0], d.bias[1], d.bias[2]); });
  put_if(k.test != d.test, [&] { vkCmdSetDepthTestEnable(cb, d.test); });
  put_if(k.write != d.write, [&] { vkCmdSetDepthWriteEnable(cb, d.write); });
  put_if(k.compare != d.compare, [&] { vkCmdSetDepthCompareOp(cb, d.compare); });
  put_if(k.stencil != d.stencil, [&] { vkCmdSetStencilTestEnable(cb, d.stencil); });
  put_if(k.stencilPass != d.stencilPass, [&] {
    vkCmdSetStencilOp(cb, VK_STENCIL_FACE_FRONT_AND_BACK, VK_STENCIL_OP_KEEP, d.stencilPass, VK_STENCIL_OP_KEEP, VK_COMPARE_OP_ALWAYS);
  });
  put_if(std::memcmp(k.bc, d.bc, sizeof d.bc) != 0, [&] { vkCmdSetBlendConstants(cb, d.bc); });
  e.d = d;
  e.known = true;
  ++r.n->drawsRecorded;
  const bool counted = hidden::draw_begin(r.count, cb, cls, why, how == How::Depth);
  {
    const auto& v = o.iv;
    if (v.subs != nullptr) {  // (render1-vk96: one draw of several meshes: ONE indirect draw of its sub-draws, both buffers at 0)
      const VkDeviceSize at = ind::put(v.subs, v.nSubs, r.tinyOne);
      if (at == UINT64_MAX) {
        ++r.n->itemNoIndirect;
      } else {
        put_if(e.ibAt != 0 || e.ibType != VK_INDEX_TYPE_UINT16, [&] { vkCmdBindIndexBuffer(cb, gxbuf::indices(), 0, VK_INDEX_TYPE_UINT16); });
        e.ibAt = 0, e.ibType = VK_INDEX_TYPE_UINT16;
        if (r.st != nullptr)
          for (uint32_t i = 0; i < v.nSubs; ++i)
            r.verts += uint64_t{v.subs[i].count} * v.subs[i].instances;
        vkCmdDrawIndexedIndirect(cb, ind::g_buf.b, at, v.nSubs, sizeof(fzr::BatchSub));
      }
      if (counted)
        hidden::draw_end(r.count, cb);
      return;
    }
    const uint32_t cnt = r.tinyOne ? std::min<uint32_t>(v.count, 3) : v.count, ins = r.tinyOne ? std::min<uint32_t>(v.instances, 1) : v.instances;
    if (r.st != nullptr)
      r.verts += uint64_t{cnt} * ins;
    if (v.indexed) {
      const VkIndexType it = v.index32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
      put_if(e.ibAt != v.idxAt || e.ibType != it, [&] { vkCmdBindIndexBuffer(cb, gxbuf::indices(), v.idxAt, it); });
      e.ibAt = v.idxAt, e.ibType = it;
      vkCmdDrawIndexed(cb, cnt, ins, v.firstIndex, v.baseVertex, v.firstSlot);
    } else {
      vkCmdDraw(cb, cnt, ins, v.firstIndex, v.firstSlot);
    }
  }
  if (counted)
    hidden::draw_end(r.count, cb);
}
// (render1-vk96, AURORA_PART_STATS) the batch phase's recording: the items' emit, ms in all (the rest of the phase: their resolve)
bool g_itemClock = false;
double g_itemEmitMs = 0;
void put(PassRec& r, Op& o) {
  if (r.direct) {
    const double t0 = g_itemClock && o.kind == Op::Item ? now_ms() : 0;
    const uint64_t k0 = fzr::stagecpu::tsc();
    emit(r, *r.em, *r.pass, o, How::Normal, o.cls, o.why);
    g_bc.emitTicks += fzr::stagecpu::tsc() - k0, ++g_bc.emits;  // (amd-5)
    if (t0 != 0)
      g_itemEmitMs += now_ms() - t0;
    return;
  }
  if (o.kind != Op::Clear)
    op_class(r, o);
  r.ops->push_back(o);
}
bool depth_first_of(hidden::Cls c, uint32_t mode) {
  return c == hidden::Cls::First || (mode >= 2 && c == hidden::Cls::AlphaWrite);
}
// the pass's resolved draws: in the game's order, or (a depth target, AURORA_VK_DEPTH_FIRST on) group by group: the group's
// depth-first draws' depth (grouped by pipeline: any order gives the same nearest depth), then the group in the game's order
void record_ops(Walk& wk, PassRec& r, const gfx::detail::RenderPass& pass) {
  if (r.direct)
    return;  // (each draw recorded as it was resolved)
  std::vector<Op>& ops = wk.ops;
  Emit e;
  e.vp = r.vp0, e.sc = r.sc0;
  const uint32_t mode = r.depth ? hidden::mode() : 0;
  if (mode == 0 && r.count == nullptr && !hidden::sort_test()) {
    for (const Op& o : ops)
      emit(r, e, pass, o, How::Normal, o.cls, o.why);
    return;
  }
  const uint32_t n = static_cast<uint32_t>(ops.size());
  wk.cls.resize(n), wk.written.resize(n), wk.why.resize(n);
  for (uint32_t i = 0; i < n; ++i)
    wk.cls[i] = ops[i].kind == Op::Clear ? hidden::Cls::Barrier : ops[i].cls, wk.written[i] = ops[i].written, wk.why[i] = ops[i].why;
  hidden::settle(wk.cls.data(), wk.written.data(), n, wk.why.data());
  if (mode == 0 && hidden::sort_test()) {  // (render1-vk61: the measurement above; the picture not the game's)
    std::vector<uint32_t> order(n);
    for (uint32_t i = 0; i < n; ++i)
      order[i] = i;
    for (uint32_t a = 0; a < n;) {
      uint32_t b = a;
      while (b < n && wk.cls[b] == hidden::Cls::First)
        ++b;
      if (b - a >= 2)
        std::stable_sort(order.begin() + a, order.begin() + b, [&ops](uint32_t x, uint32_t y) {
          const Op& p = ops[x];
          const Op& q = ops[y];
          return std::tie(p.p, p.ss[1], p.ss[2], p.ss[3]) < std::tie(q.p, q.ss[1], q.ss[2], q.ss[3]);
        });
      a = b > a ? b : a + 1;
    }
    for (const uint32_t i : order)
      emit(r, e, pass, ops[i], How::Normal, wk.cls[i], wk.why[i]);
    return;
  }
  if (mode == 0) {  // (the count alone: the game's order, each draw counted by its settled class)
    for (uint32_t i = 0; i < n; ++i)
      emit(r, e, pass, ops[i], How::Normal, wk.cls[i], wk.why[i]);
    return;
  }
  for (uint32_t a = 0; a < n;) {
    uint32_t b = a;
    wk.firsts.clear();
    while (b < n && wk.cls[b] != hidden::Cls::Barrier) {
      if (depth_first_of(wk.cls[b], mode))
        wk.firsts.push_back(b);
      ++b;
    }
    if (!wk.firsts.empty()) {
      std::stable_sort(wk.firsts.begin(), wk.firsts.end(), [&ops](uint32_t x, uint32_t y) { return ops[x].p < ops[y].p; });
      for (const uint32_t i : wk.firsts)
        emit(r, e, pass, ops[i], How::Depth, wk.cls[i], wk.why[i]);
      ++wk.c.groups, wk.c.firstDraws += static_cast<uint32_t>(wk.firsts.size());
    }
    for (uint32_t i = a; i < b; ++i)
      emit(r, e, pass, ops[i], !wk.firsts.empty() && depth_first_of(wk.cls[i], mode) ? How::Equal : How::Normal, wk.cls[i], wk.why[i]);
    if (b < n)
      emit(r, e, pass, ops[b], How::Normal, wk.cls[b], wk.why[b]), ++wk.c.barriers;
    a = b + 1;
  }
}

// (gpu-1 piece 4) A CLEAR OF THE MOTION TARGET ALONE (the motion pass's replay of its pass's clears that clear the depth: the motion
// target cleared with the depth, gfx clears_with_depth): no motion where the depth was cleared; the depth left as it is
bool motion_clear(VkCommandBuffer cb, const Formats& f, const VkViewport& vp, const VkRect2D& r) {
  pipes::Att at[1];
  at[0].blend = VK_FALSE, at[0].mask = 0xFu;
  const pipes::Clear c = pipes::clear(f, pipes::blend_key(at, 1));  // (told ahead with the twins' formats: pipes::ahead clear_blends)
  if (c.pipeline == VK_NULL_HANDLE)
    return false;
  vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, c.pipeline);
  const float zero[4] = {0.f, 0.f, 0.f, 0.f};
  vkCmdPushConstants(cb, c.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16, zero);
  vkCmdSetCullMode(cb, VK_CULL_MODE_NONE);
  vkCmdSetPrimitiveTopology(cb, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
  vkCmdSetDepthBiasEnable(cb, VK_FALSE);
  vkCmdSetDepthTestEnable(cb, VK_FALSE);
  vkCmdSetDepthWriteEnable(cb, VK_FALSE);
  vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_ALWAYS);
  vkCmdSetStencilTestEnable(cb, VK_FALSE);
  vkCmdSetViewportWithCount(cb, 1, &vp);
  vkCmdSetScissorWithCount(cb, 1, &r);
  vkCmdDraw(cb, 3, 1, 0, 0);
  return true;
}
// (gpu-1 piece 4) every attachment write before it seen by every attachment access after it (the motion pass reads the depth its
// colour pass wrote; the next pass writes the depth the motion pass read; the motion target's passes one after another)
void attachments_settle(VkCommandBuffer cb) {
  VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
  mb.srcStageMask = mb.dstStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT |
                                      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
  mb.srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
  mb.dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                     VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
  VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
  di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
  vkCmdPipelineBarrier2(cb, &di);
}
// (gpu-1 piece 4) THE MOTION PASS of an EFB pass (Motion Blur's motion target kept): after the colour pass, the motion target alone
// (cleared where the pass clears its depth, else as it was) over the pass's depth (loaded, never written): the pass's surface draws
// on their twins and its depth clears, in the pass's order (rec.mops). The same picture's motion as the old second target's: a
// surface's motion where it is the nearest drawn, blended in by its share; recorded in the pass's piece (a picture between runs it
// again with its own patched records)
void motion_pass(Walk& wk, PassRec& rec, const gfx::detail::RenderPass& pass, Target& mt, Target& depth, uint32_t w, uint32_t h) {
  VkCommandBuffer cb = rec.cb;
  attachments_settle(cb);
  if (mt.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
    const Move mv{mt.img.i, mt.aspect, mt.layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    barriers(cb, &mv, 1);
    mt.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  }
  VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  ca.imageView = mt.img.v, ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  ca.loadOp = pass.hasDepth && pass.clearDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
  ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  ca.clearValue.color = {{0.f, 0.f, 0.f, 0.f}};
  VkRenderingAttachmentInfo dsa{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  dsa.imageView = depth.img.v, dsa.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
  dsa.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, dsa.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
  ri.renderArea = {{0, 0}, {w, h}}, ri.layerCount = 1;
  ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca;
  ri.pDepthAttachment = &dsa;
  if (has_stencil(rec.fm.depth))
    ri.pStencilAttachment = &dsa;
  vkCmdBeginRendering(cb, &ri);
  set_state(g.d, cb, w, h, 1);
  vkCmdSetViewportWithCount(cb, 1, &rec.vp0);
  vkCmdSetScissorWithCount(cb, 1, &rec.sc0);
  PassRec mr;
  mr.cb = cb, mr.f = rec.fm, mr.depth = true, mr.stencil = false, mr.n = rec.n, mr.wc = rec.wc;
  mr.st = rec.st, mr.passKey = rec.passKey, mr.tinyOne = rec.tinyOne, mr.fk = pipes::formats_key(rec.fm), mr.frameId = rec.frameId;
  mr.index = rec.index, mr.pass = rec.pass, mr.direct = true;
  Emit e;
  e.vp = rec.vp0, e.sc = rec.sc0;
  for (const Op& o : wk.mops) {
    emit(mr, e, pass, o, How::Motion, o.cls, o.why);
    if (o.kind == Op::Item)
      ++wk.c.motionDraws;
  }
  vkCmdEndRendering(cb);
  if (mr.st != nullptr) {
    if (mr.seg == nullptr)
      mr.seg = "the motion pass (no draws: load / store)";
    seg_close(mr);
  }
  attachments_settle(cb);
  ++wk.c.motionPasses;
}

// (render1-vk148) THE PASSES LEFT OUT of a frame, named: a frame that leaves out more than 2 says which (their labels, why: not sealed,
// or nothing reads them: an offscreen pass with no copy out of it, an empty EFB pass before a task), its first 24 such frames
std::string g_leftNames;
uint32_t g_leftSaid = 0;
void left_note(const gfx::detail::RenderPass& pass) {
  if (g_leftNames.size() < 600)
    g_leftNames += (g_leftNames.empty() ? "" : "; ") + pass.label + (pass.sealed ? " (nothing reads it)" : " (not sealed)");
}
void left_say(uint64_t frameId, uint32_t left, uint32_t passes) {
  if (left > 2 && g_leftSaid < 24) {
    ++g_leftSaid;
    std::fprintf(stderr, "[vk] (render1-vk148) frame %llu: passes left out %u of %u: %s\n", (unsigned long long)frameId, left, passes,
                 g_leftNames.c_str());
  }
  g_leftNames.clear();
}
// (amd-5) AURORA_VK_TRY slowbatch=N: N ms of a true walk's batch phase slept (a test of a slow PC's walk; 0: off)
uint32_t slow_batch_ms() noexcept {
  static const uint32_t ms = vk_try("slowbatch") ? static_cast<uint32_t>(std::min<uint64_t>(vk_try_value("slowbatch"), 10000)) : 0;
  return ms;
}
void walk_pass(Walk& wk, const gfx::detail::RenderPass& pass, uint32_t index) {
  using namespace gfx::detail;
  ++wk.c.passes;
  struct PassNamed {  // (amd-6, AURORA_VK_TRY lifecheck: the pass its findings name)
    PassNamed(uint32_t i, const char* l) { lifecheck::pass_now(static_cast<int32_t>(i), l); }
    ~PassNamed() { lifecheck::pass_now(-1, nullptr); }
  } named{index, pass.label.c_str()};
  if (!pass.sealed || pass.discardable) {
    ++wk.c.passesLeft;
    left_note(pass);
    return;
  }
  if (pass.colorAttachmentCount == 0) {  // (a depth-only pass: the real shadows' map; not yet)
    ++wk.c.depthOnly;
    return;
  }
  const uint64_t frameId = wk.frame->frameId;
  PassCounts& n = wk.c.n;
  // ---- the target: the pass's own views' images ----
  Formats f;
  f.count = std::min<uint32_t>(pass.colorAttachmentCount, 4);
  for (uint32_t i = 0; i < f.count; ++i)
    f.color[i] = format_of_wgpu(static_cast<uint32_t>(pass.colorAttachments[i].format));
  f.depth = pass.depthStencilView ? format_of_wgpu(static_cast<uint32_t>(pass.depthStencilFormat)) : VK_FORMAT_UNDEFINED;
  const uint32_t w = pass.colorAttachments[0].size.width, h = pass.colorAttachments[0].size.height, samples = std::max(pass.msaaSamples, 1u);
  f.samples = samples;  // (gpu-1 piece 1: the pipelines' own sample count)
  Target* colors[4]{};
  Target* resolves[4]{};
  // (render1-vk79, D2) an EFB pass resolves its MSAA colour at its end only when that resolve is read: by its copies (a colour
  // copy, the display copy, its cells), by the post just after it (the motion blur, the HDR HUD's place: EfbView::resolved)
  const bool efbPass = screen::g_frameBuffer.view && pass.colorAttachments[0].view.Get() == screen::g_frameBuffer.view.Get();
  const bool resolveRead = !efbPass || gx::copy_vk::reads_colour(pass) || wk.postNext;
  for (uint32_t i = 0; i < f.count; ++i) {
    const auto& a = pass.colorAttachments[i];
    colors[i] = target_for(a.view.Get(), f.color[i], a.size.width, a.size.height, samples, false, frameId);
    if (colors[i] == nullptr) {
      std::fprintf(stderr, "[vk] walk: pass %u (%s) colour target %u: no view or no format the backend maps (%d): left out\n", index,
                   pass.label.c_str(), i, static_cast<int>(a.format));
      ++wk.c.passesLeft;
      return;
    }
    if (samples > 1 && a.resolveView && !resolveRead)
      ++wk.c.resolvesLeft;
    else if (samples > 1 && a.resolveView)
      resolves[i] = target_for(a.resolveView.Get(), f.color[i], a.size.width, a.size.height, 1, false, frameId), ++wk.c.resolves;
  }
  Target* depth = f.depth != VK_FORMAT_UNDEFINED ? target_for(pass.depthStencilView.Get(), f.depth, w, h, samples, true, frameId) : nullptr;
  if (depth == nullptr)
    f.depth = VK_FORMAT_UNDEFINED;
  const uint64_t targetKey = pass.target_layout().key;
  double tp = now_ms();
  const auto lap = [&wk, &tp](Phase p) {
    const double n = now_ms();
    wk.ph[p] += n - tp, tp = n;
  };
  // ---- the rendering ----
  VkCommandBuffer cb = wk.cb;
  {
    // (render1-vk79, D5) every target's change into its attachment layout in one barrier
    Move moves[9];
    uint32_t nm = 0;
    const auto add = [&](Target& t, VkImageLayout l) {
      if (t.layout != l)
        moves[nm++] = {t.img.i, t.aspect, t.layout, l}, t.layout = l;
    };
    for (uint32_t i = 0; i < f.count; ++i) {
      add(*colors[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
      if (resolves[i] != nullptr)
        add(*resolves[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
    if (depth != nullptr)
      add(*depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    barriers(cb, moves, nm);
  }
  VkRenderingAttachmentInfo ca[4];
  for (uint32_t i = 0; i < f.count; ++i) {
    const auto& a = pass.colorAttachments[i];
    ca[i] = VkRenderingAttachmentInfo{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    ca[i].imageView = colors[i]->img.v, ca[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca[i].loadOp = load_of(a.loadOp, a.clear), ca[i].storeOp = store_of(a.storeOp);
    ca[i].clearValue.color = {{a.clearValue.x(), a.clearValue.y(), a.clearValue.z(), a.clearValue.w()}};
    if (resolves[i] != nullptr) {
      ca[i].resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT, ca[i].resolveImageView = resolves[i]->img.v;
      ca[i].resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
  }
  VkRenderingAttachmentInfo dsa{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, sa{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
  ri.renderArea = {{0, 0}, {w, h}}, ri.layerCount = 1;
  ri.colorAttachmentCount = f.count, ri.pColorAttachments = ca;
  if (depth != nullptr) {
    dsa.imageView = depth->img.v, dsa.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    dsa.loadOp = pass.hasDepth ? load_of(pass.depthLoadOp, pass.clearDepth) : VK_ATTACHMENT_LOAD_OP_LOAD;
    dsa.storeOp = pass.hasDepth ? store_of(pass.depthStoreOp) : VK_ATTACHMENT_STORE_OP_STORE;
    dsa.clearValue.depthStencil = {pass.clearDepthValue, 0};
    ri.pDepthAttachment = &dsa;
    if (has_stencil(f.depth)) {
      sa = dsa;  // (the stencil beside the depth (the alpha marks') lives and clears with it, as Dawn's)
      if (pass.depthStencilFormat != gpu::TextureFormat::Depth32FloatStencil8 && pass.hasStencil)
        sa.loadOp = load_of(pass.stencilLoadOp, false), sa.storeOp = store_of(pass.stencilStoreOp), sa.clearValue.depthStencil = {0, pass.stencilClearValue};
      else
        sa.clearValue.depthStencil = {0, 0};
      ri.pStencilAttachment = &sa;
    }
  }
  vkCmdBeginRendering(cb, &ri);
  set_state(g.d, cb, w, h, f.count);  // (every dynamic state once, the blend's for every colour target; the draws set theirs)
  // (render1-vk54) the viewports and scissors as the draws are resolved: each draw carries the ones it is drawn under (an EFB
  // clear's own stay until the pass sets its next, as before); AURORA_VK_TINY: scaled into a 16 x 9 corner (an instrument)
  const bool tiny = hidden::tiny() && depth != nullptr;
  const float tx = tiny ? 16.f / static_cast<float>(w) : 1.f, ty = tiny ? 9.f / static_cast<float>(h) : 1.f;
  PassRec rec;
  const auto viewport = [&](float x, float y, float vw, float vh, float zn, float zf) {
    rec.vp = VkViewport{x * tx, (y + vh) * ty, vw * tx, -vh * ty, zn, zf};  // (the texts' clip space has y up, as the GX projections write it, Vulkan's down: flipped)
  };
  const auto scissor = [&](int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    if (tiny)
      x0 = static_cast<int32_t>(x0 * tx), y0 = static_cast<int32_t>(y0 * ty), x1 = static_cast<int32_t>(std::ceil(x1 * tx)),
      y1 = static_cast<int32_t>(std::ceil(y1 * ty));
    rec.sc = VkRect2D{{x0, y0}, {static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0)}};
  };
  viewport(0, 0, static_cast<float>(w), static_cast<float>(h), 0, 1);
  scissor(0, 0, static_cast<int32_t>(w), static_cast<int32_t>(h));
  vkCmdSetViewportWithCount(cb, 1, &rec.vp);
  vkCmdSetScissorWithCount(cb, 1, &rec.sc);
  rec.vp0 = rec.vp, rec.sc0 = rec.sc;
  rec.tinyOne = tiny && hidden::tiny_one();
  rec.cb = cb, rec.f = f, rec.depth = depth != nullptr, rec.stencil = depth != nullptr && has_stencil(f.depth), rec.n = &n;
  rec.fk = pipes::formats_key(f), rec.frameId = frameId, rec.index = index;
  const bool intoEfb = screen::g_frameBuffer.view && pass.colorAttachments[0].view.Get() == screen::g_frameBuffer.view.Get();
  if (wk.st != nullptr || (wk.count != nullptr && depth != nullptr)) {
    rec.passKey = pass_key(pass, intoEfb, w, h, samples);
    if (gpu_passes::by_place())
      rec.passKey = "#" + std::to_string(wk.c.passesDrawn) + " " + rec.passKey;
  }
  if (wk.st != nullptr)
    rec.st = wk.st, gpu_passes::pass(wk.st, rec.passKey);
  if (wk.count != nullptr && depth != nullptr)
    rec.count = wk.count, hidden::count_pass(wk.count, rec.passKey, static_cast<uint64_t>(w) * h);
  wk.ops.clear();
  rec.ops = &wk.ops;
  rec.wc = &wk.c;
  // (gpu-1 piece 4) THE MOTION PASS of an EFB pass while Motion Blur's motion target is kept (its own target, the scene's samples)
  Target* motionT = nullptr;
  if (intoEfb && depth != nullptr && f.count == 1 && screen::g_graphicsConfig.motion && !screen::g_graphicsConfig.gbuffer &&
      screen::g_motionBuffer.view) {
    Formats fm;
    fm.count = 1, fm.color[0] = format_of_wgpu(static_cast<uint32_t>(screen::MotionOnlyFormat)), fm.depth = f.depth, fm.samples = samples;
    motionT = target_for(screen::g_motionBuffer.view.Get(), fm.color[0], w, h, samples, false, frameId);
    if (motionT != nullptr)
      wk.mops.clear(), rec.mops = &wk.mops, rec.fm = fm;
  }
  Emit em;
  em.vp = rec.vp0, em.sc = rec.sc0;
  rec.em = &em, rec.pass = &pass, rec.direct = rec.count == nullptr && (!rec.depth || (hidden::mode() == 0 && !hidden::sort_test()));
  for (const auto& c : pass.commands) {
    if (c.type == CommandType::SetViewport) {
      const auto& v = c.data.setViewport;
      viewport(v.left, v.top, v.width, v.height, v.znear, v.zfar);
      continue;
    }
    if (c.type == CommandType::SetScissor) {
      const auto& sv = c.data.setScissor;
      const int32_t x0 = std::clamp(sv.x, 0, static_cast<int32_t>(w)), y0 = std::clamp(sv.y, 0, static_cast<int32_t>(h));
      scissor(x0, y0, std::clamp(sv.x + sv.width, x0, static_cast<int32_t>(w)), std::clamp(sv.y + sv.height, y0, static_cast<int32_t>(h)));
      continue;
    }
    if (c.type == CommandType::Draw) {
      ++n.gx;
      if (c.data.draw.encoder != gfx::clear_draw_encoder()) {
        ++n.gxOther;
        continue;
      }
      ++n.gxClears;
      Op o;
      o.kind = Op::Clear, o.seg = "EFB clears";
      std::memcpy(&o.cl, c.data.draw.payload.data(), sizeof o.cl);
      clear_view(o.cl, w, h, o.vp, o.sc);
      if (tiny) {
        o.vp.x *= tx, o.vp.y *= ty, o.vp.width *= tx, o.vp.height *= ty;
        scissor(o.sc.offset.x, o.sc.offset.y, o.sc.offset.x + static_cast<int32_t>(o.sc.extent.width),
                o.sc.offset.y + static_cast<int32_t>(o.sc.extent.height));
        o.sc = rec.sc;
      }
      rec.vp = o.vp, rec.sc = o.sc;  // (the draws after it: under the clear's, as before)
      if (rec.mops != nullptr && o.cl.clearDepth) {  // (gpu-1 piece 4: the motion target cleared with the depth)
        Op mo = o;
        mo.seg = "the motion pass";
        rec.mops->push_back(mo);
      }
      put(rec, o);
      continue;
    }
    if (c.type != CommandType::CustomDraw)
      continue;
    const auto& cd = c.data.customDraw;
    lap(PRoute);
    if (const uint32_t slow = slow_batch_ms(); slow != 0 && g_bc.slowMs < slow && !wk.between) {
      // (amd-5) AURORA_VK_TRY slowbatch=N (a test): a true walk's batch phase held N ms, an eighth at each marker (so textures
      // come ready inside the walk, as on a slow PC); its own time is left out of the line's parts
      const uint32_t ms = std::min<uint32_t>(slow - g_bc.slowMs, std::max<uint32_t>(slow / 8, 1));
      const uint64_t k0 = fzr::stagecpu::tsc();
      std::this_thread::sleep_for(std::chrono::milliseconds(ms));
      g_bc.slowMs += ms, g_bc.slowTicks += fzr::stagecpu::tsc() - k0;
    }
    {  // (render1-vk86) a baked models' marker: its draws, the pass's viewport, scissor and record as they were after them
      const VkViewport vp = rec.vp;
      const VkRect2D sc = rec.sc;
      const uint32_t record = rec.record;
      ModelsAt at{&rec, w, h};
      if (fzr::models::view(cd.type, cd.payload.data(), cd.payloadSize, pass.target_layout(), draw_model, &at)) {
        rec.vp = vp, rec.sc = sc, rec.record = record;
        ++n.batches;
        lap(PItems);
        continue;
      }
    }
    ++n.other;
    lap(PItems);
  }
  lap(PRoute);
  record_ops(wk, rec, pass);
  vkCmdEndRendering(cb);
  if (rec.st != nullptr) {  // (the last segment closed with the pass's store; a pass with no draws: its load and store alone)
    if (rec.seg == nullptr)
      rec.seg = "(no draws: load / store)";
    seg_close(rec);
  }
  if (rec.mops != nullptr && ((pass.hasDepth && pass.clearDepth) || !wk.mops.empty()))
    motion_pass(wk, rec, pass, *motionT, *depth, w, h);
  lap(PRoute);
  ++wk.c.passesDrawn;
  // ---- the pass's end: the hooks before the display copy (the XFB pass), then its copies ----
  if (intoEfb)
    wk.efbFresh = wk.endFresh = resolves[0] != nullptr, ++wk.efbEnds;
  if (pass.resolveTarget && pass.resolveFormat == gfx::tex_copy_conv::XfbCopyFormat) {
    if (!wk.worldDrawn)
      live_at(wk, Piece::Kind::Hook, FramePoint::WorldDrawn, 0);  // (a frame with no GX_AURORA_POST: the world drawn here, frame.hpp)
    live_at(wk, Piece::Kind::Hook, FramePoint::BeforeDisplayCopy, 0);
    cb = wk.cb;  // (render1-vk53: the pass's copies in the piece after the hooks)
    gpu_passes::mark(wk.st, cb, rec.passKey.c_str(), "hooks before the display copy");
  }
  gx::copy_vk::PassImages io;
  Target* single = samples > 1 ? resolves[0] : colors[0];
  if (single != nullptr)
    io.color = {single->img.i, single->img.v, single->layout, VK_IMAGE_ASPECT_COLOR_BIT, single->format, single->w, single->h, VK_SAMPLE_COUNT_1_BIT};
  if (samples > 1)
    io.colorMS = {colors[0]->img.i, colors[0]->img.v, colors[0]->layout, VK_IMAGE_ASPECT_COLOR_BIT, colors[0]->format, colors[0]->w, colors[0]->h,
                  static_cast<VkSampleCountFlagBits>(samples)};
  if (depth != nullptr)
    io.depth = {depth->img.i, depth->depthOnly != VK_NULL_HANDLE ? depth->depthOnly : depth->img.v, depth->layout, VK_IMAGE_ASPECT_DEPTH_BIT,
                depth->format, depth->w, depth->h, static_cast<VkSampleCountFlagBits>(samples)};
  if (pass.resolveTarget && pass.resolveFormat == gfx::tex_copy_conv::XfbCopyFormat) {  // (render1-vk79, D1: the direct picture)
    const auto& a0 = pass.colorAttachments[0];
    g_direct = pass.displayIdentity && single != nullptr ? Direct{samples > 1 ? a0.resolveView.Get() : a0.view.Get(), frameId} : Direct{};
  }
  const gx::copy_vk::PassCounts before = wk.st != nullptr ? gx::copy_vk::pass_counts() : gx::copy_vk::PassCounts{};
  const uint64_t copiesMade = gx::copy_vk::pipelines_made_now();
  const double copiesT0 = now_ms();
  (void)gx::copy_vk::pass_end(g.d, cb, pass, wk.frame->uniforms.data(), wk.frame->uniforms.size(), io, frameId);
  if (const uint64_t m = gx::copy_vk::pipelines_made_now() - copiesMade; m != 0)  // (render1-vk101: a copy's pipeline not told ahead)
    count_made(static_cast<uint32_t>(m), 0, now_ms() - copiesT0, Formats{}, n, frameId, index, "EFB copy");
  if (wk.st != nullptr && pass.has_consumer()) {  // (the row says which copies: a conversion, a blit, a plain copy; the cells)
    const gx::copy_vk::PassCounts a = gx::copy_vk::pass_counts();
    char row[96];
    std::snprintf(row, sizeof row, "copies: conv %llu blit %llu plain %llu; cells %llu (scaled %llu)",
                  (unsigned long long)(a.converted - before.converted), (unsigned long long)(a.blits + a.rectBlits - before.blits - before.rectBlits),
                  (unsigned long long)(a.plain - before.plain), (unsigned long long)(a.cells - before.cells),
                  (unsigned long long)(a.cellsScaled - before.cellsScaled));
    gpu_passes::mark(wk.st, cb, rec.passKey.c_str(), row);
  }
  lap(PEnd);
}

// the picture of the replay frame: the display copy read back as a PNG (AURORA_VK_REPLAY_OUT); (render1-vk56) and of each frame
// AURORA_VK_SHOTS=N1,N2,... names (a test: the same-picture check), as <AURORA_VK_SHOTS_OUT>-<N>.png
const std::vector<uint64_t>& shot_frames() {
  static const std::vector<uint64_t> at = [] {
    std::vector<uint64_t> v;
    for (const char* p = std::getenv("AURORA_VK_SHOTS"); p != nullptr && *p != 0;) {
      char* e = nullptr;
      const uint64_t n = std::strtoull(p, &e, 10);
      if (e == p)
        break;
      v.push_back(n);
      p = *e == ',' ? e + 1 : e;
    }
    return v;
  }();
  return at;
}
void write_picture(uint64_t frameId, const std::string& path) {
  static FramePicture pic;
  pic = finished_picture();  // (render1-vk79: the display copy, or the EFB it would have copied)
  if (pic.img.i == VK_NULL_HANDLE) {
    std::fprintf(stderr, "[vk] walk: frame %llu: no display copy to write\n", (unsigned long long)frameId);
    return;
  }
  const uint32_t w = pic.extent.width, h = pic.extent.height;
  const uint32_t px = pic.format == VK_FORMAT_R16G16B16A16_SFLOAT ? 8u : 4u;
  Buf rb = host_buffer(g.d, static_cast<VkDeviceSize>(w) * h * px, true);
  VkCommandBuffer cb = begin(g.d, g.cmds);
  barrier(cb, pic.img.i, VK_IMAGE_ASPECT_COLOR_BIT, pic.layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  VkBufferImageCopy bic{};
  bic.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, bic.imageExtent = {w, h, 1};
  vkCmdCopyImageToBuffer(cb, pic.img.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb.b, 1, &bic);
  barrier(cb, pic.img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, pic.layout);
  submit_wait(g.d, g.cmds, cb);
  std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
  const auto* src = static_cast<const uint8_t*>(rb.p);
  for (size_t k = 0; k < static_cast<size_t>(w) * h; ++k) {
    if (px == 8) {
      const auto* hp = reinterpret_cast<const uint16_t*>(src + k * 8);
      for (int c = 0; c < 4; ++c)
        rgba[k * 4 + c] = static_cast<uint8_t>(std::clamp(half_to_float(hp[c]), 0.f, 1.f) * 255.f + 0.5f);
    } else if (pic.format == VK_FORMAT_B8G8R8A8_UNORM) {
      rgba[k * 4 + 0] = src[k * 4 + 2], rgba[k * 4 + 1] = src[k * 4 + 1], rgba[k * 4 + 2] = src[k * 4 + 0], rgba[k * 4 + 3] = src[k * 4 + 3];
    } else {
      std::memcpy(&rgba[k * 4], src + k * 4, 4);
    }
    rgba[k * 4 + 3] = 255;  // (the picture as shown: opaque)
  }
  destroy(g.d, rb);
  const bool wrote = gfx::png::write_png_file(path, rgba.data(), w, h, true, 6);
  std::fprintf(stderr, "[vk] walk: frame %llu: the display copy %ux%u (format %d) written to %s: %s\n", (unsigned long long)frameId, w, h,
               static_cast<int>(pic.format), path.c_str(), wrote ? "written" : "NOT WRITTEN");
}

// the walk's numbers: every 600 frames and at the replay frame
struct Totals {
  uint64_t frames = 0;
  double cpuMs = 0, gpuMs = 0, cpuMax = 0, gpuMax = 0, makeMs = 0, coveredMs = 0, waitMs = 0, waitMax = 0, submitMs = 0;
  uint64_t gpuFrames = 0;
  double ph[PCount]{};
  uint32_t made = 0, failed = 0, madeCovered = 0;
} g_totals;
// (amd-0731) THE LAST TRUE FRAME's WALK IN WORDS, for the black-screen probe (frame_tail.cpp, the tail's line at the cover's lift
// and 5 s later): what was drawn into the picture the tail shows
std::mutex g_lastWalkLock;
std::string g_lastWalk = "no true frame walked yet";
void note_walk(uint64_t frameId, const WalkCounts& c) {
  char b[256];
  std::snprintf(b, sizeof b, "frame %llu: passes %u drawn %u, draw commands %u (batch items %u, EFB clears %u), copies %u done %u",
                (unsigned long long)frameId, c.passes, c.passesDrawn, c.n.drawsRecorded, c.n.itemsDrawn, c.n.gxClearsDrawn, c.copies,
                c.copiesDone);
  std::lock_guard lock{g_lastWalkLock};
  g_lastWalk = b;
}
void say(const WalkCounts& c, uint64_t frameId, const char* why) {
  const PassCounts& n = c.n;
  std::fprintf(stderr,
               "[vk] walk (%s): frame %llu: passes %u (drawn %u, left out %u, depth-only not yet %u), copies %u (done %u), encoder tasks %u "
               "(posts %u), readbacks %u; batch draws %u, items %u: drawn %u, "
               "no pipeline %u, not made %u, no set %u, no indirect room %u; not on the backend yet: custom %u, GX "
               "%u (of them EFB clears %u, drawn %u; other %u); the depth first (mode %u): groups %u, "
               "depth-first draws %u, barriers %u; state commands recorded %u, kept (unchanged) %u; MSAA "
               "resolves at pass ends %u (left out: nothing reads them %u), pictures resolved again at the display copy %llu; the motion pass "
               "(gpu-1 piece 4): passes %u, draws %u, depth clears %u, surface draws with no twin %u\n",
               why, (unsigned long long)frameId, c.passes, c.passesDrawn, c.passesLeft, c.depthOnly, c.copies, c.copiesDone, c.tasks, c.posts,
               c.readbacks, n.batches, n.items, n.itemsDrawn, n.itemNoPipe,
               n.itemNotMade, n.itemNoSet, n.itemNoIndirect, n.other, n.gx, n.gxClears, n.gxClearsDrawn, n.gxOther,
               hidden::mode(), c.groups, c.firstDraws, c.barriers, n.stateSet, n.stateKept, c.resolves, c.resolvesLeft,
               (unsigned long long)g_resolvesAgain, c.motionPasses, c.motionDraws, c.motionClears, c.motionNoTwin);
  const sets::Counts sc = sets::counts();
  const tex::Counts tc = tex::counts();
  const Totals& t = g_totals;
  std::fprintf(stderr,
               "[vk] walk totals: %llu frames; a frame: CPU %.3f ms (max %.2f), GPU %.3f ms (max %.2f; timestamps, %llu frames), the slot's "
               "wait %.3f ms (max %.2f), submit %.3f ms; pipelines made in play %u "
               "(%u failed) in %.0f ms, by a draw under the cover %u in %.0f ms; targets %zu; sets: %llu pipeline layouts, %llu set layouts, %llu "
               "contents; textures %llu (%llu with texels), %llu uploads (%.1f MiB); %s\n",
               (unsigned long long)t.frames, t.frames != 0 ? t.cpuMs / t.frames : 0.0, t.cpuMax, t.gpuFrames != 0 ? t.gpuMs / t.gpuFrames : 0.0,
               t.gpuMax, (unsigned long long)t.gpuFrames, t.frames != 0 ? t.waitMs / t.frames : 0.0, t.waitMax,
               t.frames != 0 ? t.submitMs / t.frames : 0.0, t.made, t.failed, t.makeMs, t.madeCovered, t.coveredMs, g_targets.size(), (unsigned long long)sc.layouts, (unsigned long long)sc.setLayouts,
               (unsigned long long)sc.contents, (unsigned long long)tc.textures, (unsigned long long)tc.ready, (unsigned long long)tc.uploads,
               tc.uploadBytes / 1048576.0, pipes::line().c_str());
  const double f = t.frames != 0 ? static_cast<double>(t.frames) : 1.0;
  {
    uint64_t calls = 0, images = 0;
    barrier_counts(calls, images);  // (render1-vk79, D5: recorded commands executed again are not counted again)
    std::fprintf(stderr, "[vk] barriers recorded (vk::barrier / barriers): %llu calls holding %llu image barriers, %.1f calls a frame\n",
                 (unsigned long long)calls, (unsigned long long)images, static_cast<double>(calls) / f);
  }
  const upload::Counts uc = upload::counts();
  std::fprintf(stderr, "[vk] walk CPU by phase, ms a frame: data %.3f, start %.3f, route %.3f, batch %.3f, ends %.3f, recorded "
               "pieces again %.3f; staged %.2f MiB a frame in %.0f writes, %llu chunks, %llu barriers\n",
               t.ph[PData] / f, t.ph[PBegin] / f, t.ph[PRoute] / f, t.ph[PItems] / f, t.ph[PEnd] / f, t.ph[PReuse] / f,
               uc.bytes / 1048576.0 / f, uc.writes / f, (unsigned long long)uc.chunks, (unsigned long long)uc.barriers);
  std::fprintf(stderr, "[vk] (render1-vk96) the batch phase: items of sub-draws as indirect draws %.1f a frame holding %.1f commands, past "
               "the room %llu; its items' recording (emit, AURORA_PART_STATS) %.3f ms a frame, their resolve the rest\n",
               static_cast<double>(ind::g_draws) / f, static_cast<double>(ind::g_commands) / f, (unsigned long long)ind::g_full,
               g_itemEmitMs / f);
  // (render1-vk53) the walk's CPU and GPU by its kind: a true frame (recorded), a picture between on the true frame's recorded commands,
  // a picture between walked whole (none unless the recording could not be used: AURORA_GPU_PASSES=1, or before a first true frame)
  std::string kinds;
  static const char* const names[3] = {"true frames", "pictures between on the recorded commands", "pictures between walked whole"};
  for (uint32_t k = 0; k < 3; ++k) {
    const KindTimes& x = g_kinds[k];
    char b[320];
    std::snprintf(b, sizeof b, "%s%s %llu: CPU mean %.3f ms (p50 %.2f, p90 %.2f, p99 %.2f, max %.2f), GPU mean %.3f ms (max %.2f, %llu)",
                  k != 0 ? "; " : "", names[k], (unsigned long long)x.n, x.n != 0 ? x.sum / static_cast<double>(x.n) : 0.0, x.at(0.5),
                  x.at(0.9), x.at(0.99), x.max, x.gpuN != 0 ? x.gpuSum / static_cast<double>(x.gpuN) : 0.0, x.gpuMax,
                  (unsigned long long)x.gpuN);
    kinds += b;
  }
  std::fprintf(stderr, "[vk] walk by kind: %s; recorded pieces %zu, secondaries free %zu; draws' kept handles %zu; sets kept %llu "
               "(made %llu, let go %llu; contents dead %llu, asked dead %llu); still pieces (the portraits' atlas) recorded %llu, left out "
               "of pictures between %llu\n",
               kinds.c_str(), g_rec.pieces.size(), g_freeCbs.size(), g_drawKept.size(), (unsigned long long)sc.setsKept,
               (unsigned long long)sc.setsMade, (unsigned long long)sc.setsLetGo, (unsigned long long)sc.deadContents,
               (unsigned long long)sc.deadAsked, (unsigned long long)g_stillPieces, (unsigned long long)g_stillLeft);
}
// (render1-vk79, D1) a true frame with no display copy shows the picture before it: the direct one (the EFB) is copied into
// g.picture at the frame's head, before the frame draws into the EFB (rare: frames the game copies nothing to the display in)
bool has_display_copy(const gfx::detail::FramePacket& frame) noexcept {
  for (const auto& op : frame.ops)
    if (op.type == gfx::detail::FrameOpType::RenderPass && op.renderPass != nullptr && op.renderPass->resolveTarget &&
        op.renderPass->resolveFormat == gfx::tex_copy_conv::XfbCopyFormat)
      return true;
  return false;
}
uint64_t g_kept = 0;
void keep_picture(VkCommandBuffer cb) {
  const auto it = g_targets.find(g_direct.view);
  const uint64_t frameId = g_direct.frameId;
  g_direct = {};
  if (it == g_targets.end() || it->second.img.i == VK_NULL_HANDLE)
    return;
  Target& t = it->second;
  FramePicture& k = g.picture;
  if (k.img.i == VK_NULL_HANDLE || k.format != t.format || k.extent.width != t.w || k.extent.height != t.h) {
    if (k.img.i != VK_NULL_HANDLE)
      retire([img = k.img]() mutable { destroy(g.d, img); });
    k.img = image(g.d, t.format, t.w, t.h, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                  VK_IMAGE_ASPECT_COLOR_BIT);
    k.extent = {t.w, t.h}, k.format = t.format, k.layout = VK_IMAGE_LAYOUT_UNDEFINED;
  }
  const Move in[2] = {{t.img.i, VK_IMAGE_ASPECT_COLOR_BIT, t.layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL},
                      {k.img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL}};
  barriers(cb, in, 2);
  VkImageCopy c{};
  c.srcSubresource = c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  c.extent = {t.w, t.h, 1};
  vkCmdCopyImage(cb, t.img.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, k.img.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
  const Move out[2] = {{t.img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.layout},
                       {k.img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
  barriers(cb, out, 2);
  k.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, k.frameId = frameId;
  if (g_kept++ < 8)
    std::fprintf(stderr, "[vk] walk: a frame with no display copy: the picture before it (frame %llu, in the EFB) kept\n",
                 (unsigned long long)frameId);
}
}  // namespace
uint64_t storage_set() noexcept { return storage_set_now(); }  // (render1-vk104: vk.hpp)

void replay_pass(const gfx::detail::FramePacket& frame, const gfx::detail::RenderPass& pass, uint32_t index) noexcept {
  if (g_censusFrame == UINT64_MAX && frame.frameId >= replay_at())
    g_censusFrame = frame.frameId;
  if (frame.frameId == g_censusFrame)
    census(frame, pass, index);
}

bool mem_stats_on() noexcept {
  static const bool on = [] {
    const char* v = std::getenv("AURORA_MEM_STATS");
    return v != nullptr && v[0] == '1';
  }();
  return on;
}
void mem_line(const char* when) noexcept {
  if (!mem_stats_on() || !g.ok)
    return;
  vma_line(g.d, when);
  const upload::Kept k = upload::kept();
  size_t next = 0, nextFrame = 0, inSlots = 0;
  {
    std::lock_guard lock{g_retireLock};
    next = g_retireNext.size(), nextFrame = g_retireFrame.size();  // (render1-vk70: render1-vk53's two lists)
  }
  for (const Slot& s : g_slots)
    inSlots += s.retire.size();
  const gfx::detail::HostBlocks h = gfx::detail::host_blocks();
  constexpr double M = 1048576.0;
  std::fprintf(stderr,
               "[vk-mem] %s: upload chunks kept free %llu = %.1f MiB, this frame's %llu = %.1f MiB; retire: told since the last true submit %zu, "
               "with the next frame %zu, held by the slots %zu; frames' host blocks alive %llu = %.1f MiB (kept free %llu = %.1f MiB); targets kept "
               "%zu; the recorded frame (render1-vk53): pieces %zu, secondaries free %zu\n",
               when, (unsigned long long)k.freeN, k.freeBytes / M, (unsigned long long)k.usedN, k.usedBytes / M, next, nextFrame, inSlots,
               (unsigned long long)h.liveN, h.liveBytes / M, (unsigned long long)h.freeN, h.freeBytes / M, g_targets.size(), g_rec.pieces.size(),
               g_freeCbs.size());
}

// (amd-6) AURORA_VK_TRY lifecheck: what `fn` lets go names who told it, the list and the frame (lifecheck.hpp)
static std::function<void()> told(std::function<void()> fn, std::source_location at, const char* how) {
  if (!lifecheck::on())
    return fn;
  return [site = lifecheck::site_of(at, how), f = std::move(fn)] {
    const lifecheck::Site s{site};
    f();
  };
}
void retire(std::function<void()> fn, std::source_location at) noexcept {
  if (!fn)
    return;
  if (!g.ok) {  // (no device, no frame in flight: at once)
    fn();
    return;
  }
  std::lock_guard lock{g_retireLock};
  const bool walk = g_inTrueWalk;
  (walk ? g_retireWalk : g_retireNext)
      .push_back(told(std::move(fn), at, walk ? "retire, told in a true walk" : "retire, told outside a true walk"));
}
void retire_frame(std::function<void()> fn, std::source_location at) noexcept {
  if (!fn)
    return;
  if (!g.ok) {
    fn();
    return;
  }
  std::lock_guard lock{g_retireLock};
  g_retireFrame.push_back(told(std::move(fn), at, "retire_frame"));
}

void frame_end(gfx::detail::FramePacket& frame, const uint8_t* uniforms) noexcept {
  using namespace gfx::detail;
  if (!start())
    return;
  const double t0 = now_ms();
  lost::frame_now(frame.frameId);  // (lost-1: the frame a failure on any thread is said with)
  lifecheck::walk_now(frame.frameId);  // (amd-6: the frame every let-go and finding names)
  const tex::Counts texAtStart = tex::totals();  // (lost-1: what this frame made, said at a failed submit)
  // ---- (render1-vk13) this slot's frame before (kInFlight frames ago) done: its GPU time read, what it referenced let go ----
  Slot& slot = g_slots[g_slotAt];
  double gpuMs = -1;
  if (slot.used) {
    {
      const lost::Doing waiting{slot.frameId};  // (lost-1: a failure here is that frame's: its fence)
      const lost::Scope scope{waiting};
      fence_wait(g.d, slot.cmds);
      lost::done(slot.frameId);
    }
    uint64_t ts[2]{};
    if (vkGetQueryPoolResults(g.d.dev, slot.times, 0, 2, sizeof ts, ts, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && ts[1] >= ts[0]) {
      gpuMs = static_cast<double>(ts[1] - ts[0]) * g.d.props.limits.timestampPeriod / 1e6;
      KindTimes& k = g_kinds[std::min<uint32_t>(slot.kind, 2)];
      ++k.gpuN, k.gpuSum += gpuMs, k.gpuMax = std::max(k.gpuMax, gpuMs);
    }
    for (auto& fn : slot.retire)
      fn();
    slot.retire.clear();
  }
  const double waitMs = now_ms() - t0;
  // (render1-vk53) a picture between (gfx/frame.cpp redraw_held: `uniforms` its patched copy) of the true frame recorded last runs
  // that frame's recorded commands again; one that cannot (the GPU time by pass on, no true frame recorded yet, a room grown) is
  // walked whole as a true frame is, on a recording of its own let go with it. A true frame lets the last one's recording go first
  // (every picture between of it is submitted) and records its own
  const bool between = uniforms != nullptr;
  const bool reuse = between && g_rec.reusable && g_rec.frameId == frame.frameId && frame.uniforms.size() <= g.recordsCap &&
                     !frame.uniforms.empty();
  Recording own;
  if (!between) {
    recording_let_go(g_rec, false);
    std::lock_guard lock{g_retireLock};
    g_inTrueWalk = true;  // (amd-5: from here to its submit, what is retired waits for the next true frame)
  }
  Walk wk;
  wk.frame = &frame;
  wk.between = between;
  // (amd-5) the batch phase's parts: this walk's own counts from here (a picture between on the recorded commands has none)
  g_bc = BatchCost{};
  const table::Counts tableAt = table::counts();
  const sets::Counts setsAt = sets::counts();
  const uint64_t tick0 = fzr::stagecpu::tsc();
  wk.rec = reuse || !between ? &g_rec : &own;
  double tq = now_ms();
  if (reuse) {
    // only what a picture between changes on the buffers: the held frame's vertices (redraw.cpp's moved ones among them) and its
    // patched uniforms; the indices and the storage stay the true frame's (the GPU holds them until the next true frame's head)
    gxbuf::write_frame(frame.verts.data(), frame.verts.size(), nullptr, 0);
    upload::write(g.records.b, 0, uniforms, frame.uniforms.size());
  } else {
    write_frame_data(frame, uniforms);
  }
  wk.ph[PData] += now_ms() - tq, tq = now_ms();
  if (!reuse) {
    sets::frame_begin(g.d, sets::StandIns{g.white.v, g.whiteArray.v, g.sampler, g.standInBuffer.b});  // (the dead contents' sets let go)
    ind::walk_start();  // (render1-vk96: the items' indirect draws in this walk's own region)
    g_itemClock = fzr::partstats_on();
  }
  wk.primary = wk.cb = begin(g.d, slot.cmds);
  vkCmdResetQueryPool(wk.cb, slot.times, 0, 2);
  vkCmdWriteTimestamp2(wk.cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, slot.times, 0);
  if (slot.stamps != nullptr && !reuse)  // (render1-vk24: the slot's marks of kInFlight frames ago read, a new start: after the work before)
    wk.st = slot.stamps, gpu_passes::begin(g.d, slot.stamps, wk.cb), gpu_passes::frame_done(frame.frameId);
  {
    // (frames in flight: every earlier submission's work on the persistent targets and buffers (the frames before, their tails)
    // before this frame's: one memory dependency at its head, as the frame-per-wait had by the host's wait)
    VkMemoryBarrier2 m{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    m.srcStageMask = m.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    m.srcAccessMask = m.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &m;
    vkCmdPipelineBarrier2(wk.cb, &di);
  }
  // (passes-1) the head's GPU time by its parts (AURORA_GPU_PASSES only: a mark is nothing without it): its rows "frame head | ..."
  gpu_passes::mark(wk.st, wk.cb, "frame head", "head 1: the barrier (the work submitted before it done)");
  upload::record(wk.cb);  // (every buffer write staged since the frame before: first)
  gpu_passes::mark(wk.st, wk.cb, "frame head", "head 2: staged buffer writes");
  if (tex::waiting(frame.frameId)) {
    tex::flush(frame.frameId, wk.cb);
    retire(tex::flushed_later());  // (the uploads' staging and the textures let go: once this frame is done)
  }
  gpu_passes::mark(wk.st, wk.cb, "frame head", "head 3: texture uploads");
  if (!between) {  // (render1-vk77, E5: the work told for this true frame's head, after its uploads: the texture pool's copies)
    for (auto& fn : g_headWork)
      fn(wk.cb);
    g_headWork.clear();
  }
  gpu_passes::mark(wk.st, wk.cb, "frame head", "head 4: the texture pool's copies");
  {
    static hidden::Count* const s_count = hidden::make_count(g.d);  // (render1-vk54: the overdraw count, AURORA_VK_OVERDRAW=1)
    wk.count = s_count;
    hidden::count_begin(g.d, s_count, wk.cb);
  }
  if (!between && g_direct.view != nullptr && !has_display_copy(frame))
    keep_picture(wk.cb);
  gpu_passes::mark(wk.st, wk.cb, "frame head", "head 5: the overdraw count, a kept picture");
  wk.ph[PBegin] += now_ms() - tq;
  if (reuse) {
    // ---- (render1-vk53) the true frame's pieces again: each recorded one from the layouts it was recorded from, each live one run ----
    tq = now_ms();
    for (const Piece& p : g_rec.pieces) {
      if (p.kind == Piece::Kind::Commands && p.still) {
        ++g_stillLeft;  // (render1-vk79, D4: its pixels and cells stand as the true frame left them)
        continue;
      }
      if (p.kind == Piece::Kind::Commands) {
        layouts_back(wk.primary, p.from);
        vkCmdExecuteCommands(wk.primary, 1, &p.cb);
        layouts_set(p.to);
      } else {
        (void)run_live(wk, p);
      }
    }
    wk.cb = wk.primary;
    wk.c = g_rec.c;
    wk.ph[PReuse] += now_ms() - tq;
  } else {
    wk.rec->frameId = frame.frameId;
    // (render1-vk70) nor while the overdraw count is on: its queries in the pieces are one frame's, as the GPU time's marks
    // (amd-6) AURORA_VK_TRY walkwhole (a test, off by default): every picture between walked whole, none runs the true frame's
    // recorded pieces again (the path the GPU time by pass takes)
    static const bool s_whole = vk_try("walkwhole");
    wk.rec->reusable = wk.st == nullptr && wk.count == nullptr && !between && !s_whole;
    piece_begin(wk);
    for (uint32_t i = 0; i < frame.ops.size(); ++i) {
      const FrameOp& op = frame.ops[i];
      switch (op.type) {
      case FrameOpType::RenderPass:
        if (op.renderPass != nullptr) {
          wk.postNext = false;
          if (uint32_t k = i + 1; k < frame.ops.size()) {
            while (k < frame.ops.size() && frame.ops[k].type == FrameOpType::TextureCopy)
              ++k;
            float sh = 0;
            uint32_t fl = 0;
            const EncoderTask* t = k < frame.ops.size() && frame.ops[k].type == FrameOpType::EncoderTask ? frame.ops[k].encoderTask : nullptr;
            wk.postNext = t != nullptr && gx::mblur::post_of(t->type, t->payload.data(), t->payloadSize, sh, fl);
          }
          // (render1-vk79, D4) the portraits' atlas (a pass into a target whose pass ends in cells): a still piece of its own
          const bool still = wk.rec->reusable && is_still(frame, *op.renderPass);
          if (still)
            piece_end(wk), piece_begin(wk);
          walk_pass(wk, *op.renderPass, op.index);
          if (still)
            piece_end(wk, true), piece_begin(wk), ++g_stillPieces;
        }
        break;
      case FrameOpType::TextureCopy:
        ++wk.c.copies;
        if (const TextureCopy* tc = op.textureCopy) {
          wk.c.copiesDone += tex::copy_region(wk.cb, tc->src.texture.Get(), tc->src.mipLevel, static_cast<int32_t>(tc->src.origin.x),
                                              static_cast<int32_t>(tc->src.origin.y), tc->dst.texture.Get(), tc->dst.mipLevel,
                                              static_cast<int32_t>(tc->dst.origin.x), static_cast<int32_t>(tc->dst.origin.y), tc->size.width,
                                              tc->size.height);
          gpu_passes::mark(wk.st, wk.cb, "texture copies", "copy");
        }
        break;
      case FrameOpType::EncoderTask:
        ++wk.c.tasks;
        if (const EncoderTask* t = op.encoderTask) {
          float shutter = 0;
          uint32_t flags = 0;
          if (gx::mblur::post_of(t->type, t->payload.data(), t->payloadSize, shutter, flags)) {
            ++wk.c.posts;
            live_at(wk, Piece::Kind::Hook, FramePoint::WorldDrawn, i);  // (the world drawn: where GX_AURORA_POST runs on Dawn)
            gpu_passes::mark(wk.st, wk.cb, "encoder tasks", "the post (WorldDrawn hooks)");
          } else {
            const bool ran = live_at(wk, Piece::Kind::Task, FramePoint::WorldDrawn, i);  // (render1-vk22: a task a pass draws, frame.hpp set_task_run: the scene load's)
            gpu_passes::mark(wk.st, wk.cb, "encoder tasks", ran ? "a drawn task (the scene load)" : "a task not drawn here");
          }
        }
        wk.efbFresh = false;  // (a task may draw into the EFB, as Dawn's efb_resolved_fresh)
        break;
      default:
        ++wk.c.readbacks;
        break;
      }
    }
    piece_end(wk);
    left_say(frame.frameId, wk.c.passesLeft, wk.c.passes);
    wk.rec->c = wk.c;
  }
  vkCmdWriteTimestamp2(wk.cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, slot.times, 1);
  // (targets no frame used for 600 frames let go, with the retire list; a true frame's walk only)
  if (!between) {
    for (auto it = g_targets.begin(); it != g_targets.end();) {
      if (it->second.used + 600 < frame.frameId)
        let_go(it->second), it = g_targets.erase(it);
      else
        ++it;
    }
  }
  if (between && !reuse)
    recording_let_go(own, true);  // (only this frame's primary ran it)
  {
    // (render1-vk53) what was retired while pictures between were drawn goes with a true frame (they may run the recorded commands);
    // what only this frame's own commands referenced goes with it
    std::lock_guard lock{g_retireLock};
    if (!between) {
      for (auto& fn : g_retireNext)
        slot.retire.push_back(std::move(fn));
      g_retireNext.clear();
      g_retireNext.swap(g_retireWalk);  // (amd-5: this walk's own, with the next true frame)
      g_inTrueWalk = false;
    }
    for (auto& fn : g_retireFrame)
      slot.retire.push_back(std::move(fn));
    g_retireFrame.clear();
    static const size_t s_hold = vk_try("retirehold") ? std::clamp<size_t>(vk_try_value("retirehold") != 0 ? vk_try_value("retirehold") : 8, 1, 240) : 0;
    if (s_hold != 0) {
      g_retireHeld.push_back(std::move(slot.retire));
      slot.retire.clear();
      if (g_retireHeld.size() > s_hold) {
        slot.retire = std::move(g_retireHeld.front());
        g_retireHeld.pop_front();
      }
    }
  }
  const double ts0 = now_ms();
  {
    // (lost-1) what this submit holds, said if it fails (lost.hpp): the walk's counts, the items' indirect draws, the textures this
    // frame made and uploaded; AURORA_VK_TRY lost: this submit answers VK_ERROR_DEVICE_LOST (the proof of the lost device's end)
    struct Held {
      const Walk* wk;
      uint64_t frame;
      const char* kind;
      tex::Counts at;
    } held{&wk, frame.frameId, !between ? "a true frame" : reuse ? "a picture between on the true frame's recorded commands" : "a picture between walked whole", texAtStart};
    lost::Doing doing{frame.frameId};
    doing.user = &held;
    doing.lose = lost::test_due(frame.frameId, !between);
    doing.say = [](const void* u) {
      const Held& h = *static_cast<const Held*>(u);
      const tex::Counts now = tex::totals();
      std::fprintf(stderr, "[vk] the failed submit held: frame %llu, %s; the items' indirect draws in this walk %u (commands %u, the most "
                   "in one %u, left out for no room %u; the device's maxDrawIndirectCount %u); textures made this frame %llu, uploads "
                   "%llu (%.2f MiB); since the start: textures %llu, uploads %llu (%.1f MiB), indirect draws %llu\n",
                   static_cast<unsigned long long>(h.frame), h.kind, ind::g_walkDraws, ind::g_at, ind::g_walkMost, ind::g_walkFull,
                   g.d.props.limits.maxDrawIndirectCount, static_cast<unsigned long long>(now.textures - h.at.textures),
                   static_cast<unsigned long long>(now.uploads - h.at.uploads), (now.uploadBytes - h.at.uploadBytes) / 1048576.0,
                   static_cast<unsigned long long>(now.textures), static_cast<unsigned long long>(now.uploads), now.uploadBytes / 1048576.0,
                   static_cast<unsigned long long>(ind::g_draws));
      say(h.wk->c, h.frame, "the frame whose submit failed");
    };
    const lost::Scope scope{doing};
    lifecheck::submit_kind(held.kind);  // (amd-6: the submit its findings name)
    submit(g.d, slot.cmds, wk.cb, {}, {}, false);  // (not waited: frames in flight)
    const tex::Counts now = tex::totals();
    lost::Sent s;
    s.frame = frame.frameId, s.kind = held.kind, s.draws = wk.c.n.drawsRecorded, s.indirect = ind::g_walkDraws, s.commands = ind::g_at;
    s.most = ind::g_walkMost, s.firstBound = reuse ? 0 : wk.c.n.firstBound, s.passes = wk.c.passes, s.made = reuse ? 0 : wk.c.n.made;
    s.textures = now.textures - texAtStart.textures, s.uploads = now.uploads - texAtStart.uploads;
    s.records = reinterpret_cast<uint64_t>(g.records.b), s.recordsBytes = frame.uniforms.size();
    s.storage = reinterpret_cast<uint64_t>(g.storage.b), s.storageBytes = reuse ? 0 : frame.storage.size();
    s.vertices = reinterpret_cast<uint64_t>(gxbuf::vertices()), s.vertexBytes = frame.verts.size();
    s.indices = reinterpret_cast<uint64_t>(gxbuf::indices()), s.indexBytes = reuse ? 0 : frame.indices.size();
    s.indirectBuf = reinterpret_cast<uint64_t>(ind::g_buf.b);
    s.indirectAt = VkDeviceSize{ind::g_region} * ind::kCommands * sizeof(fzr::BatchSub), s.indirectBytes = VkDeviceSize{ind::g_at} * sizeof(fzr::BatchSub);
    lost::sent(s);
  }
  slot.used = true, slot.frameId = frame.frameId, slot.kind = !between ? 0u : reuse ? 1u : 2u;
  g_slotAt = (g_slotAt + 1) % kInFlight;
  const double t1 = now_ms();
  Totals& t = g_totals;
  const double cpuMs = ts0 - t0 - waitMs - wk.c.n.makeMs - wk.c.n.coveredMs;
  ++t.frames, t.cpuMs += cpuMs, t.cpuMax = std::max(t.cpuMax, cpuMs);
  g_kinds[slot.kind].add(cpuMs);
  t.waitMs += waitMs, t.waitMax = std::max(t.waitMax, waitMs), t.submitMs += t1 - ts0;
  for (uint32_t p = 0; p < PCount; ++p)
    t.ph[p] += wk.ph[p];
  if (cpuMs > 25) {  // (a long frame: its phases; amd-5: the first 24, then at most one a second, the ones not said counted)
    static uint32_t s_long = 0, s_unsaid = 0;
    static double s_saidAt = 0;
    if (s_long < 24 || t1 - s_saidAt >= 1000) {
      ++s_long, s_saidAt = t1;
      std::fprintf(stderr, "[vk] walk: frame %llu LONG: CPU %.1f ms: data %.1f, start %.1f, route %.1f, batch %.1f, ends %.1f, again %.1f%s\n",
                   (unsigned long long)frame.frameId, cpuMs, wk.ph[PData], wk.ph[PBegin], wk.ph[PRoute], wk.ph[PItems], wk.ph[PEnd],
                   wk.ph[PReuse], s_unsaid != 0 ? (" (amd-5: " + std::to_string(s_unsaid) + " long frames not said since the line before)").c_str() : "");
      s_unsaid = 0;
      // (amd-5) WHERE THE BATCH PHASE's TIME WENT: the texture table's versions (sets allocated, written, copied: the driver's
      // vkAllocateDescriptorSets / vkUpdateDescriptorSets), the kept sets made, the pipelines bound for the first time in the run,
      // the draws' pipelines looked up anew, the draws recorded (the vkCmd calls), the rest (the models' records, our lookups)
      const table::Counts tn = table::counts();
      const sets::Counts sn = sets::counts();
      const double tickMs = ts0 - t0 > 0 && fzr::stagecpu::tsc() > tick0 ? (now_ms() - t0) / static_cast<double>(fzr::stagecpu::tsc() - tick0) : 0;
      const double tv = tn.versionMs - tableAt.versionMs, sm = sn.makeMs - setsAt.makeMs;
      const double em = g_bc.emitTicks * tickMs, fb = g_bc.firstBindTicks * tickMs, rs = g_bc.resolveTicks * tickMs, sl = g_bc.slowTicks * tickMs;
      std::fprintf(stderr, "[vk] walk: frame %llu LONG (amd-5), the batch phase's %.1f ms: the texture table %.1f ms in %llu versions (%llu "
                   "spares written again, %llu sets allocated in %.1f ms, %llu pools made; %llu descriptors written in %llu writes, %llu "
                   "copied; vkUpdateDescriptorSets %.1f ms); kept sets made %llu in %.1f ms; pipelines bound for the first time in the run "
                   "%u in %.2f ms; draws' pipelines looked up anew %u in %.2f ms; draws recorded %u in %.1f ms (state commands %u, indirect "
                   "draws %u); %s%.1f ms the rest (the models' rows, our lookups); the table's spares %zu\n",
                   (unsigned long long)frame.frameId, wk.ph[PItems], tv, (unsigned long long)(tn.versions - tableAt.versions),
                   (unsigned long long)(tn.spares - tableAt.spares), (unsigned long long)(tn.allocated - tableAt.allocated),
                   tn.allocMs - tableAt.allocMs, (unsigned long long)(tn.pools - tableAt.pools), (unsigned long long)(tn.written - tableAt.written),
                   (unsigned long long)(tn.writes - tableAt.writes), (unsigned long long)(tn.copied - tableAt.copied), tn.updateMs - tableAt.updateMs,
                   (unsigned long long)(sn.setsMade - setsAt.setsMade), sm, g_bc.firstBinds, fb, g_bc.resolves, rs, g_bc.emits, em,
                   wk.c.n.stateSet, ind::g_walkDraws,
                   g_bc.slowMs != 0 ? ("slept " + std::to_string(g_bc.slowMs) + " ms (AURORA_VK_TRY slowbatch), ").c_str() : "",
                   std::max(0.0, wk.ph[PItems] - tv - sm - em - rs - sl), table::spares_now());
    } else {
      ++s_unsaid;
    }
  }
  if (gpuMs >= 0)
    ++t.gpuFrames, t.gpuMs += gpuMs, t.gpuMax = std::max(t.gpuMax, gpuMs);
  if (!reuse) {
    t.made += wk.c.n.made, t.failed += wk.c.n.failed, t.makeMs += wk.c.n.makeMs;
    t.madeCovered += wk.c.n.madeCovered, t.coveredMs += wk.c.n.coveredMs;
  }
  if (wk.count != nullptr)
    hidden::frame_done();
  if (!between)
    note_walk(frame.frameId, wk.c);  // (amd-0731: the probe's words of the last true frame)
  if (static uint64_t s_lifeAt = 0; lifecheck::on() && !between && frame.frameId >= s_lifeAt + 600) {  // (amd-6: THE LIFE CHECK's line)
    s_lifeAt = frame.frameId;
    lifecheck::line(("frame " + std::to_string(frame.frameId)).c_str());
  }
  {
    const std::vector<uint64_t>& at = shot_frames();
    if (std::find(at.begin(), at.end(), frame.frameId) != at.end()) {
      const char* out = std::getenv("AURORA_VK_SHOTS_OUT");
      write_picture(frame.frameId, std::string(out != nullptr && *out != 0 ? out : "vk-shot") + "-" + std::to_string(frame.frameId) + ".png");
    }
  }
  if (frame.frameId == g_censusFrame) {
    say(wk.c, frame.frameId, "the replay frame");
    const char* out = std::getenv("AURORA_VK_REPLAY_OUT");
    write_picture(frame.frameId, out != nullptr && *out != 0 ? out : "vk-replay.png");
  } else if (t.frames % 600 == 0) {
    say(wk.c, frame.frameId, "every 600 frames");
  }
  {  // (amd-5) THE TEXTURE TABLE's VERSIONS since the start, every 600 frames: what each costs on this driver
    static uint64_t s_most = 0, s_atStart = 0;
    const table::Counts tn = table::counts();
    if (!between) {
      s_most = std::max<uint64_t>(s_most, tn.versions - s_atStart);
      s_atStart = tn.versions;
    }
    if (t.frames % 600 == 0) {
      std::fprintf(stderr, "[vk] (amd-5) the texture table since the start: %llu versions (the most in one true walk %llu; %llu from spares, "
                   "%llu sets allocated in %.1f ms, %llu pools), %llu descriptors written in %llu writes, %llu copied, "
                   "vkUpdateDescriptorSets %.1f ms, the versions in all %.1f ms (%.3f ms each); spares kept %zu, freed past the bound %llu; "
                   "the way: %s\n",
                   (unsigned long long)tn.versions, (unsigned long long)s_most, (unsigned long long)tn.spares, (unsigned long long)tn.allocated,
                   tn.allocMs, (unsigned long long)tn.pools, (unsigned long long)tn.written, (unsigned long long)tn.writes,
                   (unsigned long long)tn.copied, tn.updateMs, tn.versionMs, tn.versions != 0 ? tn.versionMs / static_cast<double>(tn.versions) : 0.0,
                   table::spares_now(), (unsigned long long)tn.sparesFreed,
                   vk_try("tablecopy") ? "copied whole (AURORA_VK_TRY tablecopy)" : "written where they differ (no descriptor copied)");
    }
  }
}

std::string last_walk_words() noexcept {
  std::lock_guard lock{g_lastWalkLock};
  return g_lastWalk;
}

void head_work(std::function<void(VkCommandBuffer)> fn) noexcept {
  if (fn)
    g_headWork.push_back(std::move(fn));
}
}  // namespace aurora::vk
