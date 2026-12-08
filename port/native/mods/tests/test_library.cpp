// test_library.cpp: what the launcher's App/ModsPageTests.cs held the library to through the Mods page (a card's
// switch and its Down saved at once in Mods/mods.json and changing what a start is given; a mod with a single-player
// part; a card's tree ticking a part, saved, and the start following), without the page; and the folder a test of
// the launcher's would write: mods.json and manifests the launcher reads.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "harness.h"

using namespace mods;
using namespace test;

namespace
{
// a mod of these parts, each file's bytes its part's path and disc path (its SHA-256 the file's name in the store)
void MadeUpMod(const std::string& mods, const std::string& id, const std::string& name, std::vector<ModPart> parts)
{
  const fs::path folder = fs::path(mods) / id;
  fs::create_directories(folder / ModManifest::StoreFolder);
  for (auto& p : parts)
    for (auto& f : p.files)
    {
      const Bytes bytes = B(p.path + ":" + f.disc);
      f.sha256 = Sha(bytes);
      if (f.kind != ModFileClass::Code)
        WriteFile(folder / ModManifest::StoreFolder / f.sha256, bytes);
    }
  ModManifest m;
  m.id = id;
  m.name = name;
  m.source = name + ".zip";
  m.source_sha256 = "00";
  m.imported = "1970-01-01T00:00:00.0000000+00:00";
  m.parts = std::move(parts);
  CHECK(ModLibrary::WriteManifest(folder.string(), m));
}

void MadeUpMod(const std::string& mods, const std::string& id, const std::string& name, std::vector<ModFile> files)
{
  MadeUpMod(mods, id, name, std::vector<ModPart>{ModPart{"", true, std::move(files), {}}});
}

bool Has(const std::vector<OverlayFile>& files, const std::string& disc)
{
  return std::any_of(files.begin(), files.end(), [&](const OverlayFile& f) { return f.disc == disc; });
}

std::string FromOf(const ModOverlay& o, const std::string& disc)
{
  for (const auto& f : o.offline)
    if (f.disc == disc)
      return ReadText(f.from);
  return "";
}
}  // namespace

TEST(TheCardsSwitchAndOrderAreSavedAndReachTheStart)
{
  TempDir dir;
  const std::string mods = dir / "Mods";
  MadeUpMod(mods, "aaaaaaaaaaaa", "Looks", std::vector<ModFile>{{"stage/st05.tpl.lz", ModFileClass::Look, true, std::nullopt, false, 3, ""}});
  MadeUpMod(mods, "bbbbbbbbbbbb", "Ghosts",
            std::vector<ModFile>{{"staff_ghost/ghost1.dat", ModFileClass::Ghost, false, "Ghosts: single player only", false, 3, ""},
                                 {"enemy_line/line__.bin", ModFileClass::Code, false, std::string(ModGuard::CodeWhy), false, 3, ""}});
  const ModLibrary library(mods);
  // Looks on top, said in the list
  auto list = library.Read();
  REQUIRE(list.size() == 2);
  std::stable_sort(list.begin(), list.end(), [](const InstalledMod& a, const InstalledMod& b) {
    return (a.manifest.name == "Looks" ? 0 : 1) < (b.manifest.name == "Looks" ? 0 : 1);
  });
  for (auto& m : list)
    m.on = true;
  CHECK(library.Save(list));
  list = library.Read();
  CHECK_EQ(list.at(0).manifest.name, std::string("Looks"));
  CHECK_EQ(list.at(1).manifest.name, std::string("Ghosts"));
  // the single-player part shows: a file whose word is offline only
  CHECK(std::any_of(list[1].manifest.Files().begin(), list[1].manifest.Files().end(), [](const ModFile& f) { return !f.online; }));

  // the first card's Down: the order is saved (the mod on top's files win)
  std::swap(list[0], list[1]);
  CHECK(library.Save(list));
  const auto read = library.Read();
  CHECK_EQ(read.at(0).manifest.id, std::string("bbbbbbbbbbbb"));
  CHECK_EQ(read.at(1).manifest.id, std::string("aaaaaaaaaaaa"));

  // a switch off: saved, and the start's overlay loses that mod's file
  CHECK(Has(ModOverlay::Of(read).offline, "stage/st05.tpl.lz"));
  auto off = read;
  off[1].on = false;
  CHECK(library.Save(off));
  const auto after = library.Read();
  CHECK(!after.at(1).on);
  const ModOverlay overlay = ModOverlay::Of(after);
  CHECK(!Has(overlay.offline, "stage/st05.tpl.lz"));
  // the ghost goes to offline play only, and the code nowhere
  CHECK(overlay.guarded.empty());
  CHECK(Has(overlay.offline, "staff_ghost/ghost1.dat"));
  CHECK(!Has(overlay.offline, "enemy_line/line__.bin"));
}

TEST(ACardsTreeTicksAPartAndTheStartFollows)
{
  TempDir dir;
  const std::string mods = dir / "Mods";
  const ModFile look{"stage/st05.tpl.lz", ModFileClass::Look, true, std::nullopt, false, 3, ""};
  MadeUpMod(mods, "cccccccccccc", "Two parts",
            std::vector<ModPart>{ModPart{"Pack/_Core/root", true, {look}, {}},
                                 ModPart{"Pack/Extra", true, {look, {"bg/bg_tow.tpl.lz", ModFileClass::Look, true, std::nullopt, false, 3, ""}}, {}}});
  MadeUpMod(mods, "dddddddddddd", "One part", std::vector<ModFile>{{"bg/bg_big.tpl.lz", ModFileClass::Look, true, std::nullopt, false, 3, ""}});
  const ModLibrary library(mods);
  auto list = library.Read();
  for (auto& m : list)
    m.on = true;
  CHECK(library.Save(list));
  list = library.Read();
  CHECK_EQ(FromOf(ModOverlay::Of(list), "stage/st05.tpl.lz"), std::string("Pack/Extra:stage/st05.tpl.lz"));
  const auto two = std::find_if(list.begin(), list.end(), [](const InstalledMod& m) { return m.manifest.id == "cccccccccccc"; });
  REQUIRE(two != list.end());
  // the mod's row, then its two parts
  Strings part_paths;
  for (const auto& p : two->manifest.parts)
    part_paths.push_back(p.path);
  const ModTree tree = ModTree::Of(two->manifest.name, part_paths);
  Strings rows;
  for (const ModTreeNode* r : tree.Rows())
    rows.push_back(r->name);
  CHECK_EQ(rows, (Strings{"Two parts", "_Core", "Extra"}));
  CHECK_EQ(ModTree::TickOf(tree.Top(), two->manifest.PartsOn()), ModTick::On);

  // Extra unticked: the mod's row shows some, the list saves it, and the core's file is the start's
  REQUIRE(tree.Top().children.size() == 2);
  two->manifest = two->manifest.WithOn(ModTree::Press(*tree.Top().children[1], two->manifest.PartsOn()));
  CHECK(library.Save(list));
  CHECK_EQ(ModTree::TickOf(tree.Top(), two->manifest.PartsOn()), ModTick::Some);
  list = library.Read();
  const auto again = std::find_if(list.begin(), list.end(), [](const InstalledMod& m) { return m.manifest.id == "cccccccccccc"; });
  REQUIRE(again != list.end());
  CHECK_EQ(again->manifest.PartsOn(), std::set<std::string>{"Pack/_Core/root"});
  CHECK_EQ(FromOf(ModOverlay::Of(list), "stage/st05.tpl.lz"), std::string("Pack/_Core/root:stage/st05.tpl.lz"));
  CHECK(!Has(ModOverlay::Of(list).offline, "bg/bg_tow.tpl.lz"));
  // the mod's row pressed while some is ticked: all of it
  again->manifest = again->manifest.WithOn(ModTree::Press(tree.Top(), again->manifest.PartsOn()));
  CHECK(library.Save(list));
  list = library.Read();
  CHECK_EQ(FromOf(ModOverlay::Of(list), "stage/st05.tpl.lz"), std::string("Pack/Extra:stage/st05.tpl.lz"));
}

TEST(TheFilesAreTheLaunchersForm)
{
  // what this library writes, as the launcher writes it: mods.json indented, the manifest in one line, the words in
  // the launcher's order and escapes (System.Text.Json's default encoder)
  TempDir dir;
  const std::string mods = dir / "Mods";
  MadeUpMod(mods, "eeeeeeeeeeee", "Tom's <Mod> + more",
            std::vector<ModFile>{{"stage/st05.tpl.lz", ModFileClass::Look, true, std::nullopt, true, 3, ""}});
  const ModLibrary library(mods);
  auto list = library.Read();
  REQUIRE(list.size() == 1);
  list[0].on = true;
  CHECK(library.Save(list));
  CHECK_EQ(ReadText((fs::path(mods) / ModLibrary::ListFile).string()),
           std::string("{\n  \"format\": 1,\n  \"mods\": [\n    {\n      \"id\": \"eeeeeeeeeeee\",\n      \"on\": true,\n      \"parts\": [\n"
                       "        \"\"\n      ]\n    }\n  ]\n}"));
  const std::string manifest = ReadText((fs::path(mods) / "eeeeeeeeeeee" / ModManifest::FileName).string());
  CHECK_EQ(manifest, std::string("{\"format\":2,\"id\":\"eeeeeeeeeeee\",\"name\":\"Tom\\u0027s \\u003CMod\\u003E \\u002B more\","
                                 "\"source\":\"Tom\\u0027s \\u003CMod\\u003E \\u002B more.zip\",\"sourceSha256\":\"00\","
                                 "\"imported\":\"1970-01-01T00:00:00.0000000\\u002B00:00\",\"dropped\":{},\"parts\":[{\"path\":\"\","
                                 "\"on\":true,\"files\":[{\"disc\":\"stage/st05.tpl.lz\",\"class\":\"look\",\"online\":true,\"size\":3,"
                                 "\"sha256\":\"" +
                                 list[0].manifest.parts[0].files[0].sha256 + "\",\"new\":true}],\"same\":[]}],\"texts\":[]}"));
  CHECK_EQ(list[0].manifest.name, std::string("Tom's <Mod> + more"));
  // a list that cannot be read: every mod off, in the order of import
  WriteText(fs::path(mods) / ModLibrary::ListFile, "{not json");
  list = library.Read();
  REQUIRE(list.size() == 1);
  CHECK(!list[0].on);
  // a folder of a mod whose manifest is not one, or under another id, or a .part: no mod
  fs::create_directories(fs::path(mods) / "ffffffffffff");
  WriteText(fs::path(mods) / "ffffffffffff" / ModManifest::FileName, "{\"format\": 3}");
  fs::copy(fs::path(mods) / "eeeeeeeeeeee", fs::path(mods) / "eeeeeeeeeeee.part");
  fs::copy(fs::path(mods) / "eeeeeeeeeeee", fs::path(mods) / "111111111111");
  CHECK_EQ(library.Read().size(), static_cast<std::size_t>(1));
  // removed: its folder goes; one outside the library's folder is left
  CHECK(library.Remove(list[0]));
  CHECK(!fs::exists(fs::path(mods) / "eeeeeeeeeeee"));
  InstalledMod outside = list[0];
  outside.folder = dir / "elsewhere";
  fs::create_directories(outside.folder);
  CHECK(library.Remove(outside));
  CHECK(fs::exists(outside.folder));
}
