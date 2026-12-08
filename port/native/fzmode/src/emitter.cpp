// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeEmitter.cs: the rule, the operations as they are written and counted, the locals, the loops.
#include "emitter_internal.h"

namespace fzmode {

using namespace EmitterTables;

void ModeEmitter::Written(const std::string& word, const ModeAssign& assign) {
    if (assign.Operator != "=") return;
    auto folded = names.Fold(*assign.Value);
    if (!folded) return;
    auto [type, cell] = *folded;
    float value = type == ModeType::Int ? float(cell) : ModeOperators::Real(cell);
    if (word == "speed" && !(MostSpeedWritten && MostSpeedWritten->Value >= value)) MostSpeedWritten = Written_{value, assign.Line};
    if (word == "stat.max_speed" && !(MostMaxSpeedWritten && MostMaxSpeedWritten->Value >= value))
        MostMaxSpeedWritten = Written_{value, assign.Line};
}

ModeEmitter::RuleResult ModeEmitter::Rule(const ModeRuleItem& item, ModeEvent id, bool bindsSeat, std::optional<ModeType> second) {
    _locals.clear();
    _implicit.clear();
    _high = 0;
    _scope = 0;
    _waits = false;
    _types.clear();  // (a later item may declare a name this rule's sub read otherwise)
    _made.clear();
    _gameStart = id == ModeEvent::GameStart;
    _line = item.Line;
    _multiplier = bindsSeat ? ModeWords::Seats : 1;
    if (bindsSeat) {
        Declare(item.Line, item.Bound ? *item.Bound : "seat", ModeType::Seat, true);
        if (second) {
            // local 1: the event's second value (ko's by, hit's b, out's cause) when the rule names it
            if (item.Second) Declare(item.Line, *item.Second, *second, true);
            // a pair event (hit, overtake) happens at most once a pair a step
            if (id == ModeEvent::Hit || id == ModeEvent::Overtake) _multiplier = ModeWords::Seats * (ModeWords::Seats - 1) / 2;
        }
    }
    uint32_t when = Condition(item.Whens);
    uint32_t during = Condition(item.Whiles);
    uint32_t body = Here();
    _perStep.reset();
    Statements(item.Body);
    Op(ModeOp::End);
    if (!item.Whens.empty() && item.Whiles.empty() && (id == ModeEvent::EveryStep || id == ModeEvent::EachSeat) && _perStep) {
        warnings.push_back(Message(item.Line, "rule \"" + item.Label + "\" has when, which runs it once, and uses " + *_perStep +
                                                  ", which is meant for every step: did you mean while?"));
    }
    return RuleResult{ModeRule{item.Label, id, std::max(_high, 1), when, during, body}, _waits};
}

uint32_t ModeEmitter::Condition(const std::vector<ExprP>& conditions) {
    if (conditions.empty()) return ModeRule::None;
    uint32_t start = Here();
    ExprP joined = conditions[0];
    for (size_t i = 1; i < conditions.size(); i++) {
        joined = std::make_shared<ModeBinary>(conditions[i]->Line, "and", joined, conditions[i]);
        _made.push_back(joined);
    }
    _noWait++;
    Value(*joined, ModeType::Bool, "a condition");
    _noWait--;
    Op(ModeOp::Ret);
    return start;
}

static int Truncated(int64_t v) { return int(uint32_t(uint64_t(v))); }

void ModeEmitter::Op(ModeOp op, std::initializer_list<int64_t> list) {
    std::vector<int64_t> operands(list);
    if (++_written > ModeLimits::MostWritten) {
        throw ModeCompileException(_line, "this mode takes too much work to compile, past " + Str(ModeLimits::MostWritten) +
                                              " operations written: subs calling subs are written out at every call, so call fewer");
    }
    if (op == ModeOp::Action && _gameStart && ModeWords::ActionsNeedingAStep.count(ModeAction(At(operands, 0)))) {
        auto a = Action(ModeAction(operands[0]));
        if (!a) throw NoMatch();
        throw ModeCompileException(_line, a->Name + " needs a running step, and game_start comes before the first one: use countdown or race_start");
    }
    if (op == ModeOp::Action) {
        auto id = ModeAction(At(operands, 0));
        if (id == ModeAction::SeatSpeed || id == ModeAction::SeatVelocity || id == ModeAction::ShowClock || id == ModeAction::ShowNumber) {
            if (!_perStep) {
                auto a = Action(id);
                if (!a) throw NoMatch();
                _perStep = a->Name;
            }
        }
    }
    if (op == ModeOp::SeatRead) {
        auto r = ModeSeatRead(At(operands, 0));
        if (r == ModeSeatRead::GapAhead || r == ModeSeatRead::GapBehind || r == ModeSeatRead::GapLeader) UsesGaps = true;
    }
    _code.U8(int(op));
    auto& kinds = ModeCode::Operands(op);
    for (size_t i = 0; i < kinds.size(); i++) {
        switch (kinds[i].Bytes) {
        case 1: _code.U8(Truncated(At(operands, i))); break;
        case 2: _code.U16(Truncated(At(operands, i))); break;
        default: _code.U32(uint32_t(uint64_t(At(operands, i)))); break;
        }
    }
    int64_t each = op == ModeOp::SortRun ? 1 + (5LL * ModeWords::Seats * At(operands, 1)) : op == ModeOp::FSqrt ? ModeWords::FsqrtCost : 1;
    Cost += _multiplier * each;
}

void ModeEmitter::In(int line) {
    if (++_nesting > ModeLimits::MostNesting) throw ModeLimits::TooDeep(line);
}

int ModeEmitter::JumpAhead(ModeOp op) {
    Op(op, {0});
    return _code.Count() - 4;
}

ModeEmitter::Local ModeEmitter::Declare(int line, const std::string& name, ModeType type, bool isFixed) {
    bool taken = false;
    for (size_t i = size_t(_scope); i < _locals.size(); i++)
        if (_locals[i].Name == name) taken = true;
    if (taken || names.Find(name) != nullptr) throw ModeCompileException(line, "'" + name + "' is already declared");
    return Temporary(line, type, name, isFixed);
}

ModeEmitter::Local ModeEmitter::Temporary(int line, ModeType type, const std::string& name, bool isFixed) {
    int slot = Slots();
    if (slot + Width(type) > ModeWords::Locals) {
        throw ModeCompileException(line, "a rule has at most " + Str(ModeWords::Locals) + " locals, the loops' and helpers' included");
    }
    Local local{name, type, slot, isFixed};
    _locals.push_back(local);
    _high = std::max(_high, slot + Width(type));
    return local;
}

void ModeEmitter::StoreTo(const Local& local) {
    for (int k = Width(local.Type) - 1; k >= 0; k--) Op(ModeOp::StoreLocal, {local.Slot + k});
}

void ModeEmitter::LoadFrom(const Local& local) {
    for (int k = 0; k < Width(local.Type); k++) Op(ModeOp::LoadLocal, {local.Slot + k});
}

ModeEmitter::Local ModeEmitter::Spill(int line, ModeType type) {
    auto local = Temporary(line, type);
    StoreTo(local);
    return local;
}

ModeEmitter::Local ModeEmitter::Bind(int line, const std::string& bound) {
    return bound == "seat" ? Temporary(line, ModeType::Seat, "seat") : Declare(line, bound, ModeType::Seat, true);
}

std::optional<ModeEmitter::Local> ModeEmitter::FindLocal(const std::string& name) const {
    for (size_t i = _locals.size(); i > size_t(_scope); i--) {
        auto& l = _locals[i - 1];
        if (l.Name == name && !l.Name.empty()) return l;
    }
    return std::nullopt;
}

void ModeEmitter::Loop(int64_t iterations, const std::function<std::vector<int>()>& test, const std::function<void()>& body) {
    int64_t outer = _multiplier;
    uint32_t top = Here();
    _multiplier = Times(outer, iterations + 1);
    auto exits = test();
    _multiplier = Times(outer, iterations);
    body();
    Op(ModeOp::Jump, {int64_t(top)});
    _multiplier = outer;
    for (int exit : exits) Land(exit);
}

int64_t ModeEmitter::Times(int64_t outer, int64_t iterations) {
    return iterations == 0 ? 0 : outer >= MostMultiplier / iterations ? MostMultiplier : outer * iterations;
}

void ModeEmitter::Seats(int line, const std::string& bound, const ModeExpr* where, const std::function<void(const Local&)>& body,
                        bool implicitReads, const ModeExpr* set) {
    if (_seatLoops >= 2) throw ModeCompileException(line, "loops over the seats nest at most two deep (30 \xC3\x97 30)");
    int mark = int(_locals.size());
    std::optional<Local> members;
    if (set) {
        Value(*set, ModeType::Seats, "for each ... in");
        members = Spill(line, ModeType::Seats);
    }
    auto seat = Bind(line, bound);
    _seatLoops++;
    Push(0);
    Op(ModeOp::StoreLocal, {seat.Slot});
    Loop(
        ModeWords::Seats,
        [&]() -> std::vector<int> {
            Op(ModeOp::LoadLocal, {seat.Slot});
            Op(ModeOp::RaceRead, {int64_t(ModeRaceRead::Seats)});
            Op(ModeOp::ILt);
            return {JumpAhead(ModeOp::JumpIfZero)};
        },
        [&]() {
            _implicit.push_back(seat);
            std::vector<int> skips;
            if (members) {
                Op(ModeOp::LoadLocal, {seat.Slot});
                Op(ModeOp::SeatBit);
                Op(ModeOp::LoadLocal, {members->Slot});
                Op(ModeOp::BitAnd);
                skips.push_back(JumpAhead(ModeOp::JumpIfZero));
            }
            if (where) {
                Value(*where, ModeType::Bool, "where");
                skips.push_back(JumpAhead(ModeOp::JumpIfZero));
            }
            if (!implicitReads) _implicit.pop_back();
            body(seat);
            if (implicitReads) _implicit.pop_back();
            for (int skip : skips) Land(skip);
            Op(ModeOp::LoadLocal, {seat.Slot});
            Push(1);
            Op(ModeOp::IAdd);
            Op(ModeOp::StoreLocal, {seat.Slot});
        });
    _seatLoops--;
    Free(mark);
}

}  // namespace fzmode
