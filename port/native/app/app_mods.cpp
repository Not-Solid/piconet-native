// app_mods.cpp: the player's mods (app_mods.h): the Mods folder through port/native/mods (the launcher's mod library in
// C++), the start's overlay, and the Mods page's list with its acts. One worker thread does every read, write, import
// and picture; the list the menu reads is the main thread's.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "app_mods.h"
#include "app_report.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "../menu/menu_create.h"
#include "app_balance.h"
#include "fzgx/mod_files.h"
#include "fzgx/stat_pack_text.h"
#include "mods/mods.h"
#include "mods/statpack.h"

// the mods' pictures (a PNG each): stb_image, as the menu's own imports decode theirs; a private copy of this unit
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wcast-qual"
#endif
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

#if defined(_WIN32)
#define APP_PROGRAM_ABI __attribute__((sysv_abi))   // (a host unit's call into the program's: README-windows.md "Calls")
#else
#define APP_PROGRAM_ABI
#endif
// the player's disc as the program reads it (app_create.c over app_disc.h): its files by entry, the disc's own bytes
// whatever mod's file lies over them
extern "C" APP_PROGRAM_ABI int app_create_disc_count(void);
extern "C" APP_PROGRAM_ABI int app_create_disc_name(uint32_t n, char* out, uint32_t size);
extern "C" APP_PROGRAM_ABI int32_t app_create_disc_entry(const char* path);
extern "C" APP_PROGRAM_ABI uint32_t app_create_disc_length(uint32_t n);
extern "C" APP_PROGRAM_ABI int64_t app_create_disc_read(uint32_t n, void* buf, uint32_t len);

namespace fs = std::filesystem;

namespace
{
constexpr int PIC_W = 512, PIC_H = 288;            // a card's picture at most (the mod's own, scaled to fit)
constexpr std::uintmax_t PIC_FILE = 8u << 20;      // the import keeps no picture larger (ModImport's rule)
constexpr int PIC_SIDE = 8192;                      // nor one wider or taller (the renderer's PNG reader's too: png_io.hpp kMaxSide)

struct TheDisc : mods::Disc
{
  std::vector<std::string> Paths() const override
  {
    std::vector<std::string> out;
    const int n = app_create_disc_count();
    char name[1024];
    for (int i = 1; i < n; ++i)
      if (app_create_disc_name(static_cast<uint32_t>(i), name, sizeof name) == 0)
        out.emplace_back(name);
    return out;
  }
  std::optional<mods::Bytes> Read(const std::string& path) const override
  {
    const int32_t n = app_create_disc_entry(("/" + path).c_str());
    if (n <= 0)
      return std::nullopt;
    const uint32_t len = app_create_disc_length(static_cast<uint32_t>(n));
    mods::Bytes bytes(len);
    if (len && app_create_disc_read(static_cast<uint32_t>(n), bytes.data(), len) != static_cast<int64_t>(len))
      return std::nullopt;
    return bytes;
  }
};

struct Picture
{
  std::string key;             // the mod's import time: a mod imported again has another
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;
  uint32_t version = 0;
};

struct Laid
{
  std::string disc, host;
  uint32_t size = 0;
  bool operator==(const Laid& o) const { return disc == o.disc && host == o.host; }
};

struct Job
{
  enum Kind { READ, SAVE, REMOVE, SURVEY, IMPORT, PICTURES, TEXT, PACK } kind = READ;
  std::vector<mods::InstalledMod> list;   // SAVE: the list to write; PICTURES: the mods to decode for
  std::optional<mods::InstalledMod> mod;  // REMOVE; TEXT, PACK (the card's mod)
  std::string path;                        // SURVEY: the mod's file or folder; TEXT: the text file's path in the mod
  std::shared_ptr<const mods::ModSurvey> survey;   // IMPORT; TEXT (the chooser's)
  std::set<std::string> on;                // IMPORT: the parts ticked
  std::string id;                          // TEXT: the tree's mod ("" the chooser's)
  std::string folder;                      // PACK: the Balance folder
  uint32_t epoch = 0;                      // READ: the list's edits when it was asked
};

// A file or folder the player put in the Mods folder that is no mod yet: a .zip, a .7z, a folder with no manifest
// (the owner, 2026-11-20: what is put in the game's folders shows in the game with no picker). `id` the mod it would
// be (ModImport::Id: by its file name), so one imported shows no more.
struct Waiting
{
  std::string name, path, id;
};
constexpr std::size_t WaitingMost = 64;
std::vector<Waiting> WaitingIn(const std::string& folder)
{
  std::vector<Waiting> out;
  std::error_code ec;
  for (fs::directory_iterator it(fs::path(folder), fs::directory_options::skip_permission_denied, ec), end;
       !ec && it != end && out.size() < WaitingMost; it.increment(ec))
  {
    std::error_code e2;
    const std::u8string u = it->path().filename().u8string();
    const std::string name(reinterpret_cast<const char*>(u.data()), u.size());
    if (name.empty() || name[0] == '.')
      continue;
    std::string low = name;
    for (char& c : low)
      c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    const auto ends = [&](const char* tail) {
      const std::size_t n = std::strlen(tail);
      return low.size() > n && low.compare(low.size() - n, n, tail) == 0;
    };
    if (it->is_directory(e2))
    {
      // a mod's own folder (its manifest), one being imported (.part): the library's, not the player's
      if (ends(".part") || fs::exists(it->path() / mods::ModManifest::FileName, e2))
        continue;
    }
    else if (!(ends(".zip") || ends(".7z")) || !it->is_regular_file(e2))
      continue;
    const std::string path = it->path().string();
    out.push_back({name, path, mods::ModImport::Id(path)});
  }
  std::sort(out.begin(), out.end(), [](const Waiting& a, const Waiting& b) { return a.name < b.name; });
  return out;
}

// A mod's tree as it shows (the launcher's ModTreeChoice): the chooser's, or a card's, made when it is first opened
struct TreeShown
{
  std::optional<mods::ModTree> tree;
  std::vector<std::string> parts;              // the parts it was made of (imported again with others: a new tree)
  std::set<int> open;                          // its rows open, by node (the top's at first)
  std::map<std::string, std::string> words;    // its text files' words, by path, once read
  std::set<std::string> asked;                 // ... asked of the worker
  std::vector<mc_tree_row> rows;
  bool shown = false;                          // a card's: open under the card
};

std::string s_folder;
bool s_offline = false;                    // Classic's process: the offline set (app_mods_open)
// ---- the main thread's ----
std::vector<mods::InstalledMod> s_mods;
std::vector<mc_mod> s_rows;
std::vector<Waiting> s_waiting;            // the Mods folder's, as the last READ found them
std::vector<mc_waiting> s_waits;           // ... less those imported (Rows)
std::map<std::string, Picture> s_pics;
std::vector<Laid> s_boot;                  // the start's overlay (a file that cannot be read: its host "")
std::vector<Laid> s_boot_asked;            // ... as the list gave it, for telling a changed list
bool s_restart = false, s_read = false;
std::map<std::string, TreeShown> s_trees;  // the cards' trees, by mod id
// the chooser: the mod looked at, its parts ticked, its tree (the launcher's Choice)
bool s_choosing = false;
std::shared_ptr<const mods::ModSurvey> s_survey;
std::set<std::string> s_choice_on;
TreeShown s_choice;
// a stat pack made of a mod's car data this run, by mod id: the pack's name, or why there is none (PackFile, PackWhy)
struct PackMade
{
  std::string name, why;
};
std::map<std::string, PackMade> s_packs;
uint32_t s_version = 1, s_epoch = 0, s_pic_version = 0;
char s_notice[160];
// ---- shared with the worker (never destroyed: the worker waits on them for the program's life) ----
std::mutex& s_m = *new std::mutex;
std::condition_variable& s_cv = *new std::condition_variable;
std::condition_variable& s_idle = *new std::condition_variable;   // a job ended (app_mods_settle waits on it)
std::deque<Job>& s_jobs = *new std::deque<Job>;
bool s_started = false;
int s_writes = 0;                          // SAVE and REMOVE jobs asked and not yet done (under s_m; app_mods_settle)
struct Done
{
  std::optional<std::vector<mods::InstalledMod>> list;   // a READ's
  std::optional<std::vector<Waiting>> waiting;            // ... and the Mods folder's files that are no mod yet
  uint32_t list_epoch = 0;
  std::vector<std::pair<std::string, Picture>> pics;
  std::optional<mods::InstalledMod> imported;
  bool import_ended = false;
  std::string notice;
  std::shared_ptr<const mods::ModSurvey> surveyed;   // a SURVEY's (none: refused, the notice says why)
  bool survey_ended = false;
  struct Words
  {
    std::string id, path, words;
  };
  std::vector<Words> texts;
  std::vector<std::pair<std::string, PackMade>> packs;
};
Done& s_done = *new Done;
std::atomic<int> s_importing{0}, s_imp_done{0}, s_imp_total{0}, s_stop{0};
std::string& s_imp_name = *new std::string;   // (under s_m)

// a disc path without regard to case, as fzgx/mod_files.h matches the disc's names
std::string Lower(std::string text)
{
  for (char& c : text)
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  return text;
}

// Up to `most` of `paths` for a log line, "a, b, c and N more"
std::string Some(const std::vector<std::string>& paths, std::size_t most = 6)
{
  std::string out;
  for (std::size_t i = 0; i < paths.size() && i < most; ++i)
    out += (i ? ", " : "") + paths[i];
  if (paths.size() > most)
    out += " and " + std::to_string(paths.size() - most) + " more";
  return out;
}

// The files the mods that are on lay over the disc's at this start (fzgx/mod_files.h chooses, as the recomp's runner
// at its boot): Classic's process (s_offline) the offline set, every other the guarded set (the import's guard). `say`:
// the start's lines for the log (the files the guard refused, the summary, the code left out, the single player files
// laid or not)
std::vector<Laid> LaidOf(const std::vector<mods::InstalledMod>& list, bool say)
{
  const mods::ModOverlay overlay = mods::ModOverlay::Of(list);
  const fzgx::mod_files::Plan plan = fzgx::mod_files::Choose(
      overlay.For(s_offline ? mods::OverlayUse::Offline : mods::OverlayUse::Guarded), s_offline,
      [](const std::string&) { return true; }, [](const std::string&) { return true; });
  std::vector<Laid> out;
  for (const fzgx::OverlayFile& f : plan.files)
    out.push_back({f.disc, f.from, 0});
  if (say)
  {
    for (const std::string& line : plan.refused)
      std::fprintf(stderr, "mods: %s\n", line.c_str());
    if (!plan.files.empty() || !plan.refused.empty())
      std::fprintf(stderr, "%s\n", fzgx::mod_files::Summary(plan, s_offline).c_str());
    // the code of the mods that are on: never in either set (mods/overlay.h), said once
    std::vector<std::string> code;
    for (const mods::InstalledMod& mod : list)
      if (mod.on)
        for (const mods::ModFile& f : mod.manifest.Files())
          if (f.kind == mods::ModFileClass::Code)
            code.push_back(f.disc);
    if (!code.empty())
      std::fprintf(stderr, "mods: %zu code file%s of the mods that are on left out, never laid: %s\n", code.size(),
                   code.size() == 1 ? "" : "s", Some(code).c_str());
    // the single player files: the offline set's files that are not the guarded set's (by path and file)
    std::map<std::string, std::string> guarded;
    for (const fzgx::OverlayFile& f : overlay.guarded)
      guarded[Lower(f.disc)] = f.from;
    std::vector<std::string> single;
    for (const fzgx::OverlayFile& f : overlay.offline)
      if (const auto g = guarded.find(Lower(f.disc)); g == guarded.end() || g->second != f.from)
        single.push_back(f.disc);
    if (!single.empty() && s_offline)
      std::fprintf(stderr, "mods: Classic: the offline set laid: %zu file%s, %zu of them single player only: %s\n",
                   out.size(), out.size() == 1 ? "" : "s", single.size(), Some(single).c_str());
    else if (s_offline && !out.empty())
      std::fprintf(stderr, "mods: Classic: the offline set laid: %zu file%s, none single player only\n", out.size(),
                   out.size() == 1 ? "" : "s");
    else if (!single.empty())
      std::fprintf(stderr, "mods: %zu single player file%s of the mods that are on not laid in this start (Classic lays "
                   "them): %s\n", single.size(), single.size() == 1 ? "" : "s", Some(single).c_str());
  }
  return out;
}

std::string Reason(const mods::ModFile& f)
{
  std::string why = f.why.value_or("Single player");
  const std::string tail = ": single player only";
  if (const std::size_t at = why.find(tail); at != std::string::npos)
    why.erase(at, tail.size());
  return why;
}

template <std::size_t N> void Put(char (&to)[N], const std::string& text) { std::snprintf(to, N, "%s", text.c_str()); }

std::vector<std::string> PartsOf(const mods::ModManifest& m);

// the view's rows from the list (main thread)
void Rows()
{
  s_rows.clear();
  // a card's tree made of other parts than the mod has now (imported again): a new one when it is opened
  for (auto t = s_trees.begin(); t != s_trees.end();)
  {
    const auto m = std::find_if(s_mods.begin(), s_mods.end(), [&](const mods::InstalledMod& x) { return x.manifest.id == t->first; });
    if (m == s_mods.end() || t->second.parts != PartsOf(m->manifest))
      t = s_trees.erase(t);
    else
      ++t;
  }
  for (const mods::InstalledMod& mod : s_mods)
  {
    mc_mod r;
    std::memset(&r, 0, sizeof r);
    Put(r.id, mod.manifest.id);
    Put(r.name, mod.manifest.name);
    r.on = mod.on;
    int whys = 0;
    std::set<std::string> said;
    for (const mods::ModFile& f : mod.manifest.Files())
      if (f.kind != mods::ModFileClass::Code && !mods::ModOverlay::UsedOnline(f))
      {
        r.single = 1;
        const std::string why = Reason(f);
        if (whys < MC_WHYS && said.insert(why).second)
          Put(r.why[whys++], why);
      }
    r.parts = !mod.manifest.Fixed() && mod.manifest.parts.size() > 1;
    // the launcher's card (ModCard.Take): "Code not used", "Stat pack", the tree, the picture's stand-ins
    for (const mods::ModFile& f : mod.manifest.Files())
    {
      r.code |= f.kind == mods::ModFileClass::Code;
      r.can_pack |= f.kind == mods::ModFileClass::CarData && !f.online;
    }
    if (r.code)
      Put(r.code_why, std::string(mods::ModGuard::CodeWhy));
    r.tree = mod.manifest.parts.size() > 1 || !mod.manifest.texts.empty();
    if (const auto t = s_trees.find(mod.manifest.id); t != s_trees.end())
      r.tree_open = r.tree && t->second.shown;
    if (const auto p = s_packs.find(mod.manifest.id); p != s_packs.end())
      Put(r.pack, p->second.name), Put(r.pack_why, p->second.why);
    const std::vector<int> courses = mod.manifest.Courses();
    for (std::size_t k = 0; k < 4; ++k)
      r.course[k] = static_cast<int16_t>(k < courses.size() ? courses[k] : -1);
    {
      const std::string& n = mod.manifest.name;
      std::size_t len = n.empty() ? 0 : 1;
      while (len < n.size() && (static_cast<unsigned char>(n[len]) & 0xC0) == 0x80)
        ++len;
      std::string first = len ? n.substr(0, len) : "M";
      if (first.size() == 1 && first[0] >= 'a' && first[0] <= 'z')
        first[0] = static_cast<char>(first[0] - 32);
      Put(r.initial, first);
    }
    if (const auto p = s_pics.find(mod.manifest.id); p != s_pics.end() && p->second.key == mod.manifest.imported && p->second.w > 0)
      r.picture = p->second.version, r.pic_w = static_cast<int16_t>(p->second.w), r.pic_h = static_cast<int16_t>(p->second.h);
    s_rows.push_back(r);
  }
  s_waits.clear();
  for (const Waiting& w : s_waiting)
    if (std::none_of(s_mods.begin(), s_mods.end(), [&](const mods::InstalledMod& m) { return m.manifest.id == w.id; }))
    {
      mc_waiting v;
      std::memset(&v, 0, sizeof v);
      Put(v.name, w.name);
      std::snprintf(v.path, sizeof v.path, "%s", w.path.c_str());
      if (w.path.size() < sizeof v.path)
        s_waits.push_back(v);
    }
  s_restart = !(LaidOf(s_mods, false) == s_boot_asked);
  ++s_version;
}

void Ask(Job job);

// The parts a tree is made of, in Explorer's order (a card's tree is made again when they change)
std::vector<std::string> PartsOf(const mods::ModManifest& m)
{
  std::vector<std::string> parts;
  for (const mods::ModPart& p : m.parts)
    parts.push_back(p.path);
  std::stable_sort(parts.begin(), parts.end(), mods::ExplorerOrder::PathsLess);
  return parts;
}
std::vector<std::string> TextsOf(const mods::ModManifest& m)
{
  std::vector<std::string> texts;
  for (const mods::ModText& t : m.texts)
    texts.push_back(t.path);
  return texts;
}

// A tree's rows as they show (ModTreeChoice.Show): the top's, and those inside a row that is open; a text file that is
// open has its words, asked of the worker the first time
void ShowTree(TreeShown& t, const std::string& id, const std::set<std::string>& on)
{
  t.rows.clear();
  if (!t.tree)
    return;
  const std::vector<const mods::ModTreeNode*> all = t.tree->Rows();
  std::map<const mods::ModTreeNode*, int> index;
  for (std::size_t i = 0; i < all.size(); ++i)
    index[all[i]] = static_cast<int>(i);
  const std::function<void(const mods::ModTreeNode&)> add = [&](const mods::ModTreeNode& n) {
    mc_tree_row r;
    std::memset(&r, 0, sizeof r);
    Put(r.name, n.name);
    r.node = index[&n];
    r.depth = static_cast<uint8_t>(std::min(n.depth, 255));
    r.box = n.HasParts();
    const mods::ModTick tick = mods::ModTree::TickOf(n, on);
    r.tick = tick == mods::ModTick::On ? 2 : tick == mods::ModTick::Some ? 1 : 0;
    r.text = n.text.has_value();
    r.arrow = !n.children.empty() || r.text;
    r.open = t.open.count(r.node) != 0;
    r.top = n.depth == 0;
    if (r.text && r.open)
    {
      if (const auto w = t.words.find(*n.text); w != t.words.end())
        r.words = w->second.c_str();
      else if (t.asked.insert(*n.text).second)
      {
        Job job;
        job.kind = Job::TEXT, job.id = id, job.path = *n.text;
        if (id.empty())
          job.survey = s_survey;
        else
          for (const mods::InstalledMod& m : s_mods)
            if (m.manifest.id == id)
              job.mod = m;
        Ask(std::move(job));
      }
    }
    t.rows.push_back(r);
    if (r.open && !r.text)
      for (const mods::ModTreeNode* c : n.children)
        add(*c);
  };
  add(t.tree->Top());
}

// the node of a tree by its place (the acts' text), or none
const mods::ModTreeNode* NodeOf(const TreeShown& t, const char* text)
{
  if (!t.tree || !text || !*text)
    return nullptr;
  const std::vector<const mods::ModTreeNode*> all = t.tree->Rows();
  const long n = std::strtol(text, nullptr, 10);
  return n >= 0 && static_cast<std::size_t>(n) < all.size() ? all[static_cast<std::size_t>(n)] : nullptr;
}

void Ask(Job job)
{
  const std::lock_guard lock(s_m);
  s_writes += job.kind == Job::SAVE || job.kind == Job::REMOVE;
  s_jobs.push_back(std::move(job));
  s_cv.notify_one();
}

// a mod's picture decoded and scaled to fit a card (box filter); nothing when it has none or it cannot be read
std::optional<Picture> Decode(const mods::InstalledMod& mod)
{
  const std::optional<std::string> file = mod.Picture();
  if (!file)
    return std::nullopt;
  std::error_code e;
  const std::uintmax_t size = fs::file_size(fs::path(*file), e);
  if (e || size == 0 || size > PIC_FILE)
    return std::nullopt;
  std::vector<uint8_t> bytes(size);
  std::ifstream f(fs::path(*file), std::ios::binary);
  if (!f.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
    return std::nullopt;
  int w = 0, h = 0, n = 0;
  if (!stbi_info_from_memory(bytes.data(), static_cast<int>(size), &w, &h, &n) || w <= 0 || h <= 0 || w > PIC_SIDE || h > PIC_SIDE)
    return std::nullopt;
  stbi_uc* px = stbi_load_from_memory(bytes.data(), static_cast<int>(size), &w, &h, &n, 4);
  if (!px)
    return std::nullopt;
  Picture out;
  out.key = mod.manifest.imported;
  const double s = std::min(1.0, std::min(static_cast<double>(PIC_W) / w, static_cast<double>(PIC_H) / h));
  out.w = std::max(1, static_cast<int>(w * s + 0.5)), out.h = std::max(1, static_cast<int>(h * s + 0.5));
  out.rgba.resize(static_cast<std::size_t>(out.w) * out.h * 4);
  for (int y = 0; y < out.h; ++y)
  {
    const int y0 = y * h / out.h, y1 = std::max(y0 + 1, (y + 1) * h / out.h);
    for (int x = 0; x < out.w; ++x)
    {
      const int x0 = x * w / out.w, x1 = std::max(x0 + 1, (x + 1) * w / out.w);
      uint32_t sum[4] = {0, 0, 0, 0};
      for (int v = y0; v < y1; ++v)
        for (int u = x0; u < x1; ++u)
          for (int c = 0; c < 4; ++c)
            sum[c] += px[(static_cast<std::size_t>(v) * w + u) * 4 + c];
      const uint32_t count = static_cast<uint32_t>((y1 - y0) * (x1 - x0));
      for (int c = 0; c < 4; ++c)
        out.rgba[(static_cast<std::size_t>(y) * out.w + x) * 4 + c] = static_cast<uint8_t>(sum[c] / count);
    }
  }
  stbi_image_free(px);
  return out;
}

// the pictures of the mods the worker has none of yet (by id and import time)
void Pictures(const std::vector<mods::InstalledMod>& list, std::map<std::string, std::string>* have)
{
  for (const mods::InstalledMod& mod : list)
  {
    std::string& key = (*have)[mod.manifest.id];
    if (key == mod.manifest.imported)
      continue;
    key = mod.manifest.imported;
    Picture pic = Decode(mod).value_or(Picture{mod.manifest.imported, 0, 0, {}, 0});
    const std::lock_guard lock(s_m);
    s_done.pics.emplace_back(mod.manifest.id, std::move(pic));
  }
}

// The first look at a mod (ModsViewModel.PickedAsync's SurveyModAsync): its parts, its name; or why it is no mod
void Survey(const std::string& path)
{
  const TheDisc disc;
  const mods::DiscFiles files(disc);
  mods::ModImport::Surveyed looked = mods::ModImport::Survey(path, files);
  std::string notice;
  std::shared_ptr<const mods::ModSurvey> surveyed;
  if (!looked.survey)
  {
    notice = looked.refusal.empty() ? "Not a mod" : looked.refusal;
    std::fprintf(stderr, "mods: %s is not imported: %s\n", path.c_str(), notice.c_str());
  }
  else
  {
    surveyed = std::make_shared<const mods::ModSurvey>(std::move(*looked.survey));
    std::fprintf(stderr, "mods: %s looked at: %s, %zu part%s%s\n", path.c_str(), surveyed->name.c_str(), surveyed->roots.size(),
                 surveyed->roots.size() == 1 ? "" : "s", surveyed->AsksChoice() ? ": the chooser shows" : ": imported at once");
  }
  const std::lock_guard lock(s_m);
  s_done.surveyed = std::move(surveyed);
  s_done.survey_ended = true;
  s_done.notice = notice;
}

// The import of a mod looked at, the parts in `on` ticked (ModsViewModel.ImportAsync)
void Import(const std::string& folder, const mods::ModSurvey& survey, const std::set<std::string>& on)
{
  const TheDisc disc;
  const mods::DiscFiles files(disc);
  {
    const std::lock_guard lock(s_m);
    s_imp_name = survey.name;
  }
  s_imp_done = 0, s_imp_total = 0, s_stop = 0;
  std::string notice;
  std::optional<mods::InstalledMod> installed;
  std::error_code e;
  fs::create_directories(fs::path(folder), e);
  const mods::ModImport::Imported got = mods::ModImport::Import(
      survey, on, disc, files, folder, [](mods::ModProgress p) { s_imp_done = p.done, s_imp_total = p.total; },
      [] { return s_stop.load() != 0; });
  if (got.mod)
  {
    mods::InstalledMod mod;
    mod.manifest = *got.mod;
    mod.folder = (fs::path(folder) / got.mod->id).string();
    mod.on = true;
    installed = std::move(mod);
    std::fprintf(stderr, "mods: %s imported as %s (%zu parts, %zu ticked)\n", survey.source.c_str(), got.mod->id.c_str(),
                 got.mod->parts.size(), got.mod->PartsOn().size());
  }
  else if (!got.cancelled)
    notice = got.refusal;
  else
    std::fprintf(stderr, "mods: %s: the import cancelled (nothing kept)\n", survey.source.c_str());
  if (!notice.empty())
    std::fprintf(stderr, "mods: %s is not imported: %s\n", survey.source.c_str(), notice.c_str());
  const std::lock_guard lock(s_m);
  s_done.imported = std::move(installed);
  s_done.import_ended = true;
  s_done.notice = notice;
}

// A stat pack of a mod's car data (AppState.StatPackOfModAsync), written into the Balance folder: its name, or why
// there is none
PackMade MakePack(const mods::InstalledMod& mod, const std::string& folder)
{
  const std::optional<std::string> car = mod.CarData();
  if (!car)
    return {"", "No car data"};
  if (folder.empty())
    return {"", "No Balance folder"};
  std::ifstream in(fs::path(*car), std::ios::binary);
  const mods::Bytes changed((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const std::optional<mods::Bytes> disc = TheDisc().Read("game/cardata.lz");
  if (changed.empty() || !disc)
    return {"", "The car data cannot be read"};
  const std::string name = mods::StatPackImport::NameOf(mod.manifest.name);
  const mods::StatPackImport::Made made = mods::StatPackImport::Of(*disc, changed, name);
  if (!made.text)
    return {"", made.refusal};
  // the file is the pack: what is written must read as one (the launcher's read-back)
  std::string why;
  if (!fzgx::stats::PackOfText(*made.text, &why))
    return {"", why};
  std::error_code e;
  fs::create_directories(fs::path(folder), e);
  const fs::path path = fs::path(folder) / mods::StatPackImport::FileNameOf(name);
  {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(made.text->data(), static_cast<std::streamsize>(made.text->size()));
    if (!out)
      return {"", "The pack could not be written"};
  }
  std::fprintf(stderr, "mods: stat pack %s of %s: %d values differ from the disc's, in %d machines and %d custom parts%s; "
               "written: %s\n", name.c_str(), mod.manifest.id.c_str(), made.values, made.machines, made.parts,
               made.names_differ ? " (its names left out: a pack carries none)" : "", path.string().c_str());
  return {name, ""};
}

void Work()
{
  std::map<std::string, std::string> pictures;   // the pictures decoded, by mod: its import time
  for (;;)
  {
    Job job;
    {
      std::unique_lock lock(s_m);
      s_cv.wait(lock, [] { return !s_jobs.empty(); });
      job = std::move(s_jobs.front());
      s_jobs.pop_front();
    }
    const mods::ModLibrary lib(s_folder);
    std::string why;
    switch (job.kind)
    {
    case Job::READ:
    {
      std::vector<mods::InstalledMod> list = lib.Read();
      std::vector<mods::InstalledMod> copy = list;
      std::vector<Waiting> waiting = WaitingIn(s_folder);
      {
        const std::lock_guard lock(s_m);
        s_done.list = std::move(list), s_done.list_epoch = job.epoch, s_done.waiting = std::move(waiting);
      }
      Pictures(copy, &pictures);
      break;
    }
    case Job::SAVE:
      if (!lib.Save(job.list, &why))
        std::fprintf(stderr, "mods: the list is not written: %s\n", why.c_str());
      break;
    case Job::REMOVE:
      if (job.mod && !lib.Remove(*job.mod, &why))
        std::fprintf(stderr, "mods: %s is not removed: %s\n", job.mod->manifest.id.c_str(), why.c_str());
      break;
    case Job::SURVEY:
      Survey(job.path);
      break;
    case Job::IMPORT:
      if (job.survey)
        Import(s_folder, *job.survey, job.on);
      s_importing = 0;
      break;
    case Job::TEXT:
    {
      std::optional<std::string> words = job.mod ? job.mod->ReadText(job.path)
                                       : job.survey ? mods::ModImport::ReadText(*job.survey, job.path) : std::nullopt;
      const std::lock_guard lock(s_m);
      s_done.texts.push_back({job.id, job.path, words.value_or("")});
      break;
    }
    case Job::PACK:
      if (job.mod)
      {
        PackMade made = MakePack(*job.mod, job.folder);
        if (!made.why.empty())
          std::fprintf(stderr, "mods: no stat pack of %s: %s\n", job.mod->manifest.id.c_str(), made.why.c_str());
        const std::lock_guard lock(s_m);
        s_done.packs.emplace_back(job.mod->manifest.id, std::move(made));
      }
      break;
    case Job::PICTURES:
      Pictures(job.list, &pictures);
      break;
    }
    if (job.kind == Job::SAVE || job.kind == Job::REMOVE)
    {
      const std::lock_guard lock(s_m);
      --s_writes;
      s_idle.notify_all();
    }
  }
}

void Start()
{
  if (s_started)
    return;
  std::thread(Work).detach();   // (it lives as long as the program: never joined, so never in the way of the exit)
  s_started = true;
}

int At(const char* id)
{
  if (id)
    for (std::size_t i = 0; i < s_mods.size(); ++i)
      if (s_mods[i].manifest.id == id)
        return static_cast<int>(i);
  return -1;
}

// the list changed by the player: shown at once, written by the worker
void Changed()
{
  ++s_epoch;
  Rows();
  Job job;
  job.kind = Job::SAVE, job.list = s_mods;
  Ask(std::move(job));
}
}  // namespace

extern "C" void app_mods_open(const char* folder, int offline)
{
  s_folder = folder && *folder ? folder : "";
  s_offline = offline != 0;
  if (s_folder.empty())
  {
    app_report_text("mods", "none", "no Mods folder: this run has no player's folders (paths none)");
    return;
  }
  s_mods = mods::ModLibrary(s_folder).Read();
  s_read = true;
  s_boot = LaidOf(s_mods, true);
  {
    std::size_t on = 0;
    for (const mods::InstalledMod& m : s_mods)
      on += m.on ? 1 : 0;
    const std::string why = "the list in " + s_folder + ": " + std::to_string(s_mods.size()) + " mod" +
                            (s_mods.size() == 1 ? "" : "s") + ", " + std::to_string(on) + " on; the overlay " +
                            (s_offline ? "Classic's offline set" : "the guarded set") + " lays " +
                            std::to_string(s_boot.size()) + " file" + (s_boot.size() == 1 ? "" : "s");
    app_report_text("mods", on ? "on" : "none on", why.c_str());
  }
  s_boot_asked = s_boot;
  for (Laid& l : s_boot)
  {
    std::error_code e;
    const std::uintmax_t size = fs::file_size(fs::path(l.host), e);
    l.size = e || size > 0xFFFFFFFFu ? 0 : static_cast<uint32_t>(size);
    if (e)
      l.host.clear();   // (no file to read: passed over, as fzgx/mod_files.h's no_source)
  }
  Rows();
  s_restart = false;
  if (!s_mods.empty() && !s_offline)   // (Classic has no Mods page: no pictures)
  {
    Start();
    Job job;
    job.kind = Job::PICTURES, job.list = s_mods;
    Ask(std::move(job));
  }
}

extern "C" int app_mods_machine(const char* name)
{
  static std::set<std::string> machines;   // the start's: the names of the machines its overlay lays files of
  static bool made = false;
  if (!made)
  {
    made = true;
    for (const Laid& l : s_boot)
    {
      const std::string p = Lower(l.disc);
      if (l.host.empty() || p.rfind("vehicle/", 0) != 0 || app_create_disc_entry(("/" + l.disc).c_str()) <= 0)
        continue;
      const std::string rest = p.substr(8);
      if (const std::size_t slash = rest.find('/'); slash != std::string::npos && slash > 0)
        machines.insert(rest.substr(0, slash));   // vehicle/NAME/...
      else
        for (const char* end : {"_e.arc.lz", "_p.arc.lz"})
          if (rest.size() > std::strlen(end) && rest.compare(rest.size() - std::strlen(end), std::string::npos, end) == 0)
            machines.insert(rest.substr(0, rest.size() - std::strlen(end)));
    }
    if (!machines.empty())
    {
      std::vector<std::string> names(machines.begin(), machines.end());
      std::fprintf(stderr, "mods: this start's overlay lays the files of %zu machine%s: %s\n", names.size(),
                   names.size() == 1 ? "" : "s", Some(names, 41).c_str());
    }
  }
  return name && machines.count(Lower(name)) ? 1 : 0;
}

extern "C" void app_mods_settle(int ms)
{
  if (!s_started)
    return;
  std::unique_lock lock(s_m);
  // (the worker does one job at a time in order: a write asked behind an import under way waits for it, so the wait
  // is bounded)
  if (!s_idle.wait_for(lock, std::chrono::milliseconds(ms > 0 ? ms : 0), [] { return s_writes == 0; }))
    std::fprintf(stderr, "mods: the list's last change not yet written after %d ms: the program ends anyway\n", ms);
}

extern "C" int app_mods_overlay_count(void) { return static_cast<int>(s_boot.size()); }

extern "C" int app_mods_overlay_get(int i, const char** disc, const char** host, uint32_t* size)
{
  if (i < 0 || static_cast<std::size_t>(i) >= s_boot.size())
    return 0;
  const Laid& l = s_boot[static_cast<std::size_t>(i)];
  *disc = l.disc.c_str(), *host = l.host.c_str(), *size = l.size;
  return 1;
}

extern "C" int app_mods_frame(void)
{
  Done done;
  {
    const std::lock_guard lock(s_m);
    done = std::move(s_done);
    s_done = Done{};
  }
  bool changed = false;
  for (auto& [id, pic] : done.pics)
  {
    pic.version = ++s_pic_version;
    s_pics[id] = std::move(pic);
    changed = true;
  }
  if (done.waiting)
    s_waiting = std::move(*done.waiting), changed = true;
  if (done.list)
  {
    if (done.list_epoch == s_epoch)
      s_mods = std::move(*done.list), s_read = true, changed = true;
    else   // (the player changed the list while it was read: read again)
    {
      Job job;
      job.kind = Job::READ, job.epoch = s_epoch;
      Ask(std::move(job));
    }
  }
  if (done.survey_ended)
  {
    changed = true;
    Put(s_notice, done.notice);
    if (!done.surveyed)
      s_importing = 0;
    else if (done.surveyed->AsksChoice())
    {
      // the chooser (ModsViewModel.PickedAsync): the mod's tree, its parts ticked as the import would tick them
      s_importing = 0;
      s_choosing = true;
      s_survey = done.surveyed;
      s_choice_on = s_survey->OnByDefault();
      s_choice = TreeShown{};
      s_choice.tree.emplace(s_survey->Tree());
      s_choice.open.insert(0);
      const std::lock_guard lock(s_m);
      s_imp_name = s_survey->name;
    }
    else
    {
      // one part: imported at once, the whole mod
      Job job;
      job.kind = Job::IMPORT, job.survey = done.surveyed;
      for (const mods::ModRoot& r : done.surveyed->roots)
        job.on.insert(r.path);
      Ask(std::move(job));
    }
  }
  for (Done::Words& w : done.texts)
  {
    TreeShown* t = w.id.empty() ? &s_choice : nullptr;
    if (!w.id.empty())
      if (const auto f = s_trees.find(w.id); f != s_trees.end())
        t = &f->second;
    if (t)
      t->words[w.path] = std::move(w.words), changed = true;
  }
  for (auto& [id, made] : done.packs)
  {
    if (!made.name.empty())
      app_balance_scan();   // (Balance lists it, and so do the stat pack lists that read Balance's)
    s_packs[id] = std::move(made);
    changed = true;
  }
  if (done.import_ended)
  {
    Put(s_notice, done.notice);
    changed = true;
    if (done.imported)
    {
      // the launcher's rule (AppState.ImportModAsync): a mod imported again keeps its place and switch, as does one of
      // the first form from the same file, which it replaces; a new one goes to the end of the list, on
      const mods::InstalledMod& in = *done.imported;
      const auto replaced = [&](const mods::InstalledMod& m) {
        return m.manifest.id == in.manifest.id || (m.manifest.Fixed() && m.manifest.source_sha256 == in.manifest.source_sha256);
      };
      std::vector<mods::InstalledMod> next;
      bool placed = false;
      for (const mods::InstalledMod& m : s_mods)
      {
        if (!replaced(m))
        {
          next.push_back(m);
          continue;
        }
        if (m.manifest.id != in.manifest.id)   // (a first-form mod from the same file: its folder goes)
        {
          Job job;
          job.kind = Job::REMOVE, job.mod = m;
          Ask(std::move(job));
        }
        if (!placed)
        {
          next.push_back(in);
          next.back().on = m.on;
          placed = true;
        }
      }
      if (!placed)
        next.push_back(in);
      s_mods = std::move(next);
      Changed();
      Job job;
      job.kind = Job::PICTURES, job.list = s_mods;
      Ask(std::move(job));
      changed = false;   // (Changed made the rows)
    }
  }
  if (changed)
    Rows();
  return changed || done.import_ended;
}

extern "C" void app_mods_view(menu_mods_view* out)
{
  std::memset(out, 0, sizeof *out);
  out->version = s_version;
  out->read = s_read || s_folder.empty();
  out->count = static_cast<int>(s_rows.size());
  out->rows = s_rows.data();
  out->waiting = static_cast<int>(s_waits.size());
  out->waits = s_waits.data();
  out->restart = s_restart;
  out->importing = s_importing.load();
  out->choosing = s_choosing;
  out->done = s_imp_done.load(), out->total = s_imp_total.load();
  if (out->importing || out->choosing)
  {
    const std::lock_guard lock(s_m);
    Put(out->import_name, s_imp_name);
  }
  std::snprintf(out->notice, sizeof out->notice, "%s", s_notice);
  Put(out->folder, s_folder);
}

extern "C" void app_mods_act(int act, const char* id, const char* text)
{
  if (s_folder.empty())
    return;
  Start();
  const int at = At(id);
  switch (act)
  {
  case MC_READ:
  {
    Job job;
    job.kind = Job::READ, job.epoch = s_epoch;
    Ask(std::move(job));
    break;
  }
  case MC_ON:
  case MC_OFF:
    if (at >= 0 && s_mods[static_cast<std::size_t>(at)].on != (act == MC_ON))
    {
      s_mods[static_cast<std::size_t>(at)].on = act == MC_ON;
      Changed();
    }
    break;
  case MC_UP:
  case MC_DOWN:
  {
    const int to = at + (act == MC_UP ? -1 : 1);
    if (at >= 0 && to >= 0 && static_cast<std::size_t>(to) < s_mods.size())
    {
      std::swap(s_mods[static_cast<std::size_t>(at)], s_mods[static_cast<std::size_t>(to)]);
      Changed();
    }
    break;
  }
  case MC_REMOVE:
    if (at >= 0)
    {
      Job job;
      job.kind = Job::REMOVE, job.mod = s_mods[static_cast<std::size_t>(at)];
      s_mods.erase(s_mods.begin() + at);
      Ask(std::move(job));
      Changed();
    }
    break;
  case MC_ADD_PATH:
    if (text && *text && !s_choosing && !s_importing.exchange(1))   // (the launcher's Import and Folder wait while busy)
    {
      s_notice[0] = 0;
      s_imp_done = 0, s_imp_total = 0;
      {
        const std::lock_guard lock(s_m);
        std::string source = text;   // (Path.GetFileName(Path.TrimEndingDirectorySeparator(source)): a folder's name too)
        while (source.size() > 1 && (source.back() == '/' || source.back() == '\\'))
          source.pop_back();
        s_imp_name = fs::path(source).filename().string();
      }
      Job job;
      job.kind = Job::SURVEY, job.path = text;
      Ask(std::move(job));
      ++s_version;
    }
    break;
  case MC_CANCEL:   // the chooser closed (nothing imported), or the import stopped (nothing of it kept)
    if (s_choosing)
    {
      s_choosing = false, s_survey.reset(), s_choice = TreeShown{};
      std::fprintf(stderr, "mods: the chooser cancelled: nothing imported\n");
      ++s_version;
    }
    else
      s_stop = 1;
    break;
  case MC_IMPORT:   // the chooser's IMPORT: the whole mod, the parts ticked on
    if (s_choosing && s_survey && !s_choice_on.empty() && !s_importing.exchange(1))
    {
      Job job;
      job.kind = Job::IMPORT, job.survey = s_survey, job.on = s_choice_on;
      s_imp_done = 0, s_imp_total = 0;
      s_choosing = false, s_survey.reset(), s_choice = TreeShown{};
      std::fprintf(stderr, "mods: IMPORT: %zu part%s ticked\n", job.on.size(), job.on.size() == 1 ? "" : "s");
      Ask(std::move(job));
      ++s_version;
    }
    break;
  case MC_TREE:   // the card pressed: its tree opened or shut (made the first time)
    if (at >= 0)
    {
      const mods::InstalledMod& m = s_mods[static_cast<std::size_t>(at)];
      if (m.manifest.parts.size() <= 1 && m.manifest.texts.empty())
        break;
      TreeShown& t = s_trees[m.manifest.id];
      if (!t.tree)
      {
        t.tree.emplace(mods::ModTree::Of(m.manifest.name, PartsOf(m.manifest), TextsOf(m.manifest)));
        t.parts = PartsOf(m.manifest);
        t.open.insert(0);
      }
      t.shown = !t.shown;
      Rows();
    }
    break;
  case MC_TICK:
  case MC_OPEN:
  {
    const bool choice = !id || !*id;
    if (choice ? !s_choosing : at < 0)
      break;
    TreeShown* t = choice ? &s_choice : nullptr;
    if (!choice)
      if (const auto f = s_trees.find(id); f != s_trees.end())
        t = &f->second;
    const mods::ModTreeNode* node = t ? NodeOf(*t, text) : nullptr;
    if (!node)
      break;
    if (act == MC_OPEN)
    {
      const int n = static_cast<int>(std::strtol(text, nullptr, 10));
      if (node->text || !node->children.empty())
        t->open.count(n) ? (void)t->open.erase(n) : (void)t->open.insert(n);
      ++s_version;
    }
    else if (!node->HasParts())
      break;
    else if (choice)
      s_choice_on = mods::ModTree::Press(*node, s_choice_on), ++s_version;
    else if (!s_mods[static_cast<std::size_t>(at)].manifest.Fixed())   // (a mod of the first form shows its ticks only)
    {
      mods::InstalledMod& m = s_mods[static_cast<std::size_t>(at)];
      m.manifest = m.manifest.WithOn(mods::ModTree::Press(*node, m.manifest.PartsOn()));
      std::fprintf(stderr, "mods: %s: %zu of %zu parts ticked\n", m.manifest.id.c_str(), m.manifest.PartsOn().size(),
                   m.manifest.parts.size());
      Changed();
    }
    break;
  }
  case MC_PACK:
    if (at >= 0)
    {
      Job job;
      job.kind = Job::PACK, job.mod = s_mods[static_cast<std::size_t>(at)], job.folder = app_balance_folder();
      Ask(std::move(job));
    }
    break;
  default:
    break;
  }
}

extern "C" void app_mods_tree(const char* id, menu_tree_view* out)
{
  std::memset(out, 0, sizeof *out);
  const bool choice = !id || !*id;
  TreeShown* t = choice ? (s_choosing ? &s_choice : nullptr) : nullptr;
  const mods::InstalledMod* mod = nullptr;
  if (!choice)
  {
    const int at = At(id);
    const auto f = s_trees.find(id);
    if (at < 0 || f == s_trees.end())
      return;
    t = &f->second, mod = &s_mods[static_cast<std::size_t>(at)];
  }
  if (!t)
    return;
  const std::set<std::string> on = mod ? mod->manifest.PartsOn() : s_choice_on;
  ShowTree(*t, choice ? std::string() : std::string(id), on);
  out->count = static_cast<int>(t->rows.size());
  out->rows = t->rows.data();
  out->editable = !mod || !mod->manifest.Fixed();
  out->any_on = !on.empty();
}

extern "C" const uint8_t* app_mods_picture(const char* id)
{
  if (!id)
    return nullptr;
  const auto p = s_pics.find(id);
  return p != s_pics.end() && p->second.w > 0 ? p->second.rgba.data() : nullptr;
}
