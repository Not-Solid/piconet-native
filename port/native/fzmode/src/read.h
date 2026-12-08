// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModePackage.cs's Read (and ModeReader) and ModeCode.cs's Check: a package's bytes read back and checked as the service
// takes an upload (owner: read.cpp, code.cpp). A package refused throws ModeInternalError with the C#'s exception type
// (InvalidDataException) and its message.
#pragma once

#include "package.h"

namespace fzmode {

// ModePackage.Read: every section in its place, every count within the api's limits, every word known, and the code a
// run of whole operations whose jumps land on operations (ModeCode::Check), nothing of a later rule set.
ModePackage ReadPackage(const std::vector<uint8_t>& package);

namespace ModeCode {
void Check(const ModePackage& package);
}

}  // namespace fzmode
