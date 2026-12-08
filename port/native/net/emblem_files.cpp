// emblem_files.cpp: the emblems' disk cache and the hide list on a worker thread (emblem_files.h).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "emblem_files.h"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

namespace fs = std::filesystem;

namespace fzgx::net
{
namespace
{
constexpr const char* kExt = ".rgb5a3";

bool IsName(const std::string& n)
{
  if (n.size() != 64)
    return false;
  for (char c : n)
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
      return false;
  return true;
}
bool IsTag(const std::string& t)
{
  if (t.size() != 4)
    return false;
  for (char c : t)
    if (!((c >= '2' && c <= '9') || (c >= 'A' && c <= 'Z')))
      return false;
  return true;
}
// a line of the hide list: "TAG NAME" (the name as shown then: letters, digits, spaces and . - &)
bool ParseHidden(const std::string& line, std::string& tag, std::string& name)
{
  if (line.size() < 5 || line[4] != ' ')
    return false;
  tag = line.substr(0, 4), name = line.substr(5, 32);
  while (!name.empty() && (name.back() == '\r' || name.back() == ' '))
    name.pop_back();
  return IsTag(tag);
}

// ---- the cache file (emblem_files.h): a head, the table of the slots, then the slots ----
// head (64 bytes): "FZEMSLOT", u32 version, u32 slots, u32 slot size, the rest zero. Table at 64: an entry a slot, 48
// bytes: the name (the SHA-256, 32 bytes), u64 its last use (a count, the highest the newest), u32 valid (1), u32 zero.
// Slot i at 64 KiB + i * 8 KiB. Little-endian. A file that is not this (another version, another size) is made anew.
constexpr const char* kSlotsFile = "emblems.slots";
constexpr char kMagic[8] = {'F', 'Z', 'E', 'M', 'S', 'L', 'O', 'T'};
constexpr std::uint32_t kVersion = 1;
constexpr std::size_t kSlotBytes = sizeof(EmblemBytes), kHead = 64, kEntry = 48, kSlotsAt = 65536;
static_assert(kHead + EmblemFiles::kMostFiles * kEntry <= kSlotsAt, "the table fits before the slots");

void Put32(std::uint8_t* p, std::uint32_t v)
{
  for (int i = 0; i < 4; ++i)
    p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
void Put64(std::uint8_t* p, std::uint64_t v)
{
  for (int i = 0; i < 8; ++i)
    p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
std::uint32_t Get32(const std::uint8_t* p)
{
  std::uint32_t v = 0;
  for (int i = 3; i >= 0; --i)
    v = v << 8 | p[i];
  return v;
}
std::uint64_t Get64(const std::uint8_t* p)
{
  std::uint64_t v = 0;
  for (int i = 7; i >= 0; --i)
    v = v << 8 | p[i];
  return v;
}
// a name (64 hex digits) as its 32 bytes, and back
void NameBytes(const std::string& name, std::uint8_t* out)
{
  auto nib = [](char c) { return static_cast<std::uint8_t>(c <= '9' ? c - '0' : c - 'a' + 10); };
  for (std::size_t i = 0; i < 32; ++i)
    out[i] = static_cast<std::uint8_t>(nib(name[2 * i]) << 4 | nib(name[2 * i + 1]));
}
std::string NameOf(const std::uint8_t* b)
{
  static const char* const hex = "0123456789abcdef";
  std::string s(64, '0');
  for (std::size_t i = 0; i < 32; ++i)
    s[2 * i] = hex[b[i] >> 4], s[2 * i + 1] = hex[b[i] & 15];
  return s;
}

class Slots
{
public:
  ~Slots()
  {
    if (f_)
      std::fclose(f_);
  }
  // the file opened and its table read; made anew when it is missing or not this layout. False: no cache file.
  bool Open(const fs::path& file, std::string* said)
  {
    e_.assign(EmblemFiles::kMostFiles, Entry{});
    f_ = std::fopen(file.string().c_str(), "r+b");
    std::vector<std::uint8_t> t(kHead + e_.size() * kEntry);
    if (f_ && std::fread(t.data(), 1, t.size(), f_) == t.size() && std::memcmp(t.data(), kMagic, 8) == 0 &&
        Get32(&t[8]) == kVersion && Get32(&t[12]) == e_.size() && Get32(&t[16]) == kSlotBytes)
    {
      for (std::size_t i = 0; i < e_.size(); ++i)
      {
        const std::uint8_t* p = &t[kHead + i * kEntry];
        if (Get32(p + 40) != 1)
          continue;
        const std::string name = NameOf(p);
        const int other = Find(name);   // (a name twice: the newer kept)
        if (other >= 0 && e_[other].used >= Get64(p + 32))
          continue;
        if (other >= 0)
          e_[other] = Entry{};
        e_[i].name = name, e_[i].used = Get64(p + 32), e_[i].valid = true;
        clock_ = std::max(clock_, e_[i].used);
      }
      *said = std::to_string(Count()) + " pictures in " + file.string();
      return true;
    }
    if (f_)
      std::fclose(f_);
    const bool was = f_ != nullptr;
    f_ = std::fopen(file.string().c_str(), "w+b");   // (the head and an empty table; the slots grow as they are used)
    std::fill(t.begin(), t.end(), 0);
    std::memcpy(t.data(), kMagic, 8);
    Put32(&t[8], kVersion), Put32(&t[12], static_cast<std::uint32_t>(e_.size())), Put32(&t[16], kSlotBytes);
    if (!f_ || std::fwrite(t.data(), 1, t.size(), f_) != t.size() || std::fflush(f_) != 0)
    {
      if (f_)
        std::fclose(f_), f_ = nullptr;
      *said = "no cache file at " + file.string() + " (it cannot be written)";
      return false;
    }
    *said = std::string(was ? "made anew (it was not this layout): " : "made: ") + file.string();
    return true;
  }
  int Find(const std::string& name) const
  {
    for (std::size_t i = 0; i < e_.size(); ++i)
      if (e_[i].valid && e_[i].name == name)
        return static_cast<int>(i);
    return -1;
  }
  std::size_t Count() const
  {
    return static_cast<std::size_t>(std::count_if(e_.begin(), e_.end(), [](const Entry& e) { return e.valid; }));
  }
  bool Read(int slot, EmblemBytes* pic)
  {
    return f_ && Seek(kSlotsAt + static_cast<std::size_t>(slot) * kSlotBytes) &&
           std::fread(pic->data(), 1, pic->size(), f_) == pic->size();
  }
  // used now: the last to go
  void Touch(int slot)
  {
    e_[slot].used = ++clock_;
    PutEntry(slot);
  }
  // its bytes are not its name's: the slot is free again
  void Drop(int slot)
  {
    e_[slot] = Entry{};
    PutEntry(slot);
  }
  // a free slot, else the one used longest ago: its bytes first, then its entry (a crash between them leaves the
  // old entry over the new bytes, which no longer hash to its name: that slot is dropped at its read). -1 not written.
  int Write(const std::string& name, const EmblemBytes& pic)
  {
    if (!f_)
      return -1;
    int at = 0;
    for (std::size_t i = 0; i < e_.size(); ++i)
      if (!e_[i].valid || (e_[at].valid && e_[i].used < e_[at].used))
      {
        at = static_cast<int>(i);
        if (!e_[i].valid)
          break;
      }
    if (!Seek(kSlotsAt + static_cast<std::size_t>(at) * kSlotBytes) ||
        std::fwrite(pic.data(), 1, pic.size(), f_) != pic.size() || std::fflush(f_) != 0)
      return -1;
    e_[at].name = name, e_[at].used = ++clock_, e_[at].valid = true;
    return PutEntry(at) ? at : -1;
  }

private:
  struct Entry
  {
    std::string name;
    std::uint64_t used = 0;
    bool valid = false;
  };
  bool Seek(std::size_t at) { return std::fseek(f_, static_cast<long>(at), SEEK_SET) == 0; }
  bool PutEntry(int slot)
  {
    std::uint8_t p[kEntry] = {};
    if (e_[slot].valid)
    {
      NameBytes(e_[slot].name, p);
      Put64(p + 32, e_[slot].used);
      Put32(p + 40, 1);
    }
    return f_ && Seek(kHead + static_cast<std::size_t>(slot) * kEntry) && std::fwrite(p, 1, kEntry, f_) == kEntry &&
           std::fflush(f_) == 0;
  }
  std::FILE* f_ = nullptr;
  std::vector<Entry> e_;
  std::uint64_t clock_ = 0;
};
}  // namespace

struct EmblemFiles::Job
{
  enum Kind { Read, Write, SaveHidden } kind = Read;
  std::string name;
  EmblemBytes pic{};
  std::vector<std::pair<std::string, std::string>> hidden;
};

struct EmblemFiles::Worker
{
  std::mutex m;
  std::condition_variable wake;
  std::deque<Job> jobs;
  std::vector<Got> done;
  std::vector<std::string> said;
  bool loaded = false;                                        // the hide list read (loadedList is the file's)
  std::vector<std::pair<std::string, std::string>> loadedList;
  bool stop = false;
  std::thread thread;
  Slots slots;   // the worker's own: the cache file
};

EmblemFiles::EmblemFiles(std::string cache_dir, std::string hide_file, Hash hash)
    : cacheDir_(std::move(cache_dir)), hideFile_(std::move(hide_file)), hash_(std::move(hash)), w_(new Worker)
{
  w_->thread = std::thread([this] { Run(); });
}

EmblemFiles::~EmblemFiles()
{
  {
    std::lock_guard<std::mutex> l(w_->m);
    w_->stop = true;
  }
  w_->wake.notify_one();
  if (w_->thread.joinable())
    w_->thread.join();
  delete w_;
}

void EmblemFiles::Post(Job job)
{
  {
    std::lock_guard<std::mutex> l(w_->m);
    w_->jobs.push_back(std::move(job));
  }
  w_->wake.notify_one();
}

void EmblemFiles::Want(const std::string& name)
{
  if (!CacheOn() || !IsName(name))
    return;
  Job j;
  j.kind = Job::Read, j.name = name;
  Post(std::move(j));
}

void EmblemFiles::Put(const std::string& name, const EmblemBytes& pic)
{
  if (!CacheOn() || !IsName(name))
    return;
  Job j;
  j.kind = Job::Write, j.name = name, j.pic = pic;
  Post(std::move(j));
}

std::vector<EmblemFiles::Got> EmblemFiles::Take()
{
  std::vector<Got> out;
  std::vector<std::pair<std::string, std::string>> loaded;
  bool merge = false;
  {
    std::lock_guard<std::mutex> l(w_->m);
    out.swap(w_->done);
    if (w_->loaded)
      merge = true, loaded.swap(w_->loadedList), w_->loaded = false;
  }
  if (merge)   // (the file's entries, under any change made before it was read)
    for (auto& e : loaded)
      if (!Hidden(e.first) && hidden_.size() < kMostHidden)
        hidden_.push_back(std::move(e));
  return out;
}

std::vector<std::string> EmblemFiles::TakeSaid()
{
  std::vector<std::string> out;
  std::lock_guard<std::mutex> l(w_->m);
  out.swap(w_->said);
  return out;
}

bool EmblemFiles::Hidden(const std::string& tag) const
{
  if (tag.empty())
    return false;
  for (const auto& e : hidden_)
    if (e.first == tag)
      return true;
  return false;
}

void EmblemFiles::Hide(const std::string& tag, const std::string& name, bool hide)
{
  if (!IsTag(tag))
    return;
  const auto it = std::find_if(hidden_.begin(), hidden_.end(), [&](const auto& e) { return e.first == tag; });
  if (hide == (it != hidden_.end()))
    return;
  if (hide)
  {
    if (hidden_.size() >= kMostHidden)
      hidden_.erase(hidden_.begin());   // (the oldest out)
    std::string n = name.substr(0, 32);
    for (char& c : n)
      if (c == '\n' || c == '\r')
        c = ' ';
    hidden_.emplace_back(tag, n);
  }
  else
    hidden_.erase(it);
  if (hideFile_.empty())
    return;
  Job j;
  j.kind = Job::SaveHidden, j.hidden = hidden_;
  Post(std::move(j));
}

void EmblemFiles::Run()
{
  auto say = [this](std::string s) {
    std::lock_guard<std::mutex> l(w_->m);
    if (w_->said.size() < 64)
      w_->said.push_back(std::move(s));
  };
  // first the hide list, then the cache's files as they stand (the one used longest ago first)
  {
    std::vector<std::pair<std::string, std::string>> list;
    if (!hideFile_.empty())
      if (FILE* f = std::fopen(hideFile_.c_str(), "rb"))
      {
        char line[128];
        std::string tag, name;
        while (std::fgets(line, sizeof line, f) && list.size() < kMostHidden)
          if (ParseHidden(line, tag, name))
            list.emplace_back(tag, name);
        std::fclose(f);
      }
    std::lock_guard<std::mutex> l(w_->m);
    w_->loadedList = std::move(list), w_->loaded = true;
  }
  std::error_code e;
  bool cache = CacheOn();
  if (cache)
  {
    fs::create_directories(fs::path(cacheDir_), e);
    std::string said;
    cache = w_->slots.Open(fs::path(cacheDir_) / kSlotsFile, &said);
    say("emblem cache: " + said);
  }
  if (cache)
  {
    // the cache before (one file a picture, CACHE/emblems/<name>.rgb5a3): taken into the slots, the one used longest
    // ago first (so the newest stay the newest), each checked by its hash; each file taken removed by its own path.
    // A file whose bytes are not its name's is not taken and left as it is.
    std::vector<std::pair<fs::file_time_type, fs::path>> old;
    for (fs::directory_iterator it(fs::path(cacheDir_), e), end; !e && it != end; it.increment(e))
    {
      const std::string file = it->path().filename().string();
      if (file.size() == 64 + std::char_traits<char>::length(kExt) && file.compare(64, std::string::npos, kExt) == 0 &&
          IsName(file.substr(0, 64)))
      {
        std::error_code te;
        old.emplace_back(fs::last_write_time(it->path(), te), it->path());
      }
    }
    std::sort(old.begin(), old.end());
    std::size_t moved = 0, left = 0;
    for (const auto& [when, path] : old)
    {
      const std::string name = path.filename().string().substr(0, 64);
      EmblemBytes pic{};
      bool good = false;
      if (FILE* f = std::fopen(path.string().c_str(), "rb"))
      {
        const std::size_t n = std::fread(pic.data(), 1, pic.size(), f);
        const bool more = std::fgetc(f) != EOF;
        std::fclose(f);
        good = n == pic.size() && !more && hash_(pic.data(), pic.size()) == name;
      }
      if (good && (w_->slots.Find(name) >= 0 || w_->slots.Write(name, pic) >= 0))
      {
        std::error_code re;
        fs::remove(path, re);
        ++moved;
      }
      else
        ++left;
    }
    if (!old.empty())
      say("emblem cache: the files of before taken in: " + std::to_string(moved) + " moved into the cache file and removed" +
          (left ? ", " + std::to_string(left) + " not taken (their bytes are not their names') left as they are" : ""));
  }
  for (;;)
  {
    Job job;
    {
      std::unique_lock<std::mutex> l(w_->m);
      w_->wake.wait(l, [this] { return w_->stop || !w_->jobs.empty(); });
      if (w_->stop)
        return;
      job = std::move(w_->jobs.front());
      w_->jobs.pop_front();
    }
    if (job.kind == Job::Read)
    {
      Got g;
      g.name = job.name;
      const int slot = cache ? w_->slots.Find(job.name) : -1;
      if (slot >= 0)
      {
        if (w_->slots.Read(slot, &g.pic) && hash_(g.pic.data(), g.pic.size()) == job.name)
        {
          g.found = true;
          w_->slots.Touch(slot);   // (used now: the last to go)
        }
        else
        {
          g.pic = EmblemBytes{};
          w_->slots.Drop(slot);
          say("emblem cache: " + job.name.substr(0, 8) + " dropped (its slot's bytes are not its name's)");
        }
      }
      std::lock_guard<std::mutex> l(w_->m);
      w_->done.push_back(std::move(g));
    }
    else if (job.kind == Job::Write)
    {
      if (!cache || w_->slots.Find(job.name) >= 0)
        continue;
      if (w_->slots.Write(job.name, job.pic) < 0)
        say("emblem cache: " + job.name.substr(0, 8) + " not written");
    }
    else
    {
      const fs::path f = fs::path(hideFile_), part = fs::path(hideFile_ + ".part");
      fs::create_directories(f.parent_path(), e);
      bool ok = false;
      if (FILE* o = std::fopen(part.string().c_str(), "wb"))
      {
        ok = true;
        for (const auto& h : job.hidden)
          ok = std::fprintf(o, "%s %s\n", h.first.c_str(), h.second.c_str()) > 0 && ok;
        ok = std::fclose(o) == 0 && ok;
      }
      if (ok)
      {
        fs::rename(part, f, e);
        ok = !e;
      }
      say(ok ? "emblems: the hide list saved (" + std::to_string(job.hidden.size()) + " players)" : "emblems: the hide list not saved");
    }
  }
}
}  // namespace fzgx::net
