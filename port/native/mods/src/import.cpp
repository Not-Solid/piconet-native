// import.cpp: mods/import.h (ModImport.cs, ModSurvey, ModRoot).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "mods/import.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <unordered_map>
#include <unordered_set>

#include "disc_sha256.h"
#include "fs.h"
#include "text.h"

namespace fs = std::filesystem;

namespace mods
{
namespace detail
{
std::string NowText();
std::optional<std::int64_t> TicksOf(const std::string& s);
}  // namespace detail

namespace
{
using U16 = std::u16string;

const char* const ExtraKinds[] = {
    ".png", ".jpg", ".jpeg", ".gif", ".webp", ".psd", ".txt", ".md", ".rtf", ".pdf", ".htm", ".html", ".url", ".ini", ".gci", ".raw",
    ".sav", ".gct", ".exe", ".bat", ".cmd", ".ps1", ".dll", ".py", ".hdr", ".ips", ".xdelta", ".ppf", ".zip", ".7z", ".rar",
};

std::vector<std::string> Split(const std::string& s, bool remove_empty = false)
{
  std::vector<std::string> parts;
  std::size_t at = 0;
  while (true)
  {
    const std::size_t end = s.find('/', at);
    std::string piece = s.substr(at, end == std::string::npos ? std::string::npos : end - at);
    if (!remove_empty || !piece.empty())
      parts.push_back(std::move(piece));
    if (end == std::string::npos)
      return parts;
    at = end + 1;
  }
}

std::string Join(const std::vector<std::string>& parts, std::size_t from, std::size_t to)
{
  std::string out;
  for (std::size_t i = from; i < to && i < parts.size(); ++i)
    out += (i > from ? "/" : "") + parts[i];
  return out;
}

// A set of names under OrdinalIgnoreCase
struct NameSet
{
  std::unordered_set<std::string> folded;
  void Add(const std::string& s) { folded.insert(text::Folded(s)); }
  bool Contains(const std::string& s) const { return folded.count(text::Folded(s)) != 0; }
};

// The top folders and files of the disc's files/; the Japanese disc's bmp too, for finding a mod's folders only.
NameSet DiscTop(const DiscFiles& disc)
{
  NameSet top;
  for (const auto& p : disc.Paths())
    top.Add(p.substr(0, p.find('/')));
  top.Add("bmp");
  return top;
}

struct At
{
  std::string root, inside;
};

// The part an entry of the mod is in and its path from there: the folder above its first disc folder (a folder of
// the disc's files/ with something below it) or disc file (the entry itself); nothing: none.
std::optional<At> PartOf(const std::string& entry, const NameSet& top, const DiscFiles& disc)
{
  const auto parts = Split(entry);
  for (std::size_t i = 0; i < parts.size(); ++i)
    if (top.Contains(parts[i]) && (i + 1 < parts.size() || disc.Contains(parts[i])))
      return At{Join(parts, 0, i), Join(parts, i, parts.size())};
  return std::nullopt;
}

bool IsText(const std::string& path)
{
  return text::EndsWithIgnoreCase(path, ".txt") || text::EndsWithIgnoreCase(path, ".md");
}

// The mod's own picture: a PNG outside its game folders, one named "preview" first, else the largest at its top,
// else the largest one folder down outside a part (as the launcher's test reads it).
std::optional<std::string> Picture(const std::vector<ModEntry>& entries, const std::vector<std::string>& roots)
{
  std::vector<const ModEntry*> pngs;
  for (const auto& e : entries)
    if (text::EndsWithIgnoreCase(e.path, ".png") && e.size > 0 && e.size <= (std::int64_t{8} << 20))
      pngs.push_back(&e);
  for (const ModEntry* e : pngs)
    if (text::ContainsIgnoreCase(e->path, "preview"))
      return e->path;
  auto largest = [](std::vector<const ModEntry*> list) -> std::optional<std::string> {
    std::stable_sort(list.begin(), list.end(), [](const ModEntry* a, const ModEntry* b) { return a->size > b->size; });
    return list.empty() ? std::nullopt : std::optional<std::string>(list.front()->path);
  };
  std::vector<const ModEntry*> top, below;
  for (const ModEntry* e : pngs)
  {
    const auto slashes = std::count(e->path.begin(), e->path.end(), '/');
    if (slashes == 0)
      top.push_back(e);
    else if (slashes == 1 && std::any_of(roots.begin(), roots.end(), [&](const std::string& r) {
               return r.empty() || !text::StartsWithIgnoreCase(e->path, r + "/");
             }))
      below.push_back(e);
  }
  if (auto p = largest(top))
    return p;
  return largest(below);
}

// \b(JP|JPN|PAL|EU)\b
bool NamesRegion(const U16& p)
{
  static const U16 words[] = {u"JP", u"JPN", u"PAL", u"EU"};
  for (std::size_t at = 0; at < p.size(); ++at)
  {
    if (at > 0 && text::IsWord(p[at - 1]))
      continue;
    for (const U16& w : words)
      if (p.compare(at, w.size(), w) == 0 && (at + w.size() == p.size() || !text::IsWord(p[at + w.size()])))
        return true;
  }
  return false;
}

// ^(?:step\s*)?(\d+)([a-z])\b, any case: the number and the letter (upper case)
struct Variant
{
  U16 number;
  char16_t letter = 0;
};
std::optional<Variant> VariantOf(const U16& s)
{
  auto from = [&](std::size_t at) -> std::optional<Variant> {
    const std::size_t start = at;
    while (at < s.size() && text::IsAsciiDigit(s[at]))
      ++at;
    if (at == start || at >= s.size())
      return std::nullopt;
    const char16_t l = text::Lower(s[at]);
    if (l < u'a' || l > u'z')
      return std::nullopt;
    if (at + 1 < s.size() && text::IsWord(s[at + 1]))
      return std::nullopt;
    return Variant{s.substr(start, at - start), static_cast<char16_t>(l - 32)};
  };
  if (s.size() >= 4 && text::Lower(U16(s.substr(0, 4))) == u"step")
  {
    std::size_t at = 4;
    while (at < s.size() && text::IsWhite(s[at]))
      ++at;
    if (auto v = from(at))
      return v;
  }
  return from(0);
}

// The SHA-256 of the mod's file; of a folder, of its files' paths and sizes.
bool SourceHash(const std::string& source, std::string* out, std::string* why)
{
  std::error_code ec;
  if (fs::is_directory(fsx::Path(source), ec))
  {
    const auto listing = ModArchive::List(source);
    if (!listing.entries)
    {
      *why = listing.refusal;
      return false;
    }
    std::string text;
    for (std::size_t i = 0; i < listing.entries->size(); ++i)
      text += (i ? "\n" : "") + (*listing.entries)[i].path + "\t" + std::to_string((*listing.entries)[i].size);
    *out = text::Sha256Hex(text.data(), text.size());
    return !out->empty();
  }
  std::ifstream in(fsx::Path(source), std::ios::binary);
  if (!in)
  {
    *why = "Could not open the mod's file.";
    return false;
  }
  disc_sha256 h;
  disc_sha256_begin(&h);
  std::vector<char> buffer(1 << 20);
  while (in)
  {
    in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    if (in.gcount() > 0)
      disc_sha256_add(&h, buffer.data(), static_cast<std::size_t>(in.gcount()));
  }
  if (in.bad())
  {
    *why = "Could not read the mod's file.";
    return false;
  }
  std::uint8_t digest[32];
  if (disc_sha256_end(&h, digest) != 0)
  {
    *why = "The SHA-256 failed.";
    return false;
  }
  *out = text::Hex(digest, 32);
  return true;
}

// Path.GetFileName(Path.TrimEndingDirectorySeparator(source)), in UTF-8
std::string FileNameOf(const std::string& source)
{
  std::string s = source;
#ifdef _WIN32
  const bool root = s.size() <= 3 && s.size() >= 2 && s[1] == ':';
  if (s.size() > 1 && !root && (s.back() == '/' || s.back() == '\\'))
    s.pop_back();
#else
  if (s.size() > 1 && s.back() == '/')
    s.pop_back();
#endif
  return fsx::Utf8(fsx::Path(s).filename());
}

std::string StemOf(const std::string& source)
{
  return fsx::Utf8(fsx::Path(source).stem());
}

void TryDelete(const fs::path& folder)
{
  std::error_code ec;
  fs::remove_all(folder, ec);  // (left, when it cannot be, for the next import of the same mod, which clears it first)
}
}  // namespace

// ---- DiscFiles ----

DiscFiles::DiscFiles(const std::vector<std::string>& paths) : paths_(paths)
{
  for (const auto& p : paths)
    by_folded_[text::Folded(p)] = p;
}

const std::string* DiscFiles::Spelling(std::string_view path) const
{
  const auto it = by_folded_.find(text::Folded(path));
  return it == by_folded_.end() ? nullptr : &it->second;
}

// ---- ModSurvey ----

ModTree ModSurvey::Tree() const
{
  std::vector<std::string> parts;
  for (const auto& r : roots)
    parts.push_back(r.path);
  return ModTree::Of(name, parts, texts);
}

std::set<std::string> ModSurvey::OnByDefault() const
{
  std::set<std::string> on;
  for (const auto& r : roots)
    if (r.on_by_default)
      on.insert(r.path);
  return on;
}

// ---- ModImport ----

ModImport::Surveyed ModImport::Survey(const std::string& source, const DiscFiles& disc)
{
  auto listing = ModArchive::List(source);
  if (!listing.entries)
    return {std::nullopt, listing.refusal};
  return Survey(source, *listing.entries, disc);
}

ModImport::Surveyed ModImport::Survey(const std::string& source, const std::vector<ModEntry>& entries, const DiscFiles& disc)
{
  const NameSet top = DiscTop(disc);
  // the roots in OrdinalIgnoreCase order, each by its first spelling
  std::vector<std::pair<std::string, int>> roots;
  std::unordered_map<std::string, std::size_t> index;
  for (const auto& entry : entries)
    if (const auto at = PartOf(entry.path, top, disc))
    {
      const auto [it, added] = index.emplace(text::Folded(at->root), roots.size());
      if (added)
        roots.emplace_back(at->root, 0);
      ++roots[it->second].second;
    }
  if (roots.empty())
    return {std::nullopt, "No game files"};
  std::stable_sort(roots.begin(), roots.end(), [](const auto& a, const auto& b) {
    return text::CompareIgnoreCase(text::Utf16(a.first), text::Utf16(b.first)) < 0;
  });
  std::vector<ModRoot> list;
  for (const auto& [path, files] : roots)
    list.push_back({path, files, false});
  const auto defaults = Defaults(list);
  for (auto& r : list)
    r.on_by_default = defaults.count(r.path) != 0;
  // the mod's name: its one top folder's where it has one (an archive's own name is often a download's), else the
  // file's or folder's
  std::vector<std::string> tops;
  NameSet seen;
  bool all_in_folders = true;
  for (const auto& e : entries)
  {
    const auto parts = Split(e.path);
    all_in_folders = all_in_folders && e.path.find('/') != std::string::npos;
    if (parts.size() > 1 && !seen.Contains(parts[0]))
    {
      seen.Add(parts[0]);
      tops.push_back(parts[0]);
    }
  }
  std::error_code ec;
  const std::string name = tops.size() == 1 && all_in_folders && !top.Contains(tops[0]) ? tops[0]
                           : fs::is_directory(fsx::Path(source), ec)               ? FileNameOf(source)
                                                                                   : StemOf(source);
  // the author's text files: a .txt or .md that is no file of the disc's in a part, small, at most so many
  std::vector<std::string> texts;
  for (const auto& e : entries)
  {
    if (texts.size() >= static_cast<std::size_t>(MostTexts))
      break;
    if (!IsText(e.path) || e.size > MostText)
      continue;
    const auto at = PartOf(e.path, top, disc);
    if (at && disc.Contains(at->inside))
      continue;
    texts.push_back(e.path);
  }
  std::vector<std::string> root_paths;
  for (const auto& r : roots)
    root_paths.push_back(r.first);
  ModSurvey survey{source, NameOf(name), std::move(list), Picture(entries, root_paths), entries, std::move(texts)};
  return {std::move(survey), {}};
}

std::optional<std::string> ModImport::ReadText(const ModSurvey& survey, const std::string& path)
{
  if (std::find(survey.texts.begin(), survey.texts.end(), path) == survey.texts.end())
    return std::nullopt;
  std::optional<Bytes> found;
  if (!ModArchive::Each(
          survey.source, [&](const std::string& p) { return p == path && !found; },
          [&](const std::string&, Bytes&& bytes) { found = std::move(bytes); }, {}))
    return std::nullopt;
  return found ? std::optional<std::string>(ModText::Decode(*found)) : std::nullopt;
}

std::string ModImport::NameOf(const std::string& file)
{
  U16 s = text::Utf16(file);
  std::replace(s.begin(), s.end(), u'_', u' ');
  // \s+(complete|all versions)\s*$, any case, taken away
  {
    std::size_t end = s.size();
    while (end > 0 && text::IsWhite(s[end - 1]))
      --end;
    const U16 lower = text::Lower(U16(s.substr(0, end)));
    for (const U16& word : {U16(u"complete"), U16(u"all versions")})
      if (lower.size() >= word.size() && lower.compare(lower.size() - word.size(), word.size(), word) == 0)
      {
        std::size_t start = lower.size() - word.size(), white = start;
        while (white > 0 && text::IsWhite(s[white - 1]))
          --white;
        if (white < start)
        {
          s.erase(white);
          break;
        }
      }
  }
  U16 name = text::Trim(s);
  if (std::none_of(name.begin(), name.end(), [](char16_t c) { return text::IsUpper(c); }))
  {
    U16 words;
    std::size_t at = 0;
    while (at < name.size())
    {
      std::size_t end = name.find(u' ', at);
      if (end == U16::npos)
        end = name.size();
      if (end > at)
      {
        if (!words.empty())
          words.push_back(u' ');
        words.push_back(text::Upper(name[at]));
        words += name.substr(at + 1, end - at - 1);
      }
      at = end + 1;
    }
    name = words;
  }
  if (name.empty())
    return "Mod";
  return text::Utf8(name.size() > 60 ? name.substr(0, 60) : name);
}

std::set<std::string> ModImport::Defaults(const std::vector<ModRoot>& roots)
{
  std::set<std::string> on;
  std::vector<std::vector<std::string>> split;
  for (const auto& r : roots)
    split.push_back(Split(r.path, true));
  for (std::size_t r = 0; r < roots.size(); ++r)
  {
    const auto& parts = split[r];
    bool skip = std::any_of(parts.begin(), parts.end(), [](const std::string& p) {
      return text::ContainsIgnoreCase(p, "optional") || text::ContainsIgnoreCase(p, "japan") || NamesRegion(text::Utf16(p));
    });
    // a lettered alternative other than the first of its siblings
    for (std::size_t i = 0; i < parts.size() && !skip; ++i)
    {
      const auto m = VariantOf(text::Utf16(parts[i]));
      if (!m || m->letter == u'A')
        continue;
      const std::string parent = Join(parts, 0, i);
      for (const auto& o : split)
      {
        if (o.size() <= i || !text::EqualsIgnoreCase(Join(o, 0, i), parent))
          continue;
        const auto v = VariantOf(text::Utf16(o[i]));
        if (v && v->number == m->number && v->letter < m->letter)
          skip = true;
      }
    }
    if (!skip)
      on.insert(roots[r].path);
  }
  return on;
}

std::optional<std::string> ModImport::LeftOut(const std::string& disc_path)
{
  const std::string first = disc_path.substr(0, disc_path.find('/'));
  if (text::EqualsIgnoreCase(first, "bmp"))
    return "region";
  if (first.rfind("&&", 0) == 0)
    return "extra";
  for (const char* kind : ExtraKinds)
    if (text::EndsWithIgnoreCase(disc_path, kind))
      return "extra";
  return std::nullopt;
}

std::string ModImport::Id(const std::string& source)
{
  const std::string key = text::LowerInvariant(FileNameOf(source)) + "\nparts";
  return text::Sha256Hex(key.data(), key.size()).substr(0, 12);
}

ModImport::Imported ModImport::Import(const ModSurvey& survey, const std::set<std::string>& on, const Disc& disc,
                                      const DiscFiles& files, const std::string& mods_folder,
                                      const std::function<void(ModProgress)>& progress, const Cancelled& cancelled)
{
  const NameSet top = DiscTop(files);
  // the part and disc path of each entry that is in a part
  std::unordered_map<std::string, At> plan;
  for (const auto& entry : survey.entries)
    if (const auto at = PartOf(entry.path, top, files))
    {
      const std::string* spelt = files.Spelling(at->inside);
      plan[entry.path] = At{at->root, spelt ? *spelt : at->inside};
    }
  const std::string id = Id(survey.source);
  const fs::path part = fsx::Path(mods_folder) / fsx::Path8(id + ".part");
  const fs::path store = part / ModManifest::StoreFolder;
  // each part's files by disc path (any case; a later entry of the same path in one part over an earlier one), and
  // the disc paths of its files that are the disc's own
  struct Into
  {
    std::map<std::string, ModFile> files;  // by the folded disc path
    std::set<std::string> same;
  };
  std::map<std::string, Into> parts;
  for (const auto& r : survey.roots)
    parts[r.path];
  std::map<std::pair<std::string, std::string>, std::optional<ModFile>> known;  // a file's word, once a disc path and content
  std::map<std::string, int> dropped;
  int done = 0;
  std::optional<std::string> picture;
  std::vector<ModText> kept;
  std::string failed;  // why the import broke inside a file's work (the C#'s exception)
  const std::set<std::string> texts(survey.texts.begin(), survey.texts.end());

  auto fail = [&](const std::string& why) {
    TryDelete(part);
    return Imported{std::nullopt, "Not imported: " + why, false};
  };
  std::error_code ec;
  fs::remove_all(part, ec);
  if (ec)
    return fail(ec.message());
  fs::create_directories(store, ec);
  if (ec)
    return fail(ec.message());

  auto write = [&](const fs::path& to, const Bytes& bytes) {
    std::string why;
    if (!fsx::WriteAll(to, bytes.data(), bytes.size(), &why))
      throw std::runtime_error(why);
  };
  auto take_one = [&](const std::string& path, const Bytes& bytes) {
    if (texts.count(path) && bytes.size() <= static_cast<std::size_t>(MostText))
    {
      // one of the mod's text files kept in the store as it came
      const std::string sha = text::Sha256Hex(bytes.data(), bytes.size());
      const fs::path to = store / sha;
      if (!fs::exists(to, ec))
        write(to, bytes);
      kept.push_back({path, static_cast<std::int64_t>(bytes.size()), sha});
    }
    if (survey.picture && path == *survey.picture && !picture)
    {
      write(part / ModManifest::PictureFile, bytes);
      picture = ModManifest::PictureFile;
    }
    const auto at = plan.find(path);
    if (at == plan.end())
      return;
    const auto into = parts.find(at->second.root);
    if (into == parts.end())
      return;
    const std::string& disc_path = at->second.inside;
    if (progress)
      progress({++done, static_cast<int>(plan.size())});
    // a file of a kind that is no game file is one where the disc has it (the movies' subtitles: .txt)
    if (const auto why = LeftOut(disc_path); why && !(*why == "extra" && files.Contains(disc_path)))
    {
      ++dropped[*why];
      return;
    }
    const std::string sha = text::Sha256Hex(bytes.data(), bytes.size());
    auto cached = known.find({disc_path, sha});
    if (cached == known.end())
    {
      // one file of a part, classed and checked, its bytes kept in the store (once) unless it is code; nothing: it is
      // the disc's own
      std::optional<ModFile> file;
      const ModFileClass kind = ModGuard::Classify(disc_path);
      std::optional<Bytes> vanilla;
      if (const std::string* spelt = files.Spelling(disc_path))
      {
        vanilla = disc.Read(*spelt);
        if (!vanilla)
          throw std::runtime_error("the disc's " + disc_path + " cannot be read.");
      }
      if (!(vanilla && ModGuard::Same(bytes, *vanilla)))
      {
        const ModVerdict verdict = ModGuard::Check(disc_path, bytes, vanilla ? &*vanilla : nullptr);
        const fs::path to = store / sha;
        if (kind != ModFileClass::Code && !fs::exists(to, ec))
          write(to, bytes);
        file = ModFile{disc_path, kind, verdict.online, verdict.why, !vanilla, static_cast<std::int64_t>(bytes.size()), sha};
      }
      cached = known.emplace(std::make_pair(disc_path, sha), std::move(file)).first;
    }
    const std::string key = text::Folded(disc_path);
    into->second.files.erase(key);
    into->second.same.erase(disc_path);
    if (!cached->second)
    {
      ++dropped["identical"];
      into->second.same.insert(disc_path);
    }
    else
      into->second.files[key] = *cached->second;
  };

  bool stopped = false;
  std::string why;
  const bool read = ModArchive::Each(
      survey.source,
      [&](const std::string& p) {
        return failed.empty() && (plan.count(p) || (survey.picture && p == *survey.picture) || texts.count(p));
      },
      [&](const std::string& path, Bytes&& bytes) {
        if (!failed.empty())
          return;
        try
        {
          take_one(path, bytes);
        }
        catch (const std::exception& e)
        {
          failed = e.what();
        }
      },
      [&] { return !failed.empty() || (cancelled && cancelled()); }, &stopped, &why);
  if (!failed.empty())
    return fail(failed);
  if (stopped)
  {
    TryDelete(part);
    return {std::nullopt, {}, true};
  }
  if (!read)
    return fail(why);
  if (std::all_of(parts.begin(), parts.end(), [](const auto& p) { return p.second.files.empty(); }))
  {
    TryDelete(part);
    return {std::nullopt, "Every file is the disc's own", false};
  }
  // the parts in the survey's order, then Explorer's
  std::vector<ModPart> list;
  for (const auto& r : survey.roots)
  {
    const Into& into = parts[r.path];
    ModPart p{r.path, on.count(r.path) != 0, {}, {into.same.begin(), into.same.end()}};
    for (const auto& [key, file] : into.files)
      p.files.push_back(file);
    std::stable_sort(p.files.begin(), p.files.end(), [](const ModFile& a, const ModFile& b) {
      return text::CompareOrdinal(text::Utf16(a.disc), text::Utf16(b.disc)) < 0;
    });
    std::stable_sort(p.same.begin(), p.same.end(), [](const std::string& a, const std::string& b) {
      return text::CompareOrdinal(text::Utf16(a), text::Utf16(b)) < 0;
    });
    list.push_back(std::move(p));
  }
  std::stable_sort(list.begin(), list.end(), [](const ModPart& a, const ModPart& b) { return ExplorerOrder::PathsLess(a.path, b.path); });
  ModManifest manifest;
  manifest.id = id;
  manifest.name = survey.name;
  manifest.source = FileNameOf(survey.source);
  if (!SourceHash(survey.source, &manifest.source_sha256, &why))
    return fail(why);
  manifest.imported = detail::NowText();
  manifest.imported_ticks = detail::TicksOf(manifest.imported).value_or(0);
  manifest.parts = std::move(list);
  manifest.dropped = std::move(dropped);
  manifest.picture = picture;
  manifest.texts = std::move(kept);
  std::stable_sort(manifest.texts.begin(), manifest.texts.end(),
                   [](const ModText& a, const ModText& b) { return ExplorerOrder::PathsLess(a.path, b.path); });
  if (!ModLibrary::WriteManifest(part.string(), manifest, &why))
    return fail(why);
  // The new one complete in ID.part; the old one (the same mod imported before) renamed aside to ID.old, the new one
  // renamed in, then the old one removed. Any failure before the new one is in puts the old one back: an import never
  // leaves neither (until modeloss-1 the old folder was removed first, and a failure after it lost both). ID.old is
  // never listed (its manifest's id is not its name: ModLibrary::Read); one left by an import cut short between the
  // renames is put back here, one left by a removal that failed is removed here.
  const fs::path final_folder = fsx::Path(mods_folder) / fsx::Path8(id);
  const fs::path aside = fsx::Path(mods_folder) / fsx::Path8(id + ".old");
  if (fs::exists(aside, ec))
  {
    if (!fs::exists(final_folder, ec))
      fs::rename(aside, final_folder, ec);
    else
      fs::remove_all(aside, ec);
    if (ec)
      return fail(ec.message());
  }
  const bool had = fs::exists(final_folder, ec);
  if (had)
  {
    fs::rename(final_folder, aside, ec);
    if (ec)
      return fail(ec.message());
  }
  fs::rename(part, final_folder, ec);
  if (ec)
  {
    const std::string why_in = ec.message();
    if (had)
      fs::rename(aside, final_folder, ec);  // (the old one back as it was)
    return fail(why_in);
  }
  if (had)
    fs::remove_all(aside, ec);  // (a failure leaves it aside, never listed: removed at this mod's next import)
  return {std::move(manifest), {}, false};
}
}  // namespace mods
