// A practice's session (Options::practice; the design: fzgx/practice.h): one seat, no relay, the race run in
// the game's own Practice mode with a rewind of the last five minutes. Its game mode (protocol/quickplay/practice.fzmode, a
// `solo` mode) says the rewind's reach, the pause, the save and the countdown (WordsOfTheRace); the mode's block is
// game memory like the rest, so the one undo log below takes it back and a save, a mark on a step, holds it too. Each step's row is the local pad's record as the
// step comes to run, so the run needs nobody; Start pauses, the stick scrubs, Start resumes after a 1 s countdown,
// D-pad right (or the C-stick up) saves and D-pad left (or the C-stick down) loads. Rewind (practice.h) says what each displayed frame does; this file moves
// the game's memory by it.
//
// One memory and one undo log (Session::rollback), started at the race phase's first frame: every step of the
// reach keeps its entry (Rollback::Final drops what is older). The steps' rows and checksums are the kept
// run's (Line): a picture of an earlier moment is made as the replay scrubber makes a standing one, by putting the
// memory back to before the step before it (RestoreTo) and running that step again, silently (the mute word), with
// its row from the line; a later moment is reached by running the steps between again, as extra steps of the frame
// (whose presentation tasks the image leaves out), the last of them drawn. A long way is cut short by the log's
// keys, a whole copy of the race's moment before every KEY_EVERY-th step of the line (Rollback::KeepKey, as the
// replay scrubber keeps its front's): back, from the key above the moment, the log rebased there (Rollback::Rebase),
// through at most a few hundred entries; forwards, or below what the log holds, from the key below it, the log
// rebased there with nothing below it, and at most KEY_EVERY - 1 steps run again. The entries a jump drops are let
// go a few at each later step. So no move costs more however far it reaches (without them a jump forwards across
// the five minutes ran some 18,000 steps again in one frame, about 4 s, and one back put back as many entries, about
// 90 ms). Keys out of the buffer or past a branch go (Rewind::TakeDropped). Every step run again is checked against
// the checksum it had when it first ran: the rewind's determinism, counted for the log. A resume from an earlier
// moment cuts the line there (a branch): the steps after it are no part of the run any more. Their rows and
// checksums are kept aside (the ghost) for as long as the new run's rows are the same: a step resumed with the same
// inputs must come to the same checksum (counted too).
//
// Outside the race phase (the countdown, the results) every step runs on the pad's row and is final at once: the
// phase changes there are not simulated again. The race phase over (the results), the practice ends: the rest of the
// line is final and the results are taken.
//
// What a step takes from outside the undo log is not put back: memory never rolled back (the sound system's), the
// data window. Of the data window the race's end words are cleared on every branch and while the picture stands
// (END_OFFICIAL 0: the image says no "over" on a picture of an earlier moment), as the race's end that came after
// an earlier moment is no part of the run that goes on from it.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "net_internal.h"

#include "files.h"
#include "fzgx/panel.h"
#include "fzgx/practice.h"
#include "mode.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

namespace fzgx::net
{
namespace
{
constexpr u32 SOUNDS_FROM = CONTROL + 492;  // the image's mute word (mute.py): a step below it is silent
constexpr u32 SILENT = 0xFFFFFFFF;
constexpr u32 PAD_STATUS = BSS + 0x998;     // PADStatus of port 0: the buttons (u16), then the stick's x (s8)
constexpr u32 LOG_EVERY = 3600;             // the undo log's size into the log once a minute of the race
constexpr double SLOW_FRAME_MS = 50;        // a displayed frame longer than this is named in the log
constexpr u32 BIG_MOVE = 1000;              // ... and one that put back or ran again this many steps
using Steady = std::chrono::steady_clock;

// A displayed frame's own moves of the memory, for the log: the undo entries put back and the steps run again.
struct Moves
{
  u32 restored = 0, reran = 0, keys = 0, not_yet = 0;
  double restore_ms = 0, key_ms = 0;
};
constexpr u32 NO_KEY = 0xFFFFFFFF;
// The undo log's units older than this many steps below the present are packed on the packer's thread (Rollback::
// PackBehind): a rewind or a jump within it never waits for the packer, and the units below it are unpacked there
// ahead of a rewind that goes on back. 20 s. Tests: FZGX_TEST_PACK_BEHIND=<steps> (0: nothing packed).
constexpr u32 PACK_WINDOW = 1200;
// Reach's answer when the entries the move needs are packed: asked for (Rollback::Fetch), the move not made yet.
constexpr u32 NOT_YET = 0xFFFFFFFE;

u32 PackWindow()
{
  const char* text = std::getenv("FZGX_TEST_PACK_BEHIND");
  return text && *text ? static_cast<u32>(std::strtoul(text, nullptr, 0)) : PACK_WINDOW;
}
// A move back takes the key above the moment when the entries it would put back between the key and the present
// are more than this many; a move forwards takes the key below when more than KEY_EVERY steps lie ahead (fewer run
// again from the present, and the log keeps its entries for the way back).
constexpr u32 BACK_BY_KEY = 2 * practice::KEY_EVERY;

struct Practice
{
  std::unique_ptr<practice::Rewind> rewind;  // from the race phase's first frame
  Rollback::Moment base;                     // the memory at the race phase's first frame (the keys' pages beside)
  practice::Line line{0};
  u32 first = 0;
  bool begun = false, over = false;
  bool last_live = false;      // the frame before ran its step on the pad's row
  bool reruns = false;         // the steps since the last hook were run again (a picture of an earlier moment)
  Row live_row;                // the row the live step ran with
  std::vector<practice::Line::Step> ghost;  // a branch's dropped steps, from ghost_at, while the rows are the same
  u32 ghost_at = 0;
  bool ghost_on = false;
  // for the log
  u32 rerun_checked = 0, rerun_differed = 0, ghost_checked = 0, ghost_differed = 0, live_steps = 0;
  u32 held_frames = 0, restores = 0;
  std::size_t log_most = 0, keys_most = 0, packed_most = 0;
  // a displayed frame's time, hook to hook (with the steps it ran again), and the longest of a frame that moved
  Moves moves, longest_moves;
  Steady::time_point hooked{};
  double longest_ms = 0;
  u32 longest_at = 0, slow_frames = 0, told_moves = 0;
  u32 not_yet_frames = 0;  // frames that showed the moment they were at, a move's packed steps not back yet
  s32 laps_done = 0;  // the seat's laps done at the front, as last seen
  // the menu's demo driven (DriveStart below): the controls the C-stick's (practice::HoldToRewind), the live row the host's
  bool drive = false;
  practice::HoldToRewind hold;
  Row host_row;
  int c_stick_x = 0, c_stick_y = 0;  // (the drive: the C-stick, the host's: the game's pad has it centred while the drive is on)
};

std::unique_ptr<Practice> s_practice;

// The memory back to before step `to` from before `from`, timed for the log. The step the memory is before then: `to`,
// or the log's oldest when it no longer reaches `to` (a packed unit that would not unpack: Rollback::RestoreTo false).
u32 PutBack(Guest& g, Session& s, Practice& p, u32 from, u32 to)
{
  const Steady::time_point began = Steady::now();
  const u32 at = s.rollback.RestoreTo(g, from, to) ? to : std::min(from, s.rollback.Oldest());
  p.moves.restored += from - at;
  p.moves.restore_ms += std::chrono::duration<double, std::milli>(Steady::now() - began).count();
  ++p.restores;
  return at;
}

// The memory from before step `at` to before step `x` by the shortest way the undo log and the keys give: back
// through the log's entries, from the key above `x` when that saves many; forwards from the key below `x` when more
// than a key's spacing lies ahead (the log rebased on the key's moment, holding nothing before it); below what the
// log holds, from the key below. The step the memory is before after the move: the steps from it to `x` are still to
// run. NOT_YET: the entries a way back needs are packed (Rollback::PackBehind) and asked for; nothing moved (`must`: the
// move made all the same, the restore unpacking what it needs: Rollback::RestoreTo's safety net).
u32 Reach(Guest& g, Session& s, Practice& p, u32 at, u32 x, bool must = false)
{
  if (x <= at && x >= s.rollback.Oldest())
  {
    const u32 above = s.rollback.KeyAbove(x);
    const bool by_key = above != NO_KEY && above < at && at - above > BACK_BY_KEY;
    if (!must && !s.rollback.Fetch(g, by_key ? above : at, x))
    {
      ++p.moves.not_yet;
      return NOT_YET;
    }
    if (by_key)
    {
      const Steady::time_point began = Steady::now();
      s.rollback.TakeKey(g, s.rollback, above, p.base);
      s.rollback.Rebase(g, above, true);
      p.moves.key_ms += std::chrono::duration<double, std::milli>(Steady::now() - began).count();
      ++p.moves.keys;
      at = above;
    }
    if (x < at)
      at = PutBack(g, s, p, at, x);
    if (at <= x)
      return x;
    // the log no longer reaches x (a packed unit would not unpack): the memory is a whole moment at `at`, and x is
    // reached from the key below it, as a moment below the log's is
  }
  const u32 below = s.rollback.KeyBelow(x);
  if (x > at && (below == NO_KEY || below <= at || x - at <= practice::KEY_EVERY))
    return at;  // the steps between run again from the present
  if (below == NO_KEY)
  {
    Warn("fzgx: practice: no key at or below step {} (the log holds steps from {} on)", x, s.rollback.Oldest());
    return at;
  }
  const Steady::time_point began = Steady::now();
  s.rollback.TakeKey(g, s.rollback, below, p.base);
  s.rollback.Rebase(g, below, false);
  p.moves.key_ms += std::chrono::duration<double, std::milli>(Steady::now() - began).count();
  ++p.moves.keys;
  return below;
}

// The frame before's time (from its hook to this one), named when it moved the memory and was slow.
void TimeTheFrame(Practice& p, u32 t)
{
  const Steady::time_point now = Steady::now();
  p.not_yet_frames += p.moves.not_yet > 0 ? 1 : 0;
  if (p.hooked != Steady::time_point{} && (p.moves.restored > 0 || p.moves.reran > 0 || p.moves.keys > 0))
  {
    const double ms = std::chrono::duration<double, std::milli>(now - p.hooked).count();
    if (ms > p.longest_ms)
    {
      p.longest_ms = ms;
      p.longest_moves = p.moves;
      p.longest_at = t;
    }
    const bool slow = ms > SLOW_FRAME_MS;
    p.slow_frames += slow ? 1 : 0;
    if ((slow || p.moves.keys > 0 || p.moves.restored >= BIG_MOVE || p.moves.reran >= BIG_MOVE) && ++p.told_moves <= 40)
      Notice("fzgx: practice: a frame took {:.1f} ms before step {}: {} keys taken ({:.1f} ms), {} undo entries put back "
             "({:.1f} ms), {} steps run again{}", ms, t, p.moves.keys, p.moves.key_ms, p.moves.restored, p.moves.restore_ms,
             p.moves.reran, p.moves.not_yet > 0 ? "; a move waited for packed steps" : "");
  }
  p.moves = {};
  p.hooked = now;
}

// The local seat's row: the pad's record, or (tests, Debug::autopilot) "the AI drives" (frame.cpp's AI_DRIVES).
Row PadRow(Guest& g, u32 module)
{
  Row row(RECORD);
  if (TheOptions().debug.autopilot)
    row[1] = 0x80;
  else
    g.CopyFrom(row.data(), module + PAD_RECORD, RECORD);
  return row;
}

// The steps of the line below `below` are final: to the replay, until its player left (session.cpp PlayerLeaves: the
// steps after it are the way back's, and go nowhere).
void WriteFinal(Session& s, Practice& p, u32 below)
{
  const auto steps = p.line.TakeFinal(below);
  if (s.recorder.Ended())
    return;
  for (const auto& [step, kept] : steps)
    s.recorder.WriteStep(kept.row, kept.checksum);
  if (!steps.empty())
    s.recorder.Flush();
}

// The step before the hook ran again: its checksum against the one it had.
void CheckRerun(Guest& g, Practice& p, u32 t)
{
  if (t == 0)
    return;
  const practice::Line::Step* kept = p.line.At(t - 1);
  if (!kept)
    return;
  ++p.rerun_checked;
  const u32 value = Rollback::KeptChecksum(g, t - 1);
  if (value == kept->checksum)
    return;
  if (++p.rerun_differed <= 20)
    Warn("fzgx: practice: step {} run again differs from its first run ({:08x}, first {:08x})", t - 1, value,
         kept->checksum);
}

// The frame before ran step t - 1 on the pad's row: the line takes it, and the rewind its front.
void TookLiveStep(Guest& g, Practice& p, u32 t)
{
  const u32 ran = t - 1;
  const u32 value = Rollback::KeptChecksum(g, ran);
  if (p.ghost_on && ran >= p.ghost_at && ran - p.ghost_at < p.ghost.size())
  {
    const practice::Line::Step& old = p.ghost[ran - p.ghost_at];
    if (old.row == p.live_row)
    {
      ++p.ghost_checked;
      if (old.checksum != value && ++p.ghost_differed <= 20)
        Warn("fzgx: practice: step {} resumed on the same inputs differs from its first run ({:08x}, first {:08x})",
             ran, value, old.checksum);
    }
    else
      p.ghost_on = false;
  }
  if (!p.line.Ran(ran, p.live_row, value))
    Warn("fzgx: practice: step {} could not be kept (the line ends at {})", ran, p.line.End());
  if (p.begun && !p.over)
    p.rewind->Ran(ran);
}

// A stood step's row (practice::Words::stands; Rollback::StandRow): the row before it with the stick byte the mark
// and bytes 2 and 3 the countdown's steps left (0: the pause), so that byte 0, the buttons the step after the pause
// compares with to see a new press, is the last running row's.
Row StandRow(const Practice& p, u32 t, u32 count)
{
  const practice::Line::Step* before = t > 0 ? p.line.At(t - 1) : nullptr;
  Row row = before ? before->row : p.live_row;
  row.resize(RECORD, 0);
  row[1] = static_cast<u8>(game::STAND_MARK);
  row[2] = static_cast<u8>(count >> 8);
  row[3] = static_cast<u8>(count);
  return row;
}

// A step on the pad's row, with its sounds; a stood one on its stand row (`stand`, the countdown's `count`).
void RunLive(Guest& g, Session& s, Practice& p, u32 t, u32 module, bool stand = false, u32 count = 0)
{
  p.live_row = stand ? StandRow(p, t, count) : p.drive ? p.host_row : PadRow(g, module);
  WriteRow(g, s, t, p.live_row);
  g.Write32(SOUNDS_FROM, t);
  g.Write32(END_OFFICIAL, t + 1);
  g.Write32(FINAL_STEPS, t);
  Rollback::Resimulate(g, 0);
  p.last_live = true;
  ++p.live_steps;
}

// A picture of the moment before step `to`: the memory brought to before step to - 1 (from before `at`), and the
// steps from there to it run again, silently, the last drawn.
void ShowMoment(Guest& g, Session& s, Practice& p, u32 at, u32 to)
{
  u32 run_from = std::max(to, p.first + 1) - 1;
  u32 from = Reach(g, s, p, at, run_from);
  if (from == NOT_YET)
  {
    // the steps that way are packed and on their way back: this frame shows the moment the memory is at (the step
    // before it run again, its entry the newest), and the next frame asks again
    run_from = std::max(at, p.first + 1) - 1;
    from = Reach(g, s, p, at, run_from, true);
  }
  const u32 last = std::max(run_from, from);  // (a moment past the memory's: the steps between run first)
  p.moves.reran += last - from + 1;
  g.Write32(STEP, from);
  WriteRow(g, s, from, p.line.At(from) ? p.line.At(from)->row : Row(RECORD, 0));
  g.Write32(SOUNDS_FROM, SILENT);
  g.Write32(END_OFFICIAL, 0);
  Rollback::Resimulate(g, last - from);
  p.reruns = true;
  p.last_live = false;
  ++p.held_frames;
}

// The race's end that came after an earlier moment is not this run's.
void ForgetTheEnd(Guest& g)
{
  g.Write32(END_OVER, 0);
  g.Write32(END_ASKED, 0);
}

// The replay scrubber's bar (fzgx/host.h, ScrubBar), told every frame: the reach, the moment shown, the
// front. The host shows it while the picture stands (`paused`) and lets the sound through while the race runs
// (`heard`). It stands only while paused, never in the countdown: the host lays the game's window again when the
// bar comes or goes, and the picture's window resized holds the game's thread up for 50 to 200 ms (pacing logs of
// a field of 53 to 106 ms 4 to 14 fields after every bar change). After a pause that falls in the
// countdown's standing picture, where nothing moves, and not in the race's first frames; a load's countdown shows
// no bar at all.
void TellTheBar(const Practice& p, u32 shown, bool runs, bool paused, bool stood = false)
{
  ScrubBar bar;
  if (p.rewind && !p.over)  // (places on the timeline: the stood steps left out, Rewind::Timeline)
  {
    const practice::Rewind& r = *p.rewind;
    bar.first = r.Timeline(r.Oldest());
    bar.last = std::max(r.Timeline(r.Front()), bar.first + 1);
    bar.played = r.Timeline(shown);
    bar.buffered = r.Timeline(r.Front());
    bar.saves = r.Said().save;
    bar.save = r.Save() ? r.Timeline(*r.Save()) : NONE_STEP;
  }
  bar.standing = paused;
  bar.heard = runs && !stood;  // (a stood step runs and is not heard: the race stands)
  bar.held = p.hold.Owns();
  TheHost().ReplayBar(bar);
}

// The countdown's figure over the standing picture (fzgx/panel.h): 3, 2, 1 over its second; down otherwise.
void ShowTheCountdown(const practice::Rewind& r, const practice::Frame& frame)
{
  panel::Board& board = panel::TheBoard();
  // (stood steps: the step's own count, this one included; else the frames left after this one)
  const u32 left = r.Said().stands ? frame.count : r.Now() == practice::Mode::Countdown ? r.CountdownLeft() : 0;
  if (left > 0)
    panel::Counting(board, (left * 3 + r.Said().countdown - 1) / r.Said().countdown);
  else if (board.Now() == panel::Shows::Countdown)
    panel::Down(board);
}

// The practice's words: its game mode's; a start with no mode (a launcher's before Practice was a mode), today's.
practice::Words WordsOfTheRace()
{
  const boot::Match* m = boot::Get();
  practice::Words words;
  // a solo mode's own words; a mode of a race with others (practised: files_match.cpp ReadPractice) leaves them
  // Practice's, as a practice with no mode has them
  if (m && m->game_mode && m->game_mode->solo)
  {
    const mode::Package& mode = *m->game_mode;
    words = {mode.rewind, mode.pause, mode.save_state, mode.resume_countdown};
  }
  // the pause as stood steps: the host's way (Host::PracticeStands), which the match wrote into the race block
  // (files.h RACE_STANDS) for the engine to stand the rows
  const u8* stands = m ? m->race.data() + boot::RACE_STANDS : nullptr;
  words.stands = stands && (stands[0] | stands[1] | stands[2] | stands[3]) != 0;
  // tests: FZGX_TEST_PRACTICE_REACH=<steps> cuts the rewind's reach short (a RETRY past the reach without racing for
  // minutes; ~/projects/scene-load/HOST.md P). The reach is the rewind's alone: no step runs otherwise
  if (const char* reach = std::getenv("FZGX_TEST_PRACTICE_REACH"); reach && *reach)
    words.reach = static_cast<u32>(std::strtoul(reach, nullptr, 0));
  return words;
}

void Begin(Guest& g, Session& s, Practice& p, u32 t)
{
  p.begun = true;
  p.first = t;
  // (the drive: two minutes' reach (practice::DRIVE_REACH), Practice's pause, save and countdown, the save and load the
  // C-stick's alone, its D-pad being the course's; the pause the old way, as the demo's race block stands no rows)
  p.rewind = std::make_unique<practice::Rewind>(t, p.drive ? practice::Words{.reach = practice::DRIVE_REACH} : WordsOfTheRace());
  s.rollback.PackBehind(PackWindow());
  if (!s.rollback.Active())
    s.rollback.Start(g);
  // a key's pages are those the log has seen change: none may rest (the scrubber's two logs do the same)
  s.rollback.KeepWatching();
  s.rollback.Keep(g, &p.base);
  Notice("fzgx: practice: the race begins at step {}: Start pauses, the stick scrubs back {} steps at most, {}; the undo "
         "log's copy of the memory takes {:.1f} MiB", t, p.rewind->Said().reach,
         !p.rewind->Said().save ? "no save"
         : p.drive              ? "the C-stick up saves and down loads"
                                : "D-pad right or the C-stick up saves, left or down loads",
         static_cast<double>(s.rollback.TrackedBytes()) / (1 << 20));
}

void End(Guest& g, Session& s, Practice& p, u32 t)
{
  p.over = true;
  const Steady::time_point began = Steady::now();
  const double log_mib =
      static_cast<double>(s.rollback.LogBytes() + s.rollback.KeyBytes() + s.rollback.BehindCounts().packed) / (1 << 20);
  s.rollback.Stop();
  const double stop_ms = std::chrono::duration<double, std::milli>(Steady::now() - began).count();
  WriteFinal(s, p, p.line.End());
  if (s.recorder.IsOpen() && !s.recorder.HasResults())
    s.recorder.TakeResults(g);
  Notice("fzgx: practice: the race phase is over at step {}: every step of the run is final (the undo log and keys, "
         "{:.1f} MiB, let go in {:.1f} ms; {:.1f} ms in all)", t, log_mib, stop_ms,
         std::chrono::duration<double, std::milli>(Steady::now() - began).count());
}

void Frame(Guest& g, Session& s, Practice& p, u32 t)
{
  const u32 module = g.Read32(MODULE_POINTER);
  if (p.reruns)
    CheckRerun(g, p, t);
  else if (p.last_live && t > 0)
    TookLiveStep(g, p, t);
  p.reruns = false;
  const bool race_phase = g.Read16(module + PHASE) == 0x29;
  if (!p.begun && race_phase && !p.drive)
    Begin(g, s, p, t);
  else if (p.begun && !p.over && !race_phase && !p.drive)
    End(g, s, p, t);
  if (!p.begun || p.over)
  {
    if (!p.drive)
      SpectatorFrame(g, s, t, module);  // (the race phase over: a watcher's overlay goes)
    WriteFinal(s, p, t);
    TellTheBar(p, t, true, false);
    return RunLive(g, s, p, t, module);
  }
  s.rollback.SaveStep(g, t, true);
  p.log_most = std::max(p.log_most, s.rollback.LogBytes());
  p.packed_most = std::max(p.packed_most, s.rollback.BehindCounts().packed);
  p.keys_most = std::max(p.keys_most, s.rollback.KeyBytes());
  const u32 machines = g.Read32(module + MACHINES);
  const u32 progress = machines != 0 ? g.Read32(machines + game::MACHINE_PROGRESS) : 0;
  const s32 laps = progress != 0 ? static_cast<s32>(g.Read32(progress + game::PROGRESS_LAPS)) : -1;
  if (p.last_live && laps > p.laps_done)
    Notice("fzgx: practice: lap {} done at step {}", laps, t - 1);
  p.laps_done = p.last_live ? laps : p.laps_done;  // (a branch from before a lap line: that lap is to be done again)
  if (t > p.first && (t - p.first) % LOG_EVERY == 0 && p.last_live)
  {
    const Rollback::Behind b = s.rollback.BehindCounts();
    Notice("fzgx: practice: at step {} ({} laps done) the buffer reaches back {} steps; the undo log holds {:.1f} MiB and "
           "the keys {:.1f} MiB; packed behind {:.1f} MiB in {} units ({:.1f} MiB with the packer; {} packed, {} "
           "unpacked, {:.0f} ms and {:.0f} ms of the packer's thread)",
           t, laps, t - p.rewind->Oldest(), static_cast<double>(s.rollback.LogBytes()) / (1 << 20),
           static_cast<double>(s.rollback.KeyBytes()) / (1 << 20), static_cast<double>(b.packed) / (1 << 20), b.units,
           static_cast<double>(b.flying) / (1 << 20), b.packs, b.unpacks, b.pack_ms, b.unpack_ms);
  }
  practice::Rewind& r = *p.rewind;
  practice::Pad pad;
  pad.buttons = g.Read16(module + PAD_STATUS);
  pad.stick_x = static_cast<std::int8_t>(g.Read8(module + PAD_STATUS + 2));
  if (p.drive)  // (the drive's pad is the menu's: its Start the hand-back; its D-pad the course's: no D-pad save or load)
    pad = {};
  // the C-stick's rewind, save and load, the drive's and every practice's (the host's C-stick: the game reads it centred
  // meanwhile)
  int step = 0;
  // (A, L and R from the host's pad as it is now: the game's record of it is the shown moment's while it stands)
  pad = p.hold.Merge(pad, TheHost().RewindButtons(), p.drive ? p.c_stick_x : TheHost().RewindStick(),
                     p.drive ? p.c_stick_y : TheHost().RewindStickY(), r.Now(), &step);
  if (step != 0)  // (L or R: a frame back or on, shown as a scrub's moment is: silent, never past the front)
    r.StepBy(step);
  // The local racer has finished or is out and the race goes on (a mode whose race waits for every seat): it watches,
  // by the spectator controls of a racer out (spectator_frame.cpp LiveRole: the racer and the camera, no scrub).
  // Their D-pad left and right are the racer before and after, so the practice's save and load are not taken from
  // them while it watches; not while the picture stands (a pause: the pad is the pause's).
  const bool watching = !p.drive && g.Read32(OUT_FRAMES) >= SPECTATE_CUT;
  if (watching)
    pad.buttons &= static_cast<u16>(~(spectator::PAD_LEFT | spectator::PAD_RIGHT));
  if (r.Now() != practice::Mode::Paused && !p.drive)
    SpectatorFrame(g, s, t, module);
  // the bar, pressed or held while the picture stands: the moment under the pointer (the drive's timeline too; a
  // place on the timeline: Rewind::Timeline)
  if (const u32 pointer = TheHost().ReplayScrub(); pointer != NONE_STEP && r.Now() == practice::Mode::Paused)
    r.Seek(r.StepAt(pointer));
  // a pause menu of the host's (Host::PracticeAsk), or the C-stick's "A Resume" clicked: its resume, as Start's or at
  // once (taken every frame, so none waits for a later pause)
  if (const u32 ask = TheHost().PracticeAsk(); r.Now() == practice::Mode::Paused)
    if (ask & (PracticeResume | PracticeResumeNow))
    {
      r.Resume((ask & PracticeResumeNow) != 0);
      Notice("fzgx: practice: the host resumes the race from step {}{}", r.Position(),
             (ask & PracticeResumeNow) != 0 ? " at once" : " after the countdown");
    }
  const practice::Frame frame = r.Next(pad, t);
  if (!p.drive)  // (the drive's bar is read by the host itself: DriveView; Host::ReplayBar is a menu race's)
    TellTheBar(p, frame.step, frame.run, r.Now() == practice::Mode::Paused, frame.stand);
  if (!p.drive)  // (the drive's figure is the host's own: DriveView)
    ShowTheCountdown(r, frame);
  for (const u32 key : r.TakeDropped())  // out of the buffer, or past a branch
    s.rollback.DropKey(key);
  if (frame.saved)
  {
    // the host marks it briefly, where the bar would show it (TellTheBar's span; the drive's is the host's own:
    // DriveView, the board being a race's)
    const u32 first = r.Timeline(r.Oldest()), last = std::max(r.Timeline(r.Front()), first + 1);
    if (!p.drive)
      panel::Saved(panel::TheBoard(), static_cast<u32>(u64{std::clamp(r.Timeline(frame.step), first, last) - first} *
                                                       panel::FULL / (last - first)));
    Notice("fzgx: practice: saved at step {}", frame.step);
  }
  if (frame.loaded)
    Notice("fzgx: practice: loaded the save at step {} (the race was at step {})", frame.step, t);
  if (frame.run)
  {
    if (frame.branch || frame.step != t)
    {
      const u32 reached = frame.step < t ? Reach(g, s, p, t, frame.step) : frame.step;
      if (reached == NOT_YET)
      {
        // the steps back to it are packed and on their way: the moment the memory is at stands this frame, and the
        // next runs on from frame.step (the rewind's front is there now: Racing from its front)
        ForgetTheEnd(g);
        return ShowMoment(g, s, p, t, t);
      }
      if (reached != frame.step)
        Warn("fzgx: practice: the race goes on from step {}, which the log could not reach from step {}", frame.step, t);
      const u32 dropped = p.line.End() > frame.step ? p.line.End() - frame.step : 0;
      p.ghost.clear();
      for (u32 i = frame.step; i < p.line.End(); ++i)
        p.ghost.push_back(*p.line.At(i));
      p.ghost_at = frame.step;
      p.ghost_on = !p.ghost.empty();
      p.line.Cut(frame.step);
      ForgetTheEnd(g);
      Notice("fzgx: practice: the race goes on from step {}; the {} steps after it are dropped", frame.step, dropped);
      t = frame.step;
      g.Write32(STEP, t);
    }
    s.rollback.Final(std::max(r.Oldest(), p.first + 1) - 1);
    WriteFinal(s, p, r.FinalBelow());
    if (r.WantsKey(t))
      s.rollback.KeepKey(g, t, p.base);
    return RunLive(g, s, p, t, module, frame.stand, frame.count);
  }
  ForgetTheEnd(g);
  ShowMoment(g, s, p, t, frame.step);
}

// What the log's packing behind did, for the log (a practice's end, the drive's drop).
void SayPacking(Session& s, const Practice& p)
{
  const Rollback::Behind b = s.rollback.BehindCounts();
  Notice("fzgx: practice: packed behind: {:.1f} MiB at most; {} units packed and {} unpacked ({} asked for by a move), "
         "{:.0f} ms and {:.0f} ms of the packer's thread; {} frames showed the moment they were at while a move's steps "
         "came back; {} units unpacked and {} waits on the game's thread ({:.1f} ms)",
         static_cast<double>(p.packed_most) / (1 << 20), b.packs, b.unpacks, b.asked, b.pack_ms, b.unpack_ms,
         p.not_yet_frames, b.sync_unpacks, b.waits, b.wait_ms);
}

// A step run again between a frame's hooks (a later moment reached): its row from the line, silently.
void Extra(Guest& g, Session& s, Practice& p)
{
  const u32 t = g.Read32(STEP);
  CheckRerun(g, p, t);
  s.rollback.SaveStep(g, t, false);
  WriteRow(g, s, t, p.line.At(t) ? p.line.At(t)->row : Row(RECORD, 0));
  g.Write32(SOUNDS_FROM, SILENT);
}
}  // namespace

void PracticeMemoryMoved()
{
  if (!s_practice || !s_session)
    return;
  Practice& p = *s_practice;
  if (s_session->rollback.Active())
    s_session->rollback.Stop();
  const u32 kept = p.rewind ? p.rewind->Oldest() : 0;
  p.rewind.reset();
  p.begun = false, p.over = false, p.reruns = false;   // (last_live kept: the last step ran live, the line takes it)
  p.ghost.clear(), p.ghost_on = false;
  Notice("fzgx: practice: the race's memory moved (another course): the undo log stops, the rewind (from step {}) "
         "begins again at the next frame",
         kept);
}

bool PracticePaused()
{
  return s_practice && s_practice->rewind && s_practice->rewind->Now() == practice::Mode::Paused;
}


bool StartPractice(Guest& g)
{
  const std::string path = TheOptions().replay_file;
  auto s = std::make_unique<Session>();
  s->practice = true;
  s->seats = {0};
  s->my_seat = 0;
  s->my_index = 0;
  s->phase = Phase::Joined;
  s->go = true;
  s->delay = 0;
  g.Write32(SESSION, 1);
  g.Write32(GATE_ON, 1);
  OpenWorkLog(*s);
  OpenTrace(*s);
  if (!path.empty())
  {
    if (!boot::StartReplay(path))
      Error("fzgx: cannot start the replay {}", path);
    if (!s->recorder.Open(path))
      Error("fzgx: cannot record the replay to {}", path);
  }
  s_practice = std::make_unique<Practice>();
  Notice("fzgx: practice session: one seat, no relay; each step's row is the pad's");
  s_session = std::move(s);
  return true;
}

void PracticeHook(Guest& g, Session& s, bool extra)
{
  if (!s_practice)
    return;
  if (extra)
    return Extra(g, s, *s_practice);
  TimeTheFrame(*s_practice, g.Read32(STEP));
  Frame(g, s, *s_practice, g.Read32(STEP));
}

void PracticeLeaves(Session& s)
{
  if (s_practice)
    WriteFinal(s, *s_practice, s_practice->line.End());
}

void PracticeEnd(Session& s)
{
  if (!s_practice)
    return;
  Practice& p = *s_practice;
  WriteFinal(s, p, p.line.End());
  const practice::Counts c = p.rewind ? p.rewind->Count() : practice::Counts{};
  Notice("fzgx: practice: {} steps kept in the run, {} live steps; pauses {}, branches {}, saves {}, loads {}, saves "
         "expired {}, dropped {}; {} frames showed an earlier moment, {} restores",
         p.line.End(), p.live_steps, c.pauses, c.branches, c.saves, c.loads, c.saves_expired, c.saves_dropped,
         p.held_frames, p.restores);
  Notice("fzgx: practice: steps run again: {} checked against their first run, {} differed; steps resumed on the same "
         "inputs: {} checked, {} differed; the undo log held {:.1f} MiB at most",
         p.rerun_checked, p.rerun_differed, p.ghost_checked, p.ghost_differed,
         static_cast<double>(p.log_most) / (1 << 20));
  Notice("fzgx: practice: the longest frame that moved the memory took {:.1f} ms (before step {}): {} keys taken, {} "
         "undo entries put back ({:.1f} ms), {} steps run again; {} frames over {:.0f} ms; the keys held {:.1f} MiB at most",
         p.longest_ms, p.longest_at, p.longest_moves.keys, p.longest_moves.restored, p.longest_moves.restore_ms,
         p.longest_moves.reran, p.slow_frames, SLOW_FRAME_MS, static_cast<double>(p.keys_most) / (1 << 20));
  SayPacking(s, p);
  s_practice.reset();
}
}  // namespace fzgx::net

namespace fzgx::net
{
// The menu's demo driven, rewound (port/native/menu/README.md "Rewinding the drive"; the owner, 2026-11-19: "the main
// menu should have the ability to rewind as well. Maybe the C-Stick to do this? Only when driving of course. It should
// pass as an easy to enter practice mode"). The same Practice as above over the demo race, which is no session of the
// core's: a Session of its own (one seat, no relay, no recorder, never s_session, so the program sees no race of the
// core's), begun at the step the player takes the seat (its first moment the earliest any rewind reaches) and dropped
// with every entry and key when the seat goes back. Its controls are the C-stick laid on Practice's own
// (practice::HoldToRewind); the row of a step run live is the host's (the pad's record while driving; the CPU's "the AI drives"
// in the frame that gives the seat back); a step run again takes its row from the line as in any practice.
namespace
{
std::unique_ptr<Session> s_drive_session;
std::unique_ptr<Practice> s_drive;
}  // namespace

bool DriveOn()
{
  return s_drive != nullptr;
}

void DriveStart(Guest& g)
{
  if (s_drive)
    return;
  const u32 t = g.Read32(STEP);
  s_drive_session = std::make_unique<Session>();
  Session& s = *s_drive_session;
  s.practice = true;
  s.seats = {0};
  s.my_seat = 0;
  s.my_index = 0;
  s.go = true;
  s.delay = 0;
  s_drive = std::make_unique<Practice>();
  Practice& p = *s_drive;
  p.drive = true;
  p.line = practice::Line(t);
  // what a restore leaves (the sound system's memory and the rest: the host's list, read as the undo log starts); none
  // listed, a rewind would put the music's players back as the race (2026-11-19: "Rewinding broke the music")
  if (g.Read32(UNTRACKED) == 0)
    Notice("fzgx: drive: warning: no memory is listed as never rolled back: a rewind puts the sound system back too");
  Begin(g, s, p, t);
  Notice("fzgx: drive: the rewind begins at step {} (the C-stick rewinds while driving, {} steps back at most; up saves, "
         "down loads)", t, p.rewind->Said().reach);
}

void DriveHook(Guest& g, bool extra, const u8* row, int c_stick_x, int c_stick_y)
{
  if (!s_drive)
    return;
  Session& s = *s_drive_session;
  Practice& p = *s_drive;
  ChecksumPrevious(g, s, extra);
  if (extra)
    return Extra(g, s, p);
  if (row)
    p.host_row.assign(row, row + RECORD);
  p.c_stick_x = c_stick_x, p.c_stick_y = c_stick_y;
  TimeTheFrame(p, g.Read32(STEP));
  Frame(g, s, p, g.Read32(STEP));
}

bool DriveGiveBack()
{
  if (!s_drive || !s_drive->rewind || s_drive->rewind->Now() == practice::Mode::Racing)
    return false;
  practice::Rewind& r = *s_drive->rewind;
  Notice("fzgx: drive: the seat goes back at step {} while the picture stands at {}: the race runs on from there at once",
         r.Front(), r.Position());
  r.Resume(true);
  return true;
}

void DriveStop()
{
  if (!s_drive)
    return;
  Practice& p = *s_drive;
  const practice::Counts c = p.rewind ? p.rewind->Count() : practice::Counts{};
  Notice("fzgx: drive: the rewind is dropped ({} live steps; rewinds {}, branches {}, saves {}, loads {}, saves expired "
         "{}, dropped {}; {} frames showed an earlier moment; steps run again: {} checked, {} differed; resumed on the same "
         "inputs: {} checked, {} differed; the undo log held {:.1f} MiB and the keys {:.1f} MiB at most; the longest frame "
         "that moved the memory {:.1f} ms)",
         p.live_steps, c.pauses, c.branches, c.saves, c.loads, c.saves_expired, c.saves_dropped, p.held_frames,
         p.rerun_checked, p.rerun_differed, p.ghost_checked,
         p.ghost_differed, static_cast<double>(p.log_most) / (1 << 20), static_cast<double>(p.keys_most) / (1 << 20),
         p.longest_ms);
  SayPacking(*s_drive_session, p);
  if (s_drive_session->rollback.Active())
    s_drive_session->rollback.Stop();
  s_drive.reset();
  s_drive_session.reset();
}

bool DriveView(u32* first, u32* front, u32* shown, int* mode, u32* figure, u32* save)
{
  if (!s_drive || !s_drive->rewind)
    return false;
  const practice::Rewind& r = *s_drive->rewind;
  *first = r.Timeline(r.Oldest()), *front = r.Timeline(r.Front()), *shown = r.Timeline(r.Position());
  *save = r.Save() ? r.Timeline(*r.Save()) : NONE_STEP;  // (the one save, on the timeline: Practice's mark)
  *mode = static_cast<int>(r.Now());
  // the countdown's figure as the practice's board shows it (ShowTheCountdown): 3, 2, 1 over its second
  const u32 left = r.Now() == practice::Mode::Countdown ? r.CountdownLeft() : 0;
  *figure = left > 0 ? (left * 3 + r.Said().countdown - 1) / r.Said().countdown : 0;
  return true;
}
}  // namespace fzgx::net
