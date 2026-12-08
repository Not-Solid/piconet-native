# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The smoke test's page walk, its online part: ONLINE, QUICK PLAY and CUSTOM LOBBIES, each by the player's path and
back, on this PC's own test server (test_lobby.py's, reached with the player's word --lobby ws://127.0.0.1:PORT/ws).
On each: its id, no `unnamed` or `error` node, the focus somewhere; one line a page (test_every_page.py's Walk). The
lobby itself: test_lobby.py.
  port/native/driver/drive run port/native/driver/tests/tree/test_every_page_online.py [--size 2560x1440] [--owner-data]"""
from piconet_driver import expect

from test_every_page import Walk
from test_lobby import ADDRESS, Server

START = {'args': ['--lobby', ADDRESS]}


def test_every_online_page(game):
    w = Walk(game)
    with Server():
        g = game
        w.page('main')
        g.find(id='main/online').press()
        w.page('online')
        g.find(id='online/quick_play').press(frames=1800)            # (disabled while it says Connecting: the game
        g.wait(page='quick', frames=900)                              # started before the server, its retry waits)
        expect(g.find(id='quick/hero/join')).visible(frames=1200)   # (the server's lobby in the list)
        w.check('quick')
        w.back('online')
        g.find(id='online/custom_lobbies').press()
        w.page('custom')
        w.back('online')
        w.back('main')
    print(f'{len(w.seen)} pages walked, frame {game.tree().frame}')
