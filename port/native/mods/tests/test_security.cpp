// test_security.cpp: the mod parts of the launcher's SecurityImportTests.cs (a car data file of any bytes, packed or
// not: a verdict, never a crash), and the same held of the other things a mod or a Mods folder hands this library:
// course files of any bytes (a verdict, or the readers' "passes the end", which fails the import as the launcher's
// did), manifests and mods.json of any text (a mod or none), archive paths. MODS_FUZZ_SECONDS runs them longer.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <chrono>
#include <stdexcept>

#include "harness.h"

using namespace mods;
using namespace test;

namespace
{
double Seconds()
{
  const char* s = std::getenv("MODS_FUZZ_SECONDS");
  return s ? std::atof(s) : 0;
}

void Loop(long smoke, const std::function<void(std::mt19937&)>& once)
{
  std::mt19937 random(20261019);
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(Seconds());
  long n = 0;
  for (; Seconds() > 0 ? std::chrono::steady_clock::now() < end : n < smoke; ++n)
    once(random);
}

int Next(std::mt19937& r, int lo, int hi)  // [lo, hi)
{
  return std::uniform_int_distribution<int>(lo, hi - 1)(r);
}

void Turn(Bytes& data, std::mt19937& r)
{
  for (int k = Next(r, 1, 9); k > 0 && !data.empty(); --k)
    data[static_cast<std::size_t>(Next(r, 0, static_cast<int>(data.size())))] = static_cast<std::uint8_t>(Next(r, 0, 256));
}
}  // namespace

TEST(NoCarDataFileMakesTheGuardThrow)
{
  const Bytes car = car::File();
  long verdicts = 0;
  Loop(300, [&](std::mt19937& r) {
    Bytes data = Next(r, 0, 3) == 0 ? Bytes(static_cast<std::size_t>(Next(r, 16, 0x7000))) : car;
    if (Next(r, 0, 2) == 0)
    {
      for (auto& b : data)
        b = static_cast<std::uint8_t>(Next(r, 0, 256));
      PutLe32(data, 0, static_cast<std::uint32_t>(data.size() - 8));
      PutLe32(data, 4, static_cast<std::uint32_t>(Next(r, 0, 0x6001)));
    }
    Turn(data, r);
    const ModVerdict v = ModGuard::Check("game/cardata.lz", data, &car);
    verdicts += v.why ? 1 : 0;
  });
  CHECK(verdicts > 0);
}

TEST(NoCourseFileMakesTheGuardCrash)
{
  // a course whose readers see a scene and a track: a dynamic object with a name, a node, a segment with a child
  // and a curve, so that changed bytes reach every reader
  Bytes disc = Course();
  disc.resize(0x800);
  PutBe32(disc, 0x48, 1);
  PutBe32(disc, 0x54, 0x400);    // one dynamic object
  PutBe32(disc, 0x400 + 0x08, 0x480);
  PutBe32(disc, 0x480 + 0x04, 1);  // a scene object of one LOD
  PutBe32(disc, 0x480 + 0x08, 0x4A0);
  PutBe32(disc, 0x4A0 + 0x04, 0x4C0);
  std::memcpy(disc.data() + 0x4C0, "C01_ROAD01", 11);
  PutBe32(disc, 0x08, 1);
  PutBe32(disc, 0x0C, 0x500);    // one node
  PutBe32(disc, 0x500, 1);
  PutBe32(disc, 0x504, 0x520);   // one checkpoint
  PutBe32(disc, 0x508, 0x580);   // its segment
  PutBe32(disc, 0x580 + 0x04, 0x680);  // curves
  PutBe32(disc, 0x580 + 0x0C, 1);
  PutBe32(disc, 0x580 + 0x10, 0x5D0);  // one child
  PutBe32(disc, 0x680, 1);
  PutBe32(disc, 0x680 + 0x24, 0x700);  // one key
  for (std::size_t i = 0x200; i < 0x400; ++i)
    disc[i] = static_cast<std::uint8_t>(i * 7);
  // the made-up course reads, and changed in its track reads so
  {
    Bytes track = disc;
    PutBeF(track, 0x700 + 0x08, 5);
    CHECK_EQ(ModGuard::Course(track, &disc).why, std::optional<std::string>("Course changed: track shape: single player only"));
    Bytes named = disc;
    named[0x4C0] = 'D';
    CHECK_EQ(ModGuard::Course(named, &disc).why, std::optional<std::string>("Course changed: objects: single player only"));
  }
  long past_end = 0, verdicts = 0;
  Loop(3000, [&](std::mt19937& r) {
    Bytes mod = disc;
    for (int k = Next(r, 1, 6); k > 0; --k)
    {
      // a word that is a place, an offset of the file: places land inside and outside it
      const std::size_t at = static_cast<std::size_t>(Next(r, 0, static_cast<int>(mod.size() / 4))) * 4;
      PutBe32(mod, at, Next(r, 0, 2) ? static_cast<std::uint32_t>(Next(r, 0, 0x900)) : static_cast<std::uint32_t>(r()));
    }
    if (Next(r, 0, 8) == 0)
      mod.resize(static_cast<std::size_t>(Next(r, 0, static_cast<int>(mod.size()))));
    try
    {
      const ModVerdict v = ModGuard::Check("stage/COLI_COURSE01.lz", mod, &disc);
      verdicts += v.why ? 1 : 0;
    }
    catch (const std::runtime_error&)
    {
      ++past_end;  // the launcher's EndOfStreamException: the import says "Not imported: Reading ..."
    }
  });
  CHECK(verdicts > 0);
  CHECK(past_end > 0);
}

TEST(NoManifestOrListMakesTheLibraryThrow)
{
  TempDir dir;
  const std::string mods = dir / "Mods";
  const fs::path folder = fs::path(mods) / "aaaaaaaaaaaa";
  fs::create_directories(folder);
  const std::string manifest =
      R"({"format":2,"id":"aaaaaaaaaaaa","name":"N","source":"n.zip","sourceSha256":"00","imported":"2026-11-03T07:33:22.8236176+00:00",)"
      R"("dropped":{"extra":2},"parts":[{"path":"A/root","on":true,"files":[{"disc":"stage/st05.tpl.lz","class":"look","online":true,"size":3,)"
      R"("sha256":"195d55622d22be6c9df7158b44c18fee5ee0dc2892d377b850c4d18d7b1d59bc","why":null,"new":true}],"same":["init/race.tpl"]}],)"
      R"("texts":[{"path":"readme.txt","size":4,"sha256":"195d55622d22be6c9df7158b44c18fee5ee0dc2892d377b850c4d18d7b1d59bc"}],"picture":"picture.png"})";
  WriteText(folder / ModManifest::FileName, manifest);
  const auto read = ModLibrary::ReadManifest(folder.string());
  REQUIRE(read);
  CHECK_EQ(read->dropped.at("extra"), 2);
  CHECK_EQ(read->picture, std::optional<std::string>("picture.png"));
  CHECK_EQ(read->parts.at(0).same, Strings{"init/race.tpl"});
  const std::string list = R"({"format":1,"mods":[{"id":"aaaaaaaaaaaa","on":true,"parts":["A/root",3]},{"id":"aaaaaaaaaaaa","on":false}]})";
  const char* odd[] = {"", " ", "null", "-1", "1e999", "1.5", "\"x\"", "[]", "{}", "true", "\"../../x\"", "\"C:/x\"", "\"\\u0000\"",
                       "\"\\ud800\"", "[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]"};
  long mods_read = 0;
  Loop(2000, [&](std::mt19937& r) {
    std::string m = Next(r, 0, 2) ? manifest : list;
    for (int k = Next(r, 1, 4); k > 0; --k)
    {
      const std::size_t at = static_cast<std::size_t>(Next(r, 0, static_cast<int>(m.size())));
      switch (Next(r, 0, 4))
      {
      case 0: m.insert(at, odd[Next(r, 0, static_cast<int>(std::size(odd)))]); break;
      case 1: m.erase(at, static_cast<std::size_t>(Next(r, 1, 12))); break;
      case 2: m[at] = static_cast<char>(Next(r, 0, 256)); break;
      default: m.insert(at, m.substr(static_cast<std::size_t>(Next(r, 0, static_cast<int>(m.size()))), 20)); break;
      }
    }
    if (m.rfind("{\"format\":1,\"mods\"", 0) == 0 || Next(r, 0, 3) == 0)
    {
      WriteText(folder / ModManifest::FileName, manifest);
      WriteText(fs::path(mods) / ModLibrary::ListFile, m);
    }
    else
      WriteText(folder / ModManifest::FileName, m);
    for (const auto& mod : ModLibrary(mods).Read())
    {
      ++mods_read;
      (void)ModOverlay::Of({mod});
      for (const auto& f : mod.manifest.Files())
        CHECK(fs::path(mod.PathOf(f)).lexically_normal().string().rfind(folder.lexically_normal().string(), 0) == 0);
    }
  });
  CHECK(mods_read > 0);
}

TEST(NoArchivePathLeavesTheMod)
{
  // (ModArchive.Safe on any bytes: a path inside the mod or none)
  Loop(20000, [&](std::mt19937& r) {
    std::string key;
    const char* bits[] = {"/", "\\", "..", ".", ":", "a", "\xC3\xA9", "\x01", " ", "\xE3\x80\x80", "C:", "\xFF"};
    for (int k = Next(r, 0, 8); k > 0; --k)
      key += bits[Next(r, 0, static_cast<int>(std::size(bits)))];
    if (const auto safe = ModArchive::Safe(key))
    {
      CHECK(!safe->empty() && safe->front() != '/');
      CHECK(safe->find('\\') == std::string::npos && safe->find(':') == std::string::npos);
      for (const auto& part : {std::string("/../"), std::string("/./")})
        CHECK(("/" + *safe + "/").find(part) == std::string::npos);
    }
  });
}
