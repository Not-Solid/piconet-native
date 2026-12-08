// test_emblem_files.cpp: the emblems' disk cache (emblem_files.cpp): one file of slots. A picture kept is found again
// by a new start; a damaged slot is dropped (never handed out) and asked again; a full cache lets go the slot used
// longest ago; the one-file-a-picture cache of before is taken in, each file checked by its hash, and only the files
// taken are removed. The hash here is a stand-in (64 hex digits of FNV-1a), as the cache takes any.
//   test_emblem_files FOLDER    (a folder of its own: made, and its contents left for a look)
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

#include "emblem_files.h"

namespace fs = std::filesystem;
using fzgx::net::EmblemBytes;
using fzgx::net::EmblemFiles;

namespace
{
int bad = 0;
#define CHECK(c)                                                    \
  do                                                                \
  {                                                                 \
    if (!(c))                                                       \
      std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c), ++bad; \
  } while (0)

std::string Hash(const std::uint8_t* d, std::size_t n)
{
  std::uint64_t h = 1469598103934665603ull;
  for (std::size_t i = 0; i < n; ++i)
    h = (h ^ d[i]) * 1099511628211ull;
  char s[17];
  std::snprintf(s, sizeof s, "%016llx", static_cast<unsigned long long>(h));
  return std::string(s) + s + s + s;
}
EmblemBytes Pic(int k)
{
  EmblemBytes p;
  for (std::size_t i = 0; i < p.size(); ++i)
    p[i] = static_cast<std::uint8_t>(i * 7 + k * 13);
  for (int i = 0; i < 4; ++i)   // (each k its own picture)
    p[i] = static_cast<std::uint8_t>(k >> (8 * i));
  return p;
}
std::string NameOf(const EmblemBytes& p) { return Hash(p.data(), p.size()); }

// the reads asked, answered (the worker's time: 5 s at most)
std::vector<EmblemFiles::Got> Ask(EmblemFiles& f, const std::vector<std::string>& names)
{
  for (const auto& n : names)
    f.Want(n);
  std::vector<EmblemFiles::Got> got;
  for (int i = 0; i < 500 && got.size() < names.size(); ++i)
  {
    for (auto& g : f.Take())
      got.push_back(std::move(g));
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return got;
}
bool Found(EmblemFiles& f, const EmblemBytes& p)
{
  const auto got = Ask(f, {NameOf(p)});
  return got.size() == 1 && got[0].found && got[0].pic == p;
}
std::string Said(EmblemFiles& f)
{
  std::string s;
  for (const auto& l : f.TakeSaid())
    s += l + "\n";
  return s;
}
// the worker's writes done: a read after them answers in order
void Settle(EmblemFiles& f) { Ask(f, {std::string(64, '0')}); }
}  // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
    return 2;
  const fs::path root = fs::path(argv[1]);
  std::error_code e;
  fs::remove_all(root / "a", e), fs::remove_all(root / "b", e), fs::remove_all(root / "c", e);
  const std::string a = (root / "a").string(), b = (root / "b").string(), c = (root / "c").string();

  // kept, found by the next start; nothing found that was never kept
  {
    EmblemFiles f(a, "", Hash);
    f.Put(NameOf(Pic(1)), Pic(1));
    f.Put(NameOf(Pic(2)), Pic(2));
    Settle(f);
    CHECK(Found(f, Pic(1)));
  }
  {
    EmblemFiles f(a, "", Hash);
    CHECK(Found(f, Pic(1)) && Found(f, Pic(2)));
    const auto none = Ask(f, {NameOf(Pic(3))});
    CHECK(none.size() == 1 && !none[0].found);
    CHECK(Said(f).find("emblem cache: 2 pictures in ") != std::string::npos);
  }
  CHECK(fs::exists(fs::path(a) / "emblems.slots"));
  // a damaged slot (Pic(1)'s, the first slot taken): dropped at its read, never handed out; the others stand
  {
    std::FILE* raw = std::fopen((fs::path(a) / "emblems.slots").string().c_str(), "r+b");
    CHECK(raw != nullptr);
    if (raw)
    {
      std::fseek(raw, 65536 + 100, SEEK_SET);
      std::fputc(0x5A, raw), std::fputc(0xA5, raw);
      std::fclose(raw);
    }
    EmblemFiles f(a, "", Hash);
    const auto got = Ask(f, {NameOf(Pic(1))});
    CHECK(got.size() == 1 && !got[0].found);
    CHECK(Said(f).find(" dropped (its slot's bytes are not its name's)") != std::string::npos);
    CHECK(Found(f, Pic(2)));
    f.Put(NameOf(Pic(1)), Pic(1));   // (asked of the server again, kept again)
    Settle(f);
    CHECK(Found(f, Pic(1)));
  }
  {
    EmblemFiles f(a, "", Hash);
    CHECK(Found(f, Pic(1)) && Found(f, Pic(2)));
  }
  // full: the slot used longest ago goes (a read touches its use)
  {
    EmblemFiles f(b, "", Hash);
    for (int k = 0; k < static_cast<int>(EmblemFiles::kMostFiles); ++k)
      f.Put(NameOf(Pic(100 + k)), Pic(100 + k));
    Settle(f);
    CHECK(Found(f, Pic(100)));   // (the first kept, used now)
    f.Put(NameOf(Pic(99)), Pic(99));
    Settle(f);
    CHECK(Found(f, Pic(99)) && Found(f, Pic(100)));
    const auto gone = Ask(f, {NameOf(Pic(101))});
    CHECK(gone.size() == 1 && !gone[0].found);
    CHECK(Found(f, Pic(102)));
  }
  CHECK(fs::file_size(fs::path(b) / "emblems.slots", e) == 65536 + EmblemFiles::kMostFiles * 8192);
  // the files of before: taken in, checked by their hash; only those taken are removed
  {
    fs::create_directories(c, e);
    auto put = [&](const std::string& file, const EmblemBytes& p) {
      std::FILE* o = std::fopen((fs::path(c) / file).string().c_str(), "wb");
      std::fwrite(p.data(), 1, p.size(), o);
      std::fclose(o);
    };
    put(NameOf(Pic(7)) + ".rgb5a3", Pic(7));
    put(NameOf(Pic(8)) + ".rgb5a3", Pic(8));
    put(NameOf(Pic(9)) + ".rgb5a3", Pic(10));   // (its bytes are not its name's)
    put("notes.txt", Pic(11));
    {
      EmblemFiles f(c, "", Hash);
      CHECK(Found(f, Pic(7)) && Found(f, Pic(8)));
      const auto no = Ask(f, {NameOf(Pic(9))});
      CHECK(no.size() == 1 && !no[0].found);
      CHECK(Said(f).find("the files of before taken in: 2 moved into the cache file and removed, 1 not taken") !=
            std::string::npos);
    }
    CHECK(!fs::exists(fs::path(c) / (NameOf(Pic(7)) + ".rgb5a3")) && !fs::exists(fs::path(c) / (NameOf(Pic(8)) + ".rgb5a3")));
    CHECK(fs::exists(fs::path(c) / (NameOf(Pic(9)) + ".rgb5a3")) && fs::exists(fs::path(c) / "notes.txt"));
    EmblemFiles f(c, "", Hash);   // (once: nothing of before the second time)
    CHECK(Found(f, Pic(7)));
    CHECK(Said(f).find("taken in: 0 moved into the cache file and removed, 1 not taken") != std::string::npos);
  }
  // a file that is not the cache's layout is made anew
  {
    std::FILE* o = std::fopen((fs::path(a) / "emblems.slots").string().c_str(), "wb");
    std::fputs("not a cache", o);
    std::fclose(o);
    EmblemFiles f(a, "", Hash);
    const auto got = Ask(f, {NameOf(Pic(2))});
    CHECK(got.size() == 1 && !got[0].found);
    CHECK(Said(f).find("made anew (it was not this layout)") != std::string::npos);
    f.Put(NameOf(Pic(2)), Pic(2));
    Settle(f);
    CHECK(Found(f, Pic(2)));
  }
  std::printf("emblem files: %s\n", bad ? "FAILED" : "all checks passed");
  return bad ? 1 : 0;
}
