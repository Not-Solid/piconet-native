// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeTerms.cs (ModeTerms, ModeTeams) and ModeMachines.cs's Of.
#include <algorithm>

#include "terms.h"

namespace fzmode {

namespace {

ModeInternalError OutOfRange() {
    return ModeInternalError("ArgumentOutOfRangeException",
                             "Index was out of range. Must be non-negative and less than the size of the collection. (Parameter 'index')");
}

template <class T>
const T& At(const std::vector<T>& list, int i) {
    if (i < 0 || size_t(i) >= list.size()) throw OutOfRange();
    return list[size_t(i)];
}

const ModeArgument& SetupArgument(ModeSetup id) {
    for (auto& s : ModeWords::Setups)
        if (s.Id == id) return s.Args.at(0);
    throw ModeInternalError("InvalidOperationException", "Sequence contains no matching element");
}

// Math.Clamp's refusal of a range upside down
int Clamp(int value, int min, int max) {
    if (min > max) throw ModeInternalError("ArgumentException", "'" + Str(min) + "' cannot be greater than " + Str(max) + ".");
    return value < min ? min : value > max ? max : value;
}

}  // namespace

const char* EnumName(CpuFillMode v) {
    switch (v) {
    case CpuFillMode::Vote: return "Vote";
    case CpuFillMode::Always: return "Always";
    case CpuFillMode::Never: return "Never";
    }
    return nullptr;
}

const char* EnumName(ModeMachineWay v) {
    switch (v) {
    case ModeMachineWay::Fixed: return "Fixed";
    case ModeMachineWay::Random: return "Random";
    case ModeMachineWay::RandomEach: return "RandomEach";
    case ModeMachineWay::BySeat: return "BySeat";
    case ModeMachineWay::ByTeam: return "ByTeam";
    case ModeMachineWay::ByPlace: return "ByPlace";
    }
    return nullptr;
}

// ---- ModeMachines ----

std::vector<std::optional<int>> ModeMachines::Of(const ModeMachineRule& rule, int seats, const std::optional<std::vector<int>>& teams,
                                                 const std::optional<std::vector<std::optional<int>>>& places,
                                                 const std::vector<int>& allowed, const std::function<int(int)>& draw) {
    if (allowed.empty()) throw ModeInternalError("ArgumentException", "a draw needs a machine to draw from (Parameter 'allowed')");
    auto pick = [&]() -> int { return At(allowed, draw(int(allowed.size()))); };
    auto entry = [&](std::optional<int> at) -> std::optional<int> {
        if (!at || *at < 0 || *at >= int(rule.Entries.size())) return std::nullopt;
        int e = rule.Entries[size_t(*at)];
        if (e == Own) return std::nullopt;
        if (e == Random) return pick();
        return e;
    };
    std::optional<int> one;
    if (rule.Way == ModeMachineWay::Fixed) one = At(rule.Entries, 0);
    else if (rule.Way == ModeMachineWay::Random) one = pick();
    if (seats < 0) throw ModeInternalError("OverflowException", "Arithmetic operation resulted in an overflow.");
    std::vector<std::optional<int>> machines(static_cast<size_t>(seats));
    for (int s = 0; s < seats; s++) {
        switch (rule.Way) {
        case ModeMachineWay::Fixed:
        case ModeMachineWay::Random: machines[size_t(s)] = one; break;
        case ModeMachineWay::RandomEach: machines[size_t(s)] = pick(); break;
        case ModeMachineWay::BySeat: machines[size_t(s)] = entry(s); break;
        case ModeMachineWay::ByTeam: machines[size_t(s)] = entry(teams && s < int(teams->size()) ? (*teams)[size_t(s)] : s); break;
        case ModeMachineWay::ByPlace:
            machines[size_t(s)] = entry(places && s < int(places->size()) ? (*places)[size_t(s)] : std::nullopt);
            break;
        }
    }
    return machines;
}

// ---- ModeTerms ----

std::optional<int> ModeTerms::Laps(int course) const {
    if (LapsAll) return LapsAll;
    auto row = LapsTable.find(course);
    if (row != LapsTable.end()) return row->second;
    if (LapsElse) return LapsElse;
    return GameLaps;
}

ModeTerms ModeTerms::Of(const ModePackage& mode, const std::optional<std::vector<int>>& parameters) {
    static const int MineRegenOn = SetupArgument(ModeSetup::MineRegen).On.value();
    static const int CpusAlwaysValue = SetupArgument(ModeSetup::Cpus).Always.value();
    auto cell = [&](const ModeSetupValue& v) -> int {
        if (!v.FromParam) return v.Value;
        if (parameters) return At(*parameters, v.Value);
        return At(mode.Params, v.Value).Default;
    };
    auto unset = [&](const ModeSetupValue& v) { return v.FromParam && At(mode.Params, v.Value).StatesNothing(cell(v)); };
    auto optional = [&](const std::vector<ModeSetupValue>& values) {
        for (auto& v : values)
            if (v.FromParam && At(mode.Params, v.Value).Or) return true;
        return false;
    };
    struct Word {
        ModeSetup Id;
        const std::vector<ModeSetupValue>* Values;
        std::optional<std::string> Text;
    };
    std::vector<Word> all;
    for (auto& w : mode.Setups) all.push_back({w.Id, &w.Arguments, std::nullopt});
    for (auto& w : mode.LobbyWords) all.push_back({w.Id, &w.Values, w.Text});
    // .Where(no value unset), then .OrderBy(optional): LINQ runs the filter as the sort reads its source, then the keys
    std::vector<Word> words;
    for (auto& w : all) {
        bool any = false;
        for (auto& v : *w.Values)
            if (unset(v)) {
                any = true;
                break;
            }
        if (!any) words.push_back(w);
    }
    std::vector<std::pair<bool, size_t>> keys;
    for (size_t i = 0; i < words.size(); i++) keys.emplace_back(optional(*words[i].Values), i);
    std::stable_sort(keys.begin(), keys.end(), [](auto& a, auto& b) { return a.first < b.first; });

    ModeTerms terms;
    auto list = [&](const std::vector<ModeSetupValue>& a, bool order) {
        std::vector<int> out;
        for (auto& v : a) out.push_back(cell(v));
        if (order) std::stable_sort(out.begin(), out.end());
        return out;
    };
    for (auto& [_, index] : keys) {
        const Word& w = words[index];
        const auto& a = *w.Values;
        switch (w.Id) {
        case ModeSetup::Cpus: {
            int c0 = cell(At(a, 0));
            terms.CpusAllowed = c0 != 0;
            terms.CpusAlways = cell(At(a, 0)) == CpusAlwaysValue;
            break;
        }
        case ModeSetup::Solo: terms.Solo = cell(At(a, 0)) != 0; break;
        case ModeSetup::Laps: terms.LapsAll = cell(At(a, 0)); break;
        case ModeSetup::LapsByCourse: {
            int lapsElse = cell(At(a, 0));
            std::map<int, int> table;
            for (int i = 0; i < (int(a.size()) - 1) / 2; i++) {
                int key = At(a, 1 + 2 * i).Value;
                if (table.count(key))
                    throw ModeInternalError("ArgumentException", "An item with the same key has already been added. Key: " + Str(key));
                table[key] = At(a, 2 + 2 * i).Value;
            }
            terms.LapsElse = lapsElse;
            terms.LapsTable = table;
            break;
        }
        case ModeSetup::CpuLevel: terms.CpuLevel = cell(At(a, 0)); break;
        case ModeSetup::FinishLimit: terms.FinishLimit = cell(At(a, 0)); break;
        case ModeSetup::MineRegen: terms.MinesRespawn = cell(At(a, 0)) == 1 ? MineRegenOn : cell(At(a, 0)); break;
        case ModeSetup::Boost:
            if (cell(At(a, 0)) == 0) terms.BoostStart = false;
            break;
        case ModeSetup::Course: terms.Course = cell(At(a, 0)); break;
        case ModeSetup::CoursesAll: terms.Courses = std::vector<int>(); break;
        case ModeSetup::Courses: terms.Courses = list(a, true); break;
        case ModeSetup::Racers: {
            int least = cell(At(a, 0));
            terms.Racers = Range{least, cell(At(a, 1))};
            break;
        }
        case ModeSetup::MachinesAll: terms.Machines = std::vector<int>(); break;
        case ModeSetup::Machines: terms.Machines = list(a, true); break;
        case ModeSetup::Customs: terms.CustomsOff = cell(At(a, 0)) == 0; break;
        case ModeSetup::Machine: terms.MachineRule = ModeMachineRule{ModeMachineWay::Fixed, {cell(At(a, 0))}}; break;
        case ModeSetup::MachineRandom: terms.MachineRule = ModeMachineRule{ModeMachineWay::Random, {}}; break;
        case ModeSetup::MachineRandomEach: terms.MachineRule = ModeMachineRule{ModeMachineWay::RandomEach, {}}; break;
        case ModeSetup::MachineBySeat: terms.MachineRule = ModeMachineRule{ModeMachineWay::BySeat, list(a, false)}; break;
        case ModeSetup::MachineByTeam: terms.MachineRule = ModeMachineRule{ModeMachineWay::ByTeam, list(a, false)}; break;
        case ModeSetup::MachineByPlace: terms.MachineRule = ModeMachineRule{ModeMachineWay::ByPlace, list(a, false)}; break;
        case ModeSetup::MachineSetting: {
            int low = cell(At(a, 0));
            terms.Setting = SettingRange{low, cell(At(a, 1))};
            break;
        }
        case ModeSetup::Stats:
            if (!w.Text && a.size() == 1 && a[0].FromParam) {
                const auto& chosen = a[0];
                const auto& choices = At(mode.Params, chosen.Value).Choices;
                int c = cell(chosen);
                if (c < 0 || size_t(c) >= choices.size()) throw OutOfRange();  // (a List's indexer)
                const std::string& choice = choices[size_t(c)];
                if (choice == "stock") {
                    terms.Pack = std::string();
                    terms.PackFromFile = false;
                } else if (choice == "file") {
                    terms.Pack = std::nullopt;
                    terms.PackFromFile = true;
                } else {
                    terms.Pack = choice;
                    terms.PackFromFile = false;
                }
                terms.PackParam = chosen.Value;
            } else {
                terms.Pack = w.Text;
                terms.PackStated = true;
            }
            break;
        case ModeSetup::StatsStock:
            terms.Pack = std::string();
            terms.PackStated = true;
            break;
        case ModeSetup::MixedPacks: terms.MixedPacks = cell(At(a, 0)) != 0; break;
        case ModeSetup::BoostStart: terms.BoostStart = cell(At(a, 0)) != 0; break;
        case ModeSetup::Teams: {
            int least = cell(At(a, 0));
            terms.Teams = Range{least, cell(At(a, 1))};
            break;
        }
        default: break;  // (the game's alone)
        }
    }
    return terms;
}

std::vector<std::pair<std::string, int>> ModeTerms::Rules() const {
    std::vector<std::pair<std::string, int>> rules;
    auto set = [&](const std::string& key, int value) {
        for (auto& kv : rules)
            if (kv.first == key) {
                kv.second = value;
                return;
            }
        rules.emplace_back(key, value);
    };
    set("finish-limit", FinishLimit);
    set("cpu-fill", int(CpuFill()));
    set("laps", LapsAll ? *LapsAll : !LapsElse ? GameLaps : LapsByCourse);
    set("cpu-level", CpuLevel.value_or(GameCpuLevel));
    set("boost-start", BoostStart == true ? 1 : 0);
    set("mine-regen", MinesRespawn.value_or(0));
    if (Course) {
        set("course-select", int(CourseSelectMode::Fixed));
        set(LobbyRules::FixedCourseKey, *Course);
    }
    if (Racers) set("racers", Racers->Most);
    SettingRange range = Setting.value_or(SettingRange::Free());
    set("machine-setting", range.Low);
    set(LobbyRules::SettingHighKey, range.High);
    set("mixed-packs", MixedPacks == true ? 1 : 0);
    return rules;
}

int ModeTerms::TeamCount(int lobbyTeams) const {
    if (Teams) return lobbyTeams == 0 ? Teams->Most : Clamp(lobbyTeams, Teams->Least, Teams->Most);
    return lobbyTeams;
}

std::optional<std::string> ModeTerms::Refusal(int racers, int teamsHeld) const {
    if (Solo) return std::string("This mode is raced alone, from Play's Practice.");
    if (Racers && racers < Racers->Least) return "This mode needs at least " + Str(Racers->Least) + " racers.";
    if (Teams && teamsHeld < Teams->Least) return "This mode needs racers on at least " + Str(Teams->Least) + " teams.";
    return std::nullopt;
}

// ---- ModeTeams ----

std::string ModeTeams::Word(int team) { return "Team " + Str(int64_t(team) + 1 > 0x7FFFFFFF ? int(uint32_t(team) + 1u) : team + 1); }
std::string ModeTeams::Said(const std::optional<std::vector<int>>& teams, int seat) {
    if (!teams) return "";
    return Word(seat < int(teams->size()) ? (*teams)[size_t(seat)] : seat);
}
int ModeTeams::Kept(int value) { return value <= 0 ? 0 : Clamp(value, Least, Most); }
std::optional<std::vector<int>> ModeTeams::Assign(const std::vector<std::optional<int>>& chosen, int teams) {
    if (teams == 0) return std::nullopt;
    if (teams < 0) throw ModeInternalError("OverflowException", "Arithmetic operation resulted in an overflow.");
    std::vector<int> size(size_t(teams), 0);
    std::vector<int> seats;
    for (auto& c : chosen) seats.push_back(c && *c >= 0 && *c < teams ? *c : -1);
    for (int t : seats)
        if (t >= 0) size[size_t(t)]++;
    for (auto& s : seats) {
        if (s < 0) {
            int least = *std::min_element(size.begin(), size.end());
            s = int(std::find(size.begin(), size.end(), least) - size.begin());
            size[size_t(s)]++;
        }
    }
    return seats;
}

}  // namespace fzmode
