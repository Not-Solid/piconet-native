// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeParams.cs: a parameter's declaration made the package's record, its range checked.
#include "compiler_internal.h"

namespace fzmode {
namespace ModeParams {

static const ModeLiteral& Need(const std::shared_ptr<const ModeLiteral>& l) {
    if (!l) throw ModeInternalError("NullReferenceException", "Object reference not set to an instance of an object.");
    return *l;
}

static ModeParam Checked(const ModeParamItem& item, const ModeParam& p, bool stepWritten) {
    auto show = [&](int cell) { return p.Type == ModeType::Real ? NetFloat(ModeOperators::Real(cell)) : Str(cell); };
    bool real = p.Type == ModeType::Real;
    auto at = [&](int cell) { return real ? double(ModeOperators::Real(cell)) : double(cell); };
    if (!(at(p.Least) <= at(p.Most)))
        throw ModeCompileException(item.Line, item.Name + "'s range " + show(p.Least) + ".." + show(p.Most) + " is empty: the least comes first");
    if (stepWritten && !(at(p.Step) > 0)) throw ModeCompileException(item.Line, item.Name + "'s step is above 0");
    if (!p.Holds(p.Default))
        throw ModeCompileException(item.Line, item.Name + "'s default " + show(p.Default) + " is outside " + show(p.Least) + ".." + show(p.Most));
    if (!real && ((int64_t(p.Default) - p.Least) % p.Step != 0))
        throw ModeCompileException(item.Line, item.Name + "'s default " + show(p.Default) + " is not on a step of " + show(p.Step) + " from " +
                                                  show(p.Least));
    return p;
}

ModeParam Number(const ModeParamItem& item) {
    const ModeLiteral* literals[] = {item.Least.get(), item.Most.get(), item.Step.get(), item.Default.get()};
    for (auto l : literals)
        if (l && l->Type != ModeType::Int && l->Type != ModeType::Real)
            throw ModeCompileException(item.Line, item.Name + "'s range is numbers");
    ModeType type = ModeType::Int;
    for (auto l : literals)
        if (l && l->Type == ModeType::Real) type = ModeType::Real;
    auto cell = [&](const ModeLiteral& l) { return type == ModeType::Real && l.Type == ModeType::Int ? ModeOperators::Cell(float(l.Bits)) : l.Bits; };
    int least = cell(Need(item.Least));
    int most = cell(Need(item.Most));
    int step = !item.Step ? (type == ModeType::Int ? 1 : 0) : cell(*item.Step);
    int value = !item.Default ? least : cell(*item.Default);
    return Checked(item, ModeParam{item.Name, item.Label, ModeParamKind::Number, type, least, most, step, value, {}, std::nullopt, "", ""},
                   item.Step != nullptr);
}

ModeParam Delay(const ModeParamItem& item) {
    const ModeLiteral* literals[] = {item.Least.get(), item.Most.get(), item.Step.get(), item.Default.get()};
    for (auto l : literals)
        if (l && !l->Time) throw ModeCompileException(item.Line, item.Name + " is a delay: its range is times (10s..2min)");
    int least = Need(item.Least).Bits;
    ModeParam param{item.Name, item.Label, ModeParamKind::Delay, ModeType::Int, least, Need(item.Most).Bits,
                    item.Step ? item.Step->Bits : 1, item.Default ? item.Default->Bits : least, {}, std::nullopt, "", ""};
    return Checked(item, param, item.Step != nullptr);
}

ModeParam Switch(const ModeParamItem& item) {
    if (item.Or && !item.Default && item.DefaultChoice == item.Or)
        return ModeParam{item.Name, item.Label, ModeParamKind::Switch, ModeType::Int, 0, 1, 1, 0, {}, std::nullopt, "", ""};
    if (!item.Default || item.Default->Type != ModeType::Bool)
        throw ModeCompileException(item.Line, item.Name + " is a switch: its default is on or off");
    return ModeParam{item.Name, item.Label, ModeParamKind::Switch, ModeType::Int, 0, 1, 1, item.Default->Bits, {}, std::nullopt, "", ""};
}

ModeParam Choice(const ModeParamItem& item) {
    int index;
    if (!item.DefaultChoice) index = 0;
    else if (item.Or && item.DefaultChoice == item.Or) index = int(item.Choices.size());
    else {
        index = -1;
        for (size_t i = 0; i < item.Choices.size(); i++)
            if (item.Choices[i] == *item.DefaultChoice) {
                index = int(i);
                break;
            }
    }
    if (index < 0)
        throw ModeCompileException(item.Line, item.Name + "'s default \"" + *item.DefaultChoice + "\" is not one of its choices");
    std::set<std::string> distinct(item.Choices.begin(), item.Choices.end());
    if (distinct.size() != item.Choices.size()) throw ModeCompileException(item.Line, item.Name + " names a choice twice");
    return ModeParam{item.Name, item.Label, ModeParamKind::Choice, ModeType::Int, 0, int(item.Choices.size()) - 1, 1, index, item.Choices,
                     std::nullopt, "", ""};
}

ModeParam Optional(const ModeParamItem& item, ModeParam p) {
    if (!item.Or) {
        if (item.DefaultChoice && item.Kind != ModeParamKind::Choice)
            throw ModeCompileException(item.Line, item.Name + "'s default \"" + *item.DefaultChoice + "\" is no value of it");
        return p;
    }
    const std::string& orName = *item.Or;
    if (p.Type == ModeType::Real)
        throw ModeCompileException(item.Line, item.Name + " is a real: or \"" + orName + "\" goes on a whole number, a delay, a switch or a choice");
    bool inChoices = false;
    for (auto& c : p.Choices)
        if (c == orName) inChoices = true;
    if (orName.empty() || inChoices)
        throw ModeCompileException(item.Line, item.Name + "'s or \"" + orName + "\" is a name of its own, not one of its choices");
    if (item.DefaultChoice && *item.DefaultChoice != orName && item.Kind != ModeParamKind::Choice)
        throw ModeCompileException(item.Line, item.Name + "'s default \"" + *item.DefaultChoice + "\" is not \"" + orName + "\"");
    int64_t unset = p.Kind == ModeParamKind::Choice ? int64_t(p.Choices.size()) : int64_t(p.Most) + std::max(p.Step, 1);
    if (unset > 2147483647) throw ModeCompileException(item.Line, item.Name + "'s range has no step past its most for or \"" + orName + "\"");
    bool stated = item.DefaultChoice == orName || (p.Kind == ModeParamKind::Choice && p.Default == int(p.Choices.size()));
    p.Most = int(unset);
    p.Default = stated ? int(unset) : p.Default;
    p.Or = orName;
    return p;
}

}  // namespace ModeParams
}  // namespace fzmode
