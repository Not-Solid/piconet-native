# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The lobby, reached as a player reaches it: a player's start words (--lobby ADDRESS), then ONLINE > QUICK PLAY >
JOIN, on a test server of this PC's own (a piconet-service build's Online.Server, started here and
stopped by its own process). Its roster (the player alone: one row, no free seats drawn), the READY pips, the hero card on the way, chat's field and history, the
rules, LEAVE; no hit region left unnamed on Quick Play or the lobby.
  port/native/driver/drive run port/native/driver/tests/tree/test_lobby.py [--size 2560x1440] [--owner-data]
(Why the start words and not Options > Online > Server: Custom: the program links to a server only at its start
(app_main.c official_lobby), and a server set in Options is read there only on a package's player start; a test's game
is no package, so Options' address would never be used. --lobby is the player's own start word for a server, and the
driver's start lets it name only this PC. Typing the address into Options is test_options.py's
test_server_address_typed.)"""
import os

from piconet_driver import expect
from piconet_driver.lobby import LocalServer, address

PORT = int(os.environ.get('TREE_PORT', '47962'))
ADDRESS = address(PORT)
START = {'args': ['--lobby', ADDRESS]}   # (the runner's per-file start options: drive's runner.py)


def Server():
    """the test server on PORT (control) and PORT+1 (relay): piconet_driver/lobby.py's, from its one place
    (TREE_SERVICE: the server and its stat pack); no UDP bridge (these walks race nothing); ended by its own process
    handle, never by name"""
    return LocalServer(PORT, name='driver-tree', laps=1, course=1, vote_seconds=30, choose_seconds=30, bridge=False)


def no_unnamed(game):
    t = game.tree()
    left = [n for n in t.nodes if n.get('role') == 'unnamed']
    assert not left, f'{len(left)} hit regions no node names on page {t.page!r}:\n' + t.outline()


def test_lobby_tree(game):
    with Server() as server:
        game.wait(page='main')
        game.find(id='main/online').press()
        game.wait(page='online')
        expect(game.find(id='online/quick_play')).visible()
        no_unnamed(game)
        game.find(id='online/quick_play').press()
        game.wait(page='quick')
        try:
            expect(game.find(id='quick/hero/join'), ).visible(frames=1200)
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{server.tail()}')
        no_unnamed(game)
        game.find(id='quick/hero/join').press()
        game.wait(page='lobby', frames=1200)
        game.wait(still=20)
        seats = game.all(role='slot', under='lobby/roster')
        assert seats.count == 1, game.tree().outline()   # (the player alone: a free seat draws no row)
        mine = [n for n in seats.nodes() if 'checked' in (n.get('is') or [])]
        assert len(mine) == 1, [n.get('id') for n in mine]
        expect(game.find(id='lobby/ready')).visible()
        expect(game.find(id='lobby/hints/b')).visible()   # LEAVE (B)
        no_unnamed(game)
        game.key('Enter')                                 # the chat's line (a pad's RB)
        expect(game.find(id='chat/field')).visible()
        expect(game.find(id='chat/history')).visible()
        game.wait(still=20)
        no_unnamed(game)


def test_long_chat_history(game):
    """a history longer than its box: the list says every line kept (count) and the oldest drawn (first), and holds
    only the lines drawn"""
    with Server():
        game.wait(page='main')
        game.find(id='main/online').press()
        game.wait(page='online')
        game.find(id='online/quick_play').press()
        game.wait(page='quick')
        expect(game.find(id='quick/hero/join')).visible(frames=1200)
        game.find(id='quick/hero/join').press()
        game.wait(page='lobby', frames=1200)
        lines = 24
        for i in range(lines):
            game.key('Enter')                             # (the line: Enter opens it, Enter sends and closes it)
            field = game.find(id='chat/field')
            field.type(f'line {i + 1}')
            game.key('Enter')
            game.wait(gone={'id': 'chat/field'}, frames=60)
            # (the server takes 5 lines in 5 s from a player, ServerOptions ChatBurst/ChatWindowMs: a faster test had
            # the rest refused, "history 15 of 24" (chat-0731); a line a second stays under it)
            game.advance(66)
        history = game.find(id='chat/history')
        game.wait(until={'node': {'id': 'chat/history'}})
        game.wait(still=20)
        h = history.node()
        items = game.all(role='item', under='chat/history').nodes()
        assert h.get('count', 0) >= lines, h
        assert 0 < len(items) < h['count'], (len(items), h)
        assert h.get('first', 0) > 0, h
        seqs = [int(n['id'].rsplit('/', 1)[1]) for n in items]
        assert seqs == sorted(seqs) or seqs == sorted(seqs, reverse=True), seqs
