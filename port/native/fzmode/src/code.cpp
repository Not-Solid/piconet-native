// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeCode.cs: the bytecode read operation by operation.
#include <cstdio>

#include "package.h"

namespace fzmode {
namespace ModeCode {

const std::vector<Operand>& Operands(ModeOp op) {
    static const std::vector<Operand> none, i32 = {{4, true}}, u8 = {{1, false}}, u16 = {{2, false}}, u32 = {{4, false}},
                                         wait = {{1, false}, {1, false}, {4, false}}, u8u8 = {{1, false}, {1, false}},
                                         run = {{1, false}, {1, false}, {1, false}, {1, false}};
    switch (op) {
    case ModeOp::Push: return i32;
    case ModeOp::LoadLocal:
    case ModeOp::StoreLocal:
    case ModeOp::Param:
    case ModeOp::SeatRead:
    case ModeOp::RaceRead:
    case ModeOp::SortBegin:
    case ModeOp::SortNext:
    case ModeOp::Action: return u8;
    case ModeOp::LoadGlobal:
    case ModeOp::StoreGlobal:
    case ModeOp::LoadSeatVar:
    case ModeOp::StoreSeatVar:
    case ModeOp::LoadTeamVar:
    case ModeOp::StoreTeamVar: return u16;
    case ModeOp::Jump:
    case ModeOp::JumpIfZero:
    case ModeOp::JumpIfNotZero: return u32;
    case ModeOp::Wait: return wait;
    case ModeOp::SortAdd: return u8u8;
    case ModeOp::SortRun: return run;
    default: return none;
    }
}

bool IsJump(ModeOp op) { return op == ModeOp::Jump || op == ModeOp::JumpIfZero || op == ModeOp::JumpIfNotZero; }

std::vector<ModeInstruction> Decode(const std::vector<uint8_t>& code) {
    std::vector<ModeInstruction> list;
    size_t at = 0;
    while (at < code.size()) {
        auto op = ModeOp(code[at]);
        int size = ModeWords::Size(op);
        if ((size == 0 && op != ModeOp::End) || !EnumDefined(op)) {
            char hex[8];
            std::snprintf(hex, sizeof hex, "%02x", code[at]);
            throw ModeInternalError("InvalidDataException", std::string("the code holds an unknown operation 0x") + hex + " at " + Str(int64_t(at)));
        }
        if (at + size_t(size) > code.size())
            throw ModeInternalError("InvalidDataException", std::string("the code ends inside ") + EnumName(op) + " at " + Str(int64_t(at)));
        std::vector<int64_t> operands;
        size_t next = at + 1;
        for (auto& o : Operands(op)) {
            const uint8_t* p = code.data() + next;
            if (o.Bytes == 1) operands.push_back(p[0]);
            else if (o.Bytes == 2) operands.push_back(int64_t(p[0]) << 8 | p[1]);
            else {
                uint32_t u = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
                operands.push_back(o.Signed ? int64_t(int32_t(u)) : int64_t(u));
            }
            next += size_t(o.Bytes);
        }
        list.push_back({int(at), op, std::move(operands)});
        at += size_t(size);
    }
    return list;
}

}  // namespace ModeCode
}  // namespace fzmode

// ---- ModeCode.Check ----
#include <algorithm>
#include <unordered_set>

#include "read.h"

namespace fzmode {
namespace ModeCode {

static ModeInternalError Invalid(const std::string& message) { return ModeInternalError("InvalidDataException", message); }

// The bound of an op's first operand; none for an op whose operand is not an index.
static std::optional<int64_t> Limit(ModeOp op, const ModePackage& package, int locals) {
    switch (op) {
    case ModeOp::LoadLocal:
    case ModeOp::StoreLocal: return locals;
    case ModeOp::LoadGlobal:
    case ModeOp::StoreGlobal: return int64_t(package.Globals.size());
    case ModeOp::LoadSeatVar:
    case ModeOp::StoreSeatVar: return int64_t(package.SeatWords.size());
    case ModeOp::LoadTeamVar:
    case ModeOp::StoreTeamVar: return int64_t(package.TeamWords.size());
    case ModeOp::Wait: return int64_t(std::min(locals, ModeWords::WaitLocals) + 1);
    case ModeOp::Param: return int64_t(package.Params.size());
    case ModeOp::SeatRead: return int64_t(ModeWords::SeatReads.back().Id) + 1;
    case ModeOp::RaceRead: return int64_t(ModeWords::RaceReads.back().Id) + 1;
    case ModeOp::Action: return int64_t(ModeWords::Actions.back().Id) + 1;
    case ModeOp::SortBegin:
    case ModeOp::SortAdd:
    case ModeOp::SortRun:
    case ModeOp::SortNext: return int64_t(ModeWords::Sorts);
    default: return std::nullopt;
    }
}

void Check(const ModePackage& package) {
    auto instructions = Decode(package.Code);
    std::unordered_set<uint32_t> starts;
    for (auto& i : instructions) starts.insert(uint32_t(i.Offset));
    int locals = 0;
    for (auto& r : package.Rules) locals = std::max(locals, r.Locals);
    for (auto& rule : package.Rules) {
        for (uint32_t o : {rule.When, rule.While, rule.Body}) {
            if (o != ModeRule::None && !starts.count(o)) throw Invalid("the rule \"" + rule.Label + "\" starts inside an operation");
        }
    }
    if (!instructions.empty() && instructions.back().Op != ModeOp::End && instructions.back().Op != ModeOp::Ret)
        throw Invalid("the code does not end with End or Ret");
    for (auto& i : instructions) {
        auto limit = Limit(i.Op, package, locals);
        std::string head = std::string(EnumName(i.Op)) + " at " + Str(i.Offset) + " names " + (i.Operands.empty() ? "" : Str(i.Operands[0]));
        if (limit && i.Operands[0] >= *limit) throw Invalid(head + ", past its table's " + Str(*limit));
        bool unknown = false;
        if (i.Op == ModeOp::Action)
            unknown = std::none_of(ModeWords::Actions.begin(), ModeWords::Actions.end(), [&](auto& a) { return int64_t(a.Id) == i.Operands[0]; });
        if (i.Op == ModeOp::SeatRead)
            unknown = std::none_of(ModeWords::SeatReads.begin(), ModeWords::SeatReads.end(), [&](auto& r) { return int64_t(r.Id) == i.Operands[0]; });
        if (unknown) throw Invalid(head + ", a word no longer of the table");
        if (IsJump(i.Op) && !starts.count(uint32_t(i.Operands[0])))
            throw Invalid(std::string(EnumName(i.Op)) + " at " + Str(i.Offset) + " jumps inside an operation");
        if (i.Op == ModeOp::Wait && (i.Operands[1] > 2 || (i.Operands[2] != int64_t(ModeRule::None) && !starts.count(uint32_t(i.Operands[2])))))
            throw Invalid("the wait at " + Str(i.Offset) + " is of no kind, or its condition starts inside an operation");
    }
}

}  // namespace ModeCode
}  // namespace fzmode
