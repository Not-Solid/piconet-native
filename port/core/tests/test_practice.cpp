// Practice with rewind (fzgx/practice.h): the stick's curve, the rolling buffer's reach and its keys, the save and
// its expiry, the branch on a resume, and the run kept for the replay through rewinds and loads.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "harness.h"

#include "fzgx/practice.h"

#include <cmath>
#include <map>

using namespace fzgx::practice;

namespace
{
bool Near(double a, double b)
{
  return std::abs(a - b) < 1e-9;
}

// frames with nothing pressed, the stick at `x`; the last frame's decision
Frame Hold(Rewind& r, u32 frames, int x = 0)
{
  Frame f;
  for (u32 i = 0; i < frames; ++i)
    f = r.Next({0, x});
  return f;
}

// a button pressed for one frame and let go the next
Frame Press(Rewind& r, u16 button)
{
  const Frame f = r.Next({button, 0});
  r.Next({0, 0});
  return f;
}

// the race at the front runs `steps` steps, a frame each
void Race(Rewind& r, u32 steps)
{
  for (u32 i = 0; i < steps; ++i)
  {
    const Frame f = r.Next({});
    CHECK(f.run && f.step == r.Front());
    r.Ran(f.step);
  }
}
}  // namespace

void TestTheStickScrubsOnACurve()
{
  CHECK(ScrubSpeed(0) == 0 && ScrubSpeed(STICK_DEAD) == 0 && ScrubSpeed(-STICK_DEAD) == 0);
  // just past the dead zone: about a quarter; half tilt: the race's own speed; full tilt and beyond: eight times
  CHECK(ScrubSpeed(STICK_DEAD + 1) > 0.25 && ScrubSpeed(STICK_DEAD + 1) < 0.3);
  const int half = STICK_DEAD + (STICK_FULL - STICK_DEAD) / 2;  // 28 (u = 0.4902...)
  CHECK(ScrubSpeed(half) > 0.95 && ScrubSpeed(half) <= 1.0);
  CHECK(Near(ScrubSpeed(STICK_FULL), 8.0) && Near(ScrubSpeed(127), 8.0) && Near(ScrubSpeed(-128), -8.0));
  // left goes back as fast as right goes on, and more tilt is never slower
  bool rises = true, even = true;
  for (int x = STICK_DEAD + 1; x <= 127; ++x)
  {
    rises = rises && ScrubSpeed(x) >= ScrubSpeed(x - 1);
    even = even && Near(ScrubSpeed(-x), -ScrubSpeed(x));
  }
  CHECK(rises && even);
  // the slow half is a third of the stick's travel or more: slow speeds are easy to hold
  int slow = 0;
  for (int x = 0; x <= STICK_FULL; ++x)
    slow += ScrubSpeed(x) > 0 && ScrubSpeed(x) <= 1.0 ? 1 : 0;
  CHECK(slow * 3 >= STICK_FULL);
}

void TestTheRollingBuffer()
{
  const Words minute{3600, true, true, COUNTDOWN};  // a minute's reach: the numbers below
  Rewind r(0, minute);
  Race(r, 1000);
  CHECK(r.Front() == 1000 && r.Oldest() == 0 && r.TakeDropped().empty());
  Race(r, 4000);  // 5000 steps: the buffer holds the last minute
  CHECK(r.Front() == 5000 && r.Oldest() == 5000 - 3600 && r.FinalBelow() == 1400);
  // keys before the one the oldest moment is reached from are let go, each once, in order
  const std::vector<u32> dropped = r.TakeDropped();
  CHECK(r.KeyFor(1400) == 1344 && dropped.size() == 21 && dropped.front() == 0 && dropped.back() == 1280);
  CHECK(r.TakeDropped().empty());
  CHECK(r.WantsKey(1344) && !r.WantsKey(1345) && r.KeyFor(1345) == 1344 && r.KeyFor(1343) == 1280);
  // paused, full tilt back for longer than a minute takes: the picture stops at the oldest moment, and forward at
  // the front
  CHECK(Press(r, BUTTON_START).step == 5000 && r.Now() == Mode::Paused && r.Count().pauses == 1);
  Frame f = Hold(r, 3600 / 8 - 1, -127);
  CHECK(!f.run && f.step == 5000 - (3600 / 8 - 1) * 8 && r.Front() == 5000);
  f = Hold(r, 30, -127);
  CHECK(!f.run && f.step == 1400 && r.Position() == r.Oldest());
  f = Hold(r, 1000, 127);
  CHECK(!f.run && f.step == 5000);
  // a quarter-speed scrub moves a step every fourth frame or so
  Hold(r, 1, -127);
  const u32 from = r.Position();
  Hold(r, 8, -(STICK_DEAD + 1));
  CHECK(r.Position() + 2 == from || r.Position() + 3 == from);
  // the bar: kept inside the buffer
  r.Seek(10);
  CHECK(r.Position() == 1400);
  r.Seek(4321);
  CHECK(r.Position() == 4321);
  r.Seek(9999);
  CHECK(r.Position() == 5000);
  // a step the game says it ran while paused is not the race's: counted, nothing moves
  r.Ran(5000);
  CHECK(r.Misses() == 1 && r.Front() == 5000);
  // a resume from an earlier moment moves the front back but never the oldest moment: what has left the buffer
  // (its undo entries final) stays out of it
  r.Seek(2000);
  Press(r, BUTTON_START);
  CHECK(Hold(r, COUNTDOWN).branch || r.Count().branches == 1);
  CHECK(r.Front() == 2000 && r.Oldest() == 1400 && r.FinalBelow() == 1400);
  Race(r, 10);
  Press(r, BUTTON_START);
  CHECK(Hold(r, 100, -127).step == 1400 && r.Position() == 1400);
  // a race shorter than the reach reaches back to its first step, not before it
  Rewind late(200);
  Race(late, 300);
  CHECK(late.Oldest() == 200 && late.KeyFor(100) == 200 && late.WantsKey(328) && !late.WantsKey(256));
}

void TestTheSaveAndItsExpiry()
{
  Rewind r(0);
  Race(r, 100);
  // D-pad left with no save does nothing
  CHECK(Press(r, BUTTON_LEFT).run && r.Now() == Mode::Racing && r.Count().loads == 0);
  Frame f = Press(r, BUTTON_RIGHT);
  CHECK(f.saved && r.Save() == 100u && r.Count().saves == 1);
  r.Ran(f.step);  // the frame that saved ran its step as usual: the save is the moment before it
  // a minute later it is still there; one step more and it is gone
  Race(r, WINDOW - 1);
  CHECK(r.Front() == 100 + WINDOW && r.Oldest() == 100 && r.Save() == 100u);
  Race(r, 1);
  CHECK(!r.Save() && r.Count().saves_expired == 1);
  CHECK(Press(r, BUTTON_LEFT).run && r.Count().loads == 0);
  // a save while paused marks the moment on screen
  Press(r, BUTTON_START);
  Hold(r, 30, -127);
  const u32 at = r.Position();
  CHECK(Press(r, BUTTON_RIGHT).saved && r.Save() == at && at < r.Front());
}

void TestABranchOnResume()
{
  Rewind r(0);
  Race(r, 2000);
  Press(r, BUTTON_RIGHT);  // a save at 2000, which the branch below drops
  r.Ran(2000);
  Race(r, 99);             // the front at 2100; keys 0 to 2048 taken
  Press(r, BUTTON_START);
  Hold(r, 50, -127);       // back 400 steps: 1700
  CHECK(r.Position() == 1700 && r.Now() == Mode::Paused);
  // Start: a second's countdown on the picture where it stands, then the race runs on from there
  Frame f = Press(r, BUTTON_START);
  CHECK(!f.run && r.Now() == Mode::Countdown && r.CountdownLeft() == COUNTDOWN - 2);
  f = Hold(r, COUNTDOWN - 3);
  CHECK(!f.run && f.step == 1700 && r.CountdownLeft() == 1 && r.Front() == 2100);
  f = r.Next({});
  CHECK(f.run && f.branch && f.step == 1700 && r.Front() == 1700 && r.Now() == Mode::Racing);
  CHECK(r.Count().branches == 1 && !r.Save() && r.Count().saves_dropped == 1);
  // keys after the branch point are let go (1728 to 2048); 1664 still holds 1700's moment
  const std::vector<u32> dropped = r.TakeDropped();
  CHECK(dropped == (std::vector<u32>{1728, 1792, 1856, 1920, 1984, 2048}));
  CHECK(r.KeyFor(1700) == 1664);
  r.Ran(f.step);
  Race(r, 99);
  CHECK(r.Front() == 1800);
  // Start in the countdown stands again; a resume at the front is no branch
  Press(r, BUTTON_START);
  Press(r, BUTTON_START);
  CHECK(r.Now() == Mode::Countdown);
  Press(r, BUTTON_START);
  CHECK(r.Now() == Mode::Paused && r.CountdownLeft() == 0);
  Press(r, BUTTON_START);
  f = Hold(r, COUNTDOWN);
  CHECK(f.run && !f.branch && f.step == 1800 && r.Count().branches == 1);
}

void TestALoadRunsTheCountdown()
{
  Rewind r(0);
  Race(r, 500);
  Press(r, BUTTON_RIGHT);
  r.Ran(500);
  Race(r, 299);
  // D-pad left while racing: the saved moment at once, a second's countdown, then a branch there
  Frame f = r.Next({BUTTON_LEFT, 0});
  CHECK(f.loaded && !f.run && f.step == 500 && r.Now() == Mode::Countdown && r.CountdownLeft() == COUNTDOWN);
  f = Hold(r, COUNTDOWN);
  CHECK(f.run && f.branch && f.step == 500 && r.Front() == 500);
  // the save stays: loaded again and again
  CHECK(r.Save() == 500u);
  r.Ran(500);
  Race(r, 20);
  r.Next({BUTTON_LEFT, 0});
  Hold(r, 10);
  r.Next({BUTTON_LEFT, 0});  // again inside the countdown: the second starts over
  CHECK(r.CountdownLeft() == COUNTDOWN && r.Count().loads == 3);
  // a load while paused far back
  f = Hold(r, COUNTDOWN);
  r.Ran(f.step);
  Press(r, BUTTON_START);
  Hold(r, 30, -127);
  f = Press(r, BUTTON_LEFT);
  CHECK(f.loaded && r.Position() == 500);
}

namespace
{
// A race that is a function of its inputs: the checksum after a step from the one before and the step's row.
u32 Next(u32 before, const std::vector<u8>& row)
{
  u32 h = before ^ 0x9E3779B9u;
  for (u8 b : row)
    h = (h ^ b) * 16777619u;
  return h;
}
std::vector<u8> RowAt(u32 step, u32 run)
{
  return {static_cast<u8>(step), static_cast<u8>(step >> 8), static_cast<u8>(run), 0, 0, 0};
}
}  // namespace

// A session's bookkeeping: the race at the front, rewinds and loads, the replay written from the line. The replay
// played from the start gives every checksum the session kept; a step run again after a rewind with the same input
// gives the checksum it had the first time.
void TestTheRunKeptForTheReplay()
{
  BEGIN_TEST();
  Rewind r(0);
  Line line(0);
  std::map<u32, u32> state;  // the checksum after each step of the run as it stands (state[s]: after step s)
  std::vector<std::pair<u32, Line::Step>> written;
  u32 run = 0;
  std::map<u32, u32> first_time;  // a step's checksum the first time it ran with the first run's input
  bool same_again = true;
  u32 again = 0;
  const auto frame = [&](const Pad& pad) {
    const Frame f = r.Next(pad);
    if (f.branch)
    {
      line.Cut(f.step);
      ++run;
    }
    if (!f.run)
      return;
    // the run's input: the first run's for steps below 600 after the first rewind (the same inputs follow), else
    // this run's own
    const std::vector<u8> row = RowAt(f.step, f.step < 600 ? 0 : run);
    const u32 before = f.step == 0 ? 0 : line.At(f.step - 1)->checksum;
    const u32 after = Next(before, row);
    if (f.step < 600 && first_time.contains(f.step))
    {
      same_again = same_again && first_time[f.step] == after;
      ++again;
    }
    first_time.emplace(f.step, after);
    CHECK(line.Ran(f.step, row, after));
    r.Ran(f.step);
    for (auto& s : line.TakeFinal(r.FinalBelow()))
      written.push_back(std::move(s));
  };
  for (u32 i = 0; i < 700; ++i)
    frame({});
  // pause, back 200 steps, resume: steps 500 to 599 run again with the same inputs
  frame({BUTTON_START, 0});
  for (u32 i = 0; i < 25; ++i)
    frame({0, -127});
  frame({BUTTON_START, 0});
  for (u32 i = 0; i < COUNTDOWN + 400; ++i)
    frame({});
  // a save, more race, a load, more race: four times; then a minute and more so that much of it is final
  for (u32 k = 0; k < 4; ++k)
  {
    frame({BUTTON_RIGHT, 0});
    for (u32 i = 0; i < 300; ++i)
      frame({});
    frame({BUTTON_LEFT, 0});
    for (u32 i = 0; i < COUNTDOWN + 500; ++i)
      frame({});
  }
  for (u32 i = 0; i < WINDOW + 100; ++i)
    frame({});
  CHECK(r.Count().branches == 5 && r.Count().loads == 4 && again == 100 && same_again);
  CHECK(!written.empty() && written.back().first + 1 == r.FinalBelow());
  for (auto& s : line.TakeAll())
    written.push_back(std::move(s));
  // the replay: every step from 0 once, in order, up to the front; played from the start it gives every checksum
  bool unbroken = written.size() == r.Front(), plays = true;
  u32 checksum = 0;
  for (u32 i = 0; i < written.size(); ++i)
  {
    unbroken = unbroken && written[i].first == i;
    checksum = Next(checksum, written[i].second.row);
    plays = plays && checksum == written[i].second.checksum;
  }
  CHECK(unbroken && plays);
  // nothing handed to the recorder is changed or cut afterwards
  CHECK(!line.Ran(0, RowAt(0, 9), 0));
  line.Cut(0);
  CHECK(line.End() == line.Written());
  // a step run again without a cut first replaces it, and what followed it goes
  Line l(10);
  CHECK(l.Ran(10, RowAt(10, 0), 1) && l.Ran(11, RowAt(11, 0), 2) && l.Ran(12, RowAt(12, 0), 3) && !l.Ran(14, {}, 0));
  CHECK(l.Ran(11, RowAt(11, 1), 7) && l.End() == 12 && l.At(11)->checksum == 7 && l.At(12) == nullptr);
}

// The six above, in order (main.cpp).
// The setup words: a shorter reach and countdown, no save, no pause, and no countdown at all.
void TestAPracticesWords()
{
  BEGIN_TEST();
  using namespace fzgx::practice;
  const auto press = [](Rewind& r, u16 button) {
    Pad down;
    down.buttons = button;
    const Frame f = r.Next(down);
    r.Next(Pad{});
    return f;
  };
  Rewind shorter(0, {120, true, true, 10});
  for (u32 t = 0; t < 500; ++t)
    shorter.Ran(t);
  CHECK(shorter.Oldest() == 380);
  CHECK(press(shorter, BUTTON_START).run == false && shorter.Now() == Mode::Paused);
  press(shorter, BUTTON_START);
  CHECK(shorter.Now() == Mode::Countdown && shorter.CountdownLeft() == 8);  // (two frames gone: the press and the release)

  Rewind none(0, {0, false, false, 0});
  for (u32 t = 0; t < 10; ++t)
    none.Ran(t);
  CHECK(none.Oldest() == 10 && none.FinalBelow() == 10);
  CHECK(!press(none, BUTTON_RIGHT).saved && !none.Save());
  press(none, BUTTON_START);
  CHECK(none.Now() == Mode::Racing && none.Count().pauses == 0);

  Rewind at_once(0, {120, true, true, 0});
  for (u32 t = 0; t < 10; ++t)
    at_once.Ran(t);
  press(at_once, BUTTON_START);
  CHECK(at_once.Now() == Mode::Paused);
  Pad down;
  down.buttons = BUTTON_START;
  const Frame f = at_once.Next(down);
  CHECK(at_once.Now() == Mode::Racing && f.run && !f.branch);
  CHECK(Words{}.reach == WINDOW && Words{}.countdown == COUNTDOWN && Words{}.pause && Words{}.save);
  // the host's resume (Host::PracticeAsk): as Start's, with the countdown; at once, in the same frame; nothing unpaused
  Rewind host(0);
  Race(host, 500);
  host.Resume(true);
  CHECK(host.Now() == Mode::Racing);
  Press(host, BUTTON_START);
  host.Seek(300);
  host.Resume(false);
  CHECK(host.Now() == Mode::Countdown && host.CountdownLeft() == COUNTDOWN);
  Press(host, BUTTON_START);  // Start in the countdown stands again
  CHECK(host.Now() == Mode::Paused && host.Position() == 300);
  host.Resume(true);
  const Frame now = host.Next({});
  CHECK(now.run && now.branch && now.step == 300 && host.Front() == 300 && host.Now() == Mode::Racing);
}

// The pause as stood steps (Words::stands): a paused frame at the front runs a step that stands, and so does each
// frame of the countdown; they count in the reach; a frame whose memory is not the front's runs nothing; a resume from
// an earlier moment branches at once, its countdown stood steps from there.
void TestThePauseAsStoodSteps()
{
  BEGIN_TEST();
  Words words;
  words.stands = true;
  words.countdown = 60;
  Rewind r(100, words);
  Race(r, 1000);  // the front at 1100
  Frame f = r.Next({BUTTON_START, 0}, 1100);
  CHECK(f.run && f.stand && f.count == 0 && f.step == 1100 && r.Now() == Mode::Paused);
  r.Ran(f.step);
  // ten seconds stood at the front: each frame a step, the reach grows, the picture the front's
  for (u32 i = 0; i < 600; ++i)
  {
    f = r.Next({}, r.Front());
    CHECK(f.run && f.stand && f.count == 0 && f.step == r.Front());
    r.Ran(f.step);
  }
  CHECK(r.Front() == 1701 && r.Position() == 1701 && r.Oldest() == 100 && r.Now() == Mode::Paused);
  // a frame whose memory is elsewhere runs nothing (the session shows the front first)
  f = r.Next({}, 1500);
  CHECK(!f.run && f.step == 1701);
  // 200 race moments back (the stood steps are no moments of the timeline: 900): shown, nothing runs, the front stays
  r.Seek(r.StepAt(r.Timeline(r.Front()) - 200));
  f = r.Next({}, 1701);
  CHECK(!f.run && f.step == 900 && r.Front() == 1701);
  // Start: the branch at once (from the memory of 900), then the countdown's 60 stood steps, counting down
  f = r.Next({BUTTON_START, 0}, 900);
  CHECK(f.run && f.branch && f.stand && f.count == 60 && f.step == 900 && r.Front() == 900 && r.Count().branches == 1);
  r.Ran(f.step);
  for (u32 left = 59; left >= 1; --left)
  {
    f = r.Next({}, r.Front());
    CHECK(f.run && f.stand && f.count == left && !f.branch);
    r.Ran(f.step);
  }
  f = r.Next({}, r.Front());
  CHECK(f.run && !f.stand && f.step == 960 && r.Now() == Mode::Racing);
  r.Ran(f.step);
  // a pause and a resume at the front: no branch; Start in the countdown stands again at the front it reached
  f = r.Next({BUTTON_START, 0}, r.Front());
  CHECK(f.run && f.stand && f.count == 0 && f.step == 961 && r.Now() == Mode::Paused);
  r.Ran(f.step);
  f = r.Next({}, r.Front());
  r.Ran(f.step);
  f = r.Next({BUTTON_START, 0}, r.Front());
  CHECK(f.run && f.stand && !f.branch && f.count == 60 && f.step == 963 && r.Now() == Mode::Countdown);
  r.Ran(f.step);
  f = r.Next({}, r.Front());
  CHECK(f.run && f.stand && f.count == 59);
  r.Ran(f.step);
  f = r.Next({BUTTON_START, 0}, r.Front());
  CHECK(f.run && f.stand && f.count == 0 && f.step == 965 && r.Now() == Mode::Paused);
  r.Ran(f.step);
  // the menu's Continue at once (Resume(true)): no countdown, no branch, the race runs
  r.Resume(true);
  f = r.Next({}, r.Front());
  CHECK(f.run && !f.stand && !f.branch && f.step == 966 && r.Now() == Mode::Racing && r.Count().branches == 1);
  r.Ran(f.step);
  // the memory not at a resume's moment: that moment shown first, the branch the frame after
  Race(r, 10);
  f = r.Next({BUTTON_START, 0}, r.Front());
  r.Ran(f.step);
  r.Seek(800);
  r.Resume(false);
  f = r.Next({}, r.Front());
  CHECK(!f.run && f.step == 800 && r.Now() == Mode::Countdown);
  f = r.Next({}, 800);
  CHECK(f.run && f.branch && f.stand && f.count == 60 && f.step == 800 && r.Front() == 800 && r.Count().branches == 2);
  CHECK(r.Misses() == 0);
  // the race's first moment is never stood on (showing a moment runs the step before it, and the first has none): a
  // seek to it (the pause menu's RETRY) stands one step on, and the resume from there branches (it waited for ever)
  Rewind start(100, words);
  Race(start, 300);
  f = start.Next({BUTTON_START, 0}, start.Front());
  start.Ran(f.step);
  CHECK(start.Earliest() == 101 && start.Oldest() == 100);
  start.Seek(100);
  CHECK(start.Position() == 101);
  start.Resume(true);
  f = start.Next({}, start.Front());
  CHECK(!f.run && f.step == 101 && start.Now() == Mode::Countdown);
  f = start.Next({}, 101);
  CHECK(f.run && f.branch && f.step == 101 && start.Front() == 101);
  Rewind fresh(100, words);  // nothing run yet: the earliest is the front itself
  CHECK(fresh.Earliest() == 100);
}

// The timeline leaves the stood steps out (owner, 2026-11-19): a pause at the front and a countdown's frames are steps
// where nothing moves; they stay steps for the line (the replay), the front and the reach, but the bar, the scrub, L and
// R and the host's seek move over the race's own moments only.
void TestTheTimelineLeavesStoodStepsOut()
{
  BEGIN_TEST();
  Words words;
  words.stands = true;
  words.countdown = 60;
  Rewind r(100, words);
  Line line(100);  // the run kept for the replay: every step that ran, stood ones too
  const auto frame = [&](const Pad& pad, u32 at) {
    const Frame f = r.Next(pad, at);
    if (f.branch)
      line.Cut(f.step);
    if (f.run)
    {
      CHECK(line.Ran(f.step, std::vector<u8>{f.stand ? u8{1} : u8{0}}, f.step));
      r.Ran(f.step);
    }
    return f;
  };
  for (u32 i = 0; i < 1000; ++i)
    frame({}, r.Front());
  CHECK(r.Front() == 1100 && r.Timeline(1100) == 1100 && r.StepAt(1100) == 1100);
  // ten seconds paused at the front: 601 stood steps; the front and the line go on, the timeline does not
  frame({BUTTON_START, 0}, r.Front());
  for (u32 i = 0; i < 600; ++i)
    frame({}, r.Front());
  CHECK(r.Front() == 1701 && line.End() == 1701 && r.Position() == 1701);
  CHECK(r.Timeline(r.Front()) == 1100 && r.StepAt(1100) == 1701 && r.Timeline(1400) == 1100 && r.Timeline(1099) == 1099);
  // L: one race moment back, the step before the stood stretch; R: the front again
  r.StepBy(-1);
  CHECK(r.Position() == 1099);
  r.StepBy(1);
  CHECK(r.Position() == 1701);
  r.StepBy(1);
  CHECK(r.Position() == 1701);  // (never past the front)
  // the stick at full tilt back: 8 places, not 8 frozen steps
  frame({0, -STICK_FULL}, r.Front());
  CHECK(r.Position() == 1092);
  frame({0, STICK_FULL}, r.Front());  // (back at the front: this frame stands there, a stood step more)
  CHECK(r.Front() == 1702 && r.Position() == 1702 && r.Timeline(1702) == 1100);
  // the host's seek by places; a stood step asked for directly goes to its stretch's end
  r.Seek(r.StepAt(1050));
  CHECK(r.Position() == 1050);
  r.Seek(1300);
  CHECK(r.Position() == 1702);
  // resumed at the front: no branch, its countdown 60 more stood steps, then the race; the timeline counts the race only
  frame({BUTTON_START, 0}, r.Front());
  for (int i = 0; i < 70; ++i)  // (Start's frame and 59 more stand, then 11 race steps)
    frame({}, r.Front());
  CHECK(r.Now() == Mode::Racing && r.Count().branches == 0 && r.Front() == 1702 + 60 + 11);
  CHECK(r.Timeline(r.Front()) == 1111 && line.End() == r.Front());
  // what is kept for the replay: every step from the first, the 662 stood ones with their rows, none left out
  u32 stood_kept = 0;
  for (u32 t = 100; t < line.End(); ++t)
    stood_kept += line.At(t) && line.At(t)->row[0] == 1 ? 1 : 0;
  CHECK(stood_kept == 662 && line.End() - 100 == 1111 - 100 + 662);
  // a branch from an earlier race moment drops the stood steps after it with the rest; the line is cut there too
  frame({BUTTON_START, 0}, r.Front());
  r.Seek(r.StepAt(1000));
  r.Resume(true);
  frame({}, r.Front());
  const Frame b = frame({}, 1000);
  CHECK(b.run && b.branch && b.step == 1000 && r.Timeline(r.Front()) == 1001 && r.StepAt(1001) == 1001);
  CHECK(line.End() == r.Front() && r.Misses() == 0);
  // out of the buffer: the places do not move
  Words near = words;
  near.reach = 200;
  Rewind e(0, near);
  for (int i = 0; i < 100; ++i)
    e.Ran(e.Next({}, e.Front()).step);
  e.Ran(e.Next({BUTTON_START, 0}, e.Front()).step);
  for (int i = 0; i < 49; ++i)
    e.Ran(e.Next({}, e.Front()).step);
  e.Resume(true);
  for (int i = 0; i < 300; ++i)
    e.Ran(e.Next({}, e.Front()).step);
  CHECK(e.Front() == 450 && e.Oldest() == 250 && e.Timeline(e.Front()) == 400 && e.Timeline(e.Oldest()) == 200);
  CHECK(e.StepAt(e.Timeline(300)) == 300 && e.Misses() == 0);
}

// The drive's hold to rewind (HoldToRewind): the C-stick tilted pauses, held scrubs on the curve (left back, right forward up to
// the front), let go resumes after the countdown (a branch from an earlier moment), tilted in the countdown stands again;
// the C-stick's full reach is the main stick's full tilt; a press the frame after another waits a frame.
void TestTheDrivesHoldToRewind()
{
  Rewind r(1000, Words{.save = false});
  HoldToRewind h;
  int step = 0;
  // one frame: the C-stick c and the game's pad's buttons; the player's own pad passes while the C-stick is not in it
  const auto next = [&](int c, u16 buttons = 0, Pad own = {}) {
    const Pad pad = h.Merge(own, buttons, c, 0, r.Now(), &step);
    if (step != 0)
      r.Seek(r.Position() + step);
    return r.Next(pad);
  };
  for (u32 t = 1000; t < 1600; ++t)
  {
    const Frame f = r.Next(h.Merge(Pad{}, PAD_A, 0, 0, r.Now(), &step), t);
    CHECK(f.run && f.step == t && step == 0 && !h.Owns());
    r.Ran(t);
  }
  // racing, the C-stick at rest: the player's pad as it is (Start's pause is theirs, with its menu)
  CHECK(h.Merge(Pad{.buttons = BUTTON_START}, 0, 0, 0, r.Now(), &step).buttons == BUTTON_START && !h.Owns());
  // tilted left: the pause at the front, then the scrub back at full speed (eight steps a frame)
  Frame f = next(-C_STICK_FULL, PAD_A);
  CHECK(r.Now() == Mode::Paused && !f.run && f.step == 1600 && h.Owns());
  for (int i = 0; i < 10; ++i)
    f = next(-C_STICK_FULL, PAD_A);
  CHECK(r.Position() == 1600 - 80 && !f.run);
  // let go (under the release): it stays paused at the moment shown; A still held from the race resumes nothing
  for (int i = 0; i < 5; ++i)
    f = next(C_STICK_RELEASE - 1, PAD_A);
  CHECK(r.Now() == Mode::Paused && r.Position() == 1520);
  // L: a frame back; held, again after STEP_DELAY frames, then every STEP_EVERY; R: a frame on
  f = next(0, PAD_L);
  CHECK(r.Position() == 1519);
  for (int i = 1; i < STEP_DELAY; ++i)
    f = next(0, PAD_L);
  CHECK(r.Position() == 1519);
  for (int i = 0; i < STEP_EVERY * 3; ++i)
    f = next(0, PAD_L);
  CHECK(r.Position() == 1516);
  f = next(0);
  f = next(0, PAD_R);
  CHECK(r.Position() == 1517 && r.Now() == Mode::Paused);
  // right on the C-stick: forward, never past the front; R at the front steps no further
  for (int i = 0; i < 40; ++i)
    f = next(C_STICK_FULL);
  CHECK(r.Position() == 1600 && r.Now() == Mode::Paused);
  f = next(0);
  f = next(0, PAD_R);
  CHECK(r.Position() == 1600);
  for (int i = 0; i < 5; ++i)
    f = next(-C_STICK_START);
  const u32 back = r.Position();
  CHECK(back < 1600 && back > 1590);   // (half the throw, the least tilt: slowly)
  // A (a press): the countdown (Practice's 60 frames), then the race runs on from the moment shown, by a branch
  f = next(0, PAD_A);
  int frames = 1;
  while (!f.run && frames < 100)
  {
    f = next(0, PAD_A);
    ++frames;
  }
  CHECK(f.run && f.branch && f.step == back && frames == static_cast<int>(COUNTDOWN) && r.Now() == Mode::Racing);
  r.Ran(back);
  f = next(0);
  CHECK(!h.Owns());   // (racing at rest: the player's pad again)
  // tilted in the countdown: it stands again where it was
  f = next(-C_STICK_FULL);
  f = next(0);
  f = next(0, PAD_A);
  CHECK(r.Now() == Mode::Countdown);
  f = next(-C_STICK_FULL);   // (the Start the frame after A's waits a frame)
  f = next(-C_STICK_FULL);
  CHECK(r.Now() == Mode::Paused);
  // the host's give-back in a countdown: at once
  f = next(0);
  f = next(0, PAD_A);
  CHECK(r.Now() == Mode::Countdown);
  r.Resume(true);
  f = next(0);
  CHECK(f.run && r.Now() == Mode::Racing);
  r.Ran(f.step);
  // Start while the C-stick's picture stands: the pause is Start's (its menu), the press no resume; Start's next
  // press resumes as Start's pause does
  f = next(-C_STICK_FULL);
  f = next(0);
  CHECK(r.Now() == Mode::Paused && h.Owns());
  for (int i = 0; i < 5; ++i)   // (held five frames: still no resume)
    f = next(0, 0, Pad{.buttons = BUTTON_START});
  CHECK(r.Now() == Mode::Paused && !h.Owns());
  f = next(0);
  f = next(-C_STICK_FULL);   // (a tilt in Start's pause is Start's pause's stick: no C-stick of its own)
  CHECK(r.Now() == Mode::Paused && !h.Owns());
  f = next(0, 0, Pad{.buttons = BUTTON_START});
  CHECK(r.Now() == Mode::Countdown && !h.Owns());
}

// A GameCube controller's C-stick at rest, a few counts off its origin (owner 2026-11-19: "When I tried to drive it
// would just get stuck on the rewind and I couldn't unstuck it"): the host gives the game's clamp of it, so such a rest
// is 0 or near it; a tilt takes half the throw to begin and lasts until the stick is back under a quarter; a C-stick
// held as the race begins is no rewind until it has been at rest; A resumes once it is.
void TestTheCStickTakesAClearTilt()
{
  Rewind r(1000, Words{.save = false});
  HoldToRewind h;
  int step = 0;
  u32 t = 1000;
  // a racing frame with the C-stick at c: the race runs on, the player's pad as it is
  const auto racing = [&](int c, int frames) {
    bool ran = true;
    for (int i = 0; i < frames; ++i, ++t)
    {
      const Frame f = r.Next(h.Merge(Pad{}, PAD_A, c, 0, r.Now(), &step), t);
      ran = ran && f.run && f.step == t && !h.Owns();
      r.Ran(t);
    }
    return ran;
  };
  const auto next = [&](int c, u16 buttons = 0) {
    const Pad pad = h.Merge(Pad{}, buttons, c, 0, r.Now(), &step);
    return r.Next(pad);
  };
  // held full left as the race begins (the drive's X, a practice's start): no rewind until it has been let go
  CHECK(racing(-C_STICK_FULL, 60) && r.Now() == Mode::Racing);
  // let go to a rest off centre, then a light touch: still racing
  CHECK(racing(-(C_STICK_RELEASE - 1), 60) && racing(C_STICK_START - 1, 60) && racing(-(C_STICK_START - 1), 60));
  CHECK(r.Now() == Mode::Racing && r.Count().pauses == 0);
  // half the throw: the race stands and scrubs back
  Frame f = next(-C_STICK_START, PAD_A);
  CHECK(r.Now() == Mode::Paused && h.Owns());
  const u32 front = r.Position();
  // back towards the centre but over the release: it still scrubs, and A resumes nothing
  for (int i = 0; i < 10; ++i)
    f = next(-C_STICK_RELEASE, i % 2 ? PAD_A : 0);
  CHECK(r.Now() == Mode::Paused && r.Position() < front);
  // under the release (a rest off centre): the picture stays; A resumes after the countdown
  const u32 shown = r.Position();
  f = next(-(C_STICK_RELEASE - 1));
  CHECK(r.Position() == shown);
  f = next(-(C_STICK_RELEASE - 1), PAD_A);
  CHECK(r.Now() == Mode::Countdown);
  for (int i = 0; i < 100 && !f.run; ++i)
    f = next(C_STICK_RELEASE - 1, PAD_A);
  CHECK(f.run && f.branch && f.step == shown && r.Now() == Mode::Racing);
}

// The C-stick's up saves and its down loads (the coordinator, 2026-11-20: the drive's save states, the same input in every
// practice): a clear push up is Practice's save (the moment on screen), down its load (the countdown, then the race on
// from the save by a branch), one press a push however long it is held; a push mostly across is the rewind's, never a
// save, and the one that began holds until it ends; none before the C-stick has been at rest; the D-pad's own save and
// load pass as before; a load with no save does nothing; Start in the same frame comes first and the save a frame later.
void TestTheCStickSavesAndLoads()
{
  Rewind r(1000, Words{.reach = DRIVE_REACH});
  HoldToRewind h;
  int step = 0;
  u32 t = 1000;
  // one displayed frame: the C-stick (x, y), the game's pad's buttons, the player's own pad; a racing frame runs its step
  const auto next = [&](int x, int y, u16 buttons = 0, Pad own = {}) {
    const Frame f = r.Next(h.Merge(own, buttons, x, y, r.Now(), &step), t);
    if (f.run)
    {
      if (f.branch)
        t = f.step;
      r.Ran(t++);
    }
    return f;
  };
  // held up as the race begins: no save until it has been at rest
  for (int i = 0; i < 30; ++i)
    CHECK(!next(0, C_STICK_THROW).saved);
  CHECK(r.Count().saves == 0 && !r.Save());
  for (int i = 0; i < 30; ++i)
    next(0, 0);
  // a load with no save: nothing
  CHECK(!next(0, -C_STICK_THROW).loaded && r.Now() == Mode::Racing);
  next(0, 0);
  // up: one save at the front, however long it is held; a push under the start is none
  CHECK(!next(0, C_STICK_START - 1).saved);
  const u32 at = r.Front();
  Frame f = next(0, C_STICK_START);
  CHECK(f.saved && r.Save() && *r.Save() == at && r.Count().saves == 1);
  for (int i = 0; i < 40; ++i)
    CHECK(!next(0, C_STICK_RELEASE).saved);
  CHECK(r.Count().saves == 1 && r.Now() == Mode::Racing);
  for (int i = 0; i < 100; ++i)
    next(0, 0);
  const u32 front = r.Front();
  // down: the load, its countdown standing at the save, then the race on from it (a branch)
  f = next(0, -C_STICK_FULL);
  CHECK(f.loaded && !f.run && f.step == at && r.Now() == Mode::Countdown && r.Count().loads == 1);
  for (int i = 0; i < 100 && !f.run; ++i)
    f = next(0, -C_STICK_FULL);
  CHECK(f.run && f.branch && f.step == at && r.Front() == at + 1 && r.Front() < front && r.Count().loads == 1);
  next(0, 0);
  // diagonal, mostly across: the rewind's pause, never a save; up meanwhile: still the rewind's until it ends
  f = next(-C_STICK_FULL, C_STICK_START);
  CHECK(r.Now() == Mode::Paused && h.Owns() && !f.saved);
  for (int i = 0; i < 5; ++i)
    CHECK(!next(-C_STICK_RELEASE, C_STICK_FULL).saved);
  CHECK(r.Count().saves == 1);
  // let go, then up while the C-stick's picture stands: the moment shown is saved; down loads it (its countdown)
  next(0, 0);
  const u32 shown = r.Position();
  CHECK(shown < r.Front() && next(0, C_STICK_FULL).saved && *r.Save() == shown);
  next(0, 0);
  f = next(0, -C_STICK_FULL);
  CHECK(f.loaded && r.Now() == Mode::Countdown);
  for (int i = 0; i < 100 && !f.run; ++i)
    f = next(0, 0);
  CHECK(f.run && f.branch && f.step == shown);
  // up mostly, then pushed across: the save, and no rewind until the C-stick has come back
  next(0, 0);
  CHECK(next(C_STICK_START, C_STICK_FULL).saved && r.Count().saves == 3);
  for (int i = 0; i < 5; ++i)
    next(C_STICK_FULL, C_STICK_RELEASE);
  CHECK(r.Now() == Mode::Racing && !h.Owns());
  next(0, 0);
  // the D-pad's own save and load pass as ever (a practice's pad)
  CHECK(next(0, 0, 0, Pad{.buttons = BUTTON_RIGHT}).saved && r.Count().saves == 4);
  next(0, 0);
  // the A of the C-stick's resume and a push up in one frame: the resume first, the save the frame after
  next(-C_STICK_FULL, 0);
  next(0, 0);
  CHECK(r.Now() == Mode::Paused);
  f = next(0, C_STICK_FULL, PAD_A);
  CHECK(!f.saved && r.Now() == Mode::Countdown);
  f = next(0, C_STICK_FULL);
  CHECK(f.saved && r.Count().saves == 5);
}

void TestPracticeWithRewind()
{
  TestTheCStickSavesAndLoads();
  TestTheDrivesHoldToRewind();
  TestTheCStickTakesAClearTilt();
  TestTheStickScrubsOnACurve();
  TestTheRollingBuffer();
  TestTheSaveAndItsExpiry();
  TestABranchOnResume();
  TestALoadRunsTheCountdown();
  TestTheRunKeptForTheReplay();
  TestAPracticesWords();
  TestThePauseAsStoodSteps();
  TestTheTimelineLeavesStoodStepsOut();
}
