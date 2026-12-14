// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeParser.cs: a mode file's tokens read into its tree (the language's grammar, section 13). It knows the syntax only;
// names and types are the compiler's. A use of a standard library macro (every(10s) { }, lives 3;) is expanded here
// into the items it stands for, its arguments' tokens put in for its parameters' names (the language's section 9).
#include <algorithm>

#include "operators.h"
#include "parser.h"

namespace fzmode {

namespace {

const std::set<std::string> Keywords = {
    "mode",  "api",   "badge",  "about",  "param",  "number", "delay",   "switch", "choice", "default", "step",  "const",
    "global", "seat", "team",   "int",    "real",   "bool",   "seats",   "sub",    "rule",   "event",   "every", "each",
    "when",  "while", "do",     "board",  "if",     "else",   "for",     "in",     "where",  "by",      "desc",  "repeat",
    "wait",  "abort", "restart", "call",  "return", "and",    "or",      "not",    "true",   "false",   "none",  "on",
    "off",   "laps",  "course", "macro",  "race",   "vec",    "series",  "carry",
};

// A macro's uses inside macros' bodies go at most this deep (the library's are two).
constexpr int MostDepth = 4;

const std::map<std::string, ModeType> Types = {
    {"int", ModeType::Int}, {"real", ModeType::Real}, {"bool", ModeType::Bool},
    {"seat", ModeType::Seat}, {"seats", ModeType::Seats}, {"vec", ModeType::Vec},
};

const std::set<std::string> SetHelpers = {"count", "min", "max", "sum", "any", "all", "first", "last", "nth"};
// The helpers whose first argument is a set of seats (the others' is a value for each seat).
const std::set<std::string> OverSets = {"count", "first", "last", "nth"};

std::vector<std::string> Split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t at = s.find(sep, start);
        if (at == std::string::npos) {
            out.push_back(s.substr(start));
            return out;
        }
        out.push_back(s.substr(start, at - start));
        start = at + 1;
    }
}

// The setup words, each with its parts, the longest first: "laps by course" is tried before "laps".
struct SetupWordParts {
    std::string Name;
    std::vector<std::string> Parts;
};
const std::vector<SetupWordParts>& SetupWords() {
    static const std::vector<SetupWordParts> words = [] {
        std::vector<SetupWordParts> w;
        for (auto& s : ModeWords::Setups) w.push_back({s.Name, Split(s.Name, ' ')});
        // (OrderByDescending(n => n.Length): a stable sort; the length a C# string's)
        std::stable_sort(w.begin(), w.end(), [](const SetupWordParts& a, const SetupWordParts& b) { return Length16(a.Name) > Length16(b.Name); });
        return w;
    }();
    return words;
}

const ModeWords::SetupRow& SetupNamed(const std::string& name) {
    const ModeWords::SetupRow* found = nullptr;
    int n = 0;
    for (auto& s : ModeWords::Setups)
        if (s.Name == name) {
            found = &s;
            n++;
        }
    if (n != 1) throw ModeInternalError("InvalidOperationException", n == 0 ? "Sequence contains no matching element" : "Sequence contains more than one matching element");
    return *found;
}

const char* const Comparisons[] = {"==", "!=", "<", "<=", ">", ">="};
const char* const Assignments[] = {"=", "+=", "-=", "*=", "/="};

struct Words_ {
    ModeType Type;
    int Bits;
};
const std::map<std::string, Words_> Words = {
    {"true", {ModeType::Bool, 1}}, {"false", {ModeType::Bool, 0}}, {"on", {ModeType::Bool, 1}},
    {"off", {ModeType::Bool, 0}},  {"none", {ModeType::Seat, -1}},
};

std::string Describe(const ModeToken& token) {
    return token.Kind == ModeTokenKind::End    ? token.Text
           : token.Kind == ModeTokenKind::Text ? "the string \"" + token.Text + "\""
                                               : "'" + token.Text + "'";
}

std::shared_ptr<const ModeLiteral> Negate(const ModeLiteral& literal) {
    switch (literal.Type) {
    case ModeType::Int:
        return std::make_shared<ModeLiteral>(literal.Line, literal.Type, int(0u - uint32_t(literal.Bits)), "-" + literal.Text, literal.Time);
    case ModeType::Real:
        return std::make_shared<ModeLiteral>(literal.Line, literal.Type, ModeOperators::Cell(-ModeOperators::Real(literal.Bits)),
                                             "-" + literal.Text, literal.Time);
    default:
        return nullptr;
    }
}

// A loop's or helper's set: null for `seats`, the race's every seat (a walk with no set to test).
ExprP AllSeats(ExprP set) {
    auto n = As<ModeName>(set);
    return n && n->Name == "seats" ? nullptr : set;
}

struct ExpandedTokens {
    int Count = 0;
};

struct Argument {
    std::vector<ModeToken> Tokens;
    ExprP Value;
};

class Parser {
public:
    Parser(const std::vector<ModeToken>& tokens, const ModeMacros& macros, int depth = 0, std::string label = "",
           ExpandedTokens* expanded = nullptr)
        : _tokens(tokens), _macros(macros), _depth(depth), _label(std::move(label)), _expanded(expanded ? expanded : &_own) {}

    std::vector<ItemP> File() {
        std::vector<ItemP> items{Header()};
        Items(items);
        return items;
    }

    ModeParser::LibraryItems Library() {
        ModeParser::LibraryItems result;
        while (Current().Kind != ModeTokenKind::End) {
            if (Current().Is("macro")) {
                auto macro = Macro();
                if (result.Macros.count(macro.Name))
                    throw ModeInternalError("ArgumentException", "An item with the same key has already been added. Key: " + macro.Name);
                std::string name = macro.Name;
                result.Macros.emplace(name, std::move(macro));
            } else if (Current().Is("sub")) {
                result.Subs.push_back(Sub());
            } else {
                throw Error("a library holds macros and subs, not " + Describe(Current()));
            }
        }
        return result;
    }

private:
    const std::vector<ModeToken>& _tokens;
    const ModeMacros& _macros;
    int _depth;
    // A macro's expansion: the label its rules take when they have none ("every 10s").
    std::string _label;
    // The tokens macros' expansions have put in so far, shared with the expansions' own parsers.
    ExpandedTokens _own;
    ExpandedTokens* _expanded;
    int _at = 0;
    // The brackets, blocks and prefix words open around this token (ModeLimits).
    int _nesting = 0;

    void In() {
        if (++_nesting > ModeLimits::MostNesting) throw ModeLimits::TooDeep(Current().Line);
    }
    void Out() { _nesting--; }

    const ModeToken& Current() const { return _tokens[size_t(_at)]; }
    const ModeToken& PeekToken(int ahead) const { return _tokens[size_t(std::min(_at + ahead, int(_tokens.size()) - 1))]; }

    ModeToken Take() {
        ModeToken token = Current();
        if (token.Kind != ModeTokenKind::End) _at++;
        return token;
    }
    bool Accept(const std::string& text) {
        if (!Current().Is(text)) return false;
        _at++;
        return true;
    }
    ModeToken Expect(const std::string& text) {
        if (!Current().Is(text)) throw Error("'" + text + "' is expected here, not " + Describe(Current()));
        return Take();
    }
    ModeCompileException Error(const std::string& message) const { return ModeCompileException(Current().Line, message); }

    std::string Text() {
        if (Current().Kind != ModeTokenKind::Text) throw Error("a string in quotes is expected here, not " + Describe(Current()));
        return Take().Text;
    }

    // A name that is not a keyword: a parameter's, a variable's, a bound seat's.
    std::string NewName(const std::string& what) {
        if (Current().Kind != ModeTokenKind::Name) throw Error(what + "'s name is expected here, not " + Describe(Current()));
        if (Keywords.count(Current().Text)) throw Error("'" + Current().Text + "' is a word of the language and cannot name " + what);
        return Take().Text;
    }

    ModeType Type() {
        auto it = Current().Kind == ModeTokenKind::Name ? Types.find(Current().Text) : Types.end();
        if (it == Types.end()) throw Error("a type (int, real, bool, seat, seats or vec) is expected here, not " + Describe(Current()));
        _at++;
        return it->second;
    }

    void Items(std::vector<ItemP>& items) {
        while (Current().Kind != ModeTokenKind::End) {
            auto it = Current().Kind == ModeTokenKind::Name ? _macros.find(Current().Text) : _macros.end();
            if (it != _macros.end()) {
                auto expanded = Expand(it->second);
                items.insert(items.end(), expanded.begin(), expanded.end());
            } else {
                items.push_back(Item());
            }
        }
    }

    ItemP Header() {
        int line = Current().Line;
        if (!Current().Is("mode"))
            throw Error("a mode file starts with its header: mode \"Name\" { api " + ModeWords::ApiVersion + "; }");
        _at++;
        auto name = Text();
        Expect("{");
        std::optional<std::string> api;
        int apiLine = line;
        std::string badge, about;
        while (!Accept("}")) {
            if (Accept("api")) {
                apiLine = Current().Line;
                // the game version the file was written for (0.6.5), or 0.6.0's bare 1: ModeLevels reads it
                if (Current().Kind != ModeTokenKind::Version && Current().Kind != ModeTokenKind::Whole)
                    throw Error("the api is the game version the file was written for (api " + ModeWords::ApiVersion + ";), not " +
                                Describe(Current()));
                api = Take().Text;
            } else if (Accept("badge")) {
                badge = Text();
            } else if (Accept("about")) {
                about = Text();
            } else {
                throw Error("the header holds api, badge and about, not " + Describe(Current()));
            }
            Expect(";");
        }
        return std::make_shared<ModeHeaderItem>(line, name, api, apiLine, badge, about);
    }

    ItemP Item() {
        const ModeToken& token = Current();
        if (token.Kind != ModeTokenKind::Name)
            throw Error("a parameter, a setup word, a variable, a sub, a rule or a board line is expected here, not " + Describe(token));
        const std::string& t = token.Text;
        if (t == "param") return Param();
        if (t == "preset") throw Error("presets are gone: a mode file is one choice, and a variant is a mode file of its own");
        if (t == "const") return Const();
        if (t == "global" || t == "seat" || t == "team") return Variable();
        if (t == "sub") return Sub();
        if (t == "rule") return Rule();
        if (t == "board") return Board();
        if (t == "macro") throw Error("macros are the standard library's (api 1): a mode file reuses its code with a sub");
        return Setup();
    }

    ItemP Board() {
        int line = Take().Line;
        auto scopeToken = Take();
        ModeScope scope;
        if (scopeToken.Text == "global") scope = ModeScope::Global;
        else if (scopeToken.Text == "seat") scope = ModeScope::Seat;
        else if (scopeToken.Text == "team") scope = ModeScope::Team;
        else throw ModeCompileException(scopeToken.Line, "board names a global, seat or team variable, not " + Describe(scopeToken));
        auto nameToken = Take();
        if (nameToken.Kind != ModeTokenKind::Name)
            throw ModeCompileException(nameToken.Line, "board names a variable, not " + Describe(nameToken));
        auto label = Text();
        std::vector<std::string> words;
        if (Accept("[")) {
            words.push_back(Text());
            while (Accept(",")) words.push_back(Text());
            Expect("]");
        }
        Expect(";");
        return std::make_shared<ModeBoardItem>(line, scope, nameToken.Text, label, words);
    }

    ItemP Param() {
        int line = Take().Line;
        auto name = NewName("a parameter");
        auto label = Text();
        auto kindToken = Take();
        std::shared_ptr<const ModeParamItem> item;
        if (kindToken.Text == "number") item = RangeParam(line, name, label, ModeParamKind::Number);
        else if (kindToken.Text == "delay") item = RangeParam(line, name, label, ModeParamKind::Delay);
        else if (kindToken.Text == "switch") item = SwitchParam(line, name, label);
        else if (kindToken.Text == "choice") item = ChoiceParam(line, name, label);
        else
            throw ModeCompileException(kindToken.Line,
                                       "a parameter is a number, a delay, a switch or a choice, not " + Describe(kindToken));
        Expect(";");
        return item;
    }

    // `or "Name"` after a parameter's range or choices: its named value that states nothing.
    std::optional<std::string> OrName() {
        if (Accept("or")) return Text();
        return std::nullopt;
    }

    struct DefaultValue {
        std::shared_ptr<const ModeLiteral> Value;
        std::optional<std::string> Named;
    };
    DefaultValue Default(const std::optional<std::string>& orName) {
        if (!Accept("default")) return {};
        if (orName && Current().Kind == ModeTokenKind::Text) return {nullptr, Text()};
        return {Literal(), std::nullopt};
    }

    std::shared_ptr<const ModeParamItem> RangeParam(int line, const std::string& name, const std::string& label, ModeParamKind kind) {
        auto least = Literal();
        Expect("..");
        auto most = Literal();
        std::shared_ptr<const ModeLiteral> step = Accept("step") ? Literal() : nullptr;
        auto orName = OrName();
        auto d = Default(orName);
        return std::make_shared<ModeParamItem>(line, name, label, kind, least, most, step, d.Value, std::vector<std::string>{}, d.Named, orName);
    }

    std::shared_ptr<const ModeParamItem> SwitchParam(int line, const std::string& name, const std::string& label) {
        auto orName = OrName();
        if (!Current().Is("default")) Expect("default");
        auto d = Default(orName);
        return std::make_shared<ModeParamItem>(line, name, label, ModeParamKind::Switch, nullptr, nullptr, nullptr, d.Value,
                                               std::vector<std::string>{}, d.Named, orName);
    }

    std::shared_ptr<const ModeParamItem> ChoiceParam(int line, const std::string& name, const std::string& label) {
        Expect("[");
        std::vector<std::string> choices{Text()};
        while (Accept(",")) choices.push_back(Text());
        Expect("]");
        auto orName = OrName();
        std::optional<std::string> value;
        if (Accept("default")) value = Text();
        return std::make_shared<ModeParamItem>(line, name, label, ModeParamKind::Choice, nullptr, nullptr, nullptr, nullptr, choices, value,
                                               orName);
    }

    // A literal, a minus in front allowed: a parameter's range, a setup word's value.
    std::shared_ptr<const ModeLiteral> Literal() {
        int line = Current().Line;
        bool negative = Accept("-");
        auto atom = Atom();
        auto literal = std::dynamic_pointer_cast<const ModeLiteral>(atom);
        if (!literal) throw ModeCompileException(line, "a number is expected here");
        if (!negative) return literal;
        auto n = Negate(*literal);
        if (!n) throw ModeCompileException(line, "'-" + literal->Text + "' is not a number");
        return n;
    }

    ItemP Const() {
        int line = Take().Line;
        auto type = Type();
        auto name = NewName("a constant");
        Expect("=");
        auto value = Expression();
        Expect(";");
        return std::make_shared<ModeConstItem>(line, type, name, value);
    }

    ItemP Variable() {
        auto token = Take();
        auto type = Type();
        auto name = NewName("a variable");
        ExprP value = Accept("=") ? Expression() : nullptr;
        Expect(";");
        ModeScope scope = token.Text == "seat" ? ModeScope::Seat : token.Text == "team" ? ModeScope::Team : ModeScope::Global;
        return std::make_shared<ModeVariableItem>(token.Line, scope, type, name, value);
    }

    // sub [TYPE] NAME(TYPE NAME, ...) { }
    SubP Sub() {
        int line = Take().Line;
        std::optional<ModeType> returns;
        if (Current().Kind == ModeTokenKind::Name && Types.count(Current().Text)) returns = Type();
        auto name = NewName("a sub");
        Expect("(");
        std::vector<ModeSubParam> parameters;
        if (!Accept(")")) {
            do {
                auto type = Type();
                auto pname = NewName("a sub's parameter");
                parameters.push_back(ModeSubParam{type, pname});
            } while (Accept(","));
            Expect(")");
        }
        auto body = Block();
        return std::make_shared<ModeSubItem>(line, returns, name, parameters, body);
    }

    // A library's macro NAME(KIND NAME, ...) { items }: its body kept as tokens.
    ModeMacro Macro() {
        int line = Take().Line;
        auto name = Take().Text;
        Expect("(");
        std::vector<std::pair<std::string, std::string>> parameters;
        if (!Accept(")")) {
            do {
                auto kind = Take().Text;
                if (kind != "time" && kind != "int" && kind != "real" && kind != "bool" && kind != "block")
                    throw Error("a macro's parameter is a time, an int, a real, a bool or a block, not '" + kind + "'");
                auto pname = Take().Text;
                parameters.emplace_back(kind, pname);
            } while (Accept(","));
            Expect(")");
        }
        for (size_t i = 0; i + 1 < parameters.size(); i++)
            if (parameters[i].first == "block") throw ModeCompileException(line, "the macro " + name + "'s block is its last parameter");
        int start = _at + 1;
        SkipBraces();
        std::vector<ModeToken> body;
        for (int i = start; i < _at - 1; i++) body.push_back(_tokens[size_t(i)]);
        return ModeMacro{name, parameters, body};
    }

    // Past a { } and everything in it, braces nested.
    void SkipBraces() {
        Expect("{");
        for (int depth = 1; depth > 0; _at++) {
            if (Current().Kind == ModeTokenKind::End) throw Error("a block opened with { is never closed with }");
            depth += Current().Is("{") ? 1 : Current().Is("}") ? -1 : 0;
        }
    }

    std::vector<ModeToken> Slice(int start, int end) const {
        return std::vector<ModeToken>(_tokens.begin() + start, _tokens.begin() + end);
    }

    // A macro's use, NAME(args) { block } or NAME args;: its body's items, with the tokens of each argument put in for its
    // parameter's name (an expression in parentheses) and the use's line on every token of the body.
    std::vector<ItemP> Expand(const ModeMacro& macro) {
        auto use = Take();
        if (_depth >= MostDepth)
            throw ModeCompileException(use.Line, "the macro " + macro.Name + " is used inside macros " + Str(MostDepth) + " deep");
        std::vector<std::string> values;
        for (auto& p : macro.Params)
            if (p.first != "block") values.push_back(p.second);
        std::vector<Argument> arguments;
        bool parenthesised = Accept("(");
        if (parenthesised ? !Current().Is(")") : !Current().Is(";")) {
            do {
                int start = _at;
                auto value = Expression();
                arguments.push_back({Slice(start, _at), value});
            } while (Accept(","));
        }
        Expect(parenthesised ? ")" : ";");
        if (arguments.size() != values.size()) {
            throw ModeCompileException(use.Line, macro.Name + " takes " + Str(int64_t(values.size())) + " value" + (values.size() == 1 ? "" : "s") +
                                                     " (" + Join(", ", values) + "), not " + Str(int64_t(arguments.size())));
        }
        if (!macro.Params.empty() && macro.Params.back().first == "block") {
            if (!parenthesised || !Current().Is("{"))
                throw ModeCompileException(use.Line, macro.Name + " takes a block: " + macro.Name + "(" + Join(", ", values) + ") { ... }");
            int start = _at;
            SkipBraces();
            arguments.push_back({Slice(start, _at), nullptr});
            Accept(";");
        }
        std::vector<ItemP> items;
        std::map<std::string, std::vector<ModeToken>> given;
        for (size_t i = 0; i < macro.Params.size(); i++) {
            auto& [kind, name] = macro.Params[i];
            auto& tokens = arguments[i].Tokens;
            if (kind == "time") items.push_back(std::make_shared<ModeTimeArgument>(use.Line, macro.Name, arguments[i].Value));
            if (kind == "block") {
                given[name] = tokens;
            } else {
                std::vector<ModeToken> wrapped;
                wrapped.push_back(ModeToken{ModeTokenKind::Symbol, "(", tokens.front().Line});
                wrapped.insert(wrapped.end(), tokens.begin(), tokens.end());
                wrapped.push_back(ModeToken{ModeTokenKind::Symbol, ")", tokens.back().Line});
                given[name] = wrapped;
            }
        }
        std::vector<ModeToken> body;
        for (auto& token : macro.Body) {
            auto it = token.Kind == ModeTokenKind::Name ? given.find(token.Text) : given.end();
            if (it != given.end()) {
                body.insert(body.end(), it->second.begin(), it->second.end());
            } else {
                ModeToken t = token;
                t.Line = use.Line;
                body.push_back(t);
            }
        }
        body.push_back(ModeToken{ModeTokenKind::End, "the end of " + macro.Name, use.Line});
        _expanded->Count += int(body.size());
        if (_expanded->Count > ModeLimits::MostExpandedTokens)
            throw ModeCompileException(use.Line, "the macros' uses so far come to more than " + Str(ModeLimits::MostExpandedTokens) +
                                                     " words and symbols: this file uses them too many times");
        std::vector<std::string> labels;
        for (auto& a : arguments) {
            if (!a.Value) continue;
            std::vector<std::string> texts;
            for (auto& t : a.Tokens) texts.push_back(t.Text);
            labels.push_back(Join(" ", texts));
        }
        auto label = Join(", ", labels);
        Parser expansion(body, _macros, _depth + 1, !label.empty() ? macro.Name + " " + label : macro.Name, _expanded);
        expansion.Items(items);
        return items;
    }

    bool StartsHere(const std::vector<std::string>& parts) const {
        for (size_t i = 0; i < parts.size(); i++)
            if (!PeekToken(int(i)).Is(parts[i])) return false;
        return true;
    }

    // A setup word (its words matched against the api's, the longest first) and its arguments.
    ItemP Setup() {
        int line = Current().Line;
        const SetupWordParts* found = nullptr;
        for (auto& w : SetupWords())
            if (StartsHere(w.Parts)) {
                found = &w;
                break;
            }
        if (!found) throw Error("'" + Current().Text + "' is not a word of api " + ModeWords::ApiVersion);
        const std::string& word = found->Name;
        _at += int(found->Parts.size());
        auto& row = SetupNamed(word);
        if (row.Id == ModeSetup::LapsByCourse) return SetupTable(line, word);
        if (row.Id == ModeSetup::PointsTable) return SetupPoints(line, word);
        if (row.Form == "range") return SetupRange(line, word);
        if (row.Form == "text") return SetupText(line, word);
        if (row.Form == "list") return SetupList(line, word);
        std::vector<ModeSetupArgument> arguments;
        while (!Accept(";")) {
            int argumentLine = Current().Line;
            std::string name;
            bool named = false;
            for (auto& a : row.Args)
                if (!a.Name.empty() && Current().Is(a.Name)) named = true;
            if (named) name = Take().Text;
            auto value = SetupValue();
            arguments.push_back(ModeSetupArgument{argumentLine, name, value});
        }
        return std::make_shared<ModeSetupItem>(line, word, arguments);
    }

    // points_table game; or points_table [100, 80, ...];: no arguments for the game's.
    ItemP SetupPoints(int line, const std::string& word) {
        std::vector<ModeSetupArgument> arguments;
        if (Current().Is("game")) {
            _at++;
        } else {
            Expect("[");
            do {
                int l = Current().Line;
                auto e = Expression();
                arguments.push_back(ModeSetupArgument{l, "", e});
            } while (Accept(","));
            Expect("]");
            if (arguments.empty()) throw Error("points_table lists a place's points, or says game");
        }
        Expect(";");
        return std::make_shared<ModeSetupItem>(line, word, arguments);
    }

    // A range, racers 2..8; one value alone is both ends.
    ItemP SetupRange(int line, const std::string& word) {
        auto least = SetupValue();
        auto most = Accept("..") ? SetupValue() : least;
        Expect(";");
        return std::make_shared<ModeSetupItem>(line, word,
                                               std::vector<ModeSetupArgument>{{line, "least", least}, {line, "most", most}});
    }

    // A name in quotes, stats "GX+".
    ItemP SetupText(int line, const std::string& word) {
        if (word == "stats" && Current().Kind == ModeTokenKind::Name) {
            auto t = Take();
            ModeSetupArgument parameter{line, "", std::make_shared<ModeName>(line, t.Text)};
            Expect(";");
            return std::make_shared<ModeSetupItem>(line, word, std::vector<ModeSetupArgument>{parameter});
        }
        if (Current().Kind != ModeTokenKind::Text) throw Error(word + " takes a name in quotes, not " + Describe(Current()));
        ModeSetupRow row{line, Take().Text, nullptr};
        Expect(";");
        return std::make_shared<ModeSetupItem>(line, word, std::vector<ModeSetupArgument>{}, std::vector<ModeSetupRow>{row});
    }

    // Names in quotes in brackets, machines ["Blue Falcon", "Golden Fox"].
    ItemP SetupList(int line, const std::string& word) {
        Expect("[");
        std::vector<ModeSetupRow> rows;
        // (the machine by seat, team or place lists take own and random too, as bare names the compiler reads)
        bool entries = StartsWith(word, "machine by ");
        do {
            if (entries && Current().Kind == ModeTokenKind::Name) {
                auto name = Take();
                rows.push_back(ModeSetupRow{name.Line, name.Text, std::make_shared<ModeName>(name.Line, name.Text)});
                continue;
            }
            if (Current().Kind != ModeTokenKind::Text) {
                throw Error(entries ? word + " takes machines' names in quotes, own or random, not " + Describe(Current())
                                    : word + " takes names in quotes, not " + Describe(Current()));
            }
            int l = Current().Line;
            rows.push_back(ModeSetupRow{l, Take().Text, nullptr});
        } while (Accept(","));
        Expect("]");
        Expect(";");
        return std::make_shared<ModeSetupItem>(line, word, std::vector<ModeSetupArgument>{}, rows);
    }

    // A setup word's table: { "Venue: Track": n; ...; else: n; }, its else the word's argument.
    ItemP SetupTable(int line, const std::string& word) {
        Expect("{");
        std::vector<ModeSetupArgument> arguments;
        std::vector<ModeSetupRow> rows;
        while (!Accept("}")) {
            int rowLine = Current().Line;
            if (Accept("else")) {
                Expect(":");
                auto v = SetupValue();
                arguments.push_back(ModeSetupArgument{rowLine, "else", v});
            } else {
                if (Current().Kind != ModeTokenKind::Text)
                    throw Error("a course's name in quotes or else is expected here, not " + Describe(Current()));
                auto key = Take().Text;
                Expect(":");
                auto v = SetupValue();
                rows.push_back(ModeSetupRow{rowLine, key, v});
            }
            Expect(";");
        }
        Accept(";");
        return std::make_shared<ModeSetupItem>(line, word, arguments, rows);
    }

    ExprP SetupValue() {
        if (Current().Is("unlimited")) {
            int l = Take().Line;
            return std::make_shared<ModeLiteral>(l, ModeType::Int, 0, "unlimited");
        }
        if (Current().Kind == ModeTokenKind::Name && !Keywords.count(Current().Text)) {
            auto token = Take();
            return std::make_shared<ModeName>(token.Line, token.Text);
        }
        return Literal();
    }

    ItemP Rule() {
        int line = Take().Line;
        std::string label = Current().Kind == ModeTokenKind::Text ? Take().Text : _label;
        Expect("{");
        auto ev = Event();
        std::vector<ExprP> whens, whiles;
        while (Current().Is("when") || Current().Is("while")) {
            bool when = Take().Text == "when";
            auto e = Expression();
            (when ? whens : whiles).push_back(e);
            Expect(";");
        }
        Expect("do");
        auto body = Block();
        Expect("}");
        return std::make_shared<ModeRuleItem>(line, label, ev.Event, ev.Bound, whens, whiles, body, ev.Second);
    }

    struct EventParts {
        std::string Event;
        std::optional<std::string> Bound, Second;
    };
    // event NAME [(names)];: the event's words as one name, and the names it binds (one or two).
    EventParts Event() {
        Expect("event");
        std::vector<std::string> words;
        while (Current().Kind == ModeTokenKind::Name) words.push_back(Take().Text);
        if (words.empty()) throw Error("an event is expected here, not " + Describe(Current()));
        EventParts e;
        if (Accept("(")) {
            e.Bound = EventName("the event's seat");
            if (Accept(",")) {
                e.Second = EventName("the event's second name");
                if (Current().Is(",")) throw Error("an event of api 1 binds at most two names");
            }
            Expect(")");
        }
        Expect(";");
        e.Event = Join(" ", words);
        return e;
    }

    // A name an event binds. `by` may be one, as the vocabulary's event ko(v, by) spells it.
    std::string EventName(const std::string& what) {
        if (Current().Is("by") && Current().Kind == ModeTokenKind::Name) return Take().Text;
        return NewName(what);
    }

    std::vector<StmtP> Block() {
        Expect("{");
        In();
        std::vector<StmtP> statements;
        while (!Accept("}")) {
            if (Current().Kind == ModeTokenKind::End) throw Error("a block opened with { is never closed with }");
            statements.push_back(Statement());
        }
        Out();
        return statements;
    }

    bool NextIsAssignment() const {
        for (auto a : Assignments)
            if (PeekToken(1).Is(a)) return true;
        return false;
    }

    StmtP Statement() {
        const ModeToken token = Current();
        if (token.Kind == ModeTokenKind::Name && Types.count(token.Text) && PeekToken(1).Kind == ModeTokenKind::Name) return LocalStatement();
        bool name = token.Kind == ModeTokenKind::Name;
        const std::string& t = token.Text;
        if (t == "if" && name) return If();
        if (t == "for" && name) return ForEach();
        if (t == "repeat" && name) return Repeat();
        if (t == "wait" && name) return Wait();
        if (t == "call" && name) return CallStatement();
        if (t == "return" && name) return Return();
        if (t == "team" && name) return TeamAction();
        if (IsActionWord(token)) return ActionStatement();
        if (t == "ghost" && !PeekToken(1).Is(".") && !NextIsAssignment())
            throw Error("'ghost' is called no_contact now: write no_contact s; or no_contact s off;");
        return Assignment();
    }

    bool IsActionWord(const ModeToken& token) const {
        if (token.Kind != ModeTokenKind::Name || PeekToken(1).Is(".") || NextIsAssignment()) return false;
        for (auto& a : ModeWords::Actions)
            if (a.Name == token.Text || (StartsWith(a.Name, token.Text + " ") && !EndsWith(a.Name, " off"))) return true;
        return false;
    }

    StmtP Wait() {
        int line = Take().Line;
        auto steps = Expression();
        std::string kind = Current().Is("abort") || Current().Is("restart") ? Take().Text : "";
        ExprP condition;
        if (!kind.empty()) {
            Expect("when");
            condition = Expression();
        }
        Expect(";");
        return std::make_shared<ModeWait>(line, steps, kind, condition);
    }

    StmtP CallStatement() {
        int line = Take().Line;
        if (Current().Kind != ModeTokenKind::Name || !PeekToken(1).Is("(")) throw Error("call names a sub and its arguments: call name(a, b);");
        auto name = Take();
        Expect("(");
        auto call = Call(name);
        Expect(";");
        return std::make_shared<ModeCallStatement>(line, call);
    }

    StmtP Return() {
        int line = Take().Line;
        ExprP value = Current().Is(";") ? nullptr : Expression();
        Expect(";");
        return std::make_shared<ModeReturn>(line, value);
    }

    StmtP LocalStatement() {
        int line = Current().Line;
        auto type = Type();
        auto name = NewName("a local");
        ExprP value = Accept("=") ? Expression() : nullptr;
        Expect(";");
        return std::make_shared<ModeLocal>(line, type, name, value);
    }

    StmtP Assignment() {
        int line = Current().Line;
        auto target = Postfix();
        const char* op = nullptr;
        for (auto a : Assignments)
            if (Current().Is(a)) {
                op = a;
                break;
            }
        if (!op) {
            if (auto word = As<ModeName>(target)) throw ModeCompileException(line, "'" + word->Name + "' is not a word of api " + ModeWords::ApiVersion);
            throw Error("a statement is expected here: " + Describe(Current()) + " does not start one");
        }
        _at++;
        auto value = Expression();
        Expect(";");
        return std::make_shared<ModeAssign>(line, target, op, value);
    }

    static bool ActionNamed(const std::string& name) {
        for (auto& a : ModeWords::Actions)
            if (a.Name == name) return true;
        return false;
    }

    // An action: its words (no contact), its arguments with commas or without, and a last `off` that names the word's
    // off form.
    StmtP ActionStatement() {
        auto token = Take();
        std::string name = token.Text;
        while (!ActionNamed(name) && Current().Kind == ModeTokenKind::Name) {
            bool any = false;
            for (auto& a : ModeWords::Actions)
                if (StartsWith(a.Name, name + " " + Current().Text)) any = true;
            if (!any) break;
            name += " " + Take().Text;
        }
        if (!ActionNamed(name)) throw Error("'" + name + "' is not an action of api " + ModeWords::ApiVersion);
        // an action's longer form whose words start with it (resume after t), but an off form (below)
        while (Current().Kind == ModeTokenKind::Name && !Current().Is("off") && ActionNamed(name + " " + Current().Text))
            name += " " + Take().Text;
        // a word between the first two arguments in place of the comma (map_hide s from seats)
        ModeAction id{};
        for (auto& a : ModeWords::Actions)
            if (a.Name == name) {
                id = a.Id;
                break;
            }
        auto j = ModeWords::ActionJoins.find(id);
        std::optional<std::string> join;
        if (j != ModeWords::ActionJoins.end()) join = j->second;
        std::vector<ExprP> arguments;
        while (!Current().Is(";")) {
            if (Current().Is("off") && ActionNamed(name + " off")) {
                Take();
                name += " off";
                break;
            }
            if (arguments.size() == 1 && join) {
                if (!Accept(*join)) throw Error(name + " writes '" + *join + "' before its second argument: " + name + " s " + *join + " seats;");
            } else if (!arguments.empty()) {
                Accept(",");
            }
            bool texts = name == "tag" || name == "map_char" || name == "say" || name == "show_score" || name == "show_time" || name == "show_text";
            if (texts && Current().Kind == ModeTokenKind::Text) {
                int l = Current().Line;
                arguments.push_back(std::make_shared<ModeTagText>(l, Take().Text));
            } else {
                arguments.push_back(Expression());
            }
            if (name == "tag" && arguments.size() == 2) {
                if (auto text = As<ModeTagText>(arguments[1])) {
                    auto look = TagLook();
                    arguments[1] = std::make_shared<ModeTagText>(text->Line, text->Text, look);
                }
            }
        }
        Expect(";");
        return std::make_shared<ModeActionStatement>(token.Line, name, arguments);
    }

    // tag's settings after its text, each once, in either order: tag s, "TEXT", size 0.5 1.2, range 300 m;
    ModeTagLook TagLook() {
        ModeTagLook look{};
        while (Current().Is(",") && PeekToken(1).Kind == ModeTokenKind::Name && (PeekToken(1).Text == "size" || PeekToken(1).Text == "range")) {
            ModeToken setting = PeekToken(1);
            _at += 2;
            if (setting.Text == "size") {
                if (look.SizeMin) throw Error("tag takes one size: tag s, \"TEXT\", size 0.5 1.2;");
                float min = Number("tag's size is its least and its largest, a player's name tag at its largest being 1: size 0.5 1.2");
                float max = Number("tag's size is its least and its largest, a player's name tag at its largest being 1: size 0.5 1.2");
                look.SizeMin = min;
                look.SizeMax = max;
            } else {
                if (look.Range) throw Error("tag takes one range: tag s, \"TEXT\", range 300 m;");
                look.Range = Number("tag's range is the metres it is seen from: range 300 m");
            }
        }
        return look;
    }

    // A number written in a setting: a whole, a real or metres (300 m).
    float Number(const std::string& expected) {
        const ModeToken token = Current();
        if ((token.Kind != ModeTokenKind::Whole && token.Kind != ModeTokenKind::Fraction) ||
            (token.Kind == ModeTokenKind::Fraction && Contains(token.Text, " ") && !EndsWith(token.Text, " m")) ||
            (token.Kind == ModeTokenKind::Fraction && Contains(token.Text, "%"))) {
            throw Error(expected + "; not " + Describe(token));
        }
        _at++;
        return token.Kind == ModeTokenKind::Whole ? float(token.Whole) : token.Real;
    }

    // team T no contact;: the action `team no contact` on team T.
    StmtP TeamAction() {
        int line = Take().Line;
        auto team = Expression();
        for (const char* word : {"no", "contact"}) {
            if (!Current().Is(word))
                throw Error(std::string("team T no contact; is the team action: '") + word + "' is expected here, not " + Describe(Current()));
            Take();
        }
        Expect(";");
        return std::make_shared<ModeActionStatement>(line, "team no contact", std::vector<ExprP>{team});
    }

    std::shared_ptr<const ModeIf> If() {
        int line = Take().Line;
        Expect("(");
        auto condition = Expression();
        Expect(")");
        auto then = Block();
        std::optional<std::vector<StmtP>> otherwise;
        if (Accept("else")) {
            if (Current().Is("if")) otherwise = std::vector<StmtP>{ElseIf()};
            else otherwise = Block();
        }
        return std::make_shared<ModeIf>(line, condition, then, otherwise);
    }

    StmtP ElseIf() {
        In();
        auto branch = If();
        Out();
        return branch;
    }

    StmtP ForEach() {
        int line = Take().Line;
        Expect("each");
        std::string bound;
        ExprP set;
        if (Accept("seat")) {
            bound = "seat";
        } else {
            bound = NewName("the loop's seat");
            Expect("in");
            set = AllSeats(Expression());
        }
        ExprP where = Accept("where") ? Expression() : nullptr;
        std::vector<ModeSortKey> keys;
        if (Accept("by")) {
            do {
                auto key = Expression();
                bool desc = Accept("desc");
                keys.push_back(ModeSortKey{key, desc});
            } while (Accept(","));
        }
        auto body = Block();
        return std::make_shared<ModeForEach>(line, bound, where, keys, body, set);
    }

    StmtP Repeat() {
        int line = Take().Line;
        auto count = Expression();
        auto body = Block();
        return std::make_shared<ModeRepeat>(line, count, body);
    }

    // Expressions, the loosest first (the language's section 8).
    ExprP Expression() {
        In();
        auto expr = Or();
        Out();
        // the blocks and brackets around it and the tree it is, together
        if (_nesting + expr->Depth() > ModeLimits::MostNesting) throw ModeLimits::TooDeep(expr->Line);
        return expr;
    }

    ExprP Or() {
        auto left = And();
        while (Current().Is("or")) {
            int line = Take().Line;
            auto right = And();
            left = std::make_shared<ModeBinary>(line, "or", left, right);
        }
        return left;
    }

    ExprP And() {
        auto left = Not();
        while (Current().Is("and")) {
            int line = Take().Line;
            auto right = Not();
            left = std::make_shared<ModeBinary>(line, "and", left, right);
        }
        return left;
    }

    ExprP Not() {
        if (Current().Is("not")) {
            int line = Take().Line;
            In();
            auto operand = Not();
            Out();
            return std::make_shared<ModeUnary>(line, "not", operand);
        }
        return Comparison();
    }

    ExprP Comparison() {
        auto left = Sum();
        const char* op = nullptr;
        if (Current().Is("in")) {
            op = "in";
        } else {
            for (auto c : Comparisons)
                if (Current().Is(c)) {
                    op = c;
                    break;
                }
        }
        if (!op || (Current().Kind != ModeTokenKind::Symbol && std::string(op) != "in")) return left;
        int line = Take().Line;
        auto right = Sum();
        return std::make_shared<ModeBinary>(line, op, left, right);
    }

    ExprP Sum() {
        auto left = Product();
        while (Current().Kind == ModeTokenKind::Symbol && (Current().Text == "+" || Current().Text == "-")) {
            auto token = Take();
            auto right = Product();
            left = std::make_shared<ModeBinary>(token.Line, token.Text, left, right);
        }
        return left;
    }

    ExprP Product() {
        auto left = Unary();
        while (Current().Kind == ModeTokenKind::Symbol &&
               (Current().Text == "*" || Current().Text == "/" || Current().Text == "%" || Current().Text == "&")) {
            auto token = Take();
            auto right = Unary();
            left = std::make_shared<ModeBinary>(token.Line, token.Text, left, right);
        }
        return left;
    }

    ExprP Unary() {
        if (Current().Kind == ModeTokenKind::Symbol && Current().Text == "-") {
            int line = Take().Line;
            In();
            auto operand = Unary();
            Out();
            // A negative literal is a literal: -1 is one Push.
            if (auto literal = As<ModeLiteral>(operand)) {
                if (auto negative = Negate(*literal)) return negative;
            }
            return std::make_shared<ModeUnary>(line, "-", operand);
        }
        return Postfix();
    }

    ExprP Postfix() {
        auto expr = Atom();
        while (Current().Is(".")) {
            _at++;
            if (Current().Kind != ModeTokenKind::Name) throw Error("a field's name is expected after '.', not " + Describe(Current()));
            auto field = Take();
            expr = std::make_shared<ModeField>(field.Line, expr, field.Text);
        }
        return expr;
    }

    ExprP Atom() {
        const ModeToken token = Current();
        switch (token.Kind) {
        case ModeTokenKind::Whole:
        case ModeTokenKind::Time:
            _at++;
            return std::make_shared<ModeLiteral>(token.Line, ModeType::Int, int(uint32_t(uint64_t(token.Whole))), token.Text,
                                                 token.Kind == ModeTokenKind::Time);
        case ModeTokenKind::Fraction:
            _at++;
            return std::make_shared<ModeLiteral>(token.Line, ModeType::Real, ModeOperators::Cell(token.Real), token.Text);
        case ModeTokenKind::Name:
            return NameAtom();
        case ModeTokenKind::Text:
            throw Error("a mode cannot work with text: a string is only a label, a name or a choice");
        default:
            if (Accept("(")) {
                int line = token.Line;
                auto inner = Expression();
                if (Accept("where")) {
                    // (seats where c): a set as a value, the seats of a helper's parentheses
                    auto condition = Expression();
                    Expect(")");
                    return std::make_shared<ModeSetCall>(line, ModeParser::SetValue, nullptr, "seat", condition, AllSeats(inner),
                                                         std::vector<ModeSortKey>{}, nullptr);
                }
                Expect(")");
                return inner;
            }
            throw Error("a value is expected here, not " + Describe(token));
        }
    }

    ExprP NameAtom() {
        auto token = Take();
        auto w = Words.find(token.Text);
        if (w != Words.end()) return std::make_shared<ModeLiteral>(token.Line, w->second.Type, w->second.Bits, token.Text);
        if (!Current().Is("(")) return std::make_shared<ModeName>(token.Line, token.Text);
        _at++;
        if (SetHelpers.count(token.Text) && !Current().Is(")")) {
            auto first = Expression();
            if (Current().Is("for") || Current().Is("where") || OverSets.count(token.Text)) return SetCall(token, first);
            std::vector<ExprP> arguments{first};
            while (Accept(",")) arguments.push_back(Expression());
            Expect(")");
            return std::make_shared<ModeCall>(token.Line, token.Text, arguments);
        }
        return Call(token);
    }

    std::shared_ptr<const ModeCall> Call(const ModeToken& name) {
        std::vector<ExprP> arguments;
        if (!Accept(")")) {
            do {
                arguments.push_back(Expression());
            } while (Accept(","));
            Expect(")");
        }
        return std::make_shared<ModeCall>(name.Line, name.Text, arguments);
    }

    // The rest of a set helper after its first expression.
    ExprP SetCall(const ModeToken& helper, ExprP first) {
        std::string bound = "seat";
        ExprP value = first;
        ExprP set;
        if (OverSets.count(helper.Text)) {
            set = AllSeats(first);
            value = nullptr;
        } else if (Accept("for")) {
            Expect("each");
            bound = Accept("seat") ? "seat" : NewName("the helper's seat");
            if (Accept("in")) set = AllSeats(Expression());
        }
        ExprP where = Accept("where") ? Expression() : nullptr;
        std::vector<ModeSortKey> keys;
        if ((helper.Text == "first" || helper.Text == "last" || helper.Text == "nth") && Accept("by")) {
            do {
                auto key = Expression();
                bool desc = Accept("desc");
                keys.push_back(ModeSortKey{key, desc});
            } while (Accept(","));
        }
        ExprP index;
        if (helper.Text == "nth") {
            if (!keys.empty()) {
                auto last = keys.back();
                keys.pop_back();
                if (last.Descending || keys.empty())
                    throw ModeCompileException(helper.Line, "nth takes its keys, then the place: nth(S where c by key, i)");
                index = last.Key;
            } else {
                Expect(",");
                index = Expression();
            }
        }
        Expect(")");
        return std::make_shared<ModeSetCall>(helper.Line, helper.Text, value, bound, where, set, keys, index);
    }
};

}  // namespace

namespace ModeParser {

const char* const SetValue = "(where)";

std::vector<ItemP> Parse(const std::vector<ModeToken>& tokens, const ModeMacros& macros) {
    Parser parser(tokens, macros);
    return parser.File();
}

LibraryItems Library(const std::vector<ModeToken>& tokens) {
    static const ModeMacros none;
    Parser parser(tokens, none);
    return parser.Library();
}

}  // namespace ModeParser

}  // namespace fzmode
