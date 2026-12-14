// app_core.cpp: the recomp's core (port/core) with the native arena as its Host (app_core.h says what is called
// where). The Host is tools/simmode.cpp's ArenaHost grown by what a start needs: the disc's files (the machines'
// stock textures for their colours, the course map), the log. Built with the core's sources and the sim's float
// rules (app/build.sh, build-win.sh, tools/fastbuild.py: CORE_SRC).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <random>
#include <string>
#include <vector>

#include "fzgx/aurora_switches.h"
#include "fzgx/board.h"
#include "fzgx/core.h"
#include "fzgx/guest.h"
#include "fzgx/hfr.h"
#include "fzgx/host.h"
#include "fzgx/replay_keys.h"
#include "fzgx/rollback_worker.h"
#include "fzgx/runahead.h"
#include "fzgx/loglines.h"
#include "fzgx/mode_say.h"   // (a mode's `say` line for the menu's plate over the race: app_core_mode_say)
#include "fzgx/strip.h"
#include "fzgx/replay_info.h"   // (the Replays page's playback: the header's emblems)

#include "files.h"
#include "replay.h"   // (CompactReplay: the Replays list's worker compacts what a stopped program left, app_replays_list.inc)
#include "board_net.h"
#include "page_guard.h"   // (render1-vk41: app_core_guard_faults)
#include "net_modes.h"   // (net::PracticePaused, for the pause menu: app_core_practice)
#include "rollback.h"    // (net::MODULE_POINTER, MACHINES, MACHINE_COUNT: the machines as the undo log and the board find them)
#include "internal.h"    // (net::ViewedRacer: the racer the picture follows, for app_core_race_facts_of)
#include "out_test.h"    // (the game's own verdict of a racer out, for app_core_race_facts_of)
#include "mode.h"        // (the mode's block: app_core_mode_board)
#include "mode_hud.h"    // (the display page's story records and parts: app_core_mode_board)
#include "fzgx/observer.h"   // (observer::MachineName: app_core_mode_board)
#include "fzgx/panel.h"   // (the race's status board, mapped as the launcher maps it: Mapping)

#include "app_core.h"
#include "app_music.h"
#include "app_version.h"
#include "app_tv.h"   // (Piconet TV: the watched races' director)
#include "../net/net_lobby.h"
#include "../net/tv_feed.h"   // (Piconet TV's live feed: Host::ShowTv)
#include "../sim/sim_trail.h"   // (the trails' one level: the racer's TRAIL read and kept)
#include "app_disc.h"
#include "../menu/menu_progress.h"
#include "../gfx/gfx_motion_blur.h"   // (Motion Blur Shutter's steps and its one default: numbers only)
#ifdef APP_ZSTD
#include <zstd.h>   // (Dolphin's Externals/zstd: tools/fastbuild.py ZSTD_DIR)
namespace
{
// zstd's contexts, lent for one call at a time (Host::Pack, Unpack) from a list of the process's: as many as calls ran
// at once (the game's thread, a replay's front edge, the undo log's packer), never one a thread. Until 2026-11-20 each
// thread made its own and never freed them, and every replay opened (its front edge a new thread) left a set behind
// (review 2026-11-20 item 8). Never destroyed (namespace pointers: no exit-time code frees or reads them).
template <class Ctx, Ctx* (*Make)()>
struct ZstdLent
{
  std::mutex& mutex = *new std::mutex;
  std::vector<Ctx*>& idle = *new std::vector<Ctx*>;
  std::atomic<unsigned> made{0};   // (said at the process's end: app_core_shutdown)
  Ctx* Take()
  {
    {
      const std::lock_guard lock(mutex);
      if (!idle.empty())
      {
        Ctx* c = idle.back();
        idle.pop_back();
        return c;
      }
    }
    ++made;
    return Make();
  }
  void Give(Ctx* c)
  {
    if (c == nullptr)
      return;
    const std::lock_guard lock(mutex);
    idle.push_back(c);
  }
};
ZstdLent<ZSTD_CCtx, ZSTD_createCCtx>& s_packers = *new ZstdLent<ZSTD_CCtx, ZSTD_createCCtx>;
ZstdLent<ZSTD_DCtx, ZSTD_createDCtx>& s_unpackers = *new ZstdLent<ZSTD_DCtx, ZSTD_createDCtx>;
}  // namespace
#endif
#include "hfr_blend.h"
#ifdef APP_XXHASH
#define XXH_INLINE_ALL
#include "xxhash.h"
#endif
#include "fzmode.h"   // (port/native/fzmode: --mode-file)
#include "app_json.h"   // (a player's JSON checked before picojson reads it)

// The program's own C functions take SysV's convention on Windows too (tools/winabi.py apply_cc: every definition of
// a C unit, every call through a pointer), while this file and the core are plain Windows C++ outside that rewrite.
// So what this file calls of the program, or hands it as a pointer, is declared SysV here: a Windows call into them
// put the arguments in the wrong registers and lost rsi/rdi (2026-11-14: Host::Written's gfx_mem_written told Aurora
// garbage ranges, and with the texture-write Aurora the core's Guest pointer was overwritten: a fault at the boot).
#if defined(_WIN32)
#define APP_PROGRAM_ABI __attribute__((sysv_abi))
#else
#define APP_PROGRAM_ABI
#endif

// entry_cpu.c's latched test switches (that unit is outside the SysV rewrite: this file's convention)
extern "C" int app_start_test_no_rolling_lines(void);
extern "C" int app_start_test_roll_no_runup(void);
// app_worker.cpp: the rollback worker's contexts (C++, this file's convention)
void app_worker_start();
void app_worker_after_hook();
void app_worker_stop();
void app_worker_mode();
extern "C" APP_PROGRAM_ABI void app_worker_give_up(const char* why);
// app_seam.h's two (a program unit's: called with its convention): a race start's line
extern "C" APP_PROGRAM_ABI uint32_t app_inst_now(void);   // app_races.h: the running instance, id << 16 | epoch
extern "C" APP_PROGRAM_ABI double app_seam_now(void);
extern "C" APP_PROGRAM_ABI void app_seam_waited(const char* what, double seconds);

extern "C" {
extern __thread int sim_on_worker;  // sim_arena.h: this thread runs the rollback worker's steps
extern __thread uint8_t* ppc_mem_bias;
extern "C" __thread int app_race_background;  // app_races.h: a background race never reaches the core
extern void(APP_PROGRAM_ABI* sim_host_mode)(void);
extern void(APP_PROGRAM_ABI* sim_host_hud)(uint32_t op, uint32_t arg);
extern app_disc app_the_disc;
extern int app_verbose;
int app_pad_drive_c_stick(void);  // app_pad.c: port 0's C-stick across, kept from the game while a rewind takes it
int app_pad_drive_c_stick_y(void);  // ... and its up and down (the save and load)
uint16_t app_pad_rewind_buttons(void);  // app_pad.c: port 0's buttons at its last read (the rewind's A, L and R)
APP_PROGRAM_ABI void gfx_mem_written(uint32_t addr, uint32_t size);
extern void(APP_PROGRAM_ABI* gfx_aurora_rays_shown)(int shown);  // gfx.h (gfx_aurora.c): called by the program
// the motion blur (gfx.h): the core's camera cuts and the host's own
APP_PROGRAM_ABI void gfx_set_cut_count(uint64_t(APP_PROGRAM_ABI* cuts)(void));
APP_PROGRAM_ABI void gfx_motion_cut(void);
// the race's emblems (port/native/menu/menu_emblem.h): the seats' pictures for the next race's set-up
APP_PROGRAM_ABI void emblem_race_clear(void);
APP_PROGRAM_ABI void emblem_race_seat(int seat, const uint8_t pic[8192]);
APP_PROGRAM_ABI void emblem_race_seat_slot(int seat, int slot, const int32_t place[4], const float target[3], const uint8_t pic[8192]);
APP_PROGRAM_ABI void emblem_race_own(int seat);
APP_PROGRAM_ABI const uint8_t* emblem_own(void);
APP_PROGRAM_ABI int emblem_race_player(int seat);
APP_PROGRAM_ABI int emblem_b64_decode(const char* text, size_t len, uint8_t pic[8192]);
APP_PROGRAM_ABI void app_os_mapping_written(uint32_t addr, uint32_t size);
// the program's high refresh services (port/native/gfx/gfx.h, app_window.c), SysV as every C function of the program
struct app_redraw_picture
{
  float fraction;
  float camera[16];
  float machine[30][16];
};
struct app_redraw  // gfx.h's gfx_redraw, the same layout (gfx_aurora.c holds it to aurora_present.h's AuroraRedrawRequest)
{
  uint64_t position;
  uint32_t machines;
  float at[30][3];
  uint32_t pictures;
  app_redraw_picture picture[7];
};
APP_PROGRAM_ABI void gfx_redraw_send(const app_redraw* q, const float view[12]);
APP_PROGRAM_ABI uint64_t gfx_written_position(void);
APP_PROGRAM_ABI double app_window_screen_hz(void);
APP_PROGRAM_ABI double gfx_aurora_picture_hz(double screen_hz);  // gfx.h: the screen's rate under VRR's cap
APP_PROGRAM_ABI void gfx_aurora_picture_rate(double hz);  // gfx.h: VRR in use only under the screen's refresh
APP_PROGRAM_ABI uint64_t app_window_pace_waited_ns(void);  // app_window.c: the game thread's waits in the clock's pace
APP_PROGRAM_ABI int app_menu_view_between(double t, const float poses[30][12], float view[12]);  // app_menu.c
APP_PROGRAM_ABI int app_menu_between_held(void);  // app_menu.c: this request's pictures held by a declared cut (THE ONE BETWEEN)
APP_PROGRAM_ABI int app_menu_host(const float** corrections, uint32_t* kinds);  // app_menu.c: the pictures' menu corrections
APP_PROGRAM_ABI int app_menu_held(void);  // app_menu.c: the menu's own drawing moves now (held pictures, runahead.h)
APP_PROGRAM_ABI void menu_game_camera_own(int on);
APP_PROGRAM_ABI int app_menu_host_held(const float* fractions, uint32_t pictures, const float** corrections, uint32_t* kinds);
APP_PROGRAM_ABI int app_hfr_picture_log(void);                                      // app_menu.c: a test's per-picture log
APP_PROGRAM_ABI int app_menu_picture_lens(uint32_t k, float A[12], float* shift);
APP_PROGRAM_ABI uint64_t app_frame_number(void);
APP_PROGRAM_ABI void gfx_redraw_host(const float* corrections, uint32_t pictures, uint32_t kinds);
APP_PROGRAM_ABI void gfx_redraw_objects(const float* corrections, uint32_t pictures, uint32_t slots);
#include "app_objects.h"   // (after APP_PROGRAM_ABI: its calls are the program's C units')
#include "app_sceneload.h"
APP_PROGRAM_ABI void gfx_redraw_flat(const float* corrections, uint32_t pictures, uint32_t slots);
APP_PROGRAM_ABI int gfx_flat_slots(void);
#include "app_flat.h"
#include "app_tags.h"
struct app_redraw_layer_picture  // gfx.h's gfx_redraw_layer_picture
{
  float camera[16];
  float machine[30][16];
};
struct app_redraw_layer  // gfx.h's gfx_redraw_layer (aurora_present.h AuroraRedrawLayer)
{
  uint32_t machines;
  float at[30][3];
  float view[12];
  uint32_t pictures;
  app_redraw_layer_picture picture[7];
};
APP_PROGRAM_ABI void gfx_redraw_layer_send(const app_redraw_layer* layer);
struct app_redraw_views  // gfx.h's gfx_redraw_views (aurora_present.h AuroraRedrawViews): Versus's further screens
{
  uint32_t views;
  app_redraw_layer screen[3];
};
APP_PROGRAM_ABI void gfx_redraw_views_send(const app_redraw_views* views);
APP_PROGRAM_ABI uint32_t app_races_layer_key(uint64_t frame);  // app_races.c: the layer frame a frame's drawing carried, 0 none
APP_PROGRAM_ABI void app_sound_pull(void* stream, int additional, int total);  // app_sound.c: the device's pull
APP_PROGRAM_ABI const char* app_input_card_folder(void);   // app_input.c (--user-dir)
APP_PROGRAM_ABI const char* app_input_user_folder(void);
}
static_assert(offsetof(app_redraw, picture) == 376 && sizeof(app_redraw) == 14296, "gfx.h's gfx_redraw");

namespace
{
// the rolling start on the racing lines (core files.h RACE_ROLLING_LINES): this game has it, but under the test switch
// FZGX_TEST_NO_ROLLING_LINES=1 (a game that acts as one without it: the mixed-version tests, the exact gate's old start)
bool HasRollingLines()
{
  return app_start_test_no_rolling_lines() == 0;   // (latched at the start: entry_cpu.c)
}
// app_disc.h's two (declared there for the C units, without the convention)
// (from the disc's root, never the game's directory: the host's paths are whole, and its threads, the machines'
// colours', must not read the cwd word the game's thread writes at every open)
int32_t DiscEntryOf(const char* path)
{
  using F = int32_t(APP_PROGRAM_ABI*)(const app_disc*, uint32_t, const char*);
  return reinterpret_cast<F>(reinterpret_cast<void*>(&app_disc_entry_from))(&app_the_disc, 0, path);
}
void DiscMark(const char* what)
{
  using F = void(APP_PROGRAM_ABI*)(const app_disc*, const char*);
  reinterpret_cast<F>(reinterpret_cast<void*>(&app_disc_mark))(&app_the_disc, what);
}
// a thread of this file's own reads on itself (app_disc_read_here), never through the races' I/O thread
thread_local bool t_read_here = false;
int64_t DiscRead(uint32_t n, uint64_t offset, void* buf, uint32_t len)
{
  using F = int64_t(APP_PROGRAM_ABI*)(const app_disc*, uint32_t, uint64_t, void*, uint32_t);
  return reinterpret_cast<F>(reinterpret_cast<void*>(t_read_here ? &app_disc_read_here : &app_disc_read))(&app_the_disc, n,
                                                                                                         offset, buf, len);
}
// A core call made in a background race (a race prepared beside the shown game: its frame tick, its session's hook, the
// core's own start for it) never gives the thread back: its disc reads are made here, on the game's thread, as the same
// race's were when it was set up as the shown one. A background race's read otherwise goes to the I/O thread and the
// shown race runs meanwhile (app_races_off), and the shown race's own core calls would then run inside this one: the
// core's window copy (InWindow) came back as the shown demo's, session words and all (a practice took the demo's go
// at once, native/seam2a 2026-11-17).
struct ReadsHere
{
  const bool was = t_read_here;
  ReadsHere()
  {
    if (app_race_background)
      t_read_here = true;
  }
  ~ReadsHere() { t_read_here = was; }
};
}  // namespace

// The core's lock (~/projects/inst-threads/DESIGN.md piece B; README-instances.md "Instances on threads"). The core is one
// session (port/core) and this file's statics are one set: a view's race runs on a thread of its own (app_races.c
// "Runners") and reaches the core at its drawing's hooks (app_present_draw .. app_present_depth), so every extern "C"
// entry of this file takes one recursive lock (APP_CORE_ENTRY). Recursive: the core calls back into the program and the
// program into the core again, and a game-thread coroutine switch inside a core call (app_races.c run()) stays on the
// thread that holds it. The running instance's side (Side, fzgx::Beside) is the core's one word for the whole process:
// each thread keeps its own (t_core_running, set by app_core_inst_runs) and puts it back at its outermost entry, so a
// thread entering after another finds its own side. Nothing waits for a runner while holding it (app_core_unlock_all).
namespace
{
void Side(uint16_t running);
std::recursive_mutex s_core_mu;
__thread int t_core_depth;          // (this thread's entries now open)
__thread uint16_t t_core_running;   // (the instance this thread runs, as app_core_inst_runs last said)
__thread int t_core_runner;         // (a runner's thread: app_core_on_runner)
const void* s_side_by = nullptr;    // (the thread that set the side last: its t_core_depth's address; under the lock)
std::atomic<uint64_t> s_core_runner_waits_us{0}, s_core_runner_entries{0};
std::atomic<uint64_t> s_core_other_waits{0}, s_core_other_waits_us{0}, s_core_other_wait_most_us{0};   // (the game's thread and the rest)
struct CoreEntry
{
  explicit CoreEntry(const char* fn)
  {
    if (t_core_runner && t_core_depth == 0)
    {
      s_core_runner_entries.fetch_add(1, std::memory_order_relaxed);
      if (!s_core_mu.try_lock())
      {
        const auto t0 = std::chrono::steady_clock::now();
        s_core_mu.lock();
        s_core_runner_waits_us.fetch_add(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                             std::chrono::steady_clock::now() - t0).count()),
                                         std::memory_order_relaxed);
      }
      RunnerSaw(fn);
    }
    else if (t_core_depth == 0 && !s_core_mu.try_lock())
    {
      const auto t0 = std::chrono::steady_clock::now();
      s_core_mu.lock();
      const auto us = static_cast<uint64_t>(
          std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
      s_core_other_waits.fetch_add(1, std::memory_order_relaxed);
      s_core_other_waits_us.fetch_add(us, std::memory_order_relaxed);
      uint64_t most = s_core_other_wait_most_us.load(std::memory_order_relaxed);
      while (us > most && !s_core_other_wait_most_us.compare_exchange_weak(most, us, std::memory_order_relaxed))
      {
      }
    }
    else if (t_core_depth == 0)
    {
    }   // (taken by the try)
    else
      s_core_mu.lock();
    if (t_core_depth++ == 0)
      Mine();
  }
  // (the side is put back only when another thread set it last: one thread's run is as it always was)
  static void Mine()
  {
    if (s_side_by != &t_core_depth)
      Side(t_core_running);
  }
  ~CoreEntry()
  {
    --t_core_depth;
    s_core_mu.unlock();
  }
  CoreEntry(const CoreEntry&) = delete;
  CoreEntry& operator=(const CoreEntry&) = delete;
  // APP_CORE_RUNNER_LOG=1: each entry a runner's thread makes, named once (which of the core a view reaches)
  static void RunnerSaw(const char* fn)
  {
    static const bool on = [] { const char* v = std::getenv("APP_CORE_RUNNER_LOG"); return v && *v == '1'; }();
    static const char* seen[64];
    static int seen_n;
    if (!on)
      return;
    for (int i = 0; i < seen_n; ++i)
      if (seen[i] == fn)
        return;
    if (seen_n < 64)
      seen[seen_n++] = fn;
    std::fprintf(stderr, "piconet-native: [core] a runner entered %s\n", fn);
  }
};
}  // namespace
#define APP_CORE_ENTRY const CoreEntry app_core_entry_(__func__)

// a runner's thread (app_races.c): its entries are counted and its waits for the lock timed (app_core_runner_stats)
extern "C" void app_core_on_runner(int on) { t_core_runner = on; }
extern "C" void app_core_runner_stats(uint64_t* entries, uint64_t* wait_us)
{
  *entries = s_core_runner_entries.load(std::memory_order_relaxed);
  *wait_us = s_core_runner_waits_us.load(std::memory_order_relaxed);
}
// Before this thread waits for a runner (app_races.c runner_wait_done): every entry it holds let go, so the runner's
// own entries go on; app_core_relock puts them back, and this thread's side with them.
extern "C" int app_core_unlock_all(void)
{
  const int depth = t_core_depth;
  for (int i = 0; i < depth; ++i)
    s_core_mu.unlock();
  t_core_depth = 0;
  return depth;
}
extern "C" void app_core_relock(int depth)
{
  for (int i = 0; i < depth; ++i)
    s_core_mu.lock();
  t_core_depth = depth;
  if (depth > 0)
    CoreEntry::Mine();
}

// A mutex of this file's taken on the game's thread: its wait, when another thread holds it, is told to the race start's
// line (app_seam.h: "the game thread waited N ms in our locks"). Free of cost when the lock is free (tried first).
namespace
{
class GameLock
{
public:
  GameLock(std::mutex& m, const char* what) : hold_(m, std::try_to_lock)
  {
    if (hold_.owns_lock())
      return;
    const double t0 = app_seam_now();
    hold_.lock();
    app_seam_waited(what, app_seam_now() - t0);
  }

private:
  std::unique_lock<std::mutex> hold_;
};
}  // namespace

// our course map (app_minimap.inc, included at the end): the road and the dots as the core tells them, drawn by the
// menu's race overlay
namespace minimap_host
{
void Course(const fzgx::MinimapCourse& course);
void Show(const fzgx::MinimapShow& show);
void Clear();
void Summary();
}  // namespace minimap_host

namespace
{
using namespace fzgx;

int s_stop_asked = 0;
// THE KIND OF THE CORE's RACE (render1-vk142, app_core.h app_race_kind): set by the one launch (Launch, below), APP_KIND_NONE
// again at its end or drop. Every question asked of the race (a lobby's, watched, a replay, a view's) is asked of it.
app_race_kind s_kind = APP_KIND_NONE;
bool MenuRace() { return s_kind != APP_KIND_NONE; }   // a race of ours runs in the core (its launch .. its end)
bool s_race_stop_said = false;
bool s_link_lost = false;  // the relay of the race heard nothing from (Host::RaceLinkSaid): the race stands, unheard
// (render1-vk150) where the watched race (APP_KIND_LOBBY_WATCH) is drawn: true a view's (the Quick Play card, the strip; the
// lobby told nothing), until SPECTATE takes it (app_core_watch_take); and its start as it was given (its seats' emblems
// set up at the take: a view sets none up)
bool s_watch_view = false;
// ... every change of it told to the core's spectator (render1-vk159): drawn as a view, the view follows the leader
void WatchView(bool view)
{
  s_watch_view = view;
  fzgx::WatchAsPicture(view);
}
std::string s_watch_start;
// THE ONE JOIN CHECK (render1-vk152; race-shown.md "Session 4"): a lobby race the player does not drive is launched ONCE
// and joins its relay ONCE from the first preview to its end (the card's preview, the strip's picture, SPECTATE and START
// back are one race instance). Counted per lobby race by its match id: launches (OnlineBegin's) and joins of the relay (the
// core's own "joined the race" line, Host::Log); a second of either for a race not rejoined is a FAILURE line; each
// race's counts are said at its end (app_core_race_end / _drop). Under the core's lock, and its own for Log's callers
std::mutex s_join_mu;
struct JoinCount
{
  int launches = 0, joins = 0;
  bool rejoin = false;
};
std::map<std::string, JoinCount> s_joins;
std::string s_join_now;   // the lobby race the core has now ("" none)
int s_join_failures = 0;
void OneJoinLaunched(const std::string& match, bool rejoin)
{
  const std::lock_guard<std::mutex> hold(s_join_mu);
  JoinCount& c = s_joins[match];
  c.rejoin |= rejoin;
  s_join_now = match;
  if (++c.launches > 1 && !rejoin)
    std::fprintf(stderr, "piconet-native: THE ONE JOIN CHECK FAILURE: lobby race %s launched again (%d launches; failures %d)\n",
                 match.c_str(), c.launches, ++s_join_failures);
}
void OneJoinJoined()
{
  const std::lock_guard<std::mutex> hold(s_join_mu);
  if (s_join_now.empty())
    return;
  JoinCount& c = s_joins[s_join_now];
  if (++c.joins > 1 && !c.rejoin)
    std::fprintf(stderr, "piconet-native: THE ONE JOIN CHECK FAILURE: lobby race %s joined its relay again (%d joins; failures %d)\n",
                 s_join_now.c_str(), c.joins, ++s_join_failures);
}
void OneJoinEnded(const char* how)
{
  const std::lock_guard<std::mutex> hold(s_join_mu);
  if (s_join_now.empty())
    return;
  const JoinCount& c = s_joins[s_join_now];
  std::fprintf(stderr, "piconet-native: THE ONE JOIN CHECK: lobby race %s %s: %d launch%s, %d relay join%s%s (failures so far %d)\n",
               s_join_now.c_str(), how, c.launches, c.launches == 1 ? "" : "es", c.joins, c.joins == 1 ? "" : "s",
               c.rejoin ? ", a rejoin among them" : "", s_join_failures);
  s_join_now.clear();
}
// the bar's `heard` as the core last told it (Host::ReplayBar), and the displayed frame it was told in
bool s_bar_heard = true;
u64 s_bar_at = 0;
ScrubBar s_bar;               // the whole bar as last told (the pause menu's timeline: app_core_practice)
u32 s_seek = 0xFFFFFFFF;      // the pause menu's moment asked for, handed to the core once (ReplayScrub)
u32 s_ask = 0;                // the pause menu's resume asked for, handed once (PracticeAsk)
u32 s_replay_keys = 0;        // the scrubber's keys asked, handed once (ReplayKeys)
SpectatorShow s_spec;         // the spectator controls' show as last told (ShowSpectator), and the frame it was told in
SpectatorClick s_spec_click;  // what the replay bar's pointer asked of them, handed once (SpectatorClicks)
u64 s_spec_at = 0;
u32 s_timeline_go = 0xFFFFFFFF;  // the racer timeline's GO step as last told (ReplayTimeline)

// The program's own image (host.h OwnImage; app_core.h app_core_own_image): what a native-form bundle's mod.bin
// begins with and all of it this program reads, since the image's routines are its own C (sim_seat.c, sim_image.h):
// 'FZMD', the format 2 and the size, then the seat routines' slot 'FZSI' at +0x10 as port/image/routines/standin.py's
// build leaves it (the bytes of the land inputs' mod.bin dc192d87 from +0x10 to +0x58): +4 the seat 0, +8 enabled,
// +16 side attack's |steer| 0.8, +20 spin's |steer| 0.2, +24 side attack's strength factor 0.4, +36 uniform rules, +44
// the input delay 2, +48 100.0, +56 and +64 the int -> double biases. A race's own words (+4, +32, +36, +40, +44) are
// the core's (files_bundle.cpp Bundle), the demo's are image_slot's (app_direct.c).
constexpr u32 OWN_IMAGE_SIZE = 0x58;
std::vector<u8> OwnImageBytes()
{
  std::vector<u8> b(OWN_IMAGE_SIZE, 0);
  const auto put = [&b](u32 at, u32 v) { boot::Put32(b.data() + at, v); };
  put(0x00, 0x465A4D44u);   // 'FZMD'
  put(0x04, 2);
  put(0x08, OWN_IMAGE_SIZE);
  const u32 s = 0x10;
  put(s + 0, 0x465A5349u);  // 'FZSI'
  put(s + 8, 1);
  put(s + 16, 0x3F4CCCCDu);  // 0.8f
  put(s + 20, 0x3E4CCCCDu);  // 0.2f
  put(s + 24, 0x3ECCCCCDu);  // 0.4f
  put(s + 36, 1);
  put(s + 44, 2);
  put(s + 48, 0x42C80000u);  // 100.0f
  put(s + 56, 0x43300000u), put(s + 60, 0x80000000u);
  put(s + 64, 0x43300000u);
  return b;
}

#if defined(_WIN32)
extern "C" __declspec(dllimport) unsigned long __stdcall GetModuleFileNameW(void* module, wchar_t* name, unsigned long size);
#endif
// The program file's SHA-1 (hex), for a recording's header (Host::Recorder's module_sha1, as the recomp names its
// module's): read once on a thread of its own from the core's start, waited for only by a recording's start
std::shared_future<std::string> s_program_sha1;
std::shared_future<std::string> ProgramSha1()
{
  return std::async(std::launch::async, [] {
#if defined(_WIN32)
           wchar_t w[4096];
           const unsigned long n = GetModuleFileNameW(nullptr, w, 4096);
           const std::filesystem::path path = n > 0 && n < 4096 ? std::filesystem::path(w) : std::filesystem::path();
#else
           std::error_code e;
           const std::filesystem::path path = std::filesystem::read_symlink("/proc/self/exe", e);
#endif
           std::ifstream file(path, std::ios::binary);
           const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
           return bytes.empty() ? std::string() : Sha1(reinterpret_cast<const u8*>(bytes.data()), bytes.size());
         })
      .share();
}

// The session's end's work off the game's thread (Host::Aside): the replay made compact (an xz of the whole recording,
// ~0.2 s for a 30-seat race) was a stall of the way back to the menu or the lobby. One job at a time, the one before
// joined first (by the next Aside: never at the core's next start, render1-vk135: EnterCore), at its end
// (app_core_shutdown) and before an unraced recording is removed. A namespace static (README-rollback.md: no function-static read at exit), never destroyed: a
// joinable std::thread left at exit() would end the process with std::terminate (an exit with a job running leaves its
// NAME.fzrp.compact beside the recording, which stays whole).
std::thread* s_aside = nullptr;
void AsideDone()
{
  if (s_aside && s_aside->joinable())
    s_aside->join();
}

class ArenaHost final : public Host
{
public:
  // A recording names this program (replay.cpp StartReplay: the header's "engine", "module_sha1"): the game's code
  // compiled from the decomp, its version and build (app_version.h), and the program file's SHA-1
  void Recorder(std::string* engine, std::string* module_sha1) override
  {
    *engine = std::string(APP_ENGINE " " APP_VERSION " ") + app_build_short();
    if (s_program_sha1.valid())
      *module_sha1 = s_program_sha1.get();
  }
  bool OwnImage(std::vector<u8>* image, std::string* commit) override
  {
    *image = OwnImageBytes();
    *commit = app_build_commit();
    return true;
  }
  u8* Ram() override { return ppc_mem_bias + layout::RAM; }
  u32 RamSize() override { return layout::RETAIL_RAM_SIZE; }
  u8* Scratch() override { return ppc_mem_bias + 0xE0000000u; }
  u32 ScratchSize() override { return 0x4000; }
  // The core's stop (a playback's end, the board's stop, a failure): the program ends at its next step site (app_step.c)
  // In a race from the menu the stop is noted and the game goes on to its own hand-back (app_direct.c): the program
  // stays (M0.md)
  void RequestStop() override
  {
    if (!MenuRace())
      s_stop_asked = 1;
    else if (!s_race_stop_said)
    {
      s_race_stop_said = true;
      std::fprintf(stderr, "piconet-native: the core's stop in a race from the menu (the player is done): the race hands back to the menu\n");
    }
  }
  // A race's relay heard nothing from (the core's WatchTheRelay): the lobby's told line says it over the race, with the
  // count until the race is left (net_lobby.cpp RaceLink); the race's sounds are let down meanwhile, as a paused
  // race's (app_core_race_stands): its frames are held, each running its last step again. A race left for it hands
  // back through RequestStop, as the window's stop.
  void Aside(std::function<void()> job) override
  {
    AsideDone();
    if (!s_aside)
      s_aside = new std::thread;
    *s_aside = std::thread(std::move(job));
  }
  void RaceLinkSaid(const RaceLink& link) override
  {
    s_link_lost = link.lost;
    std::fprintf(stderr, "piconet-native: the race's relay %s\n",
                 !link.lost   ? "is heard again"
                 : link.left ? "said nothing for too long: the race is left"
                             : ("said nothing for " + std::to_string(link.silent_ms) + " ms: the race stands, " +
                                std::to_string((link.left_ms + 999) / 1000) + " s left")
                                   .c_str());
    if (!s_watch_view)   // (the lobby's race only: a watched race drawn as a view is told nothing: app_core_watch_drawn)
      app_lobby_race_link(link.lost ? 1 : 0, static_cast<int>((link.left_ms + 999) / 1000), link.left ? 1 : 0);
  }
  float EmulationSpeed() override { return 1; }
  float CpuClock() override { return 1; }
  void SetPace(float, float) override {}
  // The scrubber's bar (practice_session.cpp TellTheBar: a practice, which Solo's race is, tells it every displayed
  // frame; a playback's scrubber too). No bar is drawn natively; its `heard` is the recomp's sound gate
  // (moderngekko replay_audio.cpp): false while the picture stands (Start's pause, the scrub, the resume's countdown).
  // app_core_race_stands reads it for the race's sounds (app_step.c, app_sound.c). Without it a paused practice kept
  // every voice at its last mix: each standing frame runs its step again silently, so the engines held one note.
  void ReplayBar(const ScrubBar& bar) override
  {
    s_bar_heard = bar.heard;
    s_bar_at = app_frame_number();
    s_bar = bar;
  }
  // The pause menu's (app_pause.c): the moment the timeline asks for, and its resume; each handed to the core once, in
  // the frame's network hook (practice_session.cpp reads both only while the practice is paused)
  // the C-stick's across while a practice runs (app_pad.c: the game reads it centred meanwhile)
  int RewindStick() override { return app_pad_drive_c_stick(); }
  int RewindStickY() override { return app_pad_drive_c_stick_y(); }
  u16 RewindButtons() override { return app_pad_rewind_buttons(); }
  u32 ReplayScrub() override
  {
    const u32 step = s_seek;
    s_seek = 0xFFFFFFFF;
    return step;
  }
  // The Replays page's playback (app_core_replay): the keys its controls ask (the leave's play: app_replays.c), the
  // spectator controls' show and the timeline's GO, kept for the bar and the observer's parts (menu_replaybar.c)
  u32 ReplayKeys() override { return std::exchange(s_replay_keys, 0u); }
  void ShowSpectator(const SpectatorShow& show) override
  {
    s_spec = show;
    s_spec_at = app_frame_number();
  }
  void ReplayTimeline(const Timeline& line) override { s_timeline_go = line.go; }
  SpectatorClick SpectatorClicks() override
  {
    return std::exchange(s_spec_click, SpectatorClick{});
  }
  // Piconet TV (app_tv.h): the clean picture of its watched races (our map and the tags over machines only as its
  // start words keep them) and the race's numbers to its live feed and state file (net/tv_feed.h). A player's game: 0,
  // and the core reads nothing of this
  u32 TvPicture() override
  {
    if (!app_tv_on())
      return 0;
    return TV_PICTURE | (app_tv_map() ? TV_PICTURE_MAP : 0) | (app_tv_tags() ? TV_PICTURE_TAGS : 0);
  }
  void ShowTv(const TvShow& show) override
  {
    if (!app_tv_on())
      return;
    static tv_feed_show f;   // (3 KiB: copied field by field, the feed's header is C)
    f = tv_feed_show{};
    f.status = show.status, f.steps = show.steps, f.laps = show.laps, f.lap = show.lap;
    f.racers = show.racers, f.racers_in = show.racers_in;
    f.places = show.places, f.clock = show.clock, f.clock_warn = show.clock_warn, f.clock_ms = show.clock_ms;
    std::memcpy(f.clock_label, show.clock_label, sizeof f.clock_label);
    f.heads = show.heads, f.figures = show.figures, f.start_lives = show.start_lives, f.follow = show.follow;
    std::memcpy(f.head, show.head, sizeof f.head);
    std::memcpy(f.figure_label, show.figure_label, sizeof f.figure_label);
    std::memcpy(f.figure_text, show.figure_text, sizeof f.figure_text);
    f.count = std::min<u32>(show.count, 30);
    for (u32 k = 0; k < f.count; ++k)
    {
      const TvRow& r = show.rows[k];
      tv_feed_row& o = f.rows[k];
      o.seat = r.seat, o.place = r.place, o.lap = r.lap, o.out = r.out, o.finished = r.finished, o.warning = r.warning;
      o.time_ms = r.time_ms, o.gap_ms = r.gap_ms, o.lives = r.lives, o.at = r.at;
      std::memcpy(o.mark, r.mark, sizeof o.mark);
      std::memcpy(o.cells, r.cells, sizeof o.cells);
    }
    const TvCar& c = show.car;
    f.car.seat = c.seat, f.car.speed = c.speed, f.car.energy = c.energy, f.car.boost = c.boost, f.car.gap = c.gap;
    f.car.warning = c.warning, f.car.distance = c.distance, f.car.rest = c.rest, f.car.lives = c.lives;
    f.car.gap_ms = c.gap_ms, f.car.metres = c.metres;
    tv_feed_frame(&f);
  }
  u32 PracticeAsk() override
  {
    const u32 ask = s_ask;
    s_ask = 0;
    return ask;
  }
  // The practice's pause as the game's own: stood steps (menu/README.md "The pause as stood steps"); tests:
  // APP_PRACTICE_OLD_PAUSE=1, the core's pause of before (the memory put back each paused frame)
  // (render1-vk150) a watched race that is not the shown one (a view's, on its runner; the race behind the shown one, its
  // catch-up or its run-on before SPECTATE's cut, on its own race thread) never waits inside the core: it holds the core's
  // lock there and the shown race's entries would wait. Its frame stands instead (its steps are the relay's official rows:
  // the same steps, later). The shown race waits as ever
  bool WaitsForTheRelay() override { return !(app_race_background && app_kind_watched(s_kind)); }
  // (render1-vk160) only the shown race's frame stands (app_step.c sim_frame_stands): a race beside it waits for its
  // relay outside the core instead (app_step.c core_session, fzgx::RelayFrameHere), and keeps no watch pace of the core's
  bool FrameCanStand() override { return !app_race_background; }
  bool PracticeStands() override { return std::getenv("APP_PRACTICE_OLD_PAUSE") == nullptr; }
  // the rolling start on the racing lines (core files.h RACE_ROLLING_LINES): the game acts as one without it (its hello
  // says nothing, its practice rolls from the grid spots): the mixed-version tests and the exact gate's old start
  bool RollingLines() override { return HasRollingLines(); }
  // test only: that start placed at the grid spots with no run-up (the race word 2: core mode.cpp RollLines)
  bool RollingLinesWithoutRunUp() override { return app_start_test_roll_no_runup() != 0; }
  // Our course map (fzgx/minimap.h): the road once a course, the dots once a displayed frame of a race, on the game's
  // thread; drawn by the menu's race overlay (app_minimap.inc)
  void MinimapCourseLoaded(const MinimapCourse& course) override { minimap_host::Course(course); }
  void ShowMinimap(const MinimapShow& show) override { minimap_host::Show(show); }
  // A CPU's colour (the core's SetupColours): its machine's stock colour's swatch, as the Garage's (all 41 made at the
  // program's start on a thread of their own and kept: app_core_swatches_begin)
  bool MachineSwatch(u32 machine, u32 stock, u32* rgb) override
  {
    uint32_t sw[4];
    if (machine > 40 || app_core_machine_swatches(static_cast<int>(machine), sw) != 0)
      return false;
    *rgb = sw[stock & 3] >> 8;
    return true;
  }
  // The undo log's guard (port/core/src/page_guard.h) may write-protect pages of main memory: every write into it is
  // the processor's, in user mode, through the arena's one mapping (sim_arena.c: one anonymous mapping, no view of it
  // elsewhere): the generated code's stores (the memory rule, sim_mem.h), sim/, gfx/ and the program's copies (the
  // write-gather pipe's bursts, the core's Guest writes), on whatever thread. The system writes none of it: the DVD's
  // reads come through a buffer of the program's own (app_dvd.c), and the program's other file reads go to its own
  // buffers or into the data window before a race (app_main.c --race-from), outside main memory. A first write to a
  // protected page faults and the guard's handler (installed in front of sim_os's fault reporter, which it hands on
  // every other fault) notes the page and opens it. RBPERF.md step 1.
  bool RamGuardable(std::string*) override { return true; }
  // The game thread's clocks for the replay scrubber's budget (port/core/src/scrub_budget.cpp), as the recomp's
  // adapter gives them (port/moderngekko replay_host.cpp GameThreadClocks: the time the emulator's throttle slept on
  // the game's thread): here the time the frame's pace has waited for the field's clock (app_window.c
  // app_window_frame, the program's one speed limit). The scrubber takes that wait out of a frame's own work, so a
  // paced playback's spare time goes to its steps ahead; without it every frame looked a whole field busy and the
  // front edge stayed LEAST_LEAD (60) steps ahead of the picture. No emulated processor runs here: no ticks, and the
  // scrubber's bound in emulated time stays open (the native step site writes no RESIM_TICKS either).
  bool ThreadClocks(GameClocks* out) override
  {
    out->waited = std::chrono::nanoseconds{static_cast<long long>(app_window_pace_waited_ns())};
    out->ticks = out->idle_ticks = 0;
    return true;
  }
#ifdef APP_XXHASH
  // The undo log's page hash (never sent anywhere; hosts may differ): XXH3, as the recomp's adapter's (adapter.cpp). The
  // log hashes every page it does not watch at its start and at each comparison of every page (its 120 learning steps,
  // the guard's first step): the base class's multiply-and-mix took ~1 ms a step there, natively (RBPERF.md).
  u64 PageHash(const u8* data, std::size_t size) override { return XXH3_64bits(data, size); }
#endif
  // Main memory the core wrote (Guest's writes and copies, a mode's words, the boot's patches): Aurora hashes the
  // textures there again (gfx_dev.c, GFX_TEX_WRITES). The data window (0x81800000 on) is past main memory: no texture's.
  // The machine table's mapping at 0x23800000 is the same memory on the console: it takes the bytes (app_os.c; a stat
  // pack's values, boot.cpp LayStats, are such a store).
  // Inside a core call (InWindow) the writes are gathered into runs first: a restore of the undo log tells every block
  // it puts back (thousands of 32-byte blocks a rollback), and gfx_mem_written merges each into its ranges one by one.
  // A run takes a write that starts within GATHER_GAP bytes of it (more told than written there: a texture under the
  // gap is hashed again, and the mapping takes bytes it already had); told when the next write is farther, and at the
  // call's end, before anything reads them.
  void Written(u32 address, u32 size) override
  {
    if (size == 0)
      return;
    if (!m_gathering)
      return Tell(address, size);
    const u64 lo = address, hi = u64{address} + size;
    if (m_run_hi != 0 && lo <= m_run_hi + GATHER_GAP && hi + GATHER_GAP >= m_run_lo)
    {
      m_run_lo = std::min(m_run_lo, lo);
      m_run_hi = std::max(m_run_hi, hi);
      return;
    }
    Flush();
    m_run_lo = lo, m_run_hi = hi;
  }
  // InWindow's: gather from here (nested calls keep the outer gathering)
  bool Gather()
  {
    const bool was = m_gathering;
    m_gathering = true;
    return was;
  }
  void Ungather(bool was)
  {
    if (was)
      return;
    Flush();
    m_gathering = false;
  }
  // The player's saves (the core reads the controller options of their saved game there, boot.cpp
  // WriteControllerOptions) and their user folder. The card's folder is the progression record's (menu_progress.h
  // progress_folder: DATA/progression), the file the game's own Options save to (app_card.c), Solo and online alike;
  // without --data the launcher's user folder's card (--user-dir), as the adapter answers them (adapter.cpp
  // CardFolder, UserFolder); none without either
  std::string CardFolder() override
  {
    const char* record = progress_folder();
    return record && record[0] ? record : app_input_card_folder();
  }
  std::string UserFolder() override
  {
    const char* dir = app_input_user_folder();
    return dir ? dir : "";
  }
  void Log(LogLevel level, const std::string& text) override
  {
    std::fprintf(stderr, "core%s: %s\n", level == LogLevel::Notice ? "" : " (warning)", text.c_str());
    if (text.rfind("fzgx: joined the race", 0) == 0)
      OneJoinJoined();   // (a join of the relay: THE ONE JOIN CHECK)
  }
  // The scrubber's and the practice's undo log packed as the recomp's adapter packs it (port/moderngekko replay_host.cpp
  // PackReplayLog, UnpackReplayLog: the same code and settings): zstd at its fastest level, the step before's bytes as
  // the raw prefix. Any thread: a call takes contexts of its own for the call (s_packers, s_unpackers: the game's, the
  // scrubber's front edge, the undo log's packer, core undo_behind.cpp).
  bool Pack(const u8* data, std::size_t size, const u8* prefix, std::size_t prefix_size, std::vector<u8>* out) override
  {
#ifdef APP_ZSTD
    ZSTD_CCtx* const packer = s_packers.Take();
    bool ok = packer != nullptr && !ZSTD_isError(ZSTD_CCtx_setParameter(packer, ZSTD_c_compressionLevel, 1)) &&
              !ZSTD_isError(ZSTD_CCtx_refPrefix(packer, prefix, prefix_size));
    if (ok)
    {
      out->resize(ZSTD_compressBound(size));
      const std::size_t packed = ZSTD_compress2(packer, out->data(), out->size(), data, size);
      ok = !ZSTD_isError(packed);
      if (ok)
        out->resize(packed);
      else
        ZSTD_CCtx_reset(packer, ZSTD_reset_session_and_parameters);   // (lent again clean)
    }
    s_packers.Give(packer);
    return ok;
#else
    (void)data, (void)size, (void)prefix, (void)prefix_size, (void)out;
    return false;
#endif
  }
  bool Unpack(const u8* data, std::size_t size, const u8* prefix, std::size_t prefix_size, u8* out,
              std::size_t out_size) override
  {
#ifdef APP_ZSTD
    ZSTD_DCtx* const unpacker = s_unpackers.Take();
    bool ok = unpacker != nullptr && !ZSTD_isError(ZSTD_DCtx_refPrefix(unpacker, prefix, prefix_size));
    if (ok)
    {
      const std::size_t unpacked = ZSTD_decompressDCtx(unpacker, out, out_size, data, size);
      ok = !ZSTD_isError(unpacked) && unpacked == out_size;
      if (ZSTD_isError(unpacked))
        ZSTD_DCtx_reset(unpacker, ZSTD_reset_session_and_parameters);   // (lent again clean)
    }
    s_unpackers.Give(unpacker);
    return ok;
#else
    (void)data, (void)size, (void)prefix, (void)prefix_size, (void)out, (void)out_size;
    return false;
#endif
  }

private:
  static constexpr u64 GATHER_GAP = 0x1000;
  bool m_gathering = false;
  u64 m_run_lo = 0, m_run_hi = 0;  // the run gathered (m_run_hi 0: none)
  void Flush()
  {
    if (m_run_hi != 0)
      Tell(static_cast<u32>(m_run_lo), static_cast<u32>(m_run_hi - m_run_lo));
    m_run_lo = m_run_hi = 0;
  }
  static void Tell(u32 address, u32 size)
  {
    gfx_mem_written(address, size);
    app_os_mapping_written(address, size);
  }

public:
  // A file of the disc by its path under files/ ("vehicle/rgaze/rgaze.tpl"), through the disc's own table
  bool ReadGameFile(const std::string& path, std::vector<u8>* out) override
  {
    const int32_t n = DiscEntryOf(("/" + path).c_str());
    if (n < 0 || app_the_disc.e[n].dir)
      return false;
    out->resize(app_the_disc.e[n].length);
    return out->empty() ||
           DiscRead(static_cast<uint32_t>(n), 0, out->data(), static_cast<uint32_t>(out->size())) ==
               static_cast<int64_t>(out->size());
  }
};

ArenaHost s_host;
bool s_started = false;
app_core_options s_c;

constexpr u32 WINDOW_SIZE = layout::WINDOW_END - layout::WINDOW;
// Every native race's input delay: no added delay (the owner, 2026-11-15: rollback covers it; the launcher's Input delay
// row is gone). The launch file's "match.delay" this writes in each race's text; one a launch file names is not taken
constexpr u32 NO_ADDED_DELAY = 0;

// The arena's window into the core's copy, the call, and back (tools/simmode.cpp HostMode)
template <typename F>
void InWindow(F&& call)
{
  const ReadsHere no_yield;
  ModData& data = Data();
  // (the same bytes as whole copies, only the blocks that differ written: the game writes the frame routine's control
  // block between calls and the core a page or two in one, ~25 us a call copied whole, two calls a step)
  data.CopyToChanged(layout::WINDOW, ppc_mem_bias + layout::WINDOW, WINDOW_SIZE);
  const bool was = s_host.Gather();  // (the core's writes into main memory told in runs at the end: ArenaHost::Written)
  call();
  s_host.Ungather(was);
  data.CopyFromChanged(ppc_mem_bias + layout::WINDOW, layout::WINDOW, WINDOW_SIZE);
}

#if defined(_WIN32)
extern "C" __declspec(dllimport) int __stdcall SetEnvironmentVariableA(const char* name, const char* value);
#endif

// Both of Windows' environments: the process's (SetEnvironmentVariableA, what aurora-present.dll's own C runtime reads
// with getenv when it starts) and this C runtime's copy (_putenv_s); gfx_aurora.c's setenv does the same. _putenv_s alone
// reached only this program's copy, so the launch file's MSAA, anisotropy, colourblind and ray tracing were lost.
void SetEnvironment(const char* name, const char* value)
{
#if defined(_WIN32)
  SetEnvironmentVariableA(name, value);
  _putenv_s(name, value);
#else
  setenv(name, value, 1);
#endif
}

void UnsetEnvironment(const char* name)
{
#if defined(_WIN32)
  SetEnvironmentVariableA(name, nullptr);
  _putenv_s(name, "");
#else
  unsetenv(name);
#endif
}
}  // namespace

// app_core.h: ray tracing off until it is reworked with bloom; APP_RAYS=1 (developers) as before
extern "C" int app_rays_available(void)
{
  APP_CORE_ENTRY;
  static int on = -1;
  if (on < 0)
  {
    const char* asked = std::getenv("APP_RAYS");
    on = asked != nullptr && asked[0] == '1';
    if (!on && std::getenv("AURORA_RT") != nullptr)
    {
      std::fprintf(stderr, "piconet-native: AURORA_RT=%s in the environment dropped: ray tracing is off\n", std::getenv("AURORA_RT"));
      UnsetEnvironment("AURORA_RT");
    }
    // and the host says the rays are never wanted nor shown (Aurora's rt_rays.hpp: a host that says nothing has them wanted and
    // shown, its preparation then walks "under the rays" at a quarter of its threads and plans in their look)
    if (!on)
      SetEnvironment("AURORA_RT_SHOWN", "0");
    std::fprintf(stderr, "piconet-native: ray tracing %s\n",
                 on ? "available (APP_RAYS=1)" : "off until it is reworked with bloom: nothing of the rays readied (APP_RAYS=1: on as before)");
  }
  return on;
}

namespace
{
// a launch text or file read as the core does, with ray tracing taken out while it is off (app_rays_available): the
// start's switches, a race's options (the game's drop shadow follows them: game_shadow.h) and the picture's settings
std::optional<std::string> ParseLaunch(const std::string& text, Options* out, Host* host)
{
  std::optional<std::string> refused = ParseLaunchFile(text, out, host);
  if (!app_rays_available())
    out->aurora_ray_tracing = false;
  return refused;
}
std::optional<std::string> ReadLaunch(const std::string& path, Options* out, Host* host)
{
  std::optional<std::string> refused = ReadLaunchFile(path, out, host);
  if (!app_rays_available())
    out->aurora_ray_tracing = false;
  return refused;
}

// Aurora's switches set for this start, each name's value in the environment before (nullptr: none) kept the first time it
// is set: the picture's settings while running are the switches of the new settings over that environment (app_settings_picture)
std::vector<std::pair<std::string, std::optional<std::string>>> s_env_before;
const char* EnvironmentBefore(const char* name)
{
  for (const auto& [n, v] : s_env_before)
    if (n == name)
      return v ? v->c_str() : nullptr;
  return std::getenv(name);
}
void SetSwitches(const std::vector<aurora::Setting>& set)
{
  for (const aurora::Setting& sw : set)
  {
    if (std::none_of(s_env_before.begin(), s_env_before.end(), [&](const auto& e) { return e.first == sw.name; }))
    {
      const char* v = std::getenv(sw.name.c_str());
      s_env_before.emplace_back(sw.name, v ? std::optional<std::string>(v) : std::nullopt);
    }
    SetEnvironment(sw.name.c_str(), sw.value.c_str());
  }
}

APP_PROGRAM_ABI void HostMode()
{
  if (sim_on_worker)
    return app_worker_mode();  // (the rollback worker's steps: the mode on W, over W's window)
  APP_CORE_ENTRY;   // (after the worker's return: the rollback worker never takes the core's lock)
  InWindow([] { ModeCall(); });
}

// The classic HUD's moves (sim_rules_hud.c, sites_hudmove.py's host_hud): straight to the core, with no window copy.
// hud_move reads main memory (the HUD's queue, a sprite) and of the window only MODE_HUD, which only the core writes
// (its copy is the window's: InWindow copies it back after each call that writes it), and it writes main memory only;
// so the ~90 calls a frame with a layout cost no copies of the 0x5C000-byte window.
APP_PROGRAM_ABI void HostHud(uint32_t op, uint32_t arg)
{
  if (sim_on_worker)  // (the HUD's moves are the drawing's: the recomp's W gives up at any host call but the two)
    app_worker_give_up("a host call on W: the HUD's moves");
  APP_CORE_ENTRY;
  HudMoveCall(op, arg);
}


Options s_o;
bool s_read = false;
// The process's own start (its launch file, or the flags' settings) and that file's text: a race from the menu
// (app_core_race_begin) is this text with "bundle" and "match" added; the demo goes back to s_plain after it
Options s_plain;
std::string s_base_text;
u32 s_menu_races = 0;

// ---- high refresh: the core's run ahead (runahead.h), as the recomp's adapter runs it (moderngekko run_ahead.cpp) ----
// AURORA_RUNAHEAD_AFTER with AURORA_REDRAW (aurora_switches.cpp's set): no step ahead, the machines and the camera taken at
// the frame tick (the image's mode_machine host_tick) and at DRAW_ASK = 1 (sites_present.py present_draw), the request to
// Aurora from there; nothing of the game's runs again or is written. Natively there is no step ahead at all (it needs the
// recomp's guest calls: Next's calls are the image's addresses), so a test's AURORA_RUNAHEAD_AFTER=0 is refused at the start.

u32 Word(u32 address)  // a word of the arena (big-endian, as the game's)
{
  const u8* p = ppc_mem_bias + address;
  return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3];
}

bool PlainDrawAsked()
{
  return Word(layout::PLAIN_DRAW) != 0;
}

void NoStepAhead()
{
  static bool said = false;
  if (!said)
    std::fprintf(stderr, "piconet-native: run ahead: a step ahead was asked for (AURORA_RUNAHEAD_AFTER=0): the native program has none\n");
  said = true;
  runahead::Call call;
  while (runahead::Next(0, &call))
  {
  }
}

// The screen the window is on, for the core's rate (runahead.h PicturesASecond): asked at each pass's tick, read from the
// system once a second (the recomp's TheScreen)
// (gfx.h gfx_set_cut_count: called by the program's drawing)
uint64_t APP_PROGRAM_ABI CameraCutsSoFar(void) { return runahead::CameraCuts(); }

void TellPictureRate(double screen_hz, uint32_t high_refresh);   // (below: VRR's rule for high refresh)

runahead::Screen TheScreen()
{
  using Clock = std::chrono::steady_clock;
  static runahead::Screen kept;
  static Clock::time_point read_at{};
  const Clock::time_point now = Clock::now();
  if (read_at != Clock::time_point{} && now - read_at < std::chrono::seconds(1))
    return kept;
  read_at = now;
  kept = {};
  // (with VRR in use, under the screen's refresh, the pictures stay under its cap: gfx.h; VRR's rule told first)
  const double screen = app_window_screen_hz();
  TellPictureRate(screen, 0);
  kept.hz = gfx_aurora_picture_hz(screen);
  return kept;
}

void Redraw(const runahead::RedrawRequest& r)
{
  static app_redraw out;  // (the game's thread alone)
  out.position = r.position;
  out.machines = r.machines;
  std::memcpy(out.at, r.at.data(), sizeof out.at);
  out.pictures = std::min<u32>(r.pictures, 7);
  for (u32 k = 0; k < out.pictures; ++k)
  {
    out.picture[k].fraction = r.picture[k].fraction;
    std::memcpy(out.picture[k].camera, r.picture[k].camera.data(), sizeof out.picture[k].camera);
    std::memcpy(out.picture[k].machine, r.picture[k].machine.data(), sizeof out.picture[k].machine);
  }
  // each picture's camera, the correction taken onto the true view: its rows' scale (a field of view other than the true
  // picture's) out, the rigid view left: THE HAND-OVER CHECK's pictures between (app_sceneload.c app_camcheck_between: a
  // picture between that jumps off its two true pictures' way is counted), and APP_HFR_PICTURE_LOG's rows (app_menu.c)
  if (!r.held)
  {
    app_camcheck_between_held(r.camera_held || app_menu_between_held() != 0);  // (a declared cut: the pictures held, not judged)
    if (out.pictures == 0)
      app_camcheck_between(0, 0, 0, r.view.data(), nullptr);
    for (u32 k = 0; k < out.pictures; ++k)
    {
      const float* c = out.picture[k].camera;
      float m[12], by[3], A[12], shift = 0;
      const int lens = app_menu_picture_lens(k, A, &shift);
      if (lens)  // the menu's camera: its lens taken off (proj^-1 * C: x = (x' - b z) / a, y = y' / a), the rest is rigid
      {
        const float a = A[0] != 0 ? A[0] : 1, b = A[2];
        for (int j = 0; j < 4; ++j)
          m[j] = (c[j] - b * c[8 + j]) / a, m[4 + j] = c[4 + j] / a, m[8 + j] = c[8 + j];
        by[0] = by[1] = a;
      }
      else  // the game's camera: the rows' scale is the field's (runahead.cpp Scaled)
        for (int i = 0; i < 3; ++i)
        {
          by[i] = std::sqrt(c[4 * i] * c[4 * i] + c[4 * i + 1] * c[4 * i + 1] + c[4 * i + 2] * c[4 * i + 2]);
          for (int j = 0; j < 4; ++j)
            m[4 * i + j] = c[4 * i + j] / (by[i] > 0 ? by[i] : 1);
        }
      float v[12];  // m * view (4x4s, the last rows 0 0 0 1)
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j)
          v[4 * i + j] = m[4 * i] * r.view[j] + m[4 * i + 1] * r.view[4 + j] + m[4 * i + 2] * r.view[8 + j] + (j == 3 ? m[4 * i + 3] : 0);
      app_camcheck_between(k + 1, out.pictures, out.picture[k].fraction, r.view.data(), v);
      if (!app_hfr_picture_log())
        continue;
      const float e[3] = {-(v[0] * v[3] + v[4] * v[7] + v[8] * v[11]), -(v[1] * v[3] + v[5] * v[7] + v[9] * v[11]),
                          -(v[2] * v[3] + v[6] * v[7] + v[10] * v[11])};
      std::fprintf(stderr, "hfrpic B %llu %u %u %.4f %.5f %.5f %.5f %.6f %.6f %.6f %.6f %.6f %.6f %.5f %.5f\n",
                   static_cast<unsigned long long>(app_frame_number()), k + 1, out.pictures, out.picture[k].fraction, e[0], e[1], e[2],
                   -v[8], -v[9], -v[10], v[4], v[5], v[6], by[0], by[1]);
      if (lens)
        std::fprintf(stderr, "hfrpic L %llu %u %.5f\n", static_cast<unsigned long long>(app_frame_number()), k + 1, shift);
    }
  }
  // the menu's own drawing in its camera's frame (its pages, the Garage's room), moved as its orbit moves in each picture
  const float* host = nullptr;
  uint32_t kinds = 0;
  float fractions[7];
  for (u32 k = 0; k < out.pictures; ++k)
    fractions[k] = out.picture[k].fraction;
  // held pictures (runahead.h SetHostHeld): the race held, the menu's own drawing at each picture's moment
  if (const int told = r.held ? app_menu_host_held(fractions, out.pictures, &host, &kinds) : app_menu_host(&host, &kinds); told > 0)
    gfx_redraw_host(host, std::min<u32>(static_cast<u32>(told), out.pictures), kinds);
  // a live course fade's outgoing race, drawn as layer 1 in the copy this request is for (the frame before this one: the request
  // is made at this frame's drawing for the last one's copy): its own pictures between, from the take of the layer frame that copy
  // carried to its next (runahead.h LayerFor; app_races.c app_races_layer_key)
  if (const uint32_t key = app_races_layer_key(app_frame_number() - 1); key != 0)
  {
    static runahead::LayerRequest l;
    static app_redraw_layer lo;
    const bool made = runahead::LayerFor(key, r, &l);
    if (made)
    {
      lo.machines = l.machines;
      std::memcpy(lo.at, l.at.data(), sizeof lo.at);
      std::memcpy(lo.view, l.view.data(), sizeof lo.view);
      lo.pictures = std::min<u32>(l.pictures, 7);
      for (u32 k = 0; k < lo.pictures; ++k)
      {
        std::memcpy(lo.picture[k].camera, l.picture[k].camera.data(), sizeof lo.picture[k].camera);
        std::memcpy(lo.picture[k].machine, l.picture[k].machine.data(), sizeof lo.picture[k].machine);
      }
      gfx_redraw_layer_send(&lo);
    }
    static int log = -1;
    if (log < 0)
      log = std::getenv("APP_LAYER_LOG") != nullptr;
    if (log)
      std::fprintf(stderr, "layer: frame %llu: the request's copy carried layer frame %u: %s\n",
                   static_cast<unsigned long long>(app_frame_number()), key, made ? "its pictures between" : "no pair taken");
  }
  // object slots (app_objects.c): each slot's own move in the world at each picture's share, between the camera's
  // correction and the true view: C = camera_k * V * W * V^-1 (as a machine's correction is its pose's)
  if (app_objects_on() && !r.held && out.pictures != 0)
  {
    static float moves[APP_OBJECT_SLOTS][16];
    static float told[7][APP_OBJECT_SLOTS][16];
    u32 slots = 0;
    double v[16] = {}, vi[16] = {};   // the true view and its inverse (rigid: R^T, -R^T t)
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 4; ++j)
        v[4 * i + j] = r.view[4 * i + j];
    v[15] = vi[15] = 1;
    for (int i = 0; i < 3; ++i)
    {
      for (int j = 0; j < 3; ++j)
        vi[4 * i + j] = v[4 * j + i];
      vi[4 * i + 3] = -(v[i] * v[3] + v[4 + i] * v[7] + v[8 + i] * v[11]);
    }
    const auto times = [](const double* a, const double* b, double* o) {
      for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 4; ++k)
          o[4 * i + k] = a[4 * i] * b[k] + a[4 * i + 1] * b[4 + k] + a[4 * i + 2] * b[8 + k] + a[4 * i + 3] * b[12 + k];
    };
    for (u32 k = 0; k < out.pictures; ++k)
    {
      slots = app_objects_at(out.picture[k].fraction, k == 0, moves);
      double cam[16], a[16], b[16];
      for (int i = 0; i < 16; ++i)
        cam[i] = out.picture[k].camera[i];
      times(cam, v, a);
      for (u32 j = 0; j < slots; ++j)
      {
        double w[16], c[16];
        for (int i = 0; i < 16; ++i)
          w[i] = moves[j][i];
        times(a, w, b);
        times(b, vi, c);
        for (int i = 0; i < 16; ++i)
          told[k][j][i] = static_cast<float>(c[i]);
      }
    }
    if (slots != 0)
    {
      // (packed as the call takes them: corrections[16 * (picture * slots + j)])
      static float packed[7 * APP_OBJECT_SLOTS * 16];
      for (u32 k = 0; k < out.pictures; ++k)
        std::memcpy(packed + 16 * (k * slots), told[k], sizeof(float) * 16 * slots);
      gfx_redraw_objects(packed, out.pictures, slots);
    }
  }
  // flat parts (app_flat.c): each slot's whole correction at each picture's share, in the space its packets are placed in; the
  // name tags' slots after them (app_tags.h: each tag shifted on the screen as its machine's place is in each picture)
  if ((app_flat_on() || gfx_flat_slots()) && !r.held && out.pictures != 0)
  {
    static float told[7][APP_FLAT_SLOTS][16];
    u32 slots = 0;
    if (app_flat_on())
      for (u32 k = 0; k < out.pictures; ++k)
        slots = app_flat_at(out.picture[k].fraction, k == 0, told[k]);
    slots = app_tags_between(slots, &out, told);
    if (slots != 0)
    {
      static float packed[7 * APP_FLAT_SLOTS * 16];
      for (u32 k = 0; k < out.pictures; ++k)
        std::memcpy(packed + 16 * (k * slots), told[k], sizeof(float) * 16 * slots);
      gfx_redraw_flat(packed, out.pictures, slots);
    }
  }
  // Versus's split screen (decision 47): screens 1 to views - 1, each by its own camera (sent only with more than one screen: a
  // request without it is the one screen's)
  if (r.views > 1 && !r.held)
  {
    static app_redraw_views vo;  // (the game's thread alone)
    vo.views = std::min<u32>(r.views, 4);
    for (u32 v = 1; v < vo.views; ++v)
    {
      const runahead::RedrawView& w = r.more[v - 1];
      app_redraw_layer& o = vo.screen[v - 1];
      o.machines = r.machines;
      std::memcpy(o.at, w.at.data(), sizeof o.at);
      std::memcpy(o.view, w.view.data(), sizeof o.view);
      o.pictures = out.pictures;
      for (u32 k = 0; k < o.pictures; ++k)
      {
        std::memcpy(o.picture[k].camera, w.camera[k].data(), sizeof o.picture[k].camera);
        std::memcpy(o.picture[k].machine, w.machine[k].data(), sizeof o.picture[k].machine);
      }
    }
    gfx_redraw_views_send(&vo);
  }
  gfx_redraw_send(&out, r.view.data());
}

void StartRunAhead()
{
  if (const char* after = std::getenv("AURORA_RUNAHEAD_AFTER"); after != nullptr && after[0] == '0')
  {
    std::fprintf(stderr, "piconet-native: AURORA_RUNAHEAD_AFTER=0 (a step ahead) is the recomp's alone: left at 1\n");
    SetEnvironment("AURORA_RUNAHEAD_AFTER", "1");
  }
  // (the request's position: the write-gather bursts written by the tick, as the recomp's FrameRedraw::WrittenPosition;
  // the copy of the list written by then has that place when the GPU reads it: gfx_aurora.c gfx_copy_position)
  runahead::Start([](float) {}, [](u32) {}, &Redraw, [] { return gfx_written_position(); }, &TheScreen);
  // the game's draw sites of things with a slot of their own in the pictures between (sim_rules_picture.c object_slot)
  app_objects_start();
  app_sceneload_start();
  app_flat_start();   // the game's flat parts' sites (sim_rules_picture.c flat_*)
  // the start menu's camera over the demo race (app_menu.c): drawn in place of the game's, asked for each picture's moment
  runahead::SetHostCamera([](double t, const std::array<runahead::Pose, 30>& poses, runahead::Pose* view) {
    float p[30][12];
    for (u32 i = 0; i < 30; ++i)
      std::memcpy(p[i], poses[i].data(), sizeof p[i]);
    const int a = app_menu_view_between(t, p, view->data());
    return a < 0 ? runahead::HostView::NOT_MINE : a == 0 ? runahead::HostView::NONE : runahead::HostView::VIEW;
  });
  // the menu's own drawing keeps moving in a frame the race has no pictures between for (a course switch's cut)
  runahead::SetHostHeld([] { return app_menu_held() != 0; });
  // the motion blur (gfx.h gfx_post_point): a picture after a camera cut the core judged gets no motion
  gfx_set_cut_count(&CameraCutsSoFar);
}

void Summarize(const Options& o)
{
  s_c.widescreen = o.widescreen;
  s_c.true_widescreen = o.true_widescreen;
  s_c.show_frame_rate = o.show_frame_rate;
  s_c.vertical_sync = o.vertical_sync;
  s_c.full_screen_exclusive = o.full_screen == "exclusive";
  s_c.rumble = o.rumble;
  s_c.high_refresh = o.aurora_high_refresh;
  s_c.ray_tracing = o.aurora_ray_tracing;
  s_c.volume = o.volume;
}
}  // namespace

// app_sound.c's pull, called on the audio device's thread by SDL (its stream callback: SDL_AudioStreamCallback, the host's
// convention) and handed on with the program's (APP_PROGRAM_ABI): the program's own function cannot be handed to SDL
extern "C" void* app_sound_pull_thunk(void)
{
  APP_CORE_ENTRY;
  return reinterpret_cast<void*>(+[](void*, void* stream, int additional, int total) { app_sound_pull(stream, additional, total); });
}

extern "C" int app_core_config(const char* path)
{
  APP_CORE_ENTRY;
  if (const std::optional<std::string> refused = ReadLaunch(path, &s_o, &s_host))
  {
    std::fprintf(stderr, "piconet-native: the launch file %s is refused: %s\n", path, refused->c_str());
    return -1;
  }
  // a launch file's match.delay is not taken: every native race has no added delay (NO_ADDED_DELAY)
  if (!s_o.match.empty() && s_o.delay != NO_ADDED_DELAY)
    std::fprintf(stderr, "piconet-native: the launch file's match.delay %u is not taken: native races with no added delay (0)\n",
                 s_o.delay);
  s_o.delay = NO_ADDED_DELAY;
  // the file's text, the base of a race from the menu (app_core_race_begin): its keys stand in every race's text
  {
    std::FILE* f = std::fopen(path, "rb");
    char buf[1 << 14];
    s_base_text.clear();
    for (size_t n; f && (n = std::fread(buf, 1, sizeof buf, f)) > 0;)
      s_base_text.append(buf, n);
    if (f)
      std::fclose(f);
  }
  s_plain = s_o;
  s_read = true;
  Summarize(s_o);
  // Aurora's switches: the environment Aurora reads when it starts (the adapter's aurora.cpp sets the same)
  const std::vector<aurora::Setting> set = aurora::Switches(s_o, [](const char* name) { return std::getenv(name); });
  SetSwitches(set);
  std::fprintf(stderr, "%s\n", aurora::Line(s_o, set).c_str());
  if (app_verbose)
    std::fprintf(stderr, "piconet-native: launch file %s (%s)\n", path, s_o.about.c_str());
  return 0;
}

// ---- the player's settings (M1, Options): the launcher's settings.json (app/OPTIONS.md: every member, how it applies) ----
namespace
{
std::string s_settings_path, s_settings_dir, s_replay_folder;
picojson::object s_settings;       // the file as read: every member kept, ours set over them when written
bool s_settings_on = false, s_settings_bad = false;
bool s_hfr_ready = false;   // the renderer readied for high refresh at the start (a window): the setting applies while running
bool s_rt_ready = false;   // the renderer readied for the rays at the start (a window): the setting applies while running
app_settings s_set{};

// VRR's rule for high refresh (gfx.h gfx_aurora_picture_rate; Aurora's lib/webgpu/vrr.hpp at_top): Aurora is told the pictures a
// second high refresh gives this screen (the run ahead's own PicturesASecond of the setting and the screen's rate; 60 with it off).
// VRR is used only when they are fewer than the screen's refreshes (the game's 60, 180 on a 200 Hz screen); at the refresh (240 on
// 240 Hz) the presents and the pace stay as with VRR off, so VRR never costs a 240 Hz screen its real 240. The same rate tells
// Aurora's CRT beam simulator whether it may run (only at the game's own 60: gfx.h gfx_aurora_crt). `high_refresh`: a setting just
// changed (0: the run ahead's own, runahead::Asked).
void TellPictureRate(double screen_hz, uint32_t high_refresh)
{
  // (the run ahead's own Up to N; a setting changed while running is told with it before the run ahead takes it at its next tick)
  const uint32_t asked = high_refresh != 0 ? high_refresh : runahead::Asked() != 0 ? runahead::Asked() : 60;
  gfx_aurora_picture_rate(runahead::PicturesASecond(asked, screen_hz));
}
constexpr const char* WIDESCREEN[] = {"off", "game", "trueWide"};
constexpr const char* COLOURBLIND[] = {"off", "deuteranopia", "protanopia", "tritanopia"};
constexpr const char* RACE_CHAT[] = {"off", "lobby", "all"};   // "raceChat": Options' Chat in races
constexpr const char* OTHER_SOUNDS[] = {"full", "quieter", "off"};
constexpr const char* SPATIAL_AUDIO[] = {"stereo", "headphones", "5.1", "7.1"};   // "spatialAudio": Options' Spatial audio (app_core.h)
constexpr const char* DISPLAY_MODES[] = {"borderless", "windowed"};
// Options' Render scale (percent of the resolution drawn): 50 to 100 in steps of 5, 100 when left out or out of range
static int RenderScaleOf(int percent) { return percent < 50 || percent > 100 ? 100 : percent / 5 * 5; }

// the machine of a player who has not chosen one (owner 2026-11-15): Wild Goose, the disc's machine table's entry 5
// (game/cardata.lz's names, entry 40 first: Rainbow Phoenix ... Wild Goose, Fire Stingray ... Red Gazelle), at setting
// 100 in its stock colour 0. The launcher's RacerProfile.Default is machine 0 (Red Gazelle).
constexpr int DEFAULT_MACHINE = 5;

// Settings.cs's defaults (LauncherSettings, RacerProfile.Default)
app_settings Defaults()
{
  app_settings s{};
  s.widescreen = 1, s.edges = 1, s.textures = 1, s.volume = 100;
  s.music_volume = 100, s.effects_volume = 100, s.music_on = 1, s.console_sound = APP_CONSOLE_SOUND_DEFAULT;   // (native's own: Music Volume, Sound Effects Volume)
  s.spatial_audio = APP_SPATIAL_AUDIO_DEFAULT;   // (native's own: Spatial audio)
  s.acoustics = APP_ACOUSTICS_DEFAULT;   // (native's own: Acoustics)
  s.other_sounds = 1, s.record_replays = 1, s.show_other_emblems = 1, s.hide_swear_words = 1, s.race_chat = 1;
  s.motion_blur = GFX_MOTION_BLUR_DEFAULT;   // (native's own: Motion Blur; its default is gfx_motion_blur.h's)
  s.custom_textures = 1;   // (native's own: Load custom textures, on: nothing happens until a pack is in the Textures folder)
  s.motion_blur_shutter = GFX_MOTION_BLUR_SHUTTER_DEFAULT;   // (native's own: Motion Blur Shutter; gfx_motion_blur.h)
  s.skip_title = 1;   // (native's own: Skip title screen, the main page first; owner 2026-11-16)
  s.skip_course_intro = 1;   // (native's own: Skip course intro, races start at the countdown; owner 2026-11-19)
  s.auto_update = 1;   // (Settings.cs AutoUpdate)
  s.show_on_discord = 1;   // (Settings.cs ShowOnDiscord)
  s.sound_volume = 50;   // (Settings.cs DefaultSoundVolume)
  std::snprintf(s.name, sizeof s.name, "%s", APP_RACER_NAME_DEFAULT);
  return s;
}

const picojson::value* Find(const picojson::object& o, const char* key)
{
  const auto it = o.find(key);
  return it == o.end() ? nullptr : &it->second;
}
// SettingAsWritten.Whole: a whole number, anything else none (the default)
int Member(const picojson::object& o, const char* key, int absent)
{
  const picojson::value* v = Find(o, key);
  if (!v || !v->is<double>())
    return absent;
  const double d = v->get<double>();
  return d == std::floor(d) && d >= -2147483648.0 && d <= 2147483647.0 ? static_cast<int>(d) : absent;
}
// true or false; anything else the default
bool MemberFlag(const picojson::object& o, const char* key, bool absent)
{
  const picojson::value* v = Find(o, key);
  return v && v->is<bool>() ? v->get<bool>() : absent;
}
// ChoiceConverter: a choice's name, any case, or its number
int MemberWord(const picojson::object& o, const char* key, const char* const* words, int n, int absent)
{
  const picojson::value* v = Find(o, key);
  if (v && v->is<double>())
  {
    const int k = Member(o, key, -1);
    return k >= 0 && k < n ? k : absent;
  }
  if (v && v->is<std::string>())
    for (int i = 0; i < n; ++i)
    {
      const std::string& t = v->get<std::string>();
      if (t.size() == std::strlen(words[i]) &&
          std::equal(t.begin(), t.end(), words[i], [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) ==
                                                                               std::tolower(static_cast<unsigned char>(b)); }))
        return i;
    }
  return absent;
}
// SettingsCheck's Text: a text a box could have written (no control characters, at most `most`), else none
std::string MemberText(const picojson::object& o, const char* key, size_t most)
{
  const picojson::value* v = Find(o, key);
  if (!v || !v->is<std::string>())
    return {};
  const std::string& t = v->get<std::string>();
  if (t.size() > most || std::any_of(t.begin(), t.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; }))
    return {};
  return t;
}

}  // namespace

// PlayerNames.Shown: A-Z 0-9 space . - & (lower case as upper), spaces collapsed and trimmed, 16 at most
extern "C" void app_settings_name_shown(const char* name, char* out, size_t size)
{
  APP_CORE_ENTRY;
  std::string words;
  for (const char* c = name; *c; ++c)
  {
    const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
    if ((u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == ' ' || u == '.' || u == '-' || u == '&')
      words += u;
  }
  std::string text;
  for (size_t i = 0; i < words.size();)
  {
    while (i < words.size() && words[i] == ' ')
      ++i;
    size_t j = i;
    while (j < words.size() && words[j] != ' ')
      ++j;
    if (j > i)
      text += (text.empty() ? "" : " ") + words.substr(i, j - i);
    i = j;
  }
  if (text.size() > 16)
  {
    text.resize(16);
    while (!text.empty() && text.back() == ' ')
      text.pop_back();
  }
  std::snprintf(out, size, "%s", text.c_str());
}

namespace
{
// as Settings.cs and SettingsCheck.cs keep them: anything not on a list reads as the default
app_settings SettingsOf(const picojson::object& o)
{
  const app_settings d = Defaults();
  app_settings s = d;
  // the widescreen: its choice's name; a file of before true widescreen holds true (the game's 16:9) or false (Off)
  if (const picojson::value* w = Find(o, "widescreen"); w && w->is<bool>())
    s.widescreen = w->get<bool>() ? 1 : 0;
  else
    s.widescreen = MemberWord(o, "widescreen", WIDESCREEN, 3, d.widescreen);
  const int hfr = Member(o, "auroraHighRefresh", 0);
  s.high_refresh = hfr == 120 || hfr == 240 ? static_cast<u32>(hfr) : 0;
  // (Piconet TV: the stream is 60 a second: high refresh Off whatever the file says, TvSixty)
  if (app_tv_on())
    s.high_refresh = 0;
  // a file of before 0.6.0: "refreshRate", the higher of the two (HighRefreshOfFormerRefreshRate)
  if (const picojson::value* r = Find(o, "refreshRate"); r && r->is<std::string>())
  {
    const std::string& t = r->get<std::string>();
    const u32 former = t == "120" ? 120u : t == "240" || t == "display" ? 240u : 0u;
    s.high_refresh = std::max(s.high_refresh, former);
  }
  const int edges = Member(o, "auroraEdges", 1);
  s.edges = edges == 4 ? 4 : 1;
  const int tex = Member(o, "auroraTextures", 1);
  s.textures = tex == 4 || tex == 8 || tex == 16 ? tex : 1;
  s.colourblind = MemberWord(o, "auroraColourblind", COLOURBLIND, 4, 0);
  s.render_scale = RenderScaleOf(Member(o, "renderScale", 100));
  s.ray_tracing = MemberFlag(o, "rayTracing", false);
  s.hdr = MemberFlag(o, "hdr", false);   // (native's own: HDR, off by default)
  s.vrr = MemberFlag(o, "vrr", false);   // (native's own: VRR and CRT simulation, off by default)
  s.crt = MemberFlag(o, "crtSimulation", false);
  // High refresh and CRT simulation are one choice (Options turns the other Off): a file with both on (one of before
  // 2026-11-18, where CRT simulation waited for High refresh Off) starts with High refresh, CRT simulation off
  if (s.crt && s.high_refresh != 0)
    s.crt = 0;
  // CRT simulation's row is out of Options for now (owner 2026-11-29; menu_options.c s_display): a setting no row shows
  // never acts. The file's own value stays as it is (below: written Off only in the both-on case, as before).
  s.crt = 0;
  s.per_pixel_lighting = MemberFlag(o, "perPixelLighting", false);   // (native's own: Per-pixel lighting, off by default)
  s.motion_blur = MemberFlag(o, "motionBlur", GFX_MOTION_BLUR_DEFAULT != 0);
  s.custom_textures = MemberFlag(o, "loadCustomTextures", true);
  {
    static const int kShutters[GFX_MOTION_BLUR_SHUTTER_COUNT] = GFX_MOTION_BLUR_SHUTTERS;   // (one of them, else the default)
    const int ms = Member(o, "motionBlurShutter", GFX_MOTION_BLUR_SHUTTER_DEFAULT);
    s.motion_blur_shutter =
        std::find(std::begin(kShutters), std::end(kShutters), ms) != std::end(kShutters) ? ms : GFX_MOTION_BLUR_SHUTTER_DEFAULT;
  }
  const int volume = Member(o, "gameVolume", 100);
  s.volume = volume >= 0 && volume <= 100 ? volume : 100;
  // Music Volume and Sound Effects Volume (native's own: app_sound.c app_sound_set_mix), 0 to 100, else the default
  const int music = Member(o, "musicVolume", 100), effects = Member(o, "effectsVolume", 100);
  s.music_volume = music >= 0 && music <= 100 ? music : 100;
  s.effects_volume = effects >= 0 && effects <= 100 ? effects : 100;
  s.music_on = MemberFlag(o, "musicOn", true);   // Music On / Off (native's own: app_music.h app_music_set)
  s.console_sound = MemberFlag(o, "consoleSound", APP_CONSOLE_SOUND_DEFAULT != 0);   // Console sound (app_sound_render.h)
  s.spatial_audio = MemberWord(o, "spatialAudio", SPATIAL_AUDIO, APP_SPATIAL_VALUES, APP_SPATIAL_AUDIO_DEFAULT);   // Spatial audio (app_sound.c)
  s.acoustics = MemberFlag(o, "acoustics", APP_ACOUSTICS_DEFAULT != 0);   // Acoustics (app_sound_acou.c)
  // ("inputDelay", the launcher's Input delay: not read. Native has no added delay, rollback covers it: every race's
  // match.delay is 0, NO_ADDED_DELAY. The member stays in the file as read, as every member Options does not write)
  s.follow_progression = MemberFlag(o, "followProgression", false);
  s.show_other_emblems = MemberFlag(o, "showOtherEmblems", true);
  s.hide_swear_words = MemberFlag(o, "hideSwearWords", true);
  s.race_chat = MemberWord(o, "raceChat", RACE_CHAT, 3, 1);
  s.vertical_sync = MemberFlag(o, "verticalSync", false);
  s.show_frame_rate = MemberFlag(o, "showFrameRate", false);
  s.other_sounds = MemberWord(o, "otherSounds", OTHER_SOUNDS, 3, d.other_sounds);
  s.show_inputs = MemberFlag(o, "showInputs", false);
  s.inputs_in_picture = MemberFlag(o, "inputsInPicture", false);
  if (const picojson::value* w = Find(o, "inputsWindow"); w && w->is<picojson::object>())
  {
    // InputsPlace: a file edited by hand may hold anything; the window keeps a place on a screen and a size in bounds
    const picojson::object& p = w->get<picojson::object>();
    s.inputs_window[0] = Member(p, "x", 0), s.inputs_window[1] = Member(p, "y", 0);
    s.inputs_window[2] = Member(p, "width", 0), s.inputs_window[3] = Member(p, "height", 0);
    s.inputs_window_kept = s.inputs_window[2] > 0 && s.inputs_window[3] > 0;
  }
  s.reduced_motion = MemberFlag(o, "reducedMotion", false);
  s.skip_title = MemberFlag(o, "skipTitle", true);
  s.skip_course_intro = MemberFlag(o, "skipCourseIntro", true);
  s.mirror_mode = MemberFlag(o, "mirrorMode", false);   // (native's own: Mirror mode, off by default; app_mirror.h)
#ifdef __ANDROID__
  s.touch_pad = MemberFlag(o, "touchPad", true);   // (native's own: the on-screen pad, app_input_touch.h)
#else
  s.touch_pad = MemberFlag(o, "touchPad", false);
#endif
  s.tilt_steering = MemberFlag(o, "tiltSteering", false);
  s.tilt_range = std::clamp(Member(o, "tiltRange", 30), 5, 90);
  s.tilt_dead = std::clamp(Member(o, "tiltDeadZone", 3), 0, s.tilt_range - 1);
  s.display = std::max(0, Member(o, "display", 0));
  s.window_mode = MemberWord(o, "displayMode", DISPLAY_MODES, 2, 0);
  if (const picojson::value* w = Find(o, "windowPlace"); w && w->is<picojson::object>())
  {
    // (a file edited by hand may hold anything: app_window.c uses the place only when it lies on the window's screen)
    const picojson::object& p = w->get<picojson::object>();
    s.window_place[0] = Member(p, "x", 0), s.window_place[1] = Member(p, "y", 0);
    s.window_place[2] = Member(p, "width", 0), s.window_place[3] = Member(p, "height", 0);
    s.window_place_kept = s.window_place[2] > 0 && s.window_place[3] > 0;
    s.window_maximized = MemberFlag(p, "maximized", false);
  }
  s.auto_update = MemberFlag(o, "autoUpdate", true);
  s.show_on_discord = MemberFlag(o, "showOnDiscord", true);
  {
    // the launcher's interface sounds and notices (Settings.cs SoundVolume, SoundMuted, NoticesSilent): Options' Lobby
    // sounds volume and Silent notices (app_sound.c app_sound_attention reads them at each moment)
    const int sounds = Member(o, "soundVolume", 50);
    s.sound_volume = sounds >= 0 && sounds <= 100 ? sounds : 50;
    s.sound_muted = MemberFlag(o, "soundMuted", false);
    s.notices_silent = MemberFlag(o, "noticesSilent", false);
  }
  if (const picojson::value* v = Find(o, "avatar"); v && v->is<std::string>())
  {
    // the avatar (app_core.h app_settings.avatar): "none" or a picture's 64 lowercase hex name; else Machine emblem ("")
    const std::string& a = v->get<std::string>();
    const bool hex = a.size() == 64 && a.find_first_not_of("0123456789abcdef") == std::string::npos;
    std::snprintf(s.avatar, sizeof s.avatar, "%s", hex || a == "none" ? a.c_str() : "");
  }
  {
    // the launcher's server choice (Settings.cs Server and NoServer, SettingsCheck.Sound, SettingsFile.Load): an
    // address that is none means no server (never the official one in its place); blank, or an address a launcher
    // stored for the official server, is the official server ("")
    s.no_server = MemberFlag(o, "noServer", false);
    if (const picojson::value* v = Find(o, "server"); v && v->is<std::string>() && !s.no_server)
    {
      const std::string& raw = v->get<std::string>();
      const auto first = raw.find_first_not_of(" \t\r\n"), last = raw.find_last_not_of(" \t\r\n");
      const std::string t = first == std::string::npos ? std::string() : raw.substr(first, last - first + 1);
      if (t.empty() || app_server_official(t.c_str()))
        s.server[0] = 0;
      else if (app_server_address(raw.c_str()))
        std::snprintf(s.server, sizeof s.server, "%s", t.c_str());
      else
        s.no_server = 1;
    }
  }
  s.storage_advanced = MemberFlag(o, "storageAdvanced", false);
  s.record_replays = MemberFlag(o, "recordReplays", true);
  s.record_practice = MemberFlag(o, "recordPractice", false);
  std::snprintf(s.replay_folder, sizeof s.replay_folder, "%s", MemberText(o, "replayFolder", 1024).c_str());
  s.demo_course = std::max(0, Member(o, "demoCourse", 0));
  std::snprintf(s.demo_music, sizeof s.demo_music, "%s", MemberText(o, "demoMusic", 32).c_str());
  {
    const std::string pack = MemberText(o, "statPack", 40);
    std::snprintf(s.stat_pack, sizeof s.stat_pack, "%s", pack.empty() ? APP_STAT_PACK_DEFAULT : pack.c_str());
  }
  const int camera = Member(o, "raceCamera", 0);
  s.race_camera = camera >= 1 && camera <= 4 ? camera : 0;   // (StartCamera: a view the game takes, else none)
  if (const picojson::value* r = Find(o, "racer"); r && r->is<picojson::object>())
  {
    const std::string name = MemberText(r->get<picojson::object>(), "name", 40);
    char shown[48];
    app_settings_name_shown(name.c_str(), shown, sizeof shown);
    if (shown[0])
      std::snprintf(s.name, sizeof s.name, "%s", shown);
  }
  return s;
}

// the launch text the launcher writes for a start with these settings (GameLaunchFile, GameWindow.Into: each Aurora key
// left out at its default, AuroraLaunchKeys; verticalSync only when on. Rumble is each port's own since 2026-11-16
// (the controller settings: app_input.h app_input_tune), so the launch file never turns it off)
std::string LaunchTextOf(const app_settings& s)
{
  picojson::object f;
  f["about"] = picojson::value(std::string("the player's settings (settings.json)"));
  f["widescreen"] = picojson::value(s.widescreen != 0);
  if (s.widescreen == 2)
    f["trueWidescreen"] = picojson::value(true);
  if (s.edges != 1)
    f["auroraEdges"] = picojson::value(static_cast<double>(s.edges));
  if (s.textures != 1)
    f["auroraTextures"] = picojson::value(static_cast<double>(s.textures));
  if (s.colourblind != 0)
    f["auroraColourblind"] = picojson::value(std::string(COLOURBLIND[s.colourblind & 3]));
  if (s.high_refresh != 0)
    f["auroraHighRefresh"] = picojson::value(static_cast<double>(s.high_refresh));
  if (s.ray_tracing)
    f["auroraRayTracing"] = picojson::value(true);
  if (s.vertical_sync)
    f["verticalSync"] = picojson::value(true);
  f["showFrameRate"] = picojson::value(s.show_frame_rate != 0);
  f["volume"] = picojson::value(static_cast<double>(s.volume));
  return picojson::value(f).serialize(true);
}

// the replay folder: app_paths' Replays ("replayFolder" when the player chose one, else the user files' Replays: a
// data folder's replays); before the paths are set (a tool), the file's member or DIR/replays as before
void ReplayFolderOf(const app_settings& s)
{
  if (app_paths_layout() != APP_LAYOUT_NONE && app_path(APP_PATH_REPLAYS)[0])
  {
    s_replay_folder = app_path(APP_PATH_REPLAYS);
    return;
  }
  s_replay_folder = s.replay_folder[0] ? std::string(s.replay_folder)
                                       : s_settings_dir.empty() ? std::string() : (std::filesystem::path(s_settings_dir) / "replays").string();
}
}  // namespace

extern "C" int app_settings_on(void) { return s_settings_on ? 1 : 0; }
// SettingsCheck.IsServer: 1 to 512 characters with no control character, a ws:// or wss:// address with a host
// (spaces around it allowed: it is kept trimmed)
// Settings.cs FormerDefaultServers: an address a launcher stored for the official server (the two former Fly
// coordinators and the official address), which reads as the official server; 1 or 0 (spaces around it allowed)
extern "C" int app_server_official(const char* text)
{
  APP_CORE_ENTRY;
  if (!text)
    return 0;
  const std::string raw = text;
  const auto first = raw.find_first_not_of(" \t\r\n"), last = raw.find_last_not_of(" \t\r\n");
  const std::string t = first == std::string::npos ? std::string() : raw.substr(first, last - first + 1);
  static const char* const kFormer[] = {"wss://piconet-coordinator.fly.dev/ws", "wss://piconet-b-coordinator.fly.dev/ws",
                                        APP_OFFICIAL_SERVER};
  return std::any_of(std::begin(kFormer), std::end(kFormer), [&](const char* f) { return t == f; }) ? 1 : 0;
}
extern "C" int app_server_address(const char* text)
{
  APP_CORE_ENTRY;
  if (!text)
    return 0;
  const std::string raw = text;
  if (raw.empty() || raw.size() > 512 ||
      std::any_of(raw.begin(), raw.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; }))
    return 0;
  const auto first = raw.find_first_not_of(' '), last = raw.find_last_not_of(' ');
  if (first == std::string::npos)
    return 0;
  const std::string t = raw.substr(first, last - first + 1);
  const std::size_t at = t.rfind("wss://", 0) == 0 ? 6 : t.rfind("ws://", 0) == 0 ? 5 : 0;
  if (!at || at >= t.size())
    return 0;
  const char c = t[at];
  return c != '/' && c != ':' && c != '?' && c != '#' && c != ' ' && c != '@' ? 1 : 0;
}
namespace
{
int WriteSettings();
}
extern "C" void app_settings_get(app_settings* out) { *out = s_settings_on ? s_set : Defaults(); }
extern "C" const char* app_settings_replay_folder(void) { return s_replay_folder.c_str(); }
// the start, once the storage keys chose the folders (app_main.c storage_start): the replay folder taken again (it was
// first made at app_settings_open, before them, so a "replayFolder" of the player's was not the one recorded into or listed)
extern "C" void app_settings_replay_folder_chosen(void) { ReplayFolderOf(s_set); }
extern "C" const char* app_settings_folder(void) { return s_settings_dir.c_str(); }

extern "C" int app_settings_open(const char* dir, int window)
{
  APP_CORE_ENTRY;
  s_settings_dir = dir;
  s_settings_path = (std::filesystem::path(dir) / "settings.json").string();
  s_settings.clear();
  bool found = false;
  if (std::FILE* f = std::fopen(s_settings_path.c_str(), "rb"))
  {
    std::string text;
    char buf[1 << 14];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0 && text.size() <= (1u << 20);)
      text.append(buf, n);
    std::fclose(f);
    found = true;
    picojson::value v;
    const std::string err = text.size() > (1u << 20)   ? std::string("longer than 1 MiB")
                            : !app_json::Parseable(text) ? std::string("nested too deep, cut short, or a number too large")
                                                         : picojson::parse(v, text);
    if (err.empty() && v.is<picojson::object>())
      s_settings = v.get<picojson::object>();
    else
    {
      s_settings_bad = true;
      std::fprintf(stderr, "piconet-native: %s is not one JSON object (%s): the launcher's defaults, and the file is never written over\n",
                   s_settings_path.c_str(), err.empty() ? "another kind of value" : err.c_str());
    }
  }
  s_set = SettingsOf(s_settings);
  if (!s_settings_bad && !s_set.crt && s_set.high_refresh != 0 && MemberFlag(s_settings, "crtSimulation", false))
  {
    // (both on in the file: High refresh kept, CRT simulation written Off, SettingsOf)
    s_settings["crtSimulation"] = picojson::value(false);
    std::fprintf(stderr, "piconet-native: settings.json had High refresh and CRT simulation both on: High refresh kept, CRT simulation "
                 "set Off (%s)\n", WriteSettings() == 0 ? "written" : "not written");
  }
  if (!found)   // no settings yet: the native program's own start, true widescreen; High refresh Off (owner 2026-11-22:
    s_set.widescreen = 2;   // advanced features off by default, the player sets them)
  ReplayFolderOf(s_set);
  const std::string text = LaunchTextOf(s_set);
  Options o;
  if (const std::optional<std::string> refused = ParseLaunch(text, &o, &s_host))
  {
    std::fprintf(stderr, "piconet-native: the settings' launch text is refused: %s\n", refused->c_str());
    return -1;
  }
  s_o = o;
  s_base_text = text;
  s_plain = s_o;
  s_read = true;
  s_settings_on = true;
  Summarize(s_o);
  // The picture's settings change while the program runs (Options: app_settings_picture), so with a window the renderer is
  // readied for high refresh whatever the setting: its set (aurora_switches.cpp HIGH_REFRESH_SET, the redraw, its pacing) as
  // for "Up to 240", the run ahead started for it and then set to the setting (app_core_start: runahead::SetAsked). Off is then
  // the run ahead's 60 path (a 60 Hz screen's: the game's own pictures, nothing between, the redraw idle: AURORA_REDRAW_IDLE)
  // and the presents wait for the refresh only with Vertical sync (the set's AURORA_PRESENT_FIFO left out). Ray tracing the
  // same: with a window its set (aurora_switches.cpp RAY_TRACING_SET) is there whatever the setting, so Aurora's device and its
  // live pass are made ready at the start, and AURORA_RT_SHOWN says whether the rays are shown (Aurora's rt_rays.hpp: every
  // switch of the set applies only while they are); the setting then turns them on and off (app_settings_picture's rays).
  // Off: the set's AURORA_ANISO_GX is left to the setting's own value (the picture's settings hand it over while running).
  // Piconet TV draws 60 pictures a second, always (the owner, 2026-12-02: "it's not trying to run spectator at 240 fps
  // right?"): the stream is 60, and pictures between on a fast screen would cost a weak GPU for nothing. The settings'
  // high refresh reads Off (SettingsOf), and the window readies no high refresh at all: no run ahead, no redraw, the
  // game's own pictures at its own pace, whatever the screen's rate.
  s_hfr_ready = window != 0 && !app_tv_on();
  if (window != 0 && app_tv_on())
    std::fprintf(stderr, "piconet-native: Piconet TV: 60 pictures a second (high refresh off whatever the settings or the "
                         "screen's rate say: no run ahead, no pictures between)\n");
#if defined(_WIN32)
  s_rt_ready = window != 0 && app_rays_available();   // (off until reworked with bloom: no ray set at all, app_core.h)
#else
  s_rt_ready = false;   // the rays' live pass is Direct3D 12's only: Linux's window readies no ray set
#endif
  Options ready = s_o;
  if (s_hfr_ready && ready.aurora_high_refresh == 0)
    ready.aurora_high_refresh = 240;
  if (s_rt_ready)
    ready.aurora_ray_tracing = true;
  std::vector<aurora::Setting> set = aurora::Switches(ready, [](const char* name) { return std::getenv(name); });
  if (s_rt_ready && std::getenv("AURORA_RT_SHOWN") == nullptr)
  {
    if (!s_o.aurora_ray_tracing && std::getenv("AURORA_ANISO_GX") == nullptr)
      std::erase_if(set, [](const aurora::Setting& sw) { return sw.name == "AURORA_ANISO_GX"; });
    set.push_back({"AURORA_RT_SHOWN", s_o.aurora_ray_tracing ? "1" : "0"});
  }
  // HDR is the program's own setting (Options > GRAPHICS > HDR), apart from Ray tracing: AURORA_HDR tells Aurora so at every
  // start (its lib/webgpu/hdr.hpp: on or off while running from then on, the ray set's own AURORA_LOOK_HDR not asked), 1 with
  // the setting on. A test's AURORA_HDR in the environment stays.
  if (std::getenv("AURORA_HDR") == nullptr)
    set.push_back({"AURORA_HDR", s_settings_on && s_set.hdr ? "1" : "0"});
  // VRR and CRT simulation the same way (Options > DISPLAY; Aurora's lib/webgpu/vrr.hpp and lib/gfx/crt.hpp): AURORA_VRR
  // and AURORA_CRT say at every start that the settings are the program's, 1 with the row on. A test's own stay.
  if (std::getenv("AURORA_VRR") == nullptr)
    set.push_back({"AURORA_VRR", s_settings_on && s_set.vrr && !s_set.window_mode ? "1" : "0"});
  if (std::getenv("AURORA_CRT") == nullptr)
    set.push_back({"AURORA_CRT", s_settings_on && s_set.crt && !s_set.window_mode ? "1" : "0"});   // (Windowed: never; its row says so)
  if (s_hfr_ready && s_o.aurora_high_refresh == 0)
  {
    if (!s_o.vertical_sync && std::getenv("AURORA_PRESENT_FIFO") == nullptr)
      std::erase_if(set, [](const aurora::Setting& sw) { return sw.name == "AURORA_PRESENT_FIFO"; });
    if (std::getenv("AURORA_REDRAW_IDLE") == nullptr)
      set.push_back({"AURORA_REDRAW_IDLE", "1"});
  }
  SetSwitches(set);
  std::fprintf(stderr, "piconet-native: the player's settings: %s (%s)\n%s\n", s_settings_path.c_str(),
               found ? "read" : "none yet: the program's own start until Options change one", aurora::Line(s_o, set).c_str());
  return 0;
}

extern "C" int app_settings_put(const app_settings* s)
{
  APP_CORE_ENTRY;
  if (!s_settings_on)
    return -1;
  // (the server's members are written only when Options changed them: an address a launcher stored for the official
  // server stays as the file has it, as every member no row changed)
  const bool server_changed = std::strcmp(s_set.server, s->server) != 0 || (s_set.no_server != 0) != (s->no_server != 0);
  s_set = *s;
  ReplayFolderOf(s_set);
  // the next race's text and the demo's options after it (the picture's settings apply at once: app_settings_picture)
  s_base_text = LaunchTextOf(s_set);
  Options o;
  if (!ParseLaunch(s_base_text, &o, &s_host))
  {
    o.launch_file = s_plain.launch_file;
    s_plain = o;
  }
  if (s_settings_bad)
    return -1;
  // the members Options sets, as Settings.cs writes them (JsonSerializerDefaults.Web: camelCase; a choice by its
  // camelCase name; RecordPractice left out while off, as WhenWritingDefault): every other member kept as read
  picojson::object& m = s_settings;
  const auto flag = [&](const char* key, int v) { m[key] = picojson::value(v != 0); };
  const auto whole = [&](const char* key, int v) { m[key] = picojson::value(static_cast<double>(v)); };
  const auto word = [&](const char* key, const char* v) { m[key] = picojson::value(std::string(v)); };
  word("widescreen", WIDESCREEN[std::clamp(s->widescreen, 0, 2)]);
  whole("auroraHighRefresh", static_cast<int>(s->high_refresh));
  m.erase("refreshRate");   // (taken over by auroraHighRefresh: not written back, SettingsStore.Load)
  whole("auroraEdges", s->edges);
  whole("auroraTextures", s->textures);
  word("auroraColourblind", COLOURBLIND[s->colourblind & 3]);
  whole("renderScale", RenderScaleOf(s->render_scale));
  flag("rayTracing", s->ray_tracing);
  flag("hdr", s->hdr);
  flag("vrr", s->vrr);
  // (crtSimulation: no row sets it for now, owner 2026-11-29: kept as read, as every member no row changes; it was written
  // back as the Off SettingsOf reads it, so any other save turned the file's true to false: render1-vk173)
  flag("perPixelLighting", s->per_pixel_lighting);
  m.erase("blackFrameInsertion");   // (black frame insertion's, removed 2026-11-17 for CRT simulation: not written back)
  flag("motionBlur", s->motion_blur);
  flag("loadCustomTextures", s->custom_textures);
  whole("motionBlurShutter", s->motion_blur_shutter);
  whole("gameVolume", s->volume);
  whole("musicVolume", s->music_volume);
  whole("effectsVolume", s->effects_volume);
  flag("musicOn", s->music_on);
  flag("consoleSound", s->console_sound);
  word("spatialAudio", SPATIAL_AUDIO[std::clamp(s->spatial_audio, 0, APP_SPATIAL_VALUES - 1)]);
  flag("acoustics", s->acoustics);
  m.erase("surround");   // (0.7.50's unreleased builds' "Surround": not read, not written back)
  m.erase("rumble");   // (the one Rumble switch of before: each port's own since 2026-11-16, app_input.h app_input_tune)
  flag("followProgression", s->follow_progression);
  flag("showOtherEmblems", s->show_other_emblems);
  flag("hideSwearWords", s->hide_swear_words);
  word("raceChat", RACE_CHAT[std::clamp(s->race_chat, 0, 2)]);
  flag("verticalSync", s->vertical_sync);
  flag("showFrameRate", s->show_frame_rate);
  word("otherSounds", OTHER_SOUNDS[std::clamp(s->other_sounds, 0, 2)]);
  flag("showInputs", s->show_inputs);
  if (s->inputs_in_picture)
    flag("inputsInPicture", 1);
  else
    m.erase("inputsInPicture");
  flag("reducedMotion", s->reduced_motion);
  flag("skipTitle", s->skip_title);
  flag("skipCourseIntro", s->skip_course_intro);
  flag("mirrorMode", s->mirror_mode);
  flag("touchPad", s->touch_pad);
  flag("tiltSteering", s->tilt_steering);
  whole("tiltRange", s->tilt_range);
  whole("tiltDeadZone", s->tilt_dead);
  if (s->display > 0)
    whole("display", s->display);
  else
    m.erase("display");
  if (s->window_mode == 1)
    word("displayMode", DISPLAY_MODES[1]);
  else
    m.erase("displayMode");   // (Borderless, the default: left out)
  flag("autoUpdate", s->auto_update);
  flag("showOnDiscord", s->show_on_discord);
  whole("soundVolume", std::clamp(s->sound_volume, 0, 100));
  flag("soundMuted", s->sound_muted);
  flag("noticesSilent", s->notices_silent);
  if (s->avatar[0])
    m["avatar"] = picojson::value(std::string(s->avatar));
  else
    m.erase("avatar");   // (Machine emblem, the default: left out)
  if (server_changed)
  {
    // as Settings.cs writes them: "server" the address, or null for the official server (Server has no ignore
    // condition); "noServer" true, else left out (WhenWritingDefault)
    m["server"] = s->server[0] && !s->no_server ? picojson::value(std::string(s->server)) : picojson::value();
    if (s->no_server)
      flag("noServer", 1);
    else
      m.erase("noServer");
  }
  flag("storageAdvanced", s->storage_advanced);
  flag("recordReplays", s->record_replays);
  if (s->record_practice)
    flag("recordPractice", 1);
  else
    m.erase("recordPractice");
  whole("raceCamera", s->race_camera);
  {
    // the racer's name inside "racer" (RacerProfile), the profile's other members kept; a file with none: the default
    // profile's members as Settings.cs writes them (RacerProfile.Default: RACER, colour 232 67 46), its machine the
    // Wild Goose (DEFAULT_MACHINE) in place of the launcher's machine 0
    picojson::value& r = m["racer"];
    if (!r.is<picojson::object>())
    {
      picojson::object p, c;
      c["r"] = picojson::value(232.0), c["g"] = picojson::value(67.0), c["b"] = picojson::value(46.0);
      p["machine"] = picojson::value(static_cast<double>(DEFAULT_MACHINE)), p["color"] = picojson::value(c),
      p["setting"] = picojson::value(100.0), p["stockColor"] = picojson::value(0.0);
      r = picojson::value(p);
    }
    r.get<picojson::object>()["name"] = picojson::value(std::string(s->name));
  }
  return WriteSettings();
}

// The player's secret for the lobby link (settings.json "playerKey", as Launcher.Core's LauncherSettings.PlayerKey:
// PlayerTags.NewKey's 32 random bytes in base64url, 43 characters, never shown). The server works the player's tag out
// from it, so the tag is the same at every visit to one server (Social's hide list keeps players by it:
// net/emblem_files.h). Made once when there is none and kept; a run without settings keeps one for the run only
// (PICONET_TEST_PLAYER_KEY: a test's own).
extern "C" const char* app_settings_player_key(void)
{
  APP_CORE_ENTRY;
  static std::string key;
  auto valid = [](const std::string& k) {
    return k.size() == 43 && std::all_of(k.begin(), k.end(), [](char c) {
             return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
           });
  };
  if (!key.empty())
    return key.c_str();
  if (const auto it = s_settings.find("playerKey"); it != s_settings.end() && it->second.is<std::string>() && valid(it->second.get<std::string>()))
    return (key = it->second.get<std::string>()).c_str();
  if (const char* t = std::getenv("PICONET_TEST_PLAYER_KEY"); !s_settings_on && t && valid(t))
    return (key = t).c_str();   // (a test's run without settings, --config: its own key, so its tag is the same each run)
  static const char kB64Url[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::random_device rd;   // (the system's source: rand_s on Windows, getrandom / /dev/urandom on Linux)
  uint8_t b[33] = {0};
  for (int i = 0; i < 32; i += 4)
  {
    const uint32_t r = rd();
    b[i] = static_cast<uint8_t>(r), b[i + 1] = static_cast<uint8_t>(r >> 8), b[i + 2] = static_cast<uint8_t>(r >> 16),
    b[i + 3] = static_cast<uint8_t>(r >> 24);
  }
  for (int i = 0; i < 33; i += 3)
  {
    const uint32_t v = (uint32_t(b[i]) << 16) | (uint32_t(b[i + 1]) << 8) | b[i + 2];
    key += kB64Url[v >> 18], key += kB64Url[(v >> 12) & 63], key += kB64Url[(v >> 6) & 63], key += kB64Url[v & 63];
  }
  key.resize(43);   // (32 bytes: the 43rd character holds their last 4 bits and 2 zero bits, as base64url writes it)
  if (s_settings_on && !s_settings_bad)
  {
    s_settings["playerKey"] = picojson::value(key);
    std::fprintf(stderr, "piconet-native: the player's key made and kept (settings.json playerKey): %s\n",
                 WriteSettings() == 0 ? "written" : "not written");
  }
  return key.c_str();
}

extern "C" int app_settings_put_stat_pack(const char* name)
{
  APP_CORE_ENTRY;
  std::snprintf(s_set.stat_pack, sizeof s_set.stat_pack, "%s", name && name[0] ? name : APP_STAT_PACK_DEFAULT);
  if (!s_settings_on || s_settings_bad)
    return -1;
  if (std::strcmp(s_set.stat_pack, APP_STAT_PACK_DEFAULT) != 0)
    s_settings["statPack"] = picojson::value(std::string(s_set.stat_pack));
  else
    s_settings.erase("statPack");
  return WriteSettings();
}

extern "C" int app_settings_put_demo(int course, const char* music)
{
  APP_CORE_ENTRY;
  if (!s_settings_on || s_settings_bad)
    return -1;
  s_set.demo_course = std::max(0, course);
  std::snprintf(s_set.demo_music, sizeof s_set.demo_music, "%s", music ? music : "");
  if (s_set.demo_course)
    s_settings["demoCourse"] = picojson::value(static_cast<double>(s_set.demo_course));
  else
    s_settings.erase("demoCourse");
  if (s_set.demo_music[0])
    s_settings["demoMusic"] = picojson::value(std::string(s_set.demo_music));
  else
    s_settings.erase("demoMusic");
  return WriteSettings();
}

extern "C" int app_settings_emblem_colours_get(uint32_t out[8])
{
  const picojson::value* v = s_settings_on ? Find(s_settings, "emblemColours") : nullptr;
  if (!v || !v->is<picojson::array>())
    return 0;
  int n = 0;
  for (const picojson::value& e : v->get<picojson::array>())
  {
    if (n >= 8 || !e.is<std::string>())
      continue;
    const std::string& h = e.get<std::string>();
    unsigned rgb = 0;
    if (h.size() == 7 && h[0] == '#' && std::sscanf(h.c_str() + 1, "%6x", &rgb) == 1)
      out[n++] = static_cast<uint32_t>(rgb) << 8;   // (a bad entry left out, as Settings.cs leaves a bad value)
  }
  return n;
}

extern "C" int app_settings_emblem_colours_put(const uint32_t in[8], int n)
{
  if (!s_settings_on || s_settings_bad)
    return -1;
  picojson::array a;
  for (int i = 0; i < n && i < 8; i++)
  {
    char h[8];
    std::snprintf(h, sizeof h, "#%06X", static_cast<unsigned>(in[i] >> 8));
    a.push_back(picojson::value(std::string(h)));
  }
  if (a.empty())
    s_settings.erase("emblemColours");
  else
    s_settings["emblemColours"] = picojson::value(a);
  return WriteSettings();
}

// The player's music (app_music.h), its own member: {"shuffle": bool, "repeat": "all"|"one", "playlists": [{"id", "name",
// "tracks": [names]}], "courses": {"N": choice}}; the demo's choice is "demoMusic" (the picker's key). A member of
// another kind, a name too long or with control characters, is left out as Settings.cs leaves a bad value.
extern "C" void app_settings_get_music(app_music_store* out)
{
  APP_CORE_ENTRY;
  std::memset(out, 0, sizeof *out);
  std::snprintf(out->demo, sizeof out->demo, "%s", s_set.demo_music);
  const picojson::value* m = s_settings_on ? Find(s_settings, "music") : nullptr;
  if (!m || !m->is<picojson::object>())
    return;
  const picojson::object& o = m->get<picojson::object>();
  out->shuffle = MemberFlag(o, "shuffle", false);
  out->repeat_one = MemberText(o, "repeat", 8) == "one";
  if (const picojson::value* ls = Find(o, "playlists"); ls && ls->is<picojson::array>())
  {
    int k = 0;
    for (const picojson::value& v : ls->get<picojson::array>())
    {
      if (k >= APP_MUSIC_LISTS || !v.is<picojson::object>())
        continue;
      const picojson::object& p = v.get<picojson::object>();
      const int id = Member(p, "id", 0);
      if (id < 1)
        continue;
      app_music_list& l = out->list[k++];
      l.id = id;
      std::snprintf(l.name, sizeof l.name, "%s", MemberText(p, "name", APP_MUSIC_NAME - 1).c_str());
      if (const picojson::value* ts = Find(p, "tracks"); ts && ts->is<picojson::array>())
        for (const picojson::value& t : ts->get<picojson::array>())
          if (l.n < APP_MUSIC_LIST_TRACKS && t.is<std::string>() && !t.get<std::string>().empty() &&
              t.get<std::string>().size() < APP_MUSIC_ID)
            std::snprintf(l.track[l.n++], APP_MUSIC_ID, "%s", t.get<std::string>().c_str());
    }
  }
  if (const picojson::value* fs = Find(o, "favourites"); fs && fs->is<picojson::array>())
    for (const picojson::value& t : fs->get<picojson::array>())
      if (out->fav_n < APP_MUSIC_LIST_TRACKS && t.is<std::string>() && !t.get<std::string>().empty() &&
          t.get<std::string>().size() < APP_MUSIC_ID)
        std::snprintf(out->fav[out->fav_n++], APP_MUSIC_ID, "%s", t.get<std::string>().c_str());
  if (const picojson::value* cs = Find(o, "courses"); cs && cs->is<picojson::object>())
    for (const auto& [key, v] : cs->get<picojson::object>())
    {
      const int c = std::atoi(key.c_str());
      if (c >= 0 && c < APP_MUSIC_COURSES && v.is<std::string>() && v.get<std::string>().size() < APP_MUSIC_ID)
        std::snprintf(out->course[c], APP_MUSIC_ID, "%s", v.get<std::string>().c_str());
    }
}

extern "C" int app_settings_put_music(const app_music_store* in)
{
  APP_CORE_ENTRY;
  if (!s_settings_on || s_settings_bad)
    return -1;
  picojson::object o;
  o["shuffle"] = picojson::value(in->shuffle != 0);
  o["repeat"] = picojson::value(std::string(in->repeat_one ? "one" : "all"));
  picojson::array ls;
  for (const app_music_list& l : in->list)
  {
    if (!l.id)
      continue;
    picojson::object p;
    p["id"] = picojson::value(static_cast<double>(l.id));
    p["name"] = picojson::value(std::string(l.name));
    picojson::array ts;
    for (int i = 0; i < l.n; i++)
      ts.push_back(picojson::value(std::string(l.track[i])));
    p["tracks"] = picojson::value(ts);
    ls.push_back(picojson::value(p));
  }
  o["playlists"] = picojson::value(ls);
  picojson::array fs;
  for (int i = 0; i < in->fav_n; i++)
    fs.push_back(picojson::value(std::string(in->fav[i])));
  o["favourites"] = picojson::value(fs);
  picojson::object cs;
  for (int c = 0; c < APP_MUSIC_COURSES; c++)
    if (in->course[c][0])
      cs[std::to_string(c)] = picojson::value(std::string(in->course[c]));
  o["courses"] = picojson::value(cs);
  s_settings["music"] = picojson::value(o);
  std::snprintf(s_set.demo_music, sizeof s_set.demo_music, "%s", in->demo);
  if (s_set.demo_music[0])
    s_settings["demoMusic"] = picojson::value(std::string(s_set.demo_music));
  else
    s_settings.erase("demoMusic");
  return WriteSettings();
}

extern "C" int app_settings_put_inputs_window(int x, int y, int width, int height)
{
  APP_CORE_ENTRY;
  if (!s_settings_on || s_settings_bad)
    return -1;
  s_set.inputs_window[0] = x, s_set.inputs_window[1] = y, s_set.inputs_window[2] = width, s_set.inputs_window[3] = height;
  s_set.inputs_window_kept = 1;
  picojson::object p;
  p["x"] = picojson::value(static_cast<double>(x)), p["y"] = picojson::value(static_cast<double>(y));
  p["width"] = picojson::value(static_cast<double>(width)), p["height"] = picojson::value(static_cast<double>(height));
  s_settings["inputsWindow"] = picojson::value(p);
  return WriteSettings();
}

extern "C" int app_settings_put_window(int x, int y, int width, int height, int maximized, int display)
{
  APP_CORE_ENTRY;
  if (!s_settings_on || s_settings_bad)
    return -1;
  s_set.window_place[0] = x, s_set.window_place[1] = y, s_set.window_place[2] = width, s_set.window_place[3] = height;
  s_set.window_place_kept = 1, s_set.window_maximized = maximized != 0;
  picojson::object p;
  p["x"] = picojson::value(static_cast<double>(x)), p["y"] = picojson::value(static_cast<double>(y));
  p["width"] = picojson::value(static_cast<double>(width)), p["height"] = picojson::value(static_cast<double>(height));
  p["maximized"] = picojson::value(maximized != 0);
  s_settings["windowPlace"] = picojson::value(p);
  s_set.display = std::max(0, display);
  if (s_set.display > 0)
    s_settings["display"] = picojson::value(static_cast<double>(s_set.display));
  else
    s_settings.erase("display");
  return WriteSettings();
}

// The storage keys (app_core.h app_storage, app_paths.h): the folders as the file names them, "" each default
extern "C" void app_settings_get_storage(app_storage* out)
{
  APP_CORE_ENTRY;
  std::memset(out, 0, sizeof *out);
  if (!s_settings_on)
    return;
  static const char* const keys[APP_PATH_USER_KINDS] = APP_PATH_KIND_KEYS;
  const auto text = [](const picojson::object& o, const char* key, char* to, size_t n) {
    std::snprintf(to, n, "%s", MemberText(o, key, 512).c_str());
  };
  text(s_settings, "userDataFolder", out->paths.user, sizeof out->paths.user);
  text(s_settings, "replayFolder", out->paths.kind[APP_PATH_REPLAYS], sizeof out->paths.kind[0]);
  if (const picojson::value* f = Find(s_settings, "folders"); f && f->is<picojson::object>())
    for (int k = 0; k < APP_PATH_USER_KINDS; k++)
      if (k != APP_PATH_REPLAYS)
        text(f->get<picojson::object>(), keys[k], out->paths.kind[k], sizeof out->paths.kind[k]);
  text(s_settings, "cacheFolder", out->paths.cache, sizeof out->paths.cache);
  text(s_settings, "cacheMoveFrom", out->cache_from, sizeof out->cache_from);
  text(s_settings, "discPath", out->disc, sizeof out->disc);
}

extern "C" int app_settings_put_storage(const app_storage* in)
{
  APP_CORE_ENTRY;
  if (!s_settings_on || s_settings_bad)
    return -1;
  static const char* const keys[APP_PATH_USER_KINDS] = APP_PATH_KIND_KEYS;
  const auto put = [](picojson::object& o, const char* key, const char* v) {
    if (v[0])
      o[key] = picojson::value(std::string(v));
    else
      o.erase(key);
  };
  put(s_settings, "userDataFolder", in->paths.user);
  put(s_settings, "replayFolder", in->paths.kind[APP_PATH_REPLAYS]);
  std::snprintf(s_set.replay_folder, sizeof s_set.replay_folder, "%s", in->paths.kind[APP_PATH_REPLAYS]);
  picojson::object folders;
  if (const picojson::value* f = Find(s_settings, "folders"); f && f->is<picojson::object>())
    folders = f->get<picojson::object>();   // (a member of a later version kept)
  for (int k = 0; k < APP_PATH_USER_KINDS; k++)
    if (k != APP_PATH_REPLAYS)
      put(folders, keys[k], in->paths.kind[k]);
  if (folders.empty())
    s_settings.erase("folders");
  else
    s_settings["folders"] = picojson::value(folders);
  put(s_settings, "cacheFolder", in->paths.cache);
  put(s_settings, "cacheMoveFrom", in->cache_from);
  put(s_settings, "discPath", in->disc);
  ReplayFolderOf(s_set);
  return WriteSettings();
}

namespace
{
// settings.json from s_settings: written beside the file and moved over it, as the launcher writes its own (a game
// never reads a file cut short); 0, or -1 not written
int WriteSettings()
{
  picojson::object& m = s_settings;
  std::error_code made;
  std::filesystem::create_directories(std::filesystem::path(s_settings_path).parent_path(), made);
  const std::string tmp = s_settings_path + ".native-tmp";
  std::FILE* f = std::fopen(tmp.c_str(), "wb");
  if (!f)
    return -1;
  const std::string text = picojson::value(m).serialize(true);
  const bool wrote = std::fwrite(text.data(), 1, text.size(), f) == text.size();
  if (std::fclose(f) != 0 || !wrote)
  {
    std::remove(tmp.c_str());
    return -1;
  }
  std::error_code ec;
  std::filesystem::rename(tmp, s_settings_path, ec);   // (replaces the file: MoveFileEx's REPLACE_EXISTING on Windows)
  if (ec)
  {
    std::remove(tmp.c_str());
    return -1;
  }
  return 0;
}

// The picture's settings while running (Options): the core's part applied here, Aurora's switches of them handed back for the
// renderer (app_menu.c gives them to gfx_aurora_settings). Aurora's from the same mapping as the start's (aurora::Switches),
// over the environment as it was before the start set any, with ray tracing as the setting has it now (its rays word: Aurora turns
// them on once readied, off at once).
extern "C" void app_settings_picture(const app_settings* st, app_picture* out)
{
  APP_CORE_ENTRY;
  Options o;
  if (ParseLaunch(LaunchTextOf(*st), &o, &s_host))
    o = s_plain;
  o.aurora_ray_tracing = s_rt_ready ? st->ray_tracing != 0 : s_o.aurora_ray_tracing;
  const std::vector<aurora::Setting> set = aurora::Switches(o, EnvironmentBefore);
  const auto value = [&](const char* name) -> const char* {
    for (const aurora::Setting& sw : set)
      if (sw.name == name)
        return sw.value.c_str();
    return EnvironmentBefore(name);
  };
  const auto number = [&](const char* name, uint32_t absent) {
    const char* v = value(name);
    return v ? static_cast<uint32_t>(std::strtoul(v, nullptr, 10)) : absent;
  };
  *out = {};
  out->msaa = std::max<uint32_t>(1, number("AURORA_MSAA", 1));
  out->anisotropy = number("AURORA_ANISO", 0);
  {
    const char* gx = value("AURORA_ANISO_GX");
    out->aniso_gx = gx == nullptr || gx[0] != '0';
    const char* all = value("AURORA_ANISO_ALL");
    out->aniso_all = all != nullptr && all[0] == '1';
  }
  {
    const char* c = value("AURORA_COLOURBLIND");
    for (uint32_t k = 1; k < 4 && c; ++k)
      if (std::strcmp(c, COLOURBLIND[k]) == 0)
        out->colourblind = k;
  }
  const char* fifo = EnvironmentBefore("AURORA_PRESENT_FIFO");
  out->vsync = st->vertical_sync || st->high_refresh != 0 || (fifo && fifo[0] == '1');
  out->render_scale = static_cast<uint32_t>(RenderScaleOf(st->render_scale));
  out->pictures_between = s_hfr_ready && st->high_refresh != 0;
  out->rays = s_rt_ready ? st->ray_tracing != 0 : -1;
  out->hdr = st->hdr != 0;
  // (Windowed, Display mode: neither VRR nor CRT simulation, both need the window over the whole screen; their rows say so
  // and keep the setting for Borderless)
  out->vrr = st->vrr != 0 && !st->window_mode;
  out->crt = st->crt != 0 && !st->window_mode;
  out->widescreen = o.widescreen;
  out->true_widescreen = o.true_widescreen;
  // the core's: the game's screen option and true widescreen's word from the next field, the run ahead's Up to N
  if (s_started)
    SetPicture(o.widescreen, o.true_widescreen);
  s_o.widescreen = o.widescreen, s_o.true_widescreen = o.true_widescreen;
  s_c.widescreen = o.widescreen, s_c.true_widescreen = o.true_widescreen;
  s_c.vertical_sync = st->vertical_sync;
  if (s_hfr_ready && s_started)
    TellPictureRate(app_window_screen_hz(), st->high_refresh != 0 ? st->high_refresh : 60);   // (VRR's rule, before the settings reach Aurora)
  if (s_hfr_ready && s_c.high_refresh != st->high_refresh)
  {
    s_c.high_refresh = st->high_refresh;
    s_o.aurora_high_refresh = st->high_refresh;
    if (s_started)
      runahead::SetAsked(st->high_refresh);
  }
}

// RacerProfile.LookOf(machine): its entry in "looks" (the last), else the profile's own look when it is the profile's
// machine, else the machine's stock colour 0 with the profile's setting. Members as System.Text.Json reads the record:
// left out, the constructor's default (StockColor 0, Setting 100); "stockColor": null with "color", own paint.
struct Look
{
  int stock_colour;   // 0-3, -1 own paint
  uint32_t rgb;       // RRGGBB00: the own paint; beside a stock colour, the machine's paint kept for later (0 none)
  int setting;
};
uint32_t RgbOf(const picojson::value* c)
{
  if (!c || !c->is<picojson::object>())
    return 0;
  const picojson::object& o = c->get<picojson::object>();
  const auto shade = [&](const char* k) { return static_cast<uint32_t>(std::clamp(Member(o, k, 0), 0, 255)); };
  return shade("r") << 24 | shade("g") << 16 | shade("b") << 8;
}
Look LookOfObject(const picojson::object& o, uint32_t fallback_rgb)
{
  Look l{0, 0, std::clamp(Member(o, "setting", 100), 0, 100)};
  const picojson::value* sc = Find(o, "stockColor");
  if (sc && sc->is<picojson::null>())
  {
    const picojson::value* c = Find(o, "color");
    l.stock_colour = -1, l.rgb = c ? RgbOf(c) : fallback_rgb;
  }
  else
    l.stock_colour = std::clamp(Member(o, "stockColor", 0), 0, 3);
  return l;
}
// a machine's own paint kept in its entry of "looks" (its "color", beside a stock colour too: the machine choice's
// X and Y step through the four stock colours and the paint, and none of them loses it); 0 none
uint32_t KeptPaint(const picojson::object& r, int machine)
{
  if (const picojson::value* ls = Find(r, "looks"); ls && ls->is<picojson::array>())
  {
    const picojson::array& a = ls->get<picojson::array>();
    for (auto it = a.rbegin(); it != a.rend(); ++it)
      if (it->is<picojson::object>() && Member(it->get<picojson::object>(), "machine", -1) == machine)
        return RgbOf(Find(it->get<picojson::object>(), "color"));
  }
  return 0;
}
Look LookOf(const picojson::object& r, int machine)
{
  if (const picojson::value* ls = Find(r, "looks"); ls && ls->is<picojson::array>())
  {
    const picojson::array& a = ls->get<picojson::array>();
    for (auto it = a.rbegin(); it != a.rend(); ++it)
      if (it->is<picojson::object>() && Member(it->get<picojson::object>(), "machine", -1) == machine)
        return LookOfObject(it->get<picojson::object>(), RgbOf(Find(r, "color")));
  }
  if (machine == Member(r, "machine", 0))
    return LookOfObject(r, RgbOf(Find(r, "color")));
  Look l{0, 0, std::clamp(Member(r, "setting", 100), 0, 100)};
  return l;
}
picojson::value LookValue(int machine, const Look& l)
{
  picojson::object o;
  o["machine"] = picojson::value(static_cast<double>(machine));
  if (l.stock_colour < 0)
  {
    picojson::object c;
    c["r"] = picojson::value(static_cast<double>(l.rgb >> 24)), c["g"] = picojson::value(static_cast<double>((l.rgb >> 16) & 255)),
    c["b"] = picojson::value(static_cast<double>((l.rgb >> 8) & 255));
    o["stockColor"] = picojson::value();
    o["color"] = picojson::value(c);
  }
  else
  {
    o["stockColor"] = picojson::value(static_cast<double>(l.stock_colour));
    if (l.rgb & 0xFFFFFF00u)   // (the machine's paint kept beside the stock colour chosen: KeptPaint)
    {
      picojson::object c;
      c["r"] = picojson::value(static_cast<double>(l.rgb >> 24)), c["g"] = picojson::value(static_cast<double>((l.rgb >> 16) & 255)),
      c["b"] = picojson::value(static_cast<double>((l.rgb >> 8) & 255));
      o["color"] = picojson::value(c);
    }
  }
  o["setting"] = picojson::value(static_cast<double>(l.setting));
  return picojson::value(o);
}
// RacerProfile.WithLook: the machine's look in "looks", any earlier one of it replaced
void WithLook(picojson::object& r, int machine, const Look& l)
{
  picojson::array kept;
  if (const picojson::value* ls = Find(r, "looks"); ls && ls->is<picojson::array>())
    for (const picojson::value& v : ls->get<picojson::array>())
      if (!(v.is<picojson::object>() && Member(v.get<picojson::object>(), "machine", -1) == machine))
        kept.push_back(v);
  kept.push_back(LookValue(machine, l));
  r["looks"] = picojson::value(kept);
}
bool HasLook(const picojson::object& r, int machine)
{
  if (const picojson::value* ls = Find(r, "looks"); ls && ls->is<picojson::array>())
    for (const picojson::value& v : ls->get<picojson::array>())
      if (v.is<picojson::object>() && Member(v.get<picojson::object>(), "machine", -1) == machine)
        return true;
  return false;
}
}  // namespace

extern "C" int app_settings_racer_get(app_core_build* out)
{
  APP_CORE_ENTRY;
  *out = app_core_build{};
  // no racer chosen (no settings, no racer, a racer without a machine 0-40): the default machine, stock colour 0
  out->machine = DEFAULT_MACHINE, out->setting = 100, out->stock_colour = 0;
  const picojson::value* rv = s_settings_on ? Find(s_settings, "racer") : nullptr;
  if (!rv || !rv->is<picojson::object>())
    return 1;
  const picojson::object& r = rv->get<picojson::object>();
  const int machine = Member(r, "machine", -1);
  if (machine < 0 || machine > 40)
    return 1;
  const Look look = LookOf(r, machine);
  out->machine = machine, out->setting = look.setting;
  // the TRAIL (BoostTrail {normal, boost, sparks}: one colour here, the normal's, else the boost's), held to the
  // trails' one level (sim_image.h sim_trail_locked: a hue alone; one saved darker or greyer keeps its hue, one
  // with no hue is none, the game's own)
  if (const picojson::value* tv = Find(r, "trail"); tv && tv->is<picojson::object>())
    for (const char* k : {"normal", "boost"})
      if (const picojson::value* c = Find(tv->get<picojson::object>(), k); c && c->is<picojson::object>() && !out->trail)
      {
        const picojson::object& o = c->get<picojson::object>();
        const auto part = [&](const char* n) { return static_cast<uint32_t>(std::clamp(Member(o, n, 0), 0, 255)); };
        out->trail = sim_trail_locked(part("r") << 16 | part("g") << 8 | part("b")) << 8;
      }
  out->stock_colour = look.stock_colour, out->stock_rgb = look.stock_colour < 0 ? look.rgb : 0;
  // CustomMachine.Checked: a custom the game can build, else the stock machine
  if (const picojson::value* cv = Find(r, "custom"); cv && cv->is<picojson::object>())
  {
    const picojson::object& c = cv->get<picojson::object>();
    const int body = Member(c, "body", -1), cockpit = Member(c, "cockpit", -1), booster = Member(c, "booster", -1),
              pilot = Member(c, "pilot", -1);
    uint32_t words[3] = {0, 0, 0};
    bool ok = body >= 0 && body < 25 && cockpit >= 25 && cockpit < 50 && booster >= 50 && booster < 75 && pilot >= 0 && pilot <= 40;
    if (const picojson::value* cs = Find(c, "colors"); ok && cs && cs->is<picojson::array>())
    {
      const picojson::array& a = cs->get<picojson::array>();
      ok = a.size() == 3;
      for (size_t k = 0; ok && k < 3; ++k)
      {
        const double w = a[k].is<double>() ? a[k].get<double>() : -1;
        ok = w >= 0 && w <= 4294967295.0;
        words[k] = ok ? static_cast<uint32_t>(w) : 0;
        ok = ok && (words[k] == 0 || (words[k] & 0xFF) == 1);   // (GameFacts.Files.PartPaintSlot)
      }
    }
    if (ok)
    {
      out->custom = 1, out->part[0] = body, out->part[1] = cockpit, out->part[2] = booster, out->pilot = pilot;
      std::copy(words, words + 3, out->word);
    }
  }
  return 0;
}

// The 0.6.x launcher's saved customs (app_core.h app_core_launcher_custom): read as the launcher's settings check read
// them (SettingsCheck.Customs: the builds CustomBuild.Sound passes, the first RacerProfile.MostCustoms of them)
extern "C" int app_settings_launcher_customs(app_core_launcher_custom* out, int max)
{
  APP_CORE_ENTRY;
  const picojson::value* rv = s_settings_on ? Find(s_settings, "racer") : nullptr;
  const picojson::value* cv = rv && rv->is<picojson::object>() ? Find(rv->get<picojson::object>(), "customs") : nullptr;
  if (!cv || !cv->is<picojson::array>())
    return -1;
  constexpr int most = 12;   // (RacerProfile.MostCustoms)
  int count = 0, kept = 0;
  for (const picojson::value& e : cv->get<picojson::array>())
  {
    app_core_launcher_custom l{};
    l.part[0] = l.part[1] = l.part[2] = l.pilot = -1;
    if (!e.is<picojson::object>())
      l.refused = "not a machine";
    else
    {
      const picojson::object& o = e.get<picojson::object>();
      l.part[0] = Member(o, "body", -1), l.part[1] = Member(o, "cockpit", -1), l.part[2] = Member(o, "booster", -1);
      l.pilot = Member(o, "pilot", -1);
      l.favourite = MemberFlag(o, "favourite", false) ? 1 : 0;
      // (CustomMachine.Problem's order and words)
      l.refused = l.part[0] < 0 || l.part[0] >= 25    ? "the body is not one of the 25 bodies (0-24)"
                  : l.part[1] < 25 || l.part[1] >= 50 ? "the cockpit is not one of the 25 cockpits (25-49)"
                  : l.part[2] < 50 || l.part[2] >= 75 ? "the booster is not one of the 25 boosters (50-74)"
                  : l.pilot < 0 || l.pilot > 40       ? "the pilot is not one of the 41 (0-40)"
                                                      : nullptr;
      // "colours": null or left out, each part its own; else three, each a stock colour 0-3 ("stock" left out: 0, the
      // record's default) or, with "stock" null, a "paint"
      const picojson::value* cs = Find(o, "colours");
      if (!l.refused && cs && !cs->is<picojson::null>())
      {
        if (!cs->is<picojson::array>() || cs->get<picojson::array>().size() != 3)
          l.refused = "three colours, one a part, or none";
        for (size_t k = 0; !l.refused && k < 3; ++k)
        {
          const picojson::value& c = cs->get<picojson::array>()[k];
          const picojson::value* s = c.is<picojson::object>() ? Find(c.get<picojson::object>(), "stock") : nullptr;
          const picojson::value* p = c.is<picojson::object>() ? Find(c.get<picojson::object>(), "paint") : nullptr;
          if (!c.is<picojson::object>())
            l.refused = "a part's colour is not one";
          else if (!s || (s->is<double>() && Member(c.get<picojson::object>(), "stock", -1) >= 0 &&
                          Member(c.get<picojson::object>(), "stock", -1) <= 3))
            l.stock[k] = s ? Member(c.get<picojson::object>(), "stock", 0) : 0;
          else if (s->is<picojson::null>() && p && p->is<picojson::object>())
          {
            const picojson::object& rgb = p->get<picojson::object>();
            const auto shade = [&](const char* n) { return static_cast<uint32_t>(std::clamp(Member(rgb, n, 0), 0, 255)); };
            l.stock[k] = -1, l.paint[k] = shade("r") << 24 | shade("g") << 16 | shade("b") << 8;
          }
          else
            l.refused = "a part's colour is neither a stock colour (0-3) nor a paint";
        }
      }
      if (!l.refused && ++kept > most)
        l.refused = "past the launcher's 12 (it kept the first 12)";
    }
    if (count < max)
      out[count] = l;
    count++;
  }
  return count;
}

extern "C" int app_settings_racer_put(const app_core_build* b)
{
  APP_CORE_ENTRY;
  if (!s_settings_on || s_settings_bad)
    return -1;
  picojson::value& rv = s_settings["racer"];
  if (!rv.is<picojson::object>())
  {
    // RacerProfile.Default's members, as app_settings_put writes them (the default machine), with the player's name
    picojson::object p, c;
    c["r"] = picojson::value(232.0), c["g"] = picojson::value(67.0), c["b"] = picojson::value(46.0);
    p["machine"] = picojson::value(static_cast<double>(DEFAULT_MACHINE)), p["color"] = picojson::value(c),
    p["setting"] = picojson::value(100.0), p["stockColor"] = picojson::value(0.0),
    p["name"] = picojson::value(std::string(s_set.name));
    rv = picojson::value(p);
  }
  picojson::object& r = rv.get<picojson::object>();
  const int was = std::clamp(Member(r, "machine", DEFAULT_MACHINE), 0, 40);
  const int setting = std::clamp(b->setting, 0, 100);
  if (b->custom)
  {
    // the custom in "custom"; its setting is the look of the profile's machine (QuickPlaySession RacerToSend)
    picojson::object c;
    c["body"] = picojson::value(static_cast<double>(b->part[0])), c["cockpit"] = picojson::value(static_cast<double>(b->part[1])),
    c["booster"] = picojson::value(static_cast<double>(b->part[2])), c["pilot"] = picojson::value(static_cast<double>(b->pilot));
    picojson::array words;
    for (int k = 0; k < 3; ++k)
      words.push_back(picojson::value(static_cast<double>(b->word[k])));
    c["colors"] = picojson::value(words);
    r["custom"] = picojson::value(c);
    Look l = LookOf(r, was);
    l.setting = setting;
    if (l.stock_colour >= 0)
      l.rgb = KeptPaint(r, was);
    WithLook(r, was, l);
  }
  else
  {
    const int machine = std::clamp(b->machine, 0, 40);
    // WithMachine: the machine left keeps its look (the profile's own look moved into "looks")
    if (machine != was && !HasLook(r, was))
      WithLook(r, was, LookOf(r, was));
    // (a stock colour chosen keeps the machine's own paint beside it: KeptPaint)
    Look l{b->stock_colour < 0 ? -1 : b->stock_colour & 3,
           b->stock_colour < 0 ? b->stock_rgb & 0xFFFFFF00u : KeptPaint(r, machine), setting};
    WithLook(r, machine, l);
    r["machine"] = picojson::value(static_cast<double>(machine));
    r.erase("custom");
  }
  // the TRAIL: one colour for the flame, the boost and the sparks, at the trails' one level; none: the game's own
  if (const uint32_t trail = sim_trail_locked(b->trail >> 8) << 8)
  {
    picojson::object c, t;
    c["r"] = picojson::value(static_cast<double>(trail >> 24 & 0xFF)),
    c["g"] = picojson::value(static_cast<double>(trail >> 16 & 0xFF)),
    c["b"] = picojson::value(static_cast<double>(trail >> 8 & 0xFF));
    t["normal"] = t["boost"] = t["sparks"] = picojson::value(c);
    r["trail"] = picojson::value(t);
  }
  else
    r.erase("trail");
  // with every member Options writes, as at an Options change: a start with no file yet keeps its own start's
  // picture (a file of the racer alone would read as the launcher's defaults)
  return app_settings_put(&s_set);
}

// A stock machine's look, any of the 41 (the machine choice's X and Y: app_core.h)
extern "C" int app_settings_look_get(int machine, int* stock_colour, uint32_t* paint)
{
  APP_CORE_ENTRY;
  *stock_colour = 0, *paint = 0;
  const picojson::value* rv = s_settings_on ? Find(s_settings, "racer") : nullptr;
  if (machine < 0 || machine > 40 || !rv || !rv->is<picojson::object>())
    return 1;
  const picojson::object& r = rv->get<picojson::object>();
  const Look look = LookOf(r, machine);
  *stock_colour = look.stock_colour;
  *paint = look.stock_colour < 0 ? look.rgb & 0xFFFFFF00u : KeptPaint(r, machine);
  if (look.stock_colour < 0 && !*paint)
    *stock_colour = 0;   // (an own paint with no colour said: the stock one)
  return 0;
}

extern "C" int app_settings_look_put(int machine, int stock_colour, uint32_t paint)
{
  APP_CORE_ENTRY;
  if (!s_settings_on || s_settings_bad || machine < 0 || machine > 40)
    return -1;
  picojson::value& rv = s_settings["racer"];
  if (!rv.is<picojson::object>())
  {
    // none chosen yet: the default racer first (app_settings_racer_put's), its machine as it is
    app_core_build b;
    app_settings_racer_get(&b);
    if (app_settings_racer_put(&b) != 0 || !s_settings["racer"].is<picojson::object>())
      return -1;
  }
  picojson::object& r = s_settings["racer"].get<picojson::object>();
  Look l = LookOf(r, machine);
  l.stock_colour = stock_colour < 0 && (paint & 0xFFFFFF00u) ? -1 : std::clamp(stock_colour, 0, 3);
  l.rgb = paint & 0xFFFFFF00u;
  WithLook(r, machine, l);
  return app_settings_put(&s_set);
}

// --mode-file: the player's .fzmode compiled here (port/native/fzmode, the protocol's compiler ported byte for byte)
// and written into the launch file's match as its setup.mode, the parameters at their defaults. That is the start the
// launcher writes (ModeStart.ToJson), so from here on the core takes the mode exactly as one handed in compiled.
extern "C" int app_core_mode_file(const char* path)
{
  APP_CORE_ENTRY;
  if (s_o.match.empty())
  {
    std::fprintf(stderr, "piconet-native: --mode-file needs a launch file with a match (--config)\n");
    return -1;
  }
  std::FILE* f = std::fopen(path, "rb");
  if (!f)
  {
    std::fprintf(stderr, "piconet-native: the mode file %s cannot be read\n", path);
    return -1;
  }
  std::string text;
  char buf[1 << 14];
  for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;)
    text.append(buf, n);
  std::fclose(f);
  // (the library is the one the compiler carries, std.fzmode: the launcher's too)
  fzmode_result* r = fzmode_compile(text.data(), text.size(), nullptr, nullptr);
  if (!r)
  {
    std::fprintf(stderr, "piconet-native: the mode file %s: out of memory\n", path);
    return -1;
  }
  for (size_t i = 0; i < fzmode_warning_count(r); ++i)
    std::fprintf(stderr, "piconet-native: %s: warning: %s\n", path, fzmode_warning(r, i, nullptr, nullptr));
  const char* start = fzmode_ok(r) ? fzmode_start_json(r, nullptr, -1, nullptr, -1) : nullptr;
  if (!start)
  {
    for (size_t i = 0; i < fzmode_error_count(r); ++i)
      std::fprintf(stderr, "piconet-native: %s: %s\n", path, fzmode_error(r, i, nullptr, nullptr));
    if (fzmode_ok(r))
      std::fprintf(stderr, "piconet-native: %s: its defaults cannot start it: %s\n", path, fzmode_refusal(r));
    std::fprintf(stderr, "piconet-native: the mode file %s is refused\n", path);
    fzmode_free(r);
    return -1;
  }
  picojson::value mode, match;
  const bool parsed = picojson::parse(mode, start).empty() && picojson::parse(match, s_o.match).empty();
  const std::string hash = fzmode_hash(r);
  fzmode_free(r);
  picojson::value* setup = parsed && match.is<picojson::object>() && match.contains("setup") ? &match.get("setup") : nullptr;
  if (!setup || !setup->is<picojson::object>())
  {
    std::fprintf(stderr, "piconet-native: --mode-file: the launch file's match has no setup\n");
    return -1;
  }
  // one mode a race: a match that names its own is not overruled from the command line
  if (setup->contains("mode"))
  {
    std::fprintf(stderr, "piconet-native: --mode-file: the launch file's match has a mode already (setup.mode)\n");
    return -1;
  }
  setup->get<picojson::object>()["mode"] = mode;
  s_o.match = match.serialize();
  std::fprintf(stderr, "piconet-native: the mode file %s compiled (hash %s), its defaults in the match's setup.mode\n",
               path, hash.c_str());
  return 0;
}

extern "C" void app_core_defaults(int widescreen, int true_widescreen, uint32_t high_refresh)
{
  APP_CORE_ENTRY;
  s_o = Options{};
  s_o.about = "the native program's own flags";
  s_o.widescreen = widescreen != 0;
  s_o.true_widescreen = true_widescreen != 0;
  s_o.aurora_high_refresh = high_refresh;
  // the launch file these flags stand for, the base of a race from the menu (auroraHighRefresh: 120 to 480, else left out)
  {
    picojson::object base;
    base["about"] = picojson::value(s_o.about);
    base["widescreen"] = picojson::value(s_o.widescreen);
    if (s_o.true_widescreen)
      base["trueWidescreen"] = picojson::value(true);
    if (high_refresh != 0)
      base["auroraHighRefresh"] = picojson::value(static_cast<double>(high_refresh));
    s_base_text = picojson::value(base).serialize();
  }
  s_plain = s_o;
  s_read = true;
  Summarize(s_o);
  // Aurora's switches as a launch file's would bring them (the high refresh set: aurora_switches.cpp HIGH_REFRESH_SET)
  const std::vector<aurora::Setting> set = aurora::Switches(s_o, [](const char* name) { return std::getenv(name); });
  SetSwitches(set);
  if (!set.empty())
    std::fprintf(stderr, "%s\n", aurora::Line(s_o, set).c_str());
}

// --no-mute-city-ground-fix, after app_core_defaults: the launch file's "muteCityGroundFix": false (course_fix.h), for the
// demo's start and the race from the menu alike
extern "C" void app_core_no_ground_fix(void)
{
  APP_CORE_ENTRY;
  s_o.mute_city_ground_fix = false;
  s_plain.mute_city_ground_fix = false;
  picojson::value base;
  if (picojson::parse(base, s_base_text).empty() && base.is<picojson::object>())
  {
    base.get<picojson::object>()["muteCityGroundFix"] = picojson::value(false);
    s_base_text = base.serialize();
  }
  std::fprintf(stderr, "piconet-native: muteCityGroundFix off: the Mute City ground's lights as the game draws them\n");
}

// (the program calls it: its convention, APP_PROGRAM_ABI)
static APP_PROGRAM_ABI void RaysShown(int shown)
{
  SetRays(shown != 0);
  std::fprintf(stderr, "piconet-native: the rays %s the picture: the game's drop shadow %s\n", shown ? "in" : "out of", shown ? "left out" : "drawn");
}

extern "C" void app_core_start(void)
{
  APP_CORE_ENTRY;
  if (!s_read)
    app_core_defaults(1, 1, 0);
  // the core's Init: boot::Prepare and hud_move::Prepare write into the core's window, which then becomes the
  // arena's (the arena's window is all zero before the boot, as the recomp's data window is)
  // the deep-rollback worker runs a job on a second CPU context over a memory of its own (fzgx/rollback_worker.h): natively
  // a second arena, run on a thread of its own through that thread's memory base (app_worker.cpp, README-rollback)
  app_worker_start();
  if (!s_program_sha1.valid())
    s_program_sha1 = ProgramSha1();
  Init(s_host, s_o);
  std::fprintf(stderr, "piconet-native: rollback worker: %s\n", rollback_worker::ModeSaid(s_o.debug.worker_mode, std::thread::hardware_concurrency()).c_str());
  Data().CopyFrom(ppc_mem_bias + layout::WINDOW, layout::WINDOW, WINDOW_SIZE);
  s_started = true;
  // the renderer's rays in the picture or not while running (Ray tracing turned on or off): the game's drop shadow follows them
  gfx_aurora_rays_shown = RaysShown;
  s_c.race = Active();
  // tests: APP_CORE_WINDOW=FILE, the window as Init left it (the race block, the seats' block, the image), to compare
  // with a recomp dump's (the core's debug.dump PREFIX.win: the same bytes from 0x81800000)
  if (const char* file = std::getenv("APP_CORE_WINDOW"))
    if (FILE* f = std::fopen(file, "wb"))
    {
      std::fwrite(ppc_mem_bias + layout::WINDOW, 1, WINDOW_SIZE, f);
      std::fclose(f);
    }
  // the game mode's rules at the mode point (sites_mode.py mode_point; sim_rules_mode.c calls it)
  sim_host_mode = HostMode;
  StartRunAhead();
  // high refresh readied for 240 with the setting Off (app_settings_open): the run ahead at the setting
  if (s_settings_on && s_hfr_ready && s_set.high_refresh == 0)
    runahead::SetAsked(0);
  // the classic HUD's moves at the HUD's sites (sites_hudmove.py; sim_rules_hud.c)
  sim_host_hud = HostHud;
  if (app_verbose)
    std::fprintf(stderr, "piconet-native: the core started: %s\n", s_c.race ? "a race" : "a plain start");
}

// The program's own demo race (app_core.h app_core_demo_blocks): a recorded race's header, read by the core's own reader
// (files_replay.cpp MatchOfHeader), as the start file's race.win holds it (a recomp race's data window, ~/projects/
// mode-notes/land/inputs/race.win, sha256 12dab611): course 16, one lap, its seeds, 30 seats on its machines, seat 0's
// setting 100 and the others' 50, the CPUs' level 3, and the header's words of before 0.4.0 (no "rubberBand",
// "simGenerator" or "wreckSlide": the band on, the executable's generator, no wreck slide). The demo then puts its own
// words over it (sim_demo_race_block: no laps, a free run, Restore, the game's flow).
static const char kDemoRace[] = R"({"match": {"matchId": "demo", "setup": {"course": 16, "laps": 1,
  "shuffleSeed": 3313605884, "cpuSeed": 111686546, "rules": {},
  "seats": [{"seat": 0, "machine": 2, "setting": 100}, {"seat": 1, "machine": 2}, {"seat": 2, "machine": 4},
    {"seat": 3, "machine": 5}, {"seat": 4, "machine": 16}, {"seat": 5, "machine": 11}, {"seat": 6, "machine": 14},
    {"seat": 7, "machine": 8}, {"seat": 8, "machine": 19}, {"seat": 9, "machine": 22}, {"seat": 10, "machine": 27},
    {"seat": 11, "machine": 29}, {"seat": 12, "machine": 13}, {"seat": 13, "machine": 26}, {"seat": 14, "machine": 17},
    {"seat": 15, "machine": 9}, {"seat": 16, "machine": 23}, {"seat": 17, "machine": 29}, {"seat": 18, "machine": 17},
    {"seat": 19, "machine": 4}, {"seat": 20, "machine": 5}, {"seat": 21, "machine": 14}, {"seat": 22, "machine": 13},
    {"seat": 23, "machine": 3}, {"seat": 24, "machine": 19}, {"seat": 25, "machine": 13}, {"seat": 26, "machine": 29},
    {"seat": 27, "machine": 4}, {"seat": 28, "machine": 22}, {"seat": 29, "machine": 9}]}},
  "seat": 0, "mask": 1})";

extern "C" int app_core_demo_blocks(void)
{
  APP_CORE_ENTRY;
  picojson::value v;
  if (!picojson::parse(v, kDemoRace).empty() || !v.is<picojson::object>())
    return -1;
  // (its set-up names "rules", so no version makes it one of before the rules: 0.4.0's set-up's is said)
  const std::optional<boot::Match> m =
      boot::MatchOfHeader(v.get<picojson::object>(), "the program's demo race", replay::VERSION_GRID);
  if (!m || m->race.size() != boot::RACE_SIZE || m->seat_block.size() != table::SEAT_BLOCK_SIZE)
    return -1;
  std::memcpy(ppc_mem_bias + boot::RACE, m->race.data(), m->race.size());
  std::memcpy(ppc_mem_bias + table::SEAT_BLOCK, m->seat_block.data(), m->seat_block.size());
  return 0;
}

extern "C" void app_core_own_image(uint8_t* out, uint32_t size)
{
  APP_CORE_ENTRY;
  const std::vector<u8> b = OwnImageBytes();
  std::memcpy(out, b.data(), std::min<std::size_t>(size, b.size()));
}

extern "C" const app_core_options* app_core_options_get(void)
{
  APP_CORE_ENTRY;
  return s_read ? &s_c : nullptr;
}

// fzgx::RumbleAllowed (rumble.cpp): the launch file's "rumble", and the player drives a seat of their own; the input
// module holds the motors still while it says no (port/moderngekko rumble.cpp's HoldRumble)
extern "C" int app_core_rumble_allowed(void)
{
  APP_CORE_ENTRY;
  return s_read && RumbleAllowed() ? 1 : 0;
}

// The player's button settings as their save holds them (boot.cpp WriteControllerOptions writes the same block into
// every race): port `port`'s three sets (0x54 bytes, the game's InputConfig x 3, big-endian) into out. 0 when the save
// has none (the game's own defaults then: the caller's). Read again at most every two seconds (Options' CONTROLLERS
// page asks each frame; the game's own Options may have saved new ones).
extern "C" int app_core_saved_bindings(int port, uint8_t out[0x54])
{
  APP_CORE_ENTRY;
  static std::optional<boot::ControllerOptions> kept;
  static std::chrono::steady_clock::time_point at;
  static bool read = false;
  const auto now = std::chrono::steady_clock::now();
  if (!read || now - at > std::chrono::seconds(2))
  {
    std::string folder = progress_folder() && progress_folder()[0] ? progress_folder() : app_input_card_folder();
    kept = folder.empty() ? std::nullopt : boot::ReadSavedOptions(folder).options;
    at = now, read = true;
  }
  if (!kept || port < 0 || port > 3)
    return 0;
  std::memcpy(out, kept->bindings.data() + port * 0x54, 0x54);
  return 1;
}

// a live course fade's outgoing race at the end of each of its fields, its memory the one read (app_races.c): its machines and
// camera as it drew the layer frame `number` (runahead.h TakeLayer); and all of them forgotten at the fade's end
extern "C" void app_core_layer_take(uint32_t number)
{
  APP_CORE_ENTRY;
  if (s_started)
    runahead::TakeLayer(number);
}
extern "C" void app_core_layer_forget(void)
{
  APP_CORE_ENTRY;
  runahead::ForgetLayer();
}

// a course switch's cut (app_races.c): the resumed frame's drawing gets held pictures (runahead.h HoldNext)
extern "C" void app_core_cut(void)
{
  APP_CORE_ENTRY;
  gfx_motion_cut();  // (the motion blur: the resumed race's first picture has no motion)
  if (s_started)
    runahead::HoldNext();
}

extern "C" void app_core_tick(void)
{
  APP_CORE_ENTRY;
  if (!s_started)
    return;
  // the image's mode_machine host_tick (sites.py): in a race, or a plain start with PLAIN_DRAW (high refresh); then, as
  // the recomp's adapter does at the same host call (moderngekko window.cpp HOST_TICK), the run ahead's tick
  const bool race = Active();
  if (!race && !PlainDrawAsked())
    return;
  InWindow([race] {
    if (race)
      FrameTick();
    if (app_race_background)   // (a race prepared beside the shown game: its frame tick alone, no picture is its yet)
      return;
    // (the tick takes the game's own camera, not the menu's shown in its record: menu.h menu_game_camera_own)
    menu_game_camera_own(1);
    const bool ahead = runahead::Begin();
    menu_game_camera_own(0);
    if (ahead)
      NoStepAhead();
  });
}

// The race's frame tick in the frame the core is entered for it (app_direct.c next_race), before its set-up: a fresh
// boot's race has had boot::OnFrame in every frame before its title request (the race's stat pack over the car data,
// the seats' rows, the start view, the controller options), and its set-up and the racers' creation read them in the
// same frame (fn_1_83070 copies each racer's block from the car data then: fn_1_82EDC). This frame's own tick ran
// before the core was entered (the demo's); the run ahead's tick is not run again.
extern "C" void app_core_race_entered(void)
{
  APP_CORE_ENTRY;
  if (s_started && Active())
    InWindow([] { FrameTick(); });
}

// A playback from the launch file ("replay"): the core's session plays it (net::Run at the frame routine's network
// hook: StartPlayback, TakeTheGo, LockstepFrame's official rows into the input ring), as in the recomp
extern "C" int app_core_playback(void)
{
  APP_CORE_ENTRY;
  return s_started && Active() && !s_o.play_file.empty();
}

// moderngekko adapter.cpp's start check: `race && !fzgx::Active()` ends the start with the file it names
extern "C" const char* app_core_race_refused(void)
{
  APP_CORE_ENTRY;
  if (!s_started || (s_o.match.empty() && s_o.play_file.empty()) || Active())
    return nullptr;
  return s_o.match.empty() ? s_o.play_file.c_str() : s_o.launch_file.c_str();
}

// The core's session runs the race: a playback, a practice (the launch file's match with "practice": one seat, the
// pad's rows, the rewind: practice_session.cpp), or a race over the relay (the match's relay: session.cpp Start, as
// the recomp's at the same hook; NETRACE.md)
extern "C" int app_core_session(void)
{
  APP_CORE_ENTRY;
  return app_core_playback() || (s_started && Active() && (s_o.practice || boot::GetRelay().has_value()));
}

// (render1-vk41) APP_FRAME_TIMES's game split (app_main.c split_take): the undo log's guard's first writes caught so far (a
// fault each, page_guard.h; an atomic read)
extern "C" uint64_t app_core_guard_faults(void)
{
  return fzgx::net::guard::Faults(0);
}

// (render1-vk127) a race of the lobby behind the demo, unseen, before its frame's hook: 1 when the relay's official
// frame for its step is here (the hook will not wait for it), 0 not yet (app_step.c gives the thread back and asks again)
extern "C" int app_core_relay_frame_here(void)
{
  APP_CORE_ENTRY;
  int here = 1;
  if (s_started && Active() && (!app_race_background || app_core_race_mine()))
    InWindow([&] { here = RelayFrameHere() ? 1 : 0; });
  return here;
}

// The rivals' smoothing (app_core.h; fzgx/core.h SetRivalsLog): the shown race's core race only, as the hook
extern "C" void app_core_rivals_set(const char* log)
{
  SetRivalsLog(log ? log : "");
}
extern "C" void app_core_rivals_draw(void)
{
  APP_CORE_ENTRY;
  if (s_started && Active() && (!app_race_background || app_core_race_mine()))
    InWindow([] { RivalsDraw(); });
}
extern "C" void app_core_rivals_restore(void)
{
  APP_CORE_ENTRY;
  if (s_started && Active() && (!app_race_background || app_core_race_mine()))
    InWindow([] { RivalsRestore(); });
}

extern "C" void app_core_net(void)
{
  APP_CORE_ENTRY;
  // (a background race reaches the core only when the core's race is its own, a race prepared beside the shown game:
  // Active() is false for every other instance, fzgx/core.h Beside)
  if (s_started && Active() && (!app_race_background || app_core_race_mine()))
    InWindow([] {
      NetSync();
      app_worker_after_hook();  // (a rollback job begun at this hook: app_worker.cpp, the recomp's RunRollbackWorker)
    });
}

// The menu's demo driven, rewound as a practice (fzgx/core.h DriveRewind*; menu/README.md "Rewinding the drive"): the
// demo is no race of the core's, so its window is the shown arena's own, in memory (the core's Data() is a race's
// beside the demo, left as it is); the core's writes into main memory told in runs, as InWindow's
namespace
{
template <typename F>
void InShownWindow(F&& call)
{
  const ReadsHere no_yield;
  const bool was = s_host.Gather();
  call(ppc_mem_bias + layout::WINDOW);
  s_host.Ungather(was);
}
}  // namespace
extern "C" int app_core_drive_on(void)
{
  APP_CORE_ENTRY;
  return DriveRewindOn() ? 1 : 0;
}
extern "C" void app_core_drive_start(void)
{
  APP_CORE_ENTRY;
  InShownWindow([](u8* window) { DriveRewindStart(window); });
}
extern "C" void app_core_drive_hook(int extra, const uint8_t* row, int c_stick_x, int c_stick_y)
{
  APP_CORE_ENTRY;
  InShownWindow([&](u8* window) { DriveRewindHook(extra != 0, row, c_stick_x, c_stick_y, window); });
}
extern "C" int app_core_drive_give_back(void)
{
  APP_CORE_ENTRY;
  return DriveRewindGiveBack() ? 1 : 0;
}
extern "C" void app_core_drive_stop(void)
{
  APP_CORE_ENTRY;
  DriveRewindStop();
}
// The drive's own controller options (fzgx/core.h DriveControllerOptions): the player's saved ones into the shown race
extern "C" void app_core_drive_controls(int read)
{
  APP_CORE_ENTRY;
  InShownWindow([&](u8* window) { DriveControllerOptions(window, read != 0); });
}
// The controller options port 0's record is made by, as the running race's game holds them (the driver's state
// `race.controls`, app_driver.c; the drive's line on a change, app_step.c): its button settings (OPTION_BINDINGS, 0x54
// bytes), stick calibration (OPTION_STICK_GATE, 16) and dead zones (OPTION_DEAD_ZONES, 2), in that order. 0 while
// main.rel is not at the head of the module list (boot.cpp MainRel). Read only.
extern "C" int app_core_pad_options(uint8_t out[APP_CORE_PAD_OPTIONS])
{
  APP_CORE_ENTRY;
  ModData shown(ppc_mem_bias + layout::WINDOW);
  Guest g(s_host, shown);
  const u32 module = boot::MainRel(g);
  if (module == 0)
    return 0;
  constexpr u32 BINDINGS = 0x54, GATE = 16, DEAD = 2;
  static_assert(BINDINGS + GATE + DEAD == APP_CORE_PAD_OPTIONS);
  const u8* b = g.Ram(module + game::OPTION_BINDINGS, BINDINGS);
  const u8* s = g.Ram(module + game::OPTION_STICK_GATE, GATE);
  const u8* d = g.Ram(module + game::OPTION_DEAD_ZONES, DEAD);
  if (!b || !s || !d)
    return 0;
  std::memcpy(out, b, BINDINGS);
  std::memcpy(out + BINDINGS, s, GATE);
  std::memcpy(out + BINDINGS + GATE, d, DEAD);
  return 1;
}
extern "C" int app_core_drive_view(uint32_t* first, uint32_t* front, uint32_t* shown, int* mode, uint32_t* figure,
                                   uint32_t* save)
{
  APP_CORE_ENTRY;
  return DriveRewindView(first, front, shown, mode, figure, save) ? 1 : 0;
}

extern "C" int app_core_frame_stands(void)
{
  APP_CORE_ENTRY;
  return s_started && Active() && net::FrameStands() ? 1 : 0;
}

extern "C" void app_core_race_handed_back(void)
{
  APP_CORE_ENTRY;
  if (s_started && MenuRace())
    net::RaceHandedBack();
}

extern "C" void app_core_race_left(void)
{
  APP_CORE_ENTRY;
  if (s_started && MenuRace())
    net::PlayerLeft();
}

extern "C" int app_core_stop_asked(void)
{
  APP_CORE_ENTRY;
  return s_stop_asked;
}

extern "C" void app_core_field(void)
{
  APP_CORE_ENTRY;
  if (!s_started)
    return;
  // the launcher's status board every field, a race's too (the adapter's NativeField: a plain start's heartbeat, the
  // phase, the mailbox; nothing without the launch file's "board")
  board::Field();
  if (!Active())
    InWindow([] { PlainField(); });
}

// A plain game's stat pack (core.h LayPlainPack; app_direct.c app_demo_pack): the main page's Stats on the demo race,
// which is no match's. Over the running instance's memory, as the fields above:
// a plain game's call, also beside the core's own race (the shown demo while a race of the menu's loads behind it has
// the word from run(); a background race that is not the core's takes it for this call, as app_core_screen_field).
// 0 laid, -1 not (the log says why).
extern "C" int app_core_race_mine(void);
extern "C" int app_core_plain_pack(const char* stats_json)
{
  APP_CORE_ENTRY;
  if (!s_started)
    return -1;
  const std::string stats = stats_json ? stats_json : "";
  std::string why;
  bool ok = false;
  if (!Active())
    InWindow([&] { ok = LayPlainPack(stats, &why); });
  else if (app_race_background && !app_core_race_mine())
  {
    fzgx::Beside(true);
    InWindow([&] { ok = LayPlainPack(stats, &why); });
    fzgx::Beside(false);
  }
  else
    why = "the core's race is this game's";
  if (!ok)
    std::fprintf(stderr, "piconet-native: a plain game's stat pack is not laid: %s\n", why.c_str());
  return ok ? 0 : -1;
}

// Whether this game says the rolling start on the racing lines in its hello (net_lobby.cpp): 1, but under the test
// switch FZGX_TEST_NO_ROLLING_LINES=1 (the host's RollingLines). Reads no game memory: any thread.
extern "C" int app_core_rolling_lines(void)
{
  return HasRollingLines() ? 1 : 0;
}

// A stat pack the server sends (a match start's setup.stats, the served pack), judged by the race's own reader
// (files_stats.cpp PackOfStatsText: the launcher's StatPack.FromWire, the same ranges from protocol/stats.toml) before
// any game is asked to race it: 0 taken, 1 not (`why` its reason, cut to `n`). Reads no game memory: any thread.
extern "C" int app_core_pack_refusal(const char* stats_json, char* why, size_t n)
{
  APP_CORE_ENTRY;
  std::string reason;
  if (fzgx::boot::PackOfStatsText(stats_json ? stats_json : "", &reason))
    return 0;
  if (why && n)
    std::snprintf(why, n, "%s", reason.c_str());
  return 1;
}

// Every field of every background race, the one place a race not shown gets the picture's settings before its set-up
// reads them (its cameras' aspect: fn_1_A6FE8 at their set-up). With no race in the core it is a plain game's
// (ScreenField). With a race in the core that is not this one (the demo's next race loading behind a race of the menu's
// fade, app_races.h "The way back") it is a plain game beside that race (core.h Beside),
// for this one call: before 2026-11-17 the call did nothing there (the core was Active), so the demo that followed a
// race came back with Normal's cameras under the Wide Screen picture, "the 4:3 bug". The core's own race, set up in the
// background, has the words from its frame tick (app_core_tick, boot.cpp OnFrame).
extern "C" int app_core_race_mine(void);
extern "C" void app_core_screen_field(void)
{
  APP_CORE_ENTRY;
  if (!s_started)
    return;
  if (!Active())
  {
    InWindow([] { ScreenField(); });
    return;
  }
  if (app_race_background && !app_core_race_mine())
  {
    fzgx::Beside(true);
    InWindow([] { ScreenField(); });
    fzgx::Beside(false);   // (Active() was true: the running side was not beside)
  }
}

// sites_hfr.py's site (fn_1_37AA8 before fn_1_3CC4, app-sites.tsv): the plan (r4: not 0 when nothing may be drawn between),
// then the pass's end, the image's two host calls (HfrCall's operations 0 and 5: hfr.h)
extern "C" void app_core_hfr_site(uint32_t none)
{
  APP_CORE_ENTRY;
  if (app_race_background || !s_started || (!Active() && !PlainDrawAsked()))
    return;
  InWindow([none] {
    HfrCall(hfr::PLAN, none);
    HfrCall(hfr::DONE, 0);
  });
}

// frame_entry.py `extra_end` (app_step.c extra_steps_run): control +12 back to 0, then the core's call, as the recomp's
// store into the window makes it (core.cpp WindowWritten). Without it the race-over cut in a scrubber's front step left
// the front's memory in: the next frame's race-over test read it, the session settled the race on it and the two
// moments were crossed from there (front steps one step shifted, steps run again from a key never the same twice;
// the core now says so at the frame's first hook: scrub.cpp ScrubFrameBegins)
extern "C" void app_core_extra_end(void)
{
  APP_CORE_ENTRY;
  if (app_race_background || !s_started)
    return;
  InWindow([] {
    Data().Write(layout::CONTROL + 12, 0, 4);
    WindowWritten(layout::CONTROL + 12, 0);
  });
}

namespace
{
// the image's store into DRAW_ASK (sites_present.py): the word written, then the core's call (core.cpp WindowWritten)
void Ask(u32 value)
{
  InWindow([value] {
    Data().Write(layout::DRAW_ASK, value, 4);
    WindowWritten(layout::DRAW_ASK, value);
  });
}
}  // namespace

// sites_present.py present_draw (fn_1_37AA8 at its draw half's first call): in a race or a replay (the mode word) DRAW_ASK = 1,
// and 1 when the host answers DRAW_SKIP (this frame draws nothing: the caller calls fn_1_727C and leaves); a plain start with
// PLAIN_DRAW: DRAW_ASK = 1, never a skip; else nothing
// (the program's C units: called with their convention, APP_PROGRAM_ABI; without it Windows' call passed `begin` in
// rcx where the definition reads rdi, and the callee's use of rsi/rdi clobbered what this unit keeps there)
extern "C" APP_PROGRAM_ABI int app_replays_start_unseen(void);   // app_replays.c: a replay's start under the menu's cover
extern "C" APP_PROGRAM_ABI int app_races_bg_unseen(void);        // app_races.c: a race of the menu's on its way to its GO behind the demo
extern "C" APP_PROGRAM_ABI void app_races_view_draw(int begin);  // app_races.c: a view's drawing timed
extern "C" APP_PROGRAM_ABI void app_frame_times_draw_begin(void), app_frame_times_draw_end(void);   // app_main.c (APP_FRAME_TIMES)
// Piconet TV between races (decksrc-1, the owner 12-03: "If you restart the stream, don't start a demo race in the
// background"): while no race of the lobby is shown (app_core_online_shown's rule: the TV's phases Starting, Waiting,
// Intermission, Offline, where the stream shows the overlay's full-screen pages over the window), the menu's race runs on
// as ever (its sound lists, its course switches, the world changes and the handovers are its frames' as before) but
// nothing of it is drawn: the draw half is left as a DRAW_SKIP frame leaves it (fn_1_727C, the machines' sounds, and
// out), and the frame's later draws (present_ord, the screen effects, the sprites, the depth read-back) with it, but the
// frame's copy to the display is made (present_copy: the copy with clear of an empty picture, black), so every frame is
// shown, paced and heard and the window presents at the usual pace for OBS's capture. The motion blur's post is left
// out with them (gfx_frame_blank); the first frame of a watched race draws whole, its post a cut. s_tv_blank: this frame
// draws nothing (set at its draw half's start, cleared at its end, present_depth: the next frame's copy is made).
extern "C" int gfx_frame_blank;   // gfx_frame.c
static int s_tv_blank, s_tv_blank_said = -1;
namespace { bool TvBetweenRaces(); }   // (below, after s_beside)
extern "C" int app_present_draw(void)
{
  APP_CORE_ENTRY;
  if (!s_started)
    return 0;
  // (a race of the menu's on its way to its GO in the background, app_races.h: nobody sees its frames, so none is drawn,
  // as under the cover below; it draws again from its GO, its first whole frame the cut's warm-up)
  if (app_race_background)
  {
    const int unseen = app_races_bg_unseen();
    if (!unseen)
      app_races_view_draw(1);   // (a view's drawing timed: app_races.h app_view_stats)
    return unseen;
  }
  if (app_tv_on())
  {
    s_tv_blank = TvBetweenRaces() ? 1 : 0;
    gfx_frame_blank = s_tv_blank;
    if (s_tv_blank != s_tv_blank_said)
    {
      s_tv_blank_said = s_tv_blank;
      if (!s_tv_blank)
        gfx_motion_cut();   // (the watched race's first post: no motion from before it)
      std::fprintf(stderr, "piconet-native: Piconet TV: %s\n", s_tv_blank
                   ? "no race watched: the menu's race runs undrawn (each frame a black picture, presented at the usual pace)"
                   : "a race watched: drawn");
    }
    if (s_tv_blank)
      return 1;
  }
  app_frame_times_draw_begin();
  // A replay's start under the menu's cover (menu.c "A replay's start"): from the frame after the cover was first laid
  // to the race's first step, through the demo's hand-back, the replay's load, intro, gate and countdown, nobody sees a
  // frame, so none is drawn (draw only what is seen; as a late frame's skip, which assumes the drawing feeds no step:
  // not a rule, port/facts/rollback-state.tsv lists measured crossings, handbook/sim.md "Known open") and
  // none is copied: the cover stays on the screen, and those frames are neither paced nor heard (app_frame_unshown).
  // (Course 41's drawing places scenery the step reads, present.cpp: drawn there, app_replays_start_unseen)
  if (app_replays_start_unseen())
    return 1;
  if (Word(layout::MODE) == 0)
  {
    if (PlainDrawAsked())
      Ask(1);
    return 0;
  }
  Ask(1);
  return Word(layout::DRAW_SKIP) != 0;
}

// the tail's sites and the copy (present_ord .. present_text, present_copy): 1 when this race frame draws nothing
extern "C" int app_present_skip(void)
{
  APP_CORE_ENTRY;
  if (app_race_background)
    return s_started && app_races_bg_unseen();
  if (s_tv_blank)
    return 1;   // (Piconet TV between races: its draws after the draw half; never its copy, s_tv_blank is 0 there)
  if (s_started && app_replays_start_unseen())
    return 1;
  return !app_race_background && s_started && Word(layout::MODE) != 0 && Word(layout::DRAW_SKIP) != 0;
}

// present_overlay (_prolog 0x490, the game's course map): 1 in a race or a replay, where it is never drawn (MAP_PASS)
extern "C" int app_present_overlay_off(void)
{
  APP_CORE_ENTRY;
  return !app_race_background && s_started && Word(layout::MODE) != 0;
}

// present_depth (_prolog 0x554, after the depth read-back or in its place): DRAW_ASK = 2 in a race, or in a plain start with
// PLAIN_DRAW
extern "C" void app_present_depth(void)
{
  APP_CORE_ENTRY;
  if (app_race_background)
    app_races_view_draw(0);
  if (s_tv_blank && !app_race_background)
  {
    s_tv_blank = 0, gfx_frame_blank = 0;   // (the next frame's copy made: Piconet TV between races, app_present_draw)
    return;
  }
  if (app_replays_start_unseen() || app_race_background)
    return;   // (an unseen frame of a replay's start: no drawing began, none to time; a background race's: no ask)
  app_frame_times_draw_end();
  if (!app_race_background && s_started && (Word(layout::MODE) != 0 || PlainDrawAsked()))
    Ask(2);
}

// the run ahead's lines, at the program's end (the recomp's StopRunAhead)
extern "C" void app_core_report(void)
{
  APP_CORE_ENTRY;
  if (const uint64_t n = s_core_runner_entries.load(std::memory_order_relaxed); n != 0 || s_core_other_waits.load() != 0)
    std::fprintf(stderr, "piconet-native: the core's lock: runners entered it %llu times and waited %.1f ms for it; the other threads "
                         "waited %llu times, %.1f ms in all (the longest %.2f ms)\n", static_cast<unsigned long long>(n),
                 s_core_runner_waits_us.load() / 1e3, static_cast<unsigned long long>(s_core_other_waits.load()),
                 s_core_other_waits_us.load() / 1e3, s_core_other_wait_most_us.load() / 1e3);
  if (!s_started)
    return;
  const std::string line = runahead::Report();
  if (!line.empty())
    std::fprintf(stderr, "%s\n", line.c_str());
  minimap_host::Summary();
  runahead::Stop();
}

// hfr_blend.h for the program's C (app_core.h): the core's blends of a pose and a view, and the turn between two
extern "C" void app_hfr_blend_pose(const float a[12], const float b[12], double t, float out[12])
{
  APP_CORE_ENTRY;
  hfr::Mtx x, y;
  std::memcpy(x.m, a, sizeof x.m);
  std::memcpy(y.m, b, sizeof y.m);
  const hfr::Mtx r = hfr::BlendPose(x, y, t);
  std::memcpy(out, r.m, sizeof r.m);
}

extern "C" void app_hfr_blend_view(const float a[12], const float b[12], double t, float out[12])
{
  APP_CORE_ENTRY;
  hfr::Mtx x, y;
  std::memcpy(x.m, a, sizeof x.m);
  std::memcpy(y.m, b, sizeof y.m);
  const hfr::Mtx r = hfr::BlendView(x, y, t);
  std::memcpy(out, r.m, sizeof r.m);
}

extern "C" double app_hfr_arc(const float a[12], const float b[12])
{
  APP_CORE_ENTRY;
  hfr::Mtx x, y;
  std::memcpy(x.m, a, sizeof x.m);
  std::memcpy(y.m, b, sizeof y.m);
  return hfr::Arc(x, y);
}

// The runner's log files (--fzgx-log: runner.log and its 19 kept; the pipeline build's pipelines.log and its one):
// fzgx::loglines::LogFileToWrite, the one place they are moved (files_logs.cpp). Paths in the system's code page, as
// the runner reads its options.
extern "C" int app_core_log_file(const char* asked, int kept, char* out, size_t size)
{
  APP_CORE_ENTRY;
  const std::string file = fzgx::loglines::LogFileToWrite(std::filesystem::path(asked), kept).string();
  if (file.size() + 1 > size)
    return -1;
  std::memcpy(out, file.c_str(), file.size() + 1);
  return 0;
}

// The core's exit code (fzgx::ExitCode: EXIT_RACE_OVER, EXIT_LEFT_RACING), 0 when it has none
extern "C" int app_core_exit_code(void) { return fzgx::ExitCode(); }

// The core's end (fzgx::Shutdown, the recomp's at the emulator's stop): the session's last lines, the replay closed, the
// tests' trace written out
extern "C" void app_core_shutdown(void)
{
  APP_CORE_ENTRY;
  if (s_started)
  {
    app_worker_stop();   // (the rollback worker's jobs stopped and its threads joined first: app_worker.cpp)
    app_partial_stop();
    fzgx::Shutdown();
  }
  AsideDone();   // (the replay made compact, before the process ends)
  s_started = false;
  fzgx::ProcessEnd();   // (the undo logs' packer calls into no host from here on: the menu's drive's too)
#ifdef APP_ZSTD
  std::fprintf(stderr, "piconet-native: zstd: %u packing and %u unpacking contexts made in the program's life\n",
               s_packers.made.load(), s_unpackers.made.load());
#endif
}

// ---- a race from the menu, in this process (M0.md): the core entered again as a process start enters it ----
namespace
{
// tests: the window as Init left it, at a race's start from the menu (APP_CORE_WINDOW_RACE=PREFIX: PREFIX-N.win, N
// the race's number from 1), the same bytes APP_CORE_WINDOW gives at a start from a launch file
void DumpWindow(const char* file)
{
  if (std::FILE* f = std::fopen(file, "wb"))
  {
    std::fwrite(ppc_mem_bias + layout::WINDOW, 1, WINDOW_SIZE, f);
    std::fclose(f);
  }
}
// APP_CORE_WINDOW_RACE's dump at a race's start from the menu, either kind (OnlineBegin, app_core_race_begin): one read
void DumpWindowRace()
{
  if (const char* prefix = std::getenv("APP_CORE_WINDOW_RACE"))
    DumpWindow((std::string(prefix) + "-" + std::to_string(s_menu_races) + ".win").c_str());
}
// APP_ONLINE_NO_RECORD=1 (tests): the race is not recorded, either kind (OnlineBegin, app_core_race_begin): one read
bool NoRecordAsked() { return std::getenv("APP_ONLINE_NO_RECORD") != nullptr; }

// A race prepared beside the shown game (app_races.h, a race of the menu's set up and loaded in the background; fzgx/core.h
// Beside). The core is entered for the race in the race's own arena, at its title request, as a race of this process
// always was, and from then on the core's race is that instance's: s_owner, its id (app_races.h app_inst_now). Every
// switch of the running instance tells the core whose calls come next (app_core_inst_runs, from app_races.c run()):
// the owner's are the race's (its frame tick, its session's hook, over its own memory); any other instance's are a
// plain game's (the shown demo keeps its screen words and high refresh's pictures between; nothing of the race answers
// it). At the cut the owner becomes the shown race and nothing changes hands.
// Only until the cut: once the race is the shown one, the other instances (a fade's outgoing race) are kept out of the
// core as before, by app_race_background.
uint16_t s_owner = 0;    // the instance the core's race is prepared in, until it is shown (0: no race beside the shown game)
bool s_beside = false;   // the running instance is not that one: its calls are a plain game's
// Piconet TV between races (app_present_draw): no race of the lobby shown, app_core_online_shown's rule but its catch-up
bool TvBetweenRaces()
{
  return app_tv_on() && !(s_started && Active() && app_kind_lobby(s_kind) && !s_watch_view && MenuRace() && !s_beside);
}
void Side(uint16_t running)
{
  s_beside = MenuRace() && s_owner != 0 && running != s_owner;
  fzgx::Beside(s_beside);
  s_side_by = &t_core_depth;
}
// a race's begin (app_core_race_begin, _online_begin, _replay_begin): prepared beside the shown game when the running
// instance is a background race
void Owner()
{
  s_owner = app_race_background ? static_cast<uint16_t>(app_inst_now() >> 16) : 0;
  Side(s_owner);
}

// the core entered again: its end (the session closed), its start with `o`, the window as its Init left it
// (`window` false: the running arena's window is left as the game has it, a race prepared beside it thrown away)
void EnterCore(const Options& o, bool window = true)
{
  const ReadsHere no_yield;
  fzgx::Beside(false);   // (the core's own end and start are never a plain side's)
  // (render1-vk135) no join here: a lobby's race over (OnlineOver) closes its session just before this entry, its replay
  // made compact on the aside thread; joined here, the way back's cut frame waited for the whole xz (the owner's 57-minute
  // log, try 9: 88-137 ms at the cut, growing with the recording, 1.1 MB as recorded: 131 ms; 7 of its 12 worst seconds).
  // The job reads only its file: the next Aside joins it (long done, a race later), and the process's end and an unraced
  // recording's removal join it where they need it
  if (s_started)
  {
    app_worker_stop();   // (the rollback worker's jobs stopped and its threads joined first: app_worker.cpp)
    app_partial_stop();
    Shutdown();
  }   // (the core's own start and end are never a plain side's)
  Init(s_host, o);
  if (window)
    Data().CopyFrom(ppc_mem_bias + layout::WINDOW, layout::WINDOW, WINDOW_SIZE);
  s_started = true;
  s_stop_asked = 0;
  s_race_stop_said = false;
  s_c.race = Active();
}
}  // namespace

extern "C" void app_core_inst_runs(uint16_t id)
{
  APP_CORE_ENTRY;
  t_core_running = id;
  Side(id);
}
// the core's race is the running instance's (1), another's (0: a race prepared beside this one, or none)
extern "C" int app_core_race_mine(void)
{
  APP_CORE_ENTRY;
  return s_started && MenuRace() && (s_owner != 0 ? !s_beside : !app_race_background) ? 1 : 0;
}
// the cut: the race prepared beside the shown game is the shown race from here on
extern "C" void app_core_race_shown(void)
{
  APP_CORE_ENTRY;
  s_owner = 0;
  Side(0);
  // (which of the races entered is raced: one prepared before its START may have been let go before it)
  std::fprintf(stderr, "piconet-native: race %u from the menu is the shown race\n", s_menu_races);
}
// A race prepared beside the shown game is thrown away (the menu took its ask back: app_direct.c "A race prepared
// before START"). The race's own call, in its own arena, as every race's end is (the core's Shutdown reads the race's
// memory through the running arena): the core back to the start's own settings, no window written (the arena is
// freed next; the shown game's is left as it is). Nothing of the race stays: a recording of the steps it ran behind
// the demo is removed, its map and emblem table are cleared.
namespace
{
std::string s_online_replay_match;   // the last race of the lobby raced here, by its match id, and its replay's file
std::string s_online_replay;         // (a rejoin of it records to the same file: app_core_online_begin)
board::Mapping s_board;              // its status board, as the launcher maps it
void OnlineOver();
}  // namespace

extern "C" void app_core_race_drop(void)
{
  APP_CORE_ENTRY;
  if (!MenuRace())
    return;
  // (a race of the menu's prepared before its START takes its go behind the demo, so "Record practice" has its first
  // steps recorded: never raced, that recording goes with it; a replay's or the lobby's race is not this)
  const app_race_kind was = std::exchange(s_kind, APP_KIND_NONE);
  const bool view = s_watch_view;
  WatchView(false);
  s_watch_start.clear();
  const std::string unraced = !app_kind_online(was) && !app_kind_replay(was) ? s_o.replay_file : std::string();
  minimap_host::Clear();   // (its course map and its emblem table: the demo has none)
  emblem_race_clear();
  if (app_kind_lobby(was))
    OneJoinEnded(view ? "ended as a view" : "let go behind the demo");
  if (app_kind_lobby(was) && !view)
    OnlineOver();   // (a race of the lobby let go behind the demo: its session's end, the lobby told: app_direct.c)
  // (a watched race drawn as a view: nothing told, its session ended by the entry below)
  s_owner = 0;
  s_o = s_plain;
  EnterCore(s_o, false);
  Side(0);
  if (!unraced.empty())
  {
    AsideDone();   // (the session's end made it compact off the game's thread: a few steps)
    std::error_code gone;
    if (std::filesystem::remove(unraced, gone))
      std::fprintf(stderr, "piconet-native: race %u from the menu was never raced: its recording %s removed\n", s_menu_races,
                   unraced.c_str());
    std::filesystem::remove(unraced + ".compact", gone);
  }
  std::fprintf(stderr, "piconet-native: race %u from the menu was dropped before it was shown: the core entered again with the start's own settings\n",
               s_menu_races);
}

namespace
{
std::string ReplayFileName(const std::string& match_id);
}

// ---- THE ONE LAUNCH (render1-vk142, one-way-inventory.md 1; agent_docs/render1/race-shown.md) ----
// Every race of ours enters the core here, whatever its kind: the start's own launch text (its keys stand in every race's
// text), "about" and "bundle", the kind's play object ("match" for a race, raced or watched; "replay" for a playback) with
// what every race gets written once: the player's Other sounds (render1-vk142: a practice's and a Solo race's had none,
// the core's default "quieter" whatever Options said), the chase view the player last raced in (not a replay's: the
// recording's), the autopilot (a test's, a race the player races only); the text read by the core's own reader, the core
// entered again (the start's own settings back if it does not take the race), the kind set, the spectator's state of the
// race before reset, the emblem table cleared for the kind's own emblems. The kinds' builders (below) write only their
// own members. 0, or -1 refused (the reason on stderr).
namespace
{
bool LaunchBase(picojson::object* file, const char* who)
{
  picojson::value base;
  if (!picojson::parse(base, s_base_text).empty() || !base.is<picojson::object>())
  {
    std::fprintf(stderr, "piconet-native: %s: the start's own launch text is not one object\n", who);
    return false;
  }
  *file = base.get<picojson::object>();
  return true;
}
int Launch(app_race_kind kind, picojson::object file, const std::string& about, const char* bundle, const char* play_key,
           picojson::object play, const char* in_memory, const char* who)
{
  file["about"] = picojson::value(about);
  if (bundle && bundle[0])   // (none: the program's own image, Host::OwnImage)
    file["bundle"] = picojson::value(std::string(bundle));
  play["otherSounds"] = picojson::value(std::string(OTHER_SOUNDS[s_settings_on ? std::clamp(s_set.other_sounds, 0, 2) : 1]));
  // the chase view the player last raced in (Settings.cs StartCamera: match.camera, only with a view; GameWindow.Into)
  if (!app_kind_replay(kind) && s_settings_on && s_set.race_camera >= 1 && s_set.race_camera <= 4)
    play["camera"] = picojson::value(static_cast<double>(s_set.race_camera));
  file[play_key] = picojson::value(play);
  // tests: APP_RACE_AUTOPILOT=1, the game's AI drives the player's seat (fzgx/core.h Debug::autopilot), so a race reaches
  // its results by itself (seam-check.sh `end`; a hidden two-game lobby test: the server needs --allow-ai-inputs)
  if (const char* pilot = std::getenv("APP_RACE_AUTOPILOT"); pilot && pilot[0] == '1' && app_kind_raced(kind))
  {
    picojson::object debug;
    if (const auto d = file.find("debug"); d != file.end() && d->second.is<picojson::object>())
      debug = d->second.get<picojson::object>();
    debug["autopilot"] = picojson::value(true);
    file["debug"] = picojson::value(debug);
  }
  const std::string text = picojson::value(file).serialize(true);
  Options o;
  if (const std::optional<std::string> refused = ParseLaunch(text, &o, &s_host))
  {
    std::fprintf(stderr, "piconet-native: %s: its launch text is refused: %s\n%s\n", who, refused->c_str(), text.c_str());
    return -1;
  }
  o.launch_file = in_memory;
  ++s_menu_races;
  // tests: the text as a launch file (APP_RACE_LAUNCH_OUT=PREFIX: PREFIX-N.json), the same file a fresh start takes
  if (const char* out = std::getenv("APP_RACE_LAUNCH_OUT"))
    if (std::FILE* f = std::fopen((std::string(out) + "-" + std::to_string(s_menu_races) + ".json").c_str(), "wb"))
    {
      std::fwrite(text.data(), 1, text.size(), f);
      std::fclose(f);
    }
  s_o = o;
  EnterCore(s_o);
  if (!Active() || (app_kind_online(kind) && !boot::GetRelay()))
  {
    std::fprintf(stderr, "piconet-native: %s: the core did not take it (its log says why): the demo goes on\n", who);
    s_o = s_plain;
    EnterCore(s_o);
    return -1;
  }
  s_kind = kind;
  Owner();
  s_replay_keys = 0, s_spec = SpectatorShow{}, s_spec_at = 0, s_spec_click = SpectatorClick{}, s_timeline_go = 0xFFFFFFFF;
  emblem_race_clear();
  std::fprintf(stderr, "piconet-native: race %u: %s launched (the one launch: other sounds %s)\n", s_menu_races,
               app_kind_name(kind), OTHER_SOUNDS[s_settings_on ? std::clamp(s_set.other_sounds, 0, 2) : 1]);
  return 0;
}
}  // namespace

extern "C" const char* app_kind_name(app_race_kind k)
{
  switch (k)
  {
  case APP_KIND_NONE: return "the menu's own race";
  case APP_KIND_PRACTICE: return "the Practice race";
  case APP_KIND_SOLO: return "the Solo race";
  case APP_KIND_SOLO_MODE: return "the Solo mode's race";
  case APP_KIND_LOBBY: return "the lobby's race";
  case APP_KIND_LOBBY_WATCH: return "the lobby's race, watched";
  case APP_KIND_REPLAY: return "the replay";
  case APP_KIND_VIEW_REPLAY: return "a view's replay";
  }
  return "?";
}
extern "C" app_race_kind app_core_kind(void) { APP_CORE_ENTRY; return s_kind; }

static int RaceBegin(const app_core_race* r)
{
  APP_CORE_ENTRY;
  if (!s_started || MenuRace())
    return -1;
  const bool moded = r->mode_json && r->mode_json[0];
  const char* who = moded ? "the Practice race" : "the Solo race";
  // the launch file the launcher writes for a practice (Launcher.Core PracticeMatch.cs, protocol/formats.md section 2):
  // "match" {"practice", "match": {matchId, setup {course, laps, seeds, seats}}}, with CPU seats (no playerId) after
  // the player's seat 0
  picojson::object file;
  if (!LaunchBase(&file, who))
    return -1;
  picojson::value seat0;
  if (!picojson::parse(seat0, r->seat).empty() || !seat0.is<picojson::object>())
  {
    std::fprintf(stderr, "piconet-native: a race from the menu: the seat's build is not one object: %s\n", r->seat);
    return -1;
  }
  picojson::array seats;
  picojson::object me = seat0.get<picojson::object>();
  // the mode's machine setting range (Practice: app_modes_race), the build's own setting brought into it
  if (r->setting_ranged)
  {
    const auto it = me.find("setting");
    const int was = it != me.end() && it->second.is<double>() ? static_cast<int>(it->second.get<double>()) : 50;
    me["setting"] = picojson::value(static_cast<double>(std::clamp(was, r->setting_low, r->setting_high)));
  }
  me["seat"] = picojson::value(0.0);
  me["playerId"] = picojson::value(std::string("solo"));
  me["name"] = picojson::value(std::string(r->name));
  seats.push_back(picojson::value(me));
  for (u32 k = 0; k < r->cpus && k < 29; ++k)
  {
    picojson::object cpu;
    cpu["seat"] = picojson::value(static_cast<double>(k + 1));
    cpu["machine"] = picojson::value(static_cast<double>(r->cpu_machine[k]));
    seats.push_back(picojson::value(cpu));
  }
  picojson::object setup;
  setup["course"] = picojson::value(static_cast<double>(r->course));
  setup["laps"] = picojson::value(static_cast<double>(r->laps));
  setup["shuffleSeed"] = picojson::value(static_cast<double>(r->shuffle_seed));
  setup["cpuSeed"] = picojson::value(static_cast<double>(r->cpu_seed));
  setup["seats"] = picojson::value(seats);
  // the race's rules as a match start carries them (Online.Protocol RaceRules, written whole as the launcher's
  // PracticeMatch.cs writes them): the CPUs' level the RACE page's, the others the game's own way
  picojson::object rules;
  rules["cpuLevel"] = picojson::value(static_cast<double>(r->cpu_level > 3 ? 3 : r->cpu_level));
  rules["boostFromStart"] = picojson::value(r->boost_start != 0);
  rules["restore"] = picojson::value(false);
  rules["finishLimitSeconds"] = picojson::value(static_cast<double>(r->finish_limit_s));
  rules["mineRegenMs"] = picojson::value(static_cast<double>(r->mine_regen_ms));
  setup["rules"] = picojson::value(rules);
  // tests: APP_RACE_STATS=FILE[,FILE..], a stat pack (the match start's setup.stats: name, fingerprint, values) on the
  // race, as a lobby's match start carries one (the menu path with a pack, against the same launch text in a fresh
  // process): the N-th race from the menu takes the N-th (the last for every race after), "-" none
  std::string stats;
  if (const char* list = std::getenv("APP_RACE_STATS"))
  {
    std::string all = list;
    for (u32 k = 0; k < s_menu_races; ++k)
      if (const std::size_t comma = all.find(','); comma != std::string::npos)
        all = all.substr(comma + 1);
    stats = all.substr(0, all.find(','));
  }
  // Practice's stat pack (app_modes.cpp: the pack the mode names, read from its file's text): the launcher's
  // PracticeMatch.cs writes the same member; the test's file above goes before it
  if (stats.empty() && r->stats_json && r->stats_json[0])
  {
    picojson::value pack;
    const std::string text(r->stats_json);
    if (!app_json::Parseable(text) || !picojson::parse(pack, text).empty() || !pack.is<picojson::object>())
    {
      std::fprintf(stderr, "piconet-native: a practice: its stat pack is not one object\n");
      return -1;
    }
    setup["stats"] = pack;
  }
  else if (!stats.empty() && stats != "-")
  {
    std::string text;
    if (std::FILE* f = std::fopen(stats.c_str(), "rb"))
    {
      char buf[4096];
      for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;)
        text.append(buf, n);
      std::fclose(f);
    }
    picojson::value pack;
    if (text.empty() || !app_json::Parseable(text) || !picojson::parse(pack, text).empty() || !pack.is<picojson::object>())
    {
      std::fprintf(stderr, "piconet-native: a race from the menu: APP_RACE_STATS %s is not one object\n", stats.c_str());
      return -1;
    }
    setup["stats"] = pack;
  }
  // Practice's mode (the native Practice page): its match start as the launcher writes one (ModeStart.ToJson)
  if (moded)
  {
    picojson::value mode;
    if (!picojson::parse(mode, r->mode_json).empty() || !mode.is<picojson::object>())
    {
      std::fprintf(stderr, "piconet-native: a practice: its mode's match start is not one object\n");
      return -1;
    }
    setup["mode"] = mode;
  }
  picojson::object start;
  start["matchId"] = picojson::value(std::string(r->match_id));
  start["setup"] = picojson::value(setup);
  picojson::object match;
  match["practice"] = picojson::value(true);
  match["match"] = picojson::value(start);
  match["delay"] = picojson::value(static_cast<double>(NO_ADDED_DELAY));   // (a practice's is 0 in the core too)
  // "Record practice" (AppState.Practice.cs: PlayMatch's record, RecompLaunch.ReplayFileFor in the replay folder)
  if (s_settings_on && s_set.record_practice && !s_replay_folder.empty() && !NoRecordAsked())
  {
    std::error_code made;
    std::filesystem::create_directories(s_replay_folder, made);
    match["record"] = picojson::value((std::filesystem::path(s_replay_folder) / ReplayFileName(r->match_id)).string());
  }
  if (Launch(moded ? APP_KIND_PRACTICE : APP_KIND_SOLO, file, moded ? "the native menu's Practice" : "the native menu's Solo race",
             r->bundle, "match", match, "(the menu's race, in memory)", who) != 0)
    return -1;
  // the player's machine's emblems on their seat (0): the Garage's EMBLEM station's, kept by machine (menu_emblem_store.h)
  emblem_race_player(0);
  DumpWindowRace();
  std::fprintf(stderr, "piconet-native: race %u from the menu: course %u, %u laps, %u CPUs at level %u%s (the core entered again)\n",
               s_menu_races, r->course, r->laps, r->cpus, r->cpu_level, moded ? ", under its mode" : "");
  DiscMark("a race from the menu set up");
  return 0;
}


extern "C" void app_core_race_end(void)
{
  APP_CORE_ENTRY;
  if (!MenuRace())
    return;
  const app_race_kind was = std::exchange(s_kind, APP_KIND_NONE);
  WatchView(false), s_watch_start.clear();
  minimap_host::Clear();  // (the demo after it has no map)
  emblem_race_clear();   // the demo races after it carry only the followed seat's, its build's (menu_emblem.c menu_demo_emblems)
  // the chase view the player raced in, kept for the next race (AppState.Board.cs: LauncherSettings.RaceCamera); a
  // replay's is the recording's, a watch's the watched racer's: never the player's (render1-vk142: a view's live race
  // kept its view too)
  if (const u32 view = board::RaceView(); app_kind_raced(was) && s_settings_on && view >= 1 && view <= 4 && static_cast<int>(view) != s_set.race_camera)
  {
    app_settings next = s_set;
    next.race_camera = static_cast<int>(view);
    std::fprintf(stderr, "piconet-native: the race's view %u kept for the next race%s\n", view,
                 app_settings_put(&next) == 0 ? "" : " (settings.json not written)");
  }
  if (app_kind_lobby(was))
    OneJoinEnded("over");
  if (app_kind_lobby(was))
    OnlineOver();
  s_link_lost = false;
  s_owner = 0, Side(0);
  s_o = s_plain;
  EnterCore(s_o);
  std::fprintf(stderr, "piconet-native: race %u from the menu is over: the core entered again with the start's own settings\n",
               s_menu_races);
}

// ---- a race of the lobby (netrace, NETRACE.md): the match start as the launch file the launcher writes for it ----
namespace
{
// The board's snapshot for the lobby (net_lobby.h app_lobby_snapshot), field by field
int ReadBoard(app_lobby_snapshot* out)
{
  if (!s_board.At())
    return 0;
  board::Snapshot b;
  if (!board::View(s_board.At()).ReadSnapshot(&b) || b.serial == 0)
    return 0;
  out->serial = b.serial, out->frame = b.frame, out->local_seat = b.local_seat;
  out->count = std::min<u32>(b.count, 31);   // (31: more than a race has, which the lobby refuses as ToRace does)
  out->score_kind = static_cast<u32>(b.score_kind), out->score_label_length = b.score_label_length;
  std::memcpy(out->score_label, b.score_label.data(), sizeof out->score_label);
  for (u32 i = 0; i < 30; ++i)
  {
    const board::Racer& r = b.racers[i];
    app_lobby_racer& x = out->racers[i];
    x.seat = r.seat, x.state = static_cast<u8>(r.state), x.rank = r.rank, x.flags = r.flags;
    x.lap = r.lap, x.kos = r.kos, x.max_energy = r.max_energy, x.place = r.place;
    x.lap_ms = r.lap_ms, x.total_ms = r.total_ms, x.best_lap_ms = r.best_lap_ms;
    x.speed = r.speed, x.energy = r.energy, x.top_speed = r.top_speed;
    x.x = r.x, x.y = r.y, x.z = r.z, x.distance = r.distance, x.score = r.score;
  }
  return 1;
}

// The race's end, before the core is entered again: its Shutdown (the replay closed, the session's last lines), the
// exit code as the launcher reads the process's (EXIT_LEFT_RACING: kept for a rejoin, AppState.KeepsTheRace), the
// board's last snapshot reported, RaceOver
void OnlineOver()
{
  if (s_started)
  {
    app_worker_stop();   // (the rollback worker's jobs stopped and its threads joined first: app_worker.cpp)
    app_partial_stop();
    Shutdown();
  }
  s_started = false;
  const int code = ExitCode();
  app_lobby_race_over(code == EXIT_LEFT_RACING ? 1 : 0);
  app_lobby_board_reader = nullptr;
  s_board.Close();
  std::fprintf(stderr, "piconet-native: the lobby's race is over (exit code %d): back to the lobby\n", code);
}

// The launcher's file name for a race's replay (RecompLaunch.ReplayFileName): the local time, the match id's letters,
// digits, '-' and '_' (others '_', 40 at most; "match" for none), .fzrp
std::string ReplayFileName(const std::string& match_id)
{
  std::string part;
  for (char c : match_id.substr(0, 40))
    part += std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' ? c : '_';
  if (part.empty())
    part = "match";
  const std::time_t t = std::time(nullptr);
  char when[32] = "00000000-000000";
  if (const std::tm* tm = std::localtime(&t))
    std::strftime(when, sizeof when, "%Y%m%d-%H%M%S", tm);
  return std::string(when) + "-" + part + ".fzrp";
}
}  // namespace

namespace
{
// The match start's emblems: each seat's for the race's set-up, the player's seat (MatchStart.seat) as the own one.
// A seat's four (SeatSetup.emblems: placements and the pictures' names; the pictures from the lobby link, the racer's
// own or the ones the server sent by name: net_lobby.h app_lobby_emblem_picture), else the single picture a game from
// before sends (SeatSetup.emblem, the lobby's checks have taken only whole pictures). A slot whose picture is not here
// yet is left off, and said.
void OnlineEmblems(const picojson::object& start)
{
  emblem_race_clear();
  int shown = 0, slots = 0, missing = 0;
  const auto own = start.find("seat");
  if (own != start.end() && own->second.is<double>())
    emblem_race_own(static_cast<int>(own->second.get<double>()));
  const auto setup = start.find("setup");
  if (setup == start.end() || !setup->second.is<picojson::object>())
    return;
  const auto& so = setup->second.get<picojson::object>();
  const auto seats = so.find("seats");
  if (seats == so.end() || !seats->second.is<picojson::array>())
    return;
  static uint8_t pic[8192];
  int hidden = 0;
  for (const picojson::value& v : seats->second.get<picojson::array>())
  {
    if (!v.is<picojson::object>())
      continue;
    const auto& s = v.get<picojson::object>();
    const auto e = s.find("emblem"), n = s.find("seat"), four = s.find("emblems"), who = s.find("playerId");
    if (n == s.end() || !n->second.is<double>())
      continue;
    // a player whose emblems this player hides (Social's HIDE EMBLEMS, REPORT): their seat gets none, as a seat that
    // names none (drawing only: what the set-up gives a seat never reaches the race's state)
    if (who != s.end() && who->second.is<std::string>() && app_lobby_player_emblems_hidden(who->second.get<std::string>().c_str()))
    {
      ++hidden;
      continue;
    }
    if (four != s.end() && four->second.is<picojson::array>())
    {
      int slot = 0;
      for (const picojson::value& x : four->second.get<picojson::array>())
      {
        if (!x.is<picojson::object>() || slot >= 4)
          continue;
        const auto& o = x.get<picojson::object>();
        auto num = [&](const char* key) {
          const auto it = o.find(key);
          return it != o.end() && it->second.is<double>() ? it->second.get<double>() : 0.0;
        };
        const auto name = o.find("picture"), flip = o.find("flip");
        if (name == o.end() || !name->second.is<std::string>())
          continue;
        ++slots;
        if (!app_lobby_emblem_picture(name->second.get<std::string>().c_str(), pic))
        {
          ++missing;
          continue;
        }
        const int32_t place[4] = {static_cast<int32_t>(num("part")), flip != o.end() && flip->second.is<bool>() && flip->second.get<bool>(),
                                  static_cast<int32_t>(num("tilt")), static_cast<int32_t>(num("turn"))};
        const float target[3] = {static_cast<float>(num("x")), static_cast<float>(num("y")), static_cast<float>(num("size"))};
        emblem_race_seat_slot(static_cast<int>(n->second.get<double>()), slot++, place, target, pic);
      }
      if (slot)
      {
        ++shown;
        continue;
      }
    }
    if (e == s.end() || !e->second.is<std::string>())
      continue;
    const std::string& text = e->second.get<std::string>();
    if (emblem_b64_decode(text.data(), text.size(), pic) != 0)
      continue;
    emblem_race_seat(static_cast<int>(n->second.get<double>()), pic);
    ++shown;
  }
  std::fprintf(stderr, "piconet-native: the lobby's race: %d seats with an emblem (%d emblems named by the seats, %d of their pictures not here yet, %d seats hidden)\n",
               shown, slots, missing, hidden);
}
}  // namespace

// The core entered for a race of the relay: the lobby's (app_core_online_begin: the lobby's match start held for the
// game, app_lobby_race_match) or a view's live lobby race (ViewWatchBegin below: a spectator's match start the
// program was given for a lobby it is not in; README-views.md "The live lobby view"). A view's race is a spectator's,
// told nothing of the lobby: no recording, no status board, no snapshots or RaceOver for the lobby, no emblems (a view
// on its runner sets none up), its link's words not the lobby page's; and it never waits for the relay inside the core
// (Host::WaitsForTheRelay: it holds the core's lock on its runner's thread).
namespace
{
// (Piconet TV, --tv-names off) the match start's player seats without their names: setup.seats[].name made "" where the
// seat is not a CPU's
void TvNamesOut(picojson::value& start)
{
  if (!start.is<picojson::object>())
    return;
  auto& o = start.get<picojson::object>();
  const auto setup = o.find("setup");
  if (setup == o.end() || !setup->second.is<picojson::object>())
    return;
  auto& so = setup->second.get<picojson::object>();
  const auto seats = so.find("seats");
  if (seats == so.end() || !seats->second.is<picojson::array>())
    return;
  int out = 0;
  for (picojson::value& seat : seats->second.get<picojson::array>())
  {
    if (!seat.is<picojson::object>())
      continue;
    auto& s = seat.get<picojson::object>();
    const auto cpu = s.find("cpu");
    if (cpu != s.end() && cpu->second.is<bool>() && cpu->second.get<bool>())
      continue;
    const auto name = s.find("name");
    if (name != s.end() && name->second.is<std::string>() && !name->second.get<std::string>().empty())
      name->second = picojson::value(std::string()), ++out;
  }
  std::fprintf(stderr, "piconet-native: Piconet TV: names off: %d players' names taken out of the race's match start\n", out);
}

int OnlineBegin(const char* match_text, const std::string& match_id, const char* relay_host, bool spectate, bool rejoin,
                bool view, const char* bundle)
{
  if (!s_started || MenuRace() || !match_text)
    return -1;
  const app_race_kind kind = spectate || view ? APP_KIND_LOBBY_WATCH : APP_KIND_LOBBY;
  picojson::object file;
  if (!LaunchBase(&file, app_kind_name(kind)))
    return -1;
  picojson::value start;
  if (!picojson::parse(start, match_text).empty() || !start.is<picojson::object>())
  {
    std::fprintf(stderr, "piconet-native: the lobby's race: its match start is not one object\n");
    return -1;
  }
  // the work folder: the user folder's (the launcher's own work folder holds match.json, the board, the replays)
  const char* user = app_input_user_folder();
  const std::filesystem::path work = std::filesystem::path(user && *user ? user : ".") / "native-race";
  std::error_code ec;
  std::filesystem::create_directories(work / "replays", ec);
  // the match file (Launcher.Core MatchFile.Build): "match" the coordinator's MatchStart as it came (encoded again
  // as ControlProtocol.Encode writes it), "relayHost", "delay" (0 always: NO_ADDED_DELAY, where the launcher wrote
  // the player's setting, RaceInputDelay),
  // "overclock" 6 (and the one launch's "otherSounds", "camera")
  // Piconet TV with --tv-names off (app_tv.h app_tv_names): every player seat's name taken out, so no name is drawn
  // (the picture only: the names are the data window's, which no step reads; CPU seats keep theirs, "CPU")
  if (spectate && !app_tv_names())
    TvNamesOut(start);
  picojson::object match;
  match["match"] = start;
  match["relayHost"] = picojson::value(std::string(relay_host));
  const int delay = static_cast<int>(NO_ADDED_DELAY);
  match["delay"] = picojson::value(static_cast<double>(delay));
  match["overclock"] = picojson::value(6.0);
  // a spectator's start (MatchFile.Build's "spectate", the server's WatchStart: the player watches the lobby's race): the
  // core joins as a watcher, catches up with a race that runs, then watches it behind live (port/core spectate.cpp)
  if (spectate)
    match["spectate"] = picojson::value(true);
  // Piconet TV (app_tv.h): nobody at its controls, the camera director chooses the racer followed (match.director)
  if (spectate && app_tv_director())
    match["director"] = picojson::value(std::string(app_tv_director()));
  // a rejoin (QuickPlaySession.Rejoin -> RecompLaunch.StartRace's rejoin: the launch file's "match.rejoin"): the race
  // this game left while its racer raced, its match start again. The core joins the seat again, the relay says it was
  // away, and the game catches up on the race's official frames from step 0 under LOADING (port/core rejoin.cpp), the
  // AI driving the seat until the relay gives it back (SeatBack)
  if (rejoin)
    match["rejoin"] = picojson::value(true);
  // GameLaunchFile.Race: "record" where the race is recorded (Settings.RecordReplays, on by default; the replay folder,
  // else work/replays as QuickPlaySession's default). APP_ONLINE_NO_RECORD=1 (tests): not recorded. A spectator
  // records nothing (QuickPlaySession.Prepare). A rejoin names the left race's file again (ForkRace's ReplayFile, the
  // same): the core records beside it and moves its whole race over it once the relay has given it the race
  // (rejoin.cpp ReplayToWrite, GiveTheReplayItsPlace)
  std::string replay;
  if (!spectate && !view && !NoRecordAsked() && (!s_settings_on || s_set.record_replays))
  {
    const std::filesystem::path folder = s_settings_on && !s_replay_folder.empty() ? std::filesystem::path(s_replay_folder) : work / "replays";
    std::filesystem::create_directories(folder, ec);
    replay = rejoin && s_online_replay_match == match_id && !s_online_replay.empty() ? s_online_replay
                                                                                     : (folder / ReplayFileName(match_id)).string();
    match["record"] = picojson::value(replay);
  }
  if (!spectate)
    s_online_replay_match = match_id, s_online_replay = replay;
  // the status board (AppState.WindowWithBoard): a file of the board's size, made as the launcher makes it (a view's
  // race has none: nothing reads it)
  const std::string board_path = view ? std::string() : (work / "board.bin").string();
  if (!view)
  {
    std::vector<unsigned char> zero(board::SIZE, 0);
    board::View(zero.data()).Make(board::ProcessId());
    std::FILE* f = std::fopen(board_path.c_str(), "wb");
    const bool wrote = f && std::fwrite(zero.data(), 1, zero.size(), f) == zero.size();
    if (f)
      std::fclose(f);
    if (!wrote)
    {
      std::fprintf(stderr, "piconet-native: the lobby's race: its status board %s cannot be written\n", board_path.c_str());
      return -1;
    }
  }
  if (!view)
    file["board"] = picojson::value(board_path);
  WatchView(view);   // (where it is drawn: a view's until SPECTATE takes it, app_core_watch_take)
  if (Launch(kind, file, "the native program: a race (match " + match_id + ")", bundle, "match", match,
             "(the lobby's race, in memory)", view ? "a watched race drawn as a view" : app_kind_name(kind)) != 0)
  {
    WatchView(false);
    return -1;
  }
  s_watch_start = view ? std::string(match_text) : std::string();
  OneJoinLaunched(match_id, rejoin);
  std::string why;
  if (view)
    ;
  else if (!s_board.Open(board_path, &why))
    std::fprintf(stderr, "piconet-native: the lobby's race: its board cannot be read (%s): no reports\n", why.c_str());
  else
    app_lobby_board_reader = ReadBoard;
  if (!view)
    OnlineEmblems(start.get<picojson::object>());
  DumpWindowRace();
  std::fprintf(stderr, "piconet-native: race %u: %s match %s, relay %s, input delay %d, %s%s (the core entered again)\n",
               s_menu_races, view ? "a view's live lobby race: the" : "the lobby's", match_id.c_str(), relay_host, delay,
               replay.empty() ? "not recorded" : ("recorded to " + replay).c_str(), spectate ? ", watched" : rejoin ? ", rejoined" : "");
  return 0;
}
}  // namespace

static int LobbyBegin(app_race_kind kind, const char* bundle)
{
  APP_CORE_ENTRY;
  const char* match_text = app_lobby_race_match();
  const bool spectate = kind == APP_KIND_LOBBY_WATCH;
  return OnlineBegin(match_text, app_lobby_race_id(), app_lobby_race_relay_host(), spectate,
                     !spectate && app_lobby_race_rejoin() != 0, false, bundle);
}

// A view's live lobby race (app_races.h "Views", app_direct.c view_enter; README-views.md "The live lobby view"): the
// spectator's match start `match_text` (the coordinator's MatchStart as a WatchStart gives it) of a lobby this program
// is not in, its relay at `relay_host` when the start names none. Watched as the lobby's watcher watches (the core's
// spectator: the catch-up under LOADING, then lockstep behind live), in the view's own arena beside the shown game.
static int ViewWatchBegin(const char* match_text, const char* relay_host, const char* bundle)
{
  APP_CORE_ENTRY;
  picojson::value start;
  std::string match_id;
  if (match_text && picojson::parse(start, match_text).empty() && start.is<picojson::object>())
  {
    const picojson::object& o = start.get<picojson::object>();
    if (const auto m = o.find("matchId"); m != o.end() && m->second.is<std::string>())
      match_id = m->second.get<std::string>();
  }
  return OnlineBegin(match_text, match_id, relay_host ? relay_host : "", true, false, true, bundle);
}
// ... the relay's frames in hand past its steps (fzgx::OfficialAhead; 0 none): its catch-up's pace (app_races.c)
extern "C" uint32_t app_core_view_watch_ahead(void)
{
  APP_CORE_ENTRY;
  return s_started && MenuRace() && app_kind_watched(s_kind) ? fzgx::OfficialAhead() : 0;
}
// ... the relay's frames received so far (fzgx::OfficialHave; 0 none): the relay heard while it grows (app_views.c)
extern "C" uint32_t app_core_view_watch_have(void)
{
  APP_CORE_ENTRY;
  return s_started && MenuRace() && app_kind_watched(s_kind) ? fzgx::OfficialHave() : 0;
}
// WHERE A WATCHED RACE IS DRAWN (app_core.h): a view's (1) until SPECTATE takes it
extern "C" int app_core_watch_drawn(void)
{
  APP_CORE_ENTRY;
  return s_started && MenuRace() && app_kind_watched(s_kind) && s_watch_view ? 1 : 0;
}
// SPECTATE takes the view's watched race (app_direct.c watch_take, the game's thread, the race behind at rest): the lobby's
// race from here (its link's words the lobby's; its seats' emblems set up from its start, as OnlineBegin's for the lobby's)
extern "C" void app_core_watch_take(void)
{
  APP_CORE_ENTRY;
  if (!s_watch_view)
    return;
  WatchView(false);
  picojson::value start;
  if (picojson::parse(start, s_watch_start).empty() && start.is<picojson::object>())
    OnlineEmblems(start.get<picojson::object>());
  // (its start kept: START sets the race aside as a view again, and SPECTATE takes it again: app_core_watch_aside)
  std::fprintf(stderr, "piconet-native: race %u: the watched race drawn as a view is the lobby's race now (SPECTATE took it)\n",
               s_menu_races);
}
// ... and back (render1-vk152): START off it, at the way back's cut (app_direct.c watch_aside, the race still the running
// instance): its race goes on as a view's, prepared beside the shown demo again (s_owner its instance: the demo's calls
// a plain game's), drawn where a view is, told nothing of the lobby; the demo after it has no map and no emblems of it
extern "C" void app_core_watch_aside(void)
{
  APP_CORE_ENTRY;
  if (!s_started || !MenuRace() || !app_kind_watched(s_kind) || s_watch_view)
    return;
  WatchView(true);
  s_owner = static_cast<uint16_t>(app_inst_now() >> 16);
  Side(s_owner);
  minimap_host::Clear();
  emblem_race_clear();
  std::fprintf(stderr, "piconet-native: race %u: the lobby's race watched is set aside as a view (START off the watch): it "
                       "runs on, no end, no new join\n", s_menu_races);
}
// the view's live lobby race: 0 none (or not the core's now), 1 joined and catching up (LOADING), 2 live (watched in
// lockstep behind live), 3 its core asked to stop (the race over, or the relay gone)
extern "C" int app_core_view_watch_state(void)
{
  APP_CORE_ENTRY;
  if (!s_started || !MenuRace() || !app_kind_watched(s_kind))
    return 0;
  if (s_race_stop_said)
    return 3;
  // (live once the board shows nothing: past LOADING, the start gate's wait and the catch-up, panel.h until_live)
  const panel::Board& board = panel::TheBoard();
  return board.Now() != panel::Shows::Nothing || board.until_live.load(std::memory_order_relaxed) ? 1 : 2;
}

// ---- a replay from the menu's Replays page: the launch file the launcher writes for a playback ----
namespace
{
}
// A replay (the Replays page's, or a view's: app_races.h "Views", app_direct.c view_enter, beside the shown demo with no
// scrubber: net::Run's plain playback, StartPlayback, TakeTheGo, LockstepFrame's official rows, each step's check against
// the recording; the race hands back at its end; the test switches of the Replays page's scrubber not taken)
namespace
{
int ReplayBegin(app_race_kind kind, const char* path, const char* bundle)
{
  if (!s_started || MenuRace() || !path || !path[0])
    return -1;
  const bool view = kind == APP_KIND_VIEW_REPLAY;
  // GameLaunchFile's playback (Launcher.Core AppState.Play: RecompLaunch's "replay" {file, otherSounds}): the start's
  // own keys, the bundle, the replay; the scrubber on (the file's default)
  picojson::object file;
  if (!LaunchBase(&file, app_kind_name(kind)))
    return -1;
  picojson::object replay;
  replay["file"] = picojson::value(std::string(path));
  if (view)   // (a view's: plain playback, every step checked against the recording; no scrubber, no front edge)
    replay["scrubber"] = picojson::value(false);
  // A test's (the scrubber's check settings, fzgx/core.h Debug): APP_REPLAY_END_QUITS=1 the playback's summary at
  // the end and the core stops (the replay hands back); APP_REPLAY_SCRIPT the scrubber's "replayScript";
  // APP_REPLAY_BUFFER_STEPS its "bufferSteps" (steps run and checked ahead of the picture each frame, 1 to 64)
  const char* end_quits = std::getenv("APP_REPLAY_END_QUITS");
  const char* script = std::getenv("APP_REPLAY_SCRIPT");
  const char* share = std::getenv("APP_REPLAY_BUFFER_STEPS");
  if (!view && ((end_quits && end_quits[0] == '1') || (script && script[0]) || (share && share[0])))
  {
    picojson::object debug;
    if (const auto d = file.find("debug"); d != file.end() && d->second.is<picojson::object>())
      debug = d->second.get<picojson::object>();
    if (end_quits && end_quits[0] == '1')
      debug["replayEndQuits"] = picojson::value(true);
    if (script && script[0])
      debug["replayScript"] = picojson::value(std::string(script));
    if (share && share[0])
      debug["bufferSteps"] = picojson::value(static_cast<double>(std::atoi(share)));
    file["debug"] = picojson::value(debug);
  }
  if (Launch(kind, file, "the native menu's Replays page: a playback", bundle, "replay", replay, "(the menu's replay, in memory)",
             app_kind_name(kind)) != 0)
    return -1;
  // the seats' emblems as the race carried them (the header's match start, SeatSetup.emblem), the recorder's its own
  std::string info, why;
  picojson::value root;
  if (ReplayInfo(path, &info, &why) && picojson::parse(root, info).empty() && root.is<picojson::object>())
  {
    const picojson::object& r = root.get<picojson::object>();
    const auto h = r.find("header");
    if (h != r.end() && h->second.is<picojson::object>())
    {
      const picojson::object& header = h->second.get<picojson::object>();
      const auto m = header.find("match"), seat = header.find("seat");
      if (m != header.end() && m->second.is<picojson::object>())
      {
        picojson::object start = m->second.get<picojson::object>();
        if (seat != header.end() && seat->second.is<double>())
          start["seat"] = seat->second;
        OnlineEmblems(start);
      }
    }
  }
  std::fprintf(stderr, "piconet-native: race %u from the menu: the replay %s (the core entered again)\n", s_menu_races, path);
  return 0;
}
}  // namespace
// THE ONE ENTRY (render1-vk142, app_core.h app_core_begin): the core entered for a race of ours of any kind, through the
// one launch (Launch above); app_direct.c's one entry (enter) is its one caller
extern "C" int app_core_begin(const app_core_ask* a)
{
  APP_CORE_ENTRY;
  switch (a->kind)
  {
  case APP_KIND_PRACTICE:
  case APP_KIND_SOLO: return a->race ? RaceBegin(a->race) : -1;
  case APP_KIND_LOBBY: return LobbyBegin(a->kind, a->bundle);
  // (a watched race asked by a view: its start given; else the lobby's held one, SPECTATE's launch)
  case APP_KIND_LOBBY_WATCH: return a->text ? ViewWatchBegin(a->text, a->relay_host, a->bundle) : LobbyBegin(a->kind, a->bundle);
  case APP_KIND_REPLAY:
  case APP_KIND_VIEW_REPLAY: return ReplayBegin(a->kind, a->text, a->bundle);
  default: break;
  }
  std::fprintf(stderr, "piconet-native: %s: no race of the core's\n", app_kind_name(a->kind));
  return -1;
}

extern "C" int app_core_catching_up(void)
{
  APP_CORE_ENTRY;
  if (!s_started || !Active() || !app_kind_lobby(s_kind))
    return 0;
  const panel::Board& board = panel::TheBoard();
  return board.until_live.load(std::memory_order_relaxed) && board.Now() == panel::Shows::Loading ? 1 : 0;
}

// A game mode's message (`say "TEXT";`, protocol MODE-REFERENCE.md): the text the core's board holds now (mode_say.cpp
// publishes it once a drawn frame from the shown race's mode block), copied into buf for the menu's plate over the race
// (menu.h menu_mode_say). 1 with a text, 0 with none (no mode, `say off`, no race). Drawing only: the board is the
// shown frame's, nothing of a step reads it.
extern "C" int app_core_mode_say(char *buf, int cap)
{
  if (!buf || cap <= 0)
    return 0;
  buf[0] = 0;
  mode_say::Board& board = mode_say::TheBoard();
  if (board.shown.load(std::memory_order_relaxed) == 0)
    return 0;
  const std::lock_guard<std::mutex> hold(board.lock);
  std::snprintf(buf, static_cast<size_t>(cap), "%s", board.text.c_str());
  return buf[0] != 0;
}

extern "C" uint32_t app_core_mode_boost_word(void)
{
  APP_CORE_ENTRY;
  ModData shown(ppc_mem_bias + layout::WINDOW);
  Guest g(s_host, shown);
  const u32 block = g.Read32(layout::MODES + 4);
  return block < 0x80000000u || block >= 0x81800000u ? 0 : block + mode::BOOST_OFF_SEATS;
}

extern "C" uint32_t app_core_boost_from_start(int on)
{
  APP_CORE_ENTRY;
  ModData shown(ppc_mem_bias + layout::WINDOW);
  Guest g(s_host, shown);
  // the rule word (main.rel .bss 0x3C30, as session.cpp's RULES) and its bit 0x10, boosting on the first lap
  constexpr u32 RULES = game::REL_BSS_AT + 0x3C30, FIRST_LAP_BOOST = 0x10;
  const u32 was = g.Read32(RULES);
  g.Write32(RULES, on ? was | FIRST_LAP_BOOST : was & ~FIRST_LAP_BOOST);
  // Held: the game's own YOU GOT BOOST POWER at the first lap line (fn_1_327F8: laps 1 and the rule clear) is
  // refused, by the bit with which its registration (fn_1_15E540) refuses a second one in a race: port 0's HUD
  // entry (main.rel .bss 0x8FDA8, its first byte), bit 1. A mode's `stock_banner s, BOOST_POWER` clears it first.
  if (!on)
  {
    constexpr u32 HUD_ENTRY_0 = game::REL_BSS_AT + 0x8FDA8;
    g.Write8(HUD_ENTRY_0, g.Read8(HUD_ENTRY_0) | 1);
  }
  return was;
}

// A distance mode's board (app_core.h): the readers of app_core_race_facts_of over the shown race's memory, and the
// mode's block as the TV's board reads it (tv_show.cpp: the block's address at layout::MODES + 4, a seat's story
// record, its parts). Read only.
extern "C" int app_core_mode_board(app_core_board_row* rows, int cap)
{
  APP_CORE_ENTRY;
  if (!rows || cap <= 0)
    return 0;
  namespace hd = mode::hud;
  ModData shown(ppc_mem_bias + layout::WINDOW);
  Guest g(s_host, shown);
  const u32 module = g.Read32(net::MODULE_POINTER);
  const u32 machines = module ? g.Read32(module + net::MACHINES) : 0;
  const u32 count = module ? std::min<u32>(g.Read8(module + net::MACHINE_COUNT), 30) : 0;
  const u32 block = g.Read32(layout::MODES + 4);
  if (machines == 0 || count == 0 || block < 0x80000000u || block >= 0x81800000u)
    return 0;
  const u32 viewed = net::ViewedRacer(g);
  if (viewed >= count || ((g.Read32(block + hd::SEATS_AT + hd::SEAT_DISPLAY * viewed + hd::PARTS) >> modes::PART_DISTANCE) & 1u) == 0)
    return 0;
  // (none once the followed racer's own race is over: the game's results stand there. The owner, 2026-12-13)
  if (const std::optional<net::RacerRecord> own = net::ReadRacer(g, machines, viewed); !own || own->finished)
    return 0;
  int n = 0;
  for (u32 i = 0; i < count && n < cap; ++i)
  {
    const u32 sr = block + hd::STORY + i * hd::STORY_RECORD;
    if ((g.Read8(sr + hd::STORY_FLAGS) & hd::STORY_DISTANCE) == 0)
      continue;
    const std::optional<net::RacerRecord> r = net::ReadRacer(g, machines, i);
    if (!r)
      continue;
    app_core_board_row& row = rows[n++];
    std::memset(&row, 0, sizeof row);
    row.seat = static_cast<uint8_t>(i);
    row.out = net::out_test::Out(g, module, r->block) ? 1 : 0;
    row.own = i == viewed ? 1 : 0;
    const float v = std::bit_cast<float>(g.Read32(sr + hd::STORY_METRES));
    row.metres = std::isfinite(v) ? v : 0.0f;
    const char* const machine = observer::MachineName(g.Read8(layout::RACE_MACHINES_AT + i));
    std::snprintf(row.name, sizeof row.name, "%s", machine ? machine : "");
  }
  std::stable_sort(rows, rows + n, [](const app_core_board_row& a, const app_core_board_row& b) { return a.metres > b.metres; });
  return n;
}

extern "C" int app_core_online_stopped(void) { APP_CORE_ENTRY; return s_started && app_kind_lobby(s_kind) && MenuRace() && s_race_stop_said ? 1 : 0; }
extern "C" int app_core_online_shown(void)
{
  APP_CORE_ENTRY;
  return s_started && Active() && app_kind_lobby(s_kind) && !s_watch_view && MenuRace() && !s_beside && !app_core_catching_up() ? 1 : 0;
}

// 1 while the core runs a race of the lobby (raced or watched; shown or behind the demo; not a view's, not a replay)
extern "C" int app_core_menu_replay(void) { APP_CORE_ENTRY; return MenuRace() && app_kind_replay(s_kind) && !s_beside ? 1 : 0; }
// A replay of the Replays page held to its race: from the core's entry to the race's first step the core's board
// stays at LOADING (panel.h until_race, scrub.cpp Fork takes it down at the race's first step). Its set-up, course
// intro and countdown run there unseen, unpaced and unheard (app_main.c, app_sound.c; the menu covers them, menu.c
// "A replay's start"), every step simulated and checked as always: the replay opens at GO.
extern "C" int app_core_replay_held(void)
{
  APP_CORE_ENTRY;
  if (!s_started || !Active() || !MenuRace() || !app_kind_replay(s_kind))
    return 0;
  const panel::Board& board = panel::TheBoard();
  return board.until_race.load(std::memory_order_relaxed) && board.Now() == panel::Shows::Loading ? 1 : 0;
}
extern "C" void app_core_replay_keys(uint32_t keys) { APP_CORE_ENTRY; s_replay_keys |= keys; }
extern "C" uint32_t app_core_replay_key(unsigned vk, int repeat) { APP_CORE_ENTRY; return ReplayKeyOf(vk, repeat != 0).bit; }
// The replay bar's pointer (menu_replaybar.c, through app_replays.c): a racer to follow and a camera kind, as the
// overlay's clicks (Host::SpectatorClicks: the controls refuse what the course's rule or a racer's state does not
// allow); the step under the pointer while the bar is held, asked again each frame (Host::ReplayScrub: the picture
// follows it, and the replay goes on from there at the release as it was before the press)
extern "C" void app_core_replay_click(uint32_t follow, int kind)
{
  APP_CORE_ENTRY;
  if (follow != 0xFFFFFFFFu)
    s_spec_click.follow = follow;
  if (kind >= 0)
    s_spec_click.kind = kind;
}
extern "C" void app_core_replay_scrub(uint32_t step) { APP_CORE_ENTRY; s_seek = step; }
namespace
{
void FillWatched(app_core_replay_view* v);   // the spectator controls' show (below)
}
extern "C" int app_core_replay(app_core_replay_view* v)
{
  APP_CORE_ENTRY;
  std::memset(v, 0, sizeof *v);
  if (!s_started || !Active() || s_o.play_file.empty() || app_frame_number() - s_bar_at > 1)
    return 0;
  v->first = s_bar.first, v->last = s_bar.last, v->played = s_bar.played, v->buffered = s_bar.buffered;
  v->standing = s_bar.standing, v->end_known = s_bar.end_known, v->heard = s_bar.heard;
  v->laps = std::min<u32>(s_bar.laps, 16);
  for (u32 i = 0; i < v->laps; ++i)
    v->lap_at[i] = s_bar.lap_at[i];
  v->go = s_timeline_go;
  FillWatched(v);
  return 1;
}
// A live race watched (a racer who has finished or is out and watches: spectator_frame.cpp LiveRole): the spectator
// controls' show as a playback's, with no bar. 1 while it was told this displayed frame or the one before.
extern "C" int app_core_watch(app_core_replay_view* v)
{
  APP_CORE_ENTRY;
  std::memset(v, 0, sizeof *v);
  // (render1-vk152) a watched race drawn as a view (the card, the strip, set aside by START) is no watch shown: no bar
  if (!s_started || !Active() || !s_o.play_file.empty() || s_watch_view)
    return 0;
  FillWatched(v);
  return v->spec_on;
}
namespace
{
void FillWatched(app_core_replay_view* v)
{
  const SpectatorShow& sp = s_spec;
  v->spec_on = sp.on && app_frame_number() - s_spec_at <= 1;
  if (!v->spec_on)
    return;
  v->view = sp.view, v->follow = sp.follow, v->how = sp.how, v->kind = sp.kind, v->kinds = sp.kinds;
  v->kind_chosen = sp.kind_chosen, v->lap = sp.lap, v->race_laps = sp.laps, v->racing = sp.racing;
  std::memcpy(v->machine, sp.card.machine, sizeof v->machine);
  v->machine[sizeof v->machine - 1] = 0;
  v->speed = sp.card.speed, v->card_lap = sp.card.lap, v->card_lap_ms = sp.card.lap_ms;
  v->count = std::min<u32>(sp.count, 30);
  for (u32 i = 0; i < v->count; ++i)
  {
    const SpectatorRow& r = sp.rows[i];
    app_core_replay_racer& o = v->rows[i];
    o.seat = r.seat, o.rank = r.rank, o.laps = r.laps, o.out = r.out, o.finished = r.finished, o.pickable = r.pickable;
    o.energy = r.energy, o.colour = r.colour, o.gap_kind = r.gap_kind, o.gap_ms = r.gap_ms, o.gap_laps = r.gap_laps;
    std::memcpy(o.name, r.name, sizeof o.name);
    o.name[sizeof o.name - 1] = 0;
  }
}
}  // namespace

// (a race prepared beside the shown game is not the menu's race yet: the shown game is still the demo)
extern "C" int app_core_menu_race(void) { APP_CORE_ENTRY; return MenuRace() && !s_beside ? 1 : 0; }
// the stat pack of the race the core runs, by its name: its match start's (setup.stats; none: "Stock", the disc's own
// stats), "" no race. The pause menu's STATS over a race of the lobby (app_pause.c): the lobby's pack, not the menu's.
namespace
{
std::string s_race_pack_now;
}
extern "C" const char* app_core_race_pack(void)
{
  APP_CORE_ENTRY;
  const boot::Match* m = MenuRace() ? boot::Get() : nullptr;
  s_race_pack_now = !m ? std::string() : m->stats && !m->stats->name.empty() ? m->stats->name : std::string("Stock");
  return s_race_pack_now.c_str();
}
extern "C" int app_core_seat_stock(int seat)
{
  APP_CORE_ENTRY;
  const boot::Match* m = Active() ? boot::Get() : nullptr;
  if (!m || seat < 0 || seat >= static_cast<int>(m->stock.size()) || m->stock[seat] < 1 || m->stock[seat] > 3)
    return 0;
  return m->stock[seat];
}
extern "C" int app_core_menu_race_done(void) { APP_CORE_ENTRY; return MenuRace() && !s_beside && s_race_stop_said ? 1 : 0; }
// The race stands for the core: its bar told this displayed frame or the one before (a practice tells it every frame)
// and not heard (ArenaHost::ReplayBar). A race of no bar (online, a playback without the scrubber, the demo) never stands.
extern "C" int app_core_race_stands(void)
{
  APP_CORE_ENTRY;
  if (s_started && Active() && s_link_lost)
    return 1;
  return s_started && Active() && !s_bar_heard && app_frame_number() - s_bar_at <= 1 ? 1 : 0;
}

// The pause menu's view of a practice (app_core.h app_core_practice): the core's bar as last told (this frame or the one
// before), whether it stands paused (net::PracticePaused: Start's pause, not the resume's countdown), the countdown's
// figure (the core's panel board: 3, 2, 1) and the save's place
extern "C" int app_core_practice(app_core_practice_view* v)
{
  APP_CORE_ENTRY;
  std::memset(v, 0, sizeof *v);
  // (before the race phase the practice tells an empty bar: first 0, nothing buffered)
  // (a playback's scrubber tells the same bar: it is the Replays page's, app_core_replay, never the pause menu's)
  if (!s_started || !Active() || !s_o.play_file.empty() || app_frame_number() - s_bar_at > 1 || s_bar.last <= s_bar.first ||
      (s_bar.first == 0 && s_bar.buffered == 0))
    return 0;
  v->first = s_bar.first, v->front = s_bar.buffered, v->shown = s_bar.played;
  v->paused = net::PracticePaused() ? 1 : 0;
  v->heard = s_bar.heard ? 1 : 0;
  v->held = s_bar.held ? 1 : 0;
  const panel::Board& board = panel::TheBoard();
  v->figure = board.Now() == panel::Shows::Countdown ? board.figure.load() : 0;
  v->saves = board.saves.load(), v->saved_along = board.saved_along.load();
  v->can_save = s_bar.saves ? 1 : 0;
  v->save = s_bar.save;
  return 1;
}
extern "C" void app_core_practice_seek(uint32_t step) { APP_CORE_ENTRY; s_seek = step; }
// the results' clock (app_core.h app_core_results_clock): the core's net::ResultsClock, a race of this program's only
extern "C" int app_core_results_clock(int32_t* left_ms, int32_t* total_ms)
{
  APP_CORE_ENTRY;
  std::int32_t left = 0, total = 0;
  if (!s_started || !Active() || !net::ResultsClock(&left, &total))
    return 0;
  if (left_ms)
    *left_ms = left;
  if (total_ms)
    *total_ms = total;
  return 1;
}
// the pause menu's QUIT in a practice from a launch file: the program ends at its next step site, as at the core's stop
extern "C" void app_core_ask_stop(void) { APP_CORE_ENTRY; s_stop_asked = 1; }
extern "C" void app_core_practice_resume(int now) { APP_CORE_ENTRY; s_ask = now ? PracticeResumeNow : PracticeResume; }

extern "C" void app_core_custom_entry(uint8_t* entry, const uint32_t parts[3], uint32_t pilot, const uint32_t colours[3])
{
  APP_CORE_ENTRY;
  fzgx::boot::CustomEntry(entry, {parts[0], parts[1], parts[2]}, pilot, {colours[0], colours[1], colours[2]});
}

// The native Garage's one car (menu_garage.c: its stand and the live swap), painted as the race paints a racer's
// copy (fzgx::paint FindCarCopy, PaintCarCopy). app_core_car_copy: where the machine's texture copy stands in guest
// memory [from, from + size) (*at, the set: 1 main, 0 opponent, its variant 0-3); 0 found. app_core_car_paint: that
// copy painted with rgb (RRGGBB00), or stock file `stock` (0-3) in its place; 0 done. The machine's two sets are read
// from the disc once and kept for the next call.
namespace
{
int s_set_machine = -1;
std::array<std::vector<uint8_t>, 4> s_set_main, s_set_opponent;
bool CarSets(int machine)
{
  if (machine == s_set_machine)
    return true;
  s_set_machine = -1;
  if (!fzgx::paint::ReadMachineSets(machine, &s_set_main, &s_set_opponent))
    return false;
  s_set_machine = machine;
  return true;
}
}  // namespace

extern "C" int app_core_car_copy(uint32_t from, uint32_t size, int machine, uint32_t* at, int* main, int* variant)
{
  APP_CORE_ENTRY;
  if (!CarSets(machine))
    return -1;
  const auto c = fzgx::paint::FindCarCopy(ppc_mem_bias + from, size, s_set_main, s_set_opponent);
  if (!c)
    return -1;
  *at = from + c->at, *main = c->main ? 1 : 0, *variant = c->variant;
  return 0;
}

extern "C" int app_core_car_paint(uint32_t at, int machine, int main, int variant, uint32_t rgb, int stock)
{
  APP_CORE_ENTRY;
  if (!CarSets(machine))
    return -1;
  const auto& set = main ? s_set_main : s_set_opponent;
  const std::optional<fzgx::paint::Rgb> colour =
      stock >= 0 ? std::nullopt : std::optional<fzgx::paint::Rgb>(fzgx::paint::Rgb{u8(rgb >> 24), uint8_t(rgb >> 16), uint8_t(rgb >> 8)});
  if (!fzgx::paint::PaintCarCopy(ppc_mem_bias + at, set, variant, colour, stock))
    return -1;
  gfx_mem_written(at, static_cast<uint32_t>(set[variant].size()));
  return 0;
}

// A stock machine's four colours as swatches (fzgx::paint StockSwatches, the launcher's: from its opponent set, as
// Launcher.Core DiscArt.StockSwatches), RRGGBB00 each into out[4]; 0 done, -1 none. Made once a machine and kept.
//
// All 41 are made at the program's start on a thread of their own (app_core_swatches_begin, ~10 ms each: a machine's
// texture files read and its paint found), so the game's thread only ever copies four words: no lock. Before, a race's
// start made its seats' on a thread under one mutex and the core's SetupColours, asking on the game's thread at the
// course's start, sat behind it (167-317 ms with no picture at a session's first race; the Garage's first look at a
// machine made its own on the game's thread). A machine's state goes 0 (not made) -> 2 (being made, by whoever claimed
// it) -> 1 (made) or -1 (none). An ask before the start's thread has reached a machine (the program's first half
// second: a launch file's race) makes that one itself, or waits for the one read under way: never for the rest.
namespace
{
std::array<std::atomic<int>, 41> s_swatch_state{};
std::array<std::array<uint32_t, 4>, 41> s_swatch{};

// the machine claimed (0 -> 2) is made here; 1 when this call made it
bool SwatchMake(int machine)
{
  int not_made = 0;
  if (!s_swatch_state[machine].compare_exchange_strong(not_made, 2))
    return false;
  std::array<std::vector<uint8_t>, 4> main, opponent;
  const auto sw = fzgx::paint::ReadMachineSets(machine, &main, &opponent) ? fzgx::paint::StockSwatches(opponent) : std::nullopt;
  for (int k = 0; sw && k < 4; ++k)
    s_swatch[machine][k] = uint32_t((*sw)[k].r) << 24 | uint32_t((*sw)[k].g) << 16 | uint32_t((*sw)[k].b) << 8;
  s_swatch_state[machine].store(sw ? 1 : -1, std::memory_order_release);
  return true;
}
}  // namespace

extern "C" void app_core_swatches_begin(void)
{
  APP_CORE_ENTRY;
  std::thread([] {
    t_read_here = true;
    const auto t0 = std::chrono::steady_clock::now();
    int made = 0;
    for (int m = 0; m < 41; ++m)
      made += SwatchMake(m);
    int have = 0;
    for (int m = 0; m < 41; ++m)
      have += s_swatch_state[m].load() == 1;
    std::fprintf(stderr, "piconet-native: the machines' colours: %d of 41 machines have theirs (%d made here in %.1f ms, on their own thread)\n",
                 have, made, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  }).detach();
}

extern "C" int app_core_machine_swatches(int machine, uint32_t out[4])
{
  if (machine < 0 || machine >= 41)
    return -1;
  int state = s_swatch_state[machine].load(std::memory_order_acquire);
  // made (or none): four words copied, no lock, from any thread. Only the program's first moments enter the core
  // below, so no thread that runs while the game's thread holds the core lock and waits for it (the replay's front
  // edge: scrub_front.cpp "The lock order") can wait here
  if (state == 1 || state == -1)
  {
    if (state < 0)
      return -1;
    std::memcpy(out, s_swatch[machine].data(), sizeof(uint32_t) * 4);
    return 0;
  }
  APP_CORE_ENTRY;
  state = s_swatch_state[machine].load(std::memory_order_acquire);
  if (state == 0 || state == 2)
  {
    // (the program's first moments only: this machine's own read, the caller's or the start's thread's under way)
    const double t0 = app_seam_now();
    SwatchMake(machine);
    while ((state = s_swatch_state[machine].load(std::memory_order_acquire)) == 2)
      std::this_thread::yield();
    app_seam_waited("a machine's colours not made yet", app_seam_now() - t0);
  }
  if (state < 0)
    return -1;
  std::memcpy(out, s_swatch[machine].data(), sizeof(uint32_t) * 4);
  return 0;
}

// The Garage's saved builds (app_core.h app_core_build), read with the core's JSON reader
extern "C" int app_core_garage_builds(const char* path, app_core_build* out, int max)
{
  APP_CORE_ENTRY;
  std::FILE* f = std::fopen(path, "rb");
  if (!f)
    return -1;
  std::string text;
  char buf[1 << 14];
  for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;)
    text.append(buf, n);
  std::fclose(f);
  picojson::value v;
  if (!app_json::Parseable(text) || !picojson::parse(v, text).empty() || !v.is<picojson::array>())
    return -1;
  const auto number = [](const picojson::object& o, const char* key, double fallback) {
    const auto it = o.find(key);
    return it != o.end() && it->second.is<double>() ? it->second.get<double>() : fallback;
  };
  int count = 0;
  for (const picojson::value& e : v.get<picojson::array>())
  {
    if (!e.is<picojson::object>())
      continue;
    const picojson::object& o = e.get<picojson::object>();
    if (count < max)
    {
      app_core_build& b = out[count];
      b = app_core_build{};
      const auto name = o.find("name");
      if (name != o.end() && name->second.is<std::string>())
        std::snprintf(b.name, sizeof b.name, "%s", name->second.get<std::string>().c_str());
      b.setting = static_cast<int>(number(o, "setting", -1));
      b.machine = static_cast<int>(number(o, "machine", -1));
      b.stock_colour = -2;
      const auto custom = o.find("custom");
      if (custom != o.end() && custom->second.is<picojson::object>())
      {
        const picojson::object& c = custom->second.get<picojson::object>();
        b.custom = 1;
        b.part[0] = static_cast<int>(number(c, "body", -1));
        b.part[1] = static_cast<int>(number(c, "cockpit", -1));
        b.part[2] = static_cast<int>(number(c, "booster", -1));
        b.pilot = static_cast<int>(number(c, "pilot", -1));
        const auto colours = c.find("colors");
        if (colours != c.end() && colours->second.is<picojson::array>())
        {
          const picojson::array& a = colours->second.get<picojson::array>();
          for (size_t k = 0; k < 3 && k < a.size(); ++k)
            b.word[k] = a[k].is<double>() ? static_cast<uint32_t>(a[k].get<double>()) : 0;
        }
      }
      else if (const auto stock = o.find("stockColor"); stock != o.end() && stock->second.is<double>())
        b.stock_colour = static_cast<int>(stock->second.get<double>());
      else if (const auto colour = o.find("color"); colour != o.end() && colour->second.is<picojson::object>())
      {
        const picojson::object& c = colour->second.get<picojson::object>();
        const auto shade = [&](const char* k) { return static_cast<uint32_t>(std::clamp(number(c, k, 0), 0.0, 255.0)); };
        b.stock_colour = -1, b.stock_rgb = shade("r") << 24 | shade("g") << 16 | shade("b") << 8;
      }
      else if (const auto old = o.find("colour"); old != o.end() && old->second.is<double>())
        b.stock_colour = static_cast<int>(old->second.get<double>());   // (the first Garage's saves, 2026-11-14)
    }
    ++count;
  }
  return count;
}

// The pointer's rest over the picture: the recomp's window rule (fzgx::strip::Pointer, frame.cpp OnPointer), a
// press bringing it back as a move does
extern "C" int app_core_pointer_rest(int x, int y, int over_picture, uint32_t now_ms, int pressed)
{
  APP_CORE_ENTRY;
  static fzgx::strip::Pointer pointer;
  if (pressed)
    pointer = {};
  return pointer.At(x, y, over_picture != 0, now_ms) ? 1 : 0;
}

// where a plate of ours over a race sits clear of the game's race HUD (app_core.h; the core's HudClearTop)
extern "C" float app_core_hud_clear(float half_width, float height, float from)
{
  APP_CORE_ENTRY;
  return fzgx::HudClearTop(half_width, height, from);
}

// The shown race's racers for the driver's `state` (app_core.h app_core_race_facts_of): the core's own readers (the
// status board's and a replay's results', board_race.cpp, replay.cpp) over the shown race's memory and window, as the
// demo's rewind reads the shown window (InShownWindow). Read only: a Guest over the shown bytes, nothing written.
extern "C" int app_core_race_facts_of(int seat, app_core_race_facts* out)
{
  APP_CORE_ENTRY;
  std::memset(out, 0, sizeof *out);
  out->seat = -1;
  ModData shown(ppc_mem_bias + layout::WINDOW);
  Guest g(s_host, shown);
  const u32 module = g.Read32(net::MODULE_POINTER);
  const u32 machines = module ? g.Read32(module + net::MACHINES) : 0;
  const u32 count = module ? std::min<u32>(g.Read8(module + net::MACHINE_COUNT), 30) : 0;
  if (machines == 0 || count == 0)
    return 0;
  out->machines = count;
  for (u32 i = 0; i < count; ++i)
    out->racers += net::ReadRacer(g, machines, i).has_value();
  // -1 the player's own seat (the seat routines' stand-in seat, SLOT + 4: what net::ViewedRacer and OwnSeat fall back
  // to), -2 the racer the picture follows (net::ViewedRacer)
  const u32 who = seat >= 0 ? static_cast<u32>(seat) : seat == -2 ? net::ViewedRacer(g) : g.Read32(layout::SLOT + 4);
  if (who >= count)
    return 0;
  const std::optional<net::RacerRecord> r = net::ReadRacer(g, machines, who);
  if (!r)
    return 0;
  const auto f = [&](u32 at) {
    const float v = std::bit_cast<float>(g.Read32(at));
    return std::isfinite(v) ? v : 0.0f;
  };
  out->seat = static_cast<int32_t>(who);
  out->place = r->rank + 1u;
  out->laps_done = r->laps;
  out->finished = r->finished;
  out->out = net::out_test::Out(g, module, r->block);
  out->speed = f(r->block + game::MACHINE_SPEED);
  out->x = f(r->block + game::MACHINE_POSITION_X);
  out->y = f(r->block + game::MACHINE_POSITION_Y);
  out->z = f(r->block + game::MACHINE_POSITION_Z);
  out->distance = f(r->progress + game::PROGRESS_DISTANCE);
  return 1;
}

// THE SEAT CHECK's other side (render1-vk142, app_step.c app_seat_check_frame): the core's own answer for the racer the
// picture follows (net::ViewedRacer: the spectator's controls' follow, the image's spectating, the stand-in seat) over the
// shown race's memory, held against the one answer (sim_image.h sim_seat_view). Only for the core's race shown (its session
// is that race's); -2 otherwise. Read only
extern "C" int app_core_seat_twin(void)
{
  APP_CORE_ENTRY;
  if (!s_started || !Active() || !MenuRace() || s_beside || app_race_background)
    return -2;
  ModData shown(ppc_mem_bias + layout::WINDOW);
  Guest g(s_host, shown);
  const u32 s = net::ViewedRacer(g);
  return s < 30 ? static_cast<int>(s) : -1;
}

#include "app_minimap.inc"
// the Replays page's list (menu/menu_replays.h): the launcher's ReplayFile, ReplayWords, ReplayDates and ReplayIndex
#include "app_replays_list.inc"
