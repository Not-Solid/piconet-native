// test_tree.cpp: the launcher's ModTreeTests.cs: a mod's parts as a tree, on the listings of two real mods as they
// ship (ModListings: each file's size and path in GXtreme V5's and GX Unleashed 5.0.4's archives, nothing of their
// contents): the rows are the mod's own folders down to the parts, a part's "root" folder no row, and the mod's own
// text files where they sit; the ticks a first look gives (Defaults); any mix ticked; Explorer's order.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <cstdlib>

#include "harness.h"

using namespace mods;
using namespace test;

namespace
{
std::optional<ModSurvey> SurveyOf(const std::string& source, const std::string& listing)
{
  const auto entries = Listing(listing);
  if (entries.empty())
  {
    std::printf("  no listing %s in %s\n", listing.c_str(), Listings().c_str());
    return std::nullopt;
  }
  auto s = ModImport::Survey(source, entries, TreeDisc());
  if (!s.survey)
    std::printf("  survey refused: %s\n", s.refusal.c_str());
  return s.survey;
}

// the rows shown fully open, each as its depth in dots and its name, and its tick ("-": nothing to tick)
Strings Rows(const ModTree& tree, const std::set<std::string>& on)
{
  Strings rows;
  for (const ModTreeNode* n : tree.Rows())
    rows.push_back(std::string(static_cast<std::size_t>(n->depth), '.') + n->name + " " +
                   (n->HasParts() ? Show(ModTree::TickOf(*n, on)) : std::string("-")));
  return rows;
}

Strings Names(const std::vector<ModTreeNode*>& nodes)
{
  Strings n;
  for (const ModTreeNode* c : nodes)
    n.push_back(c->name);
  return n;
}

const ModTreeNode* Find(const ModTree& tree, const std::string& name)
{
  for (const ModTreeNode* r : tree.Rows())
    if (r->name == name)
      return r;
  return nullptr;
}
}  // namespace

TEST(GXtremesTreeIsItsThreeFoldersInExplorersOrderAndItsTexts)
{
  const auto survey = SurveyOf("gxtreme_v5.zip", "gxtreme_v5.tsv");
  REQUIRE(survey);
  const ModTree tree = survey->Tree();
  CHECK_EQ(tree.Parts(), (Strings{"_XTREMEv5/root", "Japanese fixes", "Story Course Replacements/root"}));
  // the first look's ticks, as before the tree: only the Japanese fixes are off; folders first, then the texts
  CHECK_EQ(Rows(tree, survey->OnByDefault()),
           (Strings{"Gxtreme V5 Some", "._XTREMEv5 On", ".Changed Game ID -", "..savefiles -", "...saves_install.txt -",
                    "..boxart_readme.txt -", "..GameID_readme_warning.txt -", ".Japanese fixes Off", ".Story Course Replacements On",
                    "..story_install.txt -", ".contents.txt -", ".credits.txt -", ".installation.txt -", ".introduction.txt -"}));
  const ModTreeNode* contents = Find(tree, "contents.txt");
  REQUIRE(contents);
  CHECK_EQ(contents->text, std::optional<std::string>("contents.txt"));
  const ModTreeNode* story = Find(tree, "story_install.txt");
  REQUIRE(story);
  CHECK_EQ(story->text, std::optional<std::string>("Story Course Replacements/story_install.txt"));
  // (beyond the C#'s case) its name, picture and texts as the first look gives them
  CHECK_EQ(survey->name, std::string("Gxtreme V5"));
  CHECK_EQ(survey->texts.size(), static_cast<std::size_t>(8));
}

TEST(UnleashedsTreeIsItsVersionsAndStepsDownToTheParts)
{
  const auto survey = SurveyOf("f-zero_gx_unleashed_504_all_versions_.zip", "unleashed_504.tsv");
  REQUIRE(survey);
  const ModTree tree = survey->Tree();
  const auto on = survey->OnByDefault();
  if (const char* dump = std::getenv("MOD_TREE_DUMP"); dump && *dump)
  {
    std::ofstream out(dump);
    for (const auto& r : Rows(tree, on))
      out << r << "\n";
    for (const auto& p : tree.Parts())
      out << p << "\n";
  }
  CHECK_EQ(tree.Parts().size(), static_cast<std::size_t>(49));
  CHECK_EQ(Names(tree.Top().children),
           (Strings{"1 - Required files (applicable for all versions of mod)", "2A - Standard Unleashed", "2B - Legends Unleashed",
                    "3 (Optional) - Save file or Memory Card", "4 (Optional) - Cheat files", "7 -(Optional)  Proper Dolphin settings", "Tools",
                    "Please read me - Disclaimers and Warnings.txt", "Please read me - Info, links and more.txt"}));
  REQUIRE(tree.Top().children.size() >= 3);
  const ModTreeNode& standard = *tree.Top().children[1];
  CHECK_EQ(Names(standard.children), (Strings{"1 (Optional) - Boost Fire Recolor and Machine Textures", "2A - Standard Unleashed",
                                              "2B - Standard Unleashed and Story Courses"}));
  REQUIRE(standard.children.size() == 3);
  CHECK_EQ(Names(standard.children[1]->children),
           (Strings{"Step 1A - Machine camera unchanged", "Step 1B - Jank machine camera removed", "Step 2A - Normal lvl Staff Ghosts",
                    "Step 2B - Expert lvl Ghosts, with Side Attacks", "Step 2C - Expert lvl Ghosts, NO Side Attacks",
                    "Step 2D - Master lvl Ghosts, with Side Attacks", "Step 2E - Master lvl Ghosts, NO Side Attacks",
                    "Step 3 - Rename game and choose Game ID", "Step Final - Required files"}));
  REQUIRE(standard.children[1]->children.size() == 9);
  // a folder of only a text: no part in it; the readme beside the texture choices
  const ModTreeNode& rename = *standard.children[1]->children[7];
  CHECK(!rename.HasParts());
  CHECK_EQ(Names(rename.children), Strings{"ISO file Insructions README.txt"});
  CHECK_EQ(standard.children[0]->children.back()->name, std::string("ReadMe.txt"));
  // the movies' subtitles in the required files are game files, not texts to read
  for (const ModTreeNode* r : tree.Rows())
    CHECK(r->name.rfind("story00", 0) != 0);

  // the first look's ticks: the required files, Standard's first way with its first steps; no option, no Legends
  CHECK_EQ(ModTree::TickOf(*tree.Top().children[0], on), ModTick::On);
  CHECK_EQ(ModTree::TickOf(standard, on), ModTick::Some);
  CHECK_EQ(ModTree::TickOf(*standard.children[0], on), ModTick::Off);
  CHECK_EQ(ModTree::TickOf(*standard.children[1], on), ModTick::Some);
  CHECK_EQ(ModTree::TickOf(*standard.children[2], on), ModTick::Off);
  CHECK_EQ(ModTree::TickOf(*tree.Top().children[2], on), ModTick::Off);
  Strings ticked;
  for (const ModTreeNode* c : standard.children[1]->children)
    if (ModTree::TickOf(*c, on) == ModTick::On)
      ticked.push_back(c->name);
  CHECK_EQ(ticked, (Strings{"Step 1A - Machine camera unchanged", "Step 2A - Normal lvl Staff Ghosts", "Step Final - Required files"}));
  // (beyond the C#'s case) its name, its texts
  CHECK_EQ(survey->name, std::string("F-zero Gx Unleashed 504"));
  CHECK_EQ(survey->texts.size(), static_cast<std::size_t>(20));
}

TEST(AnyMixCanBeTickedAndAFolderTicksAllOfItOrNone)
{
  const auto survey = SurveyOf("f-zero_gx_unleashed_504_all_versions_.zip", "unleashed_504.tsv");
  REQUIRE(survey);
  const ModTree tree = survey->Tree();
  REQUIRE(tree.Top().children.size() > 4);
  const ModTreeNode& standard = *tree.Top().children[1];
  const ModTreeNode& legends = *tree.Top().children[2];
  REQUIRE(standard.children.size() == 3);
  const auto& steps = standard.children[1]->children;
  REQUIRE(steps.size() > 2);
  // a second letter beside the first: both ticked, nothing else moves
  auto on = ModTree::Press(*steps[1], survey->OnByDefault());
  CHECK_EQ(ModTree::TickOf(*steps[0], on), ModTick::On);
  CHECK_EQ(ModTree::TickOf(*steps[1], on), ModTick::On);
  CHECK_EQ(on.size(), survey->OnByDefault().size() + 1);
  // Legends beside Standard: all of Legends, Standard as it was
  on = ModTree::Press(legends, on);
  CHECK_EQ(ModTree::TickOf(legends, on), ModTick::On);
  CHECK_EQ(ModTree::TickOf(standard, on), ModTick::Some);
  // the top row while some is ticked: all of it; again: none
  const auto all = ModTree::Press(tree.Top(), on);
  CHECK_EQ(all.size(), tree.Parts().size());
  CHECK_EQ(ModTree::TickOf(tree.Top(), all), ModTick::On);
  CHECK(ModTree::Press(tree.Top(), all).empty());
  // a folder of plain parts ticked and unticked: its parts only
  const ModTreeNode& options = *standard.children[0];
  const auto some = ModTree::Press(options, survey->OnByDefault());
  CHECK_EQ(some.size(), survey->OnByDefault().size() + options.Parts().size());
  CHECK_EQ(ModTree::Press(options, some), survey->OnByDefault());
  // a folder of only texts has nothing to press
  const ModTreeNode* cheats = nullptr;
  for (const ModTreeNode* c : tree.Top().children)
    if (c->name.rfind("4 (Optional)", 0) == 0)
      cheats = c;
  REQUIRE(cheats);
  CHECK(!cheats->HasParts());
  CHECK_EQ(ModTree::Press(*cheats, survey->OnByDefault()), survey->OnByDefault());
}

TEST(ExplorersOrderPutsSignsFirstThenNumbersByValueThenLetters)
{
  Strings names = {"Story Course Replacements", "Japanese fixes", "_XTREMEv5", "Step 10", "Step 2B", "Step 2", "step 2a", "Step Final", "1 - Required", "2A - Standard"};
  std::stable_sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return ExplorerOrder::NamesLess(a, b); });
  CHECK_EQ(names, (Strings{"_XTREMEv5", "1 - Required", "2A - Standard", "Japanese fixes", "Step 2", "step 2a", "Step 2B", "Step 10",
                           "Step Final", "Story Course Replacements"}));
  // a path folder by folder: a folder before what is in it, and before a sibling that sorts later
  Strings paths = {"b/a", "a/z", "a", "a/b/c", "A/b"};
  std::stable_sort(paths.begin(), paths.end(), [](const std::string& a, const std::string& b) { return ExplorerOrder::PathsLess(a, b); });
  CHECK_EQ(paths, (Strings{"a", "A/b", "a/b/c", "a/z", "b/a"}));
}

TEST(APartsOwnRootFolderAndTheFoldersEveryPartSitsInAreNoRows)
{
  auto names = [](const ModTree& t) {
    Strings n;
    for (const ModTreeNode* r : t.Rows())
      n.push_back(r->name);
    return n;
  };
  const ModTree tree = ModTree::Of("Mod", {"Mod v1/A/root", "Mod v1/B", "Mod v1/B/extra"});
  CHECK_EQ(names(tree), (Strings{"Mod", "A", "B", "extra"}));
  REQUIRE(!tree.Top().children.empty());
  CHECK_EQ(tree.Top().children[0]->own, Strings{"Mod v1/A/root"});
  // texts where they sit: in a part's folder (none of the game's folders inside a part), beside the parts, in a folder
  // of their own; a folder every part sits in is the top row for them too
  const ModTree texts = ModTree::Of("Mod", {"Mod v1/A/root", "Mod v1/B"},
                                    {"Mod v1/A/readme.txt", "Mod v1/A/root/stage/notes.txt", "Mod v1/read me.md", "Mod v1/Docs/install.txt", "elsewhere.txt"});
  CHECK_EQ(names(texts), (Strings{"Mod", "A", "notes.txt", "readme.txt", "B", "Docs", "install.txt", "elsewhere.txt", "read me.md"}));
  const ModTreeNode* notes = Find(texts, "notes.txt");
  REQUIRE(notes);
  CHECK_EQ(notes->text, std::optional<std::string>("Mod v1/A/root/stage/notes.txt"));
  CHECK_EQ(texts.Parts(), (Strings{"Mod v1/A/root", "Mod v1/B"}));
  // a mod of one folder: the top row is its part
  const ModTree one = ModTree::Of("One", {"One/root"});
  CHECK_EQ(one.Top().own, Strings{"One/root"});
  CHECK(one.Top().children.empty());
}

TEST(NamesAreShownAsTheLauncherShowsThem)
{
  // (ModImport.NameOf, private in the C#, through the cases its callers give it)
  CHECK_EQ(ModImport::NameOf("gxtreme_v5"), std::string("Gxtreme V5"));
  CHECK_EQ(ModImport::NameOf("f-zero_gx_unleashed_504_all_versions_"), std::string("F-zero Gx Unleashed 504"));
  CHECK_EQ(ModImport::NameOf("luminouscity_complete"), std::string("Luminouscity"));
  CHECK_EQ(ModImport::NameOf("My  Mod COMPLETE"), std::string("My  Mod"));
  CHECK_EQ(ModImport::NameOf("Tron_Aeropolis"), std::string("Tron Aeropolis"));
  CHECK_EQ(ModImport::NameOf("incomplete"), std::string("Incomplete"));
  CHECK_EQ(ModImport::NameOf("___"), std::string("Mod"));
  CHECK_EQ(ModImport::NameOf(std::string(70, 'A')), std::string(60, 'A'));
  // the id: the source's name in small letters, whatever its folder
  CHECK_EQ(ModImport::Id("/x/y/GXtreme_V5.zip"), ModImport::Id("gxtreme_v5.zip"));
  CHECK_EQ(ModImport::Id("gxtreme_v5.zip").size(), static_cast<std::size_t>(12));
  CHECK(ModImport::Id("a.zip") != ModImport::Id("b.zip"));
  CHECK_EQ(ModImport::LeftOut("bmp/x.bmp"), std::optional<std::string>("region"));
  CHECK_EQ(ModImport::LeftOut("&&systemdata/Start.dol"), std::optional<std::string>("extra"));
  CHECK_EQ(ModImport::LeftOut("stage/preview.PNG"), std::optional<std::string>("extra"));
  CHECK(!ModImport::LeftOut("stage/st05.tpl.lz"));
  CHECK(ModArchive::IsArchive("A.ZIP") && ModArchive::IsArchive("b.7z") && !ModArchive::IsArchive("c.rar"));
  CHECK_EQ(ModArchive::Safe("a\\b//c/"), std::optional<std::string>("a/b/c"));
  CHECK(!ModArchive::Safe("../x") && !ModArchive::Safe("/x") && !ModArchive::Safe("\\x") && !ModArchive::Safe("C:/x") &&
        !ModArchive::Safe("a/./b") && !ModArchive::Safe(" ") && !ModArchive::Safe("a\tb"));
}
