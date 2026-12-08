// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeCompiler.cs: the one compiler of game modes (owner: compiler.cpp).
#pragma once

#include "package.h"
#include "parser.h"

namespace fzmode {

struct ModeCompilation {
    std::optional<std::vector<uint8_t>> Package;  // none when the file has an error
    std::shared_ptr<ModePackage> Mode;
    std::optional<std::string> Hash;
    std::optional<std::string> ShareCode;
    int64_t Budget = 0;
    std::vector<std::string> Errors;  // "line N: message"
    std::vector<std::string> Warnings;
    bool Succeeded() const { return Errors.empty(); }
};

namespace ModeCompiler {
std::string Message(int line, const std::string& message);
// Compile(source): with the standard library. A ModeInternalError (what the C# would throw past its catch) leaves.
ModeCompilation Compile(const std::string& source);
// Compile(source, library): with another library's text.
ModeCompilation Compile(const std::string& source, const std::string& library);
ModeCompilation Compile(const std::string& source, const ModeParser::LibraryItems& library);
}  // namespace ModeCompiler

}  // namespace fzmode
