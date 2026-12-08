// Piconet TV's live feed (tv_feed.h says what it serves and how it never stalls the game).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "tv_feed.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET sock_t;
#define TVF_BAD INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define TVF_BAD (-1)
#endif

namespace
{
using Clock = std::chrono::steady_clock;
constexpr std::size_t MOST_WAITING = 512 * 1024;   // a page with more than this not yet sent to it is dropped
constexpr std::size_t MOST_SPILL = 256 * 1024;     // the game thread's own holding while the queue's lock is busy
constexpr int MOST_PAGES = 16;
constexpr auto IDLE_EVERY = std::chrono::seconds(3);      // a comment when nothing else went to a page this long
constexpr auto ASK_WITHIN = std::chrono::seconds(5);      // a connection's request must come within this
constexpr auto FIELD_EVERY = std::chrono::milliseconds(100);
constexpr auto BIND_AGAIN = std::chrono::seconds(10);

void CloseSock(sock_t s)
{
#ifdef _WIN32
  closesocket(s);
#else
  close(s);
#endif
}

bool NonBlocking(sock_t s)
{
#ifdef _WIN32
  u_long on = 1;
  return ioctlsocket(s, FIONBIO, &on) == 0;
#else
  const int f = fcntl(s, F_GETFL, 0);
  return f >= 0 && fcntl(s, F_SETFL, f | O_NONBLOCK) == 0;
#endif
}

bool WouldBlock()
{
#ifdef _WIN32
  return WSAGetLastError() == WSAEWOULDBLOCK;
#else
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
}

long SendSome(sock_t s, const char* p, std::size_t n)
{
#ifdef _WIN32
  return send(s, p, static_cast<int>(std::min<std::size_t>(n, 1 << 20)), 0);
#else
  return static_cast<long>(send(s, p, n, MSG_NOSIGNAL));
#endif
}

struct Page
{
  sock_t s = TVF_BAD;
  std::string in, out;
  bool streaming = false, closing = false;
  Clock::time_point since, sent;
};

// the feed's thread and what it shares with the game's
std::mutex g_lock;                  // the queue and the latest field: the game's thread only try-locks it
std::string g_queue;                // messages for every page, in order
std::string g_latest;               // the latest "field" message, for a page that connects
std::atomic<bool> g_woken{false};   // a wake sent that the thread has not taken yet
std::atomic<bool> g_stop{false};
std::atomic<std::uint32_t> g_pages{0}, g_dropped{0};
std::atomic<std::uint64_t> g_messages{0}, g_bytes{0};
std::thread g_thread;
int g_port = 0;
sock_t g_wake_rx = TVF_BAD, g_wake_tx = TVF_BAD;
sockaddr_in g_wake_to{};

// the game thread's own
tv_feed_show g_last{};
bool g_have = false;
std::string g_spill;
std::uint32_t g_seq = 0;
Clock::time_point g_field_at{};
std::string g_field_key;
std::uint32_t g_pages_seen = 0;
std::string g_names[30], g_machines[30];

// the log (the program's stderr; either thread: one fprintf a line)
void Say(const char* fmt, ...)
{
  char line[256];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  std::fprintf(stderr, "piconet-native: tv feed: %s\n", line);
}

void Wake()
{
  if (g_wake_tx == TVF_BAD || g_woken.exchange(true))
    return;
  const char b = 1;
  sendto(g_wake_tx, &b, 1, 0, reinterpret_cast<const sockaddr*>(&g_wake_to), sizeof g_wake_to);
}

sock_t Listen(int port)
{
  sock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (s == TVF_BAD)
    return TVF_BAD;
  int on = 1;
#ifdef _WIN32
  setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on), sizeof on);
#else
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<std::uint16_t>(port));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // loopback only: the overlay's pages on this machine
  if (bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0 || listen(s, 8) != 0 || !NonBlocking(s))
  {
    CloseSock(s);
    return TVF_BAD;
  }
  return s;
}

void Name()
{
#ifdef _WIN32
  using SetDesc = HRESULT(WINAPI*)(HANDLE, PCWSTR);
  if (HMODULE k = GetModuleHandleW(L"kernel32.dll"))
    if (auto f = reinterpret_cast<SetDesc>(reinterpret_cast<void*>(GetProcAddress(k, "SetThreadDescription"))))
      f(GetCurrentThread(), L"piconet-tvfeed");
#else
  pthread_setname_np(pthread_self(), "piconet-tvfeed");
#endif
}

// A page's request: GET /feed (any query) is the stream; anything else a 404
void Asked(Page& p)
{
  const std::size_t end = p.in.find("\r\n\r\n");
  if (end == std::string::npos)
  {
    if (p.in.size() > 8192)
      p.closing = true, p.out.clear();
    return;
  }
  const bool feed = p.in.compare(0, 10, "GET /feed ") == 0 || p.in.compare(0, 10, "GET /feed?") == 0;
  p.in.clear();
  if (!feed)
  {
    p.out = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\nAccess-Control-Allow-Origin: *\r\n\r\n";
    p.closing = true;
    return;
  }
  p.out = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\n"
          "Access-Control-Allow-Origin: *\r\nConnection: keep-alive\r\n\r\nretry: 1000\n\n";
  {
    std::lock_guard<std::mutex> hold(g_lock);
    p.out += g_latest;
  }
  p.streaming = true;
  g_pages.fetch_add(1);
  Say("a page connected (%u now)", g_pages.load());
}

void Run()
{
  Name();
  sock_t listener = TVF_BAD;
  Clock::time_point bind_at{};
  bool said_refused = false;
  std::vector<Page> pages;
  std::string take;
  while (!g_stop.load())
  {
    const Clock::time_point now = Clock::now();
    if (listener == TVF_BAD && now >= bind_at)
    {
      listener = Listen(g_port);
      if (listener == TVF_BAD)
      {
        bind_at = now + BIND_AGAIN;
        if (!std::exchange(said_refused, true))
          Say("127.0.0.1:%d cannot be listened on (taken?): tried again every 10 s", g_port);
      }
      else
        Say("serving http://127.0.0.1:%d/feed", g_port);
    }
    fd_set rd, wr;
    FD_ZERO(&rd);
    FD_ZERO(&wr);
    sock_t most = g_wake_rx;
    FD_SET(g_wake_rx, &rd);
    if (listener != TVF_BAD)
    {
      FD_SET(listener, &rd);
      most = std::max(most, listener);
    }
    // the wait: none with nobody connected (the thread sleeps on its sockets); else the next comment or request's end
    Clock::time_point until = Clock::time_point::max();
    if (listener == TVF_BAD)
      until = bind_at;
    for (Page& p : pages)
    {
      FD_SET(p.s, &rd);
      if (!p.out.empty())
        FD_SET(p.s, &wr);
      most = std::max(most, p.s);
      until = std::min(until, p.streaming ? p.sent + IDLE_EVERY : p.since + ASK_WITHIN);
    }
    timeval tv{}, *wait = nullptr;
    if (until != Clock::time_point::max())
    {
      const auto ms = std::max<long long>(0, std::chrono::duration_cast<std::chrono::milliseconds>(until - now).count());
      tv.tv_sec = static_cast<long>(ms / 1000), tv.tv_usec = static_cast<long>((ms % 1000) * 1000);
      wait = &tv;
    }
    const int n = select(static_cast<int>(most + 1), &rd, &wr, nullptr, wait);
    if (n < 0 && !WouldBlock())
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));   // (a select that fails: a moment, then again)
      continue;
    }
    if (n > 0 && FD_ISSET(g_wake_rx, &rd))
    {
      char b[64];
      while (recv(g_wake_rx, b, sizeof b, 0) > 0)
        ;
      g_woken.store(false);
      {
        std::lock_guard<std::mutex> hold(g_lock);
        take.swap(g_queue);
      }
      for (Page& p : pages)
        if (p.streaming && !p.closing)
          p.out += take;
      take.clear();
    }
    if (n > 0 && listener != TVF_BAD && FD_ISSET(listener, &rd))
      for (;;)
      {
        const sock_t s = accept(listener, nullptr, nullptr);
        if (s == TVF_BAD)
          break;
        if (static_cast<int>(pages.size()) >= MOST_PAGES || !NonBlocking(s))
        {
          CloseSock(s);
          continue;
        }
        Page p;
        p.s = s, p.since = p.sent = Clock::now();
        pages.push_back(std::move(p));
      }
    const Clock::time_point after = Clock::now();
    for (Page& p : pages)
    {
      if (FD_ISSET(p.s, &rd))
      {
        char b[2048];
        const long got = recv(p.s, b, sizeof b, 0);
        if (got <= 0 && !(got < 0 && WouldBlock()))
          p.closing = true, p.out.clear();
        else if (got > 0 && !p.streaming)
          p.in.append(b, static_cast<std::size_t>(got)), Asked(p);
      }
      if (!p.streaming && !p.closing && after - p.since >= ASK_WITHIN)
        p.closing = true, p.out.clear();
      if (p.streaming && p.out.empty() && after - p.sent >= IDLE_EVERY)
        p.out = ": idle\n\n";   // (a comment: keeps the connection open)
      while (!p.out.empty())
      {
        const long sent = SendSome(p.s, p.out.data(), p.out.size());
        if (sent <= 0)
        {
          if (!(sent < 0 && WouldBlock()))
            p.closing = true, p.out.clear();
          break;
        }
        p.out.erase(0, static_cast<std::size_t>(sent));
        p.sent = after;
        g_bytes.fetch_add(static_cast<std::uint64_t>(sent));
      }
      if (p.out.size() > MOST_WAITING)
      {
        g_dropped.fetch_add(1);
        Say("a page that does not read is dropped (%zu bytes waiting for it)", p.out.size());
        p.closing = true, p.out.clear();
      }
    }
    for (std::size_t i = 0; i < pages.size();)
    {
      Page& p = pages[i];
      if (!p.closing || !p.out.empty())
      {
        ++i;
        continue;
      }
      if (p.streaming)
      {
        g_pages.fetch_sub(1);
        Say("a page left (%u now)", g_pages.load());
      }
      CloseSock(p.s);
      pages.erase(pages.begin() + static_cast<std::ptrdiff_t>(i));
    }
  }
  for (Page& p : pages)
    CloseSock(p.s);
  if (listener != TVF_BAD)
    CloseSock(listener);
  g_pages.store(0);
}

// ---- the messages ----
void Str(std::string& o, const char* s)
{
  o += '"';
  for (const unsigned char* c = reinterpret_cast<const unsigned char*>(s); *c; ++c)
  {
    if (*c == '"' || *c == '\\')
      o += '\\', o += static_cast<char>(*c);
    else if (*c < 0x20)
    {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", *c);
      o += b;
    }
    else
      o += static_cast<char>(*c);
  }
  o += '"';
}
void Key(std::string& o, const char* k)
{
  if (o.back() != '{' && o.back() != '[')
    o += ',';
  o += '"', o += k, o += "\":";
}
void Int(std::string& o, const char* k, long long v)
{
  Key(o, k);
  o += std::to_string(v);
}
void Real(std::string& o, const char* k, double v, int digits)
{
  char b[48];
  std::snprintf(b, sizeof b, "%.*f", digits, v);
  Key(o, k);
  o += b;
}
void Bool(std::string& o, const char* k, bool v)
{
  Key(o, k);
  o += v ? "true" : "false";
}
void Text(std::string& o, const char* k, const char* v)
{
  Key(o, k);
  Str(o, v);
}
long long Ms(std::uint32_t steps)
{
  return static_cast<long long>(steps) * 1000 / 60;
}
const char* StatusName(std::uint32_t s)
{
  return s == 1 ? "countdown" : s == 2 ? "racing" : "over";
}

std::string Field(const tv_feed_show& f, const char* phase, std::uint32_t seq)
{
  std::string o = "{";
  Int(o, "v", 1);
  Text(o, "t", "field");
  Int(o, "seq", seq);
  Text(o, "phase", phase);
  Text(o, "status", StatusName(f.status));
  if (f.status != 1)
    Int(o, "timeMs", Ms(f.steps));
  if (f.laps != 0)
    Int(o, "laps", f.laps), Int(o, "lap", f.lap);
  else
    Int(o, "racersIn", f.racers_in);
  Int(o, "racers", f.racers);
  if (f.clock)
  {
    Key(o, "clock");
    o += '{';
    Int(o, "ms", f.clock_ms);
    Text(o, "label", f.clock_label);
    if (f.clock_warn)
      Bool(o, "warn", true);
    o += '}';
  }
  if (!f.places)
    Bool(o, "places", false);
  if (f.heads != 0)
  {
    Key(o, "heads");
    o += '[';
    for (std::uint32_t h = 0; h < f.heads && h < 3; ++h)
      o += h ? "," : "", Str(o, f.head[h]);
    o += ']';
  }
  if (f.figures != 0)
  {
    Key(o, "figures");
    o += '[';
    for (std::uint32_t k = 0; k < f.figures && k < 2; ++k)
    {
      o += k ? ",{" : "{";
      Text(o, "label", f.figure_label[k]);
      Text(o, "text", f.figure_text[k]);
      o += '}';
    }
    o += ']';
  }
  if (f.follow < 30)
    Int(o, "follow", f.follow);
  Key(o, "rows");
  o += '[';
  for (std::uint32_t k = 0; k < f.count && k < 30; ++k)
  {
    const tv_feed_row& r = f.rows[k];
    o += k ? ",{" : "{";
    Int(o, "id", r.seat);
    Int(o, "place", r.place);
    if (r.seat < 30 && !g_names[r.seat].empty())
      Text(o, "name", g_names[r.seat].c_str());
    if (r.seat < 30 && !g_machines[r.seat].empty())
      Text(o, "machine", g_machines[r.seat].c_str());
    if (f.laps != 0 && r.lap != 0)
      Int(o, "lap", r.lap);
    if (r.gap_ms >= 0 && !r.out && !r.finished)
      Int(o, "gapMs", r.gap_ms);
    if (r.out)
      Bool(o, "out", true);
    if (r.finished)
      Bool(o, "finished", true), Int(o, "timeMs", r.time_ms);
    if (r.lives >= 0)
      Int(o, "lives", r.lives);
    if (r.mark[0])
      Text(o, "mark", r.mark);
    if (r.warning)
      Bool(o, "warning", true);
    if (f.heads != 0)
    {
      Key(o, "cells");
      o += '[';
      for (std::uint32_t h = 0; h < f.heads && h < 3; ++h)
        o += h ? "," : "", Str(o, r.cells[h]);
      o += ']';
    }
    if (r.at >= 0)
      Real(o, "at", r.at, 4);
    o += '}';
  }
  o += "]}";
  return o;
}

std::string Car(const tv_feed_show& f, std::uint32_t seq)
{
  const tv_feed_car& c = f.car;
  std::string o = "{";
  Int(o, "v", 1);
  Text(o, "t", "car");
  Int(o, "seq", seq);
  Int(o, "id", c.seat);
  if (f.status != 1)
    Int(o, "timeMs", Ms(f.steps));
  Real(o, "speed", std::min(9999.0, std::max(0.0, static_cast<double>(c.speed))), 1);
  Real(o, "energy", std::min(1.0, std::max(0.0, static_cast<double>(c.energy))), 3);
  Bool(o, "boost", c.boost != 0);
  if (c.lives >= 0)
    Int(o, "lives", c.lives);
  if (c.gap)
  {
    Key(o, "gap");
    o += '{';
    Int(o, "ms", c.gap_ms);
    Text(o, "to", "leader");
    o += '}';
  }
  if (c.warning)
    Bool(o, "warning", true);
  if (c.distance)
  {
    Key(o, "distance");
    o += '{';
    Int(o, "m", static_cast<long long>(c.metres + 0.5f));
    if (c.rest)
      Bool(o, "rest", true);
    o += '}';
  }
  o += '}';
  return o;
}

// what changes a field at once: the order, a lap, a racer's state, the racer followed, the race's status
std::string FieldKey(const tv_feed_show& f)
{
  std::string k;
  k.reserve(4 * f.count + 8);
  k += static_cast<char>(f.status), k += static_cast<char>(f.follow & 0xFF);
  for (std::uint32_t i = 0; i < f.count && i < 30; ++i)
    k += static_cast<char>(f.rows[i].seat), k += static_cast<char>(f.rows[i].lap),
        k += static_cast<char>(f.rows[i].out | f.rows[i].finished << 1 | f.rows[i].warning << 2),
        k += static_cast<char>(f.rows[i].lives & 0xFF), k += f.rows[i].mark[0];
  return k;
}
}  // namespace

extern "C" int tv_feed_start(int port)
{
  if (port <= 0 || g_thread.joinable())
    return 0;
#ifdef _WIN32
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
  {
    Say("WSAStartup failed: no feed");
    return -1;
  }
#endif
  // the wake: a datagram from the game's thread to the feed's own loopback socket
  g_wake_rx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  g_wake_tx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t len = sizeof a;
  if (g_wake_rx == TVF_BAD || g_wake_tx == TVF_BAD || bind(g_wake_rx, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0 ||
      getsockname(g_wake_rx, reinterpret_cast<sockaddr*>(&g_wake_to), &len) != 0 || !NonBlocking(g_wake_rx) ||
      !NonBlocking(g_wake_tx))
  {
    Say("its wake socket could not be made: no feed");
    if (g_wake_rx != TVF_BAD)
      CloseSock(g_wake_rx);
    if (g_wake_tx != TVF_BAD)
      CloseSock(g_wake_tx);
    g_wake_rx = g_wake_tx = TVF_BAD;
    return -1;
  }
  g_port = port;
  g_stop.store(false);
  g_thread = std::thread(Run);
  return 0;
}

extern "C" void tv_feed_stop(void)
{
  if (!g_thread.joinable())
    return;
  g_stop.store(true);
  g_woken.store(false);
  Wake();
  g_thread.join();
  CloseSock(g_wake_rx);
  CloseSock(g_wake_tx);
  g_wake_rx = g_wake_tx = TVF_BAD;
  std::uint32_t pages, dropped;
  std::uint64_t messages, bytes;
  tv_feed_counts(&pages, &dropped, &messages, &bytes);
  Say("stopped: %llu messages, %llu bytes sent, %u slow pages dropped", static_cast<unsigned long long>(messages),
      static_cast<unsigned long long>(bytes), dropped);
}

extern "C" void tv_feed_begin(void)
{
  g_have = false;
  g_field_key.clear();
  for (int i = 0; i < 30; ++i)
    g_names[i].clear(), g_machines[i].clear();
}

extern "C" void tv_feed_name(int seat, const char* name, const char* machine)
{
  if (seat < 0 || seat >= 30)
    return;
  g_names[seat] = name ? name : "";
  g_machines[seat] = machine ? machine : "";
}

extern "C" int tv_feed_last(tv_feed_show* out)
{
  if (!g_have)
    return 0;
  *out = g_last;
  return 1;
}

extern "C" void tv_feed_counts(std::uint32_t* pages, std::uint32_t* dropped, std::uint64_t* messages, std::uint64_t* bytes)
{
  *pages = g_pages.load(), *dropped = g_dropped.load(), *messages = g_messages.load(), *bytes = g_bytes.load();
}

extern "C" void tv_feed_frame(const tv_feed_show* show)
{
  g_last = *show;
  g_have = true;
  const std::uint32_t pages = g_pages.load(std::memory_order_relaxed);
  const bool new_page = pages > g_pages_seen;
  g_pages_seen = pages;
  if (pages == 0 || !g_thread.joinable())
  {
    g_spill.clear();
    return;   // (nobody connected: nothing written, the thread sleeps)
  }
  const tv_feed_show& f = *show;
  const char* phase = f.status == 3 ? "intermission" : "race";
  std::string add;
  const Clock::time_point now = Clock::now();
  std::string key = FieldKey(f);
  std::string field;
  if (new_page || key != g_field_key || now - g_field_at >= FIELD_EVERY)
  {
    field = "data: " + Field(f, phase, ++g_seq) + "\n\n";
    add += field;
    g_field_key.swap(key);
    g_field_at = now;
    g_messages.fetch_add(1, std::memory_order_relaxed);
  }
  if (f.status != 3 && f.car.seat < 30)
  {
    add += "data: " + Car(f, ++g_seq) + "\n\n";
    g_messages.fetch_add(1, std::memory_order_relaxed);
  }
  if (add.empty())
    return;
  if (!g_lock.try_lock())
  {
    // (the feed's thread holds it this instant: the messages go with the next frame's, never waited for)
    if (g_spill.size() + add.size() <= MOST_SPILL)
      g_spill += add;
    return;
  }
  g_queue += g_spill;
  g_queue += add;
  if (!field.empty())
    g_latest = field;
  g_lock.unlock();
  g_spill.clear();
  Wake();
}

std::string tv_feed_field_json(const tv_feed_show& show, const char* phase, std::uint32_t seq)
{
  return Field(show, phase, seq);
}

std::string tv_feed_name_of(int seat)
{
  return seat >= 0 && seat < 30 ? g_names[seat] : std::string();
}

std::string tv_feed_machine_of(int seat)
{
  return seat >= 0 && seat < 30 ? g_machines[seat] : std::string();
}
