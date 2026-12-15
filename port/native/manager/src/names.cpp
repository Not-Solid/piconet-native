// names.cpp: the words the manager shows, the courses and machines by the mode language's names, and the rivals'
// names (made up for this game: none is a team or a person of the game's own).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "names.h"

#include <array>

namespace manager
{
namespace
{
// The 26 cup courses of the pool (external/protocol MODE-REFERENCE.md "Courses and machines"; the four story stages
// are left out). tests/run.sh compiles a race on each, so a name the compiler does not know fails there.
constexpr std::array<Course, 26> kCourses = {{
    {1, "Mute City: Twist Road"},          {3, "Mute City: Serial Gaps"},
    {5, "Aeropolis: Multiplex"},           {7, "Port Town: Aero Dive"},
    {8, "Lightning: Loop Cross"},          {9, "Lightning: Half Pipe"},
    {10, "Green Plant: Intersection"},     {11, "Green Plant: Mobius Ring"},
    {13, "Port Town: Long Pipe"},          {14, "Big Blue: Drift Highway"},
    {15, "Fire Field: Cylinder Knot"},     {16, "Casino Palace: Split Oval"},
    {17, "Fire Field: Undulation"},        {21, "Aeropolis: Dragon Slope"},
    {24, "Cosmo Terminal: Trident"},       {25, "Sand Ocean: Lateral Shift"},
    {26, "Sand Ocean: Surface Slide"},     {27, "Big Blue: Ordeal"},
    {28, "Phantom Road: Slim-Line Slits"}, {29, "Casino Palace: Double Branches"},
    {31, "Aeropolis: Screw Drive"},        {32, "Outer Space: Meteor Stream"},
    {33, "Port Town: Cylinder Wave"},      {34, "Lightning: Thunder Road"},
    {35, "Green Plant: Spiral"},           {36, "Mute City: Sonic Oval"},
}};

// The 41 machines, by their numbers (the same page).
constexpr std::array<const char*, 41> kMachines = {
    "Red Gazelle",   "White Cat",       "Golden Fox",      "Iron Tiger",       "Fire Stingray", "Wild Goose",
    "Blue Falcon",   "Deep Claw",       "Great Star",      "Little Wyvern",    "Mad Wolf",      "Super Piranha",
    "Death Anchor",  "Astro Robin",     "Big Fang",        "Sonic Phantom",    "Green Panther", "Hyper Speeder",
    "Space Angler",  "King Meteor",     "Queen Meteor",    "Twin Noritta",     "Night Thunder", "Wild Boar",
    "Blood Hawk",    "Wonder Wasp",     "Mighty Typhoon",  "Mighty Hurricane", "Crazy Bear",    "Black Bull",
    "Dark Schneider", "Fat Shark",      "Cosmic Dolphin",  "Pink Spider",      "Magic Seagull", "Silver Rat",
    "Spark Moon",    "Bunny Flash",     "Groovy Taxi",     "Rolling Turtle",   "Rainbow Phoenix"};

constexpr std::array<const char*, 48> kRivals = {
    "Aurora Works",     "Kessel Dynamics",  "Halcyon Racing",  "Ninth Orbit",      "Brightwater GP",  "Tandem Forge",
    "Lowlight Motors",  "Vantage Seven",    "Corsair Lane",    "Meridian Speed",   "Oxide Union",     "Greyline Racing",
    "Solstice Drive",   "Harbour Eleven",   "Quarry Road",     "Nimbus Circuit",   "Ember Yard",      "Paragon Works",
    "Tessellate GP",    "Northgate Racing", "Fathom Engines",  "Cinder Block",     "Longshore Speed", "Radial Nine",
    "Kite & Anvil",     "Sundial Motors",   "Overpass Racing", "Marrow Works",     "Glasshouse GP",   "Tidewater Forge",
    "Halfmoon Drive",   "Static Field",     "Outer Ring",      "Pennant Racing",   "Coldharbour",     "Lantern Works",
    "Signal Hill",      "Brass Tack Racing", "Windrow Speed",  "Understory GP",    "Foundry Lane",    "Aperture Racing",
    "Saltmarsh Motors", "Keystone Orbit",   "Driftwood GP",    "Second Sun",       "Ironbridge",      "Plainsong Racing"};
}  // namespace

const char* LeagueName(int league)
{
  constexpr std::array<const char*, kLeagues> names = {"Novice", "Standard", "Expert", "Master"};
  return league >= 0 && league < kLeagues ? names[league] : "?";
}
const char* AreaName(int area)
{
  constexpr std::array<const char*, kAreas> names = {"Drive", "Booster", "Chassis", "Body"};
  return area >= 0 && area < kAreas ? names[area] : "?";
}
const char* StandName(int stand)
{
  constexpr std::array<const char*, kStands> names = {"Standing", "Seats", "Roofed", "Lounges"};
  return stand >= 0 && stand < kStands ? names[stand] : "?";
}
const char* BuildingName(int building)
{
  constexpr std::array<const char*, kBuildings> names = {"Pits", "Workshop", "Wind tunnel"};
  return building >= 0 && building < kBuildings ? names[building] : "?";
}
const char* TipName(int tip)
{
  constexpr std::array<const char*, balance::kTips> names = {"Win", "Podium", "Top half"};
  return tip >= 0 && tip < balance::kTips ? names[tip] : "?";
}

int CourseCount() { return static_cast<int>(kCourses.size()); }
const char* CourseName(int i) { return i >= 0 && i < CourseCount() ? kCourses[i].name : "?"; }
int CourseNumber(int i) { return i >= 0 && i < CourseCount() ? kCourses[i].number : -1; }
int CourseByName(const std::string& name)
{
  for (int i = 0; i < CourseCount(); ++i)
    if (name == kCourses[i].name)
      return i;
  return -1;
}
int MachineCount() { return static_cast<int>(kMachines.size()); }
const char* MachineName(int i) { return i >= 0 && i < MachineCount() ? kMachines[i] : "?"; }
int MachineByName(const std::string& name)
{
  for (int i = 0; i < MachineCount(); ++i)
    if (name == kMachines[i])
      return i;
  return -1;
}
int RivalNameCount() { return static_cast<int>(kRivals.size()); }
const char* RivalName(int i) { return kRivals[static_cast<size_t>(i) % kRivals.size()]; }
}  // namespace manager
