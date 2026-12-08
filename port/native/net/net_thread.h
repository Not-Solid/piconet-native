// The native program's one network thread: it owns curl (the WebSocket to a coordinator, ws:// or wss://) and the UDP
// round trips to the relays (RelayMeasure). The frame thread talks to it through two lock-free single-producer,
// single-consumer queues and a wake-up: it never calls curl, never waits on the network and never blocks.
//   frame thread -> net thread: Command (a text frame to send, relays to measure, close, reconnect)
//   net thread -> frame thread: Event (the link opened, a text frame, the link closed, the relays' round trips)
// The thread connects, does the WebSocket handshake, sends a WebSocket ping after 20 s with nothing sent (the
// launcher's ClientWebSocket KeepAliveInterval, kKeepAliveSeconds), takes frames that come in parts (CURLE_AGAIN,
// bytesleft, fragments) and sends in parts, and connects again after a drop, waiting longer each time.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace fzgx::net
{
// A ring of slots, one producer thread and one consumer thread, no locks (an acquire/release pair a side).
template <class T>
class SpscQueue
{
public:
  explicit SpscQueue(std::size_t capacity) : size_(capacity + 1), slots_(new T[capacity + 1]) {}
  // producer: false when the ring is full (the item is left as it was)
  bool Push(T& item)
  {
    const std::size_t t = tail_.load(std::memory_order_relaxed), n = Next(t);
    if (n == head_.load(std::memory_order_acquire))
      return false;
    slots_[t] = std::move(item);
    tail_.store(n, std::memory_order_release);
    return true;
  }
  // consumer: false when the ring is empty
  bool Pop(T& out)
  {
    const std::size_t h = head_.load(std::memory_order_relaxed);
    if (h == tail_.load(std::memory_order_acquire))
      return false;
    out = std::move(slots_[h]);
    slots_[h] = T{};
    head_.store(Next(h), std::memory_order_release);
    return true;
  }
  bool Empty() const { return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire); }

private:
  std::size_t Next(std::size_t i) const { return i + 1 == size_ ? 0 : i + 1; }
  const std::size_t size_;
  std::unique_ptr<T[]> slots_;
  alignas(64) std::atomic<std::size_t> head_{0};
  alignas(64) std::atomic<std::size_t> tail_{0};
};

// A relay to measure (the lobby's RelayEndpoint with its host resolved by the session) and its answer.
struct RelayTarget
{
  std::string id, host;
  int port = 0;
};
struct RelayResult
{
  std::string id;
  std::optional<double> ms;   // the median of the answered pings; none when no ping was answered
};

struct NetCommand
{
  enum class Kind
  {
    None,
    Send,        // text: a text frame
    Measure,     // matchId, relays, timeoutMs
    Close,       // text: why; the link is closed and not opened again until Reconnect
    Reconnect,   // open the link again now (after a Close, or at once after a drop)
  };
  Kind kind = Kind::None;
  std::string text, matchId;
  std::vector<RelayTarget> relays;
  int timeoutMs = 0;
  std::uint32_t link = 0;   // Send: the link it is for (an Opened event's); a text for an older link is dropped
};

struct NetEvent
{
  enum class Kind
  {
    None,
    Opened,      // text: the server's address; the hello may go
    Text,        // text: one whole text message (at most kMostMessage + 1 bytes: one longer is cut there)
    Closed,      // text: why (the transport's words); connecting again follows unless the host closed it
    Measured,    // matchId, results (in the relays' order)
    Log,         // text: the thread's own words for the program's log (connect attempts, waits, errors)
  };
  Kind kind = Kind::None;
  std::string text, matchId;
  std::vector<RelayResult> results;
  std::uint32_t link = 0;   // Opened: the link's number (1, 2, ... one a connection)
};

struct NetOptions
{
  std::string url;                       // ws://host:port/ws or wss://host/ws
  std::string userAgent = "piconet-native";
  int keepAliveSeconds = 20;             // a WebSocket ping after this long with nothing sent
  int connectTimeoutMs = 10000;          // the TCP connect, TLS and the WebSocket handshake together
  int firstWaitMs = 1000, mostWaitMs = 30000;   // the waits before connecting again: doubled each failure, to the most
  int steadyMs = 30000;                  // a link up this long resets the waits to the first
  bool reconnect = true;                 // connect again after a drop
  std::size_t mostMessage = 1u << 20;    // a longer text is cut at mostMessage + 1 bytes (the session closes on it)
  std::string caBundle;                  // a CA bundle file for wss:// (none: the TLS library's own default)
};

class NetThread
{
public:
  NetThread();
  ~NetThread();   // Stop()
  NetThread(const NetThread&) = delete;
  NetThread& operator=(const NetThread&) = delete;

  // frame thread: the thread started (false and why when it cannot be)
  bool Start(NetOptions options, std::string* why = nullptr);
  // frame thread (or exit): the link closed (a WebSocket close frame when it is open) and the thread joined
  void Stop();

  // frame thread, never blocking: false when the queue is full (the command is dropped; the caller says so)
  bool Post(NetCommand command);
  bool Send(std::string text, std::uint32_t link);
  // frame thread, never blocking: the next event, false when there is none
  bool Poll(NetEvent& event) { return in_.Pop(event); }

  static constexpr std::size_t kQueueSlots = 4096;
  struct Impl;   // (net_thread.cpp's: the thread's own state)

private:
  void Wake();
  void Run();
  std::unique_ptr<Impl> impl_;
  SpscQueue<NetCommand> out_{kQueueSlots};
  SpscQueue<NetEvent> in_{kQueueSlots};
  std::thread thread_;
  std::atomic<bool> stop_{false};
};

// The milliseconds of a steady clock (the frame thread's and the net thread's same clock).
std::int64_t NetNowMs();
}  // namespace fzgx::net
