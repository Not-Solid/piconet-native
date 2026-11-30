#include "stagelog.hpp"
#include "stall.hpp"
#include "resource_cache.hpp"
#include "render_worker.hpp"

#include "../thread.hpp"
#include "../fzr/fzr.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>


namespace aurora::gfx::render_worker {
void (*g_onIdle)() = nullptr;
namespace {
constexpr size_t QueueCapacity = 256;

BoundedQueue g_queue{QueueCapacity};
thread::Thread g_thread;
std::atomic_bool g_running = false;
std::atomic_size_t g_pendingItems = 0;
std::thread::id g_workerThreadId;
std::atomic<std::uint64_t> g_cpuCycles[5], g_cpuItems[5];  // (cpu_by_kind)

void complete_sync(const std::shared_ptr<SyncState>& sync) {
  if (!sync) {
    return;
  }
  {
    std::lock_guard lock{sync->mutex};
    sync->complete = true;
  }
  sync->cv.notify_all();
}

// Windows's multimedia scheduler (MMCSS "Games", at the task's own priority) for the worker, only with AURORA_RENDER_MMCSS=1 (a test):
// at 240 a picture between must be drawn within its 4.17 ms, and on a busy PC the thread waited for a CPU as long as it ran. But in
// the menu's demo a worker in MMCSS drew fewer pictures between and left frames not drawn: with the game's thread at normal priority
// ~4480 -> ~1180 pictures in 30 s (the b88b8fe landing's start check: 1130 frames not drawn), and with the game's thread in MMCSS too
// 3752 -> 2115 with 0 -> 10 frames not drawn (btwcpu z2, 2026-11-18; likely the worker's busy waits holding a core at that priority).
void join_mmcss_if_wanted() {
  if (const char* v = std::getenv("AURORA_RENDER_MMCSS"); v != nullptr && v[0] == '1')
    std::fprintf(stderr, "[render-worker] MMCSS %s (AURORA_RENDER_MMCSS=1)\n", thread::join_mmcss_games(0));
}

// FAULT 6's worker split (stall.hpp WorkerFrame): one line when the items from one true frame's end to the next (its begin, its
// passes, its end, and the redraw's pictures between drawn meanwhile as other work) took over 100 ms, or one item did
namespace {
constexpr std::uint64_t kStallNs = 100'000'000;
std::uint32_t s_stallLines = 0;
void stall_frame_end() {
  auto& w = stall::g_wf;
  std::uint64_t all = 0;
  for (auto n : w.ns)
    all += n;
  char askers[512] = "none";
  {
    std::lock_guard lock{stall::g_askers.m};
    int k = 0;
    for (int i = 0; i < stall::g_askers.n && k < static_cast<int>(sizeof askers) - 1; ++i)
      k += std::snprintf(askers + k, sizeof askers - k, "%s%s %u (missed %u)", i ? ", " : "", stall::g_askers.rows[i].name,
                         stall::g_askers.rows[i].asked, stall::g_askers.rows[i].missed);
    stall::g_askers.n = 0;
  }
  if ((all > kStallNs || w.longestNs > kStallNs) && s_stallLines < 40) {
    ++s_stallLines;
    static const char* const kKind[] = {"begin", "encode pass", "end frame", "other work", "shutdown"};
    char pass[16] = "";
    if (w.longestKind == 1)
      std::snprintf(pass, sizeof pass, " %u", w.longestPass);
    std::fprintf(stderr,
                 "[stall] the render worker: a true frame's items (and the pictures between since the one before) took %.1f ms (the longest: %s%s, %.1f ms): begin %.1f, encode passes "
                 "%.1f (%u), end frame %.1f, other work %.1f (%u); inside: Submit %.1f ms (%u), the events taken %.1f ms (%u); made on "
                 "the worker: Dawn's cache asked %u, missed %u (each a pipeline or shader compiled), written %u (%llu bytes); bind "
                 "groups %llu (every thread); textures %u (the largest %ux%u); the worker's own CPU %.0f Mcycles in the longest item, %.0f in all; "
                 "meanwhile on the other threads Dawn's cache asked %llu, missed %llu, written %llu; by thread: %s\n",
                 all / 1e6, kKind[w.longestKind], pass, w.longestNs / 1e6, w.ns[0] / 1e6, w.ns[1] / 1e6, w.items[1], w.ns[2] / 1e6,
                 w.ns[3] / 1e6, w.items[3], w.submitNs / 1e6, w.submits, w.eventsNs / 1e6, w.events, w.cacheAsked, w.cacheMisses,
                 w.cacheStores, static_cast<unsigned long long>(w.cacheStoreBytes),
                 static_cast<unsigned long long>(bind_groups_made() - w.bindGroupsAtStart), w.textures, w.textureW, w.textureH,
                 w.longestCycles / 1e6, w.cycles / 1e6, static_cast<unsigned long long>(stall::g_othersCache[0].load() - w.othersAtStart[0]),
                 static_cast<unsigned long long>(stall::g_othersCache[1].load() - w.othersAtStart[1]),
                 static_cast<unsigned long long>(stall::g_othersCache[2].load() - w.othersAtStart[2]), askers);
  }
  w = {};
  w.bindGroupsAtStart = bind_groups_made();
  for (int i = 0; i < 3; ++i)
    w.othersAtStart[i] = stall::g_othersCache[i].load(std::memory_order_relaxed);
}
} // namespace

void worker_main(std::stop_token token) {
  g_workerThreadId = std::this_thread::get_id();
  join_mmcss_if_wanted();
  // (render1-vk77, C9 / E6) the idle worker waits untimed: an item, the queue's close or a stop wakes it (no 1 ms poll)
  const std::stop_callback onStop{token, [] { g_queue.wake(); }};
  // (render1-vk77, E4) the per-item clocks (the stall split's, the CPU by kind's) only with the stats switch (AURORA_PART_STATS):
  // else an item is its work alone
  static const bool timed = fzr::partstats_on();

  while (true) {
    bool closed = false;
    auto item = g_queue.pop(closed, token);
    if (!item) {
      if (closed || token.stop_requested()) {
        break;
      }
      continue;
    }

    if (item->work && !timed) {
      item->work();
    } else if (item->work) {
      static const char* const kNames[] = {"w0", "w1", "w2", "w3", "w4", "w5", "w6", "w7"};
      stagelog::Scope t{kNames[static_cast<int>(item->type) & 7]};
      const std::uint64_t c0 = thread::thread_cpu_cycles();
      const auto from = stall::Clock::now();
      item->work();
      const auto kind = std::min<std::size_t>(static_cast<std::size_t>(item->type), 4);
      {
        const std::uint64_t ns = stall::ns_of(stall::Clock::now() - from), own = thread::thread_cpu_cycles() - c0;
        auto& w = stall::g_wf;
        w.ns[kind] += ns, ++w.items[kind], w.cycles += own;
        if (ns > w.longestNs)
          w.longestNs = ns, w.longestKind = static_cast<int>(kind), w.longestPass = item->passIndex, w.longestCycles = own;
        if (item->type == ItemType::EndFrame)
          stall_frame_end();
      }
      const std::uint64_t cycles = thread::thread_cpu_cycles() - c0;
      g_cpuCycles[kind].fetch_add(cycles, std::memory_order_relaxed);
      g_cpuItems[kind].fetch_add(1, std::memory_order_relaxed);
    }
    complete_sync(item->sync);
    if (g_pendingItems.fetch_sub(1, std::memory_order_acq_rel) == 1 && g_onIdle != nullptr) {
      g_onIdle();
    }
    if (item->type == ItemType::Shutdown) {
      break;
    }
  }

  g_workerThreadId = {};
}

void enqueue(QueueItem item) {
  if (is_worker_thread()) {
    if (item.work) {
      item.work();
    }
    complete_sync(item.sync);
    return;
  }

  if (!g_running.load(std::memory_order_acquire)) {
    if (item.work) {
      item.work();
    }
    complete_sync(item.sync);
    return;
  }

  g_pendingItems.fetch_add(1, std::memory_order_acq_rel);
  if (!g_queue.push(std::move(item))) {
    g_pendingItems.fetch_sub(1, std::memory_order_acq_rel);
  }
}
} // namespace

BoundedQueue::BoundedQueue(size_t capacity) : m_capacity(capacity) {}

bool BoundedQueue::push(QueueItem item) {
  std::unique_lock lock{m_mutex};
  m_notFull.wait(lock, [&] { return m_closed || m_items.size() < m_capacity; });
  if (m_closed) {
    return false;
  }
  m_items.emplace_back(std::move(item));
  lock.unlock();
  m_notEmpty.notify_one();
  return true;
}

std::optional<QueueItem> BoundedQueue::pop(bool& closed, const std::stop_token& token) {
  std::unique_lock lock{m_mutex};
  m_notEmpty.wait(lock, [&] { return m_closed || !m_items.empty() || token.stop_requested(); });
  closed = m_closed && m_items.empty();
  if (m_items.empty()) {
    return std::nullopt;
  }
  auto item = std::move(m_items.front());
  m_items.pop_front();
  lock.unlock();
  m_notFull.notify_one();
  return item;
}

void BoundedQueue::wake() {
  { std::lock_guard lock{m_mutex}; }  // (a waiter between its test and its wait sees the stop after this)
  m_notEmpty.notify_all();
}

void BoundedQueue::close() {
  {
    std::lock_guard lock{m_mutex};
    m_closed = true;
  }
  m_notEmpty.notify_all();
  m_notFull.notify_all();
}

void BoundedQueue::reset() {
  {
    std::lock_guard lock{m_mutex};
    m_items.clear();
    m_closed = false;
  }
  m_notFull.notify_all();
}

size_t BoundedQueue::size() const {
  std::lock_guard lock{m_mutex};
  return m_items.size();
}

FrameSlotPool::FrameSlotPool(size_t slotCount) : m_freeSlots(slotCount, true) {}

size_t FrameSlotPool::acquire() {
  std::unique_lock lock{m_mutex};
  m_cv.wait(lock, [&] {
    for (const bool free : m_freeSlots) {
      if (free) {
        return true;
      }
    }
    return false;
  });
  for (size_t i = 0; i < m_freeSlots.size(); ++i) {
    if (m_freeSlots[i]) {
      m_freeSlots[i] = false;
      return i;
    }
  }
  return 0;
}

std::optional<size_t> FrameSlotPool::try_acquire() {
  std::lock_guard lock{m_mutex};
  for (size_t i = 0; i < m_freeSlots.size(); ++i) {
    if (m_freeSlots[i]) {
      m_freeSlots[i] = false;
      return i;
    }
  }
  return std::nullopt;
}

void FrameSlotPool::release(size_t slot) {
  {
    std::lock_guard lock{m_mutex};
    if (slot < m_freeSlots.size()) {
      m_freeSlots[slot] = true;
    }
  }
  m_cv.notify_one();
}

void FrameSlotPool::reset() {
  {
    std::lock_guard lock{m_mutex};
    std::fill(m_freeSlots.begin(), m_freeSlots.end(), true);
  }
  m_cv.notify_all();
}

size_t FrameSlotPool::free_count() const {
  std::lock_guard lock{m_mutex};
  return static_cast<size_t>(std::ranges::count(m_freeSlots, true));
}

void cpu_by_kind(std::uint64_t cycles[5], std::uint64_t items[5]) noexcept {
  for (int k = 0; k < 5; ++k)
    cycles[k] = g_cpuCycles[k].load(std::memory_order_relaxed), items[k] = g_cpuItems[k].load(std::memory_order_relaxed);
}

void initialize() {
  if (g_running.exchange(true, std::memory_order_acq_rel)) {
    return;
  }
  g_queue.reset();
  g_pendingItems.store(0, std::memory_order_release);
  g_thread = thread::start({.name = "Aurora render worker", .affinity = thread::Affinity::SharedCache}, worker_main);
}

void shutdown() {
  if (!g_running.load(std::memory_order_acquire)) {
    return;
  }
  enqueue({
      .type = ItemType::Shutdown,
  });
  if (g_thread.joinable()) {
    g_thread.join();
  }
  g_running.store(false, std::memory_order_release);
  g_queue.close();
  g_queue.reset();
  g_pendingItems.store(0, std::memory_order_release);
}

void enqueue_begin_frame(uint64_t frameId, WorkCallback work) {
  enqueue({
      .type = ItemType::BeginFrame,
      .frameId = frameId,
      .work = std::move(work),
  });
}

void enqueue_encode_pass(uint64_t frameId, uint32_t passIndex, WorkCallback work) {
  enqueue({
      .type = ItemType::EncodePass,
      .frameId = frameId,
      .passIndex = passIndex,
      .work = std::move(work),
  });
}

void enqueue_end_frame(uint64_t frameId, WorkCallback work) {
  enqueue({
      .type = ItemType::EndFrame,
      .frameId = frameId,
      .work = std::move(work),
  });
}

void enqueue_work(WorkCallback work) {
  enqueue({
      .type = ItemType::Sync,
      .work = std::move(work),
  });
}

void synchronize() {
  if (is_worker_thread()) {
    return;
  }

  auto sync = std::make_shared<SyncState>();
  enqueue({
      .type = ItemType::Sync,
      .sync = sync,
  });
  std::unique_lock lock{sync->mutex};
  sync->cv.wait(lock, [&] { return sync->complete; });
}

bool is_worker_thread() noexcept { return g_workerThreadId == std::this_thread::get_id(); }

bool is_idle() noexcept { return g_pendingItems.load(std::memory_order_acquire) == 0; }

} // namespace aurora::gfx::render_worker

namespace aurora::gfx::stall {
bool on_render_worker() noexcept { return render_worker::is_worker_thread(); }
} // namespace aurora::gfx::stall
