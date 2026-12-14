// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The C++ custom lobbies' rules (custom_rules.cpp) held to what the launcher's C# answered over the same cases
// (vectors/rules.tsv, written by record/: Record rules from rules.cases, make_rules.py): each case's '>' lines must be
// the C#'s, line for line. A row is written as record/Rules.cs Describe writes it.
//   test_rules TRANSCRIPT
// The recorded C# is the 0.6.5 launcher's (record/Record.csproj: release-065's Launcher.App and Online.Protocol), so a
// refusal that names the newest game version a build knows ("api 0.6.5;", "past api 0.6.5's 65536") names 0.6.5 there
// and this build's newest here: the protocol's mode_words.g.h API_VERSION, as the mode compiler's ModeWords::ApiVersion
// (rule set 3, api 0.7.60 since modeprop-1 e76ebb6f; the protocol's own C#, Online.Protocol ModeLevels, says the same as
// this build). Only that word is read as the recording's: every such line is counted and said, and any other difference
// still fails.
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "custom_rules.h"
#include "host_mode_file.h"
#include "mode_words.g.h"

// the newest game version the recording's C# knew (the 0.6.5 launcher: rule set 2) and this build's (the protocol's table,
// as the mode compiler's ModeWords::ApiVersion)
const std::string kRecordedNewest = fzgx::modes::RULE_SET_2_VERSION, kNewest = fzgx::modes::API_VERSION;

namespace lobby = fzgx::net::lobby;
namespace cr = fzgx::net::rules;
using cr::Row;
using cr::RowKind;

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

std::string E(const std::string& s)
{
  std::string out;
  for (char c : s)
    out += c == '\\' ? "\\\\" : c == '\t' ? "\\t" : c == '\n' ? "\\n" : c == '\r' ? "\\r" : std::string(1, c);
  return out;
}

std::string B(bool b) { return b ? "1" : "0"; }
std::string N(int v) { return std::to_string(v); }

std::string Join(const std::vector<std::string>& v, const char* by)
{
  std::string out;
  for (std::size_t i = 0; i < v.size(); ++i)
    out += (i ? by : "") + v[i];
  return out;
}

std::optional<lobby::LobbyRules> Rules(const std::string& json)
{
  if (json == "-")
    return std::nullopt;
  auto m = lobby::DecodeClient("{\"type\":\"setLobbyRules\",\"rules\":" + json + "}");
  if (!m || !std::holds_alternative<lobby::SetLobbyRules>(*m))
    throw std::runtime_error("no rules: " + json.substr(0, 80));
  return std::get<lobby::SetLobbyRules>(*m).rules;
}

const lobby::LobbyRules* P(const std::optional<lobby::LobbyRules>& r) { return r ? &*r : nullptr; }

// a TEXT field back (make_rules.py X: \\ \t \n \r)
std::string U(const std::string& s)
{
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i)
    if (s[i] == '\\' && i + 1 < s.size())
    {
      const char c = s[++i];
      out += c == 't' ? '\t' : c == 'n' ? '\n' : c == 'r' ? '\r' : c;
    }
    else
      out += s[i];
  return out;
}

// UTF-8 <-> UTF-16 units, to cut a text as C#'s s[..200] does (the texts here are valid UTF-8)
std::u16string To16(const std::string& s)
{
  std::u16string out;
  for (std::size_t i = 0; i < s.size();)
  {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    std::uint32_t cp = n == 1 ? c : c & (0x3F >> (n - 1));
    for (int k = 1; k < n && i + k < s.size(); ++k)
      cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
    i += n;
    if (cp >= 0x10000)
      out += static_cast<char16_t>(0xD800 + ((cp - 0x10000) >> 10)), out += static_cast<char16_t>(0xDC00 + ((cp - 0x10000) & 0x3FF));
    else
      out += static_cast<char16_t>(cp);
  }
  return out;
}
std::string To8(const std::u16string& s)
{
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i)
  {
    std::uint32_t cp = s[i];
    if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < s.size())
      cp = 0x10000 + ((cp - 0xD800) << 10) + (s[++i] - 0xDC00);
    if (cp < 0x80)
      out += static_cast<char>(cp);
    else if (cp < 0x800)
      out += static_cast<char>(0xC0 | (cp >> 6)), out += static_cast<char>(0x80 | (cp & 0x3F));
    else if (cp < 0x10000)
      out += static_cast<char>(0xE0 | (cp >> 12)), out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)), out += static_cast<char>(0x80 | (cp & 0x3F));
    else
      out += static_cast<char>(0xF0 | (cp >> 18)), out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)),
          out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)), out += static_cast<char>(0x80 | (cp & 0x3F));
  }
  return out;
}

std::string L(const std::optional<std::vector<std::int32_t>>& list)
{
  if (!list)
    return "-";
  std::vector<std::string> v;
  for (int x : *list)
    v.push_back(std::to_string(x));
  return Join(v, ";");
}

// HostModeFile.Of's answer, as record/Rules.cs ModeFile writes it
std::vector<std::string> ModeFile(const cr::ModeFileRead& read)
{
  if (!read.file)
    return {"problem\t" + E(read.problem)};
  const cr::HostModeFile& f = *read.file;
  const auto& t = f.terms;
  const std::u16string w = To16(f.text);
  const std::string text = w.size() <= 400 ? f.text : To8(w.substr(0, 200)) + "..." + To8(w.substr(w.size() - 200));
  std::vector<std::string> out = {"file\t" + E(f.name) + "|" + E(f.badge) + "|" + E(f.about),
                                  "text\t" + N(static_cast<int>(w.size())) + "\t" + E(text)};
  for (const auto& p : f.params)
    out.push_back("param\t" + p.name + "|" + p.label + "|" + N(static_cast<int>(p.kind)) + "|" + N(static_cast<int>(p.type)) + "|" +
                  N(p.least) + "|" + N(p.most) + "|" + N(p.step) + "|" + N(p.default_) + "|" + Join(p.choices, ";") + "|" +
                  (p.or_ ? *p.or_ : "-") + "|" + p.unit + "|" + p.rule);
  std::vector<std::string> rules;
  for (const auto& [k, v] : t.rules)
    rules.push_back(k + "=" + N(v));
  out.push_back("terms\t" + (t.packParam ? N(*t.packParam) : "-") + "|" + Join(rules, ";") + "|" +
                (t.racers ? N(t.racers->first) + "-" + N(t.racers->second) : "-") + "|" + L(t.courses) + "|" + L(t.machines) + "|" +
                B(t.customsOff));
  return out;
}

std::vector<lobby::LobbyMode> Modes(const std::string& json)
{
  auto m = lobby::DecodeServer("{\"type\":\"lobbyList\",\"lobbies\":[],\"modes\":" + json + "}");
  if (!m || !std::holds_alternative<lobby::LobbyList>(*m))
    throw std::runtime_error("no modes: " + json.substr(0, 80));
  return std::get<lobby::LobbyList>(*m).modes.value_or(std::vector<lobby::LobbyMode>{});
}

lobby::LobbyMode Mode(const std::string& json) { return Modes("[" + json + "]").at(0); }

std::optional<std::vector<std::int32_t>> Ints(const std::string& json)
{
  if (json == "-")
    return std::nullopt;
  std::vector<std::int32_t> out;
  const std::string inner = json.substr(1, json.size() - 2);
  if (!inner.empty())
    for (const auto& x : Split(inner, ','))
      out.push_back(std::stoi(x));
  return out;
}

std::string Describe(const Row& r)
{
  std::string d;
  switch (r.kind)
  {
  case RowKind::Value: d = "value|" + r.label + "|" + r.value + "|" + B(r.marked); break;
  case RowKind::Text: d = "text|" + r.label + "|" + r.hint + "|" + N(r.most) + "|" + B(r.secret) + "|" + r.text; break;
  case RowKind::Switch: d = "switch|" + r.label + "|" + B(r.on); break;
  case RowKind::Choice: d = "choice|" + r.label + "|" + Join(r.options, ";") + "|" + N(r.selected); break;
  case RowKind::Segmented: d = "segmented|" + r.label + "|" + Join(r.options, ";") + "|" + N(r.selected); break;
  case RowKind::Stepper:
    d = "stepper|" + r.label + "|" + N(r.minimum) + "|" + N(r.maximum) + "|" + N(r.step) + "|" + r.unit + "|" + N(r.number);
    break;
  case RowKind::Laps: d = "laps|" + r.label + "|" + N(r.maximum) + "|" + N(r.number) + "|" + B(r.unlimited); break;
  case RowKind::NamedNumber:
    d = "named|" + r.label + "|" + r.named + "|" + B(r.isNamed) + "|" + N(r.minimum) + "|" + N(r.maximum) + "|" + N(r.step) + "|" +
        r.unit + "|" + N(r.number);
    break;
  case RowKind::Range: d = "range|" + r.label + "|" + N(r.minimum) + "|" + N(r.maximum) + "|" + N(r.low) + "|" + N(r.high); break;
  case RowKind::Course:
    d = "course|" + r.label + "|" + N(r.selected) + "|" + N(r.course) + "|" + B(r.picking) + "|" + N(static_cast<int>(r.offered.size()));
    break;
  case RowKind::Mode: d = "mode|" + r.label + "|" + Join(r.options, ";") + "|" + N(r.selected) + "|" + Join(r.abouts, ";"); break;
  case RowKind::Pack: d = "pack|" + r.label + "|" + Join(r.options, ";") + "|" + N(r.selected); break;
  case RowKind::Slider: d = "?SliderRule"; break;
  }
  return d + (r.note.empty() ? "" : "|note=" + r.note);
}

std::string Groups(const std::vector<cr::Group>& groups)
{
  std::vector<std::string> parts;
  for (const auto& g : groups)
  {
    std::vector<std::string> rows;
    for (const auto& r : g.rows)
      rows.push_back(Describe(r));
    parts.push_back("[" + g.heading + "/" + B(g.later) + "]\t" + Join(rows, "\t"));
  }
  return Join(parts, "\t");
}

std::string Groups(const cr::Editor& e, const std::vector<cr::RowGroup>& groups)
{
  std::vector<cr::Group> out;
  for (const auto& g : groups)
  {
    cr::Group x;
    x.later = g.later, x.heading = g.heading;
    for (const auto& id : g.rows)
      x.rows.push_back(*e.Find(id));
    out.push_back(std::move(x));
  }
  return Groups(out);
}

void Set(Row& row, int v)
{
  switch (row.kind)
  {
  case RowKind::Switch: row.on = v != 0; break;
  case RowKind::Choice:
  case RowKind::Segmented:
  case RowKind::Course: row.SetSelected(v); break;
  case RowKind::Stepper: row.SetNumber(v); break;
  case RowKind::Laps:
    if (v == 0)
      row.SetUnlimited(true);
    else
      row.SetUnlimited(false), row.SetNumber(v);
    break;
  case RowKind::NamedNumber:
    if (v < 0)
      row.SetNamed(true);
    else
      row.SetNamed(false), row.SetNumber(v);
    break;
  default: break;
  }
}

std::vector<std::string> Editor(const std::vector<std::string>& f)
{
  const auto start = Rules(f[1]), qp = Rules(f[2]);
  cr::Editor editor(P(start), P(qp), Modes(f[3]), f[4], f[5] == "1", f[6] == "1");
  std::vector<std::string> said;
  auto state = [&](const std::string& step) {
    said.push_back("step\t" + E(step));
    said.push_back("create\t" + E(Groups(editor, editor.CreateGroups())));
    said.push_back("lobby\t" + E(Groups(editor, editor.LobbyGroups())));
    said.push_back("rules\t" + E(Groups(editor, editor.RuleGroups())));
    lobby::SetLobbyRules s;
    s.rules = editor.Rules();
    said.push_back("sent\t" + lobby::Encode(s));
    said.push_back("summary\t" + E(editor.Summary()));
    said.push_back("mode\t" + E(Describe(editor.Mode())) + "\t" + B(editor.FileChosen()) + "\t" + B(editor.ServedChosen()) + "\t" +
                   E(editor.ModeName()));
    said.push_back("name\t" + E(editor.Name()) + "\t" + B(editor.NameValid()) + "\t" + B(editor.Picking()) + "\t" +
                   B(editor.PackFileShown()));
  };
  state("");
  if (f.size() > 7 && !f[7].empty())
    for (const auto& step : Split(f[7], ';'))
    {
      const auto eq = step.find('=');
      const std::string what = step.substr(0, eq), value = step.substr(eq + 1);
      auto V = [&] { return std::stoi(value); };
      if (what == "mode")
        editor.SetMode(V());
      else if (what == "file")
      {
        const auto read = cr::ModeFileOf(U(f.at(8 + static_cast<std::size_t>(V()))));
        editor.Take(read.file, read.problem);
      }
      else if (what.rfind("param:", 0) == 0)
      {
        const int i = std::stoi(what.substr(6));
        if (Row* r = editor.Find({cr::RowId::Param, i}))
          Set(*r, V());
      }
      else if (what.rfind("rule:", 0) == 0)
      {
        if (Row* r = editor.Find({cr::RowId::Rule, 0, what.substr(5)}))
          Set(*r, V());
      }
      else if (what == "fixed")
        editor.Find({cr::RowId::Rule, 0, "course-select"})->PickCourse(V());
      else if (what == "name")
        editor.Find({cr::RowId::Name})->text = value;
      else if (what == "password")
        editor.Find({cr::RowId::Password})->text = value;
      else if (what == "locked")
        editor.Find({cr::RowId::Locked})->on = V() != 0;
      state(step);
    }
  return said;
}

std::vector<std::string> Case(const std::vector<std::string>& f)
{
  const std::string& k = f[0];
  auto arg = [&](std::size_t i) { return i < f.size() ? f[i] : std::string(); };
  if (k == "summary")
    return {E(cr::Summary(P(Rules(f[1])), P(Rules(f[2]))))};
  if (k == "all")
  {
    std::vector<std::string> out;
    const auto r = Rules(f[1]), q = Rules(f[2]);
    for (const auto& g : cr::AllRules(P(r), P(q)))
      out.push_back(E(Groups({g})));
    return out;
  }
  if (k == "said")
    return {E(cr::Said(f[1], *Rules(f[2]), P(Rules(f[3]))))};
  if (k == "value")
    return {E(cr::ValueText(*fzgx::host_rules::Named(f[1]), P(Rules(f[2])), P(Rules(f[3]))))};
  if (k == "modefile")
    return ModeFile(cr::ModeFileOf(U(f[1])));
  if (k == "params")
  {
    const auto m = Mode(f[1]);
    return {E(cr::ParamsLine(m.params, m.values, m.packParam))};
  }
  if (k == "courses")
    return {E(cr::CoursesLine(Ints(f[1])))};
  if (k == "machines")
    return {E(cr::MachinesLine(Ints(f[1])))};
  if (k == "row")
  {
    auto m = lobby::DecodeServer("{\"type\":\"lobbyList\",\"lobbies\":[" + f[1] + "]}");
    const auto& s = std::get<lobby::LobbyList>(*m).lobbies.at(0);
    const auto r = cr::RowOf(s, P(Rules(f[2])));
    return {E(r.id + "|" + r.name + "|" + r.host + "|" + r.count + "|" + B(r.locked) + "|" + r.stage + "|" + B(r.racing) + "|" + r.rules)};
  }
  if (k == "stage")
    return {cr::StageText(arg(1))};
  if (k == "refusal")
    return {cr::RefusalText(arg(1))};
  if (k == "left")
    return {cr::LeftText(arg(1))};
  if (k == "default")
    return {E(cr::DefaultName(arg(1)))};
  if (k == "paramtext" || k == "paramrow")
  {
    const auto m = Mode(f[1]);
    const int i = std::stoi(f[2]), v = std::stoi(f[3]);
    const bool stats = m.packParam && *m.packParam == i;
    if (k == "paramtext")
      return {E(cr::ParamText(m.params->at(i), v, stats))};
    const cr::ParamRow row(m.params->at(i), v, stats);
    return {E(Describe(row.row) + "\t" + N(row.Value()) + "\t" + B(row.FileChosen()))};
  }
  if (k == "editor")
    return Editor(f);
  throw std::runtime_error("not a case: " + k);
}
}  // namespace

int main(int argc, char** argv)
{
  if (argc != 2)
  {
    std::cerr << "usage: test_rules TRANSCRIPT\n";
    return 2;
  }
  std::ifstream in(argv[1], std::ios::binary);
  if (!in)
  {
    std::cerr << "rules: cannot read " << argv[1] << "\n";
    return 1;
  }
  std::vector<std::string> lines;
  for (std::string line; std::getline(in, line);)
    if (!line.empty() && line[0] != '#')
      lines.push_back(line);
  int cases = 0, failures = 0, compared = 0, newestNamed = 0;
  for (std::size_t i = 0; i < lines.size();)
  {
    std::vector<std::string> want;
    std::size_t j = i + 1;
    for (; j < lines.size() && lines[j][0] == '>'; ++j)
      want.push_back(lines[j].substr(1));
    std::vector<std::string> got;
    try
    {
      got = Case(Split(lines[i]));
    }
    catch (const std::exception& e)
    {
      got = {std::string("(the case failed: ") + e.what() + ")"};
    }
    ++cases;
    compared += static_cast<int>(want.size());
    // (the newest game version a refusal names: this build's where the recording has the 0.6.5 launcher's; above)
    for (std::size_t k = 0; k < got.size() && k < want.size(); ++k)
      if (got[k] != want[k] && got[k].rfind("problem\t", 0) == 0 && kNewest != kRecordedNewest)
      {
        std::string g = got[k];
        for (const char* after : {";", "'s "})
          for (std::size_t at; (at = g.find("api " + kNewest + after)) != std::string::npos;)
            g.replace(at + 4, kNewest.size(), kRecordedNewest);
        if (g == want[k])
          got[k] = g, ++newestNamed;
      }
    if (got != want)
    {
      if (++failures <= 12)
      {
        std::cerr << "rules: " << lines[i].substr(0, 240) << "\n";
        for (std::size_t k = 0; k < std::max(got.size(), want.size()); ++k)
        {
          const std::string g = k < got.size() ? got[k] : "(none)", w = k < want.size() ? want[k] : "(none)";
          if (g != w)
            std::cerr << "  C++ " << g.substr(0, 700) << "\n  C#  " << w.substr(0, 700) << "\n";
        }
      }
    }
    i = j;
  }
  std::cout << "rules (C++): " << cases << " cases, " << compared << " lines compared, " << failures << " cases differ";
  if (newestNamed)
    std::cout << " (" << newestNamed << " refusals name this build's newest version, api " << kNewest
              << ", where the recorded 0.6.5 launcher names api " << kRecordedNewest << ")";
  std::cout << "\n";
  return failures == 0 && cases > 0 ? 0 : 1;
}
