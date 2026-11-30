// app_modes.cpp: the modes Practice lists (app_modes.h). The race with no mode, Quick Play's set as the build took it
// from the protocol (gen/app_modes.g.h), and the player's .fzmode files in DATA/Modes, each compiled by the one
// compiler (port/native/fzmode, the protocol's C# ported byte for byte), so a mode practised here is the package a
// lobby would race. The compiles and the folder's reads run on a worker thread; the menu reads the list on the main
// thread, swapped in whole at a frame's start (app_modes_frame).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app_modes.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "../fzmode/include/fzmode.h"
#include "app_balance.h"
#include "app_modes.g.h"
#include <picojson.h>   // (a preset's body: app_modes_preset_apply)
#include "app_json.h"

namespace fs = std::filesystem;

namespace
{
// UTF-8 text and paths both ways (C++20: a path's u8string is of char8_t; Windows' narrow paths are not UTF-8)
fs::path P(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }
std::string U(const fs::path& p)
{
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}
}  // namespace

namespace
{
constexpr int STEPS = 60;           // a delay's unit: the game's steps a second
constexpr int MOST_PARAMS = 64;
constexpr std::size_t MOST_FILE = 64 * 1024;   // a mode file's most (the upload limit: 64 KB)
constexpr std::size_t MOST_FILES = 200;        // the Modes folder's files read at most

// a row the page shows (menu/README.md "The mode picker"): a parameter, the machine setting's two ends as one range,
// or the CPU racers (the mode's CPU choice and Practice's number of CPUs as one stepper: Off, 1, 2, ...)
enum RowKind { ROW_PARAM, ROW_RANGE, ROW_CPUS };
struct Row
{
  RowKind kind;
  int k, k2;   // the parameter (ROW_RANGE: the low end's, k2 the high end's; ROW_CPUS: the CPU choice's, -1 none)
};

struct Mode
{
  int group = APP_MODE_NONE;
  std::string file, text, name, about, error, badge;
  std::string path;                    // a player's file's whole path (UTF-8; "" for the others)
  // the stat pack the file states itself (`stats "NAME"`; "Stock" for `stats stock`); "": it states none, or a
  // parameter's choice does (the race follows the main page's Stats)
  std::string pack;
  std::shared_ptr<fzmode_result> r;    // compiled (null: none, or the file does not compile)
  std::vector<int32_t> values;         // the parameters' values (the defaults until the player steps one)
  // the choice that says the mode's CPUs (`cpus cpu_racers`: Off, Vote, Always): Practice shows it as Off / On, a
  // practice has no vote (On: the choice whose cpu-fill is Always, else Vote's); -1 none
  int cpu_k = -1;
  int32_t cpu_off = -1, cpu_on = -1;
  // Practice's own row after the parameters: the number of CPUs (when the mode may have any), -1 as many as it allows
  bool count_row = false;
  int32_t cpu_count = -1;
  std::vector<Row> rows;               // the rows in the page's order (MakeRows)
  std::vector<std::vector<std::string>> words;   // each choice parameter's values as shown (ChoiceWords)
  // the track shuffle (experimental, app_shuffle.h): the race with no mode, solo, each lap on another course
  bool shuffle = false;
};

using List = std::vector<std::shared_ptr<Mode>>;

std::string s_folder;
List s_list;                          // the menu's (main thread)
// (never destroyed: the worker waits on them for the program's whole life, and a condition variable destroyed at the
// exit with a waiter on it blocks the exit in glibc)
std::mutex& s_m = *new std::mutex;
std::condition_variable& s_cv = *new std::condition_variable;
std::shared_ptr<List>& s_done = *new std::shared_ptr<List>;   // a finished scan's, taken at the next frame
bool s_asked = false, s_running = false, s_quit = false;
std::vector<std::pair<std::string, std::string>> s_adds;   // files to copy in: (path, "")
std::string s_added, s_added_taken;   // the last copied file's name (worker), and the one handed to the page
std::thread s_worker;
bool s_started = false;
std::atomic<int> s_busy{0};
std::map<std::string, std::vector<int32_t>> s_kept;   // the values set, by file and hash, across scans (main thread)

void Say(const char* format, const std::string& a, const std::string& b = {})
{
  std::fprintf(stderr, "modes: ");
  std::fprintf(stderr, format, a.c_str(), b.c_str());
  std::fprintf(stderr, "\n");
}

// a whole number of the terms' JSON ({"laps":3,"cpu-fill":1,...}: the rules' names are plain words)
int Term(const std::string& json, const char* name, int otherwise)
{
  const std::string key = std::string("\"") + name + "\":";
  const std::size_t at = json.find(key);
  return at == std::string::npos ? otherwise : std::atoi(json.c_str() + at + key.size());
}

// the mode's cpu-fill on these values (0 Vote, 1 Always, 2 Never)
int CpuFill(fzmode_result* r, const std::vector<int32_t>& v)
{
  const char* terms = fzmode_terms_rules_json(r, v.data(), static_cast<ptrdiff_t>(v.size()));
  return Term(terms ? terms : "{}", "cpu-fill", 2);
}

// the choice the mode's CPUs follow: the one whose values change cpu-fill, with a Never and an Always or Vote
void FindCpuChoice(Mode* m)
{
  fzmode_result* r = m->r.get();
  for (std::size_t k = 0; k < m->values.size() && m->cpu_k < 0; ++k)
  {
    fzmode_param_info p;
    if (!fzmode_param(r, k, &p) || p.kind != 3)
      continue;
    std::vector<int32_t> v = m->values;
    int32_t off = -1, always = -1, vote = -1;
    for (int c = 0; c < p.choices; ++c)
    {
      v[k] = c;
      const int fill = CpuFill(r, v);
      int32_t& first = fill == 2 ? off : fill == 1 ? always : vote;
      if (first < 0)
        first = c;
    }
    const int32_t on = always >= 0 ? always : vote;
    if (off < 0 || on < 0)
      continue;
    m->cpu_k = static_cast<int>(k), m->cpu_off = off, m->cpu_on = on;
    if (m->values[k] != off)
      m->values[k] = on;   // (the mode's Vote: On, as Always)
  }
}

// the machine setting's range (`machine-setting`, `machine-setting-high`: the lobby rule's 50 - 100): the two number
// parameters whose values move those terms, shown as one range row; false when the mode has no such pair
bool FindSettingRange(const Mode& m, int* lo, int* hi)
{
  *lo = *hi = -1;
  fzmode_result* r = m.r.get();
  for (std::size_t k = 0; k < m.values.size(); ++k)
  {
    fzmode_param_info p;
    if (!fzmode_param(r, k, &p) || p.kind != 0 || p.real || p.or_word[0] || p.most <= p.least)
      continue;
    std::vector<int32_t> a = m.values, b = m.values;
    a[k] = p.least, b[k] = p.most;
    const char* ja = fzmode_terms_rules_json(r, a.data(), static_cast<ptrdiff_t>(a.size()));
    const std::string ta = ja ? ja : "{}";
    const char* jb = fzmode_terms_rules_json(r, b.data(), static_cast<ptrdiff_t>(b.size()));
    const std::string tb = jb ? jb : "{}";
    if (*lo < 0 && Term(ta, "machine-setting", -1) != Term(tb, "machine-setting", -1))
      *lo = static_cast<int>(k);
    else if (*hi < 0 && Term(ta, "machine-setting-high", -1) != Term(tb, "machine-setting-high", -1))
      *hi = static_cast<int>(k);
  }
  return *lo >= 0 && *hi >= 0;
}

// a choice's values as the page shows them: capitalised as every other value ("stock" Stock); a stat pack's choice
// (`stats NAME`, the one with the language's own words stock and file) says its file as "From file" (the host's own
// pack file; Practice has none to name yet: native reads no pack). The mode's own words stay in its package.
void ChoiceWords(Mode* m)
{
  m->words.assign(m->values.size(), {});
  for (std::size_t k = 0; k < m->values.size(); ++k)
  {
    fzmode_param_info p;
    if (!fzmode_param(m->r.get(), k, &p) || p.kind != 3)
      continue;
    bool stock = false;
    for (int c = 0; c < p.choices; ++c)
      if (const char* w = fzmode_param_choice(m->r.get(), k, c); w && !std::strcmp(w, "stock"))
        stock = true;
    for (int c = 0; c < p.choices; ++c)
    {
      const char* w = fzmode_param_choice(m->r.get(), k, c);
      std::string t = w ? w : "";
      if (stock && t == "file")
        t = "From file";
      else if (!t.empty() && t[0] >= 'a' && t[0] <= 'z')
        t[0] = static_cast<char>(t[0] - 'a' + 'A');
      m->words[k].push_back(t);
    }
  }
}

// the page's rows: each parameter, the range's two ends as one row where the low end stands, the CPU racers where the
// mode's CPU choice stands (else last, when the mode may have CPUs)
void MakeRows(Mode* m)
{
  m->rows.clear();
  int lo = -1, hi = -1;
  if (m->r)
    FindSettingRange(*m, &lo, &hi);
  // (the parameter whose choice says the mode's stat pack has no row: the race follows the main page's Stats, owner
  // 2026-11-17, and app_modes_race sends the choice that names it)
  const int pack_k = m->r ? fzmode_terms_pack_param(m->r.get()) : -1;
  for (int k = 0; k < static_cast<int>(m->values.size()); ++k)
    if (k == pack_k)
      continue;
    else if (k == m->cpu_k)
      m->rows.push_back({ROW_CPUS, k, -1});
    else if (k == lo)
      m->rows.push_back({ROW_RANGE, lo, hi});
    else if (k != hi)
      m->rows.push_back({ROW_PARAM, k, -1});
  if (m->cpu_k < 0 && m->count_row)
    m->rows.push_back({ROW_CPUS, -1, -1});
}

std::shared_ptr<fzmode_result> Compile(const std::string& text)
{
  return std::shared_ptr<fzmode_result>(fzmode_compile(text.data(), text.size(), nullptr, nullptr), fzmode_free);
}

std::shared_ptr<Mode> Compiled(int group, const std::string& file, const std::string& text)
{
  auto m = std::make_shared<Mode>();
  m->group = group, m->file = file, m->text = text;
  m->r = Compile(text);
  if (!m->r || !fzmode_ok(m->r.get()))
  {
    m->error = m->r && fzmode_error_count(m->r.get()) ? fzmode_error(m->r.get(), 0, nullptr, nullptr) : "out of memory";
    m->name = file;
    m->r.reset();
    return m;
  }
  fzmode_result* r = m->r.get();
  m->name = fzmode_name(r), m->about = fzmode_about(r), m->badge = fzmode_badge(r) ? fzmode_badge(r) : "";
  const std::size_t n = std::min<std::size_t>(fzmode_param_count(r), MOST_PARAMS);
  for (std::size_t k = 0; k < n; ++k)
  {
    fzmode_param_info p;
    fzmode_param(r, k, &p);
    m->values.push_back(p.value_default);
  }
  if (fzmode_terms_pack_stated(r))
  {
    const char* pack = fzmode_terms_pack(r, m->values.data(), static_cast<ptrdiff_t>(m->values.size()), nullptr);
    m->pack = pack && pack[0] ? pack : "Stock";
  }
  FindCpuChoice(m.get());
  m->count_row = m->cpu_k >= 0 || CpuFill(r, m->values) != 2;
  MakeRows(m.get());
  ChoiceWords(m.get());
  return m;
}

std::shared_ptr<Mode> Shuffle();
std::shared_ptr<Mode> Plain()
{
  auto m = std::make_shared<Mode>();
  m->group = APP_MODE_NONE, m->name = "Race", m->about = "The game's own rules.";
  m->values = {3, 3};   // Laps 3, CPU level Master (the RACE page's defaults)
  m->count_row = true;
  MakeRows(m.get());
  return m;
}

// The track shuffle (app_shuffle.h): the race with no mode alone on the track, its one row the laps; never recorded
std::shared_ptr<Mode> Shuffle()
{
  auto m = std::make_shared<Mode>();
  m->group = APP_MODE_NONE, m->shuffle = true, m->name = "Track shuffle (experimental)";
  m->about = "Each lap is on another course, faded in as you cross the line. Alone on the track. Not recorded as a replay.";
  m->values = {3};   // Laps 3
  MakeRows(m.get());
  return m;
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

bool IsModeFile(const fs::path& p)
{
  std::string ext = U(p.extension());
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext == ".fzmode";
}

// a file opened: copied into the folder under its own name, or beside a different one of that name as "name (2)"
std::string CopyIn(const std::string& from)
{
  const fs::path src = P(from);
  std::string text;
  if (!IsModeFile(src) || !ReadFile(src, &text))
  {
    Say("the file %s is not a mode file that can be read (a .fzmode of 64 KB at most)%s", from);
    return {};
  }
  std::error_code e;
  const fs::path dir = P(s_folder);
  fs::create_directories(dir, e);
  const std::string stem = U(src.stem());
  for (int k = 1; k < 100; ++k)
  {
    const std::string name = k == 1 ? stem + ".fzmode" : stem + " (" + std::to_string(k) + ").fzmode";
    const fs::path to = dir / P(name);
    std::string there;
    if (fs::exists(to, e))
    {
      if (ReadFile(to, &there) && there == text)
      {
        Say("the file %s is in the Modes folder already as %s", from, name);
        return name;
      }
      continue;
    }
    std::ofstream o(to, std::ios::binary);
    o.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!o)
    {
      Say("the file %s could not be written into the Modes folder (%s)", from, name);
      return {};
    }
    Say("the file %s copied into the Modes folder as %s", from, name);
    return name;
  }
  return {};
}

std::shared_ptr<List> Scan(const List* built_in)
{
  auto list = std::make_shared<List>();
  list->push_back(Plain());
  list->push_back(Shuffle());
  if (built_in)
    for (const auto& m : *built_in)
      list->push_back(m);
  else
  {
    static const struct
    {
      const char *file, *text;
    } modes[APP_BUILTIN_MODES_N] = APP_BUILTIN_MODES_INIT;
    for (const auto& b : modes)
    {
      auto m = Compiled(APP_MODE_BUILT_IN, b.file, b.text);
      if (!m->error.empty())   // (the protocol's own files: a build whose compiler refuses one is a broken build)
        Say("the built-in mode %s does not compile: %s", m->file, m->error);
      list->push_back(m);
    }
  }
  if (s_folder.empty())
    return list;
  std::error_code e;
  std::vector<fs::path> files;
  for (fs::directory_iterator it(P(s_folder), e), end; !e && it != end && files.size() < MOST_FILES; it.increment(e))
    if (it->is_regular_file(e) && IsModeFile(it->path()))
      files.push_back(it->path());
  std::sort(files.begin(), files.end(), [](const fs::path& a, const fs::path& b) { return a.filename() < b.filename(); });
  for (const fs::path& p : files)
  {
    std::string text;
    const std::string name = U(p.filename());
    if (!ReadFile(p, &text))
    {
      auto m = std::make_shared<Mode>();
      m->group = APP_MODE_YOURS, m->file = name, m->name = name, m->error = "The file cannot be read (64 KB at most).";
      m->path = U(p);
      list->push_back(m);
      continue;
    }
    list->push_back(Compiled(APP_MODE_YOURS, name, text));
    list->back()->path = U(p);
  }
  return list;
}

void Work()
{
  List built_in;
  bool have_built_in = false;
  std::unique_lock lock(s_m);
  for (;;)
  {
    s_cv.wait(lock, [] { return s_asked || !s_adds.empty() || s_quit; });
    if (s_quit)
      return;
    auto adds = std::move(s_adds);
    s_adds.clear();
    s_asked = false, s_running = true;
    lock.unlock();
    std::string added;
    for (const auto& a : adds)
      if (std::string n = CopyIn(a.first); !n.empty())
        added = n;
    const auto t0 = std::chrono::steady_clock::now();
    auto list = Scan(have_built_in ? &built_in : nullptr);
    if (!have_built_in)
    {
      for (const auto& m : *list)
        if (m->group == APP_MODE_BUILT_IN)
          built_in.push_back(m);
      have_built_in = true;
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    int yours = 0, bad = 0;
    for (const auto& m : *list)
      yours += m->group == APP_MODE_YOURS, bad += !m->error.empty();
    std::fprintf(stderr, "modes: the list read in %.1f ms: %zu built in, %d of the player's (%d do not compile), from %s\n", ms,
                 built_in.size(), yours, bad, s_folder.empty() ? "no folder" : s_folder.c_str());
    lock.lock();
    s_done = list;
    if (!added.empty())
      s_added = added;
    s_running = false;
    s_busy = s_asked || !s_adds.empty() ? 1 : 0;
  }
}

void Ask()
{
  if (!s_started)
  {
    s_worker = std::thread(Work);
    s_worker.detach();   // (it lives as long as the program: never joined, so never in the way of the exit)
    s_started = true;
  }
  s_asked = true;
  s_busy = 1;
  s_cv.notify_one();
}

const Mode* At(int i)
{
  return i >= 0 && static_cast<std::size_t>(i) < s_list.size() ? s_list[static_cast<std::size_t>(i)].get() : nullptr;
}
Mode* AtW(int i)
{
  return i >= 0 && static_cast<std::size_t>(i) < s_list.size() ? s_list[static_cast<std::size_t>(i)].get() : nullptr;
}

std::string KeyOf(const Mode& m)
{
  return std::to_string(m.group) + (m.shuffle ? "/shuffle/" : "/") + m.file + "/" + (m.r ? fzmode_hash(m.r.get()) : "");
}

// a delay in words: "7 min", "45 s", "7 min 30 s"
std::string Delay(int steps)
{
  const int s = steps / STEPS, f = steps % STEPS;
  char out[48];
  if (f)
    std::snprintf(out, sizeof out, "%.2f s", steps / static_cast<double>(STEPS));
  else if (s >= 60 && s % 60)
    std::snprintf(out, sizeof out, "%d min %d s", s / 60, s % 60);
  else if (s >= 60)
    std::snprintf(out, sizeof out, "%d min", s / 60);
  else
    std::snprintf(out, sizeof out, "%d s", s);
  return out;
}

float Real(int32_t cell)
{
  float f;
  std::memcpy(&f, &cell, 4);
  return f;
}
int32_t Cell(float f)
{
  int32_t c;
  std::memcpy(&c, &f, 4);
  return c;
}
}  // namespace

extern "C" void app_modes_open(const char* modes_dir)
{
  s_folder = modes_dir && *modes_dir ? U(P(modes_dir)) : std::string();   // the Modes folder (app_paths.h APP_PATH_MODES)
  if (!s_folder.empty())
  {
    std::error_code e;
    fs::create_directories(P(s_folder), e);
  }
}

extern "C" const char* app_modes_folder(void) { return s_folder.c_str(); }

extern "C" void app_modes_scan(void)
{
  const std::lock_guard lock(s_m);
  Ask();
}

extern "C" int app_modes_busy(void) { return s_busy.load(); }

extern "C" int app_modes_frame(void)
{
  std::shared_ptr<List> done;
  {
    const std::lock_guard lock(s_m);
    done = std::move(s_done);
    s_done.reset();
    if (!s_added.empty())
      s_added_taken = s_added, s_added.clear();
  }
  if (!done)
    return 0;
  // the values set before stay with the same file of the same text (the race with none by its group)
  for (const auto& m : s_list)
  {
    s_kept[KeyOf(*m)] = m->values;
    s_kept[KeyOf(*m)].push_back(m->cpu_count);
  }
  for (auto& m : *done)
    if (auto it = s_kept.find(KeyOf(*m)); it != s_kept.end() && it->second.size() == m->values.size() + 1)
    {
      auto copy = std::make_shared<Mode>(*m);   // (the built-ins are shared with the worker: values on a copy)
      copy->values.assign(it->second.begin(), it->second.end() - 1);
      copy->cpu_count = it->second.back();
      m = copy;
    }
  s_list = std::move(*done);
  return 1;
}

namespace
{
// the CPUs a mode allows on its values (the racers it states less the player, 29 at most; 0 when it has none) and
// the number Practice races (its row's, as many as allowed by default)
int CpusMax(const Mode& m)
{
  if (m.shuffle)
    return 0;
  if (m.group == APP_MODE_NONE)
    return 29;
  if (!m.r || CpuFill(m.r.get(), m.values) == 2)
    return 0;
  const char* terms = fzmode_terms_rules_json(m.r.get(), m.values.data(), static_cast<ptrdiff_t>(m.values.size()));
  return std::clamp(Term(terms ? terms : "{}", "racers", 30) - 1, 0, 29);
}
int CpusRaced(const Mode& m)
{
  const int most = CpusMax(m);
  return m.cpu_count < 0 ? most : std::min<int>(m.cpu_count, most);
}
}  // namespace

extern "C" int app_modes_count(void) { return static_cast<int>(s_list.size()); }

extern "C" int app_modes_get(int i, app_mode_view* out)
{
  const Mode* m = At(i);
  if (!m || !out)
    return 0;
  out->group = m->group;
  out->name = m->name.c_str();
  out->about = m->error.empty() ? m->about.c_str() : m->error.c_str();
  out->badge = m->error.empty() ? m->badge.c_str() : "";
  out->file = m->file.c_str();
  out->path = m->path.c_str();
  out->hash = m->r ? fzmode_hash(m->r.get()) : "";
  out->bad = !m->error.empty();
  out->params = static_cast<int>(m->rows.size());
  out->pack = m->pack.empty() ? nullptr : m->pack.c_str();
  return 1;
}

namespace
{
const Row* RowOf(const Mode* m, int k)
{
  return m && k >= 0 && static_cast<std::size_t>(k) < m->rows.size() ? &m->rows[static_cast<std::size_t>(k)] : nullptr;
}
// the CPUs the mode allows with its CPU choice on (the CPU racers row's top)
int CpusMaxOn(const Mode& m)
{
  if (m.cpu_k < 0)
    return CpusMax(m);
  Mode on = m;
  on.values[static_cast<std::size_t>(m.cpu_k)] = m.cpu_on;
  return CpusMax(on);
}
bool CpusOff(const Mode& m) { return m.cpu_k >= 0 && m.values[static_cast<std::size_t>(m.cpu_k)] == m.cpu_off; }
// a range end's value a step on, or at an amount, held inside its own range and on its side of the other end
void RangeSet(Mode* m, const Row& row, int end, int32_t v)
{
  fzmode_param_info lo, hi;
  if (!fzmode_param(m->r.get(), static_cast<std::size_t>(row.k), &lo) || !fzmode_param(m->r.get(), static_cast<std::size_t>(row.k2), &hi))
    return;
  int32_t& vl = m->values[static_cast<std::size_t>(row.k)];
  int32_t& vh = m->values[static_cast<std::size_t>(row.k2)];
  if (end == 0)
    vl = std::clamp(v, lo.least, std::max(lo.least, std::min(lo.most, vh)));
  else
    vh = std::clamp(v, std::min(hi.most, std::max(hi.least, vl)), hi.most);
}
}  // namespace

extern "C" int app_modes_param(int i, int k, app_mode_param_view* out)
{
  const Mode* m = At(i);
  const Row* row = RowOf(m, k);
  if (!row || !out)
    return 0;
  std::memset(out, 0, sizeof *out);
  if (row->kind == ROW_CPUS)   // the CPU racers: Off (the mode's choice off), else how many (Practice's own number)
  {
    const int most = CpusMaxOn(*m), n = CpusRaced(*m);
    const bool off = CpusOff(*m);
    out->kind = APP_PARAM_STEPPER;
    std::snprintf(out->key, sizeof out->key, "cpu_racers");
    std::snprintf(out->label, sizeof out->label, "CPU racers");
    if (off)
      std::snprintf(out->value, sizeof out->value, "Off");
    else if (most == 0)
      std::snprintf(out->value, sizeof out->value, "None");
    else
      std::snprintf(out->value, sizeof out->value, "%d", n);
    out->first = off || most == 0 || (m->cpu_k < 0 && n <= 1);
    out->last = most == 0 || (!off && n >= most);
    return 1;
  }
  if (row->kind == ROW_RANGE)   // the machine setting's two ends
  {
    fzmode_param_info lo, hi;
    fzmode_param(m->r.get(), static_cast<std::size_t>(row->k), &lo);
    fzmode_param(m->r.get(), static_cast<std::size_t>(row->k2), &hi);
    const int32_t vl = m->values[static_cast<std::size_t>(row->k)], vh = m->values[static_cast<std::size_t>(row->k2)];
    out->kind = APP_PARAM_RANGE;
    std::snprintf(out->key, sizeof out->key, "machine_setting");
    std::snprintf(out->label, sizeof out->label, "Machine setting");
    std::snprintf(out->value, sizeof out->value, "%d \xE2\x80\x93 %d", vl, vh);   // (an en dash)
    out->lo = lo.most > lo.least ? static_cast<float>(vl - lo.least) / static_cast<float>(lo.most - lo.least) : 0.0f;
    out->hi = hi.most > hi.least ? static_cast<float>(vh - hi.least) / static_cast<float>(hi.most - hi.least) : 1.0f;
    out->first = vl <= lo.least, out->last = vh >= hi.most;
    return 1;
  }
  k = row->k;
  const int32_t v = m->values[static_cast<std::size_t>(k)];
  if (m->group == APP_MODE_NONE)
  {
    static const char* const levels[4] = {"Novice", "Standard", "Expert", "Master"};
    if (k == 0)
    {
      out->kind = APP_PARAM_STEPPER;
      std::snprintf(out->key, sizeof out->key, "laps");
      std::snprintf(out->label, sizeof out->label, "Laps");
      std::snprintf(out->value, sizeof out->value, "%d", v);
      out->first = v <= 1, out->last = v >= 99;
    }
    else
    {
      out->kind = APP_PARAM_CHOICE;
      std::snprintf(out->key, sizeof out->key, "cpu_level");
      std::snprintf(out->label, sizeof out->label, "CPU level");
      std::snprintf(out->value, sizeof out->value, "%s", levels[v & 3]);
      out->first = v <= 0, out->last = v >= 3, out->count = 4, out->chosen = v;
      for (int c = 0; c < 4; ++c)
        out->names[c] = levels[c];
    }
    return 1;
  }
  fzmode_param_info p;
  if (!fzmode_param(m->r.get(), static_cast<std::size_t>(k), &p))
    return 0;
  std::snprintf(out->label, sizeof out->label, "%s", p.label);
  std::snprintf(out->key, sizeof out->key, "%s", p.name ? p.name : "");
  const bool unset = p.or_word[0] && v == p.most;
  if (p.kind == 2)   // a switch
  {
    out->kind = APP_PARAM_SWITCH;
    out->toggle = 1, out->on = v != 0;
    std::snprintf(out->value, sizeof out->value, "%s", v ? "On" : "Off");
    return 1;
  }
  if (p.kind == 3)   // a choice (its `or` word the last)
  {
    out->kind = APP_PARAM_CHOICE;
    const std::vector<std::string>& words = m->words[static_cast<std::size_t>(k)];
    const char* name = unset ? p.or_word : v >= 0 && static_cast<std::size_t>(v) < words.size() ? words[static_cast<std::size_t>(v)].c_str() : "";
    std::snprintf(out->value, sizeof out->value, "%s", name);
    const int n = p.choices + (p.or_word[0] ? 1 : 0);
    if (n >= 2 && n <= 6 && words.size() == static_cast<std::size_t>(p.choices))
    {
      out->count = n, out->chosen = v;
      for (int c = 0; c < p.choices; ++c)
        out->names[c] = words[static_cast<std::size_t>(c)].c_str();
      if (p.or_word[0])
        out->names[p.choices] = p.or_word;
    }
  }
  else
  {
    out->kind = APP_PARAM_STEPPER;
    if (unset)
      std::snprintf(out->value, sizeof out->value, "%s", p.or_word);
    else if (p.kind == 1)
      std::snprintf(out->value, sizeof out->value, "%s", Delay(v).c_str());
    else if (p.real)
      std::snprintf(out->value, sizeof out->value, "%g", static_cast<double>(Real(v)));
    else
      std::snprintf(out->value, sizeof out->value, "%d%s%s", v, p.unit[0] ? " " : "", p.unit);
  }
  out->first = v <= p.least;
  out->last = v >= p.most;
  if (p.real)
    out->first = Real(v) <= Real(p.least), out->last = Real(v) >= Real(p.most);
  return 1;
}

extern "C" void app_modes_param_step(int i, int k, int end, int step)
{
  Mode* m = AtW(i);
  const Row* row = RowOf(m, k);
  if (!row)
    return;
  if (row->kind == ROW_CPUS)   // Off, 1, 2, ... the most the mode allows (held at the ends)
  {
    if (step == 0)
      return;
    const int most = CpusMaxOn(*m);
    if (CpusOff(*m))
    {
      if (step > 0 && most > 0)
        m->values[static_cast<std::size_t>(m->cpu_k)] = m->cpu_on, m->cpu_count = most <= 1 ? -1 : 1;
      return;
    }
    if (most <= 0)
      return;
    const int n = CpusRaced(*m);
    if (step < 0 && n <= 1)
    {
      if (m->cpu_k >= 0)
        m->values[static_cast<std::size_t>(m->cpu_k)] = m->cpu_off;
      return;
    }
    const int to = std::clamp(n + (step > 0 ? 1 : -1), 1, most);
    m->cpu_count = to >= most ? -1 : to;
    return;
  }
  if (row->kind == ROW_RANGE)
  {
    if (step == 0)
      return;
    fzmode_param_info p;
    if (!fzmode_param(m->r.get(), static_cast<std::size_t>(end ? row->k2 : row->k), &p))
      return;
    const int32_t v = m->values[static_cast<std::size_t>(end ? row->k2 : row->k)];
    RangeSet(m, *row, end, v + (step > 0 ? 1 : -1) * std::max(p.step, 1));
    return;
  }
  k = row->k;
  int32_t& v = m->values[static_cast<std::size_t>(k)];
  if (m->group == APP_MODE_NONE)
  {
    v = k == 0 ? std::clamp(v + step, 1, 99) : std::clamp(v + step, 0, 3);
    return;
  }
  fzmode_param_info p;
  if (!fzmode_param(m->r.get(), static_cast<std::size_t>(k), &p))
    return;
  if (p.kind == 2)
  {
    v = step == 0 ? !v : step > 0 ? 1 : 0;
    return;
  }
  if (step == 0)
    return;
  const bool has_or = p.or_word[0] != 0;
  if (p.real)
  {
    const float s = Real(p.step) > 0 ? Real(p.step) : (Real(p.most) - Real(p.least)) / 20.0f;
    float f = Real(v) + (step > 0 ? s : -s);
    f = std::clamp(f, Real(p.least), Real(p.most));
    v = Cell(f);
    return;
  }
  // the values from the least by the step up to the top, then the `or` word's (the most); held at the ends
  const int st = std::max(p.step, 1);
  if (step > 0)
    v = has_or && v >= p.top ? p.most : std::min(v + st, has_or ? p.top : p.most);
  else
    v = has_or && v == p.most ? p.top : std::max(v - st, p.least);
}

extern "C" void app_modes_param_amount(int i, int k, int end, float amount)
{
  Mode* m = AtW(i);
  const Row* row = RowOf(m, k);
  if (!row || row->kind != ROW_RANGE)
    return;
  fzmode_param_info p;
  if (!fzmode_param(m->r.get(), static_cast<std::size_t>(end ? row->k2 : row->k), &p))
    return;
  const int st = std::max(p.step, 1);
  const float span = static_cast<float>(p.most - p.least);
  const int32_t v = p.least + static_cast<int32_t>(std::lround(std::clamp(amount, 0.0f, 1.0f) * span / static_cast<float>(st))) * st;
  RangeSet(m, *row, end, v);
}

extern "C" int app_modes_courses(int i, uint32_t* out, int max)
{
  const Mode* m = At(i);
  if (!m || !m->r)
    return 0;
  int32_t c[128];
  const int n = fzmode_terms_courses(m->r.get(), m->values.data(), static_cast<ptrdiff_t>(m->values.size()), c, 128);
  int k = 0;
  for (int j = 0; j < n && k < max; ++j)
    if (c[j] > 0)
      out[k++] = static_cast<uint32_t>(c[j]);
  return k;
}


namespace
{
// the race's pack by its name in the one list (app_balance.h): its text and its name as the list has it
bool PackInto(const char* name, app_mode_race* out)
{
  app_balance_view p;   // (its texts stay for the program's life)
  if (!app_balance_get(app_balance_find(name), &p))
    return false;
  out->stats_json = p.stats_json;   // (NULL for Stock: the disc's stats)
  std::snprintf(out->pack, sizeof out->pack, "%s", p.name);
  return true;
}
}  // namespace

extern "C" int app_modes_race(int i, uint32_t course, const char* follow, app_mode_race* out)
{
  const Mode* m = At(i);
  if (!m || !out)
    return -1;
  out->why[0] = 0, out->mode_json[0] = 0, out->name[0] = 0;
  out->stats_json = nullptr, out->pack[0] = 0;
  out->track_shuffle = 0;
  std::snprintf(out->name, sizeof out->name, "%s", m->name.c_str());
  // the main page's Stats, for every race whose mode states no pack itself (a name the list lost: the disc's)
  if (!follow || !PackInto(follow, out))
    std::snprintf(out->pack, sizeof out->pack, "Stock");
  if (m->shuffle)
  {
    // alone, the game's own rules, the laps the row says; a new course at every lap's line but the last
    out->laps = static_cast<uint32_t>(m->values[0]), out->cpu_level = 3, out->cpus = 0;
    out->boost_start = 0, out->mine_regen_ms = 0, out->finish_limit_s = 0;
    out->setting_low = 0, out->setting_high = 100;
    out->track_shuffle = 1;
    return 0;
  }
  if (m->group == APP_MODE_NONE)
  {
    // the RACE page's race: 29 CPUs, the game's own rules (app_menu.c race_ask)
    out->laps = static_cast<uint32_t>(m->values[0]), out->cpu_level = static_cast<uint32_t>(m->values[1]);
    out->cpus = static_cast<uint32_t>(CpusRaced(*m)), out->boost_start = 0, out->mine_regen_ms = 0, out->finish_limit_s = 0;
    out->setting_low = 0, out->setting_high = 100;
    return 0;
  }
  if (!m->r)
  {
    std::snprintf(out->why, sizeof out->why, "%s", m->error.c_str());
    return -1;
  }
  fzmode_result* r = m->r.get();
  // a mode whose pack is a parameter's choice: the choice that names the main page's Stats is the one sent ("stock"
  // the disc's; none names it, a player's own pack: the parameter stays as it is, the race's pack is setup.stats)
  std::vector<int32_t> sent = m->values;
  if (const int k = fzmode_terms_pack_param(r); k >= 0 && k < static_cast<int>(sent.size()))
  {
    fzmode_param_info info;
    if (fzmode_param(r, static_cast<std::size_t>(k), &info))
      for (int c = 0; c < info.choices; ++c)
      {
        const char* word = fzmode_param_choice(r, static_cast<std::size_t>(k), c);
        const bool stock = word && !std::strcmp(word, "stock");
        if (word && (stock ? !out->stats_json : !std::strcmp(word, out->pack)))
          sent[static_cast<std::size_t>(k)] = c;
      }
  }
  const int32_t* v = sent.data();
  const ptrdiff_t n = static_cast<ptrdiff_t>(sent.size());
  if (const char* refused = fzmode_values_refusal(r, v, n))
  {
    std::snprintf(out->why, sizeof out->why, "%s", refused);
    return -1;
  }
  const char* start = fzmode_start_json(r, v, n, nullptr, -1);
  if (!start || std::strlen(start) + 1 > sizeof out->mode_json)
  {
    std::snprintf(out->why, sizeof out->why, "%s", start ? "the mode is too big" : fzmode_refusal(r));
    return -1;
  }
  std::snprintf(out->mode_json, sizeof out->mode_json, "%s", start);
  // the stat pack the mode's file states itself (the launcher's AppState.Practice: "Stat pack not found" stops the
  // start); `stats stock`: the disc's. A mode that states none, or by a parameter's choice, keeps the Stats' above
  if (fzmode_terms_pack_stated(r))
  {
    const char* pack = fzmode_terms_pack(r, v, n, nullptr);
    if (!PackInto(pack && pack[0] ? pack : "Stock", out))
    {
      std::snprintf(out->why, sizeof out->why, "Stat pack not found: %s", pack ? pack : "");
      return -1;
    }
  }
  const std::string terms = fzmode_terms_rules_json(r, v, n) ? fzmode_terms_rules_json(r, v, n) : "{}";
  // the laps on this course (the game's 3 where the mode says none; 0 unlimited)
  const int laps = fzmode_laps_for(r, static_cast<int>(course), v, n);
  out->laps = laps < 0 ? 3u : static_cast<uint32_t>(laps);
  // the CPUs: none when the mode allows none on these values, else the CPUs row's number (by default as many as its
  // racers allow)
  out->cpus = static_cast<uint32_t>(CpusRaced(*m));
  out->cpu_level = static_cast<uint32_t>(std::clamp(Term(terms, "cpu-level", 3), 0, 3));
  out->boost_start = Term(terms, "boost-start", 0) != 0;
  out->mine_regen_ms = static_cast<uint32_t>(std::max(0, Term(terms, "mine-regen", 0)));
  out->finish_limit_s = static_cast<uint32_t>(std::max(0, Term(terms, "finish-limit", 0)));
  out->setting_low = std::clamp(Term(terms, "machine-setting", 0), 0, 100);
  out->setting_high = std::clamp(Term(terms, "machine-setting-high", 100), out->setting_low, 100);
  return 0;
}

extern "C" int app_modes_add_file(const char* path)
{
  if (s_folder.empty() || !path || !IsModeFile(P(path)))
    return -1;
  const std::lock_guard lock(s_m);
  s_adds.emplace_back(path, std::string());
  Ask();
  return 0;
}

extern "C" int app_modes_take_added(void)
{
  if (s_added_taken.empty())
    return -1;
  for (std::size_t i = 0; i < s_list.size(); ++i)
    if (s_list[i]->group == APP_MODE_YOURS && s_list[i]->file == s_added_taken)
    {
      s_added_taken.clear();
      return static_cast<int>(i);
    }
  return -1;
}

// ---- Practice's presets (menu_presets.h menu_practice_preset, _default, _apply) ----
namespace
{
// a JSON string of UTF-8 text ('"', '\\' and the control characters escaped)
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
// a parameter's name as a body keeps it: the mode's own (the race with no mode: laps, cpu-level; the shuffle: laps)
std::string ParamName(const Mode& m, std::size_t k)
{
  if (m.group == APP_MODE_NONE)
    return k == 0 ? "laps" : "cpu-level";
  fzmode_param_info p;
  return m.r && fzmode_param(m.r.get(), k, &p) && p.name ? p.name : std::string();
}
bool HasCpusRow(const Mode& m)
{
  for (const Row& r : m.rows)
    if (r.kind == ROW_CPUS)
      return true;
  return false;
}
// the CPU racers row's number (with the mode's CPU choice on: Off is that choice's value, kept in "values")
int CpusNumber(const Mode& m)
{
  const int most = CpusMaxOn(m);
  return m.cpu_count < 0 ? most : std::min<int>(m.cpu_count, most);
}
// the body: "mode", "modeFile" (one of YOURS), "modeHash", "values" by parameter name in the mode's order (a real's
// bits as a whole number, as the lobby's), "cpus" (the mode with a CPU racers row), "course"; "" for a file that does
// not compile
std::string BodyOf(const Mode& m, uint32_t course)
{
  if (!m.error.empty())
    return {};
  std::string s = "{\"mode\":" + Quoted(m.name);
  if (m.group == APP_MODE_YOURS)
    s += ",\"modeFile\":" + Quoted(m.file);
  if (m.r)
    s += std::string(",\"modeHash\":") + Quoted(fzmode_hash(m.r.get()));
  s += ",\"values\":{";
  for (std::size_t k = 0; k < m.values.size(); ++k)
    s += (k ? "," : "") + Quoted(ParamName(m, k)) + ":" + std::to_string(m.values[k]);
  s += "}";
  if (HasCpusRow(m))
    s += ",\"cpus\":" + std::to_string(CpusNumber(m));
  return s + ",\"course\":" + std::to_string(course) + "}";
}
int Out(const std::string& body, char* out, int bytes)
{
  if (body.empty() || !out || bytes <= 0 || body.size() + 1 > static_cast<std::size_t>(bytes))
    return 0;
  std::memcpy(out, body.c_str(), body.size() + 1);
  return static_cast<int>(body.size());
}
// a value brought into the parameter's range (a real's as a real; the race with no mode: laps 1..99, a CPU level 0..3)
int32_t InRange(const Mode& m, std::size_t k, int32_t v)
{
  if (m.group == APP_MODE_NONE)
    return k == 0 ? std::clamp(v, 1, 99) : std::clamp(v, 0, 3);
  fzmode_param_info p;
  if (!m.r || !fzmode_param(m.r.get(), k, &p))
    return v;
  if (p.real)
  {
    const float f = Real(v);
    return std::isnan(f) ? p.value_default : Cell(std::clamp(f, Real(p.least), Real(p.most)));
  }
  return std::clamp(v, p.least, std::max(p.least, p.most));
}
std::string Member(const picojson::object& o, const char* key)
{
  const auto it = o.find(key);
  return it != o.end() && it->second.is<std::string>() ? it->second.get<std::string>() : std::string();
}
}  // namespace

extern "C" int app_modes_preset(int i, uint32_t course, char* out, int bytes)
{
  const Mode* m = At(i);
  return m ? Out(BodyOf(*m, course), out, bytes) : 0;
}

extern "C" int app_modes_preset_default(uint32_t course, char* out, int bytes)
{
  return Out(BodyOf(*Plain(), course), out, bytes);   // (the race with no mode as it starts: Laps 3, Master, every CPU)
}

extern "C" int app_modes_preset_apply(const char* body, int* mode, uint32_t* course)
{
  picojson::value v;
  if (!body || !app_json::Parseable(body) || !picojson::parse(v, body).empty() || !v.is<picojson::object>())
    return 0;   // (a shared preset's body: checked first, app_json.h)
  const picojson::object& o = v.get<picojson::object>();
  const std::string name = Member(o, "mode"), file = Member(o, "modeFile");
  // the mode: one of YOURS by its file's name (any case when no file has it exactly), else by name (the built-ins and
  // the race with no mode first)
  int at = -1;
  for (int pass = 0; pass < 2 && at < 0; ++pass)
    for (std::size_t j = 0; j < s_list.size() && at < 0; ++j)
    {
      const Mode& m = *s_list[j];
      if (!file.empty())
      {
        auto lower = [](std::string t) {
          for (char& c : t)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
          return t;
        };
        if (m.group == APP_MODE_YOURS && (pass == 0 ? m.file == file : lower(m.file) == lower(file)))
          at = static_cast<int>(j);
      }
      else if (m.name == name && (pass == 1 || m.group != APP_MODE_YOURS))
        at = static_cast<int>(j);
    }
  Mode* m = AtW(at);
  if (!m || !m->error.empty())
  {
    std::fprintf(stderr, "modes: a preset's mode is not here: \"%s\"%s%s\n", name.c_str(), file.empty() ? "" : " in ", file.c_str());
    return 0;
  }
  // its values: the defaults, then the body's by name (a name the mode no longer has dropped, a value brought into range)
  std::vector<int32_t> values = m->group == APP_MODE_NONE ? (m->shuffle ? Shuffle()->values : Plain()->values) : m->values;
  if (m->group != APP_MODE_NONE)
    for (std::size_t k = 0; k < values.size(); ++k)
    {
      fzmode_param_info p;
      if (fzmode_param(m->r.get(), k, &p))
        values[k] = p.value_default;
    }
  const auto vals = o.find("values");
  int dropped = 0;
  if (vals != o.end() && vals->second.is<picojson::object>())
    for (const auto& [key, val] : vals->second.get<picojson::object>())
    {
      std::size_t k = 0;
      while (k < values.size() && ParamName(*m, k) != key)
        ++k;
      if (k == values.size() || !val.is<double>())
      {
        ++dropped;
        continue;
      }
      const double d = std::clamp(val.get<double>(), -2147483648.0, 2147483647.0);
      values[k] = InRange(*m, k, static_cast<int32_t>(d));
    }
  int lo = -1, hi = -1;   // (the machine setting's two ends never cross)
  if (m->r && FindSettingRange(*m, &lo, &hi) && values[static_cast<std::size_t>(lo)] > values[static_cast<std::size_t>(hi)])
    values[static_cast<std::size_t>(hi)] = values[static_cast<std::size_t>(lo)];
  m->values = values;
  m->cpu_count = -1;
  const auto cpus = o.find("cpus");
  if (HasCpusRow(*m) && cpus != o.end() && cpus->second.is<double>())
  {
    const int most = CpusMaxOn(*m), n = static_cast<int>(std::clamp(cpus->second.get<double>(), 0.0, 99.0));
    m->cpu_count = most <= 0 || n >= most ? -1 : std::max(n, 1);
  }
  const auto c = o.find("course");
  if (course && c != o.end() && c->second.is<double>() && c->second.get<double>() >= 0 && c->second.get<double>() < 4096)
  {
    const uint32_t want = static_cast<uint32_t>(c->second.get<double>());
    uint32_t races[128];
    const int n = app_modes_courses(at, races, 128);
    if (n == 0 || std::find(races, races + n, want) != races + n)
      *course = want;
  }
  if (mode)
    *mode = at;
  std::fprintf(stderr, "modes: a preset laid on Practice: %s (place %d); %d values of names the mode has not dropped\n",
               m->name.c_str(), at, dropped);
  return 1;
}
