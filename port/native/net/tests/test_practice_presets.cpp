// test_practice_presets DIR: Practice's preset bodies (app/app_modes.cpp app_modes_preset, _default, _apply) over the
// program's own list of modes (the race with no mode, Quick Play's set from the protocol, two files
// of the player's in DIR/Modes): every mode's body laid back gives the same body; Default is the race with no mode on
// its defaults; values by name (a name gone dropped, a value brought into range), the CPU racers, the course; a mode
// that is not here changes nothing, but the track shuffle's (removed in 0.7.2) is the race with no mode. No game. Exit 1 on
// a failure.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "app_balance.h"
#include "app_modes.h"

namespace fs = std::filesystem;

// (app_modes.cpp's one call outside: a stat pack by name; the test has none)
extern "C" int app_balance_find(const char*) { return -1; }
extern "C" int app_balance_get(int, app_balance_view*) { return 0; }

namespace
{
int s_failed = 0, s_checks = 0;
void Check(bool ok, const std::string& what)
{
  ++s_checks;
  if (!ok)
    ++s_failed;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}
std::string Body(int i, uint32_t course)
{
  char out[8192];
  return app_modes_preset(i, course, out, sizeof out) > 0 ? out : "";
}
std::string Default(uint32_t course)
{
  char out[8192];
  return app_modes_preset_default(course, out, sizeof out) > 0 ? out : "";
}
int Find(const char* name, int group)
{
  app_mode_view v;
  for (int i = 0; app_modes_get(i, &v); ++i)
    if (std::strcmp(v.name, name) == 0 && v.group == group)
      return i;
  return -1;
}
// the row of that label
int Row(int i, const char* label)
{
  app_mode_param_view p;
  for (int k = 0; app_modes_param(i, k, &p); ++k)
    if (std::strcmp(p.label, label) == 0)
      return k;
  return -1;
}
std::string Value(int i, const char* label)
{
  app_mode_param_view p;
  return app_modes_param(i, Row(i, label), &p) ? p.value : "(none)";
}
}  // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::fprintf(stderr, "test_practice_presets DIR\n");
    return 2;
  }
  const fs::path modes = fs::path(argv[1]) / "Modes";
  fs::create_directories(modes);
  std::ofstream(modes / "tick-tally.fzmode", std::ios::binary)
      << "mode \"Tick Tally\" { api 0.6.5; badge \"TALLY\"; about \"Lives and laps.\"; }\n"
         "param lap_count \"Laps\" number 1..9 default 2;\nparam lives \"Lives\" number 1..9 default 3;\n"
         "param cpu_racers \"CPU racers\" choice [\"Off\", \"Vote\", \"Always\"] default \"Always\";\n"
         "laps lap_count;\nlives lives;\ncpus cpu_racers;\n";
  std::ofstream(modes / "three-tracks.fzmode", std::ios::binary)
      << "mode \"Three tracks\" { api 0.6.5; about \"Three courses.\"; }\n"
         "courses [\"Mute City: Twist Road\", \"Big Blue: Drift Highway\", \"Sand Ocean: Surface Slide\"];\n";
  std::ofstream(modes / "broken.fzmode", std::ios::binary) << "mode \"Broken\" { api 0.6.5; }\nlaps 100;\n";
  app_modes_open(modes.string().c_str());
  app_modes_scan();
  for (int i = 0; i < 5000 && !app_modes_frame(); ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  Check(app_modes_count() > 4, "the list: " + std::to_string(app_modes_count()) + " modes");

  // every mode's body laid back gives the same body, the mode's place and the course
  int laid = 0, bodies = 0;
  for (int i = 0; i < app_modes_count(); ++i)
  {
    uint32_t on[8], c = 36;   // (a course the mode races)
    if (app_modes_courses(i, on, 8) > 0)
      c = on[0];
    const std::string b = Body(i, c);
    app_mode_view v;
    app_modes_get(i, &v);
    if (v.bad)
    {
      Check(b.empty(), std::string("a file that does not compile has no body: ") + v.file);
      continue;
    }
    ++bodies;
    int mode = -1;
    uint32_t course = 0;
    const bool ok = app_modes_preset_apply(b.c_str(), &mode, &course) == 1 && mode == i && Body(i, course) == b;
    laid += ok;
    if (!ok)
      Check(false, "mode " + std::to_string(i) + " laid back: " + b + " -> " + Body(i, course));
  }
  Check(laid == bodies, std::to_string(laid) + " of " + std::to_string(bodies) + " bodies laid back the same");

  // the bodies' forms
  const std::string race = Body(0, 36);
  Check(race == "{\"mode\":\"Race\",\"values\":{\"laps\":3,\"cpu-level\":3},\"cpus\":29,\"course\":36}", "the race with no mode: " + race);
  Check(Default(36) == race, "Default is the race with no mode on its defaults");
  for (int i = 0;; ++i)   // (the track shuffle, removed in 0.7.2: in the list no more)
  {
    app_mode_view v;
    if (!app_modes_get(i, &v))
      break;
    Check(std::strstr(v.name, "Track shuffle") == nullptr, std::string("no track shuffle in the list: ") + v.name);
  }
  const int tick = Find("Tick Tally", APP_MODE_YOURS), three = Find("Three tracks", APP_MODE_YOURS);
  app_mode_view tv;
  app_modes_get(tick, &tv);
  const std::string tb = Body(tick, 5);
  Check(tb == std::string("{\"mode\":\"Tick Tally\",\"modeFile\":\"tick-tally.fzmode\",\"modeHash\":\"") + tv.hash +
                 "\",\"values\":{\"lap_count\":2,\"lives\":3,\"cpu_racers\":2},\"cpus\":29,\"course\":5}",
        "one of YOURS: " + tb);
  const int qp = Find("Quick Play", APP_MODE_BUILT_IN);
  Check(qp > 0 && Body(qp, 36).find("\"modeFile\"") == std::string::npos && Body(qp, 36).find("\"modeHash\"") != std::string::npos,
        "a built-in: no modeFile, its hash: " + Body(qp, 36).substr(0, 120));

  // a changed race and Default laid on it
  app_modes_param_step(0, Row(0, "Laps"), 0, +2);
  app_modes_param_step(0, Row(0, "CPU racers"), 0, -1);
  const std::string changed = Body(0, 36);
  Check(changed == "{\"mode\":\"Race\",\"values\":{\"laps\":5,\"cpu-level\":3},\"cpus\":28,\"course\":36}", "Laps 5, 28 CPUs: " + changed);
  int mode = -1;
  uint32_t course = 36;
  Check(app_modes_preset_apply(Default(12).c_str(), &mode, &course) == 1 && mode == 0 && course == 12 && Body(0, 12) == Default(12),
        "Default laid on it: back to its defaults, on its course");
  Check(app_modes_preset_apply(changed.c_str(), &mode, &course) == 1 && Body(0, 36) == changed, "the changed body laid again");

  // values by name: a name gone dropped, the others from their defaults, out of range brought into range
  Check(app_modes_preset_apply("{\"mode\":\"Race\",\"values\":{\"laps\":500,\"gone\":4},\"course\":36}", &mode, &course) == 1 &&
            Value(0, "Laps") == "99" && Value(0, "CPU level") == "Master" && Value(0, "CPU racers") == "29",
        "laps 500 as 99, a name gone dropped, the CPU level and racers on their defaults: " + Body(0, 36));
  Check(app_modes_preset_apply("{\"mode\":\"Tick Tally\",\"modeFile\":\"tick-tally.fzmode\",\"values\":{\"lives\":-3,\"lap_count\":7},\"cpus\":4}", &mode, &course) == 1 &&
            mode == tick && Value(tick, "Lives") == "1" && Value(tick, "Laps") == "7" && Value(tick, "CPU racers") == "4",
        "one of YOURS by its file: lives -3 as 1, laps 7, 4 CPUs: " + Body(tick, 36));
  Check(app_modes_preset_apply("{\"mode\":\"Tick Tally\",\"modeFile\":\"TICK-TALLY.FZMODE\"}", &mode, &course) == 1 && mode == tick,
        "its file by another case");
  Check(app_modes_preset_apply("{\"mode\":\"Tick Tally\",\"values\":{\"cpu_racers\":0}}", &mode, &course) == 1 && mode == tick &&
            Value(tick, "CPU racers") == "Off",
        "by name alone (no modeFile); the mode's Off is its CPU choice's value");

  // the course: the body's when the mode races it, else left alone
  uint32_t races[8];
  const int nr = app_modes_courses(three, races, 8);
  Check(nr == 3, "Three tracks races 3 courses");
  const std::string on = "{\"mode\":\"Three tracks\",\"modeFile\":\"three-tracks.fzmode\",\"course\":" + std::to_string(races[1]) + "}";
  course = 999;
  Check(app_modes_preset_apply(on.c_str(), &mode, &course) == 1 && mode == three && course == races[1], "a course the mode races: taken");
  Check(app_modes_preset_apply("{\"mode\":\"Three tracks\",\"modeFile\":\"three-tracks.fzmode\",\"course\":36}", &mode, &course) == 1 &&
            course == races[1],
        "a course it does not race: left alone");

  // a mode that is not here: nothing changed
  const std::string before = Body(tick, 36);
  mode = -5, course = 9;
  Check(app_modes_preset_apply("{\"mode\":\"Tick Tally\",\"modeFile\":\"gone.fzmode\",\"values\":{\"lives\":9}}", &mode, &course) == 0 &&
            mode == -5 && course == 9 && Body(tick, 36) == before,
        "a file that is not here: 0, nothing changed");
  Check(app_modes_preset_apply("{\"mode\":\"No such mode\"}", &mode, &course) == 0, "a name that is not here: 0");
  // a 0.7.0 / 0.7.1 preset of the track shuffle (removed in 0.7.2): the race with no mode, its laps kept, its course taken
  mode = -5, course = 9;
  Check(app_modes_preset_apply("{\"mode\":\"Track shuffle (experimental)\",\"values\":{\"laps\":7},\"course\":36}", &mode, &course) == 1 &&
            mode == 0 && course == 36 && Value(0, "Laps") == "7" && Value(0, "CPU racers") == "29",
        "the track shuffle's preset: the race with no mode, Laps 7, its CPUs on their default: " + Body(0, 36));
  Check(app_modes_preset_apply("{\"mode\":\"Broken\",\"modeFile\":\"broken.fzmode\"}", &mode, &course) == 0, "a file that does not compile: 0");
  Check(app_modes_preset_apply("not json", &mode, &course) == 0 && app_modes_preset_apply("[1]", &mode, &course) == 0, "not a body: 0");
  char small[16];
  Check(app_modes_preset(0, 36, small, sizeof small) == 0, "too small a buffer: 0");

  std::printf("test_practice_presets: %d checks, %d failed\n", s_checks, s_failed);
  return s_failed ? 1 : 0;
}
