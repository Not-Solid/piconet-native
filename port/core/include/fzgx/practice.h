// Practice with rewind: a solo race in the game's own Practice mode, with a rolling buffer of
// the last five minutes. Start pauses; while paused the player scrubs back with the replay scrubber's bar or with the
// stick; Start again resumes after a 1 s countdown, and resuming from an earlier moment branches: the later buffer
// is dropped. One save, UnclePunch's way: D-pad right saves, D-pad left loads (with the countdown too). The save is a
// mark on a step inside the buffer: once the race has run five minutes past it, it is gone.
//
// This is the decision alone, as plain numbers with no game in it, so that the buffer's reach, the save's expiry,
// the branch and the stick's curve are tested without one (tests/test_practice.cpp). The session that moves the
// game's memory by it (the scrubber's keys and logs) asks it, a displayed frame at a time, what that frame does.
//
// Steps are the session's (0 at the relay's go, or the practice's own go). "The moment before step t" is the memory
// after step t - 1 has run: what a key of step t holds, and what the picture at position t shows.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace fzgx::practice
{
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u8 = std::uint8_t;

constexpr u32 WINDOW = 18000;    // the rewind's reach in steps: five minutes at 60 steps a second
constexpr u32 MOST_REACH = 18000;  // the most a game mode's `rewind` may say (protocol modes.toml, setup word 27)
// the menu's drive's reach (practice_session.cpp Begin; the owner, 2026-11-20: "Menu I think max 2 minute"): two minutes
// at 60 steps a second. Practice and Solo keep WINDOW. The undo log grows with the reach (some 130 KiB a step of the
// demo's race), so the drive's log and keys stop at two minutes' worth
constexpr u32 DRIVE_REACH = 7200;
// a whole copy of the race's memory every so many steps (as the scrubber keeps its front's): a long move runs at most
// KEY_EVERY - 1 steps again, some 14 ms at 64 (a step run again: about 0.24 ms, Green Plant Spiral, alone; at 128 a
// frame took 30 to 34 ms), and the keys take about 0.8 MiB each (some 220 MiB over five minutes)
constexpr u32 KEY_EVERY = 64;
constexpr u32 COUNTDOWN = 60;    // displayed frames between the resume and the race running on (1 s)

// The pad as the game reads it (PADStatus, main.rel .bss 0x998: the buttons, then the stick): the player's own
// controls as the launcher maps them onto the GameCube's.
constexpr u16 BUTTON_LEFT = 0x0001;   // D-pad left: load (and the C-stick down: HoldToRewind)
constexpr u16 BUTTON_RIGHT = 0x0002;  // D-pad right: save (and the C-stick up: HoldToRewind)
constexpr u16 BUTTON_START = 0x1000;  // pause, resume
struct Pad
{
  u16 buttons = 0;
  int stick_x = 0;  // as the game keeps it after PADClamp: its own dead zone of 15 taken off, about 56 at full tilt
};

// The stick's scrub speed: steps a displayed frame, signed (left goes back). Nothing inside the dead zone; past it a
// quarter of the race's speed, rising evenly to the race's own speed at half tilt (easy to hold at slow speeds),
// then faster and faster to eight times at full tilt. The stick is the game's clamped one (.bss 0x998, after
// PADClamp): the SDK's dead zone (15 of the raw value) is already gone, and the
// octagon's edge is about 56 to either side (57 seen in practice run pr-1, as 1.4x at "full tilt"
// with the raw value's range here), so a small dead zone of its own and the full speed at 54.
constexpr int STICK_DEAD = 3;
constexpr int STICK_FULL = 54;
constexpr double SLOWEST = 0.25, HALF_TILT = 1.0, FASTEST = 8.0;
double ScrubSpeed(int stick_x);

// What a practice's game mode gives it (the setup words rewind, pause, save_state, resume_countdown; mode.h). As they
// stand here: a practice with no game mode, today's words of practice.fzmode.
struct Words
{
  u32 reach = WINDOW;         // the rewind's reach in steps; 0: no way back
  bool pause = true;          // Start pauses
  bool save = true;           // D-pad right (or the C-stick up) saves, D-pad left (or the C-stick down) loads
  u32 countdown = COUNTDOWN;  // displayed frames between a resume or a load and the race running on
  // The pause as stood steps (Host::PracticeStands; port/native/menu/README.md "The pause as stood steps"): a paused
  // frame at the front runs a step of its own whose row stands it (the race does not move), and so does each frame of
  // the countdown; they are steps like any other: the line, the reach, the recording keep them. A resume from an
  // earlier moment branches at once, and its countdown is stood steps from there. Off: the pause stands the picture
  // by putting the memory back each frame, the countdown in displayed frames, and the branch at its end.
  bool stands = false;
};

enum class Mode
{
  Racing,     // the race runs at the front
  Paused,     // the picture stands at the position; the stick and the bar move it
  Countdown,  // the second before the race runs on from the position
};

// What one displayed frame does.
struct Frame
{
  bool run = false;     // the race runs its next step, `step`; else the frame shows the moment before `step`
  u32 step = 0;
  bool branch = false;  // (with run) the buffer from `step` on was dropped: the race runs on from an earlier moment
  bool saved = false;   // the save was set in this frame
  bool loaded = false;  // the save was loaded in this frame (its countdown begins)
  // (Words::stands, with run) the step's row stands it: a paused frame at the front, or one of the countdown's, whose
  // steps left (counting this one) are `count` (0: the pause itself)
  bool stand = false;
  u32 count = 0;
};

struct Counts
{
  u32 pauses = 0, branches = 0, saves = 0, loads = 0, saves_expired = 0, saves_dropped = 0;
};

class Rewind
{
public:
  // `first`: the race's first step, the earliest any rewind reaches and the step keys are counted from
  explicit Rewind(u32 first = 0, Words words = {}) : m_words(words), m_first(first), m_front(first), m_position(first) {}

  // A displayed frame, with the pad as it reads now: what the frame does. `at`: the step the memory is before now (with
  // Words::stands: a step runs at the front only from the front's own memory; elsewhere the frame shows the front
  // first and runs nothing, and the next frame runs it). NOT_KNOWN: at the front.
  static constexpr u32 NOT_KNOWN = 0xFFFFFFFF;
  Frame Next(const Pad& pad, u32 at = NOT_KNOWN);
  // The race ran the step `step` at the front (it must be the front: anything else is ignored and counted). With
  // Words::stands a stood step runs at the front while paused or counting down too.
  void Ran(u32 step);
  // The replay scrubber's bar while paused: the picture moves to `step`, kept inside the buffer (a stood step's moment
  // is the next race moment's: it goes there).
  void Seek(u32 step);
  // While paused: the picture `by` race moments back (-) or on (+), within the buffer (L and R: a frame).
  void StepBy(int by);

  // The timeline (owner, 2026-11-19: "the timeline shows and seeks over the race's own steps only"): with
  // Words::stands a paused frame at the front and each frame of a countdown is a step of its own where nothing moves
  // (stood); they stay steps everywhere else (the line and the replay, the keys, the reach), but the timeline leaves
  // them out. Timeline(step): the step's place on it, the stood steps below it not counted (a stood step's place is
  // the race moment after its stretch, which looks the same); StepAt(place): the step a place shows, the last of its
  // stood stretch's moments. The bar, the scrub and L and R move over places, so a pause or a countdown is never a
  // stretch of frozen moments to pass through. Without stood steps they are the steps themselves.
  u32 Timeline(u32 step) const;
  u32 StepAt(u32 place) const;
  // The host's own resume while paused (Host::PracticeAsk: a pause menu of the host's, which holds the pad meanwhile):
  // as Start, the countdown first; `now`: no countdown, the race runs on from the position in this frame (Next).
  // Nothing while not paused, but for `now` in a countdown of the pause the old way (no Words::stands: the drive's,
  // practice_session.cpp DriveGiveBack): the countdown ends, the race runs on from the position in this frame.
  void Resume(bool now);

  Mode Now() const { return m_mode; }
  u32 First() const { return m_first; }
  u32 Front() const { return m_front; }  // every step below it has run
  // the earliest moment: the reach back from the front, never below a moment that has already left the buffer (a
  // branch moves the front back, but what fell out of the buffer before it stays out)
  u32 Oldest() const { return std::max(m_gone, m_front - m_first > m_words.reach ? m_front - m_words.reach : m_first); }
  // the earliest moment the picture stands on and a resume runs from (Seek, the stick, a load). With Words::stands one
  // step above the race's first: a moment is shown by running the step before it (practice_session.cpp ShowMoment), the
  // first has none, so the memory never stood at it and a resume from it waited for ever (the pause menu's RETRY,
  // 2026-11-18: the race stood at its start until the next pause)
  u32 Earliest() const { return m_words.stands ? std::min(std::max(Oldest(), m_first + 1), m_front) : Oldest(); }
  const Words& Said() const { return m_words; }
  u32 Position() const;                  // the moment the picture shows (the front while racing)
  std::optional<u32> Save() const { return m_save; }
  u32 CountdownLeft() const { return m_countdown; }
  const Counts& Count() const { return m_counts; }
  u32 Misses() const { return m_misses; }

  // Keys. A key is taken before a step that WantsKey; a long move to the moment before `step` starts from a key: back,
  // from the one above it, through the undo log's entries; forwards, from KeyFor(step), running the steps from there
  // (their inputs: the session's log; practice_session.cpp, Reach). Keys that went out of the buffer, or past a
  // branch, are handed out once by TakeDropped. Steps below FinalBelow can no longer change: the replay may write them.
  bool WantsKey(u32 step) const { return step >= m_first && (step - m_first) % KEY_EVERY == 0; }
  u32 KeyFor(u32 step) const { return step < m_first ? m_first : step - (step - m_first) % KEY_EVERY; }
  std::vector<u32> TakeDropped();
  u32 FinalBelow() const { return Oldest(); }

private:
  Frame NextStands(const Pad& pad, u32 at);
  double Scrubbed(double speed, u32 lowest) const;  // the position after a scrub of `speed` steps, over places
  void Expire();
  void Branch(u32 at);
  void Load();
  bool Pressed(u16 button) const { return (m_buttons & button) != 0 && (m_before & button) == 0; }

  Words m_words;
  u32 m_first, m_front;
  u32 m_gone = 0;     // every moment below it has left the buffer for good
  double m_position;  // while paused or counting down: fractional, so slow scrubs move by quarters of a step
  Mode m_mode = Mode::Racing;
  u32 m_countdown = 0;
  bool m_resume_due = false;  // (Words::stands) a resume or a load to begin: its branch, then its countdown
  std::optional<u32> m_save;
  u16 m_buttons = 0, m_before = 0;
  std::vector<u32> m_kept;     // keys taken (their steps, ascending), as far as this knows
  std::vector<u32> m_dropped;  // keys to let go
  struct Stood
  {
    u32 begin, end;  // the stood steps [begin, end)
  };
  std::vector<Stood> m_stood;  // ascending, apart; those that left the buffer are counted in m_stood_gone
  u32 m_stood_gone = 0;
  Counts m_counts;
  u32 m_misses = 0;
};

// The C-stick's rewind, the drive's and every practice's (port/native/menu/README.md "Rewinding with the C-stick"; the
// owner, 2026-11-19): hold the C-stick left and the race stands and scrubs back, at Practice's speeds (ScrubSpeed: the
// C-stick's range brought to the main stick's); right goes forward again, never past the front. Let go: the picture
// stays at the moment shown ("It should require you to press A still to resume"); the C-stick scrubs again from there.
// A resumes (Start to the rewind: its countdown, then the race runs on, from an earlier moment by a branch). L and R
// step one frame (a step, 1/60 s) back and on ("L & R should advance or rewind 1 frame"), held: again after
// STEP_DELAY frames, then every STEP_EVERY. Tilted in the countdown: it stands again where it was. Racing with the
// C-stick at rest, or in a pause that is not the C-stick's (Start's, with its menu), the player's pad is the rewind's
// as ever; Start while the C-stick's picture stands makes that pause Start's (its menu opens over it). A Start is a press, so one asked the frame after another waits a frame (the Rewind takes a press only after
// a frame without it).
//
// The C-stick given is the game's own clamp of it (PADClamp, the SDK's C-stick region: 15 of the raw value off, then
// the octagon of 59; app_pad.c), never the raw value: a GameCube controller's C-stick rests a few counts off its
// origin, and the rewind once took that rest for a tilt (owner 2026-11-19: "it would just get stuck on the rewind").
// A tilt takes a clear push: half the clamped throw (C_STICK_START) to begin, and it lasts until the stick is back
// under a quarter (C_STICK_RELEASE). The same for every pad (the GC adapter, SDL's controllers, the keyboard pad):
// all come through the same clamp. And a race never begins in a rewind: a C-stick held as the practice or the drive
// begins counts only once it has been seen at rest.
//
// The C-stick's up saves and its down loads (the coordinator, 2026-11-20, for the owner's "we need save states ... c stick
// up and down?"): the save and load of Practice's D-pad (BUTTON_RIGHT, BUTTON_LEFT, held while the C-stick is held, so
// Rewind::Next takes one press a push), in the drive (whose D-pad is the course's) and in every practice beside the
// D-pad's. A push up or down is the same clear push as the across tilt (C_STICK_START to begin, under C_STICK_RELEASE to
// end) along the axis it is most along: the one that began holds until it ends, so a push up never rewinds and a
// rewind never saves. Not in a frame that carries Start (the Rewind takes one press a frame, the save first): it waits a
// frame.
constexpr int C_STICK_THROW = 59;    // the clamp's reach to either side (the SDK's C-stick region: 59)
constexpr int C_STICK_START = 30;    // a tilt begins at half the throw
constexpr int C_STICK_RELEASE = 15;  // and ends under a quarter (hysteresis)
constexpr int C_STICK_FULL = 52;     // read as the main stick's full tilt (short of 59: every pad's octagon reaches it)
constexpr u16 PAD_A = 0x0100, PAD_L = 0x0040, PAD_R = 0x0020;   // the game's pad (PADStatus buttons)
constexpr int STEP_DELAY = 21, STEP_EVERY = 4;   // L or R held: 0.35 s, then 15 steps a second
class HoldToRewind
{
public:
  // This frame's pad for Rewind::Next: `pad` the player's own (Start's pause menu, the D-pad's save and load; the
  // drive's: none), `buttons` the game's pad (A, L, R), `c_stick_x` and `c_stick_y` the C-stick as the game clamps it
  // (-59..59; y up positive), `now` the rewind's mode. *step: -1 or 1, a frame back or on to show (Rewind::Seek), else 0.
  Pad Merge(const Pad& pad, u16 buttons, int c_stick_x, int c_stick_y, Mode now, int* step);
  // the picture stands or counts down for the C-stick (no pause menu of the host's then)
  bool Owns() const { return m_own; }

private:
  bool m_started = false;  // the last pad held Start
  bool m_own = false;      // the rewind is the C-stick's (from its tilt while racing until the race runs on at rest)
  bool m_a_was = false;    // A held the frame before (a press resumes)
  bool m_menu_was = false; // the player's Start held the frame before (a press gives the pause to Start's menu)
  bool m_menu_held = false; // that press still held: kept from the rewind (no resume)
  int m_lr = 0;            // frames L or R has been held
  bool m_tilt = false;     // the C-stick tilted across (from C_STICK_START until it is back under C_STICK_RELEASE)
  int m_upright = 0;       // ... or up (1: save) or down (-1: load), the same way
  bool m_rested = false;   // the C-stick has been seen at rest since this began (no rewind, save or load before)
  Pad Across(const Pad& pad, u16 buttons, int c_stick_x, Mode now, int* step);   // (Merge's: the rewind's own part)
};

// The run kept for the replay: one unbroken line of inputs from the race's first step, each step's row and the
// checksum after it. A step run again after a branch takes its place; a branch cuts the line where it went back to,
// so rewinds and loads leave nothing in it. Steps below the buffer's oldest moment can no longer change: they are
// handed to the recorder once, in order (TakeFinal); the rest when the session ends (TakeAll).
class Line
{
public:
  struct Step
  {
    std::vector<u8> row;
    u32 checksum = 0;
  };
  explicit Line(u32 first = 0) : m_first(first), m_written(first) {}
  // the step `step` ran with `row`: it extends the line, or replaces the step after a branch (false: a step past the
  // line's end, or one already handed to the recorder)
  bool Ran(u32 step, std::vector<u8> row, u32 checksum);
  void Cut(u32 at);  // the race goes on from the moment before `at`: steps from it on are gone
  u32 End() const { return m_first + static_cast<u32>(m_steps.size()); }
  u32 Written() const { return m_written; }
  const Step* At(u32 step) const;
  // the steps from Written() up to `below` (never past the line's end), each once
  std::vector<std::pair<u32, Step>> TakeFinal(u32 below);
  std::vector<std::pair<u32, Step>> TakeAll() { return TakeFinal(End()); }

private:
  u32 m_first, m_written;
  std::vector<Step> m_steps;  // from m_first; those below m_written are kept too (the session reads them back)
};
}  // namespace fzgx::practice
