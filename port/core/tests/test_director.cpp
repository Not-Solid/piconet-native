// The camera director (fzgx/spectator.h): who a watching game follows when nobody is at its controls. The start,
// the leader, the fights for a place, the shots' least and most length, a racer out, away or finished, the
// finish, and that the same steps give the same cuts.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "harness.h"

#include "fzgx/spectator.h"

#include <algorithm>
#include <vector>

using namespace fzgx::spectator;

namespace
{
// A race of `n` racers on a straight: racer n-1 leads, 100 apart, each a distance a step on (`pace`); with
// `finish` the leader has that far to go. The places follow the distances; finishers keep theirs.
struct Race
{
  Racers r{};
  std::array<float, MOST> pace{};
  std::array<u32, MOST> finished_as{};
  u32 n, step = 0, finishers = 0;
  std::vector<Cut> cuts;

  explicit Race(u32 racers, float finish = -1) : n(racers)
  {
    for (u32 i = 0; i < n; ++i)
    {
      r[i].present = true;
      r[i].rank = n - 1 - i;
      r[i].distance = 1000.0f + 100.0f * static_cast<float>(i);
      r[i].left = finish < 0 ? -1.0f : finish + 100.0f * static_cast<float>(n - 1 - i);
      pace[i] = 1.0f;
    }
  }
  void Humans(std::initializer_list<u32> seats)
  {
    for (const u32 i : seats)
      r[i].human = true;
  }
  void Place()
  {
    std::array<u32, MOST> order{};
    for (u32 i = 0; i < n; ++i)
      order[i] = i;
    const auto group = [&](u32 i) { return r[i].finished ? 0 : r[i].out ? 2 : 1; };
    std::sort(order.begin(), order.begin() + n, [&](u32 a, u32 b) {
      if (group(a) != group(b))
        return group(a) < group(b);
      if (group(a) == 0)
        return finished_as[a] < finished_as[b];
      return r[a].distance != r[b].distance ? r[a].distance > r[b].distance : a > b;
    });
    for (u32 k = 0; k < n; ++k)
      r[order[k]].rank = k;
  }
  void Move(u32 racer, float by)
  {
    r[racer].distance += by;
    if (r[racer].left >= 0)
      r[racer].left = std::max(r[racer].left - by, 0.0f);
    Place();
  }
  // the director's steps up to `until` (not that one), each followed by the race's
  void Run(Director& d, u32 until)
  {
    for (; step < until; ++step)
    {
      if (const Cut cut = d.Step(step, r))
        cuts.push_back(cut);
      for (u32 i = 0; i < n; ++i)
      {
        if (!Racing(r[i]))
          continue;
        r[i].distance += pace[i];
        if (r[i].left < 0)
          continue;
        r[i].left = std::max(r[i].left - pace[i], 0.0f);
        if (r[i].left == 0)
        {
          r[i].finished = true;
          finished_as[i] = finishers++;
        }
      }
      Place();
    }
  }
  bool Was(std::size_t k, u32 at, u32 from, u32 to, Why why) const
  {
    return k < cuts.size() && cuts[k].step == at && cuts[k].from == from && cuts[k].to == to && cuts[k].why == why;
  }
};
constexpr DirectorNumbers N{};
}  // namespace

void TestTheDirectorsWords()
{
  BEGIN_TEST();
  CHECK(DirectionOf("auto") == Direction::Auto && DirectionOf("leader") == Direction::Leader);
  CHECK(DirectionOf("off") == Direction::Off && DirectionOf("") == Direction::Off && DirectionOf(nullptr) == Direction::Off);
  CHECK(DirectionOf("Auto") == Direction::Off);  // (the launch file's reader takes only the three words)
  CHECK(std::string(DirectionName(Direction::Auto)) == "auto" && std::string(WhyText(Why::Battle)) == "battle");
  // off: no step decides anything
  Race race(4);
  Director off(Direction::Off);
  race.Run(off, 2000);
  CHECK(race.cuts.empty() && off.follow() == NOBODY);
}

void TestTheDirectorStartsAtTheFront()
{
  BEGIN_TEST();
  {
    Race race(6);
    Director d(Direction::Auto);
    race.Run(d, 1);
    CHECK(race.cuts.size() == 1 && race.Was(0, 0, NOBODY, 5, Why::Start));
    CHECK(d.follow() == 5 && d.exact());
  }
  {
    // a player's machine before any computer's, while a player races
    Race race(6);
    race.Humans({1, 3});
    Director d(Direction::Auto);
    race.Run(d, 1);
    CHECK(race.Was(0, 0, NOBODY, 3, Why::Start));
  }
  {
    // a game that joined late says so, and its cuts are its own
    Race race(6);
    Director d(Direction::Auto);
    const Cut cut = d.Step(4000, race.r, false);
    CHECK(cut.why == Why::Joined && cut.to == 5 && !d.exact());
  }
}

void TestTheDirectorFollowsTheLeader()
{
  BEGIN_TEST();
  Race race(4);
  Director d(Direction::Leader);
  race.Run(d, 100);
  race.Move(2, 150);  // racer 2 takes the lead at step 100
  CHECK(race.r[2].rank == 0);
  race.Run(d, 2000);
  // the cut waits for the shot's least length, and the leader's shot has no most
  CHECK(race.cuts.size() == 2 && race.Was(1, N.shot_least, 3, 2, Why::Leader));
  // "leader" shows no fight: two racers side by side further back change nothing
  race.Move(0, 95);
  race.Run(d, 6000);
  CHECK(race.cuts.size() == 2);
}

void TestTheDirectorShowsAFightForAPlace()
{
  BEGIN_TEST();
  {
    Race race(6);
    race.Move(2, 80);  // racer 2 (fifth... fourth) 20 behind racer 3 from the start
    Director d(Direction::Auto);
    race.Run(d, N.shot_least + 140);
    // at the leader's shot's least length (the pair has been close longer than battle_steps): the one behind
    CHECK(race.cuts.size() == 2 && race.Was(1, N.shot_least, 5, 2, Why::Battle));
    race.Move(2, -500);  // the fight is over 140 steps into its shot
    race.Run(d, 2 * N.shot_least + N.shot_most);
    // back to the leader, not before the fight's shot lasted its least
    CHECK(race.cuts.size() == 3 && race.Was(2, 2 * N.shot_least, 2, 5, Why::Leader));
    // no fight on: the leader's shot runs its most, then a look at the closest pair, and back
    race.Run(d, 2 * N.shot_least + N.shot_most + N.roam_steps + 1);
    CHECK(race.cuts.size() == 5);
    CHECK(race.Was(3, 2 * N.shot_least + N.shot_most, 5, 4, Why::Roam));
    CHECK(race.Was(4, 2 * N.shot_least + N.shot_most + N.roam_steps, 4, 5, Why::Leader));
  }
  {
    // a fight that goes on: its shot ends at the most, the leader's lasts its least, the fight again
    Race race(6);
    race.Move(2, 80);
    Director d(Direction::Auto);
    race.Run(d, 3000);
    CHECK(race.cuts.size() == 4);
    CHECK(race.Was(2, N.shot_least + N.shot_most, 2, 5, Why::Leader));
    CHECK(race.Was(3, 2 * N.shot_least + N.shot_most, 5, 2, Why::Battle));
  }
  {
    // two racers must have stayed close battle_steps: a pair that closes up at step 700 is cut to at 700 + that
    Race race(6);
    Director d(Direction::Auto);
    race.Run(d, 700);
    race.Move(2, 80);
    race.Run(d, 1200);
    CHECK(700 + N.battle_steps > N.shot_least);
    CHECK(race.cuts.size() == 2 && race.Was(1, 700 + N.battle_steps, 5, 2, Why::Battle));
  }
  {
    // only the first places: a fight for place battle_places + 1 is not one
    Race race(10);
    race.Move(1, 80);  // racer 1 (ninth) behind racer 2 (eighth)
    Director d(Direction::Auto);
    race.Run(d, 1000);
    CHECK(race.cuts.size() == 1);
    // ... and of two fights the closer
    race.Move(7, 70);  // third 30 behind second
    race.Move(5, 90);  // fifth 10 behind fourth
    race.Run(d, 1100);
    CHECK(race.cuts.size() == 1);  // (not close long enough yet)
    race.Run(d, 1000 + N.battle_steps + 1);
    CHECK(race.cuts.size() == 2 && race.Was(1, 1000 + N.battle_steps, 9, 5, Why::Battle));
  }
  {
    // players first: of a pair the player is shown, the one ahead too; a pair of computers is no fight
    Race race(6);
    race.Humans({5, 3});
    race.Move(2, 80);  // a computer 20 behind player 3
    race.Move(0, 95);  // two computers side by side
    Director d(Direction::Auto);
    race.Run(d, 1000);
    CHECK(race.cuts.size() == 2 && race.Was(1, N.shot_least, 5, 3, Why::Battle));
  }
}

void TestTheDirectorLeavesARacerWhoIsOut()
{
  BEGIN_TEST();
  {
    // the cameras' own next racer (the next in race order), at once; held a whole shot, then the players' leader
    Race race(5);
    race.Humans({4, 2});
    Director d(Direction::Leader);
    race.Run(d, 10);
    race.r[4].out = true;  // (its place stays until the game moves it down)
    CHECK(CamerasNext(race.r, 4) == 3);
    race.Run(d, 1000);
    CHECK(race.cuts.size() == 3);
    CHECK(race.Was(1, 10, 4, 3, Why::Out));
    CHECK(race.Was(2, 10 + N.shot_least, 3, 2, Why::Leader));
  }
  {
    // the cameras' next has finished and another still races: that one
    Race race(3);
    race.Humans({0});
    race.r[2].finished = true;
    Director d(Direction::Auto);
    race.Run(d, 10);
    CHECK(race.Was(0, 0, NOBODY, 0, Why::Start));
    race.r[0].out = true;
    race.Place();
    CHECK(CamerasNext(race.r, 0) == 2);
    race.Run(d, 400);
    CHECK(race.cuts.size() == 2 && race.Was(1, 10, 0, 1, Why::Out));
  }
  {
    // nobody else: the picture stays
    Race race(1);
    Director d(Direction::Auto);
    race.Run(d, 10);
    race.r[0].out = true;
    race.Run(d, 400);
    CHECK(race.cuts.size() == 1 && CamerasNext(race.r, 0) == NOBODY);
  }
  {
    // its player left (the AI drives it): a moment, then the players' leader
    Race race(3);
    race.Humans({2, 1});
    Director d(Direction::Leader);
    race.Run(d, 50);
    race.r[2].human = false;
    race.r[2].away = true;
    race.Run(d, 1000);
    CHECK(race.cuts.size() == 2 && race.Was(1, 50 + N.out_hold, 2, 1, Why::Away));
  }
  {
    // ... with no player racing, a seat the AI drives is a computer's as any other: no cut for it
    Race race(3);
    for (u32 i = 0; i < 3; ++i)
      race.r[i].away = true;
    Director d(Direction::Leader);
    race.Run(d, 1000);
    CHECK(race.cuts.size() == 1);
  }
}

void TestTheDirectorHoldsAShotAfterAForcedCut()
{
  BEGIN_TEST();
  {
    // a fight shown, its racer goes out: the cut to the cameras' next is at once, and the next cut of the director's
    // own (back to the leader) not before that shot's least length (the owner, 2026-12-03: "Make the time between
    // switching to another player longer"; before, it came out_hold after the forced cut)
    Race race(6);
    race.Move(2, 80);  // racer 2 20 behind racer 3: a fight
    Director d(Direction::Auto);
    race.Run(d, N.shot_least + 100);
    CHECK(race.cuts.size() == 2 && race.Was(1, N.shot_least, 5, 2, Why::Battle));
    race.r[2].out = true;  // (its place stays until the game moves it down)
    CHECK(CamerasNext(race.r, 2) == 1);
    const u32 out_at = race.step;
    race.Run(d, out_at + 3 * N.shot_least);
    CHECK(race.cuts.size() >= 4 && race.Was(2, out_at, 2, 1, Why::Out));
    CHECK(race.Was(3, out_at + N.shot_least, 1, 5, Why::Leader));
    // every cut of the director's own comes a shot's least length after the one before it
    for (std::size_t k = 1; k < race.cuts.size(); ++k)
      CHECK(race.cuts[k].step - race.cuts[k - 1].step >= N.shot_least || race.cuts[k].why == Why::Out);
  }
  {
    // a racer followed goes out near the leader's finish: the forced shot gives way to the leader's finish call
    // after out_hold, not a whole shot later (the winner's line is in the picture)
    Race race(5, 3000);  // racer 4 leads and finishes at step 3000
    race.Move(1, 80);    // racer 1 20 behind racer 2: a fight
    Director d(Direction::Auto);
    race.Run(d, 2100);
    CHECK(race.cuts.size() == 2 && race.Was(1, N.shot_least, 4, 1, Why::Battle));
    race.r[1].out = true;
    CHECK(CamerasNext(race.r, 1) == 0);
    race.Run(d, 3000);
    CHECK(race.cuts.size() == 4 && race.Was(2, 2100, 1, 0, Why::Out));
    CHECK(race.cuts[3].why == Why::Finish && race.cuts[3].to == 4);
    CHECK(race.cuts[3].step >= 2100 + N.out_hold && race.cuts[3].step > 3000 - N.finish_call - 2 &&
          race.cuts[3].step <= 3000 - N.finish_call + 1);
  }
}

void TestTheDirectorCoversTheFinish()
{
  BEGIN_TEST();
  {
    // each finisher a moment past the line, then the next still racing; the last one stays
    Race race(3, 300);
    race.pace = {0.25f, 0.5f, 1.0f};  // racer 2 finishes at step 300, 1 at 800, 0 at 2000
    Director d(Direction::Auto);
    race.Run(d, 4000);
    CHECK(race.cuts.size() == 3);
    CHECK(race.Was(1, 300 + N.finish_hold, 2, 1, Why::Finished));
    CHECK(race.Was(2, 800 + N.finish_hold, 1, 0, Why::Finished));
    CHECK(d.follow() == 0 && race.r[0].finished);
  }
  {
    // no shot of another racer begins when the leader is near its finish: the fight behind is not cut to
    Race race(4, 1000);
    race.Move(0, 80);
    Director d(Direction::Auto);
    race.Run(d, 1000 + N.finish_hold);
    CHECK(race.cuts.size() == 1);
  }
  {
    // a fight shown is left for the leader when it is finish_call from the line
    Race race(4, 3000);
    race.Move(0, 80);
    DirectorNumbers numbers;
    numbers.shot_most = 5000;
    Director d(Direction::Auto, numbers);
    race.Run(d, 3000);
    CHECK(race.cuts.size() == 3 && race.cuts[1].why == Why::Battle && race.cuts[2].why == Why::Finish);
    CHECK(race.cuts[2].to == 3 && race.cuts[2].step > 3000 - N.finish_call - 2 && race.cuts[2].step <= 3000 - N.finish_call + 1);
    CHECK(d.ToFinish(race.r, 0) == Director::NEVER || d.ToFinish(race.r, 0) < 400);
  }
  {
    // no cut away from a racer about to finish: overtaken 200 steps from the line, it stays in the picture
    Race race(2, 1000);
    Director d(Direction::Leader);
    race.Run(d, 800);
    race.Move(0, 150);
    CHECK(race.r[0].rank == 0);
    race.Run(d, 1000);
    CHECK(race.cuts.size() == 1 && d.follow() == 1);
  }
}

void TestTheDirectorCutsAlikeEverywhere()
{
  BEGIN_TEST();
  // the same race given twice: the same cuts; a frame that shows a step again changes nothing
  const auto run = [](bool again) {
    Race race(8, 5000);
    race.Humans({7, 5, 4, 1});
    race.pace = {1.0f, 1.01f, 1.0f, 1.0f, 1.02f, 1.03f, 1.0f, 1.0f};
    Director d(Direction::Auto);
    std::vector<Cut> cuts;
    for (; race.step < 6000;)
    {
      if (again && race.step % 7 == 3)
        CHECK(!d.Step(race.step == 0 ? 0 : race.step - 1, race.r));
      race.Run(d, race.step + 1);
    }
    CHECK(d.exact());
    return race.cuts;
  };
  const std::vector<Cut> a = run(false), b = run(true);
  CHECK(a.size() > 3 && a.size() == b.size());
  for (std::size_t k = 0; k < a.size() && k < b.size(); ++k)
    CHECK(a[k].step == b[k].step && a[k].to == b[k].to && a[k].why == b[k].why);
  // every shot of a racer still racing lasts the least
  for (std::size_t k = 1; k < a.size(); ++k)
    CHECK(a[k].step - a[k - 1].step >= N.shot_least || a[k].why == Why::Finished || a[k].why == Why::Out);
  // a few steps skipped: the shot goes on, the cuts no longer exact; a jump: chosen anew
  Race race(4);
  Director d(Direction::Auto);
  race.Run(d, 100);
  race.step += 3;
  race.Run(d, 200);
  CHECK(race.cuts.size() == 1 && !d.exact());
  race.step += 500;
  race.Run(d, 800);
  CHECK(race.cuts.size() == 2 && race.cuts[1].why == Why::Moved);
  race.step = 50;
  race.Run(d, 60);
  CHECK(race.cuts.size() == 3 && race.cuts[2].why == Why::Moved && race.cuts[2].step == 50);
}

void TestTheControlsUnderTheDirector()
{
  BEGIN_TEST();
  Race race(6);
  Controls c(Role::Spectator, 1, 0);
  CHECK(!c.Direct(Direction::Off, true) && c.how() == Follow::Chosen && c.director() == nullptr);
  CHECK(c.Direct(Direction::Auto, true) && c.how() == Follow::Director);
  // the first frame of the race: the cut from the seat the game was given to the front
  Frame f = c.Next(Pad{}, race.r, 0);
  CHECK(f.cut.why == Why::Start && f.follow == 5 && f.follow_changed);
  f = c.Next(Pad{}, race.r, 1);
  CHECK(!f.cut && f.follow == 5 && !f.follow_changed);
  // the cameras moved by themselves (the racer went out): the director's cut is to the same racer, no second change
  race.r[5].out = true;
  c.Seen(4);
  f = c.Next(Pad{}, race.r, 2);
  CHECK(f.cut.why == Why::Out && f.cut.to == 4 && f.follow == 4 && !f.follow_changed);
  // somebody at the controls takes the choice back for good
  f = c.Next(Pad{PAD_LEFT, 0}, race.r, 3);
  CHECK(c.how() == Follow::Chosen && f.follow_changed && !f.cut);
  const u32 chosen = f.follow;
  for (u32 step = 4; step < 3000; ++step)
    f = c.Next(Pad{}, race.r, step);
  CHECK(f.follow == chosen && c.director()->cuts() == 2);
  // a course that allows no other racer: no director
  Controls fixed(Role::Replay, 41, 2);
  CHECK(!fixed.Direct(Direction::Auto, true) && fixed.director() == nullptr);
  f = fixed.Next(Pad{}, race.r, 0);
  CHECK(f.follow == 2 && !f.cut);
}
