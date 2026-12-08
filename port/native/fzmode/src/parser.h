// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeParser.cs and ModeLibrary.cs: tokens to the file's items; the standard library's macros and subs (owner:
// parser.cpp, library.cpp).
#pragma once

#include "common.h"

namespace fzmode {

// ModeLibrary.cs's ModeMacro: its parameters (kind time, int or block; name) and its body's tokens.
struct ModeMacro {
    std::string Name;
    std::vector<std::pair<std::string, std::string>> Params;  // (Kind, Name)
    std::vector<ModeToken> Body;
};
// (a C# Dictionary<string, ModeMacro>; nothing enumerates it in an order that shows)
using ModeMacros = std::map<std::string, ModeMacro>;

namespace ModeParser {
extern const char* const SetValue;  // "(where)"
std::vector<ItemP> Parse(const std::vector<ModeToken>& tokens, const ModeMacros& macros);
struct LibraryItems {
    ModeMacros Macros;
    std::vector<SubP> Subs;
};
LibraryItems Library(const std::vector<ModeToken>& tokens);
}  // namespace ModeParser

namespace ModeLibrary {
// std.fzmode's, read once (StdLibraryText); a library that does not read throws ModeInternalError
// ("InvalidOperationException", "the standard library does not read: line N: ...").
const ModeParser::LibraryItems& Std();
// Any library text (ModeCompiler.Compile(source, library)).
ModeParser::LibraryItems Read(const std::string& text);
}  // namespace ModeLibrary

}  // namespace fzmode
