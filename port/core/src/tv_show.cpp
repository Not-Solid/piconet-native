// Piconet TV's race for the stream's overlay (fzgx/host.h TvShow; the overlay's README "The live feed", "The race's
// end and the results"): once a displayed frame of a race the TV watches, after the spectator's controls
// (spectator_frame.cpp: the racer followed, the race's front for the gaps), the race read and told to the host
// (Host::ShowTv), which serves it to the overlay's pages and writes its state file. In the words of no one mode: what
// the game shows of any mode, read where the game keeps it:
//   - the places: the standing's rank (P+0x115), which a mode that sets places (live_places, or the end clause's order
//     once it ended the race) writes (mode.cpp ShowPlaces): road order, points, whatever the mode orders by;
//   - out (the game's own verdict, out_test.h), finished and its time (the progress record's lap sum), the lap;
//   - the mode's displays (mode_hud.h, the display page): a seat's WARNING, its DISTANCE (show_distance's metres, else
//     the game's own metres left) and REST label, its spare machines (show_number: the lives, this machine included,
//     are the number + 1), its tag's text (the mark), RANK hidden from the racer followed (no places);
//   - the clock: the timed mode's word (R+0xA4: show_clock's steps) while the racer followed is shown TIMER, named by
//     the mode's board line whose value is that clock in whole seconds ("Next cut"), else "Time left"; with none, a
//     finish limit (the mode's `finish_limit`) once a racer has finished: "Finish limit", from the winner's time;
//   - the columns: the score the HUD shows each seat (show_score's points, else show_distance's metres: "Distance"),
//     the points the mode awards (the block's POINTS: "Points"), then the mode's `board` seat lines (their labels as
//     the file writes them), three at most, none twice by its label; a board line that is the score's own (its value
//     the score for every seat) names the score; the board's race-wide lines (but the clock's) are the figures;
//   - the end: the image's race-over test said "over" (END_OVER): every mode's end, by its own rule (the laps, the
//     finish limit, a mode's end_race), the moment the game would go on to its results.
// Picture only: everything is read; nothing of the game is written.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net_internal.h"
#include "net_modes.h"
#include "files.h"
#include "mode.h"
#include "mode_hud.h"
#include "out_test.h"
#include "replay.h"

#include "fzgx/host.h"
#include "fzgx/observer.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <optional>
#include <string>

namespace fzgx::net
{
namespace
{
namespace ob = observer;
namespace hd = mode::hud;
constexpr u32 R_TIMER = 0x1BDC70 + 0xA4;  // the timed mode's clock (u16, steps), the race record's: mode.cpp R_BASE + R_TIMER
constexpr u16 PHASE_INTRO = 0x27, PHASE_RACE = 0x29;
constexpr u32 STEP_MS_NUM = 1000, STEPS = 60;
constexpr u32 CLOCK_RED_MS = 10000;       // the game draws TIMER red below 10 s (modes.toml show_clock)

template <std::size_t N>
void Put(char (&to)[N], const std::string& from)
{
  std::snprintf(to, N, "%s", from.c_str());
}

float Float(Guest& g, u32 at)
{
  const float v = std::bit_cast<float>(g.Read32(at));
  return std::isfinite(v) ? v : 0.0f;
}

bool SameLabel(const std::string& a, const std::string& b)
{
  if (a.size() != b.size())
    return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
      return false;
  return true;
}

// A board line's value as text: its word when the line names words, else the number by its type
std::string BoardText(const mode::BoardLine& line, s32 v)
{
  if (!line.words.empty())
    return v >= 0 && static_cast<std::size_t>(v) < line.words.size() ? line.words[static_cast<std::size_t>(v)] : std::string();
  char b[24];
  switch (line.type)
  {
  case 1: std::snprintf(b, sizeof b, "%.1f", static_cast<double>(std::bit_cast<float>(v))); break;  // real
  case 2: std::snprintf(b, sizeof b, "%s", v != 0 ? "Yes" : "No"); break;                         // bool
  case 4: std::snprintf(b, sizeof b, "%d", std::popcount(static_cast<u32>(v))); break;             // seats: how many
  default: std::snprintf(b, sizeof b, "%d", v); break;
  }
  return b;
}

// What a column reads for a seat
struct Column
{
  enum Kind { Score, Metres, Points, Board } kind = Board;
  std::string label;
  const mode::BoardLine* line = nullptr;
};
}  // namespace

void TvFrame(Guest& g, Session& s, u32 step, u32 module)
{
  if (s.playback || !s.watcher || (TheHost().TvPicture() & Host::TV_PICTURE) == 0)
    return;
  SpectatorState& st = s.spectator;
  const u16 phase = g.Read16(module + PHASE);
  const bool over = g.Read32(END_OVER) != 0 || phase > PHASE_RACE;
  // (a race caught up to under LOADING is not shown until it has caught up: its end is told all the same)
  if (phase < PHASE_INTRO || ((s.held || s.returning) && !over))
    return;
  const u32 machines = g.Read32(module + MACHINES);
  const u32 count = std::min<u32>(g.Read8(module + MACHINE_COUNT), 30);
  if (machines == 0 || count == 0)
    return;
  TvShow show;
  show.status = over ? 3 : phase < PHASE_RACE ? 1 : 2;
  show.steps = phase >= PHASE_RACE ? g.Read32(module + RACE_CLOCK) : 0;
  show.laps = mode::Laps(g);
  const boot::Match* match = boot::Get();
  const mode::Package* p = match && match->game_mode ? &*match->game_mode : nullptr;
  const u32 block = p ? g.Read32(layout::MODES + 4) : 0;
  const auto seat_display = [&](u32 seat) { return block + hd::SEATS_AT + hd::SEAT_DISPLAY * seat; };
  const auto parts = [&](u32 seat) { return block != 0 ? g.Read32(seat_display(seat) + hd::PARTS) : 0u; };
  const auto shown = [&](u32 seat, u32 part) { return (parts(seat) >> part & 1) != 0; };
  const u32 follow = st.shown ? st.followed : ViewedRacer(g);
  show.follow = follow < count ? follow : 0xFFFFFFFF;

  // the racers, as the observer's gaps need them, and each one's row
  std::array<ob::Standing, 30> stand{};
  std::array<float, 30> lap_length{}, distance{};
  std::array<u32, 30> laps_done{};
  std::array<bool, 30> present{};
  for (u32 i = 0; i < count; ++i)
  {
    const std::optional<RacerRecord> r = ReadRacer(g, machines, i);
    if (!r)
      continue;
    present[i] = true;
    const u32 base = r->block;
    ob::Standing& sd = stand[i];
    sd.present = true;
    sd.out = out_test::Out(g, module, base);
    sd.finished = r->finished;
    sd.rank = r->rank;
    sd.distance = distance[i] = Float(g, r->progress + game::PROGRESS_DISTANCE);
    sd.lap_length = lap_length[i] = Float(g, r->progress + game::PROGRESS_LAP_LENGTH);
    sd.speed = Float(g, base + game::MACHINE_SPEED);
    sd.finish_ms = r->finished ? r->lap_sum_ms : 0;
    laps_done[i] = static_cast<u32>(std::max(r->laps, 0));
    TvRow& row = show.rows[show.count++];
    row.seat = static_cast<u8>(i);
    row.place = static_cast<u8>(std::min<u32>(r->rank + 1u, 30));
    row.out = sd.out;
    row.finished = sd.finished;
    row.time_ms = sd.finish_ms;
    row.lap = show.laps != 0 ? static_cast<u8>(ob::LapOf(std::min<u32>(laps_done[i], 255), show.laps)) : 0;
    if (lap_length[i] > 0)
    {
      const float at = std::fmod(distance[i], lap_length[i]) / lap_length[i];
      row.at = at < 0 ? at + 1.0f : at;
    }
    if (block != 0)
    {
      row.warning = shown(i, modes::PART_WARNING);
      if (const u32 n = g.Read32(seat_display(i) + hd::NUMBER); n != 0)
        row.lives = static_cast<s32>(std::min<u32>(n, 99));   // (show_number's number + 1: the spares and this one)
      if (const u32 tag = g.Read8(block + hd::TAGS_AT + i); tag >= 1 && tag <= p->tag_texts.size())
        Put(row.mark, p->tag_texts[tag - 1]);
    }
  }
  const u32 winner = ob::WinnerTime(stand.data(), count);
  for (u32 k = 0; k < show.count; ++k)
  {
    TvRow& row = show.rows[k];
    const ob::Gap gap = ob::GapOf(stand[row.seat], st.observer.front, step, winner);
    row.gap_ms = gap.kind == ob::GapKind::Leader ? 0 : gap.kind == ob::GapKind::Time ? static_cast<s32>(gap.ms) : -1;
    show.racers += 1;
    show.racers_in += row.out ? 0 : 1;
    if (row.lives > show.start_lives && st.tv_lives < 0)
      show.start_lives = row.lives;
  }
  if (st.tv_lives < 0 && show.start_lives > 0)
    st.tv_lives = show.start_lives;
  show.start_lives = st.tv_lives;
  // in the mode's order
  std::stable_sort(show.rows.begin(), show.rows.begin() + show.count,
                   [](const TvRow& a, const TvRow& b) { return a.place < b.place; });
  if (show.laps != 0 && show.count != 0)
    show.lap = show.rows[0].lap;

  // the columns (three at most, none twice by its label) and the figures
  std::vector<Column> columns;
  std::vector<const mode::BoardLine*> taken;   // (the board's lines another part names)
  if (p && block != 0)
  {
    bool points = false, metres = false;
    u32 label = 0;
    for (u32 i = 0; i < count; ++i)
    {
      if (!present[i])
        continue;
      if (const u32 sc = block + hd::SCORES + i * hd::SCORE_RECORD; g.Read32(sc + hd::SCORE_VALUE) != 0)
      {
        points = true;
        if (hd::TextOf(label) == 0)
          label = g.Read32(sc + hd::SCORE_LABEL);
      }
      else if (g.Read8(block + hd::STORY + i * hd::STORY_RECORD + hd::STORY_FLAGS) & hd::STORY_DISTANCE)
        metres = true;
    }
    if (points)
    {
      // the score's name: the mode's own seat line whose value is the score for every seat, else the HUD's label
      Column c{Column::Score, {}, nullptr};
      for (const mode::BoardLine& line : p->board)
      {
        if (line.scope != 1 || !line.words.empty() || line.type != 0)
          continue;
        bool same = true;
        for (u32 i = 0; i < count && same; ++i)
        {
          const u32 sc = g.Read32(block + hd::SCORES + i * hd::SCORE_RECORD + hd::SCORE_VALUE);
          same = !present[i] || sc == 0 ||
                 static_cast<s32>(g.Read32(block + mode::SeatWord(i, line.word))) == static_cast<s32>(sc - 1);
        }
        if (same)
        {
          c.label = line.label, taken.push_back(&line);
          break;
        }
      }
      if (c.label.empty())
      {
        const u32 text = hd::TextOf(label);
        c.label = text >= 1 && text <= p->tag_texts.size() ? p->tag_texts[text - 1] : std::string("Points");
      }
      columns.push_back(c);
    }
    else if (metres)
      columns.push_back({Column::Metres, "Distance", nullptr});
    const auto named = [&](const std::string& l) {
      return std::any_of(columns.begin(), columns.end(), [&](const Column& c) { return SameLabel(c.label, l); });
    };
    if (hd::Awards(*p) && !named("Points"))
      columns.push_back({Column::Points, "Points", nullptr});
    for (const mode::BoardLine& line : p->board)
      if (line.scope == 1 && std::find(taken.begin(), taken.end(), &line) == taken.end() && !named(line.label))
        columns.push_back({Column::Board, line.label, &line});
  }
  show.heads = static_cast<u32>(std::min<std::size_t>(columns.size(), 3));
  for (u32 h = 0; h < show.heads; ++h)
  {
    const Column& c = columns[h];
    Put(show.head[h], c.label);
    for (u32 k = 0; k < show.count; ++k)
    {
      const u32 i = show.rows[k].seat;
      char b[24] = "";
      if (c.kind == Column::Score)
      {
        const u32 sc = g.Read32(block + hd::SCORES + i * hd::SCORE_RECORD + hd::SCORE_VALUE);
        if (sc != 0)
          std::snprintf(b, sizeof b, "%u", std::min(sc - 1, hd::SCORE_MOST));
      }
      else if (c.kind == Column::Metres)
      {
        const u32 sr = block + hd::STORY + i * hd::STORY_RECORD;
        if (g.Read8(sr + hd::STORY_FLAGS) & hd::STORY_DISTANCE)
          std::snprintf(b, sizeof b, "%.1f km", static_cast<double>(Float(g, sr + hd::STORY_METRES)) / 1000.0);
      }
      else if (c.kind == Column::Points)
        std::snprintf(b, sizeof b, "%d", static_cast<s32>(g.Read32(block + mode::POINTS + 4 * i)));
      else
        std::snprintf(b, sizeof b, "%s", BoardText(*c.line, static_cast<s32>(g.Read32(block + mode::SeatWord(i, c.line->word)))).c_str());
      // (a cell shows what fits: the precision says so, which g++ 13's truncation warning, an error here, asks for)
      std::snprintf(show.rows[k].cells[h], sizeof show.rows[k].cells[h], "%.*s", static_cast<int>(sizeof show.rows[k].cells[h] - 1), b);
    }
  }

  // the clock: the mode's (TIMER shown to the racer followed), else the finish limit after the winner
  const u32 viewed = show.follow < count ? show.follow : 0;
  if (block != 0 && shown(viewed, modes::PART_TIMER))
  {
    const u32 timer = g.Read16(module + R_TIMER);
    show.clock = true;
    show.clock_ms = timer * STEP_MS_NUM / STEPS;
    const s32 secs = static_cast<s32>((timer + STEPS - 1) / STEPS);
    for (const mode::BoardLine& line : p->board)
      if (line.scope == 0 && line.type == 0 && line.words.empty() && show.clock_label[0] == 0 &&
          static_cast<s32>(g.Read32(block + mode::GLOBALS + 4 * line.word)) == secs)
      {
        Put(show.clock_label, line.label);
        taken.push_back(&line);
      }
    if (show.clock_label[0] == 0)
      Put(show.clock_label, "Time left");
    show.clock_warn = show.clock_ms < CLOCK_RED_MS;
  }
  else if (p && p->finish_limit && *p->finish_limit > 0 && winner != 0 && show.laps != 0)
  {
    const std::int64_t left = static_cast<std::int64_t>(winner) + static_cast<std::int64_t>(*p->finish_limit) * 1000 -
                             static_cast<std::int64_t>(show.steps) * STEP_MS_NUM / STEPS;
    show.clock = true;
    show.clock_ms = static_cast<u32>(std::max<std::int64_t>(left, 0));
    Put(show.clock_label, "Finish limit");
    show.clock_warn = show.clock_ms < CLOCK_RED_MS;
  }
  if (p && block != 0)
    for (const mode::BoardLine& line : p->board)
      if (line.scope == 0 && show.figures < 2 && std::find(taken.begin(), taken.end(), &line) == taken.end())
      {
        Put(show.figure_label[show.figures], line.label);
        Put(show.figure_text[show.figures], BoardText(line, static_cast<s32>(g.Read32(block + mode::GLOBALS + 4 * line.word))));
        ++show.figures;
      }

  // the racer followed: its car, the places the mode shows it
  if (show.follow < count && present[show.follow])
  {
    const u32 i = show.follow, base = machines + i * game::MACHINE_SIZE;
    TvCar& car = show.car;
    car.seat = i;
    car.speed = Float(g, base + game::MACHINE_SPEED);
    const float most = static_cast<float>(g.Read16(base + game::MACHINE_MAX_ENERGY));
    car.energy = most > 0 ? std::clamp(Float(g, base + game::MACHINE_ENERGY) / most, 0.0f, 1.0f) : 0.0f;
    car.boost = (g.Read32(base + game::MACHINE_FLAGS) & game::MACHINE_FLAG_BOOSTING) != 0;
    const auto row = std::find_if(show.rows.begin(), show.rows.begin() + show.count, [&](const TvRow& r) { return r.seat == i; });
    if (row != show.rows.begin() + show.count)
    {
      car.lives = row->lives;
      car.warning = row->warning;
    }
    show.places = block == 0 || !shown(i, modes::PART_RANK);   // (RANK is a standard part: its bit says hidden)
    if (!show.places && row != show.rows.begin() + show.count && row->gap_ms >= 0)
      car.gap = true, car.gap_ms = row->gap_ms;
    if (block != 0 && shown(i, modes::PART_DISTANCE))
    {
      const u32 sr = block + hd::STORY + i * hd::STORY_RECORD;
      car.distance = true;
      car.rest = !p->distance_label_off;
      if (g.Read8(sr + hd::STORY_FLAGS) & hd::STORY_DISTANCE)
        car.metres = Float(g, sr + hd::STORY_METRES);
      else   // (the game's own: the race's metres left, lap length x laps less the distance)
        car.metres = std::max(0.0f, static_cast<float>(show.laps) * lap_length[i] - distance[i]), car.rest = true;
    }
  }

  ++st.tv_frames;
  if (!std::exchange(st.tv_said, true))
    Notice("fzgx: tv: the race told to the overlay from step {} ({}): {} racers, {} laps, places {}, columns [{}{}{}{}{}], "
           "clock {}, lives {}, racer {} followed", step, show.status == 1 ? "the countdown" : show.status == 2 ? "racing" : "over",
           show.racers, show.laps, show.places ? "shown" : "hidden", show.heads > 0 ? show.head[0] : "",
           show.heads > 1 ? ", " : "", show.heads > 1 ? show.head[1] : "", show.heads > 2 ? ", " : "",
           show.heads > 2 ? show.head[2] : "", show.clock ? show.clock_label : "none", show.start_lives,
           static_cast<s32>(show.follow));
  if (show.status != st.tv_status)
  {
    if (show.status == 3)
    {
      std::string order;
      for (u32 k = 0; k < show.count && k < 30; ++k)
      {
        const TvRow& r = show.rows[k];
        order += std::format(" {}:{}{}", r.place, r.seat, r.finished ? std::format("({} ms)", r.time_ms) : r.out ? "(out)" : "");
      }
      Notice("fzgx: tv: the race is over at step {} (the game's race-over test{}, phase {:#x}): {} racers, {} still in; "
             "the order:{}", step, g.Read32(END_OVER) != 0 ? " said over" : ": its results' phase", phase, show.racers,
             show.racers_in, order);
    }
    st.tv_status = show.status;
  }
  TheHost().ShowTv(show);
}
}  // namespace fzgx::net
