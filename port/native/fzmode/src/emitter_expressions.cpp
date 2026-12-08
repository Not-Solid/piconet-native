// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeEmitter.Expressions.cs: each writes code that leaves its value on the stack, and gives its type. ModeOldWords.cs.
#include "emitter_internal.h"

namespace fzmode {

using namespace EmitterTables;

// ---- ModeOldWords.cs: a seat read's old name and its new one ----
namespace ModeOldWords {
static const std::vector<std::pair<std::string, std::string>> Reads = {
    {"is_player", "is_human"},
    {"lap_time", "mode_lap_steps"},
    {"lap_steps", "game_lap_steps"},
    {"ghost", "no_contact"},
};
static const std::string* Read(const std::string& name) {
    for (auto& [old, now] : Reads)
        if (old == name) return &now;
    return nullptr;
}
}  // namespace ModeOldWords

ModeType ModeEmitter::Emit(const ModeExpr& expr) {
    In(expr.Line);
    ModeType type;
    if (auto l = As<ModeLiteral>(&expr)) type = Literal(*l);
    else if (auto n = As<ModeName>(&expr)) type = Name(*n);
    else if (auto f = As<ModeField>(&expr)) type = Field(*f);
    else if (auto u = As<ModeUnary>(&expr)) type = Unary(*u);
    else if (auto b = As<ModeBinary>(&expr)) type = Binary(*b);
    else if (auto c = As<ModeCall>(&expr)) type = Call(*c);
    else if (auto s = As<ModeSetCall>(&expr)) type = SetCall(*s);
    else throw ModeCompileException(expr.Line, "this expression is not of api 1");
    _nesting--;
    return type;
}

ModeType ModeEmitter::TypeOf(const ModeExpr& expr) {
    if (auto call = As<ModeCall>(&expr)) {
        auto found = names.Find(call->Function);
        if (found && found->Kind == ModeNameKind::Sub && found->Sub && found->Sub->Returns) return *found->Sub->Returns;
    }
    auto it = _types.find(&expr);
    if (it != _types.end()) return it->second;
    int size = _code.Count();
    int64_t cost = Cost;
    size_t warned = warnings.size();
    auto type = Emit(expr);
    _code.Truncate(size);
    Cost = cost;
    warnings.resize(warned);
    _types[&expr] = type;
    return type;
}

void ModeEmitter::Value(const ModeExpr& expr, ModeType wanted, const std::string& what) {
    auto type = Emit(expr);
    if (type == wanted) return;
    if (type == ModeType::Int && wanted == ModeType::Real) {
        Op(ModeOp::IToF);
        return;
    }
    if (type == ModeType::Seat && wanted == ModeType::Seats) {
        Op(ModeOp::SeatBit);
        return;
    }
    std::string hint = type == ModeType::Real && wanted == ModeType::Int ? ": floor, ceil, round or trunc make an int of a real" : "";
    throw ModeCompileException(expr.Line, what + " takes " + ModeTypes::Name(wanted) + ", not " + ModeTypes::Name(type) + hint);
}

ModeType ModeEmitter::Literal(const ModeLiteral& literal) {
    Push(literal.Bits);
    return literal.Type;
}

ModeType ModeEmitter::Name(const ModeName& name) {
    if (auto local = FindLocal(name.Name)) {
        LoadFrom(*local);
        return local->Type;
    }
    if (auto d = names.Find(name.Name)) {
        switch (d->Kind) {
        case ModeNameKind::Const:
            Push(d->Cell);
            return d->Type;
        case ModeNameKind::Param:
            if (d->Param && d->Param->Or) {
                throw ModeCompileException(name.Line, name.Name + " may be \"" + *d->Param->Or + "\", which is no value: only a setup word takes it");
            }
            Op(ModeOp::Param, {d->Index});
            return d->Type;
        case ModeNameKind::Global:
            Op(ModeOp::LoadGlobal, {d->Index});
            return d->Type;
        case ModeNameKind::SeatVariable:
            throw ModeCompileException(name.Line, "'" + name.Name + "' is kept per seat: read it as seat." + name.Name + " or s." + name.Name);
        case ModeNameKind::TeamVariable:
            throw ModeCompileException(name.Line, "'" + name.Name + "' is kept per team: read it as seat.team." + name.Name + " or s.team." + name.Name);
        case ModeNameKind::Sub:
            throw ModeCompileException(name.Line, "'" + name.Name + "' is a sub: call it, " + name.Name + "(...)");
        }
    }
    if (name.Name == "seats") {
        Op(ModeOp::AllSeats);
        return ModeType::Seats;
    }
    auto read = SeatRead(name.Name);
    if (read && !_implicit.empty()) {
        Op(ModeOp::LoadLocal, {_implicit.back().Slot});
        Op(ModeOp::SeatRead, {int64_t(read->Id)});
        return read->Type;
    }
    std::string message;
    if (name.Name == "seat") message = "there is no seat here: an each seat or out rule, or a for each, binds one";
    else if (name.Name == "race") message = "race is read through its fields: race.steps, race.started, race.seats, race.laps";
    else if (read) message = "'" + name.Name + "' alone means a seat's read only where a loop names the seat: write seat." + name.Name;
    else message = "'" + name.Name + "' is not declared";
    throw ModeCompileException(name.Line, message);
}

bool ModeEmitter::IsRace(const ModeExpr& target) const {
    auto n = As<ModeName>(&target);
    return n && n->Name == "race" && !FindLocal("race");
}

ModeType ModeEmitter::Field(const ModeField& field) {
    if (IsRace(*field.Target)) {
        auto race = RaceRead(field.Field);
        if (!race) {
            std::vector<std::string> all;
            for (auto& r : ModeWords::RaceReads) all.push_back(r.Name);
            throw ModeCompileException(field.Line, "race has no '" + field.Field + "': its reads are " + Join(", ", all));
        }
        Op(ModeOp::RaceRead, {int64_t(race->Id)});
        return race->Type;
    }
    auto inner = As<ModeField>(field.Target);
    if (inner && inner->Field == "team") {
        if (auto kept = names.Variable(field.Field, ModeNameKind::TeamVariable)) {
            Value(*inner->Target, ModeType::Seat, "'.team." + field.Field + "'");
            Op(ModeOp::LoadTeamVar, {kept->Index});
            return kept->Type;
        }
    }
    // seat.input.* (the machine's controls) and seat.pad.* (the step's row: read while the race is paused too)
    if (inner && (inner->Field == "input" || inner->Field == "pad")) {
        if (auto control = SeatRead(inner->Field + "." + field.Field)) {
            Value(*inner->Target, ModeType::Seat, "'." + inner->Field + "." + field.Field + "'");
            Op(ModeOp::SeatRead, {int64_t(control->Id)});
            return control->Type;
        }
    }
    if (inner && inner->Field == "base") {
        auto own = As<ModeField>(inner->Target);
        if (own && own->Field == "stat") return StatRead(*own->Target, "stat.base." + field.Field, field);
    }
    if (inner && inner->Field == "stat") return StatRead(*inner->Target, "stat." + field.Field, field);
    if ((field.Field == "x" || field.Field == "y" || field.Field == "z") && TypeOf(*field.Target) == ModeType::Vec) {
        int mark = int(_locals.size());
        auto vec = Spilled(*field.Target, ModeType::Vec);
        Op(ModeOp::LoadLocal, {vec.Slot + (field.Field[0] - 'x')});
        Free(mark);
        return ModeType::Real;
    }
    Value(*field.Target, ModeType::Seat, "'." + field.Field + "'");
    if (auto read = SeatRead(field.Field)) {
        Op(ModeOp::SeatRead, {int64_t(read->Id)});
        return read->Type;
    }
    if (auto variable = names.Find(field.Field); variable && variable->Kind == ModeNameKind::SeatVariable) {
        Op(ModeOp::LoadSeatVar, {variable->Index});
        return variable->Type;
    }
    if (auto now = ModeOldWords::Read(field.Field)) {
        throw ModeCompileException(field.Line, "'." + field.Field + "' is called ." + *now + " now: write seat." + *now);
    }
    throw ModeCompileException(field.Line, "a seat has no '" + field.Field + "' (neither a read of api " + ModeWords::ApiVersion +
                                               " nor a seat variable)");
}

ModeType ModeEmitter::StatRead(const ModeExpr& seat, const std::string& name, const ModeField& field) {
    auto read = SeatRead(name);
    if (!read) throw ModeCompileException(field.Line, "a seat has no stat '" + field.Field + "': " + StatNames());
    Value(seat, ModeType::Seat, "'." + name + "'");
    Op(ModeOp::SeatRead, {int64_t(read->Id)});
    return read->Type;
}

std::string ModeEmitter::StatNames() {
    std::vector<std::string> out;
    for (auto& r : ModeWords::SeatReads)
        if (StartsWith(r.Name, "stat.") && !StartsWith(r.Name, "stat.base.")) out.push_back(r.Name.substr(5));
    return Join(", ", out);
}

ModeType ModeEmitter::Unary(const ModeUnary& unary) {
    if (unary.Operator == "not") {
        Value(*unary.Operand, ModeType::Bool, "not");
        Op(ModeOp::Not);
        return ModeType::Bool;
    }
    auto type = Emit(*unary.Operand);
    if (type == ModeType::Vec) {
        int mark = int(_locals.size());
        auto v = Spill(unary.Line, ModeType::Vec);
        for (int k = 0; k < 3; k++) {
            Op(ModeOp::LoadLocal, {v.Slot + k});
            Op(ModeOp::FNeg);
        }
        Free(mark);
        return type;
    }
    if (type == ModeType::Int) Op(ModeOp::INeg);
    else if (type == ModeType::Real) Op(ModeOp::FNeg);
    else throw ModeCompileException(unary.Line, "'-' takes a number or a vec, not " + ModeTypes::Name(type));
    return type;
}

ModeType ModeEmitter::Binary(const ModeBinary& binary) {
    if (binary.Operator == "and" || binary.Operator == "or") {
        Value(*binary.Left, ModeType::Bool, "'" + binary.Operator + "'");
        Op(ModeOp::Dup);
        int past = JumpAhead(binary.Operator == "and" ? ModeOp::JumpIfZero : ModeOp::JumpIfNotZero);
        Op(ModeOp::Pop);
        Value(*binary.Right, ModeType::Bool, "'" + binary.Operator + "'");
        Land(past);
        return ModeType::Bool;
    }
    auto left = TypeOf(*binary.Left);
    auto right = TypeOf(*binary.Right);
    if (binary.Operator == "in") {
        Value(*binary.Left, ModeType::Seat, "'in'");
        Op(ModeOp::SeatBit);
        Value(*binary.Right, ModeType::Seats, "'in'");
        Op(ModeOp::BitAnd);
        Push(0);
        Op(ModeOp::INe);
        return ModeType::Bool;
    }
    if (left == ModeType::Seats || right == ModeType::Seats) return Sets(binary, left, right);
    if (left == ModeType::Vec || right == ModeType::Vec) return Vecs(binary, left, right);
    if (binary.Operator == "&") throw ModeCompileException(binary.Line, "'&' is the sets' intersection: it takes sets of seats");
    auto& o = BinaryOp(binary.Operator);
    auto real = ModeTypes::Arithmetic(binary.Line, binary.Operator, left, right, o);
    bool isReal = real && *real;
    Operand(*binary.Left, isReal);
    Operand(*binary.Right, isReal);
    Op(isReal ? *o.RealOp : *o.IntOp);
    return o.Compares || !real ? ModeType::Bool : isReal ? ModeType::Real : ModeType::Int;
}

ModeType ModeEmitter::Sets(const ModeBinary& binary, ModeType left, ModeType right) {
    ModeOp op;
    if (binary.Operator == "+") op = ModeOp::BitOr;
    else if (binary.Operator == "-") op = ModeOp::BitAndNot;
    else if (binary.Operator == "&") op = ModeOp::BitAnd;
    else if (binary.Operator == "==") op = ModeOp::IEq;
    else if (binary.Operator == "!=") op = ModeOp::INe;
    else throw ModeCompileException(binary.Line, "'" + binary.Operator + "' does not take a set of seats: + - & == != and in do");
    const std::pair<const ModeExpr*, ModeType> sides[] = {{binary.Left.get(), left}, {binary.Right.get(), right}};
    for (auto& [side, type] : sides) {
        if (type != ModeType::Seats && type != ModeType::Seat) {
            throw ModeCompileException(side->Line, "'" + binary.Operator + "' cannot put a set of seats with " + ModeTypes::Name(type));
        }
        Value(*side, ModeType::Seats, "'" + binary.Operator + "'");
    }
    Op(op);
    return op == ModeOp::IEq || op == ModeOp::INe ? ModeType::Bool : ModeType::Seats;
}

ModeType ModeEmitter::Vecs(const ModeBinary& binary, ModeType left, ModeType right) {
    bool both = left == ModeType::Vec && right == ModeType::Vec;
    ModeType other = left == ModeType::Vec ? right : left;
    ModeOp op;
    if (binary.Operator == "+" && both) op = ModeOp::FAdd;
    else if (binary.Operator == "-" && both) op = ModeOp::FSub;
    else if (binary.Operator == "*" && !both) op = ModeOp::FMul;
    else if (binary.Operator == "/" && !both && left == ModeType::Vec) op = ModeOp::FDiv;
    else
        throw ModeCompileException(binary.Line, both ? "'" + binary.Operator + "' does not take two vecs: + and - do (dot(a, b) multiplies)"
                                                     : "'" + binary.Operator + "' cannot put a vec with " + ModeTypes::Name(other));
    if (!both && !ModeTypes::IsNumber(other)) {
        throw ModeCompileException(binary.Line, "'" + binary.Operator + "' cannot put a vec with " + ModeTypes::Name(other));
    }
    int mark = int(_locals.size());
    auto a = Spilled(*binary.Left, left == ModeType::Vec ? ModeType::Vec : ModeType::Real);
    auto b = Spilled(*binary.Right, right == ModeType::Vec ? ModeType::Vec : ModeType::Real);
    for (int k = 0; k < 3; k++) {
        Op(ModeOp::LoadLocal, {a.Slot + (a.Type == ModeType::Vec ? k : 0)});
        Op(ModeOp::LoadLocal, {b.Slot + (b.Type == ModeType::Vec ? k : 0)});
        Op(op);
    }
    Free(mark);
    return ModeType::Vec;
}

ModeEmitter::Local ModeEmitter::Spilled(const ModeExpr& expr, ModeType type) {
    Value(expr, type, "a vec's operation");
    return Spill(expr.Line, type);
}

void ModeEmitter::Dot(const ModeExpr& a, const ModeExpr* b) {
    int mark = int(_locals.size());
    auto x = Spilled(a, ModeType::Vec);
    auto y = b ? Spilled(*b, ModeType::Vec) : x;
    for (int k = 0; k < 3; k++) {
        Op(ModeOp::LoadLocal, {x.Slot + k});
        Op(ModeOp::LoadLocal, {y.Slot + k});
        Op(ModeOp::FMul);
        if (k > 0) Op(ModeOp::FAdd);
    }
    Free(mark);
}

ModeType ModeEmitter::VecCall(const ModeCall& call) {
    if (call.Function == "vec") {
        if (call.Arguments.size() != 3) throw ModeCompileException(call.Line, "vec takes three numbers: vec(x, y, z)");
        for (auto& part : call.Arguments) Value(*part, ModeType::Real, "vec");
        return ModeType::Vec;
    }
    if (call.Arguments.size() != 2) throw ModeCompileException(call.Line, "cross takes two vecs");
    Cross(*call.Arguments[0], *call.Arguments[1]);
    return ModeType::Vec;
}

void ModeEmitter::Cross(const ModeExpr& a, const ModeExpr& b) {
    int mark = int(_locals.size());
    auto x = Spilled(a, ModeType::Vec);
    auto y = Spilled(b, ModeType::Vec);
    const int pairs[3][2] = {{1, 2}, {2, 0}, {0, 1}};
    for (auto& p : pairs) {
        int first = p[0], second = p[1];
        Op(ModeOp::LoadLocal, {x.Slot + first});
        Op(ModeOp::LoadLocal, {y.Slot + second});
        Op(ModeOp::FMul);
        Op(ModeOp::LoadLocal, {x.Slot + second});
        Op(ModeOp::LoadLocal, {y.Slot + first});
        Op(ModeOp::FMul);
        Op(ModeOp::FSub);
    }
    Free(mark);
}

ModeType ModeEmitter::Key(const ModeExpr& key) {
    auto type = Emit(key);
    if (type == ModeType::Seats || type == ModeType::Vec) {
        throw ModeCompileException(key.Line, "a sort key is a number, a bool or a seat, not " + ModeTypes::Name(type));
    }
    return type;
}

void ModeEmitter::Operand(const ModeExpr& expr, bool real) {
    if (Emit(expr) == ModeType::Int && real) Op(ModeOp::IToF);
}

ModeType ModeEmitter::Call(const ModeCall& call) {
    if (auto found = names.Find(call.Function); found && found->Kind == ModeNameKind::Sub) return *Inline(call, false);
    if (call.Function == "vec" || call.Function == "cross") return VecCall(call);
    size_t count = call.Arguments.size();
    if (call.Function == "random" && count == 1) {
        Value(*call.Arguments[0], ModeType::Int, "random");
        Op(ModeOp::Random);
        return ModeType::Int;
    }
    if (call.Function == "random_real" && count == 0) {
        Op(ModeOp::RandomReal);
        return ModeType::Real;
    }
    if (call.Function == "dot" && count == 2) {
        Dot(*call.Arguments[0], call.Arguments[1].get());
        return ModeType::Real;
    }
    if (call.Function == "length" && count == 1) {
        Dot(*call.Arguments[0], nullptr);
        Op(ModeOp::FSqrt);
        return ModeType::Real;
    }
    if (call.Function == "random" || call.Function == "random_real" || call.Function == "dot" || call.Function == "length") {
        std::string message = call.Function == "random"        ? "random takes one whole number, n (0 to n - 1), not " + Str(int64_t(count)) + " arguments"
                              : call.Function == "random_real" ? "random_real takes nothing: random_real()"
                              : call.Function == "dot"         ? "dot takes two vecs"
                                                               : "length takes one vec";
        throw ModeCompileException(call.Line, message);
    }
    bool minMax = call.Function == "min" || call.Function == "max";
    if (minMax && count >= 2) {
        auto& o = BinaryOp(call.Function);
        std::vector<ModeType> types;
        for (auto& a : call.Arguments) types.push_back(TypeOf(*a));
        for (auto t : types)
            if (!ModeTypes::IsNumber(t)) throw ModeCompileException(call.Line, call.Function + " takes numbers, not " + ModeTypes::Name(t));
        bool real = false;
        for (auto t : types)
            if (t == ModeType::Real) real = true;
        for (size_t i = 0; i < count; i++) {
            Operand(*call.Arguments[i], real);
            if (i > 0) Op(real ? *o.RealOp : *o.IntOp);
        }
        return real ? ModeType::Real : ModeType::Int;
    }
    auto f = ModeOperators::Functions(call.Function);
    if (!f || count != 1) {
        throw ModeCompileException(call.Line, f || minMax ? call.Function + " takes " + (minMax ? "two numbers or more" : "one number")
                                                          : "'" + call.Function + "' is not a function of api " + ModeWords::ApiVersion);
    }
    auto argument = Emit(*call.Arguments[0]);
    auto result = ModeTypes::FunctionResult(call, argument, *f);
    if (argument == ModeType::Int && f->IntOp) {
        Op(*f->IntOp);
        return result;
    }
    if (argument == ModeType::Int) Op(ModeOp::IToF);
    Op(f->RealOp);
    return result;
}

// The set helpers: a loop over the seats with a local that gathers the answer, pushed when the loop is done.

ModeType ModeEmitter::SetCall(const ModeSetCall& call) {
    if (call.Helper == "first" || call.Helper == "last" || call.Helper == "nth") return Pick(call);
    int mark = int(_locals.size());
    auto gathered = Temporary(call.Line, ModeType::Int);
    ModeType type;
    if (call.Helper == "count") {
        type = Gather(call, gathered, 0, [&](const ModeExpr*) {
            Op(ModeOp::LoadLocal, {gathered.Slot});
            Push(1);
            Op(ModeOp::IAdd);
            Op(ModeOp::StoreLocal, {gathered.Slot});
            return ModeType::Int;
        });
    } else if (call.Helper == "sum") {
        type = Gather(call, gathered, 0, [&](const ModeExpr* value) {
            Op(ModeOp::LoadLocal, {gathered.Slot});
            auto t = Number(*value, "sum");
            Op(t == ModeType::Real ? ModeOp::FAdd : ModeOp::IAdd);
            Op(ModeOp::StoreLocal, {gathered.Slot});
            return t;
        });
    } else if (call.Helper == ModeParser::SetValue) {
        type = Gather(call, gathered, 0, [&](const ModeExpr*) {
            Op(ModeOp::LoadLocal, {gathered.Slot});
            auto bound = std::make_shared<ModeName>(call.Line, call.Bound);
            _made.push_back(bound);
            Emit(*bound);
            Op(ModeOp::SeatBit);
            Op(ModeOp::BitOr);
            Op(ModeOp::StoreLocal, {gathered.Slot});
            return ModeType::Seats;
        });
    } else if (call.Helper == "any" || call.Helper == "all") {
        bool any = call.Helper == "any";
        type = Gather(call, gathered, any ? 0 : 1, [&](const ModeExpr* value) {
            Value(*value, ModeType::Bool, call.Helper);
            int skip = JumpAhead(any ? ModeOp::JumpIfZero : ModeOp::JumpIfNotZero);
            Push(any ? 1 : 0);
            Op(ModeOp::StoreLocal, {gathered.Slot});
            Land(skip);
            return ModeType::Bool;
        });
    } else {
        type = Extreme(call, gathered);
    }
    Op(ModeOp::LoadLocal, {gathered.Slot});
    Free(mark);
    return type;
}

ModeType ModeEmitter::Number(const ModeExpr& value, const std::string& what) {
    auto type = Emit(value);
    if (!ModeTypes::IsNumber(type)) throw ModeCompileException(value.Line, what + " takes numbers, not " + ModeTypes::Name(type));
    return type;
}

ModeType ModeEmitter::Gather(const ModeSetCall& call, const Local& gathered, int start,
                             const std::function<ModeType(const ModeExpr*)>& each) {
    if (call.Helper != "count" && call.Helper != ModeParser::SetValue && !call.Value) {
        throw ModeCompileException(call.Line, call.Helper + " takes a value: " + call.Helper + "(e for each seat where c)");
    }
    Push(start);
    Op(ModeOp::StoreLocal, {gathered.Slot});
    ModeType type = ModeType::Int;
    Seats(call.Line, call.Bound, call.Where.get(), [&](const Local&) { type = each(call.Value.get()); }, true, call.Set.get());
    return type;
}

ModeType ModeEmitter::Extreme(const ModeSetCall& call, const Local& gathered) {
    auto found = Temporary(call.Line, ModeType::Bool);
    auto taken = Temporary(call.Line, ModeType::Int);
    Push(0);
    Op(ModeOp::StoreLocal, {found.Slot});
    return Gather(call, gathered, 0, [&](const ModeExpr* value) {
        // the value written once, held in a local: the step's budget counts both branches of an if
        auto type = Number(*value, call.Helper);
        Op(ModeOp::StoreLocal, {taken.Slot});
        Op(ModeOp::LoadLocal, {found.Slot});
        int first = JumpAhead(ModeOp::JumpIfZero);
        Op(ModeOp::LoadLocal, {gathered.Slot});
        Op(ModeOp::LoadLocal, {taken.Slot});
        auto& o = BinaryOp(call.Helper);
        Op(type == ModeType::Real ? *o.RealOp : *o.IntOp);
        Op(ModeOp::StoreLocal, {gathered.Slot});
        int next = JumpAhead(ModeOp::Jump);
        Land(first);
        Op(ModeOp::LoadLocal, {taken.Slot});
        Op(ModeOp::StoreLocal, {gathered.Slot});
        Push(1);
        Op(ModeOp::StoreLocal, {found.Slot});
        Land(next);
        return type;
    });
}

ModeType ModeEmitter::Pick(const ModeSetCall& call) {
    static const std::vector<ModeSortKey> none;
    const std::vector<ModeSortKey>& keys = call.Keys ? *call.Keys : none;
    int mark = int(_locals.size());
    auto picked = Temporary(call.Line, ModeType::Seat);
    Push(-1);
    Op(ModeOp::StoreLocal, {picked.Slot});
    std::optional<Local> place;
    if (call.Index) {
        Value(*call.Index, ModeType::Int, "nth's place");
        place = Spill(call.Line, ModeType::Int);
    }
    // a seat in its order: first keeps the first, last each, nth the one its place counts down to
    auto Take = [&](const std::function<void()>& load) {
        if (call.Helper == "first") {
            Op(ModeOp::LoadLocal, {picked.Slot});
            Push(-1);
            Op(ModeOp::IEq);
            int taken = JumpAhead(ModeOp::JumpIfZero);
            load();
            Op(ModeOp::StoreLocal, {picked.Slot});
            Land(taken);
            return;
        }
        if (place) {
            Op(ModeOp::LoadLocal, {place->Slot});
            Push(0);
            Op(ModeOp::IEq);
            int before = JumpAhead(ModeOp::JumpIfZero);
            load();
            Op(ModeOp::StoreLocal, {picked.Slot});
            Land(before);
            Op(ModeOp::LoadLocal, {place->Slot});
            Push(1);
            Op(ModeOp::ISub);
            Op(ModeOp::StoreLocal, {place->Slot});
            return;
        }
        load();
        Op(ModeOp::StoreLocal, {picked.Slot});
    };
    if (keys.empty()) {
        Seats(call.Line, call.Bound, call.Where.get(), [&](const Local& seat) { Take([&] { Op(ModeOp::LoadLocal, {seat.Slot}); }); }, true,
              call.Set.get());
    } else {
        if (_sorts >= ModeWords::Sorts) {
            throw ModeCompileException(call.Line, "sorted walks (for each ... by, first, last and nth by keys) nest at most " +
                                                      Str(ModeWords::Sorts) + " deep");
        }
        if (keys.size() > 8) throw ModeCompileException(call.Line, call.Helper + " takes at most 8 keys");
        int buffer = _sorts++;
        int descending = 0, reals = 0;
        Op(ModeOp::SortBegin, {buffer});
        Seats(
            call.Line, call.Bound, call.Where.get(),
            [&](const Local& seat) {
                for (size_t k = 0; k < keys.size(); k++) {
                    reals |= Key(*keys[k].Key) == ModeType::Real ? 1 << k : 0;
                    descending |= keys[k].Descending ? 1 << k : 0;
                }
                Op(ModeOp::LoadLocal, {seat.Slot});
                Op(ModeOp::SortAdd, {buffer, int64_t(keys.size())});
            },
            true, call.Set.get());
        Op(ModeOp::SortRun, {buffer, int64_t(keys.size()), descending, reals});
        if (call.Helper == "first") {
            Op(ModeOp::SortNext, {buffer});
            Op(ModeOp::StoreLocal, {picked.Slot});
        } else {
            auto walked = Temporary(call.Line, ModeType::Seat);
            Loop(
                ModeWords::Seats,
                [&]() -> std::vector<int> {
                    Op(ModeOp::SortNext, {buffer});
                    Op(ModeOp::Dup);
                    Op(ModeOp::StoreLocal, {walked.Slot});
                    Push(-1);
                    Op(ModeOp::IEq);
                    return {JumpAhead(ModeOp::JumpIfNotZero)};
                },
                [&]() { Take([&] { Op(ModeOp::LoadLocal, {walked.Slot}); }); });
        }
        _sorts--;
    }
    Op(ModeOp::LoadLocal, {picked.Slot});
    Free(mark);
    return ModeType::Seat;
}

}  // namespace fzmode
