// Piconet TV's state file (app/app_tv.h): what the stream's overlay pages read (~/projects/f-zero-tv/overlay README.md
// "state.json", version 1), made from what the TV's lobby link and game know, and written whole: `state.json.tmp`, then
// renamed over the file (a reader never sees half a file; a reader holding the file open on Windows only delays the
// rename: the host tries again at its next frame, never waiting). No secret is ever in it: the broadcast key is the
// link's alone.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fzgx::net::tv
{
// The overlay's scenes (`phase`): before the first seat (the program prepares), no lobby to watch (or no server),
// between races, a race shown, the TV ended
enum class Phase
{
  Starting,
  Waiting,
  Intermission,
  Race,
  Offline,
};
const char* PhaseName(Phase p);

struct Card
{
  std::string course, mode;
  std::optional<int> laps;
  int votes = 0;
  double chance = 0;
  bool drawn = false;
};

struct Row
{
  int place = 0;
  std::optional<std::string> name;   // (none: the names switch is off, or a CPU's seat: the row shows its machine)
  std::string machine;
  std::optional<std::int64_t> timeMs;
  bool ko = false;
};

struct Seen
{
  Phase phase = Phase::Starting;
  std::optional<int> playersOnline;
  struct Lobby
  {
    int racers = 0, capacity = 0;
    std::string stage;   // "Gathering" | "Course vote" | "Draw" | "Machines" | "Racing"
  };
  std::optional<Lobby> lobby;
  struct Race
  {
    std::string course, mode;
    int laps = 0, racers = 0;
  };
  std::optional<Race> race;
  struct Next
  {
    std::string stage;                    // "vote" | "draw" | "machines" | "soon"
    std::optional<std::int64_t> endsAtMs;  // Unix ms
    std::vector<Card> cards;
    std::string course, mode;              // (the drawn course: "draw", "machines")
    std::optional<int> laps;
  };
  std::optional<Next> next;
  struct Results
  {
    std::string course, mode;
    int laps = 0;
    std::vector<Row> rows;
  };
  std::optional<Results> results;
};

// The file's text: the overlay's fields, `version` 1, `writtenAt` (Unix ms). Times as ISO 8601 UTC ("...Z").
std::string Json(const Seen& seen, std::int64_t writtenAtMs);
// Unix ms as the overlay's ISO time ("2026-12-01T20:15:30.250Z")
std::string IsoTime(std::int64_t unixMs);
// The file written whole at `path` (PATH.tmp, then a rename over it; one try, no wait). false and why when it could not
// be: the caller tries again later (a reader with the file open on Windows refuses the rename for a moment).
bool Write(const std::string& path, const std::string& text, std::string* why);
}  // namespace fzgx::net::tv
