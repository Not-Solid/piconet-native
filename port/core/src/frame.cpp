// A displayed frame of the race: what it does before its own step (NormalStep): lockstep, or prediction and
// rollback. NormalStep is the list of its steps, which are here in its order; the two of the time sync (how far
// ahead of its schedule the game is, a step more or a frame held) are schedule.cpp's.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net_internal.h"
#include "rivals.h"
#include "game_facts.h"
#include "fzgx/rollback_worker.h"

#include "board_net.h"
#include "mode.h"
#include "host_timers.h"
#include "fzgx/runahead.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <optional>
#include <string>
#include <utility>

// Rollback: during the race (MD_GAME phase 0x29) the game runs
// ahead of the official frames, predicting each remote seat's input as its last official one. What every step
// changes in the simulation's memory (main.rel's .data and .bss and the heap up to 0x8155B000, and the DOL's
// random generator) goes to an undo log (PreStep); when an official frame differs from the
// inputs a step used, the memory goes back to before that step and the mod's frame routine re-simulates up to the
// present inside the displayed frame (its extra steps, which call the hook before each). Outside the race phase (the
// countdown, the results) it waits for each official frame (lockstep): the phase changes there happen outside the
// simulation steps and cannot be re-simulated.

namespace fzgx::net
{
namespace
{
void SendChecksums(Guest& g, Session& s)
{
  // steps below final_steps are final; report every 60th
  while (s.checksums_sent + 60 <= s.final_steps)
  {
    s.checksums_sent += 60;
    const u32 step = s.checksums_sent - 1;
    const u32 value = Rollback::KeptChecksum(g, step);
    Send(s, relay::Encode(relay::Checksum{.token = s.token, .cookie = s.cookie, .frame = step, .value = value}));
  }
}

// Tests: the "AI drives" record (steering 0x80, outside a stick's range): the mod's seat routine keeps the AI's own
// controls for a seat whose record this is, so an autopilot game's own machine races like a CPU, the same everywhere.
constexpr std::array<u8, RECORD> AI_DRIVES = {0, 0x80, 0, 0, 0, 0};
// (with a last byte the seat routine does not read: a test game driving, which a mode without CPUs must tell from the
// relay's record for a player gone or never ready: mode.cpp GonePlayers)

// Lockstep catching up (NormalStep): the emulation speed and CPU clock while it does, and back.
void SetCatchUp(Session& s, bool on)
{
  s.speeding = on;
  const float clock = on ? std::min(s.normal_clock, CATCH_UP_CLOCK) : s.normal_clock;
  TheHost().SetPace(on ? CATCH_UP_SPEED : s.normal_speed, clock);
}

// The steps of NormalStep, in its order.

// The local pad now is the local seat's input for step + delay.
void ReadThePad(Guest& g, Session& s, u32 module)
{
  if (s.autopilot)
  {
    s.pad = AI_DRIVES;
    s.pad[5] = 1;
    // (Debug::autopilot_swing: in the race, the accelerator held and the stick swung, a record of its own)
    if (const std::vector<u32>& swing = TheOptions().debug.autopilot_swing; swing.size() == 2 && s.countdown_over != 0)
    {
      const u32 step = g.Read32(STEP);
      const int stick = (step / swing[0]) % 2 == 0 ? static_cast<int>(swing[1]) : -static_cast<int>(swing[1]);
      s.pad = {0x04, static_cast<u8>(static_cast<signed char>(stick)), 0, 0, 100, 1};
    }
    // a mode's pause (mode.h PAUSED): the test's player lets go for 150 steps (the message is read), then holds A (the
    // accelerator full, the pad layer's bit 0x04) for 30, and again, so that a mode waiting for a press goes on. A row like any other: the
    // relay and the replay have it
    const u32 block = g.Read32(layout::MODES + 4);
    if (block != 0 && g.Read32(block + mode::PAUSED) != 0)
    {
      const u32 stood = g.Read32(block + mode::RUNS) - g.Read32(block + mode::PAUSE_RUN);
      s.pad = stood % 180 >= 150 ? std::array<u8, RECORD>{0x04, 0, 0, 0, 100, 1} : std::array<u8, RECORD>{0, 0, 0, 0, 0, 1};
    }
  }
  else
    g.CopyFrom(s.pad.data(), (module + PAD_RECORD), RECORD);
}

// The local seat's input, to the relay; and the race as it stands, to the launcher (the status board).
void SendLocalInput(Guest& g, Session& s, u32 step, u32 module)
{
  const std::array<u8, RECORD> sent_early = s.pad;
  ReadThePad(g, s, module);
  runahead::NoteInputSent(step, sent_early != s.pad);
  // Kept, when the step already has one: a frame that ran no new step (held, below) is followed by a frame that
  // begins at the same step, and the input sent in the first of the two is the one the relay keeps for it (the
  // first it receives for a frame: Online.Server RaceTimeline). Taking the second, this game ran its own machine
  // on an input the relay never used and was put right a round trip later.
  if (!SendWatchersInput(s, step))
    NoteOwnInput(s, step + s.delay, s.my_inputs.try_emplace(step + s.delay, PadFor(s, step + s.delay)).second);
  s.frontier = std::max(s.frontier, step + 1);
  SendInputs(s);
  Ping(s);
  if (!s.playback)
  {
    board::Race(g, step, s.my_seat);
    board::CameraView(g, s.watch == Watch::Racing && !s.watcher && !TheOptions().spectate);
  }
}

// The steps that are final by now: their count to the mod, their checksums to the relay, their rows to the replay
// until its player leaves (session.cpp PlayerLeaves: the recording ends there). THE LEAVE CHECK's other half: a game
// that left by a way out that did not end the recording (exit_sent, the hand-back's leave, a failed session) is said
// as a FAILURE, and its recording ended here.
void CloseFinalSteps(Guest& g, Session& s)
{
  s.final_steps = s.checked;
  g.Write32(FINAL_STEPS, s.final_steps);
  SendChecksums(g, s);
  if (s.playback)
    return;
  if (s.left_why == nullptr && (s.exit_sent || s.left_here || s.phase == Phase::Failed))
  {
    Error("fzgx: THE LEAVE CHECK: FAILURE: a way out did not end the recording (step {}): ended now", g.Read32(STEP));
    PlayerLeaves(s, g.Read32(STEP), "a way out that did not say so");
  }
  if (!s.recorder.Ended())
    s.recorder.Record(g, s.final_steps, s.seats);
}

// A playback's frame: the check against the recording, the cameras. False: the recording has ended, and the frame
// runs no step of it (with the scrubber the replay pauses at its end instead: scrub_move.cpp).
bool PlaybackFrame(Guest& g, Session& s, u32 step, u32 module)
{
  VerifyReplay(g, s);
  SpectateReplay(g, s, step);
  SpectatorFrame(g, s, step, module);
  if (step >= s.official.size())
  {
    // the recording ends here (the player left the results): stop, as the player did
    if (!s.replay_ended)
    {
      s.replay_ended = true;
      freeze::ThePulse().racing = false;
      // every step of a playback ran with the recording's inputs: the last ones (held back while rollbacks are
      // forced) are final too
      s.final_steps = step;
      VerifyReplay(g, s);
      // a recording that ends where the relay ended its race (the operator's end, the relay's time limit: frame.cpp
      // EndAtTheRelaysEnd) took its results at its last step, where the playback stands now, and the race never
      // looked over before it
      if (!s.results_checked && !s.replay_results.empty() && g.Read32(END_OVER) == 0)
        CheckResults(g, s);
      Notice("fzgx: the replay ended at step {}; {} steps differed", step, s.desyncs);
      PlaybackSummary(g, s);
      TheHost().RequestStop();
    }
    return false;
  }
  return true;
}

// What a frame is: in the game's race phase or not; a race's frame, which runs ahead on predicted inputs and rolls
// back; the frame that settles the race, the last with a rollback. Neither of the two: lockstep.
struct FrameKind
{
  bool race_phase = false;
  bool race = false;
  bool settle = false;
  bool check = false;  // a race's frame that checks the steps the race's end rests on, and runs no new step
};

// The race's end, held until it is official. The image's race-over test runs once a
// displayed frame, before this hook, on what the frame before left; with every machine finished or out it says
// "over" only when no step below the one about to run is a prediction (END_OFFICIAL: OfficialSteps), and asks
// otherwise (END_ASKED). Gives whether it asked, and clears the word.
// The image also runs no further step in a frame once a step has made the race look over (frame_entry.py,
// `extra_cut`): the frame before may have ended below the step it was given, and the steps it left out are not
// final, so `checked` is cut to the step the game stands at (before CloseFinalSteps reads it).
bool TakeTheEndsQuestion(Guest& g, Session& s, u32 step)
{
  s.checked = std::min(s.checked, step);
  const bool asked = g.Read32(END_ASKED) != 0;
  if (asked)
    g.Write32(END_ASKED, 0);
  return asked;
}

// Says to the image how far the official steps go: every step below `steps` ran with the official inputs, or runs
// with them in this frame. It stays true: a step below it that is run again takes its official row.
void OfficialSteps(Guest& g, u32 steps)
{
  g.Write32(END_OFFICIAL, steps);
}

// The frame's kind; with late rows (tests), the rows known by now. Says once what it finds: the presentation as the
// race settles, the race phase back after it.
FrameKind KindOfFrame(Guest& g, Session& s, u32 step, u32 module, const Forcing& forcing, bool end_asked)
{
  // A playback runs in lockstep throughout: every official frame is here. With rollbacks forced (tests) its race
  // phase goes through the rollback path instead, every step still run with the recording's inputs: the check that
  // a restore and a re-simulation give the recorded race.
  // The same with the recording's rows known late (tests): the race then runs on predictions and rolls back where
  // one was wrong. The lateness ends 230 steps before the recording's end, so that every prediction is checked
  // before the replay ends, and when the race settles.
  const u32 late = s.playback ? TheOptions().debug.late_steps : 0;
  if (late != 0)
  {
    if (step + 230 >= s.official.size())
      s.all_known = true;
    // (what lockstep ran before the race is known)
    s.known_rows = std::max({s.known_rows, s.checked, step > late ? step - late : 0});
  }
  // Not once the race has settled (below): no step is predicted after that check, whatever the phase word says.
  // Nor once the image's race-over test has said "over" (END_OVER): the game asks for the results phase when its
  // finish sequence is done, seconds later, and no step up to there may be one a rollback could go back before (it
  // would take the request and the results phase's first frame with it: the race ended a second time).
  const bool race_phase = g.Read16(module + PHASE) == 0x29;
  const bool end_over = g.Read32(END_OVER) != 0;
  const bool behind = s.watch == Watch::Behind;  // watching behind live, in lockstep (spectate.cpp)
  const bool race = race_phase && !s.settled && !end_over && !behind &&
                    (!s.playback || forcing.every != 0 || late != 0 || ScrubOn(s));
  // Leaving the race (the results, phase 0x2A), the steps simulated with predicted inputs are checked first: one last
  // rollback frame waits for the official frames up to its own step, puts back the first step whose prediction was
  // wrong and re-simulates from it; lockstep takes over from the next frame. (When lockstep took over at once, the
  // race's last steps, up to a round trip of them, stayed as predicted: a game whose predictions were wrong ended the
  // race differently from the official one, and its replay differed from that step on.)
  // That last rollback takes the phase word back with the rest of the memory when it goes back before the race's
  // end, and the game then ends the race a second time, a frame or more later.
  // Those frames are in the race phase again and run in lockstep all the same: run as a race's, their steps were
  // predicted (a catch-up step among them) and no frame checked them any more, so a seat whose input changed in
  // them was simulated with one input here and another in the other games, and each game recorded its own as final.
  const bool settle = !race && !behind && s.rollback.Active() && !s.settled;
  const bool settles = settle || SettleTheWatching(s, race_phase, end_over);
  if (settles)
    ReportPresentation(g, s);
  if (settles && end_over && !s.over_said)
  {
    s.over_said = true;  // (once: a settling frame that stands for its relay is the same frame again, NormalStep)
    Notice("fzgx: the race is over before step {}: every step before it ran with the official inputs", step);
    // With the host's rule that ends a race so long after the first finish (the image's raceend.py), machines may
    // still be racing here, and they race on behind the results: the recording's results are the standing at this
    // step, where the race ended for everyone, and not what those machines have come to some frames later, when
    // the game is out of the race phase (LockstepFrame). The memory is the official race's: the image said "over"
    // only with every step below this one run on the official inputs. So too with the race's flow (the image's
    // raceend.py): the race then waits for no computer racer. Without either nothing is taken here.
    const bool may_race_on = g.Read32(table::RACE_FINISH_LIMIT_AT) != 0 || g.Read32(table::RACE_FLOW_AT) != 0;
    if (may_race_on && !s.playback && s.recorder.IsOpen() && !s.recorder.HasResults())
      s.recorder.TakeResults(g);
    if (may_race_on && s.playback)
      CheckResults(g, s);
  }
  // (Not after the race-over test's "over": the game then stays in the race phase by itself, for the seconds of its
  // finish sequence, and those frames are lockstep's by design.)
  if (race_phase && s.settled && !end_over && !s.playback && !s.race_back)
  {
    s.race_back = true;
    Notice("fzgx: the race phase is back at step {} (the check of the race's last steps went back before its end); "
           "in lockstep from here",
           step);
  }
  // The frame the image asked for (TakeTheEndsQuestion): a race's frame with a step before its own not yet final.
  return {race_phase, race, settle, end_asked && race && step > s.checked};
}

// The race's end the relay said (relay_wire.cpp TakeTheRelaysEnd): at step E = s.relay_end in every game of the race,
// since every game has the same official frames below it. Called for a displayed frame at step E or past it (a
// racer's game runs ahead of the official frames on predictions; a watching one comes up to E in lockstep), or when
// a wait of this frame found that its frames never come (`saved`: the frame's SaveStep was made, BeginRollbackFrame).
// - The steps below E not yet final are checked against their official rows in the input ring (what this memory was
//   made from). At the first that ran on another row the memory goes back to it, and this frame runs it and every
//   step after it up to E on the official rows; the next frame comes here again, at E.
// - All of them on their rows: the memory back to E, every step below it final, the results taken there (the
//   standing at that step, as a mode's end_race and the host's finish limit give them; a race already over keeps the
//   results it took then), the replay's steps up to E, and the game stops as leaving the results does: exit code 0,
//   nothing kept for a rejoin, the launcher back in the lobby. Shutdown closes the replay (made compact) and writes the
//   summary line.
// The frames that still come before the host stops run on the last rows (RowFor), and nothing of them is recorded or
// sent: every step from E on is past the race.
void EndAtTheRelaysEnd(Guest& g, Session& s, u32 step, bool saved)
{
  if (s.relay_ended)
  {
    WriteRow(g, s, step, RowFor(s, step));
    Rollback::Resimulate(g, 0);
    return;
  }
  u32 end = s.relay_end;
  WorkerQuiesce();  // (the deep-rollback worker's open jobs closed: every step from here is this thread's)
  std::optional<u32> wrong;
  std::array<u8, 30 * RECORD> ran{};
  const std::size_t bytes = s.seats.size() * RECORD;
  for (u32 t = s.checked; t < end && t < step; ++t)
  {
    Rollback::UsedInputs(g, t, s.seats, ran.data());
    if (bytes <= ran.size() && std::equal(ran.begin(), ran.begin() + bytes, s.official[t].begin()))
      continue;
    wrong = t;
    break;
  }
  const u32 to = std::min(wrong.value_or(end), step);
  if (to < step && !s.rollback.Active())
  {
    // (not reached: a game in lockstep runs no step past its official frames, and those end at E)
    Warn("fzgx: the race's end at step {}: the game is at step {} with no undo log to go back with; it ends here",
         end, step);
    wrong.reset();
    end = s.relay_end = step;
  }
  else if (to < step)
  {
    if (!saved)
      s.rollback.SaveStep(g, step, true);
    s.rollback.RestoreTo(g, step, to);
  }
  if (wrong)
  {
    Notice("fzgx: the race's end at step {}: step {} ran on a predicted row; from it to the end again on the official "
           "rows (this game was at step {})",
           end, *wrong, step);
    ++s.rollbacks;
    s.max_depth = std::max(s.max_depth, step - *wrong);
    Rollback::Resimulate(g, end - 1 - *wrong);
    WriteRow(g, s, *wrong, s.official[*wrong]);
    s.used[*wrong] = s.official[*wrong];
    return;
  }
  // every step below E ran on its official row: the race is over here, for this game as for the others
  s.checked = end;
  OfficialSteps(g, end);
  if (s.rollback.Active())
  {
    s.rollback.Stop();
    s.used.clear();
    ScrubStop(s);
  }
  CloseFinalSteps(g, s);
  if (s.recorder.IsOpen() && !s.recorder.HasResults())
    s.recorder.TakeResults(g);
  board::Race(g, end, s.my_seat);
  s.relay_ended = true;
  s.exit_sent = true;
  freeze::ThePulse().racing = false;
  Notice("fzgx: the race ended at step {}, where the relay ended it (this game was at step {}): every step before it "
         "final, the replay's {} steps to it; stopping",
         end, step, s.final_steps);
  PlayerLeaves(s, end, "the race ended where the relay ended it");
  TheHost().RequestStop();
  WriteRow(g, s, end, RowFor(s, end));
  Rollback::Resimulate(g, 0);
}

// A frame in lockstep: it waits for its step's official frame and runs that step alone.
void LockstepFrame(Guest& g, Session& s, u32 step, bool race_phase)
{
  // lockstep
  // The results a recording carries are taken here: in the first frame after the race settled that finds the game
  // out of the race phase. Every step before this one has then run on official inputs, and the race is over in
  // that state. (They were taken in the settling frame itself, before its rollback: from the state the predicted
  // steps had left. A racer whose finish lay in those steps got the predicted finish's time and place in this
  // game's recording, and when the rollback went back before the race's end, results of a race not yet over.)
  if (s.settled && !race_phase && !s.playback && s.recorder.IsOpen() && !s.recorder.HasResults())
    s.recorder.TakeResults(g);
  // A playback compares its results with the recording's at the same moment. A playback in lockstep throughout never
  // settles (it never rolls back): every step it ran is the recording's, and its race ends where the image's
  // race-over word says so (with a rule that lets machines race on, there; else in the first frame out of the race
  // phase after it), as the race's settling frame found it.
  if (s.settled && !race_phase && s.playback)
    CheckResults(g, s);
  if (s.playback && !s.settled)
  {
    const bool over = g.Read32(END_OVER) != 0;
    const bool may_race_on = g.Read32(table::RACE_FINISH_LIMIT_AT) != 0 || g.Read32(table::RACE_FLOW_AT) != 0;
    if ((over && may_race_on) || (s.seen_over && !race_phase))
      CheckResults(g, s);
    s.seen_over = s.seen_over || over;
  }
  const bool watching = s.watch == Watch::Behind;  // its own slack, never CATCH_UP_SPEED (spectate.cpp)
  BeforeTheWatchersWait(s, step);
  // The wait is the one it always was while the relay's official packets come (a late frame waited for, then run as
  // before). With none for STALL_AFTER the frame stands instead (the owner: the program never stops drawing): no step
  // runs, nothing of the race is written, the frame is drawn, and the next frame asks again for the same step. A game
  // watching behind never waits (WaitFor): its frame stands at once.
  const Waited w = WaitFor(s, step + 1, true);
  if (w == Waited::Late && StandsForTheRelay(s, step))
  {
    Rollback::Resimulate(g, 0);
    return;
  }
  if (w != Waited::Here)
    return s.relay_end != NEVER ? EndAtTheRelaysEnd(g, s, step, false) : Fail(g, s, step);
  s.stood_since = {};
  // a game watching behind, at its own pace on a host that does not pace it (spectate.cpp WatchersSteps): this frame
  // stands (0), or runs its step and the next official one (2)
  const u32 steps = WatchersSteps(g, s, step, race_phase);
  if (steps == 0)
  {
    s.stands = true;
    s.stand_step = step;
    Rollback::Resimulate(g, 0);
    return;
  }
  if (s.rollback.Active())
  {
    // The steps below this one not yet final become final here as they ran: each must have run on its official row
    // (a watching game confirms its seat out only when every step before the frame's own is final:
    // spectate.cpp AfterADriftingFrame). One that did not is said (detection only: the race may be desynced there).
    if (const u32 open = WorkerKnown(step); open < step && s.unchecked_into_lockstep++ < 5)
      Notice("fzgx: steps from {} became final as the game went into lockstep at {} with a rollback worker's job "
             "still open on them (the race may be desynced from there)",
             open, step);
    for (u32 t = s.checked; t < step && t < s.official.size(); ++t)
    {
      std::array<u8, 30 * RECORD> ran{};
      Rollback::UsedInputs(g, t, s.seats, ran.data());
      if (s.seats.size() * RECORD <= ran.size() && std::equal(ran.begin(), ran.begin() + s.seats.size() * RECORD, s.official[t].begin()))
        continue;
      if (s.unchecked_into_lockstep++ < 5)
        Notice("fzgx: step {} became final as the game went into lockstep at {}, though it ran on inputs other than "
               "the official row (the race may be desynced from there)",
               t, step);
      break;
    }
    s.rollback.Stop();
    s.used.clear();
    ScrubStop(s);
  }
  WriteRow(g, s, step, s.official[step]);
  s.checked = step + 1;
  OfficialSteps(g, step + 1);
  // Official frames beyond the next ones are here when the game fell behind the relay: the step into the countdown
  // (MD_GAME phase 0x27 to 0x28) loads for about 0.9 s while the relay's clock runs on, and lockstep alone never made
  // that up, so the countdown ran about 55 frames behind (the local input that late) and the race began with
  // seconds of catching up. The emulation then runs at CATCH_UP_SPEED until the game is back, still one step per
  // displayed frame: a phase's own update runs once per displayed frame, not per step (the countdown's, fn_1_39C60,
  // starts the race and changes the race state on its way), so extra steps in a frame, tried first, put the race's
  // start at another step than in the other games and they desynced.
  const bool behind = !watching && static_cast<u32>(s.official.size()) - (step + 1) > LOCKSTEP_SLACK && !s.playback &&
                      !s.settled && step >= s.start_barrier;
  // Not after the race (settled): everything is decided and leaving the results is each player's own choice, so
  // the game plays the results at its own pace however far behind the relay it falls (switching into the results
  // stalls it as the countdown's load does; caught up at CATCH_UP_SPEED, their sound played fast).
  if (behind != s.speeding && !s.held)  // (held under LOADING the pace is lifted already: rejoin.cpp)
    SetCatchUp(s, behind);
  AfterTheWatchersStep(s, step + steps - 1);
  s.pace_last = Clock::time_point{};
  s.pace_owed_ms = 0;
  s.pace_long = s.pace_calm = 0;
  s.pace_burst_ms = s.pace_worst_ms = 0;
  // (the second step's row: ExtraStep, from the official frame WatchersSteps found here)
  s.lockstep_extra = steps == 2;
  Rollback::Resimulate(g, steps - 1);
}

// A race's frame begins: the undo log on, the step's entry saved, and the waits for official frames (all of them
// in the frame that settles the race; those of every step below its own in the frame that checks the race's end;
// else those beyond the run-ahead limit). Never: the relay ended the race below them; Late: they did not come.
// Each waits only while the relay's official packets bring new frames (WaitFor `hold`, STALL_AFTER): with none, the
// frame is held instead (NormalStep), drawn as any frame, and asks again in the next one. So the race stands at its
// run-ahead limit while the relay is gone, and the program draws on (the owner: it never stops drawing); a relay
// heard again in time takes the race on from there, every step on its official row. The settling frame is not held
// (it leaves the race phase: a frame held there would go back before the race's end) but stands (StandsForTheRelay):
// its wait comes first, before the step's entry is saved, so that a frame that stands has touched nothing of the
// undo log and the next frame begins the same frame again.
Waited BeginRollbackFrame(Guest& g, Session& s, u32 step, bool settle, bool check)
{
  if (s.speeding)
    SetCatchUp(s, false);
  if (settle)
  {
    if (const Waited w = WaitFor(s, step + 1, true); w != Waited::Here)
      return w;
  }
  if (!s.rollback.Active())
    s.rollback.Start(g);
  s.rollback.SaveStep(g, step, true);
  s.work_open = true;
  if (settle)
  {
    s.settled = true;
    s.all_known = true;
  }
  // The frame that checks the race's end: CheckPredictions then goes back to the first step predicted wrong, and
  // CatchUpOrHold (schedule.cpp) runs no new step, so that the game stands where it stood, before the same step,
  // when the image's test runs again in the next frame. If the race is over on the official inputs too, the test
  // says so there; if not, the race goes on predicted as before, one wait later.
  if (check)
  {
    if (const Waited w = WaitFor(s, step, true); w != Waited::Here)
      return w;
    s.known_rows = std::max(s.known_rows, step);
  }

  // (counted from RunAheadFront: a seat whose input is late, its frames waiting at the relay past their deadline, is not
  // waited for here; the steps it holds open stay in the undo log, at most the relay's cap more)
  if (step >= RunAheadFront(s) + MAX_AHEAD)
    return WaitFor(s, step + 1 - MAX_AHEAD, true, true);
  return Waited::Here;
}

// The rows from the last check up to `arrived`, when they are a burst: for the summary line (BurstTally). Host memory
// only, no allocation; the rows are compared only in a frame that has a burst.
void NoteBurst(Session& s, u32 step, u32 arrived, u32 depth)
{
  BurstTally& bursts = s.summary.bursts;
  const u32 from = std::max(bursts.checked_to, s.checked);
  bursts.checked_to = std::max(bursts.checked_to, arrived);
  if (arrived < from + BurstTally::LEAST_ROWS)
    return;
  const u32 rows = arrived - from;
  bursts.Burst(rows);
  for (std::size_t j = 0; j < s.seats.size(); ++j)
    for (u32 t = from; t < arrived; ++t)
    {
      const auto it = s.used.find(t);
      if (it != s.used.end() &&
          !std::equal(it->second.begin() + j * RECORD, it->second.begin() + (j + 1) * RECORD, s.official[t].begin() + j * RECORD))
      {
        bursts.Corrected({.step = step, .seat = s.seats[j], .rows = rows, .depth = depth});
        break;
      }
    }
}

// The predictions checked against the official frames that are here; the memory back to before the first wrong step
// (or, tests, a forced rollback's).
FrameSteps CheckPredictions(Guest& g, Session& s, u32 step, bool settle, bool check, const Forcing& forcing)
{
  // the first step whose inputs turned out wrong, among the steps whose official frames are here
  const u32 arrived = std::min<u32>(Have(s), step);
  if (s.pose_log)  // (tests: what each seat is known to, at this frame's step: Debug::pose_log)
  {
    std::string line = std::format("{},D,{},{},{}", step, Have(s), RunAheadFront(s), s.deadline);
    for (std::size_t j = 0; j < s.seats.size(); ++j)
      line += std::format(";{}", j < s.seat_have.size() ? std::max(s.seat_have[j], Have(s)) : Have(s));
    line += '\n';
    s.pose_log->WriteBytes(line.data(), line.size());
  }
  // (the first wrong one of the steps below is found and run again here; a step from `arrived` on takes its
  // official row when it runs)
  OfficialSteps(g, Have(s));
  // Steps below `known` become final in this frame. With rollbacks forced, the deepest of them stay open (their undo
  // entries kept) although their official frames are here, as if those frames came that much later: so a forced
  // rollback of any asked depth has steps to go back over, in a race with no lag and in a playback. Not in the
  // frame that settles the race: every step is checked there.
  const u32 hold = settle ? 0 : forcing.deepest;
  const u32 known = hold == 0 ? arrived : std::max(s.checked, std::min(arrived, step > hold ? step - hold : 0));
  // (the deep-rollback worker's thread, on from 4 hardware threads: an open job adopted here, or the step a job given
  // up goes back to; while one is open, its own steps' rows are its own: fzgx/rollback_worker.h)
  std::optional<u32> wrong;
  const std::optional<u32> fall_back = WorkerFrame(g, s, step, settle, check);
  for (u32 t = s.checked; t < WorkerSearchTo(arrived); ++t)
  {
    const auto it = s.used.find(t);
    if (it == s.used.end() || it->second != s.official[t])
    {
      wrong = t;
      break;
    }
  }
  // LATE INPUTS KEPT: past the whole official frames, the seats' records that came before their frame (seat rows),
  // each against the record its step used; a seat not known there is still a prediction, checked when it comes
  if (!wrong && !s.seat_rows.empty())
  {
    const u32 known = WorkerSearchTo(std::min(SeatsKnown(s), step));
    for (u32 t = std::max(s.checked, arrived); t < known && !wrong; ++t)
    {
      const auto it = s.used.find(t);
      const auto rows = s.seat_rows.find(t);
      if (rows == s.seat_rows.end())
        continue;
      for (std::size_t j = 0; j < s.seats.size() && j < s.seat_have.size(); ++j)
      {
        if (t >= s.seat_have[j])
          continue;
        if (it == s.used.end() || !std::equal(it->second.begin() + j * RECORD, it->second.begin() + (j + 1) * RECORD,
                                              rows->second.first.begin() + j * RECORD))
        {
          wrong = t;
          break;
        }
      }
    }
  }
  if (fall_back && (!wrong || *fall_back < *wrong))
    wrong = fall_back;
  // the test switch
  if (forcing.every != 0 && !wrong && !settle && s.normal_steps % forcing.every == 0)
  {
    const u32 depth = forcing.depths[s.force_next % forcing.depths.size()];
    if (step >= s.checked + depth)
    {
      wrong = step - depth;
      ++s.force_next;
      ++s.forced;
      s.work.forced = true;
    }
  }
  if (wrong && (WorkerTakes(s, step, *wrong) || WorkerStart(g, s, step, *wrong)))
  {
    // the worker's: the game goes on with its predicted steps
    ++s.rollbacks;
    s.max_depth = std::max(s.max_depth, step - *wrong);
    s.summary.Rollback(step - *wrong);
    wrong.reset();
  }
  u32 run_from = wrong.value_or(step);
  if (wrong)
  {
    WorkerPrepare(g, s, step, run_from);  // (the deep-rollback worker: fzgx/rollback_worker.h)
    s.rollback.RestoreTo(g, step, run_from);
    WorkerAfterRestore(g, s);
    ++s.rollbacks;
    s.max_depth = std::max(s.max_depth, step - run_from);
    s.summary.Rollback(step - run_from);
  }
  NoteBurst(s, step, arrived, step - run_from);
  return {known, run_from};
}

// The last check before steps become final: each step from the last final one up to `to` that this frame does not run
// again (below `run_from`) has run already, and the inputs it ran with are in the input ring, the bytes the recording
// keeps and the race's state was made from. Each must be the official row. The session's own account of them (`used`,
// which CheckPredictions compares) said so, or they would not be about to become final; where the ring says
// otherwise that account was wrong (a fault between the worker's adoption and the session's rows), and the step stays
// open: its account is dropped, so the next frame's check finds it wrong and runs it again from there, on the worker
// or sync, while its undo entry is still kept. That is a rollback before finality, not a repair of a final step. The
// first such step, or `to`. A row of 6 bytes a seat for the one or two steps a frame makes final: no allocation.
u32 HeldOpenSteps(const Guest& g, Session& s, u32 run_from, u32 to)
{
  std::array<u8, 30 * RECORD> ran{};
  const std::size_t bytes = s.seats.size() * RECORD;
  for (u32 t = s.checked; t < to && t < run_from && t < s.official.size(); ++t)
  {
    Rollback::UsedInputs(g, t, s.seats, ran.data());
    if (bytes <= ran.size() && std::equal(ran.begin(), ran.begin() + bytes, s.official[t].begin()))
      continue;
    s.used.erase(t);
    if (++s.held_open <= 5)
      Notice("fzgx: step {} kept open: it ran on inputs other than the official row, though the session counted it "
             "as run on them (held open {} times in this race)",
             t, s.held_open);
    return t;
  }
  return to;
}

// The frame's steps asked of the mod's frame routine, the steps checked made final, and the first step's inputs.
void RunSteps(Guest& g, Session& s, u32 step, const FrameSteps& steps)
{
  const auto [known, run_from, catch_up, held] = steps;
  // the steps the frame runs: from run_from to `step`, the catch-up steps after it; held, to the step before `step`
  const u32 extra = step - run_from + catch_up - (held ? 1 : 0);
  Rollback::Resimulate(g, extra);
  WorkerOpen(g, s, run_from, extra, held);
  s.last_extra = extra;
  s.work.depth = step - run_from;
  s.work.catch_up = catch_up;
  s.work.held = held;
  s.work.extra = s.last_extra;
  s.checked = HeldOpenSteps(g, s, run_from, WorkerKnown(known));
  for (auto it = s.used.begin(); it != s.used.end() && it->first < s.checked;)
    it = s.used.erase(it);
  s.rollback.Final(s.checked);
  s.audit_first.erase(s.audit_first.begin(), s.audit_first.lower_bound(s.checked));

  Row row = RowFor(s, run_from);
  WriteRow(g, s, run_from, row);
  s.used[run_from] = std::move(row);
  RivalsFrame(true);  // (a frame of the race run ahead: the rivals' picture may draw it, rivals.h)
}
}  // namespace

// At the frame tick, with a step run ahead to come: the input the frame's own step will send later, sent now, as early
// as a game with no step run ahead sends it. (A watcher's input goes by the schedule: SendWatchersInput.)
void SendInputBeforeRunAhead(Guest& g, Session& s, u32 step)
{
  if (s.watch != Watch::Racing || s.next_input != 0)
    return;
  ReadThePad(g, s, g.Read32(MODULE_POINTER));
  NoteOwnInput(s, step + s.delay, s.my_inputs.try_emplace(step + s.delay, PadFor(s, step + s.delay)).second);
  SendInputs(s);
}

// Before a displayed frame's own step s.
void NormalStep(Guest& g, Session& s)
{
  // (a rollback job's base made on its worker's thread reads the game's log and the older job's after-images: done
  // before this frame touches either, study section 22)
  rollback_worker::WaitBases();
  const u32 step = g.Read32(STEP);
  ++s.normal_steps;
  // THE STAND CHECK (render1-vk160): a frame that stood ran no step, so this one begins at the step it stood at; one that
  // begins further on ran its step on no row of its own (its host did not stand it: FrameStands)
  if (s.stand_step != NEVER)
  {
    ++s.stand_checked;
    if (step != s.stand_step && s.stand_failures++ < 5)
      Notice("fzgx: THE STAND CHECK FAILURE: the frame stood at step {}, and the next begins at step {}: the host ran "
             "its step anyway", s.stand_step, step);
    s.stand_step = NEVER;
  }
  s.stands = false;  // (a frame that stands says so below: StandsForTheRelay)
  freeze::ThePulse().step.store(step, std::memory_order_relaxed);  // for the freeze report: one store, nothing read
  if (!TheOptions().debug.stand_steps.empty()) [[unlikely]]
    StandStill(s, step);
  const auto frame_now = Clock::now();
  {
    FZGX_TIME(FrameBegin);
    if (!s.playback)
      TakePictureTimes(s);
    ScrubVerify(g, s);
    TakeLastFramesWork(g, s, step, frame_now);
    ReportFrameTimes(g, s);
  }
  // the race ends where the relay ended it (relay_wire.cpp TakeTheRelaysEnd)
  if (step >= s.relay_end)
    return EndAtTheRelaysEnd(g, s, step, false);
  const u32 module = g.Read32(MODULE_POINTER);
  StartBlackout(s, step);
  CatchingUpOrLive(g, s, step);
  SayTheRaceIsOver(g, s, step);
  const bool end_asked = TakeTheEndsQuestion(g, s, step);
  FollowTheLocalRacer(g, s, module);
  ResultsCamera(g, s, module);
  if (!s.playback)
  {
    SpectatorFrame(g, s, step, module);  // (a live watcher's controls; a playback's come with PlaybackFrame)
    TvFrame(g, s, step, module);         // (Piconet TV's race for the stream's overlay: a TV's watch only)
  }
  {
    FZGX_TIME(SendInput);
    SendLocalInput(g, s, step, module);
  }
  {
    FZGX_TIME(CloseFinal);
    CloseFinalSteps(g, s);
  }
  if (s.playback && !PlaybackFrame(g, s, step, module))
    return;

  const Forcing forcing = ForcedRollbacks(g);
  ScrubGaveUp(s);  // (a front edge's thread that gave up: the scrubber is off from this frame, a plain playback's)
  const FrameKind kind = KindOfFrame(g, s, step, module, forcing, end_asked);
  SayAhead(s, kind.race || kind.settle);  // (late inputs kept: the relay waits for this seat only while it runs ahead)
  // (for the freeze report: the countdown is over at the first frame that runs ahead; written when it changes)
  if (std::atomic<bool>& countdown = freeze::ThePulse().countdown; countdown.load(std::memory_order_relaxed) && (kind.race || kind.settle))
    countdown.store(false, std::memory_order_relaxed);
  if (!kind.race && !kind.settle)
  {
    // (the summary's tally of a frame in lockstep: one read of the clock, where the schedule reads none)
    if (!s.playback && !TallyTheWatchersFrame(s, kind.race_phase, frame_now, step))
      s.summary.Frame(s.summary.phase == RaceSummary::Countdown ? RaceSummary::Countdown : RaceSummary::After,
                      frame_now, -StepsAhead(s, step), step, step + s.delay);
    ScrubBarOutside(s, step);
    return LockstepFrame(g, s, step, kind.race_phase);
  }
  // the replay scrubber runs the race's steps again to show other moments: never on a course whose drawing feeds the
  // step (DrawingFeedsStep, game_facts.h: files_match.cpp RollbackCourse), where those steps would go another way;
  // the replay plays on plainly, without the bar
  if (kind.race && ScrubOn(s) && !s.scrub.forked && DrawingFeedsStep(g.Read32(layout::RACE + 4)))
  {
    s.scrub.over = true;
    Notice("fzgx: scrubber: off on course {}: the course's drawing places scenery the race meets, so a step run again "
           "to show another moment would not be the step that ran (DrawingFeedsStep); the replay plays on plainly",
           g.Read32(layout::RACE + 4));
  }
  if (kind.race && ScrubOn(s))  // (the replay scrubber: the frame is its own)
  {
    FZGX_TIME(ScrubFrame);
    return ScrubFrame(g, s, step);
  }

  Waited begun;
  {
    FZGX_TIME(RollbackBegin);
    begun = BeginRollbackFrame(g, s, step, kind.settle, kind.check);
  }
  // (the settling frame whose official frames are not here stands, as a lockstep frame: nothing run, drawn, the same
  // frame again in the next one; BeginRollbackFrame saved nothing for it)
  if (begun == Waited::Late && kind.settle && s.relay_end == NEVER && StandsForTheRelay(s, step))
  {
    Rollback::Resimulate(g, 0);
    return;
  }
  if (begun == Waited::Never || (begun == Waited::Late && kind.settle))
    return s.relay_end != NEVER ? EndAtTheRelaysEnd(g, s, step, true) : Fail(g, s, step);
  s.stood_since = {};
  // (Late in a race's frame: held, below, with no new step; its picture drawn as any frame's)
  const bool stall = begun == Waited::Late;
  // A race handed back (its player left it, or the count did: RaceHandedBack) leaves here rather than stand: its
  // hand-back (the fade, the title request) runs in its frames, and a frame held puts them back each time. Left as a
  // failed session leaves, kept for a rejoin while its racer raced (LeftWhileRacing).
  if (stall && s.leaving)
  {
    Notice("fzgx: step {}: the race is handed back while it stands for its relay: it leaves here", step);
    s.link_left = true;
    return Fail(g, s, step);
  }
  if (stall && s.stalls++ % 600 == 0)
    Notice("fzgx: step {}: the official frames are not here (the newest {}, nothing from the relay for {} ms): the "
           "race stands, its frames drawn ({} held so)",
           step, s.official.size(),
           std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - s.last_heard).count(), s.stalls);
  if (kind.race && !kind.settle && !kind.check)  // (a frame that may skip its drawing when late: present.cpp)
    PresentRaceFrame();
  FrameSteps steps;
  {
    FZGX_TIME(Predictions);
    steps = CheckPredictions(g, s, step, kind.settle, kind.check, forcing);
  }
  const double ahead = StepsAhead(s, step);
  if (!s.playback && !TallyTheWatchersFrame(s, true, frame_now, step))  // (the schedule's own figure, no clock read)
    s.summary.Frame(RaceSummary::Race, frame_now, -ahead, step, step + s.delay);
  steps = CatchUpOrHold(g, s, step, kind.settle, kind.check, frame_now, ahead, steps, stall);
  {
    FZGX_TIME(RunSteps);
    RunSteps(g, s, step, steps);
  }
  FZGX_TIME(FrameEnd);
  AfterADriftingFrame(s, step, steps);
  ReportCounters(g, s, step);
}
}  // namespace fzgx::net
