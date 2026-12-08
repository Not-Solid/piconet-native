// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModePackage.cs's match start: LapsFor, ValuesRefusal, Start, and ModeStart.ToJson (System.Text.Json, ControlProtocol.Json).
#include "terms.h"

namespace fzmode {

namespace {

ModeInternalError Argument(const std::string& message, const char* parameter) {
    return ModeInternalError("ArgumentException", message + " (Parameter '" + parameter + "')");
}

ModeInternalError OutOfRange() {
    return ModeInternalError("ArgumentOutOfRangeException",
                             "Index was out of range. Must be non-negative and less than the size of the collection. (Parameter 'index')");
}

template <class T>
const T& At(const std::vector<T>& list, int i) {
    if (i < 0 || size_t(i) >= list.size()) throw OutOfRange();
    return list[size_t(i)];
}

// A string as System.Text.Json's default encoder writes it: the two-character escapes it has, and \uXXXX (upper-case
// hex) for the controls, everything past ASCII and the HTML-sensitive " & ' + < > `.
std::string JsonText(const std::string& s) {
    std::string out = "\"";
    const char* hex = "0123456789ABCDEF";
    for (char16_t c : Utf16(s)) {
        switch (c) {
        case '\\': out += "\\\\"; continue;
        case '\n': out += "\\n"; continue;
        case '\r': out += "\\r"; continue;
        case '\t': out += "\\t"; continue;
        case '\b': out += "\\b"; continue;
        case '\f': out += "\\f"; continue;
        default: break;
        }
        bool escape = c < 0x20 || c > 0x7E || c == '"' || c == '&' || c == '\'' || c == '+' || c == '<' || c == '>' || c == '`';
        if (escape) {
            out += "\\u";
            out += hex[(c >> 12) & 15];
            out += hex[(c >> 8) & 15];
            out += hex[(c >> 4) & 15];
            out += hex[c & 15];
        } else {
            out += char(c);
        }
    }
    return out + "\"";
}

std::string JsonInts(const std::vector<int>& list) {
    std::string out = "[";
    for (size_t i = 0; i < list.size(); i++) {
        if (i) out += ",";
        out += Str(list[i]);
    }
    return out + "]";
}

}  // namespace

std::string Base64(const std::vector<uint8_t>& bytes) {
    static const char* abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < bytes.size(); i += 3) {
        uint32_t v = uint32_t(bytes[i]) << 16 | uint32_t(bytes[i + 1]) << 8 | bytes[i + 2];
        out += abc[v >> 18];
        out += abc[(v >> 12) & 63];
        out += abc[(v >> 6) & 63];
        out += abc[v & 63];
    }
    if (i + 1 == bytes.size()) {
        uint32_t v = uint32_t(bytes[i]) << 16;
        out += abc[v >> 18];
        out += abc[(v >> 12) & 63];
        out += "==";
    } else if (i + 2 == bytes.size()) {
        uint32_t v = uint32_t(bytes[i]) << 16 | uint32_t(bytes[i + 1]) << 8;
        out += abc[v >> 18];
        out += abc[(v >> 12) & 63];
        out += abc[(v >> 6) & 63];
        out += "=";
    }
    return out;
}

std::string ToJson(const ModeStart& start) {
    std::string out = "{\"package\":" + JsonText(start.Package) + ",\"hash\":" + JsonText(start.Hash) + ",\"api\":" + Str(start.Api) +
                      ",\"params\":" + JsonInts(start.Params);
    if (start.Teams) out += ",\"teams\":" + JsonInts(*start.Teams);
    return out + "}";
}

std::optional<int> LapsFor(const ModePackage& mode, int course, const std::optional<std::vector<int>>& values) {
    auto value = [&](const ModeSetupValue& v) -> int {
        if (!v.FromParam) return v.Value;
        if (values && v.Value < int(values->size())) return (*values)[size_t(v.Value)];
        return At(mode.Params, v.Value).Default;
    };
    for (auto& word : mode.Setups) {
        if (word.Id == ModeSetup::Laps) return value(At(word.Arguments, 0));
        if (word.Id == ModeSetup::LapsByCourse) {
            for (size_t i = 1; i + 1 < word.Arguments.size(); i += 2) {
                if (word.Arguments[i].Value == course) return word.Arguments[i + 1].Value;
            }
            return value(At(word.Arguments, 0));
        }
    }
    return std::nullopt;
}

std::optional<std::string> ValuesRefusal(const ModePackage& mode, const std::vector<int>& values) {
    if (values.size() != mode.Params.size())
        return "the mode has " + Str(int64_t(mode.Params.size())) + " settings, not " + Str(int64_t(values.size()));
    for (size_t i = 0; i < values.size(); i++) {
        if (!mode.Params[i].Fits(values[i])) return mode.Params[i].Label + ": that value is outside what the mode allows";
    }
    return std::nullopt;
}

ModeStart Start(const ModePackage& mode, const std::optional<std::vector<int>>& values, const std::optional<std::vector<int>>& teams) {
    if (teams) {
        bool bad = teams->size() > size_t(ModeWords::Seats);
        for (int t : *teams) bad = bad || t < 0 || t >= ModeWords::Teams;
        if (bad) throw Argument("a team is 0 to " + Str(ModeWords::Teams - 1) + ", at most one a seat", "teams");
    }
    auto package = mode.Write();
    if (values && values->size() > mode.Params.size())
        throw Argument("the mode has " + Str(int64_t(mode.Params.size())) + " parameters, not " + Str(int64_t(values->size())), "values");
    std::vector<int> chosen;
    for (size_t i = 0; i < mode.Params.size(); i++) chosen.push_back(values && i < values->size() ? (*values)[i] : mode.Params[i].Default);
    for (size_t i = 0; i < chosen.size(); i++) {
        if (!mode.Params[i].Holds(chosen[i])) throw Argument("the parameter " + mode.Params[i].Name + " is outside its range", "values");
    }
    return ModeStart{Base64(package), ModePackage::Hash(package), mode.Api, chosen, teams};
}

}  // namespace fzmode
