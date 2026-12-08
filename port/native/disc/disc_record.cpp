// disc_record.cpp: prepared.json read (disc_record.h), with the JSON reader the core already uses (picojson).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "disc_record.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "picojson.h"

#include "../app/app_json.h"

namespace
{
char* Dup(const std::string& s)
{
  char* d = static_cast<char*>(std::malloc(s.size() + 1));
  std::memcpy(d, s.c_str(), s.size() + 1);
  return d;
}

const picojson::value* Get(const picojson::object& o, const char* key)
{
  const auto it = o.find(key);
  return it == o.end() ? nullptr : &it->second;
}

bool Text(const picojson::object& o, const char* key, std::string& out)
{
  const picojson::value* v = Get(o, key);
  if (!v || !v->is<std::string>())
    return false;
  out = v->get<std::string>();
  return true;
}

// GetInt32 / GetInt64: a whole number in range
bool Whole(const picojson::object& o, const char* key, double lo, double hi, double& out)
{
  const picojson::value* v = Get(o, key);
  if (!v || !v->is<double>())
    return false;
  out = v->get<double>();
  return std::floor(out) == out && out >= lo && out <= hi;
}

// DiscPins.Hex: a 32-bit word from its hex digits (AllowHexSpecifier: hex digits only, at most 8 after leading zeros)
bool Hex(const std::string& s, std::uint32_t& out)
{
  if (s.empty())
    return false;
  std::uint64_t v = 0;
  for (const char c : s)
  {
    const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (d < 0)
      return false;
    v = v * 16 + static_cast<std::uint64_t>(d);
    if (v > 0xFFFFFFFFull)
      return false;
  }
  out = static_cast<std::uint32_t>(v);
  return true;
}

void Copy(char* to, std::size_t size, const std::string& s) { std::snprintf(to, size, "%s", s.c_str()); }
}  // namespace

extern "C" int disc_record_read(const char* path, disc_record* r, char* why)
{
  std::memset(r, 0, sizeof *r);
  FILE* f = disc_fopen(path, "rb");
  if (!f)
  {
    std::snprintf(why, DISC_WHY, "%s cannot be opened.", path);
    return -1;
  }
  std::string text;
  char piece[65536];
  std::size_t n;
  while ((n = std::fread(piece, 1, sizeof piece, f)) > 0 && text.size() <= DISC_RECORD_LARGEST)
    text.append(piece, n);
  std::fclose(f);
  if (text.size() > DISC_RECORD_LARGEST)
  {
    std::snprintf(why, DISC_WHY, "%s is longer than any record.", path);
    return -1;
  }
  picojson::value doc;
  // (a file of the player's folder: nested too deep or a number too large ends picojson's reader: checked first)
  const std::string error = app_json::Parseable(text) ? picojson::parse(doc, text) : std::string("not one JSON value");
  if (!error.empty() || !doc.is<picojson::object>())
  {
    std::snprintf(why, DISC_WHY, "%s is not JSON: %s", path, error.c_str());
    return -1;
  }
  const picojson::object& o = doc.get<picojson::object>();
  double format = 0, disc = 0, revision = 0, files = 0, bytes = 0, files_bytes = 0, source_bytes = 0;
  std::string game, content, folder, files_sha, prepared, source;
  const picojson::value* source_v = Get(o, "source");
  const picojson::value* words_v = Get(o, "words");
  const picojson::value* checked_v = Get(o, "checked");
  bool ok = Whole(o, "format", -2147483648.0, 2147483647.0, format) && Text(o, "game", game) &&
            Whole(o, "disc", -2147483648.0, 2147483647.0, disc) && Whole(o, "revision", -2147483648.0, 2147483647.0, revision) &&
            Text(o, "content_sha256", content) && Whole(o, "files", -2147483648.0, 2147483647.0, files) &&
            Whole(o, "bytes", -9.2e18, 9.2e18, bytes) && words_v && words_v->is<picojson::array>() && checked_v &&
            checked_v->is<picojson::object>() && source_v && source_v->is<picojson::object>() && Text(o, "prepared", prepared);
  if (ok)
  {
    const picojson::object& so = source_v->get<picojson::object>();
    const picojson::value* sp = Get(so, "path");
    ok = sp && (sp->is<std::string>() || sp->is<picojson::null>()) && Whole(so, "bytes", -9.2e18, 9.2e18, source_bytes);
    if (ok && sp->is<std::string>())
      source = sp->get<std::string>();
  }
  Text(o, "folder_sha256", folder);
  Text(o, "files_sha256", files_sha);
  if (Get(o, "files_bytes"))
    ok = ok && Whole(o, "files_bytes", -9.2e18, 9.2e18, files_bytes);
  if (!ok)
  {
    std::snprintf(why, DISC_WHY, "%s is not a record of a prepared game.", path);
    return -1;
  }
  r->format = static_cast<int>(format);
  Copy(r->game, sizeof r->game, game);
  r->disc = static_cast<int>(disc);
  r->revision = static_cast<int>(revision);
  Copy(r->content_sha256, sizeof r->content_sha256, content);
  Copy(r->folder_sha256, sizeof r->folder_sha256, folder);
  Copy(r->files_sha256, sizeof r->files_sha256, files_sha);
  r->files = static_cast<int>(files);
  r->bytes = static_cast<std::int64_t>(bytes);
  r->files_bytes = static_cast<std::int64_t>(files_bytes);
  Copy(r->source, sizeof r->source, source);
  r->source_bytes = static_cast<std::int64_t>(source_bytes);

  const picojson::array& words = words_v->get<picojson::array>();
  r->words = static_cast<disc_word*>(std::calloc(words.size() + 1, sizeof *r->words));
  for (const picojson::value& wv : words)
  {
    std::string file, original, written, what, address;
    double offset = 0;
    std::uint32_t o32 = 0, n32 = 0, a32 = 0;
    const bool word = wv.is<picojson::object>() && Text(wv.get<picojson::object>(), "file", file) &&
                      Whole(wv.get<picojson::object>(), "offset", -2147483648.0, 2147483647.0, offset) &&
                      Text(wv.get<picojson::object>(), "original", original) && Text(wv.get<picojson::object>(), "new", written) &&
                      Hex(original, o32) && Hex(written, n32);
    if (!word)
    {
      disc_record_free(r);
      std::snprintf(why, DISC_WHY, "%s has a word that is not one.", path);
      return -1;
    }
    Text(wv.get<picojson::object>(), "what", what);
    const bool has_address = Text(wv.get<picojson::object>(), "address", address);
    if (has_address && !Hex(address, a32))
    {
      disc_record_free(r);
      std::snprintf(why, DISC_WHY, "%s has a word whose address is not one.", path);
      return -1;
    }
    disc_word& w = r->words[r->nwords++];
    w.file = Dup(file);
    w.what = Dup(what);
    w.offset = static_cast<std::int32_t>(offset);
    w.original = o32;
    w.written = n32;
    w.address = a32;
    w.has_address = has_address;
  }
  // ends: optional; an object of whole numbers (Record.Read takes it only so)
  const picojson::value* ends_v = Get(o, "ends");
  if (ends_v && ends_v->is<picojson::object>())
  {
    const picojson::object& ends = ends_v->get<picojson::object>();
    r->ends = static_cast<disc_record_end*>(std::calloc(ends.size() + 1, sizeof *r->ends));
    for (const auto& [name, value] : ends)   // picojson's object is a std::map: by name, ordinal
    {
      double end = 0;
      picojson::object one{{"v", value}};
      if (!Whole(one, "v", -9.2e18, 9.2e18, end))
      {
        disc_record_free(r);
        std::snprintf(why, DISC_WHY, "%s has an end that is not a number.", path);
        return -1;
      }
      r->ends[r->nends].path = Dup(name);
      r->ends[r->nends++].end = static_cast<std::int64_t>(end);
    }
  }
  const picojson::object& checked = checked_v->get<picojson::object>();
  r->checked = static_cast<disc_record_hash*>(std::calloc(checked.size() + 1, sizeof *r->checked));
  for (const auto& [name, value] : checked)
  {
    if (!value.is<std::string>())
    {
      disc_record_free(r);
      std::snprintf(why, DISC_WHY, "%s has a hash that is not one.", path);
      return -1;
    }
    disc_record_hash& h = r->checked[r->nchecked++];
    h.name = Dup(name);
    Copy(h.sha256, sizeof h.sha256, value.get<std::string>());
  }
  return 0;
}

extern "C" void disc_record_free(disc_record* r)
{
  for (int i = 0; i < r->nwords; i++)
  {
    std::free(const_cast<char*>(r->words[i].file));
    std::free(const_cast<char*>(r->words[i].what));
  }
  for (int i = 0; i < r->nchecked; i++)
    std::free(r->checked[i].name);
  for (int i = 0; i < r->nends; i++)
    std::free(r->ends[i].path);
  std::free(r->ends);
  std::free(r->words);
  std::free(r->checked);
  std::memset(r, 0, sizeof *r);
}
