// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// common.h's helpers: .NET's number text, UTF-8 and UTF-16, the C# string helpers, ModeLimits, ModeBytes, ModeParam.
#include <charconv>
#include <cmath>

#include "common.h"

namespace fzmode {

std::string Str(int64_t value) { return std::to_string(value); }

// .NET Core 3.0+'s shortest round-trip text: the digits and exponent of std::to_chars's shortest scientific form, laid
// out as .NET's "R": fixed unless the exponent is below -4 or at least `scientificFrom` (9 a float, 17 a double), then
// d[.ddd]E+XX with at least two exponent digits.
static std::string Shortest(const char* sci, bool negative, int scientificFrom) {
    // sci: "d[.ddd]e[+-]XX"
    std::string digits;
    const char* p = sci;
    while (*p && *p != 'e') {
        if (*p != '.') digits += *p;
        p++;
    }
    int exponent = *p == 'e' ? std::atoi(p + 1) : 0;
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    std::string out = negative ? "-" : "";
    if (exponent >= scientificFrom || exponent < -4) {
        out += digits[0];
        if (digits.size() > 1) out += "." + digits.substr(1);
        out += exponent < 0 ? "E-" : "E+";
        int e = exponent < 0 ? -exponent : exponent;
        if (e < 10) out += "0";
        out += std::to_string(e);
        return out;
    }
    if (exponent < 0) {
        out += "0." + std::string(size_t(-exponent - 1), '0') + digits;
    } else if (int(digits.size()) <= exponent + 1) {
        out += digits + std::string(size_t(exponent + 1 - int(digits.size())), '0');
    } else {
        out += digits.substr(0, size_t(exponent + 1)) + "." + digits.substr(size_t(exponent + 1));
    }
    return out;
}

std::string NetFloat(float value) {
    if (std::isnan(value)) return "NaN";
    if (std::isinf(value)) return value > 0 ? "Infinity" : "-Infinity";
    if (value == 0) return std::signbit(value) ? "-0" : "0";
    char buf[64];
    auto r = std::to_chars(buf, buf + sizeof buf - 1, std::fabs(value), std::chars_format::scientific);
    *r.ptr = 0;
    return Shortest(buf, std::signbit(value), 9);
}

std::string NetDouble(double value) {
    if (std::isnan(value)) return "NaN";
    if (std::isinf(value)) return value > 0 ? "Infinity" : "-Infinity";
    if (value == 0) return std::signbit(value) ? "-0" : "0";
    char buf[64];
    auto r = std::to_chars(buf, buf + sizeof buf - 1, std::fabs(value), std::chars_format::scientific);
    *r.ptr = 0;
    return Shortest(buf, std::signbit(value), 17);
}

std::u16string Utf16(const std::string& s) {
    std::u16string out;
    out.reserve(s.size());
    size_t i = 0, n = s.size();
    auto cont = [&](size_t k) { return k < n && (uint8_t(s[k]) & 0xC0) == 0x80; };
    while (i < n) {
        uint8_t b = uint8_t(s[i]);
        uint32_t cp;
        size_t len;
        if (b < 0x80) {
            cp = b;
            len = 1;
        } else if (b >= 0xC2 && b <= 0xDF && cont(i + 1)) {
            cp = (b & 0x1Fu) << 6 | (uint8_t(s[i + 1]) & 0x3Fu);
            len = 2;
        } else if (b >= 0xE0 && b <= 0xEF && cont(i + 1) && cont(i + 2)) {
            cp = (b & 0x0Fu) << 12 | (uint8_t(s[i + 1]) & 0x3Fu) << 6 | (uint8_t(s[i + 2]) & 0x3Fu);
            len = 3;
            if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) {
                out += char16_t(0xFFFD);
                i++;
                continue;
            }
        } else if (b >= 0xF0 && b <= 0xF4 && cont(i + 1) && cont(i + 2) && cont(i + 3)) {
            cp = (b & 0x07u) << 18 | (uint8_t(s[i + 1]) & 0x3Fu) << 12 | (uint8_t(s[i + 2]) & 0x3Fu) << 6 | (uint8_t(s[i + 3]) & 0x3Fu);
            len = 4;
            if (cp < 0x10000 || cp > 0x10FFFF) {
                out += char16_t(0xFFFD);
                i++;
                continue;
            }
        } else {
            out += char16_t(0xFFFD);
            i++;
            continue;
        }
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out += char16_t(0xD800 + (cp >> 10));
            out += char16_t(0xDC00 + (cp & 0x3FF));
        } else {
            out += char16_t(cp);
        }
        i += len;
    }
    return out;
}

std::string Utf8(const std::u16string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        uint32_t cp = s[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (s[i + 1] - 0xDC00);
            i++;
        } else if (cp >= 0xD800 && cp <= 0xDFFF) {
            cp = 0xFFFD;
        }
        if (cp < 0x80) {
            out += char(cp);
        } else if (cp < 0x800) {
            out += char(0xC0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += char(0xE0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        } else {
            out += char(0xF0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 0x3F));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
    }
    return out;
}

int Length16(const std::string& utf8) { return int(Utf16(utf8).size()); }

bool IsAsciiLetter(char16_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool IsAsciiDigit(char16_t c) { return c >= '0' && c <= '9'; }

static bool IsWhite16(char16_t c) {
    return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
           c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

std::string TrimWhite(const std::string& s) {
    auto u = Utf16(s);
    size_t a = 0, b = u.size();
    while (a < b && IsWhite16(u[a])) a++;
    while (b > a && IsWhite16(u[b - 1])) b--;
    return Utf8(u.substr(a, b - a));
}

std::string TrimSpaces(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && s[a] == ' ') a++;
    while (b > a && s[b - 1] == ' ') b--;
    return s.substr(a, b - a);
}

std::string Join(const std::string& separator, const std::vector<std::string>& parts) {
    std::string out;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i) out += separator;
        out += parts[i];
    }
    return out;
}
bool StartsWith(const std::string& s, const std::string& prefix) { return s.compare(0, prefix.size(), prefix) == 0 && s.size() >= prefix.size(); }
bool EndsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}
bool Contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// ---- ModeLimits ----
namespace ModeLimits {
ModeCompileException TooDeep(int line) {
    return ModeCompileException(line, "this is nested too deep: a mode goes at most " + Str(MostNesting) +
                                          " levels (brackets, blocks, a run of operators, subs calling subs); put a part of it in a local");
}
int Depth(int line, const std::vector<const ModeExpr*>& parts) {
    int depth = 1;
    for (auto part : parts) depth = std::max(depth, 1 + (part ? part->Depth() : 0));
    if (depth > MostNesting) throw TooDeep(line);
    return depth;
}
}  // namespace ModeLimits

// ---- ModeBytes ----
static ModeInternalError Overflow() { return ModeInternalError("OverflowException", "Arithmetic operation resulted in an overflow."); }
void ModeBytes::U8(int value) {
    if (value < 0 || value > 255) throw Overflow();
    bytes_.push_back(uint8_t(value));
}
void ModeBytes::U16(int value) {
    if (value < 0 || value > 65535) throw Overflow();
    bytes_.push_back(uint8_t(value >> 8));
    bytes_.push_back(uint8_t(value));
}
void ModeBytes::I32(int value) { U32(uint32_t(value)); }
void ModeBytes::U32(uint32_t value) {
    bytes_.push_back(uint8_t(value >> 24));
    bytes_.push_back(uint8_t(value >> 16));
    bytes_.push_back(uint8_t(value >> 8));
    bytes_.push_back(uint8_t(value));
}
void ModeBytes::Patch(int at, uint32_t value) {
    bytes_[size_t(at)] = uint8_t(value >> 24);
    bytes_[size_t(at) + 1] = uint8_t(value >> 16);
    bytes_[size_t(at) + 2] = uint8_t(value >> 8);
    bytes_[size_t(at) + 3] = uint8_t(value);
}
void ModeBytes::Text(const std::string& utf8) {
    // (Encoding.UTF8.GetBytes of the C# string: the text is already UTF-8; a lone surrogate would be U+FFFD)
    U16(int(utf8.size()));
    Bytes(reinterpret_cast<const uint8_t*>(utf8.data()), utf8.size());
}

// ---- ModeParam ----
static float Bits2Float(int v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
int ModeParam::Top() const {
    if (!Or) return Most;
    return Kind == ModeParamKind::Choice ? Most - 1 : Most - std::max(Step, 1);
}
bool ModeParam::Holds(int value) const {
    if (Type == ModeType::Real) {
        float v = Bits2Float(value);
        return v >= Bits2Float(Least) && v <= Bits2Float(Most);
    }
    return value >= Least && value <= Most;
}
bool ModeParam::Fits(int value) const {
    return Holds(value) && (Type == ModeType::Real || Step <= 1 || (int64_t(value) - Least) % Step == 0);
}

}  // namespace fzmode
