# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Determinism of the tree: under the held clock the same steps give the same tree at every step. Run it twice and
compare the two traces' tree files (each step's tree-NNNN.json):
  port/native/driver/drive run port/native/driver/tests/tree/test_held.py --out A
  port/native/driver/drive run port/native/driver/tests/tree/test_held.py --out B
  diff -r A/test_held/test_held_walk B/test_held/test_held_walk -x '*.png' -x '*.log' -x '*.jsonl' -x '*.json' ... (see the
  hand-back: only tree-*.json are compared)
The start: the held clock from the first frame (AURORA_TEST_LOCKSTEP=1, PROTOCOL.md "The clock") and the demo's course
from a fixed seed (--demo-seed 1: a player's start draws it from the clock)."""
from piconet_driver import expect

START = {'env': {'AURORA_TEST_LOCKSTEP': '1'}, 'args': ['--demo-seed', '1']}


def test_held_walk(game):
    game.wait(page='main')
    game.wait(still=30)
    game.tree()
    game.find(id='main/options').press()
    game.wait(page='options')
    game.wait(still=30)
    for tab in ('display', 'graphics', 'game'):
        game.find(id=f'options/tabs/{tab}').click()
        expect(game.find(id=f'options/tabs/{tab}')).state('selected')
        game.wait(still=30)
        game.tree()
    row = game.find(id='options/game/reduced_motion')
    row.set('On')
    expect(row).state('checked')
    game.wait(still=30)
    game.tree()
