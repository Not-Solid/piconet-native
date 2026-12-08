// Tests of the Aurora switches a start's launch file brings (fzgx/aurora_switches.h; the adapter's aurora.cpp sets
// them): each player's key into its switches, a set brought with a key leaving the start's own switches alone, and the
// log line.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "harness.h"
#include "fzgx/aurora_switches.h"

#include <map>

namespace
{
using Env = std::map<std::string, std::string>;

std::vector<aurora::Setting> SwitchesOf(const std::string& launch, const Env& env = {})
{
  Options o;
  const auto problem = ParseLaunchFile(launch, &o);
  if (problem)
    std::printf("refused: %s\n", problem->c_str());
  return aurora::Switches(o, [&env](const char* name) -> const char* {
    const auto at = env.find(name);
    return at == env.end() ? nullptr : at->second.c_str();
  });
}

// the value set for `name`, or "" when it is not set
std::string Of(const std::vector<aurora::Setting>& set, const std::string& name)
{
  for (const aurora::Setting& s : set)
    if (s.name == name)
      return s.value;
  return "";
}

bool EachOnce(const std::vector<aurora::Setting>& set)
{
  std::map<std::string, int> seen;
  for (const aurora::Setting& s : set)
    if (++seen[s.name] > 1)
      return false;
  return true;
}

constexpr const char* AURORA = R"({"about": "x", "renderer": "aurora")";
}  // namespace

void TestTheAuroraSwitches()
{
  // nothing asked: nothing set
  CHECK(SwitchesOf(std::string(AURORA) + "}").empty());
  CHECK(aurora::Line(Options{}, {}) == "fzgx: aurora: ray tracing off, switches set: none");

  // the player's own choices, as asked
  const auto picture = SwitchesOf(std::string(AURORA) +
                                  R"(, "auroraEdges": 4, "auroraTextures": 16, "auroraColourblind": "protanopia"})");
  CHECK(Of(picture, "AURORA_MSAA") == "4" && Of(picture, "AURORA_ANISO") == "16" && Of(picture, "AURORA_ANISO_GX") == "0" &&
        Of(picture, "AURORA_ANISO_ALL") == "1" && Of(picture, "AURORA_COLOURBLIND") == "protanopia" && picture.size() == 5);
  CHECK(SwitchesOf(std::string(AURORA) + R"(, "auroraColourblind": "off"})").empty());

  // high refresh: the rate, and its tested set unless the start set a switch itself
  const auto high = SwitchesOf(std::string(AURORA) + R"(, "auroraHighRefresh": 240})");
  CHECK(Of(high, "AURORA_RUNAHEAD") == "240" && high.size() == 1 + aurora::HighRefreshSet().size());
  for (const aurora::Switch& s : aurora::HighRefreshSet())
    CHECK(Of(high, s.name) == s.value);
  const auto highOwn = SwitchesOf(std::string(AURORA) + R"(, "auroraHighRefresh": 120})", {{"AURORA_PACE", "0"}, {"AURORA_RUNAHEAD", "60"}});
  CHECK(Of(highOwn, "AURORA_PACE").empty() && Of(highOwn, "AURORA_RUNAHEAD") == "120");
  CHECK(Of(high, "AURORA_RT").empty());
  // vertical sync: Aurora's Fifo presents (alone, and once with high refresh's own)
  const auto sync = SwitchesOf(std::string(AURORA) + R"(, "verticalSync": true})");
  CHECK(sync.size() == 1 && Of(sync, "AURORA_PRESENT_FIFO") == "1");
  const auto syncHigh = SwitchesOf(std::string(AURORA) + R"(, "verticalSync": true, "auroraHighRefresh": 240})");
  CHECK(EachOnce(syncHigh) && Of(syncHigh, "AURORA_PRESENT_FIFO") == "1" && syncHigh.size() == 1 + aurora::HighRefreshSet().size());
  CHECK(Of(SwitchesOf(std::string(AURORA) + R"(, "verticalSync": true})", {{"AURORA_PRESENT_FIFO", "0"}}), "AURORA_PRESENT_FIFO").empty());

  // ray tracing: the whole tested set; off by default and as false
  Options rt;
  CHECK(!ParseLaunchFile(std::string(AURORA) + R"(, "auroraRayTracing": true})", &rt) && rt.aurora_ray_tracing);
  CHECK(!ParseLaunchFile(std::string(AURORA) + R"(, "auroraRayTracing": false})", &rt) && !rt.aurora_ray_tracing);
  CHECK(!ParseLaunchFile(std::string(AURORA) + "}", &rt) && !rt.aurora_ray_tracing);
  CHECK(ParseLaunchFile(std::string(AURORA) + R"(, "auroraRayTracing": 1})", &rt).has_value());
  const auto rays = SwitchesOf(std::string(AURORA) + R"(, "auroraRayTracing": true})");
  CHECK(rays.size() == aurora::RayTracingSet().size() && EachOnce(rays));
  for (const aurora::Switch& s : aurora::RayTracingSet())
    CHECK(Of(rays, s.name) == s.value);
  CHECK(Of(rays, "AURORA_RT") == "1" && Of(rays, "AURORA_RT_CAPTURE_ASYNC").empty());
  // the owner's choices of build c and the cards rule, held here so a change of the set is a change of this test too
  CHECK(Of(rays, "AURORA_RT_LOOK") == "2" && Of(rays, "AURORA_RT_GAME_LIGHT") == "0" && Of(rays, "AURORA_RT_CARDS") == "1");
  CHECK(Of(rays, "SDL_JOYSTICK_HIDAPI_GAMECUBE").empty());
  CHECK(aurora::Line(rt, {}) == "fzgx: aurora: ray tracing off, switches set: none");
  CHECK(!ParseLaunchFile(std::string(AURORA) + R"(, "auroraRayTracing": true})", &rt));
  CHECK(aurora::Line(rt, {{"AURORA_RT", "1"}, {"AURORA_RT_HALF", "1"}}) ==
        "fzgx: aurora: ray tracing on, switches set: AURORA_RT=1 AURORA_RT_HALF=1");

  // a test's own switches stay: rays off by hand, one value of its own, one switch the set has not
  const auto off = SwitchesOf(std::string(AURORA) + R"(, "auroraRayTracing": true})",
                              {{"AURORA_RT", "0"}, {"AURORA_RT_LOOK", "1"}, {"AURORA_RT_GPU_SPLIT", "1"}});
  CHECK(Of(off, "AURORA_RT").empty() && Of(off, "AURORA_RT_LOOK").empty() && Of(off, "AURORA_RT_GPU_SPLIT").empty());
  CHECK(off.size() == aurora::RayTracingSet().size() - 2);
  // rays on by hand without the key: nothing brought
  CHECK(SwitchesOf(std::string(AURORA) + "}", {{"AURORA_RT", "1"}}).empty());

  // with Sharper textures the player's own AURORA_ANISO_GX=0 stands, once; all three keys at once, each switch once
  const auto all = SwitchesOf(std::string(AURORA) +
                              R"(, "auroraTextures": 8, "auroraHighRefresh": 240, "auroraRayTracing": true})");
  CHECK(EachOnce(all) && Of(all, "AURORA_ANISO_GX") == "0" && Of(all, "AURORA_ANISO") == "8" &&
        Of(all, "AURORA_REDRAW") == "1" && Of(all, "AURORA_RT") == "1");
}
