// SHA-1 and SHA-256 as hex (helpers.h), written from FIPS 180-4 (Secure Hash Standard, August 2015): the padding of
// section 5.1.1, the functions of 4.1.1 and 4.1.2, the constants of 4.2.1 and 4.2.2, the initial values of 5.3.1 and
// 5.3.3, the computations of 6.1.2 and 6.2.2.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <array>
#include <bit>

#include "helpers.h"

namespace fzgx
{
namespace
{
// The message in 64-byte blocks, padded (5.1.1): a 1 bit, zeros, and the length in bits as a big-endian 64-bit number
// at the end of the last block. `block` gets each block's sixteen big-endian words.
template <typename Block>
void Blocks(const void* data, std::size_t size, Block&& block)
{
  const u8* bytes = static_cast<const u8*>(data);
  std::array<u32, 16> w{};
  const auto words = [&w](const u8* b) {
    for (int t = 0; t < 16; ++t)
      w[t] = u32{b[4 * t]} << 24 | u32{b[4 * t + 1]} << 16 | u32{b[4 * t + 2]} << 8 | u32{b[4 * t + 3]};
  };
  std::size_t at = 0;
  for (; size - at >= 64; at += 64)
  {
    words(bytes + at);
    block(w);
  }
  // the tail, the 1 bit and the length: one block, or two when fewer than 9 bytes are left in the first
  std::array<u8, 128> tail{};
  const std::size_t rest = size - at;
  for (std::size_t i = 0; i < rest; ++i)
    tail[i] = bytes[at + i];
  tail[rest] = 0x80;
  const std::size_t total = rest + 9 <= 64 ? 64 : 128;
  const u64 bits = static_cast<u64>(size) * 8;
  for (int i = 0; i < 8; ++i)
    tail[total - 1 - i] = static_cast<u8>(bits >> (8 * i));
  for (std::size_t b = 0; b < total; b += 64)
  {
    words(tail.data() + b);
    block(w);
  }
}

template <std::size_t N>
std::string Hex(const std::array<u32, N>& h)
{
  std::string text;
  text.reserve(8 * N);
  for (const u32 word : h)
    text += std::format("{:08x}", word);
  return text;
}

constexpr u32 Ch(u32 x, u32 y, u32 z) { return (x & y) ^ (~x & z); }
constexpr u32 Parity(u32 x, u32 y, u32 z) { return x ^ y ^ z; }
constexpr u32 Maj(u32 x, u32 y, u32 z) { return (x & y) ^ (x & z) ^ (y & z); }
}  // namespace

std::string Sha1Hex(const void* data, std::size_t size)
{
  std::array<u32, 5> h = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u};
  Blocks(data, size, [&h](const std::array<u32, 16>& m) {
    std::array<u32, 80> w;
    for (int t = 0; t < 16; ++t)
      w[t] = m[t];
    for (int t = 16; t < 80; ++t)
      w[t] = std::rotl(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);
    u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int t = 0; t < 80; ++t)
    {
      u32 f, k;
      if (t < 20)
        f = Ch(b, c, d), k = 0x5a827999u;
      else if (t < 40)
        f = Parity(b, c, d), k = 0x6ed9eba1u;
      else if (t < 60)
        f = Maj(b, c, d), k = 0x8f1bbcdcu;
      else
        f = Parity(b, c, d), k = 0xca62c1d6u;
      const u32 temp = std::rotl(a, 5) + f + e + k + w[t];
      e = d, d = c, c = std::rotl(b, 30), b = a, a = temp;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
  });
  return Hex(h);
}

std::string Sha256Hex(const void* data, std::size_t size)
{
  // the first 32 bits of the fractional parts of the cube roots of the first sixty-four primes (4.2.2)
  static constexpr std::array<u32, 64> K = {
      0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
      0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
      0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
      0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
      0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
      0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
      0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
      0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
  // the first 32 bits of the fractional parts of the square roots of the first eight primes (5.3.3)
  std::array<u32, 8> h = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                          0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
  Blocks(data, size, [&h](const std::array<u32, 16>& m) {
    const auto big_sigma0 = [](u32 x) { return std::rotr(x, 2) ^ std::rotr(x, 13) ^ std::rotr(x, 22); };
    const auto big_sigma1 = [](u32 x) { return std::rotr(x, 6) ^ std::rotr(x, 11) ^ std::rotr(x, 25); };
    const auto small_sigma0 = [](u32 x) { return std::rotr(x, 7) ^ std::rotr(x, 18) ^ (x >> 3); };
    const auto small_sigma1 = [](u32 x) { return std::rotr(x, 17) ^ std::rotr(x, 19) ^ (x >> 10); };
    std::array<u32, 64> w;
    for (int t = 0; t < 16; ++t)
      w[t] = m[t];
    for (int t = 16; t < 64; ++t)
      w[t] = small_sigma1(w[t - 2]) + w[t - 7] + small_sigma0(w[t - 15]) + w[t - 16];
    u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int t = 0; t < 64; ++t)
    {
      const u32 t1 = hh + big_sigma1(e) + Ch(e, f, g) + K[t] + w[t];
      const u32 t2 = big_sigma0(a) + Maj(a, b, c);
      hh = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
  });
  return Hex(h);
}
}  // namespace fzgx
