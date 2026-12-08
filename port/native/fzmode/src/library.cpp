// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeLibrary.cs: the standard library of the api this build compiles, std.fzmode (the generated StdLibraryText, as the
// C# build embeds it), written in the language and compiled with every mode file (the language's section 9).
#include "compiler.h"
#include "lexer.h"
#include "parser.h"

namespace fzmode {
namespace ModeLibrary {

ModeParser::LibraryItems Read(const std::string& text) {
    try {
        std::vector<std::string> warnings;
        return ModeParser::Library(ModeLexer::Tokens(text, warnings));
    } catch (const ModeCompileException& error) {
        throw ModeInternalError("InvalidOperationException",
                                "the standard library does not read: " + ModeCompiler::Message(error.Line, error.Message));
    }
}

const ModeParser::LibraryItems& Std() {
    // (a Lazy: read once; a failure is kept and thrown again at every use, as Lazy keeps it)
    static const auto state = []() -> std::pair<std::shared_ptr<ModeParser::LibraryItems>, std::shared_ptr<ModeInternalError>> {
        try {
            return {std::make_shared<ModeParser::LibraryItems>(Read(StdLibraryText)), nullptr};
        } catch (const ModeInternalError& e) {
            return {nullptr, std::make_shared<ModeInternalError>(e)};
        }
    }();
    if (state.second) throw *state.second;
    return *state.first;
}

}  // namespace ModeLibrary
}  // namespace fzmode
