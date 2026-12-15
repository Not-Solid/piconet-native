// replay.cpp: what the manager needs of a replay file the game recorded (.fzrp; external/protocol protocol/formats.md
// section 1), read with the protocol's own generated readers: who raced, on which mode, and the results. Nothing of
// the steps is read, so a file is not expanded.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <fstream>
#include <iterator>

#include "manager/manager.h"
#include "names.h"
#include "picojson.h"
#include "replay_compact.g.h"
#include "replay_file.g.h"

namespace manager
{
namespace
{
const picojson::value* Member(const picojson::value& o, const char* name)
{
  if (!o.is<picojson::object>())
    return nullptr;
  const picojson::object& m = o.get<picojson::object>();
  const auto it = m.find(name);
  return it == m.end() ? nullptr : &it->second;
}
std::string TextOf(const picojson::value* v) { return v && v->is<std::string>() ? v->get<std::string>() : ""; }
bool Whole(const picojson::value* v, double lo, double hi, int* out)
{
  if (!v || !v->is<double>())
    return false;
  const double d = v->get<double>();
  if (d < lo || d > hi || d != static_cast<double>(static_cast<long long>(d)))
    return false;
  *out = static_cast<int>(d);
  return true;
}
}  // namespace

bool ReadReplayBytes(const std::vector<uint8_t>& data, ReplayFacts* out, std::string* why)
{
  namespace rp = fzgx::replay;
  auto refuse = [&](const std::string& what) {
    if (why)
      *why = what;
    return false;
  };
  std::string header, results;
  uint32_t mask = 0, recorder = 0;
  if (data.size() >= rp::COMPACT_HEAD && rp::detail::Get16(data.data() + 4) == rp::COMPACT_VERSION &&
      std::equal(rp::MARK.begin(), rp::MARK.end(), data.begin()))
  {
    rp::CompactParts c;
    std::string reason;
    if (!rp::ReadCompact(data.data(), data.size(), &c, &reason))
      return refuse("not a replay the game plays: " + reason);
    header.assign(c.header.begin(), c.header.end());
    mask = c.mask;
    recorder = c.seat;
    const size_t tail = data.size() - c.end;
    if (tail >= rp::RESULTS_TAIL && std::equal(rp::RESULTS_MARK.begin(), rp::RESULTS_MARK.end(), data.end() - 4))
    {
      const uint32_t length = rp::detail::Get32(data.data() + data.size() - 8);
      if (size_t{length} + rp::RESULTS_TAIL == tail && length <= rp::MAX_JSON)
        results.assign(data.begin() + static_cast<std::ptrdiff_t>(c.end),
                       data.begin() + static_cast<std::ptrdiff_t>(c.end + length));
    }
  }
  else
  {
    const rp::Parts p = rp::Parse(data.data(), data.size());
    if (!p.marked || !rp::Played(p.version) || !p.header || !p.frames || !p.frames_marked || p.header_length > rp::MAX_JSON)
      return refuse("not a replay the game plays");
    header.assign(data.begin() + static_cast<std::ptrdiff_t>(p.HeaderAt()),
                  data.begin() + static_cast<std::ptrdiff_t>(p.FramesAt()));
    mask = p.mask;
    recorder = p.seat;
    if (p.results && p.results_length <= rp::MAX_JSON)
      results.assign(data.begin() + static_cast<std::ptrdiff_t>(p.results_at),
                     data.begin() + static_cast<std::ptrdiff_t>(p.results_at + p.results_length));
  }

  ReplayFacts f;
  picojson::value h;
  if (!picojson::parse(h, header).empty() || !h.is<picojson::object>())
    return refuse("the replay's header is not JSON");
  if (recorder >= static_cast<uint32_t>(kSeats) || mask == 0 || (mask >> kSeats) != 0)
    return refuse("the replay names seats the game has none of");
  f.recorder = static_cast<int>(recorder);
  for (int seat = 0; seat < kSeats; ++seat)
    f.human[seat] = (mask >> seat & 1) != 0;
  const picojson::value* practice = Member(h, "practice");
  f.practice = practice && practice->is<bool>() && practice->get<bool>();
  f.recorded = TextOf(Member(h, "recorded"));
  const picojson::value* match = Member(h, "match");
  if (!match)
    return refuse("the replay's header names no match");
  f.match = TextOf(Member(*match, "matchId"));
  if (const picojson::value* setup = Member(*match, "setup"))
  {
    Whole(Member(*setup, "course"), 0, 1000, &f.course);
    if (const picojson::value* mode = Member(*setup, "mode"))
      f.mode_hash = TextOf(Member(*mode, "hash"));
    if (const picojson::value* seats = Member(*setup, "seats"); seats && seats->is<picojson::array>())
      f.seats = static_cast<int>(std::min<size_t>(seats->get<picojson::array>().size(), kSeats));
  }

  if (!results.empty())
  {
    picojson::value r;
    const picojson::value* list = nullptr;
    if (picojson::parse(r, results).empty())
      list = Member(r, "results");
    if (!list || !list->is<picojson::array>() || list->get<picojson::array>().empty() ||
        list->get<picojson::array>().size() > static_cast<size_t>(kSeats))
      return refuse("the replay's results are not a list of racers");
    f.rank.fill(-1);
    for (const picojson::value& e : list->get<picojson::array>())
    {
      int seat = 0, rank = 0;
      if (!Whole(Member(e, "seat"), 0, kSeats - 1, &seat) || !Whole(Member(e, "rank"), 0, kSeats - 1, &rank) ||
          f.rank[seat] != -1)
        return refuse("the replay's results hold an entry that is no racer's");
      f.rank[seat] = rank;
      const picojson::value* finished = Member(e, "finished");
      const picojson::value* gone = Member(e, "out");
      f.finished[seat] = finished && finished->is<bool>() && finished->get<bool>();
      f.out[seat] = gone && gone->is<bool>() && gone->get<bool>();
    }
    f.results = true;
    if (f.seats == 0)
      f.seats = static_cast<int>(list->get<picojson::array>().size());
  }
  *out = f;
  return true;
}

bool ReadReplay(const std::string& path, ReplayFacts* out, std::string* why)
{
  std::ifstream file(path, std::ios::binary);
  if (!file)
  {
    if (why)
      *why = "cannot open " + path;
    return false;
  }
  const std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (data.size() > fzgx::replay::MAX_BYTES)
  {
    if (why)
      *why = "too large for a replay";
    return false;
  }
  return ReadReplayBytes(data, out, why);
}

bool ResultOf(const Save& s, const ReplayFacts& f, Result* out, std::string* why)
{
  auto refuse = [&](const std::string& what) {
    if (why)
      *why = what;
    return false;
  };
  if (!s.pending.open)
    return refuse("No race is waiting for its result: write one first (piconet-manager race).");
  if (f.mode_hash != s.pending.hash)
    return refuse("That replay is of another race: its mode is not the file the manager wrote for this one.");
  if (!f.results)
    return refuse("That replay holds no results: the race was left before its end.");
  Result r;
  std::array<bool, kSeats> taken{};
  for (int seat = 0; seat < kSeats; ++seat)
  {
    const int rank = f.rank[seat];
    if (rank < 0 || rank >= kSeats || taken[rank])
      return refuse("That replay's results do not rank all 30 machines once: was the race started with 29 CPU racers?");
    taken[rank] = true;
    r.place[seat] = rank + 1;
  }
  if (f.course != 0 && f.course != CourseNumber(s.calendar[s.race].course))
    return refuse("That replay is of another course than this race's.");
  *out = r;
  return true;
}
}  // namespace manager
