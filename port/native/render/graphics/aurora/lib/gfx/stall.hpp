#pragma once
// FAULT 6's STALL LINE (render1 plan 2.1 fault 6; main 2026-11-24 01:26: it stays, always on). Paced at High refresh 240 one gap
// of 335-440 ms between two frames taken was seen in each run, on Aurora's thread (the one that takes the host's frames, decodes
// them, feeds them and hands them to the render worker). Aurora's thread reads the clock at the boundaries of one frame's way
// through it (the marks below, no other clock read); the render worker times its surface's acquire and present. When a gap
// between two takes is over 100 ms, aurora_present.cpp's take writes ONE line with the parts of the frame before: where the
// time went. Nothing else changes.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>

namespace aurora::gfx::stall {
using Clock = std::chrono::steady_clock;

// Aurora's thread, in the order a drawn frame passes them (a frame not drawn passes Take, Fed and Top only)
enum Mark : int {
  Take,      // the frame taken from the host's queue (aurora_present.cpp)
  Fed,       // its bytes fed (the settings and the window followed before)
  Drained,   // its stream decoded (aurora.cpp end_frame: gx::fifo::drain)
  Finished,  // the frame's recording finished (gfx::finish)
  Handed,    // its end handed to the render worker (gfx::end_frame returned)
  Polled,    // the window's events taken (aurora_present.cpp aurora_next_frame, before the next frame begins)
  Begun,     // the next frame begun: its frame slot and staging buffer had (the wait on the render worker and the GPU)
  Presented, // aurora_next_frame returned (aurora_present.cpp)
  Top,       // the loop's top: the frame's other work done (a readback, the redraw's notes); then the wait for the next frame
  Count
};
inline Clock::time_point g_at[Count];  // (Aurora's thread only)
inline void mark(Mark m) noexcept { g_at[m] = Clock::now(); }

// The render worker: the longest surface acquire and present since Aurora's thread last took them, in ns, and the last
// frame's number it ended (aurora.cpp's end-frame callback, gpu.cpp output_decide's acquire)
inline std::atomic<std::uint64_t> g_acquireNs{0}, g_presentNs{0}, g_workerFrame{0};
inline void most(std::atomic<std::uint64_t>& a, Clock::duration d) noexcept {
  const auto ns = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(d).count());
  std::uint64_t was = a.load(std::memory_order_relaxed);
  while (ns > was && !a.compare_exchange_weak(was, ns, std::memory_order_relaxed)) {
  }
}
// Aurora's thread, inside Begun (frame.cpp begin_frame): the wait for a frame slot (the render worker ends a frame) and the wait
// for a mapped staging buffer (the GPU's progress: its map is done when the GPU has used it)
inline Clock::duration g_slotWait{}, g_stagingWait{};

// THE RENDER WORKER'S OWN SPLIT (render1c 02:41): its items timed (the clock read at an item's start and end), summed from one end
// of a frame to the next; inside them the frame's Submit, the events taken (ProcessEvents: the map and work-done callbacks), and
// what was made on the worker: Dawn's cache asked (each pipeline or shader module made asks it: a miss is a compile), written,
// bind groups made, textures made (the largest). When the frame's items took over 100 ms, or one item did, the worker writes ONE
// line at the frame's end (render_worker.cpp). Worker only, except the counts made on it alone (is_worker_thread).
struct WorkerFrame {
  std::uint64_t ns[5]{};          // by the item's kind: begin, encode pass, end frame, other work (Sync), shutdown
  std::uint32_t items[5]{};
  std::uint64_t longestNs = 0;    // the longest item and its kind and pass, and the worker's own CPU in it (thread_cpu_cycles)
  std::uint64_t longestCycles = 0, cycles = 0;
  std::uint64_t othersAtStart[3]{};  // Dawn's cache asked / missed / written by the other threads (compile threads, Aurora's) before
  int longestKind = 0;
  std::uint32_t longestPass = 0;
  std::uint64_t submitNs = 0, eventsNs = 0;
  std::uint32_t submits = 0, events = 0;
  std::uint32_t cacheAsked = 0, cacheMisses = 0, cacheStores = 0;
  std::uint64_t cacheStoreBytes = 0;
  std::uint64_t bindGroupsAtStart = 0;
  std::uint32_t textures = 0;
  std::uint64_t textureLargest = 0;  // texels
  std::uint32_t textureW = 0, textureH = 0;
};
inline WorkerFrame g_wf;  // (the render worker only)
inline std::atomic<std::uint64_t> g_othersCache[3]{};  // Dawn's cache asked / missed / written on threads other than the worker
// ... and by which thread (its name from aurora::thread), since the worker's last frame end: gpu.cpp's cache callback adds, the
// worker's frame end takes them (render_worker.cpp). Each pipeline or shader module Dawn makes asks its cache.
struct Askers {
  std::mutex m;
  struct Row { const char* name; std::uint32_t asked, missed; } rows[8]{};
  int n = 0;
  void add(const char* name, bool missed) noexcept {
    std::lock_guard lock{m};
    for (int i = 0; i < n; ++i)
      if (rows[i].name == name) {
        ++rows[i].asked, rows[i].missed += missed ? 1 : 0;
        return;
      }
    if (n < 8)
      rows[n++] = {name, 1, missed ? 1u : 0u};
  }
};
inline Askers g_askers;
bool on_render_worker() noexcept;  // (render_worker.cpp)
inline void note_texture(std::uint32_t w, std::uint32_t h) noexcept {
  if (!on_render_worker())
    return;
  ++g_wf.textures;
  if (static_cast<std::uint64_t>(w) * h > g_wf.textureLargest)
    g_wf.textureLargest = static_cast<std::uint64_t>(w) * h, g_wf.textureW = w, g_wf.textureH = h;
}
inline std::uint64_t ns_of(Clock::duration d) noexcept {
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(d).count());
}
} // namespace aurora::gfx::stall
