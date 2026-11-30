// ModeParams.cs and ModeSubCalls.cs, for compiler.cpp.
#pragma once

#include <functional>

#include "operators.h"
#include "package.h"

namespace fzmode {

namespace ModeParams {
ModeParam Number(const ModeParamItem& item);
ModeParam Delay(const ModeParamItem& item);
ModeParam Switch(const ModeParamItem& item);
ModeParam Choice(const ModeParamItem& item);
ModeParam Optional(const ModeParamItem& item, ModeParam p);
}  // namespace ModeParams

namespace ModeSubCalls {
// Refuses sub when a chain of its calls comes back to it; find gives the sub a name names (null: not a sub).
void RefuseCycle(const ModeSubItem& sub, const std::function<const ModeSubItem*(const std::string&)>& find);
}

}  // namespace fzmode
