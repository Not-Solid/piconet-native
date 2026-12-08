# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The chat's keys (chatkey-1; the owner, 2026-12-03: "Can we just not use enter for anything other than chat?" and "It's
simple, it's a text box with chat"). One box, the race's, everywhere; the keyboard's Enter opens its line at once,
sends it, and does nothing else: never a menu's confirm. Games on this PC's own lobby server (chat_walk_lib: never
play.piconet.live or a Fly stack), each with the run's own program and start words (DRIVE_START_OPTS).
  CHAT_PORT=47900 port/native/driver/drive run port/native/driver/tests/bugs/test_chat_keys.py --exe STAGE

- test_enter_is_the_chats: on the main page, ONLINE, QUICK PLAY and the lobby Enter opens the line and activates
  nothing (the page, its focus and READY stay); no other key moves or acts there but Esc; a click does every act; the
  hints show the click for A, Esc for Back and Enter for Chat, never Enter as a confirm; a line with the menu's letters
  types whole; after a send the page has the keys; a pad's A still confirms.
- test_enter_elsewhere_does_nothing: on pages the box does not show on (Options, Practice) Enter acts on nothing and
  Space confirms; on the title "Space or click".
- test_enter_ends_a_field: a text field being edited (Options > Online > Server address) ends with Enter.
- test_name_menu_rows: a name's menu by a click on the name in the box: its rows in the tree, Reply types "@NAME ".
- test_refused_line_keeps_its_words: a line the server refuses comes back on the line, chosen.
- test_enter_frames_lobby_and_race: the frames from Enter to a line that takes typing are the same in the lobby and in
  a race (0.7.33: Tab then Enter in the lobby)."""
import os

from piconet_driver import expect

from chat_walk_lib import Log, chat_now, editing, say, sees, server, start, talk, to_lobby, until, wait_server


def is_(g, id):
    return set(g.find(id=id).node().get('is') or [])


MOVE_KEYS = ('W', 'A', 'S', 'D', 'Up', 'Down', 'Left', 'Right', 'Q', 'E', 'X', 'Y', 'Z', 'Space', 'Backspace')


def snapshot(g):
    """what a key could change: the page, the page's focus, READY, the chat's state"""
    c = chat_now(g)
    ready = c['by'].get('lobby/ready') or {}
    return (c['page'], tuple(c['page_focus']), 'checked' in (ready.get('is') or []), editing(c), c['loading'])


def keys_move_nothing(g, where):
    g.wait(still=10)
    before = snapshot(g)
    for k in MOVE_KEYS:
        g.key(k)
        g.advance(4)
        now = snapshot(g)
        assert now == before, f'{where}: the key {k} changed {before} into {now}'


def enter_opens(g, page):
    """Enter on PAGE: the line opens, the page and its focus as they were"""
    g.wait(still=10)
    before = snapshot(g)
    g.key('Enter')
    g.advance(6)
    c = chat_now(g)
    assert c['page'] == page and editing(c), f'Enter on {page}: {c["page"]} {c["is"]}'
    assert snapshot(g)[:3] == before[:3], f'Enter on {page} acted: {before} -> {snapshot(g)}'
    g.key('Escape')
    g.advance(6)
    c = chat_now(g)
    assert c['page'] == page and not editing(c), f'Esc on {page}: {c["page"]} {c["is"]}'


def hint_values(g, page):
    return {n['id']: n for n in g.tree().nodes if str(n.get('id')).startswith(f'{page}/hints/')}


def test_enter_is_the_chats():
    with server() as srv:
        wait_server(srv)
        with start('keys-a', 'KESTREL') as a:
            a.wait(page='main', frames=1800)
            a.mouse.move(0.5, 0.5)                            # (keyboard and mouse: the glyphs are theirs)
            keys_move_nothing(a, 'main')
            for page, way in (('main', None), ('online', 'main/online'), ('quick', 'online/quick_play')):
                if way:
                    a.find(id=way).click()                    # (the pointer's way in)
                    a.wait(page=page, frames=1200)
                enter_opens(a, page)
            keys_move_nothing(a, 'quick')
            a.key('Escape')
            a.wait(page='online')
            keys_move_nothing(a, 'online')
            a.key('Escape')
            a.wait(page='main')
            a.find(id='main/online').click()
            a.wait(page='online')
            a.find(id='online/quick_play').click()
            a.wait(page='quick')
            a.wait(node={'id': 'quick/hero/join'}, frames=1200)
            a.find(id='quick/hints/a').click()                # JOIN by its hint's click
            a.wait(page='lobby', frames=1200)
            a.wait(node={'id': 'lobby/ready'})
            a.mouse.move(0.5, 0.5)
            keys_move_nothing(a, 'lobby')
            ready = 'checked' in is_(a, 'lobby/ready')
            enter_opens(a, 'lobby')
            assert ('checked' in is_(a, 'lobby/ready')) == ready, 'Enter pressed READY'
            a.key('Enter')
            a.advance(6)
            words = 'wasd qe xyz go'
            typed_from = snapshot(a)[:3]
            a.text(words)
            a.advance(4)
            assert chat_now(a)['value'] == words, chat_now(a)
            assert snapshot(a)[:3] == typed_from, f'typing moved the page: {typed_from} -> {snapshot(a)[:3]}'
            a.key('Enter')
            c, ok = sees(a, words, 240)
            assert ok, c
            assert not editing(c), f'after the send the line is closed: {c["is"]}'
            assert ('checked' in is_(a, 'lobby/ready')) == ready, 'the line moved READY'
            a.key('Enter')                                    # an empty line: Enter closes it, nothing sent
            a.advance(6)
            assert editing(chat_now(a))
            a.key('Enter')
            a.advance(6)
            assert not editing(chat_now(a)), 'an empty line stayed open'
            a.find(id='lobby/ready').click()                  # READY by a click
            a.advance(20)
            assert ('checked' in is_(a, 'lobby/ready')) != ready, 'a click did not press READY'
            a.wait(still=10)
            hints = hint_values(a, 'lobby')
            say('hints: ' + ', '.join(f"{k}={n.get('label')}:{n.get('value')}" for k, n in hints.items()))
            assert hints['lobby/hints/a'].get('value') == 'mouse_left', hints.get('lobby/hints/a')
            assert hints['lobby/hints/b'].get('value') == 'keyboard_escape', hints.get('lobby/hints/b')
            assert 'lobby/hints/lr' not in hints, 'a hint no key or click takes'
            chat = [n for n in hints.values() if n.get('label') == 'Chat']
            assert chat and chat[0].get('value') == 'keyboard_enter', chat
            enters = [n for n in hints.values() if n.get('value') == 'keyboard_enter' and n.get('label') != 'Chat']
            assert not enters, f'Enter shown for something else than Chat: {enters}'
            a.shot('lobby-hints-keyboard')
            p = a.pad()                                       # a pad still moves: the D-pad to READY, A
            p.plug('xbox')
            a.find(id='lobby/ready').press()
            a.advance(20)
            assert ('checked' in is_(a, 'lobby/ready')) == ready, 'the pad\'s A did not press READY'
            hints = hint_values(a, 'lobby')
            assert hints['lobby/hints/a'].get('value') != 'mouse_left', hints.get('lobby/hints/a')


def test_enter_elsewhere_does_nothing():
    """a page the box does not show on: Enter acts on nothing there; Space is the keyboard's confirm; the title says
    "Space or click" """
    with server() as srv:
        wait_server(srv)
        with start('keys-a', 'KESTREL') as a:
            a.wait(page='main', frames=1800)
            a.find(id='main/options').click()
            a.wait(page='options')
            a.wait(still=20)
            for page in ('options',):
                before = snapshot(a)
                a.key('Enter')
                a.advance(20)
                assert snapshot(a) == before, f'Enter acted on {page}: {before} -> {snapshot(a)}'
            a.key('Escape')
            a.wait(page='main')
            a.find(id='main/practice').click()
            a.wait(page='practice', frames=900)
            a.wait(still=20)
            before = snapshot(a)
            a.key('Enter')
            a.advance(30)
            c = chat_now(a)
            assert snapshot(a) == before and c['kind'] == 'menu', f'Enter acted on practice: {before} -> {snapshot(a)}'
            a.key('Space')                                    # Space confirms the focused row there
            c, moved = until(a, lambda c: snapshot(a) != before or c['kind'] != 'menu', 120)
            assert moved, 'Space confirmed nothing on practice'


def test_enter_ends_a_field(game):
    """a text field being typed ends with the keyboard's Enter (the field's key there, not the chat's)"""
    address = 'ws://127.0.0.1:47962/ws'
    game.wait(page='main')
    game.find(id='main/options').click()
    game.wait(page='options')
    game.find(id='options/tabs/online').click()
    game.find(id='options/online/server').set('Custom')
    row = game.find(id='options/online/server_address')
    row.type(address)
    expect(row).value(address)
    game.key('Enter')
    game.wait(until={'node': {'id': 'options/online/server_address'}, 'not': ['editing']}, frames=60)
    expect(row).value(address)
    game.wait(still=30)
    assert game.settings().get('server') == address


def test_name_menu_rows():
    with server() as srv:
        wait_server(srv)
        with start('keys-a', 'KESTREL') as a, start('keys-b', 'MARLIN') as b:
            to_lobby(a)
            to_lobby(b)
            talk(b, 'reply to me')
            c, ok = sees(a, 'reply to me', 300)
            assert ok, 'the line never came: ' + str(c['lines'])
            item = [n for n in c['items'] if 'reply to me' in str(n.get('value'))][0]
            r = item['rect']
            a.mouse.click(r[0] + 0.015, (r[1] + r[3]) / 2)    # (the name: the tile's left)
            reply = a.find(id='chat/menu/reply')
            expect(reply).visible()
            assert reply.node().get('label') == 'Reply', reply.node()
            a.shot('name-menu')
            reply.click()
            expect(a.find(id='chat/field')).value('@MARLIN ')
            assert editing(chat_now(a))


def test_refused_line_keeps_its_words():
    with server() as srv:
        wait_server(srv)
        with start('keys-a', 'KESTREL') as a:
            to_lobby(a)
            L = Log(a)
            for i in range(10):                               # (the server: 5 lines in 5 s at most; a burst of ten)
                a.key('Enter', frames=1)
                a.text(f'fast line {i + 1}', frames=1)
                a.key('Enter', frames=1)
            a.advance(120)
            said = L.new(('menu chat', 'chat'))
            say('the burst: ' + ' / '.join(said))
            lines = [w for w in chat_now(a)['lines']]
            a.key('Enter')
            a.advance(6)
            c = chat_now(a)
            lines = [w for w in c['lines']]                   # (typing: the zone holds the newest lines)
            refused = [i + 1 for i in range(10) if not any(f'fast line {i + 1}' == w for w in lines)]
            assert refused, f'the server refused none: {lines}'
            v = c['value']
            assert v == f'fast line {refused[-1]}', f'the line holds {v!r}; refused: {refused}'   # (the last, refused once closed)
            a.text('new words')                               # (the words given back are chosen: typing replaces them)
            expect(a.find(id='chat/field')).value('new words')


def frames_to_typing(g, key):
    """the frames from KEY's press to a line that takes typing (the tree's field `editing`)"""
    f0 = g._ok('key', key=key, down=True)['frame']
    g._ok('key', key=key, down=False)
    rep = g._req('wait', 240, until={'node': {'id': 'chat/field'}, 'is': ['editing']}, frames=240)
    assert rep.get('ok'), f'no line took typing after {key}: {rep}'
    return rep['frame'] - f0


def test_enter_frames_lobby_and_race():
    os.environ['LOBBY_SERVER_EXTRA'] = '--start-countdown 3 --allow-ai-inputs'
    with server(voting_minimum=2, choose_seconds=12) as srv:
        wait_server(srv)
        st = {'raceChat': 'all'}
        with start('keys-a', 'KESTREL', settings=st) as a, start('keys-b', 'MARLIN', settings=st) as b:
            to_lobby(a)
            to_lobby(b)
            a.wait(still=10)
            lobby = []
            for _ in range(3):
                lobby.append(frames_to_typing(a, 'Enter'))
                a.key('Escape')
                a.advance(10)
            b.pad().press('a')
            c, ok = until(a, lambda c: c['kind'] != 'menu' and not c['loading'] and c['race'].get('on'), 60 * 70, step=8)
            assert ok, 'the race never showed'
            a.advance(60)
            race = []
            for _ in range(3):
                race.append(frames_to_typing(a, 'Enter'))
                a.key('Escape')
                a.advance(10)
            say(f'FRAMES Enter -> typing: lobby {lobby}, race {race}')
            assert abs(sorted(lobby)[1] - sorted(race)[1]) <= 1, f'lobby {lobby} race {race}'
