// names.h: what names.cpp gives the library's other units beside manager.h's names.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include "manager/manager.h"

namespace manager
{
struct Course
{
  int number;          // the game's course number (a replay's header names the course by it)
  const char* name;    // the mode language's name
};
int CourseNumber(int i);       // -1 out of range
int RivalNameCount();
// a team's name as a mode file's text takes it (1 to 24 printable ASCII characters, no quote or backslash, no space at
// an end) and its tag as the mode language's `tag` takes one (A-Z and 0-9, 1 to 10)
bool ValidName(const std::string& name);
bool ValidTag(const std::string& tag);
// league.cpp: a league's rivals drawn (teams 1 to 14 written over), and a season's calendar
void DrawRivals(Save* s);
void DrawCalendar(Save* s);
const char* RivalName(int i);  // by i modulo the count
}  // namespace manager
