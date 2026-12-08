// What comes from a coordinator, checked before the native program keeps or shows any of it: Launcher.Core's
// ServerMessages (piconet-launcher net/src/Launcher.Core/Inbound/ServerMessages.cs, 0.6.5), ported. A coordinator
// passes on what players send it and a server can be anyone's computer, so nothing in a message is taken as given: a
// message is made whole where that loses nothing (a player with no colour is grey, a name with no text is empty) and
// dropped where it cannot be (a race with no set-up). The messages are protocol/messages.toml's
// (lobby_messages.g.h); a member C# holds null is one with its bit in wire_absent, as C# reads it.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "lobby_messages.g.h"

namespace fzgx::net
{

// The longest message a coordinator may send (a lobby of 30 with its race is about 8 KiB).
inline constexpr std::size_t kMaxMessageBytes = 1u << 20;
inline constexpr int kMaxRelays = 16, kMaxChatLength = 500, kMostMuteSeconds = 7 * 24 * 3600, kMaxPlayers = 1'000'000,
                     kMaxVoteOptions = 16, kMaxNameLength = 40, kMaxSeats = 30, kMaxMembers = 2 * kMaxSeats,
                     kMostKeptNotices = 100;   // (Launcher.Core NoticeLog.Most)

// The message of a text from the coordinator, checked; nothing when it is no message, one this program does not know,
// or one that cannot be used.
std::optional<lobby::ServerMessage> CheckedMessage(std::string_view text);
std::optional<lobby::ServerMessage> Checked(lobby::ServerMessage message);

// Text a player or a server wrote, as it is shown: no control characters and none of the marks that turn the reading
// direction around, cut to `length` UTF-16 units (C#'s; a pair that does not fit whole is left out).
std::string Shown(std::string_view text, int length);

// A tag as a player's (four of PlayerTags' alphabet), else none.
bool IsTag(std::string_view tag);
std::optional<std::string> Tag(const std::optional<std::string>& tag);

// Machines.Has: a stock machine's id, 0 to 40.
inline bool IsMachine(int id) { return id >= 0 && id < 41; }

// CustomMachine.Checked: the machine when the game can build it, else none (the seat races its stock machine).
std::optional<lobby::CustomMachine> CheckedCustom(const std::optional<lobby::CustomMachine>& machine);

// SettingRange: sound (0 <= low <= high <= 100), and a setting brought into it.
inline bool IsSound(const lobby::SettingRange& r) { return r.low >= 0 && r.low <= r.high && r.high <= 100; }
inline int Clamp(const lobby::SettingRange& r, int setting) { return setting < r.low ? r.low : setting > r.high ? r.high : setting; }

// Notices.Known: one of the four tiers.
bool IsNoticeLevel(std::string_view level);

// The players' list (PlayersList, PlayersChanged) for the PLAYERS tab. Not a port: Launcher.Core 0.6.5 keeps none and
// drops both (Checked does too, as C# does). This program's own rule, in the checks' manner: a player with no id is
// dropped, a name is shown text (kMaxNameLength), a tag only one a tag can be (else ""), a status one of
// ListedPlayer's four (else "online"), a lobby's id shown text; a message at most kMostListed players a list. Anything
// else: nothing.
inline constexpr int kMostListed = 5000;
std::optional<lobby::ServerMessage> CheckedPlayers(lobby::ServerMessage message);

// The emblems' own (this program's, beside the C#-held checks: 0.6.5's launcher knows none): a picture's name (the
// SHA-256 of its 8192 bytes, 64 lowercase hex digits), and a picture's base64 as EmblemPicture carries it (exactly one
// 64 x 64 RGB5A3 picture). A lobby's players' and a race's seats' emblems are checked by Checked (Online.Protocol
// Emblems.Checked: the valid ones of the first four).
bool IsEmblemName(const std::string& name);
bool IsEmblemPicture(const std::string& base64);

// A coordinator's public status (GET /api/status), checked as Launcher.Core's ServerMessages.Checked(ServiceStatus)
// checks it before the Play page lists it; nothing when it is no status.
std::optional<lobby::ServiceStatus> CheckedStatus(std::string_view json);
}  // namespace fzgx::net
