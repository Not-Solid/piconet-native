# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""PROPOSED land gate (not in land-gates.txt): the start check as a player asserts the start report (the review of
2026-11-20, "Start check as a player"). One hidden start with APP_TEST_START_AS_PLAYER=1 (a player's decisions, the
window hidden); every unit says a row, and no decision of a player's start is cut by the hidden switch:
  port/native/driver/drive run port/native/driver/tests/real/test_gate_as_player.py --exe EXE --pictures off
Its line for land-gates.txt (the game takes the run gate shared, as every test game; start-check.sh holds it only
around its own runs, so the two never wait on each other):
  start-report  port/native/driver/drive run port/native/driver/tests/real/test_gate_as_player.py --exe @EXE@ --pictures off
"""

UNITS = ('run', 'window', 'sound', 'pads', 'disc', 'paths', 'layout', 'updates', 'discord', 'lobby', 'mods', 'driver')
START = {'env': {'APP_TEST_START_AS_PLAYER': '1'}, 'pictures': 'off'}


def test_start_as_player_says_a_players_decisions(game):
    if game.hello['platform'] != 'windows':
        print('    (the start check is a Windows gate: a hidden Linux start is headless; tests/real/test_start_report.py '
              'holds Linux)')
        return
    game.wait(still=30, frames=1800)
    r = game.report()
    by = {row['unit']: row for row in r}
    assert not [u for u in UNITS if u not in by], f'units with no row: {[u for u in UNITS if u not in by]}'
    for row in r:                                    # (the hidden switch decided nothing: they are set aside)
        assert 'a hidden run' not in row['why'], f'{row["unit"]} was decided by the hidden switch: {row}'
    assert by['run']['decided'] == "a player's start" and 'APP_TEST_START_AS_PLAYER' in by['run']['why']
    assert by['pads']['decided'] == 'virtual only' and 'APP_TEST_START_AS_PLAYER' in by['pads']['why']
    # updates: the player's rules up to the feed (a landing's build is no Velopack copy: "not an installed copy";
    # a package's: "on by a player's start's rules ... never takes the real feed")
    assert by['updates']['decided'] == 'off' and ('not an installed copy' in by['updates']['why']
                                                  or "on by a player's start's rules" in by['updates']['why']), by['updates']
    # Discord: by the player's rules (showOnDiscord), never linked in a test
    assert "on by a player's start's rules" in by['discord']['why'], by['discord']
    # the lobby: by the package rule, not by the hidden switch
    assert by['lobby']['decided'] in ('none', 'official'), by['lobby']
    assert by['window']['decided'] == 'hidden' and by['driver']['decided'] == 'attached'
