# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The lobby's Leave hint (B held, 0.6 s: menu_online.c mo_leave_hold) takes the pointer as the pad takes B: the left
button held down on it fills the same hold (its ring; the tree says it as `busy` while it fills) and leaves the lobby
once full; a click alone, a press let go early and a press moved off the hint do nothing. On this PC's own test
server (piconet_driver/lobby.py), never a Fly stack.
  port/native/driver/drive run port/native/driver/tests/bugs/test_lobby_leave_hold.py [--size 2560x1440] [--owner-data]"""
import os

from piconet_driver import expect, locate
from piconet_driver.lobby import LocalServer, address

PORT = int(os.environ.get('BUGS_PORT', '47978'))
# (pictures at a failure only: a step's picture makes its frame some 350 ms long, and the hold counts real seconds)
START = {'args': ['--lobby', address(PORT)], 'pictures': 'fail'}
HOLD = 36          # the hold's 0.6 s in frames at 60 a second
AFTER = 90         # frames waited after a press that must not leave: past the hold's time and its drain


def test_leave_takes_a_held_press(game):
    linux = game.hello.get('platform') == 'linux'
    with LocalServer(PORT, name='driver-bugs-hold', bridge=not linux) as server:
        game.wait(page='main')
        game.find(id='main/online').press()
        game.wait(page='online')
        game.find(id='online/quick_play').press()
        game.wait(page='quick')
        try:
            expect(game.find(id='quick/hero/join')).visible(frames=1200)
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{server.tail()}')
        game.find(id='quick/hero/join').press()
        game.wait(page='lobby', frames=1200)
        game.wait(still=20)
        leave = game.find(id='lobby/hints/b')
        n = leave.node()
        assert n.get('label') == 'Leave' and n.get('hit'), f'the hint Leave has no hit region: {n}'
        x, y = locate.centre(n)
        # a click alone: nothing, past the hold's time
        leave.click()
        game.advance(AFTER)
        assert game.tree().page == 'lobby', game.tree().outline()
        # a press let go as soon as the hold shows (busy): it drains, the lobby stays
        game.mouse.down(x, y)
        expect(leave).state('busy', frames=60)
        game.mouse.up()
        game.wait(until={'node': {'id': 'lobby/hints/b'}, 'not': ['busy']}, frames=60)
        game.advance(AFTER)
        assert game.tree().page == 'lobby', game.tree().outline()
        # a press moved off the hint while held: it drains, the lobby stays
        game.mouse.down(x, y)
        expect(leave).state('busy', frames=60)
        game.mouse.move(x, y - 0.25)
        game.wait(until={'node': {'id': 'lobby/hints/b'}, 'not': ['busy']}, frames=60)
        game.advance(AFTER)
        game.mouse.up()
        assert game.tree().page == 'lobby', game.tree().outline()
        # held for the hold's time: out of the lobby, back to Quick Play
        leave.click(hold=HOLD + 24)
        game.wait(page='quick', frames=600)
