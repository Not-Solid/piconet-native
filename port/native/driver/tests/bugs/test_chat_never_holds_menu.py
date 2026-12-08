# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The chat box never takes the menu from a player who is not typing (pick-1; players on 0.7.33: "they select a machine
and then it doesn't pick the right machine"; the owner: "I think it has to do with the shitty chat window", "It
prevents players from interacting with the menu", "It should just work like any other chat window like WoW", "It's
simple, it's a text box with chat. That's all.").

A WoW chat frame: only an open typing line holds the keys; Esc, the pad's B and a click anywhere off it close it at once,
the click going on to what is under it; a line at rest is words over the page, only its name takes a click.

- test_pad_z_on_sheet: the MACHINE sheet's hint says "Z All 41"; a pad's Z is also the chat's key. It is the sheet's
  there (All 41 shows the machines the lobby does not offer), never the chat's; the D-pad and A then choose a machine
  and that machine races (0.7.33: the chat took the pad; chatkey-1: the chat's line and keyboard opened; both raced the
  machine the choice started on).
- test_click_off_open_line: a line open with words, a click on a machine: the line closes (words kept) and the click
  is the sheet's; one more click chooses it; it races (0.7.33 and chatkey-1: the click moved the sheet's focus mark but
  the line kept every key and the pad and the machine was never chosen).
- test_pad_b_closes_line: a line the keyboard opened; the pad's B closes it and the pad's A chooses on the sheet.
- test_click_through_resting_line: on the course vote a line at rest lies over the bottom right card; a click on the
  line (off its name) votes for the card under it (chatkey-1: the tile took the click).
On this PC's own lobby server (piconet_driver/lobby.py), never a Fly stack.
  port/native/driver/drive run port/native/driver/tests/bugs/test_chat_never_holds_menu.py --exe OUT"""
import os
import re

from piconet_driver import expect
from piconet_driver.lobby import LocalServer, address

PORT = int(os.environ.get('BUGS_CHAT_MENU_PORT', '47994'))
GARAGE = 2                                             # the racer's machine: where the choice starts
OFFERED = [m for m in range(41) if m not in (30, 31, 32)]   # (some not offered: All 41 changes the STOCK shelf's count)
ASPECT = os.environ.get('BUGS_CHAT_ASPECT', '')     # settings.json "widescreen": "" the default (16:9), off (4:3), trueWide
START = {'args': ['--lobby', address(PORT)],
         'settings': dict({'racer': {'machine': GARAGE, 'stockColor': 0, 'setting': 50}}, **({'widescreen': ASPECT} if ASPECT else {}))}


def server(vote_seconds=5, choose_seconds=40):
    return LocalServer(PORT, name='driver-bugs-chat-menu', laps=1, course=None if vote_seconds > 5 else 1,
                       vote_seconds=vote_seconds, choose_seconds=choose_seconds, voting_minimum=1, cpu_fill='always',
                       straggler_wait_seconds=10, extra=['--machines', ','.join(str(m) for m in OFFERED)])


def log_since(game, at):
    with open(game.trace.log_path, 'rb') as f:
        f.seek(at)
        return f.read().decode('utf-8', 'replace')


def log_at(game):
    return os.path.getsize(game.trace.log_path)


def by_id(game):
    return {n.get('id'): n for n in game.tree().nodes}


def typing(game):
    return 'editing' in ((by_id(game).get('chat/field') or {}).get('is') or [])


def cells(game):
    return [n for n in game.tree().nodes if str(n.get('id', '')).startswith('lobby/machines/grid/machine_')]


def focused_cell(game):
    f = [n['id'] for n in cells(game) if 'focused' in (n.get('is') or [])]
    return f[0].rsplit('_', 1)[1] if f else None


def to_lobby(game):
    game.wait(page='main')
    game.find(id='main/online').press()
    game.wait(page='online')
    game.find(id='online/quick_play').press()
    game.wait(page='quick')
    expect(game.find(id='quick/hero/join')).visible(frames=1200)
    game.find(id='quick/hero/join').press()
    game.wait(page='lobby', frames=1200)
    game.wait(until={'any': [{'node': {'id': 'lobby/roster'}}, {'node': {'id': 'lobby/machines'}},
                             {'node': {'id': 'lobby/vote'}}]}, frames=300)
    if game.all(id='lobby/ready').count == 1 and game.all(id='lobby/machines').count == 0:
        game.find(id='lobby/ready').press()


def to_sheet(game):
    to_lobby(game)
    game.wait(until={'node': {'id': 'lobby/machines/grid'}, 'is': ['focused']}, frames=60 * 40)
    game.wait(still=10)


def raced(game, at):
    """the machine the player's seat races, from the race's block"""
    game.wait(gone={'id': 'lobby/machines'}, frames=60 * 60)
    game.wait(node={'id': 'race/map'}, frames=60 * 60)
    game.wait(state=[('race.online', '==', True), ('scene.loading', '==', False)], frames=60 * 30)
    game.wait(state=('race.machine', '>=', 0), frames=600)
    race = game.state()['race']
    print(f'raced: machine {race.get("machine")}; the log: '
          + ' | '.join(ln.strip()[-60:] for ln in log_since(game, at).splitlines() if 'machine choice' in ln or 'menu chat' in ln))
    return race.get('machine')


def open_line(game, words):
    game.key('Enter')                                   # (the keyboard's Enter: the chat's line)
    game.advance(6)
    game.text(words)
    game.advance(4)
    assert typing(game), f'Enter did not open the chat line: {by_id(game).get("chat/field")}'


def test_pad_z_on_sheet(game):
    with server() as srv:
        try:
            to_sheet(game)
            pad = game.pad()
            stock = by_id(game)['lobby/machines/shelves/stock'].get('value')
            assert str(stock) == str(len(OFFERED)), f'the STOCK shelf shows {stock}, the lobby offers {len(OFFERED)}'
            pad.press('rb')                                     # Z: the sheet's "All 41"
            game.advance(10)
            assert not typing(game), 'the pad\'s Z opened the chat on the MACHINE sheet'
            expect(game.find(id='lobby/machines/shelves/stock')).value('41')
            pad.press('dright')
            game.advance(6)
            pad.press('dright')
            game.advance(6)
            want = focused_cell(game)
            assert want and int(want) != GARAGE, f'the D-pad did not move the sheet\'s focus: {want}'
            at = log_at(game)
            pad.press('a')
            game.advance(10)
            assert raced(game, at) == int(want), f'machine {want} was chosen by the pad'
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{srv.tail()}') from e


def test_click_off_open_line(game):
    with server() as srv:
        try:
            to_sheet(game)
            game.mouse.move(0.5, 0.97)
            game.advance(4)
            open_line(game, 'hello')
            target = [n for n in cells(game) if not n['id'].endswith(f'_{GARAGE}')][9]
            want = int(target['id'].rsplit('_', 1)[1])
            x, y = (target['rect'][0] + target['rect'][2]) / 2, (target['rect'][1] + target['rect'][3]) / 2
            game.mouse.click(x, y)
            game.advance(6)
            assert not typing(game), 'a click off the open chat line left it open'
            at = log_at(game)
            if focused_cell(game) != str(want):
                game.mouse.click(x, y)
                game.advance(6)
            assert raced(game, at) == want, f'machine {want} was chosen by a click'
            game.key('Enter')                                 # (the words were kept for the next open)
            game.advance(6)
            assert (by_id(game).get('chat/field') or {}).get('value') == 'hello', by_id(game).get('chat/field')
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{srv.tail()}') from e


def test_pad_b_closes_line(game):
    with server() as srv:
        try:
            to_sheet(game)
            open_line(game, 'one sec')
            pad = game.pad()
            pad.press('b')
            game.advance(8)
            assert not typing(game), 'the pad\'s B left the keyboard\'s chat line open'
            assert game.all(id='lobby/machines').count == 1, 'B closed the line and the sheet too'
            pad.press('dright')
            game.advance(6)
            want = focused_cell(game)
            assert want and int(want) != GARAGE, f'the D-pad did not move the sheet\'s focus: {want}'
            at = log_at(game)
            pad.press('a')
            game.advance(10)
            assert raced(game, at) == int(want), f'machine {want} was chosen by the pad'
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{srv.tail()}') from e


def test_click_through_resting_line(game):
    with server(vote_seconds=30) as srv:
        try:
            to_lobby(game)
            game.wait(until={'node': {'id': 'lobby/vote'}, 'is': ['open']}, frames=60 * 30)
            game.mouse.move(0.3, 0.97)
            game.advance(4)
            for words in ('ok', 'gl all', 'see you there'):     # three lines: the box's three, up to the cards' row
                open_line(game, words)
                game.key('Enter')                               # sent: the line at rest over the page
                game.advance(70)
            assert not typing(game)
            ns = game.tree().nodes
            tiles = [n for n in ns if str(n.get('id', '')).startswith('chat/history/') and n.get('rect')]
            cards = [n for n in ns if re.match(r'lobby/vote/\d+$', str(n.get('id', ''))) and n.get('rect')]
            assert tiles, 'the lines sent are not drawn'
            t = min(tiles, key=lambda n: n['rect'][1])['rect']  # (the highest: the oldest of the three)
            under = [c for c in cards if c['rect'][0] < t[2] and t[0] < c['rect'][2] and c['rect'][1] < t[3] and t[1] < c['rect'][3]]
            if not under:   # (16:9: the box's three lines end below the cards' second row; 4:3 lays them over it)
                print(f'no vote card under the line {t} at this aspect ({ASPECT or "default"}): {[c["rect"] for c in cards]}')
                return
            c = under[0]['rect']
            x = min(t[2], c[2]) - 0.004                          # (the tile's right end: off its name, at its left)
            y = (max(t[1], c[1]) + min(t[3], c[3])) / 2
            at = log_at(game)
            game.mouse.click(x, y)
            game.advance(8)
            assert 'course vote: option' in log_since(game, at), 'a click on a resting chat line over a vote card did not vote'
            expect(game.find(id=under[0]['id'])).state('checked')
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{srv.tail()}') from e
