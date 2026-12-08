// chat_mask.h: the launcher's "Hide swear words" (Launcher.Core ChatMask, on by default): a chat line's swear words and
// the server's always-blocked words masked (****) where they are written, found as Online.Protocol's WordList finds
// them over its TextFold (case, accents, look-alike letters, invisible characters taken off; digits and signs for
// letters, repeated letters, punctuation between letters, spaced-out letters, plurals). A port of WordList.cs and
// TextFold.cs (protocol 0.6.5), held to ChatMask.Of's own results (tests/test_mask.cpp over vectors/masks.tsv,
// recorded by tests/record). The tables (chat_tables.inc: the fold of every code point, the regex classes of every
// UTF-16 unit, the lists as shipped) are written by `Record chattables` from the launcher's .NET and Online.Protocol;
// net/README.md "Hide swear words".
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <string>
#include <string_view>

namespace fzgx::net::chat
{
// the text (UTF-8) with every character of each word found, but spaces, written as '*' (WordList.Masked over
// ChatWords.Masked: the swear words, then the always-blocked words); invalid UTF-8 is read as U+FFFD
std::string Masked(std::string_view text);
}

extern "C" {
// the C side's (app_menu.c): masks `text` (UTF-8, 0-ended, `bytes` its room) in place
void app_chat_mask(char* text, int bytes);
}
