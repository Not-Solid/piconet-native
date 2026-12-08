// app_replays_list.inc: the Replays page's list (menu/menu_replays.h), included at the end of app_core.cpp (it reads
// the files with the core's reader, fzgx::ReplayInfo, and the modes with the core's, fzgx::mode::Read).
//
// The launcher's logic in C++ (0.6.5 Launcher.Core): ReplayFile.Listed (what a row shows of a file, and which files are
// none), ReplayWords (the words: names fit to show, places, "of 30", times as 2'01"182, the results' lines), ReplayDates
// (the groups by date and the "when" of a row, in the player's own time), Replays.Racers (a line of the players) and
// ReplayIndex (the index: a start reads only the replays that are new or changed since the last, a file known by its
// path, length and last write; one that is no replay is kept as none and not read again until it changes; a replay
// gone from the folder leaves the index). The index is the program's own working file, data/cache/
// replay-index-native.json (beside the launcher's own replay-index.json, whose format is the launcher's): one that does
// not read, or of another FORMAT, is made again from the replays.
//
// Everything here runs on one worker thread of its own (menu/README.md "Replays": the page opens at once and fills in;
// no file work on the game's thread): a read of the folder, a delete, a rename. The game's thread asks (app_replays_*)
// and takes the newest finished list at its next get; the list it holds stays as it is until then.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "../menu/menu_replays.h"
#include "course_names.g.h"
#include "fzgx/observer.h"
#include "mode.h"

namespace
{
namespace replays
{
constexpr int FORMAT = 3;                      // the index's: raised whenever a row's words change (3: unfinished, compact)
constexpr std::uintmax_t LARGEST_INDEX = 32u << 20;
constexpr int MOST_NAME = 24;                  // ReplayWords.MostName
constexpr const char* MODE_NOT_PLAYABLE = "Mode not playable";

struct Entry
{
  std::string path;
  std::uintmax_t length = 0;
  long long written = 0;    // the file's last write, in the file clock's ticks (only compared)
  bool ok = false;          // a replay the list shows
  bool compact = true;      // made compact (version 8); false: still as it was recorded, step by step
  mr_row row{};
  std::vector<mr_result> results;
};

struct List
{
  u32 version = 0;
  std::vector<mr_row> rows;
  std::unordered_map<std::string, std::vector<mr_result>> results;   // by path
  std::string folder, notice;
};

struct Job
{
  int act = MR_READ;
  std::string folder, index, path, text;
};

struct State
{
  std::mutex lock;
  std::condition_variable wake;
  std::deque<Job> jobs;
  std::shared_ptr<List> ready;     // the newest list made (taken by the game's thread)
  std::shared_ptr<List> shown;     // the game's thread's
  int busy = 0;                    // jobs asked and not done
  u32 made = 0;
  bool read_once = false;
  bool started = false;
};
State& S()
{
  static State* s = new State;   // (never destroyed: the worker may still wait on it as the process ends)
  return *s;
}

// ---- the words (ReplayWords) ----
void Copy(char* out, std::size_t n, const std::string& s)
{
  std::snprintf(out, n, "%s", s.c_str());
}
// a name from a file on one line: no control characters, none of the marks that turn the reading direction, at most
// MOST_NAME characters, trimmed
std::string Name(const std::string& in)
{
  std::string out;
  int count = 0;
  for (std::size_t i = 0; i < in.size() && count < MOST_NAME;)
  {
    const unsigned char c = static_cast<unsigned char>(in[i]);
    const int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
    if (i + len > in.size())
      break;
    u32 cp = len == 1 ? c : len == 2 ? c & 0x1F : len == 3 ? c & 0x0F : c & 0x07;
    for (int k = 1; k < len; ++k)
      cp = cp << 6 | (static_cast<unsigned char>(in[i + k]) & 0x3F);
    const bool control = cp < 0x20 || (cp >= 0x7F && cp < 0xA0);
    const bool turns = cp == 0x200E || cp == 0x200F || (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069) ||
                       cp == 0x061C;
    if (!control && !turns && !(len == 1 && c >= 0x80))
    {
      out.append(in, i, len);
      ++count;
    }
    i += len;
  }
  const auto a = out.find_first_not_of(' '), b = out.find_last_not_of(' ');
  return a == std::string::npos ? std::string() : out.substr(a, b - a + 1);
}
std::string Ordinal(int n)
{
  const int t = n % 100, u = n % 10;
  return std::to_string(n) + (t == 11 || t == 12 || t == 13 ? "th" : u == 1 ? "st" : u == 2 ? "nd" : u == 3 ? "rd" : "th");
}
// 2'01"182: minutes, seconds, thousandths; the minutes go on counting past an hour
std::string Clock(long long ms)
{
  if (ms < 0)
    ms = 0;
  char b[32];
  std::snprintf(b, sizeof b, "%lld'%02lld\"%03lld", ms / 60000, ms / 1000 % 60, ms % 1000);
  return b;
}
std::string CourseName(int course)
{
  for (const auto& c : fzgx::courses::COURSES)
    if (c.course == course)
      return std::string(c.place) + ": " + c.track;
  if (const char* story = fzgx::courses::StoryName(course))
    return std::string("Story: ") + story;
  if (course >= fzgx::courses::FIRST_STORY_STAGE && course < fzgx::courses::FIRST_STORY_STAGE + fzgx::courses::STORY_CHAPTERS)
    return "Story: Chapter " + std::to_string(course - fzgx::courses::FIRST_STORY_STAGE + 1);
  return "Course " + std::to_string(course);
}

// ---- dates (ReplayDates), in the player's own time ----
std::tm Local(long long t)
{
  std::tm tm{};
  const std::time_t tt = static_cast<std::time_t>(t);
#if defined(_WIN32)
  localtime_s(&tm, &tt);
#else
  localtime_r(&tt, &tm);
#endif
  return tm;
}
long long DayNumber(const std::tm& tm)   // days since 1970-01-01 of a calendar date (civil)
{
  int y = tm.tm_year + 1900;
  const unsigned m = static_cast<unsigned>(tm.tm_mon + 1), d = static_cast<unsigned>(tm.tm_mday);
  y -= m <= 2;
  const long long era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<long long>(doe) - 719468;
}
constexpr const char* MONTHS[12] = {"January", "February", "March", "April", "May", "June", "July", "August",
                                    "September", "October", "November", "December"};
constexpr const char* DAYS[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
void Group(long long at, long long now, int* order, std::string* title)
{
  const std::tm a = Local(at), n = Local(now);
  const long long day = DayNumber(a), today = DayNumber(n);
  const long long week = today - (n.tm_wday + 6) % 7;   // this week's Monday
  if (day >= today)
    *order = 0, *title = "Today";
  else if (day == today - 1)
    *order = 1, *title = "Yesterday";
  else if (day >= week)
    *order = 2, *title = "Earlier this week";
  else if (day >= week - 7)
    *order = 3, *title = "Last week";
  else if (a.tm_year == n.tm_year && a.tm_mon == n.tm_mon)
    *order = 4, *title = "Earlier this month";
  else
  {
    const int months = (n.tm_year - a.tm_year) * 12 + n.tm_mon - a.tm_mon;
    *order = 4 + months;
    *title = std::string(MONTHS[a.tm_mon]) + (a.tm_year == n.tm_year ? "" : " " + std::to_string(a.tm_year + 1900));
  }
}
std::string When(long long at, long long now)
{
  const std::tm a = Local(at);
  int order;
  std::string title;
  Group(at, now, &order, &title);
  char time[16], b[48];
  std::snprintf(time, sizeof time, "%d:%02d %s", (a.tm_hour + 11) % 12 + 1, a.tm_min, a.tm_hour < 12 ? "AM" : "PM");
  if (order <= 1)
    return time;
  if (order <= 3)
    std::snprintf(b, sizeof b, "%s %s", DAYS[a.tm_wday], time);
  else
    std::snprintf(b, sizeof b, "%.3s %d, %s", MONTHS[a.tm_mon], a.tm_mday, time);
  return b;
}
// the header's "recorded" (2026-10-06T12:00:00+00:00, Z, fractions): Unix seconds, or false
bool Iso(const std::string& s, long long* out)
{
  int y, mo, d, h, mi, se;
  if (std::sscanf(s.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &se) != 6)
    return false;
  std::tm tm{};
  tm.tm_year = y - 1900, tm.tm_mon = mo - 1, tm.tm_mday = d;
  long long t = DayNumber(tm) * 86400 + h * 3600 + mi * 60 + se;
  const std::size_t zone = s.find_first_of("Z+-", 19);
  if (zone != std::string::npos && s[zone] != 'Z')
  {
    int zh = 0, zm = 0;
    if (std::sscanf(s.c_str() + zone + 1, "%d:%d", &zh, &zm) >= 1)
      t -= (s[zone] == '-' ? -1 : 1) * (zh * 3600LL + zm * 60LL);
  }
  *out = t;
  return true;
}

// ---- one file (ReplayFile.Listed, ReplayListing.From, ReplayWords.Results) ----
const picojson::value* Member(const picojson::value& v, const char* key)
{
  if (!v.is<picojson::object>())
    return nullptr;
  const auto& o = v.get<picojson::object>();
  const auto it = o.find(key);
  return it == o.end() ? nullptr : &it->second;
}
int Int(const picojson::value* v, int fallback)
{
  return v && v->is<double>() ? static_cast<int>(v->get<double>()) : fallback;
}
std::string Text(const picojson::value* v)
{
  return v && v->is<std::string>() ? v->get<std::string>() : std::string();
}

struct Racer
{
  int seat = 0, machine = 0;
  std::string name;
  bool player = false, custom = false, colour_set = false;
  u32 colour = 0;
};

bool ReadFile(const std::string& path, long long file_time_unix, Entry* e)
{
  std::string json, why;
  if (!fzgx::ReplayInfo(path, &json, &why))
    return false;
  picojson::value root;
  if (!picojson::parse(root, json).empty() || !root.is<picojson::object>())
    return false;
  const picojson::value* header = Member(root, "header");
  const picojson::value* match = header ? Member(*header, "match") : nullptr;
  const picojson::value* setup = match ? Member(*match, "setup") : nullptr;
  const picojson::value* seats = setup ? Member(*setup, "seats") : nullptr;
  if (!setup || !seats || !seats->is<picojson::array>() || !Member(*setup, "course") || !Member(*setup, "laps"))
    return false;
  mr_row& r = e->row;
  std::memset(&r, 0, sizeof r);
  e->compact = Member(root, "compact") && Member(root, "compact")->is<bool>() && Member(root, "compact")->get<bool>();
  const int own_seat = Int(Member(*header, "seat"), 0);
  std::unordered_map<int, Racer> racers;
  std::vector<std::string> players;
  std::string you;
  for (const picojson::value& s : seats->get<picojson::array>())
  {
    Racer x;
    x.seat = Int(Member(s, "seat"), -1);
    x.machine = Int(Member(s, "machine"), 0);
    x.name = Text(Member(s, "name"));
    x.player = Member(s, "playerId") && Member(s, "playerId")->is<std::string>();
    x.custom = Member(s, "custom") && Member(s, "custom")->is<picojson::object>();
    if (const picojson::value* c = Member(s, "color"); c && c->is<picojson::object>())
      x.colour_set = true, x.colour = static_cast<u32>(Int(Member(*c, "r"), 0) & 255) << 16 |
                                      static_cast<u32>(Int(Member(*c, "g"), 0) & 255) << 8 | (Int(Member(*c, "b"), 0) & 255);
    if (x.player)
    {
      players.push_back(Name(x.name));
      if (x.seat == own_seat)
        you = x.name;
    }
    racers[x.seat] = x;
  }
  long long recorded;
  if (!Iso(Text(Member(*header, "recorded")), &recorded))
    recorded = file_time_unix;
  r.recorded = recorded;
  r.course = Int(Member(*setup, "course"), 0), r.laps = Int(Member(*setup, "laps"), 0);
  r.practice = Member(*header, "practice") && Member(*header, "practice")->is<bool>() && Member(*header, "practice")->get<bool>();
  r.length_s = static_cast<u32>(Int(Member(root, "steps"), 0) / 60);
  const std::string course = CourseName(r.course);
  const std::size_t colon = course.find(": ");
  const std::string venue = colon == std::string::npos ? "" : course.substr(0, colon);
  Copy(r.venue, sizeof r.venue, venue);
  Copy(r.track, sizeof r.track, colon == std::string::npos ? course : course.substr(colon + 2));
  // the mode (ReplayFile.ModeOf: its name, or "Mode not playable" by the game's own tests) and the stat pack's name
  std::string mode;
  if (const picojson::value* m = Member(*setup, "mode"); m && !m->is<picojson::null>())
  {
    std::string refused;
    const std::optional<fzgx::mode::Package> p = fzgx::mode::Read(*m, &refused);
    mode = p ? Name(p->name) : MODE_NOT_PLAYABLE;
  }
  std::string pack;
  if (const picojson::value* st = Member(*setup, "stats"); st && st->is<picojson::object>())
    pack = Name(Text(Member(*st, "name")));
  std::string under = venue;
  for (const std::string& w : {std::string(r.laps <= 0 ? "" : r.laps == 1 ? "1 lap" : std::to_string(r.laps) + " laps"), mode, pack})
    if (!w.empty())
      under += (under.empty() ? "" : " \xC2\xB7 ") + w;
  Copy(r.under, sizeof r.under, under);
  // the recorder
  const auto me = racers.find(own_seat);
  Copy(r.racer, sizeof r.racer, Name(me != racers.end() ? me->second.name : you));
  if (me != racers.end())
  {
    Copy(r.machine, sizeof r.machine, me->second.custom ? "Custom machine" : fzgx::observer::MachineName(static_cast<u32>(me->second.machine)));
    r.colour_set = me->second.colour_set, r.colour = me->second.colour;
  }
  // the players' line (Replays.Racers)
  std::string line;
  for (std::size_t i = 0; i < players.size() && i < 3; ++i)
    line += (i ? ", " : "") + players[i];
  if (players.size() > 3)
    line += " and " + std::to_string(players.size() - 3) + " more";
  Copy(r.players, sizeof r.players, line);
  // the results (ReplayFile.Results: the game's ranks, the knocked-out racers last except under a mode)
  struct Res { int seat, rank; bool finished, out; long long time; bool timed; long long best; };
  std::vector<Res> list;
  if (const picojson::value* res = Member(root, "results"); res && !res->is<picojson::null>())
    if (const picojson::value* a = Member(*res, "results"); a && a->is<picojson::array>())
      for (const picojson::value& x : a->get<picojson::array>())
      {
        const picojson::value* t = Member(x, "timeMs");
        list.push_back({Int(Member(x, "seat"), -1), Int(Member(x, "rank"), 0),
                        Member(x, "finished") && Member(x, "finished")->is<bool>() && Member(x, "finished")->get<bool>(),
                        Member(x, "out") && Member(x, "out")->is<bool>() && Member(x, "out")->get<bool>(),
                        t && t->is<double>() ? static_cast<long long>(t->get<double>()) : 0, t && t->is<double>(),
                        static_cast<long long>(Int(Member(x, "bestLapMs"), 0))});
      }
  const bool modes = !mode.empty();
  std::stable_sort(list.begin(), list.end(), [&](const Res& a, const Res& b) {
    const bool ao = !modes && a.out, bo = !modes && b.out;
    return ao != bo ? !ao : a.rank < b.rank;
  });
  e->results.clear();
  for (std::size_t i = 0; i < list.size() && i < MR_RESULTS; ++i)
  {
    const Res& x = list[i];
    const auto it = racers.find(x.seat);
    const Racer racer = it != racers.end() ? it->second : Racer{x.seat, 0, "CPU", false, false, false, 0};
    mr_result o{};
    Copy(o.place, sizeof o.place, x.out ? "-" : Ordinal(static_cast<int>(i) + 1));
    const std::string n = Name(racer.name);
    Copy(o.name, sizeof o.name, racer.player ? (n.empty() ? "Racer" : n) : (!n.empty() && n != "CPU" ? n + " (CPU)" : "CPU"));
    Copy(o.machine, sizeof o.machine, racer.custom ? "Custom machine" : fzgx::observer::MachineName(static_cast<u32>(racer.machine)));
    o.colour = racer.colour_set ? racer.colour : 1u << 24;
    o.out = x.out, o.dq = !x.timed && !x.finished && !x.out;
    Copy(o.time, sizeof o.time, x.out ? "KO" : x.timed ? Clock(x.time) : o.dq ? "Disqualified" : "");
    Copy(o.best, sizeof o.best, x.best > 0 ? Clock(x.best) : "");
    o.focused = x.seat == own_seat;
    e->results.push_back(o);
    if (o.focused)   // the recorder's own result: the row's place, "of N" and time
    {
      Copy(r.place, sizeof r.place, x.out ? "KO" : Ordinal(static_cast<int>(i) + 1));
      Copy(r.of, sizeof r.of, "of " + std::to_string(std::min<std::size_t>(list.size(), MR_RESULTS)));
      Copy(r.time, sizeof r.time, o.time[0] && !x.out ? o.time : "");
      r.out = x.out, r.dq = o.dq;
    }
  }
  r.results = r.practice ? 0 : static_cast<int32_t>(e->results.size());
  // no results at all: the recording ends before the race did (the program stopped on the way, or the race was left)
  const picojson::value* tail = Member(root, "results");
  r.unfinished = !r.practice && (!tail || tail->is<picojson::null>());
  Copy(r.path, sizeof r.path, path);
  const std::filesystem::path fp(path);
  std::string file = reinterpret_cast<const char*>(fp.stem().u8string().c_str());
  Copy(r.file, sizeof r.file, file);
  e->ok = true;
  return true;
}

// ---- the index (ReplayIndex) ----
picojson::value RowJson(const Entry& e)
{
  picojson::object o;
  o["path"] = picojson::value(e.path);
  o["length"] = picojson::value(static_cast<double>(e.length));
  o["written"] = picojson::value(std::to_string(e.written));
  o["ok"] = picojson::value(e.ok);
  o["compact"] = picojson::value(e.compact);
  if (e.ok)
  {
    const mr_row& r = e.row;
    picojson::object w;
    w["file"] = picojson::value(std::string(r.file));
    w["recorded"] = picojson::value(static_cast<double>(r.recorded));
    w["course"] = picojson::value(static_cast<double>(r.course));
    w["laps"] = picojson::value(static_cast<double>(r.laps));
    w["flags"] = picojson::value(static_cast<double>(r.practice | r.out << 1 | r.dq << 2 | r.colour_set << 3 |
                                                          r.unfinished << 4));
    w["colour"] = picojson::value(static_cast<double>(r.colour));
    w["venue"] = picojson::value(std::string(r.venue));
    w["track"] = picojson::value(std::string(r.track));
    w["under"] = picojson::value(std::string(r.under));
    w["racer"] = picojson::value(std::string(r.racer));
    w["machine"] = picojson::value(std::string(r.machine));
    w["place"] = picojson::value(std::string(r.place));
    w["of"] = picojson::value(std::string(r.of));
    w["time"] = picojson::value(std::string(r.time));
    w["players"] = picojson::value(std::string(r.players));
    w["results"] = picojson::value(static_cast<double>(r.results));
    w["length"] = picojson::value(static_cast<double>(r.length_s));
    o["row"] = picojson::value(w);
    picojson::array res;
    for (const mr_result& x : e.results)
    {
      picojson::array l;
      for (const char* s : {x.place, x.name, x.machine, x.time, x.best})
        l.push_back(picojson::value(std::string(s)));
      l.push_back(picojson::value(static_cast<double>(x.colour)));
      l.push_back(picojson::value(static_cast<double>(x.focused | x.out << 1 | x.dq << 2)));
      res.push_back(picojson::value(l));
    }
    o["lines"] = picojson::value(res);
  }
  return picojson::value(o);
}
bool RowFrom(const picojson::value& v, Entry* e)
{
  e->path = Text(Member(v, "path"));
  const picojson::value* len = Member(v, "length");
  if (e->path.empty() || !len || !len->is<double>())
    return false;
  e->length = static_cast<std::uintmax_t>(len->get<double>());
  e->written = std::atoll(Text(Member(v, "written")).c_str());
  e->ok = Member(v, "ok") && Member(v, "ok")->is<bool>() && Member(v, "ok")->get<bool>();
  e->compact = !Member(v, "compact") || !Member(v, "compact")->is<bool>() || Member(v, "compact")->get<bool>();
  if (!e->ok)
    return true;
  const picojson::value* w = Member(v, "row");
  const picojson::value* lines = Member(v, "lines");
  if (!w || !lines || !lines->is<picojson::array>())
    return false;
  mr_row& r = e->row;
  std::memset(&r, 0, sizeof r);
  Copy(r.path, sizeof r.path, e->path);
  Copy(r.file, sizeof r.file, Text(Member(*w, "file")));
  const picojson::value* rec = Member(*w, "recorded");
  r.recorded = rec && rec->is<double>() ? static_cast<int64_t>(rec->get<double>()) : 0;
  r.course = Int(Member(*w, "course"), 0), r.laps = Int(Member(*w, "laps"), 0);
  const int flags = Int(Member(*w, "flags"), 0);
  r.practice = flags & 1, r.out = flags >> 1 & 1, r.dq = flags >> 2 & 1, r.colour_set = flags >> 3 & 1;
  r.unfinished = flags >> 4 & 1;
  const picojson::value* col = Member(*w, "colour");
  r.colour = col && col->is<double>() ? static_cast<u32>(col->get<double>()) : 0;
  Copy(r.venue, sizeof r.venue, Text(Member(*w, "venue")));
  Copy(r.track, sizeof r.track, Text(Member(*w, "track")));
  Copy(r.under, sizeof r.under, Text(Member(*w, "under")));
  Copy(r.racer, sizeof r.racer, Text(Member(*w, "racer")));
  Copy(r.machine, sizeof r.machine, Text(Member(*w, "machine")));
  Copy(r.place, sizeof r.place, Text(Member(*w, "place")));
  Copy(r.of, sizeof r.of, Text(Member(*w, "of")));
  Copy(r.time, sizeof r.time, Text(Member(*w, "time")));
  Copy(r.players, sizeof r.players, Text(Member(*w, "players")));
  r.results = Int(Member(*w, "results"), 0);
  r.length_s = static_cast<u32>(Int(Member(*w, "length"), 0));
  e->results.clear();
  for (const picojson::value& l : lines->get<picojson::array>())
  {
    if (!l.is<picojson::array>() || l.get<picojson::array>().size() != 7)
      return false;
    const picojson::array& a = l.get<picojson::array>();
    mr_result x{};
    Copy(x.place, sizeof x.place, Text(&a[0]));
    Copy(x.name, sizeof x.name, Text(&a[1]));
    Copy(x.machine, sizeof x.machine, Text(&a[2]));
    Copy(x.time, sizeof x.time, Text(&a[3]));
    Copy(x.best, sizeof x.best, Text(&a[4]));
    x.colour = a[5].is<double>() ? static_cast<u32>(a[5].get<double>()) : 1u << 24;
    const int f = a[6].is<double>() ? static_cast<int>(a[6].get<double>()) : 0;
    x.focused = f & 1, x.out = f >> 1 & 1, x.dq = f >> 2 & 1;
    e->results.push_back(x);
  }
  return true;
}
std::unordered_map<std::string, Entry> LoadIndex(const std::string& file)
{
  std::unordered_map<std::string, Entry> known;
  std::error_code ec;
  const std::uintmax_t size = std::filesystem::file_size(file, ec);
  if (ec || size == 0 || size > LARGEST_INDEX)
    return known;
  std::string text;
  if (std::FILE* f = std::fopen(file.c_str(), "rb"))
  {
    text.resize(static_cast<std::size_t>(size));
    text.resize(std::fread(text.data(), 1, text.size(), f));
    std::fclose(f);
  }
  picojson::value root;
  if (!app_json::Parseable(text) || !picojson::parse(root, text).empty() || Int(Member(root, "format"), 0) != FORMAT)
    return known;
  const picojson::value* list = Member(root, "entries");
  if (!list || !list->is<picojson::array>())
    return known;
  for (const picojson::value& v : list->get<picojson::array>())
  {
    Entry e;
    if (RowFrom(v, &e))
      known[e.path] = std::move(e);
  }
  return known;
}
void SaveIndex(const std::string& file, const std::vector<Entry>& entries)
{
  picojson::object root;
  root["format"] = picojson::value(static_cast<double>(FORMAT));
  picojson::array list;
  for (const Entry& e : entries)
    list.push_back(RowJson(e));
  root["entries"] = picojson::value(list);
  const std::string text = picojson::value(root).serialize();
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(file).parent_path(), ec);
  const std::string part = file + ".part";
  if (std::FILE* f = std::fopen(part.c_str(), "wb"))
  {
    const bool whole = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (std::fclose(f) == 0 && whole)
      std::filesystem::rename(part, file, ec);   // (made again next time when it cannot be written)
  }
}

long long UnixOf(std::filesystem::file_time_type t)
{
  return std::chrono::duration_cast<std::chrono::seconds>(
             (t - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now()).time_since_epoch())
      .count();
}

// What a program that stopped on the way left in the folder (formats.md section 1: a recording is written step by
// step, so it stays whole up to where it ends), put right at the first read of a run, here on the list's worker: a
// NAME.fzrp.compact beside its recording (the stop came during the compaction: Host::Aside) is removed, the recording
// being whole; and a recording never made compact (no results: the race never reached its end; or one whose
// compaction was cut short) is compacted now, with the core's own CompactReplay. Only files last written before this
// run began: this run's own recordings, and their compaction on Host::Aside's thread, are never touched.
const std::filesystem::file_time_type s_run_began = std::filesystem::file_time_type::clock::now();
bool BeforeThisRun(const std::filesystem::path& p)
{
  std::error_code ec;
  const std::filesystem::file_time_type t = std::filesystem::last_write_time(p, ec);
  return !ec && t < s_run_began;
}
// the strays: their recordings' paths (to be made compact)
std::vector<std::string> RemoveStrays(const std::string& folder)
{
  std::vector<std::string> cut_short;
  std::error_code ec;
  std::vector<std::filesystem::path> strays;
  for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
  {
    std::string name = reinterpret_cast<const char*>(it->path().filename().u8string().c_str());
    for (char& c : name)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    std::error_code fe;
    if (name.size() > 13 && name.ends_with(".fzrp.compact") && it->is_regular_file(fe) && BeforeThisRun(it->path()))
      strays.push_back(it->path());
  }
  for (const std::filesystem::path& stray : strays)
  {
    std::filesystem::path recording = stray;
    recording.replace_extension();   // (NAME.fzrp)
    std::error_code fe;
    if (std::filesystem::exists(recording, fe))
    {
      std::filesystem::remove(stray, fe);
      std::fprintf(stderr, "replays: %s removed: a compaction cut short (the recording beside it is whole)%s\n",
                   stray.string().c_str(), fe ? ", but it could not be removed" : "");
      cut_short.push_back(recording.string());
    }
    else   // (the recording gone: the compact copy is the whole replay)
    {
      std::filesystem::rename(stray, recording, fe);
      std::fprintf(stderr, "replays: %s has no recording beside it: named %s%s\n", stray.string().c_str(),
                   recording.string().c_str(), fe ? ", but it could not be renamed" : "");
    }
  }
  return cut_short;
}

// a read of the folder: the index's entries for files it knows as they are, the others read
std::shared_ptr<List> Read(const std::string& folder, const std::string& index, bool first)
{
  auto list = std::make_shared<List>();
  list->folder = folder;
  std::error_code ec;
  if (folder.empty() || !std::filesystem::is_directory(folder, ec))
    return list;
  const std::vector<std::string> cut_short = first ? RemoveStrays(folder) : std::vector<std::string>();
  std::unordered_map<std::string, Entry> known = LoadIndex(index);
  std::vector<Entry> entries;
  bool changed = false;
  for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
  {
    const std::filesystem::path& p = it->path();
    std::string ext = p.extension().string();
    for (char& c : ext)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    std::error_code fe;
    if (ext != ".fzrp" || !it->is_regular_file(fe))
      continue;
    const std::string path = p.string();
    const std::uintmax_t length = it->file_size(fe);
    const std::filesystem::file_time_type when = it->last_write_time(fe);
    const long long written = static_cast<long long>(when.time_since_epoch().count());
    if (const auto k = known.find(path); k != known.end() && k->second.length == length && k->second.written == written)
    {
      entries.push_back(std::move(k->second));
      continue;
    }
    Entry e;
    e.path = path, e.length = length, e.written = written;
    ReadFile(path, UnixOf(when), &e);
    entries.push_back(std::move(e));
    changed = true;
  }
  // a run's first read: the recordings a stopped program left as they were recorded are made compact (above)
  for (Entry& e : entries)
  {
    const bool cut = std::find(cut_short.begin(), cut_short.end(), e.path) != cut_short.end();
    if (!first || !e.ok || e.compact || !(e.row.unfinished || cut) || !BeforeThisRun(e.path))
      continue;
    const auto began = std::chrono::steady_clock::now();
    if (!fzgx::net::CompactReplay(e.path))
      continue;
    std::fprintf(stderr, "replays: %s made compact on the list's worker (%s), %.1f ms\n", e.path.c_str(),
                 e.row.unfinished ? "unfinished: the program stopped before the race's end" : "its compaction was cut short",
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
    std::error_code fe;
    const std::filesystem::path p(e.path);
    const std::filesystem::file_time_type when = std::filesystem::last_write_time(p, fe);
    Entry again;
    again.path = e.path, again.length = std::filesystem::file_size(p, fe);
    again.written = static_cast<long long>(when.time_since_epoch().count());
    ReadFile(e.path, UnixOf(when), &again);
    e = std::move(again);
    changed = true;
  }
  changed |= entries.size() != known.size();
  if (changed && !index.empty())
    SaveIndex(index, entries);
  for (Entry& e : entries)
    if (e.ok)
    {
      list->rows.push_back(e.row);
      list->results[e.path] = std::move(e.results);
    }
  std::stable_sort(list->rows.begin(), list->rows.end(), [](const mr_row& a, const mr_row& b) { return a.recorded > b.recorded; });
  return list;
}

// a rename's new name: letters a file name may hold, not empty, at most 100 bytes; "" when it will not do
std::string FileNameOf(const std::string& text)
{
  std::string s;
  for (const char c : text)
    if (static_cast<unsigned char>(c) >= 0x20 && !std::strchr("\\/:*?\"<>|", c))
      s += c;
  const auto a = s.find_first_not_of(' '), b = s.find_last_not_of(". ");
  s = a == std::string::npos || b == std::string::npos || b < a ? std::string() : s.substr(a, b - a + 1);
  return s.size() > 100 ? std::string() : s;
}

void Work()
{
  State& s = S();
  for (;;)
  {
    Job job;
    {
      std::unique_lock<std::mutex> l(s.lock);
      s.wake.wait(l, [&] { return !s.jobs.empty(); });
      job = std::move(s.jobs.front());
      s.jobs.pop_front();
    }
    std::string notice;
    std::error_code ec;
    if (job.act == MR_DELETE)
    {
      const std::filesystem::path p(job.path);
      if (!std::filesystem::remove(p, ec) || ec)
        notice = "Could not delete " + Name(reinterpret_cast<const char*>(p.filename().u8string().c_str()));
      else
        std::fprintf(stderr, "replays: %s deleted\n", job.path.c_str());
    }
    else if (job.act == MR_RENAME)
    {
      const std::filesystem::path p(job.path);
      const std::string name = FileNameOf(job.text);
      const std::filesystem::path to = p.parent_path() /
          std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(name.c_str())) + u8".fzrp");
      if (name.empty())
        notice = "That name cannot be a file's";
      else if (to == p)
        ;
      else if (std::filesystem::exists(to, ec))
        notice = "A replay is already named " + name;
      else
      {
        std::filesystem::rename(p, to, ec);
        if (ec)
          notice = "Could not rename " + Name(reinterpret_cast<const char*>(p.filename().u8string().c_str()));
        else
          std::fprintf(stderr, "replays: %s renamed %s\n", job.path.c_str(), to.string().c_str());
      }
    }
    const auto started = std::chrono::steady_clock::now();
    bool first;
    {
      std::lock_guard<std::mutex> l(s.lock);
      first = !s.read_once;
    }
    std::shared_ptr<List> list = Read(job.folder, job.index, first);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    list->notice = notice;
    std::lock_guard<std::mutex> l(s.lock);
    list->version = ++s.made;
    s.ready = list;
    --s.busy;
    s.read_once = true;
    std::fprintf(stderr, "replays: %zu replays in %s, read in %.1f ms (list %u)%s%s\n", list->rows.size(), job.folder.c_str(), ms,
                 list->version, notice.empty() ? "" : ": ", notice.c_str());
  }
}

void Ask(Job job)
{
  State& s = S();
  std::lock_guard<std::mutex> l(s.lock);
  if (!s.started)
  {
    std::thread(Work).detach();
    s.started = true;
  }
  // a read waiting already covers another read; a delete or a rename reads after itself
  if (job.act == MR_READ && !s.jobs.empty() && s.jobs.back().act == MR_READ)
    return;
  s.jobs.push_back(std::move(job));
  ++s.busy;
  s.wake.notify_one();
}

std::string IndexFile()
{
  // the program's caches (app_paths.h APP_PATH_CACHE: a data folder's cache/, as before)
  const std::string cache = app_path(APP_PATH_CACHE);
  return cache.empty() ? std::string() : (std::filesystem::path(cache) / "replay-index-native.json").string();
}
}  // namespace replays
}  // namespace

// ---- the game's thread's side (app/app_replays.c hands these to the menu) ----
extern "C" void app_replays_act(int act, const char* path, const char* text)
{
  APP_CORE_ENTRY;
  replays::Job job;
  job.act = act;
  job.folder = s_replay_folder;
  job.index = replays::IndexFile();
  job.path = path ? path : "";
  job.text = text ? text : "";
  if (act == MR_READ || act == MR_DELETE || act == MR_RENAME)
    replays::Ask(std::move(job));
}

extern "C" void app_replays_get(menu_replays_view* out)
{
  APP_CORE_ENTRY;
  replays::State& s = replays::S();
  {
    GameLock l(s.lock, "the replay list's lock");
    if (s.ready && (!s.shown || s.ready->version != s.shown->version))
    {
      s.shown = s.ready;
      // the words that hang on today's date: the groups and each row's "when"
      const long long now = static_cast<long long>(std::time(nullptr));
      for (mr_row& r : s.shown->rows)
      {
        int order;
        std::string title;
        replays::Group(r.recorded, now, &order, &title);
        r.group_order = order;
        replays::Copy(r.group, sizeof r.group, title);
        replays::Copy(r.when, sizeof r.when, replays::When(r.recorded, now));
      }
    }
    out->loading = s.busy > 0;
    out->read = s.read_once;
  }
  const replays::List* l = s.shown.get();
  out->version = l ? l->version : 0;
  out->count = l ? static_cast<int>(l->rows.size()) : 0;
  out->rows = l && !l->rows.empty() ? l->rows.data() : nullptr;
  std::snprintf(out->folder, sizeof out->folder, "%s", s_replay_folder.c_str());
  std::snprintf(out->notice, sizeof out->notice, "%s", l ? l->notice.c_str() : "");
}

extern "C" int app_replays_results(const char* path, mr_result* out, int most)
{
  APP_CORE_ENTRY;
  const replays::List* l = replays::S().shown.get();
  if (!l || !path)
    return 0;
  const auto it = l->results.find(path);
  if (it == l->results.end())
    return 0;
  const int n = std::min<int>(most, static_cast<int>(it->second.size()));
  for (int i = 0; i < n; ++i)
    out[i] = it->second[static_cast<std::size_t>(i)];
  return n;
}
