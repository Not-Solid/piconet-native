// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModePackage.cs's Read, ReadBoard, ReadParams, ReadSetups, OwnValues, ReadVars, ReadRules and ModeReader.
#include "read.h"

#include <algorithm>

#include "operators.h"

namespace fzmode {

namespace {

ModeInternalError Invalid(const std::string& message) { return ModeInternalError("InvalidDataException", message); }

// new UTF8Encoding(false, true).GetString: well-formed UTF-8 or a DecoderFallbackException (no overlong form, no
// surrogate, nothing past U+10FFFF); a BOM stays.
bool StrictUtf8(const uint8_t* p, size_t n) {
    size_t i = 0;
    while (i < n) {
        uint8_t b = p[i];
        if (b < 0x80) {
            i++;
            continue;
        }
        size_t len;
        uint8_t lo = 0x80, hi = 0xBF;
        if (b >= 0xC2 && b <= 0xDF) len = 2;
        else if (b == 0xE0) len = 3, lo = 0xA0;
        else if (b >= 0xE1 && b <= 0xEC) len = 3;
        else if (b == 0xED) len = 3, hi = 0x9F;
        else if (b >= 0xEE && b <= 0xEF) len = 3;
        else if (b == 0xF0) len = 4, lo = 0x90;
        else if (b >= 0xF1 && b <= 0xF3) len = 4;
        else if (b == 0xF4) len = 4, hi = 0x8F;
        else return false;
        if (i + len > n) return false;
        if (p[i + 1] < lo || p[i + 1] > hi) return false;
        for (size_t k = 2; k < len; k++)
            if ((p[i + k] & 0xC0) != 0x80) return false;
        i += len;
    }
    return true;
}

// Encoding.ASCII.GetString: a byte past 0x7F is '?'.
std::string Ascii(const uint8_t* p, size_t n) {
    std::string s;
    for (size_t i = 0; i < n; i++) s += p[i] < 0x80 ? char(p[i]) : '?';
    return s;
}

class Reader {
public:
    Reader(const std::vector<uint8_t>& bytes, int start, int end) : bytes_(bytes), at_(start), end_(end) {}
    int Left() const { return end_ - at_; }
    const uint8_t* Take(int count) {
        if (count < 0 || count > Left()) throw Invalid("the package ends too soon");
        const uint8_t* p = bytes_.data() + at_;
        at_ += count;
        return p;
    }
    int U8() { return Take(1)[0]; }
    int U16() {
        auto p = Take(2);
        return p[0] << 8 | p[1];
    }
    uint32_t U32() {
        auto p = Take(4);
        return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    }
    int I32() { return int(U32()); }
    std::string Utf8(int count) {
        auto p = Take(count);
        if (!StrictUtf8(p, size_t(count))) throw Invalid("a string of the package is not UTF-8");
        return std::string(reinterpret_cast<const char*>(p), size_t(count));
    }
    std::string Text() { return Utf8(U16()); }
    Reader Section(const std::string& tag) {
        auto p = Take(4);
        std::string found = Ascii(p, 4);
        if (found != tag) throw Invalid("the section " + TrimWhite(tag) + " is expected, not " + TrimWhite(found));
        uint32_t length = U32();
        if (length > uint32_t(Left())) throw Invalid("the section " + TrimWhite(tag) + " runs past the package's end");
        Reader section(bytes_, at_, at_ + int(length));
        at_ += int(length);
        return section;
    }
    void End() {
        if (Left() != 0) throw Invalid(Str(Left()) + " bytes more than the package's layout");
    }

private:
    const std::vector<uint8_t>& bytes_;
    int at_;
    int end_;
};

// ModeTagTexts.Texts: the values as chars, split at each 0.
std::vector<std::string> TagTexts(const std::vector<ModeSetupValue>& cells) {
    std::u16string all;
    for (auto& c : cells) all += char16_t(uint16_t(c.Value));
    std::vector<std::string> out;
    std::u16string cur;
    for (char16_t ch : all) {
        if (ch == 0) {
            out.push_back(fzmode::Utf8(cur));
            cur.clear();
        } else {
            cur += ch;
        }
    }
    out.push_back(fzmode::Utf8(cur));
    return out;
}

// ModeTagLooks.Values
std::vector<ModeTagLookValues> TagLookValues(const std::vector<ModeSetupValue>& cells) {
    std::vector<ModeTagLookValues> out;
    for (size_t i = 0; i < cells.size() / 3; i++)
        out.push_back({ModeOperators::Real(cells[3 * i].Value), ModeOperators::Real(cells[3 * i + 1].Value),
                       ModeOperators::Real(cells[3 * i + 2].Value)});
    return out;
}

// ModeTagLooks.Of(setups): each text's settings, the defaults where there are none
std::vector<ModeTagLookValues> TagLooksOf(const std::vector<ModeSetupWord>& setups) {
    size_t texts = 0;
    std::vector<ModeTagLookValues> looks;
    for (auto& s : setups)
        if (s.Id == ModeSetup::TagTexts) {
            texts = TagTexts(s.Arguments).size();
            break;
        }
    for (auto& s : setups)
        if (s.Id == ModeSetup::TagLooks) {
            looks = TagLookValues(s.Arguments);
            break;
        }
    std::vector<ModeTagLookValues> out;
    for (size_t i = 0; i < texts; i++) out.push_back(i < looks.size() ? looks[i] : ModeTagLooks::Default);
    return out;
}

// ModeResultsTitle.Text: the values as chars
std::string TitleText(const std::vector<ModeSetupValue>& cells) {
    std::u16string t;
    for (auto& c : cells) t += char16_t(uint16_t(c.Value));
    return fzmode::Utf8(t);
}

std::vector<ModeBoardLine> ReadBoard(Reader s) {
    int count = s.U16();
    if (count == 0) throw Invalid("a BORD section holds a line");
    std::vector<ModeBoardLine> list;
    for (int i = 0; i < count; i++) {
        int scope = s.U8();
        int type = s.U8();
        int word = s.U16();
        std::string label = s.Text();
        std::vector<std::string> words;
        for (int left = s.U8(); left > 0; left--) words.push_back(s.Text());
        bool longWord = std::any_of(words.begin(), words.end(), [](const std::string& w) { return int(w.size()) > ModeWords::BoardWord; });
        if (int(words.size()) > ModeWords::BoardWords || (type == int(ModeType::Real) && !words.empty()) || longWord)
            throw Invalid("the board's line \"" + label + "\" names words not of api " + ModeWords::ApiVersion);
        if (scope > int(ModeScope::Team) || type >= int(ModeType::Vec) || label.empty() || int(label.size()) > ModeWords::BoardLabel)
            throw Invalid("the board's line \"" + label + "\" is not one of api " + ModeWords::ApiVersion);
        list.push_back({ModeScope(scope), ModeType(type), word, label, words});
    }
    s.End();
    for (int scope = 0; scope <= int(ModeScope::Team); scope++) {
        int n = int(std::count_if(list.begin(), list.end(), [&](const ModeBoardLine& l) { return int(l.Scope) == scope; }));
        if (n > ModeWords::Board) throw Invalid("the board holds at most " + Str(ModeWords::Board) + " values a scope");
    }
    return list;
}

std::vector<ModeParam> ReadParams(Reader s) {
    int count = s.U16();
    std::vector<ModeParam> list;
    for (int i = 0; i < count; i++) {
        std::string name = s.Text();
        std::string label = s.Text();
        int kind = s.U8();
        int type = s.U8();
        int least = s.I32(), most = s.I32(), step = s.I32(), value = s.I32();
        std::vector<std::string> choices;
        for (int n = s.U16(), k = 0; k < n; k++) choices.push_back(s.Text());
        bool optional = (kind & ModeParam::OptionalBit) != 0;
        kind &= ~ModeParam::OptionalBit;
        if (kind > int(ModeParamKind::Choice) || type > 1 || (optional && (type == 1 || choices.empty())))
            throw Invalid("the parameter " + name + "'s kind or type is unknown");
        std::optional<std::string> orValue;
        if (optional) {
            orValue = choices.back();
            choices.pop_back();
        }
        int written = int(choices.size()) + (optional ? 1 : 0);  // (choices.Count: the list before the optional's name went)
        ModeParam param{name, label, ModeParamKind(kind), type == 1 ? ModeType::Real : ModeType::Int, least, most, step, value, choices,
                        orValue, "", ""};
        if (!param.Holds(value) || (param.Kind == ModeParamKind::Choice && int64_t(most) != int64_t(written) - 1))
            throw Invalid("the parameter " + name + "'s default is outside its range");
        list.push_back(std::move(param));
    }
    s.End();
    return list;
}

bool OwnValues(ModeSetup id, const std::vector<ModeSetupValue>& arguments) {
    auto any = [&](auto f) { return std::any_of(arguments.begin(), arguments.end(), f); };
    if (id == ModeSetup::SayTexts) {
        if (any([](const ModeSetupValue& a) { return a.FromParam || a.Value < 0 || a.Value > 255; })) return false;
        std::string bytes;
        for (auto& a : arguments) bytes += char(uint8_t(a.Value));
        if (!StrictUtf8(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size())) return false;
        return !ModeSayTexts::Refusal(bytes).has_value();
    }
    if (id == ModeSetup::PointsTable) {
        return !arguments.empty() && int(arguments.size()) <= ModeWords::Seats &&
               !any([](const ModeSetupValue& a) { return a.FromParam || a.Value < 0 || a.Value > 999; });
    }
    if (id == ModeSetup::TagLooks) {
        if (!(arguments.size() % 3 == 0 && !arguments.empty() && int(arguments.size()) <= 3 * ModeWords::TagTexts &&
              !any([](const ModeSetupValue& a) { return a.FromParam; })))
            return false;
        for (auto& l : TagLookValues(arguments))
            if (ModeTagLooks::Refusal(l)) return false;
        return true;
    }
    if (any([](const ModeSetupValue& a) { return a.FromParam || a.Value < 0 || a.Value > 127; })) return false;
    if (id == ModeSetup::ResultsTitle || id == ModeSetup::ResultsHeading) return !ModeResultsTitle::Refusal(TitleText(arguments)).has_value();
    auto texts = TagTexts(arguments);
    if (int(texts.size()) > ModeWords::TagTexts) return false;
    for (auto& t : texts)
        if (ModeTagTexts::Refusal(t)) return false;
    return true;
}

std::vector<ModeSetupWord> ReadSetups(Reader s, int parameters) {
    int count = s.U16();
    std::vector<ModeSetupWord> list;
    for (int i = 0; i < count; i++) {
        int id = s.U8();
        const ModeWords::SetupRow* word = nullptr;
        for (auto& w : ModeWords::Setups)
            if (int(w.Id) == id) {
                word = &w;
                break;
            }
        if (!word) throw Invalid("setup word " + Str(id) + " is not of api " + ModeWords::ApiVersion);
        std::vector<ModeSetupValue> arguments;
        for (int n = s.U8(), k = 0; k < n; k++) {
            int source = s.U8();
            if (source != 0 && source != 1) throw Invalid("the setup word " + word->Name + "'s argument has an unknown source");
            int value = s.I32();
            arguments.push_back({source == 1, value});
        }
        auto id_ = word->Id;
        if (id_ == ModeSetup::ResultsTitle || id_ == ModeSetup::ResultsHeading || id_ == ModeSetup::TagTexts || id_ == ModeSetup::TagLooks ||
            id_ == ModeSetup::SayTexts || id_ == ModeSetup::PointsTable) {
            if (!OwnValues(id_, arguments)) throw Invalid("the setup word " + word->Name + "'s arguments are not its own");
            list.push_back({id_, arguments});
            continue;
        }
        bool table = id_ == ModeSetup::LapsByCourse;
        size_t args = word->Args.size();
        bool bad = table ? (arguments.size() < args || (arguments.size() - args) % 2 != 0) : arguments.size() != args;
        if (!bad)
            bad = std::any_of(arguments.begin(), arguments.end(),
                              [&](const ModeSetupValue& a) { return a.FromParam && (a.Value < 0 || a.Value >= parameters); });
        if (!bad && table)
            bad = std::any_of(arguments.begin() + long(args), arguments.end(), [](const ModeSetupValue& a) { return a.FromParam; });
        if (bad) throw Invalid("the setup word " + word->Name + "'s arguments are not its own");
        list.push_back({id_, arguments});
    }
    s.End();
    // ModeSayTexts.Texts: each say_texts word's bytes as UTF-8 (each checked above)
    std::vector<std::string> says;
    for (auto& w : list)
        if (w.Id == ModeSetup::SayTexts) {
            std::string t;
            for (auto& a : w.Arguments) t += char(uint8_t(a.Value));
            says.push_back(t);
        }
    {
        std::vector<std::string> sorted = says;
        std::sort(sorted.begin(), sorted.end());
        bool twice = std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end();
        if (int(says.size()) > ModeWords::SayTexts || twice)
            throw Invalid("the say texts are not the compiler's: at most " + Str(ModeWords::SayTexts) + ", each once");
    }
    std::vector<std::string> tags;
    for (auto& w : list)
        if (w.Id == ModeSetup::TagTexts) {
            tags = TagTexts(w.Arguments);
            break;
        }
    for (auto& w : list)
        if (w.Id == ModeSetup::TagLooks) {
            if (w.Arguments.size() != 3 * tags.size()) throw Invalid("the tag settings are not the compiler's: three values a tag text");
            break;
        }
    // tags.Zip(ModeTagLooks.Of(list)).Distinct().Count() != tags.Length
    auto looks = TagLooksOf(list);
    size_t pairs = std::min(tags.size(), looks.size());
    size_t distinct = 0;
    for (size_t i = 0; i < pairs; i++) {
        bool seen = false;
        for (size_t j = 0; j < i && !seen; j++) seen = tags[j] == tags[i] && looks[j] == looks[i];
        if (!seen) distinct++;
    }
    if (distinct != tags.size()) throw Invalid("the tag texts are not the compiler's: each text with its settings once");
    return list;
}

std::vector<int> ReadVars(Reader s, std::vector<int>& seatWordValues, std::vector<int>& teamWordValues) {
    int globals = s.U16();
    int seatWords = s.U16();
    if (globals > ModeWords::Globals || seatWords > ModeWords::SeatWords)
        throw Invalid("at most " + Str(ModeWords::Globals) + " globals and " + Str(ModeWords::SeatWords) + " words a seat");
    std::vector<int> g;
    for (int i = 0; i < globals; i++) g.push_back(s.I32());
    seatWordValues.clear();
    for (int i = 0; i < seatWords; i++) seatWordValues.push_back(s.I32());
    teamWordValues.clear();
    if (s.Left() > 0) {
        int teamWords = s.U16();
        if (teamWords == 0 || teamWords > ModeWords::TeamWords)
            throw Invalid("1 to " + Str(ModeWords::TeamWords) + " words a team, when a mode keeps any");
        for (int i = 0; i < teamWords; i++) teamWordValues.push_back(s.I32());
    }
    s.End();
    return g;
}

std::vector<ModeRule> ReadRules(Reader s, int code) {
    int count = s.U16();
    if (count > ModeWords::Rules) throw Invalid("at most " + Str(ModeWords::Rules) + " rules, not " + Str(count));
    std::vector<ModeRule> list;
    for (int i = 0; i < count; i++) {
        std::string label = s.Text();
        int id = s.U8();
        int zero = s.U8();
        int locals = s.U16();
        uint32_t when = s.U32(), whileAt = s.U32(), body = s.U32();
        ModeRule rule{label, ModeEvent(id), locals, when, whileAt, body};
        bool known = std::any_of(ModeWords::Events.begin(), ModeWords::Events.end(), [&](auto& e) { return int(e.Id) == id; });
        uint32_t c = uint32_t(code);
        if (!known || zero != 0 || locals > ModeWords::Locals || (rule.When != ModeRule::None && rule.When >= c) ||
            (rule.While != ModeRule::None && rule.While >= c) || rule.Body >= c)
            throw Invalid("the rule \"" + label + "\" is not a rule of api " + ModeWords::ApiVersion);
        list.push_back(std::move(rule));
    }
    s.End();
    return list;
}

}  // namespace

ModePackage ReadPackage(const std::vector<uint8_t>& package) {
    if (int64_t(package.size()) > ModeWords::PackageBytes)
        throw Invalid("a package is at most " + Str(ModeWords::PackageBytes) + " bytes, not " + Str(int64_t(package.size())));
    Reader r(package, 0, int(package.size()));
    auto mark = r.Take(4);
    if (std::memcmp(mark, "FZMP", 4) != 0) throw Invalid("not a mode package: no FZMP mark");
    int format = r.U16();
    int api = r.U16();
    if (format != ModePackage::Format)
        throw Invalid("the package's format is " + Str(format) + ", not " + Str(ModePackage::Format));
    if (api > ModeWords::Api)
        throw Invalid("the package is of rule set " + Str(api) + ", newer than this build's " + Str(ModeWords::Api) + " (api " +
                      ModeWords::ApiVersion + "): update to use it");
    static const char* const Sections[] = {"HEAD", "PARM", "SETP", "VARS", "RULE", "CODE", "SRC "};
    std::vector<Reader> sections;
    for (auto tag : Sections) sections.push_back(r.Section(tag));
    std::vector<ModeBoardLine> board;
    if (r.Left() > 0) board = ReadBoard(r.Section("BORD"));
    r.End();
    auto& head = sections[0];
    std::string name = head.Text();
    std::string badge = head.Text();
    std::string about = head.Text();
    head.End();
    auto parameters = ReadParams(sections[1]);
    int codeLength = sections[5].Left();
    auto codeBytes = sections[5].Take(codeLength);
    std::vector<uint8_t> code(codeBytes, codeBytes + codeLength);
    ModePackage result;
    result.Api = api;
    result.Name = name;
    result.Badge = badge;
    result.About = about;
    result.Params = parameters;
    result.Setups = ReadSetups(sections[2], int(parameters.size()));
    result.Globals = ReadVars(sections[3], result.SeatWords, result.TeamWords);
    result.Rules = ReadRules(sections[4], int(code.size()));
    result.Board = board;
    result.Code = code;
    result.Source = sections[6].Utf8(sections[6].Left());
    ModeCode::Check(result);
    if (auto newer = ModeLevels::Newer(result))
        throw Invalid("the package is of rule set " + Str(api) + " and holds " + newer->What + ", which is of rule set " + Str(newer->Since) +
                      " (api " + ModeLevels::Version(newer->Since) + ")");
    return result;
}

}  // namespace fzmode
