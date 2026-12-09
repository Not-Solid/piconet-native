// render1-vk8: the present's pace on Vulkan (pace.hpp says what and why).
#include "pace.hpp"
#include "present.hpp"
#include "present_fns.hpp"
#include "lost.hpp"  // (lost-1)
#include "../gfx/frame.hpp"  // (render1-vk77: pictures_between_asked)

#include <aurora/gfx.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace aurora::vk::pace {
namespace {
using Clock = std::chrono::steady_clock;
uint64_t now_ns() {
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count());
}

// ---- the frame's GPU times (aurora.cpp's Dawn numbers, the same meaning) ----
std::atomic<uint64_t> g_submitNs{0}, g_gpuDoneNs{0}, g_trueLagNs{0}, g_trueSubmitSeq{0}, g_trueDoneSeq{0}, g_trueExcessNs{0};

struct Item {
  VkFence fence = VK_NULL_HANDLE;
  uint64_t submitNs = 0, seq = 0;  // (seq 0: not a true frame of AURORA_PRESENT_OVERLAP's count)
};
constexpr size_t Fences = 8;  // (frames watched at once; more waiting: the frame's time not taken, counted)
struct Watch {
  std::mutex lock;
  std::condition_variable cv;
  std::thread thread;
  bool quit = false, started = false;
  VkDevice dev = VK_NULL_HANDLE;
  std::vector<VkFence> all, free;
  std::deque<Item> items;
  // the last 10 s (the line): true frames' lag, the most, frames late on the GPU (2 ms past the usual), times not taken
  uint64_t lags = 0, lagSumNs = 0, lagMostNs = 0, late = 0, notTaken = 0;
};
Watch* const g_watch = new Watch;  // (never deleted: a process that ends without shutdown runs no destructor of a running thread)

void watch_thread() {
#ifdef _WIN32
  SetThreadDescription(GetCurrentThread(), L"Aurora vk frame done");
#endif
  Watch& w = *g_watch;
  for (;;) {
    Item it;
    {
      std::unique_lock lock{w.lock};
      w.cv.wait(lock, [&] { return w.quit || !w.items.empty(); });
      if (w.items.empty())
        return;  // (quit, everything watched)
      it = w.items.front();
      w.items.pop_front();
    }
    // (asleep until the GPU has done the frame; the device idle at shutdown signals every one)
    for (;;) {
      const VkResult r = vkWaitForFences(w.dev, 1, &it.fence, VK_TRUE, 1'000'000'000ull);
      if (r == VK_ERROR_DEVICE_LOST)  // (lost-1: this watch may be the first to see a lost device: said, this thread parked)
        lost::failed("vkWaitForFences(w.dev, 1, &it.fence, VK_TRUE, 1'000'000'000ull)", r, __FILE__, __LINE__, "the frame-done watch");
      if (r != VK_TIMEOUT)
        break;
      std::lock_guard lock{w.lock};
      if (w.quit)
        break;
    }
    const uint64_t done = now_ns();
    g_gpuDoneNs.store(done, std::memory_order_release);
    if (it.seq != 0) {
      const uint64_t lag = done > it.submitNs ? done - it.submitNs : 0, was = g_trueLagNs.load(std::memory_order_relaxed);
      const uint64_t excess = was != 0 && lag > was ? lag - was : 0;
      g_trueExcessNs.store(excess, std::memory_order_relaxed);
      g_trueDoneSeq.store(it.seq, std::memory_order_release);
      g_trueLagNs.store(was == 0 ? lag : was + static_cast<uint64_t>((static_cast<int64_t>(lag) - static_cast<int64_t>(was)) / 8),
                        std::memory_order_release);
      std::lock_guard lock{w.lock};
      ++w.lags, w.lagSumNs += lag, w.lagMostNs = std::max(w.lagMostNs, lag);
      w.late += excess >= 2'000'000 ? 1 : 0;
    }
    vkResetFences(w.dev, 1, &it.fence);
    std::lock_guard lock{w.lock};
    w.free.push_back(it.fence);
  }
}

// ---- the present's latency and the shown clock (the render worker's) ----
int latency() { return 1; }  // (render1-vk76: AURORA_VK_PRESENT_LATENCY, a knob nobody set, is gone)
struct Shown {
  uint64_t lastId = 0, lastMade = 0;  // the last present's id and the swap chain it went to (made_count)
  uint64_t shownId = 0;               // the newest present known on the screen
  uint64_t lateId = 0;                // (render1-vk109) a present whose wait ran to its bound, not seen on the screen since: the screen behind
  // the clock
  double priorNs = 0;    // the display mode's refresh
  double periodNs = 0;   // as measured (0: not yet)
  uint64_t lastNs = 0, index = 0;
  std::vector<double> first;  // (no prior: the first gaps, their median the period)
  // the last 10 s
  uint64_t presents = 0, between = 0, waits = 0, past = 0, refreshes = 0, behind = 0, caught = 0;
  double heldMs = 0, heldMostMs = 0;
  Clock::time_point since{};
};
Shown g_s;
std::mutex g_clockLock;  // (the clock's three numbers for aurora_timing_shown: any thread)
uint64_t g_clockNs = 0, g_clockIndex = 0, g_clockPeriod = 0;

// a wait that blocked returned as its present reached the screen: a refresh's time
void clock_sample(uint64_t t) {
  Shown& s = g_s;
  if (s.lastNs != 0) {
    const double gap = static_cast<double>(t - s.lastNs);
    double p = s.periodNs > 0 ? s.periodNs : s.priorNs;
    if (p <= 0) {
      s.first.push_back(gap);
      if (s.first.size() == 31) {
        std::nth_element(s.first.begin(), s.first.begin() + 15, s.first.end());
        s.periodNs = s.first[15];
      }
    } else {
      const double n = std::max(1.0, std::round(gap / p));
      if (n <= 8 && std::abs(gap / n - p) < 0.1 * p)
        s.periodNs = (s.periodNs > 0 ? s.periodNs : p) + (gap / n - p) / 64;  // (followed slowly; a missed wait's gap counted by n)
      else if (s.periodNs <= 0)
        s.periodNs = p;
      s.index += static_cast<uint64_t>(n);
      s.refreshes += static_cast<uint64_t>(n);
    }
  }
  s.lastNs = t;
  std::lock_guard lock{g_clockLock};
  g_clockNs = t, g_clockIndex = s.index, g_clockPeriod = static_cast<uint64_t>(s.periodNs);
}

void say_10s() {
  Shown& s = g_s;
  const auto now = Clock::now();
  if (s.since == Clock::time_point{})
    s.since = now;
  if (now - s.since < std::chrono::seconds(10))
    return;
  uint64_t lags, lagSum, lagMost, late, notTaken;
  {
    std::lock_guard lock{g_watch->lock};
    lags = g_watch->lags, lagSum = g_watch->lagSumNs, lagMost = g_watch->lagMostNs, late = g_watch->late, notTaken = g_watch->notTaken;
    g_watch->lags = g_watch->lagSumNs = g_watch->lagMostNs = g_watch->late = g_watch->notTaken = 0;
  }
  std::fprintf(stderr,
               "[vk-pace] the last 10 s: %llu presents (%llu pictures between); latency %d: %llu waits for the present before on the screen "
               "(held %.3f ms on average, most %.3f), %llu past their bound, %llu presents not waited for with the screen behind, caught up %llu times; the shown clock: refresh %.4f ms (the display's %.4f), %llu "
               "refreshes; true frames' GPU done %.3f ms after the tail's submit on average (most %.3f, %llu), %llu late by 2 ms or more, "
               "%llu frames not timed\n",
               static_cast<unsigned long long>(s.presents), static_cast<unsigned long long>(s.between), latency(),
               static_cast<unsigned long long>(s.waits), s.waits != 0 ? s.heldMs / static_cast<double>(s.waits) : 0.0, s.heldMostMs,
               static_cast<unsigned long long>(s.past), static_cast<unsigned long long>(s.behind), static_cast<unsigned long long>(s.caught),
               s.periodNs / 1e6, s.priorNs / 1e6,
               static_cast<unsigned long long>(s.refreshes), lags != 0 ? static_cast<double>(lagSum) / static_cast<double>(lags) / 1e6 : 0.0,
               static_cast<double>(lagMost) / 1e6, static_cast<unsigned long long>(lags), static_cast<unsigned long long>(late),
               static_cast<unsigned long long>(notTaken));
  s.presents = s.between = s.waits = s.past = s.refreshes = s.behind = s.caught = 0;
  s.heldMs = s.heldMostMs = 0;
  s.since = now;
}
} // namespace

void submitted(const Dev& d, bool between) noexcept {
  const uint64_t ns = now_ns();
  g_submitNs.store(ns, std::memory_order_release);
  // (render1-vk77, C8 / E7) the empty submit and its watch only while pictures between are drawn (their ask times and the overlap read
  // the GPU's lag); at the game's rate nothing reads it
  if (!gfx::pictures_between_asked())
    return;
  const uint64_t seq = gfx::g_overlap && !between ? g_trueSubmitSeq.fetch_add(1, std::memory_order_acq_rel) + 1 : 0;
  Watch& w = *g_watch;
  VkFence fence = VK_NULL_HANDLE;
  {
    std::lock_guard lock{w.lock};
    if (!w.started) {
      w.started = true;
      w.dev = d.dev;
      const VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
      for (size_t i = 0; i < Fences; ++i) {
        VkFence f = VK_NULL_HANDLE;
        if (vkCreateFence(d.dev, &fi, nullptr, &f) == VK_SUCCESS)
          w.all.push_back(f), w.free.push_back(f);
      }
      w.thread = std::thread(watch_thread);
    }
    if (w.free.empty()) {
      ++w.notTaken;
      return;
    }
    fence = w.free.back();
    w.free.pop_back();
  }
  // (no batch: the fence signals once every submit before it in the queue is done, the tail's last)
  VkResult r = VK_SUCCESS;
  under_queue_lock(d, [&] { r = vkQueueSubmit2(d.queue, 0, nullptr, fence); });
  std::lock_guard lock{w.lock};
  if (r != VK_SUCCESS) {
    w.free.push_back(fence), ++w.notTaken;
    return;
  }
  w.items.push_back({fence, ns, seq});
  w.cv.notify_one();
}

uint64_t g_lastWaitNs = 0;  // (the render worker's) the last wait's length: aurora_timing_last_present_wait_ns

void before_acquire(VkPresentModeKHR mode) noexcept {
  Shown& s = g_s;
  g_lastWaitNs = 0;
  const int l = latency();
  if (l == 0 || s.lastId == 0 || (mode != VK_PRESENT_MODE_FIFO_KHR && mode != VK_PRESENT_MODE_FIFO_RELAXED_KHR))
    return;
  if (s.lastId + 1 <= static_cast<uint64_t>(l))
    return;  // (fewer presents made yet than the latency)
  if (s.lastMade != swapchain::made_count()) {
    s.lateId = 0;
    return;  // (presented to a swap chain made again since)
  }
  // (render1-vk109) THE SCREEN BEHIND: a present ran its wait to the bound and is not seen on the screen since. This present does not
  // wait (it would only run to its bound too: the compositor or another program holds the screen; FIFO's queue paces it); it looks,
  // without waiting, whether that present is on the screen now, and from the first that finds it so the waits go on as before. Before,
  // 30 waits in a row past their bound switched the waits off FOR THE RUN, with no way back (render1-vk107's so2 / so3 / ro1, each in a
  // stretch where something outside the build held the screen: OLD lost its pictures between in the same stretch).
  if (s.lateId != 0) {
    if (!swapchain::wait_shown(s.lateId, 0)) {
      ++s.behind;
      return;
    }
    s.shownId = std::max(s.shownId, s.lateId);
    s.lateId = 0;
    ++s.caught;
  }
  const uint64_t target = s.lastId + 1 - static_cast<uint64_t>(l);
  if (target <= s.shownId)
    return;  // (known shown already)
  const double p = s.periodNs > 0 ? s.periodNs : s.priorNs > 0 ? s.priorNs : 25e6 / 1.5;
  const uint64_t bound = static_cast<uint64_t>(std::min(1.5 * p, 25e6));
  const uint64_t t0 = now_ns();
  const bool ok = swapchain::wait_shown(target, bound);
  const uint64_t t1 = now_ns();
  g_lastWaitNs = t1 - t0;
  const double held = static_cast<double>(t1 - t0) / 1e6;
  ++s.waits, s.heldMs += held, s.heldMostMs = std::max(s.heldMostMs, held);
  if (ok) {
    s.shownId = target;
    if (t1 - t0 > 200'000)
      clock_sample(t1);  // (it blocked: it returned at the refresh that showed it)
    return;
  }
  ++s.past;
  s.lateId = target;  // (the screen behind: above)
}

void presented(uint64_t presentId, bool between) noexcept {
  Shown& s = g_s;
  if (presentId != 0)
    s.lastId = presentId, s.lastMade = swapchain::made_count();
  ++s.presents, s.between += between ? 1 : 0;
  say_10s();
}

void display_hz(double hz) noexcept {
  if (hz > 1 && std::abs(1e9 / hz - g_s.priorNs) > 1000) {
    g_s.priorNs = 1e9 / hz;
    g_s.periodNs = 0;  // (measured again from it)
    std::fprintf(stderr, "[vk-pace] the display refreshes at %.3f Hz: the shown clock's start\n", hz);
  }
}

void shutdown(const Dev& d) noexcept {
  Watch& w = *g_watch;
  {
    std::lock_guard lock{w.lock};
    if (!w.started)
      return;
    w.quit = true;
  }
  w.cv.notify_all();
  if (w.thread.joinable())
    w.thread.join();
  for (VkFence f : w.all)
    swapchain::fns().vkDestroyFence(d.dev, f, nullptr);
  w.all.clear(), w.free.clear(), w.items.clear();
  w.started = false, w.quit = false;
}

uint64_t submit_ns() noexcept { return g_submitNs.load(std::memory_order_acquire); }
uint64_t gpu_done_ns() noexcept { return g_gpuDoneNs.load(std::memory_order_acquire); }
uint64_t true_lag_ns() noexcept { return g_trueLagNs.load(std::memory_order_acquire); }
uint64_t true_submit_seq() noexcept { return g_trueSubmitSeq.load(std::memory_order_acquire); }
uint64_t true_done_seq() noexcept { return g_trueDoneSeq.load(std::memory_order_acquire); }
uint64_t true_excess_ns() noexcept { return g_trueExcessNs.load(std::memory_order_acquire); }
} // namespace aurora::vk::pace

// (aurora/gfx.h) the shown clock: the last refresh seen (steady clock ns), its index since the first, the refresh's period (ns; 0: not
// known, the host's own grid then)
extern "C" uint64_t aurora_timing_last_present_wait_ns() { return aurora::vk::pace::g_lastWaitNs; }
extern "C" void aurora_timing_shown(uint64_t* ns, uint64_t* index, uint64_t* periodNs) {
  std::lock_guard lock{aurora::vk::pace::g_clockLock};
  *ns = aurora::vk::pace::g_clockNs, *index = aurora::vk::pace::g_clockIndex, *periodNs = aurora::vk::pace::g_clockPeriod;
}
// (aurora/gfx.h; render1-vk43: here from aurora.cpp, which only forwarded them) the tail's last submit and its GPU work done; a true
// frame's (not a picture between's) GPU done after its submit, smoothed (AURORA_PRESENT_OVERLAP times pictures from it); AURORA_PACE_EVEN:
// the true frames submitted and done, counted alike, and how much longer than the usual lag the last one done took
extern "C" uint64_t aurora_timing_last_submit_ns() { return aurora::vk::pace::submit_ns(); }
extern "C" uint64_t aurora_timing_last_gpu_done_ns() { return aurora::vk::pace::gpu_done_ns(); }
extern "C" uint64_t aurora_timing_true_gpu_lag_ns() { return aurora::vk::pace::true_lag_ns(); }
extern "C" uint64_t aurora_timing_true_submit_seq() { return aurora::vk::pace::true_submit_seq(); }
extern "C" uint64_t aurora_timing_true_done_seq() { return aurora::vk::pace::true_done_seq(); }
extern "C" uint64_t aurora_timing_true_excess_ns() { return aurora::vk::pace::true_excess_ns(); }
