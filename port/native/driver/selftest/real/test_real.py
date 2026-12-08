# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The driver against the real program (one game at a time, each under 3 min):
  port/native/driver/drive run port/native/driver/selftest/real [--exe X] [--size 2560x1440] [--owner-data] [--linux]
A start, the pointer and the pad seen in the tree, the quit; the game ended from outside mid-test; the live cap check
counting this test's own game. The pages' own tests are tests/tree/."""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from helpers import fails, has  # noqa: E402
from piconet_driver import GameEnded, StartError, expect, start as st  # noqa: E402

ROWS = ['practice', 'online', 'garage', 'create', 'replays', 'options', 'exit']


def test_start_pointer_pad_quit(game):
    assert game.hello['platform'] in ('windows', 'linux') and game.hello['proto'] == 1
    game.wait(page='main')
    expect(game.rows(under='main')).count(len(ROWS))
    assert [n['id'] for n in game.rows(under='main').nodes()] == [f'main/{k}' for k in ROWS]
    before = [n['rect'] for n in game.rows(under='main').nodes()]
    game.find(id='main/options').click()                     # OPTIONS, by the pointer
    game.wait(page='options')
    expect(game.find(id='options/tabs/display')).visible()
    game.pad(1).press('b')                                   # back, by the pad
    game.wait(page='main')
    game.wait(still=10)
    assert [n['rect'] for n in game.rows(under='main').nodes()] == before   # (the page as it was)
    s = game.state()
    assert s.scene.kind in ('menu', 'race', 'replay', 'practice', 'load'), s
    assert game.report()['driver'].decided           # (the start report has the driver's row)
    # (the quit and the end by PID: the runner's close, checked in result.json's "end")


def test_ended_from_outside(game):
    game.wait(still=10, frames=1800)
    pid = game.hello['pid']
    if game.hello['platform'] == 'windows':
        subprocess.run(['powershell.exe', '-NoProfile', '-Command', f'Stop-Process -Id {int(pid)}'], cwd='/',
                       capture_output=True, timeout=60)
    else:
        os.kill(pid, 9)
    e = fails(GameEnded, game.wait, still=36000, frames=36000)
    has(e.message, 'the game ended at frame', 'Exit code')
    game.failed = False                              # (the end was this test's own doing)


def test_cap_check_counts_this_game(game):
    game.wait(still=10, frames=1800)
    if game.hello['platform'] != 'windows':
        return                                       # (tasklist counts Windows games only)
    n, games, lines = st.count_games()
    assert games >= 1 and any(str(game.hello['pid']) in l for l in lines), lines
    e = fails(StartError, st.cap_check, cap=games, wait_s=0)
    has(e.message, 'no game slot', f'DRIVE_GAME_CAP={games}', str(game.hello['pid']))
