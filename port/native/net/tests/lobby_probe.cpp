// lobby_probe URL NAME SECONDS [CHAT]: the native program's Quick Play link (net_lobby.h) without the game: the frame
// thread's part at 60 frames a second for SECONDS, then the program's exit (app_lobby_stop through atexit). The lobby's
// log on stderr as the native program writes it. A test of the link against a local server (net/README.md).
// lobby_probe --raw URL SECONDS KEEPALIVE: the network thread alone (net_thread.h) for ws_edges.py: each text that
// comes is answered with "got LENGTH SHA1", the first link also sends a 12 MiB text (more than the socket holds: sends in parts); every event on stdout.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "net_lobby.h"
#include "net_thread.h"

extern "C" void net_sha1_hex(const void* data, std::uint64_t size, char hex[41]);

namespace
{
int Raw(const char* url, int seconds, int keepAlive)
{
  using namespace fzgx::net;
  NetThread net;
  NetOptions o;
  o.url = url;
  o.keepAliveSeconds = keepAlive;
  if (const char* ca = std::getenv("PICONET_CA_BUNDLE"))   // (wss:// to a test server's own certificate)
    o.caBundle = ca;
  std::string why;
  if (!net.Start(o, &why))
  {
    std::printf("start: %s\n", why.c_str());
    return 1;
  }
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
  std::uint32_t link = 0;
  while (std::chrono::steady_clock::now() < end)
  {
    NetEvent e;
    while (net.Poll(e))
    {
      switch (e.kind)
      {
      case NetEvent::Kind::Opened:
      {
        link = e.link;
        std::printf("opened link %u\n", link);
        if (link == 1)
        {
          std::string own(12u << 20, '0');
          for (std::size_t i = 0; i < own.size(); ++i)
            own[i] = static_cast<char>('0' + i % 10);
          net.Send(std::move(own), link);
        }
        break;
      }
      case NetEvent::Kind::Text:
      {
        char hex[41];
        net_sha1_hex(e.text.data(), e.text.size(), hex);
        std::printf("text %zu %.12s\n", e.text.size(), hex);
        net.Send("got " + std::to_string(e.text.size()) + " " + std::string(hex, 40), link);
        break;
      }
      case NetEvent::Kind::Closed: std::printf("closed: %s\n", e.text.c_str()); break;
      case NetEvent::Kind::Log: std::printf("%s\n", e.text.c_str()); break;
      default: break;
      }
      std::fflush(stdout);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
  net.Stop();
  return 0;
}
}  // namespace

int main(int argc, char** argv)
{
  if (argc == 5 && !std::strcmp(argv[1], "--raw"))
    return Raw(argv[2], std::atoi(argv[3]), std::atoi(argv[4]));
  if (argc < 4)
  {
    std::fprintf(stderr, "lobby_probe URL NAME SECONDS [CHAT]\nlobby_probe --raw URL SECONDS KEEPALIVE\n");
    return 2;
  }
  if (app_lobby_start(argv[1], argv[2]) != 0)
    return 1;
  if (argc > 4)
    app_lobby_chat(argv[4]);
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(std::atoi(argv[3]));
  auto next = std::chrono::steady_clock::now();
  while (std::chrono::steady_clock::now() < end)
  {
    app_lobby_frame();
    next += std::chrono::microseconds(16683);
    std::this_thread::sleep_until(next);
  }
  return 0;
}
