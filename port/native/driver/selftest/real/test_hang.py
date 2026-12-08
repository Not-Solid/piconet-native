# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A game that hangs mid-test (APP_TEST_HANG, app_hang.c): the game's hang event cuts the client's watchdog, the game is
ended by its PID, and the failure names the dump."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from helpers import fails, has  # noqa: E402
from piconet_driver import GameHung  # noqa: E402

START = {'env': {'APP_TEST_HANG': '150'}, 'pictures': 'off'}


def test_hang_is_cut_ended_and_dumped(game):
    t0 = time.monotonic()
    e = fails(GameHung, game.wait, still=36000, frames=600)     # (watchdog 20 s + 0.05 s a frame = 50 s)
    took = time.monotonic() - t0
    print(f'    after {took:.1f} s, the failure as it prints:\n'
          + '\n'.join('      ' + l for l in e.message.splitlines()[:6]))
    has(e.message, 'the game stopped answering', 'The game said it hung', 'ended by PID')
    assert took < 45, f'the hang event did not cut the 50 s watchdog: {took:.1f} s'
    end = e.facts.get('end') or {}
    assert end.get('gone') and (end.get('win') or {}).get('gone', True), end
    if game.hello['platform'] == 'windows':
        has(e.message, '.dmp')
    game.failed = False                          # (the hang was this test's own doing)
