// archive_zip.cpp: a .zip's entries (archive_raw.h). The container is read by hand (APPNOTE 6.3: the end record, the
// zip64 end record and its locator, the central directory, the local headers); data descriptors need no reading, as
// the central directory holds every entry's sizes and CRC. Stored (0) and deflated (8) entries are unpacked: deflate by
// stb_image's raw-deflate decoder (port/native/menu/third_party/stb_image.h, the one the menu already carries), compiled
// in here as a private copy. CRC-32 from liblzma (lzma_crc32, the library the program links for its replays).
// The archive is somebody else's file: every size, offset and count is checked against the file before it is used.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "archive_raw.h"

#include <climits>
#include <cstdio>
#include <cstring>

#include <lzma.h>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace mods::raw
{
namespace
{
// The largest central directory read (50,000 entries take ~5 MB); a larger one is refused, never allocated.
constexpr std::uint64_t kMostDirectory = 256ull << 20;
// stb's decoder takes int lengths
constexpr std::uint64_t kIntMost = static_cast<std::uint64_t>(INT_MAX);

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

std::uint16_t U16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | p[1] << 8); }
std::uint32_t U32(const std::uint8_t* p) { return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24; }
std::uint64_t U64(const std::uint8_t* p) { return U32(p) | static_cast<std::uint64_t>(U32(p + 4)) << 32; }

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

// The length of the well-formed UTF-8 sequence at p (no overlong forms, no surrogates, at most U+10FFFF), or 0.
size_t Utf8At(const std::uint8_t* p, size_t n)
{
  const std::uint8_t b = p[0];
  if (b < 0x80)
    return 1;
  size_t len;
  std::uint32_t c;
  if (b >= 0xC2 && b <= 0xDF)
    len = 2, c = b & 0x1F;
  else if (b >= 0xE0 && b <= 0xEF)
    len = 3, c = b & 0x0F;
  else if (b >= 0xF0 && b <= 0xF4)
    len = 4, c = b & 0x07;
  else
    return 0;
  if (n < len)
    return 0;
  for (size_t i = 1; i < len; i++)
  {
    if ((p[i] & 0xC0) != 0x80)
      return 0;
    c = c << 6 | (p[i] & 0x3F);
  }
  if ((len == 3 && (c < 0x800 || (c >= 0xD800 && c <= 0xDFFF))) || (len == 4 && (c < 0x10000 || c > 0x10FFFF)))
    return 0;
  return len;
}

bool ValidUtf8(const std::uint8_t* p, size_t n)
{
  for (size_t i = 0; i < n;)
  {
    const size_t len = Utf8At(p + i, n - i);
    if (len == 0)
      return false;
    i += len;
  }
  return true;
}

// The bytes as UTF-8, each malformed byte as U+FFFD
std::string Utf8Mended(const std::uint8_t* p, size_t n)
{
  std::string s;
  for (size_t i = 0; i < n;)
  {
    const size_t len = Utf8At(p + i, n - i);
    if (len == 0)
    {
      PutUtf8(&s, 0xFFFD);
      i++;
    }
    else
    {
      s.append(reinterpret_cast<const char*>(p + i), len);
      i += len;
    }
  }
  return s;
}

// IBM code page 437, the zip format's encoding of names without the UTF-8 flag: bytes 0x80-0xFF
const std::uint16_t kCp437[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};

std::string Name(const std::uint8_t* p, size_t n, bool utf8_flag)
{
  if (ValidUtf8(p, n))
    return std::string(reinterpret_cast<const char*>(p), n);
  if (utf8_flag)
    return Utf8Mended(p, n);
  std::string s;
  for (size_t i = 0; i < n; i++)
    PutUtf8(&s, p[i] < 0x80 ? p[i] : kCp437[p[i] - 0x80]);
  return s;
}

struct Item
{
  Entry entry;
  std::uint16_t flags = 0, method = 0;
  std::uint32_t crc = 0;
  std::uint64_t packed = 0, local = 0;
};

bool Fail(std::string* why, const char* sentence)
{
  if (why)
    *why = sentence;
  return false;
}

// The central directory's entries: false and a sentence when the archive's records do not hold together.
bool Directory(File& file, std::vector<Item>* items, std::string* why)
{
  if (!file.ok())
    return Fail(why, "The file could not be opened.");
  const std::uint64_t size = file.size();
  if (size < 22)
    return Fail(why, "The file is too short to be a zip archive.");
  // the end record: the last "PK\5\6" whose comment ends inside the file
  const std::uint64_t tail_len = size < 65557 ? size : 65557;
  std::vector<std::uint8_t> tail(static_cast<size_t>(tail_len));
  if (!file.Read(size - tail_len, tail.data(), tail_len))
    return Fail(why, "The file could not be read.");
  std::uint64_t end = UINT64_MAX;  // the end record's offset in the file
  for (std::uint64_t i = tail_len - 22 + 1; i-- > 0;)
  {
    const std::uint8_t* p = tail.data() + i;
    if (U32(p) == 0x06054b50 && i + 22 + U16(p + 20) <= tail_len)
    {
      end = size - tail_len + i;
      break;
    }
  }
  if (end == UINT64_MAX)
    return Fail(why, "The file has no zip end record.");
  const std::uint8_t* e = tail.data() + (end - (size - tail_len));
  std::uint64_t disk = U16(e + 4), cd_disk = U16(e + 6), count_disk = U16(e + 8), count = U16(e + 10);
  std::uint64_t cd_size = U32(e + 12), cd_offset = U32(e + 16);
  std::uint64_t cd_end = end;  // where the central directory should end
  bool zip64 = false;
  // the zip64 locator, just in front of the end record
  if (end >= 20)
  {
    std::uint8_t loc[20];
    if (!file.Read(end - 20, loc, 20))
      return Fail(why, "The file could not be read.");
    if (U32(loc) == 0x07064b50)
    {
      const std::uint64_t at = U64(loc + 8);
      std::uint8_t r[56];
      if (U32(loc + 4) != 0 || U32(loc + 16) > 1)
        return Fail(why, "The archive is split over several files.");
      if (at >= end - 20 || !file.Read(at, r, 56) || U32(r) != 0x06064b50)
        return Fail(why, "The zip64 end record is not where its locator says.");
      zip64 = true;
      disk = U32(r + 16), cd_disk = U32(r + 20), count_disk = U64(r + 24), count = U64(r + 32);
      cd_size = U64(r + 40), cd_offset = U64(r + 48);
      cd_end = at;
    }
  }
  if (disk != 0 || cd_disk != 0 || count_disk != count)
    return Fail(why, "The archive is split over several files.");
  if (cd_size > cd_end || cd_offset > cd_end - cd_size)
  {
    // a central directory past its end record: only data put in front of the archive (a self-extractor) moves it
    // the other way, so this one points outside the file
    return Fail(why, "The central directory points outside the file.");
  }
  if (cd_size > kMostDirectory)
    return Fail(why, "The central directory is too large.");
  // data in front of the archive (a self-extracting program) moves every offset by the same amount
  std::uint64_t shift = 0;
  if (cd_size > 0)
  {
    std::uint8_t sig[4];
    if (!file.Read(cd_offset, sig, 4) || U32(sig) != 0x02014b50)
    {
      shift = cd_end - cd_size - cd_offset;
      if (shift == 0 || !file.Read(cd_offset + shift, sig, 4) || U32(sig) != 0x02014b50)
        return Fail(why, "The central directory is not where the end record says.");
    }
  }
  else if (count != 0)
    return Fail(why, "The central directory is missing.");
  std::vector<std::uint8_t> cd(static_cast<size_t>(cd_size));
  if (!file.Read(cd_offset + shift, cd.data(), cd_size))
    return Fail(why, "The central directory could not be read.");
  items->clear();
  items->reserve(static_cast<size_t>(count < cd_size / 46 ? count : cd_size / 46));
  size_t at = 0;
  while (at < cd.size())
  {
    if (cd.size() - at < 46 || U32(cd.data() + at) != 0x02014b50)
      return Fail(why, "The central directory holds a broken record.");
    const std::uint8_t* h = cd.data() + at;
    const size_t name_len = U16(h + 28), extra_len = U16(h + 30), comment_len = U16(h + 32);
    if (cd.size() - at - 46 < name_len + extra_len + comment_len)
      return Fail(why, "The central directory holds a broken record.");
    Item it;
    it.flags = U16(h + 8);
    it.method = U16(h + 10);
    it.crc = U32(h + 16);
    it.packed = U32(h + 20);
    it.entry.size = U32(h + 24);
    std::uint64_t start_disk = U16(h + 34);
    it.local = U32(h + 42);
    const std::uint8_t* name = h + 46;
    it.entry.key = Name(name, name_len, (it.flags & 0x0800) != 0);
    // the extra fields: zip64 sizes and offset, Info-ZIP's UTF-8 name
    const std::uint8_t* x = name + name_len;
    for (size_t k = 0; k + 4 <= extra_len;)
    {
      const std::uint16_t id = U16(x + k);
      const size_t len = U16(x + k + 2);
      if (k + 4 + len > extra_len)
        break;
      const std::uint8_t* d = x + k + 4;
      if (id == 0x0001)
      {
        size_t o = 0;
        auto take64 = [&](std::uint64_t* v) {
          if (o + 8 > len)
            return false;
          *v = U64(d + o);
          o += 8;
          return true;
        };
        bool good = true;
        if (it.entry.size == 0xFFFFFFFFu)
          good = good && take64(&it.entry.size);
        if (it.packed == 0xFFFFFFFFu)
          good = good && take64(&it.packed);
        if (it.local == 0xFFFFFFFFu)
          good = good && take64(&it.local);
        if (good && start_disk == 0xFFFF && o + 4 <= len)
          start_disk = U32(d + o);
        if (!good)
          return Fail(why, "An entry's zip64 sizes are missing.");
      }
      else if (id == 0x7075 && len >= 5 && d[0] == 1)
      {
        // the name in UTF-8, valid while the CRC of the stored name matches
        if (lzma_crc32(name, name_len, 0) == U32(d + 1) && ValidUtf8(d + 5, len - 5))
          it.entry.key.assign(reinterpret_cast<const char*>(d + 5), len - 5);
      }
      k += 4 + len;
    }
    if (start_disk != 0)
      return Fail(why, "The archive is split over several files.");
    it.local += shift;
    if (it.local >= size)
      return Fail(why, "An entry points outside the file.");
    const std::string& k = it.entry.key;
    it.entry.directory = !k.empty() && (k.back() == '/' || k.back() == '\\') && it.entry.size == 0;
    items->push_back(std::move(it));
    at += 46 + name_len + extra_len + comment_len;
  }
  // a count past 65,535 wraps in the plain end record (some programs write it so)
  if (items->size() != count && (zip64 || (items->size() & 0xFFFF) != count))
    return Fail(why, "The central directory's entry count disagrees with its records.");
  return true;
}

bool Readable(const Item& it, std::string* why)
{
  if (it.flags & 0x0041)
    return Fail(why, "The archive has encrypted files, which cannot be read.");
  if (it.method != 0 && it.method != 8)
  {
    if (why)
      *why = "The archive uses compression method " + std::to_string(it.method) + ", which cannot be read (only stored and deflate).";
    return false;
  }
  return true;
}

// An entry is unpacked when it fits the caller's largest and stb's int lengths
bool Fits(const Item& it, std::uint64_t largest) { return it.entry.size <= largest && it.entry.size <= kIntMost && it.packed <= kIntMost; }

// The entry's bytes, whole, with its CRC checked
bool Unpack(File& file, const Item& it, std::vector<std::uint8_t>* out, std::string* why)
{
  std::uint8_t h[30];
  if (!file.Read(it.local, h, 30) || U32(h) != 0x04034b50)
    return Fail(why, "An entry's local header is missing.");
  const std::uint64_t data = it.local + 30 + U16(h + 26) + U16(h + 28);
  if (data > file.size() || it.packed > file.size() - data)
    return Fail(why, "An entry's data runs past the end of the file.");
  const size_t n = static_cast<size_t>(it.entry.size);
  if (it.method == 0)
  {
    if (it.packed != it.entry.size)
      return Fail(why, "A stored entry's sizes disagree.");
    out->resize(n);
    if (!file.Read(data, out->data(), n))
      return Fail(why, "The file could not be read.");
  }
  else
  {
    // deflate unpacks to at most ~1032 times its size: a larger claim is refused before anything is allocated
    if (it.entry.size > it.packed * 1032 + 1024)
      return Fail(why, "An entry's deflate data is broken.");
    // and a deflate stream is never much larger than what it unpacks to: no more is read, whatever the header says
    std::uint64_t packed = it.packed, bound = it.entry.size + it.entry.size / 128 + 65536;
    if (packed > bound)
      packed = bound;
    if (packed > kIntMost)
      packed = kIntMost;
    std::vector<std::uint8_t> in(static_cast<size_t>(packed));
    if (!file.Read(data, in.data(), packed))
      return Fail(why, "The file could not be read.");
    out->resize(n);
    char spare = 0;
    char* to = n ? reinterpret_cast<char*>(out->data()) : &spare;
    const int got = stbi_zlib_decode_noheader_buffer(to, static_cast<int>(n), reinterpret_cast<const char*>(in.data()), static_cast<int>(packed));
    if (got < 0 || static_cast<size_t>(got) != n)
      return Fail(why, "An entry's deflate data is broken.");
  }
  if (lzma_crc32(out->data(), out->size(), 0) != it.crc)
    return Fail(why, "An entry's CRC does not match its data.");
  return true;
}
}  // namespace

bool IsZip(const std::string& path)
{
  File file(path);
  std::uint8_t m[4];
  if (!file.ok() || !file.Read(0, m, 4))
    return false;
  return m[0] == 'P' && m[1] == 'K' && ((m[2] == 3 && m[3] == 4) || (m[2] == 5 && m[3] == 6) || (m[2] == 7 && m[3] == 8));
}

bool ZipList(const std::string& path, std::vector<Entry>* out, std::string* why)
{
  File file(path);
  std::vector<Item> items;
  if (!Directory(file, &items, why))
    return false;
  out->clear();
  out->reserve(items.size());
  for (Item& it : items)
    out->push_back(std::move(it.entry));
  return true;
}

bool ZipEach(const std::string& path, std::uint64_t largest, const Wanted& wanted, const Take& take, const Cancelled& cancelled, std::string* why)
{
  File file(path);
  std::vector<Item> items;
  if (!Directory(file, &items, why))
    return false;
  // which entries are wanted, asked once each; an entry that cannot be unpacked refuses the archive before any is
  // handed over
  std::vector<bool> want(items.size());
  for (size_t i = 0; i < items.size(); i++)
  {
    want[i] = wanted(items[i].entry);
    if (want[i] && !items[i].entry.directory && Fits(items[i], largest) && !Readable(items[i], why))
      return false;
  }
  for (size_t i = 0; i < items.size(); i++)
  {
    if (cancelled && cancelled())
      return true;
    if (!want[i])
      continue;
    const Item& it = items[i];
    if (it.entry.directory)
    {
      take(it.entry, std::vector<std::uint8_t>());
      continue;
    }
    if (!Fits(it, largest))
      continue;
    std::vector<std::uint8_t> bytes;
    if (!Unpack(file, it, &bytes, why))
      return false;
    take(it.entry, std::move(bytes));
  }
  return true;
}
}  // namespace mods::raw
