// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// lobby_numbers.h: one number for a lobby's life.
#include "lobby_numbers.h"

#include <set>

namespace fzgx::net
{
void LobbyNumbers::Status(const std::vector<std::string>& listed, const std::string& own)
{
  const std::set<std::string> now(listed.begin(), listed.end());
  for (auto i = numbers_.begin(); i != numbers_.end();)
    i = now.count(i->first) || (!own.empty() && i->first == own) ? std::next(i) : numbers_.erase(i);
  for (const auto& id : listed)
    Of(id);
}

int LobbyNumbers::Of(const std::string& id)
{
  if (id.empty())
    return 0;
  const auto i = numbers_.find(id);
  if (i != numbers_.end())
    return i->second;
  std::set<int> held;
  for (const auto& [_, n] : numbers_)
    held.insert(n);
  int n = 1;
  while (held.count(n))
    ++n;
  numbers_[id] = n;
  return n;
}

int LobbyNumbers::Shown(const std::string& id, const std::optional<std::int32_t>& served)
{
  return served && *served > 0 ? *served : Of(id);
}

int LobbyNumbers::Number(const std::string& id) const
{
  const auto i = numbers_.find(id);
  return i == numbers_.end() ? 0 : i->second;
}
}  // namespace fzgx::net
