#include "pipeline_cache.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace aurora::gfx {
namespace {
std::atomic<AheadSink> g_aheadSink{nullptr};
std::atomic<bool> g_aheadAsked{false}, g_aheadTold{false};

void tell_sink() {
  const AheadSink sink = g_aheadSink.load(std::memory_order_acquire);
  if (sink == nullptr || !g_aheadAsked.load(std::memory_order_acquire) || g_aheadTold.exchange(true))
    return;
  std::fprintf(stderr, "[pipelines] the preparation makes fzr's stock and kept lists, at %.0f ms after the process started\n",
               ms_since_process_start());
  sink(nullptr, 0, "(the preparation: fzr's stock and kept lists)");
}
} // namespace

void set_pipelines_ahead_sink(AheadSink sink) {
  g_aheadSink.store(sink, std::memory_order_release);
  tell_sink();
}

void pipelines_ahead(const char* set) {
  if (set == nullptr)
    return;
  g_aheadAsked.store(true, std::memory_order_release);
  tell_sink();
}

double ms_since_process_start() {
#ifdef _WIN32
  FILETIME created, exited, kernel, user, now;
  if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user) != 0) {
    GetSystemTimeAsFileTime(&now);
    const auto ticks = [](const FILETIME& t) { return (static_cast<uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    return static_cast<double>(ticks(now) - ticks(created)) / 1e4;
  }
#endif
  static const auto loaded = std::chrono::steady_clock::now();
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - loaded).count();
}
} // namespace aurora::gfx
