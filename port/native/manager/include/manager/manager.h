// manager.h: the team manager's rules (README.md). A game beside the racing: the player runs a team of two machines
// through seasons of five races in four leagues; the game's CPU drivers race the machines, the player decides before
// and after. Everything is paid in tickets, the game's own currency, which an online race also earns.
//
// This library is the rules alone: no window, no game, no network. It reads and writes one save (save.cpp), plans a
// race and writes it as a .fzmode file the game's Practice page lists (race.cpp), takes a race's result from the
// replay the game recorded (replay.cpp) or from a stand-in when no game is at hand, and books an online race's
// tickets and tips from its replay (online.cpp). Every number is in balance.h.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "manager/balance.h"

namespace manager
{
using balance::kAreas;
using balance::kBuildings;
using balance::kCars;
using balance::kLeagues;
using balance::kRaces;
using balance::kSeats;
using balance::kStands;
using balance::kTeams;

enum Area { kDrive, kBooster, kChassis, kBody };
enum Stand { kStanding, kSeated, kRoofed, kLounge };
enum Building { kPits, kWorkshop, kWindTunnel };
enum Tip { kTipWin, kTipPodium, kTipTopHalf };

const char* LeagueName(int league);       // "Novice" ...
const char* AreaName(int area);           // "Drive" ...
const char* StandName(int stand);         // "Standing" ...
const char* BuildingName(int building);   // "Pits" ...
const char* TipName(int tip);             // "Win" ...

// The courses a season races (the game's 26 cup courses) and the machines a team may race (the game's 41), by the
// names the mode language takes. -1 for a name that is none.
int CourseCount();
const char* CourseName(int i);
int CourseByName(const std::string& name);
int MachineCount();
const char* MachineName(int i);
int MachineByName(const std::string& name);

// ---- the save ----------------------------------------------------------------------------------------------------
struct Team
{
  std::string name;
  std::string tag;                        // A-Z and 0-9, at most 10: floats over the player's machines in a race
  int machine = 0;                        // MachineName's index
  int home = 0;                           // CourseName's index
  std::array<int, kAreas> level{};
  std::array<int, kCars> condition{100, 100};
  int points = 0;                         // this season
  int best = 0;                           // its best place in a race this season (0: none yet), the table's tie-break
};

struct Booking
{
  int season = 0, race = 0;               // when: the season, and the race that was next
  int amount = 0;                         // tickets, + or -
  int balance = 0;                        // after it
  std::string reason;
};

struct RaceDay
{
  int course = 0;
  int host = 0;                           // the team whose home track it is
};

// A race the manager has written a mode file for and whose result it waits for.
struct Pending
{
  bool open = false;
  std::string hash;                       // the mode's hash: the replay of this race carries it
  std::string file;                       // the mode file's name in the Modes folder
  std::array<int, kSeats> form{};         // each seat's form of the day, in ten-thousandths (kept: the race is planned once)
};

struct OpenTip
{
  bool open = false;
  int tip = 0, stake = 0;
};

struct LastRace                           // the last race's places, for the status page
{
  bool any = false;
  int season = 0, race = 0, course = 0;
  std::array<int, kSeats> place{};        // by seat, 1 first
  bool stand_in = false;                  // the result came from the stand-in, not from the game
};

struct Save
{
  int format = 1;
  uint64_t seed = 1;
  int season = 1;                         // from 1
  int league = 0;
  int race = 0;                           // the next race of the season, 0 to kRaces - 1
  std::vector<Team> teams;                // kTeams, the player's first
  std::array<int, kStands> stands{};      // blocks
  std::array<int, kBuildings> buildings{};   // levels
  int tickets = 0;
  std::vector<Booking> ledger;
  std::array<RaceDay, kRaces> calendar{};
  Pending pending;
  OpenTip tip;
  LastRace last;
  std::vector<std::string> booked;        // the online races already paid for, by their match and time
  int seasons_won = 0, promotions = 0, relegations = 0;
};

// A new game: the player's team and fourteen rivals in the Novice league, a calendar, the first tickets.
// `why` says what is wrong with a name, tag, machine or course; then false.
bool NewGame(uint64_t seed, const std::string& name, const std::string& tag, int machine, int home, Save* out,
             std::string* why);
// The save as JSON, and back. Read refuses a file that is not a save of this format, with the reason.
std::string Write(const Save& s);
bool Read(const std::string& json, Save* out, std::string* why);
bool Load(const std::string& path, Save* out, std::string* why);
bool Store(const std::string& path, const Save& s, std::string* why);   // written beside, then moved over

// ---- the ledger: every ticket in or out is one booking -----------------------------------------------------------
// The one place tickets change. A server's account, or the game's own ticket counter (menu/menu_progress.h), would
// take this function's place: nothing else writes Save::tickets.
// False, and nothing booked, when the amount would take the balance below 0; above the most it is held to the most.
bool Book(Save* s, int amount, const std::string& reason);

// ---- the team ----------------------------------------------------------------------------------------------------
struct Answer
{
  bool ok = false;
  std::string text;                       // what happened, or why not, in a line for the player
};
int LevelCap(const Save& s);              // the league's, the wind tunnel's on top
int DevelopCost(const Save& s, int area); // -1 at the cap
Answer Develop(Save* s, int area);
int RepairCost(const Save& s, int car);   // 0: nothing to repair
Answer Repair(Save* s, int car);
Answer BuildStand(Save* s, int stand, int blocks);
int UpgradeCost(const Save& s, int building);   // -1: at its most, or the league too low
Answer Upgrade(Save* s, int building);
int Places(const Save& s);                // the stands' places in all
// the team's place in the table now, 1 first (points, then the best place in a race, then the team's number)
int TablePlace(const Save& s, int team);
std::vector<int> Table(const Save& s);    // the teams in the table's order

// ---- a race ------------------------------------------------------------------------------------------------------
struct SeatPlan
{
  int team = 0, car = 0, machine = 0;
  double speed = 1, accel = 1, boost_strength = 1, boost_length = 1, grip = 1, turn = 1, body = 1;   // factors
  int energy = 100;                       // the machine's full energy
  int strength = 0;                       // the stand-in's measure of the machine, in thousandths of a level (race.cpp)
  int wreck_percent = 0;                  // the stand-in's chance of a bad race for it
};
struct RacePlan
{
  int season = 0, race = 0, league = 0, course = 0, host = 0;
  int pit_energy = 0;                     // at each lap's line, for the player's machines (their home race, their pits)
  std::array<SeatPlan, kSeats> seat{};
};
// The next race, planned from the save: each seat's machine and factors. `form` is each seat's form of the day in
// ten-thousandths (DrawForm; a pending race keeps the form it was written with).
std::array<int, kSeats> DrawForm(const Save& s);
RacePlan Plan(const Save& s, const std::array<int, kSeats>& form);
// The race as a mode file's text (the game's .fzmode language, api 0.7.60): 30 racers, the CPUs in every seat, each
// seat its machine and its factors, the player's seat handed to the CPU at the countdown.
std::string ModeText(const Save& s, const RacePlan& p);

struct Result
{
  std::array<int, kSeats> place{};        // by seat, 1 first; every place once
  bool stand_in = false;
};
// A race with no game: each machine's strength and a draw. Not a simulation of the game, only an order that favours
// the stronger machine, so that a season can be played and the rules tested where no game runs.
Result StandIn(const Save& s, const RacePlan& p);
// The same with the player's two places given (as the game's results page showed them): the rivals drawn round them.
bool StandInRound(const Save& s, const RacePlan& p, int place_a, int place_b, Result* out, std::string* why);

struct Report                             // what a race did, for the page after it
{
  int season = 0, race = 0, league = 0, course = 0;
  std::array<int, kCars> place{};
  std::array<int, kCars> prize{};
  std::array<int, kCars> wear{};
  int sponsor = 0;                        // the sponsors' money for the race
  int fee = 0, gate = 0, upkeep = 0, attendance = 0;   // the entry fee; a home race's takings, costs and percent sold
  bool home = false;
  int points = 0, table_place = 0;
  bool season_over = false;
  int final_place = 0, bonus = 0, moved = 0;   // at a season's end: +1 promoted, -1 relegated, 0 stays
  int new_league = 0;
  std::vector<std::string> lines;         // the same in lines for the player
};
// Books a race's result: prizes, the fee, a home race's takings, wear, points, the rivals' growth; after the season's
// last race the promotions and a new season. The pending race is closed.
Report Apply(Save* s, const RacePlan& p, const Result& r);

// ---- a race's replay ---------------------------------------------------------------------------------------------
struct ReplayFacts
{
  std::string match;                      // the match's id
  std::string recorded;                   // the UTC time
  bool practice = false;
  std::string mode_hash;                  // "" none
  int course = 0;                         // the game's course number
  int recorder = 0;                       // the seat the file was recorded from
  int seats = 0;
  std::array<bool, kSeats> human{};
  bool results = false;                   // the file holds results (a race left before its end holds none)
  std::array<int, kSeats> rank{};         // by seat, 0 first
  std::array<bool, kSeats> finished{}, out{};
};
// A replay file read (.fzrp, plain or compact: the protocol's own readers). False with the reason.
bool ReadReplay(const std::string& path, ReplayFacts* out, std::string* why);
bool ReadReplayBytes(const std::vector<uint8_t>& data, ReplayFacts* out, std::string* why);
// The result of the pending race from its replay: the replay's mode must be the pending race's.
bool ResultOf(const Save& s, const ReplayFacts& f, Result* out, std::string* why);

// ---- online: tickets for a race, and a tip on it -----------------------------------------------------------------
struct OnlineReport
{
  bool counted = false;                   // false: not an online race with results, or already booked; `text` says
  int humans = 0, place = 0, tickets = 0; // the place among the humans, 1 first; 0 not finished
  bool tip_settled = false, tip_won = false;
  int tip_return = 0;
  std::string text;
};
// Books an online race from its replay, once: the place's tickets, and the open tip settled on it.
OnlineReport BookOnline(Save* s, const ReplayFacts& f);
// A tip on the player's own next online race. The stake leaves the account now.
Answer PlaceTip(Save* s, int tip, int stake);
Answer CancelTip(Save* s);

// ---- seasons played by themselves, to look at the numbers --------------------------------------------------------
struct Trial
{
  int seasons = 0;
  int league_at_end = 0, highest_league = 0;
  int first_promotion = 0;                // the season it came after; 0 never
  int tickets_at_end = 0, tickets_least = 0;
  int levels_at_end = 0;                  // the four levels' sum
  std::vector<int> final_places;          // each season's
};
// A player who buys the cheapest level whenever it can, repairs below 60 and builds a stand block when rich, raced
// by the stand-in.
Trial PlayTrial(uint64_t seed, int seasons);
}  // namespace manager
