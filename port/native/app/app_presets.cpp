// app_presets.cpp: the presets' store (app_presets.h): the pages' lists (main thread), their folders read, written and
// deleted on a worker of the store's own.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "app_presets.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <cwchar>   // (_wremove)
#endif

#include <picojson.h>

#include "app_json.h"

namespace fs = std::filesystem;

namespace
{
constexpr std::uintmax_t MOST_FILE = 64 * 1024;   // a preset file's most
constexpr std::size_t MOST_READ = 4096;           // a folder's .fzpreset files read at most (the first by name)
constexpr std::size_t NAME_BYTES = 95;            // (menu_presets.h menu_preset's name[96])
const char* const PAGE_WORD[APP_PRESETS_PAGES] = {"lobby", "practice"};
const char* const PAGE_FOLDER[APP_PRESETS_PAGES] = {"Lobby", "Practice"};

// UTF-8 text and paths both ways (C++20: a path's u8string is of char8_t; Windows' narrow paths are its code page)
fs::path P(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }
std::string U(const fs::path& p)
{
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}

// ---- names ----
// the code points of UTF-8 text; false when it is not UTF-8
bool Decode(const std::string& s, std::u32string* out)
{
  out->clear();
  for (std::size_t i = 0; i < s.size();)
  {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (n < 0 || i + static_cast<std::size_t>(n) >= s.size())
      return false;
    char32_t cp = n == 0 ? c : n == 1 ? (c & 0x1F) : n == 2 ? (c & 0x0F) : (c & 0x07);
    for (int k = 1; k <= n; ++k)
    {
      const unsigned char d = static_cast<unsigned char>(s[i + static_cast<std::size_t>(k)]);
      if ((d & 0xC0) != 0x80)
        return false;
      cp = (cp << 6) | (d & 0x3F);
    }
    static const char32_t least[4] = {0, 0x80, 0x800, 0x10000};
    if (cp < least[n] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
      return false;
    out->push_back(cp);
    i += static_cast<std::size_t>(n) + 1;
  }
  return true;
}
void Encode(char32_t c, std::string* out)
{
  if (c < 0x80)
    out->push_back(static_cast<char>(c));
  else if (c < 0x800)
    out->push_back(static_cast<char>(0xC0 | (c >> 6))), out->push_back(static_cast<char>(0x80 | (c & 0x3F)));
  else if (c < 0x10000)
    out->push_back(static_cast<char>(0xE0 | (c >> 12))), out->push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F))),
        out->push_back(static_cast<char>(0x80 | (c & 0x3F)));
  else
    out->push_back(static_cast<char>(0xF0 | (c >> 18))), out->push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F))),
        out->push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F))), out->push_back(static_cast<char>(0x80 | (c & 0x3F)));
}
// a letter's small form: ASCII, Latin-1, Latin Extended-A, Greek and Cyrillic (the cases a name is likely to differ by)
char32_t Fold(char32_t c)
{
  if (c >= 'A' && c <= 'Z')
    return c + 32;
  if (c < 0x80)
    return c;
  if (c >= 0xC0 && c <= 0xDE && c != 0xD7)
    return c + 32;
  if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177))
    return c | 1;
  if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E))
    return (c & 1) ? c + 1 : c;
  if (c == 0x178)
    return 0xFF;
  if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2)
    return c + 32;
  if (c >= 0x410 && c <= 0x42F)
    return c + 32;
  if (c >= 0x400 && c <= 0x40F)
    return c + 80;
  return c;
}
std::string KeyOf(const std::string& name)
{
  std::u32string cps;
  std::string out;
  if (!Decode(name, &cps))
    return name;
  for (char32_t c : cps)
    Encode(Fold(c), &out);
  return out;
}
std::string Trim(const std::string& s)
{
  std::size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n'))
    ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
    --b;
  return s.substr(a, b - a);
}
// a name a preset can have (trimmed): 1..32 UTF-16 units, 95 bytes at most, UTF-8 with no control characters
bool NameOk(const std::string& name)
{
  std::u32string cps;
  if (name.empty() || name.size() > NAME_BYTES || !Decode(name, &cps))
    return false;
  std::size_t units = 0;
  for (char32_t c : cps)
  {
    if (c < 0x20 || c == 0x7F)
      return false;
    units += c >= 0x10000 ? 2 : 1;
  }
  return units <= APP_PRESET_NAME_UNITS;
}
std::string SafeStem(const std::string& name)
{
  std::u32string cps;
  if (!Decode(name, &cps))
    return {};
  std::string out;
  for (char32_t c : cps)
    if (c < 0x20 || c == 0x7F || std::strchr("<>:\"/\\|?*", static_cast<int>(c < 0x80 ? c : 1)) != nullptr)
      out.push_back('_');
    else
      Encode(c, &out);
  while (!out.empty() && (out.back() == '.' || out.back() == ' '))
    out.pop_back();
  // a device's name (before the first dot, any case) is no file's on Windows: CON, PRN, AUX, NUL, COM1..9, LPT1..9
  const std::string base = KeyOf(out.substr(0, out.find('.')));
  static const char* const devices[] = {"con", "prn", "aux", "nul"};
  bool device = false;
  for (const char* d : devices)
    device = device || base == d;
  if (base.size() == 4 && (base.compare(0, 3, "com") == 0 || base.compare(0, 3, "lpt") == 0) && base[3] >= '1' && base[3] <= '9')
    device = true;
  if (device)
    out.insert(base.size(), "_");
  return out;
}

// ---- the file ----
using app_json::SkipValue;   // (the file's check, shared: app_json.h)
// the raw text of the top-level object's member `key` (the file as written), "" none
std::string RawMember(const std::string& s, const char* key)
{
  std::size_t i = s.find('{');
  if (i == std::string::npos)
    return {};
  ++i;
  for (;;)
  {
    const std::size_t k0 = s.find('"', i);
    if (k0 == std::string::npos)
      return {};
    const std::size_t k1 = SkipValue(s, k0);
    if (k1 == std::string::npos)
      return {};
    picojson::value k;
    const std::string name = picojson::parse(k, s.substr(k0, k1 - k0)).empty() && k.is<std::string>() ? k.get<std::string>() : "";
    std::size_t c = s.find(':', k1);
    if (c == std::string::npos)
      return {};
    std::size_t v0 = c + 1;
    while (v0 < s.size() && (s[v0] == ' ' || s[v0] == '\t' || s[v0] == '\r' || s[v0] == '\n'))
      ++v0;
    const std::size_t v1 = SkipValue(s, v0);
    if (v1 == std::string::npos)
      return {};
    if (name == key)
      return s.substr(v0, v1 - v0);
    i = s.find(',', v1);
    if (i == std::string::npos)
      return {};
    ++i;
  }
}
std::string Text(const picojson::object& o, const char* key)
{
  const auto it = o.find(key);
  return it != o.end() && it->second.is<std::string>() ? it->second.get<std::string>() : std::string();
}

struct Preset
{
  std::string name, key, mode, mode_file, mode_hash, body;
  fs::path path;
  std::string path_u8;
};
using List = std::vector<std::shared_ptr<Preset>>;

// the body's mode members into p; false when the body is not one JSON object
bool TakeBody(const std::string& body, Preset* p)
{
  picojson::value v;
  if (!app_json::Parseable(body) || !picojson::parse(v, body).empty() || !v.is<picojson::object>())
    return false;
  const picojson::object& o = v.get<picojson::object>();
  p->mode = Text(o, "mode"), p->mode_file = Text(o, "modeFile"), p->mode_hash = Text(o, "modeHash");
  p->body = body;
  return true;
}

// a JSON string of UTF-8 text: '"', '\\' and the control characters escaped, nothing else ('/' as it is)
std::string Quoted(const std::string& s)
{
  std::string out = "\"";
  for (const char c : s)
    if (c == '"' || c == '\\')
      out += '\\', out += c;
    else if (static_cast<unsigned char>(c) < 0x20)
    {
      char u[8];
      std::snprintf(u, sizeof u, "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
      out += u;
    }
    else
      out += c;
  return out + "\"";
}

std::string FileText(int page, const Preset& p)
{
  return std::string("{\"piconetPreset\":1,\"page\":\"") + PAGE_WORD[page] + "\",\"name\":" + Quoted(p.name) +
         ",\"body\":" + p.body + "}\n";
}

bool ByName(const std::shared_ptr<Preset>& a, const std::shared_ptr<Preset>& b)
{
  return a->key != b->key ? a->key < b->key : a->path_u8 < b->path_u8;
}

void Say(const std::string& line) { std::fprintf(stderr, "presets: %s\n", line.c_str()); }

// ---- the worker ----
struct Job
{
  enum Kind { SCAN, WRITE, REMOVE } kind;
  int page;
  fs::path path;
  std::string text, what;
  uint64_t gen;
};
struct Scanned
{
  int page;
  uint64_t gen;
  List list;
  std::set<std::string> files;   // every .fzpreset file's name in the folder (folded): a new file's name avoids them
};

fs::path s_root;
bool s_open = false;
// (never destroyed: the worker waits on them for the program's whole life, as app_modes.cpp's)
std::mutex& s_m = *new std::mutex;
std::condition_variable& s_cv = *new std::condition_variable;
std::deque<Job>& s_jobs = *new std::deque<Job>;
std::vector<Scanned>& s_done = *new std::vector<Scanned>;
bool s_working = false, s_started = false;
bool s_scan_waits[APP_PRESETS_PAGES] = {};   // a scan of the page queued and not yet begun

// the main thread's
List s_list[APP_PRESETS_PAGES];
std::set<std::string> s_files[APP_PRESETS_PAGES];
List s_gone;   // presets replaced or deleted this frame: their texts stay until the next frame
uint32_t s_rev[APP_PRESETS_PAGES] = {};
uint64_t s_gen[APP_PRESETS_PAGES] = {};

fs::path Folder(int page) { return s_root / PAGE_FOLDER[page]; }

// (on the worker: the folder as the scan was asked, never s_root, which the main thread changes: app_presets_open)
Scanned Scan(int page, uint64_t gen, const fs::path& dir)
{
  Scanned out{page, gen, {}, {}};
  std::error_code e;
  std::vector<fs::path> files;
  if (fs::is_directory(dir, e))
    for (fs::directory_iterator it(dir, e), end; !e && it != end; it.increment(e))
    {
      const fs::path& f = it->path();
      if (KeyOf(U(f.extension())) != ".fzpreset" || !it->is_regular_file(e))
        continue;
      files.push_back(f);
      out.files.insert(KeyOf(U(f.filename())));
    }
  std::sort(files.begin(), files.end());
  if (files.size() > MOST_READ)
  {
    Say(std::string(PAGE_WORD[page]) + ": " + std::to_string(files.size()) + " files, the first " + std::to_string(MOST_READ) + " read");
    files.resize(MOST_READ);
  }
  int skipped = 0;
  for (const fs::path& f : files)
  {
    const std::string fu = U(f);
    const std::uintmax_t size = fs::file_size(f, e);
    if (e || size > MOST_FILE)
    {
      Say("skipped " + fu + (e ? ": it cannot be read" : ": over 64 KB"));
      ++skipped;
      continue;
    }
    std::ifstream in(f, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    picojson::value v;
    // (deep nesting overflowed this worker's stack; 1e999 ended the program: checked first, app_json.h)
    const bool parseable = app_json::Parseable(text);
    const std::string err = parseable ? picojson::parse(v, text) : std::string("not parsed");
    const picojson::object* o = err.empty() && v.is<picojson::object>() ? &v.get<picojson::object>() : nullptr;
    const auto mark = o ? o->find("piconetPreset") : picojson::object::const_iterator();
    const auto body = o ? o->find("body") : picojson::object::const_iterator();
    std::string why;
    if (!parseable)
      why = "not a preset (nested more than 64 deep, cut short, or a number too large)";
    else if (!o)
      why = "not a preset (not one JSON object)";
    else if (mark == o->end() || !mark->second.is<double>() || mark->second.get<double>() != 1)
      why = "not a preset (no \"piconetPreset\":1)";
    else if (Text(*o, "page") != PAGE_WORD[page])
      why = "not a preset of this page (\"page\":\"" + Text(*o, "page") + "\")";
    else if (body == o->end() || !body->second.is<picojson::object>())
      why = "not a preset (no \"body\" object)";
    auto p = std::make_shared<Preset>();
    if (why.empty())
    {
      std::string raw = RawMember(text, "body");
      if (raw.size() + 1 > APP_PRESET_BODY_MAX)
        why = "its body is over " + std::to_string(APP_PRESET_BODY_MAX - 1) + " bytes";
      else if (!TakeBody(raw, p.get()))
        why = "not a preset (its body is not read)";
    }
    if (why.empty())
    {
      p->name = Trim(Text(*o, "name"));
      if (!NameOk(p->name))
        p->name = Trim(U(f.stem()));
      if (!NameOk(p->name))
        why = "no name a preset can have";
    }
    if (!why.empty())
    {
      Say("skipped " + fu + ": " + why);
      ++skipped;
      continue;
    }
    p->key = KeyOf(p->name), p->path = f, p->path_u8 = fu;
    out.list.push_back(std::move(p));
  }
  std::sort(out.list.begin(), out.list.end(), ByName);
  // one preset a name: the first file by its name keeps it
  List kept;
  for (auto& p : out.list)
    if (!kept.empty() && kept.back()->key == p->key)
      Say("skipped " + p->path_u8 + ": the name \"" + p->name + "\" is " + kept.back()->path_u8 + "'s"), ++skipped;
    else
      kept.push_back(std::move(p));
  out.list = std::move(kept);
  if (out.list.size() > APP_PRESETS_MOST)
  {
    Say(std::string(PAGE_WORD[page]) + ": " + std::to_string(out.list.size()) + " presets, the first " +
        std::to_string(APP_PRESETS_MOST) + " by name listed (the rest not)");
    out.list.resize(APP_PRESETS_MOST);
  }
  Say(std::string(PAGE_WORD[page]) + ": " + std::to_string(out.list.size()) + " presets in " + U(dir) +
      (skipped ? " (" + std::to_string(skipped) + " files skipped)" : ""));
  return out;
}

void Run(Job& j)
{
  std::error_code e;
  if (j.kind == Job::SCAN)
  {
    Scanned s = Scan(j.page, j.gen, j.path);
    const std::lock_guard lock(s_m);
    s_done.push_back(std::move(s));
    return;
  }
  if (j.kind == Job::WRITE)
  {
    // written beside the file and moved over it (as settings.json): a save over a preset never leaves it cut short or
    // empty (a write stopped half way, a full disc); the scan reads .fzpreset files only, never the one beside
    fs::create_directories(j.path.parent_path(), e);
    fs::path beside = j.path;
    beside += ".saving";
    bool ok;
    {
      std::ofstream out(beside, std::ios::binary | std::ios::trunc);
      out.write(j.text.data(), static_cast<std::streamsize>(j.text.size()));
      out.close();
      ok = static_cast<bool>(out);
    }
    if (ok)
    {
      fs::rename(beside, j.path, e);   // (replaces the file: MoveFileEx's REPLACE_EXISTING on Windows)
      ok = !e;
    }
    if (!ok)
      fs::remove(beside, e);
    Say(ok ? "saved \"" + j.what + "\" to " + U(j.path) + " (" + std::to_string(j.text.size()) + " bytes)"
           : "\"" + j.what + "\" NOT saved: " + U(j.path) + " cannot be written (the file as it was)");
    return;
  }
  // REMOVE: exactly that one file, never a folder
  if (!fs::is_regular_file(j.path, e))
  {
    Say("\"" + j.what + "\": " + U(j.path) + " is not a file (nothing deleted)");
    return;
  }
#if defined(_WIN32)
  const int rc = _wremove(j.path.c_str());
#else
  const int rc = std::remove(j.path.c_str());
#endif
  Say(rc == 0 ? "deleted \"" + j.what + "\": " + U(j.path) : "\"" + j.what + "\": " + U(j.path) + " NOT deleted");
}

void Work()
{
  for (;;)
  {
    Job j;
    {
      std::unique_lock lock(s_m);
      s_cv.wait(lock, [] { return !s_jobs.empty(); });
      j = std::move(s_jobs.front());
      s_jobs.pop_front();
      if (j.kind == Job::SCAN)
        s_scan_waits[j.page] = false;
      s_working = true;
    }
    Run(j);
    const std::lock_guard lock(s_m);
    s_working = false;
  }
}

// a job queued (s_m held)
void Queue(Job j)
{
  if (j.kind == Job::SCAN)
  {
    if (s_scan_waits[j.page])
      return;
    s_scan_waits[j.page] = true;
  }
  s_jobs.push_back(std::move(j));
  if (!s_started)
  {
    s_started = true;
    std::thread(Work).detach();   // (it lives as long as the program: never joined)
  }
  s_cv.notify_one();
}

bool PageOk(int page) { return page >= 0 && page < APP_PRESETS_PAGES; }
int Find(int page, const std::string& key)
{
  for (std::size_t i = 0; i < s_list[page].size(); ++i)
    if (s_list[page][i]->key == key)
      return static_cast<int>(i);
  return -1;
}
}  // namespace

extern "C" void app_presets_open(const char* folder)
{
  const bool open = folder && *folder;
  const fs::path root = open ? fs::path(folder) : fs::path();   // (the system's narrow path: Windows' code page)
  if (open == s_open && root == s_root)
    return;
  const bool again = s_open;
  s_open = open, s_root = root;
  if (!again)
    return;
  // another folder (Options > Storage moved the Presets folder): the lists are the new folder's from now on, read
  // again (a scan of the old one under way comes back as stale: s_gen), never the old folder's until a restart
  for (int page = 0; page < APP_PRESETS_PAGES; ++page)
  {
    for (auto& p : s_list[page])
      s_gone.push_back(std::move(p));
    s_list[page].clear(), s_files[page].clear();
    ++s_rev[page], ++s_gen[page];
    if (s_open)
    {
      const std::lock_guard lock(s_m);
      Queue({Job::SCAN, page, Folder(page), {}, {}, s_gen[page]});
    }
  }
  Say("the Presets folder is now " + U(s_root) + ": its presets read again");
}

extern "C" void app_presets_scan(int page)
{
  if (!PageOk(page) || !s_open)
    return;
  const std::lock_guard lock(s_m);
  Queue({Job::SCAN, page, Folder(page), {}, {}, s_gen[page]});
}

extern "C" int app_presets_frame(void)
{
  s_gone.clear();
  std::vector<Scanned> done;
  {
    const std::lock_guard lock(s_m);
    done.swap(s_done);
  }
  int changed = 0;
  for (Scanned& s : done)
  {
    if (s.gen != s_gen[s.page])   // (a save, a delete or another folder since it was asked: read again, after those)
    {
      if (s_open)
      {
        const std::lock_guard lock(s_m);
        Queue({Job::SCAN, s.page, Folder(s.page), {}, {}, s_gen[s.page]});
      }
      continue;
    }
    for (auto& p : s_list[s.page])
      s_gone.push_back(std::move(p));
    s_list[s.page] = std::move(s.list);
    s_files[s.page] = std::move(s.files);
    ++s_rev[s.page];
    changed = 1;
  }
  return changed;
}

extern "C" int app_presets_idle(void)
{
  const std::lock_guard lock(s_m);
  return s_jobs.empty() && !s_working;
}

extern "C" uint32_t app_presets_rev(int page) { return PageOk(page) ? s_rev[page] : 0; }

extern "C" int app_presets_count(int page) { return PageOk(page) ? static_cast<int>(s_list[page].size()) : 0; }

extern "C" int app_presets_get(int page, int i, app_preset_view* out)
{
  if (!PageOk(page) || i < 0 || static_cast<std::size_t>(i) >= s_list[page].size() || !out)
    return 0;
  const Preset& p = *s_list[page][static_cast<std::size_t>(i)];
  out->name = p.name.c_str(), out->mode = p.mode.c_str(), out->mode_file = p.mode_file.c_str();
  out->mode_hash = p.mode_hash.c_str(), out->body = p.body.c_str(), out->file = p.path_u8.c_str();
  return 1;
}

extern "C" int app_presets_file_name(const char* name, char* out, int bytes)
{
  const std::string stem = SafeStem(Trim(name ? name : ""));
  const std::string file = stem.empty() ? std::string() : stem + ".fzpreset";
  if (file.empty() || !out || bytes <= 0 || file.size() + 1 > static_cast<std::size_t>(bytes))
    return 0;
  std::memcpy(out, file.c_str(), file.size() + 1);
  return 1;
}

extern "C" int app_presets_save(int page, const char* name_in, const char* body)
{
  if (!PageOk(page) || !s_open || !name_in || !body)
    return 0;
  const std::string name = Trim(name_in);
  const std::string stem = SafeStem(name);
  auto p = std::make_shared<Preset>();
  if (!NameOk(name) || stem.empty())
  {
    Say(std::string(PAGE_WORD[page]) + ": \"" + name + "\" is not a name a preset can have (not saved)");
    return 0;
  }
  if (std::strlen(body) + 1 > APP_PRESET_BODY_MAX || !TakeBody(body, p.get()))
  {
    Say(std::string(PAGE_WORD[page]) + ": \"" + name + "\" not saved: its body is not one JSON object under " +
        std::to_string(APP_PRESET_BODY_MAX) + " bytes");
    return 0;
  }
  p->name = name, p->key = KeyOf(name);
  List& list = s_list[page];
  const int at = Find(page, p->key);
  if (at >= 0)   // the same name (whatever its case): that preset replaced, in its own file
  {
    p->path = list[static_cast<std::size_t>(at)]->path, p->path_u8 = list[static_cast<std::size_t>(at)]->path_u8;
    s_gone.push_back(std::move(list[static_cast<std::size_t>(at)]));
    list.erase(list.begin() + at);
  }
  else
  {
    if (list.size() >= APP_PRESETS_MOST)
    {
      Say(std::string(PAGE_WORD[page]) + ": \"" + name + "\" not saved: the page has " + std::to_string(APP_PRESETS_MOST) + " presets");
      return 0;
    }
    // a file name no other preset's and no other file's of the folder (two names can be made safe alike: "a/b", "a_b")
    std::set<std::string> taken = s_files[page];
    for (const auto& q : list)
      taken.insert(KeyOf(U(q->path.filename())));
    std::string file = stem + ".fzpreset";
    for (int n = 2; taken.count(KeyOf(file)); ++n)
      file = stem + " (" + std::to_string(n) + ").fzpreset";
    p->path = Folder(page) / P(file), p->path_u8 = U(p->path);
    s_files[page].insert(KeyOf(file));
  }
  list.insert(std::upper_bound(list.begin(), list.end(), p, ByName), p);
  ++s_rev[page], ++s_gen[page];
  const std::lock_guard lock(s_m);
  Queue({Job::WRITE, page, p->path, FileText(page, *p), p->name, 0});
  return 1;
}

extern "C" void app_presets_remove(int page, int i)
{
  if (!PageOk(page) || i < 0 || static_cast<std::size_t>(i) >= s_list[page].size())
    return;
  List& list = s_list[page];
  std::shared_ptr<Preset> p = list[static_cast<std::size_t>(i)];
  list.erase(list.begin() + i);
  s_files[page].erase(KeyOf(U(p->path.filename())));
  ++s_rev[page], ++s_gen[page];
  {
    const std::lock_guard lock(s_m);
    Queue({Job::REMOVE, page, p->path, {}, p->name, 0});
  }
  s_gone.push_back(std::move(p));
}
