// A host's own mode file (host_mode_file.h): Launcher.Core HostModeFile's Read and Of over port/native/fzmode.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "host_mode_file.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <system_error>

#include "fzmode.h"

namespace fzgx::net
{
namespace rules
{
namespace
{
namespace fs = std::filesystem;

constexpr const char* kTooLong = "That file is too big for a mode.";   // HostModeFile.TooLong

struct Free
{
  void operator()(fzmode_result* r) const { fzmode_free(r); }
};

// ModeTerms.Rules()'s JSON ({"laps":3,"cpu-fill":1,...}: names of lower-case words between dashes, whole numbers)
lobby::Map RulesOf(const char* json)
{
  lobby::Map out;
  const std::string s = json ? json : "";
  std::size_t at = 0;
  while ((at = s.find('"', at)) != std::string::npos)
  {
    const std::size_t end = s.find('"', at + 1);
    if (end == std::string::npos)
      break;
    const std::string key = s.substr(at + 1, end - at - 1);
    const std::size_t colon = s.find(':', end);
    if (colon == std::string::npos)
      break;
    out.emplace_back(key, static_cast<int>(std::strtol(s.c_str() + colon + 1, nullptr, 10)));
    at = colon + 1;
  }
  return out;
}

std::optional<std::vector<std::int32_t>> List(int n, const std::int32_t* got)
{
  if (n < 0)
    return std::nullopt;
  return std::vector<std::int32_t>(got, got + n);
}
}  // namespace

std::string FileNameOf(const std::string& path)
{
  const std::size_t cut = path.find_last_of("/\\");
  return cut == std::string::npos ? path : path.substr(cut + 1);
}

ModeFileRead ModeFileOf(const std::string& text)
{
  ModeFileRead out;
  // (compiled first, as cheap as it is for a text this long at most (Read's size check, or a script's): the text as C#
  // reads it is the compiler's, and its length in UTF-16 units is C#'s text.Length; too long is said before an error)
  std::unique_ptr<fzmode_result, Free> r(fzmode_compile(text.data(), text.size(), nullptr, nullptr));
  if (!r)
  {
    out.problem = "Not a mode: internal error: OutOfMemoryException: out of memory";
    return out;
  }
  std::size_t units = 0;
  const std::string read = fzmode_source(r.get(), &units);
  if (units > static_cast<std::size_t>(kMostModeFile))
  {
    out.problem = kTooLong;
    return out;
  }
  // (C# also refuses a text whose JSON is over HostPackFile.MostSentBytes, 2 * 256 KiB: a text of MostModeFile units
  // is 6 bytes a unit at most as JSON (\uXXXX), 393,218 bytes with its quotes, so that check never refuses one here)
  if (!fzmode_ok(r.get()))
  {
    out.problem = std::string("Not a mode: ") + (fzmode_error_count(r.get()) ? fzmode_error(r.get(), 0, nullptr, nullptr) : "");
    return out;
  }
  fzmode_result* m = r.get();
  HostModeFile f;
  f.name = fzmode_name(m), f.badge = fzmode_badge(m), f.about = fzmode_about(m), f.text = read, f.hash = fzmode_hash(m);
  for (std::size_t i = 0; i < fzmode_param_count(m); ++i)
  {
    fzmode_param_info p{};
    if (!fzmode_param(m, i, &p))
      continue;
    ModeParam q;
    q.name = p.name, q.label = p.label, q.kind = static_cast<lobby::ModeParamKind>(p.kind);
    q.type = static_cast<lobby::ModeType>(fzmode_param_type(m, i));
    q.least = p.least, q.most = p.most, q.step = p.step, q.default_ = p.value_default;
    for (int c = 0; c < p.choices; ++c)
      if (const char* w = fzmode_param_choice(m, i, c))
        q.choices.push_back(w);
    if (p.top != p.most)   // (ModeParam.Top: the most itself unless the parameter has an `or` word)
      q.or_ = p.or_word;
    q.unit = p.unit;
    const char* rule = fzmode_param_rule(m, i);
    q.rule = rule ? rule : "";
    f.params.push_back(std::move(q));
  }
  ModeFileTerms& t = f.terms;
  if (const int pack = fzmode_terms_pack_param(m); pack >= 0)
    t.packParam = pack;
  t.rules = RulesOf(fzmode_terms_rules_json(m, nullptr, -1));
  std::int32_t least = 0, most = 0;
  if (fzmode_terms_racers(m, nullptr, -1, &least, &most))
    t.racers = std::make_pair(least, most);
  std::int32_t got[64];
  t.courses = List(fzmode_terms_course_list(m, nullptr, -1, got, 64), got);
  int customsOff = 0;
  t.machines = List(fzmode_terms_machines(m, nullptr, -1, got, 64, &customsOff), got);
  t.customsOff = customsOff != 0;
  out.file = std::move(f);
  return out;
}

ModeFileRead ReadModeFile(const std::string& path)
{
  ModeFileRead out;
  std::error_code e;
  const fs::path p = fs::u8path(path);
  const auto size = fs::file_size(p, e);
  if (e || !fs::is_regular_file(p, e))
  {
    out.problem = "That file can't be read.";
    return out;
  }
  // (a character is four bytes at most: a longer file is too long, and is not read to find that out)
  if (size > static_cast<std::uintmax_t>(kMostModeFile) * 4)
  {
    out.problem = kTooLong;
    return out;
  }
  std::ifstream in(p, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (!in && !in.eof())
  {
    out.problem = "That file can't be read.";
    return out;
  }
  out = ModeFileOf(text);
  if (out.file)
    out.file->file = FileNameOf(path);
  return out;
}
}  // namespace rules
}  // namespace fzgx::net
