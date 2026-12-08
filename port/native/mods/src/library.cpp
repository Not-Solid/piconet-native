// library.cpp: mods/library.h (ModLibrary.cs: ModFile, ModText, ModPart, ModManifest, InstalledMod, ModLibrary).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "mods/library.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>

#include "fs.h"
#include "json.h"
#include "mods/archive.h"
#include "mods/tree.h"
#include "text.h"

namespace fs = std::filesystem;

namespace mods
{
namespace detail
{
// "2026-11-03T07:33:22.8236176+00:00" (DateTimeOffset's "o"; a time without its offset taken as UTC) in 100 ns since
// 1970 UTC; nothing when it is no such time.
std::optional<std::int64_t> TicksOf(const std::string& s)
{
  auto digits = [&](std::size_t at, std::size_t n, int* v) {
    if (at + n > s.size())
      return false;
    int x = 0;
    for (std::size_t i = at; i < at + n; ++i)
    {
      if (s[i] < '0' || s[i] > '9')
        return false;
      x = x * 10 + (s[i] - '0');
    }
    *v = x;
    return true;
  };
  int y, mo, d, h = 0, mi = 0, sec = 0;
  if (!digits(0, 4, &y) || s.size() < 10 || s[4] != '-' || !digits(5, 2, &mo) || s[7] != '-' || !digits(8, 2, &d))
    return std::nullopt;
  std::size_t at = 10;
  std::int64_t fraction = 0;
  if (at < s.size() && (s[at] == 'T' || s[at] == ' '))
  {
    if (!digits(at + 1, 2, &h) || at + 3 >= s.size() || s[at + 3] != ':' || !digits(at + 4, 2, &mi))
      return std::nullopt;
    at += 6;
    if (at < s.size() && s[at] == ':')
    {
      if (!digits(at + 1, 2, &sec))
        return std::nullopt;
      at += 3;
      if (at < s.size() && s[at] == '.')
      {
        ++at;
        int n = 0;
        while (at < s.size() && s[at] >= '0' && s[at] <= '9')
        {
          if (n < 7)
            fraction = fraction * 10 + (s[at] - '0');
          ++n, ++at;
        }
        if (n == 0)
          return std::nullopt;
        for (; n < 7; ++n)
          fraction *= 10;
      }
    }
  }
  int offset = 0;
  if (at < s.size())
  {
    if (s[at] == 'Z' && at + 1 == s.size())
      at = s.size();
    else if ((s[at] == '+' || s[at] == '-') && at + 6 == s.size() && s[at + 3] == ':')
    {
      int oh, om;
      if (!digits(at + 1, 2, &oh) || !digits(at + 4, 2, &om) || oh > 14 || om > 59)
        return std::nullopt;
      offset = (s[at] == '-' ? -1 : 1) * (oh * 60 + om);
      at = s.size();
    }
    else
      return std::nullopt;
  }
  if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || sec > 59 || y < 1)
    return std::nullopt;
  const std::chrono::year_month_day ymd{std::chrono::year{y}, std::chrono::month{static_cast<unsigned>(mo)},
                                        std::chrono::day{static_cast<unsigned>(d)}};
  if (!ymd.ok())
    return std::nullopt;
  const std::int64_t days = std::chrono::sys_days(ymd).time_since_epoch().count();
  const std::int64_t seconds = days * 86400 + h * 3600 + mi * 60 + sec - std::int64_t{offset} * 60;
  return seconds * 10'000'000 + fraction;
}

// DateTimeOffset.UtcNow.ToString("o")
std::string NowText()
{
  const auto now = std::chrono::system_clock::now();
  const std::int64_t ticks =
      std::chrono::duration_cast<std::chrono::duration<std::int64_t, std::ratio<1, 10'000'000>>>(now.time_since_epoch()).count();
  const std::int64_t seconds = ticks / 10'000'000, fraction = ticks % 10'000'000;
  const std::chrono::sys_days day{std::chrono::days{seconds / 86400}};
  const std::chrono::year_month_day ymd{day};
  const std::int64_t in_day = seconds % 86400;
  char b[64];
  std::snprintf(b, sizeof b, "%04d-%02u-%02uT%02d:%02d:%02d.%07lld+00:00", static_cast<int>(ymd.year()),
                static_cast<unsigned>(ymd.month()), static_cast<unsigned>(ymd.day()), static_cast<int>(in_day / 3600),
                static_cast<int>(in_day / 60 % 60), static_cast<int>(in_day % 60), static_cast<long long>(fraction));
  return b;
}
}  // namespace detail

// ---- ModText ----

std::string ModText::Decode(const Bytes& bytes)
{
  std::size_t begin = 0, end = std::min<std::size_t>(bytes.size(), MostShown);
  if (end >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
    begin = 3;
  const std::string span(bytes.begin() + static_cast<std::ptrdiff_t>(begin), bytes.begin() + static_cast<std::ptrdiff_t>(end));
  std::u16string text;
  if (text::ValidUtf8(span))
    text = text::Utf16(span);
  else
    for (unsigned char c : span)
      text.push_back(c);  // Latin-1
  std::u16string lines;
  for (std::size_t i = 0; i < text.size(); ++i)
  {
    if (text[i] == u'\r')
    {
      lines.push_back(u'\n');
      if (i + 1 < text.size() && text[i + 1] == u'\n')
        ++i;
      continue;
    }
    lines.push_back(text[i]);
  }
  std::u16string kept;
  for (char16_t c : lines)
    if (c == u'\n' || c == u'\t' || !text::IsControl(c))
      kept.push_back(c);
  std::size_t e = kept.size();
  while (e > 0 && text::IsWhite(kept[e - 1]))
    --e;
  kept.resize(e);
  return text::Utf8(kept);
}

// ---- ModManifest ----

std::set<std::string> ModManifest::PartsOn() const
{
  std::set<std::string> on;
  for (const auto& p : parts)
    if (p.on)
      on.insert(p.path);
  return on;
}

ModManifest ModManifest::WithOn(const std::set<std::string>& on) const
{
  if (Fixed())
    return *this;
  ModManifest m = *this;
  for (auto& p : m.parts)
    p.on = on.count(p.path) != 0;
  return m;
}

std::vector<ModFile> ModManifest::Files() const
{
  std::vector<const ModPart*> on;
  for (const auto& p : parts)
    if (p.on)
      on.push_back(&p);
  std::stable_sort(on.begin(), on.end(), [](const ModPart* a, const ModPart* b) { return ExplorerOrder::PathsLess(a->path, b->path); });
  std::map<std::string, ModFile> files;  // by the path's OrdinalIgnoreCase key
  for (const ModPart* part : on)
  {
    for (const auto& file : part->files)
      files[text::Folded(file.disc)] = file;
    for (const auto& same : part->same)
      files.erase(text::Folded(same));
  }
  std::vector<ModFile> list;
  for (auto& [key, file] : files)
    list.push_back(file);
  std::stable_sort(list.begin(), list.end(),
                   [](const ModFile& a, const ModFile& b) { return text::CompareOrdinal(text::Utf16(a.disc), text::Utf16(b.disc)) < 0; });
  return list;
}

std::vector<int> ModManifest::Courses() const
{
  // ^stage/(?:st|selst|COLI_COURSE)(\d{2})\b, any case
  std::set<int> courses;
  for (const auto& p : parts)
    for (const auto& f : p.files)
    {
      const std::u16string s = text::Utf16(f.disc);
      const std::u16string lower = text::Lower(s);
      if (lower.rfind(u"stage/", 0) != 0)
        continue;
      for (const std::u16string_view word : {u"st", u"selst", u"coli_course"})
      {
        const std::size_t at = 6 + word.size();
        if (lower.compare(6, word.size(), word) != 0 || at + 2 > lower.size() || !text::IsAsciiDigit(lower[at]) ||
            !text::IsAsciiDigit(lower[at + 1]) || (at + 2 < lower.size() && text::IsWord(lower[at + 2])))
          continue;
        courses.insert((lower[at] - u'0') * 10 + (lower[at + 1] - u'0'));
        break;
      }
    }
  return {courses.begin(), courses.end()};
}

// ---- InstalledMod ----

std::string InstalledMod::FilesFolder() const
{
  return fsx::Combine(folder, "files");
}

std::string InstalledMod::Store() const
{
  return fsx::Combine(folder, ModManifest::StoreFolder);
}

std::string InstalledMod::PathOf(const ModFile& file) const
{
  return manifest.Fixed() ? fsx::Combine(FilesFolder(), file.disc) : fsx::Combine(Store(), file.sha256);
}

std::optional<std::string> InstalledMod::Picture() const
{
  if (!manifest.picture)
    return std::nullopt;
  const std::string p = fsx::Combine(folder, *manifest.picture);
  std::error_code ec;
  return fs::is_regular_file(fsx::Path(p), ec) ? std::optional<std::string>(p) : std::nullopt;
}

std::optional<std::string> InstalledMod::ReadText(const std::string& path) const
{
  const auto it = std::find_if(manifest.texts.begin(), manifest.texts.end(), [&](const ModText& t) { return t.path == path; });
  if (it == manifest.texts.end())
    return std::nullopt;
  const fs::path file = fsx::Path(fsx::Combine(Store(), it->sha256));
  std::error_code ec;
  const auto size = fs::file_size(file, ec);
  if (ec || size > static_cast<std::uintmax_t>(1 << 20))  // ModImport.MostText
    return std::nullopt;
  Bytes bytes;
  if (!fsx::ReadAll(file, &bytes, nullptr))
    return std::nullopt;
  return ModText::Decode(bytes);
}

std::optional<std::string> InstalledMod::CarData() const
{
  for (const auto& f : manifest.Files())
    if (f.kind == ModFileClass::CarData)
      return PathOf(f);
  return std::nullopt;
}

// ---- ModLibrary ----

ModLibrary ModLibrary::InData(const std::string& data_folder)
{
  return ModLibrary(fsx::Combine(data_folder, FolderName));
}

namespace
{
struct Listed
{
  std::string id;
  bool on = false;
  std::optional<std::set<std::string>> parts;
};

std::vector<Listed> ReadList(const std::string& folder)
{
  std::vector<Listed> list;
  const fs::path path = fsx::Path(fsx::Combine(folder, ModLibrary::ListFile));
  std::error_code ec;
  if (!fs::is_regular_file(path, ec) || fs::file_size(path, ec) > (16u << 20) || ec)
    return list;
  Bytes bytes;
  json::value doc;
  if (!fsx::ReadAll(path, &bytes, nullptr) || !json::Parse(std::string(bytes.begin(), bytes.end()), &doc))
    return list;  // a list that cannot be read: every mod off, in the order of import
  if (!doc.is<picojson::object>())
    return list;
  const auto& root = doc.get<picojson::object>();
  const auto mods = root.find("mods");
  if (mods == root.end() || !mods->second.is<picojson::array>())
    return list;
  for (const auto& m : mods->second.get<picojson::array>())
  {
    if (!m.is<picojson::object>())
      continue;
    const auto& o = m.get<picojson::object>();
    const auto id = o.find("id");
    if (id == o.end() || !id->second.is<std::string>())
      continue;
    const std::string& name = id->second.get<std::string>();
    if (std::any_of(list.begin(), list.end(), [&](const Listed& l) { return l.id == name; }))
      continue;
    Listed entry{name, false, std::nullopt};
    if (const auto p = o.find("parts"); p != o.end() && p->second.is<picojson::array>())
    {
      entry.parts.emplace();
      for (const auto& e : p->second.get<picojson::array>())
        if (e.is<std::string>())
          entry.parts->insert(e.get<std::string>());
    }
    const auto on = o.find("on");
    entry.on = on != o.end() && on->second.is<bool>() && on->second.get<bool>();
    list.push_back(std::move(entry));
  }
  return list;
}

std::optional<std::vector<ModFile>> FilesOf(const json::value& list, int form)
{
  std::vector<ModFile> files;
  for (const auto& f : json::Array(list))
  {
    const std::string sha = json::String(json::Get(f, "sha256")).value_or("");
    const auto disc_text = json::String(json::Get(f, "disc"));
    const auto disc = disc_text ? ModArchive::Safe(*disc_text) : std::nullopt;
    const auto class_text = json::String(json::Get(f, "class"));
    const auto kind = class_text ? ClassOfWord(*class_text) : std::nullopt;
    if (!disc || !kind || (form >= 2 && !ModLibrary::IsSha256(sha)))
      return std::nullopt;
    ModFile file;
    file.disc = *disc;
    file.kind = *kind;
    file.online = json::Bool(json::Get(f, "online"));
    if (const auto* why = json::Find(f, "why"))
      file.why = json::String(*why);
    const auto* is_new = json::Find(f, "new");
    file.is_new = is_new && json::Bool(*is_new);
    file.size = json::Int64(json::Get(f, "size"));
    file.sha256 = sha;
    files.push_back(std::move(file));
  }
  return files;
}

std::optional<std::vector<ModText>> TextsOf(const json::value& root, int form)
{
  std::vector<ModText> texts;
  const auto* list = form < 2 ? nullptr : json::Find(root, "texts");
  if (!list)
    return texts;
  for (const auto& t : json::Array(*list))
  {
    const std::string sha = json::String(json::Get(t, "sha256")).value_or("");
    const auto path_text = json::String(json::Get(t, "path"));
    const auto at = path_text ? ModArchive::Safe(*path_text) : std::nullopt;
    if (!at || !ModLibrary::IsSha256(sha))
      return std::nullopt;
    texts.push_back({*at, json::Int64(json::Get(t, "size")), sha});
  }
  return texts;
}

// ---- writing, in the launcher's form ----

struct Writer
{
  bool indented = false;
  std::string out;
  int depth = 0;
  std::vector<bool> empty;  // each open container: nothing in it yet
  bool after_key = false;

  void Newline()
  {
    if (!indented)
      return;
    out.push_back('\n');
    out.append(static_cast<std::size_t>(depth) * 2, ' ');
  }
  void Separate()
  {
    if (after_key)
    {
      after_key = false;
      return;
    }
    if (empty.empty())
      return;
    if (!empty.back())
      out.push_back(',');
    empty.back() = false;
    Newline();
  }
  void Key(const char* key)
  {
    Separate();
    out += text::JsonString(key);
    out += indented ? ": " : ":";
    after_key = true;
  }
  void Open(char c)
  {
    Separate();
    out.push_back(c);
    ++depth;
    empty.push_back(true);
  }
  void Close(char c)
  {
    const bool nothing = empty.back();
    empty.pop_back();
    --depth;
    if (!nothing)
      Newline();
    out.push_back(c);
  }
  void String(std::string_view s)
  {
    Separate();
    out += text::JsonString(s);
  }
  void Bool(bool b)
  {
    Separate();
    out += b ? "true" : "false";
  }
  void Number(std::int64_t n)
  {
    Separate();
    out += std::to_string(n);
  }
};

bool WriteText(const fs::path& file, const std::string& body, std::string* why)
{
  return fsx::WriteAll(file, body.data(), body.size(), why);
}
}  // namespace

std::vector<InstalledMod> ModLibrary::Read() const
{
  std::error_code ec;
  const fs::path root = fsx::Path(folder_);
  if (!fs::is_directory(root, ec))
    return {};
  std::vector<std::pair<std::string, ModManifest>> found;  // in the folder's order
  for (fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
  {
    std::error_code e2;
    if (!it->is_directory(e2))
      continue;
    const std::string name = fsx::Utf8(it->path().filename());
    if (name.size() >= 5 && name.compare(name.size() - 5, 5, ".part") == 0)
      continue;
    if (auto manifest = ReadManifest(it->path().string()); manifest && manifest->id == name)
    {
      const auto known = std::find_if(found.begin(), found.end(), [&](const auto& f) { return f.first == manifest->id; });
      if (known != found.end())
        known->second = std::move(*manifest);
      else
        found.emplace_back(manifest->id, std::move(*manifest));
    }
  }
  std::vector<InstalledMod> list;
  for (const auto& listed : ReadList(folder_))
  {
    const auto it = std::find_if(found.begin(), found.end(), [&](const auto& f) { return f.first == listed.id; });
    if (it == found.end())
      continue;
    ModManifest manifest = listed.parts ? it->second.WithOn(*listed.parts) : std::move(it->second);
    found.erase(it);
    list.push_back({std::move(manifest), fsx::Combine(folder_, listed.id), listed.on});
  }
  std::stable_sort(found.begin(), found.end(),
                   [](const auto& a, const auto& b) { return a.second.imported_ticks < b.second.imported_ticks; });
  for (auto& [id, manifest] : found)
    list.push_back({std::move(manifest), fsx::Combine(folder_, id), false});
  return list;
}

bool ModLibrary::Save(const std::vector<InstalledMod>& mods, std::string* why) const
{
  std::error_code ec;
  fs::create_directories(fsx::Path(folder_), ec);
  if (ec)
  {
    if (why)
      *why = "Could not make the Mods folder: " + ec.message();
    return false;
  }
  Writer w;
  w.indented = true;
  w.Open('{');
  w.Key("format");
  w.Number(1);
  w.Key("mods");
  w.Open('[');
  for (const auto& mod : mods)
  {
    w.Open('{');
    w.Key("id");
    w.String(mod.manifest.id);
    w.Key("on");
    w.Bool(mod.on);
    if (!mod.manifest.Fixed())
    {
      w.Key("parts");
      w.Open('[');
      for (const auto& p : mod.manifest.parts)
        if (p.on)
          w.String(p.path);
      w.Close(']');
    }
    w.Close('}');
  }
  w.Close(']');
  w.Close('}');
  const fs::path temp = fsx::Path(fsx::Combine(folder_, std::string(ListFile) + ".new"));
  if (!WriteText(temp, w.out, why))
    return false;
  fs::rename(temp, fsx::Path(fsx::Combine(folder_, ListFile)), ec);
  if (ec)
  {
    if (why)
      *why = "Could not write mods.json: " + ec.message();
    return false;
  }
  return true;
}

bool ModLibrary::Remove(const InstalledMod& mod, std::string* why) const
{
  std::error_code ec;
  const fs::path folder = fsx::Path(mod.folder);
  if (!fs::is_directory(folder, ec) || folder.lexically_normal().parent_path() != fsx::Path(folder_).lexically_normal())
    return true;
  fs::remove_all(folder, ec);
  if (ec)
  {
    if (why)
      *why = "Could not remove the mod: " + ec.message();
    return false;
  }
  return true;
}

bool ModLibrary::WriteManifest(const std::string& folder, const ModManifest& m, std::string* why)
{
  if (m.Fixed())
  {
    if (why)
      *why = "a manifest of the first form is not written";
    return false;
  }
  Writer w;
  w.Open('{');
  w.Key("format");
  w.Number(ModManifest::Format);
  w.Key("id");
  w.String(m.id);
  w.Key("name");
  w.String(m.name);
  w.Key("source");
  w.String(m.source);
  w.Key("sourceSha256");
  w.String(m.source_sha256);
  w.Key("imported");
  w.String(m.imported);
  w.Key("dropped");
  w.Open('{');
  for (const auto& [reason, count] : m.dropped)
  {
    w.Key(reason.c_str());
    w.Number(count);
  }
  w.Close('}');
  w.Key("parts");
  w.Open('[');
  for (const auto& part : m.parts)
  {
    w.Open('{');
    w.Key("path");
    w.String(part.path);
    w.Key("on");
    w.Bool(part.on);
    w.Key("files");
    w.Open('[');
    for (const auto& f : part.files)
    {
      w.Open('{');
      w.Key("disc");
      w.String(f.disc);
      w.Key("class");
      w.String(ClassWord(f.kind));
      w.Key("online");
      w.Bool(f.online);
      w.Key("size");
      w.Number(f.size);
      w.Key("sha256");
      w.String(f.sha256);
      if (f.why)
      {
        w.Key("why");
        w.String(*f.why);
      }
      if (f.is_new)
      {
        w.Key("new");
        w.Bool(true);
      }
      w.Close('}');
    }
    w.Close(']');
    w.Key("same");
    w.Open('[');
    for (const auto& d : part.same)
      w.String(d);
    w.Close(']');
    w.Close('}');
  }
  w.Close(']');
  w.Key("texts");
  w.Open('[');
  for (const auto& t : m.texts)
  {
    w.Open('{');
    w.Key("path");
    w.String(t.path);
    w.Key("size");
    w.Number(t.size);
    w.Key("sha256");
    w.String(t.sha256);
    w.Close('}');
  }
  w.Close(']');
  if (m.picture)
  {
    w.Key("picture");
    w.String(*m.picture);
  }
  w.Close('}');
  return WriteText(fsx::Path(fsx::Combine(folder, ModManifest::FileName)), w.out, why);
}

std::optional<ModManifest> ModLibrary::ReadManifest(const std::string& folder)
{
  const fs::path path = fsx::Path(fsx::Combine(folder, ModManifest::FileName));
  std::error_code ec;
  if (!fs::is_regular_file(path, ec) || fs::file_size(path, ec) > (64u << 20) || ec)
    return std::nullopt;
  Bytes bytes;
  json::value doc;
  if (!fsx::ReadAll(path, &bytes, nullptr) || !json::Parse(std::string(bytes.begin(), bytes.end()), &doc))
    return std::nullopt;
  try
  {
    const json::value& r = doc;
    const int form = json::Int32(json::Get(r, "format"));
    if (form != 1 && form != ModManifest::Format)
      return std::nullopt;
    ModManifest m;
    m.form = form;
    if (form == 1)
    {
      // the folders chosen at the import, all of them ticked, the files (one each by disc path) in the last
      auto files = FilesOf(json::Get(r, "files"), form);
      if (!files)
        return std::nullopt;
      std::vector<std::string> chosen;
      for (const auto& c : json::Array(json::Get(r, "chosen")))
        chosen.push_back(json::String(c).value_or(""));
      for (std::size_t i = 0; i < chosen.size(); ++i)
        m.parts.push_back({chosen[i], true, i + 1 == chosen.size() ? *files : std::vector<ModFile>{}, {}});
    }
    else
    {
      for (const auto& part : json::Array(json::Get(r, "parts")))
      {
        auto files = FilesOf(json::Get(part, "files"), form);
        std::vector<std::string> same;
        bool bad = false;
        for (const auto& d : json::Array(json::Get(part, "same")))
        {
          const auto s = json::String(d);
          const auto safe = s ? ModArchive::Safe(*s) : std::nullopt;
          bad = bad || !safe;
          same.push_back(safe.value_or(""));
        }
        if (!files || bad)
          return std::nullopt;
        ModPart p;
        p.path = json::String(json::Get(part, "path")).value_or("");
        p.on = json::Bool(json::Get(part, "on"));
        p.files = std::move(*files);
        p.same = std::move(same);
        m.parts.push_back(std::move(p));
      }
    }
    for (const auto& [why, count] : json::Object(json::Get(r, "dropped")))
      m.dropped[why] = json::Int32(count);
    if (const auto* p = json::Find(r, "picture"))
      if (json::String(*p) == std::optional<std::string>(ModManifest::PictureFile))
        m.picture = ModManifest::PictureFile;
    auto texts = TextsOf(r, form);
    if (!texts)
      return std::nullopt;
    m.texts = std::move(*texts);
    m.id = json::String(json::Get(r, "id")).value_or("");
    m.name = json::String(json::Get(r, "name")).value_or("Mod");
    m.source = json::String(json::Get(r, "source")).value_or("");
    m.source_sha256 = json::String(json::Get(r, "sourceSha256")).value_or("");
    m.imported = json::String(json::Get(r, "imported")).value_or("");
    const auto ticks = detail::TicksOf(m.imported);
    if (!ticks)
      return std::nullopt;
    m.imported_ticks = *ticks;
    if (form != 1)
      std::stable_sort(m.parts.begin(), m.parts.end(),
                       [](const ModPart& a, const ModPart& b) { return ExplorerOrder::PathsLess(a.path, b.path); });
    return m;
  }
  catch (const json::Fail&)
  {
    return std::nullopt;
  }
}

bool ModLibrary::IsSha256(std::string_view s)
{
  return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}
}  // namespace mods
