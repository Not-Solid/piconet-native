// SHA-256 (FIPS 180-4), self-contained: the package's content hash (ModePackage.Hash).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace fzmode {
std::array<uint8_t, 32> Sha256(const uint8_t* data, size_t length);
}
