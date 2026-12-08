// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The emitter's own helpers (emitter*.cpp): the C# LINQ lookups over the generated tables, with their exceptions.
#pragma once

#include "emitter.h"
#include "package.h"
#include "parser.h"

namespace fzmode {
namespace EmitterTables {

// FirstOrDefault(r => r.Name == name): null for the C#'s default (Name null)
inline const ModeWords::SeatReadRow* SeatRead(const std::string& name) {
    for (auto& r : ModeWords::SeatReads)
        if (r.Name == name) return &r;
    return nullptr;
}
inline const ModeWords::RaceReadRow* RaceRead(const std::string& name) {
    for (auto& r : ModeWords::RaceReads)
        if (r.Name == name) return &r;
    return nullptr;
}
inline const ModeWords::ActionRow* Action(const std::string& name) {
    for (auto& a : ModeWords::Actions)
        if (a.Name == name) return &a;
    return nullptr;
}
inline const ModeWords::ActionRow* Action(ModeAction id) {
    for (auto& a : ModeWords::Actions)
        if (a.Id == id) return &a;
    return nullptr;
}
// First(...): the C#'s InvalidOperationException when none
inline ModeInternalError NoMatch() { return ModeInternalError("InvalidOperationException", "Sequence contains no matching element"); }
inline ModeInternalError NoKey(const std::string& key) {
    return ModeInternalError("KeyNotFoundException", "The given key '" + key + "' was not present in the dictionary.");
}
inline ModeInternalError OutOfRange() {
    return ModeInternalError("ArgumentOutOfRangeException",
                             "Index was out of range. Must be non-negative and less than the size of the collection. (Parameter 'index')");
}
// ModeWords.Choices[choice]
inline const std::vector<std::string>& Choices(const std::string& choice) {
    for (auto& [name, values] : ModeWords::Choices)
        if (name == choice) return values;
    throw NoKey(choice);
}
// ModeOperators.Binary[op]
inline const ModeOperator& BinaryOp(const std::string& op) {
    auto o = ModeOperators::Binary(op);
    if (!o) throw NoKey(op);
    return *o;
}
// list[i] with the C#'s bounds check
template <class T>
inline const T& At(const std::vector<T>& list, size_t i) {
    if (i >= list.size()) throw OutOfRange();
    return list[i];
}
inline std::string Message(int line, const std::string& message) { return "line " + Str(line) + ": " + message; }

}  // namespace EmitterTables
}  // namespace fzmode
