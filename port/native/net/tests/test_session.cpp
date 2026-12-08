// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The C++ lobby session (lobby_session.cpp) replayed through what Launcher.Core's QuickPlaySession did with the same
// scripted sessions (vectors/sessions.tsv, written by record/: Record sessions from sessions.script): after each step
// of a scenario, the messages sent, the session's events, its status and its state line must be the C#'s, line for
// line. The host's part (the stand-in link's, record/Program.cs) is played here as the native program's host would:
// a relay measurement answered when the script says, a too-long message's close handed back, the machine a choice
// keeps written to the racer.
//   test_session TRANSCRIPT
#include <algorithm>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "lobby_session.h"

namespace lobby = fzgx::net::lobby;
using fzgx::net::Effect;
using fzgx::net::LobbySession;
using fzgx::net::Racer;

namespace
{
std::vector<std::string> Split(const std::string& line, char by = '\t')
{
  std::vector<std::string> f;
  std::size_t at = 0;
  while (true)
  {
    const std::size_t cut = line.find(by, at);
    f.push_back(line.substr(at, cut == std::string::npos ? std::string::npos : cut - at));
    if (cut == std::string::npos)
      return f;
    at = cut + 1;
  }
}

std::string Unescaped(const std::string& s)
{
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i)
  {
    if (s[i] == '\\' && i + 1 < s.size())
    {
      const char c = s[i + 1];
      if (c == 't' || c == 'n' || c == 'r' || c == '\\')
      {
        out += c == 't' ? '\t' : c == 'n' ? '\n' : c == 'r' ? '\r' : '\\';
        ++i;
        continue;
      }
    }
    out += s[i];
  }
  return out;
}

std::string Escaped(const std::string& s)
{
  std::string out;
  for (char c : s)
    out += c == '\\' ? "\\\\" : c == '\t' ? "\\t" : c == '\n' ? "\\n" : c == '\r' ? "\\r" : std::string(1, c);
  return out;
}

std::optional<int> OptInt(const std::string& s) { return s == "-" ? std::nullopt : std::optional<int>(std::stoi(s)); }
bool Bool(const std::string& s) { return s == "1" || s == "true"; }
std::string B(bool b) { return b ? "1" : "0"; }
template <class T> std::string O(const std::optional<T>& v);
template <> std::string O(const std::optional<std::string>& v) { return v ? Escaped(*v) : "-"; }
template <> std::string O(const std::optional<int>& v) { return v ? std::to_string(*v) : "-"; }

lobby::Rgb Color(const std::string& s)
{
  const auto p = Split(s, ',');
  lobby::Rgb c;
  c.r = static_cast<std::uint8_t>(std::stoi(p[0]));
  c.g = static_cast<std::uint8_t>(std::stoi(p[1]));
  c.b = static_cast<std::uint8_t>(std::stoi(p[2]));
  return c;
}

template <class T> std::string Joined(const std::vector<T>& v)
{
  std::string out;
  for (std::size_t i = 0; i < v.size(); ++i)
    out += (i ? "," : "") + std::to_string(v[i]);
  return out;
}

// the C#'s state line (record/Program.cs, State)
std::string State(const LobbySession& q)
{
  std::vector<std::string> parts;
  parts.push_back("id=" + O(q.PlayerId()));
  parts.push_back("tag=" + O(q.Tag()));
  parts.push_back("server=" + O(q.ServerName()));
  parts.push_back("rules=" + (q.Rules() ? std::to_string(q.Rules()->laps) + "/" + Joined(q.Rules()->allowedMachines) : "-"));
  parts.push_back("machine=" + O(q.Machine()));
  parts.push_back("sent=" + (q.Sent() ? std::to_string(q.Sent()->machine) + (q.Sent()->custom ? "c" : "") : "-"));
  parts.push_back("lobby=" + (q.Lobby() ? Escaped(q.Lobby()->lobbyId + "/" + q.Lobby()->stage) : "-"));
  parts.push_back("starts=" + B(q.StartsAtMs().has_value()));
  parts.push_back("live=" + (q.Live() ? Escaped(q.Live()->matchId) : "-"));
  parts.push_back("vote=" + (q.CourseVote() ? Escaped(q.CourseVote()->vote.matchId + "/" + O(q.CourseVote()->mine) + "/" +
                                                      (q.CourseVote()->standing ? Joined(q.CourseVote()->standing->votes) : "-"))
                                            : "-"));
  parts.push_back("chosen=" + (q.CourseChosen() ? std::to_string(q.CourseChosen()->course) : "-"));
  parts.push_back("choice=" + (q.Choice() ? Escaped(q.Choice()->choose.matchId + "/" + std::to_string(q.Choice()->start.machine) + "/" +
                                                    (q.Choice()->mine ? std::to_string(q.Choice()->mine->machine) : "-"))
                                          : "-"));
  parts.push_back("open=" + B(q.ChoiceOpen()));
  parts.push_back("race=" + (q.CurrentRace() ? Escaped(q.CurrentRace()->start.matchId + (q.CurrentRace()->spectate ? "/watch" : "") +
                                                       (q.CurrentRace()->rejoin ? "/rejoin" : ""))
                                             : "-"));
  parts.push_back("rejoinable=" + (q.RejoinableRace() ? Escaped(q.RejoinableRace()->start.matchId) : "-"));
  parts.push_back("leftForGood=" + (q.LeftForGood() ? Escaped(q.LeftForGood()->start.matchId) : "-"));
  std::string chat;
  for (std::size_t i = 0; i < q.ChatLines().size(); ++i)
  {
    const auto& m = q.ChatLines()[i];
    chat += (i ? "|" : "") + m.channel + ":" + m.fromId + ":" + m.text;
  }
  parts.push_back("chat=" + Escaped(chat));
  std::string pings;
  for (const auto& [id, ms] : q.Pings())   // (std::map: by id, as the C# orders them, ordinal)
    pings += (pings.empty() ? "" : ",") + id + ":" + std::to_string(ms);
  parts.push_back("pings=" + Escaped(pings));
  parts.push_back("watching=" + B(q.Watching()));
  parts.push_back("refused=" + std::to_string(q.StartsRefused()));
  parts.push_back("error=" + (q.LastError() ? Escaped(q.LastError()->code) : "-"));
  std::string out;
  for (std::size_t i = 0; i < parts.size(); ++i)
    out += (i ? " " : "") + parts[i];
  return out;
}

// what a custom visit adds to the state line (record/Program.cs, CustomState)
std::string CustomState(const LobbySession& q)
{
  std::vector<std::string> parts;
  parts.push_back("browsing=" + B(q.Browsing()));
  std::string lobbies;
  for (std::size_t i = 0; i < q.Lobbies().size(); ++i)
  {
    const auto& l = q.Lobbies()[i];
    lobbies += (i ? "," : "") + l.id + "/" + l.name + "/" + std::to_string(l.players) + "/" + B(l.locked) + "/" + l.stage;
  }
  parts.push_back("lobbies=" + Escaped(lobbies));
  parts.push_back("qp=" + (q.QuickPlayRules() ? O(q.QuickPlayRules()->statPack) : "-"));
  std::string modes;
  for (std::size_t i = 0; i < q.OfficialModes().size(); ++i)
    modes += (i ? "," : "") + q.OfficialModes()[i].name;
  parts.push_back("modes=" + Escaped(modes));
  parts.push_back("left=" + O(q.LeftReason()));
  parts.push_back("refusal=" + (q.LobbyRefusal() ? Escaped(q.LobbyRefusal()->code) : "-"));
  parts.push_back("cname=" + Escaped(q.CustomName()));
  parts.push_back("locked=" + B(q.CustomLocked()));
  parts.push_back("incustom=" + B(q.InCustomLobby()));
  parts.push_back("host=" + B(q.IsHost()));
  parts.push_back("hostpack=" + (q.HostPack() ? Escaped(q.HostPack()->name) : "-"));
  const auto range = q.MachineSetting();
  parts.push_back("range=" + (range ? std::to_string(range->low) + "-" + std::to_string(range->high) : "-"));
  std::string out;
  for (std::size_t i = 0; i < parts.size(); ++i)
    out += (i ? " " : "") + parts[i];
  return out;
}

lobby::LobbyRules RulesOf(const std::string& json)
{
  auto m = lobby::DecodeClient("{\"type\":\"setLobbyRules\",\"rules\":" + json + "}");
  if (!m || !std::holds_alternative<lobby::SetLobbyRules>(*m))
    throw std::runtime_error("not rules: " + json);
  return std::get<lobby::SetLobbyRules>(*m).rules;
}

std::optional<std::string> Opt(const std::string& s) { return s == "-" ? std::nullopt : std::optional<std::string>(s); }

struct Scenario
{
  std::string name;
  fzgx::net::SessionConfig config;
  Racer racer;
  std::unique_ptr<LobbySession> session;
  std::int64_t now = 1'000'000;
  bool custom = false;   // a custom visit (QuickPlaySession.Custom): the native's idle link, as the custom lobbies say it
  std::vector<std::string> log;

  // what the session asked of its host, as the C#'s log lines
  void Drain()
  {
    for (auto& e : session->TakeEffects())
      switch (e.kind)
      {
      case Effect::Kind::Send: log.push_back("send\t" + e.text); break;
      case Effect::Kind::Close: session->Closed(e.text); Drain(); break;
      case Effect::Kind::MeasureRelays:
      {
        std::string relays;
        for (std::size_t i = 0; i < e.relays.size(); ++i)
          relays += (i ? "," : "") + e.relays[i].id + "@" + e.relays[i].host + ":" + std::to_string(e.relays[i].port);
        log.push_back("measure\t" + e.matchId + "\t" + std::to_string(e.timeoutMs) + "\t" + relays);
        break;
      }
      case Effect::Kind::StartRace:
        log.push_back("start\t" + e.matchId + "\t" + e.relayHost + "\t" + B(e.spectate) + "\t" + B(e.rejoin) + "\t" + e.text);
        break;
      case Effect::Kind::SentHome: log.push_back("home\t" + Escaped(e.text)); break;
      case Effect::Kind::Dropped: log.push_back("dropped\t" + Escaped(e.text)); break;
      case Effect::Kind::Desynced: log.push_back("desynced\t" + Escaped(e.text)); break;
      case Effect::Kind::Requeued: break;   // (the native host's own: the C# says it only as the status)
      case Effect::Kind::MachineChosen:
        log.push_back("chosen\t" + std::to_string(e.machine));
        racer = racer.WithMachine(e.machine);   // (the launcher keeps it as the racer's machine)
        break;
      case Effect::Kind::Refused: log.push_back("refused\t" + Escaped(e.text)); break;
      case Effect::Kind::NewerBuildHinted: log.push_back("newer"); break;
      case Effect::Kind::Notice: log.push_back("notice\t" + e.level + "\t" + Escaped(e.id) + "\t" + Escaped(e.text)); break;
      case Effect::Kind::NoticesReplayed: log.push_back("replayed\t" + std::to_string(e.machine)); break;
      case Effect::Kind::PackRefused: log.push_back("packrefused\t" + Escaped(e.text)); break;
      }
  }

  LobbySession& Q()
  {
    if (!session)
      throw std::runtime_error("not connected");
    return *session;
  }

  void Racer_(Racer r)
  {
    racer = std::move(r);
    if (session)
      session->SetRacer(racer);
  }

  void Step(const std::vector<std::string>& f)
  {
    now += 100;
    const std::string& k = f[0];
    if (k == "link")
    {
      config.line = f[1] == "-" ? std::nullopt : std::optional<std::string>(f[1]);
      config.modesApi = std::stoi(f[2]);
      config.server = f[3];
      const auto host = f[3].substr(f[3].find("://") + 3);
      config.serverHost = host.substr(0, host.find_first_of(":/"));
    }
    else if (k == "racer")
    {
      Racer r;
      r.name = Unescaped(f[1]);
      r.machine = std::stoi(f[2]);
      r.color = Color(f[3]);
      r.setting = std::stoi(f[4]);
      r.stockColor = OptInt(f[5]);
      Racer_(r);
    }
    else if (k == "look")
    {
      fzgx::net::MachineLook look{std::stoi(f[1]), OptInt(f[2]), f[3] == "-" ? std::nullopt : std::optional<lobby::Rgb>(Color(f[3])),
                                  std::stoi(f[4])};
      Racer r = racer;
      r.looks.erase(std::remove_if(r.looks.begin(), r.looks.end(), [&](const auto& l) { return l.machine == look.machine; }), r.looks.end());
      r.looks.push_back(look);
      Racer_(r);
    }
    else if (k == "custom")
    {
      const auto p = Split(f[1], ',');
      lobby::CustomMachine c;
      c.body = std::stoi(p[0]), c.cockpit = std::stoi(p[1]), c.booster = std::stoi(p[2]), c.pilot = std::stoi(p[3]);
      if (f[2] != "-")
      {
        c.colors.emplace();
        for (const auto& x : Split(f[2], ','))
          c.colors->push_back(static_cast<std::uint32_t>(std::stoul(x, nullptr, 16)));
      }
      Racer r = racer;
      r.custom = c;
      Racer_(r);
    }
    else if (k == "nocustom")
    {
      Racer r = racer;
      r.custom.reset();
      Racer_(r);
    }
    else if (k == "visit")
    {
      custom = f[1] == "custom";
      config.idle = custom;
      config.idleText = custom ? "Custom lobbies" : "Online";
    }
    else if (k == "config")
    {
      config.build = f[1] == "-" ? std::nullopt : std::optional<std::string>(f[1]);
      config.debug = Bool(f[2]);
      config.key = f[3] == "-" ? std::nullopt : std::optional<std::string>(f[3]);
    }
    else if (k == "connect")
    {
      config.racer = racer;
      session = std::make_unique<LobbySession>(config);
      session->Connect();
    }
    else if (k == "recv")
      Q().Received(Unescaped(f[1]), now);
    else if (k == "measured")
    {
      std::vector<lobby::RelayRtt> results;
      if (f.size() > 2 && !f[2].empty())
        for (const auto& x : Split(f[2], ','))
        {
          const auto kv = Split(x, ':');
          lobby::RelayRtt r;
          r.relayId = kv[0];
          if (kv[1] != "-")
            r.rttMs = std::stod(kv[1]);
          results.push_back(r);
        }
      Q().Measured(f[1], std::move(results), now);
    }
    else if (k == "close")
      Q().Closed(Unescaped(f[1]));
    else if (k == "act")
      Act(f);
    else
      throw std::runtime_error("not a step: " + k);
    if (session)
      Drain();
  }

  void Act(const std::vector<std::string>& f)
  {
    const std::string& verb = f[1];
    const std::string arg = f.size() > 2 ? f[2] : "";
    auto& q = Q();
    if (verb == "voteStart")
      q.VoteStart(Bool(arg));
    else if (verb == "voteCpuFill")
      q.VoteCpuFill(Bool(arg));
    else if (verb == "voteCourse")
      q.VoteCourse(std::stoi(arg));
    else if (verb == "choose")
      q.ChooseMachine(std::stoi(arg));
    else if (verb == "chat")
      q.Chat(Unescaped(arg));
    else if (verb == "chatGlobal")
      q.Chat(Unescaped(arg), false);
    else if (verb == "watch")
      q.Watch(Bool(arg));
    else if (verb == "leave")
      q.Leave();
    else if (verb == "report")
    {
      auto m = lobby::DecodeClient("{\"type\":\"raceReport\",\"matchId\":\"\",\"snapshot\":" + arg + "}");
      if (!m || !std::holds_alternative<lobby::RaceReport>(*m))
        throw std::runtime_error("not a snapshot: " + arg);
      q.Report(std::get<lobby::RaceReport>(*m).snapshot);
    }
    else if (verb == "raceOver")
      q.RaceOver(Bool(arg));
    else if (verb == "rejoin")
    {
      const bool back = q.Rejoin();
      Drain();
      log.push_back(std::string("rejoined\t") + (back ? "1" : "0"));
    }
    else if (verb == "browse")
      q.Browse(Bool(arg));
    else if (verb == "create")
      q.CreateLobby(Unescaped(arg), RulesOf(f[3]), f[4] == "-" ? "" : f[4]);
    else if (verb == "join")
      q.JoinCustomLobby(arg, f[3] == "-" ? "" : f[3]);
    else if (verb == "setRules")
      q.SetLobbyRules(Opt(arg), RulesOf(f[3]), f[4] == "-" ? "" : f[4], Bool(f[5]));
    else if (verb == "kick")
      q.Kick(arg);
    else if (verb == "team")
      q.ChooseTeam(OptInt(arg), Opt(f[3]));
    else if (verb == "startRace")
      q.StartLobbyRace();
    else if (verb == "leaveLobby")
      q.LeaveLobby();
    else if (verb == "stop")
    {
      q.Stop();
      q.Closed(LobbySession::kStopped);
    }
    else
      throw std::runtime_error("not an act: " + verb);
  }

  std::vector<std::string> Take()
  {
    std::vector<std::string> out;
    out.swap(log);
    if (session)
    {
      out.push_back("status\t" + Escaped(session->Status()));
      out.push_back("state\t" + State(*session) + (custom ? " " + CustomState(*session) : ""));
    }
    return out;
  }
};
}  // namespace

// The stat pack judged (SessionConfig.packJudge, QuickPlaySession.OnMatchStart's StatPack.FromWire): the recorded
// sessions carry no match start with a pack, and the judge is the host's (the game core's reader, whose refusals
// port/core/tests/test_stats.cpp holds), so this is the session's part, with a judge that refuses one name: a pack it
// refuses starts no game, tells the server the race is over for this player, says why as the status (the C#'s
// StatPackNotTaken words) and to the host; one it takes starts the race.
int PackJudged()
{
  Scenario s;
  s.name = "pack judged";
  s.config.server = "ws://coordinator.test/ws", s.config.serverHost = "coordinator.test", s.config.line = "0.6";
  s.config.modesApi = 2;
  s.config.packJudge = [](const lobby::StatPackWire& p) -> std::optional<std::string> {
    return p.name == "Bad" ? std::optional<std::string>("Its values are not base64") : std::nullopt;
  };
  Racer r;
  r.name = "ANA", r.machine = 6, r.color = Color("232,67,46"), r.setting = 100, r.stockColor = 0;
  s.Racer_(r);
  const auto start = [](const char* id, const char* pack) {
    return std::string("{\"type\":\"matchStart\",\"matchId\":\"") + id +
           "\",\"relay\":{\"id\":\"fra\",\"host\":\"relay.test\",\"port\":47811},\"token\":\"t\",\"seat\":0,\"setup\":{\"course\":1,"
           "\"laps\":3,\"seats\":[{\"seat\":0,\"playerId\":\"p1\",\"name\":\"ANA\",\"machine\":12}],\"stats\":{\"name\":\"" + pack +
           "\",\"fingerprint\":\"0123456789abcdef0123456789abcdef01234567\",\"values\":\"AAAA\"}}}";
  };
  const std::vector<std::vector<std::string>> steps = {
      {"connect"},
      {"recv", "{\"type\":\"welcome\",\"playerId\":\"p1\",\"serverName\":\"Den\",\"version\":3,\"rules\":{\"laps\":3,\"racers\":30,"
               "\"cpuFill\":\"vote\",\"courseSelect\":\"vote\",\"fixedCourse\":null,\"allowedMachines\":[0,3,6,9,12],"
               "\"machineSetting\":{\"low\":0,\"high\":100},\"race\":{},\"latencyLimitMs\":250},\"tag\":\"AB23\"}"},
      {"recv", "{\"type\":\"lobby\",\"lobbyId\":\"l1\",\"players\":[{\"id\":\"p1\",\"name\":\"ANA\",\"machine\":6,"
               "\"color\":{\"r\":10,\"g\":20,\"b\":30}}],\"capacity\":30,\"votingMinimum\":2,\"votingOpen\":true,"
               "\"startVotes\":0,\"cpuFillVotes\":0,\"stage\":\"choosing\"}"},
      {"recv", "{\"type\":\"statPack\",\"pack\":{\"name\":\"Bad\",\"fingerprint\":\"0123456789abcdef0123456789abcdef01234567\",\"values\":\"AAAA\"}}"},
      {"recv", start("m1", "Bad")},
      {"recv", start("m2", "Good")},
  };
  std::vector<std::string> got;
  for (const auto& f : steps)
  {
    s.Step(f);
    for (auto& line : s.Take())
      got.push_back(line);
  }
  const std::string notTaken = std::string(LobbySession::kStatPackNotTaken) + "Its values are not base64";
  const auto has = [&](const std::string& prefix) {
    return std::any_of(got.begin(), got.end(), [&](const std::string& l) { return l.rfind(prefix, 0) == 0; });
  };
  const auto at = [&](const std::string& prefix) {
    return std::find_if(got.begin(), got.end(), [&](const std::string& l) { return l.rfind(prefix, 0) == 0; }) - got.begin();
  };
  int bad = 0;
  const auto check = [&](bool ok, const char* what) {
    if (!ok)
      ++bad, std::cerr << "sessions: pack judged: " << what << "\n";
  };
  check(has("send\t{\"type\":\"raceOver\",\"matchId\":\"m1\""), "the refused start's race is not said over");
  check(!has("start\tm1\t"), "the refused start started a game");
  check(has("packrefused\t" + notTaken), "the host is not told why");
  check(has("status\t" + notTaken), "the status does not say why");
  check(has("start\tm2\t") && at("start\tm2\t") > at("packrefused\t"), "the taken start did not start its race");
  check(s.session->Status() == "Racing", "the status after the taken start is not Racing");
  if (bad)
    for (const auto& l : got)
      std::cerr << "  " << l.substr(0, 200) << "\n";
  std::cout << "sessions (C++): the stat pack judged: " << (bad ? "differs" : "as the C#") << "\n";
  return bad;
}

// A race of the player's after their program ended during it (SessionConfig.rejoins, the native program's own: the
// launcher's recorded hello does not say it): the hello says rejoins; the server's match start marked rejoin is held as
// an offer, never a race started; Quick Play's lobby racing that match offers REJOIN, which starts it as a rejoin.
// Without rejoins in the config such a start is passed over (a server never sends it to such a hello).
int RejoinOffered()
{
  int bad = 0;
  const auto check = [&](bool ok, const char* what) {
    if (!ok)
      ++bad, std::cerr << "sessions: rejoin offered: " << what << "\n";
  };
  const std::string welcome = "{\"type\":\"welcome\",\"playerId\":\"p9\",\"serverName\":\"Den\",\"version\":3,\"rules\":{\"laps\":3,"
                              "\"racers\":30,\"cpuFill\":\"vote\",\"courseSelect\":\"vote\",\"fixedCourse\":null,\"allowedMachines\":[0,3,6,9,12],"
                              "\"machineSetting\":{\"low\":0,\"high\":100},\"race\":{},\"latencyLimitMs\":250},\"tag\":\"AB23\"}";
  const std::string offer = "{\"type\":\"matchStart\",\"matchId\":\"m7\",\"relay\":{\"id\":\"lan\",\"host\":\"\",\"port\":47811},"
                            "\"token\":\"00000000000000aa\",\"seat\":1,\"setup\":{\"course\":1,\"laps\":1,\"seats\":[{\"seat\":0,"
                            "\"playerId\":\"p1\",\"name\":\"A\",\"machine\":5},{\"seat\":1,\"playerId\":\"p2\",\"name\":\"ANA\",\"machine\":6}],"
                            "\"shuffleSeed\":1,\"cpuSeed\":2},\"reportLive\":true,\"rejoin\":true}";
  const std::string racing = "{\"type\":\"lobby\",\"lobbyId\":\"l3\",\"players\":[{\"id\":\"p9\",\"name\":\"ANA\",\"machine\":6,"
                             "\"color\":{\"r\":10,\"g\":20,\"b\":30},\"racing\":true}],\"capacity\":30,\"votingMinimum\":2,"
                             "\"votingOpen\":false,\"startVotes\":0,\"cpuFillVotes\":0,\"stage\":\"racing\",\"race\":{\"matchId\":\"m7\","
                             "\"course\":1,\"laps\":1,\"seats\":[],\"started\":\"2026-11-17T18:00:00+00:00\"}}";
  for (const bool rejoins : {true, false})
  {
    Scenario s;
    s.name = "rejoin offered";
    s.config.server = "ws://coordinator.test/ws", s.config.serverHost = "coordinator.test", s.config.line = "0.7";
    s.config.key = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8", s.config.idle = true, s.config.rejoins = rejoins;
    Racer r;
    r.name = "ANA", r.machine = 6;
    s.Racer_(r);
    s.Step({"connect"});
    auto got = s.Take();
    const bool said = std::any_of(got.begin(), got.end(), [](const std::string& l) {
      return l.rfind("send\t{\"type\":\"hello\"", 0) == 0 && l.find("\"rejoins\":true") != std::string::npos;
    });
    check(said == rejoins, rejoins ? "the hello does not say rejoins" : "a hello without the config says rejoins");
    s.Step({"recv", welcome});
    s.Step({"recv", offer});
    got = s.Take();
    const auto started = [&](const std::vector<std::string>& lines) {
      return std::any_of(lines.begin(), lines.end(), [](const std::string& l) { return l.rfind("start\t", 0) == 0; });
    };
    check(!started(got), "the offer started a race");
    check(s.session->RejoinOffered() == rejoins, rejoins ? "the offer is not held" : "an offer held without the config");
    check(!s.session->CanRejoin(), "REJOIN offered in no lobby");
    if (!rejoins)
      continue;
    check(s.session->EnterQueue(), "no queue");
    s.Drain();
    s.Step({"recv", racing});
    s.Step({"recv", offer});   // (the server's offer again, with the lobby)
    got = s.Take();
    check(!started(got), "the offer in the lobby started a race");
    check(s.session->CanRejoin(), "the lobby racing the match does not offer REJOIN");
    check(s.session->Status() == "Race left", "the status is not Race left");
    s.Step({"act", "rejoin"});
    got = s.Take();
    const bool rejoined = std::any_of(got.begin(), got.end(), [](const std::string& l) { return l.rfind("start\tm7\tcoordinator.test\t0\t1\t", 0) == 0; });
    check(rejoined, "REJOIN did not start the race as a rejoin");
    s.Step({"recv", offer});   // (an offer while its race runs here: passed over)
    got = s.Take();
    check(!started(got) && !s.session->RejoinOffered() && s.session->CurrentRace(), "an offer while the race runs changed it");
    if (bad)
      for (const auto& l : got)
        std::cerr << "  " << l.substr(0, 200) << "\n";
  }
  std::cout << "sessions (C++): a race offered back after the program ended: " << (bad ? "differs" : "as it should") << "\n";
  return bad;
}

int main(int argc, char** argv)
{
  if (argc != 2)
  {
    std::cerr << "usage: test_session TRANSCRIPT\n";
    return 2;
  }
  std::ifstream in(argv[1], std::ios::binary);
  if (!in)
  {
    std::cerr << "sessions: cannot read " << argv[1] << "\n";
    return 1;
  }
  std::vector<std::string> lines;
  for (std::string line; std::getline(in, line);)
    if (!line.empty() && line[0] != '#')
      lines.push_back(line);
  int scenarios = 0, steps = 0, failures = 0, compared = 0;
  std::unique_ptr<Scenario> s;
  std::vector<std::string> failed;
  for (std::size_t i = 0; i < lines.size();)
  {
    const auto f = Split(lines[i]);
    if (f[0] == "scenario")
    {
      s = std::make_unique<Scenario>();
      s->name = f[1];
      ++scenarios, ++i;
      continue;
    }
    std::vector<std::string> want;
    std::size_t j = i + 1;
    for (; j < lines.size() && lines[j][0] == '>'; ++j)
      want.push_back(lines[j].substr(1));
    std::vector<std::string> got;
    try
    {
      s->Step(f);
      got = s->Take();
    }
    catch (const std::exception& e)
    {
      got = {std::string("(the step failed: ") + e.what() + ")"};
    }
    if (f[0] != "link")
      ++steps;
    compared += static_cast<int>(want.size());
    if (got != want)
    {
      ++failures;
      if (failures <= 10)
      {
        std::cerr << "sessions: " << s->name << ": " << lines[i].substr(0, 200) << "\n";
        for (std::size_t k = 0; k < std::max(got.size(), want.size()); ++k)
        {
          const std::string g = k < got.size() ? got[k] : "(none)", w = k < want.size() ? want[k] : "(none)";
          if (g != w)
            std::cerr << "  C++ " << g.substr(0, 400) << "\n  C#  " << w.substr(0, 400) << "\n";
        }
      }
      if (std::find(failed.begin(), failed.end(), s->name) == failed.end())
        failed.push_back(s->name);
    }
    i = j;
  }
  std::cout << "sessions (C++): " << scenarios << " scenarios, " << steps << " steps, " << compared << " lines compared, "
            << failures << " steps differ";
  for (std::size_t k = 0; k < failed.size(); ++k)
    std::cout << (k ? ", " : " (") << failed[k] << (k + 1 == failed.size() ? ")" : "");
  std::cout << "\n";
  const int judged = PackJudged();
  const int offered = RejoinOffered();
  return failures == 0 && steps > 0 && judged == 0 && offered == 0 ? 0 : 1;
}
