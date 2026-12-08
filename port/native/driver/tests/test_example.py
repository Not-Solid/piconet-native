# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The owner's sketch as a test: the online row, the lobby, its 30 slots. Runs against the fake game here
(`drive run tests/test_example.py --fake`) and, once the game side lands, against the program (no --fake)."""
from piconet_driver import expect


def test_lobby_has_30_slots(game):               # the runner starts a game for each test and always ends it
    game.row("ONLINE").press()                   # find by role and label (case kept), focus it with the pad, A
    game.wait(page="online")                     # frames, never seconds (default 600)
    game.row("QUICK PLAY").click()               # the pointer's path instead
    game.wait(page="lobby")
    assert game.slots().count == 30              # read once; expect(game.slots()).count(30) waits first
    expect(game.find(id="lobby/leave")).focused()
    assert game.state().scene.kind == "menu"
    assert game.report()["updates"].decided == "off"


def test_options_switch_by_pointer(game):
    game.row("OPTIONS").click()                    # the pointer's path
    game.wait(page="options")
    vrr = game.find(id="options/vrr")
    vrr.set("Off")
    expect(vrr).value("Off")
    game.key("Escape")
    game.wait(page="main")
