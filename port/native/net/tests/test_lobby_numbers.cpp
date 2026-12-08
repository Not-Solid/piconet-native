// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// lobby_numbers.cpp's own cases (no vectors): a lobby keeps its number while earlier ones empty (REPORT B3: "LOBBY 3",
// then 2, then 1 in one lobby), a new lobby takes the lowest free number, the player's own lobby is numbered before any
// status lists it and is never forgotten while it is theirs; the server's number, when it says one, is the one shown
// (the same for every player), else this game's own.
//   test_lobby_numbers
#include <cstdio>

#include "lobby_numbers.h"

namespace
{
int failed = 0, passed = 0;

void Expect(bool ok, const char* what)
{
  if (ok)
    ++passed;
  else
    ++failed, std::printf("test_lobby_numbers: FAILED: %s\n", what);
}
}  // namespace

int main()
{
  using fzgx::net::LobbyNumbers;
  {   // the list's order numbers new lobbies; an earlier lobby emptying changes no later one's number
    LobbyNumbers n;
    n.Status({"a", "b", "c"}, "c");
    Expect(n.Number("a") == 1 && n.Number("b") == 2 && n.Number("c") == 3, "three lobbies numbered 1 2 3 in the list's order");
    n.Status({"b", "c"}, "c");
    Expect(n.Number("c") == 3 && n.Number("b") == 2 && n.Number("a") == 0, "a gone: b and c keep 2 and 3, a forgotten");
    n.Status({"c"}, "c");
    Expect(n.Number("c") == 3, "b gone too: c is still 3 (the report's LOBBY 3, 2, 1 is gone)");
    n.Status({"c", "d"}, "c");
    Expect(n.Number("d") == 1, "a new lobby takes the lowest number no lobby holds now (1)");
    n.Status({"e", "c", "d"}, "c");
    Expect(n.Number("e") == 2 && n.Number("c") == 3 && n.Number("d") == 1, "the next new one takes 2, listed first or not");
    n.Status({"e", "c", "d", "f"}, "c");
    Expect(n.Number("f") == 4, "the next past every number held: 4");
  }
  {   // the player's own lobby: numbered when its id is known, before a status lists it; kept while it is theirs
    LobbyNumbers n;
    n.Status({"a", "b"}, "");
    Expect(n.Of("new") == 3, "the own lobby, unlisted yet: its number at once (3, past a and b)");
    Expect(n.Of("new") == 3, "asked again: the same number");
    n.Status({"a", "b"}, "new");
    Expect(n.Number("new") == 3, "a status that does not list the own lobby yet keeps its number");
    n.Status({"b", "new"}, "new");
    Expect(n.Number("new") == 3 && n.Number("b") == 2, "listed now: still 3");
    n.Status({"b", "new"}, "");
    Expect(n.Number("new") == 3, "left but still listed: kept");
    n.Status({"b"}, "");
    Expect(n.Number("new") == 0, "left and no longer listed: forgotten");
    Expect(n.Of("") == 0 && n.Size() == 1, "an empty id has no number and takes none");
  }
  {   // only an answered status forgets: no status, nothing changes (the caller calls Status only for a taken one)
    LobbyNumbers n;
    Expect(n.Of("x") == 1 && n.Of("y") == 2, "two lobbies known with no status: 1 and 2");
    Expect(n.Number("x") == 1 && n.Number("z") == 0, "Number never gives one");
    n.Status({}, "y");
    Expect(n.Number("x") == 0 && n.Number("y") == 2, "an empty list forgets all but the own lobby, which keeps 2");
    Expect(n.Of("z") == 1, "the freed 1 is taken again");
  }
  {   // Shown: the server's number when it says one, else this game's own (a server from before says none)
    LobbyNumbers n;
    n.Status({"a", "b"}, "");
    Expect(n.Shown("b", 5) == 5 && n.Number("b") == 2, "the server says 5: 5 is shown, this game's own 2 unchanged");
    Expect(n.Shown("b", std::nullopt) == 2, "the server says none: this game's own (2)");
    Expect(n.Shown("b", 0) == 2 && n.Shown("b", -1) == 2, "a number below 1 is no number: this game's own");
    Expect(n.Shown("c", 1) == 1 && n.Number("c") == 0, "the server's number gives this game's map nothing");
    Expect(n.Shown("c", std::nullopt) == 3, "none said for a new id: this game's own, given now (3)");
  }
  std::printf("test_lobby_numbers: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
