// High refresh with no step ahead (runahead.cpp, AURORA_RUNAHEAD_AFTER, on by default with AURORA_REDRAW): the tick runs nothing of the
// game's, the request leaves at DRAW_ASK = 1 with the poses after the true step and the command stream's position the tick
// saw; none when no step ran since the tick (a pause, a held frame) or when the race's guards no longer hold there.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "harness.h"
#include "net_internal.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "fzgx/runahead.h"

using namespace fzgx;

namespace
{
void Float(Guest& g, u32 a, float f)
{
  u32 v;
  std::memcpy(&v, &f, 4);
  g.Write32(a, v);
}

float FloatAt(const Guest& g, u32 a)
{
  const u32 v = g.Read32(a);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

constexpr u32 B = game::REL_BSS_AT;
constexpr u32 MACHINES = 0x80800000, OBJECT = 0x80810000, RECORDS = 0x80820000;
constexpr u32 POSE = 0x14C, PAUSE_WORD = B + 0x26B50;

// A race frame: main.rel, running, the race's phase, the chase camera of one viewport, two machines standing at x 0 and 1.
void ARace(Guest& g)
{
  g.Write32(net::MODULE_POINTER, layout::MAIN_REL);
  g.Write32(layout::CONTROL + 120, 1);
  g.Write16(game::PHASE_AT, 0x29);
  g.Write32(game::MACHINES_AT, MACHINES);
  g.Write8(game::MACHINE_COUNT_AT, 2);
  g.Write32(B + 0xF68, OBJECT);
  g.Write32(B + 0xF6C, RECORDS);
  g.Write8(OBJECT + 0x49, 1);
  for (u32 i = 0; i < 30; ++i)
    for (u32 k : {0u, 5u, 10u})
      Float(g, MACHINES + i * game::MACHINE_SIZE + POSE + 4 * k, 1.0f);
  Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, 1.0f);
  for (u32 k : {0u, 5u, 10u})
  {
    Float(g, RECORDS + 0xAC + 4 * k, 1.0f);
    Float(g, RECORDS + 0xDC + 4 * k, 1.0f);
  }
}
}  // namespace

void TestHighRefreshWithNoStepAhead()
{
  BEGIN_TEST();
  TestHost host;
  Init(host, Options{});
  net::s_session = std::make_unique<net::Session>();
  Guest g(host, Data());
  ARace(g);
  setenv("AURORA_RUNAHEAD", "240", 1);
  setenv("AURORA_REDRAW", "1", 1);
  u64 position = 500;
  u32 ran = 0;
  std::vector<runahead::RedrawRequest> asked;
  runahead::Start([](float) {}, [&](u32) { ++ran; }, [&](const runahead::RedrawRequest& r) { asked.push_back(r); },
                  [&] { return position; });
  CHECK(runahead::On());
  const auto frame = [&](u32 step, bool steps, bool tick = true) {
    g.Write32(net::STEP, step);
    const bool ahead = tick && runahead::Begin();
    CHECK(!ahead);  // nothing runs at the tick
    CHECK(!runahead::Inside());
    if (steps)
      g.Write32(net::STEP, step + 1);
  };
  // the first tick has no tick before it: no pictures
  Float(g, RECORDS + 8, 90.0f);  // the camera's field of view, degrees, and its picture's width over its height
  Float(g, RECORDS + 0xC, 1.0f);
  frame(100, true);
  runahead::TimeTheDrawing(1);
  runahead::TimeTheDrawing(2);
  CHECK(asked.empty());
  // the next: the true step moves machine 1 from x 1 to 3 and narrows the field of view from 90 to 50 degrees, and the stream has
  // moved on by its drawing's start
  frame(101, false);
  position = 520;
  Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, 3.0f);
  Float(g, RECORDS + 8, 50.0f);
  g.Write32(net::STEP, 102);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 1);
  if (asked.size() == 1)
  {
    const runahead::RedrawRequest& r = asked[0];
    CHECK(r.position == 500);  // the tick's: the request belongs to the copy just before it
    CHECK(r.machines == 3u);
    CHECK(r.pictures == 3);
    CHECK(r.picture[0].fraction == 0.25f && r.picture[2].fraction == 0.75f);
    // machine 0 stood: the camera's correction (no turn, no move: the identity, drawn at the picture's own field of view: 80 degrees
    // a quarter on, 60 at three, against the true picture's 90); machine 1 a quarter of its move, x + 0.5
    const float at80 = 1.0f / std::tan(40.0f * 3.14159265f / 180.0f), at60 = 1.0f / std::tan(30.0f * 3.14159265f / 180.0f);
    CHECK(std::memcmp(r.picture[0].machine[0].data(), r.picture[0].camera.data(), sizeof(runahead::Matrix)) == 0);
    CHECK(std::fabs(r.picture[0].camera[0] - at80) < 1e-5f && std::fabs(r.picture[0].camera[5] - at80) < 1e-5f);
    CHECK(r.picture[0].camera[10] == 1.0f && r.picture[0].camera[3] == 0.0f);
    CHECK(std::fabs(r.picture[2].camera[0] - at60) < 1e-5f);
    CHECK(std::fabs(r.picture[0].machine[1][3] - 0.5f * at80) < 1e-5f);
    CHECK(std::fabs(r.picture[2].machine[1][3] - 1.5f * at60) < 1e-5f);
    CHECK(std::fabs(r.at[1][0] - 1.0f) < 1e-5f);  // its place in the true picture's view: where the tick saw it
    CHECK(r.view[0] == 1.0f && r.view[5] == 1.0f && r.view[10] == 1.0f && r.view[3] == 0.0f);  // and that view itself
  }
  CHECK(FloatAt(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12) == 3.0f);  // nothing of the game's written
  runahead::TimeTheDrawing(1);  // (one request a tick)
  CHECK(asked.size() == 1);
  runahead::TimeTheDrawing(2);
  // a frame that ran no step (a pause pressed, a frame held): none
  frame(102, false);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 1);
  // a frame paused by its drawing: none
  frame(103, true);
  g.Write32(PAUSE_WORD, 1);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 1);
  g.Write32(PAUSE_WORD, 0);
  // a tick out of the race (here: its drawing skipped): DRAW_ASK = 1 asks nothing
  g.Write32(layout::DRAW_SKIP, 1);
  frame(105, true);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 1);
  g.Write32(layout::DRAW_SKIP, 0);
  // two steps in one frame (catching up): the pictures go to the picture it shows, still with the tick's position
  position = 900;
  frame(106, false);
  position = 950;
  g.Write32(net::STEP, 108);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 2);
  if (asked.size() == 2)
    CHECK(asked[1].position == 900);
  CHECK(ran == 0);  // the per-machine rollback is never told of a step run ahead
  runahead::TimeTheDrawing(2);
  // A picture that stands (practice's pause: every frame shows step 110 again, the tick reads 110 each time), then the race
  // goes on: the first frame that runs has its pictures, from the standing picture to its step, with its tick's position.
  frame(108, true);  // (not the step after 106's tick: none)
  runahead::TimeTheDrawing(1);
  frame(109, true);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 3);
  frame(110, false);  // the pause's frame: no step
  runahead::TimeTheDrawing(1);
  for (int k = 0; k < 3; ++k)
  {
    frame(110, false);
    runahead::TimeTheDrawing(1);
  }
  CHECK(asked.size() == 3);
  position = 1200;
  frame(110, false);  // the race goes on: the step runs after the tick
  position = 1230;
  Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, 5.0f);
  g.Write32(net::STEP, 111);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 4);
  if (asked.size() == 4)
  {
    CHECK(asked[3].position == 1200);
    CHECK(asked[3].pictures == 3);
    // a quarter of machine 1's move from x 3 to 5 (the field of view stands at 50 degrees: the camera's correction is none)
    CHECK(std::fabs(asked[3].picture[0].machine[1][3] - 0.5f) < 1e-5f);
    CHECK(asked[3].picture[0].camera[0] == 1.0f);
    CHECK(std::fabs(asked[3].at[1][0] - 3.0f) < 1e-5f);                         // from where the standing picture has it
  }
  frame(111, true);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 5);
  // the standing picture is not what the game holds at the tick (a load, a moment reached between): none
  frame(112, false);
  runahead::TimeTheDrawing(1);
  frame(112, false);
  runahead::TimeTheDrawing(1);
  Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, 9.0f);
  frame(112, true);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 5);
  // the frame after a standing picture ran two steps (a moment further on): none
  frame(113, true);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 6);
  frame(114, false);
  runahead::TimeTheDrawing(1);
  frame(114, false);
  runahead::TimeTheDrawing(1);
  frame(114, false);
  g.Write32(net::STEP, 116);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 6);
  const std::string report = runahead::Report();
  CHECK(report.find("1 of the requests after a picture that stood (1 more had moved since it)") != std::string::npos);
  CHECK(report.find("6 requests at the drawing") != std::string::npos);
  CHECK(report.find("9 passes with no step since the tick, 2 out of the race by then") != std::string::npos);
  CHECK(report.find("0/1/2/3/more 9/6/2/0/0") != std::string::npos);
  CHECK(report.find("against the next tick: 5 compared, machines differed 0, camera differed 0") != std::string::npos);
  CHECK(report.find("0 machines kept for a jump") != std::string::npos);
  // the camera follows seat 1 (its record's +2 is a half-word, the game's `lha 2(r29)`): its eye may move 3 x seat 1's
  // move + 10 a step, whatever seat 0 does (here it stands, like a racer out of the race). Seat 1 moves 4, the eye 20: no
  // cut. An empty seat (5, past the race's two machines) that jumps is not counted as a machine kept.
  g.Write16(RECORDS + 2, 1);
  frame(115, false);  // (the tick after the last: 114)
  Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, 13.0f);
  Float(g, MACHINES + 5 * game::MACHINE_SIZE + POSE + 12, 500.0f);
  Float(g, RECORDS + 0x10, 20.0f);
  g.Write32(net::STEP, 116);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 7);
  const std::string followed = runahead::Report();
  CHECK(followed.find(" 0 camera cuts;") != std::string::npos);
  CHECK(followed.find("0 machines kept for a jump") != std::string::npos);
  // the same eye move with the camera on seat 0, which stood: a cut
  g.Write16(RECORDS + 2, 0);
  frame(116, false);
  Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, 17.0f);
  Float(g, RECORDS + 0x10, 40.0f);
  g.Write32(net::STEP, 117);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 7);
  CHECK(runahead::Report().find(" 1 camera cuts;") != std::string::npos);
  // The TV cameras (mode 9: the title's attract camera, the spectators'): screen 0 is drawn from their own record (.bss
  // 0xF70; fn_1_5948), not the chase record, so the pictures between blend that record's view and field. A cut of their own
  // (the shot kind, +2, changes) is a cut. Mode 10 has none.
  constexpr u32 TV = 0x80828000;
  g.Write32(B + 0xF70, TV);
  g.Write8(OBJECT + 0x48, 9);
  for (u32 k : {0u, 5u, 10u})
  {
    Float(g, TV + 0xFC + 4 * k, 1.0f);
    Float(g, TV + 0x12C + 4 * k, 1.0f);
  }
  Float(g, TV + 0x58, 40.0f);  // its field and aspect (the chase record's say otherwise: unused now)
  Float(g, TV + 0x60, 1.0f);
  g.Write16(TV + 2, 3);
  frame(117, false);
  Float(g, TV + 0x12C + 12, -4.0f);  // the drawn view's translation: the eye moves 4 along x
  Float(g, TV + 0xFC + 12, -9.0f);  // (the record's other view, the step before's: not the one drawn)
  Float(g, TV + 0x58, 20.0f);
  g.Write32(net::STEP, 118);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 8);
  if (asked.size() == 8)
  {
    const runahead::RedrawRequest& r = asked[7];
    // a quarter of the way: the view moved by -1 along x, the field between 40 and 20 degrees (35), seen from the true 40's
    const double at35 = std::tan(20.0 * 3.14159265 / 180.0) / std::tan(17.5 * 3.14159265 / 180.0);
    CHECK(std::fabs(r.picture[0].camera[0] - at35) < 1e-4);
    CHECK(std::fabs(r.picture[0].camera[3] - (-1.0) * at35) < 1e-4);
    CHECK(r.picture[0].camera[10] == 1.0f && r.picture[0].camera[11] == 0.0f);
  }
  frame(118, false);
  g.Write16(TV + 2, 4);  // the TV camera's own cut: none
  g.Write32(net::STEP, 119);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 8);
  g.Write8(OBJECT + 0x48, 10);
  frame(119, false);
  g.Write32(net::STEP, 120);
  runahead::TimeTheDrawing(1);
  frame(120, false);
  g.Write32(net::STEP, 121);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 8);
  g.Write8(OBJECT + 0x48, 0);
  runahead::Stop();
  // AURORA_RUNAHEAD_AFTER=0: the step ahead again (here it finds no step wrapper in the image, and goes off), and none without REDRAW.
  // The wrapper is looked for only in a pass that has room for a step ahead (Begin: the fit, from the frame's recent times on the
  // wall clock, before FindManager), so these passes are given room (AURORA_TEST_FORCE_PICTURES, PicturesThatFit): until
  // 2026-12-10 a pass of a busy PC's had none (none_time), the wrapper unsought and run ahead still on: both checks below
  // failed in 1 core run of 12 beside test games and builds (and faults-1's once), 0 of 10 on a quiet PC.
  setenv("AURORA_TEST_FORCE_PICTURES", "1", 1);
  setenv("AURORA_RUNAHEAD_AFTER", "0", 1);
  net::s_session->watch = net::Watch::Drifting;  // (no input of a seat of this test's to send at the tick)
  runahead::Start([](float) {}, [&](u32) { ++ran; }, [&](const runahead::RedrawRequest& r) { asked.push_back(r); },
                  [&] { return position; });
  g.Write32(net::STEP, 200);
  CHECK(!runahead::Begin());
  g.Write32(net::STEP, 201);
  CHECK(!runahead::Begin());
  CHECK(!runahead::On());
  runahead::Stop();
  unsetenv("AURORA_RUNAHEAD_AFTER");
  unsetenv("AURORA_REDRAW");
  runahead::Start([](float) {}, [&](u32) { ++ran; }, [&](const runahead::RedrawRequest& r) { asked.push_back(r); },
                  [&] { return position; });
  g.Write32(net::STEP, 300);
  runahead::Begin();
  g.Write32(net::STEP, 301);
  CHECK(!runahead::Begin());
  CHECK(!runahead::On());
  runahead::Stop();
  unsetenv("AURORA_TEST_FORCE_PICTURES");
  unsetenv("AURORA_RUNAHEAD");
  unsetenv("AURORA_REDRAW");
  unsetenv("AURORA_RUNAHEAD_AFTER");
  runahead::Start(nullptr, nullptr, nullptr, nullptr);
  CHECK(!runahead::On());
  net::s_session.reset();
}

// A replay played with the scrubber (net::ScrubOn): with no step ahead its pictures between come as a race's, from the
// play position's picture before to the step it runs next. A move of the play position (a jump, a scrub, L or R held, a
// step back) has none; a pause (the step before run again) none, and the resume its pictures from the standing picture.
// The step ahead stays refused: it would run on the scrubber's play log at the tick.
void TestHighRefreshInAScrubbedReplay()
{
  BEGIN_TEST();
  TestHost host;
  Options options;
  options.replay_scrubber = true;
  Init(host, options);
  net::s_session = std::make_unique<net::Session>();
  net::s_session->playback = true;
  CHECK(net::ScrubOn(*net::s_session));
  Guest g(host, Data());
  ARace(g);
  setenv("AURORA_RUNAHEAD", "240", 1);
  setenv("AURORA_REDRAW", "1", 1);
  u64 position = 500;
  u32 ran = 0;
  std::vector<runahead::RedrawRequest> asked;
  runahead::Start([](float) {}, [&](u32) { ++ran; }, [&](const runahead::RedrawRequest& r) { asked.push_back(r); },
                  [&] { return position; });
  // a displayed frame: the tick reads the step word the frame before left; the play step `to` runs (the front edge's
  // steps between write the step word too, and the moments are exchanged back before the play step)
  const auto frame = [&](u32 tick, u32 to, float x) {
    g.Write32(net::STEP, tick);
    CHECK(!runahead::Begin());
    g.Write32(net::STEP, to + 40);  // (a front step)
    Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, x);
    g.Write32(net::STEP, to + 1);
    runahead::TimeTheDrawing(1);
    runahead::TimeTheDrawing(2);
  };
  frame(100, 100, 1.0f);  // (the first tick: none)
  frame(101, 101, 2.0f);  // playing: the next step
  CHECK(asked.size() == 1);
  if (asked.size() == 1)
    CHECK(std::fabs(asked[0].picture[0].machine[1][3] - 0.25f) < 1e-5f);  // a quarter of x 1 to 2
  frame(102, 102, 3.0f);
  CHECK(asked.size() == 2);
  frame(103, 106, 7.0f);  // R held: the play position four steps on, from the front's log: none
  CHECK(asked.size() == 2);
  frame(107, 107, 8.0f);  // and plays on from there (its tick is not the step after the one before's: none yet)
  CHECK(asked.size() == 2);
  frame(108, 108, 9.0f);
  CHECK(asked.size() == 3);
  frame(109, 49, 1.0f);   // a jump back: none
  frame(50, 50, 1.5f);    // (none yet)
  CHECK(asked.size() == 3);
  frame(51, 51, 2.5f);
  CHECK(asked.size() == 4);
  frame(52, 51, 2.5f);    // paused: the step before again, the picture stands
  frame(52, 51, 2.5f);
  CHECK(asked.size() == 4);
  frame(52, 52, 3.5f);    // played again: pictures from the standing picture
  CHECK(asked.size() == 5);
  if (asked.size() == 5)
    CHECK(std::fabs(asked[4].picture[0].machine[1][3] - 0.25f) < 1e-5f);
  frame(53, 51, 2.5f);    // a step back (the frame step `,`): none
  CHECK(asked.size() == 5);
  CHECK(ran == 0);
  CHECK(FloatAt(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12) == 2.5f);  // nothing of the game's written
  const std::string report = runahead::Report();
  CHECK(report.find("5 requests at the drawing") != std::string::npos);
  runahead::Stop();
  // the step ahead (AURORA_RUNAHEAD_AFTER=0): refused at the tick while the scrubber plays, before anything is looked for
  setenv("AURORA_RUNAHEAD_AFTER", "0", 1);
  net::s_session->watch = net::Watch::Drifting;
  runahead::Start([](float) {}, [&](u32) { ++ran; }, [&](const runahead::RedrawRequest& r) { asked.push_back(r); },
                  [&] { return position; });
  g.Write32(net::STEP, 200);
  CHECK(!runahead::Begin());
  g.Write32(net::STEP, 201);
  CHECK(!runahead::Begin());
  CHECK(runahead::On());  // (not off for a step wrapper the image lacks: no step ahead was tried)
  CHECK(runahead::Report().find("2 out of the race or not next") != std::string::npos);
  runahead::Stop();
  unsetenv("AURORA_RUNAHEAD_AFTER");
  unsetenv("AURORA_REDRAW");
  unsetenv("AURORA_RUNAHEAD");
  runahead::Start(nullptr, nullptr, nullptr, nullptr);
  net::s_session.reset();
  Init(host, Options{});
}

// Offline play (a plain start: no match, no replay, no session): high refresh's pictures between come in the game's own
// races by the game's words alone (MD_GAME, the race's phase, one screen, the chase camera; the race clock as the step),
// from the frame tick and DRAW_ASK the image makes there only with PLAIN_DRAW, which the core sets each field while the
// pictures between may be drawn or the rays are on (PlainField); with them, the game's screen option and true
// widescreen's word follow the launch file. Nothing of the game's simulation is written.
void TestHighRefreshInAPlainStart()
{
  BEGIN_TEST();
  TestHost host;
  Options options;
  CHECK(!ParseLaunchFile(R"({"about": "offline play", "widescreen": true, "trueWidescreen": true})", &options));
  CHECK(options.widescreen && options.true_widescreen);
  Init(host, options);
  CHECK(!Active());
  Guest g(host, Data());
  ARace(g);
  LinkMainRel(g);  // (main.rel at its pinned place: MODULE_POINTER is MAIN_REL again)
  g.Write32(layout::CONTROL + 120, 0);  // none of the image's race words
  g.Write16(game::GAME_MODE_AT, game::MODE_GAME);
  g.Write8(B + 0xF75, 1);
  // without high refresh: no PLAIN_DRAW; the screen option and true widescreen's word as the launch file says
  runahead::Start(nullptr, nullptr, nullptr, nullptr);
  g.Write32(MODULE + 0x229630, 0);  // the player's save said Normal
  PlainField();
  CHECK(g.Read32(layout::PLAIN_DRAW) == 0);
  CHECK(g.Read32(MODULE + 0x229630) == 1);
  float aspect;
  {
    const u32 v = g.Read32(layout::TRUE_ASPECT);
    std::memcpy(&aspect, &v, 4);
  }
  CHECK(aspect == 16.0f / 9.0f);
  runahead::Stop();
  // the rays on, high refresh off (the launcher's "Start F-Zero GX" with ray tracing): PLAIN_DRAW too, for the drawing's
  // ask, where the game's drop shadow is left out (game_shadow.h: bit 0x4 of each machine's CarShadow record); nothing
  // runs at the tick, and the ask asks nothing of run ahead
  {
    Options rays;
    CHECK(!ParseLaunchFile(R"({"about": "offline play", "renderer": "aurora", "auroraRayTracing": true,
                               "widescreen": true, "trueWidescreen": true})", &rays));
    CHECK(rays.aurora_ray_tracing);
    Init(host, rays);
    CHECK(!Active());
    constexpr u32 SHADOWS = 0x80830000;
    g.Write32(game::CAR_SHADOWS_AT, SHADOWS);
    runahead::Start(nullptr, nullptr, nullptr, nullptr);
    CHECK(!runahead::On());
    PlainField();
    CHECK(g.Read32(layout::PLAIN_DRAW) == 1);
    g.Write32(game::RACE_CLOCK_AT, 50);
    CHECK(!runahead::Begin());
    for (u32 r = 0; r < 2; ++r)
      g.Write32(SHADOWS + r * game::CAR_SHADOW_SIZE, 0x4 | 0x1);
    WindowWritten(layout::DRAW_ASK, 1);
    CHECK(g.Read32(SHADOWS) == 0x1 && g.Read32(SHADOWS + game::CAR_SHADOW_SIZE) == 0x1);
    WindowWritten(layout::DRAW_ASK, 2);
    runahead::Stop();
    g.Write32(game::CAR_SHADOWS_AT, 0);
    Init(host, options);
  }
  setenv("AURORA_RUNAHEAD", "240", 1);
  setenv("AURORA_REDRAW", "1", 1);
  u64 position = 700;
  std::vector<runahead::RedrawRequest> asked;
  runahead::Start([](float) {}, [](u32) {}, [&](const runahead::RedrawRequest& r) { asked.push_back(r); },
                  [&] { return position; });
  PlainField();
  CHECK(g.Read32(layout::PLAIN_DRAW) == 1);
  const auto tick = [&](u32 clock) {
    g.Write32(game::RACE_CLOCK_AT, clock);
    CHECK(!runahead::Begin());  // nothing runs at the tick
  };
  tick(40);
  g.Write32(game::RACE_CLOCK_AT, 41);
  runahead::TimeTheDrawing(1);
  CHECK(asked.empty());  // no tick before the first
  tick(41);
  Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, 3.0f);
  g.Write32(game::RACE_CLOCK_AT, 42);
  runahead::TimeTheDrawing(1);
  CHECK(asked.size() == 1);
  if (asked.size() == 1)
    CHECK(asked[0].position == 700 && asked[0].pictures == 3 && std::fabs(asked[0].picture[0].machine[1][3] - 0.5f) < 1e-5f);
  runahead::TimeTheDrawing(2);
  // Versus with two screens, a pause, the menus: none
  for (int k = 0; k < 3; ++k)
  {
    tick(42 + k);
    if (k == 0)
      g.Write8(B + 0xF75, 2);
    else if (k == 1)
      g.Write32(PAUSE_WORD, 1);
    else
      g.Write16(game::GAME_MODE_AT, 1);
    g.Write32(game::RACE_CLOCK_AT, 43 + k);
    runahead::TimeTheDrawing(1);
    CHECK(asked.size() == 1);
    g.Write8(B + 0xF75, 1);
    g.Write32(PAUSE_WORD, 0);
    g.Write16(game::GAME_MODE_AT, game::MODE_GAME);
  }
  CHECK(FloatAt(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12) == 3.0f);
  // A camera of the host's own (the native program's start menu: runahead.h SetHostCamera), drawn in place of the game's camera
  // record, which stands here: asked for the true picture (t 0) and each picture's moment with the machines' poses there. Its
  // views make the corrections: it rides 10 behind machine 1, so machine 1 holds still on the screen and the world moves.
  {
    std::vector<double> ts;
    runahead::HostView answer = runahead::HostView::VIEW;
    runahead::SetHostCamera([&](double t, const std::array<runahead::Pose, 30>& poses, runahead::Pose* view) {
      ts.push_back(t);
      *view = {1, 0, 0, -(poses[1][3] - 10), 0, 1, 0, 0, 0, 0, 1, 0};
      return t == 0 && answer == runahead::HostView::NONE ? runahead::HostView::VIEW : answer;
    });
    tick(45);
    Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, 7.0f);
    g.Write32(game::RACE_CLOCK_AT, 46);
    runahead::TimeTheDrawing(1);
    CHECK(asked.size() == 2);
    CHECK(ts.size() == 4 && ts[0] == 0 && ts[1] == 0.25 && ts[3] == 0.75);
    if (asked.size() == 2)
    {
      const runahead::RedrawRequest& r = asked[1];
      CHECK(r.view[3] == 7.0f);                                    // the true picture's view: the host's (10 behind x 3)
      CHECK(std::fabs(r.at[1][0] - 10.0f) < 1e-5f);                 // machine 1's place in that view
      CHECK(std::fabs(r.picture[0].camera[3] + 1.0f) < 1e-5f);      // a quarter on the camera has moved 1 with it
      CHECK(std::fabs(r.picture[0].machine[1][3]) < 1e-5f);         // and machine 1 holds still on the screen
    }
    runahead::TimeTheDrawing(2);
    // no view at a picture's moment (a cut of the host's): no request
    answer = runahead::HostView::NONE;
    tick(46);
    Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, 11.0f);
    g.Write32(game::RACE_CLOCK_AT, 47);
    runahead::TimeTheDrawing(1);
    CHECK(asked.size() == 2);
    // not the host's camera now: the game's record decides, as without the hook (machine 1 a quarter of its move, the camera none)
    answer = runahead::HostView::NOT_MINE;
    tick(47);
    Float(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12, 15.0f);
    g.Write32(game::RACE_CLOCK_AT, 48);
    runahead::TimeTheDrawing(1);
    CHECK(asked.size() == 3);
    if (asked.size() == 3)
      CHECK(asked[2].picture[0].camera[3] == 0.0f && std::fabs(asked[2].picture[0].machine[1][3] - 1.0f) < 1e-5f);
    CHECK(runahead::Report().find("the host's own camera drawn in 1 requests; 1 passes with none of its views") != std::string::npos);
    runahead::SetHostCamera(nullptr);
  }
  runahead::Stop();
  // the step ahead (AURORA_RUNAHEAD_AFTER=0) needs a race's undo log: no PLAIN_DRAW, nothing at the tick
  setenv("AURORA_RUNAHEAD_AFTER", "0", 1);
  runahead::Start([](float) {}, [](u32) {}, [&](const runahead::RedrawRequest& r) { asked.push_back(r); },
                  [&] { return position; });
  PlainField();
  CHECK(g.Read32(layout::PLAIN_DRAW) == 0);
  tick(60);
  tick(61);
  CHECK(!runahead::Inside());
  runahead::Stop();
  unsetenv("AURORA_RUNAHEAD_AFTER");
  unsetenv("AURORA_RUNAHEAD");
  unsetenv("AURORA_REDRAW");
  // Widescreen off in the launcher: Normal in memory every field, whatever the save says (a save the game wrote with
  // Wide Screen after the player changed an option in its own menu), and no true widescreen word
  Options off;
  CHECK(!ParseLaunchFile(R"({"about": "offline play", "widescreen": false})", &off));
  Init(host, off);
  runahead::Start(nullptr, nullptr, nullptr, nullptr);
  g.Write32(MODULE + 0x229630, 1);  // the save said Wide Screen
  g.Write32(layout::TRUE_ASPECT, 0x3FE38E39);  // (left from before)
  PlainField();
  CHECK(g.Read32(MODULE + 0x229630) == 0);
  CHECK(g.Read32(layout::TRUE_ASPECT) == 0);
  g.Write32(MODULE + 0x229630, 1);  // the game set it again (its menu): the next field puts it back
  PlainField();
  CHECK(g.Read32(MODULE + 0x229630) == 0);
  runahead::Stop();
  // the start that opens the game's own controller options keeps the save's option, either way, and no true
  // widescreen word
  Options setup;
  CHECK(!ParseLaunchFile(R"({"about": "the game's controller options", "controllerSetup": true})", &setup));
  Init(host, setup);
  runahead::Start(nullptr, nullptr, nullptr, nullptr);
  for (u32 saved : {0u, 1u})
  {
    g.Write32(MODULE + 0x229630, saved);
    PlainField();
    CHECK(g.Read32(MODULE + 0x229630) == saved);
    CHECK(g.Read32(layout::TRUE_ASPECT) == 0);
  }
  runahead::Stop();
}

// The rate for a setting on a screen (runahead::PicturesASecond): the largest multiple of 60 at or under both the
// setting's "Up to N" and the screen's rate, so that every refresh shows a picture of its own and none is cut. A rate a
// little under a multiple of 60 (59.94, 239.76; the system's whole 59, 239) is that multiple; a screen not known is the
// setting alone; under 120 Hz the game's own 60.
void TestThePicturesASecondForAScreen()
{
  BEGIN_TEST();
  struct Case
  {
    u32 asked;
    double hz;
    u32 rate;
  };
  const Case cases[] = {
      // Up to 240 on the screens there are
      {240, 240, 240},   {240, 239.76, 240}, {240, 239, 240}, {240, 200, 180},   {240, 180, 180}, {240, 165, 120},
      {240, 144, 120},   {240, 120, 120},    {240, 119.88, 120}, {240, 119, 120}, {240, 100, 60},  {240, 75, 60},
      {240, 60, 60},     {240, 59.94, 60},   {240, 59, 60},   {240, 360, 240},   {240, 300, 240},
      // Up to 120
      {120, 240, 120},   {120, 200, 120},    {120, 165, 120}, {120, 144, 120},   {120, 120, 120}, {120, 100, 60},
      {120, 60, 60},
      // a launch file's own number: up to 480 on 360 and 480; up to 144 is up to 120
      {480, 360, 360},   {480, 480, 480},    {144, 240, 120},
      // the screen not known: the setting alone
      {240, 0, 240},     {120, 0, 120},      {480, 0, 480},
      // the tolerance's edge: 2% under a multiple of 60 is it, more is not (235.3 is 240; 235 is 180)
      {240, 235.3, 240}, {240, 235, 180},    {240, 177, 180}, {240, 176, 120},
  };
  for (const Case& c : cases)
  {
    const u32 rate = runahead::PicturesASecond(c.asked, c.hz);
    CHECK(rate == c.rate);
    if (rate != c.rate)
      std::fprintf(stderr, "  up to %u on %g Hz: %u, not %u\n", c.asked, c.hz, rate, c.rate);
  }
}

// In the race the rate follows the screen the window is on: asked at each pass's tick (the safe point: the pass before
// was made whole with its count, this one whole with the new), a change logged once with the screen's name and rate; on
// a 60 Hz screen no request at all; a screen not known is the setting's rate.
void TestTheRateFollowsTheScreenInTheRace()
{
  BEGIN_TEST();
  TestHost host;
  Init(host, Options{});
  net::s_session = std::make_unique<net::Session>();
  Guest g(host, Data());
  ARace(g);
  setenv("AURORA_RUNAHEAD", "240", 1);
  setenv("AURORA_REDRAW", "1", 1);
  runahead::Screen screen{240, "\\\\.\\DISPLAY1"};
  std::vector<runahead::RedrawRequest> asked;
  runahead::Start([](float) {}, [](u32) {}, [&](const runahead::RedrawRequest& r) { asked.push_back(r); }, [] { return u64{500}; },
                  [&] { return screen; });
  CHECK(runahead::On());
  CHECK(host.notices.find("up to 240 pictures a second asked for, 3 between two steps at most; the rate follows the screen") != std::string::npos);
  const auto lines = [&](const char* text) {
    std::size_t n = 0;
    for (std::size_t at = host.notices.find(text); at != std::string::npos; at = host.notices.find(text, at + 1))
      ++n;
    return n;
  };
  // a frame: the tick, the true step, the drawing's start (where the request is made)
  const auto frame = [&](u32 step) {
    g.Write32(net::STEP, step);
    CHECK(!runahead::Begin());
    g.Write32(net::STEP, step + 1);
    runahead::TimeTheDrawing(1);
    runahead::TimeTheDrawing(2);
  };
  frame(100);  // (the first tick has none before it: not a race pass; no pictures, the screen not read)
  CHECK(asked.empty());
  CHECK(lines("fzgx: high refresh: ") == 0);
  frame(101);  // the first pass: the screen read at its tick, said once
  CHECK(asked.size() == 1 && asked.back().pictures == 3);
  CHECK(lines("fzgx: high refresh: 240 pictures/s on \\\\.\\DISPLAY1 at 240 Hz (up to 240 asked)") == 1);
  // the window moved to the 200 Hz screen after this pass's tick: this pass is made whole as planned, the next at 180
  g.Write32(net::STEP, 102);
  CHECK(!runahead::Begin());
  screen = {200, "\\\\.\\DISPLAY2"};
  g.Write32(net::STEP, 103);
  runahead::TimeTheDrawing(1);
  runahead::TimeTheDrawing(2);
  CHECK(asked.size() == 2 && asked.back().pictures == 3);
  CHECK(lines("fzgx: high refresh: ") == 1);
  frame(103);
  CHECK(asked.size() == 3 && asked.back().pictures == 2);
  if (asked.size() == 3 && asked.back().pictures == 2)
    CHECK(std::fabs(asked.back().picture[0].fraction - 1.0f / 3) < 1e-6f && std::fabs(asked.back().picture[1].fraction - 2.0f / 3) < 1e-6f);
  CHECK(lines("fzgx: high refresh: 180 pictures/s on \\\\.\\DISPLAY2 at 200 Hz (up to 240 asked)") == 1);
  // the same answer again: nothing said again
  frame(104);
  CHECK(asked.size() == 4 && asked.back().pictures == 2);
  CHECK(lines("fzgx: high refresh: ") == 2);
  // the screen's rate set to 144: 120, one picture between, halfway
  screen = {144, "\\\\.\\DISPLAY2"};
  frame(105);
  CHECK(asked.size() == 5 && asked.back().pictures == 1);
  if (asked.size() == 5 && asked.back().pictures == 1)
    CHECK(asked.back().picture[0].fraction == 0.5f);
  CHECK(lines("fzgx: high refresh: 120 pictures/s on \\\\.\\DISPLAY2 at 144 Hz (up to 240 asked)") == 1);
  // a 100 Hz screen: the game's own pictures, no request
  screen = {100, "\\\\.\\DISPLAY3"};
  frame(106);
  frame(107);
  CHECK(asked.size() == 5);
  CHECK(lines("fzgx: high refresh: 60 pictures/s on \\\\.\\DISPLAY3 at 100 Hz (up to 240 asked)") == 1);
  // the screen not known (no window): the setting alone
  screen = {};
  frame(108);
  CHECK(asked.size() == 6 && asked.back().pictures == 3);
  CHECK(lines("fzgx: high refresh: 240 pictures/s; the screen's rate is not known (up to 240 asked)") == 1);
  // back on the 240 Hz screen, which the system calls 239: still 240, said once more for the screen's name
  screen = {239, "\\\\.\\DISPLAY1"};
  frame(109);
  CHECK(asked.size() == 7 && asked.back().pictures == 3);
  CHECK(lines("fzgx: high refresh: 240 pictures/s on \\\\.\\DISPLAY1 at 239 Hz (up to 240 asked)") == 1);
  CHECK(lines("fzgx: high refresh: ") == 6);
  CHECK(FloatAt(g, MACHINES + 1 * game::MACHINE_SIZE + POSE + 12) == 1.0f);  // nothing of the game's written
  const std::string report = runahead::Report();
  CHECK(report.find("the rate followed the screen: 6 changes, 2 passes at 60 (the game's own pictures), last 240 pictures/s on \\\\.\\DISPLAY1 at 239 Hz") !=
        std::string::npos);
  CHECK(report.find("up to 240 pictures a second asked for, 240 drawn:") != std::string::npos);
  runahead::Stop();
  // without a screen to ask: the setting alone, nothing of the screen in the log
  host.notices.clear();
  runahead::Start([](float) {}, [](u32) {}, [&](const runahead::RedrawRequest& r) { asked.push_back(r); }, [] { return u64{500}; });
  CHECK(host.notices.find("up to 240 pictures a second asked for, 3 between two steps at most\n") != std::string::npos);
  frame(200);
  frame(201);
  CHECK(asked.size() == 8 && asked.back().pictures == 3);
  CHECK(lines("fzgx: high refresh: ") == 0);
  CHECK(runahead::Report().find("the rate followed the screen") == std::string::npos);
  runahead::Stop();
  unsetenv("AURORA_RUNAHEAD");
  unsetenv("AURORA_REDRAW");
  net::s_session.reset();
}
