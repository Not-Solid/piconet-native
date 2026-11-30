// fzr::tlist (tlist.hpp): THE TYPED FRAME LIST's pool and the drain's pending pieces (nogxW, P5). CORE: nothing of a game.
#include "tlist.hpp"
#include "../vk/vk.hpp"
#include <cstdlib>
#include <cstring>

#include "stagecpu.hpp"
#include "stream.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace aurora::gx::fifo {
void drain();  // (pipe.cpp)
}

namespace aurora::fzr::tlist {
namespace {
// a buffer's room is kept in the first 4 of the 16 bytes in front of it (the pool gives the pointer after them)
constexpr uint32_t kFront = 16;  // (16: the entries' first head stays 8-aligned, and the room word has its own place)
constexpr uint32_t kKeep = 8;
std::mutex g_poolLock;
std::vector<uint8_t*> g_free;  // (the raw blocks, room in front)
std::atomic<uint64_t> g_made{0}, g_freed{0}, g_given{0}, g_reused{0};
inline uint32_t room_of(const uint8_t* block) noexcept {
  uint32_t r;
  std::memcpy(&r, block, 4);
  return r;
}

std::deque<Piece> g_pending;  // (the pipe's thread alone)
uint64_t g_pendingBytes = 0, g_mostPieces = 0, g_mostBytes = 0, g_forced = 0, g_loud = 0;
uint64_t g_handed = 0, g_handedBytes = 0, g_walked = 0, g_walkedBytes = 0;
bool g_loudNow = false;
}  // namespace

bool on() noexcept {
  static const bool v = [] {
    // (nogxC2 B2p, R1 part B: THE ONLY WAY. AURORA_FZR_TRANSPORT=0 and the stream's bytes (aurora_present_write) are gone; a traced
    // run records the entries' bytes, aurora_trace.c, and its replay hands them back as BYTES entries, tracereplay.c)
    std::fprintf(stderr, "[fzr-tlist] THE TYPED FRAME LIST (the host writes entries into the library's buffers; the only way)\n");
    return true;
  }();
  return v;
}

uint8_t* alloc(uint32_t want, uint32_t* got) noexcept {
  {
    const std::lock_guard lock{g_poolLock};
    for (size_t i = g_free.size(); i-- > 0;)  // (the newest given back first: the one most likely still in the caches)
      if (room_of(g_free[i]) >= want) {
        uint8_t* b = g_free[i];
        g_free.erase(g_free.begin() + static_cast<std::ptrdiff_t>(i));
        g_reused.fetch_add(1, std::memory_order_relaxed);
        if (got != nullptr)
          *got = room_of(b);
        return b + kFront;
      }
  }
  const uint32_t room = std::max<uint32_t>(want, 64u * 1024u);
  auto* b = static_cast<uint8_t*>(std::malloc(size_t{room} + kFront));
  if (b == nullptr) {
    if (got != nullptr)
      *got = 0;
    return nullptr;
  }
  std::memcpy(b, &room, 4);
  g_made.fetch_add(1, std::memory_order_relaxed);
  if (got != nullptr)
    *got = room;
  return b + kFront;
}

void give(uint8_t* buffer) noexcept {
  if (buffer == nullptr)
    return;
  uint8_t* b = buffer - kFront;
  g_given.fetch_add(1, std::memory_order_relaxed);
  {
    const std::lock_guard lock{g_poolLock};
    if (g_free.size() < kKeep) {
      g_free.push_back(b);
      return;
    }
    // (full: the smallest goes, so the kept ones are the ones a frame needs)
    auto it = std::min_element(g_free.begin(), g_free.end(), [](const uint8_t* x, const uint8_t* y) { return room_of(x) < room_of(y); });
    if (room_of(*it) < room_of(b))
      std::swap(*it, b);
  }
  std::free(b);
  g_freed.fetch_add(1, std::memory_order_relaxed);
}

bool pend(Piece&& piece) noexcept {
  if (piece.p == nullptr || piece.n == 0)
    return false;
  ++g_handed, g_handedBytes += piece.n;
  g_pendingBytes += piece.n;
  g_pending.push_back(std::move(piece));
  g_mostPieces = std::max<uint64_t>(g_mostPieces, g_pending.size());
  g_mostBytes = std::max(g_mostBytes, g_pendingBytes);
  if (g_pending.size() > kLoudPieces && !g_loudNow) {
    g_loudNow = true, ++g_loud;
    std::fprintf(stderr, "[fzr-tlist] LOUD: %zu pieces (%llu bytes) fed and not read (frames not drawn in a row): the bound drains "
                 "at %u pieces or %llu MB\n", g_pending.size(), (unsigned long long)g_pendingBytes, kMostPieces,
                 (unsigned long long)(kMostBytes >> 20));
  }
  if (g_pending.size() >= kMostPieces || g_pendingBytes >= kMostBytes) {
    ++g_forced;
    return true;
  }
  return false;
}

bool any_pending() noexcept { return !g_pending.empty(); }
void feed(Piece&& piece) noexcept {
  if (pend(std::move(piece)))
    gx::fifo::drain();  // (past the bound: read now; the drawing state is the one these pieces were fed under)
}

void walk_pending() noexcept {
  stagecpu::Scope stage{"dr_tlist_walk"};  // (nogxZ: once a drain; the pieces' walk whole)
  while (!g_pending.empty()) {
    Piece p = std::move(g_pending.front());
    g_pending.pop_front();
    g_pendingBytes -= p.n;
    ++g_walked, g_walkedBytes += p.n;
    stream::walk(p.p, p.n);
  }  // (each piece back to the pool as it goes)
  g_loudNow = false;
}

void line(const char* when) noexcept {
  size_t kept = 0;
  {
    const std::lock_guard lock{g_poolLock};
    kept = g_free.size();
  }
  std::fprintf(stderr,
               "[fzr-tlist] (nogxW) %s: pieces handed %llu (%llu bytes), walked %llu (%llu bytes), pending now %zu (%llu bytes), most "
               "pending at once %llu pieces / %llu bytes, drains forced by the bound %llu, LOUD stretches %llu; the pool: buffers made "
               "%llu, reused %llu, given back %llu, freed %llu, kept %zu: %s\n",
               when, (unsigned long long)g_handed, (unsigned long long)g_handedBytes, (unsigned long long)g_walked,
               (unsigned long long)g_walkedBytes, g_pending.size(), (unsigned long long)g_pendingBytes,
               (unsigned long long)g_mostPieces, (unsigned long long)g_mostBytes, (unsigned long long)g_forced,
               (unsigned long long)g_loud, (unsigned long long)g_made.load(), (unsigned long long)g_reused.load(),
               (unsigned long long)g_given.load(), (unsigned long long)g_freed.load(), kept,
               g_mostPieces <= kLoudPieces ? "PASS" : "LOUD");
}
void mem_line(const char* when) noexcept {
  vk::mem_line(when);  // (render1-vk71: AURORA_MEM_STATS: the memory by owner; nothing when off)
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS_EX pm{};
  if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm), sizeof pm))
    std::fprintf(stderr, "[fzr-mem] (nogxW) %s: the process's page faults %lu, committed now %.0f MB (peak %.0f), working set peak %.0f MB; "
                 "the typed frame list %s\n", when, static_cast<unsigned long>(pm.PageFaultCount), pm.PrivateUsage / 1048576.0,
                 pm.PeakPagefileUsage / 1048576.0, pm.PeakWorkingSetSize / 1048576.0, on() ? "on" : "off");
#else
  (void)when;
#endif
}
}  // namespace aurora::fzr::tlist
