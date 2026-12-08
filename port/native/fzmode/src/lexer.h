// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeLexer.cs: a mode file to tokens (owner: lexer.cpp).
#pragma once

#include "common.h"

namespace fzmode {
namespace ModeLexer {
// The file's tokens, an End last; warnings appended (a time rounded to whole steps). Throws ModeCompileException.
std::vector<ModeToken> Tokens(const std::string& text, std::vector<std::string>& warnings);
}  // namespace ModeLexer
}  // namespace fzmode
