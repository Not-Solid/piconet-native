// chat_mask.cpp: the launcher's "Hide swear words" (chat_mask.h). WordList.cs builds one .NET regex of its terms; here
// each term is the same pattern as a small node list, run by a backtracking matcher that tries what the regex tries
// in the order it tries it (greedy runs longest first, the lazy one shortest first, the alternatives in turn, the
// terms in the list's order at each place, the next match from the end of the last), so a match spans what the
// regex's does and the mask covers the same characters.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "chat_mask.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace fzgx::net::chat
{
namespace
{
struct ChatDrop
{
  std::uint32_t a, b;
};
struct ChatFold
{
  std::uint32_t cp;
  std::uint8_t n;
  std::uint16_t u[2];
};
struct ChatClass
{
  std::uint32_t a, b;
  std::uint8_t k;
};
#include "chat_tables.inc"

using Units = std::u16string;

// ---- the text ----

Units FromUtf8(std::string_view s)
{
  Units out;
  out.reserve(s.size());
  std::size_t i = 0;
  while (i < s.size())
  {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    std::uint32_t cp = 0xFFFD;
    std::size_t n = 1;
    auto cont = [&](std::size_t k) { return i + k < s.size() && (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80; };
    auto at = [&](std::size_t k) { return static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + k]) & 0x3F); };
    if (c < 0x80)
      cp = c;
    else if (c >= 0xC2 && c <= 0xDF && cont(1))
      cp = ((c & 0x1Fu) << 6) | at(1), n = 2;
    else if (c >= 0xE0 && c <= 0xEF && cont(1) && cont(2))
    {
      const std::uint32_t v = ((c & 0x0Fu) << 12) | (at(1) << 6) | at(2);
      if (v >= 0x800 && (v < 0xD800 || v > 0xDFFF))
        cp = v, n = 3;
    }
    else if (c >= 0xF0 && c <= 0xF4 && cont(1) && cont(2) && cont(3))
    {
      const std::uint32_t v = ((c & 0x07u) << 18) | (at(1) << 12) | (at(2) << 6) | at(3);
      if (v >= 0x10000 && v <= 0x10FFFF)
        cp = v, n = 4;
    }
    i += n;
    if (cp > 0xFFFF)
      out.push_back(static_cast<char16_t>(0xD800 + ((cp - 0x10000) >> 10))),
          out.push_back(static_cast<char16_t>(0xDC00 + ((cp - 0x10000) & 0x3FF)));
    else
      out.push_back(static_cast<char16_t>(cp));
  }
  return out;
}

std::string ToUtf8(const Units& u)
{
  std::string out;
  out.reserve(u.size());
  for (std::size_t i = 0; i < u.size(); i++)
  {
    std::uint32_t cp = u[i];
    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < u.size() && u[i + 1] >= 0xDC00 && u[i + 1] <= 0xDFFF)
      cp = 0x10000 + ((cp - 0xD800) << 10) + (u[i + 1] - 0xDC00u), i++;
    else if (cp >= 0xD800 && cp <= 0xDFFF)
      cp = 0xFFFD;
    if (cp < 0x80)
      out += static_cast<char>(cp);
    else if (cp < 0x800)
      out += static_cast<char>(0xC0 | (cp >> 6)), out += static_cast<char>(0x80 | (cp & 0x3F));
    else if (cp < 0x10000)
      out += static_cast<char>(0xE0 | (cp >> 12)), out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)),
          out += static_cast<char>(0x80 | (cp & 0x3F));
    else
      out += static_cast<char>(0xF0 | (cp >> 18)), out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)),
          out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)), out += static_cast<char>(0x80 | (cp & 0x3F));
  }
  return out;
}

// the regex's classes of a UTF-16 unit: 1 \p{L}, 2 \p{N}, 4 \s; 8 char.IsWhiteSpace
int ClassOf(char16_t c)
{
  const auto* end = kChatClass + sizeof kChatClass / sizeof kChatClass[0];
  const auto* it = std::upper_bound(kChatClass, end, static_cast<std::uint32_t>(c),
                                    [](std::uint32_t v, const ChatClass& r) { return v < r.a; });
  if (it == kChatClass)
    return 0;
  --it;
  return c <= it->b ? it->k : 0;
}
bool Ln(char16_t c) { return (ClassOf(c) & 3) != 0; }

// TextFold.Of: the folded text, and for each of its units the original's units it came from
struct Folded
{
  Units text;
  std::vector<int> starts, ends;
};

Folded Fold(const Units& t)
{
  Folded f;
  std::size_t i = 0;
  while (i < t.size())
  {
    const std::size_t at = i;
    std::uint32_t cp = t[i];
    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < t.size() && t[i + 1] >= 0xDC00 && t[i + 1] <= 0xDFFF)
      cp = 0x10000 + ((cp - 0xD800) << 10) + (t[i + 1] - 0xDC00u), i += 2;
    else
      i += 1;
    auto put = [&](char16_t u) {
      f.text.push_back(u);
      f.starts.push_back(static_cast<int>(at));
      f.ends.push_back(static_cast<int>(i));
    };
    if (cp < 0x80)
    {
      put(static_cast<char16_t>(cp >= 'A' && cp <= 'Z' ? cp + 32 : cp));
      continue;
    }
    if (cp >= 0xD800 && cp <= 0xDFFF)
      continue;   // (half of a pair, alone: TextFold's "")
    const auto* dend = kChatDrop + sizeof kChatDrop / sizeof kChatDrop[0];
    const auto* d = std::upper_bound(kChatDrop, dend, cp, [](std::uint32_t v, const ChatDrop& r) { return v < r.a; });
    if (d != kChatDrop && cp <= (d - 1)->b)
      continue;
    const auto* fend = kChatFold + sizeof kChatFold / sizeof kChatFold[0];
    const auto* m = std::lower_bound(kChatFold, fend, cp, [](const ChatFold& r, std::uint32_t v) { return r.cp < v; });
    if (m != fend && m->cp == cp)
    {
      for (int k = 0; k < m->n; k++)
        put(static_cast<char16_t>(m->u[k]));
      continue;
    }
    for (std::size_t k = at; k < i; k++)
      put(t[k]);
  }
  return f;
}

// ---- a term's pattern (WordList.Pattern) ----

enum class Set
{
  Chars,        // the term's letter as it may be written (Class)
  Word,         // [\p{L}\p{N}]
  Between,      // [^\p{L}\p{N}\s!|@$+]
  SpacedTail,   // [^\p{L}\p{N}!|@$+]
  NotWord,      // [^\p{L}\p{N}]
  Space,        // \s
};

struct Node
{
  enum Kind
  {
    NoWordBefore,   // (?<![\p{L}\p{N}])
    NoWordAfter,    // (?![\p{L}\p{N}])
    Run,            // a set, min .. max times, greedy or lazy
    Alt,            // (?:a|b)
  } kind;
  Set set = Set::Chars;
  std::u16string chars;
  int min = 0, max = -1;   // (-1: no end)
  bool lazy = false;
  std::vector<std::vector<Node>> alts;
  explicit Node(Kind k) : kind(k) {}
};

bool In(const Node& n, char16_t c)
{
  static constexpr std::u16string_view kSigns = u"!|@$+";
  const int k = ClassOf(c);
  switch (n.set)
  {
  case Set::Chars: return n.chars.find(c) != std::u16string::npos;
  case Set::Word: return (k & 3) != 0;
  case Set::Between: return (k & 7) == 0 && kSigns.find(c) == std::u16string_view::npos;
  case Set::SpacedTail: return (k & 3) == 0 && kSigns.find(c) == std::u16string_view::npos;
  case Set::NotWord: return (k & 3) == 0;
  case Set::Space: return (k & 4) != 0;
  }
  return false;
}

Node RunOf(Set s, int min, int max, bool lazy = false, std::u16string chars = {})
{
  Node n(Node::Run);
  n.set = s, n.min = min, n.max = max, n.lazy = lazy, n.chars = std::move(chars);
  return n;
}

// WordList.Class: the characters a letter of a term may be written as
std::u16string ClassChars(char c)
{
  switch (c)
  {
  case 'a': return u"a4@";
  case 'b': return u"b8";
  case 'e': return u"e3";
  case 'g': return u"g96";
  case 'i': return u"i1!|";
  case 'l': return u"l1|";
  case 'o': return u"o0";
  case 's': return u"s5$";
  case 't': return u"t7+";
  case 'u': return u"uv";
  case 'z': return u"z2";
  default: return std::u16string(1, static_cast<char16_t>(c));
  }
}

std::vector<std::string> Split(const std::string& s, char by, bool dropEmpty)
{
  std::vector<std::string> out;
  std::size_t at = 0;
  while (true)
  {
    const std::size_t e = s.find(by, at);
    std::string part = s.substr(at, e == std::string::npos ? std::string::npos : e - at);
    if (!(dropEmpty && part.empty()))
      out.push_back(std::move(part));
    if (e == std::string::npos)
      break;
    at = e + 1;
  }
  return out;
}

std::vector<Node> Pattern(const std::string& term)
{
  const bool inside = !term.empty() && term.front() == '*', insideAfter = !term.empty() && term.back() == '*';
  std::string core = term;
  while (!core.empty() && core.front() == '*')
    core.erase(0, 1);
  while (!core.empty() && core.back() == '*')
    core.pop_back();
  const auto words = Split(core, ' ', false);
  std::vector<Node> written;   // words joined by Gap, a word's letters (Class)+ joined by Between
  for (std::size_t w = 0; w < words.size(); w++)
  {
    if (w)
      written.push_back(RunOf(Set::NotWord, 0, -1));
    for (std::size_t i = 0; i < words[w].size(); i++)
    {
      if (i)
        written.push_back(RunOf(Set::Between, 0, -1));
      written.push_back(RunOf(Set::Chars, 1, -1, false, ClassChars(words[w][i])));
    }
  }
  std::vector<Node> p;
  p.push_back(Node(Node::NoWordBefore));
  if (inside)
    p.push_back(RunOf(Set::Word, 0, -1, true));   // WordStart, lazy
  if (words.size() == 1 && words[0].size() >= 3)
  {
    std::vector<Node> spaced;   // the letters one by one, Spaced between: Between* \s SpacedTail*
    for (std::size_t i = 0; i < words[0].size(); i++)
    {
      if (i)
      {
        spaced.push_back(RunOf(Set::Between, 0, -1));
        spaced.push_back(RunOf(Set::Space, 1, 1));
        spaced.push_back(RunOf(Set::SpacedTail, 0, -1));
      }
      spaced.push_back(RunOf(Set::Chars, 1, 1, false, ClassChars(words[0][i])));
    }
    Node alt(Node::Alt);
    alt.alts.push_back(std::move(written));
    alt.alts.push_back(std::move(spaced));
    p.push_back(std::move(alt));
  }
  else
    p.insert(p.end(), written.begin(), written.end());
  if (insideAfter)
    p.push_back(RunOf(Set::Word, 0, -1));   // WordRest
  else
  {
    p.push_back(RunOf(Set::Chars, 0, -1, false, u"s5$z"));   // Plural
    p.push_back(Node(Node::NoWordAfter));
  }
  return p;
}

// ---- the matcher ----

struct Cont
{
  const std::vector<Node>* seq;
  std::size_t i;
  const Cont* next;
};

struct Matcher
{
  const Units& t;
  long budget;
  bool tooSlow = false;
  int end = 0;

  bool Run(const std::vector<Node>& seq, std::size_t i, int pos, const Cont* k)
  {
    if (--budget < 0)
    {
      tooSlow = true;
      return false;
    }
    if (i == seq.size())
    {
      if (k)
        return Run(*k->seq, k->i, pos, k->next);
      end = pos;
      return true;
    }
    const Node& n = seq[i];
    const int len = static_cast<int>(t.size());
    switch (n.kind)
    {
    case Node::NoWordBefore:
      return !(pos > 0 && Ln(t[pos - 1])) && Run(seq, i + 1, pos, k);
    case Node::NoWordAfter:
      return !(pos < len && Ln(t[pos])) && Run(seq, i + 1, pos, k);
    case Node::Run:
    {
      int m = 0;
      while (pos + m < len && (n.max < 0 || m < n.max) && In(n, t[pos + m]))
        m++;
      if (m < n.min)
        return false;
      if (n.lazy)
      {
        for (int c = n.min; c <= m; c++)
          if (Run(seq, i + 1, pos + c, k))
            return true;
          else if (tooSlow)
            return false;
      }
      else
        for (int c = m; c >= n.min; c--)
          if (Run(seq, i + 1, pos + c, k))
            return true;
          else if (tooSlow)
            return false;
      return false;
    }
    case Node::Alt:
    {
      const Cont after{&seq, i + 1, k};
      for (const auto& a : n.alts)
        if (Run(a, 0, pos, &after))
          return true;
        else if (tooSlow)
          return false;
      return false;
    }
    }
    return false;
  }
};

// WordList.Parse: a term a line, '#' to the end of a line a comment; the lines that are no term left out
struct WordList
{
  std::vector<std::string> terms;
  std::vector<std::vector<Node>> patterns;
};

bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; }

std::string Term(const std::string& written)
{
  std::string lower = written;
  for (char& c : lower)
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c + 32);
  std::string out;
  for (const auto& w : Split(lower, ' ', true))
  {
    std::string x = w;
    while (!x.empty() && IsSpace(x.front()))
      x.erase(0, 1);
    while (!x.empty() && IsSpace(x.back()))
      x.pop_back();
    if (x.empty())
      continue;
    if (!out.empty())
      out += ' ';
    out += x;
  }
  return out;
}

bool IsTerm(const std::string& term)
{
  if (term.size() < 2 || term.size() > 40)
    return false;
  std::string core = term;
  while (!core.empty() && core.front() == '*')
    core.erase(0, 1);
  while (!core.empty() && core.back() == '*')
    core.pop_back();
  int letters = 0;
  for (char c : core)
  {
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' '))
      return false;
    letters += c != ' ';
  }
  return letters >= 2 && !(core.front() == ' ' || core.back() == ' ');
}

WordList Parse(const std::string& text)
{
  WordList l;
  for (auto line : Split(text, '\n', false))
  {
    const auto hash = line.find('#');
    if (hash != std::string::npos)
      line.resize(hash);
    while (!line.empty() && IsSpace(line.front()))
      line.erase(0, 1);
    while (!line.empty() && IsSpace(line.back()))
      line.pop_back();
    if (line.empty())
      continue;
    const std::string term = Term(line);
    if (IsTerm(term) && std::find(l.terms.begin(), l.terms.end(), term) == l.terms.end())
      l.terms.push_back(term);
  }
  for (const auto& t : l.terms)
    l.patterns.push_back(Pattern(t));
  return l;
}

const WordList& MaskedList()
{
  static const WordList l = Parse(std::string(kChatSwears) + "\n" + kChatBlocked);   // (ChatWords.Masked)
  return l;
}

// a .NET match of a list's text gives up after 250 ms (WordList.MostTime) and the whole text counts as found: here a
// count of steps far past any line of 200 characters
constexpr long kMostSteps = 20'000'000;
}   // namespace

std::string Masked(std::string_view text)
{
  const Units original = FromUtf8(text);
  const Folded f = Fold(original);
  const WordList& list = MaskedList();
  Matcher m{f.text, kMostSteps};
  std::vector<std::pair<int, int>> found;   // the original's units: start, length
  const int len = static_cast<int>(f.text.size());
  int from = 0;
  while (from < len && !m.tooSlow)
  {
    bool hit = false;
    for (int at = from; at < len && !hit && !m.tooSlow; at++)
      for (const auto& p : list.patterns)
        if (m.Run(p, 0, at, nullptr))
        {
          if (m.end > at)
            found.emplace_back(f.starts[at], f.ends[m.end - 1] - f.starts[at]);
          from = m.end > at ? m.end : at + 1;
          hit = true;
          break;
        }
        else if (m.tooSlow)
          break;
    if (!hit)
      break;
  }
  if (m.tooSlow)
    found.assign(1, {0, static_cast<int>(original.size())});
  if (found.empty())
    return std::string(text);
  Units shown = original;
  for (const auto& [start, length] : found)
    for (int i = start; i < start + length; i++)
      if (!(ClassOf(shown[i]) & 8))
        shown[i] = u'*';
  return ToUtf8(shown);
}
}   // namespace fzgx::net::chat

extern "C" void app_chat_mask(char* text, int bytes)
{
  if (!text || bytes <= 0)
    return;
  const std::string m = fzgx::net::chat::Masked(text);
  if (static_cast<int>(m.size()) < bytes)   // (longer only where invalid UTF-8 was read as U+FFFD: then kept)
    std::memcpy(text, m.c_str(), m.size() + 1);
}
