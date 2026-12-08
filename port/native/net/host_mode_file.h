// A custom lobby host's own game mode file: piconet-launcher 0.6.5's Launcher.Core/Files/HostModeFile.cs (Read, Of),
// compiled with the native program's own .fzmode compiler (port/native/fzmode, the C#'s compiler byte for byte: the
// server compiles the same text and gets the same hash). The data is custom_rules.h's rules::HostModeFile.
// Held to the C# by tests/test_rules (the `modefile` cases of make_rules.py, recorded by record/ Record rules).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <optional>
#include <string>

#include "custom_rules.h"

namespace fzgx::net
{
namespace rules
{
// a file read, or in a line for the player why it is none (HostModeFile.Read/Of's (File, Problem))
struct ModeFileRead
{
  std::optional<HostModeFile> file;
  std::string problem;
};
// HostModeFile.Read: the file at a path (UTF-8): "That file can't be read.", or a file longer than a mode's most in
// bytes (MostModeFile * 4) "That file is too big for a mode." without reading it, else Of its text. file = its name.
ModeFileRead ReadModeFile(const std::string& path);
// HostModeFile.Of: a file's text (UTF-8; read as .NET reads a file: a BOM dropped, a byte that is not UTF-8 U+FFFD):
// "That file is too big for a mode." past MostModeFile UTF-16 units, else compiled: "Not a mode: " and the compiler's
// first error ("Not a mode: line 5: ..."), or the mode
ModeFileRead ModeFileOf(const std::string& text);
// the last part of a path ("C:\\Modes\\tick-tally.fzmode" and "/x/tick-tally.fzmode": "tick-tally.fzmode")
std::string FileNameOf(const std::string& path);
}  // namespace rules
}  // namespace fzgx::net
