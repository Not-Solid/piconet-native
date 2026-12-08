// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeLexer.cs: a mode file cut into tokens (the language's section 3): comments dropped, numbers worked out with their
// units, strings unescaped. A time that is not a whole number of steps is rounded (a half up) and warned of. The text
// is read as the C# reads it, a UTF-16 unit at a time.
#include "lexer.h"

#include <charconv>
#include <cmath>

#include "compiler.h"

namespace fzmode {

namespace {

// The symbols, the longest first, so that ".." is not read as "." twice.
const char16_t* const Symbols[] = {u"..", u"==", u"!=", u"<=", u">=", u"+=", u"-=", u"*=", u"/=", u"{", u"}", u"(", u")", u"[",
                                   u"]",  u";",  u",",  u".",  u"=",  u"<",  u">",  u":",  u"+",  u"-",  u"*", u"×", u"/", u"%", u"&"};

// Past an int of steps at any unit, and well inside a decimal, times 3600 too.
constexpr int MostTimeDigits = 20;

bool IsDigit(char16_t c) { return c >= '0' && c <= '9'; }
bool IsLetter(char16_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool IsLetterOrDigit(char16_t c) { return IsDigit(c) || IsLetter(c); }
bool IsHexDigit(char16_t c) { return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
// char.IsWhiteSpace: the separators (Zs, Zl, Zp), U+0009 to U+000D, U+0085
bool IsWhiteSpace(char16_t c) {
    return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
           c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

// An unsigned 128-bit whole number, multiplied, added and divided by small numbers only: all the times need, the
// same on every target (the Windows build's runtime has no __int128 division).
struct u128 {
    uint64_t hi = 0, lo = 0;
    u128() = default;
    u128(uint64_t v) : lo(v) {}
    // this * k + add (k, add below 2^32)
    u128 MulAdd(uint32_t k, uint32_t add = 0) const {
        uint64_t l0 = (lo & 0xFFFFFFFFu) * k + add;
        uint64_t l1 = (lo >> 32) * k + (l0 >> 32);
        uint64_t h0 = (hi & 0xFFFFFFFFu) * k + (l1 >> 32);
        uint64_t h1 = (hi >> 32) * k + (h0 >> 32);
        u128 r;
        r.lo = (l0 & 0xFFFFFFFFu) | (l1 << 32);
        r.hi = (h0 & 0xFFFFFFFFu) | (h1 << 32);
        return r;
    }
    // this / k, the remainder in rem (k below 2^32)
    u128 Div(uint32_t k, uint32_t& rem) const {
        uint64_t parts[4] = {hi >> 32, hi & 0xFFFFFFFFu, lo >> 32, lo & 0xFFFFFFFFu};
        uint64_t r = 0;
        for (auto& p : parts) {
            uint64_t cur = (r << 32) | p;
            p = cur / k;
            r = cur % k;
        }
        rem = uint32_t(r);
        u128 q;
        q.hi = parts[0] << 32 | parts[1];
        q.lo = parts[2] << 32 | parts[3];
        return q;
    }
    bool IsZero() const { return hi == 0 && lo == 0; }
    friend bool operator<(const u128& a, const u128& b) { return a.hi != b.hi ? a.hi < b.hi : a.lo < b.lo; }
    friend bool operator>(const u128& a, const u128& b) { return b < a; }
};

// A C# decimal as the lexer's times use it: a mantissa and a scale (value = mantissa / 10^scale). Within
// MostTimeDigits, times 3600 and by 1000, nothing is rounded (the C#'s 96 bits hold it all), so this is exact.
struct Decimal {
    u128 m;
    int scale = 0;
};

u128 Scale10(u128 v, int n) {
    while (n-- > 0) v = v.MulAdd(10);
    return v;
}

// decimal.Parse of digits[.digits]
Decimal ParseDecimal(const std::string& digits) {
    Decimal d;
    bool point = false;
    for (char c : digits) {
        if (c == '.') {
            point = true;
            continue;
        }
        d.m = d.m.MulAdd(10, uint32_t(c - '0'));
        if (point) d.scale++;
    }
    return d;
}

// decimal * int (scale kept), decimal / int (the dividend's scale, more as the exact quotient needs)
Decimal Times(Decimal d, int times) {
    d.m = d.m.MulAdd(uint32_t(times));
    return d;
}
Decimal By(Decimal d, int by) {
    uint32_t r;
    u128 q = d.m.Div(uint32_t(by), r);
    while (r != 0) {
        d.m = d.m.MulAdd(10);
        d.scale++;
        q = d.m.Div(uint32_t(by), r);
    }
    d.m = q;
    return d;
}
int Compare(const Decimal& a, const Decimal& b) {
    int s = std::max(a.scale, b.scale);
    u128 x = Scale10(a.m, s - a.scale), y = Scale10(b.m, s - b.scale);
    return x < y ? -1 : x > y ? 1 : 0;
}
// decimal.Floor(d + 0.5m): scale 0. (2m + 10^scale) / (2 x 10^scale), by 2 and then by 10 scale times
Decimal FloorHalfUp(const Decimal& d) {
    Decimal w;
    if (d.scale == 0) {
        w.m = d.m;
    } else {
        u128 x = d.m.MulAdd(2);
        u128 p = Scale10(u128(1), d.scale);
        // x + p
        u128 sum;
        sum.lo = x.lo + p.lo;
        sum.hi = x.hi + p.hi + (sum.lo < x.lo ? 1 : 0);
        uint32_t r;
        sum = sum.Div(2, r);
        for (int i = 0; i < d.scale; i++) sum = sum.Div(10, r);
        w.m = sum;
    }
    w.scale = 0;
    return w;
}
std::string U128Text(u128 v) {
    if (v.IsZero()) return "0";
    std::string s;
    while (!v.IsZero()) {
        uint32_t r;
        v = v.Div(10, r);
        s.insert(s.begin(), char('0' + int(r)));
    }
    return s;
}
// decimal.ToString(InvariantCulture): every digit of its scale
std::string DecimalText(const Decimal& d) {
    std::string digits = U128Text(d.m);
    if (d.scale == 0) return digits;
    if (int(digits.size()) <= d.scale) digits.insert(0, size_t(d.scale + 1 - int(digits.size())), '0');
    return digits.substr(0, digits.size() - size_t(d.scale)) + "." + digits.substr(digits.size() - size_t(d.scale));
}

// float.Parse(text, NumberStyles.Float): correctly rounded; past a float's range infinity (.NET Core 3.0 on)
float ParseReal(const std::string& text) {
    std::string t = text;
    if (!t.empty() && t.back() == '.') t.pop_back();  // ("2." is 2; from_chars stops at the point anyway)
    float value = 0;
    auto r = std::from_chars(t.data(), t.data() + t.size(), value, std::chars_format::general);
    if (r.ec == std::errc::result_out_of_range) {
        // past a float's range (infinity) or below it (0, or a denormal a library calls out of range)
        double wide = 0;
        auto w = std::from_chars(t.data(), t.data() + t.size(), wide, std::chars_format::general);
        if (w.ec == std::errc::result_out_of_range) {
            bool lead = false;
            for (char c : t) {
                if (c == '.' || c == 'E') break;
                if (c != '0') lead = true;
            }
            return lead ? INFINITY : 0.0f;
        }
        return wide > 1.0 ? INFINITY : float(wide);
    }
    return value;
}

class Lexer {
public:
    Lexer(const std::u16string& text, std::vector<std::string>& warnings) : _text(text), _warnings(warnings) {}

    ModeToken Next() {
        SkipSpaceAndComments();
        if (_at >= int(_text.size())) return ModeToken{ModeTokenKind::End, "the end of the file", _line};
        char16_t c = Peek();
        if (IsDigit(c)) return Number();
        if (IsLetter(c) || c == '_') {
            auto w = Word();
            return ModeToken{ModeTokenKind::Name, w, _line};
        }
        if (c == '"') return Text();
        for (auto symbol : Symbols) {
            std::u16string s(symbol);
            if (_text.compare(size_t(_at), s.size(), s) == 0 && size_t(_at) + s.size() <= _text.size()) {
                _at += int(s.size());
                return ModeToken{ModeTokenKind::Symbol, s == u"×" ? "*" : Utf8(s), _line};
            }
        }
        throw ModeCompileException(_line, "'" + Utf8(std::u16string(1, c)) + "' is not part of the language");
    }

private:
    const std::u16string& _text;
    std::vector<std::string>& _warnings;
    int _at = 0;
    int _line = 1;

    char16_t Peek(int ahead = 0) const { return _at + ahead < int(_text.size()) ? _text[size_t(_at + ahead)] : u'\0'; }

    std::string Slice(int start, int end) const { return Utf8(_text.substr(size_t(start), size_t(end - start))); }

    void SkipSpaceAndComments() {
        while (_at < int(_text.size())) {
            char16_t c = Peek();
            if (c == '\n') {
                _line++;
                _at++;
            } else if (IsWhiteSpace(c)) {
                _at++;
            } else if (c == '/' && Peek(1) == '/') {
                while (_at < int(_text.size()) && Peek() != '\n') _at++;
            } else if (c == '/' && Peek(1) == '*') {
                SkipBlockComment();
            } else {
                return;
            }
        }
    }

    void SkipBlockComment() {
        int line = _line;
        size_t end = _text.find(u"*/", size_t(_at + 2));
        if (end == std::u16string::npos) throw ModeCompileException(line, "a comment opened with /* is never closed with */");
        for (size_t i = size_t(_at); i < end; i++)
            if (_text[i] == '\n') _line++;
        _at = int(end) + 2;
    }

    std::string Word() {
        int start = _at;
        while (IsLetterOrDigit(Peek()) || Peek() == '_') _at++;
        return Slice(start, _at);
    }

    ModeToken Text() {
        int line = _line;
        std::u16string value;
        _at++;
        while (true) {
            char16_t c = Peek();
            if (_at >= int(_text.size()) || c == '\n') throw ModeCompileException(line, "a string is not closed with \" on its line");
            _at++;
            if (c == '"') return ModeToken{ModeTokenKind::Text, Utf8(value), line};
            if (c == '\\') {
                char16_t escaped = Peek();
                if (escaped != '"' && escaped != '\\') throw ModeCompileException(line, "a string may escape only \\\" and \\\\");
                _at++;
                c = escaped;
            }
            value += c;
        }
    }

    ModeToken Number() {
        int start = _at;
        if (Peek() == '0' && (Peek(1) == 'x' || Peek(1) == 'X')) return Hex();
        while (IsDigit(Peek())) _at++;
        bool fraction = false;
        // "2." is a real, "5..50" a range.
        if (Peek() == '.' && Peek(1) != '.') {
            fraction = true;
            _at++;
            while (IsDigit(Peek())) _at++;
        }
        // "0.6.5": a game version, which no number reads as
        if (fraction && Peek() == '.' && IsDigit(Peek(1))) {
            _at++;
            while (IsDigit(Peek())) _at++;
            return ModeToken{ModeTokenKind::Version, Slice(start, _at), _line};
        }
        std::string digits = Slice(start, _at);
        auto unit = Unit(digits, fraction);
        if (unit) return *unit;
        return Plain(digits, fraction);
    }

    ModeToken Hex() {
        _at += 2;
        int start = _at;
        while (IsHexDigit(Peek())) _at++;
        std::string digits = Slice(start, _at);
        if (digits.empty() || digits.size() > 8 || IsLetterOrDigit(Peek()))
            throw ModeCompileException(_line, "0x" + digits + " is not a whole number of at most 8 hex digits");
        // Up to 0xFFFFFFFF: a word's bits, as the int they are.
        uint32_t u = 0;
        for (char ch : digits) u = u * 16 + uint32_t(ch <= '9' ? ch - '0' : (ch | 0x20) - 'a' + 10);
        int value = int(u);
        ModeToken t{ModeTokenKind::Whole, "0x" + digits, _line};
        t.Whole = value;
        return t;
    }

    ModeToken Plain(const std::string& digits, bool fraction) {
        if (IsLetter(Peek()) || Peek() == '_') {
            auto w = Word();
            throw ModeCompileException(_line, "'" + digits + w + "' is not a number: a time is written 30s, 500ms, 2min or 90 steps");
        }
        if (fraction) {
            ModeToken t{ModeTokenKind::Fraction, digits, _line};
            t.Real = ParseReal(digits);
            return t;
        }
        // long.TryParse(NumberStyles.None): digits only; past a long, false
        bool ok = true;
        int64_t whole = 0;
        for (char ch : digits) {
            if (whole > (INT64_MAX - (ch - '0')) / 10) {
                ok = false;
                break;
            }
            whole = whole * 10 + (ch - '0');
        }
        if (!ok || whole > 2147483647) throw ModeCompileException(_line, digits + " is larger than an int can hold (2147483647)");
        ModeToken t{ModeTokenKind::Whole, digits, _line};
        t.Whole = whole;
        return t;
    }

    // A number with a unit: written against it (50%, 30s, 500ms, 2min) or after a space (90 steps, 1000 km/h, 300 m).
    std::optional<ModeToken> Unit(const std::string& digits, bool fraction) {
        (void)fraction;
        if (Peek() == '%') {
            _at++;
            ModeToken t{ModeTokenKind::Fraction, digits + "%", _line};
            t.Real = ParseReal(digits + "E-2");
            return t;
        }
        int save = _at;
        bool spaced = false;
        while (Peek() == ' ' || Peek() == '\t') {
            _at++;
            spaced = true;
        }
        if (!IsLetter(Peek())) {
            _at = save;
            return std::nullopt;
        }
        std::string unit = Word();
        bool per = Peek() == '/' && Peek(1) == 'h' && !IsLetterOrDigit(Peek(2)) && unit == "km";
        if (per) {
            _at += 2;
            unit = "km/h";
        }
        std::string text = digits + (spaced ? " " : "") + unit;
        if (!spaced && unit == "s") return Time(text, digits, 60, 1);
        if (!spaced && unit == "ms") return Time(text, digits, 60, 1000);
        if (!spaced && unit == "min") return Time(text, digits, 3600, 1);
        if (unit == "steps") return Time(text, digits, 1, 1);
        if (spaced && (unit == "km/h" || unit == "m")) {
            ModeToken t{ModeTokenKind::Fraction, text, _line};
            t.Real = ParseReal(digits);
            return t;
        }
        if (!spaced) throw ModeCompileException(_line, "'" + text + "' is not a number: a time is written 30s, 500ms, 2min or 90 steps");
        // A name after a number: not a unit, the parser's to judge.
        _at = save;
        return std::nullopt;
    }

    // A time's steps: its digits times `times`, by `by`. More digits than a decimal holds are past any int of steps.
    ModeToken Time(const std::string& text, const std::string& digits, int times, int by) {
        if (digits.size() > size_t(MostTimeDigits))
            throw ModeCompileException(_line, digits.substr(0, MostTimeDigits) + "... is longer than an int of steps can hold");
        Decimal steps = By(Times(ParseDecimal(digits), times), by);
        Decimal whole = FloorHalfUp(steps);
        if (Compare(whole, steps) != 0) {
            _warnings.push_back(ModeCompiler::Message(_line, text + " is " + DecimalText(steps) + " steps at 60 a second: it is taken as " +
                                                                 DecimalText(whole)));
        }
        if (whole.m > u128(uint64_t(2147483647))) throw ModeCompileException(_line, text + " is longer than an int of steps can hold");
        ModeToken t{ModeTokenKind::Time, text, _line};
        t.Whole = int64_t(whole.m.lo);
        return t;
    }
};

}  // namespace

namespace ModeLexer {

std::vector<ModeToken> Tokens(const std::string& text, std::vector<std::string>& warnings) {
    std::u16string units = Utf16(text);
    Lexer lexer(units, warnings);
    std::vector<ModeToken> tokens;
    while (true) {
        tokens.push_back(lexer.Next());
        if (tokens.back().Kind == ModeTokenKind::End) break;
    }
    return tokens;
}

}  // namespace ModeLexer

}  // namespace fzmode
