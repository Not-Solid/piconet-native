// ModeLexer.cs: a mode file to tokens (owner: lexer.cpp).
#pragma once

#include "common.h"

namespace fzmode {
namespace ModeLexer {
// The file's tokens, an End last; warnings appended (a time rounded to whole steps). Throws ModeCompileException.
std::vector<ModeToken> Tokens(const std::string& text, std::vector<std::string>& warnings);
}  // namespace ModeLexer
}  // namespace fzmode
