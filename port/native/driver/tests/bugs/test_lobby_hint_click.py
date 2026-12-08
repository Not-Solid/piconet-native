# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The hint row's one-button hints take a click as the other pages' do: a click is the hint's button pressed (before:
menu_online.c mo_hint_row drew the lobby's, the chat box's and the watch column's hints with no hit region; a click did
nothing). On the lobby page: Chat opens the chat's line as Enter does, A is A on the focused row (READY), Y the Garage. The
chat box's line: Chat opens it, a click on its plate steps the channel. A two-button hint (L R Racer) takes no click.
Leave (B held) takes a press held as long as the pad's hold: test_lobby_leave_hold.py. On this PC's own test server
(piconet_driver/lobby.py), never a Fly stack.
  port/native/driver/drive run port/native/driver/tests/bugs/test_lobby_hint_click.py [--size 2560x1440] [--owner-data]"""
import os

from piconet_driver import expect
from piconet_driver.lobby import LocalServer, address

PORT = int(os.environ.get('BUGS_PORT', '47976'))
START = {'args': ['--lobby', address(PORT)]}


def lobby(game, server):
    """ONLINE > QUICK PLAY > JOIN: the lobby's page, standing"""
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


def hints(game):
    """the hint row's buttons by their key (lobby/hints/KEY), as drawn now"""
    return {n['id'].rsplit('/', 1)[1]: n for n in game.all(role='button', under='lobby/hints').nodes()}


def pointer_first(game):
    """the mouse moved first, as a player's hand reaches it: the row is laid out for keyboard and mouse (the clicks'
    glyphs, no two-button hint) before a hint's place is read, so a click lands where the row now is"""
    game.key('Down')                       # (a key the page does not take on keyboard and mouse: the glyphs the keyboard's)
    game.mouse.move(0.45, 0.3)
    game.wait(still=10)


def test_lobby_chat_hint_clicked(game):
    linux = game.hello.get('platform') == 'linux'
    with LocalServer(PORT, name='driver-bugs', bridge=not linux) as server:
        lobby(game, server)
        pointer_first(game)
        chat = [n for n in hints(game).values() if n.get('label') == 'Chat']
        assert len(chat) == 1, hints(game)
        hint = game.find(id=chat[0]['id'])
        assert hint.node().get('hit'), f'the hint "Chat" has no hit region: {hint.node()}'
        hint.click()
        expect(game.find(id='chat/field')).state('editing', frames=120)


def test_lobby_page_hints_clicked(game):
    """every one-button hint of the lobby's page has a region and is its button; the two-button one (L R) has none"""
    linux = game.hello.get('platform') == 'linux'
    with LocalServer(PORT, name='driver-bugs', bridge=not linux) as server:
        lobby(game, server)
        h = hints(game)
        print('the lobby page\'s hints:', {k: (n.get('label'), bool(n.get('hit'))) for k, n in h.items()})
        assert 'lr' in h and not h['lr'].get('hit'), h.get('lr')   # (two buttons: no click)
        for k in ('a', 'y', 'b', 'social'):
            assert k in h and h[k].get('hit'), f'the hint {k} has no hit region: {h.get(k)}'
        # keyboard and mouse (the row laid out again: clicks' glyphs, Enter's Chat, no L R)
        pointer_first(game)
        h = hints(game)
        print('the lobby page\'s hints, keyboard and mouse:', {k: (n.get('label'), n.get('value'), bool(n.get('hit'))) for k, n in h.items()})
        assert 'lr' not in h, h.get('lr')
        for k in ('a', 'y', 'b', 'enter'):
            assert k in h and h[k].get('hit'), f'the hint {k} has no hit region: {h.get(k)}'
        # A: A on the focused row, READY at the page's start (menu_lobby.c ml_update: READY when no racer is followed)
        expect(game.find(id='lobby/ready')).focused()
        was = 'checked' in (game.find(id='lobby/ready').node().get('is') or [])
        game.find(id='lobby/hints/a').click()
        game.wait(until={'node': {'id': 'lobby/ready'}, ('not' if was else 'is'): ['checked']}, frames=300)
        game.find(id='lobby/hints/a').click()                      # (and again: READY as it was)
        game.wait(until={'node': {'id': 'lobby/ready'}, ('is' if was else 'not'): ['checked']}, frames=300)
        # Y: the Garage, and its B back to the lobby
        game.find(id='lobby/hints/y').click()
        game.wait(page='garage', frames=600)
        game.find(id='garage/hints/b').click()
        game.wait(page='lobby', frames=900)


def test_chat_box_hints_clicked(game):
    """the one box's line by the pointer: the hint "Chat" opens it, a click on its plate steps the channel, Esc closes it"""
    linux = game.hello.get('platform') == 'linux'
    with LocalServer(PORT, name='driver-bugs', bridge=not linux) as server:
        lobby(game, server)
        pointer_first(game)                                        # (keyboard and mouse: the hint is Enter's)
        chat =[n for n in hints(game).values() if n.get('label') == 'Chat']
        assert len(chat) == 1 and chat[0].get('hit'), hints(game)
        assert chat[0].get('value') == 'keyboard_enter', chat[0]
        game.find(id=chat[0]['id']).click()                       # Chat: the line takes the keys
        expect(game.find(id='chat/field')).state('editing', frames=120)
        channel = game.find(id='chat/channel').node().get('value')
        game.find(id='chat/channel').click()                       # the plate: the other channel
        expect(game.find(id='chat/channel')).value('GLOBAL' if channel == 'LOBBY' else 'LOBBY', frames=120)
        game.key('Escape')                                         # Esc: closed
        game.wait(gone={'id': 'chat/field'}, frames=120)
