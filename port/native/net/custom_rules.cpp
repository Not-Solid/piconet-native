// A custom lobby's rules as the launcher says them and as its host sets them (custom_rules.h says what and from where).
// Each function names the C# it follows; the words are the launcher's, word for word.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "custom_rules.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "course_names.g.h"
#include "lobby_checks.h"

namespace fzgx::net::rules
{
namespace hr = host_rules;
using lobby::CpuFillMode;
using lobby::Map;
using lobby::ModeParamKind;
using lobby::ModeType;
using lobby::SettingRange;

namespace
{
constexpr const char* kDot = " \xC2\xB7 ";   // " · "

std::string N(int v) { return std::to_string(v); }

std::string Joined(const std::vector<std::string>& parts)
{
  std::string out;
  for (const auto& p : parts)
    if (!p.empty())
      out += (out.empty() ? "" : kDot) + p;
  return out;
}

bool Has(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

std::optional<int> TermOf(const Map& m, const std::string& key)
{
  std::optional<int> out;
  for (const auto& [k, v] : m)
    if (k == key)
      out = v;   // (a dictionary read from JSON: the last of a key)
  return out;
}

float F(std::int32_t bits)
{
  float f;
  std::memcpy(&f, &bits, sizeof f);
  return f;
}

std::int32_t Bits(float f)
{
  std::int32_t b;
  std::memcpy(&b, &f, sizeof b);
  return b;
}

// .NET's custom numeric format "0.#…" (decimals places at most): the value's first `sig` significant digits (15 for
// a double, 7 for a float), then rounded half away from zero, trailing zeros dropped
std::string Custom(double v, int sig, int decimals)
{
  if (std::isnan(v))
    return "NaN";   // (.NET's words for the values no number is)
  if (std::isinf(v))
    return v < 0 ? "-\xE2\x88\x9E" : "\xE2\x88\x9E";
  if (v == 0)
    return "0";
  char e[64];
  std::snprintf(e, sizeof e, "%.*e", sig - 1, std::fabs(v));
  std::string digits;
  const char* p = e;
  for (; *p && *p != 'e'; ++p)
    if (*p >= '0' && *p <= '9')
      digits += *p;
  const int exp = std::atoi(p + 1);   // value = 0.digits x 10^(exp + 1)
  int point = exp + 1;                // digits before the point
  int keep = point + decimals;
  if (keep < 0)
    return "0";
  if (keep < static_cast<int>(digits.size()))
  {
    const bool up = digits[keep] >= '5';
    digits.resize(keep);
    if (up)
    {
      int i = keep - 1;
      for (; i >= 0 && digits[i] == '9'; --i)
        digits[i] = '0';
      if (i >= 0)
        ++digits[i];
      else
        digits.insert(digits.begin(), '1'), ++point;
    }
  }
  std::string whole, frac;
  for (int i = 0; i < point; ++i)
    whole += i < static_cast<int>(digits.size()) ? digits[i] : '0';
  for (int i = std::max(point, 0); i < static_cast<int>(digits.size()); ++i)
    frac += digits[i];
  if (point < 0)
    frac = std::string(-point, '0') + frac;
  while (!frac.empty() && frac.back() == '0')
    frac.pop_back();
  if (whole.empty())
    whole = "0";
  if (whole.find_first_not_of('0') == std::string::npos && frac.empty())
    return "0";
  return (v < 0 ? "-" : "") + whole + (frac.empty() ? "" : "." + frac);
}

// one UTF-8 character at s[i]: its code point and its length
std::uint32_t CodePoint(const std::string& s, std::size_t i, std::size_t& n)
{
  const auto c = static_cast<unsigned char>(s[i]);
  n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
  if (i + n > s.size())
    n = 1;
  std::uint32_t cp = n == 1 ? c : n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
  for (std::size_t k = 1; k < n; ++k)
    cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
  return cp;
}

// char.IsWhiteSpace
bool White(std::uint32_t c)
{
  return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
         c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

std::size_t Utf16Units(const std::string& s)
{
  std::size_t units = 0, n = 0;
  for (std::size_t i = 0; i < s.size(); i += n)
    units += CodePoint(s, i, n) >= 0x10000 ? 2 : 1;
  return units;
}

// the first `units` UTF-16 units of s (a pair cut in two is left out)
std::string Utf16Head(const std::string& s, std::size_t units)
{
  std::size_t at = 0, n = 0, used = 0;
  while (at < s.size())
  {
    const std::size_t w = CodePoint(s, at, n) >= 0x10000 ? 2 : 1;
    if (used + w > units)
      break;
    used += w, at += n;
  }
  return s.substr(0, at);
}

std::vector<const HostRule*> MakeSettable()
{
  std::vector<const HostRule*> out;
  for (const HostRule* r : hr::ALL)
    if (r->reach != hr::Reach::Server && r->kind != hr::Kind::Courses && r->kind != hr::Kind::Machines)
      out.push_back(r);
  return out;
}

const HostRule& Rule(const char* name) { return *hr::Named(name); }

// the stat pack as it is raced: the mode's when it names one ("": stock), else the lobby's (none: stock)
std::optional<std::string> Pack(const LobbyRules* rules)
{
  if (rules && rules->mode && rules->mode->pack)
    return rules->mode->pack->empty() ? std::nullopt : rules->mode->pack;
  return rules ? rules->statPack : std::nullopt;
}

std::string CpusText(int v) { return kCpuFillChoices[v >= 0 && v <= 2 ? v : 0]; }

// ModeTeams' lobby rule as the summary says it: "3 teams"
std::string TeamsLine(const LobbyRules& rules)
{
  const auto teams = Value(rules, kTeamsKey);
  return rules.mode && teams && *teams > 0 ? N(*teams) + " teams" : "";
}

std::optional<SettingRange> Sound(std::optional<int> low, std::optional<int> high)
{
  if (!low || !high)
    return std::nullopt;
  SettingRange r;
  r.low = *low, r.high = *high;
  return IsSound(r) ? std::optional<SettingRange>(r) : std::nullopt;
}

// CustomRules.SettingOf: the range the mode's two settings of the machine setting give ("from" and "to")
std::optional<SettingRange> SettingOf(const std::vector<ModeParam>& declared, const std::vector<std::int32_t>& values)
{
  std::vector<int> ends;
  for (std::size_t i = 0; i < declared.size(); ++i)
    if (declared[i].rule == "machine-setting")
      ends.push_back(values[i]);
  return ends.size() == 2 ? Sound(ends[0], ends[1]) : std::nullopt;
}

// CustomRules.Moved: the rules of the whole list whose value is not Quick Play's
std::vector<std::string> Moved(const LobbyRules* rules, const LobbyRules& quickPlay)
{
  std::vector<std::string> out;
  if (!rules)
    return out;
  auto differs = [&](const std::string& key) {
    const auto v = Value(*rules, key);
    return v && v != Value(quickPlay, key);
  };
  for (const HostRule* r : Settable())
  {
    const std::string name(r->name);
    bool moved;
    switch (r->kind)
    {
    case hr::Kind::Pack: moved = rules->statPack != quickPlay.statPack; break;
    case hr::Kind::Range: moved = differs(name) || differs(kSettingHighKey); break;
    case hr::Kind::Course: moved = differs(name) || (Value(*rules, name) == kFixed && differs(kFixedCourseKey)); break;
    default: moved = differs(name); break;
    }
    if (moved)
      out.push_back(name);
  }
  return out;
}

// CustomRules.Grouped: the groups of the whole list (every settable rule is named in one)
struct Grouping
{
  const char* heading;
  std::vector<const char*> names;
};
const std::vector<Grouping>& Grouped()
{
  static const std::vector<Grouping> g = {
      {"Race", {"course-select", "laps", "racers", "cpu-fill", "cpu-level", "boost-start", "finish-limit", "mine-regen"}},
      {"Machines", {"machine-setting", "stat-pack", "mixed-packs"}},
      {"Lobby", {"vote-seconds", "choose-seconds", "voting-minimum"}},
      {"Connection", {"latency-limit"}},
  };
  return g;
}
}  // namespace

const char* const kCpuLevels[4] = {"Novice", "Standard", "Expert", "Master"};
const char* const kCpuFillChoices[3] = {"Vote", "Always", "Off"};
const char* const kStock = "Stock";

// ------------------------------------------------------------------ Online.Protocol LobbyRules

const std::vector<const HostRule*>& Settable()
{
  static const std::vector<const HostRule*> s = MakeSettable();
  return s;
}

const std::vector<std::string>& Keys()
{
  static const std::vector<std::string> k = [] {
    std::vector<std::string> out;
    for (const HostRule* r : Settable())
      if (r->kind != hr::Kind::Pack)
        out.emplace_back(r->name);
    out.emplace_back(kSettingHighKey), out.emplace_back(kFixedCourseKey), out.emplace_back(kTeamsKey);
    return out;
  }();
  return k;
}

const std::vector<std::string>& LobbyKeys()
{
  static const std::vector<std::string> k = {"racers", "latency-limit", "vote-seconds", "choose-seconds", "voting-minimum",
                                             "course-select", kFixedCourseKey};
  return k;
}

const std::vector<std::string>& ModeKeys()
{
  static const std::vector<std::string> k = [] {
    std::vector<std::string> out;
    for (const auto& key : Keys())
      if (!Has(LobbyKeys(), key))
        out.push_back(key);
    return out;
  }();
  return k;
}

std::optional<int> Value(const LobbyRules& r, const std::string& key) { return TermOf(r.values, key); }

void Put(Map& values, const std::string& key, int v)
{
  for (auto& [k, x] : values)
    if (k == key)
    {
      x = v;
      return;
    }
  values.emplace_back(key, v);
}

std::vector<std::string> Differing(const LobbyRules& r, const LobbyRules& quickPlay)
{
  auto differs = [&](const std::string& key) {
    const auto v = Value(r, key);
    return v && v != Value(quickPlay, key);
  };
  std::vector<std::string> out;
  for (const HostRule* rule : Settable())
  {
    const std::string name(rule->name);
    if (!Has(LobbyKeys(), name))
      continue;
    const bool d = rule->kind == hr::Kind::Course
                       ? differs(name) || (Value(r, name) == kFixed && differs(kFixedCourseKey))
                       : differs(name);
    if (d)
      out.push_back(name);
  }
  return out;
}

// ------------------------------------------------------------------ Launcher.Core's tables

std::string CourseName(int course)
{
  // Online.Protocol CourseNames.Name (protocol/courses.toml): "Lightning: Half Pipe", "Story: High-Stakes Jumps",
  // "Story: Chapter 2", else "Course N"
  for (const auto& c : fzgx::courses::COURSES)
    if (c.course == course)
      return std::string(c.place) + ": " + c.track;
  if (course >= fzgx::courses::FIRST_STORY_STAGE && course < fzgx::courses::FIRST_STORY_STAGE + fzgx::courses::STORY_CHAPTERS)
  {
    if (const char* t = fzgx::courses::StoryName(course))
      return std::string("Story: ") + t;
    return "Story: Chapter " + std::to_string(course - fzgx::courses::FIRST_STORY_STAGE + 1);
  }
  return "Course " + std::to_string(course);
}

const std::vector<Cup>& CourseCups()
{
  // Launcher.Core CourseCups.All: every course in the game's order, with its cup
  static const std::vector<Cup> all = {
      {"Ruby", 1},      {"Ruby", 16},     {"Ruby", 26},     {"Ruby", 8},       {"Ruby", 5},       {"Sapphire", 14},
      {"Sapphire", 13}, {"Sapphire", 11}, {"Sapphire", 7},  {"Sapphire", 3},   {"Emerald", 15},   {"Emerald", 10},
      {"Emerald", 29},  {"Emerald", 9},   {"Emerald", 27},  {"Diamond", 24},   {"Diamond", 25},   {"Diamond", 17},
      {"Diamond", 21},  {"Diamond", 28},  {"AX", 31},       {"AX", 32},        {"AX", 33},        {"AX", 34},
      {"AX", 35},       {"AX", 36},       {"Story", 39},    {"Story", 43},     {"Story", 44},     {"Story", 45},
  };
  return all;
}

const char* MachineName(int machine)
{
  // Online.Protocol GameMachines.cs, Machines.Names
  static const char* const names[41] = {
      "Red Gazelle", "White Cat", "Golden Fox", "Iron Tiger", "Fire Stingray", "Wild Goose", "Blue Falcon", "Deep Claw",
      "Great Star", "Little Wyvern", "Mad Wolf", "Super Piranha", "Death Anchor", "Astro Robin", "Big Fang", "Sonic Phantom",
      "Green Panther", "Hyper Speeder", "Space Angler", "King Meteor", "Queen Meteor", "Twin Noritta", "Night Thunder",
      "Wild Boar", "Blood Hawk", "Wonder Wasp", "Mighty Typhoon", "Mighty Hurricane", "Crazy Bear", "Black Bull",
      "Dark Schneider", "Fat Shark", "Cosmic Dolphin", "Pink Spider", "Magic Seagull", "Silver Rat", "Spark Moon",
      "Bunny Flash", "Groovy Taxi", "Rolling Turtle", "Rainbow Phoenix"};
  return machine >= 0 && machine < 41 ? names[machine] : "";
}

// ------------------------------------------------------------------ CustomRules

const LobbyRules& Defaults()
{
  // QuickPlayDefaults.Whole(): every settable rule's default, the lobby times the service's (vote 10 s, choice 40 s,
  // voting minimum 10), the machine setting Quick Play's 100 at both ends
  static const LobbyRules d = [] {
    LobbyRules r;
    for (const HostRule* rule : Settable())
    {
      if (rule->kind == hr::Kind::Pack)
        continue;
      const std::string name(rule->name);
      const int v = name == "vote-seconds" ? 10 : name == "choose-seconds" ? 40 : name == "voting-minimum" ? 10
                  : name == "machine-setting" ? 100 : rule->default_;
      r.values.emplace_back(name, v);
    }
    r.values.emplace_back(kSettingHighKey, 100);
    return r;
  }();
  return d;
}

int RuleValue(const LobbyRules* rules, const std::string& key, const LobbyRules* quickPlay)
{
  if (rules)
    if (auto v = Value(*rules, key))
      return *v;
  if (quickPlay)
    if (auto v = Value(*quickPlay, key))
      return *v;
  return Value(Defaults(), key).value_or(0);
}

int Raced(const LobbyRules* rules, const std::string& key, const LobbyRules* quickPlay)
{
  if (rules && rules->mode && rules->mode->terms)
    if (auto owned = TermOf(*rules->mode->terms, key))
      return *owned;
  return RuleValue(rules, key, quickPlay);
}

std::string CustomsLine(bool off) { return off ? "No custom machines" : ""; }

std::string CoursesLine(const std::optional<std::vector<std::int32_t>>& courses)
{
  if (!courses || courses->empty())
    return "";
  return courses->size() == 1 ? CourseName((*courses)[0]) + " only" : N(static_cast<int>(courses->size())) + " courses";
}

std::string MachinesLine(const std::optional<std::vector<std::int32_t>>& machines)
{
  if (!machines || machines->empty() || machines->size() >= 41)
    return "";
  if (machines->size() == 1 && (*machines)[0] >= 0 && (*machines)[0] < 41)
    return std::string(MachineName((*machines)[0])) + " only";
  return N(static_cast<int>(machines->size())) + " machines";
}

std::string RangeText(const SettingRange& r) { return r.low == r.high ? N(r.low) : N(r.low) + "-" + N(r.high); }
std::string SettingText(const SettingRange& r) { return std::string(Rule("machine-setting").label) + " " + RangeText(r); }
std::string MinesText(int ms)
{
  return std::string(Rule("mine-regen").label) + (ms <= 0 ? " Off" : " " + N(ms) + " " + std::string(Rule("mine-regen").unit));
}

std::optional<SettingRange> ModeSetting(const LobbyRules* rules)
{
  if (!rules || !rules->mode || !rules->mode->terms)
    return std::nullopt;
  return Sound(TermOf(*rules->mode->terms, "machine-setting"), TermOf(*rules->mode->terms, kSettingHighKey));
}

std::optional<SettingRange> RacedSetting(const LobbyRules& rules)
{
  if (auto m = ModeSetting(&rules))
    return m;
  return Sound(Value(rules, "machine-setting"), Value(rules, kSettingHighKey));
}

std::string ParamsLine(const std::optional<std::vector<ModeParam>>& declared, const std::optional<std::vector<std::int32_t>>& values,
                       std::optional<int> stats, std::optional<SettingRange> setting)
{
  if (!declared || !values || values->size() != declared->size())
    return "";
  if (!setting)
    setting = SettingOf(*declared, *values);
  struct M
  {
    const ModeParam* p;
    int v, i;
  };
  std::vector<M> moved;
  for (std::size_t i = 0; i < declared->size(); ++i)
    if ((*values)[i] != (*declared)[i].default_)
      moved.push_back({&(*declared)[i], (*values)[i], static_cast<int>(i)});
  auto end = [&](const ModeParam& p) { return setting && p.rule == "machine-setting"; };
  int first = -1;
  for (std::size_t k = 0; k < moved.size() && first < 0; ++k)
    if (end(*moved[k].p))
      first = static_cast<int>(k);
  std::vector<std::string> parts;
  for (std::size_t k = 0; k < moved.size(); ++k)
  {
    const auto& x = moved[k];
    if (!end(*x.p))
      parts.push_back(x.p->label + " " + ParamText(*x.p, x.v, stats && x.i == *stats));
    else if (static_cast<int>(k) == first)
      parts.push_back(SettingText(*setting));
  }
  return Joined(parts);
}

std::string Said(const std::string& name, const LobbyRules& rules, const LobbyRules* quickPlay)
{
  auto V = [&](const std::string& key) { return RuleValue(&rules, key, quickPlay); };
  const int v = V(name);
  auto label = [](const char* n) { return std::string(Rule(n).label); };
  if (name == "laps")
    return v == 0 ? "unlimited laps" : v == 1 ? "1 lap" : N(v) + " laps";
  if (name == "racers")
    return N(v) + " racers";
  if (name == "cpu-level")
    return label("cpu-level") + " " + kCpuLevels[std::clamp(v, 0, 3)];
  if (name == "cpu-fill")
    return label("cpu-fill") + " " + CpusText(v);
  if (name == "course-select")
    return v == kRandom ? label("course-select") + " Random" : v == kFixed ? CourseName(V(kFixedCourseKey)) : label("course-select") + " Vote";
  if (name == "boost-start")
    return label("boost-start") + (v != 0 ? " On" : " Off");
  if (name == "finish-limit")
    return v == 0 ? label("finish-limit") + " Off" : label("finish-limit") + " " + N(v) + " s";
  if (name == "mine-regen")
    return MinesText(v);
  if (name == "machine-setting")
    return SettingText(Range(&rules, quickPlay));
  if (name == "stat-pack")
    return label("stat-pack") + " " + Pack(&rules).value_or(kStock);
  if (name == "mixed-packs")
    return label("mixed-packs") + (v != 0 ? " On" : " Off");
  if (name == "vote-seconds")
    return label("vote-seconds") + " " + N(v) + " s";
  if (name == "choose-seconds")
    return label("choose-seconds") + " " + N(v) + " s";
  if (name == "voting-minimum")
    return label("voting-minimum") + " " + N(v);
  if (name == "latency-limit")
    return label("latency-limit") + " " + N(v) + " ms";
  return "";
}

std::string Summary(const LobbyRules* rules, const LobbyRules* quickPlay)
{
  if (!rules)
    return "";
  const LobbyRules& against = quickPlay ? *quickPlay : Defaults();
  std::vector<std::string> parts;
  const auto* mode = rules->mode ? &*rules->mode : nullptr;
  parts.push_back(mode ? mode->name : "");
  parts.push_back(mode ? ParamsLine(mode->params, mode->values, mode->packParam, ModeSetting(rules)) : "");
  for (const auto& name : Differing(*rules, against))
    parts.push_back(Said(name, *rules, &against));
  parts.push_back(TeamsLine(*rules));
  parts.push_back(mode ? CoursesLine(mode->courses) : "");
  parts.push_back(mode ? MachinesLine(mode->machines) : "");
  parts.push_back(CustomsLine(mode && mode->customsOff));
  return Joined(parts);
}

std::string ValueText(const HostRule& rule, const LobbyRules* rules, const LobbyRules* quickPlay)
{
  const std::string name(rule.name);
  const int v = Raced(rules, name, quickPlay);
  if (name == "laps" && v == kLapsByCourse)
    return "By course";
  if (name == "laps" && v == 0)
    return "Unlimited";
  if (name == "cpu-level")
    return kCpuLevels[std::clamp(v, 0, 3)];
  if (name == "cpu-fill")
    return CpusText(v);
  if (name == "course-select")
    return v == kFixed ? CourseName(Raced(rules, kFixedCourseKey, quickPlay)) : v == kVote ? "Vote" : v == kRandom ? "Random" : N(v);
  if (name == "finish-limit")
    return v == 0 ? "Off" : N(v) + " s";
  if (name == "machine-setting")
  {
    SettingRange r;
    r.low = Raced(rules, "machine-setting", quickPlay), r.high = Raced(rules, kSettingHighKey, quickPlay);
    return RangeText(r);
  }
  if (name == "stat-pack")
    return Pack(rules).value_or(kStock);
  if (name == "vote-seconds" || name == "choose-seconds")
    return N(v) + " s";
  if (name == "latency-limit")
    return N(v) + " ms";
  switch (rule.kind)
  {
  case hr::Kind::Switch: return v != 0 ? "On" : "Off";
  case hr::Kind::Delay: return v == 0 ? "Off" : N(v) + " ms";
  default: return N(v);
  }
}

SettingRange Range(const LobbyRules* rules, const LobbyRules* quickPlay)
{
  SettingRange r;
  r.low = RuleValue(rules, "machine-setting", quickPlay), r.high = RuleValue(rules, kSettingHighKey, quickPlay);
  return r;
}

std::vector<Group> AllRules(const LobbyRules* rules, const LobbyRules* quickPlay)
{
  std::vector<std::string> differing = Moved(rules, quickPlay ? *quickPlay : Defaults());
  auto lobbyOnly = [&] {
    std::vector<std::string> kept;
    for (const auto& d : differing)
      if (Has(LobbyKeys(), d))
        kept.push_back(d);
    return kept;
  };
  const LobbyMode* mode = rules && rules->mode ? &*rules->mode : nullptr;
  if (mode && mode->params && mode->values && mode->values->size() == mode->params->size())
  {
    std::vector<std::string> kept = lobbyOnly();
    for (std::size_t i = 0; i < mode->params->size(); ++i)
    {
      const auto& p = (*mode->params)[i];
      if (!p.rule.empty() && (*mode->values)[i] != p.default_ && !Has(kept, p.rule))
        kept.push_back(p.rule);
    }
    differing = kept;
  }
  else if (mode)
    differing = lobbyOnly();
  std::vector<Group> groups;
  for (std::size_t i = 0; i < Grouped().size(); ++i)
  {
    Group g;
    g.later = i > 0;
    g.heading = Grouped()[i].heading;
    for (const char* n : Grouped()[i].names)
    {
      const HostRule* r = hr::Named(n);
      if (std::find(Settable().begin(), Settable().end(), r) == Settable().end())
        continue;
      g.rows.push_back(Row::Value_(std::string(r->label), ValueText(*r, rules, quickPlay), Has(differing, n)));
    }
    groups.push_back(std::move(g));
  }
  if (!mode)
    return groups;
  Group m;
  m.heading = "Mode";
  m.rows.push_back(Row::Value_("Mode", mode->name, true, mode->about));
  if (!mode->shareCode.empty())
    m.rows.push_back(Row::Value_("Mode code", mode->shareCode));
  if (const auto teams = Value(*rules, kTeamsKey); teams && *teams > 0)
    m.rows.push_back(Row::Value_("Teams", N(*teams), true));
  if (mode->params && mode->values && mode->values->size() == mode->params->size())
    for (std::size_t i = 0; i < mode->params->size(); ++i)
    {
      const auto& p = (*mode->params)[i];
      if (p.rule.empty())
        m.rows.push_back(Row::Value_(p.label, ParamText(p, (*mode->values)[i], mode->packParam && static_cast<int>(i) == *mode->packParam),
                                     (*mode->values)[i] != p.default_));
    }
  if (const auto c = CoursesLine(mode->courses); !c.empty())
    m.rows.push_back(Row::Value_("Courses", c, true));
  if (const auto ms = MachinesLine(mode->machines); !ms.empty())
    m.rows.push_back(Row::Value_("Machines", ms, true));
  if (mode->customsOff)
    m.rows.push_back(Row::Value_("Custom machines", "Not allowed", true));
  std::vector<Group> out{std::move(m)};
  for (auto& g : groups)
  {
    g.later = true;
    out.push_back(std::move(g));
  }
  return out;
}

// ------------------------------------------------------------------ the rows (RuleRows.cs)

Row Row::Value_(std::string label, std::string value, bool marked, std::string note)
{
  Row r;
  r.kind = RowKind::Value, r.label = std::move(label), r.value = std::move(value), r.marked = marked, r.note = std::move(note);
  return r;
}

Row Row::Text_(std::string label, std::string hint, int most, bool secret, std::string text)
{
  Row r;
  r.kind = RowKind::Text, r.label = std::move(label), r.hint = std::move(hint), r.most = most, r.secret = secret;
  r.text = std::move(text);
  return r;
}

Row Row::Switch_(std::string label, bool on)
{
  Row r;
  r.kind = RowKind::Switch, r.label = std::move(label), r.on = on;
  return r;
}

Row Row::Choice_(std::string label, std::vector<std::string> options, int selected)
{
  Row r;
  r.kind = RowKind::Choice, r.label = std::move(label), r.options = std::move(options);
  r.selected = std::clamp(selected, 0, std::max(0, static_cast<int>(r.options.size()) - 1));
  return r;
}

Row Row::Segmented_(std::string label, std::vector<std::string> options, int selected)
{
  Row r = Choice_(std::move(label), std::move(options), selected);
  r.kind = RowKind::Segmented;
  return r;
}

Row Row::Stepper_(std::string label, int value, int minimum, int maximum, int step, std::string unit)
{
  Row r;
  r.kind = RowKind::Stepper, r.label = std::move(label), r.minimum = minimum, r.maximum = maximum, r.step = step;
  r.unit = std::move(unit);
  r.number = std::clamp(value, minimum, maximum);   // (the initial value is only clamped, as the C#'s)
  return r;
}

Row Row::Laps_(std::string label, int value, int maximum, bool unlimited)
{
  Row r;
  r.kind = RowKind::Laps, r.label = std::move(label), r.minimum = 1, r.maximum = maximum;
  r.number = std::clamp(value, 1, maximum), r.unlimited = unlimited;
  return r;
}

Row Row::NamedNumber_(std::string label, std::string named, bool isNamed, int value, int minimum, int maximum, int step,
                      std::string unit)
{
  Row r;
  r.kind = RowKind::NamedNumber, r.label = std::move(label), r.named = std::move(named), r.isNamed = isNamed;
  r.minimum = minimum, r.maximum = maximum, r.step = step, r.unit = std::move(unit);
  r.number = std::clamp(value, minimum, maximum);
  return r;
}

Row Row::Range_(std::string label, int low, int high, int minimum, int maximum)
{
  Row r;
  r.kind = RowKind::Range, r.label = std::move(label), r.minimum = minimum, r.maximum = maximum;
  r.low = std::clamp(std::min(low, high), minimum, maximum);
  r.high = std::clamp(std::max(low, high), minimum, maximum);
  return r;
}

Row Row::Course_(std::string label, int selected, int course, const std::optional<std::vector<std::int32_t>>& only)
{
  Row r;
  r.kind = RowKind::Course, r.label = std::move(label), r.options = {"Vote", "Random", "Fixed"};
  r.selected = std::clamp(selected, 0, 2);
  // CoursePickerModel(PickMode.One, [course], only): the cards the mode offers (none the game knows: every course),
  // the one picked the course when it is offered, else the first card
  for (const auto& c : CourseCups())
    if (!only || std::find(only->begin(), only->end(), c.course) != only->end())
      r.offered.push_back(c.course);
  if (r.offered.empty())
    for (const auto& c : CourseCups())
      r.offered.push_back(c.course);
  r.course = std::find(r.offered.begin(), r.offered.end(), course) != r.offered.end() ? course : r.offered[0];
  r.picking = false;   // (a lobby that has its course already opens on the rules)
  return r;
}

void Row::SetSelected(int v)
{
  const int n = static_cast<int>(options.size());
  switch (kind)
  {
  case RowKind::Segmented: selected = v; break;   // (SegmentedRule keeps what it is given)
  case RowKind::Pack: selected = n > 0 ? std::clamp(v, 0, n - 1) : v; break;
  case RowKind::Course:
    if (v == selected)
      break;
    selected = std::clamp(v, 0, n - 1);
    picking = selected == kFixed;   // choosing Fixed opens the picker
    break;
  default: selected = std::clamp(v, 0, std::max(0, n - 1)); break;
  }
}

void Row::SetNumber(int v)
{
  int kept = std::clamp(v, minimum, maximum);
  switch (kind)
  {
  case RowKind::Stepper:
    if (step > 1)
    {
      const int steps = static_cast<int>(std::nearbyint((kept - static_cast<double>(minimum)) / step));   // (Math.Round: to even)
      kept = minimum + std::min(steps, (maximum - minimum) / step) * step;
    }
    break;
  case RowKind::NamedNumber:
    if (step > 1)
      kept = std::min(minimum + static_cast<int>(std::nearbyint((kept - static_cast<double>(minimum)) / step)) * step, maximum);
    break;
  default: break;
  }
  number = kept;
}

void Row::SetLow(int v)
{
  const int kept = std::clamp(v, minimum, maximum);
  low = kept;
  if (high < kept)
    high = kept;
}

void Row::SetHigh(int v)
{
  const int kept = std::clamp(v, minimum, maximum);
  high = kept;
  if (low > kept)
    low = kept;
}

void Row::PickCourse(int c)
{
  if (std::find(offered.begin(), offered.end(), c) == offered.end())
    return;
  course = c;
  picking = false;
}

std::string Row::Shown() const
{
  auto unitOf = [&](int v) { return N(v) + (unit.empty() ? "" : " " + unit); };
  switch (kind)
  {
  case RowKind::Value: return value;
  case RowKind::Text:
  {
    if (!secret)
      return text;
    std::string dots;
    for (std::size_t i = 0; i < Utf16Units(text); ++i)
      dots += "\xE2\x80\xA2";   // TextRule.Mask: a dot a character
    return dots;
  }
  case RowKind::Switch: return on ? "On" : "Off";
  case RowKind::Choice:
  case RowKind::Segmented:
  case RowKind::Mode:
  case RowKind::Pack: return selected >= 0 && selected < static_cast<int>(options.size()) ? options[selected] : "";
  case RowKind::Stepper: return unitOf(number);
  case RowKind::Laps: return unlimited ? "Unlimited" : N(number);
  case RowKind::NamedNumber: return isNamed ? named : unitOf(number);
  case RowKind::Slider: return N(number);
  case RowKind::Range: return low == high ? N(low) : N(low) + " - " + N(high);
  case RowKind::Course: return selected == kFixed ? CourseName(course) : options[selected];
  }
  return "";
}

// ------------------------------------------------------------------ ModeParamRow

bool StatesNothing(const ModeParam& p, int value) { return p.or_ && value == p.most; }

int Top(const ModeParam& p)
{
  return !p.or_ ? p.most : p.kind == ModeParamKind::Choice ? p.most - 1 : p.most - std::max(p.step, 1);
}

bool UnlimitedLaps(const ModeParam& p)
{
  return p.kind == ModeParamKind::Number && p.type == ModeType::Int && p.least == 0 && !p.or_ && p.rule == "laps";
}

namespace
{
std::string SaidChoice(const std::string& choice, bool stats)
{
  return !stats ? choice : choice == "stock" ? "Stock" : choice == "file" ? "Your own file" : choice;
}

std::vector<std::string> Choices(const ModeParam& p, bool stats)
{
  std::vector<std::string> out;
  for (const auto& c : p.choices)
    out.push_back(SaidChoice(c, stats));
  if (p.or_)
    out.push_back(*p.or_);
  return out;
}

double Sorted(const ModeParam& p, int cell) { return p.type == ModeType::Real ? static_cast<double>(F(cell)) : cell; }

// ModeParamRow.Cells: the range's values along its steps, thinned out to 61
std::vector<int> Cells(const ModeParam& p, int most)
{
  constexpr int kMostOffered = 61, kRealSteps = 20;
  std::vector<int> out;
  if (p.type == ModeType::Real)
  {
    const float least = F(p.least), top = F(most);
    const float step = p.step == 0 ? (top - least) / kRealSteps : F(p.step);
    const int count = step > 0 ? std::min(kMostOffered - 1, static_cast<int>(std::floor(static_cast<double>((top - least) / step)))) : 0;
    const float stride = step > 0 ? std::max(step, (top - least) / (kMostOffered - 1)) : 0.0f;
    for (int i = 0; i <= count; ++i)
      out.push_back(Bits(std::min(top, least + static_cast<float>(i) * stride)));
    return out;
  }
  const long long size = std::max(1, p.step);
  const long long steps = (most - static_cast<long long>(p.least)) / size;
  const long long every = std::max(1LL, (steps + kMostOffered - 2) / (kMostOffered - 1));
  for (long long i = 0; i <= steps / every; ++i)
    out.push_back(static_cast<int>(p.least + i * every * size));
  return out;
}
}  // namespace

std::string ParamText(const ModeParam& p, int value, bool stats)
{
  if (StatesNothing(p, value))
    return *p.or_;
  if (value == 0 && UnlimitedLaps(p))
    return "Unlimited";
  switch (p.kind)
  {
  case ModeParamKind::Switch: return value != 0 ? "On" : "Off";
  case ModeParamKind::Choice:
    return value >= 0 && value < static_cast<int>(p.choices.size()) ? SaidChoice(p.choices[value], stats) : "";
  case ModeParamKind::Delay: return Custom(value / 60.0, 15, 2) + " s";
  default: break;
  }
  if (p.type == ModeType::Real)
    return Custom(F(value), 7, 3);
  return p.unit.empty() ? N(value) : N(value) + " " + p.unit;
}

ParamRow::ParamRow(const ModeParam& p, int value, bool isStats) : param(p), stats(isStats)
{
  if (p.or_ && p.kind == ModeParamKind::Switch)
    row = Row::Choice_(p.label, {"Off", "On", *p.or_}, value);
  else if (p.kind == ModeParamKind::Switch)
    row = Row::Switch_(p.label, value != 0);
  else if (p.kind == ModeParamKind::Choice)
    row = Row::Choice_(p.label, Choices(p, stats), value);
  else if (p.or_ && p.kind == ModeParamKind::Number)
    row = Row::NamedNumber_(p.label, *p.or_, StatesNothing(p, value),
                            StatesNothing(p, value) ? (p.default_ == p.most ? p.least : p.default_) : value, p.least, Top(p),
                            std::max(1, p.step), p.unit);
  else if (p.kind == ModeParamKind::Number && p.type == ModeType::Int && p.least == 0 && UnlimitedLaps(p))
    row = Row::Laps_(p.label, value, p.most, value == 0);
  else if (p.kind == ModeParamKind::Number && p.type == ModeType::Int)
    row = Row::Stepper_(p.label, value, p.least, p.most, std::max(1, p.step), p.unit);
  else
  {
    // ModeParamRow.Offered: a time or a real number, its values dropped down
    std::vector<int> all = Cells(p, Top(p));
    all.push_back(p.default_);
    all.push_back(value);
    std::vector<int> c;
    for (int x : all)
      if (!StatesNothing(p, x) && std::find(c.begin(), c.end(), x) == c.end())
        c.push_back(x);
    // (OrderBy's double comparer: NaN before every number)
    std::stable_sort(c.begin(), c.end(), [&](int a, int b) {
      const double x = Sorted(p, a), y = Sorted(p, b);
      return std::isnan(x) ? !std::isnan(y) : !std::isnan(y) && x < y;
    });
    if (p.or_)
      c.push_back(p.most);   // (the named value last)
    std::vector<std::string> words;
    for (int x : c)
      words.push_back(ParamText(p, x));
    const auto at = std::find(c.begin(), c.end(), value);
    row = Row::Choice_(p.label, std::move(words), at == c.end() ? -1 : static_cast<int>(at - c.begin()));
    cells = std::move(c);
  }
}

int ParamRow::Value() const
{
  switch (row.kind)
  {
  case RowKind::Switch: return row.on ? 1 : 0;
  case RowKind::Laps: return row.Laps();
  case RowKind::Stepper: return row.number;
  case RowKind::NamedNumber: return row.isNamed ? param.most : row.number;
  case RowKind::Choice: return cells ? (*cells)[row.selected] : row.selected;
  default: return param.default_;
  }
}

bool ParamRow::FileChosen() const
{
  return stats && row.kind == RowKind::Choice && row.selected < static_cast<int>(param.choices.size()) &&
         param.choices[row.selected] == "file";
}

// ------------------------------------------------------------------ HostRuleRows

Row ForLobby(const HostRule& rule, const LobbyRules* rules, const LobbyRules* quickPlay,
             const std::optional<std::vector<std::int32_t>>& courses)
{
  const std::string name(rule.name);
  const int value = RuleValue(rules, name, quickPlay);
  switch (rule.kind)
  {
  case hr::Kind::Range:
    return Row::Range_(std::string(rule.label), value, RuleValue(rules, kSettingHighKey, quickPlay), rule.least, rule.most);
  case hr::Kind::Choice:
    if (name == "cpu-fill")
      return Row::Segmented_(std::string(rule.label), {kCpuFillChoices[0], kCpuFillChoices[1], kCpuFillChoices[2]}, value);
    break;
  case hr::Kind::Course: return Row::Course_(std::string(rule.label), value, RuleValue(rules, kFixedCourseKey, quickPlay), courses);
  case hr::Kind::Text:
  case hr::Kind::Number:
    if (name == "laps")
      return Row::Laps_(std::string(rule.label), value, rule.most, value == 0);
    return Row::Stepper_(std::string(rule.label), value, rule.least, rule.most, 1, std::string(rule.unit));
  case hr::Kind::Switch: return Row::Switch_(std::string(rule.label), value != 0);
  case hr::Kind::Delay:
  {
    Row r = Row::NamedNumber_(std::string(rule.label), "Off", value == 0, value == 0 ? rule.default_ : rule.Kept(value), rule.least,
                              rule.most, rule.step, std::string(rule.unit));
    return r;
  }
  case hr::Kind::Pack:
  {
    Row r;
    r.kind = RowKind::Pack, r.label = std::string(rule.label), r.options = {kStock};
    r.selected = 0;
    return r;
  }
  default: break;
  }
  return Row::Value_(std::string(rule.label), "");   // (no row for it: the C# throws; no lobby rule comes here)
}

void Write(const HostRule& rule, const Row& row, Map& values)
{
  const std::string name(rule.name);
  switch (row.kind)
  {
  case RowKind::Range:
    Put(values, name, row.low);
    Put(values, kSettingHighKey, row.high);
    break;
  case RowKind::Course:
    Put(values, name, row.selected);
    if (row.IsFixed())
      Put(values, kFixedCourseKey, row.course);
    break;
  case RowKind::Segmented: Put(values, name, row.selected); break;
  case RowKind::Choice:
  case RowKind::Pack: break;   // (the stat pack)
  case RowKind::Laps: Put(values, name, row.Laps()); break;
  case RowKind::Slider:
  case RowKind::Stepper: Put(values, name, row.number); break;
  case RowKind::Switch: Put(values, name, row.on ? 1 : 0); break;
  case RowKind::NamedNumber:
    if (row.IsOff())
      Put(values, name, row.Counted() ? row.number : 0);
    break;
  default: break;
  }
}

const std::vector<HostGroup>& HostGroups()
{
  static const std::vector<HostGroup> g = {
      {"Lobby", {hr::Named("racers"), hr::Named("vote-seconds"), hr::Named("choose-seconds"), hr::Named("voting-minimum")}},
      {"Connection", {hr::Named("latency-limit")}},
      {"Course", {hr::Named("course-select")}},
  };
  return g;
}

// ------------------------------------------------------------------ LobbyRulesEditor

Editor::Editor(const LobbyRules* start, const LobbyRules* quickPlay, std::vector<LobbyMode> modes, std::string name, bool locked,
               bool editing)
    : editing_(editing), official_(std::move(modes))
{
  if (quickPlay)
    quickPlay_ = *quickPlay;
  if (start)
    start_ = *start;
  name_ = Row::Text_("Name", "Lobby name", kMaxName, false, std::move(name));
  password_ = editing ? Row::Text_("New password", locked ? "Unchanged" : "None", kMaxPassword, true)
                      : Row::Text_("Password", "None", kMaxPassword, true);
  locked_ = Row::Switch_("Password", locked);
  // GameModeRule("Mode", official, start's mode): the official modes, the lobby's own when it is none of them
  current_ = start_.mode;
  const bool inOfficial = current_ && std::any_of(official_.begin(), official_.end(), [&](const LobbyMode& m) { return m.hash == current_->hash; });
  if (current_ && !inOfficial)
    served_ = current_;
  mode_.kind = RowKind::Mode, mode_.label = "Mode";
  Offered();
  int at = -1;
  for (std::size_t i = 0; current_ && i < official_.size() && at < 0; ++i)
    if (official_[i].hash == current_->hash)
      at = static_cast<int>(i);
  mode_.selected = at >= 0 ? at : served_ ? static_cast<int>(official_.size()) : 0;
  NewParamRows();
  packFile_.kind = RowKind::Pack, packFile_.label = "Stats file", packFile_.selected = -1;   // (no file: nothing to choose)
  const auto courses = ModeCourses();
  for (const auto& g : HostGroups())
    for (const HostRule* r : g.rules)
      rows_.emplace_back(std::string(r->name), ForLobby(*r, &start_, quickPlay_ ? &*quickPlay_ : nullptr, courses));
  NewRacersRow();
}

const LobbyMode* Editor::OfficialChosen() const
{
  if (mode_.selected < 0 || mode_.selected >= static_cast<int>(official_.size()))
    return nullptr;
  const LobbyMode& m = official_[mode_.selected];
  return current_ && m.hash == current_->hash ? &*current_ : &m;
}

void Editor::Offered()
{
  mode_.options.clear(), mode_.abouts.clear();
  if (official_.empty() && !served_)
    mode_.options.push_back("Quick Play rules"), mode_.abouts.push_back("");   // GameModeRule.NoMode
  for (const auto& m : official_)
    mode_.options.push_back(m.name), mode_.abouts.push_back(m.about);
  if (served_)
    mode_.options.push_back(served_->name), mode_.abouts.push_back(served_->about);
  if (file_)
    mode_.options.push_back(file_->name), mode_.abouts.push_back(file_->about);
}

bool Editor::FileChosen() const { return file_ && mode_.selected == static_cast<int>(mode_.options.size()) - 1; }

bool Editor::ServedChosen() const { return served_ && mode_.selected == static_cast<int>(official_.size()) && !FileChosen(); }

void Editor::Take(const std::optional<HostModeFile>& file, const std::string& problem)
{
  if (!file)
  {
    mode_.note = problem;
    return;
  }
  mode_.note.clear();
  file_ = file;
  Offered();
  mode_.selected = static_cast<int>(mode_.options.size()) - 1;
  Changed({RowId::ModeRow});   // (the same place, another file: the rows follow it)
}

void Editor::SetParamValue(int i, int value)
{
  if (i < 0 || i >= static_cast<int>(params_.size()))
    return;
  const ModeParam p = params_[i].param;
  const bool stats = params_[i].stats;
  if (p.type == lobby::ModeType::Real)
  {
    float v, lo, hi;
    std::memcpy(&v, &value, 4), std::memcpy(&lo, &p.least, 4), std::memcpy(&hi, &p.most, 4);
    if (!(v >= lo))   // (NaN too)
      value = p.least;
    else if (v > hi)
      value = p.most;
  }
  else
    value = std::clamp(value, std::min(p.least, p.most), std::max(p.least, p.most));
  params_[i] = ParamRow(p, value, stats);
  Row& r = params_[i].row;
  if (r.kind == RowKind::Stepper || (r.kind == RowKind::NamedNumber && !r.isNamed))
    r.SetNumber(r.number);   // (on its steps, as a row stepped there)
}

void Editor::SetRules(const lobby::Map& values)
{
  LobbyRules from;
  from.values = values;
  const auto courses = ModeCourses();
  for (const auto& g : HostGroups())
    for (const HostRule* rule : g.rules)
      for (auto& [name, row] : rows_)
        if (name == rule->name)
          row = ForLobby(*rule, &from, quickPlay_ ? &*quickPlay_ : nullptr, courses);
  NewRacersRow();
}

const LobbyMode* Editor::Named() const
{
  if (const LobbyMode* m = OfficialChosen())
    return m;
  return ServedChosen() ? &*served_ : nullptr;
}

std::string Editor::ModeName() const
{
  return mode_.selected >= 0 && mode_.selected < static_cast<int>(mode_.options.size()) ? mode_.options[mode_.selected] : "";
}

std::string Editor::ModeAbout() const
{
  return mode_.selected >= 0 && mode_.selected < static_cast<int>(mode_.abouts.size()) ? mode_.abouts[mode_.selected] : "";
}

void Editor::NewParamRows()
{
  params_.clear();
  if (FileChosen())
  {
    // a file's on their defaults
    for (std::size_t i = 0; i < file_->params.size(); ++i)
      params_.emplace_back(file_->params[i], file_->params[i].default_, file_->terms.packParam && static_cast<int>(i) == *file_->terms.packParam);
    return;
  }
  const LobbyMode* named = Named();
  if (!named || !named->params)
    return;
  const auto& declared = *named->params;
  const auto& values = named->values;
  for (std::size_t i = 0; i < declared.size(); ++i)
    params_.emplace_back(declared[i], values && values->size() == declared.size() ? (*values)[i] : declared[i].default_,
                         named->packParam && static_cast<int>(i) == *named->packParam);
}

std::vector<std::string> Editor::Owned() const
{
  std::vector<std::string> out;
  if (FileChosen())
  {
    for (const auto& [k, v] : file_->terms.rules)
      if (k != "racers" && !Has(out, k))
        out.push_back(k);
    return out;
  }
  if (const LobbyMode* named = Named(); named && named->terms)
    for (const auto& [k, v] : *named->terms)
      if (k != "racers" && !Has(out, k))
        out.push_back(k);
  return out;
}

std::optional<std::vector<std::int32_t>> Editor::ModeCourses() const
{
  if (FileChosen())
    return file_->terms.courses && !file_->terms.courses->empty() ? file_->terms.courses : std::nullopt;
  const LobbyMode* named = Named();
  return named && named->courses && !named->courses->empty() ? named->courses : std::nullopt;
}

void Editor::NewRacersRow()
{
  const HostRule& racers = *hr::Named("racers");
  for (auto& [name, row] : rows_)
    if (name == "racers")
    {
      int least = racers.least, most = racers.most;
      if (FileChosen())
      {
        if (const auto& r = file_->terms.racers)
          least = std::max(racers.least, r->first), most = std::min(racers.most, r->second);
      }
      else if (const LobbyMode* named = Named(); named && named->terms)
        if (auto m = TermOf(*named->terms, "racers"))
          most = std::min(racers.most, *m);   // (ModeRacers: the rule's least, the mode's most)
      if (row.minimum == least && row.maximum == most)
        return;
      row = Row::Stepper_(row.label, row.number, least, most, row.step, row.unit);
      return;
    }
}

void Editor::NewCourseRow()
{
  for (auto& [name, row] : rows_)
    if (name == "course-select")
      row = Row::Course_(row.label, row.selected, row.course, ModeCourses());
}

const Row& Editor::CourseRow() const
{
  for (const auto& [name, row] : rows_)
    if (name == "course-select")
      return row;
  return rows_.front().second;
}

bool Editor::PackFileShown() const
{
  return std::any_of(params_.begin(), params_.end(), [](const ParamRow& p) { return p.FileChosen(); });
}

std::vector<RowGroup> Editor::First() const
{
  RowGroup g;
  g.rows.push_back({RowId::Name});
  if (editing_)
    g.rows.push_back({RowId::Locked});
  g.rows.push_back({RowId::Password});
  return {g};
}

std::vector<RowId> Editor::Settings() const
{
  std::vector<RowId> out;
  for (std::size_t i = 0; i < params_.size(); ++i)
    out.push_back({RowId::Param, static_cast<int>(i)});
  if (PackFileShown())
    out.push_back({RowId::PackFile});
  return out;
}

std::vector<RowGroup> Editor::CreateGroups() const
{
  auto out = First();
  RowGroup s;
  s.rows = Settings();
  if (s.rows.empty())
    s.rows.push_back({RowId::NoSettings});
  s.later = true;
  s.heading = ModeName().empty() ? mode_.label : ModeName();
  out.push_back(std::move(s));
  return out;
}

std::vector<RowGroup> Editor::LobbyGroups() const
{
  auto out = First();
  RowGroup s;
  s.rows.push_back({RowId::ModeRow});
  for (const auto& id : Settings())
    s.rows.push_back(id);
  s.later = true;
  out.push_back(std::move(s));
  return out;
}

std::vector<RowGroup> Editor::RuleGroups() const
{
  const auto owned = Owned();
  std::vector<RowGroup> out;
  for (const auto& g : HostGroups())
  {
    RowGroup r;
    for (const HostRule* rule : g.rules)
      if (!Has(owned, std::string(rule->name)))
        r.rows.push_back({RowId::Rule, 0, std::string(rule->name)});
    if (r.rows.empty())
      continue;
    r.later = !out.empty();
    r.heading = g.heading;
    out.push_back(std::move(r));
  }
  return out;
}

const Row* Editor::Find(const RowId& id) const { return const_cast<Editor*>(this)->Find(id); }

Row* Editor::Find(const RowId& id)
{
  static Row none = Row::Value_("Settings", "None");
  switch (id.where)
  {
  case RowId::Name: return &name_;
  case RowId::Password: return &password_;
  case RowId::Locked: return &locked_;
  case RowId::ModeRow: return &mode_;
  case RowId::Param: return id.index >= 0 && id.index < static_cast<int>(params_.size()) ? &params_[id.index].row : nullptr;
  case RowId::PackFile: return &packFile_;
  case RowId::Rule:
    for (auto& [name, row] : rows_)
      if (name == id.rule)
        return &row;
    return nullptr;
  case RowId::NoSettings: none = Row::Value_("Settings", "None"); return &none;
  }
  return nullptr;
}

void Editor::Changed(const RowId& id)
{
  if (id.where == RowId::ModeRow)
  {
    // the mode's settings come, its courses; the rows it owns go
    NewParamRows();
    NewCourseRow();
    NewRacersRow();
  }
}

void Editor::SetMode(int selected)
{
  const int before = mode_.selected;
  mode_.SetSelected(selected);
  if (mode_.selected != before)
    Changed({RowId::ModeRow});
}

std::vector<std::int32_t> Editor::ModeValues() const
{
  std::vector<std::int32_t> out;
  for (const auto& p : params_)
    out.push_back(p.Value());
  return out;
}

LobbyRules Editor::Rules() const
{
  Map values;
  const auto owned = Owned();
  for (const auto& g : HostGroups())
    for (const HostRule* rule : g.rules)
      if (!Has(owned, std::string(rule->name)))
        for (const auto& [name, row] : rows_)
          if (name == rule->name)
            Write(*rule, row, values);
  const LobbyRules& against = quickPlay_ ? *quickPlay_ : Defaults();
  Map differing;
  for (const auto& [k, v] : values)
    if (Value(against, k) != v)
      differing.emplace_back(k, v);
  if (const auto course = TermOf(values, kFixedCourseKey))
  {
    Put(differing, "course-select", kFixed);
    Put(differing, kFixedCourseKey, *course);
  }
  LobbyRules r;
  r.values = std::move(differing);
  if (const LobbyMode* named = Named())
  {
    r.mode = *named;
    if (params_.empty())
      r.mode->values.reset();
    else
      r.mode->values = ModeValues();
  }
  if (FileChosen())
    r.modeFile = file_->text;
  if (!params_.empty())
    r.modeValues = ModeValues();
  return r;
}

std::string Editor::Summary() const
{
  LobbyRules r = Rules();
  if (FileChosen())
  {
    // the file's name, its settings moved from their defaults, its courses, machines and customs, then the lobby's
    const ModeFileTerms& t = file_->terms;
    std::optional<std::vector<std::int32_t>> values;
    if (!params_.empty())
      values = ModeValues();
    r.mode.reset(), r.modeValues.reset(), r.statPack.reset();
    std::string out;
    for (const std::string& part : {file_->name, ParamsLine(file_->params, values, t.packParam), CoursesLine(t.courses),
                                    MachinesLine(t.machines), CustomsLine(t.customsOff),
                                    rules::Summary(&r, quickPlay_ ? &*quickPlay_ : nullptr)})
      if (!part.empty())
        out += (out.empty() ? "" : kDot) + part;
    return out;
  }
  if (r.mode)
    r.mode->terms.reset();   // (the named mode's terms are on the values it came with: its settings by their labels)
  return rules::Summary(&r, quickPlay_ ? &*quickPlay_ : nullptr);
}

std::string Editor::Name() const { return Trimmed(name_.text); }

bool Editor::NameValid() const
{
  const std::size_t n = Utf16Units(Name());
  return n > 0 && n <= static_cast<std::size_t>(kMaxName);
}

// ------------------------------------------------------------------ CustomLobbiesViewModel

BrowserRow RowOf(const LobbySummary& lobby, const LobbyRules* quickPlay)
{
  BrowserRow r;
  r.id = lobby.id, r.name = lobby.name, r.host = lobby.hostName;
  r.count = N(lobby.players) + "/" + N(lobby.capacity);
  r.locked = lobby.locked;
  r.stage = StageText(lobby.stage);
  r.racing = lobby.stage == "racing";
  r.rules = Summary(&lobby.rules, quickPlay);
  return r;
}

std::string StageText(const std::string& stage)
{
  return stage == "racing" ? "Racing" : stage == "starting" || stage == "choosing" ? "Starting" : "Waiting";
}

std::string RefusalText(const std::string& code)
{
  if (code == "bad_lobby_password") return "Wrong password";
  if (code == "lobby_full") return "Lobby full";
  if (code == "lobby_closed") return "Lobby closed to new players";
  if (code == "no_such_lobby") return "Lobby gone";
  if (code == "not_host") return "Only the host can do that";
  if (code == "bad_rules") return "Rules not taken";
  if (code == "bad_mode") return "Mode not taken";
  if (code == "mode_refuses") return "Can't race this mode yet";
  if (code == "rules_locked") return "Rules change only while the lobby waits";
  if (code == "bad_lobby_name") return "Lobby name not taken";
  return "Refused";
}

std::string LeftText(const std::string& reason)
{
  return reason == "kicked" ? "Removed from the lobby by the host" : reason == "closed" ? "Lobby closed" : "Left the lobby";
}

std::string Trimmed(const std::string& s)
{
  std::size_t a = 0, n = 0;
  while (a < s.size() && White(CodePoint(s, a, n)))
    a += n;
  std::size_t b = s.size();
  while (b > a)
  {
    std::size_t at = b - 1;
    while (at > a && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80)
      --at;
    if (!White(CodePoint(s, at, n)))
      break;
    b = at;
  }
  return s.substr(a, b - a);
}

std::string DefaultName(const std::string& player)
{
  const std::string name = Trimmed(player);
  if (name.empty())
    return "My lobby";
  return Utf16Head(name, kMaxName - 8 /* "'s lobby" */) + "'s lobby";
}

std::string TeamWord(int team) { return "Team " + N(team + 1); }

// ------------------------------------------------------------------ a race's rules as lines (RuleSet)

std::vector<RuleLine> Lines(const RuleSet& set)
{
  std::vector<RuleLine> out;
  LobbyRules as;   // (the set's terms as a lobby's values, for ValueText's words)
  as.values = set.terms;
  if (set.pack && !set.pack->empty())
    as.statPack = set.pack;
  auto moved = [&](const std::string& key) { return set.moved && Has(*set.moved, key); };
  if (set.pack)
    out.push_back({std::string(Rule("stat-pack").label), set.pack->empty() ? std::string(kStock) : *set.pack, moved("stat-pack")});
  if (!set.mode.empty())
    out.push_back({"Mode", set.mode, false});
  static const char* const kEssentials[] = {"laps", "racers", "cpu-fill"};
  for (const char* key : kEssentials)
    if (TermOf(set.terms, key))
      out.push_back({std::string(Rule(key).label), ValueText(Rule(key), &as, nullptr), moved(key)});
  if (!set.moved)
    return out;
  // the others, in All rules' order (CustomRules.Grouped), each only when moved and said
  for (const auto& g : Grouped())
    for (const char* key : g.names)
    {
      const std::string k(key);
      if (k == "laps" || k == "racers" || k == "cpu-fill" || k == "stat-pack" || !TermOf(set.terms, k))
        continue;
      const bool m = moved(k) || (k == "machine-setting" && moved(kSettingHighKey)) ||
                     (k == "course-select" && moved(kFixedCourseKey));
      if (m)
        out.push_back({std::string(Rule(key).label), ValueText(Rule(key), &as, nullptr), true});
    }
  return out;
}

RuleSet SetOf(const lobby::VoteCard& card)
{
  RuleSet r;
  r.mode = card.mode;
  r.pack = card.pack;
  if (card.terms)
    r.terms = *card.terms;
  if (!TermOf(r.terms, "laps") && card.laps && !card.terms)
    Put(r.terms, "laps", *card.laps);   // (a server from before: the card's laps alone)
  r.moved = card.moved;
  return r;
}

RuleSet SetOf(const LobbyRules& quickPlay)
{
  RuleSet r;
  r.mode = quickPlay.mode ? quickPlay.mode->name : "";
  r.pack = Pack(&quickPlay).value_or("");
  for (const auto& key : Keys())
  {
    std::optional<int> v;
    if (quickPlay.mode && quickPlay.mode->terms)
      v = TermOf(*quickPlay.mode->terms, key);   // (the mode's own term first, as Raced reads it)
    if (!v)
      v = Value(quickPlay, key);
    if (v)
      Put(r.terms, key, *v);
  }
  r.moved = std::vector<std::string>{};   // (Quick Play's own rules: nothing moved)
  return r;
}
}  // namespace fzgx::net::rules
