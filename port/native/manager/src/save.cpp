// save.cpp: the manager's save, one JSON file (README.md "The save"). Written whole and read whole; a file that does
// not hold every part of a save of this format is refused, never half taken.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "manager/manager.h"
#include "names.h"
#include "picojson.h"
#include "rng.h"

namespace manager
{
namespace
{
std::string Quote(const std::string& s)
{
  std::string out = "\"";
  for (unsigned char c : s)
  {
    if (c == '"' || c == '\\')
    {
      out += '\\';
      out += static_cast<char>(c);
    }
    else if (c < 0x20)
    {
      char u[8];
      std::snprintf(u, sizeof u, "\\u%04x", c);
      out += u;
    }
    else
      out += static_cast<char>(c);
  }
  return out + "\"";
}

template <class T>
std::string Numbers(const T& list)
{
  std::string out = "[";
  bool first = true;
  for (auto v : list)
  {
    out += (first ? "" : ",") + std::to_string(static_cast<int>(v));
    first = false;
  }
  return out + "]";
}

// ---- reading: a member of its kind, or the reason -----------------------------------------------------------------
struct Reader
{
  std::string why;
  bool Fail(const std::string& what)
  {
    if (why.empty())
      why = what;
    return false;
  }
  const picojson::value* Member(const picojson::value& o, const char* name)
  {
    if (!o.is<picojson::object>())
    {
      Fail(std::string("not an object where \"") + name + "\" was looked for");
      return nullptr;
    }
    const picojson::object& m = o.get<picojson::object>();
    const auto it = m.find(name);
    if (it == m.end())
    {
      Fail(std::string("\"") + name + "\" is missing");
      return nullptr;
    }
    return &it->second;
  }
  bool Int(const picojson::value& o, const char* name, int lo, int hi, int* out)
  {
    const picojson::value* v = Member(o, name);
    if (!v)
      return false;
    if (!v->is<double>())
      return Fail(std::string("\"") + name + "\" is not a number");
    const double d = v->get<double>();
    if (d != static_cast<double>(static_cast<long long>(d)) || d < lo || d > hi)
      return Fail(std::string("\"") + name + "\" is out of its range");
    *out = static_cast<int>(d);
    return true;
  }
  bool Bool(const picojson::value& o, const char* name, bool* out)
  {
    const picojson::value* v = Member(o, name);
    if (!v)
      return false;
    if (!v->is<bool>())
      return Fail(std::string("\"") + name + "\" is not true or false");
    *out = v->get<bool>();
    return true;
  }
  bool Text(const picojson::value& o, const char* name, size_t most, std::string* out)
  {
    const picojson::value* v = Member(o, name);
    if (!v)
      return false;
    if (!v->is<std::string>() || v->get<std::string>().size() > most)
      return Fail(std::string("\"") + name + "\" is not a text of at most " + std::to_string(most) + " bytes");
    *out = v->get<std::string>();
    return true;
  }
  template <size_t N>
  bool Ints(const picojson::value& o, const char* name, int lo, int hi, std::array<int, N>* out)
  {
    const picojson::value* v = Member(o, name);
    if (!v)
      return false;
    if (!v->is<picojson::array>() || v->get<picojson::array>().size() != N)
      return Fail(std::string("\"") + name + "\" is not a list of " + std::to_string(N));
    const picojson::array& a = v->get<picojson::array>();
    for (size_t i = 0; i < N; ++i)
    {
      if (!a[i].is<double>() || a[i].get<double>() < lo || a[i].get<double>() > hi ||
          a[i].get<double>() != static_cast<double>(static_cast<long long>(a[i].get<double>())))
        return Fail(std::string("\"") + name + "\" holds a number out of its range");
      (*out)[i] = static_cast<int>(a[i].get<double>());
    }
    return true;
  }
  const picojson::array* List(const picojson::value& o, const char* name, size_t least, size_t most)
  {
    const picojson::value* v = Member(o, name);
    if (!v)
      return nullptr;
    if (!v->is<picojson::array>() || v->get<picojson::array>().size() < least || v->get<picojson::array>().size() > most)
    {
      Fail(std::string("\"") + name + "\" is not a list of the right length");
      return nullptr;
    }
    return &v->get<picojson::array>();
  }
};
}  // namespace

bool ValidTag(const std::string& tag)
{
  if (tag.empty() || tag.size() > 10)
    return false;
  for (char c : tag)
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
      return false;
  return true;
}

bool ValidName(const std::string& name)
{
  if (name.empty() || name.size() > 24 || name.front() == ' ' || name.back() == ' ')
    return false;
  for (unsigned char c : name)   // the letters a mode file's text takes as they are: no quote, no backslash
    if (c < 0x20 || c > 0x7E || c == '"' || c == '\\')
      return false;
  return true;
}

std::string Write(const Save& s)
{
  std::ostringstream o;
  o << "{\n";
  o << "  \"format\": " << s.format << ",\n";
  o << "  \"seed\": " << Quote(std::to_string(s.seed)) << ",\n";
  o << "  \"season\": " << s.season << ",\n  \"league\": " << s.league << ",\n  \"race\": " << s.race << ",\n";
  o << "  \"tickets\": " << s.tickets << ",\n";
  o << "  \"stands\": " << Numbers(s.stands) << ",\n  \"buildings\": " << Numbers(s.buildings) << ",\n";
  o << "  \"seasonsWon\": " << s.seasons_won << ",\n  \"promotions\": " << s.promotions << ",\n  \"relegations\": "
    << s.relegations << ",\n";
  o << "  \"teams\": [\n";
  for (size_t i = 0; i < s.teams.size(); ++i)
  {
    const Team& t = s.teams[i];
    o << "    {\"name\": " << Quote(t.name) << ", \"tag\": " << Quote(t.tag) << ", \"machine\": " << t.machine
      << ", \"home\": " << t.home << ", \"level\": " << Numbers(t.level) << ", \"condition\": " << Numbers(t.condition)
      << ", \"points\": " << t.points << ", \"best\": " << t.best << "}" << (i + 1 < s.teams.size() ? "," : "") << "\n";
  }
  o << "  ],\n  \"calendar\": [";
  for (size_t i = 0; i < s.calendar.size(); ++i)
    o << (i ? ", " : "") << "{\"course\": " << s.calendar[i].course << ", \"host\": " << s.calendar[i].host << "}";
  o << "],\n";
  o << "  \"pending\": {\"open\": " << (s.pending.open ? "true" : "false") << ", \"hash\": " << Quote(s.pending.hash)
    << ", \"file\": " << Quote(s.pending.file) << ", \"form\": " << Numbers(s.pending.form) << "},\n";
  o << "  \"tip\": {\"open\": " << (s.tip.open ? "true" : "false") << ", \"tip\": " << s.tip.tip << ", \"stake\": "
    << s.tip.stake << "},\n";
  o << "  \"last\": {\"any\": " << (s.last.any ? "true" : "false") << ", \"season\": " << s.last.season << ", \"race\": "
    << s.last.race << ", \"course\": " << s.last.course << ", \"standIn\": " << (s.last.stand_in ? "true" : "false")
    << ", \"place\": " << Numbers(s.last.place) << "},\n";
  o << "  \"booked\": [";
  for (size_t i = 0; i < s.booked.size(); ++i)
    o << (i ? ", " : "") << Quote(s.booked[i]);
  o << "],\n  \"ledger\": [\n";
  for (size_t i = 0; i < s.ledger.size(); ++i)
  {
    const Booking& b = s.ledger[i];
    o << "    {\"season\": " << b.season << ", \"race\": " << b.race << ", \"amount\": " << b.amount << ", \"balance\": "
      << b.balance << ", \"reason\": " << Quote(b.reason) << "}" << (i + 1 < s.ledger.size() ? "," : "") << "\n";
  }
  o << "  ]\n}\n";
  return o.str();
}

bool Read(const std::string& json, Save* out, std::string* why)
{
  picojson::value v;
  const std::string error = picojson::parse(v, json);
  Reader r;
  Save s;
  auto refuse = [&](const std::string& what) {
    if (why)
      *why = "not a manager save: " + what;
    return false;
  };
  if (!error.empty())
    return refuse("not JSON (" + error + ")");
  if (!r.Int(v, "format", 0, 1000000, &s.format))
    return refuse(r.why);
  if (s.format != 1)
    return refuse("format " + std::to_string(s.format) + ", and this program reads format 1");
  std::string seed;
  if (!r.Text(v, "seed", 20, &seed) || seed.empty() || seed.find_first_not_of("0123456789") != std::string::npos)
    return refuse(r.why.empty() ? "\"seed\" is not a number in a text" : r.why);
  s.seed = std::strtoull(seed.c_str(), nullptr, 10);
  if (!r.Int(v, "season", 1, 1000000, &s.season) || !r.Int(v, "league", 0, kLeagues - 1, &s.league) ||
      !r.Int(v, "race", 0, kRaces - 1, &s.race) || !r.Int(v, "tickets", 0, balance::kTicketsMost, &s.tickets) ||
      !r.Ints(v, "stands", 0, balance::kBlocksMost, &s.stands) || !r.Ints(v, "buildings", 0, 3, &s.buildings) ||
      !r.Int(v, "seasonsWon", 0, 1000000, &s.seasons_won) || !r.Int(v, "promotions", 0, 1000000, &s.promotions) ||
      !r.Int(v, "relegations", 0, 1000000, &s.relegations))
    return refuse(r.why);
  for (int b = 0; b < kBuildings; ++b)
    if (s.buildings[b] > balance::kBuildingLevels[b])
      return refuse("a building above its most");

  const picojson::array* teams = r.List(v, "teams", kTeams, kTeams);
  if (!teams)
    return refuse(r.why);
  for (const picojson::value& tv : *teams)
  {
    Team t;
    if (!r.Text(tv, "name", 24, &t.name) || !r.Text(tv, "tag", 10, &t.tag) ||
        !r.Int(tv, "machine", 0, MachineCount() - 1, &t.machine) || !r.Int(tv, "home", 0, CourseCount() - 1, &t.home) ||
        !r.Ints(tv, "level", 0, 99, &t.level) || !r.Ints(tv, "condition", 0, 100, &t.condition) ||
        !r.Int(tv, "points", 0, 1000000, &t.points) || !r.Int(tv, "best", 0, kSeats, &t.best))
      return refuse(r.why);
    if (!ValidName(t.name) || !ValidTag(t.tag))
      return refuse("a team's name or tag is not one this game writes");
    s.teams.push_back(t);
  }

  const picojson::array* calendar = r.List(v, "calendar", kRaces, kRaces);
  if (!calendar)
    return refuse(r.why);
  for (size_t i = 0; i < kRaces; ++i)
    if (!r.Int((*calendar)[i], "course", 0, CourseCount() - 1, &s.calendar[i].course) ||
        !r.Int((*calendar)[i], "host", 0, kTeams - 1, &s.calendar[i].host))
      return refuse(r.why);

  const picojson::value* pending = r.Member(v, "pending");
  if (!pending || !r.Bool(*pending, "open", &s.pending.open) || !r.Text(*pending, "hash", 64, &s.pending.hash) ||
      !r.Text(*pending, "file", 80, &s.pending.file) || !r.Ints(*pending, "form", -1000, 1000, &s.pending.form))
    return refuse(r.why);
  const picojson::value* tip = r.Member(v, "tip");
  if (!tip || !r.Bool(*tip, "open", &s.tip.open) || !r.Int(*tip, "tip", 0, balance::kTips - 1, &s.tip.tip) ||
      !r.Int(*tip, "stake", 0, balance::kStakeMost, &s.tip.stake))
    return refuse(r.why);
  const picojson::value* last = r.Member(v, "last");
  if (!last || !r.Bool(*last, "any", &s.last.any) || !r.Int(*last, "season", 0, 1000000, &s.last.season) ||
      !r.Int(*last, "race", 0, kRaces - 1, &s.last.race) || !r.Int(*last, "course", 0, CourseCount() - 1, &s.last.course) ||
      !r.Bool(*last, "standIn", &s.last.stand_in) || !r.Ints(*last, "place", 0, kSeats, &s.last.place))
    return refuse(r.why);

  const picojson::array* booked = r.List(v, "booked", 0, 100000);
  if (!booked)
    return refuse(r.why);
  for (const picojson::value& b : *booked)
  {
    if (!b.is<std::string>())
      return refuse("\"booked\" holds something that is not a text");
    s.booked.push_back(b.get<std::string>());
  }
  const picojson::array* ledger = r.List(v, "ledger", 0, balance::kLedgerKept);
  if (!ledger)
    return refuse(r.why);
  for (const picojson::value& bv : *ledger)
  {
    Booking b;
    if (!r.Int(bv, "season", 0, 1000000, &b.season) || !r.Int(bv, "race", 0, kRaces, &b.race) ||
        !r.Int(bv, "amount", -balance::kTicketsMost, balance::kTicketsMost, &b.amount) ||
        !r.Int(bv, "balance", 0, balance::kTicketsMost, &b.balance) || !r.Text(bv, "reason", 200, &b.reason))
      return refuse(r.why);
    s.ledger.push_back(b);
  }
  *out = s;
  return true;
}

bool Load(const std::string& path, Save* out, std::string* why)
{
  std::ifstream file(path, std::ios::binary);
  if (!file)
  {
    if (why)
      *why = "no save at " + path;
    return false;
  }
  std::stringstream text;
  text << file.rdbuf();
  return Read(text.str(), out, why);
}

bool Store(const std::string& path, const Save& s, std::string* why)
{
  std::error_code ec;
  const std::filesystem::path target(path);
  if (target.has_parent_path())
    std::filesystem::create_directories(target.parent_path(), ec);
  const std::string beside = path + ".new";
  {
    std::ofstream file(beside, std::ios::binary | std::ios::trunc);
    file << Write(s);
    file.flush();
    if (!file)
    {
      if (why)
        *why = "cannot write " + beside;
      return false;
    }
  }
  std::filesystem::rename(beside, target, ec);
  if (ec)
  {
    if (why)
      *why = "cannot put the save at " + path + ": " + ec.message();
    return false;
  }
  return true;
}
}  // namespace manager
