// test_parts.cpp: the launcher's ModPartsTests.cs: a mod's parts on a made-up mod (a folder) over a made-up disc: the
// import keeps every part, each file once in store/ by its SHA-256; the files laid over the disc are the ticked
// parts', a later part's (Explorer's order) over an earlier one's, and a later part's file that is the disc's own puts
// the disc's back; ticks changed after the import change what a start is given and are saved; the mod's own texts are
// kept to read; a mod of the first form loads and plays as it was.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "harness.h"

using namespace mods;
using namespace test;

namespace
{
const Bytes A0{0xA0, 0}, A1{0xA1, 1}, A2{0xA2, 2}, I0{0x10, 0}, I1{0x11, 1}, I2{0x12, 2}, B1{0xB1}, B2{0xB2}, T0 = B("0 1 one"),
    T1 = B("0 1 uno");

struct Fixture
{
  TempDir dir;
  MemoryDisc disc;
  std::string Mods() const { return dir / "data/Mods"; }

  void Write(const std::string& folder, const std::string& path, const Bytes& bytes) { WriteFile(dir.path / folder / path, bytes); }

  // the disc (a course's look and a menu file) and a mod laid out as authors do: the core in "_Core/root", the
  // Japanese fixes, two lettered steps, an extra copied over the core, the movies' subtitles (a game file that is
  // text), and the author's readme and notes
  std::string MadeUp()
  {
    disc.files["stage/st05.tpl.lz"] = A0;
    disc.files["init/race.tpl"] = I0;
    disc.files["fze.str"] = {1};
    disc.files["movie/story00.txt"] = T0;
    Write("My Mod", "readme.txt", B("Read me\r\nfirst"));
    Write("My Mod", "Story/notes.md", {0x4E, 0xE9});  // "Né" in Latin-1
    Write("My Mod", "_Core/root/movie/story00.txt", T1);
    Write("My Mod", "_Core/root/stage/st05.tpl.lz", A1);
    Write("My Mod", "_Core/root/init/race.tpl", I1);
    Write("My Mod", "Japanese fixes/init/race.tpl", I2);
    Write("My Mod", "Step 1A/stage/st07.tpl.lz", B1);
    Write("My Mod", "Step 1B/stage/st07.tpl.lz", B2);
    Write("My Mod", "Step 1B/stage/st05.tpl.lz", A1);
    Write("My Mod", "Story/stage/st05.tpl.lz", A2);
    Write("My Mod", "Story/init/race.tpl", I0);
    return dir / "My Mod";
  }

  std::optional<ModSurvey> survey;
  std::optional<ModManifest> mod;

  bool Imported(const std::optional<std::set<std::string>>& on = std::nullopt)
  {
    const std::string source = MadeUp();
    auto s = ModImport::Survey(source, DiscFiles(disc));
    if (!s.survey)
    {
      std::printf("  survey refused: %s\n", s.refusal.c_str());
      return false;
    }
    survey = *s.survey;
    fs::create_directories(Mods());
    auto r = ModImport::Import(*survey, on ? *on : survey->OnByDefault(), disc, Mods());
    if (!r.mod)
    {
      std::printf("  import refused: %s\n", r.refusal.c_str());
      return false;
    }
    mod = *r.mod;
    return true;
  }

  InstalledMod Installed(const ModManifest& m, bool on = true) const { return {m, (fs::path(Mods()) / m.id).string(), on}; }
};

// what a start lays over the disc: each disc path and the bytes it is given
std::map<std::string, Bytes> Laid(const InstalledMod& mod)
{
  std::map<std::string, Bytes> laid;
  for (const auto& f : ModOverlay::Of({mod}).offline)
    laid[f.disc] = ReadFile(f.from);
  return laid;
}

Strings Keys(const std::map<std::string, Bytes>& m)
{
  Strings k;
  for (const auto& [key, v] : m)
    k.push_back(key);
  return k;
}

Strings Paths(const std::vector<ModPart>& parts, bool only_on = false)
{
  Strings p;
  for (const auto& part : parts)
    if (!only_on || part.on)
      p.push_back(part.path);
  return p;
}

const ModTreeNode& ChildNamed(const ModTreeNode& node, const std::string& name)
{
  for (const ModTreeNode* c : node.children)
    if (c->name == name)
      return *c;
  static ModTreeNode none;
  std::printf("  no row %s\n", name.c_str());
  ++Failures();
  return none;
}
}  // namespace

TEST(EveryPartIsKeptEachFileOnceAndTheTickedPartsLaterOneWins)
{
  Fixture f;
  REQUIRE(f.Imported());
  CHECK_EQ(Paths(f.mod->parts), (Strings{"_Core/root", "Japanese fixes", "Step 1A", "Step 1B", "Story"}));
  CHECK_EQ(Paths(f.mod->parts, true), (Strings{"_Core/root", "Step 1A", "Story"}));
  CHECK_EQ(f.survey->OnByDefault(), f.mod->PartsOn());
  // A1 is in two parts and kept once; the disc's own I0 not at all; the two texts and the subtitles (a game file)
  const fs::path store = fs::path(f.Mods()) / f.mod->id / ModManifest::StoreFolder;
  CHECK_EQ(static_cast<int>(std::distance(fs::directory_iterator(store), fs::directory_iterator())), 9);
  CHECK(!fs::exists(fs::path(f.Mods()) / f.mod->id / "files"));
  for (const auto& p : f.mod->parts)
    if (p.path == "Story")
      CHECK_EQ(p.same, Strings{"init/race.tpl"});
  // no .part folder is left
  CHECK(!fs::exists(fs::path(f.Mods()) / (f.mod->id + ".part")));

  // Story comes after the core: its course look wins, and its menu file, the disc's own, takes the core's away
  const InstalledMod installed = f.Installed(*f.mod);
  const auto laid = Laid(installed);
  CHECK_EQ(Keys(laid), (Strings{"movie/story00.txt", "stage/st05.tpl.lz", "stage/st07.tpl.lz"}));
  CHECK_EQ(laid.at("movie/story00.txt"), T1);
  CHECK_EQ(laid.at("stage/st05.tpl.lz"), A2);
  CHECK_EQ(laid.at("stage/st07.tpl.lz"), B1);
  Strings guarded;
  for (const auto& g : ModOverlay::Of({installed}).guarded)
    guarded.push_back(g.disc);
  std::sort(guarded.begin(), guarded.end());
  CHECK_EQ(guarded, Keys(laid));
}

TEST(TicksChangedAfterTheImportChangeTheOverlayAndAreSaved)
{
  Fixture f;
  REQUIRE(f.Imported());
  const ModLibrary library(f.Mods());
  CHECK(library.Save({f.Installed(*f.mod)}));
  const ModTree tree = f.survey->Tree();

  // the other letter beside the first: both, the later one's file over the earlier one's; Story still wins the look
  auto on = ModTree::Press(ChildNamed(tree.Top(), "Step 1B"), f.mod->PartsOn());
  CHECK(on.count("Step 1A"));
  auto read = library.Read();
  REQUIRE(read.size() == 1);
  InstalledMod picked = read[0];
  picked.manifest = picked.manifest.WithOn(on);
  CHECK_EQ(Laid(picked).at("stage/st07.tpl.lz"), B2);
  CHECK_EQ(Laid(picked).at("stage/st05.tpl.lz"), A2);
  // Story off: the core's menu file is back, and Step 1B's look (the core's own bytes)
  on = ModTree::Press(ChildNamed(tree.Top(), "Story"), on);
  picked.manifest = picked.manifest.WithOn(on);
  CHECK_EQ(Laid(picked).at("stage/st05.tpl.lz"), A1);
  CHECK_EQ(Laid(picked).at("init/race.tpl"), I1);
  // the Japanese fixes after the core: their menu file
  on = ModTree::Press(ChildNamed(tree.Top(), "Japanese fixes"), on);
  picked.manifest = picked.manifest.WithOn(on);
  CHECK_EQ(Laid(picked).at("init/race.tpl"), I2);

  // saved in the list, read back as the player left them; the manifest keeps the import's
  CHECK(library.Save({picked}));
  read = library.Read();
  REQUIRE(read.size() == 1);
  CHECK_EQ(read[0].manifest.PartsOn(), on);
  CHECK_EQ(Laid(read[0]).at("init/race.tpl"), I2);
  CHECK_EQ(ModLibrary::ReadManifest((fs::path(f.Mods()) / f.mod->id).string())->PartsOn(), f.survey->OnByDefault());
  // none ticked: the mod lays nothing over the disc
  InstalledMod none = read[0];
  none.manifest = none.manifest.WithOn({});
  CHECK(library.Save({none}));
  CHECK(Laid(library.Read().at(0)).empty());
}

TEST(AnyMixTickedLaysThePartsInFolderOrderAsCopiedByHand)
{
  Fixture f;
  REQUIRE(f.Imported());
  std::set<std::string> every;
  for (const auto& p : f.mod->parts)
    every.insert(p.path);
  auto laid = Laid(f.Installed(f.mod->WithOn(every)));
  // _Core, Japanese fixes, Step 1A, Step 1B, Story, in that order, each over the ones before
  CHECK_EQ(laid.at("stage/st05.tpl.lz"), A2);
  CHECK_EQ(laid.at("stage/st07.tpl.lz"), B2);
  CHECK(!laid.count("init/race.tpl"));  // Story's copy is the disc's own
  // without Story: the Japanese fixes' menu file over the core's, Step 1B's look (the core's bytes)
  auto no_story = every;
  no_story.erase("Story");
  laid = Laid(f.Installed(f.mod->WithOn(no_story)));
  CHECK_EQ(laid.at("init/race.tpl"), I2);
  CHECK_EQ(laid.at("stage/st05.tpl.lz"), A1);
  // only the second letter: its own file
  laid = Laid(f.Installed(f.mod->WithOn({"Step 1B"})));
  CHECK_EQ(laid.at("stage/st07.tpl.lz"), B2);
}

TEST(TheModsOwnTextsAreKeptToReadInTheAuthorsWords)
{
  Fixture f;
  REQUIRE(f.Imported());
  Strings texts = f.survey->texts;
  std::stable_sort(texts.begin(), texts.end(), [](const std::string& a, const std::string& b) { return ExplorerOrder::PathsLess(a, b); });
  CHECK_EQ(texts, (Strings{"readme.txt", "Story/notes.md"}));
  CHECK_EQ(ModImport::ReadText(*f.survey, "readme.txt"), std::optional<std::string>("Read me\nfirst"));
  CHECK(!ModImport::ReadText(*f.survey, "_Core/root/movie/story00.txt"));
  const auto all = ModLibrary(f.Mods()).Read();
  REQUIRE(all.size() == 1);
  const InstalledMod& installed = all[0];
  Strings kept;
  for (const auto& t : installed.manifest.texts)
    kept.push_back(t.path);
  CHECK_EQ(kept, (Strings{"readme.txt", "Story/notes.md"}));
  CHECK_EQ(installed.ReadText("readme.txt"), std::optional<std::string>("Read me\nfirst"));
  CHECK_EQ(installed.ReadText("Story/notes.md"), std::optional<std::string>("N\xC3\xA9"));
  CHECK(!installed.ReadText("nothing.txt"));
  // in the tree where they sit: the readme at the top, the notes in Story's row
  Strings text_paths, part_paths;
  for (const auto& t : f.mod->texts)
    text_paths.push_back(t.path);
  for (const auto& p : f.mod->parts)
    part_paths.push_back(p.path);
  const ModTree tree = ModTree::Of(f.mod->name, part_paths, text_paths);
  CHECK_EQ(tree.Top().children.back()->name, std::string("readme.txt"));
  Strings notes;
  for (const ModTreeNode* c : ChildNamed(tree.Top(), "Story").children)
    notes.push_back(c->name);
  CHECK_EQ(notes, Strings{"notes.md"});
  // the author's words as they wrote them, a mark and returns aside
  Bytes marked{0xEF, 0xBB, 0xBF};
  const Bytes body = B("one\r\ntwo\tthree\r\n");
  marked.insert(marked.end(), body.begin(), body.end());
  CHECK_EQ(ModText::Decode(marked), std::string("one\ntwo\tthree"));
}

TEST(TheSameModImportedAgainReplacesItselfWithTheNewTicks)
{
  Fixture f;
  REQUIRE(f.Imported());
  const auto again = ModImport::Import(*f.survey, {"Story"}, f.disc, f.Mods());
  REQUIRE(again.mod);
  CHECK_EQ(again.mod->id, f.mod->id);
  CHECK_EQ(static_cast<int>(std::distance(fs::directory_iterator(f.Mods()), fs::directory_iterator())), 1);
  CHECK_EQ(ModLibrary::ReadManifest((fs::path(f.Mods()) / f.mod->id).string())->PartsOn(), std::set<std::string>{"Story"});
}

// (modeloss-1) a mod imported again while its old folder cannot be removed whole (a folder in it that cannot be emptied:
// a file held, no rights): the new one is in, or the old one is as it was; never neither. Until modeloss-1 the old folder
// was removed first: what could be removed went (its manifest too), the import failed, and the mod was lost.
TEST(AModImportedAgainNeverLosesBothWhenTheOldFolderCannotBeRemovedWhole)
{
  Fixture f;
  REQUIRE(f.Imported());
  const fs::path old = fs::path(f.Mods()) / f.mod->id;
  const fs::path locked = old / "locked";
  WriteFile(locked / "kept.bin", B("kept"));
  std::vector<fs::path> before;
  for (const auto& e : fs::recursive_directory_iterator(old))
    if (e.is_regular_file())
      before.push_back(fs::relative(e.path(), old));
  fs::permissions(locked, fs::perms::owner_read | fs::perms::owner_exec, fs::perm_options::replace);
  const auto again = ModImport::Import(*f.survey, {"Story"}, f.disc, f.Mods());
  // (the rights back wherever the locked folder is now, so the temporary folder goes)
  for (const fs::path& p : {locked, fs::path(f.Mods()) / (f.mod->id + ".old") / "locked"})
    if (std::error_code e; fs::exists(p, e))
      fs::permissions(p, fs::perms::owner_all, fs::perm_options::replace, e);
  const auto manifest = ModLibrary::ReadManifest(old.string());
  const bool in = again.mod && manifest && manifest->PartsOn() == std::set<std::string>{"Story"};
  bool whole = !again.mod && manifest.has_value();
  for (const fs::path& r : before)
    whole = whole && fs::exists(old / r);
  CHECK(in || whole);
  // the old one aside (when it could not all be removed) is never listed as a mod
  const auto listed = ModLibrary(f.Mods()).Read();
  CHECK_EQ(static_cast<int>(listed.size()), 1);
}

TEST(AModOfTheFirstFormLoadsAndPlaysAsItWas)
{
  // as the launcher of 2026-11-03 wrote it (a real one's shape: D:\FZero\v060-launcher-g\data\Mods\679ec6437203)
  Fixture f;
  const fs::path folder = fs::path(f.Mods()) / "679ec6437203";
  WriteFile(folder / "files/stage/st05.tpl.lz", A1);
  WriteFile(folder / "files/bg/bg_tow.tpl.lz", A2);
  WriteText(folder / ModManifest::FileName, R"({
  "format": 1,
  "id": "679ec6437203",
  "name": "Luminouscity",
  "source": "luminouscity.zip",
  "sourceSha256": "52e2358edc9fcb8eda0554bae3c2bccf7371a65f4963e3dcb8de69c7283e1866",
  "imported": "2026-11-03T07:33:22.8236176\u002B00:00",
  "chosen": [ "luminouscity_complete", "extra" ],
  "dropped": {},
  "files": [
    { "disc": "bg/bg_tow.tpl.lz", "class": "look", "online": true, "size": 2, "sha256": "d923220fa77340ae3e3b5889bc5b09de58d74671df29bc03cea5679a3a4fe77a" },
    { "disc": "stage/st05.tpl.lz", "class": "look", "online": true, "size": 2, "sha256": "195d55622d22be6c9df7158b44c18fee5ee0dc2892d377b850c4d18d7b1d59bc" }
  ]
})");
  WriteText(fs::path(f.Mods()) / ModLibrary::ListFile, R"({"format": 1, "mods": [{"id": "679ec6437203", "on": true}]})");
  const ModLibrary library(f.Mods());
  auto read = library.Read();
  REQUIRE(read.size() == 1);
  const InstalledMod mod = read[0];
  CHECK(mod.on);
  CHECK(mod.manifest.Fixed());
  CHECK_EQ(Paths(mod.manifest.parts, true), (Strings{"luminouscity_complete", "extra"}));
  Strings files;
  for (const auto& file : mod.manifest.Files())
    files.push_back(file.disc);
  CHECK_EQ(files, (Strings{"bg/bg_tow.tpl.lz", "stage/st05.tpl.lz"}));
  const auto laid = Laid(mod);
  CHECK_EQ(laid.at("stage/st05.tpl.lz"), A1);
  CHECK_EQ(laid.at("bg/bg_tow.tpl.lz"), A2);
  for (const auto& o : ModOverlay::Of({mod}).offline)
    if (o.disc == "stage/st05.tpl.lz")
      CHECK_EQ(o.from, fs::absolute(folder / "files" / "stage" / "st05.tpl.lz").lexically_normal().string());
  // its parts stay as they were chosen: no tick changes it, the list saves none, and it is never written again
  CHECK_EQ(mod.manifest.WithOn({}).parts, mod.manifest.parts);
  CHECK(library.Save({mod}));
  CHECK(ReadText((fs::path(f.Mods()) / ModLibrary::ListFile).string()).find("parts") == std::string::npos);
  CHECK_EQ(Keys(Laid(library.Read().at(0))), Keys(laid));
  CHECK(!ModLibrary::WriteManifest(folder.string(), mod.manifest));
}

TEST(AManifestThatNamesAFileOutsideTheModIsNoMod)
{
  Fixture f;
  REQUIRE(f.Imported());
  const fs::path folder = fs::path(f.Mods()) / f.mod->id;
  std::string text = ReadText((folder / ModManifest::FileName).string());
  std::string sha;
  for (const auto& p : f.mod->parts)
    if (!p.files.empty() && sha.empty())
      sha = p.files[0].sha256;
  const auto at = text.find(sha);
  REQUIRE(at != std::string::npos);
  text.replace(at, sha.size(), "../../../x");
  WriteText(folder / ModManifest::FileName, text);
  CHECK(!ModLibrary::ReadManifest(folder.string()));
}

TEST(AStoppedImportLeavesNothing)
{
  // (the C#'s cancel case, asked of the import itself: a stopped import leaves no folder, a part or a whole one)
  Fixture f;
  const std::string source = f.MadeUp();
  const auto s = ModImport::Survey(source, DiscFiles(f.disc));
  REQUIRE(s.survey);
  fs::create_directories(f.Mods());
  int asked = 0;
  std::vector<ModProgress> seen;
  const auto r = ModImport::Import(*s.survey, s.survey->OnByDefault(), f.disc, f.Mods(), [&](ModProgress p) { seen.push_back(p); },
                                   [&] { return ++asked > 3; });
  CHECK(r.cancelled);
  CHECK(!r.mod);
  CHECK(fs::is_empty(f.Mods()));
  CHECK(!seen.empty() && seen.back().total == 9);
  // and done whole: every file of a part is counted
  seen.clear();
  const auto whole = ModImport::Import(*s.survey, s.survey->OnByDefault(), f.disc, f.Mods(), [&](ModProgress p) { seen.push_back(p); });
  CHECK(whole.mod);
  CHECK_EQ(seen.size(), static_cast<std::size_t>(9));
  CHECK(!seen.empty() && seen.back() == (ModProgress{9, 9}));
}

TEST(AModOfOnlyTheDiscsOwnFilesIsRefused)
{
  // (the refusal words of the survey and the import)
  Fixture f;
  f.disc.files["stage/st05.tpl.lz"] = A0;
  f.Write("Same", "stage/st05.tpl.lz", A0);
  const auto s = ModImport::Survey(f.dir / "Same", DiscFiles(f.disc));
  REQUIRE(s.survey);
  const auto r = ModImport::Import(*s.survey, s.survey->OnByDefault(), f.disc, f.Mods());
  CHECK_EQ(r.refusal, std::string("Every file is the disc's own"));
  CHECK(!fs::exists(f.Mods()) || fs::is_empty(f.Mods()));
  f.Write("Nothing", "readme.txt", B("hello"));
  CHECK_EQ(ModImport::Survey(f.dir / "Nothing", DiscFiles(f.disc)).refusal, std::string("No game files"));
  fs::create_directories(f.dir.path / "Empty");
  CHECK_EQ(ModImport::Survey(f.dir / "Empty", DiscFiles(f.disc)).refusal, std::string("Empty"));
  CHECK_EQ(ModImport::Survey(f.dir / "readme.txt", DiscFiles(f.disc)).refusal, std::string("Not readable"));
}
