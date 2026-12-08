// The network thread (net_thread.h says what it is). curl's ws API in CONNECT_ONLY mode: curl_easy_perform makes the
// connection and the WebSocket handshake, then curl_ws_recv and curl_ws_send without blocking, the thread waiting in
// poll() on curl's socket, the wake-up socket and the relays' UDP sockets.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "net_thread.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cerrno>
#include <cstring>
#include <deque>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <curl/curl.h>

#include "relay_packets.g.h"

namespace fzgx::net
{
namespace
{
#if defined(_WIN32)
using Socket = SOCKET;
constexpr Socket kNoSocket = INVALID_SOCKET;
using PollFd = WSAPOLLFD;
int PollSockets(PollFd* fds, std::size_t n, int ms) { return WSAPoll(fds, static_cast<ULONG>(n), ms); }
void CloseSocket(Socket s) { closesocket(s); }
bool NonBlocking(Socket s)
{
  u_long on = 1;
  return ioctlsocket(s, FIONBIO, &on) == 0;
}
#else
using Socket = int;
constexpr Socket kNoSocket = -1;
using PollFd = pollfd;
int PollSockets(PollFd* fds, std::size_t n, int ms) { return poll(fds, static_cast<nfds_t>(n), ms); }
void CloseSocket(Socket s) { close(s); }
bool NonBlocking(Socket s)
{
  const int f = fcntl(s, F_GETFL, 0);
  return f >= 0 && fcntl(s, F_SETFL, f | O_NONBLOCK) == 0;
}
#endif

std::int64_t NowNs()
{
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// one relay's five pings (Online.Protocol RelayPing.MedianMsAsync): each waited for half a second, the median answered
struct Probe
{
  RelayTarget target;
  Socket s = kNoSocket;
  std::uint32_t nonce = 0;
  std::int64_t sentNs = 0;
  std::vector<double> samples;
  bool done = false;
};
struct Measurement
{
  std::string matchId;
  std::vector<Probe> probes;
  std::int64_t endMs = 0;   // the session's timeout (none: 5 pings x 0.5 s and a little)
};
constexpr int kPings = 5, kPingWaitMs = 500;
}  // namespace

std::int64_t NetNowMs() { return NowNs() / 1000000; }

struct NetThread::Impl
{
  NetOptions o;
  Socket wakeIn = kNoSocket, wakeOut = kNoSocket;
  // the link
  CURL* curl = nullptr;
  Socket ws = kNoSocket;
  bool open = false, held = false;   // held: the host closed it; no new attempt until Reconnect
  std::int64_t nextTryMs = 0, openedMs = 0, lastSentMs = 0, lastHeardMs = 0, lastPingMs = 0;
  int waitMs = 0;
  std::uint32_t link = 0;   // the number of the link open now (or last open)
  std::uint32_t jitter = 0x9E3779B9u;
  // what goes out, one frame after another: texts, and our pings and pongs between them, never inside one. The
  // first perhaps in part: curl took sentOff bytes of it (started: curl has its head, the frame must be finished
  // before any other; curl's own answer to a ping is off for this, CURLWS_NOAUTOPONG)
  struct Out
  {
    std::string data;
    unsigned flags = 0;   // CURLWS_TEXT, CURLWS_PING, CURLWS_PONG, CURLWS_CLOSE
    bool started = false;
  };
  std::deque<Out> sends;
  std::size_t sentOff = 0;
  std::string pingIn;   // a ping's payload as it comes (control frames are at most 125 bytes)
  bool wantWrite = false;
  int sendWaits = 0, sendStalls = 0;   // this link's sends that waited for the socket, and of them those that took
                                       // nothing (said when it ends)
  std::int64_t lastMovedMs = 0;        // the last time a send of ours moved bytes (a link sending is not dead)
  // what came in: the message being put together from its frames, and events the full queue could not take yet
  std::string message;
  bool cut = false;
  std::deque<NetEvent> waiting;
  std::vector<Measurement> measurements;
  char error[CURL_ERROR_SIZE] = {};
  // the thread's own counts (said when it stops)
  std::int64_t startMs = 0, passes = 0, pollErrors = 0, pollHangups = 0;
  int pollError = 0;
};

NetThread::NetThread() : impl_(new Impl) {}
NetThread::~NetThread() { Stop(); }

bool NetThread::Start(NetOptions options, std::string* why)
{
  auto fail = [&](const char* w) {
    if (why)
      *why = w;
    return false;
  };
  if (thread_.joinable())
    return fail("the network thread runs already");
  if (options.url.rfind("ws://", 0) != 0 && options.url.rfind("wss://", 0) != 0)
    return fail("the server's address is ws://HOST:PORT/PATH or wss://HOST/PATH");
#if defined(_WIN32)
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    return fail("WSAStartup failed");
#endif
  // the wake-up: a UDP socket on the loopback the thread waits on, and one connected to it the frame thread writes
  Impl& m = *impl_;
  m.o = std::move(options);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t len = sizeof a;
  m.wakeIn = socket(AF_INET, SOCK_DGRAM, 0);
  m.wakeOut = socket(AF_INET, SOCK_DGRAM, 0);
  if (m.wakeIn == kNoSocket || m.wakeOut == kNoSocket || bind(m.wakeIn, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 ||
      getsockname(m.wakeIn, reinterpret_cast<sockaddr*>(&a), &len) != 0 ||
      connect(m.wakeOut, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || !NonBlocking(m.wakeIn) || !NonBlocking(m.wakeOut))
  {
    if (m.wakeIn != kNoSocket)
      CloseSocket(m.wakeIn);
    if (m.wakeOut != kNoSocket)
      CloseSocket(m.wakeOut);
    m.wakeIn = m.wakeOut = kNoSocket;
    return fail("no wake-up socket on the loopback");
  }
  // the waits' spread from the clock: players dropped together must not all come back at the same moment
  const std::uint64_t t = static_cast<std::uint64_t>(NowNs());
  m.jitter = static_cast<std::uint32_t>(t ^ (t >> 32)) | 1u;
  stop_ = false;
  thread_ = std::thread([this] { Run(); });
  return true;
}

void NetThread::Stop()
{
  if (!thread_.joinable())
    return;
  stop_ = true;
  Wake();
  thread_.join();
  CloseSocket(impl_->wakeIn);
  CloseSocket(impl_->wakeOut);
  impl_->wakeIn = impl_->wakeOut = kNoSocket;
}

void NetThread::Wake()
{
  if (impl_->wakeOut != kNoSocket)
    send(impl_->wakeOut, "w", 1, 0);   // (non-blocking: a full buffer means a wake-up is pending anyway)
}

bool NetThread::Post(NetCommand command)
{
  if (!out_.Push(command))
    return false;
  Wake();
  return true;
}

bool NetThread::Send(std::string text, std::uint32_t link)
{
  NetCommand c;
  c.kind = NetCommand::Kind::Send;
  c.text = std::move(text);
  c.link = link;
  return Post(std::move(c));
}

namespace
{
// the thread's own work, on its Impl; `post` hands an event to the frame thread (held while the queue is full)
struct Worker
{
  NetThread::Impl& m;
  SpscQueue<NetEvent>& in;
  SpscQueue<NetCommand>& out;
  std::atomic<bool>& stop;

  void Post(NetEvent e)
  {
    if (!m.waiting.empty() || !in.Push(e))
      m.waiting.push_back(std::move(e));
  }
  void Say(std::string text)
  {
    NetEvent e;
    e.kind = NetEvent::Kind::Log;
    e.text = std::move(text);
    Post(std::move(e));
  }
  void Flush()
  {
    while (!m.waiting.empty() && in.Push(m.waiting.front()))
      m.waiting.pop_front();
  }

  static int Progress(void* p, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
  {
    return static_cast<Worker*>(p)->stop.load() ? 1 : 0;   // (the handshake given up when the program stops)
  }

  std::int64_t Backoff()
  {
    // doubled after each failure, to the most; a fifth either way so that many players dropped at once do not
    // all come back in the same millisecond
    m.waitMs = m.waitMs == 0 ? m.o.firstWaitMs : std::min(m.waitMs * 2, m.o.mostWaitMs);
    m.jitter = m.jitter * 1664525u + 1013904223u;
    const int spread = m.waitMs / 5;
    return m.waitMs - spread + (spread > 0 ? static_cast<int>((m.jitter >> 8) % static_cast<std::uint32_t>(2 * spread + 1)) : 0);
  }

  void Connect()
  {
    const std::int64_t t0 = NetNowMs();
    m.curl = curl_easy_init();
    if (!m.curl)
    {
      Say("curl_easy_init failed");
      m.nextTryMs = NetNowMs() + Backoff();
      return;
    }
    m.error[0] = 0;
    curl_easy_setopt(m.curl, CURLOPT_URL, m.o.url.c_str());
    curl_easy_setopt(m.curl, CURLOPT_CONNECT_ONLY, 2L);   // the handshake, then the ws API
    curl_easy_setopt(m.curl, CURLOPT_WS_OPTIONS, static_cast<long>(CURLWS_NOAUTOPONG));   // (our pongs: Receive)
    curl_easy_setopt(m.curl, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(m.o.connectTimeoutMs));
    curl_easy_setopt(m.curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(m.curl, CURLOPT_USERAGENT, m.o.userAgent.c_str());
    curl_easy_setopt(m.curl, CURLOPT_ERRORBUFFER, m.error);
    curl_easy_setopt(m.curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(m.curl, CURLOPT_XFERINFOFUNCTION, &Worker::Progress);
    curl_easy_setopt(m.curl, CURLOPT_XFERINFODATA, this);
    if (!m.o.caBundle.empty())
      curl_easy_setopt(m.curl, CURLOPT_CAINFO, m.o.caBundle.c_str());
#if defined(_WIN32)
    // Schannel: a revocation server out of reach is no reason to refuse the coordinator's certificate
    curl_easy_setopt(m.curl, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT));
#endif
    const CURLcode r = curl_easy_perform(m.curl);
    curl_socket_t s = CURL_SOCKET_BAD;
    long code = 0;
    curl_easy_getinfo(m.curl, CURLINFO_RESPONSE_CODE, &code);
    if (r == CURLE_OK)
      curl_easy_getinfo(m.curl, CURLINFO_ACTIVESOCKET, &s);
    // (a WebSocket's answer is 101: a server that answered otherwise, or not HTTP at all, is no coordinator; curl's
    // perform said OK for one, 2026-11-17, and its first receive failed: "a bad argument")
    if (r != CURLE_OK || s == CURL_SOCKET_BAD || code != 101)
    {
      std::string why = r != CURLE_OK ? std::string(m.error[0] ? m.error : curl_easy_strerror(r))
                                      : std::string("no WebSocket answer");
      while (!why.empty() && (why.back() == '\n' || why.back() == '\r'))
        why.pop_back();   // (mbedTLS's words end with a new line)
      if (code)
        why += " (HTTP " + std::to_string(code) + ")";
      curl_easy_cleanup(m.curl);
      m.curl = nullptr;
      if (stop)
        return;
      const std::int64_t wait = m.o.reconnect ? Backoff() : -1;
      Say("connecting to " + m.o.url + " failed after " + std::to_string(NetNowMs() - t0) + " ms: " + why +
          (wait >= 0 ? "; again in " + std::to_string(wait) + " ms" : "; not again (no reconnect)"));
      if (wait >= 0)
        m.nextTryMs = NetNowMs() + wait;
      else
        m.held = true;
      return;
    }
    m.ws = static_cast<Socket>(s);
    m.open = true;
    ++m.link;
    m.openedMs = m.lastSentMs = m.lastHeardMs = m.lastPingMs = NetNowMs();
    m.message.clear();
    m.cut = false;
    m.sends.clear();
    m.sentOff = 0;
    m.pingIn.clear();
    m.wantWrite = false;
    m.sendWaits = m.sendStalls = 0;
    m.lastMovedMs = m.openedMs;
    Say("connected to " + m.o.url + " in " + std::to_string(m.openedMs - t0) + " ms");
    NetEvent e;
    e.kind = NetEvent::Kind::Opened;
    e.text = m.o.url;
    e.link = m.link;
    Post(std::move(e));
  }

  // the link ends: `why` to the host; the next attempt after a wait unless the host closed it (or reconnect is off)
  void Drop(const std::string& why, bool byHost)
  {
    if (!m.open)
      return;
    if ((byHost || stop) && (m.sends.empty() || !m.sends.front().started))
    {
      // (best effort: a close frame, not inside a frame half sent; the server's log says so)
      size_t sent = 0;
      curl_ws_send(m.curl, "", 0, &sent, 0, CURLWS_CLOSE);
    }
    curl_easy_cleanup(m.curl);
    m.curl = nullptr;
    m.ws = kNoSocket;
    m.open = false;
    m.sends.clear();
    m.sentOff = 0;
    m.wantWrite = false;
    const std::int64_t now = NetNowMs();
    if (now - m.openedMs >= m.o.steadyMs)
      m.waitMs = 0;   // a link that held: the waits start again from the first
    NetEvent e;
    e.kind = NetEvent::Kind::Closed;
    e.text = why;
    Post(std::move(e));
    if (byHost || !m.o.reconnect)
      m.held = true;
    else
    {
      const std::int64_t wait = Backoff();
      m.nextTryMs = now + wait;
      Say("the link ended after " + std::to_string(now - m.openedMs) + " ms (" + why + ")" +
          (m.sendWaits ? ", its sends waited for the socket " + std::to_string(m.sendWaits) + " times (" +
                              std::to_string(m.sendStalls) + " with nothing taken)" : std::string()) +
          "; connecting again in " + std::to_string(wait) + " ms");
    }
  }

  // every whole message that has come; partial frames wait in m.message
  void Receive()
  {
    static thread_local char buf[64 * 1024];
    while (m.open && m.waiting.empty())
    {
      size_t got = 0;
      const curl_ws_frame* meta = nullptr;
      const CURLcode r = curl_ws_recv(m.curl, buf, sizeof buf, &got, &meta);
      if (r == CURLE_AGAIN)
        return;
      if (r != CURLE_OK)
      {
        Drop(r == CURLE_GOT_NOTHING ? std::string("the server closed the connection") : std::string(curl_easy_strerror(r)), false);
        return;
      }
      m.lastHeardMs = NetNowMs();
      if (!meta)
        continue;
      if (meta->flags & CURLWS_CLOSE)
      {
        Drop("the server closed the link", false);
        return;
      }
      // a control frame may come between a message's frames: a ping is answered with its payload, a pong is
      // nothing (it answered our keep-alive: lastHeardMs)
      if (meta->flags & CURLWS_PING)
      {
        if (m.pingIn.size() < 125)
          m.pingIn.append(buf, std::min<std::size_t>(got, 125 - m.pingIn.size()));
        if (meta->bytesleft == 0)
        {
          Queue(std::move(m.pingIn), CURLWS_PONG);
          m.pingIn.clear();
        }
        continue;
      }
      if (meta->flags & CURLWS_PONG)
        continue;
      if (!(meta->flags & (CURLWS_TEXT | CURLWS_BINARY | CURLWS_CONT)))
        continue;
      // a message longer than the most is cut one byte past it: the session closes on such a text
      const std::size_t room = m.o.mostMessage + 1 > m.message.size() ? m.o.mostMessage + 1 - m.message.size() : 0;
      m.message.append(buf, std::min(got, room));
      if (got > room)
        m.cut = true;
      if (meta->bytesleft == 0 && !(meta->flags & CURLWS_CONT))
      {
        if (!(meta->flags & CURLWS_BINARY))
        {
          NetEvent e;
          e.kind = NetEvent::Kind::Text;
          e.text.swap(m.message);
          Post(std::move(e));
        }
        m.message.clear();
        m.cut = false;
      }
    }
  }

  // a frame to send: a text at the end; a ping or pong as soon as no frame is half sent (after the one that is)
  void Queue(std::string data, unsigned flags)
  {
    NetThread::Impl::Out o;
    o.data = std::move(data);
    o.flags = flags;
    if (flags == CURLWS_TEXT)
      m.sends.push_back(std::move(o));
    else
    {
      auto at = m.sends.begin();
      if (at != m.sends.end() && at->started)
        ++at;
      if (flags == CURLWS_PONG)   // (one answer is enough: the latest ping's)
        for (auto i = at; i != m.sends.end(); ++i)
          if (i->flags == CURLWS_PONG)
          {
            i->data = std::move(o.data);
            return;
          }
      m.sends.insert(at, std::move(o));
    }
  }

  // the frames waiting, as far as the socket takes them; a frame curl has begun is given again from where it
  // stopped until curl has all of it (curl_ws_send: CURLE_AGAIN, or OK with less taken)
  void Transmit()
  {
    m.wantWrite = false;
    while (m.open && !m.sends.empty())
    {
      NetThread::Impl::Out& t = m.sends.front();
      t.started = true;
      size_t sent = 0;
      const CURLcode r = curl_ws_send(m.curl, t.data.data() + m.sentOff, t.data.size() - m.sentOff, &sent, 0, t.flags);
      m.sentOff += sent;
      if (sent)
        m.lastMovedMs = NetNowMs();
      if (r == CURLE_OK && m.sentOff >= t.data.size())
      {
        if (t.flags == CURLWS_TEXT)
          m.lastSentMs = NetNowMs();
        m.sends.pop_front();
        m.sentOff = 0;
        continue;
      }
      if (r == CURLE_OK || r == CURLE_AGAIN)
      {
        m.wantWrite = true;   // the rest when the socket can take it (the same remaining bytes again)
        ++m.sendWaits;
        m.sendStalls += sent == 0;
        return;
      }
      Drop(std::string("sending: ") + curl_easy_strerror(r), false);
      return;
    }
  }

  // the keep-alive: a ping after kKeepAliveSeconds with nothing sent or heard; no answer at all for three of them
  // and the link is taken as gone (ClientWebSocket's KeepAliveInterval; .NET leaves a dead link to TCP)
  void KeepAlive(std::int64_t now)
  {
    if (!m.open)
      return;
    const std::int64_t every = static_cast<std::int64_t>(m.o.keepAliveSeconds) * 1000;
    if (now - std::max(m.lastHeardMs, m.lastMovedMs) >= 3 * every)
    {
      Drop("nothing heard from the server for " + std::to_string((now - m.lastHeardMs) / 1000) + " s", false);
      return;
    }
    if (m.sends.empty() && now - std::max(m.lastSentMs, m.lastPingMs) >= every)
    {
      Queue({}, CURLWS_PING);
      m.lastPingMs = now;
      Transmit();
    }
  }

  // ---- the relays' round trips ----
  static void SendPing(Probe& p)
  {
    p.sentNs = NowNs();
    const auto bytes = relay::Encode(relay::Ping{.nonce = p.nonce, .client_ticks = p.sentNs, .token = std::nullopt});
    send(p.s, reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()), 0);
  }

  void StartMeasure(NetCommand& c)
  {
    Measurement me;
    me.matchId = c.matchId;
    const std::int64_t now = NetNowMs();
    me.endMs = now + (c.timeoutMs > 0 ? c.timeoutMs : kPings * kPingWaitMs + 500);
    for (auto& t : c.relays)
    {
      Probe p;
      p.target = t;
      // the relay's IPv4 address (RelayMeasure: the first InterNetwork one); none: this relay does not answer
      addrinfo hints{}, *res = nullptr;
      hints.ai_family = AF_INET;
      hints.ai_socktype = SOCK_DGRAM;
      const std::string port = std::to_string(t.port);
      if (t.port > 0 && t.port < 65536 && !t.host.empty() && getaddrinfo(t.host.c_str(), port.c_str(), &hints, &res) == 0 && res)
      {
        p.s = socket(AF_INET, SOCK_DGRAM, 0);
        if (p.s != kNoSocket && (connect(p.s, res->ai_addr, static_cast<int>(res->ai_addrlen)) != 0 || !NonBlocking(p.s)))
        {
          CloseSocket(p.s);
          p.s = kNoSocket;
        }
        freeaddrinfo(res);
      }
      if (p.s == kNoSocket)
        p.done = true;
      else
        SendPing(p);
      me.probes.push_back(std::move(p));
    }
    m.measurements.push_back(std::move(me));
  }

  void TickMeasures()
  {
    for (std::size_t i = 0; i < m.measurements.size();)
    {
      Measurement& me = m.measurements[i];
      const std::int64_t nowNs = NowNs(), now = nowNs / 1000000;
      bool all = true;
      for (auto& p : me.probes)
      {
        if (p.done)
          continue;
        std::uint8_t b[256];
        for (;;)
        {
          const auto n = recv(p.s, reinterpret_cast<char*>(b), sizeof b, 0);
          if (n <= 0)
            break;
          const auto pk = relay::Decode(b, static_cast<std::size_t>(n));
          const auto* pong = pk ? std::get_if<relay::Pong>(&*pk) : nullptr;
          if (pong && pong->nonce == p.nonce && !p.done)
          {
            p.samples.push_back(static_cast<double>(nowNs - p.sentNs) / 1e6);
            if (++p.nonce == kPings)
              p.done = true;
            else
              SendPing(p);
          }
        }
        if (!p.done && nowNs - p.sentNs >= static_cast<std::int64_t>(kPingWaitMs) * 1000000)
        {
          if (++p.nonce == kPings)
            p.done = true;
          else
            SendPing(p);
        }
        all = all && p.done;
      }
      if (!all && now < me.endMs && !stop)
      {
        ++i;
        continue;
      }
      NetEvent e;
      e.kind = NetEvent::Kind::Measured;
      e.matchId = me.matchId;
      for (auto& p : me.probes)
      {
        RelayResult r;
        r.id = p.target.id;
        if (!p.samples.empty())
        {
          std::sort(p.samples.begin(), p.samples.end());
          r.ms = p.samples[p.samples.size() / 2];
        }
        if (p.s != kNoSocket)
          CloseSocket(p.s);
        e.results.push_back(std::move(r));
      }
      Post(std::move(e));
      m.measurements.erase(m.measurements.begin() + static_cast<std::ptrdiff_t>(i));
    }
  }

  void Commands()
  {
    NetCommand c;
    while (out.Pop(c))
    {
      switch (c.kind)
      {
      case NetCommand::Kind::Send:
        if (m.open && c.link == m.link)
          Queue(std::move(c.text), CURLWS_TEXT);   // (a send on a link that has ended does nothing, as C#'s)
        break;
      case NetCommand::Kind::Measure:
        StartMeasure(c);
        break;
      case NetCommand::Kind::Close:
        if (m.open)
          Drop(c.text.empty() ? std::string("closed") : c.text, true);
        m.held = true;
        break;
      case NetCommand::Kind::Reconnect:
        m.held = false;
        if (!m.open)
          m.nextTryMs = 0;
        break;
      case NetCommand::Kind::None:
        break;
      }
    }
  }

  void Run()
  {
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
    {
      Say("curl_global_init failed: no network");
      return;
    }
    m.nextTryMs = 0;
    m.startMs = NetNowMs();
    while (!stop)
    {
      Flush();
      Commands();
      const std::int64_t now = NetNowMs();
      if (!m.open && !m.held && now >= m.nextTryMs)
        Connect();
      if (m.open)
      {
        Receive();
        Transmit();
        KeepAlive(NetNowMs());
      }
      TickMeasures();
      // the wait: the next attempt, the next ping or ping wait, at most a second; short while events are held
      std::int64_t wait = 1000;
      const std::int64_t t = NetNowMs();
      if (!m.open && !m.held)
        wait = std::min(wait, std::max<std::int64_t>(0, m.nextTryMs - t));
      // (the ping's time only while one can go: a text going out in parts waits for the socket, else this spins)
      if (m.open && m.sends.empty())
        wait = std::min(wait, std::max<std::int64_t>(0, static_cast<std::int64_t>(m.o.keepAliveSeconds) * 1000 -
                                                         (t - std::max(m.lastSentMs, m.lastPingMs))));
      if (!m.measurements.empty())
        wait = std::min<std::int64_t>(wait, 5);
      if (!m.waiting.empty())
        wait = std::min<std::int64_t>(wait, 2);
      PollFd fds[2 + 64];
      std::size_t n = 0;
      fds[n++] = PollFd{m.wakeIn, POLLIN, 0};
      if (m.open)
        fds[n++] = PollFd{m.ws, static_cast<short>(POLLIN | (m.wantWrite ? POLLOUT : 0)), 0};
      for (auto& me : m.measurements)
        for (auto& p : me.probes)
          if (!p.done && n < sizeof fds / sizeof fds[0])
            fds[n++] = PollFd{p.s, POLLIN, 0};
      const int ready = PollSockets(fds, n, static_cast<int>(wait));
      ++m.passes;
      if (ready < 0)
      {
#if defined(_WIN32)
        m.pollError = WSAGetLastError();
#else
        m.pollError = errno;
#endif
        ++m.pollErrors;
      }
      if (ready > 0 && m.open && (fds[1].revents & (POLLERR | POLLHUP | POLLNVAL)))
        ++m.pollHangups;
      if (fds[0].revents & POLLIN)
      {
        char sink[256];
        while (recv(m.wakeIn, sink, sizeof sink, 0) > 0)
        {
        }
      }
    }
    if (m.open)
      Drop("the program stopped", true);
    // the thread's passes: about one a second when idle, more only when the network has work (never a spin)
    Say("the network thread ran " + std::to_string(m.passes) + " passes in " + std::to_string((NetNowMs() - m.startMs) / 1000) +
        " s" + (m.pollErrors ? ", " + std::to_string(m.pollErrors) + " poll errors (last " + std::to_string(m.pollError) + ")"
                             : std::string()) +
        (m.pollHangups ? ", " + std::to_string(m.pollHangups) + " hang-ups seen" : std::string()));
    for (auto& me : m.measurements)
      for (auto& p : me.probes)
        if (p.s != kNoSocket)
          CloseSocket(p.s);
    m.measurements.clear();
    curl_global_cleanup();
  }
};
}  // namespace

void NetThread::Run()
{
  // (its name in thread lists and the program's thread lines, app/app_kdiag.cpp; Linux's 15 bytes)
#if defined(_WIN32)
  using SetDesc = HRESULT(WINAPI*)(HANDLE, PCWSTR);
  if (HMODULE k = GetModuleHandleW(L"kernel32.dll"))
    if (auto f = reinterpret_cast<SetDesc>(reinterpret_cast<void*>(GetProcAddress(k, "SetThreadDescription"))))
      f(GetCurrentThread(), L"Piconet network");
#else
  pthread_setname_np(pthread_self(), "piconet-net");
#endif
  Worker w{*impl_, in_, out_, stop_};
  w.Run();
}
}  // namespace fzgx::net
