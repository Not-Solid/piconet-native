// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeLevels.cs: the api's levels, a file's rule set, and the first thing of a later one in a package.
#include "package.h"

namespace fzmode {
namespace ModeLevels {

std::string Version(int ruleSet) {
    for (auto& r : ModeWords::RuleSets)
        if (r.Number == ruleSet) return r.Version;
    return Str(ruleSet);
}

static std::optional<std::vector<int>> Parts(const std::string& version) {
    std::vector<std::string> parts;
    size_t start = 0;
    for (;;) {
        size_t dot = version.find('.', start);
        parts.push_back(version.substr(start, dot == std::string::npos ? std::string::npos : dot - start));
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    if (parts.size() != 3) return std::nullopt;
    std::vector<int> numbers(3, 0);
    for (size_t i = 0; i < 3; i++) {
        // int.TryParse(p, NumberStyles.None): digits only, within an int
        auto& p = parts[i];
        if (p.empty()) return std::nullopt;
        int64_t v = 0;
        for (char c : p) {
            if (c < '0' || c > '9') return std::nullopt;
            v = v * 10 + (c - '0');
            if (v > 2147483647) return std::nullopt;
        }
        numbers[i] = int(v);
    }
    return numbers;
}

static int Compare(const std::vector<int>& a, const std::vector<int>& b) {
    for (size_t i = 0; i < a.size() && i < b.size(); i++)
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return 0;
}

bool TryRuleSet(const std::string& api, int& ruleSet, std::string& refusal) {
    ruleSet = 0;
    refusal = "";
    auto& first = ModeWords::RuleSets[0];
    if (api.find('.') == std::string::npos) {
        if (api == "1") {
            ruleSet = first.Number;
            return true;
        }
        refusal = "api " + api + " is not a level: a mode file names the game version it was written for (api " + ModeWords::ApiVersion +
                  ";), and api 1 is " + first.Version;
        return false;
    }
    auto version = Parts(api);
    if (!version) {
        refusal = "api " + api + " is not a game version (api " + ModeWords::ApiVersion + ";)";
        return false;
    }
    if (Compare(*version, *Parts(ModeWords::ApiVersion)) > 0) {
        refusal = "api " + api + " is newer than this build, which knows up to api " + ModeWords::ApiVersion + ": update to use this file";
        return false;
    }
    if (Compare(*version, *Parts(first.Version)) < 0) {
        refusal = "api " + api + " is from before game modes: the first is api " + first.Version;
        return false;
    }
    const ModeWords::RuleSetRow* set = nullptr;
    for (auto& r : ModeWords::RuleSets)
        if (Compare(*Parts(r.Version), *version) <= 0) set = &r;
    auto& last = ModeWords::RuleSets.back();
    bool same = set->Number == last.Number && set->Version == last.Version;
    if (!same && Compare(*version, *Parts(set->Version)) != 0) {
        refusal = "api " + api + " is not a release this build knows: name api " + ModeWords::ApiVersion + ", or api " + first.Version + " (api 1)";
        return false;
    }
    ruleSet = set->Number;
    return true;
}

static const ModeWords::SetupRow& SetupOf(ModeSetup id) {
    for (auto& s : ModeWords::Setups)
        if (s.Id == id) return s;
    throw ModeInternalError("InvalidOperationException", "Sequence contains no matching element");
}

static bool Gives(const ModePackage& package, const ModeSetupValue& given, int value) {
    if (given.FromParam) {
        if (!(given.Value < int(package.Params.size()))) return false;
        auto& p = package.Params[size_t(given.Value)];
        return p.Least <= value && value <= p.Most;
    }
    return given.Value == value;
}

static std::string Said(ModeSetup word, int argument, int value) {
    auto& a = SetupOf(word).Args.at(size_t(argument));
    return a.Always && *a.Always == value ? "always" : Str(value);
}

template <class M, class K>
static std::optional<int> Get(const M& map, const K& key) {
    auto it = map.find(key);
    if (it == map.end()) return std::nullopt;
    return it->second;
}

std::optional<NewerWord> Newer(const ModePackage& package) {
    std::vector<std::pair<ModeSetup, const std::vector<ModeSetupValue>*>> words;
    for (auto& s : package.Setups) words.emplace_back(s.Id, &s.Arguments);
    for (auto& w : package.LobbyWords) words.emplace_back(w.Id, &w.Values);
    for (auto& [id, arguments] : words) {
        std::string name = id == ModeSetup::TagLooks ? "tag's size and range" : SetupOf(id).Name;
        auto since = Get(ModeWords::SetupsSince, id).value_or(1);
        if (since > package.Api && id != ModeSetup::SayTexts && id != ModeSetup::Pauses) {
            // (the C# then reads SetupsSince[id]: a word of rule set 1 in a package of rule set 0, which only a read
            // package can be, is a KeyNotFoundException)
            if (!Get(ModeWords::SetupsSince, id))
                throw ModeInternalError("KeyNotFoundException",
                                        std::string("The given key '") + EnumName(id) + "' was not present in the dictionary.");
            return NewerWord{name, since};
        }
        for (auto& [key, valueSince] : ModeWords::SetupValuesSince) {
            auto [wid, argument, value] = key;
            if (wid == id && valueSince > package.Api && argument < int(arguments->size()) &&
                Gives(package, (*arguments)[size_t(argument)], value))
                return NewerWord{name + " " + Said(id, argument, value), valueSince};
        }
    }
    for (auto& rule : package.Rules) {
        auto since = Get(ModeWords::EventsSince, rule.Event);
        if (since && *since > package.Api) {
            for (auto& e : ModeWords::Events)
                if (e.Id == rule.Event) return NewerWord{"the event " + e.Name, *since};
        }
    }
    for (auto& i : ModeCode::Decode(package.Code)) {
        std::string what;
        int since = 1;
        if (auto op = Get(ModeWords::OpsSince, i.Op)) {
            what = std::string("the operation ") + EnumName(i.Op);
            since = *op;
        } else if (i.Op == ModeOp::SeatRead && Get(ModeWords::SeatReadsSince, ModeSeatRead(uint8_t(i.Operands[0])))) {
            since = *Get(ModeWords::SeatReadsSince, ModeSeatRead(uint8_t(i.Operands[0])));
            for (auto& r : ModeWords::SeatReads)
                if (int64_t(r.Id) == i.Operands[0]) {
                    what = "seat." + r.Name;
                    break;
                }
        } else if (i.Op == ModeOp::RaceRead && Get(ModeWords::RaceReadsSince, ModeRaceRead(uint8_t(i.Operands[0])))) {
            since = *Get(ModeWords::RaceReadsSince, ModeRaceRead(uint8_t(i.Operands[0])));
            for (auto& r : ModeWords::RaceReads)
                if (int64_t(r.Id) == i.Operands[0]) {
                    what = "race." + r.Name;
                    break;
                }
        } else if (i.Op == ModeOp::Action && Get(ModeWords::ActionsSince, ModeAction(uint8_t(i.Operands[0])))) {
            since = *Get(ModeWords::ActionsSince, ModeAction(uint8_t(i.Operands[0])));
            for (auto& a : ModeWords::Actions)
                if (int64_t(a.Id) == i.Operands[0]) {
                    what = a.Name;
                    break;
                }
        }
        if (since > package.Api) return NewerWord{what, since};
    }
    return std::nullopt;
}

}  // namespace ModeLevels
}  // namespace fzmode
