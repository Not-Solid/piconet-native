// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeSubCalls.cs: a sub that calls itself, directly or through others, refused.
#include <unordered_set>

#include "compiler_internal.h"

namespace fzmode {
namespace ModeSubCalls {

static void Calls(const ModeExpr* expr, std::vector<const ModeCall*>& out);

static void Calls(const std::vector<StmtP>& statements, std::vector<const ModeCall*>& out);

static void Calls(const ModeStatement& statement, std::vector<const ModeCall*>& out) {
    if (auto l = As<ModeLocal>(&statement)) Calls(l->Value.get(), out);
    else if (auto a = As<ModeAssign>(&statement)) {
        Calls(a->Target.get(), out);
        Calls(a->Value.get(), out);
    } else if (auto i = As<ModeIf>(&statement)) {
        Calls(i->Condition.get(), out);
        Calls(i->Then, out);
        if (i->Else) Calls(*i->Else, out);
    } else if (auto f = As<ModeForEach>(&statement)) {
        Calls(f->Set.get(), out);
        Calls(f->Where.get(), out);
        for (auto& k : f->Keys) Calls(k.Key.get(), out);
        Calls(f->Body, out);
    } else if (auto r = As<ModeRepeat>(&statement)) {
        Calls(r->Count.get(), out);
        Calls(r->Body, out);
    } else if (auto act = As<ModeActionStatement>(&statement)) {
        for (auto& x : act->Arguments) Calls(x.get(), out);
    } else if (auto w = As<ModeWait>(&statement)) {
        Calls(w->Steps.get(), out);
        Calls(w->Condition.get(), out);
    } else if (auto c = As<ModeCallStatement>(&statement)) {
        Calls(c->Call.get(), out);
    } else if (auto ret = As<ModeReturn>(&statement)) {
        Calls(ret->Value.get(), out);
    }
}

static void Calls(const std::vector<StmtP>& statements, std::vector<const ModeCall*>& out) {
    for (auto& s : statements) Calls(*s, out);
}

static void Calls(const ModeExpr* expr, std::vector<const ModeCall*>& out) {
    if (!expr) return;
    if (auto c = As<ModeCall>(expr)) {
        out.push_back(c);
        for (auto& a : c->Arguments) Calls(a.get(), out);
    } else if (auto f = As<ModeField>(expr)) {
        Calls(f->Target.get(), out);
    } else if (auto u = As<ModeUnary>(expr)) {
        Calls(u->Operand.get(), out);
    } else if (auto b = As<ModeBinary>(expr)) {
        Calls(b->Left.get(), out);
        Calls(b->Right.get(), out);
    } else if (auto s = As<ModeSetCall>(expr)) {
        Calls(s->Value.get(), out);
        Calls(s->Where.get(), out);
        Calls(s->Set.get(), out);
        Calls(s->Index.get(), out);
        if (s->Keys)
            for (auto& k : *s->Keys) Calls(k.Key.get(), out);
    }
}

void RefuseCycle(const ModeSubItem& sub, const std::function<const ModeSubItem*(const std::string&)>& find) {
    std::vector<std::string> path;
    std::unordered_set<std::string> walked;
    std::function<void(const ModeSubItem&)> walk = [&](const ModeSubItem& at) {
        walked.insert(at.Name);
        path.push_back(at.Name);
        // (the C#'s lazy walk finds a call as this eager list does: in order, a call before its arguments' calls)
        std::vector<const ModeCall*> calls;
        Calls(at.Body, calls);
        for (auto call : calls) {
            auto called = find(call->Function);
            if (!called) continue;
            if (called->Name == sub.Name) {
                auto p = path;
                p.push_back(sub.Name);
                throw ModeCompileException(call->Line, "the sub " + sub.Name + " calls itself (" + Join(" -> ", p) +
                                                           "): a sub may not, directly or through another");
            }
            if (!walked.count(called->Name)) walk(*called);
        }
        path.pop_back();
    };
    walk(sub);
}

}  // namespace ModeSubCalls
}  // namespace fzmode
