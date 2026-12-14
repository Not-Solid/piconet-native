// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeCompiler.cs: the one compiler of game modes, a .fzmode file to its package (formats.md section 9). The first
// error stops the compile; warnings are gathered. Translated method for method; the C# line of each is noted where the
// order of its checks matters.
#include "compiler.h"

#include <algorithm>

#include "compiler_internal.h"
#include "emitter.h"
#include "lexer.h"

namespace fzmode {

namespace {

// ---- the C# exceptions LINQ and the collections throw, made internal errors ----
[[noreturn]] void NoMatch() { throw ModeInternalError("InvalidOperationException", "Sequence contains no matching element"); }
[[noreturn]] void MoreThanOne() { throw ModeInternalError("InvalidOperationException", "Sequence contains more than one matching element"); }
[[noreturn]] void OutOfRange() {
    throw ModeInternalError("ArgumentOutOfRangeException",
                            "Index was out of range. Must be non-negative and less than the size of the collection. (Parameter 'index')");
}
[[noreturn]] void NullReference() { throw ModeInternalError("NullReferenceException", "Object reference not set to an instance of an object."); }

template <class T>
const T& At(const std::vector<T>& list, size_t i) {
    if (i >= list.size()) OutOfRange();
    return list[i];
}

// ---- GameMachines.cs, CourseNames.cs, CoursePool.cs ----
const std::vector<std::string>& MachineNames() {
    static const std::vector<std::string> names = {
        "Red Gazelle", "White Cat", "Golden Fox", "Iron Tiger", "Fire Stingray", "Wild Goose", "Blue Falcon",
        "Deep Claw", "Great Star", "Little Wyvern", "Mad Wolf", "Super Piranha", "Death Anchor", "Astro Robin",
        "Big Fang", "Sonic Phantom", "Green Panther", "Hyper Speeder", "Space Angler", "King Meteor", "Queen Meteor",
        "Twin Noritta", "Night Thunder", "Wild Boar", "Blood Hawk", "Wonder Wasp", "Mighty Typhoon",
        "Mighty Hurricane", "Crazy Bear", "Black Bull",
        "Dark Schneider", "Fat Shark", "Cosmic Dolphin", "Pink Spider", "Magic Seagull", "Silver Rat", "Spark Moon",
        "Bunny Flash", "Groovy Taxi", "Rolling Turtle", "Rainbow Phoenix",
    };
    return names;
}
int MachineIndex(const std::string& name) {
    auto& names = MachineNames();
    for (size_t i = 0; i < names.size(); i++)
        if (names[i] == name) return int(i);
    return -1;
}
const std::vector<int> CoursePoolDefault = {1, 3, 5, 7, 8, 9, 10, 11, 13, 14, 15, 16, 17, 21, 24, 25, 26, 27, 28, 29, 31, 32, 33, 34, 35, 36, 39, 43, 44, 45};
std::string CourseName(int course) {
    for (auto& c : CourseTable::Courses)
        if (c.Course == course) return c.Place + ": " + c.Track;
    for (auto& c : CourseTable::StoryChapterNames)
        if (c.Course == course) return "Story: " + c.Track;
    if (course >= CourseTable::FirstStoryStage && course < CourseTable::FirstStoryStage + CourseTable::StoryChapters)
        return "Story: Chapter " + Str(course - CourseTable::FirstStoryStage + 1);
    return "Course " + Str(course);
}
// CourseTable.Courses.FirstOrDefault(c => $"{c.Place}: {c.Track}" == key).Course: 0 none
int CupCourse(const std::string& key) {
    for (auto& c : CourseTable::Courses)
        if (c.Place + ": " + c.Track == key) return c.Course;
    return 0;
}

const ModeWords::SetupRow& SetupNamed(const std::string& name) {  // Setups.Single(s => s.Name == name)
    const ModeWords::SetupRow* found = nullptr;
    for (auto& s : ModeWords::Setups)
        if (s.Name == name) {
            if (found) MoreThanOne();
            found = &s;
        }
    if (!found) NoMatch();
    return *found;
}
const ModeWords::SetupRow& SetupOf(ModeSetup id) {  // Setups.Single(s => s.Id == id)
    const ModeWords::SetupRow* found = nullptr;
    for (auto& s : ModeWords::Setups)
        if (s.Id == id) {
            if (found) MoreThanOne();
            found = &s;
        }
    if (!found) NoMatch();
    return *found;
}
std::string FirstWord(const std::string& s) { return s.substr(0, s.find(' ')); }
std::string LastWord(const std::string& s) {
    auto at = s.rfind(' ');
    return at == std::string::npos ? s : s.substr(at + 1);
}

std::vector<const ModeSetupItem*> SetupItems(const std::vector<ItemP>& items) {
    std::vector<const ModeSetupItem*> out;
    for (auto& i : items)
        if (auto s = As<ModeSetupItem>(i)) out.push_back(s);
    return out;
}
const ModeSetupItem* SetupItemWord(const std::vector<ItemP>& items, const std::string& word) {
    for (auto s : SetupItems(items))
        if (s->Word == word) return s;
    return nullptr;
}

const int GamePoints[30] = {100, 93, 87, 81, 76, 71, 66, 62, 58, 54, 50, 47, 44, 41, 38, 35, 33, 31, 29, 27, 25, 23, 22, 21, 20, 19, 18, 17, 16, 15};
const ModeSetup Carried[] = {ModeSetup::Laps, ModeSetup::LapsByCourse, ModeSetup::CpuLevel, ModeSetup::FinishLimit, ModeSetup::MineRegen};
bool IsCarried(ModeSetup id) { return std::find(std::begin(Carried), std::end(Carried), id) != std::end(Carried); }

const float NearestStart = 12.9f;
const float MostSpeed = 9000.0f, MostMaxSpeed = 4.0f;

std::optional<std::string> CompilersOwn(ModeSetup id) {
    switch (id) {
    case ModeSetup::TagTexts: return std::string("tag_texts is the compiler's own: a rule writes tag s, \"TEXT\"; and the text is kept");
    case ModeSetup::TagLooks:
        return std::string("tag_looks is the compiler's own: a rule writes tag s, \"TEXT\", size 0.5 1.2, range 300 m; and the settings are kept");
    case ModeSetup::StatsPage: return std::string("stats_page is the compiler's own: a rule writes the stat, and the page is kept");
    case ModeSetup::TimeGaps: return std::string("time_gaps is the compiler's own: the gap reads set it");
    case ModeSetup::SayTexts: return std::string("say_texts is the compiler's own: a rule writes say \"TEXT\"; and the text is kept");
    case ModeSetup::Pauses: return std::string("pauses is the compiler's own: a rule writes pause; and the word is kept");
    default: return std::nullopt;
    }
}

std::string SwitchText(const std::string& what, const ModeArgument& argument) {
    return !argument.Always ? what + " takes on, off or a switch parameter"
                            : what + " takes on, off, always, a switch parameter or a choice parameter of three (off, on, always)";
}
bool Within(const ModeArgument& argument, int cell) {
    double value = argument.Type == ModeType::Real ? double(ModeOperators::Real(cell)) : double(cell);
    return value >= argument.Least && value <= argument.Most;
}
std::string RangeText(const ModeArgument& argument) { return NetDouble(argument.Least) + ".." + NetDouble(argument.Most); }

bool IsOffValue(const ModeSetupValue& v) { return !v.FromParam && v.Value == 0; }

// A compile: the file's items in their order, each declared before it is used (ModeCompiler.Build).
class Build {
public:
    Build(std::vector<std::string>& warnings, const std::vector<SubP>& library) : warnings(warnings), library(library) {}

    struct FileResult {
        std::shared_ptr<ModePackage> Mode;
        int64_t Budget;
    };

    FileResult File(const std::vector<ItemP>& items, const std::string& source) {
        auto header = As<ModeHeaderItem>(At(items, 0));
        if (!header) throw ModeInternalError("InvalidCastException", "Unable to cast object to type 'Online.Protocol.ModeHeaderItem'.");
        if (!header->Api) throw ModeCompileException(header->Line, "the header names no api: api " + ModeWords::ApiVersion + ";");
        const std::string& named = *header->Api;
        int api;
        std::string refusal;
        if (!ModeLevels::TryRuleSet(named, api, refusal)) throw ModeCompileException(header->ApiLine, refusal);
        _emitter = std::make_unique<ModeEmitter>(_names, warnings);
        _emitter->Api = api;
        std::vector<SubP> subs;
        for (auto& i : items)
            if (auto s = std::dynamic_pointer_cast<const ModeSubItem>(i)) subs.push_back(s);
        Subs(subs);
        for (size_t i = 1; i < items.size(); i++) Item(items[i]);
        auto stop = _emitter->Used.find(ModeAction::StopAll);
        if (stop != _emitter->Used.end() && !_emitter->Used.count(ModeAction::EndRace) && !Has(ModeSetup::ClockLimit))
            throw ModeCompileException(stop->second,
                                       "stop_all only brakes the machines: a mode with it needs end_race or clock_limit, or its race never ends");
        LapsWithinCourses(items);
        if (auto waits = SetupItemWord(items, "race_waits everyone");
            waits && !_emitter->Used.count(ModeAction::EndRace) && !Has(ModeSetup::ClockLimit))
            throw ModeCompileException(waits->Line,
                                       "race_waits everyone waits for every machine: a mode with it needs end_race or clock_limit, or its race may never end");
        if (auto table = SetupItemWord(items, "points_table"); table && !_emitter->Used.count(ModeAction::EndRace) && !Has(ModeSetup::ClockLimit))
            throw ModeCompileException(table->Line, "points_table pays when the mode ends the race: a mode with it needs end_race or clock_limit");
        if (auto bonus = SetupItemWord(items, "time_bonus"); bonus && !Has(ModeSetup::ClockLimit)) {
            const ModeSetupWord* tb = nullptr;
            for (auto& s : _setups)
                if (s.Id == ModeSetup::TimeBonus) {
                    tb = &s;
                    break;
                }
            if (!tb) NoMatch();
            if (!IsOffValue(At(tb->Arguments, 0)))
                throw ModeCompileException(bonus->Line, "time_bonus adds to the clock: a mode with it needs clock_limit");
        }
        ResultsWords(items);
        auto clock = _emitter->Used.find(ModeAction::ShowClock);
        if (clock != _emitter->Used.end() && Has(ModeSetup::ClockLimit))
            throw ModeCompileException(clock->second, "show_clock and clock_limit both write the game's clock: a mode has one or the other");
        ClockAndLapsWords(items);
        SoloWords(items);
        MachineWords(items);
        StartGapWords(items);
        OwnWords();
        GapWords();
        OpenWords();
        CarriedForms();
        auto mode = std::make_shared<ModePackage>();
        mode->Api = api;
        mode->Name = header->Name;
        mode->Badge = header->Badge;
        mode->About = header->About;
        mode->Params = Units();
        mode->Setups = _setups;
        mode->LobbyWords = _lobbyWords;
        mode->Globals = _globals;
        mode->SeatWords = _seatWords;
        mode->TeamWords = _teamWords;
        mode->Rules = _rules;
        mode->Board = _board;
        mode->Code = _emitter->Code();
        mode->Source = source;
        if (auto newer = ModeLevels::Newer(*mode)) {
            std::optional<int> line;
            for (auto s : SetupItems(items))
                if (newer->What == s->Word || StartsWith(newer->What, s->Word + " ")) {
                    line = s->Line;
                    break;
                }
            throw ModeCompileException(line.value_or(header->ApiLine), newer->What + " needs api " + ModeLevels::Version(newer->Since) +
                                                                       ": this file says api " + named +
                                                                       (Contains(named, ".") ? "" : " (" + ModeLevels::Version(api) + ")"));
        }
        return {mode, _emitter->Cost};
    }

private:
    std::vector<std::string>& warnings;
    const std::vector<SubP>& library;
    ModeNames _names;
    std::vector<ModeParam> _params;
    std::vector<ModeSetupWord> _setups;
    std::vector<ModeLobbyWord> _lobbyWords;
    std::vector<int> _globals, _seatWords, _teamWords;
    std::vector<ModeRule> _rules;
    std::vector<ModeBoardLine> _board;
    std::unique_ptr<ModeEmitter> _emitter;
    int _waiting = 0;
    std::set<ModeSetup> _optional;

    bool Has(ModeSetup id) const {
        for (auto& s : _setups)
            if (s.Id == id) return true;
        return false;
    }
    const ModeSetupWord* SetupWordOf(ModeSetup id) const {
        for (auto& s : _setups)
            if (s.Id == id) return &s;
        return nullptr;
    }
    const ModeLobbyWord* LobbyWordOf(ModeSetup id) const {
        for (auto& s : _lobbyWords)
            if (s.Id == id) return &s;
        return nullptr;
    }

    void ResultsWords(const std::vector<ItemP>& items) {
        if (auto points = SetupItemWord(items, "results points");
            points && !_emitter->Used.count(ModeAction::Award) && !Has(ModeSetup::PointsTable))
            throw ModeCompileException(points->Line, "results points shows the points page: a mode with it needs award");
        if (auto heading = SetupItemWord(items, "results_heading");
            heading && (_emitter->Used.count(ModeAction::Award) || Has(ModeSetup::ResultsTitle) || Has(ModeSetup::PointsTable)))
            throw ModeCompileException(heading->Line,
                                       "results_heading heads the page of a mode with no points page: award, results_title and points_table end on the points page");
    }

    void OwnWords() {
        auto& e = *_emitter;
        if (!e.TagTexts.empty()) _setups.push_back({ModeSetup::TagTexts, ModeTagTexts::Cells(e.TagTexts)});
        bool looks = false;
        for (auto& l : e.TagLooks)
            if (l != ModeTagLooks::Default) looks = true;
        if (looks) _setups.push_back({ModeSetup::TagLooks, ModeTagLooks::Cells(e.TagLooks)});
        bool stats = false;
        for (auto& [action, line] : e.Used)
            if (ModeStatsPage::Uses(action)) stats = true;
        if (stats) _setups.push_back({ModeSetup::StatsPage, {}});
        if (!e.SayTexts.empty())
            for (auto& w : ModeSayTexts::Words(e.SayTexts)) _setups.push_back(w);
        if (e.Used.count(ModeAction::Pause)) _setups.push_back({ModeSetup::Pauses, {}});
    }

    std::vector<ModeParam> Units() {
        std::map<int, const HostRules::HostRule*> rules;
        auto take = [&](ModeSetup id, const std::vector<ModeSetupValue>& values) {
            std::string pascal = EnumName(id), snake;
            for (size_t i = 0; i < pascal.size(); i++) {
                char c = pascal[i];
                if (i > 0 && c >= 'A' && c <= 'Z') snake += "_";
                snake += char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            }
            const HostRules::HostRule* rule = nullptr;
            for (auto& r : HostRules::All)
                if (r.SetupWord && *r.SetupWord == snake) {
                    rule = &r;
                    break;
                }
            if (rule)
                for (auto& v : values)
                    if (v.FromParam) rules[v.Value] = rule;
        };
        for (auto& w : _setups) take(w.Id, w.Arguments);
        for (auto& w : _lobbyWords) take(w.Id, w.Values);
        std::set<int> teams;
        for (auto& w : _lobbyWords)
            if (w.Id == ModeSetup::Teams)
                for (auto& v : w.Values)
                    if (v.FromParam) teams.insert(v.Value);
        std::vector<ModeParam> out;
        for (size_t i = 0; i < _params.size(); i++) {
            ModeParam p = _params[i];
            auto r = rules.find(int(i));
            if (r != rules.end()) {
                p.Rule = r->second->Name;
                p.Unit = p.Kind == ModeParamKind::Number ? r->second->Unit : "";
            } else if (teams.count(int(i))) {
                p.Rule = "teams";  // LobbyRules.TeamsKey
            }
            out.push_back(std::move(p));
        }
        return out;
    }

    void Item(const ItemP& item) {
        if (auto param = As<ModeParamItem>(item)) Param(*param);
        else if (auto setup = As<ModeSetupItem>(item)) Setup(*setup);
        else if (auto constant = As<ModeConstItem>(item)) {
            int cell = _names.Constant(*constant->Value, constant->Type, "the constant " + constant->Name);
            _names.Declare(constant->Line, constant->Name, ModeDeclared{ModeNameKind::Const, constant->Type, 0, cell, nullptr, nullptr});
        } else if (auto variable = As<ModeVariableItem>(item)) Variable(*variable);
        else if (auto rule = As<ModeRuleItem>(item)) Rule(*rule);
        else if (auto board = As<ModeBoardItem>(item)) Board(*board);
        else if (As<ModeSubItem>(item)) {
        } else if (auto time = As<ModeTimeArgument>(item)) TimeArgument(*time);
        else throw ModeCompileException(item->Line, "this is not an item of api 1");
    }

    void Board(const ModeBoardItem& item) {
        ModeNameKind kind;
        std::string word;
        switch (item.Scope) {
        case ModeScope::Seat: kind = ModeNameKind::SeatVariable, word = "seat"; break;
        case ModeScope::Team: kind = ModeNameKind::TeamVariable, word = "team"; break;
        default: kind = ModeNameKind::Global, word = "global"; break;
        }
        auto found = _names.Find(item.Name);
        if (!found || found->Kind != kind)
            throw ModeCompileException(item.Line, "board " + word + " " + item.Name + ": " + item.Name + " is no " + word +
                                                      " variable declared before this line");
        if (found->Type == ModeType::Vec)
            throw ModeCompileException(item.Line, "board " + word + " " + item.Name + ": a vec is three values, and a board line shows one");
        int same = 0;
        for (auto& b : _board) {
            if (b.Scope == item.Scope && b.Word == found->Index)
                throw ModeCompileException(item.Line, "board " + word + " " + item.Name + ": it is on the board already");
        }
        for (auto& b : _board)
            if (b.Scope == item.Scope) same++;
        if (same >= ModeWords::Board)
            throw ModeCompileException(item.Line, "the board holds at most " + Str(ModeWords::Board) + " " + word + " values");
        if (item.Label.empty() || int(item.Label.size()) > ModeWords::BoardLabel)
            throw ModeCompileException(item.Line, "a board line's label is 1 to " + Str(ModeWords::BoardLabel) + " bytes");
        if (!item.Words.empty() && found->Type == ModeType::Real)
            throw ModeCompileException(item.Line, "board " + word + " " + item.Name + ": a real is no whole number, and a line's words are picked by one");
        if (int(item.Words.size()) > ModeWords::BoardWords)
            throw ModeCompileException(item.Line, "a board line names at most " + Str(ModeWords::BoardWords) + " words");
        for (auto& w : item.Words)
            if (int(w.size()) > ModeWords::BoardWord)
                throw ModeCompileException(item.Line, "a board line's word is at most " + Str(ModeWords::BoardWord) + " bytes");
        _board.push_back({item.Scope, found->Type, found->Index, item.Label, item.Words});
    }

    void GapWords() {
        if (_emitter->UsesGaps) _setups.push_back({ModeSetup::TimeGaps, {}});
    }

    void OpenWords() {
        if (!Has(ModeSetup::SeatSpeedOpen)) {
            if (auto& speed = _emitter->MostSpeedWritten; speed && speed->Value > MostSpeed)
                throw ModeCompileException(speed->Line, "seat.speed above " + NetFloat(MostSpeed) +
                                                            " km/h needs the setup word seat_speed_open; (0.6.5: a 0.6.0 game refuses the mode)");
            auto rolling = SetupWordOf(ModeSetup::RollingStart);
            if (rolling && rolling->Arguments.size() == 1 && !rolling->Arguments[0].FromParam &&
                ModeOperators::Real(rolling->Arguments[0].Value) > MostSpeed)
                throw ModeCompileException(1, "rolling_start above " + NetFloat(MostSpeed) +
                                                  " km/h needs the setup word seat_speed_open; (0.6.5: a 0.6.0 game refuses the mode)");
        }
        if (!Has(ModeSetup::MaxSpeedOpen))
            if (auto& max = _emitter->MostMaxSpeedWritten; max && max->Value > MostMaxSpeed)
                throw ModeCompileException(max->Line, "seat.stat.max_speed above " + NetFloat(MostMaxSpeed) +
                                                          " needs the setup word max_speed_open; (0.6.5: a 0.6.0 game refuses the mode)");
    }

    // (SoloWords' Line and On)
    std::optional<int> SoloLine(const std::vector<ItemP>& items, ModeSetup id) {
        for (auto s : SetupItems(items))
            if (SetupNamed(s->Word).Id == id) return s->Line;
        return std::nullopt;
    }
    std::optional<int> SoloOn(const std::vector<ItemP>& items, ModeSetup id) {
        auto w = SetupWordOf(id);
        if (w && IsOffValue(At(w->Arguments, 0))) return std::nullopt;
        return SoloLine(items, id);
    }

    void SoloWords(const std::vector<ItemP>& items) {
        std::pair<std::optional<int>, const char*> words[] = {{SoloLine(items, ModeSetup::Rewind), "rewind"},
                                                              {SoloOn(items, ModeSetup::Pause), "pause"},
                                                              {SoloOn(items, ModeSetup::SaveState), "save_state"},
                                                              {SoloLine(items, ModeSetup::ResumeCountdown), "resume_countdown"}};
        for (auto& [line, name] : words)
            if (line && !SoloOn(items, ModeSetup::Solo))
                throw ModeCompileException(*line, std::string(name) + " is a word of a race raced alone: a mode with it says solo on");
        if (auto saved = SoloOn(items, ModeSetup::SaveState); saved && !SoloLine(items, ModeSetup::Rewind))
            throw ModeCompileException(*saved, "save_state keeps a moment inside the rewind's reach: a mode with it says rewind");
        if (SoloOn(items, ModeSetup::Solo)) {
            std::pair<std::optional<int>, const char*> seats[] = {{SoloOn(items, ModeSetup::Cpus), "cpus"},
                                                                  {SoloLine(items, ModeSetup::Racers), "racers"},
                                                                  {SoloLine(items, ModeSetup::Teams), "teams"}};
            for (auto& [at, name] : seats)
                if (at) throw ModeCompileException(*at, std::string(name) + ": a solo mode is one seat");
        }
    }

    void MachineWords(const std::vector<ItemP>& items) {
        const ModeSetupItem* set = nullptr;
        for (auto s : SetupItems(items))
            if (FirstWord(s->Word) == "machine") {
                set = s;
                break;
            }
        if (!set) return;
        if (auto solo = SetupWordOf(ModeSetup::Solo); solo && !IsOffValue(At(solo->Arguments, 0)))
            throw ModeCompileException(set->Line, set->Word + " sets the machines of a lobby's race: a solo mode races the player's own");
        if (set->Word != "machine by team") return;
        auto teams = LobbyWordOf(ModeSetup::Teams);
        if (!teams) throw ModeCompileException(set->Line, "machine by team gives each team its machine: a mode with it says teams");
        auto byTeam = LobbyWordOf(ModeSetup::MachineByTeam);
        if (!byTeam) NoMatch();
        size_t entries = byTeam->Values.size();
        auto& most = At(teams->Values, 1);
        if (!most.FromParam && int64_t(entries) > most.Value)
            throw ModeCompileException(set->Line, "machine by team lists " + Str(int64_t(entries)) + " machines, and the race has at most " +
                                                      Str(most.Value) + " teams");
    }

    void StartGapWords(const std::vector<ItemP>& items) {
        auto gap = SetupWordOf(ModeSetup::StartGap);
        bool even = Has(ModeSetup::StartGapEven);
        auto line = [&](ModeSetup id) {
            auto& word = SetupOf(id).Name;
            for (auto s : SetupItems(items))
                if (s->Word == word) return s->Line;
            NoMatch();
        };
        if (!gap) return;
        if (even) throw ModeCompileException(line(ModeSetup::StartGapEven), "start_gap once: a gap in metres or even, not both");
        auto& g = At(gap->Arguments, 0);
        float least, most;
        if (g.FromParam) {
            auto& p = At(_params, size_t(g.Value));
            least = ModeOperators::Real(p.Least);
            most = ModeOperators::Real(p.Most);
        } else {
            least = most = ModeOperators::Real(g.Value);
        }
        auto contact = SetupWordOf(ModeSetup::Contact);
        if (contact && contact->Arguments.size() == 1 && IsOffValue(contact->Arguments[0])) return;
        if (least == 0.0f && contact)
            throw ModeCompileException(line(ModeSetup::Contact), "contact on: start_gap 0 keeps every racer on one spot, so contact stays off");
        if (most > 0.0f && least < NearestStart)
            throw ModeCompileException(line(ModeSetup::StartGap), "start_gap below " + NetFloat(NearestStart) +
                                                                      " m with contact on: the game's grid puts machines no nearer than that; give " +
                                                                      NetFloat(NearestStart) + " m or more, 0, or contact off");
    }

    void Param(const ModeParamItem& item) {
        if (_params.size() >= 256) throw ModeCompileException(item.Line, "a mode has at most 256 parameters");
        ModeParam param = item.Kind == ModeParamKind::Number  ? ModeParams::Number(item)
                          : item.Kind == ModeParamKind::Delay ? ModeParams::Delay(item)
                          : item.Kind == ModeParamKind::Switch ? ModeParams::Switch(item)
                                                               : ModeParams::Choice(item);
        param = ModeParams::Optional(item, param);
        ModeType type = item.Kind == ModeParamKind::Switch ? ModeType::Bool : param.Type;
        _names.Declare(item.Line, item.Name,
                       ModeDeclared{ModeNameKind::Param, type, int(_params.size()), 0, std::make_shared<const ModeParam>(param), nullptr});
        _params.push_back(param);
    }

    std::vector<ModeSetupValue> PointsTableValues(const ModeSetupItem& item, const ModeWords::SetupRow& word) {
        if (int(item.Arguments.size()) > ModeWords::Seats)
            throw ModeCompileException(item.Line, "points_table has a place for each of " + Str(ModeWords::Seats) + " seats at most");
        std::vector<ModeSetupValue> values;
        for (auto& a : item.Arguments) values.push_back(SetupValue(item, word.Name, At(word.Args, 0), &a));
        for (auto& v : values)
            if (v.FromParam) throw ModeCompileException(item.Line, "points_table takes numbers, not a parameter");
        return values;
    }

    void OneOfCourseAndCourses(const ModeSetupItem& item, const std::string& first, const std::string& name) {
        if (first != "course" && first != "courses") return;
        for (auto& w : _lobbyWords)
            if (w.Id == ModeSetup::Course || w.Id == ModeSetup::Courses || w.Id == ModeSetup::CoursesAll) {
                std::string other;
                bool found = false;
                for (auto& s : ModeWords::Setups)
                    if (s.Id == w.Id) {
                        other = s.Name;
                        found = true;
                        break;
                    }
                if (!found) NoMatch();
                throw ModeCompileException(item.Line, other + " and " + name +
                                                          ": one of them (course pins one course, courses lists the ones it may race on)");
            }
    }

    // The race's clock and laps as properties (api 0.7.60): race.clock_limit and time_up move and end the clock
    // clock_limit starts, so a mode with either has clock_limit; race.laps changes the laps of a race with a finish line,
    // which laps unlimited (0, a race type of its own) is not.
    void ClockAndLapsWords(const std::vector<ItemP>& items) {
        const bool clock = Has(ModeSetup::ClockLimit);
        auto limit = _emitter->Used.find(ModeAction::RaceClockLimit);
        if (limit != _emitter->Used.end() && !clock)
            throw ModeCompileException(limit->second, "race.clock_limit moves the race's clock: a mode with it needs clock_limit, the clock's start");
        for (auto& i : items)
            if (auto rule = As<ModeRuleItem>(i); rule && rule->Event == "time_up") {
                if (!clock) throw ModeCompileException(rule->Line, "time_up comes when the race's clock runs out: a mode with it needs clock_limit");
                break;
            }
        auto laps = _emitter->Used.find(ModeAction::RaceLaps);
        if (laps == _emitter->Used.end()) return;
        for (auto& s : _setups)
            if (s.Id == ModeSetup::Laps) {
                if (!s.Arguments.empty() && !s.Arguments[0].FromParam && s.Arguments[0].Value == 0)
                    throw ModeCompileException(laps->second, "race.laps changes the laps to the finish line, and laps unlimited has none: a race with no finish line is a race type of its own");
                break;
            }
    }

    void LapsWithinCourses(const std::vector<ItemP>& items) {
        auto listed = LobbyWordOf(ModeSetup::Courses);
        if (!listed) return;
        auto laps = SetupItemWord(items, "laps by course");
        if (!laps || !laps->Table) return;
        for (auto& row : *laps->Table) {
            int course = -1;
            for (auto& c : CourseTable::Courses)
                if (c.Place + ": " + c.Track == row.Key) {
                    course = c.Course;
                    break;
                }
            if (course == -1) NoMatch();
            bool all = true;
            for (auto& v : listed->Values)
                if (v.Value == course) all = false;
            if (all) throw ModeCompileException(row.Line, "laps by course names \"" + row.Key + "\", which is not in this mode's courses");
        }
    }

    bool OptionalParamName(const ExprP& value) const {
        auto n = As<ModeName>(value);
        if (!n) return false;
        auto found = _names.Find(n->Name);
        return found && found->Kind == ModeNameKind::Param && found->Param && found->Param->Or;
    }
    bool GivesOptional(const ModeSetupItem& item) const {
        for (auto& a : item.Arguments)
            if (OptionalParamName(a.Value)) return true;
        if (item.Table)
            for (auto& r : *item.Table)
                if (OptionalParamName(r.Value)) return true;
        return false;
    }

    static std::string First(ModeSetup id) { return FirstWord(SetupOf(id).Name); }

    void CarriedForms() {
        std::vector<size_t> moved;
        for (size_t i = 0; i < _setups.size(); i++) {
            auto& s = _setups[i];
            if (!IsCarried(s.Id)) continue;
            bool any = false;
            for (auto o : _optional)
                if (First(o) == First(s.Id)) any = true;
            if (any) moved.push_back(i);
        }
        std::vector<ModeSetupWord> words;
        for (auto i : moved) words.push_back(_setups[i]);
        for (size_t k = moved.size(); k-- > 0;) _setups.erase(_setups.begin() + long(moved[k]));
        for (auto& w : words) _lobbyWords.push_back({w.Id, w.Arguments, std::nullopt});
    }

    bool Forms(const ModeSetupItem& item, ModeSetup id, const std::string& name, bool lobby) {
        auto first = FirstWord(name);
        bool optional = GivesOptional(item);
        const ModeWords::SetupRow* other = nullptr;
        for (auto& s : ModeWords::Setups) {
            if (s.Name != name && FirstWord(s.Name) == first && (Has(s.Id) || LobbyWordOf(s.Id))) {
                other = &s;
                break;
            }
        }
        if (other && !optional && !_optional.count(other->Id)) throw ModeCompileException(item.Line, other->Name + " and " + name + ": one of them");
        if (optional) {
            if (!lobby && !IsCarried(id))
                throw ModeCompileException(item.Line, name +
                                                          " is the game's own: it takes no parameter with or \"...\" (only laps, cpu_level, finish_limit, mine_regen and the coordinator's words do)");
            _optional.insert(id);
        }
        return optional;
    }

    void Setup(const ModeSetupItem& item) {
        auto& word = SetupNamed(item.Word);
        if (Has(word.Id) || LobbyWordOf(word.Id)) throw ModeCompileException(item.Line, word.Name + " is set twice");
        auto first = FirstWord(word.Name);
        bool optional = Forms(item, word.Id, word.Name, word.Lobby);
        OneOfCourseAndCourses(item, first, word.Name);
        if (auto own = CompilersOwn(word.Id)) throw ModeCompileException(item.Line, *own);
        if (word.Id == ModeSetup::PointsTable) {
            std::vector<ModeSetupValue> values;
            if (item.Arguments.empty())
                for (int p : GamePoints) values.push_back({false, p});
            else
                values = PointsTableValues(item, word);
            _setups.push_back({word.Id, values});
            return;
        }
        if (word.Id == ModeSetup::ResultsTitle || word.Id == ModeSetup::ResultsHeading) {
            if (!item.Table) NullReference();
            auto& title = At(*item.Table, 0);
            if (auto refused = ModeResultsTitle::Refusal(title.Key, word.Name)) throw ModeCompileException(title.Line, *refused);
            _setups.push_back({word.Id, ModeResultsTitle::Cells(title.Key)});
            return;
        }
        if (auto pack = StatsParam(item)) {
            _lobbyWords.push_back({word.Id, {*pack}, std::nullopt});
            return;
        }
        // (a C# Dictionary<string, ModeSetupArgument>: looked up only)
        std::map<std::string, const ModeSetupArgument*> given;
        for (auto& argument : item.Arguments) {
            std::string name;
            if (!argument.Name.empty()) name = argument.Name;
            else {
                bool unnamed = false;
                for (auto& a : word.Args)
                    if (a.Name.empty()) unnamed = true;
                if (!unnamed) {
                    std::vector<std::string> names;
                    for (auto& a : word.Args) names.push_back(a.Name);
                    throw ModeCompileException(argument.Line, word.Args.empty() ? word.Name + " takes no value"
                                                                                : word.Name + "'s values are named: " + Join(", ", names));
                }
            }
            if (!given.emplace(name, &argument).second)
                throw ModeCompileException(argument.Line, word.Name + " is given " + (!name.empty() ? name : "its value") + " twice");
        }
        std::vector<ModeSetupValue> values;
        for (auto& a : word.Args) {
            auto g = given.find(a.Name);
            values.push_back(SetupValue(item, word.Name, a, g == given.end() ? nullptr : g->second));
        }
        if (word.Lobby) {
            _lobbyWords.push_back(LobbyWord(item, word.Id, word.Name, values));
            return;
        }
        std::set<int> courses;
        if (item.Table) {
            for (auto& row : *item.Table) {
                int course = CupCourse(row.Key);
                if (course == 0)
                    throw ModeCompileException(row.Line, "\"" + row.Key + "\" is no course of the game's (\"Venue: Track\", as courses.toml names them)");
                if (!courses.insert(course).second) throw ModeCompileException(row.Line, "\"" + row.Key + "\" is in the table twice");
                values.push_back({false, course});
                ModeSetupArgument rowArgument{row.Line, "", row.Value};
                auto laps = SetupValue(item, word.Name + " \"" + row.Key + "\"", At(word.Args, 0), &rowArgument);
                if (laps.FromParam) throw ModeCompileException(row.Line, "a row of " + word.Name + " is a number, not a parameter");
                values.push_back(laps);
            }
        }
        if (optional) {
            _lobbyWords.push_back({word.Id, values, std::nullopt});
            return;
        }
        _setups.push_back({word.Id, values});
    }

    std::optional<ModeSetupValue> StatsParam(const ModeSetupItem& item) {
        if (SetupNamed(item.Word).Id != ModeSetup::Stats || item.Arguments.size() != 1) return std::nullopt;
        auto& given = item.Arguments[0];
        auto name = As<ModeName>(given.Value);
        if (!name) return std::nullopt;
        auto found = _names.Find(name->Name);
        if (!found || found->Kind != ModeNameKind::Param || !found->Param || found->Param->Kind != ModeParamKind::Choice)
            throw ModeCompileException(given.Line, "stats takes a pack's name in quotes or a choice parameter, and " + name->Name + " is not one");
        for (auto& c : found->Param->Choices) {
            int n = Length16(c);
            if (n == 0 || n > 64) throw ModeCompileException(given.Line, "a stat pack's name is 1 to 64 characters, not \"" + c + "\"");
        }
        return ModeSetupValue{true, found->Index};
    }

    static int PoolCourse(const ModeSetupRow& row) {
        for (int c : CoursePoolDefault)
            if (CourseName(c) == row.Key) return c;
        throw ModeCompileException(row.Line, "\"" + row.Key + "\" is no course of the pool (\"Venue: Track\", as courses.toml names them)");
    }

    static int StockMachine(const ModeSetupRow& row) {
        int machine = MachineIndex(row.Key);
        if (machine >= 0) return machine;
        throw ModeCompileException(row.Line, "\"" + row.Key + "\" is no machine of the game's (its name as the machine select shows it, such as \"Blue Falcon\")");
    }

    static ModeLobbyWord LobbyWord(const ModeSetupItem& item, ModeSetup id, const std::string& name, std::vector<ModeSetupValue> values) {
        static const std::vector<ModeSetupRow> none;
        auto& rows = item.Table ? *item.Table : none;
        auto has = [&](int value) {
            for (auto& v : values)
                if (v.Value == value) return true;
            return false;
        };
        if (id == ModeSetup::Course) values.push_back({false, PoolCourse(At(rows, 0))});
        if (id == ModeSetup::Courses) {
            for (auto& row : rows) {
                int course = PoolCourse(row);
                if (has(course)) throw ModeCompileException(row.Line, "\"" + row.Key + "\" is in the list twice");
                values.push_back({false, course});
            }
        }
        if (id == ModeSetup::Machines) {
            for (auto& row : rows) {
                int machine = MachineIndex(row.Key);
                if (machine < 0) throw ModeCompileException(row.Line, "\"" + row.Key + "\" is no machine of the game's");
                if (has(machine)) throw ModeCompileException(row.Line, "\"" + row.Key + "\" is in the list twice");
                values.push_back({false, machine});
            }
        }
        if (id == ModeSetup::Machine) values.push_back({false, StockMachine(At(rows, 0))});
        if (id == ModeSetup::MachineBySeat || id == ModeSetup::MachineByTeam || id == ModeSetup::MachineByPlace) {
            if (int(rows.size()) > ModeWords::Seats)
                throw ModeCompileException(rows[size_t(ModeWords::Seats)].Line, name + " lists at most " + Str(ModeWords::Seats) + " machines, one a " +
                                                                                    LastWord(name));
            for (auto& row : rows) {
                int value;
                if (auto bare = As<ModeName>(row.Value)) {
                    if (bare->Name == "own") value = ModeMachines::Own;
                    else if (bare->Name == "random") value = ModeMachines::Random;
                    else
                        throw ModeCompileException(row.Line, name + " takes a machine's name in quotes, own or random, not " + bare->Name);
                } else {
                    value = StockMachine(row);
                }
                values.push_back({false, value});
            }
        }
        if (values.size() == 2 && !values[0].FromParam && !values[1].FromParam && values[0].Value > values[1].Value &&
            (id == ModeSetup::Racers || id == ModeSetup::MachineSetting || id == ModeSetup::Teams))
            throw ModeCompileException(item.Line, name + ": its least is above its most");
        std::optional<std::string> text;
        if (id == ModeSetup::Stats) text = At(rows, 0).Key;
        if (text) {
            int n = Length16(*text);
            if (n == 0 || n > 64) throw ModeCompileException(rows[0].Line, "a stat pack's name is 1 to 64 characters");
        }
        return {id, values, text};
    }

    ModeSetupValue SetupValue(const ModeSetupItem& item, const std::string& word, const ModeArgument& argument, const ModeSetupArgument* given) {
        std::string what = !argument.Name.empty() ? word + "'s " + argument.Name : word;
        if (!given) {
            if (!argument.Default)
                throw ModeCompileException(item.Line, argument.Type == ModeType::Bool ? SwitchText(what, argument) : what + " needs its value");
            double value = *argument.Default;
            return {false, argument.Type == ModeType::Real ? ModeOperators::Cell(float(value)) : int(value)};
        }
        if (argument.Type == ModeType::Bool || argument.On) {
            if (auto state = As<ModeLiteral>(given->Value); state && (state->Text == "on" || state->Text == "off"))
                return {false, state->Bits == 0 ? 0 : argument.On.value_or(1)};
            if (auto n = As<ModeName>(given->Value)) {
                auto flag = _names.Find(n->Name);
                if (flag && flag->Kind == ModeNameKind::Param && flag->Type == ModeType::Bool) return {true, flag->Index};
            }
            if (auto third = Third(argument, *given)) return *third;
            if (argument.Type == ModeType::Bool) throw ModeCompileException(given->Line, SwitchText(what, argument));
        }
        if (auto name = As<ModeName>(given->Value)) {
            auto param = _names.Find(name->Name);
            if (param && param->Kind == ModeNameKind::Param) {
                if (!param->Param) NullReference();
                if (param->Param->Type != argument.Type || param->Type == ModeType::Bool)
                    throw ModeCompileException(given->Line, what + " takes " + ModeTypes::Name(argument.Type) + ", and the parameter " + name->Name +
                                                                " is not one");
                if (!Within(argument, param->Param->Least) || !Within(argument, param->Param->Top()))
                    throw ModeCompileException(given->Line, "the parameter " + name->Name + "'s range goes outside " + what + "'s " + RangeText(argument));
                return {true, param->Index};
            }
        }
        if (!given->Value) {
            // (Constant's Fold of null is null, and its message reads the null's line)
            NullReference();
        }
        int cell = _names.Constant(*given->Value, argument.Type, what);
        if (!Within(argument, cell)) throw ModeCompileException(given->Line, what + " is " + RangeText(argument));
        return {false, cell};
    }

    std::optional<ModeSetupValue> Third(const ModeArgument& argument, const ModeSetupArgument& given) {
        auto n = As<ModeName>(given.Value);
        if (!argument.Always || !n) return std::nullopt;
        int always = *argument.Always;
        auto found = _names.Find(n->Name);
        if (!found) return n->Name == "always" ? std::optional<ModeSetupValue>(ModeSetupValue{false, always}) : std::nullopt;
        if (found->Kind == ModeNameKind::Param && found->Param && found->Param->Kind == ModeParamKind::Choice && !found->Param->Or &&
            found->Param->Least == 0 && found->Param->Most == always)
            return ModeSetupValue{true, found->Index};
        return std::nullopt;
    }

    void Variable(const ModeVariableItem& item) {
        ModeNameKind kind;
        std::vector<int>* list;
        int limit;
        const char* most;
        switch (item.Scope) {
        case ModeScope::Seat: kind = ModeNameKind::SeatVariable, list = &_seatWords, limit = ModeWords::SeatWords, most = "words a seat"; break;
        case ModeScope::Team: kind = ModeNameKind::TeamVariable, list = &_teamWords, limit = ModeWords::TeamWords, most = "words a team"; break;
        default: kind = ModeNameKind::Global, list = &_globals, limit = ModeWords::Globals, most = "globals"; break;
        }
        if (int(list->size()) >= limit) throw ModeCompileException(item.Line, "a mode keeps at most " + Str(limit) + " " + most);
        if (item.Type == ModeType::Vec)
            throw ModeCompileException(item.Line, "a vec is a value of the step, not one to keep: keep its x, y and z as reals");
        int start = !item.Value ? (item.Type == ModeType::Seat ? -1 : 0) : _names.Constant(*item.Value, item.Type, item.Name + "'s start value");
        _names.Declare(item.Line, item.Name, ModeDeclared{kind, item.Type, int(list->size()), 0, nullptr, nullptr});
        list->push_back(start);
    }

    void Rule(const ModeRuleItem& item) {
        if (int(_rules.size()) >= ModeWords::Rules) throw ModeCompileException(item.Line, "a mode has at most " + Str(ModeWords::Rules) + " rules");
        const ModeWords::EventRow* e = nullptr;
        for (auto& x : ModeWords::Events)
            if (x.Name == item.Event) {
                e = &x;
                break;
            }
        if (item.Event == "go") throw ModeCompileException(item.Line, "'go' is called race_start now: write event race_start");
        if (!e) {
            std::vector<std::string> names;
            for (auto& x : ModeWords::Events) names.push_back(x.Name);
            throw ModeCompileException(item.Line, "'" + item.Event + "' is not an event of api " + ModeWords::ApiVersion + ": " + Join(", ", names));
        }
        if (item.Bound && (!e->BindsSeat || e->Continuous))
            throw ModeCompileException(item.Line, e->Name + " binds " + (e->BindsSeat ? "seat, and takes no name" : "nothing"));
        if (item.Second && !e->Second) throw ModeCompileException(item.Line, e->Name + " binds one name, its seat");
        if (!e->Continuous && !item.Whiles.empty())
            throw ModeCompileException(item.Whiles[0]->Line, "while is for the events that go on (every step, each seat): " + e->Name +
                                                                 " happens once, so its rule takes when");
        int64_t before = _emitter->Cost;
        auto result = _emitter->Rule(item, e->Id, e->BindsSeat, e->Second);
        _rules.push_back(result.Rule);
        if (result.Waits) {
            _emitter->Count(_emitter->Cost - before);
            _waiting += e->BindsSeat ? ModeWords::Seats : 1;
            if (_waiting > ModeWords::Waits)
                throw ModeCompileException(item.Line, "a mode has at most " + Str(ModeWords::Waits) +
                                                          " rules waiting at once, a rule on a seat counted for every seat: with this one, " + Str(_waiting) +
                                                          " could");
        }
        if (_emitter->Cost > ModeWords::Budget)
            throw ModeCompileException(item.Line, "the mode takes " + Str(_emitter->Cost) + " operations a step at worst, past api " +
                                                      ModeWords::ApiVersion + "'s " + Str(ModeWords::Budget) + " (this rule takes " +
                                                      Str(_emitter->Cost - before) + ")");
    }

    void TimeArgument(const ModeTimeArgument& item) {
        auto& time = item.Value;
        if (auto literal = As<ModeLiteral>(time); literal && literal->Time && literal->Bits >= 1) return;
        if (auto name = As<ModeName>(time)) {
            auto param = _names.Find(name->Name);
            if (param && param->Kind == ModeNameKind::Param && param->Param && param->Param->Kind == ModeParamKind::Delay && !param->Param->Or &&
                param->Param->Least >= 1)
                return;
        }
        if (!time) NullReference();
        throw ModeCompileException(time->Line, item.Macro + " takes a time of at least one step (" + item.Macro + "(10s)) or a delay parameter");
    }

    void Subs(const std::vector<SubP>& subs) {
        for (auto& sub : library)
            _names.Declare(sub->Line, sub->Name, ModeDeclared{ModeNameKind::Sub, sub->Returns.value_or(ModeType::Int), -1, 0, nullptr, sub});
        if (int(subs.size()) > ModeWords::Subs)
            throw ModeCompileException(subs[size_t(ModeWords::Subs)]->Line, "a mode has at most " + Str(ModeWords::Subs) + " subs");
        for (auto& sub : subs)
            _names.Declare(sub->Line, sub->Name, ModeDeclared{ModeNameKind::Sub, sub->Returns.value_or(ModeType::Int), 0, 0, nullptr, sub});
        for (auto& sub : subs)
            ModeSubCalls::RefuseCycle(*sub, [&](const std::string& name) -> const ModeSubItem* {
                auto d = _names.Find(name);
                return d ? d->Sub.get() : nullptr;
            });
    }
};

}  // namespace

namespace ModeCompiler {

std::string Message(int line, const std::string& message) { return "line " + Str(line) + ": " + message; }

ModeCompilation Compile(const std::string& source, const ModeParser::LibraryItems& library) {
    ModeCompilation result;
    std::vector<std::string> warnings;
    try {
        int length = Length16(source);
        if (length > ModeWords::PackageBytes)
            throw ModeCompileException(1, "the file is " + Str(length) + " characters, past api " + ModeWords::ApiVersion + "'s " +
                                              Str(ModeWords::PackageBytes) + " bytes for a whole package");
        auto items = ModeParser::Parse(ModeLexer::Tokens(source, warnings), library.Macros);
        Build build(warnings, library.Subs);
        auto file = build.File(items, source);
        auto package = file.Mode->Write();
        if (int(package.size()) > ModeWords::PackageBytes)
            throw ModeCompileException(1, "the package is " + Str(int64_t(package.size())) + " bytes, past api " + ModeWords::ApiVersion + "'s " +
                                              Str(ModeWords::PackageBytes) + " (the source included)");
        auto hash = ModePackage::Hash(package);
        result.Package = package;
        result.Mode = file.Mode;
        result.Hash = hash;
        result.ShareCode = ModePackage::ShareCode(hash);
        result.Budget = file.Budget;
        result.Warnings = warnings;
        return result;
    } catch (const ModeCompileException& error) {
        ModeCompilation failed;
        failed.Errors.push_back(Message(error.Line, error.Message));
        failed.Warnings = warnings;
        return failed;
    }
}

ModeCompilation Compile(const std::string& source) { return Compile(source, ModeLibrary::Std()); }

ModeCompilation Compile(const std::string& source, const std::string& library) {
    auto items = ModeLibrary::Read(library);
    return Compile(source, items);
}

}  // namespace ModeCompiler

}  // namespace fzmode
