// The host-side core of the F-Zero GX online mod: what it needs from the
// program that runs the game. One implementation per host: the ModernGekko adapter (port/moderngekko) and the test
// host (tests/). Nothing in the core includes an emulator's header.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fzgx
{
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using s16 = std::int16_t;
using s32 = std::int32_t;

// The console's field, 59.94 a second (16.683 ms): the length of a displayed frame, and of a step of the race on the
// schedule (schedule.cpp; the relay's frames come at the same rate, Online.Server ServerOptions.FrameRateNumerator).
// Not what turns a rule's time into steps: that is race_rules::STEPS_A_SECOND, 60, held in every race and recording.
constexpr double FIELD_MS = 1000.0 * 1001.0 / 60000.0;

enum class LogLevel
{
  Notice,
  Warning,
  Error,
};

// A running race's relay heard nothing from (port/core session.cpp WatchTheRelay), told on the game's thread: once
// it has said nothing for a second (lost), again each time the whole seconds left of its count change, when the race
// is left for it (left: the game asked to stop, as the window's stop), and once when it is heard again (lost false).
// The race meanwhile stands (its frames held, drawn: frame.cpp) or, in lockstep, waits. A host shows it to the player.
struct RaceLink
{
  bool lost = false;
  bool left = false;
  u32 silent_ms = 0;  // how long the relay has said nothing
  u32 left_ms = 0;    // until the race is left (0 once it is)
};

// The replay scrubber (Options::replay_scrubber): what the bar under a playback's picture shows, given once a
// displayed frame (Host::ReplayBar). Steps are the race's, counted from the relay's go.
struct ScrubBar
{
  u32 first = 0, last = 1;   // the race: its first step, and its last (the recording's last until the end is found)
  u32 played = 0;            // the step shown
  u32 buffered = 0;          // the front edge: every step below it can be shown at once
  bool standing = false;     // the picture stands: paused, at the end, or waiting for the buffer to reach a jump
  bool beyond = false;       // the pointer of a scrub is beyond what can be shown
  bool end_known = false;    // `last` is the replay's end
  bool heard = false;        // the replay plays forward at its own pace: the only time its sound is heard
  bool held = false;         // a practice's picture stands or counts down for the C-stick's rewind (no pause menu)
  bool saves = false;        // a practice's save and load are on (its words: practice::Words::save)
  u32 save = 0xFFFFFFFF;     // ... and its one save, a place on the timeline as `played` (0xFFFFFFFF: none now)
  u32 laps = 0;              // lap marks: the steps at which the leader completed each lap, so far
  std::array<u32, 16> lap_at{};
};

// The scrubber's keys, pressed in the game's window (Host::ReplayKeys): each press, and each repeat of a key held down
// where it says so, at the system's key-repeat rate.
enum ReplayKey : u32
{
  KeyPause = 1,         // Space: pause or play
  KeyBack = 2,          // Left (repeats): five seconds back, playing or paused as before
  KeyAhead = 4,         // Right (repeats): five seconds on, playing or paused as before
  KeyFirst = 8,         // Home: the race's first step
  KeyLast = 16,         // End: the newest step buffered, or the replay's end
  KeyFrameAhead = 32,   // . (repeats): one frame on, paused (a replay that plays is paused first)
  KeyFrameBack = 64,    // , (repeats): one frame back, paused
  KeyRacerBack = 128,   // [ : the racer before (the race view; as the D-pad's left)
  KeyRacerAhead = 256,  // ] : the next racer (the race view; as the D-pad's right)
};

// What a host's pause menu asks of a practice that stands (Host::PracticeAsk): resume as Start does (its countdown), or
// resume at once (no countdown: a retry from the race's first moment, a quit).
enum PracticeAskBits : u32
{
  PracticeResume = 1,
  PracticeResumeNow = 2,
};

// The racer timeline under the replay bar (timeline.cpp): the race's events as the
// front edge found them, read from the machines' blocks after each buffered step, and each racer's energy, place
// and whether the computer drives it every SAMPLE_EVERY steps. Given to the host when it changed (Host::ReplayTimeline).
struct TimelineEvent
{
  enum Kind : u8 { KO = 1, Out, Retired, Finish, Lap, Lead, FastLap, Rail, Hit };
  u32 step = 0;     // the step whose run made it: its picture is the first to show it
  u8 kind = 0;
  u8 racer = 0;     // the racer it happened to (the victim of a KO, the new leader; of a hit, the lower seat)
  u8 other = 0xFF;  // the attacker of a KO, the leader before a lead change, the other machine of a hit; 0xFF: none
  u8 place = 0;     // the racer's place then (finish, lap), 1 first; 0: not known. A rail hit: how (timeline_hits.cpp)
  u32 value = 0;    // finish: the race time, ms; lap: the lap completed; fastest lap: its time, ms; a rail hit or a
                    // hit: the same hits folded into it (within a second of it)
};
struct Timeline
{
  static constexpr u32 MOST = 30;
  static constexpr u32 SAMPLE_EVERY = 32;  // steps between two samples of every racer
  u32 version = 0;            // grows with every change
  u32 first = 0;              // the race's first step (the bar's)
  u32 go = 0xFFFFFFFF;        // the step the race clock started at (GO)
  u32 racers = 0;
  u32 front = 0;              // the steps below it are buffered, and read
  u32 colour[MOST] = {};      // 0xRRGGBB, the seat's colour from the race's set-up; bit 24: a stand-in colour
  u32 end[MOST] = {};         // the step a racer's row stops at (finished or out); 0xFFFFFFFF: still racing
  u8 order[MOST] = {};        // the racer of each place: finished first, then racing, then out (final once settled)
  u8 out[MOST] = {};          // 1: the racer is out (its row ends with its death)
  char names[MOST][16] = {};  // the seat's name from the race's set-up (letters, digits and a few signs only)
  std::vector<TimelineEvent> events;  // by step
  // every SAMPLE_EVERY steps from `first`, one byte a racer: its energy, 0 to 127 of its most; bit 7: the computer
  // drives it; and its place then (1 first)
  std::vector<u8> samples, places;
};

// The advanced spectator controls (fzgx/spectator.h, spectator_frame.cpp): what the overlay over the game's picture
// shows, given once a displayed frame of a race watched (Host::SpectatorShow), and what its mouse asked for since the
// last ask (Host::SpectatorClicks). Picture only: the overlay reads these numbers, never the game.
struct SpectatorRow
{
  u8 seat = 0, rank = 0, laps = 0;
  bool out = false, finished = false;
  bool pickable = true;  // a watcher may follow it (spectator::Pickable): not a racer out whose body is gone
  float energy = 0;  // 0 to 1
  // the observer HUD's (fzgx/observer.h): the seat's colour (0xRRGGBB) and name from the race's set-up, else its
  // machine's name; its gap to the leader (observer::Gap: kind, milliseconds, laps)
  u32 colour = 0;
  char name[16] = {};
  u8 gap_kind = 0;
  u32 gap_ms = 0, gap_laps = 0;
};
// The racer followed, for the observer HUD's racer card.
struct SpectatorCard
{
  char machine[24] = {};  // its machine's name, as the game holds it
  float speed = 0;        // km/h
  u32 lap = 0;            // the lap it is on, 1 first (at most the race's laps)
  u32 lap_ms = 0;         // the time of that lap so far; finished: its race time
};
struct SpectatorShow
{
  bool on = false;          // a race is watched: the overlay may be drawn
  bool overlay = true;      // not the clean picture (view): the course map is shown
  u32 view = 0;             // what is drawn over the picture (spectator::View): Z or the mode button, round
  u32 role = 0;             // who watches (spectator::Role): a spectator, a replay, a racer knocked out
  u32 own = 0xFFFFFFFF;     // a racer knocked out: its own seat
  bool may_scrub = false;   // a spectator or a replay; a knocked-out racer has no scrub, pause or live
  u32 follow = 0xFFFFFFFF;  // the racer followed
  u32 how = 0;              // 0 chosen, 1 the leader, 2 the closest battle
  u32 kind = 0;             // the camera kind (spectator::Kind); kind_chosen: the watcher picked one
  bool kind_chosen = false;
  u32 kinds = 0;            // the kinds the course allows (bits)
  bool follow_others = true;
  u32 lap = 0, laps = 0;    // the leader's lap (1 first) and the race's laps (0: a free run)
  u32 racing = 0;           // racers still racing (neither out nor finished)
  SpectatorCard card;       // the racer followed
  u32 count = 0;            // rows, in race order
  std::array<SpectatorRow, 30> rows{};
};
struct SpectatorClick
{
  u32 follow = 0xFFFFFFFF;  // a racer clicked (a standings row; a timeline lane or circle)
  int kind = -1;            // a camera kind's button
  bool overlay = false;     // the overlay's mode button: the next view (as Z)
  bool leader = false;      // its Leader button (as X)
  bool battle = false;      // its Battle button (as Y)
  u32 jump = 0xFFFFFFFF;    // a step to jump to (an event on the timeline: spectators and replays only)
};

// Piconet TV's race for the stream's overlay (tv_show.cpp; the overlay's README "The live feed"): a watched race read
// once a displayed frame, in the words of no one mode (the mode's places, its clock, its board's columns, its tags,
// WARNING and DISTANCE as its displays hold them), given to a host whose TvPicture() says it is the TV. Picture only:
// these numbers are read from the race, nothing of it is written.
struct TvRow
{
  u8 seat = 0;
  u8 place = 0;               // the mode's own place, 1 first (the standing's rank: the mode's places where it sets them)
  u8 lap = 0;                 // the lap it is on, 1 first (a race with laps; 0 none)
  bool out = false, finished = false, warning = false;
  u32 time_ms = 0;            // finished: its finishing time
  s32 gap_ms = -1;            // ms behind the leader (observer::GapOf); -1: none (the leader is 0)
  s32 lives = -1;             // lives left, this machine included (the mode's spare machines + 1); -1: no lives shown
  float at = -1;              // 0 to 1 along the lap; -1 not known
  char mark[16] = {};         // the mode's tag on it ("CROWN"); empty: none
  char cells[3][16] = {};     // the mode's columns (TvShow head), as text
};
struct TvCar
{
  u32 seat = 0xFFFFFFFF;      // 0xFFFFFFFF: no racer followed
  float speed = 0;            // km/h as the speedometer
  float energy = 0;           // 0 to 1 of its full energy
  bool boost = false;
  s32 lives = -1;
  bool gap = false;           // the comparison the mode shows where it hides places: ms behind the leader
  s32 gap_ms = 0;
  bool warning = false;
  bool distance = false;      // the mode's DISTANCE for it: metres; `rest`: metres still to drive (the REST label)
  float metres = 0;
  bool rest = false;
};
struct TvShow
{
  u32 status = 0;             // 1 the countdown (before GO), 2 racing, 3 over: the game's race-over test said so
  u32 steps = 0;              // the race clock since GO (60 a second); 0 before GO
  u32 laps = 0, lap = 0;      // the race's laps (0: none: a race with no laps) and the leader's lap
  u32 racers = 0, racers_in = 0;  // racers who started; racers not out
  bool places = true;         // false: the mode hides the place (RANK) from the racer followed
  bool clock = false;         // a countdown the mode shows (TIMER), or the finish limit after the winner
  u32 clock_ms = 0;
  char clock_label[24] = {};
  bool clock_warn = false;
  u32 heads = 0;              // the mode's columns
  char head[3][24] = {};
  u32 figures = 0;            // a mode's figures with no other home (its board's race-wide lines)
  char figure_label[2][24] = {}, figure_text[2][24] = {};
  s32 start_lives = -1;       // the lives a racer starts with (-1: none shown)
  u32 follow = 0xFFFFFFFF;    // the racer followed
  u32 count = 0;              // rows, in the mode's order
  std::array<TvRow, 30> rows{};
  TvCar car;
};

// Our course map (fzgx/minimap.h, minimap_frame.cpp): the course's road as the game's map camera sees it, given once
// a course (Host::MinimapCourseLoaded), and the racers' dots, given once a displayed frame of a race
// (Host::ShowMinimap). Places are the map's own: x right and y up, -1 to 1 across the square the game's map picture
// fills. Picture only: the host draws these numbers, never reads the game.
struct MinimapCourse
{
  u32 course = 0;               // the course's number (0: none: no map)
  std::vector<float> points;    // x, y of each corner
  std::vector<u32> triangles;   // three corners each, far ones first (drawn in this order)
  std::vector<u8> shades;       // a triangle's light, 0 (dark) to 255
  std::vector<u32> edges;       // the road's outline as seen (its silhouette): two corners each, in drawing order
  std::vector<u32> edge_after;  // for each edge, the triangle it is drawn after (nearer triangles may hide it)
  std::vector<float> world;     // x, y, z of each corner in the course (the view turned: fzgx/minimap.h Turned)
  std::array<float, 7> camera{};  // the map camera: field of view (degrees), eye x, y, z, looked-at x, y, z
  // the start mark (fzgx/minimap.h StartMark), over the road in the colour `mark_colour` (0xRRGGBB), opaque: x, y of
  // each corner, x, y, z of each in the course, three corners a triangle (none: no mark)
  std::vector<float> mark;
  std::vector<float> mark_world;
  std::vector<u32> mark_triangles;
  u32 mark_colour = 0;
};
struct MinimapDot
{
  enum Role : u8 { Racer = 0, Rival, Leader, You };
  u8 seat = 0;
  u8 role = Racer;   // the rival, the leader and you are drawn bigger
  float x = 0, y = 0;
  u32 colour = 0;    // 0xRRGGBB, the machine's
  float wx = 0, wy = 0, wz = 0;  // its place in the course (the view turned)
  u32 symbol = 0;    // a game mode's map_char drawn over the dot: 0 none, a Unicode code point, or SYMBOL_SHAPES + n
  static constexpr u32 SYMBOL_SHAPES = 0x110000, SYMBOL_CROWN = SYMBOL_SHAPES;  // (mode_hud.h MAP_SHAPES)
};
struct MinimapShow
{
  bool on = false;   // the map shows: the game's HUD does (fzgx/minimap.h Shows)
  u32 course = 0;    // the course these dots are on (MinimapCourse::course)
  u32 count = 0;     // dots, in the order they are drawn (the last on top)
  std::array<MinimapDot, 30> dots{};
  // (the view's turn and tilt asked: nothing asks since 2026-11-17, when the C-stick stopped turning the map in a
  // race; the fields stay 0 for the recomp's adapter, port/moderngekko minimap.cpp, which still reads them)
  float turn = 0, tilt = 0;
};

// The game thread's clocks so far (Host::GameClocks), for the replay scrubber's budget (scrub_budget.cpp): the time
// it waited for the speed limit (the emulator's throttle, which sleeps where the emulated clock is ahead of the
// host's), and the emulated processor's ticks (486 MHz; 12 to a time base tick), with those it spent idle.
struct GameClocks
{
  std::chrono::nanoseconds waited{};
  u64 ticks = 0, idle_ticks = 0;
};

class Host
{
public:
  virtual ~Host() = default;

  // The game's main memory (MEM1), the buffer the game's own stores land in: guest address 0x80000000 is byte 0.
  // Valid while the game runs; asked for again at every call into the core.
  virtual u8* Ram() = 0;
  virtual u32 RamSize() = 0;

  // The locked data cache (guest address 0xE0000000 on; 16 KiB on the console): no part of main memory, and the
  // game's scratch memory. F-Zero GX keeps its collision work area there (main.rel fn_1_14F04: [0x801A66CC] +
  // 0x1B0, 0xE0001DB0), and a step reads words of it that the step before wrote, so it is simulation state:
  // rollback saves and restores it with main memory. Null and 0 when the host has
  // none. The size is a multiple of 4096.
  virtual u8* Scratch();
  virtual u32 ScratchSize();

  // Stops the game as closing its window does (the launcher then takes over).
  virtual void RequestStop() = 0;

  // The emulation speed (1.0: real time) and the emulated CPU's clock factor, and setting both (lockstep's catch-up).
  virtual float EmulationSpeed() = 0;
  virtual float CpuClock() = 0;
  virtual void SetPace(float emulation_speed, float cpu_clock) = 0;

  virtual void Log(LogLevel level, const std::string& text) = 0;

  // The core has written words of the game's code into main memory (the native form's patch list): whatever the
  // host keeps about code there (compiled blocks, checks of the native module's pieces) is out of date.
  virtual void CodeChanged(u32 address, u32 size);

  // The core has written main memory [address, address + size) (Guest's Write and CopyTo, a mode's words: mode.cpp
  // Mem): a host that keeps what it read there (the native program's texture hashes: gfx_mem_written) reads it again.
  // The window (ModData) is no main memory and is not told. Nothing by default.
  virtual void Written(u32 address, u32 size);

  // A file of the game's disc by its path on the disc ("vehicle/rgaze/rgaze.tpl"); false when it is not there.
  virtual bool ReadGameFile(const std::string& path, std::vector<u8>* out) = 0;

  // The folder the host keeps the player's memory card in, one file a save (the emulator's GCI files, named
  // <maker>-<game>-<name>.gci), by its UTF-8 path with no separator at its end. The core reads one thing there: the
  // controller options of the player's saved game, for a start that goes straight into a race. Empty (the default)
  // when the card is no folder, or there is none.
  virtual std::string CardFolder();

  // The folder the host keeps this player's own files of the game in (the emulator's user folder: settings, the
  // memory card, the logs), by its UTF-8 path with no separator at its end. The core writes one file there: the
  // line a race leaves when the game stops (race-summary.txt; protocol/formats.md, section 6). Empty (the
  // default): none, and no line is written.
  virtual std::string UserFolder();

  // What runs the game's code, for a replay's header: the engine ("native": the recompiled module; "jit": the
  // emulator's JIT) and the native module's SHA-1 (hex). Either may stay empty: the header then leaves it out.
  // Asked once, when a recording starts.
  virtual void Recorder(std::string* engine, std::string* module_sha1);

  // The host's own mod image, for a race or a playback whose launch file names no "bundle": a host whose program is the
  // image's routines itself (the native program built from the decomp: its routines are its own C, and it reads of the
  // image only its words, the seat routines' slot) gives the bytes its races write at the image's place ('FZMD', then
  // the slot 'FZSI' at +0x10, as a bundle's mod.bin begins) and the commit it was built from (a replay's mod_commit).
  // The race then is the native form's with no patched words: the host's code has them. False (the default): none,
  // and such a launch file has no race, as before.
  virtual bool OwnImage(std::vector<u8>* image, std::string* commit);

  // The times between the pictures the host has handed to the screen since this was last asked, oldest first, in
  // microseconds (from one present call's return to the next's): at most `most` of them into `out`, and how many.
  // Asked once a displayed frame of a race, for the summary line's "shown" and "uneven" (summary.h). A host that
  // shows no picture, or keeps no such times (the default), gives none.
  virtual u32 PictureIntervals(u32* out, u32 most);

  // A race frame's drawing is skipped (a late frame: present.cpp): the game draws nothing in it and its next frame
  // copies no picture, so the screen shows the picture before for one field more. Told on the game's thread when the
  // frame decides, before the frame's drawing would begin. The hook for a presenter that draws the held picture
  // again with the camera corrected (the high refresh re-draw); the default does nothing.
  virtual void PictureHeld();

  // The load before a race (fzgx/panel.h: while LOADING is up). True, before the emulated system starts: no speed
  // limit and no sound from here on. False, on the game's thread, when the course is loaded: the speed limit and
  // the sound as they were. Only the host's pace changes: the emulated clock, the disc's emulated times and what
  // the game computes are the same at any pace. While it is lifted EmulationSpeed answers the speed to go back to.
  // False without a true before it does nothing; the default does nothing.
  virtual void LoadPace(bool lifted);

  // What the panel before a race shows has changed (fzgx/panel.h, TheBoard), told on the game's thread: at the
  // start gate the game draws no picture, so a host that draws the panel presents one of its own now. It must not
  // wait for that picture: the game's thread goes on at once. The default does nothing.
  virtual void PanelChanged();

  // A running race's relay heard nothing from, and heard again (RaceLink above). The default shows nothing.
  virtual void RaceLinkSaid(const RaceLink& link);

  // Where the game stands, told on the game's thread when the game's mode, its race phase or the race's course changes
  // (a race or replay start's frame tick): `racing` while the race runs (panel.h Racing), `where` its words (SceneWords).
  // The presenter compiles nothing ahead while racing (Aurora's pipelines). The default does nothing.
  virtual void Scene(bool racing, const std::string& where);

  // The game's step, told on the game's thread once a frame of the game's main module (the frame tick): the presenter stamps its
  // event lines with it (Aurora: a catch-up, a slow picture between, a true frame late on the GPU). The default does nothing.
  virtual void Step(u32 step);

  // The time the relay session reads: the race clock it follows, the round trip, the length of a displayed frame.
  // The default is the steady clock, and a host that runs a game has no reason for another; the core's tests give
  // one they move themselves, so that a test of when steps run does not depend on how busy the computer is.
  virtual std::chrono::steady_clock::time_point Now();

  // The replay scrubber (scrub.cpp), each asked or told once a displayed frame of a playback's race: the keys pressed
  // since the last ask (ReplayKey bits; 0, the default: none); the step under the pointer while the mouse button is held on the bar, or
  // of a press and release between two asks, once (0xFFFFFFFF, the default: none); what the bar shows (the default
  // shows nothing).
  virtual u32 ReplayKeys();
  virtual u32 ReplayScrub();
  // The C-stick's across as the game clamps it (PADClamp: -59..59, never the raw value) for a practice's rewind
  // (practice::HoldToRewind::Merge: hold it left to go back, right forward, let go and A for the countdown), which the
  // host gives the game centred while a practice runs; 0, the default: no C-stick rewind.
  virtual int RewindStick();
  // ... and its up and down, the same way (up positive): the C-stick's save and load (HoldToRewind::Merge), the game's
  // pad having it centred too. 0, the default: none.
  virtual int RewindStickY();
  // Port 0's buttons as the pad gives them now (PADStatus bits: A resumes, L and R step a frame), for the C-stick's
  // rewind, the drive's and a practice's. Not the game's own record of its pad: while the picture stands that is the
  // shown moment's, put back with the rest of its memory. 0, the default.
  virtual u16 RewindButtons();
  // A practice paused (practice_session.cpp), asked once a displayed frame while it stands: a pause menu of the host's
  // resumes it (PracticeAsk bits; 0, the default: nothing asked). The step to show comes by ReplayScrub as the bar's.
  virtual u32 PracticeAsk();
  // A practice's pause as stood steps (port/native/menu/README.md "The pause as stood steps"): true, every paused frame
  // at the front and the resume's countdown are steps of the race whose rows stand them (Rollback::StandRow), kept in
  // the line, the rewind's reach and the recording; false, the default (the recomp's host), the pause puts the memory
  // back and runs the step shown again each frame, as before.
  virtual bool PracticeStands();
  // The rolling start on the racing lines (files.h RACE_ROLLING_LINES): whether this game races it, said in its hello
  // and used in its practice; true, the default. The native program says false under its test switch
  // FZGX_TEST_NO_ROLLING_LINES=1 (a game that acts as one without the start).
  virtual bool RollingLines();
  // Test only: that start placed at the grid spots, with no run-up (the race word 2; mode.cpp RollLines); false, the
  // default; the native program's FZGX_TEST_ROLL_NO_RUNUP=1.
  virtual bool RollingLinesWithoutRunUp();
  // Whether a race of the relay may wait inside the core for its official frames (session.cpp WaitFor, the gate's
  // turn): true, the default, the wait it always was; false (the native program's live lobby view, a race on a thread
  // of its own that holds the program's core lock in every hook: port/native/app/README-views.md), a frame whose
  // official frames are not here returns at once as one the relay is late for (the lockstep frame stands, drawn; a
  // race's frame is held), after the relay's packets that came are taken. Nothing a step computes changes.
  virtual bool WaitsForTheRelay();
  // Whether a frame of this race that stands (net::FrameStands) runs no step on this host. True, the default. False (the
  // native program's race on a thread beside the shown game: its frame site stands only the shown race's frames,
  // app_step.c sim_frame_stands): such a host waits for the relay's official frame before the hook instead
  // (RelayFrameHere), and the core keeps no pace of its own for a watch there (spectate.cpp WatchersSteps).
  virtual bool FrameCanStand();
  virtual void ReplayBar(const ScrubBar& bar);
  // The spectator overlay (SpectatorShow, SpectatorClick above); the defaults show nothing and click nothing.
  virtual void ShowSpectator(const SpectatorShow& show);
  virtual SpectatorClick SpectatorClicks();
  // Piconet TV (TvShow above): what its picture wants, asked once a displayed frame (bits TV_PICTURE_*; 0, the
  // default: not the TV, and nothing of this is read or changed), and its race, once a displayed frame of a race it
  // watches (the default shows nothing).
  static constexpr u32 TV_PICTURE = 1, TV_PICTURE_MAP = 2, TV_PICTURE_TAGS = 4;
  virtual u32 TvPicture();
  virtual void ShowTv(const TvShow& show);
  // The racer timeline (Timeline above), when it changed; the default shows nothing.
  virtual void ReplayTimeline(const Timeline& line);
  // Our course map (MinimapCourse, MinimapShow above), on the game's thread: the road once a course, the dots once a
  // displayed frame of a race; the defaults show nothing.
  virtual void MinimapCourseLoaded(const MinimapCourse& course);
  virtual void ShowMinimap(const MinimapShow& show);
  // A machine's stock colour `stock` (0-3) as a swatch, 0xRRGGBB: the colour a racer's dot, line and row take when its
  // seat's set-up names none (a CPU races its machine as the game loads it, stock colour 0), as the launcher's race
  // page took it (RaceViewModel.SeatColor: GameSkin.StockSwatches, the opponent set's paint: paint::StockSwatches).
  // Asked once a race, at the course's start. False (the default): not known; the seat is black, as before.
  virtual bool MachineSwatch(u32 machine, u32 stock, u32* rgb);
  // Work of the session's end that reads and writes only files of its own and may run off the game's thread (the
  // replay made compact: an xz of the whole recording, about 0.2 s for a 30-seat race): the host runs `job` where it
  // likes, and has it done before the session's next start and the program's end. The default runs it here, at once.
  virtual void Aside(std::function<void()> job);
  // The scrubber's undo log is packed by the host's packer: `out` takes the packed bytes, which may refer to `prefix`
  // (the bytes packed before them, given again to Unpack); Unpack fills exactly `out_size` bytes. False (the
  // default): none, and the bytes are kept as they are.
  virtual bool Pack(const u8* data, std::size_t size, const u8* prefix, std::size_t prefix_size, std::vector<u8>* out);
  virtual bool Unpack(const u8* data, std::size_t size, const u8* prefix, std::size_t prefix_size, u8* out,
                      std::size_t out_size);
  // The process's memory as the system counts it, in bytes: its own (private, committed), the most that was, what
  // is in use (the working set), the most that was; for a playback's last lines. False (the default): not known.
  virtual bool ProcessMemory(u64 out[4]);
  // The game thread's clocks (GameClocks above), asked on that thread twice a displayed frame of a playback's race.
  // False (the default): not known; the scrubber then takes every millisecond of a frame for work.
  virtual bool ThreadClocks(GameClocks* out);

  // Whether the undo log may write-protect pages of Ram() to learn of the first write to each (its guard,
  // page_guard.h): true only when every write into main memory, from any thread, goes through Ram()'s own mapping
  // and is made by the processor in user mode (a write through another mapping of the same memory, or one the
  // system makes, an I/O read straight into it, would not fault, and would be missed). `why` says why not. The
  // default: no.
  virtual bool RamGuardable(std::string* why);

  // A 64-bit hash of a page of memory, for the undo log's comparisons (never sent anywhere, so hosts may differ).
  // The default is a plain multiply-and-mix over 8-byte words; a host with XXH3 at hand passes that.
  virtual u64 PageHash(const u8* data, std::size_t size);
};
}  // namespace fzgx
