// simmode.cpp: the host's mode engine for the native step (simrun --mode REPLAY): port/core's own interpreter
// (mode.cpp) over the arena, as the recomp's runner calls it at the image's host call HOST_MODE (core.cpp ModeCall:
// mode::Step). The core is started as a playback of REPLAY (fzgx::Init with the replay's file and the bundle the
// snapshot was made with: the folder of simrun's --symbols), so the race's match
// and its mode package are the ones a playback reads (boot::Get). Main memory and the locked cache are the arena's own
// bytes (the Host's Ram and Scratch); the data window is the core's ModData, filled from the arena before each call
// and written back after it, so the mode reads and writes exactly the memory it has in the recomp. Linked into simrun
// with port/core's sources, built with the sim's float rules (no contraction, no fast maths), as the runner's MSVC
// build of the same files is (/fp:precise).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <cstdint>
#include <cstdio>
#include <string>

#include "files.h"
#include "fzgx/core.h"
#include "fzgx/guest.h"
#include "fzgx/host.h"
#include "mode.h"

extern "C" {
extern __thread uint8_t* ppc_mem_bias;
extern void (*sim_host_mode)(void);
int simmode_load(const char* replay, const char* bundle);
unsigned long simmode_calls(void);
}

namespace
{
using namespace fzgx;

class ArenaHost final : public Host
{
public:
  u8* Ram() override { return ppc_mem_bias + layout::RAM; }
  u32 RamSize() override { return layout::RETAIL_RAM_SIZE; }
  u8* Scratch() override { return ppc_mem_bias + 0xE0000000u; }
  u32 ScratchSize() override { return 0x40000; }
  void RequestStop() override {}
  float EmulationSpeed() override { return 1; }
  float CpuClock() override { return 1; }
  void SetPace(float, float) override {}
  void Log(LogLevel, const std::string& text) override { std::fprintf(stderr, "simmode: %s\n", text.c_str()); }
  bool ReadGameFile(const std::string&, std::vector<u8>*) override { return false; }
};

ArenaHost s_host;
unsigned long s_calls;

// core.cpp ModeCall: mode::Step on a Guest of the host and the core's data window (quiet: the recomp's game says its
// lines once a run, which the comparison has no use for)
void HostMode()
{
  ++s_calls;
  constexpr u32 size = layout::WINDOW_END - layout::WINDOW;
  ModData& data = Data();
  data.CopyTo(layout::WINDOW, ppc_mem_bias + layout::WINDOW, size);
  {
    Guest g(s_host, data);
    mode::Step(g, true);
  }
  data.CopyFrom(ppc_mem_bias + layout::WINDOW, layout::WINDOW, size);
}
}  // namespace

int simmode_load(const char* replay, const char* bundle)
{
  Options options;
  options.play_file = replay;
  options.bundle_dir = bundle;  // (boot::ReadReplay takes the race's image from the bundle, as a playback does)
  Init(s_host, options);
  const boot::Match* m = boot::Get();
  if (!m || !m->game_mode)
  {
    std::fprintf(stderr, "simmode: %s: no race with a game mode (boot::Get)\n", replay);
    return 1;
  }
  std::fprintf(stderr, "simmode: %s: mode \"%s\" (%s)\n", replay, m->game_mode->name.c_str(),
               m->game_mode->hash.substr(0, 8).c_str());
  sim_host_mode = HostMode;
  return 0;
}

unsigned long simmode_calls(void)
{
  return s_calls;
}
