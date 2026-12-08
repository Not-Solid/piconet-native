// The results' clock the menu shows (session.cpp SeeTheResultsClock, ResultsClockOf; app_core_results_clock): the
// standing page's time left until the A pressed for the player, and its whole time, from the same timers that press
// it (PassTheFirstResultsPageInTime, LeaveTheResultsInTime); 0 left after the first automatic A; nothing for a
// spectator, a playback or a practice, nothing once the page is left, nothing when the hook has not seen the page for
// half a second.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "harness.h"
#include "net_internal.h"

namespace
{
void Racing(net::Session& s)
{
  s.phase = net::Phase::Running;
  s.go = true;
  s.my_seat = 0;
  s.my_index = 0;
  s.watch = net::Watch::Racing;
}
}  // namespace

void TestTheResultsClockCountsTheStandingPage()
{
  TestHost host;
  auto now = std::chrono::steady_clock::time_point{} + std::chrono::hours(1);
  host.time = now;
  Init(host, Options{});
  Guest g(host, Data());
  LinkMainRel(g);
  const auto page = [&](u8 state, u32 rules) {
    g.Write16(MODULE + net::PHASE, 0x2A);
    g.Write32(MODULE + net::BSS + 0x3C30, rules);
    g.Write8(MODULE + net::BSS + 0x8E51D, state);
  };
  const auto at = [&](std::chrono::milliseconds t) { *host.time = now + t; };
  const auto hook = [&](net::Session& s) {   // (RunSession's order)
    net::SayResultsLeavable(g, s);
    net::PassTheFirstResultsPageInTime(g, s);
    net::LeaveTheResultsInTime(g, s);
    net::SeeTheResultsClock(g, s);
  };
  std::int32_t left = -1, total = -1;
  const auto clock = [&](const net::Session& s) { return net::ResultsClockOf(s, &left, &total); };
  {
    net::Session s;
    Racing(s);
    g.Write16(MODULE + net::PHASE, 0x29);   // racing: no results, no clock
    at(std::chrono::seconds(5));
    hook(s);
    CHECK(!clock(s));
    page(0, 0x04000000);   // the results bit not set: the pages do not run
    hook(s);
    CHECK(!clock(s));
    page(0, 0x04001000);   // the race's own page stands from 10 s: 15 s of 15
    at(std::chrono::seconds(10));
    hook(s);
    CHECK(clock(s) && left == 15000 && total == 15000);
    at(std::chrono::milliseconds(14'000));
    hook(s);
    CHECK(clock(s) && left == 11000 && total == 15000);
    // the hook not seen for half a second (the game's frames stopped): nothing; seen again: the clock again
    at(std::chrono::milliseconds(14'499));
    CHECK(clock(s) && left == 10501);
    at(std::chrono::milliseconds(14'500));
    CHECK(!clock(s));
    hook(s);
    CHECK(clock(s) && left == 10500);
    // the A pressed for the player at 25 s: 0 left of the same 15 s, through the 3 s repeats
    at(std::chrono::seconds(25));
    hook(s);
    CHECK(g.Read32(net::PRESS_A) == 1 && clock(s) && left == 0 && total == 15000);
    g.Write32(net::PRESS_A, 0);
    at(std::chrono::seconds(28));
    hook(s);
    CHECK(s.first_page_presses == 2 && clock(s) && left == 0 && total == 15000);
    g.Write32(net::PRESS_A, 0);
    // every racer's page from 29 s: 30 s of 30, counting down, 0 once its A is pressed
    page(7, 0x04001000);
    at(std::chrono::seconds(29));
    hook(s);
    CHECK(clock(s) && left == 30000 && total == 30000);
    at(std::chrono::seconds(50));
    hook(s);
    CHECK(clock(s) && left == 9000 && total == 30000);
    at(std::chrono::seconds(59));
    hook(s);
    CHECK(s.leave_pressed && clock(s) && left == 0 && total == 30000);
    g.Write32(net::PRESS_A, 0);
    // the page left (state 8, leaving): nothing at once, not half a second later
    page(8, 0x04001000);
    at(std::chrono::milliseconds(59'100));
    hook(s);
    CHECK(!clock(s));
    // the results left (the game's stop): nothing, whatever the page
    page(7, 0x04001000);
    hook(s);
    CHECK(clock(s));
    s.exit_sent = true;
    CHECK(!clock(s));
    hook(s);
    s.exit_sent = false;
    CHECK(!clock(s));
  }
  // a mode's points pages: each its own 15 s
  {
    net::Session s;
    Racing(s);
    page(0, 0x04001000);
    at(std::chrono::seconds(200));
    hook(s);
    page(3, 0x04001000);   // VS RESULTS from 201 s (the first page's A taken at once)
    at(std::chrono::seconds(201));
    hook(s);
    CHECK(clock(s) && left == 15000 && total == 15000);
    at(std::chrono::seconds(206));
    hook(s);
    CHECK(clock(s) && left == 10000);
    at(std::chrono::seconds(216));
    hook(s);
    CHECK(clock(s) && left == 0 && s.first_page_presses == 1);
    g.Write32(net::PRESS_A, 0);
    page(4, 0x04001000);   // VS TOTAL RANKING: 15 s again
    at(std::chrono::seconds(217));
    hook(s);
    CHECK(clock(s) && left == 15000 && total == 15000);
  }
  // a race handed back (leaving): nothing
  {
    net::Session s;
    Racing(s);
    page(0, 0x04001000);
    at(std::chrono::seconds(300));
    hook(s);
    CHECK(clock(s));
    s.leaving = true;
    CHECK(!clock(s));
  }
  // a spectator, a playback, a practice: never a clock
  for (const auto& other : {+[](net::Session& s) { s.playback = true; }, +[](net::Session& s) { s.practice = true; },
                            +[](net::Session& s) { s.watcher = true; }})
  {
    net::Session s;
    Racing(s);
    other(s);
    page(0, 0x04001000);
    at(std::chrono::seconds(400));
    hook(s);
    CHECK(!clock(s));
    page(7, 0x04001000);
    at(std::chrono::seconds(401));
    hook(s);
    CHECK(!clock(s));
  }
  // no session: nothing (app_core_results_clock between races)
  CHECK(!net::ResultsClock(&left, &total));
  Shutdown();
  Init(host, Options{});
}
