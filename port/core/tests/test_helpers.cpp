// Tests of the core's small helpers (src/helpers.h, sha.cpp, files_os.cpp): the hashes against FIPS 180-4's
// published examples, base64 against RFC 4648's section 10, the whole-text number, the strings, a folder's files in
// their order, a file whose flush fails, the log by level.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "harness.h"

#include <filesystem>
#include <limits>

void TestTheHashesPublishedExamples()
{
  // the examples NIST publishes with FIPS 180-4 (one block, two blocks, a million letters) and the empty message
  const std::string abc = "abc";
  const std::string two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  const std::string four = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
  const std::string million(1000000, 'a');
  CHECK(Sha1Hex(abc.data(), abc.size()) == "a9993e364706816aba3e25717850c26c9cd0d89d");
  CHECK(Sha1Hex(two.data(), two.size()) == "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
  CHECK(Sha1Hex(four.data(), four.size()) == "a49b2446a02c645bf419f995b67091253a04a259");
  CHECK(Sha1Hex(million.data(), million.size()) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
  CHECK(Sha1Hex(nullptr, 0) == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
  CHECK(Sha256Hex(abc.data(), abc.size()) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(Sha256Hex(two.data(), two.size()) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  CHECK(Sha256Hex(four.data(), four.size()) == "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");
  CHECK(Sha256Hex(million.data(), million.size()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  CHECK(Sha256Hex(nullptr, 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  // every length around the padding's edges (55, 56 and 64 bytes fill a block differently): each hash a whole digest
  // of hex, and no two lengths alike
  std::vector<std::string> seen;
  for (std::size_t n = 50; n <= 130; ++n)
  {
    const std::string text(n, 'q');
    const std::string one = Sha1Hex(text.data(), n), two_five_six = Sha256Hex(text.data(), n);
    CHECK(one.size() == 40 && two_five_six.size() == 64 &&
          one.find_first_not_of("0123456789abcdef") == std::string::npos &&
          two_five_six.find_first_not_of("0123456789abcdef") == std::string::npos);
    CHECK(std::find(seen.begin(), seen.end(), one) == seen.end());
    seen.push_back(one);
  }
}

void TestBase64AsRfc4648()
{
  // RFC 4648 section 10's test vectors
  const auto bytes = [](const std::string& s) { return std::vector<u8>(s.begin(), s.end()); };
  CHECK(Base64Bytes("") == bytes(""));
  CHECK(Base64Bytes("Zg==") == bytes("f"));
  CHECK(Base64Bytes("Zm8=") == bytes("fo"));
  CHECK(Base64Bytes("Zm9v") == bytes("foo"));
  CHECK(Base64Bytes("Zm9vYg==") == bytes("foob"));
  CHECK(Base64Bytes("Zm9vYmE=") == bytes("fooba"));
  CHECK(Base64Bytes("Zm9vYmFy") == bytes("foobar"));
  // the whole alphabet, in its order: 0..63 as six bits each
  const auto all = Base64Bytes("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/");
  CHECK(all.has_value() && all->size() == 48);
  if (all)
  {
    bool ordered = true;
    for (u32 i = 0; i < 64; ++i)
    {
      const std::size_t bit = 6 * i;
      u32 v = 0;
      for (std::size_t b = 0; b < 6; ++b)
        v = v << 1 | (((*all)[(bit + b) / 8] >> (7 - (bit + b) % 8)) & 1);
      ordered = ordered && v == i;
    }
    CHECK(ordered);
  }
  // what is none: a group cut short, '=' anywhere but the end, three '=', the URL alphabet, spaces and line breaks
  for (const char* none : {"Zg", "Zg=", "Zm9", "Z===", "====", "Zg==Zg==", "Z=g=", "Zm=v", "Zm9-", "Zm9_", "Zm9 ",
                           " Zm9v", "Zm9v\n", "Zm9v\r\nYmFy", "Zm9v YmFy", "Zm9\x80"})
    CHECK(!Base64Bytes(none));
}

void TestAWholeTextNumber()
{
  u32 u = 7;
  CHECK(TryParse("0", &u) && u == 0);
  CHECK(TryParse("4294967295", &u) && u == 4294967295u);
  u = 7;
  CHECK(!TryParse("4294967296", &u) && u == 7);  // out of range: the value is left alone
  CHECK(TryParse("ffffffff", &u, 16) && u == 0xffffffffu);
  CHECK(TryParse("0x1A2b", &u, 16) && u == 0x1a2b && TryParse("0X10", &u, 16) && u == 16);
  CHECK(TryParse("00ff", &u, 16) && u == 0xff && TryParse("010", &u) && u == 10);
  CHECK(!TryParse("100000000", &u, 16));
  u = 7;
  for (const char* none : {"", " 1", "1 ", "+1", "-1", "1x", "0x10", "1.0", "1e3", "\t2", "١"})
    CHECK(!TryParse(none, &u));
  for (const char* none : {"", "0x", "0X", "x10", "-1", "0x-1", "+ff", "fg", "0x 1", "ff\n"})
    CHECK(!TryParse(none, &u, 16));
  CHECK(u == 7);
  u8 small = 0;
  CHECK(TryParse("255", &small) && small == 255 && !TryParse("256", &small));
  u16 port = 0;
  CHECK(TryParse("65535", &port) && port == 65535 && !TryParse("65536", &port));
  u64 big = 0;
  CHECK(TryParse("18446744073709551615", &big) && big == std::numeric_limits<u64>::max());
  CHECK(TryParse("0xFFFFFFFFFFFFFFFF", &big, 16) && big == std::numeric_limits<u64>::max());
  CHECK(!TryParse("18446744073709551616", &big) && !TryParse("10000000000000000", &big, 16));
  int s = 0;
  CHECK(TryParse("-2147483648", &s) && s == std::numeric_limits<int>::min());
  CHECK(!TryParse("2147483648", &s) && !TryParse("--1", &s) && !TryParse("-", &s));
  // a string_view that is a piece of a longer text: only its own characters count
  const std::string_view piece = std::string_view("123456").substr(1, 3);
  CHECK(TryParse(piece, &u) && u == 234);
}

void TestTheStringHelpers()
{
  using V = std::vector<std::string>;
  CHECK(SplitString("", ',') == V{""});
  CHECK(SplitString(",", ',') == (V{"", ""}));
  CHECK(SplitString("a", ',') == V{"a"});
  CHECK(SplitString("a,b,,c,", ',') == (V{"a", "b", "", "c", ""}));
  CHECK(SplitString("one\ttwo", '\t') == (V{"one", "two"}));
  CHECK(StripWhitespace("") == "" && StripWhitespace(" \t\r\n\v\f") == "");
  CHECK(StripWhitespace("  a b \r\n") == "a b" && StripWhitespace("x") == "x" && StripWhitespace("\tx y\t") == "x y");
  static_assert(Swap32(0x11223344u) == 0x44332211u && Swap32(0) == 0 && Swap32(0xFF000000u) == 0xFFu);
  CHECK(Swap32(Swap32(0xDEADBEEFu)) == 0xDEADBEEFu);
}

void TestTheFileHelpers()
{
  const std::string dir = Temp();
  // a folder's files by their ending, letters without case, in the order of their bytes; folders left out
  for (const char* name : {"b.rep", "A.REP", "a.rep", "Z.Rep", "c.txt", "rep", "x.rep.txt", "\xC3\xA9t\xC3\xA9.rep"})
    WriteText(dir + "/" + name, "1");
  std::filesystem::create_directory(dir + "/d.rep");
  CHECK(FolderFiles(dir, ".rep") == (std::vector<std::string>{"A.REP", "Z.Rep", "a.rep", "b.rep", "\xC3\xA9t\xC3\xA9.rep"}));
  CHECK(FolderFiles(dir, ".REP").size() == 5 && FolderFiles(dir, "").size() == 8);
  CHECK(FolderFiles(dir + "/none", ".rep").empty());
  // a file by a UTF-8 path: written, its size, read back whole, read past its end refused
  const std::string path = dir + "/\xC3\xA9t\xC3\xA9.rep";
  {
    File f(path, "wb");
    CHECK(f.IsOpen() && f.WriteBytes("hello", 5) && f.Flush() && f.GetSize() == 5 && f.WriteBytes("!", 1));
    CHECK(f.Close() && !f.IsOpen() && f.Close());  // (closing a closed file is no failure)
  }
  {
    File f;
    CHECK(!f.IsOpen() && f.GetSize() == 0 && !f.ReadBytes(nullptr, 1) && !f.WriteBytes("x", 1) && !f.Flush());
    CHECK(f.Open(path, "rb") && f.GetSize() == 6);
    char got[6] = {};
    CHECK(f.ReadBytes(got, 2) && f.GetSize() == 6 && f.ReadBytes(got + 2, 4) && std::string(got, 6) == "hello!");
    CHECK(!f.ReadBytes(got, 1));
  }
  std::vector<u8> bytes;
  std::string text;
  CHECK(ReadFileToBytes(path, bytes) && bytes.size() == 6 && ReadFileToString(path, text) && text == "hello!");
  CHECK(!ReadFileToString(dir + "/none", text) && !File(dir + "/none", "rb").IsOpen());
  WriteText(dir + "/empty", "");
  CHECK(ReadFileToString(dir + "/empty", text) && text.empty());
  // a rename over a file already there; a quiet removal of what is and is not there
  WriteText(dir + "/new", "new");
  CHECK(IsFile(dir + "/new") && MoveOver(dir + "/new", path) && !IsFile(dir + "/new"));
  CHECK(ReadFileToString(path, text) && text == "new");
  CHECK(!MoveOver(dir + "/none", path) && !IsFile(dir + "/d.rep"));
  RemoveQuietly(path);
  RemoveQuietly(dir + "/none");
  CHECK(!IsFile(path));
}

void TestAFailedFlushIsReported()
{
  // /dev/full takes the bytes into the file's buffer and refuses them at the flush (ENOSPC): Close says so
  if (!std::filesystem::exists("/dev/full"))
  {
    std::printf("  (no /dev/full here: the failed flush is not tested)\n");
    return;
  }
  {
    File f("/dev/full", "wb");
    CHECK(f.IsOpen() && f.WriteBytes("x", 1));
    CHECK(!f.Close() && !f.IsOpen());
  }
  {
    File f("/dev/full", "wb");
    CHECK(f.WriteBytes("x", 1) && !f.Flush());
  }
}

void TestTheLogByLevel()
{
  static TestHost host;  // (stays the core's host after this test: the core keeps a pointer to it)
  Init(host, Options{});
  Notice("a notice {} {:04x}", 1, 0xab);
  Warn("a warning {}", std::string("w"));
  Error("an error");
  CHECK(host.notices.find("a notice 1 00ab\n") != std::string::npos);
  CHECK(host.log.find("a warning w\nan error\n") != std::string::npos);
}
