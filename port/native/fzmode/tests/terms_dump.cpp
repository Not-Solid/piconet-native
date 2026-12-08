// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// terms_dump: the match start and the terms of each mode file, as the C# reference prints them (the gate's
// tests/gate_terms.sh compares the two): LapsFor, and over a spread of parameter and team vectors ValuesRefusal,
// Start().ToJson(), ModeTerms.Of() in full, LapsFor with the values, ModeMachines.Of over a spread; first a block
// "== machines-spread".   terms_dump FILE... | terms_dump --stdin-list < paths
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

#include "compiler.h"
#include "terms.h"

using namespace fzmode;

namespace {

std::string out;
void Line(const std::string& s) {
    out += s;
    out += '\n';
    if (out.size() > (1u << 16)) {
        std::fwrite(out.data(), 1, out.size(), stdout);
        out.clear();
    }
}

std::string Esc(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c == '\\') r += "\\\\";
        else if (c == '\n') r += "\\n";
        else if (c == '\r') r += "\\r";
        else r += c;
    }
    return r;
}
std::string N(std::optional<int> v) { return v ? Str(*v) : "null"; }
std::string B(std::optional<bool> v) { return v ? (*v ? "true" : "false") : "null"; }
std::string L(const std::optional<std::vector<int>>& v) {
    if (!v) return "null";
    std::string s = "[";
    for (size_t i = 0; i < v->size(); i++) s += (i ? "," : "") + Str((*v)[i]);
    return s + "]";
}
std::string LN(const std::optional<std::vector<std::optional<int>>>& v) {
    if (!v) return "null";
    std::string s = "[";
    for (size_t i = 0; i < v->size(); i++) s += (i ? "," : "") + N((*v)[i]);
    return s + "]";
}
std::string S(const std::optional<std::string>& s) { return s ? "\"" + Esc(*s) + "\"" : "null"; }
std::string Ex(const ModeInternalError& e) { return "exception " + e.Type + ": " + Esc(e.Message); }

uint32_t Next(uint32_t& s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

void Machines(const std::string& head, const ModeMachineRule& rule) {
    std::vector<int> teamsList;
    std::vector<std::optional<int>> placesList;
    for (int i = 0; i < 30; i++) {
        teamsList.push_back(i % 3);
        placesList.push_back(i % 4 == 3 ? std::nullopt : std::optional<int>((i * 5) % 7));
    }
    std::vector<int> allowedAll;
    for (int i = 0; i < 41; i++) allowedAll.push_back(i);
    std::vector<std::optional<std::vector<int>>> teamsSet = {std::nullopt, teamsList, std::vector<int>{1}};
    std::vector<std::optional<std::vector<std::optional<int>>>> placesSet = {std::nullopt, placesList};
    std::vector<std::vector<int>> allowedSet = {allowedAll, {7}, {}};
    for (int seats : {0, 3, 30})
        for (auto& teams : teamsSet)
            for (auto& places : placesSet)
                for (auto& allowed : allowedSet) {
                    int k = 0;
                    auto draw = [&k](int n) { return (k++ * 7 + 3) % n; };
                    std::string line;
                    try {
                        line = LN(ModeMachines::Of(rule, seats, teams, places, allowed, draw));
                    } catch (const ModeInternalError& e) {
                        line = Ex(e);
                    }
                    Line(head + " seats " + Str(seats) + " teams " + L(teams) + " places " + LN(places) + " allowed " +
                         Str(int64_t(allowed.size())) + ": " + line);
                }
}

std::string RangeText(const std::optional<ModeTerms::Range>& r) { return r ? N(r->Least) + "-" + N(r->Most) : "null"; }

void Terms(const std::string& head, const ModePackage& mode, const std::optional<std::vector<int>>& values) {
    ModeTerms t;
    try {
        t = ModeTerms::Of(mode, values);
    } catch (const ModeInternalError& e) {
        Line(head + " terms " + Ex(e));
        return;
    }
    Line(head + " terms solo " + B(t.Solo) + " cpusAllowed " + B(t.CpusAllowed) + " cpusAlways " + B(t.CpusAlways) + " cpuFill " +
         EnumName(t.CpuFill()) + " cpuLevel " + N(t.CpuLevel) + " boostStart " + B(t.BoostStart) + " finishLimit " + N(t.FinishLimit) +
         " minesRespawn " + N(t.MinesRespawn));
    Line(head + " terms course " + N(t.Course) + " courses " + L(t.Courses) + " racers " + RangeText(t.Racers) + " machines " +
         L(t.Machines) + " customsOff " + B(t.CustomsOff) + " machineRule " +
         (t.MachineRule ? std::string(EnumName(t.MachineRule->Way)) + " " + L(t.MachineRule->Entries) : "null") + " setting " +
         (t.Setting ? N(t.Setting->Low) + "-" + N(t.Setting->High) : "null"));
    Line(head + " terms pack " + S(t.Pack) + " mixedPacks " + B(t.MixedPacks) + " teams " + RangeText(t.Teams) + " packFromFile " +
         B(t.PackFromFile) + " packParam " + N(t.PackParam));
    std::string laps;
    for (int c = 0; c <= 50; c++) laps += (c ? "," : "") + N(t.Laps(c));
    Line(head + " terms laps " + laps);
    try {
        std::string rules;
        bool first = true;
        for (auto& [k, v] : t.Rules()) {
            rules += (first ? "" : " ") + k + "=" + N(v);
            first = false;
        }
        Line(head + " terms rules " + rules);
    } catch (const ModeInternalError& e) {
        Line(head + " terms rules " + Ex(e));
    }
    std::string counts;
    bool first = true;
    for (int lobby : {0, 1, 2, 3, 4, 5, 6, 30, 31}) {
        std::string one;
        try {
            one = N(t.TeamCount(lobby));
        } catch (const ModeInternalError& e) {
            one = Ex(e);
        }
        counts += (first ? "" : ",") + one;
        first = false;
    }
    Line(head + " terms teamcount " + counts);
    for (int racers : {0, 1, 2, 3, 8, 30})
        for (int held : {0, 1, 2, 3, 30})
            if (auto why = t.Refusal(racers, held)) Line(head + " terms refusal " + Str(racers) + " " + Str(held) + " " + Esc(*why));
    if (t.MachineRule) Machines(head + " terms machinesOf", *t.MachineRule);
}

bool ReadAll(const std::string& path, std::string& text) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    text = ss.str();
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    text = Utf8(Utf16(text));
    return true;
}

void One(const std::string& file) {
    Line("== " + file);
    std::string text;
    if (!ReadAll(file, text)) {
        Line("exception FileNotFoundException: " + file);
        return;
    }
    ModeCompilation c;
    try {
        c = ModeCompiler::Compile(text);
    } catch (const ModeInternalError& e) {
        Line(Ex(e));
        return;
    }
    if (!c.Mode) {
        Line("no package");
        return;
    }
    const ModePackage& mode = *c.Mode;
    const auto& p = mode.Params;
    Line("params " + Str(int64_t(p.size())));
    std::vector<std::pair<std::string, std::optional<std::vector<int>>>> vectors;
    std::vector<int> defaults;
    for (auto& x : p) defaults.push_back(x.Default);
    vectors.emplace_back("null", std::nullopt);
    vectors.emplace_back("defaults", defaults);
    if (!p.empty()) {
        std::vector<int> least, top, most;
        for (auto& x : p) {
            least.push_back(x.Least);
            top.push_back(x.Top());
            most.push_back(x.Most);
        }
        vectors.emplace_back("least", least);
        vectors.emplace_back("top", top);
        vectors.emplace_back("most", most);
        for (size_t i = 0; i < p.size(); i++) {
            if (auto unset = p[i].Unset()) {
                auto v = defaults;
                v[i] = *unset;
                vectors.emplace_back("unset" + Str(int64_t(i)), v);
            }
        }
        for (uint32_t k = 0; k < 3; k++) {
            uint32_t s = 0x9E3779B9u ^ (k + 1) * 2654435761u;
            std::vector<int> v;
            for (auto& x : p) {
                uint32_t r = Next(s);
                if (x.Type == ModeType::Real) {
                    switch (r % 4) {
                    case 0: v.push_back(x.Least); break;
                    case 1: v.push_back(x.Default); break;
                    case 2: v.push_back(x.Top()); break;
                    default: v.push_back(x.Most); break;
                    }
                } else {
                    int64_t step = std::max(x.Step, 1);
                    int64_t count = (int64_t(x.Top()) - x.Least) / step;
                    v.push_back(count < 0 ? x.Least : int(uint32_t(uint64_t(x.Least + step * int64_t(uint64_t(r) % uint64_t(count + 1))))));
                }
            }
            vectors.emplace_back("random" + Str(k), v);
        }
        auto outside = defaults;
        outside[0] = int(uint32_t(p[0].Most) + 1u);
        vectors.emplace_back("outside", outside);
        vectors.emplace_back("short", std::vector<int>(defaults.begin(), defaults.end() - 1));
    }
    auto longer = defaults;
    longer.push_back(0);
    vectors.emplace_back("long", longer);
    std::string lapsfor;
    for (int course = 0; course <= 50; course++) lapsfor += (course ? "," : "") + N(LapsFor(mode, course));
    Line("lapsfor " + lapsfor);
    std::vector<int> thirty, over(31, 0);
    for (int i = 0; i < 30; i++) thirty.push_back(i % 29);
    std::vector<std::pair<std::string, std::optional<std::vector<int>>>> teamVectors = {
        {"none", std::nullopt}, {"pairs", std::vector<int>{0, 1, 0, 1}}, {"empty", std::vector<int>{}}, {"thirty", thirty},
        {"bad", std::vector<int>{30}}, {"over", over}, {"negative", std::vector<int>{-1}},
    };
    for (auto& [name, values] : vectors) {
        std::string head = "v " + name + " " + L(values);
        Line(head + " refusal " + (values ? S(ValuesRefusal(mode, *values)) : std::string("-")));
        size_t teamsTaken = name == "defaults" ? teamVectors.size() : 1;
        for (size_t ti = 0; ti < teamsTaken; ti++) {
            std::string start;
            try {
                start = ToJson(Start(mode, values, teamVectors[ti].second));
            } catch (const ModeInternalError& e) {
                start = Ex(e);
            }
            Line(head + " start " + teamVectors[ti].first + " " + start);
        }
        std::string laps;
        for (int course = 0; course <= 50; course++) {
            std::string one;
            bool stop = false;
            try {
                one = N(LapsFor(mode, course, values));
            } catch (const ModeInternalError& e) {
                one = Ex(e);
                stop = true;
            }
            laps += (course ? "," : "") + one;
            if (stop) break;
        }
        Line(head + " lapsfor " + laps);
        Terms(head, mode, values);
    }
}

}  // namespace

int main(int argc, char** argv) {
    bool fromStdin = false;
    std::vector<std::string> files;
    for (int i = 1; i < argc; i++) {
        if (std::string(argv[i]) == "--stdin-list") fromStdin = true;
        else files.push_back(argv[i]);
    }
    Line("== machines-spread");
    const ModeMachineWay ways[] = {ModeMachineWay::Fixed, ModeMachineWay::Random, ModeMachineWay::RandomEach,
                                   ModeMachineWay::BySeat, ModeMachineWay::ByTeam, ModeMachineWay::ByPlace};
    const std::vector<std::vector<int>> entrySets = {{5}, {ModeMachines::Own, ModeMachines::Random, 5, 40, 12}, {ModeMachines::Random}, {3, ModeMachines::Own}};
    for (auto way : ways)
        for (auto& entries : entrySets) Machines(std::string("machines ") + EnumName(way) + " " + L(entries), ModeMachineRule{way, entries});
    for (auto& f : files) One(f);
    if (fromStdin) {
        std::string line;
        while (std::getline(std::cin, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) One(line);
        }
    }
    std::fwrite(out.data(), 1, out.size(), stdout);
    return 0;
}
