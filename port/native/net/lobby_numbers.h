// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// One number for a lobby's life (lobby-flow REPORT B3): the Quick Play page's rows and hero ("Lobby 3") and the lobby
// page's head ("LOBBY 3") number a lobby by the server's number (LobbyView.number, LobbyState.number: given at the
// lobby's opening, kept for its life, the same for every player, so players can say "lobby 3" to each other), and
// with a server from before, which sends none, by this map: this game's own number, not the lobby's place in the
// server's list (which an earlier lobby emptying lowers), stable for this player but not the same between players.
// Apart from net_lobby.cpp so its tests (tests/test_lobby_numbers.cpp) reach it without the link.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fzgx::net
{
class LobbyNumbers
{
public:
  // An answered status lists `listed` (in its order): every id kept that it no longer lists is forgotten, unless it is
  // `own` (the player's own lobby; empty: none); then each listed id with no number takes one, in the list's order.
  void Status(const std::vector<std::string>& listed, const std::string& own);
  // The number of lobby `id`, given now when it has none (the lowest number no lobby known now holds): the player's own
  // lobby has one from the moment its id is known, before any status lists it. 0 for an empty id.
  int Of(const std::string& id);
  // The number of `id`, 0 when it has none (nothing given).
  int Number(const std::string& id) const;
  // The number lobby `id` is shown by: the server's (`served`) when it says one (above 0), else this game's own (Of).
  int Shown(const std::string& id, const std::optional<std::int32_t>& served);
  void Clear() { numbers_.clear(); }
  std::size_t Size() const { return numbers_.size(); }

private:
  std::map<std::string, int> numbers_;
};
}  // namespace fzgx::net
