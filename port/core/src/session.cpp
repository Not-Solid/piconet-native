// The relay session from its start to its end: joining, the start gate, the hook before every step (RunSession),
// the wait for official frames, and what the rest of the core calls (Run, Shutdown).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net_internal.h"
#include "rivals.h"

#include "fzgx/panel.h"
#include "board_net.h"
#include "host_timers.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace fzgx::net
{
using namespace std::chrono_literals;

std::unique_ptr<Session> s_session;
bool s_config_failed = false;

// How long the relay of a running race has said nothing (any packet of its own: relay_wire.cpp Handle), or zero.
static Clock::duration Silence(const Session& s)
{
  if (s.phase != Phase::Running || s.playback || s.practice || s.relay_end != NEVER || s.last_heard == Clock::time_point{})
    return Clock::duration::zero();
  return Clock::now() - s.last_heard;
}

// The relay heard nothing from (net_internal.h RELAY_LOST_TOLD, RELAY_LOST_END): the host told, its count, and at the
// count's end the race left as the window's stop leaves it (Host::RequestStop; kept for a rejoin while its racer raced:
// LeftWhileRacing). The game goes on asking for its seat (AskForTheSeatAgain) until it stops, and a relay heard again
// in time takes the race on where it stood, every step on its official row as before.
void WatchTheRelay(Session& s)
{
  using std::chrono::duration_cast;
  using std::chrono::milliseconds;
  const Clock::duration silent = Silence(s);
  if (silent < RELAY_LOST_TOLD || s.exit_sent)
  {
    if (s.link_lost && silent < RELAY_LOST_TOLD)
    {
      s.link_lost = false;
      Notice("fzgx: the relay is heard again (the race at step {}, its official frames {})", s.frontier,
             s.official.size());
      TheHost().RaceLinkSaid(RaceLink{});
    }
    return;
  }
  const auto silent_ms = static_cast<u32>(duration_cast<milliseconds>(silent).count());
  // (the count to the end that leaves the race: RESULTS_LOST once it is settled, as WaitFor and StandsForTheRelay
  // leave it; the count told on the results was RELAY_LOST_END's, "8" when the results were left at 2 s)
  const Clock::duration end = s.settled ? std::chrono::duration_cast<Clock::duration>(RESULTS_LOST)
                                        : std::chrono::duration_cast<Clock::duration>(RELAY_LOST_END);
  const auto end_ms = static_cast<u32>(duration_cast<milliseconds>(end).count());
  const u32 left_ms = silent_ms < end_ms ? end_ms - silent_ms : 0;
  const u32 left_s = (left_ms + 999) / 1000;
  if (!s.link_lost)
  {
    s.link_lost = true;
    Notice("fzgx: nothing from the relay for {} ms: the race's connection is lost; the race stands, asking for its "
           "seat again, and is left in {} s if nothing comes",
           silent_ms, left_s);
  }
  else if (left_s == s.link_told_s && !(left_ms == 0 && !s.link_left))
    return;
  s.link_told_s = left_s;
  const bool leave = left_ms == 0 && !s.link_left;
  if (leave)
  {
    s.link_left = true;
    Notice("fzgx: nothing from the relay for {} s: the race is left (as the window's stop leaves it){}",
           end_ms / 1000, s.settled ? "; its results were up" : "");
  }
  TheHost().RaceLinkSaid(RaceLink{.lost = true, .left = s.link_left, .silent_ms = silent_ms, .left_ms = left_ms});
  if (leave)
  {
    s.leaving = true;  // (its next frame that stands leaves: frame.cpp NormalStep; a hand-back needs frames that run)
    TheHost().RequestStop();
  }
}

bool FrameStands()
{
  return s_session && s_session->stands;
}

bool RelayFrameHere(Guest& g)
{
  if (!s_session)
    return true;
  Session& s = *s_session;
  const u32 step = g.Read32(STEP);
  if (s.playback || step + 1 > s.relay_end || s.phase != Phase::Running)
    return true;
  SendInputBeforeRunAhead(g, s, step);
  Drain(s);
  const auto now = Clock::now();
  if (s.official.size() >= step + 1)
  {
    s.outside_since = {};
    return true;
  }
  // (render1-vk160) not yet: the host waits on outside the core, unbounded (a frame of its host stands no step: a
  // stand there ran its step on no row of its own); meanwhile the relay is watched as WaitFor's loop watches it (the
  // seat asked for again, its silence told, the inputs sent again), and a relay lost for good, a race handed back or a
  // wait past REJOIN_WAIT goes on to the hook, which ends the race as a wait there would
  if (s.outside_since == Clock::time_point{})
    s.outside_since = now;
  AskForTheSeatAgain(s);
  WatchTheRelay(s);
  if (now - s.last_input > 50ms)
    SendInputs(s);
  const Clock::duration silent = Silence(s);
  return s.leaving || silent >= RELAY_LOST_END || (s.settled && silent >= RESULTS_LOST) || now - s.outside_since > REJOIN_WAIT;
}

bool StandsForTheRelay(Session& s, u32 step)
{
  const auto now = Clock::now();
  const Clock::duration silent = Silence(s);
  if (s.stood_since == Clock::time_point{})
    s.stood_since = now;
  const auto most = s.phase == Phase::Running ? std::chrono::duration_cast<Clock::duration>(REJOIN_WAIT)
                                              : std::chrono::duration_cast<Clock::duration>(15s);
  if (s.leaving || silent >= RELAY_LOST_END || (s.settled && silent >= RESULTS_LOST) || now - s.stood_since > most)
  {
    if (s.leaving)
    {
      Notice("fzgx: step {}: the race is handed back while it stands for its relay: it leaves here", step);
      s.link_left = true;
    }
    s.stood_since = {};
    return false;
  }
  s.stands = true;
  s.stand_step = step;
  if (s.stood++ % 600 == 0)
    Notice("fzgx: step {}: a lockstep frame's official frame is not here (the newest {}, nothing from the relay for {} "
           "ms): the frame stands, its step not run, drawn ({} stood so)",
           step, s.official.size(),
           std::chrono::duration_cast<std::chrono::milliseconds>(now - s.last_heard).count(), s.stood);
  return true;
}

void RaceHandedBack()
{
  if (s_session && !s_session->leaving)
    s_session->leaving = true;
  if (s_session)
    s_session->handed_back = true;
  PlayerLeft();
}

void PlayerLeft()
{
  if (s_session)
    s_session->leave_told = true;
}

// THE RECORDING's END (render1-vk167; recording-not-equal.md): a recording covers its race and its results and ends at
// the step its player leaves, here, whichever way out it is (each says so):
// - the results left (LeaveTheResults: the player's A, or the one pressed in time for them);
// - the race's end the relay said (frame.cpp EndAtTheRelaysEnd), a desync, the relay's "over" to a game started again
//   or to a spectator whose race it dropped (relay_wire.cpp);
// - the race left for a relay heard nothing from, or failed (Fail);
// - the host's way out (PlayerLeft, RaceHandedBack: QUIT, LEAVE RACE, B over a watch, the lobby stopping the race or
//   moving on, a kick, the lobby closed, the race over handed back), taken at the next hook;
// - the game's stop (Shutdown: its window closed, the program's end).
// What a game runs after its player left is the way back to the menu (a second race booting beside, our camera in the
// game's record, the scene load holding the HUD, the machine change): none of it is the race, and a playback does none
// of it. So the recording takes the final steps below the leave, the results (when taken) after them, and no more: the
// file is closed there and made compact. Once a session.
void PlayerLeaves(Session& s, u32 step, const char* why)
{
  if (s.left_why != nullptr)
    return;
  s.left_why = why;
  s.left_step = step;
  if (s.playback)
    return;
  if (s.practice)
    PracticeLeaves(s);
  if (!s.recorder.IsOpen())
    return;
  const u32 rows = s.recorder.Recorded();
  s.recorder.End();
  Notice("fzgx: the recording ends where its player leaves ({}): {} steps recorded{}, the leave at step {}", why, rows,
         rows > 0 ? std::format(" (the last {})", rows - 1) : std::string(), step);
}

// A running race handed back (RaceHandedBack: the program's hand-back, the frame rule's fade and the title request,
// runs in the game's own frames from here) is left at the next hook, as a failed session leaves (Fail, without its
// error or the lost link): no more of the relay's steps, no rollback. A rollback put the hand-back back each frame
// (the fade, fn_1_4A00 on the game manager at .bss 0x5100, moves in the presentation, a displayed frame's work: a
// restore takes it back and a step run again does not redo it; holding the frame rule R+0xA8 through the restores was
// not enough), so with a rollback nearly every frame (33 ms from the relay) the race never handed back and went on
// under the player, no menu, until the window closed (the owner's LEAVE RACE, 2026-11-18). The phase stays Running: a
// racer's race is kept for a rejoin at the game's stop (LeftWhileRacing, EXIT_LEFT_RACING), as before.
static bool LeaveHandedBack(Session& s, u32 step)
{
  if (s.left_here)
    return true;
  if (!s.handed_back || s.phase != Phase::Running || s.playback || s.practice || s.settled || s.exit_sent)
    return false;
  s.left_here = true;
  Notice("fzgx: step {}: the race is handed back: the game leaves it here (no step of the relay's, no rollback "
         "after: the hand-back runs in the game's own frames){}",
         step, LeftWhileRacing(s) ? "; kept for a rejoin while its racer races" : "");
  freeze::ThePulse().racing = false;  // (its frames are no longer the race's, as a failed session's)
  s.rollback.Stop();
  return true;
}

Waited WaitFor(Session& s, u32 count, bool hold, bool front)
{
  // (a running race waits longer: the game asks for its seat again meanwhile; a relay heard nothing from ends the wait
  // at RELAY_LOST_END, and a settled race's at RESULTS_LOST)
  const auto deadline = Clock::now() + (s.phase == Phase::Running ? std::chrono::duration_cast<Clock::duration>(REJOIN_WAIT)
                                                                  : std::chrono::duration_cast<Clock::duration>(15s));
  // (for the freeze report: a frame held here is the core's own wait, said so; written only when it does wait)
  std::atomic<bool>& waits = freeze::ThePulse().waits_for_relay;
  bool drained = false;
  while ((front ? RunAheadFront(s) : s.official.size()) < count)
  {
    // frames past the race's end the relay said never come (relay_wire.cpp TakeTheRelaysEnd): the caller ends the
    // race there (frame.cpp EndAtTheRelaysEnd)
    if (count > s.relay_end)
    {
      waits.store(false, std::memory_order_relaxed);
      return Waited::Never;
    }
    // A race's frame that can stand waits only while the relay's official packets bring new frames (the owner: the
    // program never stops drawing): once none did for STALL_AFTER, what came since is taken, and the frame is held (a
    // race's frame with its undo log: NormalStep) or stands (lockstep: LockstepFrame; the frame that settles the
    // race: BeginRollbackFrame) when its frames are still not here. While they come the wait is the one it always
    // was: a late relay's frames are waited for, the frame then runs as before. A relay that answers but closes no
    // new frame (resending its last ones, as while it waits on a seat gone silent) is not waited for: counted by any
    // packet, it held the frame 1.2 s at the start barrier under load and 2.1 s on the results (netwait2 b-mid3,
    // b-mid1).
    // (a host whose race may not wait here, Host::WaitsForTheRelay, and a game that watches: a spectator, or a racer's
    // game watching behind live, whose frames are nobody's to wait for and whose frame stands or is held instead
    // (render1-vk160: a watched race's frame waited 7-19 ms here every frame, the game thread paced by the relay's
    // packets, and up to STALL_AFTER when the relay held one): the packets that came are taken once, then as late)
    if (hold && (Clock::now() - s.last_new_official >= STALL_AFTER || !TheHost().WaitsForTheRelay() || s.watcher ||
                 s.watch == Watch::Behind))
    {
      if (!drained)
      {
        drained = true;
        Drain(s);
        continue;
      }
      if (waits.load(std::memory_order_relaxed))
        waits.store(false, std::memory_order_relaxed);
      return Waited::Late;
    }
    if (!waits.exchange(true, std::memory_order_relaxed))
      board::Waits();  // (the launcher's status board says it is a wait: no game frame begins meanwhile)
    const Clock::duration silent = Silence(s);
    if (Clock::now() > deadline || silent >= RELAY_LOST_END || (s.settled && silent >= RESULTS_LOST))
    {
      waits.store(false, std::memory_order_relaxed);
      return Waited::Late;
    }
    std::this_thread::sleep_for(500us);
    Drain(s);
    AskForTheSeatAgain(s);
    WatchTheRelay(s);
    if (Clock::now() - s.last_input > 50ms)
      SendInputs(s);
  }
  if (waits.load(std::memory_order_relaxed))
    waits.store(false, std::memory_order_relaxed);
  return Waited::Here;
}

void Fail(Guest& g, Session& s, u32 step)
{
  const Clock::duration silent = Silence(s);
  if (silent >= RESULTS_LOST)
    s.link_left = true;  // (the relay gone: kept for a rejoin while the racer raced, as a race left by the count)
  if (s.settled)
    Error("fzgx: no official inputs for step {} in time after the race (nothing from the relay for {} ms); leaving the "
          "race's results",
          step, std::chrono::duration_cast<std::chrono::milliseconds>(silent).count());
  else
    Error("fzgx: no official inputs for step {} in time; leaving the race", step);
  g.Write32(FAILED, 1);
  s.phase = Phase::Failed;
  PlayerLeaves(s, step, s.link_left ? "the race left for its relay" : "no official inputs in time");
  freeze::ThePulse().racing = false;  // the game leaves the race: its frames are no longer watched
  // and no restore follows: the undo log ends here, so that nothing is told "a rollback keeps this memory"
  // (fzgx::UnderRollback) for the rest of a process that has left its race
  s.rollback.Stop();
  // and the game stops as the window's stop stops it: never a race of its own with no end (the menu's race hands back)
  if (s.link_lost || s.link_left)
    TheHost().RaceLinkSaid(RaceLink{.lost = true, .left = true});
  TheHost().RequestStop();
}

namespace
{
bool Start(Guest& g)
{
  // The image's word that its race-over test said "over" is a race's before this one, if the process ran one and
  // the data window was not cleared since (Init clears it): left set, no step of this race would be predicted
  // (frame.cpp, KindOfFrame), and the whole race would run in lockstep.
  g.Write32(END_OVER, 0);
  if (const std::string play = TheOptions().play_file; !play.empty())
  {
    if (!StartPlayback(g, play))
    {
      s_config_failed = true;
      return false;
    }
    return true;
  }
  if (TheOptions().practice)
  {
    if (StartPractice(g))
      return true;
    s_config_failed = true;
    return false;
  }
  const Debug& debug = TheOptions().debug;
  std::string config = debug.relay;
  // a race from a launch file's match: the relay comes from it
  if (const auto relay = boot::GetRelay())
    config = std::format("{}:{}:{:x}", relay->host, relay->port, relay->token);
  const auto parts = SplitString(config, ':');
  u64 token = 0;
  unsigned short port = 0;
  const u32 lag = debug.lag_ms;
  std::optional<Endpoint> address;
  if (parts.size() == 3 && TryParse(parts[1], &port) && TryParse(parts[2], &token, 16))
    address = Udp::Resolve(parts[0], port);
  if (!address || token == 0)
  {
    Error("fzgx: the relay must be host:port:token(hex), got \"{}\"", config);
    s_config_failed = true;
    return false;
  }
  auto s = std::make_unique<Session>();
  s->relay = *address;
  s->token = token;
  s->key = RelayKey(token);
  s->lag_ms = lag;
  if (!s->socket.Open())
  {
    Error("fzgx: no UDP socket");
    s_config_failed = true;
    return false;
  }
  s->delay = g.Read32(SEAT_SLOT + 44);
  s->held = panel::TheBoard().until_live.load(std::memory_order_relaxed);
  g.Write32(SESSION, 1);
  g.Write32(GATE_ON, 1);
  s->autopilot = debug.autopilot;
  s->jitter_ms = debug.jitter_ms;
  s->jitter_state ^= static_cast<u32>(token);
  if (s->jitter_state == 0)
    s->jitter_state = 1;
  OpenWorkLog(*s);
  OpenHitLog(*s);
  OpenTrace(*s);
  s->normal_speed = TheHost().EmulationSpeed();
  s->normal_clock = TheHost().CpuClock();
  if (const std::string path = ReplayToWrite(*s, TheOptions().replay_file); !path.empty())
  {
    // recording: after the header and the frame preamble (written here for a race from a match, else by the
    // launcher); a game started again records beside the crashed game's replay until it is given the race
    if (boot::IsActive() && !boot::StartReplay(path))
      Error("fzgx: cannot start the replay {}", path);
    if (!s->recorder.Open(path))
      Error("fzgx: cannot record the replay to {}", path);
  }
  Notice("fzgx: network session with relay {}:{}, input delay {}, test lag {} ms{}",
                 parts[0], port, s->delay, lag,
                 s->jitter_ms ? std::format(" and up to {} ms more for each packet", s->jitter_ms) : std::string());
  s_session = std::move(s);
  return true;
}

// The game holds at the start gate, joined, and the relay has not said go: the panel says so once the wait is long
// enough to read (fzgx/panel.h). The game draws nothing here, so the host is told to present the panel itself: when
// it comes up, and twice a second after (a window that was resized meanwhile is drawn again). No count of ready
// players: the relay tells a game none.
void ShowTheWait(Session& s, Clock::time_point now)
{
  if (s.held)
    return;  // (a game started again: LOADING stays up, and the go comes at once)
  if (s.gate_since == Clock::time_point{})
    s.gate_since = now;
  const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(now - s.gate_since).count();
  panel::Board& board = panel::TheBoard();
  if (panel::AtGate(board, static_cast<u32>(waited), 0, 0) ||
      (board.Now() == panel::Shows::Waiting && now - s.panel_told > 500ms))
  {
    s.panel_told = now;
    TheHost().PanelChanged();
  }
}

// The relay said go and the game holds at the start gate: the race runs by steps from here.
void TakeTheGo(Guest& g, Session& s)
{
  // the panel is down from here: the countdown's first picture is the next one the game draws. Not in a replay
  // held to the race (a playback with its scrubber): its countdown runs unseen, unpaced and silent, and the race's
  // first step takes the panel down (scrub.cpp, Fork). A live race is never held (it has no replay file).
  // A game started again into its race keeps LOADING up while it catches up (rejoin.cpp); when the relay says the
  // seat is not away (its race had not gone yet), the panel comes down here as in any race.
  panel::Board& board = panel::TheBoard();
  if (s.held && !s.returning)
  {
    s.held = false;
    panel::Live(board);
  }
  if (!board.until_race.load(std::memory_order_relaxed) && !board.until_live.load(std::memory_order_relaxed))
  {
    panel::Down(panel::TheBoard());
    TheHost().LoadPace(false);  // (long done, at the course's first frame: nothing is lifted past a go)
  }
  // A race with a stat pack starts only on that pack: the game's car data holds it (stat_pack.cpp). Otherwise this
  // game would race another race than the others: it stops here instead.
  if (const std::optional<std::string> refused = boot::StatsRefusal(g))
  {
    Error("fzgx: stat pack: {}: the race is refused; stopping", *refused);
    g.Write32(FAILED, 1);
    s.phase = Phase::Failed;
    TheHost().RequestStop();
    return;
  }
  s.recorder.WriteLineup(g);
  // a replay plays as the race: watched through the game's own camera, the recorder's at first. Control block
  // +0xA38 says so to the image (the step's spectator routines read it: a replay's watcher is no racer who races
  // again). The racer watched is chosen by the spectator controls alone (spectator_frame.cpp: the D-pad's right and
  // left once a displayed frame, a click), which write the stand-in seat the camera and the HUD follow. The image's
  // own D-pad switch of that seat (standin.py, which this word also turned on) acted beside them, inside every
  // step: the native program's routine leaves it out (port/native/sim/sim_seat.c says what it did).
  if (s.playback)
  {
    s.as_race = true;
    g.Write32(CONTROL + 0xA38, 1);
  }
  s.last_official = s.last_new_official = s.last_heard = Clock::now();
  g.Write32(STEP, 0);
  g.Write32(RUNNING, 1);
  g.Write32(GO, 1);
  s.phase = Phase::Running;
  freeze::ThePulse().countdown = true;
  freeze::ThePulse().racing = true;  // from here a game that stands still says so (fzgx/freeze.h)
  // the game's own clock, for the tests that give two games different ones: the system time the game's OS set
  // from the real-time clock when it booted (0x800030D8, 64 bits, in ticks of the time base)
  Notice("fzgx: go (this game's system time at boot: {:08x}{:08x})", g.Read32(game::BOOT_TIME),
         g.Read32(game::BOOT_TIME + 4));
}

}  // namespace

// The results screens' state (u8, fn_1_14A028's block): 0 the race's own results page, 7 every racer's (A leaves it),
// 8 leaving (netframe.py +0xA30).
constexpr u32 RESULTS_STATE = BSS + 0x8E51D;
// The rule word (.bss 0x3C30) and its results bit: GameResultCtrl (fn_1_14A028) runs the pages only while it is set.
constexpr u32 RULES = BSS + 0x3C30, RULE_RESULTS = 0x1000;

// The step from which the player's next A leaves the results: the first in the results phase (0x2A) whose results
// state is 7, every racer's page. Before it the game takes the leave press at no step (the race's own page goes to
// every racer's page on an A, once its countdown has run out), so one race's games leave at steps as far apart as
// their players' pages open, by their standings. The gates time each game's leave from this line (judge_race.py).
void SayResultsLeavable(Guest& g, Session& s)
{
  if (s.leavable_said || s.exit_sent)
    return;
  const u32 module = g.Read32(MODULE_POINTER);
  if (module == 0 || g.Read16(module + PHASE) != 0x2A || g.Read8(module + RESULTS_STATE) != 7)
    return;
  s.leavable_said = true;
  s.leavable_at = Clock::now();
  Notice("fzgx: the results can be left from step {} (every racer's page)", g.Read32(STEP));
}

// The player leaves the results: the image asked for it (+0xA30, the results state reached 8 after A on every
// racer's page). Stops the game once, as the window's stop button does.
static void LeaveTheResults(Guest& g, Session& s, const char* why)
{
  s.exit_sent = true;
  Notice("fzgx: {}; stopping", why);
  PlayerLeaves(s, g.Read32(STEP), "the results left");
  ReportResultsPictures(g, "leaving the results");
  TheHost().RequestStop();
}

// A racer's game leaves the results by itself RESULTS_LEAVE after every racer's page opened (the owner,
// 28 October): as if the player pressed A there. The A is pressed through the image (+0xA34: A on port 0 for one
// frame, the press the HUD pass already gives a racer still racing when the results begin), not by a stop from
// here: the game's own results then take the step a player's A takes (state 8, where the image asks to leave), so
// the leave is the player's in everything, its log line, its results pictures and its exit code included. Should
// the game not take the press (it never did in a test), the stop follows RESULTS_LEAVE_GRACE later, by the same
// lines. The wall clock is enough: leaving is this game's own and changes nothing another game computes. Only a
// racer: a playback and a practice have no results to wait on, and a spectator stops when the relay drops the
// race (relay_wire.cpp TakeJoinedAgain).
void LeaveTheResultsInTime(Guest& g, Session& s)
{
  if (!s.leavable_said || s.exit_sent || s.watcher || s.playback || s.practice)
    return;
  const auto waited = Clock::now() - s.leavable_at;
  if (waited < RESULTS_LEAVE)
    return;
  if (!s.leave_pressed)
  {
    s.leave_pressed = true;
    Notice("fzgx: every racer's page stood {} s: A pressed for the player", RESULTS_LEAVE.count());
    g.Write32(PRESS_A, 1);
    return;
  }
  if (waited >= RESULTS_LEAVE + RESULTS_LEAVE_GRACE)
    LeaveTheResults(g, s, "the results were not left after the A pressed for the player");
}

// A racer's game passes the race's own results page by itself RESULTS_FIRST_PAGE after it stood (the owner,
// 28 October): a player who pressed nothing stayed on it for good, and every racer's page, whose RESULTS_LEAVE leaves
// the results, never opened (run fs-leave1). The page is GameResultCtrl's state 0 ("time", fn_1_14A028's table at
// .data 0x42B94), which runs while the rule word's results bit is set; its routine fn_1_14A328 takes the pad's A
// (.bss 0x9F8 +8, bit 0x100) and, with the rule word's bit 0x04000000 (set in our races: the line below logs the
// word), goes to state 7 ("practice", every racer's page) when the race has two racers or more (.bss 0x3C30 +9),
// to state 8 (leaving) else: one A, as the player's, so a race of ours has no page between. (Without that bit the
// race type picks a Grand Prix's, versus' or time attack's pages, states 1 to 6: not a race of ours.)
// The A is the image's (+0xA34), as for RESULTS_LEAVE and as the HUD pass gives a racer still racing on this page.
// The game takes no A while a finish countdown runs (0x14A094) or .bss 0x25BA0 is set: should the page stay, the
// A is pressed again every RESULTS_LEAVE_GRACE. A player's own A before the time moves the page, and nothing is
// pressed. The same racers as RESULTS_LEAVE; the wall clock, as there: the pages are this game's own.
// A mode with points or a results title goes from that A to VS RESULTS (state 3), then VS TOTAL RANKING (state 4,
// site mode_points), whose A leaves: each gets the same time and the same A, or a player who pressed nothing would
// stay there for good (run g9c3: only the first page was passed).
void PassTheFirstResultsPageInTime(Guest& g, Session& s)
{
  if (s.leavable_said || s.exit_sent || s.watcher || s.playback || s.practice)
    return;
  const u32 module = g.Read32(MODULE_POINTER);
  if (module == 0 || g.Read16(module + PHASE) != 0x2A || !(g.Read32(module + RULES) & RULE_RESULTS))
    return;
  const u8 state = g.Read8(module + RESULTS_STATE);
  if (state != 0 && state != 3 && state != 4)
    return;
  const auto now = Clock::now();
  if (!s.first_page_seen || state != s.first_page_state)
  {
    const bool first = !s.first_page_seen;
    s.first_page_seen = true;
    s.first_page_state = state;
    s.first_page_at = now;
    s.first_page_presses = 0;
    if (!first)
      return;
    Notice("fzgx: the race's own results page stands from step {} (rule word {:08x})", g.Read32(STEP),
           g.Read32(module + RULES));
    return;
  }
  if (now - s.first_page_at < (s.first_page_presses == 0 ? RESULTS_FIRST_PAGE : RESULTS_LEAVE_GRACE))
    return;
  s.first_page_at = now;
  if (++s.first_page_presses == 1)
    Notice("fzgx: the race's own results page stood {} s: A pressed for the player", RESULTS_FIRST_PAGE.count());
  else
    Notice("fzgx: the race's own results page still stands: A pressed for the player again ({})",
           s.first_page_presses);
  g.Write32(PRESS_A, 1);
}

void SeeTheResultsClock(Guest& g, Session& s)
{
  if (s.exit_sent || s.watcher || s.playback || s.practice)
  {
    s.results_page = 0;
    return;
  }
  const u32 module = g.Read32(MODULE_POINTER);
  if (module == 0 || g.Read16(module + PHASE) != 0x2A)
  {
    s.results_page = 0;
    return;
  }
  const u8 state = g.Read8(module + RESULTS_STATE);
  if (state == 7 && s.leavable_said)
    s.results_page = 2;   // every racer's page: LeaveTheResultsInTime's RESULTS_LEAVE from leavable_at
  else if ((state == 0 || state == 3 || state == 4) && !s.leavable_said && s.first_page_seen && s.first_page_state == state &&
           (g.Read32(module + RULES) & RULE_RESULTS))
    s.results_page = 1;   // the race's own page or a points page: PassTheFirstResultsPageInTime's RESULTS_FIRST_PAGE
  else
  {
    s.results_page = 0;   // (leaving, state 8: the page is left; or a page nothing times)
    return;
  }
  s.results_seen_at = Clock::now();
}

bool ResultsClockOf(const Session& s, std::int32_t* left_ms, std::int32_t* total_ms)
{
  const auto now = Clock::now();
  if (s.exit_sent || s.watcher || s.playback || s.practice || s.leaving || s.results_page == 0 ||
      now - s.results_seen_at >= 500ms)
    return false;
  const auto ms = [](Clock::duration d) {
    return static_cast<std::int32_t>(std::max<std::int64_t>(0, std::chrono::duration_cast<std::chrono::milliseconds>(d).count()));
  };
  if (s.results_page == 1)
  {
    *total_ms = ms(RESULTS_FIRST_PAGE);
    *left_ms = s.first_page_presses > 0 ? 0 : ms(RESULTS_FIRST_PAGE - (now - s.first_page_at));
  }
  else
  {
    *total_ms = ms(RESULTS_LEAVE);
    *left_ms = s.leave_pressed ? 0 : ms(RESULTS_LEAVE - (now - s.leavable_at));
  }
  return true;
}

bool ResultsClock(std::int32_t* left_ms, std::int32_t* total_ms)
{
  return s_session && ResultsClockOf(*s_session, left_ms, total_ms);
}

namespace
{
void RunSession(Guest& g)
{
  if (!s_session && (s_config_failed || !Start(g)))
    return;
  Session& s = *s_session;
  if (s.leave_told)
    PlayerLeaves(s, g.Read32(STEP), s.handed_back ? "the host handed the race back" : "the host's way back");
  if (s.phase == Phase::Failed || LeaveHandedBack(s, g.Read32(STEP)))
    return;
  FZGX_TIME(Hook);
  Drain(s);
  if (s.phase == Phase::Failed)
    return;  // (the relay said the race this game was started again into is over: relay_wire.cpp)
  AskForTheSeatAgain(s);
  WatchTheRelay(s);
  const auto now = Clock::now();
  if (s.phase == Phase::Joining)
  {
    if (now - s.last_join > 100ms)
    {
      // (this game takes seat rows: a relay from 0.7.5 on keeps its race's late inputs when every game says so;
      // an older relay drops the packet)
      Send(s, relay::Encode(relay::Takes{.token = s.token, .flags = relay::TAKES_SEAT_ROWS}));
      Send(s, relay::Encode(relay::Join{.token = s.token}));
      s.last_join = now;
    }
    return;
  }
  if (s.phase == Phase::Joined)
  {
    if (g.Read32(READY) == 0)
      return;  // not at the race-start gate yet
    if (s.go)
      return TakeTheGo(g, s);
    if (now - s.last_ready > 100ms)
    {
      Send(s, relay::Encode(relay::Takes{.token = s.token, .flags = relay::TAKES_SEAT_ROWS}));
      Send(s, relay::Encode(relay::Ready{.token = s.token, .cookie = s.cookie}));
      s.last_ready = now;
    }
    Ping(s);
    ShowTheWait(s, now);
    board::AtGate();
    if (TheHost().WaitsForTheRelay())
      std::this_thread::sleep_for(1ms);  // the gate's wait calls this in a loop (a host that may not wait turns it itself)
    return;
  }
  SayResultsLeavable(g, s);
  // (a playback ends at the recording's last step, frame.cpp: a stop asked at the recording's A, a few steps earlier, can
  // beat that step and lose the playback's summary)
  if (!s.exit_sent && !s.playback && g.Read32(EXIT_REQUEST) == 1)
    LeaveTheResults(g, s, "the player left the results");
  PassTheFirstResultsPageInTime(g, s);
  LeaveTheResultsInTime(g, s);
  SeeTheResultsClock(g, s);   // (the menu's results clock: ResultsClock)
  // the machines' textures load in the steps into the countdown: then the racers' colours, once (a race from a launch
  // file's match), at the first step they are all there (boot.cpp)
  boot::PaintMachines(g, g.Read32(STEP));
  const auto entered = Clock::now();
  const bool extra = Rollback::Resimulating(g);
  if (!extra)
    ScrubFrameBegins(s);
  if (extra && s.work_open)
  {
    // the game's code since the hook last returned: the frame's first step, or a re-simulated one
    const double us = std::chrono::duration<double, std::micro>(entered - s.hook_left).count();
    if (s.hooks_in_frame == 1)
      s.work.first_us = us;
    else
    {
      s.work.resim_us += us;
      ++s.work.resim_n;
    }
  }
  KeepImageLogs(g);
  if (TheOptions().debug.dump_step != 0 && g.Read32(STEP) == TheOptions().debug.dump_step + 1 && s.dumps_after < 8)
    Dump(g, std::format("-after-{}{}", ++s.dumps_after, !extra ? "L" : s.hooks_in_frame == 1 ? "F" : "M"));
  ChecksumPrevious(g, s, extra);
  RivalsKeep(g);  // (the rivals' confirmed picture: this step's state before it runs, rivals.h)
  ShowHits(g, s, extra);
  Audit(g, s, extra);
  if (s.practice)
    PracticeHook(g, s, extra);
  else if (extra)
    ExtraStep(g, s);
  else
  {
    s.hooks_in_frame = 0;
    NormalStep(g, s);
  }
  AlterState(g, s);
  if (TheOptions().debug.dump_step != 0 && g.Read32(STEP) == TheOptions().debug.dump_step && s.dumps_before < 8)
  {
    // how the step is about to run: L a frame's last or only step, F its first with more to follow, M one between
    const u32 more = g.Read32(layout::EXTRA_STEPS_AT);
    Dump(g, std::format("-before-{}{}", ++s.dumps_before, extra ? (more == 1 ? "L" : "M") : more != 0 ? "F" : "L"));
  }
  ++s.hooks_in_frame;
  g.Write32(DESYNCS, s.desyncs);
  s.hook_left = Clock::now();
  s.work.hook_us += std::chrono::duration<double, std::micro>(s.hook_left - entered).count();
}
}  // namespace

void PassStepsDone()
{
  if (!s_session || !s_session->work_log || s_session->hook_left == Clock::time_point{} || s_session->work.last_us >= 0)
    return;
  s_session->work.last_us = std::chrono::duration<double, std::micro>(Clock::now() - s_session->hook_left).count();
  s_session->work_open = true;  // (a playback's frame without a rollback is logged too: its line is this time)
}

void Run(Guest& g)
{
  if (boot::IsBeside())  // (core.h Beside: the shown plain game has no session)
    return;
  if (TheOptions().debug.relay.empty() && TheOptions().play_file.empty() && !boot::IsActive())
    return;
  RunSession(g);
}

void Shutdown()
{
  MinimapSummary();
  PresentEnd();
  // (a stop the launcher asked for through its status board keeps no race for a rejoin: the launcher wanted it)
  if (s_session && ExitCode() == 0 && !board::LauncherStopped() && LeftWhileRacing(*s_session))
  {
    SetExitCode(EXIT_LEFT_RACING);
    Notice("fzgx: the game stopped while its racer raced: the race is kept for a rejoin (exit code {})",
           EXIT_LEFT_RACING);
  }
  if (s_session)
  {
    FZGX_TIME_REPORT(s_session->normal_steps, s_session->normal_steps + s_session->resim_steps);
    CloseFrameWork(*s_session, true);
    ScrubShutdown(*s_session);  // (the replay's front edge's thread ended and joined, before any line reads its log)
    WatchSummary(*s_session);
    if (!s_session->playback)
      SpectatorSummary(*s_session);  // (a live watcher's controls; a playback says them with its own lines)
    ScrubSummary(*s_session);  // (a playback closed before its end says its scrubber's lines too)
  }
  if (s_session && s_session->trace && !s_session->trace_lines.empty())
    s_session->trace->WriteBytes(s_session->trace_lines.data(), s_session->trace_lines.size());
  // (the game's stop is a way out too: a recording no way out ended before ends here)
  if (s_session)
    PlayerLeaves(*s_session, std::max(s_session->checked, s_session->work.step), "the game stops");
  if (s_session && s_session->practice)
    PracticeEnd(*s_session);
  if (s_session && !s_session->playback)
  {
    const Recorder& r = s_session->recorder;
    if (r.Ended())
      Notice("fzgx: THE LEAVE CHECK: {}: the recording ended where its player left ({}, step {}) with {} steps; {} asked "
             "for after it",
             r.AskedAfterTheEnd() == 0 ? "PASS" : "FAILURE", s_session->left_why, s_session->left_step, r.Recorded(),
             r.AskedAfterTheEnd());
    LeaveTheCrashedReplay(*s_session);
  }
  // The race's line for the player's file: last, after the replay is closed, and nothing it throws leaves here (no
  // memory for the file's text, a path the system does not take). A report must never cost a replay.
  if (s_session)
    WriteSummaryWhateverHappens(*s_session);
  FrontOff();
  s_session.reset();
  s_config_failed = false;
  freeze::ThePulse().Reset();
  panel::TheBoard().Reset();
}
}  // namespace fzgx::net

namespace fzgx
{
u32 OfficialAhead()
{
  const net::Session* s = net::s_session.get();
  if (!s || s->phase != net::Phase::Running)
    return 0;
  const u32 have = static_cast<u32>(s->official.size()), at = std::max(s->checked, s->work.step);
  return have > at ? have - at : 0;
}
u32 OfficialHave()
{
  const net::Session* s = net::s_session.get();
  return s && s->phase == net::Phase::Running ? static_cast<u32>(s->official.size()) : 0;
}
}  // namespace fzgx
