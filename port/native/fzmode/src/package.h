// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModePackage.cs (the package written, its hash and share code; the tag/say/results/stats helpers), ModeParams.cs,
// ModeLevels.cs, ModeMachines.cs's constants, ModeCode.cs (owner: package.cpp, params.cpp, levels.cpp, code.cpp).
#pragma once

#include "common.h"

namespace fzmode {

// ---- ModeCode.cs ----
struct ModeInstruction {
    int Offset;
    ModeOp Op;
    std::vector<int64_t> Operands;
};
namespace ModeCode {
struct Operand {
    int Bytes;
    bool Signed;
};
const std::vector<Operand>& Operands(ModeOp op);  // empty: none
bool IsJump(ModeOp op);
std::vector<ModeInstruction> Decode(const std::vector<uint8_t>& code);  // throws ModeInternalError("InvalidDataException", ...)
}  // namespace ModeCode

// ---- ModePackage.cs's helpers ----
namespace ModeResultsTitle {
std::optional<std::string> Refusal(const std::string& title, const std::string& word = "results_title");
std::vector<ModeSetupValue> Cells(const std::string& title);
}
namespace ModeStatsPage {
bool Uses(ModeAction action);
}
namespace ModeTagTexts {
std::optional<std::string> Refusal(const std::string& text);
std::vector<ModeSetupValue> Cells(const std::vector<std::string>& texts);
}
namespace ModeTagLooks {
constexpr float DefaultRange = 200.0f, LeastRange = 1.0f, MostRange = 10000.0f;
constexpr float DefaultSizeMin = 0.5f, DefaultSizeMax = 1.2f, LeastSize = 0.1f, MostSize = 5.0f;
inline const ModeTagLookValues Default = {DefaultRange, DefaultSizeMin, DefaultSizeMax};
std::optional<std::string> Refusal(const ModeTagLookValues& look);
std::vector<ModeSetupValue> Cells(const std::vector<ModeTagLookValues>& looks);
}  // namespace ModeTagLooks
namespace ModeSayTexts {
std::optional<std::string> Refusal(const std::string& text);
std::vector<ModeSetupWord> Words(const std::vector<std::string>& texts);
}

// ---- ModeMachines.cs ----
namespace ModeMachines {
constexpr int Own = -1;
constexpr int Random = -2;
}

// ---- ModePackage ----
class ModePackage {
public:
    static constexpr int Format = 1;
    int Api = 0;
    std::string Name;
    std::string Badge;
    std::string About;
    std::vector<ModeParam> Params;
    std::vector<ModeSetupWord> Setups;
    // the coordinator's words, from the compile (not in the bytes)
    std::vector<ModeLobbyWord> LobbyWords;
    std::vector<int> Globals;
    std::vector<int> SeatWords;
    std::vector<int> TeamWords;
    std::vector<ModeRule> Rules;
    std::vector<ModeBoardLine> Board;
    std::vector<uint8_t> Code;
    std::string Source;
    std::vector<uint8_t> Write() const;
    static std::string Hash(const std::vector<uint8_t>& package);  // lower-case hex SHA-256
    static std::string ShareCode(const std::string& hash);
};

// ---- ModeLevels.cs ----
namespace ModeLevels {
std::string Version(int ruleSet);
bool TryRuleSet(const std::string& api, int& ruleSet, std::string& refusal);
struct NewerWord {
    std::string What;
    int Since;
};
std::optional<NewerWord> Newer(const ModePackage& package);
}  // namespace ModeLevels

}  // namespace fzmode
