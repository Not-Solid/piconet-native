// fzr's core: batches, slots, camera records, the corrections table (batch.hpp; native-render fzr2/INTERFACE.md v1)
#include "batch.hpp"
#include "stagecpu.hpp"
#include "imm_forms.hpp"  // (imm6: the observer probes take the route's Record)
#include "table.hpp"
#include "disc_walk.hpp"  // (render1-a3k: the walk from the disc holds the cover, prepare_told(4))
#include "gen.hpp"  // (STEP F, nogx4e: view_now reads the record's values)
#include "rec.hpp"

#include "../gfx/frame.hpp"
#include "../screen/screen.hpp"  // (render1-vk77, C4: motion_asked)
#include "../gfx/pipeline_cache.hpp"  // (nogx6v: ms_since_process_start for THE COVER)
#include "../gfx/encoding.hpp"
#include "../gfx/recording.hpp"
#include "../gfx/resource_cache.hpp"
#include "../gfx/resources.hpp"
#include "../gx/fifo.hpp"
#include "../gx/gx.hpp"
#include "../gx/redraw.hpp"  // (split screen: screen_of)
#include "../thread.hpp"
#include "../screen/screen.hpp"
#include "../vk/vk.hpp"  // (render1-vk5: AURORA_BACKEND=vk)
#include "../vk/frame.hpp"
#include "../vk/sets.hpp"
#include "../vk/gx_buffers.hpp"
#include "../vk/upload.hpp"
#include "../vk/lifecheck.hpp"  // (amd-6: AURORA_VK_TRY lifecheck)
#include "dolphin/gx/GXAurora.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <string>

#include <fmt/format.h>
#include <unordered_map>
#include <vector>

namespace aurora::fzr {
namespace {
constexpr uint32_t kRecords = 1024;       // camera records (batch, layer)
constexpr uint32_t kRecordBytes = 256;
static_assert(kRecordBytes == kRecordBytesVk);
// the corrections buffer: row 0 the picture's header (a mat4's room), then a BLOCK a screen (motion::Count classes: the table
// now, then the one before); bound as far as the blocks in use (g_gpu.blocks: one in a one-screen race, as before split screen)
constexpr uint32_t kTableBytes = motion::Count * 64;  // one screen's corrections table
constexpr uint32_t kBlockBytes = 2 * kTableBytes;     // a screen's block: its table now, then its table before
static_assert(motion::Count == 420, "the core shader's FZR_CLASSES (core_source): a block's classes");
constexpr uint32_t kHeaderAt = 0;
constexpr uint32_t kCorrBytes = 64 + motion::Screens * kBlockBytes;
constexpr uint64_t corr_bound(uint32_t blocks) noexcept { return 64 + uint64_t{blocks} * kBlockBytes; }
constexpr uint64_t block_at(uint32_t b) noexcept { return 64 + uint64_t{b} * kBlockBytes; }
constexpr uint32_t kPrevBytes = 48;


// ---- the stream thread's ----

struct RangeFree {
  std::map<uint32_t, uint32_t> free;
  bool take(uint32_t n, uint32_t& at) {
    for (auto it = free.begin(); it != free.end(); ++it)
      if (it->second >= n) {
        at = it->first;
        const uint32_t left = it->second - n;
        free.erase(it);
        if (left != 0)
          free.emplace(at + n, left);
        return true;
      }
    return false;
  }
  void give(uint32_t at, uint32_t n) {
    auto next = free.lower_bound(at);
    if (next != free.begin()) {
      auto prev = std::prev(next);
      if (prev->first + prev->second == at) {
        at = prev->first, n += prev->second;
        free.erase(prev);
      }
    }
    if (next != free.end() && at + n == next->first) {
      n += next->second;
      free.erase(next);
    }
    free.emplace(at, n);
  }
};
RangeFree g_slotFree, g_dataFree;  // (empty until the first reserve: the room is given as it grows)
// THE CORE'S TOTALS FROM THE DATA (engine6, batch 13; the session coordinator's decision (c) 04:55: the limits rule, heap or
// layout, never a guessed constant): the slots and the data have no total; a reserve that finds no range grows the room
// there and then, doubled from what it was (the first: kSlotsFirst / kDataFirst, a first size and no cap) until the free
// range at its end holds the ask, up to the device's storage binding (limit_of). The CPU copies grow at once; the render
// worker makes its buffers as large before it records the first draw that carries the new size (CoreFrame: make_gpu)
// THE FIRST SIZES (engine7, batch 15; the session coordinator's decision (b), 05:50): the measured peak of the pages walk
// (every part on, a view, the course view: 16384 slots, 32 MiB of data, engine6b's w1-on), so a race grows 0 times; the
// doubling stays as the safety. The first room is not a growth: g_slotGrows / g_dataGrows count the growths after it (the
// engine line's "grown N times"; a race's must be 0)
constexpr uint32_t kSlotsFirst = 16384;    // (2 MiB)
constexpr uint32_t kDataFirst = 2097152;  // vec4s (32 MiB)
uint32_t g_slotCap = 0, g_dataCap = 0;  // (the stream thread's room now)
uint64_t g_slotGrows = 0, g_dataGrows = 0;
uint64_t binding_most() noexcept {  // the device's largest storage binding (bytes)
  static const uint64_t most = [] {
    return uint64_t{vk::device().props.limits.maxStorageBufferRange};
  }();
  return most;
}
// the room after growing `cap` for an ask of n, `tail` free at its end; 0: the device has no more
uint32_t grown_cap(uint32_t cap, uint32_t tail, uint32_t n, uint32_t first, uint64_t most) noexcept {
  uint64_t c = cap == 0 ? first : uint64_t{cap} * 2;
  while (c - cap + tail < n && c < most)
    c *= 2;
  c = std::min(c, most);
  return c > cap && c - cap + tail >= n ? static_cast<uint32_t>(c) : 0;
}
uint32_t tail_free(const RangeFree& f, uint32_t cap) noexcept {
  if (f.free.empty())
    return 0;
  const auto& last = *std::prev(f.free.end());
  return last.first + last.second == cap ? last.second : 0;
}
struct StaleRange {
  uint64_t frame;
  SlotRange range;
};
std::vector<StaleRange> g_staleRanges, g_staleData;
std::vector<float> g_data;       // the parts' data, CPU copy (g_dataCap vec4)
using Spans = std::vector<std::pair<uint32_t, uint32_t>>;  // [from, to) written this frame
Spans g_dataSpans;
std::vector<Slot> g_slots;       // the CPU copy (g_slotCap)
std::vector<uint64_t> g_keys;    // each slot's key this frame
std::vector<uint64_t> g_stamp;   // the stream frame each slot was last written in (+1)
std::vector<uint8_t> g_owned;    // inside a reserved range
std::vector<uint8_t> g_coreHid;  // kSlotHidden set by the core (batch_visible), not by the part
Spans g_slotSpans;
// a write of [at, to) noted: the last span grown when it is near (gap below `near`), else a span of its own
void note_span(Spans& spans, uint32_t at, uint32_t to, uint32_t near) {
  if (!spans.empty() && at + near >= spans.back().first && at <= spans.back().second + near) {
    spans.back().first = std::min(spans.back().first, at), spans.back().second = std::max(spans.back().second, to);
    return;
  }
  spans.emplace_back(at, to);
}
// sorted and joined where nearer than `near`
void join_spans(Spans& spans, uint32_t near) {
  std::sort(spans.begin(), spans.end());
  size_t k = 0;
  for (size_t i = 0; i < spans.size(); ++i)
    if (k != 0 && spans[i].first <= spans[k - 1].second + near)
      spans[k - 1].second = std::max(spans[k - 1].second, spans[i].second);
    else
      spans[k++] = spans[i];
  spans.resize(k);
}
uint64_t g_coreFrame = 0;        // the core's count of stream frames
uint64_t g_taken = 0;            // core_take's count (the slots' stamps)
// (nogxI, P2: KEPT ACROSS FRAMES) the stream thread's counts (the core's line), and the take from which a put may leave an equal
// record alone again (data_put)
struct KeptStats {
  uint64_t puts = 0, same = 0, sameBytes = 0, fills = 0, fillsSame = 0;
} g_kept;
std::atomic<uint64_t> g_putAgain{0};

}  // namespace

// STEP F (nogx4e): THE RECORD'S DEFAULTS, COUNTED BY SITE (batch.hpp gone_default)
// (nogx4: folded into THE FALLBACKS' ONE COUNT, rec::fallback, by the site's file:line; its FAILURE / PASS lines are rec's)
void gone_default(std::source_location at) noexcept {
  rec::fallback(at.file_name(), rec::kNoRow, 1, static_cast<uint32_t>(at.line()));
}

namespace {
// ---- stats (the stream thread's, and the worker's atomics) ----
struct Stats {
  uint64_t draws = 0, items = 0, instances = 0, versions = 0, visibleChanges = 0, slotBytes = 0, frames = 0, segments = 0, hidden = 0;
  uint64_t tableVersions = 0;
} g_st;
std::atomic<uint64_t> g_pictures{0}, g_corrBytes{0}, g_uploads{0}, g_uploadBytes{0}, g_uploadCycles{0};

// ---- the render worker's ----
struct Gpu {
  bool made = false;
  uint32_t slotCap = 0, dataCap = 0;  // (the buffers' room: grown by make_gpu as the stream thread's)
  uint32_t blocks = 0;                // (the corrections' blocks bound: g_blocks as the stream thread's, grown by make_gpu)
  std::atomic<uint64_t> grows{0};     // (the stats line's: times made larger after the first)
  // THE CORE's BUFFERS: mapped, written by staged writes (core_upload, core_picture); a growth copies the old contents over
  vk::Buf vkCamera{}, vkCorr{}, vkSlots{}, vkPrev{}, vkData{};
  uint64_t vkSet = 0;  // (the set-0 contents, vk/sets.hpp)
} g_gpu;
// a write into one of the core's buffers (render1-vk13: staged, copied at the next frame's head: frames in flight)
void put(vk::Buf& vto, uint64_t at, const void* bytes, uint64_t size) {
  if (vto.b != VK_NULL_HANDLE)
    vk::upload::write(vto.b, at, bytes, size);
}
struct Pipeline {
  Part part{};
  PipelineMaker make = nullptr;
  void* user = nullptr;
  std::mutex lock;               // (the worker and the scene layout's maker thread)
  std::vector<std::pair<uint64_t, const void*>> vkMade;  // the Vulkan ids by target layout key; null: failed
  std::atomic<int> sceneState{0};  // the scene layout's (made ahead on a thread of its own): 0 being made, 1 made, -1 failed
  uint64_t sceneKey = 0;           // (that layout's key: the scene's at registration)
  std::mutex stateLock;            // (pipeline_prepare's: other layouts made ahead, by key: 0 being made, 1 made, -1 failed)
  std::vector<std::pair<uint64_t, int>> states;
  std::atomic<bool> needed{false};  // (nogx6p: a draw needed it once)
  std::atomic<bool> frontScene{false};  // (nogx6p: the scene layout's asked to the makers' front already: not asked again)
  uint8_t src = 0;  // (render1-a3l probe: pipeline_source at its registration)
};
// (render1-a3l probe) the makes by source and target layout (the first 6 layouts met; jobs, real makes, their ms)
thread_local uint8_t t_src = 0;
std::mutex g_srcLock;
uint64_t g_srcKeys[6] = {};
uint64_t g_srcReg[8] = {}, g_srcJobs[8][6] = {}, g_srcMade[8][6] = {}, g_srcRun = 0;
double g_srcMs[8][6] = {};
void src_count(uint8_t src, uint64_t key, bool made, double ms) {
  std::lock_guard lock{g_srcLock};
  uint32_t k = 0;
  while (k < 5 && g_srcKeys[k] != key && g_srcKeys[k] != 0)
    ++k;
  if (g_srcKeys[k] == 0)
    g_srcKeys[k] = key;
  ++g_srcJobs[src & 7][k];
  if (made)
    ++g_srcMade[src & 7][k], g_srcMs[src & 7][k] += ms;
}
std::mutex g_pipeLock;
std::vector<std::unique_ptr<Pipeline>> g_pipes(1);
std::vector<float> g_shown;                 // the corrections table of the picture shown last (worker; Count mat4)
bool g_shownIdentity = true;
uint32_t g_maxClass = 0;  // (worker) the highest class an uploaded slot has
// (the stream thread's, read by the worker's make_gpu) the screens' blocks a class was given in: 1 + the highest screen a layer-0
// world or machine class took (split screen); written before the slots that carry it, so a frame's encode sees it (its hand-over)
std::atomic<uint32_t> g_blocks{1};
float g_over[8] = {};     // (worker) sload2 (batch 9): the motion override of the frame uploaded last (every picture's header carries it)
std::vector<float> g_identityTable;

constexpr float kOne[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// (the render worker's) the core's buffers, at least slotCap slots and dataCap vec4s: made at the first batch draw or upload
// and made again larger when a draw or a frame carries a larger room than they have (the stream thread's growth): the
// new buffers take the old ones' contents by a copy submitted now (before this frame's own submit and its upload's writes),
// group0 is made again (stamp: the batches' bundles are recorded again) and the old buffers are written by this frame's
// upload too, for its draws recorded before
void make_gpu(uint32_t slotCap, uint32_t dataCap) {
  const uint32_t blocks = std::clamp(g_blocks.load(std::memory_order_relaxed), 1u, motion::Screens);
  if (g_gpu.made && slotCap <= g_gpu.slotCap && dataCap <= g_gpu.dataCap && blocks <= g_gpu.blocks)
    return;
  const vk::Dev* vd = &vk::device();
  if (!g_gpu.made) {
    g_gpu.made = true;
    g_gpu.vkCamera = vk::mapped_buffer(*vd, uint64_t{kRecords} * kRecordBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    g_gpu.vkCorr = vk::mapped_buffer(*vd, kCorrBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    g_identityTable.resize(2 * motion::Count * 16);  // (a block's: both its tables the identity)
    for (uint32_t c = 0; c < 2 * motion::Count; ++c)
      std::memcpy(&g_identityTable[c * 16], kOne, 64);
    const float zero[16] = {};
    put(g_gpu.vkCorr, kHeaderAt, zero, 64);
    for (uint32_t b = 0; b < motion::Screens; ++b)
      put(g_gpu.vkCorr, block_at(b), g_identityTable.data(), kBlockBytes);
    g_shown.assign(motion::Table * 16, 0.f);
    for (uint32_t c = 0; c < motion::Table; ++c)
      std::memcpy(&g_shown[c * 16], kOne, 64);
  }
  const uint32_t sc = std::max({slotCap, g_gpu.slotCap, 1u}), dc = std::max({dataCap, g_gpu.dataCap, 1u});
  // (the old contents copied over on the GPU in order with the staged writes; the set-0 contents told again)
  const auto grow = [&](vk::Buf& b, uint64_t was, uint64_t now, const char* role) {
    vk::Buf n = vk::mapped_buffer(*vd, now, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    vk::lifecheck::watch(n.b, role);  // (amd-6: AURORA_VK_TRY lifecheck: the draws' slot and data reads checked)
    if (b.p != nullptr) {  // (render1-vk13: the old let go once no frame in flight reads it)
      vk::upload::copy(b.b, 0, n.b, 0, was);
      vk::retire([old = b, vd]() mutable { vk::destroy(*vd, old); });
    }
    b = n;
  };
  if (sc > g_gpu.slotCap) {
    grow(g_gpu.vkSlots, uint64_t{g_gpu.slotCap} * kSlotBytes, uint64_t{sc} * kSlotBytes, "slots");
    grow(g_gpu.vkPrev, uint64_t{g_gpu.slotCap} * kPrevBytes, uint64_t{sc} * kPrevBytes, "prev");
    g_gpu.grows += g_gpu.slotCap != 0;
    g_gpu.slotCap = sc;
  }
  if (dc > g_gpu.dataCap) {
    grow(g_gpu.vkData, uint64_t{g_gpu.dataCap} * 16, uint64_t{dc} * 16, "data");
    g_gpu.grows += g_gpu.dataCap != 0;
    g_gpu.dataCap = dc;
  }
  g_gpu.blocks = std::max(blocks, g_gpu.blocks);
  vk::sets::Content c;
  c.h[0] = reinterpret_cast<uint64_t>(g_gpu.vkCamera.b), c.h[1] = reinterpret_cast<uint64_t>(g_gpu.vkCorr.b);
  c.h[2] = reinterpret_cast<uint64_t>(g_gpu.vkSlots.b), c.h[3] = reinterpret_cast<uint64_t>(g_gpu.vkPrev.b);
  c.h[4] = reinterpret_cast<uint64_t>(g_gpu.vkData.b), c.uniformRange = kRecordBytes;
  g_gpu.vkSet = vk::sets::id_of(c);
}
// (the render worker's) a write into one of the core's buffers, and into the ones a growth replaced this frame (as far as
// they reach)
void write_core(vk::Buf& vto, uint64_t at, const void* bytes, uint64_t size) {
  if (stagecpu::wanted())
    stagecpu::add("up_core_bytes", 0, 0, 1, size);  // (nogxT: the core's uploads counted in bytes; their time is core_upload's)
  put(vto, at, bytes, size);
}

// row-major 4x4 a times the 3x4 b (as 4x4 with 0 0 0 1), the result's first three rows
void mul34(const float* a, const float* b, float* out) noexcept {
  for (int r = 0; r < 3; ++r)
    for (int k = 0; k < 4; ++k)
      out[4 * r + k] = a[4 * r] * b[k] + a[4 * r + 1] * b[4 + k] + a[4 * r + 2] * b[8 + k] + (k == 3 ? a[4 * r + 3] : 0.f);
}

}  // namespace
const void* pipeline_vk(uint32_t id, uint64_t targetKey, uint8_t* part) noexcept {
  Pipeline* p = nullptr;
  {
    std::lock_guard lock{g_pipeLock};
    if (id == 0 || id >= g_pipes.size())
      return nullptr;
    p = g_pipes[id].get();
  }
  if (part != nullptr)
    *part = static_cast<uint8_t>(p->part);
  std::lock_guard lock{p->lock};
  for (const auto& [key, v] : p->vkMade)
    if (key == targetKey)
      return v;
  return nullptr;
}

Slot* slot(uint32_t index, uint64_t key) noexcept {
  if (index >= g_owned.size() || g_owned[index] == 0)
    return nullptr;
  g_keys[index] = key;
  g_stamp[index] = g_taken + 1;
  g_coreHid[index] = 0;  // (the part writes the whole slot: its flags are its own)
  note_span(g_slotSpans, index, index + 1, 64);
  return &g_slots[index];
}

float* data(uint32_t at, uint32_t vec4s) noexcept {
  if (uint64_t{at} + vec4s > g_dataCap || vec4s == 0)
    return nullptr;
  note_span(g_dataSpans, at, at + vec4s, 256);
  return &g_data[size_t{at} * 4];
}

uint64_t g_keptView[12] = {}, g_keptKind[11] = {};
uint64_t g_sortWhy[8] = {};
uint64_t g_alphaOne[4] = {};

uint32_t machine_class(uint32_t i) noexcept {
  i = std::min<uint32_t>(i, 29);
  const uint32_t layer = fzr::draw_layer();
  return layer == 1 ? motion::LayerMachine0 + i : motion::Machine0 + i + (layer == 0 ? screen_block() * motion::Count : 0u);
}
// (the layer decoded now: the shown race's world; the outgoing race's own camera (layer 1); the warm-up's and a view's draws are
// drawn as they are in a picture between, as the GX path's redraw holds them: no class)
uint32_t world_class() noexcept {
  const uint32_t layer = fzr::draw_layer();  // (engine11: the record's layer, AURORA_FZR_REC_LAYER)
  return layer == 0 ? motion::World + screen_block() * motion::Count : layer == 1 ? motion::LayerWorld : motion::None;
}
// (the stream thread) the draw's screen as its class block, the blocks bound grown to hold it (g_blocks)
uint32_t screen_block() noexcept {
  const uint32_t v = std::min(draw_screen(), motion::Screens - 1);
  if (v != 0 && v >= g_blocks.load(std::memory_order_relaxed))
    g_blocks.store(v + 1, std::memory_order_relaxed);
  return v;
}
uint32_t core_blocks() noexcept { return std::max(g_gpu.blocks, 1u); }
uint32_t draw_screen() noexcept {
  rec::Target t;  // (render1-vk102, 10.J rule 4: the target row in force here)
  return target_now(t) ? gx::redraw::screen_of(t.viewport) : 0u;
}

// ---- pipelines, layouts, samplers ----
// ---- THE MAKERS (nogx6p; batch.hpp "THE MAKERS") ----
// Was: a thread of its own per pipeline at its registration (1731 at once for the seed's sets told ahead), all of them behind one
// maker's lock in the generator with no order, so a draw's pipeline waited for whichever of them the lock gave next (the owner's
// GONE start: 7.3 and 16.4 s at a draw). Now ONE queue: the background in the order asked, a draw's asks in front of it
namespace {
struct Job {
  Pipeline* p = nullptr;
  gfx::RenderTargetLayout target{};
  uint32_t id = 0;
  void (*run)(void* user) = nullptr;  // (pipeline_job: another maker's work; p null)
  void* user = nullptr;
  bool ahead = false;  // (nogx6y: pipeline_job_ahead: made for a later screen, no draw needs it yet: it holds no cover)
};
struct Maker {
  std::atomic<Pipeline*> p{nullptr};
  std::atomic<uint64_t> key{0};
  std::atomic<bool> urgent{false};  // (the make at work was asked by a draw: its turn goes first, its thread at normal)
  std::atomic<bool> busy{false};    // (nogx6y: at work on a job, any kind: THE COVER asks whose)
  std::atomic<bool> ahead{false};   // (nogx6y: its job is a pipeline_job_ahead's)
  void* handle = nullptr;
  bool frontOnly = false;
  bool preparing = false;  // (nogx11: one of the makers added for THE UP-FRONT PREPARATION: works only while the cover holds)
};
std::mutex g_jobLock;  // (order: g_jobLock, then g_pipeLock / a pipeline's stateLock; never the other way)
std::condition_variable g_jobCv, g_doneCv;
std::deque<Job> g_front, g_back;
// (nogx6y) g_later: the jobs made for a later screen (pipeline_job_ahead), after everything the cover waits for; g_frontLater: kept
// in the queue order (the stand-ins that filled it are deleted, render1 step 10's twins' deletion)
std::deque<Job> g_frontLater, g_later;
std::atomic<bool> g_coverHolding{true};  // (nogx6y: the start's veil still held for fzr's say; false at its lift or AURORA_FZR_COVER=0)
// (render1 step 3 P5 part 2, THE LAYOUT COVER: batch.hpp) raised by an Options layout change after the start's lift, until its lift
std::atomic<bool> g_lcUp{false}, g_lcSwitched{false};
std::atomic<uint64_t> g_lcNext{0}, g_lcMadeFrom{0}, g_lcAskedFrom{0}, g_lcRaised{0};
std::atomic<uint64_t> g_lcMadeAt{UINT64_MAX}, g_lcLeftAt{0};  // at the last lift (UINT64_MAX: none lifted yet)
std::atomic<double> g_lcUpMs{-1}, g_lcLiftMs{-1};
std::array<Maker, 65> g_makers;  // (nogx6v: up to 16 background makers + the front one; nogx11: up to 64 under the preparation)
uint32_t g_makerCount = 0;
thread_local Maker* t_maker = nullptr;
std::atomic<uint64_t> g_waitCount{0}, g_waitUs{0}, g_asked{0}, g_bounded{0};
std::atomic<uint32_t> g_makersBusy{0};  // (nogx6v: makers at work on a job, any kind: THE COVER's "nothing being made")
std::atomic<uint64_t> g_made{0};        // (nogx6v: jobs the makers finished since the start)
// (render1-a3r6, THE LIFT LINE: the owner's rule "everything prepared up front, nothing made after the lift") the makers' jobs by
// kind, asked and made since the start: 0 a form's pipeline, 1 another maker's work (pipeline_job: the immediate route's forms).
// The lift (lift_mark) keeps what was made by then
std::atomic<uint64_t> g_kindAsked[2]{}, g_kindMade[2]{}, g_liftMade[2]{};
std::atomic<bool> g_lifted{false}, g_prepWasWaiting{false}, g_coverLiftSaid{false};
std::atomic<double> g_liftMs{-1};
uint32_t job_kind(const Job& j) noexcept { return j.run != nullptr ? 1u : 0u; }

// the pipeline for `target` made (or found made) under the pipeline's lock, and its state told
// (render1-vk5) one make for `target`, kept: under vk the told Vulkan id (Dawn makes nothing), else Dawn's pipeline; true: made
bool make_kept(Pipeline* p, const gfx::RenderTargetLayout& target, uint32_t id) {
  const void* made = p->make(target, id, p->user);
  p->vkMade.emplace_back(target.key, made);
  return made != nullptr;
}
int make_job(Pipeline* p, const gfx::RenderTargetLayout& target, uint32_t id) noexcept {
  int state = 0;
  {
    std::lock_guard lock{p->lock};
    bool have = false;
    for (const auto& [key, v] : p->vkMade)
      if (key == target.key)
        have = true, state = v != nullptr ? 1 : -1;
    if (!have) {
      const auto m0 = std::chrono::steady_clock::now();
      state = make_kept(p, target, id) ? 1 : -1;
      src_count(p->src, target.key, true, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m0).count());
    } else
      src_count(p->src, target.key, false, 0);
  }
  if (target.key == p->sceneKey) {
    p->sceneState.store(state, std::memory_order_release);
  } else {
    std::lock_guard lock{p->stateLock};
    bool found = false;
    for (auto& [key, s] : p->states)
      if (key == target.key)
        s = state, found = true;
    if (!found)
      p->states.emplace_back(target.key, state);
  }
  return state;
}
std::atomic<double> g_lastMakeMs{-1};    // (nogx10) when the last job a maker took ended
std::atomic<uint64_t> g_jobsAsked{0};    // (nogx10) every job queued since the start (the preparing screen's total)
// (nogx11, main's decision 3) while THE UP-FRONT PREPARATION's cover holds, nothing else runs: every maker at normal priority
// (render1 step 3 P5 part 2: under THE LAYOUT COVER too, with the makers there are: the preparation's added ones ended at the start's lift)
bool preparing_now() noexcept {
  return g_coverHolding.load(std::memory_order_relaxed) || g_lcUp.load(std::memory_order_relaxed);
}
// (render1-a3s10, DECISION 38: THE GAME's THREADS FIRST; the owner 2026-11-25: "Cold starts can be ok but not stutters or stutters while
// loading") every maker but the draws' own one at an urgent ask works BELOW NORMAL priority, under the preparing ring too (the ring and every
// cover animate on the render worker): a longer preparation, never a stutter. Measured (a3s10-S1, the demo race at the process start):
// 17 normal-priority makers on 16 hardware threads left the render worker READY (runnable, no CPU) in 15-40% of the hold
void maker_main(Maker* m) {
  t_maker = m;
  m->handle = thread::own_handle();
  bool below = true;  // (the draws' own maker too: raised for an urgent ask only)
  thread::set_below_normal(m->handle, below);
  for (;;) {
    Job j;
    {
      std::unique_lock lock{g_jobLock};
      g_jobCv.wait(lock, [m] {
        // (nogx11: a preparation maker works only while the cover holds; nogxJ: once it lifted the maker ENDS: asleep on this
        // condition for good it took wake-ups meant for the others, queue_back below)
        if (m->preparing && !g_coverHolding.load(std::memory_order_relaxed))
          return true;
        // (nogxD2, THE START GATE: the game stands under the preparing screen, so no draw asks: the draws' own maker makes the
        // preparation's jobs too while it holds, as every other thread does)
        const bool front = m->frontOnly && !preparing_now();
        return !g_front.empty() || !g_frontLater.empty() || (!front && (!g_back.empty() || !g_later.empty()));
      });
      // (nogx6y) the order: a draw's ask first; under THE COVER what it waits for (the background) before the rest
      std::deque<Job>* const orders[3][4] = {{&g_front, &g_frontLater, nullptr, nullptr},
                                             {&g_front, &g_back, &g_frontLater, &g_later},
                                             {&g_front, &g_frontLater, &g_back, &g_later}};
      if (m->preparing && !g_coverHolding.load(std::memory_order_relaxed))
        return;  // (nogxJ: busy is false, p null: the counts over g_makers read it as idle from now)
      std::deque<Job>* q = nullptr;
      for (auto* c : orders[m->frontOnly && !preparing_now() ? 0 : g_coverHolding.load(std::memory_order_relaxed) ? 1 : 2])
        if (c != nullptr && !c->empty()) {
          q = c;
          break;
        }
      const bool front = q == &g_front || q == &g_frontLater;
      j = q->front();
      q->pop_front();
      m->p.store(j.p, std::memory_order_relaxed), m->key.store(j.target.key, std::memory_order_relaxed);
      m->urgent.store(front, std::memory_order_relaxed);
      m->busy.store(true, std::memory_order_relaxed);
      m->ahead.store(j.ahead, std::memory_order_relaxed);
      g_makersBusy.fetch_add(1, std::memory_order_relaxed);
    }
    // (render1-a3s10: a job not asked by a draw runs below normal)
    if (const bool want = !m->urgent.load(std::memory_order_relaxed); below != want)
      thread::set_below_normal(m->handle, below = want);
    if (j.run != nullptr) {
      j.run(j.user);
      std::lock_guard lock{g_srcLock};
      ++g_srcRun;
    } else
      (void)make_job(j.p, j.target, j.id);
    if (const bool fail = j.run == nullptr && lift_failing(); fail || cover_telling()) {  // (render1-a3s2: told after the lift) each make after the start's cover lifted
      static std::atomic<uint32_t> s_told{0};
      const uint64_t n = fail ? lift_failure(false) : 0;  // (render1-vk155: THE LIFT CHECK, a pipeline)
      if (s_told.fetch_add(1, std::memory_order_relaxed) < 64)
        std::fprintf(stderr, "[fzr-core] %s(render1-a3s2) MADE AFTER THE LIFT at %.0f ms: %s part %s, source %u, user %p, target %016llx%s%s\n",
                     fail ? fmt::format("THE LIFT CHECK FAILURE (pipeline {}): ", n).c_str() : "",
                     gfx::ms_since_process_start(), j.run != nullptr ? "a run job" : "pipeline",
                     j.p != nullptr ? name(j.p->part) : "-", j.p != nullptr ? j.p->src : 0u, j.p != nullptr ? j.p->user : j.user,
                     (unsigned long long)j.target.key, j.p != nullptr && j.target.key == j.p->sceneKey ? " (the scene's)" : "", j.ahead ? " (ahead)" : "");
    }
    {
      std::lock_guard lock{g_jobLock};  // (a waiter checks the state under it: no wake-up lost)
      m->p.store(nullptr, std::memory_order_relaxed), m->urgent.store(false, std::memory_order_relaxed);
      m->busy.store(false, std::memory_order_relaxed);
      g_makersBusy.fetch_sub(1, std::memory_order_relaxed), g_made.fetch_add(1, std::memory_order_relaxed);
      g_kindMade[job_kind(j)].fetch_add(1, std::memory_order_relaxed);
    }
    g_lastMakeMs.store(gfx::ms_since_process_start(), std::memory_order_relaxed);  // (nogx10: the run's last make, said at its end)
    g_doneCv.notify_all();
    if (!below)
      thread::set_below_normal(m->handle, below = true);
  }
}
// (g_jobLock held) the makers started once: one for the draws' asks only, at normal priority, and the background ones
// (half the CPU's threads, 2-12, below normal: nogx6v, the GX path's compile threads' place; a cold start's ~1150 forms of the
// screens' sets are made in the cover, not one at a time behind 4 threads while 14 sat idle)
void makers_up() {
  if (g_makerCount != 0)
    return;
  const uint32_t hc = std::thread::hardware_concurrency();
  const uint32_t n = std::clamp<uint32_t>(hc / 2, 2, 12);
  // (nogx11, main's decision 3: THE MAKERS AT FULL SPEED UNDER THE PREPARING SCREEN) with the up-front preparation, while its cover
  // holds, every CPU thread makes (the added ones sleep once it lifted) and all at normal priority; after it, as before.
  // AURORA_FZR_PREPARE_MAKERS=N: how many in all under it (tests)
  uint32_t extra = 0;
  if (g_coverHolding.load(std::memory_order_relaxed)) {
    // (render1-a3s10, DECISION 38) every maker, the draws' own one with them, leaves 3 hardware threads to the game's own (Aurora's
    // thread, the render worker, the game): hc - 3 in all (16 threads: 13, was 17)
    uint32_t all = std::max<uint32_t>(hc > 4 ? hc - 4 : 1, n);
    if (const char* v = std::getenv("AURORA_FZR_PREPARE_MAKERS"); v != nullptr && std::atoi(v) >= 1)
      all = static_cast<uint32_t>(std::atoi(v));
    all = std::clamp<uint32_t>(all, n, static_cast<uint32_t>(g_makers.size() - 1));
    extra = all - n;
  }
  g_makerCount = n + extra + 1;
  for (uint32_t i = 0; i < g_makerCount; ++i) {
    g_makers[i].frontOnly = i == 0;
    g_makers[i].preparing = i > n;
    std::thread(maker_main, &g_makers[i]).detach();
  }
  std::fprintf(stderr, "[fzr-core] pipeline makers: 1 for the draws' asks (normal priority at an urgent ask), %u in the background (below normal)%s\n", n,
               extra != 0 ? fmt::format("; THE UP-FRONT PREPARATION: {} more while its cover holds, all {} below normal (render1-a3s10)", extra,
                                        n + extra + 1).c_str() : "");
}
void queue_back(Pipeline* p, const gfx::RenderTargetLayout& target, uint32_t id) {
  {
    std::lock_guard lock{g_jobLock};
    makers_up();
    g_back.push_back({p, target, id});
    g_jobsAsked.fetch_add(1, std::memory_order_relaxed);
    g_kindAsked[0].fetch_add(1, std::memory_order_relaxed);
  }
  // (nogxJ, THE HOLD FAULT of run H-GPU1: one wake-up could go to a maker that takes no background job (the draws' own maker, a
  // preparation maker after the lift) and was lost: ONE job queued for a new layout then stayed queued with every maker asleep,
  // layout_ahead_waiting said 1 and the settings change held to its bound. Every waiter is woken, as at the other asks)
  g_jobCv.notify_all();
}
// (g_jobLock held) a draw's ask: the job moved to the front, or the maker at work on it raised, or (nowhere: not asked yet for
// this layout) a new job in front
void ask_front(Pipeline* p, const gfx::RenderTargetLayout& target, uint32_t id) {
  makers_up();
  auto& front = g_front;
  for (auto* q : {&g_back, &g_later})
    for (auto it = q->begin(); it != q->end(); ++it)
      if (it->p == p && it->target.key == target.key) {
        front.push_back(*it);
        q->erase(it);
        return;
      }
  for (uint32_t i = 0; i < g_makerCount; ++i) {
    Maker& m = g_makers[i];
    if (m.p.load(std::memory_order_relaxed) == p && m.key.load(std::memory_order_relaxed) == target.key) {
      if (!m.urgent.exchange(true, std::memory_order_relaxed))
        thread::set_below_normal(m.handle, false);
      return;
    }
  }
  for (const auto* q : {&g_front, &g_frontLater})
    for (const auto& j : *q)
      if (j.p == p && j.target.key == target.key)
        return;
  front.push_back({p, target, id});
  g_kindAsked[0].fetch_add(1, std::memory_order_relaxed);  // (a draw's ask of a layout not queued: one more wanted)
}

}  // namespace

uint32_t pipeline_register(Part part, PipelineMaker make, void* user) noexcept {
  if (make == nullptr)
    return 0;
  auto p = std::make_unique<Pipeline>();
  p->part = part, p->make = make, p->user = user;
  p->src = t_src;
  {
    std::lock_guard lock{g_srcLock};
    ++g_srcReg[p->src & 7];
  }
  Pipeline* made = p.get();
  const auto target = gfx::scene_render_target_layout();
  made->sceneKey = target.key;
  uint32_t id = 0;
  {
    std::lock_guard lock{g_pipeLock};
    g_pipes.push_back(std::move(p));
    id = static_cast<uint32_t>(g_pipes.size() - 1);
  }
  // the scene's target layout made ahead on the makers (a pipeline is ~40 ms of shader compile: never on the worker), and the
  // copies' layout beside it (render1-vk74, batch.hpp copies_layout: what is made for one is made for the other)
  queue_back(made, target, id);
  if (const auto beside = copies_layout(target); beside.key != target.key) {
    {
      std::lock_guard lock{made->stateLock};
      made->states.emplace_back(beside.key, 0);
    }
    queue_back(made, beside, id);
  }
  return id;
}
int pipeline_need(uint32_t id, const gfx::RenderTargetLayout& target, uint32_t boundUs) noexcept {
  Pipeline* p = nullptr;
  {
    std::lock_guard lock{g_pipeLock};
    if (id == 0 || id >= g_pipes.size())
      return -1;
    p = g_pipes[id].get();
  }
  p->needed.store(true, std::memory_order_relaxed);
  const int now = pipeline_state_for(id, target);
  if (now == 1 || now == -1)
    return now;
  if (now == -2) {  // (never asked for this layout: its state "being made" first, as pipeline_prepare)
    std::lock_guard lock{p->stateLock};
    bool found = false;
    for (const auto& [key, s] : p->states)
      found |= key == target.key;
    if (!found)
      p->states.emplace_back(target.key, 0);
  }
  if (boundUs == 0 && target.key == p->sceneKey && p->frontScene.load(std::memory_order_relaxed)) {
    g_bounded.fetch_add(1, std::memory_order_relaxed);  // (asked before: it is in front or at work; nothing to wait for)
    return 0;
  }
  const auto t0 = std::chrono::steady_clock::now();
  int state = 0;
  {
    std::unique_lock lock{g_jobLock};
    if (!(target.key == p->sceneKey && p->frontScene.exchange(true, std::memory_order_relaxed))) {
      ask_front(p, target, id);
      g_asked.fetch_add(1, std::memory_order_relaxed);
      g_jobCv.notify_all();
    }
    const auto done = [&] {
      state = pipeline_state_for(id, target);
      return state == 1 || state == -1;
    };
    if (boundUs == UINT32_MAX)
      g_doneCv.wait(lock, done);
    else if (!g_doneCv.wait_for(lock, std::chrono::microseconds(boundUs), done))
      state = 0;
  }
  const auto us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
  if (state == 0) {
    g_bounded.fetch_add(1, std::memory_order_relaxed);
    return 0;
  }
  const uint64_t nth = g_waitCount.fetch_add(1, std::memory_order_relaxed);
  g_waitUs.fetch_add(us, std::memory_order_relaxed);
  if (us >= 20000 && nth < 64)  // (a stall a player would see: told with its cause, the first ones)
    std::fprintf(stderr, "[fzr-core] pipeline %u WAITED FOR %.1f ms at a draw (%s; its target layout %016llx, %s)\n", id, us / 1000.0,
                 now == 0 ? "asked ahead, moved to the front" : "not asked ahead: made in front", (unsigned long long)target.key,
                 target.key == p->sceneKey ? "the scene's at its registration" : "NOT the scene's at its registration");
  return state;
}
void pipeline_job(void (*run)(void* user), void* user, bool front) noexcept {
  {
    std::lock_guard lock{g_jobLock};
    makers_up();
    (front ? g_front : g_back).push_back(Job{.run = run, .user = user});
    g_jobsAsked.fetch_add(1, std::memory_order_relaxed);
    g_kindAsked[1].fetch_add(1, std::memory_order_relaxed);
  }
  g_jobCv.notify_all();
}
void pipeline_job_ahead(void (*run)(void* user), void* user) noexcept {
  {
    std::lock_guard lock{g_jobLock};
    makers_up();
    g_later.push_back(Job{.run = run, .user = user, .ahead = true});
    g_jobsAsked.fetch_add(1, std::memory_order_relaxed);
    g_kindAsked[1].fetch_add(1, std::memory_order_relaxed);
  }
  g_jobCv.notify_all();
}
void pipeline_job_front(void* user) noexcept {
  {
    std::lock_guard lock{g_jobLock};
    for (auto it = g_later.begin(); it != g_later.end(); ++it)
      if (it->p == nullptr && it->user == user) {
        Job j = *it;
        j.ahead = false;  // (needed now: it holds the cover like any draw's ask)
        g_later.erase(it);
        g_front.push_back(j);
        break;
      }
  }
  g_jobCv.notify_all();
}
bool draws_wait_for_pipelines() noexcept {
  static const bool always = [] {
    const char* a = std::getenv("AURORA_TEST_LOCKSTEP");
    const char* b = std::getenv("AURORA_DRAWS_BLOCKING");
    return (a != nullptr && a[0] == '1') || (b != nullptr && b[0] == '1');
  }();
  return always || gfx::draws_blocking();
}
// ---- THE COVER (nogx6v, main's (a); batch.hpp "THE COVER") ----
namespace {
std::atomic<uint64_t> g_coverLeft{0};                       // since the start
std::atomic<uint32_t> g_coverTold{0};                       // (nogx6y) left-outs after the lift told in the log
std::atomic<uint64_t> g_coverLeftAt{UINT64_MAX};            // at the cover's lift (UINT64_MAX: not lifted yet)
uint64_t g_coverLeftSeen = 0;                               // (render worker) at the last ask
std::atomic<uint64_t> g_coverMadeAt{0}, g_coverHeldAsks{0};
std::atomic<double> g_coverLiftMs{-1};
// (nogx10, THE OWNER'S UP-FRONT PREPARATION, always) every job holds the cover: nothing told is made after it
std::atomic<uint32_t> g_prepareTold{0};
bool cover_waits_for_makers() noexcept {
  // (render1-a3k: bit 4, the walk from the disc's GMA files learnt, when it runs: disc_walk.hpp; render1-vk89: bit 1, the engine's,
  // is gone with the engine)
  const uint32_t told = disc_walk::on() ? 6u : 2u;
  if ((g_prepareTold.load(std::memory_order_acquire) & told) != told) {
    if (gfx::ms_since_process_start() < 20000.0)
      return true;  // (nogx11: the preparation's forms not all queued yet)
    // (a host that names no set, or a drawer that never hands over: not waited for past 20 s, said loudly)
    if (const uint32_t was = g_prepareTold.fetch_or(told); (was & told) != told)
      std::fprintf(stderr, "[fzr-core] !!! the up-front preparation: no hand-over of %s within 20 s: the cover no longer waits for it !!!\n",
                   (was & 2u) == 0 ? "the route's forms" : "the disc walk's forms");
  }
  // (nogx11 / nogxG, the owner 2026-11-23: "NOTHING is made in the background after the lift": under it every job holds)
  for (const auto* q : {&g_front, &g_back, &g_frontLater, &g_later})
    if (!q->empty())
      return true;
  for (uint32_t i = 0; i < g_makerCount; ++i)
    if (g_makers[i].busy.load(std::memory_order_relaxed))
      return true;
  // (render1-vk13) under AURORA_BACKEND=vk the forms told are made on the backend's own makers: the cover holds for them too
  return vk::making_ahead();
}
// (nogxG, the owner 2026-11-23: every Options layout made UNDER the ring, nothing made after the lift) the host's own hold: it has
// more to ask of the makers under the cover (the other target layouts: cover_more, batch.hpp)
std::atomic<bool> g_coverMore{false};
int cover_ready(int phase) noexcept {
  if (phase == 1) {  // (the veil lifted: count from here)
    g_coverMore.store(false, std::memory_order_relaxed);
    g_coverHolding.store(false, std::memory_order_relaxed);
    rec::fallback_cover_lifted();  // (nogx10: the record fallbacks after the cover counted apart)
    uint64_t none = UINT64_MAX;
    if (g_coverLeftAt.compare_exchange_strong(none, g_coverLeft.load())) {
      g_coverMadeAt.store(g_made.load());
      g_coverLiftMs.store(gfx::ms_since_process_start());
      if (!lift_mark("the cover lifted: the picture shown"))
        std::fprintf(stderr, "%s\n", lift_line("the cover lifted: the picture shown").c_str());
      std::fprintf(stderr, "%s\n", source_line().c_str());
      // (render1-vk21) the backend's makers at the lift: every pipeline told ahead must be made by now (main's ruling, 11-26)
      std::fprintf(stderr, "[vk] at the cover's lift (%.0f ms): %s\n", g_coverLiftMs.load(), vk::pipelines_line().c_str());
      thread::times_line("at the cover's lift");  // (AURORA_THREAD_TIMES=1: the start's CPU by thread)
      vk::probe_ask("at the cover's lift");  // (amd-0731: the black-screen probe: what reached the screen, now and 5 s later)
    }
    if (g_lcUp.exchange(false, std::memory_order_acq_rel)) {  // (render1 step 3 P5 part 2: THE LAYOUT COVER's lift)
      const uint64_t made = g_made.load();
      g_lcMadeAt.store(made), g_lcLeftAt.store(g_coverLeft.load());
      g_lcLiftMs.store(gfx::ms_since_process_start());
      std::fprintf(stderr, "[fzr-core] THE LAYOUT COVER: lifted for target layout %016llx at %.0f ms, %.0f ms after it went up: %llu pipelines "
                   "made under it (%llu jobs asked under it), %llu true frames held for fzr's since the start\n",
                   (unsigned long long)g_lcNext.load(), g_lcLiftMs.load(), g_lcLiftMs.load() - g_lcUpMs.load(),
                   (unsigned long long)(made - g_lcMadeFrom.load()), (unsigned long long)(g_jobsAsked.load() - g_lcAskedFrom.load()),
                   (unsigned long long)g_coverHeldAsks.load());
    }
    return 1;
  }
  // (nogx6y: the cover waits for what would be left out)
  const uint64_t left = g_coverLeft.load(std::memory_order_relaxed);
  const bool quiet = left == g_coverLeftSeen;
  g_coverLeftSeen = left;
  bool idle;
  {
    std::lock_guard lock{g_jobLock};
    idle = !cover_waits_for_makers();
  }
  // (render1-vk25) and last the pipeline caches written, once, still under the cover (vk.hpp caches_settled)
  if (quiet && idle && !g_coverMore.load(std::memory_order_acquire) && vk::caches_settled())
    return 1;
  g_coverHeldAsks.fetch_add(1, std::memory_order_relaxed);
  return 0;
}
// (at the library's load) fzr's say in the start's veil: the cover lifts only on a frame with nothing of fzr's left out, and
// nothing on the makers (the screen's told-ahead sets and kept forms made).
struct CoverRegistration {
  CoverRegistration() { gfx::set_veil_ready(&cover_ready); }
} g_coverRegistration;
}  // namespace
uint8_t pipeline_source(uint8_t src) noexcept {
  const uint8_t was = t_src;
  t_src = src;
  return was;
}
uint8_t pipeline_source_now() noexcept { return t_src; }
std::string source_line() {
  static const char* const names[8] = {"other", "walk", "kept", "kept-twin", "uber", "imm", "seed", "?"};
  std::lock_guard lock{g_srcLock};
  std::string t = fmt::format("[fzr-core] (render1-a3l probe) THE PIPELINES BY SOURCE at {:.0f} ms: layouts", gfx::ms_since_process_start());
  for (uint32_t k = 0; k < 6 && g_srcKeys[k] != 0; ++k)
    t += fmt::format(" {}={:016x}", k, g_srcKeys[k]);
  t += fmt::format("; immediate-route jobs {}; by source (registered | jobs/made/make-ms a layout):", g_srcRun);
  for (uint32_t s = 0; s < 8; ++s) {
    if (g_srcReg[s] == 0)
      continue;
    t += fmt::format(" {} {} |", names[s], g_srcReg[s]);
    for (uint32_t k = 0; k < 6 && g_srcKeys[k] != 0; ++k)
      t += fmt::format(" {}/{}/{:.0f}", g_srcJobs[s][k], g_srcMade[s][k], g_srcMs[s][k]);
    t += ";";
  }
  return t + " " + gen::parts_line();
}
void prepare_told(uint32_t bit) noexcept {
  if ((g_prepareTold.fetch_or(bit, std::memory_order_acq_rel) & bit) == 0)
    std::fprintf(stderr, "[fzr-core] the up-front preparation: the %s's forms handed over, %.0f ms after the process started\n",
                 bit == 1 ? "engine" : bit == 2 ? "route" : "disc walk", gfx::ms_since_process_start());
}
void prepare_progress(uint64_t& made, uint64_t& asked) noexcept {
  made = g_made.load(std::memory_order_relaxed), asked = g_jobsAsked.load(std::memory_order_relaxed);
}
// (nogxD2, ONE BAR: the owner 2026-11-23, "it started from 0 and finished multiple times instead of showing one progress bar")
// The jobs are asked in phases (the scene's forms, then each other Options layout after the one before is made), so made / asked
// fell back at each layout. The whole: what is asked so far + the layouts still to ask, each as large as the largest layout asked
// (its jobs counted from its ask to the next's), or, before the first, as large as everything asked before it (the scene's layout:
// the same forms, plus the kept list's learning)
namespace {
std::atomic<int32_t> g_planOther{-1};      // the host's other layouts to come under the cover (prepare_plan), -1 not told
std::atomic<uint32_t> g_layoutsAsked{0};   // layout_ahead's under the cover
std::atomic<uint64_t> g_layoutFrom{0};     // g_jobsAsked at the last one's ask
std::atomic<uint64_t> g_layoutMost{0};     // the largest layout's jobs, of those asked (the last one's so far included)
}  // namespace
void prepare_plan(uint32_t otherLayouts) noexcept {
  if (g_planOther.exchange(static_cast<int32_t>(otherLayouts)) < 0)
    std::fprintf(stderr, "[fzr-core] ONE BAR: %u other target layouts planned under the cover, %llu jobs asked so far, %.0f ms after the "
                 "process started\n", otherLayouts, (unsigned long long)g_jobsAsked.load(), gfx::ms_since_process_start());
}
static void layout_asked_under_cover() noexcept {
  if (!cover_holding())
    return;
  const uint64_t now = g_jobsAsked.load(std::memory_order_relaxed);
  const uint32_t n = g_layoutsAsked.fetch_add(1, std::memory_order_relaxed);
  const uint64_t from = g_layoutFrom.exchange(now, std::memory_order_relaxed);
  if (n != 0 && now - from > g_layoutMost.load(std::memory_order_relaxed))
    g_layoutMost.store(now - from, std::memory_order_relaxed);
  std::fprintf(stderr, "[fzr-core] ONE BAR: layout %u of %d asked under the cover at %llu jobs asked (the one before: %llu), %llu made\n",
               n + 1, g_planOther.load(), (unsigned long long)now, n != 0 ? (unsigned long long)(now - from) : (unsigned long long)now,
               (unsigned long long)g_made.load());
}
void prepare_whole(uint64_t& made, uint64_t& whole) noexcept {
  if (g_lcUp.load(std::memory_order_acquire)) {  // (render1 step 3 P5 part 2: THE LAYOUT COVER's ring: its own jobs, full once switched)
    made = g_made.load(std::memory_order_relaxed) - g_lcMadeFrom.load(std::memory_order_relaxed);
    whole = std::max(made, g_jobsAsked.load(std::memory_order_relaxed) - g_lcAskedFrom.load(std::memory_order_relaxed));
    if (g_lcSwitched.load(std::memory_order_relaxed))
      whole = made = std::max<uint64_t>(made, 1);
    return;
  }
  made = g_made.load(std::memory_order_relaxed);
  const uint64_t asked = g_jobsAsked.load(std::memory_order_relaxed);
  const int32_t plan = g_planOther.load(std::memory_order_relaxed);
  const uint32_t done = g_layoutsAsked.load(std::memory_order_relaxed);
  uint64_t per = g_layoutMost.load(std::memory_order_relaxed);
  if (done != 0)
    per = std::max(per, asked - g_layoutFrom.load(std::memory_order_relaxed));  // (the one being asked now, so far)
  else
    per = asked;  // (none asked yet: as large as the scene's)
  const uint64_t left = plan > static_cast<int32_t>(done) ? static_cast<uint64_t>(plan) - done : 0;
  whole = std::max(asked, asked + left * per);
  if (!prepare_handed_over() || plan < 0)
    whole = std::max(whole, made * 20);  // (the drawers' forms or the layouts' plan not told yet: the whole unknown, at most 5% shown)
  if (!prepare_waiting())
    whole = made = std::max<uint64_t>(made, 1);  // (nothing more to make: full)
}
namespace {
struct MadeAtExit {  // (nogx10) the run's pipelines: how many jobs, and when the last one ended (the time until every one was made)
  ~MadeAtExit() {
    if (g_jobsAsked.load() != 0)
      std::fprintf(stderr, "[fzr-core] pipelines: %llu jobs asked, %llu made, the last make ended %.0f ms after the process started (every set told at the start, all held the cover)\n",
                   (unsigned long long)g_jobsAsked.load(), (unsigned long long)g_made.load(), g_lastMakeMs.load());
  }
} g_madeAtExit;
}  // namespace
// THE LAYOUT COVER (render1 step 3 P5 part 2; batch.hpp)
void layout_cover_up(uint64_t next, uint64_t from) noexcept {
  g_lcSwitched.store(false, std::memory_order_relaxed);
  g_lcNext.store(next), g_lcMadeFrom.store(g_made.load()), g_lcAskedFrom.store(g_jobsAsked.load());
  g_lcUpMs.store(gfx::ms_since_process_start());
  g_lcRaised.fetch_add(1);
  g_lcUp.store(true, std::memory_order_release);
  g_jobCv.notify_all();  // (the draws' own maker takes the background's jobs from now)
  std::fprintf(stderr, "[fzr-core] THE LAYOUT COVER: up for target layout %016llx (the scene's now %016llx) at %.0f ms: the cover and its ring "
               "are the picture until the new layout's forms are made and a frame is drawn whole on it\n",
               (unsigned long long)next, (unsigned long long)from, g_lcUpMs.load());
}
void layout_cover_switched() noexcept { g_lcSwitched.store(true, std::memory_order_relaxed); }
bool layout_cover_holding() noexcept { return g_lcUp.load(std::memory_order_acquire); }
std::string layout_cover_line() {
  if (g_lcRaised.load() == 0)
    return "THE LAYOUT COVER: never raised";
  const uint64_t at = g_lcMadeAt.load();
  if (g_lcUp.load() || at == UINT64_MAX)
    return fmt::format("THE LAYOUT COVER: raised {} time(s); the last, for {:016x}, up at {:.0f} ms and NOT LIFTED yet ({} made under it so far)",
                       g_lcRaised.load(), g_lcNext.load(), g_lcUpMs.load(), g_made.load() - g_lcMadeFrom.load());
  return fmt::format("THE LAYOUT COVER: raised {} time(s); the last, for {:016x}: up at {:.0f} ms, lifted at {:.0f} ms ({} pipelines made under "
                     "it); AFTER ITS LIFT: pipelines made {}, items left out {}", g_lcRaised.load(), g_lcNext.load(),
                     g_lcUpMs.load(), g_lcLiftMs.load(), at - g_lcMadeFrom.load(), g_made.load() - at, g_coverLeft.load() - g_lcLeftAt.load());
}
void cover_left_out(uint64_t n, const char* who, uint64_t what, const char* why) noexcept {
  const uint64_t total = g_coverLeft.fetch_add(n, std::memory_order_relaxed) + n;
  // (nogx6y, main's (3)) each left-out after the lift told with its drawer, form and cause (the first 48), (render1-a3s7, decision 37)
  // with the TOTAL left out after the lift so far; the engine's cover line ("AFTER IT LIFTED: items left out N") holds the run's total
  const uint64_t at = g_coverLeftAt.load(std::memory_order_relaxed);
  if (who != nullptr && at != UINT64_MAX) {
    const uint64_t told = g_coverTold.fetch_add(1, std::memory_order_relaxed);
    if (told < 48)
      std::fprintf(stderr, "[fzr-core] THE COVER: left out after it lifted, at %.0f ms: %llu item(s) of %s, form %016llx: %s (the total after the lift: %llu%s)\n",
                   gfx::ms_since_process_start(), (unsigned long long)n, who, (unsigned long long)what, why != nullptr ? why : "",
                   (unsigned long long)(total - std::min(total, at)), told == 47 ? "; no more told: the cover line says the run's total" : "");
  }
}
bool cover_telling() noexcept {
  // (render1-a3r6: from THE LIFT, lift_mark: the start gate's opening where it comes before the cover's lift, as the lift line counts)
  return (g_lifted.load(std::memory_order_relaxed) || g_coverLeftAt.load(std::memory_order_relaxed) != UINT64_MAX) &&
         g_coverTold.load(std::memory_order_relaxed) < 48;
}
std::string cover_line() {
  const uint64_t at = g_coverLeftAt.load();
  const uint64_t made = g_made.load();
  if (at == UINT64_MAX)
    return fmt::format("THE COVER: not lifted yet; items left out {}, pipelines made {} so far, frames held for fzr {}", g_coverLeft.load(),
                       made, g_coverHeldAsks.load());
  uint64_t later = 0;
  {
    std::lock_guard lock{g_jobLock};
    later = g_later.size() + g_frontLater.size();
  }
  return fmt::format("THE COVER{}: lifted at {:.0f} ms ({} pipelines made under it, {} true frames held for fzr's); AFTER IT LIFTED: items "
                     "left out {}, pipelines made {}; for a later screen, not made now {}; THE RUN'S MAKES: {} asked, {} made, the last ended "
                     "at {:.0f} ms", " (up-front preparation)", g_coverLiftMs.load(), g_coverMadeAt.load(),
                     g_coverHeldAsks.load(), g_coverLeft.load() - at, made - g_coverMadeAt.load(), later,
                     g_jobsAsked.load(), made, g_lastMakeMs.load()) + "; " + layout_cover_line();
}

void pipeline_prepare(uint32_t id, const gfx::RenderTargetLayout& target) noexcept {
  Pipeline* p = nullptr;
  {
    std::lock_guard lock{g_pipeLock};
    if (id == 0 || id >= g_pipes.size())
      return;
    p = g_pipes[id].get();
  }
  {
    std::lock_guard lock{p->stateLock};
    for (const auto& [key, state] : p->states)
      if (key == target.key)
        return;
    p->states.emplace_back(target.key, 0);
  }
  queue_back(p, target, id);
}
int pipeline_state_for(uint32_t id, const gfx::RenderTargetLayout& target) noexcept {
  Pipeline* p = nullptr;
  {
    std::lock_guard lock{g_pipeLock};
    if (id == 0 || id >= g_pipes.size())
      return -1;
    p = g_pipes[id].get();
  }
  if (target.key == p->sceneKey)
    return p->sceneState.load(std::memory_order_acquire);
  std::lock_guard lock{p->stateLock};
  for (const auto& [key, state] : p->states)
    if (key == target.key)
      return state;
  return -2;  // (not prepared: it would be made at its first use, on the render worker)
}
// A LAYOUT AHEAD (nogxF; batch.hpp)
void layout_ahead(const gfx::RenderTargetLayout& from, const gfx::RenderTargetLayout& next) noexcept {
  if (from.key == next.key)
    return;
  layout_asked_under_cover();  // (nogxD2: the one bar's count of the layouts asked)
  std::vector<Pipeline*> all;
  {
    std::lock_guard lock{g_pipeLock};
    all.reserve(g_pipes.size());
    for (size_t i = 1; i < g_pipes.size(); ++i)
      all.push_back(g_pipes[i].get());
  }
  // (render1-vk74) the new scene layout and the copies' layout beside it (batch.hpp copies_layout): both asked the same
  const gfx::RenderTargetLayout beside = copies_layout(next);
  const gfx::RenderTargetLayout* const nexts[2] = {&next, beside.key != next.key ? &beside : nullptr};
  size_t asked = 0;
  for (size_t i = 0; i < all.size(); ++i) {
    Pipeline* p = all[i];
    if (p == nullptr)
      continue;
    for (const gfx::RenderTargetLayout* n : nexts) {
      if (n == nullptr || p->sceneKey == n->key)
        continue;
      {
        std::lock_guard lock{p->stateLock};
        bool known = p->sceneKey == from.key, has = false;
        for (const auto& [key, state] : p->states)
          known = known || key == from.key, has = has || key == n->key;
        if (!known || has)
          continue;
        p->states.emplace_back(n->key, 0);
      }
      queue_back(p, *n, static_cast<uint32_t>(i + 1));
      ++asked;
    }
  }
  // AURORA_TEST_LAYOUT_ONE=1 (a test, nogxJ: THE HOLD FAULT's own case made on demand): where nothing was left to make for
  // `next` after the cover lifted, ONE pipeline already made for it is queued again alone (a maker finds it made at once): the
  // change must still be made within a frame or two ("made after 17 ms"), not held to its bound
  static const bool testOne = [] {
    const char* v = std::getenv("AURORA_TEST_LAYOUT_ONE");
    return v != nullptr && v[0] == '1';
  }();
  if (testOne && asked == 0 && !g_coverHolding.load(std::memory_order_relaxed))
    for (size_t i = 0; i < all.size() && asked == 0; ++i) {
      Pipeline* p = all[i];
      if (p == nullptr)
        continue;
      bool has = p->sceneKey == next.key;
      {
        std::lock_guard lock{p->stateLock};
        for (const auto& [key, state] : p->states)
          has = has || (key == next.key && state == 1);
      }
      if (!has)
        continue;
      queue_back(p, next, static_cast<uint32_t>(i + 1));
      ++asked;
      std::fprintf(stderr, "[fzr-core] AURORA_TEST_LAYOUT_ONE: pipeline %zu queued again alone for target %016llx\n", i + 1,
                   static_cast<unsigned long long>(next.key));
    }
  for (const gfx::RenderTargetLayout* n : nexts)
    if (n != nullptr)
      imm_forms::layout_ahead(*n);  // (the told sets for both: a copy target draws the same forms as the scene; render1-vk74)
  std::fprintf(stderr, "[fzr-core] A LAYOUT AHEAD: target %016llx asked (the scene's now %016llx; the copies' %016llx): %zu of the core's "
               "%zu pipelines queued for them, the route asked, %.0f ms after the process started\n", static_cast<unsigned long long>(next.key),
               static_cast<unsigned long long>(from.key), static_cast<unsigned long long>(beside.key), asked, all.size(),
               gfx::ms_since_process_start());
}
size_t layout_ahead_waiting() noexcept {
  size_t n = imm_forms::layout_ahead_pending() ? 1 : 0;
  std::lock_guard lock{g_jobLock};
  for (const auto* q : {&g_front, &g_back, &g_frontLater, &g_later})
    n += q->size();
  for (uint32_t i = 0; i < g_makerCount; ++i)
    n += g_makers[i].busy.load(std::memory_order_relaxed) ? 1u : 0u;
  return n;
}
bool cover_holding() noexcept { return g_coverHolding.load(std::memory_order_relaxed); }
void cover_more(bool more) noexcept {
  if (!more || cover_holding())
    g_coverMore.store(more, std::memory_order_release);
}
bool prepare_handed_over() noexcept {  // (render1 step 3 P5: the disc walk's hand-over too, where it runs)
  const uint32_t need = disc_walk::on() ? 6u : 2u;
  return (g_prepareTold.load(std::memory_order_acquire) & need) == need;
}
bool prepare_waiting() noexcept {
  if (!cover_holding())
    return false;
  // (render1 step 1, THE MENU START GATE) the makers asked first, the host's hold after: cover_waits_for_makers runs the 20 s guard
  // for a hand-over that never comes, and the host's hold (the other Options layouts) waits for that hand-over
  bool makers;
  {
    std::lock_guard lock{g_jobLock};
    makers = cover_waits_for_makers();
  }
  bool waiting = makers || g_coverMore.load(std::memory_order_acquire) || !vk::caches_settled();  // (render1-vk25: the caches last)
  if (waiting)
    g_prepWasWaiting.store(true, std::memory_order_relaxed);
  else if (g_prepWasWaiting.load(std::memory_order_relaxed))
    (void)lift_mark("the start gate's word: nothing left to make");
  return waiting;
}
bool lift_mark(const char* why) noexcept {
  if (g_lifted.exchange(true, std::memory_order_acq_rel))
    return false;
  for (uint32_t k = 0; k < 2; ++k)
    g_liftMade[k].store(g_kindMade[k].load(std::memory_order_relaxed), std::memory_order_relaxed);
  g_liftMs.store(gfx::ms_since_process_start(), std::memory_order_relaxed);
  std::fprintf(stderr, "%s\n", lift_line(why).c_str());
  return true;
}
bool lifted() noexcept { return g_lifted.load(std::memory_order_acquire); }
double cover_lift_ms() noexcept { return g_coverLiftMs.load(std::memory_order_relaxed); }  // (lost-1)
namespace {
std::atomic<uint64_t> g_liftFail[2];  // (render1-vk155: THE LIFT CHECK) [0] pipelines, [1] forms made after the lift, no layout cover up
}
bool lift_failing() noexcept {
  return (g_lifted.load(std::memory_order_acquire) || g_coverLeftAt.load(std::memory_order_relaxed) != UINT64_MAX) &&
         !g_lcUp.load(std::memory_order_acquire);
}
uint64_t lift_failure(bool form) noexcept { return g_liftFail[form ? 1 : 0].fetch_add(1, std::memory_order_relaxed) + 1; }
std::string lift_line(const char* when) {
  uint64_t asked[2], made[2], waiting[2] = {};
  for (uint32_t k = 0; k < 2; ++k)
    asked[k] = g_kindAsked[k].load(std::memory_order_relaxed), made[k] = g_kindMade[k].load(std::memory_order_relaxed);
  {
    std::lock_guard lock{g_jobLock};
    for (const auto* q : {&g_front, &g_back, &g_frontLater, &g_later})
      for (const auto& j : *q)
        ++waiting[job_kind(j)];
    for (uint32_t i = 0; i < g_makerCount; ++i)
      if (const Maker& m = g_makers[i]; m.busy.load(std::memory_order_relaxed)) {
        ++waiting[m.p.load(std::memory_order_relaxed) == nullptr ? 1u : 0u];
      }
  }
  std::string t = fmt::format("[fzr-core] THE LIFT LINE ({}) at {:.0f} ms: pipelines made {} of {} wanted (forms {}/{}, the "
                              "route's jobs {}/{}); waiting or being made now {} (forms {}, the route's {})",
                              when, gfx::ms_since_process_start(), made[0] + made[1], asked[0] + asked[1], made[0], asked[0], made[1],
                              asked[1], waiting[0] + waiting[1], waiting[0], waiting[1]);
  // (gpu-2) the immediate route's forms the complete seed lacks (imm_forms.cpp find: made in play; land-lib.sh seed_rule reads it)
  t += fmt::format("; the immediate forms NOT IN THE SEED (made in play) {}", imm_forms::not_in_seed());
  t += g_coverHolding.load(std::memory_order_relaxed) ? "; the start's cover still holds (the picture not shown yet)" : "; the start's cover lifted";
  if (!g_lifted.load(std::memory_order_acquire))
    return t + "; NOT LIFTED YET";
  uint64_t after[2];
  for (uint32_t k = 0; k < 2; ++k)
    after[k] = made[k] - std::min(made[k], g_liftMade[k].load(std::memory_order_relaxed));
  const uint64_t ff = g_liftFail[1].load(std::memory_order_relaxed), fp = g_liftFail[0].load(std::memory_order_relaxed);
  return t + fmt::format("; MADE AFTER THE LIFT (at {:.0f} ms) {}: forms {}, the route's jobs {}; {}",
                         g_liftMs.load(std::memory_order_relaxed), after[0] + after[1], after[0], after[1],
                         ff + fp != 0 ? fmt::format("THE LIFT CHECK FAILURE: forms {}, pipelines {} (made after the lift, no layout cover up)", ff, fp)
                                      : std::string{"THE LIFT CHECK PASS (no form or pipeline made after the lift outside a layout cover)"});
}

const char* glsl_prelude() noexcept {
  return R"(struct FzrSlot {
  vec4 mv[3];
  uint motion;
  uint flags;
  uint user0;
  uint user1;
  vec4 data[4];
};
layout(set = 0, binding = 0, std140) uniform B_fzr_camera {
  mat4 proj;
  mat4 projPrev;
  vec4 viewport;
  vec4 _pad[7];
} fzr_camera;
layout(set = 0, binding = 1, std430) readonly buffer B_fzr_corr {
  mat4 fzr_corr[];
};
layout(set = 0, binding = 2, std430) readonly buffer B_fzr_slots {
  FzrSlot fzr_slots[];
};
layout(set = 0, binding = 3, std430) readonly buffer B_fzr_prev {
  vec4 fzr_prev[][3];
};
layout(set = 0, binding = 4, std430) readonly buffer B_fzr_data {
  vec4 fzr_data[];
};
const uint FZR_CLASSES = 420u;
// (amd-6) EVERY INDEX FROM DATA KEPT INSIDE ITS ARRAY: an instance, a slot's user0 and the places read from the records are
// data, not proven inside the bound buffers by the texts; a read past a storage buffer's end is undefined without robust
// access (a player's RX 6650 XT lost the device on such a read). In range the index is unchanged (no picture changes); out of
// range the last element is read
uint fzr_si(uint s) { return min(s, uint(fzr_slots.length()) - 1u); }
uint fzr_pi(uint s) { return min(s, uint(fzr_prev.length()) - 1u); }
uint fzr_di(uint i) { return min(i, uint(fzr_data.length()) - 1u); }
// a class's row now (its row before: + FZR_CLASSES): row 0 the header, then a block of 2 FZR_CLASSES rows a screen, bound as far
// as the screens in use (one in a one-screen race); a class past them takes the last bound one's
uint fzr_class_row(uint m) {
  uint blocks = max((uint(fzr_corr.length()) - 1u) / (2u * FZR_CLASSES), 1u);
  uint c = min(m, blocks * FZR_CLASSES - 1u);
  return 1u + (c / FZR_CLASSES) * (2u * FZR_CLASSES) + c % FZR_CLASSES;
}
// x: 1 a picture between (0 a true frame), y: its index, z: its fraction of a field, w: 1 no motion this picture
vec4 fzr_picture() { return fzr_corr[0][0]; }
vec4 fzr_mv_apply(vec4 mv[3], vec4 p) { return vec4(dot(mv[0], p), dot(mv[1], p), dot(mv[2], p), 1.0); }
// (row-major matrices, as the GX uniforms: v * M is M v)
vec4 fzr_view(uint s, vec3 p) {
  FzrSlot slot = fzr_slots[fzr_si(s)];
  return fzr_mv_apply(slot.mv, vec4(p, 1.0)) * fzr_corr[fzr_class_row(slot.motion)];
}
// kSlotHidden (bit 2): not drawn this frame (batch_visible's count, or the part's own): every vertex outside the picture
bool fzr_hidden(uint s) { return (fzr_slots[fzr_si(s)].flags & 4u) != 0u; }
vec4 fzr_clip(uint s, vec3 p) {
  if (fzr_hidden(s)) {
    return vec4(2.0, 2.0, 2.0, 1.0);
  }
  return fzr_view(s, p) * fzr_camera.proj;
}
vec4 fzr_clip_prev(uint s, vec3 p) {
  FzrSlot slot = fzr_slots[fzr_si(s)];
  if (fzr_picture().x != 0.0) {
    return fzr_mv_apply(slot.mv, vec4(p, 1.0)) * fzr_corr[fzr_class_row(slot.motion) + FZR_CLASSES] * fzr_camera.proj;
  }
  return fzr_mv_apply(fzr_prev[fzr_pi(s)], vec4(p, 1.0)) * fzr_camera.projPrev;
}
// the Motion attachment's value (AURORA_MBLUR's RG16Float place: x right, y down, render pixels), as the GX shader writes it
// kSlotOverride (bit 3; sload2, batch 9): the slot's code (flags >> 8) against the picture's header (rows 1, 2: base.xy,
// step.xy; the code overridden, 1 every code, 1 on): its place before is its place now + base + code * step, whatever
// the picture (a true frame or one between) and whether held still or not (motion_override.hpp)
vec4 fzr_motion_px(vec4 cur, vec4 prev, uint s) {
  vec2 now = cur.xy / cur.w;
  vec2 then = prev.xy / prev.w;
  uint fl = fzr_slots[fzr_si(s)].flags;
  vec2 d = then - now;
  bool still = (fl & 1u) != 0u || fzr_picture().w != 0.0;
  if ((fl & 8u) != 0u) {
    vec4 o = fzr_corr[0][2];
    float code = float(fl >> 8u);
    if (o.z != 0.0 && (o.y != 0.0 || o.x == code)) {
      vec4 bs = fzr_corr[0][1];
      d = bs.xy + code * bs.zw;
      still = false;
    }
  }
  vec2 px = d * vec2(0.5, -0.5) * fzr_camera.viewport.xy;
  bool flat_draw = (fl & 2u) != 0u;
  return vec4(still ? vec2(0.0) : px, 0.0, flat_draw ? 0.0 : 1.0);
}
)";
}

namespace {
// (nogxI, P3: STATE-LESS, SORTED ITEMS) runs of items of class 1 grouped (the only way: render1-vk76, the game's order and the
// test of classes 1 and 2 are gone with AURORA_FZR_SORT)
constexpr uint32_t g_sortMode = 1;
struct SortStats {
  uint64_t versions = 0, items = 0, class1 = 0, class2 = 0, grouped = 0, moved = 0;
} g_sortSt;
}  // namespace


uint64_t core_vk_set() noexcept { return g_gpu.vkSet; }
// ---- (render1-vk85) THE WORKER's ROOM (batch.hpp) ----
namespace {
uint32_t g_streamSlots = 0, g_streamData = 0;  // (the stream thread's room at the last upload: the worker's starts there)
}
WorkerBase worker_base() noexcept { return {g_streamSlots, g_streamData, kRecords - kWorkerRecords}; }
void worker_put(const Slot* slots, const float* before, uint32_t n, const float* data, uint32_t vec4s, const float* cameras,
                uint32_t records, uint32_t maxClass) noexcept {
  if (n == 0 && vec4s == 0 && records == 0)
    return;
  make_gpu(g_streamSlots + n, g_streamData + vec4s);
  if (n != 0) {
    write_core(g_gpu.vkSlots, uint64_t{g_streamSlots} * kSlotBytes, slots, uint64_t{n} * kSlotBytes);
    if (screen::motion_asked())  // (each slot's before, as the rows' owner keeps them)
      write_core(g_gpu.vkPrev, uint64_t{g_streamSlots} * kPrevBytes, before, uint64_t{n} * kPrevBytes);
  }
  if (vec4s != 0)
    write_core(g_gpu.vkData, uint64_t{g_streamData} * 16, data, uint64_t{vec4s} * 16);
  for (uint32_t r = 0; r < records && r < kWorkerRecords; ++r)
    put(g_gpu.vkCamera, uint64_t{kRecords - kWorkerRecords + r} * kRecordBytes, cameras + size_t{r} * (kRecordBytes / 4), kRecordBytes);
  g_maxClass = std::max(g_maxClass, maxClass);
}

namespace {
}  // namespace


namespace {
}  // namespace


bool core_wants_pictures() noexcept { return g_gpu.made; }

// (render1-vk118) A TRUE FRAME's CORRECTIONS: the identity, and its header a true frame's, before its walk. The stream thread's
// core_upload did this at its end ("a true frame: the corrections back to the identity") and returned early with no core frame,
// which since stage 1 was every frame (nothing set g_ever); the sweep 4278217 deleted it whole. Without it a true frame at high
// refresh read the table of the held frame's last picture between: its draws moved by that picture's corrections, and its header
// said "a picture between" (the motion blur's "before" from the between's table)
void core_true_frame() noexcept {
  if (!g_gpu.made || g_shownIdentity)
    return;
  const uint32_t rows = std::min(g_maxClass + 1, g_gpu.blocks * motion::Count);
  for (uint32_t b = 0; b * motion::Count < rows; ++b) {
    const uint32_t n = std::min(rows - b * motion::Count, motion::Count);
    put(g_gpu.vkCorr, block_at(b), g_identityTable.data(), uint64_t{n} * 64);
    put(g_gpu.vkCorr, block_at(b) + kTableBytes, g_identityTable.data(), uint64_t{n} * 64);
  }
  for (uint32_t c = 0; c < rows; ++c)
    std::memcpy(&g_shown[c * 16], kOne, 64);
  g_shownIdentity = true;
  float header[16] = {};
  std::memcpy(header + 4, g_over, sizeof g_over);
  put(g_gpu.vkCorr, kHeaderAt, header, 64);
  g_corrBytes.fetch_add(uint64_t{rows} * 128 + 64, std::memory_order_relaxed);
}

void core_picture(const float (*cur)[16], const float (*before)[16], uint32_t index, float fraction) noexcept {
  if (!g_gpu.made)
    return;
  stagecpu::Scope stage{"core_picture"};
  const uint32_t rows = std::min(g_maxClass + 1, g_gpu.blocks * motion::Count);
  for (uint32_t b = 0; b * motion::Count < rows; ++b) {
    const uint32_t n = std::min(rows - b * motion::Count, motion::Count);
    put(g_gpu.vkCorr, block_at(b), cur[b * motion::Count], uint64_t{n} * 64);
    put(g_gpu.vkCorr, block_at(b) + kTableBytes, before[b * motion::Count], uint64_t{n} * 64);
  }
  float header[16] = {1.f, static_cast<float>(index), fraction, 0.f};
  std::memcpy(header + 4, g_over, sizeof g_over);  // sload2 (batch 9): the held frame's motion override in every picture between
  put(g_gpu.vkCorr, kHeaderAt, header, 64);
  std::memcpy(g_shown.data(), cur, size_t{rows} * 64);
  g_shownIdentity = false;
  g_pictures.fetch_add(1, std::memory_order_relaxed);
  g_corrBytes.fetch_add(uint64_t{rows} * 128 + 64, std::memory_order_relaxed);
}


}  // namespace aurora::fzr
