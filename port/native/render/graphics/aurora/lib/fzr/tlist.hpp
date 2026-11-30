#pragma once
// fzr::tlist: THE TYPED FRAME LIST (nogxW, P5 of fzr2/handbacks/nogxS.md; RECORDER.md 4 step 5's transport). CORE: no game
// symbol, address, file format or rule row: entries of the host's protocol bytes, a buffer pool and the drain's pending pieces.
//
// With AURORA_FZR_TRANSPORT on (read once by the library; ON BY DEFAULT since 2026-11-23: =0 the stream exactly as before) the
// native reader writes the shown stream as ENTRIES into buffers this library owns (aurora_present_list_alloc / _put / _free), and
// hands each buffer over WHOLE (no copy into a frame vector, no 32 KiB feed into the pipe's buffer, no per-command framing by
// length tables, no copy of a packet's payload). An entry:
//   head (8 bytes, the host's byte order): u8 kind, u8 complete, u16 the command's length, u32 size (the bytes after the head)
//   then the command's ORIGINAL bytes (a host command whole and the bytes that follow it, or a run of stream bytes as they were)
// kinds: kHost (one 0x50 command and its follow), kBytes (anything else, read by stream::read as before). (Kind 2, a BP copy's 5
// bytes, went with render1-vk27: the COPY packet makes the copy; its number is given to nothing else.)
// THE ONE RULE that makes it exact by construction (stream.cpp walk): a typed entry is dispatched in place only when the stream's
// framing is idle (no command half read, no follow being taken) and the entry is whole by the reader's OWN length table; in every
// other case its original bytes are read as stream bytes. So the dispatch is the old stream's, call for call.
#include <cstddef>
#include <cstdint>

namespace aurora::fzr::tlist {
enum Kind : uint8_t { kHost = 1, kBytes = 3 };  // (kind 4, a packet's bytes in the entry, has had no writer since render1-s10j: gone)
// (render1-s10j, step 10 (a)(ii)) kPacketAt: a packet BY REFERENCE (its size 16: u64 the address of its wire bytes, 0x50 0x007C, size,
// the packet, in a buffer of this pool the host's packet queue put it in; u32 their size; u32 0): read there, no copy at the mark.
// kPacketGive: that buffer read to its end (its size 8: u64 the buffer), given back to the pool here, after every reference into it.
constexpr uint8_t kPacketAt = 5, kPacketGive = 6;
struct Head {
  uint8_t kind, complete;
  uint16_t cmdLen;
  uint32_t size;
};
static_assert(sizeof(Head) == 8, "the entry's head is 8 bytes");

// on: always (nogxC2 B2p: the only way; a traced run records the entries' bytes, aurora_trace.c); said once
bool on() noexcept;

// THE POOL (any thread; a mutex: a couple of calls a frame): a buffer of at least `want` bytes (its room in *got), given back by
// give (after the walk, or a writer's grown buffer). Kept: at most kKeep buffers; more are freed.
uint8_t* alloc(uint32_t want, uint32_t* got) noexcept;
void give(uint8_t* buffer) noexcept;

// A PIECE: a buffer handed over with `used` bytes of entries; it owns its buffer (back to the pool when it dies)
struct Piece {
  uint8_t* p = nullptr;
  uint32_t n = 0;
  uint32_t flags = 0;  // (the host's at the put: AURORA_LIST_COVER, AURORA_LIST_KEEP)
  Piece() noexcept = default;
  Piece(uint8_t* b, uint32_t used, uint32_t f = 0) noexcept : p(b), n(used), flags(f) {}
  Piece(Piece&& o) noexcept : p(o.p), n(o.n), flags(o.flags) { o.p = nullptr, o.n = 0; }
  Piece& operator=(Piece&& o) noexcept {
    if (this != &o) {
      if (p != nullptr)
        give(p);
      p = o.p, n = o.n, flags = o.flags, o.p = nullptr, o.n = 0;
    }
    return *this;
  }
  Piece(const Piece&) = delete;
  Piece& operator=(const Piece&) = delete;
  ~Piece() {
    if (p != nullptr)
      give(p);
  }
};

// THE DRAIN'S PENDING PIECES (the pipe's thread: pipe.cpp): a frame's pieces fed and not yet read (a frame not drawn waits for the
// next drain, as its bytes waited in the pipe's buffer). pend returns true when the pending pieces are past the bound (kMostPieces
// pieces or kMostBytes): the caller drains at once (the same reading: the drawing state cannot change between, every change drains
// first), so a stalled present never grows them without end. walk_pending reads them in order and gives them back.
// (render1-a3s17: the host cuts a frame's entries into pieces of ~64 KB for the pipelined decode, ~10-20 a frame: the counts x8)
constexpr uint32_t kLoudPieces = 64;  // (more pending than this, about four frames' worth: a LOUD line, once a stretch)
constexpr uint32_t kMostPieces = 512;
constexpr uint64_t kMostBytes = 64ull << 20;
bool pend(Piece&& piece) noexcept;
// (the present thread, at a frame's feed: in the pipe's thread) pend, and the pipe's drain at once when the bound says so
void feed(Piece&& piece) noexcept;
bool any_pending() noexcept;
void walk_pending() noexcept;

// the counts (the line `[fzr-tlist]`, at the reader's window and at the end): pieces / bytes handed and walked, the most pending at
// once, the drains the bound forced, the pool's buffers
void line(const char* when) noexcept;
// (both settings) the process's page faults, its commit now and at its peak, its working set's peak: `[fzr-mem]`, at the run's end
void mem_line(const char* when) noexcept;
}  // namespace aurora::fzr::tlist
