// test_presets DIR: the presets' store (app/app_presets.cpp) on a folder of its own (DIR, emptied of nothing: the test
// makes DIR/run-N): saves, a scan again giving the same list, a delete, the case rule, the file names made safe, the
// bad files skipped, a shared file under its inner name, the limits. No game. Prints each check; exit 1 on a failure.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "app_presets.h"

namespace fs = std::filesystem;

namespace
{
int s_failed = 0, s_checks = 0;
void Check(bool ok, const std::string& what)
{
  ++s_checks;
  if (!ok)
    ++s_failed;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}
// the worker's jobs done and their scans taken
void Settle()
{
  for (int i = 0; i < 2000; ++i)
  {
    app_presets_frame();
    if (app_presets_idle())
    {
      app_presets_frame();
      if (app_presets_idle())
        return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  Check(false, "the worker settles");
}
std::vector<std::string> Names(int page)
{
  std::vector<std::string> out;
  app_preset_view v;
  for (int i = 0; app_presets_get(page, i, &v); ++i)
    out.push_back(v.name);
  return out;
}
std::string Join(const std::vector<std::string>& v)
{
  std::string s;
  for (const auto& x : v)
    s += (s.empty() ? "" : " | ") + x;
  return s;
}
std::string Read(const fs::path& p)
{
  std::ifstream in(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
void Write(const fs::path& p, const std::string& text)
{
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << text;
}
int IndexOf(int page, const char* name)
{
  app_preset_view v;
  for (int i = 0; app_presets_get(page, i, &v); ++i)
    if (std::strcmp(v.name, name) == 0)
      return i;
  return -1;
}
std::string FileName(const char* name)
{
  char out[256];
  return app_presets_file_name(name, out, sizeof out) ? out : "(none)";
}
}  // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::fprintf(stderr, "test_presets DIR\n");
    return 2;
  }
  fs::path root = fs::path(argv[1]) / "presets";
  std::error_code e;
  for (int n = 1; fs::exists(root, e); ++n)
    root = fs::path(argv[1]) / ("presets-" + std::to_string(n));
  const fs::path lobby = root / "Lobby", practice = root / "Practice";
  const int L = APP_PRESETS_LOBBY, Pr = APP_PRESETS_PRACTICE;

  // the file names made safe for Windows
  Check(FileName("Friday Knockout") == "Friday Knockout.fzpreset", "a plain name is its file's");
  Check(FileName("a<b>c:d\"e/f\\g|h?i*j") == "a_b_c_d_e_f_g_h_i_j.fzpreset", "the characters a file name cannot have: _");
  Check(FileName("dots. . .") == "dots.fzpreset", "trailing dots and spaces dropped");
  Check(FileName("CON") == "CON_.fzpreset" && FileName("lpt3.x") == "lpt3_.x.fzpreset" && FileName("Console") == "Console.fzpreset",
        "a device's name (CON, lpt3.x) gets a _, a longer word does not: " + FileName("CON") + ", " + FileName("lpt3.x"));
  Check(FileName("...") == "(none)" && FileName("   ") == "(none)", "nothing left: no file name");

  // no folder: nothing saved
  app_presets_open(nullptr);
  Check(app_presets_save(L, "x", "{\"mode\":\"Quick Play\"}") == 0, "no folder: a save refused");

  app_presets_open(root.string().c_str());
  app_presets_scan(L), app_presets_scan(Pr);
  Settle();
  Check(app_presets_count(L) == 0 && app_presets_count(Pr) == 0, "an empty store: no presets (the folders not there)");

  // three saved: the list at once, by name; the files after the worker
  const std::string b1 = "{\"mode\":\"Knockout\",\"modeHash\":\"112b\",\"values\":{\"laps\":3},\"rules\":{}}";
  const std::string b2 = "{\"mode\":\"Tick Tally\",\"modeFile\":\"tick-tally.fzmode\",\"modeHash\":\"558b\",\"values\":{\"a\":1}}";
  const std::string b3 = "{\"mode\":\"Quick Play\" ,  \"values\":{ \"z\":2,\"a\":1 }}";   // (its spaces and order kept)
  const uint32_t rev0 = app_presets_rev(L);
  Check(app_presets_save(L, "Friday Knockout", b1.c_str()) == 1, "save 1");
  Check(app_presets_save(L, "  alpha  ", b2.c_str()) == 1, "save 2 (its name trimmed)");
  Check(app_presets_save(L, "Zed/Test", b3.c_str()) == 1, "save 3");
  Check(app_presets_rev(L) != rev0 && app_presets_count(L) == 3, "the list has them at once, rev moved on");
  Check(Join(Names(L)) == "alpha | Friday Knockout | Zed/Test", "by name, any case: " + Join(Names(L)));
  Settle();
  Check(fs::is_regular_file(lobby / "Friday Knockout.fzpreset") && fs::is_regular_file(lobby / "alpha.fzpreset") &&
            fs::is_regular_file(lobby / "Zed_Test.fzpreset"),
        "the three files written (Zed/Test as Zed_Test.fzpreset)");
  Check(Read(lobby / "Zed_Test.fzpreset") == "{\"piconetPreset\":1,\"page\":\"lobby\",\"name\":\"Zed/Test\",\"body\":" + b3 + "}\n",
        "a file's text: " + Read(lobby / "Zed_Test.fzpreset"));
  app_preset_view v{};
  app_presets_get(L, 0, &v);
  Check(std::string(v.mode) == "Tick Tally" && std::string(v.mode_file) == "tick-tally.fzmode" && std::string(v.mode_hash) == "558b",
        "the body's mode, modeFile and modeHash");

  // a scan again: the same list, the bodies byte for byte
  std::vector<std::string> before = Names(L), bodies;
  for (int i = 0; app_presets_get(L, i, &v); ++i)
    bodies.push_back(v.body);
  app_presets_scan(L);
  Settle();
  std::vector<std::string> after_bodies;
  for (int i = 0; app_presets_get(L, i, &v); ++i)
    after_bodies.push_back(v.body);
  Check(Names(L) == before && after_bodies == bodies, "read again: the same names and bodies");
  Check(after_bodies.size() == 3 && after_bodies[2] == b3, "a body kept byte for byte (its spaces and member order)");

  // the case rule: ALPHA is alpha, replaced in its own file under the new spelling
  Check(app_presets_save(L, "ALPHA", b1.c_str()) == 1 && app_presets_count(L) == 3, "ALPHA replaces alpha (3 presets)");
  Settle();
  Check(Join(Names(L)) == "ALPHA | Friday Knockout | Zed/Test" && !fs::exists(lobby / "ALPHA.fzpreset") &&
            Read(lobby / "alpha.fzpreset").find("\"name\":\"ALPHA\"") != std::string::npos,
        "the same file (alpha.fzpreset) holds ALPHA");
  Check(app_presets_save(L, "\xC3\x89t\xC3\xA9", b1.c_str()) == 1 && app_presets_save(L, "\xC3\xA9T\xC3\x89", b2.c_str()) == 1 &&
            IndexOf(L, "\xC3\xA9T\xC3\x89") >= 0 && IndexOf(L, "\xC3\x89t\xC3\xA9") < 0,
        "the case rule beyond ASCII (Ete with accents, two spellings: one preset)");

  // two names made safe alike: two files
  Check(app_presets_save(L, "a/b", b1.c_str()) == 1 && app_presets_save(L, "a_b", b1.c_str()) == 1, "a/b and a_b saved");
  Settle();
  Check(fs::is_regular_file(lobby / "a_b.fzpreset") && fs::is_regular_file(lobby / "a_b (2).fzpreset"), "as a_b and a_b (2)");

  // a delete: exactly that file, the list without it at once
  const int fk = IndexOf(L, "Friday Knockout");
  const int n_before = app_presets_count(L);
  app_presets_remove(L, fk);
  Check(app_presets_count(L) == n_before - 1 && IndexOf(L, "Friday Knockout") < 0, "deleted from the list at once");
  Settle();
  Check(!fs::exists(lobby / "Friday Knockout.fzpreset") && fs::is_regular_file(lobby / "alpha.fzpreset") &&
            fs::is_regular_file(lobby / "Zed_Test.fzpreset"),
        "its file gone, the others kept");

  // bad files skipped, a shared file under its inner name, a file with no name under its stem, one preset a name
  Write(lobby / "broken.fzpreset", "not json");
  Write(lobby / "no-mark.fzpreset", "{\"page\":\"lobby\",\"name\":\"No mark\",\"body\":{}}");
  Write(lobby / "practice-one.fzpreset", "{\"piconetPreset\":1,\"page\":\"practice\",\"name\":\"Wrong page\",\"body\":{}}");
  Write(lobby / "huge.fzpreset", "{\"piconetPreset\":1,\"page\":\"lobby\",\"name\":\"Huge\",\"body\":{\"x\":\"" + std::string(70000, 'x') + "\"}}");
  Write(lobby / "long-body.fzpreset", "{\"piconetPreset\":1,\"page\":\"lobby\",\"name\":\"Long\",\"body\":{\"x\":\"" + std::string(9000, 'x') + "\"}}");
  Write(lobby / "from-a-friend.fzpreset", "{\"piconetPreset\":1,\"page\":\"lobby\",\"name\":\"Shared Night\",\"body\":{\"mode\":\"Crown\"}}");
  Write(lobby / "Stem Only.fzpreset", "{\"piconetPreset\":1,\"page\":\"lobby\",\"body\":{\"mode\":\"Crown\"}}");
  Write(lobby / "zz-copy.fzpreset", "{\"piconetPreset\":1,\"page\":\"lobby\",\"name\":\"shared night\",\"body\":{\"mode\":\"Other\"}}");
  Write(lobby / "notes.txt", "not a preset's name");
  // (picojson has no depth limit: 60000 '[' (under the 64 KB a file may have) overflowed the worker's stack; 1e999
  // ended the program: app_json.h)
  Write(lobby / "deep.fzpreset", "{\"piconetPreset\":1,\"page\":\"lobby\",\"name\":\"Deep\",\"body\":{\"x\":" +
                                     std::string(60000, '['));
  Write(lobby / "infinite.fzpreset", "{\"piconetPreset\":1,\"page\":\"lobby\",\"name\":\"Infinite\",\"body\":{\"x\":1e999}}");
  Write(lobby / "deep-enough.fzpreset", "{\"piconetPreset\":1,\"page\":\"lobby\",\"name\":\"Deep enough\",\"body\":{\"x\":" +
                                            std::string(60, '[') + std::string(60, ']') + "}}");
  fs::create_directories(lobby / "folder.fzpreset");
  app_presets_scan(L);
  Settle();
  Check(IndexOf(L, "Shared Night") >= 0 && IndexOf(L, "shared night") < 0, "a shared file under its inner name, once (the first file keeps it)");
  Check(IndexOf(L, "Stem Only") >= 0, "a file with no inner name under its stem");
  for (const char* bad : {"No mark", "Wrong page", "Huge", "Long", "broken", "notes", "folder", "Deep", "Infinite"})
    Check(IndexOf(L, bad) < 0, std::string("skipped: ") + bad);
  Check(IndexOf(L, "Deep enough") >= 0, "a body nested 62 deep is read");
  Check(app_presets_save(L, "deeper", ("{\"x\":" + std::string(70, '[') + std::string(70, ']') + "}").c_str()) == 0 &&
            app_presets_save(L, "infinite", "{\"x\":-1e999}") == 0,
        "a body nested 71 deep, or with -1e999, refused");
  app_presets_remove(L, IndexOf(L, "Deep enough"));
  Settle();
  Check(Join(Names(L)) == "a/b | a_b | ALPHA | Shared Night | Stem Only | Zed/Test | \xC3\xA9T\xC3\x89", "the list: " + Join(Names(L)));
  Check(!fs::exists(lobby / "alpha.fzpreset.saving") && !fs::exists(lobby / "Zed_Test.fzpreset.saving"),
        "a save is written beside its file and moved over it: nothing left beside");

  // a new file avoids a skipped file's name
  Check(app_presets_save(L, "broken", b1.c_str()) == 1, "a preset named like a skipped file");
  Settle();
  Check(Read(lobby / "broken.fzpreset") == "not json" && fs::is_regular_file(lobby / "broken (2).fzpreset"), "it is broken (2): the other file untouched");

  // names and bodies refused
  Check(app_presets_save(L, "", b1.c_str()) == 0 && app_presets_save(L, "   ", b1.c_str()) == 0, "no name: refused");
  Check(app_presets_save(L, std::string(33, 'n').c_str(), b1.c_str()) == 0 && app_presets_save(L, std::string(32, 'n').c_str(), b1.c_str()) == 1,
        "33 characters refused, 32 taken");
  Check(app_presets_save(L, "tab\there", b1.c_str()) == 0, "a control character: refused");
  Check(app_presets_save(L, "...", b1.c_str()) == 0, "nothing left for a file: refused");
  Check(app_presets_save(L, "x", "[1,2]") == 0 && app_presets_save(L, "x", "{") == 0, "a body that is not one object: refused");
  const std::string big = "{\"x\":\"" + std::string(APP_PRESET_BODY_MAX - 8, 'x') + "\"}";   // (8192 bytes: MENU_PRESET_BODY_MAX)
  Check(big.size() == APP_PRESET_BODY_MAX && app_presets_save(L, "x", big.c_str()) == 0, "a body of 8192 bytes refused");
  const std::string fits = "{\"x\":\"" + std::string(APP_PRESET_BODY_MAX - 9, 'x') + "\"}";
  Check(fits.size() == APP_PRESET_BODY_MAX - 1 && app_presets_save(L, "fits", fits.c_str()) == 1, "a body of 8191 bytes (8192 with its 0) taken");

  // 255 a page
  for (int i = 0; i < APP_PRESETS_MOST; ++i)
    app_presets_save(Pr, ("p" + std::to_string(1000 + i)).c_str(), "{\"mode\":\"Race\"}");
  Check(app_presets_count(Pr) == APP_PRESETS_MOST, "255 presets on Practice");
  Check(app_presets_save(Pr, "one more", "{\"mode\":\"Race\"}") == 0, "the 256th refused (full)");
  Check(app_presets_save(Pr, "P1000", "{\"mode\":\"Race\",\"course\":1}") == 1, "a full page still replaces one by name");
  Settle();
  Write(practice / "zzz.fzpreset", "{\"piconetPreset\":1,\"page\":\"practice\",\"name\":\"zzz\",\"body\":{}}");
  app_presets_scan(Pr);
  Settle();
  Check(app_presets_count(Pr) == APP_PRESETS_MOST && IndexOf(Pr, "zzz") < 0, "256 files: the first 255 by name listed");
  Check(app_presets_count(L) > 0 && IndexOf(L, "zzz") < 0, "the pages apart");

  // the Presets folder moved (Options > Storage, menu_storage.c folders_again): the lists are the new folder's at once,
  // read again there, and the old folder's again when it comes back; the same folder again changes nothing
  const fs::path moved = root.string() + "-moved";
  Write(moved / "Lobby" / "moved.fzpreset", "{\"piconetPreset\":1,\"page\":\"lobby\",\"name\":\"Moved\",\"body\":{\"mode\":\"Crown\"}}");
  const int lobby_count = app_presets_count(L);
  const uint32_t rev_moved = app_presets_rev(L);
  app_presets_open(moved.string().c_str());
  Check(app_presets_count(L) == 0 && app_presets_count(Pr) == 0 && app_presets_rev(L) != rev_moved, "another folder: the lists emptied at once");
  Settle();
  Check(Join(Names(L)) == "Moved" && app_presets_count(Pr) == 0, "read again from the new folder: " + Join(Names(L)));
  Check(app_presets_save(L, "Next", "{\"mode\":\"Race\"}") == 1, "a save goes to the new folder");
  Settle();
  Check(fs::is_regular_file(moved / "Lobby" / "Next.fzpreset") && !fs::exists(lobby / "Next.fzpreset"), "... its file there");
  const uint32_t rev_same = app_presets_rev(L);
  app_presets_open(moved.string().c_str());
  Check(app_presets_rev(L) == rev_same && app_presets_count(L) == 2, "the same folder again: nothing changes");
  app_presets_open(root.string().c_str());
  Settle();
  Check(app_presets_count(L) == lobby_count && app_presets_count(Pr) == APP_PRESETS_MOST, "back: the first folder's lists");

  std::printf("test_presets: %d checks, %d failed (the store in %s)\n", s_checks, s_failed, root.string().c_str());
  return s_failed ? 1 : 0;
}
