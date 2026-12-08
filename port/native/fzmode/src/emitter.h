// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeEmitter.cs, ModeEmitter.Expressions.cs, ModeEmitter.Statements.cs: a file's rules type-checked and written as
// bytecode, with the static budget (owner: emitter*.cpp). The public part is what ModeCompiler uses.
#pragma once

#include <functional>
#include <unordered_map>

#include "operators.h"

namespace fzmode {

class ModeEmitter {
public:
    ModeEmitter(ModeNames& names, std::vector<std::string>& warnings) : names(names), warnings(warnings) {}

    // The file's rule set (its api): a choice's value of a later one is refused.
    int Api = 0x7FFFFFFF;

    // The actions the rules written so far use, each with the line of its first use.
    std::map<ModeAction, int> Used;
    std::vector<std::string> TagTexts;
    std::vector<ModeTagLookValues> TagLooks;
    std::vector<std::string> SayTexts;
    bool UsesGaps = false;
    struct Written_ {
        float Value;
        int Line;
    };
    std::optional<Written_> MostSpeedWritten;
    std::optional<Written_> MostMaxSpeedWritten;

    int64_t Cost = 0;
    void Count(int64_t operations) { Cost += operations; }
    std::vector<uint8_t> Code() const { return _code.ToArray(); }

    struct RuleResult {
        ModeRule Rule;
        bool Waits;
    };
    RuleResult Rule(const ModeRuleItem& item, ModeEvent id, bool bindsSeat, std::optional<ModeType> second = std::nullopt);

    // ---- the rest: emitter*.cpp's own ----
private:
    ModeNames& names;
    std::vector<std::string>& warnings;
    ModeBytes _code;

    // ---- ModeEmitter.cs ----
    static constexpr int64_t MostMultiplier = int64_t(1) << 28;
    struct Local {
        std::string Name;
        ModeType Type;
        int Slot;
        bool Fixed;
    };
    struct Sub_ {
        std::string Name;
        std::optional<ModeType> Type;
        std::optional<Local> Value;
        std::vector<int> Jumps;
    };
    std::vector<Local> _locals;
    // The seats a bare read names (racing for seat.racing): the loops' seats, the innermost last.
    std::vector<Local> _implicit;
    int _high = 0;
    int64_t _multiplier = 1;
    int _seatLoops = 0;
    int _sorts = 0;
    int _scope = 0;
    int _noWait = 0;
    bool _waits = false;
    std::vector<Sub_> _subs;
    int _nesting = 0;
    int64_t _written = 0;
    // The types found so far in this rule, by node (the C#'s ReferenceEqualityComparer).
    std::unordered_map<const ModeExpr*, ModeType> _types;
    // The nodes the emitter makes itself (a rule's joined conditions, an action's left-out arguments): kept alive so that
    // no other node takes an address _types knows.
    std::vector<ExprP> _made;
    std::optional<std::string> _perStep;
    bool _gameStart = false;
    int _line = 0;

    void Written(const std::string& word, const ModeAssign& assign);
    uint32_t Here() const { return uint32_t(_code.Count()); }
    uint32_t Condition(const std::vector<ExprP>& conditions);
    void Op(ModeOp op, std::initializer_list<int64_t> operands = {});
    void Push(int cell) { Op(ModeOp::Push, {cell}); }
    void In(int line);
    int JumpAhead(ModeOp op);
    void Land(int jump) { _code.Patch(jump, Here()); }
    Local Declare(int line, const std::string& name, ModeType type, bool isFixed = false);
    static int Width(ModeType type) { return type == ModeType::Vec ? 3 : 1; }
    int Slots() const { return _locals.empty() ? 0 : _locals.back().Slot + Width(_locals.back().Type); }
    Local Temporary(int line, ModeType type, const std::string& name = "", bool isFixed = true);
    void StoreTo(const Local& local);
    void LoadFrom(const Local& local);
    Local Spill(int line, ModeType type);
    Local Bind(int line, const std::string& bound);
    void Free(int mark) { _locals.resize(size_t(mark)); }
    std::optional<Local> FindLocal(const std::string& name) const;
    void Loop(int64_t iterations, const std::function<std::vector<int>()>& test, const std::function<void()>& body);
    static int64_t Times(int64_t outer, int64_t iterations);
    void Seats(int line, const std::string& bound, const ModeExpr* where, const std::function<void(const Local&)>& body,
               bool implicitReads, const ModeExpr* set = nullptr);

    // ---- ModeEmitter.Expressions.cs ----
    ModeType Emit(const ModeExpr& expr);
    ModeType TypeOf(const ModeExpr& expr);
    void Value(const ModeExpr& expr, ModeType wanted, const std::string& what);
    ModeType Literal(const ModeLiteral& literal);
    ModeType Name(const ModeName& name);
    bool IsRace(const ModeExpr& target) const;
    ModeType Field(const ModeField& field);
    ModeType StatRead(const ModeExpr& seat, const std::string& name, const ModeField& field);
    static std::string StatNames();
    ModeType Unary(const ModeUnary& unary);
    ModeType Binary(const ModeBinary& binary);
    ModeType Sets(const ModeBinary& binary, ModeType left, ModeType right);
    ModeType Vecs(const ModeBinary& binary, ModeType left, ModeType right);
    Local Spilled(const ModeExpr& expr, ModeType type);
    void Dot(const ModeExpr& a, const ModeExpr* b);
    ModeType VecCall(const ModeCall& call);
    void Cross(const ModeExpr& a, const ModeExpr& b);
    ModeType Key(const ModeExpr& key);
    void Operand(const ModeExpr& expr, bool real);
    ModeType Call(const ModeCall& call);
    ModeType SetCall(const ModeSetCall& call);
    ModeType Number(const ModeExpr& value, const std::string& what);
    ModeType Gather(const ModeSetCall& call, const Local& gathered, int start, const std::function<ModeType(const ModeExpr*)>& each);
    ModeType Extreme(const ModeSetCall& call, const Local& gathered);
    ModeType Pick(const ModeSetCall& call);

    // ---- ModeEmitter.Statements.cs ----
    void Statements(const std::vector<StmtP>& statements);
    void Statement(const ModeStatement& statement);
    void LocalStatement(const ModeLocal& local);
    void Zero(ModeType type);
    static std::string ModeTypeWord(ModeType type);
    void Assign(const ModeAssign& assign);
    void Work(const ModeAssign& assign, ModeType type, const std::string& what, const std::function<void()>& load);
    void AssignField(const ModeAssign& assign, const ModeField& field);
    void If(const ModeIf& branch);
    void Sorted(const ModeForEach& loop);
    void Repeat(const ModeRepeat& repeat);
    void Act(const ModeActionStatement& statement);
    int TagText(const ModeExpr& expr, const std::string& word);
    ModeTagLookValues TagLook(const ModeTagText& text);
    int MapChar(const ModeExpr& expr);
    int SayText(const ModeExpr& expr);
    void Choice(const ModeExpr& expr, const std::string& choice, const std::string& what);
    void Wait(const ModeWait& wait);
    std::optional<ModeType> Inline(const ModeCall& call, bool statement);
    void Return(const ModeReturn& back);

public:
    // ModeEmitter.Statements.cs's map_char shapes (internal static in the C#).
    static const std::vector<std::string> MapSymbols;
    static constexpr int MapShapes = 0x110000;
};

}  // namespace fzmode
