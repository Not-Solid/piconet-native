// archive_7z.cpp: a .7z's entries (archive_raw.h). The container is read by hand (7-Zip's 7zFormat.txt: the signature
// header, the packed header, pack info, folders with their coders and bind pairs, substreams, files info); the data by
// liblzma's raw decoders (the library the program links for its replays): Copy, LZMA and LZMA2, and in front of them
// one of the simple filters 7-Zip writes (BCJ x86, Delta; by hand, as liblzma has them). Any other coder (BCJ2, PPMd, AES, Deflate, BZip2...) makes its folder not
// readable. A folder (a solid block) is decoded front to back once, through bounded buffers: only the entry being
// collected is held whole.
// The archive is somebody else's file: every size, offset and count is checked against the file or the header before it
// is used, and no allocation follows an unchecked header number.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "archive_raw.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <utility>

#include <lzma.h>

namespace mods::raw
{
namespace
{
// a header larger than this (50,000 files take a few MB) is refused, never allocated
constexpr std::uint64_t kMostHeader = 64ull << 20;
// more files than this is not a mod (the caller's limit is 50,000)
constexpr std::uint64_t kMostFiles = 1000000;
// 7-Zip's own limits for one folder
constexpr std::uint64_t kMostCoders = 64;
// the largest dictionary unpacked with (7-Zip's largest is 1.5 GiB)
constexpr std::uint64_t kMostDictionary = 1536ull << 20;
constexpr size_t kChunk = 1 << 16;

class File
{
public:
  explicit File(const std::string& path) : f_(std::fopen(path.c_str(), "rb"))
  {
    if (f_ && Seek(0, SEEK_END))
    {
#if defined(_WIN32)
      const long long at = _ftelli64(f_);
#else
      const long long at = ftello(f_);
#endif
      size_ = at < 0 ? 0 : static_cast<std::uint64_t>(at);
      ok_ = at >= 0;
    }
  }
  ~File()
  {
    if (f_)
      std::fclose(f_);
  }
  File(const File&) = delete;
  File& operator=(const File&) = delete;
  bool ok() const { return ok_; }
  std::uint64_t size() const { return size_; }
  // exactly n bytes at `at`, all inside the file
  bool Read(std::uint64_t at, void* to, std::uint64_t n)
  {
    if (at > size_ || n > size_ - at)
      return false;
    if (n == 0)
      return true;
    if (!Seek(static_cast<long long>(at), SEEK_SET))
      return false;
    return std::fread(to, 1, static_cast<size_t>(n), f_) == n;
  }

private:
  bool Seek(long long at, int whence)
  {
#if defined(_WIN32)
    return _fseeki64(f_, at, whence) == 0;
#else
    return fseeko(f_, static_cast<off_t>(at), whence) == 0;
#endif
  }
  std::FILE* f_;
  std::uint64_t size_ = 0;
  bool ok_ = false;
};

bool Fail(std::string* why, const std::string& sentence)
{
  if (why)
    *why = sentence;
  return false;
}

std::uint32_t U32(const std::uint8_t* p) { return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24; }
std::uint64_t U64(const std::uint8_t* p) { return U32(p) | static_cast<std::uint64_t>(U32(p + 4)) << 32; }

// The header's bytes, read forward. Reading past the end sets `bad` and gives zeros: callers check `bad` before using
// what they read, and every count is held to the bytes left before anything is sized by it.
struct Reader
{
  const std::uint8_t* p = nullptr;
  size_t n = 0, at = 0;
  bool bad = false;

  size_t left() const { return n - at; }
  std::uint8_t Byte()
  {
    if (at >= n)
    {
      bad = true;
      return 0;
    }
    return p[at++];
  }
  // 7z's UINT64: the first byte's leading ones count the bytes that follow
  std::uint64_t Number()
  {
    const std::uint8_t first = Byte();
    std::uint64_t value = 0;
    int extra = 0;
    while (extra < 8 && (first & (0x80 >> extra)))
      extra++;
    for (int i = 0; i < extra; i++)
      value |= static_cast<std::uint64_t>(Byte()) << (8 * i);
    if (extra < 8)
      value |= static_cast<std::uint64_t>(first & ((1u << (7 - extra)) - 1)) << (8 * extra);
    return value;
  }
  std::uint32_t Word()
  {
    if (left() < 4)
    {
      bad = true;
      at = n;
      return 0;
    }
    const std::uint32_t v = U32(p + at);
    at += 4;
    return v;
  }
  const std::uint8_t* Bytes(std::uint64_t count)
  {
    if (count > left())
    {
      bad = true;
      at = n;
      return nullptr;
    }
    const std::uint8_t* q = p + at;
    at += static_cast<size_t>(count);
    return q;
  }
  // a count of items that each take at least one byte of what is left
  std::uint64_t Count()
  {
    const std::uint64_t c = Number();
    if (c > left())
    {
      bad = true;
      return 0;
    }
    return c;
  }
  void SkipData() { Bytes(Number()); }
  std::vector<bool> Bits(std::uint64_t count)
  {
    std::vector<bool> v;
    const std::uint8_t* q = Bytes((count + 7) / 8);
    if (!q)
      return v;
    v.resize(static_cast<size_t>(count));
    for (size_t i = 0; i < v.size(); i++)
      v[i] = (q[i / 8] & (0x80 >> (i % 8))) != 0;
    return v;
  }
  // "all defined" or a bit vector, then a CRC for each defined item
  void Digests(std::uint64_t count, std::vector<bool>* defined, std::vector<std::uint32_t>* crcs)
  {
    if (count > left() * 8)
    {
      bad = true;
      return;
    }
    if (Byte())
      defined->assign(static_cast<size_t>(count), true);
    else
      *defined = Bits(count);
    crcs->assign(defined->size(), 0);
    for (size_t i = 0; i < defined->size() && !bad; i++)
      if ((*defined)[i])
        (*crcs)[i] = Word();
  }
};

enum Id : std::uint64_t
{
  kEnd = 0x00,
  kHeader = 0x01,
  kArchiveProperties = 0x02,
  kAdditionalStreamsInfo = 0x03,
  kMainStreamsInfo = 0x04,
  kFilesInfo = 0x05,
  kPackInfo = 0x06,
  kUnPackInfo = 0x07,
  kSubStreamsInfo = 0x08,
  kSize = 0x09,
  kCRC = 0x0A,
  kFolder = 0x0B,
  kCodersUnPackSize = 0x0C,
  kNumUnPackStream = 0x0D,
  kEmptyStream = 0x0E,
  kEmptyFile = 0x0F,
  kAnti = 0x10,
  kName = 0x11,
  kWinAttributes = 0x15,
  kEncodedHeader = 0x17,
};

struct Coder
{
  std::uint64_t id = 0;  // the codec id's bytes, big-endian (7-Zip's notation: 03 01 01 is 0x030101)
  std::uint64_t ins = 1, outs = 1;
  std::vector<std::uint8_t> props;
};

struct Folder
{
  std::vector<Coder> coders;
  std::vector<std::pair<std::uint64_t, std::uint64_t>> binds;  // (in index, out index)
  std::vector<std::uint64_t> packed;                          // the in streams fed from pack streams
  std::vector<std::uint64_t> unpack;                          // one size per out stream
  std::uint64_t main = 0;                                     // the out stream no bind pair takes
  bool crc_defined = false;
  std::uint32_t crc = 0;
  std::uint64_t pack_at = 0, pack_size = 0;  // its one pack stream in the file (filled by Streams' check)
  std::uint64_t subs = 1;
  std::uint64_t size() const { return unpack[static_cast<size_t>(main)]; }
};

struct Streams
{
  std::uint64_t pack_pos = 0;
  std::vector<std::uint64_t> pack_sizes;
  std::vector<Folder> folders;
  // the unpacked streams of every folder in order
  std::vector<std::uint64_t> sub_sizes;
  std::vector<bool> sub_crc_defined;
  std::vector<std::uint32_t> sub_crcs;
};

std::string CoderName(std::uint64_t id)
{
  switch (id)
  {
  case 0x00: return "Copy";
  case 0x03: return "Delta";
  case 0x030101: return "LZMA";
  case 0x21: return "LZMA2";
  case 0x03030103: return "BCJ";
  case 0x0303011B: return "BCJ2";
  case 0x030401: return "PPMd";
  case 0x040108: return "Deflate";
  case 0x040109: return "Deflate64";
  case 0x040202: return "BZip2";
  case 0x06F10701: return "AES encryption";
  case 0x03030205: case 0x03030401: case 0x03030501: case 0x03030701: case 0x03030805: case 0x0A: return "a BCJ filter for another processor";
  default:
  {
    char hex[24];
    std::snprintf(hex, sizeof hex, "%llX", static_cast<unsigned long long>(id));
    return std::string("coder ") + hex;
  }
  }
}

bool ReadFolder(Reader& r, Folder* f)
{
  const std::uint64_t n = r.Number();
  if (n == 0 || n > kMostCoders)
    return false;
  std::uint64_t ins = 0, outs = 0;
  for (std::uint64_t i = 0; i < n && !r.bad; i++)
  {
    Coder c;
    const std::uint8_t b = r.Byte();
    if (b & 0xC0)
      return false;
    const std::uint8_t* id = r.Bytes(b & 0x0F);
    if (!id || (b & 0x0F) > 8)
      return false;
    for (int k = 0; k < (b & 0x0F); k++)
      c.id = c.id << 8 | id[k];
    if (b & 0x10)
    {
      c.ins = r.Number();
      c.outs = r.Number();
      if (c.ins > kMostCoders || c.outs > kMostCoders)
        return false;
    }
    if (b & 0x20)
    {
      const std::uint64_t size = r.Number();
      const std::uint8_t* q = r.Bytes(size);
      if (!q)
        return false;
      c.props.assign(q, q + size);
    }
    ins += c.ins;
    outs += c.outs;
    f->coders.push_back(std::move(c));
  }
  if (r.bad || outs == 0 || ins > kMostCoders || outs > kMostCoders || ins < outs - 1)
    return false;
  for (std::uint64_t i = 0; i + 1 < outs; i++)
  {
    const std::uint64_t in = r.Number(), out = r.Number();
    if (in >= ins || out >= outs)
      return false;
    f->binds.emplace_back(in, out);
  }
  const std::uint64_t packed = ins - (outs - 1);
  if (packed == 0)
    return false;
  if (packed == 1)
  {
    for (std::uint64_t i = 0; i < ins; i++)
    {
      bool bound = false;
      for (const auto& b : f->binds)
        bound = bound || b.first == i;
      if (!bound)
      {
        f->packed.push_back(i);
        break;
      }
    }
    if (f->packed.empty())
      return false;
  }
  else
    for (std::uint64_t i = 0; i < packed; i++)
    {
      const std::uint64_t in = r.Number();
      if (in >= ins)
        return false;
      f->packed.push_back(in);
    }
  // the main out stream is the one no bind pair takes; exactly one
  std::uint64_t mains = 0;
  for (std::uint64_t o = 0; o < outs; o++)
  {
    bool bound = false;
    for (const auto& b : f->binds)
      bound = bound || b.second == o;
    if (!bound)
      f->main = o, mains++;
  }
  return !r.bad && mains == 1;
}

bool ReadStreams(Reader& r, Streams* s)
{
  std::uint64_t type = r.Number();
  if (type == kPackInfo)
  {
    s->pack_pos = r.Number();
    const std::uint64_t n = r.Count();
    for (;;)
    {
      type = r.Number();
      if (r.bad || type == kEnd)
        break;
      if (type == kSize)
      {
        s->pack_sizes.resize(static_cast<size_t>(n));
        for (auto& v : s->pack_sizes)
          v = r.Number();
      }
      else if (type == kCRC)
      {
        std::vector<bool> defined;
        std::vector<std::uint32_t> crcs;
        r.Digests(n, &defined, &crcs);
      }
      else
        r.SkipData();
    }
    if (s->pack_sizes.size() != n)
      return false;
    type = r.Number();
  }
  if (type == kUnPackInfo)
  {
    if (r.Number() != kFolder)
      return false;
    const std::uint64_t n = r.Count();
    if (r.Byte() != 0)  // folders kept elsewhere: not written by any 7-Zip
      return false;
    s->folders.resize(static_cast<size_t>(n));
    for (auto& f : s->folders)
      if (!ReadFolder(r, &f))
        return false;
    if (r.Number() != kCodersUnPackSize)
      return false;
    for (auto& f : s->folders)
    {
      std::uint64_t outs = 0;
      for (const auto& c : f.coders)
        outs += c.outs;
      f.unpack.resize(static_cast<size_t>(outs));
      for (auto& v : f.unpack)
        v = r.Number();
    }
    for (;;)
    {
      type = r.Number();
      if (r.bad || type == kEnd)
        break;
      if (type == kCRC)
      {
        std::vector<bool> defined;
        std::vector<std::uint32_t> crcs;
        r.Digests(n, &defined, &crcs);
        for (size_t i = 0; i < defined.size() && i < s->folders.size(); i++)
          s->folders[i].crc_defined = defined[i], s->folders[i].crc = crcs[i];
      }
      else
        r.SkipData();
    }
    type = r.Number();
  }
  bool subs = false;
  if (type == kSubStreamsInfo)
  {
    subs = true;
    type = r.Number();
    if (type == kNumUnPackStream)
    {
      std::uint64_t total = 0;
      for (auto& f : s->folders)
      {
        f.subs = r.Number();
        if (f.subs > kMostFiles || (total += f.subs) > kMostFiles)
          return false;
      }
      type = r.Number();
    }
    while (!r.bad && type != kSize && type != kCRC && type != kEnd)
    {
      r.SkipData();
      type = r.Number();
    }
    for (const auto& f : s->folders)
    {
      if (f.subs == 0)
        continue;
      if (f.subs > 1 && type != kSize)
        return false;
      std::uint64_t sum = 0;
      for (std::uint64_t j = 1; j < f.subs && !r.bad; j++)
      {
        const std::uint64_t v = r.Number();
        if ((sum += v) < v)
          return false;
        s->sub_sizes.push_back(v);
      }
      if (sum > f.size())
        return false;
      s->sub_sizes.push_back(f.size() - sum);
    }
    if (type == kSize)
      type = r.Number();
    std::uint64_t unknown = 0;
    for (const auto& f : s->folders)
      if (!(f.subs == 1 && f.crc_defined))
        unknown += f.subs;
    std::vector<bool> defined;
    std::vector<std::uint32_t> crcs;
    while (!r.bad && type != kEnd)
    {
      if (type == kCRC)
        r.Digests(unknown, &defined, &crcs);
      else
        r.SkipData();
      type = r.Number();
    }
    size_t k = 0;
    for (const auto& f : s->folders)
      for (std::uint64_t j = 0; j < f.subs; j++)
      {
        if (f.subs == 1 && f.crc_defined)
        {
          s->sub_crc_defined.push_back(true);
          s->sub_crcs.push_back(f.crc);
        }
        else
        {
          s->sub_crc_defined.push_back(k < defined.size() && defined[k]);
          s->sub_crcs.push_back(k < crcs.size() ? crcs[k] : 0);
          k++;
        }
      }
    type = r.Number();
  }
  if (r.bad || type != kEnd)
    return false;
  if (!subs)
    for (const auto& f : s->folders)
    {
      s->sub_sizes.push_back(f.size());
      s->sub_crc_defined.push_back(f.crc_defined);
      s->sub_crcs.push_back(f.crc);
    }
  return true;
}

// Each folder's pack stream placed in the file (a folder with several, BCJ2's, keeps none: it is refused when wanted)
bool PlacePacks(Streams* s, std::uint64_t file_size)
{
  if (s->pack_pos > file_size)
    return false;
  std::uint64_t at = 32 + s->pack_pos;
  size_t next = 0;
  std::vector<std::uint64_t> starts;
  for (std::uint64_t size : s->pack_sizes)
  {
    if (at > file_size || size > file_size - at)
      return false;
    starts.push_back(at);
    at += size;
  }
  for (auto& f : s->folders)
  {
    if (f.packed.size() > s->pack_sizes.size() - next)
      return false;
    if (f.packed.size() == 1)
      f.pack_at = starts[next], f.pack_size = s->pack_sizes[next];
    next += f.packed.size();
  }
  return true;
}

// The two simple filters 7-Zip puts in front of LZMA/LZMA2, decoding side, as liblzma's simple/x86.c and
// delta/delta_decoder.c have them (public domain). By hand: the Windows build's liblzma (Dolphin's Externals copy,
// its config.h) is built without the x86 filter. Each keeps its state across the chunks of one folder.
struct X86Filter
{
  std::uint32_t prev_mask = 0, prev_pos = static_cast<std::uint32_t>(-5), now_pos = 0;

  static bool MsByte(std::uint8_t b) { return b == 0 || b == 0xFF; }
  // converts what it can of buf[0, size); returns how many bytes are done (the rest, at most 4, wait for more)
  size_t Code(std::uint8_t* buf, size_t size)
  {
    static const bool kAllowed[8] = {true, true, true, false, true, false, false, false};
    static const std::uint32_t kBit[8] = {0, 1, 2, 2, 3, 3, 3, 3};
    if (size < 5)
      return 0;
    if (now_pos - prev_pos > 5)
      prev_pos = now_pos - 5;
    const size_t limit = size - 5;
    size_t at = 0;
    while (at <= limit)
    {
      std::uint8_t b = buf[at];
      if (b != 0xE8 && b != 0xE9)
      {
        ++at;
        continue;
      }
      const std::uint32_t offset = now_pos + static_cast<std::uint32_t>(at) - prev_pos;
      prev_pos = now_pos + static_cast<std::uint32_t>(at);
      if (offset > 5)
        prev_mask = 0;
      else
        for (std::uint32_t i = 0; i < offset; ++i)
        {
          prev_mask &= 0x77;
          prev_mask <<= 1;
        }
      b = buf[at + 4];
      if (MsByte(b) && kAllowed[(prev_mask >> 1) & 0x7] && (prev_mask >> 1) < 0x10)
      {
        std::uint32_t src = static_cast<std::uint32_t>(b) << 24 | static_cast<std::uint32_t>(buf[at + 3]) << 16 | static_cast<std::uint32_t>(buf[at + 2]) << 8 | buf[at + 1];
        std::uint32_t dest;
        for (;;)
        {
          dest = src - (now_pos + static_cast<std::uint32_t>(at) + 5);
          if (prev_mask == 0)
            break;
          const std::uint32_t i = kBit[prev_mask >> 1];
          b = static_cast<std::uint8_t>(dest >> (24 - i * 8));
          if (!MsByte(b))
            break;
          src = dest ^ ((1u << (32 - i * 8)) - 1);
        }
        buf[at + 4] = static_cast<std::uint8_t>(~(((dest >> 24) & 1) - 1));
        buf[at + 3] = static_cast<std::uint8_t>(dest >> 16);
        buf[at + 2] = static_cast<std::uint8_t>(dest >> 8);
        buf[at + 1] = static_cast<std::uint8_t>(dest);
        at += 5;
        prev_mask = 0;
      }
      else
      {
        ++at;
        prev_mask |= 1;
        if (MsByte(b))
          prev_mask |= 0x10;
      }
    }
    now_pos += static_cast<std::uint32_t>(at);
    return at;
  }
};

struct DeltaFilter
{
  size_t distance = 1;
  std::uint8_t history[256] = {};
  std::uint8_t pos = 0;

  void Code(std::uint8_t* buf, size_t size)
  {
    for (size_t i = 0; i < size; ++i)
    {
      buf[i] = static_cast<std::uint8_t>(buf[i] + history[(distance + pos) & 0xFF]);
      history[pos-- & 0xFF] = buf[i];
    }
  }
};

// One folder's main output, read front to back: the innermost coder (Copy, or liblzma's raw LZMA/LZMA2 decoder)
// unpacks the pack stream, and at most one simple filter (BCJ x86, Delta) in front of it runs over its output.
class FolderStream
{
public:
  FolderStream() = default;
  FolderStream(const FolderStream&) = delete;
  FolderStream& operator=(const FolderStream&) = delete;
  ~FolderStream() { lzma_end(&inner_); }

  // the chain from the main output to the pack stream (one coder each, each with one in and one out), or why the
  // folder cannot be unpacked
  static bool Chain(const Folder& f, std::vector<size_t>* chain, std::string* why)
  {
    for (const auto& c : f.coders)
      if (c.ins != 1 || c.outs != 1)
        return Fail(why, "The archive uses " + CoderName(c.id) + ", which cannot be read.");
    std::uint64_t at = f.main;
    std::vector<bool> seen(f.coders.size());
    for (;;)
    {
      if (at >= f.coders.size() || seen[static_cast<size_t>(at)])
        return Fail(why, "The archive's header is damaged.");
      seen[static_cast<size_t>(at)] = true;
      chain->push_back(static_cast<size_t>(at));
      bool bound = false;
      for (const auto& b : f.binds)
        if (b.first == at)
          at = b.second, bound = true;
      if (!bound)
        break;
    }
    if (chain->size() != f.coders.size() || f.packed.size() != 1 || f.packed[0] != chain->back())
      return Fail(why, "The archive's header is damaged.");
    const std::uint64_t in = f.coders[chain->back()].id;
    if (in != 0x00 && in != 0x030101 && in != 0x21)
      return Fail(why, "The archive uses " + CoderName(in) + ", which cannot be read.");
    size_t filters = 0;
    for (size_t i = 0; i + 1 < chain->size(); i++)
    {
      const std::uint64_t id = f.coders[(*chain)[i]].id;
      if (id == 0x00)
        continue;
      if (id != 0x03030103 && id != 0x03)
        return Fail(why, "The archive uses " + CoderName(id) + ", which cannot be read.");
      if (++filters > 1)
        return Fail(why, "The archive uses a chain of several filters, which cannot be read.");
    }
    return true;
  }

  bool Open(File* file, const Folder& f, std::string* why)
  {
    file_ = file;
    std::vector<size_t> chain;
    if (!Chain(f, &chain, why))
      return false;
    const Coder& in = f.coders[chain.back()];
    inner_left_ = f.unpack[chain.back()];
    pack_at_ = f.pack_at;
    pack_left_ = f.pack_size;
    for (size_t i = 0; i + 1 < chain.size(); i++)
    {
      const Coder& c = f.coders[chain[i]];
      if (c.id == 0x03030103)
      {
        // BCJ's one property, when there: the start offset
        if (c.props.size() == 4)
          x86_.now_pos = U32(c.props.data());
        else if (!c.props.empty())
          return Fail(why, "The archive's header is damaged.");
        filter_ = 1;
      }
      else if (c.id == 0x03)
      {
        if (c.props.size() != 1)
          return Fail(why, "The archive's header is damaged.");
        delta_.distance = static_cast<size_t>(c.props[0]) + 1;
        filter_ = 2;
      }
      // the filter's output is as long as its input
      if (c.id != 0x00 && f.unpack[chain[i]] != inner_left_)
        return Fail(why, "The archive's header is damaged.");
    }
    if (filter_)
      buf_.resize(kChunk + 8);
    if (in.id == 0x00)
    {
      copy_ = true;
      return pack_left_ >= inner_left_ ? true : Fail(why, "The archive's data ends early.");
    }
    lzma_filter inner[2];
    inner[0].id = in.id == 0x21 ? LZMA_FILTER_LZMA2 : LZMA_FILTER_LZMA1;
    inner[0].options = nullptr;
    inner[1].id = LZMA_VLI_UNKNOWN;
    inner[1].options = nullptr;
    if (lzma_properties_decode(&inner[0], nullptr, in.props.data(), in.props.size()) != LZMA_OK)
      return Fail(why, "The archive's header is damaged.");
    bool ok = true;
    // no dictionary larger than what it unpacks
    auto* o = static_cast<lzma_options_lzma*>(inner[0].options);
    if (o->dict_size > inner_left_)
      o->dict_size = inner_left_ < LZMA_DICT_SIZE_MIN ? LZMA_DICT_SIZE_MIN : static_cast<std::uint32_t>(inner_left_);
    if (o->dict_size > kMostDictionary)
      ok = Fail(why, "The archive needs more memory to unpack than is allowed.");
    else if (lzma_raw_decoder(&inner_, inner) != LZMA_OK)
      ok = Fail(why, "The archive could not be unpacked (out of memory).");
    std::free(inner[0].options);
    in_buf_.resize(kChunk);
    return ok;
  }

  // exactly n bytes of the folder's output
  bool Read(std::uint8_t* out, size_t n, std::string* why)
  {
    while (n > 0)
    {
      size_t got = 0;
      if (!filter_)
      {
        if (!Inner(out, n, &got, why))
          return false;
      }
      else
      {
        if (pos_ == ready_ && !Refill(why))
          return false;
        got = ready_ - pos_ < n ? ready_ - pos_ : n;
        std::memcpy(out, buf_.data() + pos_, got);
        pos_ += got;
      }
      out += got;
      n -= got;
    }
    return true;
  }

private:
  // more filtered bytes in buf_: the tail the filter could not yet convert moved to the front, more inner output behind
  // it, the filter over both; at the end of the inner output the tail passes as it is (as liblzma's simple coder)
  bool Refill(std::string* why)
  {
    const size_t tail = size_ - ready_;
    std::memmove(buf_.data(), buf_.data() + ready_, tail);
    size_ = tail;
    pos_ = ready_ = 0;
    if (inner_left_ == 0)
    {
      if (size_ == 0)
        return Fail(why, "The archive's data ends early.");
      ready_ = size_;
      return true;
    }
    size_t got = 0;
    if (!Inner(buf_.data() + size_, buf_.size() - size_, &got, why))
      return false;
    size_ += got;
    if (filter_ == 1)
      ready_ = x86_.Code(buf_.data(), size_);
    else
    {
      delta_.Code(buf_.data() + tail, got);
      ready_ = size_;
    }
    if (inner_left_ == 0)
      ready_ = size_;
    return true;
  }

  // some bytes (at least one, at most n) of the innermost coder's output
  bool Inner(std::uint8_t* out, size_t n, size_t* got, std::string* why)
  {
    if (inner_left_ == 0)
      return Fail(why, "The archive's data ends early.");
    if (n > inner_left_)
      n = static_cast<size_t>(inner_left_);
    if (copy_)
    {
      if (!file_->Read(pack_at_, out, n))
        return Fail(why, "The file could not be read.");
      pack_at_ += n;
      pack_left_ -= n;
      inner_left_ -= n;
      *got = n;
      return true;
    }
    inner_.next_out = out;
    inner_.avail_out = n;
    int stalls = 0;
    while (inner_.avail_out == n)
    {
      if (inner_.avail_in == 0 && pack_left_ > 0)
      {
        const size_t take = pack_left_ < kChunk ? static_cast<size_t>(pack_left_) : kChunk;
        if (!file_->Read(pack_at_, in_buf_.data(), take))
          return Fail(why, "The file could not be read.");
        pack_at_ += take;
        pack_left_ -= take;
        inner_.next_in = in_buf_.data();
        inner_.avail_in = take;
      }
      const size_t before_in = inner_.avail_in;
      const lzma_ret ret = lzma_code(&inner_, pack_left_ == 0 ? LZMA_FINISH : LZMA_RUN);
      if (ret == LZMA_STREAM_END)
      {
        if (inner_.avail_out == n)
          return Fail(why, "The archive's data ends early.");
        break;
      }
      if (ret != LZMA_OK && ret != LZMA_BUF_ERROR)
        return Fail(why, ret == LZMA_MEM_ERROR ? "The archive could not be unpacked (out of memory)." : "The archive's compressed data is damaged.");
      if (before_in == inner_.avail_in && inner_.avail_out == n && (ret == LZMA_BUF_ERROR || ++stalls > 4))
        return Fail(why, "The archive's data ends early.");
    }
    *got = n - inner_.avail_out;
    inner_left_ -= *got;
    return true;
  }

  File* file_ = nullptr;
  std::uint64_t pack_at_ = 0, pack_left_ = 0, inner_left_ = 0;
  bool copy_ = false;
  int filter_ = 0;  // 0 none, 1 BCJ x86, 2 Delta
  X86Filter x86_;
  DeltaFilter delta_;
  lzma_stream inner_ = LZMA_STREAM_INIT;
  std::vector<std::uint8_t> in_buf_, buf_;
  size_t pos_ = 0, ready_ = 0, size_ = 0;  // buf_: [pos_, ready_) filtered, [ready_, size_) not yet
};

struct Item
{
  Entry entry;
  bool stream = false;
  size_t folder = 0, sub = 0;  // sub: the index into Streams' sub_* lists
};

struct Archive
{
  Streams main;
  std::vector<Item> items;
};

void PutUtf8(std::string* s, std::uint32_t c)
{
  if (c < 0x80)
    s->push_back(static_cast<char>(c));
  else if (c < 0x800)
  {
    s->push_back(static_cast<char>(0xC0 | c >> 6));
    s->push_back(static_cast<char>(0x80 | (c & 0x3F)));
  }
  else if (c < 0x10000)
  {
    s->push_back(static_cast<char>(0xE0 | c >> 12));
    s->push_back(static_cast<char>(0x80 | (c >> 6 & 0x3F)));
    s->push_back(static_cast<char>(0x80 | (c & 0x3F)));
  }
  else
  {
    s->push_back(static_cast<char>(0xF0 | c >> 18));
    s->push_back(static_cast<char>(0x80 | (c >> 12 & 0x3F)));
    s->push_back(static_cast<char>(0x80 | (c >> 6 & 0x3F)));
    s->push_back(static_cast<char>(0x80 | (c & 0x3F)));
  }
}

bool ReadFiles(Reader& r, Archive* a)
{
  // a file takes at least a bit of the header (an empty-stream flag) or a byte (its stream's size)
  const std::uint64_t n = r.Number();
  if (n > kMostFiles || n > 8 * static_cast<std::uint64_t>(r.n))
    return false;
  std::vector<bool> empty_stream(static_cast<size_t>(n)), empty_file, anti, attr_dir(static_cast<size_t>(n));
  std::vector<std::string> names(static_cast<size_t>(n));
  size_t empties = 0;
  for (;;)
  {
    const std::uint64_t type = r.Number();
    if (r.bad || type == kEnd)
      break;
    const std::uint64_t size = r.Number();
    Reader p;
    p.p = r.Bytes(size);
    p.n = static_cast<size_t>(size);
    if (!p.p)
      return false;
    switch (type)
    {
    case kEmptyStream:
      empty_stream = p.Bits(n);
      empties = 0;
      for (bool b : empty_stream)
        empties += b;
      break;
    case kEmptyFile: empty_file = p.Bits(empties); break;
    case kAnti: anti = p.Bits(empties); break;
    case kName:
      if (p.Byte() != 0)  // names kept elsewhere: not written by any 7-Zip
        return false;
      for (auto& name : names)
      {
        // UTF-16LE to UTF-8: an unpaired surrogate becomes U+FFFD
        for (;;)
        {
          if (p.left() < 2)
            return false;
          std::uint32_t c = p.p[p.at] | p.p[p.at + 1] << 8;
          p.at += 2;
          if (c == 0)
            break;
          if (c >= 0xD800 && c <= 0xDBFF && p.left() >= 2)
          {
            const std::uint32_t d = p.p[p.at] | p.p[p.at + 1] << 8;
            if (d >= 0xDC00 && d <= 0xDFFF)
            {
              p.at += 2;
              c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
            }
          }
          if (c >= 0xD800 && c <= 0xDFFF)
            c = 0xFFFD;
          PutUtf8(&name, c);
        }
      }
      break;
    case kWinAttributes:
    {
      std::vector<bool> defined;
      if (n > p.left() * 8)
        return false;
      if (p.Byte())
        defined.assign(static_cast<size_t>(n), true);
      else
        defined = p.Bits(n);
      if (p.Byte() != 0)
        return false;
      for (size_t i = 0; i < defined.size() && !p.bad; i++)
        if (defined[i])
          attr_dir[i] = (p.Word() & 0x10) != 0;  // FILE_ATTRIBUTE_DIRECTORY
      break;
    }
    default: break;  // times, start positions, padding
    }
    if (p.bad || empty_stream.size() != n)
      return false;
  }
  if (r.bad)
    return false;
  // the files with data take the folders' streams in order
  size_t folder = 0, in_folder = 0, sub = 0;
  size_t k = 0;  // the index among the empty-stream files
  a->items.reserve(static_cast<size_t>(n));
  for (size_t i = 0; i < n; i++)
  {
    Item it;
    it.entry.key = std::move(names[i]);
    if (empty_stream[i])
    {
      const bool is_file = k < empty_file.size() && empty_file[k];
      const bool is_anti = k < anti.size() && anti[k];
      k++;
      if (is_anti)  // a deletion mark of an update archive, not a file
        continue;
      it.entry.directory = !is_file || attr_dir[i];
    }
    else
    {
      while (folder < a->main.folders.size() && in_folder >= a->main.folders[folder].subs)
        folder++, in_folder = 0;
      if (folder >= a->main.folders.size() || sub >= a->main.sub_sizes.size())
        return false;
      it.stream = true;
      it.folder = folder;
      it.sub = sub;
      it.entry.size = a->main.sub_sizes[sub];
      in_folder++;
      sub++;
    }
    a->items.push_back(std::move(it));
  }
  return sub == a->main.sub_sizes.size();
}

bool ReadHeader(Reader& r, Archive* a, std::uint64_t file_size)
{
  std::uint64_t type = r.Number();
  if (type == kArchiveProperties)
  {
    while (!r.bad && r.Number() != kEnd)
      r.SkipData();
    type = r.Number();
  }
  if (type == kAdditionalStreamsInfo)
  {
    Streams ignored;
    if (!ReadStreams(r, &ignored))
      return false;
    type = r.Number();
  }
  if (type == kMainStreamsInfo)
  {
    if (!ReadStreams(r, &a->main) || !PlacePacks(&a->main, file_size))
      return false;
    type = r.Number();
  }
  if (type == kFilesInfo)
  {
    if (!ReadFiles(r, a))
      return false;
    type = r.Number();
  }
  return !r.bad && type == kEnd;
}

bool Open(File& file, Archive* a, std::string* why)
{
  if (!file.ok())
    return Fail(why, "The file could not be opened.");
  std::uint8_t sig[32];
  static const std::uint8_t magic[6] = {'7', 'z', 0xBC, 0xAF, 0x27, 0x1C};
  if (!file.Read(0, sig, 32) || std::memcmp(sig, magic, 6) != 0)
    return Fail(why, "The file is not a 7z archive.");
  if (sig[6] != 0)
    return Fail(why, "The archive is from a newer 7z version that cannot be read.");
  if (lzma_crc32(sig + 12, 20, 0) != U32(sig + 8))
    return Fail(why, "The archive's start header is damaged.");
  const std::uint64_t offset = U64(sig + 12), size = U64(sig + 20);
  if (size == 0)
    return true;  // an empty archive
  if (offset > file.size() - 32 || size > file.size() - 32 - offset)
    return Fail(why, "The archive's header lies outside the file.");
  if (size > kMostHeader)
    return Fail(why, "The archive's header is too large.");
  std::vector<std::uint8_t> header(static_cast<size_t>(size));
  if (!file.Read(32 + offset, header.data(), size))
    return Fail(why, "The file could not be read.");
  if (lzma_crc32(header.data(), header.size(), 0) != U32(sig + 28))
    return Fail(why, "The archive's header is damaged.");
  // a packed header unpacks to the header (or, in principle, to another packed one)
  for (int depth = 0; depth < 4; depth++)
  {
    Reader r;
    r.p = header.data();
    r.n = header.size();
    const std::uint64_t type = r.Number();
    if (type == kHeader)
      return ReadHeader(r, a, file.size()) ? true : Fail(why, "The archive's header is damaged.");
    if (type != kEncodedHeader)
      return Fail(why, "The archive's header is damaged.");
    Streams s;
    if (!ReadStreams(r, &s) || !PlacePacks(&s, file.size()) || s.folders.empty())
      return Fail(why, "The archive's header is damaged.");
    const Folder& f = s.folders[0];
    if (f.size() > kMostHeader)
      return Fail(why, "The archive's header is too large.");
    std::vector<std::uint8_t> unpacked(static_cast<size_t>(f.size()));
    {
      FolderStream stream;
      if (!stream.Open(&file, f, why) || !stream.Read(unpacked.data(), unpacked.size(), why))
        return false;
    }
    if (f.crc_defined && lzma_crc32(unpacked.data(), unpacked.size(), 0) != f.crc)
      return Fail(why, "The archive's header is damaged.");
    header = std::move(unpacked);
  }
  return Fail(why, "The archive's header is damaged.");
}
}  // namespace

bool Is7z(const std::string& path)
{
  File file(path);
  std::uint8_t m[6];
  static const std::uint8_t magic[6] = {'7', 'z', 0xBC, 0xAF, 0x27, 0x1C};
  return file.ok() && file.Read(0, m, 6) && std::memcmp(m, magic, 6) == 0;
}

bool SevenZList(const std::string& path, std::vector<Entry>* out, std::string* why)
{
  File file(path);
  Archive a;
  if (!Open(file, &a, why))
    return false;
  out->clear();
  out->reserve(a.items.size());
  for (Item& it : a.items)
    out->push_back(std::move(it.entry));
  return true;
}

bool SevenZEach(const std::string& path, std::uint64_t largest, const Wanted& wanted, const Take& take, const Cancelled& cancelled, std::string* why)
{
  File file(path);
  Archive a;
  if (!Open(file, &a, why))
    return false;
  const auto& folders = a.main.folders;
  // which entries are wanted, asked once each, and the last stream each folder must be unpacked to
  std::vector<bool> want(a.items.size());
  std::vector<std::uint64_t> last(folders.size(), UINT64_MAX);
  for (size_t i = 0; i < a.items.size(); i++)
  {
    const Item& it = a.items[i];
    want[i] = wanted(it.entry);
    if (want[i] && it.stream && it.entry.size <= largest)
      last[it.folder] = it.sub;
  }
  // a wanted entry in a folder that cannot be unpacked refuses the archive before any is handed over
  for (size_t f = 0; f < folders.size(); f++)
    if (last[f] != UINT64_MAX)
    {
      std::vector<size_t> chain;
      if (!FolderStream::Chain(folders[f], &chain, why))
        return false;
    }
  std::vector<std::uint8_t> scratch(kChunk);
  std::unique_ptr<FolderStream> stream;  // the folder being unpacked
  size_t open_folder = SIZE_MAX;
  auto stopped = [&] { return cancelled && cancelled(); };
  for (size_t i = 0; i < a.items.size(); i++)
  {
    if (stopped())
      return true;
    const Item& it = a.items[i];
    if (!it.stream)
    {
      if (want[i])
        take(it.entry, std::vector<std::uint8_t>());
      continue;
    }
    if (last[it.folder] == UINT64_MAX || it.sub > last[it.folder])
      continue;  // nothing more wanted from this folder: it is not unpacked further
    if (open_folder != it.folder)
    {
      // the folder before is dropped; a fresh decoder for this one
      stream.reset();
      stream = std::make_unique<FolderStream>();
      if (!stream->Open(&file, folders[it.folder], why))
        return false;
      open_folder = it.folder;
    }
    const std::uint64_t size = it.entry.size;
    const bool collect = want[i] && size <= largest;
    std::vector<std::uint8_t> bytes;
    if (collect)
      bytes.resize(static_cast<size_t>(size));
    std::uint32_t crc = 0;
    for (std::uint64_t done = 0; done < size;)
    {
      if ((done & ((4u << 20) - 1)) == 0 && done > 0 && stopped())
        return true;
      const size_t n = size - done < kChunk ? static_cast<size_t>(size - done) : kChunk;
      std::uint8_t* to = collect ? bytes.data() + done : scratch.data();
      if (!stream->Read(to, n, why))
        return false;
      if (collect)
        crc = lzma_crc32(to, n, crc);
      done += n;
    }
    if (!collect)
      continue;
    if (a.main.sub_crc_defined[it.sub] && crc != a.main.sub_crcs[it.sub])
      return Fail(why, "An entry's CRC does not match its data.");
    take(it.entry, std::move(bytes));
  }
  return true;
}
}  // namespace mods::raw
