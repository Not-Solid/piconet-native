// The Quick Play link's host (net_lobby.h): the network thread and the lobby session joined on the frame thread, and
// the lobby written to the log as it changes. A new session for each link the thread opens (a drop ends a session:
// its Dropped words, then the next link's hello). A match start is held for the game (app_lobby_race_match), which
// takes it at its next title request (app_direct.c); while it races, its status board's snapshot goes to the
// coordinator as the launcher sends it (AppState.StartRace: raceReport at most every 100 ms), and its end as RaceOver.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "net_lobby.h"
// app_launch.c: one of our handlers for the program's end (app_launch.h app_at_end: atexit's and at_quick_exit's; Windows as before).
// Weak: a tool that links this file without the program's app_launch.c (lobby_probe) registers with atexit alone
#if defined(_WIN32)
#define APP_AT_END std::atexit
#else
extern "C" __attribute__((weak)) void app_at_end(void (*fn)(void));
#define APP_AT_END(fn) (app_at_end != nullptr ? app_at_end(fn) : (void)std::atexit(fn))
#endif

#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <climits>
#include <cstring>
#include <fstream>
#include <iterator>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <optional>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <unistd.h>
#endif

#include <curl/curl.h>

#include "../app/app_version.h"
#include "../menu/menu_online.h"
#include "custom_rules.h"
#include "mode_words.g.h"
#include "emblem_files.h"
#include "host_mode_file.h"
#include "lobby_checks.h"
#include "lobby_session.h"
#include "lobby_numbers.h"
#include "quick_when.h"
#include "net_thread.h"
#include "tv_feed.h"
#include "tv_state.h"

// app/app_sha1.c compiled once more as the lobby's own (fastbuild.py net_units): the program's app_sha1.o is winabi's
// on Windows, the SysV build's convention, which this plain C++ must not call
extern "C" void net_sha1_hex(const void* data, std::uint64_t size, char hex[41]);

namespace fzgx::net
{
namespace
{
// The release line of the native program (app_version.h APP_LINE; M8: the stack is to accept it) and the mode words'
// level it runs: the protocol's newest rule set, the one the core's interpreter runs (mode_words.g.h; the server sits
// a member out of a mode of a newer one)
constexpr const char* kLine = APP_LINE;
constexpr int kModesApi = modes::API;

std::string HostOf(const std::string& url)
{
  std::size_t a = url.find("://");
  a = a == std::string::npos ? 0 : a + 3;
  std::size_t b = url.find_first_of(":/", a);
  return url.substr(a, b == std::string::npos ? std::string::npos : b - a);
}

// The native build as a launcher names a build (Hello.Build: image/module/runner, three SHA-1s): the native program
// is all three at once, so each is the program file's own SHA-1. Empty when the file cannot be read.
std::string OwnBuild()
{
  char path[4096] = {};
#if defined(_WIN32)
  if (!GetModuleFileNameA(nullptr, path, sizeof path - 1))
    return {};
#else
  const ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
  if (n <= 0)
    return {};
  path[n] = 0;
#endif
  FILE* f = std::fopen(path, "rb");
  if (!f)
    return {};
  std::vector<unsigned char> bytes;
  unsigned char buf[1 << 16];
  std::size_t got;
  while ((got = std::fread(buf, 1, sizeof buf, f)) > 0)
    bytes.insert(bytes.end(), buf, buf + got);
  std::fclose(f);
  char hex[41];
  net_sha1_hex(bytes.data(), bytes.size(), hex);
  const std::string h(hex, 40);
  return h + "/" + h + "/" + h;
}

// StatPack.FromWire for the session (SessionConfig.packJudge): the race's own reader of a match start's pack
// (app_lobby_pack_judge: app_core_pack_refusal), its reason worded for the player's line (its first letter capital)
std::optional<std::string> PackJudge(const lobby::StatPackWire& pack)
{
  json_wire::Out o;
  lobby::Put(o, pack);
  char why[256] = "";
  if (!app_lobby_pack_judge || !app_lobby_pack_judge(o.text.c_str(), why, sizeof why))
  {
    std::fprintf(stderr, "lobby: the stat pack %s (%.8s) is taken%s\n", pack.name.c_str(), pack.fingerprint.c_str(),
                 app_lobby_pack_judge ? "" : " (no judge)");
    return std::nullopt;
  }
  std::fprintf(stderr, "lobby: the stat pack %s (%.8s) is not taken: %s\n", pack.name.c_str(), pack.fingerprint.c_str(), why);
  std::string text = why[0] ? why : "it is not a stat pack";
  text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
  return text;
}

const char* KindName(Effect::Kind k)
{
  switch (k)
  {
  case Effect::Kind::Send: return "send";
  case Effect::Kind::Close: return "close";
  case Effect::Kind::MeasureRelays: return "measure relays";
  case Effect::Kind::StartRace: return "race start";
  case Effect::Kind::SentHome: return "sent home";
  case Effect::Kind::Dropped: return "dropped";
  case Effect::Kind::Desynced: return "desynced";
  case Effect::Kind::Requeued: return "requeued";
  case Effect::Kind::MachineChosen: return "machine chosen";
  case Effect::Kind::Refused: return "refused";
  case Effect::Kind::NewerBuildHinted: return "newer build hinted";
  case Effect::Kind::Notice: return "notice";
  case Effect::Kind::NoticesReplayed: return "notices replayed";
  case Effect::Kind::PackRefused: return "stat pack not taken";
  }
  return "?";
}

std::string Join(const std::vector<std::int32_t>& v)
{
  std::string s;
  for (std::size_t i = 0; i < v.size(); ++i)
    s += (i ? "," : "") + std::to_string(v[i]);
  return s;
}

// The coordinator's public status for the Online pages (Launcher.Core ServerStatusFeed): GET /api/status on the
// health check's host (ServerHealth.HealthUri: ws -> http, wss -> https, the same host and port), asked now and then
// every Interval (5 s) while Watching, never otherwise; an ask waits Timeout (4 s) at most and reads no more than a
// coordinator's longest message. Its own thread (a blocking curl easy transfer), so the frame thread never waits: it
// takes the last answer when it likes (Take). An answer is checked (CheckedStatus) before anything of it is kept.
class StatusFeed
{
public:
  ~StatusFeed() { Stop(); }
  void Start(const std::string& coordinator, const std::string& caBundle)
  {
    url_ = StatusUri(coordinator);
    ca_ = caBundle;
    if (url_.empty() || thread_.joinable())
      return;
    thread_ = std::thread([this] { Run(); });
  }
  void Stop()
  {
    {
      std::lock_guard<std::mutex> g(lock_);
      stop_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable())
      thread_.join();
  }
  void Watch(bool on)
  {
    {
      std::lock_guard<std::mutex> g(lock_);
      if (on && !watching_)
        askNow_ = true;   // (a page that opens asks at once)
      watching_ = on;
    }
    wake_.notify_all();
  }
  // the newest answer since the last Take (true), and whether the last ask failed
  bool Take(lobby::ServiceStatus& out, bool& failed)
  {
    std::lock_guard<std::mutex> g(lock_);
    failed = failed_;
    if (!fresh_)
      return false;
    fresh_ = false;
    out = latest_;
    return true;
  }
  static std::string StatusUri(const std::string& coordinator)
  {
    const std::size_t a = coordinator.find("://");
    if (a == std::string::npos)
      return {};
    const std::string scheme = coordinator.substr(0, a);
    const std::string http = scheme == "wss" || scheme == "https" ? "https" : scheme == "ws" || scheme == "http" ? "http" : "";
    if (http.empty())
      return {};
    const std::size_t b = coordinator.find('/', a + 3);
    return http + "://" + coordinator.substr(a + 3, b == std::string::npos ? std::string::npos : b - a - 3) + "/api/status";
  }

private:
  static std::size_t Write(char* p, std::size_t size, std::size_t n, void* user)
  {
    auto* body = static_cast<std::string*>(user);
    if (body->size() + size * n > kMaxMessageBytes)
      return 0;   // a longer answer is no answer (ServerStatusFeed's MaxResponseContentBufferSize)
    body->append(p, size * n);
    return size * n;
  }
  void Run()
  {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    auto next = std::chrono::steady_clock::now();
    for (;;)
    {
      {
        std::unique_lock<std::mutex> g(lock_);
        wake_.wait_until(g, next, [&] { return stop_ || askNow_; });
        if (stop_)
          break;
        const bool ask = watching_ && (askNow_ || std::chrono::steady_clock::now() >= next);
        askNow_ = false;
        if (!ask)
        {
          next = std::chrono::steady_clock::now() + std::chrono::seconds(5);
          continue;
        }
      }
      std::string body;
      bool ok = false;
      if (CURL* c = curl_easy_init())
      {
        curl_easy_setopt(c, CURLOPT_URL, url_.c_str());
        curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 4000L);
        curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(c, CURLOPT_USERAGENT, "piconet-native");
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, &StatusFeed::Write);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &body);
        if (!ca_.empty())
          curl_easy_setopt(c, CURLOPT_CAINFO, ca_.c_str());
        curl_easy_setopt(c, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT));
        long code = 0;
        ok = curl_easy_perform(c) == CURLE_OK && curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code) == CURLE_OK &&
             code >= 200 && code < 300;
        curl_easy_cleanup(c);
      }
      auto status = ok ? CheckedStatus(body) : std::nullopt;
      {
        std::lock_guard<std::mutex> g(lock_);
        failed_ = !status;
        if (status)
          latest_ = std::move(*status), fresh_ = true;
      }
      next = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    }
  }
  std::string url_, ca_;
  std::thread thread_;
  std::mutex lock_;
  std::condition_variable wake_;
  bool stop_ = false, watching_ = false, askNow_ = false, fresh_ = false, failed_ = false;
  lobby::ServiceStatus latest_;
};

void Copy(char* to, std::size_t n, const std::string& from)
{
  // (cut at a character's start: never half a UTF-8 sequence)
  std::size_t k = std::min(from.size(), n - 1);
  while (k > 0 && k < from.size() && (static_cast<unsigned char>(from[k]) & 0xC0) == 0x80)
    --k;
  std::memcpy(to, from.data(), k);
  to[k] = 0;
}

// a course as players know it ("Lightning: Half Pipe", "Story: High-Stakes Jumps", "Course N"): custom_rules.h's
using rules::CourseName;

// a race's rules as the screens' lines (mo_rule_line), at most MO_RULE_LINES
void PutLines(mo_rule_line* out, std::int32_t& n, const std::vector<rules::RuleLine>& lines)
{
  n = 0;
  for (const auto& l : lines)
    if (n < MO_RULE_LINES)
    {
      mo_rule_line& o = out[n++];
      Copy(o.label, sizeof o.label, l.label);
      Copy(o.value, sizeof o.value, l.value);
      o.moved = l.moved;
    }
}

// a vote's option as the screens show it (the launcher's CourseOption: Venue, Track, Laps, Badge, About)
void PutOption(mo_option& o, int course, const lobby::VoteCard* card)
{
  o.course = course;
  if (course == -1 /* CourseVote.RandomCourse */)
    Copy(o.venue, sizeof o.venue, ""), Copy(o.track, sizeof o.track, "Any venue");
  else
  {
    const std::string n = CourseName(course);
    const auto c = n.find(": ");
    Copy(o.venue, sizeof o.venue, c == std::string::npos ? std::string() : n.substr(0, c));
    Copy(o.track, sizeof o.track, c == std::string::npos ? n : n.substr(c + 2));
  }
  o.laps = card && card->laps ? *card->laps : -1;
  Copy(o.badge, sizeof o.badge, card && card->badge ? *card->badge : std::string());
  Copy(o.about, sizeof o.about, card && card->about ? *card->about : std::string());   // (every card's, as sent)
  o.nrules = 0;
  if (card && card->rules)
    for (const auto& r : *card->rules)
      if (o.nrules < static_cast<std::int32_t>(sizeof o.rules / sizeof o.rules[0]))
        Copy(o.rules[o.nrules++], sizeof o.rules[0], r);
  Copy(o.mode, sizeof o.mode, card ? card->mode : std::string());   // the lobby page D2's detail (menu_vote.c)
  // the card's rules as lines (custom_rules.h Lines: the essentials, then what moved)
  o.quick_play = card && card->moved ? (card->moved->empty() ? 1 : 0) : -1;
  o.nline = 0;
  if (card)
    PutLines(o.line, o.nline, rules::Lines(rules::SetOf(*card)));
}

int StageOf(const std::string& stage)
{
  return stage == "racing" ? MO_RACING : stage == "starting" ? MO_STARTING : stage == "choosing" ? MO_CHOOSING : MO_GATHERING;
}

// ---- custom lobbies' rows for the screens (menu_online.h mo_rule_row, mo_custom_lobby)

// a rules row (custom_rules.h Row) as the menu reads it
void PutRow(mo_rule_row& o, const rules::Row& r)
{
  using K = rules::RowKind;
  Copy(o.label, sizeof o.label, r.label);
  Copy(o.value, sizeof o.value, r.Shown());
  Copy(o.note, sizeof o.note, r.note);
  auto names = [&]() {
    o.count = static_cast<std::int32_t>(r.options.size());
    o.chosen = r.selected;
    for (std::size_t i = 0; i < r.options.size() && i < MO_ROW_NAMES; ++i)
      Copy(o.names[i], sizeof o.names[i], r.options[i]);
    o.first = r.selected <= 0, o.last = r.selected >= o.count - 1;
  };
  auto number = [&]() {
    o.kind = MO_ROW_STEPPER;
    o.minimum = r.minimum, o.maximum = r.maximum, o.step = std::max(1, r.step), o.number = r.number;
    Copy(o.unit, sizeof o.unit, r.unit);
  };
  switch (r.kind)
  {
  case K::Value: o.kind = MO_ROW_VALUE, o.marked = r.marked; break;
  case K::Text:
    o.kind = MO_ROW_TEXT;
    Copy(o.text, sizeof o.text, r.text);
    Copy(o.hint, sizeof o.hint, r.hint);
    o.most = r.most, o.secret = r.secret;
    break;
  case K::Switch: o.kind = MO_ROW_SWITCH, o.on = r.on, o.first = !r.on, o.last = r.on; break;
  case K::Choice:
  case K::Segmented:
  case K::Pack: o.kind = MO_ROW_CHOICE; names(); break;
  case K::Mode:
    o.kind = MO_ROW_MODE;
    names();
    if (r.note.empty() && r.selected >= 0 && r.selected < static_cast<int>(r.abouts.size()))
      Copy(o.note, sizeof o.note, r.abouts[r.selected]);
    break;
  case K::Stepper:
  case K::Slider:
    number();
    o.first = r.number <= r.minimum, o.last = r.number >= r.maximum;
    break;
  case K::Laps:   // (1..maximum, Unlimited below the least)
    number();
    o.minimum = 1, o.step = 1;
    Copy(o.named, sizeof o.named, "Unlimited");
    o.is_named = r.unlimited;
    o.first = r.unlimited, o.last = !r.unlimited && r.number >= r.maximum;
    break;
  case K::NamedNumber:   // (its name above the most, as the mode keeps it)
    number();
    Copy(o.named, sizeof o.named, r.named);
    o.is_named = r.isNamed;
    o.first = !r.isNamed && r.number <= r.minimum, o.last = r.isNamed;
    break;
  case K::Range:
    o.kind = MO_ROW_RANGE;
    o.minimum = r.minimum, o.maximum = r.maximum, o.low = r.low, o.high = r.high;
    o.first = r.low <= r.minimum, o.last = r.high >= r.maximum;
    break;
  case K::Course:
    o.kind = MO_ROW_COURSE;
    names();
    o.course = r.course;
    for (int c : r.offered)
      if (o.ncourse < MO_ROW_COURSES)
        o.courses[o.ncourse++] = c;
    break;
  }
}

// a row stepped (MO_ACT_RULE_STEP: -1 / +1; 0 the next, round to the first; MO_STEP_PREV the one before, round to the
// last: menu_setrow.h's rule, a stepper's fresh press at an end goes round); a name past its end (menu_online.h)
void StepRow(rules::Row& r, int end, int step)
{
  using K = rules::RowKind;
  const int n = static_cast<int>(r.options.size());
  const int by = std::max(1, r.step);
  if (step == MO_STEP_PREV)
  {
    switch (r.kind)
    {
    case K::Switch: r.on = !r.on; return;
    case K::Choice:
    case K::Segmented:
    case K::Pack:
    case K::Mode:
    case K::Course:
      if (n > 0)
        r.SetSelected((r.selected + n - 1) % n);
      return;
    case K::Stepper:
    case K::Slider: r.SetNumber(r.number <= r.minimum ? r.maximum : r.number - by); return;
    case K::Laps:   // (Unlimited is the first, below 1: round to the most)
      if (r.unlimited)
        r.SetUnlimited(false), r.SetNumber(r.maximum);
      else
        StepRow(r, end, -1);
      return;
    case K::NamedNumber:   // (the name past the most is the last)
      if (!r.isNamed && r.number <= r.minimum)
        r.SetNamed(true);
      else
        StepRow(r, end, -1);
      return;
    default: return;
    }
  }
  switch (r.kind)
  {
  case K::Switch: r.on = step > 0 ? true : step < 0 ? false : !r.on; break;
  case K::Choice:
  case K::Segmented:
  case K::Pack:
  case K::Mode:
  case K::Course:
    if (n > 0)
      r.SetSelected(step == 0 ? (r.selected + 1) % n : std::clamp(r.selected + step, 0, n - 1));
    break;
  case K::Stepper:
  case K::Slider:
    r.SetNumber(step == 0 ? (r.number + by > r.maximum ? r.minimum : r.number + by) : r.number + step * by);
    break;
  case K::Laps:
    if (r.unlimited)
    {
      if (step >= 0)
        r.SetUnlimited(false), r.SetNumber(1);
    }
    else if ((step < 0 && r.number <= 1) || (step == 0 && r.number >= r.maximum))
      r.SetUnlimited(true);
    else
      r.SetNumber(r.number + (step == 0 ? 1 : step));
    break;
  case K::NamedNumber:
    if (r.isNamed)
    {
      if (step < 0)
        r.SetNamed(false), r.SetNumber(r.maximum);
      else if (step == 0)
        r.SetNamed(false), r.SetNumber(r.minimum);
    }
    else if (step >= 0 && r.number + by > r.maximum)
      r.SetNamed(true);
    else
      r.SetNumber(r.number + (step == 0 ? 1 : step) * by);
    break;
  case K::Range:
    if (step != 0)
      end ? r.SetHigh(r.high + step) : r.SetLow(r.low + step);
    break;
  default: break;
  }
}

// a row set (MO_ACT_RULE_SET): a choice's index, a number, a switch 0/1, a range's end; -1 a name, Laps' 0 Unlimited
void SetRow(rules::Row& r, int end, int v)
{
  using K = rules::RowKind;
  switch (r.kind)
  {
  case K::Switch: r.on = v != 0; break;
  case K::Choice:
  case K::Segmented:
  case K::Pack:
  case K::Mode:
  case K::Course: r.SetSelected(v); break;
  case K::Stepper:
  case K::Slider: r.SetNumber(v); break;
  case K::Laps:
    r.SetUnlimited(v == 0);
    if (v != 0)
      r.SetNumber(v);
    break;
  case K::NamedNumber:
    r.SetNamed(v < 0);
    if (v >= 0)
      r.SetNumber(v);
    break;
  case K::Range: end ? r.SetHigh(v) : r.SetLow(v); break;
  default: break;
  }
}

// a lobby's rules as the wire has them (the log's echo)
std::string RulesWire(const lobby::LobbyRules& r)
{
  lobby::SetLobbyRules m;
  m.rules = r;
  if (m.rules.modeFile)   // (a host's own mode file: its size and its first line in the log, not its text whole)
  {
    const auto& t = *m.rules.modeFile;
    m.rules.modeFile = "(" + std::to_string(t.size()) + " bytes: " + t.substr(0, std::min(t.find('\n'), std::size_t{60})) + ")";
  }
  const std::string t = lobby::Encode(m);
  const auto at = t.find("\"rules\":");
  return at == std::string::npos ? t : t.substr(at + 8, t.size() - at - 9);
}

// "3 lobbies", "1 lobby", "No lobbies": the Online page's CUSTOM LOBBIES value
std::string LobbiesWord(std::size_t n)
{
  return n == 0 ? "No lobbies" : n == 1 ? "1 lobby" : std::to_string(n) + " lobbies";
}

// a word of a script's (case aside)
bool Same(const std::string& a, const std::string& b)
{
  if (a.size() != b.size())
    return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
      return false;
  return true;
}

// a script line's words: spaces apart, "..." keeps spaces (KEY="a b" too)
std::vector<std::string> Words(const std::string& line)
{
  std::vector<std::string> out;
  std::string w;
  bool quoted = false, any = false;
  for (char c : line)
  {
    if (c == '"')
      quoted = !quoted, any = true;
    else if (c == ' ' && !quoted)
    {
      if (any)
        out.push_back(w);
      w.clear(), any = false;
    }
    else
      w += c, any = true;
  }
  if (any)
    out.push_back(w);
  return out;
}

// a live race's laps now: what its report says (RaceSnapshot.laps: a mode's race.laps, from a game of 0.7.60 on), else
// `laps`, the match's (a server that passes no report's laps on, an older game's report)
int LiveLaps(const lobby::RaceSnapshot& live, int laps)
{
  return live.laps && *live.laps >= 1 && *live.laps <= 99 ? *live.laps : laps;
}

// the leader's lap of a live race (StatusText.Lap: 1 first, at most the laps), 0 when none reported
int LeaderLap(const lobby::RaceSnapshot& live, int laps)
{
  const lobby::RacerLive* best = nullptr;
  for (const auto& r : live.racers)
    if (r.state != "out" && (!best || (r.place > 0 && (best->place <= 0 || r.place < best->place))))
      best = &r;
  return best ? std::min(best->lap + 1, laps > 0 ? laps : best->lap + 1) : 0;
}

// a relay's region in words (the managed relays' codes: deploy/fly coordinator.toml --managed-relays); another code as
// the server says it
const char* RegionWords(const std::string& code)
{
  static const char* const kWords[][2] = {{"iad", "US East"}, {"ord", "US Central"}, {"lax", "US West"}, {"sjc", "US West"},
                                          {"fra", "Europe"},
                                          {"lhr", "UK"}, {"nrt", "Japan"}, {"sin", "Singapore"}, {"syd", "Australia"},
                                          {"gru", "South America"}};
  for (const auto& w : kWords)
    if (code == w[0])
      return w[1];
  return code.c_str();
}

// the Quick Play page's facts of a racing lobby (lobby-screens-data.md: the leader by live places, its name from the
// race's players in seat order, a seat past them a CPU; the knocked out; the relay's region): blank without live data
void QuickPageFacts(mo_lobby& o, const lobby::RaceView& r)
{
  std::snprintf(o.region, sizeof o.region, "%s", RegionWords(r.region));
  if (!r.live)
    return;
  const lobby::RacerLive* best = nullptr;
  int out = 0;
  for (const auto& x : r.live->racers)
  {
    out += x.state == "out";
    if (x.state != "out" && x.place > 0 && (!best || x.place < best->place))
      best = &x;
  }
  o.knocked = out;
  if (best)
  {
    // the seats: the race's players first, then its CPUs. The public status lists no race's players (the server's
    // StatusPage.Public: their names are the dashboard's), so their count is the seats less the CPUs: a player's seat
    // is named by the race's leader the server names (RaceView.leader, its display name when a player leads), else by
    // the list where it is there, else not at all (never "CPU", never another's name); a CPU's by its machine
    // (RaceView.cpuMachines; none: "CPU")
    int seats = 0;
    for (const auto& x : r.live->racers)
      seats = std::max(seats, x.seat + 1);
    const std::size_t seat = static_cast<std::size_t>(std::max(best->seat, 0));
    const std::size_t players = !r.players.empty() ? r.players.size() : static_cast<std::size_t>(std::max(seats - r.cpuRacers, 0));
    if (seat < players)
      std::snprintf(o.leader, sizeof o.leader, "%s",
                    r.leader ? r.leader->c_str() : seat < r.players.size() ? r.players[seat].name.c_str() : "");
    else
    {
      std::snprintf(o.leader, sizeof o.leader, "CPU");
      if (r.cpuMachines && seat - players < r.cpuMachines->size())
        o.leader_machine = (*r.cpuMachines)[seat - players];   // (named by its machine's pilot on the page)
    }
    o.leader_ms = best->totalMs;
  }
}

// YOU RACE IN and the vote's seconds (quick_when.cpp), and the race's mode, badge and stat pack
void QuickPageWhen(mo_lobby& o, const lobby::LobbyView& l, const lobby::ServiceStatus& s, const lobby::RaceView* r,
                   std::int64_t age, bool ends, std::int64_t overFor)
{
  quick::When(o, l, s, r, age, ends, overFor);
  if (r)
  {
    Copy(o.mode, sizeof o.mode, r->mode.value_or(""));
    Copy(o.badge, sizeof o.badge, r->badge.value_or(""));
    Copy(o.pack, sizeof o.pack, r->pack.value_or(""));
  }
}

struct UiLine
{
  std::string name, text, id;   // id: the sender's player id (the chat box's mute, by id)
  bool own = false, notice = false;
  std::uint32_t order = 0;      // its arrival among both channels' lines (the chat box's one log keeps this order)
};

// ---- the emblems' pictures (README.md "Emblems, four slots") ----
// A racer's emblems travel as placements and pictures' names (lobby::EmblemSlot); a picture (the game's 64 x 64
// RGB5A3, 8192 bytes) is named by the SHA-256 of its bytes, comes once from the server by name, and is taken only
// when its own bytes give that name. Host memory only.
using Picture = std::array<std::uint8_t, 8192>;

#if !defined(_WIN32)
extern "C" int mbedtls_sha256(const unsigned char* input, std::size_t ilen, unsigned char* output, int is224);
#endif
// SHA-256 as lowercase hex: the system's on Windows (BCrypt), mbed TLS's on Linux (the link's own TLS library), as
// disc_sha256.c; "" when the platform's hash failed
std::string Sha256Hex(const std::uint8_t* data, std::size_t size)
{
  unsigned char out[32];
#if defined(_WIN32)
  if (!BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(data), static_cast<ULONG>(size), out, 32)))
    return {};
#else
  if (mbedtls_sha256(data, size, out, 0) != 0)
    return {};
#endif
  static const char kHex[] = "0123456789abcdef";
  std::string hex(64, '0');
  for (int i = 0; i < 32; ++i)
    hex[2 * i] = kHex[out[i] >> 4], hex[2 * i + 1] = kHex[out[i] & 15];
  return hex;
}

constexpr char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
// a picture's base64 (10924 characters, as Online.Protocol Emblems)
std::string PictureText(const Picture& p)
{
  std::string t;
  t.reserve(10924);
  for (std::size_t i = 0; i < p.size(); i += 3)
  {
    const std::uint32_t a = p[i], b = i + 1 < p.size() ? p[i + 1] : 0, c = i + 2 < p.size() ? p[i + 2] : 0;
    const std::uint32_t v = (a << 16) | (b << 8) | c;
    t += kB64[v >> 18], t += kB64[(v >> 12) & 63];
    t += i + 1 < p.size() ? kB64[(v >> 6) & 63] : '=';
    t += i + 2 < p.size() ? kB64[v & 63] : '=';
  }
  return t;
}
// the picture of a text IsEmblemPicture took (one picture's base64)
Picture PictureOfText(const std::string& t)
{
  static const auto kValue = [] {
    std::array<std::uint8_t, 256> v{};
    for (int i = 0; i < 64; ++i)
      v[static_cast<unsigned char>(kB64[i])] = static_cast<std::uint8_t>(i);
    return v;
  }();
  Picture p{};
  std::size_t n = 0;
  for (std::size_t i = 0; i + 3 < t.size() && n < p.size(); i += 4)
  {
    const std::uint32_t v = (std::uint32_t(kValue[static_cast<unsigned char>(t[i])]) << 18) |
                            (std::uint32_t(kValue[static_cast<unsigned char>(t[i + 1])]) << 12) |
                            (std::uint32_t(kValue[static_cast<unsigned char>(t[i + 2])]) << 6) |
                            std::uint32_t(kValue[static_cast<unsigned char>(t[i + 3])]);
    p[n++] = static_cast<std::uint8_t>(v >> 16);
    if (n < p.size())
      p[n++] = static_cast<std::uint8_t>(v >> 8);
    if (n < p.size())
      p[n++] = static_cast<std::uint8_t>(v);
  }
  return p;
}

// the racer's own emblems (app_lobby_set_emblems): the slots as the link sends them, their pictures by name
std::vector<lobby::EmblemSlot> g_emblems;
std::map<std::string, Picture> g_emblemPictures;
// the player's avatar (menu_online_avatar_set, MO_ACT_AVATAR; net/README.md "The lobby screens' last facts"): its
// picture's name ("" none) and, when the menu found it among the emblems the player keeps, its picture (sent when the
// server asks for it: emblemsWanted, as the machine's emblems' are)
std::string g_avatar;
std::optional<Picture> g_avatarPicture;

// an emblem's key for the screens (menu_online.h mo_player.emblem): FNV-1a of its text, never 0
std::uint32_t EmblemKey(const std::string& t)
{
  std::uint32_t h = 2166136261u;
  for (unsigned char c : t)
    h = (h ^ c) * 16777619u;
  return h | 1u;
}

// Piconet TV (app/app_tv.h, app_lobby_set_tv): the broadcast key (never logged), the state file, the names switch
struct TvConfig
{
  bool on = false;
  std::string key, statePath;
  bool names = true;
};
TvConfig g_tv;

// the wall clock's Unix ms (the overlay's times): the host's own clock (NetNowMs) is monotonic, not the calendar's
std::int64_t UnixNowMs()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
const char* const kTvMachines[41] = {
    "Red Gazelle", "White Cat", "Golden Fox", "Iron Tiger", "Fire Stingray", "Wild Goose", "Blue Falcon", "Deep Claw",
    "Great Star", "Little Wyvern", "Mad Wolf", "Super Piranha", "Death Anchor", "Astro Robin", "Big Fang", "Sonic Phantom",
    "Green Panther", "Hyper Speeder", "Space Angler", "King Meteor", "Queen Meteor", "Twin Noritta", "Night Thunder",
    "Wild Boar", "Blood Hawk", "Wonder Wasp", "Mighty Typhoon", "Mighty Hurricane", "Crazy Bear", "Black Bull",
    "Dark Schneider", "Fat Shark", "Cosmic Dolphin", "Pink Spider", "Magic Seagull", "Silver Rat", "Spark Moon",
    "Bunny Flash", "Groovy Taxi", "Rolling Turtle", "Rainbow Phoenix"};

struct Host
{
  NetThread net;
  StatusFeed feed;
  // the screens' copy of what the server says (menu_online.h): the last status, the chat's lines by channel
  lobby::ServiceStatus served;   // (the server's status)
  bool statusOk = false, statusFailed = false;
  std::int64_t statusAt = 0;   // when the last status came (NetNowMs): the Quick Play page's times count down from it
  std::deque<UiLine> ui[2];
  std::uint32_t uiCount[2] = {0, 0};
  std::uint32_t uiOrder = 0;   // lines of both channels so far (UiLine.order)
  // the emblems the screens can show: a player's from their seat of a match (the lobby's race, or a start), by id;
  // the pictures by key (menu_online_emblem)
  std::map<std::string, std::string> seatEmblem;
  std::map<std::uint32_t, std::string> emblemText;
  // a player's emblem for the screens' one picture: the first of their machine's emblems whose picture is here
  // (`slots`: the lobby's or their seat's), else the single picture a game from before sent with their seat
  std::uint32_t Emblem(const std::string& id, const std::optional<std::vector<lobby::EmblemSlot>>& slots)
  {
    if (slots)
      for (const auto& s : *slots)
        if (PictureOf(s.picture))
        {
          const std::uint32_t k = EmblemKey(s.picture);
          if (keyName.size() > 512)
            keyName.clear();
          keyName.emplace(k, s.picture);
          return k;
        }
    const std::string* t = nullptr;
    if (const auto it = seatEmblem.find(id); it != seatEmblem.end())
      t = &it->second;
    if (!t)
      return 0;
    const std::uint32_t k = EmblemKey(*t);
    if (emblemText.size() > 128)
      emblemText.clear();
    emblemText.emplace(k, *t);
    return k;
  }
  void SeatEmblems(const std::vector<lobby::SeatSetup>& seats)
  {
    if (seatEmblem.size() > 256)
      seatEmblem.clear();
    for (const auto& st : seats)
      if (st.playerId && st.emblem)
        seatEmblem[*st.playerId] = *st.emblem;
  }

  // ---- the emblems' pictures by name: the ones this server sent (each asked for, and its bytes giving its name),
  // the oldest dropped past kMostPictures; the racer's own are g_emblemPictures. Named by their bytes, so kept across
  // links; what was asked of the server is that link's alone (Opened)
  static constexpr std::size_t kMostPictures = 480;      // (four races' seats of four: 4 MB)
  static constexpr std::size_t kAskAtOnce = 16;          // (the server answers 16 names an ask: Coordinator.EmblemAskMost)
  static constexpr std::int64_t kAskAgainMs = 10000;
  std::map<std::string, Picture> pictures;
  std::deque<std::string> pictureOrder;
  std::map<std::string, std::int64_t> asked;   // asked of this link's server: when
  std::map<std::uint32_t, std::string> keyName;   // the screens' keys of pictures by name
  std::vector<std::optional<std::vector<lobby::EmblemSlot>>> startEmblems;   // the last match start's seats'
  std::string saidEmblems;
  std::pair<std::size_t, std::size_t> avatarsSeen{0, 0};   // (the avatars' log line: seen, pictures here)
  // ---- hide, report and the disk cache (net/README.md "Emblems: hide, report, the disk cache") ----
  std::unique_ptr<EmblemFiles> files;              // the cache and the hide list (their worker)
  std::map<std::string, int> fromDisk;             // the cache asked: 1 on its way, 2 not there (the server is asked)
  std::map<int, std::string> startSeatPlayer;      // the last match start's seats' players (seat -> id)
  std::uint32_t hiddenSeats = 0;                   // the race's seats whose player's emblems are hidden (bit per seat)
  bool askOff = std::getenv("PICONET_TEST_EMBLEM_NO_ASK") != nullptr;   // a test's: the server never asked for a picture
  std::string emblemNote;                          // the view's emblem_note
  std::int32_t emblemNotes = 0;
  std::map<std::string, std::string> reportsOut;   // reports sent and not answered: id -> name
  void Note(const std::string& n)
  {
    emblemNote = n, ++emblemNotes;
    Say("emblems: " + n);
  }
  // a member of the lobby (or a seat of its race) by id: their tag, name and the pictures their emblems name
  bool PlayerOf(const std::string& id, std::string* tag, std::string* name, std::vector<std::string>* pictures) const
  {
    if (!session || !session->Lobby() || id.empty())
      return false;
    const lobby::LobbyState* lo = &*session->Lobby();
    for (const auto& p : lo->players)
      if (p.id == id)
      {
        *tag = p.tag.value_or(""), *name = p.name;
        if (pictures && p.emblems)
          for (const auto& e : *p.emblems)
            pictures->push_back(e.picture);
        if (pictures && lo->race)
          for (const auto& st : lo->race->seats)
            if (st.playerId && *st.playerId == id && st.emblems)
              for (const auto& e : *st.emblems)
                if (std::find(pictures->begin(), pictures->end(), e.picture) == pictures->end())
                  pictures->push_back(e.picture);
        return true;
      }
    return false;
  }
  bool HiddenId(const std::string& id) const
  {
    std::string tag, name;
    return files && PlayerOf(id, &tag, &name, nullptr) && files->Hidden(tag);
  }
  void HideAct(const std::string& arg)
  {
    const auto sp = arg.find(' ');
    const std::string id = arg.substr(0, sp);
    const bool hide = sp == std::string::npos || arg.substr(sp + 1) != "0";
    std::string tag, name;
    if (!files || !PlayerOf(id, &tag, &name, nullptr) || tag.empty())
    {
      Say("emblems: hide " + id + ": no such player with a tag");
      return;
    }
    files->Hide(tag, name, hide);
    Say("emblems: " + name + " #" + tag + (hide ? " hidden" : " shown again") + " (" + std::to_string(files->HiddenCount()) +
        " hidden)");
  }
  void ReportAct(const std::string& id)
  {
    std::string tag, name;
    std::vector<std::string> pictures;
    if (!files || !PlayerOf(id, &tag, &name, &pictures))
      return Note("Not sent: the player left");
    if (session->PlayerId() && id == *session->PlayerId())
      return;
    files->Hide(tag, name, true);   // (a report hides them too)
    if (!session->EmblemReports())
      return Note("Not sent: this server takes no reports");
    lobby::EmblemReport r;
    r.playerId = id;
    if (pictures.size() > 4)
      pictures.resize(4);
    r.pictures = pictures;
    if (!net.Send(lobby::Encode(r), link))
      return Note("Not sent: no link");
    reportsOut[id] = name;
    Say("emblems: reported " + name + " #" + tag + " (" + std::to_string(pictures.size()) + " pictures)");
  }
  const Picture* PictureOf(const std::string& name) const
  {
    if (const auto it = g_emblemPictures.find(name); it != g_emblemPictures.end())
      return &it->second;
    if (g_avatarPicture && name == g_avatar)
      return &*g_avatarPicture;
    const auto it = pictures.find(name);
    return it == pictures.end() ? nullptr : &it->second;
  }
  // the server's two emblem messages (never the session's: 0.6.5's launcher, which it is held to, knows none)
  bool EmblemMessage(const std::string& text)
  {
    if (text.compare(0, 15, "{\"type\":\"emblem") != 0)
      return false;
    auto m = lobby::DecodeServer(text);
    if (!m)
      return true;
    if (const auto* w = std::get_if<lobby::EmblemsWanted>(&*m))
    {
      // the racer's own pictures the server lacks: each sent once an asking, at most the racer's four and the avatar
      int sent = 0;
      for (const auto& name : w->pictures)
      {
        const Picture* own = nullptr;
        if (const auto it = g_emblemPictures.find(name); it != g_emblemPictures.end())
          own = &it->second;
        else if (g_avatarPicture && name == g_avatar)
          own = &*g_avatarPicture, Say("avatar: the server asked for its picture " + name.substr(0, 8));
        if (own && sent < 5)
        {
          lobby::EmblemUpload u;
          u.picture = PictureText(*own);
          if (net.Send(lobby::Encode(u), link))
            ++sent;
        }
      }
      Say("emblems: the server asked for " + std::to_string(w->pictures.size()) + " of the racer's pictures: " +
          std::to_string(sent) + " sent");
    }
    else if (const auto* p = std::get_if<lobby::EmblemPicture>(&*m))
    {
      const bool wanted = asked.erase(p->hash) > 0;
      if (!wanted || !IsEmblemName(p->hash) || !IsEmblemPicture(p->picture))
      {
        Say("emblems: a picture was dropped (" + std::string(!wanted ? "not asked for" : "not a picture") + ")");
        return true;
      }
      const Picture pic = PictureOfText(p->picture);
      if (Sha256Hex(pic.data(), pic.size()) != p->hash)
      {
        Say("emblems: a picture was dropped (its bytes are not its name's)");
        return true;
      }
      if (pictures.emplace(p->hash, pic).second)
        pictureOrder.push_back(p->hash);
      if (files)
        files->Put(p->hash, pic);   // (the disk cache: asked of the server once, then read from the disk)
      while (pictureOrder.size() > kMostPictures)
        pictures.erase(pictureOrder.front()), pictureOrder.pop_front();
      Say("emblems: picture " + p->hash.substr(0, 8) + " taken (" + std::to_string(pictures.size()) + " held)");
    }
    else if (const auto* r = std::get_if<lobby::EmblemReported>(&*m))
    {
      const auto it = reportsOut.find(r->playerId);
      if (it == reportsOut.end())
        return true;
      reportsOut.erase(it);
      Note(r->result == "taken" ? "Reported" : r->result == "too_many" ? "Not sent: too many reports" : "Not sent: the player left");
    }
    return true;
  }
  // the pictures the lobby's players' and the race's seats' emblems name and this program lacks: asked for, at most
  // kAskAtOnce on their way; what the lobby's players wear, said when it changes
  void EmblemsFrame()
  {
    if (files)
    {
      for (auto& g : files->Take())
      {
        fromDisk[g.name] = g.found ? 3 : 2;
        if (g.found && !PictureOf(g.name))
        {
          if (pictures.emplace(g.name, g.pic).second)
            pictureOrder.push_back(g.name);
          while (pictureOrder.size() > kMostPictures)
            pictures.erase(pictureOrder.front()), pictureOrder.pop_front();
          Say("emblems: picture " + g.name.substr(0, 8) + " from the disk cache (" + std::to_string(pictures.size()) + " held)");
        }
      }
      for (const auto& t : files->TakeSaid())
        Say(t);
      if (fromDisk.size() > 2048)
        fromDisk.clear();
    }
    std::uint32_t seats = 0;
    for (const auto& sp : startSeatPlayer)
      if (sp.first >= 0 && sp.first < 32 && HiddenId(sp.second))
        seats |= 1u << sp.first;
    if (seats != hiddenSeats)
    {
      std::string list;
      for (int i = 0; i < 32; ++i)
        if (seats >> i & 1u)
          list += (list.empty() ? "" : ", ") + std::to_string(i);
      Say("emblems: the race's seats whose emblems are hidden: " + (list.empty() ? std::string("none") : list));
      hiddenSeats = seats;
    }
    if (!session || !session->PlayerId())
      return;
    const auto& lo = session->Lobby();
    const std::int64_t now = NetNowMs();
    std::vector<std::string> ask;
    std::size_t waiting = 0;
    for (const auto& a : asked)
      waiting += now - a.second < kAskAgainMs;
    std::string said;
    // a picture by name: 1 here; else the disk cache asked first, then the server (at most kAskAtOnce on their way)
    auto want = [&](const std::string& picture) {
      if (PictureOf(picture))
        return true;
      if (files && files->CacheOn())   // (the disk first: the server is asked only for what it has not)
      {
        int& d = fromDisk[picture];
        if (d == 0)
          files->Want(picture), d = 1;
        if (d == 1)
          return false;
      }
      if (askOff)
        return false;
      const auto it = asked.find(picture);
      if ((it == asked.end() || now - it->second >= kAskAgainMs) && waiting + ask.size() < kAskAtOnce &&
          std::find(ask.begin(), ask.end(), picture) == ask.end())
        ask.push_back(picture);
      return false;
    };
    auto see = [&](const std::string& who, const std::optional<std::vector<lobby::EmblemSlot>>& slots) {
      if (!slots || slots->empty())
        return;
      int held = 0;
      for (const auto& s : *slots)
        held += want(s.picture);
      if (!who.empty())
        said += (said.empty() ? "" : ", ") + who + " " + std::to_string(held) + "/" + std::to_string(slots->size());
    };
    if (lo)
    {
      for (const auto& p : lo->players)
        see(p.name, p.emblems);
      if (lo->race)
        for (const auto& st : lo->race->seats)
          see(std::string(), st.emblems);
    }
    for (const auto& st : startEmblems)   // (the race about to start: asked at once, for its set-up)
      see(std::string(), st);
    // the avatars the screens show (the lobby's players; the status's lobbies listed, their racers): one picture a name,
    // by the same cache and asks; none of a player whose emblems are hidden
    std::size_t avatars = 0, avatarsHeld = 0;
    auto avatar = [&](const std::optional<std::string>& name, const std::optional<std::string>& tag) {
      if (!name || !IsEmblemName(*name) || (files && tag && files->Hidden(*tag)))
        return;
      ++avatars;
      avatarsHeld += want(*name);
    };
    if (!g_avatar.empty())
      avatar(g_avatar, std::nullopt);
    if (lo)
      for (const auto& p : lo->players)
        avatar(p.avatar, p.tag);
    if (statusOk && watched)
      for (std::size_t i = 0; i < served.lobbies.size() && i < MO_LOBBIES; ++i)
        for (const auto& r : served.lobbies[i].players)
          avatar(r.avatar, r.tag);
    if (avatars != avatarsSeen.first || avatarsHeld != avatarsSeen.second)
    {
      avatarsSeen = {avatars, avatarsHeld};
      if (avatars)
        Say("avatars: " + std::to_string(avatarsHeld) + " of " + std::to_string(avatars) + " shown have their picture here");
    }
    if (!ask.empty())
    {
      lobby::AskEmblems a;
      a.pictures = ask;
      if (net.Send(lobby::Encode(a), link))
      {
        for (const auto& name : ask)
          asked[name] = now;
        Say("emblems: asking the server for " + std::to_string(ask.size()) + " pictures");
      }
    }
    if (said != saidEmblems)
    {
      saidEmblems = said;
      if (!said.empty())
        Say("emblems: the lobby's players' emblems, pictures here of slots: " + said);
    }
  }
  bool wantReady = true;    // READY: the start vote in a Quick Play lobby (ticked by default: menu/README.md)
  // READY in a custom lobby: never ticked by default (the 0.6.5 launcher's custom lobbies: the host starts the race with
  // START RACE, and a member's "Vote to start" is their own click; the server takes start votes there as in Quick Play,
  // so a default yes started every custom lobby of two by itself, and again after each race). Each gathering unticked.
  bool customReady = false;
  bool& ReadyWord() { return session && session->InCustomLobby() ? customReady : wantReady; }
  std::string voteSentFor;  // the lobby (and its gathering) the vote went for
  // the server's start votes (LobbyState.startVotes) hold the player's own as last sent once a lobby state came after
  // the send (StartVotesShown): a tick, or its taking back, counts at once, never twice nor left out while others vote
  bool voteCounted = false;            // the server's count holds the player's yes
  bool voteAsked = false;              // the vote last sent
  std::uint64_t voteAskedAt = 0;       // the lobby states taken when it went (LobbySession::LobbyStates)
  bool voteAsking = false;             // a vote sent and no lobby state after it yet
  int StartVotesShown(const lobby::LobbyState& lo)
  {
    if (voteAsking && session->LobbyStates() > voteAskedAt)
      voteCounted = voteAsked, voteAsking = false;
    const int mine = lo.stage == "forming" && ReadyWord() ? 1 : 0;
    return std::max(mine, lo.startVotes - (voteCounted ? 1 : 0) + mine);   // (a count the server dropped: the tick)
  }
  bool wantCpu = false;     // CPU racers: the player's CPU vote (no vote is a no, as the server counts it)
  std::string cpuSentFor;   // the lobby (and its gathering) the CPU vote went for
  bool cpuWasForming = false;   // the lobby gathered at the last CpuVote (a new gathering sends the tick again)

  // how the lobby's empty seats fill (the launcher's LobbyViewModel.CpuFill, MO_CPU_*): a custom lobby's rule as it
  // is raced (its mode's own word: Always has CPUs and no vote), else the server's (a vote where it names none); never
  // where the lobby takes no CPU vote and nothing says always
  int CpuFill() const
  {
    if (!session)
      return MO_CPU_VOTE;
    const auto& l = session->Lobby();
    const int fill = l && l->custom && l->rules
                         ? rules::Raced(&*l->rules, std::string(host_rules::CPU_FILL.name), QuickPlay())
                         : session->Rules() ? static_cast<int>(session->Rules()->cpuFill) : MO_CPU_VOTE;
    return l && l->noCpuVote && !(l->custom && fill == MO_CPU_ALWAYS) ? MO_CPU_NEVER : fill;
  }
  // the lobby votes on CPU racers
  bool CpuVoting() const { return session && session->Lobby() && CpuFill() == MO_CPU_VOTE; }

  // ---- custom lobbies (the launcher's CustomLobbiesViewModel and LobbyViewModel.Custom, over the session's
  // QuickPlaySession.Custom port): the browser's notice, the editor (the create face or the host's Edit rules), the
  // lobby's bar. The texts are custom_rules.h's.
  std::unique_ptr<rules::Editor> editor;
  int editorFace = MO_EDITOR_NONE;
  bool awaiting = false;      // a create or a join on its way
  std::string customNotice;   // the browser's one line
  // why the mode asked for is not the editor's (menu_online.h editor_mode_note): the file refused (HostModeFile's words),
  // the server's refusal of a create or a save when it is the mode's, a preset's mode not offered; taken down by the next
  // choice of a mode (an official one, a file taken)
  std::string modeNote;
  std::string saidList, saidCustom, saidRefusal, saidLeft;   // what the log said last of them
  // the screens' rows as View made them last (menu_online_custom_lobby, menu_online_rule)
  std::vector<mo_custom_lobby> browserRows;
  std::vector<mo_rule_row> editorRows, lobbyRuleRows;
  const lobby::LobbyRules* QuickPlay() const { return session && session->QuickPlayRules() ? &*session->QuickPlayRules() : nullptr; }
  bool Gathering() const { return session && session->Lobby() && session->Lobby()->stage == "forming"; }
  bool HostCanEdit() const { return session && session->InCustomLobby() && session->IsHost() && Gathering(); }
  int TeamsOf(const lobby::LobbyState& l) const
  {
    return l.rules && l.rules->mode ? rules::Value(*l.rules, rules::kTeamsKey).value_or(0) : 0;
  }
  // the editor's rows in their order (menu_online.h MO_RULES_EDITOR): the create face's mode first (the launcher's
  // mode list), then its panels' groups
  struct ShownRow
  {
    rules::RowId id;
    std::string heading;
    bool start = false, later = false;
    int panel = 0;
  };
  std::vector<ShownRow> EditorRows() const
  {
    std::vector<ShownRow> out;
    if (!editor)
      return out;
    auto put = [&](const std::vector<rules::RowGroup>& groups, int panel) {
      for (const auto& g : groups)
      {
        bool first = true;
        for (const auto& id : g.rows)
          if (editor->Find(id))
          {
            out.push_back({id, first ? g.heading : std::string(), first, g.later, panel});
            first = false;
          }
      }
    };
    if (editorFace == MO_EDITOR_CREATE)
    {
      rules::RowGroup mode;
      mode.rows.push_back({rules::RowId::ModeRow});
      put({mode}, 0);
      put(editor->CreateGroups(), 1);
    }
    else
      put(editor->LobbyGroups(), 1);
    put(editor->RuleGroups(), 2);
    return out;
  }
  rules::Row* EditorRow(int i, rules::RowId* id = nullptr)
  {
    const auto rows = EditorRows();
    if (i < 0 || i >= static_cast<int>(rows.size()))
      return nullptr;
    if (id)
      *id = rows[i].id;
    return editor->Find(rows[i].id);
  }
  void OpenEditor(int face)
  {
    if (!session)
      return;
    if (face == MO_EDITOR_EDIT)
    {
      const auto& l = session->Lobby();
      if (!session->IsHost() || !l)
        return;
      editor = std::make_unique<rules::Editor>(l->rules ? &*l->rules : nullptr, QuickPlay(), session->OfficialModes(),
                                               session->CustomName(), session->CustomLocked(), true);
    }
    else
    {
      editor = std::make_unique<rules::Editor>(nullptr, QuickPlay(), session->OfficialModes(),
                                               rules::DefaultName(config.racer.name));
      customNotice.clear(), modeNote.clear();
    }
    editorFace = face;
    ModeReadingDrop();   // (a file read apart for the editor before: let go)
    Say(std::string("custom lobbies: ") + (face == MO_EDITOR_EDIT ? "Edit rules" : "the create face") + " on " +
        (editor->ModeName().empty() ? "no mode" : editor->ModeName()) + "; " + EditorSays());
  }
  void CloseEditor() { editor.reset(), editorFace = MO_EDITOR_NONE, ModeReadingDrop(); }
  // MO_ACT_RULE_MODE_FILE (GameModeRule.Load): the file read and compiled, on a thread of its own (the menu's frame never
  // waits for the disc or the compiler: the launcher never blocks); the editor's mode when it compiles, else the choice
  // stays and the note says why, taken at the frame it is done (ModeFileFrame). Meanwhile the view's
  // editor_mode_reading is 1 (the mode's row shows it pending, CREATE / SAVE RULES wait). Measured 2026-11-20 on the
  // menu's thread before: 0.4 to 1.1 ms for the official modes' files (5 to 12 KB), 1.9 ms for one of 60000 characters,
  // a warm disc (a cold one, a network folder or a cloud placeholder: the disc's time on top)
  struct ModeReading
  {
    std::mutex m;
    bool done = false;
    rules::ModeFileRead read;
    std::chrono::steady_clock::time_point began;
    double ms = 0;
  };
  std::shared_ptr<ModeReading> modeReading;   // the file under way (none: nothing read)
  std::string modeReadingPath;
  std::string presetAfterFile;                // a preset's body sent while its file was read: laid once it is taken
  void ModeReadingDrop() { modeReading.reset(), modeReadingPath.clear(), presetAfterFile.clear(); }
  bool ModeFile(const std::string& path)
  {
    if (!editor)
      return false;
    auto r = std::make_shared<ModeReading>();
    r->began = std::chrono::steady_clock::now();
    modeReading = r, modeReadingPath = path, presetAfterFile.clear();
    auto work = [r, path] {
      rules::ModeFileRead read = rules::ReadModeFile(path);
      const std::lock_guard<std::mutex> g(r->m);
      r->read = std::move(read);
      r->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - r->began).count();
      r->done = true;
    };
    bool apart = true;
    try
    {
      std::thread(work).detach();   // (it holds what it fills: a reading let go meanwhile is let go there)
    }
    catch (const std::system_error&)
    {
      apart = false;
    }
    if (!apart)
      work();   // (no thread: read here, as before)
    Say("custom lobbies: mode file " + path + ": read and compiled apart");
    ModeFileFrame();
    return true;
  }
  // the lobby script's (a test's): the mode file read apart waited for and taken here, so the script's next act sees
  // it taken, as the page's next frames do (CREATE / SAVE RULES wait for it there: editor_mode_reading)
  void ModeFileWait()
  {
    for (std::shared_ptr<ModeReading> r = modeReading; r && r == modeReading;)
    {
      {
        const std::lock_guard<std::mutex> g(r->m);
        if (r->done)
          break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ModeFileFrame();
  }
  // once a frame: the mode file read apart taken, when it is done (the preset that waited for it then laid)
  void ModeFileFrame()
  {
    if (!modeReading)
      return;
    std::shared_ptr<ModeReading> r = modeReading;
    rules::ModeFileRead read;
    double ms = 0;
    {
      const std::lock_guard<std::mutex> g(r->m);
      if (!r->done)
        return;
      read = std::move(r->read);
      ms = r->ms;
    }
    const std::string path = modeReadingPath, preset = presetAfterFile;
    ModeReadingDrop();
    if (!editor)
      return;
    char took[32];
    std::snprintf(took, sizeof took, "%.1f ms", ms);
    editor->Take(read.file, read.problem);
    modeNote = read.file ? std::string() : read.problem;
    if (read.file)
      Say("custom lobbies: mode file " + read.file->file + ": " + read.file->name + " (" + read.file->hash.substr(0, 12) + ", " +
          std::to_string(read.file->text.size()) + " bytes, " + took + " apart); " + EditorSays());
    else
      Say("custom lobbies: mode file " + path + ": " + read.problem + " (" + took + " apart)");
    if (!preset.empty())
      PresetLoad(preset);
  }
  // ---- presets (menu_online.h menu_online_preset, MO_ACT_PRESET_LOAD; the files are the menu's): the open editor's
  // mode, its values and the lobby's settings as one line of JSON, and such a line applied to the open editor.
  //   {"mode":NAME,"modeFile":FILE,"modeHash":HASH,"values":{PARAM:CELL,...},"rules":{RULE:VALUE,...},"statPack":CHOICE}
  // "modeFile" only for a host's own file (its name, never its text), "modeHash" the compiled mode's (official, the
  // lobby's own or the file's; left out for none), "values" the mode's parameters by name (a real's bits as the wire's
  // cells), "rules" those that differ from Quick Play's by rule name (Rules().values), "statPack" the stats choice's
  // word when the mode has one. Never the lobby's name or password.
  std::string Preset() const { return editor ? PresetOf(*editor) : std::string(); }
  // menu_presets.h menu_online_preset_default: the body of a new lobby's editor on this server (the create face's: its
  // first official mode on its defaults, Quick Play's rules), written as Preset writes the open editor's, so that the
  // page can compare the two as strings. "" until a lobby list came (the server's modes and Quick Play rules with it)
  std::string PresetDefault() const
  {
    if (!session || !session->HasList())
      return "";
    rules::Editor fresh(nullptr, QuickPlay(), session->OfficialModes(), rules::DefaultName(config.racer.name));
    return PresetOf(fresh);
  }
  // (the members in a fixed order: mode, modeFile, modeHash, values in the mode's order, rules sorted by name, statPack)
  static std::string PresetOf(rules::Editor& e)
  {
    const rules::Editor* editor = &e;
    json_wire::Out o;
    bool first = true;
    o.text += '{';
    json_wire::Key(o, first, "mode"), json_wire::PutString(o, editor->ModeName());
    std::string hash;
    if (editor->FileChosen())
    {
      json_wire::Key(o, first, "modeFile"), json_wire::PutString(o, editor->File()->file);
      hash = editor->File()->hash;
    }
    else if (const lobby::LobbyMode* named = editor->Named())
      hash = named->hash;
    if (!hash.empty())
      json_wire::Key(o, first, "modeHash"), json_wire::PutString(o, hash);
    json_wire::Map values;
    std::string stats;
    for (const auto& p : editor->Params())
    {
      values.emplace_back(p.param.name, p.Value());
      if (p.stats && p.Value() >= 0 && p.Value() < static_cast<int>(p.param.choices.size()))
        stats = p.param.choices[static_cast<std::size_t>(p.Value())];
    }
    json_wire::Key(o, first, "values"), json_wire::PutMap(o, values);
    json_wire::Map rules = editor->Rules().values;
    std::stable_sort(rules.begin(), rules.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    json_wire::Key(o, first, "rules"), json_wire::PutMap(o, rules);
    if (!stats.empty())
      json_wire::Key(o, first, "statPack"), json_wire::PutString(o, stats);
    o.text += '}';
    return o.text;
  }
  // MO_ACT_PRESET_LOAD: the mode by its name among the official ones (or the lobby's own, or "Quick Play rules" on a
  // server with none); a body with a "modeFile" keeps the file the page took first (MO_ACT_RULE_MODE_FILE) when it is
  // that file; the values by parameter name (a name the mode no longer has dropped, a value brought into range), the
  // rules by name. A mode not offered here (or the file not taken) leaves the editor as it was and says so in the
  // mode's note ("Mode not taken: NAME", RefusalText's bad_mode). 1: applied
  bool PresetLoad(const std::string& body)
  {
    if (!editor)
      return false;
    if (modeReading)
    {
      presetAfterFile = body;   // (its mode file is being read apart: laid once it is taken, ModeFileFrame)
      return true;
    }
    json_wire::Value v;
    if (!json_wire::Parse(body, v) || v.kind != json_wire::Value::Kind::Object)
    {
      Say("custom lobbies: preset: not a preset's body");
      return false;
    }
    auto member = [&](const char* name) -> const json_wire::Value* {
      const json_wire::Value* got = nullptr;
      for (const auto& [k, x] : v.members)
        if (k == name)
          got = &x;
      return got;
    };
    auto text = [&](const char* name) {
      const json_wire::Value* x = member(name);
      return x && x->kind == json_wire::Value::Kind::String ? x->text : std::string();
    };
    auto map = [&](const char* name) {
      json_wire::Map m;
      if (const json_wire::Value* x = member(name); x && x->kind == json_wire::Value::Kind::Object)
        for (const auto& [k, n] : x->members)
        {
          std::int32_t i = 0;
          if (json_wire::Get(n, i))
            m.emplace_back(k, i);
        }
      return m;
    };
    const std::string name = text("mode"), file = text("modeFile");
    const char* not_taken = "Mode not taken";   // (CustomLobbiesViewModel.RefusalText(bad_mode))
    if (!file.empty())
    {
      if (!editor->FileChosen() || editor->File()->file != file)
      {
        if (modeNote.empty())
          modeNote = std::string(not_taken) + ": " + file;
        Say("custom lobbies: preset: its mode file " + file + " is not the editor's: " + modeNote);
        return false;
      }
    }
    else
    {
      int at = -1;
      const auto& official = editor->Official();
      for (std::size_t i = 0; i < official.size() && at < 0; ++i)
        if (official[i].name == name)
          at = static_cast<int>(i);
      if (at < 0 && editor->Served() && editor->Served()->name == name)
        at = static_cast<int>(official.size());
      if (at < 0 && official.empty() && !editor->Served() && name == editor->Mode().options.front())
        at = 0;   // (GameModeRule.NoMode)
      if (at < 0)
      {
        modeNote = std::string(not_taken) + ": " + name;
        Say("custom lobbies: preset: " + modeNote);
        return false;
      }
      editor->SetMode(at);
    }
    const auto values = map("values");
    for (std::size_t i = 0; i < editor->Params().size(); ++i)
      for (const auto& [k, x] : values)
        if (k == editor->Params()[i].param.name)
          editor->SetParamValue(static_cast<int>(i), x);
    // (the stats choice by its word too, when the values leave it out)
    if (const std::string stats = text("statPack"); !stats.empty())
      for (std::size_t i = 0; i < editor->Params().size(); ++i)
      {
        const auto& p = editor->Params()[i];
        bool given = false;
        for (const auto& [k, x] : values)
          given = given || k == p.param.name;
        for (std::size_t c = 0; p.stats && !given && c < p.param.choices.size(); ++c)
          if (p.param.choices[c] == stats)
            editor->SetParamValue(static_cast<int>(i), static_cast<int>(c));
      }
    editor->SetRules(map("rules"));
    modeNote.clear();
    Say("custom lobbies: preset loaded: " + EditorSays());
    return true;
  }
  // the server's refusal of a create or a save that is the mode's (Coordinator.Modes.cs ModeChecked: bad_mode, and
  // bad_rules for the host's pack file or fixed course against the mode): the refusal's label and the server's words
  static bool ModesRefusal(const std::string& code, const std::string& message)
  {
    if (code == "bad_mode")
      return true;
    // (Coordinator.Modes.cs PackFileAgainst and FixedCourseAgainst, the server's words)
    static const char* const kCourse = " is not one of this mode's courses: choose one of them";
    return code == "bad_rules" &&
           (message == "the mode sets the stats now: choose a mode whose stats are your own file" ||
            message == "this mode races your own stat pack: choose its file" ||
            (message.size() > std::strlen(kCourse) && message.compare(message.size() - std::strlen(kCourse), std::string::npos, kCourse) == 0));
  }
  std::string EditorSays() const
  {
    if (!editor)
      return "";
    const std::string summary = editor->Summary();
    return "summary \"" + (summary.empty() ? std::string("Quick Play rules") : summary) + "\", sends " +
           RulesWire(editor->Rules()) + (editor->FileChosen() ? " (mode file " + editor->File()->file + ", hash " + editor->File()->hash + ")" : "");
  }
  // an editor row changed: what it moves (another mode: its settings)
  void RowChanged(const rules::RowId& id, rules::Row& row)
  {
    editor->Changed(id);
    Say("custom lobbies: " + row.label + " " + row.Shown() + "; " + EditorSays());
  }
  bool Create()
  {
    if (!session || !editor || editorFace != MO_EDITOR_CREATE)
      return false;
    if (!editor->NameValid())
    {
      customNotice = rules::RefusalText("bad_lobby_name");
      Say("custom lobbies: create: " + customNotice);
      return false;
    }
    if (!session->CreateLobby(editor->Name(), editor->Rules(), editor->PasswordRow().text))
    {
      Say("custom lobbies: create: not connected yet");
      return false;
    }
    awaiting = true;
    customNotice.clear();
    Say("custom lobbies: create \"" + editor->Name() + "\"" + (editor->PasswordRow().text.empty() ? "" : " (password)") +
        ", " + EditorSays());
    return true;
  }
  bool Save()
  {
    if (!session || !editor || editorFace != MO_EDITOR_EDIT || !session->IsHost())
      return false;
    // LobbyViewModel.SaveRulesAsync: the name only when changed and valid, a new password, the lock off clears it
    const std::optional<std::string> name =
        editor->NameValid() && editor->Name() != session->CustomName() ? std::optional<std::string>(editor->Name()) : std::nullopt;
    const std::string password = editor->PasswordRow().text;
    const bool clear = editor->Editing() && !editor->LockedRow().on && password.empty();
    session->SetLobbyRules(name, editor->Rules(), password, clear);
    Say("custom lobbies: rules saved" + (name ? ", name \"" + *name + "\"" : std::string()) +
        (password.empty() ? "" : ", a new password") + (clear ? ", password cleared" : "") + ", " + EditorSays());
    CloseEditor();
    return true;
  }
  bool CustomJoin(const std::string& arg)
  {
    if (!session)
      return false;
    const auto sp = arg.find(' ');
    const std::string id = arg.substr(0, sp), password = sp == std::string::npos ? std::string() : arg.substr(sp + 1);
    if (!session->JoinCustomLobby(id, password))
    {
      Say("custom lobbies: join " + id + ": not connected yet");
      return false;
    }
    awaiting = true;
    customNotice.clear();
    Say("custom lobbies: join " + id + (password.empty() ? "" : " with a password"));
    return true;
  }
  void NextTeam(const std::string& id)
  {
    const auto& l = session->Lobby();
    if (!l || !l->custom)
      return;
    const int teams = TeamsOf(*l);
    const auto& me = session->PlayerId();
    for (const auto& p : l->players)
      if (p.id == id && teams > 0 && l->stage == "forming" && (session->IsHost() || (me && p.id == *me)))
      {
        const std::optional<int> next = p.team ? (*p.team + 1 < teams ? std::optional<int>(*p.team + 1) : std::nullopt) : 0;
        session->ChooseTeam(next, me && id == *me ? std::nullopt : std::optional<std::string>(id));
        Say("custom lobby: " + p.name + "'s team: " + (next ? rules::TeamWord(*next) : "none"));
      }
  }
  // each frame (CustomLobbiesViewModel.Refresh, LobbyViewModel.ShowCustom): the notice, the create taken, the host's
  // edit closed once it no longer can; the log's lines of the list, the lobby, a refusal, a leaving
  void CustomFrame()
  {
    if (!session)
      return;
    const auto& refusal = session->LobbyRefusal();
    const auto& left = session->LeftReason();
    if (refusal)
      customNotice = rules::RefusalText(refusal->code);
    else if (left)
      customNotice = rules::LeftText(*left);
    else if (session->InCustomLobby())
      customNotice.clear();
    if (refusal || left)
      awaiting = false;
    if (awaiting && session->InCustomLobby())
    {
      awaiting = false, customNotice.clear();
      if (editorFace == MO_EDITOR_CREATE)
        CloseEditor();
    }
    if (editorFace == MO_EDITOR_EDIT && !HostCanEdit())
      CloseEditor();   // (no longer the host, or the lobby moved on)
    std::string list;
    if (session->HasList())
    {
      list = std::to_string(session->Lobbies().size()) + " listed";
      for (const auto& l : session->Lobbies())
      {
        const auto r = rules::RowOf(l, QuickPlay());
        list += " [" + r.id + " \"" + r.name + "\" host " + r.host + " " + r.count + (r.locked ? " locked" : "") + " " + r.stage +
                (r.rules.empty() ? "" : "; " + r.rules) + "]";
      }
    }
    if (list != saidList)
      saidList = list, Say("custom lobbies: " + list);
    std::string in;
    if (const auto& l = session->Lobby(); l && l->custom)
    {
      const std::string summary = rules::Summary(l->rules ? &*l->rules : nullptr, QuickPlay());
      std::string host;
      for (const auto& p : l->players)
        if (l->hostId && p.id == *l->hostId)
          host = p.name;
      in = "\"" + session->CustomName() + "\" (" + l->lobbyId + ")" + (session->CustomLocked() ? " locked" : "") + ", host " + host +
           (session->IsHost() ? " (me)" : "") + ", " + l->stage + "; rules \"" + (summary.empty() ? "Quick Play rules" : summary) +
           "\"; the server's rules " +
           (l->rules ? RulesWire(*l->rules) : std::string("none"));
    }
    if (in != saidCustom)
    {
      saidCustom = in;
      Say(in.empty() ? "custom lobby: out" : "custom lobby: " + in);
    }
    const std::string r = refusal ? refusal->code + " (" + rules::RefusalText(refusal->code) + ": " + refusal->message + ")" : "";
    if (r != saidRefusal && (saidRefusal = r, !r.empty()))
    {
      Say("custom lobbies: refused: " + r);
      if (ModesRefusal(refusal->code, refusal->message))
      {
        modeNote = rules::RefusalText(refusal->code) + ": " + refusal->message;
        Say("custom lobbies: the mode's note: " + modeNote);
      }
    }
    const std::string lr = left ? *left + " (" + rules::LeftText(*left) + ")" : "";
    if (lr != saidLeft && (saidLeft = lr, !lr.empty()))
      Say("custom lobbies: left the lobby: " + lr);
  }
  std::unique_ptr<LobbySession> session;
  SessionConfig config;
  std::uint32_t link = 0;
  bool watched = false;   // an Online page shows (MO_ACT_WATCH): the status is asked, the lobbies' relays timed

  // ---- the Quick Play page's per-lobby ping (net/README.md "The lobby screens' last facts"): the relays the listed
  // lobbies name (LobbyView.relay) joined to the lobby list's endpoints (LobbySession::Relays), timed by the relay
  // measure the match's MeasureRelays uses (net_thread.cpp: five keyless Ping 1s, their median), one measure at a
  // time, a new one kPingEveryMs after the last ended; only while an Online page shows and the player is in no lobby
  // and runs no race (a match's own measure is never shared with it)
  static constexpr const char* kPingMatch = "lobby-pings";   // (the measure's tag: never a match's id)
  static constexpr std::int64_t kPingEveryMs = 5000;
  static constexpr int kPingTimeoutMs = 3000;
  quick::RelayPings relayPings;
  // one number for a lobby's life (lobby_numbers.h: the server's, else this game's own): the Quick Play page's rows
  // and hero, and the lobby page's head
  LobbyNumbers lobbyNumbers;
  bool pingOut = false;
  std::int64_t pingNext = 0;
  std::string pingSaid;
  void PingFrame()
  {
    const std::int64_t now = NetNowMs();
    if (pingOut || now < pingNext || !watched || !statusOk || !session || !session->PlayerId() || session->Lobby() ||
        racing || pending || session->Relays().empty())
      return;
    std::vector<RelayTarget> targets;
    for (std::size_t i = 0; i < served.lobbies.size() && i < MO_LOBBIES; ++i)
    {
      const auto& id = served.lobbies[i].relay;
      if (!id || std::any_of(targets.begin(), targets.end(), [&](const RelayTarget& t) { return t.id == *id; }))
        continue;
      for (const auto& r : session->Relays())
        if (r.id == *id)
          targets.push_back(RelayTarget{r.id, r.host.empty() ? config.serverHost : r.host, r.port});
    }
    pingNext = now + kPingEveryMs;
    if (targets.empty())
      return;
    NetCommand c;
    c.kind = NetCommand::Kind::Measure;
    c.matchId = kPingMatch;
    c.relays = std::move(targets);
    c.timeoutMs = kPingTimeoutMs;
    pingOut = net.Post(std::move(c));
  }
  void PingsTook(const NetEvent& e)
  {
    const std::int64_t now = NetNowMs();
    pingOut = false;
    pingNext = now + kPingEveryMs;
    std::string list;
    for (const auto& r : e.results)
    {
      relayPings.Took(r.id, r.ms, now);
      const int ms = relayPings.Ms(r.id, now);
      list += " " + r.id + "=" + (ms >= 0 ? std::to_string(ms) + " ms" : std::string("none"));
    }
    if (list != pingSaid)
      Say("lobby pings (relays timed for the Quick Play page):" + (pingSaid = list));
  }

  // ---- avatars (net/README.md "The lobby screens' last facts"): a player's or a racer's as the screens show it
  void PutAvatar(const std::optional<std::string>& name, const std::string& tag, bool me, std::uint32_t& key,
                 std::int32_t& state)
  {
    key = 0, state = MO_AVATAR_NONE;
    if (!name || !IsEmblemName(*name))
      return;
    if (!me && files && !tag.empty() && files->Hidden(tag))
    {
      state = MO_AVATAR_HIDDEN;
      return;
    }
    if (!PictureOf(*name))
    {
      state = MO_AVATAR_WAITING;   // (EmblemsFrame asks for it)
      return;
    }
    key = EmblemKey(*name);
    if (keyName.size() > 512)
      keyName.clear();
    keyName[key] = *name;
    state = MO_AVATAR_SHOWN;
  }
  // what the server's last facts said, in the log when it changes (a run's proof: net/README.md)
  std::string saidQp, saidCards, saidStatus, saidRoster;
  std::int64_t factsAt = 0;
  static std::string LinesText(const std::vector<rules::RuleLine>& v)
  {
    std::string t;
    for (const auto& x : v)
      t += (t.empty() ? "" : " | ") + x.label + " " + x.value + (x.moved ? " (moved)" : "");
    return t;
  }
  void FactsLog(bool fresh)
  {
    const std::int64_t now = NetNowMs();
    if (!fresh && now - factsAt < 1000)
      return;
    factsAt = now;
    if (session && session->QuickPlayRules())
    {
      const std::string t = LinesText(rules::Lines(rules::SetOf(*session->QuickPlayRules())));
      if (t != saidQp && (saidQp = t, true))
        Say("facts: Quick Play's rules: " + t + " (as sent: " + RulesWire(*session->QuickPlayRules()).substr(0, 600) + ")");
    }
    if (session && session->CourseVote() && session->CourseVote()->vote.cards)
    {
      const auto& vote = session->CourseVote()->vote;
      std::string t;
      for (std::size_t i = 0; i < vote.cards->size(); ++i)
      {
        const auto& c = (*vote.cards)[i];
        t += "\n  card " + std::to_string(i) + " course " + std::to_string(i < vote.options.size() ? vote.options[i] : -1) +
             " terms " + std::to_string(c.terms ? c.terms->size() : 0) + ", moved " +
             (c.moved ? "[" + [&] { std::string m; for (const auto& k : *c.moved) m += (m.empty() ? "" : " ") + k; return m; }() + "]"
                      : std::string("absent")) + ": " + LinesText(rules::Lines(rules::SetOf(c)));
      }
      if (t != saidCards && (saidCards = t, true))
        Say("facts: the vote's cards (match " + vote.matchId + "):" + t);
    }
    if (fresh && statusOk)
    {
      std::string t;
      for (std::size_t i = 0; i < served.lobbies.size() && i < MO_LOBBIES; ++i)
      {
        const auto& l = served.lobbies[i];
        int avatars = 0;
        for (const auto& r : l.players)
          avatars += r.avatar.has_value();
        t += " [" + l.id + " " + l.stage + (l.relay ? " relay " + *l.relay : std::string(" no relay")) +
             (avatars ? ", " + std::to_string(avatars) + " avatars" : std::string());
        for (const auto& r : served.races)
          if (l.raceId && r.id == *l.raceId)
            t += ", race " + r.id + " endsInMs " + (r.endsInMs ? std::to_string(*r.endsInMs) : std::string("absent"));
        mo_lobby w;
        std::memset(&w, 0, sizeof w);
        w.players = static_cast<std::int32_t>(l.players.size());
        const lobby::RaceView* race = nullptr;
        for (const auto& r : served.races)
          if (l.raceId && r.id == *l.raceId)
            race = &r;
        quick::When(w, l, served, race, 0, session && session->Avatars(), OverFor(l, race, NetNowMs()));
        if (w.when_ms >= 0)
          t += std::string(", race in ") + (w.when_kind == MO_WHEN_ABOUT ? "about " : "at most ") + std::to_string(w.when_ms / 1000) + " s";
        t += "]";
      }
      if (t != saidStatus && (saidStatus = t, true))
        Say("facts: status lobbies:" + t);
    }
    std::string ro;
    if (session && session->Lobby())
      for (const auto& p : session->Lobby()->players)
      {
        std::uint32_t key;
        std::int32_t st;
        PutAvatar(p.avatar, p.tag.value_or(""), session->PlayerId() && p.id == *session->PlayerId(), key, st);
        static const char* const kState[] = {"none", "waiting", "hidden", "shown"};
        ro += " " + p.name + "=" + kState[st & 3];
      }
    if (ro != saidRoster && (saidRoster = ro, true) && !ro.empty())
      Say("facts: the lobby's avatars:" + ro);
  }

  // the player chose another avatar (app_lobby_act MO_ACT_AVATAR): the next hello's, and the server told now when it
  // takes it
  void AvatarChanged()
  {
    config.avatar = g_avatar.empty() ? std::nullopt : std::optional<std::string>(g_avatar);
    if (session && session->SetAvatar(config.avatar))
      Say("avatar: told the server: " + (g_avatar.empty() ? std::string("none") : g_avatar.substr(0, 8)));
    Effects();
  }
  std::int64_t t0 = 0;
  bool stopped = false;
  // what the log said last, so that only a change is written
  std::string status, lobby, vote, chosen, choice, pings;
  std::size_t chatSaid = 0;
  std::string lastChat;
  std::vector<std::string> toSay;   // chat lines waiting for a lobby
  // the race (netrace): the match start waiting for the game, then the game's race
  struct Pending
  {
    std::string match, relayHost, matchId;
    bool spectate = false;   // a spectator's start (WatchStart): the game watches, records nothing, sends no input
    bool rejoin = false;     // back into the race the game left while its racer raced (LobbySession::Rejoin)
  };
  std::optional<Pending> pending;
  bool racing = false;      // the game runs the race: its snapshots are reported
  bool watchingRace = false;   // ... as a spectator (its match: raceMatch)
  std::string raceMatch;    // the match the game runs (or ran last)
  bool stopAsked = false;   // the coordinator said the race desynced
  bool watchOver = false;   // the lobby has moved on from the race the game watches: it is stopped (WatchFrame)
  // Watching the lobby's running race is the player's switch (the owner, 2026-11-28: joining a lobby that is mid-race
  // lands on the lobby's column over the menu's race; "watching the live race is a switch"): the column's WATCH RACE
  // (MO_ACT_WATCH_RACE) sets it, and WatchFrame asks the watch only then; off again it stops the watch (back to the menu's
  // race), and every watch's end lets it go, so the next running race is never watched unasked
  bool watchWanted = false;
  // The lobby's race as a small live picture on the drive's strip (render1-vk137; the owner, 2026-11-29: "The cost of an
  // additional race is practically 0"): the Quick Play page's live lobby view (app_views.c), asked through
  // app_lobby_preview for the player's own lobby. The server previews only from outside a lobby (its Coordinator.Preview:
  // a member is refused "in_lobby"), so a member's picture is the member's own spectator seat, WatchRace, the one SPECTATE
  // takes: its start held here for the view (`picture`); SPECTATE takes the view's race as it runs (render1-vk150), and
  // only a start held before any view ran it goes to the game (PictureToGame: then the race's one launch). The card's
  // preview, JOINed, is that picture from the first frame (PictureFrame, render1-vk152)
  bool pictureWanted = false;      // the view asks for it (app_lobby_preview yes, until no)
  std::string pictureAsked;        // the race whose spectator seat the picture asked ("" none)
  std::optional<Pending> picture;  // its start, held for the view
  std::optional<Effect> pictureStart;   // ... as the session gave it (handed to the game whole by PictureToGame)
  // (render1-vk150) SPECTATE asked while the picture's start is held: the program's view of that race is taken as it is
  // (app_lobby_picture_spectate / app_lobby_picture_taken: ONE join of a race the player does not drive; agent_docs
  // render1/race-shown.md "Session 3"); no view to take: the held start goes to the game (PictureToGame, its launch)
  bool pictureSpectate = false;
  // (render1-vk152) ... and back: the picture's start as SPECTATE took it, kept while the game watches that race, so START
  // off the watch gives it back to the picture (watchAside: the race goes on as the lobby's picture, app_lobby_picture_back:
  // no end, no new join; race-shown.md "Session 4")
  std::optional<Pending> keptPicture;
  std::optional<Effect> keptStart;
  std::string keptAsked;
  bool watchAside = false;
  bool raceDone = false;    // the lobby has moved on from the race the game runs: its relay's silence is the end
  std::int64_t lastReportMs = -1000000;
  std::uint32_t lastSerial = 0;

  // A game is started on the race (QuickPlaySession.OnMatchStart -> AppState.StartRace): held until the game takes
  // it. A start while a race is held or runs is refused as the launcher's "a game of this launcher was already
  // running" (RaceOver: the relay's AI takes the seat). A spectator's start (WatchStart: the player watches) is held
  // the same way; the game watches it (app_core_online_begin's "spectate").
  void StartRace(const Effect& e)
  {
    const auto& s = *e.start;
    if (g_tv.on && e.spectate)
    {
      TvStart(e);
      return;
    }
    // (render1-vk150) the server told again that the player watches (SPECTATE over the picture's race, or the watch running):
    // it gives the same spectator seat again; the game has that race already: nothing to run
    if (e.spectate && ((racing && watchingRace && s.matchId == raceMatch) || (pictureSpectate && s.matchId == pictureAsked)))
    {
      Say("the spectator's start of match " + s.matchId + " again (the server told the player watches): the same seat, the game " +
          "has that race already");
      return;
    }
    if (e.spectate && !watchWanted && !pictureAsked.empty() && s.matchId == pictureAsked && !pending && !racing)
    {
      picture = Pending{e.text, e.relayHost, s.matchId, true, false};
      pictureStart = e;
      Say("the lobby's picture: the spectator's start of match " + s.matchId + " (relay " + e.relayHost + ":" +
          std::to_string(s.relay.port) + ") held for the live lobby view, not for the game");
      // (render1-vk150, lobby-words.md: what the others see follows the VIEW, not the seat: a picture is no watch, its player
      // waits for the next race; the seat stays the relay's while the view runs on it, the server only told the player
      // races the next race. SPECTATE tells it again: Watch(true))
      session->Watch(false);
      Say("the lobby's picture: the server told the player races the next race (the seat kept: a picture is not a watch)");
      return;
    }
    SeatEmblems(s.setup.seats);
    startEmblems.clear();
    startSeatPlayer.clear();
    for (const auto& st : s.setup.seats)
    {
      startEmblems.push_back(st.emblems);
      if (st.playerId)
        startSeatPlayer[st.seat] = *st.playerId;
    }
    const std::string what = "match " + s.matchId + ", course " + std::to_string(s.setup.course) + ", " +
                             std::to_string(s.setup.laps) + " lap(s), " + std::to_string(s.setup.seats.size()) +
                             " seats, seat " + std::to_string(s.seat) + ", relay " + e.relayHost + ":" +
                             std::to_string(s.relay.port) + (e.rejoin ? ", rejoining" : "") +
                             (e.spectate ? ", watching" : "");
    if (pending || racing)
    {
      Say("race start: " + what + " (not run: the game already has a race)");
      session->RaceOver();
      return;
    }
    pending = Pending{e.text, e.relayHost, s.matchId, e.spectate, e.rejoin};
    stopAsked = false;
    Say("race start: " + what + " (handed to the game at its next title request)");
  }

  // The lobby's race watched (lobby_session.h WatchRunningRace): a player in a lobby whose race runs, who does not race
  // it, watches it, and races the next one (the owner: joiners during a race watch, then race next); the server then
  // sends the spectator's start (WatchStart -> StartRace above). Not a race this game raced or watched already (the
  // lobby stays "racing" until its last racer is back). And the watched race's end: once the lobby has moved on from it
  // (its racers are all back, the lobby forms again) the game watching it is stopped, as the relay's drop of the race
  // would stop it a little later (relay_wire.cpp TakeJoinedAgain), so that the lobby's next match finds no race running
  // here and the player races it (a start while a race runs is refused: StartRace).
  void WatchFrame()
  {
    if (!session)
      return;
    const auto& lo = session->Lobby();
    const std::int64_t now = NetNowMs();
    // The race over in the lobby (the server ended its match: the lobby forms again or races another, and this
    // player is no longer racing in it): its relay falls silent by design (it answers a seat asked for again with
    // "over"), so that silence is no lost link and is not told; a lost-link line standing from this race is taken down
    // (README.md "Told"). (Before this every normal online end told "Lost the connection to the race": the racer for a
    // frame, the watcher until it acted.) A straggler still racing while the lobby forms again (the server's straggler
    // rule: the race runs on for them) is not done: a real loss there is still told.
    // (moved on: another match, none, or the lobby out of "racing", which it stays in until its last racer is back:
    // the server keeps the race's view through the next vote)
    const bool movedOn = lo && !raceMatch.empty() && (!(lo->race && lo->race->matchId == raceMatch) || lo->stage != "racing");
    bool stillRacing = false;
    if (movedOn && !watchingRace)
      for (const auto& p : lo->players)
        stillRacing |= p.id == session->PlayerId() && p.racing;
    const bool over = movedOn && !stillRacing;
    if (racing && over && !raceDone)
    {
      raceDone = true;
      Say("the race (" + raceMatch + ") is over in the lobby: its relay's silence from here is its end");
    }
    if (over && told.kind == "race link")
      Untell("the race is over in the lobby");
    // the race watched is over on its relay (LobbyRace.over: the racers are on their results, which hold the lobby in
    // "racing" up to 48 s more): the watcher goes back to the lobby's page now, not when the lobby moves on (REPORT
    // B2). Nothing watches it again: WatchRunningRace and WatchLeftRace refuse an over race, and the check below
    // returns for the race this game ran (raceMatch)
    if (racing && watchingRace && !watchOver && lo && lo->race && lo->race->matchId == raceMatch && lo->race->over &&
        TvOverHeld(now))
    {
      watchOver = true;
      Say("the race watched (" + raceMatch + ") is over on its relay: the game watching it is stopped, back to the lobby's page");
    }
    if (racing && watchingRace && !watchOver && movedOn)
    {
      watchOver = true;
      Say("the lobby has moved on from the race watched (" + raceMatch + "): the game watching it is stopped");
    }
    // a racer done with the race (finished or out, on the game's results) while the lobby has moved on to its next
    // vote: the race hands back to the lobby's page by itself, as a watched one does (app_lobby_race_stop 2)
    if (racing && !watchingRace && !watchOver && over && lo && lo->stage != "forming")
    {
      watchOver = true;
      Say("the lobby has moved on to its next vote (" + lo->stage + ") from the race raced (" + raceMatch + "): the race hands back to the lobby's page");
    }
    // (the race watched is the player's own, offered back: lobby_session.h RejoinWhileWatching)
    if (racing && watchingRace && !watchOver && session->RejoinWhileWatching())
    {
      watchOver = true;
      Say("the race watched (" + raceMatch + ") is offered back to this player: the game watching it is stopped for REJOIN");
    }
    PictureFrame();
    if (pending || racing || !lo || !lo->race || !watchWanted)
      return;
    if (session->WatchRunningRace())
      Say("watching the lobby's running race " + lo->race->matchId + " (the player is in the lobby and not in it): the next race is raced");
  }

  // ---- Piconet TV (app/app_tv.h; the server's broadcaster seat, Coordinator.Broadcast.cs) ----
  // Every race of the seat's lobby is watched: the server's WatchStart is the race's start, held for the game at once
  // (the camera director chooses the racer: app_core.cpp's "director"). A start of another race while one is watched or
  // held replaces it (the old is stopped: watchOver). The same race again (the server's token given again) changes
  // nothing. A game that left the race while the lobby still races it (its relay lost, a hang) is started on it again
  // with the same start: 2, 4, then 8 s later, three times a race. The race's end is the game's: the moment its race
  // ends by the mode's own rule (the field's status "over", tv_feed_last: port/core/src/tv_show.cpp, the game's race-over
  // test) the game hands back at once (no result screen is drawn: the TV's between-race picture and music), and the state
  // file says intermission with next.stage "results" and the results the game had, written at once (TvEnd). Racers still
  // racing then are rows "running" (results.final false) and take their finishes from the server's live report until
  // the lobby's race is over (then final; the rest DNF). A race the game never saw end (joined too late, its end
  // missed) still goes back when its relay says over, 8 s later at most, as before; a race that ended in the game is
  // never started again.
  std::optional<lobby::MatchStart> tvStart;   // the last race's start (its set-up: course, laps, seats' names)
  std::optional<Effect> tvEffect;             // ... as the session gave it (started again: TvAgain)
  int tvAgain = 0;                            // starts again of that race so far
  std::int64_t tvAgainAt = -1;                // when the next is due (-1 none)
  std::int64_t tvOverSince = -1;              // the race watched seen over on its relay (-1 not yet)
  std::optional<lobby::RaceSnapshot> tvLive;  // the last live snapshot of that race (its results)
  std::optional<tv::Seen::Results> tvResults; // the last race's results, shown between races
  std::string tvResultsOf;                    // ... their match
  std::int64_t tvWroteAt = -1000000;          // the state file's last write (host clock), its text
  std::string tvText, tvWhySaid;
  tv::Phase tvPhaseSaid = tv::Phase::Offline;
  bool tvPhaseKnown = false;
  bool tvReady = false;                       // the TV's picture was ready once (app_lobby_tv_ready)
  std::string tvEndedOf;                      // the last race that ended in the game (TvEnd): never shown again
  std::int64_t tvEndedAt = -1;                // ... when (host clock)
  tv_feed_show tvShow{};                      // the race's last numbers from the game (tv_feed_last), of tvShowOf
  std::string tvShowOf;
  std::vector<int> tvResultSeats;             // tvResults' rows' seats (TvEnd's results: rewritten as finishes come)
  std::map<std::string, lobby::VoteCard> tvCards;   // (each match's vote card: its mode's badge and about)
  std::uint32_t tvLiveSeq = 0;
  bool tvStatusOn = false;                    // the status asked every 5 s while a race is watched (its RaceView)

  void TvStart(const Effect& e)
  {
    const auto& s = *e.start;
    if ((racing && watchingRace && raceMatch == s.matchId) || (pending && pending->matchId == s.matchId))
    {
      Say("tv: the start of match " + s.matchId + " again: the game has that race already");
      return;
    }
    SeatEmblems(s.setup.seats);
    startEmblems.clear();
    startSeatPlayer.clear();
    for (const auto& st : s.setup.seats)
    {
      startEmblems.push_back(st.emblems);
      if (st.playerId)
        startSeatPlayer[st.seat] = *st.playerId;
    }
    if (racing && !watchOver)
    {
      watchOver = true;   // (the game stops the race it watches; the new one is taken at its next title request)
      Say("tv: a new race (" + s.matchId + ") while the game watches " + raceMatch + ": that one is stopped");
    }
    if (!tvStart || tvStart->matchId != s.matchId)
    {
      tvAgain = 0, tvAgainAt = -1, tvOverSince = -1, tvLive.reset();
      tvStart = s;
    }
    tvEffect = e;
    pending = Pending{e.text, e.relayHost, s.matchId, true, false};
    stopAsked = false;
    Say("tv: race start: match " + s.matchId + ", course " + std::to_string(s.setup.course) + ", " +
        std::to_string(s.setup.laps) + " lap(s), " + std::to_string(s.setup.seats.size()) + " seats, relay " + e.relayHost +
        ":" + std::to_string(s.relay.port) + " (watched: handed to the game at its next title request)");
  }

  // the race watched seen over on its relay: on the TV held 8 s at most (the game's own end comes first and hands back at
  // once: TvEnd; a watch whose end the game never sees still goes back); a player's watch stops at once
  bool TvOverHeld(std::int64_t now)
  {
    if (!g_tv.on)
      return true;
    if (tvOverSince < 0)
    {
      tvOverSince = now;
      Say("tv: the race watched (" + raceMatch + ") is over on its relay: the game's own end awaited, 8 s at most");
    }
    return now - tvOverSince >= 8000;
  }

  // a seat of a race's start as the overlay names it: its machine, and its name (names on, a player's seat)
  void TvSeatRow(const lobby::MatchStart& s, int seatNo, tv::Row& row) const
  {
    const lobby::SeatSetup* seat = nullptr;
    for (const auto& st : s.setup.seats)
      if (st.seat == seatNo)
        seat = &st;
    const int machine = seat && !seat->custom ? seat->machine : -1;
    row.machine = seat && seat->custom ? "Custom machine" : machine >= 0 && machine <= 40 ? kTvMachines[machine] : "";
    if (g_tv.names && seat && seat->playerId && !seat->name.empty())   // (a CPU seat: no player)
      row.name = seat->name;
  }

  // The race ended in the game by its mode's rule (the field's status "over"): the game hands back now (no result
  // screen), the results are the game's order and columns at that moment
  void TvEnd()
  {
    const auto& s = *tvStart;
    tvEndedOf = s.matchId, tvEndedAt = NetNowMs();
    watchOver = true;
    tv::Seen::Results r;
    r.course = CourseName(s.setup.course);
    r.mode = TvModeOf(s.matchId);
    r.laps = static_cast<int>(tvShow.laps);
    for (std::uint32_t i = 0; i < tvShow.heads && i < 3; ++i)
      r.heads.emplace_back(tvShow.head[i]);
    tvResultSeats.clear();
    int running = 0;
    for (std::uint32_t i = 0; i < tvShow.count && i < 30; ++i)
    {
      const auto& x = tvShow.rows[i];
      tv::Row row;
      row.place = x.place;
      TvSeatRow(s, x.seat, row);
      if (x.finished)
        row.timeMs = x.time_ms;
      row.ko = x.out != 0;
      row.running = tvShow.laps > 0 && !x.finished && !x.out;   // (a race with no laps is over for everyone at its end)
      running += row.running;
      row.followed = x.seat == tvShow.follow;
      for (std::uint32_t c = 0; c < r.heads.size(); ++c)
        row.cells.emplace_back(x.cells[c]);
      r.rows.push_back(std::move(row));
      tvResultSeats.push_back(x.seat);
    }
    if (running)
      r.final = false;
    tvResults = std::move(r);
    tvResultsOf = s.matchId;
    Say("tv: the race (" + s.matchId + ") is over in the game by its mode's rule (step " + std::to_string(tvShow.steps) +
        "): the game hands back at once (no result screen), the results now: " + std::to_string(tvResults->rows.size()) +
        " rows" + (running ? ", " + std::to_string(running) + " still racing (not final)" : std::string(", final")));
  }

  // TvEnd's results not final: the server's live report's finishes into the rows still racing; final when the lobby's
  // race is over (the rest DNF) or nobody races
  void TvResultsMore(bool lobbyOver)
  {
    if (!tvResults || !tvResults->final || *tvResults->final || tvResultsOf != tvEndedOf)
      return;
    auto& rows = tvResults->rows;
    int running = 0;
    for (std::size_t i = 0; i < rows.size() && i < tvResultSeats.size(); ++i)
    {
      if (!rows[i].running)
        continue;
      if (tvLive)
        for (const auto& x : tvLive->racers)
          if (x.seat == tvResultSeats[i] && (x.state == "finished" || x.state == "out"))
          {
            rows[i].running = false;
            if (x.state == "finished")
              rows[i].timeMs = x.totalMs;
            else
              rows[i].ko = true;
            Say("tv: the results of " + tvResultsOf + ": seat " + std::to_string(x.seat) + " " + x.state +
                (x.state == "finished" ? " in " + std::to_string(x.totalMs) + " ms" : std::string()));
          }
      running += rows[i].running;
    }
    if (running && !lobbyOver)
      return;
    for (auto& row : rows)
      if (row.running)
        row.running = false, row.dnf = true;
    // the places: finished by time first (the game's order for the rest)
    std::vector<std::size_t> order(rows.size());
    for (std::size_t i = 0; i < order.size(); ++i)
      order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
      const bool fa = rows[a].timeMs.has_value() && !rows[a].ko, fb = rows[b].timeMs.has_value() && !rows[b].ko;
      if (fa != fb)
        return fa;
      return fa && *rows[a].timeMs < *rows[b].timeMs;
    });
    std::vector<tv::Row> sorted;
    std::vector<int> seats;
    for (std::size_t k = 0; k < order.size(); ++k)
    {
      sorted.push_back(rows[order[k]]);
      if (order[k] < tvResultSeats.size())
        seats.push_back(tvResultSeats[order[k]]);
    }
    if (tvResults->laps > 0)
      for (std::size_t k = 0; k < sorted.size(); ++k)
        sorted[k].place = static_cast<int>(k + 1);
    rows = std::move(sorted), tvResultSeats = std::move(seats);
    tvResults->final = true;
    Say("tv: the results of " + tvResultsOf + " are final" + (running ? ": " + std::to_string(running) + " not finished (DNF)" : std::string()));
  }

  // the race left by the game while the lobby still races it: started again (TvStart's rule)
  void TvRaceLeft()
  {
    if (!g_tv.on || !session || !tvStart || !tvEffect || tvEndedOf == tvStart->matchId)
      return;   // (a race that ended in the game is never started again: TvEnd handed it back)
    const auto& lo = session->Lobby();
    const bool still = lo && lo->stage == "racing" && lo->race && lo->race->matchId == tvStart->matchId && !lo->race->over;
    if (!still || pending)
      return;
    if (tvAgain >= 3)
    {
      if (tvAgain++ == 3)
        Say("tv: the game left race " + tvStart->matchId + " again: not started again (three times a race)");
      return;
    }
    tvAgainAt = NetNowMs() + (2000LL << tvAgain);
    Say("tv: the game left race " + tvStart->matchId + " while the lobby races it: started again in " +
        std::to_string(2 << tvAgain) + " s");
  }

  // the race's rows as the overlay shows them, from its last live snapshot and its set-up's seats
  tv::Seen::Results TvResultsOf(const lobby::MatchStart& s, const lobby::RaceSnapshot& live) const
  {
    tv::Seen::Results r;
    r.course = CourseName(s.setup.course);
    r.mode = TvModeOf(s.matchId);
    r.laps = s.setup.laps;
    for (const auto& x : live.racers)
    {
      tv::Row row;
      row.place = x.place > 0 ? x.place : x.rank + 1;
      TvSeatRow(s, x.seat, row);
      if (x.state == "finished")
        row.timeMs = x.totalMs;
      row.ko = x.state == "out";
      r.rows.push_back(std::move(row));
    }
    std::sort(r.rows.begin(), r.rows.end(), [](const tv::Row& a, const tv::Row& b) { return a.place < b.place; });
    return r;
  }

  // the mode a match races, as its card named it ("Quick Play" for a plain one)
  std::string TvModeOf(const std::string& matchId) const
  {
    if (session && session->CourseChosen() && session->CourseChosen()->matchId == matchId && session->CourseChosen()->card &&
        !session->CourseChosen()->card->mode.empty())
      return session->CourseChosen()->card->mode;
    return tvModes.count(matchId) ? tvModes.at(matchId) : "Quick Play";
  }
  std::map<std::string, std::string> tvModes;   // (each match's card's mode, kept past the lobby's next vote)

  tv::Seen TvSeen(std::int64_t now) const
  {
    tv::Seen v;
    const bool ready = tvReady;   // (the start's picture, once: a race shown later is no start)
    const bool ended = tvStart && tvEndedOf == tvStart->matchId && raceMatch == tvEndedOf;   // (handed back: TvEnd)
    const bool shown = racing && watchingRace && !ended && (!app_lobby_tv_shown || app_lobby_tv_shown());
    const auto* lo = session && session->Lobby() ? &*session->Lobby() : nullptr;
    // (a race just ended in the game: its results' moment even when the lobby is gone with it, 20 s at most)
    const bool justEnded = tvStart && tvEndedOf == tvStart->matchId && tvEndedAt >= 0 && now - tvEndedAt < 20000;
    v.phase = !ready ? tv::Phase::Starting : shown ? tv::Phase::Race : lo || justEnded ? tv::Phase::Intermission : tv::Phase::Waiting;
    if (session && session->Seated())
      v.playersOnline = session->PlayersOnline();
    const std::int64_t unix = UnixNowMs();
    const auto unixAt = [&](std::int64_t hostMs) { return unix + (hostMs - now); };
    if (lo)
    {
      tv::Seen::Lobby l;
      for (const auto& p : lo->players)
        l.racers += p.watching ? 0 : 1;
      l.capacity = lo->capacity;
      const auto& vote = session->CourseVote();
      const auto& chosen = session->CourseChosen();
      const bool drawn = chosen && vote && chosen->matchId == vote->vote.matchId;
      l.stage = lo->stage == "racing" ? "Racing" : lo->stage == "choosing" ? "Machines"
                : lo->stage == "starting" ? (drawn ? "Draw" : "Course vote") : "Gathering";
      v.lobby = l;
      // what comes next: the vote and its cards, the draw, the machine choice, or the start's countdown
      tv::Seen::Next n;
      if (lo->stage == "starting" && vote)
      {
        n.stage = drawn ? "draw" : "vote";
        if (!drawn)
          n.endsAtMs = unixAt(vote->endsMs);
        const auto& opts = vote->vote.options;
        const std::vector<std::int32_t>* counts = drawn ? &chosen->votes : vote->standing ? &vote->standing->votes : nullptr;
        int total = 0;
        for (std::size_t i = 0; counts && i < counts->size(); ++i)
          total += std::max(0, (*counts)[i]);
        for (std::size_t i = 0; i < opts.size() && i < 8; ++i)
        {
          tv::Card c;
          c.course = opts[i] == -1 ? "Random course" : CourseName(opts[i]);
          const lobby::VoteCard* card = vote->vote.cards && i < vote->vote.cards->size() ? &(*vote->vote.cards)[i] : nullptr;
          c.mode = card && !card->mode.empty() ? card->mode : "Quick Play";
          if (card && card->laps)
            c.laps = *card->laps;
          c.votes = counts && i < counts->size() ? std::max(0, (*counts)[i]) : 0;
          c.chance = total > 0 ? static_cast<double>(c.votes) / total : 1.0 / static_cast<double>(opts.size());
          c.drawn = drawn && static_cast<std::size_t>(chosen->winner) == i;
          n.cards.push_back(std::move(c));
        }
        if (drawn)
        {
          n.course = CourseName(chosen->course);
          n.mode = chosen->card && !chosen->card->mode.empty() ? chosen->card->mode : "Quick Play";
          if (chosen->card && chosen->card->laps)
            n.laps = *chosen->card->laps;
        }
        v.next = std::move(n);
      }
      else if (lo->stage == "choosing" && session->Choice())
      {
        const auto& ch = *session->Choice();
        n.stage = "machines";
        n.endsAtMs = unixAt(ch.endsMs);
        n.course = CourseName(chosen && chosen->matchId == ch.choose.matchId ? chosen->course : ch.choose.course);
        n.mode = chosen && chosen->matchId == ch.choose.matchId && chosen->card && !chosen->card->mode.empty() ? chosen->card->mode : "Quick Play";
        if (chosen && chosen->matchId == ch.choose.matchId && chosen->card && chosen->card->laps)
          n.laps = *chosen->card->laps;
        v.next = std::move(n);
      }
      else if (lo->stage == "forming" && session->StartsAtMs())
      {
        n.stage = "soon";
        n.endsAtMs = unixAt(*session->StartsAtMs());
        v.next = std::move(n);
      }
    }
    if (tvStart && !ended && (shown || (racing && watchingRace)))
    {
      const std::string& id = tvStart->matchId;
      tv::Seen::Race r;
      r.course = CourseName(tvStart->setup.course);
      r.mode = TvModeOf(id);
      const bool numbers = tvShowOf == id && raceMatch == id;   // (the game's numbers of this race)
      r.laps = numbers ? static_cast<int>(tvShow.laps) : tvStart->setup.laps;
      r.racers = static_cast<int>(tvStart->setup.seats.size());
      // the mode's words: its vote card's (badge, about), the server's view of the race (badge, progress, length)
      const lobby::RaceView* view = nullptr;
      for (const auto& x : served.races)
        if (x.id == id)
          view = &x;
      if (const auto c = tvCards.find(id); c != tvCards.end())
        r.badge = c->second.badge.value_or(""), r.about = c->second.about.value_or("");
      if (r.badge.empty() && view && view->badge)
        r.badge = *view->badge;
      if (view && view->progress && !view->progress->kind.empty() && view->progress->kind != "score_leader")
      {
        r.progress = view->progress->kind;
        if (r.progress == "time_left" && view->progress->lengthMs && *view->progress->lengthMs > 0)
          r.lengthMs = *view->progress->lengthMs;
      }
      else if (numbers && tvShow.laps > 0)
        r.progress = "laps";
      if (numbers && tvShow.start_lives > 0)
        r.lives = tvShow.start_lives;
      if (numbers)
        r.live = tv_feed_field_json(tvShow, "race", tvLiveSeq);
      v.race = r;
    }
    if (tvResults)
      v.results = tvResults;
    // the moment a race ends in the game, and until the lobby says what comes next: its results ("results")
    if (!v.next && !shown && tvResults && tvStart && tvResultsOf == tvStart->matchId && (lo || justEnded))
    {
      tv::Seen::Next n;
      n.stage = "results";
      v.next = std::move(n);
    }
    if (app_lobby_tv_music && !shown)   // (the TV's own music between races: a race plays its own)
    {
      const char* kind = "";
      const char* title = app_lobby_tv_music(&kind);
      if (title && *title)
        v.music = tv::Seen::Music{title, kind ? kind : ""};
    }
    return v;
  }

  // Piconet TV's restart point (app_tv.c, --tv-restart-mib / --tv-restart-hours): no race in the game nor held for it
  // nor due again, and no race about to start: no lobby (the waiting picture), a lobby gathering with no start's
  // countdown, or a course vote with 10 s or more left (the vote's rest, the draw and the machines still ahead: a TV
  // started again is back in about 3 s (its log's "phase waiting" 1.8 s after the start on the Linux PC), before the
  // race, or else joins it running as any watcher). Never during a race or its results (the game's race and its results,
  // 8 s past the relay's end, are `racing` here). 1 and what the point is in `why`; 0 not now
  // `between`: also any moment between two races (back-to-back races with quick votes leave no quiet point): the
  // lobby's next race not yet in the game; a TV started again then joins it running, as any watcher
  bool TvQuiet(std::string* why, bool between) const
  {
    if (!tvReady || racing || pending || tvAgainAt >= 0 || !session)
      return false;
    const auto& lo = session->Lobby();
    if (!lo)
    {
      *why = "no lobby to watch (the waiting picture)";
      return true;
    }
    if (lo->stage == "forming" && !session->StartsAtMs())
    {
      *why = "the lobby gathers, no start counted down";
      return true;
    }
    const auto& vote = session->CourseVote();
    const auto& chosen = session->CourseChosen();
    const bool drawn = chosen && vote && chosen->matchId == vote->vote.matchId;
    if (lo->stage == "starting" && vote && !drawn && vote->endsMs - NetNowMs() >= 10000)
    {
      *why = "the course vote has " + std::to_string((vote->endsMs - NetNowMs()) / 1000) + " s left";
      return true;
    }
    if (between)
    {
      *why = "between races (the lobby " + lo->stage + ", its next race not in the game yet)";
      return true;
    }
    return false;
  }
  bool tvRestart = false;   // the program ends to be started again (app_lobby_tv_restarting): the file says starting

  // once a frame: the race's last snapshot kept, its results made at its end, a start again when due, the state file
  void TvFrame(bool ending = false)
  {
    if (!g_tv.on)
      return;
    const std::int64_t now = NetNowMs();
    if (session && tvStart)
    {
      if (const auto& live = session->Live(); live && live->matchId == tvStart->matchId)
        tvLive = live->snapshot;
      const auto& chosen = session->CourseChosen();
      if (chosen && chosen->card && !chosen->card->mode.empty())
        tvModes[chosen->matchId] = chosen->card->mode;
      if (chosen && chosen->card)
        tvCards[chosen->matchId] = *chosen->card;
      // the game's numbers of the race it shows (the feed's last field), and the race's end by its mode's rule
      if (racing && watchingRace && raceMatch == tvStart->matchId && tv_feed_last(&tvShow))
      {
        tvShowOf = raceMatch, ++tvLiveSeq;
        if (tvShow.status == 3 && tvEndedOf != raceMatch)
          TvEnd();
      }
      // the race over (the lobby moved on from it, or its relay's end): its results from its last snapshot
      const auto& lo = session->Lobby();
      const bool over = !lo || !lo->race || lo->race->matchId != tvStart->matchId || lo->race->over || lo->stage != "racing";
      TvResultsMore(over);
      if (over && tvLive && tvResultsOf != tvStart->matchId && !tvLive->racers.empty())
      {
        tvResults = TvResultsOf(*tvStart, *tvLive);
        tvResultsOf = tvStart->matchId;
        Say("tv: the results of race " + tvStart->matchId + ": " + std::to_string(tvResults->rows.size()) + " rows" +
            (g_tv.names ? "" : " (no names: --tv-names off)"));
      }
    }
    if (tvAgainAt >= 0 && now >= tvAgainAt && tvEffect && !pending && !racing)
    {
      tvAgainAt = -1;
      ++tvAgain;
      const auto& s = *tvEffect->start;
      pending = Pending{tvEffect->text, tvEffect->relayHost, s.matchId, true, false};
      Say("tv: race " + s.matchId + " started again (" + std::to_string(tvAgain) + " of 3)");
    }
    tvReady = tvReady || !app_lobby_tv_ready || app_lobby_tv_ready();
    // the public status while a race is watched: its RaceView (the mode's progress, the clock's length, the badge)
    if (const bool want = racing && watchingRace; want != tvStatusOn)
      tvStatusOn = want, feed.Watch(want);
    if (g_tv.statePath.empty())
      return;
    tv::Seen seen = TvSeen(now);
    if (ending)   // (a restart's end: the next start's preparing, not the stream's end)
      seen.phase = tvRestart ? tv::Phase::Starting : tv::Phase::Offline, seen.race.reset();
    if (!tvPhaseKnown || seen.phase != tvPhaseSaid)
    {
      Say(std::string("tv: phase ") + tv::PhaseName(seen.phase));
      tvPhaseSaid = seen.phase, tvPhaseKnown = true;
    }
    // written at once when anything but the race's live numbers changes (the phase, next.stage, the results), else once a
    // second (race.live: the feed has them every frame)
    std::string body;
    {
      tv::Seen key = seen;
      if (key.race)
        key.race->live.clear();
      body = tv::Json(key, 0);
    }
    if (!ending && body == tvText && now - tvWroteAt < 1000)
      return;
    std::string why;
    if (!tv::Write(g_tv.statePath, tv::Json(seen, UnixNowMs()), &why))
    {
      if (why != tvWhySaid)
        Say("tv: the state file " + g_tv.statePath + " was not written: " + why);
      tvWhySaid = why;
      return;
    }
    tvWhySaid.clear();
    tvText = body, tvWroteAt = now;
  }

  // The strip's picture (pictureWanted above): its race over in the lobby (or another race, or no lobby) lets it go; asked
  // while the view wants it and the lobby's race runs without the player (WatchRunningRace's own rule: not raced by them,
  // nor theirs to rejoin), never while the game has or runs a race, nor while SPECTATE has asked the watch for the game
  void PictureFrame()
  {
    const auto& lo = session->Lobby();
    if (!pictureAsked.empty() && (!lo || !lo->race || lo->race->matchId != pictureAsked || lo->race->over))
      PictureStop("its race is over in the lobby");
    // (render1-vk152, race-shown.md "Session 4") the Quick Play card's preview of this lobby's running race, held when the
    // player joined (JOIN on the card: the program's view of it goes on, app_hero_handover): the lobby's picture from here.
    // The relay keeps feeding the preview's token after its owner joins (session 3's relay test): no member seat is asked,
    // the race is joined once from the first preview to its end
    if (pictureAsked.empty() && !picture && !pending && !racing && lo && lo->race && !lo->race->over)
      if (const auto& held = session->PreviewStartHeld();
          held && held->lobbyId == lo->lobbyId && held->matchId == lo->race->matchId)
      {
        picture = Pending{held->text, held->relayHost, held->matchId, true, false};
        Effect e;
        e.kind = Effect::Kind::StartRace;
        e.start = held->start, e.text = held->text, e.relayHost = held->relayHost, e.matchId = held->matchId, e.spectate = true;
        pictureStart = std::move(e);
        pictureAsked = held->matchId;
        Say("the lobby's picture: the card's preview of the lobby's running race " + pictureAsked +
            " goes on into the lobby (its token, no member seat asked: one join of that race)");
      }
    if (!pictureWanted || watchWanted || pending || racing || !pictureAsked.empty() || !lo || !lo->race || lo->race->over)
      return;
    if (session->WatchRunningRace())
    {
      pictureAsked = lo->race->matchId;
      Say("the lobby's picture: the member's spectator seat asked for the lobby's running race " + pictureAsked +
          " (the server previews only from outside a lobby); the next race is raced");
    }
  }
  // the picture's race let go: the session's spectator race (a start never run by the game) closed and the server told the
  // player races the next race. Not once its start went to the game (PictureToGame: nothing asked or held here then)
  void PictureStop(const std::string& why)
  {
    if (pictureAsked.empty() && !picture)
      return;
    Say("the lobby's picture lets race " + pictureAsked + " go (" + why + ")" + (picture ? "" : ": its start had not come"));
    if (session)
    {
      const auto& r = session->CurrentRace();
      if (r && r->spectate && r->start.matchId == pictureAsked && !pending && !racing)
        session->RaceOver();   // (a spectator's race: closed here, nothing sent)
      if (!watchWanted)
        session->StopWatching();
    }
    picture.reset(), pictureStart.reset();
    pictureAsked.clear();
    pictureSpectate = false;
  }
  // THE REVERSE OF JOIN's HAND-OVER (render1-vk169, flow-map.md finding 5): the player leaves the lobby while the
  // program's view runs its race (the lobby's picture, held: the strip's, the card's JOINed, or the one SPECTATE gave back
  // at the way back's cut). The race goes on: its start is held by the session as a preview's (the card's view of the
  // lobby from outside is that race: app_views.c sees the start held for it, app_lobby_preview_start; a JOIN again takes it as the lobby's picture in
  // PictureFrame). The relay feeds a spectator's token until the token's own silence, whoever left (flow-map.md "THE
  // RELAY TEST"): no seat asked, nothing sent. Without a view of it nothing is held (the picture lets go as before)
  void PictureHandBack()
  {
    if (!session)
      return;
    const auto& lo = session->Lobby();
    if (!picture || !pictureStart || !pictureStart->start || pending || racing || !lo || !lo->race || lo->race->over ||
        lo->race->matchId != pictureAsked)
      return;
    session->HoldPreview(LobbySession::PreviewHeld{lo->lobbyId, pictureAsked, picture->match, picture->relayHost,
                                                   *pictureStart->start});
    Say("the lobby's picture: the player leaves lobby " + lo->lobbyId + " while the view runs its race " + pictureAsked +
        ": it goes on as the card's preview (held as a preview's start: no new join, nothing asked)");
    picture.reset(), pictureStart.reset();
    pictureAsked.clear();
    pictureSpectate = false;
  }
  // SPECTATE asked while the picture has the lobby's race: its start, held, is the game's now (the same spectator place;
  // the game joins the relay with it and catches up from frame 0 under its world change); asked but not come: it goes to
  // the game when it comes (StartRace: watchWanted)
  void PictureToGame()
  {
    std::optional<Effect> start = std::move(pictureStart);
    const bool held = picture && start && !pending && !racing;
    picture.reset(), pictureStart.reset();
    pictureAsked.clear();
    if (held)
    {
      Say("SPECTATE: the picture's race " + start->matchId + " is the game's now (its held start: no second ask of the server)");
      StartRace(*start);   // (watchWanted is set: the game's, as a WatchStart that came now)
    }
  }

  // the board's snapshot as Launcher.Core's BoardSnapshots.ToRace makes it (null when it names more racers than a
  // race has), reported when new and 100 ms after the last report (AppState.StartRace)
  void ReportRace(bool now_anyway)
  {
    if (!racing || !session || !app_lobby_board_reader)
      return;
    app_lobby_snapshot b;
    if (!app_lobby_board_reader(&b) || b.serial == 0)
      return;
    const std::int64_t now = NetNowMs();
    if (!now_anyway && (b.serial == lastSerial || now - lastReportMs < 100))
      return;
    lastSerial = b.serial;
    lastReportMs = now;
    if (b.count > 30 || b.local_seat >= 30 || b.frame > static_cast<std::uint32_t>(INT_MAX))
      return;
    static constexpr std::uint32_t kMaxMs = 86400000;   // RacerLive.MaxMs
    const auto ms = [](std::uint32_t v) { return static_cast<std::int32_t>(std::min(v, kMaxMs)); };
    lobby::RaceSnapshot r;
    r.frame = static_cast<std::int32_t>(b.frame);
    r.localSeat = static_cast<std::int32_t>(b.local_seat);
    for (std::uint32_t i = 0; i < b.count; ++i)
    {
      const app_lobby_racer& x = b.racers[i];
      lobby::RacerLive l;
      l.seat = x.seat, l.rank = x.rank, l.lap = x.lap, l.lapMs = ms(x.lap_ms), l.totalMs = ms(x.total_ms);
      if (x.flags & 1)
        l.bestLapMs = ms(x.best_lap_ms);
      l.speed = x.speed, l.energy = x.energy, l.maxEnergy = x.max_energy, l.kos = x.kos, l.topSpeed = x.top_speed;
      l.state = x.state == 1 ? "finished" : x.state == 2 ? "out" : "racing";
      l.x = x.x, l.y = x.y, l.z = x.z, l.distance = x.distance;
      l.place = std::min<std::int32_t>(x.place, 30);
      if (x.flags & 2)
        l.score = x.score;
      r.racers.push_back(std::move(l));
    }
    if (b.score_kind == 1)
    {
      r.scoreKind = "points";
      r.scoreLabel = std::string(reinterpret_cast<const char*>(b.score_label), std::min<std::uint32_t>(b.score_label_length, 16));
    }
    else if (b.score_kind == 2)
      r.scoreKind = "metres";
    // the race's laps now (a mode may change them, api 0.7.60; none in a race with no finish line): the Quick Play
    // page's "of N" follows them
    if (b.laps >= 1 && b.laps <= 99)
      r.laps = static_cast<std::int32_t>(b.laps);
    session->Report(r);
    // the log: the local racer every 10 s (tests read the race's course from it)
    if (now - lastSaidMs >= 10000)
    {
      lastSaidMs = now;
      for (const auto& x : r.racers)
        if (x.seat == r.localSeat)
          Say("report: step " + std::to_string(r.frame) + ", seat " + std::to_string(x.seat) + " lap " +
              std::to_string(x.lap) + " rank " + std::to_string(x.rank) + " " + x.state + ", " +
              std::to_string(static_cast<int>(x.speed)) + " km/h, " + std::to_string(x.totalMs) + " ms" +
              (session->CurrentRace() ? "" : " (no race in the session)"));
    }
    lastReport = r;
  }
  std::optional<lobby::RaceSnapshot> lastReport;
  std::int64_t lastSaidMs = 0;

  // READY (the menus' link): the start vote as the player set it (yes by default), sent once a gathering of a lobby
  // has its vote open (LobbyState.votingOpen), and again when the player changes it
  void Ready()
  {
    if (!session || !config.idle)
      return;
    CpuVote();
    const auto& l = session->Lobby();
    if (!l || l->stage != "forming" || !l->votingOpen)
    {
      if (!l || l->stage != "forming")
        voteSentFor.clear(), customReady = false, voteCounted = voteAsking = false;   // (the next gathering votes again
                                                                                     // from none; a custom one unticked)
      return;
    }
    const bool wantReady = ReadyWord();
    const std::string key = l->lobbyId + (wantReady ? "+" : "-");
    if (voteSentFor == key)
      return;
    if (voteSentFor.empty() && !wantReady)
    {
      voteSentFor = key;       // (no vote is a no: nothing to send)
      return;
    }
    voteSentFor = key;
    session->VoteStart(wantReady);
    voteAsked = wantReady, voteAskedAt = session->LobbyStates(), voteAsking = true;
    Say(std::string("start vote: ") + (wantReady ? "yes" : "no"));
    Effects();
  }

  // CPU racers (the menus' link): the player's CPU tick, which the server keeps (piconet-service fix/cpu-vote-standing:
  // taken in any stage of the lobby, kept from race to race, decided when the race's seats are). Sent once the player
  // is in a lobby when it is yes, at once when the player changes it, whatever the stage (a Quick Play lobby gathers for
  // a few milliseconds only: READY is ticked by default), and again each time the lobby gathers (a server from before
  // took it only then and cleared it at each race's end; a watch clears it). A server from before answers a tick sent
  // outside gathering with "not in a forming lobby": this needs that server change live first.
  void CpuVote()
  {
    const auto& l = session->Lobby();
    const bool forming = l && l->stage == "forming";
    if (!l || (forming && !cpuWasForming))
      cpuSentFor.clear();   // (out of a lobby, or it gathers again: the tick goes again)
    cpuWasForming = forming;
    if (!l || !CpuVoting())
      return;
    const std::string key = l->lobbyId + (wantCpu ? "+" : "-");
    if (cpuSentFor == key)
      return;
    if (cpuSentFor.empty() && !wantCpu)
    {
      cpuSentFor = key;   // (no vote is a no)
      return;
    }
    cpuSentFor = key;
    session->VoteCpuFill(wantCpu);
    Say(std::string("CPU vote: ") + (wantCpu ? "yes" : "no"));
    Effects();
  }

  // the course vote, the CPU vote and the machine choice as the screens show them (the launcher's
  // LobbyViewModel.Stages ShowVote, its CPU vote, LobbyViewModel.Machine ShowChoice)
  void Votes(menu_online_view* v, const lobby::LobbyState& lo)
  {
    const std::int64_t now = NetNowMs();
    v->vote_mine = v->drawn = v->choice_sent = -1;
    // the members who race the next match: not watching, not out in a race the lobby moved on from
    int present = 0;
    for (const auto& p : lo.players)
      present += !p.watching && !(p.racing && lo.stage == "forming");
    if (const auto& cv = session->CourseVote())
    {
      const auto& vote = cv->vote;
      v->vote = 1;
      Copy(v->vote_match, sizeof v->vote_match, vote.matchId);
      const auto& chosen = session->CourseChosen();
      const bool drawn = chosen && chosen->matchId == vote.matchId;
      const std::vector<std::int32_t>* counts = drawn ? &chosen->votes : cv->standing ? &cv->standing->votes : nullptr;
      for (std::size_t i = 0; i < vote.options.size() && v->nopt < MO_OPTIONS; i++)
      {
        mo_option& o = v->opt[v->nopt++];
        const lobby::VoteCard* card = vote.cards && i < vote.cards->size() ? &(*vote.cards)[i] : nullptr;
        PutOption(o, vote.options[i], card);
        o.votes = counts && i < counts->size() ? std::max(0, (*counts)[i]) : 0;
      }
      v->vote_ms = static_cast<std::int32_t>(std::max<std::int64_t>(0, cv->endsMs - now));
      v->vote_mine = cv->mine ? *cv->mine : -1;
      v->voted = cv->standing ? static_cast<std::int32_t>(cv->standing->voted.size()) : 0;
      v->voters = present;
      if (drawn && chosen->winner >= 0 && chosen->winner < v->nopt)
      {
        v->drawn = chosen->winner;
        // "Random course" won: the card turns into the course it drew (and its card, a spicy one perhaps)
        const lobby::VoteCard* card = chosen->card ? &*chosen->card
                                    : vote.cards && static_cast<std::size_t>(chosen->winner) < vote.cards->size()
                                        ? &(*vote.cards)[chosen->winner] : nullptr;
        const int votes = v->opt[v->drawn].votes;
        PutOption(v->opt[v->drawn], chosen->course, card);
        v->opt[v->drawn].votes = votes;
      }
    }
    // CPU racers: "n of m", m the votes a start takes (more than half of the members present: StartVotesNeeded)
    if (lo.stage == "forming" && CpuVoting())
    {
      int members = 0;
      for (const auto& p : lo.players)
        members += !p.racing && !p.watching;
      v->cpu_vote = 1, v->cpu_votes = lo.cpuFillVotes, v->cpu_needed = members / 2 + 1;
    }
    // the lobby page C's CPU RACERS row in any stage (menu_lobby.c): the same count, the lobby's members
    if (CpuVoting())
    {
      int members = 0;
      for (const auto& p : lo.players)
        members += !p.watching;
      v->cpu_any = 1, v->cpu_votes_now = lo.cpuFillVotes, v->cpu_needed_now = members / 2 + 1;
    }
    v->my_cpu = wantCpu;
    if (lo.statPack)   // as shown: "GX Unleashed v5" (the version, where the server says one: lobby_checks.cpp)
      Copy(v->pack, sizeof v->pack, lo.statPack->version ? lo.statPack->name + " v" + *lo.statPack->version : lo.statPack->name);
    if (session->ChoiceOpen())
    {
      const auto& c = *session->Choice();
      v->choice = 1;
      Copy(v->choice_match, sizeof v->choice_match, c.choose.matchId);
      v->choice_ms = static_cast<std::int32_t>(std::max<std::int64_t>(0, c.endsMs - now));
      v->choice_course = c.choose.course;
      for (int m : c.choose.machines)
        if (v->nmachine < MO_MACHINES)
          v->machine[v->nmachine++] = m;
      v->choice_start = c.start.machine;
      v->choice_sent = c.mine ? c.mine->machine : -1;
      v->choice_custom = session->RacerNow().custom && !c.choose.customsOff;
      v->choice_total_ms = std::max(0, c.choose.durationMs);
      v->mode_sets = c.choose.modeSets;
    }
  }

  // a member's custom lobby fields (LobbyViewModel.ShowSeats: Host, Kickable, OnTeam)
  void CustomSeat(mo_player& o, const lobby::LobbyState& lo, const lobby::PlayerInfo* p) const
  {
    o.team = -1;
    Copy(o.team_word, sizeof o.team_word, "No team");
    if (!lo.custom || !p)
      return;
    const auto& me = session->PlayerId();
    o.host = lo.hostId && p->id == *lo.hostId;
    o.kickable = session->IsHost() && !(me && p->id == *me);
    if (p->team)
    {
      o.team = *p->team;
      Copy(o.team_word, sizeof o.team_word, rules::TeamWord(*p->team));
    }
    o.team_changes = lo.stage == "forming" && (session->IsHost() || (me && p->id == *me));
  }

  // the custom lobbies' part of the view (menu_online.h): the Online page's line, the browser, the editor, the lobby's
  // bar; the rows' caches for menu_online_custom_lobby and menu_online_rule
  void CustomView(menu_online_view* v)
  {
    browserRows.clear(), editorRows.clear(), lobbyRuleRows.clear();
    if (session->HasList())
    {
      Copy(v->custom_line, sizeof v->custom_line, LobbiesWord(session->Lobbies().size()));
      for (const auto& l : session->Lobbies())
      {
        const auto r = rules::RowOf(l, QuickPlay());
        mo_custom_lobby o;
        std::memset(&o, 0, sizeof o);
        Copy(o.id, sizeof o.id, r.id), Copy(o.name, sizeof o.name, r.name), Copy(o.host, sizeof o.host, r.host);
        Copy(o.count, sizeof o.count, r.count), Copy(o.stage, sizeof o.stage, r.stage), Copy(o.rules, sizeof o.rules, r.rules);
        o.locked = r.locked, o.racing = r.racing, o.phase = StageOf(l.stage);
        browserRows.push_back(o);
      }
    }
    v->browsing = session->Browsing();
    v->ncustom = static_cast<std::int32_t>(browserRows.size());
    v->custom_empty = session->PlayerId() && session->HasList() && browserRows.empty();
    Copy(v->custom_status, sizeof v->custom_status, session->PlayerId() ? "" : "Connecting");
    Copy(v->custom_notice, sizeof v->custom_notice, customNotice);
    v->awaiting = awaiting;
    v->official_modes = static_cast<std::int32_t>(session->OfficialModes().size());
    if (editor)
    {
      v->editor = editorFace;
      const auto rows = EditorRows();
      for (std::size_t i = 0; i < rows.size(); ++i)
      {
        mo_rule_row o;
        std::memset(&o, 0, sizeof o);
        PutRow(o, *editor->Find(rows[i].id));
        {   // the row's stable name (the driver's tree keys the row by it; never shown)
          using W = rules::RowId;
          const auto& id = rows[i].id;
          const std::string k = id.where == W::Name       ? "name"
                                : id.where == W::Password ? "password"
                                : id.where == W::Locked   ? "locked"
                                : id.where == W::ModeRow  ? "mode"
                                : id.where == W::Param    ? "param" + std::to_string(id.index)
                                : id.where == W::PackFile ? "pack_file"
                                : id.where == W::Rule     ? id.rule
                                                          : "no_settings";
          Copy(o.key, sizeof o.key, k);
        }
        Copy(o.heading, sizeof o.heading, rows[i].heading);
        o.group_start = rows[i].start, o.later = rows[i].later, o.panel = rows[i].panel;
        if (rows[i].id.where == rules::RowId::Rule && rows[i].id.rule == host_rules::COURSE_SELECT.name)
          v->editor_picking_row = static_cast<std::int32_t>(i);
        editorRows.push_back(o);
      }
      v->editor_rows = static_cast<std::int32_t>(editorRows.size());
      v->editor_picking = editor->Picking();
      v->editor_name_valid = editor->NameValid();
      Copy(v->editor_summary, sizeof v->editor_summary, editor->Summary());
      Copy(v->editor_mode, sizeof v->editor_mode, editor->ModeName());
      Copy(v->editor_about, sizeof v->editor_about, editor->ModeAbout());
      Copy(v->editor_mode_file, sizeof v->editor_mode_file, editor->FileChosen() ? editor->File()->file : std::string());
      v->editor_mode_served = editor->ServedChosen();
      Copy(v->editor_mode_note, sizeof v->editor_mode_note, modeNote);
      v->editor_mode_reading = modeReading ? 1 : 0;
    }
    const auto& lo = session->Lobby();
    v->cpu_fill = lo ? CpuFill() : MO_CPU_VOTE;
    if (!lo || !lo->custom)
      return;
    v->custom = 1;
    Copy(v->custom_name, sizeof v->custom_name, session->CustomName());
    v->custom_locked = session->CustomLocked();
    for (const auto& p : lo->players)
      if (lo->hostId && p.id == *lo->hostId)
        Copy(v->host_name, sizeof v->host_name, p.name);
    v->is_host = session->IsHost();
    v->host_can_edit = HostCanEdit();
    const lobby::LobbyRules* r = lo->rules ? &*lo->rules : nullptr;
    const std::string summary = rules::Summary(r, QuickPlay());
    Copy(v->rules_summary, sizeof v->rules_summary, summary.empty() ? "Quick Play rules" : summary);
    // All rules (LobbyViewModel.Panels: the first group alone, the rest together)
    const auto groups = rules::AllRules(r, QuickPlay());
    for (std::size_t g = 0; g < groups.size(); ++g)
      for (std::size_t i = 0; i < groups[g].rows.size(); ++i)
      {
        mo_rule_row o;
        std::memset(&o, 0, sizeof o);
        PutRow(o, groups[g].rows[i]);
        if (i == 0)
          Copy(o.heading, sizeof o.heading, groups[g].heading), o.group_start = 1;
        o.panel = g > 0, o.later = g > 1;
        lobbyRuleRows.push_back(o);
      }
    v->rules_rows = static_cast<std::int32_t>(lobbyRuleRows.size());
    if (const auto& refusal = session->LobbyRefusal())
      Copy(v->lobby_notice, sizeof v->lobby_notice, rules::RefusalText(refusal->code));
    v->teams = TeamsOf(*lo);
  }

  // A lobby's race seen over by this game (quick::When's overForMs): ms since it first was, -1 not seen over. Over: the
  // status says nobody still races it (RaceView.endsInMs 0), or it is the player's own lobby's race and the server says
  // it is over on its relay (LobbyRace.over). Once over it stays over; forgotten with the race (Status's prune).
  std::map<std::string, std::int64_t> raceOverSeen;
  static inline const std::optional<lobby::LobbyState> noLobby{};
  std::int64_t OverFor(const lobby::LobbyView& l, const lobby::RaceView* r, std::int64_t now)
  {
    const auto& lo = session ? session->Lobby() : noLobby;
    const bool own = lo && lo->lobbyId == l.id && lo->race;
    const std::string id = l.raceId ? *l.raceId : own ? lo->race->matchId : std::string();
    if (id.empty())
      return -1;
    const bool over = (r && r->id == id && r->endsInMs && *r->endsInMs == 0) || (own && lo->race->matchId == id && lo->race->over);
    auto i = raceOverSeen.find(id);
    if (i == raceOverSeen.end() && over)
    {
      i = raceOverSeen.emplace(id, now).first;
      Say("race " + id + " of lobby " + l.id + " seen over: YOU RACE IN counts down from the results' most (" +
          std::to_string(quick::kResultsMostMs / 1000) + " s), then the next match's clocks");
    }
    return i == raceOverSeen.end() ? -1 : now - i->second;
  }
  void RaceOverPrune()
  {
    const auto& lo = session ? session->Lobby() : noLobby;
    for (auto i = raceOverSeen.begin(); i != raceOverSeen.end();)
    {
      bool kept = lo && lo->race && lo->race->matchId == i->first;
      for (const auto& r : served.races)
        kept |= r.id == i->first;
      i = kept ? std::next(i) : raceOverSeen.erase(i);
    }
  }

  std::int32_t refusedCount = 0;   // (menu_online_view.refused_count: every link's refusals)
  int refusalsSeen = 0;            // ... the session's JoinRefusals() counted so far (0 at each new link's session)
  std::string choiceSaid;          // the machine choice's count as last said ("n of m")

  void View(menu_online_view* v)
  {
    std::memset(v, 0, sizeof *v);
    v->server = session && session->PlayerId() ? 2 : 1;
    Copy(v->server_name, sizeof v->server_name, session && session->ServerName() ? *session->ServerName() : config.server);
    v->status_ok = statusOk, v->status_failed = statusFailed;
    v->starts_in_ms = -1;
    v->course = -1;
    v->vote_mine = v->drawn = v->choice_sent = -1;
    v->leader_ms = -1;
    v->next_ms = v->race_ends_ms = -1;
    const std::string line = config.line.value_or("");
    const bool ends = session && session->Avatars();   // (a server of the last facts: it says a race's end where known)
    const std::int64_t now = NetNowMs();
    std::map<std::string, const lobby::RaceView*> races;
    if (statusOk)
    {
      for (const auto& r : served.races)
        races[r.id] = &r;
      // (render1-vk173) a lobby the server has said is gone is in no list (LobbySession::Gone), whatever the status says
      const auto gone = [&](const lobby::LobbyView& l) { return session && session->Gone(l.id); };
      for (const auto& l : served.lobbies)
        if (!gone(l))
          v->nlobby_all++, v->racing_all += l.racing;   // (the Quick Play page's head: every lobby, past the list's cap)
      for (const auto& l : served.lobbies)
      {
        if (v->nlobby >= MO_LOBBIES)
          break;
        if (gone(l))
          continue;
        mo_lobby& o = v->lobby[v->nlobby++];
        o.number = lobbyNumbers.Shown(l.id, l.number), o.leader_ms = -1, o.knocked = -1, o.ping_ms = -1, o.leader_machine = -1;
        o.progress = MO_PROGRESS_LAPS, o.left_ms = o.length_ms = o.left = o.out = o.score_machine = -1;
        Copy(o.id, sizeof o.id, l.id);
        o.players = static_cast<std::int32_t>(l.players.size()), o.capacity = l.capacity, o.racing = l.racing;
        o.stage = StageOf(l.stage);
        o.course = -1;
        // (a lobby of another line, or of no line and another build, is no lobby to this game: the server answers
        // its join and its preview no_such_lobby; the page shows it faded, its version said, never joined or previewed)
        o.joinable = quick::Joinable(l, line, config.build);
        Copy(o.line, sizeof o.line, !o.joinable && l.line ? *l.line : std::string());
        const lobby::RaceView* rv = l.raceId && races.count(*l.raceId) ? races[*l.raceId] : nullptr;
        QuickPageWhen(o, l, served, rv, now - statusAt, ends, OverFor(l, rv, now));
        // the lobby's relay: this game's round trip to it, and its region while it has no race to say it
        o.ping_ms = l.relay ? relayPings.Ms(*l.relay, now) : -1;
        for (const auto& rv : served.relays)
          if (l.relay && rv.id == *l.relay && !(l.raceId && races.count(*l.raceId)))
            std::snprintf(o.region, sizeof o.region, "%s", RegionWords(rv.region));
        // its racers (faces: their avatars; the player themself by their name and tag), then its race's CPUs
        for (const auto& r : l.players)
          if (o.nracer < MO_LOBBY_RACERS)
          {
            mo_racer& x = o.racer[o.nracer++];
            Copy(x.name, sizeof x.name, r.name);
            Copy(x.tag, sizeof x.tag, r.tag.value_or(""));
            PutAvatar(r.avatar, r.tag.value_or(""), false, x.avatar, x.avatar_state);
            x.me = session && session->Tag() && r.tag && *r.tag == *session->Tag() && r.name == config.racer.name;
            x.cpu_machine = -1;
          }
        if (l.raceId && races.count(*l.raceId) && races[*l.raceId]->cpuMachines)
          for (const int m : *races[*l.raceId]->cpuMachines)
            if (o.nracer < MO_LOBBY_RACERS)
            {
              mo_racer& x = o.racer[o.nracer++];
              x.cpu_machine = m, x.avatar_state = MO_AVATAR_NONE;
            }
        if (l.raceId && races.count(*l.raceId))
        {
          const auto& r = *races[*l.raceId];
          o.course = r.course, o.laps = r.live ? LiveLaps(*r.live, r.laps) : r.laps;
          Copy(o.course_name, sizeof o.course_name, r.courseName);
          if (r.live)
            o.lap = LeaderLap(*r.live, o.laps);
          QuickPageFacts(o, r);   // (the Quick Play page's: menu_quick.c)
          quick::Progress(o, r, now - statusAt);
        }
      }
    }
    Copy(v->told, sizeof v->told, told.text);
    v->told_id = told.id;
    v->told_ms = told.text.empty() ? 0 : static_cast<std::int32_t>(std::min<std::int64_t>(NetNowMs() - told.at, INT_MAX));
    v->told_race = !told.text.empty() && told.race && racing;
    v->told_home = !told.text.empty() && told.home;
    if (banner.on && banner.tier < 2 && NetNowMs() - banner.at >= kBannerMs)
      banner.on = false;   // (a notice's banner: its time is up)
    if (banner.on)
    {
      Copy(v->banner, sizeof v->banner, banner.text);
      v->banner_tier = banner.tier, v->banner_stays = banner.tier >= 2;
      v->banner_ms = static_cast<std::int32_t>(std::min<std::int64_t>(NetNowMs() - banner.at, INT_MAX));
    }
    v->banner_id = banner.serial;
    v->notice_flash = noticeFlash, v->notice_tone = noticeTone;
    if (statusOk && served.motd)
    {
      Copy(v->motd, sizeof v->motd, served.motd->text);
      v->motd_tier = TierOf(served.motd->level);
    }
    if (!session)
      return;
    v->avatars = session->Avatars();
    if (const auto& qp = session->QuickPlayRules())
    {
      v->qp_rules = 1;   // (Quick Play's own rules: the essentials only)
      PutLines(v->qp_line, v->qp_nline, rules::Lines(rules::SetOf(*qp)));
    }
    Copy(v->status, sizeof v->status, session->Status());
    if (session->Channel() && session->PlayerId())   // (Piconet TV: the welcome's channel, the linked server's own)
      Copy(v->broadcast_channel, sizeof v->broadcast_channel, *session->Channel());
    v->joining = session->Joining();
    if (const auto& code = session->JoinRefused())
    {
      Copy(v->refused, sizeof v->refused, *code == "lobby_full" ? "Lobby full"
                                          : *code == "lobby_closed" ? "Lobby starting a race"   // AppState.ChosenLobbyRefused
                                          : *code == "no_such_lobby" ? "Lobby gone" : "Not taken");
      v->refused_kind = *code == "lobby_full" ? MO_REFUSED_FULL : *code == "no_such_lobby" ? MO_REFUSED_GONE : MO_REFUSED_OTHER;
    }
    if (session->JoinRefusals() != refusalsSeen)   // (each refusal counted once, across links: refusedCount never falls)
    {
      refusedCount += std::max(0, session->JoinRefusals() - refusalsSeen), refusalsSeen = session->JoinRefusals();
      Say("join refused (" + session->JoinRefused().value_or("?") + "): refusal " + std::to_string(refusedCount));
    }
    v->refused_count = refusedCount;
    v->chat_count[0] = uiCount[0], v->chat_count[1] = uiCount[1];
    v->chat_refused = session->ChatRefusals();
    v->emblem_notes = emblemNotes;
    Copy(v->emblem_note, sizeof v->emblem_note, emblemNote);
    if (const auto& r = session->ChatRefusal())
      Copy(v->chat_note, sizeof v->chat_note, r->message);
    CustomView(v);
    const auto& lo = session->Lobby();
    v->rejoin_offer = !lo && session->RejoinOffered() && !pending && !racing;
    if (!lo)
    {
      choiceSaid.clear();
      watchWanted = false;   // (out of the lobby: the WATCH RACE switch goes with it)
      return;
    }
    v->in_lobby = 1;
    v->broadcast_live = lo->broadcast && !lo->custom && v->broadcast_channel[0] ? 1 : 0;   // (Piconet TV's light)
    v->can_rejoin = session->CanRejoin() && !pending && !racing;
    v->race_done = !pending && !racing && lo->race && !raceMatch.empty() && lo->race->matchId == raceMatch;
    v->rejoin_offer = 0;
    // WATCH RACE (the column's row): the lobby's race runs, not this player's (they are not in it, nor may rejoin it)
    {
      const bool watching = racing && watchingRace;
      // (the ask's own rule, WatchRunningRace's; asked and on its way: still offered, as the row's "asked" form)
      const bool asked = session->Watching() && session->WatchingOnly() && lo->race && *session->WatchingOnly() == lo->race->matchId;
      // (the lobby's picture runs that race: SPECTATE takes it as it runs, WatchThisRace's rule; else WatchRunningRace's)
      const bool pictured = picture && pictureStart && lo->race && pictureAsked == lo->race->matchId;
      v->can_watch = watching ? session->CanWatch() && lo->race && !lo->race->over
                              : !racing && !v->can_rejoin && lo->race && !lo->race->over &&
                                    (asked || (pictured ? session->CanWatch() : session->CanWatchRunningRace()));
      v->watch_race = watching && !watchOver ? 2 : watchWanted && v->can_watch ? 1 : 0;
    }
    Copy(v->lobby_id, sizeof v->lobby_id, lo->lobbyId);
    v->lobby_number = lobbyNumbers.Shown(lo->lobbyId, lo->number);   // (from the moment its id is known: before a status lists it)
    for (std::size_t i = 0; statusOk && i < served.lobbies.size(); i++)
      if (served.lobbies[i].id == lo->lobbyId)
      {
        // NEXT RACE: the figure the Quick Play page would give this lobby
        const auto& l = served.lobbies[i];
        mo_lobby mine;
        std::memset(&mine, 0, sizeof mine);
        mine.players = static_cast<std::int32_t>(l.players.size());
        const lobby::RaceView* rv = l.raceId && races.count(*l.raceId) ? races[*l.raceId] : nullptr;
        quick::When(mine, l, served, rv, now - statusAt, ends, OverFor(l, rv, now));
        v->next_ms = mine.when_ms, v->next_kind = mine.when_kind, v->race_ends_ms = mine.race_ends_ms;
      }
    v->stage = StageOf(lo->stage);
    v->capacity = lo->capacity;
    v->start_votes = StartVotesShown(*lo), v->voting_minimum = lo->votingMinimum, v->voting_open = lo->votingOpen;
    v->my_vote = ReadyWord();
    Votes(v, *lo);
    if (auto at = session->StartsAtMs())
      v->starts_in_ms = static_cast<std::int32_t>(std::max<std::int64_t>(0, *at - NetNowMs()));
    const auto& live = session->Live();
    if (lo->race)
    {
      v->course = lo->race->course, v->laps = live ? LiveLaps(live->snapshot, lo->race->laps) : lo->race->laps;
      if (live)
        v->lap = LeaderLap(live->snapshot, v->laps);
      for (const auto& [id, r] : races)
        if (id == lo->race->matchId)
          Copy(v->course_name, sizeof v->course_name, r->courseName);
    }
    // the members: NEXT RACE (not racing, or joined since the match started) first, the player before the others;
    // then the race's seats in their live places (Versus order), the knocked out last
    const auto& me = session->PlayerId();
    auto ping = [&](const std::string& id) {
      const auto it = session->Pings().find(id);
      return it == session->Pings().end() ? -1 : it->second;
    };
    auto rgb = [](const lobby::Rgb& c) { return (std::uint32_t(c.r) << 24) | (std::uint32_t(c.g) << 16) | (std::uint32_t(c.b) << 8); };
    const bool racing = lo->stage == "racing" && lo->race;
    // the match being set up (the vote, the machine choice): who races it, who has chosen (the machine choice's pips)
    const bool setUp = lo->stage == "starting" || lo->stage == "choosing";
    {
      int inMatch = 0, chosen = 0;
      for (const auto& p : lo->players)
        if (setUp && !p.racing && !p.watching && !p.nextRace)
          ++inMatch, chosen += p.chosen;
      const std::string said = lo->stage == "choosing" ? std::to_string(chosen) + " of " + std::to_string(inMatch) : std::string();
      if (said != choiceSaid && !said.empty())
        Say("machine choice: " + said + " chosen");
      choiceSaid = said;
    }
    for (int pass = 0; pass < 2; pass++)
      for (const auto& p : lo->players)
      {
        const bool mine = me && p.id == *me;
        const bool next = !racing || p.nextRace || !p.racing;
        if (!next || (pass == 0) != mine || v->nplayer >= MO_PLAYERS)
          continue;
        mo_player& o = v->player[v->nplayer++];
        Copy(o.id, sizeof o.id, p.id);
        Copy(o.name, sizeof o.name, p.name);
        Copy(o.tag, sizeof o.tag, p.tag.value_or(""));
        o.me = mine, o.next_race = 1, o.seat = -1, o.ping = ping(p.id), o.rgb = rgb(p.color);
        o.in_match = setUp && !p.racing && !p.watching && !p.nextRace;
        o.chosen = p.chosen;
        o.emblems_hidden = !mine && files && files->Hidden(p.tag.value_or(""));
        o.emblem = o.emblems_hidden ? 0 : Emblem(p.id, p.emblems);
        PutAvatar(p.avatar, p.tag.value_or(""), mine, o.avatar, o.avatar_state);
        CustomSeat(o, *lo, &p);
      }
    if (racing)
    {
      struct Row
      {
        const lobby::SeatSetup* seat;
        int place;
        bool out;
      };
      std::vector<Row> rows;
      SeatEmblems(lo->race->seats);
      for (const auto& st : lo->race->seats)
      {
        Row r{&st, 0, false};
        if (live)
          for (const auto& x : live->snapshot.racers)
            if (x.seat == st.seat)
              r.place = x.place, r.out = x.state == "out";
        rows.push_back(r);
      }
      std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if (a.out != b.out)
          return !a.out;
        const int pa = a.place > 0 ? a.place : 1000, pb = b.place > 0 ? b.place : 1000;
        return pa < pb;
      });
      // the lobby page C's leader (menu_lobby.c): live place 1, its time so far
      if (live && !rows.empty() && !rows[0].out && rows[0].place == 1)
      {
        Copy(v->leader_name, sizeof v->leader_name, rows[0].seat->name);
        for (const auto& x : live->snapshot.racers)
          if (x.seat == rows[0].seat->seat)
            v->leader_ms = x.totalMs;
      }
      for (const auto& r : rows)
      {
        v->racing_count += !r.out;
        v->kos += r.out;
        if (v->nplayer >= MO_PLAYERS)
          continue;
        mo_player& o = v->player[v->nplayer++];
        const std::string pid = r.seat->playerId.value_or("");
        Copy(o.id, sizeof o.id, pid);
        Copy(o.name, sizeof o.name, r.seat->name);
        o.me = me && pid == *me;
        o.racing = 1, o.seat = r.seat->seat, o.place = r.place, o.out = r.out, o.ping = pid.empty() ? -1 : ping(pid);
        o.rgb = r.seat->color ? rgb(*r.seat->color) : 0x808080u << 8;
        o.emblem = Emblem(pid, r.seat->emblems);
        const lobby::PlayerInfo* member = nullptr;
        for (const auto& p : lo->players)
          if (p.id == pid)
            Copy(o.tag, sizeof o.tag, p.tag.value_or("")), member = &p;
        o.emblems_hidden = !o.me && files && files->Hidden(o.tag);
        if (o.emblems_hidden)
          o.emblem = 0;
        if (member)
          PutAvatar(member->avatar, o.tag, o.me, o.avatar, o.avatar_state);
        CustomSeat(o, *lo, member);
      }
    }
  }

  void Act(int act, const char* arg)
  {
    const std::string a = arg ? arg : "";
    switch (act)
    {
    case MO_ACT_WATCH:
      feed.Watch(a == "1");
      watched = a == "1";
      return;
    case MO_ACT_AVATAR:
      AvatarChanged();   // (g_avatar set by app_lobby_act)
      return;
    case MO_ACT_NOTICE_DISMISS:
      if (banner.on)
      {
        Say("banner closed: " + banner.text);
        if (!banner.id.empty())
          dismissed.push_back(banner.id);
        banner.on = false;
      }
      return;
    case MO_ACT_READY:
      ReadyWord() = a == "1";
      Say(std::string("ready: ") + (ReadyWord() ? "yes" : "no"));
      return;
    default:
      break;
    }
    if (!session)
      return;
    if (act == MO_ACT_QUEUE || act == MO_ACT_JOIN || act == MO_ACT_LEAVE || act == MO_ACT_CUSTOM_JOIN || act == MO_ACT_CREATE)
      Untell("the player's act");   // (AppState.ConnectAsync and LeaveAsync set Problem anew)
    switch (act)
    {
    case MO_ACT_QUEUE:
      Say(session->EnterQueue() ? "into Quick Play's queue (any lobby)" : "any lobby: not connected yet");
      break;
    case MO_ACT_JOIN:
      Say(session->JoinLobby(a) ? "joining lobby " + a : "joining lobby " + a + ": not connected yet");
      break;
    case MO_ACT_LEAVE:
      PictureHandBack();   // (the view's race of this lobby goes on as the card's preview: one race across the leave)
      if (session->InCustomLobby())
      {
        // a custom lobby: back to the browser, the link kept (LobbyViewModel.LeaveAsync: LeaveLobby)
        Say("leaving the custom lobby");
        CloseEditor();
        session->LeaveLobby();
      }
      else
      {
        Say("leaving the lobby");
        session->Leave();
      }
      voteSentFor.clear(), voteCounted = voteAsking = false;
      break;
    case MO_ACT_BROWSE:
      session->Browse(a == "1");
      Say(std::string("custom lobbies: browse ") + (a == "1" ? "on" : "off"));
      break;
    case MO_ACT_CUSTOM_JOIN:
      CustomJoin(a);
      break;
    case MO_ACT_EDITOR_NEW:
      OpenEditor(MO_EDITOR_CREATE);
      break;
    case MO_ACT_EDITOR_EDIT:
      if (HostCanEdit())
        OpenEditor(MO_EDITOR_EDIT);
      break;
    case MO_ACT_EDITOR_CANCEL:
      CloseEditor();
      break;
    case MO_ACT_CREATE:
      Create();
      break;
    case MO_ACT_SAVE:
      Save();
      break;
    case MO_ACT_RULE_STEP:
    case MO_ACT_RULE_SET:
    case MO_ACT_RULE_PICKER:
    case MO_ACT_RULE_COURSE:
    {
      int row = -1, x = 0, y = 0;
      const int got = std::sscanf(a.c_str(), "%d %d %d", &row, &x, &y);
      rules::RowId id;
      rules::Row* r = editor && got >= 2 ? EditorRow(row, &id) : nullptr;
      if (!r)
        break;
      if (act == MO_ACT_RULE_PICKER)
        r->picking = x != 0 && r->kind == rules::RowKind::Course && r->IsFixed();
      else if (act == MO_ACT_RULE_COURSE)
        r->PickCourse(x);
      else if (id.where == rules::RowId::ModeRow)
      {
        const int n = static_cast<int>(r->options.size());
        const int to = act == MO_ACT_RULE_SET ? y : y == 0 ? (n > 0 ? (r->selected + 1) % n : 0)
                       : y == MO_STEP_PREV ? (n > 0 ? (r->selected + n - 1) % n : 0) : r->selected + y;
        editor->SetMode(std::clamp(to, 0, std::max(0, n - 1)));
        modeNote.clear(), ModeReadingDrop();   // (another mode chosen: a file still being read is let go)
        Say("custom lobbies: mode " + editor->ModeName() + "; " + EditorSays());
        break;
      }
      else if (act == MO_ACT_RULE_STEP)
        StepRow(*r, x, y);
      else
        SetRow(*r, x, y);
      RowChanged(id, *r);
      break;
    }
    case MO_ACT_RULE_MODE_FILE:
      ModeFile(a);
      break;
    case MO_ACT_PRESET_LOAD:
      PresetLoad(a);
      break;
    case MO_ACT_RULE_TEXT:
    {
      const auto sp = a.find(' ');
      rules::RowId id;
      rules::Row* r = editor ? EditorRow(std::atoi(a.substr(0, sp).c_str()), &id) : nullptr;
      if (r && r->kind == rules::RowKind::Text)
      {
        r->text = sp == std::string::npos ? std::string() : a.substr(sp + 1);
        editor->Changed(id);
      }
      break;
    }
    case MO_ACT_START_RACE:
      if (HostCanEdit())
      {
        session->StartLobbyRace();
        Say("custom lobby: START RACE");
      }
      break;
    case MO_ACT_EMBLEMS_HIDE:
      HideAct(a);
      break;
    case MO_ACT_EMBLEMS_REPORT:
      ReportAct(a);
      break;
    case MO_ACT_KICK:
      if (session->IsHost() && !(session->PlayerId() && a == *session->PlayerId()))
      {
        session->Kick(a);
        Say("custom lobby: remove " + a);
      }
      break;
    case MO_ACT_NEXT_TEAM:
      NextTeam(a);
      break;
    case MO_ACT_WATCH_RACE:
      watchWanted = a == "1";
      if (watchWanted)
      {
        Say("WATCH RACE: the player asks to watch the lobby's running race");
        if (picture && pictureStart && !pending && !racing)
        {
          // (the picture's race is running in the program's view: SPECTATE shows THAT race, app_lobby_picture_spectate)
          pictureSpectate = true;
          session->WatchThisRace();   // (that race alone: the player races again from the lobby's next race)
          Say("SPECTATE: the picture's race " + pictureAsked + " runs in the program's view: it is taken as it is (no new join); "
              "the server told the player watches");
        }
        else
          PictureToGame();   // (its start, held or to come, is the game's: its launch)
      }
      else
      {
        pictureSpectate = false;
        PictureStop("WATCH RACE off");
        Say("WATCH RACE off: back to the menu's race");
        const auto& lo = session->Lobby();
        if (racing && watchingRace && !watchOver && !watchAside && keptStart && keptAsked == raceMatch && lo && lo->race &&
            lo->race->matchId == raceMatch && !lo->race->over)
        {
          // (render1-vk152: the race SPECTATE took from the picture goes on as the lobby's picture: the way back keeps it,
          // app_lobby_watch_aside; no end, no new join. The others see the player race the next race again)
          watchAside = true;
          session->Watch(false);
          Say("WATCH RACE off: the race watched (" + raceMatch + ") goes back to the lobby's picture as it runs (no end, no new join)");
        }
        else if (racing && watchingRace && !watchOver)
        {
          watchOver = true;   // (the watched race hands back: app_lobby_race_stop 2)
          // (render1-vk169: declared, never hidden) a watch the game launched itself (SPECTATE with no view of the race:
          // PictureToGame) is no view's: it ends here, and a later view of the same race (the strip, the card) joins it
          // again from frame 0: THE ONE JOIN CHECK says that launch as its FAILURE
          Say("WATCH RACE off: the race watched (" + raceMatch + ") was launched as the game's (no view held it): it ends; a "
              "later view of it is a second launch");
        }
        if (pending && pending->spectate)
        {
          const std::string stopped = pending->matchId;
          pending.reset();   // (not taken yet: no race to stop; a race already loading behind is refused at its entry)
          // (and the session's spectator race closed: a race_ left open refuses the player's next match start)
          if (session->CurrentRace() && session->CurrentRace()->spectate && session->CurrentRace()->start.matchId == stopped)
            session->RaceOver();
        }
        session->StopWatching();
      }
      break;
    case MO_ACT_REJOIN:
      // REJOIN on the lobby's page (LobbyViewModel.Rejoin -> AppState.Rejoin: not while a game runs a race): the race
      // left while the racer raced, its start held for the game again as a rejoin (StartRace above)
      if (!pending && !racing)
        Say(session->Rejoin() ? "rejoin: back into the race left (" + session->CurrentRace()->start.matchId + ")" : "rejoin: nothing to rejoin");
      break;
    case MO_ACT_CHAT_LOBBY:
    case MO_ACT_CHAT_GLOBAL:
      if (!a.empty())
        session->Chat(a, act == MO_ACT_CHAT_LOBBY);
      break;
    case MO_ACT_VOTE:
      if (session->CourseVote() && !session->CourseChosen())
      {
        session->VoteCourse(std::atoi(a.c_str()));
        Say("course vote: option " + a);
      }
      break;
    case MO_ACT_CPU:
      wantCpu = a == "1";
      Say(std::string("CPU racers: ") + (wantCpu ? "yes" : "no"));
      CpuVote();
      break;
    case MO_ACT_MACHINE:
      if (session->ChoiceOpen())
      {
        const int m = std::atoi(a.c_str());
        Racer r = session->RacerNow();
        if (r.custom && m != r.machine)
        {
          r.custom.reset();   // another machine than the Garage's custom build: the stock machine (the launcher's
          session->SetRacer(r);   // Garage, where picking a stock machine is no longer the custom one)
        }
        session->ChooseMachine(m);
        Say("machine choice: " + a);
      }
      break;
    default:
      break;
    }
    Effects();
  }

  // ---- the test hook (--lobby-script FILE: app_lobby_script; README.md "Custom lobbies"): a line at a time, through
  // the screens' own acts (Act), so one hidden run makes a custom lobby with chosen rules, races it and comes back
  std::vector<std::string> script;
  std::size_t scriptAt = 0;
  std::int64_t scriptMark = 0;   // when the line now waited on began
  int racesOver = 0, racesAtWait = -1;
  bool ScriptHolds(const std::string& what) const
  {
    const lobby::LobbyState* l = session && session->Lobby() ? &*session->Lobby() : nullptr;
    if (what == "connected")
      return session && session->PlayerId();
    if (what == "listed")
      return session && session->HasList();
    if (what == "lobby")
      return l && l->custom;
    if (what == "gathering")
      return l && l->stage == "forming";
    if (what == "racing")
      return racing;
    if (what == "raced")
      return racesOver > racesAtWait && l && l->stage == "forming" && !racing && !pending;
    if (what == "out")
      return session && session->PlayerId() && !l;
    if (what == "rejoinable")
      return session && session->CanRejoin() && !pending && !racing;
    if (what == "offered")   // (a race of this player's offered at the welcome: LobbySession::RejoinOffered)
      return session && session->RejoinOffered();
    return true;
  }
  // a script's KEY=VALUE on the editor's rows: name, password, locked, mode (an official mode's name), fixed (a
  // course), param:NAME (the mode's parameter by its name or label), rule:NAME (a host rule); VALUE a number, a
  // choice's word, a name ("Off", "By course", "Unlimited"), on/off, LOW-HIGH for a range
  bool ScriptKey(const std::string& key, const std::string& value)
  {
    using K = rules::RowKind;
    rules::RowId id;
    if (key == "name")
      id = {rules::RowId::Name};
    else if (key == "password")
      id = {rules::RowId::Password};
    else if (key == "locked")
      id = {rules::RowId::Locked};
    else if (key == "mode")
    {
      const auto& o = editor->Mode().options;
      for (std::size_t i = 0; i < o.size(); ++i)
        if (Same(o[i], value))
        {
          editor->SetMode(static_cast<int>(i));
          modeNote.clear(), ModeReadingDrop();
          Say("script: mode " + editor->ModeName() + "; " + EditorSays());
          return true;
        }
      return false;
    }
    else if (key == "modefile")   // (a host's own .fzmode: MO_ACT_RULE_MODE_FILE's path)
    {
      if (!ModeFile(value))
        return false;
      ModeFileWait();   // (the script's next key and its CREATE or Save see the file taken)
      return modeNote.empty();
    }
    else if (key == "fixed")
    {
      id = {rules::RowId::Rule, 0, std::string(host_rules::COURSE_SELECT.name)};
      rules::Row* r = editor->Find(id);
      if (!r)
        return false;
      r->SetSelected(rules::kFixed);
      r->PickCourse(std::atoi(value.c_str()));
      RowChanged(id, *r);
      return r->course == std::atoi(value.c_str());
    }
    else if (key.rfind("param:", 0) == 0)
    {
      const std::string n = key.substr(6);
      int at = -1;
      for (std::size_t i = 0; i < editor->Params().size() && at < 0; ++i)
        if (editor->Params()[i].param.name == n || Same(editor->Params()[i].param.label, n))
          at = static_cast<int>(i);
      if (at < 0)
        return false;
      id = {rules::RowId::Param, at};
    }
    else if (key.rfind("rule:", 0) == 0)
      id = {rules::RowId::Rule, 0, key.substr(5)};
    else
      return false;
    rules::Row* r = editor->Find(id);
    if (!r)
      return false;
    if (r->kind == K::Text)
      r->text = value;
    else if (r->kind == K::Switch)
      r->on = Same(value, "on") || value == "1";
    else if (r->kind == K::Range)
    {
      const auto dash = value.find('-');
      r->SetLow(std::atoi(value.substr(0, dash).c_str()));
      r->SetHigh(std::atoi(dash == std::string::npos ? value.c_str() : value.substr(dash + 1).c_str()));
    }
    else
    {
      int v = std::atoi(value.c_str());
      for (std::size_t i = 0; i < r->options.size(); ++i)
        if (Same(r->options[i], value))
          v = static_cast<int>(i);
      if ((r->kind == K::NamedNumber && Same(value, r->named)) || (r->kind == K::Laps && Same(value, "Unlimited")))
        v = r->kind == K::Laps ? 0 : -1;
      if (id.where == rules::RowId::ModeRow)
        editor->SetMode(v), modeNote.clear(), ModeReadingDrop();
      else
        SetRow(*r, 0, v);
    }
    RowChanged(id, *r);
    return true;
  }
  std::map<std::string, std::string> scriptPresets;   // preset-save FILE: the rules it was saved on (preset-load's check)
  void Script()
  {
    while (session && scriptAt < script.size())
    {
      const std::string line = script[scriptAt];
      const auto w = Words(line);
      const std::string verb = w.empty() ? "" : w[0];
      const std::string arg = w.size() > 1 ? w[1] : "";
      const std::int64_t now = NetNowMs();
      if (scriptMark == 0)
        scriptMark = now, racesAtWait = racesOver;
      if (verb == "wait")
      {
        const double most = w.size() > 2 ? std::atof(w[2].c_str()) : 120.0;
        if (!ScriptHolds(arg))
        {
          if (now - scriptMark < static_cast<std::int64_t>(most * 1000))
            return;
          Say("script: line " + std::to_string(scriptAt + 1) + " \"" + line + "\": not so after " +
              std::to_string(static_cast<int>(most)) + " s; on");
        }
      }
      else if (verb == "after")
      {
        if (now - scriptMark < static_cast<std::int64_t>(std::atof(arg.c_str()) * 1000))
          return;
      }
      else
      {
        Say("script: line " + std::to_string(scriptAt + 1) + ": " + line);
        if (verb == "browse")
          Act(MO_ACT_BROWSE, arg.c_str());
        else if (verb == "create" || verb == "edit")
        {
          Act(verb == "create" ? MO_ACT_EDITOR_NEW : MO_ACT_EDITOR_EDIT, nullptr);
          if (editor)
          {
            for (std::size_t i = 1; i < w.size(); ++i)
            {
              const auto eq = w[i].find('=');
              if (eq == std::string::npos || !ScriptKey(w[i].substr(0, eq), w[i].substr(eq + 1)))
                Say("script: not taken: " + w[i]);
            }
            Act(verb == "create" ? MO_ACT_CREATE : MO_ACT_SAVE, nullptr);
          }
        }
        else if (verb == "editor")   // (open the editor without sending: `editor new` the create face, `editor edit`)
          Act(arg == "edit" ? MO_ACT_EDITOR_EDIT : MO_ACT_EDITOR_NEW, nullptr);
        else if (verb == "set" && editor)   // (KEY=VALUE ... on the open editor, as create's)
        {
          for (std::size_t i = 1; i < w.size(); ++i)
          {
            const auto eq = w[i].find('=');
            if (eq == std::string::npos || !ScriptKey(w[i].substr(0, eq), w[i].substr(eq + 1)))
              Say("script: not taken: " + w[i]);
          }
        }
        else if (verb == "send" && editor)   // (the open editor's CREATE or Save)
          Act(editorFace == MO_EDITOR_CREATE ? MO_ACT_CREATE : MO_ACT_SAVE, nullptr);
        else if (verb == "preset-save" && editor)   // FILE: menu_online_preset's body into FILE
        {
          const std::string body = Preset();
          std::ofstream out(arg, std::ios::binary);
          out << body << "\n";
          scriptPresets[arg] = RulesWire(editor->Rules());
          Say("script: preset-save " + arg + ": " + body + (out ? "" : " (not written)"));
        }
        else if (verb == "preset-default")   // FILE: menu_online_preset_default's body into FILE (and a fresh editor's rules)
        {
          const std::string body = PresetDefault();
          std::ofstream out(arg, std::ios::binary);
          out << body << "\n";
          if (session && session->HasList())
          {
            rules::Editor fresh(nullptr, QuickPlay(), session->OfficialModes(), rules::DefaultName(config.racer.name));
            scriptPresets[arg] = RulesWire(fresh.Rules());
          }
          Say("script: preset-default " + arg + ": " + (body.empty() ? "none (no lobby list yet)" : body) + (out ? "" : " (not written)"));
        }
        else if (verb == "preset-load" && editor)   // FILE [MODEFILE]: as the page: the mode file first, then the body
        {
          std::ifstream in(arg, std::ios::binary);
          std::string body((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
          while (!body.empty() && (body.back() == '\n' || body.back() == '\r'))
            body.pop_back();
          if (w.size() > 2)
            Act(MO_ACT_RULE_MODE_FILE, w[2].c_str());
          Act(MO_ACT_PRESET_LOAD, body.c_str());
          ModeFileWait();   // (the body waits for its mode file, as on the page: laid once the file is taken)
          const auto it = scriptPresets.find(arg);
          const std::string now = RulesWire(editor->Rules());
          Say("script: preset-load " + arg + ": sends " + now +
              (it == scriptPresets.end() ? "" : it->second == now ? "; the rules as saved: same" : "; the rules as saved: DIFFER (" + it->second + ")") +
              (Preset() == body ? "; its body again: same" : "; its body again: DIFFER (" + Preset() + ")") +
              (modeNote.empty() ? "" : "; mode note \"" + modeNote + "\""));
        }
        else if (verb == "join")
          Act(MO_ACT_CUSTOM_JOIN, (arg + (w.size() > 2 ? " " + w[2] : std::string())).c_str());
        else if (verb == "join-named")   // NAME [PASSWORD]: the listed custom lobby of that name (browse 1 first)
        {
          std::string id;
          for (const auto& l : session->Lobbies())
            if (l.name == arg && id.empty())
              id = l.id;
          if (id.empty())
            Say("script: no listed lobby named \"" + arg + "\"");
          else
            Act(MO_ACT_CUSTOM_JOIN, (id + (w.size() > 2 ? " " + w[2] : std::string())).c_str());
        }
        else if (verb == "start")
          Act(MO_ACT_START_RACE, nullptr);
        else if (verb == "leave")
          Act(MO_ACT_LEAVE, nullptr);
        else if (verb == "kick")
          Act(MO_ACT_KICK, arg.c_str());
        else if (verb == "hide" || verb == "show" || verb == "report")   // (by the player's name: hide NAME)
        {
          std::string id;
          if (const auto& l = session->Lobby())
            for (const auto& p : l->players)
              if (p.name == arg)
                id = p.id;
          if (verb == "report")
            Act(MO_ACT_EMBLEMS_REPORT, id.c_str());
          else
            Act(MO_ACT_EMBLEMS_HIDE, (id + (verb == "hide" ? " 1" : " 0")).c_str());
        }
        else if (verb == "team")
          Act(MO_ACT_NEXT_TEAM, arg.c_str());
        else if (verb == "cpu")
          Act(MO_ACT_CPU, arg.c_str());
        else if (verb == "ready")
          Act(MO_ACT_READY, arg.c_str());
        else if (verb == "queue")
          Act(MO_ACT_QUEUE, nullptr);
        else if (verb == "rejoin")
          Act(MO_ACT_REJOIN, nullptr);
        else if (verb == "say")
          Act(MO_ACT_CHAT_LOBBY, line.substr(std::min(line.size(), line.find(' ') + 1)).c_str());
        else
          Say("script: not a line: " + line);
      }
      ++scriptAt, scriptMark = 0;
    }
  }

  // What the player is told (menu_online.h `told`, README.md "Told"): the launcher's AppState.Problem for the link's
  // reasons (a desync, the servers at capacity, a retired server's words, the link lost) and the requeue words it set
  // only as the status. One at a time; kept until the player acts (Act: the queue, a join, a create, a leave) or their
  // next race starts (app_lobby_race_taken), as Problem is "cleared when the player joins again or the next race
  // starts". `home`: it ended the lobby or the queue (the lobby's page goes back to Quick Play).
  struct Told
  {
    std::string text, kind;
    std::int64_t at = 0;
    std::uint32_t id = 0;
    bool race = false, home = false;
  } told;
  void Tell(const char* kind, const std::string& text, bool home)
  {
    if (text.empty() || (text == told.text && home == told.home))
      return;   // (the same words standing: the same line, e.g. a link that is refused again each time it connects)
    told.text = text, told.kind = kind, told.at = NetNowMs(), ++told.id, told.race = racing, told.home = home;
    Say("told (" + std::string(kind) + "): " + text);
  }
  // The relay of the race heard nothing from (app_lobby_race_link): one line kind "race link", its count changed in
  // place (the same id: the strip does not come in again each second), over the race and, once the race is left, on
  // the pages as any reason. Its words follow the reason standing: the link's drop ("Lost the connection to the
  // server", which comes when the whole server is gone) is kept as the base, with its `home`.
  std::string linkBase;
  bool linkHome = false;
  void RaceLink(bool lost, int seconds, bool left)
  {
    if (lost && raceDone)
      return;   // (the race is over in the lobby: the relay's silence is its end, WatchFrame)
    if (!lost)
    {
      if (told.kind == "race link")
        Untell("the race's relay is heard again");
      linkBase.clear();
      return;
    }
    if (told.kind != "race link")
    {
      const bool dropped = told.kind == "dropped";
      linkBase = dropped ? told.text : std::string("Lost the connection to the race");
      linkHome = dropped && told.home;
    }
    const std::string text =
        left ? linkBase : linkBase + " \xC2\xB7 trying to get back \xC2\xB7 " + std::to_string(std::max(seconds, 1));
    if (told.kind != "race link")
    {
      Tell("race link", text, linkHome);
      told.race = true;
      return;
    }
    if (text != told.text)
    {
      told.text = text;
      if (left)
        Say("told (race link): " + text);
    }
  }
  void Untell(const char* why)
  {
    if (told.text.empty())
      return;
    Say("told: \"" + told.text + "\" taken down (" + why + ")");
    told.text.clear(), told.kind.clear(), told.race = told.home = false;
  }

  // The server's notices (menu_online.h `banner`, README.md "Notices"): Launcher.App NoticesViewModel's banner. Info
  // is a chat line only; notice a banner for kBannerMs; warning and urgent a banner until the player closes it
  // (Dismiss: never that one again), with the flash and (urgent) the tone (Attention: the window's alerts). Replayed
  // notices (a welcome's RecentNotices, the server's last hour) give the newest warning or urgent one not closed as the
  // banner, with no alert.
  static constexpr std::int64_t kBannerMs = 10000;   // NoticesViewModel.BannerTime
  struct Banner
  {
    std::string text, id;
    int tier = 0;
    std::int64_t at = 0;
    std::uint32_t serial = 0;
    bool on = false;
  } banner;
  std::vector<std::string> dismissed;
  std::uint32_t noticeFlash = 0, noticeTone = 0;
  static int TierOf(const std::string& w) { return w == "notice" ? 1 : w == "warning" ? 2 : w == "urgent" ? 3 : 0; }
  void ShowBanner(const std::string& id, int tier, const std::string& text, bool replayed)
  {
    banner.text = text, banner.id = id, banner.tier = tier, banner.at = NetNowMs(), ++banner.serial, banner.on = true;
    Say(std::string("banner (") + (tier == 3 ? "urgent" : tier == 2 ? "warning" : "notice") + (replayed ? ", replayed" : "") +
        "): " + text);
  }
  void HearNotice(const Effect& e)
  {
    const int tier = TierOf(e.level);
    if (tier >= 1 && (!banner.on || tier >= banner.tier))
      ShowBanner(e.id, tier, e.text, false);
    if (tier >= 2)
      ++noticeFlash;
    if (tier == 3)
      ++noticeTone;
    if (tier >= 2)
      Notice(tier == 3 ? APP_LOBBY_NOTICE_URGENT : APP_LOBBY_NOTICE_WARNING);
  }
  // The launcher's Attention (Launcher.App Attention.cs, MainWindow OnMoment/OnNotice): the lobby's two moments as
  // LobbyViewModel raises them (ShowVote: a vote of a new match shown; the machine stage: a choice of a new match), and
  // the notices above; the program's hook plays the tone and flashes the window (its settings: soundVolume,
  // soundMuted, noticesSilent)
  std::string voteMoment, choiceMoment;
  void Notice(int moment)
  {
    static const char* const kWords[] = {"the course vote", "the machine stage", "a warning notice", "an urgent notice"};
    Say(std::string("attention: ") + kWords[moment] + (app_lobby_attention ? "" : " (no hook)"));
    if (app_lobby_attention)
      app_lobby_attention(moment);
  }
  void Attention()
  {
    if (!session)
      return;
    if (const auto& v = session->CourseVote(); v && v->vote.matchId != voteMoment)
      voteMoment = v->vote.matchId, Notice(APP_LOBBY_MOMENT_VOTE);
    if (const auto& c = session->Choice(); c && c->choose.matchId != choiceMoment)
      choiceMoment = c->choose.matchId, Notice(APP_LOBBY_MOMENT_MACHINES);
  }
  void HearReplayed()
  {
    const lobby::RecentNotice* newest = nullptr;
    for (const auto& n : session->Notices())
      if (TierOf(n.level) >= 2 && std::find(dismissed.begin(), dismissed.end(), n.id) == dismissed.end() &&
          (!newest || n.time.ticks > newest->time.ticks))
        newest = &n;
    // (the server sends again only its last hour: NoticesViewModel.ReplayedBannerAge holds by itself)
    if (newest && (!banner.on || TierOf(newest->level) >= banner.tier) && !(banner.on && banner.id == newest->id))
      ShowBanner(newest->id, TierOf(newest->level), newest->text, true);
  }

  void Say(const std::string& text)
  {
    const std::int64_t ms = NetNowMs() - t0;
    std::fprintf(stderr, "lobby %lld.%03lld: %s\n", static_cast<long long>(ms / 1000), static_cast<long long>(ms % 1000),
                 text.c_str());
  }

  void Effects()
  {
    if (!session)
      return;
    for (auto& e : session->TakeEffects())
    {
      switch (e.kind)
      {
      case Effect::Kind::Send:
        if (!net.Send(std::move(e.text), link))
          Say("the network queue is full: a frame for the server was dropped");
        break;
      case Effect::Kind::Close:
      {
        Say("close: " + e.text);
        NetCommand c;
        c.kind = NetCommand::Kind::Close;
        c.text = e.text;
        net.Post(std::move(c));
        break;
      }
      case Effect::Kind::MeasureRelays:
      {
        NetCommand c;
        c.kind = NetCommand::Kind::Measure;
        c.matchId = e.matchId;
        c.timeoutMs = e.timeoutMs;
        std::string list;
        for (const auto& r : e.relays)
        {
          c.relays.push_back(RelayTarget{r.id, r.host, r.port});
          list += " " + r.id + "=" + r.host + ":" + std::to_string(r.port);
        }
        Say("measuring relays for match " + e.matchId + ":" + list);
        net.Post(std::move(c));
        break;
      }
      case Effect::Kind::StartRace:
        StartRace(e);
        break;
      case Effect::Kind::Desynced:
        Say("desynced: " + e.text + (racing ? " (the game is stopped)" : ""));
        Tell("desynced", e.text, false);
        stopAsked = racing;
        break;
      case Effect::Kind::Requeued:
        Tell("requeued", e.text, false);
        break;
      case Effect::Kind::PackRefused:
        Tell("stat pack", e.text, false);   // (the player stays in the lobby: no game was started)
        break;
      case Effect::Kind::NewerBuildHinted:
        Say("newer build hinted");
        if (session->LastError() && session->LastError()->code == "bad_version")
          Tell("bad version", session->LastError()->message, true);   // (a QuickPlayEnded's words: SentHome's)
        break;
      case Effect::Kind::SentHome:
      {
        Say("sent home: " + e.text);
        Tell("sent home", e.text, true);
        // (render1-vk169, flow-map.md finding 8) THE MENUS' LINK IS NEVER CLOSED BY A WORD OF THE SERVER's: sent home (the
        // operator's close of the lobby, the server ending Quick Play for the player) takes the player out of the lobby,
        // told why, and the link stays for the next lobby, as the player's own leave keeps it (LobbySession::Leave). It
        // was closed here and never opened again: QUICK PLAY / New lobby then did nothing ("not connected yet") until the
        // program restarted. A link the server itself ends (a kick) connects again by itself, as before
        if (config.idle)
        {
          Say("sent home: the menus' link stays (out of the lobby, told why)");
          break;
        }
        session->Stop();   // (the link's end that follows is no drop: AppState.LeaveAsync has left the session)
        NetCommand c;
        c.kind = NetCommand::Kind::Close;
        c.text = "sent home";
        net.Post(std::move(c));
        break;
      }
      case Effect::Kind::MachineChosen:
        Say("machine chosen: " + std::to_string(e.machine));
        break;
      case Effect::Kind::NoticesReplayed:
        Say("notices replayed: " + std::to_string(e.machine));
        HearReplayed();
        break;
      case Effect::Kind::Dropped:
        Say("dropped: " + e.text);
        // told when it ended something of the player's (a lobby, the queue, a race): an idle link connects again by
        // itself
        if (session->Lobby() || session->Joining() || pending || racing)
          Tell("dropped", e.text, true);
        break;
      case Effect::Kind::Notice:
        Say("notice (" + e.level + ", " + e.id + "): " + e.text);
        HearNotice(e);
        break;
      default:
        Say(std::string(KindName(e.kind)) + (e.text.empty() ? "" : ": " + e.text));
        break;
      }
    }
    // A race of the player's that their program before this one raced when it ended (LobbySession::RejoinOffered, the
    // server's match start marked rejoin): said once as it comes, and told on the Online pages while the player is in
    // no lobby; Quick Play takes them to its lobby (menu.c), where REJOIN offers it
    const bool offered = session->RejoinOffered();
    if (offered && !offerSaid)
    {
      const auto& r = *session->RejoinableRace();
      Say("rejoin offered: match " + r.start.matchId + ", seat " + std::to_string(r.start.seat) + ", course " +
          std::to_string(r.start.setup.course) + " (a race of this player's left when the program ended)");
      if (!session->Lobby())
        Tell("rejoin offer", std::string("Your race is still on \xC2\xB7 Quick Play to rejoin it"), false);
    }
    offerSaid = offered;
  }
  bool offerSaid = false;   // (Effects: the rejoin offer said)

  void Event(NetEvent& e)
  {
    const std::int64_t now = NetNowMs();
    switch (e.kind)
    {
    case NetEvent::Kind::Log:
      Say(e.text);
      break;
    case NetEvent::Kind::Opened:
      link = e.link;
      config.avatar = g_avatar.empty() ? std::nullopt : std::optional<std::string>(g_avatar);
      pingOut = false;   // (a measure of the link before: its answer is still taken)
      session = std::make_unique<LobbySession>(config);
      refusalsSeen = 0;
      chatSaid = 0, lastChat.clear();
      asked.clear();   // (the emblems' pictures asked of the link before: its server no longer knows of them)
      session->Connect();
      Say("link " + std::to_string(link) + " open: hello as " + config.racer.name + ", line " + *config.line +
          (config.build ? ", build " + config.build->substr(0, 8) : std::string(", no build")) +
          (config.avatar ? ", avatar " + config.avatar->substr(0, 8) : std::string()));
      break;
    case NetEvent::Kind::Text:
      if (session && !EmblemMessage(e.text))
        session->Received(e.text, now);
      break;
    case NetEvent::Kind::Closed:
      Say("link " + std::to_string(link) + " closed: " + e.text);
      if (session)
        session->Closed(e.text);
      break;
    case NetEvent::Kind::Measured:
    {
      if (e.matchId == kPingMatch)
      {
        PingsTook(e);   // (the Quick Play page's ping: never the session's)
        break;
      }
      std::vector<lobby::RelayRtt> rtts;
      std::string list;
      for (auto& r : e.results)
      {
        lobby::RelayRtt x;
        x.relayId = r.id;
        x.rttMs = r.ms;
        rtts.push_back(std::move(x));
        char ms[32];
        std::snprintf(ms, sizeof ms, "%.2f ms", r.ms ? *r.ms : -1.0);
        list += " " + r.id + "=" + (r.ms ? std::string(ms) : std::string("none"));
      }
      Say("relays measured for match " + e.matchId + ":" + list);
      if (session)
        session->Measured(e.matchId, std::move(rtts), now);
      break;
    }
    case NetEvent::Kind::None:
      break;
    }
    Effects();
  }

  // what changed in the lobby since the last frame, in the log
  void Report()
  {
    if (!session)
      return;
    auto change = [&](std::string& last, const std::string& now, const char* what) {
      if (now != last)
      {
        last = now;
        if (!now.empty())
          Say(std::string(what) + ": " + now);
      }
    };
    change(status, session->Status(), "status");
    std::string l;
    if (const auto& lo = session->Lobby())
    {
      l = lo->lobbyId + " " + lo->stage + ", " + std::to_string(lo->players.size()) + "/" + std::to_string(lo->capacity) +
          " players, start votes " + std::to_string(lo->startVotes) + "/" + std::to_string(lo->votingMinimum) +
          (lo->votingOpen ? " (voting open)" : "") +
          (lo->stage == "forming" ? ", READY pips " + std::to_string(StartVotesShown(*lo)) : std::string()) + ", CPU votes " + std::to_string(lo->cpuFillVotes) +
          (lo->waiting ? ", waiting: " + *lo->waiting : "") + ":";
      for (const auto& p : lo->players)
        l += " [" + p.name + (p.tag ? "#" + *p.tag : "") + " machine " + std::to_string(p.machine) +
             (p.racing ? " racing" : "") + (p.watching ? " watching" : "") + (p.id == session->PlayerId() ? " (me)" : "") + "]";
    }
    change(lobby, l, "lobby");
    std::string v;
    if (const auto& cv = session->CourseVote())
      v = "match " + cv->vote.matchId + ", courses " + Join(cv->vote.options) +
          (cv->standing ? ", votes " + Join(cv->standing->votes) : "") + (cv->mine ? ", mine " + std::to_string(*cv->mine) : "");
    change(vote, v, "course vote");
    std::string c;
    if (const auto& cc = session->CourseChosen())
      c = "match " + cc->matchId + ": course " + std::to_string(cc->course) + " (option " + std::to_string(cc->winner) + ")";
    change(chosen, c, "course chosen");
    std::string ch;
    if (session->ChoiceOpen())
      ch = "match " + session->Choice()->choose.matchId + ", machines " + Join(session->Choice()->choose.machines);
    change(choice, ch, "machine choice");
    std::string pg;
    for (const auto& [id, ms] : session->Pings())
      pg += (pg.empty() ? "" : ", ") + id + " " + std::to_string(ms) + " ms";
    change(pings, pg, "pings");
    // chat: the lines after the last one written (the session keeps the last kChatKept)
    const auto& lines = session->ChatLines();
    std::size_t from = 0;
    if (!lastChat.empty())
    {
      from = lines.size();
      for (std::size_t i = lines.size(); i-- > 0;)
        if (lines[i].fromId + "\x1f" + lines[i].text + "\x1f" + std::to_string(lines[i].time.ticks) == lastChat)
        {
          from = i + 1;
          break;
        }
      if (from == lines.size() && lines.size() != chatSaid)
        from = 0;   // (the line last written is gone: all of them again)
    }
    for (std::size_t i = from; i < lines.size(); ++i)
    {
      Say("chat [" + lines[i].channel + "] " + lines[i].fromName + (lines[i].fromTag ? "#" + *lines[i].fromTag : "") + ": " +
          lines[i].text);
      const int ch = lines[i].channel == "global" ? 1 : 0;
      UiLine u;
      u.name = lines[i].fromName, u.text = lines[i].text, u.id = lines[i].fromId, u.order = ++uiOrder;
      u.own = session->PlayerId() && lines[i].fromId == *session->PlayerId();
      u.notice = lines[i].fromId == "server";
      ui[ch].push_back(std::move(u));
      if (ui[ch].size() > static_cast<std::size_t>(LobbySession::kChatKept))
        ui[ch].pop_front();
      ++uiCount[ch];
    }
    if (!lines.empty())
      lastChat = lines.back().fromId + "\x1f" + lines.back().text + "\x1f" + std::to_string(lines.back().time.ticks);
    chatSaid = lines.size();
  }
};

Host* g_host = nullptr;
}  // namespace
}  // namespace fzgx::net

using fzgx::net::g_host;

int (*app_lobby_board_reader)(app_lobby_snapshot* out) = nullptr;
int (*app_lobby_pack_judge)(const char* stats_json, char* why, std::size_t n) = nullptr;
int (*app_lobby_rolling_lines)(void) = nullptr;
int (*app_lobby_tv_ready)(void) = nullptr;
int (*app_lobby_tv_shown)(void) = nullptr;
const char* (APP_LOBBY_PROGCALL* app_lobby_tv_music)(const char** kind) = nullptr;
void (*app_lobby_attention)(int moment) = nullptr;

extern "C" int app_lobby_on(void) { return g_host ? 1 : 0; }

extern "C" const char* app_lobby_race_match(void)
{
  return g_host && g_host->pending ? g_host->pending->match.c_str() : nullptr;
}
extern "C" const char* app_lobby_race_relay_host(void)
{
  return g_host && g_host->pending ? g_host->pending->relayHost.c_str() : "";
}
extern "C" const char* app_lobby_server_host(void)
{
  return g_host ? g_host->config.serverHost.c_str() : "";
}
// A lobby's race previewed (app_views.c's live lobby view): from outside a lobby the server's preview (PreviewRace); for
// the player's own lobby (the drive's strip: render1-vk137) the member's spectator seat (Host::PictureFrame), as the server
// previews only from outside
extern "C" int app_lobby_preview(const char* lobby_id, int yes)
{
  if (!g_host || !g_host->session || !lobby_id)
    return 0;
  if (const auto& lo = g_host->session->Lobby())
  {
    if (lo->lobbyId != lobby_id || !g_host->session->CanWatch())
      return 0;
    if (yes && !g_host->pictureWanted)
      g_host->Say("the lobby's picture is asked (the live lobby view, on the drive's strip)");
    g_host->pictureWanted = yes != 0;
    if (!yes)   // (the view holds the picture while it is held: its end is the race's end here, one join a race)
      g_host->PictureStop("the view let it go");
    return 1;
  }
  if (!g_host->session->Previews())
    return 0;
  g_host->session->Preview(lobby_id, yes != 0);
  return 1;
}
extern "C" int app_lobby_preview_start(const char* lobby_id, const char** match, const char** relay_host, const char** why,
                                       const char** match_id)
{
  if (!g_host || !g_host->session || !lobby_id)
    return 0;
  if (const auto& lo = g_host->session->Lobby())
  {
    const auto& p = g_host->picture;
    if (lo->lobbyId != lobby_id || !p)
      return 0;
    if (match)
      *match = p->match.c_str();
    if (relay_host)
      *relay_host = p->relayHost.c_str();
    if (match_id)
      *match_id = g_host->pictureAsked.c_str();
    return 1;
  }
  const auto& held = g_host->session->PreviewStartHeld();
  if (held && held->lobbyId == lobby_id)
  {
    if (match)
      *match = held->text.c_str();
    if (relay_host)
      *relay_host = held->relayHost.c_str();
    if (match_id)
      *match_id = held->matchId.c_str();
    return 1;
  }
  if (!g_host->session->PreviewRefusal().empty())
  {
    if (why)
      *why = g_host->session->PreviewRefusal().c_str();
    return -1;
  }
  return 0;
}
extern "C" const char* app_lobby_race_id(void)
{
  return g_host && g_host->pending ? g_host->pending->matchId.c_str() : "";
}
extern "C" int app_lobby_race_spectate(void) { return g_host && g_host->pending && g_host->pending->spectate ? 1 : 0; }
extern "C" int app_lobby_race_rejoin(void) { return g_host && g_host->pending && g_host->pending->rejoin ? 1 : 0; }

// (render1-vk150) ONE JOIN OF A RACE THE PLAYER DOES NOT DRIVE (net_lobby.h)
extern "C" int app_lobby_picture_held(const char* lobby_id)
{
  if (!g_host || !g_host->session || !lobby_id || !g_host->picture || g_host->pending || g_host->racing)
    return 0;
  const auto& lo = g_host->session->Lobby();
  return lo && lo->lobbyId == lobby_id ? 1 : 0;
}
extern "C" int app_lobby_picture_spectate(void) { return g_host && g_host->pictureSpectate && g_host->picture ? 1 : 0; }
extern "C" void app_lobby_picture_taken(int taken)
{
  if (!g_host || !g_host->pictureSpectate)
    return;
  g_host->pictureSpectate = false;
  if (!taken)
  {
    g_host->Say("SPECTATE: no view of the picture's race to take: its held start goes to the game (its launch)");
    g_host->PictureToGame();
    return;
  }
  const std::string id = g_host->pictureAsked;
  if (g_host->pictureStart && g_host->pictureStart->start)
  {
    const auto& s = *g_host->pictureStart->start;   // (as StartRace for a start the game takes: the seats' emblems)
    g_host->SeatEmblems(s.setup.seats);
    g_host->startEmblems.clear();
    g_host->startSeatPlayer.clear();
    for (const auto& st : s.setup.seats)
    {
      g_host->startEmblems.push_back(st.emblems);
      if (st.playerId)
        g_host->startSeatPlayer[st.seat] = *st.playerId;
    }
  }
  g_host->keptPicture = std::move(g_host->picture), g_host->keptStart = std::move(g_host->pictureStart);   // (START gives them back)
  g_host->keptAsked = id;
  g_host->picture.reset(), g_host->pictureStart.reset();
  g_host->pictureAsked.clear();
  g_host->watchAside = false;
  g_host->raceMatch = id;
  g_host->Untell("a race starts");
  g_host->racing = true;
  g_host->watchingRace = true;
  g_host->watchOver = false;
  g_host->raceDone = false;
  g_host->lastSerial = 0;
  g_host->lastReportMs = -1000000;
  g_host->lastReport.reset();
  g_host->Say("race " + id + ": the game watches it: SPECTATE took the picture's race as it runs (one seat, one join)");
}
// (render1-vk152) START off that watch: the way back keeps the race (net_lobby.h)
extern "C" int app_lobby_watch_aside(void)
{
  return g_host && g_host->watchAside && g_host->racing && g_host->watchingRace && !g_host->watchOver ? 1 : 0;
}
extern "C" void app_lobby_watch_aside_refused(void)
{
  if (!g_host || !g_host->watchAside)
    return;
  g_host->watchAside = false;
  g_host->watchOver = true;   // (the watched race hands back as before: app_lobby_race_stop 2)
  g_host->Say("WATCH RACE off: the race watched cannot go back to the picture: it ends");
}
extern "C" void app_lobby_picture_back(void)
{
  if (!g_host)
    return;
  auto& h = *g_host;
  if (!h.racing || !h.watchingRace || !h.keptPicture)
  {
    h.Say("FAULT: the race watched went back to the picture with no picture's start kept");
    return;
  }
  h.picture = std::move(h.keptPicture), h.pictureStart = std::move(h.keptStart);
  h.pictureAsked = h.keptAsked;
  h.keptPicture.reset(), h.keptStart.reset(), h.keptAsked.clear();
  h.racing = false, h.watchingRace = false, h.watchOver = false, h.watchAside = false, h.raceDone = false;
  h.Say("race " + h.pictureAsked + ": the lobby's picture again (START off the watch): it runs on in the live lobby view, "
        "the same seat, no new join");
}
extern "C" const char* app_lobby_picture_lobby(void)
{
  if (!g_host || !g_host->session || !g_host->picture)
    return "";
  const auto& lo = g_host->session->Lobby();
  return lo ? lo->lobbyId.c_str() : "";
}

extern "C" void app_lobby_race_taken(int running)
{
  if (!g_host || !g_host->pending)
    return;
  const std::string id = g_host->pending->matchId;
  const bool spectate = g_host->pending->spectate;
  g_host->pending.reset();
  g_host->raceMatch = id;
  if (running)
  {
    // A watched race keeps the reason it is watched for ("Connection too slow for this race · spectating").
    const bool reason = spectate && g_host->told.kind == "requeued";
    if (!reason)
      g_host->Untell("a race starts");
    g_host->racing = true;
    g_host->watchingRace = spectate;
    g_host->watchOver = false;
    g_host->raceDone = false;
    if (reason)
      g_host->told.race = true;   // (told before the race: it stands over the watch too)
    // (a watch with no reason standing is told nothing: the lobby page's own plate says NEXT RACE, after this race
    // (menu_lobby.c), and the line stood over the middle of the watched picture and its results; README.md "Told")
    g_host->lastSerial = 0;
    g_host->lastReportMs = -1000000;
    g_host->lastReport.reset();
    if (fzgx::net::g_tv.on && spectate)   // (Piconet TV's live feed: a new race, its seats' names and machines)
    {
      tv_feed_begin();
      if (g_host->tvStart && g_host->tvStart->matchId == id)
        for (const auto& st : g_host->tvStart->setup.seats)
        {
          fzgx::net::tv::Row row;
          g_host->TvSeatRow(*g_host->tvStart, st.seat, row);
          tv_feed_name(st.seat, row.name ? row.name->c_str() : nullptr, row.machine.c_str());
        }
    }
    g_host->Say("race " + id + (spectate ? ": the game watches it" : ": the game races it"));
    return;
  }
  g_host->Say("race " + id + ": the game could not race it: race over for this player");
  if (g_host->session)
    g_host->session->RaceOver();
  g_host->Effects();
}

extern "C" void app_lobby_race_over(int rejoinable)
{
  if (fzgx::net::g_host)
    ++fzgx::net::g_host->racesOver;
  if (!g_host || !g_host->racing)
    return;
  g_host->racing = false;
  g_host->stopAsked = false;
  const bool watched = std::exchange(g_host->watchingRace, false);
  g_host->watchOver = false;
  if (watched)
    g_host->watchWanted = false;   // (a watch's end lets the switch go: the next running race is never watched unasked)
  if (watched && g_host->told.kind == "watching")
    g_host->Untell("the watched race is over");
  std::string last = watched ? "watched" : "no snapshot";
  if (g_host->lastReport)
  {
    const auto& r = *g_host->lastReport;
    last = "the last snapshot at step " + std::to_string(r.frame) + ":";
    for (const auto& x : r.racers)
      if (x.seat == r.localSeat || x.state == "finished")
        last += " [seat " + std::to_string(x.seat) + " place " + std::to_string(x.place) + " rank " +
                std::to_string(x.rank) + " " + x.state + " " + std::to_string(x.totalMs) + " ms]";
  }
  g_host->Say(std::string("race over") + (rejoinable ? " (left while racing: kept for a rejoin)" : "") + ": " + last);
  if (g_host->session)
    g_host->session->RaceOver(rejoinable != 0);
  g_host->Effects();
  if (watched)
    g_host->TvRaceLeft();
}

extern "C" void app_lobby_race_link(int lost, int seconds_left, int left)
{
  if (g_host && (g_host->racing || !lost))
    g_host->RaceLink(lost != 0, seconds_left, left != 0);
}

extern "C" int app_lobby_race_stop(void) { return !g_host ? 0 : g_host->stopAsked ? 1 : g_host->watchOver ? 2 : 0; }
// Piconet TV: the race the game watched last ended in the game by its mode's rule (TvEnd), not left or lost
extern "C" int app_lobby_tv_ended(void)
{
  return g_host && fzgx::net::g_tv.on && !g_host->raceMatch.empty() && g_host->tvEndedOf == g_host->raceMatch ? 1 : 0;
}

// the racer's machine's emblems (net_lobby.h): named by their pictures' bytes, told with the racer's next telling
extern "C" void app_lobby_set_emblems(const app_lobby_emblem_slot* slots, int n)
{
  using namespace fzgx::net;
  g_emblems.clear(), g_emblemPictures.clear();
  for (int i = 0; slots && i < n && i < 4; ++i)
  {
    if (!slots[i].pic)
      continue;
    Picture pic;
    std::memcpy(pic.data(), slots[i].pic, pic.size());
    lobby::EmblemSlot s;
    s.picture = Sha256Hex(pic.data(), pic.size());
    if (s.picture.empty())
      continue;
    s.part = slots[i].part, s.tilt = slots[i].tilt, s.turn = slots[i].turn, s.flip = slots[i].flip != 0;
    s.x = slots[i].x, s.y = slots[i].y, s.size = slots[i].size;
    g_emblemPictures.emplace(s.picture, pic);
    g_emblems.push_back(std::move(s));
  }
  if (auto* h = g_host)
  {
    auto put = [](Racer& r) {
      if (g_emblems.empty())
        r.emblems.reset();
      else
        r.emblems = g_emblems;
    };
    put(h->config.racer);
    if (h->session)
    {
      Racer r = h->session->RacerNow();
      put(r);
      h->session->SetRacer(r);
    }
  }
}

extern "C" int app_lobby_emblem_picture(const char* name, std::uint8_t* pic)
{
  using namespace fzgx::net;
  if (!name || !pic)
    return 0;
  const std::string n = name;
  const Picture* p = nullptr;
  if (const auto it = g_emblemPictures.find(n); it != g_emblemPictures.end())
    p = &it->second;
  else if (g_host)
    p = g_host->PictureOf(n);
  if (!p)
    return 0;
  std::memcpy(pic, p->data(), p->size());
  return 1;
}

extern "C" int app_lobby_player_emblems_hidden(const char* player_id)
{
  return fzgx::net::g_host && player_id && fzgx::net::g_host->HiddenId(player_id) ? 1 : 0;
}

extern "C" int app_lobby_seat_emblems_hidden(int seat)
{
  return fzgx::net::g_host && seat >= 0 && seat < 32 && (fzgx::net::g_host->hiddenSeats >> seat & 1u) ? 1 : 0;
}

extern "C" int app_lobby_emblem_pixels(std::uint32_t key, std::uint8_t* pic)
{
  if (!fzgx::net::g_host || !pic)
    return 0;
  const auto it = fzgx::net::g_host->keyName.find(key);
  return it == fzgx::net::g_host->keyName.end() ? 0 : app_lobby_emblem_picture(it->second.c_str(), pic);
}

namespace
{
std::optional<app_lobby_machine> g_machine;   // app_lobby_set_racer's, for the next start's racer

// The racer's machine for the link. A custom's is its pilot's (net_lobby.h; the lobby's machine choice stands on the
// pilot's machine for a custom, menu_online.c), whatever stock machine the settings' racer kept beside it
// (app_settings_racer_get: the profile's "machine" stays the last stock one, as the launcher's RacerProfile). Taken
// from m.machine, a custom picked on the lobby's sheet was sent as {that old machine, custom} and then its own pick
// (the pilot) differed from it, which MO_ACT_MACHINE reads as a stock machine chosen: the custom was dropped and the
// pilot's stock machine raced (0.7.33, custom-1).
void PutMachine(fzgx::net::Racer& r, const app_lobby_machine& m)
{
  r.machine = std::clamp(m.custom ? m.pilot : m.machine, 0, 40);
  r.setting = std::clamp(m.setting, 0, 100);
  r.looks.clear();   // (the machine's look is the profile's own: LookOf)
  if (m.stock_colour >= 0 && m.stock_colour <= 3)
    r.stockColor = m.stock_colour;
  else
  {
    r.stockColor.reset();
    r.color.r = static_cast<std::uint8_t>(m.rgb >> 24), r.color.g = static_cast<std::uint8_t>(m.rgb >> 16),
    r.color.b = static_cast<std::uint8_t>(m.rgb >> 8);
  }
  if (m.custom)
  {
    fzgx::net::lobby::CustomMachine c;
    c.body = m.part[0], c.cockpit = m.part[1], c.booster = m.part[2], c.pilot = m.pilot;
    c.colors = std::vector<std::uint32_t>{m.word[0], m.word[1], m.word[2]};
    r.custom = c;
  }
  else
    r.custom.reset();
  if (m.trail)
  {
    fzgx::net::lobby::Rgb c{};
    c.r = static_cast<std::uint8_t>(m.trail >> 24), c.g = static_cast<std::uint8_t>(m.trail >> 16),
    c.b = static_cast<std::uint8_t>(m.trail >> 8);
    fzgx::net::lobby::BoostTrail t;
    t.normal = c, t.boost = c, t.sparks = c;
    r.trail = t;
  }
  else
    r.trail.reset();
}
}   // namespace

extern "C" void app_lobby_keep_racer(const app_lobby_machine* m)
{
  if (!m)
    return;
  g_machine = *m;
  if (auto* h = fzgx::net::g_host)
  {
    PutMachine(h->config.racer, *m);
    if (h->session)
    {
      fzgx::net::Racer r = h->session->RacerNow();
      PutMachine(r, *m);
      h->session->SetRacer(r);
    }
  }
}

extern "C" void app_lobby_set_racer(const app_lobby_machine* m)
{
  if (!m)
    return;
  app_lobby_keep_racer(m);
  if (auto* h = fzgx::net::g_host)
  {
    if (h->session && h->session->ChoiceOpen())
    {
      h->session->ChooseMachine(h->session->RacerNow().machine);   // (the machine choice is open: the Garage's SELECT is the choice)
      h->Effects();
    }
    h->Say("racer: machine " + std::to_string(m->machine) + (m->custom ? " (custom)" : "") +
           ", told at the next machine choice");
  }
}

namespace
{
std::string g_playerKey, g_emblemCacheDir, g_hideFile;   // (app_lobby_set_key, app_lobby_set_emblem_files)
}

extern "C" void app_lobby_set_key(const char* key) { g_playerKey = key ? key : ""; }
extern "C" void app_lobby_set_tv(const char* key, const char* state_path, int names)
{
  using fzgx::net::g_tv;
  g_tv.on = key && *key;
  g_tv.key = key ? key : "";
  g_tv.statePath = state_path ? state_path : "";
  g_tv.names = names != 0;
}

extern "C" int app_lobby_tv_quiet(char* why, int n, int between)
{
  std::string w;
  if (!fzgx::net::g_tv.on || !fzgx::net::g_host || fzgx::net::g_host->stopped || !fzgx::net::g_host->TvQuiet(&w, between != 0))
    return 0;
  if (why && n > 0)
    std::snprintf(why, static_cast<std::size_t>(n), "%s", w.c_str());
  return 1;
}
extern "C" void app_lobby_tv_restarting(void)
{
  if (fzgx::net::g_host)
    fzgx::net::g_host->tvRestart = true;
}

extern "C" void app_lobby_set_emblem_files(const char* cache_dir, const char* hide_file)
{
  g_emblemCacheDir = cache_dir ? cache_dir : "";
  g_hideFile = hide_file ? hide_file : "";
}

extern "C" int app_lobby_start(const char* url, const char* name) { return app_lobby_start_with(url, name, 0); }

static void TestAvatar();

extern "C" int app_lobby_start_with(const char* url, const char* name, int menus)
{
  using namespace fzgx::net;
  if (g_host)
    return 0;
  TestAvatar();
  auto* h = new Host;
  h->config.idle = menus != 0 && !g_tv.on;   // (Piconet TV: a seat, no menus' link: lobby_session.h broadcast)
  if (g_tv.on)
    h->config.broadcast = g_tv.key;
  // (no players' list asked: no one's status is shown before accounts let a player hide or set theirs; README.md "Social")
  h->t0 = NetNowMs();
  h->config.server = url;
  h->config.serverHost = HostOf(url);
  h->config.racer.name = g_tv.on ? "PICONET TV" : name && *name ? name : "NATIVE";
  if (!g_playerKey.empty() && !g_tv.on)
    h->config.key = g_playerKey;
  // (the menus' link takes a race of the player's back after the program ended during it: Hello.Rejoins; only with a
  // key, which is what the server knows the seat's player by)
  h->config.rejoins = h->config.idle && h->config.key.has_value();
  // (the hello says the game races the rolling start on the racing lines: Hello.RollingLines; a seat of Piconet TV too,
  // which runs every race it is sent)
  h->config.rollingLines = app_lobby_rolling_lines && app_lobby_rolling_lines() != 0;
  if (!g_emblems.empty())
    h->config.racer.emblems = g_emblems;
  if (g_machine)
    PutMachine(h->config.racer, *g_machine);
  h->config.line = kLine;
  h->config.modesApi = kModesApi;
  h->config.packJudge = PackJudge;
  const std::string build = OwnBuild();
  if (!build.empty())
    h->config.build = build;
  NetOptions o;
  o.url = url;
  o.keepAliveSeconds = lobby::kKeepAliveSeconds;
  o.mostMessage = kMaxMessageBytes;
  o.userAgent = "piconet-native/" APP_VERSION;
  if (const char* ca = std::getenv("PICONET_CA_BUNDLE"))
    o.caBundle = ca;
  std::string why;
  if (!h->net.Start(o, &why))
  {
    std::fprintf(stderr, "lobby: %s\n", why.c_str());
    delete h;
    return -1;
  }
  g_host = h;
  {   // the emblems' cache and hide list (app_lobby_set_emblem_files: none in a run without folders)
    const std::string& cache = g_emblemCacheDir;
    const std::string& hide = g_hideFile;
    h->files = std::make_unique<EmblemFiles>(cache, hide, [](const std::uint8_t* d, std::size_t n) { return Sha256Hex(d, n); });
    h->Say("emblems: " + (!cache.empty() ? "the disk cache in " + cache : std::string("no disk cache (no folders)")) +
           (!hide.empty() ? ", the hide list " + hide : std::string(", the hide list in memory only")) +
           (h->config.key ? ", the player's key sent" : ", no key (a random tag each visit)") +
           (h->askOff ? "; PICONET_TEST_EMBLEM_NO_ASK: no picture is asked of the server" : ""));
  }
  if (menus || g_tv.on)   // (Piconet TV: the status's view of the race watched: its mode's progress and length, TvFrame)
    h->feed.Start(url, o.caBundle);
  h->Say("the network thread runs: " + std::string(url) + " (" + h->config.racer.name + ")" +
         (g_tv.on ? ", Piconet TV: a broadcaster seat (the key from the TV's start; never said)"
                  : menus ? ", the menus' link: no queue until the player asks" : ""));
  APP_AT_END(app_lobby_stop);
  return 0;
}

extern "C" void app_lobby_frame(void)
{
  using namespace fzgx::net;
  if (!g_host || g_host->stopped)
    return;
  NetEvent e;
  while (g_host->net.Poll(e))
    g_host->Event(e);
  if (!g_host->toSay.empty() && g_host->session && g_host->session->Lobby())
  {
    for (const auto& t : g_host->toSay)
      g_host->session->Chat(t);
    g_host->toSay.clear();
  }
  g_host->Effects();
  g_host->ReportRace(false);
  g_host->Effects();
  g_host->WatchFrame();
  g_host->Effects();
  g_host->Attention();
  g_host->TvFrame();
  g_host->Report();
  g_host->EmblemsFrame();
  g_host->PingFrame();
  g_host->CustomFrame();
  g_host->ModeFileFrame();
  g_host->Script();
  g_host->Ready();
  bool failed = false;
  const bool fresh = g_host->feed.Take(g_host->served, failed);
  if (fresh)
  {
    g_host->statusOk = true, g_host->statusAt = NetNowMs();
    std::vector<std::string> listed;   // (an answered status: the lobbies' numbers, lobby_numbers.h)
    for (const auto& l : g_host->served.lobbies)
      listed.push_back(l.id);
    const bool own = g_host->session && g_host->session->Lobby();
    g_host->lobbyNumbers.Status(listed, own ? g_host->session->Lobby()->lobbyId : std::string());
    if (g_host->session)
      g_host->session->StatusListed(listed);   // (a gone lobby the status no longer lists leaves the gone list)
    g_host->RaceOverPrune();
  }
  g_host->statusFailed = failed;
  g_host->FactsLog(fresh);
}

extern "C" void app_lobby_chat(const char* text)
{
  if (fzgx::net::g_host && text && *text)
    fzgx::net::g_host->toSay.emplace_back(text);
}

extern "C" void app_lobby_stop(void)
{
  using namespace fzgx::net;
  if (!g_host || g_host->stopped)
    return;
  g_host->stopped = true;
  g_host->TvFrame(true);   // (Piconet TV: the state file says offline)
  if (g_host->session)
    g_host->session->Stop();
  g_host->net.Stop();   // (the link closed with a close frame, the thread joined)
  g_host->feed.Stop();
  NetEvent e;
  while (g_host->net.Poll(e))
    if (e.kind == NetEvent::Kind::Log)
      g_host->Say(e.text);
  g_host->Say("stopped");
  // (the host is left: the program is ending)
}

extern "C" void app_lobby_view(menu_online_view* out)
{
  if (!fzgx::net::g_host)
  {
    std::memset(out, 0, sizeof *out);
    out->starts_in_ms = -1, out->course = -1;
    return;
  }
  fzgx::net::g_host->View(out);
}

extern "C" int app_lobby_chat_line(int channel, std::uint32_t index, mo_chat_line* out)
{
  using namespace fzgx::net;
  if (!g_host || channel < 0 || channel > 1)
    return 0;
  const std::uint32_t count = g_host->uiCount[channel], kept = static_cast<std::uint32_t>(g_host->ui[channel].size());
  if (index >= count || index < count - kept)
    return 0;
  const UiLine& l = g_host->ui[channel][index - (count - kept)];
  Copy(out->name, sizeof out->name, l.name);
  Copy(out->text, sizeof out->text, l.text);
  Copy(out->id, sizeof out->id, l.id);
  out->own = l.own, out->notice = l.notice, out->order = l.order;
  return 1;
}

// the player's avatar (MO_ACT_AVATAR from menu_online_avatar_set: "NAME" or "NAME PICTURE", the picture's base64 when
// the menu found it among the kept emblems; "" none): kept here whether a link runs or not, for the next hello. A name
// that is no picture's name is none; a picture whose bytes do not give its name is not kept (the name still goes)
static void AvatarAct(const std::string& arg)
{
  using namespace fzgx::net;
  const auto sp = arg.find(' ');
  const std::string name = arg.substr(0, sp);
  g_avatar = IsEmblemName(name) ? name : std::string();
  g_avatarPicture.reset();
  if (!g_avatar.empty() && sp != std::string::npos && IsEmblemPicture(arg.substr(sp + 1)))
  {
    const Picture pic = PictureOfText(arg.substr(sp + 1));
    if (Sha256Hex(pic.data(), pic.size()) == g_avatar)
      g_avatarPicture = pic;
  }
  std::fprintf(stderr, "lobby: avatar: %s%s\n", g_avatar.empty() ? "none" : g_avatar.substr(0, 8).c_str(),
               g_avatar.empty() ? "" : g_avatarPicture ? " (its picture here)" : " (no picture given, or not its name's bytes)");
}

// PICONET_TEST_AVATAR=1 (a test's): a made-up avatar picture declared at the link's start, as menu_online_avatar_set
// would hand one over (the avatar picker is the menu's)
static void TestAvatar()
{
  using namespace fzgx::net;
  if (!std::getenv("PICONET_TEST_AVATAR") || !g_avatar.empty())
    return;
  Picture p{};
  for (std::size_t i = 0; i < p.size(); i += 2)
    p[i] = static_cast<std::uint8_t>(0x80 | (i / 64 & 0x7c)), p[i + 1] = static_cast<std::uint8_t>(i / 2);
  AvatarAct(Sha256Hex(p.data(), p.size()) + " " + PictureText(p));
}

extern "C" void app_lobby_act(int act, const char* arg)
{
  if (act == MO_ACT_AVATAR)
    AvatarAct(arg ? arg : "");
  if (fzgx::net::g_host)
    fzgx::net::g_host->Act(act, arg);
}

extern "C" int app_lobby_custom_lobby(int i, mo_custom_lobby* out)
{
  using namespace fzgx::net;
  if (!g_host || i < 0 || i >= static_cast<int>(g_host->browserRows.size()))
    return 0;
  *out = g_host->browserRows[i];
  return 1;
}

extern "C" int app_lobby_rule(int list, int row, mo_rule_row* out)
{
  using namespace fzgx::net;
  if (!g_host)
    return 0;
  const auto& rows = list == MO_RULES_EDITOR ? g_host->editorRows : g_host->lobbyRuleRows;
  if (row < 0 || row >= static_cast<int>(rows.size()))
    return 0;
  *out = rows[row];
  return 1;
}

extern "C" int app_lobby_preset(char* out, int bytes)
{
  using namespace fzgx::net;
  if (!g_host || !out || bytes <= 0)
    return 0;
  const std::string body = g_host->Preset();
  if (body.empty() || static_cast<int>(body.size()) >= bytes)
    return 0;
  std::memcpy(out, body.data(), body.size());
  out[body.size()] = 0;
  return static_cast<int>(body.size());
}

extern "C" int app_lobby_preset_default(char* out, int bytes)
{
  using namespace fzgx::net;
  if (!g_host || !out || bytes <= 0)
    return 0;
  const std::string body = g_host->PresetDefault();
  if (body.empty() || static_cast<int>(body.size()) >= bytes)
    return 0;
  std::memcpy(out, body.data(), body.size());
  out[body.size()] = 0;
  return static_cast<int>(body.size());
}

extern "C" int app_lobby_script(const char* path)
{
  using namespace fzgx::net;
  std::ifstream in(path ? path : "", std::ios::binary);
  if (!g_host || !in)
  {
    std::fprintf(stderr, "lobby: the lobby script %s cannot be read\n", path ? path : "(none)");
    return -1;
  }
  for (std::string line; std::getline(in, line);)
  {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
      line.pop_back();
    const auto at = line.find_first_not_of(" \t");
    if (at != std::string::npos && line[at] != '#')
      g_host->script.push_back(line.substr(at));
  }
  g_host->Say("script: " + std::to_string(g_host->script.size()) + " lines from " + path);
  return 0;
}

extern "C" int app_lobby_in_lobby(void)
{
  return fzgx::net::g_host && fzgx::net::g_host->session && fzgx::net::g_host->session->Lobby() ? 1 : 0;
}

extern "C" int app_lobby_emblem(std::uint32_t key, char* out, int n)
{
  if (!fzgx::net::g_host || !out || n <= 0)
    return 0;
  const auto& m = fzgx::net::g_host->emblemText;
  const auto it = m.find(key);
  if (it == m.end() || static_cast<int>(it->second.size()) >= n)
    return 0;
  std::memcpy(out, it->second.data(), it->second.size());
  out[it->second.size()] = 0;
  return static_cast<int>(it->second.size());
}
