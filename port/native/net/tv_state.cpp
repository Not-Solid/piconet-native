// Piconet TV's state file (tv_state.h).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "tv_state.h"

#include <cmath>
#include <cstdio>
#include <ctime>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fzgx::net::tv
{
namespace
{
void Str(std::string& o, const std::string& s)
{
  o += '"';
  for (const unsigned char c : s)
  {
    if (c == '"' || c == '\\')
      o += '\\', o += static_cast<char>(c);
    else if (c < 0x20)
    {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    }
    else
      o += static_cast<char>(c);
  }
  o += '"';
}

void Key(std::string& o, bool& first, const char* k)
{
  if (!first)
    o += ", ";
  first = false;
  Str(o, k);
  o += ": ";
}

void Num(std::string& o, double v)
{
  char b[32];
  if (std::isfinite(v) && v == std::floor(v) && std::fabs(v) < 1e15)
    std::snprintf(b, sizeof b, "%.0f", v);
  else
    std::snprintf(b, sizeof b, "%.4f", std::isfinite(v) ? v : 0.0);
  o += b;
}

void CardOut(std::string& o, const tv::Card& c)
{
  bool f = true;
  o += '{';
  Key(o, f, "course"), Str(o, c.course);
  Key(o, f, "mode"), Str(o, c.mode);
  if (c.laps)
    Key(o, f, "laps"), Num(o, *c.laps);
  Key(o, f, "votes"), Num(o, c.votes);
  Key(o, f, "chance"), Num(o, c.chance);
  if (c.drawn)
    Key(o, f, "drawn"), o += "true";
  o += '}';
}

void RowOut(std::string& o, const Row& r)
{
  bool f = true;
  o += '{';
  Key(o, f, "place"), Num(o, r.place);
  if (r.name)
    Key(o, f, "name"), Str(o, *r.name);
  Key(o, f, "machine"), Str(o, r.machine);
  if (r.timeMs)
    Key(o, f, "timeMs"), Num(o, static_cast<double>(*r.timeMs));
  if (r.ko)
    Key(o, f, "ko"), o += "true";
  if (r.running)
    Key(o, f, "running"), o += "true";
  if (r.dnf)
    Key(o, f, "dnf"), o += "true";
  if (r.followed)
    Key(o, f, "followed"), o += "true";
  if (!r.cells.empty())
  {
    Key(o, f, "cells");
    o += '[';
    for (std::size_t i = 0; i < r.cells.size(); ++i)
      o += i ? ", " : "", Str(o, r.cells[i]);
    o += ']';
  }
  o += '}';
}
}  // namespace

const char* PhaseName(Phase p)
{
  switch (p)
  {
  case Phase::Starting: return "starting";
  case Phase::Waiting: return "waiting";
  case Phase::Intermission: return "intermission";
  case Phase::Race: return "race";
  case Phase::Offline: return "offline";
  }
  return "waiting";
}

std::string IsoTime(std::int64_t unixMs)
{
  const std::time_t secs = static_cast<std::time_t>(unixMs / 1000);
  std::tm t{};
#ifdef _WIN32
  gmtime_s(&t, &secs);
#else
  gmtime_r(&secs, &t);
#endif
  char b[96];   // (room for any int the format may take: the compiler's truncation check)
  std::snprintf(b, sizeof b, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour,
                t.tm_min, t.tm_sec, static_cast<int>(unixMs % 1000));
  return b;
}

std::string Json(const Seen& s, std::int64_t writtenAtMs)
{
  std::string o = "{";
  bool f = true;
  Key(o, f, "version"), o += "1";
  Key(o, f, "writtenAt"), Num(o, static_cast<double>(writtenAtMs));
  Key(o, f, "phase"), Str(o, PhaseName(s.phase));
  if (s.playersOnline)
    Key(o, f, "playersOnline"), Num(o, *s.playersOnline);
  if (s.lobby)
  {
    Key(o, f, "lobby");
    bool g = true;
    o += '{';
    Key(o, g, "racers"), Num(o, s.lobby->racers);
    Key(o, g, "capacity"), Num(o, s.lobby->capacity);
    Key(o, g, "stage"), Str(o, s.lobby->stage);
    o += '}';
  }
  if (s.race)
  {
    Key(o, f, "race");
    bool g = true;
    o += '{';
    Key(o, g, "course"), Str(o, s.race->course);
    Key(o, g, "mode"), Str(o, s.race->mode);
    Key(o, g, "laps"), Num(o, s.race->laps);
    Key(o, g, "racers"), Num(o, s.race->racers);
    if (!s.race->badge.empty())
      Key(o, g, "badge"), Str(o, s.race->badge);
    if (!s.race->about.empty())
      Key(o, g, "about"), Str(o, s.race->about);
    if (!s.race->progress.empty())
      Key(o, g, "progress"), Str(o, s.race->progress);
    if (s.race->lengthMs)
      Key(o, g, "lengthMs"), Num(o, static_cast<double>(*s.race->lengthMs));
    if (s.race->lives)
      Key(o, g, "lives"), Num(o, *s.race->lives);
    if (!s.race->live.empty())
      Key(o, g, "live"), o += s.race->live;
    o += '}';
  }
  if (s.next)
  {
    Key(o, f, "next");
    bool g = true;
    o += '{';
    Key(o, g, "stage"), Str(o, s.next->stage);
    if (s.next->endsAtMs)
      Key(o, g, "endsAt"), Str(o, IsoTime(*s.next->endsAtMs));
    if (!s.next->cards.empty())
    {
      Key(o, g, "cards");
      o += '[';
      for (std::size_t i = 0; i < s.next->cards.size(); ++i)
        o += i ? ", " : "", CardOut(o, s.next->cards[i]);
      o += ']';
    }
    if (!s.next->course.empty())
    {
      Key(o, g, "course"), Str(o, s.next->course);
      Key(o, g, "mode"), Str(o, s.next->mode);
      if (s.next->laps)
        Key(o, g, "laps"), Num(o, *s.next->laps);
    }
    o += '}';
  }
  if (s.results)
  {
    Key(o, f, "results");
    bool g = true;
    o += '{';
    Key(o, g, "course"), Str(o, s.results->course);
    Key(o, g, "mode"), Str(o, s.results->mode);
    Key(o, g, "laps"), Num(o, s.results->laps);
    if (!s.results->heads.empty())
    {
      Key(o, g, "heads");
      o += '[';
      for (std::size_t i = 0; i < s.results->heads.size(); ++i)
        o += i ? ", " : "", Str(o, s.results->heads[i]);
      o += ']';
    }
    if (s.results->final)
      Key(o, g, "final"), o += *s.results->final ? "true" : "false";
    Key(o, g, "rows");
    o += '[';
    for (std::size_t i = 0; i < s.results->rows.size(); ++i)
      o += i ? ", " : "", RowOut(o, s.results->rows[i]);
    o += ']';
    o += '}';
  }
  if (s.music)
  {
    Key(o, f, "music");
    bool g = true;
    o += '{';
    Key(o, g, "title"), Str(o, s.music->title);
    Key(o, g, "kind"), Str(o, s.music->kind);
    o += '}';
  }
  o += "}\n";
  return o;
}

bool Write(const std::string& path, const std::string& text, std::string* why)
{
  const std::string tmp = path + ".tmp";
  std::FILE* f = std::fopen(tmp.c_str(), "wb");
  if (!f)
  {
    if (why)
      *why = "its .tmp cannot be made";
    return false;
  }
  const bool wrote = std::fwrite(text.data(), 1, text.size(), f) == text.size();
  const bool closed = std::fclose(f) == 0;
  if (!wrote || !closed)
  {
    std::remove(tmp.c_str());
    if (why)
      *why = "its .tmp could not be written whole";
    return false;
  }
#ifdef _WIN32
  const int nw = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0), tw = MultiByteToWideChar(CP_UTF8, 0, tmp.c_str(), -1, nullptr, 0);
  std::wstring wp(static_cast<std::size_t>(nw > 0 ? nw : 1), L'\0'), wt(static_cast<std::size_t>(tw > 0 ? tw : 1), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wp.data(), nw);
  MultiByteToWideChar(CP_UTF8, 0, tmp.c_str(), -1, wt.data(), tw);
  const bool moved = MoveFileExW(wt.c_str(), wp.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
  const bool moved = std::rename(tmp.c_str(), path.c_str()) == 0;
#endif
  if (moved)
    return true;
  std::remove(tmp.c_str());
  if (why)
    *why = "the rename over it was refused (a reader holds it open?): tried again at the next frame";
  return false;
}
}  // namespace fzgx::net::tv
