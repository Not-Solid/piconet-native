#pragma once
// The renderer's threads (render1-vk49: ours; Aurora's Thread class and affinity code replaced): a named thread at a priority,
// optionally on the CPUs that share a cache with Aurora's thread, and the measures and priority changes below.

#include <cstdint>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>

namespace aurora::thread {

enum class Priority { Low, Normal };
// SharedCache: the CPUs sharing the largest cache with the CPU the first such thread ran on (Aurora's thread and the render
// worker: the frame's hand-over stays in one L3)
enum class Affinity { None, SharedCache };

struct Options {
  std::string name;
  Priority priority = Priority::Normal;
  Affinity affinity = Affinity::None;
};

// Applies the options to the calling thread
void set_current(const Options& options) noexcept;

// A thread that applies its options, then runs function(stop_token); std::jthread's end asks it to stop and joins
using Thread = std::jthread;
template <typename Function>
Thread start(Options options, Function&& function) {
  return Thread{[options = std::move(options), function = std::forward<Function>(function)](std::stop_token token) mutable {
    set_current(options);
    function(token);
  }};
}

// This thread only while it runs work nothing is waiting for: under the game threads when the PC is short of CPU
void set_background(bool background) noexcept;
// (nogx6p) A handle to THIS thread that another thread can lower or raise later (null elsewhere than Windows: nothing to do there),
// and that change: below normal (Aurora's compile threads' level) or normal. fzr's pipeline makers: one asked by a draw is raised
void* own_handle() noexcept;
void set_below_normal(void* handle, bool below) noexcept;

// AURORA_THREADS_UP=1 (off by default): the threads a picture waits for (the game's CPU and video threads, Aurora's FIFO,
// render, ray and motion threads), found by name, run above normal priority, so other programs' load takes from them last
void raise_picture_threads_from_env() noexcept;
// The game's picture threads (the CPU, video and main threads, the FIFO processor, the render worker, RT) above normal, once and
// never lowered: the rays' AURORA_THREADS_UP, and the CRT beam simulator while it runs (gfx/crt.cpp: a picture late by a thread
// waiting for a CPU is a scan held, and a refresh the beam misses is a flicker)
void raise_picture_threads() noexcept;

// This thread into Windows's MMCSS task "Games" (the multimedia scheduler runs it within its period whatever else the PC does),
// at the task's priority `priority` (avrt.h's AVRT_PRIORITY_*: -2 very low to 2 critical; 0 the task's own, not set), from
// avrt.dll when there (every Windows from Vista). What it did, for a log line: "Games", "Games, critical", "refused", "not there"
// (elsewhere than Windows: "no MMCSS here"). Kept for the thread's life.
const char* join_mmcss_games(int priority) noexcept;

// This thread's own CPU so far (a measure: what a stretch of work cost the thread, not the time it waited for a CPU): in cycles
// (Windows: QueryThreadCycleTime, counted at the TSC's rate), and that rate in cycles a nanosecond (from the TSC against the clock
// since the first call: ask it at the end of a run). Elsewhere nanoseconds and 1.
uint64_t thread_cpu_cycles() noexcept;
double cpu_cycles_per_ns() noexcept;

// AURORA_THREAD_TIMES=1 (a measure, off by default; Linux: /proc/self/task): one line of every thread's CPU (user + system) by
// thread name, since the line before (the first: since the start), the most first; `when` names the moment. Nothing elsewhere.
void times_line(const char* when) noexcept;

} // namespace aurora::thread
