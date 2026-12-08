// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeOperators.cs, ModeMaths.cs and ModeNames.cs (with ModeTypes): the operators and functions, the cells, the
// game's square root, the file-level names and the constant folder.
#pragma once

#include <functional>

#include "common.h"

namespace fzmode {

struct ModeOperator {
    std::optional<ModeOp> IntOp;
    std::optional<ModeOp> RealOp;
    bool Compares;
    std::function<int(int, int)> FoldInt;      // empty: null
    std::function<int(float, float)> FoldReal;  // empty: null
};

namespace ModeOperators {
constexpr int NaN = 0x7FC00000;
int Cell(float value);
float Real(int cell);
int SeatBit(int seat);
int Divide(int a, int b);
int Remainder(int a, int b);
int Saturate(double value);
// (C# Dictionary<string, ModeOperator>: looked up by name; the order of the C# initializer)
const std::vector<std::pair<std::string, ModeOperator>>& BinaryList();
const ModeOperator* Binary(const std::string& op);  // null: none
struct Function {
    std::optional<ModeOp> IntOp;
    ModeOp RealOp;
    ModeType Result;
};
const std::vector<std::pair<std::string, Function>>& FunctionList();
const Function* Functions(const std::string& name);  // null: none
int FoldFunction(const std::string& function, ModeType type, int cell);
}  // namespace ModeOperators

namespace ModeMaths {
float GameSqrt(float x);
}

// ---- ModeNames.cs ----
enum class ModeNameKind { Const, Param, Global, SeatVariable, TeamVariable, Sub };

struct ModeDeclared {
    ModeNameKind Kind;
    ModeType Type;
    int Index;
    int Cell = 0;
    std::shared_ptr<const ModeParam> Param;  // null: none
    SubP Sub;                                // null: none
};

class ModeNames {
public:
    int Count(ModeNameKind kind) const;
    const ModeDeclared* Find(const std::string& name) const;  // null: not declared
    const ModeDeclared* Variable(const std::string& name, ModeNameKind kind) const;
    void Declare(int line, const std::string& name, ModeDeclared declared);
    struct Folded {
        ModeType Type;
        int Cell;
    };
    std::optional<Folded> Fold(const ModeExpr& expr) const;
    int Constant(const ModeExpr& expr, ModeType wanted, const std::string& what) const;

private:
    std::optional<Folded> FoldUnary(const ModeUnary& u) const;
    std::optional<Folded> FoldBinary(const ModeBinary& b) const;
    std::optional<Folded> FoldCall(const ModeCall& c) const;
    static Folded Apply(int line, const std::string& op, ModeType ta, int a, ModeType tb, int b);
    std::unordered_map<std::string, ModeDeclared> names_;
};

namespace ModeTypes {
std::string Name(ModeType type);
bool IsNumber(ModeType type);
void Require(const ModeExpr& at, ModeType type, ModeType wanted, const std::string& what);
// true on reals, false on ints, nullopt on cells compared as they are
std::optional<bool> Arithmetic(int line, const std::string& op, ModeType a, ModeType b, const ModeOperator& o);
ModeType FunctionResult(const ModeCall& c, ModeType argument, const ModeOperators::Function& f);
}  // namespace ModeTypes

}  // namespace fzmode
