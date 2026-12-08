// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The fzmode compiler's shared parts: the C# compiler's (external/protocol net/src/Online.Protocol/Modes) types, its
// syntax tree, its exceptions and the .NET formatting the messages use. The port follows the C# file for file and name
// for name (a C# record is a struct of the same fields, a static class a namespace), so that the two read side by side.
// Inside the library a compile error is thrown (ModeCompileException) as the C# throws it; the C entry point
// (fzmode.cpp) catches everything, and no exception crosses it.
#pragma once

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fzmode {

// ---- ModeType.cs ----
enum class ModeType { Int, Real, Bool, Seat, Seats, Vec };

struct ModeArgument {
    std::string Name;
    ModeType Type;
    double Least;
    double Most;
    std::optional<double> Default;
    std::optional<int> On;
    std::optional<int> Always;
};

// ---- ModeSyntax.cs's ModeScope; ModePackage.cs's ModeParamKind ----
enum class ModeScope { Global, Seat, Team };
enum class ModeParamKind : uint8_t { Number = 0, Delay = 1, Switch = 2, Choice = 3 };

}  // namespace fzmode

namespace fzmode {
#include "gen/fzmode_tables.g.h"
}  // namespace fzmode

namespace fzmode {

// ---- exceptions ----
// A mode file that does not compile (ModeLexer.cs's ModeCompileException): the line and the author's message.
struct ModeCompileException {
    int Line;
    std::string Message;
    ModeCompileException(int line, std::string message) : Line(line), Message(std::move(message)) {}
};

// What the C# would throw past Compile's catch (InvalidOperationException, InvalidDataException, OverflowException,
// KeyNotFoundException ...): the compile fails with this as an internal error. Type is the C# exception's name.
struct ModeInternalError {
    std::string Type;
    std::string Message;
    ModeInternalError(std::string type, std::string message) : Type(std::move(type)), Message(std::move(message)) {}
};

// ---- .NET's text (format.cpp) ----
// int/long as C#'s ToString (invariant).
std::string Str(int64_t value);
// float.ToString() / double.ToString() invariant: the shortest round-trip digits, scientific ("1E+15", "1E-05")
// when the exponent is 9 or more (a float; 17 a double) or below -4; "NaN", "Infinity", "-Infinity", "-0".
std::string NetFloat(float value);
std::string NetDouble(double value);
// UTF-8 <-> UTF-16 (C#'s strings); invalid UTF-8 becomes U+FFFD as Encoding.UTF8 reads it; a lone surrogate becomes
// U+FFFD as Encoding.UTF8 writes it.
std::u16string Utf16(const std::string& utf8);
std::string Utf8(const std::u16string& utf16);
// A C# string's Length (UTF-16 code units) of a UTF-8 string.
int Length16(const std::string& utf8);
// C#'s char-level helpers on UTF-16 units (ASCII and Latin-1 exactly as .NET; others by the Unicode category .NET
// gives, as far as format.cpp's table has it).
bool IsAsciiLetter(char16_t c);
bool IsAsciiDigit(char16_t c);
// string.Trim() (Unicode white space) and Trim(' ').
std::string TrimWhite(const std::string& s);
std::string TrimSpaces(const std::string& s);
// string.Join(sep, parts).
std::string Join(const std::string& separator, const std::vector<std::string>& parts);
bool StartsWith(const std::string& s, const std::string& prefix);
bool EndsWith(const std::string& s, const std::string& suffix);
bool Contains(const std::string& s, const std::string& part);

// ---- ModeLexer.cs's token ----
enum class ModeTokenKind { Name, Whole, Fraction, Time, Text, Version, Symbol, End };

struct ModeToken {
    ModeTokenKind Kind;
    std::string Text;
    int Line;
    int64_t Whole = 0;
    float Real = 0;
    bool Is(const std::string& text) const {
        return (Kind == ModeTokenKind::Name || Kind == ModeTokenKind::Symbol) && Text == text;
    }
    bool operator==(const ModeToken& o) const {
        // (a record's equality: a float compared by Equals, NaN equal to NaN)
        return Kind == o.Kind && Text == o.Text && Line == o.Line && Whole == o.Whole &&
               (Real == o.Real || (Real != Real && o.Real != o.Real));
    }
};

// ---- ModeLimits.cs ----
namespace ModeLimits {
constexpr int MostNesting = 64;
constexpr int MostExpandedTokens = 1 << 16;
constexpr int64_t MostWritten = int64_t(1) << 18;
ModeCompileException TooDeep(int line);
}  // namespace ModeLimits

// ---- ModeSyntax.cs: the tree. Nodes are shared and immutable; a C# `x is ModeLiteral l` is As<ModeLiteral>(x). ----
struct ModeExpr;
struct ModeStatement;
struct ModeItem;
using ExprP = std::shared_ptr<const ModeExpr>;
using StmtP = std::shared_ptr<const ModeStatement>;
using ItemP = std::shared_ptr<const ModeItem>;

template <class T, class P>
inline const T* As(const std::shared_ptr<P>& p) {
    return dynamic_cast<const T*>(p.get());
}
template <class T, class P>
inline const T* As(const P* p) {
    return dynamic_cast<const T*>(p);
}

struct ModeExpr {
    int Line;
    explicit ModeExpr(int line) : Line(line) {}
    virtual ~ModeExpr() = default;
    // The levels of this tree, itself counted (ModeLimits): worked out as each node is made (a constructor throws
    // TooDeep past the limit).
    virtual int Depth() const { return 1; }
};
namespace ModeLimits {
int Depth(int line, const std::vector<const ModeExpr*>& parts);
}

struct ModeLiteral final : ModeExpr {
    ModeType Type;
    int Bits;
    std::string Text;
    bool Time;
    ModeLiteral(int line, ModeType type, int bits, std::string text, bool time = false)
        : ModeExpr(line), Type(type), Bits(bits), Text(std::move(text)), Time(time) {}
};
struct ModeName final : ModeExpr {
    std::string Name;
    ModeName(int line, std::string name) : ModeExpr(line), Name(std::move(name)) {}
};
struct ModeField final : ModeExpr {
    ExprP Target;
    std::string Field;
    int depth;
    ModeField(int line, ExprP target, std::string field)
        : ModeExpr(line), Target(std::move(target)), Field(std::move(field)), depth(ModeLimits::Depth(line, {Target.get()})) {}
    int Depth() const override { return depth; }
};
struct ModeUnary final : ModeExpr {
    std::string Operator;
    ExprP Operand;
    int depth;
    ModeUnary(int line, std::string op, ExprP operand)
        : ModeExpr(line), Operator(std::move(op)), Operand(std::move(operand)), depth(ModeLimits::Depth(line, {Operand.get()})) {}
    int Depth() const override { return depth; }
};
struct ModeBinary final : ModeExpr {
    std::string Operator;
    ExprP Left, Right;
    int depth;
    ModeBinary(int line, std::string op, ExprP left, ExprP right)
        : ModeExpr(line), Operator(std::move(op)), Left(std::move(left)), Right(std::move(right)),
          depth(ModeLimits::Depth(line, {Left.get(), Right.get()})) {}
    int Depth() const override { return depth; }
};
inline std::vector<const ModeExpr*> Raw(const std::vector<ExprP>& list) {
    std::vector<const ModeExpr*> out;
    for (auto& e : list) out.push_back(e.get());
    return out;
}
struct ModeCall final : ModeExpr {
    std::string Function;
    std::vector<ExprP> Arguments;
    int depth;
    ModeCall(int line, std::string function, std::vector<ExprP> arguments)
        : ModeExpr(line), Function(std::move(function)), Arguments(std::move(arguments)),
          depth(ModeLimits::Depth(line, Raw(Arguments))) {}
    int Depth() const override { return depth; }
};
struct ModeSortKey {
    ExprP Key;
    bool Descending;
};
// count(S where c), first/last/nth(S where c by key[, i]), min/max/sum/any/all(e for each NAME in S where c).
struct ModeSetCall final : ModeExpr {
    std::string Helper;
    ExprP Value;  // null: none
    std::string Bound;
    ExprP Where;  // null: none
    ExprP Set;    // null: none
    std::optional<std::vector<ModeSortKey>> Keys;
    ExprP Index;  // null: none
    int depth;
    ModeSetCall(int line, std::string helper, ExprP value, std::string bound, ExprP where, ExprP set = nullptr,
                std::optional<std::vector<ModeSortKey>> keys = std::nullopt, ExprP index = nullptr)
        : ModeExpr(line), Helper(std::move(helper)), Value(std::move(value)), Bound(std::move(bound)), Where(std::move(where)),
          Set(std::move(set)), Keys(std::move(keys)), Index(std::move(index)), depth(0) {
        std::vector<const ModeExpr*> parts = {Value.get(), Where.get(), Set.get(), Index.get()};
        if (Keys)
            for (auto& k : *Keys) parts.push_back(k.Key.get());
        depth = ModeLimits::Depth(line, parts);
    }
    int Depth() const override { return depth; }
};
struct ModeTagLook {
    std::optional<float> SizeMin, SizeMax, Range;
    bool operator==(const ModeTagLook& o) const { return SizeMin == o.SizeMin && SizeMax == o.SizeMax && Range == o.Range; }
};
// The quoted text of `tag s, "TEXT"`, with tag's settings after it when it has them (Look: null when none).
struct ModeTagText final : ModeExpr {
    std::string Text;
    std::optional<ModeTagLook> Look;
    ModeTagText(int line, std::string text, std::optional<ModeTagLook> look = std::nullopt)
        : ModeExpr(line), Text(std::move(text)), Look(std::move(look)) {}
};

struct ModeStatement {
    int Line;
    explicit ModeStatement(int line) : Line(line) {}
    virtual ~ModeStatement() = default;
};
struct ModeLocal final : ModeStatement {
    ModeType Type;
    std::string Name;
    ExprP Value;  // null: none
    ModeLocal(int line, ModeType type, std::string name, ExprP value)
        : ModeStatement(line), Type(type), Name(std::move(name)), Value(std::move(value)) {}
};
struct ModeAssign final : ModeStatement {
    ExprP Target;
    std::string Operator;
    ExprP Value;
    ModeAssign(int line, ExprP target, std::string op, ExprP value)
        : ModeStatement(line), Target(std::move(target)), Operator(std::move(op)), Value(std::move(value)) {}
};
struct ModeIf final : ModeStatement {
    ExprP Condition;
    std::vector<StmtP> Then;
    std::optional<std::vector<StmtP>> Else;
    ModeIf(int line, ExprP condition, std::vector<StmtP> then, std::optional<std::vector<StmtP>> otherwise)
        : ModeStatement(line), Condition(std::move(condition)), Then(std::move(then)), Else(std::move(otherwise)) {}
};
struct ModeForEach final : ModeStatement {
    std::string Bound;
    ExprP Where;  // null: none
    std::vector<ModeSortKey> Keys;
    std::vector<StmtP> Body;
    ExprP Set;  // null: the race's seats
    ModeForEach(int line, std::string bound, ExprP where, std::vector<ModeSortKey> keys, std::vector<StmtP> body, ExprP set = nullptr)
        : ModeStatement(line), Bound(std::move(bound)), Where(std::move(where)), Keys(std::move(keys)), Body(std::move(body)),
          Set(std::move(set)) {}
};
struct ModeRepeat final : ModeStatement {
    ExprP Count;
    std::vector<StmtP> Body;
    ModeRepeat(int line, ExprP count, std::vector<StmtP> body) : ModeStatement(line), Count(std::move(count)), Body(std::move(body)) {}
};
struct ModeActionStatement final : ModeStatement {
    std::string Action;
    std::vector<ExprP> Arguments;
    ModeActionStatement(int line, std::string action, std::vector<ExprP> arguments)
        : ModeStatement(line), Action(std::move(action)), Arguments(std::move(arguments)) {}
};
// wait t; / wait t abort when c; / wait t restart when c; (Kind "", "abort" or "restart")
struct ModeWait final : ModeStatement {
    ExprP Steps;
    std::string Kind;
    ExprP Condition;  // null: none
    ModeWait(int line, ExprP steps, std::string kind, ExprP condition)
        : ModeStatement(line), Steps(std::move(steps)), Kind(std::move(kind)), Condition(std::move(condition)) {}
};
struct ModeCallStatement final : ModeStatement {
    std::shared_ptr<const ModeCall> Call;
    ModeCallStatement(int line, std::shared_ptr<const ModeCall> call) : ModeStatement(line), Call(std::move(call)) {}
};
struct ModeReturn final : ModeStatement {
    ExprP Value;  // null: none
    ModeReturn(int line, ExprP value) : ModeStatement(line), Value(std::move(value)) {}
};

struct ModeItem {
    int Line;
    explicit ModeItem(int line) : Line(line) {}
    virtual ~ModeItem() = default;
};
struct ModeHeaderItem final : ModeItem {
    std::string Name;
    std::optional<std::string> Api;
    int ApiLine;
    std::string Badge;
    std::string About;
    ModeHeaderItem(int line, std::string name, std::optional<std::string> api, int apiLine, std::string badge, std::string about)
        : ModeItem(line), Name(std::move(name)), Api(std::move(api)), ApiLine(apiLine), Badge(std::move(badge)), About(std::move(about)) {}
};
struct ModeParamItem final : ModeItem {
    std::string Name;
    std::string Label;
    ModeParamKind Kind;
    std::shared_ptr<const ModeLiteral> Least, Most, Step, Default;  // null: left out
    std::vector<std::string> Choices;
    std::optional<std::string> DefaultChoice;
    std::optional<std::string> Or;
    ModeParamItem(int line, std::string name, std::string label, ModeParamKind kind, std::shared_ptr<const ModeLiteral> least,
                  std::shared_ptr<const ModeLiteral> most, std::shared_ptr<const ModeLiteral> step,
                  std::shared_ptr<const ModeLiteral> defaultValue, std::vector<std::string> choices,
                  std::optional<std::string> defaultChoice, std::optional<std::string> orValue = std::nullopt)
        : ModeItem(line), Name(std::move(name)), Label(std::move(label)), Kind(kind), Least(std::move(least)), Most(std::move(most)),
          Step(std::move(step)), Default(std::move(defaultValue)), Choices(std::move(choices)), DefaultChoice(std::move(defaultChoice)),
          Or(std::move(orValue)) {}
};
struct ModeSetupArgument {
    int Line;
    std::string Name;
    ExprP Value;
};
struct ModeSetupRow {
    int Line;
    std::string Key;
    ExprP Value;  // null: none
};
struct ModeSetupItem final : ModeItem {
    std::string Word;
    std::vector<ModeSetupArgument> Arguments;
    std::optional<std::vector<ModeSetupRow>> Table;
    ModeSetupItem(int line, std::string word, std::vector<ModeSetupArgument> arguments,
                  std::optional<std::vector<ModeSetupRow>> table = std::nullopt)
        : ModeItem(line), Word(std::move(word)), Arguments(std::move(arguments)), Table(std::move(table)) {}
};
struct ModeConstItem final : ModeItem {
    ModeType Type;
    std::string Name;
    ExprP Value;
    ModeConstItem(int line, ModeType type, std::string name, ExprP value)
        : ModeItem(line), Type(type), Name(std::move(name)), Value(std::move(value)) {}
};
struct ModeVariableItem final : ModeItem {
    ModeScope Scope;
    ModeType Type;
    std::string Name;
    ExprP Value;  // null: none
    ModeVariableItem(int line, ModeScope scope, ModeType type, std::string name, ExprP value)
        : ModeItem(line), Scope(scope), Type(type), Name(std::move(name)), Value(std::move(value)) {}
};
struct ModeBoardItem final : ModeItem {
    ModeScope Scope;
    std::string Name;
    std::string Label;
    std::vector<std::string> Words;
    ModeBoardItem(int line, ModeScope scope, std::string name, std::string label, std::vector<std::string> words)
        : ModeItem(line), Scope(scope), Name(std::move(name)), Label(std::move(label)), Words(std::move(words)) {}
};
struct ModeSubParam {
    ModeType Type;
    std::string Name;
};
struct ModeSubItem final : ModeItem {
    std::optional<ModeType> Returns;
    std::string Name;
    std::vector<ModeSubParam> Params;
    std::vector<StmtP> Body;
    ModeSubItem(int line, std::optional<ModeType> returns, std::string name, std::vector<ModeSubParam> params, std::vector<StmtP> body)
        : ModeItem(line), Returns(returns), Name(std::move(name)), Params(std::move(params)), Body(std::move(body)) {}
};
using SubP = std::shared_ptr<const ModeSubItem>;
struct ModeTimeArgument final : ModeItem {
    std::string Macro;
    ExprP Value;
    ModeTimeArgument(int line, std::string macro, ExprP value) : ModeItem(line), Macro(std::move(macro)), Value(std::move(value)) {}
};
struct ModeRuleItem final : ModeItem {
    std::string Label;
    std::string Event;
    std::optional<std::string> Bound;
    std::vector<ExprP> Whens;
    std::vector<ExprP> Whiles;
    std::vector<StmtP> Body;
    std::optional<std::string> Second;
    ModeRuleItem(int line, std::string label, std::string event, std::optional<std::string> bound, std::vector<ExprP> whens,
                 std::vector<ExprP> whiles, std::vector<StmtP> body, std::optional<std::string> second = std::nullopt)
        : ModeItem(line), Label(std::move(label)), Event(std::move(event)), Bound(std::move(bound)), Whens(std::move(whens)),
          Whiles(std::move(whiles)), Body(std::move(body)), Second(std::move(second)) {}
};

// ---- ModePackage.cs's records ----
struct ModeParam {
    std::string Name;
    std::string Label;
    ModeParamKind Kind;
    ModeType Type;
    int Least, Most, Step, Default;
    std::vector<std::string> Choices;
    std::optional<std::string> Or;
    std::string Unit;
    std::string Rule;
    static constexpr int OptionalBit = 0x80;
    std::optional<int> Unset() const { return Or ? std::optional<int>(Most) : std::nullopt; }
    int Top() const;
    bool StatesNothing(int value) const { return Or && value == Most; }
    bool Holds(int value) const;
    bool Fits(int value) const;
};
struct ModeSetupValue {
    bool FromParam;
    int Value;
    bool operator==(const ModeSetupValue& o) const { return FromParam == o.FromParam && Value == o.Value; }
};
struct ModeSetupWord {
    ModeSetup Id;
    std::vector<ModeSetupValue> Arguments;
};
struct ModeLobbyWord {
    ModeSetup Id;
    std::vector<ModeSetupValue> Values;
    std::optional<std::string> Text;
};
struct ModeRule {
    std::string Label;
    ModeEvent Event;
    int Locals;
    uint32_t When, While, Body;
    static constexpr uint32_t None = 0xFFFFFFFFu;
};
struct ModeBoardLine {
    ModeScope Scope;
    ModeType Type;
    int Word;
    std::string Label;
    std::vector<std::string> Words;
};
struct ModeTagLookValues {
    float Range, SizeMin, SizeMax;
    // (a record's equality: float.Equals, NaN equal to NaN)
    bool operator==(const ModeTagLookValues& o) const {
        auto eq = [](float a, float b) { return a == b || (a != a && b != b); };
        return eq(Range, o.Range) && eq(SizeMin, o.SizeMin) && eq(SizeMax, o.SizeMax);
    }
    bool operator!=(const ModeTagLookValues& o) const { return !(*this == o); }
};

// ---- ModePackage.cs's ModeBytes: big-endian bytes. U8/U16 throw (an OverflowException) out of range. ----
class ModeBytes {
public:
    int Count() const { return int(bytes_.size()); }
    void Bytes(const uint8_t* data, size_t n) { bytes_.insert(bytes_.end(), data, data + n); }
    void Bytes(const std::vector<uint8_t>& data) { bytes_.insert(bytes_.end(), data.begin(), data.end()); }
    void U8(int value);
    void U16(int value);
    void I32(int value);
    void U32(uint32_t value);
    void Truncate(int count) { bytes_.resize(size_t(count)); }
    void Patch(int at, uint32_t value);
    void Text(const std::string& utf8);
    template <class F>
    void Section(const char* tag, F write) {
        ModeBytes content;
        write(content);
        Bytes(reinterpret_cast<const uint8_t*>(tag), 4);
        U32(uint32_t(content.Count()));
        Bytes(content.bytes_);
    }
    const std::vector<uint8_t>& ToArray() const { return bytes_; }
    uint8_t operator[](int i) const { return bytes_[size_t(i)]; }

private:
    std::vector<uint8_t> bytes_;
};

}  // namespace fzmode
