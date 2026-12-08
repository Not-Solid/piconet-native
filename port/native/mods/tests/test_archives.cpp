// test_archives.cpp: the zip and 7z readers (src/archive_zip.cpp, src/archive_7z.cpp) on archives made here and on
// the owner's real mods. run-archives.sh builds and runs it (Linux; liblzma's encoders make the 7z cases).
//   test_archives made WORK       made-up and hostile cases; WORK holds run-archives.sh's Python-made zips
//   test_archives zip ARCHIVE     a real zip: every entry unpacked (so every CRC checked), a sample against `unzip -p`
//   test_archives 7z ARCHIVE DIR  a real 7z: every entry against the files it was unpacked to earlier under DIR
//   test_archives bigmake FILE    a 7z with one 384 MiB solid block; bigread FILE last|all reads it (peak memory)
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "archive_raw.h"

#include <sys/resource.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <lzma.h>

using mods::raw::Entry;
using Bytes = std::vector<std::uint8_t>;
namespace fs = std::filesystem;

namespace
{
int failures = 0, checks = 0;

#define CHECK(cond, ...)                              \
  do                                                  \
  {                                                   \
    checks++;                                         \
    if (!(cond))                                      \
    {                                                 \
      failures++;                                     \
      std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      std::printf(__VA_ARGS__);                       \
      std::printf("\n");                              \
    }                                                 \
  } while (0)

Bytes ReadFile(const std::string& path)
{
  std::ifstream f(path, std::ios::binary);
  return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void WriteFile(const std::string& path, const Bytes& b)
{
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}

Bytes Of(const std::string& s) { return Bytes(s.begin(), s.end()); }

void Put16(Bytes* b, std::uint32_t v)
{
  b->push_back(v & 0xFF);
  b->push_back(v >> 8 & 0xFF);
}
void Put32(Bytes* b, std::uint32_t v)
{
  Put16(b, v & 0xFFFF);
  Put16(b, v >> 16);
}
void Put64(Bytes* b, std::uint64_t v)
{
  Put32(b, static_cast<std::uint32_t>(v));
  Put32(b, static_cast<std::uint32_t>(v >> 32));
}
void Set32(Bytes* b, size_t at, std::uint32_t v)
{
  for (int i = 0; i < 4; i++)
    (*b)[at + i] = v >> (8 * i) & 0xFF;
}
void Set64(Bytes* b, size_t at, std::uint64_t v)
{
  Set32(b, at, static_cast<std::uint32_t>(v));
  Set32(b, at + 4, static_cast<std::uint32_t>(v >> 32));
}

Bytes Random(size_t n, unsigned seed)
{
  std::mt19937 g(seed);
  Bytes b(n);
  for (auto& v : b)
    v = static_cast<std::uint8_t>(g());
  return b;
}

// something compressible that looks like x86 code (E8 calls), so BCJ has work to do
Bytes CodeLike(size_t n, unsigned seed)
{
  std::mt19937 g(seed);
  Bytes b;
  while (b.size() < n)
  {
    if (g() % 4 == 0)
    {
      b.push_back(0xE8);
      Put32(&b, g() % 4096);
    }
    else
      b.push_back(static_cast<std::uint8_t>("mov eax, ebx; ret"[g() % 17]));
  }
  b.resize(n);
  return b;
}

// --- the readers through one interface -------------------------------------------------------------------------------
struct Result
{
  bool ok = false;
  std::string why;
  std::vector<Entry> entries;
  std::vector<std::pair<Entry, Bytes>> taken;
};

bool IsZipPath(const std::string& p) { return p.size() > 4 && p.compare(p.size() - 4, 4, ".zip") == 0; }

Result List(const std::string& path)
{
  Result r;
  r.ok = IsZipPath(path) ? mods::raw::ZipList(path, &r.entries, &r.why) : mods::raw::SevenZList(path, &r.entries, &r.why);
  return r;
}

Result Each(const std::string& path, std::uint64_t largest = 512u << 20, std::function<bool(const Entry&)> wanted = nullptr,
            std::function<bool()> cancelled = nullptr)
{
  Result r;
  if (!wanted)
    wanted = [](const Entry&) { return true; };
  auto take = [&](const Entry& e, Bytes&& b) { r.taken.emplace_back(e, std::move(b)); };
  r.ok = IsZipPath(path) ? mods::raw::ZipEach(path, largest, wanted, take, cancelled, &r.why)
                         : mods::raw::SevenZEach(path, largest, wanted, take, cancelled, &r.why);
  return r;
}

// --- a zip written by hand (stored entries), with the knobs the hostile cases need ---------------------------------
struct ZipItem
{
  std::string name;  // the stored bytes
  Bytes data;
  std::uint16_t flags = 0, method = 0;
  bool descriptor = false;      // sizes and CRC after the data (flag bit 3), zeros in the local header
  bool zip64 = false;           // sizes and offset only in the zip64 extra
  std::int64_t crc = -1;        // a CRC to claim instead of the real one
  std::uint64_t claimed = 0;    // an unpacked size to claim instead of the real one (0: the real one)
  Bytes extra;                  // more central extra fields
};

Bytes MakeZip(const std::vector<ZipItem>& items, bool zip64_end = false, const std::string& comment = "")
{
  Bytes z, cd;
  for (const auto& it : items)
  {
    const std::uint32_t crc = it.crc >= 0 ? static_cast<std::uint32_t>(it.crc) : lzma_crc32(it.data.data(), it.data.size(), 0);
    const std::uint64_t usize = it.claimed ? it.claimed : it.data.size(), csize = it.data.size(), at = z.size();
    const std::uint16_t flags = it.flags | (it.descriptor ? 8 : 0);
    Put32(&z, 0x04034b50);
    Put16(&z, 45);
    Put16(&z, flags);
    Put16(&z, it.method);
    Put32(&z, 0);
    Put32(&z, it.descriptor ? 0 : crc);
    Put32(&z, it.descriptor ? 0 : (it.zip64 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(csize)));
    Put32(&z, it.descriptor ? 0 : (it.zip64 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(usize)));
    Put16(&z, static_cast<std::uint32_t>(it.name.size()));
    Put16(&z, 0);
    z.insert(z.end(), it.name.begin(), it.name.end());
    z.insert(z.end(), it.data.begin(), it.data.end());
    if (it.descriptor)
    {
      Put32(&z, 0x08074b50);
      Put32(&z, crc);
      Put32(&z, static_cast<std::uint32_t>(csize));
      Put32(&z, static_cast<std::uint32_t>(usize));
    }
    Bytes extra;
    if (it.zip64)
    {
      Put16(&extra, 0x0001);
      Put16(&extra, 24);
      Put64(&extra, usize);
      Put64(&extra, csize);
      Put64(&extra, at);
    }
    extra.insert(extra.end(), it.extra.begin(), it.extra.end());
    Put32(&cd, 0x02014b50);
    Put16(&cd, 45);
    Put16(&cd, 45);
    Put16(&cd, flags);
    Put16(&cd, it.method);
    Put32(&cd, 0);
    Put32(&cd, crc);
    Put32(&cd, it.zip64 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(csize));
    Put32(&cd, it.zip64 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(usize));
    Put16(&cd, static_cast<std::uint32_t>(it.name.size()));
    Put16(&cd, static_cast<std::uint32_t>(extra.size()));
    Put16(&cd, 0);
    Put16(&cd, 0);
    Put16(&cd, 0);
    Put32(&cd, 0);
    Put32(&cd, it.zip64 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(at));
    cd.insert(cd.end(), it.name.begin(), it.name.end());
    cd.insert(cd.end(), extra.begin(), extra.end());
  }
  const std::uint64_t cd_at = z.size();
  z.insert(z.end(), cd.begin(), cd.end());
  if (zip64_end)
  {
    const std::uint64_t rec = z.size();
    Put32(&z, 0x06064b50);
    Put64(&z, 44);
    Put16(&z, 45);
    Put16(&z, 45);
    Put32(&z, 0);
    Put32(&z, 0);
    Put64(&z, items.size());
    Put64(&z, items.size());
    Put64(&z, cd.size());
    Put64(&z, cd_at);
    Put32(&z, 0x07064b50);
    Put32(&z, 0);
    Put64(&z, rec);
    Put32(&z, 1);
  }
  Put32(&z, 0x06054b50);
  Put16(&z, 0);
  Put16(&z, 0);
  Put16(&z, zip64_end ? 0xFFFF : static_cast<std::uint32_t>(items.size()));
  Put16(&z, zip64_end ? 0xFFFF : static_cast<std::uint32_t>(items.size()));
  Put32(&z, zip64_end ? 0xFFFFFFFFu : static_cast<std::uint32_t>(cd.size()));
  Put32(&z, zip64_end ? 0xFFFFFFFFu : static_cast<std::uint32_t>(cd_at));
  Put16(&z, static_cast<std::uint32_t>(comment.size()));
  z.insert(z.end(), comment.begin(), comment.end());
  return z;
}

// --- a 7z written by hand over liblzma's encoders --------------------------------------------------------------------
enum class Method
{
  Copy,
  Lzma,        // LZMA with an end mark (liblzma's raw encoder)
  LzmaNoMark,  // LZMA without one, as 7-Zip writes it (LZMA1EXT with the size known)
  Lzma2
};
enum class Filter
{
  None,
  X86,
  Delta
};

struct SevenItem
{
  std::string name;  // UTF-8
  Bytes data;
  bool directory = false;
};

struct SevenOptions
{
  Method method = Method::Lzma2;
  Filter filter = Filter::None;
  bool solid = true;
  bool encoded_header = false;
  std::uint64_t coder_override = 0;  // a coder id to write in place of the innermost one (an unsupported method)
};

void PutNum(Bytes* b, std::uint64_t v)
{
  // the plain 9-byte form is always valid; short forms for small numbers
  if (v < 0x80)
    b->push_back(static_cast<std::uint8_t>(v));
  else if (v < 0x4000)
  {
    b->push_back(static_cast<std::uint8_t>(0x80 | v >> 8));
    b->push_back(static_cast<std::uint8_t>(v));
  }
  else
  {
    b->push_back(0xFF);
    Put64(b, v);
  }
}

void PutBits(Bytes* b, const std::vector<bool>& bits)
{
  Bytes v((bits.size() + 7) / 8);
  for (size_t i = 0; i < bits.size(); i++)
    if (bits[i])
      v[i / 8] |= 0x80 >> (i % 8);
  b->insert(b->end(), v.begin(), v.end());
}

Bytes Encode(const Bytes& data, Method m, Filter f, Bytes* inner_props, Bytes* filter_props)
{
  if (m == Method::Copy && f == Filter::None)
    return data;
  lzma_options_lzma lz{};
  lzma_lzma_preset(&lz, 6);
  lz.dict_size = 1 << 20;
  lzma_options_delta delta{};
  delta.type = LZMA_DELTA_TYPE_BYTE;
  delta.dist = 4;
  lzma_filter chain[3];
  size_t n = 0;
  if (f == Filter::X86)
    chain[n++] = {LZMA_FILTER_X86, nullptr};
  if (f == Filter::Delta)
    chain[n++] = {LZMA_FILTER_DELTA, &delta};
  if (n)
  {
    std::uint32_t size = 0;
    lzma_properties_size(&size, &chain[0]);
    filter_props->resize(size);
    lzma_properties_encode(&chain[0], filter_props->data());
  }
  if (n && m != Method::Lzma2)
  {
    // the filter's own output for Copy and LZMA (liblzma 5.2 refuses BCJ in front of a raw LZMA1 encoder): the data
    // through [filter, LZMA2], and that LZMA2 decoded alone
    lzma_options_lzma l2;
    lzma_lzma_preset(&l2, 0);
    lzma_filter both[3] = {chain[0], {LZMA_FILTER_LZMA2, &l2}, {LZMA_VLI_UNKNOWN, nullptr}};
    Bytes packed(data.size() + data.size() / 2 + 4096), filtered(data.size());
    size_t pos = 0, in_pos = 0, out_pos = 0;
    if (lzma_raw_buffer_encode(both, nullptr, data.data(), data.size(), packed.data(), &pos, packed.size()) != LZMA_OK)
      std::printf("filter encode failed\n");
    lzma_filter alone[2] = {{LZMA_FILTER_LZMA2, &l2}, {LZMA_VLI_UNKNOWN, nullptr}};
    lzma_raw_buffer_decode(alone, nullptr, packed.data(), &in_pos, pos, filtered.data(), &out_pos, filtered.size());
    if (out_pos != data.size())
      std::printf("filter decode failed\n");
    Bytes none;
    return Encode(filtered, m, Filter::None, inner_props, &none);
  }
  chain[n].id = m == Method::Lzma2 ? LZMA_FILTER_LZMA2 : LZMA_FILTER_LZMA1;
#ifdef LZMA_FILTER_LZMA1EXT
  if (m == Method::LzmaNoMark)
  {
    chain[n].id = LZMA_FILTER_LZMA1EXT;
    lz.ext_flags = 0;
    lz.ext_size_low = static_cast<std::uint32_t>(data.size());
    lz.ext_size_high = static_cast<std::uint32_t>(static_cast<std::uint64_t>(data.size()) >> 32);
  }
#endif
  chain[n].options = &lz;
  chain[n + 1] = {LZMA_VLI_UNKNOWN, nullptr};
  // the 7z properties are plain LZMA1's even when LZMA1EXT encodes
  lzma_filter plain = chain[n];
  if (m == Method::LzmaNoMark)
    plain.id = LZMA_FILTER_LZMA1;
  std::uint32_t psize = 0;
  lzma_properties_size(&psize, &plain);
  inner_props->resize(psize);
  lzma_properties_encode(&plain, inner_props->data());
  Bytes out(data.size() + data.size() / 2 + 4096);
  size_t pos = 0;
  const lzma_ret ret = lzma_raw_buffer_encode(chain, nullptr, data.data(), data.size(), out.data(), &pos, out.size());
  if (ret != LZMA_OK)
    std::printf("encode failed %d\n", ret);
  out.resize(pos);
  return out;
}

void PutFolder(Bytes* h, const SevenOptions& o, const Bytes& inner_props, const Bytes& filter_props)
{
  std::uint64_t inner = o.method == Method::Copy ? 0x00 : (o.method == Method::Lzma2 ? 0x21 : 0x030101);
  if (o.coder_override)
    inner = o.coder_override;
  auto put_coder = [&](std::uint64_t id, const Bytes& props) {
    Bytes idb;
    for (std::uint64_t v = id; v; v >>= 8)
      idb.insert(idb.begin(), static_cast<std::uint8_t>(v));
    if (idb.empty())
      idb.push_back(0);
    h->push_back(static_cast<std::uint8_t>(idb.size() | (props.empty() ? 0 : 0x20)));
    h->insert(h->end(), idb.begin(), idb.end());
    if (!props.empty())
    {
      PutNum(h, props.size());
      h->insert(h->end(), props.begin(), props.end());
    }
  };
  if (o.filter == Filter::None)
  {
    PutNum(h, 1);
    put_coder(inner, inner_props);
    return;
  }
  PutNum(h, 2);
  put_coder(o.filter == Filter::X86 ? 0x03030103 : 0x03, filter_props);
  put_coder(inner, inner_props);
  PutNum(h, 0);  // bind: the filter's in stream 0 from out stream 1 (the inner coder's)
  PutNum(h, 1);
}

// streams info for folders packed one after another from pack_pos
void PutStreams(Bytes* h, std::uint64_t pack_pos, const std::vector<Bytes>& packs, const std::vector<std::uint64_t>& sizes,
                const std::vector<std::vector<std::uint64_t>>& subs, const std::vector<std::vector<std::uint32_t>>& sub_crcs,
                const SevenOptions& o, const std::vector<Bytes>& inner_props, const std::vector<Bytes>& filter_props, bool folder_crc,
                const std::vector<std::uint32_t>& folder_crcs)
{
  h->push_back(0x06);
  PutNum(h, pack_pos);
  PutNum(h, packs.size());
  h->push_back(0x09);
  for (const auto& p : packs)
    PutNum(h, p.size());
  h->push_back(0x00);
  h->push_back(0x07);
  h->push_back(0x0B);
  PutNum(h, packs.size());
  h->push_back(0);
  for (size_t i = 0; i < packs.size(); i++)
    PutFolder(h, o, inner_props[i], filter_props[i]);
  h->push_back(0x0C);
  for (size_t i = 0; i < packs.size(); i++)
  {
    PutNum(h, sizes[i]);
    if (o.filter != Filter::None)
      PutNum(h, sizes[i]);
  }
  if (folder_crc)
  {
    h->push_back(0x0A);
    h->push_back(1);
    for (auto c : folder_crcs)
      Put32(h, c);
  }
  h->push_back(0x00);
  if (!subs.empty())
  {
    h->push_back(0x08);
    h->push_back(0x0D);
    for (const auto& s : subs)
      PutNum(h, s.size());
    h->push_back(0x09);
    for (const auto& s : subs)
      for (size_t j = 0; j + 1 < s.size(); j++)
        PutNum(h, s[j]);
    h->push_back(0x0A);
    h->push_back(1);
    for (const auto& s : sub_crcs)
      for (auto c : s)
        Put32(h, c);
    h->push_back(0x00);
  }
  h->push_back(0x00);
}

Bytes Make7z(const std::vector<SevenItem>& items, const SevenOptions& o)
{
  // the files with data, grouped into folders
  std::vector<std::vector<size_t>> groups;
  for (size_t i = 0; i < items.size(); i++)
    if (!items[i].directory && !items[i].data.empty())
    {
      if (groups.empty() || !o.solid)
        groups.emplace_back();
      groups.back().push_back(i);
    }
  std::vector<Bytes> packs, inner_props, filter_props;
  std::vector<std::uint64_t> sizes;
  std::vector<std::vector<std::uint64_t>> subs;
  std::vector<std::vector<std::uint32_t>> crcs;
  for (const auto& g : groups)
  {
    Bytes all;
    subs.emplace_back();
    crcs.emplace_back();
    for (size_t i : g)
    {
      all.insert(all.end(), items[i].data.begin(), items[i].data.end());
      subs.back().push_back(items[i].data.size());
      crcs.back().push_back(lzma_crc32(items[i].data.data(), items[i].data.size(), 0));
    }
    Bytes ip, fp;
    packs.push_back(Encode(all, o.method, o.filter, &ip, &fp));
    inner_props.push_back(ip);
    filter_props.push_back(fp);
    sizes.push_back(all.size());
  }
  Bytes h;
  h.push_back(0x01);
  if (!packs.empty())
  {
    h.push_back(0x04);
    PutStreams(&h, 0, packs, sizes, subs, crcs, o, inner_props, filter_props, false, {});
  }
  h.push_back(0x05);
  PutNum(&h, items.size());
  std::vector<bool> empty_stream, empty_file;
  for (const auto& it : items)
  {
    const bool es = it.directory || it.data.empty();
    empty_stream.push_back(es);
    if (es)
      empty_file.push_back(!it.directory);
  }
  Bytes prop;
  PutBits(&prop, empty_stream);
  h.push_back(0x0E);
  PutNum(&h, prop.size());
  h.insert(h.end(), prop.begin(), prop.end());
  prop.clear();
  PutBits(&prop, empty_file);
  h.push_back(0x0F);
  PutNum(&h, prop.size());
  h.insert(h.end(), prop.begin(), prop.end());
  prop.clear();
  prop.push_back(0);
  for (const auto& it : items)
  {
    // UTF-8 to UTF-16LE
    for (size_t i = 0; i < it.name.size();)
    {
      const std::uint8_t b = it.name[i];
      std::uint32_t c;
      int len = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
      c = len == 1 ? b : b & (0x3F >> (len - 1));
      for (int k = 1; k < len; k++)
        c = c << 6 | (it.name[i + k] & 0x3F);
      i += len;
      if (c >= 0x10000)
      {
        Put16(&prop, 0xD800 + ((c - 0x10000) >> 10));
        Put16(&prop, 0xDC00 + ((c - 0x10000) & 0x3FF));
      }
      else
        Put16(&prop, c);
    }
    Put16(&prop, 0);
  }
  h.push_back(0x11);
  PutNum(&h, prop.size());
  h.insert(h.end(), prop.begin(), prop.end());
  h.push_back(0x00);
  h.push_back(0x00);
  Bytes body;
  for (const auto& p : packs)
    body.insert(body.end(), p.begin(), p.end());
  if (o.encoded_header)
  {
    // the header packed by LZMA as one more folder after the data
    SevenOptions ho;
    ho.method = Method::Lzma;
    Bytes ip, fp;
    Bytes packed = Encode(h, ho.method, Filter::None, &ip, &fp);
    Bytes eh;
    eh.push_back(0x17);
    PutStreams(&eh, body.size(), {packed}, {h.size()}, {}, {}, ho, {ip}, {fp}, true, {lzma_crc32(h.data(), h.size(), 0)});
    body.insert(body.end(), packed.begin(), packed.end());
    h = eh;
  }
  Bytes z = {'7', 'z', 0xBC, 0xAF, 0x27, 0x1C, 0, 4};
  Put32(&z, 0);
  Put64(&z, body.size());
  Put64(&z, h.size());
  Put32(&z, lzma_crc32(h.data(), h.size(), 0));
  Set32(&z, 8, lzma_crc32(z.data() + 12, 20, 0));
  z.insert(z.end(), body.begin(), body.end());
  z.insert(z.end(), h.begin(), h.end());
  return z;
}

// the start header's CRCs again after a header was changed in place
void Reseal7z(Bytes* z)
{
  if (z->size() < 32)
    return;
  std::uint64_t off = 0, size = 0;
  for (int i = 0; i < 8; i++)
    off |= static_cast<std::uint64_t>((*z)[12 + i]) << (8 * i), size |= static_cast<std::uint64_t>((*z)[20 + i]) << (8 * i);
  if (32 + off + size <= z->size())
    Set32(z, 28, lzma_crc32(z->data() + 32 + off, size, 0));
  Set32(z, 8, lzma_crc32(z->data() + 12, 20, 0));
}

// --- the cases -----------------------------------------------------------------------------------------------------
std::string work;
int serial = 0;
std::string Temp(const Bytes& b, const char* ext)
{
  const std::string p = work + "/case" + std::to_string(serial++ % 64) + ext;
  WriteFile(p, b);
  return p;
}

void SameAs(const Result& r, const std::vector<std::pair<std::string, Bytes>>& want, const char* what)
{
  CHECK(r.ok, "%s: %s", what, r.why.c_str());
  CHECK(r.taken.size() == want.size(), "%s: %zu taken, %zu wanted", what, r.taken.size(), want.size());
  for (size_t i = 0; i < r.taken.size() && i < want.size(); i++)
  {
    CHECK(r.taken[i].first.key == want[i].first, "%s: key %zu is '%s', not '%s'", what, i, r.taken[i].first.key.c_str(), want[i].first.c_str());
    CHECK(r.taken[i].second == want[i].second, "%s: bytes of '%s' differ", what, want[i].first.c_str());
  }
}

void ZipCases()
{
  // an empty archive
  {
    Bytes z = MakeZip({});
    const std::string p = Temp(z, ".zip");
    CHECK(mods::raw::IsZip(p), "empty zip is a zip");
    Result l = List(p);
    CHECK(l.ok && l.entries.empty(), "empty zip lists nothing: %s", l.why.c_str());
    Result e = Each(p);
    CHECK(e.ok && e.taken.empty(), "empty zip reads nothing");
  }
  // stored entries, a data descriptor, a directory, zip64 sizes and end record, a comment
  {
    Bytes a = Random(70000, 1), b = Of("hello\n");
    std::vector<ZipItem> items(5);
    items[0].name = "dir/";
    items[1].name = "dir/a.bin", items[1].data = a;
    items[2].name = "dir/b.txt", items[2].data = b, items[2].descriptor = true;
    items[3].name = "z64.bin", items[3].data = b, items[3].zip64 = true;
    items[4].name = "empty.txt";
    for (bool z64 : {false, true})
    {
      const std::string p = Temp(MakeZip(items, z64, "a comment"), ".zip");
      Result l = List(p);
      CHECK(l.ok && l.entries.size() == 5, "stored zip lists 5 (zip64 end %d): %s", z64, l.why.c_str());
      if (l.entries.size() == 5)
      {
        CHECK(l.entries[0].directory && !l.entries[1].directory, "directory flag");
        CHECK(l.entries[1].size == a.size() && l.entries[3].size == b.size(), "sizes");
      }
      SameAs(Each(p), {{"dir/", {}}, {"dir/a.bin", a}, {"dir/b.txt", b}, {"z64.bin", b}, {"empty.txt", {}}}, "stored zip");
      SameAs(Each(p, 512u << 20, [](const Entry& e) { return e.key == "dir/b.txt"; }), {{"dir/b.txt", b}}, "one wanted");
      SameAs(Each(p, 1000), {{"dir/", {}}, {"dir/b.txt", b}, {"z64.bin", b}, {"empty.txt", {}}}, "largest 1000 passes over a.bin");
      int calls = 0;
      Result c = Each(p, 512u << 20, nullptr, [&] { return calls++ == 2; });
      CHECK(c.ok && c.taken.size() == 2, "cancelled after two: ok %d, %zu taken", c.ok, c.taken.size());
    }
    // data put in front (a self-extractor): every offset moved
    Bytes z = MakeZip(items);
    Bytes front = Random(1000, 2);
    front.insert(front.end(), z.begin(), z.end());
    SameAs(Each(Temp(front, ".zip")), {{"dir/", {}}, {"dir/a.bin", a}, {"dir/b.txt", b}, {"z64.bin", b}, {"empty.txt", {}}}, "zip after other data");
  }
  // names: as stored, ".." and roots and backslashes included; CP437 without the flag; Info-ZIP's UTF-8 name
  {
    std::vector<ZipItem> items(8);
    items[0].name = "../../evil.txt";
    items[1].name = "/etc/passwd";
    items[2].name = "C:\\Windows\\x.dll";
    items[3].name = "a\\b\\c.txt";
    items[4].name = std::string("caf\x82\x94.txt");                  // CP437 é ö
    items[5].name = "\xc3\xa9t\xc3\xa9.txt", items[5].flags = 0x800;  // UTF-8 flagged
    items[6].name = "\xff\xfe.txt", items[6].flags = 0x800;          // flagged but not UTF-8
    items[7].name = "old.txt";
    // the Info-ZIP unicode path field for entry 7
    const std::string u = "\xe6\x96\xb0.txt";
    Put16(&items[7].extra, 0x7075);
    Put16(&items[7].extra, static_cast<std::uint32_t>(5 + u.size()));
    items[7].extra.push_back(1);
    Put32(&items[7].extra, lzma_crc32(reinterpret_cast<const std::uint8_t*>(items[7].name.data()), items[7].name.size(), 0));
    items[7].extra.insert(items[7].extra.end(), u.begin(), u.end());
    for (auto& it : items)
      it.data = Of(it.name);
    Result l = List(Temp(MakeZip(items), ".zip"));
    CHECK(l.ok && l.entries.size() == 8, "names zip: %s", l.why.c_str());
    const char* want[8] = {"../../evil.txt", "/etc/passwd", "C:\\Windows\\x.dll", "a\\b\\c.txt", "caf\xc3\xa9\xc3\xb6.txt", "\xc3\xa9t\xc3\xa9.txt",
                           "\xef\xbf\xbd\xef\xbf\xbd.txt", "\xe6\x96\xb0.txt"};
    for (size_t i = 0; i < l.entries.size() && i < 8; i++)
      CHECK(l.entries[i].key == want[i], "name %zu is '%s'", i, l.entries[i].key.c_str());
  }
  // a wrong CRC; a claimed size it does not have; 4 GiB claimed (zip64); an encrypted entry; an unknown method
  {
    std::vector<ZipItem> items(1);
    items[0].name = "x", items[0].data = Of("data"), items[0].crc = 1234;
    Result e = Each(Temp(MakeZip(items), ".zip"));
    CHECK(!e.ok && e.why.find("CRC") != std::string::npos, "wrong CRC refused: %s", e.why.c_str());
    items[0].crc = -1, items[0].claimed = 5;
    e = Each(Temp(MakeZip(items), ".zip"));
    CHECK(!e.ok, "stored size mismatch refused");
    items[0].claimed = 4ull << 30, items[0].zip64 = true;
    const std::string p = Temp(MakeZip(items), ".zip");
    Result l = List(p);
    CHECK(l.ok && l.entries.size() == 1 && l.entries[0].size == (4ull << 30), "4 GiB claim listed as claimed");
    e = Each(p);
    CHECK(e.ok && e.taken.empty(), "4 GiB entry passed over (largest 512 MiB)");
    e = Each(p, UINT64_MAX);
    CHECK(e.ok && e.taken.empty(), "4 GiB entry passed over (past 2 GiB)");
    items[0] = ZipItem();
    items[0].name = "secret", items[0].data = Of("xx"), items[0].flags = 1;
    items.push_back(ZipItem());
    items[1].name = "plain", items[1].data = Of("yy");
    const std::string q = Temp(MakeZip(items), ".zip");
    CHECK(List(q).ok, "encrypted entry still lists");
    e = Each(q);
    CHECK(!e.ok && e.why.find("encrypted") != std::string::npos && e.taken.empty(), "encrypted wanted refused before any take: %s", e.why.c_str());
    SameAs(Each(q, 512u << 20, [](const Entry& x) { return x.key == "plain"; }), {{"plain", Of("yy")}}, "encrypted not wanted");
    items[0].flags = 0, items[0].method = 12;
    e = Each(Temp(MakeZip(items), ".zip"));
    CHECK(!e.ok && e.why.find("method 12") != std::string::npos, "bzip2 refused: %s", e.why.c_str());
  }
  // a central directory pointing outside the file, an entry pointing outside, truncations, random damage
  {
    std::vector<ZipItem> items(2);
    items[0].name = "a", items[0].data = Random(5000, 3);
    items[1].name = "b", items[1].data = Of("bbb");
    Bytes z = MakeZip(items);
    Bytes bad = z;
    Set32(&bad, bad.size() - 6, 0x7FFFFFF0);  // the central directory's offset
    Result l = List(Temp(bad, ".zip"));
    CHECK(!l.ok && l.why.find("outside") != std::string::npos, "central directory outside: %s", l.why.c_str());
    bad = z;
    Set32(&bad, bad.size() - 10, 0x7FFFFFF0);  // its size
    CHECK(!List(Temp(bad, ".zip")).ok, "central directory size outside");
    bad = z;
    // the second entry's local offset (central record 2 starts after record 1: 46 + 1)
    const size_t cd = z.size() - 22 - 2 * 47;
    Set32(&bad, cd + 47 + 42, 0x7FFFFFF0);
    l = List(Temp(bad, ".zip"));
    CHECK(!l.ok, "entry outside the file");
    for (size_t cut = 0; cut < z.size(); cut += 97)
    {
      Bytes t(z.begin(), z.begin() + cut);
      Result r = List(Temp(t, ".zip"));
      CHECK(!r.ok, "truncated at %zu not refused", cut);
    }
    std::mt19937 g(7);
    int listed = 0;
    for (int i = 0; i < 3000; i++)
    {
      Bytes d = z;
      const int n = 1 + g() % 4;
      for (int k = 0; k < n; k++)
        d[d.size() - 1 - g() % (22 + 2 * 47 + 40)] = static_cast<std::uint8_t>(g());
      const std::string p = Temp(d, ".zip");
      Result r = List(p);
      listed += r.ok;
      Each(p);  // must neither crash nor hang
    }
    std::printf("zip: 3000 damaged directories read without a crash (%d still listed)\n", listed);
  }
}

// the Python-made zips (run-archives.sh): deflate, a deflate data descriptor, 70,000 entries (the zip64 end record)
void PythonZipCases()
{
  const std::string d = work + "/py";
  if (!fs::exists(d + "/deflate.zip"))
  {
    std::printf("SKIP the Python-made zips (no %s)\n", d.c_str());
    return;
  }
  for (const char* name : {"deflate", "stream"})
  {
    const std::string p = d + "/" + name + ".zip";
    Result e = Each(p);
    CHECK(e.ok, "%s.zip: %s", name, e.why.c_str());
    for (size_t i = 0; i < e.taken.size(); i++)
    {
      if (e.taken[i].first.directory)
        continue;
      const Bytes want = ReadFile(d + "/" + name + "/" + std::to_string(i));
      CHECK(e.taken[i].second == want, "%s.zip entry %zu ('%s') differs", name, i, e.taken[i].first.key.c_str());
    }
    // damaged deflate data: refused, never a crash
    Bytes z = ReadFile(p);
    std::mt19937 g(11);
    int refused = 0;
    for (int i = 0; i < 200; i++)
    {
      Bytes b = z;
      b[30 + g() % (z.size() / 2)] ^= static_cast<std::uint8_t>(1 + g() % 255);
      refused += !Each(Temp(b, ".zip")).ok;
    }
    CHECK(refused >= 190, "%s.zip: only %d of 200 damaged copies refused", name, refused);
    for (size_t cut = 0; cut < z.size(); cut += z.size() / 50 + 1)
      CHECK(!List(Temp(Bytes(z.begin(), z.begin() + cut), ".zip")).ok, "%s.zip truncated at %zu not refused", name, cut);
  }
  Result l = List(d + "/many.zip");
  CHECK(l.ok && l.entries.size() == 70000, "many.zip: %zu entries: %s", l.entries.size(), l.why.c_str());
  Result e = Each(d + "/many.zip");
  bool same = e.ok && e.taken.size() == 70000;
  for (const auto& t : e.taken)
    same = same && t.second == Of(t.first.key);
  CHECK(same, "many.zip: every entry holds its name: %s", e.why.c_str());
}

void SevenCases()
{
  const Bytes code = CodeLike(300000, 5), text = Of(std::string(50000, 'x') + "end"), rnd = Random(20000, 6);
  const std::vector<SevenItem> items = {
      {"top", {}, true}, {"top/code.bin", code, false}, {"top/empty.txt", {}, false}, {"top/text.txt", text, false},
      {"top/\xe6\x96\xb0 \xf0\x9f\x9a\x80.bin", rnd, false},  // a CJK letter and a rocket (a surrogate pair)
      {"top/sub", {}, true}, {"top/sub/last.txt", Of("last"), false}};
  const std::vector<std::pair<std::string, Bytes>> all = {{"top", {}}, {"top/code.bin", code}, {"top/empty.txt", {}}, {"top/text.txt", text},
                                                          {"top/\xe6\x96\xb0 \xf0\x9f\x9a\x80.bin", rnd}, {"top/sub", {}}, {"top/sub/last.txt", Of("last")}};
  int variants = 0;
#ifdef LZMA_FILTER_LZMA1EXT
  for (Method m : {Method::Copy, Method::Lzma, Method::LzmaNoMark, Method::Lzma2})
#else
  std::printf("7z: liblzma %s has no LZMA1EXT: the LZMA-without-end-mark variants are not made\n", lzma_version_string());
  for (Method m : {Method::Copy, Method::Lzma, Method::Lzma2})
#endif
    for (Filter f : {Filter::None, Filter::X86, Filter::Delta})
      for (bool solid : {true, false})
        for (bool enc : {false, true})
        {
          if (f == Filter::X86 && !lzma_filter_encoder_is_supported(LZMA_FILTER_X86))
            continue;  // this liblzma cannot make them (the Windows copy is built without x86)
          SevenOptions o;
          o.method = m, o.filter = f, o.solid = solid, o.encoded_header = enc;
          const std::string p = Temp(Make7z(items, o), ".7z");
          char what[96];
          std::snprintf(what, sizeof what, "7z method %d filter %d solid %d encoded %d", static_cast<int>(m), static_cast<int>(f), solid, enc);
          CHECK(mods::raw::Is7z(p), "%s: is a 7z", what);
          Result l = List(p);
          CHECK(l.ok && l.entries.size() == items.size(), "%s: list: %s", what, l.why.c_str());
          for (size_t i = 0; i < l.entries.size() && i < items.size(); i++)
            CHECK(l.entries[i].key == items[i].name && l.entries[i].directory == items[i].directory && l.entries[i].size == items[i].data.size(),
                  "%s: entry %zu", what, i);
          SameAs(Each(p), all, what);
          SameAs(Each(p, 512u << 20, [](const Entry& e) { return e.key == "top/text.txt"; }), {{"top/text.txt", text}}, what);
          SameAs(Each(p, 30000, [](const Entry& e) { return !e.directory; }),
                 {{"top/empty.txt", {}}, {"top/\xe6\x96\xb0 \xf0\x9f\x9a\x80.bin", rnd}, {"top/sub/last.txt", Of("last")}}, what);
          int calls = 0;
          Result c = Each(p, 512u << 20, nullptr, [&] { return calls++ == 3; });
          CHECK(c.ok && c.taken.size() == 3, "%s: cancelled after three (%zu)", what, c.taken.size());
          variants++;
        }
  std::printf("7z: %d made variants (Copy/LZMA/LZMA without end mark/LZMA2 x none/BCJ/Delta x solid x packed header)\n", variants);
  // an empty archive (7-Zip writes no header at all)
  {
    Bytes z = {'7', 'z', 0xBC, 0xAF, 0x27, 0x1C, 0, 4};
    z.resize(32);
    Set32(&z, 8, lzma_crc32(z.data() + 12, 20, 0));
    Result l = List(Temp(z, ".7z"));
    CHECK(l.ok && l.entries.empty(), "empty 7z: %s", l.why.c_str());
  }
  // a coder that is not supported: listed, refused when wanted, fine when not
  for (std::uint64_t id : {0x030401ull, 0x0303011Bull, 0x06F10701ull, 0x040202ull})
  {
    SevenOptions o;
    o.method = Method::Lzma2, o.solid = false, o.coder_override = id;
    const std::string p = Temp(Make7z({{"a.txt", Of("aaa"), false}, {"b", {}, true}}, o), ".7z");
    CHECK(List(p).ok, "coder %llx: still lists", static_cast<unsigned long long>(id));
    Result e = Each(p);
    CHECK(!e.ok && e.taken.empty(), "coder %llx refused when wanted", static_cast<unsigned long long>(id));
    std::printf("7z: coder %llx: \"%s\"\n", static_cast<unsigned long long>(id), e.why.c_str());
    SameAs(Each(p, 512u << 20, [](const Entry& x) { return x.directory; }), {{"b", {}}}, "unsupported folder not wanted");
  }
  // hostile headers: random bytes changed in a plain header with its CRCs made right again; and truncations
  {
    SevenOptions o;
    o.method = Method::Lzma, o.filter = lzma_filter_encoder_is_supported(LZMA_FILTER_X86) ? Filter::X86 : Filter::Delta, o.solid = true;
    const Bytes z = Make7z(items, o);
    std::uint64_t off = 0, size = 0;
    for (int i = 0; i < 8; i++)
      off |= static_cast<std::uint64_t>(z[12 + i]) << (8 * i), size |= static_cast<std::uint64_t>(z[20 + i]) << (8 * i);
    std::mt19937 g(9);
    int listed = 0, read = 0;
    for (int i = 0; i < 20000; i++)
    {
      Bytes d = z;
      const int n = 1 + g() % 3;
      for (int k = 0; k < n; k++)
        d[32 + off + g() % size] = static_cast<std::uint8_t>(g() % 3 == 0 ? 0xFF : g());
      Reseal7z(&d);
      const std::string p = Temp(d, ".7z");
      Result l = List(p);
      listed += l.ok;
      read += Each(p).ok;
    }
    std::printf("7z: 20000 damaged headers (CRCs made right) read without a crash (%d listed, %d read)\n", listed, read);
    for (size_t cut = 0; cut < z.size(); cut += z.size() / 200 + 1)
      CHECK(!List(Temp(Bytes(z.begin(), z.begin() + cut), ".7z")).ok, "made 7z truncated at %zu not refused", cut);
    // the header claiming to lie past the end
    Bytes d = z;
    Set64(&d, 12, 1ull << 40);
    Set32(&d, 8, lzma_crc32(d.data() + 12, 20, 0));
    Result l = List(Temp(d, ".7z"));
    CHECK(!l.ok && l.why.find("outside") != std::string::npos, "header outside: %s", l.why.c_str());
  }
}

// a real 7z made by 7-Zip, damaged in memory
void Real7zDamage(const std::string& path)
{
  if (!fs::exists(path))
  {
    std::printf("SKIP damage to %s (not there)\n", path.c_str());
    return;
  }
  const Bytes z = ReadFile(path);
  for (size_t cut = 0; cut < z.size(); cut += z.size() / 40 + 1)
    CHECK(!Each(Temp(Bytes(z.begin(), z.begin() + cut), ".7z")).ok, "real 7z truncated at %zu not refused", cut);
  std::uint64_t off = 0;
  for (int i = 0; i < 8; i++)
    off |= static_cast<std::uint64_t>(z[12 + i]) << (8 * i);
  std::mt19937 g(13);
  int refused = 0;
  const int tries = 60;
  for (int i = 0; i < tries; i++)
  {
    Bytes d = z;
    d[32 + g() % off] ^= static_cast<std::uint8_t>(1 + g() % 255);  // in the packed data
    refused += !Each(Temp(d, ".7z")).ok;
  }
  CHECK(refused == tries, "real 7z: %d of %d copies with damaged data refused", refused, tries);
  int header = 0;
  for (size_t at = 32 + off; at < z.size(); at++)
  {
    Bytes d = z;
    d[at] ^= 0x55;
    header += !List(Temp(d, ".7z")).ok;
  }
  CHECK(header == static_cast<int>(z.size() - 32 - off), "real 7z: %d of %zu header damages refused", header, z.size() - 32 - off);
  std::printf("7z damage %s: truncations and %d data / %d header damages refused\n", fs::path(path).filename().c_str(), refused, header);
}

// --- real archives ---------------------------------------------------------------------------------------------------
struct Clock
{
  std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
  double s() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); }
};
long PeakMiB()
{
  rusage u{};
  getrusage(RUSAGE_SELF, &u);
  return u.ru_maxrss / 1024;
}

std::string Quote(const std::string& s)
{
  std::string q = "'";
  for (char c : s)
    q += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return q + "'";
}

Bytes UnzipP(const std::string& zip, const std::string& name)
{
  // unzip takes the name as a pattern: its wildcards bracketed
  std::string pattern;
  for (char c : name)
    pattern += (c == '[' || c == ']' || c == '*' || c == '?') ? std::string("[") + c + "]" : std::string(1, c);
  FILE* p = popen(("unzip -p " + Quote(zip) + " " + Quote(pattern)).c_str(), "r");
  Bytes b;
  if (!p)
    return b;
  std::uint8_t buf[65536];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, p)) > 0)
    b.insert(b.end(), buf, buf + n);
  pclose(p);
  return b;
}

int RealZip(const std::string& path)
{
  if (!fs::exists(path))
  {
    std::printf("SKIP %s (not there)\n", path.c_str());
    return 0;
  }
  Clock c;
  Result l = List(path);
  CHECK(l.ok, "%s: %s", path.c_str(), l.why.c_str());
  const double list_s = c.s();
  // every entry unpacked (so every CRC checked); only a sample kept to compare with unzip
  std::uint64_t bytes = 0, files = 0, biggest = 0;
  std::set<size_t> sample;
  std::vector<size_t> nondir;
  for (size_t i = 0; i < l.entries.size(); i++)
    if (!l.entries[i].directory)
      nondir.push_back(i);
  for (size_t k = 0; k < nondir.size(); k += nondir.size() / 12 + 1)
    sample.insert(nondir[k]);
  if (!nondir.empty())
    sample.insert(nondir.back());
  size_t biggest_at = 0;
  for (size_t i : nondir)
    if (l.entries[i].size > biggest)
      biggest = l.entries[i].size, biggest_at = i;
  sample.insert(biggest_at);
  std::map<std::string, Bytes> kept;
  std::set<std::string> sample_keys;
  for (size_t i : sample)
    sample_keys.insert(l.entries[i].key);
  std::string why;
  Clock c2;
  const bool ok = mods::raw::ZipEach(
      path, 512u << 20, [](const Entry&) { return true; },
      [&](const Entry& e, Bytes&& b) {
        if (e.directory)
          return;
        files++;
        bytes += b.size();
        CHECK(b.size() == e.size, "%s: size", e.key.c_str());
        if (sample_keys.count(e.key))
          kept[e.key] = std::move(b);
      },
      nullptr, &why);
  const double each_s = c2.s();
  CHECK(ok, "%s: %s", path.c_str(), why.c_str());
  CHECK(files == nondir.size(), "%s: %llu of %zu files read", path.c_str(), static_cast<unsigned long long>(files), nondir.size());
  int same = 0;
  for (const auto& [key, b] : kept)
  {
    const bool eq = UnzipP(path, key) == b;
    CHECK(eq, "%s: '%s' differs from unzip -p", path.c_str(), key.c_str());
    same += eq;
  }
  std::printf("zip %s: %zu entries, %llu files, %llu bytes unpacked, CRCs all good; %d sampled entries equal to unzip -p; list %.2f s, "
              "read %.2f s, peak %ld MiB (largest entry %llu bytes)\n",
              fs::path(path).filename().c_str(), l.entries.size(), static_cast<unsigned long long>(files), static_cast<unsigned long long>(bytes), same,
              list_s, each_s, PeakMiB(), static_cast<unsigned long long>(biggest));
  return failures ? 1 : 0;
}

int Real7z(const std::string& path, const std::string& dir)
{
  if (!fs::exists(path) || !fs::is_directory(dir))
  {
    std::printf("SKIP %s (archive or %s not there)\n", path.c_str(), dir.c_str());
    return 0;
  }
  Clock c;
  Result l = List(path);
  CHECK(l.ok, "%s: %s", path.c_str(), l.why.c_str());
  std::uint64_t bytes = 0, files = 0, dirs = 0;
  std::string why;
  const bool ok = mods::raw::SevenZEach(
      path, 512u << 20, [](const Entry&) { return true; },
      [&](const Entry& e, Bytes&& b) {
        const fs::path on_disk = fs::path(dir) / e.key;
        if (e.directory)
        {
          dirs++;
          CHECK(fs::is_directory(on_disk), "%s: directory '%s' not unpacked earlier", path.c_str(), e.key.c_str());
          return;
        }
        files++;
        bytes += b.size();
        CHECK(ReadFile(on_disk.string()) == b, "%s: '%s' differs from %s", path.c_str(), e.key.c_str(), on_disk.c_str());
      },
      nullptr, &why);
  CHECK(ok, "%s: %s", path.c_str(), why.c_str());
  // and nothing on disk the archive lacks
  std::uint64_t disk_files = 0, disk_dirs = 0;
  for (const auto& e : fs::recursive_directory_iterator(dir))
    (e.is_directory() ? disk_dirs : disk_files)++;
  CHECK(disk_files == files && disk_dirs == dirs, "%s: %llu files %llu dirs on disk, %llu %llu in the archive", path.c_str(),
        static_cast<unsigned long long>(disk_files), static_cast<unsigned long long>(disk_dirs), static_cast<unsigned long long>(files),
        static_cast<unsigned long long>(dirs));
  std::printf("7z %s: %zu entries (%llu files, %llu folders), %llu bytes, all equal to the files unpacked earlier; %.2f s, peak %ld MiB\n",
              fs::path(path).filename().c_str(), l.entries.size(), static_cast<unsigned long long>(files), static_cast<unsigned long long>(dirs),
              static_cast<unsigned long long>(bytes), c.s(), PeakMiB());
  return failures ? 1 : 0;
}

// a solid block of 6 x 64 MiB and a small last entry, to show a folder is streamed: reading only the last entry, or
// every entry handed over and dropped, holds at most one entry
int BigMake(const std::string& path)
{
  const Bytes block = Random(65536, 21);
  std::vector<SevenItem> items;
  for (int i = 0; i < 6; i++)
  {
    Bytes b;
    b.reserve(64u << 20);
    while (b.size() < (64u << 20))
      b.insert(b.end(), block.begin(), block.end());
    b[i] ^= 1;
    items.push_back({"big/" + std::to_string(i) + ".bin", std::move(b), false});
  }
  items.push_back({"big/last.txt", Of("the last one"), false});
  SevenOptions o;
  o.method = Method::Lzma2, o.solid = true;
  WriteFile(path, Make7z(items, o));
  std::printf("made %s\n", path.c_str());
  return 0;
}

int BigRead(const std::string& path, bool all)
{
  Clock c;
  std::uint64_t bytes = 0, files = 0;
  std::string why;
  const bool ok = mods::raw::SevenZEach(
      path, 512u << 20, [&](const Entry& e) { return all || e.key == "big/last.txt"; },
      [&](const Entry& e, Bytes&& b) {
        files++;
        bytes += b.size();
        if (e.key == "big/last.txt")
          CHECK(b == Of("the last one"), "last entry");
      },
      nullptr, &why);
  CHECK(ok && files == (all ? 7u : 1u), "big solid block (%s): %s", all ? "all" : "last", why.c_str());
  std::printf("7z one solid block of 384 MiB, %s wanted: %llu entries, %llu bytes, %.2f s, peak %ld MiB\n", all ? "every entry" : "only the last entry",
              static_cast<unsigned long long>(files), static_cast<unsigned long long>(bytes), c.s(), PeakMiB());
  return failures ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv)
{
  const std::string mode = argc > 1 ? argv[1] : "";
  if (mode == "zip" && argc == 3)
    return RealZip(argv[2]);
  if (mode == "7z" && argc == 4)
    return Real7z(argv[2], argv[3]);
  if (mode == "bigmake" && argc == 3)
    return BigMake(argv[2]);
  if (mode == "bigread" && argc == 4)
    return BigRead(argv[2], std::string(argv[3]) == "all");
  if (mode == "made" && argc >= 3)
  {
    work = argv[2];
    ZipCases();
    PythonZipCases();
    SevenCases();
    for (int i = 3; i < argc; i++)
      Real7zDamage(argv[i]);
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
  }
  std::printf("usage: test_archives made WORK [REAL.7z...] | zip ARCHIVE | 7z ARCHIVE DIR\n");
  return 2;
}
