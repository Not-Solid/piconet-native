// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// read_dump: the C++ ModePackage.Read (src/read.cpp) on package files, printed as the C# oracle of tests/gate_read.sh
// prints it: "== FILE", then "refused TYPE: MESSAGE" or "ok" and every field of the package read, and its Write().
//   read_dump FILE... | read_dump --stdin-list < paths
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>

#include "read.h"

using namespace fzmode;

namespace {

std::string E(const std::string& t) {
    std::string o;
    for (char c : t) {
        if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '|') o += "\\|";
        else o += c;
    }
    return o;
}

std::string Hex(const std::vector<uint8_t>& b) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (uint8_t x : b) {
        s += d[x >> 4];
        s += d[x & 15];
    }
    return s;
}

const char* TypeName(ModeType t) {
    switch (t) {
    case ModeType::Int: return "Int";
    case ModeType::Real: return "Real";
    case ModeType::Bool: return "Bool";
    case ModeType::Seat: return "Seat";
    case ModeType::Seats: return "Seats";
    case ModeType::Vec: return "Vec";
    }
    return "?";
}
const char* ScopeName(ModeScope s) { return s == ModeScope::Global ? "Global" : s == ModeScope::Seat ? "Seat" : "Team"; }

// .NET's exception names
std::string FullName(const std::string& type) {
    if (type == "InvalidDataException") return "System.IO.InvalidDataException";
    if (type == "KeyNotFoundException") return "System.Collections.Generic.KeyNotFoundException";
    if (type == "DecoderFallbackException") return "System.Text.DecoderFallbackException";
    return "System." + type;
}

template <class T, class F>
std::string Joined(const std::vector<T>& v, const char* sep, F f) {
    std::string s;
    for (size_t i = 0; i < v.size(); i++) {
        if (i) s += sep;
        s += f(v[i]);
    }
    return s;
}

void One(const std::string& file) {
    std::cout << "== " << file << "\n";
    std::ifstream in(file, std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    ModePackage p;
    try {
        p = ReadPackage(bytes);
    } catch (const ModeInternalError& e) {
        std::cout << "refused " << FullName(e.Type) << ": " << E(e.Message) << "\n";
        return;
    }
    std::ostringstream o;
    o << "ok\napi " << p.Api << "\nname " << E(p.Name) << "\nbadge " << E(p.Badge) << "\nabout " << E(p.About) << "\n";
    o << "params " << p.Params.size() << "\n";
    for (auto& q : p.Params)
        o << "P " << E(q.Name) << "|" << E(q.Label) << "|" << int(q.Kind) << "|" << TypeName(q.Type) << "|" << q.Least << "|" << q.Most << "|"
          << q.Step << "|" << q.Default << "|" << q.Choices.size() << "|" << Joined(q.Choices, "|", E) << "|"
          << (q.Or ? E(*q.Or) : "-null-") << "|" << E(q.Unit) << "|" << E(q.Rule) << "\n";
    o << "setups " << p.Setups.size() << "\n";
    for (auto& s : p.Setups)
        o << "S " << EnumName(s.Id) << " " << s.Arguments.size() << " "
          << Joined(s.Arguments, " ", [](const ModeSetupValue& a) { return (a.FromParam ? "p" : "v") + std::to_string(a.Value); }) << "\n";
    o << "lobby " << p.LobbyWords.size() << "\n";
    auto ints = [](const std::vector<int>& v) { return Joined(v, " ", [](int x) { return std::to_string(x); }); };
    o << "globals " << ints(p.Globals) << "\nseatwords " << ints(p.SeatWords) << "\nteamwords " << ints(p.TeamWords) << "\n";
    o << "rules " << p.Rules.size() << "\n";
    for (auto& r : p.Rules)
        o << "R " << E(r.Label) << "|" << EnumName(r.Event) << "|" << r.Locals << "|" << r.When << "|" << r.While << "|" << r.Body << "\n";
    o << "board " << p.Board.size() << "\n";
    for (auto& b : p.Board)
        o << "B " << ScopeName(b.Scope) << "|" << TypeName(b.Type) << "|" << b.Word << "|" << E(b.Label) << "|" << b.Words.size() << "|"
          << Joined(b.Words, "|", E) << "\n";
    o << "code " << Hex(p.Code) << "\nsource " << E(p.Source) << "\n";
    try {
        o << "write " << Hex(p.Write()) << "\n";
    } catch (const ModeInternalError& e) {
        o << "write-exception " << FullName(e.Type) << ": " << E(e.Message) << "\n";
    }
    std::cout << o.str();
}

}  // namespace

int main(int argc, char** argv) {
    std::ios::sync_with_stdio(false);
    bool fromStdin = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--stdin-list") fromStdin = true;
        else One(a);
    }
    if (fromStdin) {
        std::string line;
        while (std::getline(std::cin, line))
            if (!line.empty()) One(line);
    }
    return 0;
}
