// team.cpp: the ledger, and what the player does with the team between races: develop, repair, build.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <algorithm>

#include "manager/manager.h"
#include "names.h"

namespace manager
{
bool Book(Save* s, int amount, const std::string& reason)
{
  if (s->tickets + amount < 0)
    return false;
  s->tickets = std::min(s->tickets + amount, balance::kTicketsMost);
  s->ledger.push_back({s->season, s->race, amount, s->tickets, reason});
  if (s->ledger.size() > static_cast<size_t>(balance::kLedgerKept))
    s->ledger.erase(s->ledger.begin(), s->ledger.end() - balance::kLedgerKept);
  return true;
}

namespace
{
Answer No(const std::string& text) { return {false, text}; }
Answer Yes(const std::string& text) { return {true, text}; }
std::string Tickets(int n) { return std::to_string(n) + (n == 1 ? " ticket" : " tickets"); }
Answer Short(const Save& s, int cost)
{
  return No("That costs " + Tickets(cost) + " and the team has " + std::to_string(s.tickets) + ".");
}
}  // namespace

int LevelCap(const Save& s)
{
  return balance::kLevelCap[s.league] + balance::kWindTunnelCap * s.buildings[kWindTunnel];
}

int DevelopCost(const Save& s, int area)
{
  if (area < 0 || area >= kAreas)
    return -1;
  const int level = s.teams[0].level[area];
  return level >= LevelCap(s) ? -1 : balance::LevelCost(level);
}

Answer Develop(Save* s, int area)
{
  if (area < 0 || area >= kAreas)
    return No("There is no such area.");
  if (s->pending.open)
    return No("A race is written and waits for its result: develop after it.");
  const int cost = DevelopCost(*s, area);
  if (cost < 0)
    return No(std::string(AreaName(area)) + " is at the " + LeagueName(s->league) + " league's cap of " +
              std::to_string(LevelCap(*s)) + ".");
  if (!Book(s, -cost, std::string("Development: ") + AreaName(area) + " to level " +
                          std::to_string(s->teams[0].level[area] + 1)))
    return Short(*s, cost);
  ++s->teams[0].level[area];
  return Yes(std::string(AreaName(area)) + " is now level " + std::to_string(s->teams[0].level[area]) + " (" +
             Tickets(cost) + ").");
}

int RepairCost(const Save& s, int car)
{
  if (car < 0 || car >= kCars)
    return 0;
  const int missing = 100 - s.teams[0].condition[car];
  return (missing + balance::kRepairPointsPerTicket - 1) / balance::kRepairPointsPerTicket;
}

Answer Repair(Save* s, int car)
{
  if (car < 0 || car >= kCars)
    return No("There is no such machine.");
  if (s->pending.open)
    return No("A race is written and waits for its result: repair after it.");
  const int cost = RepairCost(*s, car);
  if (cost == 0)
    return No("Machine " + std::to_string(car + 1) + " is as new.");
  if (!Book(s, -cost, "Repair: machine " + std::to_string(car + 1)))
    return Short(*s, cost);
  s->teams[0].condition[car] = 100;
  return Yes("Machine " + std::to_string(car + 1) + " is as new again (" + Tickets(cost) + ").");
}

Answer BuildStand(Save* s, int stand, int blocks)
{
  if (stand < 0 || stand >= kStands)
    return No("There is no such stand.");
  if (blocks < 1)
    return No("A block at the least.");
  if (s->league < balance::kStandLeague[stand])
    return No(std::string(StandName(stand)) + " can be built from the " + LeagueName(balance::kStandLeague[stand]) +
              " league on.");
  if (s->stands[stand] + blocks > balance::kBlocksMost)
    return No("The home track holds " + std::to_string(balance::kBlocksMost) + " blocks of a kind, and " +
              std::to_string(s->stands[stand]) + " stand.");
  const int cost = balance::kStandCost[stand] * blocks;
  if (!Book(s, -cost, std::string("Stands: ") + std::to_string(blocks) + " x " + StandName(stand)))
    return Short(*s, cost);
  s->stands[stand] += blocks;
  return Yes(std::to_string(blocks) + (blocks == 1 ? " block" : " blocks") + " of " + StandName(stand) + " built (" +
             Tickets(cost) + "): the home track now holds " + std::to_string(Places(*s)) + " places.");
}

int UpgradeCost(const Save& s, int building)
{
  if (building < 0 || building >= kBuildings || s.buildings[building] >= balance::kBuildingLevels[building] ||
      s.league < balance::kBuildingLeague[building])
    return -1;
  return balance::kBuildingCost[building][s.buildings[building]];
}

Answer Upgrade(Save* s, int building)
{
  if (building < 0 || building >= kBuildings)
    return No("There is no such building.");
  if (s->buildings[building] >= balance::kBuildingLevels[building])
    return No(std::string("The ") + BuildingName(building) + " is at its most.");
  if (s->league < balance::kBuildingLeague[building])
    return No(std::string("The ") + BuildingName(building) + " can be built from the " +
              LeagueName(balance::kBuildingLeague[building]) + " league on.");
  const int cost = UpgradeCost(*s, building);
  if (!Book(s, -cost, std::string("Building: ") + BuildingName(building) + " to level " +
                          std::to_string(s->buildings[building] + 1)))
    return Short(*s, cost);
  ++s->buildings[building];
  return Yes(std::string(BuildingName(building)) + " is now level " + std::to_string(s->buildings[building]) + " (" +
             Tickets(cost) + ").");
}

int Places(const Save& s)
{
  int blocks = 0;
  for (int b : s.stands)
    blocks += b;
  return blocks * 1000;
}

std::vector<int> Table(const Save& s)
{
  std::vector<int> order(s.teams.size());
  for (size_t i = 0; i < order.size(); ++i)
    order[i] = static_cast<int>(i);
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
    const Team& x = s.teams[a];
    const Team& y = s.teams[b];
    if (x.points != y.points)
      return x.points > y.points;
    const int bx = x.best == 0 ? kSeats + 1 : x.best, by = y.best == 0 ? kSeats + 1 : y.best;
    return bx < by;   // then the team's number: the sort is stable
  });
  return order;
}

int TablePlace(const Save& s, int team)
{
  const std::vector<int> order = Table(s);
  for (size_t i = 0; i < order.size(); ++i)
    if (order[i] == team)
      return static_cast<int>(i) + 1;
  return 0;
}
}  // namespace manager
