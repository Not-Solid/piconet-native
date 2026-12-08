// mods/tree.h: a mod's parts as a tree to tick (Launcher.Core Files/ModTree.cs), and Explorer's order of names
// (ExplorerOrder: StrCmpLogicalW's), the order a later part's files win in. Text is UTF-8; the comparisons run on its
// UTF-16 units, as the launcher's do.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace mods
{
// Names in the order Windows Explorer lists them: letters without regard to case, a run of digits by its number
// ("Step 2" before "Step 10"), a sign or a space before a digit, a digit before a letter. <0, 0, >0.
struct ExplorerOrder
{
  // One folder's or file's name.
  static int Names(std::string_view x, std::string_view y);
  // A path ('/') folder by folder, a folder before what is in it.
  static int Paths(std::string_view x, std::string_view y);
  // As a less-than for std::stable_sort (the launcher's OrderBy is stable).
  static bool NamesLess(std::string_view x, std::string_view y) { return Names(x, y) < 0; }
  static bool PathsLess(std::string_view x, std::string_view y) { return Paths(x, y) < 0; }
};

// How much of a folder of the tree is ticked.
enum class ModTick
{
  Off,
  Some,
  On,
};

// One row of a mod's tree: a folder as the mod ships it (the top row: the mod), the parts that are this folder itself
// (own), and what is in it in Explorer's order, folders first, then the mod's own text files (a row with `text`).
struct ModTreeNode
{
  std::string name;
  std::string key;  // the row's place, its folders' names joined by '/' ("" the top row)
  ModTreeNode* parent = nullptr;
  int depth = 0;
  std::optional<std::string> text;  // a text file's row: its path in the mod
  std::vector<std::string> own;
  std::vector<ModTreeNode*> children;  // owned by the ModTree

  // Every part in this row and below it.
  std::vector<std::string> Parts() const;
  // Something in this row or below it can be ticked.
  bool HasParts() const;
};

class ModTree
{
public:
  ModTree(ModTree&&) = default;
  ModTree& operator=(ModTree&&) = default;
  ModTree(const ModTree&) = delete;
  ModTree& operator=(const ModTree&) = delete;

  // The tree of a mod named `name` with these parts (paths in the mod, "" its top) and text files (paths in the mod).
  static ModTree Of(const std::string& name, const std::vector<std::string>& parts,
                    const std::vector<std::string>& texts = {});

  const ModTreeNode& Top() const { return *nodes_.front(); }
  // The parts in Explorer's order: the order a later one's files win in.
  const std::vector<std::string>& Parts() const { return parts_; }
  // The rows, top first, each before the rows in it.
  std::vector<const ModTreeNode*> Rows() const;

  // How much of a row is ticked (of its parts and the rows in it that have some).
  static ModTick TickOf(const ModTreeNode& node, const std::set<std::string>& on);
  // A row pressed: all of it ticked, or, when it is all ticked already, none of it.
  static std::set<std::string> Press(const ModTreeNode& node, const std::set<std::string>& on);

private:
  ModTree() = default;
  std::vector<std::unique_ptr<ModTreeNode>> nodes_;  // [0] the top
  std::vector<std::string> parts_;
  ModTreeNode* Add(std::string name, std::string key, ModTreeNode* parent, std::optional<std::string> text = {});
  ModTreeNode* Child(ModTreeNode* node, const std::string& folder);
};
}  // namespace mods
