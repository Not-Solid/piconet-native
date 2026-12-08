// harness.h: the mod library's tests' own small harness (tests/run.sh): TEST(name) { CHECK(...); }, a temporary
// folder per test, a disc in memory, and the helpers the launcher's tests shared (MadeUpCarData, the listings).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <type_traits>
#include <sstream>
#include <string>
#include <vector>

#include "mods/mods.h"

namespace test
{
namespace fs = std::filesystem;
using mods::Bytes;

struct Case
{
  const char* name;
  void (*run)();
};
inline std::vector<Case>& Cases()
{
  static std::vector<Case> cases;
  return cases;
}
struct Register
{
  Register(const char* name, void (*run)()) { Cases().push_back({name, run}); }
};
inline int& Failures()
{
  static int failures = 0;
  return failures;
}
struct Skip
{
  std::string why;
};

#define TEST(name)                                                                                                         \
  static void name();                                                                                                      \
  static ::test::Register register_##name(#name, name);                                                                    \
  static void name()

#define CHECK(cond)                                                                                                        \
  do                                                                                                                       \
  {                                                                                                                        \
    if (!(cond))                                                                                                           \
    {                                                                                                                      \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                         \
      ++::test::Failures();                                                                                                \
    }                                                                                                                      \
  } while (0)

#define CHECK_EQ(a, b)                                                                                                     \
  do                                                                                                                       \
  {                                                                                                                        \
    const auto check_a_ = (a);                                                                                            \
    const auto check_b_ = (b);                                                                                            \
    if (!(check_a_ == check_b_))                                                                                           \
    {                                                                                                                      \
      std::printf("  FAIL %s:%d: %s == %s\n    got:  %s\n    want: %s\n", __FILE__, __LINE__, #a, #b,                     \
                  ::test::Show(check_a_).c_str(), ::test::Show(check_b_).c_str());                                         \
      ++::test::Failures();                                                                                                \
    }                                                                                                                      \
  } while (0)

#define REQUIRE(cond)                                                                                                      \
  do                                                                                                                       \
  {                                                                                                                        \
    if (!(cond))                                                                                                           \
    {                                                                                                                      \
      std::printf("  FAIL %s:%d: %s (stops the test)\n", __FILE__, __LINE__, #cond);                                       \
      ++::test::Failures();                                                                                                \
      return;                                                                                                              \
    }                                                                                                                      \
  } while (0)

template <typename T>
std::string Show(const std::optional<T>& v);
template <typename T>
std::string Show(const std::vector<T>& v);
template <typename T>
std::string Show(const std::set<T>& v);
template <typename A, typename B>
std::string Show(const std::pair<A, B>& p);
inline std::string Show(const mods::ModPart& p)
{
  return "part " + p.path;
}
inline std::string Show(const mods::ModProgress& p)
{
  return std::to_string(p.done) + "/" + std::to_string(p.total);
}
inline std::string Show(const std::string& s)
{
  return "\"" + s + "\"";
}
inline std::string Show(const char* s)
{
  return Show(std::string(s));
}
inline std::string Show(bool b)
{
  return b ? "true" : "false";
}
template <typename T>
std::string Show(const T& v)
  requires std::is_arithmetic_v<T>
{
  return std::to_string(v);
}
inline std::string Show(mods::ModTick t)
{
  return t == mods::ModTick::On ? "On" : t == mods::ModTick::Some ? "Some" : "Off";
}
inline std::string Show(mods::ModFileClass k)
{
  return std::string(mods::ClassWord(k));
}
inline std::string Show(const mods::ModVerdict& v)
{
  return std::string("{") + (v.online ? "online" : "offline") + ", " + (v.why ? *v.why : "null") + "}";
}
inline std::string Show(const Bytes& b)
{
  std::string s = "[";
  for (std::size_t i = 0; i < b.size() && i < 16; ++i)
    s += (i ? " " : "") + std::to_string(b[i]);
  return s + (b.size() > 16 ? " ...]" : "]");
}
template <typename T>
std::string Show(const std::optional<T>& v)
{
  return v ? Show(*v) : "null";
}
template <typename T>
std::string Show(const std::vector<T>& v)
{
  std::string s = "[";
  for (std::size_t i = 0; i < v.size(); ++i)
    s += (i ? ", " : "") + Show(v[i]);
  return s + "]";
}
template <typename T>
std::string Show(const std::set<T>& v)
{
  return Show(std::vector<T>(v.begin(), v.end()));
}
template <typename A, typename B>
std::string Show(const std::pair<A, B>& p)
{
  return "(" + Show(p.first) + ", " + Show(p.second) + ")";
}

using Strings = std::vector<std::string>;

// A folder of the test's own, removed when it ends.
struct TempDir
{
  fs::path path;
  TempDir()
  {
    static int n = 0;
    const char* root = std::getenv("MODS_TEST_TMP");
    path = fs::path(root ? root : fs::temp_directory_path().string()) / ("mods-test-" + std::to_string(++n));
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~TempDir()
  {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
  std::string operator/(const std::string& p) const { return (path / p).string(); }
};

inline void WriteFile(const fs::path& file, const Bytes& bytes)
{
  fs::create_directories(file.parent_path());
  std::ofstream out(file, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
inline void WriteText(const fs::path& file, const std::string& text)
{
  WriteFile(file, Bytes(text.begin(), text.end()));
}
inline Bytes ReadFile(const std::string& file)
{
  std::ifstream in(file, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
inline std::string ReadText(const std::string& file)
{
  const Bytes b = ReadFile(file);
  return std::string(b.begin(), b.end());
}
inline Bytes B(std::string_view s)
{
  return Bytes(s.begin(), s.end());
}

// A disc in memory: files under files/ by path.
struct MemoryDisc : mods::Disc
{
  std::map<std::string, Bytes> files;
  std::vector<std::string> Paths() const override
  {
    std::vector<std::string> p;
    for (const auto& [k, v] : files)
      p.push_back(k);
    return p;
  }
  std::optional<Bytes> Read(const std::string& path) const override
  {
    const auto it = files.find(path);
    return it == files.end() ? std::nullopt : std::optional<Bytes>(it->second);
  }
};

// A disc's files/ as a folder (the real mods' test).
struct FolderDisc : mods::Disc
{
  fs::path root;
  std::vector<std::string> Paths() const override
  {
    std::vector<std::string> p;
    for (const auto& e : fs::recursive_directory_iterator(root))
      if (e.is_regular_file())
        p.push_back(e.path().lexically_relative(root).generic_string());
    return p;
  }
  std::optional<Bytes> Read(const std::string& path) const override
  {
    std::error_code ec;
    if (!fs::is_regular_file(root / path, ec))
      return std::nullopt;
    return ReadFile((root / path).string());
  }
};

// The tests' data folder (tests/, and the listings unpacked by run.sh into MODS_TEST_LISTINGS)
inline std::string Listings()
{
  const char* d = std::getenv("MODS_TEST_LISTINGS");
  return d ? d : "tests/ModListings";
}

// ModTreeTests.Listing: each file's size and path in a real mod's archive
inline std::vector<mods::ModEntry> Listing(const std::string& file)
{
  std::ifstream in(Listings() + "/" + file);
  std::vector<mods::ModEntry> entries;
  std::string line;
  while (std::getline(in, line) && !line.empty())
  {
    const auto tab = line.find('\t');
    entries.push_back({line.substr(tab + 1), std::stoll(line.substr(0, tab))});
  }
  return entries;
}

// ModTreeTests.Disc: the top folders and files of the disc's files/ (GFZE01), one made-up file in each folder
inline mods::DiscFiles TreeDisc()
{
  const char* folders[] = {"bg", "bmp_e", "cam", "chara", "dlg", "emblem", "enemy_line", "font", "game", "init", "jpeg",
                           "lip", "memcard", "motion", "movie", "snd", "staff_ghost", "stage", "story_ghost", "test_model",
                           "vehicle", "vehicle_parts"};
  const char* files[] = {"fze.car_colchg.rel", "fze.customize.rel", "fze.sample.rel", "fze.sel.rel", "fze.str", "opening.bnr"};
  std::vector<std::string> paths;
  for (const char* f : folders)
    paths.push_back(std::string(f) + "/x.bin");
  for (const char* f : files)
    paths.push_back(f);
  paths.push_back("movie/story00.txt");
  paths.push_back("movie/story00e.txt");
  return mods::DiscFiles(paths);
}

// MadeUpCarData: a made-up car data file in the shape of the game's
namespace car
{
constexpr int Length = 0x549A;
inline std::uint32_t Bits(float f)
{
  std::uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}
inline std::uint32_t BlockAt(int block)
{
  return block < 41 ? block * 0xB4 : 0x1F04 + (block - 41) * 0xB4;
}
inline std::uint32_t Word(int block, int at)
{
  if (at == 0x48)
    return (static_cast<std::uint32_t>(block % 200) << 24) | (static_cast<std::uint32_t>(block % 4) << 16);
  if (at == 0x04)
    return Bits(1000.0f + block);
  if (at == 0x34)
    return Bits(10 + block / 8.0f);
  return Bits(0.02f + static_cast<float>(block * 44 + at / 4) / 100000.0f);
}
inline Bytes File(const std::function<std::optional<std::uint32_t>(int, int)>& change = {},
                  const std::string& names = std::string("RAINBOW\0MADE UP\0", 16))
{
  Bytes data(Length);
  for (int block = 0; block < 116; ++block)
    for (int at = 4; at < 0xB4; at += 4)
    {
      const std::uint32_t word = (change ? change(block, at) : std::nullopt).value_or(Word(block, at));
      std::uint8_t* p = data.data() + BlockAt(block) + at;
      if (at == 0x48)
        p[0] = word >> 24, p[1] = word >> 16, p[2] = word >> 8, p[3] = word;
      else
        p[0] = word, p[1] = word >> 8, p[2] = word >> 16, p[3] = word >> 24;
    }
  std::memcpy(data.data() + 0x1CE0, names.data(), names.size());
  const std::string parts("PART A\0PART B\0", 14);
  std::memcpy(data.data() + 0x53C0, parts.data(), parts.size());
  return data;
}
struct Change
{
  int block, at;
  std::uint32_t bits;
};
inline Bytes With(const std::vector<Change>& changes)
{
  return File([&](int block, int at) -> std::optional<std::uint32_t> {
    for (const auto& c : changes)
      if (c.block == block && c.at == at)
        return c.bits;
    return std::nullopt;
  });
}
}  // namespace car

inline void PutBe32(Bytes& d, std::size_t at, std::uint32_t v)
{
  d[at] = v >> 24, d[at + 1] = v >> 16, d[at + 2] = v >> 8, d[at + 3] = v;
}
inline void PutBeF(Bytes& d, std::size_t at, float f)
{
  PutBe32(d, at, car::Bits(f));
}
inline void PutLe32(Bytes& d, std::size_t at, std::uint32_t v)
{
  d[at] = v, d[at + 1] = v >> 8, d[at + 2] = v >> 16, d[at + 3] = v >> 24;
}

// ModGuardTests.Course: a made-up course file the stage editor's reader takes: the header (0xE8), the fog at 0x100,
// one fog curve's two keys at 0x150, and data after it that stands for the course.
inline Bytes Course()
{
  Bytes d(0x400);
  PutBe32(d, 0x20, 0xE8);
  PutBe32(d, 0x24, 0xFC);
  PutBeF(d, 0xFC, -10);
  PutBe32(d, 0x80, 0x120);
  PutBe32(d, 0x84, 0x100);
  PutBe32(d, 0x90, 0x1A0);
  PutBeF(d, 0x1A0, 3000);
  PutBe32(d, 0x100, 0x04000000);
  PutBeF(d, 0x104, 300);
  PutBeF(d, 0x108, 3500);
  PutBeF(d, 0x10C, 1);
  PutBeF(d, 0x110, 1);
  PutBeF(d, 0x114, 0.92f);
  PutBe32(d, 0x120, 2);
  PutBe32(d, 0x124, 0x150);
  PutBeF(d, 0x158, 1);
  PutBeF(d, 0x16C, 2);
  for (std::size_t i = 0x200; i < d.size(); ++i)
    d[i] = static_cast<std::uint8_t>(i * 7);
  return d;
}

// The SHA-256 a test needs (the library's own, through its store names)
std::string Sha(const Bytes& b);
}  // namespace test
