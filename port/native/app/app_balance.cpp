// app_balance.cpp: the stat packs the program has (app_balance.h): the built-ins from the protocol's pack files, Stock,
// and the player's own .fzstats files of the Balance folder, each read by the core's reader of a pack file
// (fzgx/stat_pack_text.h: the launcher's StatPackText) and kept as a match start carries one (setup.stats). The
// folder's reading runs on a worker thread, as the modes' (app_modes.cpp); the list is swapped in whole at a frame's
// start (app_balance_frame).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "app_balance.h"

#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "app_modes.g.h"
#include "fzgx/stat_pack_text.h"

namespace fs = std::filesystem;

namespace
{
constexpr std::size_t MOST_FILE = 1u << 20;   // a pack file's most (the two built-ins are under 40 KB)
constexpr std::size_t MOST_FILES = 200;       // the Balance folder's files read at most

// One pack. Never freed and never changed once made: a race's set-up keeps its texts' addresses
struct Pack
{
  int group = APP_BALANCE_STOCK;
  std::string name, author, version, label, fingerprint, json, file;
  bool stock = false;
  int values = 0;
};
using List = std::vector<const Pack*>;

std::string s_folder;
List s_built_in;                      // read at the open; never changes
List s_list;                          // the menu's (main thread)
// (never destroyed: the worker waits on them for the program's whole life, as app_modes.cpp's)
std::mutex& s_m = *new std::mutex;
std::condition_variable& s_cv = *new std::condition_variable;
std::shared_ptr<List>& s_done = *new std::shared_ptr<List>;   // a finished scan's, taken at the next frame
bool s_asked = false, s_started = false;
std::vector<std::string> s_adds, s_removes;   // files to copy in (paths), files to remove (names)
int s_add_state = 0;                  // the last add: 1 added, -1 refused (worker; taken once by the page)
std::string s_add_name, s_add_why;
// every player's pack ever read, by file name, fingerprint and name: the same file read again is the same Pack
std::map<std::string, const Pack*>& s_known = *new std::map<std::string, const Pack*>;

std::string JsonText(const std::string& t)
{
  std::string out = "\"";
  for (const char c : t)
  {
    if (c == '"' || c == '\\')
      out.push_back('\\');
    out.push_back(c);
  }
  return out + "\"";
}

Pack* Made(const fzgx::stats::PackOfAFile& p, int group, const std::string& file)
{
  auto* pack = new Pack;
  pack->group = group;
  pack->name = p.name, pack->author = p.author, pack->version = p.version, pack->fingerprint = p.fingerprint, pack->file = file;
  pack->label = p.version.empty() ? p.name : p.name + " v" + p.version;
  pack->json = "{\"name\":" + JsonText(p.name) + ",\"fingerprint\":\"" + p.fingerprint + "\",\"values\":\"" + p.values + "\"}";
  pack->values = static_cast<int>(p.values.size() / 8);   // (base64 of 6 bytes an entry: 8 characters)
  return pack;
}

bool IsPackFile(const fs::path& p)
{
  std::string ext = p.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext == ".fzstats";
}

bool ReadFile(const fs::path& path, std::string* out)
{
  std::error_code e;
  const auto size = fs::file_size(path, e);
  if (e || size > MOST_FILE)
    return false;
  std::ifstream f(path, std::ios::binary);
  if (!f)
    return false;
  std::ostringstream s;
  s << f.rdbuf();
  *out = s.str();
  return true;
}

// the built-ins: the protocol's own pack files, carried as text (app_modes.g.h); GX Unleashed first, the rest by name
void ReadBuiltIns()
{
  static const struct
  {
    const char *file, *text;
  } files[APP_BUILTIN_PACKS_N] = APP_BUILTIN_PACKS_INIT;
  for (const auto& f : files)
  {
    std::string why;
    const std::optional<fzgx::stats::PackOfAFile> p = fzgx::stats::PackOfText(f.text, &why);
    if (!p)   // (the protocol's own files: a build whose reader refuses one is a broken build)
    {
      std::fprintf(stderr, "modes: the stat pack %s is not read: %s\n", f.file, why.c_str());
      continue;
    }
    s_built_in.push_back(Made(*p, APP_BALANCE_BUILT_IN, ""));
    std::fprintf(stderr, "modes: stat pack %s (%s), fingerprint %s\n", p->name.c_str(), f.file, p->fingerprint.c_str());
  }
  std::stable_sort(s_built_in.begin(), s_built_in.end(), [](const Pack* a, const Pack* b) {
    const bool da = a->name == APP_BALANCE_DEFAULT, db = b->name == APP_BALANCE_DEFAULT;
    return da != db ? da : a->name < b->name;
  });
  auto* stock = new Pack;
  stock->name = stock->label = "Stock", stock->stock = true;
  s_built_in.push_back(stock);
}

bool Named(const List& list, const std::string& name)
{
  return std::any_of(list.begin(), list.end(), [&](const Pack* p) { return p->name == name; });
}

// the built-ins, then the folder's packs by name (one name, one pack: a later one of a name is left out)
std::shared_ptr<List> Scan(const std::string& folder)
{
  auto list = std::make_shared<List>(s_built_in);
  if (folder.empty())
    return list;
  std::vector<fs::path> files;
  std::error_code e;
  for (fs::directory_iterator it(fs::path(folder), e), end; !e && it != end && files.size() < MOST_FILES; it.increment(e))
    if (it->is_regular_file(e) && IsPackFile(it->path()))
      files.push_back(it->path());
  std::sort(files.begin(), files.end());
  List yours;
  for (const fs::path& path : files)
  {
    const std::string file = path.filename().string();
    std::string text, why;
    if (!ReadFile(path, &text))
    {
      std::fprintf(stderr, "balance: %s is not read (a .fzstats of 1 MiB at most)\n", file.c_str());
      continue;
    }
    const std::optional<fzgx::stats::PackOfAFile> p = fzgx::stats::PackOfText(text, &why);
    if (!p)
    {
      std::fprintf(stderr, "balance: %s is no stat pack: %s\n", file.c_str(), why.c_str());
      continue;
    }
    if (Named(*list, p->name) || Named(yours, p->name))
    {
      std::fprintf(stderr, "balance: %s is left out: the list has a pack named %s already\n", file.c_str(), p->name.c_str());
      continue;
    }
    const std::string key = file + "\n" + p->fingerprint + "\n" + p->name + "\n" + p->author + "\n" + p->version;
    const Pack*& known = s_known[key];   // (the worker's alone)
    if (!known)
      known = Made(*p, APP_BALANCE_YOURS, file);
    yours.push_back(known);
  }
  std::stable_sort(yours.begin(), yours.end(), [](const Pack* a, const Pack* b) { return a->name < b->name; });
  list->insert(list->end(), yours.begin(), yours.end());
  return list;
}

// a file copied into the folder (a file of the same name and other text is kept beside it, " (2)" and on); the name it
// has there, or "" and why
std::string CopyIn(const std::string& folder, const std::string& from, std::string* why)
{
  // the launcher's words (HostPackFile.Read): a file of any name is read; what is no pack is said
  const fs::path src(from);
  std::string text, bad;
  std::error_code size_e;
  if (const auto size = fs::file_size(src, size_e); !size_e && size > MOST_FILE)
  {
    *why = "That file is too big for a stat pack.";
    return {};
  }
  if (!ReadFile(src, &text))
  {
    *why = "That file can't be read.";
    return {};
  }
  const std::optional<fzgx::stats::PackOfAFile> p = fzgx::stats::PackOfText(text, &bad);
  if (!p)
  {
    std::fprintf(stderr, "balance: %s is no stat pack: %s\n", from.c_str(), bad.c_str());
    *why = "Not a stat pack: " + bad;
    return {};
  }
  std::error_code e;
  const fs::path dir(folder);
  fs::create_directories(dir, e);
  const std::string stem = src.stem().string();
  for (int k = 1; k < 100; ++k)
  {
    const std::string name = k == 1 ? stem + ".fzstats" : stem + " (" + std::to_string(k) + ").fzstats";
    const fs::path to = dir / name;
    std::string there;
    if (fs::exists(to, e))
    {
      if (ReadFile(to, &there) && there == text)
        return name;
      continue;
    }
    std::ofstream o(to, std::ios::binary);
    o.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!o)
    {
      *why = "The file could not be written";
      return {};
    }
    std::fprintf(stderr, "balance: %s copied into the Balance folder as %s\n", from.c_str(), name.c_str());
    return name;
  }
  *why = "The file could not be written";
  return {};
}

void Work()
{
  std::unique_lock lock(s_m);
  for (;;)
  {
    s_cv.wait(lock, [] { return s_asked || !s_adds.empty() || !s_removes.empty(); });
    auto adds = std::move(s_adds);
    auto removes = std::move(s_removes);
    s_adds.clear(), s_removes.clear();
    s_asked = false;
    const std::string folder = s_folder;
    lock.unlock();
    for (const std::string& name : removes)
    {
      std::error_code e;
      const fs::path file = fs::path(folder) / name;
      if (IsPackFile(file) && file.filename().string() == name && fs::remove(file, e))
        std::fprintf(stderr, "balance: %s removed from the Balance folder\n", name.c_str());
    }
    int state = 0;
    std::string added, why;
    for (const std::string& from : adds)
    {
      added = CopyIn(folder, from, &why);
      state = added.empty() ? -1 : 1;
    }
    auto list = Scan(folder);
    std::fprintf(stderr, "balance: the list read: %zu packs, %zu of the player's, from %s\n", list->size(),
                 list->size() - s_built_in.size(), folder.empty() ? "no folder" : folder.c_str());
    if (state == 1)   // the added file's pack must be in the list (one of its name was there already otherwise)
    {
      const bool in = std::any_of(list->begin(), list->end(), [&](const Pack* p) { return p->file == added; });
      if (!in)
        state = -1, why = "A pack of that name is in the list already";
    }
    lock.lock();
    s_done = list;
    if (state)
      s_add_state = state, s_add_name = added, s_add_why = why;
  }
}

void Ask()   // (under s_m)
{
  if (!s_started)
  {
    std::thread(Work).detach();   // (it lives as long as the program: never joined, so never in the way of the exit)
    s_started = true;
  }
  s_cv.notify_one();
}

const Pack* At(int i)
{
  return i >= 0 && static_cast<std::size_t>(i) < s_list.size() ? s_list[static_cast<std::size_t>(i)] : nullptr;
}
}  // namespace

extern "C" void app_balance_open(const char* folder)
{
  if (s_built_in.empty())
    ReadBuiltIns();
  s_list = s_built_in;
  const std::lock_guard lock(s_m);
  s_folder = folder && *folder ? folder : "";
}

extern "C" const char* app_balance_folder(void) { return s_folder.c_str(); }

extern "C" void app_balance_scan(void)
{
  const std::lock_guard lock(s_m);
  s_asked = true;
  Ask();
}

extern "C" int app_balance_frame(void)
{
  std::shared_ptr<List> done;
  {
    const std::lock_guard lock(s_m);
    done = std::move(s_done);
    s_done.reset();
  }
  if (!done || *done == s_list)
    return 0;
  s_list = *done;
  return 1;
}

extern "C" int app_balance_count(void) { return static_cast<int>(s_list.size()); }

extern "C" int app_balance_get(int i, app_balance_view* out)
{
  const Pack* p = At(i);
  if (!p || !out)
    return 0;
  out->group = p->group;
  out->name = p->name.c_str(), out->author = p->author.c_str(), out->fingerprint = p->fingerprint.c_str();
  out->version = p->version.c_str(), out->label = p->label.c_str();
  out->stats_json = p->stock ? nullptr : p->json.c_str();
  out->file = p->file.c_str();
  out->values = p->values;
  return 1;
}

extern "C" int app_balance_find(const char* name)
{
  if (name)
    for (std::size_t i = 0; i < s_list.size(); ++i)
      if (s_list[i]->name == name)
        return static_cast<int>(i);
  return -1;
}

extern "C" const char* app_balance_label(const char* name)
{
  const Pack* p = At(app_balance_find(name));
  return p ? p->label.c_str() : name ? name : "";
}

extern "C" int app_balance_add_file(const char* path)
{
  const std::lock_guard lock(s_m);
  if (s_folder.empty() || !path || !*path)
    return -1;
  s_adds.emplace_back(path);
  Ask();
  return 0;
}

extern "C" int app_balance_take_added(int* at, char* why, int n)
{
  int state;
  std::string name, text;
  {
    const std::lock_guard lock(s_m);
    if (!s_add_state || s_done)   // (an add's list is taken first: its place is the new list's)
      return 0;
    state = s_add_state, name = s_add_name, text = s_add_why;
    s_add_state = 0;
  }
  if (at)
  {
    *at = -1;
    for (std::size_t i = 0; i < s_list.size(); ++i)
      if (state == 1 && s_list[i]->file == name)
        *at = static_cast<int>(i);
  }
  if (why && n > 0)
    std::snprintf(why, static_cast<std::size_t>(n), "%s", text.c_str());
  return state;
}

extern "C" int app_balance_remove(int i)
{
  const Pack* p = At(i);
  if (!p || p->group != APP_BALANCE_YOURS || p->file.empty())
    return -1;
  const std::lock_guard lock(s_m);
  s_removes.push_back(p->file);
  Ask();
  return 0;
}
