// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModePackage.cs's match start (Start, ValuesRefusal, LapsFor; ModeStart and its JSON), ModeTerms.cs (a mode's terms
// for the lobby: ModeTerms, ModeTeams), ModeMachines.cs (Of) and the bits of the protocol they use (SettingRange,
// CpuFillMode, CourseSelectMode, LobbyRules' keys). Free functions over the compiler's ModePackage (owner: terms.cpp,
// start.cpp). What the C# throws (ArgumentException and the like) is a ModeInternalError of that name and message.
#pragma once

#include <functional>

#include "package.h"

namespace fzmode {

// ---- Messages.cs ----
enum class CpuFillMode { Vote = 0, Always = 1, Never = 2 };
enum class CourseSelectMode { Vote = 0, Random = 1, Fixed = 2 };
const char* EnumName(CpuFillMode v);

// ---- CustomLobbies.cs's LobbyRules keys ----
namespace LobbyRules {
inline const char* const SettingHighKey = "machine-setting-high";
inline const char* const TeamsKey = "teams";
inline const char* const FixedCourseKey = "course-select-course";
}  // namespace LobbyRules

// ---- SettingRange.cs (GameFacts.Limits.SettingMax 100) ----
struct SettingRange {
    int Low, High;
    static constexpr int SettingMax = 100;
    static SettingRange Free() { return {0, SettingMax}; }
};

// ---- ModeMachines.cs ----
enum class ModeMachineWay { Fixed, Random, RandomEach, BySeat, ByTeam, ByPlace };
const char* EnumName(ModeMachineWay v);
struct ModeMachineRule {
    ModeMachineWay Way;
    std::vector<int> Entries;
};
namespace ModeMachines {
// (Own and Random: package.h) The machine of each seat (null: the racer's own choice).
std::vector<std::optional<int>> Of(const ModeMachineRule& rule, int seats, const std::optional<std::vector<int>>& teams,
                                   const std::optional<std::vector<std::optional<int>>>& places, const std::vector<int>& allowed,
                                   const std::function<int(int)>& draw);
}  // namespace ModeMachines

// ---- ModePackage's match start ----
struct ModeStart {
    std::string Package;  // base64
    std::string Hash;
    int Api;
    std::vector<int> Params;
    std::optional<std::vector<int>> Teams;
};
// ModeStart.ToJson(): System.Text.Json with ControlProtocol.Json (web defaults, nulls left out), its default encoder.
std::string ToJson(const ModeStart& start);
std::string Base64(const std::vector<uint8_t>& bytes);
// ModePackage.LapsFor, ValuesRefusal, Start.
std::optional<int> LapsFor(const ModePackage& mode, int course, const std::optional<std::vector<int>>& values = std::nullopt);
std::optional<std::string> ValuesRefusal(const ModePackage& mode, const std::vector<int>& values);
ModeStart Start(const ModePackage& mode, const std::optional<std::vector<int>>& values = std::nullopt,
                const std::optional<std::vector<int>>& teams = std::nullopt);

// ---- ModeTerms.cs ----
struct ModeTerms {
    bool Solo = false;
    bool CpusAllowed = false;
    bool CpusAlways = false;
    CpuFillMode CpuFill() const { return CpusAlways ? CpuFillMode::Always : CpusAllowed ? CpuFillMode::Vote : CpuFillMode::Never; }
    static constexpr int LapsByCourse = -1;
    std::optional<int> LapsAll;
    std::optional<int> LapsElse;
    std::map<int, int> LapsTable;
    std::optional<int> CpuLevel;
    std::optional<bool> BoostStart;
    int FinishLimit = 0;
    std::optional<int> MinesRespawn;
    std::optional<int> Course;
    std::optional<std::vector<int>> Courses;
    struct Range {
        int Least, Most;
    };
    std::optional<Range> Racers;
    std::optional<std::vector<int>> Machines;
    bool CustomsOff = false;
    std::optional<ModeMachineRule> MachineRule;
    std::optional<SettingRange> Setting;
    std::optional<std::string> Pack = std::string();  // null: the file's (a parameter's "file" choice)
    std::optional<bool> MixedPacks;
    std::optional<Range> Teams;
    std::optional<int> Laps(int course) const;
    static constexpr int GameLaps = 3;
    static constexpr int GameCpuLevel = 3;
    bool PackFromFile = false;
    std::optional<int> PackParam;
    // the file states its pack itself (`stats "NAME"`, `stats stock`): not a parameter's choice, not left unsaid
    bool PackStated = false;
    // (C# Dictionary, in its insertion order)
    std::vector<std::pair<std::string, int>> Rules() const;
    int TeamCount(int lobbyTeams) const;
    std::optional<std::string> Refusal(int racers, int teamsHeld) const;

    static ModeTerms Of(const ModePackage& mode, const std::optional<std::vector<int>>& parameters = std::nullopt);
};

namespace ModeTeams {
constexpr int Least = 2;
constexpr int Most = ModeWords::Teams;
std::string Word(int team);
std::string Said(const std::optional<std::vector<int>>& teams, int seat);
int Kept(int value);
std::optional<std::vector<int>> Assign(const std::vector<std::optional<int>>& chosen, int teams);
}  // namespace ModeTeams

}  // namespace fzmode
