// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// tv_state.cpp's own cases (no vectors): Piconet TV's state file as the overlay reads it (f-zero-tv/overlay README
// "state.json"): version 1, writtenAt in Unix ms, each phase's name, the fields left out when unknown, a name left out
// of a row (the names switch off), a text escaped, ISO times; the file written whole (no .tmp left) over an old one.
//   test_tv_state DIR
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "tv_state.h"

namespace
{
int failed = 0, passed = 0;

void Expect(bool ok, const char* what)
{
  if (ok)
    ++passed;
  else
    ++failed, std::printf("test_tv_state: FAILED: %s\n", what);
}
bool Has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
}  // namespace

int main(int argc, char** argv)
{
  namespace tv = fzgx::net::tv;
  const std::string dir = argc > 1 ? argv[1] : ".";
  {   // the least: a phase and the time
    tv::Seen s;
    s.phase = tv::Phase::Waiting;
    const std::string j = tv::Json(s, 1764620130250);
    Expect(Has(j, "\"version\": 1") && Has(j, "\"writtenAt\": 1764620130250") && Has(j, "\"phase\": \"waiting\""),
           "version, writtenAt and the phase");
    Expect(!Has(j, "lobby") && !Has(j, "race") && !Has(j, "next") && !Has(j, "results") && !Has(j, "playersOnline") &&
               !Has(j, "music"),
           "nothing unknown written");
  }
  {   // the TV's own music between races
    tv::Seen s;
    s.phase = tv::Phase::Waiting;
    s.music = tv::Seen::Music{"Captain Falcon", "pilot"};
    Expect(Has(tv::Json(s, 1), "\"music\": {\"title\": \"Captain Falcon\", \"kind\": \"pilot\"}"), "the music heard: its title and kind");
  }
  {
    const tv::Phase all[] = {tv::Phase::Starting, tv::Phase::Waiting, tv::Phase::Intermission, tv::Phase::Race, tv::Phase::Offline};
    const char* names[] = {"starting", "waiting", "intermission", "race", "offline"};
    bool ok = true;
    for (int i = 0; i < 5; ++i)
      ok = ok && std::string(tv::PhaseName(all[i])) == names[i];
    Expect(ok, "the overlay's five phase names");
  }
  {   // the vote, a race and its results
    tv::Seen s;
    s.phase = tv::Phase::Intermission;
    s.playersOnline = 12;
    s.lobby = tv::Seen::Lobby{9, 30, "Course vote"};
    tv::Seen::Next n;
    n.stage = "vote";
    n.endsAtMs = 1764620159000;
    tv::Card a{"Mute City: Twist Road", "Quick Play", 3, 2, 0.5, false}, b{"Big \"Blue\"", "Knockout", std::nullopt, 2, 0.5, true};
    n.cards = {a, b};
    s.next = n;
    tv::Seen::Results r;
    r.course = "Mute City: Twist Road", r.mode = "Quick Play", r.laps = 3;
    tv::Row first;
    first.place = 1, first.name = "RACER", first.machine = "Blue Falcon", first.timeMs = 105300;
    tv::Row out;
    out.place = 2, out.machine = "Wild Goose", out.ko = true;
    r.rows = {first, out};
    s.results = r;
    const std::string j = tv::Json(s, 1);
    Expect(Has(j, "\"playersOnline\": 12") && Has(j, "\"lobby\": {\"racers\": 9, \"capacity\": 30, \"stage\": \"Course vote\"}"),
           "players online and the lobby");
    Expect(Has(j, "\"endsAt\": \"2025-12-01T20:15:59.000Z\""), "next.endsAt as an ISO time");
    Expect(Has(j, "\"laps\": 3, \"votes\": 2, \"chance\": 0.5000}") && Has(j, "\"Big \\\"Blue\\\"\"") &&
               Has(j, "\"chance\": 0.5000, \"drawn\": true}"),
           "the cards: laps when known, escaped text, the drawn card");
    Expect(Has(j, "{\"place\": 1, \"name\": \"RACER\", \"machine\": \"Blue Falcon\", \"timeMs\": 105300}"), "a finished row");
    Expect(Has(j, "{\"place\": 2, \"machine\": \"Wild Goose\", \"ko\": true}"), "a row without a name, out");
    Expect(!Has(j, "\"heads\"") && !Has(j, "\"final\""), "no heads and no final when the results name none (final)");
    // a mode's columns and results that may still change: heads, final false, a row still racing with its cells
    r.heads = {"Lap", "Time"};
    r.final = false;
    tv::Row racing;
    racing.place = 3, racing.machine = "Golden Fox", racing.running = true, racing.cells = {"2", "1:05.300"};
    r.rows = {first, racing};
    s.results = r;
    const std::string k = tv::Json(s, 2);
    Expect(Has(k, "\"laps\": 3, \"heads\": [\"Lap\", \"Time\"], \"final\": false, \"rows\": ["), "heads and final false, in order");
    Expect(Has(k, "{\"place\": 3, \"machine\": \"Golden Fox\", \"running\": true, \"cells\": [\"2\", \"1:05.300\"]}"),
           "a row still racing, with the mode's cells");
    r.final = true;
    s.results = r;
    Expect(Has(tv::Json(s, 3), "\"final\": true"), "final true once the places hold");
  }
  {   // written whole, over an old file
    const std::string path = dir + "/state.json";
    { std::ofstream(path) << "old"; }
    std::string why;
    tv::Seen s;
    s.phase = tv::Phase::Race;
    Expect(tv::Write(path, tv::Json(s, 7), &why), "the file written");
    std::stringstream got;
    got << std::ifstream(path).rdbuf();
    Expect(got.str() == tv::Json(s, 7), "its text whole");
    Expect(!std::ifstream(path + ".tmp").good(), "no .tmp left");
    Expect(!tv::Write(dir + "/no-such-folder/state.json", "x", &why) && !why.empty(), "a folder that is not there: false and why");
  }
  std::printf("test_tv_state: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
