// ModeOperators.cs, ModeMaths.cs, ModeNames.cs.
#include "operators.h"

#include <cmath>
#include <limits>

namespace fzmode {

namespace ModeOperators {

int Cell(float value) {
    if (std::isnan(value)) return NaN;
    int bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}
float Real(int cell) {
    float value;
    std::memcpy(&value, &cell, 4);
    return value;
}
static int Truth(bool value) { return value ? 1 : 0; }
int SeatBit(int seat) { return seat >= 0 && seat < ModeWords::Seats ? int(1u << seat) : 0; }
static int Wrap(int64_t v) { return int(uint32_t(uint64_t(v))); }
int Divide(int a, int b) { return b == 0 ? 0 : b == -1 ? Wrap(-int64_t(a)) : a / b; }
int Remainder(int a, int b) { return b == 0 || b == -1 ? 0 : a % b; }
int Saturate(double value) {
    return std::isnan(value) ? 0 : value >= 2147483648.0 ? std::numeric_limits<int>::max()
                               : value < -2147483648.0  ? std::numeric_limits<int>::min()
                                                        : int(value);
}

const std::vector<std::pair<std::string, ModeOperator>>& BinaryList() {
    static const std::vector<std::pair<std::string, ModeOperator>> list = {
        {"+", {ModeOp::IAdd, ModeOp::FAdd, false, [](int a, int b) { return Wrap(int64_t(a) + b); }, [](float a, float b) { return Cell(a + b); }}},
        {"-", {ModeOp::ISub, ModeOp::FSub, false, [](int a, int b) { return Wrap(int64_t(a) - b); }, [](float a, float b) { return Cell(a - b); }}},
        {"*", {ModeOp::IMul, ModeOp::FMul, false, [](int a, int b) { return Wrap(int64_t(a) * b); }, [](float a, float b) { return Cell(a * b); }}},
        {"/", {ModeOp::IDiv, ModeOp::FDiv, false, Divide, [](float a, float b) { return Cell(a / b); }}},
        {"%", {ModeOp::IMod, std::nullopt, false, Remainder, nullptr}},
        {"==", {ModeOp::IEq, ModeOp::FEq, true, [](int a, int b) { return Truth(a == b); }, [](float a, float b) { return Truth(a == b); }}},
        {"!=", {ModeOp::INe, ModeOp::FNe, true, [](int a, int b) { return Truth(a != b); }, [](float a, float b) { return Truth(a != b); }}},
        {"<", {ModeOp::ILt, ModeOp::FLt, true, [](int a, int b) { return Truth(a < b); }, [](float a, float b) { return Truth(a < b); }}},
        {"<=", {ModeOp::ILe, ModeOp::FLe, true, [](int a, int b) { return Truth(a <= b); }, [](float a, float b) { return Truth(a <= b); }}},
        {">", {ModeOp::IGt, ModeOp::FGt, true, [](int a, int b) { return Truth(a > b); }, [](float a, float b) { return Truth(a > b); }}},
        {">=", {ModeOp::IGe, ModeOp::FGe, true, [](int a, int b) { return Truth(a >= b); }, [](float a, float b) { return Truth(a >= b); }}},
        {"min", {ModeOp::IMin, ModeOp::FMin, false, [](int a, int b) { return a < b ? a : b; }, [](float a, float b) { return Cell(b < a ? b : a); }}},
        {"max", {ModeOp::IMax, ModeOp::FMax, false, [](int a, int b) { return a > b ? a : b; }, [](float a, float b) { return Cell(b > a ? b : a); }}},
    };
    return list;
}
const ModeOperator* Binary(const std::string& op) {
    for (auto& [name, o] : BinaryList())
        if (name == op) return &o;
    return nullptr;
}

const std::vector<std::pair<std::string, Function>>& FunctionList() {
    static const std::vector<std::pair<std::string, Function>> list = {
        {"abs", {ModeOp::IAbs, ModeOp::FAbs, ModeType::Real}},
        {"floor", {std::nullopt, ModeOp::Floor, ModeType::Int}},
        {"ceil", {std::nullopt, ModeOp::Ceil, ModeType::Int}},
        {"round", {std::nullopt, ModeOp::Round, ModeType::Int}},
        {"trunc", {std::nullopt, ModeOp::Trunc, ModeType::Int}},
        {"sqrt", {std::nullopt, ModeOp::FSqrt, ModeType::Real}},
    };
    return list;
}
const Function* Functions(const std::string& name) {
    for (auto& [n, f] : FunctionList())
        if (n == name) return &f;
    return nullptr;
}

int FoldFunction(const std::string& function, ModeType type, int cell) {
    if (type == ModeType::Int) {
        return function == "abs" ? (cell == std::numeric_limits<int>::min() ? cell : (cell < 0 ? -cell : cell))
                                 : FoldFunction(function, ModeType::Real, Cell(float(cell)));
    }
    float x = Real(cell);
    if (function == "abs") return cell & std::numeric_limits<int>::max();
    if (function == "floor") return Saturate(std::floor(double(x)));
    if (function == "ceil") return Saturate(std::ceil(double(x)));
    if (function == "round") return Saturate(std::round(double(x)));  // (AwayFromZero)
    if (function == "trunc") return Saturate(std::trunc(double(x)));
    return Cell(ModeMaths::GameSqrt(x));
}

}  // namespace ModeOperators

namespace ModeMaths {

static uint64_t Bits(double v) {
    uint64_t b;
    std::memcpy(&b, &v, 8);
    return b;
}
static double FromBits(uint64_t b) {
    double v;
    std::memcpy(&v, &b, 8);
    return v;
}

static const int RsqrtTable[32][2] = {
    {0x1a7e800, -0x568}, {0x17cb800, -0x4f3}, {0x1552800, -0x48d}, {0x130c000, -0x435},
    {0x10f2000, -0x3e7}, {0x0eff000, -0x3a2}, {0x0d2e000, -0x365}, {0x0b7c000, -0x32e},
    {0x09e5000, -0x2fc}, {0x0867000, -0x2d0}, {0x06ff000, -0x2a8}, {0x05ab800, -0x283},
    {0x046a000, -0x261}, {0x0339800, -0x243}, {0x0218800, -0x226}, {0x0105800, -0x20b},
    {0x3ffa000, -0x7a4}, {0x3c29000, -0x700}, {0x38aa000, -0x670}, {0x3572000, -0x5f2},
    {0x3279000, -0x584}, {0x2fb7000, -0x524}, {0x2d26000, -0x4cc}, {0x2ac0000, -0x47e},
    {0x2881000, -0x43a}, {0x2665000, -0x3fa}, {0x2468000, -0x3c2}, {0x2287000, -0x38e},
    {0x20c1000, -0x35e}, {0x1f12000, -0x332}, {0x1d79000, -0x30a}, {0x1bf4000, -0x2e6},
};

static double ApproximateRsqrt(double value) {
    uint64_t bits = Bits(value);
    uint64_t mantissa = bits & 0x000FFFFFFFFFFFFFull;
    int64_t exponent = int64_t(bits & 0x7FF0000000000000ull);
    uint64_t lsb = uint64_t(exponent) & 0x0010000000000000ull;
    exponent = (0x3FF0000000000000LL - ((exponent - 0x3FE0000000000000LL) / 2)) & 0x7FF0000000000000LL;
    uint32_t i = uint32_t((lsb | mantissa) >> 37);
    int based = RsqrtTable[i / 2048][0], dec = RsqrtTable[i / 2048][1];
    int sum = based + dec * int(i % 2048);
    return FromBits(uint64_t(exponent) | (uint64_t(int64_t(sum)) << 26));
}

static double Force25Bit(double value) {
    uint64_t bits = Bits(value);
    return FromBits((bits & 0xFFFFFFFFF8000000ull) + (bits & 0x0000000008000000ull));
}

static float SingleFma(double a, double c, double addend) {
    c = Force25Bit(c);
    double result = std::fma(a, c, addend);
    uint64_t bits = Bits(result);
    if ((bits & 0x1FFFFFFFull) == 0x10000000ull) {
        double aPrime = addend - result;
        double bPrime = result + aPrime;
        double error = std::fma(a, c, aPrime) + (addend - bPrime);
        if (error != 0.0) result = FromBits((error > 0.0) == (result > 0.0) ? bits + 1 : bits - 1);
    }
    return float(result);
}

float GameSqrt(float x) {
    if (std::isnan(x) || (std::isinf(x) && x > 0)) return x;
    if (!(x > 0) || !std::isnormal(x)) return 0;
    float half = float(0.5 * double(x));
    double y = ApproximateRsqrt(double(x));
    for (int i = 0; i < 2; i++) {
        float square = float(y * Force25Bit(y));
        float step = -SingleFma(double(square), double(half), -1.5);
        y = double(float(y * double(step)));
    }
    return float(y * double(x));
}

}  // namespace ModeMaths

// ---- ModeNames ----

int ModeNames::Count(ModeNameKind kind) const {
    int n = 0;
    for (auto& [name, d] : names_)
        if (d.Kind == kind) n++;
    return n;
}
const ModeDeclared* ModeNames::Find(const std::string& name) const {
    auto it = names_.find(name);
    return it == names_.end() ? nullptr : &it->second;
}
const ModeDeclared* ModeNames::Variable(const std::string& name, ModeNameKind kind) const {
    auto found = Find(name);
    return found && found->Kind == kind ? found : nullptr;
}
void ModeNames::Declare(int line, const std::string& name, ModeDeclared declared) {
    auto it = names_.find(name);
    if (it != names_.end()) {
        throw ModeCompileException(line, it->second.Kind == ModeNameKind::Sub && it->second.Index == -1
                                             ? "'" + name + "' is a sub of the standard library's: name yours otherwise"
                                             : "'" + name + "' is already declared");
    }
    names_.emplace(name, std::move(declared));
}

std::optional<ModeNames::Folded> ModeNames::Fold(const ModeExpr& expr) const {
    if (auto l = As<ModeLiteral>(&expr)) return Folded{l->Type, l->Bits};
    if (auto n = As<ModeName>(&expr)) {
        auto c = Find(n->Name);
        if (c && c->Kind == ModeNameKind::Const) return Folded{c->Type, c->Cell};
        return std::nullopt;
    }
    if (auto u = As<ModeUnary>(&expr)) return FoldUnary(*u);
    if (auto b = As<ModeBinary>(&expr)) return FoldBinary(*b);
    if (auto c = As<ModeCall>(&expr)) return FoldCall(*c);
    return std::nullopt;
}

int ModeNames::Constant(const ModeExpr& expr, ModeType wanted, const std::string& what) const {
    auto folded = Fold(expr);
    if (!folded) throw ModeCompileException(expr.Line, what + " must be a constant");
    auto [type, cell] = *folded;
    if (type == wanted) return cell;
    if (type == ModeType::Int && wanted == ModeType::Real) return ModeOperators::Cell(float(cell));
    if (type == ModeType::Seat && wanted == ModeType::Seats) return ModeOperators::SeatBit(cell);
    throw ModeCompileException(expr.Line, what + " is " + ModeTypes::Name(wanted) + ", not " + ModeTypes::Name(type));
}

std::optional<ModeNames::Folded> ModeNames::FoldUnary(const ModeUnary& u) const {
    auto f = Fold(*u.Operand);
    if (!f) return std::nullopt;
    auto [type, cell] = *f;
    if (u.Operator == "not" && type == ModeType::Bool) return Folded{type, cell == 0 ? 1 : 0};
    if (u.Operator == "-" && type == ModeType::Int) return Folded{type, int(0u - uint32_t(cell))};
    if (u.Operator == "-" && type == ModeType::Real) return Folded{type, int(uint32_t(cell) ^ 0x80000000u)};
    throw ModeCompileException(u.Line, "'" + u.Operator + "' does not take " + ModeTypes::Name(type));
}

std::optional<ModeNames::Folded> ModeNames::FoldBinary(const ModeBinary& b) const {
    auto fa = Fold(*b.Left);
    if (!fa) return std::nullopt;
    auto fb = Fold(*b.Right);
    if (!fb) return std::nullopt;
    auto [ta, a] = *fa;
    auto [tb, c] = *fb;
    if (b.Operator == "in" || ta == ModeType::Seats || tb == ModeType::Seats) return std::nullopt;
    if (b.Operator == "and" || b.Operator == "or") {
        ModeTypes::Require(*b.Left, ta, ModeType::Bool, "'" + b.Operator + "'");
        ModeTypes::Require(*b.Right, tb, ModeType::Bool, "'" + b.Operator + "'");
        return Folded{ModeType::Bool, b.Operator == "and" ? (a & c) : (a | c)};
    }
    return Apply(b.Line, b.Operator, ta, a, tb, c);
}

ModeNames::Folded ModeNames::Apply(int line, const std::string& op, ModeType ta, int a, ModeType tb, int b) {
    auto o = ModeOperators::Binary(op);
    if (!o) throw ModeInternalError("KeyNotFoundException", "The given key '" + op + "' was not present in the dictionary.");
    auto real = ModeTypes::Arithmetic(line, op, ta, tb, *o);
    if (!real) return {ModeType::Bool, o->FoldInt(a, b)};
    if (*real) {
        float x = ta == ModeType::Int ? float(a) : ModeOperators::Real(a);
        float y = tb == ModeType::Int ? float(b) : ModeOperators::Real(b);
        return {o->Compares ? ModeType::Bool : ModeType::Real, o->FoldReal(x, y)};
    }
    return {o->Compares ? ModeType::Bool : ModeType::Int, o->FoldInt(a, b)};
}

std::optional<ModeNames::Folded> ModeNames::FoldCall(const ModeCall& c) const {
    if (c.Function != "min" && c.Function != "max" && !ModeOperators::Functions(c.Function)) return std::nullopt;
    std::vector<Folded> arguments;
    bool all = true;
    for (auto& a : c.Arguments) {  // (every argument folded first, as the C#'s Select(Fold).ToList())
        auto f = Fold(*a);
        if (!f) all = false;
        else arguments.push_back(*f);
    }
    if (!all) return std::nullopt;
    if ((c.Function == "min" || c.Function == "max") && arguments.size() >= 2) {
        auto [type, cell] = arguments[0];
        for (size_t i = 1; i < arguments.size(); i++) {
            auto r = Apply(c.Line, c.Function, type, cell, arguments[i].Type, arguments[i].Cell);
            type = r.Type;
            cell = r.Cell;
        }
        return Folded{type, cell};
    }
    auto f = ModeOperators::Functions(c.Function);
    if (f && arguments.size() == 1) {
        auto [type, cell] = arguments[0];
        auto result = ModeTypes::FunctionResult(c, type, *f);
        return Folded{result, ModeOperators::FoldFunction(c.Function, type, cell)};
    }
    throw ModeCompileException(c.Line, "'" + c.Function + "' is not a function of api " + ModeWords::ApiVersion + ", or not with " +
                                           Str(int64_t(arguments.size())) + " arguments");
}

// ---- ModeTypes ----
namespace ModeTypes {

std::string Name(ModeType type) {
    switch (type) {
    case ModeType::Int: return "an int";
    case ModeType::Real: return "a real";
    case ModeType::Bool: return "a bool";
    case ModeType::Seat: return "a seat";
    case ModeType::Seats: return "a set of seats";
    default: return "a vec";
    }
}
bool IsNumber(ModeType type) { return type == ModeType::Int || type == ModeType::Real; }
void Require(const ModeExpr& at, ModeType type, ModeType wanted, const std::string& what) {
    if (type != wanted) throw ModeCompileException(at.Line, what + " takes " + Name(wanted) + ", not " + Name(type));
}
std::optional<bool> Arithmetic(int line, const std::string& op, ModeType a, ModeType b, const ModeOperator& o) {
    if (IsNumber(a) && IsNumber(b)) {
        bool real = a == ModeType::Real || b == ModeType::Real;
        if (real && !o.RealOp) throw ModeCompileException(line, "'" + op + "' takes whole numbers: use floor, ceil, round or trunc first");
        return real;
    }
    if (a == b && (op == "==" || op == "!=")) return std::nullopt;
    throw ModeCompileException(line, a == b ? "'" + op + "' does not take " + Name(a)
                                            : "'" + op + "' cannot put " + Name(a) + " with " + Name(b));
}
ModeType FunctionResult(const ModeCall& c, ModeType argument, const ModeOperators::Function& f) {
    if (!IsNumber(argument)) throw ModeCompileException(c.Line, c.Function + " takes a number, not " + Name(argument));
    if (argument == ModeType::Int && f.Result == ModeType::Int)
        throw ModeCompileException(c.Line, c.Function + " takes a real: its argument is already an int");
    return c.Function == "abs" ? argument : f.Result;
}

}  // namespace ModeTypes

}  // namespace fzmode
