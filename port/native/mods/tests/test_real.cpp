// test_real.cpp: the launcher's RealModsTests.cs (and the import half of App/ModsPageTests' TheTreesOfGXtremeAndUnleashed):
// the import of real community mods, where this computer has them (skipped where it does not): MODS_DOWNLOADS names
// the folder that holds the archives, MODS_DISC the disc's files/ folder, MODS_OUT where the mods are imported (its
// Mods folder) and what the guard said is written (summary.txt). Each mod is imported whole, the parts ticked by
// default on. Nothing of a mod or the disc goes into the repository. Needs the zip and 7z readers.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "harness.h"

using namespace mods;
using namespace test;

TEST(TheFiveModsImportAndTheGuardSaysWhatEachMayDoOnline)
{
  const char* downloads = std::getenv("MODS_DOWNLOADS");
  const char* game_files = std::getenv("MODS_DISC");
  const char* output = std::getenv("MODS_OUT");
  if (!downloads || !game_files || !output || !fs::is_directory(game_files))
    throw Skip{"no mods on this computer: set MODS_DOWNLOADS, MODS_DISC and MODS_OUT"};
  FolderDisc disc;
  disc.root = game_files;
  const DiscFiles files(disc);
  const ModLibrary library((fs::path(output) / "Mods").string());
  fs::create_directories(library.Folder());
  std::vector<std::string> lines;
  std::vector<InstalledMod> imported;
  for (const char* file : {"luminouscity.zip", "tron_aeropolis.7z", "am_tron_gf_tron.7z", "gxtreme_v5.zip", "f-zero_gx_unleashed_504_all_versions_.zip"})
  {
    const auto s = ModImport::Survey((fs::path(downloads) / file).string(), files);
    if (!s.survey)
      std::printf("  %s: %s\n", file, s.refusal.c_str());
    REQUIRE(s.survey);
    const auto on = s.survey->OnByDefault();
    std::string ticked;
    for (const auto& p : s.survey->Tree().Parts())
      if (on.count(p))
        ticked += (ticked.empty() ? "" : " | ") + (p.empty() ? std::string("(top)") : p);
    lines.push_back("== " + std::string(file) + ": " + std::to_string(s.survey->roots.size()) + " parts, ticked: " + ticked);
    const auto r = ModImport::Import(*s.survey, on, disc, files, library.Folder());
    if (!r.mod)
      std::printf("  %s: %s\n", file, r.refusal.c_str());
    REQUIRE(r.mod);
    imported.push_back({*r.mod, (fs::path(library.Folder()) / r.mod->id).string(), true});
    std::size_t all = 0;
    for (const auto& p : r.mod->parts)
      all += p.files.size();
    std::string dropped;
    for (const auto& [why, n] : r.mod->dropped)
      dropped += (dropped.empty() ? "" : ", ") + why + " " + std::to_string(n);
    lines.push_back("   used " + std::to_string(r.mod->Files().size()) + " of " + std::to_string(all) + " in all parts, dropped " + dropped +
                    ", picture " + r.mod->picture.value_or("none"));
  }
  CHECK(library.Save(imported));
  std::ofstream summary(fs::path(output) / "summary.txt");
  for (const auto& l : lines)
    summary << l << "\n";

  std::map<std::string, ModManifest> by_name;
  for (const auto& m : imported)
    by_name[m.manifest.source] = m.manifest;
  for (const char* all_online : {"luminouscity.zip", "am_tron_gf_tron.7z", "tron_aeropolis.7z"})
    for (const auto& f : by_name[all_online].Files())
      CHECK(f.online);
  auto has = [&](const std::string& mod, const std::function<bool(const ModFile&)>& p) {
    const auto files = by_name[mod].Files();
    return std::any_of(files.begin(), files.end(), p);
  };
  CHECK(has("tron_aeropolis.7z", [](const ModFile& f) { return f.kind == ModFileClass::Course; }));
  CHECK(has("gxtreme_v5.zip", [](const ModFile& f) { return f.kind == ModFileClass::CarData && !f.online; }));
  // GXtreme's story course on Trident's slot: its course file and its own models single player, its other looks everywhere
  std::map<std::string, ModFile> gx;
  for (const auto& f : by_name["gxtreme_v5.zip"].Files())
    gx[f.disc] = f;
  CHECK(!gx["stage/COLI_COURSE24.lz"].online);
  CHECK_EQ(gx["stage/st24.gma.lz"].why, std::optional<std::string>(ModGuard::TrackWhy));
  CHECK(gx["stage/st24.tpl.lz"].online);
  CHECK(gx["stage/selst24.gma.lz"].online);
  CHECK(gx["bg/bg_ele.gma.lz"].online);
  CHECK(has("f-zero_gx_unleashed_504_all_versions_.zip", [](const ModFile& f) { return f.kind == ModFileClass::Code; }));
  // (ModsPageTests) GXtreme: its three parts, two ticked, eight texts; Unleashed: 49 parts, 20 texts
  const auto& gxm = by_name["gxtreme_v5.zip"];
  CHECK_EQ(gxm.PartsOn(), (std::set<std::string>{"_XTREMEv5/root", "Story Course Replacements/root"}));
  CHECK_EQ(gxm.parts.size(), static_cast<std::size_t>(3));
  CHECK_EQ(gxm.texts.size(), static_cast<std::size_t>(8));
  CHECK_EQ(by_name["f-zero_gx_unleashed_504_all_versions_.zip"].parts.size(), static_cast<std::size_t>(49));
  CHECK_EQ(by_name["f-zero_gx_unleashed_504_all_versions_.zip"].texts.size(), static_cast<std::size_t>(20));
}
