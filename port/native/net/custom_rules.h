// A custom lobby's rules as the launcher says them and as its host sets them: piconet-launcher 0.6.5's
// Launcher.App/ViewModels CustomRules.cs (the summary line, the whole list in its groups, each rule's words),
// RuleRows.cs (the rows a rules panel shows, with no UI: each keeps its value in its range as the C# row does),
// ModeParamRow.cs (a mode's parameter as a row, and its value in words), HostRuleRows.cs (a host's rule as a row, and
// back into the rules' values), LobbyRulesEditor.cs (the host's panel for a new lobby or their own: name, password, the
// mode among the server's official ones, its parameters, the lobby's own settings; what is sent) and
// CustomLobbiesViewModel.cs's texts (a browser row, a stage word, a refusal, why the player left, the default name),
// with Online.Protocol's LobbyRules helpers (CustomLobbies.cs: Settable, Keys, LobbyKeys, ModeKeys, Value, Differing)
// and Launcher.Core's QuickPlayDefaults.Whole and CourseCups. Held to that C# by recorded vectors (tests/make_rules.py,
// tests/record: Record rules; tests/test_rules.cpp), as the session is.
// The host's rules table is the protocol's (generated/host_rules.g.h from rules.toml), never a copy.
// A host's own .fzmode file (From file…: Launcher.Core HostModeFile, GameModeRule.File/Take/FileChosen, the editor's
// FileChosen branches) is ported: HostModeFile's data is here, its Read and Of (which compile with port/native/fzmode,
// the same compiler as the server's, by hash) are host_mode_file.h's; the native program has no file picker, so the
// path comes from the menu (a mode of the player's own Modes folder, menu_mode_row.path) or a script's modefile=.
// Left out: a host's own stats file (Choose file…, PackRule.File, HostPackFile): PackRule holds no file, so Rules never
// carries a PackFile; a mode's stats choice "file" still shows the Stats file row, with nothing to choose (as the
// launcher's before a file).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "host_rules.g.h"
#include "lobby_messages.g.h"

namespace fzgx::net
{
namespace rules
{
using lobby::LobbyMode;
using lobby::LobbyRules;
using lobby::LobbySummary;
using lobby::ModeParam;
using HostRule = host_rules::Rule;

// Online.Protocol LobbyRules' keys and lists
inline constexpr const char* kSettingHighKey = "machine-setting-high";
inline constexpr const char* kTeamsKey = "teams";
inline constexpr const char* kFixedCourseKey = "course-select-course";
inline constexpr int kMaxName = 32, kMaxPassword = 64;   // CustomLobby.MaxName, MaxPassword
inline constexpr int kLapsByCourse = -1;                 // ModeTerms.LapsByCourse
enum CourseSelect { kVote = 0, kRandom = 1, kFixed = 2 };   // CourseSelectMode
const std::vector<const HostRule*>& Settable();
const std::vector<std::string>& Keys();
const std::vector<std::string>& LobbyKeys();
const std::vector<std::string>& ModeKeys();
std::optional<int> Value(const LobbyRules& r, const std::string& key);   // LobbyRules.Value: null, Quick Play's
std::vector<std::string> Differing(const LobbyRules& r, const LobbyRules& quickPlay);
void Put(lobby::Map& values, const std::string& key, int v);             // a dictionary's this[key] = v

// Launcher.Core: Courses.Name (CourseNames.Name), CourseCups.All, Machines.Names
std::string CourseName(int course);
struct Cup
{
  const char* cup;
  int course;
};
const std::vector<Cup>& CourseCups();
const char* MachineName(int machine);   // "" for no stock machine

// ---- Launcher.Core HostModeFile (its data; host_mode_file.h reads and compiles one): the mode's name, badge and about
// as its header says them, its parameters (on their defaults), the file's text whole (as read: what is sent), and what
// the host's panel reads of ModeTerms.Of(mode) on the defaults
inline constexpr int kMostModeFile = 65536;   // LobbyRules.MostModeFile (ModeWords.PackageBytes), in UTF-16 units
struct ModeFileTerms
{
  std::optional<int> packParam;                       // ModeTerms.PackParam
  lobby::Map rules;                                   // ModeTerms.Rules() (its keys are the rules the mode owns)
  std::optional<std::pair<int, int>> racers;          // ModeTerms.Racers (least, most)
  std::optional<std::vector<std::int32_t>> courses;   // ModeTerms.Courses
  std::optional<std::vector<std::int32_t>> machines;  // ModeTerms.Machines
  bool customsOff = false;                            // ModeTerms.CustomsOff
};
struct HostModeFile
{
  std::string name, badge, text, about;
  ModeFileTerms terms;
  std::vector<ModeParam> params;
  std::string hash;   // the compiled package's (fzmode_hash): native-only, what a preset keeps
  std::string file;   // the file's name as its path ends ("" from a text): native-only, the view's editor_mode_file
};

// ---- CustomRules
const LobbyRules& Defaults();   // QuickPlayDefaults.Whole()
int RuleValue(const LobbyRules* rules, const std::string& key, const LobbyRules* quickPlay);   // CustomRules.Value
int Raced(const LobbyRules* rules, const std::string& key, const LobbyRules* quickPlay);
std::string Summary(const LobbyRules* rules, const LobbyRules* quickPlay);
std::string CustomsLine(bool off);
std::string CoursesLine(const std::optional<std::vector<std::int32_t>>& courses);
std::string MachinesLine(const std::optional<std::vector<std::int32_t>>& machines);
std::string ParamsLine(const std::optional<std::vector<ModeParam>>& declared, const std::optional<std::vector<std::int32_t>>& values,
                       std::optional<int> stats = std::nullopt, std::optional<lobby::SettingRange> setting = std::nullopt);
std::string Said(const std::string& name, const LobbyRules& rules, const LobbyRules* quickPlay);
std::string ValueText(const HostRule& rule, const LobbyRules* rules, const LobbyRules* quickPlay);
lobby::SettingRange Range(const LobbyRules* rules, const LobbyRules* quickPlay);
std::string RangeText(const lobby::SettingRange& r);      // SettingRange.Text: "100", "80-100"
std::string SettingText(const lobby::SettingRange& r);    // LobbyViewModel.SettingText: "Machine setting 80-100"
std::string MinesText(int ms);                            // LobbyViewModel.MinesText: "Mines respawn 200 ms"
std::optional<lobby::SettingRange> ModeSetting(const LobbyRules* rules);   // QuickPlaySession.ModeSetting
std::optional<lobby::SettingRange> RacedSetting(const LobbyRules& rules);  // QuickPlaySession.RacedSetting
extern const char* const kCpuLevels[4];                   // LanViewModel.CpuLevels
extern const char* const kCpuFillChoices[3];              // HostRuleRows.CpuFillChoices ("Vote", "Always", "Off")
extern const char* const kStock;                          // HostRuleRows.Stock

// ---- the rows (RuleRows.cs): one type with its kind; a setter keeps the value as the C# row keeps it
enum class RowKind
{
  Value,        // ValueRule: label, value, marked, note
  Text,         // TextRule: hint, most, secret, text
  Switch,       // SwitchRule: on
  Choice,       // ChoiceRule: options, selected (dropped down)
  Segmented,    // SegmentedRule: options side by side, selected
  Stepper,      // StepperRule: minimum..maximum, step, unit, number
  Laps,         // LapsRule: 1..maximum, number, unlimited (0 laps)
  NamedNumber,  // NamedNumberRule: minimum..maximum, step, unit, number, named ("Off", "By course"), isNamed
  Slider,       // SliderRule (a practice's machine setting; no lobby row uses it)
  Range,        // RangeRule: minimum..maximum, low, high
  Course,       // CourseRule: Vote / Random / Fixed (options, selected) and the fixed course (course, offered)
  Mode,         // GameModeRule: the mode's choices (options, abouts), selected
  Pack,         // PackRule: Stock, the server's packs (options), selected (-1 nothing to choose)
};
struct Row
{
  RowKind kind = RowKind::Value;
  std::string label, note;
  // Value
  std::string value;
  bool marked = false;
  // Text
  std::string hint, text;
  int most = 32;
  bool secret = false;
  // Switch
  bool on = false;
  // Choice, Segmented, Course, Mode, Pack
  std::vector<std::string> options, abouts;
  int selected = 0;
  // Stepper, Laps, NamedNumber, Slider, Range
  int minimum = 0, maximum = 0, step = 1, number = 0;
  std::string unit;
  bool unlimited = false;   // Laps
  std::string named;        // NamedNumber
  bool isNamed = false;
  int low = 0, high = 0;    // Range
  // Course: the picker's cards (CoursePickerModel(One, [course], only)) and the one picked
  std::vector<int> offered;
  int course = 0;
  bool picking = false;

  static Row Value_(std::string label, std::string value, bool marked = false, std::string note = {});
  static Row Text_(std::string label, std::string hint, int most, bool secret, std::string text = {});
  static Row Switch_(std::string label, bool on);
  static Row Choice_(std::string label, std::vector<std::string> options, int selected);
  static Row Segmented_(std::string label, std::vector<std::string> options, int selected);
  static Row Stepper_(std::string label, int value, int minimum, int maximum, int step = 1, std::string unit = {});
  static Row Laps_(std::string label, int value, int maximum, bool unlimited);
  static Row NamedNumber_(std::string label, std::string named, bool isNamed, int value, int minimum, int maximum, int step,
                          std::string unit);
  static Row Range_(std::string label, int low, int high, int minimum, int maximum);
  static Row Course_(std::string label, int selected, int course, const std::optional<std::vector<std::int32_t>>& only);

  // the C# setters (each keeps the value in its range as the row does)
  void SetSelected(int v);
  void SetNumber(int v);
  void SetUnlimited(bool v) { unlimited = v; }
  void SetNamed(bool v) { isNamed = v; }
  void SetLow(int v);
  void SetHigh(int v);
  void PickCourse(int c);   // a card of the picker pressed (one it offers): the fixed course, the picker closed
  // what the row holds in words, as its control shows it ("30 s", "On", "Vote", "80 - 100", "Mute City: Sonic Oval")
  std::string Shown() const;
  // StepperRule/NamedNumberRule.HasUnit, LapsRule.Laps, NamedNumberRule.Counted/IsOff, CourseRule.IsFixed
  int Laps() const { return unlimited ? 0 : number; }
  bool Counted() const { return !isNamed; }
  bool IsOff() const { return named == "Off"; }
  bool IsFixed() const { return selected == kFixed; }
  bool Wide() const { return kind == RowKind::Range; }
};
struct Group
{
  std::vector<Row> rows;
  bool later = false;
  std::string heading;
};

// CustomRules.AllRules: every rule of a lobby in its groups, a value each (ValueRule rows), the moved ones marked
std::vector<Group> AllRules(const LobbyRules* rules, const LobbyRules* quickPlay);

// ---- ModeParamRow
std::string ParamText(const ModeParam& p, int value, bool stats = false);   // ModeParamRow.Text
bool UnlimitedLaps(const ModeParam& p);
bool StatesNothing(const ModeParam& p, int value);
int Top(const ModeParam& p);
struct ParamRow
{
  ModeParam param;
  bool stats = false;
  Row row;
  std::optional<std::vector<int>> cells;   // a dropped-down number's values, as the package keeps them
  ParamRow(const ModeParam& p, int value, bool stats);
  int Value() const;
  bool FileChosen() const;
};

// ---- HostRuleRows (the lobby's): a host's rule as its row, and the row back into the rules' values
Row ForLobby(const HostRule& rule, const LobbyRules* rules, const LobbyRules* quickPlay,
             const std::optional<std::vector<std::int32_t>>& courses);
void Write(const HostRule& rule, const Row& row, lobby::Map& values);

// ---- LobbyRulesEditor: the host's panel with no UI. A row is named by a RowId: the panels' groups hand them out.
struct RowId
{
  enum Where
  {
    Name,
    Password,
    Locked,
    ModeRow,
    Param,       // index: the mode's parameter
    PackFile,
    Rule,        // rule: the host's rule by name (HostGroups)
    NoSettings,  // the create face's "Settings None" line (a ValueRule)
  } where = Name;
  int index = 0;
  std::string rule;
  RowId(Where w = Name, int i = 0, std::string r = {}) : where(w), index(i), rule(std::move(r)) {}
  bool operator==(const RowId& o) const { return where == o.where && index == o.index && rule == o.rule; }
};
struct RowGroup
{
  std::vector<RowId> rows;
  bool later = false;
  std::string heading;
};
class Editor
{
public:
  // start: the lobby's rules (null: a new lobby); quickPlay: the server's (null: the defaults); modes: the server's
  // official modes; name: the lobby's; locked: it has a password; editing: the host's own lobby
  Editor(const LobbyRules* start, const LobbyRules* quickPlay, std::vector<LobbyMode> modes, std::string name,
         bool locked = false, bool editing = false);

  bool Editing() const { return editing_; }
  // the panels: the create face (name and password, then the mode's settings under its name), the host's lobby's first
  // panel (name, lock, password, the mode and its settings), the settings beside the mode (in their groups, but those
  // the mode owns)
  std::vector<RowGroup> CreateGroups() const;
  std::vector<RowGroup> LobbyGroups() const;
  std::vector<RowGroup> RuleGroups() const;
  // a row by its id (nullptr: none such now)
  const Row* Find(const RowId& id) const;
  Row* Find(const RowId& id);
  // a row changed through Find: what it moves (another mode chosen: its settings, its courses, the racers' range)
  void Changed(const RowId& id);
  void SetMode(int selected);   // GameModeRule.Selected (Changed included)
  // GameModeRule.Take: a file read (or why it is none) as the choice: none, the problem under the mode row (Row.note)
  // and the choice as it was; a file, offered last and chosen (its settings on their defaults), the note cleared
  void Take(const std::optional<HostModeFile>& file, const std::string& problem);
  const HostModeFile* File() const { return file_ ? &*file_ : nullptr; }   // GameModeRule.File (null: none taken)
  bool FileChosen() const;     // GameModeRule.FileChosen
  bool ServedChosen() const;   // GameModeRule.ServedChosen
  const std::vector<LobbyMode>& Official() const { return official_; }
  const LobbyMode* Served() const { return served_ ? &*served_ : nullptr; }
  // native-only (a preset loaded, net_lobby.cpp): a parameter's value by its index, brought into its range as a row
  // keeps one; the host's rules from a rules' values (those left out Quick Play's), each row as ForLobby makes it
  void SetParamValue(int i, int value);
  void SetRules(const lobby::Map& values);

  const Row& NameRow() const { return name_; }
  const Row& PasswordRow() const { return password_; }
  const Row& LockedRow() const { return locked_; }
  const Row& Mode() const { return mode_; }
  const std::vector<ParamRow>& Params() const { return params_; }
  const Row& CourseRow() const;
  bool Picking() const { return CourseRow().picking; }
  bool PackFileShown() const;
  const LobbyMode* Named() const;   // the mode chosen as the server names one (null: none)
  std::string ModeName() const;     // the chosen mode's name (GameModeRule.Chosen.Name; "" none)
  std::string ModeAbout() const;

  LobbyRules Rules() const;
  std::string Summary() const;
  std::string Name() const;   // trimmed
  bool NameValid() const;

private:
  std::vector<std::int32_t> ModeValues() const;
  std::vector<std::string> Owned() const;
  std::optional<std::vector<std::int32_t>> ModeCourses() const;
  void NewParamRows();
  void NewRacersRow();
  void NewCourseRow();
  const LobbyMode* OfficialChosen() const;
  void Offered();   // GameModeRule.Offered: the mode row's options and abouts
  std::vector<RowGroup> First() const;
  std::vector<RowId> Settings() const;

  std::optional<LobbyRules> quickPlay_;
  LobbyRules start_;
  bool editing_ = false;
  std::vector<LobbyMode> official_;
  std::optional<LobbyMode> current_, served_;
  std::optional<HostModeFile> file_;
  Row name_, password_, locked_, mode_, packFile_;
  std::vector<ParamRow> params_;
  std::vector<std::pair<std::string, Row>> rows_;   // the host's rules (HostGroups) by name
};
// CustomRules.HostGroups: the rules a host sets beside the mode, in their groups
struct HostGroup
{
  const char* heading;
  std::vector<const HostRule*> rules;
};
const std::vector<HostGroup>& HostGroups();

// ---- CustomLobbiesViewModel's texts
struct BrowserRow
{
  std::string id, name, host, count, stage, rules;
  bool locked = false, racing = false;
};
BrowserRow RowOf(const LobbySummary& lobby, const LobbyRules* quickPlay);
std::string StageText(const std::string& stage);
std::string RefusalText(const std::string& code);
std::string LeftText(const std::string& reason);
std::string DefaultName(const std::string& player);
std::string Trimmed(const std::string& s);   // C#'s string.Trim (char.IsWhiteSpace at both ends)
std::string TeamWord(int team);              // ModeTeams.Word: "Team 1"

// ---- a race's rules as the lines a page draws (net/README.md "The lobby screens' last facts"): the vote's card, the
// lobby's RULES, the Quick Play page's hero, alike. Not the launcher's (it shows a card's rule lines as the server
// words them): the owner's rule (2026-11-20). The ESSENTIALS always, default or not, in this order: the stat pack
// ("Stats"), the mode ("Mode"), "Laps", "Racers", "CPU racers" (cpu-fill); each only when the set says it (a value
// absent is no line, never one made up). Every OTHER rule only when its key is in `moved`, worded as the custom rules
// word a value (ValueText: "Mines respawn" "Off", "Boost from the start" "On", "Machine setting" "80-100"); `moved`
// absent (a server from before): the essentials only. A line's `moved`: its value is not Quick Play's own.
struct RuleSet
{
  std::string mode;                               // the mode's name ("": none said: no Mode line)
  std::optional<std::string> pack;                // the stat pack by name ("": the disc's own, "Stock"); none: not said
  lobby::Map terms;                               // the race's rules by the custom rules' keys (VoteCard.terms)
  std::optional<std::vector<std::string>> moved;  // the keys (and "stat-pack") not Quick Play's; none: not known
};
struct RuleLine
{
  std::string label, value;
  bool moved = false;
};
std::vector<RuleLine> Lines(const RuleSet& set);
// a vote's card as a rule set (VoteCard.mode, pack, terms, moved; its laps when its terms leave laps out)
RuleSet SetOf(const lobby::VoteCard& card);
// Quick Play's own rules (LobbyList.quickPlay: its normal mode on its defaults) as a rule set: nothing moved
RuleSet SetOf(const LobbyRules& quickPlay);
}  // namespace rules
}  // namespace fzgx::net
