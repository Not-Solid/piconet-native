// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModePackage.cs: the package written, its hash and share code; the results title, stats page, tag and say helpers.
#include "package.h"

#include "operators.h"
#include "sha256.h"

namespace fzmode {

// ---- ModeResultsTitle ----
namespace ModeResultsTitle {

std::optional<std::string> Refusal(const std::string& title, const std::string& word) {
    auto t = Utf16(title);
    if (int(t.size()) > ModeWords::ResultsTitle) {
        return word + " is at most " + Str(ModeWords::ResultsTitle) + " characters: \"" + title + "\" has " + Str(int64_t(t.size()));
    }
    for (char16_t c : t) {
        if (!(c >= 'A' && c <= 'Z') && c != ' ') {
            if (c == 0) break;  // (FirstOrDefault's '\0' reads as none)
            return word + ": the game's font 0x1D draws A to Z and the space, not '" + Utf8(std::u16string(1, c)) + "'";
        }
    }
    if (TrimSpaces(title).size() != title.size() || t.empty())
        return word + " needs a title, with no space at either end: the game centres the whole string";
    return std::nullopt;
}

std::vector<ModeSetupValue> Cells(const std::string& title) {
    std::vector<ModeSetupValue> out;
    for (char16_t c : Utf16(title)) out.push_back({false, int(c)});
    return out;
}

}  // namespace ModeResultsTitle

// ---- ModeStatsPage ----
namespace ModeStatsPage {
bool Uses(ModeAction action) {
    return (action >= ModeAction::SeatStatDriftRotationResistance && action <= ModeAction::SeatStatGripWindow) ||
           action == ModeAction::SeatStatBoostEnergy;
}
}  // namespace ModeStatsPage

// ---- ModeTagTexts ----
namespace ModeTagTexts {

std::optional<std::string> Refusal(const std::string& text) {
    auto t = Utf16(text);
    if (int(t.size()) > ModeWords::TagText) {
        return "tag: a text is at most " + Str(ModeWords::TagText) + " characters: \"" + text + "\" has " + Str(int64_t(t.size()));
    }
    for (char16_t c : t) {
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '.' || c == '-')) {
            if (c == 0) break;
            return "tag: the game's font 5 draws A to Z, 0 to 9, the space, . and -, not '" + Utf8(std::u16string(1, c)) + "'";
        }
    }
    if (TrimSpaces(text).size() != text.size() || t.empty())
        return std::string("tag needs a text, with no space at either end: the tag is centred over the machine");
    return std::nullopt;
}

std::vector<ModeSetupValue> Cells(const std::vector<std::string>& texts) {
    std::vector<ModeSetupValue> out;
    for (size_t i = 0; i < texts.size(); i++) {
        if (i) out.push_back({false, 0});
        for (char16_t c : Utf16(texts[i])) out.push_back({false, int(c)});
    }
    return out;
}

}  // namespace ModeTagTexts

// ---- ModeTagLooks ----
namespace ModeTagLooks {

std::optional<std::string> Refusal(const ModeTagLookValues& look) {
    if (!(look.Range >= LeastRange && look.Range <= MostRange)) {
        return "tag's range is " + NetFloat(LeastRange) + " to " + NetFloat(MostRange) + " m: " + NetFloat(look.Range) + " m is not";
    }
    if (!(look.SizeMin >= LeastSize && look.SizeMin <= MostSize && look.SizeMax >= LeastSize && look.SizeMax <= MostSize)) {
        return "tag's size is " + NetFloat(LeastSize) + " to " + NetFloat(MostSize) + ", a player's name tag at its largest being 1: size " +
               NetFloat(look.SizeMin) + " " + NetFloat(look.SizeMax) + " is not";
    }
    if (look.SizeMin > look.SizeMax)
        return "tag's least size is above its largest: size " + NetFloat(look.SizeMin) + " " + NetFloat(look.SizeMax);
    return std::nullopt;
}

std::vector<ModeSetupValue> Cells(const std::vector<ModeTagLookValues>& looks) {
    std::vector<ModeSetupValue> out;
    for (auto& l : looks) {
        out.push_back({false, ModeOperators::Cell(l.Range)});
        out.push_back({false, ModeOperators::Cell(l.SizeMin)});
        out.push_back({false, ModeOperators::Cell(l.SizeMax)});
    }
    return out;
}

}  // namespace ModeTagLooks

// ---- ModeSayTexts ----
namespace ModeSayTexts {

std::optional<std::string> Refusal(const std::string& text) {
    // (the text is UTF-8 already: its bytes are Encoding.UTF8's)
    if (int(text.size()) > ModeWords::SayText) {
        return "say: a text is at most " + Str(ModeWords::SayText) + " bytes of UTF-8: \"" + text + "\" has " + Str(int64_t(text.size()));
    }
    auto t = Utf16(text);
    for (size_t i = 0; i < t.size(); i++) {
        char16_t c = t[i];
        // Rune.IsControl: Cc, U+0000..U+001F and U+007F..U+009F (a surrogate is no control)
        if (c <= 0x1F || (c >= 0x7F && c <= 0x9F)) return std::string("say: a text has no control characters (the panel breaks its own lines)");
    }
    if (TrimWhite(text).size() != text.size() || t.empty()) return std::string("say needs a text, with no space at either end");
    return std::nullopt;
}

std::vector<ModeSetupWord> Words(const std::vector<std::string>& texts) {
    std::vector<ModeSetupWord> out;
    for (auto& t : texts) {
        ModeSetupWord w{ModeSetup::SayTexts, {}};
        for (unsigned char b : t) w.Arguments.push_back({false, int(b)});
        out.push_back(std::move(w));
    }
    return out;
}

}  // namespace ModeSayTexts

// ---- ModePackage ----
std::vector<uint8_t> ModePackage::Write() const {
    ModeBytes w;
    w.Bytes(reinterpret_cast<const uint8_t*>("FZMP"), 4);
    w.U16(Format);
    w.U16(Api);
    w.Section("HEAD", [&](ModeBytes& s) {
        s.Text(Name);
        s.Text(Badge);
        s.Text(About);
    });
    w.Section("PARM", [&](ModeBytes& s) {
        s.U16(int(Params.size()));
        for (auto& p : Params) {
            s.Text(p.Name);
            s.Text(p.Label);
            s.U8(int(p.Kind) | (p.Or ? ModeParam::OptionalBit : 0));
            s.U8(p.Type == ModeType::Real ? 1 : 0);
            s.I32(p.Least);
            s.I32(p.Most);
            s.I32(p.Step);
            s.I32(p.Default);
            std::vector<std::string> choices = p.Choices;
            if (p.Or) choices.push_back(*p.Or);
            s.U16(int(choices.size()));
            for (auto& choice : choices) s.Text(choice);
        }
    });
    w.Section("SETP", [&](ModeBytes& s) {
        s.U16(int(Setups.size()));
        for (auto& word : Setups) {
            s.U8(int(word.Id));
            s.U8(int(word.Arguments.size()));
            for (auto& argument : word.Arguments) {
                s.U8(argument.FromParam ? 1 : 0);
                s.I32(argument.Value);
            }
        }
    });
    w.Section("VARS", [&](ModeBytes& s) {
        s.U16(int(Globals.size()));
        s.U16(int(SeatWords.size()));
        for (int v : Globals) s.I32(v);
        for (int v : SeatWords) s.I32(v);
        if (!TeamWords.empty()) {
            s.U16(int(TeamWords.size()));
            for (int v : TeamWords) s.I32(v);
        }
    });
    w.Section("RULE", [&](ModeBytes& s) {
        s.U16(int(Rules.size()));
        for (auto& rule : Rules) {
            s.Text(rule.Label);
            s.U8(int(rule.Event));
            s.U8(0);
            s.U16(rule.Locals);
            s.U32(rule.When);
            s.U32(rule.While);
            s.U32(rule.Body);
        }
    });
    w.Section("CODE", [&](ModeBytes& s) { s.Bytes(Code); });
    w.Section("SRC ", [&](ModeBytes& s) { s.Bytes(reinterpret_cast<const uint8_t*>(Source.data()), Source.size()); });
    if (!Board.empty()) {
        w.Section("BORD", [&](ModeBytes& s) {
            s.U16(int(Board.size()));
            for (auto& line : Board) {
                s.U8(int(line.Scope));
                s.U8(int(line.Type));
                s.U16(line.Word);
                s.Text(line.Label);
                s.U8(int(line.Words.size()));
                for (auto& word : line.Words) s.Text(word);
            }
        });
    }
    return w.ToArray();
}

std::string ModePackage::Hash(const std::vector<uint8_t>& package) {
    auto digest = Sha256(package.data(), package.size());
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (uint8_t b : digest) {
        out += hex[b >> 4];
        out += hex[b & 15];
    }
    return out;
}

std::string ModePackage::ShareCode(const std::string& hash) {
    static const char* Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    auto nibble = [](char c) { return c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0'; };
    int64_t bits = 0;
    for (int i = 0; i < 10; i += 2) bits = (bits << 8) | (nibble(hash[size_t(i)]) << 4 | nibble(hash[size_t(i) + 1]));
    std::string code(8, ' ');
    for (int i = 0; i < 8; i++) code[size_t(i)] = Alphabet[int((bits >> (35 - 5 * i)) & 31)];
    return code;
}

}  // namespace fzmode
