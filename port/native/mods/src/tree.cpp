// tree.cpp: mods/tree.h (ModTree.cs: ExplorerOrder, ModTreeNode, ModTree), on the strings' UTF-16 units as the C#.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "mods/tree.h"

#include <algorithm>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "text.h"

namespace mods
{
namespace
{
using U16 = std::u16string;

int Sign(long long v)
{
  return v < 0 ? -1 : v > 0 ? 1 : 0;
}

// A run of digits from `at`, its leading zeros left out; `at` moved past it.
U16 Run(const U16& s, std::size_t& at)
{
  const std::size_t start = at;
  while (at < s.size() && text::IsAsciiDigit(s[at]))
    ++at;
  U16 run = s.substr(start, at - start);
  const std::size_t nz = run.find_first_not_of(u'0');
  run = nz == U16::npos ? U16() : run.substr(nz);
  return run.empty() ? U16(u"0") : run;
}

int Rank(char16_t c)
{
  return text::IsAsciiDigit(c) ? 1 : text::IsLetter(c) ? 2 : 0;
}

int CompareNames(const U16& x, const U16& y)
{
  std::size_t i = 0, j = 0;
  while (i < x.size() && j < y.size())
  {
    if (text::IsAsciiDigit(x[i]) && text::IsAsciiDigit(y[j]))
    {
      const U16 a = Run(x, i), b = Run(y, j);
      const int by = a.size() != b.size() ? Sign(static_cast<long long>(a.size()) - static_cast<long long>(b.size()))
                                          : text::CompareOrdinal(a, b);
      if (by != 0)
        return by;
      continue;
    }
    const int ra = Rank(x[i]), rb = Rank(y[j]);
    if (ra != rb)
      return Sign(ra - rb);
    const int c = static_cast<int>(text::Lower(x[i])) - static_cast<int>(text::Lower(y[j]));
    if (c != 0)
      return Sign(c);
    ++i, ++j;
  }
  const int left = Sign(static_cast<long long>(x.size() - i) - static_cast<long long>(y.size() - j));
  return left != 0 ? left : text::CompareOrdinal(x, y);
}

// string.Split(c): every piece, the empty ones too
std::vector<U16> Split(const U16& s, char16_t c)
{
  std::vector<U16> parts;
  std::size_t at = 0;
  while (true)
  {
    const std::size_t end = s.find(c, at);
    if (end == U16::npos)
    {
      parts.push_back(s.substr(at));
      return parts;
    }
    parts.push_back(s.substr(at, end - at));
    at = end + 1;
  }
}

std::vector<std::string> SplitUtf8(const std::string& s, bool remove_empty)
{
  std::vector<std::string> parts;
  std::size_t at = 0;
  while (true)
  {
    const std::size_t end = s.find('/', at);
    const std::string piece = s.substr(at, end == std::string::npos ? std::string::npos : end - at);
    if (!remove_empty || !piece.empty())
      parts.push_back(piece);
    if (end == std::string::npos)
      return parts;
    at = end + 1;
  }
}

std::string Join(const std::vector<std::string>& parts, std::size_t count)
{
  std::string out;
  for (std::size_t i = 0; i < count && i < parts.size(); ++i)
    out += (i ? "/" : "") + parts[i];
  return out;
}

// A part's folders as rows: its last folder left out when it is named "root".
std::vector<std::string> Shown(const std::string& part)
{
  auto folders = SplitUtf8(part, true);
  if (!folders.empty() && text::EqualsIgnoreCase(folders.back(), "root"))
    folders.pop_back();
  return folders;
}

void Walk(const ModTreeNode* node, std::vector<const ModTreeNode*>* out)
{
  out->push_back(node);
  for (const ModTreeNode* c : node->children)
    Walk(c, out);
}

void CollectParts(const ModTreeNode* node, std::vector<std::string>* out)
{
  out->insert(out->end(), node->own.begin(), node->own.end());
  for (const ModTreeNode* c : node->children)
    CollectParts(c, out);
}
}  // namespace

int ExplorerOrder::Names(std::string_view x, std::string_view y)
{
  return CompareNames(text::Utf16(x), text::Utf16(y));
}

int ExplorerOrder::Paths(std::string_view x, std::string_view y)
{
  const U16 ux = text::Utf16(x), uy = text::Utf16(y);
  const auto a = Split(ux, u'/'), b = Split(uy, u'/');
  for (std::size_t k = 0; k < std::min(a.size(), b.size()); ++k)
    // folders of one name in another case are one folder (as on Windows)
    if (text::CompareIgnoreCase(a[k], b[k]) != 0)
      return CompareNames(a[k], b[k]);
  const int by = Sign(static_cast<long long>(a.size()) - static_cast<long long>(b.size()));
  return by != 0 ? by : text::CompareOrdinal(ux, uy);
}

std::vector<std::string> ModTreeNode::Parts() const
{
  std::vector<std::string> parts;
  CollectParts(this, &parts);
  return parts;
}

bool ModTreeNode::HasParts() const
{
  if (!own.empty())
    return true;
  return std::any_of(children.begin(), children.end(), [](const ModTreeNode* c) { return c->HasParts(); });
}

ModTreeNode* ModTree::Add(std::string name, std::string key, ModTreeNode* parent, std::optional<std::string> text)
{
  auto node = std::make_unique<ModTreeNode>();
  node->name = std::move(name);
  node->key = std::move(key);
  node->parent = parent;
  node->depth = parent ? parent->depth + 1 : 0;
  node->text = std::move(text);
  nodes_.push_back(std::move(node));
  return nodes_.back().get();
}

ModTreeNode* ModTree::Child(ModTreeNode* node, const std::string& folder)
{
  for (ModTreeNode* c : node->children)
    if (!c->text && text::EqualsIgnoreCase(c->name, folder))
      return c;
  ModTreeNode* next = Add(folder, node->key.empty() ? folder : node->key + "/" + folder, node);
  node->children.push_back(next);
  return next;
}

ModTree ModTree::Of(const std::string& name, const std::vector<std::string>& parts, const std::vector<std::string>& texts)
{
  ModTree tree;
  std::vector<std::string> list;
  {
    std::set<std::string> seen;
    for (const auto& p : parts)
      if (seen.insert(p).second)
        list.push_back(p);
  }
  std::stable_sort(list.begin(), list.end(), [](const std::string& a, const std::string& b) { return ExplorerOrder::PathsLess(a, b); });
  std::vector<std::vector<std::string>> shown;
  for (const auto& p : list)
    shown.push_back(Shown(p));
  // the folders every part sits in: the top row
  std::size_t common = 0;
  while (!shown.empty() &&
         std::all_of(shown.begin(), shown.end(), [&](const auto& s) { return s.size() > common; }) &&
         std::all_of(shown.begin(), shown.end(), [&](const auto& s) { return text::EqualsIgnoreCase(s[common], shown[0][common]); }))
    ++common;
  ModTreeNode* top = tree.Add(name, "", nullptr);
  // each folder of the mod that is a row, by its path in the mod (any case); and the parts' own folders
  std::unordered_map<std::string, ModTreeNode*> rows;
  auto row = [&](const std::string& path) -> ModTreeNode*& { return rows[text::Folded(path)]; };
  std::unordered_set<const ModTreeNode*> in_part;
  if (!shown.empty())
    for (std::size_t d = 0; d <= common; ++d)
      row(Join(shown[0], d)) = top;
  for (std::size_t p = 0; p < list.size(); ++p)
  {
    ModTreeNode* node = top;
    const auto& folders = shown[p];
    for (std::size_t d = common; d < folders.size(); ++d)
    {
      node = tree.Child(node, folders[d]);
      row(Join(folders, d + 1)) = node;
    }
    node->own.push_back(list[p]);
    row(list[p]) = node;
    in_part.insert(node);
  }
  std::set<std::string> seen_texts;
  for (const auto& t : texts)
  {
    if (!seen_texts.insert(text::Folded(t)).second)
      continue;
    const auto folders = SplitUtf8(t, false);
    // the deepest folder of the text that is a row, then its folders below that one (none inside a part)
    std::size_t at = folders.size() - 1;
    while (at > 0 && rows.find(text::Folded(Join(folders, at))) == rows.end())
      --at;
    const auto known = rows.find(text::Folded(Join(folders, at)));
    ModTreeNode* node = known != rows.end() ? known->second : top;
    for (std::size_t d = at; d + 1 < folders.size() && !in_part.count(node); ++d)
    {
      node = tree.Child(node, folders[d]);
      row(Join(folders, d + 1)) = node;
    }
    const std::string& leaf = folders.back();
    node->children.push_back(tree.Add(leaf, node->key.empty() ? leaf : node->key + "/" + leaf, node, t));
  }
  for (const auto& n : tree.nodes_)
    std::stable_sort(n->children.begin(), n->children.end(), [](const ModTreeNode* a, const ModTreeNode* b) {
      if (!a->text != !b->text)
        return !a->text;  // folders first
      return ExplorerOrder::NamesLess(a->name, b->name);
    });
  tree.parts_ = std::move(list);
  return tree;
}

std::vector<const ModTreeNode*> ModTree::Rows() const
{
  std::vector<const ModTreeNode*> rows;
  Walk(&Top(), &rows);
  return rows;
}

ModTick ModTree::TickOf(const ModTreeNode& node, const std::set<std::string>& on)
{
  const auto parts = node.Parts();
  const auto ticked = std::count_if(parts.begin(), parts.end(), [&](const std::string& p) { return on.count(p) != 0; });
  return ticked == 0 ? ModTick::Off : ticked == static_cast<std::ptrdiff_t>(parts.size()) ? ModTick::On : ModTick::Some;
}

std::set<std::string> ModTree::Press(const ModTreeNode& node, const std::set<std::string>& on)
{
  std::set<std::string> now = on;
  const auto parts = node.Parts();
  if (TickOf(node, on) == ModTick::On)
    for (const auto& p : parts)
      now.erase(p);
  else
    now.insert(parts.begin(), parts.end());
  return now;
}
}  // namespace mods
