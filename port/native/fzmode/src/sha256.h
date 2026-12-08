// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// SHA-256 (FIPS 180-4), self-contained: the package's content hash (ModePackage.Hash).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace fzmode {
std::array<uint8_t, 32> Sha256(const uint8_t* data, size_t length);
}
