// balance.h: every number of the team manager, in one place. Nothing here was tuned against the real game: the
// values are first proposals that make the season playable against the stand-in race (race.cpp), and they are meant
// to be changed. `piconet-manager balance` prints them, `piconet-manager trial` plays seasons with them.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <array>

namespace manager::balance
{
// ---- the shape of a season -------------------------------------------------------------------------------------
inline constexpr int kTeams = 15;         // teams in a league, the player's the first
inline constexpr int kCars = 2;           // machines a team: team t races seats 2t and 2t + 1
inline constexpr int kSeats = kTeams * kCars;   // 30: the game's full field
inline constexpr int kRaces = 5;          // races a season, as a cup of the game has
inline constexpr int kLeagues = 4;        // Novice, Standard, Expert, Master: the CPU drivers' four levels
inline constexpr int kMoves = 3;          // teams that go up, and teams that go down, at a season's end
inline constexpr int kLaps = 3;

// ---- tickets -----------------------------------------------------------------------------------------------------
inline constexpr int kTicketsMost = 99999;   // the game's own most (its save's counter)
inline constexpr int kTicketsAtStart = 15;
inline constexpr int kLedgerKept = 200;      // bookings the save keeps, the newest

// ---- development: four areas, a level each, the team's two machines alike ----------------------------------------
inline constexpr int kAreas = 4;             // Drive, Booster, Chassis, Body
inline constexpr std::array<int, kLeagues> kLevelCap = {5, 10, 15, 20};   // the most a level counts for in a league
// tickets for the step from level n to n + 1
constexpr int LevelCost(int n) { return 2 + n; }
// What a counted level does, as a factor on the machine's own stat (the mode writes base x factor at the start).
inline constexpr double kSpeedPerLevel = 0.005;          // Drive: seat.stat.max_speed
inline constexpr double kAccelPerLevel = 0.010;          // Drive: seat.stat.accel
inline constexpr double kBoostStrengthPerLevel = 0.012;  // Booster: seat.stat.boost_strength
inline constexpr double kBoostLengthPerLevel = 0.010;    // Booster: seat.stat.boost_length
inline constexpr double kGripPerLevel = 0.012;           // Chassis: seat.stat.grip
inline constexpr double kTurnPerLevel = 0.006;           // Chassis: seat.stat.turn
inline constexpr double kBodyPerLevel = 0.015;           // Body: seat.stat.body, the damage a hit does, falls by this
inline constexpr int kEnergyPerLevel = 2;                // Body: seat.max_energy over 100

// ---- wear: a machine's condition, 100 new ------------------------------------------------------------------------
inline constexpr int kWearLeast = 6, kWearMost = 12;     // lost a race, before the workshop
inline constexpr int kConditionFloor = 20;
// a worn machine keeps this share of its levels at condition 0, all of them at 100
inline constexpr double kWornShare = 0.5;
inline constexpr int kRepairPointsPerTicket = 20;
// a machine's form on the day: its speed and acceleration by up to this, either way
inline constexpr double kForm = 0.004;

// ---- a race's money ----------------------------------------------------------------------------------------------
inline constexpr std::array<int, kLeagues> kEntryFee = {1, 2, 3, 4};          // a race, for the team
// the sponsors' money a race, whatever the result: a team at the back still moves on
inline constexpr std::array<int, kLeagues> kSponsor = {3, 5, 7, 10};
inline constexpr std::array<int, kLeagues> kPrizeForWin = {6, 9, 13, 18};     // a machine's prize for first place
// a machine's prize for a place: the winner's x ((seats - place) / (seats - 1)) squared, rounded
constexpr int Prize(int league, int place)
{
  const int n = kSeats - place;
  return (kPrizeForWin[league] * n * n * 2 + (kSeats - 1) * (kSeats - 1)) / (2 * (kSeats - 1) * (kSeats - 1));
}
inline constexpr std::array<int, kLeagues> kChampionBonus = {15, 25, 40, 60};
inline constexpr std::array<int, kLeagues> kPromotionBonus = {8, 12, 20, 0};  // places 2 and 3 (nothing above Master)
// a machine's points for a place, 1 first
inline constexpr std::array<int, kSeats> kPoints = {25, 20, 16, 13, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1,
                                                    0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0};

// ---- the home track's stands -------------------------------------------------------------------------------------
inline constexpr int kStands = 4;                        // Standing, Seats, Roofed, Lounges
inline constexpr int kBlocksMost = 10;                   // blocks of a kind (a block: 1000 places)
inline constexpr std::array<int, kStands> kStandCost = {5, 8, 13, 25};        // tickets a block
inline constexpr std::array<int, kStands> kStandIncome = {4, 6, 9, 16};       // tickets a block, a full home race
inline constexpr std::array<int, kStands> kStandUpkeep = {1, 1, 2, 4};        // tickets a block, each home race
inline constexpr std::array<int, kStands> kStandLeague = {0, 0, 1, 2};        // the league a kind needs
// the share of the places sold at a home race, in percent: by the team's place in the table and its league
constexpr int Attendance(int league, int table_place)
{
  const int a = 40 + 3 * (kTeams - table_place) + 5 * league;
  return a > 100 ? 100 : a;
}

// ---- the home track's buildings ----------------------------------------------------------------------------------
inline constexpr int kBuildings = 3;                     // Pits, Workshop, Wind tunnel
inline constexpr std::array<int, kBuildings> kBuildingLevels = {3, 3, 2};
inline constexpr std::array<int, kBuildings> kBuildingLeague = {0, 0, 2};     // the wind tunnel from Expert
inline constexpr std::array<std::array<int, 3>, kBuildings> kBuildingCost = {{{8, 14, 22}, {8, 14, 22}, {30, 45, 0}}};
inline constexpr int kPitEnergyPerLevel = 8;             // Pits: energy at each lap's line of a home race
inline constexpr int kWorkshopWearPercent = 20;          // Workshop: this much less wear a level
inline constexpr int kWindTunnelCap = 1;                 // Wind tunnel: the league's level cap raised by this a level

// ---- the other teams ---------------------------------------------------------------------------------------------
// A league's fourteen rivals stand in five classes, the weakest at the league's floor (its cap - 5) and the strongest
// a level under the cap; each area's level is its class's, one up or down.
inline constexpr int kRivalClasses = 5;
inline constexpr int kRivalGrowthPercent = 15;           // a rival's chance of one more level after a race

// ---- an online race's tickets ------------------------------------------------------------------------------------
// humans racing: n; place among them: 1 first. A win among thirty pays kOnlineWinOfThirty, and every place pays by
// the players it beat: 12 x (n - place) / 29, rounded; a win pays 1 at least. So a duel's win is 1 ticket and a full
// race's 12, and the middle of a field still earns (the first form, squared in the place, paid the project's own 117
// recorded races 39 tickets in all: too little to be a reason to race).
inline constexpr int kOnlineWinOfThirty = 12;
constexpr int OnlinePayout(int humans, int place)
{
  if (humans < 2 || place < 1 || place > humans)
    return 0;
  const int t = (kOnlineWinOfThirty * (humans - place) * 2 + (kSeats - 1)) / (2 * (kSeats - 1));
  return place == 1 && t < 1 ? 1 : t;
}

// ---- a tip on one's own online race ------------------------------------------------------------------------------
inline constexpr int kTips = 3;                          // Win, Podium, Top half
inline constexpr int kStakeLeast = 1, kStakeMost = 10;
// the places a tip covers in a field of n humans; 0: the tip cannot be made in such a field (it is given back)
constexpr int TipPlaces(int tip, int humans)
{
  const int k = tip == 0 ? 1 : tip == 1 ? 3 : humans / 2;
  return humans >= 2 && k >= 1 && k < humans ? k : 0;
}
// what a tip that came in pays, the stake included: stake x n / places covered, the fair odds between equals
constexpr int TipReturn(int tip, int humans, int stake)
{
  const int k = TipPlaces(tip, humans);
  return k == 0 ? stake : stake * humans / k;
}
}  // namespace manager::balance
