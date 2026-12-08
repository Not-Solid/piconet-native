// test_guard.cpp: the launcher's ModGuardTests.cs: the guard on made-up files (car data passes for the race only when
// every field the race reads is the disc's, a course file only when nothing but its fog differs) and the overlays a
// start is given (code never, single-player files offline only, the file of a mod on top over a lower one's).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "harness.h"

using namespace mods;
using namespace test;

TEST(AFileIsClassedByItsPathOnTheDisc)
{
  const std::pair<const char*, ModFileClass> cases[] = {
      {"main.dol", ModFileClass::Code},
      {"fze.sample.rel", ModFileClass::Code},
      {"enemy_line/line__.bin", ModFileClass::Code},
      {"game/cardata.lz", ModFileClass::CarData},
      {"stage/COLI_COURSE05.lz", ModFileClass::Course},
      {"staff_ghost/ghost1.dat", ModFileClass::Ghost},
      {"stage/st05.tpl.lz", ModFileClass::Look},
      {"snd/adx_bgm/garage.adx", ModFileClass::Look},
  };
  for (const auto& [path, kind] : cases)
    CHECK_EQ(ModGuard::Classify(path), kind);
  // (beyond the C#'s cases) the pinned files by name, any case, and the system area
  CHECK_EQ(ModGuard::Classify("SYS/bi2.bin"), ModFileClass::Code);
  CHECK_EQ(ModGuard::Classify("\\Main.DOL"), ModFileClass::Code);
}

TEST(CarDataWithOnlyTheCameraChangedIsForTheRace)
{
  const Bytes disc = car::File();
  const Bytes camera = car::With({{6, 0x4C, car::Bits(3)}, {12, 0x50, car::Bits(2)}});
  CHECK(ModGuard::CarData(camera, &disc).online);
  // names differ too: the race reads none
  CHECK(ModGuard::CarData(car::File({}, std::string("OTHER\0NAMES\0", 12)), &disc).online);
}

TEST(CarDataWithARaceFieldChangedIsSinglePlayerOnly)
{
  const std::pair<int, int> cases[] = {{6, 0x04}, {0, 0x34}, {40, 0x60}, {3, 0x90}, {5, 0x48}, {60, 0x08}};
  const Bytes disc = car::File();
  for (const auto& [block, at] : cases)
  {
    const ModVerdict verdict = ModGuard::CarData(car::With({{block, at, car::Bits(0.5f)}}), &disc);
    CHECK(!verdict.online);
    CHECK(verdict.why && verdict.why->find("single player") != std::string::npos);
  }
  // the words shown to players, letter for letter
  CHECK_EQ(ModGuard::CarData(car::With({{6, 0x04, car::Bits(0.5f)}, {7, 0x04, car::Bits(0.5f)}}), &disc).why,
           std::optional<std::string>("Machine stats changed (2 machines): single player only"));
  CHECK_EQ(ModGuard::CarData(car::With({{60, 0x08, car::Bits(0.5f)}}), &disc).why,
           std::optional<std::string>("Custom part stats changed: single player only"));
  CHECK_EQ(ModGuard::CarData(disc, nullptr).why, std::optional<std::string>("Car data: the disc's cannot be read"));
  CHECK_EQ(ModGuard::CarData(Bytes{1, 2, 3}, &disc).why, std::optional<std::string>("Car data: not readable"));
}

TEST(ACourseWhoseFogAloneChangedIsForTheRace)
{
  const Bytes disc = Course();
  Bytes mod = Course();
  PutBeF(mod, 0x10C, 0.2f);  // the colour, as Tron Aeropolis
  PutBeF(mod, 0x104, 0);     // the near distance
  PutBeF(mod, 0x15C, 0.5f);  // a fog key
  mod[0x100] = 2;            // the fog's type
  CHECK(ModGuard::Course(mod, &disc).online);
}

TEST(ACourseChangedElsewhereIsSinglePlayerOnly)
{
  for (const int at : {0x2F0, 0x124, 0x00})
  {
    const Bytes disc = Course();
    Bytes mod = Course();
    mod[at] ^= 0x40;
    const ModVerdict verdict = ModGuard::Course(mod, &disc);
    CHECK(!verdict.online);
    CHECK(verdict.why && verdict.why->rfind("Course changed", 0) == 0);
  }
  // (beyond the C#'s cases) the reason in full: the readers see the same track and objects
  Bytes mod = Course();
  mod[0x2F0] ^= 0x40;
  const Bytes disc = Course();
  CHECK_EQ(ModGuard::Course(mod, &disc).why,
           std::optional<std::string>("Course changed: collision or other course data: single player only"));
  // the track's length: "track shape"
  Bytes longer = Course();
  PutBeF(longer, 0x1A0, 3100);
  CHECK_EQ(ModGuard::Course(longer, &disc).why, std::optional<std::string>("Course changed: track shape: single player only"));
  // the lowest height: "objects"
  Bytes lower = Course();
  PutBeF(lower, 0xFC, -20);
  CHECK_EQ(ModGuard::Course(lower, &disc).why, std::optional<std::string>("Course changed: objects: single player only"));
  CHECK_EQ(ModGuard::Course(disc, nullptr).why, std::optional<std::string>("Course file: the disc's cannot be read"));
}

TEST(ALongerCourseIsSinglePlayerOnly)
{
  const Bytes disc = Course();
  Bytes mod = disc;
  mod.insert(mod.end(), {0, 0, 0, 0});
  CHECK(!ModGuard::Course(mod, &disc).online);
}

TEST(ACoursesOwnModelsGoToTheRaceOnlyAsTheDiscsAndEverythingElseLooksGoesEverywhere)
{
  const Bytes disc{1, 2, 3, 4}, changed{1, 2, 3, 5};
  const ModVerdict track{false, std::string(ModGuard::TrackWhy)};
  CHECK_EQ(ModGuard::Check("stage/st24.gma.lz", changed, &disc), track);
  CHECK_EQ(ModGuard::Check("stage/st60.gma.lz", changed, nullptr), track);
  CHECK(ModGuard::Check("stage/st24.gma.lz", Bytes(disc), &disc).online);
  // a re-skin (the course's textures), its preview, its background, a machine, music: everywhere
  for (const char* look : {"stage/st24.tpl.lz", "stage/selst24.gma.lz", "bg/bg_ele.gma.lz", "vehicle/bbull_p.arc.lz", "snd/adx_bgm/garage.adx"})
    CHECK_EQ(ModGuard::Check(look, changed, &disc), ModVerdict::Anywhere());
}

TEST(GXtremesStoryPartHasItsCoursesAndTheirModelsSinglePlayerAndItsOtherLooksEverywhere)
{
  // each file of the part as GXtreme's listing has it, changed from the disc's (a course file elsewhere than its fog)
  auto verdicts = [](const std::string& root) {
    std::map<std::string, ModVerdict> out;
    const std::string prefix = root + "/root/";
    for (const auto& e : Listing("gxtreme_v5.tsv"))
    {
      if (e.path.rfind(prefix, 0) != 0)
        continue;
      const std::string d = e.path.substr(prefix.size());
      if (ModGuard::Classify(d) == ModFileClass::Course)
      {
        Bytes course = Course();
        course[0x2F0] ^= 0x40;
        const Bytes disc = Course();
        out[d] = ModGuard::Check(d, course, &disc);
      }
      else
      {
        const Bytes disc{1, 2, 3, 4};
        out[d] = ModGuard::Check(d, Bytes{1, 2, 3, 5}, &disc);
      }
    }
    return out;
  };
  auto story = verdicts("Story Course Replacements");
  REQUIRE(story.count("stage/COLI_COURSE24.lz") && story.count("stage/st24.gma.lz"));
  CHECK(!story["stage/COLI_COURSE24.lz"].online);
  CHECK_EQ(story["stage/st24.gma.lz"], (ModVerdict{false, std::string(ModGuard::TrackWhy)}));
  for (const char* look : {"stage/st24.tpl.lz", "stage/selst24.gma.lz", "stage/selst24.tpl.lz", "bg/bg_ele.gma.lz", "bg/bg_ele.tpl.lz"})
  {
    REQUIRE(story.count(look));
    CHECK(story[look].online);
  }
  // the core: its looks everywhere as before; its car data and ghosts single player
  const auto core = verdicts("_XTREMEv5");
  CHECK(!core.empty());
  for (const auto& [path, verdict] : core)
  {
    const ModFileClass k = ModGuard::Classify(path);
    if (k == ModFileClass::Look)
      CHECK(verdict.online);
    if (k == ModFileClass::Ghost || k == ModFileClass::CarData)
      CHECK(!verdict.online);
  }
}

namespace
{
InstalledMod Mod(const std::string& id, bool on, const std::vector<ModFile>& files)
{
  ModManifest m;
  m.id = m.name = id;
  m.source = id + ".zip";
  m.imported = "1970-01-01T00:00:00.0000000+00:00";
  m.parts = {ModPart{"", true, files, {}}};
  return {m, (fs::temp_directory_path() / "mods" / id).string(), on};
}

ModFile File(const std::string& disc, ModFileClass kind, bool online)
{
  return {disc, kind, online, online ? std::nullopt : std::optional<std::string>("why"), false, 1, ""};
}

Strings Discs(const std::vector<OverlayFile>& files)
{
  Strings out;
  for (const auto& f : files)
    out.push_back(f.disc);
  return out;
}

// the mod a file came from: the folder above its store
std::string From(const ModOverlay& o, const std::string& disc)
{
  for (const auto& f : o.offline)
    if (f.disc == disc)
    {
      std::string from = f.from;
      while (!from.empty() && (from.back() == '/' || from.back() == '\\'))
        from.pop_back();
      return fs::path(from).parent_path().filename().string();
    }
  return "";
}
}  // namespace

TEST(OfflinePlayTakesTheWholeModAndEveryOtherStartTheGuardedPart)
{
  const auto first = Mod("a", true,
                         {File("stage/st05.tpl.lz", ModFileClass::Look, true), File("staff_ghost/ghost1.dat", ModFileClass::Ghost, false),
                          File("game/cardata.lz", ModFileClass::CarData, false), File("enemy_line/line__.bin", ModFileClass::Code, false)});
  const auto second = Mod("b", true, {File("stage/st05.tpl.lz", ModFileClass::Look, true), File("bg/bg_tow.tpl.lz", ModFileClass::Look, true)});
  const auto off = Mod("c", false, {File("bg/bg_big.tpl.lz", ModFileClass::Look, true)});
  const ModOverlay overlay = ModOverlay::Of({first, second, off});
  CHECK_EQ(Discs(overlay.offline), (Strings{"bg/bg_tow.tpl.lz", "game/cardata.lz", "staff_ghost/ghost1.dat", "stage/st05.tpl.lz"}));
  CHECK_EQ(Discs(overlay.guarded), (Strings{"bg/bg_tow.tpl.lz", "stage/st05.tpl.lz"}));
  // the mod on top's file wins
  for (const auto& f : overlay.guarded)
    if (f.disc == "stage/st05.tpl.lz")
      CHECK(f.from.find((fs::path("mods") / "a" / ModManifest::StoreFolder).string()) != std::string::npos);
  CHECK(&overlay.For(OverlayUse::Offline) == &overlay.offline);
  CHECK(&overlay.For(OverlayUse::Guarded) == &overlay.guarded);
}

TEST(TheModOnTopTakesPriority)
{
  const auto look = File("stage/st05.tpl.lz", ModFileClass::Look, true);
  auto top = Mod("top", true, {look});
  auto middle = Mod("middle", true, {look, File("bg/bg_tow.tpl.lz", ModFileClass::Look, true)});
  auto bottom = Mod("bottom", true, {look});
  CHECK_EQ(From(ModOverlay::Of({top, middle, bottom}), "stage/st05.tpl.lz"), std::string("top"));
  CHECK_EQ(From(ModOverlay::Of({top, middle, bottom}), "bg/bg_tow.tpl.lz"), std::string("middle"));
  // moved down below the others: the one now on top wins; switched off: the next one down
  CHECK_EQ(From(ModOverlay::Of({middle, bottom, top}), "stage/st05.tpl.lz"), std::string("middle"));
  auto top_off = top, middle_off = middle;
  top_off.on = middle_off.on = false;
  CHECK_EQ(From(ModOverlay::Of({top_off, middle_off, bottom}), "stage/st05.tpl.lz"), std::string("bottom"));
}

TEST(ACheckedCourseFileGoesToEveryStartMarkedRaceSame)
{
  const ModOverlay overlay = ModOverlay::Of({Mod("t", true,
                                                  {File("stage/COLI_COURSE05.lz", ModFileClass::Course, true),
                                                   File("game/cardata.lz", ModFileClass::CarData, false),
                                                   File("stage/st05.tpl.lz", ModFileClass::Look, true)})});
  std::vector<std::pair<std::string, bool>> guarded;
  for (const auto& f : overlay.guarded)
    guarded.emplace_back(f.disc, f.race_same);
  CHECK_EQ(guarded, (std::vector<std::pair<std::string, bool>>{{"stage/COLI_COURSE05.lz", true}, {"stage/st05.tpl.lz", false}}));
  bool car = false;
  for (const auto& f : overlay.offline)
    car = car || (f.disc == "game/cardata.lz" && !f.race_same);
  CHECK(car);
}

TEST(TheLaunchFileHasAnOverlayOnlyWithModsOn)
{
  // (the C# test's launch-file half is the launcher's GameLaunchFile; here only the overlay it is given)
  const ModOverlay none = ModOverlay::Of({Mod("x", false, {File("bg/a", ModFileClass::Look, true)})});
  CHECK(none.offline.empty() && none.guarded.empty());
}

TEST(LetteredAlternativesAndOptionalStepsAreOffUntilChosen)
{
  const Strings roots = {
      "1 - Required files", "2A - Standard/1 (Optional) - Textures/A", "2A - Standard/2A - Standard/Step 1A - Camera",
      "2A - Standard/2A - Standard/Step 1B - Camera removed", "2A - Standard/2A - Standard/Step 2A - Ghosts",
      "2A - Standard/2A - Standard/Step 2C - Ghosts", "2A - Standard/2A - Standard/Step Final - Required files",
      "2A - Standard/2B - Standard and Story/Step 1 - Story", "2B - Legends/2A - Legends/Step 1A - Camera", "Japanese fixes",
  };
  std::vector<ModRoot> list;
  for (const auto& r : roots)
    list.push_back({r, 1, false});
  const auto on = ModImport::Defaults(list);
  Strings kept;
  for (const auto& r : roots)
    if (on.count(r))
      kept.push_back(r);
  CHECK_EQ(kept, (Strings{"1 - Required files", "2A - Standard/2A - Standard/Step 1A - Camera", "2A - Standard/2A - Standard/Step 2A - Ghosts",
                          "2A - Standard/2A - Standard/Step Final - Required files"}));
}

TEST(PackedFilesAreTheSameOnceUnpacked)
{
  // (beyond the C#'s cases: ModGuard.Same and Unpacked) a file packed as the disc's .lz, all literals
  const Bytes plain = B("0123456789abcdef0123456789ABCDEF");  // four whole groups of eight
  Bytes packed(8);
  for (std::size_t i = 0; i < plain.size(); i += 8)
  {
    packed.push_back(0xFF);
    for (std::size_t k = i; k < i + 8 && k < plain.size(); ++k)
      packed.push_back(plain[k]);
  }
  PutLe32(packed, 0, static_cast<std::uint32_t>(packed.size() - 8));
  PutLe32(packed, 4, static_cast<std::uint32_t>(plain.size()));
  CHECK_EQ(ModGuard::Unpacked(packed), std::optional<Bytes>(plain));
  CHECK_EQ(ModGuard::Unpacked(plain), std::optional<Bytes>(plain));
  // packed twice over the same bytes, another way (a trailing flag byte with nothing after it): the same file
  Bytes other = packed;
  other.push_back(0x00);
  PutLe32(other, 0, static_cast<std::uint32_t>(other.size() - 8));
  CHECK(ModGuard::Same(packed, other));
  // more data than the header says: AvLz refuses it (the core's Unpack alone would stop at the size)
  Bytes more = packed;
  more.insert(more.end(), {0xFF, 'x'});
  PutLe32(more, 0, static_cast<std::uint32_t>(more.size() - 8));
  CHECK(!ModGuard::Unpacked(more));
  CHECK(!ModGuard::Same(packed, more));
  CHECK(!ModGuard::Same(plain, packed));  // one packed, one not: not the same file
}
